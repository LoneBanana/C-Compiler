#ifndef LEXER_H
#define LEXER_H

#include "parse_utils.h"

/* Splits buf into tokens ending in TOK_EOF. Operators and punctuation are the
 * ones found in words. Returns the count, or -1. */
int lex(const struct trie *words, const char *buf, Token **out);
void free_tokens(Token *toks, int count);

#endif
