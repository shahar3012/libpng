#!/bin/bash
# Compare downstream RGBA decoding of actual parent and candidate outputs.
# Usage: time-decode.sh SERIES OLD_SOURCE OLD_BUILD NEW_BUILD BIN IMAGES OUT
set -euo pipefail
here=$(dirname "$(realpath "$0")")
v=$1
src=$2
old=$3
new=$4
bin=$5
images=$6
out=$7
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
mkdir -p "$out" "$work/parent" "$work/candidate"
"${CC:-cc}" -O3 -I"$src" -I"$old" "$here/same-process.c" "$old/libpng$v.a" \
    -Wl,--exclude-libs,ALL -lz -lm -ldl -o "$work/compare"
mapfile -t locked < <(python3 - "$here/../manifest.csv" "$images" <<'PY'
import csv
import sys
from pathlib import Path

for row in csv.DictReader(open(sys.argv[1])):
    if row['split'] == 'test':
        print(Path(sys.argv[2]) / (row['id'] + '.png'))
PY
)
test "${#locked[@]}" -eq 60
for kind in parent candidate; do
    "$bin/$kind" "--dir=$work/$kind" "${locked[@]}" > "$work/$kind.csv"
done
diff -rq "$work/parent" "$work/candidate"
taskset -c "${CPU:-1}" "$work/compare" "$old/libpng$v.so" "$new/libpng$v.so" decode 15 \
    "$work/candidate/"*.png > "$out/decode$v.csv"
