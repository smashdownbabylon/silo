# SILO engine behaviour (the core, S1)

How SILO behaves: ranges, curves, envelopes, grains, effects and the screen. SILO 1.0 was written from this description
("v0.15.4" below is the SILO before the rewrite; S1 to S5 are the stages it was written in).
Normalised knob value = v (0..1) unless a parameter is stepped (then its whole-number value).

## Fixed sizes
44.1 kHz, blocks of at most 128 frames. 4 groups (each its own sample, settings and lane). 16 voices (MIDI notes).
A pool of 4000 grains shared by all; at most 128 grains running per voice.

## Samples
- A group plays one sample: WAV or FLAC, mixed to mono (the plain average of the channels), linearly resampled to
  44.1 kHz when it is at another rate, at most 300 s (longer files are cut, and the lane says so). A file shorter than
  64 frames, unreadable, or needing more memory than is free minus 150 MB is refused (the group keeps what it has).
- Loading happens on a worker thread; the audio thread only ever sees a finished sample. A replaced sample is freed only
  once no grain reads it any more.
- Without any sample a group is silent (the old build played a test tone; dropped).

## Curves (v -> value)
| Setting | Curve | Range |
|---|---|---|
| GRAIN SIZE | 5 ms x 1000^v | 5 ms .. 5 s (at least 48 samples) |
| DENSITY | 0.1 x 10000^v grains/s | 0.1 .. 1000 |
| ATTACK, DECAY (note) | 1 ms x 4000^v | 1 ms .. 4 s |
| RELEASE (note) | 5 ms x 1200^v | 5 ms .. 6 s |
| PITCH n | semitones, direct | ±64 st |
| SCAN SPEED | v (-1..1) as a multiple of real time; within 0.04 of 0 / ±1 it snaps to 0 (FREEZE) / ±1 | |
| GRAIN XFADE | 0.5 ms x 40^v (0 = off) | |
| SAMPLE XFADE | 1 ms x 1000^v (0 = off), at most a quarter of the sample, under 2 samples = off | |
| TONE CYCLES (SIZE in TONE) | 0.5 x 64^v cycles | |
| TONE FORMANT (DENSITY in TONE) | (v - 0.5) x 48 st | ±24 st |

## Notes and their envelopes
- Note-on: a voice that holds the same note (gate on) is restarted; else a free voice; else the quietest releasing one;
  else the oldest. Velocity scales grains by 0.35 + 0.65 x vel/127.
- Each group has its own ADSR per note, stepped per sample: attack rises linearly at 1/attack-samples per sample to 1,
  decay falls linearly toward sustain at (1 - sustain)/decay-samples, release falls from its starting level at
  start/release-samples until it reaches 0.0005, then 0. A voice ends when all four groups have ended.
- Note-off releases (with the sustain pedal down the note is held until the pedal comes up). CC 120/123 release all.
  Pitch bend ±(PITCH BEND RANGE) semitones on every group. CC 1 = mod wheel (spread, modulation).

## Starting grains (per voice, per group, each block)
A group starts no grains when it has no sample, its LEVEL is under 0.002, or it is muted; grains already playing finish.
A group keeps starting grains while its note envelope is in attack/decay/sustain, or in release above 0.001.
Each voice keeps a countdown per group (in samples): when it runs out a grain starts at that sample of the block and the
countdown grows by the gap to the next one.
- **CLOUD:** gap = 44100 / DENSITY x (1 + JITTER x r x 0.9), r uniform -1..1. Read point = POSITION.
- **SCAN:** as CLOUD, but the read point moves on from POSITION at SCAN SPEED x real time (not with the note's pitch: a
  time-stretch), wrapping around the sample, per note from its start.
- **PULSE:** one grain every PULSE note length (DENSITY picks one of 16: 4, 3, 2, 4/3, 3/2, 1, 2/3, 3/4, 1/2, 1/3, 3/8,
  1/4, 1/6, 1/8, 1/12, 1/16 beats) at MPC's tempo (120 if unknown); while MPC plays the hits sit on that beat grid
  (the first at the note-on; a note just before a grid line, under a quarter gap, skips to the line after). Each grain is
  cut to 90 % of the gap. JITTER does not move PULSE hits.
- Grains a voice may have running: 128 scaled by the load governor (never under 8); under pressure (governor < 1 or the
  pool 3/4 full) a voice whose four envelopes are all releasing gets a quarter of that.

## One grain
- Length = GRAIN SIZE (in PULSE: at most 90 % of the gap). Level = LEVEL x 0.55 / sqrt(overlap) x velocity, overlap =
  DENSITY x size, capped at 128, at least 1. Pan: equal-power (cos/sin of PAN x 90°).
- Start = read point + r x SPREAD x 0.25 (SPREAD + mod wheel x 0.5, capped at 1), as a share of the sample; clamped to
  0..0.9999 (SCAN: wrapped).
- Speed = 2^((PITCH + bend)/12) x 2^((note - 60)/12) x 2^(r x JITTER x 2/12): note 60 (C3) plays the sample at its own
  speed; JITTER also detunes each grain by up to ±2 semitones.
- Direction: FORWARD (backward with probability REVERSE), BACKWARD, BOTH (alternating per voice and group). A backward
  grain starts at start + length x speed (wrapped) and reads back toward the start.
- Playback: linear interpolation, wrapping at the sample's end (with SAMPLE XFADE: the last xn samples cross-fade
  equal-power into the first xn, and the loop is n - xn long).
- Envelope (per group, GRAIN ENV MODE), 513-point table read across the grain:
  - WINDOW: flat top with raised-cosine edges, each edge 0.5 x (1 - GRAIN WINDOW) + 0.02 of the grain; read without
    interpolation.
  - ENV: attack / decay / release as shares of the grain (scaled down together when they add up past 1; attack and
    release at least 2/512), sustain level between; CURVE c bends each stage: c > 0: 1 - (1 - x)^(1 + 5c), c < 0:
    x^(1 - 5c). Linear interpolation; last point 0.
  - SHAPE: one of 64 drawn shapes (SHAPE + MORPH, MORPH blends to the next), linear interpolation.
- Each sample of a grain is multiplied by its voice's group envelope at that sample.
- GRAIN XFADE: every grain fades in and out over at least that time (at most half the grain), smoothstep.

## Output (S1 part)
Groups mix to stereo; then (S2) filter, delay, reverb; then mid/side width (side x WIDTH x 1.25), x VOLUME x 1.3, a
soft clip y = x (27 + x^2) / (27 + 9 x^2) on x clamped to ±3, out at 32760/32768 of full scale.

## Load governor
Each block measures its own time against the block's length (smoothed 0.15). Over 65 % (or one block over 90 %) the
grain density is thinned (x 0.97, x 0.95 over 90 %, not under 0.12); under 45 % it recovers by 0.004 a block.

## For the screen
Per group, an even pick of up to 24 running grains: position, start, end, progress, pan. Per sample (loader thread), 1280
columns of peaks (highest, lowest, 0..255 of full scale) and brightness (energy of the sample-to-sample change against the
signal's: blue for low, white for bright).

## The screen (S4)
- Own overlay plane over MPC's picture; the skin underneath is a plain page (#182838) with three 4 px markers (top left,
  bottom right, middle of the header strip). Marker 0's blue = tab % 16, markers 1 and 2's blue = tab / 16 (368 tabs).
  Found = marker 0 and one other. Pop-ups: tiles that are not the page colour stay see-through.
- Covered: markers gone, but a page shown a moment ago is still >= 70% page colour (within 14 per channel, edges and
  markers not looked at): still shown, other tiles see-through, no touch. No grey is ever near the page colour.
- Pages: four lanes (waveform; grain area = position +- SPREAD/4 plus one grain length at its pitch forward, back or both
  by GRAIN DIRECTION, none in SCAN; position line; each grain's envelope over what it reads, a dot where it is; label
  m:ss.t, grain ms, pitch st) and the page's 16 Q-Link cards (name, bar, value text; bipolar ranges and PAN from the middle).
- BOTTOM PANEL: OFF lanes only; ALWAYS cards always; AUTO cards for 3 s after the host changes a parameter of this page
  (0.25 s eased slide). The parameter the host changed last is outlined. Changes for 1.5 s after a project loads don't count.
- Touch: a card selects its parameter (the skin's invisible control under it focuses it in MPC); a finger down on a lane
  sets that group's POSITION from x, follows it until lifted; the host's knob follows (mpc_engine_changed).
- overlay.off in the plugin folder: no overlay. Log: silo.log in the plugin folder.

## Function pages, lists, keyboard (S5)
- MOTION, SAMPLES, PRESETS, SETTINGS keep their bottom half open (lanes in the top half); their parts sit on the card grid,
  so a tap lands where the skin's control for that Q-Link is. Every tap acts when the finger lifts on what it went down on;
  values set by a tap go to the audio thread (ui_set) and the host's knob follows.
- SAMPLES: tap SAMPLE n's card: group n's list over rows 2-4 (title, 4 rows, BACK OPEN LOAD DONE). A list = the drives
  (SILO SAMPLES, INTERNAL /sdcard, disks mounted under /media /mnt /run/media /storage /home /nvme of a user filesystem
  type; one per real folder) or a folder (".." then folders then .wav/.flac/.aif/.aiff, by name, case ignored; hidden
  and over-long names left out). SAMPLE n spreads over the list (entry k: [k/n, (k+1)/n), knob put at (k + 0.5)/n);
  a file selected for 0.5 s loads; a tapped row selects, tapped again opens (folder) or loads (file); LOAD loads and
  closes. ".." / BACK go up, a drive's top goes to the drives; coming up selects the folder left. The list opens where
  the group's sample is, else where it last looked (browse.txt), else SILO SAMPLES. SAMPLE n shows the selected name.
- PRESETS: SAVE (row 2, slot 4) opens the keyboard: title, "Unnn REPLACES name" / "(EMPTY SLOT)", the name (24 chars),
  < > for the slot (the one the sound came from, else the first free), 1-0 -, Q-P, A-L ., SHIFT (lit = lower case)
  Z-M DEL, CANCEL SPACE SAVE (empty name: "USER n"). Tap FACTORY PRESET / USER PRESET's card: the list (rows follow the
  knob; a tap loads; FACTORY USER UP DOWN DONE). PRESET menu in MPC: INIT PAD + the shipped presets (42).
- MOTION: views ROUTING LFO ENV MAPS (MOTION VIEW); Q-Links 9-16 (mk1-8) stand in for the view's 8 settings (amounts;
  LFO RATE SHAPE OFFSET MODE x2; ENV A D S R x2; MAPS none), named after them. ROUTING: a slot's left half picks its
  source, right half its destination (10 x 7 grid, CANCEL); the cell shows the routing's output live. LFO: RESTART and
  RANDOM switches, each LFO over two cycles with where it is; a tap on SHAPE / MODE steps it. ENV: each envelope's shape
  with the newest note on it. MAPS: 8 factory maps, 32 user ones (4 pages; <user>/Maps/mNNN.silomap), SAVE then a slot,
  UNDO swaps back (again: redo).
- SETTINGS: a tap steps BOTTOM PANEL (OFF AUTO ALWAYS) / switches DIAGNOSTIC LOG; ON shows and logs once a second the
  audio load (avg, peak), grains shown, voices, thinning.

## Filters, effects, modulation (S2)

- Order per block: note envelopes; modulation (slots, block-wide destinations from the newest note, KEY TRACK note, LFOs and ENV 1/2 advance);
  REVERSE and JITTER take their modulation; grains start (per note and group: routed settings, RANDOM drawn per grain, TONE, GRAIN ALGO);
  grains play (a group with its GROUP FILTER on into its own buffer); group filters; main filter; delay; reverb; width and volume.
- Main filter: the SVF model always runs (even fully open it rolls off the very top); cutoff smoothed 0.35 per block, at most 18 kHz;
  the other models run only up to half a second after the last grain, then reset. Group filters likewise.
- A modulation amount of 1 moves a knob half its range; PITCH +-24 st; MORPH 8 shapes; LFO rate +-4 octaves; SCAN SPEED +-2.
- Delay: ping-pong by default (feedback x 0.92, tone low-pass in the repeats); reverb feed (L+R) x 0.015, return x REVERB MIX x 3.
- TONE: a grain per cycle of the note (C3 = the sample's own speed), CYCLES = 0.5 x 64^size, formant (density - 0.5) x 48 st.
- GRAIN ALGO: a value -1..1 per note and group, renewed every RATE; speed value x 24 st (snapped by ALGO STEPS), length x 2^(value x 2 x LENGTH).
