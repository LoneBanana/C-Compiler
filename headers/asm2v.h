#ifndef ASM2V_H
#define ASM2V_H

#include <stdio.h>

/* Turns ARM-style assembly (plus in, out, halt) into a Verilog module `top`:
 * a state machine with one state per instruction. mem_words (of 32 bits) 0
 * picks a size.
 * Returns -1 after printing an error. */
int asm_to_verilog(const char *asm_path, FILE *out, long mem_words);

#endif
