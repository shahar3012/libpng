"""Record and check actual IDAT input rows, compression settings and flushes.

instrument.py --capture builds the two measurement binaries. Use a fresh
scratch directory for generated row files. This program accepts trusted
corpus inputs only.
"""

import argparse
import csv
import hashlib
import os
import struct
import subprocess
import tempfile
import zlib
from pathlib import Path

if not __debug__:
    raise SystemExit("Run validation with Python assertions enabled")


def png_stream(f):
    data = f.read_bytes()
    assert data[:8] == b"\x89PNG\r\n\x1a\n"
    pos = 8
    blocks = []
    while pos < len(data):
        length = int.from_bytes(data[pos : pos + 4], "big")
        chunk = data[pos + 4 : pos + 8 + length]
        assert len(chunk) == length + 4
        assert zlib.crc32(chunk) == int.from_bytes(
            data[pos + 8 + length : pos + 12 + length], "big"
        )
        if chunk[:4] == b"IDAT":
            blocks.append(chunk[4:])
        pos += 12 + length
    assert pos == len(data)
    d = zlib.decompressobj()
    raw = d.decompress(b"".join(blocks)) + d.flush()
    assert d.eof and not d.unused_data
    return raw, len(blocks)


def geometry(r):
    w, h, d, c, it = (
        int(r[k]) for k in ("width", "height", "depth", "color", "interlace")
    )
    bits = d * {0: 1, 2: 3, 3: 1, 4: 2, 6: 4}[c]
    passes = (
        [
            (0, 0, 8, 8),
            (4, 0, 8, 8),
            (0, 4, 4, 8),
            (2, 0, 4, 4),
            (0, 2, 2, 4),
            (1, 0, 2, 2),
            (0, 1, 1, 2),
        ]
        if it
        else [(0, 0, 1, 1)]
    )
    for x, y, dx, dy in passes:
        if x >= w or y >= h:
            continue
        n = ((w - x + dx - 1) // dx * bits + 7) // 8
        for unused in range(y, h, dy):
            yield n + 1


def audit(trace, out, meta):
    data = trace.read_bytes()
    assert data[:8] == b"PNGRW01\n"
    l, m, w, mem, st, buffer = struct.unpack_from(">6I", data, 8)
    assert l == 0 and m == 8 and 8 <= w <= 15 and 1 <= mem <= 9
    fields = {
        "file": out.name,
        "trace_sha256": hashlib.sha256(data).hexdigest(),
        "level": l - 1,
        "method": m,
        "window": w,
        "mem": mem,
        "strategy": st,
        "buffer": buffer,
    }
    counts = [0] * 5
    flushes = 0
    pos = 32
    offset = 0
    end = False
    inflated, chunks = png_stream(out)
    sizes = iter(geometry(meta))
    while pos < len(data):
        n, action = struct.unpack_from(">2I", data, pos)
        pos += 8
        if not action:
            assert n == next(sizes)
            counts[data[pos]] += 1
        elif action == zlib.Z_SYNC_FLUSH:
            assert not n
            flushes += 1
        elif action == zlib.Z_FINISH:
            assert not n and pos == len(data)
            end = True
        else:
            raise ValueError(action)
        assert data[pos : pos + n] == inflated[offset : offset + n]
        offset += n
        pos += n
    assert next(sizes, None) is None and end and offset == len(inflated)
    fields.update(rows=sum(counts), syncs=flushes, bytes=offset, chunks=chunks)
    fields.update(zip(["none", "sub", "up", "avg", "paeth"], counts))
    return fields


p = argparse.ArgumentParser(description=__doc__)
for name in ("parent", "candidate", "replay", "images", "scratch", "report"):
    p.add_argument(name, type=Path)
p.add_argument(
    "--manifest",
    type=Path,
    default=Path(__file__).resolve().parent.parent / "manifest.csv",
)
a = p.parse_args()
a.scratch.mkdir(parents=True, exist_ok=True)
a.report.parent.mkdir(parents=True, exist_ok=True)
meta = {r["id"] + ".png": r for r in csv.DictReader(a.manifest.open())}
summary = []
for mode, flags in [("default", []), ("flush", ["--flush=13"])]:
    files = [
        a.images / f
        for f, r in meta.items()
        if mode == "default" or r["split"] == "test"
    ]
    dest = a.scratch / mode
    dest.mkdir(exist_ok=True)
    with tempfile.TemporaryDirectory(dir=a.scratch) as tmpdir:
        tmp = Path(tmpdir)
        traces = tmp / "traces"
        traces.mkdir()
        old = tmp / "old"
        new = tmp / "new"
        for program, root, target in [
            (a.parent, dest, old),
            (a.candidate, traces, new),
        ]:
            target.mkdir()
            subprocess.run(
                [program, *flags, "--dir=" + str(target), *files],
                check=True,
                env=dict(os.environ, PNG_CAPTURE_DIR=str(root)),
                stdout=subprocess.DEVNULL,
            )
        for f in files:
            path = dest / (f.name + ".rows")
            if path.read_bytes() != (traces / path.name).read_bytes():
                raise SystemExit("different input to deflate: " + f.name)
            if (old / f.name).read_bytes() != (new / f.name).read_bytes():
                raise SystemExit("different PNG: " + f.name)
            summary.append(dict(mode=mode, **audit(path, old / f.name, meta[f.name])))
        proc = subprocess.run(
            [a.replay, "--verify=" + str(old), *files],
            stdout=subprocess.PIPE,
            check=True,
            text=True,
            env=dict(os.environ, PNG_CAPTURE_DIR=str(dest)),
        )
        rows = list(csv.DictReader(proc.stdout.splitlines()))
        assert len(rows) == len(files)
        for r, row in zip(rows, summary[-len(files) :]):
            assert r["file"] == row["file"] and int(r["raw_bytes"]) == row["bytes"]
            row["deflate_calls"] = int(r["calls"])
            row["compressed_bytes"] = int(r["output_bytes"])
        print(
            mode,
            len(files),
            "identical traces and PNGs, replayed with matching DEFLATE,",
            sum(int(r["raw_bytes"]) for r in rows),
            "input bytes,",
            sum(int(r["syncs"]) for r in rows),
            "sync flushes",
            flush=True,
        )
with a.report.open("w", newline="") as stream:
    writer = csv.DictWriter(stream, fieldnames=summary[0], lineterminator="\n")
    writer.writeheader()
    writer.writerows(summary)
