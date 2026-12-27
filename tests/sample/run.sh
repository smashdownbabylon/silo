#!/usr/bin/env bash
# The MPC Sample page in a test host (tests/sample/host.c), under address/undefined and thread sanitizers at the same time.
#   tests/sample/run.sh     (after ./build.sh; pictures in build/sample/*/shots; SAMPLES=<another library with Default/>)
#   ... run.sh bench: how long a draw takes, no sanitizers
set -euo pipefail
cd "$(dirname "$0")/../.."
: "${SAMPLES:=$PWD/build/factory-samples}"
M=third_party/mpc-vst-plugins I="-Ibuild -Isrc -I$M -I$M/wrapper -Ithird_party -Ithird_party/stb -Ithird_party/dr_libs -w -std=gnu11 -g"
SRC="src/silo_engine.c src/silo_core.c src/silo_mod.c src/silo_fx.c src/silo_preset.c src/silo_shapes.c src/silo_sample.c src/silo_display.c src/silo_screen.c src/silo_browse.c src/silo_log.c src/silo_overlay.c src/silo_ui.c src/silo_gfx.c src/silo_small.c src/silo_vst2_entry.c"
PRESETS="${PRESETS:-$([ -d presets ] && echo presets || echo factory/presets)}"
export SILO_NFAC=$(find "$PRESETS" -name '*.silo' 2>/dev/null | wc -l | tr -d ' ')
one() {   # name, compiler flags, host arguments
  local d="$PWD/build/sample/$1"; rm -rf "$d"; mkdir -p "$d/plug/Presets" "$d/shots"; [ "$SILO_NFAC" = 0 ] || cp "$PRESETS"/*.silo "$d/plug/Presets/"
  printf 'samples=%s\nuser=%s\n' "$SAMPLES" "$d/user" > "$d/plug/silo_paths.conf"
  cc $I $2 -fvisibility=hidden -shared -fPIC -o "$d/plug/silo.so" $SRC -lm -lpthread
  cc $I $2 -o "$d/host" tests/sample/host.c -lm
  "$d/host" "$d/plug/silo.so" "$d/shots" ${3:-} > "$d/out.txt" 2>&1 && r=PASS || r=FAIL
  echo "== $1 $r"; tail -30 "$d/out.txt"; [ $r = PASS ]
}
if [ "${1:-}" = bench ]; then one bench -O2 bench; exit; fi
one asan "-O1 -fsanitize=address,undefined" & a=$!
one tsan "-O1 -fsanitize=thread" & b=$!
rc=0; wait $a || rc=1; wait $b || rc=1; exit $rc
