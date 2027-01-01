/* Host tests of source/copland/system/tcpip_holder_logic.h (the TCP/IP holder's logic) against a fake backend.
 * Owner decision 2026-12-25: the holder writes NO file and keeps NO log; these tests prove that the logic's only effects are the calls below
 * (disk times, SET_ADDR, open, IFACE_DOWN, close) and the reports to the module. */
#include <stdio.h>
#include <string.h>
#include "ns_abi.h"
#include "tcpip_holder_logic.h"
#include "dnrcalls.h"

static int passed, failed;
#define CHECK(c, what) do { if (c) passed++; else { failed++; printf("  FAIL %s  (%s:%d)\n", what, __FILE__, __LINE__); } } while (0)
#define IP(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))

typedef struct {
    char calls[64]; int ncalls;
    int rc_disk, rc_addr, rc_open, rc_down, rc_close;
    int ack_n, ack_after_reports; int reports[16], nreports, load_rc; TcSettings load_set; int loads, closes_n;
    TcSettings last_set; int rc_seed_start, rc_seed_refresh;
} Fk;
static void note(Fk *f, char c) { if (f->ncalls < 63) { f->calls[f->ncalls++] = c; f->calls[f->ncalls] = 0; } }
static int k_disk(void *c) { note(c, 'D'); return ((Fk *)c)->rc_disk; }
static int k_addr(void *c, const TcSettings *s) { Fk *f = c; note(c, 'A'); f->last_set = *s; return f->rc_addr; }
static int k_open(void *c) { note(c, 'O'); return ((Fk *)c)->rc_open; }
static int k_down(void *c) { note(c, 'd'); return ((Fk *)c)->rc_down; }
static int k_close(void *c) { note(c, 'C'); ((Fk *)c)->closes_n++; return ((Fk *)c)->rc_close; }
static int k_load(void *c, TcSettings *s) { Fk *f = c; f->loads++; *s = f->load_set; return f->load_rc; }
static void k_report(void *c, int st, int er) { Fk *f = c; if (er == (int)TC_HE_ACK_GONE) { f->ack_n++; f->ack_after_reports = f->nreports; return; } if (f->nreports < 16) f->reports[f->nreports++] = st; }
static int k_seed_s(void *c) { note(c, 'S'); return ((Fk *)c)->rc_seed_start; }
static int k_seed_f(void *c) { note(c, 'F'); return ((Fk *)c)->rc_seed_refresh; }
static ThIo mkio(Fk *f) { ThIo io; io.ctx = f; io.disk_times = k_disk; io.set_addr = k_addr; io.ctl_open = k_open; io.if_down = k_down; io.ctl_close = k_close; io.load_settings = k_load; io.report = k_report; io.seed_start = 0; io.seed_refresh = 0; return io; }

static void t_names(void)
{
    static const char prefs[] = TC_PREFS_NAME;
    printf("== Pascal names (net29: the settings file was never found because its length byte was 19, not 18)\n");
    CHECK((unsigned char)prefs[0] == sizeof prefs - 2u && !strcmp(prefs + 1, "TCP/IP Preferences"), "TC_PREFS_NAME: length byte = the text length");
}

static void t_start(void)
{
    Fk f; ThIo io; ThHolder h; TcSettings s;
    printf("== start, stop, order\n");
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h); tc_defaults(&s);
    CHECK(!th_should_start(&s), "a fresh install (connect=off): the holder is not started");
    CHECK(th_start(&io, &h, &s) == TC_E_START && f.ncalls == 0 && h.state == TH_OFF, "start with connect=off: nothing is called");
    s.connect = TC_CONNECT_ETHERNET; s.configure = TC_CONFIGURE_MANUAL; s.address = IP(224, 0, 0, 1); s.mask = IP(255, 255, 255, 0);
    CHECK(!th_should_start(&s), "typed numbers that fail the check: not started");
    tc_defaults(&s); s.connect = TC_CONNECT_ETHERNET;
    CHECK(th_start(&io, &h, &s) == TC_OK && !strcmp(f.calls, "DAO") && h.state == TH_RUNNING, "order: disk times, SET_ADDR, open+link; running");
    CHECK(th_start(&io, &h, &s) == TC_OK && !strcmp(f.calls, "DAO"), "a second start does nothing");
    th_request_quit(&h);
    CHECK(h.quit == 1 && !strcmp(f.calls, "DAO"), "the quit handler only sets the flag");
    CHECK(th_tick(&io, &h) == 1 && !strcmp(f.calls, "DAOdC") && h.state == TH_OFF, "the next pass: IFACE_DOWN (release), then close; the program leaves");
    CHECK(th_tick(&io, &h) == 1 && !strcmp(f.calls, "DAOdC"), "nothing more happens");
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h); th_start(&io, &h, &s);
    CHECK(th_tick(&io, &h) == 0 && !strcmp(f.calls, "DAO"), "a running holder, no quit flag: a tick calls nothing");
    /* failures */
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h); f.rc_disk = 5;
    CHECK(th_start(&io, &h, &s) == TC_OK && h.disk_times_rc == 5 && h.state == TH_RUNNING, "the disk reads failing is not fatal");
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h); f.rc_addr = TC_E_ADDRESS;
    CHECK(th_start(&io, &h, &s) == TC_E_ADDRESS && !strcmp(f.calls, "DA") && h.state == TH_FAILED && h.error == TC_E_ADDRESS, "SET_ADDR refused: failed, nothing opened");
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h); f.rc_open = TC_E_START;
    CHECK(th_start(&io, &h, &s) == TC_E_START && !strcmp(f.calls, "DAOC") && h.state == TH_FAILED, "open fails: the half-open stream is closed again");
    /* manual settings reach SET_ADDR as typed */
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h); tc_defaults(&s); s.connect = TC_CONNECT_ETHERNET; s.configure = TC_CONFIGURE_MANUAL; s.address = IP(10, 0, 0, 9); s.mask = IP(255, 255, 255, 0);
    CHECK(th_start(&io, &h, &s) == TC_OK && f.last_set.configure == TC_CONFIGURE_MANUAL && f.last_set.address == IP(10, 0, 0, 9), "typed settings are handed over");
}

static void t_sleep(void)
{
    Fk f; ThIo io; ThHolder h; TcSettings s;
    printf("== sleep and wake (not used in B4: kept and tested)\n");
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h); tc_defaults(&s); s.connect = TC_CONNECT_ETHERNET;
    CHECK(th_start(&io, &h, &s) == TC_OK, "start");
    th_sleep(&io, &h);
    CHECK(h.state == TH_SLEEPING && !strcmp(f.calls, "DAOdC"), "sleep: IFACE_DOWN, then closed");
    th_sleep(&io, &h);
    CHECK(!strcmp(f.calls, "DAOdC"), "a second sleep does nothing");
    f.load_set = s;
    CHECK(th_wake(&io, &h) == TC_OK && h.state == TH_RUNNING && !strcmp(f.calls, "DAOdCDAO") && f.loads == 1, "wake: settings read again, started again");
    /* wake with the settings now off */
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h); th_start(&io, &h, &s); th_sleep(&io, &h);
    tc_defaults(&f.load_set);                                                /* connect = off */
    CHECK(th_wake(&io, &h) == TC_E_START && h.state == TH_OFF && h.quit == 1 && strcmp(f.calls, "DAOdC") == 0, "wake with connect=off in the settings: nothing is started, the program is to leave");
    CHECK(th_tick(&io, &h) == 1 && strcmp(f.calls, "DAOdC") == 0, "and it leaves without touching the closed stream");
    /* quit from SLEEPING or FAILED does not close a closed stream */
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h); th_start(&io, &h, &s); th_sleep(&io, &h);
    th_request_quit(&h);
    CHECK(th_tick(&io, &h) == 1 && f.closes_n == 1 && !strchr(f.calls + 4, 'd'), "quit while sleeping: no second close, no second IFACE_DOWN");
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h); f.rc_addr = TC_E_ADDRESS; th_start(&io, &h, &s);
    th_request_quit(&h);
    CHECK(th_tick(&io, &h) == 1 && f.closes_n == 0 && strcmp(f.calls, "DA") == 0, "quit after a failed start: nothing closed again");
}

static void t_helper_gone(void)
{
    Fk f; ThIo io; ThHolder h; TcSettings s;
    printf("== the previous holder stopped: the record is acknowledged once, NOTHING is written\n");
    CHECK((uint32_t)TC_HE_HELPER_GONE == (uint32_t)DNRC_HE_HELPER_GONE, "the holder constant equals the module constant");
    CHECK((uint32_t)TC_HE_ACK_GONE == (uint32_t)DNRC_HE_ACK_GONE && (uint32_t)TC_HE_CLOSING == (uint32_t)DNRC_HE_CLOSING, "ACK and CLOSING constants equal the module's");
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h); tc_defaults(&s); s.connect = TC_CONNECT_ETHERNET;
    h.helper_gone = 1;
    CHECK(th_start(&io, &h, &s) == TC_OK && f.ack_n == 1 && h.helper_gone == 0, "acknowledged once at the start");
    CHECK(f.ack_after_reports == 2 && f.reports[0] == TC_HS_STARTING && f.reports[1] == TC_HS_RUNNING, "the acknowledgement comes after STARTING and RUNNING (the module takes it only from the live holder)");
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h);
    CHECK(th_start(&io, &h, &s) == TC_OK && f.ack_n == 0, "no record: no acknowledgement");
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h); f.rc_open = TC_E_START; h.helper_gone = 1;
    CHECK(th_start(&io, &h, &s) == TC_E_START && f.ack_n == 0 && h.helper_gone == 1, "a failed start keeps the record (not acknowledged)");
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h); th_start(&io, &h, &s);
    f.rc_close = -45; f.nreports = 0; h.quit = 1;
    CHECK(th_tick(&io, &h) == 1 && f.reports[0] == TC_HS_FAILED && f.reports[f.nreports - 1] == TC_HS_NONE, "a failing control close is reported (FAILED) before NONE");
}

static void t_reports(void)
{
    Fk f; ThIo io; ThHolder h; TcSettings s;
    printf("== reports to the module, one holder at a time\n");
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h); tc_defaults(&s); s.connect = TC_CONNECT_ETHERNET; th_start(&io, &h, &s);
    CHECK(f.nreports == 2 && f.reports[0] == TC_HS_STARTING && f.reports[1] == TC_HS_RUNNING, "start reports STARTING, then RUNNING");
    th_sleep(&io, &h); th_request_quit(&h); th_tick(&io, &h);
    CHECK(f.reports[f.nreports - 2] == TC_HS_SLEEPING && f.reports[f.nreports - 1] == TC_HS_NONE, "sleep reports SLEEPING; quit reports NONE");
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h); f.rc_addr = TC_E_ADDRESS; th_start(&io, &h, &s);
    CHECK(f.reports[f.nreports - 1] == TC_HS_FAILED, "a failed start reports FAILED");
    { TcInfo in;
      memset(&in, 0, sizeof in); in.have = 1; in.holder_state = TC_HS_RUNNING;
      CHECK(!th_may_start(&in), "the holder refuses to start when one is running");
      in.holder_state = TC_HS_FAILED; CHECK(th_may_start(&in), "a failed one does not block a new start");
      in.holder_state = TC_HS_NONE; in.on = 1; CHECK(!th_may_start(&in), "the module being on blocks it too");
      in.have = 0; CHECK(th_may_start(&in), "no answer: may start"); }
}

static void t_seed(void)
{
    Fk f; ThIo io; ThHolder h; TcSettings s; unsigned i;
    printf("== seed file (round 35f): read at the start, refresh only at a clean off, never fatal, no timer\n");
    tc_defaults(&s); s.connect = TC_CONNECT_ETHERNET;
    memset(&f, 0, sizeof f); io = mkio(&f); io.seed_start = k_seed_s; io.seed_refresh = k_seed_f; th_init(&h);
    CHECK(th_start(&io, &h, &s) == TC_OK && !strcmp(f.calls, "DSAO"), "order: disk reads, SEED FILE, SET_ADDR, open (the seed is in the pool before the first address is asked for)");
    for (i = 0; i < 100000u; i++) (void)th_tick(&io, &h);
    CHECK(!strcmp(f.calls, "DSAO"), "100000 ticks of a running holder (days of a loop pass): the seed file is NOT written (no timer: a write every few minutes would keep the disk from resting)");
    th_request_quit(&h);
    CHECK(th_tick(&io, &h) == 1 && !strcmp(f.calls, "DSAOFdC"), "clean off: the new seed is written FIRST (stream still open), then IFACE_DOWN, then the close");
    CHECK(th_tick(&io, &h) == 1 && !strcmp(f.calls, "DSAOFdC"), "and only once");
    /* never fatal */
    memset(&f, 0, sizeof f); io = mkio(&f); io.seed_start = k_seed_s; io.seed_refresh = k_seed_f; th_init(&h); f.rc_seed_start = 7; f.rc_seed_refresh = 2;
    CHECK(th_start(&io, &h, &s) == TC_OK && h.state == TH_RUNNING && h.seed_rc == 7, "a seed file that cannot be read or written does not stop the start");
    th_request_quit(&h);
    CHECK(th_tick(&io, &h) == 1 && !strcmp(f.calls, "DSAOFdC") && h.state == TH_OFF, "a refresh that fails does not stop the way out");
    /* without the hooks (older callers, tests) nothing is called */
    memset(&f, 0, sizeof f); io = mkio(&f); th_init(&h);
    CHECK(th_start(&io, &h, &s) == TC_OK && !strcmp(f.calls, "DAO") && h.seed_rc == 0, "no seed hooks: the old order");
    /* a failed start does not write a seed at the end; a sleeping holder (closed stream) is not asked either */
    memset(&f, 0, sizeof f); io = mkio(&f); io.seed_start = k_seed_s; io.seed_refresh = k_seed_f; th_init(&h); f.rc_addr = TC_E_ADDRESS;
    CHECK(th_start(&io, &h, &s) == TC_E_ADDRESS && !strcmp(f.calls, "DSA"), "SET_ADDR refused: the seed was read once, nothing else");
    th_request_quit(&h); (void)th_tick(&io, &h);
    CHECK(strchr(f.calls, 'F') == NULL, "quitting a failed holder (stream never open) does not write a seed");
}

static void t_hb_lock(void)
{
    int on = 1;
    printf("== the heartbeat lock after the stop\n");
    CHECK(th_may_delete_lock(0, &on) == 0 && on == 1, "no answer in time: the lock is neither deleted nor given up");
    CHECK(th_may_delete_lock(1, &on) == 1 && on == 0, "answered: delete it");
    CHECK(th_may_delete_lock(1, &on) == 0, "no lock: nothing to delete");
}

int main(void)
{
    printf("tcpip_holder tests\n");
    t_names();
    t_start();
    t_sleep();
    t_helper_gone();
    t_reports();
    t_seed();
    t_hb_lock();
    printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
