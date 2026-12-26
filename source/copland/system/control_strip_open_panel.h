/* ---------------------------------------------------------------------------------------------------
 * control_strip_open_panel.h: what a click on "Monitor Depth" does -- open the control panel "Sounds &
 * Monitors", or bring it to the front if it runs. A missing panel or a failed call does nothing: no
 * alert. Nothing here waits.
 *
 * The includer declares FSSpec, OSErr, noErr and FSMakeFSSpec before (the module: control_strip_mac.h;
 * the host test: its own stand-ins) and finds the folder "Control Panels".
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_CONTROL_STRIP_OPEN_PANEL_H
#define COPLAND_CONTROL_STRIP_OPEN_PANEL_H

#include <stdint.h>

typedef struct {
    uint32_t hi, lo;
} CsProcess; /* ProcessSerialNumber */

typedef struct {
    uint32_t length;
    uint8_t *name;
    uint32_t number[2], type, signature, rest[9]; /* 60 bytes on the PowerPC */
} CsProcessInfo;

/* LaunchParamBlockRec (Processes.h); all members lie at their natural places */
typedef struct {
    uint32_t reserved1;
    uint16_t reserved2, launchBlockID;
    uint32_t launchEPBLength;
    uint16_t launchFileFlags, launchControlFlags;
    FSSpec *launchAppSpec;
    CsProcess launchProcessSN;
    uint32_t launchPreferredSize, launchMinimumSize, launchAvailableSize;
    void *launchAppParameters;
} CsLaunchBlock;

extern OSErr GetNextProcess(CsProcess *psn);
extern OSErr GetProcessInformation(const CsProcess *psn, CsProcessInfo *info);
extern OSErr SetFrontProcess(const CsProcess *psn);
extern OSErr LaunchApplication(CsLaunchBlock *launchParams);

enum {
    kCsExtendedBlock = 0x4C43, /* 'LC' */
    kCsLaunchContinue = 0x4000,
    kCsLaunchNoFileFlags = 0x0800,
    kCsPanelCreator = 0x534D6F6E, /* 'SMon': the panel, and its start-up program of type 'appe' */
    kCsProgramType = 0x4150504C   /* 'APPL' */
};

#define CS_PANELS_FOLDER_NAME "\x0E" "Control Panels"
#define CS_MONITORS_PANEL_NAME "\x11" "Sounds & Monitors"

/* 1 if the panel runs; *psn is it. */
static inline int cs_panel_runs(CsProcess *psn)
{
    static CsProcessInfo info;
    psn->hi = psn->lo = 0; /* kNoProcess: from the first */
    for (int i = 0; i < 256 && GetNextProcess(psn) == noErr; i++) {
        info.length = 60;
        info.name = 0;
        info.type = info.signature = 0;
        info.rest[8] = 0; /* processAppSpec: none wanted */
        if (GetProcessInformation(psn, &info) == noErr && info.signature == kCsPanelCreator &&
            info.type == kCsProgramType)
            return 1;
    }
    return 0;
}

/* `panels`: the folder "Control Panels" on volume `vref`, or 0 without one. */
static inline void cs_open_monitors(int16_t vref, int32_t panels)
{
    static CsLaunchBlock block;
    static FSSpec spec;
    CsProcess psn;
    if (cs_panel_runs(&psn)) {
        (void)SetFrontProcess(&psn);
        return;
    }
    if (!panels || FSMakeFSSpec(vref, panels, (const uint8_t *)CS_MONITORS_PANEL_NAME, &spec) != noErr)
        return;
    block.launchBlockID = kCsExtendedBlock;
    block.launchEPBLength = 32;
    block.launchControlFlags = kCsLaunchContinue | kCsLaunchNoFileFlags;
    block.launchAppSpec = &spec;
    if (LaunchApplication(&block) == noErr) /* the strip is never in front: bring the panel there */
        (void)SetFrontProcess(&block.launchProcessSN);
}

#endif /* COPLAND_CONTROL_STRIP_OPEN_PANEL_H */
