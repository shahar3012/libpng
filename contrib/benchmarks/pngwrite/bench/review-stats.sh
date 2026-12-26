#!/bin/bash
# Recreate the tables from the archived timings. Run from any directory.
# Usage: review-stats.sh NEW_DIR [main|confirm|kernel18|kernel16|widths|zlib131|zlib14 ...]
set -euo pipefail
here=$(dirname "$(realpath "$0")")
src=$(dirname "$here")/review
mkdir "$1"
out=$(realpath "$1")
shift
(cd "$src" && sha256sum --quiet -c sha256sums.txt)
export OPENBLAS_NUM_THREADS=1 OMP_NUM_THREADS=1
if [[ $# == 0 ]]; then
    set -- main confirm kernel18 kernel16 widths zlib131 zlib14
fi
for suite in "$@"; do
    case "$suite" in
        main|kernel18|kernel16|widths|zlib131|zlib14) manifest="$src/../manifest.csv" ;;
        confirm) manifest="$src/../confirmation/manifest.csv" ;;
        *) echo "Unexpected suite $suite" >&2; exit 2 ;;
    esac
    work="$out/$suite"
    mkdir "$work"
    cp "$manifest" "$work/manifest.csv"
    while IFS= read -r -d '' file; do
        dest="$work/raw/${file#"$src/raw/$suite/"}"
        mkdir -p "$(dirname "$dest")"
        gzip -cd "$file" > "${dest%.gz}"
    done < <(find "$src/raw/$suite" -name '*.csv.gz' -type f -print0)
    python3 "$here/summarize.py" "$work"
    if [[ -d $work/raw/paired ]]; then
        python3 "$here/paired-dso.py" "$work"
    fi
    diff -ru "$src/measurements/$suite" "$work/stats"
    echo "$suite tables reproduced"
done
