/*
 * push_button.c -- the sample of one of Copland's own push buttons (HIPushButton, in HIControls) in one of
 * Copland's own windows (HIWindow, in HIWindows), called from C with Apple's headers.
 *
 * The button needs the new kind of window. In a window made with NewCWindow, GetHIWindow returns 0 (seen
 * on a machine, with the system's assert naming kCreatedWithNewAPI). So the window is an HIWindow object
 * set up with InitWindow, and its updates and clicks are handed to the object.
 *
 * A button is drawn and gets clicks only when it is in the window's tree of panels. InitPushButton makes the
 * control in the window but puts it in no panel; the program adds it to the window's root panel with
 * AddSubPanel. Without that the window drew nothing but the program's own text (seen on a machine).
 *
 * The button has no title: InitPushButton takes none, and the sample sets none. (HIObject's SetTitle takes
 * an image reference, not a string.)
 *
 * A method of a SOM class is reached through the class data block of its class: each method entry there is
 * a transition vector. Apple's binding macros (HIPushButton_InitPushButton and the like) call it like a C
 * function, which crashes with our compiler; SDK_CallTVector does the call. Each step is logged to
 * "SDK:Button Log".
 */
#include <sdk/hi_prereq.h>

#include <HIControls.h>
#include <HIEmbeddingPanels.h>
#include <HIObjects.h>
#include <HIWindows.h>
#include <sdk/points.h>

#include "sdk_call.h"
#include "../common/sample_program.h"

/* The calls take any class data block as this type (som.h). */
#define CLASS_DATA(block) ((somClassDataStructure *)(void *)&(block))

/* A method of an object, through its class data block: two words (the object and the environment). */
#define CALL2(method, object) \
    SDK_CallTVector((const void *)(method), WORD(object), WORD(g_env), 0, 0, 0, 0, 0, 0)

#define WORD(p) ((uint32_t)(uintptr_t)(p))

static const unsigned char kLog[] = "\x0F" ":SDK:Button Log";
static const unsigned char kText[] = "\x20" "A push button should show below.";
static LogText g_line;
static Environment *g_env;
static HIWindow *g_window;
static WindowRef g_port; /* the window as the classic calls see it */
static void *g_button;
static void *g_root;               /* the window's root panel */
static Boolean g_button_in_window; /* AddSubPanel succeeded: the window owns the button */

void PushButtonMain(void); /* the program's main routine */

static void report(const char *what, uint32_t value)
{
    text_str(&g_line, what);
    text_str(&g_line, " ");
    text_dec(&g_line, (long)value);
    log_line(kLog, &g_line);
}

static int no_exception(const char *after)
{
    if (g_env->_major == NO_EXCEPTION)
        return 1;
    report(after, (uint32_t)g_env->_major);
    return 0;
}

static int make_window(void)
{
    static RefLabel label;
    static Rect bounds = {80, 60, 200, 360}; /* on the screen: top, left, bottom, right */
    GrafPtr port = 0;
    uint32_t status, same;

    if (!somGetStaticClassReference(CLASS_DATA(HIWindowClassData), 0, 0) || !HIWindowClassData.GetHIWindow)
        return 0;
    g_window = (HIWindow *)somNewObjectInstance(CLASS_DATA(HIWindowClassData), 0, 0);
    report("new HIWindow", g_window != 0);
    if (!g_window)
        return 0;
    label.creator = 'SDKb';
    label.id = 'wind';
    status = SDK_CallTVector9((const void *)HIWindowClassData.InitWindow, WORD(g_window), WORD(g_env), WORD(&label),
                              WORD(&bounds), kHIWindowNormalClass, kHIWindowDocumentVariant, kHIWindowHasClose,
                              (uint32_t)kHIWindowDefaultRootPanel, (uint32_t)kHIFirstWindowOfClass);
    report("InitWindow", status);
    if (status != 0 || !no_exception("exception after InitWindow"))
        return 0;
    (void)CALL2(HIObjectClassData.Show, g_window);
    (void)CALL2(HIWindowClassData.SetPort, g_window);
    GetPort(&port);
    g_port = (WindowRef)port;
    same = SDK_CallTVector((const void *)HIWindowClassData.GetHIWindow, WORD(g_env), WORD(g_port), 0, 0, 0, 0, 0, 0)
           == WORD(g_window);
    report("GetHIWindow matches", same);
    return same && no_exception("exception after Show");
}

/* Where the button is, in the window's coordinates, and which panel holds it. */
static void report_button(void)
{
    static Rect frame;
    (void)SDK_CallTVector((const void *)HIObjectClassData.GetBoundingRect, WORD(g_button), WORD(g_env),
                          kHICoordPortRelative, WORD(&frame), 0, 0, 0, 0);
    text_str(&g_line, "button frame (top left bottom right) ");
    text_dec(&g_line, frame.top);
    text_str(&g_line, " ");
    text_dec(&g_line, frame.left);
    text_str(&g_line, " ");
    text_dec(&g_line, frame.bottom);
    text_str(&g_line, " ");
    text_dec(&g_line, frame.right);
    log_line(kLog, &g_line);
    report("button's parent is the root panel",
           CALL2(HIPanelClassData.GetEmbeddingParent, g_button) == WORD(g_root));
}

static int make_button(void)
{
    static RefLabel label;
    static Rect bounds = {50, 90, 72, 210}; /* in the window */
    uint32_t status, visible;

    g_button = somNewObjectInstance(CLASS_DATA(HIPushButtonClassData), 0, 0);
    report("new HIPushButton", g_button != 0);
    if (!g_button)
        return 0;
    label.creator = 'SDKb';
    label.id = 'push';
    status = SDK_CallTVector((const void *)HIPushButtonClassData.InitPushButton, WORD(g_button), WORD(g_env),
                             WORD(&label), WORD(g_window), WORD(&bounds), 0, 0, 0);
    report("InitPushButton", status);
    if (status != 0 || !no_exception("exception after InitPushButton"))
        return 0;
    g_root = (void *)(uintptr_t)CALL2(HIWindowClassData.GetRootPanel, g_window);
    report("GetRootPanel", g_root != 0);
    if (!g_root || !no_exception("exception after GetRootPanel"))
        return 0;
    /* The root panel now owns the button (kHIAdoptDispose), and shows and hides it with itself. */
    status = SDK_CallTVector((const void *)HIEmbeddingPanelClassData.AddSubPanel, WORD(g_root), WORD(g_env),
                             WORD(g_button), kHIAppendSubPanelToEnd, kHIDefaultSubPanelAdoptionFlags,
                             kHIDefaultFrameBindingFlags, 0, 0);
    report("AddSubPanel", status);
    if (status != 0 || !no_exception("exception after AddSubPanel"))
        return 0;
    g_button_in_window = true;
    (void)CALL2(HIObjectClassData.Show, g_button);
    visible = CALL2(HIObjectClassData.IsVisible, g_button) & 0xFFu;
    report("IsVisible after Show", visible);
    report_button();
    return no_exception("exception after showing the button");
}

/* The window object draws its contents (it takes no Apple event here); then the line of text goes on top. */
static void update(void)
{
    (void)SDK_CallTVector((const void *)HIWindowClassData.HandleUpdate, WORD(g_window), WORD(g_env), 0, 0, 0, 0, 0,
                          0);
    SetPort(g_port);
    MoveTo(20, 24);
    DrawString(kText);
}

/* Events until the window's close box is clicked, or for five minutes. */
static void run(void)
{
    static EventRecord event;
    static Point where;
    unsigned long end, updates = 0;

    end = TickCount() + 300UL * 60UL;
    while ((long)(TickCount() - end) < 0) {
        if (!WaitNextEvent(everyEvent, &event, 10, 0))
            continue;
        if (event.what == updateEvt && (WindowRef)event.message == g_port) {
            update();
            if (++updates == 1)
                report("first update drawn", (uint32_t)updates);
        } else if (event.what == mouseDown) {
            WindowRef hit = 0;
            short part = SDK_FindWindow(SDK_POINT(event.where), &hit);
            report("click: part", (uint32_t)part);
            if (hit != g_port)
                continue;
            if (part == inGoAway) {
                if (SDK_TrackGoAway(g_port, SDK_POINT(event.where)))
                    break;
                continue;
            }
            where = event.where;
            report("click: HandleMouseDown",
                   SDK_CallTVector((const void *)HIWindowClassData.HandleMouseDown, WORD(g_window), WORD(g_env),
                                   WORD(&where), event.modifiers, 0, 0, 0, 0));
        }
    }
}

/*
 * Releases what was made, whichever step failed. A button that never got into the window is this program's
 * to release. One in the root panel was added with kHIAdoptDispose and goes with the window; releasing it a
 * second time would be worse than leaving it.
 */
static void release_all(void)
{
    if (g_button && !g_button_in_window) {
        (void)CALL2(HIObjectClassData.Release, g_button);
        report("button released, exception", (uint32_t)g_env->_major);
    }
    if (g_window) {
        (void)CALL2(HIObjectClassData.Release, g_window);
        report("window released, exception", (uint32_t)g_env->_major);
    }
}

void PushButtonMain(void)
{
    int ok;

    init_toolbox();
    g_env = somGetGlobalEnvironment();
    ok = g_env && make_window() && make_button();
    text_str(&g_line, ok ? "RESULT: calls succeeded; the picture decides" : "RESULT: NO");
    log_line(kLog, &g_line);
    if (g_port)
        run();
    release_all();
}
