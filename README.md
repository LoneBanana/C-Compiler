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
| `src/sema.c` | names, types, stack frame layout |
| `src/codegen.c` | tree to assembly |
| `src/asm2v.c` | assembly to a Verilog state machine |
| `verilog/tb.v` | testbench |

## The grammar

Each kind of statement is one line in `statement_rules` in `src/parse_utils.c`:

    {"if", NODE_IF, "( EXPR:left ) STMT:right [ else STMT:extra ]"},

Read it as: after `if` come `(`, an expression (the node's left child), `)`, a
statement (right child) and, optionally, `else` and another statement. A new
keyword that builds an existing kind of node needs only such a line; a new kind
of node also needs a case in `sema.c` and `codegen.c`. Operators and their
precedence are in `operator_rules` below it.

## The C it accepts

`int`, `unsigned`, `char`, `void`, pointers, one-dimensional arrays, strings,
functions and recursion, `if`, `while`, `do`, `for`, `break`, `continue`,
`return`, casts and the usual operators. `__in()` reads the input port and
`__out(x)` writes the output port.

Not supported: `struct`, `union`, `enum`, `typedef`, `switch`, `sizeof`, `goto`,
floating point, `long`/`short`, `static`, `const`, multi-dimensional arrays,
function pointers, the preprocessor and the standard library.

## The assembly

`mov mvn add sub rsb mul sdiv udiv and orr eor lsl lsr asr sxtb uxtb cmp ldr str
push pop b bl bx`, conditional `b<cond>` and `mov<cond>`, plus `in rd`, `out rs`
and `halt`. Directives: `.text`, `.data`, `.word`, `.space`.

It looks like ARM but is not binary compatible: memory is addressed in 32-bit
words, and `ldr` has only the `[rn, #offset]` form. Stack overflow is not
detected.
