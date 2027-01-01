/* native/forge/serve_complete.c - the completion of `forge serve`. The rules (the tests: tools/spark/services/testing/completion_tests.fire):
 *   - after `x.`: the type of `x` is derived (serve_types.c) and only its members offered - inherited ones too, without what the code at the cursor may
 *     not use (`private`: only in the declaring class, `protected`: also in its derived classes), at a class only the static members, at an object only
 *     the instance members (at `this.` both); an unknown type: the accessible instance members of the program's own classes (those of the libraries
 *     only when the program has none that fit what was typed, and only their API);
 *   - a name being typed: keywords (the contextual ones - is, of, from, under, where - only where they mean something: svFitsContext), type keywords,
 *     the types reachable here without qualification, the top-level namespaces, the parameters and variables visible here, the members of the class around (in a static method only the static ones), named arguments `name: ` at the start of an
 *     argument;
 *   - after a cast `x!` / `x$` and a typed copy `copy!` / `copy$` (svIsCastAt; TYPING 4.2.1, 4.9): only types - the type keywords, the
 *     widths (`int[8]`, `float[32]`), the array forms (`int[]`, `byte[]`, `int[8][]`) and the types reachable here; after `$` only what can be cut;
 *   - the score (CompareKeywords): what starts with the typed text first, exactly the typed case before, the shorter the name the better; the base
 *     scores: parameters and variables 0.25, members of the class 0.2 (less with every base), the own types 0.1, keywords 0.05, the library types 0;
 *     a member of a library whose name starts small (`cw`, `templateRoot`) 0.1 lower - the API before the internals;
 *   - never: constructors, operators, `__` internals, the helpers of the markup generator (`fx...` in a generated class), the collective classes `$string`.
 * The list is deduplicated (text and kind, the best score), sorted by text ignoring case, then by score (best first, stable) - as spark shows it. */

typedef enum SvItemKind { CK_KEYWORD, CK_TYPEKEYWORD, CK_CLASS, CK_ENUM, CK_ENUMMEMBER, CK_NAMESPACE, CK_FIELD, CK_METHOD, CK_PROPERTY, CK_VARIABLE, CK_PARAMETER } SvItemKind;
static const char* const svItemKindNames[] = { "keyword", "typeKeyword", "class", "enum", "enumMember", "namespace", "field", "method", "property", "variable", "parameter" };

typedef struct SvItem { const char* text; SvItemKind kind; float score; const char* detail; const char* doc; int order; } SvItem;

static const char* const svKeywords[] = {
    "var", "func", "class", "construct", "destruct", "return",
    "if", "else", "while", "do", "for", "foreach", "in", "on", "new", "base", "this",
    "try", "catch", "finally", "throw",
    "extern", "unsafe", "interface", "readonly", "enum", "override",
    "public", "private", "protected",
    "namespace",
    "with", "extends", "switch", "case", "default", "break", "continue",
    "fire", "await", "dedicated", "until", "taking", "handover", "sync", "flat", "copy", "take", "replace", "leave", "terminate", "actor", "process", "operator", "defined", "generic", "trust",
    "true", "false", "undefined", "and", "or",
    "unit", "prefixed", "unprefixed", "coerce",
};
static const char* const svTypeKeywords[] = { "bool", "int", "float", "char", "string", "byte", "word", "any" };
/* The contextual words (docs/language/01-basics.md "Keywords"): names everywhere, words only where they mean something - offered only there (svFitsContext) */
static const char* const svContextualKeywords[] = { "is", "of", "from", "under", "alive", "temporary", "local", "global", "where", "delete", "frozen", "map" };

/* Does the contextual word `kw` mean something at `wordStart` (the start of the word being typed), as the parser reads it: `is` after an operand on the same
 * line (`x is of T`, `x is in "m"`, `where T is of A`), `of`/`under`/`alive`/`temporary`/`local`/`global` after `is`, `from` after `is` or `coerce`, `where` after the head of a generic class
 * or method (`>` or `)`), `delete` at the start of a statement and after `try` and `catch`, `frozen` where a type or a declaration may begin, `map` where a value may (`map!T x`). */
static bool svFitsContext(FcCtx* t, const uint16_t* s, int wordStart, const char* kw) {
    int p = wordStart - 1, e, b;
    const char* before = NULL;
    bool r;
    size_t i;
    while (p >= 0 && svIsSpaceTab(s[p])) p--;
    if (streq0(kw, "delete") && (p < 0 || s[p] == '\n' || s[p] == '\r' || s[p] == '{' || s[p] == '}' || s[p] == ';' || s[p] == ')')) return true;
    if (streq0(kw, "frozen") && (p < 0 || strchr("\n\r{};(,<!$", s[p] < 128 ? (int)s[p] : 'a') != NULL)) return true;
    if (streq0(kw, "map") && p >= 0 && s[p] < 128 && strchr("=(,:?[", (int)s[p]) != NULL) return true;
    if (p < 0 || s[p] == '\n' || s[p] == '\r') return false;
    if (streq0(kw, "where")) return s[p] == '>' || s[p] == ')';
    if (!svIsWord(s[p])) return streq0(kw, "is") && (s[p] == ')' || s[p] == ']' || s[p] == '"' || s[p] == '\'');
    e = p + 1;
    for (b = p; b > 0 && svIsWord(s[b - 1]); b--) {}
    before = fc8FromU16(t, s + b, e - b);
    if (streq0(kw, "is")) {
        /* (an operand: a name, a number, `this` - not a keyword that stands before an expression) */
        r = true;
        for (i = 0; i < sizeof svKeywords / sizeof svKeywords[0]; i++)
            if (streq0(before, svKeywords[i]) && !streq0(before, "this") && !streq0(before, "true") && !streq0(before, "false") && !streq0(before, "undefined")) r = false;
        /* (nor one of the words of a test - but a variable may well be called `temporary`, `local` or `global`) */
        for (i = 0; i < sizeof svContextualKeywords / sizeof svContextualKeywords[0]; i++)
            if (streq0(before, svContextualKeywords[i]) && !streq0(before, "temporary") && !streq0(before, "local") && !streq0(before, "global")) r = false;
    }
    else if (streq0(kw, "frozen")) r = streq0(before, "of") || streq0(before, "public") || streq0(before, "private") || streq0(before, "protected") || streq0(before, "static") || streq0(before, "readonly");
    else if (streq0(kw, "delete")) r = streq0(before, "try") || streq0(before, "else") || streq0(before, "catch");
    else if (streq0(kw, "map")) r = streq0(before, "return") || streq0(before, "in");
    else if (streq0(kw, "from")) r = streq0(before, "is") || streq0(before, "coerce");
    else r = streq0(before, "is");
    return r;
}

#define SV_OWN_TYPE_SCORE 0.1f

static float svCompareKeywords(const char* current, const char* candidate, float baseScore) {
    float matchOffset = 0.0f, exactCase;
    int cl, nl;
    if (!current || !candidate) return 0.0f;
    if (svStartsWithIC(candidate, current)) matchOffset = 0.35f;
    else if (!svContainsIC(candidate, current)) return 0.0f;
    cl = fc8Units(current);
    nl = fc8Units(candidate);
    exactCase = cl > 0 && fcStartsWith(candidate, current) ? 0.05f : 0.0f;
    return baseScore + matchOffset + exactCase + ((1.0f - matchOffset - baseScore) * (float)cl / (float)nl);
}
static bool svMatchesPrefix(const char* candidate, const char* prefix) { return !prefix[0] || svStartsWithIC(candidate, prefix); }

typedef struct SvCompletion { SvLang* S; SvIndex* x; FcCtx* t; FcList* items; const uint16_t* src; int len; } SvCompletion;

static void svAdd(SvCompletion* q, const char* text, SvItemKind kind, float score, const char* detail, const char* doc) {
    SvItem* it = (SvItem*)fcAlloc(q->t, sizeof *it);
    it->text = text; it->kind = kind; it->score = score; it->detail = detail; it->doc = doc;
    it->order = q->items->count;
    fcListAdd(q->t, q->items, it);
}

static bool svIsVisible(SvIndex* x, const SvMember* m, const char* fromClass) {
    switch (m->access) {
        case SA_PRIVATE: return fromClass && strcmp(fromClass, m->owner) == 0;
        case SA_PROTECTED: return fromClass && (strcmp(fromClass, m->owner) == 0 || svDerivesFrom(x, fromClass, m->owner));
        default: return true;
    }
}
static bool svIsGeneratorHelper(const char* name) {
    return strlen(name) > 2 && name[0] == 'f' && name[1] == 'x' && ((name[2] >= 'A' && name[2] <= 'Z') || name[2] == '_');
}
static bool svIsListable(SvIndex* x, const SvMember* m) {
    SvClass* owner;
    if (m->kind == SM_CONSTRUCTOR || fcStartsWith(m->name, "operator") || fcStartsWith(m->name, "__")) return false;
    return !(svIsGeneratorHelper(m->name) && (owner = svClassGet(x, m->owner)) != NULL && owner->isGenerated);
}
static bool svIsLower(const char* name) {
    /* char.IsLower of the first UTF-16 unit (ASCII and the Latin-1 small letters) */
    unsigned char ch = (unsigned char)name[0];
    return (ch >= 'a' && ch <= 'z') || (ch == 0xC3 && (unsigned char)name[1] >= 0x9F && (unsigned char)name[1] <= 0xBF && (unsigned char)name[1] != 0xB7);
}
static bool svIsLibraryInternal(SvIndex* x, const SvMember* m) {
    SvClass* owner;
    return m->name[0] && (svIsLower(m->name) || m->name[0] == '_') && (owner = svClassGet(x, m->owner)) != NULL && svClassFromPrelude(owner);
}
static float svMemberBaseScore(SvIndex* x, const SvMember* m, int depth) {
    float score = 0.3f - 0.05f * (float)depth;
    if (score < 0.1f) score = 0.1f;
    return svIsLibraryInternal(x, m) ? score - 0.1f : score;
}

/* `receiver`: what the member is reached through (its type arguments stand in the detail; svUnknown: nothing is known) */
static void svAddMemberItem(SvCompletion* q, SvType receiver, SvMember* m, const char* prefix, float baseScore, bool showOwner) {
    FcCtx* t = q->t;
    const char* type = m->fullType ? m->fullType : m->typeName ? fcFmt(t, "%s%s", m->typeName, m->typeIsArray ? "[]" : "") : "";
    const char* owner = showOwner ? fcFmt(t, "  [%s]", m->owner) : "";
    const char* modifiers = fcFmt(t, "%s%s", m->isStatic ? "static " : "", m->access == SA_PRIVATE ? "private " : m->access == SA_PROTECTED ? "protected " : "");
    SvItemKind kind = m->kind == SM_METHOD ? CK_METHOD : m->kind == SM_PROPERTY ? CK_PROPERTY : CK_FIELD;
    const char* signature = m->signature ? m->signature : "";
    const char* detail;
    if (m->ownerParams && receiver.kind != TK_UNKNOWN) {   /* (`Add(Person value)` instead of `Add(T value)`) */
        SvSub sub = svSubOf(q->x, receiver, m);
        signature = svWithTypes(q->x, signature, &sub, true);
        type = svWithTypes(q->x, type, &sub, false);
    }
    if (m->kind == SM_METHOD) detail = fcFmt(t, "%s(%s)%s%s%s", modifiers, signature, type[0] ? " \xE2\x86\x92 " : "", type, owner);
    else if (m->kind == SM_PROPERTY) detail = fcFmt(t, "%sProperty%s%s%s", modifiers, type[0] ? " : " : "", type, owner);
    else detail = fcFmt(t, "%sField%s%s%s", modifiers, type[0] ? " : " : "", type, owner);
    svAdd(q, m->name, kind, svCompareKeywords(prefix, m->name, baseScore), detail, svDocAt(m->source, t, m->declLine));
}

/* Dedupe: per (text, kind) the best score (the first of equal ones), ordered by text ignoring case (stable) */
static int svCmpItemText(const void* a, const void* b) {
    const SvItem* p = *(const SvItem* const*)a;
    const SvItem* r = *(const SvItem* const*)b;
    int c = svCmpIC(p->text, r->text);
    return c ? c : p->order - r->order;
}
static int svCmpItemScore(const void* a, const void* b) {
    const SvItem* p = *(const SvItem* const*)a;
    const SvItem* r = *(const SvItem* const*)b;
    if (p->score != r->score) return p->score > r->score ? -1 : 1;
    return p->order - r->order;
}
static void svDedupe(SvCompletion* q) {
    FcDict best;
    FcList* out = fcListNew(q->t);
    int i;
    fcDictInit(q->t, &best, FC_KEY_STR);
    for (i = 0; i < q->items->count; i++) {
        SvItem* it = (SvItem*)q->items->items[i];
        const char* key = fcFmt(q->t, "%d\x01%s", (int)it->kind, it->text);
        void** slot = fcDictRef(&best, key);
        if (!slot) { fcDictAdd(&best, key, it); fcListAdd(q->t, out, it); }
        else if (((SvItem*)*slot)->score < it->score) {
            int k;
            for (k = 0; k < out->count; k++) if (out->items[k] == *slot) { it->order = ((SvItem*)*slot)->order; out->items[k] = it; break; }
            *slot = it;
        }
    }
    /* GroupBy keeps the order of the groups' first elements */
    for (i = 0; i < out->count; i++) ((SvItem*)out->items[i])->order = i;
    if (out->count > 1) qsort(out->items, (size_t)out->count, sizeof(void*), svCmpItemText);
    q->items = out;
}

static int svLineStart(const uint16_t* s, int offset) { int j = offset; while (j > 0 && s[j - 1] != '\n') j--; return j; }

/* IsAfterNew */
static bool svIsAfterNew(const uint16_t* s, int start) {
    int j = start, wordEnd;
    while (j >= 0 && (s[j] == ' ' || s[j] == '\t')) j--;
    if (j == start) return false;
    wordEnd = j;
    while (j >= 0 && svIsWord(s[j])) j--;
    return wordEnd - j == 3 && s[j + 1] == 'n' && s[j + 2] == 'e' && s[j + 3] == 'w';
}
static bool svIsQualifiedNameAfterNew(const uint16_t* s, int dotOffset) {
    int j = dotOffset - 1;
    while (j >= 0 && (svIsWord(s[j]) || s[j] == '.')) j--;
    return svIsAfterNew(s, j);
}

static void svAddVisibleTypes(SvCompletion* q, int offset, const char* prefix, bool includeInterfaces, bool includeEnums) {
    SvIndex* x = q->x;
    FcList* context = svContextAt(x, offset);
    FC_DICT_EACH(&x->classes, e) {
        SvClass* k = (SvClass*)e->value;
        const char* detail;
        if (k->name[0] == '$' || fcStartsWith(k->simpleName, "__")) continue;
        if ((k->isInterface && !includeInterfaces) || !svMatchesPrefix(k->simpleName, prefix)) continue;
        { const char* r = svResolveClassKey(x, k->simpleName, context, false); if (!r || strcmp(r, (const char*)e->key) != 0) continue; }
        detail = k->ns[0] ? fcFmt(q->t, "%s in %s", k->isInterface ? "Interface" : "Class", k->ns) : (k->isInterface ? "Interface" : "Class");
        svAdd(q, k->simpleName, CK_CLASS, svCompareKeywords(prefix, k->simpleName, svClassFromPrelude(k) ? 0.0f : SV_OWN_TYPE_SCORE), detail, svDocAt(k->source, q->t, k->declLine));
    }
    if (!includeEnums) return;
    FC_DICT_EACH(&x->enumMembers, e) {
        const char* key = (const char*)e->key;
        const char* simple = svAfterLastDot(key);
        const char* r;
        if (!svMatchesPrefix(simple, prefix) || !(r = svResolveEnumKey(x, simple, context)) || strcmp(r, key) != 0) continue;
        svAdd(q, simple, CK_ENUM, svCompareKeywords(prefix, simple, fcDictHas(&x->enumPreludes, key) ? 0.0f : SV_OWN_TYPE_SCORE),
            svHasChar(key, '.') ? fcFmt(q->t, "Enum in %s", fcStrN(q->t, key, (size_t)(simple - 1 - key))) : "Enum", NULL);
    }
}

static void svAddTopLevelNamespaces(SvCompletion* q, const char* prefix) {
    FcList* ms = svMembersOfNamespace(q->x, "");
    int i;
    for (i = 0; i < ms->count; i++) {
        SvNsMember* m = (SvNsMember*)ms->items[i];
        if (m->kind == SN_NAMESPACE && svMatchesPrefix(m->name, prefix)) svAdd(q, m->name, CK_NAMESPACE, svCompareKeywords(prefix, m->name, 0.0f), "Namespace", NULL);
    }
}

static void svAddFallbackMembers(SvCompletion* q, const char* prefix, const char* fromClass, bool fromLibraries) {
    SvIndex* x = q->x;
    int i;
    FC_DICT_EACH(&x->classes, e) {
        SvClass* k = (SvClass*)e->value;
        if (svClassFromPrelude(k) != fromLibraries || k->name[0] == '$' || fcStartsWith(k->simpleName, "__")) continue;
        for (i = 0; i < k->members->count; i++) {
            SvMember* m = (SvMember*)k->members->items[i];
            if (svIsListable(x, m) && !m->isStatic && svMatchesPrefix(m->name, prefix) && svIsVisible(x, m, fromClass) && !svIsLibraryInternal(x, m))
                svAddMemberItem(q, svUnknown, m, prefix, 0.0f, true);
        }
    }
}

/* the types and namespaces of a namespace after `Name.` */
static void svAddNamespaceMembers(SvCompletion* q, const char* ns, int dotOffset, const char* prefix) {
    bool afterNew = svIsQualifiedNameAfterNew(q->src, dotOffset);
    FcList* ms = svMembersOfNamespace(q->x, ns);
    int i;
    for (i = 0; i < ms->count; i++) {
        SvNsMember* m = (SvNsMember*)ms->items[i];
        SvItemKind kind;
        const char* detail;
        if (!svMatchesPrefix(m->name, prefix)) continue;
        if (afterNew && (m->kind == SN_INTERFACE || m->kind == SN_ENUM)) continue;
        switch (m->kind) {
            case SN_NAMESPACE: kind = CK_NAMESPACE; detail = fcFmt(q->t, "Namespace %s", m->fullName); break;
            case SN_INTERFACE: kind = CK_CLASS; detail = "Interface"; break;
            case SN_ENUM: kind = CK_ENUM; detail = "Enum"; break;
            default: kind = CK_CLASS; detail = "Class"; break;
        }
        svAdd(q, m->name, kind, svCompareKeywords(prefix, m->name, 0.3f), detail, NULL);
    }
}

static void svGetMemberSuggestions(SvCompletion* q, int offset, int dotOffset, const char* prefix) {
    SvIndex* x = q->x;
    int dotTok = svFindTokenIndex(x, dotOffset);
    bool with = dotTok >= 2 && (SVTY(x, dotTok - 1) == TT_LBrace || (SVTY(x, dotTok - 1) == TT_Comma));   /* (`x with { .`: its fields and properties) */
    SvType receiver = with ? svWithReceiver(x, dotTok) : svResolveReceiver(x, dotOffset);
    const char* fromClass = svEnclosingClassAt(x, offset);
    int i;
    switch (receiver.kind) {
        case TK_NAMESPACE: svAddNamespaceMembers(q, receiver.name, dotOffset, prefix); break;
        case TK_ENUM: {
            FcList* members = (FcList*)fcDictGet(&x->enumMembers, receiver.name);
            if (members)
                for (i = 0; i < members->count; i++) {
                    const char* name = (const char*)members->items[i];
                    if (svMatchesPrefix(name, prefix)) svAdd(q, name, CK_ENUMMEMBER, svCompareKeywords(prefix, name, 0.3f), fcFmt(q->t, "Enum %s", receiver.name), NULL);
                }
            break;
        }
        case TK_INSTANCE: case TK_STATIC: {
            FcList* all = svMembersOfWithDepth(x, receiver.name);
            for (i = 0; i < all->count; i++) {
                SvMemberAt* at = (SvMemberAt*)all->items[i];
                SvMember* m = at->m;
                bool staticOk;
                if (!svIsListable(x, m) || !svMatchesPrefix(m->name, prefix) || !svIsVisible(x, m, fromClass) || (with && m->kind != SM_FIELD && m->kind != SM_PROPERTY)) continue;
                staticOk = receiver.kind == TK_STATIC ? m->isStatic : (!m->isStatic || receiver.viaThis);
                if (!staticOk) continue;
                svAddMemberItem(q, receiver, m, prefix, svMemberBaseScore(x, m, at->depth), at->depth > 0);
            }
            /* (a class beside a namespace of the same name: `I18n.` reaches the static members of the class and the types of the namespace) */
            if (receiver.kind == TK_STATIC && svDictKey(&x->namespaces, receiver.name) != NULL) svAddNamespaceMembers(q, svDictKey(&x->namespaces, receiver.name), dotOffset, prefix);
            break;
        }
        case TK_PRIMITIVE: case TK_ARRAY: {
            int n, at;
            const SvBuiltin* b = svBuiltinsFor(receiver, &n);
            const char* ext;
            for (i = 0; i < n; i++) {
                const char* type;
                const char* detail;
                if (!svMatchesPrefix(b[i].name, prefix)) continue;
                type = b[i].returnType ? (strcmp(b[i].returnType, "buffer") == 0 ? "byte[]" : b[i].returnType) : "";
                detail = b[i].isProperty ? fcFmt(q->t, "Property : %s", type) : fcFmt(q->t, "(%s)%s%s", b[i].signature, type[0] ? " \xE2\x86\x92 " : "", type);
                svAdd(q, b[i].name, b[i].isProperty ? CK_PROPERTY : CK_METHOD, svCompareKeywords(prefix, b[i].name, 0.3f), detail, NULL);
            }
            for (at = 0; (ext = svExtensionClassAt(receiver, at)) != NULL || at == 0; at++) {
                FcList* all;
                if (ext == NULL || !fcDictHas(&x->classes, ext)) continue;
                all = svMembersOfWithDepth(x, ext);
                for (i = 0; i < all->count; i++) {
                    SvMember* m = ((SvMemberAt*)all->items[i])->m;
                    if (m->kind == SM_METHOD && (at == 0 || m->extension) && svIsListable(x, m) && svMatchesPrefix(m->name, prefix) && svIsVisible(x, m, fromClass)) svAddMemberItem(q, receiver, m, prefix, 0.3f, false);
                }
            }
            break;
        }
        case TK_LAMBDA: break;   /* (a lambda has no members) */
        default:
            if (with) break;
            svAddFallbackMembers(q, prefix, fromClass, false);
            if (q->items->count == 0 && prefix[0]) svAddFallbackMembers(q, prefix, fromClass, true);
            break;
    }
}

static void svGetIdentifierSuggestions(SvCompletion* q, int offset, const char* prefix) {
    SvIndex* x = q->x;
    FcList* ps;
    FcList* vars;
    const char* enclosing;
    size_t i;
    int k;
    for (i = 0; i < sizeof svKeywords / sizeof svKeywords[0]; i++)
        if (svMatchesPrefix(svKeywords[i], prefix)) svAdd(q, svKeywords[i], CK_KEYWORD, svCompareKeywords(prefix, svKeywords[i], 0.05f), NULL, NULL);
    for (i = 0; i < sizeof svContextualKeywords / sizeof svContextualKeywords[0]; i++)
        if (svMatchesPrefix(svContextualKeywords[i], prefix) && svFitsContext(q->t, q->src, offset - fc8Units(prefix), svContextualKeywords[i]))
            svAdd(q, svContextualKeywords[i], CK_KEYWORD, svCompareKeywords(prefix, svContextualKeywords[i], 0.05f), NULL, NULL);
    for (i = 0; i < sizeof svTypeKeywords / sizeof svTypeKeywords[0]; i++)
        if (svMatchesPrefix(svTypeKeywords[i], prefix)) svAdd(q, svTypeKeywords[i], CK_TYPEKEYWORD, svCompareKeywords(prefix, svTypeKeywords[i], 0.05f), NULL, NULL);
    svAddVisibleTypes(q, offset, prefix, true, true);
    svAddTopLevelNamespaces(q, prefix);
    ps = svEnclosingFunctionParams(x, offset);
    for (k = 0; k < ps->count; k++) {
        const char* name = ((SvParam*)ps->items[k])->name;
        if (svMatchesPrefix(name, prefix)) svAdd(q, name, CK_PARAMETER, svCompareKeywords(prefix, name, 0.25f), NULL, NULL);
    }
    vars = svLocalVarsBeforeCursor(x, !prefix[0] ? offset : offset - fc8Units(prefix));
    for (k = 0; k < vars->count; k++) {
        const char* name = (const char*)vars->items[k];
        if (svMatchesPrefix(name, prefix)) svAdd(q, name, CK_VARIABLE, svCompareKeywords(prefix, name, 0.25f), NULL, NULL);
    }
    enclosing = svEnclosingClassAt(x, offset);
    if (enclosing) {
        bool staticOnly = svIsInStaticMethod(x, offset);
        FcList* all = svMembersOfWithDepth(x, enclosing);
        for (k = 0; k < all->count; k++) {
            SvMemberAt* at = (SvMemberAt*)all->items[k];
            SvMember* m = at->m;
            float base;
            if (!(svIsListable(x, m) && svMatchesPrefix(m->name, prefix) && svIsVisible(x, m, enclosing) && (!staticOnly || m->isStatic))) continue;
            base = 0.2f - 0.03f * (float)at->depth;
            if (base < 0.1f) base = 0.1f;
            svAddMemberItem(q, svT(TK_INSTANCE, enclosing), m, prefix, base - (svIsLibraryInternal(x, m) ? 0.1f : 0.0f), at->depth > 0);
        }
    }
}

/* `(?:^|,)\s*([A-Za-z_][A-Za-z0-9_]*):\s` over the arguments written so far */
static void svGivenNames(SvCompletion* q, const uint16_t* s, int from, int to, FcDict* given) {
    int i = from;
    while (i <= to) {
        if (i == from || s[i - 1] == ',') {
            int p = i, a;
            while (p < to && fcIsWhiteSpace(s[p])) p++;
            a = p;
            if (p < to && ((s[p] >= 'A' && s[p] <= 'Z') || (s[p] >= 'a' && s[p] <= 'z') || s[p] == '_')) {
                p++;
                while (p < to && ((s[p] >= 'A' && s[p] <= 'Z') || (s[p] >= 'a' && s[p] <= 'z') || (s[p] >= '0' && s[p] <= '9') || s[p] == '_')) p++;
                if (p + 1 < to + 1 && p < to && s[p] == ':' && p + 1 < to && fcIsWhiteSpace(s[p + 1])) fcSetAdd(given, fc8FromU16(q->t, s + a, p - a));
            }
        }
        i++;
    }
}

static void svAddNamedArgumentSuggestions(SvCompletion* q, int beforeWord, const char* prefix) {
    const uint16_t* s = q->src;
    SvIndex* x = q->x;
    int k = beforeWord, depth = 0, open = -1, j, nameEnd, nameStart, i;
    FcDict given;
    FcList* members = fcListNew(q->t);
    const char* callee;
    const char* fromClass;
    FcDict names;
    while (k >= 0 && (s[k] == ' ' || s[k] == '\t')) k--;
    if (k < 0 || (s[k] != '(' && s[k] != ',')) return;
    for (j = k; j >= 0 && j > k - 4000; j--) {
        uint16_t ch = s[j];
        if (ch == ')' || ch == ']' || ch == '}') depth++;
        else if (ch == '(' || ch == '[' || ch == '{') {
            if (depth == 0) { if (ch == '(') open = j; break; }
            depth--;
        }
    }
    if (open < 0) return;
    fcDictInit(q->t, &given, FC_KEY_STR);
    { int to = beforeWord + 1 > open + 1 ? beforeWord + 1 : open + 1; svGivenNames(q, s, open + 1, to, &given); }
    nameEnd = open - 1;
    while (nameEnd >= 0 && (s[nameEnd] == ' ' || s[nameEnd] == '\t')) nameEnd--;
    nameStart = nameEnd;
    while (nameStart >= 0 && (svIsWord(s[nameStart]) || s[nameStart] == '.')) nameStart--;
    callee = fc8FromU16(q->t, s + nameStart + 1, nameEnd - nameStart);
    if (!callee[0]) return;
    if (svIsAfterNew(s, nameStart)) {
        const char* cls = svTryFindClass(x, callee, open);
        FcList* all;
        if (!cls) return;
        all = svMembersOfWithDepth(x, cls);
        for (i = 0; i < all->count; i++) { SvMemberAt* at = (SvMemberAt*)all->items[i]; if (at->depth == 0 && at->m->kind == SM_CONSTRUCTOR) fcListAdd(q->t, members, at->m); }
    } else {
        const char* dot = strrchr(callee, '.');
        const char* method = dot ? dot + 1 : callee;
        const char* cls = NULL;
        FcList* all;
        if (dot) {
            /* the offset of that dot in the source: nameStart + 1 + (units before the dot) */
            int dotUnits = fc8Units(fcStrN(q->t, callee, (size_t)(dot - callee)));
            SvType receiver = svResolveReceiver(x, nameStart + 1 + dotUnits);
            if (receiver.kind == TK_INSTANCE || receiver.kind == TK_STATIC) cls = receiver.name;
        } else cls = svEnclosingClassAt(x, open);
        if (!cls) return;
        all = svMembersOfWithDepth(x, cls);
        for (i = 0; i < all->count; i++) { SvMember* m = ((SvMemberAt*)all->items[i])->m; if (m->kind == SM_METHOD && strcmp(m->name, method) == 0) fcListAdd(q->t, members, m); }
    }
    fromClass = svEnclosingClassAt(x, open);
    fcDictInit(q->t, &names, FC_KEY_STR);
    for (i = 0; i < members->count; i++) {
        SvMember* m = (SvMember*)members->items[i];
        int p;
        if (!svIsVisible(x, m, fromClass)) continue;
        for (p = 0; p < m->paramNames->count; p++) {
            const char* name = (const char*)m->paramNames->items[p];
            if (!fcSetAdd(&names, name)) continue;
            if (!fcDictHas(&given, name) && svMatchesPrefix(name, prefix))
                svAdd(q, fcFmt(q->t, "%s: ", name), CK_PARAMETER, svCompareKeywords(prefix, name, 0.4f), "named argument", NULL);
        }
    }
}

/* Is the offset inside a comment or the text of a string? *hole: it is in the `{ }` of a `$"..."` (or not in a string at all: -1) - the offset of the `$`,
 * *end: where that string ends. Read as the lexer reads it; a string ends with its line at the latest. */
static bool svInTextAt(const uint16_t* s, int len, int offset, int* hole, int* end) {
    int i = 0, k, level;
    *hole = -1; *end = -1;
    while (i < offset) {
        uint16_t c = s[i];
        if (c == '/' && i + 1 < len && s[i + 1] == '/') {
            while (i < len && s[i] != '\n') i++;
            if (offset <= i) return true;
        } else if (c == '/' && i + 1 < len && s[i + 1] == '*') {
            i += 2;
            while (i < len && !(s[i] == '*' && i + 1 < len && s[i + 1] == '/')) i++;
            i += 2;
            if (offset < i) return true;
        } else if (c == '"' || c == '\'') {
            i++;
            while (i < len && s[i] != c && s[i] != '\n') i += s[i] == '\\' ? 2 : 1;
            if (offset <= i) return true;
            i++;
        } else if (c == '$' && i + 1 < len && s[i + 1] == '"') {
            int start = i, holeFrom = -1;
            bool inside = false;
            i += 2;
            while (i < len && s[i] != '\n') {
                if (holeFrom < 0) {
                    if (s[i] == '"') break;
                    if (s[i] == '\\') { i += 2; continue; }
                    if (s[i] == '{') { if (i + 1 < len && s[i + 1] == '{') { i += 2; continue; } holeFrom = i; level = 1; }
                    i++;
                    continue;
                }
                if (s[i] == '"') {   /* (a string inside) */
                    for (k = i + 1; k < len && s[k] != '"' && s[k] != '\n'; k++) if (s[k] == '\\') k++;
                    if (offset > i && offset <= k) return true;
                    if (k >= len || s[k] == '\n') break;   /* (the hole is not closed yet: this quote ends the whole) */
                    i = k + 1;
                    continue;
                }
                if (s[i] == '{') level++;
                else if (s[i] == '}' && --level == 0) { if (offset > holeFrom && offset <= i) inside = true; holeFrom = -1; }
                i++;
            }
            if (holeFrom >= 0 && offset > holeFrom && offset <= i) inside = true;
            if (inside) { *hole = start; *end = i < len && s[i] == '"' ? i + 1 : i; return false; }
            if (offset <= i) return true;
            i++;
        } else i++;
    }
    return false;
}
/* the text with the `$"..."` from `start` to `end` blank but for the hole around `offset` - the expression there reads like any other */
static uint16_t* svHoleText(FcCtx* t, const uint16_t* s, int len, int start, int end, int offset) {
    uint16_t* r = (uint16_t*)fcAlloc(t, sizeof(uint16_t) * (size_t)(len + 1));
    int from, to, level = 0, i;
    memcpy(r, s, sizeof(uint16_t) * (size_t)len);
    r[len] = 0;
    for (from = offset - 1; from > start; from--) { if (s[from] == '}') level++; else if (s[from] == '{' && level-- == 0) break; }
    for (to = offset, level = 0; to < end; to++) { if (s[to] == '{') level++; else if (s[to] == '"' || (s[to] == '}' && level-- == 0)) break; }
    for (i = start; i < end; i++) if (i <= from || i >= to) r[i] = ' ';
    return r;
}

/* what fits where a value of a known type goes: the members of the enum (`Color.Red`), `true`/`false`, after `new` the class and those derived from it */
static void svAddExpected(SvCompletion* q, int wordStart, const char* prefix, bool afterNew) {
    SvIndex* x = q->x;
    SvType want = svExpectedAt(x, wordStart);
    FcList* context = svContextAt(x, wordStart);
    int i;
    if (afterNew) {
        for (i = 0; i < q->items->count; i++) {
            SvItem* it = (SvItem*)q->items->items[i];
            const char* key = it->kind == CK_CLASS && want.kind == TK_INSTANCE ? svResolveClassKey(x, it->text, context, false) : NULL;
            if (!key) continue;
            if (strcmp(key, want.name) == 0) { it->score += 1.0f; if (want.args) { const char* full = svWrittenType(x, want); const char* dot = strchr(full, '<'); if (dot) it->text = fcFmt(q->t, "%s%s", it->text, dot); } }
            else if (svDerivesFrom(x, key, want.name)) it->score += 0.5f;
        }
        return;
    }
    if (want.kind == TK_PRIMITIVE && want.name && strcmp(want.name, "bool") == 0) {
        for (i = 0; i < q->items->count; i++) { SvItem* it = (SvItem*)q->items->items[i]; if (it->kind == CK_KEYWORD && (streq0(it->text, "true") || streq0(it->text, "false"))) it->score += 0.25f; }
    }
    if (want.kind == TK_PRIMITIVE && want.name && fcDictHas(&x->enumMembers, want.name)) {
        FcList* members = (FcList*)fcDictGet(&x->enumMembers, want.name);
        const char* shown = svAfterLastDot(want.name);
        const char* r = svResolveEnumKey(x, shown, context);
        if (!r || strcmp(r, want.name) != 0) shown = want.name;
        for (i = 0; i < members->count; i++) {
            const char* name = (const char*)members->items[i];
            const char* text = fcFmt(q->t, "%s.%s", shown, name);
            if (svMatchesPrefix(name, prefix) || svMatchesPrefix(text, prefix)) svAdd(q, text, CK_ENUMMEMBER, 2.0f - 0.001f * (float)i, fcFmt(q->t, "Enum %s", want.name), NULL);
        }
    }
}

/* `#using` typed so far: ^[ \t]*#using[ \t]+([A-Za-z0-9_.]*)$ (ignore case) on the text of the line before the cursor; NULL: no such line */
static const char* svUsingTyped(SvCompletion* q, int lineStart, int offset) {
    const uint16_t* s = q->src;
    int p = lineStart, a, i;
    while (p < offset && svIsSpaceTab(s[p])) p++;
    if (p + 6 > offset || s[p] != '#' || svFold(s[p + 1]) != 'U' || svFold(s[p + 2]) != 'S' || svFold(s[p + 3]) != 'I' || svFold(s[p + 4]) != 'N' || svFold(s[p + 5]) != 'G') return NULL;
    p += 6;
    if (p >= offset || !svIsSpaceTab(s[p])) return NULL;
    while (p < offset && svIsSpaceTab(s[p])) p++;
    a = p;
    for (i = p; i < offset; i++) if (!(svIsWord(s[i]) && s[i] < 128) && s[i] != '.') return NULL;
    return fc8FromU16(q->t, s + a, offset - a);
}

static void svGetUsingSuggestions(SvCompletion* q, const char* typed) {
    const char* dot = strrchr(typed, '.');
    const char* parent = dot ? fcStrN(q->t, typed, (size_t)(dot - typed)) : "";
    const char* prefix = dot ? dot + 1 : typed;
    FcList* ms = svMembersOfNamespace(q->x, parent);
    int i;
    for (i = 0; i < ms->count; i++) {
        SvNsMember* m = (SvNsMember*)ms->items[i];
        if (m->kind == SN_NAMESPACE && svMatchesPrefix(m->name, prefix)) svAdd(q, m->name, CK_NAMESPACE, svCompareKeywords(prefix, m->name, 0.3f), fcFmt(q->t, "Namespace %s", m->fullName), NULL);
    }
}

/* A cast or a typed copy at `op` (a '!' or a '$' directly before the word at the cursor): a suffix that touches its value - a name, a number, `)`, `]`,
 * a quote (`x!int`, `n$byte`, `(a + b)!float`, `copy!List<int> x`, `copy$byte[] x`) - not a prefix (`!x`, `a && !b`, `copy !x`) and not `!=`.
 * *typedCopy: the word before it is `copy` or `flat`. (docs/spec/TYPING.md 4.2.1, 4.9) */
static bool svIsCastAt(const uint16_t* s, int len, int op, bool* typedCopy) {
    int b, e;
    *typedCopy = false;
    if (op < 1 || (s[op] != '!' && s[op] != '$')) return false;
    if (s[op] == '!' && op + 1 < len && s[op + 1] == '=') return false;
    if (!svIsWord(s[op - 1]) && s[op - 1] != ')' && s[op - 1] != ']' && s[op - 1] != '"' && s[op - 1] != '\'') return false;
    if (!svIsWord(s[op - 1])) return true;
    e = op;
    for (b = op - 1; b > 0 && svIsWord(s[b - 1]); b--) {}
    *typedCopy = e - b == 4 && ((s[b] == 'c' && s[b + 1] == 'o' && s[b + 2] == 'p' && s[b + 3] == 'y') || (s[b] == 'f' && s[b + 1] == 'l' && s[b + 2] == 'a' && s[b + 3] == 't'));
    return true;
}

/* The types after a cast: `!` checks and converts into every type (the type keywords, a width `int[8]`/`float[32]`, an array cast `int[]`/`byte[]`/`int[8][]`,
 * a class, an interface, an enum, a namespace on the way to one); `$` cuts a number only (`int`, `float`, `byte`, `word`, `char`, a width - no array: a whole
 * array is cut by `copy$byte[] x`). A typed copy (`copy!`, `flat!`, `copy$`, `flat$`) makes a List, a Dictionary or an array: the array forms and the classes. */
static void svAddCastTypes(SvCompletion* q, int offset, const char* prefix, bool cutting, bool typedCopy) {
    static const char* const checkWords[] = { "int", "float", "bool", "char", "string", "byte", "word", "any" };
    static const char* const cutWords[] = { "int", "float", "byte", "word", "char" };
    static const char* const widths[] = { "int[8]", "int[16]", "int[32]", "int[64]", "float[8]", "float[16]", "float[32]", "float[64]" };
    static const char* const arrays[] = { "int[]", "float[]", "bool[]", "char[]", "string[]", "byte[]", "word[]", "int[8][]", "int[16][]", "int[32][]", "float[32][]" };
    const char* const* words = cutting ? cutWords : checkWords;
    size_t nWords = cutting ? sizeof cutWords / sizeof cutWords[0] : sizeof checkWords / sizeof checkWords[0];
    const char* how = cutting ? "cuts" : "checks";
    size_t i;
    if (!typedCopy) {
        for (i = 0; i < nWords; i++)
            if (svMatchesPrefix(words[i], prefix)) svAdd(q, words[i], CK_TYPEKEYWORD, svCompareKeywords(prefix, words[i], 0.3f), fcFmt(q->t, "cast (%s)", how), NULL);
        for (i = 0; i < sizeof widths / sizeof widths[0]; i++)
            if (svMatchesPrefix(widths[i], prefix)) svAdd(q, widths[i], CK_TYPEKEYWORD, svCompareKeywords(prefix, widths[i], 0.25f), fcFmt(q->t, "a bit width (%s)", how), NULL);
    }
    if (!cutting || typedCopy)
        for (i = 0; i < sizeof arrays / sizeof arrays[0]; i++) {
            if (cutting && (fcStartsWith(arrays[i], "bool") || fcStartsWith(arrays[i], "string"))) continue;
            if (svMatchesPrefix(arrays[i], prefix))
                svAdd(q, arrays[i], CK_TYPEKEYWORD, svCompareKeywords(prefix, arrays[i], 0.2f), typedCopy ? fcFmt(q->t, "a new array (%s)", how) : "array cast (checks, converts nothing)", NULL);
        }
    if (!cutting || typedCopy) {
        svAddVisibleTypes(q, offset, prefix, !typedCopy, !typedCopy);
        svAddTopLevelNamespaces(q, prefix);
    }
}

/* GetSuggestions - nothing in a comment or the text of a string (svInTextAt); the items best first; *replaceStart: the start of the word at the cursor */
static FcList* svGetSuggestions(SvLang* S, SvIndex* x, int offset, int* replaceStart) {
    SvCompletion q;
    const uint16_t* s = x->src;
    int i, start;
    const char* typed;
    q.S = S; q.x = x; q.t = S->tmp; q.items = fcListNew(S->tmp); q.src = s; q.len = x->srcLen;
    *replaceStart = offset;
    if (offset < 0 || offset > x->srcLen) return q.items;
    i = offset - 1;
    start = i;
    while (start >= 0 && svIsWord(s[start])) start--;
    *replaceStart = start + 1;
    if ((typed = svUsingTyped(&q, svLineStart(s, offset), offset)) != NULL) svGetUsingSuggestions(&q, typed);
    else if (i >= 0 && s[i] == '.') svGetMemberSuggestions(&q, offset, i, "");
    else if (start >= 0 && s[start] == '.') svGetMemberSuggestions(&q, offset, start, fc8FromU16(q.t, s + start + 1, offset - start - 1));
    else {
        const char* idPrefix = start + 1 <= offset ? fc8FromU16(q.t, s + start + 1, offset - start - 1) : "";
        bool typedCopy;
        if (start >= 0 && svIsCastAt(s, x->srcLen, start, &typedCopy)) svAddCastTypes(&q, offset, idPrefix, s[start] == '$', typedCopy);
        else if (svIsAfterNew(s, start)) {
            svAddVisibleTypes(&q, offset, idPrefix, false, false);
            svAddTopLevelNamespaces(&q, idPrefix);
            svAddExpected(&q, start + 1, idPrefix, true);
        } else {
            svGetIdentifierSuggestions(&q, offset, idPrefix);
            svAddExpected(&q, start + 1, idPrefix, false);
            svDedupe(&q);   /* (before the named arguments are added: one that is also an identifier stays twice) */
            svAddNamedArgumentSuggestions(&q, start, idPrefix);
            for (i = 0; i < q.items->count; i++) ((SvItem*)q.items->items[i])->order = i;
            if (q.items->count > 1) qsort(q.items->items, (size_t)q.items->count, sizeof(void*), svCmpItemScore);
            return q.items;
        }
    }
    svDedupe(&q);
    for (i = 0; i < q.items->count; i++) ((SvItem*)q.items->items[i])->order = i;
    if (q.items->count > 1) qsort(q.items->items, (size_t)q.items->count, sizeof(void*), svCmpItemScore);
    return q.items;
}
