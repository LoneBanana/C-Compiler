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

static bool is_zero(const Node *n) {
	while (n->kind == NODE_CAST) n = n->left;
	return n->kind == NODE_NUM && n->tok->kind != TOK_FNUM && n->tok->value == 0;
}

/* Puts a conversion to `to` above the value in *slot, if the bits change. */
static int convert(Node **slot, Type to) {
	Node *n = *slot;
	Type from = decay(n->type);
	bool needed = (is_arithmetic(from) && is_arithmetic(to) && from.base != to.base)
	    || (is_pointer(to) && is_integer(from) && type_class(from) == CLASS_INT64);
	if (!needed) return 0;

	Node *cast = calloc(1, sizeof *cast);
	if (cast == NULL) return error(n, "out of memory");
	cast->kind = NODE_CAST;
	cast->tok = n->tok;
	cast->type = to;
	cast->left = n;
	cast->next = n->next; /* it takes the value's place in any list */
	n->next = NULL;
	*slot = cast;
	return 0;
}

/* May a value of type src (from node n) be stored in a dst, with no argument? */
static bool assignable_exactly(Type dst, Type src, const Node *n) {
	src = decay(src);
	if (is_arithmetic(dst)) return is_arithmetic(src);
	if (!is_pointer(dst)) return false;
	if (is_zero(n)) return true;
	if (!is_pointer(src)) return false;
	if (is_void_pointer(dst) || is_void_pointer(src)) return true;
	/* signed and unsigned versions of a type are still different types */
	return same_type(dst, src);
}

/* Like assignable_exactly, but a pointer of another type is accepted with a
 * warning, as clang and gcc do. (They are the same bits either way.) */
static bool assignable(Type dst, Type src, const Node *n) {
	if (assignable_exactly(dst, src, n)) return true;
	if (!is_pointer(dst) || !is_pointer(decay(src))) return false;
	fprintf(stderr, "line %d: warning: converting between different pointer types\n", n->tok->line);
	return true;
}

/* ---------- constants ---------- */

/* Cuts v to the size of t and extends it back, as storing and loading would. */
static long long wrap(Type t, long long v) {
	int size = type_size(t);
	bool uns = is_unsigned_type(t);
	if (size == 1) return uns ? (long long) (unsigned char) v : (long long) (signed char) v;
	if (size == 2) return uns ? (long long) (unsigned short) v : (long long) (short) v;
	if (size == 4) return uns ? (long long) (unsigned) v : (long long) (int) v;
	return v;
}

/* A float to whole number conversion that stays in range, as ARM's does. */
static long long truncate_float(Type t, double v) {
	int bits = type_size(t) == 8 ? 64 : 32;
	bool uns = is_unsigned_type(t);
	double limit = uns ? (bits == 64 ? 18446744073709551616.0 : 4294967296.0)
	                   : (bits == 64 ? 9223372036854775808.0 : 2147483648.0);
	if (v != v) return 0;
	if (uns) {
		if (v <= 0) return 0;
		return wrap(t, v >= limit ? -1 : (long long) (unsigned long long) v);
	}
	if (v >= limit) return wrap(t, (long long) (~0ULL >> (65 - bits)));
	if (v < -limit) return wrap(t, (long long) (1ULL << (bits - 1)));
	return wrap(t, (long long) v);
}

bool const_value(const Node *n, Const *out) {
	Const a, b;
	Type t = decay(n->type);
	switch (n->kind) {
	case NODE_NUM:
		if (is_floating(t)) out->f = t.base == TY_FLOAT ? (float) n->tok->real : n->tok->real;
		else out->i = wrap(t, n->tok->value);
		return true;
	case NODE_CAST: {
		if (!const_value(n->left, &a)) return false;
		Type from = decay(n->left->type);
		if (is_floating(t) && is_floating(from)) {
			out->f = t.base == TY_FLOAT ? (float) a.f : a.f;
		} else if (is_floating(t)) { /* convert in one step, to round only once */
			bool uns = is_unsigned_type(from);
			if (t.base == TY_FLOAT) out->f = uns ? (float) (unsigned long long) a.i : (float) a.i;
			else out->f = uns ? (double) (unsigned long long) a.i : (double) a.i;
		} else if (is_floating(from)) {
			out->i = truncate_float(t, a.f);
		} else {
			out->i = wrap(t, a.i);
		}
		return true;
	}
	case NODE_UNARY: {
		if (!const_value(n->left, &a)) return false;
		const char *op = n->tok->text;
		if (!strcmp(op, "!")) out->i = is_floating(decay(n->left->type)) ? a.f == 0 : a.i == 0;
		else if (!strcmp(op, "+")) *out = a;
		else if (!strcmp(op, "-") && is_floating(t)) out->f = -a.f;
		else if (!strcmp(op, "-")) out->i = wrap(t, (long long) (0ULL - (unsigned long long) a.i));
		else if (!strcmp(op, "~")) out->i = wrap(t, ~a.i);
		else return false;
		return true;
	}
	case NODE_BINARY: {
		Type in = n->operand;
		if (!is_arithmetic(in) || !const_value(n->left, &a) || !const_value(n->right, &b)) return false;
		const char *op = n->tok->text;
		if (is_floating(in)) {
			if (!strcmp(op, "+")) out->f = a.f + b.f;
			else if (!strcmp(op, "-")) out->f = a.f - b.f;
			else if (!strcmp(op, "*")) out->f = a.f * b.f;
			else if (!strcmp(op, "/")) out->f = a.f / b.f;
			else return false;
			if (in.base == TY_FLOAT) out->f = (float) out->f;
			return true;
		}
		unsigned long long x = a.i, y = b.i;
		bool uns = is_unsigned_type(in);
		if (!strcmp(op, "+")) out->i = x + y;
		else if (!strcmp(op, "-")) out->i = x - y;
		else if (!strcmp(op, "*")) out->i = x * y;
		else if (!strcmp(op, "<<")) out->i = x << (y & 63);
		else if (!strcmp(op, "|")) out->i = x | y;
		else if (!strcmp(op, "&")) out->i = x & y;
		else if (!strcmp(op, "^")) out->i = x ^ y;
		else if (!strcmp(op, "/") && y != 0 && x != 1ULL << 63) out->i = uns ? (long long) (x / y) : a.i / b.i;
		else return false;
		out->i = wrap(t, out->i);
		return true;
	}
	default:
		return false;
	}
}

bool address_value(const Node *n, const Symbol **sym, long long *offset) {
	Const c;
	switch (n->kind) {
	case NODE_NAME: /* an array's name stands for its first element */
		if (n->sym == NULL || !n->sym->global || !is_array(n->type)) return false;
		*sym = n->sym;
		*offset = 0;
		return true;
	case NODE_INDEX: /* a[1] of a 2D array: a row, which also stands for its first element */
		if (!is_array(n->type) || !address_value(n->left, sym, offset) || !const_value(n->right, &c)) return false;
		*offset += c.i * element_size(decay(n->left->type));
		return true;
	case NODE_UNARY: {
		if (strcmp(n->tok->text, "&") != 0) return false;
		const Node *target = n->left;
		if (target->kind == NODE_NAME) {
			if (target->sym == NULL || !target->sym->global) return false;
			*sym = target->sym;
			*offset = 0;
			return true;
		}
		if (target->kind == NODE_INDEX) { /* &a[3], &a[1][2] */
			const Node *base = target->left;
			if (!address_value(base, sym, offset) || !const_value(target->right, &c)) return false;
			*offset += c.i * element_size(decay(base->type));
			return true;
		}
		return false;
	}
	case NODE_CAST: /* from one kind of pointer to another */
		return is_pointer(decay(n->type)) && is_pointer(decay(n->left->type))
		    && address_value(n->left, sym, offset);
	case NODE_BINARY: { /* address + 4, 2 + address, address - 1 */
		const char *op = n->tok->text;
		bool plus = strcmp(op, "+") == 0;
		if (!is_pointer(n->operand) || (!plus && strcmp(op, "-") != 0)) return false;
		const Node *pointer = n->left, *count = n->right;
		if (plus && !is_pointer(decay(pointer->type))) {
			pointer = n->right;
			count = n->left;
		}
		if (!address_value(pointer, sym, offset) || !const_value(count, &c)) return false;
		long long bytes = c.i * element_size(n->operand);
		*offset += plus ? bytes : -bytes;
		return true;
	}
	default:
		return false;
	}
}

/* Can the program start out with n as a global's value? */
static bool known_before_running(const Node *n, Type type) {
	Const c;
	const Symbol *sym;
	long long offset;
	return const_value(n, &c) || (is_pointer(decay(type)) && address_value(n, &sym, &offset));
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

/* Can n be assigned to? A whole array cannot, including a row of a 2D array. */
static bool is_lvalue(const Node *n) {
	if (is_array(n->type)) return false;
	if (n->kind == NODE_NAME || n->kind == NODE_INDEX) return true;
	return n->kind == NODE_UNARY && !strcmp(n->tok->text, "*");
}

/* Checks `a op b`: *operand is the type the work is done in, *result what comes
 * out. Shared by binary operators and compound assignment. */
static int binary_type(const Node *n, const char *op, const Node *a, const Node *b,
                       Type *operand, Type *result) {
	Type x = decay(a->type), y = decay(b->type);

	if (!is_scalar(x) || !is_scalar(y)) return error(n, "'%s' needs values on both sides", op);

	if (!strcmp(op, "&&") || !strcmp(op, "||")) {
		*operand = *result = basic(TY_INT);
		return 0;
	}
	bool compare = !strcmp(op, "==") || !strcmp(op, "!=") || !strcmp(op, "<")
	            || !strcmp(op, ">") || !strcmp(op, "<=") || !strcmp(op, ">=");
	bool shift = !strcmp(op, "<<") || !strcmp(op, ">>");
	bool whole_only = shift || !strcmp(op, "%") || !strcmp(op, "&") || !strcmp(op, "|") || !strcmp(op, "^");

	if (is_pointer(x) || is_pointer(y)) {
		if (compare) {
			if (is_pointer(x) != is_pointer(y) && !is_zero(a) && !is_zero(b)) {
				return error(n, "comparison between a pointer and a number");
			}
			*operand = is_pointer(x) ? x : y;
			*result = basic(TY_INT);
			return 0;
		}
		Type p = is_pointer(x) ? x : y;
		if (is_void_pointer(p)) return error(n, "cannot do arithmetic on a void pointer");
		*operand = p;
		if (!strcmp(op, "+") && is_pointer(x) != is_pointer(y) && is_integer(is_pointer(x) ? y : x)) {
			*result = p;
			return 0;
		}
		if (!strcmp(op, "-") && is_pointer(x) && (is_integer(y) || is_pointer(y))) {
			*result = is_pointer(y) ? basic(TY_INT) : p;
			return 0;
		}
		return error(n, "'%s' cannot be used with a pointer", op);
	}

	if (whole_only && (!is_integer(x) || !is_integer(y))) {
		return error(n, "'%s' needs whole numbers, not float or double", op);
	}
	/* a shift takes its type from the left side only */
	*operand = shift ? promoted(x) : common_type(x, y);
	*result = compare ? basic(TY_INT) : *operand;
	return 0;
}

/* Converts the operands of an operator checked by binary_type. */
static int convert_operands(const char *op, Node **a, Node **b, Type operand) {
	bool shift = !strcmp(op, "<<") || !strcmp(op, ">>");
	if (!strcmp(op, "&&") || !strcmp(op, "||")) return 0;
	if (is_pointer(operand)) {
		/* the number that moves a pointer is an int */
		if (a != NULL && is_integer(decay((*a)->type)) && convert(a, basic(TY_INT))) return -1;
		return is_integer(decay((*b)->type)) ? convert(b, basic(TY_INT)) : 0;
	}
	if (a != NULL && convert(a, operand)) return -1;
	return convert(b, shift ? basic(TY_INT) : operand);
}

static int call(Sema *s, Node *n) {
	const char *name = n->tok->text;
	Symbol *f = lookup(&s->table, name);
	if (f == NULL) return error(n, "function '%s' is not declared", name);
	if (f->kind == SYM_VAR) return error(n, "'%s' is not a function", name);

	int i = 0;
	for (Node **a = &n->left; *a != NULL; a = &(*a)->next, i++) {
		if (expr(s, *a)) return -1;
		if (i < f->n_params) {
			if (!assignable(f->params[i], (*a)->type, *a)) {
				return error(*a, "argument %d of '%s' has the wrong type", i + 1, name);
			}
			if (convert(a, f->params[i])) return -1;
		}
	}
	if (i != f->n_params) return error(n, "'%s' takes %d argument(s), got %d", name, f->n_params, i);

	f->called = true;
	n->sym = f;
	n->type = f->type;
	return 0;
}

/* The type of a whole number as written: the first that holds it, as C says. */
static BaseType literal_type(const Token *t) {
	unsigned long long v = (unsigned long long) t->value;
	bool decimal = t->text[0] != '0';
	bool u = strpbrk(t->text, "uU") != NULL;
	int longs = 0;
	for (const char *c = t->text; *c; c++) longs += *c == 'l' || *c == 'L';

	bool fits32 = v <= 0xffffffffULL;
	if (u) return !fits32 || longs == 2 ? TY_ULLONG : longs ? TY_ULONG : TY_UINT;
	if (longs < 2 && v <= 0x7fffffffULL) return longs ? TY_LONG : TY_INT;
	if (longs < 2 && fits32 && !decimal) return longs ? TY_ULONG : TY_UINT;
	return v <= 0x7fffffffffffffffULL ? TY_LLONG : TY_ULLONG;
}

static int expr(Sema *s, Node *n) {
	switch (n->kind) {
	case NODE_NUM:
		if (n->tok->kind == TOK_FNUM) {
			char last = n->tok->text[strlen(n->tok->text) - 1];
			n->type = basic(last == 'f' || last == 'F' ? TY_FLOAT : TY_DOUBLE);
		} else {
			n->type = basic(n->tok->kind == TOK_CHAR ? TY_INT : literal_type(n->tok));
		}
		return 0;
	case NODE_STR:
		n->type = (Type) { .base = TY_CHAR, .ptr = 1, .len = -1 }; /* char * */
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
		if (!is_integer(n->right->type)) return error(n, "an index must be a whole number");
		n->type = pointee(base);
		if (is_void(n->type)) return error(n, "cannot index a void pointer");
		return convert(&n->right, basic(TY_INT));
	}
	case NODE_UNARY: {
		const char *op = n->tok->text;
		if (expr(s, n->left)) return -1;
		Type t = decay(n->left->type);
		if (!strcmp(op, "&")) {
			/* an array has an address too: &a[1] of a 2D array points to a row */
			if (!is_lvalue(n->left) && !is_array(n->left->type)) return error(n, "'&' needs a variable or element");
			if (!pointer_to(n->left->type, &n->type)) return error(n, "this pointer to an array is not supported");
		} else if (!strcmp(op, "*")) {
			if (!is_pointer(t)) return error(n, "'*' needs a pointer");
			n->type = pointee(t);
			if (is_void(n->type)) return error(n, "cannot dereference a void pointer");
		} else if (!strcmp(op, "++") || !strcmp(op, "--")) {
			if (!is_lvalue(n->left) || !is_scalar(t)) return error(n, "'%s' needs a variable or element", op);
			if (is_void_pointer(t)) return error(n, "cannot do arithmetic on a void pointer");
			n->type = t;
			n->operand = is_pointer(t) ? t : promoted(t);
		} else if (!strcmp(op, "!")) {
			if (!is_scalar(t)) return error(n, "'!' needs a value");
			n->type = basic(TY_INT);
		} else {
			if (!strcmp(op, "~") && !is_integer(t)) return error(n, "'~' needs a whole number");
			if (!is_arithmetic(t)) return error(n, "unary '%s' needs a number", op);
			n->type = n->operand = promoted(t);
			return convert(&n->left, n->type);
		}
		return 0;
	}
	case NODE_POSTFIX: {
		if (expr(s, n->left)) return -1;
		Type t = n->left->type;
		if (!is_lvalue(n->left) || !is_scalar(t)) return error(n, "'%s' needs a variable or element", n->tok->text);
		if (is_void_pointer(t)) return error(n, "cannot do arithmetic on a void pointer");
		n->type = t;
		n->operand = is_pointer(t) ? t : promoted(t);
		return 0;
	}
	case NODE_CAST: {
		if (expr(s, n->left)) return -1;
		if (is_void(n->type)) return 0;
		Type from = decay(n->left->type);
		if (!is_scalar(from)) return error(n, "cannot cast a void value");
		if ((is_pointer(from) && is_floating(n->type)) || (is_floating(from) && is_pointer(n->type))) {
			return error(n, "cannot cast between a pointer and a floating-point number");
		}
		return 0;
	}
	case NODE_BINARY:
		if (expr(s, n->left) || expr(s, n->right)) return -1;
		if (binary_type(n, n->tok->text, n->left, n->right, &n->operand, &n->type)) return -1;
		return convert_operands(n->tok->text, &n->left, &n->right, n->operand);
	case NODE_ASSIGN: {
		if (expr(s, n->left) || expr(s, n->right)) return -1;
		if (!is_lvalue(n->left)) return error(n, "left side of '%s' must be a variable or element", n->tok->text);
		n->type = n->left->type;
		if (!strcmp(n->tok->text, "=")) {
			if (!assignable(n->type, n->right->type, n->right)) return error(n, "incompatible types in assignment");
			n->operand = n->type;
			return convert(&n->right, n->type);
		}
		char op[3] = {0}; /* "+=" -> "+" */
		memcpy(op, n->tok->text, strlen(n->tok->text) - 1);
		Type result;
		if (binary_type(n, op, n->left, n->right, &n->operand, &result)) return -1;
		if (is_pointer(result) != is_pointer(n->type)) return error(n, "incompatible types in '%s'", n->tok->text);
		/* the left side is converted by the code generator, after loading it */
		return convert_operands(op, NULL, &n->right, n->operand);
	}
	case NODE_COND: {
		if (expr(s, n->left) || expr(s, n->right) || expr(s, n->extra)) return -1;
		if (!is_scalar(decay(n->left->type))) return error(n, "condition has no value");
		Type a = decay(n->right->type), b = decay(n->extra->type);
		if (is_arithmetic(a) && is_arithmetic(b)) {
			n->type = common_type(a, b);
			return convert(&n->right, n->type) || convert(&n->extra, n->type) ? -1 : 0;
		}
		if (is_pointer(a) && assignable_exactly(a, b, n->extra)) n->type = a;
		else if (is_pointer(b) && assignable_exactly(b, a, n->right)) n->type = b;
		else return error(n, "the two sides of '?:' have different types");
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

/* An array of chars, which a string can fill. */
static bool holds_chars(Type t) {
	return is_array(t) && t.inner[0] == 0 && t.ptr == 0 && (t.base == TY_CHAR || t.base == TY_UCHAR);
}

/* Checks the values in the { } of `var`'s array, or a row of it, of type t.
 * A row needs { } of its own, as in {{1, 2}, {3, 4}}, or a string if it holds
 * chars. Values left out are zero, as in C. */
static int array_values(Sema *s, const Node *var, Type t, Node *list) {
	Type element = pointee(decay(t));
	int count = 0;
	for (Node **v = &list->left; *v != NULL; v = &(*v)->next) {
		if (++count > t.len) return error(*v, "too many values for '%s'", var->tok->text);
		if (!is_array(element)) {
			if ((*v)->kind == NODE_INIT_LIST) return error(*v, "a single value takes no { }");
			if (value(s, *v)) return -1;
			if (!assignable(element, (*v)->type, *v)) return error(*v, "wrong type in initializer");
			if (convert(v, element)) return -1;
			if (var->sym->global && !known_before_running(*v, element)) {
				return error(*v, "a global initializer must be constant");
			}
		} else if (holds_chars(element) && (*v)->kind == NODE_STR) {
			/* a string may drop its final zero to fit exactly */
			if ((*v)->tok->value > element.len) return error(*v, "string too long for a row of '%s'", var->tok->text);
		} else if ((*v)->kind != NODE_INIT_LIST) {
			return error(*v, "each row of '%s' needs { } of its own, as in {{1, 2}, {3, 4}}", var->tok->text);
		} else if (array_values(s, var, element, *v)) {
			return -1;
		}
	}
	return 0;
}

static int variable(Sema *s, Node *n) {
	Type type = n->type;
	Node *init = n->left;
	bool from_string = init && init->kind == NODE_STR && holds_chars(type);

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
		/* a string may drop its final zero to fit exactly. (array_values
		 * counts the values in { }, to say first if a row lacks its { }.) */
		if (from_string && count > type.len + 1) return error(n, "too many values for '%s'", n->tok->text);
	}
	if (type_size(type) > 1 << 20) return error(n, "'%s' is too large", n->tok->text);
	if (declare_variable(s, n, type)) return -1;

	if (!n->sym->global) {
		s->func->frame_bytes += (type_size(type) + 3) & ~3; /* keep words aligned */
		n->sym->offset = -s->func->frame_bytes;
	}
	if (init == NULL || from_string) return 0;

	if (is_array(type)) return array_values(s, n, type, init);
	if (init->kind == NODE_INIT_LIST) return error(n, "'%s' is not an array", n->tok->text);
	if (value(s, init)) return -1;
	if (!assignable(type, init->type, init)) return error(n, "wrong type in initializer of '%s'", n->tok->text);
	if (convert(&n->left, type)) return -1;
	init = n->left;
	if (n->sym->global && init->kind != NODE_STR && !known_before_running(init, type)) {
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
		bool returns_nothing = is_void(ret);
		if (n->left == NULL) {
			return returns_nothing ? 0 : error(n, "'%s' must return a value", s->func->name);
		}
		if (returns_nothing) return error(n, "void function '%s' cannot return a value", s->func->name);
		if (value(s, n->left)) return -1;
		if (!assignable(ret, n->left->type, n->left)) return error(n, "wrong return type");
		return convert(&n->left, ret);
	}
	default:
		return error(n, "unexpected statement");
	}
}

/* ---------- functions ---------- */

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
	int offset = 8; /* above the saved frame pointer and lr */
	for (Node *a = n->left; a != NULL; a = a->next, i++) {
		if (a->tok == NULL) {
			error(n, "parameter %d of '%s' needs a name", i + 1, name);
			goto out;
		}
		if (declare_variable(s, a, a->type)) goto out;
		a->sym->global = false;
		a->sym->offset = offset;
		offset += (type_size(a->type) + 3) & ~3;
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
	f->params[0] = basic(TY_INT);
	return 0;
}

int analyze(Node *program, Symbol **symbols) {
	Sema s = {0};
	int result = -1;
	*symbols = NULL;
	if (symtab_init(&s.table)) return -1;
	if (declare_builtin(&s, "__in", basic(TY_INT), 0)) goto out;
	if (declare_builtin(&s, "__out", basic(TY_VOID), 1)) goto out;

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
