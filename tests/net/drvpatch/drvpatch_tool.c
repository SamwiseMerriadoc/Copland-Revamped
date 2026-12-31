/* drvpatch_tool -- check or apply one of the two binary patches (see drvpatch.h). PROPOSAL for review, not approved.
 *   drvpatch_tool check ethdrv|otlib-guard FILE
 *   drvpatch_tool apply ethdrv|otlib-guard FILE --out OUT     (FILE is only read; OUT must differ from FILE; refuses on any mismatch)
 *   drvpatch_tool list
 * Exit: 0 ok, 1 already patched, 2 usage, 3 refused, 4 I/O error. Prints the input SHA-256 and, for apply, the output SHA-256. */
#include "drvpatch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned char *slurp(const char *path, size_t *len)
{
    FILE *f = fopen(path, "rb");
    unsigned char *b = NULL;
    long n;
    if (f == NULL) return NULL;
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) { fclose(f); return NULL; }
    b = (unsigned char *)malloc(n > 0 ? (size_t)n : 1u);
    if (b != NULL && n > 0 && fread(b, 1, (size_t)n, f) != (size_t)n) { free(b); b = NULL; }
    fclose(f);
    if (b != NULL) *len = (size_t)n;
    return b;
}

static void usage(void)
{
    fprintf(stderr, "usage: drvpatch_tool check ethdrv|otlib-guard FILE\n"
                    "       drvpatch_tool apply ethdrv|otlib-guard FILE --out OUT\n"
                    "       drvpatch_tool list\n");
}

int main(int argc, char **argv)
{
    const dp_patch *p;
    unsigned char *buf;
    size_t len = 0;
    char sha_in[65], sha_out[65];
    int r, apply;
    unsigned i;

    if (argc == 2 && strcmp(argv[1], "list") == 0) {
        const char *names[2];
        names[0] = "ethdrv"; names[1] = "otlib-guard";
        for (i = 0; i < 2; i++) {
            p = dp_find(names[i]);
            printf("%s: %s\n  input %lu bytes sha256 %s\n  words at file offset 0x%lx..0x%lx (%u words)\n", p->name, p->what, p->in_size, p->in_sha256,
                   p->file_off, p->file_off + 4ul * p->nwords, p->nwords);
        }
        return 0;
    }
    if (argc < 4 || (strcmp(argv[1], "check") != 0 && strcmp(argv[1], "apply") != 0)) { usage(); return 2; }
    apply = strcmp(argv[1], "apply") == 0;
    p = dp_find(argv[2]);
    if (p == NULL) { fprintf(stderr, "unknown patch '%s'\n", argv[2]); usage(); return 2; }
    if (apply && !(argc == 6 && strcmp(argv[4], "--out") == 0)) { usage(); return 2; }
    if (!apply && argc != 4) { usage(); return 2; }
    if (apply && strcmp(argv[3], argv[5]) == 0) { fprintf(stderr, "refusing: OUT is the same path as FILE\n"); return 2; }
    buf = slurp(argv[3], &len);
    if (buf == NULL) { fprintf(stderr, "cannot read %s\n", argv[3]); return 4; }
    dp_sha256_hex(buf, len, sha_in);
    printf("patch   : %s (%s)\ninput   : %s, %lu bytes\nin  sha256: %s\n", p->name, p->what, argv[3], (unsigned long)len, sha_in);
    if (!apply) {
        r = dp_check(p, buf, len);
        printf("check   : %s\n", dp_strerror(r));
        free(buf);
        return r == DP_OK ? 0 : r == DP_ALREADY ? 1 : 3;
    }
    r = dp_apply(p, buf, len);
    if (r == DP_ALREADY) { printf("apply   : %s; nothing written\n", dp_strerror(r)); free(buf); return 1; }
    if (r != DP_OK) { printf("apply   : %s; nothing written\n", dp_strerror(r)); free(buf); return 3; }
    {
        FILE *f = fopen(argv[5], "wb");
        if (f == NULL || fwrite(buf, 1, len, f) != len || fclose(f) != 0) { fprintf(stderr, "cannot write %s\n", argv[5]); free(buf); return 4; }
    }
    dp_sha256_hex(buf, len, sha_out);
    printf("apply   : ok, %u words at file offset 0x%lx..0x%lx rewritten\nout sha256: %s\noutput  : %s\n", p->nwords, p->file_off,
           p->file_off + 4ul * p->nwords, sha_out, argv[5]);
    free(buf);
    return 0;
}
