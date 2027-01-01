/* native/forge/mapping.c - `map!T x` (docs/language/13-ownership.md "Mapping objects", SPEC 2.4.1): a new T from an object of another class, field by field.
 * Part of typechecker.c.
 *
 * The type checker knows both types: it finds the source of each public field of the target (by the names of both, with `[Map Other]`), reports what has none
 * or more than one (TC075), and writes for each pair of types a method in fire - a class `__Map_<hash>` with `M0(Person s)`, `M1(List<Person> s)`, ... The front
 * end then runs once more (fcMapAgain): the parser puts the class behind the source that maps and a call of its method in the place of `map!T x` (fcMapCall).
 * So everything behind the type checker sees ordinary methods. A program without `map!` runs the front end once, as always. */

#define TC_MapCode "TC075"   /* `map!T x`: a field of the target without a source, with more than one, of a type that does not fit */

static const char* fcBaseName(const char* path);

/* a call in the text of a method: \x01<number>\x02 - whether the memo goes along is known when all are written */
typedef struct FcMapPair FcMapPair;
typedef struct FcMapClass FcMapClass;
struct FcMapPair {
    int number, line;
    const char* from;      /* the text of the source type, of the target type */
    const char* to;
    const char* params;    /* the parameters behind the source (", string a0"), as they are passed on (", a0") */
    const char* passes;
    const char* body;
    FcList* calls;         /* FcMapPair* */
    bool building, memo, failed, cyclic;
};
struct FcMapClass { int source; const char* name; FcList* pairs; FcDict* byKey; };
typedef struct FcMapField { const char* name; const FcST* type; bool isProperty, isReadonly, hasValue; FcList* names; } FcMapField;

static FcMaps* MapsOf(FcCtx* c) {
    if (c->maps == NULL) {
        FcMaps* m = (FcMaps*)fcAlloc(c, sizeof *m);
        m->sites = fcDictNew(c, FC_KEY_STR);
        m->classes = fcListNew(c);
        c->maps = m;
    }
    return (FcMaps*)c->maps;
}
static FcMapClass* MapClassOf(FcTC* t, const char* key) {
    FcMaps* m = MapsOf(TC_);
    FcMapClass* k;
    const FcProcessed* p;
    const char* text;
    uint32_t h = 2166136261u;
    bool taken;
    int i, n;
    for (i = 0; i < m->classes->count; i++) if (((FcMapClass*)m->classes->items[i])->source == t->source) return (FcMapClass*)m->classes->items[i];
    /* (the name is the same in every program the source is part of: a library is built on its own) */
    p = TC_->lineSources && t->source >= 0 && t->source < TC_->lineSourceTotal ? TC_->lineSources[t->source] : NULL;
    text = TF(t, "%s|%s|%s", p && p->module ? p->module : "", p && p->name ? fcBaseName(p->name) : "", strchr(key, ':'));
    for (i = 0; text[i]; i++) h = (h ^ (uint8_t)text[i]) * 16777619u;
    k = (FcMapClass*)fcAlloc(TC_, sizeof *k);
    k->source = t->source;
    k->name = TF(t, "__Map_%08x", (unsigned)h);
    for (n = 2; ; n++) {
        taken = false;
        for (i = 0; i < m->classes->count; i++) if (streq0(((FcMapClass*)m->classes->items[i])->name, k->name)) taken = true;
        if (!taken) break;
        k->name = TF(t, "__Map_%08x_%d", (unsigned)h, n);
    }
    k->pairs = fcListNew(TC_);
    k->byKey = fcDictNew(TC_, FC_KEY_STR);
    fcListAdd(TC_, m->classes, k);
    return k;
}

typedef struct FcMapRun { FcTC* t; FcMapClass* cls; int line; const char* what; int temps; FcMapPair* now; bool failed; } FcMapRun;
static void MapError(FcMapRun* r, const char* message) {
    r->failed = true;
    ReportError(r->t, TC_MapCode, TF(r->t, "'%s': %s", r->what, message), r->line);
}

/* ---- the fields ---- */
/* the names of a field for a mapping: its own and those of its `[Map Other]` */
static FcList* MapNames(FcMapRun* r, const char* name, FcList* attributes, const char* cls) {
    FcTC* t = r->t;
    FcList* names = fcListNew(TC_);
    int i, k;
    fcListAdd(TC_, names, (void*)name);
    for (i = 0; attributes != NULL && i < attributes->count; i++) {
        const FcAttributeDecl* a = (const FcAttributeDecl*)attributes->items[i];
        if (!streq0(a->name, "Map")) continue;
        if (a->args->count == 0) MapError(r, TF(t, "'[Map]' of '%s.%s' needs a name ('[Map OtherName]')", PlainName(t, cls), name));
        for (k = 0; k < a->args->count; k++) {
            const FcExpr* e = (const FcExpr*)a->args->items[k];
            if (e->kind == EK_IdentifierExpr) fcListAdd(TC_, names, (void*)((const FcIdentifierExpr*)e)->name);
            else if (e->kind == EK_LiteralExpr && ((const FcLiteralExpr*)e)->value.kind == VK_String) fcListAdd(TC_, names, (void*)((const FcLiteralExpr*)e)->value.s);
            else MapError(r, TF(t, "'[Map %s]' of '%s.%s': the other name of a field is a name ('[Map OtherName]')", (const char*)a->argTexts->items[k], PlainName(t, cls), name));
        }
    }
    return names;
}
static bool MapNamesMeet(const FcList* a, const FcList* b) {
    int i, k;
    for (i = 0; i < a->count; i++) for (k = 0; k < b->count; k++) if (streq0((const char*)a->items[i], (const char*)b->items[k])) return true;
    return false;
}
static void MapAddField(FcTC* t, FcList* to, const char* name, const FcST* type, bool isProperty, bool isReadonly, bool hasValue, FcList* names) {
    FcMapField* f;
    int i;
    for (i = 0; i < to->count; i++) if (streq0(((FcMapField*)to->items[i])->name, name)) return;   /* (the one of the derived class) */
    f = (FcMapField*)fcAlloc(TC_, sizeof *f);
    f->name = name; f->type = type; f->isProperty = isProperty; f->isReadonly = isReadonly; f->hasValue = hasValue; f->names = names;
    fcListAdd(TC_, to, f);
}
/* the public fields and properties of a class or an interface: those that can be read (the source), those that can be set (the target) */
static FcList* MapFields(FcMapRun* r, const FcST* s, bool target) {
    FcTC* t = r->t;
    FcList* out = fcListNew(TC_);
    FcList* chain = Chain(t, s);
    int i, k, j;
    for (i = 0; i < chain->count; i++) {
        FcChainEntry* e = (FcChainEntry*)chain->items[i];
        FcClassDecl* decl = (FcClassDecl*)e->decl;
        for (k = 0; k < decl->members->count; k++) {
            FcStmt* m = (FcStmt*)decl->members->items[k];
            if (m->kind == SK_FieldDecl) {
                FcFieldDecl* f = (FcFieldDecl*)m;
                if (f->isStatic || f->access != ACC_Public) continue;
                MapAddField(t, out, f->name, target ? FieldType(t, f, e->map) : MayBeUndefined(t, FieldType(t, f, e->map)), false, f->isReadonly, f->initializer != NULL, MapNames(r, f->name, f->attributes, decl->name));
            } else if (m->kind == SK_PropertyDecl) {
                FcPropertyDecl* p = (FcPropertyDecl*)m;
                bool hasValue = false;
                const char* backing;
                if (p->isStatic || p->access != ACC_Public || (target ? p->setter == NULL : p->getter == NULL)) continue;
                backing = TF(t, "_Auto%s", p->name);
                for (j = 0; j < decl->members->count; j++) {
                    FcStmt* b = (FcStmt*)decl->members->items[j];
                    if (b->kind == SK_FieldDecl && streq0(((FcFieldDecl*)b)->name, backing) && ((FcFieldDecl*)b)->initializer != NULL) hasValue = true;
                }
                MapAddField(t, out, p->name, target ? DeclaredOrDynamic(t, p->type, 0, e->map) : MayBeUndefined(t, DeclaredOrDynamic(t, p->type, 0, e->map)), true, false, hasValue, MapNames(r, p->name, p->attributes, decl->name));
            }
        }
    }
    if (chain->count == 0) {
        FcList* ic = InterfaceChain(t, s);
        for (i = 0; i < ic->count; i++) {
            FcChainEntry* e = (FcChainEntry*)ic->items[i];
            FcInterfaceDecl* iface = (FcInterfaceDecl*)e->decl;
            for (k = 0; iface->properties != NULL && k < iface->properties->count; k++) {
                FcInterfacePropertySig* sig = (FcInterfacePropertySig*)iface->properties->items[k];
                if (target ? sig->hasSet : sig->hasGet)
                    MapAddField(t, out, sig->name, MayBeUndefined(t, DeclaredOrDynamic(t, sig->type, 0, e->map)), true, false, false, MapNames(r, sig->name, NULL, iface->name));
            }
        }
    }
    return out;
}

/* ---- the types ---- */
/* a type as it is written in a parameter or behind `new` */
static const char* MapTypeText(FcTC* t, const FcST* s) {
    if (s->kind == STK_Array && s->element != NULL && !s->frozen && s->element->nul == NUL_Defined && s->element->kind != STK_Array) return TF(t, "defined %s", stArgTextOf(TC_, s));
    if (s->kind == STK_Array && s->element != NULL && s->frozen && s->element->nul == NUL_Defined && s->element->kind != STK_Array && !fcStartsWith(stArgTextOf(TC_, s), "frozen defined "))
        return TF(t, "frozen defined %s", stArgTextOf(TC_, s) + (fcStartsWith(stArgTextOf(TC_, s), "frozen ") ? 7 : 0));
    return stArgTextOf(TC_, s);
}
/* the declaration of a parameter or a variable of that type: of an array the brackets stand behind the name */
static const char* MapDeclText(FcCtx* c, const char* type, const char* name) {
    size_t n = strlen(type), k = n;
    while (k >= 2 && type[k - 1] == ']' && type[k - 2] == '[') k -= 2;
    return k == n ? fcFmt(c, "defined %s %s", type, name) : fcFmt(c, "%.*s %s%s", (int)k, type, name, type + k);
}
static const FcST* MapUndef(FcTC* t, const FcST* s) {   /* (the type without what is known of `undefined`: what makes two types the same pair) */
    FcST* n;
    if (s->kind == STK_Array) return s;
    n = stCopy(TC_, s); n->nul = NUL_Unknown; n->da = false; n->pin = NULL;
    return n;
}
static bool MapIsList(const FcST* s) { return s->kind == STK_Class && streq0(s->cls, "List") && s->args != NULL && s->args->count == 1; }
static bool MapIsDictionary(const FcST* s) { return s->kind == STK_Class && s->cls != NULL && streq0(s->cls, "Dictionary") && s->args != NULL && s->args->count == 2; }
static bool MapIsPlain(const FcST* s) {
    return s->kind == STK_Int || s->kind == STK_Float || s->kind == STK_Bool || s->kind == STK_Char || s->kind == STK_String || s->kind == STK_Word || s->kind == STK_Enum || s->kind == STK_Lambda;
}
/* a class of the program or of a package, whose fields are mapped one by one */
static FcClassDecl* MapClassDecl(FcTC* t, const FcST* s) {
    FcClassDecl* d = s->kind == STK_Class && s->cls != NULL ? (FcClassDecl*)fcDictGet(t->classes, s->cls) : NULL;
    return d != NULL && d->h.source > 0 && !d->isActor ? d : NULL;
}
static bool MapSourceKnown(FcTC* t, const FcST* s) { return s->kind == STK_Class && s->cls != NULL && (MapClassDecl(t, s) != NULL || IsInterface(t, s->cls)); }

/* does a value of `s` go into `d` as it is (an assignment)? An error of the assignment: *why; a warning is reported here */
static bool MapAssigns(FcMapRun* r, const FcST* s, const FcST* d, const char* where, const char** why) {
    FcTC* t = r->t;
    FcList* outer = t->diagnostics;
    int from = t->reportFrom, i;
    bool fits = true;
    *why = NULL;
    t->diagnostics = fcListNew(TC_);
    t->reportFrom = 0;
    CheckAssignable(t, s, d, r->line, "the field", TC_AssignCode, NULL);
    for (i = 0; i < t->diagnostics->count; i++) {
        FcDiagnostic* x = (FcDiagnostic*)t->diagnostics->items[i];
        if (x->severity == FC_SEV_ERROR || streq0(x->code, TC_AssignCode) || streq0(x->code, TC_TextConversionCode) || streq0(x->code, TC_NumberTextCode)) { fits = false; if (*why == NULL) *why = x->message; }
        else if (t->source >= from) { x->message = TF(t, "'%s': %s: %s", r->what, where, x->message); fcListAdd(TC_, outer, x); }
    }
    t->diagnostics = outer;
    t->reportFrom = from;
    return fits;
}

static FcMapPair* MapPairOf(FcMapRun* r, const FcST* s, const FcST* d, FcWithExpr* with, FcList* toConstructor);
static const char* MapCall(FcMapRun* r, FcMapPair* p, const char* value, const char* more) {
    fcListAdd(r->t->c, r->now->calls, p);
    return TF(r->t, "%s.M%d(%s\x01%d\x02%s)", r->cls->name, p->number, value, p->number, more);
}
/* What gives the value of type `d` from `read` (of type `s`): statements before it go to `pre`. owner: whose it may be ("s": then it is copied - a reference
 * to an object of someone else stays one). NULL: it cannot (reported; `where` names the field) */
static const char* MapValue(FcMapRun* r, FcBuf* pre, const char* read, const FcST* s, const FcST* d, const char* owner, const char* where) {
    FcTC* t = r->t;
    const char* why;
    const char* v;
    FcMapPair* p;
    bool fits;
    if (d->typeParam != NULL || s->typeParam != NULL) {
        MapError(r, TF(t, "%s is of the type parameter '%s' - a mapping needs to know both types", where, d->typeParam ? d->paramName : s->paramName));
        return NULL;
    }
    if (d->nul == NUL_Defined && s->nul != NUL_Defined && !MapIsPlain(d) && d->kind != STK_Array) {
        MapError(r, TF(t, "%s is 'defined', but its source may be undefined - set it in 'with { ... }' or declare the source 'defined'", where));
        return NULL;
    }
    fits = MapAssigns(r, s, d, where, &why);
    if (fits && (MapIsPlain(d) || s->kind == STK_Undefined)) return read;
    if (fits) {
        v = TF(t, "v%d", r->temps++);
        fcBufFmt(pre, "        var %s = %s\n", v, read);
        return TF(t, "((%s is from %s) ? copy %s : %s)", v, owner, v, v);
    }
    if (!((MapIsList(d) || d->kind == STK_Array) && !stIsDynamic(ElementOf(t, s)) && s->kind != STK_String) && !(MapIsDictionary(d) && MapIsDictionary(s))
        && !(MapClassDecl(t, d) != NULL && MapSourceKnown(t, s))) {
        MapError(r, TF(t, "%s is of type '%s', its source of type '%s'%s", where, S_(t, d), S_(t, s),
            stIsDynamic(s) || s->kind == STK_Object ? " - a mapping needs to know the type" : d->nul == NUL_Defined && stEq(MapUndef(t, s), MapUndef(t, d)) ? " - which may be undefined" : ""));
        return NULL;
    }
    if ((p = MapPairOf(r, s, d, NULL, NULL)) == NULL) return NULL;
    if (s->nul == NUL_Defined && s->kind != STK_Array) return MapCall(r, p, read, "");
    v = TF(t, "v%d", r->temps++);
    fcBufFmt(pre, "        var %s = %s\n", v, read);
    return TF(t, "(%s == undefined ? undefined : %s)", v, MapCall(r, p, v, ""));
}

/* ---- the methods ---- */
static const char* MapFieldList(FcTC* t, FcList* fields) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, "");
    for (i = 0; i < fields->count; i++) fcBufFmt(&b, "%s'%s'", i == 0 ? "" : i + 1 == fields->count ? " and " : ", ", ((FcMapField*)fields->items[i])->name);
    return fcBufDone(TC_, &b);
}
static bool MapSameIgnoringCap(const char* a, const char* b) { return a[0] && b[0] && tolower((unsigned char)a[0]) == tolower((unsigned char)b[0]) && streq0(a + 1, b + 1); }
/* the source of the target field `names`; *many: the fields where there is more than one */
static FcMapField* MapSourceOf(FcTC* t, FcList* sources, const FcList* names, FcList** many) {
    FcMapField* found = NULL;
    FcList* all = NULL;
    int i;
    for (i = 0; i < sources->count; i++) {
        FcMapField* s = (FcMapField*)sources->items[i];
        if (!MapNamesMeet(s->names, names)) continue;
        if (found != NULL && all == NULL) { all = fcListNew(TC_); fcListAdd(TC_, all, found); }
        if (all != NULL) fcListAdd(TC_, all, s);
        if (found == NULL) found = s;
    }
    *many = all;
    return found;
}
typedef struct FcMapParam { FcMapField* target; FcMapField* source; FcList* many; FcWithSet* set; } FcMapParam;
/* where the parameters of a constructor get their values: the `with { ... }`, a field of the source; false: one has none */
static bool MapParams(FcTC* t, FcConstructorDecl* ctor, FcList* sources, FcList* targets, FcWithExpr* with, FcMapParam* out, const char** missing) {
    int i, k;
    for (i = 0; i < ctor->params->count; i++) {
        const FcLambdaParam* p = (const FcLambdaParam*)ctor->params->items[i];
        memset(&out[i], 0, sizeof out[i]);
        for (k = 0; k < targets->count; k++) if (MapSameIgnoringCap(((FcMapField*)targets->items[k])->name, p->name)) { out[i].target = (FcMapField*)targets->items[k]; break; }
        for (k = 0; with != NULL && k < with->sets->count; k++) if (MapSameIgnoringCap(((FcWithSet*)with->sets->items[k])->name, p->name)) out[i].set = (FcWithSet*)with->sets->items[k];
        if (out[i].set != NULL) continue;
        if (out[i].target != NULL) out[i].source = MapSourceOf(t, sources, out[i].target->names, &out[i].many);
        if (out[i].source == NULL) {
            FcList* fits = fcListNew(TC_);
            for (k = 0; k < sources->count; k++) {
                FcMapField* s = (FcMapField*)sources->items[k];
                int q;
                for (q = 0; q < s->names->count; q++) if (MapSameIgnoringCap((const char*)s->names->items[q], p->name)) { fcListAdd(TC_, fits, s); break; }
            }
            if (fits->count > 0) out[i].source = (FcMapField*)fits->items[0];
            if (fits->count > 1) out[i].many = fits;
        }
        if (out[i].source == NULL || p->byRef) { *missing = p->name; return false; }
    }
    return true;
}
static void MapObject(FcMapRun* r, FcMapPair* pair, const FcST* s, const FcST* d, FcWithExpr* with, FcList* toConstructor) {
    FcTC* t = r->t;
    FcClassDecl* decl = MapClassDecl(t, d);
    FcDict* map = ((FcChainEntry*)Chain(t, d)->items[0])->map;
    FcList* sources = MapFields(r, s, false);
    FcList* targets = MapFields(r, d, true);
    FcList* without = fcListNew(TC_);
    FcConstructorDecl* ctor = NULL;
    FcMapParam* given = NULL;
    FcBuf pre = {0}, sets = {0}, args = {0}, params = {0}, passes = {0};
    const char* missing = NULL;
    const char* type = MapTypeText(t, MapUndef(t, d));
    bool any = false, empty = false, needs = false;
    int i, k;
    fcBufStr(&pre, ""); fcBufStr(&sets, ""); fcBufStr(&args, ""); fcBufStr(&params, ""); fcBufStr(&passes, "");
    for (i = 0; i < targets->count; i++) if (((FcMapField*)targets->items[i])->isReadonly) needs = true;
    for (i = 0; i < decl->members->count; i++) {
        FcConstructorDecl* x = (FcConstructorDecl*)decl->members->items[i];
        if (x->h.kind != SK_ConstructorDecl) continue;
        any = true;
        if (x->access != ACC_Public) continue;
        if (Fits(x->params, 0)) empty = true;
    }
    if (!any) empty = true;
    for (i = 0; (!empty || needs) && i < decl->members->count; i++) {
        FcConstructorDecl* x = (FcConstructorDecl*)decl->members->items[i];
        FcMapParam* ps;
        if (x->h.kind != SK_ConstructorDecl || x->access != ACC_Public || x->params->count == 0 || (ctor != NULL && ctor->params->count >= x->params->count)) continue;
        ps = (FcMapParam*)fcAlloc(TC_, sizeof *ps * (size_t)x->params->count);
        if (MapParams(t, x, sources, targets, with, ps, &missing)) { ctor = x; given = ps; }
    }
    if (ctor == NULL && !empty) {
        MapError(r, missing ? TF(t, "'%s' has no constructor without parameters, and the parameter '%s' of its constructor has no field or property of '%s' to take its value from", S_(t, d), missing, S_(t, s))
            : TF(t, "'%s' has no public constructor", S_(t, d)));
        return;
    }
    for (i = 0; ctor != NULL && i < ctor->params->count; i++) {
        const FcLambdaParam* p = (const FcLambdaParam*)ctor->params->items[i];
        const FcST* want = DeclaredOrDynamic(t, p->type, p->arrayRanks->count, map);
        const char* value;
        if (given[i].set != NULL) {
            const char* arg = TF(t, "a%d", toConstructor->count);
            fcListAdd(TC_, toConstructor, (void*)given[i].set->name);
            fcBufFmt(&params, ", %s", want->nul == NUL_Defined || want->kind == STK_Array ? MapDeclText(TC_, MapTypeText(t, MapUndef(t, want)), arg) : TF(t, "%s %s", MapTypeText(t, want), arg));
            value = MapIsPlain(want) ? arg : TF(t, "try take %s", arg);
            fcBufFmt(&passes, ", %s", value);
        } else if (given[i].many != NULL) {
            MapError(r, TF(t, "'%s' has more than one source in '%s': %s - take one of the names away or set it in 'with { .%s = ... }'", p->name, S_(t, s),
                MapFieldList(t, given[i].many), given[i].target ? given[i].target->name : p->name));
            continue;
        } else {
            value = MapValue(r, &pre, TF(t, "s.%s", given[i].source->name), given[i].source->type, want, "s", TF(t, "the parameter '%s' of the constructor of '%s'", p->name, S_(t, d)));
            if (value == NULL) continue;
            if (!MapIsPlain(want)) {   /* (made for the constructor: it belongs to this method - and goes along with what it returns) */
                fcBufFmt(&pre, "        var p%d = %s\n", i, value);
                value = TF(t, "p%d", i);
            }
        }
        fcBufFmt(&args, "%s%s", i ? ", " : "", value);
    }
    for (i = 0; i < targets->count; i++) {
        FcMapField* f = (FcMapField*)targets->items[i];
        FcMapField* source;
        FcList* many;
        const char* value;
        bool done = false;
        for (k = 0; ctor != NULL && k < ctor->params->count; k++) if (given[k].target == f) done = true;
        for (k = 0; with != NULL && k < with->sets->count; k++)
            if (streq0(((FcWithSet*)with->sets->items[k])->name, f->name)) {
                if (!done && f->isReadonly) MapError(r, TF(t, "'%s' of '%s' is 'readonly' - only a constructor with a parameter '%s' sets it", f->name, S_(t, d), f->name));
                done = true;
            }
        if (done) continue;
        source = MapSourceOf(t, sources, f->names, &many);
        if (many != NULL) {
            MapError(r, TF(t, "'%s' of '%s' has more than one source in '%s': %s - take one of the names away or set it in 'with { .%s = ... }'", f->name, S_(t, d), S_(t, s), MapFieldList(t, many), f->name));
            continue;
        }
        if (source == NULL) { if (!f->hasValue) fcListAdd(TC_, without, f); continue; }
        if (f->isReadonly) { MapError(r, TF(t, "'%s' of '%s' is 'readonly' - only a constructor with a parameter '%s' sets it", f->name, S_(t, d), f->name)); continue; }
        value = MapValue(r, &sets, TF(t, "s.%s", source->name), source->type, f->type, "s", TF(t, "'%s' of '%s'", f->name, S_(t, d)));
        if (value == NULL) continue;
        fcBufFmt(&sets, decl->isFrozen ? "\x03.%s = %s\x04" : "        d.%s = %s\n", f->name, value);
    }
    if (without->count > 0)
        MapError(r, TF(t, "%s of '%s' %s no value - '%s' has no public field or property of %s. Name the source with '[Map ...]', set %s in 'with { .%s = ... }' or give %s an initial value",
            MapFieldList(t, without), S_(t, d), without->count == 1 ? "gets" : "get", S_(t, s), without->count == 1 ? "that name" : "these names", without->count == 1 ? "it" : "them",
            ((FcMapField*)without->items[0])->name, without->count == 1 ? "it" : "them"));
    pair->params = fcBufDone(TC_, &params);
    pair->passes = fcBufDone(TC_, &passes);
    if (decl->isFrozen) {
        /* (the statements first, then the object as a whole) */
        const char* all = fcBufDone(TC_, &sets);
        FcBuf with2 = {0};
        const char* q;
        bool first = true;
        fcBufStr(&with2, "");
        for (q = all; *q; ) {
            if (*q == '\x03') {
                const char* end = strchr(q, '\x04');
                fcBufFmt(&with2, "%s%.*s", first ? "" : ", ", (int)(end - q - 1), q + 1);
                first = false;
                q = end + 1;
            } else fcBufChar(&pre, *q++);
        }
        pair->body = TF(t, "%s        defined %s d = new %s(%s)%s%s%s\n\x05        return d\n", fcBufDone(TC_, &pre), type, type, fcBufDone(TC_, &args), first ? "" : " with { ", fcBufDone(TC_, &with2), first ? "" : " }");
    } else {
        const char* start = fcBufDone(TC_, &pre);
        pair->body = TF(t, "%s        defined %s d = new %s(%s)\n\x05%s        return d\n", start, type, type, fcBufDone(TC_, &args), fcBufDone(TC_, &sets));
    }
}
static void MapContainer(FcMapRun* r, FcMapPair* pair, const FcST* s, const FcST* d) {
    FcTC* t = r->t;
    FcBuf b = {0};
    const char* type = MapTypeText(t, MapUndef(t, d));
    const char* value;
    fcBufStr(&b, "");
    if (MapIsDictionary(d)) {
        const char* key;
        fcBufFmt(&b, "        defined %s d = new %s()\n\x05        foreach (kv in s) {\n", type, type);
        key = MapValue(r, &b, "kv.Key", (const FcST*)s->args->items[0], (const FcST*)d->args->items[0], "s", TF(t, "a key of '%s'", S_(t, d)));
        value = MapValue(r, &b, "kv.Value", (const FcST*)s->args->items[1], (const FcST*)d->args->items[1], "s", TF(t, "a value of '%s'", S_(t, d)));
        if (key == NULL || value == NULL) return;
        fcBufFmt(&b, "        d.Add(%s, %s)\n        }\n        return d\n", key, value);
    } else {
        const FcST* e = d->kind == STK_Array ? d->element : (const FcST*)d->args->items[0];
        FcST* listed = stCopy(TC_, e);
        const char* list;
        if (d->kind == STK_Array && e->nul == NUL_Defined) listed->da = true;
        list = d->kind == STK_Array ? TF(t, "List<%s>", listed->da && listed->kind != STK_Array && !fcStartsWith(stArgTextOf(TC_, listed), "defined ") ? TF(t, "defined %s", stArgTextOf(TC_, listed)) : stArgTextOf(TC_, listed)) : type;
        fcBufFmt(&b, "        defined %s d = new %s()\n%s        foreach (e in s) {\n", list, list, d->kind == STK_Array ? "" : "\x05");
        value = MapValue(r, &b, "e", ElementOf(t, s), e, "s", TF(t, "an element of '%s'", S_(t, d)));
        if (value == NULL) return;
        fcBufFmt(&b, "        d.Add(%s)\n        }\n", value);
        if (d->kind == STK_Array) fcBufFmt(&b, "        %s = flat!%s d\n\x06        return r\n", MapDeclText(TC_, type, "r"), type);
        else fcBufStr(&b, "        return d\n");
    }
    pair->body = fcBufDone(TC_, &b);
}
/* the method that makes a `d` of an `s`: made when it is asked for first */
static FcMapPair* MapPairOf(FcMapRun* r, const FcST* s, const FcST* d, FcWithExpr* with, FcList* toConstructor) {
    FcTC* t = r->t;
    FcBuf key = {0};
    const char* k;
    FcMapPair* p;
    FcMapPair* outer = r->now;
    int temps = r->temps, i;
    fcBufFmt(&key, "%s>%s", MapTypeText(t, MapUndef(t, s)), MapTypeText(t, MapUndef(t, d)));
    for (i = 0; with != NULL && i < with->sets->count; i++) fcBufFmt(&key, "|%s", ((FcWithSet*)with->sets->items[i])->name);
    k = fcBufDone(TC_, &key);
    if ((p = (FcMapPair*)fcDictGet(r->cls->byKey, k)) != NULL && !p->failed && toConstructor == NULL) return p;
    if (p != NULL && p->building) return p;
    p = (FcMapPair*)fcAlloc(TC_, sizeof *p);
    p->number = r->cls->pairs->count;
    p->line = r->line;
    p->from = MapTypeText(t, MapUndef(t, s));
    p->to = MapTypeText(t, MapUndef(t, d));
    p->params = p->passes = "";
    p->calls = fcListNew(TC_);
    p->building = true;
    fcListAdd(TC_, r->cls->pairs, p);
    fcDictPut(r->cls->byKey, k, p);
    r->now = p; r->temps = 0;
    if (MapClassDecl(t, d) != NULL && MapSourceKnown(t, s)) MapObject(r, p, s, d, with, toConstructor);
    else MapContainer(r, p, s, d);
    r->now = outer; r->temps = temps;
    p->building = false;
    p->failed = p->body == NULL || r->failed;
    return p;
}

/* ---- `map!T x` ---- */
static const FcST* InferMap(FcTC* t, FcUnaryExpr* u, const FcST* operand) {
    FcWithExpr* with = t->mapWith;
    FcMapSite* site;
    FcMapRun r;
    FcMapPair top;
    FcMapPair* p;
    const FcST* target;
    bool defined = operand->nul == NUL_Defined && operand->kind != STK_Array;
    t->mapWith = NULL;
    if (u->copyType) target = DeclaredOrDynamic(t, u->copyType, 0, NULL);
    else if ((FcExpr*)u == t->declaredFor && t->declaredTarget) target = t->declaredTarget;
    else {
        ReportError(t, TC_MapCode, "'map! x' takes its type from the variable, field, parameter or return value it goes to - here there is none: write the type ('map!PersonDto x')", u->h.line);
        return ST_DYNAMIC;
    }
    memset(&r, 0, sizeof r); memset(&top, 0, sizeof top);
    r.t = t; r.line = u->h.line; r.what = TF(t, "map!%s", S_(t, target)); r.now = &top;
    top.calls = fcListNew(TC_);
    if (MapsOf(TC_)->again) return target;   /* (the first run has found no types for it: CompileUnary says so) */
    if (operand->kind == STK_Undefined) { MapError(&r, "the value to map is undefined"); return target; }
    if (operand->typeParam != NULL || target->typeParam != NULL) { MapError(&r, TF(t, "a mapping needs to know both types - '%s' is a type parameter", target->typeParam ? target->paramName : operand->paramName)); return target; }
    if (stIsDynamic(operand) || operand->kind == STK_Object) { if (!operand->silent) MapError(&r, TF(t, "a mapping needs to know the type of the value - it is '%s' (cast it: 'x!Person')", S_(t, operand))); return target; }
    site = (FcMapSite*)fcAlloc(TC_, sizeof *site);
    site->toConstructor = fcListNew(TC_);
    if (stEq(MapUndef(t, operand), MapUndef(t, target)) && !(operand->kind == STK_Array && target->kind == STK_Array && !TypeFits(t, operand, target)) && !MapIsPlain(target)) site->copies = true;   /* (the same type: `copy x`) */
    else {
        if (!((MapIsList(target) || target->kind == STK_Array) && !stIsDynamic(ElementOf(t, operand)) && operand->kind != STK_String) && !(MapIsDictionary(target) && MapIsDictionary(operand))
            && !(MapClassDecl(t, target) != NULL && MapSourceKnown(t, operand))) {
            MapError(&r, TF(t, "a mapping makes an object of a class, a List, a Dictionary or an array - from a value of type '%s' it does not make '%s'", S_(t, operand), S_(t, target)));
            return target;
        }
        r.cls = MapClassOf(t, u->mapKey);
        p = MapPairOf(&r, operand, target, with, with != NULL ? site->toConstructor : NULL);
        if (r.failed) return target;
        site->cls = r.cls; site->pair = p;
    }
    site->defined = defined;
    fcDictPut(MapsOf(TC_)->sites, u->mapKey, site);
    return target->kind == STK_Array ? target : stWithNull(TC_, target, site->defined ? NUL_Defined : NUL_Unknown);
}

/* ---- the second run of the front end ---- */
static bool MapReaches(FcMapPair* from, FcMapPair* to, FcDict* seen) {
    int i;
    for (i = 0; i < from->calls->count; i++) {
        FcMapPair* c = (FcMapPair*)from->calls->items[i];
        if (c == to) return true;
        if (fcSetAdd(seen, c) && MapReaches(c, to, seen)) return true;
    }
    return false;
}
typedef struct FcMapOut { FcCtx* c; FcBuf text; FcList* lines; int line; } FcMapOut;
/* a part of the class: every line of it is the line of the program the method was asked for in */
static void MapPut(FcMapOut* o, const char* text) {
    const char* q;
    for (q = text; *q; q++) if (*q == '\n') fcListAdd(o->c, o->lines, (void*)(intptr_t)o->line);
    fcBufStr(&o->text, text);
}
static bool MapIsArrayText(const char* type) { size_t n = strlen(type); return n > 2 && type[n - 1] == ']' && type[n - 2] == '['; }
static void MapPutBody(FcMapOut* o, const FcMapClass* k, const FcMapPair* p) {
    const char* text = p->body;
    FcBuf b = {0};
    fcBufStr(&b, "");
    for (; *text; text++) {
        if (*text == '\x01') {
            if (((FcMapPair*)k->pairs->items[atoi(text + 1)])->memo) fcBufStr(&b, ", memo");
            text = strchr(text, '\x02');
        } else if (*text == '\x05' || *text == '\x06') { if (p->cyclic) fcBufFmt(&b, "        memo.Put(s, %c)\n", *text == '\x05' ? 'd' : 'r'); }
        else fcBufChar(&b, *text);
    }
    MapPut(o, fcBufDone(o->c, &b));
}
static void MapWrite(FcCtx* c, FcMaps* m, FcMapClass* k) {
    FcMapOut o;
    FcMapSource* out = (FcMapSource*)fcAlloc(c, sizeof *out);
    int i, n;
    memset(&o, 0, sizeof o);
    o.c = c; o.lines = fcListNew(c);
    for (i = 0; i < k->pairs->count; i++) { FcMapPair* p = (FcMapPair*)k->pairs->items[i]; p->cyclic = p->memo = MapReaches(p, p, fcDictNew(c, FC_KEY_PTR)); }
    /* (one with a `with { ... }` is a method of its own: inside, its object is met as one of the types without it) */
    for (i = 0; i < k->pairs->count; i++) {
        FcMapPair* p = (FcMapPair*)k->pairs->items[i];
        for (n = 0; n < k->pairs->count && !p->cyclic; n++) {
            FcMapPair* o = (FcMapPair*)k->pairs->items[n];
            if (o->cyclic && streq0(o->from, p->from) && streq0(o->to, p->to)) p->cyclic = p->memo = true;
        }
    }
    for (i = 0; i < k->pairs->count; i++) {
        FcMapPair* p = (FcMapPair*)k->pairs->items[i];
        for (n = 0; n < k->pairs->count && !p->memo; n++) if (((FcMapPair*)k->pairs->items[n])->cyclic && MapReaches(p, (FcMapPair*)k->pairs->items[n], fcDictNew(c, FC_KEY_PTR))) p->memo = true;
    }
    o.line = k->pairs->count > 0 ? ((FcMapPair*)k->pairs->items[0])->line : 1;
    MapPut(&o, fcFmt(c, "class %s {\n", k->name));
    for (i = 0; i < k->pairs->count; i++) {
        FcMapPair* p = (FcMapPair*)k->pairs->items[i];
        if (p->failed || p->body == NULL) continue;
        o.line = p->line;
        MapPut(&o, fcFmt(c, "    public static %s%s M%d(%s%s%s) {\n", MapIsArrayText(p->to) ? "" : "defined ", p->to, p->number, MapDeclText(c, p->from, "s"), p->memo ? ", defined __MapMemo memo" : "", p->params));
        if (p->cyclic) MapPut(&o, fcFmt(c, "        any known = memo.Get(s)\n        if (known != undefined) { return known!%s }\n", p->to));
        MapPutBody(&o, k, p);
        MapPut(&o, "    }\n");
        /* (what the program calls: with a memo of its own, with a value that may be undefined) */
        if (p->memo) MapPut(&o, fcFmt(c, "    public static %s%s D%d(%s%s) { return %s.M%d(s, new __MapMemo()%s) }\n", MapIsArrayText(p->to) ? "" : "defined ", p->to, p->number, MapDeclText(c, p->from, "s"), p->params, k->name, p->number, p->passes));
        MapPut(&o, fcFmt(c, "    public static %s U%d(%s%s) {\n        if (s == undefined) { return undefined }\n        return %s.%c%d(s%s)\n    }\n", p->to, p->number,
            MapIsArrayText(p->from) ? MapDeclText(c, p->from, "s") : fcFmt(c, "%s s", p->from), p->params,
            k->name, p->memo ? 'D' : 'M', p->number, p->passes));
    }
    MapPut(&o, "}\n");
    out->source = k->source;
    out->text = fcBufDone(c, &o.text);
    out->lines = o.lines;
    fcListAdd(c, m->sources, out);
}
/* before the first run: what the second run starts from again */
static void fcMapBegin(FcCtx* c, FcList* processed, FcList* modules) {
    FcMaps* m = MapsOf(c);
    m->processed = processed; m->modules = modules;
    m->processedCount = processed->count;
    m->moduleCount = modules ? modules->count : 0;
    m->diagCount = c->diags ? c->diags->count : 0;
    m->declaredCount = c->declared ? c->declared->count : 0;
}
/* behind the type check: does the program map, so that the front end runs once more - with the methods that do it? */
static bool fcMapAgain(FcCtx* c) {
    FcMaps* m = MapsOf(c);
    int i;
    if (m->again || fcDictCount(m->sites) == 0) return false;
    m->sources = fcListNew(c);
    for (i = 0; i < m->classes->count; i++) MapWrite(c, m, (FcMapClass*)m->classes->items[i]);
    FC_DICT_EACH(m->sites, e) {
        FcMapSite* s = (FcMapSite*)e->value;
        if (s->pair == NULL) continue;
        s->className = s->cls->name;
        s->method = fcFmt(c, "%c%d", !s->defined ? 'U' : s->pair->memo ? 'D' : 'M', s->pair->number);
    }
    m->again = true;
    m->processed->count = m->processedCount;
    if (m->modules) m->modules->count = m->moduleCount;
    if (c->diags) c->diags->count = m->diagCount;
    if (c->declared) c->declared->count = m->declaredCount;
    if (getenv("FIRE_MAP_TEXT")) for (i = 0; i < m->sources->count; i++) fprintf(stderr, "%s", ((FcMapSource*)m->sources->items[i])->text);
    return true;
}
