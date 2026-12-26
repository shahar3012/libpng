#!/bin/bash
# profile-time.sh BENCHMARK_ROOT IMAGES PGO_OUTPUT NEW_TIMER_DIR
set -euo pipefail
root=$(realpath "$1")
images=$(realpath "$2")
pgo=$(realpath "$3")
out=$4
mkdir -p "$out/raw"
cp "$root/manifest.csv" "$out/manifest.csv"
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
for v in 18 16; do
    test -f "$pgo/v$v/checked"
    if [[ -f $out/complete$v ]]; then continue; fi
    python3 "$root/bench/paired.py" "$pgo/v$v/bin" "$images" "$out/raw/all$v.csv" \
        --cpu "${CPU:-1}" --passes 7 --shuffle 20261226 --rotate --split test \
        --implementations parent filters writer_pgo stock_pgo filtered_pgo combined candidate
    touch "$out/complete$v"
done
python3 "$root/bench/summarize.py" "$out"
