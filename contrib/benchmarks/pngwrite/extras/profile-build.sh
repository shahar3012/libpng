#!/bin/bash
# GCC profile-guided builds of the private 1.3.1 comparison only.
# Usage: profile-build.sh BENCHMARK_ROOT PAIR_PARENT NATIVE IMAGES OUTPUT
# PAIR_PARENT contains v18 and v16 from reproduce.sh. NATIVE comes from
# prepare-system.sh. Each phase may be resumed, except training itself.
set -euo pipefail
root=$(realpath "$1")
pairs=$(realpath "$2")
native=$(realpath "$3")
images=$(realpath "$4")
mkdir -p "$5"
out=$(realpath "$5")
jobs=${JOBS:-3}
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
cc=gcc
for flag in avx512f avx512bw avx512_vnni; do
    grep -qw "$flag" /proc/cpuinfo || { echo "Missing $flag" >&2; exit 2; }
done
stock=$(ldd "$pairs/v18/bin/parent" | awk '$1 == "libz.so.1" {print $3}')
test -f "$stock"
mapfile -t train < <(python3 - "$root/manifest.csv" "$images" <<'PY'
import csv
import hashlib
import sys
from pathlib import Path
for r in csv.DictReader(open(sys.argv[1])):
    if r["split"] == "train":
        file = Path(sys.argv[2]) / (r["id"] + ".png")
        if hashlib.sha256(file.read_bytes()).hexdigest() != r["sha256"]:
            raise SystemExit("Training digest mismatch")
        print(file)
PY
)
test "${#train[@]}" = 180
echo "Training on ${#train[@]} images per library revision"
configure_build() {
    local source=$1 build=$2 target=$3 opts=$4
    shift 4
    mkdir -p "$build"
    cmake -S "$source" -B "$build" -DCMAKE_BUILD_TYPE=Release \
        -DCMAKE_C_COMPILER="$cc" "-DCMAKE_C_FLAGS=$opts" "$@" \
        > "$build/config-$phase.log" 2>&1
    cmake --build "$build" --target "$target" -j"$jobs" \
        > "$build/build-$phase.log" 2>&1
    echo "$phase $target $(basename "$build") complete"
}
for phase in generate use; do
    if [[ -f $out/$phase.complete ]]; then continue; fi
    opts=-fprofile-generate
    if [[ $phase = use ]]; then opts="-fprofile-use -fprofile-partial-training"; fi
    for kind in flags enhanced; do
        configure_build "$native/$kind/source" "$out/$kind" zlib \
            "-mavx512f -mavx512bw -mavx512vnni $opts" -DZLIB_BUILD_EXAMPLES=OFF
    done
    for v in 18 16; do
        p=$pairs/v$v
        for tag in parent candidate; do
            d=$out/$tag$v
            configure_build "$p/$tag" "$d" png_static "$opts" -DPNG_TESTS=OFF
            extra=()
            if [[ $phase == generate ]]; then extra+=(-fprofile-generate); fi
            "$cc" -O3 -DNDEBUG "${extra[@]}" -I"$p/parent" -I"$p/parent-build" \
                "$root/bench/pngwritebench.c" "$d/libpng$v.a" -lz -lm -o "$d/encode"
            if [[ $phase == generate ]]; then
                kind=flags
                if [[ $tag == candidate ]]; then kind=enhanced; fi
                LD_LIBRARY_PATH="$out/$kind" "$d/encode" "${train[@]}" > "$d/training.csv"
                test -s "$d/CMakeFiles/png_static.dir/pngwutil.c.gcda"
                test -s "$out/$kind/CMakeFiles/zlib.dir/deflate.c.gcda"
                test "$(wc -l < "$d/training.csv")" = 181
                echo "$tag$v generated writer and $kind profiles"
            fi
        done
    done
    touch "$out/$phase.complete"
done
# Fail if GCC ignored any of the main training objects.
if grep -Eh '(pngwutil|pngwtran|pngwrite|deflate|trees|adler32)\.c:.*warning:.*(profile|coverage)' \
        "$out"/*/build-use.log; then
    echo "Profile issue" >&2
    exit 2
fi
for kind in flags enhanced; do
    if [[ ! -f $out/$kind/checked ]]; then
        echo "PGO $kind against the system 1.3.1 library"
        "$native/equivalence" "$stock" "$out/$kind/libz.so" --extended
        touch "$out/$kind/checked"
    fi
done
for v in 18 16; do
    bin=$out/v$v/bin
    mkdir -p "$bin"
    ln -sfn "$native/v$v/bin/parent" "$bin/parent"
    ln -sfn "$native/v$v/bin/filters" "$bin/filters"
    ln -sfn "$native/v$v/bin/candidate" "$bin/combined"
    ln -sfn "$out/candidate$v/encode" "$bin/writer_pgo"
    for entry in stock_pgo filtered_pgo candidate; do
        tag=candidate
        kind=flags
        if [[ $entry == stock_pgo ]]; then tag=parent; fi
        if [[ $entry == candidate ]]; then kind=enhanced; fi
        printf '#!/bin/bash\nexport LD_LIBRARY_PATH=%q\nexec %q "$@"\n' \
            "$out/$kind" "$out/$tag$v/encode" > "$bin/$entry"
        chmod +x "$bin/$entry"
    done
    if [[ ! -f $out/v$v/checked ]]; then
        echo "Checking series $v"
        python3 "$root/bench/check-programs.py" "$bin" "$images" \
            filters writer_pgo stock_pgo filtered_pgo combined candidate
        touch "$out/v$v/checked"
    fi
done
