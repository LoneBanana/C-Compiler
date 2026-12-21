#ifndef CODEGEN_H
#define CODEGEN_H

#include <stdio.h>
#include "sema.h"

/* Writes ARM-style assembly for an analyzed program. Memory is addressed in
 * bytes; registers hold 32 bits, so long long and double use two of them. */
int generate(const Node *program, FILE *out);

#endif
