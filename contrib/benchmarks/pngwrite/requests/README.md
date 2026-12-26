# Upstream pull requests

Both proposals are open for review in `pnggroup/libpng`. The two head branches are in `shahar3012/libpng`. See the [benchmark report](https://github.com/shahar3012/libpng/blob/bc1ea71365cbcedf5a7fd45bc62432d617ee0b2e/contrib/benchmarks/pngwrite/review/README.md), [verification details](../review/VERIFY.md) and [follow-up comparisons](../extras/README.md).

| Pull request | Upstream branch | Base | Proposed revision | Description |
| --- | --- | --- | --- | --- |
| [#1048](https://github.com/pnggroup/libpng/pull/1048) | `libpng18` | `cd08bc1a1` | [`99dec2680`](https://github.com/shahar3012/libpng/commit/99dec268082ab72539ac7528809fb6c5a28f210c) | [1.8](libpng18.md) |
| [#1047](https://github.com/pnggroup/libpng/pull/1047) | `libpng16` | `ee7100989` | [`29c71b7bf`](https://github.com/shahar3012/libpng/commit/29c71b7bf4847edc80acc44857af0faa1ab58794) | [1.6](libpng16.md) |

The [tree comparisons](tree-checks.txt) used GitHub CLI to fetch the actual diffs from these pull requests. Applying each diff to its unmodified upstream parent recreated the proposed Git tree exactly. The scripts and data on this benchmark branch are separate from the library changes.

## Verify a pull request with the CLI

Use a clone with both commit objects and GitHub CLI access to the public repository. The following example uses a temporary index so it leaves your worktree and staged changes alone. Use the corresponding PR number and full hashes in the linked tree comparisons for the other series.

```sh
set -eu
(
    temp=$(mktemp -d)
    trap 'rm -- "$temp/index" "$temp/changes.diff" && rmdir "$temp"' EXIT
    export GIT_INDEX_FILE=$temp/index
    gh api repos/pnggroup/libpng/pulls/1048 -H 'Accept: application/vnd.github.diff' > "$temp/changes.diff"
    git read-tree cd08bc1a156bbea2a981977936c7405d985a06f6
    git apply --cached --whitespace=error "$temp/changes.diff"
    test "$(git write-tree)" = "$(git rev-parse '99dec268082ab72539ac7528809fb6c5a28f210c^{tree}')"
)
```

Check current CI results and reviews on the upstream links. The [submission script](submit.sh) contains the original prepared descriptions and skips requests that already exist. No additional submission is needed.
