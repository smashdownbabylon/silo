#!/usr/bin/env python3
"""v0.15.3: judge a host_sim report against tools/hostsim_known.txt (the by-design FAILs, with reasons).
   check_hostsim.py <host_sim output> [known list]      exit 0 = no FAIL outside the list (WARN lines are shown, never fail)"""
import re, sys, os
out = open(sys.argv[1], errors="replace").read().splitlines()
known_path = sys.argv[2] if len(sys.argv) > 2 else os.path.join(os.path.dirname(__file__), "hostsim_known.txt")
known = []
for l in open(known_path):
    if l.strip() and not l.startswith("#"):
        rx, why = l.rstrip("\n").split("\t", 1)
        known.append((re.compile(rx), why))
fails = [l[6:] for l in out if l.startswith("FAIL  ")]
warns = [l[6:] for l in out if l.startswith("WARN  ")]
sweep = [f for f in fails if re.match(r'param \d+ ".*": set ', f)]
state = [f for f in fails if re.match(r'param \d+ ".*": saved ', f)]
def allowed(f):
    for rx, why in known:
        if rx.search(f): return why
    return None
bad, ok = [], []
for f in fails:
    m = re.match(r"parameter sweep: (\d+) of \d+ setParameter calls did not round-trip", f)
    if m:
        n = int(m.group(1))
        if n <= 5 and n == len(sweep) and all(allowed(s) for s in sweep): ok.append((f, "counts only the allowed lines above"))
        else: bad.append(f)
        continue
    m = re.match(r"state round-trip: (\d+) parameter\(s\) did not come back", f)
    if m:
        n = int(m.group(1))
        if n <= 5 and n == len(state) and all(allowed(s) for s in state): ok.append((f, "counts only the allowed lines above"))
        else: bad.append(f)
        continue
    why = allowed(f)
    if why: ok.append((f, why))
    else: bad.append(f)
for f, why in ok: print("known  %s\n         (%s)" % (f, why))
for w in warns: print("WARN   %s" % w)
for f in bad: print("NEW    %s" % f)
res = [l for l in out if l.startswith("Result:")]
print("host_sim: %s; by design %d, new %d -> %s" % (res[0] if res else "no result line", len(ok), len(bad), "PASS" if not bad and res else "FAIL"))
sys.exit(0 if not bad and res else 1)
