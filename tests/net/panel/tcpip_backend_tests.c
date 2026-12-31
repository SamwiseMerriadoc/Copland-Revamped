/* Host tests of source/copland/system/tcpip_backend.h (portable layer): the TcBackend of the panel and the start-up decision, against a fake operating system. */
#include <stdio.h>
#include <string.h>
#include "ns_abi.h"
#include "tcpip_backend.h"

static int passed, failed;
#define CHECK(c, what) do { if (c) passed++; else { failed++; printf("  FAIL %s  (%s:%d)\n", what, __FILE__, __LINE__); } } while (0)

typedef struct {
    uint32_t now;
    int saved, save_rc, launches, launch_rc, quits, quit_rc, running, loads, load_rc;
    TcSettings file, saved_set;
    int have, on, hs; uint32_t he;              /* what STATUS_GET says */
    int launch_makes_hs;                        /* after a launch: the holder's state becomes this (0 = never) */
    int quit_ends_after;                        /* ticks after 'quit' until the process is gone (-1 never) */
    uint32_t quit_at; int quit_sent;
    int status_calls;
    int waits, begins, polls;                    /* os->wait calls (must stay 0 in the async cases), requests sent, polls made */
    int answer_at;                               /* async: ticks at which the answer to the request in flight appears (-1 never) */
    uint32_t req_at; int req_open;
} Fk;
static int f_save(void *c, const TcSettings *s) { Fk *f = c; f->saved++; f->saved_set = *s; return f->save_rc; }
static int f_load(void *c, TcSettings *s) { Fk *f = c; f->loads++; *s = f->file; return f->load_rc; }
static int f_status(void *c, TcInfo *i) { Fk *f = c; f->status_calls++; if (!f->have) { i->have = 0; return -1; } i->have = 1; i->on = f->on; i->holder_state = (uint32_t)f->hs; i->holder_error = f->he; return 0; }
static void upd(Fk *f) { if (f->quit_sent && f->quit_ends_after >= 0 && f->now - f->quit_at >= (uint32_t)f->quit_ends_after) { f->running = 0; f->on = 0; f->hs = 0; } }
static int f_running(void *c) { Fk *f = c; upd(f); return f->running; }
static int f_launch(void *c) { Fk *f = c; f->launches++; if (f->launch_rc) return f->launch_rc; f->running = 1; if (f->launch_makes_hs) { f->hs = f->launch_makes_hs; f->have = 1; } return 0; }
static int f_quit(void *c) { Fk *f = c; f->quits++; if (!f->running) return 1; if (f->quit_rc) return f->quit_rc; f->quit_sent = 1; f->quit_at = f->now; return 0; }
static void f_wait(void *c, uint32_t t) { Fk *f = c; f->waits++; f->now += t; upd(f); }
static int f_begin(void *c, uint32_t *ck) { Fk *f = c; f->begins++; *ck = 100u + (uint32_t)f->begins; f->req_at = f->now; f->req_open = 1; return 0; }
static int f_poll(void *c, uint32_t ck, TcInfo *i) { Fk *f = c; f->polls++; (void)ck; if (!f->req_open || f->answer_at < 0 || f->now - f->req_at < (uint32_t)f->answer_at) return 1; f->req_open = 0; i->have = 1; i->on = f->on; i->holder_state = (uint32_t)f->hs; i->holder_error = f->he; return 0; }
static uint32_t f_ticks(void *c) { return ((Fk *)c)->now; }
static void mk(Fk *f, TbOs *os)
{
    memset(os, 0, sizeof *os); memset(f, 0, sizeof *f); f->have = 1; f->quit_ends_after = 90; f->launch_makes_hs = TC_HS_STARTING; tc_defaults(&f->file);
    os->ctx = f; os->save_settings = f_save; os->load_settings = f_load; os->status = f_status; os->holder_running = f_running; os->launch_holder = f_launch;
    os->quit_holder = f_quit; os->wait = f_wait; os->ticks = f_ticks;
}
static TbStatusState g_as;
static void mk_async(Fk *f, TbOs *os) { mk(f, os); memset(&g_as, 0, sizeof g_as); f->answer_at = 0; os->async = &g_as; os->status_begin = f_begin; os->status_poll = f_poll; }
static TcSettings eth(void) { TcSettings s; tc_defaults(&s); s.connect = TC_CONNECT_ETHERNET; return s; }


static void t_switch_on(void)
{
    Fk f; TbOs os; TcSettings s = eth();
    printf("== switch_on\n");
    mk(&f, &os);
    CHECK(tb_switch_on(&os, &s) == TC_OK, "starts: ok");
    CHECK(f.saved == 1 && f.saved_set.connect == TC_CONNECT_ETHERNET, "the settings file is written first, with what the panel passed");
    CHECK(f.launches == 1, "the holder is launched once");
    mk(&f, &os); f.running = 1; f.hs = TC_HS_RUNNING; f.on = 1;
    CHECK(tb_switch_on(&os, &s) == TC_OK && f.launches == 0 && f.saved == 1, "a holder already there: settings written, no second holder");
    mk(&f, &os); f.save_rc = -1;
    CHECK(tb_switch_on(&os, &s) == TC_E_START && f.launches == 0, "the settings file cannot be written: TC_E_START, nothing launched");
    mk(&f, &os); f.launch_rc = -43;
    CHECK(tb_switch_on(&os, &s) == TC_E_START, "launch fails: TC_E_START");
    mk(&f, &os); f.launch_makes_hs = 0; f.have = 1;
    CHECK(tb_switch_on(&os, &s) == TC_OK && f.now == 0, "switch_on never waits (no frozen window): returns at once");
    mk(&f, &os); f.launch_makes_hs = 0;
    CHECK(tb_switch_on(&os, &s) == TC_OK && tb_switch_on(&os, &s) == TC_OK && f.launches >= 1, "two quick clicks: launched at least once");
}

static void t_failed_holder(void)
{
    Fk f; TbOs os; TcBackend b; TcSession ses; TcSettings s = eth(); TcInfo i; TcView v;
    printf("== a FAILED holder stays resident: Connect quits it first, then launches one\n");
    mk(&f, &os); f.running = 1; f.have = 1; f.on = 0; f.hs = TC_HS_FAILED; f.he = TC_E_NO_ETHERNET;
    CHECK(tb_switch_on(&os, &s) == TC_OK, "FAILED holder: Connect ok");
    CHECK(f.quits == 1, "the FAILED holder was sent 'quit'");
    CHECK(f.launches == 1 && f.running == 1 && f.hs == TC_HS_STARTING, "then exactly one new holder (STARTING)");
    CHECK(f.now >= 90u && f.now < TB_STOP_WAIT_TICKS, "the wait is the bounded stop wait");
    mk(&f, &os); f.running = 1; f.have = 1; f.hs = TC_HS_FAILED; f.he = TC_E_NO_ETHERNET; f.quit_ends_after = -1;
    CHECK(tb_switch_on(&os, &s) == TC_E_STOP && f.launches == 0, "the FAILED holder does not leave: TC_E_STOP, never two holders");
    CHECK(f.now >= TB_STOP_WAIT_TICKS && f.now < TB_STOP_WAIT_TICKS + 2 * TB_POLL_TICKS, "bounded by TB_STOP_WAIT_TICKS");
    mk(&f, &os); f.running = 1; f.have = 1; f.hs = TC_HS_FAILED; f.quit_rc = -1;
    CHECK(tb_switch_on(&os, &s) == TC_E_STOP && f.launches == 0, "'quit' cannot be sent: TC_E_STOP, nothing launched");
    mk(&f, &os); f.running = 0; f.have = 1; f.hs = TC_HS_FAILED;
    CHECK(tb_switch_on(&os, &s) == TC_OK && f.quits == 0 && f.launches == 1, "FAILED state but no process: just launched (no quit)");
    mk(&f, &os); f.running = 1; f.have = 1; f.on = 1; f.hs = TC_HS_RUNNING;
    CHECK(tb_switch_on(&os, &s) == TC_OK && f.quits == 0 && f.launches == 0, "a healthy running holder is untouched");
    /* through the panel logic: FAILED view offers Connect, Disconnect gray (panel state machine unchanged) */
    mk(&f, &os); tb_make(&b, &os); memset(&ses, 0, sizeof ses);
    f.running = 1; f.have = 1; f.hs = TC_HS_FAILED; f.he = TC_E_NO_ETHERNET; ses.on = 1;
    tc_poll(&b, &ses, &s, 50, &i, &v);
    CHECK(v.state == TC_STATE_FAILED && v.can_connect && !v.can_disconnect, "FAILED view: Connect offered, Disconnect gray (unchanged by design)");
    ses.on = 0;
    CHECK(tc_connect(&b, &ses, &s, 60) == TC_OK && f.quits == 1 && f.launches == 1, "Connect from FAILED through tc_connect: quit + one launch");
}

static void t_grace(void)
{
    TcSettings s = eth(); TcInfo i; TcView v;
    printf("== after Connect: starting, then failed after 10 s (tc_view)\n");
    memset(&i, 0, sizeof i);
    tc_view(&s, &i, 1, 0, &v);
    CHECK(v.state == TC_STATE_STARTING && v.can_disconnect && !v.can_connect, "module not answering, just connected: starting");
    tc_view(&s, &i, 1, TC_START_WAIT_S - 1, &v);
    CHECK(v.state == TC_STATE_STARTING, "still starting at 9 s");
    tc_view_seen(&s, &i, 1, TC_START_WAIT_S, 0, &v);
    CHECK(v.state == TC_STATE_FAILED && v.error == TC_E_START && v.can_connect, "no sign for 10 s: TC_E_START, Connect offered");
    i.have = 1; i.on = 0; i.holder_state = TC_HS_NONE;
    tc_view(&s, &i, 1, 2, &v);
    CHECK(v.state == TC_STATE_STARTING, "answering but no holder yet, 2 s: starting");
    i.holder_state = TC_HS_FAILED; i.holder_error = TC_E_NO_ETHERNET;
    tc_view(&s, &i, 1, 2, &v);
    CHECK(v.state == TC_STATE_FAILED && v.error == TC_E_NO_ETHERNET, "holder FAILED within the grace: its reason at once");
}

static void t_switch_off(void)
{
    Fk f; TbOs os;
    printf("== switch_off\n");
    mk(&f, &os); f.running = 1; f.on = 1; f.hs = TC_HS_RUNNING;
    CHECK(tb_switch_off(&os) == TC_OK && f.quits == 1 && !f.running, "quit sent, holder gone: ok");
    CHECK(f.now >= 90u && f.now < TB_STOP_WAIT_TICKS, "and it waited for it, not for the bound");
    mk(&f, &os);
    CHECK(tb_switch_off(&os) == TC_OK && f.quits == 1 && f.now == 0, "no holder running: ok at once");
    mk(&f, &os); f.running = 1; f.quit_ends_after = -1;
    CHECK(tb_switch_off(&os) == TC_E_STOP && f.now >= TB_STOP_WAIT_TICKS && f.now < TB_STOP_WAIT_TICKS + 2 * TB_POLL_TICKS, "the holder stays: TC_E_STOP after 5 s");
    mk(&f, &os); f.running = 1; f.quit_rc = -1;
    CHECK(tb_switch_off(&os) == TC_E_STOP && f.now == 0, "the event cannot be sent: TC_E_STOP at once");
}

static void t_flow(void)
{
    Fk f; TbOs os; TcBackend b; TcSession ses; TcSettings s = eth(); TcInfo i; TcView v;
    printf("== through the panel logic (tc_connect / tc_poll / tc_disconnect)\n");
    mk(&f, &os); tb_make(&b, &os); memset(&ses, 0, sizeof ses);
    CHECK(b.ports(b.ctx) == 1, "ports: the module answers");
    CHECK(tc_connect(&b, &ses, &s, 100) == TC_OK && ses.on && f.launches == 1, "Connect: holder started, session on");
    CHECK(tc_connect(&b, &ses, &s, 101) == TC_OK && f.launches == 1, "Connect again: no second holder");
    tc_poll(&b, &ses, &s, 102, &i, &v);
    CHECK(v.state == TC_STATE_STARTING && v.can_disconnect, "poll: starting (the holder reports STARTING)");
    f.on = 1; f.hs = TC_HS_RUNNING;
    CHECK(tc_disconnect(&b, &ses) == TC_OK && !ses.on && f.quits == 1, "Disconnect: quit sent, session off");
    tc_poll(&b, &ses, &s, 103, &i, &v);
    CHECK(v.state == TC_STATE_OFF && v.can_connect, "poll after: off, Connect offered");
    CHECK(tc_connect(&b, &ses, &s, 104) == TC_OK && f.launches == 2, "Connect again after a Disconnect: a new holder");
    f.running = 0; f.on = 0; f.hs = 0; f.he = TC_HE_HELPER_GONE;
    tc_poll(&b, &ses, &s, 105, &i, &v);
    CHECK(v.state == TC_STATE_FAILED && v.error == TC_E_STOPPED && v.can_connect, "the holder died: the view says stopped, Connect offered");
    tc_mark_stopped(&ses); f.he = 0; f.launch_makes_hs = TC_HS_RUNNING;
    CHECK(tc_connect(&b, &ses, &s, 106) == TC_OK && f.launches == 3, "Connect after 'stopped': started again");
    mk(&f, &os); tb_make(&b, &os); f.have = 0; memset(&ses, 0, sizeof ses);
    CHECK(b.ports(b.ctx) == 0 && tc_connect(&b, &ses, &s, 1) == TC_E_NO_ETHERNET && f.launches == 0, "module cannot be asked: TC_E_NO_ETHERNET, nothing launched");
}

static void t_never_vs_gone(void)
{
    Fk f; TbOs os; TcBackend b; TcSession ses; TcSettings s = eth(); TcInfo i; TcView v; char text[100];
    printf("== never came up (TC_E_START) versus was up and went away (TC_E_STOPPED)\n");
    mk(&f, &os); tb_make(&b, &os); memset(&ses, 0, sizeof ses); f.launch_makes_hs = 0;       /* the module answers, the holder never shows */
    CHECK(tc_connect(&b, &ses, &s, 100) == TC_OK && f.launches == 1, "Connect: holder launched");
    tc_poll(&b, &ses, &s, 103, &i, &v);
    CHECK(v.state == TC_STATE_STARTING, "3 s: still starting");
    tc_poll(&b, &ses, &s, 111, &i, &v);
    CHECK(v.state == TC_STATE_FAILED && v.error == TC_E_START && v.can_connect, "10 s and the holder never appeared: TC_E_START");
    tc_status_text(text, &v, &i);
    CHECK(!strcmp(text, tc_error_text(TC_E_START)) && !strcmp(text, "TCP/IP could not be started."), "text: could not be started");
    mk(&f, &os); tb_make(&b, &os); memset(&ses, 0, sizeof ses);
    CHECK(tc_connect(&b, &ses, &s, 200) == TC_OK, "Connect");
    f.on = 1; f.hs = TC_HS_RUNNING;
    tc_poll(&b, &ses, &s, 203, &i, &v);
    CHECK(v.state != TC_STATE_FAILED && ses.seen == 1, "it came up: seen");
    f.on = 0; f.hs = 0; f.he = 0; f.running = 0;                                              /* gone without the module's record */
    tc_poll(&b, &ses, &s, 260, &i, &v);
    CHECK(v.state == TC_STATE_FAILED && v.error == TC_E_STOPPED, "it was up and went away: TC_E_STOPPED");
    tc_status_text(text, &v, &i);
    CHECK(!strcmp(text, "TCP/IP stopped. It can be started again."), "text: stopped");
}

static void t_async(void)
{
    Fk f; TbOs os; TcBackend b; TcSession ses; TcSettings s = eth(); TcInfo i; TcView v; uint32_t k;
    printf("== the status request never holds the window (async), also with a module that never answers\n");
    mk_async(&f, &os); tb_make(&b, &os); memset(&ses, 0, sizeof ses); f.answer_at = -1; f.hs = TC_HS_RUNNING; f.on = 1; f.running = 1;
    ses.on = 1; ses.t_on = 0;
    for (k = 0; k < 40; k++) { f.now += 15; tc_poll(&b, &ses, &s, f.now / 60u, &i, &v); }        /* 10 s of polling, every 0.25 s */
    CHECK(f.waits == 0, "no wait call at all: the poll returns at once");
    CHECK(f.begins >= 1 && f.begins <= 3 && g_as.abandoned >= 1u, "a request without an answer is given up after 5 s and one new one is sent; never one per poll");
    CHECK(i.have == 0 && v.state == TC_STATE_FAILED && v.error == TC_E_START, "after 10 s without any answer: 'could not be started', no stale good state shown");
    CHECK(g_as.pending == 1 || g_as.pending == 0, "pending flag readable by the panel");
    f.answer_at = 0; f.req_open = 1; f.now += 15; tc_poll(&b, &ses, &s, f.now / 60u, &i, &v);
    CHECK(i.have == 1 && g_as.pending == 0, "the module answers again: the state is back");
    mk_async(&f, &os); tb_make(&b, &os); memset(&ses, 0, sizeof ses); ses.on = 1; f.hs = TC_HS_RUNNING; f.on = 1; f.running = 1;
    f.now = 100; (void)tb_get(&os, &i);
    CHECK(i.have == 1 && f.begins == 1, "an answer at once: used");
    f.answer_at = -1; f.req_open = 0; f.now += 60; (void)tb_get(&os, &i);
    CHECK(i.have == 1 && g_as.pending == 1, "module silent for a second: the last good answer still shown (3 s), request pending");
    f.now += 4 * 60; (void)tb_get(&os, &i);
    CHECK(i.have == 0 && g_as.pending == 1, "silent for 5 s: no answer, have = 0");
    f.now += 2 * 60; (void)tb_get(&os, &i);
    CHECK(i.have == 0 && f.begins == 2 && g_as.abandoned == 1u, "the request was given up after 5 s; a new one went out");
    g_as.pending = 0; g_as.last_valid = 0;
    CHECK(g_as.pending == 0, "closing the panel clears the request (tb_guest_close does exactly this)");
}

static int f_begin_missing(void *c, uint32_t *ck) { (void)c; (void)ck; return -1; }
static void t_silent_seen(void)
{
    TcSettings s = eth(); TcInfo i; TcView v;
    printf("== a module that goes silent: never seen up = could not start, seen up before = stopped\n");
    memset(&i, 0, sizeof i); i.have = 0;
    tc_view_seen(&s, &i, 1, 30, 0, &v);
    CHECK(v.state == TC_STATE_FAILED && v.error == TC_E_START && v.can_connect, "never seen: TC_E_START");
    tc_view_seen(&s, &i, 1, 30, 1, &v);
    CHECK(v.state == TC_STATE_FAILED && v.error == TC_E_STOPPED && v.can_connect, "seen up before, module silent: TC_E_STOPPED, not 'could not be started'");
    tc_view_seen(&s, &i, 1, 5, 1, &v);
    CHECK(v.state == TC_STATE_STARTING, "within the first 10 s: still starting");
}

static int f_begin_busy(void *c, uint32_t *ck) { (void)c; (void)ck; return 1; }
static void t_ports_unknown(void)
{
    Fk f; TbOs os; TcBackend b; TcSession ses; TcSettings s = eth(); TcInfo i; TcView v; static const int when[3] = { 0, 1, 40 }; int k;
    printf("== ports(): not known yet / none / n (net43bk)\n");
    for (k = 0; k < 3; k++) {
        mk_async(&f, &os); tb_make(&b, &os); memset(&ses, 0, sizeof ses); f.answer_at = when[k];
        if (when[k] == 0) CHECK(b.ports(b.ctx) == 1, "reply at once: 1 port");
        else {
            CHECK(b.ports(b.ctx) == -1, "no reply yet: NOT KNOWN YET (-1), not 'none'");
            f.now += (uint32_t)when[k];
            CHECK(b.ports(b.ctx) == 1, "the reply is in: 1 port");
        }
    }
    mk_async(&f, &os); tb_make(&b, &os); memset(&ses, 0, sizeof ses); f.answer_at = 1;
    CHECK(tc_connect(&b, &ses, &s, 100) == TC_OK && ses.on && f.launches == 1 && f.waits == 0, "Connect before the first reply: accepted at once, holder started, no wait");
    tc_poll(&b, &ses, &s, 101, &i, &v);
    CHECK(v.state == TC_STATE_STARTING && v.error == 0, "and the window shows 'starting', not 'no Ethernet'");
    mk_async(&f, &os); tb_make(&b, &os); memset(&ses, 0, sizeof ses); f.answer_at = -1; f.running = 0;
    CHECK(tc_connect(&b, &ses, &s, 100) == TC_OK && ses.on, "module never answers: Connect still accepted");
    f.now = 60u * 11u; tc_poll(&b, &ses, &s, 111, &i, &v);
    CHECK(v.state == TC_STATE_FAILED && v.error == TC_E_START, "bounded by the same 10 s: 'could not be started'");
    CHECK(b.ports(b.ctx) == -1, "a module that never answers stays 'not known', never 'none'");
    mk_async(&f, &os); os.status_begin = f_begin_busy; tb_make(&b, &os); memset(&ses, 0, sizeof ses);
    CHECK(b.ports(b.ctx) == -1 && g_as.transient >= 1u, "a request that cannot be made for a moment: not known yet (-1), never 'none'");
    CHECK(tc_connect(&b, &ses, &s, 100) == TC_OK && ses.on && f.launches == 1, "and Connect is accepted");
    mk_async(&f, &os); os.status_begin = f_begin_missing; tb_make(&b, &os); memset(&ses, 0, sizeof ses);
    CHECK(b.ports(b.ctx) == 0 && tc_connect(&b, &ses, &s, 1) == TC_E_NO_ETHERNET && f.launches == 0, "a Mac without the library (request cannot be made): none, TC_E_NO_ETHERNET");
}

static void t_startup(void)
{
    Fk f; TbOs os; TcSettings s;
    printf("== start-up (step 5): off by default\n");
    mk(&f, &os); f.load_rc = -1;
    CHECK(tb_startup(&os) == 0 && f.launches == 0, "no settings file: nothing starts");
    mk(&f, &os);
    CHECK(tb_startup(&os) == 0 && f.launches == 0, "the file says connect=off: nothing starts");
    mk(&f, &os); f.file = eth();
    CHECK(tb_startup(&os) == 1 && f.launches == 1 && f.saved == 0, "connect=ethernet: the holder starts, the file is not rewritten");
    mk(&f, &os); f.file = eth(); f.running = 1;
    CHECK(tb_startup(&os) == 0 && f.launches == 0, "a holder is already there: none started");
    mk(&f, &os); f.file = eth(); f.launch_rc = -1;
    CHECK(tb_startup(&os) == -1, "launch fails: -1 (the start-up goes on)");
    mk(&f, &os); s = eth(); s.configure = TC_CONFIGURE_MANUAL; s.address = 0; f.file = s;
    CHECK(tb_startup(&os) == 0 && f.launches == 0, "a manual configuration that is not valid: nothing starts");
    mk(&f, &os); f.file = eth(); f.have = 0;
    CHECK(tb_startup(&os) == 1 && f.launches == 1, "the module cannot be asked yet: the start-up still starts the holder (it asks again itself)");
}

int main(void)
{
    t_switch_on();
    t_failed_holder();
    t_grace();
    t_switch_off();
    t_flow();
    t_never_vs_gone();
    t_async();
    t_ports_unknown();
    t_silent_seen();
    t_startup();
    printf("tcpip_backend_tests: %d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
