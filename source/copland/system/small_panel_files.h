/* ---------------------------------------------------------------------------------------------------
 * small_panel_files.h: reading folders, for the panels that list files. Included after panel_kit.h (with
 * PANEL_KIT_TOOLBOX).
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_SMALL_PANEL_FILES_H
#define COPLAND_SMALL_PANEL_FILES_H

#include <stddef.h>

/* CInfoPBRec (Files.h): the file view (HFileInfo), 108 bytes. For a folder, ioDirID is its own ID and the
 * attribute bit 0x10 is set. fdRest begins with the Finder flags, for a folder too. */
typedef struct PACK68K {
    void *qLink;
    int16_t qType, ioTrap;
    void *ioCmdAddr, *ioCompletion;
    int16_t ioResult;
    uint8_t *ioNamePtr;
    int16_t ioVRefNum, ioFRefNum;
    int8_t ioFVersNum, filler1;
    int16_t ioFDirIndex;
    int8_t ioFlAttrib, ioACUser;
    uint32_t fdType, fdCreator;
    uint8_t fdRest[8];
    int32_t ioDirID;
    uint16_t ioFlStBlk;
    int32_t ioFlLgLen, ioFlPyLen;
    uint16_t ioFlRStBlk;
    int32_t ioFlRLgLen, ioFlRPyLen;
    uint32_t ioFlCrDat, ioFlMdDat, ioFlBkDat;
    uint8_t ioFlXFndrInfo[16];
    int32_t ioFlParID, ioFlClpSiz;
} CInfoPB;
extern OSErr PBGetCatInfoSync(CInfoPB *pb);

_Static_assert(sizeof(CInfoPB) == 108, "CInfoPBRec");
_Static_assert(offsetof(CInfoPB, ioDirID) == 48, "ioDirID");

enum { kDirAttribute = 0x10, kFinderAlias = 0x8000, kFinderInvisible = 0x4000 };

static void clear_pb(CInfoPB *pb)
{
    uint8_t *p = (uint8_t *)pb;
    for (size_t i = 0; i < sizeof *pb; i++)
        p[i] = 0;
}

/* The ID of the folder `name` in the folder `parent`, or 0. */
static int32_t folder_in(int16_t vref, int32_t parent, const uint8_t *name)
{
    CInfoPB pb;
    uint8_t copy[32];
    for (int i = 0; i <= name[0]; i++)
        copy[i] = name[i];
    clear_pb(&pb);
    pb.ioNamePtr = copy;
    pb.ioVRefNum = vref;
    pb.ioDirID = parent;
    if (PBGetCatInfoSync(&pb) != noErr || !(pb.ioFlAttrib & kDirAttribute))
        return 0;
    return pb.ioDirID;
}

/* Item `index` (from 1) of a folder; 0 past the last. name: 64 bytes. */
static int folder_item(int16_t vref, int32_t folder, int index, CInfoPB *pb, uint8_t *name)
{
    clear_pb(pb);
    name[0] = 0;
    pb->ioNamePtr = name;
    pb->ioVRefNum = vref;
    pb->ioFDirIndex = (int16_t)index;
    pb->ioDirID = folder; /* the call overwrites it */
    return PBGetCatInfoSync(pb) == noErr;
}

static int finder_flags(const CInfoPB *pb)
{
    return (pb->fdRest[0] << 8) | pb->fdRest[1];
}

#endif /* COPLAND_SMALL_PANEL_FILES_H */
