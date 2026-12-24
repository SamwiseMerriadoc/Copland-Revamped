/*
 * points.h -- the Toolbox calls that take a Point by value, for our compiler. Include after Apple's
 * Windows.h and Controls.h.
 *
 * Apple's code takes a Point as one register holding both halves; our compiler would pass its address,
 * and nothing would warn. So these calls are declared here with the point as a 32-bit number
 * (SDK_POINT(p)), and Apple's own names are made unusable in code that includes this file.
 */
#ifndef SDK_POINTS_H
#define SDK_POINTS_H

#include <Controls.h>
#include <Windows.h>

#define SDK_POINT(p) ((UInt32)(UInt16)(p).v << 16 | (UInt32)(UInt16)(p).h)

extern short SDK_FindWindow(UInt32 point, WindowRef *window) __asm__("FindWindow");
extern void SDK_DragWindow(WindowRef window, UInt32 point, const Rect *bounds) __asm__("DragWindow");
extern Boolean SDK_TrackGoAway(WindowRef window, UInt32 point) __asm__("TrackGoAway");
extern short SDK_FindControl(UInt32 point, WindowRef window, ControlRef *control) __asm__("FindControl");
extern short SDK_TrackControl(ControlRef control, UInt32 point, void *action) __asm__("TrackControl");

#pragma GCC poison FindWindow DragWindow TrackGoAway FindControl TrackControl

#endif /* SDK_POINTS_H */
