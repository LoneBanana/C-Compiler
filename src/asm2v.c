/* Assembly -> Verilog.
 *
 * Each instruction becomes one branch of a case statement and takes one clock.
 * Registers become `reg`s and memory becomes an array of 32-bit words.
 */
#include <ctype.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "asm2v.h"

#define NAME_LEN 128

typedef enum {
	I_MOV, I_MVN, I_ADD, I_SUB, I_RSB, I_MUL, I_SDIV, I_UDIV,
	I_AND, I_ORR, I_EOR, I_LSL, I_LSR, I_ASR, I_SXTB, I_UXTB,
	I_CMP, I_LDR, I_STR, I_PUSH, I_POP, I_B, I_BL, I_BX,
	I_IN, I_OUT, I_HALT, I_NOP
} Opcode;

typedef struct {
	Opcode op;
	int cond;                   /* index into conds[], -1: always */
	int rd, rn;                 /* register numbers */
	int rm;                     /* second operand register, -1: use imm */
	long imm;                   /* immediate, or memory offset */
	char label[NAME_LEN];       /* branch target or =label */
	int line;
	char source[96];            /* the original text, kept as a comment */
} Instr;

typedef struct {
	char name[NAME_LEN];
	bool is_data;
	long value;                 /* instruction index, or memory address */
} Label;

typedef struct {
	long value;
	char label[NAME_LEN];       /* if not empty, use this label's value */
	int line;
} Word;

typedef struct {
	Instr *code;   int n_code, cap_code;
	Label *labels; int n_labels, cap_labels;
	Word *data;    int n_data, cap_data;
	bool in_data;
	int line;
} Asm;

static const struct { const char *name, *verilog; } conds[] = {
	{"eq", "flag_z"},
	{"ne", "!flag_z"},
	{"lt", "(flag_n != flag_v)"},
	{"ge", "(flag_n == flag_v)"},
	{"gt", "(!flag_z && flag_n == flag_v)"},
	{"le", "(flag_z || flag_n != flag_v)"},
	{"lo", "!flag_c"},
	{"hs", "flag_c"},
	{"hi", "(flag_c && !flag_z)"},
	{"ls", "(!flag_c || flag_z)"},
};

static const char *const reg_names[] = {
	"r0", "r1", "r2", "r3", "r4", "r5", "r6", "r7",
	"r8", "r9", "r10", "r11", "r12", "sp", "lr",
};

static int fail(const Asm *a, const char *what, const char *detail) {
	fprintf(stderr, "assembly line %d: error: %s '%s'\n", a->line, what, detail);
	return -1;
}

static void *grow(void *array, int count, int *cap, size_t size) {
	if (count < *cap) return array;
	*cap = *cap ? *cap * 2 : 64;
	void *tmp = realloc(array, *cap * size);
	if (tmp == NULL) {
		fprintf(stderr, "error: out of memory\n");
		exit(1);
	}
	return tmp;
}

/* ---------- reading ---------- */

static char *trim(char *s) {
	while (isspace((unsigned char) *s)) s++;
	char *end = s + strlen(s);
	while (end > s && isspace((unsigned char) end[-1])) *--end = 0;
	return s;
}

static int parse_reg(const char *s) {
	for (int i = 0; i < 15; i++) {
		if (strcmp(s, reg_names[i]) == 0) return i;
	}
	if (strcmp(s, "fp") == 0) return 11;
	if (strcmp(s, "ip") == 0) return 12;
	if (strcmp(s, "r13") == 0) return 13;
	if (strcmp(s, "r14") == 0) return 14;
	return -1;
}

static int parse_number(const char *s, long *out) {
	char *end;
	*out = strtol(s, &end, 0);
	return *s && !*end && *out >= -2147483648L && *out <= 4294967295L ? 0 : -1;
}

/* Splits on commas that are not inside [ ] or { }. Returns the count. */
static int split(char *s, char **parts, int max) {
	int n = 0, depth = 0;
	if (!*s) return 0;
	parts[n++] = s;
	for (; *s; s++) {
		if (*s == '[' || *s == '{') depth++;
		if (*s == ']' || *s == '}') depth--;
		if (*s == ',' && depth == 0) {
			*s = 0;
			if (n == max) return max + 1;
			parts[n++] = s + 1;
		}
	}
	for (int i = 0; i < n; i++) parts[i] = trim(parts[i]);
	return n;
}

static int add_label(Asm *a, const char *name) {
	if (strlen(name) >= NAME_LEN) return fail(a, "label too long", name);
	for (int i = 0; i < a->n_labels; i++) {
		if (a->labels[i].is_data == a->in_data && !strcmp(a->labels[i].name, name)) {
			return fail(a, "label defined twice", name);
		}
	}
	a->labels = grow(a->labels, a->n_labels, &a->cap_labels, sizeof *a->labels);
	Label *l = &a->labels[a->n_labels++];
	strcpy(l->name, name);
	l->is_data = a->in_data;
	l->value = a->in_data ? a->n_data + 1 : a->n_code; /* address 0 is null */
	return 0;
}

static void add_word(Asm *a, long value, const char *label) {
	a->data = grow(a->data, a->n_data, &a->cap_data, sizeof *a->data);
	Word *w = &a->data[a->n_data++];
	w->value = value;
	w->line = a->line;
	snprintf(w->label, NAME_LEN, "%s", label);
}

static int directive(Asm *a, const char *name, char *rest) {
	if (!strcmp(name, ".data")) { a->in_data = true; return 0; }
	if (!strcmp(name, ".text")) { a->in_data = false; return 0; }
	if (!strcmp(name, ".global") || !strcmp(name, ".globl") || !strcmp(name, ".align")) return 0;

	if (!a->in_data) return fail(a, "directive belongs in .data", name);
	long v;
	if (!strcmp(name, ".space")) {
		if (parse_number(rest, &v) || v < 0 || v > 1 << 20) return fail(a, "bad size", rest);
		while (v-- > 0) add_word(a, 0, "");
		return 0;
	}
	if (!strcmp(name, ".word")) {
		while (*rest) {
			char *comma = strchr(rest, ',');
			if (comma) *comma = 0;
			char *item = trim(rest);
			if (!parse_number(item, &v)) add_word(a, v, "");
			else if (*item) add_word(a, 0, item);
			else return fail(a, "empty value in", name);
			rest = comma ? comma + 1 : rest + strlen(rest);
		}
		return 0;
	}
	return fail(a, "unknown directive", name);
}

static Instr *add_instr(Asm *a, Opcode op, const char *source) {
	a->code = grow(a->code, a->n_code, &a->cap_code, sizeof *a->code);
	Instr *in = &a->code[a->n_code++];
	memset(in, 0, sizeof *in);
	in->op = op;
	in->cond = -1;
	in->rm = -1;
	in->line = a->line;
	snprintf(in->source, sizeof in->source, "%s", source);
	return in;
}

/* A register or #immediate. */
static int operand(Asm *a, const char *s, Instr *in) {
	if (*s == '#') {
		return parse_number(s + 1, &in->imm) ? fail(a, "bad number", s) : 0;
	}
	in->rm = parse_reg(s);
	return in->rm < 0 ? fail(a, "expected a register or #number, got", s) : 0;
}

/* [rn] or [rn, #offset] */
static int memory_operand(Asm *a, char *s, Instr *in) {
	size_t len = strlen(s);
	if (len < 3 || s[0] != '[' || s[len - 1] != ']') return fail(a, "expected [register], got", s);
	s[len - 1] = 0;
	char *parts[2];
	int n = split(s + 1, parts, 2);
	if (n < 1 || n > 2) return fail(a, "bad address", s);
	in->rn = parse_reg(trim(parts[0]));
	if (in->rn < 0) return fail(a, "expected a register, got", parts[0]);
	if (n == 2 && (parts[1][0] != '#' || parse_number(parts[1] + 1, &in->imm))) {
		return fail(a, "expected #offset, got", parts[1]);
	}
	return 0;
}

/* push/pop move one register per clock, so a list becomes several states. */
static int register_list(Asm *a, Opcode op, char *s, const char *source) {
	size_t len = strlen(s);
	if (len < 3 || s[0] != '{' || s[len - 1] != '}') return fail(a, "expected {registers}, got", s);
	s[len - 1] = 0;

	unsigned mask = 0;
	for (char *name = strtok(s + 1, ","); name; name = strtok(NULL, ",")) {
		int r = parse_reg(trim(name));
		if (r < 0 || r == 13) return fail(a, "cannot push or pop", name);
		mask |= 1u << r;
	}
	/* ARM keeps the lowest register at the lowest address */
	for (int k = 0; k < 15; k++) {
		int r = op == I_PUSH ? 14 - k : k;
		if (mask & (1u << r)) add_instr(a, op, source)->rd = r;
	}
	return 0;
}

static int find_cond(const char *s) {
	for (int i = 0; i < (int) (sizeof conds / sizeof *conds); i++) {
		if (strcmp(s, conds[i].name) == 0) return i;
	}
	return -1;
}

static int instruction(Asm *a, char *mnemonic, char *rest, const char *source) {
	static const struct { const char *name; Opcode op; int operands; } table[] = {
		{"mov", I_MOV, 2}, {"mvn", I_MVN, 2}, {"add", I_ADD, 3}, {"sub", I_SUB, 3},
		{"rsb", I_RSB, 3}, {"mul", I_MUL, 3}, {"sdiv", I_SDIV, 3}, {"udiv", I_UDIV, 3},
		{"and", I_AND, 3}, {"orr", I_ORR, 3}, {"eor", I_EOR, 3}, {"lsl", I_LSL, 3},
		{"lsr", I_LSR, 3}, {"asr", I_ASR, 3}, {"sxtb", I_SXTB, 2}, {"uxtb", I_UXTB, 2},
		{"cmp", I_CMP, 2}, {"ldr", I_LDR, 2}, {"str", I_STR, 2},
		{"push", I_PUSH, 1}, {"pop", I_POP, 1}, {"b", I_B, 1}, {"bl", I_BL, 1},
		{"bx", I_BX, 1}, {"in", I_IN, 1}, {"out", I_OUT, 1}, {"halt", I_HALT, 0},
		{"nop", I_NOP, 0},
	};
	if (a->in_data) return fail(a, "instruction in .data section", mnemonic);

	int k = -1, cond = -1;
	for (int i = 0; i < (int) (sizeof table / sizeof *table); i++) {
		if (!strcmp(mnemonic, table[i].name)) k = i;
	}
	if (k < 0) { /* conditional forms: b<cond> and mov<cond> */
		if (mnemonic[0] == 'b' && (cond = find_cond(mnemonic + 1)) >= 0) {
			for (k = 0; table[k].op != I_B; k++) {}
		} else if (!strncmp(mnemonic, "mov", 3) && (cond = find_cond(mnemonic + 3)) >= 0) {
			k = 0;
		} else {
			return fail(a, "unknown instruction", mnemonic);
		}
	}
	Opcode op = table[k].op;
	if (op == I_PUSH || op == I_POP) return register_list(a, op, rest, source);

	char *parts[3];
	if (split(rest, parts, 3) != table[k].operands) return fail(a, "wrong number of operands for", mnemonic);

	Instr *in = add_instr(a, op, source);
	in->cond = cond;

	switch (op) {
	case I_HALT: case I_NOP:
		return 0;
	case I_B: case I_BL:
		if (strlen(parts[0]) >= NAME_LEN) return fail(a, "label too long", parts[0]);
		strcpy(in->label, parts[0]);
		return 0;
	case I_BX: case I_OUT:
		in->rm = parse_reg(parts[0]);
		return in->rm < 0 ? fail(a, "expected a register, got", parts[0]) : 0;
	default:
		break;
	}

	in->rd = parse_reg(parts[0]);
	if (in->rd < 0) return fail(a, "expected a register, got", parts[0]);

	switch (op) {
	case I_IN:
		return 0;
	case I_LDR:
		if (parts[1][0] == '=') { /* load a constant or an address */
			in->op = I_MOV;
			if (!parse_number(parts[1] + 1, &in->imm)) return 0;
			if (strlen(parts[1] + 1) >= NAME_LEN) return fail(a, "label too long", parts[1]);
			strcpy(in->label, parts[1] + 1);
			return 0;
		}
		return memory_operand(a, parts[1], in);
	case I_STR:
		return memory_operand(a, parts[1], in);
	case I_MOV: case I_MVN: case I_CMP:
		if (op == I_CMP) in->rn = in->rd;
		return operand(a, parts[1], in);
	case I_SXTB: case I_UXTB:
		in->rm = parse_reg(parts[1]);
		return in->rm < 0 ? fail(a, "expected a register, got", parts[1]) : 0;
	default:
		in->rn = parse_reg(parts[1]);
		if (in->rn < 0) return fail(a, "expected a register, got", parts[1]);
		return operand(a, parts[2], in);
	}
}

static int read_asm(Asm *a, FILE *f) {
	char line[1024];
	while (fgets(line, sizeof line, f)) {
		a->line++;
		if (!strchr(line, '\n') && !feof(f)) return fail(a, "line too long", "");

		char *comment = strchr(line, '@');
		if (comment) *comment = 0;
		comment = strstr(line, "//");
		if (comment) *comment = 0;
		char *s = trim(line);

		/* leading "label:" */
		char *colon = strchr(s, ':');
		if (colon) {
			*colon = 0;
			if (add_label(a, trim(s))) return -1;
			s = trim(colon + 1);
		}
		if (!*s) continue;

		char source[96];
		snprintf(source, sizeof source, "%s", s);

		char *rest = s;
		while (*rest && !isspace((unsigned char) *rest)) rest++;
		if (*rest) *rest++ = 0;
		rest = trim(rest);

		if (s[0] == '.' ? directive(a, s, rest) : instruction(a, s, rest, source)) return -1;
	}
	return 0;
}

static const Label *find_label(const Asm *a, const char *name, bool is_data) {
	for (int i = 0; i < a->n_labels; i++) {
		if (a->labels[i].is_data == is_data && !strcmp(a->labels[i].name, name)) return &a->labels[i];
	}
	return NULL;
}

/* Replaces label names with numbers. */
static int resolve(Asm *a) {
	for (int i = 0; i < a->n_code; i++) {
		Instr *in = &a->code[i];
		if (!in->label[0]) continue;
		a->line = in->line;
		bool wants_data = in->op == I_MOV;
		const Label *l = find_label(a, in->label, wants_data);
		if (l == NULL && wants_data) l = find_label(a, in->label, false);
		if (l == NULL) return fail(a, "undefined label", in->label);
		in->imm = l->value;
	}
	for (int i = 0; i < a->n_data; i++) {
		Word *w = &a->data[i];
		if (!w->label[0]) continue;
		a->line = w->line;
		const Label *l = find_label(a, w->label, true);
		if (l == NULL) l = find_label(a, w->label, false);
		if (l == NULL) return fail(a, "undefined label", w->label);
		w->value = l->value;
	}
	return 0;
}

/* ---------- writing ---------- */

static unsigned long u32(long v) { return (unsigned long) v & 0xffffffffUL; }

static void second(FILE *out, const Instr *in) {
	if (in->rm >= 0) fputs(reg_names[in->rm], out);
	else fprintf(out, "32'd%lu", u32(in->imm));
}

static void binary(FILE *out, const Instr *in, const char *op) {
	fprintf(out, "%s <= %s %s ", reg_names[in->rd], reg_names[in->rn], op);
	second(out, in);
	fputs("; ", out);
}

static void address_of(FILE *out, const Instr *in) {
	fprintf(out, "mem[%s", reg_names[in->rn]);
	if (in->imm) fprintf(out, " + 32'd%lu", u32(in->imm));
	fputc(']', out);
}

static void write_state(FILE *out, const Instr *in, int index) {
	const char *rd = reg_names[in->rd];
	int next = index + 1;

	fprintf(out, "            %d: begin // %s\n                ", index, in->source);
	switch (in->op) {
	case I_MOV:
	case I_MVN:
		if (in->cond >= 0) fprintf(out, "if %s%s%s ", conds[in->cond].verilog[0] == '(' ? "" : "(",
		                           conds[in->cond].verilog, conds[in->cond].verilog[0] == '(' ? "" : ")");
		fprintf(out, "%s <= %s", rd, in->op == I_MVN ? "~" : "");
		second(out, in);
		fputs("; ", out);
		break;
	case I_ADD: binary(out, in, "+"); break;
	case I_SUB: binary(out, in, "-"); break;
	case I_MUL: binary(out, in, "*"); break;
	case I_AND: binary(out, in, "&"); break;
	case I_ORR: binary(out, in, "|"); break;
	case I_EOR: binary(out, in, "^"); break;
	case I_LSL: binary(out, in, "<<"); break;
	case I_LSR: binary(out, in, ">>"); break;
	case I_RSB:
		fprintf(out, "%s <= ", rd);
		second(out, in);
		fprintf(out, " - %s; ", reg_names[in->rn]);
		break;
	case I_ASR:
		fprintf(out, "%s <= $signed(%s) >>> ", rd, reg_names[in->rn]);
		second(out, in);
		fputs("; ", out);
		break;
	case I_SDIV:
	case I_UDIV:
		fprintf(out, "%s <= %s(%s, ", rd, in->op == I_SDIV ? "sdiv" : "udiv", reg_names[in->rn]);
		second(out, in);
		fputs("); ", out);
		break;
	case I_SXTB:
		fprintf(out, "%s <= {{24{%s[7]}}, %s[7:0]}; ", rd, reg_names[in->rm], reg_names[in->rm]);
		break;
	case I_UXTB:
		fprintf(out, "%s <= {24'd0, %s[7:0]}; ", rd, reg_names[in->rm]);
		break;
	case I_CMP:
		fprintf(out, "{flag_n, flag_z, flag_c, flag_v} <= compare(%s, ", reg_names[in->rn]);
		second(out, in);
		fputs("); ", out);
		break;
	case I_LDR:
		fprintf(out, "%s <= ", rd);
		address_of(out, in);
		fputs("; ", out);
		break;
	case I_STR:
		address_of(out, in);
		fprintf(out, " <= %s; ", rd);
		break;
	case I_PUSH:
		fprintf(out, "mem[sp - 32'd1] <= %s; sp <= sp - 32'd1; ", rd);
		break;
	case I_POP:
		fprintf(out, "%s <= mem[sp]; sp <= sp + 32'd1; ", rd);
		break;
	case I_B:
		if (in->cond >= 0) {
			fprintf(out, "state <= %s ? %ld : %d;\n            end\n", conds[in->cond].verilog, in->imm, next);
			return;
		}
		next = (int) in->imm;
		break;
	case I_BL:
		fprintf(out, "lr <= 32'd%d; ", next);
		next = (int) in->imm;
		break;
	case I_BX:
		fprintf(out, "state <= %s;\n            end\n", reg_names[in->rm]);
		return;
	case I_IN:
		fprintf(out, "%s <= in_port; ", rd);
		break;
	case I_OUT:
		fprintf(out, "out_port <= %s; out_valid <= 1'b1; ", reg_names[in->rm]);
		break;
	case I_HALT:
		fputs("done <= 1'b1;\n            end\n", out);
		return;
	case I_NOP:
		break;
	}
	fprintf(out, "state <= %d;\n            end\n", next);
}

static void write_module(const Asm *a, FILE *out, long mem_words) {
	fprintf(out,
	    "// Generated from assembly. One state per instruction.\n"
	    "`timescale 1ns/1ns\n"
	    "module top #(parameter MEM_WORDS = %ld) (\n"
	    "    input  wire        clk,\n"
	    "    input  wire        rst,\n"
	    "    input  wire [31:0] in_port,\n"
	    "    output reg  [31:0] out_port,\n"
	    "    output reg         out_valid,  // high for one clock per `out`\n"
	    "    output reg         done,\n"
	    "    output wire [31:0] result      // r0; main's return value once done\n"
	    ");\n"
	    "    reg [31:0] mem [0:MEM_WORDS-1];\n"
	    "    reg [31:0] r0, r1, r2, r3, r4, r5, r6, r7, r8, r9, r10, r11, r12, sp, lr;\n"
	    "    reg        flag_n, flag_z, flag_c, flag_v;\n"
	    "    reg [31:0] state;\n"
	    "    integer    i;\n\n"
	    "    assign result = r0;\n\n"
	    "    function [3:0] compare(input [31:0] a, input [31:0] b);\n"
	    "        reg [31:0] d;\n"
	    "        begin\n"
	    "            d = a - b;\n"
	    "            compare = {d[31], d == 32'd0, a >= b, (a[31] ^ b[31]) & (a[31] ^ d[31])};\n"
	    "        end\n"
	    "    endfunction\n\n"
	    "    // dividing by zero gives 0, as on ARM\n"
	    "    function [31:0] sdiv(input signed [31:0] a, input signed [31:0] b);\n"
	    "        if (b == 0) sdiv = 0;\n"
	    "        else sdiv = a / b;\n"
	    "    endfunction\n"
	    "    function [31:0] udiv(input [31:0] a, input [31:0] b);\n"
	    "        if (b == 0) udiv = 0;\n"
	    "        else udiv = a / b;\n"
	    "    endfunction\n\n"
	    "    initial begin\n"
	    "        for (i = 0; i < MEM_WORDS; i = i + 1) mem[i] = 32'd0;\n",
	    mem_words);
	for (int i = 0; i < a->n_data; i++) {
		if (u32(a->data[i].value)) fprintf(out, "        mem[%d] = 32'd%lu;\n", i + 1, u32(a->data[i].value));
	}
	fputs(
	    "    end\n\n"
	    "    always @(posedge clk) begin\n"
	    "        out_valid <= 1'b0;\n"
	    "        if (rst) begin\n"
	    "            state <= 0;\n"
	    "            done <= 1'b0;\n"
	    "            out_port <= 32'd0;\n"
	    "            sp <= MEM_WORDS;  // the stack grows down from the top\n"
	    "            lr <= 32'd0;\n"
	    "            {flag_n, flag_z, flag_c, flag_v} <= 4'd0;\n"
	    "        end else if (!done) begin\n"
	    "            case (state)\n", out);
	for (int i = 0; i < a->n_code; i++) write_state(out, &a->code[i], i);
	fputs(
	    "            default: done <= 1'b1;\n"
	    "            endcase\n"
	    "        end\n"
	    "    end\n"
	    "endmodule\n", out);
}

int asm_to_verilog(const char *asm_path, FILE *out, long mem_words) {
	FILE *f = fopen(asm_path, "r");
	if (f == NULL) {
		perror(asm_path);
		return -1;
	}
	Asm a = {0};
	int result = -1;
	if (read_asm(&a, f) || resolve(&a)) goto done;

	if (mem_words == 0) { /* room for the data and a stack */
		mem_words = 1024;
		while (mem_words < a.n_data + 512L) mem_words *= 2;
	}
	if (mem_words <= a.n_data + 1L) {
		fprintf(stderr, "error: %ld words of memory cannot hold %d words of data\n", mem_words, a.n_data);
		goto done;
	}
	write_module(&a, out, mem_words);
	result = ferror(out) ? -1 : 0;
done:
	fclose(f);
	free(a.code);
	free(a.labels);
	free(a.data);
	return result;
}
