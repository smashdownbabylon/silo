# SILO 1.0 manual

SILO is a granular instrument for the MPC XL (MPC OS 3.10.1 or later, AArch64 VST2 plugins). It plays four sample
groups at once. Each group cuts its sample into short grains and plays them back as a cloud, a scan or a pulse. Each
group has its own pitch, envelope, filter and screen lane. A shared filter, delay and reverb follow, and a modulation
matrix ties it together. MIT licence, by helmz.stu.

## Install

1. Copy the folder `helmz.stu - VST - SILO` into `/nvme/VST2 Plugins/` on the MPC (or into the VST2 folder of an MPC
   drive), then restart MPC.
2. Load SILO on a plugin track. A new instance is INIT PAD: three groups play the samples in the library's `Default/`
   folder (if it has one).

To replace an installed SILO, remove the plugin from every track or close MPC first. Never copy over a `.so` that is
loaded.

### Folders

- **Samples library.** The `Samples` folder beside the plugin, unless the `samples=` line of `silo_paths.conf` (in
  the plugin folder) names another folder that exists. The one that comes with
  SILO holds the factory presets' samples. Presets name their samples relative to the library: a preset whose samples are
  not there loads with those groups empty.
- **User presets.** The `user=` line of `silo_paths.conf` (shipped: `/nvme/MPC Documents/SILO/User Presets`), or
  `User` in the plugin folder without it. User mod maps go in `Maps/` inside it.
- **Log.** `silo.log` in the plugin folder.
- **No overlay.** An empty file named `overlay.off` in the plugin folder turns off SILO's own screen; MPC then shows
  its plain plugin page.

## Playing

Every MIDI note plays all four groups (16 voices). Note C3 plays a sample at its own speed, and other notes transpose
it. Velocity sets the loudness of the grains. Other MIDI input:

- **Pitch bend:** ±PITCH BEND RANGE semitones.
- **Mod wheel:** widens the spread and can drive modulation.
- **Sustain pedal:** holds notes.
- **CC 120 / 123:** release all notes.

A group is silent when it has no sample, when its LEVEL is 0, or when it is muted.

## The screen

SILO draws its own screen over MPC's plugin page:

- **Lanes:** four, one per group. Each shows the group's waveform (coloured by its sound: blue is soft, white is
  bright), the part of the sample its grains read, the position line, and every grain as it plays.
- **Cards:** the bottom half shows the 16 Q-Link settings of the page as cards.

Touch:

- **A card** selects its setting, and MPC's knob follows.
- **A finger on a lane** sets that group's POSITION and follows the finger until you lift it.

Pages are MPC's plugin tabs. On the sound pages the cards follow BOTTOM PANEL (SETTINGS). The function pages
(MOTION, SAMPLES, PRESETS, SETTINGS) always keep their bottom half open. When an MPC pop-up covers the page, SILO
leaves the pop-up visible and ignores touch until it closes.

## Pages and settings

In every row, settings marked "1-4" are one Q-Link per group.

| Page | Settings |
|---|---|
| GRAIN | POSITION, GRAIN SIZE (5 ms to 5 s), GRAIN DENSITY (0.1 to 1000 grains a second), PITCH (±64 semitones), each 1-4 |
| MIX | LEVEL, POSITION SPREAD, PAN, each 1-4; GRAIN JITTER (timing and ±2 st detune), GRAIN WINDOW (edge softness), REVERSE PROBABILITY, VOLUME |
| ENVELOPE | ATTACK, DECAY, SUSTAIN, RELEASE 1-4: the note envelope of each group |
| GRAIN PLAY | GRAIN MODE 1-4 (CLOUD, SCAN, PULSE), GRAIN DIRECTION 1-4 (FORWARD, BACKWARD, BOTH), SCAN SPEED 1-4, TONE 1-4 |
| GRAIN ALGO | GRAIN ALGO 1-4 (FREE, STEP, WALK, PATTERN, FOLLOW), ALGO RATE, ALGO SPEED (±24 st), ALGO LENGTH, each 1-4 |
| GRAIN ENV | GRAIN ATTACK, DECAY, SUSTAIN, RELEASE 1-4: the envelope across each grain (GRAIN ENV MODE = ENV) |
| GRAIN SHAPE | GRAIN ENV MODE 1-4 (WINDOW, ENV, SHAPE), GRAIN CURVE 1-4, SHAPE 1-4 (64 shapes: plucks, swells, multi-hits, rhythms), SHAPE MORPH 1-4 |
| FX | Delay: TIME, FEEDBACK, TONE, MIX, SYNC (FREE, TEMPO), MODE (PING-PONG, STEREO, MONO), MODULATION, LOW CUT. Reverb: TYPE (CLASSIC, ROOM, HALL, PLATE, SHIMMER), SIZE, DAMPING, MIX, PRE-DELAY, LOW CUT, MODULATION, FREEZE |
| FILTER | Main filter: MODEL (SVF, LADDER, COMB, VOWEL, NOTCH), CUTOFF, RESONANCE, TYPE, DRIVE, KEY TRACK; GROUP DRIVE 1-4, GROUP KEY TRACK 1-4 |
| GROUP FILTER | GROUP FILTER 1-4 (OFF or a model), GROUP CUTOFF, GROUP RESONANCE, GROUP TYPE, each 1-4 |
| MOTION | the modulation editor (below); Q-Links 9-16 stand in for the shown view's settings |
| SAMPLES | SAMPLE 1-4 (pick from the list), MUTE LAYER 1-4 |
| PRESETS | FACTORY PRESET, USER PRESET, PITCH BEND RANGE, STEREO WIDTH, ALGO STEPS (FREE, OCTAVES, OCT + 5THS), GRAIN XFADE, SAMPLE XFADE; SAVE |
| SETTINGS | DIAGNOSTIC LOG, BOTTOM PANEL (OFF, AUTO, ALWAYS) |

### Grain modes

- **CLOUD:** grains start at POSITION, spaced by DENSITY. JITTER loosens their timing.
- **SCAN:** the read point moves through the sample at SCAN SPEED, so 1 is real time, 0 is frozen and negative
  values play backward. This works as a time-stretch: the scan speed does not follow the note.
- **PULSE:** one grain per note length, at MPC's tempo, locked to the beat grid while MPC plays. DENSITY picks the
  length, from 4 beats down to 1/16.
- **TONE (on):** plays one grain per cycle of the note, so the group plays pitched. GRAIN SIZE then sets the cycles
  per grain, and GRAIN DENSITY sets the formant (±24 st).
- **GRAIN ALGO:** each note and group gets a value that renews every ALGO RATE. The value moves grain pitch (ALGO
  SPEED, snapped to octaves or fifths by ALGO STEPS) and grain length (ALGO LENGTH). How it moves:
  - FREE: random.
  - STEP: in steps.
  - WALK: wanders.
  - PATTERN: repeats.
  - FOLLOW: follows the sample's level.

### Grain envelope

Each grain is shaped by one of three envelopes, set by GRAIN ENV MODE:

- **WINDOW:** a flat top with soft edges; GRAIN WINDOW sets the edge length.
- **ENV:** the GRAIN ENV page's attack, decay, sustain and release, as shares of the grain, bent by GRAIN CURVE.
- **SHAPE:** one of 64 drawn shapes, blended toward the next one by SHAPE MORPH.

GRAIN XFADE puts a minimum fade on every grain (it removes clicks on sharp shapes). SAMPLE XFADE cross-fades the end
of each sample into its start, for seamless wrapping.

## SAMPLES page

Tap a SAMPLE card to open that group's list:

- **Navigating:** turn the knob, or tap a row to select it. Tap a selected folder again to open it; tap a selected
  file again to load it.
- **Auto-load:** a file that stays selected for half a second loads.
- **Buttons:** BACK goes up a level, OPEN opens the selected folder, LOAD loads the selected file and closes the
  list, DONE closes it.

The top level lists the drives: SILO SAMPLES (the library), INTERNAL, and every USB or SSD drive the MPC has mounted.
A list opens where the group's sample is, or where you last looked. The list shows WAV, FLAC and AIFF files. Samples
are mixed to mono and can be up to 5 minutes long.

## PRESETS page

- **FACTORY PRESET / USER PRESET:** tap the card to open a list. Turning the knob follows the list; tap a row to load
  it. FACTORY and USER switch lists.
- **MPC's preset menu:** offers INIT PAD and the 41 factory presets.
- **SAVE:** opens the keyboard. The name can be 24 characters long; SHIFT switches to lower case. `<` and `>` pick
  the user slot (999 slots). The slot starts at the one the sound came from, otherwise the first free one. SAVE
  stores the preset; an empty name saves as "USER n".

A user preset stores every sound setting and the four samples. Projects store the same, and SILO 1.0 projects stay
loadable by every later version.

## MOTION page

Modulation has 8 routing slots. Each slot has a source, a destination and an amount. The sources are:

- LFO 1, LFO 2
- ENV 1, ENV 2
- VELOCITY, KEY
- MOD WHEEL, PRESSURE, PITCH BEND
- RANDOM (new for every grain)

There are 59 destinations, among them every group's position, size, density, spread, pitch, level, pan, morph and
cutoff, plus the filters, effects, LFO rates and scan speed. An amount of 1 moves a setting by half its range.

MOTION VIEW picks one of four views. Q-Links 9-16 take the names and values of the shown view's settings:

- **ROUTING:** the 8 slots, each showing its output live. Tap the left half of a slot to pick its source, or the
  right half to pick its destination (CANCEL leaves it as it was). Q-Links 9-16 set the amounts.
- **LFO:** two LFOs, each drawn over two cycles with its current point. Q-Links 9-16 set:
  - RATE: Hz, or note lengths in TEMPO and LOCK.
  - SHAPE: SINE, TRIANGLE, SAW UP, SAW DOWN, SQUARE, S&H, SMOOTH, DRIFT, COIN.
  - OFFSET: the start phase.
  - MODE: FREE, TEMPO, or LOCK (follows MPC's song position).

  Tap SHAPE or MODE to step it. RESTART restarts the LFO on each note. RANDOM sets whether the random LFO shapes give
  every group and note the same values or their own (SAME, LAYERS, NOTES).
- **ENV:** two modulation envelopes (A, D, S, R), each drawn with the newest note on it.
- **MAPS:** a map stores a whole routing setup (slots, LFOs, envelopes). There are 8 factory maps and 32 user maps
  (4 pages). Tap a map to load it. SAVE, then a user slot, stores the current setup. UNDO returns to the setup before
  the last load or save; tap it again to redo.

## SETTINGS page

- **BOTTOM PANEL** (for the sound pages):
  - OFF: lanes only.
  - AUTO: the cards slide up for 3 seconds when a knob of the page turns.
  - ALWAYS: the cards always show.
- **DIAGNOSTIC LOG:** shows the audio load (average and peak), the grains drawn and the voices playing, and writes
  them to `silo.log` once a second.

When the audio load gets high, SILO thins grain density on its own and brings it back when the load drops.

## On the MPC Sample (Melodee)

Copy the plugin folder to `Melodee/Plugins` on the card and the sample library to `Melodee/SILO/Samples`. User presets are
saved in `Melodee/SILO/User Presets`.

- K1-K3: the three settings shown. An orange mark is where the knob sits until it reaches the value.
- Wheel: the next three settings. - / +: the next section (main, filter, delay, reverb, routes, LFOs, envelopes, then groups 1-4, presets). Both stop at the first and last.
- SHIFT + wheel: the outlined setting in single steps.
- Push, in a group: its sample list. Wheel: choose (a file loads after half a second); push: load, or open a folder; -: up; +: close.
- Push, elsewhere: the presets. Wheel and push: load; -: save (over the one loaded, or as a new one); +: close.
- Top right: the notes playing, or CPU while SILO plays fewer grains to keep up.
