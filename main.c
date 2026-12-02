#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>

typedef struct trie {
	struct trie* arr[256]; 
	bool term; // Indicates terminal node
	} trie;

//0 succ, 1 fail
//Note: assuming that char *word is null terminated string

void trie_init(trie **root) {
	
	if (!root) return;

	if (!*root) {
		*root = calloc(1, sizeof(trie));
		}	
	}

void trie_insert(trie **root, char *s) {
	
	if (!root || !*root || !s) return;
	
	int i = 0;
	trie *ptr = *root;
	while (s[i] != 0) {
		if (!ptr->arr[s[i]]) {
			ptr->arr[s[i]] = calloc(1, sizeof(trie));	
			}
		ptr = ptr->arr[s[i]];
		i++;	
		}
	
	ptr->term = 1;
	}

void trie_print(trie **root) {	 //One error: you "Return" when you reach node with term = 1

	if (!root || !*root) {
		puts("");
		return;
		}
	for (int i = 0; i < 256; i++) {
		
		if ((*root)->arr[i]) {
			putchar(i);
			trie_print(&((*root)->arr[i])); // Be careful of operator precedence!!!
			}

		}
	

	}

//Next, quickly write find, and make sure to take into account the mistake you made with trie_print

//Then, perform lexing operation accordingly
//Then we proceed to parsing and whatnot

int main(void) {
	
	trie *t = NULL;
	
	trie_init(&t);
	trie_insert(&t, "Test");	
	trie_insert(&t, "Woah");	
	trie_print(&t);
	return 0;

	}
