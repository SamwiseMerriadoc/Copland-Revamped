/*
 * sdkrules.c -- the developer kit's calling rules, worked out from Apple's headers (C99, ADR-0009).
 *
 * The result holds Apple's names in bulk, so it is made on the local computer and never committed
 * (tools/sdk/make_rules.sh). Three steps:
 *
 *   1. The PowerPC compiler lists the headers' prototypes (gcc -aux-info).
 *   sdkrules probe --aux AUX --include HEADER... --out PROBE.c
 *   2. The compiler compiles PROBE.c, which holds for every function the size and kind of its result
 *      and of each argument, as the compiler itself sees them.
 *   sdkrules rules --probe PROBE.o --kit KIT... --library NAME... --out RULES [--missing FILE]
 *   3. One rule for every call of the named libraries that the kit lists (the calls D11E4 exports) and
 *      the headers declare. A call of a kit list without a prototype gets no rule and is listed in
 *      FILE, so a build that uses it stops.
 *
 * Rules (tools/host/sdkbuild): "plain", "stack=N", "data", or "no=REASON" for what our compiler passes
 * differently from Apple's (structures by value, 64-bit numbers, floating point, variable arguments).
 */
#include "coplandhost/buf.h"
#include "coplandhost/elf32.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void)
{
    fprintf(stderr, "usage: sdkrules probe --aux AUX --include HEADER... --out PROBE.c\n"
                    "       sdkrules rules --probe PROBE.o --kit KIT... --library NAME... --out RULES"
                    " [--missing FILE]\n");
    exit(2);
}

static void put(ch_buf *b, const char *s) { ch_buf_put(b, s, strlen(s)); }

static void write_text(const char *path, const ch_buf *b)
{
    if (ch_write_file(path, b->p ? (const void *)b->p : "", b->len) != 0)
        ch_die("cannot write %s", path);
}

/* A text file as a NUL-terminated string. */
static void read_text(const char *path, ch_buf *b)
{
    if (ch_read_file(path, b) != 0)
        ch_die("cannot read %s", path);
    ch_buf_u8(b, 0);
}

typedef struct {
    const char **v;
    size_t n, cap;
} strings;

static void add(strings *s, const char *v)
{
    if (s->n == s->cap) {
        s->cap = s->cap ? s->cap * 2 : 256;
        s->v = (const char **)ch_xrealloc((void *)s->v, s->cap * sizeof *s->v);
    }
    s->v[s->n++] = v;
}

static int holds(const strings *s, const char *v)
{
    for (size_t i = 0; i < s->n; i++)
        if (strcmp(s->v[i], v) == 0)
            return 1;
    return 0;
}

/* ---------- step 2: the probe ---------- */

static int is_name_char(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

/* The words SDK_P(type) or the pointer value for an array type (which has no size of its own). */
static void put_type(ch_buf *out, const char *type)
{
    size_t n = strlen(type);
    if (n && type[n - 1] == ']') {
        put(out, "SDK_POINTER");
        return;
    }
    put(out, "SDK_P(");
    put(out, type);
    put(out, ")");
}

/* One line of -aux-info: "extern RESULT name (TYPE, TYPE);". Anything else is left out. */
static void probe_line(char *line, ch_buf *out, strings *seen, unsigned long *skipped)
{
    if (strncmp(line, "/*", 2) == 0) {
        char *e = strstr(line, "*/");
        if (!e)
            return;
        line = e + 2;
    }
    while (*line == ' ')
        line++;
    if (strncmp(line, "extern ", 7) != 0)
        return;
    line += 7;
    char *open = strchr(line, '(');
    if (!open || open == line)
        return;
    if (open[1] == '*') { /* a function that returns a routine pointer */
        (*skipped)++;
        return;
    }
    char *name_end = open;
    while (name_end > line && name_end[-1] == ' ')
        name_end--;
    char *name = name_end;
    while (name > line && is_name_char(name[-1]))
        name--;
    if (name == name_end)
        return;
    /* the parameter list, up to its closing bracket; commas inside brackets do not split */
    char *p = open + 1;
    int depth = 0;
    strings params = {NULL, 0, 0};
    char *start = p;
    for (; *p; p++) {
        if (*p == '(') {
            depth++;
        } else if (*p == ')' && depth) {
            depth--;
        } else if ((*p == ',' && !depth) || *p == ')') {
            int last = *p == ')';
            *p = '\0';
            while (*start == ' ')
                start++;
            add(&params, start);
            start = p + 1;
            if (last)
                break;
        }
    }
    *name_end = '\0';
    if (holds(seen, name)) {
        free((void *)params.v);
        return;
    }
    add(seen, name);
    int varargs = params.n && strcmp(params.v[params.n - 1], "...") == 0;
    if (varargs)
        params.n--;
    if (params.n == 1 && strcmp(params.v[0], "void") == 0)
        params.n = 0;
    else if (params.n == 1 && !params.v[0][0]) { /* "()": the arguments are not declared */
        (*skipped)++;
        free((void *)params.v);
        return;
    }
    /* the result type: what stands before the name */
    char *end = name;
    while (end > line && end[-1] == ' ')
        end--;
    char held = *end;
    *end = '\0';
    put(out, "const unsigned long sdkp_");
    put(out, name);
    put(out, "[] = {");
    if (strcmp(line, "void") == 0)
        put(out, "0");
    else
        put_type(out, line);
    *end = held;
    char count[32];
    snprintf(count, sizeof count, ", %luUL", (unsigned long)params.n | (varargs ? 0x80000000UL : 0UL));
    put(out, count);
    for (size_t i = 0; i < params.n; i++) {
        put(out, ", ");
        put_type(out, params.v[i]);
    }
    put(out, "};\n");
    free((void *)params.v);
}

static int cmd_probe(int argc, char **argv)
{
    const char *aux = NULL, *out_path = NULL;
    strings includes = {NULL, 0, 0};
    for (int i = 0; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--aux") == 0)
            aux = argv[i + 1];
        else if (strcmp(argv[i], "--out") == 0)
            out_path = argv[i + 1];
        else if (strcmp(argv[i], "--include") == 0)
            add(&includes, argv[i + 1]);
        else
            usage();
    }
    if (!aux || !out_path || (argc & 1))
        usage();
    ch_buf text, out;
    read_text(aux, &text);
    ch_buf_init(&out);
    put(&out, "/* Made by sdkrules probe: compile only. */\n");
    for (size_t i = 0; i < includes.n; i++) {
        put(&out, "#include <");
        put(&out, includes.v[i]);
        put(&out, ">\n");
    }
    put(&out, "#define SDK_P(T) ((unsigned long)sizeof(__typeof__(T)) << 8 |"
              " (unsigned long)__builtin_classify_type(*(__typeof__(T) *)0))\n"
              "#define SDK_POINTER (4UL << 8 | 5UL)\n");
    strings seen = {NULL, 0, 0};
    unsigned long skipped = 0;
    char *line = (char *)text.p;
    while (*line) {
        char *e = line + strcspn(line, "\r\n");
        char next = *e;
        *e = '\0';
        probe_line(line, &out, &seen, &skipped);
        line = next ? e + 1 : e;
    }
    write_text(out_path, &out);
    unsigned long probed = 0;
    for (const char *q = (const char *)out.p, *end = q + out.len; q + 11 <= end; q++)
        if (memcmp(q, "const unsig", 11) == 0)
            probed++;
    printf("sdkrules: %lu functions probed, %lu left out\n", probed, skipped);
    free((void *)seen.v);
    free((void *)includes.v);
    ch_buf_free(&text);
    ch_buf_free(&out);
    return 0;
}

/* ---------- step 3: the rules ---------- */

/* The values of GCC's __builtin_classify_type that matter here. */
enum { kReal = 8, kRecord = 12, kUnion = 13, kInteger = 1, kEnumeral = 3 };

/* The rule of one probed function: v[0] result, v[1] argument count, then the arguments. */
static void rule_of(const uint8_t *v, size_t bytes, char *rule, size_t room)
{
    uint32_t result = ch_rd32(v), count = ch_rd32(v + 4);
    uint32_t n = count & 0x7FFFFFFFu;
    const char *no = NULL;
    if (bytes < 8 + 4 * (size_t)n)
        ch_die("probe: a record is shorter than its argument count");
    if (count & 0x80000000u)
        no = "a variable number of arguments";
    if (result) {
        uint32_t kind = result & 0xFFu, size = result >> 8;
        if (kind == kRecord || kind == kUnion)
            no = "a structure is returned (not tried with our compiler)";
        else if (kind == kReal)
            no = "a floating-point result";
        else if ((kind == kInteger || kind == kEnumeral) && size > 4)
            no = "a 64-bit result";
    }
    for (uint32_t i = 0; i < n && !no; i++) {
        uint32_t a = ch_rd32(v + 8 + 4 * (size_t)i), kind = a & 0xFFu, size = a >> 8;
        if (kind == kRecord || kind == kUnion)
            no = "a structure passed by value";
        else if (kind == kReal)
            no = "a floating-point argument";
        else if ((kind == kInteger || kind == kEnumeral) && size > 4)
            no = "a 64-bit number";
    }
    if (!no && n > 16)
        no = "more than 16 words of arguments";
    if (no)
        snprintf(rule, room, "no=%s", no);
    else if (n > 8)
        snprintf(rule, room, "stack=%u", (unsigned)(n - 8));
    else
        snprintf(rule, room, "plain");
}

static const ch_sym *find_probe(const ch_elf *e, const char *name)
{
    for (size_t i = 0; i < e->nsym; i++)
        if (strncmp(e->sym[i].name, "sdkp_", 5) == 0 && strcmp(e->sym[i].name + 5, name) == 0)
            return &e->sym[i];
    return NULL;
}

static int cmp_string(const void *a, const void *b)
{
    return strcmp(*(const char *const *)a, *(const char *const *)b);
}

static int cmd_rules(int argc, char **argv)
{
    const char *probe = NULL, *out_path = NULL, *missing = NULL;
    strings kits = {NULL, 0, 0}, libraries = {NULL, 0, 0};
    for (int i = 0; i + 1 < argc; i += 2) {
        if (strcmp(argv[i], "--probe") == 0)
            probe = argv[i + 1];
        else if (strcmp(argv[i], "--kit") == 0)
            add(&kits, argv[i + 1]);
        else if (strcmp(argv[i], "--library") == 0)
            add(&libraries, argv[i + 1]);
        else if (strcmp(argv[i], "--out") == 0)
            out_path = argv[i + 1];
        else if (strcmp(argv[i], "--missing") == 0)
            missing = argv[i + 1];
        else
            usage();
    }
    if (!probe || !out_path || !kits.n || !libraries.n || (argc & 1))
        usage();
    ch_buf object;
    if (ch_read_file(probe, &object) != 0)
        ch_die("cannot read %s", probe);
    ch_elf elf;
    ch_elf_parse(object.p, object.len, &elf);

    /* the calls: "library TAB name TAB function|data" of every kit, once, for the named libraries */
    strings calls = {NULL, 0, 0};
    ch_buf *texts = (ch_buf *)ch_xmalloc_array(kits.n, sizeof *texts);
    for (size_t k = 0; k < kits.n; k++) {
        read_text(kits.v[k], &texts[k]);
        char *line = (char *)texts[k].p;
        while (*line) {
            char *e = line + strcspn(line, "\r\n");
            char next = *e;
            *e = '\0';
            char *tab = strchr(line, '\t');
            if (tab) {
                *tab = '\0';
                int wanted = holds(&libraries, line);
                *tab = '\t';
                if (wanted)
                    add(&calls, line);
            }
            line = next ? e + 1 : e;
        }
    }
    if (calls.n)
        qsort((void *)calls.v, calls.n, sizeof *calls.v, cmp_string);

    ch_buf rules, without;
    ch_buf_init(&rules);
    ch_buf_init(&without);
    put(&rules, "# Calling rules worked out from Apple's headers (tools/sdk/make_rules.sh). Local file.\n");
    unsigned long ruled = 0, unruled = 0;
    for (size_t i = 0; i < calls.n; i++) {
        if (i && strcmp(calls.v[i], calls.v[i - 1]) == 0)
            continue;
        const char *lib = calls.v[i];
        const char *name = strchr(lib, '\t') + 1;
        const char *type = strchr(name, '\t');
        if (!type)
            ch_die("kit line without three fields: %s", name);
        char library[128], call[256], rule[80];
        snprintf(library, sizeof library, "%.*s", (int)(name - 1 - lib), lib);
        snprintf(call, sizeof call, "%.*s", (int)(type - name), name);
        if (strcmp(type + 1, "data") == 0) {
            snprintf(rule, sizeof rule, "data");
        } else {
            const ch_sym *y = find_probe(&elf, call);
            if (!y || y->shndx == 0 || y->shndx >= elf.nsh || (size_t)y->value + y->size > elf.sh[y->shndx].size) {
                put(&without, library);
                put(&without, " ");
                put(&without, call);
                put(&without, "\n");
                unruled++;
                continue;
            }
            rule_of(elf.sh[y->shndx].bytes + y->value, y->size, rule, sizeof rule);
        }
        put(&rules, library);
        put(&rules, " ");
        put(&rules, call);
        put(&rules, " ");
        put(&rules, rule);
        put(&rules, "\n");
        ruled++;
    }
    write_text(out_path, &rules);
    if (missing)
        write_text(missing, &without);
    printf("sdkrules: %lu calls ruled, %lu without a prototype in the headers\n", ruled, unruled);

    ch_elf_free(&elf);
    ch_buf_free(&object);
    ch_buf_free(&rules);
    ch_buf_free(&without);
    for (size_t k = 0; k < kits.n; k++)
        ch_buf_free(&texts[k]);
    free(texts);
    free((void *)calls.v);
    free((void *)kits.v);
    free((void *)libraries.v);
    return 0;
}

int main(int argc, char **argv)
{
    ch_set_progname("sdkrules");
    if (argc >= 2 && strcmp(argv[1], "probe") == 0)
        return cmd_probe(argc - 2, argv + 2);
    if (argc >= 2 && strcmp(argv[1], "rules") == 0)
        return cmd_rules(argc - 2, argv + 2);
    usage(); /* does not return */
}
