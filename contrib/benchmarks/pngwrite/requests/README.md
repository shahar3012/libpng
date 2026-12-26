# Submit the two write optimizations

The proposed branches in `shahar3012/libpng` each contain five commits against the corresponding upstream branch. See the pinned [benchmark results](https://github.com/shahar3012/libpng/blob/bc1ea71365cbcedf5a7fd45bc62432d617ee0b2e/contrib/benchmarks/pngwrite/review/README.md) and [verification details](../review/VERIFY.md).

| Upstream target | Parent | Proposed revision | Description |
| --- | --- | --- | --- |
| `pnggroup:libpng18` | `cd08bc1a1` | [`99dec2680`](https://github.com/shahar3012/libpng/commit/99dec268082ab72539ac7528809fb6c5a28f210c) | [1.8](libpng18.md) |
| `pnggroup:libpng16` | `ee7100989` | [`29c71b7bf`](https://github.com/shahar3012/libpng/commit/29c71b7bf4847edc80acc44857af0faa1ab58794) | [1.6](libpng16.md) |

## GitHub CLI

Use a Bash shell and [GitHub CLI](https://cli.github.com/) signed into GitHub.com as `shahar3012`. The [submission script](submit.sh) is self-contained. No local checkout or dependency installation is needed beyond Bash and `gh`. The first command checks revisions and existing requests. The second opens missing requests for review.

```sh
bash submit.sh --check
bash submit.sh
```

The script checks all four SHA values before posting, then searches for existing requests including closed ones. When it opens the second request, it cites the first by number. It never merges a request or changes a Git branch. If a branch has moved, recheck the new diff before submitting.

## Review the proposed changes

* [1.8 comparison](https://github.com/pnggroup/libpng/compare/libpng18...shahar3012:perf/write-filters-18) · **perf: Score adaptive write filters together and vectorize row output**
* [1.6 comparison](https://github.com/pnggroup/libpng/compare/libpng16...shahar3012:perf/write-filters-16) · **perf: Accelerate adaptive write filtering and BGRA8 output on libpng16**
