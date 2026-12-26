#!/bin/bash
# Run the library-to-library byte and call comparisons through ASan and UBSan.
# Usage: sanitize.sh EXPERIMENT_DIR 1.3.1|1.4
set -euo pipefail
here=$(dirname "$(realpath "$0")")
lab=$(realpath "$1")
version=$2
compiler=${CLANG:-clang}
headers=()
options=()
case "$version" in
    1.3.1)
        stock=$lab/source/build/libz.so
        options=(-DZLIB_BUILD_EXAMPLES=OFF)
        ;;
    1.4)
        stock=$lab/zbase/private/lib/libz.so
        headers=(-I"$lab/zbase/private/include")
        options=(-DZLIB_BUILD_TESTING=OFF)
        ;;
    *) echo "Expected 1.3.1 or 1.4" >&2; exit 2 ;;
esac
build=$lab/sanitized
flags=("-fsanitize=address,undefined" -fno-sanitize-recover=all -fno-omit-frame-pointer)
cmake -S "$lab/enhanced/source" -B "$build" -DCMAKE_C_COMPILER="$compiler" \
    -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_EXE_LINKER_FLAGS=-no-pie \
    "-DCMAKE_C_FLAGS=${flags[*]} -mavx512f -mavx512bw -mavx512vnni" "${options[@]}"
cmake --build "$build" -j"${JOBS:-2}" --target zlib
"$compiler" -O2 -g -no-pie "${flags[@]}" "${headers[@]}" "$here/equivalence.c" \
    -ldl -o "$build/equivalence"
ASAN_OPTIONS=detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1 \
    "$build/equivalence" "$stock" "$build/libz.so" --extended
