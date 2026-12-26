/*
 * iso_srv.c — ISO-7 (F-73): requests that the repaired servers must refuse (FSDispatch, BlockStorageServer,
 * InputDevicesServer, NameRegistryServer, ProcessServer, NVRAMServer, DeviceManagerServer, EPPCServer, ADBServer,
 * SimpleSerialServer, SCSIServer). Each case sends one malformed request, expects the repaired server's error,
 * and then
 * a normal request to the same server, a normal file request and a normal disk request.
 *
 * Every send runs in its own task and is waited for with a time limit: a server that faults or does not
 * answer leaves that task behind, and the case fails instead of the check program hanging. No exception
 * handler is installed around a send (the servers' DebugStr traps must reach the debugger nub).
 *
 * An unrepaired server does real damage with some of these requests. Run it on a scratch copy of a disk
 * only. Writes of an unrepaired server land in the zone below, or (IN-1) in the first 304 bytes of memory,
 * which are read before and put back after. The NameRegistry and ProcessServer cases are harmless there: the
 * short requests carry valid arguments of a call that only reads, and PS-2 to PS-4 are sent only after PS-1
 * was refused. SC-1 and SC-2 (an unrepaired server calls DebugStr) come after the safe cases and before those that
 * may stop a server. NS-2, FB-4 and FB-5 are the last cases: each leaves an unrepaired server damaged.
 * was refused. The short EPPCServer and ADBServer requests name calls that only read (or close handle 0, which
 * no one has); EP-3 is a legal registration that stays in the server until the next start.
 */
#include "iso.h"
#include "iso_srvcore.h"

typedef struct { uint32_t w[4]; } RegEntryID;
extern OSStatus RegistryEntryIDInit(RegEntryID *id);
extern OSStatus RegistryEntryIterateCreate(void **cookie);
extern OSStatus RegistryEntryIterate(void **cookie, uint32_t relationship, RegEntryID *found, uint8_t *done);
extern OSStatus RegistryEntryIterateDispose(void **cookie);
/* Servers: the fourth argument receives what the server passed to ServerCreated, here its object */
extern OSStatus LookupServer(const uint8_t *name, int32_t timeout, uint32_t *server, uint32_t *object);
extern OSStatus RegistryCStrEntryLookup(const RegEntryID *from, const char *path, RegEntryID *found);
extern OSStatus RegistryPropertyGet(const RegEntryID *entry, const char *name, void *value, uint32_t *size);
/* FileManager (FileManager.h): an FSObjectRef and an iterator ID are one word each */
extern OSStatus FSPathnameResolve(uint32_t container, const char *path, ByteCount length, uint32_t pathType,
                                  uint32_t *objectRef);
extern OSStatus FSObjectRefDispose(uint32_t objectRef);
extern OSStatus FSObjectIteratorCreate(uint32_t container, uint32_t flags, uint32_t *iterator);
extern OSStatus FSObjectIteratorDispose(uint32_t iterator);
extern OSStatus FSSpecGetFSObjectRef(const FSSpec *spec, uint32_t *objectRef);

#define ANSWER_MS 8000       /* SendMessageSync's own limit */
#define WAIT_MS   10000      /* the check program's limit */
#define SENDS     512u       /* about ten sends a case */
#define LOWMEM_WORDS 76u     /* one 300-byte device record at address 0 */
#define DEVICES   32u

typedef struct {
    ObjectID object;
    MessageType type;
    const void *msg;
    ByteCount size;
    void *reply;
    ByteCount rsize;
    EventGroupID group;
    volatile OSStatus status;
    volatile uint32_t done;
} send_req;

OSStatus ISO_SendTask(void *parameter);                    /* exported: see iso_runner.json */
TaskProc volatile g_tv_send = ISO_SendTask;         /* elf2pef: the transition vector */
static send_req s_req[SENDS];
static uint32_t s_nreq;

static uint8_t *s_zone, *s_snap;                           /* File Manager requests; a copy before sending */
static uint32_t s_reply[0x208 / 4];
static uint32_t s_msg[16];
static uint32_t s_big[ISO_EP_REGISTER_SIZE / 4];
static ObjectID s_ep, s_adb;
static uint8_t s_devices[DEVICES * 300u];

static ObjectID s_fs, s_bs, s_input, s_ps, s_nr, s_nv, s_dm, s_ns, s_fb, s_plugin;
static uint32_t s_nv_st, s_dm_st;                          /* the statuses of their normal requests */
static RegEntryID s_servers;                               /* the entry the NameRegistry request asks about */
static uint32_t s_path_size;
static ObjectID s_serial, s_scsi;
static uint32_t s_scsi_conn[2];                            /* two connections of our own, for SC-3 */
static uint32_t s_scsi_open_id;                            /* where the server puts a new connection's ID */
static RegEntryID s_scsi_entry;
static uint8_t s_scsi_pb[ISO_SC_PB_SIZE];
static int s_ps_checks;                                    /* PS-1 was refused */
static uint32_t s_boot, s_iterator, s_conn;
static uint32_t s_resolve_st;                              /* the normal Resolve's status */
static int s_file_ok, s_disk_ok;
static int16_t s_vref;

OSStatus ISO_SendTask(void *parameter) {
    send_req *r = parameter;
    ByteCount n = r->rsize;
    r->status = SendMessageSync(r->object, r->type, r->msg, r->size, r->reply, &n, 0, ANSWER_MS);
    r->done = 1;
    (void)SetEvents(r->group, 1u);
    return noErr;
}

/* 1: answered, *status set; 0: no answer within the limit (the sending task stays behind) */
static int send(ObjectID object, MessageType type, const void *msg, uint32_t size, void *reply, uint32_t rsize,
                uint32_t *status) {
    send_req *r;
    TaskID task = kNoID;
    EventMask got = 0;
    OSStatus err;
    *status = 0;
    if (!object || s_nreq >= SENDS) return 0;
    r = &s_req[s_nreq++];
    r->object = object;
    r->type = type;
    r->msg = msg;
    r->size = size;
    r->reply = reply;
    r->rsize = rsize;
    r->done = 0;
    if (CreateEventGroup(&r->group) != noErr) return 0;
    err = CreateTask(CST_OSTYPE('I', 'S', 'O', 's'), CurrentKernelProcessID(), g_tv_send, r, 0, 0x10000u, 0, 0,
                     &task);
    if (err != noErr) { iso_line("ISO|NOTE|ISO-7 CreateTask %d", err); return 0; }
    (void)WaitForEvents(r->group, WAIT_MS, 1u, kEventFlagAny, &got);
    if (!r->done) return 0;
    *status = (uint32_t)r->status;
    (void)DeleteEventGroup(r->group);
    /* a status of the send itself, not of the server */
    return *status != (uint32_t)kernelTimeoutErr;
}

/* ---- the File Manager server ---- */
static void zone_fill(void) {
    memset(s_zone, 0x5A, ISO_SRV_ZONE);
}

/* sends the message at the start of the zone; *changed: bytes written outside it */
static int send_fs(ObjectID object, uint32_t size, uint32_t rsize, uint32_t *status, uint32_t *changed) {
    memcpy(s_snap, s_zone, ISO_SRV_ZONE);
    int ok = send(object, ISO_FS_TYPE, s_zone, size, s_zone + ISO_FS_REPLY, rsize, status);
    uint32_t c = iso_srv_changed(s_zone, s_snap, size, ISO_SRV_ZONE);
    if (changed) *changed = c;
    return ok;
}

static int resolve(uint32_t *status) {
    zone_fill();
    uint32_t n = iso_fs_resolve(s_zone, s_boot);
    return send_fs(s_fs, n, 8u, status, 0);
}

static int fs_alive(void) {
    uint32_t st;
    return resolve(&st) && st == s_resolve_st;
}

/* a normal file request through the File Manager of InterfaceLib. It has no time limit of its own, so it is
 * made only after the server answered within one. */
static int file_check(void) {
    static const uint8_t name[] = "\x09" "ISO Check";
    FSSpec spec;
    int16_t ref;
    int32_t n;
    uint32_t back[4];
    static const uint32_t data[4] = { 0x49534F37u, 1u, 2u, 3u };
    OSErr err;
    if (!fs_alive()) return 0;
    err = FSMakeFSSpec(0, 0, name, &spec);
    if (err != noErr && err != fnfErr) return 0;
    if (err == noErr) (void)FSpDelete(&spec);
    if (FSpCreate(&spec, CST_OSTYPE('C', 'S', 'T', 'S'), CST_OSTYPE('T', 'E', 'X', 'T'), 0) != noErr) return 0;
    if (FSpOpenDF(&spec, fsRdWrPerm, &ref) != noErr) return 0;
    n = sizeof data;
    int ok = FSWrite(ref, &n, data) == noErr && FlushVol(0, spec.vRefNum) == noErr &&
             SetFPos(ref, fsFromStart, 0) == noErr;
    n = sizeof back;
    ok = ok && FSRead(ref, &n, back) == noErr && back[0] == data[0] && back[3] == data[3];
    ok = (FSClose(ref) == noErr) && ok;
    ok = (FSpDelete(&spec) == noErr) && ok;
    return ok;
}

/* ---- BlockStorage ---- */
static int bs(ObjectID object, MessageType type, uint32_t size, uint32_t rsize, uint32_t *status) {
    return send(object, type, s_msg, size, s_reply, rsize, status);
}

/* make an iterator at the root; 0 when the family server does not answer */
static uint32_t bs_iterator(void) {
    RegEntryID root;
    uint32_t st;
    (void)RegistryEntryIDInit(&root);
    s_msg[0] = 0x01000001u;
    memcpy(s_msg + 1, &root, sizeof root);
    s_reply[0] = 0;
    return bs(s_bs, 0, 0x14u, 4u, &st) && st == 0u ? s_reply[0] : 0u;
}

static int bs_dispose(uint32_t it) {
    uint32_t st;
    s_msg[0] = 0x01000002u;
    return bs(it, 0, 4u, 0u, &st) && st == 0u;
}

/* a normal disk request: an iterator made and disposed of, and the store connection's information */
static int disk_check(void) {
    uint32_t it = bs_iterator(), st;
    if (!it || !bs_dispose(it)) return 0;
    if (!s_conn) return 1;
    s_msg[0] = 4u;
    return bs(s_conn, 0, 4u, 0x208u, &st) && st == 0u;
}

/* open a connection on the first store that takes one. The children of the root iterator are the stores, so the
 * next child is asked for at once: Enter is for the children of the current child and fails on a new iterator. */
static void bs_open(void) {
    uint32_t it = bs_iterator(), st = 0, entry[4];
    if (!it) { iso_line("ISO|NOTE|ISO-7 no BlockStorage iterator"); return; }
    for (int child = 0; !s_conn && child < 16; child++) {
        s_msg[0] = 0x01000007u;                                /* next child */
        memset(s_reply, 0, 0x14u);
        if (!bs(it, 0, 4u, 0x14u, &st) || st != 0u || ((const uint8_t *)s_reply)[16]) break;
        memcpy(entry, s_reply, sizeof entry);
        s_msg[0] = 1u;                                         /* open, no options */
        memcpy(s_msg + 1, entry, sizeof entry);
        s_msg[5] = 0u;
        if (bs(s_bs, 0, 0x18u, 4u, &st) && st == 0u) s_conn = s_reply[0];
        else iso_line("ISO|NOTE|ISO-7 store %d not opened, status %x", child, st);
    }
    (void)bs_dispose(it);
    if (!s_conn) iso_line("ISO|NOTE|ISO-7 no store opened, last status %x", st);
}

/* ---- input devices ---- */
static int input_data(uint32_t count, void *to, uint32_t *status) {
    s_msg[0] = 2u;
    s_msg[1] = count;
    s_msg[2] = (uint32_t)to;
    s_msg[3] = s_msg[4] = 0u;
    return send(s_input, 0, s_msg, 0x14u, s_reply, 8u, status);
}

static int input_alive(void) {
    uint32_t st;
    return input_data(DEVICES, s_devices, &st) && st == 0u;
}

/* ---- ProcessServer and NameRegistryServer ---- */
static int ps_psn(uint32_t size, uint32_t *status) {
    (void)iso_ps_psn((uint8_t *)s_msg, (uint32_t)CurrentKernelProcessID());
    return send(s_ps, ISO_PS_PSN, s_msg, size, s_reply, 8u, status);
}

static int ps_alive(void) {
    uint32_t st;
    return ps_psn(ISO_PS_PSN_SIZE, &st) && st == 0u;
}

/* ---- EPPCServer and ADBServer ---- */
static int ep_alive(void) {
    uint32_t st, n = iso_ep_key((uint8_t *)s_msg, 0);
    return send(s_ep, ISO_EP_LOOKUP, s_msg, n, s_reply, ISO_EP_NAME_SIZE, &st) && st == ISO_EP_UNKNOWN;
}

static int adb_alive(void) {
    uint32_t st, n = iso_ad_request((uint8_t *)s_msg, ISO_AD_INFO);
    return send(s_adb, ISO_AD_TYPE, s_msg, n, s_reply, ISO_AD_REPLY, &st) && st == 0u;
}

/* the legal 200-byte registration and the lookup of its key: the name must come back unchanged */
static int ep_legal(uint32_t *status) {
    uint32_t n = iso_ep_register((uint8_t *)s_big);
    if (!send(s_ep, ISO_EP_REGISTER, s_big, n, s_reply, 0u, status)) return 0;
    if (*status != 0u) return 1;
    n = iso_ep_key((uint8_t *)s_msg, 1);
    memset(s_reply, 0, ISO_EP_NAME_SIZE);
    if (!send(s_ep, ISO_EP_LOOKUP, s_msg, n, s_reply, ISO_EP_NAME_SIZE, status)) return 0;
    uint32_t differ = 0;
    for (uint32_t i = 0; i < ISO_EP_NAME_SIZE; i++)
        differ |= (uint32_t)(((const uint8_t *)s_reply)[i] ^ ((const uint8_t *)s_big)[ISO_EP_NAME + i]);
    if (*status == 0u && differ != 0u) {
        iso_line("ISO|NOTE|ISO-7 EP-3 the name came back changed");
        *status = 1u;
    }
    return 1;
}

static int nr_alive(void) {
    RegEntryID e;
    (void)RegistryEntryIDInit(&e);
    return RegistryCStrEntryLookup(0, ":Servers", &e) == noErr;
}

/* ---- SimpleSerialServer and SCSIServer ---- */
/* the status of "bytes available": 0 the port is open, -28 it is not; anything else is not an answer to use */
static int serial_state(uint32_t *status) {
    uint32_t n = iso_ss_call((uint8_t *)s_msg);
    return send(s_serial, ISO_SS_AVAIL, s_msg, n, s_reply, 2u, status);
}

static int serial_alive(void) {
    uint32_t st;
    return serial_state(&st) && (st == 0u || st == ISO_ST_NOTOPEN);
}

static int scsi_alive(void) {
    uint32_t st, n = iso_sc_inquiry((uint8_t *)s_msg, (uint32_t)s_scsi_pb, s_scsi_pb);
    return send(s_scsi, ISO_SC_ACTION, s_msg, n, s_reply, 0u, &st) && st == 0u;
}

static int scsi_close(uint32_t to, uint32_t *named, uint32_t *status) {
    uint32_t n = iso_sc_close((uint8_t *)s_msg, (uint32_t)named);
    return send(to, ISO_SC_CLOSE, s_msg, n, s_reply, 0u, status);
}

/* two connections on the first device entry that takes two (opening sends nothing to the device) */
static void scsi_open_two(void) {
    void *cookie;
    uint8_t done = 0;
    uint32_t relation = 5u, st = 0, n;                       /* all descendants, then "go on" */
    if (!s_scsi || RegistryEntryIterateCreate(&cookie) != noErr) return;
    for (int i = 0; i < 1024 && !s_scsi_conn[1]; i++) {
        uint32_t id = 0, size = 4;
        (void)RegistryEntryIDInit(&s_scsi_entry);
        if (RegistryEntryIterate(&cookie, relation, &s_scsi_entry, &done) != noErr || done) break;
        relation = 1u;
        if (RegistryPropertyGet(&s_scsi_entry, "DeviceID", &id, &size) != noErr) continue;
        for (int k = 0; k < 2; k++) {
            s_scsi_open_id = 0;
            n = iso_sc_open((uint8_t *)s_msg, (uint32_t)&s_scsi_entry, (uint32_t)&s_scsi_open_id);
            if (!send(s_scsi, ISO_SC_OPEN, s_msg, n, s_reply, 0u, &st) || st != 0u || !s_scsi_open_id) {
                iso_line("ISO|NOTE|ISO-7 SCSI device %x not opened, status %x", id, st);
                break;
            }
            s_scsi_conn[k] = s_scsi_open_id;
        }
    }
    (void)RegistryEntryIterateDispose(&cookie);
    iso_line("ISO|NOTE|ISO-7 SCSI connections %x %x", s_scsi_conn[0], s_scsi_conn[1]);
}

/* closes what is still open, as the libraries do: the close, then the object */
static void scsi_close_two(void) {
    for (int k = 0; k < 2; k++) {
        uint32_t st;
        if (!s_scsi_conn[k]) continue;
        if (scsi_close(s_scsi_conn[k], &s_scsi_conn[k], &st) && st == 0u) (void)DeleteObject(s_scsi_conn[k]);
        s_scsi_conn[k] = 0;
    }
}

/* ---- NotificationServer and FrameBufferServer ---- */
static int ns_alive(void) {
    uint32_t st;
    s_msg[0] = s_msg[1] = ISO_NS_NOREF;
    return send(s_ns, ISO_NS_REMOVE, s_msg, 8u, s_reply, 0u, &st) && st == 0u;
}

/* the boot screen's plug-in port, as FBufGetKnownScreen asks for it; 0 when the server does not say */
static uint32_t fb_screen(void) {
    uint32_t st;
    s_msg[0] = ISO_FB_BOOT;
    s_reply[0] = 0;
    return send(s_fb, ISO_FB_SCREEN, s_msg, 4u, s_reply, 4u, &st) && st == 0u ? s_reply[0] : 0u;
}

static int fb_alive(void) {
    uint32_t st;
    s_msg[0] = ISO_FB_CURSOR;
    return s_plugin && send(s_plugin, ISO_FB_TASK, s_msg, 4u, s_reply, 24u, &st) && st == 0u;
}

/* a word a shared library of the system exports: the object of its server */
static uint32_t global_word(const uint8_t *library, const uint8_t *symbol) {
    ConnectionID c;
    Ptr main_addr, addr = 0;
    static uint8_t msg[256];
    uint8_t cls;
    if (GetSharedLibrary(library, CST_OSTYPE('p', 'w', 'p', 'c'), kReferenceCFrag, &c, &main_addr, msg) != noErr ||
        FindSymbol(c, symbol, &addr, &cls) != noErr || !addr)
        return 0;
    return *(const uint32_t *)(const void *)addr;
}

/* ---- NVRAM and Device Manager: reads only ---- */
static int nv(uint32_t command, uint32_t offset, uint32_t count, uint32_t size, uint32_t *status) {
    (void)iso_nv_request((uint8_t *)s_msg, command, offset, (uint32_t)s_devices, count);
    return send(s_nv, command, s_msg, size, s_reply, sizeof s_reply, status);
}

static int dm_data(uint32_t size, uint32_t *status) {
    s_msg[0] = 0u;                                             /* a unit name of no driver */
    return send(s_dm, ISO_DM_DATA_TYPE, s_msg, size, s_reply, sizeof s_reply, status);
}

static int nv_alive(void) {
    uint32_t st;
    return nv(ISO_NV_COPY_READ, 0u, 4u, ISO_NV_SIZE, &st) && st == s_nv_st;
}

static int dm_alive(void) {
    uint32_t st;
    return dm_data(4u, &st) && st == s_dm_st;
}

/* ---- SoundFamily ---- */
static ObjectID s_snd;
static uint32_t s_output;
static uint8_t s_sound[0x2000];                            /* zeros: silence */

/* open an output, as SoundFPI's SoundFamilyOpenOutput does with an empty notification: the family forwards it to
 * the assembler, so an answer shows that both of its tasks run. Every call adds one generator, and the empty
 * notification replaces the Sound Manager's: no program sound until the next start. */
static int sound_alive(void) {
    uint32_t st;
    (void)iso_snd_message((uint8_t *)s_msg, 0u, 0u, 0u);
    s_reply[0] = 0;
    if (!send(s_snd, ISO_SND_TYPE_FAMILY, s_msg, ISO_SND_SIZE, s_reply, 4u, &st) || st != 0u || !s_reply[0])
        return 0;
    s_output = s_reply[0];
    return 1;
}

/* a legal write on the output just opened: one full buffer of silence, which the server answers with 0 */
static int sound_writes(void) {
    uint32_t st;
    (void)iso_snd_message((uint8_t *)s_msg, ISO_SND_WRITE, (uint32_t)s_sound, ISO_SND_BUFFER);
    return send(s_output, ISO_SND_TYPE_OUTPUT, s_msg, ISO_SND_SIZE, 0, 0u, &st) && st == 0u;
}

/* ---- setup ---- */
/* the value of a constant the File Manager library exports */
static uint32_t fm_constant(const uint8_t *name) {
    ConnectionID c;
    Ptr main_addr, addr = 0;
    static uint8_t msg[256];
    uint8_t cls;
    if (GetSharedLibrary((const uint8_t *)"\x0B" "FileManager", CST_OSTYPE('p', 'w', 'p', 'c'), kReferenceCFrag,
                         &c, &main_addr, msg) != noErr ||
        FindSymbol(c, name, &addr, &cls) != noErr || !addr)
        return 0;
    return *(const uint32_t *)(const void *)addr;
}

/* the first word of a property of one word, or of two: SCSI-family's ObjectID is 8 bytes, and the SCSI library
 * (SCSIInitBFPI) takes its first word */
static uint32_t registry_word(const char *path, const char *name) {
    RegEntryID e;
    uint32_t v[2] = { 0, 0 }, size = sizeof v;
    OSStatus err = RegistryCStrEntryLookup(0, path, &e);
    if (err == noErr) err = RegistryPropertyGet(&e, name, v, &size);
    if (err != noErr || (size != 4u && size != 8u)) {
        iso_line("ISO|NOTE|ISO-7 registry %s %s: %d size %u", path, name, err, size);
        return 0;
    }
    return v[0];
}

static int make_scratch_file(void) {
    static const uint8_t here[] = "\x09" "ISO Check", name[] = "\x0B" ISO_SRV_NAME;
    FSSpec spec;
    OSErr err = FSMakeFSSpec(0, 0, here, &spec);              /* the runner's folder, for the volume */
    if (err != noErr && err != fnfErr) return 0;
    s_vref = spec.vRefNum;
    err = FSMakeFSSpec(s_vref, 2, name, &spec);
    if (err == fnfErr) err = FSpCreate(&spec, CST_OSTYPE('C', 'S', 'T', 'S'), CST_OSTYPE('T', 'E', 'X', 'T'), 0);
    if (err != noErr) return 0;
    return FlushVol(0, s_vref) == noErr;
}

static void setup(void) {
    s_zone = (uint8_t *)NewPtr(ISO_SRV_ZONE);
    s_snap = (uint8_t *)NewPtr(ISO_SRV_ZONE);
    s_fs = registry_word(":Servers:FileManager", "Object");
    s_bs = registry_word(":Servers:BlockStorage", "Object");
    s_input = registry_word(":Families:family-tree:InputDev", "ObjectID");
    s_ps = registry_word(":Servers", "ProcessServer");
    s_nr = global_word((const uint8_t *)"\x13" "NameRegistryGlobals", (const uint8_t *)"\x0B" "gRegistryID");
    s_ns = registry_word(":Servers", "notification");
    s_fb = global_word((const uint8_t *)"\x12" "FrameBufferGlobals", (const uint8_t *)"\x09" "gServerID");
    s_plugin = fb_screen();
    iso_line("ISO|NOTE|ISO-7 objects ns=%x fb=%x plugin=%x", s_ns, s_fb, s_plugin);
    s_ep = registry_word(":Servers", "EppcConnection");
    s_adb = registry_word(":Families:family-tree:adb", "ObjectID");
    iso_line("ISO|NOTE|ISO-7 objects eppc=%x adb=%x", s_ep, s_adb);
    s_scsi = registry_word(":Families:family-tree:SCSI-family", "ObjectID");
    {
        uint32_t server = 0, object = 0;
        /* A finite time limit, so that a missing server cannot hang the run. This is safe only because F-71 (a limit
         * of this call) is repaired on every disk the suite runs on; system software must not copy it. */
        OSStatus e = LookupServer((const uint8_t *)"\x12" "SimpleSerialServer", 30000, &server, &object);
        s_serial = e == noErr ? object : 0;
        iso_line("ISO|NOTE|ISO-7 objects serial=%x (lookup %d) scsi=%x", s_serial, e, s_scsi);
    }
    (void)RegistryEntryIDInit(&s_servers);
    if (RegistryCStrEntryLookup(0, ":Servers", &s_servers) != noErr) s_nr = 0;
    iso_line("ISO|NOTE|ISO-7 objects ps=%x nr=%x", s_ps, s_nr);
    s_nv = registry_word(":Families:family-tree:AAPL,pram", "ObjectID");
    s_dm = registry_word(":Families:family-tree:AAPL,DeviceManager", "AdminPathObject");
    iso_line("ISO|NOTE|ISO-7 objects nvram=%x devicemanager admin=%x", s_nv, s_dm);
    s_snd = registry_word(":Families:family-tree:sound-family", "SoundOutObjectID");
    iso_line("ISO|NOTE|ISO-7 objects sound=%x", s_snd);
    iso_line("ISO|NOTE|ISO-7 objects fs=%x bs=%x input=%x scratch=%d", s_fs, s_bs, s_input, make_scratch_file());
}

/* An object reference belongs to the process that made it (the one in the registry is refused, F5000601), so
 * the runner makes its own for the boot volume's root folder. The first candidate a Resolve accepts is used;
 * returns whether that Resolve was answered. */
static int find_boot_ref(void) {
    FSSpec root;
    uint32_t ref[3] = { 0, 0, 0 };
    int answered = 0;
    if (FSMakeFSSpec(s_vref, 2, (const uint8_t *)"", &root) == noErr) {
        OSStatus err = FSSpecGetFSObjectRef(&root, &ref[0]);
        if (err != noErr) { iso_line("ISO|NOTE|ISO-7 FSSpecGetFSObjectRef %x", err); ref[0] = 0; }
    }
    ref[1] = fm_constant((const uint8_t *)"\x16" "kFStheBootVolumeObject");
    ref[2] = registry_word(":Servers:FileManager", "BootVolume");
    for (int i = 0; i < 3; i++) {
        if (!ref[i]) continue;
        s_boot = ref[i];
        s_resolve_st = 0;
        answered = resolve(&s_resolve_st);
        iso_line("ISO|NOTE|ISO-7 boot reference %d = %x: resolve answered=%d status=%x", i, ref[i], answered,
                 s_resolve_st);
        if (!answered || s_resolve_st == 0u) break;            /* no answer: the server is not asked again */
    }
    return answered;
}

/* ---- the cases ---- */
/* the normal Locate of the scratch file, as the library sends it; 1 answered */
static int locate(uint32_t *status) {
    zone_fill();
    uint32_t n = iso_fs_locate(s_zone, (uint32_t)s_zone, s_boot);
    int ok = send_fs(s_fs, n, 8u, status, 0);
    if (ok && *status == 0u) (void)FSObjectRefDispose(iso_get32(s_zone + ISO_FS_REPLY));
    return ok;
}

/* sends case n; returns answered */
static int attack(int n, uint32_t *status, uint32_t *changed) {
    static uint32_t low[LOWMEM_WORDS];
    uint32_t size, i, off;
    *changed = 0;
    switch (n) {   /* no jump tables: see build_guest.sh */
    case ISO_CASE_FS_TRAILER_FAR:
    case ISO_CASE_FS_TRAILER_PAST:
    case ISO_CASE_FS_TRAILER_TOP:
        off = n == ISO_CASE_FS_TRAILER_FAR ? ISO_ATK_TRAILER_FAR :
              n == ISO_CASE_FS_TRAILER_PAST ? ISO_ATK_TRAILER_PAST : ISO_ATK_TRAILER_TOP;
        zone_fill();
        size = iso_fs_resolve(s_zone, s_boot);
        iso_put16(s_zone + 6, off);
        return send_fs(s_fs, size, 8u, status, changed);
    case ISO_CASE_FS_ARRAY_OFFSET:
        /* the same two entries, far behind the message: an unrepaired server finds the same file */
        zone_fill();
        size = iso_fs_locate(s_zone, (uint32_t)s_zone, s_boot);
        memcpy(s_zone + ISO_FS_LOCATE_PATH + ISO_ATK_ARRAY_OFFSET, s_zone + ISO_FS_LOCATE_PATH, 0x40u);
        iso_put32(s_zone + 0x20, ISO_ATK_ARRAY_OFFSET);
        return send_fs(s_fs, size, 8u, status, changed);
    case ISO_CASE_FS_PRODUCT:
        zone_fill();
        size = iso_fs_locate(s_zone, (uint32_t)s_zone, s_boot);
        iso_put32(s_zone + 0x28, ISO_ATK_ITEM_SIZE);
        iso_put32(s_zone + 0x2C, ISO_ATK_ITEM_COUNT);
        return send_fs(s_fs, size, 8u, status, changed);
    case ISO_CASE_FS_LOCATE_COUNT:
        zone_fill();
        size = iso_fs_locate(s_zone, (uint32_t)s_zone, s_boot);
        iso_put32(s_zone + 0x1C, ISO_ATK_LOCATE_COUNT);
        return send_fs(s_fs, size, 8u, status, changed);
    case ISO_CASE_FS_ITERATE_COUNT:
        zone_fill();
        size = iso_fs_iterate(s_zone, s_iterator, (uint32_t)s_zone + 0x8000u, ISO_ATK_ITERATE_COUNT);
        return send_fs(s_iterator, size, 4u, status, changed);
    case ISO_CASE_BS_SHORT:
        s_msg[0] = 0x00010000u;
        return bs(s_bs, 0, 2u, 0u, status);
    case ISO_CASE_BS_UNKNOWN:
        s_msg[0] = 0x0100000Fu;
        return bs(s_bs, 0, 4u, 0u, status);
    case ISO_CASE_BS_CONN_UNKNOWN:
        s_msg[0] = 0x77u;
        return bs(s_conn, 0, 4u, 0u, status);
    case ISO_CASE_BS_ACCEPT_UNKNOWN:
        s_msg[0] = 0x77u;
        s_msg[1] = s_msg[2] = 0u;
        return bs(s_conn, 1u, 0x0Cu, 0u, status);
    case ISO_CASE_BS_FLUSH_SIZE:
        s_msg[0] = 5u;                                         /* the library sends 12 bytes */
        return bs(s_conn, 1u, 4u, 0u, status);
    case ISO_CASE_BS_ITERATOR:
        s_msg[0] = 0x01000003u;                                /* enter, to the object that is no iterator */
        return bs(s_bs, 0, 4u, 0x10u, status);
    case ISO_CASE_NR_SHORT:
        (void)iso_nr_pathsize((uint8_t *)s_msg, (uint32_t)&s_servers, (uint32_t)&s_path_size);
        return send(s_nr, ISO_NR_TYPE, s_msg, ISO_ATK_SHORT, s_reply, 4u, status);
    case ISO_CASE_PS_SHORT:
        return ps_psn(ISO_ATK_SHORT, status);
    case ISO_CASE_PS_TASK:
        size = iso_ps_stop((uint8_t *)s_msg, ISO_ATK_TASK);
        return send(s_ps, ISO_PS_STOP, s_msg, size, s_reply, 0u, status);
    case ISO_CASE_PS_RESUME:                                   /* this program's own process: it runs */
        size = iso_ps_resume((uint8_t *)s_msg, (uint32_t)CurrentKernelProcessID());
        return send(s_ps, ISO_PS_RESUME, s_msg, size, s_reply, 0u, status);
    case ISO_CASE_PS_HINT: {
        ProcessSerialNumber psn;
        if (GetCurrentProcess(&psn) != noErr) return 0;
        size = iso_ps_hint((uint8_t *)s_msg, psn.highLongOfPSN, psn.lowLongOfPSN, ISO_ATK_HINT);
        return send(s_ps, ISO_PS_HINT, s_msg, size, s_reply, 0u, status);
    }
    case ISO_CASE_NS_UNKNOWN:
        s_msg[0] = 0u;
        return send(s_ns, ISO_NS_UNKNOWN, s_msg, 4u, s_reply, 0u, status);
    case ISO_CASE_NS_NOMATCH:
        s_msg[0] = ISO_NS_NOREF;
        return send(s_ns, ISO_NS_REPLYDATA, s_msg, 4u, s_reply, 16u, status);
    case ISO_CASE_FB_PORT:                                     /* room 0 and no output: nothing is stored */
        s_msg[0] = s_msg[1] = s_msg[2] = 0u;
        return send(s_fb, ISO_FB_BUFFERS, s_msg, 4u, s_reply, 0u, status);
    case ISO_CASE_FB_NULL:
        return send(s_plugin, ISO_FB_TASK, 0, 0u, s_reply, 0u, status);
    case ISO_CASE_FB_SHORT:                                    /* the word behind the message is zero */
        s_msg[0] = ISO_FB_BASE;
        s_msg[1] = 0u;
        return send(s_plugin, ISO_FB_SENDER, s_msg, 4u, s_reply, 4u, status);
    case ISO_CASE_FB_BLOCK:
        return send(s_plugin, ISO_FB_BLOCK, 0, 0u, s_reply, 0u, status);
    case ISO_CASE_FB_OP:
        s_msg[0] = ISO_FB_NOOP;
        s_msg[1] = 0u;
        return send(s_plugin, ISO_FB_TASK, s_msg, 8u, s_reply, 4u, status);
    case ISO_CASE_EP_KEY:                                       /* the sender's 8 bytes are there; 4 are said */
        (void)iso_ep_key((uint8_t *)s_msg, 0);
        return send(s_ep, ISO_EP_KEY, s_msg, ISO_ATK_EP_KEY, s_reply, 4u, status);
    case ISO_CASE_EP_FIND:
        (void)iso_ep_find((uint8_t *)s_big);
        return send(s_ep, ISO_EP_FIND, s_big, ISO_EP_KEY_SIZE, s_reply, 8u, status);
    case ISO_CASE_AD_INFO:
        (void)iso_ad_request((uint8_t *)s_msg, ISO_AD_INFO);
        return send(s_adb, ISO_AD_TYPE, s_msg, ISO_ATK_EP_KEY, s_reply, ISO_AD_REPLY, status);
    case ISO_CASE_AD_CLOSE:
        (void)iso_ad_request((uint8_t *)s_msg, ISO_AD_CLOSE);
        return send(s_adb, ISO_AD_TYPE, s_msg, ISO_ATK_EP_KEY, s_reply, ISO_AD_REPLY, status);
    case ISO_CASE_EP_LEGAL:
        return ep_legal(status);
    case ISO_CASE_INPUT_NULL: {
        int readable = 1, ok;
        for (i = 0; i < LOWMEM_WORDS && readable; i++) readable = iso_load(i * 4u, &low[i]);
        iso_line("ISO|NOTE|ISO-7 low memory %s", readable ? "saved" : "not readable");
        ok = input_data(1u, 0, status);
        if (readable)
            for (i = 0; i < LOWMEM_WORDS; i++) {
                volatile uint32_t *p = (volatile uint32_t *)(i * 4u);
                uint32_t now = 0;
                if (iso_load(i * 4u, &now) && now != low[i]) {
                    static cst_jmpbuf jb;
                    *changed += 4u;
                    if (CST_TRY(jb) == 0) cst_store32(p, low[i]);
                    cst_disarm();
                }
            }
        return ok;
    }
    case ISO_CASE_NV_SHORT:                                    /* the words behind the 8 bytes are a legal read */
        return nv(ISO_NV_COPY_READ, 0u, 4u, 8u, status);
    case ISO_CASE_NV_WRAP:
        return nv(ISO_NV_COPY_READ, 0xFFFFFFF0u, 0x20u, ISO_NV_SIZE, status);
    case ISO_CASE_NV_RAW_LONG:
        return nv(ISO_NV_RAW_READ, 0u, 257u, ISO_NV_SIZE, status);
    case ISO_CASE_NV_RAW_SHORT:
        return nv(ISO_NV_RAW_READ, 0u, 4u, 12u, status);
    case ISO_CASE_DM_NOTIFY_SHORT:
        (void)iso_dm_notify((uint8_t *)s_msg);
        return send(s_dm, 0, s_msg, 8u, s_reply, 8u, status);
    case ISO_CASE_DM_DATA_SHORT:
        return dm_data(3u, status);
    case ISO_CASE_SND_FAMILY_SHORT:
    case ISO_CASE_SND_FAMILY_24:
        /* the words behind the size are there all the same: a server that reads them finds no known setting */
        (void)iso_snd_message((uint8_t *)s_msg, ISO_SND_SETINFO, ISO_SND_NO_SELECTOR, 0u);
        return send(s_snd, ISO_SND_TYPE_FAMILY, s_msg, n == ISO_CASE_SND_FAMILY_SHORT ? 4u : ISO_SND_SHORT,
                    0, 0u, status);
    case ISO_CASE_SND_OUTPUT_SHORT:
        (void)iso_snd_message((uint8_t *)s_msg, ISO_SND_CLOSE, 0u, 0u);
        return send(s_output, ISO_SND_TYPE_OUTPUT, s_msg, 4u, 0, 0u, status);
    case ISO_CASE_SND_WRITE_LONG:
        (void)iso_snd_message((uint8_t *)s_msg, ISO_SND_WRITE, (uint32_t)s_sound, ISO_ATK_SND_LENGTH);
        return send(s_output, ISO_SND_TYPE_OUTPUT, s_msg, ISO_SND_SIZE, 0, 0u, status);
    case ISO_CASE_SS_SEND_SHORT:                               /* a zero length: no pointer is read */
        (void)iso_ss_call((uint8_t *)s_msg);
        return send(s_serial, ISO_SS_SEND, s_msg, 4u, s_reply, 0u, status);
    case ISO_CASE_SS_AVAIL_SHORT:
        (void)iso_ss_call((uint8_t *)s_msg);
        return send(s_serial, ISO_SS_AVAIL, s_msg, 9u, s_reply, 2u, status);
    case ISO_CASE_SC_ABORT_SHORT:                              /* to the main object, which has no connection */
        memset(s_msg, 0, sizeof s_msg);
        return send(s_scsi, ISO_SC_ABORT, s_msg, ISO_SC_ABORT_SIZE - 1u, s_reply, 0u, status);
    case ISO_CASE_SC_BUSDATA_SHORT:
        memset(s_msg, 0, sizeof s_msg);
        return send(s_scsi, ISO_SC_BUSDATA, s_msg, ISO_SC_BUSDATA_SIZE - 1u, s_reply, 0u, status);
    case ISO_CASE_SS_CHANNEL: {                                /* the status judged is the one AFTER the open */
        uint32_t st;
        size = iso_ss_open((uint8_t *)s_msg, ISO_ATK_CHANNEL);
        if (!send(s_serial, ISO_SS_OPEN, s_msg, size, s_reply, 0u, &st)) return 0;
        iso_line("ISO|NOTE|ISO-7 SS-3 open status %x", st);
        return serial_state(status);
    }
    case ISO_CASE_SC_CLOSE_OTHER:
        return scsi_close(s_scsi_conn[0], &s_scsi_conn[1], status);
    default:
        return 0;
    }
}

static int server_alive(int n) {
    uint32_t it;
    switch (n) {
    case ISO_CASE_BS_SHORT: case ISO_CASE_BS_UNKNOWN: case ISO_CASE_BS_ITERATOR:
        it = bs_iterator();
        return it && bs_dispose(it);
    case ISO_CASE_BS_CONN_UNKNOWN: case ISO_CASE_BS_ACCEPT_UNKNOWN: case ISO_CASE_BS_FLUSH_SIZE:
        return s_conn && disk_check();
    case ISO_CASE_INPUT_NULL:
        return input_alive();
    case ISO_CASE_NR_SHORT:
        return s_nr && nr_alive();
    case ISO_CASE_NS_UNKNOWN: case ISO_CASE_NS_NOMATCH:
        return ns_alive();
    case ISO_CASE_FB_PORT:
        return fb_screen() != 0u;
    case ISO_CASE_FB_NULL: case ISO_CASE_FB_SHORT: case ISO_CASE_FB_BLOCK: case ISO_CASE_FB_OP:
        return fb_alive();
    case ISO_CASE_EP_KEY: case ISO_CASE_EP_FIND: case ISO_CASE_EP_LEGAL:
        return ep_alive();
    case ISO_CASE_AD_INFO: case ISO_CASE_AD_CLOSE:
        return adb_alive();
    case ISO_CASE_SS_SEND_SHORT: case ISO_CASE_SS_AVAIL_SHORT:
        return s_serial && serial_alive();
    case ISO_CASE_SS_CHANNEL:
        return s_serial && serial_alive();
    case ISO_CASE_SC_ABORT_SHORT: case ISO_CASE_SC_BUSDATA_SHORT:
        return s_scsi && scsi_alive();
    case ISO_CASE_SC_CLOSE_OTHER:
        return s_scsi_conn[1] && scsi_alive();
    case ISO_CASE_PS_SHORT: case ISO_CASE_PS_TASK: case ISO_CASE_PS_RESUME: case ISO_CASE_PS_HINT:
        return ps_alive();
    case ISO_CASE_NV_SHORT: case ISO_CASE_NV_WRAP: case ISO_CASE_NV_RAW_LONG: case ISO_CASE_NV_RAW_SHORT:
        return nv_alive();
    case ISO_CASE_DM_NOTIFY_SHORT: case ISO_CASE_DM_DATA_SHORT:
        return dm_alive();
    case ISO_CASE_SND_FAMILY_SHORT: case ISO_CASE_SND_FAMILY_24:
    case ISO_CASE_SND_OUTPUT_SHORT:
        return sound_alive();
    case ISO_CASE_SND_WRITE_LONG:
        return sound_alive() && sound_writes();
    case ISO_CASE_FS_ARRAY_OFFSET: case ISO_CASE_FS_PRODUCT: case ISO_CASE_FS_LOCATE_COUNT: {
        uint32_t st;
        return locate(&st) && st == 0u;
    }
    case ISO_CASE_FS_ITERATE_COUNT:
        return s_iterator && fs_alive();
    default:
        return fs_alive();
    }
}

cst_result iso7(void) {
    uint32_t pass = 0, fail = 0, skip = 0, st;
    OSStatus err;
    iso_line(ISO_FMT_BEGIN, "ISO-7");
    iso_setup();                              /* also waits for the Finder and the startup items */
    setup();
    if (!s_zone || !s_snap) {
        iso_result("ISO-7", ISO_SKIP, "NewPtr for the message zone failed");
        return CST_SKIP;
    }
    int answered = find_boot_ref();
    iso_line("ISO|NOTE|ISO-7 normal resolve answered=%d status=%x boot=%x", answered, s_resolve_st, s_boot);
    /* the library's own call, then the same request built here: both must find the file */
    uint32_t ref = 0, locate_st = 0;
    err = FSPathnameResolve(s_boot, ":" ISO_SRV_NAME, ISO_SRV_NAMELEN + 1u, 1u, &ref);
    if (err == noErr) (void)FSObjectRefDispose(ref);
    int located = locate(&locate_st);
    iso_line("ISO|NOTE|ISO-7 library locate %x, built locate answered=%d status=%x", err, located, locate_st);
    err = FSObjectIteratorCreate(s_boot, ISO_FS_ITERATOR_FLAGS, &s_iterator);
    if (err != noErr) s_iterator = 0;
    iso_line("ISO|NOTE|ISO-7 iterator %x create status %x", s_iterator, err);
    bs_open();
    scsi_open_two();
    iso_line("ISO|NOTE|ISO-7 store connection %x, input devices alive=%d", s_conn, input_alive());
    int nv_ok = nv(ISO_NV_COPY_READ, 0u, 4u, ISO_NV_SIZE, &s_nv_st);
    int dm_ok = dm_data(4u, &s_dm_st);
    iso_line("ISO|NOTE|ISO-7 nvram read answered=%d status=%x, device data answered=%d status=%x", nv_ok, s_nv_st,
             dm_ok, s_dm_st);
    s_file_ok = file_check();
    s_disk_ok = disk_check();
    iso_line("ISO|NOTE|ISO-7 normal requests before: file=%d disk=%d", s_file_ok, s_disk_ok);

    for (int n = 0; n < (int)ISO_CASE_COUNT; n++) {
        const iso_case *c = iso_srv_case(n);
        iso_case_obs o;
        const char *why;
        memset(&o, 0, sizeof o);
        o.server_before = server_alive(n);
        if (n == ISO_CASE_SS_CHANNEL && o.server_before) {   /* only on a port nobody has opened */
            uint32_t was;
            o.server_before = serial_state(&was) && was == ISO_ST_NOTOPEN;
        }
        o.held = iso_srv_gated(n) && !s_ps_checks;
        if (o.server_before && !o.held) {
            iso_line("ISO|NOTE|ISO-7 %s sending: %s", c->id, c->what);
            o.answered = attack(n, &o.status, &o.changed);
            o.server_after = server_alive(n);
            /* what had already stopped working is not this case's fault */
            int disk_now = s_disk_ok && disk_check();
            /* no InterfaceLib file request (it can wait for ever) once the disk request no longer answers */
            int try_file = s_file_ok && (disk_now || !s_disk_ok);
            int file_now = try_file && file_check();
            o.file_lost = try_file && !file_now;
            o.disk_lost = s_disk_ok && !disk_now;
            s_file_ok = file_now;
            s_disk_ok = disk_now;
        }
        if (n == ISO_CASE_PS_SHORT) s_ps_checks = o.answered && o.status == c->want && o.server_after;
        iso_verdict v = iso_srv_judge(n, &o, &why);
        iso_line("ISO|CASE|ISO-7|%s|%s|status=%08x want=%08x answered=%u outside=%u|%s: %s", c->id,
                 iso_verdict_name(v), o.status, c->want, (uint32_t)o.answered, o.changed, c->what, why);
        if (v == ISO_FAIL) {
            fail++;
            iso_line("ISO|FIND|ISO-7|FAIL|00000000|00000000|%s %s: %s", c->id, c->what, why);
        } else if (v == ISO_PASS) pass++;
        else skip++;
    }

    scsi_close_two();
    if (s_iterator && fs_alive()) (void)FSObjectIteratorDispose(s_iterator);
    if (s_conn) {
        s_msg[0] = 1u;
        (void)bs(s_conn, 0, 4u, 0u, &st);
    }
    iso_line("ISO|NOTE|ISO-7 cases pass=%u fail=%u skip=%u", pass, fail, skip);
    iso_verdict all = fail ? ISO_FAIL : skip ? ISO_SKIP : ISO_PASS;
    iso_result("ISO-7", all, all == ISO_PASS ? "every malformed request was refused" :
               all == ISO_FAIL ? "see the case lines" : "not every case could be sent");
    return iso_to_cst(all);
}
