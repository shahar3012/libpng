#!/bin/bash
# Verify a same-series build pair from reproduce.sh. Optional 60 extra files.
# Usage: review-check.sh 18 PAIR_DIR IMAGES NEW_DIR [CONFIRMATION_IMAGES]
# Set VECTORS="native scalar sse2 avx2 avx512" only on capable hardware.
set -euo pipefail
here=$(dirname "$(realpath "$0")")
v=$1
case $v in 18|16) ;; *) echo "Expected 18 or 16" >&2; exit 2 ;; esac
pair=$(realpath "$2")
images=$(realpath "$3")
mkdir "$4"
d=$(realpath "$4")
bin=$pair/bin
before=$pair/parent-build
after=$pair/candidate-build
compiler=${CC:-cc}

# Demonstrate that the public test is also satisfied by the unmodified library.
"$compiler" -O3 -DNDEBUG -DPNG_FREESTANDING_TESTS -I"$pair/parent" -I"$before" \
    "$pair/candidate/contrib/libtests/pngwritecheck.c" "$before/libpng$v.a" \
    -lz -lm -o "$d/reference"
"$d/reference" --exhaustive
python3 "$here/verify.py" "$bin" "$before" "$after" "$images" "$d/check" \
    --extended --cases 4096
python3 "$here/check-levels.py" "$bin" "$images" --levels default -1 0 1 2 3 4 5 6 7 8 9
if [[ -n ${5:-} ]]; then
    python3 "$here/verify.py" "$bin" "$before" "$after" "$5" "$d/confirm" \
        --manifest "$here/../confirmation/manifest.csv" --quick
fi
read -ra variants <<<"${VECTORS:-native scalar}"
bash "$here/check-vectors.sh" "$v" "$pair/candidate" "$after" "$d/bounds" "${variants[@]}"
mkdir "$d/synthetic" "$d/narrow"
"$compiler" -O3 -DNDEBUG -I"$pair/parent" -I"$before" "$here/fixtures.c" \
    "$before/libpng$v.a" -lz -lm -o "$d/fixtures"
(cd "$d/synthetic" && "$d/fixtures")
(cd "$d/narrow" && "$d/fixtures" --narrow)
bash "$here/check-fixtures.sh" "$bin" "$d/synthetic" "$d/narrow"

# Have the shell check that the same old client actually succeeds on both
# libraries. The optional long test writes more than 4 GiB per invocation.
modes=(threads)
if [[ ${LONG_STREAM:-0} == 1 ]]; then modes+=(long); fi
for mode in "${modes[@]}"; do
    for tag in parent candidate; do
        LD_LIBRARY_PATH="$pair/$tag-build${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" \
            "$bin/stress-old-client" "$mode" | sha256sum > "$d/$mode-$tag.sha256"
    done
    cmp "$d/$mode-parent.sha256" "$d/$mode-candidate.sha256"
    printf '%s ' "$mode"
    cat "$d/$mode-parent.sha256"
done
