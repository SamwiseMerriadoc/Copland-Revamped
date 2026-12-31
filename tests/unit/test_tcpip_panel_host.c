/*
 * Host test of what the "TCP/IP" panel shows, takes and writes (source/copland/system/tcpip_panel_logic.h),
 * against a stand-in for the network: the four TcBackend calls of tcpip_settings.h over a made-up module and
 * helper program.
 *
 * Not run by ctest:
 *   test_tcpip_panel_host --mvg FONT_TTF OUT.mvg STATE   an ImageMagick drawing of the window in a state:
 *   off, on, starting, manual, wrong, noanswer, stopped, nohardware
 */
#define _CRT_SECURE_NO_WARNINGS
#include "small_panel_preview.h"

static void tp_draw_bytes(int h, int v, const uint8_t *s, int n)
{
    char c[256];
    if (n > 255)
        n = 255;
    if (n <= 0)
        return;
    memcpy(c, s, (size_t)n);
    c[n] = 0;
    put_words(h, v, c, "start");
    keep_words(c);
}

#include "../../source/copland/system/tcpip_backend.h"
#include "../../source/copland/system/tcpip_panel_logic.h"

/* round 55: the file tc_format writes is "format=2", the settings, "end=<n>:<crc>"; `body` is the settings text between the two. The whole file must also read back clean. */
static int v2_body_is(const char *out, const char *body)
{
    TcSettings t;
    size_t b = strlen(body);
    return strncmp(out, "format=2\r", 9) == 0 && strncmp(out + 9, body, b) == 0 && strncmp(out + 9 + b, "end=", 4) == 0 && tc_load(out, strlen(out), &t) == 0;
}

static int ip_measure(const uint8_t *s, int n)
{
    (void)s;
    return n * (gSmall ? 6 : kCharWidth);
}

/* ---- the made-up network ---- */
typedef struct {
    TcInfo info;
    int ports, on_calls, off_calls, on_result, off_result, no_answer;
    int silent; /* the switch-on is accepted and no helper shows */
    TcSettings sent;
} Net;

static int net_ports(void *c)
{
    return ((Net *)c)->ports;
}

static int net_on(void *c, const TcSettings *s)
{
    Net *n = c;
    n->on_calls++;
    tc_copy(&n->sent, s);
    if (n->on_result == TC_OK && !n->silent)
        n->info.holder_state = TC_HS_STARTING;
    return n->on_result;
}

static int net_off(void *c)
{
    Net *n = c;
    n->off_calls++;
    if (n->off_result == TC_OK)
        memset(&n->info, 0, sizeof n->info);
    return n->off_result;
}

static int net_get(void *c, TcInfo *i)
{
    Net *n = c;
    if (n->no_answer)
        return 1;
    *i = n->info;
    i->have = 1;
    return 0;
}

static Net gNet;
static const TcBackend gB = {&gNet, net_ports, net_on, net_off, net_get};
static TpPanel gP;

static void open_panel(const char *file, int ports, uint32_t now)
{
    tp_init(&gP, file ? file : "", file ? (int)strlen(file) : -1, ports, now);
    (void)tp_poll(&gP, &gB, now);
}

static void fresh(const char *file)
{
    memset(&gNet, 0, sizeof gNet);
    gNet.ports = 1;
    open_panel(file, 1, 1000);
}

static void no_hardware(void)
{
    memset(&gNet, 0, sizeof gNet);
    gNet.no_answer = 1;
    open_panel(NULL, 0, 1000);
}

static void comes_up(void)
{
    gNet.info.on = 1;
    gNet.info.holder_state = TC_HS_RUNNING;
    gNet.info.flags = TC_IFF_UP | TC_IFF_LINK;
    gNet.info.ip = 0x0A000032;
    gNet.info.mask = 0xFFFFFF00;
    gNet.info.gw = 0x0A000001;
    gNet.info.dns0 = 0x0A000002;
}

static const char *status(void)
{
    static char t[kTpText];
    tp_status(&gP, t);
    return t;
}

static const char *shown(int f)
{
    static char t[256];
    static IpField scratch;
    const IpField *x = tp_shown(&gP, f, &scratch);
    memcpy(t, x->text, (size_t)x->len);
    t[x->len] = 0;
    return t;
}

static void type(int f, const char *s)
{
    gP.focus = f;
    gP.field[f].len = gP.field[f].caret = 0;
    while (*s)
        (void)tp_key(&gP, (uint8_t)*s++, 0);
}

static int press(uint32_t now)
{
    if (tp_button_disconnects(&gP)) {
        tp_disconnect(&gP, &gB, now);
        return gP.message;
    }
    if (tp_prepare_connect(&gP) != TC_OK)
        return gP.message;
    tp_connect(&gP, &gB, now);
    return gP.message;
}

static void test_fresh_and_off(void)
{
    char out[TC_FORMAT_MAX];
    fresh(NULL);
    CHECK(!strcmp(status(), "TCP/IP is off."));
    CHECK(gP.connect == TC_CONNECT_OFF && !tp_button_enabled(&gP) && tp_via_enabled(&gP));
    CHECK(tp_configure_enabled(&gP) && !tp_editable(&gP, kTpAddress) && !tp_editable(&gP, kTpDns));
    CHECK(tp_editable(&gP, kTpSearch) && shown(kTpAddress)[0] == 0);
    CHECK(tp_to_save(&gP, out) == 0); /* nothing chosen: nothing written */
    tp_choose_via(&gP, &gB, TC_CONNECT_ETHERNET, 1001);
    CHECK(tp_button_enabled(&gP) && !tp_button_disconnects(&gP) && gNet.on_calls == 0);
    CHECK(tp_to_save(&gP, out) > 0 && v2_body_is(out, "configure=dhcp\rload=always\rconnect=ethernet\r"));
    CHECK(tp_to_save(&gP, out) == 0);
}

static void test_coming_on_and_on(void)
{
    fresh("connect=ethernet\rconfigure=dhcp\r");
    CHECK(press(1001) == TC_OK && gNet.on_calls == 1 && gNet.sent.configure == TC_CONFIGURE_DHCP);
    CHECK(!strcmp(status(), "Getting an address..."));
    CHECK(tp_button_disconnects(&gP) && tp_button_enabled(&gP) && !tp_configure_enabled(&gP));
    CHECK(!tp_editable(&gP, kTpSearch) && shown(kTpAddress)[0] == 0);
    CHECK(tp_poll(&gP, &gB, 1002) == 0); /* nothing new: nothing drawn again */
    comes_up();
    CHECK(tp_poll(&gP, &gB, 1003) == 1);
    CHECK(!strcmp(status(), "Connected. Your address is 10.0.0.50."));
    CHECK(!strcmp(shown(kTpAddress), "10.0.0.50") && !strcmp(shown(kTpMask), "255.255.255.0"));
    CHECK(!strcmp(shown(kTpRouter), "10.0.0.1") && !strcmp(shown(kTpDns), "10.0.0.2"));
    CHECK(press(1004) == TC_OK && gNet.off_calls == 1 && !strcmp(status(), "TCP/IP is off."));
    CHECK(tp_button_enabled(&gP) && !tp_button_disconnects(&gP));
}

static void test_by_hand(void)
{
    char out[TC_FORMAT_MAX], kept[TC_FORMAT_MAX];
    fresh(NULL);
    tp_choose_via(&gP, &gB, TC_CONNECT_ETHERNET, 1001);
    tp_choose_configure(&gP, &gB, TC_CONFIGURE_MANUAL, 1001);
    CHECK(tp_editable(&gP, kTpAddress) && tp_editable(&gP, kTpDns));
    type(kTpAddress, "10.0.0.20");
    type(kTpMask, "255.255.255.0");
    type(kTpRouter, "10.0.0.1");
    type(kTpDns, "10.0.0.2\r10.0.0.3\r"); /* a third line is not taken */
    CHECK(gP.field[kTpDns].len == 17);
    type(kTpSearch, "example.org\rlan");
    CHECK(press(1002) == TC_OK && gNet.on_calls == 1);
    CHECK(gNet.sent.address == 0x0A000014 && gNet.sent.router == 0x0A000001 && gNet.sent.nsearch == 2);
    CHECK(gNet.sent.dns[0] == 0x0A000002 && gNet.sent.dns[1] == 0x0A000003);
    CHECK(tp_to_save(&gP, out) > 0 && strstr(out, "configure=manual\raddress=10.0.0.20\r") != NULL);
    CHECK(strstr(out, "search=example.org\rsearch=lan\r") != NULL);
    memcpy(kept, out, sizeof kept);
    fresh(kept); /* and read back */
    CHECK(!strcmp(shown(kTpAddress), "10.0.0.20") && !strcmp(shown(kTpSearch), "example.org\rlan"));
}

static void wrong(const char *a, const char *m, const char *r, const char *d, const char *s, const char *sentence)
{
    char out[TC_FORMAT_MAX];
    fresh("connect=ethernet\rconfigure=dhcp\r");
    tp_choose_configure(&gP, &gB, TC_CONFIGURE_MANUAL, 1001);
    type(kTpAddress, a);
    type(kTpMask, m);
    type(kTpRouter, r);
    type(kTpDns, d);
    type(kTpSearch, s);
    CHECK(press(1002) != TC_OK && gNet.on_calls == 0);
    if (strcmp(status(), sentence))
        printf("got '%s' for '%s'\n", status(), sentence);
    CHECK(!strcmp(status(), sentence));
    CHECK(tp_to_save(&gP, out) == 0); /* wrong numbers are never written */
    (void)tp_poll(&gP, &gB, 1003);
    CHECK(!strcmp(status(), sentence)); /* a poll does not wipe it */
    gP.focus = kTpAddress;
    (void)tp_key(&gP, '1', 0);
    CHECK(!strcmp(status(), "TCP/IP is off.")); /* typing does */
}

/* with a wrong number in a field, a choice of "Connect via" is still kept, and nothing else */
static void test_wrong_numbers_keep_choice(void)
{
    char out[TC_FORMAT_MAX];
    fresh("connect=ethernet\r");
    tp_choose_configure(&gP, &gB, TC_CONFIGURE_MANUAL, 1001);
    type(kTpAddress, "10.0.0.999");
    tp_choose_via(&gP, &gB, TC_CONNECT_OFF, 1002);
    CHECK(tp_to_save(&gP, out) > 0 && v2_body_is(out, "configure=dhcp\rload=always\rconnect=off\r"));
}

static void test_wrong_numbers(void)
{
    const char *m = "255.255.255.0", *addr = "The IP address is not valid.";
    const char *mask = "The subnet mask is not valid.";
    const char *router = "The router address is not on the same network as the IP address.";
    wrong("10.0.0.999", m, "", "", "", addr);
    wrong("", m, "", "", "", addr);
    wrong("10.0.0.20", "255.0.255.0", "", "", "", mask);
    wrong("10.0.0.20", "", "", "", "", mask);
    wrong("10.0.0.20", m, "10.9.0.1", "", "", router);
    wrong("10.0.0.20", m, "ten", "", "", router);
    wrong("10.0.0.20", m, "", "10.0.0", "", "A name server address is not valid.");
    wrong("10.0.0.20", m, "", "", "bad name", "A search domain name is not valid.");
}

static void test_failures(void)
{
    fresh("connect=ethernet\r");
    (void)press(1001);
    gNet.info.on = 1;
    gNet.info.holder_state = TC_HS_RUNNING;
    gNet.info.flags = TC_IFF_LINK;
    (void)tp_poll(&gP, &gB, 1001 + TC_DHCP_WAIT_S);
    CHECK(!strcmp(status(), "No DHCP server answered. TCP/IP has no address."));
    CHECK(tp_button_disconnects(&gP) && tp_button_enabled(&gP));
    gNet.info.flags = 0;
    (void)tp_poll(&gP, &gB, 1050);
    CHECK(!strcmp(status(), "The Ethernet cable is not connected."));

    fresh("connect=ethernet\r"); /* the switch-on is refused */
    gNet.on_result = TC_E_START;
    CHECK(press(1001) == TC_E_START && !strcmp(status(), "TCP/IP could not be started."));
    CHECK(tp_button_enabled(&gP) && !tp_button_disconnects(&gP));

    fresh("connect=ethernet\r"); /* the switch-off is refused */
    (void)press(1001);
    comes_up();
    (void)tp_poll(&gP, &gB, 1002);
    gNet.off_result = 99;
    (void)press(1003);
    CHECK(gNet.off_calls == 1 && tp_button_disconnects(&gP));
}

/* switch_on does not wait: the helper program may be seen only later, or never */
static void test_holder_not_seen(void)
{
    fresh("connect=ethernet\r");
    gNet.silent = 1;
    (void)press(1001);
    (void)tp_poll(&gP, &gB, 1002);
    CHECK(!strcmp(status(), "Getting an address...") && tp_button_disconnects(&gP));
    (void)tp_poll(&gP, &gB, 1001 + TC_START_WAIT_S);
    CHECK(!strcmp(status(), "TCP/IP could not be started.")); /* never seen: it did not stop */
    CHECK(tp_button_enabled(&gP) && !tp_button_disconnects(&gP) && tp_configure_enabled(&gP));
    CHECK(press(1020) == TC_OK && gNet.on_calls == 2 && !strcmp(status(), "Getting an address..."));
    gNet.no_answer = 1; /* and no module to ask */
    (void)tp_poll(&gP, &gB, 1020 + TC_START_WAIT_S);
    CHECK(!strcmp(status(), "TCP/IP could not be started."));
}

static void test_holder_dies(void)
{
    const char *stopped = "TCP/IP stopped. It can be started again.";
    for (int record = 0; record < 2; record++) {
        fresh("connect=ethernet\r");
        (void)press(1001);
        comes_up();
        (void)tp_poll(&gP, &gB, 1002);
        memset(&gNet.info, 0, sizeof gNet.info);
        gNet.info.holder_error = record ? TC_HE_HELPER_GONE : 0;
        CHECK(tp_poll(&gP, &gB, 1015) == 1);
        CHECK(!strcmp(status(), stopped));
        (void)tp_poll(&gP, &gB, 1016);
        CHECK(!strcmp(status(), stopped)); /* never back to "off" */
        CHECK(tp_button_enabled(&gP) && !tp_button_disconnects(&gP) && tp_configure_enabled(&gP));
        CHECK(shown(kTpAddress)[0] == 0);
        CHECK(press(1017) == TC_OK && gNet.on_calls == 2 && !strcmp(status(), "Getting an address..."));
    }
}

static void test_quit_and_reopen(void)
{
    char out[TC_FORMAT_MAX];
    fresh("connect=off\r");
    tp_choose_via(&gP, &gB, TC_CONNECT_ETHERNET, 1001);
    CHECK(tp_prepare_connect(&gP) == TC_OK && tp_to_save(&gP, out) > 0);
    tp_connect(&gP, &gB, 1001);
    /* the window is closed while it is coming on: nothing is switched off, nothing left to write */
    CHECK(tp_to_save(&gP, out) == 0 && gNet.off_calls == 0);
    open_panel("connect=ethernet\r", 1, 5000);
    CHECK(!strcmp(status(), "Getting an address...") && tp_button_disconnects(&gP));
    gNet.info.on = 1;
    gNet.info.flags = TC_IFF_LINK;
    (void)tp_poll(&gP, &gB, 5001);
    CHECK(!strcmp(status(), "Getting an address...")); /* no time-out counted from before the window */
    CHECK(press(5002) == TC_OK && gNet.off_calls == 1); /* one switched on earlier can be switched off */

    fresh("connect=ethernet\r"); /* "Off" chosen while on switches it off */
    (void)press(1001);
    comes_up();
    (void)tp_poll(&gP, &gB, 1002);
    tp_choose_via(&gP, &gB, TC_CONNECT_OFF, 1003);
    CHECK(gNet.off_calls == 1 && !strcmp(status(), "TCP/IP is off.") && !tp_button_enabled(&gP));
    CHECK(tp_to_save(&gP, out) > 0 && strstr(out, "connect=off\rend=") != NULL && strchr(strstr(out, "connect=off\rend=") + 12, '\r') == out + strlen(out) - 1); /* connect is the LAST setting (d6236bdb), only the end line follows (round 55) */
}

static void test_no_hardware(void)
{
    char out[TC_FORMAT_MAX];
    no_hardware();
    CHECK(!strcmp(status(), "No Ethernet connection is available on this Mac."));
    CHECK(!tp_button_enabled(&gP) && !tp_via_enabled(&gP) && !tp_configure_enabled(&gP));
    for (int f = 0; f < kTpFields; f++)
        CHECK(!tp_editable(&gP, f));
    tp_choose_via(&gP, &gB, TC_CONNECT_ETHERNET, 1001);
    CHECK(tp_key(&gP, kIpKeyTab, 0) == 0 && tp_to_save(&gP, out) == 0 && gNet.on_calls == 0);
}

static void test_typing_and_hits(void)
{
    fresh("connect=ethernet\r");
    tp_choose_configure(&gP, &gB, TC_CONFIGURE_MANUAL, 1001);
    CHECK(tp_key(&gP, kIpKeyTab, 0) && gP.focus == kTpAddress);
    CHECK(tp_key(&gP, '\r', 0) && gP.focus == kTpMask); /* Return leaves a field of one line */
    CHECK(tp_key(&gP, kIpKeyTab, 1) && gP.focus == kTpAddress);
    CHECK(tp_key(&gP, kIpKeyTab, 1) && gP.focus == kTpSearch);
    for (int f = 0; f < kTpFields; f++) {
        int top, bottom;
        tp_box_of(f, &top, &bottom);
        CHECK(tp_hit_field(kTpFieldLeft, top) == f && tp_hit_field(kTpFieldRight - 1, bottom - 1) == f);
    }
    CHECK(tp_hit_popup(kTpPopLeft, kTpViaTop) == 0 && tp_hit_popup(kTpPopLeft, kTpConfigureTop) == 1);
    CHECK(tp_hit_button(kTpButtonLeft, kTpButtonTop) && !tp_hit_button(kTpButtonLeft - 1, kTpButtonTop));
    type(kTpSearch, "one.org\rtwo.org");
    tp_click_field(&gP, kTpSearch, kTpFieldLeft + 4, 222 + 14);
    CHECK(gP.focus == kTpSearch && gP.field[kTpSearch].caret == 8);
}

/* ---- the panel over the real tcpip_backend.h and a made-up operating system ---- */
typedef struct {
    int answers;              /* 0: the module takes requests and never answers; 1: answers at the second look */
    TcInfo info;
    int no_library;           /* the request cannot even be sent */
    int running, launches, launch_result, sync_calls, waits, looks, sent;
    uint32_t now;             /* ticks */
} Os;
static Os gOsState;
static TbStatusState gAsync;
static TbOs gTbOs;
static TcBackend gL;

static int os_begin(void *c, uint32_t *cookie) { (void)c; if (gOsState.no_library) return -1; *cookie = (uint32_t)++gOsState.sent; gOsState.looks = 0; return 0; }
static int os_poll(void *c, uint32_t cookie, TcInfo *i)
{
    (void)c; (void)cookie;
    if (!gOsState.answers || ++gOsState.looks < 2)
        return 1;
    *i = gOsState.info;
    i->have = 1;
    return 0;
}
static int os_sync(void *c, TcInfo *i) { (void)c; (void)i; gOsState.sync_calls++; return -1; }
static int os_save(void *c, const TcSettings *s) { (void)c; (void)s; return 0; }
static int os_running(void *c) { (void)c; return gOsState.running; }
static int os_launch(void *c) { (void)c; gOsState.launches++; return gOsState.launch_result; }
static int os_quit(void *c)
{
    (void)c;
    if (!gOsState.running)
        return 1;
    gOsState.running = 0;
    memset(&gOsState.info, 0, sizeof gOsState.info);
    return 0;
}
static void os_wait(void *c, uint32_t t) { (void)c; gOsState.waits++; gOsState.now += t; }
static uint32_t os_ticks(void *c) { (void)c; return gOsState.now; }

static void linked(const char *file, int present, int answers)
{
    memset(&gOsState, 0, sizeof gOsState);
    memset(&gAsync, 0, sizeof gAsync);
    memset(&gTbOs, 0, sizeof gTbOs);
    gOsState.answers = answers;
    gOsState.now = 1000u * 60u;
    gTbOs.async = &gAsync;
    gTbOs.status_begin = os_begin;
    gTbOs.status_poll = os_poll;
    gTbOs.status = os_sync;
    gTbOs.save_settings = os_save;
    gTbOs.holder_running = os_running;
    gTbOs.launch_holder = os_launch;
    gTbOs.quit_holder = os_quit;
    gTbOs.wait = os_wait;
    gTbOs.ticks = os_ticks;
    gOsState.no_library = !present;
    tp_link(&gL, &gTbOs);
    tp_init(&gP, file, (int)strlen(file), gL.ports(gL.ctx), 1000);
    (void)tp_poll(&gP, &gL, 1000);
}

/* one turn of the event loop, a second later */
static void second(void)
{
    gOsState.now += 60;
    (void)tp_poll(&gP, &gL, gOsState.now / 60u);
}

static int linked_press(void)
{
    uint32_t now = gOsState.now / 60u;
    if (tp_button_disconnects(&gP)) {
        tp_disconnect(&gP, &gL, now);
        return gP.message;
    }
    if (tp_prepare_connect(&gP) != TC_OK)
        return gP.message;
    tp_connect(&gP, &gL, now);
    return gP.message;
}

static void holder_up(void)
{
    gOsState.running = 1;
    gOsState.info.on = 1;
    gOsState.info.holder_state = TC_HS_RUNNING;
    gOsState.info.flags = TC_IFF_UP | TC_IFF_LINK;
    gOsState.info.ip = 0x0A000032;
}

static void test_module_never_answers(void)
{
    linked("connect=ethernet\r", 1, 0);
    CHECK(!gP.absent && tp_button_enabled(&gP)); /* the module is there, only slow */
    CHECK(status()[0] == 0); /* saved "ethernet", nothing heard yet */
    for (int i = 0; i < 4; i++)
        second();
    CHECK(!strcmp(status(), "TCP/IP is off.")); /* not for ever */
    CHECK(linked_press() == TC_OK && gOsState.launches == 1);
    for (int i = 0; i < 5; i++)
        second();
    CHECK(!strcmp(status(), "Getting an address..."));
    for (int i = 0; i < 30; i++)
        second();
    CHECK(!strcmp(status(), "TCP/IP could not be started."));
    /* nothing ever waited, and the window still takes keys and clicks */
    CHECK(gOsState.waits == 0 && gOsState.sync_calls == 0 && gOsState.sent > 1);
    tp_choose_configure(&gP, &gL, TC_CONFIGURE_MANUAL, gOsState.now / 60u);
    CHECK(tp_key(&gP, kIpKeyTab, 0) == 1 && gP.focus == kTpAddress && tp_key(&gP, '1', 0) == 1);
    CHECK(tp_button_enabled(&gP));
}

/* The window must never say "No Ethernet..." only because the first answer is not in yet. */
static void test_no_flash_at_opening(void)
{
    const char *none = "No Ethernet connection is available on this Mac.";
    linked("connect=off\r", 1, 1);
    CHECK(!gP.absent && tp_via_enabled(&gP) && !strcmp(status(), "TCP/IP is off."));
    linked("connect=ethernet\r", 1, 0); /* the answer is still out when the window opens */
    gOsState.answers = 1;
    holder_up(); /* started at start-up */
    CHECK(!gP.absent && strcmp(status(), none) && status()[0] == 0);
    CHECK(tp_button_enabled(&gP) && !tp_button_disconnects(&gP));
    for (int i = 0; i < 3; i++) {
        second();
        CHECK(strcmp(status(), none) && strcmp(status(), "TCP/IP is off."));
    }
    CHECK(!strcmp(status(), "Connected. Your address is 10.0.0.50."));
    linked("connect=ethernet\r", 1, 1); /* Connect before the first answer */
    CHECK(linked_press() == TC_OK && gOsState.launches == 1 && !strcmp(status(), "Getting an address..."));
}

static void test_linked_holder_never_up(void)
{
    linked("connect=ethernet\r", 1, 1); /* the module answers, no holder shows */
    second();
    CHECK(linked_press() == TC_OK);
    for (int i = 0; i < 30; i++)
        second();
    CHECK(!strcmp(status(), "TCP/IP could not be started."));
    linked("connect=ethernet\r", 1, 1); /* the program is not there */
    gOsState.launch_result = -43;
    CHECK(linked_press() == TC_E_START && !strcmp(status(), "TCP/IP could not be started."));
}

static void test_linked_holder_dies(void)
{
    linked("connect=ethernet\r", 1, 1);
    second();
    CHECK(linked_press() == TC_OK);
    holder_up();
    for (int i = 0; i < 3; i++)
        second();
    CHECK(!strcmp(status(), "Connected. Your address is 10.0.0.50."));
    gOsState.running = 0;
    memset(&gOsState.info, 0, sizeof gOsState.info);
    gOsState.info.holder_error = TC_HE_HELPER_GONE;
    for (int i = 0; i < 20; i++)
        second();
    CHECK(!strcmp(status(), "TCP/IP stopped. It can be started again."));
}

static void test_linked_off(void)
{
    linked("connect=ethernet\r", 1, 1);
    second();
    CHECK(linked_press() == TC_OK);
    holder_up();
    for (int i = 0; i < 3; i++)
        second();
    CHECK(tp_button_disconnects(&gP));
    CHECK(linked_press() == TC_OK);
    CHECK(!strcmp(status(), "TCP/IP is off.")); /* not the answer of before the switch-off */
    CHECK(linked_press() == TC_OK && gOsState.launches == 2); /* and it can be started again at once */
    linked("connect=ethernet\r", 0, 0); /* no module */
    CHECK(gP.absent && !strcmp(status(), "No Ethernet connection is available on this Mac."));
}

static void draw_state(const char *state)
{
    if (!strcmp(state, "off")) {
        fresh(NULL);
    } else if (!strcmp(state, "notstarted")) {
        fresh("connect=ethernet\r");
        gNet.silent = 1;
        (void)press(1001);
        (void)tp_poll(&gP, &gB, 1001 + TC_START_WAIT_S);
    } else if (!strcmp(state, "nohardware")) {
        no_hardware();
    } else if (!strcmp(state, "manual") || !strcmp(state, "wrong")) {
        fresh("connect=ethernet\rconfigure=manual\raddress=10.0.0.20\rmask=255.255.255.0\rrouter=10.0.0.1\r"
              "dns=10.0.0.2\rdns=10.0.0.3\rsearch=example.org\rsearch=lan\r");
        if (!strcmp(state, "wrong")) {
            type(kTpAddress, "10.0.0.999");
            (void)press(1001);
        }
    } else {
        fresh("connect=ethernet\r");
        (void)press(1001);
        if (!strcmp(state, "on") || !strcmp(state, "stopped")) {
            comes_up();
            (void)tp_poll(&gP, &gB, 1002);
        }
        if (!strcmp(state, "stopped")) {
            memset(&gNet.info, 0, sizeof gNet.info);
            (void)tp_poll(&gP, &gB, 1020);
        }
        if (!strcmp(state, "noanswer")) {
            gNet.info.on = 1;
            gNet.info.flags = TC_IFF_LINK;
            (void)tp_poll(&gP, &gB, 1100);
        }
    }
    tp_draw_window(&gP);
}

static void test_drawing(void)
{
    static const char *const states[] = {"off", "on", "starting", "manual", "wrong", "noanswer", "stopped",
                                         "nohardware", "notstarted"};
    for (int i = 0; i < 9; i++) {
        draw_state(states[i]);
        reset_drawn(kTpHeight);
        tp_draw_window(&gP);
        CHECK(gOutside == 0);
        CHECK(strstr(gWords, "Connect via:") != NULL && strstr(gWords, "Search domain names:") != NULL);
        CHECK(strstr(gWords, "placeholder") == NULL);
        CHECK(!strcmp(states[i], "on") == (strstr(gWords, "Connected. Your address is") != NULL));
    }
    CHECK(sizeof kTpArt == 512);
}

int main(int argc, char **argv)
{
    if (argc >= 5 && strcmp(argv[1], "--mvg") == 0) {
        if (!preview_open(argv[2], argv[3], kTpHeight))
            return 2;
        draw_state(argv[4]);
        fclose(gOut);
        return 0;
    }
    test_fresh_and_off();
    test_coming_on_and_on();
    test_by_hand();
    test_wrong_numbers();
    test_wrong_numbers_keep_choice();
    test_failures();
    test_holder_not_seen();
    test_holder_dies();
    test_quit_and_reopen();
    test_module_never_answers();
    test_linked_holder_never_up();
    test_linked_holder_dies();
    test_linked_off();
    test_no_flash_at_opening();
    test_no_hardware();
    test_typing_and_hits();
    test_drawing();
    printf("tcpip_panel: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
