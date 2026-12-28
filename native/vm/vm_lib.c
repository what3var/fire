/* fire VM in C: `Library` (docs/language/18-native-code.md, `__LibCall`) - a native library loaded while the program runs and its functions
 * by C signature. A native build generates a thunk per signature the program names; the VM calls by a signature it reads at
 * run time: the arguments are sorted into whole numbers (pointers, bool, char, int of every width - sign-extended to 64 bits) and floats (a float[32] as the
 * bits of a float in the low half of the register), and the function is called as one with 8 whole-number and 8 float parameters - on the calling
 * conventions where whole numbers and floats go in registers of their own, in order (System V x86-64, AArch64: what a C function of up to 8 parameters
 * reads is the same). Elsewhere (Windows x64: the registers by position) a signature is "not known" (Get says so). The rest of `__LibCall` - loading,
 * looking up, the shape of a signature, releasing a NativeHandle - is the runtime's libCall. A fire plugin (1 of a `.fireplugin` file or of a library with
 * one next to it, 5) is the VM's: its bytecode linked into the program (vm_plugin.c). */

#if (defined(__x86_64__) && !defined(_WIN32)) || defined(__aarch64__)
#define VM_LIB_CALLS 1
#endif

/* (the runtime's libCall asks the program for a thunk by signature: the VM has none - it calls by itself, vmLibCall) */
FireLibThunk fire_libThunk(const char* signature) { (void)signature; return NULL; }

typedef struct VmLibType { char base; int width; int depth; } VmLibType;   /* base: b(ool) i(nt) f(loat) c(har) s(tring) v(oid) */
static bool vmLibType(const char** p, VmLibType* t) {
    const char* s = *p;
    const char* name = s;
    size_t len;
    t->width = -1; t->depth = 0;
    while (*s >= 'a' && *s <= 'z') s++;
    len = (size_t)(s - name);
    if (*s == '[') { t->width = (int)strtol(s + 1, (char**)&s, 10); if (*s == ']') s++; }
    while (*s == '*') { t->depth++; s++; }
    *p = s;
    if (len == 4 && !memcmp(name, "bool", 4)) t->base = 'b';
    else if (len == 3 && !memcmp(name, "int", 3)) t->base = 'i';
    else if (len == 5 && !memcmp(name, "float", 5)) t->base = 'f';
    else if (len == 4 && !memcmp(name, "char", 4)) t->base = 'c';
    else if (len == 6 && !memcmp(name, "string", 6)) t->base = 's';
    else if (len == 4 && !memcmp(name, "void", 4)) t->base = 'v';
    else return false;
    return true;
}

#ifdef VM_LIB_CALLS
typedef int64_t (*VmLibI)(int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, double, double, double, double, double, double, double, double);
typedef double (*VmLibF)(int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, int64_t, double, double, double, double, double, double, double, double);
static double vmLibFloatBits(float f) { double d = 0; uint32_t b; memcpy(&b, &f, 4); { uint64_t w = b; memcpy(&d, &w, 8); } return d; }
static int64_t vmLibNarrow(int64_t x, const VmLibType* t) {
    if (t->base == 'b') return x != 0;
    if (t->base == 'c') return (int64_t)(uint16_t)x;
    switch (t->width) { case 8: return (int8_t)x; case 16: return (int16_t)x; case 32: return (int32_t)x; default: return x; }
}

/* Calls `f` with the C signature `text` (without white space, valid) and `count` arguments. */
static Value vmLibInvoke(void* f, const char* text, const Value* items, int count, Value release, OwnList* list) {
    const char* s = text;
    VmLibType ret, ps[8];
    int n = 0, i, ni = 0, nf = 0;
    int64_t iv[8] = {0};
    double fv[8] = {0};
    ExternString strs[8];
    ExternPtr ptrs[8];
    Value result;
    if (!vmLibType(&s, &ret) || *s++ != '(') return fireError("LibraryException", "The signature of a native function is not known to this native build.");
    while (*s && *s != ')' && n < 8) {
        if (!vmLibType(&s, &ps[n])) break;
        if (!(ps[n].base == 'v' && ps[n].depth == 0)) n++;
        if (*s == ',') s++;
    }
    if (count != n) {
        char t[160];
        snprintf(t, sizeof t, "The function expects %d argument(s), got %d.", n, count);
        return fireError("ArgumentException", t);
    }
    memset(strs, 0, sizeof strs);
    memset(ptrs, 0, sizeof ptrs);
    for (i = 0; i < n; i++) {
        Value v = items[i];
        if (ps[i].depth > 0) { externPtrInit(&ptrs[i], v); iv[ni++] = (int64_t)(intptr_t)ptrs[i].raw; }
        else if (ps[i].base == 's') { externStringInit(&strs[i], v); iv[ni++] = (int64_t)(intptr_t)strs[i].p; }
        else if (ps[i].base == 'f') fv[nf++] = ps[i].width == 32 ? vmLibFloatBits((float)externFloat(v)) : externFloat(v);
        else iv[ni++] = vmLibNarrow(externInt(v), &ps[i]);
        if (g_unwind.active) break;
    }
    if (!g_unwind.active) {
        if (ret.depth == 0 && ret.base == 'f') {
            double d = ((VmLibF)f)(iv[0], iv[1], iv[2], iv[3], iv[4], iv[5], iv[6], iv[7], fv[0], fv[1], fv[2], fv[3], fv[4], fv[5], fv[6], fv[7]);
            if (ret.width == 32) { uint64_t w; uint32_t b; float x; memcpy(&w, &d, 8); b = (uint32_t)w; memcpy(&x, &b, 4); d = x; }
            result = Float((Real)d);
        } else {
            int64_t r = ((VmLibI)f)(iv[0], iv[1], iv[2], iv[3], iv[4], iv[5], iv[6], iv[7], fv[0], fv[1], fv[2], fv[3], fv[4], fv[5], fv[6], fv[7]);
            if (ret.depth > 0) result = VM_PTRV(r);
            else switch (ret.base) {
                case 'v': result = Undef(); break;
                case 'b': result = Bool((r & 0xFF) != 0); break;
                case 'c': result = Char((uint32_t)(uint16_t)r); break;
                case 's': {
                    const char* p = (const char*)(intptr_t)r;
                    result = externResultString(p, list);
                    if (release.kind == K_Int && release.i && p) ((void (*)(void*))(intptr_t)release.i)((void*)p);
                    break;
                }
                default: result = IntNative(vmLibNarrow(r, &ret)); break;
            }
        }
    } else result = Undef();
    for (i = n; i-- > 0;) { if (ps[i].depth > 0) externPtrFree(&ptrs[i]); else if (ps[i].base == 's') externStringFree(&strs[i]); }
    return result;
}

/* `__LibCall(4, fn, signature, args, release)`: calls the function. */
static Value vmLibCall(Value fn, Value sig, Value args, Value release, OwnList* list) {
    char text[256];
    Arr* a = args.kind == K_Array ? arrOf(args) : NULL;
    if (!fire_libSigNorm(sig, text, sizeof text) || fire_libSigArity(text) < 0) return fireError("LibraryException", "The signature of a native function is not known to this native build.");
    return vmLibInvoke(fn.kind == K_Int ? (void*)(intptr_t)fn.i : NULL, text, a ? arrItems(a) : NULL, a ? arrCountInt(a) : 0, release, list);
}
#endif

/* `extern string __HostCommand()` without a library: the next command of the host that runs the program (spark's live view, LiveSession: one line on the
 * program's standard input; "" when none has come). Never waits: POSIX polls stdin. Windows looks how much a pipe holds (PeekNamedPipe) and reads only that;
 * where a pipe cannot be looked into (Wine's pipes of the host system) or stdin is a console, a thread of its own reads it from the first call on and the
 * call takes what it has read; a file is read as it is. */
#if !defined(_WIN32)
#include <poll.h>
#include <unistd.h>
#endif
static char g_vmHostCmd[4096];
static size_t g_vmHostCmdLen;
#if defined(_WIN32)
static int g_vmHostCmdMode = -1;   /* 0 nothing to read, 1 PeekNamedPipe, 2 a reader thread, 3 a file */
static CRITICAL_SECTION g_vmHostCmdLock;
static char g_vmHostCmdIn[4096];
static size_t g_vmHostCmdInLen;
static DWORD WINAPI vmHostCmdReader(LPVOID arg) {
    HANDLE in = (HANDLE)arg;
    char chunk[512];
    for (;;) {
        DWORD got = 0, i;
        if (!ReadFile(in, chunk, sizeof chunk, &got, NULL) || got == 0) return 0;
        for (;;) {
            EnterCriticalSection(&g_vmHostCmdLock);
            i = (DWORD)(sizeof g_vmHostCmdIn - g_vmHostCmdInLen);
            if (i >= got) { memcpy(g_vmHostCmdIn + g_vmHostCmdInLen, chunk, got); g_vmHostCmdInLen += got; LeaveCriticalSection(&g_vmHostCmdLock); break; }
            LeaveCriticalSection(&g_vmHostCmdLock);
            Sleep(5);   /* (the program has not taken what came before: the host waits like on a full pipe) */
        }
    }
}
#endif
/* What stdin has now without waiting into `to` (at most `cap`): the bytes read, 0 when there are none (or it has ended). */
static size_t vmHostCmdRead(char* to, size_t cap) {
#if defined(_WIN32)
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    DWORD avail = 0, got = 0;
    if (g_vmHostCmdMode < 0) {
        DWORD type = in == NULL || in == INVALID_HANDLE_VALUE ? FILE_TYPE_UNKNOWN : GetFileType(in);
        g_vmHostCmdMode = 0;
        if (type == FILE_TYPE_DISK) g_vmHostCmdMode = 3;
        else if (type == FILE_TYPE_PIPE && PeekNamedPipe(in, NULL, 0, NULL, &avail, NULL)) g_vmHostCmdMode = 1;
        else if (type == FILE_TYPE_PIPE || type == FILE_TYPE_CHAR) {
            HANDLE t;
            InitializeCriticalSection(&g_vmHostCmdLock);
            t = CreateThread(NULL, 64 * 1024, vmHostCmdReader, (LPVOID)in, 0, NULL);
            if (t) { CloseHandle(t); g_vmHostCmdMode = 2; }
        }
    }
    switch (g_vmHostCmdMode) {
        case 1:
            if (!PeekNamedPipe(in, NULL, 0, NULL, &avail, NULL) || avail == 0) return 0;
            if (avail > cap) avail = (DWORD)cap;
            return ReadFile(in, to, avail, &got, NULL) ? (size_t)got : 0;
        case 2: {
            size_t n;
            EnterCriticalSection(&g_vmHostCmdLock);
            n = g_vmHostCmdInLen < cap ? g_vmHostCmdInLen : cap;
            memcpy(to, g_vmHostCmdIn, n);
            memmove(g_vmHostCmdIn, g_vmHostCmdIn + n, g_vmHostCmdInLen - n);
            g_vmHostCmdInLen -= n;
            LeaveCriticalSection(&g_vmHostCmdLock);
            return n;
        }
        case 3: return ReadFile(in, to, (DWORD)cap, &got, NULL) ? (size_t)got : 0;
        default: return 0;
    }
#else
    struct pollfd pfd;
    ssize_t got;
    pfd.fd = 0; pfd.events = POLLIN; pfd.revents = 0;
    if (poll(&pfd, 1, 0) <= 0 || !(pfd.revents & (POLLIN | POLLHUP))) return 0;
    got = read(0, to, cap);
    return got > 0 ? (size_t)got : 0;
#endif
}
static Value vmHostCommand(OwnList* list) {
    for (;;) {
        char* nl = g_vmHostCmdLen ? (char*)memchr(g_vmHostCmd, '\n', g_vmHostCmdLen) : NULL;
        size_t got;
        if (nl) {
            size_t n = (size_t)(nl - g_vmHostCmd);
            Value v;
            *nl = 0;
            if (n > 0 && g_vmHostCmd[n - 1] == '\r') g_vmHostCmd[n - 1] = 0;
            v = strFromUtf8(g_vmHostCmd, list);
            memmove(g_vmHostCmd, nl + 1, g_vmHostCmdLen - n - 1);
            g_vmHostCmdLen -= n + 1;
            return v;
        }
        if (g_vmHostCmdLen == sizeof g_vmHostCmd) g_vmHostCmdLen = 0;   /* (a line longer than the buffer: dropped) */
        got = vmHostCmdRead(g_vmHostCmd + g_vmHostCmdLen, sizeof g_vmHostCmd - g_vmHostCmdLen);
        if (got == 0) return strFromUtf8("", list);
        g_vmHostCmdLen += got;
    }
}

/* CallExtern: a function of a C library (`#extern "lib"` + `extern int f(int)`, SPEC 8.1) - by its signature, like Library. An
 * `inline c` function's body is C that only a native build has (ROADMAP 13.2): its call is a catchable ArgumentException, as the call of an `extern` without a
 * library. */
static Value vmCallExtern(VmProgram* p, const char* name, int argc, const Value* args, OwnList* list) {
    VmExtern* e = NULL;
    uint32_t i;
    char text[600];
    for (i = 0; i < p->nexterns; i++) if (p->externs[i].name == name) e = &p->externs[i];
    if (!e) { snprintf(text, sizeof text, "The extern function '%s' is not declared.", name); fatal(text); }
    if (!e->lib && !e->inlineC && argc == 0 && strcmp(name, "__HostCommand") == 0) return vmHostCommand(list);
    if (e->inlineC) {
        snprintf(text, sizeof text, "'%s' is an inline C function: it runs only in a native build (give the virtual machine an alternative with '#if native ... #else ... #endif').",
            e->displayName ? e->displayName : name);
        return fireError("ArgumentException", text);
    }
    if (!e->lib) {
        snprintf(text, sizeof text, "'%s' is declared extern, but not assigned to a native library with '#extern \"libName\"'.", name);
        return fireError("ArgumentException", text);
    }
    /* (the sandbox, docs/spec/SANDBOX.md: a function of any C library is what `Library.Call` is - of the category library; --sandbox loads none at all) */
    if (FIRE_UNLIKELY(g_vmSandbox || ((g_fireDeny & FIRE_CAP_BIT(FIRE_CAP_LIBRARY)) && !fireSandboxAllows(FIRE_CAP_LIBRARY)))) return fireSandboxDeny(FIRE_CAP_LIBRARY, name);
    if (FIRE_UNLIKELY(g_vmFrame) && !vmFrameLibrary(e->lib)) return fireSandboxDenyAbout(FIRE_CAP_LIBRARY, name, "a C library that the frame of the script does not list");
#ifdef VM_LIB_CALLS
    if (!e->fn) {
        void* h = fire_plat_dlopen(e->lib);
        if (!h) {
            const char* why = fire_plat_dlerror();
            snprintf(text, sizeof text, "Native library '%s' could not be loaded (for extern '%s', declared with '#extern \"%s\"'): %s", e->lib, name, e->lib, why ? why : "not found");
            fatal(text);
        }
        e->fn = fire_plat_dlsym(h, name);
        if (!e->fn) { snprintf(text, sizeof text, "Function '%s' was not found in '%s'.", name, e->lib); fatal(text); }
    }
    return vmLibInvoke(e->fn, e->signature, args, argc, Undef(), list);
#else
    (void)argc; (void)args; (void)list;
    vmUnsupported("extern functions on this machine", name);
#endif
}

/* fire plugins (vm_plugin.c) */
static int64_t vmPluginLoad(const char* path);
static bool vmPlEndsWith(const char* s, const char* tail);
static Value vmPluginLink(Vm* vm, int64_t handle, OwnList* list);
static Value vmPluginUnload(Vm* vm, int64_t handle, OwnList* list);
static Value vmPlText(const char* text, OwnList* list);
#define VM_PLUGIN_HANDLE(v) ((v).kind == K_Int && (v).i <= -1000)

/* `__LibCall(id, a, b, c, d)`. */
static Value vmLibraryCall(Vm* vm, uint32_t argc, const Value* a, OwnList* list) {
    Value u = Undef();
    Value b = argc > 2 ? a[2] : u, c = argc > 3 ? a[3] : u, d = argc > 4 ? a[4] : u;
    if (FIRE_UNLIKELY(g_fireDeny & FIRE_CAP_BIT(FIRE_CAP_LIBRARY)) && a[0].kind == K_Int && (a[0].i == 1 || a[0].i == 2 || a[0].i == 4) && !fireSandboxAllows(FIRE_CAP_LIBRARY))
        return fireSandboxDeny(FIRE_CAP_LIBRARY, a[0].i == 1 ? "Library.Load" : a[0].i == 2 ? "Library.Get" : "Library.Call");   /* (the sandbox, docs/spec/SANDBOX.md) */
    if (FIRE_UNLIKELY(g_vmFrame) && a[0].kind == K_Int && (a[0].i == 1 || a[0].i == 2 || a[0].i == 4)) {
        /* (the frame, vm_frame.c: a listed file; without one there is no handle and no address of a function to call) */
        char path[VM_FR_MAX];
        bool ok = g_vmFrLibrary;
        if (a[0].i == 1) { ok = a[1].kind == K_String && strOf(a[1])->length * 3 + 1 <= sizeof path; if (ok) { strToUtf8(a[1], path, sizeof path); ok = vmFrameLibrary(path); } }
        if (!ok) return fireSandboxDenyAbout(FIRE_CAP_LIBRARY, a[0].i == 1 ? "Library.Load" : a[0].i == 2 ? "Library.Get" : "Library.Call", "a library that the frame of the script does not list");
    }
    if (g_vmSandbox && a[0].kind == K_Int && a[0].i == 1) return Int(0);   /* (--sandbox: no library is loaded - Library.Load fails as for a missing one) */
    switch (a[0].kind == K_Int ? (int)a[0].i : 0) {
        case 1:
            /* (a fire plugin: its bytecode - the `.fireplugin` file, or the one next to the library) */
            if (a[1].kind == K_String) {
                char path[4096];
                int64_t h;
                strToUtf8(a[1], path, sizeof path);
                if ((h = vmPluginLoad(path)) != 0) return Int(h);
                if (vmPlEndsWith(path, ".fireplugin")) return Int(0);   /* (no such file: not the library next to it either) */
            }
            return libCall(a[0], a[1], b, c, d, list);
        case 2:
            if (VM_PLUGIN_HANDLE(a[1])) return Int(0);   /* (a fire plugin: no C functions) */
            return libCall(a[0], a[1], b, c, d, list);
        case 3: {
            char text[256];
            int n;
            if (!fire_libSigNorm(a[1], text, sizeof text) || (n = fire_libSigArity(text)) < 0) return Int(-1);
#ifdef VM_LIB_CALLS
            return Int(n);
#else
            return Int(-2);
#endif
        }
#ifdef VM_LIB_CALLS
        case 4: return vmLibCall(a[1], b, c, d, list);
#endif
        case 5: return VM_PLUGIN_HANDLE(a[1]) ? vmPluginLink(vm, a[1].i, list) : Undef();   /* (undefined: a C library) */
        case 8: return VM_PLUGIN_HANDLE(a[1]) ? vmPluginUnload(vm, a[1].i, list) : vmPlText("The library is no fire plugin: only a fire plugin can be unloaded.", list);
        default: return libCall(a[0], a[1], b, c, d, list);
    }
}
