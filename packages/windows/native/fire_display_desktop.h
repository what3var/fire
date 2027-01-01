/* fire native platform package "std": fire's own display of a desktop. It picks, when the first window opens, which window system it talks to, and forwards
 * the functions of the HAL (fire_display_c.h) to that display:
 *   Linux and the BSDs   Wayland (fire_display_wayland.h) when WAYLAND_DISPLAY is set and libwayland-client loads, else X11 (fire_display_x11.h) when DISPLAY is set
 *   Windows              Win32 (fire_display_win32.h)
 *   macOS                Cocoa (fire_display_cocoa.h)
 *   the browser          the canvas of the page (fire_display_web.h)
 *   everywhere           no screen (fire_display_headless.h): FIRE_DISPLAY=headless - the tests, a server
 * FIRE_DISPLAY=x11|wayland|win32|cocoa|web|headless asks for one. Nothing
 * of a window system is linked that the operating system does not always have: Linux loads its libraries when it needs them (dlopen); Windows links user32/gdi32 and
 * loads the rest; macOS links its frameworks.
 * The numbers of keys, modifiers, buttons and cursors are fire_display_keys.h's; the look of the desktop comes from fire_systheme.h; joysticks and gamepads from
 * fire_display_joystick.h. */
#ifndef FIRE_DISPLAY_DESKTOP_H
#define FIRE_DISPLAY_DESKTOP_H

#include <stdlib.h>
#include <string.h>
#include "fire_display_common.h"
#include "fire_systheme.h"

#if defined(__EMSCRIPTEN__)
#  define FIRE_DD_WEB 1
#elif defined(_WIN32)
#  define FIRE_DD_WIN32 1
#elif defined(__APPLE__)
#  define FIRE_DD_COCOA 1
#elif !defined(FIRE_DISPLAY_NO_X11) || !defined(FIRE_DISPLAY_NO_WAYLAND)
#  ifndef FIRE_DISPLAY_NO_WAYLAND
#    define FIRE_DD_WAYLAND 1
#  endif
#  ifndef FIRE_DISPLAY_NO_X11
#    define FIRE_DD_X11 1
#  endif
#endif

#ifdef FIRE_DD_WAYLAND
#  define FIRE_DRAGOUT_WANT_WAYLAND 1   /* (fire_dragout.h with its Wayland part: the X11 display includes it first) */
#endif
#include "fire_display_headless.h"
#ifdef FIRE_DD_X11
#  include "fire_display_x11.h"
#endif
#ifdef FIRE_DD_WAYLAND
#  include "fire_display_wayland.h"
#endif
#ifdef FIRE_DD_WIN32
#  include "fire_display_win32.h"
#endif
#ifdef FIRE_DD_COCOA
#  include "fire_display_cocoa.h"
#endif
#ifdef FIRE_DD_WEB
#  include "fire_display_web.h"
#endif

#include "fire_display_joystick.h"

#define FIRE_DISPLAY_AVAILABLE 1
#define FIRE_DISPLAY_TEXT_INPUT_RECT 1
#define FIRE_DISPLAY_BACKDROP 1
#define FIRE_DISPLAY_PLACEMENT 1
#define FIRE_DISPLAY_TITLE 1
#define FIRE_DISPLAY_FULLSCREEN 1
#define FIRE_DISPLAY_SCALE 1
#define FIRE_DISPLAY_PRESENT_AREA 1
#define FIRE_DISPLAY_START_DRAG 1
#define FIRE_DISPLAY_CAN_START_DRAG 1
#define FIRE_DISPLAY_CAPTION 1
#define FIRE_DISPLAY_CLASS 1
#define FIRE_DISPLAY_DARK 1
#define FIRE_DISPLAY_OWNER 1
#define FIRE_DISPLAY_LIMITS 1
#ifdef FIRE_DD_WIN32
#define FIRE_DISPLAY_LIVE_RESIZE 1
#endif

enum { FIRE_DD_NONE = 0, FIRE_DD_HEADLESS = 1, FIRE_DD_KIND_X11 = 2, FIRE_DD_KIND_WAYLAND = 3, FIRE_DD_KIND_WIN32 = 4, FIRE_DD_KIND_COCOA = 5, FIRE_DD_KIND_WEB = 6 };

/* Which display this program talks to (decided once). */
static int fire_display_kind(void) {
    static volatile int kind = -1;
    if (g_fireDisplayHosted) return FIRE_DD_HEADLESS;   /* (a host drives the windows: fire_display_host) */
    if (kind < 0) {
        const char* want = getenv("FIRE_DISPLAY");
        int k = FIRE_DD_NONE;
        if (want != NULL && strcmp(want, "headless") == 0) k = FIRE_DD_HEADLESS;
#ifdef FIRE_DD_WAYLAND
        else if (want != NULL && strcmp(want, "wayland") == 0) k = fire_dwl_available() ? FIRE_DD_KIND_WAYLAND : FIRE_DD_NONE;
#endif
#ifdef FIRE_DD_X11
        else if (want != NULL && strcmp(want, "x11") == 0) k = fire_dx11_available() ? FIRE_DD_KIND_X11 : FIRE_DD_NONE;
#endif
        else {
#if defined(FIRE_DD_WEB)
            k = FIRE_DD_KIND_WEB;
#elif defined(FIRE_DD_WIN32)
            k = FIRE_DD_KIND_WIN32;
#elif defined(FIRE_DD_COCOA)
            k = FIRE_DD_KIND_COCOA;
#else
#  ifdef FIRE_DD_WAYLAND
            if (k == FIRE_DD_NONE && fire_dwl_available()) k = FIRE_DD_KIND_WAYLAND;
#  endif
#  ifdef FIRE_DD_X11
            if (k == FIRE_DD_NONE && fire_dx11_available()) k = FIRE_DD_KIND_X11;
#  endif
#endif
        }
        kind = k;
    }
    return kind;
}

typedef struct FireDisplayWindow {
    int kind;
    int vsync, touchMouse;
    union {
        FireDhlWindow hl;
#ifdef FIRE_DD_X11
        FireDx11Window x11;
#endif
#ifdef FIRE_DD_WAYLAND
        FireDwlWindow wl;
#endif
#ifdef FIRE_DD_WIN32
        FireDw32Window w32;
#endif
#ifdef FIRE_DD_COCOA
        FireDnsWindow ns;
#endif
#ifdef FIRE_DD_WEB
        FireDwebWindow web;
#endif
    } u;
} FireDisplayWindow;

#ifdef FIRE_DD_X11
#  define FIRE_DD_IF_X11(x) x
#else
#  define FIRE_DD_IF_X11(x)
#endif
#ifdef FIRE_DD_WAYLAND
#  define FIRE_DD_IF_WL(x) x
#else
#  define FIRE_DD_IF_WL(x)
#endif
#ifdef FIRE_DD_WIN32
#  define FIRE_DD_IF_W32(x) x
#else
#  define FIRE_DD_IF_W32(x)
#endif
#ifdef FIRE_DD_COCOA
#  define FIRE_DD_IF_NS(x) x
#else
#  define FIRE_DD_IF_NS(x)
#endif
#ifdef FIRE_DD_WEB
#  define FIRE_DD_IF_WEB(x) x
#else
#  define FIRE_DD_IF_WEB(x)
#endif
/* `body(member, prefix)` once for every display that is built in */
#define FIRE_DD_SWITCH(kind, body) \
    switch (kind) { \
        case FIRE_DD_HEADLESS: body(hl, dhl) \
        FIRE_DD_IF_X11(case FIRE_DD_KIND_X11: body(x11, dx11)) \
        FIRE_DD_IF_WL(case FIRE_DD_KIND_WAYLAND: body(wl, dwl)) \
        FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: body(w32, dw32)) \
        FIRE_DD_IF_NS(case FIRE_DD_KIND_COCOA: body(ns, dns)) \
        FIRE_DD_IF_WEB(case FIRE_DD_KIND_WEB: body(web, dweb)) \
        default: break; \
    }

static void fire_display_threadDone(void) {
#define FIRE_DD_B(m, p) fire_##p##_threadDone(); break;
    FIRE_DD_SWITCH(fire_display_kind(), FIRE_DD_B)
#undef FIRE_DD_B
}

static void fire_display_init(FireDisplayWindow* w) {
    memset(w, 0, sizeof *w);
    w->kind = fire_display_kind();
    w->vsync = 1;
    w->touchMouse = 1;
#define FIRE_DD_B(m, p) fire_##p##_init(&w->u.m); break;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
}

static int fire_display_open(FireDisplayWindow* w, const char* title, int width, int height, int vsync) {
    w->vsync = vsync;
#define FIRE_DD_B(m, p) if (!fire_##p##_open(&w->u.m, title, width, height, vsync)) return 0; fire_##p##_setTouchMouse(&w->u.m, w->touchMouse); return 1;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
    return 0;
}

static void fire_display_close(FireDisplayWindow* w) {
#define FIRE_DD_B(m, p) fire_##p##_close(&w->u.m); break;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
}

static void fire_display_setVSync(FireDisplayWindow* w, int v) {
    w->vsync = v;
#define FIRE_DD_B(m, p) fire_##p##_setVSync(&w->u.m, v); break;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
}
static int fire_display_vsync(const FireDisplayWindow* w) { return w->vsync; }

static void fire_display_setSize(FireDisplayWindow* w, int width, int height) {
    if (width <= 0 || height <= 0) return;
#define FIRE_DD_B(m, p) fire_##p##_setSize(&w->u.m, width, height); break;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
}

static void fire_display_setCursor(FireDisplayWindow* w, int c) {
    if (c < 0 || c >= FIRE_CURSOR_COUNT) return;
#define FIRE_DD_B(m, p) fire_##p##_setCursor(&w->u.m, c); break;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
}

/* 1 (the default): a finger also makes mouse events; 0: only the touch events. */
static void fire_display_setTouchMouse(FireDisplayWindow* w, int v) {
    w->touchMouse = v;
#define FIRE_DD_B(m, p) fire_##p##_setTouchMouse(&w->u.m, v); break;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
}
static int fire_display_touchMouse(const FireDisplayWindow* w) { return w->touchMouse; }

static void fire_display_setTextInputRect(FireDisplayWindow* w, int x, int y, int width, int height) {
#define FIRE_DD_B(m, p) fire_##p##_setTextInputRect(&w->u.m, x, y, width, height); break;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
}

static int fire_display_setBackdrop(FireDisplayWindow* w, int kind) {
#define FIRE_DD_B(m, p) return fire_##p##_setBackdrop(&w->u.m, kind);
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
    return FIRE_BACKDROP_NONE;
}

/* Window.Frameless / TopMost: FIRE_STYLE_* bits; the answer is what the display gave. */
static int fire_display_setStyle(FireDisplayWindow* w, int flags) {
#define FIRE_DD_B(m, p) return fire_##p##_setStyle(&w->u.m, flags);
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
    return 0;
}
/* Window.Fullscreen: on (1) - without a frame over the whole screen the window is on - or back to the size, place and frame it had (0). The answer is the state
 * the display has now (a window manager or a browser may answer later: fire_display_fullscreen). */
static int fire_display_setFullscreen(FireDisplayWindow* w, int on) {
#define FIRE_DD_B(m, p) return fire_##p##_setFullscreen(&w->u.m, on);
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
    return 0;
}
/* Is the window in full screen now (also when the user or the desktop changed it: Esc in the browser, the window manager)? */
static int fire_display_fullscreen(FireDisplayWindow* w) {
#define FIRE_DD_B(m, p) return fire_##p##_fullscreen(&w->u.m);
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
    return 0;
}
/* The top left corner of the window on the screen (screen pixels). */
static void fire_display_move(FireDisplayWindow* w, int x, int y) {
#define FIRE_DD_B(m, p) fire_##p##_move(&w->u.m, x, y); break;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
}
/* The user moves the window with the held mouse button (from a press in the window). */
static int fire_display_beginMove(FireDisplayWindow* w) {
#define FIRE_DD_B(m, p) return fire_##p##_beginMove(&w->u.m);
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
    return 0;
}
/* Window.Minimize/Maximize/Restore/BeginResize (FIRE_WINOP_*): what a frameless window's own title bar does; FIRE_WINOP_STATE only asks. The answer is the
 * state now: 1 maximized, 2 minimized, 0 neither (cheap: the displays keep it from their events). */
static int fire_display_windowOp(FireDisplayWindow* w, int op) {
#define FIRE_DD_B(m, p) return fire_##p##_windowOp(&w->u.m, op);
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
    return 0;
}
/* Window.Resizable, MinWidth, MinHeight, MaxWidth, MaxHeight (0: no limit): see fire_display_c.h. Also for a window that is not open yet. */
static void fire_display_setLimits(FireDisplayWindow* w, int resizable, int minW, int minH, int maxW, int maxH) {
#define FIRE_DD_B(m, p) fire_##p##_setLimits(&w->u.m, resizable, minW, minH, maxW, maxH); break;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
}
/* Window.Title: the new text of the title bar (UTF-8), for a window that is open. */
static void fire_display_setTitle(FireDisplayWindow* w, const char* title) {
#define FIRE_DD_B(m, p) fire_##p##_setTitle(&w->u.m, title); return;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
}
/* The parts of a title bar the program draws itself (FIRE_STYLE_CUSTOMCAPTION): only Windows asks for them (its hit test); X11, Wayland and macOS take such
 * a window as frameless - the program moves and resizes it (Window.BeginMove, BeginResize) - and keep nothing of them. */
static void fire_display_setCaption(FireDisplayWindow* w, const int* areas, int count) {
#ifdef FIRE_DD_WIN32
    if (w->kind == FIRE_DD_KIND_WIN32) { fire_dw32_setCaption(&w->u.w32, areas, count); return; }
#endif
    (void)w; (void)areas; (void)count;
}
/* Window.AutoResize = Fluent: the function the display calls from inside the loop the desktop runs while the user drags the edge of the window (Windows; the others
 * have no such loop: their events keep coming, a cycle of the program runs anyway). NULL: none. */
#ifdef FIRE_DISPLAY_LIVE_RESIZE
static void fire_display_setLive(FireDisplayWindow* w, void (*fn)(void*), void* ctx) {
#ifdef FIRE_DD_WIN32
    if (w->kind == FIRE_DD_KIND_WIN32) { fire_dw32_setLive(&w->u.w32, fn, ctx); return; }
#endif
    (void)w; (void)fn; (void)ctx;
}
#endif
/* Where the window takes clicks: rectangles x, y, w, h in framebuffer pixels (count -1: everywhere). */
static void fire_display_setInputShape(FireDisplayWindow* w, const int* rects, int count, int fbW, int fbH) {
#define FIRE_DD_B(m, p) fire_##p##_setInputShape(&w->u.m, rects, count, fbW, fbH); return;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
}
/* The picture of the window (RGBA, width x height; NULL: the program's own). */
static void fire_display_setIcon(FireDisplayWindow* w, const uint32_t* rgba, int width, int height) {
#define FIRE_DD_B(m, p) fire_##p##_setIcon(&w->u.m, rgba, width, height); return;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
}
/* Where the window is: its top left corner in screen pixels; 0 when the display does not say (Wayland). */
static int fire_display_position(FireDisplayWindow* w, int* r) {
#define FIRE_DD_B(m, p) return fire_##p##_position(&w->u.m, r);
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
    return 0;
}
/* The desktop without its panels (x, y, w, h in screen pixels of the screen of the window); 0 when the display does not say. */
static int fire_display_workArea(FireDisplayWindow* w, int* r) {
#define FIRE_DD_B(m, p) return fire_##p##_workArea(&w->u.m, r);
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
    return 0;
}

/* The size of the window on the screen (width, height in screen pixels: with the frame on Windows and macOS, the content on X11); 0 where the display does not
 * say (Wayland, the browser). */
static int fire_display_frameSize(FireDisplayWindow* w, int* r) {
    switch (w->kind) {
        case FIRE_DD_HEADLESS: return fire_dhl_frameSize(&w->u.hl, r);
        FIRE_DD_IF_X11(case FIRE_DD_KIND_X11: return fire_dx11_frameSize(&w->u.x11, r);)
        FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: return fire_dw32_frameSize(&w->u.w32, r);)
        FIRE_DD_IF_NS(case FIRE_DD_KIND_COCOA: return fire_dns_frameSize(&w->u.ns, r);)
        default: (void)r; return 0;
    }
}
/* Before the window opens (Window.StartupPosition): where it opens (`hasPos`: x, y - its top left corner in screen pixels, as fire_display_move) and how
 * (`state`: FIRE_WINOP_MINIMIZE, FIRE_WINOP_MAXIMIZE; 0 as usual). The answer says what the display took: 1 the position, 2 the state - what it does not take
 * the bridge asks for after the opening (Wayland: the compositor places its windows; its maximize comes with the first configure all the same). */
static int fire_display_prepare(FireDisplayWindow* w, int hasPos, int x, int y, int state) {
    switch (w->kind) {
        FIRE_DD_IF_X11(case FIRE_DD_KIND_X11: return fire_dx11_prepare(&w->u.x11, hasPos, x, y, state);)
        FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: return fire_dw32_prepare(&w->u.w32, hasPos, x, y, state);)
        FIRE_DD_IF_NS(case FIRE_DD_KIND_COCOA: return fire_dns_prepare(&w->u.ns, hasPos, x, y, state);)
        default: (void)hasPos; (void)x; (void)y; (void)state; return 0;
    }
}
/* Before the window opens: what it must be made with (`style`: FIRE_STYLE_*). Window.ActivateOnShow false shows it without taking the activation. TopMost on
 * Windows: a program that is not in front may not lift its window later (SetWindowPos), but one that is made topmost stays above the others. The rest of the style comes after the
 * opening: Windows gives a window without a frame no place of its own. Wayland, macOS and the browser decide themselves. */
static void fire_display_openStyle(FireDisplayWindow* w, int style) {
    switch (w->kind) {
        FIRE_DD_IF_X11(case FIRE_DD_KIND_X11: w->u.x11.style = style & FIRE_STYLE_NOACTIVATE; return;)
        FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: w->u.w32.style = style & (FIRE_STYLE_NOACTIVATE | FIRE_STYLE_TOPMOST); return;)
        default: return;
    }
}
/* Window.WindowClass (UTF-8; "": the default of the display - the program's name): X11 WM_CLASS, Wayland app_id, Windows the AppUserModelID of the window; macOS
 * and the browser have no such thing. Before the window opens it is kept and the window is made with it. */
static void fire_display_setClass(FireDisplayWindow* w, const char* cls) {
    switch (w->kind) {
        case FIRE_DD_HEADLESS: fire_dhl_setClass(&w->u.hl, cls); return;
        FIRE_DD_IF_X11(case FIRE_DD_KIND_X11: fire_dx11_setClass(&w->u.x11, cls); return;)
        FIRE_DD_IF_WL(case FIRE_DD_KIND_WAYLAND: fire_dwl_setClass(&w->u.wl, cls); return;)
        FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: fire_dw32_setClass(&w->u.w32, cls); return;)
        default: (void)cls; return;
    }
}
/* Window.Dark: the window shows itself light (1) or dark (2), 0: as the system - the desktop draws its frame and what lies behind the window (Mica) to fit.
 * Wayland and the browser have no such thing. Before the window opens it is kept and the window is made with it. */
static void fire_display_setDark(FireDisplayWindow* w, int dark) {
    switch (w->kind) {
        case FIRE_DD_HEADLESS: fire_dhl_setDark(&w->u.hl, dark); return;
        FIRE_DD_IF_X11(case FIRE_DD_KIND_X11: fire_dx11_setDark(&w->u.x11, dark); return;)
        FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: fire_dw32_setDark(&w->u.w32, dark); return;)
        FIRE_DD_IF_NS(case FIRE_DD_KIND_COCOA: fire_dns_setDark(&w->u.ns, dark); return;)
        default: (void)dark; return;
    }
}
/* Window.Owner: the window stays above the window with the handle `owner` (fire_display_handle of it; 0: none) - Windows: an owned window (GWLP_HWNDPARENT)
 * and, `modal`, the owner disabled while it is open (clicking it brings this one forward and flashes it, as with the dialogs of Windows); X11: WM_TRANSIENT_FOR,
 * _NET_WM_WINDOW_TYPE_DIALOG and, `modal`, _NET_WM_STATE_MODAL. Before the window opens it is kept and the window is made with it. Wayland (each window has a
 * connection of its own: xdg_toplevel.set_parent cannot name a window of another one) and macOS keep nothing - the program's own blocking still holds. */
static void fire_display_setOwner(FireDisplayWindow* w, long long owner, int modal) {
    switch (w->kind) {
        case FIRE_DD_HEADLESS: fire_dhl_setOwner(&w->u.hl, owner, modal); return;
        FIRE_DD_IF_X11(case FIRE_DD_KIND_X11: fire_dx11_setOwner(&w->u.x11, owner, modal); return;)
        FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: fire_dw32_setOwner(&w->u.w32, owner, modal); return;)
        default: (void)owner; (void)modal; return;
    }
}
/* Window.Activate: the window comes forward and has the keyboard - Windows SetForegroundWindow, X11 _NET_ACTIVE_WINDOW; Wayland (no program may take the focus) and
 * macOS leave it to the desktop. Window.IsActive: 1 / 0 when the display knows, -1 when it does not (the program then keeps its own guess). */
static void fire_display_activate(FireDisplayWindow* w) {
    switch (w->kind) {
        case FIRE_DD_HEADLESS: fire_dhl_activate(&w->u.hl); return;
        FIRE_DD_IF_X11(case FIRE_DD_KIND_X11: fire_dx11_activate(&w->u.x11); return;)
        FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: fire_dw32_activate(&w->u.w32); return;)
        default: return;
    }
}
static int fire_display_isActive(FireDisplayWindow* w) {
    switch (w->kind) {
        case FIRE_DD_HEADLESS: return fire_dhl_isActive(&w->u.hl);
        FIRE_DD_IF_X11(case FIRE_DD_KIND_X11: return fire_dx11_isActive(&w->u.x11);)
        FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: return fire_dw32_isActive(&w->u.w32);)
        default: return -1;
    }
}
/* Window.WindowHandle: the system's handle of the window - HWND, the XID of X11, the NSWindow, Wayland's wl_surface (opaque), headless its number; 0 before it
 * is open and in the browser. */
static long long fire_display_handle(FireDisplayWindow* w) {
    switch (w->kind) {
        case FIRE_DD_HEADLESS: return fire_dhl_handle(&w->u.hl);
        FIRE_DD_IF_X11(case FIRE_DD_KIND_X11: return fire_dx11_handle(&w->u.x11);)
        FIRE_DD_IF_WL(case FIRE_DD_KIND_WAYLAND: return fire_dwl_handle(&w->u.wl);)
        FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: return fire_dw32_handle(&w->u.w32);)
        FIRE_DD_IF_NS(case FIRE_DD_KIND_COCOA: return fire_dns_handle(&w->u.ns);)
        default: return 0;
    }
}
/* The work area (x, y, w, h in screen pixels, without the task bar and panels) of the monitor the mouse is on - without a window (Window.StartupPosition asks it
 * before its window opens); 0 where the display does not say (Wayland, the browser). */
static int fire_display_pointerWorkArea(int* r) {
    switch (fire_display_kind()) {
        case FIRE_DD_HEADLESS: r[0] = 0; r[1] = 0; fire_dhl_screen(&r[2], &r[3]); return 1;
        FIRE_DD_IF_X11(case FIRE_DD_KIND_X11: return fire_dx11_pointerWorkArea(r);)
        FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: return fire_dw32_pointerWorkArea(r);)
        FIRE_DD_IF_NS(case FIRE_DD_KIND_COCOA: return fire_dns_pointerWorkArea(r);)
        default: (void)r; return 0;
    }
}

static double fire_display_scale(FireDisplayWindow* w) {
#define FIRE_DD_B(m, p) return fire_##p##_scale(&w->u.m);
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
    return 1.0;
}

static int fire_display_pump(FireDisplayWindow* w, FireDisplayEvents* out, int fbWidth, int fbHeight) {
    int open = 0;
#define FIRE_DD_B(m, p) open = fire_##p##_pump(&w->u.m, out, fbWidth, fbHeight); break;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
    /* the joysticks and gamepads of the program (fire_display_joystick.h): to the window that pumps */
    if (open) fire_joy_poll(out, w->kind != FIRE_DD_HEADLESS);
    return open;
}

/* Shows the pixels (R,G,B,A per 32-bit word, width*height), stretched to the window. */
static void fire_display_present(FireDisplayWindow* w, const uint32_t* rgba, int width, int height) {
#define FIRE_DD_B(m, p) fire_##p##_present(&w->u.m, rgba, width, height); break;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
}

/* Only the area (x, y, aw, ah; framebuffer pixels) changed since the last frame: X11, Win32, Wayland and the browser hand over only that; macOS shows the whole frame. */
static void fire_display_presentArea(FireDisplayWindow* w, const uint32_t* rgba, int width, int height, int x, int y, int aw, int ah) {
    switch (w->kind) {
        FIRE_DD_IF_X11(case FIRE_DD_KIND_X11: fire_dx11_presentArea(&w->u.x11, rgba, width, height, x, y, aw, ah); return;)
        FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: fire_dw32_presentArea(&w->u.w32, rgba, width, height, x, y, aw, ah); return;)
        FIRE_DD_IF_WL(case FIRE_DD_KIND_WAYLAND: fire_dwl_presentArea(&w->u.wl, rgba, width, height, x, y, aw, ah); return;)
        FIRE_DD_IF_WEB(case FIRE_DD_KIND_WEB: fire_dweb_presentArea(&w->u.web, rgba, width, height, x, y, aw, ah); return;)
        default: fire_display_present(w, rgba, width, height); return;
    }
}

/* A frame in which nothing changed since the last one: 1 when the window keeps that one (the wait for the screen is done, no pixels are needed), 0 when the display
 * wants the frame (a new size; a display that does not say). */
#define FIRE_DISPLAY_PRESENT_SAME 1
static int fire_display_presentSame(FireDisplayWindow* w, int width, int height) {
    switch (w->kind) {
        FIRE_DD_IF_X11(case FIRE_DD_KIND_X11: return fire_dx11_presentSame(&w->u.x11, width, height);)
        FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: return fire_dw32_presentSame(&w->u.w32, width, height);)
        FIRE_DD_IF_WL(case FIRE_DD_KIND_WAYLAND: return fire_dwl_presentSame(&w->u.wl, width, height);)
        default: (void)width; (void)height; return 0;
    }
}

/* Has another window's pump taken events for this one already (Windows: the messages of a thread are read once for all its windows)? A wait for new events must not
 * begin then. */
#define FIRE_DISPLAY_QUEUED 1
static int fire_display_queued(const FireDisplayWindow* w) {
    switch (w->kind) {
        FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: return w->u.w32.closed || w->u.w32.queue.quit || w->u.w32.queue.events.count > 0;)
        default: return 0;
    }
}

static int fire_display_native(FireDisplayWindow* w, fire_native_window* out) {
    memset(out, 0, sizeof *out);
#define FIRE_DD_B(m, p) if (!fire_##p##_native(&w->u.m, out)) return 0; out->vsync = w->vsync; return 1;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
    return 0;
}

/* How a window shows its frames, beyond a presenter: 2 through DirectComposition (Windows), 1 the display's usual way (Window.PresentPath). */
#define FIRE_DISPLAY_PRESENT_PATH 1
static int fire_display_presentPath(FireDisplayWindow* w) {
    switch (w->kind) {
        FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: return fire_dw32_presentPath(&w->u.w32);)
        default: return 1;
    }
}

/* What a wait for the window's events can poll (X11, Wayland: the connection to the server); -1 where there is none (the waits of the program then look again now
 * and then). */
#define FIRE_DISPLAY_WAIT_FD 1
static int fire_display_waitFd(FireDisplayWindow* w) {
    switch (w->kind) {
        FIRE_DD_IF_X11(case FIRE_DD_KIND_X11: return w->u.x11.d != NULL ? w->u.x11.x->ConnectionNumber(w->u.x11.d) : -1;)
        FIRE_DD_IF_WL(case FIRE_DD_KIND_WAYLAND: return fire_dwl_waitFd(&w->u.wl);)
        default: return -1;
    }
}

static void fire_display_restore(FireDisplayWindow* w) {
#define FIRE_DD_B(m, p) fire_##p##_restore(&w->u.m); break;
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
}

static int fire_display_startDrag(FireDisplayWindow* w, const char* text, const char* files) {
#define FIRE_DD_B(m, p) return fire_##p##_startDrag(&w->u.m, text, files);
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
    return 0;
}
static int fire_display_canStartDrag(FireDisplayWindow* w) {
    if (w == NULL) return 0;
#define FIRE_DD_B(m, p) return fire_##p##_canStartDrag(&w->u.m);
    FIRE_DD_SWITCH(w->kind, FIRE_DD_B)
#undef FIRE_DD_B
    return 0;
}

/* ---- the clipboard of the desktop (of the display the program talks to; without one the program's own) ---- */
#define FIRE_DD_CLIP(ret, name, params, args, none) \
    static ret fire_display_##name params { \
        switch (fire_display_kind()) { \
            FIRE_DD_IF_X11(case FIRE_DD_KIND_X11: return fire_dx11_##name args;) \
            FIRE_DD_IF_WL(case FIRE_DD_KIND_WAYLAND: return fire_dwl_##name args;) \
            FIRE_DD_IF_W32(case FIRE_DD_KIND_WIN32: return fire_dw32_##name args;) \
            FIRE_DD_IF_NS(case FIRE_DD_KIND_COCOA: return fire_dns_##name args;) \
            FIRE_DD_IF_WEB(case FIRE_DD_KIND_WEB: return fire_dweb_##name args;) \
            default: return fire_dhl_##name args; \
        } \
        (void)0; none \
    }
FIRE_DD_CLIP(int, clipboardSet, (const char* text), (text), )
FIRE_DD_CLIP(char*, clipboardGet, (void), (), )
FIRE_DD_CLIP(int, clipboardHas, (void), (), )
FIRE_DD_CLIP(unsigned char*, clipboardGetImage, (size_t* size), (size), )
FIRE_DD_CLIP(int, clipboardSetImage, (const unsigned char* png, size_t pngSize, const unsigned char* bmp, size_t bmpSize), (png, pngSize, bmp, bmpSize), )
FIRE_DD_CLIP(int, clipboardHasImage, (void), (), )
FIRE_DD_CLIP(char*, clipboardGetFiles, (void), (), )
FIRE_DD_CLIP(int, clipboardSetFiles, (const char* paths), (paths), )
FIRE_DD_CLIP(int, clipboardHasFiles, (void), (), )
#undef FIRE_DD_CLIP

#endif
