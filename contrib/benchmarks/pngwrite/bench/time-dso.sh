#!/bin/bash
# Compare a pair of independently loaded same-series shared objects.
# time-dso.sh SERIES PARENT_SOURCE PARENT_BUILD FILTER_ONLY_SO FINAL_BUILD IMAGES OUT
set -euo pipefail
here=$(dirname "$(realpath "$0")")
v=$1
src=$2
old=$3
filters=$4
new=$5
images=$6
out=$7
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$out"
"${CC:-cc}" -O3 -I"$src" -I"$old" "$here/same-process.c" "$old/libpng$v.a" \
    -Wl,--exclude-libs,ALL -lz -lm -ldl -o "$work/compare"
mapfile -t validation < <(python3 - "$here/../manifest.csv" "$images" <<'PY'
import csv
import sys
from pathlib import Path

for r in csv.DictReader(open(sys.argv[1])):
    if r['color'] == '6' and r['split'] == 'validation':
        print(Path(sys.argv[2]) / (r['id'] + '.png'))
PY
)
test "${#validation[@]}" -eq 31
taskset -c "${CPU:-1}" "$work/compare" "$old/libpng$v.so" "$new/libpng$v.so" scans 41 \
    "$images/"{301,303,304,305,306}.png > "$out/scans$v.csv"
taskset -c "${CPU:-1}" "$work/compare" "$filters" "$new/libpng$v.so" bgra 15 \
    "${validation[@]}" > "$out/bgra$v.csv"
