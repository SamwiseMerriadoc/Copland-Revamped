/*
 * test_screen.c — CTest for the pure parts of `cstd`'s slice 5: PNG and BMP reading (the vectors were
 * made with Pillow, which the Python host uses), the framebuffer classes, the alert search, the cursor
 * search, the pictures in result.json and the nub inspection requests. No emulator, no X server.
 */
#include <coplandhost/cstreport.h>
#include <coplandhost/image.h>
#include <coplandhost/nubinspect.h>
#include <coplandhost/screen.h>
#include <coplandhost/sha256.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond)) {                                                          \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            failures++;                                                         \
        }                                                                       \
    } while (0)

static const uint8_t png_pal4[257] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
    0x00, 0x00, 0x00, 0x21, 0x00, 0x00, 0x00, 0x09, 0x04, 0x03, 0x00, 0x00, 0x00, 0x4e, 0x35, 0x58,
    0x07, 0x00, 0x00, 0x00, 0x30, 0x50, 0x4c, 0x54, 0x45, 0xff, 0x00, 0x00, 0x00, 0xff, 0x00, 0x00,
    0x00, 0xff, 0x09, 0x08, 0x07, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x70, 0xfb, 0xbe, 0xe5, 0x00, 0x00, 0x00,
    0x8c, 0x49, 0x44, 0x41, 0x54, 0x78, 0xda, 0x05, 0xc1, 0xbb, 0x0a, 0xc2, 0x40, 0x10, 0x05, 0xd0,
    0x3b, 0x77, 0x1a, 0x41, 0x64, 0x47, 0x52, 0x68, 0xa3, 0x4c, 0xb4, 0xb0, 0x92, 0x3c, 0xfc, 0xff,
    0x7f, 0x10, 0xac, 0xc5, 0x05, 0x9b, 0x34, 0xca, 0x92, 0xc2, 0x08, 0xb2, 0x59, 0xcf, 0x51, 0xb9,
    0x6c, 0x06, 0x2d, 0xee, 0x83, 0x96, 0xea, 0xb4, 0x18, 0x9b, 0x2f, 0x00, 0x1a, 0xe1, 0xd6, 0x0a,
    0xa8, 0x40, 0xe7, 0xc0, 0xa1, 0x25, 0x6b, 0xe9, 0x21, 0x6a, 0x15, 0xd8, 0x42, 0x3d, 0x2e, 0xed,
    0x3d, 0x86, 0xf0, 0xfb, 0xc8, 0x34, 0x1d, 0x4b, 0xda, 0x32, 0x86, 0xf8, 0xe8, 0x66, 0xc8, 0x8b,
    0xc1, 0xd5, 0xcc, 0x13, 0xbb, 0x94, 0x9b, 0x28, 0xa9, 0xa0, 0x60, 0x9d, 0xef, 0x21, 0x41, 0xcc,
    0x85, 0xf9, 0xb6, 0x7b, 0x66, 0x3d, 0x5f, 0x75, 0x95, 0x00, 0x08, 0xe9, 0x04, 0x00, 0x05, 0x6a,
    0x51, 0x80, 0x05, 0xb3, 0xec, 0x2b, 0xf6, 0x36, 0x3b, 0x47, 0xd9, 0x11, 0x7f, 0xec, 0x69, 0x2b,
    0xe2, 0x04, 0x1e, 0x8c, 0x6b, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60,
    0x82,
};
#define PNG_PAL4_SHA "6ec7af485d7c4cf794aa5da5756f90c8e54602c22eb61246c90bd1214ae1ac5c"
static const uint8_t png_bit1[74] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
    0x00, 0x00, 0x00, 0x0d, 0x00, 0x00, 0x00, 0x03, 0x01, 0x00, 0x00, 0x00, 0x00, 0x60, 0x9a, 0xb8,
    0xa1, 0x00, 0x00, 0x00, 0x11, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0x98, 0xe4, 0xc1, 0xa8,
    0x92, 0xc3, 0xe0, 0xa9, 0x00, 0x00, 0x09, 0xad, 0x01, 0xd5, 0xd3, 0x51, 0xa5, 0x35, 0x00, 0x00,
    0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60, 0x82,
};
#define PNG_BIT1_SHA "72b64095d6238646115abe83ed9f393d2b83abacbd7d73fc37c8538d492424a5"
static const uint8_t png_rgba[129] = {
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
    0x00, 0x00, 0x00, 0x05, 0x00, 0x00, 0x00, 0x04, 0x08, 0x06, 0x00, 0x00, 0x00, 0x46, 0x33, 0xf5,
    0x40, 0x00, 0x00, 0x00, 0x48, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x2d, 0xca, 0xbb, 0x09, 0x80,
    0x40, 0x00, 0x05, 0xc1, 0x5d, 0xfc, 0x3c, 0x91, 0x2b, 0xea, 0x12, 0x73, 0x4b, 0xd2, 0x40, 0x10,
    0x14, 0xc4, 0x8e, 0xac, 0xc3, 0x6a, 0x4c, 0x9c, 0x78, 0x04, 0x08, 0x1a, 0x1a, 0x43, 0x67, 0x88,
    0x3e, 0xed, 0x5c, 0xc3, 0x6a, 0xd8, 0x0d, 0x9b, 0xe1, 0xd4, 0x65, 0x98, 0x96, 0xd0, 0x1b, 0x06,
    0xc3, 0x68, 0x28, 0x5a, 0xcb, 0xfb, 0x84, 0xe3, 0x9f, 0x97, 0xe1, 0xf6, 0x03, 0x3e, 0x66, 0x09,
    0x8d, 0x3f, 0x94, 0xfd, 0x53, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae, 0x42, 0x60,
    0x82,
};
#define PNG_RGBA_SHA "b35b0c7604216601305a6f94c31049abcee14c647e41917cdfe3b75321cc8040"
static const uint8_t bmp_rgb[78] = {
    0x42, 0x4d, 0x4e, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x36, 0x00, 0x00, 0x00, 0x28, 0x00,
    0x00, 0x00, 0x03, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x18, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x18, 0x00, 0x00, 0x00, 0xc4, 0x0e, 0x00, 0x00, 0xc4, 0x0e, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x50, 0x04, 0xc0, 0xd1, 0x04, 0xc7, 0x59, 0x04, 0xce, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x07, 0x04, 0x00, 0x0e, 0x00, 0x00, 0x00,
};
#define BMP_RGB_SHA "07392823f801d01f9a2dc71d4141b38d1152433800b7bcf05fa4240ecad54402"

/* decodes and compares size and pixel hash; damaged and cut copies must be refused or survive */
static void decodes(const uint8_t *data, size_t n, int w, int h, const char *sha)
{
    ch_image img;
    char hex[65];
    size_t i;
    uint8_t *copy = (uint8_t *)ch_xmalloc(n);
    CHECK(ch_image_decode(data, n, &img) == 0);
    CHECK(img.w == w);
    CHECK(img.h == h);
    if (img.rgb) {
        ch_sha256_hex(img.rgb, (size_t)img.w * (size_t)img.h * 3, hex);
        CHECK(strcmp(hex, sha) == 0);
    }
    ch_image_free(&img);
    for (i = 0; i < n; i++) {
        memcpy(copy, data, n);
        copy[i] = (uint8_t)(copy[i] ^ 0x5A);
        ch_image_decode(copy, n, &img);
        ch_image_free(&img);
        ch_image_decode(data, i, &img);
        ch_image_free(&img);
    }
    free(copy);
}

static void paint(ch_image *img, int x0, int y0, int x1, int y1, int r, int g, int b)
{
    int x, y;
    for (y = y0; y < y1; y++)
        for (x = x0; x < x1; x++) {
            uint8_t *p = img->rgb + 3 * (y * img->w + x);
            p[0] = (uint8_t)r;
            p[1] = (uint8_t)g;
            p[2] = (uint8_t)b;
        }
}

static void blank(ch_image *img, int w, int h, int grey)
{
    img->w = w;
    img->h = h;
    img->rgb = (uint8_t *)ch_xmalloc((size_t)w * (size_t)h * 3);
    paint(img, 0, 0, w, h, grey, grey, grey);
}

static const char *class_of(const ch_image *img)
{
    ch_fb fb;
    ch_fb_analyze(img, &fb);
    return fb.status;
}

static void test_images(void)
{
    ch_image img, back;
    ch_buf png;
    int i;
    decodes(png_pal4, sizeof png_pal4, 33, 9, PNG_PAL4_SHA);
    decodes(png_bit1, sizeof png_bit1, 13, 3, PNG_BIT1_SHA);
    decodes(png_rgba, sizeof png_rgba, 5, 4, PNG_RGBA_SHA);
    decodes(bmp_rgb, sizeof bmp_rgb, 3, 2, BMP_RGB_SHA);
    /* what is written reads back: repeats for the matcher, then bytes that do not repeat */
    blank(&img, 301, 77, 200);
    for (i = 301 * 40 * 3; i < 301 * 77 * 3; i++)
        img.rgb[i] = (uint8_t)((i * 2654435761u) >> 24);
    ch_buf_init(&png);
    ch_png_encode(&img, &png);
    CHECK(ch_image_decode(png.p, png.len, &back) == 0);
    CHECK(back.w == 301 && back.h == 77);
    CHECK(back.rgb && memcmp(back.rgb, img.rgb, 301 * 77 * 3) == 0);
    ch_image_free(&back);
    ch_image_free(&img);
    ch_buf_free(&png);
    /* a screendump of QEMU (PPM), whole and cut short */
    {
        static const uint8_t ppm[] = "P6\n2 1\n255\n\x01\x02\x03\x04\x05\x06";
        CHECK(ch_image_decode(ppm, sizeof ppm - 1, &back) == 0);
        CHECK(back.w == 2 && back.h == 1 && back.rgb && back.rgb[5] == 6);
        ch_image_free(&back);
        CHECK(ch_image_decode(ppm, sizeof ppm - 2, &back) == -1);
        CHECK(ch_image_decode(ppm, 7, &back) == -1);
    }
}

static void test_classes(void)
{
    ch_image img;
    ch_fb fb;
    blank(&img, 640, 480, 0);
    CHECK(strcmp(class_of(&img), "BLACK_SCREEN_HALT") == 0);
    paint(&img, 0, 0, 640, 480, 255, 255, 255);
    CHECK(strcmp(class_of(&img), "WHITE_SCREEN_HALT") == 0);
    paint(&img, 0, 0, 640, 480, 100, 100, 100);
    CHECK(strcmp(class_of(&img), "NO_MENU_BAR_STALL") == 0);
    paint(&img, 0, 0, 640, 20, 255, 255, 255);
    ch_fb_analyze(&img, &fb);
    CHECK(strcmp(fb.status, "DESKTOP_OK") == 0);
    CHECK(fb.metric[0] == 1.0);
    CHECK(strlen(fb.sha16) == 16);
    paint(&img, 0, 0, 640, 480, 150, 150, 150); /* gray everywhere with the picture in the middle */
    paint(&img, 230, 165, 410, 315, 0, 0, 255);
    CHECK(strcmp(class_of(&img), "SAD_MAC_HALT") == 0);
    ch_image_free(&img);
}

static void test_search(void)
{
    ch_image frame, tmpl, a, b, c;
    int x = -1, y = -1;
    blank(&frame, 60, 40, 255);
    blank(&tmpl, 5, 4, 255);
    paint(&tmpl, 1, 1, 3, 3, 0, 0, 0);
    CHECK(!ch_screen_find(&frame, &tmpl, &x, &y));
    paint(&frame, 31, 11, 33, 13, 127, 127, 127); /* dark enough */
    CHECK(ch_screen_find(&frame, &tmpl, &x, &y));
    CHECK(x == 30 && y == 10);
    paint(&frame, 31, 11, 33, 13, 128, 128, 128); /* not dark */
    CHECK(!ch_screen_find(&frame, &tmpl, &x, &y));

    blank(&a, 100, 80, 200);
    blank(&b, 100, 80, 200);
    blank(&c, 100, 80, 200);
    CHECK(!ch_screen_cursor(&a, &b, &c, 0, 0, 100, 80, &x, &y));
    paint(&a, 20, 30, 28, 38, 0, 0, 0); /* the cursor, then nudged by 6, then back */
    paint(&b, 26, 30, 34, 38, 0, 0, 0);
    paint(&c, 20, 30, 28, 38, 0, 0, 0);
    CHECK(ch_screen_cursor(&a, &b, &c, 0, 0, 100, 80, &x, &y));
    CHECK(x == 20 && y == 30);
    ch_image_free(&frame);
    ch_image_free(&tmpl);
    ch_image_free(&a);
    ch_image_free(&b);
    ch_image_free(&c);
}

static int has(const ch_buf *b, const char *want)
{
    size_t n = strlen(want), i;
    for (i = 0; i + n <= b->len; i++)
        if (memcmp(b->p + i, want, n) == 0)
            return 1;
    fprintf(stderr, "missing: %s\n", want);
    return 0;
}

static void test_report(void)
{
    ch_shot shots[2];
    ch_cst_log log;
    ch_cst_run run;
    ch_buf out;
    memset(shots, 0, sizeof shots);
    memset(&log, 0, sizeof log);
    memset(&run, 0, sizeof run);
    snprintf(shots[0].name, sizeof shots[0].name, "one");
    snprintf(shots[0].fb.sha16, sizeof shots[0].fb.sha16, "0123456789abcdef");
    shots[0].fb.status = "DESKTOP_OK";
    shots[0].t = 1.5;
    shots[1] = shots[0];
    snprintf(shots[1].name, sizeof shots[1].name, "two");
    shots[1].fb.status = "WHITE_SCREEN_HALT";
    shots[1].freeze = 1;
    CHECK(strcmp(ch_cst_session_verdict(&log, shots, 1, NULL, NULL), "SURVIVED") == 0);
    CHECK(strcmp(ch_cst_session_verdict(&log, shots, 2, NULL, NULL), "WHITE_SCREEN_HALT") == 0);
    shots[1].fb.status = "DESKTOP_OK";
    CHECK(strcmp(ch_cst_session_verdict(&log, shots, 2, NULL, NULL), "FRAMEBUFFER_FREEZE") == 0);
    shots[1].fb.status = "NO_MENU_BAR_STALL";
    shots[1].freeze = 0;
    CHECK(strcmp(ch_cst_session_verdict(&log, shots, 2, NULL, NULL), "NO_MENU_BAR_STALL") == 0);
    run.run_name = "r";
    run.machine = "pm7100";
    run.cpu = "601";
    run.prepared_image = "i";
    run.shots = shots;
    run.nshots = 2;
    ch_buf_init(&out);
    ch_cst_write_result(&run, &log, NULL, &out);
    CHECK(has(&out, "\"verdict\": \"NO_MENU_BAR_STALL\""));
    CHECK(has(&out, "\"fault_count\": 1,"));
    CHECK(has(&out, "\"name\": \"two\""));
    CHECK(has(&out, "\"type_hex\": \"0xFB01\",\n      \"status\": \"NO_MENU_BAR_STALL\",\n      "
                    "\"snapshot\": \"two\","));
    ch_buf_free(&out);
}

/* A nub that answers the register request and nothing else. */
typedef struct {
    uint8_t reply[2 + 2 + 2 + 4 + 38 * 4];
    int sent, pending;
} nub;

static void nub_send(void *user, uint16_t seq, uint16_t op, const uint8_t *body, size_t n)
{
    nub *s = (nub *)user;
    (void)body;
    (void)n;
    s->sent++;
    s->pending = op == 102;
    memset(s->reply, 0, sizeof s->reply);
    ch_wr16(s->reply, seq);
    ch_wr16(s->reply + 2, 0x04B2);
    ch_wr32(s->reply + 10 + 4, 0x2002); /* r1: odd for a stack, so no frames are read */
}

static int nub_recv(void *user, const uint8_t **pay, size_t *n)
{
    nub *s = (nub *)user;
    if (!s->pending)
        return 0;
    s->pending = 0;
    *pay = s->reply;
    *n = sizeof s->reply;
    return 1;
}

static void test_nub(void)
{
    static const ch_nub_read reads[1] = { { 0x900, 4 } };
    uint8_t halt[40] = { 0 };
    nub s;
    ch_nub_io io;
    ch_buf out;
    memset(&s, 0, sizeof s);
    io.send = nub_send;
    io.recv = nub_recv;
    io.user = &s;
    ch_buf_init(&out);
    ch_nub_capture(&io, halt, sizeof halt, reads, 1, &out);
    CHECK(s.sent == 5); /* registers, current process, two probes, the extra read */
    CHECK(has(&out, "\"frames\": []"));
    CHECK(has(&out, "\"0x00000900\": null"));
    CHECK(has(&out, "\"timeout\": true"));
    ch_buf_free(&out);
}

int main(void)
{
    test_images();
    test_classes();
    test_search();
    test_report();
    test_nub();
    if (!failures)
        puts("test_screen: all checks passed");
    return failures != 0;
}
