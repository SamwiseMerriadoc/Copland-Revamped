/* ---------------------------------------------------------------------------------------------------
 * internet_panel_logic.h: what the "Internet" panel decides, apart from the Toolbox: the fields and their
 * tabs, the text editing in them, the lines of the signature, and how the fields become records of the
 * settings (record_file.h) and back.
 *
 * Text preferences are stored as Pascal strings, the signature as plain text, the mail account as
 * "user@server" (the Internet Config habit; HYPOTHESIS, written from memory of it).
 *
 * Plain C99, no Toolbox types: the PowerPC program and the host test compile the same text.
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_INTERNET_PANEL_LOGIC_H
#define COPLAND_INTERNET_PANEL_LOGIC_H

#include <stdint.h>

#include "record_file.h"

enum {
    kIpTabPersonal,
    kIpTabMail,
    kIpTabWeb,
    kIpTabNews,
    kIpTabAdvanced,
    kIpTabs
};

enum {
    kIpName,
    kIpEmail,
    kIpOrg,
    kIpSignature,
    kIpIncoming,
    kIpUser,
    kIpOutgoing,
    kIpHome,
    kIpSearch,
    kIpNews,
    kIpFields
};

enum {
    kIpMaxName = 31,    /* a set's name: an HFS name */
    kIpMaxSets = 16,
    kIpStore = 4096,    /* the whole set as stored */
    kIpMaxSignature = 1024,
    kIpLinesMax = kIpMaxSignature + 1
};

enum { kIpKeyBackspace = 8, kIpKeyTab = 9, kIpKeyReturn = 13, kIpKeyLeft = 28, kIpKeyRight = 29, kIpKeyUp = 30,
       kIpKeyDown = 31, kIpKeyForwardDelete = 127, kIpKeyHome = 1, kIpKeyEnd = 4 };

typedef struct {
    int tab, limit;
} IpFieldInfo;

static inline const IpFieldInfo *ip_info(int f)
{
    static const IpFieldInfo info[kIpFields] = {
        {kIpTabPersonal, 63}, {kIpTabPersonal, 127}, {kIpTabPersonal, 63}, {kIpTabPersonal, kIpMaxSignature},
        {kIpTabMail, 63},     {kIpTabMail, 63},      {kIpTabMail, 63},     {kIpTabWeb, 255},
        {kIpTabWeb, 255},     {kIpTabNews, 63},
    };
    return &info[f];
}

typedef struct {
    int len, caret, limit, multiline;
    int edited; /* changed by the user: only such a field is written back */
    uint8_t text[kIpMaxSignature];
} IpField;

typedef struct {
    IpField f[kIpFields];
} IpFields;

static inline void ip_reset(IpFields *all)
{
    for (int i = 0; i < kIpFields; i++) {
        all->f[i].len = all->f[i].caret = all->f[i].edited = 0;
        all->f[i].limit = ip_info(i)->limit;
        all->f[i].multiline = i == kIpSignature;
    }
}

static inline void ip_field_set(IpField *f, const uint8_t *text, int n)
{
    if (n > f->limit)
        n = f->limit;
    if (n < 0)
        n = 0;
    rf_copy(f->text, text, n);
    f->len = f->caret = n;
}

/* The next or previous field of the same tab, or `from` when the tab has only that one. */
static inline int ip_next_field(int from, int step)
{
    int f = from;
    for (int i = 0; i < kIpFields; i++) {
        f = (f + step + kIpFields) % kIpFields;
        if (ip_info(f)->tab == ip_info(from)->tab)
            return f;
    }
    return from;
}

/* The first field of a tab, or -1. */
static inline int ip_first_field(int tab)
{
    for (int i = 0; i < kIpFields; i++)
        if (ip_info(i)->tab == tab)
            return i;
    return -1;
}

static inline void ip_insert(IpField *f, uint8_t c)
{
    if (f->len >= f->limit)
        return;
    for (int i = f->len; i > f->caret; i--)
        f->text[i] = f->text[i - 1];
    f->text[f->caret++] = c;
    f->len++;
    f->edited = 1;
}

static inline void ip_delete_at(IpField *f, int at)
{
    if (at < 0 || at >= f->len)
        return;
    for (int i = at; i + 1 < f->len; i++)
        f->text[i] = f->text[i + 1];
    f->len--;
    f->edited = 1;
    if (f->caret > at)
        f->caret--;
}

/* The start of the line the position is in (lines end with a return). */
static inline int ip_line_start(const IpField *f, int at)
{
    while (at > 0 && f->text[at - 1] != kIpKeyReturn)
        at--;
    return at;
}

static inline int ip_line_end(const IpField *f, int at)
{
    while (at < f->len && f->text[at] != kIpKeyReturn)
        at++;
    return at;
}

/* One key into a field. Returns 1 if the field took it (text or caret may have changed), 0 if it is a
 * key that moves to another field (tab, or return in a one-line field). */
static inline int ip_key(IpField *f, int c)
{
    if (c == kIpKeyTab || (c == kIpKeyReturn && !f->multiline))
        return 0;
    if (c == kIpKeyBackspace) {
        ip_delete_at(f, f->caret - 1);
    } else if (c == kIpKeyForwardDelete) {
        ip_delete_at(f, f->caret);
    } else if (c == kIpKeyLeft) {
        if (f->caret > 0)
            f->caret--;
    } else if (c == kIpKeyRight) {
        if (f->caret < f->len)
            f->caret++;
    } else if (c == kIpKeyHome) {
        f->caret = ip_line_start(f, f->caret);
    } else if (c == kIpKeyEnd) {
        f->caret = ip_line_end(f, f->caret);
    } else if (c == kIpKeyUp || c == kIpKeyDown) {
        int column = f->caret - ip_line_start(f, f->caret), to;
        if (c == kIpKeyUp) {
            int start = ip_line_start(f, f->caret);
            if (!start)
                return 1;
            to = ip_line_start(f, start - 1);
        } else {
            int end = ip_line_end(f, f->caret);
            if (end >= f->len)
                return 1;
            to = end + 1;
        }
        int end = ip_line_end(f, to);
        f->caret = to + column > end ? end : to + column;
    } else if (c == kIpKeyReturn || c >= 32) {
        ip_insert(f, (uint8_t)c);
    }
    return 1;
}

/* How wide n bytes of text are in the field's font: the includer defines it. No pointer to a function is
 * passed: the program's own code cannot call through one (a CFM function pointer is not a code address). */
static int ip_measure(const uint8_t *text, int n);

/* The first byte shown in a one-line field of `width` pixels, so that the caret is in sight. */
static inline int ip_scroll(const IpField *f, int width)
{
    int from = 0;
    while (from < f->caret && ip_measure(f->text + from, f->caret - from) > width)
        from++;
    return from;
}

/* The lines of the signature: each ends at a return or where the next byte would pass `width`. starts
 * gets the first byte of each line; returns how many there are (at least one). A break by width takes
 * the line back to just after its last space when it has one. */
static inline int ip_wrap(const IpField *f, int width, uint16_t *starts, int max)
{
    int n = 0, at = 0;
    if (max > 0)
        starts[n++] = 0;
    while (at < f->len && n < max) {
        int from = starts[n - 1], end = at;
        if (f->text[at] == kIpKeyReturn) {
            starts[n++] = (uint16_t)++at;
            continue;
        }
        if (ip_measure(f->text + from, end - from + 1) > width && end > from) {
            int back = end;
            while (back > from && f->text[back - 1] != ' ')
                back--;
            starts[n++] = (uint16_t)(back > from ? back : end);
            at = starts[n - 1];
            continue;
        }
        at++;
    }
    return n;
}

/* The line the caret is in. */
static inline int ip_caret_line(const uint16_t *starts, int n, int caret)
{
    int line = 0;
    while (line + 1 < n && starts[line + 1] <= caret)
        line++;
    return line;
}

/* The position in text[from..to) nearest to x pixels from its start. */
static inline int ip_click_at(const uint8_t *text, int from, int to, int x)
{
    int at = from, before = 0;
    while (at < to && text[at] != kIpKeyReturn) {
        int after = ip_measure(text + from, at - from + 1);
        if (x < (before + after) / 2)
            break;
        before = after;
        at++;
    }
    return at;
}

/* ---- fields and records ---- */
static inline const char *ip_key_name(int field)
{
    static const char *const names[kIpFields] = {
        "RealName", "Email",       "Organization", "Signature",           "MailAccount",
        "MailAccount", "SMTPHost", "WWWHomePage",  "WebSearchPagePrefs", "NNTPHost",
    };
    return names[field];
}

static inline int ip_cstr(const char *s)
{
    int n = 0;
    while (s[n])
        n++;
    return n;
}

/* The bytes of a stored Pascal string: their start and, in *n, their number. */
static inline const uint8_t *ip_pstring(const RfRecord *r, int *n)
{
    int len = r->data_len > 0 ? r->data[0] : 0;
    if (len > r->data_len - 1)
        len = r->data_len > 0 ? r->data_len - 1 : 0;
    *n = len;
    return r->data_len > 0 ? r->data + 1 : r->data;
}

static inline void ip_load_fields(const uint8_t *buf, int len, IpFields *all)
{
    ip_reset(all);
    for (int i = 0; i < kIpFields; i++) {
        const char *key = ip_key_name(i);
        RfRecord r;
        int n;
        const uint8_t *p;
        if (rf_find(buf, len, (const uint8_t *)key, ip_cstr(key), &r) < 0)
            continue;
        if (i == kIpSignature) {
            ip_field_set(&all->f[i], r.data, r.data_len);
            continue;
        }
        p = ip_pstring(&r, &n);
        if (i == kIpUser || i == kIpIncoming) {
            int at = -1;
            for (int k = 0; k < n; k++)
                if (p[k] == '@')
                    at = k;
            if (i == kIpUser)
                ip_field_set(&all->f[i], p, at < 0 ? n : at);
            else if (at >= 0)
                ip_field_set(&all->f[i], p + at + 1, n - at - 1);
        } else {
            ip_field_set(&all->f[i], p, n);
        }
    }
}

/* Sets (or, for an empty value, removes) one record. 1 if the set changed, 0 if it did not, -1 if there
 * was no room. A locked record stays as it is. */
static inline int ip_put(uint8_t *buf, int *len, const char *key, const uint8_t *data, int n)
{
    RfRecord r;
    int index = rf_find(buf, *len, (const uint8_t *)key, ip_cstr(key), &r);
    if (index >= 0 && (r.attr & 1))
        return 0;
    if (!n)
        return index >= 0 ? rf_remove(buf, len, index) : 0;
    if (index >= 0 && r.data_len == n) {
        int i = 0;
        while (i < n && r.data[i] == data[i])
            i++;
        if (i == n)
            return 0;
    }
    return rf_set(buf, len, kIpStore, (const uint8_t *)key, ip_cstr(key), (uint16_t)(index >= 0 ? r.attr : 0), data,
                  n)
               ? 1
               : -1;
}

static inline int ip_put_pstring(uint8_t *buf, int *len, const char *key, const uint8_t *text, int n)
{
    uint8_t p[256];
    if (n > 255)
        n = 255;
    p[0] = (uint8_t)n;
    rf_copy(p + 1, text, n);
    return ip_put(buf, len, key, p, n ? n + 1 : 0);
}

/* Writes the fields into the set: 1 changed, 0 unchanged, -1 the set would be too big. */
static inline int ip_store_fields(const IpFields *all, uint8_t *buf, int *len)
{
    uint8_t account[512];
    const uint8_t *user = all->f[kIpUser].text, *host = all->f[kIpIncoming].text;
    int user_len = all->f[kIpUser].len, host_len = all->f[kIpIncoming].len;
    int changed = 0, n = 0, got;
    for (int i = 0; i < kIpFields; i++) {
        const IpField *f = &all->f[i];
        if (i == kIpIncoming || i == kIpUser || !f->edited)
            continue;
        if (i == kIpSignature)
            got = ip_put(buf, len, ip_key_name(i), f->text, f->len);
        else
            got = ip_put_pstring(buf, len, ip_key_name(i), f->text, f->len);
        if (got < 0)
            return -1;
        changed |= got;
    }
    if (!all->f[kIpUser].edited && !all->f[kIpIncoming].edited)
        return changed;
    {
        /* A part that was not edited comes from the stored account: its field may hold only the start of it. */
        RfRecord r;
        if (rf_find(buf, *len, (const uint8_t *)"MailAccount", 11, &r) >= 0) {
            int old_len, at = -1;
            const uint8_t *old = ip_pstring(&r, &old_len);
            for (int k = 0; k < old_len; k++)
                if (old[k] == '@')
                    at = k;
            if (!all->f[kIpUser].edited) {
                user = old;
                user_len = at < 0 ? old_len : at;
            }
            if (!all->f[kIpIncoming].edited) {
                host = old + at + 1;
                host_len = at < 0 ? 0 : old_len - at - 1;
            }
        }
    }
    rf_copy(account, user, user_len);
    n = user_len;
    if (host_len) {
        account[n++] = '@';
        rf_copy(account + n, host, host_len);
        n += host_len;
    }
    if (n > 255)
        return -1; /* rather than cut it */
    got = ip_put_pstring(buf, len, "MailAccount", account, n);
    if (got < 0)
        return -1;
    return changed | got;
}

/* The name of the next set: "My Settings 2", "My Settings 3", ...: the number n (2 and up). */
static inline int ip_new_name(uint8_t *out /* Pascal, 32 bytes */, int n)
{
    static const char base[] = "My Settings ";
    int at = 0;
    while (base[at]) {
        out[1 + at] = (uint8_t)base[at];
        at++;
    }
    if (n >= 10)
        out[1 + at++] = (uint8_t)('0' + n / 10);
    out[1 + at++] = (uint8_t)('0' + n % 10);
    out[0] = (uint8_t)at;
    return at;
}

/* ---- the window ---- */
enum {
    kIpHeight = 356,
    kIpPopLeft = 170,
    kIpPopRight = 370,
    kIpActiveTop = 58,
    kIpEditTop = 82,
    kIpPopHigh = 19,
    kIpTabTop = 112,
    kIpTabBottom = 132,
    kIpTabLeft = 12,
    kIpTabWide = 80,
    kIpFieldLeft = 170,
    kIpFieldRight = 406,
    kIpFieldTop = 144,
    kIpFieldStep = 20,
    kIpFieldHigh = 17,
    kIpSigTop = 208,
    kIpSigBottom = 274,
    kIpSigLine = 12,
    kIpSigRows = 5,
    kIpListTop = 144,
    kIpListRows = 8,
    kIpMessageY = 290,
    kIpBandLines = 3
};

/* The disclaimer, word for word, and the lines it is drawn in. */
#define IP_DISCLAIMER_LINE1 "The greyed part of this control panel is a nonfunctional"
#define IP_DISCLAIMER_LINE2 "placeholder prototype: Password. The system services it"
#define IP_DISCLAIMER_LINE3 "needs are not built yet."

/* The box of a field (left, top, right, bottom). */
static inline void ip_box_of(int field, int *left, int *top, int *right, int *bottom)
{
    int row = 0;
    *left = kIpFieldLeft;
    *right = kIpFieldRight;
    if (field == kIpSignature) {
        *top = kIpSigTop;
        *bottom = kIpSigBottom;
        return;
    }
    if (field == kIpEmail || field == kIpUser || field == kIpSearch)
        row = 1;
    else if (field == kIpOrg)
        row = 2;
    else if (field == kIpOutgoing)
        row = 3;
    *top = kIpFieldTop + row * kIpFieldStep;
    *bottom = *top + kIpFieldHigh;
}

/* The field of the tab at (h, v), or -1. */
static inline int ip_hit_field(int tab, int h, int v)
{
    for (int i = 0; i < kIpFields; i++) {
        int l, t, r, b;
        if (ip_info(i)->tab != tab)
            continue;
        ip_box_of(i, &l, &t, &r, &b);
        if (h >= l && h < r && v >= t && v < b)
            return i;
    }
    return -1;
}

static inline int ip_hit_tab(int h, int v)
{
    if (v < kIpTabTop || v >= kIpTabBottom || h < kIpTabLeft || h >= kIpTabLeft + kIpTabs * kIpTabWide)
        return -1;
    return (h - kIpTabLeft) / kIpTabWide;
}

/* 0 the active set's pop-up, 1 the edit set's, -1 neither. */
static inline int ip_hit_popup(int h, int v)
{
    if (h < kIpPopLeft || h >= kIpPopRight)
        return -1;
    if (v >= kIpActiveTop && v < kIpActiveTop + kIpPopHigh)
        return 0;
    if (v >= kIpEditTop && v < kIpEditTop + kIpPopHigh)
        return 1;
    return -1;
}

#endif /* COPLAND_INTERNET_PANEL_LOGIC_H */
