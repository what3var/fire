/* native/forge/project/migrate.c - `forge migrate <project|solution> [--check]` (docs/tools/projects.md "Migrating"): project files written before every file
 * and folder had one build action. `copy`, `copyAlways` and `win32Resource`, `exclude`, `excludedDirectories` and `includedDirectories` become entries of
 * `buildActions`; the rest of the file stays as it is, with its comments. The lists of the project - sources, tests, copies, natives, Win32 resources - are
 * made by the rules of before and by those of now: where they differ, an entry makes them the same; where none can, the file is not written. */

/* ---- the text of the project file ---- */
typedef struct MgMember { const char* name; size_t key, value, end; long comma; } MgMember;
typedef struct MgEdit { size_t from, to; const char* text; int order; } MgEdit;
static size_t mgSkip(const unsigned char* s, size_t n, size_t i) {   /* white space and comments */
    for (;;) {
        while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) i++;
        if (i + 1 < n && s[i] == '/' && s[i + 1] == '/') { while (i < n && s[i] != '\n') i++; continue; }
        if (i + 1 < n && s[i] == '/' && s[i + 1] == '*') { i += 2; while (i + 1 < n && !(s[i] == '*' && s[i + 1] == '/')) i++; i += 2; continue; }
        return i < n ? i : n;
    }
}
static size_t mgString(const unsigned char* s, size_t n, size_t i) { for (i++; i < n && s[i] != '"'; i++) if (s[i] == '\\') i++; return i < n ? i + 1 : n; }
static size_t mgValueEnd(const unsigned char* s, size_t n, size_t i) {
    int depth = 0;
    if (i < n && s[i] == '"') return mgString(s, n, i);
    if (i < n && s[i] != '{' && s[i] != '[') { while (i < n && !strchr(",}] \t\r\n/", s[i])) i++; return i; }
    while (i < n) {
        size_t next = mgSkip(s, n, i);
        if (next != i) { i = next; continue; }
        if (s[i] == '"') { i = mgString(s, n, i); continue; }
        if (s[i] == '{' || s[i] == '[') depth++;
        else if (s[i] == '}' || s[i] == ']') { if (--depth == 0) return i + 1; }
        i++;
    }
    return n;
}
/* the members of the object whose `{` is at `start` */
static FcList* mgMembers(FcCtx* c, const unsigned char* s, size_t n, size_t start, const FjValue* object) {
    FcList* r = fcListNew(c);
    size_t i = mgSkip(s, n, start + 1);
    while (i < n && s[i] == '"') {
        MgMember* m = (MgMember*)fcAlloc(c, sizeof *m);
        m->name = r->count < object->names->count ? (const char*)object->names->items[r->count] : "";
        m->key = i;
        i = mgSkip(s, n, mgString(s, n, i));
        m->value = mgSkip(s, n, i + 1);   /* (the ':') */
        m->end = mgValueEnd(s, n, m->value);
        i = mgSkip(s, n, m->end);
        m->comma = i < n && s[i] == ',' ? (long)i : -1;
        fcListAdd(c, r, m);
        if (m->comma < 0) break;
        i = mgSkip(s, n, i + 1);
    }
    return r;
}
static void mgEdit(FcCtx* c, FcList* edits, size_t from, size_t to, const char* text) {
    MgEdit* e = (MgEdit*)fcAlloc(c, sizeof *e);
    e->from = from; e->to = to; e->text = text; e->order = edits->count;
    fcListAdd(c, edits, e);
}
static int mgCmpEdit(const void* a, const void* b) {
    const MgEdit* x = *(const MgEdit* const*)a;
    const MgEdit* y = *(const MgEdit* const*)b;
    if (x->from != y->from) return x->from < y->from ? -1 : 1;
    if ((x->from == x->to) != (y->from == y->to)) return x->from == x->to ? -1 : 1;
    return x->order - y->order;
}
/* where the line of `i` starts when only white space is before it, else i itself */
static size_t mgLineStart(const unsigned char* s, size_t i) {
    size_t k = i;
    while (k > 0 && (s[k - 1] == ' ' || s[k - 1] == '\t')) k--;
    return k > 0 && s[k - 1] == '\n' ? k : i;
}
static size_t mgLineEnd(const unsigned char* s, size_t n, size_t i) {   /* behind the rest of the line and its comment, when nothing else is on it (else i) */
    size_t k = i;
    while (k < n && (s[k] == ' ' || s[k] == '\t')) k++;
    if (k + 1 < n && s[k] == '/' && s[k + 1] == '/') while (k < n && s[k] != '\n') k++;
    if (k < n && s[k] == '\r') k++;
    return k < n && s[k] == '\n' ? k + 1 : i;
}
static void mgRemoveMember(FcCtx* c, FcList* edits, const unsigned char* s, size_t n, const MgMember* m) {
    size_t from = mgLineStart(s, m->key), to = m->comma >= 0 ? (size_t)m->comma + 1 : m->end;
    size_t line = mgLineEnd(s, n, to);
    if (from != m->key && line != to) to = line;
    else if (m->comma >= 0) { from = m->key; while (to < n && s[to] == ' ') to++; }
    else for (from = m->key; from > 0 && s[from - 1] == ' ';) from--;
    mgEdit(c, edits, from, to, "");
}

/* ---- the entries ---- */
typedef struct MgEntry { const char* key; int action; bool always; bool removed, changed, added; } MgEntry;
static const char* mgQuote(FcCtx* c, const char* text) { FcBuf b = {0}; fcBufStr(&b, ""); fjEscape(&b, text, false); return fcBufDone(c, &b); }
static const char* mgValue(FcCtx* c, const MgEntry* e) {
    return e->always && e->action == PJ_ACT_ASSET ? "{ \"action\": \"asset\", \"always\": true }" : fcFmt(c, "\"%s\"", pjActionNames[e->action]);
}
static MgEntry* mgAdd(FcCtx* c, FcList* entries, const char* key, int action, bool always, bool front) {
    MgEntry* e = (MgEntry*)fcAlloc(c, sizeof *e);
    e->key = key; e->action = action; e->always = always; e->added = true;
    if (front) fcListInsert(c, entries, 0, e); else fcListAdd(c, entries, e);
    return e;
}
static const char* mgObject(FcCtx* c, const FcList* entries, const char* indent, const char* close, const char* nl) {
    FcBuf b = {0};
    int i, k = 0;
    fcBufStr(&b, "{");
    for (i = 0; i < entries->count; i++) {
        const MgEntry* e = (const MgEntry*)entries->items[i];
        if (!e->removed) fcBufFmt(&b, "%s%s%s%s: %s", k++ ? "," : "", nl, indent, mgQuote(c, e->key), mgValue(c, e));
    }
    fcBufFmt(&b, "%s%s}", nl, close);
    return fcBufDone(c, &b);
}
/* the new text of the file: the entries in `buildActions`, the members of before out */
static const char* mgText(FcCtx* c, const unsigned char* s, size_t n, const FjValue* root, const FcList* entries) {
    static const char* const old[] = { "exclude", "excludedDirectories", "includedDirectories" };
    const char* nl = strstr((const char*)s, "\r\n") ? "\r\n" : "\n";
    FcList* members = mgMembers(c, s, n, root->start, root);
    FcList* edits = fcListNew(c);
    FcList* gone = fcListNew(c);      /* the members of the root that go */
    const MgMember* actions = NULL;
    const MgMember* last = NULL;
    const char* extra = NULL;         /* the value of a new member `buildActions` */
    FcBuf b = {0};
    size_t at = 0;
    int i, k, left = 0;
    for (i = 0; i < entries->count; i++) left += !((const MgEntry*)entries->items[i])->removed;
    for (i = 0; i < members->count; i++) {
        const MgMember* m = (const MgMember*)members->items[i];
        if (streq0(m->name, "buildActions")) { actions = m; if (left == 0) fcListAdd(c, gone, (void*)m); }
        for (k = 0; k < 3; k++) if (streq0(m->name, old[k])) fcListAdd(c, gone, (void*)m);
    }
    if (actions && left > 0) {
        const FjValue* v = fjProp(root, "buildActions");
        FcList* inner = v->kind == FJK_OBJECT ? mgMembers(c, s, n, actions->value, v) : fcListNew(c);
        const MgMember* first = inner->count ? (const MgMember*)inner->items[0] : NULL;
        const MgMember* keep = NULL;
        bool lines = first && mgLineStart(s, first->key) != first->key;
        const char* indent = lines ? fcStrN(c, (const char*)s + mgLineStart(s, first->key), first->key - mgLineStart(s, first->key)) : "    ";
        FcBuf front = {0}, back = {0};
        bool seen = false;
        fcBufStr(&front, ""); fcBufStr(&back, "");
        for (i = 0; i < entries->count; i++) {
            const MgEntry* e = (const MgEntry*)entries->items[i];
            const MgMember* m = NULL;
            for (k = 0; k < inner->count; k++) if (streq0(((const MgMember*)inner->items[k])->name, e->key)) m = (const MgMember*)inner->items[k];
            if (e->added) {
                if (e->removed) continue;
                if (!seen) { if (lines) fcBufFmt(&front, "%s%s: %s,%s", indent, mgQuote(c, e->key), mgValue(c, e), nl); else fcBufFmt(&front, "%s: %s, ", mgQuote(c, e->key), mgValue(c, e)); }
                else if (lines) fcBufFmt(&back, "%s%s%s: %s", back.len ? fcFmt(c, ",%s", nl) : "", indent, mgQuote(c, e->key), mgValue(c, e));
                else fcBufFmt(&back, ", %s: %s", mgQuote(c, e->key), mgValue(c, e));
                continue;
            }
            seen = true;
            if (!m) continue;
            if (e->removed) mgRemoveMember(c, edits, s, n, m);
            else { keep = m; if (e->changed) mgEdit(c, edits, m->value, m->end, mgValue(c, e)); }
        }
        if (!keep) {
            edits = fcListNew(c);
            mgEdit(c, edits, actions->value, actions->end, mgObject(c, entries, "    ", "  ", nl));
        } else {
            if (front.len) mgEdit(c, edits, lines ? mgLineStart(s, first->key) : first->key, lines ? mgLineStart(s, first->key) : first->key, fcBufDone(c, &front));
            if (back.len) {
                if (!lines) mgEdit(c, edits, keep->end, keep->end, fcBufDone(c, &back));
                else {
                    size_t to = keep->comma >= 0 ? (size_t)keep->comma + 1 : keep->end;
                    if (keep->comma < 0) mgEdit(c, edits, keep->end, keep->end, ",");
                    to = mgLineEnd(s, n, to);
                    mgEdit(c, edits, to, to, fcFmt(c, "%s%s", fcBufDone(c, &back), nl));
                }
            } else if (keep->comma >= 0 && keep != (const MgMember*)inner->items[inner->count - 1]) {
                /* (the entries behind it went: so does its comma) */
                bool behind = false;
                for (k = 0; k < inner->count; k++) if (((const MgMember*)inner->items[k])->key > keep->key) for (i = 0; i < entries->count; i++) { const MgEntry* e = (const MgEntry*)entries->items[i]; if (!e->removed && !e->added && streq0(e->key, ((const MgMember*)inner->items[k])->name)) behind = true; }
                if (!behind) mgEdit(c, edits, (size_t)keep->comma, (size_t)keep->comma + 1, "");
            }
        }
    } else if (left > 0) extra = mgObject(c, entries, "    ", "  ", nl);
    for (i = 0; i < members->count; i++) {
        const MgMember* m = (const MgMember*)members->items[i];
        bool goes = false;
        for (k = 0; k < gone->count; k++) if (gone->items[k] == m) goes = true;
        if (goes) mgRemoveMember(c, edits, s, n, m); else last = m;
    }
    if (last) {
        if (extra) {
            size_t to = last->comma >= 0 ? (size_t)last->comma + 1 : last->end;
            size_t line = mgLineEnd(s, n, to);
            if (last->comma < 0) mgEdit(c, edits, last->end, last->end, ",");
            if (line != to) mgEdit(c, edits, line, line, fcFmt(c, "  \"buildActions\": %s%s", extra, nl));
            else mgEdit(c, edits, to, to, fcFmt(c, "%s  \"buildActions\": %s", nl, extra));
        } else if (last->comma >= 0 && last != (const MgMember*)members->items[members->count - 1]) mgEdit(c, edits, (size_t)last->comma, (size_t)last->comma + 1, "");
    }
    pjStableSort(edits, mgCmpEdit);
    fcBufStr(&b, "");
    for (i = 0; i < edits->count; i++) {
        const MgEdit* e = (const MgEdit*)edits->items[i];
        if (e->from < at) continue;
        fcBufPut(&b, (const char*)s + at, e->from - at);
        fcBufStr(&b, e->text);
        at = e->to;
    }
    fcBufPut(&b, (const char*)s + at, n - at);
    return fcBufDone(c, &b);
}

/* ---- the lists of a project ---- */
enum { MG_SOURCE = 1, MG_TEST = 2, MG_COPY = 4, MG_COPYALWAYS = 8, MG_NATIVE = 16, MG_WIN32 = 32 };
static const char* mgKindText(int kinds) {
    return kinds & MG_SOURCE ? "compiled" : kinds & MG_TEST ? "compiled for tests" : kinds & (MG_COPY | MG_COPYALWAYS) ? "copied" : kinds & MG_NATIVE ? "a native" : kinds & MG_WIN32 ? "a Win32 resource" : "left out";
}
typedef struct MgLists { FcDict* kinds /* relative path -> kinds */; FcList* order; } MgLists;
static void mgPut(FcCtx* c, MgLists* l, const PjProject* p, const char* full, int kind) {
    const char* rel = pjRelative(c, p->directory, full);
    int have = fcDictHas(l->kinds, rel) ? FC_VALI(fcDictGet(l->kinds, rel)) : 0;
    fcDictPut(l->kinds, rel, FC_IVAL(have | kind));
    fcListAdd(c, l->order, (void*)fcFmt(c, "%d %s", kind, rel));
}
static MgLists mgListsOf(FcCtx* c, PjProject* p, bool legacy) {
    MgLists r;
    PjLoaded l;
    PjNativePart* n;
    int i;
    memset(&l, 0, sizeof l);
    r.kinds = fcDictNew(c, FC_KEY_STR);
    r.order = fcListNew(c);
    pjLegacyRules = legacy;
    l.project = p;
    pjRefresh(c, &l);
    n = pjNativesResolve(c, &l, NULL);
    pjLegacyRules = false;
    for (i = 0; i < l.files->count; i++) mgPut(c, &r, p, (const char*)l.files->items[i], MG_SOURCE);
    for (i = 0; i < l.testFiles->count; i++) mgPut(c, &r, p, (const char*)l.testFiles->items[i], MG_TEST);
    for (i = 0; i < l.copyFiles->count; i++) { const PjCopyItem* x = (const PjCopyItem*)l.copyFiles->items[i]; mgPut(c, &r, p, x->source, x->always ? MG_COPYALWAYS : MG_COPY); }
    for (i = 0; i < l.win32Resources->count; i++) mgPut(c, &r, p, (const char*)l.win32Resources->items[i], MG_WIN32);
    if (n) for (i = 0; i < n->native->m.sources->files->count; i++) mgPut(c, &r, p, (const char*)n->native->m.sources->files->items[i], MG_NATIVE);
    return r;
}

/* the bytes of a file as the text of the compiler */
static const char* mgFc8(FcCtx* c, const char* bytes) {
    FcU16 u = {0};
    const char* r;
    fcDecodeText((const uint8_t*)bytes, strlen(bytes), &u);
    r = fc8FromU16(c, u.p, u.len);
    fcU16Free(&u);
    return r;
}
/* was the file written with the actions of now? Then its lists of now are the ones to keep: a .rc without an entry is linked, automation/ holds scripts */
static bool mgIsNew(FcCtx* c, const PjProject* p, const FjValue* root) {
    int i;
    for (i = 0; p->buildActionKeys && i < p->buildActionKeys->count; i++) {
        const char* key = (const char*)p->buildActionKeys->items[i];
        const char* word = pjActionWord(c, (const char*)p->buildActionValues->items[i]);
        const FjValue* v = fjProp(fjProp(root, "buildActions"), key);
        if (fcEndsWith(key, "/") || (v && v->kind == FJK_OBJECT)) return true;
        if (streq0(word, "asset") || streq0(word, "automation") || streq0(word, "native") || (streq0(word, "build") && pjIsWin32File(c, key))) return true;
    }
    return fjProp(root, "tag") || fjProp(root, "automation") || nbFileExists(nbCombine(c, p->directory, "automation/build.fire")) || nbFileExists(nbCombine(c, p->directory, "automation/publish.fire"));
}
/* one project; 0: nothing to do or done, 1: it needs it (--check) or cannot be done */
static int mgProject(FcCtx* c, const char* path, bool check) {
    const char* full = pjFull(c, path, ".");
    const char* text = pjReadAllText(c, full);
    PjProject* p = pjProjectLoad(c, full);
    const char* name = pjFileName(full);
    FjError error;
    FjValue* root = fjParse(c, text ? text : "", &error, NULL);
    const unsigned char* s;
    size_t n = 0;
    FcList* entries = fcListNew(c);
    FcDict* unable = fcDictNew(c, FC_KEY_STR);
    MgLists before, now;
    const char* made = NULL;
    int i, round, open = 0;
    bool any = false;
    if (!text || !root || root->kind != FJK_OBJECT) pjThrow(c, fcFmt(c, "Cannot read '%s'.", full));
    s = fjBytes(c, text, &n);
    before = mgListsOf(c, p, !mgIsNew(c, p, root));
    /* the entries as they are, with the names of now */
    for (i = 0; p->buildActionKeys && i < p->buildActionKeys->count; i++) {
        MgEntry* e = (MgEntry*)fcAlloc(c, sizeof *e);
        const char* old = (const char*)p->buildActionValues->items[i];
        const FjValue* v = fjProp(fjProp(root, "buildActions"), (const char*)p->buildActionKeys->items[i]);
        e->key = (const char*)p->buildActionKeys->items[i];
        e->action = pjActionParse(c, old, &e->always);
        if (e->action < 0) pjThrow(c, fcFmt(c, "%s: buildActions: '%s' (%s) is no action.", name, old ? old : "", e->key));
        e->changed = v && v->kind == FJK_STRING && (e->always || !streq0(pjActionNames[e->action], pjTrim(c, old)));
        if (e->action == PJ_ACT_BUILD && !pjIsPattern(e->key) && !fcEndsWith(e->key, "/") && !pjActionTakes(c, PJ_ACT_BUILD, e->key)) { e->action = PJ_ACT_IGNORE; e->changed = true; }
        fcListAdd(c, entries, e);
    }
    if (pjProp(root, "exclude")) for (i = p->exclude->count - 1; i >= 0; i--) if (p->exclude->items[i]) mgAdd(c, entries, (const char*)p->exclude->items[i], PJ_ACT_IGNORE, false, true);
    for (i = 0; p->excludedDirectories && i < p->excludedDirectories->count; i++) {
        const char* folder = pjFolderNormalize(c, p->excludedDirectories->items[i] ? (const char*)p->excludedDirectories->items[i] : "");
        if (*folder) mgAdd(c, entries, fcFmt(c, "%s/", folder), PJ_ACT_IGNORE, false, false);
    }
    for (round = 0; round < 4; round++) {
        PjProject* next;
        made = mgText(c, s, n, root, entries);
        next = pjProjectParse(c, mgFc8(c, made), full);
        next->filePath = p->filePath; next->directory = p->directory;
        now = mgListsOf(c, next, false);
        open = 0;
        unable = fcDictNew(c, FC_KEY_STR);
        for (i = 0; i < 2; i++) {
            const FcDict* from = i == 0 ? before.kinds : now.kinds;
            FC_DICT_EACH(from, e) {
                const char* rel = (const char*)e->key;
                int was = fcDictHas(before.kinds, rel) ? FC_VALI(fcDictGet(before.kinds, rel)) : 0;
                int is = fcDictHas(now.kinds, rel) ? FC_VALI(fcDictGet(now.kinds, rel)) : 0;
                MgEntry* entry = NULL;
                int k, action;
                if (was == is || (i == 1 && was != 0)) continue;
                open++;
                fcDictPut(unable, rel, (void*)fcFmt(c, "%s before, %s now", mgKindText(was), mgKindText(is)));
                action = was & (MG_SOURCE | MG_TEST | MG_WIN32) ? PJ_ACT_BUILD : was & (MG_COPY | MG_COPYALWAYS) ? PJ_ACT_ASSET : was & MG_NATIVE ? PJ_ACT_NATIVE : PJ_ACT_IGNORE;
                for (k = 0; k < entries->count; k++) if (streq0(pjActionNormalize(c, ((MgEntry*)entries->items[k])->key), rel)) entry = (MgEntry*)entries->items[k];
                if (entry && action == PJ_ACT_IGNORE && !entry->added && !entry->removed) entry->removed = true;   /* (it had no effect: a folder above it is left out) */
                else if (entry) { entry->removed = false; entry->changed = true; entry->action = action; entry->always = (was & MG_COPYALWAYS) != 0; }
                else if (strncmp(rel, "../", 3) != 0) mgAdd(c, entries, rel, action, (was & MG_COPYALWAYS) != 0, false);
            }
        }
        if (open == 0) break;
    }
    if (open == 0) {
        if (before.order->count != now.order->count) open = 1;
        for (i = 0; !open && i < before.order->count; i++) if (!streq0((const char*)before.order->items[i], (const char*)now.order->items[i])) open = 1;
        if (open) fcDictPut(unable, "*", (void*)"the order of its files would change");
    }
    if (open) {
        printf("%s: not migrated - the lists of the project would not stay the same:\n", name);
        FC_DICT_EACH(unable, e) printf("  %s: %s\n", (const char*)e->key, (const char*)e->value);
        return 1;
    }
    any = strlen(made) != n || memcmp(made, s, n) != 0;
    if (!any) { printf("%s: nothing to migrate\n", name); return 0; }
    printf("%s: %s\n", name, check ? "to migrate:" : "migrated:");
    if (pjProp(root, "exclude")) printf("  \"exclude\" is taken out\n");
    if (pjProp(root, "excludedDirectories")) printf("  \"excludedDirectories\" is taken out\n");
    if (pjProp(root, "includedDirectories")) printf("  \"includedDirectories\" is taken out (every folder belongs to the project)\n");
    for (i = 0; i < entries->count; i++) {
        const MgEntry* e = (const MgEntry*)entries->items[i];
        if (e->removed && e->added) continue;
        if (e->removed) printf("  %s is taken out (it has no effect)\n", mgQuote(c, e->key));
        else if (e->added || e->changed) printf("  %s: %s\n", mgQuote(c, e->key), mgValue(c, e));
    }
    if (check) return 1;
    {
        size_t rawN = 0;
        uint8_t* raw = fbReadFile(full, &rawN);
        bool bom = raw && rawN >= 3 && raw[0] == 0xEF && raw[1] == 0xBB && raw[2] == 0xBF && !(n >= 3 && s[0] == 0xEF && s[1] == 0xBB && s[2] == 0xBF);
        free(raw);
        if (bom) made = fcFmt(c, "\xEF\xBB\xBF%s", made);
        if (!nbWriteBytes(c, full, made, strlen(made))) { printf("%s: cannot be written\n", name); return 1; }
    }
    return 0;
}
static int mgMigrateMain(int argc, char** argv) {
    FcCtx ctx;
    FcCtx* c = &ctx;
    const char* file = NULL;
    bool check = false;
    volatile int result = 0;
    int i;
    for (i = 2; i < argc; i++) {
        if (streq0(argv[i], "--check")) check = true;
        else if (argv[i][0] == '-' || file) { file = NULL; break; }
        else file = argv[i];
    }
    if (!file) { fprintf(stderr, "usage: forge migrate <project.fireproj|solution.firesln> [--check]\n"); return 2; }
    fcCtxInit(c);
    FC_TRY(c) {
        PjWorkspace* w = pjWorkspaceOpen(c, file);   /* (registers the generators of the libraries: they decide what a source is) */
        for (i = 0; i < w->members->count; i++) if (mgProject(c, ((PjLoaded*)w->members->items[i])->project->filePath, check) != 0) result = 1;
    } FC_CATCH(c) {
        if (c->err.kind != FC_ERR_PROJECT) fcRethrow(c);
        fprintf(stderr, "%s\n", c->err.message);
        result = 2;
    } FC_END_TRY;
    fcCtxFree(c);
    return result;
}
