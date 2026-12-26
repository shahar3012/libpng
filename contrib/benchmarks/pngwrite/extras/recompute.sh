#!/bin/bash
# Rebuild the follow-up statistics. The original images are not required.
# Usage: bash extras/recompute.sh NEW_DIR
set -euo pipefail
here=$(dirname "$(realpath "$0")")
root=$(dirname "$here")
mkdir "$1"
work=$(realpath "$1")
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
(cd "$here" && sha256sum -c --quiet sha256sums.txt)
for group in pgo auto portable level1; do
    d=$work/$group
    mkdir -p "$d/raw"
    cp "$root/manifest.csv" "$d/manifest.csv"
    if [[ $group == pgo ]]; then
        src=$here/raw
        results=$here/measurements
    else
        src=$here/previous/$group
        results=$src
    fi
    for v in 18 16; do
        gzip -cd "$src/all$v.csv.gz" > "$d/raw/all$v.csv"
    done
    python3 "$root/bench/summarize.py" "$d"
    diff -u "$results/default.csv" "$d/stats/default.csv"
    diff -u "$results/per-image.csv" "$d/stats/per-image.csv"
    echo "$group reproduced"
done
for group in fixed-sub previous/shared; do
    d=$work/$group
    mkdir -p "$d/raw/paired"
    for v in 18 16; do
        gzip -cd "$here/$group/classic$v.csv.gz" > "$d/raw/paired/classic$v.csv"
    done
    python3 "$root/bench/paired-dso.py" "$d"
    diff -u "$here/$group/paired-dso.csv" "$d/stats/paired-dso.csv"
    diff -u "$here/$group/paired-by-file.csv" "$d/stats/paired-by-file.csv"
    echo "$group reproduced"
done
