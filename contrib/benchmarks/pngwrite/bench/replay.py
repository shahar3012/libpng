"""Paired compression-only replays. Validate inflation before every sample."""

import argparse
import csv
import os
import statistics
import subprocess
from collections import defaultdict
from pathlib import Path

if not __debug__:
    raise SystemExit("Run validation with Python assertions enabled")


cli = argparse.ArgumentParser(description=__doc__)
for k in ("traces", "reference", "out"):
    cli.add_argument(k, type=Path)
cli.add_argument(
    "--implementation", action="append", required=True, metavar="NAME=EXECUTABLE"
)
cli.add_argument("--cpu", type=int, default=1)
cli.add_argument(
    "--manifest",
    type=Path,
    default=Path(__file__).resolve().parent.parent / "manifest.csv",
)
a = cli.parse_args()
if a.cpu >= 0:
    os.sched_setaffinity(0, {a.cpu})
tools = dict(k.split("=", 1) for k in a.implementation)
files = [
    r["id"] + ".png" for r in csv.DictReader(a.manifest.open()) if r["split"] == "test"
]
ref = {(r["mode"], r["file"]): r for r in csv.DictReader(a.reference.open())}
a.out.mkdir(exist_ok=True, parents=True)
summary = []
for mode in ("default", "flush"):
    env = dict(os.environ, PNG_CAPTURE_DIR=str(a.traces / mode))
    stats = defaultdict(lambda: defaultdict(list))
    sizes = {}
    writer = None
    with (
        (a.out / (mode + ".csv")).open("w", newline="") as stream,
        (a.out / (mode + ".log")).open("w") as log,
    ):
        for n in range(8):
            order = list(tools)
            if n % 2 == 0:
                order.reverse()
            for idx, tool in enumerate(order):
                proc = subprocess.run(
                    [tools[tool], *files],
                    check=True,
                    env=env,
                    text=True,
                    stderr=log,
                    stdout=subprocess.PIPE,
                )
                seen = []
                for r in csv.DictReader(proc.stdout.splitlines()):
                    f = r["file"]
                    seen.append(f)
                    old = ref[mode, f]
                    for field in (
                        "level",
                        "method",
                        "window",
                        "mem",
                        "strategy",
                        "buffer",
                        "rows",
                        "syncs",
                        "raw_bytes",
                    ):
                        assert (
                            r[field] == old["bytes" if field == "raw_bytes" else field]
                        )
                    if tool == next(iter(tools)):
                        assert (
                            old["compressed_bytes"] == r["output_bytes"]
                            and old["deflate_calls"] == r["calls"]
                        )
                    size = int(r["output_bytes"])
                    assert sizes.setdefault((tool, f), size) == size
                    row = dict(implementation=tool, iteration=n, order=idx, **r)
                    if not writer:
                        writer = csv.DictWriter(
                            stream, fieldnames=row, lineterminator="\n"
                        )
                        writer.writeheader()
                    writer.writerow(row)
                    if n:
                        stats[tool][f].append(int(r["encode_ns"]))
                assert seen == files
                stream.flush()
                print(mode, n, tool, flush=True)
    first = next(iter(tools))
    base = sum(statistics.median(stats[first][f]) for f in files)
    stdbytes = sum(sizes[first, f] for f in files)
    for tool in tools:
        elapsed = sum(statistics.median(stats[tool][f]) for f in files)
        nbytes = sum(sizes[tool, f] for f in files)
        summary.append(
            {
                "mode": mode,
                "implementation": tool,
                "files": len(files),
                "input_bytes": sum(int(ref[mode, f]["bytes"]) for f in files),
                "compressed_bytes": nbytes,
                "size_percent": round(100 * (nbytes / stdbytes - 1), 3),
                "median_sum_s": round(elapsed / 1e9, 6),
                "speedup": round(base / elapsed, 5),
            }
        )
with (a.out / "summary.csv").open("w", newline="") as stream:
    writer = csv.DictWriter(stream, fieldnames=summary[0], lineterminator="\n")
    writer.writeheader()
    writer.writerows(summary)
