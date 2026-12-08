/*
 * mach64_fcode_rom.c -- write the project's stand-in PCI expansion ROM for DingusPPC's emulated
 * ATI Mach64 GX display card (`--pci_A1 AtiMach64Gx`), used by the Power Mac 9500 profile, which
 * has no on-board video.
 *
 *   mach64_fcode_rom OUT.bin
 *
 * DingusPPC loads the card ROM from a file named 113-32900-004_Apple_MACH64.bin. This tool writes a
 * project-authored replacement with no Apple code in it (owner approval 2026-12-07). The ROM holds a
 * PCI data structure (vendor 0x1002, device 0x4758, class 030000, code type 1 = Open Firmware) and a
 * small FCode program that Open Firmware 1.0.5 runs at probe time. The program:
 *
 *   - names the node "ATY,mach64" (the name Copland D11E4's FBufATIPlugin matches) with
 *     device_type "display", and sets width/height/linebytes/depth = 640/480/640/8 and
 *     needFullInit = 0 (the card comes up already initialised, as a real card does after its
 *     FCode has run);
 *   - declares reg = config space + BAR0 (16 MB: VRAM + registers). The expansion ROM is
 *     deliberately NOT in reg: otherwise Open Firmware lists the ROM first in assigned-addresses
 *     and the driver, which takes AAPL,address[0] as BAR0, polls its registers one page too low;
 *   - installs an IEEE 1275 fb8 display through is-install. The install routine reads BAR0 from
 *     config space, maps it with the non-relocatable form of map-in (OF 1.0.5's bandit map-in
 *     installs a 1:1 translation for that form; the relocatable form returns 0), stores it in the
 *     global frame-buffer-adr (the value the Copland Tertiary Loader reads with
 *     "interpret frame-buffer-adr"), programs and enables a 640x480 60 Hz 8-bit mode (IBM RGB514
 *     DAC: PLL source/dividers, pixel format, PLL enable; Mach64 CRTC: timing, pitch, then
 *     CRTC_GEN_CNTL enable last), and calls fb8-install. A running CRTC is required: D11E4's
 *     driver waits for vertical blank (CRTC_INT_CNTL bit 0) before it touches the mode, and the
 *     emulated card only produces vertical blanks while its CRTC is enabled;
 *   - provides set-colors and color! as no-ops so the loader's CLUT call succeeds.
 *
 * C99, no dependencies (project ADR-0009: new host tools are C99). Copland Reconstruction Project.
 */
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { WIDTH = 640, HEIGHT = 480, DEPTH = 8, MAX_ROM = 4096 };

static uint8_t body[2048];
static size_t n;

static void b(unsigned v) { body[n++] = (uint8_t)v; }
static void bytes(const char *s, size_t len) { memcpy(body + n, s, len); n += len; }
static void tok(unsigned t) { b(t >> 8); b(t & 0xFF); }
static void lit(uint32_t v) { b(0x10); b(v >> 24); b((v >> 16) & 0xFF); b((v >> 8) & 0xFF); b(v & 0xFF); }
static void str(const char *s) { size_t len = strlen(s); b(0x12); b((unsigned)len); bytes(s, len); }

/* FCode tokens (IEEE 1275-1994 Annex A) */
#define ZERO 0xA5
#define MINUS1 0xA4
#define DROP 0x46
#define OVER 0x48
#define OR 0x24
#define AND 0x23
#define PLUS 0x1E
#define DIV 0x21
#define B_TICK 0x11
#define NEW_TOKEN 0xB5
#define B_COLON 0xB7
#define B_SEMI 0xC2
#define B_TO 0xC3
#define EXTERNAL_TOKEN 0xCA
#define PROPERTY 0x0110
#define ENCODE_INT 0x0111
#define ENCODE_PLUS 0x0112
#define ENCODE_STRING 0x0114
#define MY_SPACE 0x0103
#define CALL_PARENT 0x0209
#define IS_INSTALL 0x011C
#define FRAME_BUFFER_ADR 0x0162
#define DEFAULT_FONT 0x016A
#define SET_FONT 0x016B
#define CHAR_HEIGHT 0x016C
#define CHAR_WIDTH 0x016D
#define FB8_INSTALL 0x018B
#define C_STORE 0x75
#define L_STORE 0x73

/* Mach64 GX memory-mapped register block 0 sits at BAR0 + 0x7FFC00 in the 8 MB little-endian half.
 * The registers are little-endian; Open Firmware's l! is a big-endian store, so dword values are
 * byte-swapped here. DAC registers are byte-wide: DAC_CNTL bit 0 selects RGB514 registers 4-7
 * (INDEX_LOW, INDEX_HIGH, INDEX_DATA) at DAC_REGS bytes 0-3. */
enum { MM_REGS = 0x7FFC00, CRTC_H_TOTAL_DISP = 0x00, CRTC_H_SYNC_STRT_WID = 0x04,
       CRTC_V_TOTAL_DISP = 0x08, CRTC_V_SYNC_STRT_WID = 0x0C, CRTC_OFF_PITCH = 0x14,
       CRTC_GEN_CNTL = 0x1C, DAC_REGS = 0xC0, DAC_CNTL = 0xC4 };

static uint32_t bswap32(uint32_t v) {
    return (v >> 24) | ((v >> 8) & 0xFF00u) | ((v << 8) & 0xFF0000u) | (v << 24);
}

/* one phys.hi phys.mid phys.lo size.hi size.lo entry of reg: phys.hi = my-space | hi_bits */
static void reg_entry(uint32_t hi_bits, uint32_t size, int first) {
    tok(MY_SPACE); lit(hi_bits); b(OR); tok(ENCODE_INT);
    if (!first) tok(ENCODE_PLUS);
    for (int i = 0; i < 4; i++) {           /* phys.mid, phys.lo, size.hi = 0; size.lo */
        lit(i == 3 ? size : 0u); tok(ENCODE_INT); tok(ENCODE_PLUS);
    }
}

static void str_prop(const char *name, const char *value) {
    str(value); tok(ENCODE_STRING); str(name); tok(PROPERTY);
}

static void int_prop(const char *name, uint32_t value) {
    if (value == 0) b(ZERO); else lit(value);
    tok(ENCODE_INT); str(name); tok(PROPERTY);
}

/* ( -- )  value  frame-buffer-adr MM_REGS+off +  l!  (or c! for a byte register) */
static void reg_store(uint32_t off, uint32_t value, int byte) {
    lit(byte ? value : bswap32(value)); tok(FRAME_BUFFER_ADR); lit(MM_REGS + off); b(PLUS);
    b(byte ? C_STORE : L_STORE);
}

static void rgb514_ind(unsigned index, unsigned value) {
    reg_store(DAC_REGS + 0, index, 1);   /* INDEX_LOW */
    reg_store(DAC_REGS + 2, value, 1);   /* INDEX_DATA */
}

/* 640x480 at 60 Hz, 8 bits per pixel (VGA timing: 800 x 525 total; pixel clock from the RGB514
 * PLL as DingusPPC models it, 14.31818 MHz x 70 / (2 x 20) = 25.06 MHz). */
static void set_mode(void) {
    reg_store(DAC_CNTL, 1, 1);           /* select RGB514 registers 4-7 */
    reg_store(DAC_REGS + 1, 0, 1);       /* INDEX_HIGH = 0 */
    rgb514_ind(0x10, 0x01);              /* PLL_CTL_1: PLL reference source 1 */
    rgb514_ind(0x20, 0x85);              /* F0_M0: post-divider 2, VCO divide 65 + 5 */
    rgb514_ind(0x21, 0x14);              /* F1_N0: reference divide 20 */
    rgb514_ind(0x0A, 0x03);              /* PIX_FORMAT: 8 bpp */
    rgb514_ind(0x02, 0x01);              /* MISC_CLK_CNTL: PLL_ENAB */
    reg_store(DAC_CNTL, 0, 1);           /* back to the CLUT registers */
    reg_store(CRTC_H_TOTAL_DISP, (79u << 16) | 99u, 0);       /* 640/8-1, 800/8-1 */
    reg_store(CRTC_H_SYNC_STRT_WID, (12u << 16) | 82u, 0);    /* sync at 656, 96 wide */
    reg_store(CRTC_V_TOTAL_DISP, (479u << 16) | 524u, 0);     /* 480-1, 525-1 */
    reg_store(CRTC_V_SYNC_STRT_WID, (2u << 16) | 489u, 0);    /* sync at 490, 2 lines */
    reg_store(CRTC_OFF_PITCH, (WIDTH / 8u) << 22, 0);         /* offset 0, pitch 640 pixels */
    reg_store(CRTC_GEN_CNTL, (1u << 25) | (1u << 24) | (2u << 8), 0); /* enable, ext display, 8 bpp */
}

static void external(const char *name, unsigned token, const uint8_t *code, size_t len) {
    size_t l = strlen(name);
    b(EXTERNAL_TOKEN); b((unsigned)l); bytes(name, l); tok(token); b(B_COLON);
    memcpy(body + n, code, len); n += len;
    b(B_SEMI);
}

int main(int argc, char **argv) {
    if (argc != 2) { fprintf(stderr, "usage: %s OUT.bin\n", argv[0]); return 2; }

    reg_entry(0x00000000u, 0, 1);              /* configuration space */
    reg_entry(0x02000010u, 0x01000000u, 0);    /* BAR0: 16 MB aperture (VRAM + registers) */
    str("reg"); tok(PROPERTY);
    str_prop("name", "ATY,mach64");
    str_prop("device_type", "display");
    str_prop("compatible", "ATY,mach64");
    str_prop("model", "ATY,mach64");
    lit(WIDTH); tok(ENCODE_INT); str("width"); tok(PROPERTY);
    lit(HEIGHT); tok(ENCODE_INT); str("height"); tok(PROPERTY);
    lit(WIDTH * DEPTH / 8); tok(ENCODE_INT); str("linebytes"); tok(PROPERTY);
    lit(DEPTH); tok(ENCODE_INT); str("depth"); tok(PROPERTY);
    int_prop("needFullInit", 0);

    /* : fb-install  my-space 10 + " config-l@" $call-parent FFFFFFF0 and
     *   0 my-space 82000010 or 1000000 " map-in" $call-parent to frame-buffer-adr
     *   default-font set-font  W H over char-width / over char-height / fb8-install ;
     * ' fb-install is-install */
    b(NEW_TOKEN); tok(0x800); b(B_COLON);
    tok(MY_SPACE); lit(0x10); b(PLUS); str("config-l@"); tok(CALL_PARENT);
    lit(0xFFFFFFF0u); b(AND);
    b(ZERO); tok(MY_SPACE); lit(0x82000010u); b(OR); lit(0x01000000u); str("map-in"); tok(CALL_PARENT);
    b(B_TO); tok(FRAME_BUFFER_ADR);
    set_mode();
    tok(DEFAULT_FONT); tok(SET_FONT);
    lit(WIDTH); lit(HEIGHT); b(OVER); tok(CHAR_WIDTH); b(DIV); b(OVER); tok(CHAR_HEIGHT); b(DIV);
    tok(FB8_INSTALL);
    b(B_SEMI);
    b(B_TICK); tok(0x800); tok(IS_INSTALL);

    static const uint8_t drop3[] = {DROP, DROP, DROP}, drop4[] = {DROP, DROP, DROP, DROP};
    external("set-colors", 0x804, drop3, sizeof drop3);   /* ( adr index #indices -- ) */
    external("color!", 0x805, drop4, sizeof drop4);       /* ( r g b index -- ) */
    b(0x00);                                              /* end0 */

    /* FCode header: start1 (F1), format 08, checksum of the body, total length incl. header */
    unsigned sum = 0;
    for (size_t i = 0; i < n; i++) sum += body[i];
    size_t fc_len = 8 + n;
    size_t size = (0x34 + fc_len + 511) / 512 * 512;
    if (size > MAX_ROM) { fprintf(stderr, "FCode too large\n"); return 1; }

    static uint8_t rom[MAX_ROM];
    rom[0] = 0x55; rom[1] = 0xAA;
    rom[2] = 0x34; rom[3] = 0x00;                        /* pointer to the FCode image */
    rom[0x18] = 0x1C; rom[0x19] = 0x00;                  /* pointer to the PCI data structure */
    uint8_t *p = rom + 0x1C;                             /* PCIR, little-endian fields */
    memcpy(p, "PCIR", 4);
    p[4] = 0x02; p[5] = 0x10;                            /* vendor 0x1002 (ATI) */
    p[6] = 0x58; p[7] = 0x47;                            /* device 0x4758 (Mach64 GX) */
    p[10] = 0x18;                                        /* structure length */
    p[12] = 0x00; p[13] = 0x00; p[14] = 0x00; p[15] = 0x03; /* revision 0, class code 030000 */
    p[16] = (uint8_t)(size / 512); p[17] = (uint8_t)((size / 512) >> 8); /* image length / 512 */
    p[20] = 1;                                           /* code type 1: Open Firmware */
    p[21] = 0x80;                                        /* last image */
    uint8_t *f = rom + 0x34;
    f[0] = 0xF1; f[1] = 0x08;
    f[2] = (uint8_t)((sum >> 8) & 0xFF); f[3] = (uint8_t)(sum & 0xFF);
    f[4] = (uint8_t)(fc_len >> 24); f[5] = (uint8_t)(fc_len >> 16);
    f[6] = (uint8_t)(fc_len >> 8); f[7] = (uint8_t)fc_len;
    memcpy(f + 8, body, n);

    FILE *out = fopen(argv[1], "wb");
    if (!out || fwrite(rom, 1, size, out) != size || fclose(out) != 0) { perror(argv[1]); return 1; }
    printf("%zu FCode bytes, %zu ROM bytes\n", fc_len, size);
    return 0;
}
