#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <ctype.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include "trie.h"
#include "parse_utils.h"

#define PATH "./test"
#define SIZE 1024



static const char *kind_name(TokenKind k) {
	switch (k) {
	case TOK_IDENT: return "IDENT";
	case TOK_NUM:   return "NUM";
	case TOK_STR:   return "STR";
	case TOK_OP:    return "OP";
	case TOK_PUNCT: return "PUNCT";
	case TOK_EOF:   return "EOF";
	}
	return "?";
}

static int push(Token **toks, int *count, int *cap,
                TokenKind kind, const char *start, int n, int line) {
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

	(*toks)[*count] = (Token) { kind, text, line };
	(*count)++;
	return 0;
}

void free_tokens(Token *toks, int count) {
	for (int k = 0; k < count; k++) {
		free(toks[k].text);
		}
	free(toks);
}

int lex(const char *buf, Token **out) {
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

		switch (c) {
		case '\n':
			line++;
			i++;
			break;

		case ' ': case '\t': case '\r':
			i++;
			break;

		case '"':
			i++;
			while (buf[i] != 0 && buf[i] != '"') {
				if (buf[i] == '\n') {
					line++;
					}
				i++;
				}
			if (buf[i] == 0) {
				fprintf(stderr, "line %d: error: unterminated string\n", tok_line);
				goto fail;
				}
			if (push(&toks, &count, &cap, TOK_STR, buf + start + 1, i - start - 1, tok_line)) goto fail;
			i++;
			break;

		case '=': case '!': case '<': case '>':
			i++;
			if (buf[i] == '=') {
				i++;
				}
			if (push(&toks, &count, &cap, TOK_OP, buf + start, i - start, tok_line)) goto fail;
			break;

		case '+': case '-': case '*': case '/': case '%':
			i++;
			if (push(&toks, &count, &cap, TOK_OP, buf + start, 1, tok_line)) goto fail;
			break;

		case '(': case ')': case '{': case '}':
		case '[': case ']': case ';': case ',':
			i++;
			if (push(&toks, &count, &cap, TOK_PUNCT, buf + start, 1, tok_line)) goto fail;
			break;

		default:
			if (isalpha((unsigned char) c) || c == '_') {
				while (isalnum((unsigned char) buf[i]) || buf[i] == '_') {
					i++;
					}
				if (push(&toks, &count, &cap, TOK_IDENT, buf + start, i - start, tok_line)) goto fail;
			} else if (isdigit((unsigned char) c) ||
			          (c == '.' && isdigit((unsigned char) buf[i + 1]))) {
				bool seen_dot = false;
				while (isdigit((unsigned char) buf[i]) || buf[i] == '.') {
					if (buf[i] == '.') {
						if (seen_dot) {
							fprintf(stderr, "line %d: error: too many decimal points in number\n", tok_line);
							goto fail;
							}
						seen_dot = true;
						}
					i++;
					}
				if (push(&toks, &count, &cap, TOK_NUM, buf + start, i - start, tok_line)) goto fail;
			} else if (c == '.') {
				i++;
				if (push(&toks, &count, &cap, TOK_OP, buf + start, 1, tok_line)) goto fail;
			} else {
				fprintf(stderr, "line %d: error: unexpected character '%c'\n", tok_line, c);
				goto fail;
			}
			break;
			}
		}

	if (push(&toks, &count, &cap, TOK_EOF, "", 0, line)) goto fail;

	*out = toks;
	return count;

fail:
	free_tokens(toks, count);
	return -1;
}


int main(int argc, char **argv) {

	char *file_path = PATH;
	if (argc <= 1) { // Remember: default is args of 1
		puts("No args inputted! Defaulting to PATH");
		} else {
		file_path = argv[1];
		}
	int fd = open(file_path, O_RDONLY);

	if (fd == -1) {
		perror("Invalid file descriptor");
		return 1;
		}

	char buf[SIZE];

	int len = read(fd, buf, SIZE-1);
	close(fd);

	if (len < 0) {
		perror("Unable to read");
		return 2;
		}

	buf[len] = 0;

	puts(buf);

	puts("----------");

	Token *tokens = NULL;
	int n = lex(buf, &tokens);
	if (n < 0) {
		return 3;
		}

	for (int k = 0; k < n; k++) {
		printf("%-3d %-6s %s\n", tokens[k].line, kind_name(tokens[k].kind), tokens[k].text);
		}

	free_tokens(tokens, n);

		


	return 0;

	}
