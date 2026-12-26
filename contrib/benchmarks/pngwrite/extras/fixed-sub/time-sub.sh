#!/bin/bash
# Recheck fixed Sub at the default compression level with alternating calls.
# time-sub.sh BENCHMARK_ROOT SERIES OLD_SOURCE OLD_BUILD NEW_BUILD IMAGES OUT
set -euo pipefail
here=$(realpath "$1")/bench
shift
v=$1
src=$2
old=$3
new=$4
images=$5
out=$6/raw/paired
mkdir -p "$out"
tmp=$(mktemp -d)
trap 'rm -rf -- "$tmp"' EXIT
exe="$tmp/sub"
# Reuse the classic timer and its analysis, changing only the filter.
python3 - "$here/same-process.c" "$tmp/sub.c" <<'PY'
import sys
from pathlib import Path

source = Path(sys.argv[1]).read_text()
start = "   lib->png_write_info(p, i);"
assert source.count(start) == 1
Path(sys.argv[2]).write_text(source.replace(
    start, "   lib->png_set_filter(p, 0, PNG_FILTER_SUB);\n" + start
))
PY
"${CC:-cc}" -O3 -I"$src" -I"$old" "$tmp/sub.c" "$old/libpng$v.a" \
    -Wl,--exclude-libs,ALL -lz -lm -ldl -o "$exe"
mapfile -t locked < <(python3 - "$here/../manifest.csv" "$images" <<'PY'
import csv
import hashlib
import sys
from pathlib import Path

for r in csv.DictReader(open(sys.argv[1])):
    if r["split"] == "test":
        f = Path(sys.argv[2]) / (r["id"] + ".png")
        if hashlib.sha256(f.read_bytes()).hexdigest() != r["sha256"]:
            raise SystemExit("Wrong file contents")
        print(f)
PY
)
test "${#locked[@]}" -eq 60
taskset -c "${CPU:-1}" "$exe" "$old/libpng$v.so" "$new/libpng$v.so" scans 15 \
    "${locked[@]}" > "$out/classic$v.csv"
python3 "$here/paired-dso.py" "$6"
echo "Series $v, 60 files, 15 pairs each, fixed Sub matched"
