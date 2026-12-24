#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "lexer.h"
#include "trie.h"

static int push(Token **toks, int *count, int *cap,
                TokenKind kind, const char *start, int n, int line, long value, double real) {
	if (*count == *cap) {
		int new_cap = (*cap == 0) ? 16 : *cap * 2;
		Token *tmp = realloc(*toks, new_cap * sizeof(Token));
		if (tmp == NULL) {
			fprintf(stderr, "error: out of memory\n");
			return -1;
		}
		*toks = tmp;
		*cap = new_cap;
	}

	char *text = malloc(n + 1);
	if (text == NULL) {
		fprintf(stderr, "error: out of memory\n");
		return -1;
	}
	memcpy(text, start, n);
	text[n] = 0;

	(*toks)[*count] = (Token) { kind, text, line, value, real };
	(*count)++;
	return 0;
}

void free_tokens(Token *toks, int count) {
	for (int k = 0; k < count; k++) {
		free(toks[k].text);
	}
	free(toks);
}

/* The value of a hex digit, or -1 if c is not one. */
static int hex_digit(char c) {
	if (c >= '0' && c <= '9') return c - '0';
	if (c >= 'a' && c <= 'f') return c - 'a' + 10;
	if (c >= 'A' && c <= 'F') return c - 'A' + 10;
	return -1;
}

/* Reads one character of a string or character literal, handling escapes.
 * Gives its value, 0 to 255, or -1 after printing an error.
 *
 * The escapes are C's: \n \t \r \a \b \f \v \\ \' \" \?, up to three octal
 * digits (\0, \12, \101), and \x followed by any number of hex digits
 * (\x41). The value must fit in one byte, as clang also requires. */
static int literal_char(const char *buf, int *i, int line) {
	char c = buf[(*i)++];
	if (c != '\\') return (unsigned char) c;

	char e = buf[(*i)++];
	switch (e) {
	case 0: /* the file ends right after the backslash: step back onto the end */
		(*i)--;
		fprintf(stderr, "line %d: error: the file ends inside a quote\n", line);
		return -1;
	case 'n':  return '\n';
	case 't':  return '\t';
	case 'r':  return '\r';
	case 'a':  return '\a';
	case 'b':  return '\b';
	case 'f':  return '\f';
	case 'v':  return '\v';
	case '\\': return '\\';
	case '\'': return '\'';
	case '"':  return '"';
	case '?':  return '?';
	}

	int value = 0;
	if (e >= '0' && e <= '7') { /* octal: this digit and up to two more */
		value = e - '0';
		for (int k = 0; k < 2 && buf[*i] >= '0' && buf[*i] <= '7'; k++) {
			value = value * 8 + (buf[(*i)++] - '0');
		}
	} else if (e == 'x') { /* hex: as many digits as follow */
		if (hex_digit(buf[*i]) < 0) {
			fprintf(stderr, "line %d: error: \\x needs at least one hex digit\n", line);
			return -1;
		}
		while (hex_digit(buf[*i]) >= 0) {
			value = value * 16 + hex_digit(buf[(*i)++]);
			if (value > 255) break; /* already too big; stop before it can overflow */
		}
	} else {
		fprintf(stderr, "line %d: error: unsupported escape '\\%c'\n", line, e);
		return -1;
	}
	if (value > 255) {
		fprintf(stderr, "line %d: error: escape sequence out of range (more than 255)\n", line);
		return -1;
	}
	return value;
}

int lex(const trie *words, const char *buf, Token **out) {
	Token *toks = NULL;
	int count = 0;
	int cap = 0;
	int line = 1;
	int i = 0;

	*out = NULL;

	while (buf[i] != 0) {
		char c = buf[i];
		int start = i;
		int tok_line = line;

		if (c == '\n') {
			line++;
			i++;
		} else if (c == ' ' || c == '\t' || c == '\r') {
			i++;
		} else if (c == '/' && buf[i + 1] == '/') {
			while (buf[i] != 0 && buf[i] != '\n') i++;
		} else if (c == '/' && buf[i + 1] == '*') {
			i += 2;
			while (buf[i] != 0 && !(buf[i] == '*' && buf[i + 1] == '/')) {
				if (buf[i] == '\n') line++;
				i++;
			}
			if (buf[i] == 0) {
				fprintf(stderr, "line %d: error: unterminated comment\n", tok_line);
				goto fail;
			}
			i += 2;
		} else if (c == '"') {
			char *s = malloc(strlen(buf + i) + 1);
			if (s == NULL) goto fail;
			int len = 0;
			i++;
			while (buf[i] != 0 && buf[i] != '"' && buf[i] != '\n') {
				int ch = literal_char(buf, &i, tok_line);
				if (ch < 0) {
					free(s);
					goto fail;
				}
				s[len++] = (char) ch;
			}
			if (buf[i] != '"') {
				fprintf(stderr, "line %d: error: unterminated string\n", tok_line);
				free(s);
				goto fail;
			}
			i++;
			int failed = push(&toks, &count, &cap, TOK_STR, s, len, tok_line, len, 0);
			free(s);
			if (failed) goto fail;
		} else if (c == '\'') {
			i++;
			int value = (buf[i] == 0 || buf[i] == '\'') ? -1 : literal_char(buf, &i, tok_line);
			if (value < 0 || buf[i] != '\'') {
				fprintf(stderr, "line %d: error: bad character literal\n", tok_line);
				goto fail;
			}
			i++;
			if (push(&toks, &count, &cap, TOK_CHAR, buf + start, i - start, tok_line, (signed char) value, 0)) goto fail;
		} else if (isalpha((unsigned char) c) || c == '_') {
			while (isalnum((unsigned char) buf[i]) || buf[i] == '_') i++;
			if (push(&toks, &count, &cap, TOK_IDENT, buf + start, i - start, tok_line, 0, 0)) goto fail;
		} else if (isdigit((unsigned char) c) ||
		           (c == '.' && isdigit((unsigned char) buf[i + 1]))) {
			bool hex = c == '0' && (buf[i + 1] == 'x' || buf[i + 1] == 'X');
			bool floating = false;
			while (isalnum((unsigned char) buf[i]) || buf[i] == '.') {
				char d = buf[i++];
				if (!hex && (d == '.' || d == 'e' || d == 'E')) floating = true;
				/* the sign of an exponent belongs to the number: 1e-5 */
				if (!hex && (d == 'e' || d == 'E') && (buf[i] == '+' || buf[i] == '-')) i++;
			}
			char *end;
			if (floating) {
				bool single = buf[i - 1] == 'f' || buf[i - 1] == 'F';
				/* read a float directly, so that it is rounded only once */
				double real = single ? strtof(buf + start, &end) : strtod(buf + start, &end);
				if (single) end++;
				if (end != buf + i) {
					fprintf(stderr, "line %d: error: bad number '%.*s'\n", tok_line, i - start, buf + start);
					goto fail;
				}
				if (push(&toks, &count, &cap, TOK_FNUM, buf + start, i - start, tok_line, 0, real)) goto fail;
			} else {
				errno = 0;
				unsigned long long value = strtoull(buf + start, &end, 0); /* 10, 0x.., 0.. */
				const char *suffix = end;
				while (*end == 'u' || *end == 'U' || *end == 'l' || *end == 'L') end++;
				if (end != buf + i || errno == ERANGE || end - suffix > 3) {
					fprintf(stderr, "line %d: error: bad number '%.*s'\n", tok_line, i - start, buf + start);
					goto fail;
				}
				if (push(&toks, &count, &cap, TOK_NUM, buf + start, i - start, tok_line, (long) value, 0)) goto fail;
			}
		} else {
			/* operators and punctuation: the longest word the trie knows */
			const RuleNode *rule = NULL;
			int length = (int) trie_longest(words, buf + i, &rule);
			if (length == 0) {
				if (c == '#') {
					fprintf(stderr, "line %d: error: the preprocessor (#include, #define) is not supported\n", tok_line);
				} else {
					fprintf(stderr, "line %d: error: unexpected character '%c'\n", tok_line, c);
				}
				goto fail;
			}
			i += length;
			TokenKind kind = rule->kind == RULE_OPERATOR ? TOK_OP : TOK_PUNCT;
			if (push(&toks, &count, &cap, kind, buf + start, length, tok_line, 0, 0)) goto fail;
		}
	}

	if (push(&toks, &count, &cap, TOK_EOF, "", 0, line, 0, 0)) goto fail;

	*out = toks;
	return count;

fail:
	free_tokens(toks, count);
	return -1;
}
