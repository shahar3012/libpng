"""Compare very long PNGs byte for byte, without retaining them."""

import os
import subprocess
import sys


def compare(exe, a, b, *args):
    def run(lib):
        return subprocess.Popen(
            [exe, *args],
            stdout=subprocess.PIPE,
            env=dict(
                os.environ, LD_LIBRARY_PATH=lib + ":" + os.getenv("LD_LIBRARY_PATH", "")
            ),
        )

    total = 0
    with run(a) as old, run(b) as new:
        while True:
            left = old.stdout.read(1024**2)
            right = new.stdout.read(1024**2)
            if left != right:
                raise SystemExit(f"different output in block starting at {total}")
            total += len(left)
            if not left:
                break
        if old.wait() or new.wait():
            raise SystemExit("writer failure")
    print(*args, "compared", total, "bytes")


if __name__ == "__main__":
    compare(*sys.argv[1:])
