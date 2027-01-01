/*
 * test_launch_probe_paths.c — every program path in tests/launch_probe/launch_probe.c names a real file of
 * the expected type on a golden image, so a wrong path is found without an emulator. A desktop printer or
 * an alias of the same name has no data fork and another type. The paths are read from the probe's source.
 *
 * usage: test_launch_probe_paths <launch_probe.c> <golden image>
 * Exit status 77 (CTest: Skipped) when the golden image is not there.
 */
#include <stdio.h>
#include <string.h>

#include "coplandhost/buf.h"
#include "coplandhost/hfs.h"

/* Finder types, in the probe's order: all five paths name programs (the last is AppleTalk Setup). */
static const char *const want_type[] = { "APPL", "APPL", "APPL", "APPL", "APPL" };
enum { NPATHS = sizeof want_type / sizeof want_type[0] };

int main(int argc, char **argv)
{
    static char paths[NPATHS][128];
    ch_buf src, img, ct;
    ch_hfs v;
    ch_hfs_file *files = NULL;
    size_t n, i, found = 0, k;
    const char *p;
    int failures = 0;

    if (argc != 3) {
        fprintf(stderr, "usage: %s <launch_probe.c> <golden image>\n", argv[0]);
        return 2;
    }
    {
        FILE *f = fopen(argv[2], "rb");
        if (!f) {
            printf("skipped: %s is not there\n", argv[2]);
            return 77;
        }
        fclose(f);
    }
    ch_buf_init(&src);
    ch_buf_init(&img);
    ch_buf_init(&ct);
    if (ch_read_file(argv[1], &src) != 0 || ch_read_file(argv[2], &img) != 0)
        ch_die("cannot read %s or %s", argv[1], argv[2]);
    ch_buf_put(&src, "", 1);
    for (p = (const char *)src.p; (p = strstr(p, "return \":")) != NULL; p++) {
        const char *s = p + 8, *e = strchr(s, '"');
        if (!e || (size_t)(e - s) >= sizeof paths[0] || found == NPATHS)
            ch_die("unexpected program paths in %s", argv[1]);
        memcpy(paths[found], s, (size_t)(e - s));
        paths[found++][e - s] = 0;
    }
    if (found != NPATHS)
        ch_die("%s has %d program paths, not %d", argv[1], (int)found, (int)NPATHS);

    ch_hfs_open(argv[2], &v);
    n = ch_hfs_catalog(&v, &files);
    ch_hfs_read_fork_buf(&v, &img, v.ct_exts, v.ct_fl_sz, &ct);
    for (k = 0; k < NPATHS; k++) {
        const ch_hfs_file *f = NULL;
        for (i = 0; i < n && !f; i++) {
            const char *colon = strchr(files[i].path, ':'); /* after the volume's name */
            if (colon && strcmp(colon, paths[k]) == 0)
                f = &files[i];
        }
        if (!f) {
            fprintf(stderr, "FAIL %s: no such file\n", paths[k]);
            failures++;
        } else {
            /* the Finder type: 4 bytes into the catalog record's data */
            const uint8_t *type = ct.p + f->leaf_node * 512u + f->data_off + 4;
            if (memcmp(type, want_type[k], 4) != 0 || f->d_lg_len == 0) {
                fprintf(stderr, "FAIL %s: type %.4s, data %lu bytes (wanted %s with data)\n", paths[k],
                        (const char *)type, (unsigned long)f->d_lg_len, want_type[k]);
                failures++;
            }
        }
    }
    ch_hfs_free_catalog(files, n);
    ch_hfs_close(&v);
    ch_buf_free(&src);
    ch_buf_free(&img);
    ch_buf_free(&ct);
    return failures ? 1 : 0;
}
