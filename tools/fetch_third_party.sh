#!/bin/bash
# SILO: third_party/ at the revisions THIRD_PARTY_REVISIONS.txt pins (not committed; fetched).
#   tools/fetch_third_party.sh            from GitHub
#   SRC=<dir with clones> tools/fetch_third_party.sh   from local clones (same names), e.g. another checkout's third_party
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p third_party
while read -r name url rev _; do
  [ -z "$name" ] && continue
  d="third_party/$name"
  if [ ! -d "$d/.git" ]; then if [ -n "${SRC:-}" ]; then git clone -q "$SRC/$name" "$d"; else git clone -q "$url" "$d"; fi; fi
  git -C "$d" fetch -q origin "$rev" 2>/dev/null || true
  git -C "$d" checkout -q "$rev"
  echo "$name $(git -C "$d" rev-parse --short HEAD)"
done < THIRD_PARTY_REVISIONS.txt
