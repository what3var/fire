/* native/forge/markupderive.c - the markup schema derived from the code (docs/ROADMAP_FXML.md, phase 3; since phase 8 the only schema there is).
 *
 * The DeclIndex (declindex.c) of the packages windows, ui, ui.docking, ui.code, ui.host, markdown and circuits.ui is read for the annotations
 *
 *   [Markup]               on a class: the class is an element, its public PascalCase fields/properties and `On*` lambdas are attributes and events;
 *                          [Markup "Tag"] renames the tag, [Markup "-"] makes the class a *base only* (its members count, it is no tag: Element, Shape, ...)
 *   [Markup] [Markup "N"]  on a member: exposes it (also in a class without [Markup]) under the name N; a dotted name is an attached property (`Grid.Row`) or a
 *                          setting of the root (`UIRoot.Dark`) or an event of the root `<Window>` (`Window.OnClosing`, a lambda of UI.Root); on a method with one
 *                          parameter: `Name="text"` calls it (`SetRows`)
 *   [Markup "N", "bool"]   on a lambda member that gives back `any`: what the generated handler gives back
 *   [NoMarkup]             on a member: not exposed
 *   [MarkupUnit "ms"]      on a member of type `any` that holds a quantity: its values are numbers, a plain one counts in this unit, one with a unit must be of its
 *                          dimension (`HoverDelay="0.7s"`); an int or a float says its unit in its type
 *   [Content] [Content N]  on a method with one parameter (or a field/property of an element type, or a List of them): how a child is added; at most N children
 *   [MarkupCreate a, b]    on a class: the arguments of the constructor call that creates it
 *   [Names "x", "y"]       on a lambda member: the names of the parameters of the generated handler (a1..aN without it)
 *   [Default v]            on a lambda member with a result: what the generated handler gives back (true for bool, else the default of the type); on a
 *                          property or field: the value it has while the markup does not give it, as markup text (`[Default "Top, Left"]`) - what the
 *                          designer's Properties panel shows for an attribute that is not there (serve's markupAttributes)
 *
 * and builds the structures of markupdefs.c (FmElementDef, FmPropDef, FmEventDef) that Bind (markupbind.c), the generator (fireuigenerator.c) and serve use.
 * What is not a class stays by hand (the "overlay": the parts Item, Suggestion, Column, Menu, MenuSeparator, ContextMenu - fmOverlaySpecs of markupdefs.c - and
 * `Orientation`, the legacy name of the bool `Horizontal`). The sources of the packages are found in FIRE_MARKUP_SOURCES, the repository (`packages/` next to
 * `native/`) or `Source/` next to forge; where they are not, the schema is empty and every markup file is an error (E8090, docs/tools/errors.md).
 * Included after markupdefs.c. */

typedef struct FmdOverlayExtra { const char* tag; const char* const* partTags; const char* const* partOf; } FmdOverlayExtra;
static const char* const fmdPartsItem[] = { "Item", NULL };
static const char* const fmdPartsSuggestion[] = { "Suggestion", NULL };
static const char* const fmdPartsListView[] = { "Column", "Item", NULL };
static const char* const fmdPartsMenuBar[] = { "Menu", NULL };
static const char* const fmdPartsMenu[] = { "MenuItem", "MenuSeparator", NULL };
static const char* const fmdPartOfMenuItem[] = { "Menu", "MenuItem", "ContextMenu", NULL };
/* the overlay rows of the table that are no classes, and what they add to the derived containers (parts of ListBox ... and the MenuItem that stands for Menu/ContextMenu) */
static const char* const fmdOverlayTags[] = { "Item", "Suggestion", "Column", "Menu", "MenuSeparator", "ContextMenu", NULL };
static const FmdOverlayExtra fmdOverlayExtras[] = {
    { "ListBox", fmdPartsItem, NULL }, { "ComboBox", fmdPartsItem, NULL }, { "ListView", fmdPartsListView, NULL }, { "RadioButtons", fmdPartsItem, NULL },
    { "Stepper", fmdPartsItem, NULL }, { "AutoSuggestBox", fmdPartsSuggestion, NULL }, { "MenuBar", fmdPartsMenuBar, NULL },
    { "MenuItem", fmdPartsMenu, fmdPartOfMenuItem },
};
/* `Orientation` is the legacy spelling of the bool `Horizontal` (the value kind PK_Orientation): the tags that have a bool member `Horizontal` get the row */
static const FmPropDef fmdOrientation = { "Orientation", PK_Orientation, "Horizontal", NULL, NULL, NULL, NULL, NULL };
static const char* const fmdOrientationTags[] = { "Stack", "StackPanel", "SplitPanel", NULL };

typedef struct FmdState {
    FcCtx* c;               /* malloc'd, lives for the process */
    FdxIndex* index;
    FmSchema schema;
    FcList* roots;          /* FmPropDef* of UIRoot.* */
    FcList* problems;       /* const char* */
    FcDict packageOf;       /* class name -> package */
    FcList* units;          /* FcCustomUnit*: the units the sources declare, and those of the packages with units (fmdUnitPackages) */
} FmdState;
static FmdState* fmdState;
/* the classes of the sources of a project (markupbind.c hands them in): packageOf holds this mark for them */
static const char fmdProjectMarkText[] = "(project)";
#define FMD_PROJECT_MARK ((const char*)fmdProjectMarkText)
typedef struct FmdSource { const char* path; const uint16_t* text; int len; } FmdSource;

static const char* fmdSourceRoot(FcCtx* c);
/* the names of the packages the schema is derived from (fmdPackages) as the message of E8090 lists them */
static const char* fmdMissingMessage(FcCtx* c);
static bool fmdSourcesMissing;   /* the sources of the packages were not found (the schema is empty) */

/* ---- reading the annotations ---- */
static const FdxAttr* fmdAttr(const FcList* attrs, const char* name) {
    int i;
    if (!attrs) return NULL;
    for (i = 0; i < attrs->count; i++) if (strcmp(((const FdxAttr*)attrs->items[i])->name, name) == 0) return (const FdxAttr*)attrs->items[i];
    return NULL;
}
/* the text of argument i of an attribute: a string literal without its quotes (else the text as it is) */
static const char* fmdArg(FcCtx* c, const FdxAttr* a, int i) {
    const char* t;
    size_t n;
    if (!a || !a->args || i >= a->args->count) return NULL;
    t = (const char*)a->args->items[i];
    n = strlen(t);
    if (n >= 2 && t[0] == '"' && t[n - 1] == '"') return fcStrN(c, t + 1, n - 2);
    return t;
}
/* [Markup "Name"] with a name: the name of the member; NULL when there is none */
static const char* fmdMarkupName(FcCtx* c, const FcList* attrs) {
    const FdxAttr* a = fmdAttr(attrs, "Markup");
    return a ? fmdArg(c, a, 0) : NULL;
}
static bool fmdUpper(const char* n) { return n && n[0] >= 'A' && n[0] <= 'Z'; }
static bool fmdIsPlainNumber(const char* t) { return t && (isdigit((unsigned char)t[0]) || ((t[0] == '-' || t[0] == '+') && isdigit((unsigned char)t[1]))); }

/* ---- types ---- */
/* is class `k` the class named `base` or derived from it (`any`: everything) */
static bool fmdIsA(FmdState* st, const FdxClass* k, const char* base) {
    FcList* chain;
    int i;
    if (strcmp(base, "any") == 0) return true;
    if (!k) return false;
    if (strcmp(k->name, base) == 0) return true;
    chain = fdxChain(st->index, k, NULL);
    for (i = 0; i < chain->count; i++) if (strcmp(((const FdxClass*)chain->items[i])->name, base) == 0) return true;
    return false;
}
/* the distance of `k` from `base` (0: the same class; -1: not derived) */
static int fmdDistance(FmdState* st, const FdxClass* k, const char* base) {
    FcList* chain;
    int i;
    if (!k) return -1;
    if (strcmp(k->name, base) == 0) return 0;
    chain = fdxChain(st->index, k, NULL);
    for (i = 0; i < chain->count; i++) if (strcmp(((const FdxClass*)chain->items[i])->name, base) == 0) return i + 1;
    return strcmp(base, "any") == 0 ? 1000 : -1;
}

/* `generic List` (a List with whatever type arguments - the list a control shows, `ItemsSource`): for the markup a list of `any`, as `List<any>` */
static const char* fmdListType(const char* q) { return q && (!strcmp(q, "generic List") || !strcmp(q, "genericList")) ? "List<any>" : q; }

/* `int[32]` and `float[32]` without the width: a whole number, a number (whether the literal fits is the matter of the code) */
static const char* fmdWithoutWidth(FcCtx* c, const char* type) {
    size_t head = type == NULL ? 0 : !strncmp(type, "int[", 4) ? 3 : !strncmp(type, "float[", 6) ? 5 : 0;
    const char* end = head && type[head + 1] >= '0' && type[head + 1] <= '9' ? strchr(type + head, ']') : NULL;
    return end != NULL && end[1] == 0 ? fcStrN(c, type, head) : type;
}
/* `float:m` (the type of a parameter as the index keeps it) without its unit */
static const char* fmdWithoutUnit(FcCtx* c, const char* type) {
    const char* colon = strchr(type, ':');
    return colon && !strpbrk(type, "<[ ") ? fcStrN(c, type, (size_t)(colon - type)) : type;
}

/* the value kind of a member of that type (docs/ROADMAP_FXML.md 2.7). `enumClass` is set for an enum. */
static FmPropKind fmdKindOf(FmdState* st, const FdxClass* owner, const FdxMember* m, const FdxClass** enumClass) {
    const char* q;
    const FdxClass* k;
    *enumClass = NULL;
    if (m->lambda) return PK_Code;
    if (m->kind == FDX_METHOD) {
        const FdxParam* p = m->params && m->params->count > 0 ? (const FdxParam*)m->params->items[0] : NULL;
        FdxMember tmp = *m;
        if (!p || !p->type) return PK_Text;
        tmp.kind = FDX_FIELD; tmp.type = fmdWithoutUnit(st->c, p->type); tmp.isDefined = false; tmp.lambda = NULL; tmp.isArray = false;
        return fmdKindOf(st, owner, &tmp, enumClass);
    }
    if (!m->type) return PK_Text;
    if (m->isArray) return PK_Collection;
    q = fmdWithoutWidth(st->c, fmdListType(fdxQualified(st->index, owner, m->type)));
    if (!strcmp(q, "bool")) return PK_Bool;
    if (!strcmp(q, "int") || !strcmp(q, "long") || !strcmp(q, "byte") || !strcmp(q, "word") || !strcmp(q, "char") || !strcmp(q, "short")) return PK_Int;
    if (!strcmp(q, "float") || !strcmp(q, "double")) return PK_Number;
    if (!strcmp(q, "string")) return PK_Text;
    if (!strcmp(q, "Brush") || !strcmp(q, "UI.Brush")) return PK_Color;
    if (!strcmp(q, "Pen") || !strcmp(q, "UI.Pen")) return PK_Pen;
    if (!strcmp(q, "UI.Thickness")) return PK_Thickness;
    if (!strcmp(q, "UI.Geometry")) return PK_Geometry;
    if (!strcmp(q, "Framebuffer")) return PK_Image;
    if (!strcmp(q, "UI.Style")) return PK_StyleRef;
    if (!strcmp(q, "UI.ControlTemplate")) return PK_TemplateRef;
    if (!strcmp(q, "UI.DataTemplate")) return PK_DataTemplateRef;
    if (!strcmp(q, "UI.CollectionView")) return PK_ViewRef;
    if (!strcmp(q, "List") || !strncmp(q, "List<", 5)) return PK_Collection;
    if (!strcmp(q, "any")) return PK_Any;
    k = fdxClassGet(st->index, q);
    if (k && k->kind == FDX_ENUM) { *enumClass = k; return PK_Enum; }
    return PK_Code;
}

/* ---- members of a class chain ---- */
typedef struct FmdMember { const FdxClass* owner; const FdxMember* m; const char* name; const char* field; } FmdMember;

static bool fmdClassIsMarkup(const FdxClass* k) { return fmdAttr(k->attrs, "Markup") != NULL; }
/* the name a member goes by in the markup (NULL: not exposed) */
static const char* fmdExposedName(FmdState* st, const FdxClass* owner, const FdxMember* m) {
    FcCtx* c = st->c;
    const FdxAttr* a = fmdAttr(m->attrs, "Markup");
    if (m->access != FDX_PUBLIC || m->isStatic || m->kind == FDX_CONSTRUCTOR) return NULL;
    if (fmdAttr(m->attrs, "NoMarkup")) return NULL;
    if (a) { const char* n = fmdArg(c, a, 0); return n ? n : m->name; }
    if (m->kind == FDX_METHOD) return NULL;
    if (!fmdClassIsMarkup(owner)) return NULL;
    if (!fmdUpper(m->name)) return NULL;
    return m->name;
}

/* ---- content slots ---- */
typedef struct FmdSlot { const FdxClass* owner; const FdxMember* m; const char* type; const char* call; int max; bool element; } FmdSlot;

static const char* fmdSlotType(FmdState* st, const FdxClass* owner, const FdxMember* m, const char** call) {
    FcCtx* c = st->c;
    if (m->kind == FDX_METHOD) {
        const FdxParam* p;
        int required = 0, i;
        if (!m->params || m->params->count < 1) return NULL;
        for (i = 0; i < m->params->count; i++) if (!((const FdxParam*)m->params->items[i])->def) required++;
        if (required > 1) return NULL;
        p = (const FdxParam*)m->params->items[0];
        *call = fcFmt(c, "{p}.%s({e})", m->name);
        return p->type ? fdxQualified(st->index, owner, p->type) : "any";
    }
    if ((m->kind == FDX_FIELD || m->kind == FDX_PROPERTY) && m->type) {
        const char* q = fmdListType(fdxQualified(st->index, owner, m->type));
        if (!strncmp(q, "List<", 5) && q[strlen(q) - 1] == '>') { *call = fcFmt(c, "{p}.%s.Add({e})", m->name); return fcStrN(c, q + 5, strlen(q) - 6); }
        *call = fcFmt(c, "{p}.%s = {e}", m->name);
        return q;
    }
    return NULL;
}
/* the content slots of a class: its own, then the base classes' (a slot of the same parameter type further down is hidden by the nearer one) */
static FcList* fmdSlots(FmdState* st, const FdxClass* k) {
    FcList* chain = fdxChain(st->index, k, NULL);
    FcList* slots = fcListNew(st->c);
    int ci, i, j;
    for (ci = -1; ci < chain->count; ci++) {
        const FdxClass* cls = ci < 0 ? k : (const FdxClass*)chain->items[ci];
        for (i = 0; i < cls->members->count; i++) {
            const FdxMember* m = (const FdxMember*)cls->members->items[i];
            const FdxAttr* a = fmdAttr(m->attrs, "Content");
            FmdSlot* s;
            const char* call = NULL;
            const char* type;
            bool hidden = false;
            int max = 0;
            if (!a || m->access != FDX_PUBLIC) continue;
            type = fmdSlotType(st, cls, m, &call);
            if (!type) { fcListAdd(st->c, st->problems, (void*)fcFmt(st->c, "%s.%s: [Content] needs a method with one parameter, or a member of an element type or a List of them", cls->name, m->name)); continue; }
            /* [Content], [Content N] (at most N children), [Content "Type"] (the type the slot takes where the parameter says another: UI.Element for a part),
             * [Content "Type", N] */
            max = 0;
            for (j = 0; a->args && j < a->args->count; j++) {
                const char* t = (const char*)a->args->items[j];
                if (fmdIsPlainNumber(t)) max = atoi(t);
                else type = fmdArg(st->c, a, j);
            }
            for (j = 0; j < slots->count; j++) if (!strcmp(((const FmdSlot*)slots->items[j])->type, type)) hidden = true;
            if (hidden) continue;
            s = (FmdSlot*)fcAlloc(st->c, sizeof *s);
            s->owner = cls; s->m = m; s->type = type; s->call = call; s->max = max;
            s->element = !strcmp(type, "UI.Element");
            fcListAdd(st->c, slots, s);
        }
    }
    return slots;
}

/* ---- the definition of a class ---- */
static const char* fmdDefaultOf(FcCtx* c, const char* type) {
    if (!type) return "undefined";
    if (!strcmp(type, "string")) return "\"\"";
    if (!strncmp(type, "int:", 4) || !strncmp(type, "float:", 6)) {   /* (`float:m lambda<...>`: a zero in its unit; `:any` takes one without) */
        const char* unit = strchr(type, ':') + 1;
        if (!strncmp(unit, "any", 3) && (unit[3] == 0 || unit[3] == ' ')) unit += unit[3] ? 4 : 3;
        return fcFmt(c, "%s%s", type[0] == 'i' ? "0" : "0.0", unit);
    }
    if (!strcmp(type, "bool")) return "false";
    if (!strcmp(type, "int") || !strcmp(type, "long") || !strcmp(type, "byte") || !strcmp(type, "word") || !strcmp(type, "char")) return "0";
    if (!strcmp(type, "float") || !strcmp(type, "double")) return "0.0";
    return "undefined";
}
static const char* fmdCreateText(FmdState* st, const FdxClass* k) {
    FcCtx* c = st->c;
    const FdxAttr* mc = fmdAttr(k->attrs, "MarkupCreate");
    FcBuf b = {0};
    int i, n = 0;
    fcBufFmt(&b, "new %s(", k->name);
    if (mc) {
        for (i = 0; mc->args && i < mc->args->count; i++) { if (i) fcBufStr(&b, ", "); fcBufStr(&b, (const char*)mc->args->items[i]); }
    } else {
        const FdxMember* best = NULL;
        int bestRequired = 1 << 20;
        for (i = 0; i < k->members->count; i++) {
            const FdxMember* m = (const FdxMember*)k->members->items[i];
            int r = 0, j;
            if (m->kind != FDX_CONSTRUCTOR || m->access != FDX_PUBLIC) continue;
            for (j = 0; m->params && j < m->params->count; j++) if (!((const FdxParam*)m->params->items[j])->def) r++;
            if (r < bestRequired) { best = m; bestRequired = r; }
        }
        if (best)
            for (i = 0; best->params && i < best->params->count; i++) {
                const FdxParam* p = (const FdxParam*)best->params->items[i];
                if (p->def) continue;
                if (n++) fcBufStr(&b, ", ");
                fcBufStr(&b, fmdDefaultOf(c, p->type ? fdxQualified(st->index, k, p->type) : NULL));
            }
    }
    fcBufStr(&b, ")");
    return fcBufDone(c, &b);
}
/* the literal a method StyleKey() returns (the index skips bodies: the lines of the method are read) */
static const char* fmdStyleKey(FmdState* st, const FdxClass* k) {
    int i;
    for (i = 0; i < k->members->count; i++) {
        const FdxMember* m = (const FdxMember*)k->members->items[i];
        FcU16 text = {0};
        const char* path;
        FcBuf line = {0};
        int ln = 1, at, found = 0;
        const char* r = NULL;
        if (m->kind != FDX_METHOD || strcmp(m->name, "StyleKey") != 0 || !m->isOverride) continue;
        path = k->file ? k->file->path : NULL;
        if (!path || !fcReadText(path, &text)) return NULL;
        fcBufStr(&line, "");
        for (at = 0; at < text.len && ln <= m->line + 3; at++) {
            uint16_t ch = text.p[at];
            if (ch == '\n') {
                if (ln >= m->line && !found && line.len > 0) {
                    const char* p = strstr(line.p, "return \"");
                    if (p) {
                        const char* e = strchr(p + 8, '"');
                        if (e) { r = fcStrN(st->c, p + 8, (size_t)(e - (p + 8))); found = 1; }
                    }
                }
                ln++; line.len = 0; line.p[0] = 0;
            } else if (ch < 0x80) fcBufChar(&line, (char)ch);
        }
        fcBufFree(&line);
        fcU16Free(&text);
        return r;
    }
    return NULL;
}

static const char* const* fmdStrArray(FmdState* st, FcList* l) {
    const char** a = (const char**)fcAlloc(st->c, sizeof(char*) * (size_t)(l->count + 1));
    int i;
    for (i = 0; i < l->count; i++) a[i] = (const char*)l->items[i];
    a[l->count] = NULL;
    return a;
}

/* the converter of a class: `public static T Parse(string)` (throws) or `public static T TryParse(string)` (undefined for a text that is no value); both are found by their
 * shape, no annotation (docs/ROADMAP_FXML.md decision 2). The result: 1 a Parse, 2 a TryParse (both: 3), 0 none; the binding mode decides which one the generator calls
 * (docs/ui/markup.md "Converters"). */
static int fmdParseMethods(const FdxClass* k) {
    int found = 0;
    int i;
    if (!k || k->kind != FDX_CLASS) return 0;
    for (i = 0; i < k->members->count; i++) {
        const FdxMember* m = (const FdxMember*)k->members->items[i];
        const FdxParam* p;
        if (m->kind != FDX_METHOD || !m->isStatic || m->access != FDX_PUBLIC) continue;
        if (strcmp(m->name, "Parse") != 0 && strcmp(m->name, "TryParse") != 0) continue;
        if (!m->params || m->params->count < 1) continue;
        p = (const FdxParam*)m->params->items[0];
        if (!p->type || strcmp(p->type, "string") != 0) continue;
        if (m->params->count > 1 && !((const FdxParam*)m->params->items[1])->def) continue;
        found |= strcmp(m->name, "Parse") == 0 ? 1 : 2;
    }
    return found;
}
/* the declared type of a member as text (a setter method: the type of its parameter) */
static const char* fmdMemberTypeText(const FdxMember* m) {
    if (m->kind == FDX_METHOD) {
        const FdxParam* p = m->params && m->params->count > 0 ? (const FdxParam*)m->params->items[0] : NULL;
        return p ? p->type : NULL;
    }
    return m->type;
}

static FmPropDef* fmdMakeProp(FmdState* st, const FdxClass* owner, const FdxMember* m, const char* name) {
    FcCtx* c = st->c;
    FmPropDef* p = (FmPropDef*)fcAlloc(c, sizeof *p);
    const FdxClass* en = NULL;
    p->name = name;
    p->kind = fmdKindOf(st, owner, m, &en);
    p->shown = fmdArg(c, fmdAttr(m->attrs, "Default"), 0);
    if (!m->lambda && fmdMemberTypeText(m)) p->valueType = fcFmt(c, "%s%s", fdxQualified(st->index, owner, fmdMemberTypeText(m)), m->isArray ? "[]" : "");
    if (m->kind == FDX_METHOD) p->method = m->name;
    else if (strcmp(name, m->name) != 0) p->field = m->name;
    {
        /* the type of a member that holds an object: what a property element may give it; a list: what it takes; a class with Parse: the converter */
        const char* tt = m->lambda || m->isArray ? NULL : fmdMemberTypeText(m);
        if (tt && (p->kind == PK_Code || p->kind == PK_Collection || p->kind == PK_Any || p->kind == PK_Color || p->kind == PK_Pen)) {
            const char* q = fdxQualified(st->index, owner, tt);
            p->typeName = q;
            if (!strncmp(q, "List<", 5) && q[strlen(q) - 1] == '>') p->itemType = fcStrN(c, q + 5, strlen(q) - 6);
            if (p->kind == PK_Code) {
                const FdxClass* k = fdxClassGet(st->index, q);
                int parse = fmdParseMethods(k);
                if (parse) { p->kind = PK_Parse; p->hasParse = (parse & 1) != 0; p->hasTryParse = (parse & 2) != 0; p->parse = p->hasParse ? "Parse" : "TryParse"; }
            }
        }
        p->context = !strcmp(owner->name, "UI.Element") && !strcmp(name, "DataContext");
        if (p->context) p->kind = PK_Collection;   /* (an object to bind to: a plain value is none) */
    }
    if (p->kind == PK_Int || p->kind == PK_Number) {
        const char* tt = m->kind == FDX_METHOD ? fmdMemberTypeText(m) : NULL;
        p->unit = m->kind == FDX_METHOD ? (tt && strchr(tt, ':') ? strchr(tt, ':') + 1 : NULL) : m->unit;
    }
    if (fmdAttr(m->attrs, "MarkupUnit")) {
        const char* unit = fmdArg(c, fmdAttr(m->attrs, "MarkupUnit"), 0);
        if (p->kind == PK_Any && unit) p->unit = unit;
        else fcListAdd(c, st->problems, (void*)fcFmt(c, "%s.%s: [MarkupUnit \"ms\"] is for a member of type any (an int or a float says its unit in its type)", owner->name, m->name));
    }
    if (en) {
        FcList* ch = fcListNew(c);
        FcList* al = fcListNew(c);
        int i;
        for (i = 0; i < en->values->count; i++) {
            const FdxEnumValue* v = (const FdxEnumValue*)en->values->items[i];
            if (v->aliasOf) { fcListAdd(c, al, (void*)v->name); fcListAdd(c, al, (void*)v->aliasOf); }
            else fcListAdd(c, ch, (void*)v->name);
            if (!v->aliasOf && v->value == 0 && !p->flagNone) p->flagNone = v->name;
        }
        p->enumType = en->name;
        p->flags = en->isFlag;
        p->choices = fmdStrArray(st, ch);
        p->aliases = fmdStrArray(st, al);
    }
    return p;
}

/* the defined name of a lambda member as an event: `On...` with a capital after it */
static bool fmdIsEvent(const FdxMember* m) { return m->lambda && m->name[0] == 'O' && m->name[1] == 'n' && fmdUpper(m->name + 2); }

static FmEventDef* fmdMakeEvent(FmdState* st, const FdxClass* owner, const FdxMember* m, const char* name) {
    FcCtx* c = st->c;
    FmEventDef* e = (FmEventDef*)fcAlloc(c, sizeof *e);
    const FdxAttr* names = fmdAttr(m->attrs, "Names");
    const char* gives = fmdArg(c, fmdAttr(m->attrs, "Markup"), 1);
    const FdxAttr* def = fmdAttr(m->attrs, "Default");
    int n = m->lambda->args ? m->lambda->args->count : 0, i;
    e->name = name;
    if (strcmp(name, m->name) != 0) e->field = m->name;
    if (n > 0) {
        FcList* an = fcListNew(c);
        FcList* at = fcListNew(c);
        for (i = 0; i < n; i++) {
            const char* nm = names ? fmdArg(c, names, i) : NULL;
            fcListAdd(c, an, (void*)(nm ? nm : fcFmt(c, "a%d", i + 1)));
            fcListAdd(c, at, (void*)fdxQualified(st->index, owner, (const char*)m->lambda->args->items[i]));
        }
        e->args = fmdStrArray(st, an);
        e->argTypes = fmdStrArray(st, at);
    }
    /* (`undefined lambda OnClick`: an event that gives nothing - since the return type of a lambda type is required, DECISIONS 21.12.2026 (6)) */
    if (m->lambda->ret && strcmp(m->lambda->ret, "undefined") != 0) {
        const char* ret = gives ? gives : fdxQualified(st->index, owner, m->lambda->ret);
        e->ret = ret;
        e->retDefault = def ? fmdArg(c, def, 0) : !strcmp(ret, "bool") ? "true" : fmdDefaultOf(c, ret);
    }
    return e;
}

static const char* fmdPackageOf(FmdState* st, const FdxClass* k) {
    void* p = fcDictGet(&st->packageOf, k->name);
    return p ? (const char*)p : NULL;
}

/* the definition of the class k: properties, events and content of its chain (the base classes first) */
static FmElementDef* fmdBuildElement(FmdState* st, const FdxClass* k, const char* tag, FcList* slotsOut) {
    FcCtx* c = st->c;
    FmElementDef* d = (FmElementDef*)fcAlloc(c, sizeof *d);
    FcList* chain = fdxChain(st->index, k, NULL);
    FcList* slots;
    int ci, i, j;
    const char* package = fmdPackageOf(st, k);
    const char* key;
    d->tag = tag;
    d->cls = k->name;
    d->custom = package == FMD_PROJECT_MARK;
    d->package = package && !d->custom && strcmp(package, "ui") != 0 ? package : NULL;
    d->file = k->file ? k->file->path : NULL;
    d->topLevelCode = k->file && k->file->topLevelCode;
    for (ci = 0; ci <= chain->count; ci++) {   /* (the class, then its bases: [RuntimeOnly] of the class itself; [DesignAllow] of any of them) */
        const FdxClass* kc = ci == 0 ? k : (const FdxClass*)chain->items[ci - 1];
        for (i = 0; i < kc->attrs->count; i++) {
            const FdxAttr* at = (const FdxAttr*)kc->attrs->items[i];
            if (ci == 0 && !strcmp(at->name, "RuntimeOnly")) d->runtimeOnly = true;
            if (!strcmp(at->name, "DesignAllow"))
                for (j = 0; at->args && j < at->args->count; j++) {
                    const char* a = (const char*)at->args->items[j];
                    size_t n = strlen(a);
                    if (n >= 2 && a[0] == '"' && a[n - 1] == '"') a = fcStrN(c, a + 1, n - 2);
                    if (!d->allow) d->allow = a;
                    else if (!strstr(fcFmt(c, ",%s,", d->allow), fcFmt(c, ",%s,", a))) d->allow = fcFmt(c, "%s,%s", d->allow, a);
                }
        }
    }
    d->properties = fcListNew(c);
    d->events = fcListNew(c);
    d->create = fmdCreateText(st, k);
    key = fmdStyleKey(st, k);
    /* the key of a style for this element is the key of its class in the chain of UI.Element.StyleKeys: the simple name of a class of ui (it is the literal of its own `StyleKey()`
     * where it has one: `ToolTipPopup` is "ToolTip", `DocumentArea` is the tag Documents), the qualified name of a class of the project (the tag) unless it overrides `StyleKey()`.
     * Its bases have their own keys: a style for `Stack` is no style for a `StackPanel` any more, a style for `StackPanel` applies to both */
    if (!key && !d->custom) key = k->simple;
    if (key && strcmp(key, tag) != 0) d->styleKey = key;
    for (ci = chain->count; ci >= 0; ci--) {
        const FdxClass* cls = ci == 0 ? k : (const FdxClass*)chain->items[ci - 1];
        for (i = 0; i < cls->members->count; i++) {
            const FdxMember* m = (const FdxMember*)cls->members->items[i];
            const char* name = fmdExposedName(st, cls, m);
            if (!name) continue;
            if (!strncmp(name, "UIRoot.", 7)) continue;
            if (fmdIsEvent(m)) {
                FmEventDef* e = fmdMakeEvent(st, cls, m, name);
                for (j = 0; j < d->events->count; j++) if (!strcmp(((const FmEventDef*)d->events->items[j])->name, name)) break;
                if (j < d->events->count) d->events->items[j] = e; else fcListAdd(c, d->events, e);
                continue;
            }
            {
                FmPropDef* p = fmdMakeProp(st, cls, m, name);
                for (j = 0; j < d->properties->count; j++) if (!strcmp(((const FmPropDef*)d->properties->items[j])->name, name)) break;
                if (j < d->properties->count) d->properties->items[j] = p; else fcListAdd(c, d->properties, p);
            }
        }
    }
    for (i = 0; fmdOrientationTags[i]; i++)
        if (!strcmp(fmdOrientationTags[i], tag)) fcListAdd(c, d->properties, (void*)&fmdOrientation);
    slots = fmdSlots(st, k);
    d->addCall = "{p}.Add({e})";
    d->children = CM_None;
    for (i = 0; i < slots->count; i++) {
        const FmdSlot* s = (const FmdSlot*)slots->items[i];
        if (!s->element) continue;
        d->addCall = s->call;
        d->children = s->max == 1 ? CM_Single : CM_Elements;
        if (s->max > 1) d->maxChildren = s->max;
        break;
    }
    /* the text between the tags: `Text` of the element, else the [Content] member that takes a string (`<Button>OK</Button>`, `<local:Note>text</local:Note>`) */
    for (i = 0; i < slots->count && !d->textProp; i++) {
        const FmdSlot* s = (const FmdSlot*)slots->items[i];
        const char* name;
        if (strcmp(s->type, "string") != 0) continue;
        name = fmdExposedName(st, s->owner, s->m);
        d->textProp = fmdMakeProp(st, s->owner, s->m, name ? name : s->m->name);
    }
    if (slotsOut) for (i = 0; i < slots->count; i++) fcListAdd(c, slotsOut, slots->items[i]);
    return d;
}

/* ---- the whole schema ---- */
static void fmdMarkNew(FmdState* st, size_t before, const char* package) {
    size_t i;
    for (i = before; i < (size_t)st->index->order->count; i++) fcDictPut(&st->packageOf, ((const FdxClass*)st->index->order->items[i])->name, (void*)package);
}
static void fmdAddFile(FmdState* st, FdxCache* ca, const char* path, const char* package) {
    size_t before = (size_t)st->index->order->count;
    if (!fdxIndexAddPath(st->index, ca, path, NULL)) { fcListAdd(st->c, st->problems, (void*)fcFmt(st->c, "cannot read %s", path)); return; }
    fmdMarkNew(st, before, package);
}
/* a source of the project (its text is given: the one of the editor or of the disk) */
static void fmdAddText(FmdState* st, FdxCache* ca, const FmdSource* src) {
    size_t before = (size_t)st->index->order->count;
    fdxIndexAdd(st->index, fdxScanFile(ca, src->path, src->text, src->len, NULL));
    fmdMarkNew(st, before, FMD_PROJECT_MARK);
}
static const char* const fmdPackages[] = { "windows", "ui", "ui.docking", "ui.code", "ui.host", "markdown", "circuits.ui", NULL };

/* the folder `dir` has the packages the schema is derived from (it holds `ui/00_core.fire`) */
static bool fmdHasPackages(FcCtx* c, const char* dir) {
    return dir && *dir && nbDirExists(nbCombine(c, dir, "ui")) && nbFileExists(nbCombine(c, nbCombine(c, dir, "ui"), "00_core.fire"));
}
/* where the sources of the packages are: FIRE_MARKUP_SOURCES (when it is set it is the only place), else the repository (native/../packages), a distribution
 * (Source/ next to forge), `packages` of the working folder; NULL: nowhere */
static const char* fmdSourceRoot(FcCtx* c) {
    const char* e = getenv("FIRE_MARKUP_SOURCES");
    const char* candidates[3];
    int i;
    if (e && *e) return fmdHasPackages(c, e) ? e : NULL;
    candidates[0] = nbCombine(c, nbCombine(c, nbNativeRoot, ".."), "packages");
    candidates[1] = nbBaseDirectory ? nbCombine(c, nbBaseDirectory, "Source") : NULL;
    candidates[2] = "packages";
    for (i = 0; i < 3; i++) if (fmdHasPackages(c, candidates[i])) return candidates[i];
    return NULL;
}
/* the text of E8090: which packages, where they are looked for */
static const char* fmdMissingMessage(FcCtx* c) {
    FcBuf b = {0};
    const char* e = getenv("FIRE_MARKUP_SOURCES");
    int i;
    fcBufStr(&b, "The sources of the packages ");
    for (i = 0; fmdPackages[i]; i++) { if (i) fcBufStr(&b, ", "); fcBufStr(&b, fmdPackages[i]); }
    if (e && *e) fcBufFmt(&b, " were not found in FIRE_MARKUP_SOURCES ('%s'): the folder must have ui/00_core.fire and the other packages as folders; fix it or unset it to look in Source/ next to forge.", e);
    else fcBufStr(&b, " were not found: put them in Source/ next to forge, or set FIRE_MARKUP_SOURCES to the folder that has them (the packages/ of the repository).");
    return fcBufDone(c, &b);
}

/* the files of packages that declare units: a value in one of them (`Voltage="300mV"`) is checked against the member as the compiler checks it */
static const char* const fmdUnitFiles[] = { "units.electrical/units.electrical.fire", "circuits/Common/Units.fire", NULL };

/* the units of the index as the compiler knows them (parser.c makes them from the parsed declarations; here only the dimensions count, a factor is not computed) */
static void fmdReadUnits(FmdState* st, FdxCache* ca, const char* root) {
    FcCtx* c = st->c;
    FcList* decls = fcListNew(c);
    int i, k, pass;
    st->units = fcListNew(c);
    for (i = st->index->files->count - 1; i >= 0; i--) {   /* (those of the project first) */
        const FdxFile* f = (const FdxFile*)st->index->files->items[i];
        for (k = 0; k < f->units->count; k++) fcListAdd(c, decls, f->units->items[k]);
    }
    for (i = 0; root && fmdUnitFiles[i]; i++) {
        const char* path = nbCombine(c, root, fmdUnitFiles[i]);
        FcU16 text = {0};
        if (!nbFileExists(path) || !fcReadText(path, &text)) continue;
        {
            const FdxFile* f = fdxScanFile(ca, path, text.p, text.len, NULL);
            for (k = 0; k < f->units->count; k++) fcListAdd(c, decls, f->units->items[k]);
        }
        fcU16Free(&text);
    }
    for (i = 0; i < decls->count; i++) {
        const FdxUnitDecl* d = (const FdxUnitDecl*)decls->items[i];
        FcCustomUnit* u;
        for (k = 0; k < st->units->count; k++) if (!strcmp(((const FcCustomUnit*)st->units->items[k])->symbol, d->symbol)) break;
        if (k < st->units->count) { decls->items[i] = NULL; continue; }
        u = (FcCustomUnit*)fcAlloc(c, sizeof *u);
        u->name = fcStr(c, d->name);
        u->symbol = fcStr(c, d->symbol);
        u->prefixed = d->prefixed;
        fcUnitSetUnitless(&u->unit);
        fcUnitAddDim(&u->unit, u->symbol, 1);
        if (d->base && !strcmp(d->base, "unitless")) { u->unit.unitlessConverter = "markup"; decls->items[i] = NULL; }
        else if (!d->base) decls->items[i] = NULL;
        fcListAdd(c, st->units, u);
    }
    fcUseCustomUnits(c, st->units);
    /* `unit Foot: ft { coerce to in => ... }`: the dimension of the unit it names, which may be one of the list itself (as deep as the chain goes) */
    for (pass = 0; pass < 8; pass++)
        for (i = 0; i < decls->count; i++) {
            const FdxUnitDecl* d = (const FdxUnitDecl*)decls->items[i];
            FcCustomUnit* u = d ? fcCustomFind(c, d->symbol) : NULL;
            FcUnit base;
            if (!u) continue;
            fcUnitParse(c, d->base, &base);
            base.scale = 1; base.offset = 0; base.converter = NULL; base.unitlessConverter = NULL;
            u->unit = base;
        }
}

static FmdState* fmdBuild(const char* root, const FcList* extraFiles, const FcList* project /* FmdSource*: the sources of the project and its libraries */) {
    FcCtx* c = (FcCtx*)malloc(sizeof *c);
    FmdState* st;
    FdxCache* ca = fdxGlobalCache();
    FcList* slotsOf;   /* parallel to the elements: FcList* of FmdSlot */
    int i, k, p;
    if (!c) fbOutOfMemory();
    fcCtxInit(c);
    st = (FmdState*)fcAlloc(c, sizeof *st);
    st->c = c;
    st->index = fdxIndexNew(c);
    st->problems = fcListNew(c);
    st->roots = fcListNew(c);
    fcDictInit(c, &st->packageOf, FC_KEY_STR);
    if (extraFiles) {
        for (i = 0; i < extraFiles->count; i++) fmdAddFile(st, ca, (const char*)extraFiles->items[i], "ui");
    } else {
        for (p = 0; fmdPackages[p]; p++) {
            const char* dir = nbCombine(c, root, fmdPackages[p]);
            FcList* files = nbSortedFiles(c, dir, false);
            for (i = 0; i < files->count; i++) {
                const char* f = (const char*)files->items[i];
                if (!fcEndsWith(f, ".fire")) continue;
                fmdAddFile(st, ca, nbCombine(c, dir, f), fmdPackages[p]);
            }
        }
    }
    for (i = 0; project && i < project->count; i++) fmdAddText(st, ca, (const FmdSource*)project->items[i]);
    fmdReadUnits(st, ca, root);
    st->schema.elements = fcListNew(c);
    st->schema.rootProps = st->roots;
    st->schema.derived = st;
    st->schema.windowRoot = fmBareDef(c, "Window", "UI.Markup.Window", "", NULL);
    st->schema.viewRoot = fmBareDef(c, "View", "UI.Markup.View", "", NULL);
    slotsOf = fcListNew(c);
    /* the elements: classes with [Markup]; "-" is a base without a tag (and the targets of styles and the collection view) */
    for (k = 0; k < st->index->order->count; k++) {
        const FdxClass* cls = (const FdxClass*)st->index->order->items[k];
        const char* tag;
        FcList* slots;
        FmElementDef* d;
        if (cls->kind != FDX_CLASS) continue;
        if (!fmdClassIsMarkup(cls)) {
            /* members with [Markup "UIRoot.X"] of a class that is no element: the settings of the root */
            for (i = 0; i < cls->members->count; i++) {
                const FdxMember* m = (const FdxMember*)cls->members->items[i];
                const char* name = fmdExposedName(st, cls, m);
                if (name && !strncmp(name, "UIRoot.", 7)) fcListAdd(c, st->roots, fmdMakeProp(st, cls, m, name));
                /* ... and with [Markup "Window.OnX"]: the events of the root `<Window>` */
                if (name && !strncmp(name, "Window.", 7) && fmdIsEvent(m) && fmdPackageOf(st, cls) != FMD_PROJECT_MARK) {
                    FmEventDef* e = fmdMakeEvent(st, cls, m, name + 7);
                    e->field = m->name;
                    fcListAdd(c, st->schema.windowRoot->events, e);
                }
            }
            /* the events of the root `<View>`: those of the panel a view is (its own, and the ones every element has) */
            if (!strcmp(cls->name, "UI.Markup.ViewPanel")) st->schema.viewRoot->events = fmdBuildElement(st, cls, "View", NULL)->events;
            continue;
        }
        tag = fmdMarkupName(c, cls->attrs);
        if (fmdPackageOf(st, cls) == FMD_PROJECT_MARK) {
            /* a class of the project: found by its qualified name and a prefix only (no tag of its own, a name in [Markup "..."] does not count); "-" is a base only */
            if (tag && strcmp(tag, "-") == 0) continue;
            tag = cls->name;
        } else
        if (tag && strcmp(tag, "-") == 0) {
            if (!strcmp(cls->name, "UI.CollectionView")) { st->schema.collectionView = fmdBuildElement(st, cls, "CollectionView", NULL); st->schema.collectionView->events = fcListNew(c); st->schema.collectionView->addCall = "{p}.Add({e})"; }
            else if (!strcmp(cls->name, "UI.Element")) { st->schema.elementTarget = fmdBuildElement(st, cls, "Element", NULL); st->schema.elementTarget->styleKey = "Element"; st->schema.elementTarget->create = ""; st->schema.elementTarget->children = CM_None; }
            continue;
        }
        if (!tag) tag = cls->simple;
        slots = fcListNew(c);
        d = fmdBuildElement(st, cls, tag, slots);
        fcListAdd(c, st->schema.elements, d);
        fcListAdd(c, slotsOf, slots);
    }
    /* parts: an element that a container takes through a slot that is not the element slot; the containers get their part tags */
    {
        int n = st->schema.elements->count;
        FcList** partTags = (FcList**)fcAlloc(c, sizeof(FcList*) * (size_t)(n + 1));
        FcList** partOf = (FcList**)fcAlloc(c, sizeof(FcList*) * (size_t)(n + 1));
        FcList** addCalls = (FcList**)fcAlloc(c, sizeof(FcList*) * (size_t)(n + 1));
        for (i = 0; i < n; i++) { partTags[i] = fcListNew(c); partOf[i] = fcListNew(c); addCalls[i] = fcListNew(c); }
        for (i = 0; i < n; i++) {   /* the container */
            FmElementDef* cd = (FmElementDef*)st->schema.elements->items[i];
            FcList* slots = (FcList*)slotsOf->items[i];
            for (k = 0; k < n; k++) {   /* the candidate */
                FmElementDef* td = (FmElementDef*)st->schema.elements->items[k];
                const FdxClass* tc = fdxClassGet(st->index, td->cls);
                const FmdSlot* best = NULL;
                int bestDistance = 1 << 20, s;
                for (s = 0; s < slots->count; s++) {
                    const FmdSlot* sl = (const FmdSlot*)slots->items[s];
                    int dist;
                    if (sl->element) continue;
                    dist = fmdDistance(st, tc, sl->type);
                    if (dist >= 0 && dist < bestDistance) { best = sl; bestDistance = dist; }
                }
                if (!best) continue;
                fcListAdd(c, partTags[i], (void*)td->tag);
                fcListAdd(c, partOf[k], (void*)cd->tag);
                fcListAdd(c, addCalls[k], (void*)cd->tag);
                fcListAdd(c, addCalls[k], (void*)best->call);
            }
        }
        for (i = 0; i < n; i++) {
            FmElementDef* d = (FmElementDef*)st->schema.elements->items[i];
            int e, x;
            for (e = 0; e < (int)(sizeof fmdOverlayExtras / sizeof fmdOverlayExtras[0]); e++) {
                const FmdOverlayExtra* ex = &fmdOverlayExtras[e];
                if (strcmp(ex->tag, d->tag) != 0) continue;
                for (x = 0; ex->partTags && ex->partTags[x]; x++) fcListAdd(c, partTags[i], (void*)ex->partTags[x]);
                for (x = 0; ex->partOf && ex->partOf[x]; x++) fcListAdd(c, partOf[i], (void*)ex->partOf[x]);
            }
            if (partTags[i]->count > 0) { d->partTags = fmdStrArray(st, partTags[i]); if (d->children == CM_None) d->children = CM_Parts; }
            if (partOf[i]->count > 0) d->partOf = fmdStrArray(st, partOf[i]);
            if (addCalls[i]->count > 0) d->addCalls = fmdStrArray(st, addCalls[i]);
        }
    }
    /* the overlay: the rows that are no classes */
    for (i = 0; fmdOverlayTags[i]; i++) {
        size_t s;
        for (s = 0; s < sizeof fmOverlaySpecs / sizeof fmOverlaySpecs[0]; s++)
            if (!strcmp(fmOverlaySpecs[s].tag, fmdOverlayTags[i])) fcListAdd(c, st->schema.elements, fmBuildDef(c, &fmOverlaySpecs[s]));
    }
    if (!st->schema.collectionView || !st->schema.elementTarget) {
        /* (a source set without them: a definition without properties) */
        if (!st->schema.collectionView) st->schema.collectionView = fmBareDef(c, "CollectionView", "UI.CollectionView", "new UI.CollectionView(undefined)", NULL);
        if (!st->schema.elementTarget) st->schema.elementTarget = fmBareDef(c, "Element", "UI.Element", "", "Element");
        fcListAdd(c, st->problems, (void*)"UI.CollectionView or UI.Element carries no [Markup \"-\"]: a definition without properties is used");
    }
    return st;
}

/* the schema of a forge that cannot find the sources of the packages: no elements, no settings of the root (Bind says E8090 before it looks at a file) */
static FmSchema* fmdMissingSchema(void) {
    static FmSchema* missing;
    if (!missing) {
        FcCtx* c = (FcCtx*)malloc(sizeof *c);
        if (!c) fbOutOfMemory();
        fcCtxInit(c);
        missing = (FmSchema*)fcAlloc(c, sizeof *missing);
        missing->elements = fcListNew(c);
        missing->rootProps = fcListNew(c);
        missing->collectionView = fmBareDef(c, "CollectionView", "UI.CollectionView", "new UI.CollectionView(undefined)", NULL);
        missing->elementTarget = fmBareDef(c, "Element", "UI.Element", "", "Element");
        missing->windowRoot = fmBareDef(c, "Window", "UI.Markup.Window", "", NULL);
        missing->viewRoot = fmBareDef(c, "View", "UI.Markup.View", "", NULL);
    }
    return missing;
}
static FmSchema* fmdBuildSchema(FcCtx* c) {
    const char* root;
    if (fmdState) return &fmdState->schema;
    if (fmdSourcesMissing) return fmdMissingSchema();
    root = fmdSourceRoot(c);
    if (!root) { fmdSourcesMissing = true; return fmdMissingSchema(); }
    fmdState = fmdBuild(root, NULL, NULL);
    return &fmdState->schema;
}
/* true when the sources of the packages cannot be found: no markup file can be translated (Bind: E8090, `forge markup-schema`: exit 2) */
static bool fmdMarkupSourcesMissing(FcCtx* c) {
    fmSchema(c);
    return fmdSourcesMissing;
}
/* the schema of a project: the packages and the classes of the sources the project hands in (one is kept: the next project replaces it) */
static uint64_t fmdSourcesHash(const FcList* sources) {
    uint64_t h = 1469598103934665603ull;
    int i, k;
    for (i = 0; i < sources->count; i++) {
        const FmdSource* s = (const FmdSource*)sources->items[i];
        for (k = 0; s->path[k]; k++) h = (h ^ (unsigned char)s->path[k]) * 1099511628211ull;
        h = (h ^ 0xFF) * 1099511628211ull;
        for (k = 0; k < s->len; k++) h = (h ^ (s->text[k] & 0xFF)) * 1099511628211ull, h = (h ^ (s->text[k] >> 8)) * 1099511628211ull;
        h = (h ^ 0xFE) * 1099511628211ull;
    }
    return h;
}
static FmdState* fmdProjectState(FcCtx* c, const FcList* sources) {
    static FmdState* cached;
    static uint64_t cachedKey;
    uint64_t key = fmdSourcesHash(sources);
    const char* root;
    if (cached && cachedKey == key) return cached;
    root = fmdSourceRoot(c);
    if (!root) return NULL;
    if (cached) { FcCtx* old = cached->c; cached = NULL; fcCtxFree(old); free(old); }
    cached = fmdBuild(root, NULL, sources);
    cachedKey = key;
    return cached;
}
/* the package of the framework a namespace comes from (`UI.Docking` is ui.docking), NULL for `UI` itself (always imported), a namespace of the project or an unknown one */
static const char* fmdNamespacePackage(const FmdState* st, const char* ns) {
    int k;
    size_t n = strlen(ns);
    if (!st) return NULL;
    for (k = 0; k < st->index->order->count; k++) {
        const FdxClass* cls = (const FdxClass*)st->index->order->items[k];
        const char* dot = strrchr(cls->name, '.');
        const char* package;
        if (!dot || (size_t)(dot - cls->name) != n || strncmp(cls->name, ns, n) != 0) continue;
        package = fmdPackageOf((FmdState*)st, cls);
        if (package && package != FMD_PROJECT_MARK && strcmp(package, "ui") != 0 && strcmp(package, "windows") != 0) return package;
    }
    return NULL;
}
static const char* fmdElementImport(const char* tag) {
    int i;
    if (!fmdState) return NULL;
    for (i = 0; i < fmdState->schema.elements->count; i++) {
        const FmElementDef* d = (const FmElementDef*)fmdState->schema.elements->items[i];
        if (fmIEq(d->tag, tag)) return d->package;
    }
    return NULL;
}
/* the attributes of `<Window>` that are a setting of the root under a shorter name (like Title, Width and Height are the window's: `<Window AutoSize="true" MinWidth="320">`
 * is `UIRoot.AutoSize` and `UIRoot.MinWidth`); the longer name keeps working. The names are the ones of the root's settings that the window has under that name. */
static const char* const fmdWindowAliases[][2] = {
    { "AutoSize", "UIRoot.AutoSize" }, { "Resizable", "UIRoot.Resizable" },
    { "MinWidth", "UIRoot.MinWidth" }, { "MinHeight", "UIRoot.MinHeight" },
    { "MaxWidth", "UIRoot.MaxWidth" }, { "MaxHeight", "UIRoot.MaxHeight" }
};
static const FmPropDef* fmdRootProperty(const char* attribute) {
    int i;
    for (i = 0; i < (int)(sizeof fmdWindowAliases / sizeof fmdWindowAliases[0]); i++) {
        if (fmIEq(attribute, fmdWindowAliases[i][0])) { attribute = fmdWindowAliases[i][1]; break; }
    }
    if (!fmdState) return NULL;
    for (i = 0; i < fmdState->roots->count; i++) {
        const FmPropDef* p = (const FmPropDef*)fmdState->roots->items[i];
        if (fmIEq(p->name, attribute)) return p;
    }
    return NULL;
}
/* the settings of the root (`UIRoot.X`) of the schema in use (FmPropDef*; empty without sources) */
static FcList* fmdRootProperties(void) { return fmdState ? fmdState->roots : NULL; }

/* ---- the dump: `forge-c markup-schema` ---- */
static const char* const fmdKindNames[] = { "int", "number", "bool", "text", "color", "orientation", "pen", "thickness", "enum", "image", "geometry", "style", "template", "datatemplate", "view", "collection", "code", "parse", "any" };
static const char* const fmdChildNames[] = { "none", "elements", "single", "parts" };

static int fmdCmpStr(const void* a, const void* b) { return strcmp(*(const char* const*)a, *(const char* const*)b); }
static const char* fmdJoin(FcCtx* c, const char* const* l, const char* sep) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, "");
    for (i = 0; l && l[i]; i++) { if (i) fcBufStr(&b, sep); fcBufStr(&b, l[i]); }
    return fcBufDone(c, &b);
}
static const char* fmdSortedJoin(FcCtx* c, const char* const* l) {
    int n = fmCount(l), i;
    const char** copy = (const char**)fcAlloc(c, sizeof(char*) * (size_t)(n + 1));
    for (i = 0; i < n; i++) copy[i] = l[i];
    copy[n] = NULL;
    qsort(copy, (size_t)n, sizeof(char*), fmdCmpStr);
    return fmdJoin(c, copy, " ");
}
static void fmdDumpProp(FcCtx* c, FcBuf* b, const FmPropDef* p) {
    fcBufFmt(b, "  prop %s %s", p->name, fmdKindNames[p->kind]);
    if (p->unit) fcBufFmt(b, ":%s", p->unit);
    if (p->field) fcBufFmt(b, " field=%s", p->field);
    if (p->method) fcBufFmt(b, " method=%s", p->method);
    if (p->enumType) fcBufFmt(b, " enum=%s [%s]", p->enumType, fmdJoin(c, p->choices, ","));
    if (p->flags) fcBufStr(b, " flags");
    if (p->shown) fcBufFmt(b, " default=%s", p->shown);
    fcBufChar(b, '\n');
}
static void fmdDumpEvent(FcCtx* c, FcBuf* b, const FmEventDef* e) {
    int n = fmArgCount(e), i;
    fcBufFmt(b, "  event %s(", e->name);
    for (i = 0; i < n; i++) fcBufFmt(b, "%s%s %s", i ? ", " : "", fmArgType(e, i), e->args[i]);
    fcBufChar(b, ')');
    if (e->field) fcBufFmt(b, " field=%s", e->field);
    if (e->ret) fcBufFmt(b, " -> %s default=%s", e->ret, e->retDefault ? e->retDefault : "");
    fcBufChar(b, '\n');
    (void)c;
}
static int fmdCmpDefTag(const void* a, const void* b) { return strcmp((*(const FmElementDef* const*)a)->tag, (*(const FmElementDef* const*)b)->tag); }
static int fmdCmpPropName(const void* a, const void* b) { return strcmp((*(const FmPropDef* const*)a)->name, (*(const FmPropDef* const*)b)->name); }
static int fmdCmpEventName(const void* a, const void* b) { return strcmp((*(const FmEventDef* const*)a)->name, (*(const FmEventDef* const*)b)->name); }

static void fmdDumpElement(FcCtx* c, FcBuf* b, const FmElementDef* d, bool sorted, const char* header) {
    int i;
    FcList* props = fcListNew(c);
    FcList* events = fcListNew(c);
    for (i = 0; i < d->properties->count; i++) fcListAdd(c, props, d->properties->items[i]);
    for (i = 0; i < d->events->count; i++) fcListAdd(c, events, d->events->items[i]);
    if (sorted) {
        qsort(props->items, (size_t)props->count, sizeof(void*), fmdCmpPropName);
        qsort(events->items, (size_t)events->count, sizeof(void*), fmdCmpEventName);
    }
    fcBufFmt(b, "%s %s  class %s  package %s\n", header, d->tag, d->cls[0] ? d->cls : "-", d->package ? d->package : fmElementImport(d->tag) ? fmElementImport(d->tag) : "-");
    fcBufFmt(b, "  children %s", fmdChildNames[d->children]);
    if (d->maxChildren) fcBufFmt(b, " max=%d", d->maxChildren);
    fcBufChar(b, '\n');
    fcBufFmt(b, "  create %s\n", d->create && d->create[0] ? d->create : "-");
    if (d->styleKey) fcBufFmt(b, "  style %s\n", d->styleKey);
    fcBufFmt(b, "  add %s\n", d->addCall ? d->addCall : "-");
    if (d->partTags) fcBufFmt(b, "  parts %s\n", fmdSortedJoin(c, d->partTags));
    if (d->partOf) fcBufFmt(b, "  partof %s\n", fmdSortedJoin(c, d->partOf));
    if (d->addCalls) {
        int n = fmCount(d->addCalls) / 2;
        const char** pairs = (const char**)fcAlloc(c, sizeof(char*) * (size_t)(n + 1));
        for (i = 0; i < n; i++) pairs[i] = fcFmt(c, "%s=%s", d->addCalls[i * 2], d->addCalls[i * 2 + 1]);
        pairs[n] = NULL;
        fcBufFmt(b, "  addcalls %s\n", fmdSortedJoin(c, pairs));
    }
    for (i = 0; i < props->count; i++) fmdDumpProp(c, b, (const FmPropDef*)props->items[i]);
    for (i = 0; i < events->count; i++) fmdDumpEvent(c, b, (const FmEventDef*)events->items[i]);
}

static void fmdDumpSchema(FcCtx* c, FcBuf* b, FmSchema* s, bool sorted) {
    FcList* els = fcListNew(c);
    int i;
    for (i = 0; i < s->elements->count; i++) fcListAdd(c, els, s->elements->items[i]);
    if (sorted) qsort(els->items, (size_t)els->count, sizeof(void*), fmdCmpDefTag);
    for (i = 0; i < els->count; i++) fmdDumpElement(c, b, (const FmElementDef*)els->items[i], sorted, "element");
    if (s->collectionView) fmdDumpElement(c, b, s->collectionView, sorted, "target");
    if (s->elementTarget) fmdDumpElement(c, b, s->elementTarget, sorted, "target");
}

static int fmdCmpCstr(const void* a, const void* b) { return strcmp(*(const char* const*)a, *(const char* const*)b); }

/* `forge-c markup-schema --docs`: the reference of docs/ui/markup_reference.md - one row per element with the properties and events it has besides the ones every
 * element has (those of UI.Element, in the first paragraph). The text is the schema's: what the code says, so the page cannot drift from it. */
static void fmdDocsNames(FcCtx* c, FcBuf* b, FcList* names, const char* none) {
    int i;
    qsort(names->items, (size_t)names->count, sizeof(void*), fmdCmpCstr);
    if (names->count == 0) { fcBufStr(b, none); return; }
    for (i = 0; i < names->count; i++) fcBufFmt(b, "%s`%s`", i ? ", " : "", (const char*)names->items[i]);
    (void)c;
}
/* the events of a root with what their handler gets after the sender and gives back */
static void fmdDocsEvents(FcCtx* c, FcBuf* b, const FmElementDef* root) {
    FcList* events = fcListNew(c);
    int i, k;
    for (i = 0; i < root->events->count; i++) fcListAdd(c, events, root->events->items[i]);
    qsort(events->items, (size_t)events->count, sizeof(void*), fmdCmpEventName);
    if (events->count) fcBufStr(b, "; events ");
    for (i = 0; i < events->count; i++) {
        const FmEventDef* e = (const FmEventDef*)events->items[i];
        fcBufFmt(b, "%s`%s", i ? ", " : "", e->name);
        for (k = 0; k < fmArgCount(e); k++) fcBufFmt(b, "%s%s %s", k ? ", " : "(", fmArgType(e, k), e->args[k]);
        fcBufFmt(b, "%s`", fmArgCount(e) ? ")" : "");
        if (e->ret) fcBufFmt(b, " -> `%s`", e->ret);
    }
    fcBufStr(b, ".\n\n");
}
static bool fmdHasProp(const FmElementDef* d, const char* name) {
    int i;
    if (!d) return false;
    for (i = 0; i < d->properties->count; i++) if (strcmp(((const FmPropDef*)d->properties->items[i])->name, name) == 0) return true;
    return false;
}
static bool fmdHasEvent(const FmElementDef* d, const char* name) {
    int i;
    if (!d) return false;
    for (i = 0; i < d->events->count; i++) if (strcmp(((const FmEventDef*)d->events->items[i])->name, name) == 0) return true;
    return false;
}
static void fmdDumpDocs(FcCtx* c, FcBuf* b, FmSchema* s) {
    FcList* els = fcListNew(c);
    FcList* names;
    const FmElementDef* common = s->elementTarget;
    int i, k;
    for (i = 0; i < s->elements->count; i++) fcListAdd(c, els, s->elements->items[i]);
    qsort(els->items, (size_t)els->count, sizeof(void*), fmdCmpDefTag);
    fcBufStr(b, "<!-- Generated by `forge markup-schema --docs` from the annotated code of the packages (docs/ROADMAP_FXML.md phase 8). Do not edit: change the code and generate it again. -->\n");
    fcBufStr(b, "# Markup reference\n\n");
    fcBufStr(b, "Every element and attribute the markup knows, read from the classes of the packages (`[Markup]`, `[NoMarkup]`, `[Content]`, see [markup](markup.md#members-of-your-own-classes-property-elements-converters-text)). ");
    fcBufStr(b, "The prose is in [markup.md](markup.md); this page is the list and is made by the tool.\n\n");
    if (common) {
        names = fcListNew(c);
        for (i = 0; i < common->properties->count; i++) fcListAdd(c, names, (void*)((const FmPropDef*)common->properties->items[i])->name);
        fcBufStr(b, "**Every element** has: ");
        fmdDocsNames(c, b, names, "");
        names = fcListNew(c);
        for (i = 0; i < common->events->count; i++) fcListAdd(c, names, (void*)((const FmEventDef*)common->events->items[i])->name);
        if (names->count) { fcBufStr(b, "; events "); fmdDocsNames(c, b, names, ""); }
        fcBufStr(b, ".\n\n");
    }
    /* the reserved roots: what they have besides Class, Base, namespace, Binding, DataType */
    names = fcListNew(c);
    fcListAdd(c, names, (void*)"Title"); fcListAdd(c, names, (void*)"Width"); fcListAdd(c, names, (void*)"Height");
    for (i = 0; i < (int)(sizeof fmdWindowAliases / sizeof fmdWindowAliases[0]); i++) fcListAdd(c, names, (void*)fmdWindowAliases[i][0]);
    for (i = 0; i < s->rootProps->count; i++) fcListAdd(c, names, (void*)((const FmPropDef*)s->rootProps->items[i])->name);
    fcBufStr(b, "The root **`Window`** has: ");
    fmdDocsNames(c, b, names, "");
    fmdDocsEvents(c, b, s->windowRoot);
    fcBufStr(b, "The root **`View`** has: `Height`, `Width`");
    fmdDocsEvents(c, b, s->viewRoot);
    fcBufStr(b, "| element | class | package | children | other properties | other events |\n|---|---|---|---|---|---|\n");
    for (i = 0; i < els->count; i++) {
        const FmElementDef* d = (const FmElementDef*)els->items[i];
        const char* package = d->package ? d->package : "ui";
        fcBufFmt(b, "| `%s` | `%s` | %s | %s | ", d->tag, d->cls[0] ? d->cls : "-", package, fmdChildNames[d->children]);
        names = fcListNew(c);
        for (k = 0; k < d->properties->count; k++) {
            const FmPropDef* p = (const FmPropDef*)d->properties->items[k];
            if (fmdHasProp(common, p->name)) continue;
            fcListAdd(c, names, (void*)(p->enumType && p->choices ? fcFmt(c, "%s (%s)", p->name, fmdJoin(c, p->choices, "/")) : p->name));
        }
        fmdDocsNames(c, b, names, "");
        fcBufStr(b, " | ");
        names = fcListNew(c);
        for (k = 0; k < d->events->count; k++) {
            const FmEventDef* e = (const FmEventDef*)d->events->items[k];
            if (fmdHasEvent(common, e->name)) continue;
            fcListAdd(c, names, (void*)e->name);
        }
        fmdDocsNames(c, b, names, "");
        fcBufStr(b, " |\n");
    }
}

FC_LATER static int fmdCommand(int argc, char** argv) {
    bool sorted = false, problemsOnly = false, docs = false;
    FcCtx ctx, *c = &ctx;
    FcList* files;
    FcBuf out = {0};
    FmdState* st = NULL;
    const char* root = NULL;
    int i;
    fcCtxInit(c);
    files = fcListNew(c);
    for (i = 2; i < argc; i++) {
        if (!strcmp(argv[i], "--sort")) sorted = true;
        else if (!strcmp(argv[i], "--problems")) problemsOnly = true;
        else if (!strcmp(argv[i], "--docs")) docs = true;
        else if (!strcmp(argv[i], "--derived")) continue;
        else fcListAdd(c, files, argv[i]);
    }
    fcBufStr(&out, "");
    if (files->count == 0) {
        root = fmdSourceRoot(c);
        if (!root) { fprintf(stderr, "forge-c markup-schema: E%d %s\n", FM_E_SOURCES, fmdMissingMessage(c)); return 2; }
    }
    st = fmdBuild(root, files->count > 0 ? files : NULL, NULL);
    if (docs) fmdDumpDocs(c, &out, &st->schema);
    else if (problemsOnly) { for (i = 0; i < st->problems->count; i++) fcBufFmt(&out, "%s\n", (const char*)st->problems->items[i]); }
    else {
        fmdDumpSchema(c, &out, &st->schema, sorted);
        for (i = 0; i < st->roots->count; i++) { fcBufStr(&out, "root"); fmdDumpProp(c, &out, (const FmPropDef*)st->roots->items[i]); }
        for (i = 0; i < st->schema.windowRoot->events->count; i++) { fcBufStr(&out, "root Window"); fmdDumpEvent(c, &out, (const FmEventDef*)st->schema.windowRoot->events->items[i]); }
        for (i = 0; i < st->schema.viewRoot->events->count; i++) { fcBufStr(&out, "root View"); fmdDumpEvent(c, &out, (const FmEventDef*)st->schema.viewRoot->events->items[i]); }
        for (i = 0; i < st->problems->count; i++) fcBufFmt(&out, "problem %s\n", (const char*)st->problems->items[i]);
    }
    fwrite(out.p, 1, out.len, stdout);
    fcBufFree(&out);
    return 0;
}
