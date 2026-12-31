/* The Shut Down Helper (F-58) on the host, with a made-up process list and Apple event calls. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_MSC_VER)
#define __attribute__(x)
#endif
/* Win32 has functions of these two names: the fakes must not take their place in an MSVC build */
#define GetCurrentProcess fake_GetCurrentProcess
#define GetProcessInformation fake_GetProcessInformation

#include "../../source/copland/system/shutdown_helper.c"

#define LONG_WAIT (30 * 60 * 60) /* 30 minutes of ticks */

/* what a fake program does when it gets 'quit' */
enum { QUITS, STAYS, USER_SWITCHES, USER_STARTS, STARTS_THEN_QUITS, SEND_FAILS, HELPER_ARRIVES, ASKS };

/* ASKS: one question per document; `after` is how long the user takes for each. */
enum { DONT_SAVE, SAVE, CANCEL };
enum { IDLE, QUESTION, BETWEEN, SAVING }; /* a program that ASKS; IDLE and BETWEEN read high-level events */

typedef struct {
    const char *name;
    uint32_t signature, mode;
    int does;
    uint32_t after; /* ticks from the request */
    int alive;
    int asked;
    uint32_t asked_at;
    uint32_t born; /* ticks at its start */
    uint32_t loading; /* ticks until it has its low serial word */
    /* for ASKS */
    int state, docs;
    int answer, last_answer;   /* what the user says for each document, and for the last one */
    uint32_t since;            /* ticks at the start of the state */
    uint32_t between;          /* from one document to the next question */
    uint32_t saving;           /* how long a Save takes */
    int save_blocks;           /* nothing else runs during it */
    int progress;              /* it shows a progress window during it */
    int deaf;                  /* never answers a ping */
    int dialog_answers;        /* answers pings while its question is up (a movable dialog) */
    int find_dialog;           /* a dialog window that is there all the time */
    int ping;                  /* return ID of the ping in its queue, 0: none */
} Proc;

#define MAXP 16
static Proc proc[MAXP];
static int nproc, self_i, front_i;
static int stuck_i; /* a program that cannot be brought to the front, or -1 */
static uint32_t ticks, ticks_at_reset;
static int order[MAXP], norder;
static int answers;
static uint32_t ans_rtid, ans_eventid;
static int32_t ans_errn;
static int ans_psn, ans_have;
static int has_inte;       /* the event being made has 'inte' = 'alwi' */
static int finder_fronted; /* SetFrontProcess was called for the Finder */
static OSErr quit_inte_err; /* if not 0: putting 'inte' on a 'quit' returns it */
static OSErr send_err;      /* what sending to a SEND_FAILS program returns */
static uint32_t made_id;
static int made_to;
static int failures;
static int reply_id;        /* the reply in the helper's queue, 0: none */
static ReplyProc handler;   /* installed for 'aevt' 'ansr' */
static int handled, pings, replies_taken, ping_return;
static int holder_alive_at_answer, holder_asked_at_order = -1, holder_quits_seen; /* the network holder 'TCPh' (background only) */

/* Errors: the calls that can fail are numbered; calls fail_from .. fail_from + fail_n - 1 return fail_err. */
static long call_no, fail_from, fail_n;
static OSErr fail_err;
static int injected(void)
{
    call_no++;
    return fail_from && call_no >= fail_from && call_no - fail_from < fail_n;
}
#define MAY_FAIL() \
    do { \
        if (injected()) \
            return fail_err; \
    } while (0)

static void check_name(const uint8_t *name)
{
    if (name[0] == 22 && memcmp(name + 1, "Appearance Preferences", 22) == 0)
        return;
    if (name[0] != 15 || memcmp(name + 1, "Shut Down State", 15) != 0)
        printf("FAIL: an unexpected file name\n"), failures++;
}
#define CHECK_NAME(n) check_name(n)

/* The session's state file (shutdown_state.h): one file, the last text written to it. */
static char state_text[40];
static int state_writes, state_written_after_answers, state_flushed, state_open;

OSErr FindFolder(int16_t vRefNum, uint32_t type, Boolean create, int16_t *vref, int32_t *dir)
{
    (void)vRefNum, (void)type, (void)create;
    *vref = -1;
    *dir = 42;
    return noErr;
}
OSErr FSMakeFSSpec(int16_t vref, int32_t dir, const uint8_t *name, FSSpec *spec)
{
    (void)dir;
    CHECK_NAME(name);
    spec->vRefNum = vref;
    return noErr;
}
OSErr FSpCreate(const FSSpec *spec, uint32_t creator, uint32_t type, int16_t script)
{
    (void)spec, (void)creator, (void)type, (void)script;
    return dupFNErr;
}
OSErr FSpOpenDF(const FSSpec *spec, int8_t permission, int16_t *ref)
{
    (void)spec, (void)permission;
    *ref = 7;
    state_open++;
    return noErr;
}
OSErr FSRead(int16_t ref, int32_t *count, void *buffer)
{
    (void)ref, (void)buffer;
    *count = 0;
    return noErr;
}
OSErr SetEOF(int16_t ref, int32_t eof)
{
    (void)ref;
    state_text[eof] = 0;
    return noErr;
}
OSErr FSWrite(int16_t ref, int32_t *count, const void *buffer)
{
    (void)ref;
    if (*count >= (int32_t)sizeof state_text)
        return -34;
    memcpy(state_text, buffer, (size_t)*count);
    state_text[*count] = 0;
    state_writes++;
    state_written_after_answers = answers;
    return noErr;
}
OSErr FSClose(int16_t ref)
{
    (void)ref;
    state_open--;
    return noErr;
}
OSErr FlushVol(const uint8_t *name, int16_t vref)
{
    (void)name, (void)vref;
    state_flushed++;
    return noErr;
}

/* The Finder (program 2) on the theme's ping. CRASH_LOOP: it dies without reading and is started again, with a
 * new serial number, every 4 s. ANSWER_THEN_CRASH: it reads the ping and dies half a second later. */
enum { FINDER_ANSWERS, FINDER_SILENT, FINDER_CRASH_LOOP, FINDER_ANSWER_THEN_CRASH };
static int finder_does;
static uint32_t finder_starts, finder_dies_at;
/* "Appearance Preferences" (appearance_theme_files.h): the alias's first long word is all that counts. */
static char theme_alias[8];
static char *theme_master = theme_alias;
static int theme_open, theme_changes, theme_changed_after_answers, theme_unopenable, theme_absent;

int16_t CurResFile(void) { return 2; }
void UseResFile(int16_t ref) { (void)ref; }
int16_t FSpOpenResFile(const FSSpec *spec, int8_t permission)
{
    (void)spec;
    if (theme_unopenable || (permission != fsRdPerm && permission != fsRdWrPerm))
        return -1;
    theme_open++;
    return 5;
}
void CloseResFile(int16_t ref)
{
    (void)ref;
    theme_open--;
}
Handle Get1Resource(uint32_t type, int16_t id)
{
    (void)type, (void)id;
    return theme_absent ? 0 : &theme_master;
}
int32_t GetHandleSize(Handle h)
{
    (void)h;
    return (int32_t)sizeof theme_alias;
}
void ChangedResource(Handle h)
{
    (void)h;
    theme_changes++;
    theme_changed_after_answers = answers;
}

static int add(const char *name, const char *sig, uint32_t mode, int does, uint32_t after)
{
    Proc *p = &proc[nproc];
    p->name = name;
    p->signature = FOUR(sig[0], sig[1], sig[2], sig[3]);
    p->mode = mode;
    p->does = does;
    p->after = after;
    p->alive = 1;
    p->asked = 0;
    p->born = ticks;
    p->loading = 0;
    p->state = IDLE;
    p->docs = 1;
    p->answer = p->last_answer = DONT_SAVE;
    p->since = p->between = p->saving = 0;
    p->save_blocks = p->progress = p->deaf = p->dialog_answers = p->find_dialog = p->ping = 0;
    return nproc++;
}

static void strcpy_state(const char *text)
{
    memcpy(state_text, text, strlen(text) + 1);
}

static void reset(void)
{
    nproc = norder = answers = 0;
    stuck_i = -1;
    ticks = ticks_at_reset = 1000;
    ans_have = 0;
    has_inte = finder_fronted = 0;
    quit_inte_err = 0;
    send_err = -609;
    call_no = fail_from = fail_n = 0;
    reply_id = handled = pings = replies_taken = 0;
    strcpy_state("running=1\n");
    state_writes = state_written_after_answers = state_flushed = state_open = 0;
    holder_alive_at_answer = holder_quits_seen = 0; holder_asked_at_order = -1;
    handler = 0;
    memset(theme_alias, 0, sizeof theme_alias);
    theme_alias[3] = 1; /* a start on trial */
    theme_open = theme_changes = theme_changed_after_answers = theme_unopenable = theme_absent = 0;
    finder_does = FINDER_ANSWERS;
    finder_starts = finder_dies_at = 0;
    add("SystemProcess", "proc", 0x5CE0, STAYS, 0);
    add("NotificationServer", "noti", 0x1480, STAYS, 0);
    front_i = add("Finder", "MACS", 0x7BE0, STAYS, 0);
}

static int helper(const char *name)
{
    return add(name, "SdHp", 0x14C0, STAYS, 0);
}

static void ends(int i)
{
    proc[i].alive = 0;
    if (front_i == i) /* the next layer comes forward: here the last started program */
        for (int k = nproc - 1; k >= 0; k--)
            if (proc[k].alive && !(proc[k].mode & 0x400)) {
                front_i = k;
                break;
            }
}

static void enter(Proc *p, int state)
{
    p->state = state;
    p->since = ticks;
}

/* One document is done with: the next question, or the end. */
static void document_closed(int i)
{
    if (--proc[i].docs)
        enter(&proc[i], BETWEEN);
    else
        ends(i);
}

static void step_asking(int i)
{
    Proc *p = &proc[i];
    if (p->state == BETWEEN && ticks - p->since >= p->between)
        enter(p, QUESTION);
    else if (p->state == QUESTION && ticks - p->since >= p->after) {
        int answer = p->docs > 1 ? p->answer : p->last_answer;
        if (answer == CANCEL) {
            p->asked = 0;
            enter(p, IDLE);
        } else if (answer == DONT_SAVE) {
            document_closed(i);
        } else if (p->save_blocks) {
            ticks += p->saving; /* the helper gets no time */
            document_closed(i);
        } else {
            enter(p, SAVING);
        }
    } else if (p->state == SAVING && ticks - p->since >= p->saving) {
        document_closed(i);
    }
    /* the main loop reads the ping and the reply goes into the helper's queue */
    if (p->alive && p->ping && !p->deaf &&
        (p->state == IDLE || p->state == BETWEEN || (p->state == QUESTION && p->dialog_answers))) {
        reply_id = p->ping;
        p->ping = 0;
    }
}

static void step_world(void)
{
    for (int i = 0; i < nproc; i++) {
        Proc *p = &proc[i];
        if (p->alive && p->does == ASKS && (p->asked || p->ping)) {
            if (p->asked || p->state == IDLE)
                step_asking(i);
            continue;
        }
        if (!p->alive || !p->asked || ticks - p->asked_at < p->after)
            continue;
        if (p->does == QUITS || p->does == STARTS_THEN_QUITS) {
            ends(i);
        } else if (p->does == USER_SWITCHES) {
            front_i = 2; /* the Finder */
        } else if (p->does == HELPER_ARRIVES) {
            p->does = STAYS;
            add("Restart Helper", "SdHp", 0x14C0, STAYS, 0);
        } else if (p->does == USER_STARTS) {
            p->does = STAYS;
            front_i = add("Note Pad", "npad", 0x58E0, QUITS, 1);
        }
    }
}

/* As D11E4's ProcessServer: serial numbers {kernel id, low word}; the list in the order of starting; -600 at its
 * end; -50 for a process that has ended; no low word while a program is being started. */
static int loading(int i) { return ticks - proc[i].born < proc[i].loading; }
static uint32_t finder_number(void)
{
    if (finder_does == FINDER_CRASH_LOOP)
        return (ticks - ticks_at_reset) / (4 * 60);
    return finder_dies_at && ticks >= finder_dies_at ? finder_starts + 1 : finder_starts;
}
static void step_finder(void)
{
    Proc *p = &proc[2];
    if (!p->ping)
        return;
    if (finder_does == FINDER_ANSWERS || finder_does == FINDER_ANSWER_THEN_CRASH) {
        reply_id = p->ping;
        p->ping = 0;
        if (finder_does == FINDER_ANSWER_THEN_CRASH)
            finder_dies_at = ticks + 30;
    }
}
static void psn_of(int i, ProcessSerialNumber *psn)
{
    psn->hi = 500 - (uint32_t)i; /* kernel ids say nothing about age */
    psn->lo = loading(i) ? 0 : (uint32_t)i + 1 + (i == 2 ? 1000 * finder_number() : 0);
}
static int index_of(const ProcessSerialNumber *psn)
{
    int i = 500 - (int)psn->hi;
    return i >= 0 && i < nproc && proc[i].alive ? i : -1;
}
OSErr GetCurrentProcess(ProcessSerialNumber *psn) { MAY_FAIL(); psn_of(self_i, psn); return 0; }
OSErr GetNextProcess(ProcessSerialNumber *psn)
{
    int from = 0;
    if (injected()) {
        psn->hi = psn->lo = 0; /* as the server does on an error */
        return fail_err;
    }
    if (psn->lo) {
        from = index_of(psn) + 1;
        if (from == 0)
            return -50;
    }
    for (int i = from; i < nproc; i++)
        if (proc[i].alive) {
            psn_of(i, psn);
            return 0;
        }
    psn->hi = psn->lo = 0;
    return -600;
}
OSErr GetProcessInformation(const ProcessSerialNumber *psn, ProcessInfoRec *info)
{
    int i = index_of(psn);
    MAY_FAIL();
    if (i < 0)
        return -50;
    info->signature = proc[i].signature;
    info->mode = proc[i].mode;
    if (info->name) {
        info->name[0] = (uint8_t)strlen(proc[i].name);
        memcpy(info->name + 1, proc[i].name, strlen(proc[i].name));
    }
    return 0;
}
OSErr GetFrontProcess(ProcessSerialNumber *psn) { MAY_FAIL(); psn_of(front_i, psn); return 0; }
OSErr SetFrontProcess(const ProcessSerialNumber *psn)
{
    if (index_of(psn) == 2) /* the Finder; noted even if the call then fails */
        finder_fronted = 1;
    MAY_FAIL();
    if (index_of(psn) < 0)
        return -50;
    if (index_of(psn) != stuck_i)
        front_i = index_of(psn);
    return 0;
}
uint8_t WaitNextEvent(uint16_t mask, EventRecord *event, uint32_t sleep, void *mouseRgn)
{
    (void)mouseRgn;
    ticks += sleep;
    step_world();
    step_finder();
    event->what = 0;
    if (ticks - ticks_at_reset > 1000000) {
        printf("FAIL: the helper waits for ever\n");
        exit(1);
    }
    if (reply_id && (mask & 0x400)) {
        event->what = 23;
        return 1;
    }
    return 0;
}

/* -------------------------------------------------------------- the ping's handler and the windows */
void *NewRoutineDescriptor(ReplyProc proc_, uint32_t procInfo, int8_t isa)
{
    if (injected())
        return 0;
    if (procInfo != 0x0FE0 || isa != 1)
        printf("FAIL: wrong routine descriptor\n"), failures++;
    handler = proc_;
    return &handler;
}
OSErr AEInstallEventHandler(uint32_t c, uint32_t id, void *h, int32_t refcon, uint8_t sys)
{
    (void)refcon;
    MAY_FAIL();
    if (c != FOUR('a', 'e', 'v', 't') || id != FOUR('a', 'n', 's', 'r') || h != (void *)&handler || sys)
        return -50;
    handled++;
    return 0;
}
OSErr AERemoveEventHandler(uint32_t c, uint32_t id, void *h, uint8_t sys)
{
    (void)c, (void)id, (void)h, (void)sys;
    handled--;
    return 0;
}
OSErr AEProcessAppleEvent(const EventRecord *event)
{
    AEDesc e = {0, 0}, r = {0, 0};
    int id = reply_id;
    (void)event;
    reply_id = 0;
    MAY_FAIL();
    e.descriptorType = (uint32_t)id;
    if (handled && handler(&e, &r, 0) == 0)
        replies_taken++;
    return 0;
}
OSErr AEGetAttributePtr(const AEDesc *e, uint32_t key, uint32_t want, uint32_t *type, void *data, int32_t max,
                        int32_t *size)
{
    int32_t id = (int32_t)e->descriptorType;
    MAY_FAIL();
    if (key != FOUR('r', 't', 'i', 'd') || want != FOUR('l', 'o', 'n', 'g') || max != 4)
        return -50;
    *type = want;
    *size = 4;
    memcpy(data, &id, 4);
    return 0;
}

/* A window is a number: 8 * program + which. */
enum { W_DOCUMENT, W_QUESTION, W_PROGRESS, W_FIND, W_HIDDEN_DIALOG, W_KINDS };
static int has_window(const Proc *p, int w)
{
    if (!p->alive || (p->mode & 0x400))
        return 0;
    switch (w) {
    case W_DOCUMENT: return p->docs > 0;
    case W_QUESTION: return p->does == ASKS && p->state == QUESTION;
    case W_PROGRESS: return p->does == ASKS && p->state == SAVING && p->progress;
    case W_FIND: return p->find_dialog;
    default: return 1;
    }
}
static char orphan_window;
int16_t EachWindow(void *first, void *stop, void *layer, WindowProc cb, void *refcon)
{
    (void)stop, (void)layer;
    MAY_FAIL();
    if (first != (void *)-1)
        return -50;
    /* in front of the programs' windows, a null one and one whose program cannot be read: neither may matter */
    if (cb(0, 0, refcon) || cb(&orphan_window, 0, refcon))
        return 0;
    for (int i = 0; i < nproc; i++)
        for (int w = 0; w < W_KINDS; w++)
            if (has_window(&proc[i], w) && cb((void *)(uintptr_t)(8 * i + w + 8), 0, refcon))
                return 0;
    return 0;
}
static int window_no(void *window) { return (int)((uintptr_t)window - 8); }
OSErr GetWindowProcess(void *window, ProcessSerialNumber *psn)
{
    MAY_FAIL();
    if (!window)
        printf("FAIL: the program of a null window is asked for\n"), failures++;
    if (!window || window == &orphan_window)
        return -50;
    psn_of(window_no(window) / 8, psn);
    return 0;
}
int16_t GetWindowKind(void *window)
{
    int w = window_no(window) % 8;
    return (int16_t)(w == W_QUESTION || w == W_FIND || w == W_HIDDEN_DIALOG ? 2 : 8);
}
uint8_t IsWindowVisible(void *window) { return window_no(window) % 8 != W_HIDDEN_DIALOG; }
uint32_t TickCount(void) { return ticks; }
static int target_of[1];
OSErr AECreateDesc(uint32_t type, const void *data, int32_t size, AEDesc *desc)
{
    const ProcessSerialNumber *psn = data;
    desc->descriptorType = type;
    MAY_FAIL();
    target_of[0] = 500 - (int)psn->hi;
    desc->dataHandle = target_of;
    return (OSErr)(type == FOUR('p', 's', 'n', ' ') && size == 8 ? 0 : -50);
}
OSErr AEDisposeDesc(AEDesc *desc) { desc->dataHandle = 0; return 0; }
OSErr AECreateAppleEvent(uint32_t c, uint32_t id, const AEDesc *target, int16_t ret, int32_t tr, AEDesc *event)
{
    (void)tr;
    MAY_FAIL();
    event->descriptorType = c;
    made_id = id;
    made_to = *(const int *)target->dataHandle;
    ans_have = 0;
    has_inte = 0;
    if (c == FOUR('S', 'd', 'H', 'p') && id == FOUR('p', 'i', 'n', 'g') && ret > 0) {
        ping_return = ret;
        return 0;
    }
    return (OSErr)(c == FOUR('a', 'e', 'v', 't') && ret == -1 ? 0 : -50);
}
OSErr AEPutAttributePtr(AEDesc *e, uint32_t key, uint32_t type, const void *data, int32_t size)
{
    (void)e;
    MAY_FAIL();
    if (key == FOUR('i', 'n', 't', 'e')) {
        uint32_t level;
        if (type != FOUR('e', 'n', 'u', 'm') || size != 4)
            return -50;
        if (made_id == FOUR('q', 'u', 'i', 't') && quit_inte_err)
            return quit_inte_err;
        memcpy(&level, data, 4);
        has_inte = level == FOUR('a', 'l', 'w', 'i');
        return 0;
    }
    if (key != FOUR('r', 't', 'i', 'd') || type != FOUR('l', 'o', 'n', 'g') || size != 4)
        return -50;
    memcpy(&ans_rtid, data, 4);
    ans_have |= 1;
    return 0;
}
OSErr AEPutParamPtr(AEDesc *e, uint32_t key, uint32_t type, const void *data, int32_t size)
{
    (void)e;
    MAY_FAIL();
    if (key == FOUR('e', 'r', 'r', 'n') && type == FOUR('l', 'o', 'n', 'g') && size == 4) {
        memcpy(&ans_errn, data, 4);
        ans_have |= 2;
    } else if (key == FOUR('p', 's', 'n', ' ') && type == FOUR('p', 's', 'n', ' ') && size == 8) {
        ans_psn = 500 - (int)((const ProcessSerialNumber *)data)->hi;
        ans_have |= 4;
    } else
        return -50;
    return 0;
}
OSErr AESend(const AEDesc *e, AEDesc *reply, int32_t mode, int16_t priority, int32_t timeOut, void *idle, void *filter)
{
    (void)e, (void)reply, (void)priority, (void)timeOut, (void)idle, (void)filter;
    MAY_FAIL();
    if (made_id == FOUR('p', 'i', 'n', 'g')) {
        Proc *p = &proc[made_to];
        if (mode != 2 || !handled)
            printf("FAIL: a ping without a queued reply or without a handler\n"), failures++;
        if (p->ping)
            printf("FAIL: a second ping while one is on its way\n"), failures++;
        p->ping = ping_return;
        pings++;
        return 0;
    }
    if (mode != 0x31)
        return -50;
    if (!has_inte)
        printf("FAIL: an event is sent without 'inte' = 'alwi'\n"), failures++;
    if (made_id == FOUR('q', 'u', 'i', 't')) {
        Proc *p = &proc[made_to];
        if (p->signature == FOUR('T', 'C', 'P', 'h')) { holder_quits_seen++; if (holder_asked_at_order < 0) holder_asked_at_order = norder; }
        if (front_i != made_to && made_to != stuck_i && !fail_from && !(p->mode & 0x400))
            printf("FAIL: %s asked while not in front\n", p->name), failures++;
        if (p->does == SEND_FAILS)
            return send_err;
        p->asked = 1;
        p->asked_at = ticks;
        if (p->does == ASKS)
            enter(p, QUESTION);
        order[norder++] = made_to;
        if (p->does == STARTS_THEN_QUITS) /* another program appears while nobody is waiting yet */
            p->after = 30;
    } else if (made_id == FOUR('a', 'n', 's', 'r') && made_to == 2) {
        answers++;
        ans_eventid = made_id;
        for (int i = 0; i < nproc; i++) if (proc[i].alive && proc[i].signature == FOUR('T', 'C', 'P', 'h')) holder_alive_at_answer++;
        if (ans_errn == 0)
            for (int i = 0; i < nproc; i++)
                if (proc[i].alive && !(proc[i].mode & 0x400) && proc[i].signature != FOUR('M', 'A', 'C', 'S') &&
                    proc[i].signature != FOUR('S', 'd', 'H', 'p'))
                    printf("FAIL: \"all gone\" with %s alive (call %ld, %ld calls, error %d)\n", proc[i].name,
                           fail_from, fail_n, fail_err), failures++;
        if (ans_have != 7)
            printf("FAIL: the answer is not complete\n"), failures++;
        /* the Finder to the front for a message, and only then */
        if (finder_fronted != (ans_errn != 0 && ans_errn != -128))
            printf("FAIL: error %d answered with the Finder %sbrought to the front\n", (int)ans_errn,
                   finder_fronted ? "" : "not "), failures++;
        if (finder_fronted && !fail_from && front_i != made_to)
            printf("FAIL: the Finder is not in front at its message\n"), failures++;
    } else
        return -50;
    return 0;
}

#define CHECK(x) \
    do { \
        if (!(x)) \
            printf("FAIL %s:%d: %s\n", __func__, __LINE__, #x), failures++; \
    } while (0)

static void run(int me)
{
    self_i = me;
    reply_id = 0;
    for (int i = 0; i < nproc; i++) /* a ping of an earlier helper: its reply goes nowhere */
        proc[i].ping = 0;
    ShutdownHelperMain();
    if (handled && !fail_from)
        printf("FAIL: the reply handler stays installed\n"), failures++;
    handled = 0;
}

/* The decision, look by look: `looks` looks, `step` ticks apart, with the same inputs; the last result. */
static int looks(StopState *st, StopInputs *in, int n, uint32_t step)
{
    int result = kGoOn;
    for (int i = 0; i < n && result == kGoOn; i++) {
        in->now += step;
        in->waited += step;
        result = shutdown_decide(st, in);
    }
    return result;
}

/* asked, in front, takes high-level events, its question up, no reply */
static StopInputs asked_program(void)
{
    StopInputs in = {0};
    in.now = 5000;
    in.alive = in.target_in_front = in.takes_events = in.was_front = in.windows_known = in.dialog = 1;
    return in;
}

static void test_decide_cancel(void)
{
    StopState st = {0};
    StopInputs in = asked_program();
    CHECK(looks(&st, &in, 10000, 10) == kGoOn); /* the question stands: no time limit */
    in.dialog = 0;
    in.replied = 1;
    CHECK(looks(&st, &in, 6, 10) == kGoOn);       /* 0 .. 50 ticks after the reply */
    CHECK(looks(&st, &in, 1, 10) == kStopQuietly); /* 60 */
}

static void test_decide_dont_save(void)
{
    StopState st = {0};
    StopInputs in = asked_program();
    CHECK(looks(&st, &in, 10, 10) == kGoOn);
    in.alive = 0;
    CHECK(looks(&st, &in, 1, 10) == kNextProgram);
}

static void test_decide_long_save(void)
{
    StopState st = {0};
    StopInputs in = asked_program();
    CHECK(looks(&st, &in, 10, 10) == kGoOn);
    in.dialog = 0; /* Save: one look, nothing else runs for 15 s, then a few looks before it is gone */
    CHECK(looks(&st, &in, 1, 10) == kGoOn);
    CHECK(looks(&st, &in, 1, 15 * 60) == kGoOn);
    CHECK(looks(&st, &in, 3, 10) == kGoOn);
    in.alive = 0;
    CHECK(looks(&st, &in, 1, 10) == kNextProgram);
    in = asked_program(); /* with a progress window and time for the others */
    st = (StopState){0};
    CHECK(looks(&st, &in, 10, 10) == kGoOn);
    in.dialog = 0;
    in.more_windows = 1;
    CHECK(looks(&st, &in, 15 * 6, 10) == kGoOn);
}

static void test_decide_silent_after_dialog(void)
{
    StopState st = {0};
    StopInputs in = asked_program();
    CHECK(looks(&st, &in, 10, 10) == kGoOn);
    in.dialog = 0;
    CHECK(looks(&st, &in, 60, 10) == kGoOn); /* 0 .. 590 ticks */
    CHECK(looks(&st, &in, 1, 10) == kStopQuietly);
    st = (StopState){0}; /* a second dialog starts the 10 s again */
    in = asked_program();
    CHECK(looks(&st, &in, 1, 10) == kGoOn);
    in.dialog = 0;
    CHECK(looks(&st, &in, 50, 10) == kGoOn);
    in.dialog = 1;
    CHECK(looks(&st, &in, 1, 10) == kGoOn);
    in.dialog = 0;
    CHECK(looks(&st, &in, 60, 10) == kGoOn);
    CHECK(looks(&st, &in, 1, 10) == kStopQuietly);
    in = asked_program(); /* no dialog was ever seen: no limit */
    in.dialog = 0;
    st = (StopState){0};
    CHECK(looks(&st, &in, 10000, 10) == kGoOn);
}

static void test_decide_second_document(void)
{
    StopState st = {0};
    StopInputs in = asked_program();
    CHECK(looks(&st, &in, 10, 10) == kGoOn);
    in.dialog = 0; /* a reply between the two questions */
    in.replied = 1;
    CHECK(looks(&st, &in, 6, 10) == kGoOn);
    in.dialog = 1; /* the second question, within the second */
    CHECK(looks(&st, &in, 1000, 10) == kGoOn);
    in.dialog = 0; /* the old reply is gone with the new ping */
    in.replied = 0;
    CHECK(looks(&st, &in, 3, 10) == kGoOn);
    in.replied = 1; /* Cancel */
    CHECK(looks(&st, &in, 6, 10) == kGoOn);
    CHECK(looks(&st, &in, 1, 10) == kStopQuietly);
}

static void test_decide_reply_with_dialog(void)
{
    StopState st = {0};
    StopInputs in = asked_program();
    in.replied = 1;
    CHECK(looks(&st, &in, 10000, 10) == kGoOn);
    in.windows_known = 0; /* the windows cannot be read: as without the rule */
    in.dialog = 0;
    CHECK(looks(&st, &in, 10000, 10) == kGoOn);
}

static void test_decide_as_before(void)
{
    StopState st = {0};
    StopInputs in = asked_program();
    in.dialog = 0;
    in.replied = 0;
    in.now = UINT32_MAX - 100; /* TickCount() wraps */
    CHECK(looks(&st, &in, 10000, 10) == kGoOn);
    in.target_in_front = 0; /* the user clicks another program */
    in.other_front_ticks = 179;
    CHECK(looks(&st, &in, 1, 10) == kGoOn);
    in.other_front_ticks = 180;
    CHECK(looks(&st, &in, 1, 10) == kStopQuietly);
    in.other_front_ticks = 0;
    in.target_in_front = 1;
    in.new_program = 1;
    CHECK(looks(&st, &in, 1, 10) == kStopQuietly);
    in.new_program = 0;
    in.was_front = 0; /* never in front: named after 120 s */
    in.target_in_front = 0;
    in.waited = 120 * 60 - 11;
    CHECK(looks(&st, &in, 1, 10) == kGoOn);
    CHECK(looks(&st, &in, 1, 10) == kStopNamed);
    in.target_in_front = 1;
    in.takes_events = 0; /* no high-level events: named after 5 s, whatever it shows or answers */
    in.was_front = in.replied = 1;
    in.waited = 0;
    CHECK(looks(&st, &in, 29, 10) == kGoOn);
    CHECK(looks(&st, &in, 1, 10) == kStopNamed);
    in.new_program = 1; /* the user's choice goes before the name */
    CHECK(looks(&st, &in, 1, 10) == kStopQuietly);
}

/* ------------------------------------------------------------------ the same with the made-up programs */
static int asking(const char *name, uint32_t after)
{
    int a = add(name, "ttxt", 0x58F0, ASKS, after);
    front_i = a;
    return a;
}

static void test_cancel(void)
{
    for (int kind = 0; kind < 3; kind++) { /* plain; a dialog of its own all the time; never answers a ping */
        reset();
        add("ResEdit", "RSED", 0xF8D0, QUITS, 60);
        int a = asking("SimpleText", LONG_WAIT);
        proc[a].last_answer = CANCEL;
        proc[a].find_dialog = kind == 1;
        proc[a].deaf = kind == 2;
        uint32_t t0 = ticks, waited;
        run(helper("Shut Down Helper"));
        waited = ticks - t0 - LONG_WAIT;
        CHECK(answers == 0 && norder == 1 && proc[a].alive && !finder_fronted);
        CHECK(state_writes == 0 && !strcmp(state_text, "running=1\n")); /* cancelled: not ended */
        CHECK(theme_changes == 0 && theme_alias[3] == 1);                /* nor a theme confirmed */
        CHECK(kind == 2 ? waited >= 10 * 60 && waited < 11 * 60 : waited >= 60 && waited < 100);
        /* and a second Shut Down asks again */
        proc[a].last_answer = DONT_SAVE;
        run(helper("Shut Down Helper"));
        CHECK(!proc[a].alive && answers == 1 && ans_errn == 0 && norder == 3);
        CHECK(state_writes == 1 && !strcmp(state_text, "running=0\n"));
    }
}

static void test_save_and_dont_save(void)
{
    for (int kind = 0; kind < 4; kind++) { /* Don't Save; Save: quick, 15 s alone, 15 s with a progress window */
        reset();
        int a = asking("SimpleText", 600);
        proc[a].last_answer = kind ? SAVE : DONT_SAVE;
        proc[a].saving = kind == 1 ? 30 : 15 * 60;
        proc[a].save_blocks = kind == 2;
        proc[a].progress = kind == 3;
        run(helper("Shut Down Helper"));
        CHECK(!proc[a].alive && answers == 1 && ans_errn == 0);
    }
    /* the limit of the rule: 15 s that let others run, without a progress window and without reading events */
    reset();
    int a = asking("SimpleText", 600);
    proc[a].last_answer = SAVE;
    proc[a].saving = 15 * 60;
    run(helper("Shut Down Helper"));
    CHECK(proc[a].alive && answers == 0);
}

static void test_two_documents(void)
{
    static const uint32_t gaps[] = {0, 10, 30, 50};
    for (size_t g = 0; g < sizeof gaps / sizeof gaps[0]; g++)
        for (int second = 0; second < 2; second++) { /* Don't Save, Cancel on the second */
            reset();
            int a = asking("BBEdit", 600);
            proc[a].docs = 2;
            proc[a].between = gaps[g];
            proc[a].last_answer = second ? CANCEL : DONT_SAVE;
            run(helper("Shut Down Helper"));
            CHECK(proc[a].alive == second && answers == !second && proc[a].docs == second);
        }
}

static void test_reply_with_dialog(void)
{
    reset(); /* a movable dialog: pings are answered while the question is up */
    int a = asking("SimpleText", LONG_WAIT);
    proc[a].dialog_answers = 1;
    run(helper("Shut Down Helper"));
    CHECK(!proc[a].alive && answers == 1 && ans_errn == 0 && pings > 100 && replies_taken > 100);
}

static void test_user_leaves_the_question(void)
{
    reset();
    int a = asking("SimpleText", LONG_WAIT);
    int h = helper("Shut Down Helper");
    proc[a].does = USER_SWITCHES;
    proc[a].after = 600;
    run(h);
    CHECK(answers == 0 && proc[a].alive);
}

static void test_nothing_open(void)
{
    reset();
    run(helper("Shut Down Helper"));
    CHECK(norder == 0 && answers == 1 && ans_rtid == FOUR('s', 'h', 'u', 't') && ans_errn == 0);
    /* the state is written and flushed before the Finder is answered, and the file is closed */
    CHECK(state_writes == 1 && state_written_after_answers == 0 && state_flushed == 2 && state_open == 0); /* 2: the theme too */
    CHECK(!strcmp(state_text, "running=0\n"));
    /* a theme on trial is confirmed, before the Finder is answered */
    CHECK(theme_changes == 1 && theme_changed_after_answers == 0 && theme_alias[3] == 0 && theme_open == 0);
    for (int kind = 0; kind < 4; kind++) { /* a failed start stays; no file, no resource: silent */
        reset();
        theme_alias[3] = (char)(kind == 0 ? 2 : 1);
        theme_unopenable = kind == 1;
        theme_absent = kind == 2;
        if (kind == 3)
            theme_alias[3] = 0;
        run(helper("Shut Down Helper"));
        CHECK(answers == 1 && ans_errn == 0 && theme_changes == 0 && theme_open == 0);
        CHECK(theme_alias[3] == (kind == 0 ? 2 : kind == 3 ? 0 : 1));
    }
    reset();
    run(helper("Restart Helper"));
    CHECK(norder == 0 && answers == 1 && ans_rtid == FOUR('r', 'e', 's', 't') && ans_errn == 0);
}

/* The theme's confirmation at Shut Down needs the Finder's answer (TM-2); the switch-off does not. */
static void test_theme_needs_the_finder(void)
{
    static const int kinds[] = {FINDER_ANSWERS, FINDER_SILENT, FINDER_CRASH_LOOP, FINDER_ANSWER_THEN_CRASH};
    for (int k = 0; k < 4; k++) {
        reset();
        finder_does = kinds[k];
        uint32_t t0 = ticks;
        run(helper("Restart Helper"));
        CHECK(answers == 1 && ans_errn == 0 && !strcmp(state_text, "running=0\n"));
        CHECK(pings == 1 && ticks - t0 >= 2 * 60 && ticks - t0 < 3 * 60);
        CHECK(theme_changes == (k == 0) && theme_alias[3] == (k != 0) && theme_open == 0);
    }
    for (int count = 0; count <= 2; count += 2) { /* no start on trial: no ping, no wait */
        reset();
        theme_alias[3] = (char)count;
        finder_does = FINDER_SILENT;
        uint32_t t0 = ticks;
        run(helper("Shut Down Helper"));
        CHECK(answers == 1 && pings == 0 && theme_changes == 0 && ticks - t0 < 60);
    }
}

static void test_other_name(void)
{
    reset();
    add("SimpleText", "ttxt", 0x58F0, QUITS, 60);
    run(helper("Shut Down Helper copy"));
    CHECK(norder == 0 && answers == 0);
}

static void test_skips_and_order(void)
{
    reset();
    int a = add("ResEdit", "RSED", 0xF8D0, QUITS, 60);
    int b = add("SimpleText", "ttxt", 0x58F0, QUITS, 600);
    add("Print Monitor", "prnt", 0x1400, STAYS, 0); /* background only */
    int c = add("ClarisWorks", "BOBO", 0x58F0, QUITS, 6000);
    front_i = b;
    run(helper("Shut Down Helper"));
    /* the front one, then what comes forward: here the last started */
    CHECK(norder == 3 && order[0] == b && order[1] == c && order[2] == a);
    CHECK(!proc[a].alive && !proc[b].alive && !proc[c].alive && answers == 1 && ans_errn == 0);
    CHECK(!finder_fronted);
}

static void test_finder_in_front(void)
{
    reset();
    int a = add("ResEdit", "RSED", 0xF8D0, QUITS, 60);
    run(helper("Shut Down Helper")); /* the Finder is in front: the list's order */
    CHECK(norder == 1 && order[0] == a && answers == 1 && ans_errn == 0);
}

static void test_long_wait(void)
{
    reset(); /* an unanswered question: waited for silently, then the program quits and it goes on */
    int b = add("ResEdit", "RSED", 0xF8D0, QUITS, 60);
    int a = add("SimpleText", "ttxt", 0x58F0, QUITS, LONG_WAIT);
    front_i = a;
    uint32_t t0 = ticks;
    run(helper("Restart Helper"));
    CHECK(ticks - t0 >= LONG_WAIT);
    CHECK(norder == 2 && order[0] == a && order[1] == b && !proc[a].alive && !proc[b].alive);
    CHECK(answers == 1 && ans_errn == 0 && ans_rtid == FOUR('r', 'e', 's', 't') && !finder_fronted);
}

/* A program that is only slow is not judged before it answers, and a question that stands for 10 minutes is
 * waited for. */
static void test_slow_and_asking(void)
{
    StopState st = {0};
    StopInputs in = asked_program();
    in.dialog = 0;
    CHECK(looks(&st, &in, 700, 10) == kGoOn);
    in.replied = 1;
    CHECK(looks(&st, &in, 7, 10) == kStopQuietly);
    reset();
    int a = add("SimpleText", "ttxt", 0x58F0, ASKS, 10 * 60 * 60); /* the user thinks for 10 minutes */
    front_i = a;
    uint32_t t0 = ticks;
    run(helper("Shut Down Helper"));
    CHECK(answers == 1 && ans_errn == 0 && !proc[a].alive && ticks - t0 >= 10 * 60 * 60);
}

static void test_tick_count_wraps(void)
{
    reset();
    ticks = ticks_at_reset = UINT32_MAX - 1000; /* TickCount() wraps during the wait */
    int a = add("SimpleText", "ttxt", 0x58F0, QUITS, LONG_WAIT);
    front_i = a;
    int h = helper("Shut Down Helper");
    run(h);
    CHECK(ticks < LONG_WAIT + 1000 && !proc[a].alive && answers == 1 && ans_errn == 0);
}

static void test_user_goes_elsewhere_late(void)
{
    reset();
    int a = add("SimpleText", "ttxt", 0x58F0, USER_SWITCHES, LONG_WAIT);
    front_i = a;
    uint32_t t0 = ticks;
    run(helper("Shut Down Helper"));
    CHECK(answers == 0 && proc[a].alive);
    CHECK(ticks - t0 >= LONG_WAIT + 3 * 60 && ticks - t0 < LONG_WAIT + 10 * 60);
}

static void test_never_in_front(void)
{
    reset(); /* the question cannot be seen: the message after 120 s, and the Mac stays on */
    int a = add("SimpleText", "ttxt", 0x58F0, STAYS, 0);
    stuck_i = a;
    int h = helper("Shut Down Helper");
    uint32_t t0 = ticks;
    run(h);
    CHECK(norder == 1 && proc[a].alive && front_i == 2);
    CHECK(answers == 1 && ans_errn == -1712 && ans_psn == a && finder_fronted);
    CHECK(ticks - t0 >= 120 * 60 && ticks - t0 < 130 * 60);
}

static void test_user_leaves_at_once(void)
{
    reset(); /* in front when asked, left before the first look: a quiet stop */
    int a = add("SimpleText", "ttxt", 0x58F0, USER_SWITCHES, 0);
    front_i = a;
    uint32_t t0 = ticks;
    run(helper("Shut Down Helper"));
    CHECK(answers == 0 && proc[a].alive && ticks - t0 < 600);
}

static void test_cannot_send(void)
{
    reset();
    int a = add("Old Program", "oldp", 0x0800, SEND_FAILS, 0);
    front_i = a;
    run(helper("Shut Down Helper"));
    CHECK(answers == 1 && ans_errn == -609 && ans_psn == a && finder_fronted && front_i == 2);
    reset(); /* userCanceledErr: the Finder shows nothing, so it stays where it is */
    a = add("Old Program", "oldp", 0x0800, SEND_FAILS, 0);
    front_i = a;
    send_err = -128;
    run(helper("Shut Down Helper"));
    CHECK(answers == 1 && ans_errn == -128 && !finder_fronted && front_i == a);
}

static void test_cannot_put_inte(void)
{
    reset(); /* 'quit' cannot be made: an error answer that names the program, never "all gone" */
    int a = add("SimpleText", "ttxt", 0x58F0, QUITS, 60);
    front_i = a;
    quit_inte_err = -108;
    run(helper("Shut Down Helper"));
    CHECK(norder == 0 && proc[a].alive);
    CHECK(answers == 1 && ans_errn == -108 && ans_psn == a && finder_fronted);
}

static void test_user_goes_elsewhere(void)
{
    reset();
    int a = add("SimpleText", "ttxt", 0x58F0, USER_SWITCHES, 300);
    front_i = a;
    uint32_t t0 = ticks;
    run(helper("Shut Down Helper"));
    CHECK(answers == 0 && proc[a].alive && ticks - t0 < 600);
}

static void test_user_starts_something(void)
{
    reset();
    int a = add("SimpleText", "ttxt", 0x58F0, USER_STARTS, 300);
    front_i = a;
    run(helper("Shut Down Helper"));
    CHECK(answers == 0 && norder == 1);
}

static void test_started_in_between(void)
{
    reset();
    int a = add("SimpleText", "ttxt", 0x58F0, STARTS_THEN_QUITS, 0);
    front_i = a;
    int h = helper("Shut Down Helper");
    /* a program that is there when the second is chosen, but was not at the start */
    int b = add("Late", "late", 0x58F0, QUITS, 30);
    run(h);
    CHECK(norder == 2 && order[0] == a && order[1] == b && answers == 1);
}

static void test_two_helpers(void)
{
    reset();
    int a = add("SimpleText", "ttxt", 0x58F0, QUITS, 60);
    int first = helper("Shut Down Helper"), second = helper("Restart Helper");
    front_i = a;
    run(first); /* the older one ends at once */
    CHECK(norder == 0 && answers == 0);
    run(second); /* the newer one goes on, although the older one is still listed */
    CHECK(norder == 1 && answers == 1 && ans_rtid == FOUR('r', 'e', 's', 't'));
}

static void test_newer_helper_arrives(void)
{
    reset();
    int a = add("SimpleText", "ttxt", 0x58F0, HELPER_ARRIVES, 300);
    front_i = a;
    uint32_t t0 = ticks;
    run(helper("Shut Down Helper"));
    CHECK(answers == 0 && proc[a].alive && ticks - t0 < 400);
}

static void test_program_takes_no_events(void)
{
    reset();
    int a = add("Old 68K", "old6", 0x5880, STAYS, 0);
    front_i = a;
    uint32_t t0 = ticks;
    run(helper("Shut Down Helper"));
    CHECK(answers == 1 && ans_errn == -1712 && ans_psn == a);
    CHECK(ticks - t0 >= 5 * 60 && ticks - t0 < 12 * 60);
}

static void test_slow_start(void)
{
    reset(); /* a program still being started when Shut Down is chosen: waited for, then asked */
    int b = add("Slow", "slow", 0x58F0, QUITS, 30);
    proc[b].loading = 600;
    run(helper("Shut Down Helper"));
    CHECK(norder == 1 && order[0] == b && answers == 1 && ans_errn == 0);
}

/* Every call that can fail, at every position, with several codes, once, a few times in a row, and from then on. */
static int scenario(int which)
{
    int a, h;
    reset();
    switch (which) {
    case 0: /* one program that quits only after a long time */
        a = add("Slow", "slow", 0x58F0, QUITS, 120 * 60);
        front_i = a;
        return helper("Shut Down Helper");
    case 1: /* two that quit, one of them after a while */
        a = add("ResEdit", "RSED", 0xF8D0, QUITS, 90);
        add("SimpleText", "ttxt", 0x58F0, QUITS, 30);
        front_i = a;
        return helper("Restart Helper");
    case 2: /* one quits, the one behind it (no high-level events) stays */
        add("Keeps", "keep", 0x5880, STAYS, 0);
        a = add("SimpleText", "ttxt", 0x58F0, QUITS, 30);
        front_i = a;
        return helper("Shut Down Helper");
    case 3: /* the only program was started after the helper: a list cut off behind the helper would miss it */
        h = helper("Shut Down Helper");
        add("Late", "late", 0x5880, STAYS, 0);
        return h;
    case 4: /* two questions, both answered with Don't Save */
        a = asking("BBEdit", 90);
        proc[a].docs = 2;
        proc[a].between = 30;
        return helper("Shut Down Helper");
    case 5: /* a Save that takes a while, pings answered while the question is up */
        a = asking("SimpleText", 90);
        proc[a].last_answer = SAVE;
        proc[a].saving = 120;
        proc[a].progress = proc[a].dialog_answers = 1;
        return helper("Restart Helper");
    default: /* a program started after the helper, the Finder in front */
        add("Slow", "slow", 0x58F0, QUITS, 120 * 60);
        h = helper("Shut Down Helper");
        add("Late", "late", 0x5880, STAYS, 0);
        return h;
    }
}

static void test_every_error(void)
{
    static const OSErr codes[] = {-600, -50, -1, -108, -128, -609, -1712};
    static const long runs[] = {1, 2, 3, 7, 1000000};
    long tried = 0;

    for (int which = 0; which < 7; which++) {
        int h = scenario(which);
        run(h);
        long total = call_no < 4000 ? call_no : 4000; /* the long waits repeat the same calls */
        for (long at = 1; at <= total; at += at < 600 ? 1 : 7)
            for (size_t c = 0; c < sizeof codes / sizeof codes[0]; c++)
                for (size_t n = 0; n < sizeof runs / sizeof runs[0]; n++) {
                    h = scenario(which);
                    fail_from = at;
                    fail_n = runs[n];
                    fail_err = codes[c];
                    run(h); /* AESend checks "all gone" against the made-up processes */
                    tried++;
                }
    }
    printf("errors injected in %ld runs\n", tried);
}

/* F-58 + round 30: the network holder (background only, 'TCPh') is asked to quit after every ordinary program has agreed, so that TCP/IP is switched off cleanly (one DHCPRELEASE, no run marker left). */
static int holder(uint32_t after, int does) { return add("TCP/IP Holder", "TCPh", 0x1480, does, after); }
static void test_holder_quits_last(void)
{
    uint32_t t0;
    reset();
    int a = add("SimpleText", "ttxt", 0x58F0, QUITS, 300);
    int h = holder(30, QUITS);
    front_i = a;
    t0 = ticks;
    run(helper("Shut Down Helper"));
    CHECK(!proc[a].alive && !proc[h].alive && answers == 1 && ans_errn == 0);
    CHECK(holder_quits_seen == 1 && holder_alive_at_answer == 0);
    CHECK(norder == 2 && order[0] == a && order[1] == h && holder_asked_at_order == 1); /* after the program, not before */
    CHECK(ticks - t0 < 300 + 200);
    reset();
    h = holder(30, QUITS);
    run(helper("Restart Helper"));
    CHECK(!proc[h].alive && answers == 1 && ans_rtid == FOUR('r', 'e', 's', 't') && ans_errn == 0 && holder_quits_seen == 1);
}
static void test_holder_not_running(void)
{
    uint32_t t0;
    reset();
    theme_alias[3] = 0; /* no start on trial: the theme's ping (TM-2) has its own timing tests; this one measures the holder alone */
    add("Print Monitor", "prnt", 0x1400, STAYS, 0); /* another background program: not asked */
    t0 = ticks;
    run(helper("Shut Down Helper"));
    CHECK(answers == 1 && ans_errn == 0 && norder == 0 && holder_quits_seen == 0);
    CHECK(ticks - t0 < 120); /* no delay at all: the same as without it */
}
/* Merge of the network holder (quit_holder) with the theme confirmation (TM-2): both happen, in this order, before the Finder is answered. */
static void test_holder_and_theme(void)
{
    int h;
    reset(); /* a start on trial */
    h = holder(30, QUITS);
    run(helper("Shut Down Helper"));
    CHECK(!proc[h].alive && holder_quits_seen == 1 && answers == 1 && ans_errn == 0);
    CHECK(theme_changes == 1 && theme_changed_after_answers == 0 && theme_alias[3] == 0 && theme_open == 0);
    CHECK(holder_alive_at_answer == 0);
}
static void test_holder_silent(void)
{
    uint32_t t0;
    reset();
    theme_alias[3] = 0; /* no start on trial: this one measures the holder alone */
    int h = holder(0, STAYS);
    t0 = ticks;
    run(helper("Shut Down Helper"));
    CHECK(proc[h].alive && answers == 1 && ans_errn == 0 && holder_quits_seen == 1); /* shut down all the same */
    CHECK(ticks - t0 >= 5 * 60 - 10 && ticks - t0 < 5 * 60 + 120); /* about 5 s, not a server wait */
}
static void test_holder_cancel(void)
{
    reset();
    int a = add("BBEdit", "R*ch", 0x58F0, ASKS, 600);
    proc[a].last_answer = CANCEL;
    int h = holder(30, QUITS);
    front_i = a;
    run(helper("Shut Down Helper"));
    CHECK(proc[a].alive && proc[h].alive && answers == 0 && holder_quits_seen == 0); /* Cancel: TCP/IP stays on */
    reset();
    a = add("SimpleText", "ttxt", 0x58F0, USER_SWITCHES, 600);
    h = holder(30, QUITS);
    front_i = a;
    run(helper("Shut Down Helper"));
    CHECK(proc[h].alive && answers == 0 && holder_quits_seen == 0);
}
static void test_holder_send_fails(void)
{
    reset();
    int h = holder(0, SEND_FAILS);
    uint32_t t0 = ticks;
    run(helper("Shut Down Helper"));
    CHECK(proc[h].alive && answers == 1 && ans_errn == 0 && ticks - t0 < 5 * 60 + 120);
}
/* Round 54 (holder SIZE flags): the shipping holder carries the SIZE flags 0x14C0 (background only + high-level-event aware, as the Shut Down
 * Helper), the process mode word the helper reads. kHolderShipping = that; kHolderOrdinary = 0x58E0, the flags the holder had until 2026-12-26. */
enum { kHolderShipping = 0x14C0, kHolderOrdinary = 0x58E0 };
/* (a) background-only holder + one ordinary program that agrees: the program is asked first, the holder LAST, then the session end and the answer */
static void test_holder_14c0_asked_last(void)
{
    reset();
    int a = add("SimpleText", "ttxt", 0x58F0, QUITS, 300);
    int h = add("TCP/IP Holder", "TCPh", kHolderShipping, QUITS, 30);
    front_i = a;
    run(helper("Shut Down Helper"));
    CHECK(!proc[a].alive && !proc[h].alive && answers == 1 && ans_errn == 0);
    CHECK(norder == 2 && order[0] == a && order[1] == h && holder_asked_at_order == 1);
    CHECK(state_writes == 1 && !strcmp(state_text, "running=0\n") && holder_alive_at_answer == 0);
}
/* (b) the ordinary program answers Cancel to its "save?" question: the 0x14C0 holder is NOT asked, no session end is written, the Finder is not answered */
static void test_holder_14c0_cancel_keeps_network(void)
{
    reset();
    int a = add("BBEdit", "R*ch", 0x58F0, ASKS, 600);
    proc[a].last_answer = CANCEL;
    int h = add("TCP/IP Holder", "TCPh", kHolderShipping, QUITS, 30);
    front_i = a;
    run(helper("Shut Down Helper"));
    CHECK(proc[a].alive && proc[h].alive && answers == 0 && !finder_fronted);
    CHECK(holder_quits_seen == 0 && holder_asked_at_order < 0 && norder == 1 && order[0] == a);
    CHECK(state_writes == 0 && !strcmp(state_text, "running=1\n"));
}
/* (c) REGRESSION CASE (documents the behaviour of the holder flagged as an ordinary program, 0x58E0, as every test disk before round 54 had it):
 * the holder is listed among the programs and asked in the helper's order (the front program, else the first of the list), i.e. BEFORE the user's other program has agreed. The expected
 * result below is the wrong order; it is what the shipping flags 0x14C0 avoid. */
static void test_holder_ordinary_flags_regression_asked_first(void)
{
    reset();
    int h = add("TCP/IP Holder", "TCPh", kHolderOrdinary, QUITS, 30); /* started by Control Panels Startup: earlier in the list */
    int a = add("SimpleText", "ttxt", 0x58F0, QUITS, 300);            /* the user's program, started later; the Finder is in front */
    run(helper("Shut Down Helper"));
    printf("note: ordinary-flagged holder: norder=%d first=%s holder_asked_at_order=%d\n", norder,
           norder ? proc[order[0]].name : "-", holder_asked_at_order);
    CHECK(norder >= 2 && order[0] == h && order[1] == a && holder_asked_at_order == 0); /* the holder FIRST: the wrong order */
    (void)a;
}
int main(void)
{
    test_holder_14c0_asked_last();
    test_holder_14c0_cancel_keeps_network();
    test_holder_ordinary_flags_regression_asked_first();
    test_holder_quits_last();
    test_holder_not_running();
    test_holder_and_theme();
    test_holder_silent();
    test_holder_cancel();
    test_holder_send_fails();
    test_decide_cancel();
    test_decide_dont_save();
    test_decide_long_save();
    test_decide_silent_after_dialog();
    test_decide_second_document();
    test_decide_reply_with_dialog();
    test_decide_as_before();
    test_slow_and_asking();
    test_cancel();
    test_save_and_dont_save();
    test_two_documents();
    test_reply_with_dialog();
    test_user_leaves_the_question();
    test_nothing_open();
    test_theme_needs_the_finder();
    test_other_name();
    test_skips_and_order();
    test_finder_in_front();
    test_long_wait();
    test_never_in_front();
    test_user_leaves_at_once();
    test_tick_count_wraps();
    test_user_goes_elsewhere_late();
    test_cannot_send();
    test_cannot_put_inte();
    test_user_goes_elsewhere();
    test_user_starts_something();
    test_started_in_between();
    test_two_helpers();
    test_newer_helper_arrives();
    test_program_takes_no_events();
    test_slow_start();
    test_every_error();
    printf(failures ? "%d failures\n" : "all passed (%d failures)\n", failures);
    return failures != 0;
}
