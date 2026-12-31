/* be/be_extra.h -- big-endian check only (freestanding): the few functions the mock OS and the tests use; be_shims.c implements them. */
#ifndef BE_EXTRA_H
#define BE_EXTRA_H
#include <stddef.h>
void *malloc(size_t n);
void *calloc(size_t n, size_t m);
void free(void *p);
void abort(void);
int atoi(const char *s);
#endif
