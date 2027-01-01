/* native/forge/markupdefs.c - the definitions the markup is built from: PropertyKind, PropertyDef, ChildMode, EventDef, ElementDef and the schema the context keeps
 * (FmSchema), the converters, the reserved names, the patterns of names. The elements with their properties and events are **not** here: they are derived from
 * the annotated code of the packages (markupderive.c, docs/ROADMAP_FXML.md); this file only has the few rows that are no classes (the parts Item, Suggestion,
 * Column, Menu, MenuSeparator, ContextMenu - the "overlay", docs/ROADMAP_FXML.md 3.5). */

typedef enum FmPropKind {
    PK_Int, PK_Number, PK_Bool, PK_Text, PK_Color, PK_Orientation, PK_Pen, PK_Thickness, PK_Enum, PK_Image, PK_Geometry,
    PK_StyleRef, PK_TemplateRef, PK_DataTemplateRef, PK_ViewRef, PK_Collection, PK_Code,
    PK_Parse,   /* a class with `static T Parse(string)` (or TryParse): the text of the attribute becomes `T.Parse("text")` (docs/ROADMAP_FXML.md phase 6) */
    PK_Any      /* a member of type `any`: a number (also with a unit), true/false, a text (fmAnyCode); with a unit ([MarkupUnit "ms"]) only a number */
} FmPropKind;

/* PropertyDef (Field: NULL for the name itself; Choices: NULL-terminated) */
typedef struct FmPropDef {
    const char* name;
    FmPropKind kind;
    const char* field;
    const char* enumType;
    const char* const* choices;
    const char* method;
    const char* def;
    const char* const* aliases;   /* derived (markupderive.c): pairs old name, member - the enum's members with the value of an earlier member; NULL: the table of fmEnumAliases */
    const char* typeName;         /* derived: the qualified type of the member when it is a class (what an object given as a property element must be; PK_Parse: the type that is parsed) */
    const char* itemType;         /* derived: a `List<T>` member: T (the elements of a property element are added to it) */
    const char* parse;            /* derived, PK_Parse: the static method that makes the value from the text: "Parse" (throws) or "TryParse" (undefined for a text that is no value); both: "Parse" (the name shown) */
    bool hasParse, hasTryParse;   /* derived, PK_Parse: which of the two the class has (the binding mode of the markup decides, fireuigenerator.c fmConvert) */
    bool context;                 /* derived: the data context of the element (set by SetDataContext; a binding to it follows the context of the parent) */
    bool flags;                   /* derived, PK_Enum: a `flag enum` - the value may name several members (`Top, Right`, `Top|Right`), they are combined with | */
    const char* flagNone;         /* derived, flags: the member of the value 0 (`None`; NULL: none) - the designer's check boxes leave it out */
    const char* valueType;        /* derived: the qualified type of the value as fire code (`UI.HAlign`, `generic List`, `int`, `Dog[]`; NULL: a lambda or not known): what a binding casts to */
    const char* unit;             /* derived: the unit of the member as its type says it (`mm`, `any m`, `any`; NULL: none, a plain number), PK_Any: the one of [MarkupUnit "ms"] */
    const char* shown;            /* derived: [Default v] of the member - the value the designer shows while the attribute is not given (NULL: none) */
} FmPropDef;
static const char* fmFieldName(const FmPropDef* p) { return p->field ? p->field : p->name; }

typedef enum FmChildMode { CM_None, CM_Elements, CM_Single, CM_Parts } FmChildMode;

/* EventDef (Args and ArgTypes NULL-terminated; ArgTypes NULL: `any` for all). `ret`: the fire type the handler gives back (NULL: nothing - `undefined`),
 * `retDefault` what the generated handler returns; `field`: the field of the lambda (NULL: the name) */
typedef struct FmEventDef { const char* name; const char* const* args; const char* const* argTypes; const char* ret; const char* retDefault; const char* field; } FmEventDef;
static const char* fmEventField(const FmEventDef* e) { return e->field ? e->field : e->name; }
static const char* fmArgType(const FmEventDef* e, int index) {
    int n = 0;
    if (!e->argTypes) return "any";
    while (e->argTypes[n]) n++;
    return index < n ? e->argTypes[index] : "any";
}
static int fmArgCount(const FmEventDef* e) { int n = 0; while (e->args && e->args[n]) n++; return n; }

/* ElementDef */
typedef struct FmElementDef {
    const char* tag;
    const char* cls;
    FmChildMode children;
    const char* create;
    FcList* properties;        /* const FmPropDef* */
    FcList* events;            /* const FmEventDef* */
    const char* addCall;
    const char* styleKey;
    const char* const* partTags;
    const char* const* partOf;
    const char* const* addCalls;   /* pairs container tag, call; NULL-terminated */
    int maxChildren;               /* at most this many elements inside (0: no limit; SplitPanel: 2) */
    const char* package;           /* derived (markupderive.c): the package the class comes from (NULL: ui; fmElementImport) */
    bool custom;                   /* derived: a class of the project or of a library of it (markupbind.c: found by prefix only, its tag is the qualified class name) */
    const FmPropDef* textProp;     /* derived: where the text between the tags goes when there is no `Text` (the [Content] member of type string) */
    const char* file;              /* derived: the file the class is declared in (NULL: unknown) - the design view includes the files of the project's classes */
    bool runtimeOnly;              /* derived: the class has [RuntimeOnly]: the design view shows a placeholder */
    bool topLevelCode;             /* derived: the file of the class has statements outside of classes (running it does something: it is not included) */
    const char* allow;             /* derived: the categories of [DesignAllow] of the class and its bases, comma separated (NULL: none) */
} FmElementDef;

static int fmCount(const char* const* l) { int n = 0; while (l && l[n]) n++; return n; }
static bool fmIsPart(const FmElementDef* d) { return fmCount(d->partOf) > 0; }
static const char* fmStyleTarget(const FmElementDef* d) { return d->styleKey ? d->styleKey : d->tag; }
static const FmPropDef* fmProperty(const FmElementDef* d, const char* name) {
    int i;
    for (i = 0; i < d->properties->count; i++) if (fmIEq(((const FmPropDef*)d->properties->items[i])->name, name)) return (const FmPropDef*)d->properties->items[i];
    return NULL;
}
static const FmEventDef* fmEvent(const FmElementDef* d, const char* name) {
    int i;
    for (i = 0; i < d->events->count; i++) if (fmIEq(((const FmEventDef*)d->events->items[i])->name, name)) return (const FmEventDef*)d->events->items[i];
    return NULL;
}
static const char* fmAddCallIn(const FmElementDef* d, const char* parentTag) {
    int i;
    if (d->addCalls) for (i = 0; d->addCalls[i]; i += 2) if (strcmp(d->addCalls[i], parentTag) == 0) return d->addCalls[i + 1];
    return d->addCall;
}


/* the code of the problem "the sources of the packages were not found" (docs/tools/errors.md E8090; markupbind.c FMB_E_SOURCES) */
#define FM_E_SOURCES 8090

/* ---- MarkupSchema ---- */

/* the names of earlier versions (pairs: old, new): still read, no longer offered (fmEnumChoice) */
static const char* const fmEnumAliases[] = { "UI.HAlign", "Stretch", "Fill", "UI.HAlign", "Left", "Start", "UI.HAlign", "Right", "End",
    "UI.VAlign", "Stretch", "Fill", "UI.VAlign", "Top", "Start", "UI.VAlign", "Bottom", "End", NULL };
/* The member of the enum named by the text of the markup (OrdinalIgnoreCase): one of the choices or an alias of one; NULL if there is none. */
static const char* fmEnumChoice(const FmPropDef* property, const char* text) {
    int i;
    for (i = 0; property->choices && property->choices[i]; i++) if (fmIEq(property->choices[i], text)) return property->choices[i];
    if (property->aliases) {
        for (i = 0; property->aliases[i]; i += 2) if (fmIEq(property->aliases[i], text)) return property->aliases[i + 1];
        return NULL;
    }
    for (i = 0; property->enumType && fmEnumAliases[i]; i += 3)
        if (strcmp(fmEnumAliases[i], property->enumType) == 0 && fmIEq(fmEnumAliases[i + 1], text)) return fmEnumAliases[i + 2];
    return NULL;
}

#define FM_P(n, k) { n, k, NULL, NULL, NULL, NULL, NULL, NULL }
#define FM_PF(n, k, f) { n, k, f, NULL, NULL, NULL, NULL, NULL }
#define FM_PE(n, t, ch) { n, PK_Enum, NULL, t, ch, NULL, NULL, NULL }
#define FM_PM(n, k, m) { n, k, NULL, NULL, NULL, m, NULL, NULL }
#define FM_PD(n, k, d) { n, k, NULL, NULL, NULL, NULL, d, NULL }

/* StateProperties */
static const FmPropDef fmStateProperties[] = { FM_P("Hover", PK_Bool), FM_P("Pressed", PK_Bool), FM_P("Focused", PK_Bool), FM_P("Dark", PK_Bool) };

/* the properties and parts of the overlay rows */
static const FmPropDef fmItemOwn[] = { FM_PD("Text", PK_Text, "\"\"") };
static const FmPropDef fmColumnOwn[] = { FM_PD("Header", PK_Text, "\"\""), FM_PD("Member", PK_Text, "\"\""), FM_PD("Width", PK_Int, "100") };
static const FmPropDef fmMenuOwn[] = { FM_P("Header", PK_Text), FM_P("ToolTip", PK_Text), FM_P("Enabled", PK_Bool) };

static const char* const fmPartOfItem[] = { "ListBox", "ListView", "RadioButtons", "ComboBox", "Stepper", NULL };
static const char* const fmPartOfSuggestion[] = { "AutoSuggestBox", NULL };
static const char* const fmPartOfColumn[] = { "ListView", NULL };
static const char* const fmPartOfMenu[] = { "MenuBar", NULL };
static const char* const fmPartOfMenuItem[] = { "Menu", "MenuItem", "ContextMenu", NULL };
/* "*": a part of any element that is no part itself (the context menu of an element) */
static const char* const fmPartOfAny[] = { "*", NULL };
static const char* const fmPartsMenu[] = { "MenuItem", "MenuSeparator", NULL };

/* one element of the table: Define (the common properties, then the own ones) or an ElementDef of its own (a part: only its own) */
typedef struct FmElementSpec {
    const char* tag;
    const char* cls;        /* NULL: "UI." + tag */
    FmChildMode children;
    const char* create;
    const FmPropDef* own;
    int ownCount;
    const FmEventDef* events[6];
    const char* addCall;    /* NULL: "{p}.Add({e})" */
    const char* styleKey;
    const char* const* partTags;
    const char* const* partOf;
    const char* const* addCalls;
    int maxChildren;
} FmElementSpec;


#define FM_OWN(a) a, (int)(sizeof a / sizeof a[0])
/* the rows that are no classes: parts a container takes (`<Item>`, `<Menu>` ...), with the call that adds them (markupderive.c adds the parts to the derived containers) */
static const FmElementSpec fmOverlaySpecs[] = {
    { "Item", "", CM_None, "", FM_OWN(fmItemOwn), {0}, "{p}.Add({Text})", NULL, NULL, fmPartOfItem, NULL },
    { "Suggestion", "", CM_None, "", FM_OWN(fmItemOwn), {0}, "{p}.AddSuggestion({Text})", NULL, NULL, fmPartOfSuggestion, NULL },
    { "Column", "", CM_None, "", FM_OWN(fmColumnOwn), {0}, "{p}.AddColumn({Header}, {Member}, {Width})", NULL, NULL, fmPartOfColumn, NULL },
    { "Menu", "UI.MenuItem", CM_Parts, "new UI.MenuItem(\"\")", FM_OWN(fmMenuOwn), {0}, NULL, NULL, fmPartsMenu, fmPartOfMenu, NULL },
    { "MenuSeparator", "", CM_None, "", NULL, 0, {0}, "{p}.Add(UI.MenuItem.Separator())", NULL, NULL, fmPartOfMenuItem, NULL },
    { "ContextMenu", "UI.MenuItem", CM_Parts, "new UI.MenuItem(\"\")", NULL, 0, {0}, "{p}.SetContextMenu({e})", NULL, fmPartsMenu, fmPartOfAny, NULL },
};

/* the context menu may stand in any element, whatever it contains otherwise */
static bool fmIsContextMenuTag(const char* tag) { return tag && fmIEq(tag, "ContextMenu"); }

/* what the context keeps of the schema (made on first use) */
typedef struct FmSchema {
    FcList* elements;          /* FmElementDef*: the classes with [Markup] in the order of the index, then the overlay rows */
    FmElementDef* collectionView;
    FmElementDef* elementTarget;   /* FindTarget("Element") */
    FcList* rootProps;             /* FmPropDef* of the `UIRoot.` settings */
    FmElementDef* windowRoot;      /* the reserved roots `Window` and `View`: only their events (`<Window OnClosing="...">`), no elements */
    FmElementDef* viewRoot;
    void* derived;                 /* the FmdState the schema was made from (the index of the classes; NULL: the sources were not found) */
} FmSchema;

static void fmAddProps(FcCtx* c, FcList* l, const FmPropDef* p, int n) { int i; for (i = 0; i < n; i++) fcListAdd(c, l, (void*)&p[i]); }
/* one row of the table as a definition */
static FmElementDef* fmBuildDef(FcCtx* c, const FmElementSpec* sp) {
    int i;
    {
        FmElementDef* d = (FmElementDef*)fcAlloc(c, sizeof *d);
        d->tag = sp->tag;
        d->cls = sp->cls ? sp->cls : fcFmt(c, "UI.%s", sp->tag);
        d->children = sp->children;
        d->create = sp->create;
        d->properties = fcListNew(c);
        fmAddProps(c, d->properties, sp->own, sp->ownCount);
        d->events = fcListNew(c);
        for (i = 0; i < (int)(sizeof sp->events / sizeof sp->events[0]) && sp->events[i]; i++) fcListAdd(c, d->events, (void*)sp->events[i]);
        d->addCall = sp->addCall ? sp->addCall : "{p}.Add({e})";
        d->styleKey = sp->styleKey;
        d->partTags = sp->partTags;
        d->partOf = sp->partOf;
        d->addCalls = sp->addCalls;
        d->maxChildren = sp->maxChildren;
        return d;
    }
}

/* the minimal definitions a schema without sources has (and a source set whose UI.CollectionView or UI.Element has no [Markup "-"]): no properties */
static FmElementDef* fmBareDef(FcCtx* c, const char* tag, const char* cls, const char* create, const char* styleKey) {
    FmElementDef* d = (FmElementDef*)fcAlloc(c, sizeof *d);
    d->tag = tag;
    d->cls = cls;
    d->children = CM_None;
    d->create = create;
    d->properties = fcListNew(c);
    d->events = fcListNew(c);
    d->addCall = "{p}.Add({e})";
    d->styleKey = styleKey;
    return d;
}
static FmSchema* fmdBuildSchema(FcCtx* c);   /* markupderive.c: the schema derived from the sources of the packages (always: there is no other) */

/* the schema of the context: the one derived from the code of the packages; when their sources are not found it is empty (and Bind says E8090 for every file) */
static FmSchema* fmSchema(FcCtx* c) {
    FmSchema* s = (FmSchema*)c->markupSchema;
    if (s) return s;
    s = fmdBuildSchema(c);
    c->markupSchema = s;
    return s;
}

/* MarkupSchema.Find */
static const FmElementDef* fmFindDef(FcCtx* c, const char* tag) {
    FmSchema* s = fmSchema(c);
    int i;
    for (i = 0; i < s->elements->count; i++) if (fmIEq(((FmElementDef*)s->elements->items[i])->tag, tag)) return (const FmElementDef*)s->elements->items[i];
    return NULL;
}
/* the events of a reserved root: `Window`, `View`; NULL for every other tag */
static const FmElementDef* fmRootDef(FcCtx* c, const char* tag) {
    return fmIEq(tag, "Window") ? fmSchema(c)->windowRoot : fmIEq(tag, "View") ? fmSchema(c)->viewRoot : NULL;
}
/* MarkupSchema.FindTarget */
static const FmElementDef* fmFindTarget(FcCtx* c, const char* tag) {
    const FmElementDef* d;
    if (fmIEq(tag, "Element")) return fmSchema(c)->elementTarget;
    d = fmFindDef(c, tag);
    return d && !fmIsPart(d) ? d : NULL;
}

/* IconNames, BuiltInConverters (key, class; OrdinalIgnoreCase) */
static const char* const fmIconNames[] = { "Up", "Down", "Back", "Forward", "Home", "Folder", "File", "Close", "Check", "Add", NULL };
static const char* const fmBuiltInConverters[] = { "Not", "UI.NotConverter", "IsEmpty", "UI.IsEmptyConverter", "NotEmpty", "UI.NotEmptyConverter", "Text", "UI.TextConverter", NULL };
static const char* fmBuiltInConverter(const char* key) {
    int i;
    for (i = 0; fmBuiltInConverters[i]; i += 2) if (fmIEq(fmBuiltInConverters[i], key)) return fmBuiltInConverters[i + 1];
    return NULL;
}
/* string.Join(", ", BuiltInConverters.Keys) */
static const char* fmBuiltInConverterKeys = "Not, IsEmpty, NotEmpty, Text";

/* the import the generated code needs for an element of another package than ui (NULL: none) */
static const char* fmdElementImport(const char* tag);
static const char* fmElementImport(const char* tag) { return fmdElementImport(tag); }
/* the settings of the root (`UIRoot.X`): derived from the members with [Markup "UIRoot.X"] (markupderive.c) */
static const FmPropDef* fmdRootProperty(const char* attribute);
static FcList* fmdRootProperties(void);
static const FmPropDef* fmRootProperty(const char* attribute) { return fmdRootProperty(attribute); }

/* ReservedNames (ordinal) */
static const char* const fmReservedNames[] = { "Framebuffer", "Window", "UIRoot", "View", "DataContext", "SetDataContext", "Run", "Show", "ShowMessage", "OnTick", "Attach", "Open", "OnDataContextChanged", NULL };
static bool fmIsReserved(const char* name) { int i; for (i = 0; fmReservedNames[i]; i++) if (strcmp(fmReservedNames[i], name) == 0) return true; return false; }

static bool fmAsciiLetter(char ch) { return (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || ch == '_'; }
static bool fmAsciiAlnum(char ch) { return fmAsciiLetter(ch) || (ch >= '0' && ch <= '9'); }
/* ^[A-Za-z_][A-Za-z0-9_]* from p; returns the end or NULL */
static const char* fmMatchIdent(const char* p) {
    if (!fmAsciiLetter(*p)) return NULL;
    p++;
    while (fmAsciiAlnum(*p)) p++;
    return p;
}
/* Identifier: ^[A-Za-z_][A-Za-z0-9_]*$ */
static bool fmIsIdentifier(const char* text) { const char* e = fmMatchIdent(text); return e && fmRegexEnd(e); }

/* RenamedAttributes (OrdinalIgnoreCase) */
static const char* const fmRenamed[] = { "x", "Left", "y", "Top", "halign", "HorizontalAlign", "valign", "VerticalAlign", "vmode", "VerticalScrollMode", "hmode", "HorizontalScrollMode", NULL };
static const char* fmRenamedAttribute(const char* name) { int i; for (i = 0; fmRenamed[i]; i += 2) if (fmIEq(fmRenamed[i], name)) return fmRenamed[i + 1]; return NULL; }

/* StateProperty */
static const FmPropDef* fmStateProperty(const char* name) {
    size_t i;
    if (!name) return NULL;
    for (i = 0; i < sizeof fmStateProperties / sizeof fmStateProperties[0]; i++) if (fmIEq(fmStateProperties[i].name, name)) return &fmStateProperties[i];
    return NULL;
}

/* DottedName: ^[A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z_][A-Za-z0-9_]*)*$ */
/* a key or a domain of I18n: letters, digits, '.', '-', '_' (docs/i18n/README.md) */
static bool fmIsTextKey(const char* text) {
    const char* p;
    if (!text || !text[0]) return false;
    for (p = text; *p; p++) {
        char ch = *p;
        if (!((ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == '_')) return false;
    }
    return true;
}
static bool fmIsDottedName(const char* text) {
    const char* p = fmMatchIdent(text);
    if (!p) return false;
    while (*p == '.' && fmMatchIdent(p + 1)) p = fmMatchIdent(p + 1);
    return fmRegexEnd(p);
}
