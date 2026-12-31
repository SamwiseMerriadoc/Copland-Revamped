/* freestanding/string.h -- only for the Copland PowerPC build (-I this directory). The host build
 * uses the system <string.h>. The function list is net_libc.h's. */
#ifndef NET_FREESTANDING_STRING_H
#define NET_FREESTANDING_STRING_H
#include <stddef.h>
void  *memcpy(void *dst, const void *src, size_t n);
void  *memmove(void *dst, const void *src, size_t n);
void  *memset(void *dst, int c, size_t n);
int    memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int    strncmp(const char *a, const char *b, size_t n);
int    strcmp(const char *a, const char *b);
#endif
