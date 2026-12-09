#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <ctype.h>
#include <stdbool.h>
#include <stdlib.h>

#define PATH "./test"
#define SIZE 1024


static void emit(const char *kind, const char *start, int n) {
	printf("%-6s %.*s\n", kind, n, start);
}

static void lex(const char *buf) {
	int i = 0;
	while (buf[i] != 0) {
		char c = buf[i];
		int start = i;

		switch (c) {
		case ' ': case '\t': case '\n': case '\r':
			i++;
			break;

		case '"':
			i++;
			while (buf[i] != 0 && buf[i] != '"') {
				i++;
				}
			if (buf[i] == 0) {
				fprintf(stderr, "error: unterminated string\n");
				return;
				}
			emit("STR", buf + start + 1, i - start - 1);
			i++;
			break;

		case '=': case '!': case '<': case '>':
			i++;
			if (buf[i] == '=') {
				i++;
				}
			emit("OP", buf + start, i - start);
			break;

		case '+': case '-': case '*': case '/': case '%':
			i++;
			emit("OP", buf + start, 1);
			break;

		case '(': case ')': case '{': case '}':
		case '[': case ']': case ';': case ',':
			i++;
			emit("PUNCT", buf + start, 1);
			break;

		default:
			if (isalpha((unsigned char) c) || c == '_') {
				while (isalnum((unsigned char) buf[i]) || buf[i] == '_') {
					i++;
					}
				emit("IDENT", buf + start, i - start);
			} else if (isdigit((unsigned char) c)) {
				while (isdigit((unsigned char) buf[i]) || buf[i] == '.') {
					i++;
					}
				emit("NUM", buf + start, i - start);
			} else {
				fprintf(stderr, "error: unexpected character '%c'\n", c);
				i++;
			}
			break;
			}
		}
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

	if (len < 0) {
		perror("Unable to read");
		return 2;
		}

	buf[len] = 0;

	puts(buf);

	puts("----------");

	lex(buf);

	close(fd);

	return 0;

	}
