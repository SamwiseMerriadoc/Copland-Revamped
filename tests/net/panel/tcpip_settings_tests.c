/* Host tests of source/copland/system/tcpip_settings.h (the logic behind the TCP/IP panel). */
#include <stdio.h>
#include <string.h>
#include "ns_abi.h"
#include "tcpip_settings.h"

static int passed, failed;
#define CHECK(c, what) do { if (c) passed++; else { failed++; printf("  FAIL %s  (%s:%d)\n", what, __FILE__, __LINE__); } } while (0)
#define IP(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
#define LOAD(s, text) tc_load((text), strlen(text), &(s))

/* the numbers shared with the stack */
typedef char flag_up_same[TC_IFF_UP == NS_IFF_UP ? 1 : -1];
typedef char flag_link_same[TC_IFF_LINK == NS_IFF_LINK ? 1 : -1];
typedef char flag_dhcp_same[TC_IFF_DHCP == NS_IFF_DHCP ? 1 : -1];
typedef char flag_lease_same[TC_IFF_LEASE == NS_IFF_LEASE ? 1 : -1];
typedef char flag_susp_same[TC_IFF_SUSP == NS_IFF_SUSP ? 1 : -1];
typedef char dhcp_bound_same[TC_DHCP_BOUND == NS_DHCP_BOUND ? 1 : -1];
typedef char dhcp_back_same[TC_DHCP_BACKING_OFF == NS_DHCP_BACKING_OFF ? 1 : -1];
typedef char dns_max_same[TC_MAX_DNS == 2 ? 1 : -1];

static void t_ip(void)
{
    uint32_t v = 0;
    char out[24];
    static const char *const bad[] = { "", "1.2.3", "1.2.3.4.5", "256.1.1.1", "1.2.3.-4", "01.2.3.4", "1.2.3.04", " 1.2.3.4", "1.2.3.4 ", "1..3.4", "a.b.c.d", "1.2.3.4x", "1,2,3,4", "999999999999.1.1.1", "+1.2.3.4" };
    unsigned i;
    printf("== ip parse and format\n");
    CHECK(tc_parse_ip("10.0.0.50", 9, &v) && v == IP(10, 0, 0, 50), "10.0.0.50");
    CHECK(tc_parse_ip("0.0.0.0", 7, &v) && v == 0, "0.0.0.0 parses (the checks refuse it later)");
    CHECK(tc_parse_ip("255.255.255.252", 15, &v) && v == 0xFFFFFFFCu, "255.255.255.252");
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char m[64];
        snprintf(m, sizeof m, "refused: '%s'", bad[i]);
        CHECK(!tc_parse_ip(bad[i], strlen(bad[i]), &v), m);
    }
    CHECK(!tc_parse_ip("1.2.3.4", 6, &v), "length is honoured (cut inside)");
    CHECK(tc_format_ip(out, IP(192, 168, 7, 250)) == 13 && !strcmp(out, "192.168.7.250"), "format 192.168.7.250");
    CHECK(tc_format_ip(out, 0) == 7 && !strcmp(out, "0.0.0.0"), "format 0.0.0.0");
    { uint32_t a; int ok = 1; for (a = 0; a < 0xFFFFFFFFu - 1000003u; a += 1000003u) { tc_format_ip(out, a); if (!tc_parse_ip(out, strlen(out), &v) || v != a) ok = 0; } CHECK(ok, "format then parse is the identity (4000 samples)"); }
}

static void t_names(void)
{
    static const char *const bad[] = { "", ".", "a..b", ".a", "a.", "a b", "a_b", "über", "a/b" };
    unsigned i;
    char long_name[80];
    printf("== search names\n");
    CHECK(tc_name_ok("example.test", 12), "plain name");
    CHECK(tc_name_ok("a-1.b-2.c", 9), "digits and hyphens");
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        char m[48];
        snprintf(m, sizeof m, "refused: '%s'", bad[i]);
        CHECK(!tc_name_ok(bad[i], strlen(bad[i])), m);
    }
    memset(long_name, 'a', sizeof long_name);
    CHECK(tc_name_ok(long_name, 63) && !tc_name_ok(long_name, 64), "63 characters yes, 64 no");
}

static void t_validate(void)
{
    TcSettings s;
    printf("== validate\n");
    tc_defaults(&s);
    CHECK(tc_validate(&s) == TC_OK && s.connect == TC_CONNECT_OFF && s.configure == TC_CONFIGURE_DHCP && s.nsearch == 0 && s.load == TC_LOAD_ALWAYS, "defaults: off, DHCP, valid");
    s.configure = TC_CONFIGURE_MANUAL;
    CHECK(tc_validate(&s) == TC_E_ADDRESS, "manual with all zero: address");
    s.address = IP(10, 0, 0, 9); s.mask = IP(255, 255, 255, 0); s.router = IP(10, 0, 0, 1);
    CHECK(tc_validate(&s) == TC_OK, "manual 10.0.0.9/24 router .1");
    s.router = 0;
    CHECK(tc_validate(&s) == TC_OK, "no router is fine");
    s.router = IP(10, 0, 1, 1);
    CHECK(tc_validate(&s) == TC_E_ROUTER, "router outside the network");
    s.router = IP(10, 0, 0, 9);
    CHECK(tc_validate(&s) == TC_E_ROUTER, "router = our address");
    s.router = IP(10, 0, 0, 255);
    CHECK(tc_validate(&s) == TC_E_ROUTER, "router = broadcast");
    s.router = 0;
    s.mask = IP(255, 0, 255, 0);
    CHECK(tc_validate(&s) == TC_E_MASK, "mask not contiguous");
    s.mask = IP(255, 255, 255, 255);
    CHECK(tc_validate(&s) == TC_E_MASK, "mask /32");
    s.mask = IP(255, 255, 255, 0);
    s.address = IP(127, 0, 0, 1);
    CHECK(tc_validate(&s) == TC_E_ADDRESS, "loopback");
    s.address = IP(224, 0, 0, 5);
    CHECK(tc_validate(&s) == TC_E_ADDRESS, "multicast");
    s.address = IP(10, 0, 0, 0);
    CHECK(tc_validate(&s) == TC_E_ADDRESS, "network address");
    s.address = IP(10, 0, 0, 255);
    CHECK(tc_validate(&s) == TC_E_ADDRESS, "broadcast address");
    s.address = IP(10, 0, 0, 9);
    s.dns[0] = IP(10, 0, 0, 53); s.dns[1] = IP(224, 0, 0, 1);
    CHECK(tc_validate(&s) == TC_E_DNS, "second name server is multicast");
    s.dns[1] = 0;
    CHECK(tc_validate(&s) == TC_OK, "one name server");
    s.nsearch = 1; strcpy(s.search[0], "bad name");
    CHECK(tc_validate(&s) == TC_E_SEARCH, "search name with a space");
    strcpy(s.search[0], "lan.test");
    CHECK(tc_validate(&s) == TC_OK, "good search name");
    /* with DHCP the typed numbers are not looked at */
    tc_defaults(&s); s.address = IP(127, 0, 0, 1);
    CHECK(tc_validate(&s) == TC_OK, "DHCP: leftover manual numbers are not checked");
}

static void t_file(void)
{
    TcSettings s, r;
    char out[TC_FORMAT_MAX + 8];
    size_t n;
    static const char good[] = "connect=ethernet\rconfigure=manual\raddress=10.0.0.9\rmask=255.255.255.0\rrouter=10.0.0.1\rdns=10.0.0.53\rdns=10.0.0.54\rsearch=lan.test\rsearch=example.test\rload=whenneeded\r";
    printf("== the file\n");
    CHECK(LOAD(s, "") == 0 && s.connect == TC_CONNECT_OFF && s.configure == TC_CONFIGURE_DHCP, "no file (empty): the defaults, no problem");
    CHECK(LOAD(s, good) == 0 && s.connect == TC_CONNECT_ETHERNET && s.configure == TC_CONFIGURE_MANUAL && s.address == IP(10, 0, 0, 9) && s.mask == IP(255, 255, 255, 0)
          && s.router == IP(10, 0, 0, 1) && s.dns[0] == IP(10, 0, 0, 53) && s.dns[1] == IP(10, 0, 0, 54) && s.nsearch == 2 && !strcmp(s.search[1], "example.test") && s.load == TC_LOAD_WHEN_NEEDED, "a full file");
    n = tc_format(out, &s);
    CHECK(n == strlen(out) && n < TC_FORMAT_MAX, "format length");
    CHECK(strstr(out, "hostname") == NULL && strstr(out, "name=") == NULL, "no host name is ever written");
    CHECK(LOAD(r, out) == 0 && !memcmp(&r.address, &s.address, 3 * sizeof(uint32_t)) && r.dns[1] == s.dns[1] && r.nsearch == 2 && !strcmp(r.search[0], "lan.test") && r.connect == s.connect && r.load == s.load && r.configure == s.configure, "format then load gives the same settings");
    CHECK(LOAD(s, "connect=ethernet\nconfigure=dhcp\n") == 0 && s.connect == TC_CONNECT_ETHERNET, "LF line ends");
    CHECK(LOAD(s, "connect=off\r\nconfigure=dhcp\r\n") == 0, "CR LF line ends");
    CHECK(LOAD(s, "connect=ethernet") == 0 && s.connect == TC_CONNECT_ETHERNET, "last line without an end");
    CHECK(LOAD(s, "color=blue\rconnect=ethernet\r") == 1 && s.connect == TC_CONNECT_ETHERNET, "unknown key: skipped and counted, the rest is read");
    CHECK(LOAD(s, "address=10.0.0\rconnect=ethernet\r") == 1 && s.connect == TC_CONNECT_ETHERNET, "bad number: skipped and counted");
    CHECK(LOAD(s, "dns=10.0.0.1\rdns=10.0.0.2\rdns=10.0.0.3\r") == 1 && s.dns[1] == IP(10, 0, 0, 2) && s.dns[0] == IP(10, 0, 0, 1), "a third name server is counted, not kept");
    CHECK(LOAD(s, "search=a\rsearch=b\rsearch=c\rsearch=d\r") == 1 && s.nsearch == 3, "a fourth search name is counted, not kept");
    CHECK(LOAD(s, "connect=ethernet\rconfigure=manual\raddress=10.0.0.9\rmask=255.0.255.0\r") == 1 && s.configure == TC_CONFIGURE_DHCP && s.connect == TC_CONNECT_ETHERNET, "a manual configuration that fails the checks goes back to DHCP (counted), connect kept");
    { char junk[400]; unsigned i; for (i = 0; i < sizeof junk; i++) junk[i] = (char)(i * 37u + 11u); CHECK(tc_load(junk, sizeof junk, &s) >= 0 && tc_validate(&s) == TC_OK, "binary junk gives valid settings"); }
    { char big[2000]; memset(big, 'x', sizeof big); CHECK(tc_load(big, sizeof big, &s) == 1 && tc_validate(&s) == TC_OK, "a 2000-byte line is one problem"); }
    tc_defaults(&s);
    n = tc_format(out, &s);
    CHECK(!strcmp(out, "format=2\rconfigure=dhcp\rload=always\rconnect=off\rend=48:a6deeaf6\r") && n == strlen(out), "the default file: format=2, three settings with connect last (OFF), the end line");
    /* round 55 (power cut: the new text followed by the tail of a longer old one): a second connect= line is damage and reads as off; format=2 files are read only whole */
    CHECK(LOAD(s, "connect=off\rconnect=ethernet\r") > 0 && s.connect == TC_CONNECT_OFF, "two connect= lines: off");
    CHECK(LOAD(s, "connect=ethernet\rconnect=ethernet\r") > 0 && s.connect == TC_CONNECT_OFF, "two equal connect= lines: off too");
    CHECK(LOAD(s, "format=2\rconnect=ethernet\r") > 0 && s.connect == TC_CONNECT_OFF, "format=2 without its end line: off");
    tc_defaults(&s); s.connect = TC_CONNECT_ETHERNET; n = tc_format(out, &s);
    CHECK(tc_load(out, n, &r) == 0 && r.connect == TC_CONNECT_ETHERNET, "a format=2 file written by tc_format reads back, no problem");
    /* off by default on a fresh install: no file -> off, nothing to connect */
    CHECK(LOAD(s, "") == 0 && s.connect == TC_CONNECT_OFF, "fresh install: Connect via is Off");
}

static void info_connected(TcInfo *i)
{
    memset(i, 0, sizeof *i);
    i->have = 1; i->on = 1; i->flags = TC_IFF_UP | TC_IFF_LINK | TC_IFF_DHCP | TC_IFF_LEASE; i->ip = IP(10, 0, 0, 50); i->mask = IP(255, 255, 255, 0); i->gw = IP(10, 0, 0, 1);
    i->dns0 = IP(10, 0, 0, 53); i->lease_s = 3600; i->mtu = 1500; i->dhcp_state = TC_DHCP_BOUND;
}

static void t_view(void)
{
    TcSettings s;
    TcInfo i;
    TcView v;
    char text[128];
    printf("== the panel's state\n");
    tc_defaults(&s);
    memset(&i, 0, sizeof i);
    tc_view(&s, &i, 0, 0, &v);
    CHECK(v.state == TC_STATE_OFF && !v.can_connect && !v.can_disconnect, "off, Connect via Off: nothing to press");
    s.connect = TC_CONNECT_ETHERNET;
    tc_view(&s, &i, 0, 0, &v);
    CHECK(v.state == TC_STATE_OFF && v.can_connect && !v.can_disconnect, "off, Ethernet chosen: can connect");
    tc_status_text(text, &v, &i);
    CHECK(!strcmp(text, "TCP/IP is off."), "text: off");
    memset(&i, 0, sizeof i); i.have = 1; i.on = 1; i.flags = TC_IFF_LINK | TC_IFF_DHCP; i.dhcp_state = 8;
    tc_view(&s, &i, 1, 3, &v);
    CHECK(v.state == TC_STATE_STARTING && v.can_disconnect && !v.can_connect, "DHCP probing the address: starting");
    tc_status_text(text, &v, &i);
    CHECK(!strcmp(text, "Getting an address..."), "text: starting");
    tc_view(&s, &i, 1, TC_DHCP_WAIT_S, &v);
    CHECK(v.state == TC_STATE_FAILED && v.error == TC_E_DHCP_TIMEOUT, "no address after the wait: no DHCP server");
    i.dhcp_state = TC_DHCP_BACKING_OFF;
    tc_view(&s, &i, 1, 5, &v);
    CHECK(v.state == TC_STATE_FAILED && v.error == TC_E_CONFLICT, "backing off after a decline: address conflict");
    info_connected(&i);
    tc_view(&s, &i, 1, 12, &v);
    CHECK(v.state == TC_STATE_CONNECTED && v.error == TC_OK, "address and up: connected");
    tc_status_text(text, &v, &i);
    CHECK(!strcmp(text, "Connected. Your address is 10.0.0.50."), "text: connected");
    i.flags &= ~TC_IFF_LINK;
    tc_view(&s, &i, 1, 100, &v);
    CHECK(v.state == TC_STATE_NO_LINK && v.error == TC_E_NO_LINK, "no link");
    info_connected(&i); i.flags |= TC_IFF_SUSP;
    tc_view(&s, &i, 1, 100, &v);
    CHECK(v.state == TC_STATE_SLEEPING, "suspended for sleep");
    info_connected(&i); i.flags &= ~TC_IFF_UP;   /* the report before BOUND: not connected even if an address were shown */
    tc_view(&s, &i, 1, 5, &v);
    CHECK(v.state == TC_STATE_STARTING, "no UP flag: not connected");
    info_connected(&i); i.on = 0;
    tc_view(&s, &i, 1, 15, &v);
    CHECK(v.state == TC_STATE_FAILED && v.error == TC_E_STOPPED && v.can_connect && !v.can_disconnect, "the holder is gone (module says off) while the panel thinks on: STOPPED, can start again");
    tc_status_text(text, &v, &i);
    CHECK(!strcmp(text, "TCP/IP stopped. It can be started again."), "text: stopped");
    info_connected(&i); i.have = 0;
    tc_view(&s, &i, 1, 5, &v);
    CHECK(v.state == TC_STATE_STARTING, "wanted on, the stack gives no answer yet (5 s): starting (nothing waits in switch_on)");
    tc_view_seen(&s, &i, 1, 15, 0, &v);
    CHECK(v.state == TC_STATE_FAILED && v.error == TC_E_START, "wanted on, no answer for 10 s: TC_E_START");
    s.configure = TC_CONFIGURE_MANUAL;
    memset(&i, 0, sizeof i); i.have = 1; i.on = 1; i.flags = TC_IFF_LINK;
    tc_view(&s, &i, 1, 500, &v);
    CHECK(v.state == TC_STATE_STARTING, "manual: no DHCP timeout (the address is set at once)");
    i.on = 0;
    tc_view(&s, &i, 0, 0, &v);
    CHECK(v.fields_editable, "manual and off: the fields can be typed in");
    tc_view(&s, &i, 1, 5, &v);
    CHECK(!v.fields_editable, "on: the fields are fixed");
}

typedef struct { int ports, on_err, off_err, calls_on, calls_off, up, linkdown, polls; TcSettings last; int st_mode, st_on, st_hs, st_he; } Fake;
static int f_ports(void *c) { return ((Fake *)c)->ports; }
static int f_on(void *c, const TcSettings *s) { Fake *f = (Fake *)c; f->calls_on++; f->last = *s; if (f->on_err == 0) f->up = 1; return f->on_err; }
static int f_off(void *c) { Fake *f = (Fake *)c; f->calls_off++; if (f->off_err == 0) f->up = 0; return f->off_err; }
static int f_get(void *c, TcInfo *i)
{
    Fake *f = (Fake *)c;
    f->polls++;
    if (f->st_mode) { memset(i, 0, sizeof *i); i->have = 1; i->on = f->st_on; i->holder_state = (uint32_t)f->st_hs; i->holder_error = (uint32_t)f->st_he; if (f->st_on) { i->flags = TC_IFF_LINK | TC_IFF_UP; i->ip = 0x0A000009u; } return 0; }
    if (!f->up) { i->have = 0; return 1; }
    info_connected(i);
    if (f->linkdown) i->flags &= ~TC_IFF_LINK;
    return 0;
}

static void t_holder_states(void)
{
    Fake f;
    TcBackend b;
    TcSession ses;
    TcSettings s;
    TcInfo i;
    TcView v;
    printf("== panel and the holder program's state\n");
    memset(&f, 0, sizeof f); f.ports = 1; f.st_mode = 1;
    b.ctx = &f; b.ports = f_ports; b.switch_on = f_on; b.switch_off = f_off; b.get = f_get;
    tc_defaults(&s); s.connect = TC_CONNECT_ETHERNET;
    memset(&ses, 0, sizeof ses);
    /* (1) the start: not STOPPED while the holder reads the disk or sets the address */
    ses.on = 1; f.st_on = 0; f.st_hs = TC_HS_STARTING;
    tc_poll(&b, &ses, &s, 5, &i, &v);
    CHECK(v.state == TC_STATE_STARTING && !v.can_connect && v.can_disconnect && v.error == TC_OK, "holder starting, module still off: STARTING, not stopped");
    f.st_hs = TC_HS_SLEEPING;
    tc_poll(&b, &ses, &s, 6, &i, &v);
    CHECK(v.state == TC_STATE_SLEEPING && !v.can_connect, "holder sleeping: SLEEPING, not stopped, Connect stays off");
    f.st_hs = TC_HS_FAILED; f.st_he = TC_E_ADDRESS;
    tc_poll(&b, &ses, &s, 7, &i, &v);
    CHECK(v.state == TC_STATE_FAILED && v.error == TC_E_ADDRESS && v.can_connect, "holder failed with a reason: that reason is shown (not stopped)");
    f.st_hs = TC_HS_NONE;
    tc_poll(&b, &ses, &s, 20, &i, &v);
    CHECK(v.state == TC_STATE_FAILED && v.error == TC_E_STOPPED, "no holder, module off, panel was on: STOPPED");
    /* (2) a freshly opened panel with a holder started at start-up */
    memset(&ses, 0, sizeof ses); f.st_on = 1; f.st_hs = TC_HS_RUNNING;
    tc_poll(&b, &ses, &s, 9, &i, &v);
    CHECK(v.state == TC_STATE_CONNECTED && !v.can_connect && v.can_disconnect, "fresh panel, holder running: connected, Connect is not offered");
    f.st_on = 0; f.st_hs = TC_HS_STARTING;
    tc_poll(&b, &ses, &s, 9, &i, &v);
    CHECK(v.state == TC_STATE_STARTING && !v.can_connect, "fresh panel, holder starting: starting, Connect is not offered");
    f.st_on = 0; f.st_hs = TC_HS_NONE;
    tc_poll(&b, &ses, &s, 9, &i, &v);
    CHECK(v.state == TC_STATE_OFF && v.can_connect, "fresh panel, nothing running: off");
    /* round 33 (b): the module still holds "TCP/IP was switched off because the holder program stopped" (something kept it loaded). A panel opened AFTERWARDS must say so too. */
    f.st_on = 0; f.st_hs = TC_HS_NONE; f.st_he = TC_HE_HELPER_GONE; memset(&ses, 0, sizeof ses);
    tc_poll(&b, &ses, &s, 9, &i, &v);
    CHECK(v.state == TC_STATE_FAILED && v.error == TC_E_STOPPED && v.can_connect && !v.can_disconnect, "fresh panel, the module holds the helper-gone record: STOPPED, Connect offered");
    {   char text[100]; tc_status_text(text, &v, &i); CHECK(strcmp(text, "TCP/IP stopped. It can be started again.") == 0, "and the status line is the approved text"); }
    f.st_he = 0; tc_poll(&b, &ses, &s, 9, &i, &v);
    CHECK(v.state == TC_STATE_OFF && v.can_connect, "the record gone (the next holder acknowledged it): off again");
    f.st_on = 1; f.st_hs = TC_HS_RUNNING; f.calls_on = 0;
    CHECK(tc_connect(&b, &ses, &s, 20) == TC_OK && f.calls_on == 0 && ses.on, "Connect with a holder already running starts no second one (the panel just takes it over)");
    f.st_on = 0; f.st_hs = TC_HS_STARTING; memset(&ses, 0, sizeof ses);
    CHECK(tc_connect(&b, &ses, &s, 21) == TC_OK && f.calls_on == 0, "Connect while one is starting: no second one");
}

static void t_flow(void)
{
    Fake f;
    TcBackend b;
    TcSession ses;
    TcSettings s;
    TcInfo i;
    TcView v;
    printf("== connect and disconnect\n");
    memset(&f, 0, sizeof f); f.ports = 1;
    b.ctx = &f; b.ports = f_ports; b.switch_on = f_on; b.switch_off = f_off; b.get = f_get;
    memset(&ses, 0, sizeof ses);
    tc_defaults(&s);
    CHECK(tc_connect(&b, &ses, &s, 10) == TC_OK && f.calls_on == 0 && !ses.on, "Connect via Off: nothing is started");
    s.connect = TC_CONNECT_ETHERNET;
    f.ports = 0;
    CHECK(tc_connect(&b, &ses, &s, 10) == TC_E_NO_ETHERNET && f.calls_on == 0 && !ses.on, "no Ethernet port: refused, nothing started");
    f.ports = 1;
    s.configure = TC_CONFIGURE_MANUAL; s.address = IP(224, 0, 0, 1); s.mask = IP(255, 255, 255, 0);
    CHECK(tc_connect(&b, &ses, &s, 10) == TC_E_ADDRESS && f.calls_on == 0, "bad manual address: refused before anything is sent");
    tc_defaults(&s); s.connect = TC_CONNECT_ETHERNET;
    f.on_err = TC_E_START;
    CHECK(tc_connect(&b, &ses, &s, 10) == TC_E_START && !ses.on && !ses.busy, "the backend fails: error, not on, not busy");
    f.on_err = 0;
    CHECK(tc_connect(&b, &ses, &s, 10) == TC_OK && ses.on && ses.t_on == 10 && f.calls_on == 2 && f.last.configure == TC_CONFIGURE_DHCP, "connect with DHCP");
    CHECK(tc_connect(&b, &ses, &s, 20) == TC_OK && f.calls_on == 2 && ses.t_on == 10, "a second connect while on does nothing");
    tc_poll(&b, &ses, &s, 15, &i, &v);
    CHECK(v.state == TC_STATE_CONNECTED && i.ip == IP(10, 0, 0, 50), "poll: connected with the stack's address");
    f.linkdown = 1;
    tc_poll(&b, &ses, &s, 16, &i, &v);
    CHECK(v.state == TC_STATE_NO_LINK, "poll: cable out");
    f.linkdown = 0;
    ses.busy = 1;
    CHECK(tc_disconnect(&b, &ses) == TC_E_BUSY && tc_connect(&b, &ses, &s, 1) == TC_E_BUSY && f.calls_off == 0, "busy: both refused");
    ses.busy = 0;
    f.off_err = 5;
    CHECK(tc_disconnect(&b, &ses) == TC_E_STOP && ses.on, "stop fails: error, still on");
    f.off_err = 0;
    CHECK(tc_disconnect(&b, &ses) == TC_OK && !ses.on && f.calls_off == 2, "disconnect");
    CHECK(tc_disconnect(&b, &ses) == TC_OK && f.calls_off == 2, "disconnect when off does nothing");
    tc_poll(&b, &ses, &s, 30, &i, &v);
    CHECK(v.state == TC_STATE_OFF && f.polls >= 3, "poll when off still asks (a holder started at start-up must be seen)");
    /* change of settings while on: bad entry leaves the connection alone, good entry disconnects and connects again */
    CHECK(tc_connect(&b, &ses, &s, 40) == TC_OK && ses.on, "on again");
    { TcSettings t = s; int on_before = f.calls_on, off_before = f.calls_off;
      t.configure = TC_CONFIGURE_MANUAL; t.address = IP(10, 0, 0, 0); t.mask = IP(255, 255, 255, 0);
      CHECK(tc_reapply(&b, &ses, &t, 50) == TC_E_ADDRESS && ses.on && f.calls_off == off_before && f.calls_on == on_before, "reapply with a bad address: the running connection is untouched");
      t.address = IP(10, 0, 0, 9);
      CHECK(tc_reapply(&b, &ses, &t, 60) == TC_OK && ses.on && ses.t_on == 60 && f.calls_off == off_before + 1 && f.calls_on == on_before + 1 && f.last.address == IP(10, 0, 0, 9), "reapply: off, then on with the new settings"); }
    f.ports = 0;
    CHECK(tc_reapply(&b, &ses, &s, 70) == TC_E_NO_ETHERNET && !ses.on, "reapply when the port has gone: it ends up off with the error");
}

static void t_text(void)
{
    int e;
    printf("== texts\n");
    for (e = 1; e < TC_E_LAST; e++) {
        const char *t = tc_error_text(e);
        char m[40];
        snprintf(m, sizeof m, "error %d has a sentence", e);
        CHECK(t[0] >= 'A' && t[0] <= 'Z' && t[strlen(t) - 1] == '.', m);
        CHECK(strstr(t, " app ") == NULL && strstr(t, "apps") == NULL, "no 'apps'");
    }
    CHECK(tc_error_text(0)[0] == '\0' && tc_error_text(99) == tc_error_text(TC_E_START) && tc_error_text(-1) == tc_error_text(TC_E_START), "ok is empty; unknown numbers give the start error");
    { char l[24]; tc_format_lease(l, 0); CHECK(!strcmp(l, "none"), "lease 0"); tc_format_lease(l, 30); CHECK(!strcmp(l, "30 s"), "lease 30 s");
      tc_format_lease(l, 2700); CHECK(!strcmp(l, "45 min"), "lease 45 min"); tc_format_lease(l, 3600); CHECK(!strcmp(l, "1 h"), "lease 1 h"); tc_format_lease(l, 9000); CHECK(!strcmp(l, "2 h 30 min"), "lease 2 h 30 min"); }
    { uint8_t mac[6] = { 0x00, 0xa0, 0x0f, 0x10, 0xFF, 0x03 }; char m[20]; tc_format_mac(m, mac); CHECK(!strcmp(m, "00:a0:0f:10:ff:03"), "mac"); }
}

int main(void)
{
    printf("tcpip_settings tests\n");
    t_ip();
    t_names();
    t_validate();
    t_file();
    t_view();
    t_flow();
    t_holder_states();
    t_text();
    printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
