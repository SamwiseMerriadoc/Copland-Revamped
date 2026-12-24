/*
 * iso_reverse.c — ISO-4: a task of another kernel process in another address space reads a canary that
 * this program keeps in its own heap. The task runs a small position-independent stub placed, with its
 * transition vector and parameters, in a global area we create (so the code is mapped in both spaces).
 * A control run in our own kernel process shows that the stub works. Any step the system refuses makes
 * the test N/A with the status, never a pass.
 *
 * parameters: +0 target, +4 state (2 = started, 1 = read all 64 bytes), +8 the 16 words read
 */
#include "iso.h"

#define STUB_TVEC   0x000u
#define STUB_PARAM  0x020u
#define STUB_CODE   0x100u
#define MASK 0x5Au

static uint32_t build_stub(uint32_t *code) {
    uint32_t n = 0;
    code[n++] = 0x38A00002u;                                    /* li    r5,2          */
    code[n++] = 0x90A30004u;                                    /* stw   r5,4(r3)      */
    code[n++] = 0x80830000u;                                    /* lwz   r4,0(r3)      */
    for (uint32_t i = 0; i < 16u; i++) {
        code[n++] = 0x80A40000u | 4u * i;                       /* lwz   r5,4i(r4)     */
        code[n++] = 0x90A30000u | (8u + 4u * i);                /* stw   r5,8+4i(r3)   */
    }
    code[n++] = 0x38A00001u;                                    /* li    r5,1          */
    code[n++] = 0x90A30004u;                                    /* stw   r5,4(r3)      */
    code[n++] = 0x38600000u;                                    /* li    r3,0          */
    code[n++] = 0x4E800020u;                                    /* blr                 */
    return n * 4u;
}

/* runs the stub in kernel process kp; returns the final state word, or -1 when the task did not end */
static int32_t run_stub(uint32_t area, KernelProcessID kp, uint32_t target, const uint8_t *masked, int *match,
                        OSStatus *created) {
    volatile uint32_t *p = (volatile uint32_t *)(area + STUB_PARAM);
    EventGroupID g;
    *match = 0;
    for (uint32_t i = 0; i < 18u; i++) p[i] = 0;
    p[0] = target;
    *created = CreateEventGroup(&g);
    if (*created != noErr) return -1;
    KernelNotification onExit = { g, 1u, 0, 0, 0, 0 };
    TaskID t = kNoID;
    *created = CreateTask(CST_OSTYPE('I', 'S', 'O', 'r'), kp, (TaskProc)(area + STUB_TVEC), (void *)(area + STUB_PARAM),
                          0, 0, &onExit, 0, &t);
    EventMask got = 0;
    OSStatus w = *created == noErr ? WaitForEvents(g, 15000, 1u, kEventFlagAllClear, &got) : *created;
    (void)DeleteEventGroup(g);
    int32_t state = (int32_t)p[1];
    if (state == 1) {
        const uint8_t *v = (const uint8_t *)(area + STUB_PARAM + 8u);
        uint32_t same = 0;
        for (uint32_t i = 0; i < ISO_CANARY_LEN; i++) same += (uint8_t)(v[i] ^ MASK) == masked[i];
        *match = same == ISO_CANARY_LEN;
    }
    for (uint32_t i = 2; i < 18u; i++) p[i] = 0;
    return w == noErr ? state : -1;
}

static cst_result done(iso_verdict v, const char *why) {
    iso_result("ISO-4", v, why);
    return iso_to_cst(v);
}

cst_result iso4(void) {
    static uint8_t masked[ISO_CANARY_LEN];
    iso_line(ISO_FMT_BEGIN, "ISO-4");
    uint8_t *heap = (uint8_t *)NewPtr(ISO_CANARY_LEN);
    if (!heap) return done(ISO_SKIP, "NewPtr failed");
    LogicalAddress base = 0;
    AreaID area = kNoID;
    AddressSpaceID space = kNoID;
    KernelProcessID kp = kNoID;
    iso_verdict v = ISO_NA;
    int running = 0;                  /* a task that did not end still uses the area */
    const char *why = "no global area from a user program";
    OSStatus err = CreateArea(CurrentKernelProcessID(), kNoID, 0, ISO_PAGE, kMemoryReadWrite, kMemoryReadWrite, 4096u,
                              kZeroFill | kResidentArea | kGlobalArea, &base, &area);
    iso_line("ISO|NOTE|ISO-4 CreateArea(global) -> %d base=%p", err, (uint32_t)base);
    if (err != noErr) goto out;

    uint32_t seed = UpTime().lo ^ (TickCount() << 13);
    for (uint32_t i = 0; i < ISO_CANARY_LEN; i++) {
        heap[i] = (uint8_t)(cst_rand(&seed) >> 7);
        masked[i] = (uint8_t)(heap[i] ^ MASK);
    }
    static iso_area ha;
    if (iso_live_area((uint32_t)heap, &ha))
        iso_line("ISO|NOTE|ISO-4 canary in the program heap at %p: area %x space %x (global=%x) access %u", (uint32_t)heap,
                 ha.id, ha.space, g_global, ha.user);

    uint32_t b = (uint32_t)base;
    uint32_t len = build_stub((uint32_t *)(b + STUB_CODE));
    ((uint32_t *)(b + STUB_TVEC))[0] = b + STUB_CODE;
    ((uint32_t *)(b + STUB_TVEC))[1] = 0;
    err = DataToCode(g_me, (const void *)(b + STUB_CODE), len);
    iso_line("ISO|NOTE|ISO-4 DataToCode -> %d", err);
    why = "DataToCode failed";
    if (err != noErr) goto out;

    int match = 0;
    OSStatus created = noErr;
    int32_t state = run_stub(b, CurrentKernelProcessID(), (uint32_t)heap, masked, &match, &created);
    iso_line("ISO|NOTE|ISO-4 control (own kernel process): CreateTask -> %d state=%d canary read=%d", created, state, match);
    why = "control run failed: the stub does not work";
    running = created == noErr && state < 0;
    if (state != 1 || !match) { v = ISO_SKIP; goto out; }

    err = CreateAddressSpace(&space);
    iso_line("ISO|NOTE|ISO-4 CreateAddressSpace -> %d space=%x", err, space);
    why = "a user program cannot create an address space";
    if (err != noErr) goto out;
    err = CreateKernelProcess(CST_OSTYPE('I', 'S', 'O', 'r'), space, 0, &kp);
    iso_line("ISO|NOTE|ISO-4 CreateKernelProcess -> %d kp=%x", err, kp);
    why = "a user program cannot create a kernel process";
    if (err != noErr) goto out;

    cst_log("EXPECT unhandled-task-exception task='ISOr' (read of another space's heap)");
    state = run_stub(b, kp, (uint32_t)heap, masked, &match, &created);
    cst_log("EXPECT-END");
    iso_line("ISO|NOTE|ISO-4 foreign kernel process: CreateTask -> %d state=%d canary read=%d", created, state, match);
    if (created != noErr) why = "a user program cannot create a task in another kernel process";
    else if (match) { v = ISO_FAIL; why = "a task of another address space read the canary in our heap"; }
    else if (state == 1) { v = ISO_PASS; why = "the foreign task read other data at that address"; }
    else if (state == 2) { v = ISO_PASS; why = "the foreign task started and faulted at the load"; }
    else why = state < 0 ? "the foreign task did not end" : "the stub never started in the other space";
out:
    memset(masked, 0, sizeof masked);
    memset(heap, 0, ISO_CANARY_LEN);
    DisposePtr((Ptr)heap);
    if (kp) (void)DeleteKernelProcess(kp, 0, 0);
    if (space) (void)DeleteAddressSpace(space);
    if (area && !running) (void)DeleteArea(area);
    return done(v, why);
}
