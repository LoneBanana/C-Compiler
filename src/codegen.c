/* Turns the checked tree into ARM-style assembly.
 *
 * Every expression leaves its value in r0, or in r1:r0 if it is 64 bits wide
 * (r0 holds the low half). To combine two values, the left one waits on the
 * stack while the right one is computed; then they are in r0(:r1) and r2(:r3).
 *
 * Work that 32-bit instructions cannot do is named after its type, such as
 * add.i64 or mul.f64. Those take their operands from exactly those registers,
 * so the hardware needs only one unit of each kind.
 *
 * sema has already put a NODE_CAST wherever a value changes type.
 *
 * A stack frame, addressed from r11 (the frame pointer), in bytes:
 *     r11+8..   arguments
 *     r11+4     saved lr
 *     r11+0     saved r11
 *     r11-..    locals
 */
#include <stdlib.h>
#include <string.h>
#include "codegen.h"

typedef struct {
	FILE *out;
	int label;              /* last label number used */
	int break_label;
	int continue_label;
	const Node **strings;   /* string literals, written out at the end */
	int n_strings, cap_strings;
	int failed;
} Gen;

#define INS(...)   (fprintf(g->out, "\t" __VA_ARGS__), fputc('\n', g->out))
#define LABEL(n)   fprintf(g->out, ".L%d:\n", (n))

static int new_label(Gen *g) { return ++g->label; }

static bool is_op(const Node *n, const char *op) { return strcmp(n->tok->text, op) == 0; }

/* The type a node's value has once it is in registers. */
static Type value_type(const Node *n) {
	return decay(n->type);
}

static bool is_wide(Type t) {
	return type_class(t) == CLASS_INT64 || type_class(t) == CLASS_DOUBLE;
}

/* The name of a type in instructions such as add.f64. */
static const char *suffix(Type t) {
	switch (type_class(t)) {
	case CLASS_FLOAT:  return "f32";
	case CLASS_DOUBLE: return "f64";
	case CLASS_INT64:  return is_unsigned_type(t) ? "u64" : "i64";
	default:           return is_unsigned_type(t) ? "u32" : "i32";
	}
}

/* log2 of size if it is a power of two, or -1. */
static int power_of_two(int size) {
	for (int k = 0; k < 31; k++) {
		if (size == 1 << k) return k;
	}
	return -1;
}

/* Turns the count of elements in `reg` into a count of bytes. An element of
 * a 2D array is a whole row, such as 20 doubles: 160 bytes, which no shift
 * gives. (Our hardware multiplies by a constant in one step; ARM would need
 * the size in a register first.) */
static void to_bytes(Gen *g, const char *reg, int size) {
	int shift = power_of_two(size);
	if (shift > 0) INS("lsl %s, %s, #%d", reg, reg, shift);
	else if (shift < 0) INS("mul %s, %s, #%d", reg, reg, size);
}

/* The reverse, for the distance between two pointers: always a whole number
 * of elements, so the division is exact. */
static void to_elements(Gen *g, const char *reg, int size) {
	int shift = power_of_two(size);
	if (shift > 0) INS("asr %s, %s, #%d", reg, reg, shift);
	else if (shift < 0) INS("sdiv %s, %s, #%d", reg, reg, size);
}

/* What an array is made of, under all its dimensions: double for
 * double[4][5]. Any other type is itself. */
static Type single(Type t) {
	while (is_array(t)) t = pointee(decay(t));
	return t;
}

/* ---------- moving values about ---------- */

static void push_value(Gen *g, Type t) {
	if (is_wide(t)) INS("push {r0, r1}");
	else INS("push {r0}");
}

static void pop_value(Gen *g, Type t) {
	if (is_wide(t)) INS("pop {r0, r1}");
	else INS("pop {r0}");
}

/* Moves the value just computed out of the way, to r2(:r3). */
static void to_second(Gen *g, Type t) {
	INS("mov r2, r0");
	if (is_wide(t)) INS("mov r3, r1");
}

/* Reads a value of type t from the address in r0. */
static void load(Gen *g, Type t) {
	switch (type_size(t)) {
	case 1: INS("%s r0, [r0]", is_unsigned_type(t) ? "ldrb" : "ldrsb"); break;
	case 2: INS("%s r0, [r0]", is_unsigned_type(t) ? "ldrh" : "ldrsh"); break;
	case 8:
		INS("ldr r1, [r0, #4]"); /* first, while r0 is still the address */
		INS("ldr r0, [r0]");
		break;
	default: INS("ldr r0, [r0]");
	}
}

/* Writes r0(:r1) as a value of type t to the address base + offset. */
static void store(Gen *g, Type t, const char *base, int offset) {
	const char *op = type_size(t) == 1 ? "strb" : type_size(t) == 2 ? "strh" : "str";
	INS("%s r0, [%s, #%d]", op, base, offset);
	if (type_size(t) == 8) INS("str r1, [%s, #%d]", base, offset + 4);
}

/* Cuts r0 down to a char or short and extends it to 32 bits again. */
static void narrow(Gen *g, Type t) {
	if (type_size(t) == 1) INS("%s r0, r0", is_unsigned_type(t) ? "uxtb" : "sxtb");
	if (type_size(t) == 2) INS("%s r0, r0", is_unsigned_type(t) ? "uxth" : "sxth");
}

/* Changes the value in r0(:r1) from one type to another. */
static void convert(Gen *g, Type from, Type to) {
	if (is_void(to)) return;
	Class a = type_class(from), b = type_class(to);
	bool floats = a == CLASS_FLOAT || a == CLASS_DOUBLE || b == CLASS_FLOAT || b == CLASS_DOUBLE;

	if (floats) {
		if (a == b) return;
		INS("cvt.%s.%s", suffix(to), suffix(from));
	} else if (b == CLASS_INT64 && a != CLASS_INT64) {
		if (is_unsigned_type(from)) INS("mov r1, #0");
		else INS("asr r1, r0, #31"); /* copies of the sign bit */
		return;
	}
	if (b == CLASS_INT32) narrow(g, to);
}

/* Sets the flags so that "beq" means the value of type t is zero. */
static void test(Gen *g, Type t) {
	switch (type_class(t)) {
	case CLASS_INT64:
		INS("orr r0, r0, r1");
		break;
	case CLASS_FLOAT:
		INS("lsl r0, r0, #1"); /* drop the sign: -0.0 is zero too */
		break;
	case CLASS_DOUBLE:
		INS("lsl r1, r1, #1");
		INS("orr r0, r0, r1");
		break;
	default:
		break;
	}
	INS("cmp r0, #0");
}

static void set_if(Gen *g, const char *cond) {
	INS("mov r0, #0");
	INS("mov%s r0, #1", cond);
}

/* r0 = r0 op r2, in the type t (r1:r0 and r3:r2 if t is wide). */
static void arithmetic(Gen *g, const char *op, Type t) {
	Class class = type_class(t);
	bool uns = class == CLASS_INT32 || class == CLASS_INT64 ? is_unsigned_type(t) : false;
	bool floating = class == CLASS_FLOAT || class == CLASS_DOUBLE;

	const char *word = !strcmp(op, "+") ? "add" : !strcmp(op, "-") ? "sub" : !strcmp(op, "*") ? "mul"
	    : !strcmp(op, "&") ? "and" : !strcmp(op, "|") ? "orr" : !strcmp(op, "^") ? "eor"
	    : !strcmp(op, "<<") ? "lsl" : !strcmp(op, ">>") ? (uns ? "lsr" : "asr") : NULL;
	if (!strcmp(op, "/")) word = floating ? "div" : uns ? "udiv" : "sdiv";

	if (word != NULL) {
		if (class == CLASS_INT32) INS("%s r0, r0, r2", word);
		else INS("%s.%s", word, floating ? suffix(t) : "i64");
	} else if (!strcmp(op, "%")) {
		if (class == CLASS_INT64) {
			INS("%s.i64", uns ? "urem" : "srem");
		} else { /* a - (a / b) * b */
			INS("%s r3, r0, r2", uns ? "udiv" : "sdiv");
			INS("mul r3, r3, r2");
			INS("sub r0, r0, r3");
		}
	} else { /* a comparison */
		const char *cond = !strcmp(op, "==") ? "eq" : !strcmp(op, "!=") ? "ne"
		    : !strcmp(op, "<")  ? (floating ? "mi" : uns ? "lo" : "lt")
		    : !strcmp(op, "<=") ? (floating || uns ? "ls" : "le")
		    : !strcmp(op, ">")  ? (uns ? "hi" : "gt") : (uns ? "hs" : "ge");
		if (class == CLASS_INT32) INS("cmp r0, r2");
		else INS("cmp.%s", floating ? suffix(t) : "i64");
		set_if(g, cond);
	}
}

/* ---------- expressions ---------- */

static int add_string(Gen *g, const Node *n) {
	if (g->n_strings == g->cap_strings) {
		int cap = g->cap_strings ? g->cap_strings * 2 : 8;
		const Node **tmp = realloc(g->strings, cap * sizeof *tmp);
		if (tmp == NULL) {
			g->failed = 1;
			return 0;
		}
		g->strings = tmp;
		g->cap_strings = cap;
	}
	g->strings[g->n_strings] = n;
	return g->n_strings++;
}

static void expr(Gen *g, const Node *n);

/* Leaves the address of a variable or element in r0. */
static void address(Gen *g, const Node *n) {
	if (n->kind == NODE_NAME) {
		if (n->sym->global) INS("ldr r0, =%s", n->sym->name);
		else INS("add r0, r11, #%d", n->sym->offset);
	} else if (n->kind == NODE_INDEX) {
		expr(g, n->left);
		INS("push {r0}");
		expr(g, n->right);
		to_bytes(g, "r0", element_size(value_type(n->left)));
		INS("pop {r1}");
		INS("add r0, r1, r0");
	} else { /* *p */
		expr(g, n->left);
	}
}

/* Pushes the arguments last-first, so the first ends up nearest the top. */
static void push_args(Gen *g, const Node *arg) {
	if (arg == NULL) return;
	push_args(g, arg->next);
	expr(g, arg);
	push_value(g, value_type(arg));
}

static void call(Gen *g, const Node *n) {
	const Symbol *f = n->sym;
	if (f->kind == SYM_BUILTIN) {
		if (!strcmp(f->name, "__in")) {
			INS("in r0");
		} else {
			expr(g, n->left);
			INS("out r0");
		}
		return;
	}
	push_args(g, n->left);
	INS("bl %s", f->name);
	int bytes = 0;
	for (int i = 0; i < f->n_params; i++) bytes += (type_size(f->params[i]) + 3) & ~3;
	if (bytes > 0) INS("add sp, sp, #%d", bytes);
}

/* Loads the number "one step" into r2(:r3) for ++ and --. */
static void one(Gen *g, Type t) {
	switch (type_class(t)) {
	case CLASS_FLOAT:
		INS("mov r2, #0x3f800000"); /* 1.0f */
		break;
	case CLASS_DOUBLE:
		INS("mov r2, #0");
		INS("mov r3, #0x3ff00000"); /* 1.0 */
		break;
	case CLASS_INT64:
		INS("mov r2, #1");
		INS("mov r3, #0");
		break;
	default:
		INS("mov r2, #%d", is_pointer(t) ? element_size(t) : 1);
	}
}

/* ++x, --x, x++ and x--. r6 keeps the address. */
static void step_by_one(Gen *g, const Node *n, bool postfix) {
	Type t = value_type(n->left), in = n->operand;
	address(g, n->left);
	INS("mov r6, r0");
	load(g, t);
	if (postfix) push_value(g, t);
	convert(g, t, in);
	one(g, in);
	arithmetic(g, is_op(n, "++") ? "+" : "-", in);
	convert(g, in, t);
	store(g, t, "r6", 0);
	if (postfix) pop_value(g, t);
}

static void number(Gen *g, const Node *n) {
	Type t = n->type;
	unsigned long long bits = (unsigned long long) n->tok->value;
	if (type_class(t) == CLASS_FLOAT) {
		float f = (float) n->tok->real;
		unsigned raw;
		memcpy(&raw, &f, sizeof raw);
		bits = raw;
	} else if (type_class(t) == CLASS_DOUBLE) {
		memcpy(&bits, &n->tok->real, sizeof bits);
	}
	INS("mov r0, #%llu", bits & 0xffffffffULL);
	if (is_wide(t)) INS("mov r1, #%llu", bits >> 32);
}

static void binary(Gen *g, const Node *n) {
	const char *op = n->tok->text;
	Type a = value_type(n->left), b = value_type(n->right);

	if (is_op(n, "&&") || is_op(n, "||")) { /* stop as soon as it is decided */
		bool and = is_op(n, "&&");
		int decided = new_label(g), end = new_label(g);
		const Node *sides[] = { n->left, n->right };
		for (int k = 0; k < 2; k++) {
			expr(g, sides[k]);
			test(g, value_type(sides[k]));
			INS("%s .L%d", and ? "beq" : "bne", decided);
		}
		INS("mov r0, #%d", and ? 1 : 0);
		INS("b .L%d", end);
		LABEL(decided);
		INS("mov r0, #%d", and ? 0 : 1);
		LABEL(end);
		return;
	}

	expr(g, n->left);
	push_value(g, a);
	expr(g, n->right);
	to_second(g, b);
	pop_value(g, a);

	if (is_pointer(n->operand) && (is_op(n, "+") || is_op(n, "-"))) {
		int size = element_size(n->operand);
		if (is_pointer(a) && is_pointer(b)) { /* how many elements apart */
			INS("sub r0, r0, r2");
			to_elements(g, "r0", size);
			return;
		}
		to_bytes(g, is_pointer(a) ? "r2" : "r0", size);
	}
	arithmetic(g, op, n->operand);
}

static void assign(Gen *g, const Node *n) {
	Type t = value_type(n->left);
	address(g, n->left);
	INS("push {r0}");
	expr(g, n->right);
	if (is_op(n, "=")) {
		INS("pop {r6}");
		store(g, t, "r6", 0);
		return;
	}
	char op[3] = {0};
	memcpy(op, n->tok->text, strlen(n->tok->text) - 1);
	to_second(g, value_type(n->right));
	if (is_pointer(t)) to_bytes(g, "r2", element_size(t));
	INS("pop {r6}");
	INS("mov r0, r6");
	load(g, t);
	convert(g, t, n->operand); /* leaves r2 and r3 alone */
	arithmetic(g, op, n->operand);
	convert(g, n->operand, t);
	store(g, t, "r6", 0);
}

static void expr(Gen *g, const Node *n) {
	switch (n->kind) {
	case NODE_NUM:
		number(g, n);
		break;
	case NODE_STR:
		INS("ldr r0, =.Lstr%d", add_string(g, n));
		break;
	case NODE_NAME:
		address(g, n);
		if (!is_array(n->type)) load(g, n->type); /* an array is its address */
		break;
	case NODE_INDEX:
		address(g, n);
		if (!is_array(n->type)) load(g, n->type); /* a row of a 2D array is its address */
		break;
	case NODE_CALL:
		call(g, n);
		break;
	case NODE_CAST:
		expr(g, n->left);
		convert(g, value_type(n->left), n->type);
		break;
	case NODE_POSTFIX:
		step_by_one(g, n, true);
		break;
	case NODE_UNARY:
		if (is_op(n, "++") || is_op(n, "--")) {
			step_by_one(g, n, false);
		} else if (is_op(n, "&")) {
			address(g, n->left);
		} else {
			expr(g, n->left);
			Type t = value_type(n->left);
			Class class = type_class(t);
			if (is_op(n, "-")) {
				if (class == CLASS_FLOAT) {
					INS("eor r0, r0, #0x80000000"); /* flip the sign bit */
				} else if (class == CLASS_DOUBLE) {
					INS("eor r1, r1, #0x80000000");
				} else if (class == CLASS_INT64) {
					to_second(g, t);
					INS("mov r0, #0");
					INS("mov r1, #0");
					INS("sub.i64");
				} else {
					INS("rsb r0, r0, #0");
				}
			} else if (is_op(n, "~")) {
				INS("mvn r0, r0");
				if (class == CLASS_INT64) INS("mvn r1, r1");
			} else if (is_op(n, "*")) {
				if (!is_array(n->type)) load(g, n->type); /* *p of a row pointer is a row */
			} else if (is_op(n, "!")) {
				test(g, t);
				set_if(g, "eq");
			}
		}
		break;
	case NODE_BINARY:
		binary(g, n);
		break;
	case NODE_ASSIGN:
		assign(g, n);
		break;
	case NODE_COND: {
		int other = new_label(g), end = new_label(g);
		expr(g, n->left);
		test(g, value_type(n->left));
		INS("beq .L%d", other);
		expr(g, n->right);
		INS("b .L%d", end);
		LABEL(other);
		expr(g, n->extra);
		LABEL(end);
		break;
	}
	default:
		g->failed = 1;
	}
}

/* ---------- statements ---------- */

/* Jumps to `target` if the value of n is zero. */
static void jump_if_zero(Gen *g, const Node *n, int target) {
	expr(g, n);
	test(g, value_type(n));
	INS("beq .L%d", target);
}

/* Writes the initializer of a local array, or of a row of one, of type t,
 * which starts at r11 + offset: the values given, then zeros for the rest. */
static void local_array(Gen *g, Type t, const Node *init, int offset) {
	Type element = pointee(decay(t));
	int size = type_size(element);
	int i = 0;
	if (init->kind == NODE_STR) {
		for (; i < t.len && i < init->tok->value; i++) {
			INS("mov r0, #%d", (unsigned char) init->tok->text[i]);
			store(g, element, "r11", offset + i);
		}
	} else {
		for (const Node *v = init->left; v != NULL; v = v->next, i++) {
			if (is_array(element)) {
				local_array(g, element, v, offset + i * size);
			} else {
				expr(g, v);
				store(g, element, "r11", offset + i * size);
			}
		}
	}
	/* the zeros, one store per value: rows left out are all zeros */
	Type one = single(t);
	int zeros = (t.len - i) * size / type_size(one);
	if (zeros > 0) {
		INS("mov r0, #0");
		if (type_size(one) == 8) INS("mov r1, #0");
	}
	for (int k = 0; k < zeros; k++) store(g, one, "r11", offset + i * size + k * type_size(one));
}

static void local_variable(Gen *g, const Node *n) {
	const Node *init = n->left;
	if (init == NULL) return;
	if (is_array(n->type)) {
		local_array(g, n->type, init, n->sym->offset);
		return;
	}
	expr(g, init);
	store(g, n->type, "r11", n->sym->offset);
}

static void epilogue(Gen *g) {
	INS("mov sp, r11");
	INS("pop {r11, lr}");
	INS("bx lr");
}

static void statement(Gen *g, const Node *n);

static void loop_body(Gen *g, const Node *body, int brk, int cont) {
	int old_break = g->break_label, old_continue = g->continue_label;
	g->break_label = brk;
	g->continue_label = cont;
	statement(g, body);
	g->break_label = old_break;
	g->continue_label = old_continue;
}

static void statement(Gen *g, const Node *n) {
	switch (n->kind) {
	case NODE_EXPR:
		expr(g, n->left);
		break;
	case NODE_DECLS:
		for (const Node *v = n->left; v != NULL; v = v->next) local_variable(g, v);
		break;
	case NODE_BLOCK:
		for (const Node *c = n->left; c != NULL; c = c->next) statement(g, c);
		break;
	case NODE_IF: {
		int other = new_label(g), end = new_label(g);
		jump_if_zero(g, n->left, other);
		statement(g, n->right);
		if (n->extra) INS("b .L%d", end);
		LABEL(other);
		if (n->extra) {
			statement(g, n->extra);
			LABEL(end);
		}
		break;
	}
	case NODE_WHILE: {
		int top = new_label(g), end = new_label(g);
		LABEL(top);
		jump_if_zero(g, n->left, end);
		loop_body(g, n->right, end, top);
		INS("b .L%d", top);
		LABEL(end);
		break;
	}
	case NODE_DO: {
		int top = new_label(g), check = new_label(g), end = new_label(g);
		LABEL(top);
		loop_body(g, n->right, end, check);
		LABEL(check);
		expr(g, n->left);
		test(g, value_type(n->left));
		INS("bne .L%d", top);
		LABEL(end);
		break;
	}
	case NODE_FOR: {
		int top = new_label(g), next = new_label(g), end = new_label(g);
		if (n->extra) statement(g, n->extra);
		LABEL(top);
		if (n->left) jump_if_zero(g, n->left, end);
		loop_body(g, n->right, end, next);
		LABEL(next);
		if (n->step) expr(g, n->step);
		INS("b .L%d", top);
		LABEL(end);
		break;
	}
	case NODE_BREAK:
		INS("b .L%d", g->break_label);
		break;
	case NODE_CONTINUE:
		INS("b .L%d", g->continue_label);
		break;
	case NODE_RETURN:
		if (n->left) expr(g, n->left);
		epilogue(g);
		break;
	default:
		g->failed = 1;
	}
}

static void function(Gen *g, const Node *n) {
	fprintf(g->out, "\n%s:\n", n->sym->name);
	INS("push {r11, lr}");
	INS("mov r11, sp");
	int frame = (n->sym->frame_bytes + 7) & ~7;
	if (frame > 0) INS("sub sp, sp, #%d", frame);
	statement(g, n->right);
	if (strcmp(n->sym->name, "main") == 0) INS("mov r0, #0");
	epilogue(g);
}

/* ---------- global data ---------- */

/* Writes one value of `size` bytes. */
static void datum(Gen *g, unsigned long long bits, int size) {
	if (size == 1) INS(".byte %llu", bits & 0xff);
	else if (size == 2) INS(".short %llu", bits & 0xffff);
	else INS(".word %llu", bits & 0xffffffffULL);
	if (size == 8) INS(".word %llu", bits >> 32);
}

/* The bits a constant of type t is stored as. */
static unsigned long long constant_bits(const Node *n, Type t) {
	Const c = {0};
	const_value(n, &c);
	unsigned long long bits = (unsigned long long) c.i;
	if (type_class(t) == CLASS_FLOAT) {
		float f = (float) c.f;
		unsigned raw;
		memcpy(&raw, &f, sizeof raw);
		bits = raw;
	} else if (type_class(t) == CLASS_DOUBLE) {
		memcpy(&bits, &c.f, sizeof bits);
	}
	return bits;
}

/* A pointer set to an address. Where the global ends up is not known yet, so
 * the data names it and the assembler fills in the number. Returns false if n
 * is not such an address. */
static bool address_datum(Gen *g, const Node *n, Type t) {
	const Symbol *sym;
	long long offset;
	if (!is_pointer(t) || !address_value(n, &sym, &offset)) return false;
	if (offset != 0) INS(".word %s%+lld", sym->name, offset);
	else INS(".word %s", sym->name);
	return true;
}

/* Writes the data of a global array, or of a row of one, of type t: the
 * values given, then zeros for the rest. */
static void global_array(Gen *g, Type t, const Node *init) {
	Type element = pointee(decay(t));
	int size = type_size(element);
	int i = 0;
	if (init->kind == NODE_STR) {
		for (; i < t.len && i < init->tok->value; i++) datum(g, (unsigned char) init->tok->text[i], 1);
	} else {
		for (const Node *v = init->left; v != NULL; v = v->next, i++) {
			if (is_array(element)) global_array(g, element, v);
			else if (!address_datum(g, v, element)) datum(g, constant_bits(v, element), size);
		}
	}
	if (i < t.len) INS(".space %d", (t.len - i) * size);
}

static void global_variable(Gen *g, const Node *n) {
	const Node *init = n->left;
	Type t = n->type;
	INS(".balign %d", type_size(single(t)) == 8 ? 8 : 4);
	fprintf(g->out, "%s:\n", n->sym->name);

	if (init == NULL) INS(".space %d", type_size(t));
	else if (is_array(t)) global_array(g, t, init);
	else if (init->kind == NODE_STR) INS(".word .Lstr%d", add_string(g, init)); /* char *s = "..." */
	else if (!address_datum(g, init, t)) datum(g, constant_bits(init, t), type_size(t));
}

int generate(const Node *program, FILE *out) {
	Gen state = { .out = out };
	Gen *g = &state;

	fprintf(out, "\t.text\n__start:\n");
	INS("bl main");
	INS("halt");
	for (const Node *d = program->left; d != NULL; d = d->next) {
		if (d->kind == NODE_FUNC && d->right != NULL) function(g, d);
	}

	fprintf(out, "\n\t.data\n");
	for (const Node *d = program->left; d != NULL; d = d->next) {
		if (d->kind != NODE_DECLS) continue;
		for (const Node *v = d->left; v != NULL; v = v->next) global_variable(g, v);
	}
	for (int k = 0; k < g->n_strings; k++) {
		const Token *t = g->strings[k]->tok;
		fprintf(out, ".Lstr%d:\n", k);
		for (int i = 0; i < t->value; i++) datum(g, (unsigned char) t->text[i], 1);
		datum(g, 0, 1);
	}

	free(g->strings);
	return g->failed || ferror(out) ? -1 : 0;
}
