/* ---------------------------------------------------------------------------------------------------
 * control_strip_module_common.h: what the project's two modules share: black and
 * gray painting. Included once per module, after control_strip_mac.h.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_CONTROL_STRIP_MODULE_COMMON_H
#define COPLAND_CONTROL_STRIP_MODULE_COMMON_H

#include "control_strip_module.h"

static void cs_paint(int top, int left, int bottom, int right, int level)
{
    RGBColor c = {(uint16_t)(level * 257), (uint16_t)(level * 257), (uint16_t)(level * 257)};
    Rect r = {(int16_t)top, (int16_t)left, (int16_t)bottom, (int16_t)right};
    RGBForeColor(&c);
    PaintRect(&r);
}

#endif /* COPLAND_CONTROL_STRIP_MODULE_COMMON_H */
