#!/bin/bash
# SILO: draw every screen page offline (tools/render_ui.c) in the arm64 container, as PNGs in build/ui/. After build.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
PY="${PY:-$PWD/build/venv/bin/python}"; ZIG="${ZIG:-$PY -m ziglang}"; MPC=third_party/mpc-vst-plugins; W=build/ui
rm -rf "$W" && mkdir -p "$W"
[ -f build/alike/tone_clean.wav ] || { mkdir -p build/alike; "$PY" tools/make_test_samples.py build/alike; }
cp build/alike/tone_clean.wav build/alike/perc.wav build/alike/tone.wav "$W/"
mkdir -p "$W/Presets"; PRESETS="${PRESETS:-$([ -d presets ] && echo presets || echo factory/presets)}"; cp "$PRESETS"/*.silo "$W/Presets/"   # the factory list (PRESETS page)
mkdir -p "$W/Pads" "$W/Textures" && cp build/alike/perc.wav "$W/Pads/" && cp build/alike/tone.wav "$W/Textures/"   # folders for the sample list
I="-Isrc -Ibuild -I$MPC -I$MPC/wrapper -Ithird_party -Ithird_party/stb -Ithird_party/dr_libs"
$ZIG cc -target aarch64-linux-gnu.2.31 -O1 -w -std=gnu11 $I tools/render_ui.c src/silo_core.c src/silo_mod.c src/silo_fx.c src/silo_preset.c src/silo_shapes.c \
  src/silo_display.c src/silo_sample.c src/silo_screen.c src/silo_browse.c src/silo_log.c src/silo_overlay.c src/silo_ui.c src/silo_gfx.c -lm -ldl -lpthread -o "$W/render_ui-aarch64"
docker run --rm --platform linux/arm64 -v "$PWD/$W":/work -w /work debian:bookworm ./render_ui-aarch64 /work tone_clean.wav perc.wav tone.wav tone_clean.wav
"$PY" - "$W" <<'PYEOF'
import sys, glob, os
from PIL import Image
for p in sorted(glob.glob(sys.argv[1] + "/*.ppm")):
    Image.open(p).save(p[:-4] + ".png"); os.remove(p)
print("pngs in", sys.argv[1])
PYEOF
