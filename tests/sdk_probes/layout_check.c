/*
 * layout_check.c -- the developer kit's check of structure layouts from Apple's headers as GCC reads them
 * (compile only, for the PowerPC; "make sdk-layout-check", when the headers are installed).
 *
 * The sizes and offsets are those of the Macintosh ABI as Inside Macintosh gives them; they do not come
 * from our compiler, so a layout that the compatibility header or the header tool gets wrong stops the build.
 */
#include <AEDataModel.h>
#include <CMApplication.h>
#include <Controls.h>
#include <Dialogs.h>
#include <Events.h>
#include <Files.h>
#include <OpenTptAppleTalk.h>
#include <PCCardTuples.h>
#include <Processes.h>
#include <Quickdraw.h>
#include <Types.h>
#include <Windows.h>
#include <stddef.h>

#define SIZE(type, n) typedef char size_of_##type[sizeof(type) == (n) ? 1 : -1]
#define AT(type, field, n) typedef char offset_of_##type##_##field[offsetof(type, field) == (n) ? 1 : -1]

SIZE(Point, 4);
SIZE(Rect, 8);
SIZE(Str255, 256);
SIZE(Str63, 64);
SIZE(RGBColor, 6);
SIZE(Pattern, 8);
SIZE(BitMap, 14);
AT(BitMap, rowBytes, 4);
AT(BitMap, bounds, 6);
SIZE(PixMap, 50);
SIZE(GrafPort, 108);
SIZE(CGrafPort, 108);
SIZE(Cursor, 68);
SIZE(EventRecord, 16);
AT(EventRecord, message, 2);
AT(EventRecord, when, 6);
AT(EventRecord, where, 10);
AT(EventRecord, modifiers, 14);
SIZE(FSSpec, 70);
AT(FSSpec, parID, 2);
AT(FSSpec, name, 6);
SIZE(FInfo, 16);
SIZE(FXInfo, 16);
SIZE(DInfo, 16);
SIZE(CInfoPBRec, 108);
SIZE(HFileInfo, 108);
SIZE(WindowRecord, 156);
SIZE(DialogRecord, 170);
SIZE(ControlRecord, 296);
SIZE(AEDesc, 8);
AT(AEDesc, dataHandle, 4);
SIZE(ProcessSerialNumber, 8);
SIZE(ProcessInfoRec, 60);

/* The structures that the header tool pads (sdk/apple/odd_structures.txt). */
typedef struct CMMultichannel5Color Multi5;
typedef struct CMMultichannel7Color Multi7;
typedef struct NBPEntity Entity;
typedef struct LinkTargetTuple LinkTarget;
typedef struct Level1VersionTuple Level1;
typedef struct SoftwareInterleaveTuple Interleave;
SIZE(Multi5, 6);
SIZE(Multi7, 8);
SIZE(Entity, 100);
SIZE(LinkTarget, 4);
SIZE(Level1, 4);
SIZE(Interleave, 2);
