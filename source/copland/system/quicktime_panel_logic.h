/* ---------------------------------------------------------------------------------------------------
 * quicktime_panel_logic.h: what the "QuickTime Settings" panel decides apart from the Toolbox: the
 * version as text, the names of the components it lists, and the window's places.
 *
 * Plain C99, no Toolbox types: the PowerPC program and the host test compile the same text.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_QUICKTIME_PANEL_LOGIC_H
#define COPLAND_QUICKTIME_PANEL_LOGIC_H

#include <stdint.h>

enum {
    kQtColumns = 3,
    kQtRows = 10,     /* names shown in a column */
    kQtNameBytes = 31,
    kQtHeight = 400,
    kQtColumnLeft = 22,
    kQtColumnStep = 132,
    kQtNameWide = 124,  /* the widest a name is drawn: short of the next column and of the group's edge */
    kQtTitleBase = 201,
    kQtRowBase = 214,   /* the first name's baseline; kQtRowStep apart */
    kQtRowStep = 12,
    kQtMoreBase = kQtRowBase + kQtRows * kQtRowStep, /* "N more", clear of the group's line at kQtInfoBottom */
    kQtInfoBottom = 340,
    kQtBandLines = 3
};

/* The disclaimer, word for word, and the lines it is drawn in. */
#define QT_DISCLAIMER_LINE1 "The greyed part of this control panel is a nonfunctional"
#define QT_DISCLAIMER_LINE2 "placeholder prototype: AutoPlay. The system services it"
#define QT_DISCLAIMER_LINE3 "needs are not built yet."

typedef struct {
    int count; /* all components of this kind */
    int shown; /* names kept, at most kQtRows */
    uint8_t name[kQtRows][kQtNameBytes + 1];
} QtColumn;

static inline const char *qt_column_title(int i)
{
    static const char *const titles[kQtColumns] = {"Decompressors", "Movie Importers", "Media Handlers"};
    return titles[i];
}

static inline uint32_t qt_column_type(int i)
{
    static const uint32_t types[kQtColumns] = {0x696D6463u /* 'imdc' */, 0x65617420u /* 'eat ' */,
                                               0x6D686C72u /* 'mhlr' */};
    return types[i];
}

/* Takes the next component of the column: its name (a Pascal string). A name twice is listed once, but
 * every component counts. */
static inline void qt_add(QtColumn *c, const uint8_t *name)
{
    uint8_t kept[kQtNameBytes + 1];
    int n = name ? name[0] : 0;
    c->count++;
    if (n > kQtNameBytes)
        n = kQtNameBytes;
    if (!n)
        return;
    for (int k = 0; k < n; k++)
        kept[1 + k] = name[1 + k];
    if (name[0] > kQtNameBytes)
        kept[kQtNameBytes] = 0xC9; /* MacRoman ellipsis: the name goes on */
    for (int i = 0; i < c->shown; i++) {
        int k = 0;
        if (c->name[i][0] != n)
            continue;
        while (k < n && c->name[i][1 + k] == kept[1 + k])
            k++;
        if (k == n)
            return;
    }
    if (c->shown >= kQtRows)
        return;
    c->name[c->shown][0] = (uint8_t)n;
    for (int k = 0; k < n; k++)
        c->name[c->shown][1 + k] = kept[1 + k];
    c->shown++;
}

/* The answer of Gestalt('qtim') as "8.0" or "8.0.1": major, then a digit each of minor and repair.
 * out: at least 12 bytes, ended by a NUL. */
static inline void qt_version_text(uint32_t version, char *out)
{
    int at = 0;
    unsigned major = (version >> 24) & 0xFFu, minor = (version >> 20) & 0xFu, fix = (version >> 16) & 0xFu;
    if ((major >> 4) != 0) /* binary coded decimal */
        out[at++] = (char)('0' + (major >> 4));
    out[at++] = (char)('0' + (major & 0xFu));
    out[at++] = '.';
    out[at++] = (char)('0' + minor);
    if (fix) {
        out[at++] = '.';
        out[at++] = (char)('0' + fix);
    }
    out[at] = 0;
}

#endif /* COPLAND_QUICKTIME_PANEL_LOGIC_H */

/* The drawing, with the primitives and sm_put (panel_kit.h) declared before. */
#if defined(SP_DRAW_RULES) && !defined(COPLAND_QUICKTIME_PANEL_DRAW_H)
#define COPLAND_QUICKTIME_PANEL_DRAW_H

/* The name as it is drawn, in the current font: cut until it fits kQtNameWide, then ending in an ellipsis.
 * out: at least kQtNameBytes + 1 bytes. */
static inline void qt_fit(const uint8_t *name, char *out)
{
    int n = name[0];
    for (int i = 0; i < n; i++)
        out[i] = (char)name[1 + i];
    out[n] = 0;
    if (sp_width(out) <= kQtNameWide)
        return;
    while (n > 0) {
        n--;
        while (n > 0 && (out[n - 1] == ' ' || out[n - 1] == '\xC9'))
            n--;
        out[n] = '\xC9';
        out[n + 1] = 0;
        if (sp_width(out) <= kQtNameWide)
            return;
    }
}

/* our own film strip with a play mark, drawn */
static void qt_draw_header(void)
{
    sp_set(0x55);
    sp_box(10, 14, 40, 42);
    sp_set(0xFF);
    for (int y = 13; y < 40; y += 6) {
        sp_box(y, 16, y + 3, 19);
        sp_box(y, 37, y + 3, 40);
    }
    for (int i = 0; i < 8; i++)
        sp_box(17 + i, 24, 18 + i, 25 + i);
    for (int i = 0; i < 8; i++)
        sp_box(25 + i, 24, 26 + i, 32 - i);
    sp_face_ink();
    sp_text(52, 27, "QuickTime\xAA Settings", 0);
    sp_ink();
    sp_box(43, 0, 44, kSpWidth);
    sp_set(0xFF);
    sp_box(44, 0, 45, kSpWidth);
}

static void qt_draw_popup_off(void)
{
    sp_face_box(66, 23, 84, 223);
    sp_ink();
    sp_round(65, 22, 85, 224);
    sp_text(30, 79, "AutoPlay", 0);
    for (int i = 0; i < 4; i++)
        sp_box(73 + i, 209 + i, 74 + i, 216 - i);
}

static void qt_draw_columns(const QtColumn *columns)
{
    for (int i = 0; i < kQtColumns; i++) {
        const QtColumn *c = &columns[i];
        int left = kQtColumnLeft + i * kQtColumnStep;
        sp_face_ink();
        sp_small(1);
        sp_text(left, kQtTitleBase, qt_column_title(i), 0);
        for (int row = 0; row < c->shown; row++) {
            char name[kQtNameBytes + 1];
            qt_fit(c->name[row], name);
            sp_text(left, kQtRowBase + row * kQtRowStep, name, 0);
        }
        if (c->count > c->shown) {
            char more[24];
            int at = sm_put_dec(more, 0, (uint32_t)(c->count - c->shown));
            at = sm_put(more, at, " more");
            more[at] = 0;
            sp_text(left, kQtMoreBase, more, 0);
        }
        sp_small(0);
    }
}

static void qt_draw_window(int loaded, int has_version, uint32_t version, uint32_t components,
                           const QtColumn *columns)
{
    static const char *const lines[kQtBandLines] = {QT_DISCLAIMER_LINE1, QT_DISCLAIMER_LINE2,
                                                    QT_DISCLAIMER_LINE3};
    static const SpControl audio = {22, 100, 216, "Enable Audio CD AutoPlay"};
    static const SpControl data = {22, 118, 202, "Enable CD-ROM AutoPlay"};
    char words[48];
    int at;
    qt_draw_header();
    sp_group_box(58, 132, "AutoPlay");
    qt_draw_popup_off();
    sp_check_off(&audio);
    sp_ink();
    sp_small(1);
    sp_text(236, 104, "needs audio CD support", 0);
    sp_small(0);
    sp_check_off(&data);
    sp_group_box(148, kQtInfoBottom, "Information");
    sp_face_ink();
    if (!loaded) {
        sp_text(22, 170, "QuickTime is not installed", 0);
    } else {
        at = sm_put(words, 0, "QuickTime Version: ");
        if (has_version)
            qt_version_text(version, words + at);
        else
            words[at] = '?', words[at + 1] = 0;
        sp_text(22, 170, words, 0);
        at = sm_put(words, 0, "Components: ");
        at = sm_put_dec(words, at, components);
        words[at] = 0;
        sp_text(22, 186, words, 0);
        qt_draw_columns(columns);
    }
    sp_band(lines, kQtBandLines, kQtHeight);
}

#endif /* SP_DRAW_RULES */
