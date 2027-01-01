/* fire native bridge "platform" (C): what `#import "platform"` (docs/packages/platform.md) needs of the system beside files and processes - the known folders, the
 * registry, .lnk files, DeleteAtRestart and the Restart Manager of Windows; links, the right to start a file and /proc of POSIX; the free space of a drive.
 *
 * Windows: what is not in kernel32, user32 and advapi32 is looked up when it is called (shell32, ole32, rstrtmgr), so nothing has to be linked. The other targets (boards,
 * DOS, the browser) get stubs that say "not here". */
#ifndef FIRE_BRIDGE_PLATFORM_H
#define FIRE_BRIDGE_PLATFORM_H

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#define FIRE_PLAT_WIN32 1
#include <tlhelp32.h>
#ifdef _MSC_VER
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")
#endif
#elif (defined(__unix__) || defined(__APPLE__)) && !defined(__EMSCRIPTEN__) && !defined(FIRE_PLATFORM_FREERTOS_H) && !defined(ESP_PLATFORM)
#define FIRE_PLAT_POSIX 1
#include <dirent.h>
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <unistd.h>
/* (glibc declares it only with _XOPEN_SOURCE; undeclared, its result would be an int and lose half of the address) */
extern char* realpath(const char* path, char* resolved);
#if defined(__linux__)
#include <sys/syscall.h>
extern long syscall(long number, ...);
#endif
#endif

/* ---- text ---- */
static char* fire_plat_utf8(Value v) {
    FireLen n = v.kind == K_String ? strOf(v)->length : 0;
    char* out = (char*)malloc(blockSize(5, n, 3));
    if (out == NULL) allocFailed();
    strToUtf8(v, out, blockSize(5, n, 3));
    return out;
}
static Value fire_plat_str(const char* s, OwnList* list) { return newStrFromUtf8((const uint8_t*)s, strlen(s), list); }

/* a growing text */
typedef struct FirePlatText { char* p; size_t len, cap; } FirePlatText;
static void fire_plat_put(FirePlatText* t, const char* s) {
    size_t n = strlen(s);
    if (t->len + n + 1 > t->cap) {
        size_t cap = (t->len + n + 1) * 2;
        char* grown = (char*)realloc(t->p, cap);
        if (grown == NULL) allocFailed();
        t->p = grown;
        t->cap = cap;
    }
    memcpy(t->p + t->len, s, n + 1);
    t->len += n;
}
/* a process: a line "<pid> TAB <name> TAB <file>" (the control characters of a name become blanks) */
static void fire_plat_putProcess(FirePlatText* t, long pid, const char* name, const char* file) {
    char number[32];
    char* start;
    int part;
    snprintf(number, sizeof number, "%ld\t", pid);
    fire_plat_put(t, number);
    for (part = 0; part < 2; part++) {
        size_t from = t->len;
        fire_plat_put(t, part ? file : name);
        for (start = t->p + from; *start; start++) if ((unsigned char)*start < 32) *start = ' ';
        fire_plat_put(t, part ? "\n" : "\t");
    }
}
static Value fire_plat_take(FirePlatText* t, OwnList* list) {
    Value r = fire_plat_str(t->p ? t->p : "", list);
    free(t->p);
    return r;
}

#if defined(FIRE_PLAT_WIN32)
/* ---- Windows ------------------------------------------------------------------------------------------------------------------------------------- */
static wchar_t* fire_plat_wide(Value v) {
    char* s = fire_plat_utf8(v);
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t* w = (wchar_t*)malloc(sizeof(wchar_t) * (size_t)(n > 0 ? n : 1));
    if (w == NULL) allocFailed();
    if (n > 0) MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n); else w[0] = 0;
    free(s);
    return w;
}
static char* fire_plat_narrow(const wchar_t* w) {
    int n = WideCharToMultiByte(CP_UTF8, 0, w, -1, NULL, 0, NULL, NULL);
    char* s = (char*)malloc((size_t)(n > 0 ? n : 1));
    if (s == NULL) allocFailed();
    if (n > 0) WideCharToMultiByte(CP_UTF8, 0, w, -1, s, n, NULL, NULL); else s[0] = 0;
    return s;
}
static Value fire_plat_wstr(const wchar_t* w, OwnList* list) {
    char* s = fire_plat_narrow(w);
    Value r = fire_plat_str(s, list);
    free(s);
    return r;
}
/* a function of a library of the system (only from its own folder) */
static FARPROC fire_plat_function(const wchar_t* library, const char* name) {
    wchar_t path[MAX_PATH + 32];
    UINT n = GetSystemDirectoryW(path, MAX_PATH);
    HMODULE m;
    if (n == 0 || n >= MAX_PATH || wcslen(library) > 24) return NULL;
    path[n] = L'\\';
    wcscpy(path + n + 1, library);
    m = LoadLibraryW(path);
    return m ? GetProcAddress(m, name) : NULL;
}

/* the folders of the shell: where the user moved them (OneDrive, another drive), not what the environment says */
static const GUID g_platFolders[] = {
    { 0xB4BFCC3A, 0xDB2C, 0x424C, { 0xB0, 0x29, 0x7F, 0xE9, 0x9A, 0x87, 0xC6, 0x41 } },   /* 0 Desktop */
    { 0xC4AA340D, 0xF20F, 0x4863, { 0xAF, 0xEF, 0xF8, 0x7E, 0xF2, 0xE6, 0xBA, 0x25 } },   /* 1 PublicDesktop */
    { 0xA77F5D77, 0x2E2B, 0x44C3, { 0xA6, 0xA2, 0xAB, 0xA6, 0x01, 0x05, 0x4A, 0x51 } },   /* 2 Programs (the start menu) */
    { 0x0139D44E, 0x6AFE, 0x49F2, { 0x86, 0x90, 0x3D, 0xAF, 0xCA, 0xE6, 0xFF, 0xB8 } },   /* 3 CommonPrograms */
    { 0xB97D20BB, 0xF46A, 0x4C97, { 0xBA, 0x10, 0x5E, 0x36, 0x08, 0x43, 0x08, 0x54 } },   /* 4 Startup */
    { 0x82A5EA35, 0xD9CD, 0x47C5, { 0x96, 0x29, 0xE1, 0x5D, 0x2F, 0x71, 0x4E, 0x6E } },   /* 5 CommonStartup */
    { 0xF1B32785, 0x6FBA, 0x4FCF, { 0x9D, 0x55, 0x7B, 0x8E, 0x7F, 0x15, 0x70, 0x91 } },   /* 6 LocalAppData */
    { 0x3EB685DB, 0x65F9, 0x4CF6, { 0xA0, 0x3A, 0xE3, 0xEF, 0x65, 0x72, 0x9F, 0x3D } },   /* 7 RoamingAppData */
    { 0x62AB5D82, 0xFDC1, 0x4DC3, { 0xA9, 0xDD, 0x07, 0x0D, 0x1D, 0x49, 0x5D, 0x97 } },   /* 8 ProgramData */
    { 0x905E63B6, 0xC1BF, 0x494E, { 0xB2, 0x9C, 0x65, 0xB7, 0x32, 0xD3, 0xD2, 0x1A } },   /* 9 ProgramFiles */
    { 0x1AC14E77, 0x02E7, 0x4E5D, { 0xB7, 0x44, 0x2E, 0xB1, 0xAE, 0x51, 0x98, 0xB7 } }    /* 10 System */
};
static Value fire_plat_KnownFolder(Value which, OwnList* list) {
    typedef HRESULT (WINAPI *Get)(const GUID*, DWORD, HANDLE, wchar_t**);
    typedef void (WINAPI *Free)(void*);
    Get get = (Get)(void*)fire_plat_function(L"shell32.dll", "SHGetKnownFolderPath");
    Free release = (Free)(void*)fire_plat_function(L"ole32.dll", "CoTaskMemFree");
    wchar_t* path = NULL;
    Value r = Undef();
    if (get == NULL || which.i < 0 || which.i >= (int64_t)(sizeof g_platFolders / sizeof g_platFolders[0])) return r;
    if (get(&g_platFolders[which.i], 0x4000 /* KF_FLAG_DONT_VERIFY */, NULL, &path) >= 0 && path != NULL) r = fire_plat_wstr(path, list);
    if (path != NULL && release != NULL) release(path);
    return r;
}

static Value fire_plat_FreeSpace(Value path) {
    wchar_t* w = fire_plat_wide(path);
    ULARGE_INTEGER mine;
    BOOL ok = GetDiskFreeSpaceExW(w, &mine, NULL, NULL);
    free(w);
    return Int(ok ? (int64_t)mine.QuadPart : -1);
}
static Value fire_plat_SetExecutable(Value path) { (void)path; return Bool(true); }
static Value fire_plat_IsExecutable(Value path) {
    char* s = fire_plat_utf8(path);
    size_t n = strlen(s);
    bool r = n > 4 && s[n - 4] == '.' && (_stricmp(s + n - 3, "exe") == 0 || _stricmp(s + n - 3, "com") == 0 || _stricmp(s + n - 3, "bat") == 0 || _stricmp(s + n - 3, "cmd") == 0);
    free(s);
    return Bool(r);
}
static Value fire_plat_Link(Value target, Value link) { (void)target; (void)link; return Bool(false); }
static Value fire_plat_ReadLink(Value path, OwnList* list) { (void)path; (void)list; return Undef(); }
static Value fire_plat_UsersWrite(Value path) { (void)path; return Bool(false); }   /* (icacls does it) */
static Value fire_plat_DeleteAtRestart(Value path) {
    wchar_t* w = fire_plat_wide(path);
    BOOL ok = MoveFileExW(w, NULL, MOVEFILE_DELAY_UNTIL_REBOOT);
    free(w);
    return Bool(ok != 0);
}

/* The registry. `op`: 0 the text of a value (a number as decimal digits; undefined: not there), 1 its type (0: not there), 2 set, 3 delete a value, 4 delete a key without keys in it,
 * 5 is the key there, 6 the names of its keys, 7 of its values (lines), 8 is there a registry. `machine`: HKEY_LOCAL_MACHINE, else HKEY_CURRENT_USER; always the 64-bit view.
 * `type`: REG_SZ 1, REG_EXPAND_SZ 2, REG_DWORD 4. */
#ifndef KEY_WOW64_64KEY
#define KEY_WOW64_64KEY 0x0100
#endif
static Value fire_plat_Registry(Value op, Value machine, Value key, Value name, Value value, Value type, OwnList* list) {
    int o = (int)op.i;
    HKEY root = machine.kind == K_Bool && machine.i ? HKEY_LOCAL_MACHINE : HKEY_CURRENT_USER;
    wchar_t* k;
    wchar_t* n;
    HKEY h = NULL;
    Value r = Bool(false);
    if (o == 8) return Bool(true);
    k = fire_plat_wide(key);
    n = fire_plat_wide(name);
    if (o == 0) r = Undef();
    if (o == 1) r = Int(0);
    if (o == 6 || o == 7) r = fire_plat_str("", list);
    if (*k == 0) { free(k); free(n); return r; }   /* (never the root itself) */
    if (o == 2) {
        if (RegCreateKeyExW(root, k, 0, NULL, 0, KEY_SET_VALUE | KEY_WOW64_64KEY, NULL, &h, NULL) == ERROR_SUCCESS) {
            wchar_t* v = fire_plat_wide(value);
            LONG e;
            if (type.i == REG_DWORD) { DWORD d = (DWORD)_wtoi64(v); e = RegSetValueExW(h, n, 0, REG_DWORD, (const BYTE*)&d, sizeof d); }
            else e = RegSetValueExW(h, n, 0, (DWORD)type.i, (const BYTE*)v, (DWORD)((wcslen(v) + 1) * sizeof(wchar_t)));
            r = Bool(e == ERROR_SUCCESS);
            free(v);
        }
    } else if (o == 4) {
        typedef LONG (WINAPI *DeleteEx)(HKEY, LPCWSTR, REGSAM, DWORD);
        DeleteEx del = (DeleteEx)(void*)GetProcAddress(GetModuleHandleA("advapi32.dll"), "RegDeleteKeyExW");
        r = Bool((del ? del(root, k, KEY_WOW64_64KEY, 0) : RegDeleteKeyW(root, k)) == ERROR_SUCCESS);
    } else if (RegOpenKeyExW(root, k, 0, (o == 3 ? KEY_SET_VALUE : KEY_READ) | KEY_WOW64_64KEY, &h) == ERROR_SUCCESS) {
        if (o == 5) r = Bool(true);
        else if (o == 3) r = Bool(RegDeleteValueW(h, n) == ERROR_SUCCESS);
        else if (o == 6 || o == 7) {
            FirePlatText t = { NULL, 0, 0 };
            wchar_t item[16400];
            DWORD i, size;
            for (i = 0; ; i++) {
                char* s;
                LONG e;
                size = sizeof item / sizeof item[0];
                e = o == 6 ? RegEnumKeyExW(h, i, item, &size, NULL, NULL, NULL, NULL) : RegEnumValueW(h, i, item, &size, NULL, NULL, NULL, NULL);
                if (e != ERROR_SUCCESS) break;
                s = fire_plat_narrow(item);
                if (i) fire_plat_put(&t, "\n");
                fire_plat_put(&t, s);
                free(s);
            }
            if (o == 7 && i == 1 && t.len == 0) fire_plat_put(&t, "\n");   /* (only the default value: one empty line and not none) */
            r = fire_plat_take(&t, list);
        } else {
            DWORD kind = 0, size = 0;
            if (RegQueryValueExW(h, n, NULL, &kind, NULL, &size) == ERROR_SUCCESS && size <= 0x100000) {
                if (o == 1) r = Int((int64_t)kind);
                else if (kind == REG_DWORD || kind == REG_SZ || kind == REG_EXPAND_SZ) {
                    wchar_t* data = (wchar_t*)calloc(size / sizeof(wchar_t) + 4, sizeof(wchar_t));
                    if (data == NULL) allocFailed();
                    if (RegQueryValueExW(h, n, NULL, &kind, (BYTE*)data, &size) == ERROR_SUCCESS) {
                        if (kind == REG_DWORD) { char d[16]; DWORD v; memcpy(&v, data, sizeof v); snprintf(d, sizeof d, "%lu", (unsigned long)v); r = fire_plat_str(d, list); }
                        else r = fire_plat_wstr(data, list);
                    }
                    free(data);
                }
            }
        }
    }
    if (h) RegCloseKey(h);
    free(k);
    free(n);
    return r;
}
/* tells the desktop: 0 file types changed, 1 the environment (PATH) changed */
static Value fire_plat_Notify(Value what) {
    if (what.i == 0) {
        typedef void (WINAPI *Change)(LONG, UINT, LPCVOID, LPCVOID);
        Change notify = (Change)(void*)fire_plat_function(L"shell32.dll", "SHChangeNotify");
        if (notify) notify(0x08000000L /* SHCNE_ASSOCCHANGED */, 0, NULL, NULL);
        return Bool(notify != NULL);
    } else {
        DWORD_PTR result = 0;
        return Bool(SendMessageTimeoutW(HWND_BROADCAST, WM_SETTINGCHANGE, 0, (LPARAM)L"Environment", SMTO_ABORTIFHUNG, 1000, &result) != 0);
    }
}

/* a .lnk file through IShellLinkW and IPersistFile (their tables by hand: the same with every compiler) */
typedef struct FirePlatCom { void** v; } FirePlatCom;
#define FIRE_PLAT_CALL(o, i, types, args) (((HRESULT (WINAPI *) types)((o)->v[i])) args)
static const GUID g_platShellLink = { 0x00021401, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID g_platIShellLinkW = { 0x000214F9, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const GUID g_platIPersistFile = { 0x0000010B, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
static int fire_plat_shellLink(FirePlatCom** link, FirePlatCom** file, int* started) {
    typedef HRESULT (WINAPI *Init)(void*, DWORD);
    typedef HRESULT (WINAPI *Create)(const GUID*, void*, DWORD, const GUID*, void**);
    Init init = (Init)(void*)fire_plat_function(L"ole32.dll", "CoInitializeEx");
    Create create = (Create)(void*)fire_plat_function(L"ole32.dll", "CoCreateInstance");
    *link = NULL; *file = NULL; *started = 0;
    if (!init || !create) return 0;
    *started = init(NULL, 2 /* COINIT_APARTMENTTHREADED */) >= 0;   /* (another model on this thread already: COM works all the same) */
    if (create(&g_platShellLink, NULL, 1 /* CLSCTX_INPROC_SERVER */, &g_platIShellLinkW, (void**)link) < 0) { *link = NULL; return 0; }
    if (FIRE_PLAT_CALL(*link, 0, (FirePlatCom*, const GUID*, void**), (*link, &g_platIPersistFile, (void**)file)) < 0) { *file = NULL; return 0; }
    return 1;
}
static void fire_plat_shellLinkEnd(FirePlatCom* link, FirePlatCom* file, int started) {
    typedef void (WINAPI *Uninit)(void);
    Uninit end = (Uninit)(void*)fire_plat_function(L"ole32.dll", "CoUninitialize");
    if (file) FIRE_PLAT_CALL(file, 2, (FirePlatCom*), (file));
    if (link) FIRE_PLAT_CALL(link, 2, (FirePlatCom*), (link));
    if (started && end) end();
}
static Value fire_plat_WriteShortcut(Value path, Value target, Value args, Value folder, Value comment, Value icon, Value iconIndex) {
    FirePlatCom* link;
    FirePlatCom* file;
    int started, ok = 0;
    if (fire_plat_shellLink(&link, &file, &started)) {
        wchar_t* p = fire_plat_wide(path);
        wchar_t* t = fire_plat_wide(target);
        wchar_t* a = fire_plat_wide(args);
        wchar_t* d = fire_plat_wide(folder);
        wchar_t* c = fire_plat_wide(comment);
        wchar_t* i = fire_plat_wide(icon);
        ok = FIRE_PLAT_CALL(link, 20, (FirePlatCom*, LPCWSTR), (link, t)) >= 0;
        if (*a) ok = FIRE_PLAT_CALL(link, 11, (FirePlatCom*, LPCWSTR), (link, a)) >= 0 && ok;
        if (*d) ok = FIRE_PLAT_CALL(link, 9, (FirePlatCom*, LPCWSTR), (link, d)) >= 0 && ok;
        if (*c) ok = FIRE_PLAT_CALL(link, 7, (FirePlatCom*, LPCWSTR), (link, c)) >= 0 && ok;
        if (*i) ok = FIRE_PLAT_CALL(link, 17, (FirePlatCom*, LPCWSTR, int), (link, i, (int)iconIndex.i)) >= 0 && ok;
        ok = ok && FIRE_PLAT_CALL(file, 6, (FirePlatCom*, LPCWSTR, BOOL), (file, p, TRUE)) >= 0;
        free(p); free(t); free(a); free(d); free(c); free(i);
    }
    fire_plat_shellLinkEnd(link, file, started);
    return Bool(ok != 0);
}
static Value fire_plat_ShortcutTarget(Value path, OwnList* list) {
    FirePlatCom* link;
    FirePlatCom* file;
    int started;
    Value r = Undef();
    if (fire_plat_shellLink(&link, &file, &started)) {
        wchar_t* p = fire_plat_wide(path);
        wchar_t* out = (wchar_t*)calloc(32768, sizeof(wchar_t));
        if (out == NULL) allocFailed();
        if (FIRE_PLAT_CALL(file, 5, (FirePlatCom*, LPCWSTR, DWORD), (file, p, 0)) >= 0
            && FIRE_PLAT_CALL(link, 3, (FirePlatCom*, LPWSTR, int, void*, DWORD), (link, out, 32767, NULL, 4 /* SLGP_RAWPATH */)) >= 0) r = fire_plat_wstr(out, list);
        free(out);
        free(p);
    }
    fire_plat_shellLinkEnd(link, file, started);
    return r;
}

/* is the full path one of the files? */
static int fire_plat_among(wchar_t* const* files, size_t count, const wchar_t* path) {
    size_t i;
    for (i = 0; i < count; i++) if (_wcsicmp(files[i], path) == 0) return 1;
    return 0;
}
/* Does the Restart Manager have to be asked about this file? It takes long for each one (a few hundred programs and libraries are a minute), so it gets only what somebody holds: Windows
 * refuses to open a program or a library for writing while it is loaded, and other files for deleting while they are open without leave for it. 2: this process may not ask (a folder for
 * administrators). A program or library is then looked for in the processes (fire_plat_modulesUse), another file is left out: the process with the rights looks once more. */
static int fire_plat_mayBeUsed(const wchar_t* path) {
    static const wchar_t* const images[] = { L".exe", L".dll", L".com", L".ocx", L".cpl", L".scr" };
    size_t n = wcslen(path);
    HANDLE h;
    int i, image = 0;
    for (i = 0; i < 6; i++) if (n > 4 && _wcsicmp(path + n - 4, images[i]) == 0) image = 1;
    h = CreateFileW(path, image ? FILE_WRITE_DATA : DELETE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, NULL);
    if (h == INVALID_HANDLE_VALUE) {
        DWORD e = GetLastError();
        return e == ERROR_SHARING_VIOLATION ? 1 : image && e == ERROR_ACCESS_DENIED ? 2 : 0;
    }
    CloseHandle(h);
    return 0;
}
/* has the process loaded a program or a library of the folder that is one of the files? (a process of another user does not say) */
static int fire_plat_modulesUse(DWORD pid, const wchar_t* dir, size_t dirLen, wchar_t* const* files, size_t count) {
    typedef BOOL (WINAPI *Modules)(HANDLE, HMODULE*, DWORD, DWORD*, DWORD);
    typedef DWORD (WINAPI *ModuleName)(HANDLE, HMODULE, LPWSTR, DWORD);
    Modules modules = (Modules)(void*)GetProcAddress(GetModuleHandleA("kernel32.dll"), "K32EnumProcessModulesEx");
    ModuleName name = (ModuleName)(void*)GetProcAddress(GetModuleHandleA("kernel32.dll"), "K32GetModuleFileNameExW");
    HMODULE* list;
    wchar_t* path;
    DWORD needed = 0, i;
    int found = 0;
    HANDLE h;
    if (!modules || !name) return 0;
    h = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!h) return 0;
    list = (HMODULE*)calloc(2048, sizeof(HMODULE));
    path = (wchar_t*)calloc(32768, sizeof(wchar_t));
    if (list && path && modules(h, list, 2048 * sizeof(HMODULE), &needed, 3 /* LIST_MODULES_ALL */)) {
        needed /= sizeof(HMODULE);
        for (i = 0; i < needed && i < 2048 && !found; i++) {
            if (!name(h, list[i], path, 32767)) continue;
            found = _wcsnicmp(path, dir, dirLen) == 0 && path[dirLen] == L'\\' && fire_plat_among(files, count, path);
        }
    }
    free(list);
    free(path);
    CloseHandle(h);
    return found;
}
/* the programs that run out of `folder` or use one of `files` (the Restart Manager knows those; without it - Wine - only the programs whose file lies in the folder) */
static Value fire_plat_ProgramsUsing(Value folder, Value files, Value only, OwnList* list) {
    typedef struct Unique { DWORD pid; FILETIME start; } Unique;
    typedef struct Info { Unique process; WCHAR app[256]; WCHAR service[64]; int type; ULONG status; DWORD session; BOOL restartable; } Info;
    typedef DWORD (WINAPI *Start)(DWORD*, DWORD, WCHAR*);
    typedef DWORD (WINAPI *Register)(DWORD, UINT, LPCWSTR*, UINT, Unique*, UINT, LPCWSTR*);
    typedef DWORD (WINAPI *GetList)(DWORD, UINT*, UINT*, Info*, DWORD*);
    typedef DWORD (WINAPI *End)(DWORD);
    typedef BOOL (WINAPI *ImageName)(HANDLE, DWORD, LPWSTR, PDWORD);
    Start start = (Start)(void*)fire_plat_function(L"rstrtmgr.dll", "RmStartSession");
    Register reg = (Register)(void*)fire_plat_function(L"rstrtmgr.dll", "RmRegisterResources");
    GetList get = (GetList)(void*)fire_plat_function(L"rstrtmgr.dll", "RmGetList");
    End end = (End)(void*)fire_plat_function(L"rstrtmgr.dll", "RmEndSession");
    ImageName image = (ImageName)(void*)GetProcAddress(GetModuleHandleA("kernel32.dll"), "QueryFullProcessImageNameW");
    FirePlatText t = { NULL, 0, 0 };
    DWORD users[256];
    UINT userCount = 0, i;
    wchar_t* dir = fire_plat_wide(folder);
    size_t dirLen = wcslen(dir);
    DWORD session = 0;
    WCHAR key[64] = { 0 };
    wchar_t** all = NULL;      /* the files */
    size_t allCount = 0, at;
    LPCWSTR* names = NULL;     /* those the Restart Manager is asked about */
    UINT count = 0;
    int modules = 0, onlyFiles = only.i != 0;
    HANDLE snap;
    if (files.kind == K_Array && arrOf(files)->length > 0) {
        allCount = (size_t)arrOf(files)->length;
        all = (wchar_t**)calloc(allCount, sizeof(wchar_t*));
        names = (LPCWSTR*)calloc(allCount, sizeof(LPCWSTR));
        if (all == NULL || names == NULL) allocFailed();
        for (at = 0; at < allCount; at++) all[at] = fire_plat_wide(arrItems(arrOf(files))[at]);
    }
    /* (thousands of files and every process: the other fire threads - the one with the window - go on meanwhile; no value of the runtime is touched from here on) */
#if defined(FIRE_THREADS) || defined(FIRE_LIBRARY)
    gilRelease();
#endif
    while (dirLen > 0 && (dir[dirLen - 1] == L'\\' || dir[dirLen - 1] == L'/')) dir[--dirLen] = 0;
    for (at = 0; at < allCount; at++) {
        int used = fire_plat_mayBeUsed(all[at]);
        if (used == 1) names[count++] = all[at];
        if (used) modules = 1;   /* (the Restart Manager does not name every program either) */
    }
    if (count > 0 && start && reg && get && end && start(&session, 0, key) == 0) {
        /* (all at once: every call has a price of its own) */
        int good = reg(session, count, names, 0, NULL, 0, NULL) == 0;
        if (good) {
            UINT needed = 0, got = 0;
            DWORD reasons = 0;
            Info* infos = NULL;
            DWORD e = get(session, &needed, &got, NULL, &reasons);
            if (e == ERROR_MORE_DATA && needed > 0) {
                got = needed + 8;
                infos = (Info*)calloc(got, sizeof(Info));
                if (infos != NULL && get(session, &needed, &got, infos, &reasons) == 0) for (i = 0; i < got && userCount < 256; i++) users[userCount++] = infos[i].process.pid;
                free(infos);
            }
        }
        end(session);
    }
    free((void*)names);
    snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W p;
        BOOL more;
        p.dwSize = sizeof p;
        for (more = Process32FirstW(snap, &p); more; more = Process32NextW(snap, &p)) {
            wchar_t* path;
            DWORD size = 32767;
            HANDLE h;
            int uses = 0;
            if (p.th32ProcessID == GetCurrentProcessId() || p.th32ProcessID == 0) continue;
            for (i = 0; i < userCount; i++) if (users[i] == p.th32ProcessID) uses = 1;
            path = (wchar_t*)calloc(32768, sizeof(wchar_t));
            if (path == NULL) break;
            h = OpenProcess(0x1000 /* PROCESS_QUERY_LIMITED_INFORMATION */, FALSE, p.th32ProcessID);
            if (h && (!image || !image(h, 0, path, &size))) path[0] = 0;
            if (h) CloseHandle(h);
            if (dirLen && _wcsnicmp(path, dir, dirLen) == 0 && path[dirLen] == L'\\') uses = uses || !onlyFiles || fire_plat_among(all, allCount, path);
            if (!uses && modules && dirLen) uses = fire_plat_modulesUse(p.th32ProcessID, dir, dirLen, all, allCount);
            if (uses) {
                char* name = fire_plat_narrow(p.szExeFile);
                char* file = fire_plat_narrow(path);
                size_t nl = strlen(name);
                if (nl > 4 && _stricmp(name + nl - 4, ".exe") == 0) name[nl - 4] = 0;
                fire_plat_putProcess(&t, (long)p.th32ProcessID, name, file);
                free(name);
                free(file);
            }
            free(path);
        }
        CloseHandle(snap);
    }
#if defined(FIRE_THREADS) || defined(FIRE_LIBRARY)
    gilAcquire();
#endif
    for (at = 0; at < allCount; at++) free(all[at]);
    free((void*)all);
    free(dir);
    return fire_plat_take(&t, list);
}
typedef struct FirePlatClose { DWORD pid; int asked; } FirePlatClose;
static BOOL CALLBACK fire_plat_closeWindow(HWND w, LPARAM p) {
    FirePlatClose* c = (FirePlatClose*)p;
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (pid == c->pid && IsWindowVisible(w) && GetWindow(w, GW_OWNER) == NULL && PostMessageW(w, WM_CLOSE, 0, 0)) c->asked = 1;
    return TRUE;
}
static BOOL CALLBACK fire_plat_findWindow(HWND w, LPARAM p) {
    FirePlatClose* c = (FirePlatClose*)p;
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    if (pid == c->pid && IsWindowVisible(w) && GetWindow(w, GW_OWNER) == NULL) c->asked = 1;
    return TRUE;
}
static Value fire_plat_HasWindow(Value pid) {
    FirePlatClose c;
    c.pid = (DWORD)pid.i;
    c.asked = 0;
    EnumWindows(fire_plat_findWindow, (LPARAM)&c);
    return Bool(c.asked != 0);
}
static Value fire_plat_RequestClose(Value pid) {
    FirePlatClose c;
    c.pid = (DWORD)pid.i;
    c.asked = 0;
    EnumWindows(fire_plat_closeWindow, (LPARAM)&c);
    return Bool(c.asked != 0);
}

/* a name that stands for another place: a symbolic link or a junction (not the placeholder of a file that lies in a cloud) */
static int fire_plat_linkW(const wchar_t* w) {
    WIN32_FIND_DATAW f;
    HANDLE h;
    DWORD a = GetFileAttributesW(w);
    if (a == INVALID_FILE_ATTRIBUTES || !(a & FILE_ATTRIBUTE_REPARSE_POINT)) return 0;
    h = FindFirstFileW(w, &f);
    if (h == INVALID_HANDLE_VALUE) return 1;
    FindClose(h);
    return (f.dwReserved0 & 0x20000000UL) != 0;   /* IsReparseTagNameSurrogate */
}
static Value fire_plat_IsLink(Value path) {
    wchar_t* w = fire_plat_wide(path);
    int r = fire_plat_linkW(w);
    free(w);
    return Bool(r != 0);
}
static Value fire_plat_Sync(Value path, Value all) {
    wchar_t* w = fire_plat_wide(path);
    HANDLE h = all.i ? INVALID_HANDLE_VALUE : CreateFileW(w, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, 0, NULL);
    int ok = h != INVALID_HANDLE_VALUE && FlushFileBuffers(h);
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    free(w);
    return Bool(ok != 0);
}
static Value fire_plat_CanWrite(Value path) { (void)path; return Bool(true); }   /* (only trying tells) */
/* what went wrong as a text; its first character is the kind: 1 no permission, 2 in use, 3 no space, 0 something else */
static Value fire_plat_failed(DWORD code, OwnList* list) {
    char text[64];
    wchar_t whole[600];
    wchar_t kind = code == ERROR_ACCESS_DENIED || code == ERROR_WRITE_PROTECT ? L'1' : code == ERROR_SHARING_VIOLATION || code == ERROR_LOCK_VIOLATION ? L'2' : code == ERROR_DISK_FULL || code == ERROR_HANDLE_DISK_FULL ? L'3' : L'0';
    wchar_t* w = NULL;
    Value r;
    if (FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, code, 0, (LPWSTR)(void*)&w, 0, NULL) > 0 && w != NULL) {
        size_t n = wcslen(w);
        while (n > 0 && w[n - 1] <= L' ') w[--n] = 0;
        if (n > 598) n = 598;
        whole[0] = kind;
        memcpy(whole + 1, w, n * sizeof(wchar_t));
        whole[n + 1] = 0;
        r = fire_plat_wstr(whole, list);
        LocalFree(w);
        return r;
    }
    snprintf(text, sizeof text, "%cerror %lu", (char)kind, (unsigned long)code);
    return fire_plat_str(text, list);
}
/* Virus scanners, the indexer and the like open a new file for a moment: it is worth another try (two seconds at most). */
static int fire_plat_busy(DWORD code, int* tries) {
    if ((code != ERROR_ACCESS_DENIED && code != ERROR_SHARING_VIOLATION && code != ERROR_LOCK_VIOLATION) || ++*tries > 20) return 0;
    Sleep(100);
    return 1;
}
/* renames a file or a link; replace: what is there goes in the same step. undefined, or what went wrong */
static Value fire_plat_Move(Value from, Value to, Value replace, OwnList* list) {
    int tries = 0;
    wchar_t* a = fire_plat_wide(from);
    wchar_t* b = fire_plat_wide(to);
    DWORD code;
    do { code = MoveFileExW(a, b, MOVEFILE_WRITE_THROUGH | (replace.i ? MOVEFILE_REPLACE_EXISTING : 0)) ? 0 : GetLastError(); } while (fire_plat_busy(code, &tries));
    free(a);
    free(b);
    return code == 0 ? Undef() : fire_plat_failed(code, list);
}
/* deletes a file or a link, never what it points to; not there: nothing to do */
static Value fire_plat_Unlink(Value path, OwnList* list) {
    wchar_t* w = fire_plat_wide(path);
    DWORD a = GetFileAttributesW(w), code = 0;
    int tries = 0;
    if (a != INVALID_FILE_ATTRIBUTES) {
        if (a & FILE_ATTRIBUTE_READONLY) SetFileAttributesW(w, a & ~(DWORD)FILE_ATTRIBUTE_READONLY);
        if (a & FILE_ATTRIBUTE_DIRECTORY) code = !fire_plat_linkW(w) ? ERROR_ACCESS_DENIED : RemoveDirectoryW(w) ? 0 : GetLastError();
        else do { code = DeleteFileW(w) ? 0 : GetLastError(); } while (fire_plat_busy(code, &tries));
        if (code == ERROR_FILE_NOT_FOUND) code = 0;
    }
    free(w);
    return code == 0 ? Undef() : fire_plat_failed(code, list);
}
static Value fire_plat_PublicFiles(void) { return Bool(true); }

/* whether only administrators and the system can change what lies at `path` or put something else in its place: the owners and the lists of rights of all its folders */
typedef DWORD (WINAPI *FirePlatGetSecurity)(LPWSTR, int, SECURITY_INFORMATION, PSID*, PSID*, PACL*, PACL*, PSECURITY_DESCRIPTOR*);
typedef BOOL (WINAPI *FirePlatSidText)(PSID, LPWSTR*);
typedef BOOL (WINAPI *FirePlatFromText)(LPCWSTR, DWORD, PSECURITY_DESCRIPTOR*, PULONG);
/* Wine keeps no users apart: everything belongs to the one who runs it, so that one stands for the administrators there (never on Windows, whose ntdll has no such function) */
static int fire_plat_isWine(void) { return fire_plat_function(L"ntdll.dll", "wine_get_version") != NULL; }
static int fire_plat_isSelf(PSID sid) {
    HANDLE token = NULL;
    DWORD n = 0;
    TOKEN_USER* user;
    int r = 0;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) return 0;
    GetTokenInformation(token, TokenUser, NULL, 0, &n);
    user = n > 0 ? (TOKEN_USER*)malloc(n) : NULL;
    if (user != NULL && GetTokenInformation(token, TokenUser, user, n, &n)) r = EqualSid(user->User.Sid, sid) != 0;
    free(user);
    CloseHandle(token);
    return r;
}
/* whether this user made it (what an administrator makes belongs to the group: TokenOwner) */
static Value fire_plat_IsMine(Value path) {
    FirePlatGetSecurity get = (FirePlatGetSecurity)(void*)fire_plat_function(L"advapi32.dll", "GetNamedSecurityInfoW");
    wchar_t* w = fire_plat_wide(path);
    PSID owner = NULL;
    PSECURITY_DESCRIPTOR d = NULL;
    HANDLE token = NULL;
    DWORD n = 0;
    TOKEN_OWNER* mine;
    int r = 0;
    if (get != NULL && get(w, 1 /* SE_FILE_OBJECT */, OWNER_SECURITY_INFORMATION, &owner, NULL, NULL, NULL, &d) == ERROR_SUCCESS && owner != NULL) {
        r = fire_plat_isSelf(owner);
        if (!r && OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
            GetTokenInformation(token, TokenOwner, NULL, 0, &n);
            mine = n > 0 ? (TOKEN_OWNER*)malloc(n) : NULL;
            if (mine != NULL && GetTokenInformation(token, TokenOwner, mine, n, &n)) r = EqualSid(mine->Owner, owner) != 0;
            free(mine);
            CloseHandle(token);
        }
    }
    if (d != NULL) LocalFree(d);
    free(w);
    return Bool(r != 0);
}
static int fire_plat_trusted(PSID sid) {
    static const wchar_t* const names[] = { L"S-1-5-32-544", L"S-1-5-18", L"S-1-5-80-956008885-3418522649-1831038044-1853292631-2271478464", L"S-1-3-0", NULL };
    FirePlatSidText text = (FirePlatSidText)(void*)fire_plat_function(L"advapi32.dll", "ConvertSidToStringSidW");
    LPWSTR s = NULL;
    int i, r = 0;
    if (text == NULL || sid == NULL || !text(sid, &s)) return 0;
    for (i = 0; names[i] != NULL; i++) if (wcscmp(s, names[i]) == 0) r = 1;
    LocalFree(s);
    return r || (fire_plat_isWine() && fire_plat_isSelf(sid));
}
/* the rights of a folder this package makes for everybody: a list of its own, nothing of the folder above (Program Files is like that) */
static const wchar_t fire_plat_ownRights[] = L"O:BAD:PAI(A;OICI;FA;;;BA)(A;OICI;FA;;;SY)(A;OICI;0x1200a9;;;BU)";
/* Whether an owner and a list of rights keep others out. place: 0 a folder above ours: nobody may rename, delete or exchange what is in it or itself; to add something is no way into a
 * folder with a list of its own. 1 our folder, there already: nobody may change anything in it, nor what will be made in it. 2 the root of a drive: as 0, but it cannot be renamed or
 * deleted itself (a drive for data gives everybody "modify", with DELETE in it). */
static int fire_plat_keepsOut(PSID owner, PACL acl, int place) {
    const DWORD above = FILE_DELETE_CHILD | WRITE_DAC | WRITE_OWNER | GENERIC_ALL;
    const DWORD bad = place == 2 ? above : place == 0 ? above | DELETE : above | DELETE | FILE_WRITE_DATA | FILE_APPEND_DATA | FILE_WRITE_ATTRIBUTES | GENERIC_WRITE;
    int i;
    if (acl == NULL || !fire_plat_trusted(owner)) return 0;
    for (i = 0; i < (int)acl->AceCount; i++) {
        ACE_HEADER* ace = NULL;
        if (!GetAce(acl, (DWORD)i, (LPVOID*)&ace)) return 0;
        if (ace->AceType == ACCESS_DENIED_ACE_TYPE || (place != 1 && (ace->AceFlags & INHERIT_ONLY_ACE))) continue;
        if (ace->AceType != ACCESS_ALLOWED_ACE_TYPE) return 0;
        if ((((ACCESS_ALLOWED_ACE*)ace)->Mask & bad) && !fire_plat_trusted((PSID)&((ACCESS_ALLOWED_ACE*)ace)->SidStart)) return 0;
    }
    return 1;
}
static int fire_plat_privateAt(wchar_t* w, int place) {
    FirePlatGetSecurity get = (FirePlatGetSecurity)(void*)fire_plat_function(L"advapi32.dll", "GetNamedSecurityInfoW");
    PSID owner = NULL;
    PACL acl = NULL;
    PSECURITY_DESCRIPTOR d = NULL;
    int ok;
    if (get == NULL || fire_plat_linkW(w)) return 0;
    if (get(w, 1 /* SE_FILE_OBJECT */, OWNER_SECURITY_INFORMATION | DACL_SECURITY_INFORMATION, &owner, NULL, &acl, NULL, &d) != ERROR_SUCCESS) return 0;
    ok = fire_plat_keepsOut(owner, acl, place);
    if (d != NULL) LocalFree(d);
    return ok;
}
/* the same for rights as a text (SDDL; "": those of a folder this package makes) - for tests with the lists real systems have */
static Value fire_plat_KeepsOut(Value text, Value place) {
    FirePlatFromText from = (FirePlatFromText)(void*)fire_plat_function(L"advapi32.dll", "ConvertStringSecurityDescriptorToSecurityDescriptorW");
    wchar_t* w = fire_plat_wide(text);
    PSECURITY_DESCRIPTOR d = NULL;
    PSID owner = NULL;
    PACL acl = NULL;
    BOOL has = FALSE, given = FALSE;
    int ok = from != NULL && from(w[0] != 0 ? w : fire_plat_ownRights, 1, &d, NULL) && GetSecurityDescriptorOwner(d, &owner, &given) && GetSecurityDescriptorDacl(d, &has, &acl, &given);
    ok = ok && fire_plat_keepsOut(owner, has ? acl : NULL, (int)place.i);
    if (d != NULL) LocalFree(d);
    free(w);
    return Bool(ok != 0);
}
/* (folders that are not there yet are made by this package, with rights of their own) */
static Value fire_plat_IsPrivate(Value path, Value own) {
    wchar_t* w = fire_plat_wide(path);
    size_t i, n = wcslen(w);
    int ok = n >= 3 && w[1] == L':' && (w[2] == L'\\' || w[2] == L'/');
    (void)own;
    for (i = 3; ok && i <= n; i++) {
        wchar_t c = w[i];
        int there;
        if (i > 3 && c != 0 && c != L'\\' && c != L'/') continue;
        w[i] = 0;
        there = GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES;
        if (there || i == 3) ok = fire_plat_privateAt(w, i >= n ? 1 : i == 3 ? 2 : 0);
        w[i] = c;
        if (!there) break;
    }
    free(w);
    return Bool(ok != 0);
}
/* Makes the folder; false when it exists. 1: all may read it, only administrators change it; else the rights of the folder above */
static Value fire_plat_MakeFolder(Value path, Value kind) {
    wchar_t* w = fire_plat_wide(path);
    SECURITY_ATTRIBUTES a;
    PSECURITY_DESCRIPTOR d = NULL;
    BOOL ok = TRUE;
    a.nLength = sizeof a;
    a.bInheritHandle = FALSE;
    if (kind.i == 1) {
        FirePlatFromText from = (FirePlatFromText)(void*)fire_plat_function(L"advapi32.dll", "ConvertStringSecurityDescriptorToSecurityDescriptorW");
        ok = from != NULL && from(fire_plat_ownRights, 1, &d, NULL);
    }
    a.lpSecurityDescriptor = d;
    ok = ok && CreateDirectoryW(w, d != NULL ? &a : NULL);
    if (d != NULL) LocalFree(d);
    free(w);
    return Bool(ok != 0);
}
/* a file only one process can have; it goes away with it. 0: another has it */
static Value fire_plat_Lock(Value path) {
    wchar_t* w = fire_plat_wide(path);
    int tries = 15;    /* (half a second at most: another installation holds it much longer) */
    HANDLE h;
    do { h = CreateFileW(w, GENERIC_WRITE | DELETE, 0, NULL, OPEN_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE | FILE_FLAG_OPEN_REPARSE_POINT, NULL); }
    while (h == INVALID_HANDLE_VALUE && fire_plat_busy(GetLastError(), &tries));
    free(w);
    return Int(h == INVALID_HANDLE_VALUE ? 0 : (int64_t)(intptr_t)h);
}
static Value fire_plat_Unlock(Value lock, Value path) { (void)path; return Bool(lock.i != 0 && CloseHandle((HANDLE)(intptr_t)lock.i)); }
static int fire_plat_random(unsigned char* b, unsigned long n) {
    typedef BOOLEAN (WINAPI *Generate)(PVOID, ULONG);
    Generate g = (Generate)(void*)fire_plat_function(L"advapi32.dll", "SystemFunction036");   /* RtlGenRandom */
    return g != NULL && g(b, n);
}

#elif defined(FIRE_PLAT_POSIX)
/* ---- Linux, macOS, BSD ------------------------------------------------------------------------------------------------------------------------- */
static Value fire_plat_KnownFolder(Value which, OwnList* list) { (void)which; (void)list; return Undef(); }
static Value fire_plat_FreeSpace(Value path) {
    char* p = fire_plat_utf8(path);
    struct statvfs s;
    int ok = statvfs(p, &s) == 0;
    free(p);
    return Int(ok ? (int64_t)s.f_bavail * (int64_t)(s.f_frsize ? s.f_frsize : s.f_bsize) : -1);
}
/* whoever may read it may start it */
static Value fire_plat_SetExecutable(Value path) {
    char* p = fire_plat_utf8(path);
    struct stat s;
    int ok = stat(p, &s) == 0 && S_ISREG(s.st_mode) && chmod(p, (s.st_mode & 07777) | ((s.st_mode & 0444) >> 2)) == 0;
    free(p);
    return Bool(ok);
}
static Value fire_plat_IsExecutable(Value path) {
    char* p = fire_plat_utf8(path);
    struct stat s;
    int ok = stat(p, &s) == 0 && S_ISREG(s.st_mode) && (s.st_mode & 0111) != 0;
    free(p);
    return Bool(ok);
}
static Value fire_plat_Link(Value target, Value link) {
    char* t = fire_plat_utf8(target);
    char* l = fire_plat_utf8(link);
    int ok = symlink(t, l) == 0;
    free(t);
    free(l);
    return Bool(ok);
}
/* where a link points to, as it is written (undefined: no link) */
static Value fire_plat_ReadLink(Value path, OwnList* list) {
    char* p = fire_plat_utf8(path);
    char out[4097];
    ssize_t n = readlink(p, out, sizeof out - 1);
    free(p);
    if (n < 0) return Undef();
    out[n] = 0;
    return fire_plat_str(out, list);
}
/* everybody may create files in the folder; only the owner of a file (or of the folder) may delete it, as in /tmp */
static Value fire_plat_UsersWrite(Value path) {
    char* p = fire_plat_utf8(path);
    struct stat s;
    int ok = lstat(p, &s) == 0 && S_ISDIR(s.st_mode) && chmod(p, 01777) == 0;
    free(p);
    return Bool(ok);
}
static Value fire_plat_DeleteAtRestart(Value path) {
    char* p = fire_plat_utf8(path);
    int ok = remove(p) == 0 || errno == ENOENT;
    free(p);
    return Bool(ok);
}
static Value fire_plat_Registry(Value op, Value machine, Value key, Value name, Value value, Value type, OwnList* list) {
    (void)machine; (void)key; (void)name; (void)value; (void)type;
    if (op.i == 0) return Undef();
    if (op.i == 1) return Int(0);
    if (op.i == 6 || op.i == 7) return fire_plat_str("", list);
    return Bool(false);
}
static Value fire_plat_Notify(Value what) { (void)what; return Bool(false); }
static Value fire_plat_WriteShortcut(Value path, Value target, Value args, Value folder, Value comment, Value icon, Value iconIndex) {
    (void)path; (void)target; (void)args; (void)folder; (void)comment; (void)icon; (void)iconIndex;
    return Bool(false);
}
static Value fire_plat_ShortcutTarget(Value path, OwnList* list) { (void)path; (void)list; return Undef(); }

/* does `path` lie in the folder `dir` (of `n` characters, without a separator at its end)? */
static int fire_plat_in(const char* path, const char* dir, size_t n) { return strncmp(path, dir, n) == 0 && path[n] == '/'; }
/* one of the files? They begin with the folder as it was given (`skip` characters), `path` with its real path (`n`). A line of maps ends with a line feed, a deleted file with a remark. */
static int fire_plat_among(Value files, size_t skip, const char* path, size_t n) {
    char text[4400];
    size_t len;
    FireLen i;
    int found = 0;
    snprintf(text, sizeof text, "%s", path + n);
    len = strlen(text);
    if (len && text[len - 1] == '\n') text[--len] = 0;
    if (len > 10 && strcmp(text + len - 10, " (deleted)") == 0) text[len - 10] = 0;
    for (i = 0; !found && files.kind == K_Array && i < arrOf(files)->length; i++) {
        char* f = fire_plat_utf8(arrItems(arrOf(files))[i]);
        found = strlen(f) > skip && strcmp(f + skip, text) == 0;
        free(f);
    }
    return found;
}
/* The programs that run out of `folder` or have a file of it open or mapped (`only`: one of `files`, full paths): /proc (Linux). Processes of other users are not readable: only root sees them. */
static Value fire_plat_ProgramsUsing(Value folder, Value files, Value only, OwnList* list) {
    FirePlatText t = { NULL, 0, 0 };
    char* given = fire_plat_utf8(folder);
    char* dir = realpath(given, NULL);
    size_t n = dir ? strlen(dir) : 0;
    DIR* proc = dir && n > 1 ? opendir("/proc") : NULL;
    struct dirent* e;
    size_t skip = strlen(given);
    while (skip > 1 && given[skip - 1] == '/') skip--;
    while (proc && (e = readdir(proc)) != NULL) {
        char name[4200], file[4097], line[4352];
        ssize_t got;
        int uses;
        long pid = strtol(e->d_name, NULL, 10);
        FILE* f;
        if (pid <= 0 || pid == (long)getpid()) continue;
        snprintf(name, sizeof name, "/proc/%ld/exe", pid);
        got = readlink(name, file, sizeof file - 1);
        file[got > 0 ? got : 0] = 0;
        uses = fire_plat_in(file, dir, n) && (!only.i || fire_plat_among(files, skip, file, n));
        if (!uses) {
            snprintf(name, sizeof name, "/proc/%ld/maps", pid);
            f = fopen(name, "r");
            while (f && !uses && fgets(line, sizeof line, f)) { char* at = strchr(line, '/'); if (at && fire_plat_in(at, dir, n) && (!only.i || fire_plat_among(files, skip, at, n))) uses = 1; }
            if (f) fclose(f);
        }
        if (!uses) {
            DIR* fds;
            struct dirent* d;
            snprintf(name, sizeof name, "/proc/%ld/fd", pid);
            fds = opendir(name);
            while (fds && !uses && (d = readdir(fds)) != NULL) {
                if (d->d_name[0] == '.') continue;
                snprintf(name, sizeof name, "/proc/%ld/fd/%s", pid, d->d_name);
                got = readlink(name, line, sizeof line - 1);
                if (got <= 0) continue;
                line[got] = 0;
                uses = fire_plat_in(line, dir, n) && (!only.i || fire_plat_among(files, skip, line, n));
            }
            if (fds) closedir(fds);
        }
        if (uses) {
            char* gone = strstr(file, " (deleted)");
            const char* base;
            if (gone && gone[10] == 0) *gone = 0;
            base = strrchr(file, '/');
            fire_plat_putProcess(&t, pid, base ? base + 1 : e->d_name, file);
        }
    }
    if (proc) closedir(proc);
    free(dir);
    free(given);
    return fire_plat_take(&t, list);
}

/* X11: the windows of a process that can be closed as by the cross of their frame (WM_DELETE_WINDOW). libX11 is looked up when it is needed; without it, without a display
 * or under Wayland there are none. */
#if !defined(__APPLE__)
typedef unsigned long FirePlatXid;
typedef struct FirePlatXMessage {
    int type; unsigned long serial; int sent; void* display; FirePlatXid window; FirePlatXid message; int format; long data[5];
} FirePlatXMessage;
typedef union FirePlatXEvent { FirePlatXMessage message; long pad[24]; } FirePlatXEvent;
typedef struct FirePlatX {
    void* lib;
    void* display;
    int (*property)(void*, FirePlatXid, FirePlatXid, long, long, int, FirePlatXid, FirePlatXid*, int*, unsigned long*, unsigned long*, unsigned char**);
    int (*release)(void*);
    FirePlatXid pidAtom, protocols, deleteWindow, clientList, machine;
} FirePlatX;
static int fire_plat_xError(void* display, void* event) { (void)display; (void)event; return 0; }   /* (a window that is gone meanwhile) */
/* the 32-bit values (as long) or the text of a property; NULL: none */
static unsigned char* fire_plat_xProperty(FirePlatX* x, FirePlatXid w, FirePlatXid name, int format, unsigned long* count) {
    FirePlatXid type = 0;
    int got = 0;
    unsigned long left = 0;
    unsigned char* data = NULL;
    *count = 0;
    if (x->property(x->display, w, name, 0, 65536, 0, 0, &type, &got, count, &left, &data) != 0) return NULL;
    if (data != NULL && (got != format || *count == 0)) { x->release(data); return NULL; }
    return data;
}
static int fire_plat_xIsOf(FirePlatX* x, FirePlatXid w, long pid) {
    char host[256];
    unsigned long n, i;
    int ok = 0;
    unsigned char* p = fire_plat_xProperty(x, w, x->pidAtom, 32, &n);
    if (p == NULL) return 0;
    ok = ((long*)(void*)p)[0] == pid;
    x->release(p);
    if (!ok) return 0;
    /* (a program on another machine has a process id of its own) */
    p = fire_plat_xProperty(x, w, x->machine, 8, &n);
    if (p != NULL) {
        host[sizeof host - 1] = 0;
        if (gethostname(host, sizeof host - 1) == 0 && (strlen(host) != n || memcmp(host, p, n) != 0)) ok = 0;
        x->release(p);
    }
    if (!ok) return 0;
    p = fire_plat_xProperty(x, w, x->protocols, 32, &n);
    ok = 0;
    for (i = 0; p != NULL && i < n; i++) if (((unsigned long*)(void*)p)[i] == x->deleteWindow) ok = 1;
    if (p != NULL) x->release(p);
    return ok;
}
/* the number of these windows; `ask`: they are asked to close */
static int fire_plat_xWindows(long pid, int ask) {
    static const char* const names[] = { "libX11.so.6", "libX11.so", NULL };
    typedef int (*XErrors)(void*, void*);
    FirePlatX x;
    XErrors (*errors)(XErrors), before = NULL;
    void* (*open)(const char*);
    int (*closeDisplay)(void*);
    FirePlatXid (*atom)(void*, const char*, int);
    FirePlatXid (*rootOf)(void*);
    int (*tree)(void*, FirePlatXid, FirePlatXid*, FirePlatXid*, FirePlatXid**, unsigned int*);
    int (*send)(void*, FirePlatXid, int, long, FirePlatXEvent*);
    int (*sync)(void*, int);
    FirePlatXid root, none1, none2;
    FirePlatXid* children = NULL;
    unsigned char* list;
    unsigned long n = 0, i;
    unsigned int m = 0;
    int k, found = 0;
    const char* where = getenv("DISPLAY");
    if (where == NULL || *where == 0) return 0;
    memset(&x, 0, sizeof x);
    for (k = 0; names[k] != NULL && x.lib == NULL; k++) x.lib = dlopen(names[k], RTLD_NOW | RTLD_LOCAL);
    if (x.lib == NULL) return 0;
#define FIRE_PLAT_X(f, name) (*(void**)(void*)&(f) = dlsym(x.lib, name)) != NULL
    if (FIRE_PLAT_X(errors, "XSetErrorHandler") && FIRE_PLAT_X(open, "XOpenDisplay") && FIRE_PLAT_X(closeDisplay, "XCloseDisplay") && FIRE_PLAT_X(atom, "XInternAtom")
        && FIRE_PLAT_X(rootOf, "XDefaultRootWindow") && FIRE_PLAT_X(tree, "XQueryTree") && FIRE_PLAT_X(send, "XSendEvent") && FIRE_PLAT_X(sync, "XSync")
        && FIRE_PLAT_X(x.property, "XGetWindowProperty") && FIRE_PLAT_X(x.release, "XFree") && (x.display = open(NULL)) != NULL) {
        before = errors(fire_plat_xError);
        x.pidAtom = atom(x.display, "_NET_WM_PID", 0);
        x.protocols = atom(x.display, "WM_PROTOCOLS", 0);
        x.deleteWindow = atom(x.display, "WM_DELETE_WINDOW", 0);
        x.clientList = atom(x.display, "_NET_CLIENT_LIST", 0);
        x.machine = atom(x.display, "WM_CLIENT_MACHINE", 0);
        root = rootOf(x.display);
        list = fire_plat_xProperty(&x, root, x.clientList, 32, &n);
        /* (no window manager: the windows of the screen themselves) */
        if (list == NULL && tree(x.display, root, &none1, &none2, &children, &m)) n = m;
        for (i = 0; i < n; i++) {
            FirePlatXid w = list != NULL ? ((unsigned long*)(void*)list)[i] : children[i];
            FirePlatXEvent e;
            if (!fire_plat_xIsOf(&x, w, pid)) continue;
            found++;
            if (!ask) continue;
            memset(&e, 0, sizeof e);
            e.message.type = 33;   /* ClientMessage */
            e.message.window = w;
            e.message.message = x.protocols;
            e.message.format = 32;
            e.message.data[0] = (long)x.deleteWindow;
            send(x.display, w, 0, 0, &e);
        }
        if (list != NULL) x.release(list);
        if (children != NULL) x.release(children);
        sync(x.display, 0);
        errors(before);
        closeDisplay(x.display);
    }
#undef FIRE_PLAT_X
    dlclose(x.lib);
    return found;
}
#else
static int fire_plat_xWindows(long pid, int ask) { (void)pid; (void)ask; return 0; }
#endif
static Value fire_plat_HasWindow(Value pid) { return Bool(pid.i > 1 && fire_plat_xWindows((long)pid.i, 0) > 0); }
/* its windows as by their cross; one without a window: SIGTERM, what the desktop sends at the end of a session */
static Value fire_plat_RequestClose(Value pid) {
    if (pid.i <= 1) return Bool(false);
    return Bool(fire_plat_xWindows((long)pid.i, 1) > 0 || kill((pid_t)pid.i, SIGTERM) == 0);
}

static Value fire_plat_IsLink(Value path) {
    char* p = fire_plat_utf8(path);
    struct stat s;
    int r = lstat(p, &s) == 0 && S_ISLNK(s.st_mode);
    free(p);
    return Bool(r);
}
/* what was written to the file (`all`: to its whole file system) is on the disk when this returns */
static Value fire_plat_Sync(Value path, Value all) {
    char* p = fire_plat_utf8(path);
    int f = open(p, O_RDONLY | O_NOFOLLOW);
    int ok = 0;
    if (f >= 0) {
#if defined(__linux__) && defined(SYS_syncfs)
        ok = (all.i ? syscall(SYS_syncfs, f) : fsync(f)) == 0;
#else
        if (all.i) { sync(); ok = 1; } else ok = fsync(f) == 0;
#endif
        close(f);
    }
    free(p);
    return Bool(ok);
}
static Value fire_plat_CanWrite(Value path) {
    char* p = fire_plat_utf8(path);
    int ok = access(p, W_OK | X_OK) == 0;
    free(p);
    return Bool(ok);
}
static Value fire_plat_PublicFiles(void) { umask(022); return Bool(true); }
/* what went wrong as a text; its first character is the kind: 1 no permission, 2 in use, 3 no space, 0 something else */
static Value fire_plat_failed(int code, OwnList* list) {
    char text[300];
    snprintf(text, sizeof text, "%c%s", code == EACCES || code == EPERM || code == EROFS ? '1' : code == ETXTBSY || code == EBUSY ? '2' : code == ENOSPC || code == EDQUOT ? '3' : '0', strerror(code));
    return fire_plat_str(text, list);
}
/* renames a file or a link; replace: what is there goes in the same step. undefined, or what went wrong */
static Value fire_plat_Move(Value from, Value to, Value replace, OwnList* list) {
    char* a = fire_plat_utf8(from);
    char* b = fire_plat_utf8(to);
    struct stat s;
    int code = 0;
    if (!replace.i && lstat(b, &s) == 0) code = EEXIST;
    else if (rename(a, b) != 0) code = errno;
    free(a);
    free(b);
    return code == 0 ? Undef() : fire_plat_failed(code, list);
}
/* deletes a file or a link, never what it points to; not there: nothing to do */
static Value fire_plat_Unlink(Value path, OwnList* list) {
    char* p = fire_plat_utf8(path);
    int code = unlink(p) != 0 && errno != ENOENT ? errno : 0;
    free(p);
    return code == 0 ? Undef() : fire_plat_failed(code, list);
}

/* whether only root can change what lies at `path` or put something else in its place: every folder on the way belongs to root and nobody else may write into it. In one with the
 * sticky bit (/tmp) others can add but not replace; that is enough above, not for the last one. `own`: the user of this process counts as root (the tests). */
static int fire_plat_privatePath(const char* given, int own, int depth) {
    size_t n = strlen(given), i;
    char* p = (char*)malloc(n + 1);
    struct stat s;
    int ok = depth < 16 && n > 0 && given[0] == '/' && strstr(given, "/../") == NULL;
    if (p == NULL) allocFailed();
    memcpy(p, given, n + 1);
    for (i = 0; ok && i <= n; i++) {
        char c = p[i];
        size_t end = i == 0 ? 1 : i;
        char keep = p[end];
        if (c != '/' && c != 0) continue;
        if (i > 0 && p[i - 1] == '/') continue;
        p[end] = 0;
        if (lstat(p, &s) != 0) { ok = errno == ENOENT; p[end] = keep; break; }
        if (s.st_uid != 0 && !(own && s.st_uid == geteuid())) ok = 0;
        else if (S_ISLNK(s.st_mode)) {
            /* (what lies before it has no link: ".." of the target can be taken by the text) */
            char target[4097];
            ssize_t got = readlink(p, target, sizeof target - 1);
            char* next = (char*)malloc(n + sizeof target + 2);
            char* t = target;
            size_t base = end;
            if (next == NULL) allocFailed();
            ok = got > 0;
            target[got > 0 ? got : 0] = 0;
            memcpy(next, p, end);
            while (base > 0 && next[base - 1] != '/') base--;
            if (base > 0) base--;
            if (*t == '/') base = 0;
            while (*t == '/') t++;
            while (strncmp(t, "../", 3) == 0 || strcmp(t, "..") == 0) {
                while (base > 0 && next[base - 1] != '/') base--;
                if (base > 0) base--;
                t += t[2] ? 3 : 2;
            }
            if (strncmp(t, "..", 2) == 0 || strstr(t, "/..") != NULL) ok = 0;
            next[base] = 0;
            strcat(next, "/");
            strcat(next, t);
            p[end] = keep;
            strcat(next, p + end);
            ok = ok && fire_plat_privatePath(next, own, depth + 1);
            free(next);
            break;
        } else if ((s.st_mode & 002) || ((s.st_mode & 020) && s.st_gid != 0 && !(own && s.st_gid == getegid()))) {
            ok = keep != 0 && end < n && (s.st_mode & 01000) != 0;
        }
        p[end] = keep;
    }
    free(p);
    return ok;
}
static Value fire_plat_KeepsOut(Value text, Value place) { (void)text; (void)place; return Bool(false); }   /* (Windows) */
static Value fire_plat_IsMine(Value path) {
    char* p = fire_plat_utf8(path);
    struct stat s;
    int r = lstat(p, &s) == 0 && s.st_uid == geteuid();
    free(p);
    return Bool(r);
}
static Value fire_plat_IsPrivate(Value path, Value own) {
    char* p = fire_plat_utf8(path);
    int ok = fire_plat_privatePath(p, own.i != 0, 0);
    free(p);
    return Bool(ok);
}
/* makes the folder, false when anything of that name exists. 0: the rights as usual; 1: others may read it; 2: nobody else gets in */
static Value fire_plat_MakeFolder(Value path, Value kind) {
    char* p = fire_plat_utf8(path);
    int ok = mkdir(p, kind.i == 0 ? 0777 : 0700) == 0 && (kind.i != 1 || chmod(p, 0755) == 0);
    free(p);
    return Bool(ok);
}
/* a lock only one process (or handle) can have; the system releases it when the process ends. 0: another has it */
static Value fire_plat_Lock(Value path) {
    char* p = fire_plat_utf8(path);
    int f = open(p, O_RDWR | O_CREAT | O_NOFOLLOW | O_CLOEXEC, 0644);
    free(p);
    if (f < 0) return Int(0);
    if (flock(f, LOCK_EX | LOCK_NB) != 0) { close(f); return Int(0); }
    return Int((int64_t)f + 1);
}
static Value fire_plat_Unlock(Value lock, Value path) {
    char* p = fire_plat_utf8(path);
    if (lock.i > 0) { unlink(p); close((int)(lock.i - 1)); }
    free(p);
    return Bool(lock.i > 0);
}
static int fire_plat_random(unsigned char* b, unsigned long n) {
    int f = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    int ok = f >= 0 && read(f, b, n) == (ssize_t)n;
    if (f >= 0) close(f);
    return ok;
}

#else
/* ---- no such system ---------------------------------------------------------------------------------------------------------------------------- */
static Value fire_plat_KnownFolder(Value which, OwnList* list) { (void)which; (void)list; return Undef(); }
static Value fire_plat_FreeSpace(Value path) { (void)path; return Int(-1); }
static Value fire_plat_SetExecutable(Value path) { (void)path; return Bool(false); }
static Value fire_plat_IsExecutable(Value path) { (void)path; return Bool(false); }
static Value fire_plat_Link(Value target, Value link) { (void)target; (void)link; return Bool(false); }
static Value fire_plat_ReadLink(Value path, OwnList* list) { (void)path; (void)list; return Undef(); }
static Value fire_plat_UsersWrite(Value path) { (void)path; return Bool(false); }
static Value fire_plat_DeleteAtRestart(Value path) { (void)path; return Bool(false); }
static Value fire_plat_Registry(Value op, Value machine, Value key, Value name, Value value, Value type, OwnList* list) {
    (void)machine; (void)key; (void)name; (void)value; (void)type;
    if (op.i == 0) return Undef();
    if (op.i == 1) return Int(0);
    if (op.i == 6 || op.i == 7) return fire_plat_str("", list);
    return Bool(false);
}
static Value fire_plat_Notify(Value what) { (void)what; return Bool(false); }
static Value fire_plat_WriteShortcut(Value path, Value target, Value args, Value folder, Value comment, Value icon, Value iconIndex) {
    (void)path; (void)target; (void)args; (void)folder; (void)comment; (void)icon; (void)iconIndex;
    return Bool(false);
}
static Value fire_plat_ShortcutTarget(Value path, OwnList* list) { (void)path; (void)list; return Undef(); }
static Value fire_plat_ProgramsUsing(Value folder, Value files, Value only, OwnList* list) {
    FirePlatText t = { NULL, 0, 0 };
    (void)folder; (void)files; (void)only; (void)fire_plat_putProcess;
    return fire_plat_take(&t, list);
}
static Value fire_plat_RequestClose(Value pid) { (void)pid; return Bool(false); }
static Value fire_plat_HasWindow(Value pid) { (void)pid; return Bool(false); }
static Value fire_plat_IsLink(Value path) { (void)path; return Bool(false); }
static Value fire_plat_Sync(Value path, Value all) { (void)path; (void)all; return Bool(false); }
static Value fire_plat_CanWrite(Value path) { (void)path; return Bool(false); }
static Value fire_plat_PublicFiles(void) { return Bool(false); }
static Value fire_plat_Move(Value from, Value to, Value replace, OwnList* list) { (void)from; (void)to; (void)replace; return fire_plat_str("0not here", list); }
static Value fire_plat_Unlink(Value path, OwnList* list) { (void)path; return fire_plat_str("0not here", list); }
static Value fire_plat_KeepsOut(Value text, Value place) { (void)text; (void)place; return Bool(false); }   /* (Windows) */
static Value fire_plat_IsMine(Value path) { (void)path; return Bool(false); }
static Value fire_plat_IsPrivate(Value path, Value own) { (void)path; (void)own; return Bool(false); }
static Value fire_plat_MakeFolder(Value path, Value kind) { (void)path; (void)kind; return Bool(false); }
static Value fire_plat_Lock(Value path) { (void)path; return Int(0); }
static Value fire_plat_Unlock(Value lock, Value path) { (void)lock; (void)path; return Bool(false); }
static int fire_plat_random(unsigned char* b, unsigned long n) { (void)b; (void)n; return 0; }
#endif

/* 32 random hexadecimal digits nobody can guess (undefined: the system has none) */
static Value fire_plat_Nonce(OwnList* list) {
    unsigned char b[16];
    char out[33];
    int i;
    if (!fire_plat_random(b, sizeof b)) return Undef();
    for (i = 0; i < 16; i++) snprintf(out + i * 2, 3, "%02x", (unsigned)b[i]);
    return fire_plat_str(out, list);
}

#endif
