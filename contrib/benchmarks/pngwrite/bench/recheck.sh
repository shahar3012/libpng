#!/bin/bash
# Increase the batch size for small images and shuffle within paired runs.
# Usage: recheck.sh SERIES PARENT_SRC PARENT_BUILD PATCHED_BUILD IMAGES OUT
set -euo pipefail
here=$(dirname "$(realpath "$0")")
v=$1
src=$(realpath "$2")
old=$(realpath "$3")
new=$(realpath "$4")
images=$5
out=$6
cpu=${CPU:-1}
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir -p "$tmp"/{static,dynamic}
cc=("${CC:-gcc}" -O3 -DNDEBUG -DBENCH_LONG_BATCH -I"$src" -I"$old" "$here/pngwritebench.c")
"${cc[@]}" -L"$old" -lpng"$v" -lz -lm -o "$tmp/client"
for tag in parent candidate; do
    lib=$old
    if [ "$tag" = candidate ]; then lib=$new; fi
    "${cc[@]}" "$lib/libpng$v.a" -lz -lm -o "$tmp/static/$tag"
    wrapper=$tmp/dynamic/$tag
    printf '#!/bin/bash\nexport LD_LIBRARY_PATH=%q${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}\n' \
        "$lib" > "$wrapper"
    printf 'exec %q "$@"\n' "$tmp/client" >> "$wrapper"
    chmod +x "$wrapper"
done
for kind in static dynamic; do
   python3 "$here/paired.py" "$tmp/$kind" "$images" "$out/$kind$v.csv" --split fallback \
       --passes 21 --shuffle 20261226 --cpu "$cpu"
done
