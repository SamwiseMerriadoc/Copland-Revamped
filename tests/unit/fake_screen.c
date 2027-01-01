/*
 * fake_screen.c — test only (X11): a window named "DingusPPC" for test_cstd.sh's alert case. It draws a
 * guest screen with the Finder's "error of type 1" alert, made from the two reference pictures, and a
 * cursor that sits (15, 23) away from the host pointer, as a guest's does. A button release with the
 * cursor on OK takes the alert away and writes "dismissed" to the file named as second argument.
 * With a third argument "arrow" the cursor has the classic arrow's shape (cmprun finds it by that too);
 * with "nocursor" none is drawn. With "miss" the first click on OK is lost, as on a busy host; with "far" the
 * cursor sits (60, 150) away, outside the box that is searched first.
 * usage: fake_screen <reference directory> <result file> [arrow|nocursor|miss|far]
 */
#include <coplandhost/image.h>

#include <X11/Xlib.h>
#include <X11/Xutil.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define W 640
#define H 480
#define OFF_X 15
#define OFF_Y 23
#define ICON_X 154
#define ICON_Y 102

static uint32_t g_px[W * H];

static void rect(int x, int y, int w, int h, uint32_t colour)
{
    int i, j;
    for (j = y; j < y + h && j < H; j++)
        for (i = x; i < x + w && i < W; i++)
            g_px[j * W + i] = colour;
}

static int picture(const char *dir, const char *name, int x, int y)
{
    char path[4096];
    ch_buf b;
    ch_image img;
    int i, j;
    snprintf(path, sizeof path, "%s/%s", dir, name);
    ch_buf_init(&b);
    if (ch_read_file(path, &b) != 0 || ch_image_decode(b.p, b.len, &img) != 0)
        return -1;
    for (j = 0; j < img.h; j++)
        for (i = 0; i < img.w; i++) {
            const uint8_t *p = img.rgb + 3 * (j * img.w + i);
            g_px[(y + j) * W + x + i] = (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
        }
    ch_image_free(&img);
    ch_buf_free(&b);
    return 0;
}

static int draw(const char *dir, int alert, int cx, int cy, int arrow)
{
    int row;
    rect(0, 0, W, H, 0x888888);
    rect(0, 0, W, 20, 0xFFFFFF);
    /* the colour strip of the "Sounds & Monitors" panel at 256 colours, which cmprun checks */
    for (row = 0; row < 16; row++) {
        rect(143 + row * 35 / 4, 223, (row + 1) * 35 / 4 - row * 35 / 4, 5, (uint32_t)(row * 17) << 16);
        rect(143 + row * 35 / 4, 228, (row + 1) * 35 / 4 - row * 35 / 4, 5, (uint32_t)(row * 17) << 8);
        rect(143 + row * 35 / 4, 233, (row + 1) * 35 / 4 - row * 35 / 4, 5, (uint32_t)(row * 17));
    }
    if (alert) {
        rect(140, 90, 380, 100, 0xFFFFFF);
        if (picture(dir, "cst15_alert_stop_icon.png", ICON_X, ICON_Y) != 0 ||
            picture(dir, "cst15_alert_type1_line.png", 209, 118) != 0)
            return -1;
        rect(ICON_X + 311 - 25, ICON_Y + 69 - 9, 50, 18, 0x333333); /* OK */
    }
    if (arrow < 0) {
        /* no cursor */
    } else if (arrow) {
        rect(cx, cy - 1, 1, 1, 0xFFFFFF);
        for (row = 0; row < 8; row++) {
            rect(cx - 1, cy + row, 1, 1, 0xFFFFFF);
            rect(cx, cy + row, 1 + row, 1, 0x000000);
            rect(cx + 1 + row, cy + row, 1, 1, 0xFFFFFF);
        }
    } else {
        for (row = 0; row < 14; row++) /* the arrow, its hotspot at the top left */
            rect(cx, cy + row, 1 + row / 2, 1, 0x000000);
    }
    return 0;
}

int main(int argc, char **argv)
{
    Display *d = XOpenDisplay(NULL);
    Window win;
    XImage *img;
    GC gc;
    const char *mode = argc == 4 ? argv[3] : "";
    int scr, alert = 1, cx = 300, cy = 300, miss = strcmp(mode, "miss") == 0;
    int arrow = strcmp(mode, "arrow") == 0 ? 1 : strcmp(mode, "nocursor") == 0 ? -1 : 0;
    int off_x = strcmp(mode, "far") == 0 ? 60 : OFF_X, off_y = strcmp(mode, "far") == 0 ? 150 : OFF_Y;
    if (argc < 3 || !d)
        return 2;
    alarm(150); /* never outlive a broken test */
    scr = DefaultScreen(d);
    win = XCreateSimpleWindow(d, RootWindow(d, scr), 0, 0, W, H, 0, 0, 0);
    XStoreName(d, win, "DingusPPC");
    XSelectInput(d, win, ExposureMask | PointerMotionMask | ButtonPressMask | ButtonReleaseMask);
    XMapWindow(d, win);
    gc = DefaultGC(d, scr);
    img = XCreateImage(d, DefaultVisual(d, scr), (unsigned)DefaultDepth(d, scr), ZPixmap, 0, (char *)g_px, W, H,
                       32, 0);
    if (!img)
        return 2;
    for (;;) {
        XEvent e;
        XNextEvent(d, &e);
        if (e.type == MotionNotify) {
            cx = e.xmotion.x + off_x;
            cy = e.xmotion.y + off_y;
            cx = cx > W - 1 ? W - 1 : cx;
            cy = cy > H - 1 ? H - 1 : cy;
        } else if (e.type == ButtonRelease && alert && abs(cx - (ICON_X + 311)) <= 25 &&
                   abs(cy - (ICON_Y + 69)) <= 9) {
            FILE *f;
            if (miss) {
                miss = 0;
                continue;
            }
            f = fopen(argv[2], "w");
            alert = 0;
            if (f) {
                fprintf(f, "dismissed %d %d\n", cx, cy);
                fclose(f);
            }
        }
        if (draw(argv[1], alert, cx, cy, arrow) != 0)
            return 2;
        XPutImage(d, win, gc, img, 0, 0, 0, 0, W, H);
        XFlush(d);
    }
}
