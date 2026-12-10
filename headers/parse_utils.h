#ifndef PARSE_UTILS_H
#define PARSE_UTILS_H

typedef enum {
	TOK_IDENT,
	TOK_NUM,
	TOK_STR,
	TOK_OP,
	TOK_PUNCT,
	TOK_EOF
} TokenKind;

typedef struct {
	TokenKind kind;
	char *text;
	int line;
} Token;

/* One node of the tree. Leaves (identifier, number, string) have no children.
 * Operator nodes have both. The node borrows its token, so the token array
 * must outlive the tree. */
typedef struct Node {
	const Token *tok;
	struct Node *left;
	struct Node *right;
} Node;

typedef struct {
	Node *root; /* the shape of the tree encodes the order of evaluation */
} ExpressionNode;

/* Parses one expression starting at toks[*pos]. The token array must end in
 * TOK_EOF. On success returns 0 and leaves *pos on the first token after the
 * expression (such as ';'). On a syntax error prints a message, returns -1 and
 * leaves *pos on the offending token. */
int parse_expression(const Token *toks, int *pos, ExpressionNode *out);

/* Prints the tree in prefix form, e.g. (+ 1 (* 2 3)) */
void print_expression(const ExpressionNode *expr);

void free_expression(ExpressionNode *expr);

#endif
