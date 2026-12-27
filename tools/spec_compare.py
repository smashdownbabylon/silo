#!/usr/bin/env python3
"""SILO: how much of the spec (v0.15.4's behaviour) a build matches. Compares two spec_dump outputs by key and position.
   spec_compare.py spec/v0.15.4_display.tsv <new dump>    prints per-page match counts and the first mismatches; never fails (a progress meter)"""
import sys, collections
def load(p):
    d, init = {}, {}
    for l in open(p, errors="replace"):
        f = l.rstrip("\n").split("\t")
        if l.startswith("#init") and len(f) >= 6: init[f[2]] = (f[3], f[5]); continue
        if l.startswith("#") or len(f) < 5: continue
        d[(f[1], f[3])] = (f[2], f[4])
    return d, init
ref, rinit = load(sys.argv[1]); new, ninit = load(sys.argv[2])
per = collections.defaultdict(lambda: [0, 0]); miss = []
for (k, x), (nm, txt) in ref.items():
    got = new.get((k, x)); per[k][1] += 1
    if got and got[1] == txt: per[k][0] += 1
    elif len(miss) < 12: miss.append("%s @%s: want %r, got %r" % (k, x, txt, got[1] if got else None))
keys_ok = sum(1 for k in per if per[k][0] == per[k][1])
tot = sum(v[1] for v in per.values()); ok = sum(v[0] for v in per.values())
names = sum(1 for k, (n, _) in rinit.items() if k in ninit and ninit[k][0] == n)
inits = sum(1 for k, (_, t) in rinit.items() if k in ninit and ninit[k][1] == t)
gone = sorted(k for k in rinit if k not in ninit)
print("spec: %d of %d readings match (%d of %d parameters fully); names %d/%d; new-instance text %d/%d" % (ok, tot, keys_ok, len(per), names, len(rinit), inits, len(rinit)))
print("not in this build (dropped by design?): %s" % (", ".join(gone) or "none"))
for m in miss: print("  " + m)
