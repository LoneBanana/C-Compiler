/* The parser.
 *
 * Every fixed word of the language is in a trie, and the end of each word
 * points to a RuleNode saying how to use it.
 *
 * Statements: a rule holds the shape of its statement as a linked list of
 * Parts. match() walks that list, recursing wherever the shape contains an
 * expression or another statement. This is recursive descent driven by data.
 *
 * Expressions: two stacks (shunting-yard) of ExpressionNode.
 *   numbers:   values, including finished subtrees
 *   operators: operators, '(' and '?' still waiting for their right-hand side
 *
 * typedef has a fixed shape too, so it is a rule like the statements. Variable
 * and function declarations do not: they are ordinary C functions.
 *
 * typedef means the parser must remember names: "T * x;" declares x if T is a
 * type and multiplies if T is a variable. So it keeps a scoped symbol table of
 * its own, the same threaded tries that semantic analysis uses.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "parse_utils.h"
#include "symtab.h"
#include "trie.h"
#include "types.h"

/* ====================================================================== */
/* The language                                                           */
/* ====================================================================== */

/* Statements and typedef. The shape is what follows the first word:
 *     word          exactly that word
 *     EXPR:slot     an expression, which becomes that child of the node
 *     STMT:slot     a statement
 *     STMTS:slot    any number of statements and declarations, up to '}'
 *     INIT:slot     the first clause of a for loop, with its ';'
 *     TYPE          a type, such as `unsigned long` or an earlier typedef name
 *     NEWTYPE       '*'s, a name and [size], which becomes a name for TYPE
 *     [ ... ]       may be left out. If it does not start with a word, the
 *                   shape must have a word right after the ']'
 *     *[ ... ]      any number of times. It must start with a word
 */
static const struct {
	const char *word;
	NodeKind makes;
	const char *shape;
} statement_rules[] = {
	{"if",       NODE_IF,       "( EXPR:left ) STMT:right [ else STMT:extra ]"},
	{"while",    NODE_WHILE,    "( EXPR:left ) STMT:right"},
	{"do",       NODE_DO,       "STMT:right while ( EXPR:left ) ;"},
	{"for",      NODE_FOR,      "( INIT:extra [ EXPR:left ] ; [ EXPR:step ] ) STMT:right"},
	{"return",   NODE_RETURN,   "[ EXPR:left ] ;"},
	{"break",    NODE_BREAK,    ";"},
	{"continue", NODE_CONTINUE, ";"},
	{"{",        NODE_BLOCK,    "STMTS:left }"},
	{";",        NODE_BLOCK,    ""},
	/* makes no code, so the node is an empty list of declarations */
	{"typedef",  NODE_DECLS,    "TYPE NEWTYPE *[ , NEWTYPE ] ;"},
};

/* Operators: how tightly each binds between two values, and whether it may
 * also come before or after a single value. */
enum { PREFIX = 1, POSTFIX = 2 };

static const struct {
	const char *word;
	Precedence precedence;
	int also;
} operator_rules[] = {
	{"=",  PREC_ASSIGN, 0},    {"+=", PREC_ASSIGN, 0},    {"-=",  PREC_ASSIGN, 0},
	{"*=", PREC_ASSIGN, 0},    {"/=", PREC_ASSIGN, 0},    {"%=",  PREC_ASSIGN, 0},
	{"&=", PREC_ASSIGN, 0},    {"|=", PREC_ASSIGN, 0},    {"^=",  PREC_ASSIGN, 0},
	{"<<=", PREC_ASSIGN, 0},   {">>=", PREC_ASSIGN, 0},
	{"?",  PREC_CONDITION, 0}, {":",  PREC_NONE, 0},
	{"||", PREC_OR, 0},        {"&&", PREC_AND, 0},
	{"|",  PREC_BIT_OR, 0},    {"^",  PREC_BIT_XOR, 0},   {"&",  PREC_BIT_AND, PREFIX},
	{"==", PREC_EQUALITY, 0},  {"!=", PREC_EQUALITY, 0},
	{"<",  PREC_COMPARE, 0},   {">",  PREC_COMPARE, 0},
	{"<=", PREC_COMPARE, 0},   {">=", PREC_COMPARE, 0},
	{"<<", PREC_SHIFT, 0},     {">>", PREC_SHIFT, 0},
	{"+",  PREC_SUM, PREFIX},  {"-",  PREC_SUM, PREFIX},
	{"*",  PREC_PRODUCT, PREFIX}, {"/", PREC_PRODUCT, 0}, {"%",  PREC_PRODUCT, 0},
	{"!",  PREC_NONE, PREFIX}, {"~",  PREC_NONE, PREFIX},
	{"++", PREC_NONE, PREFIX | POSTFIX}, {"--", PREC_NONE, PREFIX | POSTFIX},
	{".",  PREC_NONE, 0},      {"->", PREC_NONE, 0},      /* read, not supported */
};

/* Words that need no more than a kind. */
static const struct {
	RuleKind kind;
	const char *words;
} other_rules[] = {
	{RULE_TYPE,  "int char void signed unsigned short long float double"},
	{RULE_ELSE,  "else"},
	{RULE_PUNCT, "( ) } [ ] ,"},
	{RULE_UNSUPPORTED, "struct union enum switch case default goto sizeof "
	                   "static const extern volatile register"},
};

/* ---------- building the trie ---------- */

/* Copies the next space-separated word of *text. False at the end. */
static bool next_word(const char **text, char *word, size_t size) {
	*text += strspn(*text, " ");
	size_t n = strcspn(*text, " ");
	if (n == 0 || n >= size) return false;
	memcpy(word, *text, n);
	word[n] = '\0';
	*text += n;
	return true;
}

static PartKind blank_kind(const char *name) {
	if (strcmp(name, "EXPR") == 0) return PART_EXPR;
	if (strcmp(name, "STMT") == 0) return PART_STMT;
	if (strcmp(name, "STMTS") == 0) return PART_STMTS;
	return PART_INIT;
}

static Slot slot_named(const char *name) {
	if (strcmp(name, "left") == 0) return SLOT_LEFT;
	if (strcmp(name, "right") == 0) return SLOT_RIGHT;
	if (strcmp(name, "extra") == 0) return SLOT_EXTRA;
	return SLOT_STEP;
}

/* Turns a shape into a linked list, stopping at ']' or the end. Returns -1 if
 * out of memory; whatever was built is already on the list, so it gets freed
 * with the rule. */
static int make_parts(const char **shape, Part **tail) {
	char word[32];
	while (next_word(shape, word, sizeof word) && strcmp(word, "]") != 0) {
		Part *part = calloc(1, sizeof *part);
		if (part == NULL) return -1;
		*tail = part;
		tail = &part->next;

		char *colon = strchr(word, ':');
		if (strcmp(word, "[") == 0) {
			part->kind = PART_OPTIONAL;
			if (make_parts(shape, &part->inner)) return -1;
		} else if (strcmp(word, "*[") == 0) {
			part->kind = PART_REPEAT;
			if (make_parts(shape, &part->inner)) return -1;
		} else if (strcmp(word, "TYPE") == 0) {
			part->kind = PART_TYPE;
		} else if (strcmp(word, "NEWTYPE") == 0) {
			part->kind = PART_NEWTYPE;
		} else if (colon != NULL) { /* a blank such as EXPR:left */
			*colon = '\0';
			part->kind = blank_kind(word);
			part->slot = slot_named(colon + 1);
		} else {
			part->kind = PART_WORD;
			part->word = strdup(word);
			if (part->word == NULL) return -1;
		}
	}
	return 0;
}

/* Files a new RuleNode in the trie under word. The trie owns it. */
static RuleNode *add_word(trie *words, const char *word, RuleKind kind) {
	RuleNode *rule = calloc(1, sizeof *rule);
	if (rule == NULL) return NULL;
	rule->kind = kind;
	return trie_insert(words, word, rule) ? NULL : rule;
}

#define COUNT(table) (sizeof table / sizeof *table)

int load_language(trie **words) {
	if (trie_init(words)) return -1;

	for (size_t i = 0; i < COUNT(statement_rules); i++) {
		RuleNode *rule = add_word(*words, statement_rules[i].word, RULE_STATEMENT);
		if (rule == NULL) return -1;
		rule->makes = statement_rules[i].makes;
		const char *shape = statement_rules[i].shape;
		if (make_parts(&shape, &rule->parts)) return -1;
	}

	for (size_t i = 0; i < COUNT(operator_rules); i++) {
		RuleNode *rule = add_word(*words, operator_rules[i].word, RULE_OPERATOR);
		if (rule == NULL) return -1;
		rule->precedence = operator_rules[i].precedence;
		rule->prefix = operator_rules[i].also & PREFIX;
		rule->postfix = operator_rules[i].also & POSTFIX;
		rule->makes = rule->precedence == PREC_ASSIGN ? NODE_ASSIGN
		            : rule->precedence == PREC_CONDITION ? NODE_COND : NODE_BINARY;
	}

	for (size_t i = 0; i < COUNT(other_rules); i++) {
		const char *list = other_rules[i].words;
		char word[16];
		while (next_word(&list, word, sizeof word)) {
			if (add_word(*words, word, other_rules[i].kind) == NULL) return -1;
		}
	}
	return 0;
}

/* ====================================================================== */
/* Parsing                                                                */
/* ====================================================================== */

typedef struct {
	const trie *words;
	const Token *toks;
	int pos;           /* the next token to look at */
	SymTab names;      /* typedef names, and variables that hide them */
	Symbol *symbols;   /* everything in `names`, to be freed */
} Parser;

/* ---------- shared helpers ---------- */

static Node *new_node(NodeKind kind, const Token *tok) {
	Node *n = calloc(1, sizeof *n);
	if (n == NULL) {
		fprintf(stderr, "error: out of memory\n");
		return NULL;
	}
	n->kind = kind;
	n->tok = tok;
	n->type = basic(TY_INT);
	return n;
}

void free_tree(Node *n) {
	while (n != NULL) {
		Node *next = n->next;
		free_tree(n->left);
		free_tree(n->right);
		free_tree(n->extra);
		free_tree(n->step);
		free(n);
		n = next;
	}
}

/* Keywords, operators and punctuation can have rules. Literals cannot, even a
 * string that happens to spell one, such as ";". */
static bool is_fixed(const Token *t) {
	return t->kind == TOK_IDENT || t->kind == TOK_OP || t->kind == TOK_PUNCT;
}

static bool is_word(const Token *t, const char *word) {
	return is_fixed(t) && strcmp(t->text, word) == 0;
}

/* The rule for a token, or NULL for names, literals and the end of input. */
static const RuleNode *rule_for(const Parser *p, const Token *t) {
	return is_fixed(t) ? trie_find(p->words, t->text) : NULL;
}

/* A name the programmer chose: an identifier that is not a keyword. */
static bool is_name(const Parser *p, const Token *t) {
	return t->kind == TOK_IDENT && rule_for(p, t) == NULL;
}

/* The typedef this token names where we are now, or NULL. */
static const Symbol *type_name(const Parser *p, const Token *t) {
	if (!is_name(p, t)) return NULL;
	const Symbol *sym = lookup(&p->names, t->text);
	return sym != NULL && sym->kind == SYM_TYPE ? sym : NULL;
}

static bool is_type(const Parser *p, const Token *t) {
	const RuleNode *rule = rule_for(p, t);
	return (rule != NULL && rule->kind == RULE_TYPE) || type_name(p, t) != NULL;
}

static const Token *peek(const Parser *p) {
	return &p->toks[p->pos];
}

static void syntax_error(const Token *t, const char *expected) {
	const char *found = t->kind == TOK_EOF ? "end of input" : t->text;
	fprintf(stderr, "line %d: error: expected %s, found '%s'\n", t->line, expected, found);
}

/* Moves past `word`, or reports that it is missing. */
static int expect(Parser *p, const char *word) {
	if (!is_word(peek(p), word)) {
		char quoted[16];
		snprintf(quoted, sizeof quoted, "'%s'", word);
		syntax_error(peek(p), quoted);
		return -1;
	}
	p->pos++;
	return 0;
}

static Node *unsupported(const Token *t) {
	fprintf(stderr, "line %d: error: '%s' is not supported yet\n", t->line, t->text);
	return NULL;
}

/* ---------- names ---------- */

/* Records a name in the current scope: a typedef, or a variable hiding one. */
static int remember(Parser *p, SymbolKind kind, const char *name, Type type, int line) {
	Symbol *old = lookup_current(&p->names, name);
	if (old != NULL) {
		/* C11: a typedef may be repeated if it names the very same type */
		if (kind == SYM_TYPE && old->kind == SYM_TYPE && same_type(type, old->type)) return 0;
		if (kind == SYM_TYPE || old->kind == SYM_TYPE) {
			fprintf(stderr, "line %d: error: '%s' is already declared on line %d\n", line, name, old->line);
			return -1;
		}
		return 0; /* two variables of one name: semantic analysis reports it */
	}
	Symbol *sym = calloc(1, sizeof *sym);
	if (sym == NULL) return -1;
	sym->kind = kind;
	sym->name = name;
	sym->type = type;
	sym->line = line;
	sym->all = p->symbols;
	p->symbols = sym;
	return declare(&p->names, sym);
}

/* ---------- types ---------- */

/* The type words of a declaration, in any order, as in "unsigned long int";
 * or one typedef name. */
static int base_type(Parser *p, Type *out) {
	static const char *const words[] = { "void", "char", "short", "int", "long", "float", "double",
	                                     "signed", "unsigned" };
	enum { VOID, CHAR, SHORT, INT, LONG, FLOAT, DOUBLE, SIGNED, UNSIGNED, WORDS };
	int seen[WORDS] = {0};
	int total = 0;
	const Token *start = peek(p);

	const Symbol *named_type = type_name(p, start);
	if (named_type != NULL) {
		*out = named_type->type;
		p->pos++;
		return 0;
	}
	for (;;) {
		int w = 0;
		while (w < WORDS && !is_word(peek(p), words[w])) w++;
		if (w == WORDS) break;
		seen[w]++;
		total++;
		p->pos++;
	}
	if (total == 0) {
		syntax_error(start, "a type");
		return -1;
	}

	bool is_unsigned = seen[UNSIGNED] > 0;
	int sign = seen[SIGNED] + seen[UNSIGNED];
	BaseType base = TY_INT;
	bool ok = sign <= 1 && seen[LONG] <= 2;
	for (int w = 0; w < WORDS; w++) ok = ok && (w == LONG || seen[w] <= 1);

	if (seen[VOID] || seen[FLOAT] || seen[DOUBLE]) {
		ok = ok && total == 1;
		base = seen[VOID] ? TY_VOID : seen[FLOAT] ? TY_FLOAT : TY_DOUBLE;
	} else if (seen[CHAR]) {
		ok = ok && total == 1 + sign;
		base = is_unsigned ? TY_UCHAR : TY_CHAR;
	} else if (seen[SHORT]) {
		ok = ok && total == 1 + sign + seen[INT];
		base = is_unsigned ? TY_USHORT : TY_SHORT;
	} else if (seen[LONG] == 2) {
		base = is_unsigned ? TY_ULLONG : TY_LLONG;
	} else if (seen[LONG] == 1) {
		base = is_unsigned ? TY_ULONG : TY_LONG;
	} else {
		base = is_unsigned ? TY_UINT : TY_INT;
	}
	if (!ok) {
		fprintf(stderr, "line %d: error: these type words do not go together\n", start->line);
		return -1;
	}
	*out = basic(base);
	return 0;
}

/* Reads any '*'s and adds them to the type. A '*' after an array type, which
 * can only be a typedef, makes a pointer to that array: with
 * `typedef double row[20];`, `row *p` is the row pointer `double (*p)[20]`. */
static int stars(Parser *p, Type *type) {
	while (is_word(peek(p), "*")) {
		if (!pointer_to(*type, type)) {
			fprintf(stderr, "line %d: error: pointers to pointers to arrays, and to 3D arrays, "
			                "are not supported\n", peek(p)->line);
			return -1;
		}
		p->pos++;
	}
	return 0;
}

/* ---------- expressions ---------- */

typedef struct {
	ExpressionNode *items;
	int count, cap;
} Stack;

typedef struct {
	Stack numbers;
	Stack operators;
} Stacks;

/* Takes ownership of node: it is freed if it cannot be pushed. */
static int push(Stack *s, Node *node, Precedence precedence) {
	if (node == NULL) return -1;
	if (s->count == s->cap) {
		int cap = s->cap ? s->cap * 2 : 16;
		ExpressionNode *tmp = realloc(s->items, cap * sizeof *tmp);
		if (tmp == NULL) {
			free_tree(node);
			return -1;
		}
		s->items = tmp;
		s->cap = cap;
	}
	s->items[s->count++] = (ExpressionNode) { node, precedence };
	return 0;
}

static ExpressionNode *top(Stack *s) {
	return s->count > 0 ? &s->items[s->count - 1] : NULL;
}

/* Pops one operator and its values, and pushes the result as a value. */
static void combine(Stacks *s) {
	Node *n = s->operators.items[--s->operators.count].node;
	int arity = n->kind == NODE_UNARY || n->kind == NODE_CAST ? 1
	          : n->kind == NODE_COND ? 3 : 2;

	ExpressionNode *args = &s->numbers.items[s->numbers.count - arity];
	n->left = args[0].node;
	if (arity > 1) n->right = args[1].node;
	if (arity > 2) n->extra = args[2].node;
	args[0] = (ExpressionNode) { n, PREC_NONE };
	s->numbers.count -= arity - 1;
}

/* The nearest '(' or '?' still open, or NULL if there is none. */
static const Node *open_barrier(const Stacks *s) {
	for (int k = s->operators.count - 1; k >= 0; k--) {
		if (s->operators.items[k].precedence == PREC_NONE) return s->operators.items[k].node;
	}
	return NULL;
}

/* Combines until that '(' or '?' is on top. */
static void combine_to_barrier(Stacks *s) {
	while (top(&s->operators)->precedence > PREC_NONE) combine(s);
}

static Node *expression(Parser *p);

/* name '(' [expression {',' expression}] ')' */
static Node *call(Parser *p) {
	Node *n = new_node(NODE_CALL, peek(p));
	if (n == NULL) return NULL;
	p->pos += 2; /* name and '(' */

	Node **tail = &n->left;
	if (is_word(peek(p), ")")) {
		p->pos++;
		return n;
	}
	for (;;) {
		*tail = expression(p);
		if (*tail == NULL) goto fail;
		tail = &(*tail)->next;
		if (!is_word(peek(p), ",")) break;
		p->pos++;
	}
	if (expect(p, ")")) goto fail;
	return n;

fail:
	free_tree(n);
	return NULL;
}

/* Handles a token where a value is expected. Sets *got_value if one was read. */
static int read_operand(Parser *p, Stacks *s, bool *got_value) {
	const Token *t = peek(p);
	const RuleNode *rule = rule_for(p, t);
	*got_value = false;

	if (is_name(p, t) && is_word(t + 1, "(")) {
		*got_value = true;
		return push(&s->numbers, call(p), PREC_NONE);
	}
	if (is_name(p, t) || t->kind == TOK_NUM || t->kind == TOK_FNUM || t->kind == TOK_CHAR || t->kind == TOK_STR) {
		NodeKind kind = t->kind == TOK_IDENT ? NODE_NAME : t->kind == TOK_STR ? NODE_STR : NODE_NUM;
		*got_value = true;
		p->pos++;
		return push(&s->numbers, new_node(kind, t), PREC_NONE);
	}
	if (is_word(t, "(") && is_type(p, t + 1)) { /* cast */
		Type type = basic(TY_INT);
		p->pos++;
		if (base_type(p, &type) || stars(p, &type)) return -1;
		if (is_array(type)) {
			fprintf(stderr, "line %d: error: cannot cast to an array\n", t->line);
			return -1;
		}
		if (expect(p, ")")) return -1;
		Node *n = new_node(NODE_CAST, t);
		if (n != NULL) n->type = type;
		return push(&s->operators, n, PREC_UNARY);
	}
	if (rule != NULL && rule->prefix) {
		p->pos++;
		return push(&s->operators, new_node(NODE_UNARY, t), PREC_UNARY);
	}
	if (is_word(t, "(")) {
		p->pos++;
		return push(&s->operators, new_node(NODE_BINARY, t), PREC_NONE); /* barrier */
	}
	syntax_error(t, "a value or '('");
	return -1;
}

static Node *expression(Parser *p) {
	Stacks s = {0};
	Node *root = NULL;
	bool want_operand = true;   /* which kind of token is legal next */

	for (;;) {
		const Token *t = peek(p);
		const RuleNode *rule = rule_for(p, t);
		const Node *barrier = open_barrier(&s);

		if (want_operand) {
			bool got_value;
			if (read_operand(p, &s, &got_value)) goto done;
			want_operand = !got_value;
		} else if (is_word(t, "[")) {
			/* Indexing binds tighter than any waiting operator, so it
			 * applies straight to the value on top. */
			Node *n = new_node(NODE_INDEX, t);
			if (n == NULL) goto done;
			p->pos++;
			n->left = top(&s.numbers)->node;
			top(&s.numbers)->node = n;
			if (!(n->right = expression(p)) || expect(p, "]")) goto done;
		} else if (rule != NULL && rule->postfix) {
			Node *n = new_node(NODE_POSTFIX, t);
			if (n == NULL) goto done;
			p->pos++;
			n->left = top(&s.numbers)->node;
			top(&s.numbers)->node = n;
		} else if (is_word(t, "?")) {
			while (s.operators.count > 0 && top(&s.operators)->precedence > PREC_CONDITION) {
				combine(&s);
			}
			if (push(&s.operators, new_node(rule->makes, t), PREC_NONE)) goto done; /* barrier */
			p->pos++;
			want_operand = true;
		} else if (is_word(t, ":") && barrier != NULL && is_word(barrier->tok, "?")) {
			combine_to_barrier(&s);
			top(&s.operators)->precedence = PREC_CONDITION; /* now an operator */
			p->pos++;
			want_operand = true;
		} else if (rule != NULL && rule->precedence > PREC_NONE) {
			Precedence level = rule->precedence;
			/* Combine what binds at least as tightly, and stop at anything
			 * looser. Assignment groups right to left (a = b = 1), so for
			 * it only what binds strictly tighter is combined. */
			Precedence min = level == PREC_ASSIGN ? level + 1 : level;
			while (s.operators.count > 0 && top(&s.operators)->precedence >= min) {
				combine(&s);
			}
			if (push(&s.operators, new_node(rule->makes, t), level)) goto done;
			p->pos++;
			want_operand = true;
		} else if (is_word(t, ")") && barrier != NULL && is_word(barrier->tok, "(")) {
			combine_to_barrier(&s);
			free_tree(s.operators.items[--s.operators.count].node); /* discard the '(' */
			p->pos++;
		} else {
			break; /* this token is not part of the expression */
		}
	}

	/* What may legally follow an expression. */
	const Token *end = peek(p);
	const Node *barrier = open_barrier(&s);
	if (barrier != NULL) {
		syntax_error(end, is_word(barrier->tok, "(") ? "')'" : "':'");
		goto done;
	}
	if (end->kind != TOK_EOF && !is_word(end, ";") && !is_word(end, ")")
	    && !is_word(end, ",") && !is_word(end, "}") && !is_word(end, "]")
	    && !is_word(end, ":")) {
		syntax_error(end, "an operator or end of expression");
		goto done;
	}

	while (s.operators.count > 0) combine(&s);

	root = s.numbers.items[0].node;
	s.numbers.count = 0;

done:
	for (int k = 0; k < s.numbers.count; k++) free_tree(s.numbers.items[k].node);
	for (int k = 0; k < s.operators.count; k++) free_tree(s.operators.items[k].node);
	free(s.numbers.items);
	free(s.operators.items);
	return root;
}

/* ---------- declarations ---------- */

/* '{' item {',' item} [','] '}'. An item is a value or, for a row of a 2D
 * array, a list of its own: {{1, 2}, {3, 4}}. */
static Node *init_list(Parser *p) {
	Node *n = new_node(NODE_INIT_LIST, peek(p));
	if (n == NULL) return NULL;
	p->pos++;

	Node **tail = &n->left;
	while (!is_word(peek(p), "}")) {
		*tail = is_word(peek(p), "{") ? init_list(p) : expression(p);
		if (*tail == NULL) goto fail;
		tail = &(*tail)->next;
		if (!is_word(peek(p), ",")) break;
		p->pos++;
	}
	if (expect(p, "}")) goto fail;
	return n;
fail:
	free_tree(n);
	return NULL;
}

/* Works out a constant whole-number expression, such as the `40 + 0` that
 * PolyBench writes as an array size. Only numbers and operators: the language
 * has no named constants. Everything stays within 32 bits, so nothing here can
 * overflow; anything bigger is not a sensible size anyway. False if n is not
 * such a constant. */
static bool fold(const Node *n, long long *out) {
	const long long limit = 1LL << 31;
	long long a, b;
	switch (n->kind) {
	case NODE_NUM:
		if (n->tok->kind == TOK_FNUM || n->tok->value < 0 || n->tok->value >= limit) return false;
		*out = n->tok->value;
		return true;
	case NODE_UNARY:
		if (!fold(n->left, &a)) return false;
		if (is_word(n->tok, "-")) *out = -a;
		else if (is_word(n->tok, "+")) *out = a;
		else if (is_word(n->tok, "~")) *out = ~a;
		else return false;
		return *out >= -limit && *out < limit;
	case NODE_BINARY:
		if (!fold(n->left, &a) || !fold(n->right, &b)) return false;
		if (is_word(n->tok, "+")) *out = a + b;
		else if (is_word(n->tok, "-")) *out = a - b;
		else if (is_word(n->tok, "*")) *out = a * b;
		else if (is_word(n->tok, "/") && b != 0) *out = a / b;
		else if (is_word(n->tok, "%") && b != 0) *out = a % b;
		else if (is_word(n->tok, "<<") && b >= 0 && b < 32) *out = a * (1LL << b);
		else if (is_word(n->tok, ">>") && b >= 0 && b < 32) *out = a >> b;
		else return false;
		return *out >= -limit && *out < limit;
	default:
		return false;
	}
}

/* '[' [size] ']'. *len becomes the size, or 0 if there is none. */
static int bracketed_size(Parser *p, int *len) {
	if (expect(p, "[")) return -1;
	*len = 0;
	if (is_word(peek(p), "]")) {
		p->pos++;
		return 0;
	}
	const Token *start = peek(p);
	Node *size = expression(p);
	if (size == NULL) return -1;
	long long value;
	bool constant = fold(size, &value);
	free_tree(size);
	if (!constant) {
		fprintf(stderr, "line %d: error: an array size must be a constant whole number\n", start->line);
		return -1;
	}
	if (value < 1 || value > 65536) {
		fprintf(stderr, "line %d: error: array size must be between 1 and 65536\n", start->line);
		return -1;
	}
	*len = (int) value;
	return expect(p, "]");
}

/* Any '[' size ']' after a name. Only the first size may be left out.
 *
 * If the type already is an array, from a typedef, the sizes written here go
 * in front of its own: with `typedef int row[5];`, `row a[4]` is `int a[4][5]`.
 * Either way there may be at most three sizes in all. */
static int array_suffix(Parser *p, Type *type) {
	enum { MOST = 3 };
	/* Up to MOST sizes are written here, and a typedef'd array adds up to MOST
	 * of its own, so the list can briefly hold 2 * MOST before the check below
	 * refuses it. (MOST + 2 was one too few: `cube x[1][2][3]` with a 3D cube.) */
	int sizes[2 * MOST];
	int count = 0;
	const Token *start = peek(p);
	while (is_word(peek(p), "[")) {
		if (count == MOST) {
			fprintf(stderr, "line %d: error: arrays may have at most %d dimensions\n", peek(p)->line, MOST);
			return -1;
		}
		if (bracketed_size(p, &sizes[count])) return -1;
		if (count > 0 && sizes[count] == 0) {
			fprintf(stderr, "line %d: error: only the first size of an array may be left out\n", start->line);
			return -1;
		}
		count++;
	}
	if (count == 0) return 0;
	if (is_row_pointer(*type)) {
		fprintf(stderr, "line %d: error: arrays of pointers to arrays are not supported\n", start->line);
		return -1;
	}

	/* then the typedef's own sizes */
	if (is_array(*type)) {
		sizes[count++] = type->len;
		for (int k = 0; k < 2 && type->inner[k] > 0; k++) sizes[count++] = type->inner[k];
	}
	if (count > MOST) {
		fprintf(stderr, "line %d: error: arrays may have at most %d dimensions\n", start->line, MOST);
		return -1;
	}
	long long elements = 1;
	for (int k = 0; k < count; k++) elements *= sizes[k] > 0 ? sizes[k] : 1;
	if (elements > 1 << 20) {
		fprintf(stderr, "line %d: error: this array is too large\n", start->line);
		return -1;
	}
	type->len = sizes[0];
	type->inner[0] = count > 1 ? sizes[1] : 0;
	type->inner[1] = count > 2 ? sizes[2] : 0;
	return 0;
}

/* The part of a variable after its name: ['[' [size] ']'] ['=' value] */
static int variable_suffix(Parser *p, Node *n) {
	if (array_suffix(p, &n->type)) return -1;
	if (remember(p, SYM_VAR, n->tok->text, n->type, n->tok->line)) return -1;
	if (is_word(peek(p), "=")) {
		p->pos++;
		n->left = is_word(peek(p), "{") ? init_list(p) : expression(p);
		if (n->left == NULL) return -1;
	}
	return 0;
}

static Node *named(Parser *p, NodeKind kind, Type type) {
	if (!is_name(p, peek(p))) {
		syntax_error(peek(p), "a name");
		return NULL;
	}
	Node *n = new_node(kind, peek(p));
	if (n == NULL) return NULL;
	n->type = type;
	p->pos++;
	return n;
}

/* After "type '*'* name": the rest of "int a = 1, *b, c[4];" */
static Node *variables(Parser *p, Type base, Node *first) {
	Node *decls = new_node(NODE_DECLS, first->tok);
	if (decls == NULL) {
		free_tree(first);
		return NULL;
	}
	decls->left = first;

	Node *last = first;
	for (;;) {
		if (variable_suffix(p, last)) goto fail;
		if (!is_word(peek(p), ",")) break;
		p->pos++;
		Type type = base;
		if (stars(p, &type) || !(last->next = named(p, NODE_VAR, type))) goto fail;
		last = last->next;
	}
	if (expect(p, ";")) goto fail;
	return decls;
fail:
	free_tree(decls);
	return NULL;
}

/* A variable declaration inside a block or a for loop. */
static Node *local_declaration(Parser *p) {
	Type base = basic(TY_INT);
	if (base_type(p, &base)) return NULL;
	Type type = base;
	if (stars(p, &type)) return NULL;
	Node *first = named(p, NODE_VAR, type);
	return first == NULL ? NULL : variables(p, base, first);
}

static Node *statement(Parser *p);

/* At the top level:
 * type name '(' [type [name] {',' ...}] ')' (block | ';'), or variables */
static Node *declaration(Parser *p) {
	const RuleNode *rule = rule_for(p, peek(p));
	if (rule != NULL && rule->kind == RULE_UNSUPPORTED) return unsupported(peek(p));
	/* typedef is the one rule that is also allowed out here */
	if (rule != NULL && rule->kind == RULE_STATEMENT && rule->makes == NODE_DECLS) return statement(p);
	if (!is_type(p, peek(p))) {
		syntax_error(peek(p), "a declaration");
		return NULL;
	}
	Type base = basic(TY_INT);
	if (base_type(p, &base)) return NULL;
	Type type = base;
	if (stars(p, &type)) return NULL;
	Node *n = named(p, NODE_VAR, type);
	if (n == NULL) return NULL;
	if (!is_word(peek(p), "(")) return variables(p, base, n);
	if (is_array(type)) {
		fprintf(stderr, "line %d: error: a function cannot return an array\n", n->tok->line);
		free_tree(n);
		return NULL;
	}

	n->kind = NODE_FUNC;
	p->pos++;
	if (remember(p, SYM_VAR, n->tok->text, type, n->tok->line) || enter_scope(&p->names)) goto fail_outer;
	if (is_word(peek(p), "void") && is_word(peek(p) + 1, ")")) p->pos++;
	Node **tail = &n->left;
	if (!is_word(peek(p), ")")) {
		for (;;) {
			Type param = basic(TY_INT);
			if (base_type(p, &param) || stars(p, &param)) goto fail;
			*tail = new_node(NODE_PARAM, peek(p));
			if (*tail == NULL) goto fail;
			if (is_name(p, peek(p))) p->pos++;
			else (*tail)->tok = NULL; /* prototypes may omit names */
			/* An array parameter is a pointer to its first element: int a[]
			 * and int a[10] mean int *a, and double a[10][20] and
			 * double a[][20] mean double (*a)[20]. So is a typedef'd array. */
			if (array_suffix(p, &param)) goto fail;
			param = decay(param);
			(*tail)->type = param;
			if ((*tail)->tok && remember(p, SYM_VAR, (*tail)->tok->text, param, (*tail)->tok->line)) goto fail;
			tail = &(*tail)->next;
			if (!is_word(peek(p), ",")) break;
			p->pos++;
		}
	}
	if (expect(p, ")")) goto fail;
	if (is_word(peek(p), ";")) {
		p->pos++; /* prototype */
	} else if (!is_word(peek(p), "{")) {
		syntax_error(peek(p), "'{'");
		goto fail;
	} else if (!(n->right = statement(p))) {
		goto fail;
	}
	exit_scope(&p->names);
	return n;
fail:
	exit_scope(&p->names);
fail_outer:
	free_tree(n);
	return NULL;
}

/* ---------- statements: walking the rules ---------- */

/* expression ';' */
static Node *expression_statement(Parser *p) {
	Node *n = new_node(NODE_EXPR, peek(p));
	if (n == NULL) return NULL;
	if (!(n->left = expression(p)) || expect(p, ";")) {
		free_tree(n);
		return NULL;
	}
	return n;
}

/* The body of an if or a loop: any statement except a bare declaration. */
static Node *body(Parser *p) {
	const Token *start = peek(p);
	Node *n = statement(p);
	if (n != NULL && n->kind == NODE_DECLS) {
		syntax_error(start, "a statement (put the declaration inside '{ }')");
		free_tree(n);
		return NULL;
	}
	return n;
}

/* Statements up to, but not including, the closing '}'. */
static int statements(Parser *p, Node **tail) {
	while (!is_word(peek(p), "}") && peek(p)->kind != TOK_EOF) {
		if (!(*tail = statement(p))) return -1;
		tail = &(*tail)->next;
	}
	return 0;
}

/* The first clause of a for loop: a declaration, an expression or nothing. */
static int loop_init(Parser *p, Node **out) {
	if (is_word(peek(p), ";")) {
		p->pos++;
		return 0;
	}
	*out = is_type(p, peek(p)) ? local_declaration(p) : expression_statement(p);
	return *out != NULL ? 0 : -1;
}

/* '*'* name ['[' size ']']. `type` is a copy, so in "typedef int *a, b;" the
 * '*' belongs to a alone. */
static int new_type(Parser *p, Type type) {
	if (stars(p, &type)) return -1;
	const Token *name = peek(p);
	if (!is_name(p, name)) {
		syntax_error(name, "a name for the type");
		return -1;
	}
	p->pos++;
	if (array_suffix(p, &type)) return -1;
	if (type.len == 0) {
		fprintf(stderr, "line %d: error: an array type needs a size\n", name->line);
		return -1;
	}
	return remember(p, SYM_TYPE, name->text, type, name->line);
}

/* Is an optional part there? If it begins with a word, such as `else`, look
 * for that word. Otherwise it is there unless we have already reached the word
 * that comes after it. */
static bool present(const Parser *p, const Part *optional) {
	const Part *first = optional->inner;
	if (first->kind == PART_WORD) return is_word(peek(p), first->word);
	return !is_word(peek(p), optional->next->word);
}

static Node **child(Node *n, Slot slot) {
	switch (slot) {
	case SLOT_LEFT:  return &n->left;
	case SLOT_RIGHT: return &n->right;
	case SLOT_EXTRA: return &n->extra;
	default:         return &n->step;
	}
}

/* Follows a shape part by part, filling in the children of n. */
static int match(Parser *p, const Part *part, Node *n) {
	for (; part != NULL; part = part->next) {
		switch (part->kind) {
		case PART_WORD:
			if (expect(p, part->word)) return -1;
			break;
		case PART_EXPR:
			if (!(*child(n, part->slot) = expression(p))) return -1;
			break;
		case PART_STMT:
			if (!(*child(n, part->slot) = body(p))) return -1;
			break;
		case PART_STMTS:
			if (statements(p, child(n, part->slot))) return -1;
			break;
		case PART_INIT:
			if (loop_init(p, child(n, part->slot))) return -1;
			break;
		case PART_TYPE:
			if (base_type(p, &n->type)) return -1;
			break;
		case PART_NEWTYPE:
			if (new_type(p, n->type)) return -1;
			break;
		case PART_OPTIONAL:
			if (present(p, part) && match(p, part->inner, n)) return -1;
			break;
		case PART_REPEAT:
			while (is_word(peek(p), part->inner->word)) {
				if (match(p, part->inner, n)) return -1;
			}
			break;
		}
	}
	return 0;
}

static Node *statement(Parser *p) {
	const Token *t = peek(p);
	const RuleNode *rule = rule_for(p, t);

	if (rule != NULL) {
		switch (rule->kind) {
		case RULE_STATEMENT: {
			Node *n = new_node(rule->makes, t);
			if (n == NULL) return NULL;
			p->pos++; /* the word itself */
			/* blocks and for loops may declare names of their own */
			bool scope = rule->makes == NODE_FOR || (rule->makes == NODE_BLOCK && rule->parts != NULL);
			if (scope && enter_scope(&p->names)) {
				free_tree(n);
				return NULL;
			}
			int failed = match(p, rule->parts, n);
			if (scope) exit_scope(&p->names);
			if (failed) {
				free_tree(n);
				return NULL;
			}
			return n;
		}
		case RULE_TYPE:
			return local_declaration(p);
		case RULE_ELSE:
			fprintf(stderr, "line %d: error: 'else' without a matching 'if'\n", t->line);
			return NULL;
		case RULE_UNSUPPORTED:
			return unsupported(t);
		default:
			break; /* an operator or bracket can start an expression */
		}
	}
	if (type_name(p, t) != NULL) return local_declaration(p);
	return expression_statement(p);
}

/* ---------- entry points ---------- */

static void forget_names(Parser *p) {
	symtab_free(&p->names);
	while (p->symbols != NULL) {
		Symbol *next = p->symbols->all;
		free(p->symbols);
		p->symbols = next;
	}
}

int parse_expression(const trie *words, const Token *toks, int *pos, ExpressionNode *out) {
	Parser p = { .words = words, .toks = toks, .pos = *pos };
	if (symtab_init(&p.names)) return -1;
	*out = (ExpressionNode) { expression(&p), PREC_NONE }; /* the result is a value */
	forget_names(&p);
	*pos = p.pos;
	return out->node != NULL ? 0 : -1;
}

Node *parse_program(const trie *words, const Token *toks) {
	Parser p = { .words = words, .toks = toks };
	Node *program = new_node(NODE_PROGRAM, toks);
	if (program == NULL) return NULL;
	if (symtab_init(&p.names)) {
		free_tree(program);
		return NULL;
	}

	Node **tail = &program->left;
	while (peek(&p)->kind != TOK_EOF) {
		*tail = declaration(&p);
		if (*tail == NULL) {
			free_tree(program);
			program = NULL;
			break;
		}
		tail = &(*tail)->next;
	}
	forget_names(&p);
	return program;
}

/* ---------- printing ---------- */

/* [4][5] for an array's sizes; [5] for the rows a row pointer points to */
static void print_sizes(Type t) {
	if (is_array(t)) printf("[%d]", t.len);
	for (int k = 0; k < 2 && t.inner[k] > 0; k++) printf("[%d]", t.inner[k]);
}

static void print_type(Type t) {
	printf("%s", base_name(t.base));
	for (int k = 0; k < t.ptr; k++) putchar('*');
	if (is_row_pointer(t)) {
		printf("(*)");
		print_sizes(t);
	}
}

/* Expressions print on one line in prefix form: (+ 1 (* 2 3)) */
static void print_expr(const Node *n) {
	switch (n->kind) {
	case NODE_NUM:
	case NODE_NAME:
		printf("%s", n->tok->text);
		return;
	case NODE_STR:
		printf("\"%s\"", n->tok->text);
		return;
	case NODE_CALL:
	case NODE_INIT_LIST:
		if (n->kind == NODE_CALL) printf("(call %s", n->tok->text);
		else printf("(list");
		for (const Node *a = n->left; a != NULL; a = a->next) {
			putchar(' ');
			print_expr(a);
		}
		putchar(')');
		return;
	case NODE_CAST:
		printf("(cast ");
		print_type(n->type);
		break;
	case NODE_POSTFIX: printf("(post%s", n->tok->text); break;
	case NODE_INDEX:   printf("(index"); break;
	default:           printf("(%s", n->tok->text); break;
	}
	const Node *parts[] = { n->left, n->right, n->extra };
	for (int k = 0; k < 3; k++) {
		if (parts[k] == NULL) continue;
		putchar(' ');
		print_expr(parts[k]);
	}
	putchar(')');
}

/* Statements print one per line, with children indented. */
static void print_stmt(const Node *n, int indent) {
	if (n->kind == NODE_DECLS) {
		for (const Node *v = n->left; v != NULL; v = v->next) print_stmt(v, indent);
		return;
	}
	printf("%*s", indent, "");
	switch (n->kind) {
	case NODE_EXPR:
		print_expr(n->left);
		putchar('\n');
		return;
	case NODE_VAR:
		printf("var ");
		print_type(n->type);
		printf(" %s", n->tok->text);
		if (is_array(n->type)) print_sizes(n->type);
		if (n->left != NULL) {
			printf(" = ");
			print_expr(n->left);
		}
		putchar('\n');
		return;
	case NODE_RETURN:
		printf("return");
		if (n->left != NULL) {
			putchar(' ');
			print_expr(n->left);
		}
		putchar('\n');
		return;
	case NODE_BREAK:
	case NODE_CONTINUE:
		puts(n->tok->text);
		return;
	case NODE_IF:
	case NODE_WHILE:
	case NODE_DO:
		printf("%s ", n->tok->text);
		print_expr(n->left);
		putchar('\n');
		print_stmt(n->right, indent + 2);
		if (n->extra != NULL) {
			printf("%*selse\n", indent, "");
			print_stmt(n->extra, indent + 2);
		}
		return;
	case NODE_FOR:
		printf("for ");
		if (n->left != NULL) print_expr(n->left);
		if (n->step != NULL) {
			printf(" step ");
			print_expr(n->step);
		}
		putchar('\n');
		if (n->extra != NULL) print_stmt(n->extra, indent + 4);
		print_stmt(n->right, indent + 2);
		return;
	case NODE_FUNC:
		printf("func ");
		print_type(n->type);
		printf(" %s(", n->tok->text);
		for (const Node *a = n->left; a != NULL; a = a->next) {
			print_type(a->type);
			printf(" %s%s", a->tok ? a->tok->text : "", a->next ? ", " : "");
		}
		printf(")\n");
		if (n->right != NULL) print_stmt(n->right, indent + 2);
		return;
	case NODE_BLOCK:
	case NODE_PROGRAM:
		puts(n->kind == NODE_BLOCK ? "block" : "program");
		for (const Node *c = n->left; c != NULL; c = c->next) {
			print_stmt(c, indent + 2);
		}
		return;
	default:
		print_expr(n);
		putchar('\n');
	}
}

void print_tree(const Node *n) {
	if (n != NULL) print_stmt(n, 0);
}

void print_expression(const ExpressionNode *expr) {
	if (expr->node != NULL) print_expr(expr->node);
}

void free_expression(ExpressionNode *expr) {
	free_tree(expr->node);
	expr->node = NULL;
}
