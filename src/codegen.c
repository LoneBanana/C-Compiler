/* Turns the checked tree into ARM-style assembly.
 *
 * Every expression leaves its value in r0. To combine two values, the left one
 * waits on the stack while the right one is computed.
 *
 * A stack frame, addressed from r11 (the frame pointer), in words:
 *     r11+2..   arguments
 *     r11+1     saved lr
 *     r11+0     saved r11
 *     r11-1..   locals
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
	const Symbol *func;
	int failed;
} Gen;

#define INS(...)   (fprintf(g->out, "\t" __VA_ARGS__), fputc('\n', g->out))
#define LABEL(n)   fprintf(g->out, ".L%d:\n", (n))

static int new_label(Gen *g) { return ++g->label; }

static bool is_op(const Node *n, const char *op) { return strcmp(n->tok->text, op) == 0; }

static bool is_unsigned(Type t) {
	return t.ptr > 0 || t.len >= 0 || t.base == TY_UINT;
}

/* Cuts r<reg> down to the size of the type it is about to be stored in. */
static void truncate_to(Gen *g, Type t, int reg) {
	if (t.ptr > 0 || t.len >= 0) return;
	if (t.base == TY_CHAR) INS("sxtb r%d, r%d", reg, reg);
	if (t.base == TY_UCHAR) INS("uxtb r%d, r%d", reg, reg);
}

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
		INS("pop {r1}");
		INS("add r0, r1, r0");
	} else { /* *p */
		expr(g, n->left);
	}
}

static void set_if(Gen *g, const char *cond) {
	INS("mov r0, #0");
	INS("mov%s r0, #1", cond);
}

/* r0 = r0 op r1 */
static void arithmetic(Gen *g, const char *op, bool uns) {
	if (!strcmp(op, "+")) INS("add r0, r0, r1");
	else if (!strcmp(op, "-")) INS("sub r0, r0, r1");
	else if (!strcmp(op, "*")) INS("mul r0, r0, r1");
	else if (!strcmp(op, "/")) INS("%s r0, r0, r1", uns ? "udiv" : "sdiv");
	else if (!strcmp(op, "%")) { /* a - (a / b) * b */
		INS("%s r2, r0, r1", uns ? "udiv" : "sdiv");
		INS("mul r2, r2, r1");
		INS("sub r0, r0, r2");
	}
	else if (!strcmp(op, "&")) INS("and r0, r0, r1");
	else if (!strcmp(op, "|")) INS("orr r0, r0, r1");
	else if (!strcmp(op, "^")) INS("eor r0, r0, r1");
	else if (!strcmp(op, "<<")) INS("lsl r0, r0, r1");
	else if (!strcmp(op, ">>")) INS("%s r0, r0, r1", uns ? "lsr" : "asr");
	else {
		const char *cond = !strcmp(op, "==") ? "eq" : !strcmp(op, "!=") ? "ne"
		    : !strcmp(op, "<")  ? (uns ? "lo" : "lt") : !strcmp(op, ">")  ? (uns ? "hi" : "gt")
		    : !strcmp(op, "<=") ? (uns ? "ls" : "le") : (uns ? "hs" : "ge");
		INS("cmp r0, r1");
		set_if(g, cond);
	}
}

/* Signedness of `a op b`: shifts only care about the left side. */
static bool unsigned_op(const char *op, Type a, Type b) {
	if (!strcmp(op, ">>") || !strcmp(op, "<<")) return is_unsigned(a);
	return is_unsigned(a) || is_unsigned(b);
}

/* Jumps to `target` if the value of n is zero. */
static void jump_if_zero(Gen *g, const Node *n, int target) {
	expr(g, n);
	INS("cmp r0, #0");
	INS("beq .L%d", target);
}

/* Pushes the arguments last-first, so the first ends up nearest the top. */
static void push_args(Gen *g, const Node *arg, const Symbol *f, int i) {
	if (arg == NULL) return;
	push_args(g, arg->next, f, i + 1);
	expr(g, arg);
	truncate_to(g, f->params[i], 0);
	INS("push {r0}");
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
	push_args(g, n->left, f, 0);
	INS("bl %s", f->name);
	if (f->n_params > 0) INS("add sp, sp, #%d", f->n_params);
}

/* ++x, --x, x++ and x-- */
static void step_by_one(Gen *g, const Node *n, bool postfix) {
	address(g, n->left);
	INS("ldr r1, [r0]");
	INS("%s r2, r1, #1", is_op(n, "++") ? "add" : "sub");
	truncate_to(g, n->left->type, 2);
	INS("str r2, [r0]");
	INS("mov r0, r%d", postfix ? 1 : 2);
}

static void expr(Gen *g, const Node *n) {
	switch (n->kind) {
	case NODE_NUM:
		INS("mov r0, #%ld", n->tok->value);
		break;
	case NODE_STR:
		INS("ldr r0, =.Lstr%d", add_string(g, n));
		break;
	case NODE_NAME:
		address(g, n);
		if (n->type.len < 0) INS("ldr r0, [r0]"); /* an array is its address */
		break;
	case NODE_INDEX:
		address(g, n);
		INS("ldr r0, [r0]");
		break;
	case NODE_CALL:
		call(g, n);
		break;
	case NODE_CAST:
		expr(g, n->left);
		truncate_to(g, n->type, 0);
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
			if (is_op(n, "-")) INS("rsb r0, r0, #0");
			else if (is_op(n, "~")) INS("mvn r0, r0");
			else if (is_op(n, "*")) INS("ldr r0, [r0]");
			else if (is_op(n, "!")) {
				INS("cmp r0, #0");
				set_if(g, "eq");
			}
		}
		break;
	case NODE_BINARY:
		if (is_op(n, "&&") || is_op(n, "||")) { /* stop as soon as it is decided */
			bool and = is_op(n, "&&");
			int decided = new_label(g), end = new_label(g);
			const Node *sides[] = { n->left, n->right };
			for (int k = 0; k < 2; k++) {
				expr(g, sides[k]);
				INS("cmp r0, #0");
				INS("%s .L%d", and ? "beq" : "bne", decided);
			}
			INS("mov r0, #%d", and ? 1 : 0);
			INS("b .L%d", end);
			LABEL(decided);
			INS("mov r0, #%d", and ? 0 : 1);
			LABEL(end);
		} else {
			expr(g, n->left);
			INS("push {r0}");
			expr(g, n->right);
			INS("mov r1, r0");
			INS("pop {r0}");
			arithmetic(g, n->tok->text, unsigned_op(n->tok->text, n->left->type, n->right->type));
		}
		break;
	case NODE_ASSIGN:
		address(g, n->left);
		INS("push {r0}");
		expr(g, n->right);
		if (is_op(n, "=")) {
			truncate_to(g, n->type, 0);
			INS("pop {r1}");
			INS("str r0, [r1]");
		} else {
			char op[3] = {0};
			memcpy(op, n->tok->text, strlen(n->tok->text) - 1);
			INS("mov r1, r0");
			INS("pop {r3}");
			INS("ldr r0, [r3]");
			arithmetic(g, op, unsigned_op(op, n->left->type, n->right->type));
			truncate_to(g, n->type, 0);
			INS("str r0, [r3]");
		}
		break;
	case NODE_COND: {
		int other = new_label(g), end = new_label(g);
		jump_if_zero(g, n->left, other);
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

static void store_local(Gen *g, int offset) {
	INS("str r0, [r11, #%d]", offset);
}

static void local_variable(Gen *g, const Node *n) {
	const Node *init = n->left;
	if (init == NULL) return;
	if (n->type.len < 0) {
		expr(g, init);
		truncate_to(g, n->type, 0);
		store_local(g, n->sym->offset);
		return;
	}
	/* arrays: write the given values, then zeros */
	int i = 0;
	if (init->kind == NODE_STR) {
		for (; i < n->type.len && i < init->tok->value; i++) {
			INS("mov r0, #%d", (signed char) init->tok->text[i]);
			truncate_to(g, (Type) { n->type.base, 0, -1 }, 0);
			store_local(g, n->sym->offset + i);
		}
	} else {
		for (const Node *v = init->left; v != NULL; v = v->next, i++) {
			expr(g, v);
			truncate_to(g, (Type) { n->type.base, n->type.ptr, -1 }, 0);
			store_local(g, n->sym->offset + i);
		}
	}
	if (i < n->type.len) INS("mov r0, #0");
	for (; i < n->type.len; i++) store_local(g, n->sym->offset + i);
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
		int top = new_label(g), test = new_label(g), end = new_label(g);
		LABEL(top);
		loop_body(g, n->right, end, test);
		LABEL(test);
		expr(g, n->left);
		INS("cmp r0, #0");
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
		if (n->left) {
			expr(g, n->left);
			truncate_to(g, g->func->type, 0);
		}
		epilogue(g);
		break;
	default:
		g->failed = 1;
	}
}

static void function(Gen *g, const Node *n) {
	g->func = n->sym;
	fprintf(g->out, "\n%s:\n", n->sym->name);
	INS("push {r11, lr}");
	INS("mov r11, sp");
	if (n->sym->frame_words > 0) INS("sub sp, sp, #%d", n->sym->frame_words);
	statement(g, n->right);
	if (strcmp(n->sym->name, "main") == 0) INS("mov r0, #0");
	epilogue(g);
}

/* Writes `count` words as .word lines. */
static void words(Gen *g, const long *values, int count) {
	for (int i = 0; i < count; i++) {
		if (i % 8 == 0) fprintf(g->out, "%s\t.word %ld", i ? "\n" : "", values[i]);
		else fprintf(g->out, ", %ld", values[i]);
	}
	fputc('\n', g->out);
}

static void global_variable(Gen *g, const Node *n) {
	const Node *init = n->left;
	int size = n->type.len < 0 ? 1 : n->type.len;
	fprintf(g->out, "%s:\n", n->sym->name);

	if (init == NULL) {
		INS(".space %d", size);
		return;
	}
	if (n->type.len < 0 && init->kind == NODE_STR) { /* char *s = "..." */
		INS(".word .Lstr%d", add_string(g, init));
		return;
	}
	long *values = calloc(size, sizeof *values);
	if (values == NULL) {
		g->failed = 1;
		return;
	}
	if (n->type.len < 0) {
		const_value(init, &values[0]);
	} else if (init->kind == NODE_STR) {
		for (int i = 0; i < size && i < init->tok->value; i++) values[i] = (unsigned char) init->tok->text[i];
	} else {
		int i = 0;
		for (const Node *v = init->left; v != NULL; v = v->next) const_value(v, &values[i++]);
	}
	if (n->type.ptr == 0) {
		for (int i = 0; i < size; i++) {
			if (n->type.base == TY_CHAR) values[i] = (signed char) values[i];
			if (n->type.base == TY_UCHAR) values[i] = (unsigned char) values[i];
		}
	}
	words(g, values, size);
	free(values);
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
		fprintf(out, ".Lstr%d:\n\t.word ", k);
		for (int i = 0; i < t->value; i++) fprintf(out, "%d, ", (signed char) t->text[i]);
		fprintf(out, "0\n");
	}

	free(g->strings);
	return g->failed || ferror(out) ? -1 : 0;
}
