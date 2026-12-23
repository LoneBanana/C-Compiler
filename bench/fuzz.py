#!/usr/bin/env python3
"""Random testing with Csmith: generate C programs and compare, as run.py does.

    brew install csmith
    python3 bench/fuzz.py --count 200
    python3 bench/fuzz.py --first 17 --count 1 --no-pointers   # one program again
    python3 bench/fuzz.py --max-array-dim 3                     # with 2D and 3D arrays

Csmith is told to leave out what the compiler has no support for. An adapter
then does what our missing preprocessor would, removes `static` and `inline`,
and prints every global's final value with __out in place of Csmith's checksum.
The host and our compiler are given the same adapted file, so a difference is a
bug in one of them. Files are kept in bin/bench/fuzz/<seed>/.
"""
import argparse
import collections
import concurrent.futures
import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import run

OUT = run.OUT / "fuzz"

# Features Csmith must not use.
ALWAYS = ["--no-structs", "--no-unions", "--no-bitfields", "--no-packed-struct", "--no-volatiles",
          "--no-volatile-pointers", "--no-consts", "--no-const-pointers", "--no-comma-operators",
          "--no-jumps"]

# What stands in for csmith.h: its types and limits, without the C library.
HEADER = """
typedef signed char int8_t;      typedef unsigned char uint8_t;
typedef short int16_t;           typedef unsigned short uint16_t;
typedef int int32_t;             typedef unsigned int uint32_t;
typedef long long int64_t;       typedef unsigned long long uint64_t;
#define INT8_MAX 127
#define INT8_MIN (-128)
#define UINT8_MAX 255
#define INT16_MAX 32767
#define INT16_MIN (-32768)
#define UINT16_MAX 65535
#define INT32_MAX 2147483647
#define INT32_MIN (-2147483647 - 1)
#define UINT32_MAX 4294967295U
#define INT64_MAX 9223372036854775807LL
#define INT64_MIN (-9223372036854775807LL - 1)
#define UINT64_MAX 18446744073709551615ULL
#define INT_MAX INT32_MAX
#define INT_MIN INT32_MIN
#define UINT_MAX UINT32_MAX
#define STATIC static
#define FUNC_NAME(x) safe_##x
#define LOG_INDEX
#define LOG_EXEC
#define UNDEFINED(x) (x)
#define platform_main_begin()
#define platform_main_end(crc, flag)
#define crc32_gentab()
#define transparent_crc(value, name, flag) \\
    do { __out((int) (value)); __out((int) ((uint64_t) (value) >> 32)); } while (0)
"""


def preprocess(source, *include):
    command = ["clang", "-E", "-P", "-nostdinc"]
    for folder in include:
        command += ["-I", str(folder)]
    return subprocess.run(command + [str(source)], capture_output=True, text=True, check=True).stdout


def safe_functions(include):
    """Csmith's overflow-proof arithmetic, one entry per function."""
    wrapper = OUT / "safe.c"
    wrapper.write_text('#include "csmith.h"\n#include "safe_math.h"\n')
    text = preprocess(wrapper, OUT / "include", include)
    found = {}
    for piece in re.findall(r"^static.*?^}", text, re.M | re.S):
        found[re.search(r"(safe_\w+)", piece).group(1)] = piece
    return found


def adapt(program, safe):
    typedefs = "\n".join(line for line in HEADER.splitlines() if line.startswith("typedef"))
    # keep only the arithmetic the program calls, so nothing unused can get it rejected
    used = sorted(set(re.findall(r"\bsafe_\w+", program)) & set(safe))
    text = "\n".join([typedefs] + [safe[name] for name in used] + [program])
    text = re.sub(r"\b(static|inline)\b", "", text)
    text = re.sub(r"^\s*long __undefined;\n", "", text, flags=re.M)  # never used
    text = re.sub(r"int\s+main\s*\([^)]*\)", "int main()", text)
    text = re.sub(r'if\s*\(argc == 2 && strcmp\(argv\[1\], "1"\) == 0\)[^;]*;', "", text)
    return re.sub(r"if\s*\(print_hash_value\)\s*printf\([^;]*\);", "", text)


def one(seed, csmith_args, include, safe, run_args):
    work = OUT / str(seed)
    shutil.rmtree(work, ignore_errors=True)
    work.mkdir(parents=True)
    raw = work / "csmith.c"
    subprocess.run(["csmith", "--seed", str(seed), *ALWAYS, *csmith_args, "-o", str(raw)],
                   check=True, capture_output=True, cwd=work, timeout=120)
    program = work / f"seed{seed}.c"
    body = preprocess(raw, OUT / "include")
    # the typedefs the header brought are added again by adapt()
    body = re.sub(r"^typedef (signed |unsigned )?(char|short|int|long long) u?int\d+_t;.*\n", "", body, flags=re.M)
    program.write_text(adapt(body, safe))
    return seed, run.check(program.resolve(), work, run_args)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--count", type=int, default=100)
    parser.add_argument("--first", type=int, default=1, help="first seed")
    parser.add_argument("--seeds", type=int, nargs="+", help="exactly these seeds, instead of --first and --count")
    parser.add_argument("--no-pointers", action="store_true", help="ask Csmith for programs without pointers")
    parser.add_argument("--max-array-dim", type=int, choices=[1, 2, 3], default=1,
                        help="most dimensions an array may have (a seed gives another program for each)")
    parser.add_argument("--jobs", type=int, default=os.cpu_count())
    parser.add_argument("--timeout", type=float, default=60, help="seconds allowed for each step")
    parser.add_argument("--cycles", type=int, default=10_000_000, help="clock cycles the hardware may run")
    parser.add_argument("--simulator", choices=["verilator", "icarus"], default=run.default_simulator())
    args = parser.parse_args()
    if shutil.which("csmith") is None:
        sys.exit("csmith is not installed")

    includes = sorted((Path(shutil.which("csmith")).resolve().parent.parent / "include").glob("csmith*"))
    include = includes[0]
    (OUT / "include").mkdir(parents=True, exist_ok=True)
    (OUT / "include" / "csmith.h").write_text(HEADER)
    safe = safe_functions(include)
    csmith_args = ["--max-array-dim", str(args.max_array_dim)] + (["--no-pointers"] if args.no_pointers else [])
    run_args = argparse.Namespace(cc=os.environ.get("CC", "gcc"), driver=str(run.ROOT / "bin" / "driver"),
                                  memory=65536, timeout=args.timeout, cycles=args.cycles,
                                  simulator=args.simulator)

    count = collections.Counter()
    reasons = collections.Counter()
    bad = []
    slow = []
    seeds = args.seeds or range(args.first, args.first + args.count)
    with concurrent.futures.ThreadPoolExecutor(args.jobs) as pool:
        jobs = [pool.submit(one, seed, csmith_args, include, safe, run_args) for seed in seeds]
        for job in concurrent.futures.as_completed(jobs):
            seed, row = job.result()
            count[row["status"]] += 1
            if row["status"] == "rejected":
                reasons[re.sub(r"'[^']*'", "'..'", re.sub(r"^line \d+: ", "", row["detail"]))] += 1
            elif row["status"] in ("miscompiled", "crash"):
                bad.append((seed, row["status"], row["detail"]))
            elif row["status"] == "timeout":
                slow.append(seed)

    print(f"{len(seeds)} programs, seeds {min(seeds)} to {max(seeds)}"
          + (", without pointers" if args.no_pointers else "")
          + (f", arrays of up to {args.max_array_dim} dimensions" if args.max_array_dim > 1 else ""))
    print("  " + ", ".join(f"{count[s]} {s}" for s in run.STATUSES))
    if reasons:
        print("why programs were rejected (first error only):")
        for reason, n in reasons.most_common():
            print(f"  {n:4}  {reason}")
    if slow:
        print("timed out, so not yet checked: seeds " + " ".join(map(str, sorted(slow))))
    if bad:
        print("wrong results:")
        for seed, status, detail in sorted(bad):
            print(f"  seed {seed}: {status}: {detail}")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
