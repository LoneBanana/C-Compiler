#include <stdio.h>
#include <stdlib.h>
#include "trie.h"

int trie_init(trie **root) {
    if (!root) return 1;
    if (!*root) *root = calloc(1, sizeof(trie));
    return *root ? 0 : 1;
}

static void free_parts(Part *part) {
    while (part) {
        Part *next = part->next;
        free_parts(part->inner);
        free(part->word);
        free(part);
        part = next;
    }
}

static void free_rule(RuleNode *rule) {
    if (!rule) return;
    free_parts(rule->parts);
    free(rule);
}

int trie_insert(trie *root, const char *s, RuleNode *rule) {
    if (!root || !s || !rule) goto fail;
    trie *ptr = root;
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (!ptr->arr[c]) {
            ptr->arr[c] = calloc(1, sizeof(trie));
            if (!ptr->arr[c]) goto fail;
            ptr->arr[c]->value = *s;
        }
        ptr = ptr->arr[c];
    }
    free_rule(ptr->rule);   /* inserting a word again replaces its rule */
    ptr->rule = rule;
    return 0;
fail:
    free_rule(rule);
    return 1;
}

const RuleNode *trie_find(const trie *root, const char *s) {
    if (!root || !s) return NULL;
    const trie *ptr = root;
    for (; *s; s++) {
        ptr = ptr->arr[(unsigned char)*s];
        if (!ptr) return NULL;
    }
    return ptr->rule;
}

/* Used by the lexer: in "<<=1" this finds "<<=", not just "<". */
size_t trie_longest(const trie *root, const char *s, const RuleNode **rule) {
    size_t best = 0;
    const trie *ptr = root;
    for (size_t i = 0; ptr && s[i]; i++) {
        ptr = ptr->arr[(unsigned char)s[i]];
        if (ptr && ptr->rule) {
            best = i + 1;
            *rule = ptr->rule;
        }
    }
    return best;
}

static void trie_print_rec(const trie *node, char *buf, size_t depth) {
    if (node->rule) {
        buf[depth] = '\0';
        puts(buf);
    }
    if (depth + 1 >= MAX_WORD) return;
    for (int i = 0; i < 256; i++) {
        if (node->arr[i]) {
            buf[depth] = node->arr[i]->value;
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
    free_rule((*root)->rule);
    free(*root);
    *root = NULL;
}
