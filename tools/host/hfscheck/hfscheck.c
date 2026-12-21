/*
 * hfscheck — read-only consistency check of the classic HFS volume in a Copland disk image.
 *
 *   hfscheck <image>        exit 0 clean, 1 problems found, 2 image cannot be read
 *
 * Developer tool and the engine of copland_play's disk check (libcoplandhost hfs_check.c).
 * Never writes to the image.
 */
#include "coplandhost/buf.h"
#include "coplandhost/hfs_check.h"

#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    ch_hfs_check r;
    size_t i;
    if (argc == 2 && (strcmp(argv[1], "--help") == 0 || strcmp(argv[1], "-h") == 0)) {
        puts("usage: hfscheck <image>\n"
             "Read-only HFS consistency check. Exit 0: clean; 1: problems; 2: cannot read the image.");
        return 0;
    }
    if (argc != 2) {
        fputs("usage: hfscheck <image>\n", stderr);
        return 2;
    }
    if (ch_hfs_check_image(argv[1], &r) != 0) {
        fprintf(stderr, "hfscheck: %s\n", r.error);
        return 2;
    }
    for (i = 0; i < r.n_problems; i++)
        printf("PROBLEM [%s] %s\n", r.problems[i].code, r.problems[i].text);
    if (r.n_dropped)
        printf("... and %lu more problems not listed\n", (unsigned long)r.n_dropped);
    for (i = 0; i < r.n_notes; i++)
        printf("note [%s] %s\n", r.notes[i].code, r.notes[i].text);
    printf("%s: %lu problems; %lu files, %lu folders, %lu allocation blocks, %lu B-tree nodes checked\n", argv[1],
           (unsigned long)ch_hfs_check_total(&r), (unsigned long)r.n_files, (unsigned long)r.n_folders,
           (unsigned long)r.n_alloc_blocks, (unsigned long)r.n_btree_nodes);
    i = ch_hfs_check_total(&r);
    ch_hfs_check_free(&r);
    return i ? 1 : 0;
}
