# Results

Measured on 23 December 2026 with the compiler as of commit `7b25431`, on a
Mac (Apple M5, macOS 26.6) with Apple clang 21.0.0, Verilator 5.054 and
Csmith 2.3.0.

Checked again later the same day, at commit `cdec567`, after fixes to the
default memory size, stack-overflow detection and escape sequences: every
PolyBench result and cycle count below came out the same, and 40 new Csmith
programs were added to the table.

## How a result is checked

Every program is compiled twice: by clang, for the Mac, and by this compiler,
to Verilog that Verilator simulates. Each value the program writes with
`__out` must come out the same, bit for bit. On the Mac side, `long` is
rewritten to the 4 bytes it has on 32-bit ARM. Pointers stay 8 bytes there,
which matters only to a program that looks at a pointer's bytes or turns it
into a whole number.

clang's build runs with AddressSanitizer and UndefinedBehaviorSanitizer. A
program they object to, or one that clang's build cannot finish in time, is
dropped as **not a fair test**: C does not say what it should print, so no
answer from our hardware could be wrong.

The scripts are in this folder: `run.py` checks programs, `polybench.py` runs
PolyBench/C and `fuzz.py` runs Csmith.

## Regression programs

    make check

The 12 programs in `bench/programs` and `examples` all pass, and so do the 5
in `bench/must_fail`, which pass only if the compiler or the hardware fails
with the message they expect.

## PolyBench/C 4.2.1

    git clone --depth 1 https://github.com/MatthiasJReisinger/PolyBenchC-4.2.1.git bench/suites/polybench
    python3 bench/polybench.py

MINI data set, arrays on the stack. This compiler has no preprocessor, so
clang's preprocessor runs first. An adapter then removes `static` and turns
the `fprintf` that prints the results into `__out`; the kernels themselves are
unchanged.

**26 of the 30 kernels run and match clang.** The other four (cholesky,
correlation, deriche, gramschmidt) call `sqrt`, `exp` or `pow`, and there is
no math library yet. (Before 2D and 3D arrays were added, 2 kernels ran.)

| Kernel | Clock cycles |
|---|---:|
| 2mm | 1,343,549 |
| 3mm | 1,997,416 |
| adi | 5,704,128 |
| atax | 389,248 |
| bicg | 359,150 |
| covariance | 1,372,131 |
| doitgen | 1,275,495 |
| durbin | 161,148 |
| fdtd-2d | 4,867,536 |
| floyd-warshall | 25,363,177 |
| gemm | 1,637,371 |
| gemver | 621,068 |
| gesummv | 247,562 |
| heat-3d | 8,910,158 |
| jacobi-1d | 119,339 |
| jacobi-2d | 5,931,619 |
| lu | 7,446,221 |
| ludcmp | 7,203,974 |
| mvt | 387,482 |
| nussinov | 4,966,269 |
| seidel-2d | 9,344,040 |
| symm | 1,067,506 |
| syr2k | 1,661,963 |
| syrk | 1,111,159 |
| trisolv | 129,998 |
| trmm | 643,900 |

A cycle is one clock of the simulated hardware. It carries out one
instruction per clock, except that a `push` or `pop` of several registers
takes one clock per register, and the testbench's count includes one clock
more than the instructions run. Nothing has been synthesized for an FPGA yet,
so there is no clock speed and no area: these counts are not yet times.

## Csmith (random programs)

    brew install csmith
    python3 bench/fuzz.py --first 1101 --count 100 --no-pointers --timeout 900 --cycles 2000000000
    python3 bench/fuzz.py --first 5001 --count 40 --no-pointers --max-array-dim 3 --timeout 600 --cycles 500000000
    python3 bench/fuzz.py --first 6001 --count 40 --max-array-dim 3 --timeout 600 --cycles 500000000
    python3 bench/fuzz.py --first 7001 --count 40 --max-array-dim 3 --timeout 600 --cycles 500000000

Csmith writes random C programs that print a checksum of all their global
variables. It is told to leave out what the compiler does not support:
structs, unions, bit-fields, `volatile`, `const`, the comma operator and
jumps. It writes no floating point unless asked, and it is not asked yet, so
these programs do not test `float` and `double`.

| Programs | Run | Pass | Wrong | Not fair |
|---|---:|---:|---:|---:|
| seeds 1101–1200, no pointers, 1D arrays | 100 | 96 | 0 | 4 |
| seeds 5001–5040, no pointers, up to 3D arrays | 40 | 40 | 0 | 0 |
| seeds 6001–6040, pointers, up to 3D arrays | 40 | 38 | 0 | 2 |
| seeds 7001–7040, pointers, up to 3D arrays, at `cdec567` | 40 | 39 | 0 | 1 |

Six of the unfair tests are programs whose clang build, with the
sanitizers, was still running at the time limit. The seventh, seed 7001, gave
no answer either: run again by hand, clang's build printed nothing in a
minute.

Twelve of seeds 5001–5040 first timed out while the machine was heavily
loaded by other work. Run again, eleven passed. Seed 5011 is the largest
(115,000 instructions): run by hand, Verilator took 261 seconds to build it and
70 seconds to run it, and all 2,851 values matched.

## Not measured yet

- Synthesis: clock speed and area on an FPGA.
- Comparison with other C-to-hardware compilers, such as Bambu, Vericert and
  Vitis HLS.
- Other benchmark suites, such as CHStone and MachSuite.
