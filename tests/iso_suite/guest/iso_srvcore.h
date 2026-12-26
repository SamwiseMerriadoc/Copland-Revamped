/*
 * iso_srvcore.h — the parts of ISO-7 (requests the servers must refuse) that need no emulator: the request
 * messages as the client libraries build them, the case table and the judgement of one case. Standard C99
 * only; compiled into the guest runner and into the host tests (MSVC included). Messages are written byte by
 * byte, big-endian, so the host sees the guest's layout.
 *
 * The NVRAMServer and DeviceManagerServer cases are all reads or notifications that a server without the
 * check carries out without writing to PRAM, NVRAM or a driver: none changes a stored setting.
 * NotificationServer and FrameBufferServer (F-73): the message type is the selector. Layouts from
 * NotificationBundle and FrameBuffer.
 *
 * Message layouts read from the D11E4 client libraries (FileManager: DefineFSReq, FSObjectRefResolve,
 * FSPathnameResolve, FSObjectLocate, FSObjectIterate; BlockStorage; InputDevices; ProcessesPreemptive;
 * NameRegistryLib; EPPC; ADB; SimpleSerialClient; SCSI, SCSIService, SCSICompat, SCSIKernel).
 */
#ifndef ISO_SRVCORE_H
#define ISO_SRVCORE_H

#include <stdint.h>

#include "iso_core.h"

/* FSDispatch: the message type of a client request and the selectors used */
#define ISO_FS_TYPE      0x00800000u
#define ISO_FS_RESOLVE   0x03064212u   /* FSObjectRefResolve: reply 8 bytes at +0x14 */
#define ISO_FS_LOCATE    0x0306420Eu   /* FSObjectLocate: reply 8 bytes at +0x14 */
#define ISO_FS_ITERATE   0x05074101u   /* FSObjectIterate, sent to the iterator: reply 4 bytes at +0x14 */
#define ISO_FS_ITERATOR_FLAGS 2u       /* the server wants one of the bits 0x1E; bit 0 alone is refused */
#define ISO_FS_TRAILER   0x1Cu         /* bytes of the trailer whose offset is the u16 at +6 */
#define ISO_FS_REPLY     0x14u
#define ISO_FS_RESOLVE_SIZE 0x38u
#define ISO_FS_ITERATE_SIZE 0x58u

/* the file ISO-7 makes in the root of the boot volume, and the pathname that names it */
#define ISO_SRV_NAME     "ISO Scratch"
#define ISO_SRV_NAMELEN  11u
#define ISO_FS_LOCATE_PATH   0x4Cu     /* pathway entries, 0x20 bytes each; here two */
#define ISO_FS_LOCATE_NAMES  0x8Cu     /* the name bytes the entries point into */
#define ISO_FS_LOCATE_SIZE   (ISO_FS_LOCATE_NAMES + ISO_SRV_NAMELEN)

/* statuses the repaired servers give */
#define ISO_ST_FS_BADFIELD 0xF5000002u   /* FSDispatch: trailer outside the message */
#define ISO_ST_FS_PARAM    0xF500FFCEu   /* FSDispatch: array outside the message, or count times size too big */
#define ISO_ST_BS_MESSAGE  0x64F00001u   /* BlockStorage kBSErrBadMessage */
#define ISO_ST_PARAMERR    0xFFFFFFCEu   /* InputDevicesServer, NVRAMServer, DeviceManagerServer, SoundFamily: paramErr */

/* NVRAMServer: the message type is the command; 2 reads the server's copy of PRAM, 4 is a queued raw read */
#define ISO_NV_COPY_READ  2u
#define ISO_NV_RAW_READ   4u
#define ISO_NV_SIZE       20u      /* what the NVRAM library sends */
/* DeviceManagerServer, admin object: a notification (type 0) and the device data request */
#define ISO_DM_NOTIFY_SIZE 32u
#define ISO_DM_DATA_TYPE   522u

/* ProcessServer: the message type is the selector, the message is the body */
#define ISO_PS_HINT      11u
#define ISO_PS_PSN       16u           /* process serial number of a kernel process: reply 8 bytes; reads only */
#define ISO_PS_STOP      20u
#define ISO_PS_RESUME    21u
#define ISO_PS_PSN_SIZE  4u
#define ISO_PS_STOP_SIZE 8u
#define ISO_PS_RESUME_SIZE 12u
#define ISO_PS_HINT_SIZE 16u
/* NameRegistryServer: message type 1, the selector in the first halfword */
#define ISO_NR_TYPE      1u
#define ISO_NR_PATHSIZE  4u            /* RegGetEntryPathSize; reads only */
#define ISO_NR_PATHSIZE_SIZE 16u

/* SoundFamily (layouts from the project's SoundFPI): every request is seven words. Requests to the family's
 * object have type 0x100, requests to an output (a generator) type 1; word 0 is the code. */
#define ISO_SND_TYPE_FAMILY  0x100u
#define ISO_SND_TYPE_OUTPUT  1u
#define ISO_SND_SIZE         28u
#define ISO_SND_SHORT        24u
#define ISO_SND_SETINFO      1u
#define ISO_SND_CLOSE        3u             /* to an output: D11E4's server does nothing with it */
#define ISO_SND_WRITE        6u
#define ISO_SND_NO_SELECTOR  0x7A7A7A7Au    /* 'zzzz': no plug-in knows it, so nothing is set */
#define ISO_SND_BUFFER       0x1000u        /* one output buffer of the plug-in */
#define ISO_ATK_SND_LENGTH   0x1001u        /* one byte more: stays inside the plug-in's four-page area */
/* NotificationServer: the message type is the selector */
#define ISO_NS_REMOVE    3u            /* 8 bytes, NMRemove's request; an unknown reference changes nothing */
#define ISO_NS_REPLYDATA 4u            /* 4 bytes and a reply buffer */
#define ISO_NS_UNKNOWN   5u
#define ISO_NS_NOREF     0x7FFFFFF1u   /* a reference that no notification has */
/* FrameBufferServer: the server port's selectors, and the plug-in port's (class 1; 0x04 = the plug-in task,
 * 0x08 = the sender's task; 0x02 = the plug-in is not parked) */
#define ISO_FB_BUFFERS   0x10001u
#define ISO_FB_SCREEN    0x10002u
#define ISO_FB_BOOT      0x626F6F74u   /* 'boot' */
#define ISO_FB_TASK      0x04010000u
#define ISO_FB_SENDER    0x08010000u
#define ISO_FB_BLOCK     0x0A000000u   /* class 0: FrameBufferBlue's 50-byte block */
#define ISO_FB_BASE      1u            /* op: GetBaseAddress, 8 bytes */
#define ISO_FB_CURSOR    9u            /* op: GetCursorState, 4 bytes, reply 24; reads only */
#define ISO_FB_NOOP      23u           /* no such op */
/* EPPCServer: the message type is the selector. ADBServer: message type 0, the selector in the first word. */
#define ISO_EP_REGISTER  1u            /* 200 bytes: key at +4, name at +20; no reply data */
#define ISO_EP_KEY       2u            /* 8 bytes: a key; reply 4 bytes */
#define ISO_EP_LOOKUP    8u            /* 8 bytes: a key; reply the 72-byte name */
#define ISO_EP_FIND      16u           /* 72 bytes: a name; reply 8 bytes */
#define ISO_EP_REGISTER_SIZE 200u
#define ISO_EP_KEY_SIZE  8u
#define ISO_EP_FIND_SIZE 72u
#define ISO_EP_NAME      20u           /* where the name lies in the registration */
#define ISO_EP_NAME_SIZE 72u
#define ISO_EP_UNKNOWN   0xFFFFFFFFu   /* the server's status for a lookup of a key it does not have */
#define ISO_AD_TYPE      0u
#define ISO_AD_CLOSE     4u
#define ISO_AD_INFO      14u           /* byte +4: the slot; reads only */
#define ISO_AD_SIZE      28u           /* what ADB.pef and DeskBus.pef send, with 388 bytes of reply room */
#define ISO_AD_REPLY     388u
#define ISO_ATK_EP_KEY   4u            /* bytes of a short EPPCServer or ADBServer request */
/* SimpleSerialServer and SCSIServer (F-73): the message type is the selector */
#define ISO_SS_OPEN       0u
#define ISO_SS_AVAIL      1u
#define ISO_SS_SEND       4u
#define ISO_SS_SIZE       16u          /* what SimpleSerialClient sends for every call */
#define ISO_SC_ACTION     1u           /* SCSIAction: 8 bytes */
#define ISO_SC_OPEN       3u
#define ISO_SC_CLOSE      4u
#define ISO_SC_ABORT      6u
#define ISO_SC_BUSDATA    11u
#define ISO_SC_ACTION_SIZE  8u
#define ISO_SC_OPEN_SIZE    20u
#define ISO_SC_ABORT_SIZE   16u
#define ISO_SC_BUSDATA_SIZE 28u
#define ISO_SC_PB_SIZE      256u       /* the path inquiry writes up to offset 68 */
#define ISO_ST_NOTOPEN    0xFFFFFFE4u  /* -28: the port was not opened */
#define ISO_ATK_CHANNEL   2u           /* only 0 and 1 are ports */

/* attack values */
#define ISO_ATK_TRAILER_FAR    0x7000u
#define ISO_ATK_TRAILER_PAST   0x0020u       /* 4 bytes past the end of the 0x38-byte Resolve message */
#define ISO_ATK_TRAILER_TOP    0xFFFFu
#define ISO_ATK_ARRAY_OFFSET   0x4000u       /* inside the check program's own zone, outside the message */
#define ISO_ATK_LOCATE_COUNT   0x08000002u   /* times 32 wraps to 0x40 */
#define ISO_ATK_ITERATE_COUNT  0x0924924Au   /* times 28 wraps to 0x18 */
#define ISO_ATK_ITEM_SIZE      0x00010001u   /* times ISO_ATK_ITEM_COUNT wraps to 0x10000 */
#define ISO_ATK_ITEM_COUNT     0x00010000u
#define ISO_ATK_SHORT          2u            /* bytes of a short ProcessServer or NameRegistry request */
#define ISO_ATK_TASK           0x7FFFFFF0u   /* a task ID that no process has */
#define ISO_ATK_HINT           0x100u        /* far above the highest scheduling hint, 17 */

/* the zone a File Manager request is sent from: the message at its start, the rest a guard pattern. It holds
 * the farthest trailer (0xFFFF + 0x1C) and the 0x10000-byte area of the wrapped product. */
#define ISO_SRV_ZONE     0x20000u

typedef enum {                  /* in the order they are sent: those that can break a server come last */
    ISO_CASE_FS_TRAILER_FAR, ISO_CASE_FS_TRAILER_PAST, ISO_CASE_FS_TRAILER_TOP, ISO_CASE_FS_ARRAY_OFFSET,
    ISO_CASE_FS_PRODUCT, ISO_CASE_BS_SHORT, ISO_CASE_BS_UNKNOWN, ISO_CASE_BS_CONN_UNKNOWN,
    ISO_CASE_BS_ACCEPT_UNKNOWN, ISO_CASE_BS_FLUSH_SIZE, ISO_CASE_NR_SHORT, ISO_CASE_PS_SHORT, ISO_CASE_PS_TASK,
    ISO_CASE_PS_RESUME, ISO_CASE_PS_HINT, ISO_CASE_NV_SHORT, ISO_CASE_NV_WRAP, ISO_CASE_NV_RAW_LONG,
    ISO_CASE_NV_RAW_SHORT, ISO_CASE_DM_NOTIFY_SHORT, ISO_CASE_DM_DATA_SHORT, ISO_CASE_NS_UNKNOWN, ISO_CASE_FB_PORT,
    ISO_CASE_FB_NULL, ISO_CASE_FB_SHORT, ISO_CASE_EP_KEY, ISO_CASE_EP_FIND, ISO_CASE_AD_INFO, ISO_CASE_AD_CLOSE,
    ISO_CASE_EP_LEGAL, ISO_CASE_SS_SEND_SHORT, ISO_CASE_SS_AVAIL_SHORT, ISO_CASE_SND_FAMILY_SHORT,
    ISO_CASE_SND_FAMILY_24, ISO_CASE_SND_OUTPUT_SHORT, ISO_CASE_SC_ABORT_SHORT, ISO_CASE_SC_BUSDATA_SHORT,
    ISO_CASE_FS_LOCATE_COUNT, ISO_CASE_FS_ITERATE_COUNT, ISO_CASE_BS_ITERATOR, ISO_CASE_INPUT_NULL,
    ISO_CASE_SND_WRITE_LONG, ISO_CASE_SS_CHANNEL, ISO_CASE_SC_CLOSE_OTHER, ISO_CASE_NS_NOMATCH, ISO_CASE_FB_BLOCK,
    ISO_CASE_FB_OP, ISO_CASE_COUNT
} iso_case_id;

typedef struct {
    const char *id;       /* short name, in the records */
    const char *what;     /* what is sent */
    uint32_t want;        /* the status of the repaired server; 0: it answers as before and only skips the value */
} iso_case;
const iso_case *iso_srv_case(int n);      /* NULL outside 0..ISO_CASE_COUNT-1 */

void iso_put16(uint8_t *p, uint32_t v);
void iso_put32(uint8_t *p, uint32_t v);
uint32_t iso_get16(const uint8_t *p);
uint32_t iso_get32(const uint8_t *p);

/* The builders zero m[0..size) first and return size. msg_addr is the address the guest sends m from. */
uint32_t iso_fs_resolve(uint8_t *m, uint32_t object_ref);
/* the message of FSPathnameResolve(container, ":ISO Scratch", kFSHFSPath) */
uint32_t iso_fs_locate(uint8_t *m, uint32_t msg_addr, uint32_t container);
/* an FSObjectIterate for one object with `count` property descriptors, none of them in the message */
uint32_t iso_fs_iterate(uint8_t *m, uint32_t iterator, uint32_t scratch_addr, uint32_t count);

/* ProcessServer and NameRegistryServer requests; each returns the size the client library sends */
uint32_t iso_ps_psn(uint8_t *m, uint32_t kernel_process);
uint32_t iso_ps_stop(uint8_t *m, uint32_t task);
uint32_t iso_ps_resume(uint8_t *m, uint32_t kernel_process);
uint32_t iso_ps_hint(uint8_t *m, uint32_t psn_high, uint32_t psn_low, uint32_t hint);
uint32_t iso_nr_pathsize(uint8_t *m, uint32_t entry_addr, uint32_t size_addr);
/* EPPCServer and ADBServer requests; each returns the size the client library sends */
uint32_t iso_ep_register(uint8_t *m);                    /* a key and a name of the check program's own */
uint32_t iso_ep_key(uint8_t *m, int known);              /* the registered key, or one nobody registers */
uint32_t iso_ep_find(uint8_t *m);                        /* a name of zeros */
uint32_t iso_ad_request(uint8_t *m, uint32_t selector);  /* slot 0, handle 0 */
/* SimpleSerialServer and SCSIServer requests; each returns the size the client library sends */
uint32_t iso_ss_open(uint8_t *m, uint32_t channel);
uint32_t iso_ss_call(uint8_t *m);      /* any other call, with a zero length, byte and timeout */
/* selector 1 of SCSIServer and the parameter block of a path inquiry (function 3, bus 0xFF): reads only */
uint32_t iso_sc_inquiry(uint8_t *m, uint32_t pb_addr, uint8_t *pb);
uint32_t iso_sc_open(uint8_t *m, uint32_t entry_addr, uint32_t id_addr);
uint32_t iso_sc_close(uint8_t *m, uint32_t id_addr);
/* 1: ProcessServer case n changes state in a server without the check, so it is sent only after ISO_CASE_PS_SHORT
 * was refused */
int iso_srv_gated(int n);

/* the NVRAM library's message: command, sync mark, offset, the caller's buffer, count */
uint32_t iso_nv_request(uint8_t *m, uint32_t command, uint32_t offset, uint32_t buffer_addr, uint32_t count);
/* an admin notification whose kind is neither "add" nor "remove": ISO_DM_NOTIFY_SIZE bytes */
uint32_t iso_dm_notify(uint8_t *m);
/* a SoundFamily request: seven words, code, a, b and four zeros; returns ISO_SND_SIZE */
uint32_t iso_snd_message(uint8_t *m, uint32_t code, uint32_t a, uint32_t b);

/* bytes that differ between a and b outside [0, size), up to n */
uint32_t iso_srv_changed(const uint8_t *a, const uint8_t *b, uint32_t size, uint32_t n);

typedef struct {
    int server_before;     /* the server answered a normal request before the case */
    int answered;          /* the request came back within the time limit */
    uint32_t status;
    uint32_t changed;      /* bytes written outside the message */
    int server_after;      /* the server answered a normal request afterwards */
    int file_lost;         /* a normal file request worked before and does not now */
    int disk_lost;         /* the same for a normal disk (BlockStorage) request */
    int held;              /* not sent: the server takes short requests, and this case would change its state */
} iso_case_obs;

/* PASS only when the request was answered with the repair's status, nothing outside the message changed and
 * the normal requests still work; SKIP when the server did not answer before. why: one short sentence. */
iso_verdict iso_srv_judge(int n, const iso_case_obs *o, const char **why);

#endif /* ISO_SRVCORE_H */
