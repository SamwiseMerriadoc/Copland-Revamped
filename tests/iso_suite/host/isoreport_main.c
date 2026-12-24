/* usage: isoreport FILE...   (cst_report.json of each run of one machine and disk, or one console log);
 * exit: see isoreport.h, 3 usage, read error or runs that may not be merged */
#include "isoreport.h"

#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    static iso_input in[ISO_MAX_INPUTS];
    int i, rc = 3, n = argc - 1;
    if (n < 1 || n > ISO_MAX_INPUTS) {
        fprintf(stderr, "usage: isoreport FILE... (1 to %d files)\n", ISO_MAX_INPUTS);
        return 3;
    }
    for (i = 0; i < n; i++) {
        FILE *f = fopen(argv[i + 1], "rb");
        char *text = NULL;
        size_t len = 0, cap = 0, got;
        in[i].name = argv[i + 1];
        if (!f) {
            fprintf(stderr, "isoreport: cannot open %s\n", argv[i + 1]);
            goto out;
        }
        do {
            if (cap - len < 65536u) {
                char *grown = (char *)realloc(text, cap + 1048576u);
                if (!grown) {
                    fprintf(stderr, "isoreport: out of memory\n");
                    free(text);
                    fclose(f);
                    goto out;
                }
                text = grown;
                cap += 1048576u;
            }
            got = fread(text + len, 1, cap - len, f);
            len += got;
        } while (got > 0u);
        fclose(f);
        iso_meta_read(&in[i].meta, text, len);
        if (iso_log_add(&in[i].log, text, len) != 0) {
            fprintf(stderr, "isoreport: out of memory\n");
            free(text);
            goto out;
        }
        free(text);
    }
    rc = iso_report(in, n, stdout);
out:
    for (i = 0; i < n; i++) iso_log_free(&in[i].log);
    return rc;
}
