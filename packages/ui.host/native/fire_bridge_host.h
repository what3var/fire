/* fire native bridge "ui.host": the host's side of the display of a program in another process (FIRE_DISPLAY_SHM, native/abi/fire_gfx_host.h - the
 * program's side; docs/spec/VM_C.md, "Programme im Fenster der IDE"; the port of spark's HostDisplayFile, the former src/fire.Tooling/HostDisplayFile.cs). One file
 * that both map: the program writes its pictures into it (a sequence number that is odd while it writes) and its mouse pointer, the host writes its
 * events into a ring in it. The layout (little-endian):
 *
 *   0  "FIRESHM1"   8 int32 version (1)   12 int32 header size (4096)   16 int32 slots of the ring   20 int32 size of a slot (128)   24 int64 bytes for a picture
 *  32 int64 eventWrite   40 int64 eventRead   48 int64 frameSeq   56 int32 width   60 int32 height   64 int32 window   68 int32 cursor   72 int32 pid
 *  76 int32 pictures dropped;   header size + k * slot size: an event;   header size + slots * slot size: the picture (width * height words R,G,B,A)
 *
 * POSIX: a file (in /dev/shm when there is one), mmap; Windows: CreateFileMapping/MapViewOfFile of a file that goes when the last handle closes.
 *
 *   __HostShmCreate(folder, slots, capacity)   a handle (> 0) or -1 (__HostShmError()); folder "": /dev/shm or the temporary folder
 *   __HostShmPath(h)                           the path of the file (FIRE_DISPLAY_SHM of the program)
 *   __HostShmTake(h, buffer)                   the newest picture into the byte buffer when there is one not taken yet and not being written: its sequence
 *                                              number (> 0); 0 none; -n: the buffer is too small, n bytes are needed
 *   __HostShmInfo(h, what)                     0 width, 1 height, 2 window, 3 cursor, 4 pid of the program, 5 pictures dropped, 6 events taken, 7 sequence
 *   __HostShmPost(h, ints, floats, text)       an event: ints [type, button, buttons, keyCode, modifiers, width, height, joystick, index, finger],
 *                                              floats [x, y, dx, dy, value, pressure]; false when the ring is full
 *   __HostShmClose(h)                          unmaps and removes the file */
#ifndef FIRE_BRIDGE_HOST_H
#define FIRE_BRIDGE_HOST_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#define FIRE_HOSTSHM_OK 1
#elif (defined(__unix__) || defined(__APPLE__)) && !defined(__EMSCRIPTEN__) && !defined(ESP_PLATFORM) && !defined(FIRE_PLATFORM_FREERTOS_H)
#include <errno.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#define FIRE_HOSTSHM_OK 1
#else
#define FIRE_HOSTSHM_OK 0
#endif

#define FIRE_HOSTSHM_HEADER 4096
#define FIRE_HOSTSHM_SLOT 128

typedef struct FireHostShm {
    unsigned char* base;
    size_t size;
    int slots;
    int64_t capacity;
    int64_t eventWrite;
    int64_t lastSeq;
    char path[1024];
#if defined(_WIN32)
    HANDLE file;
    HANDLE mapping;
#endif
} FireHostShm;

static FireHostShm** g_fireHostShm = NULL;
static size_t g_fireHostShmCount = 0;
static char g_fireHostShmError[512];

#if FIRE_HOSTSHM_OK
#if defined(__TINYC__) && (defined(__x86_64__) || defined(__i386__))
#define FIRE_HOSTSHM_FENCE() __asm__ __volatile__("mfence" : : : "memory")   /* (TinyCC has neither __sync_synchronize - `undefined symbol` at the link - nor MemoryBarrier) */
#elif defined(_WIN32)
#define FIRE_HOSTSHM_FENCE() MemoryBarrier()
#else
#define FIRE_HOSTSHM_FENCE() __sync_synchronize()
#endif
static int32_t fire_hshm_i32(FireHostShm* s, size_t off) { int32_t v; memcpy(&v, s->base + off, 4); return v; }
static int64_t fire_hshm_i64(FireHostShm* s, size_t off) { int64_t v; FIRE_HOSTSHM_FENCE(); memcpy(&v, s->base + off, 8); return v; }
static void fire_hshm_put32(FireHostShm* s, size_t off, int32_t v) { memcpy(s->base + off, &v, 4); }
static void fire_hshm_put64(FireHostShm* s, size_t off, int64_t v) { memcpy(s->base + off, &v, 8); FIRE_HOSTSHM_FENCE(); }
static void fire_hshm_putF(FireHostShm* s, size_t off, float v) { memcpy(s->base + off, &v, 4); }
#endif

static FireHostShm* fire_hshm_of(Value h) {
    if (h.kind != K_Int || h.i <= 0 || (size_t)h.i > g_fireHostShmCount) return NULL;
    return g_fireHostShm[h.i - 1];
}

static void fire_hshm_free(FireHostShm* s) {
#if FIRE_HOSTSHM_OK
#if defined(_WIN32)
    if (s->base) UnmapViewOfFile(s->base);
    if (s->mapping) CloseHandle(s->mapping);
    if (s->file && s->file != INVALID_HANDLE_VALUE) CloseHandle(s->file);   /* (FILE_FLAG_DELETE_ON_CLOSE: the file goes with the last handle) */
#else
    if (s->base) munmap(s->base, s->size);
    if (s->path[0]) unlink(s->path);
#endif
#endif
    free(s);
}

/* UTF-8 as a fire string */
static Value fire_hshm_str(const char* text, OwnList* list) {
    const unsigned char* t = (const unsigned char*)text;
    size_t n = strlen(text), i = 0, units = 0;
    Str* s;
    while (i < n) { unsigned c = t[i]; size_t len = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4; units += len == 4 ? 2 : 1; i += len; }
    s = allocStr((uint32_t)units, list);
    i = 0;
    units = 0;
    while (i < n) {
        unsigned c = t[i];
        uint32_t cp;
        size_t len = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        if (i + len > n) len = n - i;
        if (len == 1) cp = c;
        else if (len == 2) cp = ((c & 0x1F) << 6) | (t[i + 1] & 0x3F);
        else if (len == 3) cp = ((c & 0x0F) << 12) | ((t[i + 1] & 0x3F) << 6) | (t[i + 2] & 0x3F);
        else cp = ((c & 0x07) << 18) | ((t[i + 1] & 0x3F) << 12) | ((t[i + 2] & 0x3F) << 6) | (t[i + 3] & 0x3F);
        if (cp >= 0x10000) { cp -= 0x10000; strChars(s)[units++] = (fire_char16)(0xD800 + (cp >> 10)); strChars(s)[units++] = (fire_char16)(0xDC00 + (cp & 0x3FF)); }
        else strChars(s)[units++] = (fire_char16)cp;
        i += len;
    }
    return StrV(s);
}

static Value fire_hshm_Supported(void) { return Bool(FIRE_HOSTSHM_OK != 0); }

static Value fire_hshm_Error(OwnList* list) { return fire_hshm_str(g_fireHostShmError, list); }

static Value fire_hshm_Create(Value folder, Value slots, Value capacity) {
#if FIRE_HOSTSHM_OK
    FireHostShm* s;
    char dir[900];
    size_t total, i, slot = g_fireHostShmCount;
    unsigned long long tag;
    int n = slots.kind == K_Int && slots.i > 0 && slots.i <= 65536 ? (int)slots.i : 1024;
    int64_t cap = capacity.kind == K_Int && capacity.i > 0 ? capacity.i : (int64_t)3840 * 2160 * 4;
    dir[0] = 0;
    if (folder.kind == K_String && strOf(folder)->length > 0) strToUtf8(folder, dir, sizeof dir);
    s = (FireHostShm*)calloc(1, sizeof(FireHostShm));
    if (!s) { snprintf(g_fireHostShmError, sizeof g_fireHostShmError, "Out of memory."); return Int(-1); }
    s->slots = n;
    s->capacity = cap;
    total = (size_t)FIRE_HOSTSHM_HEADER + (size_t)n * FIRE_HOSTSHM_SLOT + (size_t)cap;
    s->size = total;
#if defined(_WIN32)
    {
        WCHAR wide[1100];
        LARGE_INTEGER length;
        if (!dir[0]) { DWORD m = GetTempPathA(sizeof dir, dir); if (m == 0 || m >= sizeof dir) strcpy(dir, "."); }
        tag = ((unsigned long long)GetTickCount64() << 16) ^ (unsigned long long)(uintptr_t)s;
        snprintf(s->path, sizeof s->path, "%s%sfire-display-%lu-%llx.shm", dir, (dir[strlen(dir) - 1] == '\\' || dir[strlen(dir) - 1] == '/') ? "" : "\\",
            (unsigned long)GetCurrentProcessId(), tag);
        MultiByteToWideChar(CP_UTF8, 0, s->path, -1, wide, 1100);
        s->file = CreateFileW(wide, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, CREATE_NEW,
            FILE_ATTRIBUTE_TEMPORARY | FILE_FLAG_DELETE_ON_CLOSE, NULL);
        if (s->file == INVALID_HANDLE_VALUE) { snprintf(g_fireHostShmError, sizeof g_fireHostShmError, "The display file '%s' could not be made (error %lu).", s->path, (unsigned long)GetLastError()); s->file = NULL; fire_hshm_free(s); return Int(-1); }
        length.QuadPart = (LONGLONG)total;
        if (!SetFilePointerEx(s->file, length, NULL, FILE_BEGIN) || !SetEndOfFile(s->file)) { snprintf(g_fireHostShmError, sizeof g_fireHostShmError, "The display file could not be made that big."); fire_hshm_free(s); return Int(-1); }
        s->mapping = CreateFileMappingW(s->file, NULL, PAGE_READWRITE, 0, 0, NULL);
        if (!s->mapping) { snprintf(g_fireHostShmError, sizeof g_fireHostShmError, "The display file could not be mapped (error %lu).", (unsigned long)GetLastError()); fire_hshm_free(s); return Int(-1); }
        s->base = (unsigned char*)MapViewOfFile(s->mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, total);
        if (!s->base) { snprintf(g_fireHostShmError, sizeof g_fireHostShmError, "The display file could not be mapped (error %lu).", (unsigned long)GetLastError()); fire_hshm_free(s); return Int(-1); }
    }
#else
    {
        int fd;
        struct timespec ts;
        void* base;
        if (!dir[0]) {
            struct stat st;
            const char* tmp = getenv("TMPDIR");
            if (stat("/dev/shm", &st) == 0 && S_ISDIR(st.st_mode) && access("/dev/shm", W_OK) == 0) strcpy(dir, "/dev/shm");
            else snprintf(dir, sizeof dir, "%s", tmp && *tmp ? tmp : "/tmp");
        }
        clock_gettime(CLOCK_REALTIME, &ts);
        tag = ((unsigned long long)ts.tv_nsec << 20) ^ (unsigned long long)ts.tv_sec ^ (unsigned long long)(uintptr_t)s;
        snprintf(s->path, sizeof s->path, "%s/fire-display-%ld-%llx.shm", dir, (long)getpid(), tag);
        fd = open(s->path, O_RDWR | O_CREAT | O_EXCL, 0600);
        if (fd < 0) { snprintf(g_fireHostShmError, sizeof g_fireHostShmError, "The display file '%s' could not be made: %s", s->path, strerror(errno)); s->path[0] = 0; fire_hshm_free(s); return Int(-1); }
        if (ftruncate(fd, (off_t)total) != 0) { snprintf(g_fireHostShmError, sizeof g_fireHostShmError, "The display file could not be made that big: %s", strerror(errno)); close(fd); fire_hshm_free(s); return Int(-1); }
        base = mmap(NULL, total, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        close(fd);
        if (base == MAP_FAILED) { snprintf(g_fireHostShmError, sizeof g_fireHostShmError, "The display file could not be mapped: %s", strerror(errno)); fire_hshm_free(s); return Int(-1); }
        s->base = (unsigned char*)base;
    }
#endif
    memcpy(s->base, "FIRESHM1", 8);
    fire_hshm_put32(s, 8, 1);
    fire_hshm_put32(s, 12, FIRE_HOSTSHM_HEADER);
    fire_hshm_put32(s, 16, n);
    fire_hshm_put32(s, 20, FIRE_HOSTSHM_SLOT);
    fire_hshm_put64(s, 24, cap);
    for (i = 0; i < g_fireHostShmCount; i++) if (!g_fireHostShm[i]) { slot = i; break; }
    if (slot == g_fireHostShmCount) {
        FireHostShm** grown = (FireHostShm**)realloc(g_fireHostShm, (g_fireHostShmCount + 1) * sizeof(FireHostShm*));
        if (!grown) { fire_hshm_free(s); snprintf(g_fireHostShmError, sizeof g_fireHostShmError, "Out of memory."); return Int(-1); }
        g_fireHostShm = grown;
        g_fireHostShmCount++;
    }
    g_fireHostShm[slot] = s;
    return Int((int64_t)slot + 1);
#else
    (void)folder; (void)slots; (void)capacity;
    snprintf(g_fireHostShmError, sizeof g_fireHostShmError, "This system has no shared memory for a display.");
    return Int(-1);
#endif
}

static Value fire_hshm_Path(Value h, OwnList* list) {
    FireHostShm* s = fire_hshm_of(h);
    return fire_hshm_str(s ? s->path : "", list);
}

static Value fire_hshm_Take(Value h, Value buffer) {
#if FIRE_HOSTSHM_OK
    FireHostShm* s = fire_hshm_of(h);
    Buf* b;
    int64_t seq, n;
    int32_t width, height;
    if (!s) return Int(0);
    b = bufferArg(buffer, "UI.Host.DisplayFile.TakeFrame");
    if (b == NULL) return Int(0);
    seq = fire_hshm_i64(s, 48);
    if (seq == s->lastSeq || (seq & 1) != 0) return Int(0);
    width = fire_hshm_i32(s, 56);
    height = fire_hshm_i32(s, 60);
    n = (int64_t)width * height * 4;
    if (width <= 0 || height <= 0 || n > s->capacity) return Int(0);
    if ((int64_t)b->length < n) return Int(-n);
    memcpy(bufBytes(b), s->base + FIRE_HOSTSHM_HEADER + (size_t)s->slots * FIRE_HOSTSHM_SLOT, (size_t)n);
    if (fire_hshm_i64(s, 48) != seq) return Int(0);   /* (written meanwhile: the next look takes the new one) */
    s->lastSeq = seq;
    return Int(seq);
#else
    (void)h; (void)buffer;
    return Int(0);
#endif
}

static Value fire_hshm_Info(Value h, Value what) {
#if FIRE_HOSTSHM_OK
    FireHostShm* s = fire_hshm_of(h);
    int64_t w = what.kind == K_Int ? what.i : -1;
    if (!s) return Int(0);
    if (w == 0) return Int(fire_hshm_i32(s, 56));
    if (w == 1) return Int(fire_hshm_i32(s, 60));
    if (w == 2) return Int(fire_hshm_i32(s, 64));
    if (w == 3) return Int(fire_hshm_i32(s, 68));
    if (w == 4) return Int(fire_hshm_i32(s, 72));
    if (w == 5) return Int(fire_hshm_i32(s, 76));
    if (w == 6) return Int(fire_hshm_i64(s, 40));
    if (w == 7) return Int(fire_hshm_i64(s, 48));
    return Int(0);
#else
    (void)h; (void)what;
    return Int(0);
#endif
}

static Value fire_hshm_Post(Value h, Value ints, Value floats, Value text) {
#if FIRE_HOSTSHM_OK
    FireHostShm* s = fire_hshm_of(h);
    size_t o;
    int k;
    char utf8[128];
    int64_t read;
    if (!s) return Bool(false);
    read = fire_hshm_i64(s, 40);
    if (s->eventWrite - read >= s->slots) return Bool(false);
    o = FIRE_HOSTSHM_HEADER + (size_t)(s->eventWrite % s->slots) * FIRE_HOSTSHM_SLOT;
    memset(s->base + o, 0, FIRE_HOSTSHM_SLOT);
    if (ints.kind == K_Array) {
        Arr* a = arrOf(ints);
        for (k = 0; k < 9 && (uint32_t)k < a->length; k++) fire_hshm_put32(s, o + (size_t)k * 4, (int32_t)arrItems(a)[k].i);
        if (a->length > 9) { int64_t finger = arrItems(a)[9].i; memcpy(s->base + o + 64, &finger, 8); }
    }
    if (floats.kind == K_Array) {
        Arr* a = arrOf(floats);
        for (k = 0; k < 6 && (uint32_t)k < a->length; k++) fire_hshm_putF(s, o + 36 + (size_t)k * 4, (float)toR(arrItems(a)[k]));
    }
    if (text.kind == K_String && strOf(text)->length > 0) {
        size_t n, cut;
        strToUtf8(text, utf8, sizeof utf8);
        n = strlen(utf8);
        cut = n > 31 ? 31 : n;
        while (cut > 0 && cut < n && ((unsigned char)utf8[cut] & 0xC0) == 0x80) cut--;   /* (a whole character) */
        memcpy(s->base + o + 72, utf8, cut);
    }
    s->eventWrite++;
    fire_hshm_put64(s, 32, s->eventWrite);
    return Bool(true);
#else
    (void)h; (void)ints; (void)floats; (void)text;
    return Bool(false);
#endif
}

static Value fire_hshm_Close(Value h) {
    FireHostShm* s = fire_hshm_of(h);
    if (!s) return Bool(false);
    g_fireHostShm[h.i - 1] = NULL;
    fire_hshm_free(s);
    return Bool(true);
}

static void fire_hshm_reset(void) {
    size_t i;
    for (i = 0; i < g_fireHostShmCount; i++) if (g_fireHostShm[i]) { fire_hshm_free(g_fireHostShm[i]); g_fireHostShm[i] = NULL; }
}

#endif
