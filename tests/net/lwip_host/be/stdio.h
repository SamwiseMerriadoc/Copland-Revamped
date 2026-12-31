/* be/stdio.h -- for the big-endian check only: smoke.c calls printf(); be_libc.c provides a tiny one. */
#ifndef BE_STDIO_H
#define BE_STDIO_H
int printf(const char *fmt, ...);
#endif
