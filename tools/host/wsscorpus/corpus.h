/*
 * corpus.h — shared parts of wsscorpus (ADR-0012): the manifest, MacBinary II copies and the golden
 * image, used by wsscorpus.c (info / check / lint) and links.c (WS-L link closure, step 0c).
 */
#ifndef WSSCORPUS_CORPUS_H
#define WSSCORPUS_CORPUS_H

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"

#include <stddef.h>
#include <stdint.h>

#define NFIELDS 11
enum { F_ID, F_KIND, F_SOURCE, F_NAME, F_VERSION, F_MAIN, F_DATA, F_RSRC, F_EXPECT, F_KNOWN, F_EVIDENCE };

/* ---------- MacBinary II ---------- */

typedef struct {
    uint8_t name[64]; /* name_len bytes, MacRoman */
    unsigned name_len;
    char type[5], creator[5];
    uint32_t dlen, rlen;
    char dhex[65], rhex[65];
    uint8_t *data; /* the data fork, when MB_KEEP_DATA */
    uint8_t *rsrc; /* the resource fork, when MB_KEEP_RSRC */
} mb_file;

#define MB_KEEP_RSRC 1u
#define MB_KEEP_DATA 2u

/* 0 = read, 1 = cannot open, -1 = not MacBinary II or truncated (err says why). Free mb->data and
 * mb->rsrc with free(). */
int mb_read(const char *path, unsigned keep, mb_file *mb, char *err, size_t errlen);

/* Bytes that may be MacRoman: printable ASCII as is, the rest as \xNN. */
void put_escaped(const uint8_t *s, size_t n);

/* ---------- the manifest ---------- */

typedef struct {
    char *f[NFIELDS];
    unsigned line;
} row;

/* 0, or 2 after printing every format error. */
int load_manifest(const char *path, row **rows_out, size_t *n_out);
void free_rows(row *rows, size_t n);

/* ---------- the golden image, opened on first use (read-only; Rule 15) ---------- */

typedef struct {
    const char *path;
    int open;
    ch_hfs v;
    ch_hfs_file *files;
    size_t n;
} golden;

void golden_load(golden *g);
/* The file whose path after the volume name is hfs_path (":Folder:File"), or NULL. */
const ch_hfs_file *golden_find(golden *g, const char *hfs_path);
void golden_close(golden *g);
/* 1 when the fork's three inline extents hold all of its bytes (ch_hfs_read_fork would not die). */
int golden_fork_inline(const golden *g, const uint16_t exts[6], uint32_t length);

int cmd_links(int argc, char **argv);
int cmd_scan(int argc, char **argv);

#endif
