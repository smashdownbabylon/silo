#!/bin/bash
# SILO: every emulator check in one go, after build.sh. Compiles tests/test_*.c for aarch64, runs them, SDK host_sim and the spec
# dump in an arm64 Debian container (Docker), judges host_sim against tools/hostsim_known.txt and the ELF against the XL's
# rules, and prints how much of the spec (spec/v0.15.4_display.tsv) the build matches (a progress meter, never a failure).
#   tools/suite.sh      -> build/suite/out_*.txt; exit 0 = tests pass, ELF ok, host_sim has no FAIL outside the known list
# host_sim runs if build/tools/host_sim-aarch64 is there (built from the inMusic Plugin SDK's tools/host-sim); without it that part is skipped.
set -uo pipefail
cd "$(dirname "$0")/.."
PRESETS="${PRESETS:-$([ -d presets ] && echo presets || echo factory/presets)}"
PY="${PY:-$PWD/build/venv/bin/python}"; ZIG="${ZIG:-$PY -m ziglang}"; MPC=third_party/mpc-vst-plugins; W=build/suite
rm -rf "$W" && mkdir -p "$W"
HS=1; cp build/tools/host_sim-aarch64 "$W/" 2>/dev/null || { HS=0; echo "no build/tools/host_sim-aarch64: its checks are skipped"; }
cp params.json "$W/" && cp -r tests/fixtures "$W/fixtures" && cp -r "build/package-xl/helmz.stu - VST - SILO" "$W/pkg" || exit 2
: > "$W/cc.log"
I="-Isrc -Ibuild -I$MPC -I$MPC/wrapper -Ithird_party -Ithird_party/stb -Ithird_party/dr_libs"
for t in tests/test_*.c; do
  n=$(basename "$t" .c)
  $ZIG cc -target aarch64-linux-gnu.2.31 -O1 -Wall -Wno-unused-function -std=gnu11 $I "$t" src/silo_core.c src/silo_mod.c src/silo_fx.c src/silo_preset.c src/silo_shapes.c src/silo_display.c src/silo_screen.c src/silo_browse.c src/silo_log.c src/silo_overlay.c src/silo_ui.c src/silo_gfx.c src/silo_small.c -w src/silo_sample.c -lm -ldl -lpthread -o "$W/$n-aarch64" >> "$W/cc.log" 2>&1 || { echo "COMPILE FAIL $n (build/suite/cc.log)"; exit 2; }
done
$ZIG cc -target aarch64-linux-gnu.2.31 -O1 -w tools/spec_dump.c -ldl -lm -o "$W/spec_dump-aarch64" >> "$W/cc.log" 2>&1 || { echo "COMPILE FAIL spec_dump"; exit 2; }
"$PY" tools/check_elf_xl.py build/aarch64/silo-arm64.so > "$W/out_elf.txt" 2>&1; erc=$?; echo "ELF $([ $erc -eq 0 ] && echo PASS || echo FAIL)"
docker run --rm --platform linux/arm64 -e SILO_NFAC="$(find "$PRESETS" -name '*.silo' 2>/dev/null | wc -l | tr -d ' ')" -v "$PWD/$W":/work -v "$PWD/tools":/tools:ro debian:bookworm bash /tools/suite_in_container.sh; trc=$?
hrc=0; [ $HS = 0 ] || { python3 tools/check_hostsim.py "$W/out_hostsim.txt"; hrc=$?; }
python3 tools/spec_compare.py spec/v0.15.4_display.tsv "$W/spec_new.tsv" | tee "$W/out_spec.txt" | head -6
ok=$([ $trc -eq 0 ] && [ $hrc -eq 0 ] && [ $erc -eq 0 ] && echo 1 || echo 0)
[ $ok = 1 ] && echo "SUITE PASS" || echo "SUITE FAIL (tests failed: $trc, host_sim: $([ $hrc -eq 0 ] && echo ok || echo new FAIL lines), ELF: $([ $erc -eq 0 ] && echo ok || echo FAIL))"
[ $ok = 1 ]
