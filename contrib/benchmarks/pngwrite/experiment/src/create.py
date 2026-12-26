"""Build a private, uninstalled experiment from an exact zlib Git revision."""

import argparse
import os
import subprocess
from pathlib import Path

p = argparse.ArgumentParser(description=__doc__)
p.add_argument("source", type=Path)
p.add_argument("out", type=Path)
p.add_argument("--match", action="store_true")
p.add_argument("--adler", action="store_true")
p.add_argument("--runs", action="store_true")
p.add_argument("--filtered", action="store_true")
p.add_argument("--flags", default="")
args = p.parse_args()
if args.filtered and not args.match:
    p.error("--filtered requires --match")
root = Path(__file__).resolve().parent
base = "99623ef7097352da7993ba614161fd6a311e046e"
required = {"avx512f", "avx512bw", "avx512_vnni"}
if not required.issubset(Path("/proc/cpuinfo").read_text().split()):
    raise SystemExit("Requires AVX-512F, BW and VNNI")
tmp = args.out.resolve()
src = tmp / "source"
src.mkdir(parents=True)
arc = subprocess.check_output(["git", "-C", args.source, "archive", base])
subprocess.run(["tar", "xf", "-", "-C", src], input=arc, check=True)


def put(filename, kind, before, insert):
    path = src / filename
    source = path.read_text()
    pos = source.index(before)
    head = "/* Modified benchmark-only zlib 1.4 copy. See LICENSE. */\n"
    source = source[:pos] + (root / (kind + ".h")).read_text() + "\n" + source[pos:]
    source = source.replace(before, before + "\n" + insert, 1)
    path.write_text(head + source)


if args.match:
    put(
        "deflate.c",
        "lz",
        "local uInt longest_match(deflate_state *s, IPos cur_match) {",
        """    if (s->lookahead >= MAX_MATCH && s->prev_length > 0 &&
        s->prev_length < MAX_MATCH && s->nice_match <= MAX_MATCH)
        return exact_full_match(s, cur_match);""",
    )
if args.filtered:
    file = src / "deflate.c"
    text = file.read_text()
    slow = "local block_state deflate_slow(deflate_state *s, int flush) {"
    head, body = text.split(slow)
    call = "            s->match_length = longest_match (s, hash_head);"
    assert body.count(call) == 1
    body = body.replace(
        call,
        """            if (s->strategy == Z_FILTERED && s->nice_match >= 6 &&
                s->nice_match <= MAX_MATCH && s->lookahead >= MAX_MATCH &&
                s->prev_length < MAX_MATCH)
                s->match_length = filtered_match(s, hash_head);
            else
                s->match_length = longest_match (s, hash_head);""",
    )
    file.write_text(head + (root / "filtered.h").read_text() + "\n" + slow + body)
if args.runs:
    file = src / "deflate.c"
    text = file.read_text()
    token = "            s->prev_length -= 2;"
    assert text.count(token) == 1
    text = text.replace(token, token + (root / "run.h").read_text())
    if not args.match:
        text = "/* Modified benchmark-only zlib 1.4 copy. See LICENSE. */\n" + text
    file.write_text(text)
if args.adler:
    put(
        "adler32.c",
        "adler",
        "uLong ZEXPORT adler32_z(uLong adler, const Bytef *buf, z_size_t len) {",
        "",
    )
    file = src / "adler32.c"
    text = file.read_text()
    i = text.index("    /* do length NMAX blocks")
    text = (
        text[:i]
        + """    while (len >= 128) {
        unsigned blocks = len < NMAX ? (unsigned)(len / 64) : NMAX / 64;
        update_adler_vectors(&adler, &sum2, buf, blocks);
        len -= 64 * blocks;
        buf += 64 * blocks;
    }

"""
        + text[i:]
    )
    file.write_text(text)
build = tmp / "build"
flags = "-mavx512f -mavx512bw -mavx512vnni " + args.flags
subprocess.run(
    [
        "cmake",
        "-S",
        src,
        "-B",
        build,
        "-DCMAKE_BUILD_TYPE=Release",
        "-DCMAKE_C_FLAGS=" + flags,
        "-DZLIB_BUILD_TESTING=ON",
        "-DZLIB_INSTALL=ON",
        "-DCMAKE_INSTALL_PREFIX=" + str(tmp / "local"),
    ],
    check=True,
)
subprocess.run(
    ["cmake", "--build", build, "-j" + os.environ.get("JOBS", "2")], check=True
)
subprocess.run(["ctest", "--test-dir", build, "--output-on-failure"], check=True)
