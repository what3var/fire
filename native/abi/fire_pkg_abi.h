/* fire package ABI (version 2): the C interface between the fire virtual machine (native/vm) and the natives of a package.
 *
 * A package that brings natives as C++ source (the way they are written for the native backend, see docs/packages/natives.md) is built by the compiler into a shared
 * library (.dll, .so, .dylib) with a generated wrapper around the functions. The wrapper exports the functions below; the virtual machine loads the library and calls
 * them. A package may also bring a prebuilt library (any language) for a platform: it only has to export these functions.
 *
 * Values cross the boundary as plain data. Numbers, text and arrays of these are COPIED: a native that changes an array it was given does not change the array of the caller
 * (return the changed array instead). Byte buffers are passed BY REFERENCE: the caller keeps them in place for the call (the VM pins them), the native reads and writes the bytes
 * directly - no copy, so a framebuffer can be handed over at any size; the length is fixed. Objects and pointers cannot cross. Units are not carried.
 * A LAMBDA crosses as a handle of the host (FIRE_LAMBDA): the library may keep it and call it back through fire_host.call_lambda - during a call on the VM's thread it
 * runs at once (nested, with the real globals), from another thread it runs at the VM's next safe point. A handle stays valid until the program ends. An exception
 * of a lambda that runs during a call of the library goes to the caller of that call once the native has returned (call_lambda gives 2).
 * (The C++ wrapper - fire_pkg_wrapper.hpp - takes no lambdas: callbacks are for packages in C.)
 * Calls are serialized per library, but a native that calls a lambda back may be called again by it (on the same thread): the library is re-entrant there.
 */
#ifndef FIRE_PKG_ABI_H
#define FIRE_PKG_ABI_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum {
    FIRE_UNDEFINED = 0,
    FIRE_BOOL = 1,      /* v.i: 0 or 1 */
    FIRE_INT = 2,       /* v.i */
    FIRE_FLOAT = 3,     /* v.f */
    FIRE_CHAR = 4,      /* v.i: the code point */
    FIRE_STRING = 5,    /* v.p: UTF-16 (length UTF-16 code units, not zero terminated) */
    FIRE_ARRAY = 6,     /* v.p: `length` fire_val */
    FIRE_BUFFER = 7,    /* v.p: `length` bytes; an argument: the caller's memory (writable); a result: copied */
    FIRE_LAMBDA = 8,    /* v.i: a handle of the host; `length`: its number of parameters (an argument only) */
    FIRE_WORDS = 9,     /* v.p: `length` machine words of 64 bits (`word a[]` of the VM, SPEC 8.10); an argument: the caller's memory (writable); a result: copied */
    FIRE_WORD = 10      /* v.i: the 64 bits of a `word` */
};

typedef struct fire_val {
    int32_t kind;
    int32_t reserved;   /* 0 */
    int64_t length;     /* (64 bits since version 2: an array, a buffer or a text may have more than 2147483647 elements) */
    union { int64_t i; double f; const void* p; } v;
} fire_val;

/* The version a library must speak (fire_pkg_abi_version): the host refuses one of another version instead of misreading its values. 2: `length` of fire_val has 64 bits. */
#define FIRE_PKG_ABI_VERSION 2

/* A window that a package draws into itself (the scene3d package: a camera's pictures straight from the GPU, docs/graphics/3d.md "DirectDrawing"). The host (or, in a native build, the
 * windows bridge) gives the package the native handles of the window: what Vulkan (or another API) needs to make a surface for it. */
#ifndef FIRE_NATIVE_WINDOW_DEFINED
#define FIRE_NATIVE_WINDOW_DEFINED 1
enum { FIRE_NATIVE_NONE = 0, FIRE_NATIVE_WIN32 = 1, FIRE_NATIVE_X11 = 2, FIRE_NATIVE_WAYLAND = 3, FIRE_NATIVE_METAL = 4, FIRE_NATIVE_DCOMP = 5 };
typedef struct fire_native_window {
    int32_t kind;            /* FIRE_NATIVE_*: WIN32 a = HINSTANCE, b = HWND; X11 a = Display*, id = Window; WAYLAND a = wl_display*, b = wl_surface*; METAL b = CAMetalLayer*; DCOMP a = fire_dcomp_bridge*, b = HWND */
    int32_t width, height;   /* the size of the window in pixels */
    int32_t vsync;           /* the window's VSync */
    void* a;
    void* b;
    uint64_t id;
} fire_native_window;
/* The presenter of a package. The host calls it on the thread of the window, instead of showing the framebuffer: op 1 shows a picture - the package's, with the framebuffer's
 * pixels (width x height, R,G,B,A) laid over it where their alpha is not 0; op 0: let go of the window (it closes, or shows the framebuffer again). 1: shown; 0: it cannot -
 * the host shows the framebuffer itself, and does not ask again until the presenter is attached anew. */
typedef int32_t (*fire_present_fn)(void* ctx, int32_t op, const fire_native_window* window, const uint32_t* pixels, int32_t width, int32_t height);
/* FIRE_NATIVE_DCOMP (Windows, DirectComposition: docs/spec/UI_PLATFORM.md, part 4.4): the window shows a swap chain of DirectComposition - a package does not draw into the
 * HWND (b) but into the window's picture, a texture of D3D11 shared with it (a: a fire_dcomp_bridge): `texture` gives the handle of that picture at width x height
 * (R8G8B8A8; a shared handle of the kind D3D11_TEXTURE_KMT - made anew for another size, NULL: it cannot), the package draws into it and waits until it is done,
 * then `present` shows it (1: shown). `luid` is the adapter of D3D11 (the package's GPU must be the same); `premultiplied`: the window shows what lies behind it -
 * the picture is premultiplied by its alpha. */
typedef struct fire_dcomp_bridge {
    int32_t size;
    uint32_t luidLow; int32_t luidHigh;
    int32_t premultiplied;
    void* (*texture)(struct fire_dcomp_bridge* bridge, int32_t width, int32_t height);
    int32_t (*present)(struct fire_dcomp_bridge* bridge);
} fire_dcomp_bridge;
#endif

/* What the host decides, for natives that need it (the io package): which paths a script may touch and where the console goes. The host hands this structure to the library with
 * fire_pkg_set_host; every function may be null (then: everything is allowed, the console does nothing). They are called on the thread of the VM that called the native. */
typedef struct fire_host {
    int32_t size;                                                                                       /* sizeof(fire_host) */
    int32_t (*io_allow)(const char* path_utf8, int32_t access, char* reason, int32_t reason_size);    /* access bits: 1 read, 2 write, 4 delete, 8 list; 1 = allowed, 0 = refused (+ reason) */
    int32_t (*std_read)(int32_t stream, uint8_t* buffer, int32_t count);                              /* stream 0; bytes read, 0 at the end, < 0 error */
    int32_t (*std_write)(int32_t stream, const uint8_t* buffer, int32_t count);                       /* stream 1 output, 2 error; < 0 error */
    int32_t (*std_flush)(int32_t stream);
    /* The devices of the host (the device manager of the editor, its drivers, the packet trace): the natives of the devices package have no drivers of their own in the VM, they use these.
     * A device is a handle of the host; `size` tells which of these the host has (all of them from here on, or none). Received data is collected by the host (its drivers deliver on their own
     * threads): dev_poll takes the next packet. */
    int32_t (*dev_refresh)(int32_t fast_scan);
    int32_t (*dev_count)(void);
    int32_t (*dev_handle_at)(int32_t index);                                      /* -1: none */
    int32_t (*dev_identifier)(int32_t handle, char* buffer, int32_t size);       /* the length of the identifier (UTF-8), -1: no such device */
    int32_t (*dev_default)(void);                                                 /* the handle of the default device, -1: none */
    int32_t (*dev_manager_shared)(void);                                          /* 1: the manager belongs to the host and stays after the program */
    int32_t (*dev_shared)(int32_t handle);
    int32_t (*dev_availability)(int32_t handle);                                  /* 0 unavailable, 1 unchecked, 2 available */
    int32_t (*dev_test_availability)(int32_t handle);
    int32_t (*dev_connected)(int32_t handle);
    int32_t (*dev_port_name)(int32_t handle, char* buffer, int32_t size);
    int32_t (*dev_connect)(int32_t handle);                                       /* 1: connected */
    void (*dev_disconnect)(int32_t handle);
    int32_t (*dev_write)(int32_t handle, const uint8_t* data, int32_t count);     /* 1: sent */
    int32_t (*dev_send_command)(int32_t handle, const char* text_utf8);           /* a line: the text and a line ending in the encoding of the device; 1: sent */
    int32_t (*dev_poll)(int32_t handle, uint8_t* buffer, int32_t size);           /* the next received packet: its length (taken if it fits, else kept), -1: none */
    /* The network (the net package): may the script talk to this host and port? access bits: 1 connect (also: send a datagram), 2 listen (also: bind a UDP socket), 4 resolve a name
     * (port 0); 1 = allowed, 0 = refused (+ reason). A host that is older than this field has a smaller `size`: then everything is allowed. */
    int32_t (*net_allow)(const char* host_utf8, int32_t port, int32_t access, char* reason, int32_t reason_size);
    /* The windows of the host (the scene3d package, DirectDrawing): the windows that show the framebuffer `framebuffer` (an id of the graphics bridge) call `present` from now on
     * instead of showing it (1: the framebuffer exists); win_detach ends that (only for the same ctx). Called on the thread of the VM; `present` is called on the window's. */
    int32_t (*win_attach)(int32_t framebuffer, fire_present_fn present, void* ctx);
    void (*win_detach)(int32_t framebuffer, void* ctx);
    /* Lambdas (FIRE_LAMBDA): calls the lambda `handle` with `argc` arguments - on the VM's thread at once, from another thread at the VM's next safe point (0: queued).
     * On the VM's thread: 0: it ran; 2: it threw during a call of this library that the program waits for (SPEC 8.1.4) - the VM keeps the exception and throws it
     * at that call when the native has returned: the native should stop calling lambdas (the VM does not run them any more: 2 again), clean up and return as
     * usual; 1: it did not run, or it threw where nobody waits for it (a service, an idle turn) - the VM reported it. The arguments are copied before it returns. */
    int32_t (*call_lambda)(int64_t handle, const fire_val* args, int32_t argc);
    /* From any thread: the VM calls fire_pkg_service of the library at its next safe point, on its thread (a package with a thread of its own: the windows' managers). */
    void (*request_service)(void);
    /* From any thread: adds (negative: removes) holds on the end of the program - it waits at its end, serving what is posted to it, until they are gone. */
    void (*hold)(int32_t delta);
    /* The link of a program that is debugged to the simulation of the editor (native/abi/fire_sim_link.h): puts a record of FIRE_SIM_RECORD bytes on its way, never waits; the
     * host writes the time into it. 1: taken; 0: there is no link (count 0 only asks). Any thread. */
    int32_t (*sim_send)(const uint8_t* record, int32_t count);
    /* ... and the other way: the next record the simulation has sent for the device `device` (FIRE_SIM_GPIO, FIRE_SIM_I2C, FIRE_SIM_SPI), FIRE_SIM_RECORD bytes: 1 there was one, 0 none.
     * sim_now: the time of the program in microseconds, as the records have it. Any thread. */
    int32_t (*sim_take)(int32_t device, uint8_t* record, int32_t size);
    int64_t (*sim_now)(void);
    /* A linked input is read: in lockstep (FIRE_SIM_STEP) this waits until the circuits have reached this moment, a quarter of a second at most, and what they did with the input is
     * there to take. 1: they have; 0: there is no lockstep, or they did not come in time. Any thread. */
    int32_t (*sim_reach)(void);
    /* The callback of an event (a window's) that nobody waits for: like call_lambda, on the VM's thread only, but when the lambda waits (Sleep, await) the call returns
     * and the lambda goes on later - at a wait of the program or at group_run, the switch point of a loop that runs again and again (Tick). -1: the VM does not
     * do it here (another thread, inside a callback of this kind): call_lambda then. */
    int32_t (*group_call)(int64_t handle, const fire_val* args, int32_t argc);
    void (*group_run)(void);
    /* A wait of a native on the VM's thread (the pacing of a window's frames): up to `ms` milliseconds or until `pred(ctx)` is not 0 (NULL: only the time), and the
     * other threads of the program run meanwhile. The library must not hold its lock. 0: not here (another thread, or nobody
     * else to run): the native waits its own way. With `ms` 0 it only asks whether this is the main program. */
    int32_t (*wait)(int32_t (*pred)(void*), void* ctx, int64_t ms);
    /* The native is going to stand in a call of the system (`on` 1: a frame that waits for the screen) and is back from it (0): the other threads of the program run meanwhile. Between
     * the two it may call the host. Going away the library may hold its lock, coming back it must not: a thread that has the VM may be waiting for it. 0: not here (another
     * thread, nobody else to run) - then there is no call with 0 either. */
    int32_t (*away)(int32_t on);
} fire_host;

/* A record of the simulation link, little-endian: 0 kind (FIRE_SIM_*), 1 device, 2 line, 3 how the line is set up (0 not, 1 input, 2 output, 3 output with an open drain,
 * 4 output with PWM), 4 bit 0: what the program drives, bit 1: the level on the line, 5 pull of the program (0 none, 1 up, 2 down), 6 bit 0: changes before it were left
 * out, 7 -, 8 i64 the time of the program in microseconds (without the time it stood in the debugger), 16 u32 PWM frequency in mHz, 20 u32 duty in 1e-9. The records of
 * the time (TIME, HALT, GO, END) have at 16 the i64 clock of the machine in microseconds (monotonic) instead.
 * The simulation sends back what its circuits do with a line that is linked: INPUT - 4 bit 0 the level, bit 1: nothing outside of the chip holds the line (its own pull
 * resistor decides), bit 2: the circuit works against the output (the line has the level of bit 0 all the same), bit 3: the line is not linked any more -, and VALUE, what a
 * converter on the simulated I2C bus measures: 2 its address, 3 the channel, 4 its bits, 16 u32 the number. 8 is the time of the program at which it was so.
 * The buses: the program sends REGISTER - it wrote a register of a device on the simulated I2C bus: 2 the address, 3 the register, 4 the byte - and BYTES - a transfer to the
 * simulated SPI device: 16 u32 the last four bytes sent since the start, the last one lowest, as a chain of shift registers holds them. The lines of an INPUT for the SPI device
 * are the bits of its answer: 0 to 7 the first byte of a transfer, 8 to 15 the second one, ... THERE says what the circuits have at a bus: 2 the address, 3: 0 a device answers
 * there, 1 one will as soon as its first number (of the SPI device: its first INPUT) has come, 2 it is gone; the address 255: that was all; 4: 1 a device without registers (a port:
 * the expander of a text display), of which the program sends WRITTEN - every byte of a transfer to it: 2 the address, 3 how many, 4 bit 0: the first ones of a transfer, bit 1: the last
 * ones, 16 up to eight of them. For the SPI device it does so too when the circuits say THERE with the address 0 and 4: 1 (a display that hears it), besides BYTES.
 * Lockstep, off unless the simulation says STEP (4: 1 on, 0 off): the program sends ASK when it reads a linked input - 4 bit 0: it did not wait for the answer before this one any
 * longer, 16 u32 a number - and waits for REACHED, which has the same number, 4: 1 the circuits have reached the time of the ASK, 0 they could not; what they did comes before it. */
enum { FIRE_SIM_RECORD = 24 };
enum { FIRE_SIM_LINE = 1, FIRE_SIM_TIME = 2, FIRE_SIM_HALT = 3, FIRE_SIM_GO = 4, FIRE_SIM_END = 5, FIRE_SIM_INPUT = 6, FIRE_SIM_VALUE = 7,
       FIRE_SIM_REGISTER = 8, FIRE_SIM_BYTES = 9, FIRE_SIM_THERE = 10, FIRE_SIM_WRITTEN = 11,
       FIRE_SIM_ASK = 12, FIRE_SIM_REACHED = 13, FIRE_SIM_STEP = 14 };
enum { FIRE_SIM_HIGH = 1, FIRE_SIM_OPEN = 2, FIRE_SIM_AGAINST = 4, FIRE_SIM_GONE = 8 };
enum { FIRE_SIM_FIRST = 1, FIRE_SIM_LAST = 2 };
enum { FIRE_SIM_GPIO = 0, FIRE_SIM_I2C = 1, FIRE_SIM_SPI = 2 };

/* The entry points of a package library. A library (FIRE_LIBRARY, the wrapper forge generates) declares them as it defines them: exported from its DLL
 * (MSVC refuses a definition with __declspec(dllexport) after a declaration without it - C2375). */
#if defined(_WIN32) && defined(FIRE_LIBRARY)
#define FIRE_PKG_ENTRY __declspec(dllexport)
#else
#define FIRE_PKG_ENTRY
#endif
FIRE_PKG_ENTRY int fire_pkg_abi_version(void);                    /* FIRE_PKG_ABI_VERSION */
FIRE_PKG_ENTRY int fire_pkg_function_count(void);
FIRE_PKG_ENTRY const char* fire_pkg_function_name(int index);     /* the name that fire code calls, e.g. "__sk_read" */
FIRE_PKG_ENTRY int fire_pkg_function_arity(int index);
/* Optional: the host of the VM tells the library what it decides (see fire_host); the structure stays valid as long as the library is loaded. */
FIRE_PKG_ENTRY void fire_pkg_set_host(const fire_host* host);
/* Optional: a program has ended, the library stays loaded for the next one: forget what the program left behind (open streams, ...). */
FIRE_PKG_ENTRY void fire_pkg_reset(void);
/* Optional: what the library asked for with fire_host.request_service (its host services), on the VM's thread at a safe point. */
FIRE_PKG_ENTRY void fire_pkg_service(void);
/* Optional: a turn of a wait of the VM on the calling thread (Sleep, await, the end of the program): the library serves what this thread has of it meanwhile
 * (the windows it pumps read the system's events). */
FIRE_PKG_ENTRY void fire_pkg_idle(void);
/* Calls function `index`. Returns 0, then `*result` is the result; 1, then `error` holds a message (zero terminated, at most errorSize bytes) and the program stops with it;
 * or 2, then the native throws an exception of the program: `error` holds the name of the exception class, a line feed and the message (the VM constructs the class with the message).
 * Memory behind `*result` (text, array, buffer) belongs to the library and stays valid until the next call from the same thread: the caller copies it. */
FIRE_PKG_ENTRY int fire_pkg_call(int index, const fire_val* args, int argc, fire_val* result, char* error, int errorSize);

#ifdef __cplusplus
}
#endif

#endif
