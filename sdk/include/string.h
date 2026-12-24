/*
 * string.h -- the few C library declarations that Apple's headers and small programs need (developer
 * kit). The routines are those of D11E4's CLibraryStandard; the kit check says which kits have them.
 */
#ifndef SDK_STRING_H
#define SDK_STRING_H

#include <stddef.h>

extern void *memcpy(void *to, const void *from, size_t n);
extern void *memmove(void *to, const void *from, size_t n);
extern void *memset(void *to, int c, size_t n);
extern int memcmp(const void *a, const void *b, size_t n);
extern size_t strlen(const char *s);
extern char *strcpy(char *to, const char *from);
extern char *strncpy(char *to, const char *from, size_t n);
extern int strcmp(const char *a, const char *b);
extern int strncmp(const char *a, const char *b, size_t n);

#endif /* SDK_STRING_H */
