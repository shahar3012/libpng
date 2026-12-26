#!/bin/bash
# Reproduce the same-CPU paired measurements. Use a dedicated output
# directory per comparison. 'both' is a local label for the two passes
# over the image corpus with and without instrumentation.
# Usage: review-time.sh 18 BIN IMAGES OUTPUT [main|profile|both|kernels|widths|apps|controls|lab|system|confirm]
set -euo pipefail
here=$(dirname "$(realpath "$0")")
v=$1
case "$v" in 18|16) ;; *) echo "Expected 18 or 16" >&2; exit 2 ;; esac
bin=$(realpath "$2")
images=$(realpath "$3")
out=$4
suite=${5:-main}
cpu=${CPU:-1}
mkdir -p "$out/raw"
manifest="$here/../manifest.csv"
if [[ $suite == confirm ]]; then manifest="$here/../confirmation/manifest.csv"; fi
if [[ -f $out/manifest.csv ]]; then
    cmp "$manifest" "$out/manifest.csv"
else
    cp "$manifest" "$out/manifest.csv"
fi
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
args=(--cpu "$cpu" --passes 7 --shuffle 20261226 --manifest "$manifest")
measure() {
    local file=$1
    shift
    python3 "$here/paired.py" "$bin" "$images" "$out/raw/$file.csv" "${args[@]}" "$@"
}
case $suite in
    main|both)
        measure all"$v" --rotate --implementations parent scalar candidate
        if [[ $suite == both ]]; then measure profile"$v" --profile; fi
        ;;
    profile) measure profile"$v" --profile ;;
    confirm) measure all"$v" ;;
    kernels)
        # Use a different output directory for each series.
        # Only select extensions supported by the local CPU and OS.
        measure kernels --kernel --budget 131072 --rotate \
            --implementations parent scalar sse2 avx2 avx512 candidate
        ;;
    widths)
        measure all"$v" --split test --rotate \
            --implementations parent sse2 avx2 candidate
        ;;
    apps)
        for api in gd qt cv; do
            python3 "$here/paired.py" "$bin/$api" "$images" "$out/raw/apps/$api$v.csv" \
                "${args[@]}" --split test
        done
        ;;
    controls)
        for mode in level=0 level=1 filter=16 filter=128 simple image flush=13; do
            measure "controls/${mode/=/_}-$v" --split test "--flags=--$mode"
        done
        measure "controls/bgr-sub-fast$v" --split test '--flags=--bgr --filter=16 --level=1'
        ;;
    system)
        measure all"$v" --rotate --implementations parent filters source flags candidate
        ;;
    lab)
        measure all"$v" --split test --rotate --implementations parent filters flags previous candidate
        ;;
    *) echo "Unknown suite $suite" >&2; exit 2 ;;
esac
python3 "$here/summarize.py" "$out"
