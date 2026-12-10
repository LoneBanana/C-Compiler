/* Expression parser using two stacks (shunting-yard).
 *
 * operands:  finished subtrees
 * operators: operators and '(' still waiting for their right-hand side
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "parse_utils.h"

/* Higher number binds tighter. 0 means "not a binary operator we support". */
static int precedence(const Token *t) {
	static const struct {
		const char *text;
		int level;
	} table[] = {
		{"=", 1},
		{"==", 2}, {"!=", 2},
		{"<", 3}, {">", 3}, {"<=", 3}, {">=", 3},
		{"+", 4}, {"-", 4},
		{"*", 5}, {"/", 5}, {"%", 5},
	};

	if (t->kind != TOK_OP) return 0;
	for (size_t i = 0; i < sizeof table / sizeof table[0]; i++) {
		if (strcmp(t->text, table[i].text) == 0) return table[i].level;
	}
	return 0;
}

static bool is_punct(const Token *t, char c) {
	return t->kind == TOK_PUNCT && t->text[0] == c;
}

/* Should the operator on top of the stack be combined before pushing
 * `incoming`? '=' groups right to left (a = b = 1), the rest left to right. */
static bool goes_first(const Token *top, const Token *incoming) {
	if (strcmp(incoming->text, "=") == 0) {
		return precedence(top) > precedence(incoming);
	}
	return precedence(top) >= precedence(incoming);
}

static Node *new_node(const Token *tok, Node *left, Node *right) {
	Node *n = malloc(sizeof *n);
	if (n == NULL) {
		fprintf(stderr, "error: out of memory\n");
		return NULL;
	}
	*n = (Node) { tok, left, right };
	return n;
}

static void free_node(Node *n) {
	if (n == NULL) return;
	free_node(n->left);
	free_node(n->right);
	free(n);
}

typedef struct {
	Node **operands;
	const Token **operators;
	int n_operands;
	int n_operators;
} Stacks;

/* Pops one operator and its two operands, and pushes the combined node. */
static int combine(Stacks *s) {
	const Token *op = s->operators[s->n_operators - 1];
	Node *right = s->operands[s->n_operands - 1];
	Node *left = s->operands[s->n_operands - 2];

	if (strcmp(op->text, "=") == 0 && left->tok->kind != TOK_IDENT) {
		fprintf(stderr, "line %d: error: left side of '=' must be a variable\n", op->line);
		return -1;
	}

	Node *n = new_node(op, left, right);
	if (n == NULL) return -1;

	s->n_operators--;
	s->n_operands--;
	s->operands[s->n_operands - 1] = n;
	return 0;
}

static int syntax_error(const Token *t, const char *expected) {
	const char *found = t->kind == TOK_EOF ? "end of input" : t->text;
	fprintf(stderr, "line %d: error: expected %s, found '%s'\n", t->line, expected, found);
	return -1;
}

int parse_expression(const Token *toks, int *pos, ExpressionNode *out) {
	out->root = NULL;

	/* Neither stack can hold more entries than the statement has tokens. */
	int len = 1;
	for (int k = *pos; toks[k].kind != TOK_EOF && !is_punct(&toks[k], ';'); k++) {
		len++;
	}

	Stacks s = {
		.operands = malloc(len * sizeof *s.operands),
		.operators = malloc(len * sizeof *s.operators),
	};
	int result = -1;
	int depth = 0;              /* number of unclosed '(' */
	bool want_operand = true;   /* which kind of token is legal next */
	int i = *pos;

	if (s.operands == NULL || s.operators == NULL) {
		fprintf(stderr, "error: out of memory\n");
		goto done;
	}

	for (;; i++) {
		const Token *t = &toks[i];

		if (want_operand) {
			if (t->kind == TOK_IDENT || t->kind == TOK_NUM || t->kind == TOK_STR) {
				Node *leaf = new_node(t, NULL, NULL);
				if (leaf == NULL) goto done;
				s.operands[s.n_operands++] = leaf;
				want_operand = false;
			} else if (is_punct(t, '(')) {
				s.operators[s.n_operators++] = t;
				depth++;
			} else {
				syntax_error(t, "a value or '('");
				goto done;
			}
		} else if (precedence(t) > 0) {
			while (s.n_operators > 0
			       && !is_punct(s.operators[s.n_operators - 1], '(')
			       && goes_first(s.operators[s.n_operators - 1], t)) {
				if (combine(&s)) goto done;
			}
			s.operators[s.n_operators++] = t;
			want_operand = true;
		} else if (is_punct(t, ')') && depth > 0) {
			while (!is_punct(s.operators[s.n_operators - 1], '(')) {
				if (combine(&s)) goto done;
			}
			s.n_operators--; /* discard the '(' */
			depth--;
		} else {
			break; /* this token is not part of the expression */
		}
	}

	/* What may legally follow an expression. */
	const Token *end = &toks[i];
	if (depth > 0) {
		syntax_error(end, "')'");
		goto done;
	}
	if (end->kind != TOK_EOF && !is_punct(end, ';') && !is_punct(end, ')')
	    && !is_punct(end, ',') && !is_punct(end, '}')) {
		syntax_error(end, "an operator or end of expression");
		goto done;
	}

	while (s.n_operators > 0) {
		if (combine(&s)) goto done;
	}

	out->root = s.operands[0];
	s.n_operands = 0;
	result = 0;

done:
	for (int k = 0; k < s.n_operands; k++) {
		free_node(s.operands[k]);
	}
	free(s.operands);
	free(s.operators);
	*pos = i;
	return result;
}

static void print_node(const Node *n) {
	if (n->left == NULL) {
		if (n->tok->kind == TOK_STR) {
			printf("\"%s\"", n->tok->text);
		} else {
			fputs(n->tok->text, stdout);
		}
		return;
	}
	printf("(%s ", n->tok->text);
	print_node(n->left);
	putchar(' ');
	print_node(n->right);
	putchar(')');
}

void print_expression(const ExpressionNode *expr) {
	if (expr->root != NULL) print_node(expr->root);
}

void free_expression(ExpressionNode *expr) {
	free_node(expr->root);
	expr->root = NULL;
}
