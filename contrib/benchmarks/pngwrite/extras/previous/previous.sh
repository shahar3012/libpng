#!/bin/bash
# Rebuild and compare two revisions of the proposed writer, without changing zlib.
# Usage: previous.sh BENCHMARK_DIR LIBPNG_GIT IMAGES WORK_DIR
set -euo pipefail
root=$(realpath "$1")
gitdir=$(realpath "$2")
images=$(realpath "$3")
mkdir -p "$4"
out=$(realpath "$4")
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
jobs=${JOBS:-4}
for v in 18 16; do
    case $v in
        18)
            old=c852d3f37dda2397da6008c265d0bea72d54b1f3
            new=99dec268082ab72539ac7528809fb6c5a28f210c
            stock=cd08bc1a156bbea2a981977936c7405d985a06f6
            ;;
        16)
            old=4ebb5092f4a18712eb064f4c7e7a26e7125bcf64
            new=29c71b7bf4847edc80acc44857af0faa1ab58794
            stock=ee7100989ae8d66b35ba400ee489d9cfb8d72dc2
            ;;
    esac
    d="$out/v$v"
    if [[ -f $d/checked ]]; then continue; fi
    mkdir -p "$d"/{stock,auto,portable,all}
    git -C "$gitdir" archive "$stock" | tar -x -C "$d/stock"
    for tag in parent candidate; do
        rev=$old
        if [[ $tag == candidate ]]; then rev=$new; fi
        echo "Series $v $tag $rev"
        src="$d/src-$tag"
        mkdir -p "$src"
        git -C "$gitdir" archive "$rev" | tar -x -C "$src"
        for kind in auto portable; do
            b="$d/$tag-$kind"
            hw=ON
            if [[ $kind == portable ]]; then hw=OFF; fi
            cmake -S "$src" -B "$b" -DCMAKE_BUILD_TYPE=Release -DPNG_TESTS=OFF \
                -DPNG_HARDWARE_OPTIMIZATIONS="$hw" > "$d/config-$tag-$kind.log" 2>&1
            cmake --build "$b" --target png_static -j"$jobs" > "$d/build-$tag-$kind.log" 2>&1
            "${CC:-cc}" -O3 -DNDEBUG -I"$d/stock" -I"$d/parent-auto" \
                "$root/bench/pngwritebench.c" "$b/libpng$v.a" -lz -lm -o "$d/$kind/$tag"
            ln -sfn "$d/$kind/$tag" "$d/all/$tag-$kind"
        done
    done
    ln -sfn "$d/auto/parent" "$d/all/parent"
    python3 "$root/bench/check-programs.py" "$d/all" "$images" \
        candidate-auto parent-portable candidate-portable
    touch "$d/checked"
done
for kind in auto portable level1; do
    outdir="$out/$kind"
    mkdir -p "$outdir/raw"
    cp "$root/manifest.csv" "$outdir/manifest.csv"
    bin=$kind
    opts=()
    if [[ $kind == level1 ]]; then
        bin=auto
        opts+=(--flags=--level=1)
    fi
    for v in 18 16; do
        if [[ -f $outdir/complete$v ]]; then continue; fi
        d="$out/v$v"
        if [[ $kind == level1 ]]; then
            python3 "$root/bench/check-levels.py" "$d/$bin" "$images" --levels 1
        fi
        python3 "$root/bench/paired.py" "$d/$bin" "$images" "$outdir/raw/all$v.csv" \
            --cpu "${CPU:-1}" --passes 7 --shuffle 20261226 --split test "${opts[@]}"
        touch "$outdir/complete$v"
    done
    python3 "$root/bench/summarize.py" "$outdir"
done
