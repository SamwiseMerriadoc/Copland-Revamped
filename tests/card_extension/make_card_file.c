/*
 * make_card_file — a card maker's file for "Sounds & Monitors", made of our own parts only: 'card' (one for
 * each name), 'mntr' (card_ext.s, assembled), 'DITL' and, unless --no-gamma, one darkening 'gama'.
 *
 *   make_card_file CODE.bin OUT.bin [--name NAME]... [--file NAME] [--no-gamma] [--no-options]
 *
 * OUT is a MacBinary II file of type 'INIT' for the Extensions folder (hcopy -m). The names are the card names
 * the panel shows on its Monitor page; D11E4 answers "Display" on the pm7500 and pm7100 (panel probe), which is
 * the default.
 *
 * This program is free software under the GNU General Public License, version 3 or later.
 */
#include "coplandhost/buf.h"
#include "coplandhost/rsrc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { kBase = -4096, kMaxNames = 8 };

/* one dialog item: 4 bytes of placeholder, top, left, bottom, right, type, length, bytes, padded to even */
static size_t item(uint8_t *p, int top, int left, int bottom, int right, int type, const char *text)
{
    size_t n = text ? strlen(text) : 0;
    int r[4] = {top, left, bottom, right};
    memset(p, 0, 16 + n);
    for (int i = 0; i < 4; i++) {
        p[4 + 2 * i] = (uint8_t)(r[i] >> 8);
        p[5 + 2 * i] = (uint8_t)r[i];
    }
    p[12] = (uint8_t)type;
    p[13] = (uint8_t)n;
    memcpy(p + 14, text, n);
    return 14 + n + (n & 1);
}

int main(int argc, char **argv)
{
    const char *names[kMaxNames], *file = "Card Extension";
    int count = 0, gamma = 1, options = 1;
    if (argc < 3) {
        fprintf(stderr, "usage: make_card_file CODE.bin OUT.bin [--name NAME]... [--file NAME] [--no-gamma] "
                        "[--no-options]\n");
        return 2;
    }
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "--name") && i + 1 < argc && count < kMaxNames && strlen(argv[i + 1]) < 255)
            names[count++] = argv[++i];
        else if (!strcmp(argv[i], "--file") && i + 1 < argc)
            file = argv[++i];
        else if (!strcmp(argv[i], "--no-gamma"))
            gamma = 0;
        else if (!strcmp(argv[i], "--no-options"))
            options = 0;
        else {
            fprintf(stderr, "make_card_file: bad argument %s\n", argv[i]);
            return 2;
        }
    }
    if (!count)
        names[count++] = "Display";

    FILE *f = fopen(argv[1], "rb");
    if (!f) {
        perror(argv[1]);
        return 2;
    }
    static uint8_t code[8192];
    size_t code_len = fread(code, 1, sizeof code, f);
    fclose(f);
    if (!code_len || code_len == sizeof code) {
        fprintf(stderr, "make_card_file: %s is empty or too large\n", argv[1]);
        return 2;
    }

    static uint8_t cards[kMaxNames][256], ditl[256], table[12 + 256];
    ch_resource res[kMaxNames + 3];
    size_t n = 0;
    for (int i = 0; i < count; i++) {
        size_t len = strlen(names[i]);
        cards[i][0] = (uint8_t)len;
        memcpy(cards[i] + 1, names[i], len);
        res[n++] = (ch_resource){{'c', 'a', 'r', 'd'}, (int16_t)(kBase + i), cards[i], len + 1};
    }
    if (options) {
        size_t at = 2;
        ditl[0] = 0, ditl[1] = 2; /* three items */
        at += item(ditl + at, 4, 10, 20, 250, 8 | 0x80, "Test card extension");
        at += item(ditl + at, 28, 10, 46, 200, 5, "Test box");
        at += item(ditl + at, 54, 10, 70, 330, 8 | 0x80, "Not started");
        res[n++] = (ch_resource){{'m', 'n', 't', 'r'}, kBase, code, code_len};
        res[n++] = (ch_resource){{'D', 'I', 'T', 'L'}, kBase, ditl, at};
    }
    if (gamma) {
        /* a video gamma table: version 0, type 0, no formula data, 1 channel, 256 entries of 8 bits */
        static const uint8_t head[12] = {0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 0, 8};
        memcpy(table, head, sizeof head);
        for (int i = 0; i < 256; i++)
            table[12 + i] = (uint8_t)(i / 2); /* half as bright: plain in a picture */
        res[n++] = (ch_resource){{'g', 'a', 'm', 'a'}, kBase, table, sizeof table};
    }

    ch_buf fork = {0}, mb = {0};
    ch_rsrc_build(res, n, &fork);
    if (ch_macbinary2(file, "INIT", "CRtx", NULL, 0, fork.p, fork.len, &mb)) {
        fprintf(stderr, "make_card_file: bad file name\n");
        return 2;
    }
    f = fopen(argv[2], "wb");
    if (!f || fwrite(mb.p, 1, mb.len, f) != mb.len || fclose(f)) {
        perror(argv[2]);
        return 2;
    }
    printf("%s: \"%s\", %zu resources\n", argv[2], file, n);
    return 0;
}
