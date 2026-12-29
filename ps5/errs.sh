#!/bin/bash
# errs.sh <log> [target...]: builds, keeps going, and lists distinct errors
P=$(cd "$(dirname "$0")/.." && pwd); log=$P/$1; shift
timeout 110 ninja -C $P/build/ps5-rex -k 0 -j 16 "$@" > $log 2>&1; echo "ninja $?"
grep -E 'error:|undefined' $log | sed 's/.*rexglue-sdk\///' | sort | uniq -c | sort -rn | cut -c1-240 | head -${N:-70}; tail -1 $log | cut -c1-200
