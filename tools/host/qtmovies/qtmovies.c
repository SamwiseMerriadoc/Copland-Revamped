/*
 * qtmovies — the movies and the verdict of the QuickTime check (tests/wss/qt/; built 2026-12-23).
 *
 *   qtmovies gen OUTDIR
 *   qtmovies verdict TABLE CST_REPORT_JSON
 *
 * gen writes, into OUTDIR (created if needed), six QuickTime files of our own and movies.txt, the table of
 * what each one must show. Everything is computed (Rule 17): no third-party picture, sound or code, and the
 * same bytes on every host (integer arithmetic only).
 *
 * The picture. 160 x 120, 10 frames/s, 20 frames. 4 x 4 fields, columns 40 wide, rows ending at 32, 60, 92
 * and 120 (multiples of 4, so every 4x4 block lies in one field). Field k = column + 4 * row of frame f has
 * colour ((f' + k) / 4 + k) % 8, where f' = f % period: four fields change from one frame to the next, the
 * other twelve stay, and all pictures of a period differ. The eight colours are the corners of the RGB cube,
 * which every codec here and every screen depth of 8 bits or more can show exactly (Cinepak within 2 of
 * 255). 'raw ' has a period of 4 and stores only those 4 pictures (its sample table names each 5 times), to
 * keep the file at a few hundred KB.
 *
 * The codecs. 'raw ' 24 bit; 'rle ' 24 bit; 'rpza'; 'smc ' 8 bit with its own colour table; 'cvid'. The
 * four with difference frames have key frames 1 and 11 (atom 'stss'). Two rules of the period's encoders,
 * which D11E4's decoders rely on (found 2026-12-23 with ffmpeg's files, which break them):
 *   - no run of blocks crosses the end of a row of blocks ('smc ' and 'rpza');
 *   - 'cvid' keeps 2 strips in every frame, sends whole codebooks (0x2000/0x2200) only in the first strip
 *     of a key frame, and updates (0x2100/0x2300) everywhere else.
 * Sound: 'raw ' 8-bit unsigned mono, 22,050 Hz, a 440 Hz tone.
 *
 * verdict reads the cst_report.json that run_cst.py writes for a run of the in-guest runner and judges it
 * against the table (exit 0 PASS, 1 FAIL, 2 usage or I/O). Its last two lines name the machine and memory
 * and give the verdict.
 */
#include "coplandhost/buf.h"
#include "coplandhost/json.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define WIDTH 160
#define HEIGHT 120
#define FRAMES 20
#define KEY_EVERY 10
#define BLOCKS_X (WIDTH / 4)
#define BLOCKS_Y (HEIGHT / 4)
#define RATE 22050u
#define SOUND_CHUNK 2205u /* samples per frame time */
#define MOVIE_SCALE 600u
#define FRAME_TIME 60u
#define STRIPS 2

/* black, white, red, green, blue, yellow, cyan, magenta */
static const uint8_t k_rgb[8][3] = {{0, 0, 0},     {255, 255, 255}, {255, 0, 0},   {0, 255, 0},
                                    {0, 0, 255},   {255, 255, 0},   {0, 255, 255}, {255, 0, 255}};
static const uint16_t k_rgb555[8] = {0x0000, 0x7FFF, 0x7C00, 0x03E0, 0x001F, 0x7FE0, 0x03FF, 0x7C1F};
/* Cinepak's Y, U, V (U and V signed, stored as bytes): R = Y + 2V, G = Y - U/2 - V, B = Y + 2U */
static const uint8_t k_yuv[8][3] = {{0, 0, 0},     {255, 0, 0},    {73, 220, 91},  {146, 183, 183},
                                    {36, 109, 238}, {219, 147, 18}, {182, 36, 165}, {109, 73, 73}};

typedef enum { C_RAW, C_RLE, C_RPZA, C_SMC, C_CVID, C_NONE } codec;

typedef struct {
    const char *name;
    codec c;
    const char *fourcc;
    unsigned depth, period;
    int sound;
} movie_def;

static const movie_def k_movies[] = {
    {"Raw.mov", C_RAW, "raw ", 24, 4, 0},       {"Animation.mov", C_RLE, "rle ", 24, FRAMES, 1},
    {"Video.mov", C_RPZA, "rpza", 16, FRAMES, 0}, {"Graphics.mov", C_SMC, "smc ", 8, FRAMES, 1},
    {"Cinepak.mov", C_CVID, "cvid", 24, FRAMES, 1}, {"Sound.mov", C_NONE, "-", 0, 0, 1},
};
#define N_MOVIES (sizeof k_movies / sizeof k_movies[0])

static unsigned field_colour(const movie_def *m, unsigned frame, unsigned k)
{
    return ((frame % m->period + k) / 4 + k) % 8;
}

static unsigned field_at(unsigned x, unsigned y)
{
    unsigned row = y < 32 ? 0u : y < 60 ? 1u : y < 92 ? 2u : 3u;
    return x / 40 + 4 * row;
}

static unsigned colour_at(const movie_def *m, unsigned frame, unsigned x, unsigned y)
{
    return field_colour(m, frame, field_at(x, y));
}

static unsigned block_colour(const movie_def *m, unsigned frame, unsigned b)
{
    return colour_at(m, frame, (b % BLOCKS_X) * 4, (b / BLOCKS_X) * 4);
}

/* A block changes if the frame is a difference frame and its colour differs from the frame before. */
static int block_changed(const movie_def *m, unsigned frame, unsigned b)
{
    return block_colour(m, frame, b) != block_colour(m, frame - 1, b);
}

static void put24(ch_buf *b, uint32_t v)
{
    ch_buf_u8(b, (uint8_t)((v >> 16) & 0xFF));
    ch_buf_u16(b, (uint16_t)(v & 0xFFFF));
}

/* ------------------------------------------------------------------ encoders */

static void enc_raw(const movie_def *m, unsigned frame, ch_buf *out)
{
    for (unsigned y = 0; y < HEIGHT; y++)
        for (unsigned x = 0; x < WIDTH; x++)
            ch_buf_put(out, k_rgb[colour_at(m, frame, x, y)], 3);
}

/* QuickTime Animation, 24 bit. A line is: skip+1, then codes (-n pixel: n times; 0 skip+1; -1 end). */
static void rle_line(const movie_def *m, unsigned frame, unsigned y, int key, ch_buf *out)
{
    unsigned x = 0, skip = 0;
    int first = 1;
    while (x < WIDTH) {
        unsigned c = colour_at(m, frame, x, y);
        if (!key && c == colour_at(m, frame - 1, x, y)) {
            skip++;
            x++;
            continue;
        }
        unsigned n = 1;
        while (x + n < WIDTH && n < 127 && colour_at(m, frame, x + n, y) == c &&
               (key || colour_at(m, frame - 1, x + n, y) != c))
            n++;
        if (first) {
            ch_buf_u8(out, (uint8_t)(skip + 1));
            first = 0;
        } else if (skip) {
            ch_buf_u8(out, 0);
            ch_buf_u8(out, (uint8_t)(skip + 1));
        }
        skip = 0;
        ch_buf_u8(out, (uint8_t)(256 - n));
        ch_buf_put(out, k_rgb[c], 3);
        x += n;
    }
    if (first)
        ch_buf_u8(out, 1);
    ch_buf_u8(out, 0xFF);
}

static void enc_rle(const movie_def *m, unsigned frame, int key, ch_buf *out)
{
    unsigned first = 0, last = HEIGHT - 1;
    if (!key) {
        first = HEIGHT;
        last = 0;
        for (unsigned b = 0; b < BLOCKS_X * BLOCKS_Y; b++)
            if (block_changed(m, frame, b)) {
                unsigned y = (b / BLOCKS_X) * 4;
                if (y < first)
                    first = y;
                if (y + 3 > last)
                    last = y + 3;
            }
    }
    ch_buf_u32(out, 0); /* chunk length, set below */
    if (key) {
        ch_buf_u16(out, 0);
    } else {
        ch_buf_u16(out, 8);
        ch_buf_u16(out, (uint16_t)first);
        ch_buf_u16(out, 0);
        ch_buf_u16(out, (uint16_t)(last - first + 1));
        ch_buf_u16(out, 0);
    }
    for (unsigned y = first; y <= last; y++)
        rle_line(m, frame, y, key, out);
    ch_buf_u8(out, 0);
    ch_wr32(out->p, (uint32_t)out->len);
}

/* The length of the run of blocks from b that are all unchanged (skip != 0) or all of one colour,
 * within b's row of blocks and at most max. */
static unsigned block_run(const movie_def *m, unsigned frame, int key, unsigned b, int skip, unsigned max)
{
    unsigned n = 1, end = (b / BLOCKS_X + 1) * BLOCKS_X;
    while (b + n < end && n < max) {
        int changed = key || block_changed(m, frame, b + n);
        if (skip ? changed : !changed || block_colour(m, frame, b + n) != block_colour(m, frame, b))
            break;
        n++;
    }
    return n;
}

/* Apple Video: 0xE1, 24-bit length, then 0x80|n-1 skip and 0xA0|n-1 one colour (n up to 32). */
static void enc_rpza(const movie_def *m, unsigned frame, int key, ch_buf *out)
{
    ch_buf_u32(out, 0);
    for (unsigned b = 0; b < BLOCKS_X * BLOCKS_Y;) {
        int skip = !key && !block_changed(m, frame, b);
        unsigned n = block_run(m, frame, key, b, skip, 32);
        ch_buf_u8(out, (uint8_t)((skip ? 0x80u : 0xA0u) | (n - 1)));
        if (!skip)
            ch_buf_u16(out, k_rgb555[block_colour(m, frame, b)]);
        b += n;
    }
    ch_wr32(out->p, 0xE1000000u | (uint32_t)out->len);
}

/* Apple Graphics: flags, 24-bit length, then 0x00|n-1 skip and 0x60|n-1 one colour (n up to 16). */
static void enc_smc(const movie_def *m, unsigned frame, int key, ch_buf *out)
{
    ch_buf_u32(out, 0);
    for (unsigned b = 0; b < BLOCKS_X * BLOCKS_Y;) {
        int skip = !key && !block_changed(m, frame, b);
        unsigned n = block_run(m, frame, key, b, skip, 16);
        ch_buf_u8(out, (uint8_t)((skip ? 0x00u : 0x60u) | (n - 1)));
        if (!skip)
            ch_buf_u8(out, (uint8_t)block_colour(m, frame, b));
        b += n;
    }
    ch_wr32(out->p, (key ? 0x80000000u : 0x60000000u) | (uint32_t)out->len);
}

/* Cinepak's flag words: taken from the stream when the decoder needs the next bit. */
typedef struct {
    ch_buf *out;
    size_t at;
    uint32_t mask;
} bitw;

static void put_bit(bitw *w, int set)
{
    if (!w->mask) {
        w->at = w->out->len;
        ch_buf_u32(w->out, 0);
        w->mask = 0x80000000u;
    }
    if (set)
        ch_wr32(w->out->p + w->at, ch_rd32(w->out->p + w->at) | w->mask);
    w->mask >>= 1;
}

static void cvid_entry(ch_buf *out, unsigned c)
{
    for (int i = 0; i < 4; i++)
        ch_buf_u8(out, k_yuv[c][0]);
    ch_buf_put(out, k_yuv[c] + 1, 2);
}

/* A codebook chunk: whole (0x20 V4, 0x22 V1), or an update (0x21, 0x23) that re-sends one entry. */
static void cvid_book(ch_buf *out, unsigned id, int entry)
{
    size_t at = out->len;
    ch_buf_u16(out, (uint16_t)(id << 8));
    ch_buf_u16(out, 0);
    if (id == 0x20 || id == 0x22) {
        for (unsigned c = 0; c < 8; c++)
            cvid_entry(out, c);
    } else if (entry >= 0) {
        ch_buf_u32(out, 0x80000000u >> entry);
        cvid_entry(out, (unsigned)entry);
    }
    ch_wr16(out->p + at + 2, (uint16_t)(out->len - at));
}

/* One strip of 15 rows of blocks. Blocks in a field's first column are sent as V4, the others as V1. */
static void cvid_strip(const movie_def *m, unsigned frame, int key, unsigned strip, ch_buf *out)
{
    size_t start = out->len;
    unsigned rows = BLOCKS_Y / STRIPS;
    ch_buf_u16(out, (uint16_t)((key && strip == 0) ? 0x1000 : 0x1100));
    ch_buf_u16(out, 0);
    ch_buf_u16(out, 0); /* top 0: the strip follows the one before; bottom is then its height */
    ch_buf_u16(out, 0);
    ch_buf_u16(out, (uint16_t)(rows * 4));
    ch_buf_u16(out, WIDTH);
    if (key && strip == 0) {
        cvid_book(out, 0x20, -1);
        cvid_book(out, 0x22, -1);
    } else {
        int entry = key ? -1 : (int)(frame % 8);
        cvid_book(out, 0x21, entry);
        cvid_book(out, 0x23, entry);
    }
    size_t vec = out->len;
    ch_buf_u16(out, (uint16_t)(key ? 0x3000 : 0x3100));
    ch_buf_u16(out, 0);
    bitw w = {0, 0, 0};
    w.out = out;
    for (unsigned b = strip * rows * BLOCKS_X; b < (strip + 1) * rows * BLOCKS_X; b++) {
        if (!key) {
            int changed = block_changed(m, frame, b);
            put_bit(&w, changed);
            if (!changed)
                continue;
        }
        int v4 = (b % BLOCKS_X) % 10 == 0;
        put_bit(&w, v4);
        for (int i = 0; i < (v4 ? 4 : 1); i++)
            ch_buf_u8(out, (uint8_t)block_colour(m, frame, b));
    }
    ch_buf_align(out, 2);
    ch_wr16(out->p + vec + 2, (uint16_t)(out->len - vec));
    ch_wr16(out->p + start + 2, (uint16_t)(out->len - start));
}

static void enc_cvid(const movie_def *m, unsigned frame, int key, ch_buf *out)
{
    ch_buf_u8(out, (uint8_t)(key ? 0 : 1)); /* flags: 0 = a strip starts from the codebooks of the one before */
    put24(out, 0);
    ch_buf_u16(out, WIDTH);
    ch_buf_u16(out, HEIGHT);
    ch_buf_u16(out, STRIPS);
    for (unsigned s = 0; s < STRIPS; s++)
        cvid_strip(m, frame, key, s, out);
    ch_wr32(out->p, (key ? 0u : 0x01000000u) | (uint32_t)out->len);
}

static void encode(const movie_def *m, unsigned frame, ch_buf *out)
{
    int key = frame % KEY_EVERY == 0;
    ch_buf_init(out);
    switch (m->c) {
    case C_RAW: enc_raw(m, frame, out); break;
    case C_RLE: enc_rle(m, frame, key, out); break;
    case C_RPZA: enc_rpza(m, frame, key, out); break;
    case C_SMC: enc_smc(m, frame, key, out); break;
    case C_CVID: enc_cvid(m, frame, key, out); break;
    case C_NONE: break;
    }
}

/* 440 Hz, amplitude 100, by Bhaskara's integer approximation of the sine. */
static uint8_t tone(uint32_t n)
{
    int64_t half = RATE / 2;
    int64_t p = (int64_t)(((uint64_t)n * 440u) % RATE);
    int64_t h = p % half;
    int64_t q = h * (half - h);
    int64_t v = 100 * 16 * q / (5 * half * half - 4 * q);
    return (uint8_t)(128 + (p < half ? v : -v));
}

/* ------------------------------------------------------------------ the QuickTime file */

static size_t atom(ch_buf *b, const char *type)
{
    size_t at = b->len;
    ch_buf_u32(b, 0);
    ch_buf_put(b, type, 4);
    return at;
}

static void done(ch_buf *b, size_t at) { ch_wr32(b->p + at, (uint32_t)(b->len - at)); }

static void matrix(ch_buf *b)
{
    static const uint32_t m[9] = {0x10000, 0, 0, 0, 0x10000, 0, 0, 0, 0x40000000};
    for (int i = 0; i < 9; i++)
        ch_buf_u32(b, m[i]);
}

static void hdlr(ch_buf *b, const char *kind, const char *sub, const char *pname)
{
    size_t at = atom(b, "hdlr");
    ch_buf_u32(b, 0);
    ch_buf_put(b, kind, 4);
    ch_buf_put(b, sub, 4);
    ch_buf_zero(b, 12);
    ch_buf_put(b, pname, (size_t)(uint8_t)pname[0] + 1);
    done(b, at);
}

static void video_description(ch_buf *b, const movie_def *m)
{
    size_t at = atom(b, m->fourcc);
    ch_buf_zero(b, 6);
    ch_buf_u16(b, 1); /* data reference */
    ch_buf_u32(b, 0); /* version, revision */
    ch_buf_put(b, "CoRe", 4);
    ch_buf_u32(b, 0x200);
    ch_buf_u32(b, 0x200);
    ch_buf_u16(b, WIDTH);
    ch_buf_u16(b, HEIGHT);
    ch_buf_u32(b, 72u << 16);
    ch_buf_u32(b, 72u << 16);
    ch_buf_u32(b, 0);
    ch_buf_u16(b, 1); /* frames per sample */
    ch_buf_zero(b, 32);
    ch_buf_u16(b, (uint16_t)m->depth);
    ch_buf_u16(b, (uint16_t)(m->c == C_SMC ? 0 : 0xFFFF));
    if (m->c == C_SMC) { /* colour table: seed, flags, size, then (index, r, g, b) */
        ch_buf_u32(b, 0);
        ch_buf_u16(b, 0x8000);
        ch_buf_u16(b, 255);
        for (unsigned i = 0; i < 256; i++) {
            ch_buf_u16(b, (uint16_t)i);
            for (int k = 0; k < 3; k++)
                ch_buf_u16(b, (uint16_t)(i < 8 ? k_rgb[i][k] * 257u : 0u));
        }
    }
    done(b, at);
}

static void sound_description(ch_buf *b)
{
    size_t at = atom(b, "raw ");
    ch_buf_zero(b, 6);
    ch_buf_u16(b, 1);
    ch_buf_zero(b, 8); /* version, revision, vendor */
    ch_buf_u16(b, 1);  /* channels */
    ch_buf_u16(b, 8);  /* sample size */
    ch_buf_u32(b, 0);  /* compression ID, packet size */
    ch_buf_u32(b, RATE << 16);
    done(b, at);
}

/* One track; off[FRAMES] are the chunk offsets, size[] the video sample sizes. */
static void track(ch_buf *b, const movie_def *m, int video, uint32_t id, const uint32_t *off,
                  const uint32_t *size)
{
    size_t trak = atom(b, "trak");
    size_t at = atom(b, "tkhd");
    ch_buf_u32(b, 0x0000000F);
    ch_buf_zero(b, 8);
    ch_buf_u32(b, id);
    ch_buf_u32(b, 0);
    ch_buf_u32(b, FRAMES * FRAME_TIME);
    ch_buf_zero(b, 12);
    ch_buf_u16(b, (uint16_t)(video ? 0 : 0x0100));
    ch_buf_u16(b, 0);
    matrix(b);
    ch_buf_u32(b, video ? (uint32_t)WIDTH << 16 : 0);
    ch_buf_u32(b, video ? (uint32_t)HEIGHT << 16 : 0);
    done(b, at);

    size_t mdia = atom(b, "mdia");
    at = atom(b, "mdhd");
    ch_buf_zero(b, 12);
    ch_buf_u32(b, video ? MOVIE_SCALE : RATE);
    ch_buf_u32(b, video ? FRAMES * FRAME_TIME : FRAMES * SOUND_CHUNK);
    ch_buf_u32(b, 0);
    done(b, at);
    hdlr(b, "mhlr", video ? "vide" : "soun", video ? "\x0C" "VideoHandler" : "\x0C" "SoundHandler");
    size_t minf = atom(b, "minf");
    if (video) {
        at = atom(b, "vmhd");
        ch_buf_u32(b, 1);
        ch_buf_zero(b, 8); /* graphics mode srcCopy, op colour */
    } else {
        at = atom(b, "smhd");
        ch_buf_zero(b, 8);
    }
    done(b, at);
    hdlr(b, "dhlr", "url ", "\x0B" "DataHandler");
    size_t dinf = atom(b, "dinf");
    at = atom(b, "dref");
    ch_buf_u32(b, 0);
    ch_buf_u32(b, 1);
    ch_buf_u32(b, 12);
    ch_buf_put(b, "url ", 4);
    ch_buf_u32(b, 1); /* the data is in this file */
    done(b, at);
    done(b, dinf);

    size_t stbl = atom(b, "stbl");
    at = atom(b, "stsd");
    ch_buf_u32(b, 0);
    ch_buf_u32(b, 1);
    if (video)
        video_description(b, m);
    else
        sound_description(b);
    done(b, at);
    at = atom(b, "stts");
    ch_buf_u32(b, 0);
    ch_buf_u32(b, 1);
    ch_buf_u32(b, video ? FRAMES : FRAMES * SOUND_CHUNK);
    ch_buf_u32(b, video ? FRAME_TIME : 1);
    done(b, at);
    if (video && m->c != C_RAW) {
        at = atom(b, "stss");
        ch_buf_u32(b, 0);
        ch_buf_u32(b, FRAMES / KEY_EVERY);
        for (uint32_t f = 0; f < FRAMES; f += KEY_EVERY)
            ch_buf_u32(b, f + 1);
        done(b, at);
    }
    at = atom(b, "stsc");
    ch_buf_u32(b, 0);
    ch_buf_u32(b, 1);
    ch_buf_u32(b, 1);
    ch_buf_u32(b, video ? 1 : SOUND_CHUNK);
    ch_buf_u32(b, 1);
    done(b, at);
    at = atom(b, "stsz");
    ch_buf_u32(b, 0);
    ch_buf_u32(b, video ? 0 : 1);
    ch_buf_u32(b, video ? FRAMES : FRAMES * SOUND_CHUNK);
    for (unsigned f = 0; video && f < FRAMES; f++)
        ch_buf_u32(b, size[f]);
    done(b, at);
    at = atom(b, "stco");
    ch_buf_u32(b, 0);
    ch_buf_u32(b, FRAMES);
    for (unsigned f = 0; f < FRAMES; f++)
        ch_buf_u32(b, off[f]);
    done(b, at);
    done(b, stbl);
    done(b, minf);
    done(b, mdia);
    done(b, trak);
}

/* 'mdat' (a picture and its sound, frame by frame), then 'moov'. */
static void build_movie(const movie_def *m, ch_buf *b)
{
    uint32_t voff[FRAMES] = {0}, vsize[FRAMES] = {0}, aoff[FRAMES] = {0};
    int video = m->c != C_NONE;
    ch_buf_init(b);
    size_t mdat = atom(b, "mdat");
    for (unsigned f = 0; f < FRAMES; f++) {
        if (video && f < m->period) {
            ch_buf s;
            encode(m, f, &s);
            voff[f] = (uint32_t)b->len;
            vsize[f] = (uint32_t)s.len;
            ch_buf_put(b, s.p, s.len);
            ch_buf_free(&s);
        } else if (video) {
            voff[f] = voff[f % m->period];
            vsize[f] = vsize[f % m->period];
        }
        if (m->sound) {
            aoff[f] = (uint32_t)b->len;
            for (uint32_t i = 0; i < SOUND_CHUNK; i++)
                ch_buf_u8(b, tone(f * SOUND_CHUNK + i));
        }
    }
    done(b, mdat);
    size_t moov = atom(b, "moov");
    size_t at = atom(b, "mvhd");
    ch_buf_zero(b, 12);
    ch_buf_u32(b, MOVIE_SCALE);
    ch_buf_u32(b, FRAMES * FRAME_TIME);
    ch_buf_u32(b, 0x10000); /* rate */
    ch_buf_u16(b, 0x0100);  /* volume */
    ch_buf_zero(b, 10);
    matrix(b);
    ch_buf_zero(b, 24);
    ch_buf_u32(b, 1u + (uint32_t)video + (uint32_t)m->sound);
    done(b, at);
    uint32_t id = 1;
    if (video)
        track(b, m, 1, id++, voff, vsize);
    if (m->sound)
        track(b, m, 0, id, aoff, NULL);
    done(b, moov);
}

/* ------------------------------------------------------------------ gen */

/* The table: "M name codec width height tracks frames keys need sound" (codec with '_' for a space,
 * '-' for none; need = how many different pictures playing must show), then one "F" line per frame with
 * the colour numbers of fields 0..15. */
static void table(ch_buf *t)
{
    static const char head[] = "# qtmovies: M name codec width height tracks frames keys need sound; "
                               "F = colour of fields 0..15 of one frame\n";
    ch_buf_put(t, head, sizeof head - 1);
    for (size_t i = 0; i < N_MOVIES; i++) {
        const movie_def *m = &k_movies[i];
        int video = m->c != C_NONE;
        unsigned keys = !video ? 0u : m->c == C_RAW ? FRAMES : FRAMES / KEY_EVERY;
        char codec4[5] = "-";
        if (video) {
            memcpy(codec4, m->fourcc, 4);
            codec4[4] = 0;
            if (codec4[3] == ' ')
                codec4[3] = '_';
        }
        char line[128];
        int n = snprintf(line, sizeof line, "M %s %s %d %d %d %d %u %d %d\n", m->name, codec4,
                         video ? WIDTH : 0, video ? HEIGHT : 0, video + m->sound, video ? FRAMES : 0, keys,
                         video ? 3 : 0, m->sound);
        ch_buf_put(t, line, (size_t)n);
        for (unsigned f = 0; video && f < FRAMES; f++) {
            ch_buf_put(t, "F ", 2);
            for (unsigned k = 0; k < 16; k++)
                ch_buf_u8(t, (uint8_t)('0' + field_colour(m, f, k)));
            ch_buf_u8(t, '\n');
        }
    }
}

static int write_out(const char *dir, const char *name, const ch_buf *b)
{
    char *path = ch_path_join(dir, name);
    int rc = ch_write_file(path, b->p, b->len);
    if (rc != 0)
        fprintf(stderr, "qtmovies: cannot write %s\n", path);
    free(path);
    return rc == 0 ? 0 : 2;
}

static int cmd_gen(const char *dir)
{
    if (ch_mkdirs(dir) != 0) {
        fprintf(stderr, "qtmovies: cannot create %s\n", dir);
        return 2;
    }
    int rc = 0;
    for (size_t i = 0; i < N_MOVIES && rc == 0; i++) {
        ch_buf b;
        build_movie(&k_movies[i], &b);
        rc = write_out(dir, k_movies[i].name, &b);
        if (rc == 0)
            printf("qtmovies: %-14s %8lu bytes\n", k_movies[i].name, (unsigned long)b.len);
        ch_buf_free(&b);
    }
    if (rc == 0) {
        ch_buf t;
        ch_buf_init(&t);
        table(&t);
        rc = write_out(dir, "movies.txt", &t);
        ch_buf_free(&t);
    }
    return rc;
}

/* ------------------------------------------------------------------ verdict */

#define MAX_ROWS 32

typedef struct {
    char name[40];
    int ok2, ok3, bad;
} row;

static int cmd_verdict(const char *table_path, const char *report_path)
{
    ch_buf tb, rb;
    if (ch_read_file(table_path, &tb) != 0) {
        fprintf(stderr, "qtmovies: cannot read %s\n", table_path);
        return 2;
    }
    if (ch_read_file(report_path, &rb) != 0) {
        fprintf(stderr, "qtmovies: cannot read %s\n", report_path);
        ch_buf_free(&tb);
        return 2;
    }
    ch_buf_u8(&tb, 0);
    row rows[MAX_ROWS];
    size_t n = 0;
    for (const char *s = (const char *)tb.p; s && n < MAX_ROWS; s = strchr(s, '\n'), s = s ? s + 1 : s) {
        if (strncmp(s, "M ", 2) != 0)
            continue;
        size_t len = strcspn(s + 2, " \r\n");
        if (len == 0 || len >= sizeof rows[0].name)
            continue;
        memset(&rows[n], 0, sizeof rows[n]);
        memcpy(rows[n].name, s + 2, len);
        n++;
    }
    char err[200];
    cj_value *rep = cj_parse((const char *)rb.p, rb.len, err, sizeof err);
    if (!rep || rep->type != CJ_OBJECT || n == 0) {
        fprintf(stderr, "qtmovies: %s: %s\n", rep ? table_path : report_path, rep ? "no movies" : err);
        cj_free(rep);
        ch_buf_free(&tb);
        ch_buf_free(&rb);
        return 2;
    }
    int fail = 0, passed[5] = {0, 0, 0, 0, 0}, seen[5] = {0, 0, 0, 0, 0};
    const cj_value *tel = cj_get(rep, "telemetry");
    for (size_t i = 0; tel && tel->type == CJ_ARRAY && i < tel->count; i++) {
        const char *line = cj_str(&tel->items[i]);
        if (!line || strncmp(line, "[CST] QTM-0", 11) != 0)
            continue;
        int t = line[11] - '0';
        if (t < 1 || t > 4)
            continue;
        const char *rest = line + 12;
        if (strncmp(rest, " RESULT ", 8) == 0) {
            seen[t] = 1;
            passed[t] = strncmp(rest + 8, "PASS", 4) == 0;
            continue;
        }
        int is_fail = strncmp(rest, " FAIL ", 6) == 0;
        if (is_fail) {
            fail = 1;
            printf("  %s\n", line + 6);
        }
        if (!is_fail && strncmp(rest, " OK ", 4) != 0)
            continue;
        const char *nm = rest + (is_fail ? 6 : 4);
        size_t len = strcspn(nm, " :");
        for (size_t k = 0; k < n; k++) {
            if (strlen(rows[k].name) != len || strncmp(rows[k].name, nm, len) != 0)
                continue;
            if (is_fail)
                rows[k].bad = 1;
            else if (t == 2)
                rows[k].ok2 = 1;
            else if (t == 3)
                rows[k].ok3 = 1;
        }
    }
    unsigned good = 0;
    for (size_t k = 0; k < n; k++) {
        if (rows[k].ok2 && rows[k].ok3 && !rows[k].bad) {
            good++;
            continue;
        }
        fail = 1;
        if (!rows[k].bad)
            printf("  %s: no result from %s\n", rows[k].name,
                   !rows[k].ok2 ? "QTM-02 (the run died or never got here)" : "QTM-03 (the run died or hung here)");
    }
    for (int t = 1; t <= 4; t++)
        if (!seen[t] || !passed[t]) {
            fail = 1;
            printf("  QTM-0%d %s\n", t, seen[t] ? "FAIL" : "missing");
        }
    const cj_value *se = cj_get(rep, "suite_end_seen");
    const cj_value *halts = cj_get(rep, "task_halts_reported");
    const cj_value *unexp = cj_get(rep, "unexpected");
    const cj_value *other = cj_get(rep, "other_nub_messages");
    if (!se || se->type != CJ_TRUE) {
        fail = 1;
        printf("  SUITE END not seen\n");
    }
    if (!halts || halts->type != CJ_NUMBER || halts->number != 0) {
        fail = 1;
        printf("  task halts reported to the nub: %d\n",
               halts && halts->type == CJ_NUMBER ? (int)halts->number : -1);
    }
    if (!unexp || unexp->type != CJ_ARRAY || unexp->count != 0) {
        fail = 1;
        printf("  unexpected unhandled-exception messages\n");
    }
    unsigned notes = 0;
    for (size_t i = 0; other && other->type == CJ_ARRAY && i < other->count; i++) {
        const char *s = cj_str(&other->items[i]);
        if (!s)
            continue;
        if (strstr(s, "TCoreServer") || strstr(s, "Unhandled")) {
            fail = 1;
            printf("  %.200s\n", s);
        } else {
            notes++; /* debug text is not a failure (AGENTS.md rule 14) */
        }
    }
    const char *machine = cj_str(cj_get(rep, "machine"));
    const cj_value *ram = cj_get(rep, "ram_mb");
    printf("QT-MOVIES: %s, %d MB RAM: %u of %u movies passed, %u debug message(s)\n",
           machine ? machine : "unknown machine", ram && ram->type == CJ_NUMBER ? (int)ram->number : 0, good,
           (unsigned)n, notes);
    printf("VERDICT %s\n", fail ? "FAIL" : "PASS");
    cj_free(rep);
    ch_buf_free(&tb);
    ch_buf_free(&rb);
    return fail;
}

int main(int argc, char **argv)
{
    ch_set_progname("qtmovies");
    if (argc == 3 && !strcmp(argv[1], "gen"))
        return cmd_gen(argv[2]);
    if (argc == 4 && !strcmp(argv[1], "verdict"))
        return cmd_verdict(argv[2], argv[3]);
    fprintf(stderr, "usage: qtmovies gen OUTDIR | qtmovies verdict TABLE CST_REPORT_JSON\n");
    return 2;
}
