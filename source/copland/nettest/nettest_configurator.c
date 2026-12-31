/* ---------------------------------------------------------------------------------------------------
 * nettest_configurator.c - OTNetConfiguratorLib, the "do-nothing test" configurator library for Open
 * Transport work in D11E4 (TCP/IP preparation, Beta B4). Freestanding C99.
 *
 * What it is for: D11E4's OTConfigScan (inside OpenTransportLib) loads exactly one configurator library
 * by a name stored in its data: "OTATalkConfiguratorLib". The test patches that one name to
 * "OTNetConfiguratorLib" (tools: source/copland/nettest/make_nettest_image.sh). This library is then
 * what OTConfigScan loads. It
 *   - loads Apple's OTATalkConfiguratorLib itself (Code Fragment Manager) and passes everything to it,
 *     so AppleTalk keeps working exactly as before;
 *   - prints one line each time OT asks it something ("NETTEST: ..."), and answers "not mine" (0) for
 *     every protocol name that Apple's library does not claim.
 * v2 (round 2): the library now CLAIMS exactly one name, "nettest" (match returns 1 on both passes when
 * Apple's library does not claim it); "tcp" and every other name stay declined (control). create() for a
 * claimed name logs the 12-byte descriptor and 64 bytes of memory and returned 0 without building anything.
 * v3 (round 4): create() stores a configurator OBJECT into *desc (desc[0]; contract in
 * design note CONFIGURATOR_CONTRACT): a plain-C object whose first word is a vtable of
 * transition vectors, slots +0 .. +40 (Apple's TOTConfigurator layout, read from OTATalkControllerLib):
 *   +4 dtor, +8 PowerUpdate, +12 Configure(cfg), +16 CreateStream(cfg, flags, proc, ref); every call is logged.
 * CreateStream opens the STREAMS path "nettest" with OTStreamOpen (OTNativeClientLib) and hands the stream back.
 * It supports no protocol; nothing here is a stack. It exists to show that a replacement configurator is
 * loaded, called, and can see the names OT looks up.
 *
 * ABI (VERIFIED by reading OTATalkConfiguratorLib, see the design notes):
 *   long OTSetupConfigurator(void **matchProc, void **createProc, unsigned char *flag)
 *       *flag = 1, *matchProc / *createProc = transition vectors, returns 0
 *   long match(void *cfg, long pass)   nonzero = this configurator handles the name at ((char *)cfg + 52)
 *   long create(void *desc12)          an OSStatus
 *   OTStartupConfigurator              optional, called without arguments, result ignored
 *
 * Log lines go through Debugger:dprintf(0, format) as the project's earlier traces do (D11E4's _edprintf
 * reads the format from the SECOND argument). The text is passed as the format: it is built here and
 * contains no '%'.
 * ------------------------------------------------------------------------------------------------- */
#include <stddef.h>
#include <stdint.h>

typedef int32_t OSStatus;

/* ---- imports --------------------------------------------------------------------------------------- */
extern void dprintf(uint32_t unused, const char *format, ...);               /* Debugger */
extern int16_t GetSharedLibrary(const uint8_t *libName, uint32_t archType, uint32_t loadFlags,
                                uint32_t *connID, void **mainAddr, uint8_t *errName);   /* CodeFragments */
extern int16_t FindSymbol(uint32_t connID, const uint8_t *symName, void **symAddr, uint8_t *symClass);
extern void *OTStreamOpen(const char *path, uint32_t oflag, int32_t *err);   /* OTNativeClientLib (public: OTStreamOpen) */

enum {
    kArchPowerPC = 0x70777063u,   /* 'pwpc' */
    kLoadNewCopy = 5u,            /* the flags value OTConfigScan itself passes (VERIFIED, 0x400 of its code) */
    kTVectorSymbol = 2u,          /* CFragSymbolClass: transition vector */
    kNameOffset = 52,             /* protocol name inside the configuration object (VERIFIED in Apple's) */
    kMaxName = 31,
    kMaxSeen = 16
};

/* Pascal strings (the Code Fragment Manager takes names as Str255) */
static const uint8_t kAppleLib[]   = "\x16" "OTATalkConfiguratorLib";   /* 22 */
static const uint8_t kSetupName[]  = "\x13" "OTSetupConfigurator";       /* 19 */
static const uint8_t kStartupName[] = "\x15" "OTStartupConfigurator";     /* 21 */

/* ---- state (one copy per process that loads this library) ---------------------------------------- */
static uint32_t gConn;
static void *gAppleMatch, *gAppleCreate, *gAppleStartup;
static uint8_t gAppleFlag;
static int gHaveApple;
static char gSeen[kMaxSeen][kMaxName + 1];
static int gSeenCount;
/* per-copy call counters (a second copy of this library in the same or another process starts at 0) */
static long gNSetup, gNStartup, gNMatch, gNCreate;
static int gStartupDone;
static const void *gClaimedCfg;     /* configuration object of the last claimed "nettest" match */
static int gClaimPending;           /* a claim has not yet been followed by a create */

/* ---- call through a transition vector (r3 = vector, then up to three arguments) ------------------- */
extern long nt_call(const void *tvector, long a, long b, long c);
__asm__("\t.section \".text\"\n"
        "\t.align 2\n"
        "\t.globl nt_call\n"
        "\t.type nt_call,@function\n"
        "nt_call:\n"
        "\tmflr 0\n"
        "\tstwu 1,-64(1)\n"
        "\tstw 0,56(1)\n"
        "\tstw 2,20(1)\n"
        "\tmr 12,3\n"
        "\tmr 3,4\n"
        "\tmr 4,5\n"
        "\tmr 5,6\n"
        "\tlwz 0,0(12)\n"
        "\tlwz 2,4(12)\n"
        "\tmtctr 0\n"
        "\tbctrl\n"
        "\tlwz 2,20(1)\n"
        "\tlwz 0,56(1)\n"
        "\taddi 1,1,64\n"
        "\tmtlr 0\n"
        "\tblr\n"
        "\t.size nt_call,.-nt_call\n");

/* the same with four arguments (r3 = vector, then a, b, c, d in r3..r6) */
extern long nt_call4(const void *tvector, long a, long b, long c, long d);
__asm__("\t.section \".text\"\n"
        "\t.align 2\n"
        "\t.globl nt_call4\n"
        "\t.type nt_call4,@function\n"
        "nt_call4:\n"
        "\tmflr 0\n"
        "\tstwu 1,-64(1)\n"
        "\tstw 0,56(1)\n"
        "\tstw 2,20(1)\n"
        "\tmr 12,3\n"
        "\tmr 3,4\n"
        "\tmr 4,5\n"
        "\tmr 5,6\n"
        "\tmr 6,7\n"
        "\tlwz 0,0(12)\n"
        "\tlwz 2,4(12)\n"
        "\tmtctr 0\n"
        "\tbctrl\n"
        "\tlwz 2,20(1)\n"
        "\tlwz 0,56(1)\n"
        "\taddi 1,1,64\n"
        "\tmtlr 0\n"
        "\tblr\n"
        "\t.size nt_call4,.-nt_call4\n");

/* ---- log ------------------------------------------------------------------------------------------- */
static void log_line(const char *text)
{
    dprintf(0, text);
}

static char *put(char *d, const char *s)
{
    while (*s)
        *d++ = *s++;
    return d;
}

static char *put_number(char *d, long v)
{
    char tmp[12];
    int n = 0;
    if (v < 0) {
        *d++ = '-';
        v = -v;
    }
    do {
        tmp[n++] = (char)('0' + (v % 10));
        v /= 10;
    } while (v > 0 && n < 11);
    while (n > 0)
        *d++ = tmp[--n];
    return d;
}

static char *put_hex(char *d, uint32_t v)
{
    int i;
    *d++ = '0';
    *d++ = 'x';
    for (i = 28; i >= 0; i -= 4)
        *d++ = "0123456789abcdef"[(v >> i) & 15u];
    return d;
}

/* Common line head: "NETTEST: <tag> n=<per-copy counter> copy=<address of a static of THIS copy> ra=<return address>".
 * copy= identifies the private copy of the library (a different process or a second load shows another
 * address); n= counts the calls of that kind inside this copy. */
static char *head(char *d, const char *tag, long n, uint32_t ra)
{
    d = put(d, "NETTEST: ");
    d = put(d, tag);
    d = put(d, " n=");
    d = put_number(d, n);
    d = put(d, " copy=");
    d = put_hex(d, (uint32_t)(uintptr_t)&gConn);
    d = put(d, " ra=");
    return put_hex(d, ra);
}

/* ---- the routines OT calls, through the transition vectors set up in OTSetupConfigurator ----------- */
enum { kMaxMatchLogs = 40 };     /* every host-visible line costs the emulated machine about 0.8 s */

static int is_nettest(const char *name)
{
    static const char want[] = "nettest";
    int i;
    for (i = 0; want[i] != '\0'; i++)
        if (name[i] != want[i])
            return 0;
    return name[i] == '\0';
}

static int has_nettest(const uint8_t *m, int n)         /* "nettest" anywhere in m[0..n) */
{
    static const char want[] = "nettest";
    int i, k;
    for (i = 0; i + 7 <= n; i++) {
        for (k = 0; k < 7 && m[i + k] == (uint8_t)want[k]; k++) {
        }
        if (k == 7)
            return 1;
    }
    return 0;
}

static char *put_bytes(char *d, const uint8_t *m, int n)
{
    int i;
    for (i = 0; i < n; i++) {
        *d++ = "0123456789abcdef"[m[i] >> 4];
        *d++ = "0123456789abcdef"[m[i] & 15u];
    }
    return d;
}

/* ---- the configurator object (what create() stores into *desc) ----------------------------------------
 * Contract (design note CONFIGURATOR_CONTRACT): OTNativeClientLib reads word 0 of the object
 * (the vtable pointer) and calls transition vectors of that table; slot offsets: +0 reserved (Apple: a dummy
 * function), +4 destructor(obj, flag), +8 PowerUpdate(obj, a, 0, 0), +12 Configure(obj, cfg), +16
 * CreateStream(obj, cfg, oflag, proc, ref); +20..+40 exist in Apple's table, their callers are UNKNOWN. */
enum {
    kOTNotSupported = -3168,        /* kOTNotSupportedErr = XTI2OSStatus(TNOTSUPPORT) (OpenTransport.h) */
    kEnxio = -3205,                 /* kENXIOErr */
    kCreateStreamComplete = 0x21000007,   /* the code TNativeProvider's completion proc checks (VERIFIED, 0x9ec4) */
    kNSlots = 11,
    kMaxMethodLogs = 24
};

struct NtObject {
    void **vptr;                    /* word 0: pointer to gVtbl */
    uint32_t reserved[4];           /* Apple's object is 20 bytes: vptr, global, owner, flags; not read by OT (HYPOTHESIS) */
};
static struct NtObject gObj;
static long gNMethod;

static char *put_signed_hex_args(char *d, uint32_t a, uint32_t b, uint32_t c, uint32_t e, uint32_t f)
{
    d = put(d, " args=");
    d = put_hex(d, a);
    d = put(d, ",");
    d = put_hex(d, b);
    d = put(d, ",");
    d = put_hex(d, c);
    d = put(d, ",");
    d = put_hex(d, e);
    d = put(d, ",");
    return put_hex(d, f);
}

/* "NETTEST: obj <method> args=r3,r4,r5,r6,r7 ra=..." */
static void log_method(const char *method, uint32_t a, uint32_t b, uint32_t c, uint32_t e, uint32_t f, uint32_t ra)
{
    char line[200], *p;
    long n = ++gNMethod;

    if (n > kMaxMethodLogs)
        return;
    p = put(line, "NETTEST: obj ");
    p = put(p, method);
    p = put_signed_hex_args(p, a, b, c, e, f);
    p = put(p, " ra=");
    p = put_hex(p, ra);
    *p = '\0';
    log_line(line);
}

static void log_mem(const char *what, const void *mem, int n)      /* n <= 32 bytes per line */
{
    char line[160], *p;

    p = put(line, "NETTEST: obj mem@");
    p = put(p, what);
    p = put(p, " ");
    p = put_bytes(p, (const uint8_t *)mem, n);
    *p = '\0';
    log_line(line);
}

static void obj_slot0(void *self)
{
    log_method("slot0(dummy)", (uint32_t)(uintptr_t)self, 0, 0, 0, 0, (uint32_t)(uintptr_t)__builtin_return_address(0));
}

static void obj_dtor(void *self, long flag)
{
    log_method("dtor", (uint32_t)(uintptr_t)self, (uint32_t)flag, 0, 0, 0, (uint32_t)(uintptr_t)__builtin_return_address(0));
}

static long obj_power(void *self, long a, long b, long c)
{
    log_method("PowerUpdate(slot2)", (uint32_t)(uintptr_t)self, (uint32_t)a, (uint32_t)b, (uint32_t)c, 0,
               (uint32_t)(uintptr_t)__builtin_return_address(0));
    return 0;
}

static long obj_configure(void *self, void *cfg)
{
    uint32_t ra = (uint32_t)(uintptr_t)__builtin_return_address(0);

    log_method("Configure(slot3)", (uint32_t)(uintptr_t)self, (uint32_t)(uintptr_t)cfg, 0, 0, 0, ra);
    if (cfg != NULL)
        log_mem("cfg+0", cfg, 32);
    return 0;                       /* 0 = configured; a non-zero value is returned by OTOpenEndpoint */
}

static long obj_create_stream(void *self, void *cfg, uint32_t oflag, void *proc, void *ref)
{
    uint32_t ra = (uint32_t)(uintptr_t)__builtin_return_address(0);
    char line[160], *p;
    int32_t err = 0;
    void *stream;

    log_method("CreateStream(slot4)", (uint32_t)(uintptr_t)self, (uint32_t)(uintptr_t)cfg, oflag,
               (uint32_t)(uintptr_t)proc, (uint32_t)(uintptr_t)ref, ra);
    if (cfg != NULL) {
        log_mem("cfg+0", cfg, 32);
        log_mem("cfg+32", (const uint8_t *)cfg + 32, 32);
    }
    stream = OTStreamOpen("nettest", oflag, &err);
    p = put(line, "NETTEST: obj CreateStream OTStreamOpen(\"nettest\") -> stream=");
    p = put_hex(p, (uint32_t)(uintptr_t)stream);
    p = put(p, " err=");
    p = put_number(p, err);
    p = put(p, proc != NULL ? " (callback mode)" : " (synchronous mode)");
    *p = '\0';
    log_line(line);
    if (err == 0 && stream == NULL)
        err = kEnxio;
    if (err != 0) {                 /* the open fails with this code; no callback (HYPOTHESIS: matches OT's error path) */
        if (proc == NULL && ref != NULL)
            *(void **)ref = NULL;
        return err;
    }
    if (proc == NULL) {             /* synchronous: the stream goes to *ref (VERIFIED, TNativeProvider::Open 0xa060..0xa088) */
        if (ref != NULL)
            *(void **)ref = stream;
        return 0;
    }
    (void)nt_call4(proc, (long)(uintptr_t)ref, (long)kCreateStreamComplete, 0, (long)(uintptr_t)stream);
    return 0;
}

/* slots +20 .. +40: exist in Apple's table; nothing in OTNativeClientLib/OTNtvUtilLib calls them (UNKNOWN for other libraries):
 * log everything and answer kOTNotSupportedErr */
#define SLOT_STUB(n) \
    static long obj_slot##n(void *self, long a, long b, long c, long d) \
    { \
        log_method("slot" #n, (uint32_t)(uintptr_t)self, (uint32_t)a, (uint32_t)b, (uint32_t)c, (uint32_t)d, \
                   (uint32_t)(uintptr_t)__builtin_return_address(0)); \
        return kOTNotSupported; \
    }
SLOT_STUB(5)
SLOT_STUB(6)
SLOT_STUB(7)
SLOT_STUB(8)
SLOT_STUB(9)
SLOT_STUB(10)

/* function pointers in initialised data: elf2pef gives each an internal transition vector (the same mechanism
 * as gMatchTV below); the table itself is data and is addressed at run time */
static void *gVtbl[kNSlots] = { (void *)obj_slot0, (void *)obj_dtor, (void *)obj_power, (void *)obj_configure,
                                (void *)obj_create_stream, (void *)obj_slot5, (void *)obj_slot6, (void *)obj_slot7,
                                (void *)obj_slot8, (void *)obj_slot9, (void *)obj_slot10 };

static long nt_match(void *cfg, long pass)
{
    long r, n;
    char name[kMaxName + 1], line[160], *p;
    const char *src;
    int i, k, seen = 0;
    uint32_t ra = (uint32_t)(uintptr_t)__builtin_return_address(0);

    n = ++gNMatch;
    r = gHaveApple ? nt_call(gAppleMatch, (long)cfg, pass, 0) : 0;
    name[0] = '\0';
    if (cfg != NULL) {
        src = (const char *)cfg + kNameOffset;
        for (k = 0; k < kMaxName && src[k] != '\0'; k++) {
            unsigned char c = (unsigned char)src[k];
            name[k] = (c >= 0x20 && c < 0x7F && c != '%') ? (char)c : '?';
        }
        name[k] = '\0';
    }
    for (i = 0; i < gSeenCount; i++) {
        const char *a = gSeen[i], *b = name;
        while (*a != '\0' && *a == *b) {
            a++;
            b++;
        }
        if (*a == *b)
            seen = 1;
    }
    if (!seen && gSeenCount < kMaxSeen) {
        for (i = 0; name[i] != '\0'; i++)
            gSeen[gSeenCount][i] = name[i];
        gSeen[gSeenCount][i] = '\0';
        gSeenCount++;
    }
    if (n <= kMaxMatchLogs) {       /* every call (up to the cap), whether or not Apple's claims the name */
        p = head(line, "match", n, ra);
        p = put(p, " name=");
        p = put(p, name);
        p = put(p, " pass=");
        p = put_number(p, pass);
        p = put(p, " apple=");
        p = put_number(p, r);
        p = put(p, seen ? " seen" : " new");
        *p = '\0';
        log_line(line);
    }
    if (r == 0 && is_nettest(name)) {   /* v2: claim exactly "nettest" (both passes) */
        gClaimedCfg = cfg;
        gClaimPending = 1;
        p = head(line, "match-claim", n, ra);
        p = put(p, " name=nettest pass=");
        p = put_number(p, pass);
        p = put(p, " cfg=");
        p = put_hex(p, (uint32_t)(uintptr_t)cfg);
        p = put(p, " -> returning 1");
        *p = '\0';
        if (n <= kMaxMatchLogs)
            log_line(line);
        return 1;
    }
    return r;                           /* Apple's answer; every other name stays declined */
}

static long nt_create(void *desc)
{
    char line[160], *p;
    long r, n = ++gNCreate;
    uint32_t ra = (uint32_t)(uintptr_t)__builtin_return_address(0);
    const uint8_t *m = (const uint8_t *)desc;
    const uint32_t *w = (const uint32_t *)desc;
    int ours = 0, k;

    if (desc != NULL) {
        ours = gClaimPending || has_nettest(m, 64) ||
               (gClaimedCfg != NULL && ((uint32_t)(uintptr_t)gClaimedCfg == w[0] ||
                                        (uint32_t)(uintptr_t)gClaimedCfg == w[1] ||
                                        (uint32_t)(uintptr_t)gClaimedCfg == w[2]));
        p = head(line, "create", n, ra);
        p = put(p, " desc=");
        p = put_hex(p, (uint32_t)(uintptr_t)desc);
        p = put(p, " ours=");
        p = put_number(p, ours);
        p = put(p, " desc12=");
        p = put_bytes(p, m, 12);
        *p = '\0';
        log_line(line);
        for (k = 0; k < 64; k += 32) {              /* 64 bytes at the descriptor's address, two lines */
            p = put(line, "NETTEST: create mem@desc+");
            p = put_number(p, k);
            p = put(p, " ");
            p = put_bytes(p, m + k, 32);
            *p = '\0';
            log_line(line);
        }
        if (gClaimedCfg != NULL) {                  /* what the caller passed to the claimed match */
            for (k = 0; k < 64; k += 32) {
                p = put(line, "NETTEST: create mem@claimedcfg+");
                p = put_number(p, k);
                p = put(p, " ");
                p = put_bytes(p, (const uint8_t *)gClaimedCfg + k, 32);
                *p = '\0';
                log_line(line);
            }
        }
    }
    if (ours) {
        gClaimPending = 0;
        gObj.vptr = gVtbl;
        *(void **)desc = &gObj;     /* OTCreateConfigurator copies desc[0] into the caller's record (VERIFIED, OTNtvUtilLib 0x784..0x790) */
        p = head(line, "create", n, ra);
        p = put(p, " claimed name: object stored, *desc=");
        p = put_hex(p, (uint32_t)(uintptr_t)&gObj);
        p = put(p, " vptr=");
        p = put_hex(p, (uint32_t)(uintptr_t)gVtbl);
        p = put(p, " result=0");
        *p = '\0';
        log_line(line);
        return 0;
    }
    r = gHaveApple ? nt_call(gAppleCreate, (long)desc, 0, 0) : -1;
    p = head(line, "create", n, ra);
    p = put(p, " forwarded to Apple's, result=");
    p = put_number(p, r);
    *p = '\0';
    log_line(line);
    return r;
}

/* Function pointers that leave this fragment must be transition vectors. A pointer stored in initialised
 * data is one (elf2pef gives it an internal TVect); volatile keeps the compiler from replacing the load
 * with the code address. */
static long (*volatile gMatchTV)(void *, long) = nt_match;
static long (*volatile gCreateTV)(void *) = nt_create;

/* ---- exports ---------------------------------------------------------------------------------------- */
long OTSetupConfigurator(void **matchProc, void **createProc, unsigned char *flag);
long OTSetupConfigurator(void **matchProc, void **createProc, unsigned char *flag)
{
    char line[160], *p;
    uint32_t ra = (uint32_t)(uintptr_t)__builtin_return_address(0);

    p = head(line, "OTSetupConfigurator", ++gNSetup, ra);
    p = put(p, " args=");
    p = put_hex(p, (uint32_t)(uintptr_t)matchProc);
    p = put(p, ",");
    p = put_hex(p, (uint32_t)(uintptr_t)createProc);
    p = put(p, ",");
    p = put_hex(p, (uint32_t)(uintptr_t)flag);
    p = put(p, gHaveApple ? " apple=loaded" : " apple=new");
    *p = '\0';
    log_line(line);
    if (!gHaveApple) {
        uint8_t errName[256], cls = 0;
        void *mainAddr = NULL, *setup = NULL, *startup = NULL;
        void *aMatch = NULL, *aCreate = NULL;
        unsigned char aFlag = 0;
        long r;
        int16_t err = GetSharedLibrary(kAppleLib, kArchPowerPC, kLoadNewCopy, &gConn, &mainAddr, errName);

        if (err != 0) {
            log_line("NETTEST: cannot load OTATalkConfiguratorLib");
            return err;
        }
        err = FindSymbol(gConn, kSetupName, &setup, &cls);
        if (err != 0 || cls != kTVectorSymbol || setup == NULL) {
            log_line("NETTEST: OTATalkConfiguratorLib has no OTSetupConfigurator");
            return err != 0 ? err : -1;
        }
        r = nt_call(setup, (long)&aMatch, (long)&aCreate, (long)&aFlag);
        if (r != 0) {
            log_line("NETTEST: Apple's OTSetupConfigurator failed");
            return r;
        }
        if (FindSymbol(gConn, kStartupName, &startup, &cls) == 0 && cls == kTVectorSymbol)
            gAppleStartup = startup;    /* Apple's library has none (VERIFIED); optional */
        gAppleMatch = aMatch;
        gAppleCreate = aCreate;
        gAppleFlag = aFlag;
        gHaveApple = 1;
    }
    *matchProc = (void *)gMatchTV;
    *createProc = (void *)gCreateTV;
    *flag = gAppleFlag;
    return 0;
}

/* Called twice per process in the first run (the reason is what these logs are for). r3..r5 are logged
 * (three dummy parameters: nothing is known to be passed). Apple's own Startup, if it had one, is forwarded
 * only the first time per copy; every call is still logged with its counter. */
long OTStartupConfigurator(long a, long b, long c);
long OTStartupConfigurator(long a, long b, long c)
{
    char line[160], *p;
    uint32_t ra = (uint32_t)(uintptr_t)__builtin_return_address(0);
    long r = 0;

    p = head(line, "OTStartupConfigurator", ++gNStartup, ra);
    p = put(p, " r3=");
    p = put_hex(p, (uint32_t)a);
    p = put(p, " r4=");
    p = put_hex(p, (uint32_t)b);
    p = put(p, " r5=");
    p = put_hex(p, (uint32_t)c);
    p = put(p, gStartupDone ? " forwarded=no(again)" : " forwarded=first");
    *p = '\0';
    log_line(line);
    if (!gStartupDone) {
        gStartupDone = 1;
        if (gAppleStartup != NULL)
            r = nt_call(gAppleStartup, 0, 0, 0);
    }
    return r;
}
