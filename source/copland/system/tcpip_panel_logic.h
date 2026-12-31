/* ---------------------------------------------------------------------------------------------------
 * tcpip_panel_logic.h: the view and the controls of the "TCP/IP" panel, apart from the Toolbox. All rules of
 * TCP/IP itself (the settings file, what a valid number is, the states and their sentences, switching on and
 * off) are tcpip_settings.h's; here is only what the window shows, what can be clicked and typed, and when the
 * settings are to be written.
 *
 * Plain C99, no Toolbox types: the PowerPC program and the host test compile the same text. The includer
 * defines ip_measure() (internet_panel_logic.h), and, before including this with SP_DRAW_RULES defined, the
 * drawing primitives of small_panel_rules.h and tp_draw_bytes(h, v, bytes, n).
 *
 * The panel writes no log and keeps no history: the only file is the settings file.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_TCPIP_PANEL_LOGIC_H
#define COPLAND_TCPIP_PANEL_LOGIC_H

#include <stdint.h>

#include "internet_panel_logic.h" /* IpField and the editing of one field */
#include "tcpip_settings.h"

/* the fields, in the order Tab goes */
enum { kTpAddress, kTpMask, kTpRouter, kTpDns, kTpSearch, kTpFields };

enum {
    kTpHeight = 340,
    kTpLabelLeft = 24,
    kTpPopLeft = 190,
    kTpPopRight = 390,
    kTpPopHigh = 19,
    kTpViaTop = 58,
    kTpConfigureTop = 92,
    kTpFieldLeft = 190,
    kTpFieldRight = 406,
    kTpStatusLine = 282, /* the base line of the first status line */
    kTpStatusStep = 16,
    kTpStatusLines = 2,
    kTpStatusWide = 390,
    kTpButtonLeft = 310,
    kTpButtonTop = 312,
    kTpButtonRight = 406,
    kTpButtonBottom = 330,
    kTpFirstAnswer = 3, /* seconds the first answer is waited for before the window says what it has */
    kTpText = 96 /* bytes of a status sentence, as tc_status_text wants it */
};

typedef struct TpPanel {
    TcSettings disk;       /* what the settings file holds (or the defaults) */
    int connect, configure; /* what the two pop-ups show */
    IpField field[kTpFields];
    int focus;             /* the field with the caret, or -1 */
    TcSession session;
    TcInfo info;
    TcView view;
    int message;           /* a TC_E_x from the last action, shown until something else happens; TC_OK: none */
    int absent;            /* this Mac has no Ethernet port TCP/IP can use (or no network module) */
    int heard;             /* the network has answered once, or has had its time to */
    uint32_t t_opened;
} TpPanel;

/* ---- the fields ---- */
static inline int tp_limit(int f)
{
    return f < kTpDns ? 15 : f == kTpDns ? TC_MAX_DNS * 16 - 1 : TC_MAX_SEARCH * (TC_NAME_MAX + 1) - 1;
}

static inline int tp_rows(int f)
{
    return f == kTpDns ? TC_MAX_DNS : f == kTpSearch ? TC_MAX_SEARCH : 1;
}

static inline void tp_field_ip(IpField *f, uint32_t ip)
{
    char text[20];
    int n = 0;
    if (ip)
        (void)tc_format_ip(text, ip);
    else
        text[0] = 0;
    while (text[n])
        n++;
    ip_field_set(f, (const uint8_t *)text, n);
}

static inline void tp_append(IpField *f, const char *s)
{
    if (f->len && f->len < f->limit)
        f->text[f->len++] = kIpKeyReturn;
    while (*s && f->len < f->limit)
        f->text[f->len++] = (uint8_t)*s++;
    f->caret = f->len;
}

/* the name servers one to a line */
static inline void tp_field_dns(IpField *f, uint32_t first, uint32_t second)
{
    char text[20];
    f->len = f->caret = 0;
    if (first) {
        (void)tc_format_ip(text, first);
        tp_append(f, text);
    }
    if (second) {
        (void)tc_format_ip(text, second);
        tp_append(f, text);
    }
}

static inline void tp_reset_field(IpField *f, int i)
{
    f->len = f->caret = f->edited = 0;
    f->limit = tp_limit(i);
    f->multiline = tp_rows(i) > 1;
}

/* The panel as it opens: buf[0..n) is the settings file, n < 0 if there is none. */
static inline void tp_init(TpPanel *p, const char *buf, int n, int ports, uint32_t now_s)
{
    uint8_t *raw = (uint8_t *)p;
    for (unsigned i = 0; i < sizeof *p; i++)
        raw[i] = 0;
    if (n >= 0)
        (void)tc_load(buf, (size_t)n, &p->disk);
    else
        tc_defaults(&p->disk);
    p->connect = p->disk.connect;
    p->configure = p->disk.configure;
    for (int i = 0; i < kTpFields; i++)
        tp_reset_field(&p->field[i], i);
    if (p->disk.configure == TC_CONFIGURE_MANUAL) {
        tp_field_ip(&p->field[kTpAddress], p->disk.address);
        tp_field_ip(&p->field[kTpMask], p->disk.mask);
        tp_field_ip(&p->field[kTpRouter], p->disk.router);
    }
    tp_field_dns(&p->field[kTpDns], p->disk.dns[0], p->disk.dns[1]);
    for (int i = 0; i < p->disk.nsearch; i++)
        tp_append(&p->field[kTpSearch], p->disk.search[i]);
    p->focus = -1;
    p->absent = ports == 0; /* negative: not known yet, which is not "none" */
    p->t_opened = now_s;
    p->session.t_on = now_s; /* a switch-on begun before the panel opened is waited for from now */
}

/* ---- what can be used ---- */
static inline int tp_on(const TpPanel *p)
{
    return !p->absent && p->view.can_disconnect;
}

static inline int tp_via_enabled(const TpPanel *p)
{
    return !p->absent;
}

static inline int tp_configure_enabled(const TpPanel *p)
{
    return !p->absent && !tp_on(p);
}

static inline int tp_editable(const TpPanel *p, int f)
{
    if (p->absent || tp_on(p))
        return 0;
    return f == kTpSearch || p->configure == TC_CONFIGURE_MANUAL;
}

static inline int tp_button_disconnects(const TpPanel *p)
{
    return tp_on(p);
}

static inline int tp_button_enabled(const TpPanel *p)
{
    if (p->absent)
        return 0;
    return p->view.can_disconnect || (p->view.can_connect && p->connect == TC_CONNECT_ETHERNET);
}

/* What field f shows: the typed text, or, while TCP/IP is on or a DHCP server fills it, what is in use (in
 * `shown`). */
static inline const IpField *tp_shown(const TpPanel *p, int f, IpField *shown)
{
    int filled = tp_on(p) || (!p->absent && p->configure == TC_CONFIGURE_DHCP);
    int connected = p->view.state == TC_STATE_CONNECTED;
    if (f == kTpSearch || (!filled && !p->absent))
        return &p->field[f];
    tp_reset_field(shown, f);
    if (connected && f == kTpAddress)
        tp_field_ip(shown, p->info.ip);
    else if (connected && f == kTpMask)
        tp_field_ip(shown, p->info.mask);
    else if (connected && f == kTpRouter)
        tp_field_ip(shown, p->info.gw);
    else if (connected && f == kTpDns)
        tp_field_dns(shown, p->info.dns0, p->info.dns1);
    else if (!connected && !p->absent && p->configure == TC_CONFIGURE_MANUAL)
        return &p->field[f]; /* coming on, by hand: the numbers that were typed */
    return shown;
}

/* ---- the settings the controls stand for ---- */
/* Line `want` of a field (lines end with a return; empty ones are not counted): its start and length, or 0. */
static inline int tp_line(const IpField *f, int want, int *start, int *len)
{
    int at = 0, line = 0;
    while (at < f->len) {
        int end = ip_line_end(f, at);
        if (end > at && line++ == want) {
            *start = at;
            *len = end - at;
            return 1;
        }
        at = end + 1;
    }
    return 0;
}

static inline int tp_parse_field(const IpField *f, uint32_t *ip)
{
    *ip = 0;
    return f->len == 0 || tc_parse_ip((const char *)f->text, (size_t)f->len, ip);
}

/* The pop-ups and the fields as settings; TC_OK, or the first error (nothing may then be sent or written). */
static inline int tp_collect(const TpPanel *p, TcSettings *s)
{
    int start, len;
    tc_defaults(s);
    s->connect = p->connect;
    s->configure = p->configure;
    s->load = p->disk.load;
    if (p->configure == TC_CONFIGURE_MANUAL) {
        if (!tp_parse_field(&p->field[kTpAddress], &s->address))
            return TC_E_ADDRESS;
        if (!tp_parse_field(&p->field[kTpMask], &s->mask))
            return TC_E_MASK;
        if (!tp_parse_field(&p->field[kTpRouter], &s->router))
            return TC_E_ROUTER;
        for (int i = 0; tp_line(&p->field[kTpDns], i, &start, &len); i++)
            if (i >= TC_MAX_DNS || !tc_parse_ip((const char *)p->field[kTpDns].text + start, (size_t)len, &s->dns[i]))
                return TC_E_DNS;
    }
    for (int i = 0; tp_line(&p->field[kTpSearch], i, &start, &len); i++) {
        if (i >= TC_MAX_SEARCH || !tc_name_ok((const char *)p->field[kTpSearch].text + start, (size_t)len))
            return TC_E_SEARCH;
        for (int k = 0; k < len; k++)
            s->search[i][k] = (char)p->field[kTpSearch].text[start + k];
        s->search[i][len] = 0;
        s->nsearch = i + 1;
    }
    return tc_validate(s);
}

/* What is to be written now into out (TC_FORMAT_MAX bytes); 0: the file is already right. With something wrong
 * in the fields only the choice of "Connect via" is written, over what the file holds. */
static inline int tp_to_save(TpPanel *p, char *out)
{
    static TcSettings next;
    static char old[TC_FORMAT_MAX];
    int n, k = 0;
    if (tp_collect(p, &next) != TC_OK) {
        tc_copy(&next, &p->disk);
        next.connect = p->connect;
    }
    (void)tc_format(old, &p->disk);
    n = (int)tc_format(out, &next);
    while (old[k] && old[k] == out[k])
        k++;
    if (old[k] == out[k])
        return 0;
    tc_copy(&p->disk, &next);
    return n;
}

/* ---- asking the network ---- */
/* The settings tc_view is to judge by: the pop-ups' two choices. */
static inline const TcSettings *tp_asked(const TpPanel *p)
{
    static TcSettings s;
    tc_copy(&s, &p->disk);
    s.connect = p->connect;
    s.configure = p->configure;
    return &s;
}

static inline void tp_status(const TpPanel *p, char *out /* kTpText */)
{
    if (p->absent || p->message != TC_OK) {
        const char *s = tc_error_text(p->absent ? TC_E_NO_ETHERNET : p->message);
        int n = 0;
        while (s[n] && n < kTpText - 1) {
            out[n] = s[n];
            n++;
        }
        out[n] = 0;
    } else {
        /* A saved "Ethernet" may well be on already: no "off" before the first answer. */
        if (!p->heard && p->connect == TC_CONNECT_ETHERNET && p->view.state == TC_STATE_OFF)
            out[0] = 0;
        else
            tc_status_text(out, &p->view, &p->info);
    }
}

/* A number that changes with anything the poll can change in the window. */
static inline uint32_t tp_digest(const TpPanel *p)
{
    char text[kTpText];
    uint32_t h = 2166136261u;
    uint32_t more[8];
    tp_status(p, text);
    for (int i = 0; text[i]; i++)
        h = (h ^ (uint8_t)text[i]) * 16777619u;
    more[0] = (uint32_t)(p->view.can_connect * 2 + p->view.can_disconnect);
    more[1] = (uint32_t)p->view.state;
    more[2] = p->info.ip;
    more[3] = p->info.mask;
    more[4] = p->info.gw;
    more[5] = p->info.dns0;
    more[6] = p->info.dns1;
    more[7] = (uint32_t)p->absent;
    for (int i = 0; i < 8; i++)
        h = (h ^ more[i]) * 16777619u;
    return h;
}

/* Asks and judges; 1 if the window has to be drawn again. A network that stops being there after a switch-on
 * is tc_view's to name. */
static inline int tp_poll(TpPanel *p, const TcBackend *b, uint32_t now_s)
{
    uint32_t before = tp_digest(p);
    if (p->absent) {
        p->view.state = TC_STATE_OFF;
        p->view.can_connect = p->view.can_disconnect = p->view.fields_editable = 0;
    } else {
        p->info.ip = p->info.mask = p->info.gw = p->info.dns0 = p->info.dns1 = 0;
        tc_poll(b, &p->session, tp_asked(p), now_s, &p->info, &p->view);
        if (p->info.have || now_s - p->t_opened >= kTpFirstAnswer)
            p->heard = 1;
        if (p->view.state != TC_STATE_OFF)
            p->message = TC_OK;
        if (p->focus >= 0 && !tp_editable(p, p->focus))
            p->focus = -1;
    }
    return tp_digest(p) != before;
}

/* "Connect": checks what is typed. TC_OK: the caller writes the settings (tp_to_save), then calls tp_connect.
 * Else the sentence is shown and nothing is written or sent. */
static inline int tp_prepare_connect(TpPanel *p)
{
    static TcSettings s;
    p->message = tp_collect(p, &s);
    return p->message;
}

static inline void tp_connect(TpPanel *p, const TcBackend *b, uint32_t now_s)
{
    static TcSettings s;
    if (tp_collect(p, &s) != TC_OK)
        return;
    if (p->view.state == TC_STATE_FAILED) /* stopped, or it could not start: it is started anew */
        tc_mark_stopped(&p->session);
    p->message = tc_connect(b, &p->session, &s, now_s);
    (void)tp_poll(p, b, now_s);
}

static inline void tp_disconnect(TpPanel *p, const TcBackend *b, uint32_t now_s)
{
    if (p->view.can_disconnect)
        p->session.on = 1; /* also one that was switched on before this window opened */
    p->message = tc_disconnect(b, &p->session);
    (void)tp_poll(p, b, now_s);
}

/* "Connect via" chosen. Off also switches a running connection off. */
static inline void tp_choose_via(TpPanel *p, const TcBackend *b, int connect, uint32_t now_s)
{
    if (p->absent)
        return;
    p->connect = connect;
    p->message = TC_OK;
    if (connect == TC_CONNECT_OFF) {
        if (p->view.can_disconnect)
            tp_disconnect(p, b, now_s);
        if (p->message == TC_OK)
            p->session.on = 0;
    }
    (void)tp_poll(p, b, now_s);
}

static inline void tp_choose_configure(TpPanel *p, const TcBackend *b, int configure, uint32_t now_s)
{
    if (!tp_configure_enabled(p))
        return;
    p->configure = configure;
    p->message = TC_OK;
    p->session.on = 0;
    if (p->focus >= 0 && !tp_editable(p, p->focus))
        p->focus = -1;
    (void)tp_poll(p, b, now_s);
}

/* ---- typing ---- */
/* The next field that can be typed in after `from` (-1: the first), going by step; -1 if none. */
static inline int tp_next_field(const TpPanel *p, int from, int step)
{
    int f = from < 0 ? (step > 0 ? -1 : kTpFields) : from;
    for (int i = 0; i < kTpFields; i++) {
        f = (f + step + kTpFields) % kTpFields;
        if (tp_editable(p, f))
            return f;
    }
    return -1;
}

/* One key; 1 if something in the window may have changed. */
static inline int tp_key(TpPanel *p, int c, int shift)
{
    IpField *f;
    int lines = 1;
    if (p->focus < 0 || !tp_editable(p, p->focus)) {
        if (c != kIpKeyTab)
            return 0;
        p->focus = tp_next_field(p, -1, shift ? -1 : 1);
        return p->focus >= 0;
    }
    f = &p->field[p->focus];
    if (c == kIpKeyReturn && f->multiline) {
        for (int i = 0; i < f->len; i++)
            lines += f->text[i] == kIpKeyReturn;
        if (lines >= tp_rows(p->focus))
            return 0;
    }
    if (!ip_key(f, c)) {
        p->focus = tp_next_field(p, p->focus, shift ? -1 : 1);
        return 1;
    }
    p->message = TC_OK;
    return 1;
}

/* ---- where things are ---- */
static inline void tp_box_of(int f, int *top, int *bottom)
{
    *top = f == kTpDns ? 180 : f == kTpSearch ? 222 : 116 + f * 20;
    *bottom = f == kTpDns ? 216 : f == kTpSearch ? 262 : *top + 17;
}

static inline int tp_row_high(int f)
{
    return f == kTpDns ? 17 : f == kTpSearch ? 12 : 13;
}

static inline int tp_hit_field(int h, int v)
{
    for (int i = 0; i < kTpFields; i++) {
        int top, bottom;
        tp_box_of(i, &top, &bottom);
        if (h >= kTpFieldLeft && h < kTpFieldRight && v >= top && v < bottom)
            return i;
    }
    return -1;
}

/* 0 "Connect via", 1 "Configure", -1 neither. */
static inline int tp_hit_popup(int h, int v)
{
    if (h < kTpPopLeft || h >= kTpPopRight)
        return -1;
    if (v >= kTpViaTop && v < kTpViaTop + kTpPopHigh)
        return 0;
    return v >= kTpConfigureTop && v < kTpConfigureTop + kTpPopHigh ? 1 : -1;
}

static inline int tp_hit_button(int h, int v)
{
    return h >= kTpButtonLeft && h < kTpButtonRight && v >= kTpButtonTop && v < kTpButtonBottom;
}

/* A click into field f: the caret goes there. */
static inline void tp_click_field(TpPanel *p, int f, int h, int v)
{
    int top, bottom, row, start = 0;
    IpField *fld;
    if (!tp_editable(p, f))
        return;
    p->focus = f;
    fld = &p->field[f];
    tp_box_of(f, &top, &bottom);
    row = fld->multiline ? (v - top - 1) / tp_row_high(f) : 0;
    while (row > 0 && ip_line_end(fld, start) < fld->len) {
        start = ip_line_end(fld, start) + 1;
        row--;
    }
    fld->caret = ip_click_at(fld->text, start, fld->len, h - kTpFieldLeft - 4);
}

/* ---- the backend as this panel uses it ---- */
#ifdef COPLAND_TCPIP_BACKEND_H
/* After a switch-off, what was last answered is out of date: ask anew. */
static int tp_link_off(void *ctx)
{
    int r = tb_switch_off(ctx);
    TbStatusState *a = ((const TbOs *)ctx)->async;
    if (a) {
        a->pending = 0;
        a->last_valid = 0;
    }
    return r;
}

static inline void tp_link(TcBackend *b, const TbOs *os)
{
    tb_make(b, os);
    b->switch_off = tp_link_off;
}
#endif

#endif /* COPLAND_TCPIP_PANEL_LOGIC_H */

#if defined(SP_DRAW_RULES) && !defined(COPLAND_TCPIP_PANEL_DRAW_H)
#define COPLAND_TCPIP_PANEL_DRAW_H

static const uint8_t kTpArt[512] = {
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x13, 0x33, 0x33, 0x33, 0x33, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x13, 0x99, 0x99, 0x99, 0x99, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x13, 0x99, 0x99, 0x99, 0x99, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x13, 0x99, 0x99, 0x99, 0x99, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x13, 0x99, 0x99, 0x99, 0x99, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x13, 0x33, 0x33, 0x33, 0x33, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x13, 0x33, 0x33, 0x33, 0x33, 0x31, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x11, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x11, 0x00, 0x00, 0x00,
    0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00, 0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10, 0x00, 0x00, 0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x39, 0x99, 0x99, 0x99, 0x93, 0x10, 0x00, 0x00, 0x01, 0x39, 0x99, 0x99, 0x99, 0x93, 0x10,
    0x01, 0x39, 0x99, 0x99, 0x99, 0x93, 0x10, 0x00, 0x00, 0x01, 0x39, 0x99, 0x99, 0x99, 0x93, 0x10,
    0x01, 0x39, 0x99, 0x99, 0x99, 0x93, 0x10, 0x00, 0x00, 0x01, 0x39, 0x99, 0x99, 0x99, 0x93, 0x10,
    0x01, 0x39, 0x99, 0x99, 0x99, 0x93, 0x10, 0x00, 0x00, 0x01, 0x39, 0x99, 0x99, 0x99, 0x93, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10, 0x00, 0x00, 0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10, 0x00, 0x00, 0x01, 0x33, 0x33, 0x33, 0x33, 0x33, 0x10,
    0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10, 0x00, 0x00, 0x01, 0x11, 0x11, 0x11, 0x11, 0x11, 0x10,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
};

static inline void tp_draw_field(const TpPanel *p, int i)
{
    static IpField scratch;
    const IpField *f = tp_shown(p, i, &scratch);
    int top, bottom, start = 0, grey = !tp_editable(p, i), focus = !grey && i == p->focus;
    tp_box_of(i, &top, &bottom);
    sp_face_box(top - 1, kTpFieldLeft - 1, bottom + 1, kTpFieldRight + 1);
    sp_set(grey ? 0xEE : 0xFF);
    sp_box(top, kTpFieldLeft, bottom, kTpFieldRight);
    if (grey)
        sp_ink();
    else
        sp_set(0x55);
    sp_frame(top, kTpFieldLeft, bottom, kTpFieldRight);
    if (focus)
        sp_frame(top - 1, kTpFieldLeft - 1, bottom + 1, kTpFieldRight + 1);
    sp_small(1);
    for (int row = 0; row < tp_rows(i) && start <= f->len; row++) {
        int end = ip_line_end(f, start), from = start, to;
        int y = top + 1 + row * tp_row_high(i), caret = focus && f->caret >= start && f->caret <= end;
        if (caret) /* a long line is shown from where the caret is still in sight */
            while (from < f->caret && ip_measure(f->text + from, f->caret - from) > kTpFieldRight - kTpFieldLeft - 9)
                from++;
        to = from;
        while (to < end && ip_measure(f->text + from, to - from + 1) <= kTpFieldRight - kTpFieldLeft - 8)
            to++;
        if (grey)
            sp_ink();
        else
            sp_set(0);
        tp_draw_bytes(kTpFieldLeft + 4, y + 11, f->text + from, to - from);
        if (caret) {
            int x = kTpFieldLeft + 4 + ip_measure(f->text + from, f->caret - from);
            sp_set(0);
            sp_box(y + 1, x, y + tp_row_high(i), x + 1);
        }
        start = end + 1;
    }
    sp_small(0);
}

static inline void tp_draw_popup(int top, const char *title, int enabled)
{
    sp_set(enabled ? 0xFF : 0xEE);
    sp_box(top + 1, kTpPopLeft + 1, top + kTpPopHigh - 1, kTpPopRight - 1);
    if (enabled)
        sp_set(0);
    else
        sp_ink();
    sp_round(top, kTpPopLeft, top + kTpPopHigh, kTpPopRight);
    sp_text(kTpPopLeft + 8, top + 14, title, 0);
    for (int i = 0; i < 4; i++)
        sp_box(top + 8 + i, kTpPopRight - 13 + i, top + 9 + i, kTpPopRight - 6 - i);
}

static inline void tp_draw_button(const TpPanel *p, int pressed)
{
    const char *title = tp_button_disconnects(p) ? "Disconnect" : "Connect";
    sp_face_box(kTpButtonTop, kTpButtonLeft, kTpButtonBottom, kTpButtonRight);
    if (!tp_button_enabled(p)) {
        sp_button_off(kTpButtonTop, kTpButtonLeft, kTpButtonBottom, kTpButtonRight, title);
        return;
    }
    sp_set(pressed ? 0x55 : 0xFF);
    sp_box(kTpButtonTop + 1, kTpButtonLeft + 1, kTpButtonBottom - 1, kTpButtonRight - 1);
    sp_set(0);
    sp_round(kTpButtonTop, kTpButtonLeft, kTpButtonBottom, kTpButtonRight);
    if (pressed)
        sp_set(0xFF);
    sp_text((kTpButtonLeft + kTpButtonRight) / 2, kTpButtonTop + 13, title, 1);
}

/* The status sentence, broken at a space where it is wider than the window. */
static inline void tp_draw_status(const TpPanel *p)
{
    char text[kTpText], line[64];
    int at = 0;
    tp_status(p, text);
    sp_face_box(kTpStatusLine - 12, 4, kTpStatusLine + (kTpStatusLines - 1) * kTpStatusStep + 4, kSpWidth - 4);
    for (int row = 0; row < kTpStatusLines && text[at]; row++) {
        int n = 0, cut = 0;
        while (text[at + n] && n < 63) {
            line[n] = text[at + n];
            line[n + 1] = 0;
            if (sp_width(line) > kTpStatusWide)
                break;
            n++;
            if (text[at + n] == ' ' || !text[at + n])
                cut = n;
        }
        if (!cut)
            cut = n;
        line[cut] = 0;
        sp_face_ink();
        sp_text(kTpLabelLeft, kTpStatusLine + row * kTpStatusStep, line, 0);
        at += cut;
        while (text[at] == ' ')
            at++;
    }
}

static inline void tp_label(int v, const char *s)
{
    sp_face_ink();
    sp_text(kTpLabelLeft, v, s, 0);
}

static inline void tp_draw_window(const TpPanel *p)
{
    static const char *const labels[kTpFields] = {"IP Address:", "Subnet mask:", "Router address:",
                                                  "Name server addr.:", "Search domain names:"};
    static const int16_t base[kTpFields] = {129, 149, 169, 193, 235};
    sp_header(kTpArt, "TCP/IP");
    tp_label(72, "Connect via:");
    tp_draw_popup(kTpViaTop, p->absent || p->connect == TC_CONNECT_ETHERNET ? "Ethernet" : "Off", tp_via_enabled(p));
    sp_group_box(86, 268, "Setup");
    tp_label(106, "Configure:");
    tp_draw_popup(kTpConfigureTop, p->configure == TC_CONFIGURE_MANUAL ? "Manually" : "Using DHCP Server",
                  tp_configure_enabled(p));
    for (int i = 0; i < kTpFields; i++) {
        tp_label(base[i], labels[i]);
        tp_draw_field(p, i);
    }
    tp_draw_status(p);
    tp_draw_button(p, 0);
}
#endif /* SP_DRAW_RULES */
