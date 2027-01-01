/* forge - the secrets of the user for the scripts of a solution (docs/spec/AUTOMATION.md section 4): Script.Secret("signing") reads FIRE_SECRET_SIGNING, else what is
 * kept here for this solution. The key is the solution and the name together: a foreign project whose script asks for "signing" does not get the password of another.
 * Kept by the system where it has a place for it - Secret Service on Linux (secret-tool), the keychain of macOS (security) - else in secrets.json beside trust.json,
 * readable only by the user; on Windows its values are encrypted for the user (DPAPI). Which secrets a solution has stands in trust.json, never a value.
 * (after tools/trust.c, which declares what it uses of this) */

/* ---- hex: what goes through a command or a file has no character that means something there ---- */
static const char* seHex(FcCtx* c, const uint8_t* p, size_t n) {
    static const char digits[] = "0123456789abcdef";
    char* r = (char*)fcAlloc(c, n * 2 + 1);
    size_t i;
    for (i = 0; i < n; i++) { r[i * 2] = digits[p[i] >> 4]; r[i * 2 + 1] = digits[p[i] & 15]; }
    r[n * 2] = 0;
    return r;
}
static int seDigit(char d) { return d >= '0' && d <= '9' ? d - '0' : d >= 'a' && d <= 'f' ? d - 'a' + 10 : d >= 'A' && d <= 'F' ? d - 'A' + 10 : -1; }
/* NULL: no hex; the bytes end with a zero that is not counted */
static uint8_t* seBytes(FcCtx* c, const char* hex, size_t* n) {
    size_t len = strlen(hex), i;
    uint8_t* r = (uint8_t*)fcAlloc(c, len / 2 + 1);
    if (len % 2) return NULL;
    for (i = 0; i < len / 2; i++) {
        int a = seDigit(hex[i * 2]), b = seDigit(hex[i * 2 + 1]);
        if (a < 0 || b < 0) return NULL;
        r[i] = (uint8_t)(a * 16 + b);
    }
    r[len / 2] = 0;
    *n = len / 2;
    return r;
}
static const char* seKey(FcCtx* c, const char* file, const char* name) {
    FcSha256 h;
    fcShaInit(&h);
    pjHashAdd(c, &h, "fire secret 1");
#if defined(_WIN32) || defined(__APPLE__)
    file = pjLower(c, file);   /* (as auSamePath) */
#endif
    pjHashAdd(c, &h, file); pjHashAdd(c, &h, pjSecretVariable(c, name));
    return fcStrN(c, fcShaHex(c, &h), 40);
}

/* ---- secrets.json ---- */
static const char* seFile(FcCtx* c) { const char* d = nbUserConfigDir(c); return d ? nbCombine(c, d, "secrets.json") : NULL; }
static FcList* seLoad(FcCtx* c) {   /* key, value, key, value ... */
    const char* file = seFile(c);
    size_t n = 0;
    uint8_t* bytes = file ? fbReadFile(file, &n) : NULL;
    FcList* r = fcListNew(c);
    FjError error;
    const FjValue* v = bytes ? fjParseStrict(c, bytes, n, &error) : NULL;
    const FjValue* l = v && v->kind == FJK_OBJECT ? fjProp(v, "secrets") : NULL;
    int i;
    for (i = 0; l && l->kind == FJK_ARRAY && i < l->items->count; i++) {
        const FjValue* e = (const FjValue*)l->items->items[i];
        const char* key = e->kind == FJK_OBJECT ? auText(e, "key") : NULL;
        const char* value = key ? auText(e, "value") : NULL;
        if (value) { fcListAdd(c, r, (void*)key); fcListAdd(c, r, (void*)value); }
    }
    return r;
}
/* a new file that only the user reads, from its first byte on */
static bool seWritePrivate(const char* path, const char* data, size_t n) {
#ifdef _WIN32
    FILE* f = fopen(path, "wb");   /* (the values in it are encrypted) */
#else
    int fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0600);
    FILE* f = fd >= 0 ? fdopen(fd, "wb") : NULL;
#endif
    bool ok;
    if (!f) return false;
    ok = fwrite(data, 1, n, f) == n;
    return fclose(f) == 0 && ok;
}
static bool seSave(FcCtx* c, const FcList* l) {
    const char* file = seFile(c);
    const char* temp;
    FcBuf b = {0};
    int i;
    bool ok;
    if (!file) return false;
    fcBufStr(&b, "{\n  \"format\": 1,\n  \"secrets\": [");
    for (i = 0; i + 1 < l->count; i += 2) fcBufFmt(&b, "%s\n    {\"key\": \"%s\", \"value\": \"%s\"}", i ? "," : "", (const char*)l->items[i], (const char*)l->items[i + 1]);
    fcBufStr(&b, "\n  ]\n}\n");
    nbMkdirs(c, fcDirectoryName(c, file));
    temp = fcFmt(c, "%s.%.8s.tmp", file, nbGuid(c));
    ok = seWritePrivate(temp, b.p, b.len) && rename(temp, file) == 0;
    if (!ok) unlink(temp);
    fcBufFree(&b);
    return ok;
}
static bool seFileSet(FcCtx* c, const char* key, const char* hex /* NULL: remove */) {
    FcList* l = seLoad(c);
    int i;
    bool there = false;
    for (i = 0; i + 1 < l->count; i += 2)
        if (streq0((const char*)l->items[i], key)) { there = true; if (hex) l->items[i + 1] = (void*)hex; else { fcListRemoveAt(l, i + 1); fcListRemoveAt(l, i); } break; }
    if (!there && !hex) return true;
    if (!there) { fcListAdd(c, l, (void*)key); fcListAdd(c, l, (void*)hex); }
    return seSave(c, l);
}
static const char* seFileGet(FcCtx* c, const char* key) {
    FcList* l = seLoad(c);
    int i;
    for (i = 0; i + 1 < l->count; i += 2) if (streq0((const char*)l->items[i], key)) return (const char*)l->items[i + 1];
    return NULL;
}

/* ---- the place of the system. Every value is hex, every key is hex: nothing in the command needs quotes ---- */
#ifdef _WIN32
typedef struct SeBlob { DWORD size; BYTE* data; } SeBlob;   /* DATA_BLOB */
typedef BOOL (WINAPI* SeCryptFn)(SeBlob*, const void*, SeBlob*, void*, void*, DWORD, SeBlob*);
static const char* seCrypt(FcCtx* c, const char* hex, bool protect) {
    HMODULE lib = LoadLibraryA("crypt32.dll");
    SeCryptFn fn = lib ? (SeCryptFn)(void*)GetProcAddress(lib, protect ? "CryptProtectData" : "CryptUnprotectData") : NULL;
    SeBlob in, out;
    size_t n = 0;
    const char* r;
    uint8_t* bytes = seBytes(c, hex, &n);
    if (!fn || !bytes) return NULL;
    in.size = (DWORD)n; in.data = bytes;
    out.size = 0; out.data = NULL;
    if (!fn(&in, NULL, NULL, NULL, NULL, 1 /* CRYPTPROTECT_UI_FORBIDDEN */, &out)) return NULL;
    r = seHex(c, out.data, out.size);
    LocalFree(out.data);
    return r;
}
static bool seIsEncrypted(void) { return true; }
static bool seSystemSet(FcCtx* c, const char* key, const char* hex) { (void)c; (void)key; (void)hex; return false; }
static const char* seSystemGet(FcCtx* c, const char* key) { (void)c; (void)key; return NULL; }
static void seSystemRemove(FcCtx* c, const char* key) { (void)c; (void)key; }
#else
static bool seHasService(void) {
#ifdef __APPLE__
    return access("/usr/bin/security", X_OK) == 0;
#else
    const char* bus = getenv("DBUS_SESSION_BUS_ADDRESS");
    const char* path = getenv("PATH");
    if (!bus || !*bus) return false;   /* (without a session there is nobody to ask) */
    while (path && *path) {
        const char* end = strchr(path, ':');
        size_t n = end ? (size_t)(end - path) : strlen(path);
        char full[4096];
        if (n > 0 && *path == '/' && n + 13 < sizeof full) { memcpy(full, path, n); strcpy(full + n, "/secret-tool"); if (access(full, X_OK) == 0) return true; }
        path = end ? end + 1 : NULL;
    }
    return false;
#endif
}
/* whether a secret kept now would be encrypted - as far as it can be said before (the key ring may still refuse) */
static bool seIsEncrypted(void) { return seHasService(); }
static const char* seSystemGet(FcCtx* c, const char* key) {
    FILE* p;
    FcBuf b = {0};
    char part[512];
    size_t n;
    const char* r;
    if (!seHasService()) return NULL;
#ifdef __APPLE__
    p = popen(fcFmt(c, "/usr/bin/security find-generic-password -s fire -a %s -w 2>/dev/null", key), "r");
#else
    p = popen(fcFmt(c, "secret-tool lookup fire %s 2>/dev/null", key), "r");
#endif
    if (!p) return NULL;
    fcBufStr(&b, "");
    while ((n = fread(part, 1, sizeof part, p)) > 0) fcBufPut(&b, part, n);
    if (pclose(p) != 0) b.len = 0;
    while (b.len > 0 && (b.p[b.len - 1] == '\n' || b.p[b.len - 1] == '\r')) b.len--;
    r = b.len ? fcStrN(c, b.p, b.len) : NULL;
    fcBufFree(&b);
    return r;
}
static bool seSystemSet(FcCtx* c, const char* key, const char* hex) {
    FILE* p;
    const char* back;
    if (!seHasService()) return false;
    signal(SIGPIPE, SIG_IGN);
#ifdef __APPLE__
    p = popen("/usr/bin/security -i >/dev/null 2>&1", "w");   /* (its input: an argument would stand in the list of the processes) */
    if (p) fprintf(p, "add-generic-password -U -s fire -a %s -l \"fire: secret of a script\" -w %s\n", key, hex);
#else
    p = popen(fcFmt(c, "secret-tool store --label='fire: secret of a script' fire %s >/dev/null 2>&1", key), "w");
    if (p) fputs(hex, p);
#endif
    if (!p || pclose(p) != 0) return false;
    back = seSystemGet(c, key);
    return back && streq0(back, hex);
}
static void seSystemRemove(FcCtx* c, const char* key) {
    int code;
    if (!seHasService()) return;
#ifdef __APPLE__
    code = system(fcFmt(c, "/usr/bin/security delete-generic-password -s fire -a %s >/dev/null 2>&1", key));
#else
    code = system(fcFmt(c, "secret-tool clear fire %s >/dev/null 2>&1", key));
#endif
    (void)code;
}
#endif

/* ---- for forge ---- */
/* the value (UTF-8); NULL: none is kept */
static const char* seGet(FcCtx* c, const char* file, const char* name, size_t* n) {
    const char* key = seKey(c, file, name);
    const char* hex = seFileGet(c, key);
#ifdef _WIN32
    if (hex) hex = seCrypt(c, hex, false);
#endif
    if (!hex) hex = seSystemGet(c, key);
    return hex ? (const char*)seBytes(c, hex, n) : NULL;
}
/* onlyEncrypted: SE_PLAIN and nothing is kept where it would be readable; else SE_PLAIN: it is kept, not encrypted */
static SeKept seSet(FcCtx* c, const char* file, const char* name, const char* value, size_t n, bool onlyEncrypted) {
    const char* key = seKey(c, file, name);
    const char* hex = seHex(c, (const uint8_t*)value, n);
    if (seSystemSet(c, key, hex)) return seFileSet(c, key, NULL) ? SE_ENCRYPTED : SE_FAILED;
#ifdef _WIN32
    (void)onlyEncrypted;
    if ((hex = seCrypt(c, hex, true)) == NULL) return SE_FAILED;
    return seFileSet(c, key, hex) ? SE_ENCRYPTED : SE_FAILED;
#else
    if (onlyEncrypted) return SE_PLAIN;
    return seFileSet(c, key, hex) ? SE_PLAIN : SE_FAILED;
#endif
}
static bool seRemove(FcCtx* c, const char* file, const char* name) {
    const char* key = seKey(c, file, name);
    seSystemRemove(c, key);
    return seFileSet(c, key, NULL);
}
/* a line the user types, not shown (in a terminal), or the first line of what comes in; NULL: nothing came. A zero ends it. */
static const char* seRead(FcCtx* c, const char* question, size_t* n) {
    FcBuf b = {0};
    const char* r;
    int ch;
    bool terminal = isatty(0) != 0;
#ifdef _WIN32
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    if (terminal && GetConsoleMode(in, &mode)) SetConsoleMode(in, mode & ~4u /* ENABLE_ECHO_INPUT */);
#else
    struct termios before, quiet;
    bool set = terminal && tcgetattr(0, &before) == 0;
    if (set) { quiet = before; quiet.c_lflag &= ~(tcflag_t)ECHO; tcsetattr(0, TCSAFLUSH, &quiet); }
#endif
    if (terminal) { fprintf(stderr, "%s ", question); fflush(stderr); }
    fcBufStr(&b, "");
    while ((ch = getchar()) != EOF && ch != '\n') if (ch) fcBufChar(&b, (char)ch);
#ifdef _WIN32
    if (terminal && mode) SetConsoleMode(in, mode);
#else
    if (set) tcsetattr(0, TCSAFLUSH, &before);
#endif
    if (terminal) fprintf(stderr, "\n");
    if (b.len > 0 && b.p[b.len - 1] == '\r') b.len--;
#ifdef _WIN32
    if (terminal) fwFromCodePage(&b);
#endif
    *n = b.len;
    r = b.len ? fcStrN(c, b.p, b.len) : NULL;
    fcBufFree(&b);
    return r;
}
