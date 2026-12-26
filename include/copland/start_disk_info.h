/*
 * start_disk_info.h: what "BSDiskRest" finds on a fixed SCSI disk and publishes as a property of the disk's
 * Name Registry entry, and what the Start library reads from it.
 *
 * Read from the disk once, when Block Storage takes it (a later change shows after the next start). The
 * property of an earlier attach is removed first. It is there only for a disk that was read: a disk without it
 * is one of which nothing is known (another block size, a failed read, removable, not SCSI).
 *
 * "startable" is what Copland's route on a Power Mac 7500 needs, as far as the partition map and the volume's
 * directory block tell:
 *   - BootMacOS (the Open Firmware words, tests/fixtures/ofpt/ofpt_4177.txt) starts only from a disk whose map
 *     has an "Apple_MacOSPrep" partition with status bit 0x08;
 *   - the script in that partition ("2ldr") takes only an "Apple_HFS" partition with status bits 0x37, and
 *     looks for the boot loader in the folder that word 5 of the directory block's Finder information names.
 * Whether the loader file is really in that folder is not looked at.
 */
#ifndef COPLAND_START_DISK_INFO_H
#define COPLAND_START_DISK_INFO_H

#include <stdint.h>

#define START_DISK_PROPERTY "CRStartInfo"

enum { kStartDiskVersion = 1, kStartDiskNameMax = 27 };

typedef struct {
    uint8_t version;                     /* kStartDiskVersion */
    uint8_t startable;                   /* 1 or 0 */
    uint8_t name[1 + kStartDiskNameMax]; /* the volume's name, a Pascal string */
    uint8_t unused[2];
} StartDiskInfo;

#endif
