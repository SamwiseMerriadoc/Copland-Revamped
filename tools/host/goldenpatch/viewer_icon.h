/*
 * viewer_icon.h: the icons of "Viewer" and of its documents, drawn for this project, and their resources
 * in the sizes of a classic icon family ('ICN#', 'icl4', 'icl8' of 32 x 32; 'ics#', 'ics4', 'ics8' of
 * 16 x 16). The small ones are every second dot of the large ones.
 *   '.' transparent   '#' black   'w' white   'b' blue   'y' yellow   'g' light grey
 */
#ifndef COPLAND_GOLDENPATCH_VIEWER_ICON_H
#define COPLAND_GOLDENPATCH_VIEWER_ICON_H

#include <stddef.h>
#include <stdint.h>
#include <string.h>

/* A picture with a magnifying glass on it. */
static const char *const kViewerArt[32] = {
    "................................", "..########################......", "..#wwwwwwwwwwwwwwwwwwwwww#......",
    "..#wbbbbbbbbbbbbbbbbbbbbw#......", "..#wbbbbbbbbbbbbbbyybbbbw#......", "..#wbbbbbbbbbbbbbyyyybbbw#......",
    "..#wbbbbbbbbbbbbbyyyybbbw#......", "..#wbbbbbbbbbbbbbbyybbbbw#......", "..#wbbbbbbbbbbbbbbbbbbbbw#......",
    "..#wbbbbbbbbb########bbbw#......", "..#wbbbbbgbb##wwwwww##bbw#......", "..#wbbbbgggb#wwggggww#bbw#......",
    "..#wbbbggg##wwggggggww##w#......", "..#wbbggggg#wggggggggw#gw#......", "..#wbggggg##wggggggggw##w#......",
    "..#wggggggg#wggggggggw#gw#......", "..#wggggggg#wwggggggww#gw#......", "..#wwwwwwwww##wwggww##www#......",
    "..###########b##wwww##b###......", ".............####www##..........", "................########........",
    "....................#####.......", ".....................#####......", "......................#####.....",
    ".......................#####....", "........................#####...", ".........................#####..",
    "..........................####..", "...........................##...", "................................",
    "................................", "................................"};

/* A page with a small picture: what Viewer's own documents look like. */
static const char *const kViewerDocArt[32] = {
    "......###################.......", "......#wwwwwwwwwwwwwwww##.......", "......#wwwwwwwwwwwwwwww#w#......",
    "......#wwwwwwwwwwwwwwww#ww#.....", "......#wwwwwwwwwwwwwwww#www#....", "......#wwwwwwwwwwwwwwww######...",
    "......#wwwwwwwwwwwwwwwwwwwww#...", "......#ww#################ww#...", "......#ww#bbbbbbbbbbbbbbb#ww#...",
    "......#ww#bbbbbbbbbbbyybb#ww#...", "......#ww#bbbbbbbbbbyyyyb#ww#...", "......#ww#bbbbbbbbbbbyybb#ww#...",
    "......#ww#bbbbbgbbbbbbbbb#ww#...", "......#ww#bbbbgggbbbbbbbb#ww#...", "......#ww#bbbgggggbbbgbbb#ww#...",
    "......#ww#bbgggggggbgggbb#ww#...", "......#ww#ggggggggggggggg#ww#...", "......#ww#################ww#...",
    "......#wwwwwwwwwwwwwwwwwwwww#...", "......#ww################www#...", "......#wwwwwwwwwwwwwwwwwwwww#...",
    "......#ww#################ww#...", "......#wwwwwwwwwwwwwwwwwwwww#...", "......#ww############wwwwwww#...",
    "......#wwwwwwwwwwwwwwwwwwwww#...", "......#ww#################ww#...", "......#wwwwwwwwwwwwwwwwwwwww#...",
    "......#wwwwwwwwwwwwwwwwwwwww#...", "......#wwwwwwwwwwwwwwwwwwwww#...", "......#wwwwwwwwwwwwwwwwwwwww#...",
    "......#wwwwwwwwwwwwwwwwwwwww#...", "......#######################..."};

typedef struct {
    uint8_t icn[256], icl4[512], icl8[1024], ics[64], ics4[128], ics8[256];
} viewer_icons;

/* One size of a family: side 32 (step 1) or 16 (step 2). */
static void viewer_icon_size(const char *const *art, int side, uint8_t *bw, uint8_t *four, uint8_t *eight)
{
    int step = 32 / side, x, y;
    for (y = 0; y < side; y++)
        for (x = 0; x < side; x++) {
            char c = art[y * step][x * step];
            int at = y * side + x;
            uint8_t v8 = 0, v4 = 0;
            switch (c) {
            case '#': v8 = 255, v4 = 15; break;
            case 'b': v8 = 193, v4 = 7; break;
            case 'y': v8 = 5, v4 = 1; break;
            case 'g': v8 = 43, v4 = 12; break;
            default: break;
            }
            if (c != '.') /* the mask follows the picture */
                bw[side * side / 8 + at / 8] |= (uint8_t)(0x80u >> (at % 8));
            if (c == '#' || c == 'b')
                bw[at / 8] |= (uint8_t)(0x80u >> (at % 8));
            four[at / 2] |= (uint8_t)(at & 1 ? v4 : v4 << 4);
            eight[at] = v8;
        }
}

static void viewer_icon_make(const char *const *art, viewer_icons *out)
{
    memset(out, 0, sizeof *out);
    viewer_icon_size(art, 32, out->icn, out->icl4, out->icl8);
    viewer_icon_size(art, 16, out->ics, out->ics4, out->ics8);
}

#endif /* COPLAND_GOLDENPATCH_VIEWER_ICON_H */
