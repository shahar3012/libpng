#!/bin/bash
# Compile the two changed translation units for per-function frame estimates.
# Usage: stack.sh PAIRS_ROOT PREVIOUS_ROOT OUT
set -euo pipefail
pairs=$(realpath "$1")
previous=$(realpath "$2")
mkdir -p "$3"
out=$(realpath "$3")
echo 'series,build,compiler,source,function,bytes,category' > "$out/frames.csv"
for v in 18 16; do
    pair=$pairs/v$v
    opts=()
    if [[ $v == 16 ]]; then opts=(-DPNG_INTEL_SSE_OPT=1); fi
    for tag in parent previous candidate; do
        src=$pair/$tag
        if [[ $tag == previous ]]; then src=$previous/v$v/src-parent; fi
        for cc in gcc clang-19; do
            for unit in pngwutil pngwtran; do
                object=$out/$v-$tag-$cc-$unit
                "$cc" -O3 -DNDEBUG -fstack-usage "${opts[@]}" -I"$src" \
                    -I"$pair/parent-build" -c "$src/$unit.c" -o "$object.o"
                test -s "$object.su"
                awk -F '\t' -v id="$v,$tag,$cc,$unit.c," '
                  NF==3 { sub(/^.*:/, "", $1); gsub(/,/, " ", $3); print id $1 "," $2 "," $3 }
                ' "$object.su" >> "$out/frames.csv"
            done
        done
    done
done
