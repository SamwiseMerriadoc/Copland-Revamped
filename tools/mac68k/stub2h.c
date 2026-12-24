/* stub2h.c -- emit a C header from an assembled 68K stub (68K toolchain Phase 2, B4; Claude, 2026-12-19).
 *
 * The Blue Box layer installs small 68K stubs that are today hand-encoded as uint16_t arrays in
 * source/copland/system/blue_box_68k_exception_vectors.c. Phase 2 of the 68K toolchain
 * (documentation/development/B4_68K_Toolchain_Research_Brief.md) assembles them from .s sources with
 * GNU as instead; this tool turns the assembler's output into the same C array, byte for byte.
 *
 * usage: stub2h NAME CODE.bin NM.txt [--rows R] [--out FILE]
 *   NAME     the C array's name, e.g. gPack7Stub (kept as it is; it must start with 'g', or 'k' with --const)
 *   CODE.bin the flat .text section (m68k-linux-gnu-objcopy -O binary -j .text), big-endian words
 *   NM.txt   the text output of m68k-linux-gnu-nm for the same object: "<hex value> <type> <name>" lines
 *   --rows R the code holds R stubs of equal size, emitted as NAME[R][words/R] (e.g. gFixMathStubs[4][10])
 *   --const  emit "static const uint16_t" (guest test code, never patched); NAME may then start with 'k'
 *   --out    write the header there instead of standard output
 *
 * The header has, in this order:
 *   - one "#define k<Stem>Patch_<Label>_WordOffset <n>" per symbol named "patch_<Label>", where <Stem> is
 *     NAME without its first letter (offsets count 16-bit words from the start of the code; with --rows,
 *     from the start of the first stub, and every patch label must lie in the first stub);
 *   - "static uint16_t NAME[...] = { ... };" -- writable unless --const: the Blue Box layer writes the patch
 *     words at install time, and a const array would move to another section and change the PEF.
 * Refused (exit 1, nothing written): an odd code length, a patch label at an odd byte offset or outside
 * the (first) stub, a row count that does not divide the words, a bad NAME.
 */
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { kMaxCode = 64 * 1024, kMaxPatches = 64, kMaxLabel = 64 };

typedef struct {
    char label[kMaxLabel];
    unsigned long offset; /* bytes */
} Patch;

static int fail(const char *msg, const char *arg)
{
    fprintf(stderr, "stub2h: %s%s%s\n", msg, arg ? ": " : "", arg ? arg : "");
    return 1;
}

static int valid_name(const char *n, int is_const)
{
    if ((n[0] != 'g' && !(is_const && n[0] == 'k')) || !n[1])
        return 0;
    for (const char *p = n; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || *p == '_'))
            return 0;
    return 1;
}

/* Reads "<hex> <type> <name>" lines; keeps names starting with "patch_". Returns the count or -1. */
static int read_patches(const char *path, Patch *out)
{
    FILE *f = fopen(path, "r");
    char line[256];
    int n = 0;
    if (!f)
        return -1;
    while (fgets(line, sizeof line, f)) {
        char value[32], type[8], name[160];
        if (sscanf(line, "%31s %7s %159s", value, type, name) != 3)
            continue;
        if (strncmp(name, "patch_", 6) != 0)
            continue;
        if (n == kMaxPatches || strlen(name + 6) >= kMaxLabel || !name[6]) {
            fclose(f);
            return -1;
        }
        char *end = NULL;
        errno = 0;
        unsigned long v = strtoul(value, &end, 16);
        if (errno || !end || *end) {
            fclose(f);
            return -1;
        }
        strcpy(out[n].label, name + 6);
        out[n].offset = v;
        n++;
    }
    fclose(f);
    return n;
}

int main(int argc, char **argv)
{
    const char *name = NULL, *code_path = NULL, *nm_path = NULL, *out_path = NULL;
    unsigned long rows = 0;
    int pos = 0;
    int is_const = 0;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--rows") == 0 && i + 1 < argc) {
            char *end = NULL;
            rows = strtoul(argv[++i], &end, 10);
            if (!end || *end || rows == 0)
                return fail("bad --rows value", argv[i]);
        } else if (strcmp(argv[i], "--const") == 0) {
            is_const = 1;
        } else if (strcmp(argv[i], "--out") == 0 && i + 1 < argc) {
            out_path = argv[++i];
        } else if (pos == 0) {
            name = argv[i], pos++;
        } else if (pos == 1) {
            code_path = argv[i], pos++;
        } else if (pos == 2) {
            nm_path = argv[i], pos++;
        } else {
            return fail("unexpected argument", argv[i]);
        }
    }
    if (pos != 3) {
        fprintf(stderr, "usage: stub2h NAME CODE.bin NM.txt [--rows R] [--const] [--out FILE]\n");
        return 1;
    }
    if (!valid_name(name, is_const))
        return fail("NAME must be a C identifier starting with 'g' ('k' too with --const)", name);

    static unsigned char code[kMaxCode + 1];
    FILE *f = fopen(code_path, "rb");
    if (!f)
        return fail("cannot read", code_path);
    size_t len = fread(code, 1, sizeof code, f);
    fclose(f);
    if (len == 0 || len > kMaxCode)
        return fail("code is empty or larger than 64 KiB", code_path);
    if (len & 1u)
        return fail("code length is odd", code_path);
    unsigned long words = (unsigned long)len / 2u;
    unsigned long per = words;
    if (rows) {
        if (words % rows)
            return fail("--rows does not divide the code into equal stubs", NULL);
        per = words / rows;
    }

    static Patch patches[kMaxPatches];
    int np = read_patches(nm_path, patches);
    if (np < 0)
        return fail("cannot read the nm output, or a patch_ line is malformed", nm_path);
    for (int i = 0; i < np; i++) {
        if (patches[i].offset & 1u)
            return fail("patch label at an odd byte offset", patches[i].label);
        if (patches[i].offset / 2u >= per)
            return fail(rows ? "patch label outside the first stub" : "patch label outside the code",
                        patches[i].label);
    }

    FILE *o = stdout;
    /* Binary mode: the header has LF line ends on every host (text mode would write CRLF on Windows). */
    if (out_path && !(o = fopen(out_path, "wb")))
        return fail("cannot write", out_path);
    /* Base name only: a full path would put the build host's directories (and user name) into the header. */
    const char *base = code_path;
    for (const char *p = code_path; *p; p++)
        if (*p == '/' || *p == '\\')
            base = p + 1;
    fprintf(o, "/* Generated by tools/mac68k/stub2h from %s; do not edit. */\n", base);
    for (int i = 0; i < np; i++)
        fprintf(o, "#define k%sPatch_%s_WordOffset %lu\n", name + 1, patches[i].label, patches[i].offset / 2u);
    if (rows)
        fprintf(o, "static %suint16_t %s[%lu][%lu] = {\n", is_const ? "const " : "", name, rows, per);
    else
        fprintf(o, "static %suint16_t %s[%lu] = {", is_const ? "const " : "", name, words);
    for (unsigned long r = 0; r < (rows ? rows : 1); r++) {
        if (rows)
            fprintf(o, "    {");
        for (unsigned long w = 0; w < per; w++) {
            unsigned long k = (r * per + w) * 2u;
            unsigned v = ((unsigned)code[k] << 8) | code[k + 1];
            fprintf(o, "%s0x%04X", w ? ", " : " ", v);
        }
        if (rows)
            fprintf(o, " },\n");
    }
    fputs(rows ? "};\n" : " };\n", o);
    if (out_path && fclose(o) != 0)
        return fail("cannot finish writing", out_path);
    return 0;
}
