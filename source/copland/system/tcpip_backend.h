/* ---------------------------------------------------------------------------------------------------
 * tcpip_backend.h: the TcBackend of the TCP/IP panel (network plan step 4) and the start-up decision (step 5). Header only, C99.
 *
 * Two layers.
 *  1. PORTABLE (always): TbOs is the table of operating-system calls (settings file, process list, quit event, launch, status, clock); tb_make() turns it into the
 *     TcBackend the panel logic (tcpip_settings.h) calls: ports / switch_on / switch_off / get. Host-tested with a fake TbOs (tests/net/panel/tcpip_backend_tests.c).
 *  2. GUEST GLUE (only with TB_GUEST_GLUE defined before the include): TbOs over the Toolbox and OTInetClientLib (CNetOpen/CNetStatus). The includer declares OSErr, Boolean and
 *     FSSpec first (as settings_files.h asks). OTInetClientLib is NOT imported: it is looked up at run time (GetSharedLibrary/FindSymbol, then CallUniversalProc), so a program that
 *     includes this still starts on a Mac without that library (Beige G3): tb_guest_open() then returns -1 and ports() is 0. The Toolbox calls used (process list, Apple event,
 *     launch, shared library, universal procedures) are declared here unless TB_NO_TOOLBOX_DECLS is defined (then the includer has them: the prototypes of shutdown_helper.c and
 *     panel_kit.h, with TbPsn/TbPInfo/TbAEDesc/TbLaunch layout-compatible with its own types).
 *
 * What the callbacks do (design decisions):
 *   switch_on(settings): (never waits) writes the settings file (the holder reads ITS settings from that file, nothing else), starts the holder program (LaunchApplication of
 *                        "TCP/IP Holder" in the System Folder found by FindFolder('macs') - ":Mac OS Folder:", beside Shut Down Helper; background only, creator 'TCPh') unless one
 *                        is already there, and returns (the one exception: a holder that reported FAILED stays resident; it is quit first, with the bounded wait of switch_off, TC_E_STOP if it stays). The panel polls get(); tc_view() shows STARTING, then Connected, or FAILED with the holder's reason, or TC_E_START when nothing
 *                        was seen for 10 s (TC_START_WAIT_S).
 *   switch_off:          sends the holder the 'quit' event (the same event Shut Down sends; the holder does IFACE_DOWN with release and closes) and waits up to 5 s for the
 *                        process to be gone, calling wait() meanwhile: the panel's wait pumps ITS events (TbGuest.pump), so its windows redraw and its own quit is taken. No holder running: 0 (nothing to stop). Still there after 5 s: TC_E_STOP.
 *   get:                 STATUS_GET into TcInfo (have = 0 when the module cannot be asked).
 *   ports:               1 when the network module answers STATUS_GET (the holder reports TC_E_NO_ETHERNET itself on a Mac without a usable port), else 0 (none: no library / module unreachable); -1 = not known yet (first reply still out): Connect goes on.
 * A holder is never started a second time: tc_connect() asks get() first, and switch_on() asks again.
 * Start-up (step 5): tb_startup() reads the settings file and starts the holder ONLY when the file says connect=ethernet and the settings are valid (th_should_start); no file,
 * connect=off or a bad file: nothing happens, the stack sends nothing (OFF after a fresh install).
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_TCPIP_BACKEND_H
#define COPLAND_TCPIP_BACKEND_H

#include "tcpip_holder_logic.h"

#define TB_STOP_WAIT_TICKS    (5u * 60u)    /* the holder gone after 'quit' (the same bound as Shut Down's) */
#define TB_POLL_TICKS         15u

/* The status request that never holds a window (12-26): started, then looked at ONCE per tb_get call. State of the one request in flight. */
#define TB_STATUS_ABANDON_TICKS (5u * 60u)   /* a request without an answer this long is given up (its late answer is dropped by its cookie) and a new one is sent */
#define TB_STATUS_STALE_TICKS   (3u * 60u)   /* the last good answer is shown for this long while a request is pending; after that: no answer */
typedef struct TbStatusState {
    int      pending;                        /* a request is in flight: the panel can show 'no answer' while this is 1 and have = 0 */
    uint32_t cookie, t_start;
    int      last_valid;
    int      err;                            /* the last begin / poll failed (no library, module unreachable): 'none', not 'not known yet' */
    uint32_t t_last;
    TcInfo   last;
    unsigned begins, abandoned, transient;              /* counters (tests) */
} TbStatusState;

typedef struct TbOs {
    void *ctx;
    TbStatusState *async;                                         /* NULL: `status` below is asked synchronously */
    int      (*status_begin)(void *ctx, uint32_t *cookie);        /* send STATUS_GET, never waits; 0 = sent, 1 = cannot be sent right now (no buffer, stream busy: try again, NOT 'none'), <0 = cannot ever (no library, no handle) */
    int      (*status_poll)(void *ctx, uint32_t cookie, TcInfo *i);   /* looks once: 0 = answer in *i (have set), 1 = not yet, <0 = error */
    int      (*save_settings)(void *ctx, const TcSettings *s);   /* write "TCP/IP Preferences"; 0 or nonzero */
    int      (*load_settings)(void *ctx, TcSettings *s);          /* read it (tc_load; defaults without a file); 0 when a file was read */
    int      (*status)(void *ctx, TcInfo *i);                     /* STATUS_GET; 0 = answered (i->have set by the callee) */
    int      (*holder_running)(void *ctx);                        /* a process with the creator 'TCPh' exists: 1 / 0 / negative = cannot tell */
    int      (*launch_holder)(void *ctx);                         /* LaunchApplication; 0 or an error */
    int      (*quit_holder)(void *ctx);                           /* send 'quit' to the holder: 0 sent, 1 none running, negative error */
    void     (*wait)(void *ctx, uint32_t ticks);                  /* give time to other programs for about `ticks`, then return */
    uint32_t (*ticks)(void *ctx);                                 /* TickCount() */
} TbOs;

/* Every TbOs member must be set (or the whole struct zeroed first): async / status_begin / status_poll may be 0. */
TC_FN void tb_zero_info(TcInfo *i)
{
    unsigned char *p = (unsigned char *)i;
    size_t k;
    for (k = 0; k < sizeof *i; k++) p[k] = 0;
}

/* a copy without a memcpy call (freestanding PowerPC builds have none) */
TC_FN void tb_copy_info(TcInfo *to, const TcInfo *from)
{
    volatile unsigned char *d = (volatile unsigned char *)to;
    const unsigned char *f = (const unsigned char *)from;
    size_t k;
    for (k = 0; k < sizeof *to; k++) d[k] = f[k];
}

TC_FN int tb_get(void *ctx, TcInfo *info)
{
    const TbOs *os = (const TbOs *)ctx;
    TbStatusState *a = os->async;
    tb_zero_info(info);
    if (a != 0 && os->status_begin != 0 && os->status_poll != 0 && os->ticks != 0) {
        uint32_t now = os->ticks(os->ctx);
        int r;
        if (!a->pending) {
            { int b = os->status_begin(os->ctx, &a->cookie);
              if (b < 0) { info->have = 0; a->last_valid = 0; a->err = 1; return -1; }                  /* never possible: 'none' */
              if (b > 0) { a->err = 0; a->transient++; if (a->last_valid && now - a->t_last < TB_STATUS_STALE_TICKS) { tb_copy_info(info, &a->last); return 0; } info->have = 0; return -1; }   /* not now: unknown, tried again at the next call */
            }
            a->err = 0;
            a->pending = 1; a->t_start = now; a->begins++;
        }
        r = os->status_poll(os->ctx, a->cookie, info);
        if (r == 0) { a->pending = 0; a->err = 0; tb_copy_info(&a->last, info); a->last_valid = 1; a->t_last = now; return 0; }
        if (r < 0) { a->pending = 0; a->err = 1; a->last_valid = 0; tb_zero_info(info); info->have = 0; return -1; }
        if (now - a->t_start >= TB_STATUS_ABANDON_TICKS) { a->pending = 0; a->abandoned++; }   /* the next call sends a new request */
        if (a->last_valid && now - a->t_last < TB_STATUS_STALE_TICKS) { tb_copy_info(info, &a->last); return 0; }
        tb_zero_info(info); info->have = 0;
        return -1;
    }
    if (os->status(os->ctx, info) != 0) { info->have = 0; return -1; }
    return 0;
}

/* Three answers (12-26, net43bk): 1 = the module answered; 0 = none (no library, the module cannot be reached, or it answered "no"); -1 = NOT KNOWN YET (a request is out, no
 * reply, no error). Only a real reply or a missing library may give "none". */
TC_FN int tb_ports(void *ctx)
{
    const TbOs *os = (const TbOs *)ctx;
    TcInfo i;
    if (tb_get(ctx, &i) == 0 && i.have) return 1;
    if (os->async != 0 && !os->async->err) return -1;
    return 0;
}

TC_FN int tb_holder_alive(const TbOs *os, const TcInfo *i)
{
    return os->holder_running(os->ctx) > 0 || (i->have && (i->on || i->holder_state == TC_HS_STARTING || i->holder_state == TC_HS_RUNNING || i->holder_state == TC_HS_SLEEPING));
}

TC_FN int tb_switch_off(void *ctx)
{
    const TbOs *os = (const TbOs *)ctx;
    uint32_t t0, now;
    int q = os->quit_holder(os->ctx);
    if (q > 0) return TC_OK;                       /* no holder: nothing to stop */
    if (q < 0) return TC_E_STOP;
    for (t0 = os->ticks(os->ctx);;) {
        if (os->holder_running(os->ctx) == 0) return TC_OK;
        now = os->ticks(os->ctx);
        if (now - t0 >= TB_STOP_WAIT_TICKS) return TC_E_STOP;
        os->wait(os->ctx, TB_POLL_TICKS);
    }
}


/* Returns as soon as the holder is launched (or was already there): nothing waits here, so no window looks frozen. The panel's poll shows STARTING; tc_view ends it with
 * TC_E_START when no sign of the holder comes within TC_START_WAIT_S, and with the holder's own reason when it reports FAILED. */
TC_FN int tb_switch_on(void *ctx, const TcSettings *s)
{
    const TbOs *os = (const TbOs *)ctx;
    TcInfo i;
    if (os->save_settings(os->ctx, s) != 0) return TC_E_START;
    (void)tb_get(ctx, &i);
    if (i.have && i.holder_state == TC_HS_FAILED && !i.on && os->holder_running(os->ctx) > 0) {   /* a holder that failed stays resident (it keeps its reason visible until a quit): it is quit first, never a second one beside it */
        if (tb_switch_off(ctx) != TC_OK) return TC_E_STOP;                  /* still there after TB_STOP_WAIT_TICKS: the existing stop error, nothing launched */
        i.have = 0;
    }
    if (!tb_holder_alive(os, &i)) {                 /* two quick clicks: the second finds the process of the first (LaunchApplication returns with the process made) */
        if (os->launch_holder(os->ctx) != 0) return TC_E_START;
    }
    return TC_OK;
}

TC_FN void tb_make(TcBackend *b, const TbOs *os)
{
    b->ctx = (void *)os;
    b->ports = tb_ports;
    b->switch_on = tb_switch_on;
    b->switch_off = tb_switch_off;
    b->get = tb_get;
}

/* Step 5: called by Control Panels Startup. 1 = the holder was started, 0 = nothing to do (settings say off / no file / bad file / a holder is already there), -1 = start failed. */
TC_FN int tb_startup(const TbOs *os)
{
    TcSettings s;
    TcInfo i;
    tc_defaults(&s);
    (void)os->load_settings(os->ctx, &s);
    if (!th_should_start(&s)) return 0;
    (void)tb_get((void *)os, &i);
    if (tb_holder_alive(os, &i)) return 0;
    return os->launch_holder(os->ctx) == 0 ? 1 : -1;
}

/* ===================================================================================== guest glue (PowerPC / Copland only) */
#ifdef TB_GUEST_GLUE
#include "dnrcalls.h"
#include "settings_files.h"

typedef struct { uint32_t hi, lo; } TbPsn;
typedef struct { uint32_t length; uint8_t *name; uint32_t rest[13]; } TbPInfo;     /* 60 bytes; rest[3] = signature (as debugger_switch.c / control_panels_startup.c) */
typedef struct { uint32_t descriptorType; void *dataHandle; } TbAEDesc;
typedef struct { uint32_t reserved1; uint16_t reserved2, launchBlockID; uint32_t launchEPBLength; uint16_t launchFileFlags, launchControlFlags; FSSpec *launchAppSpec;
                 uint32_t launchProcessSN[2]; uint32_t launchPreferredSize, launchMinimumSize, launchAvailableSize; void *launchAppParameters; } TbLaunch;
#ifndef TB_NO_TOOLBOX_DECLS
extern OSErr GetNextProcess(TbPsn *psn);
extern OSErr GetProcessInformation(const TbPsn *psn, TbPInfo *info);
extern OSErr LaunchApplication(TbLaunch *launchParams);
extern OSErr AECreateDesc(uint32_t type, const void *data, int32_t size, TbAEDesc *desc);
extern OSErr AEDisposeDesc(TbAEDesc *desc);
extern OSErr AECreateAppleEvent(uint32_t eventClass, uint32_t eventID, const TbAEDesc *target, int16_t returnID, int32_t transactionID, TbAEDesc *event);
extern OSErr AEPutAttributePtr(TbAEDesc *event, uint32_t keyword, uint32_t type, const void *data, int32_t size);
extern OSErr AESend(const TbAEDesc *event, TbAEDesc *reply, int32_t mode, int16_t priority, int32_t timeOut, void *idleProc, void *filterProc);
#ifndef TB_NO_EVENT_DECLS   /* define it when panel_kit.h (WaitNextEvent, TickCount) is included: the prototypes differ in the event type */
extern uint8_t WaitNextEvent(uint16_t mask, void *event, uint32_t sleep, void *mouseRgn);
extern uint32_t TickCount(void);
#endif
extern OSErr GetSharedLibrary(const uint8_t *libName, uint32_t arch, uint32_t loadFlags, uint32_t *connID, void **mainAddr, uint8_t *errName);
extern OSErr FindSymbol(uint32_t connID, const uint8_t *symName, void **symAddr, uint8_t *symClass);
extern void *NewRoutineDescriptor(void *proc, uint32_t procInfo, int8_t isa);
extern int32_t CallUniversalProc(void *upp, uint32_t procInfo, ...);
#endif

#define TB_HOLDER_NAME  "\x0d" "TCP/IP Holder"                 /* in the system folder (":Mac OS Folder:") */
#define TB_HOLDER_SIGNATURE 0x54435068u                        /* 'TCPh' */

typedef struct TbGuest {
    void *dnr;                                  /* the CNetOpen handle the program keeps (the panel keeps ONE while its window is open); NULL: opened and closed per call */
    void *up_open, *up_close, *up_status, *up_start, *up_poll;       /* OTInetClientLib's CNetOpen / CNetClose / CNetStatus as universal procedures (tb_guest_bind) */
    int bound;
    TbStatusState status_state;                 /* the one status request in flight (tb_guest_os points TbOs.async here) */
    void (*pump)(const void *event);            /* the panel's event handler: every event WaitNextEvent returns while this backend waits (switch-off, <= 5 s) goes to it; may be NULL */
} TbGuest;
enum { TBG_PROC_OPEN = 0xF1, TBG_PROC_CLOSE = 0xC1, TBG_PROC_STATUS = 0x3F1, TBG_PROC_START = 0x3F1, TBG_PROC_POLL = 0xFF1 };   /* C stack-based: long f(long*); void f(long); long f(long, long) */

/* Looks OTInetClientLib up; 1 when all three calls were found (a Mac without the library: 0, nothing else is affected). */
static int tb_guest_bind(TbGuest *g)
{
    uint32_t lib = 0;
    void *main_address = 0, *a = 0;
    uint8_t cls = 0, err[256];
    if (g->bound) return 1;
    if (GetSharedLibrary((const uint8_t *)"\x0f" "OTInetClientLib", FOURCC('p', 'w', 'p', 'c'), 1, &lib, &main_address, err) != noErr) return 0;
    if (FindSymbol(lib, (const uint8_t *)"\x08" "CNetOpen", &a, &cls) != noErr || a == 0) return 0;
    g->up_open = NewRoutineDescriptor(a, TBG_PROC_OPEN, 1);
    if (FindSymbol(lib, (const uint8_t *)"\x09" "CNetClose", &a, &cls) != noErr || a == 0) return 0;
    g->up_close = NewRoutineDescriptor(a, TBG_PROC_CLOSE, 1);
    if (FindSymbol(lib, (const uint8_t *)"\x0a" "CNetStatus", &a, &cls) != noErr || a == 0) return 0;
    g->up_status = NewRoutineDescriptor(a, TBG_PROC_STATUS, 1);
    if (FindSymbol(lib, (const uint8_t *)"\x0f" "CNetStatusStart", &a, &cls) == noErr && a != 0) g->up_start = NewRoutineDescriptor(a, TBG_PROC_START, 1);
    if (FindSymbol(lib, (const uint8_t *)"\x0e" "CNetStatusPoll", &a, &cls) == noErr && a != 0) g->up_poll = NewRoutineDescriptor(a, TBG_PROC_POLL, 1);
    g->bound = g->up_open != 0 && g->up_close != 0 && g->up_status != 0;
    return g->bound;
}
/* The panel's open/close pair: ONE handle while the window is open. 0 = open; -1 = no library or the module cannot be reached (then ports() is 0 and the panel says so). */
static int tb_guest_open(TbGuest *g)
{
    void *h = 0;
    if (g->dnr != 0) return 0;
    if (!tb_guest_bind(g)) return -1;
    if (CallUniversalProc(g->up_open, TBG_PROC_OPEN, &h) != 0 || h == 0) return -1;
    g->dnr = h;
    return 0;
}
static void tb_guest_close(TbGuest *g)
{
    if (g->dnr != 0 && g->bound) (void)CallUniversalProc(g->up_close, TBG_PROC_CLOSE, g->dnr);
    g->dnr = 0;
    g->status_state.pending = 0; g->status_state.last_valid = 0;     /* a request still in flight dies with the provider */
}

static int tbg_find_holder(TbPsn *out)
{
    TbPsn psn;
    psn.hi = psn.lo = 0;
    while (GetNextProcess(&psn) == 0) {
        TbPInfo info;
        int k;
        info.length = 60; info.name = 0;
        for (k = 0; k < 13; k++) info.rest[k] = 0;
        if (GetProcessInformation(&psn, &info) == 0 && info.rest[3] == TB_HOLDER_SIGNATURE) { *out = psn; return 1; }
    }
    return 0;
}
static int tbg_holder_running(void *ctx) { TbPsn p; (void)ctx; return tbg_find_holder(&p); }
static int tbg_save(void *ctx, const TcSettings *s)
{
    char buf[TC_FORMAT_MAX + 1];
    size_t n;
    (void)ctx;
    n = tc_format(buf, s);
    return sf_write(TC_PREFS_NAME, buf, (int32_t)n) ? 0 : -1;
}
static int tbg_load(void *ctx, TcSettings *s)
{
    char buf[TC_FORMAT_MAX + 1];
    int32_t n;
    (void)ctx;
    n = sf_read(TC_PREFS_NAME, buf, TC_FORMAT_MAX);
    if (n <= 0) return -1;
    (void)tc_load(buf, (size_t)n, s);
    return 0;
}
static int tbg_status(void *ctx, TcInfo *i)
{
    TbGuest *g = (TbGuest *)ctx;
    DnrcStatus ds;
    int opened = 0;
    if (g->dnr == 0) { if (tb_guest_open(g) != 0) return -1; opened = 1; }
    if (CallUniversalProc(g->up_status, TBG_PROC_STATUS, g->dnr, &ds) != 0) { if (opened) tb_guest_close(g); return -1; }
    if (opened) tb_guest_close(g);
    i->have = 1; i->on = (int)ds.on; i->flags = ds.flags; i->ip = ds.ip; i->mask = ds.mask; i->gw = ds.gateway; i->dns0 = ds.dns0; i->dns1 = ds.dns1; i->lease_s = ds.lease_s;
    i->mtu = (uint16_t)ds.mtu; i->dhcp_state = ds.dhcp_state; i->holder_state = ds.holder_state; i->holder_error = ds.holder_error;
    { int k; for (k = 0; k < 6; k++) i->mac[k] = ds.mac[k]; }
    return 0;
}
static void tbg_fill(TcInfo *i, const DnrcStatus *ds)
{
    i->have = 1; i->on = (int)ds->on; i->flags = ds->flags; i->ip = ds->ip; i->mask = ds->mask; i->gw = ds->gateway; i->dns0 = ds->dns0; i->dns1 = ds->dns1; i->lease_s = ds->lease_s;
    i->mtu = (uint16_t)ds->mtu; i->dhcp_state = ds->dhcp_state; i->holder_state = ds->holder_state; i->holder_error = ds->holder_error;
    { int k; for (k = 0; k < 6; k++) i->mac[k] = ds->mac[k]; }
}
/* The asynchronous pair: needs the handle the panel keeps open (tb_guest_open) and a library that has CNetStatusStart/Poll. */
static int tbg_status_begin(void *ctx, uint32_t *cookie)
{
    TbGuest *g = (TbGuest *)ctx;
    if (g->dnr == 0 || !g->bound || g->up_start == 0 || g->up_poll == 0) return -1;
    return CallUniversalProc(g->up_start, TBG_PROC_START, g->dnr, cookie) == 0 ? 0 : 1;      /* the library is there: a refusal now (no buffer, stream just opening) is not 'none' */
}
static int tbg_status_poll(void *ctx, uint32_t cookie, TcInfo *i)
{
    TbGuest *g = (TbGuest *)ctx;
    DnrcStatus ds;
    int32_t r = CallUniversalProc(g->up_poll, TBG_PROC_POLL, g->dnr, cookie, &ds);
    if (r == 1) return 1;
    if (r != 0) return -1;
    tbg_fill(i, &ds);
    return 0;
}
static int tbg_launch(void *ctx)
{
    static TbLaunch block;                    /* zero, without a memset */
    static FSSpec spec;
    int16_t vref;
    int32_t dir;
    (void)ctx;
    if (tbg_holder_running(0) > 0) return 0;                  /* two quick clicks: only one holder may live */
    if (FindFolder(kOnSystemDisk, FOURCC('m', 'a', 'c', 's'), 0, &vref, &dir) != noErr || FSMakeFSSpec(vref, dir, (const uint8_t *)TB_HOLDER_NAME, &spec) != noErr) return -1;
    block.launchBlockID = 0x4C43;             /* 'LC' extended block */
    block.launchEPBLength = 32;
    block.launchControlFlags = 0x4000 | 0x0800;   /* launchContinue | launchNoFileFlags: this program goes on */
    block.launchAppSpec = &spec;
    return LaunchApplication(&block) == noErr ? 0 : -1;
}
static int tbg_quit(void *ctx)
{
    TbPsn psn;
    TbAEDesc target, event, reply;
    uint32_t level = FOURCC('a', 'l', 'w', 'i');
    OSErr err;
    (void)ctx;
    if (!tbg_find_holder(&psn)) return 1;
    reply.descriptorType = 0; reply.dataHandle = 0;
    if (AECreateDesc(FOURCC('p', 's', 'n', ' '), &psn, (int32_t)sizeof psn, &target) != noErr) return -1;
    err = AECreateAppleEvent(FOURCC('a', 'e', 'v', 't'), FOURCC('q', 'u', 'i', 't'), &target, -1, 0, &event);
    (void)AEDisposeDesc(&target);
    if (err != noErr) return -1;
    err = AEPutAttributePtr(&event, FOURCC('i', 'n', 't', 'e'), FOURCC('e', 'n', 'u', 'm'), &level, 4);     /* as Shut Down does: the attribute counts in D11E4 */
    if (err == noErr) err = AESend(&event, &reply, 0x31 /* kAENoReply | kAEAlwaysInteract */, 0, -1, 0, 0);
    (void)AEDisposeDesc(&event);
    return err == noErr ? 0 : -1;
}
static void tbg_wait(void *ctx, uint32_t ticks)
{
    TbGuest *g = (TbGuest *)ctx;
    uint16_t ev[10];                              /* EventRecord, 16 bytes with room */
    uint32_t t0 = TickCount();
    while (TickCount() - t0 < ticks)
        if (WaitNextEvent(0xFFFF, ev, 6, 0) && g != 0 && g->pump != 0) g->pump(ev);
}
static uint32_t tbg_ticks(void *ctx) { (void)ctx; return TickCount(); }

/* The TbOs of this program; `g` outlives it. */
static void tb_guest_os(TbOs *os, TbGuest *g)
{
    os->ctx = g;
    os->async = &g->status_state; os->status_begin = tbg_status_begin; os->status_poll = tbg_status_poll;
    os->save_settings = tbg_save; os->load_settings = tbg_load; os->status = tbg_status; os->holder_running = tbg_holder_running;
    os->launch_holder = tbg_launch; os->quit_holder = tbg_quit; os->wait = tbg_wait; os->ticks = tbg_ticks;
}
#endif /* TB_GUEST_GLUE */

#endif
