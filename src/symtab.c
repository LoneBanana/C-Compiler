#include <stdio.h>
#include <stdlib.h>
#include "symtab.h"

int symtab_init(SymTab *t) {
	t->depth = 0;
	t->scopes[0] = calloc(1, sizeof(SymTrie));
	return t->scopes[0] ? 0 : -1;
}

int enter_scope(SymTab *t) {
	if (t->depth + 1 >= MAX_SCOPES) {
		fprintf(stderr, "error: more than %d nested scopes\n", MAX_SCOPES - 1);
		return -1;
	}
	SymTrie *scope = calloc(1, sizeof(SymTrie));
	if (scope == NULL) return -1;
	t->scopes[++t->depth] = scope;
	return 0;
}

static void free_symtrie(SymTrie *node) {
	if (node == NULL) return;
	for (int i = 0; i < 256; i++) free_symtrie(node->arr[i]);
	free(node);
}

/* Forgets every name declared since the matching enter_scope. */
void exit_scope(SymTab *t) {
	free_symtrie(t->scopes[t->depth]);
	t->scopes[t->depth] = NULL;
	t->depth--;
}

void symtab_free(SymTab *t) {
	while (t->depth >= 0) exit_scope(t);
}

int declare(SymTab *t, Symbol *sym) {
	SymTrie *node = t->scopes[t->depth];
	for (const char *s = sym->name; *s; s++) {
		unsigned char c = (unsigned char) *s;
		if (node->arr[c] == NULL) {
			node->arr[c] = calloc(1, sizeof(SymTrie));
			if (node->arr[c] == NULL) return -1;
		}
		node = node->arr[c];
	}
	node->sym = sym;
	return 0;
}

static Symbol *find_in(const SymTrie *node, const char *s) {
	while (node != NULL && *s) {
		node = node->arr[(unsigned char) *s++];
	}
	return node ? node->sym : NULL;
}

Symbol *lookup(const SymTab *t, const char *name) {
	for (int d = t->depth; d >= 0; d--) {
		Symbol *sym = find_in(t->scopes[d], name);
		if (sym != NULL) return sym;
	}
	return NULL;
}

Symbol *lookup_current(const SymTab *t, const char *name) {
	return find_in(t->scopes[t->depth], name);
}
