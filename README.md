Name of the game: Jabibo Compiler

A small C to FPGA compiler:

    C -> tokens -> tree -> checked tree -> ARM-style assembly -> Verilog

## Use

    make
    bin/driver examples/primes.c      # writes bin/primes.s and bin/primes.v
    bin/driver examples/countdown.s   # hand-written assembly -> bin/countdown.v
    make sim PROG=examples/primes.c   # also simulates (needs Icarus Verilog)

## Where things are

| File | Job |
|---|---|
| `src/lexer.c` | text to tokens |
| `src/parse_utils.c` | the grammar tables, the parser that walks them, the expression stacks |
| `src/trie.c` | trie of keywords and operators; each word ends at its `RuleNode` |
| `src/symtab.c` | one trie per scope, name to symbol |
| `src/sema.c` | names, types, conversions, stack frame layout |
| `src/types.c` | the size and rank of each type, and C's conversion rules |
| `src/codegen.c` | tree to assembly |
| `src/asm2v.c` | assembly to a Verilog state machine |
| `src/units.c` | the Verilog for `long long`, `float` and `double` |
| `verilog/tb.v` | testbench |

## Testing and results

    make check                  # compare every program in bench/programs with clang

Programs are checked against clang, value for value, in simulation; 26 of the
30 PolyBench/C kernels run and match. See [bench/RESULTS.md](bench/RESULTS.md)
for the numbers and how to reproduce them.

## The grammar

Each kind of statement is one line in `statement_rules` in `src/parse_utils.c`:

    {"if", NODE_IF, "( EXPR:left ) STMT:right [ else STMT:extra ]"},

Read it as: after `if` come `(`, an expression (the node's left child), `)`, a
statement (right child) and, optionally, `else` and another statement. A new
keyword that builds an existing kind of node needs only such a line; a new kind
of node also needs a case in `sema.c` and `codegen.c`. Operators and their
precedence are in `operator_rules` below it.

## The C it accepts

| Type | Bytes |
|---|---|
| `char` | 1 |
| `short` | 2 |
| `int`, `long`, `float`, pointers | 4 |
| `long long`, `double` | 8 |

The sizes are those of 32-bit ARM, so `long` is 4 bytes (on a 64-bit Mac or
Linux it is 8). Also: `void`, `signed` and `unsigned`, `typedef`,
arrays of up to three dimensions, strings, functions and recursion, `if`, `while`, `do`,
`for`, `break`, `continue`, `return`, casts and the usual operators. `__in()`
reads the input port and `__out(x)` writes the output port; both are `int`.

Not supported: `struct`, `union`, `enum`, `switch`, `sizeof`, `goto`,
`long double`, `static`, `const`, arrays of four or more dimensions, function
pointers, the preprocessor and the standard library.

### typedef

"T * x;" declares `x` if `T` names a type and multiplies if it names a variable.
So the parser keeps its own scoped table of names, using the same tries as
semantic analysis.

## The hardware

A program gets only what it uses. The first `add.f64` puts one double-precision
adder in the design; every later one shares it. A program with no floating
point has no floating-point hardware.

Each unit answers in a single clock. That is simple and simulates correctly,
but a divider or a `double` multiplier built this way would force a very slow
clock on a real FPGA. Spreading them over several clocks is still to be done.
Nothing has been synthesized; it has only been simulated.

## The assembly

`mov mvn add sub rsb mul sdiv udiv and orr eor lsl lsr asr sxtb uxtb sxth uxth
cmp ldr ldrb ldrsb ldrh ldrsh str strb strh push pop b bl bx`, conditional
`b<cond>` and `mov<cond>`, plus `in rd`, `out rs` and `halt`. Directives:
`.text`, `.data`, `.byte`, `.short`, `.word`, `.space`, `.balign`.

For 64-bit and floating-point work there are instructions with no operands,
such as `add.i64`, `mul.f32`, `cmp.f64` and `cvt.f64.i32` (to.from). They read
`r0` (with `r1` above it if 64 bits wide) and `r2` (with `r3`), and write `r0`
(with `r1`) or the flags.

It looks like ARM but is not binary compatible. Memory is addressed in bytes,
lowest byte first; loads and stores have only the `[rn, #offset]` form and
addresses must be aligned to the size. Stack overflow is not detected.

## Checking correctness

`make check` builds every program in `bench/programs` and `examples` twice, once
with the host's `gcc` (Apple clang on a Mac) and once through this compiler and
Icarus, and compares everything printed with `__out` and the value of `main`.
It reports each program as passed, miscompiled, timed out, crashed, rejected
(unsupported) or invalid (undefined behaviour, so there is no right answer).

    make check
    python3 bench/run.py some/folder one.c
    python3 bench/polybench.py            # what each PolyBench/C kernel still needs
    python3 bench/fuzz.py --count 200     # random programs from Csmith

The hardware is simulated with Verilator when it is installed (`brew install
verilator`), which is much faster on large programs, and Icarus otherwise;
`--simulator icarus` picks it. Both report the same cycle counts.

Programs that use `long` are adjusted on the host side, where it is 8 bytes.
The programs in `bench/programs` were written for this compiler, so their pass
rate says nothing about how much of a standard benchmark suite it accepts.

## License

MIT; see [LICENSE](LICENSE).
