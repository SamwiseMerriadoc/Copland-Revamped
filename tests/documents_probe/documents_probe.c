/*
 * "Documents Probe": opens the system's file dialog and waits. A screenshot shows the folder it starts in
 * (goldenpatch op navigation_documents_folder). Cancel or Open ends it. Not part of any image.
 */
#include <stdint.h>

extern void InitGraf(void *thePortField);
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *resumeProc);
extern void InitCursor(void);
/* StandardFileReply is 82 bytes; only the dialog matters here */
extern void StandardGetFile(void *fileFilter, int16_t numTypes, const uint32_t *typeList, void *reply);

static uint32_t g_qd[52], g_reply[32];

void DocumentsProbeMain(void)
{
    InitGraf((uint8_t *)g_qd + 202);
    InitFonts();
    InitWindows();
    InitMenus();
    TEInit();
    InitDialogs(0);
    InitCursor();
    StandardGetFile(0, -1, 0, g_reply);
}
