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
#include <errno.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/types.h>
#include <unistd.h>
/* (glibc declares it only with _XOPEN_SOURCE; undeclared, its result would be an int and lose half of the address) */
extern char* realpath(const char* path, char* resolved);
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

/* the programs that run out of `folder` or use one of `files` (the Restart Manager knows those; without it - Wine - only the programs whose file lies in the folder) */
static Value fire_plat_ProgramsUsing(Value folder, Value files, OwnList* list) {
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
    HANDLE snap;
    if (start && reg && get && end && files.kind == K_Array && start(&session, 0, key) == 0) {
        FireLen n = arrOf(files)->length, at = 0;
        int good = 1;
        while (good && at < n) {
            LPCWSTR names[64];
            UINT c = 0;
            while (at < n && c < 64) names[c++] = fire_plat_wide(arrItems(arrOf(files))[at++]);
            good = reg(session, c, names, 0, NULL, 0, NULL) == 0;
            while (c) free((void*)names[--c]);
        }
        if (good) {
            UINT needed = 0, got = 0;
            DWORD reasons = 0;
            Info* infos = NULL;
            DWORD e = get(session, &needed, &got, NULL, &reasons);
            if (e == ERROR_MORE_DATA && needed > 0) {
                got = needed + 8;
                infos = (Info*)calloc(got, sizeof(Info));
                if (infos == NULL) allocFailed();
                if (get(session, &needed, &got, infos, &reasons) == 0) for (i = 0; i < got && userCount < 256; i++) users[userCount++] = infos[i].process.pid;
                free(infos);
            }
        }
        end(session);
    }
    while (dirLen > 0 && (dir[dirLen - 1] == L'\\' || dir[dirLen - 1] == L'/')) dir[--dirLen] = 0;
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
            if (path == NULL) allocFailed();
            h = OpenProcess(0x1000 /* PROCESS_QUERY_LIMITED_INFORMATION */, FALSE, p.th32ProcessID);
            if (h && (!image || !image(h, 0, path, &size))) path[0] = 0;
            if (h) CloseHandle(h);
            if (dirLen && _wcsnicmp(path, dir, dirLen) == 0 && path[dirLen] == L'\\') uses = 1;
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
static Value fire_plat_RequestClose(Value pid) {
    FirePlatClose c;
    c.pid = (DWORD)pid.i;
    c.asked = 0;
    EnumWindows(fire_plat_closeWindow, (LPARAM)&c);
    return Bool(c.asked != 0);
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
/* The programs that run out of `folder` or have a file of it open or mapped: /proc (Linux). Processes of other users are not readable: only root sees them. */
static Value fire_plat_ProgramsUsing(Value folder, Value files, OwnList* list) {
    FirePlatText t = { NULL, 0, 0 };
    char* given = fire_plat_utf8(folder);
    char* dir = realpath(given, NULL);
    size_t n = dir ? strlen(dir) : 0;
    DIR* proc = dir && n > 1 ? opendir("/proc") : NULL;
    struct dirent* e;
    (void)files;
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
        uses = fire_plat_in(file, dir, n);
        if (!uses) {
            snprintf(name, sizeof name, "/proc/%ld/maps", pid);
            f = fopen(name, "r");
            while (f && !uses && fgets(line, sizeof line, f)) { char* at = strchr(line, '/'); if (at && fire_plat_in(at, dir, n)) uses = 1; }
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
                uses = fire_plat_in(line, dir, n);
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
/* SIGTERM: what the desktop sends at the end of a session */
static Value fire_plat_RequestClose(Value pid) { return Bool(pid.i > 1 && kill((pid_t)pid.i, SIGTERM) == 0); }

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
static Value fire_plat_ProgramsUsing(Value folder, Value files, OwnList* list) {
    FirePlatText t = { NULL, 0, 0 };
    (void)folder; (void)files; (void)fire_plat_putProcess;
    return fire_plat_take(&t, list);
}
static Value fire_plat_RequestClose(Value pid) { (void)pid; return Bool(false); }
#endif

#endif
