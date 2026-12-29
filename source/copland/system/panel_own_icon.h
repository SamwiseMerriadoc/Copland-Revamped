/* ---------------------------------------------------------------------------------------------------
 * The custom icon of a control panel in its own window (B4 batch 21). The header picture of a panel is a drawing
 * made of colour indexes compiled into the program (draw_art). When the panel's own resource fork carries the
 * custom icon of the file, the six icon resources 'ICN#' 'icl4' 'icl8' 'ics#' 'ics4' 'ics8' of ID -16455
 * (goldenpatch panel_icons_install writes them from tools/host/goldenpatch/contributed_icons), the panel draws
 * that icon, 32 x 32, in place of the drawing; without it the drawing stays. So the pixels live in one place,
 * the picture file, and a disk without the icons shows what it always showed.
 *
 * Included, after panel_kit.h with PANEL_KIT_DRAW, by the panels that ask for it (small_panel_program.h with
 * SP_OWN_ICON; extensions_manager.c). poi_load() once at the start of the program, while the program's own
 * file is still the current resource file; poi_plot(left, top) draws the 32 x 32 icon and says whether it did.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_PANEL_OWN_ICON_H
#define COPLAND_PANEL_OWN_ICON_H

extern Handle Get1Resource(uint32_t type, int16_t id);
extern int32_t GetHandleSize(Handle h);
extern OSErr NewIconSuite(Handle *suite);
extern OSErr AddIconToSuite(Handle iconData, Handle suite, uint32_t type);
extern OSErr PlotIconSuite(const Rect *r, int16_t align, int16_t transform, Handle suite);
extern OSErr DisposeIconSuite(Handle suite, Boolean disposeData);

enum { kPoiIconID = -16455 };

static Handle g_poi_suite; /* 0: no custom icon, draw the compiled drawing */

/* Resource `type` of this program's own fork (Get1Resource), if it is `bytes` long. */
static Handle poi_icon(uint32_t type, int32_t bytes)
{
    Handle h = Get1Resource(type, kPoiIconID);
    return h && *h && GetHandleSize(h) == bytes ? h : 0;
}

/* The suite of this program's icon: 'ICN#' (picture and mask) is required, the colour ones are not. */
static void poi_load(void)
{
    Handle mono = poi_icon(FOURCC('I', 'C', 'N', '#'), 256), suite = 0, four, eight;
    OSErr err;

    if (!mono || NewIconSuite(&suite) != noErr || !suite)
        return;
    err = AddIconToSuite(mono, suite, FOURCC('I', 'C', 'N', '#'));
    four = poi_icon(FOURCC('i', 'c', 'l', '4'), 512);
    if (err == noErr && four)
        err = AddIconToSuite(four, suite, FOURCC('i', 'c', 'l', '4'));
    eight = poi_icon(FOURCC('i', 'c', 'l', '8'), 1024);
    if (err == noErr && eight)
        err = AddIconToSuite(eight, suite, FOURCC('i', 'c', 'l', '8'));
    if (err != noErr) {
        (void)DisposeIconSuite(suite, 0);
        return;
    }
    g_poi_suite = suite;
}

/* The icon at (left, top), 32 x 32, in the window's port; 1 if it was drawn. */
static int poi_plot(int left, int top)
{
    static const RGBColor black = {0, 0, 0}, white = {0xFFFF, 0xFFFF, 0xFFFF};
    Rect r = {(int16_t)top, (int16_t)left, (int16_t)(top + 32), (int16_t)(left + 32)};
    OSErr err;

    if (!g_poi_suite)
        return 0;
    RGBForeColor(&black); /* other colours would colourise the icon */
    RGBBackColor(&white);
    err = PlotIconSuite(&r, 0 /* kAlignNone */, 0 /* kTransformNone */, g_poi_suite);
    RGBForeColor(&g_fore);
    RGBBackColor(&g_back);
    return err == noErr;
}

#endif /* COPLAND_PANEL_OWN_ICON_H */
