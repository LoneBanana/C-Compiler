#ifndef SEMA_H
#define SEMA_H

#include "symtab.h"

/* Resolves every name, checks types and lays out stack frames, writing the
 * results into the tree. Returns -1 after printing the first error.
 * *symbols receives every symbol made; free it with free_symbols. */
int analyze(Node *program, Symbol **symbols);
void free_symbols(Symbol *symbols);

/* Value of a constant expression, such as a global initializer. */
bool const_value(const Node *n, long *out);

#endif
