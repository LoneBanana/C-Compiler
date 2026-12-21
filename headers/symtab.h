#ifndef SYMTAB_H
#define SYMTAB_H

#include "parse_utils.h"

#define MAX_SCOPES 256

typedef enum { SYM_VAR, SYM_FUNC, SYM_BUILTIN, SYM_TYPE } SymbolKind;

typedef struct Symbol {
	SymbolKind kind;
	const char *name;
	int line;
	Type type;          /* a variable or typedef's type, or what a function returns */
	/* variables */
	bool global;
	int offset;         /* locals and parameters: bytes from the frame pointer */
	/* functions */
	int n_params;
	Type *params;
	bool defined;
	bool called;
	int frame_bytes;    /* space its locals need */
	struct Symbol *all; /* every symbol, so they outlive their scope */
} Symbol;

/* A trie where the pointer at the end of a word leads to what is known about
 * that name. One trie per scope: scopes[0] is global. */
typedef struct SymTrie {
	struct SymTrie *arr[256];
	Symbol *sym;        /* NULL: no name ends here */
} SymTrie;

typedef struct {
	SymTrie *scopes[MAX_SCOPES];
	int depth;          /* index of the innermost scope */
} SymTab;

int symtab_init(SymTab *t);
int enter_scope(SymTab *t);
void exit_scope(SymTab *t);
void symtab_free(SymTab *t);

/* Adds sym to the innermost scope. Returns -1 if out of memory. */
int declare(SymTab *t, Symbol *sym);
/* Searches from the innermost scope outwards. */
Symbol *lookup(const SymTab *t, const char *name);
/* Searches the innermost scope only. */
Symbol *lookup_current(const SymTab *t, const char *name);

#endif
