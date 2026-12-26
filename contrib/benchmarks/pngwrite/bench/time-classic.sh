#!/bin/bash
# Alternate shared libraries inside one process using the 60 held-out files.
# time-classic.sh SERIES OLD_SOURCE OLD_BUILD NEW_BUILD IMAGES OUT [PORTABLE_BUILD]
set -euo pipefail
here=$(dirname "$(realpath "$0")")
v=$1
src=$2
old=$3
new=$4
images=$5
out=$6
mkdir -p "$out"
exe=$(mktemp)
trap 'rm -- "$exe"' EXIT
"${CC:-cc}" -O3 -I"$src" -I"$old" "$here/same-process.c" "$old/libpng$v.a" \
    -Wl,--exclude-libs,ALL -lz -lm -ldl -o "$exe"
mapfile -t locked < <(python3 - "$here/../manifest.csv" "$images" <<'PY'
import csv
import sys
from pathlib import Path

for r in csv.DictReader(open(sys.argv[1])):
    if r["split"] == "test":
        print(Path(sys.argv[2]) / (r["id"] + ".png"))
PY
)
test "${#locked[@]}" -eq 60
taskset -c "${CPU:-1}" "$exe" "$old/libpng$v.so" "$new/libpng$v.so" scans 15 \
    "${locked[@]}" > "$out/classic$v.csv"
if [[ -n ${7:-} ]]; then
    taskset -c "${CPU:-1}" "$exe" "$7/libpng$v.so" "$new/libpng$v.so" scans 15 \
        "${locked[@]}" > "$out/portable$v.csv"
fi
