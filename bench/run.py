#!/usr/bin/env python3
"""Checks the compiler against a normal C compiler, program by program.

Each program is built twice: by the host compiler and run natively, and by
bin/driver into Verilog and simulated, with Verilator if it is installed and
Icarus otherwise. A program prints with __out(x) and returns a value from
main; both must match.

    python3 bench/run.py                     # bench/programs, bench/must_fail and examples
    python3 bench/run.py some/dir one.c      # your own choice
    CC=gcc-15 python3 bench/run.py           # a different reference compiler

Every program ends up as one of:
    pass         same output
    miscompiled  different output, or Verilog that does not build
    timeout      the simulation did not finish
    crash        the compiler itself died, or the hardware stopped with a
                 fault (stack overflow, or a jump to a missing state)
    rejected     the compiler said it does not support the program
    invalid      not a fair test: the host cannot build it, or it has
                 undefined behaviour, so there is no right answer

A program whose first line is `// expect: some text` must fail instead: it
passes only if the compiler or the simulated hardware prints that text, and
it is not built by the host. bench/must_fail holds these, as .c files or as
hand-written .s files.
"""
import argparse
import csv
import os
import re
import shutil
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "bin" / "bench"
STATUSES = ["pass", "miscompiled", "timeout", "crash", "rejected", "invalid"]

# The host's own build of a program: __out prints, main is renamed and wrapped
# so that its whole return value is printed, not just the exit code's 8 bits.
BEFORE = """extern int printf(const char *, ...);
static int __in(void) { return 0; }
static void __out(int x) { printf("out %d\\n", x); }
#define main program_main
"""
AFTER = """
#undef main
int main(void) { int r = program_main(); printf("done: result %d\\n", r); return 0; }
"""


def as_ilp32(source):
    """Gives `long` our size (4 bytes) on a host where it is 8."""
    source = re.sub(r"\blong\s+long\b", "__LL__", source)
    source = re.sub(r"\blong(\s+int)?\b", "int", source)
    source = re.sub(r"(?i)\b(0x[0-9a-f]+|\d+)(u?)l(u?)\b", r"\1\2\3", source)
    return source.replace("__LL__", "long long")


def default_simulator():
    return "verilator" if shutil.which("verilator") else "icarus"


def run(command, seconds):
    """Returns (exit code, output). The code is None if it ran too long."""
    try:
        done = subprocess.run(command, capture_output=True, text=True, errors="replace", timeout=seconds)
    except subprocess.TimeoutExpired:
        return None, ""
    return done.returncode, done.stdout + done.stderr


def results_in(output):
    """The lines both builds must agree on."""
    return [re.sub(r" after \d+ cycles", "", line)
            for line in output.splitlines() if line.startswith(("out ", "done: "))]


def first_error(output):
    lines = output.strip().splitlines()
    return next((line for line in lines if "error" in line), lines[0] if lines else "")


def compile_command(source, prefix, args):
    """bin/driver's command line. Without --memory the compiler sizes the memory itself."""
    memory = ["-m", str(args.memory)] if getattr(args, "memory", 0) else []
    return [args.driver] + memory + ["-o", str(prefix), str(source)]


def expectation(source):
    """The text after `// expect:` on the first line, or None for an ordinary program."""
    with open(source, errors="replace") as file:
        found = re.match(r"\s*//\s*expect:\s*(.+?)\s*$", file.readline())
    return found.group(1) if found else None


def simulate(prefix, args):
    """Builds and runs the simulation of prefix.v. Returns (problem, output):
    problem is None if it ran to the end, else a (status, detail) pair."""
    testbench = str(ROOT / "verilog" / "tb.v")
    if getattr(args, "simulator", default_simulator()) == "verilator":
        # -O0: building takes seconds instead of minutes, and running is still much faster than Icarus
        code, output = run(["verilator", "--binary", "--timing", "-Wno-fatal", "-Wno-lint", "-Wno-style",
                            "-O0", "-CFLAGS", "-O0", "--output-split", "5000", "--top-module", "tb",
                            "-Mdir", f"{prefix}_vl", testbench, f"{prefix}.v", "-o", "sim"], args.timeout)
        simulation = [f"{prefix}_vl/sim"]
    else:
        code, output = run(["iverilog", "-o", f"{prefix}.vvp", testbench, f"{prefix}.v"], args.timeout)
        simulation = ["vvp", f"{prefix}.vvp"]
    if code is None:
        shutil.rmtree(f"{prefix}_vl", ignore_errors=True)
        return ("timeout", f"building the simulator took over {args.timeout:.0f} seconds"), ""
    if code != 0:
        shutil.rmtree(f"{prefix}_vl", ignore_errors=True)
        return ("miscompiled", "bad Verilog: " + first_error(output)), output
    code, output = run(simulation + [f"+max={args.cycles}"], args.timeout)
    shutil.rmtree(f"{prefix}_vl", ignore_errors=True)  # tens of megabytes each
    if code is None:
        return ("timeout", f"still running after {args.timeout:.0f} seconds"), ""
    if "timeout" in output.splitlines():
        return ("timeout", f"still running after {args.cycles} cycles"), output
    fault = next((line for line in output.splitlines() if line.startswith("fault: ")), None)
    if fault:  # the hardware stopped itself: stack overflow, or a jump to a missing state
        return ("crash", "the hardware stopped with " + fault), output
    return None, output


def check_failure(source, expected, work, args, verdict):
    """A program that must fail: the compiler or the hardware must print `expected`."""
    prefix = work / "ours"
    code, output = run(compile_command(source, prefix, args), args.timeout)
    if code is None:
        return verdict("crash", "the compiler did not finish")
    if code < 0:
        return verdict("crash", f"the compiler was killed by signal {-code}")
    if code == 0:  # compiled: the failure must come from the hardware (a fault)
        problem, output = simulate(prefix, args)
        if problem and problem[0] == "timeout":
            return verdict(*problem)
    if expected in output:
        return verdict("pass")
    found = first_error(output) or "nothing"
    return verdict("miscompiled", f"expected '{expected}', got '{found}'")


def check(source, work, args):
    """Returns a row for the report."""
    row = {"program": os.path.relpath(source, ROOT), "status": "", "cycles": "", "compile_ms": "", "detail": ""}

    def verdict(status, detail=""):
        row.update(status=status, detail=detail)
        return row

    expected = expectation(source)
    if expected is not None:
        return check_failure(source, expected, work, args, verdict)

    # 1. what the answer should be
    host_c, host = work / "host.c", work / "host"
    host_c.write_text(BEFORE + "#line 1\n" + as_ilp32(source.read_text()) + AFTER)
    code, output = run([args.cc, "-w", "-fsigned-char", "-ffp-contract=off",
                        "-fsanitize=address,undefined,float-cast-overflow", "-fno-sanitize-recover=all",
                        "-o", str(host), str(host_c)], args.timeout)
    if code != 0:
        return verdict("invalid", "host: " + first_error(output))
    code, output = run([str(host)], args.timeout)
    if code != 0:
        return verdict("invalid", "host: " + ("ran too long" if code is None else first_error(output)))
    expected = results_in(output)

    # 2. our compiler
    prefix = work / "ours"
    start = time.perf_counter()
    code, output = run(compile_command(source, prefix, args), args.timeout)
    row["compile_ms"] = round((time.perf_counter() - start) * 1000)
    if code is None:
        return verdict("crash", "the compiler did not finish")
    if code < 0:
        return verdict("crash", f"the compiler was killed by signal {-code}")
    if code != 0:
        return verdict("rejected", first_error(output))

    # 3. simulate
    problem, output = simulate(prefix, args)
    if problem:
        return verdict(*problem)
    cycles = re.search(r"after (\d+) cycles", output)
    row["cycles"] = int(cycles.group(1)) if cycles else ""

    got = results_in(output)
    if got == expected:
        return verdict("pass")
    at = next((i for i, (a, b) in enumerate(zip(expected, got)) if a != b), min(len(expected), len(got)))
    wanted = expected[at] if at < len(expected) else "nothing"
    found = got[at] if at < len(got) else "nothing"
    return verdict("miscompiled", f"line {at + 1}: expected '{wanted}', got '{found}'")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("paths", nargs="*", type=Path, help="C files or folders of them")
    parser.add_argument("--cc", default=os.environ.get("CC", "gcc"), help="reference compiler")
    parser.add_argument("--driver", default=str(ROOT / "bin" / "driver"), help="compiler under test")
    parser.add_argument("--memory", type=int, default=0,
                        help="words of memory in the hardware (default: the compiler's own choice)")
    parser.add_argument("--timeout", type=float, default=120, help="seconds allowed for each step")
    parser.add_argument("--simulator", choices=["verilator", "icarus"], default=default_simulator())
    parser.add_argument("--cycles", type=int, default=10_000_000, help="clock cycles the hardware may run")
    args = parser.parse_args()

    sources = []
    for path in args.paths or [ROOT / "bench" / "programs", ROOT / "bench" / "must_fail", ROOT / "examples"]:
        if path.is_dir():  # assembly only when it says how it must fail: it has no host side
            found = list(path.rglob("*.c")) + [s for s in path.rglob("*.s") if expectation(s) is not None]
            sources += sorted(found)
        else:
            sources.append(path)
    if not sources:
        sys.exit("no C files found")

    version = run([args.cc, "--version"], args.timeout)[1].splitlines()[0]
    print(f"reference: {args.cc} ({version})\n")
    print(f"{'program':32} {'status':12} {'cycles':>9} {'compile ms':>10}")

    rows = []
    for number, source in enumerate(sources):
        work = OUT / f"{number}-{source.stem}"
        work.mkdir(parents=True, exist_ok=True)
        row = check(source.resolve(), work, args)
        rows.append(row)
        print(f"{row['program']:32} {row['status']:12} {row['cycles']:>9} {row['compile_ms']:>10}", flush=True)
        if row["detail"]:
            print(f"    {row['detail']}")

    with open(OUT / "results.csv", "w", newline="") as file:
        writer = csv.DictWriter(file, fieldnames=rows[0].keys())
        writer.writeheader()
        writer.writerows(rows)

    count = {status: sum(row["status"] == status for row in rows) for status in STATUSES}
    fair = len(rows) - count["invalid"]
    accepted = fair - count["rejected"] - count["crash"]
    print("\n" + ", ".join(f"{count[s]} {s}" for s in STATUSES))
    if fair:
        print(f"accepted {accepted} of {fair} ({100 * accepted / fair:.0f}%), "
              f"correct {count['pass']} of {fair} ({100 * count['pass'] / fair:.0f}%)")
    print(f"details: {os.path.relpath(OUT / 'results.csv')}")
    sys.exit(1 if count["miscompiled"] or count["crash"] or count["timeout"] else 0)


if __name__ == "__main__":
    main()
