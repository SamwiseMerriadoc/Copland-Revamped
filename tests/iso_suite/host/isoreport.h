/* isoreport.h — reads the ISO Runner's "ISO|..." records out of one or more run logs (cst_report.json, or
 * a console log for a single run) and prints the report: per test the verdict over all runs, the area
 * table, the findings, and for ISO-6 the comparison of a load pass with the pass at rest. */
#ifndef ISOREPORT_H
#define ISOREPORT_H

#include <stddef.h>
#include <stdio.h>
#include "iso_core.h"

#define ISO_TESTS 6
#define ISO_MAX_INPUTS 8

typedef struct {
    char **line;                  /* distinct records in order of first appearance, "ISO|..." */
    size_t n, cap;
    int suite_end;                /* the guest reached "SUITE END" */
    unsigned finds[ISO_TESTS + 1];  /* FIND lines the runner printed per test, repeats included */
} iso_log;

/* what two runs must share to be merged, from cst_report.json's "machine", "ram_mb" and "provenance" */
typedef struct {
    int present;
    char machine[16], disk[65], runner[65], rom[65], emulator[65];
    unsigned long ram_mb;
} iso_meta;

typedef struct {
    const char *name;             /* shown in the report */
    iso_log log;
    iso_meta meta;
} iso_input;

/* Adds every record found in text (a record ends at a quote, backslash or line end). 0, or -1 out of memory. */
int iso_log_add(iso_log *log, const char *text, size_t len);
void iso_log_free(iso_log *log);
/* Copies field k (0 = "ISO") of a '|' separated record into out; 0 when there is no such field. */
int iso_field(const char *record, int k, char *out, size_t cap);
/* The verdict one run recorded for ISO-<t> (1..6); *found 0 when there is none. A FAIL finding wins. */
iso_verdict iso_log_verdict(const iso_log *log, int t, int *found);
/* Fills meta from a cst_report.json; meta->present stays 0 when text is not one. */
void iso_meta_read(iso_meta *meta, const char *text, size_t len);
/* 1 and a sentence in out when a and b may not be merged, 0 when they may. */
int iso_meta_differs(const iso_meta *a, const iso_meta *b, char *out, size_t cap);
/* Prints the report over n runs. Returns 0 every test PASS or N/A, 1 a FAIL, 2 incomplete (SKIP, missing,
 * no SUITE END), 3 the runs may not be merged. */
int iso_report(const iso_input *in, int n, FILE *out);

#endif /* ISOREPORT_H */
