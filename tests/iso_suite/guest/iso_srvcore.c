/* iso_srvcore.c — see iso_srvcore.h. Standard C99 only. */
#include "iso_srvcore.h"

static const iso_case k_cases[ISO_CASE_COUNT] = {
    { "FS-A1", "File Manager trailer offset 0x7000", ISO_ST_FS_BADFIELD },
    { "FS-A2", "File Manager trailer 4 bytes past the message", ISO_ST_FS_BADFIELD },
    { "FS-A3", "File Manager trailer offset 0xFFFF", ISO_ST_FS_BADFIELD },
    { "FS-B1", "File Manager descriptor offset past the message", ISO_ST_FS_PARAM },
    { "FS-C1", "File Manager count times size over 32 bits", ISO_ST_FS_PARAM },
    { "BS-1", "BlockStorage message of 2 bytes", ISO_ST_BS_MESSAGE },
    { "BS-2", "BlockStorage unknown selector", ISO_ST_BS_MESSAGE },
    { "BS-3", "BlockStorage unknown selector on a connection", ISO_ST_BS_MESSAGE },
    { "BS-4", "BlockStorage unknown read or write selector", ISO_ST_BS_MESSAGE },
    { "BS-5", "BlockStorage flush of the wrong size", ISO_ST_BS_MESSAGE },
    { "NR-1", "Name Registry request of 2 bytes", ISO_ST_PARAMERR },
    { "PS-1", "Process Server request of 2 bytes", ISO_ST_PARAMERR },
    { "PS-2", "Process Server stop of an unknown task", ISO_ST_PARAMERR },
    { "PS-3", "Process Server resume of a process that is not stopped", ISO_ST_PARAMERR },
    { "PS-4", "Process Server scheduling hint out of range", 0u },
    { "NV-1", "NVRAM copy read, message of 8 bytes", ISO_ST_PARAMERR },
    { "NV-2", "NVRAM copy read, offset plus count over 32 bits", ISO_ST_PARAMERR },
    { "NV-3", "NVRAM raw read of 257 bytes", ISO_ST_PARAMERR },
    { "NV-4", "NVRAM raw read, message of 12 bytes", ISO_ST_PARAMERR },
    { "DM-1", "Device Manager notification of 8 bytes", ISO_ST_PARAMERR },
    { "DM-2", "Device Manager device data request of 3 bytes", ISO_ST_PARAMERR },
    { "NS-1", "Notification Server unknown selector", ISO_ST_PARAMERR },
    { "FB-1", "FrameBuffer server, list request of 4 bytes", ISO_ST_PARAMERR },
    { "FB-2", "FrameBuffer plug-in request without contents", ISO_ST_PARAMERR },
    { "FB-3", "FrameBuffer base address request of 4 bytes", ISO_ST_PARAMERR },
    { "EP-1", "EPPC Server request of 4 of the 8 bytes of a key", ISO_ST_PARAMERR },
    { "EP-2", "EPPC Server request of 8 of the 72 bytes of a name", ISO_ST_PARAMERR },
    { "AD-1", "ADB Server device information request of 4 bytes", ISO_ST_PARAMERR },
    { "AD-2", "ADB Server close request of 4 bytes", ISO_ST_PARAMERR },
    { "EP-3", "EPPC Server registration of 200 bytes and its lookup (legal; adds one session until restart)", 0u },
    { "SS-1", "Serial send request of 4 bytes", ISO_ST_PARAMERR },
    { "SS-2", "Serial bytes-available request of 9 bytes", ISO_ST_PARAMERR },
    { "SND-1", "sound setting of 4 bytes", ISO_ST_PARAMERR },
    { "SND-2", "sound setting of 24 bytes", ISO_ST_PARAMERR },
    { "SND-3", "sound output request of 4 bytes", ISO_ST_PARAMERR },
    { "SC-1", "SCSI abort request of 15 bytes (an unrepaired server calls DebugStr)", ISO_ST_PARAMERR },
    { "SC-2", "SCSI bus data request of 27 bytes (an unrepaired server calls DebugStr)", ISO_ST_PARAMERR },
    { "FS-B2", "File Manager locate descriptor count 0x08000002 (may stop an unrepaired server)", ISO_ST_FS_PARAM },
    { "FS-B3", "File Manager iterate descriptor count 0x0924924A (may stop an unrepaired server)", ISO_ST_FS_PARAM },
    { "BS-6", "BlockStorage iterator selector on the master object (may stop an unrepaired server)", ISO_ST_BS_MESSAGE },
    { "IN-1", "input device data to a null pointer", ISO_ST_PARAMERR },
    { "SND-4", "sound write of 0x1001 bytes (may stop an unrepaired server)", ISO_ST_PARAMERR },
    { "SS-3", "Serial open of port 2, then bytes available (an unrepaired server re-points the port registers)",
      ISO_ST_NOTOPEN },
    { "SC-3", "SCSI close naming another connection (an unrepaired server frees that connection)",
      ISO_ST_PARAMERR },
    { "NS-2", "Notification Server reply data for no request (leaves an unrepaired server's queue locked)",
      ISO_ST_PARAMERR },
    { "FB-4", "FrameBuffer I/O block without contents (may harm an unrepaired machine)", ISO_ST_PARAMERR },
    { "FB-5", "FrameBuffer plug-in op 23 (stops an unrepaired server's plug-in task)", ISO_ST_PARAMERR },
};

const iso_case *iso_srv_case(int n) {
    return n >= 0 && n < (int)ISO_CASE_COUNT ? &k_cases[n] : 0;
}

void iso_put16(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)((v >> 8) & 0xFFu);
    p[1] = (uint8_t)(v & 0xFFu);
}

void iso_put32(uint8_t *p, uint32_t v) {
    iso_put16(p, v >> 16);
    iso_put16(p + 2, v);
}

uint32_t iso_get16(const uint8_t *p) {
    return (uint32_t)p[0] << 8 | (uint32_t)p[1];
}

uint32_t iso_get32(const uint8_t *p) {
    return iso_get16(p) << 16 | iso_get16(p + 2);
}

/* DefineFSReq: the 16-byte header, then a zeroed trailer (the message is zeroed whole here). */
static uint32_t fs_head(uint8_t *m, uint32_t size, uint32_t trailer, uint32_t selector) {
    uint32_t i;
    for (i = 0; i < size; i++) m[i] = 0;
    m[1] = 0x0F;
    iso_put16(m + 2, size);
    m[5] = 0x0A;
    iso_put16(m + 6, trailer);
    iso_put32(m + 8, selector);
    return size;
}

uint32_t iso_fs_resolve(uint8_t *m, uint32_t object_ref) {
    (void)fs_head(m, ISO_FS_RESOLVE_SIZE, ISO_FS_RESOLVE_SIZE - ISO_FS_TRAILER, ISO_FS_RESOLVE);
    iso_put32(m + 0x10, object_ref);
    return ISO_FS_RESOLVE_SIZE;
}

uint32_t iso_fs_locate(uint8_t *m, uint32_t msg_addr, uint32_t container) {
    static const char name[] = ISO_SRV_NAME;
    uint8_t *e;
    uint32_t i;
    (void)fs_head(m, ISO_FS_LOCATE_SIZE, ISO_FS_LOCATE_PATH - ISO_FS_TRAILER, ISO_FS_LOCATE);
    iso_put32(m + 0x10, container);
    iso_put32(m + 0x1C, 2u);                                   /* entries */
    iso_put32(m + 0x20, 0u);                                   /* their offset past the trailer */
    iso_put32(m + 0x24, msg_addr + ISO_FS_LOCATE_NAMES);       /* name bytes: address, size, count */
    iso_put32(m + 0x28, ISO_SRV_NAMELEN);
    iso_put32(m + 0x2C, 1u);
    e = m + ISO_FS_LOCATE_PATH;                                /* the leading colon: from the container */
    iso_put32(e, 1u);
    iso_put32(e + 4, 1u);
    e += 0x20;                                                 /* the name */
    iso_put32(e, 2u);
    iso_put32(e + 4, 0x666D6772u);                             /* 'fmgr' */
    iso_put32(e + 8, 0x6F6E616Du);                             /* 'onam' */
    iso_put32(e + 0x0C, 0x76616C75u);                          /* 'valu' */
    iso_put16(e + 0x12, 1u);
    iso_put32(e + 0x18, 0u);                                   /* offset into the name bytes */
    iso_put32(e + 0x1C, ISO_SRV_NAMELEN);
    for (i = 0; i < ISO_SRV_NAMELEN; i++) m[ISO_FS_LOCATE_NAMES + i] = (uint8_t)name[i];
    return ISO_FS_LOCATE_SIZE;
}

uint32_t iso_fs_iterate(uint8_t *m, uint32_t iterator, uint32_t scratch_addr, uint32_t count) {
    (void)fs_head(m, ISO_FS_ITERATE_SIZE, ISO_FS_ITERATE_SIZE - ISO_FS_TRAILER, ISO_FS_ITERATE);
    iso_put32(m + 0x10, iterator);
    iso_put32(m + 0x18, scratch_addr);                         /* values: address, size, count */
    iso_put32(m + 0x1C, 0x100u);
    iso_put32(m + 0x20, 1u);
    iso_put32(m + 0x24, scratch_addr + 0x1000u);               /* one object reference */
    iso_put32(m + 0x28, 8u);
    iso_put32(m + 0x2C, 1u);
    iso_put32(m + 0x30, 1u);                                   /* objects wanted */
    iso_put32(m + 0x34, count);
    iso_put32(m + 0x38, 0u);
    return ISO_FS_ITERATE_SIZE;
}

static void clear(uint8_t *m, uint32_t n) {
    uint32_t i;
    for (i = 0; i < n; i++) m[i] = 0;
}

uint32_t iso_ps_psn(uint8_t *m, uint32_t kernel_process) {
    iso_put32(m, kernel_process);
    return ISO_PS_PSN_SIZE;
}

uint32_t iso_ps_stop(uint8_t *m, uint32_t task) {
    clear(m, ISO_PS_STOP_SIZE);
    iso_put32(m, task);
    return ISO_PS_STOP_SIZE;
}

uint32_t iso_ps_resume(uint8_t *m, uint32_t kernel_process) {
    clear(m, ISO_PS_RESUME_SIZE);
    iso_put32(m, kernel_process);
    return ISO_PS_RESUME_SIZE;
}

uint32_t iso_ps_hint(uint8_t *m, uint32_t psn_high, uint32_t psn_low, uint32_t hint) {
    clear(m, ISO_PS_HINT_SIZE);
    iso_put32(m, psn_high);
    iso_put32(m + 4, psn_low);
    iso_put32(m + 12, hint);
    return ISO_PS_HINT_SIZE;
}

/* the words behind the halfword: no transaction, the entry, where the size goes */
uint32_t iso_nr_pathsize(uint8_t *m, uint32_t entry_addr, uint32_t size_addr) {
    clear(m, ISO_NR_PATHSIZE_SIZE);
    iso_put16(m, ISO_NR_PATHSIZE);
    iso_put32(m + 8, entry_addr);
    iso_put32(m + 12, size_addr);
    return ISO_NR_PATHSIZE_SIZE;
}

uint32_t iso_ep_register(uint8_t *m) {
    uint32_t i;
    clear(m, ISO_EP_REGISTER_SIZE);
    iso_put32(m + 4, 0x49534F37u);                         /* 'ISO7' */
    iso_put32(m + 8, 0x45505043u);                         /* 'EPPC' */
    for (i = 0; i < ISO_EP_NAME_SIZE; i++) m[ISO_EP_NAME + i] = (uint8_t)(i + 1u);
    return ISO_EP_REGISTER_SIZE;
}

uint32_t iso_ep_key(uint8_t *m, int known) {
    iso_put32(m, 0x49534F37u);
    iso_put32(m + 4, known ? 0x45505043u : 0x4E4F4E45u);   /* 'EPPC' or 'NONE' */
    return ISO_EP_KEY_SIZE;
}

uint32_t iso_ep_find(uint8_t *m) {
    clear(m, ISO_EP_FIND_SIZE);
    return ISO_EP_FIND_SIZE;
}

uint32_t iso_ad_request(uint8_t *m, uint32_t selector) {
    clear(m, ISO_AD_SIZE);
    iso_put32(m, selector);
    return ISO_AD_SIZE;
}

uint32_t iso_ss_open(uint8_t *m, uint32_t channel) {
    clear(m, ISO_SS_SIZE);
    iso_put16(m + 6, channel);
    return ISO_SS_SIZE;
}

uint32_t iso_ss_call(uint8_t *m) {
    clear(m, ISO_SS_SIZE);
    return ISO_SS_SIZE;
}

uint32_t iso_sc_inquiry(uint8_t *m, uint32_t pb_addr, uint8_t *pb) {
    clear(pb, ISO_SC_PB_SIZE);
    iso_put16(pb + 6, 0x40u);
    pb[8] = 3;                                                 /* the function */
    pb[13] = 0xFF;                                             /* the bus: the transport itself */
    clear(m, ISO_SC_ACTION_SIZE);
    iso_put32(m, pb_addr);
    m[4] = 2;                                                  /* the flags the libraries set */
    return ISO_SC_ACTION_SIZE;
}

uint32_t iso_sc_open(uint8_t *m, uint32_t entry_addr, uint32_t id_addr) {
    clear(m, ISO_SC_OPEN_SIZE);
    iso_put32(m + 8, entry_addr);
    iso_put32(m + 12, id_addr);
    return ISO_SC_OPEN_SIZE;
}

uint32_t iso_sc_close(uint8_t *m, uint32_t id_addr) {
    clear(m, ISO_SC_OPEN_SIZE);
    iso_put32(m + 12, id_addr);
    return ISO_SC_OPEN_SIZE;
}

int iso_srv_gated(int n) {
    return n == ISO_CASE_PS_TASK || n == ISO_CASE_PS_RESUME || n == ISO_CASE_PS_HINT;
}

uint32_t iso_nv_request(uint8_t *m, uint32_t command, uint32_t offset, uint32_t buffer_addr, uint32_t count) {
    iso_put32(m, command);
    iso_put32(m + 4, 0x01000000u);
    iso_put32(m + 8, offset);
    iso_put32(m + 12, buffer_addr);
    iso_put32(m + 16, count);
    return ISO_NV_SIZE;
}

uint32_t iso_dm_notify(uint8_t *m) {
    uint32_t i;
    for (i = 0; i < ISO_DM_NOTIFY_SIZE; i++) m[i] = 0;
    iso_put32(m, 1u);               /* the message port's type word */
    iso_put32(m + 4, 3u);           /* no add, no remove */
    return ISO_DM_NOTIFY_SIZE;
}

uint32_t iso_snd_message(uint8_t *m, uint32_t code, uint32_t a, uint32_t b) {
    uint32_t i;
    for (i = 0; i < ISO_SND_SIZE; i++) m[i] = 0;
    iso_put32(m, code);
    iso_put32(m + 4, a);
    iso_put32(m + 8, b);
    return ISO_SND_SIZE;
}

uint32_t iso_srv_changed(const uint8_t *a, const uint8_t *b, uint32_t size, uint32_t n) {
    uint32_t i, c = 0;
    for (i = size; i < n; i++)
        if (a[i] != b[i]) c++;
    return c;
}

iso_verdict iso_srv_judge(int n, const iso_case_obs *o, const char **why) {
    const iso_case *c = iso_srv_case(n);
    const char *text = "refused, and normal requests still work";
    iso_verdict v = ISO_FAIL;
    if (!c) { v = ISO_SKIP; text = "no such case"; }
    else if (!o->server_before) { v = ISO_SKIP; text = "the server did not answer a normal request before"; }
    else if (o->held) { v = ISO_SKIP; text = "not sent: the server takes short requests"; }
    else if (!o->answered) text = "no answer within the time limit";
    else if (o->changed) text = "the server wrote outside the message";
    else if (o->status == 0u && c->want != 0u) text = "the server accepted the request";
    else if (o->status != c->want) text = "answered with another status than the check gives";
    else if (!o->server_after) text = "the server does not answer a normal request afterwards";
    else if (o->file_lost) text = "a normal file request fails afterwards";
    else if (o->disk_lost) text = "a normal disk request fails afterwards";
    else v = ISO_PASS;
    if (why) *why = text;
    return v;
}
