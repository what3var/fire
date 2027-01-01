/* fire native bridge "windows" (C): the natives behind `#import "windows"` - a window that shows a framebuffer of the graphics bridge, and the events of that window.
 * The fire side (Window, EventType - fire source) is the same as in the VM; this file is what its `__GRPHWin...` functions do (the generator calls `__GRPHWinName` as
 * fire_win_WinName). Putting the pixels on the screen and collecting the events is the display that comes with the package, one per platform (platformSources of windows.fireproj: FireDisplayWindow and the
 * fire_display_* functions; fire's own on the desktop - fire_display_select.h -, VGA on DOS, none on a board).
 *
 * C99, part of the generated file after fire_bridge_graphics.h when the program imports "windows". As in the VM, `Tick` collects the events, shows the framebuffer and then
 * runs the callbacks (registered lambdas) on the calling thread with the real global variables; an exception that a callback does not catch is reported and ends only the callback.
 * When the program ends (atexit), the threads of the window managers stop and the windows close - what the static destructors of the C++ bridge did. */
#ifndef FIRE_BRIDGE_WINDOWS_H
#define FIRE_BRIDGE_WINDOWS_H

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#if !defined(_WIN32) && (defined(__unix__) || defined(__APPLE__))
#  include <unistd.h>   /* (getpid: Window.DefaultClass of "windowClass": "instance") */
#endif
#include "fire_display_c.h"   /* (and before this file the display of the platform: platformSources of windows.fireproj) */

typedef struct FireWinCallback { int type; Value lam; } FireWinCallback;

/* A window manager's thread needs the fire threads (the GIL, host services; the generator switches them on when the program can start one), not the
 * browser. Where windows may only live on the main thread (macOS; FIRE_WINDOW_COOPERATIVE elsewhere, for tests) the thread only gives the beat: it asks the
 * program for a cycle about 60 times a second, and the program opens, pumps and shows the windows itself (FIRE_WINDOW_COOP). */
#if (defined(FIRE_THREADS) || defined(FIRE_LIBRARY)) && !defined(__EMSCRIPTEN__) && !defined(FIRE_WINDOW_NO_THREADS)
/* (FIRE_WINDOW_NO_THREADS: a platform whose fire threads are tasks of its own scheduler - DOS: the program shows its windows itself)
 * (in the library for the VM the threads are those of the platform; the program's cycles and the holds on its end are the VM's: fire_rt.h's host services) */
#define FIRE_WINDOW_THREADS 1
#if defined(__APPLE__) || defined(FIRE_WINDOW_COOPERATIVE)
#define FIRE_WINDOW_COOP 1
#endif
typedef fire_mutex FireWinMutex;
static void fire_winb_mutexInit(FireWinMutex* m) { fire_mutex_init(m); }
static void fire_winb_lock(FireWinMutex* m) { fire_mutex_lock(m); }
static void fire_winb_unlock(FireWinMutex* m) { fire_mutex_unlock(m); }
#else
typedef struct FireWinMutex { int unused; } FireWinMutex;
static void fire_winb_mutexInit(FireWinMutex* m) { m->unused = 0; }
static void fire_winb_lock(FireWinMutex* m) { (void)m; }
static void fire_winb_unlock(FireWinMutex* m) { (void)m; }
#endif

/* What the program and the thread of a window manager share of one window. The OS window (display) belongs to the thread that opens and pumps it: the
 * program's thread (Tick, a manager that runs there) or the manager's thread (Window.Show) - a window system serves a window only on the thread that created it. */
typedef struct FireWinShared {
    FireWinMutex m;
    FireDisplayWindow display;
    char* title;                  /* (UTF-8; Window.Title replaces it under m: a window opened later - also afresh on another thread - takes it) */
    int titleReq;                 /* Window.Title changed: for the thread */
    char* cls;                    /* Window.WindowClass (UTF-8; NULL: the display's default) - kept as the title */
    int clsReq;                   /* changed: for the thread */
    long long handle;             /* Window.WindowHandle as the thread saw it last (0: not open) */
    long long ownerHandle;        /* Window.Owner: the handle of the owner (0: none) - the window stays above it; ownerModal: Show(true), the owner takes no input */
    int ownerModal, ownerReq;     /* (ownerReq: new for the thread) */
    int activateReq;              /* Window.Activate: for the thread (the display brings the window forward) */
    int width, height;            /* the size it opens with */
    int opened, failed;
    const char* idleHome;         /* opened by the main program, whose waits pump it (fire_winb_idlePump): the token of its thread (NULL: none) */
    int idleClosed;               /* the system closed it meanwhile */
    /* between the program and the manager's thread (under m) */
    FireDisplayEvents inbox;      /* the events the thread fetched */
    int closed;                   /* the thread saw the window close */
    uint32_t* front;              /* the frame the program published last */
    int frontW, frontH;
    int frontNew;
    int vsyncReq, touchReq;       /* settings for the thread */
    int sizeReqW, sizeReqH;       /* a new size of the window for the thread (0: none) */
    int fixedSize;                /* Window.Resizable = false (0: the user may resize it) */
    int limMinW, limMinH, limMaxW, limMaxH;   /* Window.MinWidth, MinHeight, MaxWidth, MaxHeight (pixels of the window as SetSize counts them; 0: no limit) */
    int limReq;                   /* the limits changed: for the thread (the display is told before the window opens and whenever they change) */
    int cursorReq;                /* a new cursor for the thread (-1: none) */
    int textRect[4], textRectReq; /* where the program's text cursor is (Window.SetTextInputArea), for the thread (textRectReq: new) */
    int dark, darkReq;            /* Window.Dark (0 as the system, 1 light, 2 dark; darkReq: new for the thread) */
    int backdropReq;              /* what the desktop should show behind the window (FIRE_BACKDROP_*; -1: nothing new) */
    int backdrop;                 /* what it shows (the answer of the display) */
    int styleReq, style;          /* Window.Frameless / TopMost (FIRE_STYLE_* bits; -1: nothing new), and what the display gave */
    int caption[FIRE_CAPTION_MAX * 5], captionCount, captionReq;   /* Window.SetTitleBarAreas: kind, x, y, w, h each (captionReq: new for the thread) */
    int fullscreenReq;            /* Window.Fullscreen for the thread (0/1; -1: nothing new) */
    int fullscreenWant, fullscreen;   /* what the program asked for last (it follows the display when that changes by itself), and the display's state */
    int moveReq, moveX, moveY;    /* Window.SetPosition for the thread (screen pixels) */
    int beginMoveReq;             /* Window.BeginMove: the user moves the window with the held button */
    int winOpReq, winState;       /* Window.Minimize/Maximize/Restore/BeginResize (FIRE_WINOP_*; -1: nothing new), and the state the display said last (1 maximized, 2 minimized) */
    int workReq, work[4], workKnown;   /* Window.WorkArea: asked for, and the answer (x, y, w, h of the desktop without its panels) */
    int posWatch, pos[2], posKnown;    /* Window.Position: asked for once (then followed every cycle), and where the window is */
    int size[2], sizeKnown;            /* Window.Size: the size of the window on the screen (followed with Position) */
    uint32_t* iconReq; int iconW, iconH, iconSet;   /* Window.SetIcon: the picture asked for (RGBA, a copy; NULL with iconSet: none) */
    int clickThrough, shapeReset;   /* Window.ClickThrough: clicks go through the transparent pixels (the shape follows every frame); switched off: the whole window again */
    int* shape; int shapeCount, shapeCap, shapeW, shapeH;   /* the shape the window has now: rectangles x, y, w, h of the pixels that are not transparent */
    double scale;                 /* pixels of the screen per logical pixel (the display's answer, 0: not known yet) */
    int dragReq, dragDone, dragResult;   /* Window.StartDrag for the thread: what is dragged (UTF-8; the paths one per line), and its answer */
    char* dragText;
    char* dragFiles;
    int release;                  /* the window is gone: the thread closes it and frees this */
    int frontArea[4], frontPart;  /* what changed in the published frames since the thread showed one (x, y, w, h; frontPart 0: all of it) */
    fire_present_fn frontFn;      /* the presenter of the framebuffer when the frame was published (scene3d DirectDrawing), or NULL */
    void* frontCtx;
    /* the thread's own */
    uint32_t* shown;
    int shownW, shownH;
    int shownArea[4], shownPart;
    fire_present_fn shownFn;
    void* shownCtx;
    int refresh;                  /* cycles since a presenter showed the frame last (it is shown again now and then, not every cycle) */
    /* who shows the window (on the thread that owns it): the display, or a presenter (direct: the display gave the window to presentFn) */
    int direct;
    fire_present_fn presentFn;
    void* presentCtx;
    fire_native_window native;    /* the handles the presenter got last */
    fire_present_fn failedFn;     /* a presenter that could not show this window: not asked again until another one is attached */
    void* failedCtx;
    int seen; uint32_t seenChanges;   /* a frame was presented (on the program's side), and how far the framebuffer's count of changes was then */
} FireWinShared;

static FireWinShared* fire_winb_sharedNew(const char* title, int width, int height) {
    FireWinShared* s = (FireWinShared*)calloc(1, sizeof(FireWinShared));
    if (s == NULL) fatal("Out of memory.");
    fire_winb_mutexInit(&s->m);
    fire_display_init(&s->display);
    s->title = fire_gfx_strdup(title ? title : "");
    s->width = width; s->height = height;
    s->vsyncReq = -1; s->touchReq = -1;
    s->cursorReq = -1;
    s->backdropReq = -1;
    s->styleReq = -1;
    s->fullscreenReq = -1;
    s->winOpReq = -1;
    return s;
}
/* Window.MinWidth ... MaxHeight: `*w` x `*h` kept inside the limits (0: none; where the largest is below the smallest, the smallest wins - the display is told the
 * same, see fire_winb_applyLimits). The size of a window that is not Resizable is not limited by this: the program may size it. */
static void fire_winb_clamp(const FireWinShared* s, int* w, int* h) {
    if (s->limMaxW > 0 && *w > s->limMaxW) *w = s->limMaxW;
    if (s->limMaxH > 0 && *h > s->limMaxH) *h = s->limMaxH;
    if (s->limMinW > 0 && *w < s->limMinW) *w = s->limMinW;
    if (s->limMinH > 0 && *h < s->limMinH) *h = s->limMinH;
}
/* Tells the display the limits (Window.Resizable, MinWidth...; also before it opens: it keeps them for the window it makes). On the thread that owns the window. */
static void fire_winb_applyLimits(FireWinShared* s) {
    if (!s->limReq) return;
    s->limReq = 0;
#ifdef FIRE_DISPLAY_LIMITS
    fire_display_setLimits(&s->display, s->fixedSize ? 0 : 1, s->limMinW, s->limMinH, s->limMaxW, s->limMaxH);
#endif
}
/* Shows a frame in the window (on the thread that owns it): through the presenter of the framebuffer (`fn`; it draws into the window itself and lays the frame over its picture),
 * or - without one, or when it cannot - as the display shows framebuffers. */
static void fire_winb_showArea(FireWinShared* s, fire_present_fn fn, void* ctx, const uint32_t* pixels, int width, int height, const int* area);
#ifdef FIRE_DISPLAY_PLACEMENT
/* Window.ClickThrough: the pixels that are not transparent as rectangles (the runs of a row; rows with the same runs one rectangle) - handed to the display only when
 * they changed (a character that blinks changes nothing of it). */
static void fire_winb_shapeAdd(int** list, int* count, int* cap, int x, int y, int w, int h) {
    if (*count + 4 > *cap) {
        int grown = *cap ? *cap * 2 : 256;
        int* bigger;
        while (grown < *count + 4) grown *= 2;
        bigger = (int*)realloc(*list, sizeof(int) * (size_t)grown);
        if (bigger == NULL) fatal("Out of memory.");
        *list = bigger; *cap = grown;
    }
    (*list)[*count] = x; (*list)[*count + 1] = y; (*list)[*count + 2] = w; (*list)[*count + 3] = h;
    *count += 4;
}
static void fire_winb_shapeFrom(FireWinShared* s, const uint32_t* pixels, int width, int height) {
    int* rects = NULL; int count = 0, cap = 0;
    int* open = NULL; int openCount = 0, openCap = 0;   /* the runs of the rows above (x, y0, w, h) that the next row may make longer */
    int* runs = NULL; int runCount = 0, runCap = 0;
    int row, col, i, same;
    for (row = 0; row < height; row++) {
        const uint32_t* line = pixels + (size_t)row * (size_t)width;
        runCount = 0;
        col = 0;
        while (col < width) {
            int start;
            while (col < width && (line[col] >> 24) == 0) col++;
            if (col >= width) break;
            start = col;
            while (col < width && (line[col] >> 24) != 0) col++;
            fire_winb_shapeAdd(&runs, &runCount, &runCap, start, row, col - start, 1);
        }
        same = runCount == openCount;
        for (i = 0; same && i < runCount; i += 4) same = runs[i] == open[i] && runs[i + 2] == open[i + 2];
        if (same) { for (i = 0; i < openCount; i += 4) open[i + 3]++; continue; }
        for (i = 0; i < openCount; i += 4) fire_winb_shapeAdd(&rects, &count, &cap, open[i], open[i + 1], open[i + 2], open[i + 3]);
        openCount = 0;
        for (i = 0; i < runCount; i += 4) fire_winb_shapeAdd(&open, &openCount, &openCap, runs[i], runs[i + 1], runs[i + 2], 1);
    }
    for (i = 0; i < openCount; i += 4) fire_winb_shapeAdd(&rects, &count, &cap, open[i], open[i + 1], open[i + 2], open[i + 3]);
    free(open); free(runs);
    if (count != s->shapeCount || width != s->shapeW || height != s->shapeH || (count > 0 && memcmp(rects, s->shape, sizeof(int) * (size_t)count) != 0)) {
        fire_display_setInputShape(&s->display, rects, count / 4, width, height);
        free(s->shape);
        s->shape = rects; s->shapeCount = count; s->shapeCap = cap; s->shapeW = width; s->shapeH = height;
    } else free(rects);
}
#endif
static void fire_winb_show(FireWinShared* s, fire_present_fn fn, void* ctx, const uint32_t* pixels, int width, int height) { fire_winb_showArea(s, fn, ctx, pixels, width, height, NULL); }
/* (`area`: only it changed since the last frame - x, y, w, h; NULL: all of it) */
static void fire_winb_showArea(FireWinShared* s, fire_present_fn fn, void* ctx, const uint32_t* pixels, int width, int height, const int* area) {
    if (s->direct && (fn != s->presentFn || ctx != s->presentCtx)) {
        /* the presenter is gone (or another one came): it lets go of the window, and the display takes it back */
        s->presentFn(s->presentCtx, 0, &s->native, NULL, 0, 0);
        s->direct = 0;
        fire_display_restore(&s->display);
    }
    if (fn != NULL && !(fn == s->failedFn && ctx == s->failedCtx)) {
        fire_native_window before = s->native;
        if (fire_display_native(&s->display, &s->native)) {
            /* (the display made its OS window anew - another visual for a transparent backdrop: the presenter lets go of the old one first) */
            if (s->direct && (before.kind != s->native.kind || before.a != s->native.a || before.b != s->native.b || before.id != s->native.id)) fn(ctx, 0, &before, NULL, 0, 0);
            s->direct = 1; s->presentFn = fn; s->presentCtx = ctx;
            if (fn(ctx, 1, &s->native, pixels, width, height)) return;
            fn(ctx, 0, &s->native, NULL, 0, 0);
            s->direct = 0;
            fire_display_restore(&s->display);
        }
        s->failedFn = fn; s->failedCtx = ctx;
    }
    if (pixels == NULL) return;   /* (a frame only for the presenter, which could not show it: the next one comes with its pixels) */
#ifdef FIRE_DISPLAY_PLACEMENT
    /* (a frame in which nothing changed - an empty area - has the shape of the one before: no look at all its pixels, 60 times a second for an idle window) */
    if (s->clickThrough && !(area != NULL && (area[2] <= 0 || area[3] <= 0) && s->shapeCount >= 0 && s->shapeW == width && s->shapeH == height))
        fire_winb_shapeFrom(s, pixels, width, height);
#endif
#ifdef FIRE_DISPLAY_PRESENT_AREA
    if (area != NULL && fn == NULL) { fire_display_presentArea(&s->display, pixels, width, height, area[0], area[1], area[2], area[3]); return; }
#else
    (void)area;   /* (a display without partial present shows the whole frame) */
#endif
    fire_display_present(&s->display, pixels, width, height);
}

/* The union of two areas (x, y, w, h) into `a`. */
static void fire_winb_unionArea(int* a, const int* b) {
    int x0 = a[0] < b[0] ? a[0] : b[0], y0 = a[1] < b[1] ? a[1] : b[1];
    int x1 = a[0] + a[2] > b[0] + b[2] ? a[0] + a[2] : b[0] + b[2], y1 = a[1] + a[3] > b[1] + b[3] ? a[1] + a[3] : b[1] + b[3];
    a[0] = x0; a[1] = y0; a[2] = x1 - x0; a[3] = y1 - y0;
}

/* Frees it (and closes the OS window). */
static void fire_winb_sharedDelete(FireWinShared* s) {
    if (s == NULL) return;
    if (s->direct) { s->presentFn(s->presentCtx, 0, &s->native, NULL, 0, 0); s->direct = 0; }   /* (the presenter lets go of the window before it closes) */
    fire_display_close(&s->display);
    fire_display_eventsFree(&s->inbox);
    free(s->dragText);
    free(s->dragFiles);
    free(s->front);
    free(s->shown);
    free(s->title);
    free(s->cls);
    free(s->iconReq);
    free(s->shape);
    free(s);
}
/* A window that starts afresh (on another thread): its title and its class go with it. */
static FireWinShared* fire_winb_sharedFresh(const FireWinShared* old, int width, int height) {
    FireWinShared* s = fire_winb_sharedNew(old->title, width, height);
    if (old->cls != NULL) s->cls = fire_gfx_strdup(old->cls);
    s->fixedSize = old->fixedSize;
    s->limMinW = old->limMinW; s->limMinH = old->limMinH; s->limMaxW = old->limMaxW; s->limMaxH = old->limMaxH;
    s->limReq = 1;
    return s;
}

struct FireWinMgr;

typedef struct FireWinState {
    FireWinShared* sh;
    FireGfxFramebuffer* fb;
    struct FireWinMgr* mgr;
    int vsync;
    FireWinCallback* callbacks; fire_gfx_size callbackCount, callbackCap;
    FireDisplayEvents queue;   /* the events for NextEvent (only once EnableEvents was called) */
    fire_gfx_size queueHead;
    int queueOn;
    int touchMouse;            /* Window.TouchMouse */
    int autoResize;            /* Window.AutoResize (AutoResizeMode): 0 None - the picture is stretched; 1 Trivial - a resize of the window resizes the framebuffer; 2 Fluent - and the program
                                * goes on cycling while the user still drags the edge (fire_winb_liveHere: where the desktop blocks the loop meanwhile) */
    int liveBusy;              /* a live cycle runs (Fluent): the cycle it runs does not start another */
    int blocked;               /* a modal window of its manager is open: its input is dropped (Window.Show(true)) */
    int autoClose;             /* a close request (the frame's button) closes the window (Window.AutoClose) */
    int closeRequested;
    int area[4], areaSet;      /* Window.PresentArea: only this changed for the next frame (areaSet 0: all of it) */
} FireWinState;

static void fire_winb_stateDelete(FireWinState* w) {
    fire_gfx_size i;
    if (w == NULL) return;
    for (i = 0; i < w->callbackCount; i++) release(w->callbacks[i].lam);
    free(w->callbacks);
    fire_display_eventsFree(&w->queue);
    if (w->fb) fire_gfx_fbRelease(w->fb);
    fire_winb_sharedDelete(w->sh);
    free(w);
}

#define FIRE_WIN_MAX_QUEUED_EVENTS 4096

/* ---------------------------------------------------------------------------------------------------------------------------------------------
 * Window managers (fire's WindowManager, docs/ui/README.md): a manager cycles the windows attached to it - on the program's thread (Tick/Run), or, once started,
 * with a thread of its own that opens the OS windows, fetches their events and shows the last frame the program published, about 60 times a second. The
 * program's side of a cycle (callbacks, the queue, drawing) still runs on the program's thread: the thread asks the main program (hostRequest) to run the
 * manager's service lambda at its next safe point.
 * --------------------------------------------------------------------------------------------------------------------------------------------- */
typedef struct FireWinMgr {
    FireWinMutex m;
    FireWinShared** shown; fire_gfx_size shownCount, shownCap;      /* the windows its thread shows (under m) */
    FireWinState** attached; fire_gfx_size attachedCount, attachedCap;   /* the program's view */
    fire_atomic32 stop;
    fire_atomic32 pending;     /* a cycle was asked for and has not run yet */
    Value service;
#ifdef FIRE_WINDOW_THREADS
    fire_thread* thread;
    fire_mutex cycleM;
    fire_cond cycleCv;
    uint64_t cycles;
#endif
} FireWinMgr;

#ifdef FIRE_WINDOW_THREADS
static int fire_winb_started(const FireWinMgr* m) { return m->thread != NULL; }
#ifdef FIRE_WINDOW_COOP
static int fire_winb_ownsWindows(const FireWinMgr* m) { (void)m; return 0; }
#else
static int fire_winb_ownsWindows(const FireWinMgr* m) { return m->thread != NULL; }
#endif
#else
static int fire_winb_started(const FireWinMgr* m) { (void)m; return 0; }
static int fire_winb_ownsWindows(const FireWinMgr* m) { (void)m; return 0; }
#endif

/* The windows and the managers by id (index 0 is not used, ids are not used again). The managers are made first and destroyed last: the windows stop their threads when they go. */
static FireWinState** g_fireWinList; static fire_gfx_size g_fireWinCount, g_fireWinCap;
static FireWinMgr** g_fireWinMgrs; static fire_gfx_size g_fireWinMgrCount, g_fireWinMgrCap;
static int g_fireWinReady;

static void fire_winb_atExit(void);
static void fire_winb_ready(void) {
    if (g_fireWinReady) return;
    g_fireWinReady = 1;
    if (!fire_gfx_grow((void**)&g_fireWinList, &g_fireWinCap, 0, sizeof(FireWinState*)) || !fire_gfx_grow((void**)&g_fireWinMgrs, &g_fireWinMgrCap, 0, sizeof(FireWinMgr*))) fatal("Out of memory.");
    g_fireWinList[0] = NULL; g_fireWinCount = 1;
    g_fireWinMgrs[0] = NULL; g_fireWinMgrCount = 1;
    atexit(fire_winb_atExit);
}

FIRE_NORETURN static void fire_winb_noResource(int64_t i) {
    char text[96];
    snprintf(text, sizeof text, "No resource with ID %lld (unknown or already destroyed).", (long long)i);
    fatal(text);
}

static FireWinState* fire_winb_windowOf(Value id) {
    int64_t i = (int32_t)id.i;
    fire_winb_ready();
    if (i > 0 && (fire_gfx_size)i < g_fireWinCount && g_fireWinList[(fire_gfx_size)i]) return g_fireWinList[(fire_gfx_size)i];
    fire_winb_noResource(i);
    return NULL;
}

/* A string argument as UTF-8 (malloc; the caller frees it). */
static char* fire_winb_toUtf8(Value v) {
    const Str* s = strOf(v);
    const fire_char16* c = s->data;
    char* out = (char*)malloc(blockSize(1, s->length, 3));
    fire_gfx_size n = 0;
    FireLen i;
    if (out == NULL) fatal("Out of memory.");
    for (i = 0; i < s->length; i++) {
        uint32_t u = c[i];
        if (u >= 0xD800 && u < 0xDC00 && i + 1 < s->length && c[i + 1] >= 0xDC00 && c[i + 1] < 0xE000) { u = 0x10000 + ((u - 0xD800) << 10) + (c[i + 1] - 0xDC00); i++; }
        if (u < 0x80) out[n++] = (char)u;
        else if (u < 0x800) { out[n++] = (char)(0xC0 | (u >> 6)); out[n++] = (char)(0x80 | (u & 0x3F)); }
        else if (u < 0x10000) { out[n++] = (char)(0xE0 | (u >> 12)); out[n++] = (char)(0x80 | ((u >> 6) & 0x3F)); out[n++] = (char)(0x80 | (u & 0x3F)); }
        else { out[n++] = (char)(0xF0 | (u >> 18)); out[n++] = (char)(0x80 | ((u >> 12) & 0x3F)); out[n++] = (char)(0x80 | ((u >> 6) & 0x3F)); out[n++] = (char)(0x80 | (u & 0x3F)); }
    }
    out[n] = 0;
    return out;
}
static Value fire_winb_utf8Str(const char* text, OwnList* list) {
    fire_gfx_size len = strlen(text), i = 0, count = 0;
    fire_char16* w = (fire_char16*)malloc(sizeof(fire_char16) * (len * 2 + 1));
    Str* s;
    if (w == NULL) fatal("Out of memory.");
    while (i < len) {
        unsigned char b = (unsigned char)text[i];
        uint32_t u;
        fire_gfx_size n, k;
        if (b < 0x80) { u = b; n = 1; } else if ((b >> 5) == 6) { u = b & 0x1F; n = 2; } else if ((b >> 4) == 14) { u = b & 0x0F; n = 3; } else if ((b >> 3) == 30) { u = b & 0x07; n = 4; } else { u = 0xFFFD; n = 1; }
        if (i + n > len) { u = 0xFFFD; n = 1; } else for (k = 1; k < n; k++) u = (u << 6) | ((unsigned char)text[i + k] & 0x3F);
        i += n;
        if (u >= 0x10000) { u -= 0x10000; w[count++] = (fire_char16)(0xD800 + (u >> 10)); w[count++] = (fire_char16)(0xDC00 + (u & 0x3FF)); } else w[count++] = (fire_char16)u;
    }
    s = allocStr((FireLen)count, list);
    if (count) memcpy(strChars(s), w, count * sizeof(fire_char16));
    free(w);
    return StrV(s);
}

/* The paths of a drop (one per line in `data`) as an array of strings. */
static Value fire_winb_paths(const char* data, OwnList* list) {
    fire_gfx_size count = 0, i = 0;
    const char* p;
    Arr* a;
    if (data == NULL || data[0] == 0) return ArrV(allocArr(0, list));
    for (p = data; *p; p++) if (*p == '\n') count++;
    count++;
    a = allocArr((FireLen)count, list);
    p = data;
    while (i < count) {
        const char* end = strchr(p, '\n');
        fire_gfx_size n = end ? (fire_gfx_size)(end - p) : strlen(p);
        char* line = (char*)malloc(n + 1);
        if (line == NULL) fatal("Out of memory.");
        memcpy(line, p, n);
        line[n] = 0;
        arrItems(a)[i] = fire_winb_utf8Str(line, list);
        retain(arrItems(a)[i]);
        free(line);
        i++;
        p = end ? end + 1 : p + n;
    }
    return ArrV(a);
}

/* The number of parameters a callback for this event type must have (EventCallback.CheckParameters). */
static uint32_t fire_winb_callbackParams(int type) {
    switch (type) {
        case FIRE_EV_KEY_DOWN: case FIRE_EV_KEY_UP: case FIRE_EV_MOUSE_SCROLL: return 4;
        case FIRE_EV_MOUSE_MOVE_REL: case FIRE_EV_MOUSE_MOVE: case FIRE_EV_MOUSE_UP: case FIRE_EV_MOUSE_DOWN: return 3;
        case FIRE_EV_TEXT_INPUT: return 1;
        case FIRE_EV_RESIZE: case FIRE_EV_JOY_BUTTON_DOWN: case FIRE_EV_JOY_BUTTON_UP: return 2;
        case FIRE_EV_JOY_AXIS: case FIRE_EV_JOY_HAT: return 3;
        case FIRE_EV_TOUCH_DOWN: case FIRE_EV_TOUCH_MOVE: case FIRE_EV_TOUCH_UP: return 4;
        case FIRE_EV_JOY_ADDED: case FIRE_EV_JOY_REMOVED: return 1;
        case FIRE_EV_DROP_FILES: case FIRE_EV_DROP_TEXT: return 3;
        case FIRE_EV_DRAG_HOVER: return 2;
        case FIRE_EV_DRAG_LEAVE: return 0;
        case FIRE_EV_TEXT_EDITING: return 3;
        case FIRE_EV_SCALE: return 1;
        default: return 0;
    }
}

/* Runs one callback like a nested lambda: the real globals. An exception that leaves it is kept (fire_rt.h fire_cbCall, SPEC 8.1.4): g_unwind.active is set,
 * the callers stop dispatching and return, and the call site of the native (Tick, Pump) throws it - or a host service reports it. */
static void fire_winb_runCallback(Value lam, int argc, const Value* args) {
    OwnList scratch;
    ownListInit(&scratch, poolMark(), NULL);
    fire_cbCall(lam, argc, args, &scratch);
    leave(&scratch);
}

static void fire_winb_dispatch(FireWinState* w, const FireDisplayEvent* e) {
    FireWinCallback* mine;   /* a callback may register or unregister callbacks */
    fire_gfx_size count = 0, i;
    if (w->callbackCount == 0) return;
    mine = (FireWinCallback*)malloc(sizeof(FireWinCallback) * w->callbackCount);
    if (mine == NULL) fatal("Out of memory.");
    for (i = 0; i < w->callbackCount; i++) if (w->callbacks[i].type == e->type) { mine[count++] = w->callbacks[i]; retain(w->callbacks[i].lam); }
    for (i = 0; i < count; i++) {
        OwnList scratch;
        Value a[4];
        int n = 0;
        ownListInit(&scratch, poolMark(), NULL);
        switch (e->type) {
            case FIRE_EV_KEY_DOWN: case FIRE_EV_KEY_UP: a[0] = Int(e->keyCode); a[1] = Int(e->scanCode); a[2] = Int(e->modifier); a[3] = Bool(e->repeat != 0); n = 4; break;
            case FIRE_EV_MOUSE_DOWN: case FIRE_EV_MOUSE_UP: a[0] = Int(e->button); a[1] = Float(e->x); a[2] = Float(e->y); n = 3; break;
            case FIRE_EV_MOUSE_MOVE: a[0] = Float(e->x); a[1] = Float(e->y); a[2] = Int(e->buttonState); n = 3; break;
            case FIRE_EV_MOUSE_MOVE_REL: a[0] = Float(e->xrel); a[1] = Float(e->yrel); a[2] = Int(e->buttonState); n = 3; break;
            case FIRE_EV_MOUSE_SCROLL: a[0] = Float(e->scrollX); a[1] = Float(e->scrollY); a[2] = Float(e->x); a[3] = Float(e->y); n = 4; break;
            case FIRE_EV_TEXT_INPUT: a[0] = fire_winb_utf8Str(e->text, &scratch); n = 1; break;
            case FIRE_EV_RESIZE: a[0] = Int(e->width); a[1] = Int(e->height); n = 2; break;
            case FIRE_EV_TOUCH_DOWN: case FIRE_EV_TOUCH_MOVE: case FIRE_EV_TOUCH_UP: a[0] = Int(e->finger); a[1] = Float(e->x); a[2] = Float(e->y); a[3] = Float(e->pressure); n = 4; break;
            case FIRE_EV_JOY_AXIS: a[0] = Int(e->joystick); a[1] = Int(e->index); a[2] = Float(e->value); n = 3; break;
            case FIRE_EV_JOY_HAT: a[0] = Int(e->joystick); a[1] = Int(e->index); a[2] = Int((int64_t)e->value); n = 3; break;
            case FIRE_EV_JOY_BUTTON_DOWN: case FIRE_EV_JOY_BUTTON_UP: a[0] = Int(e->joystick); a[1] = Int(e->index); n = 2; break;
            case FIRE_EV_JOY_ADDED: case FIRE_EV_JOY_REMOVED: a[0] = Int(e->joystick); n = 1; break;
            case FIRE_EV_DROP_FILES: a[0] = fire_winb_paths(e->data, &scratch); a[1] = Float(e->x); a[2] = Float(e->y); n = 3; break;
            case FIRE_EV_DROP_TEXT: a[0] = fire_winb_utf8Str(e->data ? e->data : "", &scratch); a[1] = Float(e->x); a[2] = Float(e->y); n = 3; break;
            case FIRE_EV_DRAG_HOVER: a[0] = Float(e->x); a[1] = Float(e->y); n = 2; break;
            case FIRE_EV_TEXT_EDITING: a[0] = fire_winb_utf8Str(e->data ? e->data : "", &scratch); a[1] = Int(e->cursor); a[2] = Int(e->selection); n = 3; break;
            case FIRE_EV_SCALE: a[0] = Float(e->value); n = 1; break;
            default: break;
        }
#ifdef FIRE_RT_GROUP_CALL
        /* (a native build with tasks: the handler is a member of the main program's group - when it waits, the window goes on; docs/ROADMAP_TASKS.md step 5) */
        if (!fire_groupCall(mine[i].lam, n, a))
#endif
        fire_winb_runCallback(mine[i].lam, n, a);
        leave(&scratch);
        release(mine[i].lam);
        if (g_unwind.active) {
            /* (a callback threw - or the program leaves: the other callbacks of the event do not run) */
            for (i = i + 1; i < count; i++) release(mine[i].lam);
            break;
        }
    }
    free(mine);
}

static FireWinMgr* fire_winb_mgrOf(Value id) {
    int64_t i = (int32_t)id.i;
    fire_winb_ready();
    if (i > 0 && (fire_gfx_size)i < g_fireWinMgrCount && g_fireWinMgrs[(fire_gfx_size)i]) return g_fireWinMgrs[(fire_gfx_size)i];
    {
        char text[64];
        snprintf(text, sizeof text, "No window manager with ID %lld.", (long long)i);
        fatal(text);
    }
    return NULL;
}

/* Does a manager's thread own the OS window (it opens and pumps it)? */
static int fire_winb_threaded(const FireWinState* w) { return w->mgr && fire_winb_ownsWindows(w->mgr); }

/* The events that a blocked window still gets: a resize and the end of the program. */
static void fire_winb_dropBlocked(FireWinState* w, FireDisplayEvents* events) {
    fire_gfx_size i, k = 0;
    if (!w->blocked) {
        /* AutoClose: the request closes the window (its handlers still hear of it) */
        if (w->autoClose)
            for (i = 0; i < events->count; i++) if (events->items[i].type == FIRE_EV_CLOSE_REQUEST) w->closeRequested = 1;
        return;
    }
    for (i = 0; i < events->count; i++) {
        if (events->items[i].type == FIRE_EV_RESIZE || events->items[i].type == FIRE_EV_CLOSE) events->items[k++] = events->items[i];
        else { free(events->items[i].data); events->items[i].data = NULL; }
    }
    events->count = k;
}

/* Opens the OS window on the calling thread (once); 0 when it cannot be opened (no display). */
/* What the program asked for of the window that only the display can do (on the thread that owns the window, under s->m when it is threaded): where the text cursor is,
 * what lies behind the window; and what the display says about its scale. */
static void fire_winb_applyRequests(FireWinShared* s) {
    fire_winb_applyLimits(s);   /* (before anything that sizes the window: X11 says the limits before it resizes a window of fixed size) */
#ifdef FIRE_DISPLAY_TITLE
    if (s->titleReq) { fire_display_setTitle(&s->display, s->title != NULL ? s->title : ""); s->titleReq = 0; }
#else
    s->titleReq = 0;   /* (a display without it: the text is only kept) */
#endif
#ifdef FIRE_DISPLAY_CLASS
    if (s->clsReq) { fire_display_setClass(&s->display, s->cls != NULL ? s->cls : ""); s->clsReq = 0; }
    s->handle = fire_display_handle(&s->display);
#else
    s->clsReq = 0;
#endif
#ifdef FIRE_DISPLAY_OWNER
    if (s->ownerReq) { fire_display_setOwner(&s->display, s->ownerHandle, s->ownerModal); s->ownerReq = 0; }
    if (s->activateReq) { fire_display_activate(&s->display); s->activateReq = 0; }
#else
    s->ownerReq = 0;
    s->activateReq = 0;
#endif
#ifdef FIRE_DISPLAY_TEXT_INPUT_RECT
    if (s->textRectReq) { fire_display_setTextInputRect(&s->display, s->textRect[0], s->textRect[1], s->textRect[2], s->textRect[3]); s->textRectReq = 0; }
#endif
#ifdef FIRE_DISPLAY_PLACEMENT
    /* (the style first: a frame that goes or comes changes what the desktop composes - the backdrop is asked for the window as it will be) */
    if (s->styleReq >= 0) { s->style = fire_display_setStyle(&s->display, s->styleReq); s->styleReq = -1; }
#ifdef FIRE_DISPLAY_CAPTION
    if (s->captionReq) { fire_display_setCaption(&s->display, s->caption, s->captionCount); s->captionReq = 0; }
#endif
#endif
#ifdef FIRE_DISPLAY_FULLSCREEN
    /* (Window.Fullscreen; then the state - a window manager answers later, the user may leave full screen in the browser with Esc: what the program asked
     * for follows a change the display reports) */
    if (s->fullscreenReq >= 0) { fire_display_setFullscreen(&s->display, s->fullscreenReq); s->fullscreenReq = -1; }
    {
        int now = fire_display_fullscreen(&s->display) != 0;
        if (now != s->fullscreen) { s->fullscreen = now; s->fullscreenWant = now; }
    }
#else
    s->fullscreenReq = -1;
#endif
    /* (before the backdrop: it comes in the right variant at once) */
#ifdef FIRE_DISPLAY_DARK
    if (s->darkReq) fire_display_setDark(&s->display, s->dark);
#endif
    s->darkReq = 0;
#ifdef FIRE_DISPLAY_BACKDROP
    if (s->backdropReq >= 0) { s->backdrop = fire_display_setBackdrop(&s->display, s->backdropReq); s->backdropReq = -1; }
#else
    s->backdropReq = -1;
#endif
#ifdef FIRE_DISPLAY_SCALE
    s->scale = fire_display_scale(&s->display);
#endif
#ifdef FIRE_DISPLAY_PLACEMENT
    if (s->moveReq) { fire_display_move(&s->display, s->moveX, s->moveY); s->moveReq = 0; }
    if (s->beginMoveReq) { fire_display_beginMove(&s->display); s->beginMoveReq = 0; }
    if (s->winOpReq >= 0) { fire_display_windowOp(&s->display, s->winOpReq); s->winOpReq = -1; }
    s->winState = fire_display_windowOp(&s->display, FIRE_WINOP_STATE);
    if (s->workReq) { s->workKnown = fire_display_workArea(&s->display, s->work); s->workReq = 0; }
    if (s->posWatch) {
        s->posKnown = fire_display_position(&s->display, s->pos);
        s->sizeKnown = fire_display_frameSize(&s->display, s->size);
    }
    if (s->shapeReset) {
        fire_display_setInputShape(&s->display, NULL, -1, 0, 0);
        s->shapeReset = 0; s->shapeCount = -1;
    }
    if (s->iconSet) {
        fire_display_setIcon(&s->display, s->iconReq, s->iconW, s->iconH);
        free(s->iconReq); s->iconReq = NULL; s->iconSet = 0;
    }
#else
    s->styleReq = -1; s->moveReq = 0; s->beginMoveReq = 0; s->workReq = 0; s->winOpReq = -1;
    free(s->iconReq); s->iconReq = NULL; s->iconSet = 0; s->shapeReset = 0;
#endif
}
/* A window that cannot be opened is never silent: it counts as closed, and the error output says so - in the VM the host's (spark: the Output panel). */
static void fire_winb_reportOpenFailure(const FireWinShared* s) {
    char text[600];
    int n = snprintf(text, sizeof text, "error: the window '%.300s' (%dx%d) could not be opened - there is no display to show it on, or the system refused it; it counts as closed.\n",
                     s->title != NULL ? s->title : "", s->width, s->height);
    if (n < 0) return;
    if (n >= (int)sizeof text) n = (int)sizeof text - 1;
#if defined(FIRE_LIBRARY) && !defined(__cplusplus)
    if (g_libraryHost != NULL && g_libraryHost->std_write != NULL && g_libraryHost->std_write(2, (const uint8_t*)text, n) >= 0) return;
#endif
    fputs(text, stderr);
    fflush(stderr);
}

static int fire_winb_ensureOpen(FireWinShared* s, int vsync) {
    if (s->opened) return !s->failed;
    s->opened = 1;
#ifdef FIRE_DISPLAY_PLACEMENT
    /* what was asked before the window opened - SetPosition, Minimize, Maximize (Window.StartupPosition) - is where and how it opens, where the display can:
     * no jump after it showed (what it does not take comes after the opening, as before) */
    if (s->moveReq || s->winOpReq == FIRE_WINOP_MINIMIZE || s->winOpReq == FIRE_WINOP_MAXIMIZE) {
        int state = s->winOpReq == FIRE_WINOP_MINIMIZE || s->winOpReq == FIRE_WINOP_MAXIMIZE ? s->winOpReq : 0;
        int took = fire_display_prepare(&s->display, s->moveReq, s->moveX, s->moveY, state);
        if (took & 1) s->moveReq = 0;
        if (took & 2) s->winOpReq = -1;
    }
#endif
#ifdef FIRE_DISPLAY_CLASS
    /* (the class it is made with: X11 and Wayland tell the desktop before the window shows - its entry, its group) */
    if (s->cls != NULL) { fire_display_setClass(&s->display, s->cls); s->clsReq = 0; }
#endif
#ifdef FIRE_DISPLAY_DARK
    /* (light or dark before it shows: no frame in the wrong colour first) */
    if (s->darkReq && s->dark != 0) { fire_display_setDark(&s->display, s->dark); s->darkReq = 0; }
#endif
#ifdef FIRE_DISPLAY_OWNER
    if (s->styleReq > 0) fire_display_openStyle(&s->display, s->styleReq);
    /* (the owner it is made with: Windows makes it an owned window, X11 says WM_TRANSIENT_FOR and the modal state before it is mapped) */
    if (s->ownerReq) { fire_display_setOwner(&s->display, s->ownerHandle, s->ownerModal); s->ownerReq = 0; }
#endif
    /* (the limits are said before the window is made: it opens inside them, with the frame and the hints they ask for) */
    fire_winb_applyLimits(s);
    fire_winb_clamp(s, &s->width, &s->height);
    if (!fire_display_open(&s->display, s->title, s->width, s->height, vsync)) { s->failed = 1; fire_winb_reportOpenFailure(s); }
    else fire_winb_applyRequests(s);
    return !s->failed;
}

/* ---- the waits of the main program serve its windows (fire_rt.h FIRE_RT_IDLE_HOOKS, ROADMAP_TASKS 5b): what the system has for them goes into their inbox
 *      meanwhile (the program takes it at its next Pump/Tick, but the window repaints and answers the system at once); the wait itself is the system's
 *      (poll on the X server's connection, MsgWaitForMultipleObjects on Win32) together with the runtime's wake signal ---- */
#if defined(FIRE_RT_IDLE_HOOKS)
/* (in the library for the VM the waits are the VM's: it calls fire_pkg_idle on the thread that waits - only that thread's windows are pumped; a window
 * system serves a window only on the thread that created it) */
#ifdef FIRE_TLS_SLOT   /* (TinyCC has no thread-local storage: slots on a key of the platform) */
#define t_winbSelf (*(char*)&FIRE_TLS_SLOT(3))
#define g_winbDisplayBusy (*(int*)&FIRE_TLS_SLOT(4))
#elif defined(FIRE_LIBRARY) && defined(__TINYC__)   /* (... and a library of the VM has no slots: a small block of its own per thread, on a key of the system) */
#if defined(_WIN32)
static int* fire_winb_perThread(void) {
    static volatile LONG key = -1;
    int* p;
    if (key == -1) {
        LONG k = (LONG)TlsAlloc();
        if (InterlockedCompareExchange(&key, k, -1) != -1) TlsFree((DWORD)k);
    }
    p = (int*)TlsGetValue((DWORD)key);
    if (!p && (p = (int*)calloc(2, sizeof(int))) != NULL) TlsSetValue((DWORD)key, p);
    return p;
}
#else
#include <pthread.h>
static pthread_key_t g_winbKey;
static pthread_once_t g_winbKeyOnce = PTHREAD_ONCE_INIT;
static void fire_winb_makeKey(void) { pthread_key_create(&g_winbKey, free); }
static int* fire_winb_perThread(void) {
    int* p;
    pthread_once(&g_winbKeyOnce, fire_winb_makeKey);
    p = (int*)pthread_getspecific(g_winbKey);
    if (!p && (p = (int*)calloc(2, sizeof(int))) != NULL) pthread_setspecific(g_winbKey, p);
    return p;
}
#endif
#define t_winbSelf (*(char*)fire_winb_perThread())
#define g_winbDisplayBusy (fire_winb_perThread()[1])
#elif defined(FIRE_THREADS) || defined(FIRE_LIBRARY)
static FIRE_TLS_KEYWORD char t_winbSelf;
static FIRE_TLS_KEYWORD int g_winbDisplayBusy;   /* (this thread is in a call of the display - the pacing of a frame waits inside it: no pump then) */
#else
static char t_winbSelf;
static int g_winbDisplayBusy;
#endif
static void fire_winb_idlePump(void) {
    fire_gfx_size i;
    if (g_winbDisplayBusy) return;
    g_winbDisplayBusy++;
    for (i = 0; i < g_fireWinCount; i++) {
        FireWinState* w = g_fireWinList[i];
        FireDisplayEvents events = {NULL, 0, 0};
        size_t k;
        if (w == NULL || w->sh->idleHome != &t_winbSelf || w->sh->idleClosed || fire_winb_threaded(w)) continue;
        if (!fire_display_pump(&w->sh->display, &events, w->fb->width, w->fb->height)) w->sh->idleClosed = 1;
        for (k = 0; k < events.count; k++) if (w->sh->inbox.count < FIRE_WIN_MAX_QUEUED_EVENTS) fire_display_push(&w->sh->inbox, &events.items[k]);
        fire_display_eventsFree(&events);
    }
    g_winbDisplayBusy--;
}
#if defined(_WIN32) && defined(FIRE_THREADS) && !defined(FIRE_LIBRARY)
static HANDLE g_winbWakeEvent = NULL;
static void fire_winb_idleWake(void) { SetEvent(g_winbWakeEvent); }
static void fire_winb_idleWait(int64_t ms) { MsgWaitForMultipleObjects(1, &g_winbWakeEvent, FALSE, (DWORD)(ms > 0 ? ms : 0), QS_ALLINPUT); }
static int fire_winb_idleWaitInit(void) { g_winbWakeEvent = CreateEventW(NULL, FALSE, FALSE, NULL); return g_winbWakeEvent != NULL; }
#elif defined(FIRE_THREADS) && !defined(FIRE_LIBRARY) && defined(FIRE_DISPLAY_WAIT_FD) && (defined(__unix__) || defined(__APPLE__))
#include <poll.h>
#include <fcntl.h>
#include <unistd.h>
static int g_winbWake[2] = {-1, -1};
static void fire_winb_idleWake(void) { char c = 1; ssize_t r = write(g_winbWake[1], &c, 1); (void)r; }   /* (a full pipe: a wake is pending already) */
static void fire_winb_idleWait(int64_t ms) {
    struct pollfd fds[9];
    nfds_t n = 1;
    fire_gfx_size i;
    fds[0].fd = g_winbWake[0]; fds[0].events = POLLIN; fds[0].revents = 0;
    for (i = 0; i < g_fireWinCount && n < 9; i++) {
        FireWinState* w = g_fireWinList[i];
        int fd;
        if (w == NULL || w->sh->idleHome != &t_winbSelf || w->sh->idleClosed || fire_winb_threaded(w) || (fd = fire_display_waitFd(&w->sh->display)) < 0) continue;
        fds[n].fd = fd; fds[n].events = POLLIN; fds[n].revents = 0;
        n++;
    }
    if (poll(fds, n, (int)(ms > 0 ? ms : 0)) > 0 && (fds[0].revents & POLLIN)) {
        char buf[64];
        while (read(g_winbWake[0], buf, sizeof buf) > 0) { }
    }
}
/* (can the wait see the events of every window of this thread?) */
static int fire_winb_allPolled(void) {
    fire_gfx_size i;
    int n = 0;
    for (i = 0; i < g_fireWinCount; i++) {
        FireWinState* w = g_fireWinList[i];
        if (w == NULL || w->sh->idleHome != &t_winbSelf || w->sh->idleClosed || fire_winb_threaded(w)) continue;
        if (fire_display_waitFd(&w->sh->display) < 0 || ++n > 8) return 0;
    }
    return 1;
}
static int fire_winb_idleWaitInit(void) {
    if (pipe(g_winbWake) != 0) return 0;
    fcntl(g_winbWake[0], F_SETFL, O_NONBLOCK); fcntl(g_winbWake[1], F_SETFL, O_NONBLOCK);
    fcntl(g_winbWake[0], F_SETFD, FD_CLOEXEC); fcntl(g_winbWake[1], F_SETFD, FD_CLOEXEC);
    return 1;
}
#else
#define FIRE_WINB_NO_IDLE_WAIT 1   /* (the runtime's own wait; the pump still runs at each of its turns) */
#endif
/* (once, at the first window the main program opens) */
static void fire_winb_idleRegister(void) {
    static int done = 0;
    if (done) return;
    done = 1;
#ifdef FIRE_WINB_NO_IDLE_WAIT
    fire_setIdleHooks(fire_winb_idlePump, NULL, NULL);
#else
    if (fire_winb_idleWaitInit()) fire_setIdleHooks(fire_winb_idlePump, fire_winb_idleWait, fire_winb_idleWake);
    else fire_setIdleHooks(fire_winb_idlePump, NULL, NULL);
#endif
}
#define FIRE_WINB_DISPLAY_BEGIN() (g_winbDisplayBusy++)
#define FIRE_WINB_DISPLAY_END() (g_winbDisplayBusy--)
#else
#define FIRE_WINB_DISPLAY_BEGIN() ((void)0)
#define FIRE_WINB_DISPLAY_END() ((void)0)
#endif

/* Opens the window on this thread (Tick, Pump, Present of the program, a cooperative manager): one of the main program is served by its waits. */
static int fire_winb_openHere(FireWinState* w) {
    int first = !w->sh->opened;
    if (!fire_winb_ensureOpen(w->sh, w->vsync)) return 0;
#if defined(FIRE_RT_IDLE_HOOKS)
    if (first && fire_isMainProgram()) { w->sh->idleHome = &t_winbSelf; fire_winb_idleRegister(); }
#else
    (void)first;
#endif
    return 1;
}

/* Window.AutoResize = Fluent: the number of the callback that the window of the program registers for its live cycle (Window.LiveCycle: one cycle of the window - events,
 * OnCycle, frame); no event of a display has it. */
#define FIRE_WINB_EV_LIVE 90
#ifdef FIRE_DISPLAY_LIVE_RESIZE
/* Called by the display from inside the loop the desktop runs while the user drags the edge of the window (it blocks fire_display_pump): one cycle of the program. */
static void fire_winb_liveHere(void* ctx) {
    FireWinState* w = (FireWinState*)ctx;
    fire_gfx_size i;
    Value lam;
    if (w->liveBusy || g_unwind.active) return;
    for (i = 0; i < w->callbackCount; i++) if (w->callbacks[i].type == FIRE_WINB_EV_LIVE) break;
    if (i == w->callbackCount) return;
    lam = w->callbacks[i].lam;
    w->liveBusy = 1;
    retain(lam);
    fire_winb_runCallback(lam, 0, NULL);
    release(lam);
    w->liveBusy = 0;
}
#endif

/* The events of a window of this thread: what the waits of the main program read meanwhile, then what the system has now. */
static int fire_winb_pumpHere(FireWinState* w, FireDisplayEvents* events) {
    int open;
    FireDisplayEvents early = w->sh->inbox;
    size_t k;
    w->sh->inbox.items = NULL; w->sh->inbox.count = w->sh->inbox.cap = 0;
    FIRE_WINB_DISPLAY_BEGIN();
#ifdef FIRE_DISPLAY_LIVE_RESIZE
    /* (Fluent: the display may run a cycle of the program while it is inside the pump - the loop of the desktop for dragging the edge) */
    if (w->autoResize == 2 && !w->liveBusy) fire_display_setLive(&w->sh->display, fire_winb_liveHere, w);
#endif
    open = fire_display_pump(&w->sh->display, events, w->fb->width, w->fb->height);
#ifdef FIRE_DISPLAY_LIVE_RESIZE
    if (!w->liveBusy) fire_display_setLive(&w->sh->display, NULL, NULL);
#endif
    FIRE_WINB_DISPLAY_END();
    if (early.count) {
        for (k = 0; k < events->count; k++) fire_display_push(&early, &events->items[k]);
        fire_display_eventsFree(events);
        *events = early;
    } else fire_display_eventsFree(&early);
    if (w->sh->idleClosed) { w->sh->idleClosed = 0; open = 0; }
    return open;
}

/* Window.StartDrag on the thread of the OS window: the drag of the display (0 where the display has none: a board package of its own without
 * fire_display_startDrag). */
static int fire_winb_startDrag(FireDisplayWindow* display, const char* text, const char* files) {
#ifdef FIRE_DISPLAY_START_DRAG
    return fire_display_startDrag(display, text != NULL ? text : "", files != NULL ? files : "");
#else
    (void)display; (void)text; (void)files;
    return 0;
#endif
}

/* Window.CanStartDrag: can the display hand a drag to the desktop (0 where it has no such question: a board package of its own)? */
static int fire_winb_canStartDrag(FireDisplayWindow* display) {
#ifdef FIRE_DISPLAY_CAN_START_DRAG
    return fire_display_canStartDrag(display);
#else
    (void)display;
    return 0;
#endif
}

/* (a pointer list: remove every `item`) */
static void fire_winb_remove(void** items, fire_gfx_size* count, const void* item) {
    fire_gfx_size i, k = 0;
    for (i = 0; i < *count; i++) if (items[i] != item) items[k++] = items[i];
    *count = k;
}
static void fire_winb_add(void*** items, fire_gfx_size* count, fire_gfx_size* cap, void* item) {
    if (!fire_gfx_grow((void**)items, cap, *count, sizeof(void*))) fatal("Out of memory.");
    (*items)[(*count)++] = item;
}

static void fire_winb_stopThread(FireWinMgr* m) {
#ifdef FIRE_WINDOW_THREADS
    if (!m->thread) return;
    fire_atomic_store(&m->stop, 1);
    fire_thread_join(m->thread);
    m->thread = NULL;
#else
    (void)m;
#endif
}

/* The end of the program: the threads of the managers end first (they show windows of the list), then the windows close, then the managers go. */
static void fire_winb_atExit(void) {
    fire_gfx_size i;
    for (i = 0; i < g_fireWinMgrCount; i++) if (g_fireWinMgrs[i]) fire_winb_stopThread(g_fireWinMgrs[i]);
    for (i = 0; i < g_fireWinCount; i++) { fire_winb_stateDelete(g_fireWinList[i]); g_fireWinList[i] = NULL; }
    for (i = 0; i < g_fireWinMgrCount; i++) {
        FireWinMgr* m = g_fireWinMgrs[i];
        if (!m) continue;
        fire_winb_stopThread(m);
        if (m->service.kind == K_Lambda) release(m->service);
        free(m->shown);
        free(m->attached);
        free(m);
        g_fireWinMgrs[i] = NULL;
    }
}

#ifdef FIRE_WINDOW_THREADS
/* The thread of a cooperative manager (FIRE_WINDOW_COOP): only the beat - the program opens, pumps and shows the windows at its safe points. */
static void fire_winb_beatThread(void* arg) {
    FireWinMgr* m = (FireWinMgr*)arg;
    while (!fire_atomic_load(&m->stop)) {
        fire_mutex_lock(&m->cycleM);
        m->cycles++;
        fire_cond_notifyAll(&m->cycleCv);
        fire_mutex_unlock(&m->cycleM);
        if (fire_atomic_exchange(&m->pending, 1) == 0) hostRequest();
        fire_plat_sleepMs(16);
    }
}

static void fire_winb_pumpThread(void* arg) {
    FireWinMgr* m = (FireWinMgr*)arg;
    FireDisplayEvents events = {NULL, 0, 0};
    FireWinShared** list = NULL;
    fire_gfx_size listCount = 0, listCap = 0, k;
    while (!fire_atomic_load(&m->stop)) {
        int64_t start = fire_plat_nowMs(), rest;
        fire_winb_lock(&m->m);
        listCount = 0;
        for (k = 0; k < m->shownCount; k++) fire_winb_add((void***)&list, &listCount, &listCap, m->shown[k]);
        fire_winb_unlock(&m->m);
        for (k = 0; k < listCount; k++) {
            FireWinShared* s = list[k];
            int w, h, open, fresh;
            fire_gfx_size e;
            fire_winb_lock(&s->m);
            if (s->release) {
                fire_winb_unlock(&s->m);
                fire_winb_lock(&m->m);
                fire_winb_remove((void**)m->shown, &m->shownCount, s);
                fire_winb_unlock(&m->m);
                fire_winb_sharedDelete(s);   /* closes the OS window here, on its thread */
                continue;
            }
            if (s->closed) { fire_winb_unlock(&s->m); continue; }
            if (!fire_winb_ensureOpen(s, s->vsyncReq != 0)) { s->closed = 1; fire_winb_unlock(&s->m); continue; }
            if (s->vsyncReq >= 0) { fire_display_setVSync(&s->display, s->vsyncReq != 0); s->vsyncReq = -1; }
            if (s->touchReq >= 0) { fire_display_setTouchMouse(&s->display, s->touchReq != 0); s->touchReq = -1; }
            fire_winb_applyLimits(s);
            if (s->sizeReqW > 0) { fire_display_setSize(&s->display, s->sizeReqW, s->sizeReqH); s->sizeReqW = s->sizeReqH = 0; }
            if (s->cursorReq >= 0) { fire_display_setCursor(&s->display, s->cursorReq); s->cursorReq = -1; }
            fire_winb_applyRequests(s);
            if (s->dragReq) {
                /* Window.StartDrag: the drag runs here, on the thread of the OS window, until the user lets go (the program waits for the answer) */
                char* text = s->dragText;
                char* files = s->dragFiles;
                int result;
                s->dragText = s->dragFiles = NULL;
                s->dragReq = 0;
                fire_winb_unlock(&s->m);
                result = fire_winb_startDrag(&s->display, text, files);
                free(text);
                free(files);
                fire_winb_lock(&s->m);
                s->dragResult = result;
                s->dragDone = 1;
            }
            fire_display_eventsClear(&events);
            w = s->frontW > 0 ? s->frontW : s->width; h = s->frontH > 0 ? s->frontH : s->height;
            open = fire_display_pump(&s->display, &events, w, h);
            for (e = 0; e < events.count; e++) if (s->inbox.count < FIRE_WIN_MAX_QUEUED_EVENTS) fire_display_push(&s->inbox, &events.items[e]);
            if (!open) s->closed = 1;
            fresh = s->frontNew;
            if (s->frontNew) {
                uint32_t* t = s->shown;
                s->shown = s->front; s->front = t;
                s->shownW = s->frontW; s->shownH = s->frontH; s->frontNew = 0;
                memcpy(s->shownArea, s->frontArea, sizeof s->shownArea); s->shownPart = s->frontPart; s->frontPart = 0;
                s->shownFn = s->frontFn; s->shownCtx = s->frontCtx;
            }
            fire_winb_unlock(&s->m);
            /* (the program publishes into `front` meanwhile; what is shown is the thread's own copy) */
            /* (a presenter keeps the last frame in the window: it gets a new one, and the old one now and then - not every cycle) */
            if ((s->shown != NULL && s->shownFn == NULL) || (s->shownFn != NULL && (fresh || ++s->refresh >= 30))) {
                s->refresh = 0;
                fire_winb_showArea(s, s->shownFn, s->shownCtx, s->shown, s->shownW, s->shownH, s->shownPart ? s->shownArea : NULL);
                s->shownPart = 1; s->shownArea[0] = s->shownArea[1] = s->shownArea[2] = s->shownArea[3] = 0;   /* (shown again unchanged: nothing to hand over) */
            }
        }
        fire_mutex_lock(&m->cycleM);
        m->cycles++;
        fire_cond_notifyAll(&m->cycleCv);
        fire_mutex_unlock(&m->cycleM);
        if (fire_atomic_exchange(&m->pending, 1) == 0) hostRequest();
        /* about 60 cycles a second: with VSync the presenting has already waited for the screen, otherwise the rest of the period */
        rest = 16 - (fire_plat_nowMs() - start);
        if (rest > 0) fire_plat_sleepMs(rest);
    }
    fire_winb_lock(&m->m);
    listCount = 0;
    for (k = 0; k < m->shownCount; k++) fire_winb_add((void***)&list, &listCount, &listCap, m->shown[k]);
    m->shownCount = 0;
    fire_winb_unlock(&m->m);
    for (k = 0; k < listCount; k++) {
        FireWinShared* s = list[k];
        int gone;
        fire_winb_lock(&s->m);
        gone = s->release;
        if (!gone) {
            if (s->direct) { s->presentFn(s->presentCtx, 0, &s->native, NULL, 0, 0); s->direct = 0; }   /* (the presenter lets go of the window before it closes) */
            fire_display_close(&s->display);   /* (the program frees it with its window) */
        }
        fire_winb_unlock(&s->m);
        if (gone) fire_winb_sharedDelete(s);
    }
    free(list);
    fire_display_eventsFree(&events);
    fire_display_threadDone();
}

/* The main program at a safe point: the cycles that the threads of the managers asked for (each runs the manager's Tick). */
static void fire_winb_serveManagers(void) {
    static int busy = 0;
    fire_gfx_size i;
    if (busy) { fire_atomic_store(&g_hostPending, 1); return; }   /* a cycle is running: the next safe point after it */
    busy = 1;
#ifdef FIRE_RT_GROUP_CALL
    fire_groupRun();   /* (the handlers that waited and may go on now) */
#endif
    for (i = 0; i < g_fireWinMgrCount; i++) {
        FireWinMgr* m = g_fireWinMgrs[i];
        if (m && fire_winb_started(m) && fire_atomic_load(&m->pending) && m->service.kind == K_Lambda) {
            fire_winb_runCallback(m->service, 0, NULL);
            fire_cbReport();   /* (a cycle at a safe point: nobody waits for its exception - reported, the program goes on) */
        }
    }
    busy = 0;
}
#endif

static Value fire_win_WinMgrCreate(void) {
    FireWinMgr* m;
    fire_winb_ready();
    m = (FireWinMgr*)calloc(1, sizeof(FireWinMgr));
    if (m == NULL) fatal("Out of memory.");
    fire_winb_mutexInit(&m->m);
    m->service = Undef();
#ifdef FIRE_WINDOW_THREADS
    fire_mutex_init(&m->cycleM);
    fire_cond_init(&m->cycleCv);
#endif
    fire_winb_add((void***)&g_fireWinMgrs, &g_fireWinMgrCount, &g_fireWinMgrCap, m);
    return Int((int64_t)g_fireWinMgrCount - 1);
}

static void fire_winb_detachFrom(FireWinState* w) {
    FireWinMgr* m = w->mgr;
    if (!m) return;
    fire_winb_remove((void**)m->attached, &m->attachedCount, w);
    if (!fire_winb_ownsWindows(m)) {
#ifdef FIRE_WINDOW_THREADS
        if (fire_winb_started(m)) hostHold(-1);
#endif
    } else {
        /* the OS window belongs to the manager's thread: it closes it there; the window starts afresh (unopened) on whatever cycles it next */
        FireWinShared* fresh = fire_winb_sharedFresh(w->sh, w->fb->width, w->fb->height);
        fire_winb_lock(&w->sh->m);
        w->sh->release = 1;
        fire_winb_unlock(&w->sh->m);
        w->sh = fresh;
#ifdef FIRE_WINDOW_THREADS
        hostHold(-1);
#endif
    }
    w->mgr = NULL;
}

static Value fire_win_WinMgrAttach(Value mgrId, Value winId) {
    FireWinMgr* m = fire_winb_mgrOf(mgrId);
    FireWinState* w = fire_winb_windowOf(winId);
    if (w->mgr == m) return Bool(true);
    fire_winb_detachFrom(w);
    w->mgr = m;
    fire_winb_add((void***)&m->attached, &m->attachedCount, &m->attachedCap, w);
#ifdef FIRE_WINDOW_THREADS
    if (fire_winb_started(m) && !fire_winb_ownsWindows(m)) hostHold(1);
#endif
    if (fire_winb_ownsWindows(m)) {
        fire_winb_lock(&m->m);
        fire_winb_add((void***)&m->shown, &m->shownCount, &m->shownCap, w->sh);
        fire_winb_unlock(&m->m);
#ifdef FIRE_WINDOW_THREADS
        hostHold(1);
#endif
    }
    return Bool(true);
}

static Value fire_win_WinMgrDetach(Value mgrId, Value winId) {
    int64_t mi = (int32_t)mgrId.i, wi = (int32_t)winId.i;
    FireWinMgr* m;
    FireWinState* w;
    fire_winb_ready();
    /* (when the program ends, the managers and windows go at its exit - before the destructors of the fire objects that still refer to them: a
     * window that leaves its manager then finds it gone, and that is no error) */
    if (mi <= 0 || (fire_gfx_size)mi >= g_fireWinMgrCount || !g_fireWinMgrs[(fire_gfx_size)mi]) return Bool(false);
    if (wi <= 0 || (fire_gfx_size)wi >= g_fireWinCount || !g_fireWinList[(fire_gfx_size)wi]) return Bool(false);
    m = g_fireWinMgrs[(fire_gfx_size)mi];
    w = g_fireWinList[(fire_gfx_size)wi];
    if (w->mgr != m) return Bool(false);
    fire_winb_detachFrom(w);
    return Bool(true);
}

/* Starts the manager's thread; `service` is the fire lambda the program runs for each cycle. false where there is no thread for windows. */
static Value fire_win_WinMgrStart(Value mgrId, Value service) {
    FireWinMgr* m = fire_winb_mgrOf(mgrId);
#ifdef FIRE_WINDOW_THREADS
    static int registered = 0;
    if (fire_winb_started(m)) return Bool(false);
    if (service.kind != K_Lambda) return Bool(false);
    if (!registered) { registered = 1; hostAddService(fire_winb_serveManagers); }
    retain(lamKeep(service));   /* (the manager keeps it: it leaves its owner) */
    m->service = service;
#ifdef FIRE_WINDOW_COOP
    hostHold((int32_t)m->attachedCount);
    m->thread = fire_thread_start(fire_winb_beatThread, m, 0);
    return Bool(true);
#else
    {
        fire_gfx_size i;
        fire_winb_lock(&m->m);
        for (i = 0; i < m->attachedCount; i++) {
            FireWinState* w = m->attached[i];
            /* a window that this thread opened already cannot move to the manager's thread: it starts afresh there */
            if (w->sh->opened) {
                FireWinShared* fresh = fire_winb_sharedFresh(w->sh, w->fb->width, w->fb->height);
                fire_winb_sharedDelete(w->sh);
                w->sh = fresh;
            }
            w->sh->vsyncReq = w->vsync ? 1 : 0;
            w->sh->touchReq = w->touchMouse ? 1 : 0;
            fire_winb_add((void***)&m->shown, &m->shownCount, &m->shownCap, w->sh);
        }
        fire_winb_unlock(&m->m);
        hostHold((int32_t)m->attachedCount);
        m->thread = fire_thread_start(fire_winb_pumpThread, m, 0);
        return Bool(true);
    }
#endif
#else
    (void)m; (void)service;
    return Bool(false);
#endif
}

/* The program shows the windows itself and nothing is to be done now (Window.Rest): waits up to `ms` for the next event of a window of this thread, or for anything a
 * waiting main program looks at (the end of a task, a message in a channel, a job of a thread: fire_idleWake). The events themselves are read by the next cycle, not
 * here, on Windows: the loop that Windows runs while the user drags the edge must start inside the pump of the cycle (Window.AutoResize = Fluent). */
static int fire_winb_anyQueued(void) {
    fire_gfx_size i;
    for (i = 0; i < g_fireWinCount; i++) {
        FireWinState* w = g_fireWinList[i];
        if (w == NULL || w->mgr == NULL || fire_winb_threaded(w) || !w->sh->opened) continue;
        if (w->sh->inbox.count > 0) return 1;
#if defined(FIRE_RT_IDLE_HOOKS)
        if (w->sh->idleClosed) return 1;
#endif
#ifdef FIRE_DISPLAY_QUEUED
        if (fire_display_queued(&w->sh->display)) return 1;
#endif
    }
    return 0;
}
#if defined(FIRE_LIBRARY) && defined(FIRE_RT_HELPING_WAIT)
static bool fire_winb_queued(void* p) { (void)p; return fire_winb_anyQueued() != 0; }
#endif
static void fire_winb_rest(int64_t ms) {
#if defined(FIRE_RT_IDLE_HOOKS) && defined(FIRE_THREADS) && !defined(FIRE_LIBRARY) && !defined(FIRE_WINB_NO_IDLE_WAIT)
    static uint32_t seen = 0;
    if (fire_isMainProgram() && fire_atomic_load(&g_idleOn) && g_idleWait != NULL) {
        int64_t end = fire_plat_nowMs() + ms, left;
        gilRelease();
        fire_atomic_store(&g_idleWaiting, 1);   /* (before the count: an event after it finds the flag and wakes the wait) */
        /* (what happened since the last rest - also during this cycle - gets a cycle first) */
        while ((uint32_t)fire_atomic_load(&g_evTick) == seen && (left = end - fire_plat_nowMs()) > 0) {
#ifdef _WIN32
            if (fire_winb_anyQueued()) break;
            g_idleWait(left);
            break;   /* (a message or its time: the cycle reads it) */
#else
            fire_winb_idlePump();
            if (fire_winb_anyQueued()) break;
            /* (a display without something to poll - Wayland: looked at again now and then) */
            g_idleWait(left < 16 || fire_winb_allPolled() ? left : 16);
#endif
        }
        fire_atomic_store(&g_idleWaiting, 0);
        gilAcquire();
        seen = (uint32_t)fire_atomic_load(&g_evTick);
        return;
    }
#endif
#if defined(FIRE_LIBRARY) && defined(FIRE_RT_HELPING_WAIT)
    /* (the VM waits, and looks at the windows meanwhile: its threads and the handlers that wait go on) */
    if (fire_waitHelping(fire_winb_queued, NULL, ms)) return;
#endif
    /* (no wait of the system here - the library for the VM, a platform without threads: short sleeps between the looks at the windows) */
#ifdef FIRE_WINDOW_THREADS
    gilRelease();
#endif
    while (ms > 0 && !fire_winb_anyQueued()) {
        int64_t part = ms < 10 ? ms : 10;
        fire_plat_sleepMs(part);
        ms -= part;
#if defined(FIRE_RT_IDLE_HOOKS) && !defined(_WIN32)
        fire_winb_idlePump();
#elif defined(_WIN32)
        if (GetQueueStatus(QS_ALLINPUT) != 0) break;
#else
        break;
#endif
    }
#ifdef FIRE_WINDOW_THREADS
    gilAcquire();
#endif
}

/* Waits (on the program's thread, without the GIL) up to `ms` for the next cycle of the manager's thread; a manager that the program cycles itself: up to `ms` for
 * something to do (fire_winb_rest). */
#ifdef FIRE_WINDOW_THREADS
typedef struct FireWinMgrSeen { FireWinMgr* m; uint64_t seen; } FireWinMgrSeen;
static bool fire_winb_cycled(void* p) {
    FireWinMgrSeen* c = (FireWinMgrSeen*)p;
    bool r;
    fire_mutex_lock(&c->m->cycleM);
    r = c->m->cycles != c->seen;
    fire_mutex_unlock(&c->m->cycleM);
    return r;
}
#endif
static Value fire_win_WinMgrWait(Value mgrId, Value ms) {
    FireWinMgr* m = fire_winb_mgrOf(mgrId);
    int64_t wait = ms.i > 0 ? ms.i : 1;
#ifdef FIRE_WINDOW_THREADS
    if (fire_winb_started(m)) {
        uint64_t seen;
        FireWinMgrSeen c;
        /* (the main program of a native build: its thread runs tasks until the next cycle - the manager's thread asks for it, hostRequest wakes it) */
        c.m = m;
        fire_mutex_lock(&m->cycleM);
        c.seen = m->cycles;
        fire_mutex_unlock(&m->cycleM);
        if (fire_waitHelping(fire_winb_cycled, &c, wait)) return Undef();
        gilRelease();
        fire_mutex_lock(&m->cycleM);
        seen = m->cycles;
        while (m->cycles == seen) if (!fire_cond_waitFor(&m->cycleCv, &m->cycleM, wait)) break;
        fire_mutex_unlock(&m->cycleM);
        gilAcquire();
        return Undef();
    }
#endif
    (void)m;
    fire_winb_rest(wait);
    return Undef();
}

static Value fire_win_WinCreate(Value fbId, Value title) {
    FireGfxFramebuffer* fb = fire_gfxb_fbOf(fbId);
    FireWinState* w = (FireWinState*)calloc(1, sizeof(FireWinState));
    char* text;
    if (w == NULL) fatal("Out of memory.");
    w->vsync = 1;
    w->touchMouse = 1;
    w->autoClose = 1;
    text = fire_winb_toUtf8(title);
    w->sh = fire_winb_sharedNew(text, fb->width, fb->height);
    free(text);
    w->fb = fb;
    fire_gfx_fbRetain(fb);
    fire_winb_ready();
    fire_winb_add((void***)&g_fireWinList, &g_fireWinCount, &g_fireWinCap, w);
    return Int((int64_t)g_fireWinCount - 1);
}
static Value fire_win_WinDestroy(Value id) {
    int64_t i = (int32_t)id.i;
    fire_winb_ready();
    if (i > 0 && (fire_gfx_size)i < g_fireWinCount && g_fireWinList[(fire_gfx_size)i]) {
        FireWinState* w = g_fireWinList[(fire_gfx_size)i];
        if (fire_winb_threaded(w)) {
            /* the manager's thread closes the OS window and frees what it shares */
            fire_winb_detachFrom(w);   /* (gives w a fresh, unopened one and marks the old one for release) */
        } else if (w->mgr) fire_winb_detachFrom(w);
        fire_winb_stateDelete(w);
        g_fireWinList[(fire_gfx_size)i] = NULL;
        return Bool(true);
    }
    return Bool(false);
}

/* (the events of a cycle for the queue of NextEvent) */
static void fire_winb_enqueue(FireWinState* w, const FireDisplayEvents* events) {
    fire_gfx_size i;
    if (!w->queueOn) return;
    for (i = 0; i < events->count; i++) if (w->queue.count - w->queueHead < FIRE_WIN_MAX_QUEUED_EVENTS) fire_display_push(&w->queue, &events->items[i]);
}

/* The events of a cycle go to the queue (EnableEvents) and to the callbacks; with AutoResize a resize gives the framebuffer the new size. */
static void fire_winb_deliver(Value id, FireWinState* w, FireDisplayEvents* events) {
    int64_t i = (int32_t)id.i;
    fire_gfx_size k;
    if (w->autoResize)
        for (k = 0; k < events->count; k++)
            if (events->items[k].type == FIRE_EV_RESIZE && fire_gfx_validSize(events->items[k].width, events->items[k].height)) fire_gfx_fbResize(w->fb, events->items[k].width, events->items[k].height);
    fire_winb_enqueue(w, events);
    for (k = 0; k < events->count; k++) {
        fire_winb_dispatch(w, &events->items[k]);
        if (!g_fireWinList[(fire_gfx_size)i] || g_unwind.active) break;   /* a callback destroyed the window, or threw (the rest of the events is dropped) */
    }
}

/* The first half of a cycle (WindowManager): the events of the window - from its manager's thread, or fetched here when nobody else shows it. */
static Value fire_win_WinPump(Value id) {
    FireWinState* w;
    FireDisplayEvents events = {NULL, 0, 0};
    int open;
#ifdef FIRE_RT_GROUP_CALL
    fire_groupRun();   /* (the switch point of the UI loop: the handlers that waited and may go on now) */
#endif
    w = fire_winb_windowOf(id);
    if (fire_winb_threaded(w)) {
        FireDisplayEvents taken;
        fire_atomic_store(&w->mgr->pending, 0);   /* the program runs a cycle: the next one may be asked for */
        fire_winb_lock(&w->sh->m);
        taken = w->sh->inbox;
        w->sh->inbox = events;
        events = taken;
        open = !w->sh->closed;
        fire_winb_unlock(&w->sh->m);
    } else {
        if (w->mgr && fire_winb_started(w->mgr)) fire_atomic_store(&w->mgr->pending, 0);   /* (a cooperative manager: the same) */
        if (!fire_winb_openHere(w)) return Bool(false);
        open = fire_winb_pumpHere(w, &events);
        fire_winb_applyRequests(w->sh);
    }
    fire_winb_dropBlocked(w, &events);
    fire_winb_deliver(id, w, &events);
    fire_display_eventsFree(&events);
    /* (a callback destroyed the window: its close request went with it, as in the VM) */
    if (!g_fireWinList[(fire_gfx_size)(int32_t)id.i]) return Bool(open != 0);
    return Bool(open && !w->closeRequested);
}

/* The pixels of the framebuffer as colors (malloc). */
static uint32_t* fire_winb_resolve(const FireGfxFramebuffer* fb) {
    fire_gfx_size n = fire_gfx_fbPixelCount(fb);
    uint32_t* pixels = (uint32_t*)malloc(sizeof(uint32_t) * (n ? n : 1));
    if (pixels == NULL) fatal("Out of memory.");
    fire_gfx_fbResolveTo(fb, pixels);
    return pixels;
}

/* The frame of the framebuffer for its windows: the presenter - a package's (scene3d DirectDrawing) or, for an accelerated framebuffer, the GPU's (part 4.4: the picture
 * goes into the window from the GPU) - and the pixels: NULL when the GPU's presenter shows the frames and none are needed (nothing is read back). A window that shows
 * what lies behind it gets its frames premultiplied into a swap chain that mixes; while a new backdrop is still asked for, the frame goes as pixels. */
static uint32_t* fire_winb_frame(FireWinState* w, fire_present_fn* fn, void** ctx) {
    *fn = (fire_present_fn)w->fb->presentFn; *ctx = w->fb->presentCtx;
    if (*fn == NULL && w->sh->backdropReq < 0) {
        void (*gpuFn)(void) = NULL;
        void* gpuCtx = NULL;
        int needs = fire_gfx_gpuPublish(w->fb, w->sh->backdrop != FIRE_BACKDROP_NONE, &gpuFn, &gpuCtx);
        *fn = (fire_present_fn)gpuFn; *ctx = gpuCtx;
        if (!needs) return NULL;
    }
    return fire_winb_resolve(w->fb);
}

/* A frame of which the program names no area (Window.PresentArea): nothing changed when the framebuffer was not written since the last one - an empty area, as
 * UI.Root says it. (What the GPU draws, or a presenter shows, is not counted: those frames go their way.) */
static void fire_winb_noteFrame(FireWinState* w) {
    if (!w->areaSet && w->sh->seen && w->sh->seenChanges == w->fb->changes && w->fb->presentFn == NULL && w->fb->gpu == NULL) { memset(w->area, 0, sizeof w->area); w->areaSet = 1; }
    w->sh->seen = 1; w->sh->seenChanges = w->fb->changes;
}

/* Shows the framebuffer of a window here (no manager's thread): a display that reads a framebuffer itself (FIRE_DISPLAY_PRESENT_FB - DOS: the indices and the
 * palette straight into the video memory and the registers of the card, no copy as colors) gets it, the others its pixels as colors. */
static void fire_winb_presentPixels(FireWinState* w) {
    uint32_t* pixels;
    fire_present_fn fn;
    void* ctx;
#ifdef FIRE_DISPLAY_PRESENT_FB
    if (w->fb->presentFn == NULL && w->fb->gpu == NULL) {
        fire_display_presentFramebuffer(&w->sh->display, w->fb, w->areaSet ? w->area : NULL);
        w->areaSet = 0;
        return;
    }
#endif
    fire_winb_noteFrame(w);
#ifdef FIRE_DISPLAY_PRESENT_SAME
    /* (nothing changed - an empty area, what UI.Root says when it painted nothing: the pixels are not even copied - an idle window copied its whole framebuffer 60
     * times a second to show none of it) */
    if (w->areaSet && (w->area[2] <= 0 || w->area[3] <= 0) && w->fb->presentFn == NULL && w->fb->gpu == NULL && !w->sh->direct
#ifdef FIRE_DISPLAY_PLACEMENT
        && !(w->sh->clickThrough && (w->sh->shapeCount < 0 || w->sh->shapeW != w->fb->width || w->sh->shapeH != w->fb->height))
#endif
        && fire_display_presentSame(&w->sh->display, w->fb->width, w->fb->height)) {
        w->areaSet = 0;
        return;
    }
#endif
    pixels = fire_winb_frame(w, &fn, &ctx);
    fire_winb_showArea(w->sh, fn, ctx, pixels, w->fb->width, w->fb->height, w->areaSet ? w->area : NULL);
    w->areaSet = 0;
    free(pixels);
}

/* (with VSync the system waits in it for the screen: the other fire threads go on meanwhile - in the VM they had one turn in a frame, and a thread whose work is many small
 * calls of natives stood for minutes beside a window with an animation) */
static void fire_winb_presentHere(FireWinState* w) {
#ifdef FIRE_RT_AWAY
    bool away = fire_awayCall();
#endif
    fire_winb_presentPixels(w);
#ifdef FIRE_RT_AWAY
    fire_backCall(away);
#endif
}

/* The second half of a cycle: shows the framebuffer - here, or (a started manager) hands a copy to the manager's thread. */
static Value fire_win_WinPresent(Value id) {
    FireWinState* w = fire_winb_windowOf(id);
    uint32_t* pixels;
    fire_present_fn fn;
    void* ctx;
    if (fire_winb_threaded(w)) {
        uint32_t* old;
        fire_winb_noteFrame(w);
        if (w->areaSet && (w->area[2] <= 0 || w->area[3] <= 0) && w->fb->presentFn == NULL && w->fb->gpu == NULL) {
            /* (nothing changed since the frame the thread has: no copy of it - the thread goes on showing that one) */
            int same;
            fire_winb_lock(&w->sh->m);
            same = w->sh->frontW == w->fb->width && w->sh->frontH == w->fb->height && w->sh->frontFn == NULL;
            fire_winb_unlock(&w->sh->m);
            if (same) { w->areaSet = 0; return Undef(); }
        }
        pixels = fire_winb_frame(w, &fn, &ctx);
        fire_winb_lock(&w->sh->m);
        old = w->sh->front;
        w->sh->front = pixels;
        /* what changed: a frame of another size, or one without an area, is all of it */
        if (!w->areaSet || w->sh->frontW != w->fb->width || w->sh->frontH != w->fb->height || (w->sh->frontNew && !w->sh->frontPart)) w->sh->frontPart = 0;
        else if (w->sh->frontNew) fire_winb_unionArea(w->sh->frontArea, w->area);
        else { memcpy(w->sh->frontArea, w->area, sizeof w->area); w->sh->frontPart = 1; }
        w->areaSet = 0;
        w->sh->frontW = w->fb->width; w->sh->frontH = w->fb->height;
        w->sh->frontFn = fn; w->sh->frontCtx = ctx;
        w->sh->frontNew = 1;
        fire_winb_unlock(&w->sh->m);
        free(old);
        return Undef();
    }
    if (!fire_winb_openHere(w)) return Undef();
    FIRE_WINB_DISPLAY_BEGIN();
    fire_winb_presentHere(w);
    FIRE_WINB_DISPLAY_END();
    return Undef();
}

/* One cycle of this window alone (Window.Tick): events, frame, then the callbacks. */
static Value fire_win_WinTick(Value id) {
    FireWinState* w = fire_winb_windowOf(id);
    FireDisplayEvents events = {NULL, 0, 0};
    int open;
    int64_t i;
    fire_gfx_size k;
#ifdef FIRE_RT_GROUP_CALL
    fire_groupRun();   /* (the switch point of the UI loop: the handlers that waited and may go on now) */
#endif
    if (fire_winb_threaded(w)) { Value o = fire_win_WinPump(id); if (g_fireWinList[(fire_gfx_size)(int32_t)id.i]) fire_win_WinPresent(id); return o; }
    if (!fire_winb_openHere(w)) return Bool(false);
    open = fire_winb_pumpHere(w, &events);
    fire_winb_applyRequests(w->sh);
    if (w->autoResize)
        for (k = 0; k < events.count; k++)
            if (events.items[k].type == FIRE_EV_RESIZE && fire_gfx_validSize(events.items[k].width, events.items[k].height)) fire_gfx_fbResize(w->fb, events.items[k].width, events.items[k].height);
    fire_winb_dropBlocked(w, &events);
    FIRE_WINB_DISPLAY_BEGIN();
    fire_winb_presentHere(w);
    FIRE_WINB_DISPLAY_END();
    fire_winb_enqueue(w, &events);
    i = (int32_t)id.i;
    for (k = 0; k < events.count; k++) {
        fire_winb_dispatch(w, &events.items[k]);
        if (!g_fireWinList[(fire_gfx_size)i] || g_unwind.active) break;   /* a callback destroyed the window, or threw (the rest of the events is dropped) */
    }
    fire_display_eventsFree(&events);
    if (!g_fireWinList[(fire_gfx_size)i]) return Bool(open != 0);   /* (a callback destroyed the window: its close request went with it, as in the VM) */
    return Bool(open && !w->closeRequested);
}
static Value fire_win_WinEnableEvents(Value id) { fire_winb_windowOf(id)->queueOn = 1; return Bool(true); }
static Value fire_winb_px(float v) { return Int((int64_t)floor(v)); }
static Value fire_win_WinNextEvent(Value id, OwnList* list) {
    FireWinState* w = fire_winb_windowOf(id);
    FireDisplayEvent e;
    Value items[5];
    uint32_t n = 0, k;
    Arr* a;
    if (!w->queueOn || w->queueHead >= w->queue.count) return Undef();
    e = w->queue.items[w->queueHead];
    w->queue.items[w->queueHead++].data = NULL;   /* (the event's text is this function's now) */
    if (w->queueHead == w->queue.count) { w->queue.count = 0; w->queueHead = 0; }
    items[n++] = Int(e.type);
    switch (e.type) {
        case FIRE_EV_KEY_DOWN: case FIRE_EV_KEY_UP: items[n++] = Int(e.keyCode); items[n++] = Int(e.scanCode); items[n++] = Int(e.modifier); items[n++] = Bool(e.repeat != 0); break;
        case FIRE_EV_MOUSE_DOWN: case FIRE_EV_MOUSE_UP: items[n++] = Int(e.button); items[n++] = fire_winb_px(e.x); items[n++] = fire_winb_px(e.y); break;
        case FIRE_EV_MOUSE_MOVE: items[n++] = fire_winb_px(e.x); items[n++] = fire_winb_px(e.y); items[n++] = Int(e.buttonState); break;
        case FIRE_EV_MOUSE_MOVE_REL: items[n++] = fire_winb_px(e.xrel); items[n++] = fire_winb_px(e.yrel); items[n++] = Int(e.buttonState); break;
        case FIRE_EV_MOUSE_SCROLL: items[n++] = Float(e.scrollX); items[n++] = Float(e.scrollY); items[n++] = fire_winb_px(e.x); items[n++] = fire_winb_px(e.y); break;
        case FIRE_EV_TEXT_INPUT: items[n++] = fire_winb_utf8Str(e.text, list); break;
        case FIRE_EV_RESIZE: items[n++] = Int(e.width); items[n++] = Int(e.height); break;
        case FIRE_EV_TOUCH_DOWN: case FIRE_EV_TOUCH_MOVE: case FIRE_EV_TOUCH_UP: items[n++] = Int(e.finger); items[n++] = fire_winb_px(e.x); items[n++] = fire_winb_px(e.y); items[n++] = Float(e.pressure); break;
        case FIRE_EV_JOY_AXIS: items[n++] = Int(e.joystick); items[n++] = Int(e.index); items[n++] = Float(e.value); break;
        case FIRE_EV_JOY_HAT: items[n++] = Int(e.joystick); items[n++] = Int(e.index); items[n++] = Int((int64_t)e.value); break;
        case FIRE_EV_JOY_BUTTON_DOWN: case FIRE_EV_JOY_BUTTON_UP: items[n++] = Int(e.joystick); items[n++] = Int(e.index); break;
        case FIRE_EV_JOY_ADDED: case FIRE_EV_JOY_REMOVED: items[n++] = Int(e.joystick); break;
        case FIRE_EV_DROP_FILES: items[n++] = fire_winb_paths(e.data, list); items[n++] = fire_winb_px(e.x); items[n++] = fire_winb_px(e.y); break;
        case FIRE_EV_DROP_TEXT: items[n++] = fire_winb_utf8Str(e.data ? e.data : "", list); items[n++] = fire_winb_px(e.x); items[n++] = fire_winb_px(e.y); break;
        case FIRE_EV_DRAG_HOVER: items[n++] = fire_winb_px(e.x); items[n++] = fire_winb_px(e.y); break;
        case FIRE_EV_TEXT_EDITING: items[n++] = fire_winb_utf8Str(e.data ? e.data : "", list); items[n++] = Int(e.cursor); items[n++] = Int(e.selection); break;
        case FIRE_EV_SCALE: items[n++] = Float(e.value); break;
        default: break;
    }
    free(e.data);
    a = allocArr(n, list);
    for (k = 0; k < n; k++) { arrItems(a)[k] = items[k]; retain(items[k]); }
    return ArrV(a);
}
/* ---- the clipboard (text) of the desktop - Clipboard of the prelude ---- */
static Value fire_win_WinClipboardSetText(Value text) {
    char* utf8;
    int ok;
    if (text.kind != K_String) return Bool(false);
    utf8 = fire_winb_toUtf8(text);
    if (utf8 == NULL) fatal("Out of memory.");
    ok = fire_display_clipboardSet(utf8);
    free(utf8);
    return Bool(ok != 0);
}
/* The text on the clipboard, undefined when there is none. */
static Value fire_win_WinClipboardGetText(OwnList* list) {
    char* text = fire_display_clipboardGet();
    Value v;
    if (text == NULL) return Undef();
    v = fire_winb_utf8Str(text, list);
    free(text);
    return v;
}
static Value fire_win_WinClipboardHasText(void) { return Bool(fire_display_clipboardHas() != 0); }

/* ---- pictures and files on the clipboard: Clipboard.GetImage/SetImage/HasImage, GetFiles/SetFiles/HasFiles ---- */
/* The picture on the clipboard: the bytes of its PNG or BMP file (the prelude decodes them), undefined when there is none. */
static Value fire_win_WinClipboardGetImage(OwnList* list) {
    size_t size = 0;   /* (the display's size_t) */
    unsigned char* image = fire_display_clipboardGetImage(&size);
    Buf* b;
    if (image == NULL || size == 0 || size > 0x7FFFFFFFu) { free(image); return Undef(); }
    b = allocBuf((FireLen)size, list);
    memcpy(bufBytes(b), image, size);
    free(image);
    return BufV(b);
}
/* Puts a picture there (`png`: the PNG file that Framebuffer.ToPng made); the desktops that want a BMP (Windows: CF_DIB) get one made from it too. */
static Value fire_win_WinClipboardSetImage(Value png) {
    FireBytes b;
    FireGfxImage image;
    char err[FIRE_GFX_ERR_SIZE];
    uint8_t* bmp = NULL;
    fire_gfx_size bmpSize = 0;
    int ok;
    if (!bytesArg(png, "Clipboard.SetImage", &b)) return Undef();
    fire_gfx_imageInit(&image);
    err[0] = 0;
    if (!fire_gfx_decodeImage(b.data, (fire_gfx_size)b.length, &image, err)) { fire_gfx_imageFree(&image); return Bool(false); }
    {
        fire_gfx_size n = fire_gfx_imageCount(&image), i;
        uint32_t* rgba = (uint32_t*)calloc(n + 1, sizeof(uint32_t));
        if (rgba == NULL) { fire_gfx_imageFree(&image); return Bool(false); }
        if (image.indexed) { for (i = 0; i < n; i++) rgba[i] = image.indices[i] == image.transparentIndex ? image.palette[image.indices[i]] & 0x00FFFFFFu : image.palette[image.indices[i]]; }
        else if (n) memcpy(rgba, image.pixels, n * sizeof(uint32_t));
        bmp = fire_gfx_encodeBmp(rgba, image.width, image.height, &bmpSize);
        free(rgba);
    }
    fire_gfx_imageFree(&image);
    ok = fire_display_clipboardSetImage(b.data, (fire_gfx_size)b.length, bmp, bmpSize);
    free(bmp);
    return Bool(ok != 0);
}
static Value fire_win_WinClipboardHasImage(void) { return Bool(fire_display_clipboardHasImage() != 0); }
/* The paths on the clipboard (string[]; empty: none). */
static Value fire_win_WinClipboardGetFiles(OwnList* list) {
    char* paths = fire_display_clipboardGetFiles();
    Value v = fire_winb_paths(paths, list);
    free(paths);
    return v;
}
/* Puts paths there (string[]; the prelude makes an array of a List). */
static Value fire_win_WinClipboardSetFiles(Value paths) {
    Arr* a;
    char* all = NULL;
    fire_gfx_size total = 0, used = 0;
    FireLen i;
    int ok;
    if (paths.kind != K_Array) return Bool(false);
    if (!leafAlive(paths)) return destroyedError(paths);
    a = arrOf(paths);
    for (i = 0; i < a->length; i++) {
        Value item = arrItems(a)[i];
        char* utf8;
        fire_gfx_size n;
        char* grown;
        if (item.kind != K_String) continue;
        utf8 = fire_winb_toUtf8(item);
        n = strlen(utf8);
        if (n == 0 || strchr(utf8, '\n') != NULL) { free(utf8); continue; }
        grown = (char*)realloc(all, total + n + 2);
        if (grown == NULL) { free(utf8); free(all); fatal("Out of memory."); }
        all = grown;
        total += n + 2;
        if (used > 0) all[used++] = '\n';
        memcpy(all + used, utf8, n + 1);
        used += n;
        free(utf8);
    }
    if (all == NULL) return Bool(false);
    ok = fire_display_clipboardSetFiles(all);
    free(all);
    return Bool(ok != 0);
}
static Value fire_win_WinClipboardHasFiles(void) { return Bool(fire_display_clipboardHasFiles() != 0); }

/* The paths of a string[] as one text, one per line (malloc; NULL: none - empty paths and paths with a line break are left out). */
static char* fire_winb_pathLines(Value paths) {
    Arr* a;
    char* all = NULL;
    fire_gfx_size total = 0, used = 0;
    FireLen i;
    if (paths.kind != K_Array || !leafAlive(paths)) return NULL;
    a = arrOf(paths);
    for (i = 0; i < a->length; i++) {
        Value item = arrItems(a)[i];
        char* utf8;
        fire_gfx_size n;
        char* grown;
        if (item.kind != K_String) continue;
        utf8 = fire_winb_toUtf8(item);
        n = strlen(utf8);
        if (n == 0 || strchr(utf8, '\n') != NULL) { free(utf8); continue; }
        grown = (char*)realloc(all, total + n + 2);
        if (grown == NULL) { free(utf8); free(all); fatal("Out of memory."); }
        all = grown;
        total += n + 2;
        if (used > 0) all[used++] = '\n';
        memcpy(all + used, utf8, n + 1);
        used += n;
        free(utf8);
    }
    return all;
}

/* ---- Window.StartDrag: text and/or files (string[]) are dragged out of the window into other programs until the user lets go: 0 nothing, 1 copied, 2 moved ----
 * The drag runs on the thread that owns the OS window: here, or - when a manager's thread pumps the window - there; the program waits for the answer
 * (without the GIL, so that the program's other threads go on). */
static Value fire_win_WinStartDrag(Value id, Value text, Value files) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    char* utf8 = text.kind == K_String ? fire_winb_toUtf8(text) : NULL;
    char* paths = fire_winb_pathLines(files);
    int result = 0;
    if ((utf8 == NULL || utf8[0] == 0) && paths == NULL) { free(utf8); return Int(0); }
#ifdef FIRE_WINDOW_THREADS
    if (fire_winb_threaded(w)) {
        FireWinMgr* m = w->mgr;
        int done = 0;
        fire_winb_lock(&s->m);
        if (!s->opened || s->failed || s->closed) { fire_winb_unlock(&s->m); free(utf8); free(paths); return Int(0); }
        free(s->dragText); free(s->dragFiles);
        s->dragText = utf8; s->dragFiles = paths;
        s->dragReq = 1; s->dragDone = 0; s->dragResult = 0;
        fire_winb_unlock(&s->m);
        gilRelease();
        while (!done) {
            fire_mutex_lock(&m->cycleM);
            fire_cond_waitFor(&m->cycleCv, &m->cycleM, 20);
            fire_mutex_unlock(&m->cycleM);
            fire_winb_lock(&s->m);
            if (s->dragDone) { result = s->dragResult; s->dragDone = 0; done = 1; }
            else if (s->closed || s->release || fire_atomic_load(&m->stop)) { s->dragReq = 0; done = 1; }   /* (the thread is gone or the window closed: no drag) */
            fire_winb_unlock(&s->m);
        }
        gilAcquire();
        return Int(result);
    }
#endif
    if (s->opened && !s->failed) result = fire_winb_startDrag(&s->display, utf8, paths);
    free(utf8);
    free(paths);
    return Int(result);
}

/* ---- Window.CanStartDrag: can StartDrag hand a drag to the desktop here (Windows, X11), or does it always say 0 (Wayland, macOS, no desktop)? ---- */
static Value fire_win_WinCanStartDrag(Value id) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int result = 0;
    fire_winb_lock(&s->m);
    if (s->opened && !s->failed && !s->closed) result = fire_winb_canStartDrag(&s->display);
    fire_winb_unlock(&s->m);
    return Bool(result != 0);
}

static Value fire_win_WinRegisterEvent(Value id, Value type, Value lam) {
    FireWinState* w = fire_winb_windowOf(id);
    int t;
    if (lam.kind != K_Lambda) return Bool(false);
    t = (int32_t)type.i;
    if (lamOf(lam)->nparams != fire_winb_callbackParams(t)) return Bool(false);
    if (!fire_gfx_grow((void**)&w->callbacks, &w->callbackCap, w->callbackCount, sizeof(FireWinCallback))) fatal("Out of memory.");
    retain(lamKeep(lam));   /* (the window keeps it: it leaves its owner) */
    w->callbacks[w->callbackCount].type = t;
    w->callbacks[w->callbackCount].lam = lam;
    w->callbackCount++;
    return Bool(true);
}
static Value fire_win_WinSetVSync(Value id, Value on) {
    FireWinState* w = fire_winb_windowOf(id);
    w->vsync = on.i != 0;
    if (fire_winb_threaded(w)) { fire_winb_lock(&w->sh->m); w->sh->vsyncReq = w->vsync ? 1 : 0; fire_winb_unlock(&w->sh->m); }
    else fire_display_setVSync(&w->sh->display, w->vsync);
    return Undef();
}
static Value fire_win_WinGetVSync(Value id) { return Bool(fire_winb_windowOf(id)->vsync != 0); }
static Value fire_win_WinSetTouchMouse(Value id, Value on) {
    FireWinState* w = fire_winb_windowOf(id);
    w->touchMouse = on.i != 0;
    if (fire_winb_threaded(w)) { fire_winb_lock(&w->sh->m); w->sh->touchReq = w->touchMouse ? 1 : 0; fire_winb_unlock(&w->sh->m); }
    else fire_display_setTouchMouse(&w->sh->display, w->touchMouse);
    return Undef();
}
static Value fire_win_WinGetTouchMouse(Value id) { return Bool(fire_winb_windowOf(id)->touchMouse != 0); }
/* Window.AutoResize: the AutoResizeMode as a number - 0 None, 1 Trivial, 2 Fluent (what is not one of them counts as None). */
static Value fire_win_WinSetAutoResize(Value id, Value mode) { fire_winb_windowOf(id)->autoResize = (mode.i >= 1 && mode.i <= 2) ? (int)mode.i : 0; return Undef(); }
static Value fire_win_WinGetAutoResize(Value id) { return Int((int64_t)fire_winb_windowOf(id)->autoResize); }
static Value fire_win_WinSetAutoClose(Value id, Value on) { fire_winb_windowOf(id)->autoClose = on.i != 0; return Undef(); }
static Value fire_win_WinGetAutoClose(Value id) { return Bool(fire_winb_windowOf(id)->autoClose != 0); }
static Value fire_win_WinSetBlocked(Value id, Value on) { fire_winb_windowOf(id)->blocked = on.i != 0; return Undef(); }
/* Window.SetSize: the size of the window in pixels of the screen (before it opens: the size it opens with). */
static Value fire_win_WinSetSize(Value id, Value width, Value height) {
    FireWinState* w = fire_winb_windowOf(id);
    int wd = (int)width.i, ht = (int)height.i;
    FireWinShared* s;
    if (wd <= 0 || ht <= 0) return Bool(false);
    s = w->sh;
    if (fire_winb_threaded(w)) {
        fire_winb_lock(&s->m);
        fire_winb_clamp(s, &wd, &ht);   /* (Window.MinWidth ... MaxHeight) */
        if (!s->opened) { s->width = wd; s->height = ht; } else { s->sizeReqW = wd; s->sizeReqH = ht; }
        fire_winb_unlock(&s->m);
    } else {
        fire_winb_clamp(s, &wd, &ht);
        if (!s->opened) { s->width = wd; s->height = ht; }
        else fire_display_setSize(&s->display, wd, ht);
    }
    return Bool(true);
}
/* Window.Resizable, MinWidth, MinHeight, MaxWidth, MaxHeight (0: no limit): kept for the window and given to the display - before it opens (it opens inside them), and
 * whenever they change (a window that is open and outside them is brought inside: its resize event follows). Negative values count as 0; a largest below the smallest
 * is the smallest. Before the window opens its size is kept inside them as well (and the framebuffer follows with AutoResize: it is not shown yet). */
static Value fire_win_WinSetLimits(Value id, Value resizable, Value minW, Value minH, Value maxW, Value maxH) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w);
    int nw = (int)minW.i, nh = (int)minH.i, xw = (int)maxW.i, xh = (int)maxH.i;
    if (nw < 0) nw = 0;
    if (nh < 0) nh = 0;
    if (xw < 0) xw = 0;
    if (xh < 0) xh = 0;
    if (xw > 0 && xw < nw) xw = nw;
    if (xh > 0 && xh < nh) xh = nh;
    if (threaded) fire_winb_lock(&s->m);
    s->fixedSize = resizable.i == 0;
    s->limMinW = nw; s->limMinH = nh; s->limMaxW = xw; s->limMaxH = xh;
    s->limReq = 1;
    if (!s->opened) {
        int cw = s->width, ch = s->height;
        fire_winb_clamp(s, &cw, &ch);
        if ((cw != s->width || ch != s->height) && w->autoResize && w->fb != NULL && fire_gfx_validSize(cw, ch)) fire_gfx_fbResize(w->fb, cw, ch);
        s->width = cw; s->height = ch;
    } else if (!threaded && !s->failed) fire_winb_applyRequests(s);
    if (threaded) fire_winb_unlock(&s->m);
    return Undef();
}
/* Window.Cursor: the system cursor over the window (FIRE_CURSOR_* numbering of fire_display_keys.h; the thread of a managed window sets it at its next cycle). */
static Value fire_win_WinSetCursor(Value id, Value cursor) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int c = (int)cursor.i;
    if (fire_winb_threaded(w)) {
        fire_winb_lock(&s->m);
        s->cursorReq = c;
        fire_winb_unlock(&s->m);
    } else if (s->opened && !s->failed) fire_display_setCursor(&s->display, c);
    return Undef();
}
/* Window.SetTextInputArea: where the text cursor of the program is (framebuffer pixels) - an input method opens its window there. */
static Value fire_win_WinSetTextInputRect(Value id, Value x, Value y, Value width, Value height) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w);
    if (threaded) fire_winb_lock(&s->m);
    s->textRect[0] = (int)x.i; s->textRect[1] = (int)y.i; s->textRect[2] = (int)width.i; s->textRect[3] = (int)height.i;
    s->textRectReq = 1;
    if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    if (threaded) fire_winb_unlock(&s->m);
    return Undef();
}
/* Window.Dark: the window shows itself light (1) or dark (2), 0: as the system. */
static Value fire_win_WinSetDark(Value id, Value dark) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w);
    if (threaded) fire_winb_lock(&s->m);
    s->dark = dark.i == 2 ? 2 : dark.i == 1 ? 1 : 0;
    s->darkReq = 1;
    if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    if (threaded) fire_winb_unlock(&s->m);
    return Undef();
}
/* Window.Backdrop = kind: what the desktop shows behind the window (FIRE_BACKDROP_*). The answer (what it gives) comes with the next cycle of a managed window. */
static Value fire_win_WinSetBackdrop(Value id, Value kind) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w);
    int k = (int)kind.i;
    if (k < FIRE_BACKDROP_NONE) k = FIRE_BACKDROP_NONE;
    if (k > FIRE_BACKDROP_MICA) k = FIRE_BACKDROP_MICA;
    if (threaded) fire_winb_lock(&s->m);
    s->backdropReq = k;
    if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    if (threaded) fire_winb_unlock(&s->m);
    return Undef();
}
/* Window.Frameless / Window.TopMost / Window.ShowInTaskbar (`flags`: FIRE_STYLE_FRAMELESS 1, FIRE_STYLE_TOPMOST 2, FIRE_STYLE_NOTASKBAR 4 ...): without the frame
 * and title bar of the desktop, above the other windows, without a button in the task bar. Wayland draws no frame then but cannot keep a window on top or out of
 * the task bar. */
static Value fire_win_WinSetStyle(Value id, Value flags) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w);
    if (threaded) fire_winb_lock(&s->m);
    s->styleReq = (int)flags.i & 255;
    if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    if (threaded) fire_winb_unlock(&s->m);
    return Undef();
}
/* Window.Fullscreen = on: without a frame over the whole screen the window is on (on) or back to its size, place and frame (off); the new size comes as a resize
 * event (AutoResize: the framebuffer follows). A managed window does it with its next cycle. */
static Value fire_win_WinSetFullscreen(Value id, Value on) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w);
    if (threaded) fire_winb_lock(&s->m);
    s->fullscreenReq = on.i != 0;
    s->fullscreenWant = on.i != 0;
    if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    if (threaded) fire_winb_unlock(&s->m);
    return Undef();
}
/* Window.Fullscreen (`real` 0: what the program asked for - it follows a change of the display) and Window.IsFullscreen (`real` 1: the state of the display; a
 * managed window says it after its next cycle). */
static Value fire_win_WinGetFullscreen(Value id, Value real) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w), v;
    if (threaded) fire_winb_lock(&s->m);
#ifdef FIRE_DISPLAY_FULLSCREEN
    else if (s->opened && !s->failed) {
        int now = fire_display_fullscreen(&s->display) != 0;
        if (now != s->fullscreen) { s->fullscreen = now; s->fullscreenWant = now; }
    }
#endif
    v = real.i ? s->fullscreen : s->fullscreenWant;
    if (threaded) fire_winb_unlock(&s->m);
    return Bool(v != 0);
}
/* Window.ClickThrough: clicks (and the pointer) go through the transparent pixels of the window to what lies below - the shape follows every frame. Off: the whole
 * window takes them again. */
static Value fire_win_WinSetClickThrough(Value id, Value on) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w);
    if (threaded) fire_winb_lock(&s->m);
    if (on.i && !s->clickThrough) { s->clickThrough = 1; s->shapeCount = -1; }
    else if (!on.i && s->clickThrough) { s->clickThrough = 0; s->shapeReset = 1; }
    if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    if (threaded) fire_winb_unlock(&s->m);
    return Undef();
}
/* Window.SetIcon(framebuffer): the picture of the window in the task bar, the title bar and Alt+Tab - a copy of the framebuffer's pixels (a negative id: the
 * program's own picture again). macOS shows the bundle's, Wayland the one of the .desktop file. */
static Value fire_win_WinSetIcon(Value id, Value fbId) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w);
    uint32_t* pixels = NULL;
    int width = 0, height = 0;
    if (fbId.i >= 0) {
        FireGfxFramebuffer* fb = fire_gfxb_fbOf(fbId);
        pixels = fire_winb_resolve(fb);
        width = fb->width; height = fb->height;
    }
    if (threaded) fire_winb_lock(&s->m);
    free(s->iconReq);
    s->iconReq = pixels; s->iconW = width; s->iconH = height; s->iconSet = 1;
    if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    if (threaded) fire_winb_unlock(&s->m);
    return Undef();
}
/* Window.SetPosition(x, y): the top left corner of the window on the screen (its pixels; Wayland places windows itself). */
static Value fire_win_WinMove(Value id, Value x, Value y) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w);
    if (threaded) fire_winb_lock(&s->m);
    s->moveReq = 1; s->moveX = (int)x.i; s->moveY = (int)y.i;
    if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    if (threaded) fire_winb_unlock(&s->m);
    return Undef();
}
/* Window.BeginMove(): called while a mouse button is down in the window (OnMouseDown) - the desktop moves the window with the mouse until the button is let go
 * (a window without a title bar is moved this way). */
static Value fire_win_WinBeginMove(Value id) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w);
    if (threaded) fire_winb_lock(&s->m);
    s->beginMoveReq = 1;
    if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    if (threaded) fire_winb_unlock(&s->m);
    return Undef();
}
/* Window.Title = text: the title bar, the task bar and Alt+Tab (the browser: the page's title). The text is kept for a window that opens later (or afresh). */
static Value fire_win_WinSetTitle(Value id, Value title) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w);
    char* text;
    if (title.kind != K_String) return Undef();
    text = fire_winb_toUtf8(title);
    if (threaded) fire_winb_lock(&s->m);
    free(s->title);
    s->title = text;
    s->titleReq = 1;
    if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    if (threaded) fire_winb_unlock(&s->m);
    return Undef();
}
/* Window.WindowClass, Window.WindowHandle, Window.DefaultClass, Window.Owner: op 0 sets the class of the window (`text`, UTF-8; "" the display's default - kept
 * for a window that opens later or afresh), op 1 is its handle (0 before it is open), op 2 a random number (0 .. 2^31 - 1, `id` not used) for the DefaultClass
 * of a program whose instances have classes of their own ("windowClass": "instance"), op 3 its owner: `text` "<id of the owner's window>,<modal 0/1>" (id 0:
 * none) - the display keeps the window above its owner (and, modal, takes the owner's input away: Windows disables it, X11 _NET_WM_STATE_MODAL), op 4 Window.Activate
 * (the window comes forward and has the keyboard), op 5 Window.IsActive (1, 0; -1: the display does not know). */
static Value fire_win_WinClass(Value id, Value op, Value text) {
    FireWinState* w;
    FireWinShared* s;
    int threaded;
    long long handle = 0;
    int active = -1;
    if (op.i == 2) {
        static unsigned long long seed;
        if (seed == 0) {
            seed = (unsigned long long)time(NULL) * 6364136223846793005ULL ^ (unsigned long long)(uintptr_t)&seed ^ ((unsigned long long)clock() << 21);
#if defined(_WIN32)
            seed ^= (unsigned long long)GetCurrentProcessId() << 32;
#elif defined(__unix__) || defined(__APPLE__)
            seed ^= (unsigned long long)getpid() << 32;
#endif
            if (seed == 0) seed = 88172645463325252ULL;
        }
        seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17;
        return Int((int64_t)(seed >> 33));
    }
    w = fire_winb_windowOf(id);
    s = w->sh;
    threaded = fire_winb_threaded(w);
    if (threaded) fire_winb_lock(&s->m);
    if (op.i == 0 && text.kind == K_String) {
        char* utf8 = fire_winb_toUtf8(text);
        free(s->cls);
        s->cls = utf8;
        s->clsReq = 1;
        if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    } else if (op.i == 1) {
#ifdef FIRE_DISPLAY_CLASS
        if (!threaded && s->opened && !s->failed) s->handle = fire_display_handle(&s->display);
#endif
        handle = s->opened && !s->failed && !s->closed ? s->handle : 0;
    } else if (op.i == 4) {
        s->activateReq = 1;
        if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    } else if (op.i == 6) {
        /* Window.TellClosed: the window has closed - it leaves the screen now, not when its object goes (the program may keep that). `failed`: nothing opens it again.
         * (A manager with a thread of its own has closed it already: fire_winb_detachFrom) */
        if (!threaded) {
            if (s->opened && !s->failed) {
                FIRE_WINB_DISPLAY_BEGIN();
                if (s->direct) { s->presentFn(s->presentCtx, 0, &s->native, NULL, 0, 0); s->direct = 0; }
                fire_display_close(&s->display);
                FIRE_WINB_DISPLAY_END();
            }
            s->opened = 1; s->failed = 1; s->closed = 1;
#if defined(FIRE_RT_IDLE_HOOKS)
            s->idleHome = NULL;
#endif
        }
    } else if (op.i == 5) {
        /* Window.IsActive: 1 / 0, -1 when the display does not know */
#ifdef FIRE_DISPLAY_OWNER
        active = s->opened && !s->failed && !s->closed ? fire_display_isActive(&s->display) : 0;
#endif
    } else if (op.i == 3 && text.kind == K_String) {
        char* utf8 = fire_winb_toUtf8(text);
        long long owner = 0, ownerHandle = 0;
        int modal = 0;
        if (utf8 != NULL) { if (sscanf(utf8, "%lld,%d", &owner, &modal) < 1) owner = 0; free(utf8); }
        if (owner > 0 && (fire_gfx_size)owner < g_fireWinCount && g_fireWinList[(fire_gfx_size)owner] != NULL && g_fireWinList[(fire_gfx_size)owner] != w) {
            FireWinShared* o = g_fireWinList[(fire_gfx_size)owner]->sh;
            /* (the owner's handle as its thread saw it last; a window of another thread is only read) */
            ownerHandle = o != NULL && o->opened && !o->failed && !o->closed ? o->handle : 0;
        }
        s->ownerHandle = ownerHandle;
        s->ownerModal = ownerHandle != 0 && modal != 0;
        s->ownerReq = 1;
        if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    }
    if (threaded) fire_winb_unlock(&s->m);
    return op.i == 1 ? Int((int64_t)handle) : op.i == 5 ? Int((int64_t)active) : Undef();
}
/* Window.SetTitleBarAreas: the parts of a title bar the program draws itself (Window.CustomTitleBar), as text - "kind,x,y,w,h;kind,x,y,w,h;..." (FIRE_CAPTION_*
 * kinds, framebuffer pixels; at most FIRE_CAPTION_MAX) - for the hit test of the desktop (Windows: moving, snapping, the snap layouts of the maximize button). */
static Value fire_win_WinSetCaption(Value id, Value areas) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w), n = 0, k = 0, v[FIRE_CAPTION_MAX * 5];
    char* text;
    const char* c;
    if (areas.kind != K_String) return Undef();
    text = fire_winb_toUtf8(areas);
    if (text == NULL) return Undef();
    for (c = text; *c != 0 && n < FIRE_CAPTION_MAX; ) {
        long x = strtol(c, (char**)&c, 10);
        v[n * 5 + k] = (int)x;
        k++;
        if (k == 5) { k = 0; n++; }
        while (*c == ',' || *c == ';' || *c == ' ') c++;
        if (*c != 0 && *c != '-' && (*c < '0' || *c > '9')) break;
    }
    free(text);
    if (threaded) fire_winb_lock(&s->m);
    memcpy(s->caption, v, sizeof(int) * 5 * (size_t)n);
    s->captionCount = n;
    s->captionReq = 1;
    if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    if (threaded) fire_winb_unlock(&s->m);
    return Undef();
}
/* Window.Minimize/Maximize/Restore/BeginResize and IsMaximized/IsMinimized (a frameless window draws its own buttons): `op` is FIRE_WINOP_* (0: only ask);
 * the answer is the state the display said last (1 maximized, 2 minimized; a managed window answers with its next cycle). */
static Value fire_win_WinWindowOp(Value id, Value op) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w), v;
    if (threaded) fire_winb_lock(&s->m);
    if (op.i > 0) s->winOpReq = (int)op.i;
    if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    v = s->winState;
    if (threaded) fire_winb_unlock(&s->m);
    return Int(v);
}
/* Window.WorkArea(): part `i` (0 x, 1 y, 2 width, 3 height) of the desktop without its panels and task bars, in screen pixels; -1 while it is not known (a managed
 * window answers with its next cycle). Window.PointerWorkArea(): `i` 4..7, the same of the monitor the mouse is on. */
static Value fire_win_WinWorkArea(Value id, Value i) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w), v = -1, k = (int)i.i;
    if (k >= 4 && k < 8) {
        /* (4..7: the work area of the monitor under the mouse - asked of the desktop now, without the window: it may not be open yet) */
#ifdef FIRE_DISPLAY_PLACEMENT
        int r[4];
        if (fire_display_pointerWorkArea(r)) v = r[k - 4];
#endif
        return Int(v);
    }
    if (threaded) fire_winb_lock(&s->m);
    if (k == 0) {
        s->workReq = 1;
        if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
    }
    if (s->workKnown && k >= 0 && k < 4) v = s->work[k];
    if (threaded) fire_winb_unlock(&s->m);
    return Int(v);
}
/* Window.Position(): part `i` (0 x, 1 y) of the top left corner of the window on the screen; -1 while it is not known (from the first call on, a managed window
 * says it with every cycle; Wayland never). Window.Size(): part `i` 2 (width) or 3 (height) of the window on the screen - before it opens the size it opens
 * with (the display's answer: with the frame where it says it). */
static Value fire_win_WinPosition(Value id, Value i) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int threaded = fire_winb_threaded(w), v = -1, k = (int)i.i;
    if (threaded) fire_winb_lock(&s->m);
    if (!s->opened && (k == 2 || k == 3)) v = k == 2 ? s->width : s->height;
    else {
        if (!s->posWatch) {
            s->posWatch = 1;
            if (!threaded && s->opened && !s->failed) fire_winb_applyRequests(s);
        }
#ifdef FIRE_DISPLAY_PLACEMENT
        else if (!threaded && s->opened && !s->failed) {
            s->posKnown = fire_display_position(&s->display, s->pos);
            s->sizeKnown = fire_display_frameSize(&s->display, s->size);
        }
#endif
        if (s->posKnown && k >= 0 && k < 2) v = s->pos[k];
        if (s->sizeKnown && (k == 2 || k == 3)) v = s->size[k - 2];
    }
    if (threaded) fire_winb_unlock(&s->m);
    return Int(v);
}
/* Window.PresentArea: only (x, y, w, h) of the framebuffer changed for the next frame - the display may hand over only that. Several before a frame add up. */
static Value fire_win_WinPresentArea(Value id, Value x, Value y, Value width, Value height) {
    FireWinState* w = fire_winb_windowOf(id);
    int a[4];
    a[0] = (int)x.i; a[1] = (int)y.i; a[2] = (int)width.i; a[3] = (int)height.i;
    if (a[2] < 0) a[2] = 0;
    if (a[3] < 0) a[3] = 0;
    if (w->areaSet) fire_winb_unionArea(w->area, a);
    else { memcpy(w->area, a, sizeof a); w->areaSet = 1; }
    return Undef();
}
/* Window.Backdrop: what the desktop shows behind the window now. */
static Value fire_win_WinGetBackdrop(Value id) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    int k, threaded = fire_winb_threaded(w);
    if (threaded) fire_winb_lock(&s->m);
    k = s->backdrop;
    if (threaded) fire_winb_unlock(&s->m);
    return Int(k);
}
/* Window.PresentPath: how the window showed its last frame - through a presenter (the GPU: into DirectComposition or a swap chain), or as pixels (DirectComposition
 * or the display's usual way). */
static Value fire_win_WinPresentPath(Value id, OwnList* list) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    const char* path = "pixels";
    int threaded = fire_winb_threaded(w);
    if (threaded) fire_winb_lock(&s->m);
    if (s->direct) path = s->native.kind == FIRE_NATIVE_DCOMP ? "gpu+directcomposition" : "gpu";
#ifdef FIRE_DISPLAY_PRESENT_PATH
    else if (s->opened && fire_display_presentPath(&s->display) == 2) path = "directcomposition";
#endif
    if (threaded) fire_winb_unlock(&s->m);
    return fire_winb_utf8Str(path, list);
}
/* Window.Scale: pixels of the screen per logical pixel where the window is (1 before it opened, or when the display does not know). */
static Value fire_win_WinGetScale(Value id) {
    FireWinState* w = fire_winb_windowOf(id);
    FireWinShared* s = w->sh;
    double v;
    int threaded = fire_winb_threaded(w);
    if (threaded) fire_winb_lock(&s->m);
    v = s->scale;
    if (threaded) fire_winb_unlock(&s->m);
    return Float((Real)(v > 0 ? v : 1.0));
}
/* SystemTheme.Current(): [embedded, scale, dark, accent 0xRRGGBB, font candidates "a;b;c", font size in logical pixels] (see fire_systheme.h). */
static Value fire_win_WinSystemTheme(OwnList* list) {
    FireSystemTheme t;
    Arr* a;
    Value items[7];
    int k;
    fire_display_systemTheme(&t);
    a = allocArr(7, list);
    items[0] = Bool(t.embedded != 0); items[1] = Float((Real)t.scale); items[2] = Bool(t.dark != 0); items[3] = Int(t.accent); items[4] = fire_winb_utf8Str(t.fonts, list); items[5] = Int(t.fontSize);
    items[6] = Bool(t.transparency != 0);
    for (k = 0; k < 7; k++) { arrItems(a)[k] = items[k]; retain(items[k]); }
    return ArrV(a);
}
/* The program runs the cycle the manager's thread asked for: the next one may be asked for (also when that cycle does nothing, see RunModal). */
static Value fire_win_WinMgrServed(Value mgrId) { fire_atomic_store(&fire_winb_mgrOf(mgrId)->pending, 0); return Undef(); }

/* ---- UserRegistry: the registry of the user on Windows (HKEY_CURRENT_USER only - nothing that needs the rights of an administrator), what a program
 * needs to register its file types (Software\Classes) and to take them out again. `op`: 0 the value (REG_SZ / REG_EXPAND_SZ as written; undefined: not
 * there), 1 set a REG_SZ value (the key made), 2 delete a value, 3 delete a key with all below it, 4 does the key exist, 5 tell the shell that file
 * associations changed (SHChangeNotify SHCNE_ASSOCCHANGED), 6 is there a registry (Windows). `name` "" is the default value of the key. Elsewhere every
 * op is false (0: undefined) - a no-op. */
#ifdef _WIN32
#ifdef _MSC_VER
#pragma comment(lib, "advapi32.lib")
#endif
/* a string argument as a UTF-16 string with its 0 (malloc; NULL: not a string) */
static wchar_t* fire_winb_wide(Value v) {
    const Str* s;
    wchar_t* w;
    if (v.kind != K_String) return NULL;
    s = strOf(v);
    w = (wchar_t*)malloc(blockSize(sizeof(wchar_t), s->length, sizeof(wchar_t)));
    if (w == NULL) fatal("Out of memory.");
    if (s->length) memcpy(w, s->data, sizeof(wchar_t) * (size_t)s->length);
    w[s->length] = 0;
    return w;
}
static Value fire_winb_regGet(const wchar_t* key, const wchar_t* name, OwnList* list) {
    HKEY h;
    DWORD type = 0, size = 0;
    wchar_t* data;
    Str* s;
    uint32_t n;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, key, 0, KEY_QUERY_VALUE, &h) != ERROR_SUCCESS) return Undef();
    if (RegQueryValueExW(h, name, NULL, &type, NULL, &size) != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || size > 0x100000) { RegCloseKey(h); return Undef(); }
    data = (wchar_t*)calloc(size / sizeof(wchar_t) + 1, sizeof(wchar_t));
    if (data == NULL) fatal("Out of memory.");
    if (RegQueryValueExW(h, name, NULL, &type, (BYTE*)data, &size) != ERROR_SUCCESS) { free(data); RegCloseKey(h); return Undef(); }
    RegCloseKey(h);
    n = (uint32_t)(size / sizeof(wchar_t));
    while (n > 0 && data[n - 1] == 0) n--;
    s = allocStr(n, list);
    if (n) memcpy(strChars(s), data, n * sizeof(fire_char16));
    free(data);
    return StrV(s);
}
static Value fire_win_WinUserRegistry(Value op, Value key, Value name, Value value, OwnList* list) {
    int o = op.kind == K_Int ? (int)op.i : -1;
    wchar_t* k;
    wchar_t* n;
    wchar_t* v;
    Value r = Bool(false);
    HKEY h;
    if (o == 6) return Bool(true);
    if (o == 5) {
        typedef void (WINAPI *ShChangeNotify)(LONG, UINT, LPCVOID, LPCVOID);
        HMODULE shell = LoadLibraryA("shell32.dll");
        ShChangeNotify notify = shell ? (ShChangeNotify)(void*)GetProcAddress(shell, "SHChangeNotify") : NULL;
        if (notify) notify(0x08000000L /* SHCNE_ASSOCCHANGED */, 0x0000 /* SHCNF_IDLIST */, NULL, NULL);
        return Bool(notify != NULL);
    }
    k = fire_winb_wide(key);
    n = fire_winb_wide(name);
    if (k == NULL || *k == 0) { free(k); free(n); return o == 0 ? Undef() : Bool(false); }   /* (never the root of HKEY_CURRENT_USER itself) */
    switch (o) {
        case 0: r = fire_winb_regGet(k, n && *n ? n : NULL, list); break;
        case 1:
            v = fire_winb_wide(value);
            if (v && RegCreateKeyExW(HKEY_CURRENT_USER, k, 0, NULL, 0, KEY_SET_VALUE, NULL, &h, NULL) == ERROR_SUCCESS) {
                r = Bool(RegSetValueExW(h, n && *n ? n : NULL, 0, REG_SZ, (const BYTE*)v, (DWORD)((wcslen(v) + 1) * sizeof(wchar_t))) == ERROR_SUCCESS);
                RegCloseKey(h);
            }
            free(v);
            break;
        case 2:
            if (RegOpenKeyExW(HKEY_CURRENT_USER, k, 0, KEY_SET_VALUE, &h) == ERROR_SUCCESS) {
                r = Bool(RegDeleteValueW(h, n && *n ? n : NULL) == ERROR_SUCCESS);
                RegCloseKey(h);
            }
            break;
        case 3: r = Bool(RegDeleteTreeW(HKEY_CURRENT_USER, k) == ERROR_SUCCESS && RegDeleteKeyW(HKEY_CURRENT_USER, k) == ERROR_SUCCESS); break;
        case 4:
            if (RegOpenKeyExW(HKEY_CURRENT_USER, k, 0, KEY_READ, &h) == ERROR_SUCCESS) { RegCloseKey(h); r = Bool(true); }
            break;
        default: break;
    }
    free(k);
    free(n);
    return r;
}
#else
static Value fire_win_WinUserRegistry(Value op, Value key, Value name, Value value, OwnList* list) {
    (void)key; (void)name; (void)value; (void)list;
    return op.kind == K_Int && op.i == 0 ? Undef() : Bool(false);
}
#endif

#endif
