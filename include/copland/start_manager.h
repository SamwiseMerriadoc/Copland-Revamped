/*
 * start_manager.h: the Start library (source/copland/system/start_library.c): Copland D11E4's Start Manager
 * calls, which D11E4 leaves as debugger stubs.
 *
 * Which value chooses the start-up disk (Copland's own disks):
 *   Power Mac 7500            Open Firmware's "boot-device", read by the word "BootMacOS" of its "nvramrc". The
 *                             choice is made only when the machine's variables are as Copland sets them up.
 *   Beige G3                  the words that start Copland name SCSI ID 0 themselves: no choice in B4
 *   Power Mac 7100            parameter RAM picks whose boot loader is taken, and that loader's own "boot-device"
 *                             (SCSI ID 0) picks the system: no choice between Copland disks here.
 *
 * Where the values are kept (parameter RAM; read from the 68K code of the 7500 and Beige G3 ROMs):
 *   default startup device  0x78..0x7B   four bytes, see StartDevice
 *   default OS              0x77         (0x76 holds the ROM's own flags and is never written)
 *   startup disk timeout    0x01         low five bits
 *
 * On the 7500 a choice is the record 0000 FF(DF-n) for the disk with SCSI ID n. SetDefaultStartup then
 * writes "boot-device" first and the parameter RAM second; GetDefaultStartup gives the record of the disk that
 * "boot-device" names.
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
    kStartBadAreaErr = -99,  /* a signature or checksum is wrong; nothing was written */
    kStartNoOpenFirmwareErr = -102, /* internal: no choice through a partition (7100, G3) */
    kStartNotHereErr = -101, /* "not possible here": the machine's firmware is not as Copland sets it up; nothing
                              * was written */
    kStartNoDiskErr = -35,   /* no attached disk, or more than one, has that number; nothing was written */
    kStartFullErr = -34,     /* no room for the value in Open Firmware's variables; nothing was written */
    kStartNoMemoryErr = -108,
    kStartParamErr = -50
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

/* The disks on the SCSI buses, from the Name Registry. */
typedef struct {
    uint8_t bus, target, unit;
    uint8_t booted;  /* 1: the system was started from it */
    char path[96];   /* Open Firmware's name, "/bandit/gc/mesh/sd@1"; empty: it cannot be chosen */
    uint8_t startable; /* 1: a system can be started from it (start_disk_info.h) */
    uint8_t known;     /* 1: the disk was read; 0: nothing is known of what is on it */
    char name[28];     /* its volume's name as found when the disk was attached; empty: not known */
} StartDisk;

/* Fills up to max records and returns their number (0 also when the registry cannot be read). */
int StartListDisks(StartDisk *disks, int max);

/* kStartNoErr: SetDefaultStartup can choose a disk on this machine. Anything else: a panel greys the choice
 * (kStartNotHereErr: the 7100, the Beige G3, or a machine whose Open Firmware variables Copland has not set up). */
StartStatusCode StartCanChoose(void);

#endif
