/* netresult.h - nr_report(name, pass, detail): lets a NETWORK TEST PROGRAM show its result on the screen and in one small file, so a driver that
 * cannot read the debugger lines still sees it.  TEST PROGRAMS ONLY: no shipping source includes this file (tests/net/wire/check_no_nr_report_in_shipping.sh
 * checks that, and that no shipping PEF contains the name nr_report or the file-name suffix " Result").  Test programs include it only under
 * "#ifdef NR_REPORT", so a build without -DNR_REPORT=1 stays byte-identical to the build before this file existed.
 *
 *   nr_report("NetEcho", pass, "udp=2 tcp=2 fail=0");
 *     1. writes the TEXT file ":NetEcho Result" (creator 'ttxt') into the program's own folder: line 1 = "PASS" or "FAIL", line 2 = the detail, CR line ends;
 *     2. opens one small window titled with the program name and draws ONE line: "PASS udp=2 tcp=2 fail=0".
 *   The detail holds COUNTS ONLY: a list of  key=integer  pairs ("key" = lower-case letters and "_", the integer = optional "-" and 1..9 digits), separated by single
 *   spaces.  Anything else (an address, a host or computer name, free text) is not copied: the line then reads "detail=rejected".  No address, no name, no
 *   connection log is ever written to the file or the window.
 * Freestanding C99 for PowerPC; needs the imports listed in the build rule (otmod.mk, NR_IMPORTS): NewWindow SetPort MoveTo DrawString
 * FSMakeFSSpec FSpCreate FSpOpenDF FSWrite SetEOF FSClose FlushVol. */
#ifndef NETRESULT_H
#define NETRESULT_H
#include <stddef.h>
#include <stdint.h>

#pragma pack(push, 2)
typedef struct { int16_t vRefNum; int32_t parID; uint8_t name[64]; } NRSpec;
typedef struct { int16_t top, left, bottom, right; } NRRect;
#pragma pack(pop)

extern void *nr_NewWindow(void *wStorage, const NRRect *boundsRect, const uint8_t *title, uint8_t visible, int16_t procID, void *behind, uint8_t goAway, int32_t refCon) __asm__("NewWindow");
extern void nr_SetPort(void *port) __asm__("SetPort");
extern void nr_MoveTo(int16_t h, int16_t v) __asm__("MoveTo");
extern void nr_DrawString(const uint8_t *s) __asm__("DrawString");
extern int16_t nr_FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *fileName, void *spec) __asm__("FSMakeFSSpec");
extern int16_t nr_FSpCreate(const void *spec, uint32_t creator, uint32_t fileType, int16_t scriptTag) __asm__("FSpCreate");
extern int16_t nr_FSpOpenDF(const void *spec, int8_t permission, int16_t *refNum) __asm__("FSpOpenDF");
extern int16_t nr_FSWrite(int16_t refNum, int32_t *count, const void *buffer) __asm__("FSWrite");
extern int16_t nr_SetEOF(int16_t refNum, int32_t logEOF) __asm__("SetEOF");
extern int16_t nr_FSClose(int16_t refNum) __asm__("FSClose");
extern int16_t nr_FlushVol(const uint8_t *volName, int16_t vRefNum) __asm__("FlushVol");

#define NR_MAXDETAIL 96u

/* 1 if s is "key=int key=int ..." (counts only), 0 if not; an empty string is accepted */
static int nr_detail_ok(const char *s)
{
    size_t i = 0;
    if (s == NULL) return 1;
    while (s[i] != '\0') {
        size_t k = 0, d = 0;
        while ((s[i] >= 'a' && s[i] <= 'z') || s[i] == '_') { i++; k++; }
        if (k == 0 || s[i] != '=') return 0;
        i++;
        if (s[i] == '-') i++;
        while (s[i] >= '0' && s[i] <= '9') { i++; d++; }
        if (d == 0 || d > 9u) return 0;
        if (s[i] == ' ') { i++; if (s[i] == '\0') return 0; }
        else if (s[i] != '\0') return 0;
        if (i > NR_MAXDETAIL) return 0;
    }
    return 1;
}

/* append " key=value" (a plain integer) to a detail string being built in buf (capacity cap); the caller starts with buf[0] = 0 */
static void nr_kv(char *buf, size_t cap, const char *key, long v)
{
    size_t n = 0, i; char d[12]; int k = 0; unsigned long u;
    while (buf[n] != '\0') n++;
    if (n != 0 && n + 1 < cap) buf[n++] = ' ';
    for (i = 0; key[i] != '\0' && n + 1 < cap; i++) buf[n++] = key[i];
    if (n + 1 < cap) buf[n++] = '=';
    if (v < 0) { if (n + 1 < cap) buf[n++] = '-'; u = 0ul - (unsigned long)v; } else u = (unsigned long)v;
    do { d[k++] = (char)('0' + u % 10ul); u /= 10ul; } while (u != 0ul && k < 11);
    while (k > 0 && n + 1 < cap) buf[n++] = d[--k];
    buf[n] = '\0';
}

static void nr_report(const char *name, int pass, const char *detail)
{
    static const char kRej[] = "detail=rejected";
    static uint8_t pname[64], title[40], fname[64], line[NR_MAXDETAIL + 8u], text[NR_MAXDETAIL + 24u];
    const char *d = nr_detail_ok(detail) ? (detail != NULL ? detail : "") : kRej;
    size_t n = 0, i, tl = 0, ll = 0, xl = 0;
    static const char kSuffix[] = " Result";
    NRSpec spec; int16_t ref = 0; int32_t cnt; NRRect r; void *w;
    for (i = 0; name != NULL && name[i] != '\0' && n < 24u; i++) { char c = name[i]; if (c == ':') c = '-'; pname[1 + n++] = (uint8_t)c; }
    pname[0] = (uint8_t)n;
    /* the file ":<Name> Result" (a leading colon = in the default folder) */
    fname[1] = ':';
    for (i = 0; i < n; i++) fname[2 + i] = pname[1 + i];
    for (i = 0; kSuffix[i] != '\0'; i++) fname[2 + n + i] = (uint8_t)kSuffix[i];
    fname[0] = (uint8_t)(1u + n + i);
    /* title = the name; the window line = PASS|FAIL + detail */
    for (i = 0; i < n; i++) title[1 + tl++] = pname[1 + i];
    title[0] = (uint8_t)tl;
    { const char *v = pass ? "PASS" : "FAIL"; for (i = 0; v[i] != '\0'; i++) line[1 + ll++] = (uint8_t)v[i]; }
    if (d[0] != '\0') { line[1 + ll++] = ' '; for (i = 0; d[i] != '\0' && ll < NR_MAXDETAIL; i++) line[1 + ll++] = (uint8_t)d[i]; }
    line[0] = (uint8_t)ll;
    for (i = 1; i <= ll; i++) { text[xl++] = (i == 5u && line[i] == ' ') ? '\r' : (char)line[i]; }
    text[xl++] = '\r';
    /* file: create (ok if it exists), overwrite, set the length, flush */
    {
        int16_t e = nr_FSMakeFSSpec(0, 0, fname, &spec);
        if (e == 0 || e == -43) {
            e = nr_FSpCreate(&spec, 0x74747874u /* ttxt */, 0x54455854u /* TEXT */, 0);
            if (e == 0 || e == -48) {
                if (nr_FSpOpenDF(&spec, 3, &ref) == 0) {
                    cnt = (int32_t)xl;
                    if (nr_FSWrite(ref, &cnt, text) == 0) (void)nr_SetEOF(ref, (int32_t)xl);
                    (void)nr_FSClose(ref);
                    (void)nr_FlushVol(0, spec.vRefNum);
                }
            }
        }
    }
    /* window: one small window, one line */
    r.top = 60; r.left = 40; r.bottom = 100; r.right = 360;
    w = nr_NewWindow(NULL, &r, title, 1, 4 /* noGrowDocProc */, (void *)(intptr_t)-1, 0, 0);
    if (w != NULL) { nr_SetPort(w); nr_MoveTo(10, 24); nr_DrawString(line); }
}
#endif
