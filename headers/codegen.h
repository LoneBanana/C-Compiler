#ifndef CODEGEN_H
#define CODEGEN_H

#include <stdio.h>
#include "sema.h"

/* Writes ARM-style assembly for an analyzed program. Memory is addressed in
 * 32-bit words, so every int, char and pointer takes one address. */
int generate(const Node *program, FILE *out);

#endif
