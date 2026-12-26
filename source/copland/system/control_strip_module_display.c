/* ---------------------------------------------------------------------------------------------------
 * "Monitor Depth", a module of the Control Strip: a small screen. A click opens "Sounds & Monitors", where
 * the depth is set, or brings it to the front (control_strip_open_panel.h). The module does not set the
 * depth itself: SetDepth redraws the menu bar and the windows in the calling program (Display Manager,
 * DM_RedrawAll), and the program that calls the modules is background-only and has no menus to redraw.
 * Our own picture.
 * --------------------------------------------------------------------------------------------------- */
#include "control_strip_mac.h"
#include "control_strip_module_common.h"
#include "control_strip_open_panel.h"

enum { kModuleWide = 30 };

static void draw(const Rect *r)
{
    int top = r->top + 3, left = r->left + 5;
    cs_paint(r->top + 1, r->left, r->bottom - 1, r->right, 0xDD);
    cs_paint(top, left, top + 13, left + 20, 0); /* the screen's frame */
    cs_paint(top + 2, left + 2, top + 11, left + 18, 0xFF);
    for (int i = 0; i < 4; i++) /* four steps of gray */
        cs_paint(top + 3, left + 3 + 4 * i, top + 10, left + 6 + 4 * i, 0x20 + 0x48 * i);
    cs_paint(top + 13, left + 7, top + 15, left + 13, 0); /* its foot */
}

static void click(void)
{
    int16_t vref = 0;
    int32_t system = 0, panels = 0;
    if (FindFolder(kOnSystemDisk, kCsSystemFolder, 0, &vref, &system) == noErr)
        panels = folder_in(vref, system, (const uint8_t *)CS_PANELS_FOLDER_NAME);
    cs_open_monitors(vref, panels);
}

long ControlStripModule(long message, long params, Rect *statusRect, void *statusPort)
{
    (void)params;
    (void)statusPort;
    switch (message) {
    case sdevInitModule:
        return 1;
    case sdevFeatures:
        return 1L << sdevWantMouseClicks;
    case sdevGetDisplayWidth:
        return kModuleWide;
    case sdevDrawStatus:
        draw(statusRect);
        return 0;
    case sdevMouseClick:
        click();
        return 0;
    default:
        return 0;
    }
}
