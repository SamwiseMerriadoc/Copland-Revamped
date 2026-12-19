/* SPDX-License-Identifier: GPL-2.0-or-later
 * gp_gtk.c — Golden Patcher PROTOTYPE, GTK 4 window for RHEL, Fedora and Ubuntu (owner, 2026-12-18);
 * Mac OS X and Windows in work (2026-12-19).
 *
 * Layout: a drop area for the Macintosh ROM and the Copland D11E4 folder (each with a file-browser
 * button), the user's machine (model, memory, emulator or real hardware), the patch files (fetched
 * from GitHub only when the user presses the button), where to save, Build.
 *
 * Look: the window frame and the file dialogs are the system's own. Everything inside the frame is
 * drawn in Copland's Platinum style by the CSS below, which is scoped to the ".platinum" class on
 * the window's content. In the light scheme the palette is Platinum's. In the dark scheme the same
 * shapes are drawn with the system theme's colours (window, text, view and accent colour).
 *
 * Where the scheme and the accent come from: the desktop portal on Linux, the user defaults on
 * Mac OS X, the registry on Windows (native_scheme below).
 */
#include <glib/gprintf.h>
#include <gtk/gtk.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#ifdef __APPLE__
#include <CoreFoundation/CoreFoundation.h>
#include <objc/message.h>
#include <objc/runtime.h>
#endif
#ifdef _WIN32
#include <windows.h>
#include <dwmapi.h>
#include <gdk/win32/gdkwin32.h>
#endif

#include "gp_core.h"
#include "gp_fetch.h"

/* GP_NATIVE_SCHEME: the system itself tells the scheme (no desktop portal on these systems) */
#if defined(__APPLE__) || defined(_WIN32)
#define GP_NATIVE_SCHEME 1
#endif

typedef struct {
    GtkApplication *gapp;
    GtkWidget *win, *root;
    GtkWidget *rom_status, *src_status, *rom_icon, *src_icon;
    GtkWidget *machine_dd, *ram_dd, *emu_radio, *real_radio, *scsi_label, *scsi_dd, *sys7_label, *sys7_box,
        *sys7_field, *sys7_note, *outcome;
    GtkWidget *files_status, *fetch_btn, *progress, *docs_check;
    GtkWidget *out_field, *status, *build_btn, *expander, *log_view;
    GtkTextBuffer *log;
    GtkCssProvider *css;
    GCancellable *cancel;
    GDBusConnection *bus;
    char *rom_path, *src_path, *sys7_path, *out_dir, *cache_dir, *dev_files;
    gp_rom_info rom;
    gp_source src;
    gp_snapshot snap;
    gboolean have_rom, have_src, have_snap, busy, fetching, dark, scheme_forced, have_accent, updating;
    double accent[3];
    int ram_values[16];
    size_t ram_count;
} App;

#ifdef GP_NATIVE_SCHEME
static void native_titlebar(App *a); /* below, with the other system-specific parts */
#endif

/* testers: GP_TEST_TRACE=1 writes what the window code does to the error output */
static void trace(const char *fmt, ...)
{
    va_list ap;
    if (!g_getenv("GP_TEST_TRACE"))
        return;
    va_start(ap, fmt);
    g_printerr("[gp %.3f] ", g_get_monotonic_time() / 1e6);
    g_vfprintf(stderr, fmt, ap);
    g_printerr("\n");
    va_end(ap);
}

/* ------------------------------------------------------------------------------------ the look */
static const char *first_family(const char *const *want)
{
    PangoFontFamily **fam = NULL;
    int n = 0, i;
    const char *hit = NULL;
    pango_font_map_list_families(pango_cairo_font_map_get_default(), &fam, &n);
    for (; *want && !hit; want++)
        for (i = 0; i < n; i++)
            if (g_ascii_strcasecmp(pango_font_family_get_name(fam[i]), *want) == 0) {
                hit = *want;
                break;
            }
    g_free(fam);
    return hit;
}

static const char CSS_RULES[] =
    ".platinum { background-color: @pl_face; color: @pl_text;"
    "  box-shadow: inset 1px 1px 0 @pl_hi, inset -1px -1px 0 @pl_lo; }\n"
    ".platinum label { color: @pl_text; }\n"
    ".platinum label.caption { color: @pl_text; }\n"
    ".platinum label.dim, .platinum label:disabled { color: @pl_dim; }\n"
    ".platinum label.note { color: @pl_note; }\n"
    /* group boxes: an etched rectangle, the title breaks its top line */
    ".platinum .group { border: 1px solid @pl_lo; box-shadow: 1px 1px 0 @pl_hi, inset 1px 1px 0 @pl_hi;"
    "  padding: 16px 14px 12px 14px; margin-top: 8px; }\n"
    ".platinum label.group-title { background-color: @pl_face; padding: 0 5px; margin-left: 9px; }\n"
    /* push buttons */
    ".platinum button.pl, .platinum dropdown > button { background-image: none; background-color: @pl_btn;"
    "  color: @pl_text; border: 1px solid @pl_frame; border-radius: 5px; padding: 2px 14px; min-height: 18px;"
    "  box-shadow: inset 1px 1px 0 @pl_hi, inset -1px -1px 0 @pl_lo; outline: none; transition: none;"
    "  text-shadow: none; -gtk-icon-shadow: none; }\n"
    ".platinum button.pl label, .platinum dropdown > button label { color: inherit; }\n"
    ".platinum button.pl:hover, .platinum dropdown > button:hover { background-color: @pl_btn; }\n"
    ".platinum button.pl:active, .platinum dropdown > button:checked { background-color: @pl_pressed;"
    "  color: @pl_pressed_fg; box-shadow: inset 1px 1px 0 @pl_shadow, inset -1px -1px 0 @pl_lo; }\n"
    ".platinum button.pl:disabled, .platinum dropdown > button:disabled { color: @pl_dim; border-color: @pl_dim;"
    "  box-shadow: none; }\n"
    ".platinum button.pl:focus-visible, .platinum dropdown > button:focus-visible,"
    " .platinum checkbutton:focus-visible > check, .platinum checkbutton:focus-visible > radio {"
    "  outline: 2px solid @pl_accent; outline-offset: 2px; }\n"
    /* the default button's ring */
    ".platinum button.pl.default { margin: 3px; box-shadow: inset 1px 1px 0 @pl_hi, inset -1px -1px 0 @pl_lo,"
    "  0 0 0 2px @pl_ring, 0 0 0 3px @pl_frame; }\n"
    ".platinum button.pl.default:active { box-shadow: inset 1px 1px 0 @pl_shadow, inset -1px -1px 0 @pl_lo,"
    "  0 0 0 2px @pl_ring, 0 0 0 3px @pl_frame; }\n"
    ".platinum button.pl.default:disabled { box-shadow: 0 0 0 2px @pl_face, 0 0 0 3px @pl_dim; }\n"
    /* pop-up menus */
    ".platinum dropdown > button { padding: 1px 6px 1px 10px; }\n"
    ".platinum dropdown > button > box > arrow { -gtk-icon-source: %ARROWS%; -gtk-icon-size: 12px;"
    "  min-width: 12px; min-height: 12px; margin-left: 8px; }\n"
    ".platinum popover, .platinum popover.menu { background: none; padding: 0; margin: 0; }\n"
    ".platinum popover > arrow { background: none; border: none; box-shadow: none; }\n"
    ".platinum popover > contents { background-color: @pl_face; color: @pl_text; border: 1px solid @pl_frame;"
    "  border-radius: 0; padding: 0; margin: 0 3px 3px 0; box-shadow: 2px 2px 0 alpha(black, 0.45); }\n"
    ".platinum popover scrolledwindow { margin: 0; padding: 0; border: none; background: none; }\n"
    ".platinum popover listview { background: none; color: @pl_text; margin: 0; padding: 2px 0; }\n"
    ".platinum popover listview > row { padding: 2px 16px 2px 8px; border-radius: 0; background: none;"
    "  color: @pl_text; outline: none; }\n"
    ".platinum popover listview > row:hover, .platinum popover listview > row:selected:hover,"
    " .platinum popover listview > row:focus-visible { background-color: @pl_accent; color: @pl_accent_fg; }\n"
    ".platinum popover listview > row:hover label, .platinum popover listview > row:focus-visible label {"
    "  color: @pl_accent_fg; }\n"
    ".platinum popover listview > row image { color: inherit; -gtk-icon-size: 12px; }\n"
    /* checkboxes (an X, as in D11E4) and radio buttons */
    ".platinum checkbutton { padding: 2px 0; outline: none; }\n"
    ".platinum checkbutton > check, .platinum checkbutton > radio { min-width: 10px; min-height: 10px;"
    "  margin-right: 7px; background-color: @pl_btn; background-image: none; border: 1px solid @pl_frame;"
    "  box-shadow: inset 1px 1px 0 @pl_hi, inset -1px -1px 0 @pl_lo; -gtk-icon-source: none; transition: none; }\n"
    ".platinum checkbutton > check { border-radius: 0; }\n"
    ".platinum checkbutton > radio { border-radius: 50%; }\n"
    ".platinum checkbutton > check:checked { background-image:"
    "  linear-gradient(45deg, transparent 43%, @pl_text 43%, @pl_text 57%, transparent 57%),"
    "  linear-gradient(135deg, transparent 43%, @pl_text 43%, @pl_text 57%, transparent 57%); }\n"
    ".platinum checkbutton > radio:checked { background-image:"
    "  radial-gradient(circle closest-side, @pl_text 0%, @pl_text 48%, transparent 56%); }\n"
    ".platinum checkbutton:disabled > check, .platinum checkbutton:disabled > radio { border-color: @pl_dim;"
    "  box-shadow: none; }\n"
    /* drop wells and sunken fields */
    ".platinum .well, .platinum .field, .platinum scrolledwindow.field { background-color: @pl_field;"
    "  border: 1px solid @pl_frame; box-shadow: -1px -1px 0 @pl_lo, 1px 1px 0 @pl_hi; }\n"
    ".platinum .well { padding: 12px 12px 10px 12px; }\n"
    ".platinum .well:drop(active) { box-shadow: inset 0 0 0 2px @pl_accent, -1px -1px 0 @pl_lo, 1px 1px 0 @pl_hi; }\n"
    ".platinum .well label { color: @pl_field_fg; }\n"
    ".platinum .well label.dim { color: @pl_field_dim; }\n"
    ".platinum .well label.note { color: @pl_note; }\n"
    ".platinum .field { padding: 2px 7px; min-height: 18px; }\n"
    ".platinum .field label { color: @pl_field_fg; }\n"
    /* progress bar */
    ".platinum progressbar > trough { min-height: 10px; background-color: @pl_trough; border: 1px solid @pl_frame;"
    "  border-radius: 0; box-shadow: inset 1px 1px 0 @pl_shadow, 1px 1px 0 @pl_hi, -1px -1px 0 @pl_lo; }\n"
    ".platinum progressbar > trough > progress { min-height: 10px; margin: 0; border-radius: 0; border: none;"
    "  background-image: linear-gradient(to bottom, mix(@pl_accent, white, 0.55), @pl_accent 45%,"
    "  mix(@pl_accent, black, 0.25)); }\n"
    /* details */
    ".platinum expander-widget > box > title { color: @pl_text; }\n"
    ".platinum textview, .platinum textview > text { background-color: @pl_field; color: @pl_field_fg; }\n"
    ".platinum textview { padding: 4px 6px; }\n";

static cairo_status_t png_collect(void *closure, const unsigned char *data, unsigned int length)
{
    g_byte_array_append(closure, data, length);
    return CAIRO_STATUS_SUCCESS;
}

/* One PNG, 12 points square, at the given pixel scale: the pop-up menu's double arrow (shape 0) or the
 * disclosure triangle, closed (1) or open (2). */
static char *shape_png_url(int shape, gboolean dark, int scale)
{
    cairo_surface_t *surf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 12 * scale, 12 * scale);
    cairo_t *cr = cairo_create(surf);
    GByteArray *png = g_byte_array_new();
    double c = dark ? 0xEE / 255.0 : 0.0;
    char *b64, *url;
    cairo_scale(cr, scale, scale);
    cairo_set_source_rgb(cr, c, c, c);
    if (shape == 0) {
        cairo_move_to(cr, 6, 0.5);
        cairo_line_to(cr, 10, 4.8);
        cairo_line_to(cr, 2, 4.8);
        cairo_close_path(cr);
        cairo_move_to(cr, 6, 11.5);
        cairo_line_to(cr, 10, 7.2);
        cairo_line_to(cr, 2, 7.2);
    } else if (shape == 1) {
        cairo_move_to(cr, 4.5, 2);
        cairo_line_to(cr, 9, 6);
        cairo_line_to(cr, 4.5, 10);
    } else {
        cairo_move_to(cr, 2, 4.5);
        cairo_line_to(cr, 10, 4.5);
        cairo_line_to(cr, 6, 9);
    }
    cairo_close_path(cr);
    cairo_fill(cr);
    cairo_destroy(cr);
    cairo_surface_write_to_png_stream(surf, png_collect, png);
    cairo_surface_destroy(surf);
    b64 = g_base64_encode(png->data, png->len);
    url = g_strconcat("url(\"data:image/png;base64,", b64, "\")", NULL);
    g_free(b64);
    g_byte_array_unref(png);
    return url;
}

/* A shape (see shape_png_url) as a CSS image. The program draws it itself, as PNG, in two sizes (ordinary and
 * high-resolution displays): an SVG picture needs the system's SVG loader, which a small Ubuntu
 * installation does not have, and the arrows were then missing. */
static char *shape_css_image(int shape, gboolean dark)
{
    char *one = shape_png_url(shape, dark, 1), *two = shape_png_url(shape, dark, 2);
    char *img = g_strconcat("-gtk-scaled(", one, ", ", two, ")", NULL);
    g_free(one);
    g_free(two);
    return img;
}

static void apply_look(App *a)
{
    /* Krungthep: a font Mac OS X ships; its Latin letters are Chicago's */
    static const char *const sys_fonts[] = {"Charcoal", "Virtue", "ChicagoFLF", "Chicago", "Krungthep", NULL};
    static const char *const small_fonts[] = {"Geneva", NULL};
    static const char *const mono_fonts[] = {"Monaco", NULL};
    const char *sys = first_family(sys_fonts), *small = first_family(small_fonts), *mono = first_family(mono_fonts);
    /* the dark scheme's four base colours: the GTK theme's on Linux (there it is the system's theme) */
    const char *bg = "@theme_bg_color", *fg = "@theme_fg_color", *base = "@theme_base_color",
               *text = "@theme_text_color", *selfg = "@theme_selected_fg_color";
    const char *test_font = g_getenv("GP_TEST_FONT"); /* testers: force the controls' font family */
    GString *css = g_string_new(NULL);
    char *rules, *url, **parts;

    trace("apply_look: dark=%d accent=%d font=%s", a->dark, a->have_accent, sys ? sys : "(system, bold)");
#if defined(__APPLE__) /* Mac OS X dark appearance: window, label and text-field colours */
    bg = "#323232"; fg = "#DFDFDF"; base = "#1E1E1E"; text = "#DFDFDF"; selfg = "#FFFFFF";
#elif defined(_WIN32) /* Windows dark mode: window, text and text-field colours */
    bg = "#202020"; fg = "#FFFFFF"; base = "#2D2D2D"; text = "#FFFFFF"; selfg = "#FFFFFF";
#endif
    if (test_font && test_font[0] && !strpbrk(test_font, "\"\\\n"))
        sys = test_font;

    if (!a->dark) { /* Platinum's own palette */
        g_string_append(css, "@define-color pl_face #DDDDDD;\n@define-color pl_btn #DDDDDD;\n"
                             "@define-color pl_hi #FFFFFF;\n@define-color pl_lo #AAAAAA;\n"
                             "@define-color pl_shadow #777777;\n@define-color pl_frame #000000;\n"
                             "@define-color pl_text #000000;\n@define-color pl_dim #8A8A8A;\n"
                             "@define-color pl_field #FFFFFF;\n@define-color pl_field_fg #000000;\n"
                             "@define-color pl_field_dim #777777;\n@define-color pl_note #AA0000;\n"
                             "@define-color pl_accent #6666CC;\n@define-color pl_accent_fg #FFFFFF;\n"
                             "@define-color pl_pressed #666666;\n@define-color pl_pressed_fg #FFFFFF;\n"
                             "@define-color pl_ring #BBBBBB;\n@define-color pl_trough #BBBBBB;\n");
    } else { /* the same shapes in the system's dark colours */
        g_string_append_printf(css,
                               "@define-color pl_bg %s;\n@define-color pl_fg %s;\n@define-color pl_base %s;\n"
                               "@define-color pl_basefg %s;\n@define-color pl_accent_fg %s;\n",
                               bg, fg, base, text, selfg);
        g_string_append(css, "@define-color pl_face @pl_bg;\n"
                             "@define-color pl_btn mix(@pl_bg, @pl_fg, 0.11);\n"
                             "@define-color pl_hi mix(@pl_bg, @pl_fg, 0.30);\n"
                             "@define-color pl_lo mix(@pl_bg, black, 0.45);\n"
                             "@define-color pl_shadow mix(@pl_bg, black, 0.70);\n"
                             "@define-color pl_frame black;\n"
                             "@define-color pl_text @pl_fg;\n"
                             "@define-color pl_dim mix(@pl_fg, @pl_bg, 0.55);\n"
                             "@define-color pl_field @pl_base;\n"
                             "@define-color pl_field_fg @pl_basefg;\n"
                             "@define-color pl_field_dim mix(@pl_basefg, @pl_base, 0.45);\n"
                             "@define-color pl_note #FF9A8A;\n"
                             "@define-color pl_pressed mix(@pl_bg, black, 0.55);\n"
                             "@define-color pl_pressed_fg @pl_fg;\n"
                             "@define-color pl_ring mix(@pl_bg, @pl_fg, 0.20);\n"
                             "@define-color pl_trough mix(@pl_bg, black, 0.35);\n");
        if (a->have_accent)
            g_string_append_printf(css, "@define-color pl_accent rgb(%d,%d,%d);\n", (int)(a->accent[0] * 255 + 0.5),
                                   (int)(a->accent[1] * 255 + 0.5), (int)(a->accent[2] * 255 + 0.5));
        else
            g_string_append(css, "@define-color pl_accent @theme_selected_bg_color;\n");
    }
    /* Apple's Charcoal cannot be shipped: use it (or a look-alike) when the system has one */
    if (sys)
        g_string_append_printf(css, ".platinum, .platinum popover { font-family: \"%s\"; font-size: 12px;"
                                    " font-weight: normal; }\n", sys);
    else
        g_string_append(css, ".platinum, .platinum popover { font-size: 12px; font-weight: bold; }\n");
    if (small)
        g_string_append_printf(css, ".platinum label.caption { font-family: \"%s\"; font-size: 11px; }\n", small);
    else { /* the system's own font, as the desktop sets it (Ubuntu: Ubuntu Sans); else plain sans-serif */
        char *name = NULL, *fam = NULL;
        g_object_get(gtk_settings_get_default(), "gtk-font-name", &name, NULL);
        if (name) {
            PangoFontDescription *d = pango_font_description_from_string(name);
            const char *f = pango_font_description_get_family(d);
            if (f && f[0] && !strpbrk(f, "\"\\\n"))
                fam = g_strdup(f);
            pango_font_description_free(d);
        }
        g_string_append_printf(css, ".platinum label.caption { font-family: %s%s%ssans-serif; font-size: 11px;"
                                    " font-weight: normal; }\n", fam ? "\"" : "", fam ? fam : "", fam ? "\", " : "");
        g_free(fam);
        g_free(name);
    }
    g_string_append_printf(css, ".platinum label.heading { font-size: 18px; }\n"
                                ".platinum textview { font-family: %s%s%smonospace; font-size: 10.5px;"
                                " font-weight: normal; }\n", mono ? "\"" : "", mono ? mono : "", mono ? "\", " : "");
    url = shape_css_image(0, a->dark);
    parts = g_strsplit(CSS_RULES, "%ARROWS%", -1);
    rules = g_strjoinv(url, parts);
    g_string_append(css, rules);
    if (!gdk_display_is_composited(gdk_display_get_default())) /* no transparency: a shadow would be a black bar */
        g_string_append(css, ".platinum popover > contents { box-shadow: none; margin: 0; }\n");
    g_strfreev(parts);
    g_free(rules);
    g_free(url);
#ifdef GP_NATIVE_SCHEME
    if (1) {
#else
    if (g_getenv("GP_TEST_OWN_TRIANGLE")) { /* testers: the same on Linux */
#endif
        /* the disclosure triangle of "Details": on Mac OS X and Windows GTK's own picture is an angle
         * bracket (seen 2026-12-19); on Linux the system's icon theme supplies a filled triangle */
        char *shut = shape_css_image(1, a->dark), *open = shape_css_image(2, a->dark);
        g_string_append_printf(css, ".platinum expander-widget > box > title > expander { -gtk-icon-source: %s;"
                                    " -gtk-icon-size: 12px; -gtk-icon-transform: none; }\n"
                                    ".platinum expander-widget > box > title > expander:checked {"
                                    " -gtk-icon-source: %s; }\n", shut, open);
        g_free(shut);
        g_free(open);
    }

    {   /* the system's own widgets (title bar, file dialogs) follow the same scheme. GTK 4.20 and later
         * have gtk-interface-color-scheme (2 = dark, 3 = light); before that, the older setting. */
        GtkSettings *gs = gtk_settings_get_default();
        if (g_object_class_find_property(G_OBJECT_GET_CLASS(gs), "gtk-interface-color-scheme"))
            g_object_set(gs, "gtk-interface-color-scheme", a->dark ? 2 : 3, NULL);
        else
            g_object_set(gs, "gtk-application-prefer-dark-theme", a->dark, NULL);
    }
    if (!a->css) {
        a->css = gtk_css_provider_new();
        gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(a->css),
                                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    }
#if GTK_CHECK_VERSION(4, 12, 0)
    gtk_css_provider_load_from_string(a->css, css->str);
#else
    gtk_css_provider_load_from_data(a->css, css->str, -1);
#endif
    g_string_free(css, TRUE);
    if (a->rom_icon) {
        gtk_widget_queue_draw(a->rom_icon);
        gtk_widget_queue_draw(a->src_icon);
    }
#ifdef GP_NATIVE_SCHEME
    native_titlebar(a);
#endif
}

#ifdef __APPLE__
/* Mac OS X keeps its appearance in the user defaults: AppleInterfaceStyle is "Dark" in dark mode;
 * AppleAccentColor is the accent's number (-1 graphite, 0 red ... 6 pink; absent = blue). The colours
 * are the dark-appearance values of Apple's system colours. */
static void native_scheme(gboolean *dark, double *accent, gboolean *have_accent)
{
    static const unsigned char rgb[8][3] = {{0x98, 0x98, 0x9D}, {0xFF, 0x45, 0x3A}, {0xFF, 0x9F, 0x0A},
                                            {0xFF, 0xD6, 0x0A}, {0x30, 0xD1, 0x58}, {0x0A, 0x84, 0xFF},
                                            {0xBF, 0x5A, 0xF2}, {0xFF, 0x37, 0x5F}};
    CFPropertyListRef v;
    int idx = 5, n = 0;
    CFPreferencesAppSynchronize(kCFPreferencesAnyApplication);
    CFPreferencesAppSynchronize(kCFPreferencesCurrentApplication);
    v = CFPreferencesCopyAppValue(CFSTR("AppleInterfaceStyle"), kCFPreferencesCurrentApplication);
    *dark = v && CFGetTypeID(v) == CFStringGetTypeID() &&
            CFStringCompare((CFStringRef)v, CFSTR("Dark"), kCFCompareCaseInsensitive) == kCFCompareEqualTo;
    if (v)
        CFRelease(v);
    v = CFPreferencesCopyAppValue(CFSTR("AppleAccentColor"), kCFPreferencesCurrentApplication);
    if (v && CFGetTypeID(v) == CFNumberGetTypeID() && CFNumberGetValue((CFNumberRef)v, kCFNumberIntType, &n) &&
        n >= -1 && n <= 6)
        idx = n + 1;
    if (v)
        CFRelease(v);
    accent[0] = rgb[idx][0] / 255.0;
    accent[1] = rgb[idx][1] / 255.0;
    accent[2] = rgb[idx][2] / 255.0;
    *have_accent = TRUE;
}

/* The system draws the title bar, the menus and the file dialogs; tell it which scheme the program
 * is in: [NSApp setAppearance:[NSAppearance appearanceNamed:...]], through the Objective-C runtime's
 * C interface. */
static void native_titlebar(App *a)
{
    Class app_class = objc_getClass("NSApplication"), ap_class = objc_getClass("NSAppearance");
    CFStringRef name = a->dark ? CFSTR("NSAppearanceNameDarkAqua") : CFSTR("NSAppearanceNameAqua");
    id app, ap;
    if (!app_class || !ap_class)
        return;
    app = ((id (*)(Class, SEL))objc_msgSend)(app_class, sel_registerName("sharedApplication"));
    ap = ((id (*)(Class, SEL, CFStringRef))objc_msgSend)(ap_class, sel_registerName("appearanceNamed:"), name);
    if (app && ap)
        ((void (*)(id, SEL, id))objc_msgSend)(app, sel_registerName("setAppearance:"), ap);
}

/* Seen on GitHub's Mac OS X machines (2026-12-19): the window's inside stayed black until something
 * asked for a new drawing. Ask once, shortly after the window is shown. */
static gboolean draw_again(gpointer ud)
{
    App *a = ud;
    trace("draw_again");
    if (a->win) {
        gtk_widget_queue_resize(a->root);
        gtk_widget_queue_draw(a->win);
    }
    return G_SOURCE_REMOVE;
}
#endif

#ifdef _WIN32
/* Windows keeps both in the registry: AppsUseLightTheme = 0 in dark mode; AccentColor = 0xAABBGGRR. */
static void native_scheme(gboolean *dark, double *accent, gboolean *have_accent)
{
    DWORD v = 1, n = sizeof v;
    *dark = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                         L"AppsUseLightTheme", RRF_RT_REG_DWORD, NULL, &v, &n) == ERROR_SUCCESS && v == 0;
    n = sizeof v;
    *have_accent = FALSE;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\DWM", L"AccentColor", RRF_RT_REG_DWORD, NULL,
                     &v, &n) == ERROR_SUCCESS) {
        accent[0] = (v & 0xFF) / 255.0;
        accent[1] = ((v >> 8) & 0xFF) / 255.0;
        accent[2] = ((v >> 16) & 0xFF) / 255.0;
        *have_accent = TRUE;
    }
}

/* The system draws the title bar; tell it which scheme the window is in (attribute 20 =
 * DWMWA_USE_IMMERSIVE_DARK_MODE), and have the frame drawn again. */
static void native_titlebar(App *a)
{
    GdkSurface *sf = a->win ? gtk_native_get_surface(GTK_NATIVE(a->win)) : NULL;
    if (sf) {
        HWND h = gdk_win32_surface_get_handle(sf);
        BOOL on = a->dark ? TRUE : FALSE;
        DwmSetWindowAttribute(h, 20, &on, sizeof on);
        SetWindowPos(h, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
}
#endif

#ifndef GP_NATIVE_SCHEME
/* The system's light/dark preference and accent colour, from the desktop portal. */
static gboolean portal_read(App *a, const char *key, GVariant **out)
{
    GVariant *r, *v;
    if (!a->bus)
        return FALSE;
    r = g_dbus_connection_call_sync(a->bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                                    "org.freedesktop.portal.Settings", "Read",
                                    g_variant_new("(ss)", "org.freedesktop.appearance", key), G_VARIANT_TYPE("(v)"),
                                    G_DBUS_CALL_FLAGS_NONE, 700, NULL, NULL);
    if (!r)
        return FALSE;
    g_variant_get(r, "(v)", &v);
    g_variant_unref(r);
    while (g_variant_is_of_type(v, G_VARIANT_TYPE_VARIANT)) {
        GVariant *in = g_variant_get_variant(v);
        g_variant_unref(v);
        v = in;
    }
    *out = v;
    return TRUE;
}

static void read_system_scheme(App *a)
{
    GVariant *v;
    if (!a->scheme_forced) {
        if (portal_read(a, "color-scheme", &v)) {
            if (g_variant_is_of_type(v, G_VARIANT_TYPE_UINT32))
                a->dark = g_variant_get_uint32(v) == 1;
            g_variant_unref(v);
        } else { /* no portal: the GTK theme's own setting */
            char *theme = NULL;
            gboolean prefer = FALSE;
            g_object_get(gtk_settings_get_default(), "gtk-theme-name", &theme, "gtk-application-prefer-dark-theme",
                         &prefer, NULL);
            a->dark = prefer || (theme && g_str_has_suffix(theme, "-dark"));
            g_free(theme);
        }
    }
    a->have_accent = FALSE;
    if (portal_read(a, "accent-color", &v)) {
        if (g_variant_is_of_type(v, G_VARIANT_TYPE("(ddd)"))) {
            g_variant_get(v, "(ddd)", &a->accent[0], &a->accent[1], &a->accent[2]);
            a->have_accent = a->accent[0] >= 0 && a->accent[0] <= 1 && a->accent[1] >= 0 && a->accent[1] <= 1 &&
                             a->accent[2] >= 0 && a->accent[2] <= 1;
        }
        g_variant_unref(v);
    }
}

static void on_portal_setting(GDBusConnection *c, const char *sender, const char *path, const char *iface,
                              const char *sig, GVariant *params, gpointer ud)
{
    App *a = ud;
    const char *ns = NULL;
    g_variant_get_child(params, 0, "&s", &ns);
    if (g_strcmp0(ns, "org.freedesktop.appearance") != 0)
        return;
    read_system_scheme(a);
    apply_look(a);
}
#else /* GP_NATIVE_SCHEME */
static void read_system_scheme(App *a)
{
    gboolean dark = FALSE;
    a->have_accent = FALSE;
    native_scheme(&dark, a->accent, &a->have_accent);
    if (!a->scheme_forced)
        a->dark = dark;
}

/* These systems send no portal signal: look every two seconds, and follow a change. */
static gboolean poll_system_scheme(gpointer ud)
{
    App *a = ud;
    gboolean was_dark = a->dark, had = a->have_accent;
    double was[3] = {a->accent[0], a->accent[1], a->accent[2]};
    read_system_scheme(a);
    trace("poll: dark %d -> %d", was_dark, a->dark);
    if (was_dark != a->dark || had != a->have_accent || was[0] != a->accent[0] || was[1] != a->accent[1] ||
        was[2] != a->accent[2])
        apply_look(a);
    return G_SOURCE_CONTINUE;
}
#endif

/* ---------------------------------------------------------------------------- small UI helpers */
static char *shown_path(const char *p)
{
    char out[4096];
    gp_redact(p ? p : "", out, sizeof out);
    return g_strdup(out);
}

static GtkWidget *label_new(const char *text, const char *cls, float xalign)
{
    GtkWidget *l = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(l), xalign);
    if (cls)
        gtk_widget_add_css_class(l, cls);
    return l;
}

static GtkWidget *button_new(const char *text, GCallback cb, gpointer ud)
{
    GtkWidget *b = gtk_button_new_with_label(text);
    gtk_widget_add_css_class(b, "pl");
    gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    if (cb)
        g_signal_connect(b, "clicked", cb, ud);
    return b;
}

/* An etched group box whose title sits on its top line. */
static GtkWidget *group_new(const char *title, GtkWidget *child)
{
    GtkWidget *ov = gtk_overlay_new(), *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0),
              *t = label_new(title, "group-title", 0);
    gtk_widget_add_css_class(box, "group");
    gtk_box_append(GTK_BOX(box), child);
    gtk_overlay_set_child(GTK_OVERLAY(ov), box);
    gtk_widget_set_halign(t, GTK_ALIGN_START);
    gtk_widget_set_valign(t, GTK_ALIGN_START);
    gtk_overlay_add_overlay(GTK_OVERLAY(ov), t);
    return ov;
}

static void rect(cairo_t *cr, double x, double y, double w, double h, double r, double g, double b)
{
    cairo_set_source_rgb(cr, r, g, b);
    cairo_rectangle(cr, x, y, w, h);
    cairo_fill(cr);
}

/* 32 x 32 icons in the style of the period, drawn on the pixel grid. */
static void draw_icon(GtkDrawingArea *area, cairo_t *cr, int w, int h, gpointer ud)
{
    gboolean folder = GPOINTER_TO_INT(ud);
    int i;
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_NONE);
    cairo_scale(cr, w / 32.0, h / 32.0);
    if (folder) {
        rect(cr, 4, 6, 10, 3, 0, 0, 0);          /* tab */
        rect(cr, 5, 7, 8, 2, 0.80, 0.80, 1.0);
        rect(cr, 2, 8, 28, 19, 0, 0, 0);         /* body */
        rect(cr, 3, 9, 26, 17, 0.80, 0.80, 1.0);
        rect(cr, 3, 9, 26, 1, 1, 1, 1);          /* highlight */
        rect(cr, 3, 9, 1, 17, 1, 1, 1);
        rect(cr, 28, 10, 1, 16, 0.60, 0.60, 0.80); /* shade */
        rect(cr, 4, 25, 25, 1, 0.60, 0.60, 0.80);
        rect(cr, 4, 27, 27, 1, 0.45, 0.45, 0.45);  /* drop shadow */
        rect(cr, 30, 10, 1, 18, 0.45, 0.45, 0.45);
    } else {
        for (i = 0; i < 7; i++) {                /* pins */
            rect(cr, 3, 6 + i * 3, 4, 2, 0, 0, 0);
            rect(cr, 4, 6 + i * 3, 2, 1, 0.80, 0.80, 0.80);
            rect(cr, 25, 6 + i * 3, 4, 2, 0, 0, 0);
            rect(cr, 26, 6 + i * 3, 2, 1, 0.80, 0.80, 0.80);
        }
        rect(cr, 7, 3, 18, 26, 0, 0, 0);         /* package */
        rect(cr, 8, 4, 16, 24, 0.33, 0.33, 0.33);
        rect(cr, 8, 4, 16, 1, 0.55, 0.55, 0.55);
        rect(cr, 8, 4, 1, 24, 0.55, 0.55, 0.55);
        rect(cr, 14, 4, 4, 2, 0, 0, 0);          /* notch */
        rect(cr, 10, 11, 12, 10, 0.87, 0.87, 0.87); /* label */
        rect(cr, 11, 13, 10, 1, 0.40, 0.40, 0.80);
        rect(cr, 11, 16, 10, 1, 0.33, 0.33, 0.33);
        rect(cr, 11, 18, 7, 1, 0.33, 0.33, 0.33);
    }
}

static GtkWidget *icon_new(gboolean folder)
{
    GtkWidget *d = gtk_drawing_area_new();
    gtk_drawing_area_set_content_width(GTK_DRAWING_AREA(d), 32);
    gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(d), 32);
    gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(d), draw_icon, GINT_TO_POINTER(folder), NULL);
    gtk_widget_set_halign(d, GTK_ALIGN_CENTER);
    return d;
}

static void set_status(App *a, const char *text, gboolean problem)
{
    gtk_label_set_text(GTK_LABEL(a->status), text);
    if (problem)
        gtk_widget_add_css_class(a->status, "note");
    else
        gtk_widget_remove_css_class(a->status, "note");
}

static void log_append(App *a, const char *line)
{
    GtkTextIter end;
    GtkTextMark *m;
    gtk_text_buffer_get_end_iter(a->log, &end);
    gtk_text_buffer_insert(a->log, &end, line, -1);
    gtk_text_buffer_insert(a->log, &end, "\n", 1);
    m = gtk_text_buffer_get_insert(a->log);
    gtk_text_buffer_place_cursor(a->log, &end);
    gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(a->log_view), m);
}

/* ------------------------------------------------------------------------------- state -> view */
static const gp_machine *current_machine(App *a)
{
    size_t n;
    const gp_machine *m = gp_machines(&n);
    guint sel = gtk_drop_down_get_selected(GTK_DROP_DOWN(a->machine_dd));
    return &m[sel < n ? sel : 0];
}

static int current_ram(App *a)
{
    guint sel = gtk_drop_down_get_selected(GTK_DROP_DOWN(a->ram_dd));
    return a->ram_count ? a->ram_values[sel < a->ram_count ? sel : 0] : 0;
}

static gp_target current_target(App *a)
{
    return gtk_check_button_get_active(GTK_CHECK_BUTTON(a->real_radio)) ? GP_TARGET_BLUESCSI : GP_TARGET_EMULATOR;
}

static const char *files_root(App *a) { return a->dev_files ? a->dev_files : a->have_snap ? a->snap.snapshot : NULL; }

static void refresh(App *a)
{
    const gp_machine *m = current_machine(a);
    gp_target tgt = current_target(a);
    gboolean pdm = m->family == GP_FAMILY_PDM, ready;
    char name[64], *t, *p;
    const char *need = NULL;

    /* the two wells */
    if (a->have_rom) {
        t = g_strdup_printf("%s\nChecksum %08lX", a->rom.name ? a->rom.name : "A ROM this program does not know",
                            a->rom.checksum);
        gtk_label_set_text(GTK_LABEL(a->rom_status), t);
        g_free(t);
        if (a->rom.name && !gp_rom_fits(&a->rom, m)) {
            gtk_label_set_text(GTK_LABEL(a->rom_status), "This ROM belongs to another machine\nthan the one chosen below.");
            gtk_widget_add_css_class(a->rom_status, "note");
        } else {
            gtk_widget_remove_css_class(a->rom_status, "note");
        }
        gtk_widget_remove_css_class(a->rom_status, "dim");
    } else {
        gtk_label_set_text(GTK_LABEL(a->rom_status), "Drop your ROM file here.\nIt picks the machine for you.");
        gtk_widget_add_css_class(a->rom_status, "dim");
        gtk_widget_remove_css_class(a->rom_status, "note");
    }
    if (a->have_src) {
        char *base = g_path_get_basename(a->src_path);
        t = g_strdup_printf("%s\n%s", base, a->src.kind == 1 ? "The original archive" : "The unpacked release");
        gtk_label_set_text(GTK_LABEL(a->src_status), t);
        gtk_widget_remove_css_class(a->src_status, "dim");
        g_free(t);
        g_free(base);
    } else {
        gtk_label_set_text(GTK_LABEL(a->src_status), "Drop the D11E4 folder here,\nor \xE2\x80\x9C" "Copland D11E4.sit\xE2\x80\x9D.");
        gtk_widget_add_css_class(a->src_status, "dim");
    }

    /* the machine */
    gtk_widget_set_visible(a->scsi_label, tgt == GP_TARGET_BLUESCSI);
    gtk_widget_set_visible(a->scsi_dd, tgt == GP_TARGET_BLUESCSI);
    gtk_widget_set_visible(a->sys7_label, pdm);
    gtk_widget_set_visible(a->sys7_box, pdm);
    gtk_widget_set_visible(a->sys7_note, pdm);
    p = a->sys7_path ? shown_path(a->sys7_path) : g_strdup("Not chosen yet");
    gtk_label_set_text(GTK_LABEL(a->sys7_field), p);
    g_free(p);
    gp_output_name(m, tgt, (int)gtk_drop_down_get_selected(GTK_DROP_DOWN(a->scsi_dd)), name, sizeof name);
    if (tgt == GP_TARGET_BLUESCSI)
        t = g_strdup_printf("You get \xE2\x80\x9C%s\xE2\x80\x9D, a disk for the BlueSCSI\xE2\x80\x99s SD card. "
                            "Real hardware has not been verified yet.", name);
    else
        t = g_strdup_printf("You get \xE2\x80\x9C%s\xE2\x80\x9D, a standard disk image for the emulator.", name);
    gtk_label_set_text(GTK_LABEL(a->outcome), t);
    g_free(t);

    /* the patch files */
    if (a->dev_files) {
        gtk_label_set_text(GTK_LABEL(a->files_status), "Developer setting: patch files come from a local checkout.");
    } else if (a->have_snap) {
        char day[16];
        gp_snapshot_local_day(&a->snap, day, sizeof day);
        t = g_strdup_printf("Version %.7s of %s, fetched %s.\nDocumentation: %d files.",
                            a->snap.commit, day, a->snap.fetched, a->snap.doc_files);
        gtk_label_set_text(GTK_LABEL(a->files_status), t);
        g_free(t);
    } else {
        gtk_label_set_text(GTK_LABEL(a->files_status),
                           "Not on this computer yet.\nThe program connects to GitHub only when you press the button.");
    }
    gtk_button_set_label(GTK_BUTTON(a->fetch_btn), a->fetching ? "Stop" : a->have_snap ? "Check GitHub for Newer Files"
                                                                                         : "Get Patch Files from GitHub");
    gtk_widget_set_sensitive(a->fetch_btn, a->fetching || (!a->busy && !a->dev_files));
    gtk_widget_set_sensitive(a->docs_check, a->have_snap && !a->dev_files);

    p = shown_path(a->out_dir);
    gtk_label_set_text(GTK_LABEL(a->out_field), p);
    g_free(p);

    if (!a->have_src)
        need = "Drop your Copland D11E4 folder to begin.";
    else if (pdm && !a->sys7_path)
        need = "This machine needs your System 7.5 disk image.";
    else if (!files_root(a))
        need = "Get the patch files from GitHub.";
    ready = !need && !a->busy;
    gtk_widget_set_sensitive(a->build_btn, ready);
    if (!a->busy && need && !gtk_widget_has_css_class(a->status, "note"))
        set_status(a, need, FALSE);
    else if (!a->busy && !need && !gtk_label_get_text(GTK_LABEL(a->status))[0])
        set_status(a, "Ready to build.", FALSE); /* otherwise the last result stays */
}

static void fill_ram(App *a, int want)
{
    const gp_machine *m = current_machine(a);
    const char *strs[17];
    char buf[16][24];
    guint sel = 0;
    size_t i;
    if (!want)
        want = m->family == GP_FAMILY_PDM ? 136 : 128;
    a->ram_count = gp_machine_ram_choices(m, a->ram_values, 16);
    for (i = 0; i < a->ram_count; i++) {
        g_snprintf(buf[i], sizeof buf[i], "%d MB", a->ram_values[i]);
        strs[i] = buf[i];
        if (a->ram_values[i] <= want)
            sel = (guint)i;
    }
    strs[i] = NULL;
    a->updating = TRUE;
    gtk_drop_down_set_model(GTK_DROP_DOWN(a->ram_dd), G_LIST_MODEL(gtk_string_list_new(strs)));
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->ram_dd), sel);
    a->updating = FALSE;
}

static void select_machine(App *a, const gp_machine *m)
{
    size_t n;
    const gp_machine *all = gp_machines(&n);
    gtk_drop_down_set_selected(GTK_DROP_DOWN(a->machine_dd), (guint)(m - all));
}

static void on_machine_changed(GObject *o, GParamSpec *ps, gpointer ud)
{
    App *a = ud;
    const gp_machine *m;
    int prev, v[16];
    size_t n, i;
    if (a->updating)
        return;
    /* keep the memory size when the new machine takes it too; else its usual size */
    prev = current_ram(a);
    m = current_machine(a);
    n = gp_machine_ram_choices(m, v, 16);
    for (i = 0; i < n && v[i] != prev; i++)
        ;
    fill_ram(a, i < n ? prev : 0);
    refresh(a);
}

static void on_choice_changed(GObject *o, GParamSpec *ps, gpointer ud)
{
    App *a = ud;
    if (!a->updating)
        refresh(a);
}

static void on_radio_toggled(GtkCheckButton *b, gpointer ud) { refresh(ud); }

/* ------------------------------------------------------------------ files: drop, browse, sort */
/* Whatever is dropped or chosen goes where it belongs: a 4 MB ROM, the D11E4 folder or archive,
 * or a System 7.5 disk image. */
static void take_path(App *a, const char *path)
{
    gp_rom_info rom;
    gp_source src;
    char why[256], *msg;
    if (a->busy)
        return;
    if (g_file_test(path, G_FILE_TEST_IS_DIR) || g_str_has_suffix(path, ".sit") || g_str_has_suffix(path, ".SIT")) {
        if (gp_resolve_source(path, &src, why, sizeof why) != 0) {
            set_status(a, why, TRUE);
            return;
        }
        g_free(a->src_path);
        a->src_path = g_strdup(src.path);
        a->src = src;
        a->have_src = TRUE;
        set_status(a, "", FALSE);
    } else if (gp_identify_rom(path, &rom, why, sizeof why) == 0) {
        g_free(a->rom_path);
        a->rom_path = g_strdup(path);
        a->rom = rom;
        a->have_rom = TRUE;
        set_status(a, "", FALSE);
        if (rom.machine && !gp_rom_fits(&rom, current_machine(a)))
            select_machine(a, rom.machine);
    } else if (gp_check_system7_image(path, why, sizeof why) == 0) {
        g_free(a->sys7_path);
        a->sys7_path = g_strdup(path);
        set_status(a, "", FALSE);
    } else {
        char *base = g_path_get_basename(path);
        msg = g_strdup_printf("\xE2\x80\x9C%s\xE2\x80\x9D is not a ROM file, the D11E4 release or a System 7.5 disk.", base);
        set_status(a, msg, TRUE);
        g_free(msg);
        g_free(base);
        return;
    }
    refresh(a);
}

static gboolean on_drop(GtkDropTarget *t, const GValue *value, double x, double y, gpointer ud)
{
    GSList *files, *l;
    if (!G_VALUE_HOLDS(value, GDK_TYPE_FILE_LIST))
        return FALSE;
    files = gdk_file_list_get_files(g_value_get_boxed(value));
    for (l = files; l; l = l->next) {
        char *p = g_file_get_path(l->data);
        if (p)
            take_path(ud, p);
        g_free(p);
    }
    g_slist_free(files);
    return TRUE;
}

static void on_file_chosen(GObject *src, GAsyncResult *res, gpointer ud)
{
    GFile *f = gtk_file_dialog_open_finish(GTK_FILE_DIALOG(src), res, NULL);
    if (f) {
        char *p = g_file_get_path(f);
        if (p)
            take_path(ud, p);
        g_free(p);
        g_object_unref(f);
    }
}

static void on_folder_chosen(GObject *src, GAsyncResult *res, gpointer ud)
{
    GFile *f = gtk_file_dialog_select_folder_finish(GTK_FILE_DIALOG(src), res, NULL);
    if (f) {
        char *p = g_file_get_path(f);
        if (p)
            take_path(ud, p);
        g_free(p);
        g_object_unref(f);
    }
}

static void browse(App *a, const char *title, gboolean folder)
{
    GtkFileDialog *d = gtk_file_dialog_new();
    gtk_file_dialog_set_title(d, title);
    gtk_file_dialog_set_modal(d, TRUE);
    if (folder)
        gtk_file_dialog_select_folder(d, GTK_WINDOW(a->win), NULL, on_folder_chosen, a);
    else
        gtk_file_dialog_open(d, GTK_WINDOW(a->win), NULL, on_file_chosen, a);
    g_object_unref(d);
}

static void on_choose_rom(GtkButton *b, gpointer ud) { browse(ud, "Choose your Macintosh ROM file", FALSE); }
static void on_choose_src_folder(GtkButton *b, gpointer ud) { browse(ud, "Choose the Copland D11E4 folder", TRUE); }
static void on_choose_src_file(GtkButton *b, gpointer ud) { browse(ud, "Choose \"Copland D11E4.sit\"", FALSE); }
static void on_choose_sys7(GtkButton *b, gpointer ud) { browse(ud, "Choose your System 7.5 hard-disk image", FALSE); }

static void on_out_chosen(GObject *src, GAsyncResult *res, gpointer ud)
{
    App *a = ud;
    GFile *f = gtk_file_dialog_select_folder_finish(GTK_FILE_DIALOG(src), res, NULL);
    if (f) {
        char *p = g_file_get_path(f);
        if (p) {
            g_free(a->out_dir);
            a->out_dir = p;
            refresh(a);
        }
        g_object_unref(f);
    }
}

static void on_choose_out(GtkButton *b, gpointer ud)
{
    App *a = ud;
    GtkFileDialog *d = gtk_file_dialog_new();
    gtk_file_dialog_set_title(d, "Choose where to save the disk image");
    gtk_file_dialog_set_modal(d, TRUE);
    gtk_file_dialog_select_folder(d, GTK_WINDOW(a->win), NULL, on_out_chosen, a);
    g_object_unref(d);
}

/* ------------------------------------------------------------------- work on a second thread */
typedef struct {
    App *a;
    char *line;
    double fraction;
    gboolean has_fraction;
} Post;

static gboolean post_idle(gpointer p)
{
    Post *m = p;
    App *a = m->a;
    if (m->line) {
        int step, of;
        log_append(a, m->line);
        if (sscanf(m->line, "[%d/%d]", &step, &of) == 2 && of > 0) {
            gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(a->progress), (step - 1) / (double)of);
            set_status(a, strchr(m->line, ']') + 2, FALSE);
        } else if (g_str_has_prefix(m->line, "ERROR: ")) {
            set_status(a, m->line + 7, TRUE);
            gtk_expander_set_expanded(GTK_EXPANDER(a->expander), TRUE);
        }
    }
    if (m->has_fraction) {
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(a->progress), m->fraction);
        if (a->fetching && m->fraction > 0.04 && m->fraction < 1.0)
            set_status(a, "Getting the patch files and the documentation from GitHub\xE2\x80\xA6", FALSE);
    }
    g_free(m->line);
    g_free(m);
    return G_SOURCE_REMOVE;
}

static void post_line(void *ud, const char *line)
{
    Post *m = g_new0(Post, 1);
    m->a = ud;
    m->line = g_strdup(line);
    g_idle_add(post_idle, m);
}

static void post_progress(void *ud, double f, const char *what)
{
    Post *m = g_new0(Post, 1);
    m->a = ud;
    m->fraction = f;
    m->has_fraction = TRUE;
    g_idle_add(post_idle, m);
}

typedef struct {
    App *a;
    gp_snapshot snap;
    int rc;
} FetchJob;

static gboolean fetch_done(gpointer p)
{
    FetchJob *j = p;
    App *a = j->a;
    a->busy = a->fetching = FALSE;
    g_clear_object(&a->cancel);
    gtk_widget_set_visible(a->progress, FALSE);
    if (j->rc == 0) {
        a->snap = j->snap;
        a->have_snap = TRUE;
        set_status(a, j->snap.downloaded ? "The patch files and the documentation are up to date."
                                         : "Nothing newer on GitHub: the files are up to date.", FALSE);
    } else if (!g_str_has_suffix(gtk_label_get_text(GTK_LABEL(a->status)), ".") ||
               !gtk_widget_has_css_class(a->status, "note")) {
        set_status(a, "The download did not finish. The files from before are untouched.", TRUE);
    }
    g_free(j);
    refresh(a);
    return G_SOURCE_REMOVE;
}

static gpointer fetch_thread(gpointer p)
{
    FetchJob *j = p;
    j->rc = gp_fetch(j->a->cache_dir, post_line, post_progress, j->a, j->a->cancel, &j->snap);
    g_idle_add(fetch_done, j);
    return NULL;
}

/* The one place this program goes on line: the user pressed the button. */
static void on_fetch(GtkButton *b, gpointer ud)
{
    App *a = ud;
    FetchJob *j;
    if (a->fetching) {
        g_cancellable_cancel(a->cancel);
        return;
    }
    if (a->busy)
        return;
    a->busy = a->fetching = TRUE;
    a->cancel = g_cancellable_new();
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(a->progress), 0);
    gtk_widget_set_visible(a->progress, TRUE);
    set_status(a, "Connecting to GitHub\xE2\x80\xA6", FALSE);
    j = g_new0(FetchJob, 1);
    j->a = a;
    g_thread_unref(g_thread_new("gp-fetch", fetch_thread, j));
    refresh(a);
}

typedef struct {
    App *a;
    gp_options o;
    char *source, *out, *files, *commit, *docs, *rom, *sys7, name[64];
    int rc;
} BuildJob;

static gboolean build_done(gpointer p)
{
    BuildJob *j = p;
    App *a = j->a;
    a->busy = FALSE;
    gtk_widget_set_visible(a->progress, FALSE);
    if (j->rc == 0) {
        char *t = g_strdup_printf("Done. \xE2\x80\x9C%s\xE2\x80\x9D is in the folder you chose.", j->name);
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(a->progress), 1.0);
        set_status(a, t, FALSE);
        g_free(t);
    }
    g_free(j->source);
    g_free(j->out);
    g_free(j->files);
    g_free(j->commit);
    g_free(j->docs);
    g_free(j->rom);
    g_free(j->sys7);
    g_free(j);
    refresh(a);
    return G_SOURCE_REMOVE;
}

static gpointer build_thread(gpointer p)
{
    BuildJob *j = p;
    j->rc = gp_build(&j->o, post_line, j->a);
    g_idle_add(build_done, j);
    return NULL;
}

static void start_build(App *a, gboolean overwrite)
{
    BuildJob *j = g_new0(BuildJob, 1);
    j->a = a;
    j->source = g_strdup(a->src_path);
    j->out = g_strdup(a->out_dir);
    j->files = g_strdup(files_root(a));
    j->commit = a->dev_files ? NULL : g_strdup(a->snap.commit);
    j->docs = !a->dev_files && a->have_snap && gtk_check_button_get_active(GTK_CHECK_BUTTON(a->docs_check))
                  ? g_strdup(a->snap.docs_zip) : NULL;
    j->rom = g_strdup(a->rom_path);
    j->sys7 = g_strdup(a->sys7_path);
    j->o.source_path = j->source;
    j->o.out_dir = j->out;
    j->o.files_root = j->files;
    j->o.files_commit = j->commit;
    j->o.docs_zip = j->docs;
    j->o.machine = current_machine(a);
    j->o.ram_mb = current_ram(a);
    j->o.target = current_target(a);
    j->o.scsi_id = (int)gtk_drop_down_get_selected(GTK_DROP_DOWN(a->scsi_dd));
    j->o.rom_path = j->rom;
    j->o.system7_image = j->o.machine->family == GP_FAMILY_PDM ? j->sys7 : NULL;
    j->o.overwrite = overwrite;
    gp_output_name(j->o.machine, j->o.target, j->o.scsi_id, j->name, sizeof j->name);
    a->busy = TRUE;
    gtk_text_buffer_set_text(a->log, "", 0);
    gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(a->progress), 0);
    gtk_widget_set_visible(a->progress, TRUE);
    set_status(a, "Starting\xE2\x80\xA6", FALSE);
    g_thread_unref(g_thread_new("gp-build", build_thread, j));
    refresh(a);
}

static void on_replace_answer(GObject *src, GAsyncResult *res, gpointer ud)
{
    if (gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(src), res, NULL) == 1)
        start_build(ud, TRUE);
}

static void on_build(GtkButton *b, gpointer ud)
{
    App *a = ud;
    char name[64], *full;
    if (a->busy)
        return;
    gp_output_name(current_machine(a), current_target(a), (int)gtk_drop_down_get_selected(GTK_DROP_DOWN(a->scsi_dd)),
                   name, sizeof name);
    full = g_build_filename(a->out_dir, name, NULL);
    if (g_file_test(full, G_FILE_TEST_EXISTS)) {
        static const char *const buttons[] = {"Cancel", "Replace", NULL};
        GtkAlertDialog *d = gtk_alert_dialog_new("Replace \xE2\x80\x9C%s\xE2\x80\x9D?", name);
        gtk_alert_dialog_set_detail(d, "A disk image with this name is already in the folder you chose.");
        gtk_alert_dialog_set_buttons(d, buttons);
        gtk_alert_dialog_set_cancel_button(d, 0);
        gtk_alert_dialog_set_default_button(d, 0);
        gtk_alert_dialog_choose(d, GTK_WINDOW(a->win), NULL, on_replace_answer, a);
        g_object_unref(d);
    } else {
        start_build(a, FALSE);
    }
    g_free(full);
}

static void on_quit(GtkButton *b, gpointer ud) { gtk_window_close(GTK_WINDOW(((App *)ud)->win)); }

/* --------------------------------------------------------------------------------- the window */
static GtkWidget *well_new(App *a, gboolean folder, const char *title, GtkWidget **status, GtkWidget **icon,
                           GtkWidget *buttons)
{
    GtkWidget *w = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4), *t = label_new(title, NULL, 0.5f);
    GtkDropTarget *dt = gtk_drop_target_new(GDK_TYPE_FILE_LIST, GDK_ACTION_COPY);
    gtk_widget_add_css_class(w, "well");
    gtk_widget_set_hexpand(w, TRUE);
    *icon = icon_new(folder);
    *status = label_new("", "caption", 0.5f);
    gtk_label_set_justify(GTK_LABEL(*status), GTK_JUSTIFY_CENTER);
    gtk_label_set_lines(GTK_LABEL(*status), 2);
    gtk_label_set_ellipsize(GTK_LABEL(*status), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_max_width_chars(GTK_LABEL(*status), 40);
    gtk_widget_set_size_request(*status, 250, 30);
    gtk_widget_set_halign(buttons, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(buttons, 4);
    gtk_box_append(GTK_BOX(w), *icon);
    gtk_box_append(GTK_BOX(w), t);
    gtk_box_append(GTK_BOX(w), *status);
    gtk_box_append(GTK_BOX(w), buttons);
    g_signal_connect(dt, "drop", G_CALLBACK(on_drop), a);
    gtk_widget_add_controller(w, GTK_EVENT_CONTROLLER(dt));
    return w;
}

static GtkWidget *field_new(GtkWidget **label)
{
    GtkWidget *f = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    *label = label_new("", "caption", 0);
    gtk_label_set_ellipsize(GTK_LABEL(*label), PANGO_ELLIPSIZE_MIDDLE);
    gtk_label_set_max_width_chars(GTK_LABEL(*label), 36);
    gtk_widget_set_hexpand(*label, TRUE);
    gtk_widget_add_css_class(f, "field");
    gtk_widget_set_hexpand(f, TRUE);
    gtk_widget_set_valign(f, GTK_ALIGN_CENTER);
    gtk_box_append(GTK_BOX(f), *label);
    return f;
}

static void build_window(App *a)
{
    size_t n, i;
    const gp_machine *m = gp_machines(&n);
    const char **names = g_new0(const char *, n + 1);
    static const char *const ids[] = {"0", "1", "2", "3", "4", "5", "6", NULL};
    GtkWidget *root, *head, *wells, *b1, *b2, *grid, *radios, *files, *frow, *orow, *bottom, *sw, *lbl, *btns;
    GtkDropTarget *dt;
    int r = 0;

    a->win = gtk_application_window_new(a->gapp);
    gtk_window_set_title(GTK_WINDOW(a->win), "Golden Patcher");
    gtk_window_set_resizable(GTK_WINDOW(a->win), FALSE);
    /* The frame is the system's: no title bar of our own. Testers on a display with no window
     * manager (screenshots on Xvfb) can ask for GTK's standard one, the one GNOME shows. */
    if (g_getenv("GP_TEST_TITLEBAR")) {
        GtkWidget *bar = gtk_header_bar_new();
        gtk_widget_add_css_class(bar, "default-decoration"); /* the class GTK gives its own title bar */
        gtk_window_set_titlebar(GTK_WINDOW(a->win), bar);
    }

    root = a->root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
    gtk_widget_add_css_class(root, "platinum");
    gtk_widget_set_margin_top(root, 0);
    gtk_window_set_child(GTK_WINDOW(a->win), root);
    /* a drop anywhere in the window counts */
    dt = gtk_drop_target_new(GDK_TYPE_FILE_LIST, GDK_ACTION_COPY);
    g_signal_connect(dt, "drop", G_CALLBACK(on_drop), a);
    gtk_widget_add_controller(root, GTK_EVENT_CONTROLLER(dt));

    head = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_set_margin_top(head, 14);
    gtk_widget_set_margin_start(head, 18);
    gtk_widget_set_margin_end(head, 18);
    gtk_box_append(GTK_BOX(head), label_new("Golden Patcher", "heading", 0));
    gtk_box_append(GTK_BOX(head), label_new("Makes a Copland start-up disk for your Macintosh from your own copy "
                                            "of the D11E4 release.", "caption", 0));
    gtk_box_append(GTK_BOX(root), head);

    /* 1. your files */
    wells = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    gtk_box_set_homogeneous(GTK_BOX(wells), TRUE);
    b1 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(b1), button_new("Choose File\xE2\x80\xA6", G_CALLBACK(on_choose_rom), a));
    b2 = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(b2), button_new("Choose Folder\xE2\x80\xA6", G_CALLBACK(on_choose_src_folder), a));
    gtk_box_append(GTK_BOX(b2), button_new("Choose File\xE2\x80\xA6", G_CALLBACK(on_choose_src_file), a));
    gtk_box_append(GTK_BOX(wells), well_new(a, FALSE, "Macintosh ROM", &a->rom_status, &a->rom_icon, b1));
    gtk_box_append(GTK_BOX(wells), well_new(a, TRUE, "Copland D11E4", &a->src_status, &a->src_icon, b2));
    lbl = group_new("Your Files", wells);
    gtk_widget_set_margin_start(lbl, 16);
    gtk_widget_set_margin_end(lbl, 16);
    gtk_box_append(GTK_BOX(root), lbl);

    /* 2. your Macintosh */
    grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 8);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 10);
    for (i = 0; i < n; i++)
        names[i] = m[i].name;
    a->machine_dd = gtk_drop_down_new_from_strings(names);
    g_free(names);
    gtk_widget_set_halign(a->machine_dd, GTK_ALIGN_START);
    a->ram_dd = gtk_drop_down_new_from_strings((const char *[]){"128 MB", NULL});
    gtk_widget_set_halign(a->ram_dd, GTK_ALIGN_START);
    gtk_grid_attach(GTK_GRID(grid), label_new("Machine:", NULL, 1), 0, r, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), a->machine_dd, 1, r++, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), label_new("Memory:", NULL, 1), 0, r, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), a->ram_dd, 1, r++, 1, 1);
    radios = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 18);
    a->emu_radio = gtk_check_button_new_with_label("An emulator");
    a->real_radio = gtk_check_button_new_with_label("Real hardware, with a BlueSCSI adapter");
    gtk_check_button_set_group(GTK_CHECK_BUTTON(a->real_radio), GTK_CHECK_BUTTON(a->emu_radio));
    gtk_check_button_set_active(GTK_CHECK_BUTTON(a->emu_radio), TRUE);
    gtk_box_append(GTK_BOX(radios), a->emu_radio);
    gtk_box_append(GTK_BOX(radios), a->real_radio);
    gtk_grid_attach(GTK_GRID(grid), label_new("Runs on:", NULL, 1), 0, r, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), radios, 1, r++, 1, 1);
    a->scsi_label = label_new("SCSI ID:", NULL, 1);
    a->scsi_dd = gtk_drop_down_new_from_strings(ids);
    gtk_widget_set_halign(a->scsi_dd, GTK_ALIGN_START);
    gtk_grid_attach(GTK_GRID(grid), a->scsi_label, 0, r, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), a->scsi_dd, 1, r++, 1, 1);
    a->sys7_label = label_new("System 7.5 disk:", NULL, 1);
    a->sys7_box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(a->sys7_box), field_new(&a->sys7_field));
    gtk_box_append(GTK_BOX(a->sys7_box), button_new("Choose\xE2\x80\xA6", G_CALLBACK(on_choose_sys7), a));
    gtk_grid_attach(GTK_GRID(grid), a->sys7_label, 0, r, 1, 1);
    gtk_grid_attach(GTK_GRID(grid), a->sys7_box, 1, r++, 1, 1);
    a->sys7_note = label_new("A hard-disk image with System 7.5 installed. Apple\xE2\x80\x99s disk driver is copied from "
                             "it, because the project ships no Apple files.", "caption", 0);
    gtk_label_set_wrap(GTK_LABEL(a->sys7_note), TRUE);
    gtk_label_set_width_chars(GTK_LABEL(a->sys7_note), 60);
    gtk_label_set_max_width_chars(GTK_LABEL(a->sys7_note), 68);
    gtk_grid_attach(GTK_GRID(grid), a->sys7_note, 1, r++, 1, 1);
    a->outcome = label_new("", "caption", 0);
    gtk_label_set_wrap(GTK_LABEL(a->outcome), TRUE);
    gtk_label_set_width_chars(GTK_LABEL(a->outcome), 60);
    gtk_label_set_max_width_chars(GTK_LABEL(a->outcome), 68);
    gtk_widget_set_hexpand(a->outcome, TRUE);
    gtk_grid_attach(GTK_GRID(grid), a->outcome, 1, r++, 1, 1);
    lbl = group_new("Your Macintosh", grid);
    gtk_widget_set_margin_start(lbl, 16);
    gtk_widget_set_margin_end(lbl, 16);
    gtk_box_append(GTK_BOX(root), lbl);

    /* 3. patch files */
    files = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    frow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    a->files_status = label_new("", "caption", 0);
    gtk_widget_set_hexpand(a->files_status, TRUE);
    gtk_label_set_max_width_chars(GTK_LABEL(a->files_status), 58);
    gtk_label_set_ellipsize(GTK_LABEL(a->files_status), PANGO_ELLIPSIZE_END);
    gtk_label_set_lines(GTK_LABEL(a->files_status), 2);
    gtk_widget_set_size_request(a->files_status, -1, 30);
    a->fetch_btn = button_new("Get Patch Files from GitHub", G_CALLBACK(on_fetch), a);
    gtk_box_append(GTK_BOX(frow), a->files_status);
    gtk_box_append(GTK_BOX(frow), a->fetch_btn);
    gtk_box_append(GTK_BOX(files), frow);
    a->docs_check = gtk_check_button_new_with_label("Save the project\xE2\x80\x99s documentation with the disk image");
    gtk_check_button_set_active(GTK_CHECK_BUTTON(a->docs_check), TRUE);
    gtk_box_append(GTK_BOX(files), a->docs_check);
    lbl = group_new("Patch Files", files);
    gtk_widget_set_margin_start(lbl, 16);
    gtk_widget_set_margin_end(lbl, 16);
    gtk_box_append(GTK_BOX(root), lbl);

    /* save in */
    orow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_margin_start(orow, 18);
    gtk_widget_set_margin_end(orow, 18);
    gtk_widget_set_margin_top(orow, 2);
    gtk_box_append(GTK_BOX(orow), label_new("Save in:", NULL, 1));
    gtk_box_append(GTK_BOX(orow), field_new(&a->out_field));
    gtk_box_append(GTK_BOX(orow), button_new("Choose\xE2\x80\xA6", G_CALLBACK(on_choose_out), a));
    gtk_box_append(GTK_BOX(root), orow);

    /* progress, status, buttons */
    a->progress = gtk_progress_bar_new();
    gtk_widget_set_margin_start(a->progress, 18);
    gtk_widget_set_margin_end(a->progress, 18);
    gtk_widget_set_visible(a->progress, FALSE);
    gtk_box_append(GTK_BOX(root), a->progress);
    bottom = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_widget_set_margin_start(bottom, 18);
    gtk_widget_set_margin_end(bottom, 15);
    a->status = label_new("", "caption", 0);
    gtk_label_set_wrap(GTK_LABEL(a->status), TRUE);
    gtk_label_set_width_chars(GTK_LABEL(a->status), 44);
    gtk_label_set_max_width_chars(GTK_LABEL(a->status), 52);
    gtk_label_set_lines(GTK_LABEL(a->status), 2);
    gtk_label_set_ellipsize(GTK_LABEL(a->status), PANGO_ELLIPSIZE_END);
    gtk_widget_set_size_request(a->status, -1, 30);
    gtk_widget_set_hexpand(a->status, TRUE);
    btns = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_widget_set_valign(btns, GTK_ALIGN_CENTER);
    a->build_btn = button_new("Build Disk", G_CALLBACK(on_build), a);
    gtk_widget_add_css_class(a->build_btn, "default");
    gtk_box_append(GTK_BOX(btns), button_new("Quit", G_CALLBACK(on_quit), a));
    gtk_box_append(GTK_BOX(btns), a->build_btn);
    gtk_box_append(GTK_BOX(bottom), a->status);
    gtk_box_append(GTK_BOX(bottom), btns);
    gtk_box_append(GTK_BOX(root), bottom);

    /* details */
    a->expander = gtk_expander_new("Details");
    gtk_widget_set_margin_start(a->expander, 14);
    gtk_widget_set_margin_end(a->expander, 18);
    gtk_widget_set_margin_bottom(a->expander, 12);
    a->log_view = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(a->log_view), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(a->log_view), FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(a->log_view), TRUE);
    a->log = gtk_text_view_get_buffer(GTK_TEXT_VIEW(a->log_view));
    sw = gtk_scrolled_window_new();
    gtk_widget_add_css_class(sw, "field");
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(sw), a->log_view);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(sw), 150);
    gtk_widget_set_margin_top(sw, 6);
    gtk_widget_set_margin_start(sw, 4);
    gtk_expander_set_child(GTK_EXPANDER(a->expander), sw);
    gtk_box_append(GTK_BOX(root), a->expander);

    g_signal_connect(a->machine_dd, "notify::selected", G_CALLBACK(on_machine_changed), a);
    g_signal_connect(a->ram_dd, "notify::selected", G_CALLBACK(on_choice_changed), a);
    g_signal_connect(a->scsi_dd, "notify::selected", G_CALLBACK(on_choice_changed), a);
    g_signal_connect(a->real_radio, "toggled", G_CALLBACK(on_radio_toggled), a);
}

/* Start-up settings, for testers: GP_COLOR_SCHEME=light|dark overrides the system scheme;
 * GP_FILES_ROOT=<copland-os checkout> takes the patch files from there (developer);
 * GP_TEST_TITLEBAR=1 draws GTK's standard title bar where no window manager draws one;
 * arguments: --rom F  --source P  --system7 F  --machine ID  --ram MB  --bluescsi  --out DIR  --details */
static char *arg_rom, *arg_source, *arg_sys7, *arg_machine, *arg_out;
static int arg_ram, arg_bluescsi, arg_details;

static void on_activate(GtkApplication *gapp, gpointer ud)
{
    App *a = ud;
    const char *scheme = g_getenv("GP_COLOR_SCHEME"), *dev = g_getenv("GP_FILES_ROOT");
    if (a->win) {
        gtk_window_present(GTK_WINDOW(a->win));
        return;
    }
    a->gapp = gapp;
    a->cache_dir = gp_default_cache_dir();
    a->out_dir = g_build_filename(g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS)
                                      ? g_get_user_special_dir(G_USER_DIRECTORY_DOCUMENTS) : g_get_home_dir(),
                                  "Copland", NULL);
    if (arg_out) {
        g_free(a->out_dir);
        a->out_dir = g_strdup(arg_out);
    }
    a->dev_files = dev && dev[0] ? g_strdup(dev) : NULL;
    a->have_snap = gp_snapshot_load(a->cache_dir, &a->snap) == 0; /* reads the disk only; no connection */
#ifndef GP_NATIVE_SCHEME
    a->bus = g_bus_get_sync(G_BUS_TYPE_SESSION, NULL, NULL);
#endif
    if (scheme && (!strcmp(scheme, "dark") || !strcmp(scheme, "light"))) {
        a->scheme_forced = TRUE;
        a->dark = !strcmp(scheme, "dark");
    }
    read_system_scheme(a);
#ifndef GP_NATIVE_SCHEME
    if (a->bus)
        g_dbus_connection_signal_subscribe(a->bus, "org.freedesktop.portal.Desktop", "org.freedesktop.portal.Settings",
                                           "SettingChanged", "/org/freedesktop/portal/desktop", NULL,
                                           G_DBUS_SIGNAL_FLAGS_NONE, on_portal_setting, a, NULL);
#else
    g_timeout_add_seconds(2, poll_system_scheme, a);
#endif
    build_window(a);
    apply_look(a);
    fill_ram(a, 0);
    if (arg_machine && gp_machine_by_id(arg_machine))
        select_machine(a, gp_machine_by_id(arg_machine));
    if (arg_rom)
        take_path(a, arg_rom);
    if (arg_source)
        take_path(a, arg_source);
    if (arg_sys7)
        take_path(a, arg_sys7);
    if (arg_ram)
        fill_ram(a, arg_ram);
    if (arg_bluescsi)
        gtk_check_button_set_active(GTK_CHECK_BUTTON(a->real_radio), TRUE);
    if (arg_details)
        gtk_expander_set_expanded(GTK_EXPANDER(a->expander), TRUE);
    refresh(a);
    /* Return presses the default button, as on the Macintosh */
    gtk_window_set_default_widget(GTK_WINDOW(a->win), a->build_btn);
    gtk_window_present(GTK_WINDOW(a->win));
    gtk_window_set_focus(GTK_WINDOW(a->win), NULL);
    trace("window presented (GTK %d.%d.%d)", gtk_get_major_version(), gtk_get_minor_version(),
          gtk_get_micro_version());
#ifdef GP_NATIVE_SCHEME
    native_titlebar(a); /* the window exists now */
#endif
#ifdef __APPLE__
    g_timeout_add(400, draw_again, a);
    g_timeout_add(1500, draw_again, a);
#endif
}

int main(int argc, char **argv)
{
    static App app;
    GtkApplication *gapp;
    int i, rc;
    for (i = 1; i < argc; i++) {
        const char *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(argv[i], "--bluescsi")) arg_bluescsi = 1;
        else if (!strcmp(argv[i], "--details")) arg_details = 1;
        else if (!v) break;
        else if (!strcmp(argv[i], "--rom")) arg_rom = argv[++i];
        else if (!strcmp(argv[i], "--out")) arg_out = argv[++i];
        else if (!strcmp(argv[i], "--source")) arg_source = argv[++i];
        else if (!strcmp(argv[i], "--system7")) arg_sys7 = argv[++i];
        else if (!strcmp(argv[i], "--machine")) arg_machine = argv[++i];
        else if (!strcmp(argv[i], "--ram")) arg_ram = atoi(argv[++i]);
    }
#ifdef _WIN32
    /* on Windows GTK draws its own title bar unless GTK_CSD is 0; the frame must be the system's */
    if (!g_getenv("GP_TEST_TITLEBAR"))
        g_setenv("GTK_CSD", "0", TRUE);
#endif
#ifdef __APPLE__
    /* Mac OS X: draw with cairo unless the user names a renderer (GSK_RENDERER). GTK's own choice
     * there is OpenGL, which Apple has deprecated. On GitHub's virtual Mac (macOS 15, GTK 4.24.2,
     * 2026-12-19) the window stayed empty for 13 to 15 seconds with GTK's choice and was drawn at
     * once with cairo. Nothing in this window needs a graphics card. Testers: GP_TEST_GTK_RENDERER=1
     * leaves the choice to GTK. */
    if (!g_getenv("GSK_RENDERER") && !g_getenv("GP_TEST_GTK_RENDERER"))
        g_setenv("GSK_RENDERER", "cairo", TRUE);
#endif
    gapp = gtk_application_new("org.coplandrevamped.GoldenPatcher", G_APPLICATION_NON_UNIQUE);
    g_signal_connect(gapp, "activate", G_CALLBACK(on_activate), &app);
    rc = g_application_run(G_APPLICATION(gapp), 1, argv);
    g_object_unref(gapp);
    return rc;
}
