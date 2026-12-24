/*
 * test_qtmovies.c — CTest for the QuickTime check's host tool (qtmovies). Asset-free (Rule 17).
 *   A. gen: every movie of the table is written; the same bytes twice; no file over 400 KB.
 *   B. A small decoder of its own (written from the format descriptions, not from the generator) decodes
 *      every frame of every movie, in order, and compares every pixel with the table's picture.
 *   C. The period encoders' rules: no 'smc ' or 'rpza' run crosses a row of blocks; every 'cvid' frame has
 *      2 strips, whole codebooks only in the first strip of a key frame and updates elsewhere; difference
 *      frames are smaller than key frames and the key frames are 1 and 11.
 *   D. Sound: 'raw ' 8-bit mono 22,050 Hz, 2 seconds, 440 Hz; on at least two movies; one sound only.
 *   E. verdict: a synthetic report that passes; one per failure kind -> 1; unreadable input -> 2.
 *
 * usage: test_qtmovies <qtmovies binary> <scratch dir>
 */
#include "coplandhost/buf.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
static const char *g_case = "";
#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "FAIL %s:%d (%s): %s\n", __FILE__, __LINE__, g_case, #cond);             \
            failures++;                                                                              \
        }                                                                                            \
    } while (0)

static const char *g_tool, *g_dir;
static char g_log[4096];

static int run(const char *args)
{
    char cmd[8192];
#ifdef _WIN32
    snprintf(cmd, sizeof cmd, "\"\"%s\" %s > \"%s\" 2>&1\"", g_tool, args, g_log);
    return system(cmd);
#else
    snprintf(cmd, sizeof cmd, "\"%s\" %s > \"%s\" 2>&1", g_tool, args, g_log);
    int st = system(cmd);
    return (st >= 0 && (st & 0x7F) == 0) ? (st >> 8) & 0xFF : -1;
#endif
}

static int log_has(const char *s)
{
    ch_buf b;
    if (ch_read_file(g_log, &b) != 0)
        return 0;
    ch_buf_u8(&b, 0);
    /* The tool's redirected output ends its lines in CR LF on Windows. */
    char *to = (char *)b.p;
    for (const char *from = to;; from++) {
        if (*from != '\r')
            *to++ = *from;
        if (*from == '\0')
            break;
    }
    int found = strstr((const char *)b.p, s) != NULL;
    ch_buf_free(&b);
    return found;
}

static int load(const char *name, ch_buf *b)
{
    char *p = ch_path_join(g_dir, name);
    int rc = ch_read_file(p, b);
    free(p);
    return rc == 0;
}

/* ------------------------------------------------------------------ the QuickTime file */

/* The body of the first child atom "type" of [p, p+len), or NULL. */
static const uint8_t *child(const uint8_t *p, size_t len, const char *type, size_t *out_len)
{
    size_t at = 0;
    while (at + 8 <= len) {
        size_t n = ch_rd32(p + at);
        if (n < 8 || n > len - at)
            break;
        if (memcmp(p + at + 4, type, 4) == 0) {
            *out_len = n - 8;
            return p + at + 8;
        }
        at += n;
    }
    return NULL;
}

typedef struct {
    char fourcc[5];
    uint32_t samples, fixed_size;
    const uint8_t *sizes, *offsets, *sync, *desc;
    uint32_t chunks, per_chunk, nsync;
} trk;

static int read_track(const uint8_t *t, size_t len, const char *kind, trk *out)
{
    size_t ml, hl, il, sl = 0, l;
    const uint8_t *mdia = child(t, len, "mdia", &ml);
    const uint8_t *h = mdia ? child(mdia, ml, "hdlr", &hl) : NULL;
    if (!h || memcmp(h + 8, kind, 4) != 0)
        return 0;
    const uint8_t *minf = child(mdia, ml, "minf", &il);
    const uint8_t *stbl = minf ? child(minf, il, "stbl", &sl) : NULL;
    if (!stbl)
        return 0;
    const uint8_t *sd = child(stbl, sl, "stsd", &l);
    const uint8_t *sz = child(stbl, sl, "stsz", &l);
    const uint8_t *co = child(stbl, sl, "stco", &l);
    const uint8_t *sc = child(stbl, sl, "stsc", &l);
    const uint8_t *ss = child(stbl, sl, "stss", &l);
    if (!sd || !sz || !co || !sc)
        return 0;
    memset(out, 0, sizeof *out);
    out->desc = sd + 8;
    memcpy(out->fourcc, sd + 12, 4);
    out->fixed_size = ch_rd32(sz + 4);
    out->samples = ch_rd32(sz + 8);
    out->sizes = sz + 12;
    out->chunks = ch_rd32(co + 4);
    out->offsets = co + 8;
    out->per_chunk = ch_rd32(sc + 12);
    out->sync = ss ? ss + 8 : NULL;
    out->nsync = ss ? ch_rd32(ss + 4) : 0;
    return 1;
}

static int find_track(const ch_buf *f, const char *kind, trk *out)
{
    size_t ml;
    const uint8_t *moov = child(f->p, f->len, "moov", &ml);
    for (size_t at = 0; moov && at + 8 <= ml; at += ch_rd32(moov + at)) {
        if (ch_rd32(moov + at) < 8)
            break;
        if (memcmp(moov + at + 4, "trak", 4) == 0 && read_track(moov + at + 8, ch_rd32(moov + at) - 8, kind, out))
            return 1;
    }
    return 0;
}

/* ------------------------------------------------------------------ decoders (to 160 x 120 RGB) */

static uint8_t g_pix[120][160][3];

static void set_block(unsigned b, const uint8_t *rgb)
{
    if (b >= 1200)
        return;
    for (unsigned y = 0; y < 4; y++)
        for (unsigned x = 0; x < 4; x++)
            memcpy(g_pix[b / 40 * 4 + y][b % 40 * 4 + x], rgb, 3);
}

static void dec_raw(const uint8_t *p, size_t n)
{
    CHECK(n == sizeof g_pix);
    if (n == sizeof g_pix)
        memcpy(g_pix, p, n);
}

static void dec_rle(const uint8_t *p, size_t n)
{
    CHECK(n >= 8 && ch_rd32(p) == n);
    size_t at = 6;
    unsigned y = 0, lines = 120;
    if (ch_rd16(p + 4) & 8) {
        y = ch_rd16(p + 6);
        lines = ch_rd16(p + 10);
        at = 14;
    }
    CHECK(y + lines <= 120);
    for (unsigned l = 0; l < lines && y + l < 120 && at < n; l++) {
        unsigned x = p[at++] - 1u;
        while (at < n) {
            int code = (int)p[at++];
            if (code > 127)
                code -= 256;
            if (code == -1)
                break;
            if (code == 0) {
                x += p[at++] - 1u;
            } else if (code < 0) {
                for (int i = 0; i < -code && x < 160; i++, x++)
                    memcpy(g_pix[y + l][x], p + at, 3);
                at += 3;
            } else {
                for (int i = 0; i < code && x < 160; i++, x++, at += 3)
                    memcpy(g_pix[y + l][x], p + at, 3);
            }
        }
    }
}

/* 'rpza' and 'smc ': only the skip and one-colour codes; anything else fails. table: the 'smc '
 * sample description's colour table entries (index, r, g, b), NULL for 'rpza'. */
static void dec_blocks(const uint8_t *p, size_t n, const uint8_t *table)
{
    int smc = table != NULL;
    CHECK(n >= 4 && (ch_rd32(p) & 0xFFFFFFu) == n);
    size_t at = 4;
    unsigned b = 0;
    while (at < n && b < 1200) {
        unsigned op = p[at++];
        unsigned kind = smc ? op & 0xF0 : op & 0xE0;
        unsigned count = (smc ? op & 0x0F : op & 0x1F) + 1;
        CHECK(b / 40 == (b + count - 1) / 40); /* a run stays in its row */
        uint8_t rgb[3] = {0, 0, 0};
        if (kind == (smc ? 0x00u : 0x80u)) {
            b += count;
            continue;
        }
        CHECK(kind == (smc ? 0x60u : 0xA0u));
        if (smc) {
            unsigned idx = p[at++];
            for (int k = 0; k < 3; k++)
                rgb[k] = table[8 * idx + 2 + 2 * k];
            CHECK(idx < 8);
        } else {
            unsigned c = ch_rd16(p + at);
            at += 2;
            for (int k = 0; k < 3; k++) {
                unsigned v = (c >> (10 - 5 * k)) & 31;
                rgb[k] = (uint8_t)((v << 3 | v >> 2) & 0xFF);
            }
        }
        for (unsigned i = 0; i < count; i++)
            set_block(b++, rgb);
    }
    CHECK(b == 1200 && at == n);
}

static uint8_t g_book[2][2][256][6]; /* strip, V4/V1, entry */

static uint8_t clip(int v) { return (uint8_t)(v < 0 ? 0 : v > 255 ? 255 : v); }

/* pixel (x, y) of a block from a codebook entry's luma number l */
static void cvid_pixel(unsigned x, unsigned y, const uint8_t *e, unsigned l)
{
    int u = e[4] > 127 ? e[4] - 256 : e[4], v = e[5] > 127 ? e[5] - 256 : e[5], lum = e[l];
    int half = u >= 0 ? u / 2 : -((1 - u) / 2);
    g_pix[y][x][0] = clip(lum + 2 * v);
    g_pix[y][x][1] = clip(lum - half - v);
    g_pix[y][x][2] = clip(lum + 2 * u);
}

typedef struct {
    const uint8_t *p;
    size_t at, end;
    uint32_t word, mask;
} bitr;

static int get_bit(bitr *r)
{
    if (!r->mask) {
        r->word = r->at + 4 <= r->end ? ch_rd32(r->p + r->at) : 0;
        r->at += 4;
        r->mask = 0x80000000u;
    }
    int bit = (r->word & r->mask) != 0;
    r->mask >>= 1;
    return bit;
}

static void dec_cvid(const uint8_t *p, size_t n, int key)
{
    CHECK(n >= 10 && (ch_rd32(p) & 0xFFFFFFu) == n);
    CHECK(p[0] == (key ? 0 : 1));
    CHECK(ch_rd16(p + 4) == 160 && ch_rd16(p + 6) == 120 && ch_rd16(p + 8) == 2);
    size_t at = 10;
    unsigned top = 0;
    for (unsigned s = 0; s < 2 && at + 12 <= n; s++) {
        size_t len = ch_rd16(p + at + 2), end = at + len;
        unsigned height = ch_rd16(p + at + 8);
        CHECK(ch_rd16(p + at) == (key && s == 0 ? 0x1000 : 0x1100));
        CHECK(ch_rd16(p + at + 4) == 0 && height == 60 && ch_rd16(p + at + 10) == 160);
        CHECK(end <= n);
        if (end > n)
            return;
        if (s > 0 && !(p[0] & 1))
            memcpy(g_book[s], g_book[s - 1], sizeof g_book[s]);
        unsigned books = 0;
        for (size_t c = at + 12; c + 4 <= end;) {
            unsigned id = p[c], clen = ch_rd16(p + c + 2);
            size_t cend = c + clen, q = c + 4;
            CHECK(clen >= 4 && cend <= end);
            if (clen < 4 || cend > end)
                return;
            if (id >= 0x20 && id <= 0x23) {
                unsigned v1 = (id & 2) != 0;
                CHECK(((id & 1) != 0) == !(key && s == 0)); /* whole only at the start of a key frame */
                books++;
                uint32_t word = 0, mask = 0;
                for (unsigned i = 0; i < 256; i++) {
                    if (id & 1) {
                        mask >>= 1;
                        if (!mask) {
                            if (q + 4 > cend)
                                break;
                            word = ch_rd32(p + q);
                            q += 4;
                            mask = 0x80000000u;
                        }
                        if (!(word & mask))
                            continue;
                    }
                    if (q + 6 > cend)
                        break;
                    memcpy(g_book[s][v1][i], p + q, 6);
                    q += 6;
                }
            } else {
                CHECK(id == (key ? 0x30u : 0x31u));
                bitr r = {0, 0, 0, 0, 0};
                r.p = p;
                r.at = q;
                r.end = cend;
                for (unsigned by = top; by < top + height; by += 4)
                    for (unsigned bx = 0; bx < 160; bx += 4) {
                        if (!key && !get_bit(&r))
                            continue;
                        if (get_bit(&r)) { /* V4: four entries, one per 2x2 quarter */
                            for (unsigned k = 0; k < 4; k++) {
                                const uint8_t *e = g_book[s][0][r.p[r.at++]];
                                for (unsigned i = 0; i < 4; i++)
                                    cvid_pixel(bx + (k & 1) * 2 + (i & 1), by + (k >> 1) * 2 + (i >> 1), e, i);
                            }
                        } else { /* V1: one entry, each luma a 2x2 quarter */
                            const uint8_t *e = g_book[s][1][r.p[r.at++]];
                            for (unsigned y = 0; y < 4; y++)
                                for (unsigned x = 0; x < 4; x++)
                                    cvid_pixel(bx + x, by + y, e, (y >> 1) * 2 + (x >> 1));
                        }
                    }
                CHECK(r.at <= cend);
            }
            c = cend;
        }
        CHECK(books == 2);
        top += height;
        at = end;
    }
    CHECK(at == n && top == 120);
}

/* ------------------------------------------------------------------ A-D */

static void check_picture(const char *digits, int tolerance)
{
    static const uint8_t rgb[8][3] = {{0, 0, 0},   {255, 255, 255}, {255, 0, 0},   {0, 255, 0},
                                      {0, 0, 255}, {255, 255, 0},   {0, 255, 255}, {255, 0, 255}};
    static const unsigned rows[5] = {0, 32, 60, 92, 120};
    unsigned wrong = 0;
    for (unsigned r = 0; r < 4; r++)
        for (unsigned y = rows[r]; y < rows[r + 1]; y++)
            for (unsigned x = 0; x < 160; x++) {
                const uint8_t *want = rgb[(digits[4 * r + x / 40] - '0') & 7];
                for (int c = 0; c < 3; c++)
                    wrong += abs((int)g_pix[y][x][c] - (int)want[c]) > tolerance;
            }
    CHECK(wrong == 0);
}

static void check_sound(const ch_buf *f, const trk *a)
{
    CHECK(strcmp(a->fourcc, "raw ") == 0);
    CHECK(ch_rd16(a->desc + 24) == 1 && ch_rd16(a->desc + 26) == 8 && ch_rd32(a->desc + 32) == 22050u << 16);
    CHECK(a->fixed_size == 1 && a->samples == 44100 && a->chunks * a->per_chunk == a->samples);
    unsigned rising = 0;
    int below = 0;
    for (uint32_t c = 0; c < a->chunks; c++) {
        size_t off = ch_rd32(a->offsets + 4 * c);
        CHECK(off + a->per_chunk <= f->len);
        if (off + a->per_chunk > f->len)
            return;
        for (uint32_t i = 0; i < a->per_chunk; i++) {
            if (f->p[off + i] < 128)
                below = 1;
            else if (below) {
                below = 0;
                rising++;
            }
        }
    }
    CHECK(rising >= 878 && rising <= 881); /* 440 Hz for 2 s */
}

/* The next number of a table line. */
static int number(const char **s)
{
    char *end;
    long v = strtol(*s, &end, 10);
    CHECK(end != *s);
    *s = end;
    return (int)v;
}

static void check_movies(void)
{
    ch_buf t;
    ch_buf_init(&t);
    CHECK(load("movies.txt", &t));
    if (failures)
        return;
    ch_buf_u8(&t, 0);
    unsigned movies = 0, sounds = 0, silent_pictures = 0, sound_only = 0;
    for (const char *s = (const char *)t.p; s && *s; s = strchr(s, '\n'), s = s ? s + 1 : s) {
        if (strncmp(s, "M ", 2) != 0)
            continue;
        char name[40] = "", codec[8] = "";
        int w, h, tracks, frames, keys, need, sound;
        const char *p = s + 2;
        for (size_t i = 0; *p && *p != ' ' && i + 1 < sizeof name; i++)
            name[i] = *p++;
        p += *p == ' ';
        for (size_t i = 0; *p && *p != ' ' && i + 1 < sizeof codec; i++)
            codec[i] = *p++;
        w = number(&p);
        h = number(&p);
        tracks = number(&p);
        frames = number(&p);
        keys = number(&p);
        need = number(&p);
        sound = number(&p);
        g_case = name;
        movies++;
        ch_buf f;
        trk v, a;
        memset(&v, 0, sizeof v);
        memset(&a, 0, sizeof a);
        ch_buf_init(&f);
        CHECK(load(name, &f));
        CHECK(f.len > 0 && f.len < 400 * 1024);
        CHECK(find_track(&f, "soun", &a) == sound);
        if (sound) {
            sounds++;
            check_sound(&f, &a);
        }
        int video = find_track(&f, "vide", &v);
        CHECK(video == (frames > 0) && tracks == video + sound);
        if (!video) {
            sound_only++;
            ch_buf_free(&f);
            continue;
        }
        silent_pictures += !sound;
        CHECK(w == 160 && h == 120 && frames == 20 && v.samples == 20 && v.chunks == 20 && need == 3);
        for (int i = 0; i < 4; i++)
            CHECK(v.fourcc[i] == (codec[i] == '_' ? ' ' : codec[i]));
        int raw = strcmp(v.fourcc, "raw ") == 0, cvid = strcmp(v.fourcc, "cvid") == 0;
        CHECK(raw ? !v.sync && keys == 20 : v.nsync == 2 && keys == 2);
        if (v.sync)
            CHECK(ch_rd32(v.sync) == 1 && ch_rd32(v.sync + 4) == 11);
        memset(g_pix, 0x5A, sizeof g_pix);
        const char *line = s;
        char seen[20][17];
        uint32_t key_size = 0, distinct = 0;
        for (int i = 0; i < 20; i++) {
            line = strchr(line, '\n');
            CHECK(line && strncmp(line + 1, "F ", 2) == 0);
            if (!line)
                break;
            line++;
            const char *digits = line + 2;
            uint32_t len = v.fixed_size ? v.fixed_size : ch_rd32(v.sizes + 4 * i);
            size_t off = ch_rd32(v.offsets + 4 * i);
            CHECK(off + len <= f.len);
            if (off + len > f.len)
                break;
            int key = i % 10 == 0;
            if (raw)
                dec_raw(f.p + off, len);
            else if (strcmp(v.fourcc, "rle ") == 0)
                dec_rle(f.p + off, len);
            else if (cvid)
                dec_cvid(f.p + off, len, key);
            else
                dec_blocks(f.p + off, len, strcmp(v.fourcc, "smc ") == 0 ? v.desc + 94 : NULL);
            check_picture(digits, cvid ? 3 : 0);
            if (!raw && key)
                key_size = len;
            else if (!raw)
                CHECK(len < key_size); /* a real difference frame */
            memcpy(seen[i], digits, 16);
            seen[i][16] = 0;
            int old = 0;
            for (int k = 0; k < i; k++)
                old |= strcmp(seen[k], seen[i]) == 0;
            distinct += !old;
            if (i > 0)
                CHECK(strcmp(seen[i - 1], seen[i]) != 0);
        }
        CHECK(distinct == (raw ? 4u : 20u));
        ch_buf_free(&f);
    }
    g_case = "set";
    CHECK(movies == 6 && sounds >= 2 && sound_only == 1 && silent_pictures >= 1);
    ch_buf_free(&t);
}

static void check_determinism(void)
{
    static const char *const names[] = {"Raw.mov", "Animation.mov", "Video.mov", "Graphics.mov",
                                        "Cinepak.mov", "Sound.mov", "movies.txt"};
    char args[9000];
    snprintf(args, sizeof args, "gen \"%s/again\"", g_dir);
    CHECK(run(args) == 0);
    for (size_t i = 0; i < sizeof names / sizeof names[0]; i++) {
        char rel[64];
        ch_buf a, b;
        snprintf(rel, sizeof rel, "again/%s", names[i]);
        ch_buf_init(&a);
        ch_buf_init(&b);
        int ra = load(names[i], &a), rb = load(rel, &b);
        CHECK(ra && rb);
        if (ra && rb)
            CHECK(a.len == b.len && memcmp(a.p, b.p, a.len) == 0);
        if (ra)
            ch_buf_free(&a);
        if (rb)
            ch_buf_free(&b);
    }
}

/* ------------------------------------------------------------------ E */

static void add(ch_buf *b, const char *s) { ch_buf_put(b, s, strlen(s)); }

/* skip: a telemetry line not to write; extra: one more line. */
static int verdict(const char *skip, const char *extra, const char *halts, const char *other, const char *end)
{
    static const char *const movies[] = {"Raw.mov", "Animation.mov", "Video.mov", "Graphics.mov",
                                         "Cinepak.mov", "Sound.mov"};
    ch_buf b;
    ch_buf_init(&b);
    add(&b, "{\"machine\":\"pm7500\",\"ram_mb\":128,\"telemetry\":[");
    char line[128];
    for (int t = 1; t <= 4; t++) {
        for (size_t m = 0; (t == 2 || t == 3) && m < 6; m++) {
            snprintf(line, sizeof line, "[CST] QTM-0%d OK %s", t, movies[m]);
            if (!skip || strcmp(line, skip) != 0) {
                add(&b, "\"");
                add(&b, line);
                add(&b, "\",");
            }
        }
        snprintf(line, sizeof line, "\"[CST] QTM-0%d RESULT PASS faults_recovered=0\",", t);
        add(&b, line);
    }
    add(&b, "\"");
    add(&b, extra ? extra : "[CST] SUITE END");
    add(&b, "\"],\"suite_end_seen\":");
    add(&b, end);
    add(&b, ",\"task_halts_reported\":");
    add(&b, halts);
    add(&b, ",\"unexpected\":[],\"other_nub_messages\":[");
    add(&b, other);
    add(&b, "]}");
    char *p = ch_path_join(g_dir, "report.json");
    CHECK(ch_write_file(p, b.p, b.len) == 0);
    free(p);
    ch_buf_free(&b);
    char args[9000];
    snprintf(args, sizeof args, "verdict \"%s/movies.txt\" \"%s/report.json\"", g_dir, g_dir);
    return run(args);
}

static void check_verdict(void)
{
    g_case = "verdict";
    CHECK(verdict(NULL, NULL, "0", "\"some debug text\"", "true") == 0);
    CHECK(log_has("pm7500, 128 MB RAM: 6 of 6 movies passed, 1 debug message(s)\n") && log_has("VERDICT PASS"));
    CHECK(verdict("[CST] QTM-03 OK Video.mov", NULL, "0", "", "true") == 1);
    CHECK(log_has("Video.mov: no result from QTM-03") && log_has("5 of 6") && log_has("VERDICT FAIL"));
    CHECK(verdict(NULL, "[CST] QTM-02 FAIL Cinepak.mov: frame 5", "0", "", "true") == 1);
    CHECK(log_has("QTM-02 FAIL Cinepak.mov: frame 5"));
    CHECK(verdict(NULL, "[CST] QTM-04 RESULT FAIL", "0", "", "true") == 1);
    CHECK(verdict(NULL, NULL, "1", "", "true") == 1);
    CHECK(verdict(NULL, NULL, "0", "\"TCoreServer panic\"", "true") == 1);
    CHECK(verdict(NULL, NULL, "0", "", "false") == 1);
    CHECK(run("verdict nowhere nothing") == 2);
    CHECK(run("gen") == 2);
}

int main(int argc, char **argv)
{
    if (argc != 3) {
        fprintf(stderr, "usage: test_qtmovies QTMOVIES SCRATCH_DIR\n");
        return 2;
    }
    g_tool = argv[1];
    g_dir = argv[2];
    CHECK(ch_mkdirs(g_dir) == 0);
    snprintf(g_log, sizeof g_log, "%s/tool.log", g_dir);
    char args[9000];
    snprintf(args, sizeof args, "gen \"%s\"", g_dir);
    g_case = "gen";
    CHECK(run(args) == 0);
    check_movies();
    check_determinism();
    check_verdict();
    if (failures) {
        fprintf(stderr, "test_qtmovies: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_qtmovies: PASS\n");
    return 0;
}
