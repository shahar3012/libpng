"""Rebuild the frozen corpus directly from Git blobs and verify every byte.

Use --cache DIR with pre-existing repositories named by project, such as
DIR/matplotlib, or let the script fetch the exact revisions into a new cache.
No worktree checkout or image re-encoding is involved.
"""

import argparse
import csv
import hashlib
import re
import subprocess
import zlib
from collections import defaultdict
from pathlib import Path

cli = argparse.ArgumentParser(description=__doc__)
cli.add_argument("dest", type=Path)
cli.add_argument("--cache", type=Path, required=True)
cli.add_argument(
    "--libpng", type=Path, help="an existing libpng Git checkout with the pinned commit"
)
cli.add_argument(
    "--manifest",
    type=Path,
    default=Path(__file__).resolve().parent.parent / "manifest.csv",
)
cli.add_argument("--offline", action="store_true")
a = cli.parse_args()
a.dest.mkdir(parents=True, exist_ok=True)
a.cache.mkdir(parents=True, exist_ok=True)


def sha(data):
    return hashlib.sha256(data).hexdigest()


def call(repo, *args):
    return subprocess.check_output(["git", "-C", repo, *args])


def need(repo, rev):
    return (
        subprocess.run(
            ["git", "-C", repo, "cat-file", "-e", rev + "^{commit}"],
            stderr=subprocess.DEVNULL,
            check=False,
        ).returncode
        != 0
    )


rows = list(csv.DictReader(a.manifest.open(encoding="utf-8")))
groups = defaultdict(list)
for r in rows:
    if not (
        re.fullmatch(r"[A-Za-z0-9_.-]+/[A-Za-z0-9_][A-Za-z0-9_.-]*", r["repository"])
        and re.fullmatch("[0-9a-f]{40}", r["revision"])
        and re.fullmatch("[0-9a-f]{40}", r["blob"])
        and re.fullmatch("[0-9]{3}", r["id"])
    ):
        raise SystemExit("Invalid manifest")
    groups[(r["repository"], r["revision"])].append(r)
for (project, rev), items in groups.items():
    name = project.split("/")[1]
    repo = a.libpng if name == "libpng" and a.libpng else a.cache / name
    if not repo.exists():
        if a.offline:
            raise SystemExit("Missing cache " + str(repo))
        repo.mkdir()
        call(repo, "init", "--quiet", "--bare")
    if need(repo, rev):
        if a.offline:
            raise SystemExit("Missing revision " + rev)
        remote = "pnggroup/libpng" if name == "libpng" else project
        call(
            repo,
            "fetch",
            "--no-tags",
            "--depth=1",
            "https://github.com/" + remote + ".git",
            rev,
        )
    for r in items:
        obj = call(repo, "rev-parse", rev + ":" + r["path"]).decode().strip()
        if obj != r["blob"]:
            raise SystemExit("Git path mismatch " + r["path"])
        data = call(repo, "cat-file", "blob", obj)
        if sha(data) != r["sha256"]:
            raise SystemExit("SHA-256 mismatch " + r["id"])
        path = a.dest / (r["id"] + ".png")
        if path.exists() and sha(path.read_bytes()) != r["sha256"]:
            raise SystemExit("Destination has a different file " + str(path))
        if not path.exists():
            path.write_bytes(data)
    print("verified", project, len(items), flush=True)
if not any(r["id"] == "002" for r in rows):
    print("verified", len(rows), "files")
    raise SystemExit(0)
# Use the identical embedded color profile for the metadata stress client.
blob = (a.dest / "002.png").read_bytes()
pos = 8
while pos + 12 <= len(blob):
    n = int.from_bytes(blob[pos : pos + 4], "big")
    if blob[pos + 4 : pos + 8] == b"iCCP":
        chunk = blob[pos + 8 : pos + 8 + n]
        icc = zlib.decompress(chunk[chunk.index(b"\0") + 2 :])
        if (
            sha(icc)
            != "63431f49db5aee80e5971c31170113c37741a705834d1c16b4a79bee99e7d807"
        ):
            raise SystemExit("Unexpected color profile")
        target = a.dest / "test.icc"
        if target.exists() and target.read_bytes() != icc:
            raise SystemExit("Different test.icc")
        if not target.exists():
            target.write_bytes(icc)
        break
    pos += 12 + n
else:
    raise SystemExit("Missing profile")
print("verified", len(rows), "files and one profile")
