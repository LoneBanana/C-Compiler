#ifndef TRIE_H
#define TRIE_H
//Note: Above is necessary for the purposes of saving space; prevents redeclaration of file header

#include <stdbool.h>
#include <stddef.h>
#include "parse_utils.h" /* Precedence, NodeKind */

#define MAX_WORD 256

/* ---------- rules ---------- */

/* What a word is for. */
typedef enum {
	RULE_STATEMENT,    /* starts a statement; `parts` describes the rest of it */
	RULE_TYPE,         /* starts a declaration, which C code handles */
	RULE_ELSE,         /* only legal where the rule for `if` looks for it */
	RULE_OPERATOR,
	RULE_PUNCT,        /* ( ) } [ ] , only ever part of something larger */
	RULE_UNSUPPORTED   /* real C that this compiler does not handle yet */
} RuleKind;

/* One step in the shape of a statement. */
typedef enum {
	PART_WORD,         /* this exact word must come next */
	PART_EXPR,         /* an expression */
	PART_STMT,         /* a statement used as a body, so not a bare declaration */
	PART_STMTS,        /* statements and declarations up to the closing } */
	PART_INIT,         /* the first clause of a for loop, with its ; */
	PART_TYPE,         /* a type, which is kept in the node */
	PART_NEWTYPE,      /* '*'s, a name and [size]: a new name for that type */
	PART_OPTIONAL,     /* the parts in `inner`, which may be left out */
	PART_REPEAT        /* the parts in `inner`, any number of times */
} PartKind;

/* Which child of the tree node a part becomes. */
typedef enum { SLOT_NONE, SLOT_LEFT, SLOT_RIGHT, SLOT_EXTRA, SLOT_STEP } Slot;

/* A linked list of these is the shape of a statement. */
typedef struct Part {
	PartKind kind;
	Slot slot;
	char *word;            /* PART_WORD */
	struct Part *inner;    /* PART_OPTIONAL, PART_REPEAT */
	struct Part *next;
} Part;

typedef struct RuleNode {
	RuleKind kind;
	Precedence precedence; /* as a binary operator, else PREC_NONE */
	NodeKind makes;        /* the tree node to build */
	bool prefix;           /* operators: may come before a value */
	bool postfix;          /* operators: may come after a value */
	Part *parts;           /* statements: what follows the word */
} RuleNode;

/* ---------- trie ---------- */

/* A "threaded trie": walking it letter by letter ends at the word's rule. */
typedef struct trie {
	char value;               /* the character that leads to this node */
	struct trie *arr[256];    /* the possible next characters */
	RuleNode *rule;           /* NULL unless a word ends here */
} trie;

int trie_init(trie **root);
/* The trie takes ownership of rule, even when this fails. */
int trie_insert(trie *root, const char *s, RuleNode *rule);
/* The rule for exactly this word, or NULL. */
const RuleNode *trie_find(const trie *root, const char *s);
/* The longest word that s starts with. Returns its length, or 0. */
size_t trie_longest(const trie *root, const char *s, const RuleNode **rule);
void trie_print(const trie *root);
void trie_free(trie **root);
#endif
