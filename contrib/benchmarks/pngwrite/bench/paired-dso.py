"""Analyze same-process.c results. Times include writer or reader cleanup."""

import argparse
import csv
import statistics as st
from collections import defaultdict
from pathlib import Path

if not __debug__:
    raise SystemExit("Run validation with Python assertions enabled")

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("results", type=Path)
a = p.parse_args()
dest = a.results / "stats"
dest.mkdir(exist_ok=True)
rows = []
files = []
for path in sorted((a.results / "raw" / "paired").glob("*.csv")):
    mode = path.stem[:-2]
    expected_files, pairs = {
        "scans": (5, 41),
        "classic": (60, 15),
        "wide": (60, 16),
        "portable": (60, 15),
        "bgra": (31, 15),
        "decode": (60, 15),
        "column": (3, 15),
    }[mode]
    times = defaultdict(lambda: [{}, {}])
    per_file = {}
    for r in csv.DictReader(path.open()):
        f = r["file"]
        w = int(r["writer"])
        x = int(r["pass"])
        assert x not in times[f][w] and (x - 1 + int(r["order"])) % 2 == w
        times[f][w][x] = int(r["wall_ns"]), int(r["cpu_ns"])
        n = int(r["output_bytes"])
        assert per_file.setdefault(f, n) == n
    assert len(times) == expected_files
    for index, clock in enumerate(["wall", "cpu"]):
        total = [0, 0]
        ratios = []
        for f, case in sorted(times.items()):
            expected = set(range(1, pairs + 1))
            assert set(case[0]) == set(case[1]) == expected
            med = [st.median(t[index] for t in series.values()) for series in case]
            for w in range(2):
                total[w] += med[w]
            paired = [case[0][k][index] / case[1][k][index] for k in sorted(expected)]
            ratios.extend(paired)
            files.append(
                {
                    "series": path.stem[-2:],
                    "mode": mode,
                    "file": f,
                    "clock": clock,
                    "pairs": pairs,
                    "before_ns": med[0],
                    "after_ns": med[1],
                    "speedup": round(med[0] / med[1], 5),
                    "median_paired": round(st.median(paired), 5),
                    "output_bytes": per_file[f],
                }
            )
        rows.append(
            {
                "series": path.stem[-2:],
                "mode": mode,
                "clock": clock,
                "files": len(times),
                "pairs": pairs,
                "before_s": round(total[0] / 1e9, 6),
                "after_s": round(total[1] / 1e9, 6),
                "speedup": round(total[0] / total[1], 5),
                "median_paired": round(st.median(ratios), 5),
                "output_bytes": sum(per_file.values()),
            }
        )
for name, table in [("paired-dso", rows), ("paired-by-file", files)]:
    if not table:
        raise SystemExit("Missing same-process measurements")
    with (dest / (name + ".csv")).open("w", newline="") as stream:
        w = csv.DictWriter(stream, fieldnames=table[0], lineterminator="\n")
        w.writeheader()
        w.writerows(table)
