#!/bin/bash
# SILO: the emulator run inside an arm64 Debian container (tools/suite.sh starts it). /work: test binaries, pkg/ (the package),
# spec_dump, params.json. One line per test; out_<name>.txt each.
cd /work
fails=0
for t in test_*-aarch64; do
  n=${t#test_}; n=${n%-aarch64}
  SILO_NO_SCREEN=1 ./$t /tmp/s_$n > "out_$n.txt" 2>&1; rc=$?   # unit tests: no overlay thread (host_sim below runs it)
  if [ $rc -eq 0 ]; then echo "PASS $n"; else echo "FAIL $n (rc $rc)"; fails=$((fails+1)); fi
done
[ ! -f host_sim-aarch64 ] || { ./host_sim-aarch64 pkg/silo-arm64.so test > out_hostsim.txt 2>&1; echo "host_sim rc $? (judged outside by check_hostsim.py)"; }
./spec_dump-aarch64 pkg/silo-arm64.so params.json > spec_new.tsv 2> out_spec_dump.txt || echo "spec_dump failed (see out_spec_dump.txt)"
echo "tests failed: $fails"
exit $fails
