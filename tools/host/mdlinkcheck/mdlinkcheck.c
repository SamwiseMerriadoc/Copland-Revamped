/*
 * mdlinkcheck.c — Markdown link and anchor checker for `make docs` (C99 plus POSIX stat(); ADR-0009).
 *
 * Replaces the Python one-liner that only checked whether relative link targets exist
 * (ADR-0011 phase P6). For every Markdown file named on the command line it checks:
 *   - inline links and images  [text](target)  ![alt](target)  and reference definitions  [id]: target
 *   - that a relative target exists (file or directory), resolved from the linking file's folder
 *     ("/x" is resolved from the repository root, the current directory);
 *   - that a #fragment on a Markdown target (or on the same file) names a heading or an HTML
 *     id/name in that file, using GitHub's heading-slug rules (see slugify()).
 * Links inside fenced code blocks and inline code spans are ignored; links with a URL scheme
 * (https:, mailto:, ...) are not checked. Exit status: 0 = no broken links, 1 = broken links,
 * 2 = usage or I/O error.
 *
 * usage: mdlinkcheck FILE.md...
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define MAX_LINE 65536
#define MAX_PATH 4096
#define PATHBUF (3 * MAX_PATH)   /* a joined folder + target */

/* ---------- small helpers ---------- */

static void *xmalloc(size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) { fputs("mdlinkcheck: out of memory\n", stderr); exit(2); }
    return p;
}

static char *xstrdup(const char *s)
{
    size_t n = strlen(s) + 1;
    char *p = xmalloc(n);
    memcpy(p, s, n);
    return p;
}

static int path_exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

/* Decode %XX escapes in place. */
static void url_decode(char *s)
{
    char *o = s;
    for (; *s; s++) {
        if (s[0] == '%' && isxdigit((unsigned char)s[1]) && isxdigit((unsigned char)s[2])) {
            char h[3] = { s[1], s[2], 0 };
            *o++ = (char)strtol(h, NULL, 16);
            s += 2;
        } else {
            *o++ = *s;
        }
    }
    *o = 0;
}

/* Normalise "a/b/../c/./d" (relative or absolute) in place. */
static void normalise_path(char *p)
{
    char *parts[512];
    int n = 0, absolute = (p[0] == '/');
    char buf[PATHBUF];
    char *tok = buf, *end;
    snprintf(buf, sizeof buf, "%s", p);
    while (*tok) {                               /* split on '/', skipping empty parts */
        if (*tok == '/') { tok++; continue; }
        end = strchr(tok, '/');
        if (end) *end = 0;
        if (strcmp(tok, "..") == 0 && n > 0 && strcmp(parts[n - 1], "..") != 0) n--;
        else if (strcmp(tok, ".") != 0 && n < 512) parts[n++] = tok;
        if (!end) break;
        tok = end + 1;
    }
    {
        char out[PATHBUF];
        size_t len = 0;
        int i;
        out[0] = 0;
        if (absolute) out[len++] = '/', out[len] = 0;
        for (i = 0; i < n; i++) {
            int w = snprintf(out + len, sizeof out - len, "%s%s", i ? "/" : "", parts[i]);
            if (w < 0 || (size_t)w >= sizeof out - len) break;
            len += (size_t)w;
        }
        if (len == 0) snprintf(out, sizeof out, ".");
        snprintf(p, PATHBUF, "%s", out);   /* callers pass PATHBUF-sized buffers */
    }
}

static int ends_with_md(const char *p)
{
    size_t n = strlen(p);
    return n >= 3 && p[n - 3] == '.' && tolower((unsigned char)p[n - 2]) == 'm' &&
           tolower((unsigned char)p[n - 1]) == 'd';
}

/* Blank out inline code spans (`...`, ``...``) so links inside them are ignored. */
static void blank_code_spans(char *s)
{
    char *p = s;
    while ((p = strchr(p, '`')) != NULL) {
        size_t run = 0, r2;
        char *q;
        while (p[run] == '`') run++;
        q = p + run;
        for (;;) {
            q = strchr(q, '`');
            if (!q) return;                 /* unmatched: leave the rest alone */
            r2 = 0;
            while (q[r2] == '`') r2++;
            if (r2 == run) break;
            q += r2;
        }
        memset(p, ' ', (size_t)(q + run - p));
        p = q + run;
    }
}

/* Is this line a code-fence delimiter (``` or ~~~ after at most three spaces)? */
static int is_fence(const char *s, char *fch, size_t *flen)
{
    int ind = 0;
    size_t n = 0;
    while (*s == ' ' && ind < 4) s++, ind++;
    if (ind > 3 || (*s != '`' && *s != '~')) return 0;
    while (s[n] == *s) n++;
    if (n < 3) return 0;
    *fch = *s;
    *flen = n;
    return 1;
}

/* ---------- GitHub heading slugs ---------- */

/* Decode one UTF-8 code point; returns its length (1 on invalid input). */
static int utf8_next(const unsigned char *s, unsigned long *cp)
{
    if (s[0] < 0x80) { *cp = s[0]; return 1; }
    if ((s[0] & 0xE0) == 0xC0 && (s[1] & 0xC0) == 0x80) { *cp = ((s[0] & 0x1Ful) << 6) | (s[1] & 0x3Ful); return 2; }
    if ((s[0] & 0xF0) == 0xE0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80) {
        *cp = ((s[0] & 0x0Ful) << 12) | ((s[1] & 0x3Ful) << 6) | (s[2] & 0x3Ful); return 3;
    }
    if ((s[0] & 0xF8) == 0xF0 && (s[1] & 0xC0) == 0x80 && (s[2] & 0xC0) == 0x80 && (s[3] & 0xC0) == 0x80) {
        *cp = ((s[0] & 0x07ul) << 18) | ((s[1] & 0x3Ful) << 12) | ((s[2] & 0x3Ful) << 6) | (s[3] & 0x3Ful);
        return 4;
    }
    *cp = 0xFFFD;
    return 1;
}

/* Non-ASCII code points GitHub's slugger drops (punctuation and symbols), approximately:
 * Latin-1 punctuation and signs, general punctuation, arrows, maths and technical symbols,
 * box drawing, dingbats, CJK punctuation, emoji and pictographs. Letters and digits are kept. */
static int dropped_non_ascii(unsigned long cp)
{
    if (cp >= 0xA0 && cp <= 0xBF) return 1;
    if (cp == 0xD7 || cp == 0xF7) return 1;
    if (cp >= 0x2000 && cp <= 0x2BFF) return 1;
    if (cp >= 0x2E00 && cp <= 0x2E7F) return 1;
    if (cp >= 0x3000 && cp <= 0x303F) return 1;
    if (cp >= 0xFE00 && cp <= 0xFE0F) return 1;
    if (cp >= 0xFF00 && cp <= 0xFF0F) return 1;
    if (cp >= 0x1F000 && cp <= 0x1FAFF) return 1;
    return 0;
}

static size_t put_utf8(char *o, unsigned long cp)
{
    if (cp < 0x80) { o[0] = (char)cp; return 1; }
    if (cp < 0x800) { o[0] = (char)(0xC0 | (cp >> 6)); o[1] = (char)(0x80 | (cp & 0x3F)); return 2; }
    if (cp < 0x10000) {
        o[0] = (char)(0xE0 | (cp >> 12)); o[1] = (char)(0x80 | ((cp >> 6) & 0x3F)); o[2] = (char)(0x80 | (cp & 0x3F));
        return 3;
    }
    o[0] = (char)(0xF0 | (cp >> 18)); o[1] = (char)(0x80 | ((cp >> 12) & 0x3F));
    o[2] = (char)(0x80 | ((cp >> 6) & 0x3F)); o[3] = (char)(0x80 | (cp & 0x3F));
    return 4;
}

/* Render a heading's Markdown to plain text the way GitHub shows it: links and images become
 * their text, HTML tags and backslash escapes go, emphasis and code markers are left for the
 * slug filter (which removes them). */
static void heading_text(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    const char *s = in;
    while (*s && o + 1 < cap) {
        if (*s == '\\' && s[1] && ispunct((unsigned char)s[1])) { out[o++] = s[1]; s += 2; continue; }
        if (*s == '<') {                         /* HTML tag: skip to '>' */
            const char *e = strchr(s, '>');
            if (e && (isalpha((unsigned char)s[1]) || s[1] == '/')) { s = e + 1; continue; }
        }
        if (*s == '!' && s[1] == '[') { s++; continue; }
        if (*s == ']' && s[1] == '(') {          /* end of link text: skip "(target)" */
            int depth = 0;
            s++;
            for (; *s; s++) {
                if (*s == '(') depth++;
                else if (*s == ')' && --depth == 0) { s++; break; }
            }
            continue;
        }
        if (*s == '[' || *s == ']') { s++; continue; }
        out[o++] = *s++;
    }
    out[o] = 0;
}

static void slugify(const char *heading, char *slug, size_t cap)
{
    char text[MAX_LINE];
    const unsigned char *s;
    size_t o = 0, n;
    heading_text(heading, text, sizeof text);
    /* trim */
    n = strlen(text);
    while (n && isspace((unsigned char)text[n - 1])) text[--n] = 0;
    s = (const unsigned char *)text;
    while (*s && isspace(*s)) s++;
    while (*s && o + 5 < cap) {
        unsigned long cp;
        int len = utf8_next(s, &cp);
        s += len;
        if (cp < 0x80) {
            if (isalnum((int)cp) || cp == '_' || cp == '-') slug[o++] = (char)tolower((int)cp);
            else if (cp == ' ') slug[o++] = '-';
            /* other ASCII punctuation and control characters are dropped */
        } else if (!dropped_non_ascii(cp)) {
            if (cp >= 0xC0 && cp <= 0xDE && cp != 0xD7) cp += 0x20;   /* Latin-1 upper to lower */
            o += put_utf8(slug + o, cp);
        }
    }
    slug[o] = 0;
}

/* ---------- per-file anchor tables ---------- */

typedef struct {
    char *path;      /* normalised path */
    char **ids;
    size_t n, cap;
    int loaded;      /* 1 = read, -1 = could not read */
} AnchorFile;

static AnchorFile *g_files;
static size_t g_nfiles, g_capfiles;

static void add_id(AnchorFile *f, const char *id)
{
    if (f->n == f->cap) {
        size_t nc = f->cap ? f->cap * 2 : 64;
        char **ni = xmalloc(nc * sizeof *ni);
        if (f->n) memcpy(ni, f->ids, f->n * sizeof *ni);
        free(f->ids);
        f->ids = ni;
        f->cap = nc;
    }
    f->ids[f->n++] = xstrdup(id);
}

static int has_id(const AnchorFile *f, const char *id)
{
    size_t i;
    for (i = 0; i < f->n; i++)
        if (strcmp(f->ids[i], id) == 0) return 1;
    return 0;
}

/* Collect id="..." / name="..." attributes from raw HTML in a line. */
static void collect_html_ids(AnchorFile *f, const char *line)
{
    const char *keys[2] = { "id=\"", "name=\"" };
    int k;
    for (k = 0; k < 2; k++) {
        const char *p = line;
        while ((p = strstr(p, keys[k])) != NULL) {
            const char *v = p + strlen(keys[k]), *e = strchr(v, '"');
            if (p > line && (isalnum((unsigned char)p[-1]) || p[-1] == '-' || p[-1] == '_')) { p = v; continue; }
            if (!e) break;
            if ((size_t)(e - v) < 512) {
                char id[512];
                memcpy(id, v, (size_t)(e - v));
                id[e - v] = 0;
                add_id(f, id);
            }
            p = e;
        }
    }
}

static void load_anchors(AnchorFile *f)
{
    FILE *fp = fopen(f->path, "r");
    char *line, slug[MAX_LINE], uniq[MAX_LINE + 16];
    int in_fence = 0;
    char fch = 0;
    size_t flen = 0;
    if (!fp) { f->loaded = -1; return; }
    line = xmalloc(MAX_LINE);
    while (fgets(line, MAX_LINE, fp)) {
        char c;
        size_t l;
        const char *h;
        int level = 0;
        line[strcspn(line, "\r\n")] = 0;
        if (is_fence(line, &c, &l)) {
            if (!in_fence) { in_fence = 1; fch = c; flen = l; }
            else if (c == fch && l >= flen) in_fence = 0;
            continue;
        }
        if (in_fence) continue;
        collect_html_ids(f, line);
        h = line;
        while (*h == ' ' && h - line < 3) h++;
        while (h[level] == '#') level++;
        if (level < 1 || level > 6 || (h[level] != ' ' && h[level] != '\t' && h[level] != 0)) continue;
        {
            char text[MAX_LINE];
            size_t n;
            snprintf(text, sizeof text, "%s", h + level);
            n = strlen(text);
            while (n && isspace((unsigned char)text[n - 1])) text[--n] = 0;   /* closing #s */
            while (n && text[n - 1] == '#') text[--n] = 0;
            slugify(text, slug, sizeof slug);
        }
        if (!has_id(f, slug)) {
            add_id(f, slug);
        } else {
            int k;
            for (k = 1; k < 10000; k++) {
                snprintf(uniq, sizeof uniq, "%s-%d", slug, k);
                if (!has_id(f, uniq)) { add_id(f, uniq); break; }
            }
        }
    }
    free(line);
    fclose(fp);
    f->loaded = 1;
}

static AnchorFile *anchors_for(const char *path)
{
    size_t i;
    for (i = 0; i < g_nfiles; i++)
        if (strcmp(g_files[i].path, path) == 0) return &g_files[i];
    if (g_nfiles == g_capfiles) {
        size_t nc = g_capfiles ? g_capfiles * 2 : 64;
        AnchorFile *nf = xmalloc(nc * sizeof *nf);
        if (g_nfiles) memcpy(nf, g_files, g_nfiles * sizeof *nf);
        free(g_files);
        g_files = nf;
        g_capfiles = nc;
    }
    memset(&g_files[g_nfiles], 0, sizeof g_files[g_nfiles]);
    g_files[g_nfiles].path = xstrdup(path);
    load_anchors(&g_files[g_nfiles]);
    return &g_files[g_nfiles++];
}

/* ---------- link checking ---------- */

static unsigned long g_links, g_anchors, g_broken;

static void check_target(const char *mdfile, unsigned long lineno, const char *raw)
{
    char target[MAX_PATH], path[PATHBUF], dir[MAX_PATH];
    char *frag;
    const char *slash;
    size_t i;
    if (!raw[0]) return;
    /* a URL scheme (https:, mailto:, ...) is not checked */
    for (i = 0; isalnum((unsigned char)raw[i]) || raw[i] == '+' || raw[i] == '.' || raw[i] == '-'; i++)
        ;
    if (i > 0 && raw[i] == ':' && isalpha((unsigned char)raw[0])) return;
    snprintf(target, sizeof target, "%s", raw);
    frag = strchr(target, '#');
    if (frag) *frag++ = 0;
    url_decode(target);
    g_links++;

    if (target[0] == 0) {
        snprintf(path, sizeof path, "%s", mdfile);
    } else if (target[0] == '/') {
        snprintf(path, sizeof path, ".%s", target);
    } else {
        slash = strrchr(mdfile, '/');
        if (slash) snprintf(dir, sizeof dir, "%.*s", (int)(slash - mdfile), mdfile);
        else snprintf(dir, sizeof dir, ".");
        snprintf(path, sizeof path, "%s/%s", dir, target);
    }
    normalise_path(path);

    if (!path_exists(path)) {
        printf("%s:%lu: broken link '%s': no such file\n", mdfile, lineno, raw);
        g_broken++;
        return;
    }
    if (frag && frag[0] && ends_with_md(path)) {
        AnchorFile *af;
        char anchor[MAX_PATH];
        snprintf(anchor, sizeof anchor, "%s", frag);
        url_decode(anchor);
        g_anchors++;
        af = anchors_for(path);
        if (af->loaded < 0) {
            printf("%s:%lu: cannot read '%s' to check '#%s'\n", mdfile, lineno, path, anchor);
            g_broken++;
        } else if (!has_id(af, anchor)) {
            printf("%s:%lu: broken anchor '%s': no heading '#%s' in %s\n", mdfile, lineno, raw, anchor, path);
            g_broken++;
        }
    }
}

/* Parse the target that starts right after "](" at s; copy it to out. */
static const char *parse_inline_target(const char *s, char *out, size_t cap)
{
    size_t o = 0;
    while (*s == ' ' || *s == '\t') s++;
    if (*s == '<') {
        s++;
        while (*s && *s != '>' && o + 1 < cap) out[o++] = *s++;
    } else {
        int depth = 0;
        while (*s && o + 1 < cap) {
            if (*s == '(') depth++;
            else if (*s == ')') { if (depth == 0) break; depth--; }
            else if (*s == ' ' || *s == '\t') break;      /* a title follows */
            out[o++] = *s++;
        }
    }
    out[o] = 0;
    return s;
}

static int check_file(const char *mdfile)
{
    FILE *fp = fopen(mdfile, "r");
    char *line, target[MAX_PATH];
    unsigned long lineno = 0;
    int in_fence = 0;
    char fch = 0;
    size_t flen = 0;
    if (!fp) { fprintf(stderr, "mdlinkcheck: cannot open %s\n", mdfile); return -1; }
    line = xmalloc(MAX_LINE);
    while (fgets(line, MAX_LINE, fp)) {
        char c;
        size_t l;
        const char *p, *q;
        lineno++;
        line[strcspn(line, "\r\n")] = 0;
        if (is_fence(line, &c, &l)) {
            if (!in_fence) { in_fence = 1; fch = c; flen = l; }
            else if (c == fch && l >= flen) in_fence = 0;
            continue;
        }
        if (in_fence) continue;
        blank_code_spans(line);
        /* reference definition: [id]: target */
        p = line;
        while (*p == ' ' && p - line < 3) p++;
        if (*p == '[' && (q = strstr(p, "]:")) != NULL && q > p + 1 && q[-1] != '\\' &&
            memchr(p, ']', (size_t)(q - p)) == NULL) {
            const char *t = q + 2;
            size_t o = 0;
            while (*t == ' ' || *t == '\t') t++;
            if (*t == '<') t++;
            while (*t && *t != ' ' && *t != '\t' && *t != '>' && o + 1 < sizeof target) target[o++] = *t++;
            target[o] = 0;
            check_target(mdfile, lineno, target);
            continue;
        }
        /* inline links and images */
        for (p = line; (p = strstr(p, "](")) != NULL;) {
            p = parse_inline_target(p + 2, target, sizeof target);
            check_target(mdfile, lineno, target);
        }
    }
    free(line);
    fclose(fp);
    return 0;
}

int main(int argc, char **argv)
{
    int i, errors = 0;
    if (argc < 2 || strcmp(argv[1], "--help") == 0) {
        fputs("usage: mdlinkcheck FILE.md...\n"
              "Checks relative links and #anchors in Markdown files (GitHub heading slugs).\n", argc < 2 ? stderr : stdout);
        return argc < 2 ? 2 : 0;
    }
    for (i = 1; i < argc; i++)
        if (check_file(argv[i]) != 0) errors++;
    printf("Checked %d Markdown files: %lu links, %lu anchors; %lu broken.\n", argc - 1 - errors, g_links, g_anchors,
           g_broken);
    if (errors) return 2;
    return g_broken ? 1 : 0;
}
