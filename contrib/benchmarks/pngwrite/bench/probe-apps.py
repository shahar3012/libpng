"""Check the public setters and zlib parameters of the 1.6 application tests."""

import argparse
import csv
import hashlib
import io
import os
import subprocess
import tempfile
from collections import Counter
from pathlib import Path

if not __debug__:
    raise SystemExit("Run validation with Python assertions enabled")

p = argparse.ArgumentParser(description=__doc__)
for key in ("apps", "images", "old_source", "old_build", "new_build", "out"):
    p.add_argument(key, type=Path)
a = p.parse_args()
here = Path(__file__).resolve().parent
files = [
    row["id"] + ".png"
    for row in csv.DictReader((here.parent / "manifest.csv").open())
    if row["split"] == "test"
]
assert len(files) == 60


def check(so, api, directory, lib):
    args = [a.apps / api / "encode", "--dir=" + str(directory)]
    env = dict(os.environ)
    env["LD_PRELOAD"] = str(so)
    env["LD_LIBRARY_PATH"] = str(lib.resolve()) + ":" + env.get("LD_LIBRARY_PATH", "")
    run = subprocess.run(
        args + [a.images / name for name in files],
        env=env,
        check=True,
        text=True,
        capture_output=True,
    )
    report = list(csv.DictReader(io.StringIO(run.stdout)))
    calls = []
    current = None
    assert "loaded " + str(lib.resolve()) + "/libpng16.so.16" in run.stderr
    for line in run.stderr.splitlines():
        if not line.startswith("probe "):
            continue
        call = line[6:]
        if call == "write":
            assert current is None
            current = []
        elif call == "end":
            assert current and any(t.startswith("init ") for t in current)
            calls.append(current)
            current = None
        else:
            assert current is not None
            current.append(call)
    assert current is None
    assert len(calls) == len(report) == len(files)
    results = []
    for name, row, trace in zip(files, report, calls):
        path = directory / name
        assert name == row["file"]
        assert path.stat().st_size == int(row["output_bytes"])
        results.append(
            {
                "application": api,
                "file": name,
                "calls": " | ".join(trace),
                "bytes": row["output_bytes"],
                "sha256": hashlib.sha256(path.read_bytes()).hexdigest(),
            }
        )
    return results


rows = []
with tempfile.TemporaryDirectory() as tmp:
    folder = Path(tmp)
    so = folder / "settings.so"
    subprocess.run(
        [
            os.environ.get("CC", "cc"),
            "-O2",
            "-fPIC",
            "-shared",
            "-Wall",
            "-Wextra",
            "-Werror",
            "-I" + str(a.old_source),
            "-I" + str(a.old_build),
            here / "app-settings.c",
            "-ldl",
            "-o",
            so,
        ],
        check=True,
    )
    for api in ("gd", "qt", "cv"):
        before = check(so, api, folder, a.old_build)
        after = check(so, api, folder, a.new_build)
        assert before == after
        counts = Counter(r["calls"] for r in before)
        print(api, len(before), "matched, most common traces", counts.most_common(3))
        rows.extend(before)
a.out.parent.mkdir(parents=True, exist_ok=True)
with a.out.open("w", newline="") as stream:
    dest = csv.DictWriter(stream, fieldnames=rows[0].keys(), lineterminator="\n")
    dest.writeheader()
    dest.writerows(rows)
