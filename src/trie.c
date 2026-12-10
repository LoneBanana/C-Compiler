#include <stdio.h>
#include <stdbool.h>
#include <stdlib.h>

#define MAX_WORD 256

typedef struct trie {
    struct trie *arr[256];
    bool term;
} trie;

int trie_init(trie **root) {
    if (!root) return 1;
    if (!*root) *root = calloc(1, sizeof(trie));
    return *root ? 0 : 1;
}

int trie_insert(trie *root, const char *s) {
    if (!root || !s) return 1;
    trie *ptr = root;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (!ptr->arr[c]) {
            ptr->arr[c] = calloc(1, sizeof(trie));
            if (!ptr->arr[c]) return 1;
        }
        ptr = ptr->arr[c];
    }
    ptr->term = true;
    return 0;
}

bool trie_find(const trie *root, const char *s) {
    if (!root || !s) return false;
    const trie *ptr = root;
    for (; *s; s++) {
        ptr = ptr->arr[(unsigned char)*s];
        if (!ptr) return false;
    }
    return ptr->term;   
}

static void trie_print_rec(const trie *node, char *buf, size_t depth) {
    if (node->term) {           
        buf[depth] = '\0';
        puts(buf);
    }
    if (depth + 1 >= MAX_WORD) return;
    for (int i = 0; i < 256; i++) {
        if (node->arr[i]) {
            buf[depth] = (char)i;
            trie_print_rec(node->arr[i], buf, depth + 1);
        }
    }
}

void trie_print(const trie *root) {
    if (!root) return;
    char buf[MAX_WORD];
    trie_print_rec(root, buf, 0);
}

void trie_free(trie **root) {
    if (!root || !*root) return;
    for (int i = 0; i < 256; i++)
        trie_free(&(*root)->arr[i]);
    free(*root);
    *root = NULL;
}


/*
int main(void) {
    trie *t = NULL;
    if (trie_init(&t)) return 1;

    trie_insert(t, "Test");
    trie_insert(t, "Te");
    trie_insert(t, "Woah");
    trie_print(t);

    printf("%d %d\n", trie_find(t, "Tes"), trie_find(t, "Test"));

    trie_free(&t);
    return 0;
}
*/
