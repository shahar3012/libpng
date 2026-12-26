#!/usr/bin/env bash
# Open the two verified libpng proposals from shahar3012's fork.
# Requires GitHub CLI signed into github.com as shahar3012.
# Use --check to inspect the four revisions without opening a request.
set -euo pipefail
export GH_HOST=github.com GH_PROMPT_DISABLED=1
repo=pnggroup/libpng
account=shahar3012
mode=${1:---submit}
case "$mode" in
    --check|--submit) ;;
    *) echo "Usage: bash $0 [--check|--submit]" >&2; exit 2 ;;
esac
if ! command -v gh >/dev/null; then
    echo "Install GitHub CLI and run gh auth login --hostname github.com first." >&2
    exit 2
fi
login=$(gh api user --jq .login)
if [[ $login != "$account" ]]; then
    echo "Expected $account on github.com. Active account is $login." >&2
    exit 1
fi
get_request() {
    gh api "repos/$repo/pulls?state=all&base=libpng$1&head=$account%3Aperf%2Fwrite-filters-$1" \
        --jq '.[0].html_url // ""'
}
check_pair() {
    local series=$1 base=$2 head=$3 before after
    before=$(gh api "repos/$repo/branches/libpng$series" --jq .commit.sha)
    after=$(gh api "repos/$account/libpng/branches/perf/write-filters-$series" --jq .commit.sha)
    if [[ $before != "$base" || $after != "$head" ]]; then
        echo "Revisions changed for libpng$series. Recheck before submitting." >&2
        printf 'Upstream %s\nProposed %s\n' "$before" "$after" >&2
        return 1
    fi
    echo "Verified libpng$series $before <- $after"
}
check_pair 18 cd08bc1a156bbea2a981977936c7405d985a06f6 99dec268082ab72539ac7528809fb6c5a28f210c
check_pair 16 ee7100989ae8d66b35ba400ee489d9cfb8d72dc2 29c71b7bf4847edc80acc44857af0faa1ab58794
pr18=$(get_request 18)
pr16=$(get_request 16)
if [[ -n $pr18 ]]; then echo "Already submitted $pr18"; fi
if [[ -n $pr16 ]]; then echo "Already submitted $pr16"; fi
if [[ $mode == --check ]]; then
    echo "Preflight complete. No pull requests created."
    exit 0
fi
submit() {
    local series=$1 title=$2 description=$3 created
    created=$(gh pr create --repo "$repo" --base "libpng$series" \
        --head "$account:perf/write-filters-$series" \
        --title "$title" --body "$description")
    case "$created" in
        https://github.com/pnggroup/libpng/pull/[0-9]*) ;;
        *) echo "Check GitHub for a new request before retrying." >&2; return 1 ;;
    esac
    printf '%s\n' "$created"
}
if [[ -z $pr18 ]]; then
    text18=$(cat <<'LIBPNG18_END'
## Summary

For `libpng18`, compute all five adaptive filter scores together and emit only the winning residuals. This reduces repeated loads and writes to trial rows. Fixed filters skip scoring. Partial masks still run in filter order and can stop when their partial sum cannot beat an earlier score.

The change preserves the first minimum, the trial-buffer swaps on each strict improvement, the wide-row overflow rule and the input to zlib. The public API, structure size, allocations, compression settings and dependencies are unchanged.

## Review order

1. `pngwritecheck` inflates IDAT and checks filter bytes and residuals against an independent predictor for all 31 nonempty masks. It passes against the unmodified writer too.
2. Portable C shares the full-mask pass and avoids redundant work on first, repeated and zero rows.
3. The same row loops use SSE2 or AArch64 NEON when available. This overlaps the NEON work in #1010. Here the common full-mask path scores all five predictors before emitting a row.
4. Supported GCC and Clang x86 builds select AVX2 from 64 bytes and AVX-512F/BW from 256 bytes, subject to CPUID, OSXSAVE and XCR0. The writer respects an explicit `PNG_TARGET_SPECIFIC_CODE` opt-out and preserves the caller-visible option value. Write-only configurations can enable target-specific code.
5. The last commit swaps red and blue in BGRA8 and uses `memcpy` to access unaligned pixels.

## Measurements

| Default writes | Parent | Proposed | Speedup (95% interval) |
| --- | ---: | ---: | ---: |
| Full 481 | 10.810 s | 8.074 s | 1.34× (1.25–1.53) |
| Screenshots, UI assets and charts (300 of 481) | 9.631 s | 7.006 s | 1.37× (1.26–1.66) |
| Held-out subset (60 of 300) | 2.203 s | 1.644 s | 1.34× (1.26–1.61) |
| Additional 60 | 4.427 s | 2.835 s | 1.56× (1.39–1.85) |

Both builds used GCC 14.2, CMake Release and Debian zlib 1.3.1 on one pinned CPU in an AMD EPYC 9V74 Linux guest. Each time is the sum of per-image medians over seven measured passes after warm-up. The classic writer includes setup, compression, memory output and teardown. The intervals resample paired source groups 10,000 times within category.

Filtering fell from 2.924 to 0.075 s in a separate profile. Compression accounted for 96% of the remaining time. The shared object's GNU `size` text column grew by 22,396 bytes. In the 481-file run, 27 files were over 5% slower. The initial 0.90× result for packed images did not recur with larger batches over 21 pairs (1.015× static, 0.997× shared). The hardware-disabled build measured 1.37× overall. GCC can also vectorize portable code. A separate Clang 19 comparison measured 1.23× on the held-out 60.

[Raw data, methodology and results](https://github.com/shahar3012/libpng/blob/bc1ea71365cbcedf5a7fd45bc62432d617ee0b2e/contrib/benchmarks/pngwrite/review/README.md) · [Verification logs](https://github.com/shahar3012/libpng/blob/bc1ea71365cbcedf5a7fd45bc62432d617ee0b2e/contrib/benchmarks/pngwrite/review/VERIFY.md) · [Reproduction](https://github.com/shahar3012/libpng/blob/bc1ea71365cbcedf5a7fd45bc62432d617ee0b2e/contrib/benchmarks/pngwrite/review/REPRODUCE.md)

## Validation

* All 481 default writes and 60 additional files matched `cd08bc1a1` byte for byte. Callback traces matched across filter changes, flushes and allocation and write failures. A separate stream exceeding 4 GiB also matched.
* 42/42 CTest cases passed locally under GCC, Clang and Clang ASan/UBSan. The exhaustive test covers all Paeth and Average byte combinations. Guard pages covered scalar, SSE2, AVX2 and AVX-512 paths. Linux exports and SONAME matched. `abidiff` found no change.
* AArch64 NEON, 32-bit x86 and big-endian PowerPC64 ran under QEMU. Windows and macOS checks were cross-builds only. Local lint and configure checks passed.
* Two parent behaviors remain. The APNG sequence left four allocations outstanding on each side (see #1011). The test allocator reclaimed them. `make dist-gzip` stopped on the missing `ANNOUNCE` path on both trees.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build --output-on-failure
./build/pngwritecheck --exhaustive
```

Prepared with OpenAI Codex.
LIBPNG18_END
)
    pr18=$(submit 18 'perf: Score adaptive write filters together and vectorize row output' "$text18")
    echo "Submitted $pr18"
fi
if [[ -z $pr16 ]]; then
    text16=$(cat <<'LIBPNG16_END'
## Summary

This is the `libpng16` counterpart of the 1.8 proposal. The writer loads the current, left, above and upper-left samples once to score all five adaptive filters, then computes the residuals for the winner. A fixed filter needs no score. With a partial mask, later candidates can stop once they cannot improve on the best score.

Selection still uses the first minimum in PNG filter order, including on first, repeated and zero rows. The code preserves trial-buffer ownership, the very-wide-row fallback and the exact bytes supplied to zlib. The public API, structure size, allocations, zlib settings and dependencies are unchanged.

## Review order

1. The public-API test inflates IDAT and checks each filter byte and residual across all 31 nonempty masks. It passes against the existing writer.
2. The portable implementation uses bounded partial sums and emits the winner.
3. SSE2 and AArch64 NEON share the row loops. The code uses the existing 1.6 hardware switches, including the NEON API option where configured.
4. Supported GCC and Clang x86 builds select AVX2 from 64 bytes and AVX-512F/BW from 256 bytes after CPUID, OSXSAVE and XCR0 checks. No global AVX flags are needed.
5. The last commit swaps red and blue in BGRA8 and uses `memcpy` to access unaligned pixels.

The build changes include the generated `Makefile.in` for this branch. `make dist-gzip` included the new files.

## Measurements

| Default writes | Parent | Proposed | Speedup (95% interval) |
| --- | ---: | ---: | ---: |
| Full 481 | 10.921 s | 7.993 s | 1.37× (1.27–1.59) |
| Screenshots, UI assets and charts (300 of 481) | 9.692 s | 6.918 s | 1.40× (1.28–1.72) |
| Held-out subset (60 of 300) | 2.157 s | 1.687 s | 1.28× (1.14–1.70) |
| Additional 60 | 4.104 s | 2.850 s | 1.44× (1.26–1.74) |

Both builds used GCC 14.2, CMake Release and Debian zlib 1.3.1 on one pinned CPU in an AMD EPYC 9V74 Linux guest. Each time sums per-image medians over seven measured passes after warm-up. The classic writer includes setup, compression, memory output and teardown. The intervals resample paired source groups 10,000 times within category.

Filtering fell from 2.919 to 0.073 s in a separate profile. Compression accounted for 97% of the remaining time. The shared object's GNU `size` text column grew by 22,388 bytes. In the 481-file run, 17 files were over 5% slower, including 14 PNGSuite cases. The 143-file fallback check with longer batches measured 1.03× static and 1.07× shared over 21 pairs. With hardware optimizations disabled, the proposed writer measured 1.28× against the regular parent. On the held-out set the fixed Sub control measured 0.98× with GCC. Default writes with Clang 19 measured 1.30×.

[Raw data, methodology and results](https://github.com/shahar3012/libpng/blob/bc1ea71365cbcedf5a7fd45bc62432d617ee0b2e/contrib/benchmarks/pngwrite/review/README.md) · [Verification logs](https://github.com/shahar3012/libpng/blob/bc1ea71365cbcedf5a7fd45bc62432d617ee0b2e/contrib/benchmarks/pngwrite/review/VERIFY.md) · [Reproduction](https://github.com/shahar3012/libpng/blob/bc1ea71365cbcedf5a7fd45bc62432d617ee0b2e/contrib/benchmarks/pngwrite/review/REPRODUCE.md)

## Validation

* All 481 default writes and 60 additional files matched `ee7100989` byte for byte. The same GD, Qt and OpenCV binaries produced 900 matching pairs of files. Separate checks cover callback traces, filter changes, flushes, allocation and write failures, and output exceeding 4 GiB.
* 40/40 CTest cases passed locally under GCC, Clang and Clang ASan/UBSan. The exhaustive test covers all Paeth and Average byte combinations. Guard pages covered scalar, SSE2, AVX2 and AVX-512 paths. Linux exports and SONAME matched. `abidiff` found no change.
* AArch64 NEON, 32-bit x86 and big-endian PowerPC64 ran under QEMU. Windows and macOS checks were cross-builds only. Local lint and configure checks passed.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build --output-on-failure
./build/pngwritecheck --exhaustive
```

Prepared with OpenAI Codex.
LIBPNG16_END
)
    sibling="#${pr18##*/}"
    text16=${text16/the 1.8 proposal/$sibling}
    pr16=$(submit 16 'perf: Accelerate adaptive write filtering and BGRA8 output on libpng16' "$text16")
    echo "Submitted $pr16"
fi
for request in "$pr18" "$pr16"; do
    gh pr view "$request" --repo "$repo" --json url,state,isDraft,baseRefName,headRefOid \
        --jq '[.url,.state,.baseRefName,.headRefOid,"draft=\(.isDraft)"] | join(" ")'
done
