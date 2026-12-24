/*
 * start_manager.h: the Start library (source/copland/system/start_library.c): Copland D11E4's Start Manager
 * calls, which D11E4 leaves as debugger stubs.
 *
 * Where the values are kept (parameter RAM; read from the 68K code of the 7500 and Beige G3 ROMs):
 *   default startup device  0x78..0x7B   four bytes, see StartDevice
 *   default OS              0x77         (0x76 holds the ROM's own flags and is never written)
 *   startup disk timeout    0x01         low five bits
 *
 * StartDevice, as the 7500 ROM reads it (ROM file offsets 0x1f92..0x2304; read, not yet seen at a start):
 * bytes 2..3 are a big-endian driver reference number. Negative: a driver, -33 - ID for a SCSI disk in the
 * classic scheme. Positive: slot (byte 2) and sResource (byte 3), which the Slot Manager turns into a driver
 * reference number. A drive with that number is started from; if its driver answers DriverGestalt 'boot' the
 * four bytes must equal the answer, else on a second pass the number alone is enough. No such drive: another
 * disk is started from. 00000000 names none.
 *
 * Timeout: seconds the ROM waits for the chosen disk (ROM 0x20f6..0x219c); 0 means 25; when bit 7 of the same
 * byte is set it does not wait. GetTimeout and SetTimeout see and change only the low five bits (0..31).
 */
#ifndef COPLAND_START_MANAGER_H
#define COPLAND_START_MANAGER_H

#include <stdint.h>

typedef int32_t StartStatusCode;

enum {
    kStartNoErr = 0,
    kStartRestoredErr = -87, /* the write did not read back; the old bytes are back */
    kStartDamagedErr = -88,  /* the write did not read back and restoring failed as well */
    kStartBadAreaErr = -99   /* the parameter RAM's signature "NuMc" is not there; nothing was written */
};
/* Any other value of StartStatus() is the NVRAM server's own (-19, -20, -50, ...); -88 is also what the
 * NVRAM library returns when it finds no server. */

/* The records of Start.h (two-byte aligned there; bytes only, so no packing is needed). */
typedef struct {
    uint8_t byte[4];
} StartDevice; /* DefStartRec */
typedef struct {
    uint8_t reserved, osType;
} StartOS; /* DefOSRec */
typedef struct {
    uint8_t slot, resource;
} StartVideo; /* DefVideoRec */

/* Apple's calls. They return nothing, as in Start.h; StartStatus() tells how the last one went. */
void GetDefaultStartup(StartDevice *device);
void SetDefaultStartup(const StartDevice *device);
void GetOSDefault(StartOS *os);
void SetOSDefault(const StartOS *os);
void GetTimeout(int16_t *count);
void SetTimeout(int16_t count);
void GetVideoDefault(StartVideo *video);
void SetVideoDefault(const StartVideo *video);

/* The project's addition. StartStatus() tells how the last Apple call above went. It is one word for each
 * connection to the library (all tasks of a program share it), so it means something only directly after the
 * call, asked by the same task. */
StartStatusCode StartStatus(void);

#endif
