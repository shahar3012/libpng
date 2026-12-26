#!/bin/bash
# Inspect compiler dispatch variants in an isolated test copy of pngwutil.c.
# Usage: check-vectors.sh SERIES SOURCE BUILD TEMP-DIR [variants...]
# Example on a capable x86 machine: ... native scalar sse2 avx2 avx512
set -euo pipefail
here=$(dirname "$(realpath "$0")")
v=$1
src=$2
build=$3
tmp=$4
shift 4
if [ $# = 0 ]; then set -- native scalar; fi
mkdir -p "$tmp"
for kind in "$@"; do
    echo "Series $v, $kind"
    for mode in guard oracle; do
       exe=$tmp/$kind-$mode
       python3 "$here/instrument.py" --series "$v" --variant "$kind" "--$mode" \
           "$src" "$build" "$exe"
       if [ "$mode" = oracle ]; then "$exe" --exhaustive; else "$exe"; fi
    done
done
