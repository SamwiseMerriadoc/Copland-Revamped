/*
 * pcv_icons.c: the icons of a PC disk and a PC CD, and the resource fork of the volume's invisible "Icon\r"
 * file that holds them (custom volume icon: ICN#, icl4, icl8, ics#, ics4, ics8, ID -16455). The drawings are
 * this project's own, one character for each pixel; the 4-bit and 1-bit pictures and the mask are made from
 * them by the colour table. Chosen by the owner, 2026-12-25: the disk is a grey drive with a blue plate, the CD
 * an upright disc with a blue plate.
 */
#include "pcv_internal.h"

typedef struct {
    char c;
    uint8_t c8, c4, black; /* index in the 8-bit and 4-bit system tables; black in one bit */
} colour;

/* '.' is transparent; anything not here is white */
static const colour colours[] = {
    { '#', 255, 15, 1 },
    { 'W', 0, 0, 0 },
    { 'e', 245, 0, 0 },
    { 'd', 246, 12, 0 },
    { 'c', 43, 12, 0 },
    { 'b', 247, 12, 0 },
    { '8', 249, 13, 1 },
    { '3', 172, 14, 1 },
    { 'B', 211, 6, 1 },
    { 'L', 120, 7, 0 },
    { 'g', 191, 8, 1 },
    { 'p', 6, 0, 0 },
    { 'q', 36, 0, 0 },
    { 's', 2, 0, 0 },
    { 'V', 0, 0, 1 },
};

static const char disk_32[32 * 32 + 1] =
        "................................"
        "................................"
        "................................"
        "................................"
        "................................"
        "................................"
        "................................"
        ".......##################......."
        ".......#WWWWWWWWWWWWWWWW#......."
        "......#Wddddddddddddddddd#......"
        ".....#Wddddddddddddddddddd#....."
        "....#Wddddddddddddddddddddd#...."
        "...#Wddddddddddddddddddddddd#..."
        "..#Wddddddddddddddddddddddddd#.."
        "..#VVVVV################VVVVV#.."
        "..#eeeee#BWWWWBBBBWWWWB#bbbbb#.."
        "..#eeeee#BWWBWWBBWWBBBB#bbbbb#.."
        "..#eeeee#BWWBWWBBWWBBBB#bbbbb#3."
        "..#eeeee#BWWWWBBBWWBBBB#bbbbb#3."
        "..#e88ee#BWWBBBBBWWBBBB#bbbbb#3."
        "..#eggee#BWWBBBBBBWWWWB#bbbbb#3."
        "..#eeeee#BBBBBBBBBBBBBB#bbbbb#3."
        "..#bbbbb################bbbbb#3."
        "...###########################3."
        ".....33333333333333333333333333."
        "................................"
        "................................"
        "................................"
        "................................"
        "................................"
        "................................"
        "................................";
static const char disk_16[16 * 16 + 1] =
        "................"
        "................"
        "................"
        "...##########..."
        "..#WWWWWWWWWW#.."
        ".#dddddddddddd#."
        "#VVBBBBBBBBBVV#."
        "#eeBWWBBBWWBbb#."
        "#eeBWBWBWBBBbb#3"
        "#eeBWWBBWBBBbb#3"
        "#eeBWBBBBWWBbb#3"
        "#eeBBBBBBBBBbb#3"
        ".##############3"
        "..33333333333333"
        "................"
        "................";

static const char cd_32[32 * 32 + 1] =
        "................................"
        "............#######............."
        ".........###qqccccc###.........."
        "........#WWqqqqccccccc#........."
        "......##WWWWqqqcccccccc##......."
        ".....#WWWWWWqqqcccccccccc#......"
        ".....#WWWWWWWqqcccccccccc#3....."
        "....#WWWWWWWWqqcccccccccbb#....."
        "...#WWWWWWWWWqqccccccccbbbb#...."
        "...#pWWWWWWWWcccccccccbbbbb#3..."
        "...#pppWWWWcc88888cccbbbbbb#3..."
        "..#ppppppWWc8eeeee8cbbbbbbbb#..."
        "..#sppppppc8eee#eee8bbbbbbbb#3.."
        "..#sssssssc8ee###ee8bbbbbbbb#3.."
        "..#sssssssc8e#####e8bsssssss#3.."
        "..#cccccccc8ee###ee8bsssssss#3.."
        "..#cccccccc8eee#eee8bpppppps#3.."
        "..#ccccccccc8eeeee8bWWpppppp#3.."
        "...#ccccccccc88888bbWWWWppp#33.."
        "...#ccccccccbbbbbbWWWWWWWWp#3..."
        "...#cccc################WWW#3..."
        "....#ccc#LLLLLLLLLLLLLL#WW#33..."
        ".....#cc#BWWWWBBBBWWWWB#3#33...."
        ".....#cc#BWWBWWBBWWBBBB#3#3....."
        "......###BWWBWWBBWWBBBB#333....."
        ".......3#BWWWWBBBWWBBBB#33......"
        "........#BWWBBBBBWWBBBB#3......."
        "........#BWWBBBBBBWWWWB#3......."
        "........#BBBBBBBBBBBBBB#3......."
        "........################3......."
        "..........333333333333333......."
        "................................";
static const char cd_16[16 * 16 + 1] =
        ".....#####......"
        "...##qqccc##...."
        "..#WWWqccccc#..."
        ".#WWWWqcccccb#.."
        ".#WWWWc##ccbb#3."
        ".#ppWcc##cbbb#3."
        ".#sssccccbbbb#3."
        ".#ccccccbbsss#3."
        ".#c#########p#3."
        ".#c#WWBBBWW#W#3."
        ".#c#WBWBWBB#W#3."
        "..##WWBBWBB##33."
        "...#WBBBBWW#33.."
        "...#BBBBBBB#3..."
        "...#########3..."
        "....333333333...";

static const colour *colour_of(char c)
{
    static const colour white = { 'W', 0, 0, 0 };
    uint32_t i;

    for (i = 0; i < sizeof colours / sizeof colours[0]; i++)
        if (colours[i].c == c)
            return &colours[i];
    return &white;
}

/* One resource's data, side * side pixels of art, into zeroed bytes; returns its length. */
static uint32_t picture(uint8_t *to, const char *art, uint32_t side, uint32_t depth)
{
    uint32_t n = side * side, i;

    for (i = 0; i < n; i++) {
        const colour *c = colour_of(art[i]);
        int inside = art[i] != '.';

        if (depth == 8u) {
            to[i] = inside ? c->c8 : 0u;
        } else if (depth == 4u) {
            to[i / 2u] |= (uint8_t)((inside ? c->c4 : 0u) << ((i & 1u) != 0u ? 0 : 4));
        } else { /* the one-bit picture, then the mask */
            if (inside && c->black)
                to[i / 8u] |= (uint8_t)(0x80u >> (i % 8u));
            if (inside)
                to[n / 8u + i / 8u] |= (uint8_t)(0x80u >> (i % 8u));
        }
    }
    return depth == 1u ? n / 4u : n * depth / 8u;
}

void pcv_icon_fork(int cd, uint8_t *out)
{
    enum { DATA = 256, TYPES = 6, TYPE_LIST = 28, REFS = 2 + 8 * TYPES, MAP = TYPE_LIST + REFS + 12 * TYPES };
    static const struct { char type[5]; uint8_t side, depth; } res[TYPES] = {
        { "ICN#", 32, 1 }, { "icl4", 32, 4 }, { "icl8", 32, 8 },
        { "ics#", 16, 1 }, { "ics4", 16, 4 }, { "ics8", 16, 8 }
    };
    const char *big = cd ? cd_32 : disk_32, *small = cd ? cd_16 : disk_16;
    uint32_t i, at = DATA, offs[TYPES];
    uint8_t *map, *p;

    pcv_zero(out, PCV_ICON_FORK);
    for (i = 0; i < TYPES; i++) {
        uint32_t len = picture(out + at + 4u, res[i].side == 32u ? big : small, res[i].side, res[i].depth);

        offs[i] = at - DATA;
        pcv_put32(out + at, len);
        at += 4u + len;
    }
    pcv_put32(out, DATA);
    pcv_put32(out + 4, at);
    pcv_put32(out + 8, at - DATA);
    pcv_put32(out + 12, MAP);
    map = out + at;
    pcv_copy(map, out, 16);
    pcv_put16(map + 24, TYPE_LIST);
    pcv_put16(map + 26, MAP); /* no names */
    p = map + TYPE_LIST;
    pcv_put16(p, TYPES - 1u);
    for (i = 0; i < TYPES; i++) {
        uint8_t *entry = p + 2u + 8u * i, *ref = p + REFS + 12u * i;

        pcv_copy(entry, res[i].type, 4);
        pcv_put16(entry + 6, REFS + 12u * i);
        pcv_put16(ref, 0xBFB9u); /* -16455 */
        pcv_put16(ref + 2, 0xFFFFu);
        pcv_put32(ref + 4, offs[i]); /* attributes 0 in the high byte */
    }
}
