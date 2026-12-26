/* ---------------------------------------------------------------------------------------------------
 * control_strip_module.h: what a module of the strip is called with. The messages, the feature bits and
 * the result bits are the values of D11E4's ControlStrip.h. A module of the project is a file of type
 * 'sdev' whose data fork is a PEF exporting
 *     long ControlStripModule(long message, long params, Rect *statusRect, void *statusPort);
 * params: what the module returned for sdevInitModule (a negative result: the module is left out). That
 * reading of params is the project's; Apple's text for the 68K modules is not in the workspace.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_CONTROL_STRIP_MODULE_H
#define COPLAND_CONTROL_STRIP_MODULE_H

enum {
    sdevInitModule = 0,
    sdevCloseModule = 1,
    sdevFeatures = 2,
    sdevGetDisplayWidth = 3,
    sdevPeriodicTickle = 4,
    sdevDrawStatus = 5,
    sdevMouseClick = 6,
    sdevSaveSettings = 7,
    sdevShowBalloonHelp = 8
};
enum { sdevWantMouseClicks = 0, sdevDontAutoTrack = 1 };
enum { sdevResizeDisplay = 0, sdevNeedToSave = 1, sdevCloseNow = 3 };

/* long (long, long, Rect *, GrafPtr), Pascal stack based: the 68K entry and, through a routine
 * descriptor, ours. */
#define CS_MODULE_PROCINFO 0x3FF0u

#endif /* COPLAND_CONTROL_STRIP_MODULE_H */
