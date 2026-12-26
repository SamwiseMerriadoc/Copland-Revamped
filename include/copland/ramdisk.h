/*
 * ramdisk.h: the RAM disk. Shared by the library "RAMDisk", the Block Storage plug-in "BSRAMDisk", the start-up
 * program and the host tests. Plain C99, no Toolbox types.
 *
 * A RAM disk is one Block Storage Store whose blocks are in wired memory, holding a plain HFS volume without a
 * partition map (as on a floppy), so the File Manager mounts it. What is on it is lost when the computer is
 * restarted or shut down.
 */
#ifndef COPLAND_RAMDISK_H
#define COPLAND_RAMDISK_H

#include <stdint.h>

/* The device node: an entry of this name under "Devices:device-tree" with these properties (uint32_t). */
#define RD_NODE_NAME "BSRAMDisk"
#define RD_PROP_MB "RAMDisk,mb"       /* size in megabytes */
#define RD_PROP_STAMP "RAMDisk,stamp" /* creation date of the volume (seconds since 1904) */
#define RD_PROP_STATE "RAMDisk,state" /* written by the plug-in: RD_STATE_READY or the error (never 0 or 1) */

enum {
    RD_VOLUME_NAME_LEN = 8,
    RD_MAX_MB = 64,
    RD_STATE_PUBLISHED = 0, /* node there, plug-in has not said anything yet */
    RD_STATE_READY = 1
};
#define RD_VOLUME_NAME "RAM Disk" /* visible text */

/*
 * The library runs inside the program that calls it, and a program may not announce a device: D11E4's
 * DeviceNotification and DriverFamilyMatching do that work in the caller and take memory from the resident
 * pool, which only privileged code has. So the node is made and announced by the small family server
 * "RAMDiskServer" (ramdisk_server.c), started with the computer. It makes a registry entry of its own name
 * whose property "call-me" is the object to send an RDRequest to; the reply's status is the result.
 */
#define RD_SERVER_NODE "RAMDiskServer"
#define RD_SERVER_PROPERTY "call-me"

enum {
    kRDMessageType = 2, /* kernel message type of a request */
    kRDSelCreate = 1,
    kRDSelDelete = 2
};

typedef struct {
    uint32_t selector;
    uint32_t sizeMB; /* create only */
    uint32_t stamp;  /* create only: the volume's creation date */
} RDRequest;

/* Result codes of the library (classic Mac OS values). */
enum {
    kRDNoErr = 0,
    kRDFileNotFound = -43, /* no RAM disk */
    kRDBusy = -47,         /* its volume is mounted, or it could not be removed */
    kRDExists = -48,       /* there is one already */
    kRDParamErr = -50,
    kRDUnimp = -4
};

typedef struct {
    uint32_t maxMB;   /* the largest size this computer may have; 0: none */
    uint32_t sizeMB;  /* of the RAM disk that exists, else 0 */
    uint32_t present; /* 1 if there is one */
    int32_t state;    /* RD_STATE_..., or the plug-in's error */
} RDInfo;

/* The largest RAM disk for a computer with this much physical memory: a quarter of it, at most 64 MB, whole
 * megabytes; 0 below 4 MB. */
static inline uint32_t rd_max_mb(uint32_t physicalBytes)
{
    uint32_t mb = (physicalBytes >> 20) / 4u;
    return mb > RD_MAX_MB ? (uint32_t)RD_MAX_MB : mb;
}

/* The library "RAMDisk" (System Libraries). */
int32_t RDGetInfo(RDInfo *info);
int32_t RDCreate(uint32_t sizeMB);
int32_t RDDelete(void);

#endif /* COPLAND_RAMDISK_H */
