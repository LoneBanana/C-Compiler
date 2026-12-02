#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>
#include <ctype.h>
#include <stdbool.h>
#include <stdlib.h>

#define PATH "./test"
#define SIZE 1024

typedef struct trie {
	struct trie* arr[256]; 
	bool term; // Indicates terminal node
	} trie;

//0 succ, 1 fail
//Note: assuming that char *word is null terminated string
int trie_insert(trie *t, char *word) {
	if (!t || !word) {
		return 1;
		}
	int i = 0;
	while (!t->term || word[i] != 0) {	
		t = (t->arr)[word[i]];
		i++;
		}
	
	
	while (word[i] != 0) {
		trie *newTrie = calloc(1, sizeof(trie));
		t->arr[word[i++]] = newTrie;
		t = newTrie;	
		}
	
	t->term = 1;

	return 0;

		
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
		close(fd);
		perror("Invalid file descriptor");
		return 1;
		}	

	char buf[SIZE];

	int len = read(fd, buf, SIZE-1);
	
	if (len <=0) {
		perror("Unable to write fully");
		return 2;
		}

	buf[len] = 0;
	
	char word_buf[SIZE/4];

	int i = 0;
	int flag = 0;
	while (1) {
		while (buf[i] != 0 && isalnum((unsigned char) buf[i]) || buf[i] == '_') {
			putchar(buf[i++]);
			flag = 1;
			}	
		
		if (flag) {
			puts("");
			flag = 0;
			}


		if (buf[i] == 0) {
			break;
			} else {
			i++;
			}


		}
	
	close(fd);
	
	return 0;

	}
