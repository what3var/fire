/* fire native platform package "std": a window on Windows (fire_dw32_*, one of the displays of fire_display_desktop.h). It links user32 and gdi32 (what
 * every Windows has); the input method (imm32), the compositor (dwmapi), OLE (ole32: what other programs drop) and the version of Windows (ntdll) are loaded when
 * they are needed - a toolchain without their headers or import libraries (TinyCC) builds it all the same.
 *
 * A window belongs to the thread that opened it (the messages of a thread are pumped for all its windows; each window collects its own). It is DPI aware (per
 * monitor, v2): sizes and positions are pixels of the screen; a move to a screen with another scale reports FIRE_EV_SCALE and keeps the size Windows suggests.
 * What the window shows is the framebuffer, stretched to the client area with StretchDIBits (SetDIBitsToDevice when the sizes are the same). VSync: DwmFlush
 * after the frame (the compositor's beat), else a frame waits until 1/60 s since the last one passed.
 * Input: keys (the scan code from the message, the key code from the keyboard layout: fire_display_keys.h), text from WM_CHAR, compositions of the input method
 * (IMM: WM_IME_COMPOSITION - drawn by the program, the candidates at the spot it names), the mouse, the wheels, fingers (WM_POINTER on Windows 8 and later; mouse
 * messages Windows makes of a finger only with TouchMouse), what other programs drop (OLE's IDropTarget: files and text, with the position while it is dragged).
 * Behind the window (fire_display_setBackdrop): per-pixel alpha (DWM's blur-behind with an empty region), blur (the accent policy of Windows 10), acrylic (Windows
 * 11 22H2: the system backdrop, else the acrylic accent of Windows 10) and Mica (Windows 11). The title bar and Mica are light or dark as the program says (fire_display_setDark; else as the system is).
 * Where DirectComposition is there (fire_display_dcomp.h: Windows 8 and later), every window shows its frames through it instead of GDI - made with
 * WS_EX_NOREDIRECTIONBITMAP, a swap chain that DWM mixes by the premultiplied alpha (then that is the per-pixel transparency; blur-behind is not needed) - and a GPU
 * presenter gets it as FIRE_NATIVE_DCOMP. If DirectComposition fails for a window, it is made anew without (GDI). */
#ifndef FIRE_DISPLAY_WIN32_H
#define FIRE_DISPLAY_WIN32_H

#ifndef WIN32_LEAN_AND_MEAN
#  define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "fire_display_common.h"
#include "fire_dragout.h"
#include "fire_display_dcomp.h"

/* ---- what is loaded at run time ---- */
typedef struct FireW32CompForm { DWORD dwStyle; POINT ptCurrentPos; RECT rcArea; } FireW32CompForm;       /* COMPOSITIONFORM */
typedef struct FireW32CandForm { DWORD dwIndex; DWORD dwStyle; POINT ptCurrentPos; RECT rcArea; } FireW32CandForm;   /* CANDIDATEFORM */
typedef struct FireW32Margins { int left, right, top, bottom; } FireW32Margins;
typedef struct FireW32BlurBehind { DWORD dwFlags; BOOL fEnable; HRGN hRgnBlur; BOOL fTransitionOnMaximized; } FireW32BlurBehind;
typedef struct FireW32Accent { int state; int flags; DWORD gradient; int animation; } FireW32Accent;
typedef struct FireW32CompAttrib { int attrib; void* data; SIZE_T size; } FireW32CompAttrib;
typedef struct FireW32OsVersion { ULONG size, major, minor, build, platform; WCHAR csd[128]; } FireW32OsVersion;
typedef struct FireW32 {
    int tried;
    HMODULE imm, dwm, ole, ntdll, user;
    HANDLE (WINAPI *ImmGetContext)(HWND);
    BOOL (WINAPI *ImmReleaseContext)(HWND, HANDLE);
    LONG (WINAPI *ImmGetCompositionStringW)(HANDLE, DWORD, void*, DWORD);
    BOOL (WINAPI *ImmSetCompositionWindow)(HANDLE, FireW32CompForm*);
    BOOL (WINAPI *ImmSetCandidateWindow)(HANDLE, FireW32CandForm*);
    BOOL (WINAPI *ImmNotifyIME)(HANDLE, DWORD, DWORD, DWORD);
    HRESULT (WINAPI *DwmFlush)(void);
    HRESULT (WINAPI *DwmSetWindowAttribute)(HWND, DWORD, const void*, DWORD);
    HRESULT (WINAPI *DwmExtendFrameIntoClientArea)(HWND, const FireW32Margins*);
    HRESULT (WINAPI *DwmEnableBlurBehindWindow)(HWND, const FireW32BlurBehind*);
    HRESULT (WINAPI *OleInitialize)(void*);
    HRESULT (WINAPI *RegisterDragDrop)(HWND, void*);
    HRESULT (WINAPI *RevokeDragDrop)(HWND);
    void (WINAPI *ReleaseStgMedium)(void*);
    LONG (WINAPI *RtlGetVersion)(FireW32OsVersion*);
    BOOL (WINAPI *SetProcessDpiAwarenessContext)(HANDLE);
    UINT (WINAPI *GetDpiForWindow)(HWND);
    BOOL (WINAPI *AdjustWindowRectExForDpi)(RECT*, DWORD, BOOL, DWORD, UINT);
    BOOL (WINAPI *SetWindowCompositionAttribute)(HWND, FireW32CompAttrib*);
    BOOL (WINAPI *GetPointerType)(UINT32, DWORD*);
    DWORD build;
} FireW32;

static void fire_dw32_proc(HMODULE m, const char* name, void* fn) { FARPROC p = m != NULL ? GetProcAddress(m, name) : NULL; memcpy(fn, &p, sizeof p); }
static FireW32* fire_dw32_lib(void) {
    static FireW32 w;
    if (!w.tried) {
        w.tried = 1;
        w.imm = LoadLibraryW(L"imm32.dll");
        fire_dw32_proc(w.imm, "ImmGetContext", &w.ImmGetContext); fire_dw32_proc(w.imm, "ImmReleaseContext", &w.ImmReleaseContext);
        fire_dw32_proc(w.imm, "ImmGetCompositionStringW", &w.ImmGetCompositionStringW); fire_dw32_proc(w.imm, "ImmSetCompositionWindow", &w.ImmSetCompositionWindow);
        fire_dw32_proc(w.imm, "ImmSetCandidateWindow", &w.ImmSetCandidateWindow); fire_dw32_proc(w.imm, "ImmNotifyIME", &w.ImmNotifyIME);
        w.dwm = LoadLibraryW(L"dwmapi.dll");
        fire_dw32_proc(w.dwm, "DwmFlush", &w.DwmFlush); fire_dw32_proc(w.dwm, "DwmSetWindowAttribute", &w.DwmSetWindowAttribute);
        fire_dw32_proc(w.dwm, "DwmExtendFrameIntoClientArea", &w.DwmExtendFrameIntoClientArea); fire_dw32_proc(w.dwm, "DwmEnableBlurBehindWindow", &w.DwmEnableBlurBehindWindow);
        w.ole = LoadLibraryW(L"ole32.dll");
        fire_dw32_proc(w.ole, "OleInitialize", &w.OleInitialize); fire_dw32_proc(w.ole, "RegisterDragDrop", &w.RegisterDragDrop);
        fire_dw32_proc(w.ole, "RevokeDragDrop", &w.RevokeDragDrop); fire_dw32_proc(w.ole, "ReleaseStgMedium", &w.ReleaseStgMedium);
        w.ntdll = GetModuleHandleW(L"ntdll.dll");
        fire_dw32_proc(w.ntdll, "RtlGetVersion", &w.RtlGetVersion);
        w.user = GetModuleHandleW(L"user32.dll");
        fire_dw32_proc(w.user, "SetProcessDpiAwarenessContext", &w.SetProcessDpiAwarenessContext); fire_dw32_proc(w.user, "GetDpiForWindow", &w.GetDpiForWindow);
        fire_dw32_proc(w.user, "AdjustWindowRectExForDpi", &w.AdjustWindowRectExForDpi); fire_dw32_proc(w.user, "SetWindowCompositionAttribute", &w.SetWindowCompositionAttribute);
        fire_dw32_proc(w.user, "GetPointerType", &w.GetPointerType);
        if (w.RtlGetVersion != NULL) { FireW32OsVersion v; memset(&v, 0, sizeof v); v.size = sizeof v; if (w.RtlGetVersion(&v) == 0) w.build = v.major >= 10 ? v.build : 0; }
        /* sizes in pixels of the screen, per monitor (before the first window; a process that already chose - spark - keeps its choice) */
        if (w.SetProcessDpiAwarenessContext != NULL) w.SetProcessDpiAwarenessContext((HANDLE)(LONG_PTR)-4);   /* DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2 */
        else SetProcessDPIAware();
    }
    return &w;
}

static int fire_dw32_available(void) { return 1; }
static void fire_dw32_threadDone(void) {}

/* ---- OLE: what other programs drop (IDropTarget, in C) ---- */
typedef struct FireW32DropTarget FireW32DropTarget;
typedef struct FireW32DropVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(FireW32DropTarget*, const FireOleGuid*, void**);
    ULONG (STDMETHODCALLTYPE *AddRef)(FireW32DropTarget*);
    ULONG (STDMETHODCALLTYPE *Release)(FireW32DropTarget*);
    HRESULT (STDMETHODCALLTYPE *DragEnter)(FireW32DropTarget*, void*, DWORD, POINTL, DWORD*);
    HRESULT (STDMETHODCALLTYPE *DragOver)(FireW32DropTarget*, DWORD, POINTL, DWORD*);
    HRESULT (STDMETHODCALLTYPE *DragLeave)(FireW32DropTarget*);
    HRESULT (STDMETHODCALLTYPE *Drop)(FireW32DropTarget*, void*, DWORD, POINTL, DWORD*);
} FireW32DropVtbl;
/* (the methods of IDataObject this calls: GetData and QueryGetData, slots 3 and 5 after IUnknown's three) */
typedef struct FireW32DataObjVtbl {
    void* qi; void* addRef; void* release;
    HRESULT (STDMETHODCALLTYPE *GetData)(void*, FireOleFormat*, FireOleMedium*);
    void* getDataHere;
    HRESULT (STDMETHODCALLTYPE *QueryGetData)(void*, FireOleFormat*);
} FireW32DataObjVtbl;

struct FireDw32Window;
struct FireW32DropTarget { const FireW32DropVtbl* vtbl; LONG refs; struct FireDw32Window* w; int accept; };

typedef struct FireDw32Window {
    HWND hwnd;
    int dark;                     /* Window.Dark: 0 as the system, 1 light, 2 dark */
    int winW, winH;
    int vsync, touchMouse, cursor, closed, direct, backdrop;
    double scale;
    double lastFrame, lastShown;   /* (lastShown: the last frame DirectComposition got) */
    BITMAPINFO bmi;
    uint32_t* bgra; size_t bgraCap;
    int bgraW, bgraH, bgraBackdrop;   /* what `bgra` holds (an area is only converted into the same) */
    int mods;
    int textX, textY, textW, textH, composing;
    WCHAR highSurrogate;
    int tracking;          /* TrackMouseEvent is on - 1 for the client area, 2 for the non-client part (the own title bar): its leave will come */
    int inside;            /* the pointer is over the program's part of the window (MOUSE_ENTER was said, MOUSE_LEAVE not yet) */
    int touchMouseFinger;  /* (pointer id + 1 of the finger that Windows makes the mouse of) */
    FireW32DropTarget drop;
    int oleDrop;
    FireDisplayQueue queue;
    FireDcompWindow dc;    /* DirectComposition (dc.on: the window shows its frames that way) */
    WCHAR* title;          /* (to make the window anew) */
    int askedBackdrop;     /* what the program asked for behind the window (made anew: asked again) */
    int style;             /* Window.Frameless / TopMost / not ShowInTaskbar (FIRE_STYLE_*; made anew: given again) */
    HICON icon;            /* Window.SetIcon (NULL: the program's own); given again to a window made anew */
    RECT* inputRects; int inputCount;   /* Window.ClickThrough: the window region (client pixels; inputCount -1: the whole window); given again to a window made anew */
    int fullscreen;        /* Window.Fullscreen: a popup over the monitor of the window */
    WINDOWPLACEMENT fsPlace;   /* where it was before (length 0: not known) */
    int fsSizeW, fsSizeH;  /* a size the program asked for in full screen (0: none) - given afterwards */
    int caption[FIRE_CAPTION_MAX * 5], captionCount;   /* Window.SetTitleBarAreas (FIRE_STYLE_CUSTOMCAPTION): kind, x, y, w, h in framebuffer pixels */
    int fbW, fbH;          /* the size of the last frame (the framebuffer: the areas of the title bar are in its pixels) */
    int startPos, startX, startY, startState;   /* before it opens (Window.StartupPosition): where its frame goes (startPos 0: where Windows puts it) and how it shows */
    WCHAR* cls;            /* Window.WindowClass as the AppUserModelID of the window (NULL: none - the program's own identity); given again to a window made anew */
    HWND owner;            /* Window.Owner: the window it is owned by (NULL: none) - it stays above it, has no button of its own in the task bar */
    HWND topFront;         /* Window.TopMost: the window in front when the order was last looked at (fire_dw32_keepOnTop) */
    int ownerModal, ownerDisabled;   /* modal (Show(true)): the owner is disabled while the window is open (ownerDisabled: by us, enabled again on close) */
    /* Window.AutoResize = Fluent (fire_display_setLive): while the user drags the edge Windows runs a loop of its own inside DispatchMessage; from its messages (WM_SIZE
     * and a timer) the program gets cycles - liveFn(liveCtx) - so that it keeps drawing. liveSizing: that loop is on and it is a resize (WM_SIZING came); liveBusy: liveFn
     * runs now (the pump it calls fetches no messages); liveLast: when it ran last (seconds). */
    void (*liveFn)(void*); void* liveCtx;
    int liveMove, liveSizing, liveBusy;
    double liveLast;
    /* Window.Resizable = false (fixedSize: no sizing border, no maximize box) and Window.MinWidth ... MaxHeight (the content, as SetSize counts it; 0: no limit) -
     * WM_GETMINMAXINFO gives them to Windows as the sizes of the whole window */
    int fixedSize, limMinW, limMinH, limMaxW, limMaxH;
} FireDw32Window;

static void fire_dw32_outer(FireDw32Window* w, int width, int height, int* ow, int* oh);
/* A client size kept inside Window.MinWidth ... MaxHeight (the largest first: the smallest wins). */
static void fire_dw32_clamp(const FireDw32Window* w, int* width, int* height) {
    if (w->limMaxW > 0 && *width > w->limMaxW) *width = w->limMaxW;
    if (w->limMaxH > 0 && *height > w->limMaxH) *height = w->limMaxH;
    if (w->limMinW > 0 && *width < w->limMinW) *width = w->limMinW;
    if (w->limMinH > 0 && *height < w->limMinH) *height = w->limMinH;
}

/* The id of the timer that keeps the program cycling while the user holds the edge without moving the mouse (an animation goes on). */
#define FIRE_DW32_LIVE_TIMER 0x4651

/* The window style for w->style: a popup without frame and title bar, or the usual window - also for a title bar of the program's own (CUSTOMCAPTION: the
 * frame stays, WM_NCCALCSIZE gives its caption to the client area); without the boxes of the buttons the window does not offer (they also rule Win+Up,
 * the double click on the caption and the snap layouts). */
static int fire_dw32_custom(const FireDw32Window* w) { return (w->style & FIRE_STYLE_CUSTOMCAPTION) && !w->fullscreen; }
/* An own title bar over what the desktop shows behind the window (a backdrop: the frame is extended into the whole client area, or the client area is
 * translucent): DWM would draw its caption buttons - minimize, maximize, close - at the top right under the program's bar, and they shine through it.
 * DWM draws them only for a window with a window menu (WS_SYSMENU: the buttons go with the system menu - The Old New Thing, 2026-09-11), so such a window
 * has none; the style keeps everything else (snapping, the snap layouts over HTMAXBUTTON, the animations, the shadow) - what Firefox does for its own
 * title bar over Mica (Mozilla bug 1934040). The window menu is then the program's: fire_dw32_windowMenu on Alt+Space, a right click on the caption and
 * the task bar's request. (SetWindowThemeAttribute with WTNCA_NOSYSMENU was not taken: it is documented only for the menu of the icon, not for DWM's
 * buttons over an extended frame; an opaque strip under the buttons would cover the material.) */
static int fire_dw32_noSysMenu(const FireDw32Window* w) { return fire_dw32_custom(w) && w->askedBackdrop > FIRE_BACKDROP_NONE; }
static DWORD fire_dw32_styleBits(const FireDw32Window* w) {
    DWORD bits;
    if (w->fullscreen) return WS_POPUP;   /* (full screen: no frame, over the monitor) */
    if (w->style & FIRE_STYLE_CUSTOMCAPTION) bits = WS_OVERLAPPEDWINDOW;
    else bits = (w->style & FIRE_STYLE_FRAMELESS) ? (WS_POPUP | WS_MINIMIZEBOX) : WS_OVERLAPPEDWINDOW;
    if (w->style & FIRE_STYLE_NOMINIMIZE) bits &= ~(DWORD)WS_MINIMIZEBOX;
    if (w->style & FIRE_STYLE_NOMAXIMIZE) bits &= ~(DWORD)WS_MAXIMIZEBOX;
    if (w->fixedSize) bits &= ~(DWORD)(WS_THICKFRAME | WS_MAXIMIZEBOX);   /* (Window.Resizable = false: the edges and the box that grow the window go) */
    if (fire_dw32_noSysMenu(w)) bits &= ~(DWORD)WS_SYSMENU;
    return bits;
}

static ULONG STDMETHODCALLTYPE fire_dw32_dropAddRef(FireW32DropTarget* t) { return (ULONG)InterlockedIncrement(&t->refs); }
static ULONG STDMETHODCALLTYPE fire_dw32_dropRelease(FireW32DropTarget* t) { return (ULONG)InterlockedDecrement(&t->refs); }   /* (it lives in the window) */
static HRESULT STDMETHODCALLTYPE fire_dw32_dropQI(FireW32DropTarget* t, const FireOleGuid* iid, void** out) {
    /* IUnknown {00000000-0000-0000-C000-000000000046}, IDropTarget {00000122-0000-0000-C000-000000000046} */
    if (iid->d2 == 0 && iid->d3 == 0 && iid->d4[0] == 0xC0 && (iid->d1 == 0 || iid->d1 == 0x122)) { *out = t; fire_dw32_dropAddRef(t); return S_OK; }
    *out = NULL;
    return E_NOINTERFACE;
}
static int fire_dw32_dataHas(void* data, WORD format) {
    FireOleFormat f;
    f.cfFormat = format; f.ptd = NULL; f.dwAspect = 1 /* DVASPECT_CONTENT */; f.lindex = -1; f.tymed = 1 /* TYMED_HGLOBAL */;
    return (*(const FireW32DataObjVtbl**)data)->QueryGetData(data, &f) == S_OK;
}
static void fire_dw32_clientPoint(FireDw32Window* w, POINTL pt, float* x, float* y) {
    POINT p;
    p.x = pt.x; p.y = pt.y;
    ScreenToClient(w->hwnd, &p);
    *x = (float)p.x; *y = (float)p.y;
}
static HRESULT STDMETHODCALLTYPE fire_dw32_dragEnter(FireW32DropTarget* t, void* data, DWORD keys, POINTL pt, DWORD* effect) {
    float x, y;
    (void)keys;
    t->accept = data != NULL && (fire_dw32_dataHas(data, CF_HDROP) || fire_dw32_dataHas(data, CF_UNICODETEXT));
    *effect = t->accept ? 1 /* DROPEFFECT_COPY */ : 0;
    if (t->accept) { fire_dw32_clientPoint(t->w, pt, &x, &y); fire_display_dropHover(&t->w->queue, x, y); }
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE fire_dw32_dragOver(FireW32DropTarget* t, DWORD keys, POINTL pt, DWORD* effect) {
    float x, y;
    (void)keys;
    *effect = t->accept ? 1 : 0;
    if (t->accept) { fire_dw32_clientPoint(t->w, pt, &x, &y); fire_display_dropHover(&t->w->queue, x, y); }
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE fire_dw32_dragLeave(FireW32DropTarget* t) { fire_display_dropLeave(&t->w->queue); return S_OK; }

/* The paths of a DROPFILES block (CF_HDROP), one per line (malloc, UTF-8; NULL: none). */
static char* fire_dw32_hdropPaths(const unsigned char* drop, SIZE_T total) {
    char* paths = NULL;
    DWORD offset;
    BOOL wide;
    if (drop == NULL || total < 20) return NULL;
    offset = *(const DWORD*)drop;          /* DROPFILES.pFiles */
    wide = *(const BOOL*)(drop + 16);      /* DROPFILES.fWide */
    if (offset < 20 || offset >= total) return NULL;
    if (wide) {
        const WCHAR* p = (const WCHAR*)(const void*)(drop + offset);
        const WCHAR* end = (const WCHAR*)(const void*)(drop + total);
        while (p < end && *p) {
            int len = 0;
            char* line;
            while (p + len < end && p[len]) len++;
            line = fire_display_utf16To8((const uint16_t*)p, (size_t)len);
            if (line != NULL) { paths = fire_display_addLine(paths, line, strlen(line)); free(line); }
            p += len + 1;
        }
    } else {
        const char* p = (const char*)(drop + offset);
        const char* end = (const char*)(drop + total);
        while (p < end && *p) {
            size_t len = 0;
            while (p + len < end && p[len]) len++;
            paths = fire_display_addLine(paths, p, len);
            p += len + 1;
        }
    }
    return paths;
}

static HRESULT STDMETHODCALLTYPE fire_dw32_dropDrop(FireW32DropTarget* t, void* data, DWORD keys, POINTL pt, DWORD* effect) {
    FireW32* lib = fire_dw32_lib();
    FireOleFormat f;
    FireOleMedium m;
    float x, y;
    (void)keys;
    fire_dw32_clientPoint(t->w, pt, &x, &y);
    *effect = 0;
    f.ptd = NULL; f.dwAspect = 1; f.lindex = -1; f.tymed = 1;
    f.cfFormat = CF_HDROP;
    memset(&m, 0, sizeof m);
    if (data != NULL && (*(const FireW32DataObjVtbl**)data)->GetData(data, &f, &m) == S_OK) {
        const unsigned char* p = (const unsigned char*)GlobalLock(m.hGlobal);
        char* paths = fire_dw32_hdropPaths(p, GlobalSize(m.hGlobal));
        GlobalUnlock(m.hGlobal);
        if (lib->ReleaseStgMedium) lib->ReleaseStgMedium(&m);
        if (paths != NULL) { fire_display_dropFile(&t->w->queue, paths, strlen(paths)); free(paths); *effect = 1; }
    }
    f.cfFormat = CF_UNICODETEXT;
    memset(&m, 0, sizeof m);
    if (*effect == 0 && data != NULL && (*(const FireW32DataObjVtbl**)data)->GetData(data, &f, &m) == S_OK) {
        const WCHAR* s = (const WCHAR*)GlobalLock(m.hGlobal);
        if (s != NULL) {
            size_t n = 0, max = GlobalSize(m.hGlobal) / 2;
            char* text;
            while (n < max && s[n]) n++;
            text = fire_display_utf16To8((const uint16_t*)s, n);
            if (text != NULL) { fire_display_dropText(&t->w->queue, text, strlen(text)); free(text); *effect = 1; }
        }
        GlobalUnlock(m.hGlobal);
        if (lib->ReleaseStgMedium) lib->ReleaseStgMedium(&m);
    }
    fire_display_dropDone(&t->w->queue, x, y);
    return S_OK;
}
static const FireW32DropVtbl fire_dw32DropVtbl = { fire_dw32_dropQI, fire_dw32_dropAddRef, fire_dw32_dropRelease, fire_dw32_dragEnter, fire_dw32_dragOver, fire_dw32_dragLeave, fire_dw32_dropDrop };

/* ---- the window ---- */
static void fire_dw32_init(FireDw32Window* w) {
    memset(w, 0, sizeof *w);
    w->vsync = 1; w->touchMouse = 1; w->cursor = 0; w->scale = 1.0;
}

static double fire_dw32_now(void) {
    static LARGE_INTEGER freq;
    LARGE_INTEGER c;
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&c);
    return (double)c.QuadPart / (double)freq.QuadPart;
}

/* The modifiers that are down now (the left and right keys apart; the locks). */
static int fire_dw32_mods(void) {
    int m = 0;
    if (GetKeyState(VK_LSHIFT) & 0x8000) m |= FIRE_MOD_LSHIFT;
    if (GetKeyState(VK_RSHIFT) & 0x8000) m |= FIRE_MOD_RSHIFT;
    if (GetKeyState(VK_LCONTROL) & 0x8000) m |= FIRE_MOD_LCTRL;
    if (GetKeyState(VK_RCONTROL) & 0x8000) m |= FIRE_MOD_RCTRL;
    if (GetKeyState(VK_LMENU) & 0x8000) m |= FIRE_MOD_LALT;
    if (GetKeyState(VK_RMENU) & 0x8000) m |= FIRE_MOD_RALT;
    if (GetKeyState(VK_LWIN) & 0x8000) m |= FIRE_MOD_LGUI;
    if (GetKeyState(VK_RWIN) & 0x8000) m |= FIRE_MOD_RGUI;
    if (GetKeyState(VK_CAPITAL) & 1) m |= FIRE_MOD_CAPS;
    if (GetKeyState(VK_NUMLOCK) & 1) m |= FIRE_MOD_NUM;
    if (GetKeyState(VK_SCROLL) & 1) m |= FIRE_MOD_SCROLL;
    return m;
}

static void fire_dw32_imePlace(FireDw32Window* w) {
    FireW32* lib = fire_dw32_lib();
    HANDLE ime;
    if (lib->ImmGetContext == NULL || w->hwnd == NULL) return;
    ime = lib->ImmGetContext(w->hwnd);
    if (ime == NULL) return;
    if (lib->ImmSetCompositionWindow) {
        FireW32CompForm f;
        f.dwStyle = 0x0002;   /* CFS_POINT */
        f.ptCurrentPos.x = w->textX; f.ptCurrentPos.y = w->textY;
        SetRect(&f.rcArea, 0, 0, 0, 0);
        lib->ImmSetCompositionWindow(ime, &f);
    }
    if (lib->ImmSetCandidateWindow) {
        FireW32CandForm c;
        c.dwIndex = 0; c.dwStyle = 0x0080;   /* CFS_EXCLUDE: below the text cursor, not over it */
        c.ptCurrentPos.x = w->textX; c.ptCurrentPos.y = w->textY;
        SetRect(&c.rcArea, w->textX, w->textY, w->textX + (w->textW > 0 ? w->textW : 1), w->textY + (w->textH > 0 ? w->textH : 16));
        lib->ImmSetCandidateWindow(ime, &c);
    }
    lib->ImmReleaseContext(w->hwnd, ime);
}

/* The composition (GCS_COMPSTR) or the result (GCS_RESULTSTR) as UTF-8 (malloc; NULL: none). */
static char* fire_dw32_imeString(HWND hwnd, DWORD which, int* cursor) {
    FireW32* lib = fire_dw32_lib();
    HANDLE ime = lib->ImmGetContext ? lib->ImmGetContext(hwnd) : NULL;
    char* out = NULL;
    if (ime == NULL) return NULL;
    {
        LONG bytes = lib->ImmGetCompositionStringW(ime, which, NULL, 0);
        if (bytes > 0) {
            WCHAR* s = (WCHAR*)malloc((size_t)bytes + 2);
            if (s != NULL) {
                lib->ImmGetCompositionStringW(ime, which, s, (DWORD)bytes);
                out = fire_display_utf16To8((const uint16_t*)s, (size_t)bytes / 2);
                if (cursor != NULL) {
                    /* (the cursor in UTF-16 units: in characters for the program) */
                    LONG pos = lib->ImmGetCompositionStringW(ime, 0x0080 /* GCS_CURSORPOS */, NULL, 0), k;
                    int chars = 0;
                    for (k = 0; k < pos && k < bytes / 2; k++) if (!(s[k] >= 0xDC00 && s[k] <= 0xDFFF)) chars++;
                    *cursor = chars;
                }
                free(s);
            }
        }
    }
    lib->ImmReleaseContext(hwnd, ime);
    return out;
}

/* ---- a title bar of the program's own (FIRE_STYLE_CUSTOMCAPTION) ----
 * The window keeps WS_OVERLAPPEDWINDOW - Windows still resizes it at its edges, snaps it, animates it, gives it its shadow and maximizes it into the work area -,
 * but WM_NCCALCSIZE hands the caption to the client area: the program draws its title bar there, as high as it likes, also maximized (a maximized window
 * reaches beyond the monitor by the thickness of its frame: that part stays outside the client area, so nothing of the bar is cut off). WM_NCHITTEST says
 * what a point is from the areas the program gave (fire_dw32_setCaption): the caption (HTCAPTION: Windows moves the window, snaps it, maximizes on a double
 * click and opens the window menu on a right click), the buttons (HTMINBUTTON, HTMAXBUTTON - Windows 11 shows its snap layouts over it -, HTCLOSE), else the
 * client; the top edge of a window that is not maximized resizes. The mouse over the buttons comes as non-client messages: they go to the program as its own
 * moves and clicks (it draws and runs the buttons), Windows' old buttons are never drawn. */
static int fire_dw32_frameY(FireDw32Window* w) {
    int f = GetSystemMetrics(SM_CYFRAME) + GetSystemMetrics(92 /* SM_CXPADDEDBORDER */);
    FireW32* lib = fire_dw32_lib();
    /* (per monitor: the system's metric scaled to the window's DPI) */
    if (lib->GetDpiForWindow != NULL && w->hwnd != NULL) {
        UINT dpi = lib->GetDpiForWindow(w->hwnd);
        HDC dc = GetDC(NULL);
        int sys = dc != NULL ? GetDeviceCaps(dc, LOGPIXELSY) : 96;
        if (dc != NULL) ReleaseDC(NULL, dc);
        if (dpi > 0 && sys > 0) f = MulDiv(f, (int)dpi, sys);
    }
    return f;
}
/* What the point (client pixels) of the own title bar is: HTCAPTION, HTMINBUTTON, HTMAXBUTTON, HTCLOSE or HTCLIENT (the last area that holds it). */
static LRESULT fire_dw32_captionHit(FireDw32Window* w, int cx, int cy) {
    static const LRESULT codes[5] = { HTCLIENT, HTCAPTION, HTMINBUTTON, HTMAXBUTTON, HTCLOSE };
    int fbW = w->fbW, fbH = w->fbH, i;
    int x = cx, y = cy;
    if (fbW > 0 && fbH > 0 && w->winW > 0 && w->winH > 0) { x = MulDiv(cx, fbW, w->winW); y = MulDiv(cy, fbH, w->winH); }
    for (i = w->captionCount - 1; i >= 0; i--) {
        const int* a = &w->caption[i * 5];
        if (x >= a[1] && y >= a[2] && x < a[1] + a[3] && y < a[2] + a[4]) return codes[a[0] >= 0 && a[0] <= 4 ? a[0] : 0];
    }
    return HTCLIENT;
}
static int fire_dw32_isCaptionButton(WPARAM ht) { return ht == HTMINBUTTON || ht == HTMAXBUTTON || ht == HTCLOSE; }

/* The pointer and the program: Windows tracks the client area and the non-client part apart (TrackMouseEvent, TME_NONCLIENT), one at a time - a move from
 * the client area onto the own title bar ends the tracking of the client area (WM_MOUSELEAVE) and the other way round (WM_NCMOUSELEAVE). The program hears
 * MOUSE_ENTER once when the pointer comes and MOUSE_LEAVE once when it leaves its part of the window (the client area and the own title bar together),
 * not at each change between the two. */
static void fire_dw32_track(FireDw32Window* w, int nonClient) {
    int want = nonClient ? 2 : 1;
    if (w->tracking != want) {
        TRACKMOUSEEVENT t;
        t.cbSize = sizeof t; t.dwFlags = TME_LEAVE | (nonClient ? 0x10u /* TME_NONCLIENT */ : 0u); t.hwndTrack = w->hwnd; t.dwHoverTime = 0;
        if (TrackMouseEvent(&t)) w->tracking = want;
    }
    if (!w->inside) { w->inside = 1; fire_display_queueSimple(&w->queue, FIRE_EV_MOUSE_ENTER); }
}
/* A tracking ended (WM_MOUSELEAVE, WM_NCMOUSELEAVE): a leave for the program, unless the pointer only went over to the other part of an own title bar's
 * window (its next move tracks that part). */
static void fire_dw32_left(FireDw32Window* w) {
    POINT p;
    if (!w->inside) return;
    if (fire_dw32_custom(w) && GetCursorPos(&p) && WindowFromPoint(p) == w->hwnd) {
        LRESULT ht = SendMessageW(w->hwnd, WM_NCHITTEST, 0, MAKELPARAM((WORD)p.x, (WORD)p.y));
        if (ht == HTCLIENT || ht == HTCAPTION || fire_dw32_isCaptionButton((WPARAM)ht)) return;
    }
    w->inside = 0;
    fire_display_queueSimple(&w->queue, FIRE_EV_MOUSE_LEAVE);
}

/* The window menu of a window without WS_SYSMENU (fire_dw32_noSysMenu) at (x, y) on the screen: Windows' own menu of the window, its entries greyed as
 * Windows greys them; the chosen command goes to the window as if the menu were Windows' (WM_SYSCOMMAND). */
static void fire_dw32_windowMenu(FireDw32Window* w, int x, int y) {
    HMENU m = GetSystemMenu(w->hwnd, FALSE);
    LONG_PTR style = GetWindowLongPtrW(w->hwnd, GWL_STYLE);
    int zoomed = IsZoomed(w->hwnd) != 0, iconic = IsIconic(w->hwnd) != 0;
    UINT cmd;
    if (m == NULL) return;
    EnableMenuItem(m, SC_RESTORE, MF_BYCOMMAND | ((zoomed || iconic) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, SC_MOVE, MF_BYCOMMAND | ((!zoomed && !iconic) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, SC_SIZE, MF_BYCOMMAND | ((!zoomed && !iconic && (style & WS_THICKFRAME)) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, SC_MINIMIZE, MF_BYCOMMAND | ((!iconic && (style & WS_MINIMIZEBOX)) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, SC_MAXIMIZE, MF_BYCOMMAND | ((!zoomed && (style & WS_MAXIMIZEBOX)) ? MF_ENABLED : MF_GRAYED));
    EnableMenuItem(m, SC_CLOSE, MF_BYCOMMAND | ((w->style & FIRE_STYLE_NOCLOSE) ? MF_GRAYED : MF_ENABLED));
    SetMenuDefaultItem(m, SC_CLOSE, FALSE);
    cmd = (UINT)TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_NONOTIFY, x, y, 0, w->hwnd, NULL);
    if (cmd != 0) PostMessageW(w->hwnd, WM_SYSCOMMAND, (WPARAM)cmd, 0);
}

/* A cycle for the program from inside the loop Windows runs while the user drags the edge of the window (Window.AutoResize = Fluent): at most about 60 times a second,
 * never from inside itself. liveFn (the bridge) hands the resize to the program, lets it draw and shows its frame - fire_dw32_pump meanwhile takes what the window
 * procedure has queued and fetches no messages: the loop of Windows keeps them. */
static void fire_dw32_live(FireDw32Window* w) {
    double now;
    if (w->liveFn == NULL || !w->liveSizing || w->liveBusy) return;
    now = fire_dw32_now();
    if (w->liveLast > 0 && now - w->liveLast < 0.012) return;
    w->liveBusy = 1;
    w->liveFn(w->liveCtx);
    w->liveBusy = 0;
    w->liveLast = fire_dw32_now();
}

static void fire_dw32_darkTitle(FireDw32Window* w);
static LRESULT CALLBACK fire_dw32_wndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    FireDw32Window* w = (FireDw32Window*)(LONG_PTR)GetWindowLongPtrW(hwnd, GWLP_USERDATA);
    if (w == NULL) {
        if (msg == WM_NCCREATE) {
            CREATESTRUCTW* cs = (CREATESTRUCTW*)lp;
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, (LONG_PTR)cs->lpCreateParams);
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
    switch (msg) {
        case WM_CLOSE: fire_display_queueSimple(&w->queue, FIRE_EV_CLOSE_REQUEST); return 0;
        case WM_DESTROY: w->closed = 1; return 0;
        case WM_ERASEBKGND: return 1;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC dc = BeginPaint(hwnd, &ps);
            if (w->bgra != NULL && !w->direct && !w->dc.on)
                StretchDIBits(dc, 0, 0, w->winW, w->winH, 0, 0, w->bmi.bmiHeader.biWidth, -w->bmi.bmiHeader.biHeight, w->bgra, &w->bmi, DIB_RGB_COLORS, SRCCOPY);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_SIZE:
            if (wp != SIZE_MINIMIZED) {
                int cw = (int)(short)LOWORD(lp), ch = (int)(short)HIWORD(lp);
                if (cw > 0 && ch > 0 && (cw != w->winW || ch != w->winH)) { w->winW = cw; w->winH = ch; fire_display_queueResize(&w->queue, cw, ch); }
            }
            fire_dw32_live(w);
            return 0;
        case WM_GETMINMAXINFO:
            /* Window.MinWidth ... MaxHeight: the smallest and the largest size of the whole window the user may drag it to (and that a maximized window gets); full screen
             * is the program's own business */
            if (!w->fullscreen && (w->limMinW > 0 || w->limMinH > 0 || w->limMaxW > 0 || w->limMaxH > 0)) {
                MINMAXINFO* mm = (MINMAXINFO*)lp;
                int ow, oh;
                fire_dw32_outer(w, w->limMinW > 0 ? w->limMinW : 1, w->limMinH > 0 ? w->limMinH : 1, &ow, &oh);
                if (w->limMinW > 0) mm->ptMinTrackSize.x = ow;
                if (w->limMinH > 0) mm->ptMinTrackSize.y = oh;
                fire_dw32_outer(w, w->limMaxW > 0 ? w->limMaxW : 1, w->limMaxH > 0 ? w->limMaxH : 1, &ow, &oh);
                if (w->limMaxW > 0) { mm->ptMaxTrackSize.x = ow; if (mm->ptMaxSize.x > ow) mm->ptMaxSize.x = ow; }
                if (w->limMaxH > 0) { mm->ptMaxTrackSize.y = oh; if (mm->ptMaxSize.y > oh) mm->ptMaxSize.y = oh; }
                return 0;
            }
            break;
        case WM_ENTERSIZEMOVE: w->liveMove = 1; w->liveSizing = 0; break;
        case WM_SIZING:
            /* (only a resize: moving the window does not send it) */
            if (w->liveMove && !w->liveSizing && w->liveFn != NULL) { w->liveSizing = 1; SetTimer(hwnd, FIRE_DW32_LIVE_TIMER, 16, NULL); }
            break;
        case WM_EXITSIZEMOVE:
            if (w->liveSizing) KillTimer(hwnd, FIRE_DW32_LIVE_TIMER);
            w->liveMove = 0; w->liveSizing = 0;
            break;
        case WM_TIMER:
            if (wp == FIRE_DW32_LIVE_TIMER) { fire_dw32_live(w); return 0; }
            break;
        case WM_SETTINGCHANGE:   /* (the system went light or dark: the frame of a window that does not say which it is follows) */
            if (w->dark == 0) fire_dw32_darkTitle(w);
            break;
        case 0x02E0: {   /* WM_DPICHANGED: the new scale, and the size Windows suggests for it */
            RECT* r = (RECT*)lp;
            w->scale = LOWORD(wp) / 96.0;
            fire_display_queueScale(&w->queue, w->scale);
            SetWindowPos(hwnd, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_SETFOCUS: fire_display_queueSimple(&w->queue, FIRE_EV_FOCUS_GAINED); return 0;
        case WM_KILLFOCUS: w->mods = 0; fire_display_queueSimple(&w->queue, FIRE_EV_FOCUS_LOST); return 0;
        case WM_SETCURSOR:
            if (LOWORD(lp) == HTCLIENT) {
                /* IDC_ARROW, IBEAM, WAIT, CROSS, APPSTARTING, SIZENWSE, SIZENESW, SIZEWE, SIZENS, SIZEALL, NO, HAND (the numbers: windows.h names them as char* without UNICODE) */
                static const WORD ids[FIRE_CURSOR_COUNT] = { 32512, 32513, 32514, 32515, 32650, 32642, 32643, 32644, 32645, 32646, 32648, 32649 };
                SetCursor(LoadCursorW(NULL, MAKEINTRESOURCEW(ids[w->cursor >= 0 && w->cursor < FIRE_CURSOR_COUNT ? w->cursor : 0])));
                return TRUE;
            }
            break;
        case WM_KEYDOWN: case WM_SYSKEYDOWN: case WM_KEYUP: case WM_SYSKEYUP: {
            int down = msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN;
            int sc = fire_key_fromWin32((unsigned)((lp >> 16) & 0xFF), (int)((lp >> 24) & 1));
            UINT ch;
            if (sc == FIRE_SC_UNKNOWN) {
                /* (keys without a scan code of their own: by their virtual key) */
                switch (wp) {
                    case VK_PAUSE: sc = FIRE_SC_PAUSE; break;
                    case VK_SNAPSHOT: sc = FIRE_SC_PRINTSCREEN; break;
                    default: break;
                }
            }
            ch = MapVirtualKeyW((UINT)wp, 2 /* MAPVK_VK_TO_CHAR */) & 0x7FFFu;
            fire_display_queueKey(&w->queue, down, fire_key_code(sc, ch), sc, fire_dw32_mods(), down && (lp & 0x40000000) != 0);
            /* (Alt+F4 and the menu of the window stay Windows'; F10 alone does not open the menu) */
            if (msg == WM_SYSKEYDOWN && wp == VK_F4) break;
            if (wp == VK_F10 || wp == VK_MENU) return 0;
            if (msg == WM_SYSKEYDOWN || msg == WM_SYSKEYUP) break;
            return 0;
        }
        case WM_CHAR: case WM_SYSCHAR: {
            WCHAR c = (WCHAR)wp;
            if (c >= 0xD800 && c <= 0xDBFF) { w->highSurrogate = c; return 0; }
            if (c >= 0xDC00 && c <= 0xDFFF && w->highSurrogate) {
                uint32_t cp = 0x10000u + (((uint32_t)w->highSurrogate - 0xD800u) << 10) + ((uint32_t)c - 0xDC00u);
                w->highSurrogate = 0;
                fire_display_queueCodepoint(&w->queue, cp);
                return 0;
            }
            w->highSurrogate = 0;
            if (c >= 32 && c != 127) fire_display_queueCodepoint(&w->queue, c);
            if (msg == WM_SYSCHAR) break;
            return 0;
        }
        case WM_IME_SETCONTEXT:
            /* the program draws the composition itself */
            lp &= ~(LPARAM)0x80000000;   /* ISC_SHOWUICOMPOSITIONWINDOW */
            return DefWindowProcW(hwnd, msg, wp, lp);
        case WM_IME_STARTCOMPOSITION: w->composing = 1; fire_dw32_imePlace(w); return 0;
        case WM_IME_COMPOSITION: {
            int cursor = 0;
            if (lp & 0x0800 /* GCS_RESULTSTR */) {
                char* done = fire_dw32_imeString(hwnd, 0x0800, NULL);
                if (done != NULL) { fire_display_queueText(&w->queue, done, strlen(done)); free(done); }
            }
            if (lp & 0x0008 /* GCS_COMPSTR */) {
                char* comp = fire_dw32_imeString(hwnd, 0x0008, &cursor);
                fire_display_queueEditing(&w->queue, comp, comp ? strlen(comp) : 0, cursor, 0);
                free(comp);
            } else if (lp & 0x0800) fire_display_queueEditing(&w->queue, NULL, 0, 0, 0);
            fire_dw32_imePlace(w);
            return 0;
        }
        case WM_IME_ENDCOMPOSITION: if (w->composing) fire_display_queueEditing(&w->queue, NULL, 0, 0, 0); w->composing = 0; return 0;
        case WM_MOUSEMOVE: case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_MBUTTONDOWN: case WM_MBUTTONUP:
        case WM_XBUTTONDOWN: case WM_XBUTTONUP: case WM_LBUTTONDBLCLK: case WM_RBUTTONDBLCLK: case WM_MBUTTONDBLCLK: case WM_XBUTTONDBLCLK: {
            float x = (float)(short)LOWORD(lp), y = (float)(short)HIWORD(lp);
            /* (a mouse message Windows made of a finger: only with TouchMouse) */
            if (!w->touchMouse && ((DWORD)GetMessageExtraInfo() & 0xFFFFFF80u) == 0xFF515780u) return 0;
            if (msg == WM_MOUSEMOVE) {
                fire_dw32_track(w, 0);
                fire_display_queueMotion(&w->queue, x, y);
            } else {
                int b = (msg == WM_LBUTTONDOWN || msg == WM_LBUTTONUP || msg == WM_LBUTTONDBLCLK) ? FIRE_BUTTON_LEFT
                      : (msg == WM_RBUTTONDOWN || msg == WM_RBUTTONUP || msg == WM_RBUTTONDBLCLK) ? FIRE_BUTTON_RIGHT
                      : (msg == WM_MBUTTONDOWN || msg == WM_MBUTTONUP || msg == WM_MBUTTONDBLCLK) ? FIRE_BUTTON_MIDDLE
                      : HIWORD(wp) == 1 ? FIRE_BUTTON_X1 : FIRE_BUTTON_X2;
                int down = msg != WM_LBUTTONUP && msg != WM_RBUTTONUP && msg != WM_MBUTTONUP && msg != WM_XBUTTONUP;
                fire_display_queueButton(&w->queue, down, b, x, y);
                if (down) SetCapture(hwnd); else if (w->queue.buttons == 0) ReleaseCapture();
            }
            return (msg == WM_XBUTTONDOWN || msg == WM_XBUTTONUP) ? TRUE : 0;
        }
        case WM_MOUSELEAVE: if (w->tracking == 1) w->tracking = 0; fire_dw32_left(w); return 0;
        case WM_NCCALCSIZE:
            if (wp && fire_dw32_custom(w)) {
                /* the frame at the sides and below as Windows makes it; the caption and the top edge are the client's (maximized: the part beyond the
                 * monitor is not) */
                NCCALCSIZE_PARAMS* p = (NCCALCSIZE_PARAMS*)lp;
                LONG top = p->rgrc[0].top;
                LRESULT r = DefWindowProcW(hwnd, msg, wp, lp);
                p->rgrc[0].top = top;
                if (IsZoomed(hwnd)) p->rgrc[0].top += fire_dw32_frameY(w);
                return r;
            }
            break;
        case WM_NCHITTEST:
            if (fire_dw32_custom(w)) {
                LRESULT d = DefWindowProcW(hwnd, msg, wp, lp);
                POINT p;
                RECT rc;
                int f;
                if (d != HTCLIENT) return d;   /* (the edges at the sides and below) */
                p.x = (short)LOWORD(lp); p.y = (short)HIWORD(lp);
                ScreenToClient(hwnd, &p);
                GetClientRect(hwnd, &rc);
                f = fire_dw32_frameY(w);
                if (!w->fixedSize && !IsZoomed(hwnd) && p.y >= 0 && p.y < f) {
                    if (p.x < f * 2) return HTTOPLEFT;
                    if (p.x >= rc.right - f * 2) return HTTOPRIGHT;
                    return HTTOP;
                }
                return fire_dw32_captionHit(w, p.x, p.y);
            }
            break;
        case WM_NCMOUSEMOVE: case WM_NCLBUTTONDOWN: case WM_NCLBUTTONUP: case WM_NCLBUTTONDBLCLK:
            /* the program's own buttons in the title bar: the moves and the left button go to the program, as over its client area; Windows does nothing with
             * them (it would draw its old buttons). Over the caption only the moves (the program's buttons lose their light), the rest is Windows' own. A press
             * on a button captures the mouse: the release comes wherever it is let go (WM_LBUTTONUP), the program's press never stays held. */
            if (fire_dw32_custom(w) && msg == WM_NCMOUSEMOVE) fire_dw32_track(w, 1);   /* (also over the edges: the leave comes when the pointer goes) */
            if (fire_dw32_custom(w) && (fire_dw32_isCaptionButton(wp) || (msg == WM_NCMOUSEMOVE && wp == HTCAPTION))) {
                POINT p;
                p.x = (short)LOWORD(lp); p.y = (short)HIWORD(lp);
                ScreenToClient(hwnd, &p);
                if (msg == WM_NCMOUSEMOVE) fire_display_queueMotion(&w->queue, (float)p.x, (float)p.y);
                else {
                    int down = msg != WM_NCLBUTTONUP;
                    fire_display_queueButton(&w->queue, down, FIRE_BUTTON_LEFT, (float)p.x, (float)p.y);
                    if (down) SetCapture(hwnd); else if (w->queue.buttons == 0) ReleaseCapture();
                }
                if (msg == WM_NCMOUSEMOVE && wp == HTCAPTION) break;
                return 0;
            }
            break;
        case WM_NCRBUTTONDOWN: case WM_NCRBUTTONUP:
            /* the own buttons: nothing of Windows (no old button drawn); the caption: the window menu - the program's when the window has no WS_SYSMENU */
            if (fire_dw32_custom(w) && fire_dw32_isCaptionButton(wp)) return 0;
            if (msg == WM_NCRBUTTONUP && wp == HTCAPTION && fire_dw32_noSysMenu(w)) { fire_dw32_windowMenu(w, (short)LOWORD(lp), (short)HIWORD(lp)); return 0; }
            break;
        case 0x0313:   /* (the task bar asks for the window menu - Shift and a right click on the window's button, its thumbnail; undocumented) */
            if (fire_dw32_noSysMenu(w)) { fire_dw32_windowMenu(w, (short)LOWORD(lp), (short)HIWORD(lp)); return 0; }
            break;
        case WM_SYSCOMMAND:
            /* CanClose false: neither Alt+F4 nor the task bar closes the window (also without a window menu whose Close is greyed) */
            if ((wp & 0xFFF0) == SC_CLOSE && (w->style & FIRE_STYLE_NOCLOSE)) return 0;
            if ((wp & 0xFFF0) == SC_KEYMENU && lp == ' ' && fire_dw32_noSysMenu(w)) {
                /* Alt+Space: the window menu at the top left of the window */
                POINT p;
                p.x = 0; p.y = 0;
                ClientToScreen(hwnd, &p);
                fire_dw32_windowMenu(w, p.x, p.y);
                return 0;
            }
            break;
        case 0x02A2:   /* WM_NCMOUSELEAVE */
            if (w->tracking == 2) w->tracking = 0;
            fire_dw32_left(w);
            break;
        case WM_MOUSEWHEEL: case 0x020E /* WM_MOUSEHWHEEL */: {
            POINT p;
            float notches = (float)(short)HIWORD(wp) / 120.0f;
            p.x = (short)LOWORD(lp); p.y = (short)HIWORD(lp);
            ScreenToClient(hwnd, &p);
            if (msg == WM_MOUSEWHEEL) fire_display_queueScroll(&w->queue, 0, notches, (float)p.x, (float)p.y);
            else fire_display_queueScroll(&w->queue, notches, 0, (float)p.x, (float)p.y);
            return 0;
        }
        case 0x0246: case 0x0245: case 0x0247: {   /* WM_POINTERDOWN, WM_POINTERUPDATE, WM_POINTERUP */
            FireW32* lib = fire_dw32_lib();
            UINT32 id = (UINT32)LOWORD(wp);
            DWORD type = 0;
            if (lib->GetPointerType != NULL && lib->GetPointerType(id, &type) && type == 2 /* PT_TOUCH */) {
                POINT p;
                int ev = msg == 0x0246 ? FIRE_EV_TOUCH_DOWN : msg == 0x0247 ? FIRE_EV_TOUCH_UP : FIRE_EV_TOUCH_MOVE;
                p.x = (short)LOWORD(lp); p.y = (short)HIWORD(lp);
                ScreenToClient(hwnd, &p);
                fire_display_queueTouch(&w->queue, ev, (long long)id, (float)p.x, (float)p.y, ev == FIRE_EV_TOUCH_UP ? 0.0f : 1.0f);
                /* Windows makes mouse messages of the first finger when the message goes on to it (TouchMouse); without, the finger is only a finger */
                if (w->touchMouse) break;
                return 0;
            }
            break;
        }
        default: break;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static const WCHAR* fire_dw32_class(void) {
    static int registered = 0;
    if (!registered) {
        WNDCLASSEXW wc;
        memset(&wc, 0, sizeof wc);
        wc.cbSize = sizeof wc;
        wc.style = CS_HREDRAW | CS_VREDRAW | CS_DBLCLKS;
        wc.lpfnWndProc = fire_dw32_wndProc;
        wc.hInstance = GetModuleHandleW(NULL);
        wc.hCursor = LoadCursorW(NULL, MAKEINTRESOURCEW(32512));   /* IDC_ARROW */
        wc.hIcon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(1));
        if (wc.hIcon == NULL) wc.hIcon = LoadIconW(NULL, MAKEINTRESOURCEW(32512));   /* IDI_APPLICATION */
        wc.lpszClassName = L"fireWindow";
        RegisterClassExW(&wc);
        registered = 1;
    }
    return L"fireWindow";
}

static WCHAR* fire_dw32_wide(const char* s) {
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    WCHAR* out = (WCHAR*)malloc(sizeof(WCHAR) * (size_t)(n > 0 ? n : 1));
    if (out == NULL) return NULL;
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s, -1, out, n); else out[0] = 0;
    return out;
}

/* The outer size of a window whose client area is width x height pixels (on the screen of the window). */
static void fire_dw32_outer(FireDw32Window* w, int width, int height, int* ow, int* oh) {
    FireW32* lib = fire_dw32_lib();
    RECT r;
    DWORD style = fire_dw32_styleBits(w);
    /* (an own title bar: the frame at the sides and below, no caption and no edge above - WM_NCCALCSIZE gives those to the client area. The style stays the
     * one of the window, with WS_CAPTION: WM_NCCALCSIZE asks DefWindowProc for the sides and the bottom with it, and AdjustWindowRect must give back the
     * same - without WS_CAPTION it leaves out the 1 pixel of the border (WS_BORDER) at each side, and every call - the first size, every SetStyle - made the
     * client area 2 x 1 pixels smaller than it was) */
    SetRect(&r, 0, 0, width, height);
    if (lib->AdjustWindowRectExForDpi != NULL && lib->GetDpiForWindow != NULL && w->hwnd != NULL) lib->AdjustWindowRectExForDpi(&r, style, FALSE, 0, lib->GetDpiForWindow(w->hwnd));
    else AdjustWindowRectEx(&r, style, FALSE, 0);
    if (fire_dw32_custom(w)) r.top = 0;
    *ow = r.right - r.left; *oh = r.bottom - r.top;
}

/* DWMWA_USE_IMMERSIVE_DARK_MODE: the title bar, the border, the system backdrop (Mica, acrylic) in the light or the dark variant - what the program shows
 * (Window.Dark), without that the mode of the system (Windows 10 20H1 and later: attribute 20; before: 19). */
static void fire_dw32_darkTitle(FireDw32Window* w) {
    FireW32* lib = fire_dw32_lib();
    FireSystemTheme t;
    BOOL dark;
    if (lib->DwmSetWindowAttribute == NULL || w->hwnd == NULL) return;
    if (w->dark != 0) dark = w->dark == 2 ? TRUE : FALSE;
    else { fire_display_systemTheme(&t); dark = t.dark ? TRUE : FALSE; }
    if (lib->DwmSetWindowAttribute(w->hwnd, 20, &dark, sizeof dark) != S_OK) lib->DwmSetWindowAttribute(w->hwnd, 19, &dark, sizeof dark);
}

static void fire_dw32_setDark(FireDw32Window* w, int dark) {
    if (w->dark == dark) return;
    w->dark = dark;
    fire_dw32_darkTitle(w);
}

/* ---- Window.WindowClass: the AppUserModelID of the window (the task bar groups windows by it) - the property store of the window (shell32
 *      SHGetPropertyStoreForWindow, PKEY_AppUserModel_ID), in C without the headers of the shell (TinyCC has none) ---- */
typedef struct FireW32PropKey { FireOleGuid fmtid; DWORD pid; } FireW32PropKey;
typedef struct FireW32PropVariant {
    unsigned short vt, r1, r2, r3;
    union { WCHAR* pwszVal; struct { ULONG n; void* p; } ca; double d; long long ll; } v;
} FireW32PropVariant;
typedef struct FireW32PropStore FireW32PropStore;
typedef struct FireW32PropStoreVtbl {
    HRESULT (STDMETHODCALLTYPE *QueryInterface)(FireW32PropStore*, const FireOleGuid*, void**);
    ULONG (STDMETHODCALLTYPE *AddRef)(FireW32PropStore*);
    ULONG (STDMETHODCALLTYPE *Release)(FireW32PropStore*);
    HRESULT (STDMETHODCALLTYPE *GetCount)(FireW32PropStore*, DWORD*);
    HRESULT (STDMETHODCALLTYPE *GetAt)(FireW32PropStore*, DWORD, FireW32PropKey*);
    HRESULT (STDMETHODCALLTYPE *GetValue)(FireW32PropStore*, const FireW32PropKey*, FireW32PropVariant*);
    HRESULT (STDMETHODCALLTYPE *SetValue)(FireW32PropStore*, const FireW32PropKey*, const FireW32PropVariant*);
    HRESULT (STDMETHODCALLTYPE *Commit)(FireW32PropStore*);
} FireW32PropStoreVtbl;
struct FireW32PropStore { const FireW32PropStoreVtbl* vtbl; };
/* (the window's own AppUserModelID; without one - cls NULL - it is taken away: the window has the identity of the program again) */
static void fire_dw32_applyClass(FireDw32Window* w) {
    static HRESULT (WINAPI *getStore)(HWND, const FireOleGuid*, void**);
    static int tried;
    static const FireOleGuid iidStore = { 0x886d8eeb, 0x8cf2, 0x4446, { 0x8d, 0x02, 0xcd, 0xba, 0x1d, 0xbd, 0xcf, 0x99 } };
    static const FireW32PropKey keyId = { { 0x9F4C2855, 0x9F79, 0x4B39, { 0xA8, 0xD0, 0xE1, 0xD4, 0x2D, 0xE1, 0xD5, 0xF3 } }, 5 };
    FireW32PropStore* store = NULL;
    FireW32PropVariant v;
    if (!tried) { tried = 1; fire_dw32_proc(LoadLibraryW(L"shell32.dll"), "SHGetPropertyStoreForWindow", &getStore); }
    if (getStore == NULL || w->hwnd == NULL) return;
    if (getStore(w->hwnd, &iidStore, (void**)&store) != S_OK || store == NULL) return;
    memset(&v, 0, sizeof v);
    if (w->cls != NULL && w->cls[0]) { v.vt = 31 /* VT_LPWSTR */; v.v.pwszVal = w->cls; }
    store->vtbl->SetValue(store, &keyId, &v);
    store->vtbl->Commit(store);
    store->vtbl->Release(store);
}
/* Window.WindowClass (UTF-8; "" or NULL: none). */
static void fire_dw32_setClass(FireDw32Window* w, const char* cls) {
    free(w->cls);
    w->cls = cls != NULL && cls[0] ? fire_dw32_wide(cls) : NULL;
    if (w->hwnd != NULL) fire_dw32_applyClass(w);
}
/* The owner takes input again (before the window goes: Windows then activates the owner, not another program). */
static void fire_dw32_releaseOwner(FireDw32Window* w) {
    if (w->ownerDisabled && w->owner != NULL && IsWindow(w->owner)) EnableWindow(w->owner, TRUE);
    w->ownerDisabled = 0;
}
/* A modal window that shows: its owner is disabled - a click on it, the task bar or Alt+Tab bring this window forward (and flash it), as with the dialogs of
 * Windows; it stays above its owner. */
static void fire_dw32_disableOwner(FireDw32Window* w) {
    if (!w->ownerModal || w->ownerDisabled || w->owner == NULL || w->hwnd == NULL || !IsWindow(w->owner)) return;
    EnableWindow(w->owner, FALSE);
    w->ownerDisabled = 1;
}
/* Window.Owner: an owned window (GWLP_HWNDPARENT - before it is made: CreateWindowEx gets it); `modal` disables the owner while the window is open. */
static void fire_dw32_setOwner(FireDw32Window* w, long long handle, int modal) {
    HWND owner = (HWND)(intptr_t)handle;
    if (owner != NULL && (owner == w->hwnd || !IsWindow(owner))) owner = NULL;
    if (w->ownerDisabled && (owner != w->owner || !modal)) fire_dw32_releaseOwner(w);
    w->owner = owner;
    w->ownerModal = owner != NULL && modal;
    if (w->hwnd != NULL) {
        SetWindowLongPtrW(w->hwnd, GWLP_HWNDPARENT, (LONG_PTR)owner);
        fire_dw32_disableOwner(w);
    }
}
/* Window.Activate: the window comes forward (a minimized one is restored) and has the keyboard; Window.IsActive: it is the active window of the program. */
static void fire_dw32_activate(FireDw32Window* w) {
    if (w->hwnd == NULL || !IsWindow(w->hwnd)) return;
    if (IsIconic(w->hwnd)) ShowWindow(w->hwnd, SW_RESTORE);
    SetForegroundWindow(w->hwnd);
    SetFocus(w->hwnd);
}
static int fire_dw32_isActive(FireDw32Window* w) { return w->hwnd != NULL && GetForegroundWindow() == w->hwnd; }
/* Window.WindowHandle: the HWND; 0 before it is made (a window made anew - DirectComposition gone - gets another one). */
static long long fire_dw32_handle(FireDw32Window* w) { return (long long)(intptr_t)w->hwnd; }

/* Makes the OS window (`ex`: WS_EX_NOREDIRECTIONBITMAP for DirectComposition) with its outer size at (x, y) - CW_USEDEFAULT: where Windows puts it - and what belongs
 * to it: the dark title bar, what other programs drop. 0: it failed. */
static void fire_dw32_applyInputShape(FireDw32Window* w);
static int fire_dw32_create(FireDw32Window* w, DWORD ex, int x, int y, int ow, int oh) {
    FireW32* lib = fire_dw32_lib();
    if (w->style & FIRE_STYLE_TOPMOST) ex |= WS_EX_TOPMOST;
    if (w->style & FIRE_STYLE_NOTASKBAR) ex |= WS_EX_TOOLWINDOW;   /* (a tool window has no button in the task bar, and none in Alt+Tab) */
    if (w->owner != NULL && !IsWindow(w->owner)) w->owner = NULL;
    w->hwnd = CreateWindowExW(ex, fire_dw32_class(), w->title ? w->title : L"", fire_dw32_styleBits(w), x, y, ow, oh, w->owner, NULL, GetModuleHandleW(NULL), w);
    if (w->hwnd == NULL) return 0;
    if (w->icon != NULL) { SendMessageW(w->hwnd, WM_SETICON, ICON_BIG, (LPARAM)w->icon); SendMessageW(w->hwnd, WM_SETICON, ICON_SMALL, (LPARAM)w->icon); }
    if (w->inputRects != NULL) fire_dw32_applyInputShape(w);
    if (w->cls != NULL) fire_dw32_applyClass(w);
    fire_dw32_darkTitle(w);
    /* what other programs drop: OLE (positions while it is dragged, files and text) on this thread */
    w->oleDrop = 0;
    if (lib->OleInitialize != NULL && lib->RegisterDragDrop != NULL) {
        HRESULT ole = lib->OleInitialize(NULL);
        if (ole == S_OK || ole == S_FALSE) {
            w->drop.vtbl = &fire_dw32DropVtbl; w->drop.refs = 1; w->drop.w = w;
            w->oleDrop = lib->RegisterDragDrop(w->hwnd, &w->drop) == S_OK;
        }
    }
    return 1;
}

/* Lets go of the OS window (the program's window stays). */
static void fire_dw32_destroy(FireDw32Window* w) {
    FireW32* lib = fire_dw32_lib();
    fire_dcomp_close(&w->dc);
    if (w->hwnd == NULL) return;
    if (w->oleDrop && lib->RevokeDragDrop) lib->RevokeDragDrop(w->hwnd);
    SetWindowLongPtrW(w->hwnd, GWLP_USERDATA, 0);
    DestroyWindow(w->hwnd);
    w->hwnd = NULL;
}

static int fire_dw32_setBackdrop(FireDw32Window* w, int kind);

/* DirectComposition failed for the window (or its device went away): the OS window is made anew without it, where it was - GDI shows its frames from now on. */
static void fire_dw32_toGdi(FireDw32Window* w) {
    RECT r;
    int visible;
    if (w->hwnd == NULL) return;
    GetWindowRect(w->hwnd, &r);
    visible = IsWindowVisible(w->hwnd) != 0;
    fire_dw32_destroy(w);
    w->bgraW = 0;   /* (the next frame is shown whole) */
    if (!fire_dw32_create(w, 0, r.left, r.top, r.right - r.left, r.bottom - r.top)) { w->closed = 1; return; }
    if (w->askedBackdrop > FIRE_BACKDROP_NONE) fire_dw32_setBackdrop(w, w->askedBackdrop);
    if (visible) ShowWindow(w->hwnd, SW_SHOWNOACTIVATE);
}

static int fire_dw32_open(FireDw32Window* w, const char* title, int width, int height, int vsync) {
    FireW32* lib = fire_dw32_lib();
    int ow, oh, dcomp, x, y;
    if (width <= 0 || height <= 0) return 0;
    fire_display_queueInit(&w->queue);
    w->vsync = vsync;
    fire_dw32_clamp(w, &width, &height);   /* (Window.MinWidth ...: it opens inside them) */
    w->winW = width; w->winH = height;
    free(w->title);
    w->title = fire_dw32_wide(title ? title : "");
    fire_dw32_outer(w, width, height, &ow, &oh);
    /* (DirectComposition: decided before the window is made - its style depends on it) */
    dcomp = fire_dcomp_available();
    /* (where it goes: the place asked for before it opened - Window.StartupPosition -, else where Windows puts it) */
    x = w->startPos ? w->startX : CW_USEDEFAULT;
    y = w->startPos ? w->startY : CW_USEDEFAULT;
    if (!fire_dw32_create(w, dcomp ? 0x00200000u /* WS_EX_NOREDIRECTIONBITMAP */ : 0, x, y, ow, oh)) return 0;
    if (dcomp && !fire_dcomp_open(&w->dc, w->hwnd)) {
        /* (a window without a bitmap of GDI shows nothing without DirectComposition: made anew without) */
        fire_dw32_destroy(w);
        if (!fire_dw32_create(w, 0, x, y, ow, oh)) return 0;
    }
    /* the client area at the asked size on the window's own screen (its scale may differ from the primary one's) */
    if (lib->GetDpiForWindow != NULL) {
        UINT dpi = lib->GetDpiForWindow(w->hwnd);
        w->scale = dpi > 0 ? dpi / 96.0 : 1.0;
        fire_dw32_outer(w, width, height, &ow, &oh);
        SetWindowPos(w->hwnd, NULL, 0, 0, ow, oh, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    w->winW = width; w->winH = height;
    ShowWindow(w->hwnd, w->startState == FIRE_WINOP_MAXIMIZE ? SW_SHOWMAXIMIZED : w->startState == FIRE_WINOP_MINIMIZE ? SW_SHOWMINIMIZED : (w->style & FIRE_STYLE_NOACTIVATE) ? SW_SHOWNOACTIVATE : SW_SHOW);
    UpdateWindow(w->hwnd);
    fire_dw32_disableOwner(w);   /* (after it shows: it has the activation, the owner does not lose it to another program) */
#ifdef FIRE_DISPLAY_HAS_SELFTEST
    fire_display_selftest(&w->queue, width, height);
#endif
    return 1;
}

static void fire_dw32_close(FireDw32Window* w) {
    /* the window with the keyboard goes: its owner (the window that opened it) takes the activation - Windows would hand it to the next window of the same thread
     * or to another program (the owner lives on the thread of another window), and the program would fall behind the others */
    int wasActive = w->hwnd != NULL && GetForegroundWindow() == w->hwnd;
    HWND heir = w->owner != NULL && IsWindow(w->owner) && IsWindowVisible(w->owner) ? w->owner : NULL;
    fire_dw32_releaseOwner(w);
    fire_dw32_destroy(w);
    if (wasActive && heir != NULL) {
        if (IsIconic(heir)) ShowWindow(heir, SW_RESTORE);
        SetForegroundWindow(heir);
    }
    w->owner = NULL; w->ownerModal = 0;
    if (w->icon != NULL) { DestroyIcon(w->icon); w->icon = NULL; }
    free(w->inputRects); w->inputRects = NULL; w->inputCount = -1;
    free(w->title); w->title = NULL;
    free(w->bgra); w->bgra = NULL; w->bgraCap = 0;
    fire_display_queueFree(&w->queue);
}

/* Window.Title: SetWindowTextW (the title bar, the task bar, Alt+Tab); kept for a window made anew. */
static void fire_dw32_setTitle(FireDw32Window* w, const char* title) {
    WCHAR* wide = fire_dw32_wide(title ? title : "");
    if (wide == NULL) return;
    free(w->title);
    w->title = wide;
    if (w->hwnd != NULL) SetWindowTextW(w->hwnd, w->title);
}
/* Window.SetTitleBarAreas: what the parts of the own title bar are for Windows' hit test (WM_NCHITTEST). */
static void fire_dw32_setCaption(FireDw32Window* w, const int* areas, int count) {
    if (count < 0) count = 0;
    if (count > FIRE_CAPTION_MAX) count = FIRE_CAPTION_MAX;
    if (count > 0) memcpy(w->caption, areas, sizeof(int) * 5 * (size_t)count);
    w->captionCount = count;
}
static void fire_dw32_setVSync(FireDw32Window* w, int v) { w->vsync = v; }
static void fire_dw32_setTouchMouse(FireDw32Window* w, int v) { w->touchMouse = v; }
static void fire_dw32_setSize(FireDw32Window* w, int width, int height) {
    int ow, oh;
    if (w->hwnd == NULL) return;
    fire_dw32_clamp(w, &width, &height);
    if (w->fullscreen) { w->fsSizeW = width; w->fsSizeH = height; return; }   /* (in full screen: the size after it) */
    w->winW = width; w->winH = height;   /* (no resize event comes back for the program's own size) */
    fire_dw32_outer(w, width, height, &ow, &oh);
    SetWindowPos(w->hwnd, NULL, 0, 0, ow, oh, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
}
static int fire_dw32_setStyle(FireDw32Window* w, int flags);
/* Window.Resizable and the limits of the size. The frame follows Resizable (fire_dw32_styleBits: without WS_THICKFRAME and WS_MAXIMIZEBOX); the limits are said to
 * Windows when it asks (WM_GETMINMAXINFO). A window that is open and outside them is brought inside (WM_SIZE sends the resize event). */
static void fire_dw32_setLimits(FireDw32Window* w, int resizable, int minW, int minH, int maxW, int maxH) {
    int fixed = !resizable;
    int framed = fixed != w->fixedSize;
    w->fixedSize = fixed;
    w->limMinW = minW; w->limMinH = minH; w->limMaxW = maxW; w->limMaxH = maxH;
    if (w->hwnd == NULL) return;
    if (framed) fire_dw32_setStyle(w, w->style);   /* (the frame changes with the style: the client area keeps its size) */
    if (!w->fullscreen && !IsZoomed(w->hwnd) && !IsIconic(w->hwnd)) {
        int cw = w->winW, ch = w->winH, ow, oh;
        fire_dw32_clamp(w, &cw, &ch);
        if (cw != w->winW || ch != w->winH) {
            fire_dw32_outer(w, cw, ch, &ow, &oh);
            SetWindowPos(w->hwnd, NULL, 0, 0, ow, oh, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
}
static void fire_dw32_setCursor(FireDw32Window* w, int c) {
    POINT p;
    RECT r;
    w->cursor = c;
    /* (shown at once when the mouse is over the client area; else at the next WM_SETCURSOR) */
    if (w->hwnd != NULL && GetCursorPos(&p) && ScreenToClient(w->hwnd, &p) && GetClientRect(w->hwnd, &r) && PtInRect(&r, p)) SendMessageW(w->hwnd, WM_SETCURSOR, (WPARAM)w->hwnd, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE));
}
static void fire_dw32_setTextInputRect(FireDw32Window* w, int x, int y, int width, int height) {
    w->textX = x; w->textY = y; w->textW = width; w->textH = height;
    if (w->composing) fire_dw32_imePlace(w);
}

static int fire_dw32_setBackdrop(FireDw32Window* w, int kind) {
    FireW32* lib = fire_dw32_lib();
    FireW32Margins all = { -1, -1, -1, -1 }, none = { 0, 0, 0, 0 };
    int got = FIRE_BACKDROP_NONE, type;
    w->askedBackdrop = kind;
    w->dc.full = 1;   /* (the next frame goes in whole - premultiplied or not) */
    if (w->hwnd != NULL) {
        /* an own title bar: the window menu goes or comes with the backdrop (fire_dw32_noSysMenu) - before DWM is asked: a frame that changed forgets it */
        LONG_PTR now = GetWindowLongPtrW(w->hwnd, GWL_STYLE);
        LONG_PTR want = (now & ~(LONG_PTR)WS_SYSMENU) | (LONG_PTR)(fire_dw32_styleBits(w) & WS_SYSMENU);
        if (want != now) {
            SetWindowLongPtrW(w->hwnd, GWL_STYLE, want);
            SetWindowPos(w->hwnd, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
        }
    }
    if (w->hwnd == NULL || (lib->DwmEnableBlurBehindWindow == NULL && !w->dc.on)) { w->backdrop = FIRE_BACKDROP_NONE; return w->backdrop; }
    /* back to plain first */
    if (lib->SetWindowCompositionAttribute != NULL) { FireW32Accent a = { 0, 0, 0, 0 }; FireW32CompAttrib c; c.attrib = 19; c.data = &a; c.size = sizeof a; lib->SetWindowCompositionAttribute(w->hwnd, &c); }
    type = 1;   /* DWMSBT_NONE */
    if (lib->DwmSetWindowAttribute != NULL && lib->build >= 22621) lib->DwmSetWindowAttribute(w->hwnd, 38, &type, sizeof type);
    if (lib->DwmExtendFrameIntoClientArea != NULL) lib->DwmExtendFrameIntoClientArea(w->hwnd, &none);
    if (w->dc.on) got = kind > FIRE_BACKDROP_NONE ? FIRE_BACKDROP_TRANSPARENT : FIRE_BACKDROP_NONE;   /* (DirectComposition: the swap chain's alpha is the transparency) */
    else {
        FireW32BlurBehind b;
        HRGN empty = CreateRectRgn(0, 0, -1, -1);
        b.dwFlags = 0x1 | 0x2;   /* DWM_BB_ENABLE | DWM_BB_BLURREGION */
        b.fEnable = kind > FIRE_BACKDROP_NONE ? TRUE : FALSE;
        b.hRgnBlur = empty;
        b.fTransitionOnMaximized = FALSE;
        /* (an empty region: no blur, but the window's alpha counts - per-pixel transparency) */
        if (lib->DwmEnableBlurBehindWindow(w->hwnd, &b) == S_OK && kind > FIRE_BACKDROP_NONE) got = FIRE_BACKDROP_TRANSPARENT;
        DeleteObject(empty);
    }
    if (kind >= FIRE_BACKDROP_BLUR && got == FIRE_BACKDROP_TRANSPARENT) {
        if (kind >= FIRE_BACKDROP_ACRYLIC && lib->DwmSetWindowAttribute != NULL && lib->build >= 22621) {
            /* Windows 11 22H2: the system backdrop - Mica (2) or acrylic (3) - behind the whole window */
            type = kind == FIRE_BACKDROP_MICA ? 2 : 3;
            if (lib->DwmExtendFrameIntoClientArea != NULL) lib->DwmExtendFrameIntoClientArea(w->hwnd, &all);
            if (lib->DwmSetWindowAttribute(w->hwnd, 38, &type, sizeof type) == S_OK) got = kind;
        } else if (kind == FIRE_BACKDROP_MICA && lib->DwmSetWindowAttribute != NULL && lib->build >= 22000) {
            BOOL on = TRUE;   /* Windows 11 21H2: DWMWA_MICA_EFFECT */
            if (lib->DwmExtendFrameIntoClientArea != NULL) lib->DwmExtendFrameIntoClientArea(w->hwnd, &all);
            if (lib->DwmSetWindowAttribute(w->hwnd, 1029, &on, sizeof on) == S_OK) got = FIRE_BACKDROP_MICA;
        }
        if (got < FIRE_BACKDROP_BLUR && lib->SetWindowCompositionAttribute != NULL) {
            /* Windows 10: the accent policy - acrylic (4, 1803 and later; a light veil of the tint) or blur behind (3) */
            FireW32Accent a;
            FireW32CompAttrib c;
            int acrylic = kind >= FIRE_BACKDROP_ACRYLIC && lib->build >= 17134;
            a.state = acrylic ? 4 : 3; a.flags = 2; a.gradient = acrylic ? 0x01000000u : 0; a.animation = 0;
            c.attrib = 19; c.data = &a; c.size = sizeof a;   /* WCA_ACCENT_POLICY */
            if (lib->SetWindowCompositionAttribute(w->hwnd, &c)) got = acrylic ? FIRE_BACKDROP_ACRYLIC : FIRE_BACKDROP_BLUR;
        }
    }
    w->backdrop = got;
    InvalidateRect(w->hwnd, NULL, FALSE);
    return got;
}

/* Frameless: a popup window (the client area keeps its size); TopMost: above the other windows (HWND_TOPMOST). */
static int fire_dw32_setStyle(FireDw32Window* w, int flags) {
    int ow, oh;
    DWORD visible;
    w->style = flags;
    if (w->hwnd == NULL) return flags;
    visible = (GetWindowLongPtrW(w->hwnd, GWL_STYLE) & WS_VISIBLE) ? WS_VISIBLE : 0;
    SetWindowLongPtrW(w->hwnd, GWL_STYLE, (LONG_PTR)(fire_dw32_styleBits(w) | visible));
    {
        /* ShowInTaskbar: WS_EX_TOOLWINDOW - the task bar sees it only when the window is shown anew (the other bits, NOREDIRECTIONBITMAP among them, stay) */
        LONG_PTR ex = GetWindowLongPtrW(w->hwnd, GWL_EXSTYLE);
        LONG_PTR want = (flags & FIRE_STYLE_NOTASKBAR) ? ((ex | WS_EX_TOOLWINDOW) & ~(LONG_PTR)WS_EX_APPWINDOW) : (ex & ~(LONG_PTR)WS_EX_TOOLWINDOW);
        if (want != ex) {
            if (visible) ShowWindow(w->hwnd, SW_HIDE);
            SetWindowLongPtrW(w->hwnd, GWL_EXSTYLE, want);
            if (visible) ShowWindow(w->hwnd, SW_SHOWNOACTIVATE);
        }
    }
    {
        /* CanClose false: Close in the window menu greyed - Windows greys the close button of its frame then and ignores Alt+F4 */
        HMENU menu = GetSystemMenu(w->hwnd, FALSE);
        if (menu != NULL) EnableMenuItem(menu, SC_CLOSE, MF_BYCOMMAND | ((flags & FIRE_STYLE_NOCLOSE) ? MF_GRAYED : MF_ENABLED));
    }
    fire_dw32_outer(w, w->winW, w->winH, &ow, &oh);
    SetWindowPos(w->hwnd, (flags & FIRE_STYLE_TOPMOST) ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, ow, oh, SWP_NOMOVE | SWP_FRAMECHANGED | SWP_NOACTIVATE);
    /* (DWM forgets what it composed behind a window whose frame changed: asked again) */
    if (w->askedBackdrop > FIRE_BACKDROP_NONE) fire_dw32_setBackdrop(w, w->askedBackdrop);
    return flags;
}

/* Window.Fullscreen: a popup without a frame over the whole monitor the window is on (MonitorFromWindow, its rcMonitor - also over the task bar); back: the style
 * of Window.Frameless again and the placement from before (GetWindowPlacement: also maximized). WM_SIZE reports the sizes: resize events. */
static int fire_dw32_setFullscreen(FireDw32Window* w, int on) {
    DWORD visible;
    on = on != 0;
    if (w->hwnd == NULL || on == w->fullscreen) return w->fullscreen;
    visible = (GetWindowLongPtrW(w->hwnd, GWL_STYLE) & WS_VISIBLE) ? WS_VISIBLE : 0;
    if (on) {
        MONITORINFO mi;
        HMONITOR m = MonitorFromWindow(w->hwnd, MONITOR_DEFAULTTONEAREST);
        mi.cbSize = sizeof mi;
        if (m == NULL || !GetMonitorInfoW(m, &mi)) return 0;
        memset(&w->fsPlace, 0, sizeof w->fsPlace);
        w->fsPlace.length = sizeof w->fsPlace;
        if (!GetWindowPlacement(w->hwnd, &w->fsPlace)) w->fsPlace.length = 0;
        w->fullscreen = 1;
        SetWindowLongPtrW(w->hwnd, GWL_STYLE, (LONG_PTR)(fire_dw32_styleBits(w) | visible));
        SetWindowPos(w->hwnd, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top,
                     SWP_FRAMECHANGED | SWP_NOOWNERZORDER);
    } else {
        w->fullscreen = 0;
        SetWindowLongPtrW(w->hwnd, GWL_STYLE, (LONG_PTR)(fire_dw32_styleBits(w) | visible));
        if (w->fsPlace.length == sizeof w->fsPlace) {
            if (!visible) w->fsPlace.showCmd = SW_HIDE;
            SetWindowPlacement(w->hwnd, &w->fsPlace);
        }
        if (w->fsSizeW > 0 && w->fsSizeH > 0) {
            int ow, oh;
            fire_dw32_outer(w, w->fsSizeW, w->fsSizeH, &ow, &oh);
            SetWindowPos(w->hwnd, NULL, 0, 0, ow, oh, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
            w->fsSizeW = w->fsSizeH = 0;
        }
        SetWindowPos(w->hwnd, (w->style & FIRE_STYLE_TOPMOST) ? HWND_TOPMOST : HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_FRAMECHANGED | SWP_NOACTIVATE);
    }
    /* (DWM forgets what it composed behind a window whose frame changed: asked again) */
    if (w->askedBackdrop > FIRE_BACKDROP_NONE) fire_dw32_setBackdrop(w, w->askedBackdrop);
    return w->fullscreen;
}
static int fire_dw32_fullscreen(FireDw32Window* w) { return w->fullscreen; }

static void fire_dw32_move(FireDw32Window* w, int x, int y) {
    if (w->hwnd == NULL) return;
    SetWindowPos(w->hwnd, NULL, x, y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

/* As if the title bar were pressed: Windows moves the window with the held button. (Posted: the move runs in the window's own message loop, not in here.) */
static int fire_dw32_beginMove(FireDw32Window* w) {
    POINT p;
    if (w->hwnd == NULL || !(GetAsyncKeyState(VK_LBUTTON) & 0x8000)) return 0;
    GetCursorPos(&p);
    ReleaseCapture();
    PostMessageW(w->hwnd, WM_NCLBUTTONDOWN, HTCAPTION, MAKELPARAM(p.x, p.y));
    return 1;
}

/* Window.Minimize/Maximize/Restore: ShowWindow - a frameless window (WS_POPUP, no caption) maximized covers its whole monitor, the task bar too (what Windows
 * does for a window without a caption: rcMonitor, as a video in full screen); one with its frame gets the work area. BeginResize: as if the edge of the frame were pressed (posted like beginMove). */
static int fire_dw32_windowOp(FireDw32Window* w, int op) {
    static const WPARAM edges[8] = { 13 /* HTTOPLEFT */, 12 /* HTTOP */, 14 /* HTTOPRIGHT */, 11 /* HTRIGHT */, 17 /* HTBOTTOMRIGHT */, 15 /* HTBOTTOM */, 16 /* HTBOTTOMLEFT */, 10 /* HTLEFT */ };
    if (w->hwnd == NULL) return 0;
    if (op == FIRE_WINOP_MINIMIZE) ShowWindow(w->hwnd, SW_MINIMIZE);
    else if (op == FIRE_WINOP_MAXIMIZE) ShowWindow(w->hwnd, SW_MAXIMIZE);
    else if (op == FIRE_WINOP_RESTORE) ShowWindow(w->hwnd, SW_RESTORE);
    else if (op >= FIRE_WINOP_RESIZE && op < FIRE_WINOP_RESIZE + 8 && (GetAsyncKeyState(VK_LBUTTON) & 0x8000)) {
        POINT p;
        GetCursorPos(&p);
        ReleaseCapture();
        PostMessageW(w->hwnd, WM_NCLBUTTONDOWN, edges[op - FIRE_WINOP_RESIZE], MAKELPARAM(p.x, p.y));
    }
    return IsIconic(w->hwnd) ? 2 : IsZoomed(w->hwnd) ? 1 : 0;
}

/* The work area of the monitor of the window (without the task bar). */
/* Window.SetIcon: the picture of the window (title bar, task bar, Alt+Tab) - an icon of 32-bit colour with alpha, Windows scales it; NULL: the program's own. */
static void fire_dw32_setIcon(FireDw32Window* w, const uint32_t* rgba, int width, int height) {
    HICON made = NULL;
    if (rgba != NULL && width > 0 && height > 0) {
        BITMAPV5HEADER bi;
        void* bits = NULL;
        HDC dc = GetDC(NULL);
        HBITMAP color, mask;
        memset(&bi, 0, sizeof bi);
        bi.bV5Size = sizeof bi; bi.bV5Width = width; bi.bV5Height = -height; bi.bV5Planes = 1; bi.bV5BitCount = 32; bi.bV5Compression = BI_BITFIELDS;
        bi.bV5RedMask = 0x00FF0000; bi.bV5GreenMask = 0x0000FF00; bi.bV5BlueMask = 0x000000FF; bi.bV5AlphaMask = 0xFF000000;
        color = CreateDIBSection(dc, (BITMAPINFO*)&bi, DIB_RGB_COLORS, &bits, NULL, 0);
        ReleaseDC(NULL, dc);
        mask = CreateBitmap(width, height, 1, 1, NULL);
        if (color != NULL && mask != NULL && bits != NULL) {
            ICONINFO ii;
            int i, n = width * height;
            uint32_t* d = (uint32_t*)bits;
            /* (B, G, R, A in memory; the alpha straight, as icons take it) */
            for (i = 0; i < n; i++) { uint32_t v = rgba[i]; d[i] = (v & 0xFF00FF00u) | ((v & 0xFFu) << 16) | ((v >> 16) & 0xFFu); }
            memset(&ii, 0, sizeof ii);
            ii.fIcon = TRUE; ii.hbmMask = mask; ii.hbmColor = color;
            made = CreateIconIndirect(&ii);
        }
        if (color != NULL) DeleteObject(color);
        if (mask != NULL) DeleteObject(mask);
    }
    if (w->hwnd != NULL) { SendMessageW(w->hwnd, WM_SETICON, ICON_BIG, (LPARAM)made); SendMessageW(w->hwnd, WM_SETICON, ICON_SMALL, (LPARAM)made); }
    if (w->icon != NULL) DestroyIcon(w->icon);
    w->icon = made;
}

/* Window.ClickThrough: the window region - outside it the window is not there for the mouse (nor drawn: there it is transparent anyway). */
static void fire_dw32_applyInputShape(FireDw32Window* w) {
    HRGN rgn = NULL;
    if (w->hwnd == NULL) return;
    if (w->inputCount >= 0) {
        size_t size = sizeof(RGNDATAHEADER) + sizeof(RECT) * (size_t)(w->inputCount ? w->inputCount : 1);
        RGNDATA* data = (RGNDATA*)calloc(1, size);
        if (data == NULL) return;
        data->rdh.dwSize = sizeof(RGNDATAHEADER); data->rdh.iType = RDH_RECTANGLES; data->rdh.nCount = (DWORD)w->inputCount;
        data->rdh.nRgnSize = (DWORD)(sizeof(RECT) * (size_t)w->inputCount);
        if (w->inputCount > 0) memcpy(data->Buffer, w->inputRects, sizeof(RECT) * (size_t)w->inputCount);
        rgn = ExtCreateRegion(NULL, (DWORD)size, data);
        free(data);
        if (rgn == NULL) return;
    }
    SetWindowRgn(w->hwnd, rgn, TRUE);   /* (the window owns the region from now on; NULL: the whole window) */
}

static void fire_dw32_setInputShape(FireDw32Window* w, const int* rects, int count, int fbW, int fbH) {
    int i;
    free(w->inputRects); w->inputRects = NULL; w->inputCount = -1;
    if (count >= 0) {
        double sx = fbW > 0 ? (double)w->winW / fbW : 1.0, sy = fbH > 0 ? (double)w->winH / fbH : 1.0;
        w->inputRects = (RECT*)malloc(sizeof(RECT) * (size_t)(count ? count : 1));
        if (w->inputRects == NULL) return;
        for (i = 0; i < count; i++) {
            w->inputRects[i].left = (LONG)(rects[i * 4] * sx); w->inputRects[i].top = (LONG)(rects[i * 4 + 1] * sy);
            w->inputRects[i].right = (LONG)((rects[i * 4] + rects[i * 4 + 2]) * sx + 0.999); w->inputRects[i].bottom = (LONG)((rects[i * 4 + 1] + rects[i * 4 + 3]) * sy + 0.999);
        }
        w->inputCount = count;
    }
    fire_dw32_applyInputShape(w);
}

/* The top left corner of the window on the screen. */
static int fire_dw32_position(FireDw32Window* w, int* r) {
    RECT rc;
    if (w->hwnd == NULL || !GetWindowRect(w->hwnd, &rc)) return 0;
    r[0] = rc.left; r[1] = rc.top;
    return 1;
}

/* The outer size of the window (its frame with Windows' invisible borders, as GetWindowRect and SetPosition count). */
static int fire_dw32_frameSize(FireDw32Window* w, int* r) {
    RECT rc;
    if (w->hwnd == NULL || !GetWindowRect(w->hwnd, &rc)) return 0;
    r[0] = rc.right - rc.left; r[1] = rc.bottom - rc.top;
    return 1;
}

/* Before the window opens: where its frame goes and how it shows (ShowWindow with SW_SHOWMAXIMIZED / SW_SHOWMINIMIZED) - both taken. */
static int fire_dw32_prepare(FireDw32Window* w, int hasPos, int x, int y, int state) {
    int took = 0;
    if (hasPos) { w->startPos = 1; w->startX = x; w->startY = y; took |= 1; }
    if (state == FIRE_WINOP_MAXIMIZE || state == FIRE_WINOP_MINIMIZE) { w->startState = state; took |= 2; }
    return took;
}

/* The work area of the monitor the mouse is on (MonitorFromPoint: no window needed). */
static int fire_dw32_pointerWorkArea(int* r) {
    MONITORINFO mi;
    POINT p;
    HMONITOR m;
    if (!GetCursorPos(&p)) return 0;
    m = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
    mi.cbSize = sizeof mi;
    if (m == NULL || !GetMonitorInfoW(m, &mi)) return 0;
    r[0] = mi.rcWork.left; r[1] = mi.rcWork.top; r[2] = mi.rcWork.right - mi.rcWork.left; r[3] = mi.rcWork.bottom - mi.rcWork.top;
    return 1;
}

static int fire_dw32_workArea(FireDw32Window* w, int* r) {
    MONITORINFO mi;
    HMONITOR m = MonitorFromWindow(w->hwnd, MONITOR_DEFAULTTONEAREST);
    mi.cbSize = sizeof mi;
    if (m == NULL || !GetMonitorInfoW(m, &mi)) return 0;
    r[0] = mi.rcWork.left; r[1] = mi.rcWork.top; r[2] = mi.rcWork.right - mi.rcWork.left; r[3] = mi.rcWork.bottom - mi.rcWork.top;
    return 1;
}

static double fire_dw32_scale(FireDw32Window* w) { return w->scale; }

/* Window.AutoResize = Fluent: `fn(ctx)` is called from inside the loop Windows runs while the user drags the edge (see fire_dw32_live); NULL: none. */
static void fire_dw32_setLive(FireDw32Window* w, void (*fn)(void*), void* ctx) { w->liveFn = fn; w->liveCtx = ctx; }

/* TopMost, looked at whenever another window came to the front: Windows can leave a window that bears the style below an ordinary one (a program in the background that asked for it, a
 * window that was full screen). Then it is put on top once more, without the activation. */
static void fire_dw32_keepOnTop(FireDw32Window* w) {
    HWND front = GetForegroundWindow(), above;
    int k, wrong;
    if (front == w->topFront) return;
    w->topFront = front;
    if (front == w->hwnd || !IsWindowVisible(w->hwnd) || IsIconic(w->hwnd)) return;
    wrong = (GetWindowLongPtrW(w->hwnd, GWL_EXSTYLE) & WS_EX_TOPMOST) == 0;
    for (above = GetWindow(w->hwnd, GW_HWNDPREV), k = 0; above != NULL && !wrong && k < 1000; above = GetWindow(above, GW_HWNDPREV), k++)
        wrong = IsWindowVisible(above) && (GetWindowLongPtrW(above, GWL_EXSTYLE) & WS_EX_TOPMOST) == 0;
    if (!wrong) return;
    /* (out of the topmost ones first: Windows does nothing for a window that it takes for one already) */
    SetWindowPos(w->hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    SetWindowPos(w->hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
}

static int fire_dw32_pump(FireDw32Window* w, FireDisplayEvents* out, int fbWidth, int fbHeight) {
    MSG m;
    if (w->hwnd == NULL) return 0;
    /* (the messages of this thread: every window of it takes its own into its queue; not from inside a live cycle - the loop of Windows that runs it is the one that
     * reads them) */
    while (!w->liveBusy && PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
        if (m.message == WM_QUIT) { PostQuitMessage((int)m.wParam); break; }
        TranslateMessage(&m);
        DispatchMessageW(&m);
    }
    if (w->style & FIRE_STYLE_TOPMOST) fire_dw32_keepOnTop(w);
    if (w->closed) fire_display_queueSimple(&w->queue, FIRE_EV_CLOSE);
    fire_display_queueTake(&w->queue, out, w->winW, w->winH, fbWidth, fbHeight);
    return !w->queue.quit;
}

/* VSync: waits for the screen's beat (DwmFlush; without a compositor until 1/60 s since the last frame passed). */
static void fire_dw32_pace(FireDw32Window* w) {
    FireW32* lib = fire_dw32_lib();
    if (!w->vsync) return;
    if (lib->DwmFlush == NULL || lib->DwmFlush() != S_OK) {
        double now = fire_dw32_now(), next = w->lastFrame + 1.0 / 60.0;
        if (w->lastFrame > 0 && now < next) {
#ifdef FIRE_RT_HELPING_WAIT
            if (!fire_frameWait(next - now))   /* (the main program of a native build: its thread runs tasks meanwhile) */
#endif
            Sleep((DWORD)((next - now) * 1000.0));
        }
    }
    w->lastFrame = fire_dw32_now();
}

/* Shows the pixels (R,G,B,A per 32-bit word), stretched to the client area: converted to B,G,R,A (premultiplied when the window shows what lies behind it). */
/* Shows the frame; only the area (ax, ay, aw, ah) changed since the last one: when the size is the same, only it is converted and handed to the window (the bitmap
 * keeps the rest; WM_PAINT shows all of it). */
static void fire_dw32_presentArea(FireDw32Window* w, const uint32_t* rgba, int width, int height, int ax, int ay, int aw, int ah) {
    size_t n;
    int row, col, c0 = 0, c1 = width, r0 = 0, r1 = height;
    HDC dc;
    if (w->hwnd == NULL || w->direct || rgba == NULL || width <= 0 || height <= 0) return;
    w->fbW = width; w->fbH = height;
    if (w->dc.on) {
        /* DirectComposition: the area into the window's picture, presented (Present waits for the screen with VSync) */
        w->dc.premultiplied = w->backdrop != FIRE_BACKDROP_NONE;
        w->dc.viewW = w->winW; w->dc.viewH = w->winH;
        w->dc.vsync = w->vsync;
        if (fire_dcomp_presentPixels(&w->dc, rgba, width, height, ax, ay, aw, ah)) { w->lastShown = fire_dw32_now(); return; }
        if (!w->dc.lost) return;
        fire_dw32_toGdi(w);   /* (the device went away: GDI from now on) */
        if (w->hwnd == NULL) return;
        ax = 0; ay = 0; aw = width; ah = height;
    }
    n = (size_t)width * (size_t)height;
    if (n > w->bgraCap) {
        uint32_t* grown = (uint32_t*)realloc(w->bgra, n * 4);
        if (grown == NULL) return;
        w->bgra = grown; w->bgraCap = n;
        w->bgraW = 0;
    }
    if (w->bgraW == width && w->bgraH == height && w->bgraBackdrop == w->backdrop) {
        c0 = ax < 0 ? 0 : ax > width ? width : ax; c1 = ax + aw < 0 ? 0 : ax + aw > width ? width : ax + aw;
        r0 = ay < 0 ? 0 : ay > height ? height : ay; r1 = ay + ah < 0 ? 0 : ay + ah > height ? height : ay + ah;
    }
    w->bgraW = width; w->bgraH = height; w->bgraBackdrop = w->backdrop;
    for (row = r0; row < r1; row++) {
        const uint32_t* src = rgba + (size_t)row * width;
        uint32_t* d = w->bgra + (size_t)row * width;
        if (w->backdrop == FIRE_BACKDROP_NONE)
            for (col = c0; col < c1; col++) { uint32_t v = src[col]; d[col] = 0xFF000000u | ((v & 0xFFu) << 16) | (v & 0xFF00u) | ((v >> 16) & 0xFFu); }
        else
            for (col = c0; col < c1; col++) {
                uint32_t v = src[col], a = v >> 24;
                d[col] = (a << 24) | (((v & 0xFFu) * a / 255u) << 16) | ((((v >> 8) & 0xFFu) * a / 255u) << 8) | (((v >> 16) & 0xFFu) * a / 255u);
            }
    }
    memset(&w->bmi, 0, sizeof w->bmi);
    w->bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    w->bmi.bmiHeader.biWidth = width;
    w->bmi.bmiHeader.biHeight = -height;   /* (top-down) */
    w->bmi.bmiHeader.biPlanes = 1;
    w->bmi.bmiHeader.biBitCount = 32;
    w->bmi.bmiHeader.biCompression = BI_RGB;
    dc = GetDC(w->hwnd);
    if (dc != NULL) {
        if (width == w->winW && height == w->winH && (c0 > 0 || r0 > 0 || c1 < width || r1 < height)) {
            /* only the area: the band of its rows as a bitmap of its own (top-down, starting at its first row; source y 0 is then its first row whichever way
             * Windows counts), from its first column */
            if (c1 > c0 && r1 > r0) {
                BITMAPINFO band = w->bmi;
                band.bmiHeader.biHeight = -(r1 - r0);
                SetDIBitsToDevice(dc, c0, r0, (DWORD)(c1 - c0), (DWORD)(r1 - r0), c0, 0, 0, (UINT)(r1 - r0), w->bgra + (size_t)r0 * width, &band, DIB_RGB_COLORS);
            }
        }
        else if (width == w->winW && height == w->winH) SetDIBitsToDevice(dc, 0, 0, (DWORD)width, (DWORD)height, 0, 0, 0, (UINT)height, w->bgra, &w->bmi, DIB_RGB_COLORS);
        else {
            SetStretchBltMode(dc, COLORONCOLOR);
            StretchDIBits(dc, 0, 0, w->winW, w->winH, 0, 0, width, height, w->bgra, &w->bmi, DIB_RGB_COLORS, SRCCOPY);
        }
        ReleaseDC(w->hwnd, dc);
    }
    ValidateRect(w->hwnd, NULL);
    fire_dw32_pace(w);
}

/* A frame of width x height in which nothing changed since the last one: 1 when the window holds that one - only the screen's beat is waited for, the caller needs no
 * pixels -, 0 when it has to be shown (a new size, a window made anew). DirectComposition gets a frame now and then all the same: a graphics device that went away
 * says so there. */
static int fire_dw32_presentSame(FireDw32Window* w, int width, int height) {
    if (w->hwnd == NULL || w->direct || width <= 0 || height <= 0) return 0;
    if (w->dc.on) {
        w->dc.premultiplied = w->backdrop != FIRE_BACKDROP_NONE;
        w->dc.viewW = w->winW; w->dc.viewH = w->winH;
        if (!fire_dcomp_holds(&w->dc, width, height) || fire_dw32_now() - w->lastShown > 1.0) return 0;
    } else if (w->bgraW != width || w->bgraH != height || w->bgraBackdrop != w->backdrop || w->winW != width || w->winH != height) return 0;
    fire_dw32_pace(w);
    return 1;
}

static void fire_dw32_present(FireDw32Window* w, const uint32_t* rgba, int width, int height) { fire_dw32_presentArea(w, rgba, width, height, 0, 0, width, height); }

static int fire_dw32_native(FireDw32Window* w, fire_native_window* out) {
    if (w->hwnd == NULL) return 0;
    if (w->dc.lost) fire_dw32_toGdi(w);
    if (w->hwnd == NULL) return 0;
    memset(out, 0, sizeof *out);
    if (w->dc.on) {
        /* DirectComposition: the presenter draws into the window's picture (fire_dcomp_bridge), not into the HWND */
        w->dc.premultiplied = w->backdrop != FIRE_BACKDROP_NONE;
        w->dc.bridge.premultiplied = w->dc.premultiplied;
        w->dc.viewW = w->winW; w->dc.viewH = w->winH;
        w->dc.vsync = w->vsync;
        out->kind = FIRE_NATIVE_DCOMP;
        out->a = &w->dc.bridge;
    } else {
        out->kind = FIRE_NATIVE_WIN32;
        out->a = GetModuleHandleW(NULL);
    }
    out->b = w->hwnd;
    out->width = w->winW; out->height = w->winH;
    out->vsync = w->vsync;
    w->direct = 1;
    return 1;
}
static void fire_dw32_restore(FireDw32Window* w) { w->direct = 0; w->dc.full = 1; w->bgraW = 0; }
/* How the window shows its frames: 2 DirectComposition, 1 GDI (Window.PresentPath). */
static int fire_dw32_presentPath(FireDw32Window* w) { return w->dc.on ? 2 : 1; }

static int fire_dw32_startDrag(FireDw32Window* w, const char* text, const char* files) { return w->hwnd != NULL ? fire_dragout_win32(w->hwnd, text, files) : 0; }
static int fire_dw32_canStartDrag(FireDw32Window* w) { return w->hwnd != NULL; }

/* ---- the clipboard: CF_UNICODETEXT, the registered "PNG" and CF_DIB, CF_HDROP ---- */
static HWND fire_dw32_clipOwner(void) {
    static HWND owner = NULL;   /* a message-only window: SetClipboardData needs an owner */
    if (owner == NULL) owner = CreateWindowExW(0, L"STATIC", L"fire clipboard", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, NULL, NULL);
    return owner;
}
static int fire_dw32_openClipboard(HWND owner) {
    int attempt;
    for (attempt = 0; attempt < 10; attempt++) { if (OpenClipboard(owner)) return 1; Sleep(10); }
    return 0;
}
static UINT fire_dw32_pngFormat(void) { static UINT f = 0; if (f == 0) f = RegisterClipboardFormatW(L"PNG"); return f; }
static HGLOBAL fire_dw32_global(const void* data, size_t n) {
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, n > 0 ? n : 1);
    void* p;
    if (mem == NULL) return NULL;
    p = GlobalLock(mem);
    if (p == NULL) { GlobalFree(mem); return NULL; }
    if (n > 0) memcpy(p, data, n);
    GlobalUnlock(mem);
    return mem;
}
/* Puts the formats there (pairs of format and HGLOBAL; what Windows did not take is freed). */
static int fire_dw32_clipPut(UINT* formats, HGLOBAL* mems, int count) {
    int k, ok = 0;
    if (!fire_dw32_openClipboard(fire_dw32_clipOwner())) { for (k = 0; k < count; k++) if (mems[k]) GlobalFree(mems[k]); return 0; }
    EmptyClipboard();
    for (k = 0; k < count; k++) {
        if (mems[k] == NULL) continue;
        if (SetClipboardData(formats[k], mems[k]) != NULL) ok = 1; else GlobalFree(mems[k]);
    }
    CloseClipboard();
    return ok;
}
static int fire_dw32_clipboardSet(const char* text) {
    WCHAR* wide = fire_dw32_wide(text);
    UINT f = CF_UNICODETEXT;
    HGLOBAL m;
    if (wide == NULL) return 0;
    m = fire_dw32_global(wide, (wcslen(wide) + 1) * sizeof(WCHAR));
    free(wide);
    return fire_dw32_clipPut(&f, &m, 1);
}
static char* fire_dw32_clipboardGet(void) {
    char* text = NULL;
    HANDLE h;
    if (!IsClipboardFormatAvailable(CF_UNICODETEXT) || !fire_dw32_openClipboard(NULL)) return NULL;
    h = GetClipboardData(CF_UNICODETEXT);
    if (h != NULL) {
        const WCHAR* s = (const WCHAR*)GlobalLock(h);
        if (s != NULL) {
            size_t n = 0, max = GlobalSize(h) / 2;
            while (n < max && s[n]) n++;
            text = fire_display_utf16To8((const uint16_t*)s, n);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    if (text != NULL && text[0] == 0) { free(text); text = NULL; }
    return text;
}
static int fire_dw32_clipboardHas(void) { return IsClipboardFormatAvailable(CF_UNICODETEXT) != 0; }
static unsigned char* fire_dw32_clipboardGetImage(size_t* size) {
    unsigned char* image = NULL;
    HANDLE h;
    *size = 0;
    if (!fire_dw32_openClipboard(NULL)) return NULL;
    if ((h = GetClipboardData(fire_dw32_pngFormat())) != NULL) {
        const void* p = GlobalLock(h);
        SIZE_T n = GlobalSize(h);
        if (p != NULL && n > 0) { image = fire_display_copyBytes(p, n); if (image) *size = n; }
        GlobalUnlock(h);
    } else if ((h = GetClipboardData(CF_DIB)) != NULL) {
        /* a DIB as the bytes of a BMP file: the file header (14 bytes) before it */
        const BITMAPINFOHEADER* bi = (const BITMAPINFOHEADER*)GlobalLock(h);
        SIZE_T n = GlobalSize(h);
        if (bi != NULL && n >= sizeof(BITMAPINFOHEADER)) {
            DWORD colors = bi->biClrUsed ? bi->biClrUsed : (bi->biBitCount <= 8 ? 1u << bi->biBitCount : 0);
            DWORD bits = bi->biSize + colors * 4 + (bi->biCompression == 3 /* BI_BITFIELDS */ && bi->biSize == sizeof(BITMAPINFOHEADER) ? 12 : 0);
            image = (unsigned char*)malloc(n + 14 + 1);
            if (image != NULL) {
                DWORD total = (DWORD)(n + 14), offset = 14 + bits;
                image[0] = 'B'; image[1] = 'M';
                memcpy(image + 2, &total, 4); memset(image + 6, 0, 4); memcpy(image + 10, &offset, 4);
                memcpy(image + 14, bi, n);
                image[n + 14] = 0;
                *size = n + 14;
            }
        }
        if (bi != NULL) GlobalUnlock(h);
    }
    CloseClipboard();
    return image;
}
static int fire_dw32_clipboardHasImage(void) { return IsClipboardFormatAvailable(fire_dw32_pngFormat()) || IsClipboardFormatAvailable(CF_DIB); }
static int fire_dw32_clipboardSetImage(const unsigned char* png, size_t pngSize, const unsigned char* bmp, size_t bmpSize) {
    UINT formats[2];
    HGLOBAL mems[2];
    int count = 0;
    if (png == NULL || pngSize == 0) return 0;
    formats[count] = fire_dw32_pngFormat(); mems[count++] = fire_dw32_global(png, pngSize);
    if (bmp != NULL && bmpSize > 14) { formats[count] = CF_DIB; mems[count++] = fire_dw32_global(bmp + 14, bmpSize - 14); }   /* (the DIB without the file header) */
    return fire_dw32_clipPut(formats, mems, count);
}
static char* fire_dw32_clipboardGetFiles(void) {
    char* paths = NULL;
    HANDLE h;
    if (!IsClipboardFormatAvailable(CF_HDROP) || !fire_dw32_openClipboard(NULL)) return NULL;
    h = GetClipboardData(CF_HDROP);
    if (h != NULL) {
        const unsigned char* p = (const unsigned char*)GlobalLock(h);
        paths = fire_dw32_hdropPaths(p, GlobalSize(h));
        GlobalUnlock(h);
    }
    CloseClipboard();
    return paths;
}
static int fire_dw32_clipboardHasFiles(void) { return IsClipboardFormatAvailable(CF_HDROP) != 0; }
static int fire_dw32_clipboardSetFiles(const char* paths) {
    WCHAR* wide = fire_dw32_wide(paths);
    size_t n, i;
    HGLOBAL mem;
    unsigned char* drop;
    UINT f = CF_HDROP;
    if (wide == NULL) return 0;
    n = wcslen(wide);
    mem = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, 20 + (n + 2) * sizeof(WCHAR));
    if (mem == NULL || (drop = (unsigned char*)GlobalLock(mem)) == NULL) { free(wide); if (mem) GlobalFree(mem); return 0; }
    *(DWORD*)(void*)drop = 20;          /* pFiles */
    *(BOOL*)(void*)(drop + 16) = TRUE;  /* fWide */
    memcpy(drop + 20, wide, n * sizeof(WCHAR));
    for (i = 0; i < n; i++) if (((WCHAR*)(void*)(drop + 20))[i] == L'\n') ((WCHAR*)(void*)(drop + 20))[i] = 0;   /* one path per line -> each ends in 0, the list in two */
    GlobalUnlock(mem);
    free(wide);
    return fire_dw32_clipPut(&f, &mem, 1);
}

#endif
