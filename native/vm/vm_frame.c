/* fire VM in C: the frame of a run (docs/spec/SANDBOX.md "The frame", docs/spec/AUTOMATION.md section 4) - `fire run --frame=<file>`: which folders the program
 * may write and read, which hosts it may talk to, which programs it may start, which variables of the environment it sees and which native libraries run. What the
 * file does not list is denied with a SandboxException that names the entry that is missing.
 *
 * The file (UTF-8), made by forge outside of what the program may write; a line is a word, a space and a value to its end:
 *
 *   fire-frame 1             the first line
 *   solution <folder>        may be read, written and deleted in, but for what is protected by its name: .git, .hg, .svn, *.fireproj, *.firesln, fire.native.json
 *   temp <folder>            the same, nothing protected; TMPDIR, TEMP and TMP of the program are it
 *   protect <path>           not to be written, though in a solution (automation/)
 *   hide <path>              neither read nor written, whatever else holds it (trust.json and the secrets of the user, when `read` has the home folder)
 *   write <path>             a file or folder that may be written, deleted and read; a protected path only when the entry is itself protected (exactly this path)
 *   read <path>              may be read
 *   network <host>:<port>    may be connected to (listening is never allowed)
 *   run <file>               the program, by its full path; the program names it by that path or by its name
 *   env <name>               a variable besides the usual ones
 *   native <file>            a library with natives, by its full path (the standard packages that ask the host, and those a script lists)
 *
 * Paths are absolute. An unknown word, a relative path or a system that cannot resolve links: the program does not run - never without its frame.
 *
 * A path is compared after its links are followed (vmFrResolve), so neither `..` nor a link leads out. Between the look and the use nothing of the program can
 * change the folders: under a frame the natives that touch files run one at a time (vmFrameAlone). The frame is no sandbox of the system: it lives in this process, a
 * program that was started and a library of a third party that was listed have all rights of the user. */

enum { VM_FR_SOLUTION, VM_FR_TEMP, VM_FR_WRITE, VM_FR_READ, VM_FR_PROTECT, VM_FR_HIDE, VM_FR_RUN, VM_FR_NATIVE, VM_FR_NETWORK, VM_FR_ENV, VM_FR_KINDS };
typedef struct VmFrEntry {
    uint8_t kind;
    bool isProtected;       /* a write entry on a protected path */
    char* given;            /* as the file has it */
    char* path;             /* resolved (the kinds with a path) */
    char* own;              /* the same with a link as the last part not followed: the place itself, which the program could put something else into */
} VmFrEntry;
static bool g_vmFrame = false;            /* a frame is set: it stays for the life of the process */
static VmFrEntry* g_vmFr = NULL;
static uint32_t g_vmFrCount = 0;
static char** g_vmFrHidden = NULL;        /* the names of the variables taken away */
static uint32_t g_vmFrHiddenCount = 0;
static bool g_vmFrLibrary = false;        /* a listed library was loaded by the program itself (Library.Load): its functions may be called */

#if defined(_WIN32)
#define VM_FR_SEP '\\'
#define VM_FR_FOLD 1
#elif defined(__APPLE__)
#define VM_FR_SEP '/'
#define VM_FR_FOLD 1
#else
#define VM_FR_SEP '/'
#define VM_FR_FOLD 0
#endif
#define VM_FR_MAX 4096
/* vmFrResolve: the path went through a link that is itself protected (.git -> gitdir/) - where it leads to has no such name */
static FIRE_TLS bool g_vmFrVia = false;
static bool vmFrProtected(const char* path);

static char* vmFrDup(const char* s) { size_t n = strlen(s) + 1; char* r = (char*)fire_malloc(n); if (!r) outOfMemory(); memcpy(r, s, n); return r; }
static char vmFrLow(char c) { return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c; }
/* the same name, without the case of its ASCII letters (names that are protected, hosts, programs that are never started) */
static bool vmFrNameIs(const char* s, size_t n, const char* name) {
    size_t i;
    if (strlen(name) != n) return false;
    for (i = 0; i < n; i++) if (vmFrLow(s[i]) != vmFrLow(name[i])) return false;
    return true;
}

/* ---- paths: absolute, without `.`, `..` and links ---- */
#if defined(_WIN32)
typedef DWORD (WINAPI* VmFrFinalPathFn)(HANDLE, LPWSTR, DWORD, DWORD);
typedef int (WINAPI* VmFrCompareFn)(const wchar_t*, int, const wchar_t*, int, BOOL);
static VmFrFinalPathFn g_vmFrFinalPath = NULL;
static VmFrCompareFn g_vmFrCompare = NULL;
/* `n` bytes of two paths of this length are the same (as the file system compares names) */
static bool vmFrSame(const char* a, const char* b, size_t n) {
    wchar_t wa[VM_FR_MAX], wb[VM_FR_MAX];
    int na, nb;
    if (n == 0 || memcmp(a, b, n) == 0) return true;
    na = MultiByteToWideChar(CP_UTF8, 0, a, (int)n, wa, VM_FR_MAX);
    nb = MultiByteToWideChar(CP_UTF8, 0, b, (int)n, wb, VM_FR_MAX);
    return na > 0 && nb > 0 && g_vmFrCompare(wa, na, wb, nb, TRUE) == 2;   /* (CSTR_EQUAL) */
}
/* What a link (a symbolic link, a junction) points to on another computer? Opening it would send the name of the user there. true also when it cannot be read. */
static bool vmFrLinkIsRemote(const wchar_t* path) {
    union { char bytes[16384]; ULONG tag; } buf;
    DWORD got = 0;
    BOOL ok;
    const WORD* head;
    const wchar_t* target;
    size_t at, n;
    HANDLE h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | 0x00200000 /* FILE_FLAG_OPEN_REPARSE_POINT */, NULL);
    if (h == INVALID_HANDLE_VALUE) return true;
    ok = DeviceIoControl(h, 0x000900A8 /* FSCTL_GET_REPARSE_POINT */, NULL, 0, buf.bytes, sizeof buf.bytes, &got, NULL);
    CloseHandle(h);
    if (!ok || got < 20) return true;
    if (buf.tag != 0xA000000CUL && buf.tag != 0xA0000003UL) return false;   /* (no link: a file of OneDrive, an app - the system opens it as itself) */
    head = (const WORD*)(buf.bytes + 8);   /* the offset and the length of the substitute name, those of the print name */
    at = (buf.tag == 0xA000000CUL ? 20u : 16u) + head[0];
    n = head[1] / sizeof(wchar_t);
    if (at + head[1] > got) return true;
    target = (const wchar_t*)(buf.bytes + at);
    if (n >= 8 && _wcsnicmp(target, L"\\??\\UNC\\", 8) == 0) return true;
    return n >= 2 && (target[0] == L'\\' || target[0] == L'/') && (target[1] == L'\\' || target[1] == L'/');
}
/* The name the last part of `path` has in its folder (AUTOMA~1 -> automation); false: there is no such entry. */
static bool vmFrLongName(const wchar_t* path, wchar_t* name, size_t cap) {
    WIN32_FIND_DATAW f;
    HANDLE h = FindFirstFileW(path, &f);
    if (h == INVALID_HANDLE_VALUE) return false;
    FindClose(h);
    if (wcslen(f.cFileName) >= cap) return false;
    wcscpy(name, f.cFileName);
    return true;
}
static bool vmFrFinal(const wchar_t* path, wchar_t* out, size_t cap) {
    wchar_t buf[VM_FR_MAX + 8];
    DWORD n;
    HANDLE h = CreateFileW(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    n = g_vmFrFinalPath(h, buf, VM_FR_MAX, 0);
    CloseHandle(h);
    if (n == 0 || n >= VM_FR_MAX || n >= cap) return false;
    if (wcsncmp(buf, L"\\\\?\\", 4) == 0 && wcsncmp(buf + 4, L"UNC\\", 4) != 0) memmove(buf, buf + 4, (wcslen(buf + 4) + 1) * sizeof(wchar_t));
    wcscpy(out, buf);
    return true;
}
/* The path without links and short names. keepLast: a link as the last part stays itself (deleting takes the link away, not what it points to). false: it cannot be
 * told where it leads - a path of a device or of another computer that no entry has, a stream (`file:name`), a name Windows changes silently, a link into nothing. */
static bool vmFrResolve(const char* path, bool keepLast, char* out, size_t cap) {
    wchar_t* given = fire_plat_toWide(path);
    wchar_t full[VM_FR_MAX], real[VM_FR_MAX], last[1024];
    size_t root, n, i, start;
    DWORD got;
    bool gone = false;
    g_vmFrVia = false;
    if (!given) return false;
    got = GetFullPathNameW(given, VM_FR_MAX, full, NULL);
    free(given);
    if (got == 0 || got >= VM_FR_MAX) return false;
    for (i = 0; full[i]; i++) if (full[i] == L'/') full[i] = L'\\';
    if (((full[0] | 32) >= L'a' && (full[0] | 32) <= L'z') && full[1] == L':' && full[2] == L'\\') root = 3;
    else if (full[0] == L'\\' && full[1] == L'\\' && full[2] != L'?' && full[2] != L'.') {
        /* another computer: only below an entry that names it itself */
        char utf8[VM_FR_MAX];
        uint32_t k;
        fire_plat_toUtf8(full, -1, utf8, sizeof utf8);
        for (k = 0; k < g_vmFrCount; k++) {
            size_t m = g_vmFr[k].kind <= VM_FR_NATIVE ? strlen(g_vmFr[k].given) : 0;
            if (m > 2 && strlen(utf8) >= m && vmFrSame(utf8, g_vmFr[k].given, m)) break;
        }
        if (g_vmFrame && k == g_vmFrCount) return false;
        for (root = 2, i = 0; full[root] && i < 2; root++) if (full[root] == L'\\') i++;
    }
    else return false;
    for (i = root; full[i]; i++) if (full[i] == L':' || full[i] == L'*' || full[i] == L'?' || full[i] == L'"' || full[i] == L'<' || full[i] == L'>' || full[i] == L'|' || full[i] < 32) return false;
    n = wcslen(full);
    while (n > root && full[n - 1] == L'\\') full[--n] = 0;
    last[0] = 0;
    if (keepLast && n > root) {
        size_t s = n;
        while (s > root && full[s - 1] != L'\\') s--;
        if (n - s >= sizeof last / sizeof last[0]) return false;
        if (!vmFrLongName(full, last, sizeof last / sizeof last[0])) wcscpy(last, full + s);
        full[s] = 0;
        n = s;
        while (n > root && full[n - 1] == L'\\') full[--n] = 0;
    }
    /* part by part from the root: no link to another computer is opened; what is not there any more is kept as it is written */
    start = n;
    for (i = root; i < n && !gone; ) {
        size_t end = i;
        wchar_t keep;
        DWORD a;
        while (end < n && full[end] != L'\\') end++;
        keep = full[end];
        full[end] = 0;
        a = GetFileAttributesW(full);
        if (a == INVALID_FILE_ATTRIBUTES) {
            DWORD e = GetLastError();
            if (e != ERROR_FILE_NOT_FOUND && e != ERROR_PATH_NOT_FOUND) return false;
            gone = true;
            start = i;
        }
        else if (a & FILE_ATTRIBUTE_REPARSE_POINT) {
            /* (the place of the link: the folder it lies in, resolved, and its name there) */
            char place[VM_FR_MAX];
            wchar_t name[1024];
            size_t m;
            if (vmFrLinkIsRemote(full) || !vmFrLongName(full, name, sizeof name / sizeof name[0])) return false;
            if (i > 0) { wchar_t first = full[i]; full[i] = 0; if (!vmFrFinal(full, real, VM_FR_MAX)) return false; full[i] = first; }
            m = wcslen(real);
            if (m + wcslen(name) + 2 >= VM_FR_MAX) return false;
            if (m && real[m - 1] != L'\\') real[m++] = L'\\';
            wcscpy(real + m, name);
            if (WideCharToMultiByte(CP_UTF8, 0, real, -1, place, sizeof place, NULL, NULL) <= 0) return false;
            if (vmFrProtected(place)) g_vmFrVia = true;
        }
        full[end] = keep;
        i = end + 1;
    }
    {
        wchar_t keep = full[start];
        size_t m;
        full[start] = 0;
        if (!vmFrFinal(full, real, VM_FR_MAX)) return false;
        full[start] = keep;
        for (i = start; i < n; i++) if ((full[i] == L'.' || full[i] == L' ') && (i + 1 == n || full[i + 1] == L'\\')) return false;
        m = wcslen(real);
        while (m > 3 && real[m - 1] == L'\\') real[--m] = 0;
        if (m + (n - start) + wcslen(last) + 4 >= VM_FR_MAX) return false;
        if (start < n) { if (real[m - 1] != L'\\') real[m++] = L'\\'; wcscpy(real + m, full + start); m = wcslen(real); }
        if (last[0]) {
            size_t k = wcslen(last);
            if (last[k - 1] == L'.' || last[k - 1] == L' ') return false;
            if (real[m - 1] != L'\\') real[m++] = L'\\';
            wcscpy(real + m, last);
            /* (what Windows does not call a link may still be the name of another file: a link of the system below Wine - the file itself is asked about, then) */
            got = GetFileAttributesW(real);
            if (got != INVALID_FILE_ATTRIBUTES && !(got & FILE_ATTRIBUTE_REPARSE_POINT) && !vmFrFinal(real, real, VM_FR_MAX)) return false;
        }
    }
    return WideCharToMultiByte(CP_UTF8, 0, real, -1, out, (int)cap, NULL, NULL) > 0;
}
static bool vmFrIsFolder(const char* path, bool* link) {
    wchar_t* w = fire_plat_toWide(path);
    DWORD a = w ? GetFileAttributesW(w) : INVALID_FILE_ATTRIBUTES;
    free(w);
    *link = a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
    return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY) != 0;
}
static bool vmFrIsThere(const char* path) { wchar_t* w = fire_plat_toWide(path); bool r = w && GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES; free(w); return r; }
static bool vmFrIsAbsolute(const char* p) { return (((p[0] | 32) >= 'a' && (p[0] | 32) <= 'z') && p[1] == ':' && (p[2] == '\\' || p[2] == '/')) || (p[0] == '\\' && p[1] == '\\'); }
#else
#include <errno.h>
#include <sys/stat.h>
#include <strings.h>
#include <dirent.h>
#include <unistd.h>
#if defined(__linux__)
#include <sys/prctl.h>
#endif
static bool vmFrSame(const char* a, const char* b, size_t n) { return VM_FR_FOLD ? strncasecmp(a, b, n) == 0 : memcmp(a, b, n) == 0; }
/* The path without `.`, `..` and links, part by part as the system would walk it. A part that is not there stays as it is written - a link into nothing is followed, too:
 * a file made through it would be made where it points. keepLast: a link as the last part stays itself (deleting takes the link away, not what it points to).
 * false: it cannot be told where it leads (a folder that may not be searched, a circle of links, too long). */
static bool vmFrResolve(const char* path, bool keepLast, char* out, size_t cap) {
    char rest[VM_FR_MAX], target[VM_FR_MAX], joined[VM_FR_MAX];
    size_t n = 0;
    int links = 0;
    g_vmFrVia = false;
    if (path[0] == '/') { if (strlen(path) >= sizeof rest) return false; strcpy(rest, path); }
    else {
        int k;
        if (!getcwd(joined, sizeof joined)) return false;
        k = snprintf(rest, sizeof rest, "%s/%s", joined, path);
        if (k < 0 || (size_t)k >= sizeof rest) return false;
    }
    if (cap < 2) return false;
    out[0] = 0;
    for (;;) {
        char* p = rest;
        char* end;
        size_t len;
        struct stat s;
        bool isLast;
        while (*p == '/') p++;
        if (!*p) break;
        end = strchr(p, '/');
        len = end ? (size_t)(end - p) : strlen(p);
        isLast = !end || end[strspn(end, "/")] == 0;
        if (len == 1 && p[0] == '.') { memmove(rest, p + len, strlen(p + len) + 1); continue; }
        if (len == 2 && p[0] == '.' && p[1] == '.') {
            while (n > 0 && out[n - 1] != '/') n--;
            if (n > 0) n--;
            out[n] = 0;
            memmove(rest, p + len, strlen(p + len) + 1);
            continue;
        }
        if (n + len + 2 > cap) return false;
        out[n] = '/';
        memcpy(out + n + 1, p, len);
        out[n + 1 + len] = 0;
        if (lstat(out, &s) != 0) {
            if (errno != ENOENT && errno != ENOTDIR) return false;
        } else if (S_ISLNK(s.st_mode) && !(keepLast && isLast)) {
            ssize_t got = readlink(out, target, sizeof target - 1);
            int k;
            if (got <= 0 || (size_t)got >= sizeof target - 1 || ++links > 40) return false;
            if (!g_vmFrVia && vmFrProtected(out)) g_vmFrVia = true;
            target[got] = 0;
            k = snprintf(joined, sizeof joined, "%s/%s", target, p + len);
            if (k < 0 || (size_t)k >= sizeof joined) return false;
            strcpy(rest, joined);
            if (target[0] == '/') n = 0;
            out[n] = 0;
            continue;
        }
        n += len + 1;
        memmove(rest, p + len, strlen(p + len) + 1);
    }
    if (n == 0) { out[0] = '/'; out[1] = 0; }
    return true;
}
static bool vmFrIsFolder(const char* path, bool* link) {
    struct stat s;
    *link = false;
    if (lstat(path, &s) != 0) return false;
    *link = S_ISLNK(s.st_mode) != 0;
    return S_ISDIR(s.st_mode) != 0;
}
static bool vmFrIsThere(const char* path) { struct stat s; return lstat(path, &s) == 0; }
static bool vmFrIsAbsolute(const char* p) { return p[0] == '/'; }
#endif

/* `path` is `folder` or below it (resolved both) */
static bool vmFrWithin(const char* path, const char* folder) {
    size_t n = strlen(folder);
    if (strlen(path) < n || !vmFrSame(path, folder, n)) return false;
    return path[n] == 0 || path[n] == VM_FR_SEP || (n > 0 && folder[n - 1] == VM_FR_SEP);
}

/* ---- what is protected ---- */
/* a name that is protected in a solution: the program could write itself new rights there, a hook of git or a toolchain that runs any command */
static bool vmFrNameProtected(const char* given, size_t given_n) {
    /* (letters HFS+ ignores in a name, and those that are another one without the case: such a name could be the protected one on the disk, or become it) */
    static const struct { const char* from; const char* to; } folds[] = { { "\xC5\xBF", "s" }, { "\xE2\x84\xAA", "k" }, { "\xEF\xAC\x81", "fi" }, { "\xEF\xBB\xBF", "" } };
    char s[1024];
    size_t n = 0, i = 0, k;
    if (given_n >= sizeof s) return true;
    while (i < given_n) {
        const unsigned char* c = (const unsigned char*)given + i;
        size_t left = given_n - i;
        if (left >= 3 && c[0] == 0xE2 && ((c[1] == 0x80 && ((c[2] >= 0x8C && c[2] <= 0x8F) || (c[2] >= 0xAA && c[2] <= 0xAE))) || (c[1] == 0x81 && c[2] >= 0xAA && c[2] <= 0xAF))) { i += 3; continue; }
        for (k = 0; k < sizeof folds / sizeof folds[0]; k++) if (left >= strlen(folds[k].from) && memcmp(c, folds[k].from, strlen(folds[k].from)) == 0) break;
        if (k < sizeof folds / sizeof folds[0]) { memcpy(s + n, folds[k].to, strlen(folds[k].to)); n += strlen(folds[k].to); i += strlen(folds[k].from); }
        else s[n++] = given[i++];
    }
    if (vmFrNameIs(s, n, ".git") || vmFrNameIs(s, n, ".hg") || vmFrNameIs(s, n, ".svn") || vmFrNameIs(s, n, "fire.native.json")) return true;
    return (n > 9 && vmFrNameIs(s + n - 9, 9, ".fireproj")) || (n > 8 && vmFrNameIs(s + n - 8, 8, ".firesln"));
}
/* The same file or folder under another name (a file system that ignores the case, a second mount, a hard link)? */
static bool vmFrSameFile(const char* a, const char* b) {
#if defined(_WIN32)
    (void)a; (void)b;   /* (vmFrResolve gives the name on the disk) */
    return false;
#else
    struct stat x, y;
    return lstat(a, &x) == 0 && lstat(b, &y) == 0 && x.st_dev == y.st_dev && x.st_ino == y.st_ino;
#endif
}
/* the resolved path is protected: an entry `protect` (or a program or library that is listed: else the script would put its own in its place) or a name in a solution */
static bool vmFrProtected(const char* path) {
    uint32_t i;
    char part[VM_FR_MAX];
    size_t n = strlen(path);
    if (n >= sizeof part) return true;
    for (i = 0; i < g_vmFrCount; i++) {
        const VmFrEntry* e = &g_vmFr[i];
        if (e->kind == VM_FR_SOLUTION && vmFrWithin(path, e->path)) {
            const char* p = path + strlen(e->path);
            while (*p) {
                const char* end;
                while (*p == VM_FR_SEP) p++;
                end = strchr(p, VM_FR_SEP);
                if (!end) end = p + strlen(p);
                if (end > p && vmFrNameProtected(p, (size_t)(end - p))) return true;
                p = end;
            }
        }
        if (e->kind == VM_FR_PROTECT || e->kind == VM_FR_HIDE || e->kind == VM_FR_RUN || e->kind == VM_FR_NATIVE) {
            size_t k;
            /* (where it leads to, its place, and the place as it was given: a folder on the way may be a link that is moved away) */
            if (vmFrWithin(path, e->path) || (e->own && vmFrWithin(path, e->own)) || vmFrWithin(path, e->given)) return true;
            for (k = 1; k <= n; k++)
                if (path[k] == VM_FR_SEP || path[k] == 0) { memcpy(part, path, k); part[k] = 0; if (vmFrSameFile(part, e->path)) return true; }
        }
    }
    return false;
}
/* the path is in what the frame hides: by its name, and by what the file system says its folders are */
static bool vmFrHiddenPath(const char* path) {
    uint32_t i;
    char part[VM_FR_MAX];
    size_t n = strlen(path), k;
    if (n >= sizeof part) return true;
    for (i = 0; i < g_vmFrCount; i++) {
        const VmFrEntry* e = &g_vmFr[i];
        if (e->kind != VM_FR_HIDE) continue;
        if (vmFrWithin(path, e->path) || vmFrWithin(path, e->own) || vmFrWithin(path, e->given)) return true;
        for (k = 1; k <= n; k++)
            if (path[k] == VM_FR_SEP || path[k] == 0) { memcpy(part, path, k); part[k] = 0; if (vmFrSameFile(part, e->path)) return true; }
    }
    return false;
}
/* Is something protected in the folder (which is to be deleted or moved)? `as`: judged as if the folder lay there (NULL: where it lies). Links are not followed; what
 * cannot be read counts as protected. */
static int vmFrWritable(const char* path, bool via);
static bool vmFrChildProtected(const char* folder, const char* as, const char* name, int depth);
static bool vmFrHoldsProtected(const char* folder, const char* as, int depth) {
    bool found = false;
    uint32_t i;
    if (depth == 0 && !as)
        for (i = 0; i < g_vmFrCount; i++) {
            const VmFrEntry* e = &g_vmFr[i];
            if (e->kind != VM_FR_PROTECT && e->kind != VM_FR_RUN && e->kind != VM_FR_NATIVE) continue;
            if ((vmFrWithin(e->path, folder) && vmFrIsThere(e->path)) || (vmFrWithin(e->own, folder) && vmFrIsThere(e->own))) return true;
        }
    if (depth > 200) return true;
#if defined(_WIN32)
    {
        WIN32_FIND_DATAW f;
        HANDLE h;
        char name[1024];
        char* all = (char*)fire_malloc(strlen(folder) + 3);
        wchar_t* w;
        if (!all) outOfMemory();
        sprintf(all, "%s\\*", folder);
        w = fire_plat_toWide(all);
        free(all);
        h = w ? FindFirstFileW(w, &f) : INVALID_HANDLE_VALUE;
        free(w);
        if (h == INVALID_HANDLE_VALUE) return true;
        do {
            if (wcscmp(f.cFileName, L".") == 0 || wcscmp(f.cFileName, L"..") == 0) continue;
            fire_plat_toUtf8(f.cFileName, -1, name, sizeof name);
            found = vmFrChildProtected(folder, as, name, depth);
        } while (!found && FindNextFileW(h, &f));
        FindClose(h);
    }
#else
    {
        struct dirent* e;
        DIR* d = opendir(folder);
        if (!d) return true;
        while (!found && (e = readdir(d)) != NULL)
            if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0) found = vmFrChildProtected(folder, as, e->d_name, depth);
        closedir(d);
    }
#endif
    return found;
}
static bool vmFrChildProtected(const char* folder, const char* as, const char* name, int depth) {
    char* child = (char*)fire_malloc(2 * VM_FR_MAX);   /* (not on the stack: a thread of fire has a small one) */
    char* there = child + VM_FR_MAX;
    bool found, link;
    int n, m = 0;
    if (!child) outOfMemory();
    n = snprintf(child, VM_FR_MAX, "%s%c%s", folder, VM_FR_SEP, name);
    if (as) m = snprintf(there, VM_FR_MAX, "%s%c%s", as, VM_FR_SEP, name);
    if (n < 0 || n >= VM_FR_MAX || m < 0 || m >= VM_FR_MAX) found = true;
    else {
        found = as ? vmFrWritable(there, false) < 0 : vmFrProtected(child);
        if (!found && vmFrIsFolder(child, &link) && !link) found = vmFrHoldsProtected(child, as ? there : NULL, depth + 1);
    }
    free(child);
    return found;
}

/* ---- the questions of the natives ---- */
/* the entry of the kinds of `mask` that holds the path (NULL: none) */
static const VmFrEntry* vmFrHolds(const char* path, unsigned mask) {
    uint32_t i;
    for (i = 0; i < g_vmFrCount; i++) if ((mask & (1u << g_vmFr[i].kind)) && (vmFrWithin(path, g_vmFr[i].path) || vmFrWithin(path, g_vmFr[i].own))) return &g_vmFr[i];
    return NULL;
}
#define VM_FR_WRITABLE ((1u << VM_FR_SOLUTION) | (1u << VM_FR_TEMP) | (1u << VM_FR_WRITE))
#define VM_FR_READABLE (VM_FR_WRITABLE | (1u << VM_FR_READ))
/* `path` (resolved) may be written: 1, no entry has it: 0, it is protected (via: the way to it is): -1 */
static int vmFrWritable(const char* path, bool via) {
    uint32_t i;
    if (via || vmFrProtected(path)) {
        for (i = 0; i < g_vmFrCount; i++) if (g_vmFr[i].kind == VM_FR_WRITE && g_vmFr[i].isProtected && (vmFrWithin(path, g_vmFr[i].path) || vmFrWithin(path, g_vmFr[i].own))) return 1;
        return -1;
    }
    return vmFrHolds(path, VM_FR_WRITABLE) != NULL;
}
/* May the program do `access` (the bits of io_allow: 1 read, 2 write, 4 delete, 8 list) with the path? false: `what` says what was refused and what would allow it.
 * *cap: the category of the exception. */
static bool vmFrameFile(const char* path, int access, int* cap, char* what, size_t size) {
    char full[VM_FR_MAX], own[VM_FR_MAX];
    const char* doing = (access & 4) ? "deleting" : (access & 2) ? "writing" : "reading";
    *cap = (access & 6) ? FIRE_CAP_FILE_WRITE : FIRE_CAP_FILE_READ;
    if ((access & ~4) != 0 && !vmFrResolve(path, false, full, sizeof full)) { snprintf(what, size, "%s '%s' - it cannot be told where this path leads", doing, path); return false; }
    if ((access & ~4) != 0 && vmFrHiddenPath(full)) { snprintf(what, size, "%s '%s' - what fire keeps for the user is not for scripts", doing, path); return false; }
    /* (writing first: an entry `write` allows reading, too - the message names the one entry that does it) */
    if (access & 2) {
        const char* at = full;
        int r = vmFrWritable(full, g_vmFrVia);
        /* (a move puts the file into the place of a link, not where that leads to: the place counts, too) */
        if (r > 0) {
            if (!vmFrResolve(path, true, own, sizeof own)) { snprintf(what, size, "writing '%s' - it cannot be told where this path leads", path); return false; }
            at = own;
            r = vmFrWritable(own, g_vmFrVia);
        }
        if (r < 0) { snprintf(what, size, "writing '%s' - it is protected; \"needs\" would have to list exactly this path: \"write\": [\"%s\"]", path, at); return false; }
        if (r == 0) { snprintf(what, size, "writing '%s' - it is outside of the frame; \"needs\" would have to list it: \"write\": [\"%s\"]", path, at); return false; }
    }
    if ((access & (1 | 8)) && !vmFrHolds(full, VM_FR_READABLE)) {
        *cap = FIRE_CAP_FILE_READ;
        snprintf(what, size, "reading '%s' - it is outside of the frame; \"needs\" would have to list it: \"read\": [\"%s\"]", path, full);
        return false;
    }
    if (access & 4) {
        bool link, folder;
        int r;
        if (!vmFrResolve(path, true, own, sizeof own)) { snprintf(what, size, "deleting '%s' - it cannot be told where this path leads", path); return false; }
        if (vmFrHiddenPath(own)) { snprintf(what, size, "deleting '%s' - what fire keeps for the user is not for scripts", path); return false; }
        folder = vmFrIsFolder(own, &link) && !link;
        r = vmFrWritable(own, g_vmFrVia);
        if (r > 0 && folder) {
            uint32_t i;
            for (i = 0; i < g_vmFrCount; i++)
                if ((g_vmFr[i].kind == VM_FR_SOLUTION || g_vmFr[i].kind == VM_FR_TEMP) && vmFrWithin(g_vmFr[i].path, own)) {
                    snprintf(what, size, "deleting or moving '%s' - it is a folder of the frame itself", path);
                    return false;
                }
            if (!vmFrProtected(own) && vmFrHoldsProtected(own, NULL, 0)) { snprintf(what, size, "deleting or moving '%s' - something in it is protected (.git, automation, a project file, ...)", path); return false; }
        }
        if (r < 0) { snprintf(what, size, "deleting '%s' - it is protected; \"needs\" would have to list exactly this path: \"write\": [\"%s\"]", path, own); return false; }
        if (r == 0) { snprintf(what, size, "deleting '%s' - it is outside of the frame; \"needs\" would have to list it: \"write\": [\"%s\"]", path, own); return false; }
    }
    return true;
}
/* Directory.Move and File.Move of a folder: what lies in it counts as it would lie at the target - made outside of the solution, where `.git` is a name like any other,
 * it would come in with a hook, a project or a script. (The places of the folder itself and of the target are asked for by the native.) */
static bool vmFrameMove(const char* from, const char* to, char* what, size_t size) {
    char source[VM_FR_MAX], target[VM_FR_MAX];
    bool link;
    if (!vmFrResolve(from, true, source, sizeof source) || !vmFrResolve(to, true, target, sizeof target)) { snprintf(what, size, "moving '%s' - it cannot be told where this path leads", from); return false; }
    if (!vmFrIsFolder(source, &link) || link || !vmFrHoldsProtected(source, target, 0)) return true;
    snprintf(what, size, "moving '%s' to '%s' - something in it would be protected there (.git, automation, a project file, ...)", from, to);
    return false;
}
/* May the program talk to the host (the bits of net_allow: 1 connect, 2 listen, 4 resolve)? By the name as the program gives it - never by an address it was resolved to. */
static bool vmFrameNet(const char* host, int port, int access, char* what, size_t size) {
    uint32_t i;
    size_t n = strlen(host);
    char number[16];
    if (access & 2) { snprintf(what, size, "listening on port %d (or a socket for datagrams) - a script never may", port); return false; }
    if (n > 1 && host[n - 1] == '.') n--;
    snprintf(number, sizeof number, "%d", port);
    for (i = 0; i < g_vmFrCount; i++) {
        const char* g = g_vmFr[i].given;
        const char* colon;
        if (g_vmFr[i].kind != VM_FR_NETWORK) continue;
        colon = strrchr(g, ':');
        if (!vmFrNameIs(host, n, g_vmFr[i].path)) continue;
        if ((access & 1) == 0 || strcmp(colon + 1, number) == 0) return true;
    }
    if (access & 1) snprintf(what, size, "connecting to '%s:%d' - \"needs\" would have to list it: \"network\": [\"%s:%d\"]", host, port, host, port);
    else snprintf(what, size, "looking up '%s' - \"needs\" would have to list a port of it: \"network\": [\"%s:443\"]", host, host);
    return false;
}
/* The program `name` (as the script writes it) as the file that starts (NULL: `what` says why not). PATH is not asked: the entry is the file that was confirmed. */
static const char* vmFrBase(const char* path) {
    const char* p;
    const char* base = path;
    for (p = path; *p; p++) if (*p == '/' || *p == VM_FR_SEP) base = p + 1;
    return base;
}
static size_t vmFrStem(const char* base) {
    size_t n = strlen(base);
#if defined(_WIN32)
    if (n > 4 && (vmFrNameIs(base + n - 4, 4, ".exe") || vmFrNameIs(base + n - 4, 4, ".com") || vmFrNameIs(base + n - 4, 4, ".bat") || vmFrNameIs(base + n - 4, 4, ".cmd"))) n -= 4;
#endif
    return n;
}
/* what asks for the rights of an administrator is never started, not even when it is listed */
static bool vmFrElevates(const char* path) {
    static const char* const names[] = { "sudo", "sudoedit", "sudo-rs", "su", "su-rs", "doas", "pkexec", "run0", "runas", "gsudo", "osascript", "kdesu", "kdesudo", "gksu", "gksudo", "beesu", "machinectl", "systemd-run", NULL };
    const char* base = vmFrBase(path);
    size_t n = vmFrStem(base);
    int i;
    for (i = 0; names[i]; i++) if (vmFrNameIs(base, n, names[i])) return true;
#if !defined(_WIN32)
    { struct stat s; if (stat(path, &s) == 0 && S_ISREG(s.st_mode) && (s.st_mode & (S_ISUID | S_ISGID))) return true; }   /* (it runs as its owner, whoever starts it) */
#endif
    return false;
}
static const char* vmFrameRun(const char* name, char* what, size_t size) {
    char full[VM_FR_MAX];
    const char* base = vmFrBase(name);
    bool hasFolder = base != name;
    uint32_t i;
    full[0] = 0;
    if (hasFolder && !vmFrResolve(name, false, full, sizeof full)) { snprintf(what, size, "starting '%s' - it cannot be told where this path leads", name); return NULL; }
    if (vmFrElevates(name) || (full[0] && vmFrElevates(full))) { snprintf(what, size, "starting '%s' - a script never gets the rights of an administrator", name); return NULL; }
    for (i = 0; i < g_vmFrCount; i++) {
        const VmFrEntry* e = &g_vmFr[i];
        const char* own;
        if (e->kind != VM_FR_RUN) continue;
        own = vmFrBase(e->given);
        /* (the name counts too: one file can be many programs by the name it is started with - busybox) */
        if (!vmFrNameIs(base, strlen(base), own) && !vmFrNameIs(own, vmFrStem(own), base)) continue;   /* (Windows: `zip` is zip.exe) */
        if (hasFolder && !(vmFrWithin(full, e->path) && strlen(full) == strlen(e->path))) continue;
        if (vmFrElevates(e->given) || vmFrElevates(e->path)) { snprintf(what, size, "starting '%s' - a script never gets the rights of an administrator", name); return NULL; }
        return e->given;
    }
    snprintf(what, size, "starting '%s' - \"needs\" would have to list it: \"run\": [\"%s\"]", name, name);
    return NULL;
}
/* Is the library with natives (a full path) one of those that are listed? */
static bool vmFrameNative(const char* path) {
    char full[VM_FR_MAX];
    uint32_t i;
    if (!vmFrResolve(path, false, full, sizeof full)) return false;
    for (i = 0; i < g_vmFrCount; i++) if (g_vmFr[i].kind == VM_FR_NATIVE && strlen(full) == strlen(g_vmFr[i].path) && vmFrWithin(full, g_vmFr[i].path)) return true;
    return false;
}
/* `Library.Load(path)` and the library of an `extern` function: only a listed file, by its full path (the system would look a bare name up elsewhere) */
static bool vmFrameLibrary(const char* path) {
    if (!vmFrIsAbsolute(path) || !vmFrameNative(path)) return false;
    g_vmFrLibrary = true;
    return true;
}

/* ---- the environment ---- */
static bool vmFrVarAllowed(const char* name) {
    static const char* const names[] = { "PATH", "HOME", "TMPDIR", "TEMP", "TMP", "LANG", "LANGUAGE", "TZ", "TERM",
#if defined(_WIN32)
        /* (without these no program of Windows starts, and Process finds none) */
        "SystemRoot", "windir", "SystemDrive", "ComSpec", "PATHEXT", "OS", "USERPROFILE", "HOMEDRIVE", "HOMEPATH", "APPDATA", "LOCALAPPDATA", "ProgramData", "ALLUSERSPROFILE", "PUBLIC",
        "ProgramFiles", "ProgramFiles(x86)", "ProgramW6432", "CommonProgramFiles", "CommonProgramFiles(x86)", "CommonProgramW6432", "NUMBER_OF_PROCESSORS", "PROCESSOR_ARCHITECTURE",
#endif
        NULL };
    size_t n = strlen(name), i;
    uint32_t k;
    for (i = 0; names[i]; i++) if (VM_FR_FOLD ? vmFrNameIs(name, n, names[i]) : strcmp(name, names[i]) == 0) return true;
    if (n > 3 && strncmp(name, "LC_", 3) == 0) return true;
    for (k = 0; k < g_vmFrCount; k++) if (g_vmFr[k].kind == VM_FR_ENV && (VM_FR_FOLD ? vmFrNameIs(name, n, g_vmFr[k].given) : strcmp(name, g_vmFr[k].given) == 0)) return true;
    return false;
}
/* the variables of fire itself stay (the VM and the natives read them), but for those with a secret or a way into this process */
static bool vmFrVarOfFire(const char* name) { return strlen(name) > 5 && vmFrNameIs(name, 5, "FIRE_"); }
static bool vmFrVarSecret(const char* name) {
    static const char* const parts[] = { "SECRET", "TOKEN", "PASSWORD", "PASSPHRASE", "KEY", "FIRE_DEBUG", "FIRE_DEVICE_HOST", "FIRE_SIM_LINK", NULL };
    size_t n = strlen(name), i, k;
    for (k = 0; parts[k]; k++) for (i = 0; i + strlen(parts[k]) <= n; i++) if (vmFrNameIs(name + i, strlen(parts[k]), parts[k])) return true;
    return false;
}
static void vmFrHide(const char* name) {
    char** grown = (char**)fire_realloc(g_vmFrHidden, sizeof(char*) * (g_vmFrHiddenCount + 1));
    if (!grown) outOfMemory();
    g_vmFrHidden = grown;
    g_vmFrHidden[g_vmFrHiddenCount++] = vmFrDup(name);
}
static bool vmFrIsHidden(const char* name) {
    uint32_t i;
    for (i = 0; i < g_vmFrHiddenCount; i++) if (VM_FR_FOLD ? vmFrNameIs(name, strlen(name), g_vmFrHidden[i]) : strcmp(name, g_vmFrHidden[i]) == 0) return true;
    return false;
}
/* Before the program starts: what is not on the list is taken out of the environment of this process (a library that is loaded later reads it there, a program that is
 * started gets it), the folder for temporary files becomes the one of the frame. */
static void vmFrEnvironment(void) {
    FireEnvList l;
    uint32_t i;
    memset(&l, 0, sizeof l);
    fire_plat_envEach(fire_envAddVar, &l);
    for (i = 0; i < l.count; i++) {
        const char* name = l.items[i].name;
        if (name[0] && name[0] != '=') {
            if (strcmp(name, "FIRE_DEBUG") != 0 && !vmFrVarAllowed(name) && (!vmFrVarOfFire(name) || vmFrVarSecret(name))) { vmFrHide(name); fire_plat_setenv(name, NULL); }
        }
        free(l.items[i].name);
        free(l.items[i].value);
    }
    free(l.items);
    for (i = 0; i < g_vmFrCount; i++)
        if (g_vmFr[i].kind == VM_FR_TEMP) { fire_plat_setenv("TMPDIR", g_vmFr[i].given); fire_plat_setenv("TEMP", g_vmFr[i].given); fire_plat_setenv("TMP", g_vmFr[i].given); break; }
}
/* The program begins (the debugger, if any, has connected): the variable with its address and its token goes, too. */
static void vmFrameBegin(void) {
    if (!g_vmFrame || !getenv("FIRE_DEBUG")) return;
    vmFrHide("FIRE_DEBUG");
    fire_plat_setenv("FIRE_DEBUG", NULL);
}

/* ---- the file ---- */
static bool vmFrFail(char* error, size_t size, const char* text, const char* about) { snprintf(error, size, "%s%s%s", text, *about ? ": " : "", about); return false; }
static uint32_t g_vmFrCap = 0;
/* the next entry; it counts when g_vmFrCount does */
static VmFrEntry* vmFrNew(uint8_t kind, const char* given) {
    VmFrEntry* e;
    if (g_vmFrCount == g_vmFrCap) {
        e = (VmFrEntry*)fire_realloc(g_vmFr, sizeof(VmFrEntry) * (g_vmFrCap ? g_vmFrCap * 2 : 16));
        if (!e) outOfMemory();
        g_vmFr = e;
        g_vmFrCap = g_vmFrCap ? g_vmFrCap * 2 : 16;
    }
    e = &g_vmFr[g_vmFrCount];
    memset(e, 0, sizeof *e);
    e->kind = kind;
    e->given = vmFrDup(given);
    return e;
}
static bool vmFrameLoad(const char* file, char* error, size_t size) {
    static const struct { const char* word; uint8_t kind; } words[] = { { "solution", VM_FR_SOLUTION }, { "temp", VM_FR_TEMP }, { "protect", VM_FR_PROTECT }, { "hide", VM_FR_HIDE }, { "write", VM_FR_WRITE },
        { "read", VM_FR_READ }, { "network", VM_FR_NETWORK }, { "run", VM_FR_RUN }, { "env", VM_FR_ENV }, { "native", VM_FR_NATIVE } };
    size_t len = 0;
    uint32_t i, n;
    char* text;
    char* p;
    bool first = true;
    if (g_vmFrame) return vmFrFail(error, size, "a second frame", file);
#if defined(_WIN32)
    {
        HMODULE k = GetModuleHandleA("kernel32.dll");
        typedef BOOL (WINAPI* DefaultDirsFn)(DWORD);
        typedef BOOL (WINAPI* DllDirectoryFn)(LPCWSTR);
        DefaultDirsFn dirs = (DefaultDirsFn)(void*)GetProcAddress(k, "SetDefaultDllDirectories");
        DllDirectoryFn current = (DllDirectoryFn)(void*)GetProcAddress(k, "SetDllDirectoryW");
        g_vmFrFinalPath = (VmFrFinalPathFn)(void*)GetProcAddress(k, "GetFinalPathNameByHandleW");
        g_vmFrCompare = (VmFrCompareFn)(void*)GetProcAddress(k, "CompareStringOrdinal");
        if (!g_vmFrFinalPath || !g_vmFrCompare) return vmFrFail(error, size, "a frame needs Windows Vista or later", "");
        /* (a library that Windows loads by its name is never one of the current folder or of PATH: the script could put it there) */
        if (current) current(L"");
        if (dirs) dirs(0x00001000);   /* LOAD_LIBRARY_SEARCH_DEFAULT_DIRS */
    }
#endif
#if defined(__linux__)
    /* no program that is started from here gets more rights than this one (setuid files run without) */
#ifndef PR_SET_NO_NEW_PRIVS
#define PR_SET_NO_NEW_PRIVS 38
#endif
    if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0) return vmFrFail(error, size, "the system does not keep programs from getting more rights (PR_SET_NO_NEW_PRIVS)", strerror(errno));
#endif
    text = (char*)fbReadFile(file, &len);
    if (!text) return vmFrFail(error, size, "it cannot be read", file);
    if (memchr(text, 0, len)) { free(text); return vmFrFail(error, size, "it has a zero byte", file); }
    { char* z = (char*)fire_realloc(text, len + 1); if (!z) outOfMemory(); text = z; text[len] = 0; }
    for (p = text; *p; ) {
        char* end = strchr(p, '\n');
        char* next = end ? end + 1 : p + strlen(p);
        char* value;
        VmFrEntry* e;
        char full[VM_FR_MAX];
        if (end) { *end = 0; if (end > p && end[-1] == '\r') end[-1] = 0; }
        if (first) {
            first = false;
            if (strcmp(p, "fire-frame 1") != 0) { free(text); return vmFrFail(error, size, "it does not begin with 'fire-frame 1'", file); }
            p = next;
            continue;
        }
        if (!*p) { p = next; continue; }
        value = strchr(p, ' ');
        for (i = 0; value && i < sizeof words / sizeof words[0]; i++) if (vmFrNameIs(p, (size_t)(value - p), words[i].word)) break;
        if (!value || !value[1] || i == sizeof words / sizeof words[0]) { vmFrFail(error, size, "a line it does not know", p); free(text); return false; }
        value++;
        e = vmFrNew(words[i].kind, value);
        if (e->kind == VM_FR_NETWORK) {
            /* host:port; [::1]:80 */
            const char* colon = strrchr(value, ':');
            size_t n = colon ? (size_t)(colon - value) : 0, k;
            if (n > 1 && value[0] == '[' && value[n - 1] == ']') { value++; n -= 2; }
            for (k = 1; colon && colon[k]; k++) if (colon[k] < '0' || colon[k] > '9') break;
            if (n == 0 || n >= sizeof full || k == 1 || colon[k]) { vmFrFail(error, size, "network needs host:port", p); free(text); return false; }
            memcpy(full, value, n);
            full[n] = 0;
            e->path = vmFrDup(full);
        }
        else if (e->kind != VM_FR_ENV) {
            if (!vmFrIsAbsolute(value) || !vmFrResolve(value, false, full, sizeof full)) { vmFrFail(error, size, "no full path, or it cannot be told where it leads", p); free(text); return false; }
            e->path = vmFrDup(full);
            if (!vmFrResolve(value, true, full, sizeof full)) { vmFrFail(error, size, "it cannot be told where it leads", p); free(text); return false; }
            e->own = vmFrDup(full);
#if defined(_WIN32)
            { char* c; for (c = e->given; *c; c++) if (*c == '/') *c = '\\'; }
#endif
        }
        g_vmFrCount++;
        p = next;
    }
    free(text);
    if (first) return vmFrFail(error, size, "it is empty", file);
    /* (a folder of git and the like of the solution that is a link: where it leads to is as protected. forge lists those of the projects, and their files) */
    for (i = 0, n = g_vmFrCount; i < n; i++) {
        static const char* const names[] = { ".git", ".hg", ".svn", "fire.native.json", NULL };
        int k;
        if (g_vmFr[i].kind != VM_FR_SOLUTION) continue;
        for (k = 0; names[k]; k++) {
            char place[VM_FR_MAX], full[VM_FR_MAX];
            VmFrEntry* e;
            int len = snprintf(place, sizeof place, "%s%c%s", g_vmFr[i].path, VM_FR_SEP, names[k]);
            if (len < 0 || len >= (int)sizeof place || !vmFrResolve(place, false, full, sizeof full) || strcmp(place, full) == 0) continue;
            e = vmFrNew(VM_FR_PROTECT, place);
            e->path = vmFrDup(full);
            e->own = vmFrDup(place);
            g_vmFrCount++;
        }
    }
    for (i = 0; i < g_vmFrCount; i++) if (g_vmFr[i].kind == VM_FR_WRITE) g_vmFr[i].isProtected = vmFrProtected(g_vmFr[i].path) || vmFrProtected(g_vmFr[i].own);
    vmFrEnvironment();
    g_fireDeny |= FIRE_CAP_BIT(FIRE_CAP_SHELL);   /* (StartElevated: never) */
    g_vmFrame = true;
    return true;
}

/* a variable that makes the loader of the system put a library into every program that starts with it, also into a harmless one */
static bool vmFrLoads(const char* name) { return vmFrNameIs(name, strlen(name) < 3 ? 0 : 3, "LD_") || vmFrNameIs(name, strlen(name) < 5 ? 0 : 5, "DYLD_") || vmFrNameIs(name, strlen(name) < 10 ? 0 : 10, "GCONV_PATH"); }

/* ---- the natives that are asked here: what their libraries do not ask the host themselves ---- */
/* true: the call may go on (`a`: its arguments - the program to start is replaced by the file of the entry); false: *result is what the exception gives */
static bool vmFrameCall(const char* name, uint32_t argc, Value* a, OwnList* list, Value* result) {
    static const char* const owned[] = { "__ProcNewReport", "__ProcOwn", "__ProcDropReport", "__ProcKillOwned", NULL };
    char text[VM_FR_MAX], what[900];
    int cap, i;
    if (strncmp(name, "__Proc", 6) == 0) {
        if (strcmp(name, "__ProcStart") == 0 && argc > 0 && a[0].kind == K_String) {
            const char* file;
            if (strOf(a[0])->length * 3 + 1 > sizeof text) { *result = fireSandboxDenyAbout(FIRE_CAP_PROCESS, name, "starting a program with a path that is too long"); return false; }
            strToUtf8(a[0], text, sizeof text);
            file = vmFrameRun(text, what, sizeof what);
            if (!file) { *result = fireSandboxDenyAbout(FIRE_CAP_PROCESS, name, what); return false; }
            a[0] = strFromUtf8(file, list);
            /* (the variables the program gets) */
            if (argc > 3 && a[3].kind == K_Array) {
                Arr* env = arrOf(a[3]);
                uint32_t k;
                for (k = 0; k < env->length; k += 2) {
                    if (arrItems(env)[k].kind != K_String) continue;
                    strToUtf8(arrItems(env)[k], text, strOf(arrItems(env)[k])->length * 3 + 1 > 256 ? 256 : sizeof text);
                    if (!vmFrLoads(text)) continue;
                    snprintf(what, sizeof what, "the variable '%s' for a program - it would load a library that is not listed", text);
                    *result = fireSandboxDenyText("environment", name, what);
                    return false;
                }
            }
        }
        /* (the report of an owned process is a file whose name the program gives: it would be deleted, and the processes in it ended) */
        for (i = 0; owned[i]; i++) if (strcmp(name, owned[i]) == 0) { *result = fireSandboxDenyAbout(FIRE_CAP_PROCESS, name, "an owned process (ProcessOptions.Owned) - a script has none"); return false; }
        return true;
    }
    if ((strcmp(name, "__IODirMove") == 0 || strcmp(name, "__IOFileMove") == 0) && argc > 1 && a[0].kind == K_String && a[1].kind == K_String) {
        char* to;
        bool ok;
        if (strOf(a[0])->length * 3 + 1 > sizeof text || strOf(a[1])->length * 3 + 1 > sizeof text) { *result = fireSandboxDenyAbout(FIRE_CAP_FILE_WRITE, name, "moving to a path that is too long"); return false; }
        to = (char*)fire_malloc(sizeof text);
        if (!to) outOfMemory();
        strToUtf8(a[0], text, sizeof text);
        strToUtf8(a[1], to, sizeof text);
        ok = vmFrameMove(text, to, what, sizeof what);
        free(to);
        if (!ok) { *result = fireSandboxDenyAbout(FIRE_CAP_FILE_WRITE, name, what); return false; }
        return true;
    }
    i = strcmp(name, "__FSWatchOpen") == 0 ? 0 : strcmp(name, "__TlsOpen") == 0 ? 3 : strcmp(name, "__TlsOpenMem") == 0 ? 2 : -1;   /* (the folder to watch; ClientOptions.CaFile) */
    if (i >= 0 && (uint32_t)i < argc && a[i].kind == K_String && strOf(a[i])->length > 0) {
        if (strOf(a[i])->length * 3 + 1 > sizeof text) { *result = fireSandboxDenyAbout(FIRE_CAP_FILE_READ, name, "reading a path that is too long"); return false; }
        strToUtf8(a[i], text, sizeof text);
        if (!vmFrameFile(text, 1, &cap, what, sizeof what)) { *result = fireSandboxDenyAbout(cap, name, what); return false; }
    }
    return true;
}
/* Environment.Get and Set (__EnvCall 3, 4) */
static bool vmFrameEnv(int64_t id, Value nameOf, Value* result) {
    char name[1024], what[1200];
    if ((id != 3 && id != 4) || !fire_envName(nameOf, name, sizeof name)) return true;
    if (id == 4) {
        /* (the libraries in this process read it, too: OPENSSL_CONF names a library to load) */
        snprintf(what, sizeof what, "the variable '%s' - a script does not change its environment (a program it starts gets variables with ProcessOptions.Environment)", name);
        *result = fireSandboxDenyText("environment", "Environment.Set", what);
        return false;
    }
    if (!vmFrIsHidden(name)) return true;
    snprintf(what, sizeof what, "the variable '%s' - \"needs\" would have to list it: \"environment\": [\"%s\"]", name, name);
    *result = fireSandboxDenyText("environment", "Environment.Get", what);
    return false;
}
/* Must this package native run alone, while no other thread of the program does anything? Under a frame each one that looks a path up: a thread that moves a folder while
 * another one has just been allowed to open a file in it would lead that one out through a link. (The natives of one library run one at a time as it is - fire_pkgLock -,
 * so io cannot do it to itself; this is for two libraries: tls opens a file while io moves its folder.) Beside the others run those that take no path - they wait for the
 * network, for the console, and what they wait for may need another thread. */
static bool vmFrameAlone(const char* name, int argc, const Value* a) {
    static const char* const beside[] = { "__ProcRead", "__ProcWrite", "__IORead", "__IOReadByte", "__IOReadRest", "__IOWrite", "__IOWriteByte", "__IOFlush", NULL };
    static const char* const groups[] = { "__Net", "__Tls", "__Con", "__IOStd", "__Cmp", "__Hash", NULL };
    int i;
    if (FIRE_LIKELY(!g_vmFrame)) return false;
#if defined(FIRE_FRAME_TEST)
    { const char* e = getenv("FIRE_FRAME_TEST_ALONE"); if (e && strcmp(e, "0") == 0) return false; }
#endif
    i = strcmp(name, "__TlsOpen") == 0 ? 3 : strcmp(name, "__TlsOpenMem") == 0 ? 2 : -1;   /* (CaFile) */
    if (i >= 0) return i >= argc || a[i].kind != K_String || strOf(a[i])->length > 0;
    for (i = 0; beside[i]; i++) if (strcmp(name, beside[i]) == 0) return false;
    for (i = 0; groups[i]; i++) if (strncmp(name, groups[i], strlen(groups[i])) == 0) return false;
    return true;
}
/* (a VM of the tests, -DFIRE_FRAME_TEST: a native of tls that runs beside the threads waits before it opens its file, so that a test hits what lies between the
 * question and the use - tests/ide/frame-race) */
static void vmFramePause(const char* name) {
#if defined(FIRE_FRAME_TEST)
    const char* e = getenv("FIRE_FRAME_TEST_PAUSE");
    if (e && strncmp(name, "__TlsOpen", 9) == 0) fire_plat_sleepMs(atoi(e));
#else
    (void)name;
#endif
}
