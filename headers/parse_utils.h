#ifndef PARSE_UTILS_H
#define PARSE_UTILS_H

#include <stdbool.h>

/* ---------- precedence ---------- */

/* How tightly an operator binds, loosest first. Everything that is not part of
 * this list (values, keywords, brackets) is PREC_NONE, one below the loosest. */
typedef enum {
	PREC_NONE,
	PREC_ASSIGN,      /* = += -= ... */
	PREC_CONDITION,   /* ?: */
	PREC_OR,          /* || */
	PREC_AND,         /* && */
	PREC_BIT_OR,      /* | */
	PREC_BIT_XOR,     /* ^ */
	PREC_BIT_AND,     /* & */
	PREC_EQUALITY,    /* == != */
	PREC_COMPARE,     /* < > <= >= */
	PREC_SHIFT,       /* << >> */
	PREC_SUM,         /* + - */
	PREC_PRODUCT,     /* * / % */
	PREC_UNARY        /* -x !x *p &x ++x (int)x */
} Precedence;

/* ---------- tokens ---------- */

typedef enum {
	TOK_IDENT,
	TOK_NUM,
	TOK_STR,
	TOK_OP,
	TOK_PUNCT,
	TOK_EOF,
	TOK_CHAR,
	TOK_FNUM          /* a floating-point number */
} TokenKind;

typedef struct {
	TokenKind kind;
	char *text;
	int line;
	long value;   /* TOK_NUM, TOK_CHAR: the value. TOK_STR: the length */
	double real;  /* TOK_FNUM */
} Token;

/* ---------- types ---------- */

/* Each unsigned type follows its signed twin, and the integers are together. */
typedef enum {
	TY_VOID,
	TY_CHAR, TY_UCHAR, TY_SHORT, TY_USHORT, TY_INT, TY_UINT,
	TY_LONG, TY_ULONG, TY_LLONG, TY_ULLONG,
	TY_FLOAT, TY_DOUBLE
} BaseType;

/* An array has up to three sizes, outermost first: `double a[4][5][6]` has
 * len 4 and inner {5, 6}. Its elements are base with ptr '*'s.
 *
 * A 2D or 3D array used as a value becomes a pointer to its first row, the
 * "row pointer" `double (*)[5][6]`. That is the array with its first size
 * forgotten: len -1, inner still {5, 6}. Since only arrays and row pointers
 * have inner sizes, a pointer to a pointer to an array cannot be described,
 * and is not supported. */
typedef struct {
	BaseType base;
	int ptr;      /* number of '*' on the element */
	int len;      /* -1: not an array. 0: size comes from the initializer */
	int inner[2]; /* sizes of the dimensions after the first; 0 if there are none */
} Type;

/* ---------- tree ---------- */

typedef enum {
	/* expressions */
	NODE_NUM,        /* tok: number (whole or floating) or character */
	NODE_STR,        /* tok: string */
	NODE_NAME,       /* tok: identifier */
	NODE_BINARY,     /* tok: operator; left, right */
	NODE_ASSIGN,     /* tok: = += ...; left, right */
	NODE_UNARY,      /* tok: ! - ~ + * & ++ --; left */
	NODE_POSTFIX,    /* tok: ++ --; left */
	NODE_COND,       /* left ? right : extra */
	NODE_CAST,       /* type: target; left. sema adds one wherever a value converts */
	NODE_INDEX,      /* left[right] */
	NODE_CALL,       /* tok: function name; left: first argument */
	/* statements */
	NODE_EXPR,       /* left: expression */
	NODE_IF,         /* left: condition; right: then; extra: else or NULL */
	NODE_WHILE,      /* left: condition; right: body */
	NODE_DO,         /* left: condition; right: body */
	NODE_FOR,        /* extra: init; left: condition; step; right: body */
	NODE_BREAK,
	NODE_CONTINUE,
	NODE_RETURN,     /* left: value or NULL */
	NODE_BLOCK,      /* left: first statement */
	/* declarations */
	NODE_DECLS,      /* left: first NODE_VAR of one declaration */
	NODE_VAR,        /* tok: name; type; left: initial value or NULL */
	NODE_INIT_LIST,  /* left: first value inside { } */
	NODE_PARAM,      /* tok: name; type */
	NODE_FUNC,       /* tok: name; type: returned; left: params; right: body or NULL */
	NODE_PROGRAM     /* left: first declaration */
} NodeKind;

struct Symbol;

/* Nodes borrow their tokens, so the token array must outlive the tree.
 * Lists (statements, arguments, parameters) are chained through `next`. */
typedef struct Node {
	NodeKind kind;
	const Token *tok;
	Type type;            /* declarations: declared. expressions: set by sema */
	Type operand;         /* operators: the type the work is done in */
	struct Node *left;
	struct Node *right;
	struct Node *extra;
	struct Node *step;
	struct Node *next;
	struct Symbol *sym;   /* set by sema on names, calls and declarations */
} Node;

/* One item on the expression parser's stacks. */
typedef struct {
	Node *node;             /* a value, or an operator with no operands yet */
	Precedence precedence;  /* PREC_NONE: a value, or a '(' or '?' that
	                           nothing may combine past */
} ExpressionNode;

struct trie; /* every fixed word of the language and its rule, see trie.h */

/* Fills *words with all keywords, operators and punctuation. Free it with
 * trie_free. Returns -1 if out of memory. */
int load_language(struct trie **words);

/* Parses one expression starting at toks[*pos]. The token array must end in
 * TOK_EOF. On success returns 0 and leaves *pos on the first token after the
 * expression (such as ';'). */
int parse_expression(const struct trie *words, const Token *toks, int *pos, ExpressionNode *out);

/* Parses a whole file. Returns NULL after printing a syntax error. */
Node *parse_program(const struct trie *words, const Token *toks);

void print_tree(const Node *n);
void free_tree(Node *n);

void print_expression(const ExpressionNode *expr);
void free_expression(ExpressionNode *expr);

#endif
