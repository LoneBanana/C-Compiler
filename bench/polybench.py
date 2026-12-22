#!/usr/bin/env python3
"""What stands between this compiler and each PolyBench/C kernel, and a run of
the kernels that already fit.

    git clone --depth 1 https://github.com/MatthiasJReisinger/PolyBenchC-4.2.1.git bench/suites/polybench
    python3 bench/polybench.py

Kernels are preprocessed by clang (our compiler has no preprocessor) with the
smallest data set and arrays on the stack. To run one, an adapter removes
`static`, turns the `[40 + 0]` that PolyBench writes into `[40]`, and prints
the live-out values with __out instead of fprintf, bit for bit. The kernel's
own code is untouched.
"""
import argparse
import os
import re
import sys
from pathlib import Path

import run

SUITE = run.ROOT / "bench" / "suites" / "polybench"
OUT = run.OUT / "polybench"
STUBS = ["stdio.h", "stdlib.h", "string.h", "unistd.h", "math.h"]

# Things in a kernel that our compiler cannot take. The adapter deals with the
# ones marked True; the others need work on the compiler.
BLOCKERS = [
    ("2D/3D arrays", r"\]\s*\[", False),
    ("math library", r"\b(sqrtf?|powf?|expf?|ceil|floor|fabsf?|abs)\s*\(", False),
    ("struct", r"\bstruct\b", False),
    ("sizeof", r"\bsizeof\b", False),
    ("comma operator", r"\bfor\s*\([^;()]*,", False),
    ("static", r"\bstatic\b", True),
    ("size like [40 + 0]", r"\+\s*0\s*\]", True),
]


def preprocess(source, dataset):
    """The kernel's own lines after the preprocessor, without system headers."""
    stubs = OUT / "stubs"
    stubs.mkdir(parents=True, exist_ok=True)
    for name in STUBS:
        (stubs / name).write_text("")
    code, output = run.run(["clang", "-E", "-nostdinc", "-I", str(stubs), "-I", str(SUITE / "utilities"),
                            "-I", str(source.parent), "-DPOLYBENCH_STACK_ARRAYS", f"-D{dataset}_DATASET",
                            str(source)], 60)
    if code != 0:
        sys.exit(f"{source.name}: {run.first_error(output)}")
    lines, ours = [], False
    for line in output.splitlines():
        marker = re.match(r'# \d+ "(.*)"', line)
        if marker:
            ours = Path(marker.group(1)).parent == source.parent
        elif ours and line.strip() and not line.startswith("#"):
            lines.append(line)
    return "\n".join(lines) + "\n"


def functions(text):
    """Splits preprocessed code into (name, text) for each top-level function."""
    found, depth, start = [], 0, 0
    for i, c in enumerate(text):
        if c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                piece = text[start:i + 1]
                name = re.search(r"(\w+)\s*\(", piece)
                found.append((name.group(1) if name else "", piece))
                start = i + 1
    return found


def adapt(text):
    """The kernel as a program our compiler and clang can both check."""
    def dump(match):
        form, value = match.group(1), match.group(2)
        if "d" in form and "lf" not in form:
            return f"__out({value});"
        return f"{{ double v_ = {value}; int *w_ = (int *) &v_; __out(w_[0]); __out(w_[1]); }}"

    text = re.sub(r"\bstatic\b", "", text)
    text = re.sub(r"\+\s*0\s*\]", "]", text)
    # values become __out; the banners around them go
    text = re.sub(r'fprintf\s*\(\s*stderr\s*,\s*"([^"]*%[^"s]*)"\s*,\s*([^;]*)\)\s*;', dump, text)
    text = re.sub(r"fprintf\s*\([^;]*\)\s*;", ";", text)
    text = re.sub(r"int\s+main\s*\([^)]*\)", "int main()", text)
    text = re.sub(r"if\s*\(\s*argc\s*>\s*42[^\n]*?strcmp\([^)]*\)\s*\)", "", text)
    return text


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--dataset", default="MINI", choices=["MINI", "SMALL", "MEDIUM"])
    args = parser.parse_args()
    if not SUITE.is_dir():
        sys.exit(__doc__)

    kernels = [SUITE / line.strip() for line in (SUITE / "utilities" / "benchmark_list").read_text().split()]
    run_args = argparse.Namespace(cc=os.environ.get("CC", "gcc"), driver=str(run.ROOT / "bin" / "driver"),
                                  memory=65536, timeout=300, cycles=100_000_000)
    needs, ready = {}, []
    for source in sorted(kernels, key=lambda p: p.stem):
        text = preprocess(source, args.dataset)
        body = "".join(piece for name, piece in functions(text) if name not in ("main", "print_array"))
        found = [(label, handled) for label, pattern, handled in BLOCKERS if re.search(pattern, body)]
        needs[source.stem] = [label for label, handled in found if not handled]
        print(f"{source.stem:16} {', '.join(needs[source.stem]) or 'nothing but the adapter'}")
        if not needs[source.stem]:
            work = OUT / source.stem
            work.mkdir(parents=True, exist_ok=True)
            program = work / f"{source.stem}.c"
            program.write_text(adapt(text))
            ready.append((program, work))

    print(f"\nkernels needing each feature, of {len(needs)}:")
    for label, _, handled in BLOCKERS:
        count = sum(label in found for found in needs.values())
        if not handled and count:
            print(f"  {label:18} {count}")

    print(f"\nrunning the {len(ready)} that need nothing else:")
    for program, work in ready:
        row = run.check(program.resolve(), work, run_args)
        print(f"  {program.stem:16} {row['status']:12} {row['cycles']:>9} cycles  {row['detail']}")


if __name__ == "__main__":
    main()
