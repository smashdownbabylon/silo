#!/usr/bin/env bash
# SILO for Gen2 MPCs (MPC XL / Live III, MPC OS >= 3.10.1): AArch64 build + "VST2 Plugins" folder package.
#   VERSION=0.0.1 ./build.sh     -> build/aarch64/silo-arm64.so, build/package-xl/<plugin folder>/
# Target per the inMusic SDK's plugin-folder format: aarch64-linux-gnu, armv8-a, glibc symbols <= 2.39 (2.31 used), deps only
# libc/libm/libpthread/libdl, exports only VSTPluginMain.
# Needs: tools/fetch_third_party.sh run once; build/venv with pillow numpy pyelftools ziglang==0.17.1:
#   python3 -m venv build/venv && build/venv/bin/pip install pillow numpy pyelftools ziglang==0.17.1
set -euo pipefail
cd "$(dirname "$0")"
MPC_VST="${MPC_VST:-$PWD/third_party/mpc-vst-plugins}"
PY="${PY:-$PWD/build/venv/bin/python}"
ZIG="${ZIG:-$PY -m ziglang}"
VERSION="${VERSION:?set VERSION, e.g. 0.0.1}"
[ ! -f local.sh ] || . ./local.sh   # optional, this machine's own: XL_SAMPLES=<the sample library's folder on the XL>
NAME="helmz.stu - VST - SILO"
# factory presets: factory/presets with the samples tools/make_factory_samples.py makes, unless there is a presets/ folder of your own
PRESETS="${PRESETS:-$([ -d presets ] && echo presets || echo factory/presets)}"; export PRESETS
mkdir -p build/tools build/aarch64
"$PY" tools/gen_params.py
"$PY" tools/gen_font.py
[ -f layout.conf ] || : > layout.conf   # a first build: gen_layout writes it below
"$PY" "$MPC_VST/tools/gen_vst.py" vst.json --params-h > build/gen_vst.log 2>&1 || { cat build/gen_vst.log; echo "gen_vst --params-h failed" >&2; exit 1; }   # gen_layout reads the parameter names
cc -O1 -w -Ibuild -Isrc tools/gen_layout.c src/silo_ui.c src/silo_gfx.c src/silo_overlay.c -lm -o build/tools/gen_layout
build/tools/gen_layout build/ui_cards.json   # the skin's touch areas and markers (tools/skin_post.py, run by gen_vst)
[ -x build/tools/shadow_art ] || cc -O2 -w -I"$MPC_VST/tools/vendor/force-shadow/tools" -x c -o build/tools/shadow_art "$MPC_VST/tools/shadow_art.c" -lm
rm -rf build/skin build/params.h build/pluginlist-entry.xml
SHADOW_ART="$PWD/build/tools/shadow_art" "$PY" "$MPC_VST/tools/gen_vst.py" vst.json > build/gen_vst.log 2>&1 || { cat build/gen_vst.log; echo "gen_vst failed" >&2; exit 1; }
[ -f build/params.h ] && [ -d "build/skin/$NAME/Plugin Skins" ] || { cat build/gen_vst.log; echo "gen_vst made no params.h / skin" >&2; exit 1; }
TGT="-target aarch64-linux-gnu.2.31 -mcpu=generic -ffp-contract=off"
COMMON="-O2 -fPIC -fvisibility=hidden -ffunction-sections -fdata-sections -DNDEBUG -Wall -Wno-unused-function -std=gnu11"
INC="-Ibuild -Isrc -I$MPC_VST -I$MPC_VST/wrapper -Ithird_party -Ithird_party/stb -Ithird_party/dr_libs"
OBJS=""
for f in src/silo_engine.c src/silo_core.c src/silo_mod.c src/silo_fx.c src/silo_preset.c src/silo_shapes.c src/silo_sample.c src/silo_display.c src/silo_screen.c src/silo_browse.c src/silo_log.c src/silo_overlay.c src/silo_ui.c src/silo_gfx.c src/silo_small.c src/silo_vst2_entry.c; do   # silo_vst2_entry.c includes the wrapper
  o="build/aarch64/$(echo "$f" | tr / _).o"
  W=""; case $f in src/silo_vst2_entry.c|src/silo_sample.c) W="-w";; esac   # upstream code (the wrapper, dr_libs inside silo_sample.c) as upstream compiles it
  $ZIG cc $TGT $COMMON $W $INC -c "$f" -o "$o"
  OBJS="$OBJS $o"
done
printf '{\n  global: VSTPluginMain;\n  local: *;\n};\n' > build/aarch64/exports.map
rm -f build/aarch64/silo-arm64.so
$ZIG cc $TGT -shared -fPIC -Wl,--no-undefined -Wl,--version-script=build/aarch64/exports.map -Wl,--gc-sections -Wl,-s $OBJS -lm -ldl -lpthread -o build/aarch64/silo-arm64.so
PKG="build/package-xl/$NAME"
rm -rf build/package-xl && mkdir -p "$PKG"
cp -r "build/skin/$NAME/." "$PKG/"
cp build/aarch64/silo-arm64.so "$PKG/"
IFS=. read -r MA MI PA <<< "$VERSION"
cat > "$PKG/plugin.json" <<JSON
{
  "name": "SILO",
  "manufacturer": "helmz.stu",
  "version": "$VERSION",
  "format": "vst2",
  "kind": "instrument",
  "uid": "SiLo",
  "category": "Synth",
  "numInputs": 0,
  "numOutputs": 2,
  "file64": "silo-arm64.so",
  "description": "SILO $VERSION, a granular instrument for the MPC XL (AArch64), by helmz.stu.",
  "license": "MIT"
}
JSON
printf '<?xml version="1.0" encoding="utf-8"?>\n<plugincontent version="1.0">\n    <version>%s.%s.%s.0</version>\n    <uiversion>0.1.0.0</uiversion>\n</plugincontent>\n' "$MA" "${MI:-0}" "${PA:-0}" > "$PKG/version.xml"
mkdir -p "$PKG/Presets" && cp "$PRESETS"/*.silo "$PKG/Presets/"
FS=build/factory-samples
if [ "$PRESETS" = factory/presets ]; then
  XL_SAMPLES=""   # they are in the package
  if [ ! -f $FS/.done ] || [ factory/sounds.jsonl -nt $FS/.done ] || [ tools/make_factory_samples.py -nt $FS/.done ]; then rm -rf $FS && "$PY" tools/make_factory_samples.py $FS && touch $FS/.done; fi
  mkdir -p "$PKG/Samples" && cp -R $FS/* "$PKG/Samples/"
fi
# the XL: the sample library (XL_SAMPLES, else the Samples folder beside the plugin); user presets in MPC Documents, outside the plugin folder
if [ -n "${XL_SAMPLES:-}" ]; then SL="samples=$XL_SAMPLES"; else SL="#samples=/media/<your drive>/SILO Samples"; fi
printf '# SILO paths (MPC XL). samples: the sample library. user: user presets\n%s\nuser=/nvme/MPC Documents/SILO/User Presets\n' "$SL" > "$PKG/silo_paths.conf"
cp LICENSE "$PKG/LICENSE.txt"
cp licenses/LICENSE-*.txt "$PKG/"
cp THIRD_PARTY_NOTICES.txt MANUAL.md "$PKG/"
# the same plugin for the MPC Sample in Melodee: samples and user presets on its card, the XL's overlay off
SPKG="build/package-sample/$NAME"
rm -rf build/package-sample && mkdir -p build/package-sample && cp -R "$PKG" "$SPKG"
# Melodee runs plug-ins from a copy in memory, so the samples go on the card beside them, not in the plugin folder
[ ! -d "$SPKG/Samples" ] || { mkdir -p build/package-sample/SILO && mv "$SPKG/Samples" build/package-sample/SILO/; }
printf '# SILO on the MPC Sample (Melodee). samples: the sample library. user: user presets\nsamples=/media/MPC Sample/Melodee/SILO/Samples\nuser=/media/MPC Sample/Melodee/SILO/User Presets\n' > "$SPKG/silo_paths.conf"
: > "$SPKG/overlay.off"
echo "-> $PKG, build/aarch64/silo-arm64.so"
