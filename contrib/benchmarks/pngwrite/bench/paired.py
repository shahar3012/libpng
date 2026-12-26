"""Run paired warm-up and timed passes, alternating which binary goes first."""

import argparse
import csv
import io
import os
import random
import subprocess
import time
from pathlib import Path

if not __debug__:
    raise SystemExit("Run validation with Python assertions enabled")


def run():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("bin", type=Path)
    parser.add_argument("images", type=Path)
    parser.add_argument("csv", type=Path)
    parser.add_argument("--cpu", type=int, default=1)
    parser.add_argument("--passes", type=int, default=7)
    parser.add_argument(
        "--rotate",
        action="store_true",
        help="rotate the starting implementation after each reversed pair",
    )
    parser.add_argument("--split", default="all")
    parser.add_argument(
        "--shuffle",
        type=int,
        help="shuffle cases identically within each pair, with this seed",
    )
    parser.add_argument("--profile", action="store_true")
    parser.add_argument("--kernel", action="store_true")
    parser.add_argument("--budget", type=int, default=131072)
    parser.add_argument(
        "--manifest",
        type=Path,
        default=Path(__file__).resolve().parent.parent / "manifest.csv",
    )
    parser.add_argument("--implementations", nargs="+", default=["parent", "candidate"])
    parser.add_argument("--flags", default="")
    args = parser.parse_args()
    suffix = "-kernel" if args.kernel else "-profile" if args.profile else ""
    flags = args.flags.split()
    if args.profile:
        flags += ["--profile"]
    if args.kernel:
        inputs = [args.images / "328.png", str(args.budget)]
    elif args.split == "synthetic":
        inputs = sorted(args.images.glob("*.png"))
    else:
        rows = list(csv.DictReader(args.manifest.open()))
        fields = args.split.split(",")
        inputs = [
            args.images / (row["id"] + ".png")
            for row in rows
            if args.split == "all"
            or row["split"] in fields
            or (args.split == "primary" and row["split"] != "mixed")
            or (
                args.split == "fallback"
                and (
                    int(row["depth"]) < 8
                    or row["color"] == "3"
                    or row["interlace"] == "1"
                    or int(row["width"]) * int(row["height"]) <= 1024
                )
            )
        ]
    assert inputs and args.passes >= 1
    if args.cpu >= 0:
        os.sched_setaffinity(0, {args.cpu})
    print(
        "timing",
        args.csv.name,
        "inputs",
        len(inputs),
        "cpu",
        os.sched_getaffinity(0),
        flush=True,
    )
    args.csv.parent.mkdir(parents=True, exist_ok=True)
    ref = {}
    rng = random.Random(args.shuffle)
    writer = None
    with (
        args.csv.open("w", newline="") as out,
        args.csv.with_suffix(".log").open("w") as log,
    ):
        for n in range(args.passes + 1):
            if args.shuffle is not None and not args.kernel:
                rng.shuffle(inputs)
            programs = args.implementations
            if args.rotate and n:
                shift = ((n - 1) // 2) % len(programs)
                programs = programs[shift:] + programs[:shift]
            if not n % 2:
                programs = programs[::-1]
            for order, name in enumerate(programs):
                exe = args.bin / (name + suffix)
                cmd = [str(exe), *flags, *map(str, inputs)]
                t = time.time()
                proc = subprocess.run(
                    cmd,
                    stderr=log,
                    capture_output=False,
                    stdout=subprocess.PIPE,
                    check=True,
                    text=True,
                )
                data = list(csv.DictReader(io.StringIO(proc.stdout)))
                if not args.kernel:
                    assert len(data) == len(inputs)
                for record in data:
                    if args.kernel:
                        key = tuple(
                            record[x]
                            for x in ("pattern", "bpp", "bytes", "mask", "turns")
                        )
                        check = record["checksum"]
                    else:
                        key = record["file"]
                        check = (record["raw_bytes"], record["output_bytes"])
                        if args.profile:
                            check += tuple(
                                record[x]
                                for x in (
                                    "peak_bytes",
                                    "allocations",
                                    "idats",
                                    "none",
                                    "sub",
                                    "up",
                                    "average",
                                    "paeth",
                                    "deflate_calls",
                                )
                            )
                    if check != ref.setdefault(key, check):
                        raise SystemExit(
                            "different output for "
                            + str(key)
                            + ": "
                            + str((ref[key], check))
                        )
                    row = {
                        "implementation": name,
                        "pass": n,
                        "order": order,
                        "split": args.split,
                        "settings": args.flags or "default",
                        **record,
                    }
                    if writer is None:
                        writer = csv.DictWriter(
                            out, fieldnames=row.keys(), lineterminator="\n"
                        )
                        writer.writeheader()
                    writer.writerow(row)
                out.flush()
                print("pass", n, name, round(time.time() - t, 2), "s", flush=True)


if __name__ == "__main__":
    run()
