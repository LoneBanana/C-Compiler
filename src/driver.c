/* C -> tokens -> tree -> checked tree -> ARM-style assembly -> Verilog */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include "asm2v.h"
#include "codegen.h"
#include "lexer.h"
#include "parse_utils.h"
#include "sema.h"
#include "trie.h"

static const char *kind_name(TokenKind k) {
	switch (k) {
	case TOK_IDENT: return "IDENT";
	case TOK_NUM:   return "NUM";
	case TOK_FNUM:  return "FNUM";
	case TOK_STR:   return "STR";
	case TOK_OP:    return "OP";
	case TOK_PUNCT: return "PUNCT";
	case TOK_EOF:   return "EOF";
	case TOK_CHAR:  return "CHAR";
	}
	return "?";
}

/* Reads a whole file into a string the caller frees. */
static char *read_file(const char *path) {
	FILE *f = fopen(path, "rb");
	if (f == NULL) {
		perror(path);
		return NULL;
	}
	char *buf = NULL;
	size_t len = 0, cap = 0;
	for (;;) {
		if (len + 1 >= cap) {
			cap = cap ? cap * 2 : 4096;
			char *tmp = realloc(buf, cap);
			if (tmp == NULL) goto fail;
			buf = tmp;
		}
		size_t n = fread(buf + len, 1, cap - len - 1, f);
		if (n == 0) break;
		len += n;
	}
	if (ferror(f)) goto fail;
	fclose(f);
	buf[len] = 0;
	return buf;
fail:
	fprintf(stderr, "error: cannot read %s\n", path);
	fclose(f);
	free(buf);
	return NULL;
}

/* Front end and code generation: C file in, assembly file out. */
static int compile_c(const char *c_path, const char *s_path, int verbose) {
	char *source = read_file(c_path);
	if (source == NULL) return -1;

	trie *words = NULL; /* keywords, operators and their rules */
	Token *tokens = NULL;
	Node *program = NULL;
	Symbol *symbols = NULL;
	int result = -1;
	int n = -1;

	if (load_language(&words)) {
		fprintf(stderr, "error: out of memory\n");
		goto done;
	}
	n = lex(words, source, &tokens);
	if (n < 0) goto done;
	if (verbose) {
		for (int k = 0; k < n; k++) {
			printf("%-3d %-6s %s\n", tokens[k].line, kind_name(tokens[k].kind), tokens[k].text);
		}
		puts("----------");
	}

	program = parse_program(words, tokens);
	if (program == NULL) goto done;
	if (verbose) print_tree(program);

	if (analyze(program, &symbols)) goto done;

	FILE *out = fopen(s_path, "w");
	if (out == NULL) {
		perror(s_path);
		goto done;
	}
	result = generate(program, out);
	if (fclose(out)) result = -1;
	if (result) remove(s_path);

done:
	free_symbols(symbols);
	free_tree(program); /* the tree borrows the tokens, so it goes first */
	if (n >= 0) free_tokens(tokens, n);
	trie_free(&words);
	free(source);
	return result;
}

static int usage(const char *name) {
	fprintf(stderr,
	    "usage: %s [options] file.c | file.s\n"
	    "  -o PREFIX   write PREFIX.s and PREFIX.v (default: bin/<name>)\n"
	    "  -m WORDS    memory size of the hardware, in 32-bit words\n"
	    "  -v          print the tokens and the syntax tree\n", name);
	return 1;
}

int main(int argc, char **argv) {
	const char *input = NULL, *prefix = NULL;
	long mem_words = 0;
	int verbose = 0;

	for (int i = 1; i < argc; i++) {
		if (!strcmp(argv[i], "-v")) verbose = 1;
		else if (!strcmp(argv[i], "-o") && i + 1 < argc) prefix = argv[++i];
		else if (!strcmp(argv[i], "-m") && i + 1 < argc) {
			char *end;
			mem_words = strtol(argv[++i], &end, 10);
			if (*end || mem_words < 16 || mem_words > 1L << 24) return usage(argv[0]);
		}
		else if (argv[i][0] != '-' && input == NULL) input = argv[i];
		else return usage(argv[0]);
	}
	if (input == NULL) return usage(argv[0]);

	const char *dot = strrchr(input, '.');
	if (dot == NULL || (strcmp(dot, ".c") && strcmp(dot, ".s"))) return usage(argv[0]);
	int is_asm = strcmp(dot, ".s") == 0;

	char base[1024], s_path[1100], v_path[1100];
	if (prefix == NULL) {
		const char *slash = strrchr(input, '/');
		const char *name = slash ? slash + 1 : input;
		mkdir("bin", 0755); /* fine if it already exists */
		snprintf(base, sizeof base, "bin/%.*s", (int) (dot - name), name);
		prefix = base;
	}
	snprintf(s_path, sizeof s_path, "%s.s", prefix);
	snprintf(v_path, sizeof v_path, "%s.v", prefix);

	if (!is_asm && compile_c(input, s_path, verbose)) return 1;

	FILE *out = fopen(v_path, "w");
	if (out == NULL) {
		perror(v_path);
		return 1;
	}
	int failed = asm_to_verilog(is_asm ? input : s_path, out, mem_words);
	if (fclose(out)) failed = -1;
	if (failed) {
		remove(v_path);
		return 1;
	}
	if (!is_asm) printf("wrote %s\n", s_path);
	printf("wrote %s\n", v_path);
	return 0;
}
