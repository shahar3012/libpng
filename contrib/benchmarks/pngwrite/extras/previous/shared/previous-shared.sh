#!/bin/bash
# previous-shared.sh BENCHMARK_ROOT IMAGES PREVIOUS_OUTPUT
# Compare earlier and proposed libpng shared libraries on the same images.
set -euo pipefail
root=$(realpath "$1")
images=$(realpath "$2")
old=$(realpath "$3")
out=$old/shared
mkdir -p "$out/raw/paired"
for v in 18 16; do
    d=$old/v$v
    test -f "$d/checked"
    if [[ -e "$out/done$v" ]]; then continue; fi
    for tag in parent candidate; do
        cmake --build "$d/$tag-auto" --target png_shared -j"${JOBS:-4}" > "$d/shared-$tag.log" 2>&1
        test -f "$d/$tag-auto/libpng$v.so"
    done
    bash "$root/bench/time-classic.sh" "$v" "$d/stock" "$d/parent-auto" \
        "$d/candidate-auto" "$images" "$out/raw/paired"
    touch "$out/done$v"
    echo "Series $v matched with both shared libraries"
done
python3 "$root/bench/paired-dso.py" "$out"
cat "$out/stats/paired-dso.csv"
