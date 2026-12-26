#!/bin/bash
# Compare the same libpng executables with system zlib 1.3.1 and uninstalled
# shared builds of the same release. Run on Linux x86-64 only, with AVX-512F,
# BW and VNNI. No package or installed shared library is replaced.
# Usage: prepare-system.sh ZLIB_GIT SERIES PAIR_DIR LAB_DIR [IMAGES]
set -euo pipefail
here=$(dirname "$(realpath "$0")")
root=$(dirname "$(dirname "$here")")
repo=$(realpath "$1")
v=$2
case $v in 18|16) ;; *) echo "Expected 18 or 16" >&2; exit 2 ;; esac
pair=$(realpath "$3")
mkdir -p "$4"
lab=$(realpath "$4")
compiler=${CC:-cc}
stock=$(ldd "$pair/bin/parent" | awk '$1 == "libz.so.1" { print $3 }')
if [[ ! -f $stock ]]; then echo "Link the parent to system libz.so.1" >&2; exit 2; fi
if ! "$compiler" -E -dM -include zlib.h -x c /dev/null | grep -x '#define ZLIB_VERSION "1.3.1"'; then
    echo "Requires 1.3.1 headers and runtime" >&2
    exit 2
fi
if [[ ! -f $lab/.complete ]]; then
    "$compiler" -O2 "$here/equivalence.c" -ldl -o "$lab/equivalence"
    for build in source flags enhanced; do
        opts=(--version 1.3.1)
        case $build in
            source) opts+=(--stock) ;;
            enhanced) opts+=(--enhanced) ;;
        esac
        if [[ ! -f $lab/$build/build/libz.so ]]; then
            python3 "$here/create.py" "$repo" "$lab/$build" "${opts[@]}"
        fi
        echo "Comparing system 1.3.1 with $build"
        "$lab/equivalence" "$stock" "$lab/$build/build/libz.so" --extended
    done
    touch "$lab/.complete"
fi
d=$lab/v$v
mkdir -p "$d/bin" "$d/experiment-libs"
ln -sf "$pair/bin/parent" "$d/bin/parent"
ln -sf "$pair/bin/candidate" "$d/bin/filters"
for build in source flags enhanced; do
    name=$build
    if [[ $build == enhanced ]]; then name=candidate; fi
    wrapper=$d/bin/$name
    # Expand the inherited search path when the child runs.
    # shellcheck disable=SC2016
    printf '#!/bin/bash\nexport LD_LIBRARY_PATH=%q${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}\n' \
        "$lab/$build/build" >"$wrapper"
    printf 'exec %q "$@"\n' "$pair/bin/candidate" >>"$wrapper"
    chmod +x "$wrapper"
    LD_LIBRARY_PATH="$lab/$build/build${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
        ldd "$pair/bin/candidate" | grep -F "libz.so.1 => $lab/$build/build/"
done
ln -sf "$pair/candidate-build/libpng$v.so.$v" "$d/experiment-libs/"
ln -sf "$lab/enhanced/build/libz.so.1" "$d/experiment-libs/"
if [[ -n ${5:-} ]]; then
    python3 "$root/bench/verify.py" "$pair/bin" "$pair/parent-build" \
        "$d/experiment-libs" "$5" "$d/tmp" --quick --extended --cases 4096
    python3 "$root/bench/check-levels.py" "$d/bin" "$5"
fi
