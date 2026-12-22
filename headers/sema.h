#ifndef SEMA_H
#define SEMA_H

#include "symtab.h"
#include "types.h"

/* Resolves every name, checks types, adds a NODE_CAST wherever a value changes
 * type and lays out stack frames, writing the results into the tree. Returns -1
 * after printing the first error.
 * *symbols receives every symbol made; free it with free_symbols. */
int analyze(Node *program, Symbol **symbols);
void free_symbols(Symbol *symbols);

/* The value of a constant expression, such as a global initializer: in `f` for
 * float and double, otherwise in `i`. */
typedef struct {
	long long i;
	double f;
} Const;

bool const_value(const Node *n, Const *out);

/* Is n an address known before the program runs? That is &g, &a[3], the name of
 * a global array, and those plus or minus a constant. If so, it is `offset`
 * bytes into the global variable *sym. A global pointer may be set to one. */
bool address_value(const Node *n, const struct Symbol **sym, long long *offset);

#endif
