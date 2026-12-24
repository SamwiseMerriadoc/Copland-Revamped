/*
 * sdkbuild.c -- the build command of the developer kit (C99, ADR-0009): C sources and a small
 * description file to a Copland program, server or library, with the kit check on the way.
 *
 *   sdkbuild [options] DESCRIPTION.json
 *       --kits DIR    the kit lists (DIR/<kit>.kit, made by sdkindex: library TAB name TAB function|data)
 *       --no-check    build without kit lists; a call's library then comes from "imports", else from
 *                     the calling rules
 *       --rules FILE  calling rules (repeatable; also "rules" in the description). DIR/headers.rules
 *                     (tools/sdk/make_rules.sh), if there, is read before them
 *       --build DIR   folder for objects, the manifest, the PEF and the result (default "build/sdk")
 *       --out FILE    the MacBinary result (default DIR/<name>.bin)
 *       --sdk DIR     the kit's folder (sdk/): C sources see Apple's headers in DIR/apple (installed by
 *                     sdkheaders) through DIR/include/sdk/compat.h; a server's or driver's sources are
 *                     compiled with BUILDING_PREEMPTIVE_CODE
 *       --cc CMD      PowerPC C compiler      --cflags STR  its flags
 *       --ld CMD      joins several objects   --tools DIR   where elf2pef and mkcfmapp are
 *       --check-only  compile and check, package nothing
 *
 * Each source file is compiled for one kit. Every outside call of its object file is looked up in that
 * kit's list, in the order of the object's relocations; the first call that the kit does not allow stops
 * the build and names the file, the call and the kits that have it. A server's calls must also come from
 * libraries that it can load (not one that needs LowMem). Then every call needs a calling rule,
 * because a call that our compiler and Apple's libraries pass differently compiles without a warning.
 *
 * Description (JSON); paths are relative to the description's folder:
 *   "name"     file and fragment name                   "kit"   default kit of the sources
 *   "kind"     "program" (default), "server", "library"
 *   "sources"  ["a.c", {"file": "w.c", "kit": "worker"}]; a ".o" file is taken as already compiled
 *   "main", "init", "term", "exports"                    as in an elf2pef manifest
 *   "imports"  {"Call": "Library"}: fixes the library    "prefer" ["Library"]: used when a call is in several
 *   "type", "creator", "size_kb", "size_flags"           as mkcfmapp's options
 *   "server"   {"options": 4 (default: started on the first LookupServer; 12 also starts it at start-up), "task_name": "abcd", "task_options": 0, "stack_size": 0,
 *              "name": the name that LookupServer is given (default: the description's name)}
 *   "rules"    ["file.rules"]
 *
 * Rules file: one call a line, "library name rule" separated by blanks; '#' starts a comment. Rules:
 *   plain       at most 8 words of arguments, nothing passed specially
 *   stack=N     N more words (1..8) go on the stack (elf2pef's import_stack_words)
 *   data        a data symbol, not a call
 *   no=REASON   the toolchain cannot make this call yet (a 64-bit value, a structure by value, floating
 *               point, a variable number of arguments)
 *
 * A limit: a worker source that calls a function of an application source in the same program is not
 * detected; only calls that leave the program are checked.
 */
#include "coplandhost/buf.h"
#include "coplandhost/elf32.h"
#include "coplandhost/json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _MSC_VER
#pragma warning(disable : 4996) /* system, fopen */
#endif

static void usage(void)
{
    fprintf(stderr, "usage: sdkbuild [--kits DIR | --no-check] [--rules FILE]... [--build DIR] [--out FILE]\n"
                    "                [--sdk DIR] [--cc CMD] [--cflags STR] [--ld CMD] [--tools DIR] [--check-only] DESC.json\n");
    exit(2);
}

/* ---------- small containers ---------- */

typedef struct {
    char **v;
    size_t n;
} names;

static void names_add(names *l, const char *s)
{
    l->v = (char **)ch_xrealloc(l->v, (l->n + 1) * sizeof *l->v);
    l->v[l->n++] = ch_xstrdup(s);
}

static int names_has(const names *l, const char *s)
{
    for (size_t i = 0; i < l->n; i++)
        if (strcmp(l->v[i], s) == 0)
            return 1;
    return 0;
}

/* library, call and a third word (type or rule) */
typedef struct {
    char *lib, *name, *what;
} entry;

typedef struct {
    entry *v;
    size_t n, cap;
} table;

/* Read "library name word" lines. */
static void table_read(table *t, const char *path)
{
    ch_buf b;
    if (ch_read_file(path, &b) != 0)
        ch_die("cannot read %s", path);
    ch_buf_u8(&b, 0);
    char *p = (char *)b.p;
    unsigned long line = 0;
    while (*p) {
        char *end = p + strcspn(p, "\n");
        char next = *end;
        *end = '\0';
        line++;
        p[strcspn(p, "#\r")] = '\0';
        char *field[3] = {NULL, NULL, NULL};
        char *q = p;
        for (int i = 0; i < 3; i++) {
            q += strspn(q, " \t");
            if (!*q)
                break;
            field[i] = q;
            if (i == 2) { /* the last field is the rest of the line: a rule's reason has blanks */
                size_t n = strlen(q);
                while (n && (q[n - 1] == ' ' || q[n - 1] == '\t'))
                    q[--n] = '\0';
                break;
            }
            q += strcspn(q, " \t");
            if (*q)
                *q++ = '\0';
        }
        if (field[0]) {
            if (!field[2])
                ch_die("%s:%lu: a line needs library, name and one more word", path, line);
            if (t->n == t->cap) {
                t->cap = t->cap ? t->cap * 2 : 256;
                t->v = (entry *)ch_xrealloc(t->v, t->cap * sizeof *t->v);
            }
            t->v[t->n].lib = ch_xstrdup(field[0]);
            t->v[t->n].name = ch_xstrdup(field[1]);
            t->v[t->n].what = ch_xstrdup(field[2]);
            t->n++;
        }
        p = next ? end + 1 : end;
    }
    ch_buf_free(&b);
}

/* The last entry for (lib, name), so a later rules file corrects an earlier one. */
static const entry *table_find(const table *t, const char *lib, const char *name)
{
    for (size_t i = t->n; i > 0; i--)
        if (strcmp(t->v[i - 1].name, name) == 0 && strcmp(t->v[i - 1].lib, lib) == 0)
            return &t->v[i - 1];
    return NULL;
}

/* ---------- the description ---------- */

typedef struct {
    const char *src; /* as written */
    const char *kit;
    char *path, *obj;
    ch_buf raw;
    ch_elf elf;
} source;

typedef struct {
    const char *kits_dir, *build_dir, *out, *cc, *cflags, *ld, *tools, *sdk;
    int no_check, check_only;
    names rule_files;
    table rules;
    const cj_value *desc;
} job;

static const char *text_of(const cj_value *o, const char *key, const char *fallback)
{
    const cj_value *v = cj_get(o, key);
    if (!v)
        return fallback;
    if (v->type != CJ_STRING)
        ch_die("description: \"%s\" must be a string", key);
    return v->string;
}

static unsigned long number_of(const cj_value *o, const char *key, unsigned long fallback)
{
    const cj_value *v = cj_get(o, key);
    if (!v)
        return fallback;
    if (v->type != CJ_NUMBER || !v->is_integer || v->number < 0 || v->number > 4294967295.0)
        ch_die("description: \"%s\" must be a whole number from 0 to 4294967295", key);
    return (unsigned long)v->number;
}

static const cj_value *of_type(const cj_value *o, const char *key, cj_type type, const char *what)
{
    const cj_value *v = cj_get(o, key);
    if (v && v->type != type)
        ch_die("description: \"%s\" must be %s", key, what);
    return v;
}

/* ---------- running programs ---------- */

/* Quoted argument for the command line. */
static void put_arg(ch_buf *cmd, const char *s)
{
    if (strchr(s, '"'))
        ch_die("a quotation mark in an argument: %s", s);
    ch_buf_put(cmd, " \"", 2);
    ch_buf_put(cmd, s, strlen(s));
    ch_buf_u8(cmd, '"');
}

static void put_text(ch_buf *cmd, const char *s) { ch_buf_put(cmd, s, strlen(s)); }

/* The flags of --sdk: Apple's headers, behind the compatibility header. */
static void put_headers(ch_buf *cmd, const char *sdk, const char *kit)
{
    static const char *const dirs[] = {"include", "lib", "apple/copland", "apple/som"};
    if (strcmp(kit, "server") == 0 || strncmp(kit, "driver-", 7) == 0)
        put_text(cmd, " -DBUILDING_PREEMPTIVE_CODE=1");
    put_text(cmd, " -Wno-multichar -include sdk/compat.h");
    for (size_t i = 0; i < sizeof dirs / sizeof dirs[0]; i++) {
        char *path = ch_path_join(sdk, dirs[i]);
        put_text(cmd, " -isystem");
        put_arg(cmd, path);
        free(path);
    }
}

static void run(ch_buf *cmd)
{
    ch_buf line;
    ch_buf_init(&line);
#ifdef _WIN32
    ch_buf_u8(&line, '"'); /* cmd.exe drops the outer pair of quotes */
#endif
    ch_buf_put(&line, cmd->p, cmd->len);
#ifdef _WIN32
    ch_buf_u8(&line, '"');
#endif
    ch_buf_u8(&line, 0);
    fflush(stdout);
    if (system((const char *)line.p) != 0)
        ch_die("failed: %s", (const char *)line.p);
    ch_buf_free(&line);
    ch_buf_free(cmd);
}

static void put_tool(ch_buf *cmd, const char *tools, const char *name)
{
    char *p = tools ? ch_path_join(tools, name) : ch_xstrdup(name);
    ch_buf_u8(cmd, '"');
    put_text(cmd, p);
    ch_buf_u8(cmd, '"');
    free(p);
}

/* ---------- the check ---------- */

typedef struct {
    char *text; /* a whole file, or NULL */
} lines_of_file;

typedef struct {
    names name, lib, data;
    unsigned long words[512];
} imports;

/* " application (InterfaceLib), server (Kernel)" for every kit that lists the call. */
static void who_has(const job *j, const char *call, ch_buf *out)
{
    char **files = NULL;
    long n = ch_list_dir(j->kits_dir, &files);
    for (long i = 0; i < n; i++) {
        size_t len = strlen(files[i]);
        if (len < 5 || strcmp(files[i] + len - 4, ".kit") != 0)
            continue;
        char *path = ch_path_join(j->kits_dir, files[i]);
        table t = {NULL, 0, 0};
        table_read(&t, path);
        for (size_t k = 0; k < t.n; k++) {
            if (strcmp(t.v[k].name, call) != 0)
                continue;
            put_text(out, out->len ? ", " : "");
            ch_buf_put(out, files[i], len - 4);
            put_text(out, " (");
            put_text(out, t.v[k].lib);
            put_text(out, ")");
        }
        free(path);
    }
    if (n > 0)
        ch_free_names(files, n);
}

static void forbid(const job *j, const source *s, const char *call, const char *pin)
{
    ch_buf others;
    ch_buf_init(&others);
    who_has(j, call, &others);
    ch_buf_u8(&others, 0);
    ch_die("%s: call %s%s%s is not in the %s kit; %s%s", s->src, call, pin ? " from " : "", pin ? pin : "", s->kit,
           others.len > 1 ? "it is in: " : "no kit has it", (const char *)others.p);
}

/* The library of one outside call of source s, after the check; *is_data from the kit list. */
static const char *library_of(const job *j, const source *s, const table *kit, const char *call, int *is_data)
{
    const cj_value *pins = of_type(j->desc, "imports", CJ_OBJECT, "an object of call -> library");
    const cj_value *prefer = of_type(j->desc, "prefer", CJ_ARRAY, "an array of library names");
    const char *pin = pins ? cj_str(cj_get(pins, call)) : NULL;
    *is_data = 0;
    if (j->no_check) {
        /* no kit lists: "imports", else the library that the calling rules give the name */
        for (size_t p = 0; !pin && prefer && p < prefer->count; p++) {
            const char *want = cj_str(&prefer->items[p]);
            if (want && table_find(&j->rules, want, call))
                pin = table_find(&j->rules, want, call)->lib;
        }
        for (size_t k = 0; !pin && k < j->rules.n; k++)
            if (strcmp(j->rules.v[k].name, call) == 0)
                pin = j->rules.v[k].lib;
        if (!pin)
            ch_die("%s: call %s: without kit lists, name its library in \"imports\"", s->src, call);
        return pin;
    }
    const entry *only = NULL;
    size_t found = 0;
    ch_buf libs;
    ch_buf_init(&libs);
    for (size_t k = 0; k < kit->n; k++) {
        const entry *e = &kit->v[k];
        if (strcmp(e->name, call) != 0 || (pin && strcmp(e->lib, pin) != 0))
            continue;
        only = e;
        found++;
        put_text(&libs, found > 1 ? ", " : "");
        put_text(&libs, e->lib);
    }
    if (!found)
        forbid(j, s, call, pin);
    if (found > 1) {
        const entry *chosen = NULL;
        for (size_t p = 0; prefer && !chosen && p < prefer->count; p++) {
            const char *want = cj_str(&prefer->items[p]);
            for (size_t k = 0; want && !chosen && k < kit->n; k++)
                if (strcmp(kit->v[k].name, call) == 0 && strcmp(kit->v[k].lib, want) == 0)
                    chosen = &kit->v[k];
        }
        if (!chosen) {
            ch_buf_u8(&libs, 0);
            ch_die("%s: call %s is in several libraries (%s): name one in \"imports\" or \"prefer\"", s->src, call,
                   (const char *)libs.p);
        }
        only = chosen;
    }
    ch_buf_free(&libs);
    *is_data = strcmp(only->what, "data") == 0;
    return only->lib;
}

/* Libraries that a server cannot load: LowMem's start-up routine crashes in a server's task, and a library
 * that imports it, directly or through others, brings it along. The two named here are known without the
 * kit lists; DIR/server.unsafe (sdkindex needs) lists all of them, "library TAB way to LowMem". */
static void server_can_load(const job *j, const source *s, const char *call, const char *lib)
{
    const char *way = strcmp(lib, "LowMem") == 0 ? "LowMem"
                      : strcmp(lib, "TextObjects") == 0 ? "TextObjects > ... > LowMem" : NULL;
    lines_of_file unsafe = {NULL};
    if (j->kits_dir) {
        char *path = ch_path_join(j->kits_dir, "server.unsafe");
        ch_buf b;
        if (ch_path_exists(path)) {
            if (ch_read_file(path, &b) != 0)
                ch_die("cannot read %s", path);
            ch_buf_u8(&b, 0);
            unsafe.text = (char *)b.p;
        }
        free(path);
    }
    size_t len = strlen(lib);
    int made = 0; /* the list has the line that "sdkindex needs" always writes, for LowMem itself */
    for (char *p = unsafe.text; p && *p;) {
        char *end = p + strcspn(p, "\r\n");
        char next = *end;
        *end = '\0';
        if (strncmp(p, "LowMem\t", 7) == 0)
            made = 1;
        if (strncmp(p, lib, len) == 0 && p[len] == '\t')
            way = p + len + 1;
        p = next ? end + 1 : end;
    }
    static int warned;
    if (!made && !warned) {
        warned = 1;
        fprintf(stderr, "sdkbuild: WARNING: no usable list of the libraries that need LowMem (%s): only calls from "
                        "LowMem and TextObjects are refused, and a server that needs LowMem through another library "
                        "is NOT caught. Make the list with tools/sdk/make_kits.sh.\n",
                j->kits_dir ? "server.unsafe in the kit folder" : "built without --kits");
    }
    if (way)
        ch_die("%s: call %s comes from %s, which a server cannot load: it needs LowMem (%s), whose start-up "
               "routine crashes in a server. Take the call from a library that does without it "
               "(TextObjectsNonBlue for the calls of TextObjects)",
               s->src, call, lib, way);
    free(unsafe.text);
}

static void check_source(const job *j, const source *s, const names *defined, imports *imp)
{
    table kit = {NULL, 0, 0};
    int in_server = strcmp(text_of(j->desc, "kind", "program"), "server") == 0 || strcmp(s->kit, "server") == 0;
    const cj_value *pins = of_type(j->desc, "imports", CJ_OBJECT, "an object of call -> library");
    if (!j->no_check) {
        char file[128];
        snprintf(file, sizeof file, "%s.kit", s->kit);
        char *path = ch_path_join(j->kits_dir, file);
        if (!ch_path_exists(path))
            ch_die("%s: no list for the kit \"%s\" (%s)", s->src, s->kit, path);
        table_read(&kit, path);
        free(path);
    }
    names seen = {NULL, 0};
    for (int g = 0; g < s->elf.nrel; g++) {
        for (size_t r = 0; r < s->elf.rel[g].n; r++) {
            const ch_sym *y = &s->elf.sym[s->elf.rel[g].r[r].sym];
            if (y->shndx != 0 || !y->name[0] || names_has(defined, y->name) || names_has(&seen, y->name))
                continue;
            names_add(&seen, y->name);
            int is_data;
            const char *pin = pins ? cj_str(cj_get(pins, y->name)) : NULL;
            if (in_server && pin)
                server_can_load(j, s, y->name, pin);
            const char *lib = library_of(j, s, &kit, y->name, &is_data);
            if (in_server)
                server_can_load(j, s, y->name, lib);
            const entry *rule = table_find(&j->rules, lib, y->name);
            if (!rule)
                ch_die("%s: call %s (%s) has no calling rule: add one to a rules file", s->src, y->name, lib);
            if (strncmp(rule->what, "no=", 3) == 0)
                ch_die("%s: call %s (%s) cannot be made yet: %s", s->src, y->name, lib, rule->what + 3);
            unsigned long words = 0;
            if (strncmp(rule->what, "stack=", 6) == 0) {
                char *end;
                words = strtoul(rule->what + 6, &end, 10);
                if (*end || words < 1 || words > 8)
                    ch_die("rule of %s %s: stack=N needs N from 1 to 8", lib, y->name);
            } else if (strcmp(rule->what, "data") != 0 && strcmp(rule->what, "plain") != 0) {
                ch_die("rule of %s %s: unknown rule \"%s\"", lib, y->name, rule->what);
            }
            if (!j->no_check && is_data != (strcmp(rule->what, "data") == 0))
                ch_die("%s: %s (%s) is %s in the kit list but its rule is \"%s\"", s->src, y->name, lib,
                       is_data ? "data" : "a function", rule->what);
            if (names_has(&imp->name, y->name)) {
                for (size_t k = 0; k < imp->name.n; k++)
                    if (strcmp(imp->name.v[k], y->name) == 0 && strcmp(imp->lib.v[k], lib) != 0)
                        ch_die("%s: call %s comes from %s here and from %s in another source", s->src, y->name, lib,
                               imp->lib.v[k]);
                continue;
            }
            if (imp->name.n == sizeof imp->words / sizeof imp->words[0])
                ch_die("more than %lu outside calls", (unsigned long)imp->name.n);
            imp->words[imp->name.n] = words;
            names_add(&imp->name, y->name);
            names_add(&imp->lib, lib);
            if (strcmp(rule->what, "data") == 0)
                names_add(&imp->data, y->name);
        }
    }
}

/* ---------- the manifest ---------- */

static void put_json(ch_buf *out, const char *s)
{
    ch_buf_u8(out, '"');
    for (; *s; s++) {
        if (*s == '"' || *s == '\\')
            ch_buf_u8(out, '\\');
        if ((unsigned char)*s < 0x20)
            ch_die("a control character in a name or path");
        ch_buf_u8(out, (uint8_t)*s);
    }
    ch_buf_u8(out, '"');
}

static void put_member(ch_buf *out, const char *key, const char *value)
{
    put_text(out, "  ");
    put_json(out, key);
    put_text(out, ": ");
    put_json(out, value);
    put_text(out, ",\n");
}

static void write_manifest(const job *j, const imports *imp, const char *path, const char *obj, const char *pef)
{
    ch_buf m;
    ch_buf_init(&m);
    put_text(&m, "{\n");
    put_member(&m, "elf", obj);
    put_member(&m, "out_pef", pef);
    static const char *const entries[] = {"main", "init", "term"};
    for (size_t i = 0; i < sizeof entries / sizeof entries[0]; i++) {
        const char *v = text_of(j->desc, entries[i], NULL);
        if (v)
            put_member(&m, entries[i], v);
    }
    put_text(&m, "  \"imports\": {");
    for (size_t i = 0; i < imp->name.n; i++) {
        put_text(&m, i ? ", " : "");
        put_json(&m, imp->name.v[i]);
        put_text(&m, ": ");
        put_json(&m, imp->lib.v[i]);
    }
    put_text(&m, "},\n  \"import_stack_words\": {");
    int any = 0;
    for (size_t i = 0; i < imp->name.n; i++) {
        if (!imp->words[i])
            continue;
        char num[24];
        snprintf(num, sizeof num, ": %lu", imp->words[i]);
        put_text(&m, any++ ? ", " : "");
        put_json(&m, imp->name.v[i]);
        put_text(&m, num);
    }
    put_text(&m, "},\n  \"data_imports\": [");
    for (size_t i = 0; i < imp->data.n; i++) {
        put_text(&m, i ? ", " : "");
        put_json(&m, imp->data.v[i]);
    }
    put_text(&m, "],\n  \"exports\": [");
    const cj_value *ex = of_type(j->desc, "exports", CJ_ARRAY, "an array of names");
    for (size_t i = 0; ex && i < ex->count; i++) {
        if (ex->items[i].type != CJ_STRING)
            ch_die("description: \"exports\" must be an array of names");
        put_text(&m, i ? ", " : "");
        put_json(&m, ex->items[i].string);
    }
    put_text(&m, "]\n}\n");
    if (ch_write_file(path, m.p, m.len) != 0)
        ch_die("cannot write %s", path);
    ch_buf_free(&m);
}

/* ---------- one build ---------- */

static char *in_dir(const char *dir, const char *stem, const char *ext)
{
    ch_buf b;
    ch_buf_init(&b);
    put_text(&b, stem);
    put_text(&b, ext);
    ch_buf_u8(&b, 0);
    char *p = ch_path_join(dir, (const char *)b.p);
    ch_buf_free(&b);
    return p;
}

static void package(const job *j, const char *pef, const char *out)
{
    const char *name = text_of(j->desc, "name", NULL);
    const char *kind = text_of(j->desc, "kind", "program");
    ch_buf c;
    ch_buf_init(&c);
    put_tool(&c, j->tools, "mkcfmapp");
    put_arg(&c, pef);
    put_text(&c, " --name");
    put_arg(&c, name);
    put_text(&c, " --out");
    put_arg(&c, out);
    static const char *const keys[] = {"type", "creator"};
    for (size_t i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        const char *v = text_of(j->desc, keys[i], NULL);
        if (v) {
            put_text(&c, i ? " --creator" : " --type");
            put_arg(&c, v);
        }
    }
    char num[64];
    if (cj_get(j->desc, "size_kb")) {
        snprintf(num, sizeof num, " --size-kb %lu", number_of(j->desc, "size_kb", 0));
        put_text(&c, num);
    }
    if (cj_get(j->desc, "size_flags")) {
        snprintf(num, sizeof num, " --size-flags %lu", number_of(j->desc, "size_flags", 0));
        put_text(&c, num);
    }
    if (strcmp(kind, "library") == 0) {
        put_text(&c, " --library");
    } else if (strcmp(kind, "server") == 0) {
        const cj_value *sv = of_type(j->desc, "server", CJ_OBJECT, "an object");
        put_text(&c, " --server");
        put_arg(&c, text_of(sv, "name", name)); /* what LookupServer is given */
        snprintf(num, sizeof num, " --server-options %lu", number_of(sv, "options", 4));
        put_text(&c, num);
        put_text(&c, " --task-name");
        put_arg(&c, text_of(sv, "task_name", "srvr"));
        snprintf(num, sizeof num, " --task-options %lu", number_of(sv, "task_options", 0));
        put_text(&c, num);
        snprintf(num, sizeof num, " --stack-size %lu", number_of(sv, "stack_size", 0));
        put_text(&c, num);
    } else if (strcmp(kind, "program") != 0) {
        ch_die("description: \"kind\" must be program, server or library");
    }
    run(&c);
}

static void build(job *j, const char *desc_path)
{
    ch_buf text;
    if (ch_read_file(desc_path, &text) != 0)
        ch_die("cannot read %s", desc_path);
    char err[200];
    cj_value *desc = cj_parse((const char *)text.p, text.len, err, sizeof err);
    if (!desc || desc->type != CJ_OBJECT)
        ch_die("%s: %s", desc_path, desc ? "not an object" : err);
    j->desc = desc;
    char *home = ch_dirname(desc_path);
    const char *name = text_of(desc, "name", NULL);
    if (!name || !name[0] || strchr(name, '/') || strchr(name, '\\'))
        ch_die("%s: needs a \"name\" without slashes", desc_path);
    const cj_value *list = of_type(desc, "sources", CJ_ARRAY, "an array");
    if (!list || !list->count || list->count > 64)
        ch_die("%s: needs 1 to 64 \"sources\"", desc_path);

    /* the rules worked out from the headers, then the given ones, which correct them */
    if (j->kits_dir) {
        char *made = ch_path_join(j->kits_dir, "headers.rules");
        if (ch_path_exists(made))
            table_read(&j->rules, made);
        free(made);
    }
    for (size_t i = 0; i < j->rule_files.n; i++)
        table_read(&j->rules, j->rule_files.v[i]);
    const cj_value *own = of_type(desc, "rules", CJ_ARRAY, "an array of file names");
    for (size_t i = 0; own && i < own->count; i++) {
        const char *f = cj_str(&own->items[i]);
        if (!f)
            ch_die("description: \"rules\" must be an array of file names");
        char *p = ch_path_join(home, f);
        table_read(&j->rules, p);
        free(p);
    }
    if (ch_mkdirs(j->build_dir) != 0)
        ch_die("cannot create %s", j->build_dir);

    /* compile and read every object */
    source *src = (source *)ch_xmalloc_array(list->count, sizeof *src);
    names defined = {NULL, 0};
    for (size_t i = 0; i < list->count; i++) {
        const cj_value *v = &list->items[i];
        source *s = &src[i];
        memset(s, 0, sizeof *s);
        s->src = v->type == CJ_STRING ? v->string : v->type == CJ_OBJECT ? text_of(v, "file", NULL) : NULL;
        s->kit = v->type == CJ_OBJECT ? text_of(v, "kit", NULL) : NULL;
        if (!s->kit)
            s->kit = text_of(desc, "kit", NULL);
        if (!s->src)
            ch_die("description: a source is a file name or {\"file\": ..., \"kit\": ...}");
        if (!s->kit || strchr(s->kit, '/') || strchr(s->kit, '\\') || strlen(s->kit) > 100)
            ch_die("%s: no kit named (\"kit\")", s->src);
        s->path = ch_path_is_absolute(s->src) ? ch_xstrdup(s->src) : ch_path_join(home, s->src);
        size_t len = strlen(s->path);
        if (len > 2 && strcmp(s->path + len - 2, ".o") == 0) {
            s->obj = ch_xstrdup(s->path);
        } else {
            char stem[512];
            snprintf(stem, sizeof stem, "%s", ch_basename(s->path));
            char *dot = strrchr(stem, '.');
            if (dot)
                *dot = '\0';
            s->obj = in_dir(j->build_dir, stem, ".ppc.o");
            for (size_t k = 0; k < i; k++)
                if (strcmp(src[k].obj, s->obj) == 0)
                    ch_die("%s: two sources with the file name %s", desc_path, stem);
            ch_buf c;
            ch_buf_init(&c);
            put_text(&c, j->cc);
            put_text(&c, " ");
            put_text(&c, j->cflags);
            if (j->sdk)
                put_headers(&c, j->sdk, s->kit);
            put_text(&c, " -c");
            put_arg(&c, s->path);
            put_text(&c, " -o");
            put_arg(&c, s->obj);
            run(&c);
        }
        if (ch_read_file(s->obj, &s->raw) != 0)
            ch_die("cannot read %s", s->obj);
        ch_elf_parse(s->raw.p, s->raw.len, &s->elf);
        for (size_t k = 0; k < s->elf.nsym; k++)
            if (s->elf.sym[k].shndx != 0 && s->elf.sym[k].bind != 0 && s->elf.sym[k].name[0])
                names_add(&defined, s->elf.sym[k].name);
    }

    static imports imp;
    for (size_t i = 0; i < list->count; i++)
        check_source(j, &src[i], &defined, &imp);
    printf("sdkbuild: %s: %lu sources, %lu outside names, %s\n", name, (unsigned long)list->count,
           (unsigned long)imp.name.n, j->no_check ? "KIT CHECK SKIPPED (--no-check)" : "all in their kits");

    if (!j->check_only) {
        char *obj = src[0].obj;
        char *joined = NULL;
        if (list->count > 1) {
            joined = in_dir(j->build_dir, name, ".joined.o");
            ch_buf c;
            ch_buf_init(&c);
            put_text(&c, j->ld);
            put_text(&c, " -o");
            put_arg(&c, joined);
            for (size_t i = 0; i < list->count; i++)
                put_arg(&c, src[i].obj);
            run(&c);
            obj = joined;
        }
        char *man = in_dir(j->build_dir, name, ".manifest.json");
        char *pef = in_dir(j->build_dir, name, ".pef");
        char *out = j->out ? ch_xstrdup(j->out) : in_dir(j->build_dir, name, ".bin");
        write_manifest(j, &imp, man, obj, pef);
        ch_buf c;
        ch_buf_init(&c);
        put_tool(&c, j->tools, "elf2pef");
        put_arg(&c, man);
        run(&c);
        package(j, pef, out);
        free(joined);
        free(man);
        free(pef);
        free(out);
    }
    free(home);
    cj_free(desc);
    ch_buf_free(&text);
}

int main(int argc, char **argv)
{
    ch_set_progname("sdkbuild");
    static job j;
    j.build_dir = "build/sdk";
    j.cc = "powerpc64-linux-gnu-gcc";
    j.cflags = "-m32 -mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13"
               " -fno-pic -ffreestanding -O2 -std=c99 -Wall -Wextra -Werror";
    j.ld = "powerpc64-linux-gnu-gcc -m32 -mbig-endian -nostdlib -r";
    const char *desc = NULL;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strcmp(a, "--no-check") == 0) {
            j.no_check = 1;
            continue;
        }
        if (strcmp(a, "--check-only") == 0) {
            j.check_only = 1;
            continue;
        }
        if (a[0] != '-') {
            if (desc)
                usage();
            desc = a;
            continue;
        }
        if (i + 1 >= argc)
            usage();
        const char *v = argv[++i];
        if (strcmp(a, "--kits") == 0)
            j.kits_dir = v;
        else if (strcmp(a, "--rules") == 0)
            names_add(&j.rule_files, v);
        else if (strcmp(a, "--build") == 0)
            j.build_dir = v;
        else if (strcmp(a, "--out") == 0)
            j.out = v;
        else if (strcmp(a, "--sdk") == 0)
            j.sdk = v;
        else if (strcmp(a, "--cc") == 0)
            j.cc = v;
        else if (strcmp(a, "--cflags") == 0)
            j.cflags = v;
        else if (strcmp(a, "--ld") == 0)
            j.ld = v;
        else if (strcmp(a, "--tools") == 0)
            j.tools = v;
        else
            usage();
    }
    if (!desc || (j.kits_dir != NULL) == (j.no_check != 0))
        usage(); /* exactly one of --kits and --no-check */
    char *beside = NULL;
    if (!j.tools && (strchr(argv[0], '/') || strchr(argv[0], '\\'))) {
        beside = ch_dirname(argv[0]);
        j.tools = beside;
    }
    build(&j, desc);
    free(beside);
    return 0;
}
