# SILO

A granular instrument plugin (VST2, AArch64) for the Akai MPC XL, and for the MPC Sample running
[Melodee](https://github.com/keremimo/melodee-sample). By helmz.stu, MIT licence.

![SILO's GRAIN page: four sample lanes above the page's sixteen settings](docs/grain.png)

SILO plays four samples at once. Each group cuts its sample into grains, 5 ms to 5 s long and up to 1000 a second, and
plays them as a cloud, a scan through the sample, or a pulse locked to the MPC's tempo.

- **TONE:** one grain per cycle of the note, so any sound becomes a pitched voice with its own formant.
- **Grain shapes:** a soft window, a full envelope per grain, or 64 drawn shapes with morphing between them.
- **Grain algorithms:** pitch and length that step, wander, repeat or follow the sample's level.
- **Filters and effects:** a filter per group, a main filter (five models), delay and reverb.
- **Modulation:** 2 LFOs, 2 envelopes and 8 routings to 59 destinations, edited on the screen.
- **Its own screen:** live waveforms and grains, with touch, Q-Links and the data wheel. On the MPC Sample, a page played
  with K1-K3 and the encoder.

Everything about playing it is in [MANUAL.md](MANUAL.md).

## Status

- **Source only for now:** there is no ready-made download yet; build it as below.
- **Factory presets are not included.** The author's use samples from a personal library that can't be shared. SILO starts
  on INIT PAD, and you bring your own samples.
- **Tested:** 1.1.3 on the MPC Sample in Melodee, and 1.0.0 on the MPC XL (MPC 3.11). 1.1.3 is not yet checked on the XL.
  Other MPC models are untested.

## Build

Needs a Unix shell, git, a C compiler for the host tools and Python 3. Zig, installed by pip, does the AArch64 build.

```sh
tools/fetch_third_party.sh
python3 -m venv build/venv && build/venv/bin/pip install pillow numpy pyelftools ziglang==0.17.1
VERSION=1.1.3 ./build.sh
```

This makes `build/package-xl/helmz.stu - VST - SILO/` for the MPC XL and `build/package-sample/helmz.stu - VST - SILO/` for the
MPC Sample. Any `.silo` files in a `presets/` folder are built in as factory presets.

## Install

- **MPC XL** (MPC OS 3.10.1 or later): turn on **Preferences > Enhancements > External Plugin Support**, copy the
  `package-xl` folder into a folder named `VST2 Plugins` at the root of an MPC drive, and restart MPC.
- **MPC Sample:** copy the `package-sample` folder into `Melodee/Plugins` on the card.

**Samples:** SILO is silent until it has some. On the XL, put them in a `Samples` folder inside the plugin folder, or name
another folder on the `samples=` line of `silo_paths.conf`. On the MPC Sample they go in `Melodee/SILO/Samples`. Three files
in a `Default` folder in there become INIT PAD's sound. Or load any file from the SAMPLES page.

To update, remove SILO from every track first. Never copy over a `.so` that is loaded.

## Tests

```sh
VERSION=1.1.3 tools/suite.sh             # in an arm64 container; needs Docker
SAMPLES=<library> tests/sample/run.sh    # the MPC Sample page in a test host, under sanitizers; needs a Default/ with 3+ files
tools/render_ui.sh                       # the screen pages as PNGs in build/ui; needs Docker
```

The MPC Sample test's thread-sanitizer run currently reports data races in the audio-load meter and so exits as a failure; its
own checks pass.

The suite also runs the inMusic Plugin SDK's `host_sim` if you have built it to `build/tools/host_sim-aarch64`.

How the engine behaves is written down in [spec/ENGINE.md](spec/ENGINE.md). Projects saved with SILO 1.0 must load in every
later version (`tests/fixtures/project_v1.0.txt`).

## Origin and licence

SILO was inspired by L'Cronx's [AMGR](https://github.com/sunskiefer/AMGR) and began as a port of it to the MPC XL. SILO 1.0
is a rewrite that leaves AMGR's code out; it is not affiliated with AMGR or its author.

MIT, see [LICENSE](LICENSE). Third-party parts are listed in [THIRD_PARTY_NOTICES.txt](THIRD_PARTY_NOTICES.txt), with their
licences in `licenses/`. MPC is a trademark of inMusic Brands; this project is not affiliated with Akai, inMusic or Melodee.
