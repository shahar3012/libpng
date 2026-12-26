#!/bin/bash
# Include fopen, fwrite and fclose. Measure cached writes without fsync.
# time-files.sh SERIES BIN IMAGES OUT
set -euo pipefail
here=$(dirname "$(realpath "$0")")
v=$1
bin=$(realpath "$2")
images=$(realpath "$3")
out=$4
work=$(mktemp -d)
trap 'rm -rf -- "$work"' EXIT
for tag in parent candidate; do
    mkdir "$work/$tag-files"
    printf '#!/bin/bash\nexec %q --dir=%q "$@"\n' \
        "$bin/$tag" "$work/$tag-files" > "$work/$tag"
    chmod +x "$work/$tag"
done
python3 "$here/paired.py" "$work" "$images" "$out/file$v.csv" --cpu "${CPU:-1}" \
    --passes 7 --split test --shuffle 20261226
count=0
for f in "$work/parent-files/"*.png; do
    cmp "$f" "$work/candidate-files/${f##*/}"
    count=$((count+1))
done
test "$count" -eq 60
echo "Series $v, all $count final files matched"
