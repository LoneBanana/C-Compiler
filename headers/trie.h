#ifndef TRIE_H
#define TRIE_H
//Note: Above is necessary for the purposes of saving space; prevents redeclaration of file header

#define MAX_WORD 256

typedef struct trie {
	struct trie *arr[256];
	bool term;
	} trie;

int trie_init(trie **root);
int trie_insert(trie *root, const char *s);
bool trie_find(const trie *root, const char *s);
static void trie_print_rec(const trie *node, char *buf, size_t depth);
#endif
