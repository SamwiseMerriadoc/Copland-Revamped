/*
 * buf.h — libcoplandhost: growable byte buffers, big-endian access, files, errors (ADR-0009).
 *
 * Host C99 only. Every function that can fail either returns a status or reports through
 * ch_die(), which prints "<program>: <message>" to stderr and exits with status 1 (the tools are
 * short-lived command-line programs, so there is no recovery path to keep).
 */
#ifndef COPLANDHOST_BUF_H
#define COPLANDHOST_BUF_H

#include <stddef.h>
#include <stdio.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint8_t *p;
    size_t len;
    size_t cap;
} ch_buf;

void ch_set_progname(const char *name);
/* ch_die exits, so it never returns. MSVC needs the declspec to see that; without it MSVC
 * reports C4701 "potentially uninitialized" at callers that treat ch_die as a fall-through
 * branch (elf2pef.c 'target'). GCC keeps the printf format check. */
#if defined(__GNUC__)
__attribute__((noreturn, format(printf, 1, 2)))
#elif defined(_MSC_VER)
__declspec(noreturn)
#endif
void ch_die(const char *fmt, ...);

void *ch_xmalloc(size_t n);
/* n elements of size bytes (at least one byte); dies if n * size overflows size_t */
void *ch_xmalloc_array(size_t n, size_t size);
void *ch_xrealloc(void *p, size_t n);
char *ch_xstrdup(const char *s);

void ch_buf_init(ch_buf *b);
void ch_buf_free(ch_buf *b);
void ch_buf_reserve(ch_buf *b, size_t extra);
void ch_buf_put(ch_buf *b, const void *data, size_t n);
void ch_buf_zero(ch_buf *b, size_t n);
void ch_buf_u8(ch_buf *b, uint8_t v);
void ch_buf_u16(ch_buf *b, uint16_t v);
void ch_buf_u32(ch_buf *b, uint32_t v);
/* Pad with zero bytes until len is a multiple of 'align'. */
void ch_buf_align(ch_buf *b, size_t align);

uint16_t ch_rd16(const uint8_t *p);
uint32_t ch_rd32(const uint8_t *p);
void ch_wr16(uint8_t *p, uint16_t v);
void ch_wr32(uint8_t *p, uint32_t v);

/* Whole-file I/O. ch_read_file returns 0 on success, -1 if the file cannot be read. */
int ch_read_file(const char *path, ch_buf *out);
int ch_write_file(const char *path, const void *data, size_t n);
/* A new file, open for writing (binary). NULL if it cannot be made; errno is EEXIST if something of that name
 * is there, whether or not it can be read: the test and the creation are one call. */
FILE *ch_create_new(const char *path);

/* Path helpers. ch_abspath returns a malloc'd absolute path: symlinks are resolved when the
 * path exists (realpath on POSIX; MSVC _fullpath is lexical — symlinks unresolved there);
 * a nonexistent path falls back to a lexical absolute path. ch_dirname returns a malloc'd
 * parent directory; ch_basename points into its argument. */
char *ch_abspath(const char *path);
char *ch_dirname(const char *path);
const char *ch_basename(const char *path);
char *ch_path_join(const char *dir, const char *rel);
int ch_path_is_absolute(const char *path);
int ch_path_exists(const char *path);
/* Create a directory and its missing parents (mkdir -p). Returns 0 on success. */
int ch_mkdirs(const char *path);
/* The entries of a directory, without "." and "..", sorted by strcmp (WSS step 0c, 2026-12-20):
 * returns their number with *names set (malloc'd; free with ch_free_names), or -1 if the directory
 * cannot be read. */
long ch_list_dir(const char *dir, char ***names);
void ch_free_names(char **names, long n);

/* "1234567" -> "1,234,567" (Python's "{:,}"); returns a pointer to a static buffer. */
const char *ch_thousands(unsigned long long v);

#ifdef __cplusplus
}
#endif
#endif
