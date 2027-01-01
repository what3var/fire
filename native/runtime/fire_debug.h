/* fire native runtime: the debugger of a debug build (docs/spec/NATIVE_DEBUG_PROTOCOL.md, docs/spec/NATIVE_BACKEND.md "Debug-Builds"). Included by fire_rt.h when the
 * program is generated in the mode `debug` (FIRE_DEBUG).
 *
 * The generated code keeps a shadow stack: every fire function has a frame (DbgFrame) on it with its function, the addresses of its variables, `this`, and
 * the position it is at (source, line, scope state), which the code updates where a line begins. While a debugger is attached (g_dbgArmed), the line hook
 * decides whether the thread stops there (breakpoint, step, pause), exactly like the stepping loops of the VM. A stopped thread waits (without the GIL) until
 * the debugger lets it go on.
 *
 * Without the GIL (FIRE_NO_GIL - a debug build runs its threads side by side like a release build): the commands that read values (`scopes`, `this`,
 * `globals`, `expand`) are not answered by the agent but by a stopped thread itself (as `set` always was, a DbgTask): it takes its own locks again - the
 * main program its domain, a fire thread the read side of the shared domain (strandAcquire) - writes the answer and lets go of them. What it shows are its
 * own values (no other strand reaches them: ownership) and the main program's globals under the lock of the globals, so the others run on meanwhile and
 * nothing is read while another strand writes it. `globals` and a global's `expand` are answered by the main program when it stands, else by another thread
 * that stands; while every thread runs they are refused ("the program is running") - with the GIL the agent read them between two lines of the others.
 * The profiler's table has a lock of its own then.
 *
 * The agent (FIRE_DEBUG_AGENT: the desktop - posix, windows -, FreeRTOS and ESP32) is a thread (a task) of its own that talks to spark: over TCP on the
 * desktop, framed over the console UART on an ESP32, framed over stdio for tests and FreeRTOS boards (see "the transport" below), one JSON message per line. It never runs
 * fire code to show a value (no ToString()), never touches a reference count and never allocates on the fire heap; what changes the program (`set`) is done by
 * the stopped thread itself. */
#ifndef FIRE_DEBUG_H
#define FIRE_DEBUG_H

/* ---- the tables the generator writes ---- */
typedef struct DbgVar { const char* name; uint16_t index; } DbgVar;   /* a variable of a scope: its name and its slot in DbgFrame.vars */
/* A level of a scope chain: its variables (the slots declared so far), whether it is the top level of a function (1), and the level around it
 * (-1: none - the global scope follows). A scope state of a function is the index of its innermost level. The outermost level of a fire body (functionTop 2)
 * holds the thread's own variables of its top level: they are globals of the thread, not a scope of the chain. */
typedef struct DbgLevel { int32_t parent; uint8_t functionTop; uint16_t count; const DbgVar* vars; } DbgLevel;
typedef struct DbgFunc { const char* name; const DbgLevel* levels; } DbgFunc;
typedef struct DbgGlobal { const char* name; Value* slot; } DbgGlobal;          /* by global slot (slot null: no variable) */
typedef struct DbgSource { const char* file; const char* hash; } DbgSource;     /* by source index (null: the prelude, no file) */
/* (places: where each field lives - NULL when field i is slot i; isa: the names of the classes of its chain, the class first, then the interfaces of the
 * chain, NULL-terminated - `is of` of `evaluate`; NULL: only the class itself) */
typedef struct DbgClass { const char* name; uint32_t nfields; const char* const* fields; const FirePlace* places; const char* const* isa; } DbgClass;
typedef struct DbgProgram {
    const DbgSource* sources; int32_t nsources; int32_t firstUser;
    const DbgGlobal* globals; int32_t nglobals;
    int32_t entrySrc, entryLine;   /* the position of the first instruction of the program (where the main thread waits at the start) */
    const char* target;
    const int32_t* lines; int32_t nlines;   /* the lines with code (source, line pairs): the profiler reports those that never ran too */
    const DbgGlobal* statics; int32_t nstatics;   /* the static fields ("Class.field", its slot) - the names of `evaluate` */
    /* what stripping left out of the build (a debug build strips like a release build, docs/spec/NATIVE_BACKEND.md "Größe des Programms"): the static
     * fields ("Class.field") and the classes ("Class") of the program that are not in it - `evaluate` says so instead of "unknown name" */
    const char* const* stripped; int32_t nstripped;
} DbgProgram;

/* The frame of a running fire function (on the C stack of its wrapper). `vars` points to the addresses of its variables, `thisSlot` to its `this` (null: none). */
struct DbgFrame {
    DbgFrame* prev;
    const DbgFunc* fn;
    Value* const* vars;
    Value* thisSlot;   /* (not `self`: the generated code has a variable of that name) */
    int32_t src, line, lv;
    uint32_t depth;
    uint8_t hidden;   /* called the way the VM runs it nested (a getter, a destructor, ...): no stops inside */
};

#ifndef FIRE_VM   /* (the VM: a byte of g_vmLook, fire_rt.h) */
extern FIRE_RT_DATA volatile int g_dbgArmed;     /* a debugger is attached: the hooks look at the position */
#endif
extern FIRE_RT_DATA volatile int g_dbgThrown;    /* the debugger stops at every `throw`, also one a catch takes (command `exceptions`, `thrown`) */
extern FIRE_RT_DATA int32_t g_dbgGlobalCount;    /* the global variables declared so far */
/* The program's standard input comes from the agent (a framed transport owns the input, docs/spec/NATIVE_DEBUG_PROTOCOL.md "Transport"): IO reads it with
 * fire_dbgStdinRead (waits for input or its end, without the GIL; 0 at the end) and gives a byte back with fire_dbgStdinUnget. */
extern FIRE_RT_DATA volatile int g_dbgStdin;
FIRE_RT_FN int64_t fire_dbgStdinRead(uint8_t* out, int64_t count);
FIRE_RT_FN void fire_dbgStdinUnget(int c);

/* (generated) the class `cls` for the debugger: its name and the names of its fields, base fields first */
FIRE_HOST_EXTERN const DbgClass* fire_dbgClass(uint32_t cls);
/* (generated) `set` of field `index` of an object: through the setter of the field, as the class itself would assign it */
FIRE_HOST_EXTERN void fire_dbgSetField(Value o, uint32_t index, Value x);

FIRE_RT_FN void fire_dbgLine(DbgFrame* f);
/* The same at a position the code reaches in the middle of its line (a jump to the end of a block, back from a call): the profiler does not count it as entered. */
FIRE_RT_FN void fire_dbgLineAt(DbgFrame* f, int entered);
FIRE_RT_FN void fire_dbgRet(DbgFrame* caller);
FIRE_RT_FN void fire_dbgStart(const DbgProgram* program);
/* The code of the program is through, what it holds goes now: the simulation of the editor keeps the state its pins have (native/abi/fire_sim_link.h). */
FIRE_RT_FN void fire_dbgEnding(void);
/* The link to the simulation of the editor (native/abi/fire_sim_link.h; the desktop): the functions sim_* of fire_host for the bridges of gpio and i2c in a native debug build (in the VM
 * the libraries of the packages have them from the VM); NULL: this run is not linked. */
#if defined(FIRE_DEBUG_AGENT) && !defined(FIRE_DEBUG_TRANSPORT_COM) && !defined(FIRE_PLATFORM_FREERTOS_H) && !defined(__cplusplus)
#define FIRE_SIM_HOST 1
#ifdef FIRE_VM
#include "../abi/fire_pkg_abi.h"
#else
#include "abi/fire_pkg_abi.h"
#endif
FIRE_RT_FN const fire_host* fire_simHost(void);
#endif
/* A plugin is registered (fireRegisterPlugin, before its static initialisers): its sources get the next indexes after the program's (p->srcMap), the debugger hears
 * of them (event `sources`) and the thread waits until it has sent its breakpoints (at most FIRE_DEBUG_PLUGIN_WAIT_MS). */
#ifdef FIRE_MODULES
FIRE_RT_FN void fire_dbgPlugin(const FirePlugin* p);
#endif
#ifdef FIRE_VM
/* The VM in C (native/vm/vm_plugin.c): a fire plugin's bytecode is linked, its `n` sources got the indexes from `first` on - the debugger hears of them (event
 * `sources`, like fire_dbgPlugin) and the thread waits for its breakpoints. */
FIRE_RT_FN void fire_dbgVmSources(const char* plugin, int32_t first, uint32_t n, const char* const* files, const char* const* hashes);
#endif

FIRE_FN void fire_dbgEnter(DbgFrame* f, const DbgFunc* fn, int hidden) {
    DbgFrame* prev = g_dbgTop;
    f->prev = prev;
    f->fn = fn;
    f->vars = NULL;
    f->thisSlot = NULL;
    f->src = 0; f->line = 0; f->lv = -1;
    f->depth = prev ? prev->depth + 1 : 0;
    f->hidden = (uint8_t)hidden;
    if (hidden) g_dbgNest++;
    g_dbgTop = f;
}
FIRE_FN void fire_dbgLeave(DbgFrame* f) {
    g_dbgTop = f->prev;
    if (f->hidden) g_dbgNest--;
    else if (FIRE_UNLIKELY(g_dbgArmed) && f->prev) fire_dbgRet(f->prev);   /* back in the caller: its position is a new one (like the VM after Return) */
}
/* A line begins (`src`, `line`, scope state `lv`). */
#define FIRE_DBG_L(s, l, v) do { DF->src = (s); DF->line = (l); DF->lv = (v); if (FIRE_UNLIKELY(g_dbgArmed)) fire_dbgLine(DF); } while (0)
/* A jump lands in the middle of a line (the position is the same for the debugger; the profiler does not count it as entered). */
#define FIRE_DBG_J(s, l, v) do { DF->src = (s); DF->line = (l); DF->lv = (v); if (FIRE_UNLIKELY(g_dbgArmed)) fire_dbgLineAt(DF, 0); } while (0)
/* Code that the VM runs nested, called from the runtime (ToString() for a text, the constructor of an exception the runtime makes). */
#define FIRE_DBG_NESTED(...) do { g_dbgNest++; __VA_ARGS__; g_dbgNest--; } while (0)

#if defined(FIRE_RT_IMPLEMENTATION) && !defined(__cplusplus)
#ifdef FIRE_VM
VmLook g_vmLook = { 0 };
#else
volatile int g_dbgArmed = 0;
#endif
volatile int g_dbgThrown = 0;
int32_t g_dbgGlobalCount = 0;
volatile int g_dbgStdin = 0;

#ifndef FIRE_DEBUG_AGENT
/* No agent on this platform (yet): the program runs without a debugger. */
void fire_dbgLine(DbgFrame* f) { (void)f; }
void fire_dbgLineAt(DbgFrame* f, int entered) { (void)f; (void)entered; }
void fire_dbgRet(DbgFrame* caller) { (void)caller; }
void fire_dbgStart(const DbgProgram* program) { (void)program; }
#ifdef FIRE_MODULES
void fire_dbgPlugin(const FirePlugin* p) { (void)p; }
#endif
#ifdef FIRE_VM
void fire_dbgVmSources(const char* plugin, int32_t first, uint32_t n, const char* const* files, const char* const* hashes) { (void)plugin; (void)first; (void)n; (void)files; (void)hashes; }
#endif
void fire_dbgExited(int code) { (void)code; }
void fire_dbgEnding(void) {}
int fire_dbgUnhandled(Value exception) { (void)exception; return 0; }
void fire_dbgThrown(Value exception) { (void)exception; }
void fire_dbgForget(const void* object) { (void)object; }
void fire_dbgThreadBegin(void) {}
void fire_dbgThreadEnd(void) {}
int64_t fire_dbgStdinRead(uint8_t* out, int64_t count) { (void)out; (void)count; return 0; }
void fire_dbgStdinUnget(int c) { (void)c; }
#else

/* ---- the system: threads, a lock with a condition (also with a timeout), and the transport (docs/spec/NATIVE_DEBUG_PROTOCOL.md "Transport") ----
 * Three transports behind one small interface (open, send a message, receive bytes, close):
 *   tcp    FIRE_DEBUG=tcp:HOST:PORT;token=T - the desktop: the program connects to spark; one JSON message per line.
 *   stdio  FIRE_DEBUG=stdio[;token=T][;wait=MS] on the desktop, or FIRE_DEBUG_TRANSPORT_STDIO (a FreeRTOS board, the simulator native/sim): framed
 *          messages on stdout between the output of the program, framed commands on stdin; the other lines of stdin are the program's standard input.
 *   uart   FIRE_DEBUG_TRANSPORT_UART (ESP32, ESP8266, the generator defines it in a debug build): the same framing on the console UART, which also carries the output
 *          of the program and the log of ESP-IDF; the agent owns its receiving side and passes what is not a frame on to the program's standard input.
 *   com    FIRE_DEBUG_TRANSPORT_COM (dos16, dos32, bios16): the same framing on a COM port (platform/std/fire_dbg_com.h: the 8250/16550 directly, the receive side
 *          by interrupt into a ring). These targets have no thread for an agent: it is POLLED - by the program at every line while it runs, by the thread that
 *          stands (dbgPark, a read of the standard input) while it waits; transport "uart" in `hello`. The program's output goes over the line as well
 *          as onto the screen (dos16, dos32: fire_dbgConsole; bios16: its console is COM1 already).
 * A frame is one line: \x1E "FD:" <json> "*" <CRC-16 of the json, 4 hex digits> "\n" (the JSON is pure ASCII). Over a framed transport the program waits
 * FIRE_DEBUG_WAIT_MS (3 s) after `hello` for the first command; without one it runs without a debugger. */
#ifdef FIRE_DEBUG_WAIT_MS
#define DBG_WAIT_GIVEN 1   /* (the build chose it: `-D FIRE_DEBUG_WAIT_MS=60000`, spark's wait of the toolbar; a PC takes it instead of its own 30 s) */
#else
#define FIRE_DEBUG_WAIT_MS 3000
#endif
#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <io.h>
#define DBG_HAS_TCP 1
typedef SRWLOCK dbg_mutex;
typedef CONDITION_VARIABLE dbg_cond;
typedef SOCKET dbg_socket;
#define DBG_NO_SOCKET INVALID_SOCKET
static void dbgMutexInit(dbg_mutex* m) { InitializeSRWLock(m); }
static void dbgLock(dbg_mutex* m) { AcquireSRWLockExclusive(m); }
static void dbgUnlock(dbg_mutex* m) { ReleaseSRWLockExclusive(m); }
static void dbgCondInit(dbg_cond* c) { InitializeConditionVariable(c); }
static void dbgWait(dbg_cond* c, dbg_mutex* m) { SleepConditionVariableSRW(c, m, INFINITE, 0); }
/* Waits at most `ms`; 0 when the time ran out. */
static int dbgWaitMs(dbg_cond* c, dbg_mutex* m, int ms) { return SleepConditionVariableSRW(c, m, (DWORD)ms, 0) ? 1 : 0; }
static void dbgBroadcast(dbg_cond* c) { WakeAllConditionVariable(c); }
static DWORD WINAPI dbgThreadTrampoline(LPVOID arg);
static bool dbgSpawn(void (*fn)(void)) {
    HANDLE h = CreateThread(NULL, 0, dbgThreadTrampoline, (LPVOID)fn, 0, NULL);
    if (!h) return false;
    CloseHandle(h);
    return true;
}
static DWORD WINAPI dbgThreadTrampoline(LPVOID arg) { ((void (*)(void))arg)(); return 0; }
static int dbgSockSend(dbg_socket s, const char* p, size_t n) { return send(s, p, (int)n, 0); }
static int dbgSockRecv(dbg_socket s, char* p, size_t n) { return recv(s, p, (int)n, 0); }
static void dbgCloseSocket(dbg_socket s) { shutdown(s, SD_BOTH); closesocket(s); }
static int dbgPid(void) { return (int)GetCurrentProcessId(); }
static int dbgStdinRaw(char* p, size_t n) { return _read(0, p, (unsigned)n); }
/* A frame onto stdout in one piece: the lock of the stream keeps the prints of the program out of it. */
static int dbgStdoutWrite(const char* p, size_t n) {
    int ok;
    _lock_file(stdout);
    ok = fwrite(p, 1, n, stdout) == n && fflush(stdout) == 0;
    _unlock_file(stdout);
    return ok;
}
#elif defined(FIRE_DEBUG_TRANSPORT_COM)
/* A PC without threads (dos16, dos32, bios16; a program may still have fire threads of fire's own scheduler: the agent stops all of them): no mutex, no condition, no
 * agent thread - waiting is polling the serial line (dbgPollOnce reads what the interrupt collected and feeds the frames to dbgCommand). */
#include "platform/std/fire_dbg_com.h"
#define DBG_POLLED 1
#ifndef DBG_COM_WAIT_MS
#ifdef DBG_WAIT_GIVEN
#define DBG_COM_WAIT_MS ((long)(FIRE_DEBUG_WAIT_MS))
#else
#define DBG_COM_WAIT_MS 30000L   /* (a 16-bit int: at most 32767; the program waits this long for the first command of the debugger, 0: without a limit) */
#endif
#endif
typedef int dbg_mutex;
typedef int dbg_cond;
static void dbgMutexInit(dbg_mutex* m) { *m = 0; }
static void dbgLock(dbg_mutex* m) { (void)m; }
static void dbgUnlock(dbg_mutex* m) { (void)m; }
static void dbgCondInit(dbg_cond* c) { *c = 0; }
static void dbgPollOnce(void);
static void dbgWait(dbg_cond* c, dbg_mutex* m) { (void)c; (void)m; dbgPollOnce(); }
static int dbgWaitMs(dbg_cond* c, dbg_mutex* m, int ms) { (void)c; (void)m; (void)ms; dbgPollOnce(); return 1; }
static void dbgBroadcast(dbg_cond* c) { (void)c; }
static bool dbgSpawn(void (*fn)(void)) { (void)fn; return true; }
static int dbgPid(void) { return 0; }
static int dbgStdoutWrite(const char* p, size_t n) { return dbgComWrite(p, n); }
static int dbgStdinRaw(char* p, size_t n) { (void)p; (void)n; return 0; }   /* (the line is read by dbgPollOnce, not by a thread) */
#elif defined(FIRE_PLATFORM_FREERTOS_H)
/* FreeRTOS (ESP-IDF, a board, the simulator): a mutex, a condition out of binary semaphores (like fire_cond of the platform package), the agent is a task */
#include <unistd.h>
#ifndef FIRE_DEBUG_STACK_BYTES
#define FIRE_DEBUG_STACK_BYTES 8192
#endif
#ifndef FIRE_DEBUG_PRIORITY
#define FIRE_DEBUG_PRIORITY (tskIDLE_PRIORITY + 2)
#endif
typedef SemaphoreHandle_t dbg_mutex;
typedef struct DbgCondWaiter { SemaphoreHandle_t sem; struct DbgCondWaiter* next; int queued; } DbgCondWaiter;
typedef struct { DbgCondWaiter* head; } dbg_cond;
static void dbgMutexInit(dbg_mutex* m) { *m = xSemaphoreCreateMutex(); }
static void dbgLock(dbg_mutex* m) { xSemaphoreTake(*m, portMAX_DELAY); }
static void dbgUnlock(dbg_mutex* m) { xSemaphoreGive(*m); }
static void dbgCondInit(dbg_cond* c) { c->head = NULL; }
static int dbgCondBlock(dbg_cond* c, dbg_mutex* m, TickType_t ticks) {
    DbgCondWaiter w;
    int signalled;
    w.sem = xSemaphoreCreateBinary();
    w.next = c->head;
    w.queued = 1;
    c->head = &w;
    dbgUnlock(m);
    signalled = xSemaphoreTake(w.sem, ticks) == pdTRUE;
    dbgLock(m);
    if (!signalled) {
        if (w.queued) {   /* timed out and nobody gave it: leave the queue */
            DbgCondWaiter** at;
            for (at = &c->head; *at; at = &(*at)->next)
                if (*at == &w) { *at = w.next; break; }
        } else signalled = xSemaphoreTake(w.sem, 0) == pdTRUE;
    }
    vSemaphoreDelete(w.sem);
    return signalled;
}
static void dbgWait(dbg_cond* c, dbg_mutex* m) { dbgCondBlock(c, m, portMAX_DELAY); }
static int dbgWaitMs(dbg_cond* c, dbg_mutex* m, int ms) { TickType_t t = pdMS_TO_TICKS(ms); return dbgCondBlock(c, m, t ? t : 1); }
static void dbgBroadcast(dbg_cond* c) {
    DbgCondWaiter* w = c->head;
    while (w) {
        DbgCondWaiter* next = w->next;
        w->queued = 0;
        xSemaphoreGive(w->sem);
        w = next;
    }
    c->head = NULL;
}
static void dbgTaskBody(void* arg) {
    void (*fn)(void);
    memcpy(&fn, &arg, sizeof fn);
    fn();
    vTaskDelete(NULL);
}
static bool dbgSpawn(void (*fn)(void)) {
    void* arg;
    uint32_t depth = (uint32_t)FIRE_DEBUG_STACK_BYTES;
#ifndef FIRE_FREERTOS_STACK_BYTES
    depth /= (uint32_t)sizeof(StackType_t);
#endif
    memcpy(&arg, &fn, sizeof arg);
    return xTaskCreate(dbgTaskBody, "fire_dbg", depth, arg, FIRE_DEBUG_PRIORITY, NULL) == pdPASS;
}
static int dbgPid(void) { return 0; }
#ifdef FIRE_TARGET_ESP8266
#define dbgLockStdout() ((void)0)   /* (the ESP8266 RTOS SDK newlib has no flockfile: the frame is still one write) */
#define dbgUnlockStdout() ((void)0)
#else
#define dbgLockStdout() flockfile(stdout)
#define dbgUnlockStdout() funlockfile(stdout)
#endif
static int dbgStdinRaw(char* p, size_t n) { return (int)read(fileno(stdin), p, n); }
static int dbgStdoutWrite(const char* p, size_t n) {
    size_t off = 0;
    dbgLockStdout();
    fflush(stdout);   /* (what the program printed before; then the frame in one write: a write of the console is not split) */
    while (off < n) {
        ssize_t w = write(fileno(stdout), p + off, n - off);
        if (w <= 0) break;
        off += (size_t)w;
    }
    dbgUnlockStdout();
    return off == n;
}
#ifdef FIRE_DEBUG_TRANSPORT_UART
/* ESP-IDF: the console UART. The agent installs its driver (the console then writes through it as well) and reads it; nobody else reads the console. */
#include "driver/uart.h"
#ifdef FIRE_TARGET_ESP8266
#include "esp_vfs_dev.h"   /* (the ESP8266 RTOS SDK: the older vfs name; its RAM is small, so a smaller receive buffer) */
#define FIRE_DEBUG_RX_BYTES 1024
#define uart_vfs_dev_use_driver esp_vfs_dev_uart_use_driver
#else
#include "driver/uart_vfs.h"
#define FIRE_DEBUG_RX_BYTES 2048
#endif
#include "esp_system.h"
#ifndef FIRE_DEBUG_UART
#ifdef CONFIG_ESP_CONSOLE_UART_NUM
#define FIRE_DEBUG_UART CONFIG_ESP_CONSOLE_UART_NUM
#else
#define FIRE_DEBUG_UART 0
#endif
#endif
static bool dbgUartOpen(void) {
    fflush(stdout);
    if (!uart_is_driver_installed(FIRE_DEBUG_UART) && uart_driver_install(FIRE_DEBUG_UART, FIRE_DEBUG_RX_BYTES, 0, 0, NULL, 0) != ESP_OK) return false;
    uart_vfs_dev_use_driver(FIRE_DEBUG_UART);
    return true;
}
static int dbgUartRecv(char* p, size_t n) {
    for (;;) {
        int r = uart_read_bytes(FIRE_DEBUG_UART, (uint8_t*)p, (uint32_t)n, pdMS_TO_TICKS(20));
        if (r != 0) return r;
    }
}
#endif
#else
#include <pthread.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <sys/types.h>
#include <time.h>
#include <unistd.h>
#define DBG_HAS_TCP 1
typedef pthread_mutex_t dbg_mutex;
typedef pthread_cond_t dbg_cond;
typedef int dbg_socket;
#define DBG_NO_SOCKET (-1)
static void dbgMutexInit(dbg_mutex* m) { pthread_mutex_init(m, NULL); }
static void dbgLock(dbg_mutex* m) { pthread_mutex_lock(m); }
static void dbgUnlock(dbg_mutex* m) { pthread_mutex_unlock(m); }
static void dbgCondInit(dbg_cond* c) { pthread_cond_init(c, NULL); }
static void dbgWait(dbg_cond* c, dbg_mutex* m) { pthread_cond_wait(c, m); }
static int dbgWaitMs(dbg_cond* c, dbg_mutex* m, int ms) {
    struct timespec until;
    struct timeval now;
    gettimeofday(&now, NULL);   /* (the clock of a condition with default attributes) */
    until.tv_sec = now.tv_sec + ms / 1000;
    until.tv_nsec = (long)now.tv_usec * 1000L + (long)(ms % 1000) * 1000000L;
    if (until.tv_nsec >= 1000000000L) { until.tv_sec++; until.tv_nsec -= 1000000000L; }
    return pthread_cond_timedwait(c, m, &until) == 0;
}
static void dbgBroadcast(dbg_cond* c) { pthread_cond_broadcast(c); }
static void* dbgThreadTrampoline(void* arg) { void (*fn)(void); memcpy(&fn, &arg, sizeof fn); fn(); return NULL; }
static bool dbgSpawn(void (*fn)(void)) {
    pthread_t t;
    void* arg;
    memcpy(&arg, &fn, sizeof arg);
    if (pthread_create(&t, NULL, dbgThreadTrampoline, arg) != 0) return false;
    pthread_detach(t);
    return true;
}
static int dbgSockSend(dbg_socket s, const char* p, size_t n) {
#ifdef MSG_NOSIGNAL
    return (int)send(s, p, n, MSG_NOSIGNAL);
#else
    return (int)send(s, p, n, 0);
#endif
}
static int dbgSockRecv(dbg_socket s, char* p, size_t n) { return (int)recv(s, p, n, 0); }
static void dbgCloseSocket(dbg_socket s) { shutdown(s, SHUT_RDWR); close(s); }
static int dbgPid(void) { return (int)getpid(); }
static int dbgStdinRaw(char* p, size_t n) { return (int)read(0, p, n); }
static int dbgStdoutWrite(const char* p, size_t n) {
    size_t off = 0;
    flockfile(stdout);
    fflush(stdout);
    while (off < n) {
        ssize_t w = write(fileno(stdout), p + off, n - off);
        if (w <= 0) break;
        off += (size_t)w;
    }
    funlockfile(stdout);
    return off == n;
}
#endif

/* the transport in use */
enum { DBG_T_NONE, DBG_T_TCP, DBG_T_STDIO, DBG_T_UART };
static int g_dbgTransport = DBG_T_NONE;
#ifdef DBG_HAS_TCP
static dbg_socket g_dbgSock = DBG_NO_SOCKET;
#endif
/* CRC-16/CCITT-FALSE (polynomial 0x1021, start 0xFFFF, no reflection, no final xor) of a frame's JSON */
static unsigned dbgCrc16(const char* p, size_t n) {
    unsigned crc = 0xFFFF;
    size_t i;
    int k;
    for (i = 0; i < n; i++) {
        crc ^= (unsigned)(unsigned char)p[i] << 8;
        for (k = 0; k < 8; k++) crc = (crc & 0x8000) ? ((crc << 1) ^ 0x1021) & 0xFFFF : (crc << 1) & 0xFFFF;
    }
    return crc;
}
/* Sends one message (`n` bytes of JSON, no line break). 0: the debugger is gone. */
static int dbgTransportSend(const char* p, size_t n) {
    switch (g_dbgTransport) {
#ifdef DBG_HAS_TCP
        case DBG_T_TCP: {
            size_t off = 0;
            if (g_dbgSock == DBG_NO_SOCKET) return 0;
            while (off < n) {
                int w = dbgSockSend(g_dbgSock, p + off, n - off);
                if (w <= 0) return 0;
                off += (size_t)w;
            }
            return dbgSockSend(g_dbgSock, "\n", 1) == 1;
        }
#endif
        case DBG_T_STDIO:
        case DBG_T_UART: {
            char* frame = (char*)malloc(n + 16);
            int ok;
            if (!frame) return 1;
            frame[0] = 0x1E; frame[1] = 'F'; frame[2] = 'D'; frame[3] = ':';
            memcpy(frame + 4, p, n);
            snprintf(frame + 4 + n, 12, "*%04x\n", dbgCrc16(p, n));
            ok = dbgStdoutWrite(frame, n + 10);
            free(frame);
            return ok;
        }
        default: return 0;
    }
}
/* Reads what came (lines, framed or not); <= 0: the end. */
static int dbgTransportRecv(char* p, size_t n) {
    switch (g_dbgTransport) {
#ifdef DBG_HAS_TCP
        case DBG_T_TCP: return g_dbgSock == DBG_NO_SOCKET ? 0 : dbgSockRecv(g_dbgSock, p, n);
#endif
        case DBG_T_STDIO: return dbgStdinRaw(p, n);
#ifdef FIRE_DEBUG_TRANSPORT_UART
        case DBG_T_UART: return dbgUartRecv(p, n);
#endif
        default: return 0;
    }
}
/* The end of the connection: a socket is closed; stdout and the UART stay what they are. */
static void dbgTransportClose(void) {
#ifdef DBG_HAS_TCP
    if (g_dbgTransport == DBG_T_TCP && g_dbgSock != DBG_NO_SOCKET) { dbgCloseSocket(g_dbgSock); g_dbgSock = DBG_NO_SOCKET; }
#endif
    g_dbgTransport = DBG_T_NONE;
}

/* ---- the state ---- */
enum { DBG_RUNNING, DBG_PAUSED };
enum { DBG_RUN, DBG_END, DBG_INTO, DBG_OVER, DBG_OUT };

typedef struct DbgTask DbgTask;
struct DbgThread {
    DbgThread* next;
    int id;
    char name[32];
    DbgFrame** topp;            /* &g_dbgTop of the thread */
    int state, mode;
    int32_t startLine; uint32_t startDepth;
    int32_t lastSrc, lastLine; int fresh;   /* RUN: the position last seen (a breakpoint counts when it changes); fresh: none seen yet */
    uint32_t lastDepth;   /* the depth of the frame of that line: from a deeper one back into the middle of a line = a call returned, the line was reached before it */
    volatile int pauseReq;
    const char* reason;
    int atEntry;                /* waits before the first instruction (no frame yet) */
    Value exc; int hasExc;      /* stopped at an unhandled exception */
    int resumeExc;              /* `resume`: ignore it */
    const void* declined;       /* the exception the user let go on (its rethrows do not stop again) */
    int caught;                 /* stopped at a `throw` that a catch takes (reason `thrown`): `resume` does not apply */
    const void* thrownSeen;     /* the exception it stopped for as `thrown` (the same throw does not stop twice) */
    DbgTask* task;              /* `set`: work the stopped thread does itself */
    int32_t profSrc, profLine;  /* the profiler: the line the thread is in and since when (its time goes to that line) */
    int64_t profT;
    char condError[160];        /* stopped at a breakpoint whose condition failed to evaluate: why ("" none; `stopped` says it) */
};

typedef struct DbgBuf { char* p; size_t n, cap; } DbgBuf;

struct DbgTask {
    const char* ref;
    const char* literal;
    DbgBuf* out;                /* the answer (a value, or an error text) */
    int ok, done;
    const char* command;        /* without the GIL: a command that reads values, answered by the stopped thread (dbgCommand) - NULL: `set` */
};

static dbg_mutex g_dbgM;
static dbg_cond g_dbgCv;
static const DbgProgram* g_dbgProg;

/* ---- the profiler (command `profile`, docs/spec/NATIVE_DEBUG_PROTOCOL.md): per line how often a thread entered it and the time until its next line, sent
 * with the end of the program (event `profile`, before `exited`). Counted under the GIL, by the threads themselves; a paused thread's waiting is not counted. ---- */
typedef struct DbgProfLine { int32_t src, line; uint64_t hits; int64_t ns; } DbgProfLine;
static volatile int g_dbgProfile;
static DbgProfLine* g_dbgProf;
static uint32_t g_dbgProfCap, g_dbgProfCount;
#ifdef FIRE_NO_GIL
static dbg_mutex g_dbgProfM;   /* (the threads count side by side) */
#endif

static int64_t dbgProfClock(void) {
#if defined(_WIN32)
    LARGE_INTEGER c, f;
    QueryPerformanceCounter(&c); QueryPerformanceFrequency(&f);
    return (int64_t)((double)c.QuadPart * 1e9 / (double)f.QuadPart);
#elif defined(CLOCK_MONOTONIC)
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000000 + t.tv_nsec;
#else
    return fire_plat_nowMs() * 1000000;
#endif
}

static DbgProfLine* dbgProfSlot(int32_t src, int32_t line) {
    uint32_t i, h;
    if (g_dbgProfCount * 10 >= g_dbgProfCap * 7) {
        uint32_t cap = g_dbgProfCap ? g_dbgProfCap * 2 : 1024, j;
        DbgProfLine* grown = (DbgProfLine*)calloc(cap, sizeof(DbgProfLine));
        if (!grown) return NULL;
        for (j = 0; j < g_dbgProfCap; j++)
            if (g_dbgProf[j].line > 0) {
                h = ((uint32_t)g_dbgProf[j].src * 2654435761u ^ (uint32_t)g_dbgProf[j].line * 40503u) & (cap - 1);
                while (grown[h].line > 0) h = (h + 1) & (cap - 1);
                grown[h] = g_dbgProf[j];
            }
        free(g_dbgProf);
        g_dbgProf = grown; g_dbgProfCap = cap;
    }
    h = ((uint32_t)src * 2654435761u ^ (uint32_t)line * 40503u) & (g_dbgProfCap - 1);
    for (i = 0; i < g_dbgProfCap; i++, h = (h + 1) & (g_dbgProfCap - 1)) {
        DbgProfLine* e = &g_dbgProf[h];
        if (e->line == line && e->src == src) return e;
        if (e->line <= 0) { e->src = src; e->line = line; g_dbgProfCount++; return e; }
    }
    return NULL;
}

/* The thread is at `src`/`line` now (`entered`: it came to the start of the line). */
static void dbgProfHit(DbgThread* t, int32_t src, int32_t line, int entered) {
    int64_t now = dbgProfClock();
    DbgProfLine* e;
#ifdef FIRE_NO_GIL
    dbgLock(&g_dbgProfM);
#endif
    if (t->profLine > 0 && (e = dbgProfSlot(t->profSrc, t->profLine)) != NULL) e->ns += now - t->profT;
    if (line > 0 && entered && (e = dbgProfSlot(src, line)) != NULL) e->hits++;
#ifdef FIRE_NO_GIL
    dbgUnlock(&g_dbgProfM);
#endif
    t->profSrc = src; t->profLine = line; t->profT = now;
}
static DbgThread* g_dbgThreads;
static DbgThread g_dbgMain;
static int g_dbgNextId = 1, g_dbgFireCount = 0;
static int g_dbgConnected = 0;
/* A framed transport: the debugger has sent its first command (before that the main thread waits at most FIRE_DEBUG_WAIT_MS); it did not come in time. */
static int g_dbgClaimed = 0, g_dbgGaveUp = 0;
static int64_t g_dbgWaitUntil = 0;
static long g_dbgWaitMs = FIRE_DEBUG_WAIT_MS;
/* The program's standard input while the agent owns the input (a framed transport): what came that was no frame, read by IO (fire_dbgStdinRead). */
typedef struct DbgInput { char* p; size_t n, cap, pos; int eof; } DbgInput;
static DbgInput g_dbgIn;
/* the breakpoints: an immutable list (source, line pairs), replaced as a whole (the old ones are kept: a hook may still read them) */
/* A breakpoint (`breakpoints`): where, and what it asks before the thread stops - a condition (it stops when it is true), a hit count (the hits with a true
 * condition: it stops when they are == N, >= N or a multiple of N) and a message to log instead of stopping (a tracepoint, `{expr}` placeholders). `hits`
 * counts on (under g_dbgM); a list that replaces it takes the counts of the same breakpoints. The lists are never freed (a running thread may hold one). */
enum { DBG_HIT_NONE, DBG_HIT_EQ, DBG_HIT_GE, DBG_HIT_MOD };
typedef struct DbgBp { int32_t src, line; char* cond; char* log; int64_t hitN; int hitOp; int64_t hits; } DbgBp;
typedef struct DbgBps { int32_t n; struct DbgBps* older; DbgBp* bps; } DbgBps;
static DbgBps* volatile g_dbgBps;
static int g_dbgBpGen = 0;   /* (counts the `breakpoints` commands) */
#ifdef FIRE_MODULES
/* the plugins with sources (fire_dbgPlugin): their sources come after the program's, their classes are shown with their own tables */
static const FirePlugin* g_dbgPlugins[64];
static int g_dbgPluginCount = 0;
static int32_t g_dbgPluginSources = 0;
#endif
#if defined(FIRE_MODULES) || defined(FIRE_VM)
#ifndef FIRE_DEBUG_PLUGIN_WAIT_MS
#define FIRE_DEBUG_PLUGIN_WAIT_MS 2000
#endif
#endif
/* The class of an object for the debugger: a plugin's from its table, the program's from fire_dbgClass. */
static const DbgClass* dbgClassOf(uint32_t cls) {
#ifdef FIRE_MODULES
    int i;
    for (i = 0; i < g_dbgPluginCount; i++) {
        const FirePlugin* p = g_dbgPlugins[i];
        if (p->dbgClass && cls >= *p->base && cls < *p->base + p->nclasses) return (const DbgClass*)p->dbgClass(cls - *p->base);
    }
#endif
    return fire_dbgClass(cls);
}

/* ---- JSON out ---- */
static void dbgPutN(DbgBuf* b, const char* s, size_t n) {
    if (b->n + n + 1 > b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 1024;
        char* p;
        while (cap < b->n + n + 1) cap *= 2;
        p = (char*)realloc(b->p, cap);
        if (!p) return;
        b->p = p; b->cap = cap;
    }
    memcpy(b->p + b->n, s, n);
    b->n += n;
    b->p[b->n] = 0;
}
static void dbgPut(DbgBuf* b, const char* s) { dbgPutN(b, s, strlen(s)); }
/* (the digits by hand, not "%lld": the nano printf of a small libc - ESP8266_RTOS_SDK's default - has no 64-bit integers, and this is on every message) */
static void dbgPutI(DbgBuf* b, long long v) {
    char t[24];
    unsigned long long u = v < 0 ? 0ull - (unsigned long long)v : (unsigned long long)v;
    int n = (int)sizeof t;
    t[--n] = 0;
    do { t[--n] = (char)('0' + (int)(u % 10u)); u /= 10u; } while (u != 0 && n > 1);
    if (v < 0) t[--n] = '-';
    dbgPut(b, t + n);
}
/* A JSON string from UTF-8 (C text: names, files): what is not printable ASCII becomes \u of its UTF-16 units. */
static void dbgPutS(DbgBuf* b, const char* s) {
    fire_char16 units[2];
    dbgPut(b, "\"");
    while (s && *s) {
        unsigned c = (unsigned char)*s;
        if (c >= 0x20 && c < 0x7F && c != '"' && c != '\\') { dbgPutN(b, s, 1); s++; continue; }
        if (c < 0x80) {
            char t[8];
            if (c == '"' || c == '\\') { t[0] = '\\'; t[1] = (char)c; dbgPutN(b, t, 2); }
            else { snprintf(t, sizeof t, "\\u%04x", c); dbgPut(b, t); }
            s++;
            continue;
        }
        {
            /* one code point of UTF-8 */
            char one[5] = {0};
            int len = (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1, k, n;
            for (k = 0; k < len && s[k]; k++) one[k] = s[k];
            s += k;
            n = (int)utf8ToUtf16(one, units, 4);
            for (k = 0; k < n; k++) { char t[8]; snprintf(t, sizeof t, "\\u%04x", (unsigned)units[k]); dbgPut(b, t); }
        }
    }
    dbgPut(b, "\"");
}
/* A JSON string from UTF-16 (a fire string), at most `max` units (then "..."). Returns whether it was cut. */
static int dbgPutS16(DbgBuf* b, const fire_char16* p, FireLen n, uint32_t max) {
    FireLen i;
    int cut = n > max;
    if (cut) n = max;
    dbgPut(b, "\"");
    for (i = 0; i < n; i++) {
        unsigned c = p[i];
        char t[8];
        if (c >= 0x20 && c < 0x7F && c != '"' && c != '\\') { t[0] = (char)c; dbgPutN(b, t, 1); }
        else if (c == '"' || c == '\\') { t[0] = '\\'; t[1] = (char)c; dbgPutN(b, t, 2); }
        else { snprintf(t, sizeof t, "\\u%04x", c); dbgPut(b, t); }
    }
    if (cut) dbgPut(b, "...");
    dbgPut(b, "\"");
    return cut;
}

/* The inside of a JSON string (no quotes): from UTF-8 (a C text) / from UTF-16 - pure ASCII, the rest as \u. */
static void dbgPutEsc(DbgBuf* b, const char* s) {
    DbgBuf q = {NULL, 0, 0};
    dbgPutS(&q, s);
    if (q.p && q.n >= 2) dbgPutN(b, q.p + 1, q.n - 2);
    free(q.p);
}
static void dbgPutEsc16(DbgBuf* b, const fire_char16* p, FireLen n) {
    DbgBuf q = {NULL, 0, 0};
    dbgPutS16(&q, p, n, 4000);
    if (q.p && q.n >= 2) dbgPutN(b, q.p + 1, q.n - 2);
    free(q.p);
}

/* Sends a message (with the lock held); a failed write means the debugger is gone. */
static void dbgSendLine(DbgBuf* b) {
    if (g_dbgTransport == DBG_T_NONE || !b->p) return;
    if (!dbgTransportSend(b->p, b->n)) g_dbgArmed = 0;
}

/* ---- JSON in: a flat object of the command, read on demand ---- */
static const char* dbgSkipWs(const char* p) { while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++; return p; }
static const char* dbgSkipValue(const char* p) {
    p = dbgSkipWs(p);
    if (*p == '"') {
        for (p++; *p && *p != '"'; p++) if (*p == '\\' && p[1]) p++;
        return *p ? p + 1 : p;
    }
    if (*p == '[' || *p == '{') {
        int depth = 0;
        for (; *p; p++) {
            if (*p == '"') { p = dbgSkipValue(p) - 1; continue; }
            if (*p == '[' || *p == '{') depth++;
            else if (*p == ']' || *p == '}') { if (--depth == 0) return p + 1; }
        }
        return p;
    }
    while (*p && *p != ',' && *p != '}' && *p != ']' && *p != ' ') p++;
    return p;
}
/* The value of `key` in the object `json` (its first character), null when it is not there. */
static const char* dbgFind(const char* json, const char* key) {
    const char* p = dbgSkipWs(json);
    size_t klen = strlen(key);
    if (*p != '{') return NULL;
    p++;
    for (;;) {
        const char* k;
        p = dbgSkipWs(p);
        if (*p != '"') return NULL;
        k = p + 1;
        p = dbgSkipValue(p);
        {
            int match = (size_t)(p - 1 - k) == klen && strncmp(k, key, klen) == 0;
            p = dbgSkipWs(p);
            if (*p != ':') return NULL;
            p = dbgSkipWs(p + 1);
            if (match) return p;
        }
        p = dbgSkipWs(dbgSkipValue(p));
        if (*p != ',') return NULL;
        p++;
    }
}
static long long dbgInt(const char* json, const char* key, long long def) {
    const char* v = dbgFind(json, key);
    if (!v || !(*v == '-' || (*v >= '0' && *v <= '9'))) return def;
    return strtoll(v, NULL, 10);
}
static int dbgBool(const char* json, const char* key, int def) {
    const char* v = dbgFind(json, key);
    if (!v) return def;
    if (strncmp(v, "true", 4) == 0) return 1;
    if (strncmp(v, "false", 5) == 0) return 0;
    return def;
}
/* A JSON string as UTF-8 into `out` (escapes decoded). false when the key is missing or no string. */
static bool dbgStr(const char* json, const char* key, char* out, size_t cap) {
    const char* v = dbgFind(json, key);
    size_t n = 0;
    if (!v || *v != '"' || cap == 0) return false;
    for (v++; *v && *v != '"' && n + 4 < cap; v++) {
        if (*v != '\\') { out[n++] = *v; continue; }
        v++;
        switch (*v) {
            case 'n': out[n++] = '\n'; break;
            case 't': out[n++] = '\t'; break;
            case 'r': out[n++] = '\r'; break;
            case 'b': out[n++] = '\b'; break;
            case 'f': out[n++] = '\f'; break;
            case 'u': {
                uint32_t cp = 0;   /* (not unsigned: 16 bits on dos16) */
                int k;
                for (k = 1; k <= 4 && v[k]; k++) { char c = v[k]; cp = cp * 16 + (uint32_t)(c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0'); }
                v += 4;
                if (cp >= 0xD800 && cp < 0xDC00 && v[1] == '\\' && v[2] == 'u') {
                    uint32_t lo = 0;
                    for (k = 3; k <= 6 && v[k]; k++) { char c = v[k]; lo = lo * 16 + (uint32_t)(c >= 'a' ? c - 'a' + 10 : c >= 'A' ? c - 'A' + 10 : c - '0'); }
                    if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); v += 6; }
                }
                if (cp < 0x80) out[n++] = (char)cp;
                else if (cp < 0x800) { out[n++] = (char)(0xC0 | (cp >> 6)); out[n++] = (char)(0x80 | (cp & 0x3F)); }
                else if (cp < 0x10000) { out[n++] = (char)(0xE0 | (cp >> 12)); out[n++] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[n++] = (char)(0x80 | (cp & 0x3F)); }
                else { out[n++] = (char)(0xF0 | (cp >> 18)); out[n++] = (char)(0x80 | ((cp >> 12) & 0x3F)); out[n++] = (char)(0x80 | ((cp >> 6) & 0x3F)); out[n++] = (char)(0x80 | (cp & 0x3F)); }
                break;
            }
            default: if (*v) out[n++] = *v; else v--; break;
        }
    }
    out[n] = 0;
    return true;
}

/* ---- threads ---- */
static DbgThread* dbgThreadById(int id) {
    DbgThread* t;
    for (t = g_dbgThreads; t; t = t->next) if (t->id == id) return t;
    return NULL;
}
static void dbgPosition(DbgThread* t, int32_t* src, int32_t* line, uint32_t* depth) {
    DbgFrame* top = *t->topp;
    if (top && !t->atEntry) { *src = top->src; *line = top->line; *depth = top->depth; }
    else { *src = g_dbgProg->entrySrc; *line = g_dbgProg->entryLine; *depth = 0; }
}
static void dbgPutExc(DbgBuf* b, Value e) {
    Obj* o = asObj(e);
    int32_t index = excMessageIndex(o->cls);
    dbgPut(b, "{\"class\":");
    dbgPutS(b, className(o->cls));
    if (index >= 0 && (uint32_t)index < o->nfields && objFields(o)[index].kind == K_String) {
        const Str* s = strOf(objFields(o)[index]);
        dbgPut(b, ",\"message\":");
        dbgPutS16(b, s->data, s->length, 4000);
    }
    dbgPut(b, "}");
}
/* `stopped` (with the lock held). */
static void dbgSendStopped(DbgThread* t) {
    DbgBuf b = {NULL, 0, 0};
    int32_t src, line; uint32_t depth;
    dbgPosition(t, &src, &line, &depth);
    dbgPut(&b, "{\"event\":\"stopped\",\"thread\":"); dbgPutI(&b, t->id);
    dbgPut(&b, ",\"reason\":"); dbgPutS(&b, t->reason);
    dbgPut(&b, ",\"source\":"); dbgPutI(&b, src);
    dbgPut(&b, ",\"line\":"); dbgPutI(&b, line);
    dbgPut(&b, ",\"depth\":"); dbgPutI(&b, depth);
    if (t->hasExc) { dbgPut(&b, ",\"exception\":"); dbgPutExc(&b, t->exc); }
    if (t->condError[0]) { dbgPut(&b, ",\"conditionError\":"); dbgPutS(&b, t->condError); }
    dbgPut(&b, "}");
    dbgSendLine(&b);
    free(b.p);
}

static void dbgRunTask(DbgThread* t);
static void dbgCommand(const char* json);
static void dbgHello(DbgBuf* b, const DbgProgram* program, int again);
#if defined(FIRE_THREADS) && defined(FIRE_NO_GIL)
static int g_dbgOnThread = 0;   /* a stopped thread answers a command that reads values (one at a time: the agent waits for it) */
#endif

#ifdef FIRE_SIM_HOST
#ifdef FIRE_VM
#include "../abi/fire_sim_link.h"
#else
#include "abi/fire_sim_link.h"
#endif
#else
#define dbgSimStand(delta) ((void)0)
void fire_dbgEnding(void) {}
#endif

/* The thread stops and waits until the debugger lets it go on. `gil`: it holds the GIL (released while it waits, so that the other threads run). */
static void dbgPark(DbgThread* t, const char* reason, int gil) {
    /* what the program wrote before it stops reaches the debugger's console first (stdout into a pipe is not line-buffered in a native program) */
    fflush(stdout);
    fflush(stderr);
    dbgLock(&g_dbgM);
    if (!g_dbgArmed) { t->condError[0] = 0; dbgUnlock(&g_dbgM); return; }
    t->state = DBG_PAUSED;
    t->reason = reason;
    t->pauseReq = 0;
    dbgSimStand(1);
    dbgSendStopped(t);
#if defined(FIRE_THREADS) && !defined(DBG_POLLED)
    if (gil) gilRelease();
#else
    (void)gil;
#endif
    while (t->state == DBG_PAUSED && g_dbgArmed) {
        if (!g_dbgClaimed) {
            /* a framed transport, the main thread at its entry: the debugger has FIRE_DEBUG_WAIT_MS for its first command, else the program runs without it */
            int64_t left = g_dbgWaitUntil - fire_plat_nowMs();
            if (left > 0) dbgWaitMs(&g_dbgCv, &g_dbgM, (int)left);
            if (!g_dbgClaimed && g_dbgWaitUntil - fire_plat_nowMs() <= 0) {
                g_dbgGaveUp = 1;
                g_dbgArmed = 0;
                fprintf(stderr, "fire debug: no debugger within %ld ms - running without one\n", g_dbgWaitMs);
            }
            continue;
        }
        if (t->task) {
            DbgTask* task = t->task;
            dbgUnlock(&g_dbgM);
#if defined(FIRE_THREADS) && !defined(DBG_POLLED)
            gilAcquire();
#endif
#if defined(FIRE_THREADS) && defined(FIRE_NO_GIL)
            if (task->command) { g_dbgOnThread = 1; dbgCommand(task->command); g_dbgOnThread = 0; }
            else
#endif
            dbgRunTask(t);
#if defined(FIRE_THREADS) && !defined(DBG_POLLED)
            gilRelease();
#endif
            dbgLock(&g_dbgM);
            task->done = 1;
            t->task = NULL;
            dbgBroadcast(&g_dbgCv);
            continue;
        }
        dbgWait(&g_dbgCv, &g_dbgM);
    }
    t->state = DBG_RUNNING;
    t->condError[0] = 0;
    dbgSimStand(-1);
    if (g_dbgProfile) t->profT = dbgProfClock();   /* (the time it stood is no time of its line) */
    dbgUnlock(&g_dbgM);
#if defined(FIRE_THREADS) && !defined(DBG_POLLED)
    if (gil) gilAcquire();
#endif
}

static DbgBp* dbgBreakpointAt(int32_t src, int32_t line) {
    DbgBps* bps = g_dbgBps;
    int32_t i;
    if (!bps) return NULL;
    for (i = 0; i < bps->n; i++) if (bps->bps[i].src == src && bps->bps[i].line == line) return &bps->bps[i];
    return NULL;
}
/* The next line with code from `line` on in the source (a breakpoint with `near`: "run to cursor" on a comment or an empty line); none after it: `line`. */
static int32_t dbgLineWithCode(int32_t src, int32_t line) {
    int32_t best = 0, i;
    if (!g_dbgProg) return line;
    for (i = 0; i < g_dbgProg->nlines; i++) {
        int32_t l = g_dbgProg->lines[2 * i + 1];
        if (g_dbgProg->lines[2 * i] == src && l >= line && (best == 0 || l < best)) best = l;
    }
    return best ? best : line;
}
/* (below) The thread reached the breakpoint `bp` (its frames are the agent's): whether it stops - its condition, its hit count; a tracepoint logs. */
static int dbgBreakpointHit(DbgThread* t, DbgBp* bp);
#define DBG_BP_PLAIN(bp) (!(bp)->cond && !(bp)->log && (bp)->hitOp == DBG_HIT_NONE)

void fire_dbgLine(DbgFrame* f) { fire_dbgLineAt(f, 1); }
void fire_dbgLineAt(DbgFrame* f, int entered) {
    DbgThread* t = g_dbgSelf;
    const char* reason = NULL;
    if (t && g_dbgProfile) dbgProfHit(t, f->src, f->line, entered);
    if (!t || g_dbgNest || !g_dbgArmed) return;
#ifdef DBG_POLLED
    if (g_dbgCom.tail != g_dbgCom.head) { dbgPollOnce(); if (!g_dbgArmed) return; }   /* (the debugger's commands while the program runs: pause, breakpoints) */
#endif
    if (t->pauseReq) reason = "pause";
    else switch (t->mode) {
        case DBG_RUN:
            if (t->fresh || f->src != t->lastSrc || f->line != t->lastLine) {
                int skip = t->fresh || (!entered && (uint32_t)f->depth < t->lastDepth);
                t->fresh = 0;
                t->lastSrc = f->src; t->lastLine = f->line; t->lastDepth = (uint32_t)f->depth;
                if (!skip) {
                    DbgBp* bp = dbgBreakpointAt(f->src, f->line);
                    if (bp && (DBG_BP_PLAIN(bp) || dbgBreakpointHit(t, bp))) reason = "breakpoint";
                }
            }
            break;
        case DBG_INTO: if (f->line != t->startLine || f->depth != t->startDepth) reason = "step"; break;
        case DBG_OVER: if (f->depth <= t->startDepth && f->line != t->startLine) reason = "step"; break;
        case DBG_OUT: if (f->depth < t->startDepth) reason = "step"; break;
        default: break;
    }
    if (reason) dbgPark(t, reason, 1);
}
void fire_dbgRet(DbgFrame* caller) {
    if (g_unwind.active) return;   /* unwinding (an exception, a catch block leaving): the VM goes straight to the handler */
    fire_dbgLineAt(caller, 0);
}

/* An exception that no catch of this thread takes (fire_rt.h knows that): stop at the throw. 1 = the debugger ignores it (`resume`). */
int fire_dbgUnhandled(Value exception) {
    DbgThread* t = g_dbgSelf;
    int resumed;
    if (!t || !g_dbgArmed || g_dbgNest || exception.p == t->declined) return 0;
    t->exc = exception; t->hasExc = 1; t->resumeExc = 0;
    dbgPark(t, "unhandled", 1);
    resumed = t->resumeExc;
    t->hasExc = 0; t->resumeExc = 0;
    if (!resumed) t->declined = exception.p;
    return resumed;
}

/* A `throw` that a catch of this thread takes, while the debugger asks for those too (`exceptions` with `thrown`): stop at the throw (reason `thrown`,
 * the exception in `stopped`); going on, the exception goes to its catch - `resume` does not apply. */
#ifdef FIRE_VM
static bool vmDbgWouldBeCaught(Value exception);
#endif
/* An object dies: the exception the thread stopped for as `thrown` does not count any more (its memory can be the next exception's). */
void fire_dbgForget(const void* object) {
    DbgThread* t = g_dbgSelf;
    if (t && t->thrownSeen == object) t->thrownSeen = NULL;
}

void fire_dbgThrown(Value exception) {
    DbgThread* t = g_dbgSelf;
    if (!t || !g_dbgArmed || !g_dbgThrown || g_dbgNest || exception.p == t->thrownSeen) return;
#ifdef FIRE_VM
    /* (the VM: the bottom of the script takes every exception - one only it takes is unhandled, it stops as such, not twice) */
    if (!vmDbgWouldBeCaught(exception)) return;
#endif
    t->exc = exception; t->hasExc = 1; t->resumeExc = 0; t->caught = 1;
    t->thrownSeen = exception.p;
    dbgPark(t, "thrown", 1);
    t->hasExc = 0; t->caught = 0;
}

/* ---- values ---- */
static const char* dbgKindName(Value v) {
    switch (v.kind) {
        case K_Bool: return "bool";
        case K_Int: return "int";
        case K_Word: return "word";
        case K_Float: return "float";
        case K_Char: return "char";
        case K_String: return "string";
        case K_Class: return "object";
        case K_Lambda: return "lambda";
        case K_PtrVar: case K_PtrByte: case K_PtrElem: case K_PtrField: case K_PtrObj: return "pointer";
        case K_Array: return "array";
        case K_Buffer: return "buffer";
        default: return "undefined";
    }
}
static bool dbgAlive(Value v) {
    if (v.kind != K_Class && v.kind != K_Array && v.kind != K_Buffer) return true;
    if (!v.p) return false;
    return leafAlive(v);
}
/* One value (V of the protocol): name, kind, display, ref. */
static void dbgPutValue(DbgBuf* b, const char* name, Value v, const char* ref) {
    dbgPut(b, "{\"name\":"); dbgPutS(b, name);
    dbgPut(b, ",\"kind\":"); dbgPutS(b, dbgKindName(v));
    if (v.kind == K_Class) {
        if (!dbgAlive(v)) dbgPut(b, ",\"display\":\"<destroyed>\"");
        else {
            Obj* o = objAt(v);
            /* (an object whose fields are all C numbers - `defined` ones, declared or derived - has no Value slots: its fields are its class's places) */
            const DbgClass* dc = dbgClassOf(o->cls);
            dbgPut(b, ",\"class\":"); dbgPutS(b, className(o->cls));
            dbgPut(b, ",\"display\":"); dbgPutS(b, className(o->cls));
            if ((dc && dc->places ? dc->nfields : o->nfields) > 0) dbgPut(b, ",\"expandable\":true");
        }
    }
    else if (v.kind == K_Array) {
        if (!dbgAlive(v)) dbgPut(b, ",\"display\":\"<destroyed>\"");
        else {
            char t[40];
            FireLen n = arrOf(v)->length;
            snprintf(t, sizeof t, "Array[%llu]", (unsigned long long)n);
            dbgPut(b, ",\"length\":"); dbgPutI(b, (int64_t)n);
            dbgPut(b, ",\"display\":"); dbgPutS(b, t);
            if (n > 0) dbgPut(b, ",\"expandable\":true");
        }
    }
    else if (v.kind == K_String) {
        const Str* s = strOf(v);
        dbgPut(b, ",\"display\":");
        if (dbgPutS16(b, s->data, s->length, 4000)) dbgPut(b, ",\"truncated\":true");
    }
    else if (v.kind == K_Buffer && !dbgAlive(v)) dbgPut(b, ",\"display\":\"<destroyed>\"");
    else {
        Piece piece;
        pieceOf(v, &piece, NULL);   /* (not an object: no fire code, no allocation) */
        dbgPut(b, ",\"display\":");
        dbgPutS16(b, piece.p, piece.n, 4000);
    }
    if (ref && *ref) { dbgPut(b, ",\"ref\":"); dbgPutS(b, ref); }   /* (a value `evaluate` computed has no path) */
    dbgPut(b, "}");
}

/* A frame is about to be read: the VM in C makes the levels, the name and the position of its frames only for the frames the agent reads
 * (vm_debug.c, vmDbgReady); the frames of a native build are always complete. */
#ifdef FIRE_VM
static void vmDbgReady(DbgFrame* f);
#define DBG_READY(f) vmDbgReady(f)
#else
#define DBG_READY(f) ((void)0)
#endif

/* The level `depth` of the scope chain of a frame (0 = the innermost), null when there is none. */
static const DbgLevel* dbgLevel(DbgFrame* f, int depth) {
    int32_t lv;
    DBG_READY(f);
    if (!f || !f->fn || !f->fn->levels) return NULL;
    lv = f->lv;
    while (lv >= 0 && depth > 0) { lv = f->fn->levels[lv].parent; depth--; }
    return lv >= 0 && f->fn->levels[lv].functionTop != 2 ? &f->fn->levels[lv] : NULL;
}
/* The bottom frame of a thread and the level of its own globals (a fire body), null when it has none. */
static const DbgLevel* dbgThreadGlobals(DbgThread* t, DbgFrame** bottom) {
    DbgFrame* f = t->atEntry ? NULL : *t->topp;
    int32_t lv;
    if (!f) return NULL;
    while (f->prev) f = f->prev;
    *bottom = f;
    DBG_READY(f);
    if (!f->fn || !f->fn->levels || f->lv < 0) return NULL;
    for (lv = f->lv; f->fn->levels[lv].parent >= 0; lv = f->fn->levels[lv].parent) {}
    return f->fn->levels[lv].functionTop == 2 ? &f->fn->levels[lv] : NULL;
}

/* Resolves a ref (docs/spec/NATIVE_DEBUG_PROTOCOL.md "Werte"): the slot of the value, or null with a reason. `thread` is the thread a `l:`/`t:` ref names. */
static Value* dbgResolveField(const char* ref, const char** error, DbgThread** thread, Value* object, long* field);
static Value g_dbgScratch;   /* a packed field or element, read for the debugger (dbgResolveField) */
static int64_t g_dbgElement;   /* the last step was this element of an array (`object`), -1: none */
static Value* dbgResolve(const char* ref, const char** error, DbgThread** thread) {
    Value object;
    long field;
    return dbgResolveField(ref, error, thread, &object, &field);
}
/* Like dbgResolve; when the last step is a field of an object, that object and the index of the field (else `field` is -1);
 * when it is an element of an array, the array and g_dbgElement. */
static Value* dbgResolveField(const char* ref, const char** error, DbgThread** thread, Value* object, long* field) {
    Value* slot = NULL;
    const char* p = ref;
    *thread = NULL;
    *field = -1;
    g_dbgElement = -1;
    if (p[0] == 'g' && p[1] == ':') {
        long n = strtol(p + 2, (char**)&p, 10);
        if (n < 0 || n >= g_dbgProg->nglobals || n >= g_dbgGlobalCount || !g_dbgProg->globals[n].slot) { *error = "no such global"; return NULL; }
        slot = g_dbgProg->globals[n].slot;
    }
    else if (p[0] == 'T' && p[1] == ':') {
        long id = strtol(p + 2, (char**)&p, 10), index;
        DbgThread* t = dbgThreadById((int)id);
        DbgFrame* bottom = NULL;
        const DbgLevel* level;
        if (!t || t->state != DBG_PAUSED) { *error = "the thread is not paused"; return NULL; }
        *thread = t;
        if (*p != ':') { *error = "bad ref"; return NULL; }
        index = strtol(p + 1, (char**)&p, 10);
        level = dbgThreadGlobals(t, &bottom);
        if (!level || index < 0 || index >= level->count || !bottom->vars || level->vars[index].index == 0xFFFF) { *error = "no such variable"; return NULL; }
        slot = bottom->vars[level->vars[index].index];
    }
    else if (p[0] == 'S' && p[1] == ':') {
        /* a static field (`evaluate`: Class.field) */
        long n = strtol(p + 2, (char**)&p, 10);
        if (n < 0 || n >= g_dbgProg->nstatics || !g_dbgProg->statics[n].slot) { *error = "no such static field"; return NULL; }
        slot = g_dbgProg->statics[n].slot;
    }
    else if ((p[0] == 'l' || p[0] == 't' || p[0] == 'F' || p[0] == 'h') && p[1] == ':') {
        /* (F:THREAD:FRAME:SCOPE:INDEX and h:THREAD:FRAME - a variable and `this` of an outer frame, from `evaluate` with `frame`) */
        char kind = p[0];
        long id = strtol(p + 2, (char**)&p, 10);
        DbgThread* t = dbgThreadById((int)id);
        DbgFrame* f;
        if (!t || t->state != DBG_PAUSED) { *error = "the thread is not paused"; return NULL; }
        *thread = t;
        f = t->atEntry ? NULL : *t->topp;
        if (kind == 'F' || kind == 'h') {
            long frame;
            if (*p != ':') { *error = "bad ref"; return NULL; }
            frame = strtol(p + 1, (char**)&p, 10);
            while (f && frame-- > 0) f = f->prev;
            if (!f || frame >= 0) { *error = "no such frame"; return NULL; }
            kind = kind == 'F' ? 'l' : 't';
        }
        if (kind == 't') {
            if (!f || !f->thisSlot) { *error = "no this"; return NULL; }
            slot = f->thisSlot;
        }
        else {
            long depth, index;
            const DbgLevel* level;
            if (*p != ':') { *error = "bad ref"; return NULL; }
            depth = strtol(p + 1, (char**)&p, 10);
            if (*p != ':') { *error = "bad ref"; return NULL; }
            index = strtol(p + 1, (char**)&p, 10);
            level = dbgLevel(f, (int)depth);
            if (!level || index < 0 || index >= level->count || !f->vars || level->vars[index].index == 0xFFFF) { *error = "no such variable"; return NULL; }
            slot = f->vars[level->vars[index].index];
        }
    }
    else { *error = "bad ref"; return NULL; }
    while (*p == '/') {
        long long k = strtoll(p + 1, (char**)&p, 10);
        Value v = *slot;
        if (!dbgAlive(v)) { *error = "the value is gone"; return NULL; }
        *field = -1;
        g_dbgElement = -1;
        const DbgClass* kc = v.kind == K_Class ? dbgClassOf(objAt(v)->cls) : NULL;
        if (kc && kc->places && k >= 0 && k < (long long)kc->nfields) {
            /* (a field by its place: a packed one is read into a copy - `set` writes it through the setter) */
            const FirePlace* pl = &kc->places[k];
            if (pl->raw || pl->half >= 0) { g_dbgScratch = placeGet(objAt(v), pl); slot = &g_dbgScratch; }
            else slot = &objFields(objAt(v))[pl->slot];
            *object = v; *field = (long)k;
        }
        else if (v.kind == K_Class && k >= 0 && k < (long long)objAt(v)->nfields) { slot = &objFields(objAt(v))[k]; *object = v; *field = (long)k; }
        else if (v.kind == K_Array && k >= 0 && (uint64_t)k < arrOf(v)->length) {
            /* (a number of a packed array is read into a copy: the array stays packed - as Values a long one would need many times its memory) */
            g_dbgScratch = arrElemGet(arrOf(v), (FireLen)k);
            slot = &g_dbgScratch;
            *object = v; g_dbgElement = (int64_t)k;
        }
        else { *error = "the value is gone"; return NULL; }
    }
    if (*p) { *error = "bad ref"; return NULL; }
    return slot;
}

/* ---- setting a value (`set`): done by the stopped thread itself, like an assignment of the program ---- */
static bool dbgParseLiteral(const char* text, Value old, Value* out, OwnList* list) {
    const char* p = text;
    while (*p == ' ') p++;
    if (strcmp(p, "true") == 0 || strcmp(p, "True") == 0) { *out = Bool(true); return true; }
    if (strcmp(p, "false") == 0 || strcmp(p, "False") == 0) { *out = Bool(false); return true; }
    if (strcmp(p, "undefined") == 0) { *out = Undef(); return true; }
    if (*p == '"') {
        /* a string literal: \" \\ \n \t */
        size_t n = strlen(p), i, k = 0;
        char* utf8 = (char*)malloc(n + 1);
        fire_char16* units;
        FireLen count;
        Value s;
        if (!utf8) return false;
        for (i = 1; i < n && p[i] != '"'; i++) {
            if (p[i] == '\\' && i + 1 < n) {
                i++;
                utf8[k++] = p[i] == 'n' ? '\n' : p[i] == 't' ? '\t' : p[i];
            }
            else utf8[k++] = p[i];
        }
        utf8[k] = 0;
        units = (fire_char16*)malloc((k + 2) * sizeof(fire_char16));
        if (!units) { free(utf8); return false; }
        count = utf8ToUtf16(utf8, units, (FireLen)k + 2);
        s = newStrFrom(units, count, list);
        free(units);
        free(utf8);
        *out = s;
        return true;
    }
    {
        char* end;
        uint32_t unit = (old.kind == K_Int || old.kind == K_Float || old.kind == K_Undefined) ? old.unit : 0;
        long long i = strtoll(p, &end, 10);
        if (end != p && *end == 0) { *out = IntW((int64_t)i, unit, old.kind == K_Int ? old.wide : 0); return true; }   /* (as wide as what it takes the place of) */
        {
            double d = strtod(p, &end);
            if (end != p && *end == 0) { *out = Float((Real)d, unit); return true; }
        }
    }
    return false;
}
/* The catch block of `set`: an exception of a setter (the declared kind of a field, a probe) is the answer. */
static Value g_dbgSetExc;
static void dbgSetCatch(void* ctx, uint32_t ci, Value e) { (void)ci; g_dbgSetExc = e; clearPending(e); exitJump((Handler*)ctx, 0); }
static void dbgRunTask(DbgThread* t) {
    static const int32_t anything[] = {-1};
    static const HandlerInfo catchAll = {1, anything, 0, NULL};
    DbgTask* task = t->task;
    const char* error = NULL;
    DbgThread* owner;
    Value object;
    long field;
    Value* slot = dbgResolveField(task->ref, &error, &owner, &object, &field);
    Value nv, old;
    if (!slot) { dbgPutS(task->out, error); return; }
    old = *slot;
    if (!dbgParseLiteral(task->literal, old, &nv, g_globalOwn)) { dbgPutS(task->out, "not a literal (a number, true, false, undefined or a string in quotes)"); return; }
    if (field >= 0 || g_dbgElement >= 0) {
        /* a field: its setter, an element: the store of an assignment - under a catch block of our own (an exception does not reach the program) */
        int64_t element = g_dbgElement;
        Handler h;
        h.info = &catchAll; h.fn = dbgSetCatch; h.ctx = &h;
        pushHandler(&h);
        g_dbgNest++;
        if (element >= 0) arraySet(object, IntNative(element), nv); else fire_dbgSetField(object, (uint32_t)field, nv);
        g_dbgNest--;
        if (g_handlers == &h) popHandler();
        if (g_unwind.active) {
            Obj* o = g_dbgSetExc.kind == K_Class ? asObj(g_dbgSetExc) : NULL;
            int32_t index = o ? excMessageIndex(o->cls) : -1;
            clearUnwind();
            if (o && index >= 0 && objFields(o)[index].kind == K_String) dbgPutS16(task->out, strOf(objFields(o)[index])->data, strOf(objFields(o)[index])->length, 4000);
            else dbgPutS(task->out, "the setter threw an exception");
            return;
        }
        if (element >= 0) nv = arrElemGet(arrOf(object), (FireLen)element);
        else if (slot != &g_dbgScratch) nv = *slot;
        else {
            /* (a packed field: its new value from its place) */
            const DbgClass* sc = dbgClassOf(asObj(object)->cls);
            nv = placeGet(asObj(object), &sc->places[field]);
        }
    }
    else {
        retain(nv);
        *slot = nv;
        release(old);
    }
    dbgPutValue(task->out, "", nv, task->ref);
    task->ok = 1;
}

/* ---- expressions: `evaluate`, the condition and the message of a breakpoint (docs/spec/NATIVE_DEBUG_PROTOCOL.md "Ausdrücke") ----
 * A small recursive-descent evaluator over the agent's view of the program (the frames, their levels, `this`, the globals, the static fields, the classes of
 * DbgClass): it parses and evaluates in one pass, without a tree and without tables. It never runs fire code, never allocates on the fire heap, never touches
 * a reference count and never raises a fire exception - an operation the runtime could only do with one of those (a call, a property with code, a string
 * concatenation, units that need a conversion function) is an error of the expression. Both agents (the runtime's and the VM's, which shows its frames to
 * the same code) evaluate the same way. The grammar:
 *   or := and {'||' and}   and := eq {'&&' eq}   eq := rel {('=='|'!=') rel}
 *   rel := add {('<'|'<='|'>'|'>=') add | 'is' 'alive' | 'is' 'of' Name{'.'Name}}
 *   add := mul {('+'|'-') mul}   mul := unary {('*'|'/'|'%') unary}   unary := ('-'|'!') unary | post
 *   post := primary {'.' Name | '[' or ']'}
 *   primary := int | float | string | 'true' | 'false' | 'undefined' | 'this' | Name | Class '.' Name | '(' or ')' */
static char* dbgStrDup(const char* s) {
    size_t n = strlen(s) + 1;
    char* d = (char*)malloc(n);
    if (d) memcpy(d, s, n);
    return d;
}
#define DBG_EV_STEPS 8
#define DBG_EV_NEST 6
/* Where a value lives (a ref of the protocol): the root (kind 0: none - a value the expression computed) and the steps (a field, an element). */
typedef struct DbgPath { char kind; uint8_t n; int32_t a, b, c, d; FireLen step[DBG_EV_STEPS]; } DbgPath;
/* A value of the expression: a Value of the program, or a string the expression wrote (v.kind K_String, v.p NULL, its text in `lit`). */
typedef struct DbgEv { Value v; const fire_char16* lit; FireLen nlit; DbgPath path; } DbgEv;
typedef struct DbgEval {
    const char* p;
    DbgThread* t;
    DbgFrame* f;       /* the frame (NULL: at the entry, none) */
    int frame;         /* its index (0: the innermost) */
    int skip;          /* the right side of && / || that is not needed: parsed, not evaluated */
    int nest;
    const char* minus; /* what stands right behind a unary `-` (dbgEvDigits: 2^63 is a number only there) */
    const char* error;
    char msg[256];     /* (room for "Class.field is not in the program ..." with the longest names - gcc -Wformat-truncation) */
    fire_char16 pool[512];   /* the strings the expression writes */
    uint32_t npool;
} DbgEval;

static void dbgEvFail(DbgEval* c, const char* fmt, const char* a, const char* b) {
    if (c->error) return;
    snprintf(c->msg, sizeof c->msg, fmt, a ? a : "", b ? b : "");
    c->error = c->msg;
}
static void dbgEvWs(DbgEval* c) { while (*c->p == ' ' || *c->p == '\t' || *c->p == '\r' || *c->p == '\n') c->p++; }
static bool dbgEvIdStart(char ch) { return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || ch == '_'; }
static bool dbgEvIdChar(char ch) { return dbgEvIdStart(ch) || (ch >= '0' && ch <= '9'); }
/* The operator `op` comes next (and not a longer one that starts with it: `<` is not `<=`, `=` is not `==`): taken. */
static bool dbgEvOp(DbgEval* c, const char* op) {
    size_t n = strlen(op);
    char next;
    dbgEvWs(c);
    if (strncmp(c->p, op, n) != 0) return false;
    next = c->p[n];
    if ((op[0] == '<' || op[0] == '>' || op[0] == '!' || op[0] == '=') && n == 1 && next == '=') return false;
    if ((op[0] == '+' || op[0] == '-' || op[0] == '*' || op[0] == '/' || op[0] == '%') && n == 1 && (next == '=' || next == op[0])) return false;
    if (op[0] == '=' && n == 2 && next == '>') return false;
    if ((op[0] == '&' || op[0] == '|') && n == 1) return false;
    c->p += n;
    return true;
}
/* The keyword `w` comes next (a whole word): taken. */
static bool dbgEvWord(DbgEval* c, const char* w) {
    size_t n = strlen(w);
    dbgEvWs(c);
    if (strncmp(c->p, w, n) != 0 || dbgEvIdChar(c->p[n])) return false;
    c->p += n;
    return true;
}
/* A name into `out` (false: none). */
static bool dbgEvName(DbgEval* c, char* out, size_t cap) {
    size_t n = 0;
    dbgEvWs(c);
    if (!dbgEvIdStart(*c->p)) return false;
    while (dbgEvIdChar(*c->p)) { if (n + 1 < cap) out[n++] = *c->p; c->p++; }
    out[n] = 0;
    return true;
}
/* What is not evaluated, said as such: a call, an assignment, ++/--, a lambda. */
static void dbgEvRefuse(DbgEval* c) {
    dbgEvWs(c);
    if (c->error) return;
    if (*c->p == '(') dbgEvFail(c, "calls are not evaluated", NULL, NULL);
    else if (strncmp(c->p, "++", 2) == 0 || strncmp(c->p, "--", 2) == 0) dbgEvFail(c, "++ and -- are not evaluated (evaluation never changes the program)", NULL, NULL);
    else if (strncmp(c->p, "=>", 2) == 0) dbgEvFail(c, "lambdas are not evaluated", NULL, NULL);
    else if ((*c->p == '=' && c->p[1] != '=') || ((*c->p == '+' || *c->p == '-' || *c->p == '*' || *c->p == '/' || *c->p == '%') && c->p[1] == '='))
        dbgEvFail(c, "assignments are not evaluated (evaluation never changes the program)", NULL, NULL);
}

static void dbgEvSet(DbgEv* e, Value v) { e->v = v; e->lit = NULL; e->nlit = 0; e->path.kind = 0; e->path.n = 0; }
static void dbgEvStep(DbgEv* e, FireLen k) {
    if (!e->path.kind) return;
    if (e->path.n == DBG_EV_STEPS) { e->path.kind = 0; return; }
    e->path.step[e->path.n++] = k;
}
static void dbgEvRef(const DbgEv* e, char* out, size_t cap) {
    const DbgPath* p = &e->path;
    int n = 0, i;
    out[0] = 0;
    switch (p->kind) {
        case 'l': n = snprintf(out, cap, "l:%d:%d:%d", (int)p->a, (int)p->b, (int)p->c); break;
        case 'F': n = snprintf(out, cap, "F:%d:%d:%d:%d", (int)p->a, (int)p->b, (int)p->c, (int)p->d); break;
        case 't': n = snprintf(out, cap, "t:%d", (int)p->a); break;
        case 'h': n = snprintf(out, cap, "h:%d:%d", (int)p->a, (int)p->b); break;
        case 'T': n = snprintf(out, cap, "T:%d:%d", (int)p->a, (int)p->b); break;
        case 'g': n = snprintf(out, cap, "g:%d", (int)p->a); break;
        case 'S': n = snprintf(out, cap, "S:%d", (int)p->a); break;
        default: return;
    }
    for (i = 0; i < p->n && n > 0 && (size_t)n < cap; i++) n += snprintf(out + n, cap - (size_t)n, "/%llu", (unsigned long long)p->step[i]);
    if (n <= 0 || (size_t)n >= cap) out[0] = 0;
}
static const char* dbgEvKind(const DbgEv* e) { return dbgKindName(e->v); }
/* The UTF-16 text of a string value (the program's or the expression's). */
static void dbgEvText(const DbgEv* e, const fire_char16** p, FireLen* n) {
    if (e->lit || !e->v.p) { *p = e->lit; *n = e->nlit; return; }
    *p = strOf(e->v)->data; *n = strOf(e->v)->length;
}

/* ---- the program's values by name ---- */
/* A class's chain contains `name` (the class itself or a base; a generic one also by its name without its type arguments). */
static bool dbgEvSameClass(const char* cls, const char* name) {
    size_t n = strlen(name), k = strlen(cls);
    if (strncmp(cls, name, n) == 0 && (cls[n] == 0 || cls[n] == '<' || cls[n] == '`')) return true;
    /* (a name without its namespace: the last part of the class's) */
    return k > n && cls[k - n - 1] == '.' && strcmp(cls + k - n, name) == 0;
}
static bool dbgEvIsA(Value v, const char* name) {
    Obj* o = objAt(v);
    const DbgClass* dc = dbgClassOf(o->cls);
    const char* const* isa;
    if (!dc) return dbgEvSameClass(className(o->cls), name);
    if (!dc->isa) return dbgEvSameClass(dc->name, name);
    for (isa = dc->isa; *isa; isa++) if (dbgEvSameClass(*isa, name)) return true;
    return false;
}
/* The field of an object by its name: its index (-1: none) and value. */
static int32_t dbgEvField(Value v, const char* name, Value* out) {
    Obj* o = objAt(v);
    const DbgClass* dc = dbgClassOf(o->cls);
    uint32_t i;
    if (!dc || !dc->fields) return -1;
    for (i = 0; i < dc->nfields; i++)
        if (dc->fields[i] && strcmp(dc->fields[i], name) == 0) {
            if (dc->places) { *out = placeGet(o, &dc->places[i]); return (int32_t)i; }
            if (i >= o->nfields) return -1;
            *out = objFields(o)[i];
            return (int32_t)i;
        }
    return -1;
}
/* A variable of the frame's levels, a field of its `this`, a variable of the thread's top level, a global. */
static bool dbgEvLookup(DbgEval* c, const char* name, DbgEv* out) {
    DbgFrame* f = c->f;
    int depth;
    int32_t i;
    for (depth = 0; f; depth++) {
        const DbgLevel* level = dbgLevel(f, depth);
        uint16_t k;
        if (!level) break;
        for (k = 0; k < level->count; k++)
            if (level->vars[k].name && strcmp(level->vars[k].name, name) == 0) {
                dbgEvSet(out, f->vars && level->vars[k].index != 0xFFFF ? *f->vars[level->vars[k].index] : Undef());
                if (c->frame == 0) { out->path.kind = 'l'; out->path.a = c->t->id; out->path.b = depth; out->path.c = k; }
                else { out->path.kind = 'F'; out->path.a = c->t->id; out->path.b = c->frame; out->path.c = depth; out->path.d = k; }
                return true;
            }
    }
    if (f && f->thisSlot && f->thisSlot->kind == K_Class && dbgAlive(*f->thisSlot)) {
        Value x;
        int32_t k = dbgEvField(*f->thisSlot, name, &x);
        if (k >= 0) {
            dbgEvSet(out, x);
            if (c->frame == 0) { out->path.kind = 't'; out->path.a = c->t->id; }
            else { out->path.kind = 'h'; out->path.a = c->t->id; out->path.b = c->frame; }
            dbgEvStep(out, (uint32_t)k);
            return true;
        }
    }
    {
        DbgFrame* bottom = NULL;
        const DbgLevel* level = dbgThreadGlobals(c->t, &bottom);
        uint16_t k;
        for (k = 0; level && k < level->count; k++)
            if (level->vars[k].name && strcmp(level->vars[k].name, name) == 0) {
                dbgEvSet(out, bottom->vars && level->vars[k].index != 0xFFFF ? *bottom->vars[level->vars[k].index] : Undef());
                out->path.kind = 'T'; out->path.a = c->t->id; out->path.b = k;
                return true;
            }
    }
    for (i = 0; i < g_dbgGlobalCount && i < g_dbgProg->nglobals; i++) {
        const DbgGlobal* g = &g_dbgProg->globals[i];
        if (g->name && strcmp(g->name, name) == 0) {
            dbgEvSet(out, g->slot ? *g->slot : Undef());
            if (g->slot) { out->path.kind = 'g'; out->path.a = i; }
            return true;
        }
    }
    return false;
}
/* The chain of the class named `cls` (its DbgClass: found among the classes of the program and its plugins), NULL when there is none. */
#ifdef FIRE_VM
static uint32_t vmDbgClassLimit(void);
#endif
static const DbgClass* dbgEvClassNamed(const char* cls) {
    uint32_t id, limit;
#ifdef FIRE_VM
    limit = vmDbgClassLimit();
#else
    limit = g_classDescCount;
#endif
#ifdef FIRE_MODULES
    {
        int i;
        for (i = 0; i < g_dbgPluginCount; i++) if (*g_dbgPlugins[i]->base + g_dbgPlugins[i]->nclasses > limit) limit = *g_dbgPlugins[i]->base + g_dbgPlugins[i]->nclasses;
    }
#endif
    for (id = 0; id < limit; id++) {
        const DbgClass* dc = dbgClassOf(id);
        if (dc && dc->name && dbgEvSameClass(dc->name, cls)) return dc;
    }
    return NULL;
}
static bool dbgEvStaticOf(const char* cls, const char* field, DbgEv* out);
/* A static field "Class.field" - declared by the class or by a base of it (`Derived.total` is the `total` of the base that declares it). */
static bool dbgEvStatic(const char* cls, const char* field, DbgEv* out) {
    const DbgClass* dc;
    const char* const* isa;
    if (dbgEvStaticOf(cls, field, out)) return true;
    dc = dbgEvClassNamed(cls);
    if (!dc || !dc->isa) return false;
    for (isa = dc->isa + 1; *isa; isa++) if (dbgEvStaticOf(*isa, field, out)) return true;
    return false;
}
static bool dbgEvStaticOf(const char* cls, const char* field, DbgEv* out) {
    int32_t i;
    size_t n = strlen(cls);
    for (i = 0; i < g_dbgProg->nstatics; i++) {
        const char* s = g_dbgProg->statics[i].name;
        if (s && strncmp(s, cls, n) == 0 && s[n] == '.' && strcmp(s + n + 1, field) == 0) {
            dbgEvSet(out, g_dbgProg->statics[i].slot ? *g_dbgProg->statics[i].slot : Undef());
            if (g_dbgProg->statics[i].slot) { out->path.kind = 'S'; out->path.a = i; }
            return true;
        }
    }
    return false;
}

/* ---- the operations ---- */
static bool dbgEvAliveOr(DbgEval* c, const DbgEv* e) {
    if ((e->v.kind == K_Class || e->v.kind == K_Array || e->v.kind == K_Buffer) && !dbgAlive(e->v)) { dbgEvFail(c, "the %s is destroyed", e->v.kind == K_Class ? "object" : dbgEvKind(e), NULL); return false; }
    return true;
}
static bool dbgEvBool(DbgEval* c, const DbgEv* e, bool* b) {
    if (c->skip) { *b = false; return true; }
    if (e->v.kind != K_Bool) { dbgEvFail(c, "a condition must be a bool, not %s", dbgEvKind(e), NULL); return false; }
    *b = e->v.i != 0;
    return true;
}
/* A unit the runtime converts only with a function of the program (dB, an offset unit): not evaluated here. */
static bool dbgEvPlainUnit(uint32_t u) { return g_ud[u].ulconv < 0 && g_ud[u].conv < 0 && g_ud[u].offset == 0; }
/* The unit with this symbol (`cm`) or name, -1: none. */
static int32_t dbgEvUnitNamed(const char* sym) {
    uint32_t i;
    for (i = 1; i < g_udCount; i++) if (g_ud[i].display && strcmp(g_ud[i].display, sym) == 0) return (int32_t)i;
    for (i = 1; i < g_udCount; i++) if (g_ud[i].name && strcmp(g_ud[i].name, sym) == 0) return (int32_t)i;
    return -1;
}
/* Two numbers whose units the runtime handles without code: the same, or compatible plain ones. */
static bool dbgEvUnitsOk(DbgEval* c, Value a, Value b) {
    if (a.unit == b.unit) return true;
    if (unitCompatible(a.unit, b.unit) && dbgEvPlainUnit(a.unit) && dbgEvPlainUnit(b.unit)) return true;
    dbgEvFail(c, "the units do not match", NULL, NULL);
    return false;
}
/* The text of a value for a concatenation: a string, a number with its unit, a bool, a char, undefined, an enum value (false: an object, an array, ... -
 * their ToString() is code). */
static bool dbgEvPiece(DbgEval* c, const DbgEv* e, const fire_char16** p, FireLen* n, Piece* piece) {
    Value v = e->v;
    if (v.kind == K_String) { dbgEvText(e, p, n); return true; }
    if (v.kind == K_Class || v.kind == K_Array || v.kind == K_Buffer || v.kind == K_Lambda || v.kind == K_PtrVar || v.kind == K_PtrByte || v.kind == K_PtrElem || v.kind == K_PtrField || v.kind == K_PtrObj) {
        dbgEvFail(c, "the text of %s is not evaluated (ToString() is code)", v.kind == K_Class ? "an object" : dbgEvKind(e), NULL);
        return false;
    }
    if (isNumeric(v) && v.unit && !dbgEvPlainUnit(v.unit)) { dbgEvFail(c, "units with a conversion function are not evaluated", NULL, NULL); return false; }
    pieceOf(v, piece, NULL);   /* (not an object: no fire code, no allocation) */
    *p = piece->p; *n = piece->n;
    return true;
}
/* `a + b` with a string on one side: the text of both, in the expression's own strings (the program's heap is not touched). */
static void dbgEvConcat(DbgEval* c, DbgEv* a, const DbgEv* b) {
    const fire_char16* p; const fire_char16* q;
    FireLen n, m, cap = sizeof c->pool / sizeof c->pool[0];
    fire_char16 left[256];
    Piece pa, pb;
    if (!dbgEvPiece(c, a, &p, &n, &pa) || !dbgEvPiece(c, b, &q, &m, &pb)) return;
    if (n > 256 || m > cap || c->npool + n + m + 1 > cap) { dbgEvFail(c, "the strings are too long", NULL, NULL); return; }
    memcpy(left, p, n * sizeof(fire_char16));   /* (the left side may be in the pool already: copied first) */
    memcpy(c->pool + c->npool, left, n * sizeof(fire_char16));
    memcpy(c->pool + c->npool + n, q, m * sizeof(fire_char16));
    dbgEvSet(a, Undef());
    a->v.kind = K_String; a->v.p = NULL;
    a->lit = c->pool + c->npool; a->nlit = n + m;
    c->npool += (uint32_t)(n + m);
}
static void dbgEvArith(DbgEval* c, char op, DbgEv* a, const DbgEv* b) {
    Value x = a->v, y = b->v, r;
    if (c->skip || c->error) return;
    if (op == '+' && (x.kind == K_String || y.kind == K_String)) { dbgEvConcat(c, a, b); return; }
    if (x.kind == K_String || y.kind == K_String) { dbgEvFail(c, "'%s' on a string", op == '-' ? "-" : op == '*' ? "*" : op == '/' ? "/" : "%", NULL); return; }
    charOperands(&x, &y);   /* (a char is its code, as in the program) */
    if (!isNumeric(x) || !isNumeric(y)) {
        char o[2];
        o[0] = op; o[1] = 0;
        dbgEvFail(c, "'%s' needs numbers, not %s", o, !isNumeric(x) ? dbgEvKind(a) : dbgEvKind(b));
        return;
    }
    if ((op == '/' || op == '%') && y.kind == K_Int && y.i == 0) { dbgEvFail(c, "division by zero", NULL, NULL); return; }
    if (op == '+' || op == '-' || op == '%') {
        if (op == '%' && x.unit != y.unit) { dbgEvFail(c, "the units do not match", NULL, NULL); return; }
        if (!dbgEvUnitsOk(c, x, y)) return;
        r = op == '+' ? add(x, y) : op == '-' ? sub(x, y) : modulo(x, y);
    } else {
        /* (a unit times or by a plain number keeps it; two units or a number by a unit would make a new unit: not here) */
        uint32_t u = x.unit ? x.unit : y.unit;
        if ((x.unit && y.unit) || (op == '/' && y.unit) || (u && !dbgEvPlainUnit(u))) { dbgEvFail(c, "units are not multiplied or divided here", NULL, NULL); return; }
        x.unit = 0; y.unit = 0;
        r = op == '*' ? mul(x, y) : divide(x, y);
        if (r.kind == K_Int || r.kind == K_Float) r.unit = u;
    }
    dbgEvSet(a, r);
}
/* `a < b` ...: -1, 0, 1 (2: an error). */
static int dbgEvCompare(DbgEval* c, const DbgEv* a, const DbgEv* b) {
    if (a->v.kind == K_String && b->v.kind == K_String) {
        const fire_char16* p; const fire_char16* q; FireLen n, m, i;
        dbgEvText(a, &p, &n); dbgEvText(b, &q, &m);
        for (i = 0; i < n && i < m; i++) if (p[i] != q[i]) return p[i] < q[i] ? -1 : 1;
        return n < m ? -1 : n > m ? 1 : 0;
    }
    if (a->v.kind == K_Char && b->v.kind == K_Char) return a->v.i < b->v.i ? -1 : a->v.i > b->v.i ? 1 : 0;
    if (isNumeric(a->v) && isNumeric(b->v)) {
        if (!dbgEvUnitsOk(c, a->v, b->v)) return 2;
        return compare(a->v, b->v);
    }
    {
        Value x = a->v, y = b->v;
        if (charOperands(&x, &y) && isNumeric(x) && isNumeric(y)) return compare(x, y);   /* (a char and a number: its code) */
    }
    dbgEvFail(c, "%s and %s cannot be compared", dbgEvKind(a), dbgEvKind(b));
    return 2;
}
static bool dbgEvEquals(DbgEval* c, const DbgEv* a, const DbgEv* b) {
    if (a->v.kind == K_String && b->v.kind == K_String && (a->lit || b->lit)) return dbgEvCompare(c, a, b) == 0;
    if (isNumeric(a->v) && isNumeric(b->v)) {
        if (a->v.unit != b->v.unit && unitCompatible(a->v.unit, b->v.unit) && !unitEq(a->v.unit, b->v.unit) && (!dbgEvPlainUnit(a->v.unit) || !dbgEvPlainUnit(b->v.unit))) {
            dbgEvFail(c, "the units do not match", NULL, NULL);
            return false;
        }
        return opEq(a->v, b->v);
    }
    if (a->v.kind == K_Word || b->v.kind == K_Word || (a->v.kind == K_Char) != (b->v.kind == K_Char)) return opEq(a->v, b->v);   /* (a char and a number: its code) */
    return eq(a->v, b->v);   /* (objects, arrays, buffers: by reference) */
}

/* ---- the grammar ---- */
static void dbgEvOr(DbgEval* c, DbgEv* out);
/* The digits of an int literal: an error where they need more than 64 bits (2^63 itself only behind a minus). */
static int64_t dbgEvDigits(DbgEval* c, const char* p, unsigned base, char** end) {
    uint64_t n = 0, most = base == 16 ? UINT64_MAX : (uint64_t)INT64_MAX + (c->minus == p ? 1 : 0);
    bool over = false;
    for (;; p++) {
        unsigned d = *p >= '0' && *p <= '9' ? (unsigned)(*p - '0') : base == 16 && *p >= 'a' && *p <= 'f' ? (unsigned)(*p - 'a') + 10 : base == 16 && *p >= 'A' && *p <= 'F' ? (unsigned)(*p - 'A') + 10 : 99;
        if (d >= base) break;
        if (n > (most - d) / base) over = true;
        n = n * base + d;
    }
    *end = (char*)p;
    if (over) dbgEvFail(c, "the number needs more than 64 bits", NULL, NULL);
    return (int64_t)n;
}
/* A number or a string literal. */
static bool dbgEvLiteral(DbgEval* c, DbgEv* out) {
    const char* p = c->p;
    if ((*p >= '0' && *p <= '9') || (*p == '.' && p[1] >= '0' && p[1] <= '9')) {
        char* end;
        bool real = false;
        const char* q = p;
        if (p[0] == '0' && (p[1] == 'x' || p[1] == 'X')) {
            dbgEvSet(out, IntNativeU(dbgEvDigits(c, p + 2, 16, &end), 0));   /* (whole, also where the int of the program is narrower - as in the program: SPEC 8.2.2) */
        } else {
            while ((*q >= '0' && *q <= '9') || *q == '.' || *q == 'e' || *q == 'E' || ((*q == '+' || *q == '-') && (q[-1] == 'e' || q[-1] == 'E'))) { if (*q == '.' || *q == 'e' || *q == 'E') real = true; q++; }
            if (real) { double d = strtod(p, &end); dbgEvSet(out, Float((Real)d)); }
            else dbgEvSet(out, IntNativeU(dbgEvDigits(c, p, 10, &end), 0));
        }
        c->p = end;
        if (dbgEvIdStart(*c->p)) {
            /* a number with a unit (`5cm`): a unit of the program by its symbol; one with a conversion function (dB, an offset) is not evaluated */
            char sym[32];
            int32_t u;
            dbgEvName(c, sym, sizeof sym);
            u = dbgEvUnitNamed(sym);
            if (u < 0) dbgEvFail(c, "unknown unit '%s'", sym, NULL);
            else if (!dbgEvPlainUnit((uint32_t)u)) dbgEvFail(c, "units with a conversion function are not evaluated", NULL, NULL);
            else out->v.unit = (uint32_t)u;
        }
        return true;
    }
    if (*p == '"') {
        char utf8[256];
        size_t n = 0;
        FireLen count;
        p++;
        while (*p && *p != '"') {
            char ch = *p++;
            if (ch == '\\' && *p) { ch = *p++; ch = ch == 'n' ? '\n' : ch == 't' ? '\t' : ch == 'r' ? '\r' : ch == '0' ? 0 : ch; }
            if (n + 1 < sizeof utf8) utf8[n++] = ch;
        }
        if (*p != '"') { dbgEvFail(c, "the string has no end", NULL, NULL); return true; }
        c->p = p + 1;
        utf8[n] = 0;
        if (c->npool + n + 2 > sizeof c->pool / sizeof c->pool[0]) { dbgEvFail(c, "the strings are too long", NULL, NULL); return true; }
        count = utf8ToUtf16(utf8, c->pool + c->npool, (uint32_t)(sizeof c->pool / sizeof c->pool[0] - c->npool));
        dbgEvSet(out, Undef());
        out->v.kind = K_String; out->v.p = NULL;
        out->lit = c->pool + c->npool; out->nlit = count;
        c->npool += (uint32_t)count;
        return true;
    }
    return false;
}
/* Did stripping leave out the static field `cls.field` (field NULL: the class `cls`)? A field of a class that is left out is too. */
static bool dbgEvStripped(const char* cls, const char* field) {
    int32_t i;
    size_t n = strlen(cls);
    for (i = 0; i < g_dbgProg->nstripped; i++) {
        const char* s = g_dbgProg->stripped[i];
        if (s && strncmp(s, cls, n) == 0 && (s[n] == 0 || (field && s[n] == '.' && strcmp(s + n + 1, field) == 0))) return true;
    }
    return false;
}
/* `name` is no variable: Class.field, a static field (by the class that declares it). */
static void dbgEvQualified(DbgEval* c, const char* name, DbgEv* out) {
    const char* back = c->p;
    char field[64];
    if (dbgEvOp(c, ".") && dbgEvName(c, field, sizeof field)) {
        dbgEvRefuse(c);
        if (c->error) return;
        if (dbgEvStatic(name, field, out)) return;
        if (dbgEvStripped(name, field)) { char member[140]; snprintf(member, sizeof member, "%s.%s", name, field); dbgEvFail(c, "%s is not in the program (stripped) - build with --keep-all", member, NULL); return; }
        dbgEvFail(c, "unknown name '%s.%s'", name, field);
        return;
    }
    c->p = back;
    dbgEvFail(c, "unknown name '%s'", name, NULL);
}
static void dbgEvPrimary(DbgEval* c, DbgEv* out) {
    char name[64];
    dbgEvSet(out, Undef());
    dbgEvWs(c);
    if (c->error) return;
    if (*c->p == '(') {
        c->p++;
        if (++c->nest > DBG_EV_NEST) { dbgEvFail(c, "the expression is nested too deeply", NULL, NULL); return; }
        dbgEvOr(c, out);
        c->nest--;
        if (!dbgEvOp(c, ")")) dbgEvFail(c, "')' expected", NULL, NULL);
        return;
    }
    if (dbgEvLiteral(c, out)) return;
    if (!dbgEvName(c, name, sizeof name)) {
        if (*c->p) { char at[2]; at[0] = *c->p; at[1] = 0; dbgEvFail(c, "unexpected '%s'", at, NULL); }
        else dbgEvFail(c, "an expression is missing", NULL, NULL);
        return;
    }
    if (strcmp(name, "true") == 0 || strcmp(name, "True") == 0) { dbgEvSet(out, Bool(true)); return; }
    if (strcmp(name, "false") == 0 || strcmp(name, "False") == 0) { dbgEvSet(out, Bool(false)); return; }
    if (strcmp(name, "undefined") == 0) return;
    if (strcmp(name, "new") == 0) { dbgEvFail(c, "new is not evaluated (evaluation never changes the program)", NULL, NULL); return; }
    if (strcmp(name, "func") == 0) { dbgEvFail(c, "lambdas are not evaluated", NULL, NULL); return; }
    if (c->skip) {
        /* (not needed: a qualified name is read as one) */
        while (dbgEvOp(c, ".")) if (!dbgEvName(c, name, sizeof name)) break;
        dbgEvRefuse(c);
        return;
    }
    if (strcmp(name, "this") == 0) {
        if (!c->f || !c->f->thisSlot || c->f->thisSlot->kind == K_Undefined) { dbgEvFail(c, "there is no this here", NULL, NULL); return; }
        dbgEvSet(out, *c->f->thisSlot);
        if (c->frame == 0) { out->path.kind = 't'; out->path.a = c->t->id; }
        else { out->path.kind = 'h'; out->path.a = c->t->id; out->path.b = c->frame; }
        return;
    }
    dbgEvRefuse(c);
    if (c->error) return;
    if (dbgEvLookup(c, name, out)) return;
    dbgEvQualified(c, name, out);
}
/* `.name` of a value. */
static void dbgEvMember(DbgEval* c, DbgEv* e, const char* name) {
    Value v = e->v, x;
    int32_t k;
    if (c->skip || c->error) return;
    if (!dbgEvAliveOr(c, e)) return;
    if (v.kind == K_Class) {
        k = dbgEvField(v, name, &x);
        if (k >= 0) { DbgPath p = e->path; dbgEvSet(e, x); e->path = p; dbgEvStep(e, (FireLen)k); return; }
        if (strcmp(name, "Count") == 0 && (dbgEvIsA(v, "List") || dbgEvIsA(v, "__HashTable"))) {
            /* (List, Dictionary, HashSet: their Count is their field `count`) */
            k = dbgEvField(v, "count", &x);
            if (k >= 0) { dbgEvSet(e, x); return; }
        }
        dbgEvFail(c, "%s has no field '%s' (properties and methods are not evaluated)", className(objAt(v)->cls), name);
        return;
    }
    if (strcmp(name, "Length") == 0 || strcmp(name, "length") == 0 || strcmp(name, "Count") == 0) {
        if (v.kind == K_Array) { dbgEvSet(e, LenV(arrOf(v)->length)); return; }
        if (v.kind == K_Buffer) { dbgEvSet(e, LenV(bufOf(v)->length)); return; }
        if (v.kind == K_String) { const fire_char16* p; FireLen n; dbgEvText(e, &p, &n); dbgEvSet(e, LenV(n)); return; }
    }
    dbgEvFail(c, "'.%s' of %s", name, dbgEvKind(e));
}
/* `[index]` of a value: an array, a string, a buffer, a List (its elements), a Dictionary (its key). */
static void dbgEvIndex(DbgEval* c, DbgEv* e, const DbgEv* index) {
    Value v = e->v, i = index->v;
    char text[64];
    if (c->skip || c->error) return;
    if (!dbgEvAliveOr(c, e)) return;
    if (v.kind == K_Class && dbgEvIsA(v, "__HashTable")) {
        Value keys, vals, live, used;
        int32_t kk = dbgEvField(v, "keys", &keys), kv = dbgEvField(v, "vals", &vals), kl = dbgEvField(v, "live", &live);
        int64_t n, k;
        if (kk < 0 || kv < 0 || kl < 0 || dbgEvField(v, "used", &used) < 0 || keys.kind != K_Array || vals.kind != K_Array || live.kind != K_Array || used.kind != K_Int) { dbgEvFail(c, "the table cannot be read", NULL, NULL); return; }
        n = used.i;
        for (k = 0; k < n && k < (int64_t)arrOf(keys)->length && k < (int64_t)arrOf(vals)->length && k < (int64_t)arrOf(live)->length; k++) {
            DbgEv key;
            Value l = arrElemGet(arrOf(live), (FireLen)k);
            if (l.kind != K_Bool || !l.i) continue;
            dbgEvSet(&key, arrElemGet(arrOf(keys), (FireLen)k));
            if (key.v.kind == index->v.kind && dbgEvEquals(c, &key, index)) {
                DbgPath p = e->path;
                dbgEvSet(e, arrElemGet(arrOf(vals), (FireLen)k));
                e->path = p;
                dbgEvStep(e, (uint32_t)kv);
                dbgEvStep(e, (FireLen)k);
                return;
            }
            if (c->error) return;
        }
        dbgEvFail(c, "the key is not in the dictionary", NULL, NULL);
        return;
    }
    if (i.kind != K_Int) { dbgEvFail(c, "an index must be an int, not %s", dbgEvKind(index), NULL); return; }
    if (v.kind == K_Class && dbgEvIsA(v, "List")) {
        Value items, count;
        int32_t ki = dbgEvField(v, "items", &items);
        if (ki < 0 || dbgEvField(v, "count", &count) < 0 || items.kind != K_Array || count.kind != K_Int) { dbgEvFail(c, "the list cannot be read", NULL, NULL); return; }
        if (i.i < 0 || i.i >= count.i || i.i >= (int64_t)arrOf(items)->length) { snprintf(text, sizeof text, "%lld out of range (Count %lld)", (long long)i.i, (long long)count.i); dbgEvFail(c, "index %s", text, NULL); return; }
        {
            DbgPath p = e->path;
            dbgEvSet(e, arrElemGet(arrOf(items), (FireLen)i.i));
            e->path = p;
            dbgEvStep(e, (uint32_t)ki);
            dbgEvStep(e, (FireLen)i.i);
        }
        return;
    }
    if (v.kind == K_Array) {
        Arr* a = arrOf(v);
        if (i.i < 0 || i.i >= (int64_t)a->length) { snprintf(text, sizeof text, "%lld out of range (length %llu)", (long long)i.i, (unsigned long long)a->length); dbgEvFail(c, "index %s", text, NULL); return; }
        { DbgPath p = e->path; dbgEvSet(e, arrElemGet(a, (FireLen)i.i)); e->path = p; dbgEvStep(e, (FireLen)i.i); }
        return;
    }
    if (v.kind == K_String) {
        const fire_char16* p; FireLen n;
        dbgEvText(e, &p, &n);
        if (i.i < 0 || i.i >= (int64_t)n) { snprintf(text, sizeof text, "%lld out of range (length %llu)", (long long)i.i, (unsigned long long)n); dbgEvFail(c, "index %s", text, NULL); return; }
        dbgEvSet(e, Char(p[i.i]));
        return;
    }
    if (v.kind == K_Buffer) {
        Buf* b = bufOf(v);
        if (i.i < 0 || i.i >= (int64_t)b->length) { snprintf(text, sizeof text, "%lld out of range (length %llu)", (long long)i.i, (unsigned long long)b->length); dbgEvFail(c, "index %s", text, NULL); return; }
        dbgEvSet(e, !bufIsBytes(b) ? WordV(bufWordGet(b, (FireLen)i.i)) : Int(FIRE_BUF_LD(&b->data[i.i])));
        return;
    }
    dbgEvFail(c, "%s cannot be indexed here (an indexer is code)", v.kind == K_Class ? className(objAt(v)->cls) : dbgEvKind(e), NULL);
}
static void dbgEvPostfix(DbgEval* c, DbgEv* out) {
    dbgEvPrimary(c, out);
    while (!c->error) {
        dbgEvWs(c);
        if (*c->p == '.' && !(c->p[1] >= '0' && c->p[1] <= '9')) {
            char name[64];
            c->p++;
            if (!dbgEvName(c, name, sizeof name)) { dbgEvFail(c, "a name is missing after '.'", NULL, NULL); return; }
            dbgEvRefuse(c);
            dbgEvMember(c, out, name);
        } else if (*c->p == '[') {
            DbgEv index;
            c->p++;
            if (++c->nest > DBG_EV_NEST) { dbgEvFail(c, "the expression is nested too deeply", NULL, NULL); return; }
            dbgEvOr(c, &index);
            c->nest--;
            if (!dbgEvOp(c, "]")) { dbgEvFail(c, "']' expected", NULL, NULL); return; }
            dbgEvIndex(c, out, &index);
        } else {
            dbgEvRefuse(c);
            return;
        }
    }
}
static void dbgEvUnary(DbgEval* c, DbgEv* out) {
    dbgEvWs(c);
    if (c->error) { dbgEvSet(out, Undef()); return; }
    if ((*c->p == '-' && c->p[1] != '-') || (*c->p == '!' && c->p[1] != '=')) {
        char op = *c->p++;
        if (++c->nest > DBG_EV_NEST) { dbgEvFail(c, "the expression is nested too deeply", NULL, NULL); dbgEvSet(out, Undef()); return; }
        dbgEvWs(c);
        if (op == '-') c->minus = c->p;
        dbgEvUnary(c, out);
        c->nest--;
        if (c->skip || c->error) return;
        if (op == '-') {
            if (!isNumeric(out->v) && out->v.kind != K_Char) { dbgEvFail(c, "'-' needs a number, not %s", dbgEvKind(out), NULL); return; }
            dbgEvSet(out, negate(out->v));   /* (a char: its code, negated - an int) */
        } else {
            bool b;
            if (out->v.kind == K_Undefined) return;   /* (!undefined is undefined) */
            if (!dbgEvBool(c, out, &b)) return;
            dbgEvSet(out, Bool(!b));
        }
        return;
    }
    if (*c->p == '+' && c->p[1] == '+') { dbgEvRefuse(c); dbgEvSet(out, Undef()); return; }
    if (*c->p == '-' && c->p[1] == '-') { dbgEvRefuse(c); dbgEvSet(out, Undef()); return; }
    dbgEvPostfix(c, out);
}
static void dbgEvMul(DbgEval* c, DbgEv* out) {
    dbgEvUnary(c, out);
    for (;;) {
        DbgEv b;
        char op = dbgEvOp(c, "*") ? '*' : dbgEvOp(c, "/") ? '/' : dbgEvOp(c, "%") ? '%' : 0;
        if (!op || c->error) { dbgEvRefuse(c); return; }
        dbgEvUnary(c, &b);
        dbgEvArith(c, op, out, &b);
    }
}
static void dbgEvAdd(DbgEval* c, DbgEv* out) {
    dbgEvMul(c, out);
    for (;;) {
        DbgEv b;
        char op = dbgEvOp(c, "+") ? '+' : dbgEvOp(c, "-") ? '-' : 0;
        if (!op || c->error) { dbgEvRefuse(c); return; }
        dbgEvMul(c, &b);
        dbgEvArith(c, op, out, &b);
    }
}
/* `x is alive`, `x is of Type` (after `is`): false on an error. */
static bool dbgEvIs(DbgEval* c, DbgEv* out) {
    char name[128], part[64];
    size_t n;
    Value v = out->v;
    bool r;
    if (dbgEvWord(c, "alive")) {
        if (!c->skip) dbgEvSet(out, Bool(v.kind == K_Undefined ? false : (v.kind == K_Class || v.kind == K_Array || v.kind == K_Buffer) ? dbgAlive(v) : true));
        return true;
    }
    if (dbgEvWord(c, "in")) {
        /* `x is in unit`: the unit of x is compatible (unitless: unit 0) */
        char sym[32];
        int32_t u;
        if (!dbgEvName(c, sym, sizeof sym)) { dbgEvFail(c, "a unit is missing after 'is in'", NULL, NULL); return false; }
        if (c->skip) return true;
        u = dbgEvUnitNamed(sym);
        if (u < 0) { dbgEvFail(c, "unknown unit '%s'", sym, NULL); return false; }
        dbgEvSet(out, Bool(unitCompatible(isNumeric(v) ? v.unit : 0, (uint32_t)u)));
        return true;
    }
    if (dbgEvWord(c, "from") || dbgEvWord(c, "under")) {
        /* `x is from owner` / `x is under owner`: the ownership chain as it is (nothing is changed) */
        bool transitive = c->p[-1] == 'r' && c->p[-2] == 'e';
        DbgEv owner;
        dbgEvAdd(c, &owner);
        if (c->skip || c->error) return !c->error;
        if (owner.v.kind != K_Class) { dbgEvFail(c, "'is from' needs an object as the owner, not %s", dbgEvKind(&owner), NULL); return false; }
        dbgEvSet(out, Bool(isFrom(v, owner.v, transitive)));
        return true;
    }
    if (!dbgEvWord(c, "of")) { dbgEvFail(c, "only 'is of', 'is in', 'is from', 'is under' and 'is alive' are evaluated", NULL, NULL); return false; }
    if (!dbgEvName(c, name, sizeof name)) { dbgEvFail(c, "a type is missing after 'is of'", NULL, NULL); return false; }
    for (n = strlen(name); dbgEvOp(c, ".") && dbgEvName(c, part, sizeof part); n = strlen(name)) snprintf(name + n, sizeof name - n, ".%s", part);
    if (c->skip) return true;
    if (strcmp(name, "int") == 0) r = v.kind == K_Int;
    else if (strcmp(name, "float") == 0) r = v.kind == K_Float;
    else if (strcmp(name, "bool") == 0) r = v.kind == K_Bool;
    else if (strcmp(name, "string") == 0) r = v.kind == K_String;
    else if (strcmp(name, "char") == 0) r = v.kind == K_Char;
    else if (strcmp(name, "class") == 0) r = v.kind == K_Class || v.kind == K_Array || v.kind == K_Buffer;   /* (as `is of class`: DECISIONS Nachtrag 21.12.2026) */
    else if (v.kind != K_Class) r = (v.kind == K_Array || v.kind == K_Buffer || v.kind == K_String) && fireIsEnumViewName(name);   /* (IEnumerable, IReadOnlyList) */
    else if (!dbgAlive(v)) { dbgEvFail(c, "the object is destroyed", NULL, NULL); return false; }
    else r = dbgEvIsA(v, name);
    dbgEvSet(out, Bool(r));
    return true;
}
static void dbgEvRel(DbgEval* c, DbgEv* out) {
    dbgEvAdd(c, out);
    for (;;) {
        DbgEv b;
        int op = dbgEvOp(c, "<=") ? 1 : dbgEvOp(c, ">=") ? 2 : dbgEvOp(c, "<") ? 3 : dbgEvOp(c, ">") ? 4 : 0;
        if (c->error) return;
        if (!op && dbgEvWord(c, "is")) {
            if (!dbgEvIs(c, out)) return;
            continue;
        }
        if (!op) return;
        dbgEvAdd(c, &b);
        if (c->skip || c->error) continue;
        {
            int r = dbgEvCompare(c, out, &b);
            if (r == 2) return;
            dbgEvSet(out, Bool(op == 1 ? r <= 0 : op == 2 ? r >= 0 : op == 3 ? r < 0 : r > 0));
        }
    }
}
static void dbgEvEq(DbgEval* c, DbgEv* out) {
    dbgEvRel(c, out);
    for (;;) {
        DbgEv b;
        int op = dbgEvOp(c, "==") ? 1 : dbgEvOp(c, "!=") ? 2 : 0;
        if (!op || c->error) { dbgEvRefuse(c); return; }
        dbgEvRel(c, &b);
        if (c->skip || c->error) continue;
        {
            bool same;
            /* (two kinds that are never equal - a number and a string ...: undefined, as in the program; SPEC 5.4.3) */
            if (fire_neverEqual(out->v, b.v)) { dbgEvSet(out, Undef()); continue; }
            same = dbgEvEquals(c, out, &b);
            if (c->error) return;
            dbgEvSet(out, Bool(op == 1 ? same : !same));
        }
    }
}
static void dbgEvAnd(DbgEval* c, DbgEv* out) {
    dbgEvEq(c, out);
    while (!c->error && dbgEvOp(c, "&&")) {
        DbgEv b;
        bool x, y, undef = !c->skip && out->v.kind == K_Undefined;   /* (undefined && x: x false -> false, otherwise undefined - three-valued, as the VM) */
        if (undef) x = true;
        else if (!dbgEvBool(c, out, &x)) return;
        if (!x) c->skip++;
        dbgEvEq(c, &b);
        if (!x) { c->skip--; if (!c->skip) dbgEvSet(out, Bool(false)); continue; }
        if (!c->skip && b.v.kind == K_Undefined) { dbgEvSet(out, Undef()); continue; }
        if (!dbgEvBool(c, &b, &y)) return;
        if (!c->skip) dbgEvSet(out, undef && y ? Undef() : Bool(y));
    }
}
static void dbgEvOr(DbgEval* c, DbgEv* out) {
    dbgEvAnd(c, out);
    while (!c->error && dbgEvOp(c, "||")) {
        DbgEv b;
        bool x, y, undef = !c->skip && out->v.kind == K_Undefined;   /* (undefined || x: x true -> true, otherwise undefined - three-valued, as the VM) */
        if (undef) x = false;
        else if (!dbgEvBool(c, out, &x)) return;
        if (x) c->skip++;
        dbgEvAnd(c, &b);
        if (x) { c->skip--; if (!c->skip) dbgEvSet(out, Bool(true)); continue; }
        if (!c->skip && b.v.kind == K_Undefined) { dbgEvSet(out, Undef()); continue; }
        if (!dbgEvBool(c, &b, &y)) return;
        if (!c->skip) dbgEvSet(out, undef && !y ? Undef() : Bool(y));
    }
}
/* Evaluates `text` in frame `frame` of the thread `t` (stopped, or at a breakpoint it checks): false with `c->error`. */
static bool dbgEvaluate(DbgEval* c, DbgThread* t, int frame, const char* text, DbgEv* out) {
    DbgFrame* f = t->atEntry ? NULL : *t->topp;
    int k = frame;
    memset(c, 0, sizeof *c);
    c->p = text;
    c->t = t;
    while (f && k-- > 0) f = f->prev;
    if (frame > 0 && (!f || k >= 0)) { dbgEvFail(c, "no such frame", NULL, NULL); dbgEvSet(out, Undef()); return false; }
    c->f = f;
    c->frame = frame;
    dbgEvOr(c, out);
    if (!c->error) {
        dbgEvWs(c);
        dbgEvRefuse(c);
        if (!c->error && *c->p) { char at[2]; at[0] = *c->p; at[1] = 0; dbgEvFail(c, "unexpected '%s'", at, NULL); }
    }
    return c->error == NULL;
}
/* The value as the protocol has it (V), named by the expression. */
static void dbgEvPut(DbgBuf* b, const char* name, const DbgEv* e) {
    char ref[200];
    if (e->v.kind == K_String && !e->v.p) {
        dbgPut(b, "{\"name\":"); dbgPutS(b, name);
        dbgPut(b, ",\"kind\":\"string\",\"display\":");
        dbgPutS16(b, e->lit, e->nlit, 4000);
        dbgPut(b, "}");
        return;
    }
    dbgEvRef(e, ref, sizeof ref);
    dbgPutValue(b, name, e->v, ref);
}
/* The text of a value in a logged message (a string without quotes; an object its class). */
static void dbgEvPutText(DbgBuf* b, const DbgEv* e) {
    const fire_char16* p = NULL;
    FireLen n = 0;
    Piece piece;
    char t[48];
    if (e->v.kind == K_String) dbgEvText(e, &p, &n);
    else if (e->v.kind == K_Class || e->v.kind == K_Array || e->v.kind == K_Buffer) {
        const char* s = !dbgAlive(e->v) ? "<destroyed>" : e->v.kind == K_Class ? className(objAt(e->v)->cls) : t;
        if (e->v.kind == K_Array) snprintf(t, sizeof t, "Array[%llu]", (unsigned long long)arrOf(e->v)->length);
        else if (e->v.kind == K_Buffer) snprintf(t, sizeof t, "Buffer[%llu]", (unsigned long long)bufOf(e->v)->length);
        dbgPutEsc(b, s);
        return;
    } else { pieceOf(e->v, &piece, NULL); p = piece.p; n = piece.n; }
    dbgPutEsc16(b, p, n);
}

/* A breakpoint with a condition, a hit count or a message (fire_dbgLineAt, vmDbgStep - on the thread itself, its frames are the agent's): 1 = it stops. A condition
 * that fails to evaluate stops with the reason (conditionError); a tracepoint sends `log` and goes on. */
static int dbgBreakpointHit(DbgThread* t, DbgBp* bp) {
    DbgEval* c;
    DbgEv e;
    int stop = 1;
    int64_t hits;
    if (!bp->cond && !bp->log && bp->hitOp == DBG_HIT_NONE) return 1;
    c = (DbgEval*)malloc(sizeof(DbgEval));
    if (!c) return 1;
    t->condError[0] = 0;
    if (bp->cond) {
        bool b;
        if (!dbgEvaluate(c, t, 0, bp->cond, &e)) {
            snprintf(t->condError, sizeof t->condError, "%s", c->error);
            free(c);
            return 1;
        }
        if (e.v.kind == K_Undefined) { free(c); return 0; }   /* (undefined is not true: as `if`, no stop) */
        if (e.v.kind != K_Bool) {
            snprintf(t->condError, sizeof t->condError, "the condition is %s, not a bool", dbgEvKind(&e));
            free(c);
            return 1;
        }
        b = e.v.i != 0;
        if (!b) { free(c); return 0; }
    }
    dbgLock(&g_dbgM);
    hits = ++bp->hits;
    dbgUnlock(&g_dbgM);
    if (bp->hitOp == DBG_HIT_EQ) stop = hits == bp->hitN;
    else if (bp->hitOp == DBG_HIT_GE) stop = hits >= bp->hitN;
    else if (bp->hitOp == DBG_HIT_MOD) stop = bp->hitN > 0 && hits % bp->hitN == 0;
    if (stop && bp->log) {
        /* a tracepoint: the message with its {expr} (an expression that fails: <error: why>), to the debugger's output; the thread goes on */
        DbgBuf b = {NULL, 0, 0};
        const char* s = bp->log;
        int32_t src, line; uint32_t depth;
        dbgPosition(t, &src, &line, &depth);
        dbgPut(&b, "{\"event\":\"log\",\"thread\":"); dbgPutI(&b, t->id);
        dbgPut(&b, ",\"source\":"); dbgPutI(&b, src);
        dbgPut(&b, ",\"line\":"); dbgPutI(&b, line);
        dbgPut(&b, ",\"text\":\"");
        while (*s) {
            const char* close;
            if ((s[0] == '{' && s[1] == '{') || (s[0] == '}' && s[1] == '}')) { char one[2]; one[0] = s[0]; one[1] = 0; dbgPutEsc(&b, one); s += 2; continue; }
            if (*s != '{' || !(close = strchr(s + 1, '}'))) { char one[2]; one[0] = *s; one[1] = 0; dbgPutEsc(&b, one); s++; continue; }
            {
                char expr[512];
                size_t n = (size_t)(close - s - 1);
                if (n >= sizeof expr) n = sizeof expr - 1;
                memcpy(expr, s + 1, n);
                expr[n] = 0;
                if (dbgEvaluate(c, t, 0, expr, &e)) dbgEvPutText(&b, &e);
                else { dbgPutEsc(&b, "<error: "); dbgPutEsc(&b, c->error); dbgPutEsc(&b, ">"); }
                s = close + 1;
            }
        }
        dbgPut(&b, "\"}");
        dbgLock(&g_dbgM);
        if (g_dbgArmed) dbgSendLine(&b);
        dbgUnlock(&g_dbgM);
        free(b.p);
        stop = 0;
    }
    free(c);
    return stop;
}

/* ---- commands ---- */
static void dbgReplyHead(DbgBuf* b, long long id, int ok) {
    dbgPut(b, "{\"re\":"); dbgPutI(b, id);
    dbgPut(b, ok ? ",\"ok\":true" : ",\"ok\":false");
}
static void dbgReplyError(long long id, const char* error) {
    DbgBuf b = {NULL, 0, 0};
    dbgReplyHead(&b, id, 0);
    dbgPut(&b, ",\"error\":"); dbgPutS(&b, error);
    dbgPut(&b, "}");
    dbgSendLine(&b);
    free(b.p);
}

/* Lets a stopped thread go on in a mode (with the lock held). */
static void dbgGo(DbgThread* t, int mode) {
    int32_t src, line; uint32_t depth;
    dbgPosition(t, &src, &line, &depth);
    t->mode = mode;
    t->startLine = line; t->startDepth = depth;
    t->lastSrc = src; t->lastLine = line; t->lastDepth = depth; t->fresh = 0;
    t->atEntry = 0;
    t->state = DBG_RUNNING;
}

static void dbgWriteFrames(DbgBuf* b, DbgThread* t) {
    DbgFrame* f;
    int first = 1;
    dbgPut(b, ",\"frames\":[");
    if (t->atEntry || !*t->topp) {
        dbgPut(b, "{\"function\":\"<main>\",\"source\":"); dbgPutI(b, g_dbgProg->entrySrc);
        dbgPut(b, ",\"line\":"); dbgPutI(b, g_dbgProg->entryLine); dbgPut(b, "}");
    }
    else
        for (f = *t->topp; f; f = f->prev) {
            DBG_READY(f);
            if (!first) dbgPut(b, ",");
            first = 0;
            dbgPut(b, "{\"function\":"); dbgPutS(b, f->fn ? f->fn->name : "?");
            dbgPut(b, ",\"source\":"); dbgPutI(b, f->src);
            dbgPut(b, ",\"line\":"); dbgPutI(b, f->line);
            dbgPut(b, "}");
        }
    dbgPut(b, "]");
}

/* (frame: 0 the innermost, 1 its caller, ... as in `trace`; an outer frame's refs are F:THREAD:FRAME:SCOPE:INDEX) */
static void dbgWriteScopes(DbgBuf* b, DbgThread* t, int frame) {
    DbgFrame* f = t->atEntry ? NULL : *t->topp;
    int depth, frame0 = frame;
    while (f && frame > 0) { f = f->prev; frame--; }
    dbgPut(b, ",\"scopes\":[");
    for (depth = 0; ; depth++) {
        const DbgLevel* level = dbgLevel(f, depth);
        uint16_t i;
        if (!level) break;
        if (depth) dbgPut(b, ",");
        dbgPut(b, "{\"depth\":"); dbgPutI(b, depth);
        dbgPut(b, level->functionTop ? ",\"functionTop\":true" : ",\"functionTop\":false");
        dbgPut(b, ",\"variables\":[");
        for (i = 0; i < level->count; i++) {
            char ref[64];
            if (frame0 > 0) snprintf(ref, sizeof ref, "F:%d:%d:%d:%u", t->id, frame0, depth, (unsigned)i);
            else snprintf(ref, sizeof ref, "l:%d:%d:%u", t->id, depth, (unsigned)i);
            if (i) dbgPut(b, ",");
            dbgPutValue(b, level->vars[i].name, f->vars && level->vars[i].index != 0xFFFF ? *f->vars[level->vars[i].index] : Undef(), ref);
        }
        dbgPut(b, "]}");
    }
    dbgPut(b, "]");
}

static void dbgWriteGlobals(DbgBuf* b, DbgThread* thread) {
    int32_t i;
    int any = 0;
    dbgPut(b, ",\"variables\":[");
    if (thread) {
        /* the variables of the top level of a fire thread (its own globals), first */
        DbgFrame* bottom = NULL;
        const DbgLevel* level = dbgThreadGlobals(thread, &bottom);
        uint16_t k;
        for (k = 0; level && k < level->count; k++) {
            char ref[48];
            snprintf(ref, sizeof ref, "T:%d:%u", thread->id, (unsigned)k);
            if (any++) dbgPut(b, ",");
            dbgPutValue(b, level->vars[k].name, bottom->vars && level->vars[k].index != 0xFFFF ? *bottom->vars[level->vars[k].index] : Undef(), ref);
        }
    }
    for (i = 0; i < g_dbgGlobalCount && i < g_dbgProg->nglobals; i++) {
        char ref[32], name[32];
        const DbgGlobal* g = &g_dbgProg->globals[i];
        snprintf(ref, sizeof ref, "g:%d", (int)i);
        if (!g->name) snprintf(name, sizeof name, "(global %d)", (int)i);
        if (any++) dbgPut(b, ",");
        dbgPutValue(b, g->name ? g->name : name, g->slot ? *g->slot : Undef(), ref);
    }
    dbgPut(b, "]");
}

/* The elements of an array longer than DBG_PAGE come in parts: a child per range (`[0 .. 999]`) with the ref REF~FROM:COUNT, to be expanded like an array - the
 * parts of a very long one in parts again. `from`, `count`: the range (count -1: all of the value). */
#define DBG_PAGE 1000
static void dbgWriteChildren(DbgBuf* b, Value v, const char* ref, int64_t from, int64_t count) {
    char child[256];
    uint32_t i;
    dbgPut(b, ",\"children\":[");
    if (v.kind == K_Class) {
        Obj* o = objAt(v);
        const DbgClass* cls = dbgClassOf(o->cls);
        uint32_t n = cls && cls->places ? cls->nfields : o->nfields;   /* (packed fields: by their places) */
        for (i = 0; i < n; i++) {
            char name[32];
            if (i) dbgPut(b, ",");
            snprintf(child, sizeof child, "%s/%u", ref, (unsigned)i);
            if (!cls || i >= cls->nfields) snprintf(name, sizeof name, "(field %u)", (unsigned)i);
            dbgPutValue(b, cls && i < cls->nfields ? cls->fields[i] : name, cls && cls->places ? placeGet(o, &cls->places[i]) : objFields(o)[i], child);
        }
    }
    else if (v.kind == K_Array) {
        Arr* a = arrOf(v);
        int64_t at, end, step = 1;
        if (count < 0) { from = 0; count = (int64_t)a->length; }
        if (from > (int64_t)a->length) from = (int64_t)a->length;
        if (count > (int64_t)a->length - from) count = (int64_t)a->length - from;
        end = from + count;
        while (count / step > DBG_PAGE || (count / step == DBG_PAGE && count % step)) step *= DBG_PAGE;
        for (at = from; at < end; at += step) {
            char name[64];
            if (at > from) dbgPut(b, ",");
            if (step == 1) {
                snprintf(child, sizeof child, "%s/%lld", ref, (long long)at);
                snprintf(name, sizeof name, "[%lld]", (long long)at);
                dbgPutValue(b, name, arrElemGet(a, (FireLen)at), child);
            } else {
                int64_t n = end - at < step ? end - at : step;
                snprintf(child, sizeof child, "%s~%lld:%lld", ref, (long long)at, (long long)n);
                snprintf(name, sizeof name, "[%lld .. %lld]", (long long)at, (long long)(at + n - 1));
                dbgPut(b, "{\"name\":"); dbgPutS(b, name);
                dbgPut(b, ",\"kind\":\"array\",\"length\":"); dbgPutI(b, n);
                snprintf(name, sizeof name, "Array[%lld]", (long long)n);
                dbgPut(b, ",\"display\":"); dbgPutS(b, name);
                dbgPut(b, ",\"expandable\":true,\"ref\":"); dbgPutS(b, child);
                dbgPut(b, "}");
            }
        }
    }
    dbgPut(b, "]");
}

/* The text of a command that is read into a buffer of its own (a condition, a literal, an expression): one for all - commands are handled one at a time, on a
 * small stack, and a DGROUP of 64 KB (bios16) has no room for three. */
static char* g_dbgCmdTextP;
static char g_dbgCmdTextSmall[256];   /* (when the heap has no room for the big one: short texts only) */
static char* dbgCmdText(int* cap) {
    if (!g_dbgCmdTextP) g_dbgCmdTextP = (char*)malloc(4096 + 200);
    *cap = g_dbgCmdTextP ? 4096 : (int)sizeof g_dbgCmdTextSmall - 4;
    return g_dbgCmdTextP ? g_dbgCmdTextP : g_dbgCmdTextSmall;
}

static void dbgCommand(const char* json) {
    char cmd[32];
    long long id = dbgInt(json, "id", -1);
    int threadId = (int)dbgInt(json, "thread", 0);
    DbgBuf b = {NULL, 0, 0};
    bool reads;
    if (!dbgStr(json, "cmd", cmd, sizeof cmd)) { dbgLock(&g_dbgM); dbgReplyError(id, "no cmd"); dbgUnlock(&g_dbgM); return; }
    /* the commands that read values hold the GIL (no other thread changes them meanwhile; the agent itself never runs fire code) */
    reads = strcmp(cmd, "trace") == 0 || strcmp(cmd, "scopes") == 0 || strcmp(cmd, "globals") == 0 || strcmp(cmd, "this") == 0 || strcmp(cmd, "expand") == 0 || strcmp(cmd, "evaluate") == 0;
    (void)reads;
#if defined(FIRE_THREADS) && defined(FIRE_NO_GIL)
    /* (without the GIL a stopped thread answers it, under its own locks - see the head of this file) */
    if (reads && !g_dbgOnThread) {
        DbgTask task;
        DbgThread* t = NULL;
        DbgThread* p;
        char ref[200];
        int owner = threadId;
        if (strcmp(cmd, "expand") == 0 && dbgStr(json, "ref", ref, sizeof ref) && (ref[0] == 'T' || ref[0] == 'l' || ref[0] == 't' || ref[0] == 'F' || ref[0] == 'h') && ref[1] == ':') owner = (int)strtol(ref + 2, NULL, 10);
        else if (strcmp(cmd, "expand") == 0) owner = 0;   /* (a global: whoever stands) */
        dbgLock(&g_dbgM);
        if (owner) t = dbgThreadById(owner);
        else {
            if (g_dbgMain.state == DBG_PAUSED) t = &g_dbgMain;
            for (p = g_dbgThreads; !t && p; p = p->next) if (p->state == DBG_PAUSED) t = p;
        }
        if (!t || t->state != DBG_PAUSED || t->task) { dbgReplyError(id, owner ? "the thread is not paused" : "the program is running"); dbgUnlock(&g_dbgM); return; }
        memset(&task, 0, sizeof task);
        task.command = json;
        t->task = &task;
        dbgBroadcast(&g_dbgCv);
        while (!task.done && g_dbgArmed) dbgWait(&g_dbgCv, &g_dbgM);
        if (!task.done) dbgReplyError(id, "the debugger went away");
        dbgUnlock(&g_dbgM);
        return;
    }
#elif defined(FIRE_THREADS) && !defined(DBG_POLLED)
    if (reads) gilAcquire();
#endif
    dbgLock(&g_dbgM);
    if (strcmp(cmd, "breakpoints") == 0) {
        /* [[source, line], ...]; additive: [source, line, {"condition", "hitCount", "hitOp", "log", "near"}] */
        const char* p = dbgFind(json, "breakpoints");
        DbgBps* bps = (DbgBps*)calloc(1, sizeof(DbgBps));
        int32_t cap = 16, i, k;
        if (bps) bps->bps = (DbgBp*)calloc((size_t)cap, sizeof(DbgBp));
        if (!bps || !bps->bps) { free(bps); dbgReplyError(id, "out of memory"); goto done; }
        if (p && *p == '[') {
            p++;
            for (;;) {
                long s, l;
                DbgBp* bp;
                p = dbgSkipWs(p);
                if (*p != '[') break;
                s = strtol(dbgSkipWs(p + 1), (char**)&p, 10);
                p = dbgSkipWs(p);
                if (*p == ',') p++;
                l = strtol(dbgSkipWs(p), (char**)&p, 10);
                p = dbgSkipWs(p);
                if (bps->n == cap) {
                    DbgBp* more = (DbgBp*)realloc(bps->bps, (size_t)cap * 2 * sizeof(DbgBp));
                    if (!more) break;
                    memset(more + cap, 0, (size_t)cap * sizeof(DbgBp));
                    bps->bps = more; cap *= 2;
                }
                bp = &bps->bps[bps->n++];
                bp->src = (int32_t)s; bp->line = (int32_t)l;
                if (*p == ',') {
                    p = dbgSkipWs(p + 1);
                    if (*p == '{') {
                        int tcap;
                        char* text = dbgCmdText(&tcap);
                        char op[8];
                        if (tcap > 2048) tcap = 2048;
                        if (dbgStr(p, "condition", text, (size_t)tcap) && text[0]) bp->cond = dbgStrDup(text);
                        if (dbgStr(p, "log", text, (size_t)tcap) && text[0]) bp->log = dbgStrDup(text);
                        if (dbgBool(p, "near", 0)) bp->line = dbgLineWithCode(bp->src, bp->line);
                        bp->hitN = dbgInt(p, "hitCount", 0);
                        if (bp->hitN > 0) {
                            if (!dbgStr(p, "hitOp", op, sizeof op)) op[0] = 0;
                            bp->hitOp = strcmp(op, "ge") == 0 ? DBG_HIT_GE : strcmp(op, "mod") == 0 ? DBG_HIT_MOD : DBG_HIT_EQ;
                        }
                    }
                    p = dbgSkipValue(p);
                }
                p = dbgSkipWs(p);
                if (*p == ']') p++;
                p = dbgSkipWs(p);
                if (*p == ',') p++;
            }
        }
        /* (the same breakpoint keeps its hits) */
        for (i = 0; g_dbgBps && i < bps->n; i++)
            for (k = 0; k < g_dbgBps->n; k++) {
                DbgBp* a = &bps->bps[i];
                const DbgBp* o = &g_dbgBps->bps[k];
                if (a->src == o->src && a->line == o->line && a->hitOp == o->hitOp && a->hitN == o->hitN && !a->cond == !o->cond && !a->log == !o->log
                    && (!a->cond || strcmp(a->cond, o->cond) == 0) && (!a->log || strcmp(a->log, o->log) == 0)) { a->hits = o->hits; break; }
            }
        bps->older = g_dbgBps;
        g_dbgBps = bps;
        g_dbgBpGen++;
        dbgBroadcast(&g_dbgCv);   /* (a thread that registers a plugin waits for them: fire_dbgPlugin) */
        dbgReplyHead(&b, id, 1); dbgPut(&b, "}"); dbgSendLine(&b);
    }
    else if (strcmp(cmd, "continue") == 0 || strcmp(cmd, "step") == 0) {
        int mode = DBG_RUN;
        DbgThread* t;
        if (strcmp(cmd, "step") == 0) {
            char kind[16];
            if (!dbgStr(json, "kind", kind, sizeof kind)) kind[0] = 0;
            mode = strcmp(kind, "into") == 0 ? DBG_INTO : strcmp(kind, "out") == 0 ? DBG_OUT : strcmp(kind, "line") == 0 ? DBG_OVER : -1;
            if (mode < 0) { dbgReplyError(id, "kind must be line, into or out"); goto done; }
        }
        else if (!dbgBool(json, "breakpoints", 1)) mode = DBG_END;
        if (threadId == 0 && (mode == DBG_RUN || mode == DBG_END)) {   /* continue without a thread: all that are paused */
            for (t = g_dbgThreads; t; t = t->next) if (t->state == DBG_PAUSED) dbgGo(t, mode);
            dbgReplyHead(&b, id, 1); dbgPut(&b, "}"); dbgSendLine(&b);
            dbgBroadcast(&g_dbgCv);
            goto done;
        }
        t = dbgThreadById(threadId);
        if (!t || t->state != DBG_PAUSED) { dbgReplyError(id, "the thread is not paused"); goto done; }
        if (mode == DBG_OUT) {
            int32_t src, line; uint32_t depth;
            dbgPosition(t, &src, &line, &depth);
            if (depth == 0) { dbgReplyError(id, "step out at depth 0"); goto done; }
        }
        dbgGo(t, mode);
        dbgReplyHead(&b, id, 1); dbgPut(&b, "}"); dbgSendLine(&b);
        dbgBroadcast(&g_dbgCv);
    }
    else if (strcmp(cmd, "pause") == 0) {
        DbgThread* t;
        for (t = g_dbgThreads; t; t = t->next) if ((threadId == 0 || t->id == threadId) && t->state == DBG_RUNNING) t->pauseReq = 1;
        dbgReplyHead(&b, id, 1); dbgPut(&b, "}"); dbgSendLine(&b);
    }
    else if (strcmp(cmd, "threads") == 0) {
        DbgThread* t;
        dbgReplyHead(&b, id, 1);
        dbgPut(&b, ",\"threads\":[");
        for (t = g_dbgThreads; t; t = t->next) {
            dbgPut(&b, "{\"id\":"); dbgPutI(&b, t->id);
            dbgPut(&b, ",\"name\":"); dbgPutS(&b, t->name);
            if (t->state == DBG_PAUSED) {
                int32_t src, line; uint32_t depth;
                dbgPosition(t, &src, &line, &depth);
                dbgPut(&b, ",\"state\":\"paused\",\"reason\":"); dbgPutS(&b, t->reason);
                dbgPut(&b, ",\"source\":"); dbgPutI(&b, src);
                dbgPut(&b, ",\"line\":"); dbgPutI(&b, line);
                dbgPut(&b, ",\"depth\":"); dbgPutI(&b, depth);
            }
            else dbgPut(&b, ",\"state\":\"running\"");
            dbgPut(&b, t->next ? "}," : "}");
        }
        dbgPut(&b, "]}");
        dbgSendLine(&b);
    }
    else if (strcmp(cmd, "trace") == 0 || strcmp(cmd, "scopes") == 0 || strcmp(cmd, "this") == 0) {
        /* (additive: `frame` of `scopes` and `this` - an outer frame, as in `trace`) */
        DbgThread* t = dbgThreadById(threadId);
        int frame = (int)dbgInt(json, "frame", 0);
        if (frame < 0) frame = 0;
        if (!t || t->state != DBG_PAUSED) { dbgReplyError(id, "the thread is not paused"); goto done; }
        dbgReplyHead(&b, id, 1);
        if (cmd[0] == 't' && cmd[1] == 'r') {
            int32_t src, line; uint32_t depth;
            dbgPosition(t, &src, &line, &depth);
            dbgPut(&b, ",\"depth\":"); dbgPutI(&b, depth);
            dbgWriteFrames(&b, t);
        }
        else if (cmd[0] == 's') dbgWriteScopes(&b, t, frame);
        else {
            DbgFrame* f = t->atEntry ? NULL : *t->topp;
            int k = frame;
            while (f && k > 0) { f = f->prev; k--; }
            dbgPut(&b, ",\"value\":");
            if (f && f->thisSlot && f->thisSlot->kind != K_Undefined) {
                char ref[32];
                if (frame > 0) snprintf(ref, sizeof ref, "h:%d:%d", t->id, frame);
                else snprintf(ref, sizeof ref, "t:%d", t->id);
                dbgPutValue(&b, "this", *f->thisSlot, ref);
            }
            else dbgPut(&b, "null");
        }
        dbgPut(&b, "}");
        dbgSendLine(&b);
    }
    else if (strcmp(cmd, "globals") == 0) {
#ifndef FIRE_THREADS
        if (g_dbgMain.state != DBG_PAUSED) { dbgReplyError(id, "the program is running"); goto done; }
#endif
        DbgThread* t = threadId ? dbgThreadById(threadId) : NULL;
        if (threadId && (!t || t->state != DBG_PAUSED)) { dbgReplyError(id, "the thread is not paused"); goto done; }
        dbgReplyHead(&b, id, 1);
        dbgWriteGlobals(&b, t);
        dbgPut(&b, "}");
        dbgSendLine(&b);
    }
    else if (strcmp(cmd, "expand") == 0) {
        char ref[200];
        const char* error = "bad ref";
        DbgThread* owner;
        Value* slot = NULL;
        int64_t from = 0, count = -1;
        if (dbgStr(json, "ref", ref, sizeof ref)) {
            char* part = strchr(ref, '~');   /* (a part of a long array: dbgWriteChildren) */
            if (part) {
                *part = 0;
                from = strtoll(part + 1, &part, 10);
                count = *part == ':' ? strtoll(part + 1, NULL, 10) : 0;
                if (from < 0 || count < 0) from = count = 0;
            }
            slot = dbgResolve(ref, &error, &owner);
        }
#ifndef FIRE_THREADS
        if (slot && !owner && g_dbgMain.state != DBG_PAUSED) { slot = NULL; error = "the program is running"; }
#endif
        if (!slot) { dbgReplyError(id, error); goto done; }
        if (!dbgAlive(*slot)) { dbgReplyError(id, "the value is gone"); goto done; }
        dbgReplyHead(&b, id, 1);
        dbgWriteChildren(&b, *slot, ref, from, count);
        dbgPut(&b, "}");
        dbgSendLine(&b);
    }
    else if (strcmp(cmd, "set") == 0) {
        int lcap;
        char* literal = dbgCmdText(&lcap);
        char* ref = g_dbgCmdTextP ? g_dbgCmdTextP + 4096 : g_dbgCmdTextSmall + 252;   /* (4 bytes at least: the big buffer has 200) */
        DbgTask task;
        DbgBuf out = {NULL, 0, 0};
        DbgThread* t = NULL;
        if (!dbgStr(json, "ref", ref, g_dbgCmdTextP ? 200 : 4) || !dbgStr(json, "value", literal, (size_t)lcap)) { dbgReplyError(id, "set needs ref and value"); goto done; }
        if (threadId) t = dbgThreadById(threadId);
        else for (t = g_dbgThreads; t && t->state != DBG_PAUSED; t = t->next) {}
        if (!t || t->state != DBG_PAUSED) { dbgReplyError(id, "the thread is not paused"); goto done; }
        task.ref = ref; task.literal = literal; task.out = &out; task.ok = 0; task.done = 0; task.command = NULL;
        t->task = &task;
#ifdef DBG_POLLED
        /* (polled: the stopped thread is the one that runs this command - it does the work itself) */
        dbgRunTask(t);
        t->task = NULL;
        task.done = 1;
#else
        dbgBroadcast(&g_dbgCv);
        while (!task.done && g_dbgArmed) dbgWait(&g_dbgCv, &g_dbgM);
#endif
        dbgReplyHead(&b, id, task.ok);
        dbgPut(&b, task.ok ? ",\"value\":" : ",\"error\":");
        if (out.p) dbgPut(&b, out.p); else dbgPut(&b, "\"\"");
        dbgPut(&b, "}");
        dbgSendLine(&b);
        free(out.p);
    }
    else if (strcmp(cmd, "evaluate") == 0) {
        /* (additive) an expression in frame `frame` of a paused thread: its value (V, named by the expression) - nothing of the program changes */
        int ecap;
        char* expr = dbgCmdText(&ecap);
        DbgThread* t = dbgThreadById(threadId);
        DbgEval* c;
        DbgEv e;
        if (ecap > 2048) ecap = 2048;
        if (!dbgStr(json, "expression", expr, (size_t)ecap)) { dbgReplyError(id, "evaluate needs an expression"); goto done; }
        if (!t || t->state != DBG_PAUSED) { dbgReplyError(id, "the thread is not paused"); goto done; }
        c = (DbgEval*)malloc(sizeof(DbgEval));
        if (!c) { dbgReplyError(id, "out of memory"); goto done; }
        if (!dbgEvaluate(c, t, (int)dbgInt(json, "frame", 0), expr, &e)) dbgReplyError(id, c->error);
        else {
            dbgReplyHead(&b, id, 1);
            dbgPut(&b, ",\"value\":");
            dbgEvPut(&b, expr, &e);
            dbgPut(&b, "}");
            dbgSendLine(&b);
        }
        free(c);
    }
    else if (strcmp(cmd, "resume") == 0) {
        DbgThread* t = dbgThreadById(threadId);
        if (!t || t->state != DBG_PAUSED || !t->hasExc || t->caught) { dbgReplyError(id, "the thread is not stopped at an unhandled exception"); goto done; }
        t->resumeExc = 1;
        t->hasExc = 0;
        t->reason = "step";
        dbgReplyHead(&b, id, 1); dbgPut(&b, "}"); dbgSendLine(&b);
    }
    else if (strcmp(cmd, "terminate") == 0) {
        int code = (int)dbgInt(json, "code", 1);
        dbgReplyHead(&b, id, 1); dbgPut(&b, "}"); dbgSendLine(&b);
        free(b.p); b.p = NULL; b.n = 0; b.cap = 0;
        dbgPut(&b, "{\"event\":\"exited\",\"code\":"); dbgPutI(&b, code); dbgPut(&b, "}");
        dbgSendLine(&b);
        dbgTransportClose();
        fflush(stdout);
        fflush(stderr);
#if defined(ESP_PLATFORM) && defined(FIRE_DEBUG_TRANSPORT_UART)
        (void)code;
        esp_restart();   /* (a board has no process to end: it starts again - and runs without the debugger once the wait for it is over) */
#elif defined(DBG_POLLED)
        exit(code);   /* (a PC program ends: DOS gets control back, the COM port's interrupt is put back by its atexit) */
#else
        _Exit(code);
#endif
    }
    else if (strcmp(cmd, "profile") == 0) {
        /* on: counting begins (anew); off: it stops - the counts are sent with the end of the program */
        int on = dbgBool(json, "on", 1);
        if (on) { free(g_dbgProf); g_dbgProf = NULL; g_dbgProfCap = 0; g_dbgProfCount = 0; }
        g_dbgProfile = on;
        dbgReplyHead(&b, id, 1); dbgPut(&b, "}"); dbgSendLine(&b);
    }
    else if (strcmp(cmd, "exceptions") == 0) {
        /* (additive) thrown: stop at every throw, also one a catch takes; false (the default): only at one nothing catches */
        g_dbgThrown = dbgBool(json, "thrown", 0);
        dbgReplyHead(&b, id, 1); dbgPut(&b, "}"); dbgSendLine(&b);
    }
    else if (strcmp(cmd, "detach") == 0) {
        dbgReplyHead(&b, id, 1); dbgPut(&b, "}"); dbgSendLine(&b);
        g_dbgArmed = 0;
        dbgBroadcast(&g_dbgCv);
    }
    else if (strcmp(cmd, "hello") == 0) {
        /* (additive) the greeting again: a debugger that connects late (a serial line, the program was started before it) asks for it - it is marked "again", and
         * the stop at the entry is said again if the main thread still stands there */
        dbgReplyHead(&b, id, 1); dbgPut(&b, "}"); dbgSendLine(&b);
        b.n = 0;
        if (b.p) b.p[0] = 0;
        if (g_dbgProg) { dbgHello(&b, g_dbgProg, 1); dbgSendLine(&b); }
        if (g_dbgMain.state == DBG_PAUSED && g_dbgMain.reason && strcmp(g_dbgMain.reason, "entry") == 0) dbgSendStopped(&g_dbgMain);
    }
    else dbgReplyError(id, "unknown command");
done:
    dbgUnlock(&g_dbgM);
#if defined(FIRE_THREADS) && !defined(FIRE_NO_GIL) && !defined(DBG_POLLED)
    if (reads) gilRelease();
#endif
    free(b.p);
}

/* ---- the program's standard input over a framed transport (the agent reads it; IO reads from here) ---- */
static void dbgInputPut(const char* p, size_t n, int eof) {
    if (n > 0) {
        if (g_dbgIn.pos > 0 && g_dbgIn.pos == g_dbgIn.n) { g_dbgIn.pos = 0; g_dbgIn.n = 0; }   /* (all read: start at the front again) */
        if (g_dbgIn.n + n > g_dbgIn.cap) {
            size_t cap = g_dbgIn.cap ? g_dbgIn.cap * 2 : 512;
            char* q;
            while (cap < g_dbgIn.n + n) cap *= 2;
            q = (char*)realloc(g_dbgIn.p, cap);
            if (!q) return;
            g_dbgIn.p = q; g_dbgIn.cap = cap;
        }
        memcpy(g_dbgIn.p + g_dbgIn.n, p, n);
        g_dbgIn.n += n;
    }
    if (eof) g_dbgIn.eof = 1;
    dbgBroadcast(&g_dbgCv);
}
int64_t fire_dbgStdinRead(uint8_t* out, int64_t count) {
    int64_t n;
    if (count <= 0) return 0;
#if defined(FIRE_THREADS) && !defined(DBG_POLLED)
    gilRelease();   /* (waiting for input: the other threads run) */
#endif
    dbgLock(&g_dbgM);
    while (g_dbgIn.pos == g_dbgIn.n && !g_dbgIn.eof) dbgWait(&g_dbgCv, &g_dbgM);
    n = (int64_t)(g_dbgIn.n - g_dbgIn.pos);
    if (n > count) n = count;
    if (n > 0) memcpy(out, g_dbgIn.p + g_dbgIn.pos, (size_t)n);
    g_dbgIn.pos += (size_t)n;
    dbgUnlock(&g_dbgM);
#if defined(FIRE_THREADS) && !defined(DBG_POLLED)
    gilAcquire();
#endif
    return n;
}
void fire_dbgStdinUnget(int c) {
    dbgLock(&g_dbgM);
    if (c >= 0 && g_dbgIn.pos > 0) g_dbgIn.p[--g_dbgIn.pos] = (char)c;
    dbgUnlock(&g_dbgM);
}

/* A frame that came: `FD:<json>*<crc>` (after the \x1E). A garbled one (no prefix, a wrong CRC) is dropped. */
static int dbgFrame(char* line, size_t n) {
    char* star;
    unsigned crc;
    if (n < 9 || memcmp(line, "FD:", 3) != 0) return 0;
    line[n] = 0;
    star = strrchr(line, '*');
    if (!star || strlen(star + 1) != 4) return 0;
    crc = (unsigned)strtoul(star + 1, NULL, 16);
    *star = 0;
    if (crc != dbgCrc16(line + 3, (size_t)(star - line - 3))) return 0;
    dbgLock(&g_dbgM);
    if (g_dbgGaveUp) { dbgUnlock(&g_dbgM); return 0; }   /* (too late: the program runs without a debugger) */
    if (!g_dbgClaimed) { g_dbgClaimed = 1; dbgBroadcast(&g_dbgCv); }
    dbgUnlock(&g_dbgM);
    dbgCommand(line + 3);
    return 1;
}

/* The bytes that came from the debugger (the thread of the agent below, or the polling of a PC without threads: dbgPollOnce): framed, a line that begins
 * with \x1E is a frame and every other byte is the program's input, passed on at once; not framed (tcp): one command per line. The pieces of a line (a frame
 * in several chunks) are kept between the calls. */
static DbgBuf g_dbgFeedLine;
static int g_dbgFeedFrame, g_dbgFeedStart = 1;
/* A frame whose \x1E was lost on a serial line (a byte that fell into the opening of the port, noise) starts with `FD:` at the beginning of a line: it is read
 * as a frame as well (a line of the program's input that starts with `FD:` and is no frame with a right CRC goes to the program all the same). */
static int g_dbgFeedHold, g_dbgFeedBare;
static void dbgFeed(const char* chunk, int n) {
    int framed = g_dbgTransport != DBG_T_TCP;
    DbgBuf* line = &g_dbgFeedLine;
    int i, start = 0;
    if (!framed) {
        for (i = 0; i < n; i++)
            if (chunk[i] == '\n') {
                dbgPutN(line, chunk + start, (size_t)(i - start));
                if (line->n > 0 && line->p) dbgCommand(line->p);
                line->n = 0;
                if (line->p) line->p[0] = 0;
                start = i + 1;
            }
        if (start < n) dbgPutN(line, chunk + start, (size_t)(n - start));
        return;
    }
    {
        int plain = -1;   /* the start of the run of input bytes in this chunk */
        for (i = 0; i < n; i++) {
            char c = chunk[i];
            if (g_dbgFeedFrame) {
                if (c == '\n') {
                    g_dbgFeedFrame = 0;
                    g_dbgFeedStart = 1;
                    if (line->p && line->n < 8192) {
                        if (!dbgFrame(line->p, line->n) && g_dbgFeedBare) {
                            dbgPutN(line, "\n", 1);
                            dbgLock(&g_dbgM); dbgInputPut(line->p, line->n, 0); dbgUnlock(&g_dbgM);
                        }
                    }
                    g_dbgFeedBare = 0;
                    line->n = 0;
                }
                else if (c != '\r') dbgPutN(line, &c, 1);
                continue;
            }
            if (c == 0x1E) {   /* (anywhere: a stray byte before the frame - line noise, a boot message - must not turn it into input) */
                if (plain >= 0) { dbgLock(&g_dbgM); dbgInputPut(chunk + plain, (size_t)(i - plain), 0); dbgUnlock(&g_dbgM); plain = -1; }
                g_dbgFeedFrame = 1;
                line->n = 0;
                continue;
            }
            if (g_dbgFeedStart && (g_dbgFeedHold > 0 || c == 'F')) {
                static const char prefix[] = "FD:";
                if (c == prefix[g_dbgFeedHold]) {
                    if (plain >= 0) { dbgLock(&g_dbgM); dbgInputPut(chunk + plain, (size_t)(i - plain), 0); dbgUnlock(&g_dbgM); plain = -1; }
                    if (++g_dbgFeedHold == 3) {
                        g_dbgFeedHold = 0;
                        g_dbgFeedFrame = 1;
                        g_dbgFeedBare = 1;
                        line->n = 0;
                        dbgPutN(line, prefix, 3);
                    }
                    continue;
                }
                if (g_dbgFeedHold > 0) { dbgLock(&g_dbgM); dbgInputPut(prefix, (size_t)g_dbgFeedHold, 0); dbgUnlock(&g_dbgM); g_dbgFeedHold = 0; g_dbgFeedStart = 0; }
            }
            if (plain < 0) plain = i;
            g_dbgFeedStart = c == '\n';
        }
        if (plain >= 0) { dbgLock(&g_dbgM); dbgInputPut(chunk + plain, (size_t)(n - plain), 0); dbgUnlock(&g_dbgM); }
    }
}

/* The thread of the agent: reads the commands (and, framed, the program's standard input). The end of the connection detaches: the program runs on
 * without a debugger. */
static void dbgAgentMain(void) {
    char chunk[512];
    int framed = g_dbgTransport != DBG_T_TCP;
    for (;;) {
        int n = dbgTransportRecv(chunk, sizeof chunk);
        if (n <= 0) break;
        dbgFeed(chunk, n);
    }
    free(g_dbgFeedLine.p);
    g_dbgFeedLine.p = NULL; g_dbgFeedLine.n = g_dbgFeedLine.cap = 0;
    dbgLock(&g_dbgM);
    g_dbgArmed = 0;
    if (framed) dbgInputPut(NULL, 0, 1);   /* (the end of the input) */
    dbgBroadcast(&g_dbgCv);
    dbgUnlock(&g_dbgM);
}

#ifdef DBG_POLLED
/* A PC without threads: what the interrupt of the COM port collected is fed to the commands (the program, at a line or while it waits, is the agent). Not
 * re-entrant: a command that waits (it does not) would read the line from inside itself. */
static int g_dbgPolling = 0;
static void dbgPollOnce(void) {
    char chunk[128];
    int n;
    if (g_dbgPolling) return;
    g_dbgPolling = 1;
    while ((n = dbgComRead(chunk, sizeof chunk)) > 0) dbgFeed(chunk, n);
    g_dbgPolling = 0;
}
#endif

/* Registers the calling thread (the lock held). */
static void dbgRegister(DbgThread* t, const char* name) {
    t->id = g_dbgNextId++;
    snprintf(t->name, sizeof t->name, "%s", name);
    t->topp = &g_dbgTop;
    t->state = DBG_RUNNING;
    t->mode = DBG_RUN;
    t->fresh = 1;
    t->next = NULL;
    if (!g_dbgThreads) g_dbgThreads = t;
    else { DbgThread* last = g_dbgThreads; while (last->next) last = last->next; last->next = t; }
    g_dbgSelf = t;
}

#ifdef DBG_HAS_TCP
/* `tcp:HOST:PORT`: connects to the debugger. false: no connection (the program runs without one). */
static bool dbgTcpOpen(const char* p) {
    char host[64] = "127.0.0.1";
    int port;
    struct sockaddr_in addr;
    const char* colon = strrchr(p, ':');
    const char* semi = strchr(p, ';');
    if (!colon || (semi && colon > semi)) { fprintf(stderr, "fire debug: FIRE_DEBUG must be tcp:HOST:PORT;token=T\n"); return false; }
    if ((size_t)(colon - p) < sizeof host) { memcpy(host, p, (size_t)(colon - p)); host[colon - p] = 0; }
    port = atoi(colon + 1);
#if defined(_WIN32)
    {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) { fprintf(stderr, "fire debug: cannot start Winsock\n"); return false; }
    }
#endif
    g_dbgSock = socket(AF_INET, SOCK_STREAM, 0);
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_port = htons((unsigned short)port);
    if (g_dbgSock == DBG_NO_SOCKET || inet_pton(AF_INET, host, &addr.sin_addr) != 1 || connect(g_dbgSock, (struct sockaddr*)&addr, sizeof addr) != 0) {
        fprintf(stderr, "fire debug: cannot connect to %s:%d - running without a debugger\n", host, port);
        if (g_dbgSock != DBG_NO_SOCKET) dbgCloseSocket(g_dbgSock);
        g_dbgSock = DBG_NO_SOCKET;
        return false;
    }
    {
        int one = 1;
        setsockopt(g_dbgSock, IPPROTO_TCP, TCP_NODELAY, (const char*)&one, sizeof one);
    }
    g_dbgTransport = DBG_T_TCP;
    return true;
}
#endif

#if defined(FIRE_DEBUG_TRANSPORT_COM) || (!defined(FIRE_DEBUG_TRANSPORT_UART) && !defined(FIRE_DEBUG_TRANSPORT_STDIO))
/* The value of `;key=` in the FIRE_DEBUG text (up to the next `;`), into `out`. */
static bool dbgOption(const char* spec, const char* key, char* out, size_t cap) {
    size_t klen = strlen(key);
    const char* p = spec;
    while ((p = strchr(p, ';')) != NULL) {
        p++;
        if (strncmp(p, key, klen) == 0 && p[klen] == '=') {
            size_t n = 0;
            p += klen + 1;
            while (p[n] && p[n] != ';' && n + 1 < cap) { out[n] = p[n]; n++; }
            out[n] = 0;
            return true;
        }
    }
    return false;
}
#endif

/* The greeting (`hello`): the first message of the program; again as the answer to the command `hello` ("again": a debugger that connects late - the program was
 * started before it, as on a serial line - asks for it; one that has the greeting already ignores it). */
static char g_dbgToken[128] = "";
static void dbgHello(DbgBuf* b, const DbgProgram* program, int again) {
    int i;
    dbgPut(b, "{\"event\":\"hello\",\"protocol\":1,\"token\":"); dbgPutS(b, g_dbgToken);
#ifdef FIRE_VM
    dbgPut(b, ",\"engine\":\"vm\",\"pid\":"); dbgPutI(b, dbgPid());   /* (the VM in C, native/vm/vm_debug.c) */
#else
    dbgPut(b, ",\"engine\":\"native\",\"pid\":"); dbgPutI(b, dbgPid());
#endif
    dbgPut(b, ",\"target\":"); dbgPutS(b, program->target);
    dbgPut(b, ",\"mode\":\"debug\",\"transport\":"); dbgPutS(b, g_dbgTransport == DBG_T_TCP ? "tcp" : g_dbgTransport == DBG_T_UART ? "uart" : "stdio");
    dbgPut(b, ",\"firstUserSource\":"); dbgPutI(b, program->firstUser);
    dbgPut(b, ",\"mainThread\":"); dbgPutI(b, g_dbgMain.id);
    dbgPut(b, ",\"sources\":[");
    for (i = 0; i < program->nsources; i++) {
        if (i) dbgPut(b, ",");
        dbgPut(b, "{\"index\":"); dbgPutI(b, i);
        dbgPut(b, ",\"file\":"); if (program->sources[i].file) dbgPutS(b, program->sources[i].file); else dbgPut(b, "null");
        dbgPut(b, ",\"hash\":"); if (program->sources[i].hash) dbgPutS(b, program->sources[i].hash); else dbgPut(b, "null");
        dbgPut(b, "}");
    }
    dbgPut(b, "]");
    if (again) dbgPut(b, ",\"again\":true");
    dbgPut(b, "}");
}

/* Starts the agent: opens the transport (FIRE_DEBUG on the desktop, the one the build chose on a board), says hello and waits at the entry of the main
 * thread (a framed transport: at most FIRE_DEBUG_WAIT_MS for the first command). */
void fire_dbgStart(const DbgProgram* program) {
    DbgBuf b = {NULL, 0, 0};
    g_dbgProg = program;
#if defined(FIRE_SIM_HOST) && !defined(FIRE_VM)
    dbgSimStart();   /* (before the pause at the entry; the VM does it with its device host, vm_pkg.c) */
#endif
#if defined(FIRE_DEBUG_TRANSPORT_COM)
    {
        /* a PC: the COM port of the build, or of the variable FIRE_DEBUG=COM2[:9600][;wait=MS] of the DOS environment */
        const char* spec = getenv("FIRE_DEBUG");
        char wait[16];
        g_dbgWaitMs = DBG_COM_WAIT_MS;
        if (spec && dbgOption(spec, "wait", wait, sizeof wait)) g_dbgWaitMs = atol(wait);
        if (!dbgComOpen(spec)) { fprintf(stderr, "fire debug: no such COM port - running without a debugger\n"); return; }
        g_dbgTransport = DBG_T_UART;
        if (g_dbgWaitMs > 0) fprintf(stderr, "fire debug: waiting for the debugger on COM%d (%lu baud), %ld s\n", g_dbgCom.n + 1, g_dbgCom.baud, g_dbgWaitMs / 1000);
#ifdef FIRE_DEBUG_CONSOLE_CAPTURE
        g_dbgConsole = 1;   /* (what the program writes to its console goes over the line from now on) */
#endif
    }
#elif defined(FIRE_DEBUG_TRANSPORT_UART)
    if (!dbgUartOpen()) { fprintf(stderr, "fire debug: cannot open the console UART - running without a debugger\n"); return; }
    g_dbgTransport = DBG_T_UART;
#elif defined(FIRE_DEBUG_TRANSPORT_STDIO)
    g_dbgTransport = DBG_T_STDIO;
#else
    {
        const char* spec = getenv("FIRE_DEBUG");
        if (!spec) return;
        if (strncmp(spec, "tcp:", 4) == 0) {
#ifdef DBG_HAS_TCP
            if (!dbgTcpOpen(spec + 4)) return;
#else
            return;
#endif
        }
        else if (strncmp(spec, "stdio", 5) == 0 && (spec[5] == 0 || spec[5] == ';')) {
            char wait[16];
            g_dbgTransport = DBG_T_STDIO;
            if (dbgOption(spec, "wait", wait, sizeof wait)) g_dbgWaitMs = atol(wait);
        }
        else { fprintf(stderr, "fire debug: FIRE_DEBUG must be tcp:HOST:PORT;token=T or stdio[;token=T][;wait=MS]\n"); return; }
        dbgOption(spec, "token", g_dbgToken, sizeof g_dbgToken);
    }
#endif
    dbgMutexInit(&g_dbgM);
#ifdef FIRE_NO_GIL
    dbgMutexInit(&g_dbgProfM);
#endif
    dbgCondInit(&g_dbgCv);
    dbgLock(&g_dbgM);
    g_dbgConnected = 1;
    g_dbgArmed = 1;
    g_dbgClaimed = g_dbgTransport == DBG_T_TCP || g_dbgWaitMs <= 0;   /* (over TCP the debugger is there: it accepted the connection) */
    if (g_dbgTransport != DBG_T_TCP) g_dbgStdin = 1;   /* (the agent owns the input: IO reads what it passes on) */
    dbgRegister(&g_dbgMain, "Main");
    g_dbgMain.atEntry = 1;
    dbgHello(&b, program, 0);
    dbgSendLine(&b);
    free(b.p);
    g_dbgWaitUntil = fire_plat_nowMs() + g_dbgWaitMs;
    dbgUnlock(&g_dbgM);
    if (!dbgSpawn(dbgAgentMain)) { g_dbgArmed = 0; g_dbgStdin = 0; fprintf(stderr, "fire debug: cannot start the agent thread\n"); return; }
    dbgPark(&g_dbgMain, "entry", 0);
}

#ifdef FIRE_DEBUG_CONSOLE_CAPTURE
/* The program's console output over the serial line (dos16, dos32; print and IO.Stdio go through fire_conWrite): plain bytes between the frames, which the
 * debugger's demultiplexer shows in the Output panel - and on the screen of the PC as well (the person at the machine sees what the program says; the screen is
 * the C library's stream `f`, never the line: nothing of it gets onto the wire twice, and a frame is only ever written by the agent, in one piece). A frame is
 * written at once (no thread: nothing interleaves). */
volatile int g_dbgConsole = 0;
void fire_dbgConsole(const void* p, int64_t n, FILE* f) {
    const char* c = (const char*)p;
    while (n > 0) {
        size_t step = n > 2048 ? 2048 : (size_t)n;
        dbgComWrite(c, step);
        if (f) { fwrite(c, 1, step, f); fflush(f); }
        c += step;
        n -= (int64_t)step;
    }
}
#endif

/* The program ends (`exitNow`, the end of main): the debugger hears it. */
void fire_dbgExited(int code) {
    DbgBuf b = {NULL, 0, 0};
    fire_dbgEnding();
    if (!g_dbgConnected) return;
    dbgLock(&g_dbgM);
    if (g_dbgTransport != DBG_T_NONE && !g_dbgGaveUp) {
        if (g_dbgProfile) {
            /* the profile: every line that ran (hits, microseconds) and the lines with code that never did */
            DbgThread* self = g_dbgSelf;
            uint32_t i; int32_t k; int first = 1;
            g_dbgProfile = 0;
            if (self) dbgProfHit(self, 0, 0, 0);   /* (the time of the last line) */
            if (g_dbgProg) for (k = 0; k < g_dbgProg->nlines; k++) dbgProfSlot(g_dbgProg->lines[2 * k], g_dbgProg->lines[2 * k + 1]);
            dbgPut(&b, "{\"event\":\"profile\",\"lines\":[");
            for (i = 0; i < g_dbgProfCap; i++) {
                DbgProfLine* e = &g_dbgProf[i];
                if (e->line <= 0) continue;
                if (!first) dbgPut(&b, ",");
                first = 0;
                dbgPut(&b, "["); dbgPutI(&b, e->src); dbgPut(&b, ","); dbgPutI(&b, e->line); dbgPut(&b, ","); dbgPutI(&b, (long long)e->hits);
                dbgPut(&b, ","); dbgPutI(&b, e->ns / 1000); dbgPut(&b, "]");
            }
            dbgPut(&b, "]}");
            dbgSendLine(&b);
            b.n = 0;
        }
        dbgPut(&b, "{\"event\":\"exited\",\"code\":"); dbgPutI(&b, code); dbgPut(&b, "}");
        dbgSendLine(&b);
        dbgTransportClose();
    }
    g_dbgArmed = 0;
    dbgUnlock(&g_dbgM);
    free(b.p);
}

/* A fire thread begins: it registers and runs on (`continue` with the breakpoints, like a thread of the VM in spark). */
void fire_dbgThreadBegin(void) {
    DbgThread* t;
    DbgBuf b = {NULL, 0, 0};
    char name[32];
    if (!g_dbgConnected || !g_dbgArmed) return;
    t = (DbgThread*)calloc(1, sizeof(DbgThread));
    if (!t) return;
    dbgLock(&g_dbgM);
    snprintf(name, sizeof name, "Fire #%d", ++g_dbgFireCount);
    dbgRegister(t, name);
    dbgPut(&b, "{\"event\":\"thread\",\"thread\":"); dbgPutI(&b, t->id);
    dbgPut(&b, ",\"name\":"); dbgPutS(&b, t->name); dbgPut(&b, "}");
    dbgSendLine(&b);
    dbgUnlock(&g_dbgM);
    free(b.p);
}
void fire_dbgThreadEnd(void) {
    DbgThread* t = g_dbgSelf;
    DbgBuf b = {NULL, 0, 0};
    if (!t || t == &g_dbgMain) return;
    dbgLock(&g_dbgM);
    if (g_dbgThreads == t) g_dbgThreads = t->next;
    else { DbgThread* q = g_dbgThreads; while (q && q->next != t) q = q->next; if (q) q->next = t->next; }
    dbgPut(&b, "{\"event\":\"threadExited\",\"thread\":"); dbgPutI(&b, t->id); dbgPut(&b, "}");
    dbgSendLine(&b);
    dbgUnlock(&g_dbgM);
    g_dbgSelf = NULL;
    free(t);
    free(b.p);
}

/* A plugin is registered: its sources get the next indexes after the program's (and the other plugins'), its classes their tables; a debugger hears of them
 * (`sources`) and this thread waits until it has sent its breakpoints again (they may be in the plugin's files) - at most FIRE_DEBUG_PLUGIN_WAIT_MS. */
#if defined(FIRE_MODULES) || defined(FIRE_VM)
/* The event `sources` of a plugin (with the lock, connected): then the thread waits until the debugger has sent its breakpoints (at most FIRE_DEBUG_PLUGIN_WAIT_MS). */
static void dbgPluginSourcesEvent(const char* plugin, int32_t first, uint32_t n, const char* const* files, const char* const* hashes) {
    DbgBuf b = {NULL, 0, 0};
    uint32_t i;
    int gen = g_dbgBpGen;
    int64_t until = fire_plat_nowMs() + FIRE_DEBUG_PLUGIN_WAIT_MS;
    dbgPut(&b, "{\"event\":\"sources\",\"plugin\":"); dbgPutS(&b, plugin);
    dbgPut(&b, ",\"sources\":[");
    for (i = 0; i < n; i++) {
        if (i) dbgPut(&b, ",");
        dbgPut(&b, "{\"index\":"); dbgPutI(&b, first + (int32_t)i);
        dbgPut(&b, ",\"file\":"); if (files && files[i]) dbgPutS(&b, files[i]); else dbgPut(&b, "null");
        dbgPut(&b, ",\"hash\":"); if (hashes && hashes[i]) dbgPutS(&b, hashes[i]); else dbgPut(&b, "null");
        dbgPut(&b, "}");
    }
    dbgPut(&b, "]}");
    dbgSendLine(&b);
    /* (the agent thread answers without the GIL: waiting here with it is no deadlock) */
    while (g_dbgBpGen == gen && g_dbgArmed && g_dbgTransport != DBG_T_NONE) {
        int64_t left = until - fire_plat_nowMs();
        if (left <= 0) break;
        dbgWaitMs(&g_dbgCv, &g_dbgM, (int)left);
    }
    free(b.p);
}
#endif
#ifdef FIRE_MODULES
void fire_dbgPlugin(const FirePlugin* p) {
    uint32_t i;
    int32_t first;
    int locked = g_dbgConnected;
    if (!p->nsources && !p->dbgClass) return;
    if (locked) dbgLock(&g_dbgM);
    if (g_dbgPluginCount < (int)(sizeof g_dbgPlugins / sizeof g_dbgPlugins[0])) g_dbgPlugins[g_dbgPluginCount++] = p;
    first = (g_dbgProg ? g_dbgProg->nsources : 0) + g_dbgPluginSources;
    if (p->srcMap) for (i = 0; i < p->nsources; i++) p->srcMap[i] = first + (int32_t)i;
    g_dbgPluginSources += (int32_t)p->nsources;
    if (locked && g_dbgArmed && g_dbgTransport != DBG_T_NONE && !g_dbgGaveUp && p->nsources)
        dbgPluginSourcesEvent(p->name, first, p->nsources, (const char* const*)p->srcFiles, (const char* const*)p->srcHashes);
    if (locked) dbgUnlock(&g_dbgM);
}
#endif
#ifdef FIRE_VM
void fire_dbgVmSources(const char* plugin, int32_t first, uint32_t n, const char* const* files, const char* const* hashes) {
    int locked = g_dbgConnected;
    if (!n) return;
    if (locked) dbgLock(&g_dbgM);
    if (locked && g_dbgArmed && g_dbgTransport != DBG_T_NONE && !g_dbgGaveUp) dbgPluginSourcesEvent(plugin, first, n, files, hashes);
    if (locked) dbgUnlock(&g_dbgM);
}
#endif
#endif  /* FIRE_DEBUG_AGENT */
#endif  /* FIRE_RT_IMPLEMENTATION */

#endif  /* FIRE_DEBUG_H */
