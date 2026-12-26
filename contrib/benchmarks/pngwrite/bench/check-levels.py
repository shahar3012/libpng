"""Compare held-out PNGs, chunks and callbacks with each compressor pair."""

import argparse
import csv
import hashlib
import subprocess
import tempfile
from pathlib import Path

cli = argparse.ArgumentParser(description=__doc__)
for key in ("bin", "images"):
    cli.add_argument(key, type=Path)
cli.add_argument(
    "--manifest",
    type=Path,
    default=Path(__file__).resolve().parents[1] / "manifest.csv",
)
cli.add_argument("--levels", nargs="+", default=("default", "-1", "1", "3", "6"))
a = cli.parse_args()
with a.manifest.open() as f:
    rows = [r for r in csv.DictReader(f) if r["split"] == "test"]
paths = [a.images / (r["id"] + ".png") for r in rows]
if not paths or any(
    hashlib.sha256(p.read_bytes()).hexdigest() != r["sha256"]
    for p, r in zip(paths, rows)
):
    raise SystemExit("Input mismatch")
with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    trace = root / "trace"
    for label in ("parent", "candidate"):
        (root / label).mkdir()
    for level in a.levels:
        options = [] if level == "default" else ["--level=" + level]
        for name, flag in (("parent", "--record="), ("candidate", "--compare=")):
            dest = root / name
            subprocess.run(
                [
                    a.bin / name,
                    *options,
                    "--dir=" + str(dest),
                    flag + str(trace),
                    *paths,
                ],
                check=True,
                stdout=subprocess.DEVNULL,
            )
        h = hashlib.sha256()
        total = 0
        for p in paths:
            left = (root / "parent" / p.name).read_bytes()
            if not left or left != (root / "candidate" / p.name).read_bytes():
                raise SystemExit(f"Output mismatch for {p.name} at {level}")
            total += len(left)
            h.update(left)
            for name in ("parent", "candidate"):
                (root / name / p.name).unlink()
        print(
            "level",
            level,
            "files",
            len(paths),
            "bytes",
            total,
            "PNG SHA-256",
            h.hexdigest(),
            "trace SHA-256",
            hashlib.sha256(trace.read_bytes()).hexdigest(),
            "identical",
            flush=True,
        )
