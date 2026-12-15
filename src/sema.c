/* Semantic analysis: what does each name refer to, and is it used legally? */
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "sema.h"

typedef struct {
	SymTab table;
	Symbol *symbols;
	Symbol *func;       /* function being checked */
	int loop_depth;
} Sema;

static int error(const Node *n, const char *fmt, ...) {
	va_list args;
	va_start(args, fmt);
	fprintf(stderr, "line %d: error: ", n->tok ? n->tok->line : 0);
	vfprintf(stderr, fmt, args);
	fputc('\n', stderr);
	va_end(args);
	return -1;
}

/* ---------- types ---------- */

static const Type INT_TYPE = { TY_INT, 0, -1 };

static bool is_array(Type t)   { return t.len >= 0; }
static bool is_pointer(Type t) { return !is_array(t) && t.ptr > 0; }
static bool is_integer(Type t) { return !is_array(t) && t.ptr == 0 && t.base != TY_VOID; }
static bool is_scalar(Type t)  { return is_pointer(t) || is_integer(t); }

/* An array used as a value becomes a pointer to its first element. */
static Type decay(Type t) {
	if (is_array(t)) {
		t.ptr++;
		t.len = -1;
	}
	return t;
}

static Type pointee(Type t) {
	t.ptr--;
	return t;
}

static bool is_zero(const Node *n) {
	return n->kind == NODE_NUM && n->tok->value == 0;
}

/* May a value of type src (from node n) be stored in a dst? */
static bool assignable(Type dst, Type src, const Node *n) {
	src = decay(src);
	if (is_integer(dst)) return is_integer(src);
	if (!is_pointer(dst)) return false;
	if (is_zero(n)) return true;
	if (!is_pointer(src)) return false;
	if ((dst.base == TY_VOID && dst.ptr == 1) || (src.base == TY_VOID && src.ptr == 1)) return true;
	return dst.base == src.base && dst.ptr == src.ptr;
}

bool const_value(const Node *n, long *out) {
	long a, b;
	switch (n->kind) {
	case NODE_NUM:
		*out = n->tok->value;
		return true;
	case NODE_CAST:
		return const_value(n->left, out);
	case NODE_UNARY:
		if (!const_value(n->left, &a)) return false;
		if (!strcmp(n->tok->text, "-")) *out = (long) (0u - (unsigned) a);
		else if (!strcmp(n->tok->text, "+")) *out = a;
		else if (!strcmp(n->tok->text, "~")) *out = (long) ~(unsigned) a;
		else if (!strcmp(n->tok->text, "!")) *out = !a;
		else return false;
		return true;
	case NODE_BINARY: {
		if (!const_value(n->left, &a) || !const_value(n->right, &b)) return false;
		unsigned x = (unsigned) a, y = (unsigned) b;
		const char *op = n->tok->text;
		if (!strcmp(op, "+")) *out = x + y;
		else if (!strcmp(op, "-")) *out = x - y;
		else if (!strcmp(op, "*")) *out = x * y;
		else if (!strcmp(op, "<<")) *out = x << (y & 31);
		else if (!strcmp(op, "|")) *out = x | y;
		else if (!strcmp(op, "&")) *out = x & y;
		else if (!strcmp(op, "^")) *out = x ^ y;
		else if (!strcmp(op, "/") && y != 0 && x != 0x80000000u) *out = (int) x / (int) y;
		else return false;
		return true;
	}
	default:
		return false;
	}
}

/* ---------- symbols ---------- */

static Symbol *new_symbol(Sema *s, SymbolKind kind, const char *name, Type type, int line) {
	Symbol *sym = calloc(1, sizeof *sym);
	if (sym == NULL) return NULL;
	sym->kind = kind;
	sym->name = name;
	sym->type = type;
	sym->line = line;
	sym->all = s->symbols;
	s->symbols = sym;
	return sym;
}

void free_symbols(Symbol *symbols) {
	while (symbols != NULL) {
		Symbol *next = symbols->all;
		free(symbols->params);
		free(symbols);
		symbols = next;
	}
}

/* Declares a variable in the innermost scope and gives it a place to live. */
static int declare_variable(Sema *s, Node *n, Type type) {
	const char *name = n->tok->text;
	if (type.base == TY_VOID && type.ptr == 0) return error(n, "variable '%s' cannot be void", name);
	if (!strncmp(name, "__", 2)) return error(n, "names starting with '__' are reserved");
	Symbol *old = lookup_current(&s->table, name);
	if (old != NULL) return error(n, "'%s' is already declared on line %d", name, old->line);

	Symbol *sym = new_symbol(s, SYM_VAR, name, type, n->tok->line);
	if (sym == NULL || declare(&s->table, sym)) return error(n, "out of memory");
	sym->global = s->table.depth == 0;
	n->sym = sym;
	n->type = type;
	return 0;
}

/* ---------- expressions ---------- */

static int expr(Sema *s, Node *n);

static bool is_lvalue(const Node *n) {
	if (n->kind == NODE_NAME) return !is_array(n->type);
	if (n->kind == NODE_INDEX) return true;
	return n->kind == NODE_UNARY && !strcmp(n->tok->text, "*");
}

/* Type of `a op b`, or an error. Shared by binary and compound assignment. */
static int binary_type(const Node *n, const char *op, const Node *a, const Node *b, Type *out) {
	Type x = decay(a->type), y = decay(b->type);

	if (!is_scalar(x) || !is_scalar(y)) return error(n, "'%s' needs values on both sides", op);

	if (!strcmp(op, "&&") || !strcmp(op, "||")) {
		*out = INT_TYPE;
		return 0;
	}
	bool compare = !strcmp(op, "==") || !strcmp(op, "!=") || !strcmp(op, "<")
	            || !strcmp(op, ">") || !strcmp(op, "<=") || !strcmp(op, ">=");
	if (compare) {
		if (is_pointer(x) != is_pointer(y) && !is_zero(a) && !is_zero(b)) {
			return error(n, "comparison between a pointer and an integer");
		}
		*out = INT_TYPE;
		return 0;
	}
	if (is_pointer(x) || is_pointer(y)) {
		if (!strcmp(op, "+") && is_pointer(x) != is_pointer(y)) {
			*out = is_pointer(x) ? x : y;
			return 0;
		}
		if (!strcmp(op, "-") && is_pointer(x)) {
			*out = is_pointer(y) ? INT_TYPE : x;
			return 0;
		}
		return error(n, "'%s' cannot be used with a pointer", op);
	}

	*out = INT_TYPE;
	bool shift = !strcmp(op, "<<") || !strcmp(op, ">>");
	if (x.base == TY_UINT || (!shift && y.base == TY_UINT)) out->base = TY_UINT;
	return 0;
}

static int call(Sema *s, Node *n) {
	const char *name = n->tok->text;
	Symbol *f = lookup(&s->table, name);
	if (f == NULL) return error(n, "function '%s' is not declared", name);
	if (f->kind == SYM_VAR) return error(n, "'%s' is not a function", name);

	int i = 0;
	for (Node *a = n->left; a != NULL; a = a->next, i++) {
		if (expr(s, a)) return -1;
		if (i < f->n_params && !assignable(f->params[i], a->type, a)) {
			return error(a, "argument %d of '%s' has the wrong type", i + 1, name);
		}
	}
	if (i != f->n_params) return error(n, "'%s' takes %d argument(s), got %d", name, f->n_params, i);

	f->called = true;
	n->sym = f;
	n->type = f->type;
	return 0;
}

static int expr(Sema *s, Node *n) {
	switch (n->kind) {
	case NODE_NUM: {
		bool is_unsigned = n->tok->kind == TOK_NUM
		    && (strpbrk(n->tok->text, "uU") || (unsigned long) n->tok->value > 0x7fffffffUL);
		n->type = (Type) { is_unsigned ? TY_UINT : TY_INT, 0, -1 };
		return 0;
	}
	case NODE_STR:
		n->type = (Type) { TY_CHAR, 1, -1 };
		return 0;
	case NODE_NAME: {
		Symbol *sym = lookup(&s->table, n->tok->text);
		if (sym == NULL) return error(n, "'%s' is not declared", n->tok->text);
		if (sym->kind != SYM_VAR) return error(n, "'%s' is a function; it can only be called", n->tok->text);
		n->sym = sym;
		n->type = sym->type;
		return 0;
	}
	case NODE_CALL:
		return call(s, n);
	case NODE_INDEX: {
		if (expr(s, n->left) || expr(s, n->right)) return -1;
		Type base = decay(n->left->type);
		if (!is_pointer(base)) return error(n, "only arrays and pointers can be indexed");
		if (!is_integer(n->right->type)) return error(n, "an index must be an integer");
		n->type = pointee(base);
		if (n->type.base == TY_VOID && n->type.ptr == 0) return error(n, "cannot index a void pointer");
		return 0;
	}
	case NODE_UNARY: {
		const char *op = n->tok->text;
		if (expr(s, n->left)) return -1;
		Type t = decay(n->left->type);
		if (!strcmp(op, "&")) {
			if (!is_lvalue(n->left)) return error(n, "'&' needs a variable or element");
			n->type = n->left->type;
			n->type.ptr++;
		} else if (!strcmp(op, "*")) {
			if (!is_pointer(t)) return error(n, "'*' needs a pointer");
			n->type = pointee(t);
			if (n->type.base == TY_VOID && n->type.ptr == 0) return error(n, "cannot dereference a void pointer");
		} else if (!strcmp(op, "++") || !strcmp(op, "--")) {
			if (!is_lvalue(n->left)) return error(n, "'%s' needs a variable or element", op);
			n->type = t;
		} else if (!strcmp(op, "!")) {
			if (!is_scalar(t)) return error(n, "'!' needs a value");
			n->type = INT_TYPE;
		} else {
			if (!is_integer(t)) return error(n, "unary '%s' needs an integer", op);
			n->type = (Type) { t.base == TY_UINT ? TY_UINT : TY_INT, 0, -1 };
		}
		return 0;
	}
	case NODE_POSTFIX:
		if (expr(s, n->left)) return -1;
		if (!is_lvalue(n->left)) return error(n, "'%s' needs a variable or element", n->tok->text);
		n->type = n->left->type;
		return 0;
	case NODE_CAST:
		if (expr(s, n->left)) return -1;
		if (!(n->type.base == TY_VOID && n->type.ptr == 0)) {
			if (!is_scalar(decay(n->left->type))) return error(n, "cannot cast a void value");
		}
		return 0;
	case NODE_BINARY:
		if (expr(s, n->left) || expr(s, n->right)) return -1;
		return binary_type(n, n->tok->text, n->left, n->right, &n->type);
	case NODE_ASSIGN: {
		if (expr(s, n->left) || expr(s, n->right)) return -1;
		if (!is_lvalue(n->left)) return error(n, "left side of '%s' must be a variable or element", n->tok->text);
		n->type = n->left->type;
		if (!strcmp(n->tok->text, "=")) {
			if (!assignable(n->type, n->right->type, n->right)) return error(n, "incompatible types in assignment");
			return 0;
		}
		char op[3] = {0}; /* "+=" -> "+" */
		memcpy(op, n->tok->text, strlen(n->tok->text) - 1);
		Type result;
		if (binary_type(n, op, n->left, n->right, &result)) return -1;
		if (is_pointer(result) != is_pointer(n->type)) return error(n, "incompatible types in '%s'", n->tok->text);
		return 0;
	}
	case NODE_COND: {
		if (expr(s, n->left) || expr(s, n->right) || expr(s, n->extra)) return -1;
		if (!is_scalar(decay(n->left->type))) return error(n, "condition has no value");
		Type a = decay(n->right->type), b = decay(n->extra->type);
		if (is_integer(a) && is_integer(b)) {
			n->type = (Type) { a.base == TY_UINT || b.base == TY_UINT ? TY_UINT : TY_INT, 0, -1 };
		} else if (is_pointer(a) && assignable(a, b, n->extra)) {
			n->type = a;
		} else if (is_pointer(b) && assignable(b, a, n->right)) {
			n->type = b;
		} else {
			return error(n, "the two sides of '?:' have different types");
		}
		return 0;
	}
	default:
		return error(n, "unexpected node in expression");
	}
}

static int value(Sema *s, Node *n) {
	if (expr(s, n)) return -1;
	if (!is_scalar(decay(n->type))) return error(n, "this expression has no value");
	return 0;
}

/* ---------- variables ---------- */

static int variable(Sema *s, Node *n) {
	Type type = n->type;
	Node *init = n->left;
	bool from_string = init && init->kind == NODE_STR && is_array(type)
	    && type.ptr == 0 && (type.base == TY_CHAR || type.base == TY_UCHAR);

	/* work out the size of "int a[] = {..}" */
	if (is_array(type)) {
		int count = 0;
		if (from_string) {
			count = (int) init->tok->value + 1;
		} else if (init != NULL) {
			if (init->kind != NODE_INIT_LIST) return error(n, "an array needs a { } initializer");
			for (Node *v = init->left; v != NULL; v = v->next) count++;
		}
		if (type.len == 0) type.len = count;
		if (type.len == 0) return error(n, "array '%s' needs a size", n->tok->text);
		/* a string may drop its final zero to fit exactly */
		if (count > type.len + from_string) return error(n, "too many values for '%s'", n->tok->text);
	}
	if (declare_variable(s, n, type)) return -1;

	if (!n->sym->global) {
		int words = is_array(type) ? type.len : 1;
		s->func->frame_words += words;
		n->sym->offset = -s->func->frame_words;
	}
	if (init == NULL || from_string) return 0;

	if (is_array(type)) {
		Type element = type;
		element.len = -1;
		for (Node *v = init->left; v != NULL; v = v->next) {
			if (value(s, v)) return -1;
			if (!assignable(element, v->type, v)) return error(v, "wrong type in initializer");
			long ignored;
			if (n->sym->global && !const_value(v, &ignored)) return error(v, "a global initializer must be constant");
		}
		return 0;
	}
	if (init->kind == NODE_INIT_LIST) return error(n, "'%s' is not an array", n->tok->text);
	if (value(s, init)) return -1;
	if (!assignable(type, init->type, init)) return error(n, "wrong type in initializer of '%s'", n->tok->text);
	long ignored;
	if (n->sym->global && init->kind != NODE_STR && !const_value(init, &ignored)) {
		return error(n, "a global initializer must be constant");
	}
	return 0;
}

/* ---------- statements ---------- */

static int statement(Sema *s, Node *n);

static int statements(Sema *s, Node *first) {
	for (Node *c = first; c != NULL; c = c->next) {
		if (statement(s, c)) return -1;
	}
	return 0;
}

/* A { } block gets its own scope. Any other statement cannot declare a name, so
 * it needs none, and long "else if" chains do not use up MAX_SCOPES. */
static int scoped(Sema *s, Node *n) {
	if (n->kind != NODE_BLOCK) return statement(s, n);
	if (enter_scope(&s->table)) return -1;
	int result = statements(s, n->left);
	exit_scope(&s->table);
	return result;
}

static int loop_body(Sema *s, Node *n) {
	s->loop_depth++;
	int result = scoped(s, n);
	s->loop_depth--;
	return result;
}

static int statement(Sema *s, Node *n) {
	switch (n->kind) {
	case NODE_EXPR:
		return expr(s, n->left);
	case NODE_DECLS:
		for (Node *v = n->left; v != NULL; v = v->next) {
			if (variable(s, v)) return -1;
		}
		return 0;
	case NODE_BLOCK:
		return scoped(s, n);
	case NODE_IF:
		if (value(s, n->left) || scoped(s, n->right)) return -1;
		return n->extra ? scoped(s, n->extra) : 0;
	case NODE_WHILE:
	case NODE_DO:
		if (value(s, n->left)) return -1;
		return loop_body(s, n->right);
	case NODE_FOR: {
		if (enter_scope(&s->table)) return -1; /* holds "int i" */
		int result = -1;
		if (n->extra && statement(s, n->extra)) goto out;
		if (n->left && value(s, n->left)) goto out;
		if (n->step && expr(s, n->step)) goto out;
		result = loop_body(s, n->right);
	out:
		exit_scope(&s->table);
		return result;
	}
	case NODE_BREAK:
	case NODE_CONTINUE:
		if (s->loop_depth == 0) return error(n, "'%s' outside of a loop", n->tok->text);
		return 0;
	case NODE_RETURN: {
		Type ret = s->func->type;
		bool is_void = ret.base == TY_VOID && ret.ptr == 0;
		if (n->left == NULL) {
			return is_void ? 0 : error(n, "'%s' must return a value", s->func->name);
		}
		if (is_void) return error(n, "void function '%s' cannot return a value", s->func->name);
		if (value(s, n->left)) return -1;
		if (!assignable(ret, n->left->type, n->left)) return error(n, "wrong return type");
		return 0;
	}
	default:
		return error(n, "unexpected statement");
	}
}

/* ---------- functions ---------- */

static bool same_type(Type a, Type b) {
	return a.base == b.base && a.ptr == b.ptr;
}

static int function(Sema *s, Node *n) {
	const char *name = n->tok->text;
	if (!strncmp(name, "__", 2)) return error(n, "names starting with '__' are reserved");

	int count = 0;
	for (Node *a = n->left; a != NULL; a = a->next) count++;

	Symbol *f = lookup_current(&s->table, name);
	if (f == NULL) {
		f = new_symbol(s, SYM_FUNC, name, n->type, n->tok->line);
		if (f == NULL || declare(&s->table, f)) return error(n, "out of memory");
		f->global = true;
		f->n_params = count;
		f->params = calloc(count ? count : 1, sizeof *f->params);
		if (f->params == NULL) return error(n, "out of memory");
		int i = 0;
		for (Node *a = n->left; a != NULL; a = a->next) f->params[i++] = a->type;
	} else {
		bool matches = f->kind == SYM_FUNC && f->n_params == count && same_type(f->type, n->type);
		int i = 0;
		for (Node *a = n->left; matches && a != NULL; a = a->next) matches = same_type(f->params[i++], a->type);
		if (!matches) return error(n, "'%s' does not match its declaration on line %d", name, f->line);
	}
	n->sym = f;
	if (n->right == NULL) return 0; /* prototype */
	if (f->defined) return error(n, "'%s' is defined twice", name);
	f->defined = true;

	s->func = f;
	/* parameters and the outermost block share one scope, as in C */
	if (enter_scope(&s->table)) return -1;
	int result = -1;
	int i = 0;
	for (Node *a = n->left; a != NULL; a = a->next, i++) {
		if (a->tok == NULL) {
			error(n, "parameter %d of '%s' needs a name", i + 1, name);
			goto out;
		}
		if (declare_variable(s, a, a->type)) goto out;
		a->sym->global = false;
		a->sym->offset = 2 + i; /* above the saved frame pointer and lr */
	}
	result = statements(s, n->right->left);
out:
	exit_scope(&s->table);
	s->func = NULL;
	return result;
}

/* __in() reads the input port; __out(x) writes the output port. */
static int declare_builtin(Sema *s, const char *name, Type returns, int n_params) {
	Symbol *f = new_symbol(s, SYM_BUILTIN, name, returns, 0);
	if (f == NULL || declare(&s->table, f)) return -1;
	f->global = true;
	f->defined = true;
	f->n_params = n_params;
	f->params = calloc(1, sizeof *f->params);
	if (f->params == NULL) return -1;
	f->params[0] = INT_TYPE;
	return 0;
}

int analyze(Node *program, Symbol **symbols) {
	Sema s = {0};
	int result = -1;
	*symbols = NULL;
	if (symtab_init(&s.table)) return -1;
	if (declare_builtin(&s, "__in", INT_TYPE, 0)) goto out;
	if (declare_builtin(&s, "__out", (Type) { TY_VOID, 0, -1 }, 1)) goto out;

	for (Node *d = program->left; d != NULL; d = d->next) {
		if (d->kind == NODE_FUNC) {
			if (function(&s, d)) goto out;
		} else if (statement(&s, d)) {
			goto out;
		}
	}

	for (Symbol *f = s.symbols; f != NULL; f = f->all) {
		if (f->kind == SYM_FUNC && f->called && !f->defined) {
			fprintf(stderr, "line %d: error: '%s' is called but never defined\n", f->line, f->name);
			goto out;
		}
	}
	Symbol *entry = lookup(&s.table, "main");
	if (entry == NULL || entry->kind != SYM_FUNC || !entry->defined || entry->n_params != 0) {
		fprintf(stderr, "error: the program needs a 'main' function with no parameters\n");
		goto out;
	}
	result = 0;
out:
	symtab_free(&s.table);
	*symbols = s.symbols;
	return result;
}
