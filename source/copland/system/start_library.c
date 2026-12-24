/*
 * start_library.c: the Start library of Copland D11E4 (Mac OS Folder:System Libraries:Start), which
 * InterfaceLib re-exports. D11E4's six Get and Set calls only stop in the debugger; here they read and write
 * the parameter RAM through Copland's NVRAM family, where the Toolbox ROM keeps the same values. The video
 * calls do nothing, as D11E4's do.
 *
 * A wrong write can keep a real Mac from starting, so every write is: read, check, change only the bytes that
 * differ, read back, compare, and put the old bytes back if they differ. One case cannot be handled here:
 * when the server's own read-back of a parameter RAM write differed, the call was seen not to return
 * (documentation/failures/F-51_beige-g3-settings-memory.md).
 *
 * Only the NVRAM server's commands 2 (read) and 3 (write) are used, the ones D11E4 itself uses. A call with
 * any other command that reads never returns (seen with command 8 on the emulated 7500 and Beige G3), so Open
 * Firmware's variables are not offered here.
 */
#include "start_manager.h"

/* NVRAM library: commands 2 and 3 read and write the parameter RAM through the server's copy. */
extern int32_t NVRAMAccessSync(uint32_t offset, void *buffer, uint32_t count, uint32_t command);

enum { kReadPRAM = 2, kWritePRAM = 3 };
enum { kXPRAMTimeout = 0x01, kXPRAMSignature = 0x0C, kXPRAMOSType = 0x77, kXPRAMStartup = 0x78 };

static StartStatusCode gStatus;

static void copy_bytes(uint8_t *to, const uint8_t *from, uint32_t count)
{
    while (count--)
        *to++ = *from++;
}

static int same_bytes(const uint8_t *a, const uint8_t *b, uint32_t count)
{
    while (count--)
        if (*a++ != *b++)
            return 0;
    return 1;
}

StartStatusCode StartStatus(void)
{
    return gStatus;
}

/* ---- parameter RAM --------------------------------------------------------------------------------- */
static StartStatusCode pram_read(uint32_t offset, uint8_t *bytes, uint32_t count)
{
    return NVRAMAccessSync(offset, bytes, count, kReadPRAM);
}

/* Up to 4 bytes. Only the span that differs is written. */
static StartStatusCode pram_write(uint32_t offset, const uint8_t *value, uint32_t count)
{
    uint8_t old[4], now[4], wanted[4], signature[4];
    uint32_t first = 0, end = count;
    StartStatusCode err = pram_read(kXPRAMSignature, signature, 4);
    if (err)
        return err;
    if (!same_bytes(signature, (const uint8_t *)"NuMc", 4))
        return kStartBadAreaErr;
    err = pram_read(offset, old, count);
    if (err)
        return err;
    while (first < end && old[first] == value[first])
        first++;
    while (end > first && old[end - 1] == value[end - 1])
        end--;
    if (first == end)
        return kStartNoErr;
    copy_bytes(wanted, value, count);
    err = NVRAMAccessSync(offset + first, wanted + first, end - first, kWritePRAM);
    if (!err)
        err = pram_read(offset, now, count);
    if (!err && same_bytes(now, value, count))
        return kStartNoErr;
    NVRAMAccessSync(offset + first, old + first, end - first, kWritePRAM);
    if (pram_read(offset, now, count) || !same_bytes(now, old, count))
        return kStartDamagedErr;
    return kStartRestoredErr;
}

static void pram_get(uint32_t offset, uint8_t *bytes, uint32_t count)
{
    uint8_t read[4] = {0, 0, 0, 0};
    gStatus = pram_read(offset, read, count);
    if (gStatus)
        read[0] = read[1] = read[2] = read[3] = 0;
    copy_bytes(bytes, read, count);
}

void GetDefaultStartup(StartDevice *device)
{
    pram_get(kXPRAMStartup, device->byte, 4);
}

void SetDefaultStartup(const StartDevice *device)
{
    gStatus = pram_write(kXPRAMStartup, device->byte, 4);
}

void GetOSDefault(StartOS *os)
{
    os->reserved = 0;
    pram_get(kXPRAMOSType, &os->osType, 1);
}

void SetOSDefault(const StartOS *os)
{
    gStatus = pram_write(kXPRAMOSType, &os->osType, 1);
}

void GetTimeout(int16_t *count)
{
    uint8_t byte;
    pram_get(kXPRAMTimeout, &byte, 1);
    *count = byte & 31;
}

/* As the ROM's _InternalWait does (7500 ROM, file offset 0x2868): only the low byte of the count is looked at
 * (256 is 0, -1 is 255), more than 31 becomes 31, and the upper three bits of the stored byte stay. */
void SetTimeout(int16_t count)
{
    uint8_t byte, wanted = (uint8_t)count;
    if (wanted > 31)
        wanted = 31;
    gStatus = pram_read(kXPRAMTimeout, &byte, 1);
    if (gStatus)
        return;
    wanted = (uint8_t)((byte & 0xE0) | wanted);
    gStatus = pram_write(kXPRAMTimeout, &wanted, 1);
}

void GetVideoDefault(StartVideo *video)
{
    (void)video;
}

void SetVideoDefault(const StartVideo *video)
{
    (void)video;
}
