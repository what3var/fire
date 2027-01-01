/* native/forge/markupbind.c - Bind, the second of the three steps of the markup (docs/ROADMAP_FXML.md, phase 4): the tree of the tolerant parser (markupparse.c) bound against
 * the schema derived from the code (markupderive.c) - tags to classes, attributes to members and events, values to their kinds, names, references, the rules of the
 * resources - into the FmDocument that the generator (fireuigenerator.c, the Emit step) prints. Nothing is thrown: whatever is wrong is a problem with a code (E8xxx,
 * docs/tools/errors.md), a line and a column, and an element that cannot be bound is left out of the tree (the rest is bound as far as it goes).
 *
 * The elements are classes:
 *   - `<Button>` (no prefix) is the element of the default namespaces (ui, ui.docking, ui.code, ui.host, markdown, circuits.ui: what the packages mark with [Markup]);
 *   - `<local:Toolbar>` is the class `Toolbar` of the namespace of the markup (`namespace="App"` on the root), `<m:Card>` the class of the namespace that
 *     `namespace:m="App.Models"` binds - a class of the project, of a library of it or of a package, with [Markup] on it. A project class is never found without a
 *     prefix (a class of the project called `Button` does not change `<Button>`);
 *   - the declarations of the project (its sources and those of its libraries, handed in by the workspace: fmbSetContext) are in the index the schema of the document
 *     is derived from; a document that uses no prefix is bound against the schema of the packages alone.
 * Included after fireuigenerator.c (the checks of the values run the conversions of the generator). */

enum {
    /* the parse problems, 8001 to 8012 (markupparse.c) */
    /* the document */
    FMB_E_ROOT = 8020,          /* the root is no Window or View */
    FMB_E_ROOT_ATTRIBUTE,       /* an attribute the root does not have */
    FMB_E_CLASS,                /* Class missing, no class name */
    FMB_E_NAMESPACE,            /* a namespace or prefix that cannot be used */
    FMB_E_SIZE,                 /* Width or Height of the root that is no positive number */
    /* elements */
    FMB_E_ELEMENT = 8030,       /* unknown element */
    FMB_E_PREFIX,               /* unknown prefix */
    FMB_E_NOT_MARKUP,           /* a class that is no markup element */
    FMB_E_PART,                 /* a part where it does not belong, a container that holds only parts */
    FMB_E_CHILDREN,             /* an element that holds no elements, at most N, only one */
    FMB_E_TEXT,                 /* text inside an element that has none */
    FMB_E_PACKAGE,              /* an element of another package without its namespace bound (`<CodeEditor>` needs `namespace:code="UI.Code"`) */
    FMB_E_CYCLE,                /* an element root that contains itself or derives from itself (through other markup files) */
    /* attributes */
    FMB_E_ATTRIBUTE = 8040,     /* unknown attribute */
    FMB_E_RENAMED,              /* an attribute with a new name */
    FMB_E_NAME,                 /* a name that is no name, used twice, taken by the generated class */
    FMB_E_HANDLER,              /* a method name that is no name, taken, with two signatures */
    /* values */
    FMB_E_VALUE = 8050,         /* a text that is no value of the member's kind */
    FMB_E_EXTENSION,            /* the syntax of {...} and [...] */
    FMB_E_KIND,                 /* a kind of value that does not fit the member ({I18n} for a number, a text for a list) */
    FMB_E_REFERENCE,            /* a key, a converter or an element that does not exist */
    FMB_E_BINDING,              /* a binding where there can be none, a rule of a template */
    FMB_E_DATATYPE,             /* DataType="..." that names no class (the declared type of the data context, docs/ui/markup.md "A declared data type") */
    FMB_E_DATAPATH,             /* a binding path that names no member of the declared data type (a warning in the lax mode, an error in the strict mode) */
    /* resources */
    FMB_E_RESOURCE = 8060,      /* a resource that is none, without key or type, a key used twice */
    FMB_E_STYLE,                /* a style, a setter or a trigger that cannot be */
    FMB_E_TEMPLATE,             /* a template that cannot be */
    /* property elements */
    FMB_E_MEMBER = 8070,        /* `<Owner.Member>` that is none, of another owner, with no such member, with attributes, given twice */
    FMB_E_MEMBER_CONTENT,       /* what is inside a property element: text and elements together, nothing, elements for a text value, the wrong class, too many */
    /* the environment */
    FMB_E_SOURCES = FM_E_SOURCES    /* the sources of the packages the schema is derived from were not found (nothing can be bound: one problem for the file) */
};

/* the sources of the project the markup is read for (FmdSource*: its files and those of its libraries, the text as the workspace has it); NULL: none (a file on its own) */
static FcList* fmbContext;
static FcList* fmbSetContext(FcList* sources) { FcList* old = fmbContext; fmbContext = sources; return old; }

typedef struct FmbCtx {
    FcCtx* c;
    FmScope* scope;
    const FmSchema* schema;     /* the elements of the packages, and the classes of the project when the document uses a prefix */
    FmdState* st;               /* the index the schema was made from */
    FcList* problems;           /* FmDiag* */
    FmDocument* doc;
    const FcXNode* rootNode;    /* the root of an element root: its Class, Base and namespaces are the document's, not the element's */
    const FdxClass* dataClass;  /* DataType of the root: the class of the data context (NULL: none declared, or it cannot be told) */
} FmbCtx;

static void fmbP(FmbCtx* b, int code, int line, int col, const char* message) { fcListAdd(b->c, b->problems, fmDiagAt(b->c, code, line, col, message)); }
static void fmbPN(FmbCtx* b, int code, const FcXNode* node, const char* message) { fmbP(b, code, node->line, node->pos, message); }

/* ---- names: the nearest one ---- */
static int fmbDistance(const char* a, const char* b) {
    int la = (int)strlen(a), lb = (int)strlen(b), i, k;
    int prev[80], cur[80];
    if (la > 60 || lb > 60) return 99;
    for (k = 0; k <= lb; k++) prev[k] = k;
    for (i = 1; i <= la; i++) {
        cur[0] = i;
        for (k = 1; k <= lb; k++) {
            int cost = tolower((unsigned char)a[i - 1]) == tolower((unsigned char)b[k - 1]) ? 0 : 1;
            int m = prev[k - 1] + cost;
            if (prev[k] + 1 < m) m = prev[k] + 1;
            if (cur[k - 1] + 1 < m) m = cur[k - 1] + 1;
            cur[k] = m;
        }
        memcpy(prev, cur, sizeof(int) * (size_t)(lb + 1));
    }
    return prev[lb];
}
/* the candidate that is nearest to `word` (within a third of its length, at least one letter off), or NULL */
static const char* fmbNearest(const char* word, const FcList* candidates) {
    const char* best = NULL;
    int bestDistance = 1 << 20, i, limit = (int)strlen(word) / 3;
    if (limit < 1) limit = 1;
    if (limit > 3) limit = 3;
    for (i = 0; i < candidates->count; i++) {
        const char* x = (const char*)candidates->items[i];
        int d = fmbDistance(word, x);
        if (d < bestDistance) { bestDistance = d; best = x; }
    }
    return best && bestDistance <= limit && bestDistance < (int)strlen(word) ? best : NULL;
}
static const char* fmbWithHint(FcCtx* c, const char* message, const char* hint) { return hint ? fcFmt(c, "%s Did you mean '%s'?", message, hint) : message; }

/* ---- the elements of the schema ---- */
/* an element of the default namespaces by its tag (no prefix: a class of the project is never found like this) */
static const FmElementDef* fmbFindTag(const FmbCtx* b, const char* tag) {
    int i;
    for (i = 0; i < b->schema->elements->count; i++) {
        const FmElementDef* d = (const FmElementDef*)b->schema->elements->items[i];
        if (!d->custom && fmIEq(d->tag, tag)) return d;
    }
    return NULL;
}
static const FmElementDef* fmbFindClass(const FmbCtx* b, const char* qualified);
static const char* fmbQualified(const FmbCtx* b, const char* prefix, const char* local);
/* the element a `Target="..."` names: a tag of ui, or `prefix:Tag` of a bound namespace (an element of another package: Target="dock:ToolWindow", a class of the project:
 * Target="local:Toolbar"). A style is found at run time by the class chain of an element (UI.Element.StyleKeys): the key of a class of the project is its qualified name (the tag of
 * its definition), the key of a class of ui its simple name. */
static const FmElementDef* fmbFindTarget(const FmbCtx* b, const char* tag) {
    const FmElementDef* d;
    const char* colon = strchr(tag, ':');
    if (fmIEq(tag, "Element")) return b->schema->elementTarget;
    if (colon) {
        const char* q = fmbQualified(b, fcStrN(b->c, tag, (size_t)(colon - tag)), colon + 1);
        d = q ? fmbFindClass(b, q) : NULL;
        return d && !fmIsPart(d) ? d : NULL;
    }
    d = fmbFindTag(b, tag);
    return d && !fmIsPart(d) ? d : NULL;
}
static const FmElementDef* fmbFindClass(const FmbCtx* b, const char* qualified) {
    int i;
    for (i = 0; i < b->schema->elements->count; i++) {
        const FmElementDef* d = (const FmElementDef*)b->schema->elements->items[i];
        if (d->cls[0] && strcmp(d->cls, qualified) == 0) return d;
    }
    return NULL;
}
/* the class a prefix and a name stand for, `local` being the namespace of the markup (NULL: no such prefix) */
static const char* fmbQualified(const FmbCtx* b, const char* prefix, const char* local) {
    int i;
    if (strcmp(prefix, "local") == 0) return !b->scope->own ? local : fcFmt(b->c, "%s.%s", b->scope->own, local);
    for (i = 0; i < b->scope->boundPrefixes->count; i++)
        if (strcmp((const char*)b->scope->boundPrefixes->items[i], prefix) == 0) return fcFmt(b->c, "%s.%s", (const char*)b->scope->boundValues->items[i], local);
    return NULL;
}

/* why a target is unknown, when there is more to say: a prefix that is not bound */
static const char* fmbTargetHint(const FmbCtx* b, const char* targetName) {
    const char* colon = strchr(targetName, ':');
    if (colon) {
        const char* q = fmbQualified(b, fcStrN(b->c, targetName, (size_t)(colon - targetName)), colon + 1);
        if (!q) return fcFmt(b->c, " (the prefix '%.*s' is not bound: namespace:%.*s=\"...\" on the root)", (int)(colon - targetName), targetName, (int)(colon - targetName), targetName);
    }
    return "";
}

/* `<CodeEditor>` is an element of ui.code: the namespace of its package is bound on the root (decision 6 of the roadmap) and the tag carries the prefix. The element is bound all the
 * same, so that the rest of the document is checked; the problem says what to write. */
static void fmbPackageProblem(FmbCtx* b, const FcXNode* node, const FmElementDef* def) {
    FcCtx* c = b->c;
    const char* dot = strrchr(def->cls, '.');
    const char* ns = dot ? fcStrN(c, def->cls, (size_t)(dot - def->cls)) : "";
    const char* prefix = NULL;
    int i;
    for (i = 0; i < b->scope->boundPrefixes->count; i++)
        if (strcmp((const char*)b->scope->boundValues->items[i], ns) == 0) { prefix = (const char*)b->scope->boundPrefixes->items[i]; break; }
    if (prefix) fmbPN(b, FMB_E_PACKAGE, node, fcFmt(c, "'%s' is an element of the package %s: write <%s:%s> (the namespace %s is bound to '%s').", node->local, def->package, prefix, node->local, ns, prefix));
    else {
        const char* last = strrchr(ns, '.');
        const char* suggest = strcmp(ns, "UI.Docking") == 0 ? "dock" : strcmp(ns, "Markdown") == 0 ? "md" : fmToLower(c, last ? last + 1 : ns);   /* (UI.Code: code, UI.Host: host) */
        fmbPN(b, FMB_E_PACKAGE, node, fcFmt(c, "'%s' is an element of the package %s: bind its namespace on the root (namespace:%s=\"%s\") and write <%s:%s>.", node->local, def->package, suggest, ns, suggest, node->local));
    }
}

/* the element a tag stands for, or NULL with its problem */
static const FmElementDef* fmbResolve(FmbCtx* b, const FcXNode* node, const FmElementDef* parent) {
    FcCtx* c = b->c;
    FcList* names = fcListNew(c);
    const FmElementDef* def;
    int i;
    if (!node->prefix[0]) {
        if ((def = fmbFindTag(b, node->local)) != NULL) {
            if (def->package) fmbPackageProblem(b, node, def);
            return def;
        }
        for (i = 0; i < b->schema->elements->count; i++) {
            const FmElementDef* d = (const FmElementDef*)b->schema->elements->items[i];
            if (!d->custom && (!fmIsPart(d) || (parent && fmCount(parent->partTags) > 0))) fcListAdd(c, names, (void*)d->tag);
        }
        fmbPN(b, FMB_E_ELEMENT, node, fmbWithHint(c, fcFmt(c, "Unknown element '%s'.", node->local), fmbNearest(node->local, names)));
        return NULL;
    }
    {
        const char* qualified = fmbQualified(b, node->prefix, node->local);
        const FdxClass* k;
        if (!qualified) {
            fmbPN(b, FMB_E_PREFIX, node, fcFmt(c, "Unknown prefix '%s': bind it on the root (namespace:%s=\"Name.Space\"), 'local' is the namespace of the markup.", node->prefix, node->prefix));
            return NULL;
        }
        if ((def = fmbFindClass(b, qualified)) != NULL) return def;
        {
            /* a class of a package is also written with the tag it has without a prefix (`<dock:Documents>` for the class DocumentArea) */
            const char* dotq = strrchr(qualified, '.');
            size_t nl = dotq ? (size_t)(dotq - qualified) : 0;
            for (i = 0; i < b->schema->elements->count; i++) {
                const FmElementDef* d = (const FmElementDef*)b->schema->elements->items[i];
                const char* dd = strrchr(d->cls, '.');
                if (d->custom || !d->cls[0] || !dd || (size_t)(dd - d->cls) != nl || strncmp(d->cls, qualified, nl) != 0) continue;
                if (fmIEq(d->tag, node->local)) return d;
            }
        }
        k = b->st ? fdxClassGet(b->st->index, qualified) : NULL;
        if (k && k->kind == FDX_CLASS) {
            fmbPN(b, FMB_E_NOT_MARKUP, node, fcFmt(c, "'%s' is no markup element: give the class %s the attribute [Markup].", node->name, k->name));
            return NULL;
        }
        {
            /* the markup classes of the same namespace, as the prefix would write them */
            const char* dot = strrchr(qualified, '.');
            size_t nsLen = dot ? (size_t)(dot - qualified) : 0;
            for (i = 0; i < b->schema->elements->count; i++) {
                const FmElementDef* d = (const FmElementDef*)b->schema->elements->items[i];
                const char* dd = strrchr(d->cls, '.');
                size_t dl = dd ? (size_t)(dd - d->cls) : 0;
                if (d->cls[0] && dl == nsLen && strncmp(d->cls, qualified, nsLen) == 0) fcListAdd(c, names, (void*)fcFmt(c, "%s:%s", node->prefix, dd ? dd + 1 : d->cls));
            }
        }
        fmbPN(b, FMB_E_ELEMENT, node, fmbWithHint(c, fcFmt(c, "Unknown element '%s'.", node->name), fmbNearest(node->name, names)));
        return NULL;
    }
}

/* ---- values ---- */
/* the value of an attribute (the readers of markupvalue.c: `{...}`, `[Type ...]`, plain text); their problems carry the place of the attribute */
static FmValue* fmbReadValue(FmbCtx* b, const char* raw, int line, int col) {
    FcList* errors = fcListNew(b->c);
    FmValue* v = fmReadValue(b->c, b->scope, raw, line, errors);
    int i;
    for (i = 0; i < errors->count; i++) {
        const FmDiag* d = (const FmDiag*)errors->items[i];
        fmbP(b, fcStartsWith(d->message, "Unknown namespace prefix") ? FMB_E_PREFIX : FMB_E_EXTENSION, line, col, d->message);
    }
    return errors->count > 0 ? NULL : v;
}

/* the unit words of a text like `m/s^2` or `kg*m2` are all units of fire or of the program (any other word is a unit of its own in the language, SPEC 8) */
static bool fmbUnitKnown(FcCtx* c, const char* unit) {
    const char* p = unit;
    while (*p) {
        const char* start;
        const char* word;
        FcUnit u;
        while (*p && !(fmAsciiLetter(*p) && *p != '_') && (unsigned char)*p < 0x80) p++;
        start = p;
        while (*p && ((fmAsciiLetter(*p) && *p != '_') || (unsigned char)*p >= 0x80)) p++;
        if (p == start) break;
        word = fcStrN(c, start, (size_t)(p - start));
        if (!fcTryBuiltIn(word, &u) && !fcIsCustomUnitWord(c, word)) return false;
    }
    return true;
}
/* A number with a unit (or without one) against the unit of the member: the rules of the assignment in code (typechecker1.c CheckUnitAssignable: TC006, TC007), said at the place in the markup.
 * The generated code has the same literal; there the message had no line of the markup. */
static void fmbCheckUnit(FmbCtx* b, const FmPropDef* property, const FmNumber* number, int line, int col) {
    FcCtx* c = b->c;
    const char* target = property->unit;
    bool dimension = target && !strncmp(target, "any ", 4);
    const FmdState* st = b->st;
    FcList* customUnits = c->customUnits;
    FbMap customTable = c->customTable;
    FcUnit from, to;
    bool fits, known;
    if (target && !strcmp(target, "any")) return;
    if (property->kind == PK_Any && (!target || !number->unit[0])) return;   /* (any value; a plain number counts in the unit of [MarkupUnit]) */
    if (!number->unit[0] && !target) return;
    if (fmbContext && fmbContext->count > 0) { const FmdState* p = fmdProjectState(c, fmbContext); if (p) st = p; }   /* (the units of the project) */
    if (st) { c->customUnits = st->c->customUnits; c->customTable = st->c->customTable; }
    fcUnitParse(c, number->unit, &from);
    fcUnitParse(c, !target ? "" : dimension ? target + 4 : target, &to);
    known = fmbUnitKnown(c, number->unit);
    c->customUnits = customUnits;
    c->customTable = customTable;
    fits = fcUnitCompatible(&from, &to) || (fcUnitIsUnitless(&from) && to.unitlessConverter) || (fcUnitIsUnitless(&to) && from.unitlessConverter);
    if (!fits) {
        if (!known && target && (!fmbContext || fmbContext->count == 0)) return;   /* (a file on its own: its program may declare the unit - the compiler says it) */
        fmbP(b, FMB_E_VALUE, line, col, fcFmt(c, "A value in '%s' does not fit '%s' in '%s'%s", number->unit[0] ? fcLiteralUnitText(c, number->unit) : "unitless", property->name, target ? target : "unitless",
                                              known ? "" : fcFmt(c, " ('%s' is no unit of fire and none the program declares)", number->unit)));
    } else if (property->kind == PK_Int && target && !dimension && number->unit[0] && fcTryBuiltIn(target, &to) && fcTryBuiltIn(number->unit, &from)) {
        double x = number->value * from.scale / to.scale;
        if (fabs(x - floor(x + 0.5)) > 1e-9 * fmax(1.0, fabs(x)))
            fcListAdd(c, b->problems, fmDiagWarn(c, FMB_E_VALUE, line, col, fcFmt(c, "A whole number in '%s' converted into '%s' may lose its fraction (declare a float or a finer unit)", number->unit, target)));
    }
}

/* what the value of a property must be (the checks that were Validate's and the generator's: the kind fits, a plain text is one of the kind) */
static void fmbCheckValue(FmbCtx* b, const FmPropDef* property, const FmValue* value, int line, int col) {
    FcCtx* c = b->c;
    int before = b->problems->count;
    if (!property) return;
    if (value->kind == FM_TEXTKEY && property->kind != PK_Text && !(property->kind == PK_Any && !property->unit)) fmbP(b, FMB_E_KIND, line, col, fcFmt(c, "'%s' is not a text: {I18n ...} gives a text.", property->name));
    if (property->kind == PK_Collection && value->kind == FM_LITERAL)
        fmbP(b, FMB_E_KIND, line, col, property->context ? fcFmt(c, "'%s' is the data context: give {Binding ...}, {Expr ...} or [Type ...].", property->name) : fcFmt(c, "'%s' is a list: give {Binding ...} or {Expr ...}.", property->name));
    if (property->kind == PK_Code && value->kind != FM_EXPRESSION && value->kind != FM_OBJECT) fmbP(b, FMB_E_KIND, line, col, fcFmt(c, "'%s' is code: give {Expr ...} or [Type ...].", property->name));
    if (b->problems->count == before && value->kind == FM_LITERAL) {
        /* the plain text must be a value of the member's kind: the conversion of the generator, run for its verdict */
        FmGen g;
        FmNumber number;
        int i;
        memset(&g, 0, sizeof g);
        g.c = c;
        g.errors = fcListNew(c);
        fmConvert(&g, property, value->text, line);
        if (g.errors->count == 0 && (property->kind == PK_Int || property->kind == PK_Number || property->kind == PK_Any) && fmReadNumber(c, value->text, &number))
            fmbCheckUnit(b, property, &number, line, col);
        for (i = 0; i < g.errors->count; i++) fmbP(b, FMB_E_VALUE, line, col, ((const FmDiag*)g.errors->items[i])->message);
    }
}

/* A switch (`Docked`, `!Docked`: an attribute without a value) is for a bool property only. false: it is none, with a problem (`event`, `property`: what the name is, both NULL: something
 * else of the element, like Name or Class). */
static bool fmbSwitch(FmbCtx* b, const FcXAttr* a, const FmPropDef* property, const FmEventDef* event) {
    if (!a->bare || (property && property->kind == PK_Bool)) return true;
    fmbP(b, FMB_E_KIND, a->line, a->pos, fcFmt(b->c, "'%s' %s: write %s=\"...\" (only a bool property can be written without a value, as a switch).", a->name,
                                              event ? "is an event and needs the name of a method" : property ? "is no bool property and needs a value" : "needs a value", a->name));
    return false;
}

/* an event attribute: the name of the method that handles it */
static void fmbReadHandler(FmbCtx* b, FmElement* element, const FcXAttr* attribute, const FmEventDef* eventDef) {
    FmHandler* h;
    if (!fmIsIdentifier(attribute->value)) {
        fmbP(b, FMB_E_HANDLER, attribute->line, attribute->pos, fcFmt(b->c, "'%s' is not a valid method name for '%s'.", attribute->value, eventDef->name));
        return;
    }
    h = (FmHandler*)fcAlloc(b->c, sizeof *h);
    h->event = eventDef->name;
    h->handler = attribute->value;
    h->line = attribute->line;
    h->col = attribute->pos;
    h->ev = eventDef;
    fcListAdd(b->c, element->handlers, h);
}

/* ---- resources ---- */
static const char* fmbKeyOf(FmbCtx* b, const FcXNode* node, const char* what, bool required) {
    const char* key = fmXAttr(node, "Key");
    if (fmIsBlank(key)) {
        if (required) fmbPN(b, FMB_E_RESOURCE, node, fcFmt(b->c, "A '%s' needs Key=\"...\".", what));
        return NULL;
    }
    if (!fmIsIdentifier(key)) { fmbPN(b, FMB_E_RESOURCE, node, fcFmt(b->c, "'%s' is not a valid key.", key)); return NULL; }
    return key;
}

static void fmbCheckAttributes(FmbCtx* b, const FcXNode* node, const char* const* known, int knownCount) {
    int i, k;
    for (i = 0; i < node->attrs->count; i++) {
        const FcXAttr* a = (const FcXAttr*)node->attrs->items[i];
        bool found = false;
        FcList* names;
        if (a->nsDecl) continue;
        for (k = 0; k < knownCount; k++) if (fmIEq(known[k], a->local)) found = true;
        if (found) { if (a->bare) fmbSwitch(b, a, fmIEq(node->local, "CollectionView") ? fmProperty(b->schema->collectionView, a->local) : NULL, NULL); continue; }
        names = fcListNew(b->c);
        for (k = 0; k < knownCount; k++) fcListAdd(b->c, names, (void*)known[k]);
        fmbP(b, FMB_E_ATTRIBUTE, a->line, a->pos, fmbWithHint(b->c, fcFmt(b->c, "'%s' has no attribute '%s'.", node->local, a->local), fmbNearest(a->local, names)));
    }
}

static FmSetter* fmbReadSetter(FmbCtx* b, const FcXNode* node, const FmElementDef* target, bool template) {
    static const char* const known2[] = { "Property", "Value" }, * const known3[] = { "Property", "Value", "Target" };
    const char* property;
    const char* value;
    const char* part;
    FmValue* parsed;
    FmSetter* s;
    fmbCheckAttributes(b, node, template ? known3 : known2, template ? 3 : 2);
    property = fmXAttr(node, "Property");
    value = fmXAttr(node, "Value");
    part = fmXAttr(node, "Target");
    if (fmIsBlank(property) || !value) { fmbPN(b, FMB_E_STYLE, node, "A 'Setter' needs Property=\"...\" and Value=\"...\"."); return NULL; }
    if (!template && !fmProperty(target, property)) {
        fmbPN(b, FMB_E_STYLE, node, fcFmt(b->c, "'%s' has no property '%s'.", target->tag, property));
        return NULL;
    }
    parsed = fmbReadValue(b, value, node->line, node->pos);
    if (!parsed) return NULL;
    if (parsed->kind == FM_BINDING || parsed->kind == FM_TEMPLATEBINDING) { fmbPN(b, FMB_E_STYLE, node, "A 'Setter' takes a plain value, not a binding."); return NULL; }
    s = (FmSetter*)fcAlloc(b->c, sizeof *s);
    s->property = property;
    s->value = parsed;
    s->target = part;
    s->line = node->line;
    s->col = node->pos;
    return s;
}

static bool fmbTriggerCondition(FmbCtx* b, const FcXNode* from, const FmElementDef* target, FmTrigger* trigger) {
    const char* property = fmXAttr(from, "Property");
    const char* value = fmXAttr(from, "Value");
    const char* source = fmXAttr(from, "Source");
    FmValue* parsed;
    FmCondition* cond;
    if (fmIsBlank(property) || !value) { fmbPN(b, FMB_E_STYLE, from, "A trigger condition needs Property=\"...\" and Value=\"...\"."); return false; }
    if (!source && !fmProperty(target, property) && !fmStateProperty(property)) {
        fmbPN(b, FMB_E_STYLE, from, fcFmt(b->c, "'%s' has no property '%s' to test.", target->tag, property));
        return false;
    }
    parsed = fmbReadValue(b, value, from->line, from->pos);
    if (!parsed || parsed->kind == FM_BINDING || parsed->kind == FM_TEMPLATEBINDING) {
        if (parsed) fmbPN(b, FMB_E_STYLE, from, "A trigger condition compares with a plain value, not a binding.");
        return false;
    }
    cond = (FmCondition*)fcAlloc(b->c, sizeof *cond);
    cond->property = property;
    cond->value = parsed;
    cond->source = source;
    cond->line = from->line;
    cond->col = from->pos;
    fcListAdd(b->c, trigger->conditions, cond);
    return true;
}

static FmTrigger* fmbReadTrigger(FmbCtx* b, const FcXNode* node, const FmElementDef* target, bool template) {
    static const char* const known2[] = { "Property", "Value" }, * const known3[] = { "Property", "Value", "Source" };
    FmTrigger* trigger = (FmTrigger*)fcAlloc(b->c, sizeof *trigger);
    FcList* children;
    bool ok = true;
    int i;
    fmbCheckAttributes(b, node, template ? known3 : known2, template ? 3 : 2);
    trigger->line = node->line;
    trigger->col = node->pos;
    trigger->conditions = fcListNew(b->c);
    trigger->setters = fcListNew(b->c);
    if (!fmbTriggerCondition(b, node, target, trigger)) ok = false;
    children = fmXElements(b->c, node);
    for (i = 0; i < children->count; i++) {
        const FcXNode* child = (const FcXNode*)children->items[i];
        if (fmIEq(child->local, "Condition")) {
            int k;
            for (k = 0; k < child->attrs->count; k++) if (!((const FcXAttr*)child->attrs->items[k])->nsDecl) fmbSwitch(b, (const FcXAttr*)child->attrs->items[k], NULL, NULL);
            if (!fmbTriggerCondition(b, child, target, trigger)) ok = false;
        }
        else if (fmIEq(child->local, "Setter")) {
            FmSetter* setter = fmbReadSetter(b, child, target, template);
            if (setter) fcListAdd(b->c, trigger->setters, setter);
        }
        else fmbPN(b, FMB_E_STYLE, child, fcFmt(b->c, "A 'Trigger' contains 'Condition' and 'Setter', not '%s'.", child->local));
    }
    return ok ? trigger : NULL;
}

static void fmbReadElement(FmbCtx* b, const FcXNode* node, FcList* into, const FmElementDef* parent);

static void fmbReadStyle(FmbCtx* b, const FcXNode* node) {
    static const char* const known[] = { "Key", "Target", "BasedOn" };
    const char* key;
    const char* targetName;
    const FmElementDef* target;
    FmStyle* style;
    FcList* children;
    int i;
    fmbCheckAttributes(b, node, known, 3);
    key = fmbKeyOf(b, node, "Style", false);
    targetName = fmXAttr(node, "Target");
    target = targetName ? fmbFindTarget(b, targetName) : NULL;
    if (!target) {
        fmbPN(b, FMB_E_STYLE, node, !targetName ? "A 'Style' needs Target=\"...\" (the kind of element it is for, e.g. Button)." : fcFmt(b->c, "Unknown style target '%s'%s.", targetName, fmbTargetHint(b, targetName)));
        return;
    }
    style = (FmStyle*)fcAlloc(b->c, sizeof *style);
    style->key = key;
    style->target = target->tag;
    style->def = target;
    style->basedOn = fmXAttr(node, "BasedOn");
    style->line = node->line;
    style->col = node->pos;
    style->setters = fcListNew(b->c);
    style->triggers = fcListNew(b->c);
    children = fmXElements(b->c, node);
    for (i = 0; i < children->count; i++) {
        const FcXNode* child = (const FcXNode*)children->items[i];
        if (fmIEq(child->local, "Setter")) {
            FmSetter* setter = fmbReadSetter(b, child, target, false);
            if (setter) fcListAdd(b->c, style->setters, setter);
        } else if (fmIEq(child->local, "Trigger")) {
            FmTrigger* trigger = fmbReadTrigger(b, child, target, false);
            if (trigger) fcListAdd(b->c, style->triggers, trigger);
        } else fmbPN(b, FMB_E_STYLE, child, fcFmt(b->c, "A 'Style' contains 'Setter' and 'Trigger', not '%s'.", child->local));
    }
    fcListAdd(b->c, b->doc->styles, style);
}

/* DataType="local:Person": the class the data context of the document (the root) or the item of a DataTemplate is declared to be - a `prefix:Class` of the namespaces of the markup, or a
 * qualified name (`App.Models.Person`, `UI.Label`; a class of ui may be written without `UI.`). The declaration makes the paths of the bindings that read it checkable (fmbCheckDataTypes).
 * NULL: no class - with a problem when the sources of the project are there to look in; a document without a project (`forge ui` on a file, `#include "X.fxml"`) cannot tell, says nothing
 * and checks nothing. `qualified` gets the name of the class. */
static const FdxClass* fmbDataClassOf(FmbCtx* b, const char* written, int line, int col, const char** qualified) {
    FcCtx* c = b->c;
    const char* text = fmTrim(c, written);
    const char* q = text;
    const FdxClass* k;
    *qualified = NULL;
    if (!b->st) return NULL;
    if (text[0] == 0) { fmbP(b, FMB_E_DATATYPE, line, col, "DataType needs a class: DataType=\"local:Person\" (a class of the markup's namespace), or a qualified name."); return NULL; }
    if (strchr(text, ':')) {
        FcList* errors = fcListNew(c);
        q = fmQualifyName(c, b->scope, text, line, errors);
        if (errors->count > 0) { fmbP(b, FMB_E_PREFIX, line, col, ((const FmDiag*)errors->items[0])->message); return NULL; }
    }
    k = fdxClassGet(b->st->index, q);
    if (!k && !strchr(text, ':') && !strchr(text, '.')) k = fdxClassGet(b->st->index, fcFmt(c, "UI.%s", text));
    if (!k) {
        if (fmbContext) fmbP(b, FMB_E_DATATYPE, line, col, fcFmt(c, "DataType names '%s', which is no class (a class of the project is written local:Name - the namespace of the markup - or with a prefix bound on the root).", text));
        return NULL;
    }
    if (k->kind == FDX_ENUM) { fmbP(b, FMB_E_DATATYPE, line, col, fcFmt(c, "DataType names '%s', which is an enum: the data context is an object (a class or an interface).", k->name)); return NULL; }
    *qualified = k->name;
    return k;
}
static const FcXAttr* fmbXAttrNode(const FcXNode* node, const char* name) {
    int i;
    for (i = 0; i < node->attrs->count; i++) {
        const FcXAttr* a = (const FcXAttr*)node->attrs->items[i];
        if (!a->nsDecl && !a->prefix[0] && fmIEq(a->local, name)) return a;
    }
    return NULL;
}

static void fmbReadTemplate(FmbCtx* b, const FcXNode* node) {
    static const char* const known[] = { "Key", "Target" };
    const char* key;
    const char* targetName;
    const FmElementDef* target;
    FmTemplate* template;
    FcList* roots;
    FcList* children;
    int i;
    fmbCheckAttributes(b, node, known, 2);
    key = fmbKeyOf(b, node, "ControlTemplate", true);
    targetName = fmXAttr(node, "Target");
    target = targetName ? fmbFindTarget(b, targetName) : NULL;
    if (!key) return;
    if (!target) {
        fmbPN(b, FMB_E_TEMPLATE, node, !targetName ? "A 'ControlTemplate' needs Target=\"...\" (the kind of control it is for, e.g. Button)." : fcFmt(b->c, "Unknown template target '%s'%s.", targetName, fmbTargetHint(b, targetName)));
        return;
    }
    template = (FmTemplate*)fcAlloc(b->c, sizeof *template);
    template->key = key;
    template->target = target->tag;
    template->def = target;
    template->line = node->line;
    template->col = node->pos;
    template->triggers = fcListNew(b->c);
    roots = fcListNew(b->c);
    children = fmXElements(b->c, node);
    for (i = 0; i < children->count; i++) {
        const FcXNode* child = (const FcXNode*)children->items[i];
        if (fmIEq(child->local, "Trigger")) {
            FmTrigger* trigger = fmbReadTrigger(b, child, target, true);
            if (trigger) fcListAdd(b->c, template->triggers, trigger);
        } else fmbReadElement(b, child, roots, NULL);
    }
    if (roots->count != 1) fmbPN(b, FMB_E_TEMPLATE, node, "A 'ControlTemplate' contains exactly one element: the root of the parts.");
    else template->root = (FmElement*)roots->items[0];
    fcListAdd(b->c, b->doc->templates, template);
}

static void fmbReadDataTemplate(FmbCtx* b, const FcXNode* node) {
    static const char* const known[] = { "Key", "DataType" };
    const char* key;
    const FcXAttr* dataType;
    FmDataTemplate* template;
    FcList* roots;
    FcList* children;
    int i;
    fmbCheckAttributes(b, node, known, 2);
    key = fmbKeyOf(b, node, "DataTemplate", true);
    if (!key) return;
    template = (FmDataTemplate*)fcAlloc(b->c, sizeof *template);
    template->key = key;
    template->line = node->line;
    template->col = node->pos;
    if ((dataType = fmbXAttrNode(node, "DataType")) != NULL) {
        template->dataTypeText = dataType->value;
        template->dataTypeLine = dataType->line;
        template->dataTypeCol = dataType->pos;
        fmbDataClassOf(b, dataType->value, dataType->line, dataType->pos, &template->dataType);
    }
    roots = fcListNew(b->c);
    children = fmXElements(b->c, node);
    for (i = 0; i < children->count; i++) fmbReadElement(b, (const FcXNode*)children->items[i], roots, NULL);
    if (roots->count != 1) fmbPN(b, FMB_E_TEMPLATE, node, "A 'DataTemplate' contains exactly one element: what is shown for one item.");
    else template->root = (FmElement*)roots->items[0];
    fcListAdd(b->c, b->doc->dataTemplates, template);
}

static void fmbReadView(FmbCtx* b, const FcXNode* node) {
    const FmElementDef* def = b->schema->collectionView;
    const char* known[16];
    int nk = 0, i;
    const char* key;
    FmElement* element;
    FmView* view;
    FcList* children;
    for (i = 0; i < def->properties->count && nk < 14; i++) known[nk++] = ((const FmPropDef*)def->properties->items[i])->name;
    known[nk++] = "Key";
    fmbCheckAttributes(b, node, known, nk);
    key = fmbKeyOf(b, node, "CollectionView", true);
    if (!key) return;
    children = fmXElements(b->c, node);
    if (children->count > 0) fmbPN(b, FMB_E_CHILDREN, (const FcXNode*)children->items[0], "A 'CollectionView' contains no elements.");
    element = fmElement(b->c, def->tag, node->line);
    element->col = node->pos;
    element->def = def;
    for (i = 0; i < node->attrs->count; i++) {
        const FcXAttr* a = (const FcXAttr*)node->attrs->items[i];
        const FmPropDef* property;
        FmValue* value;
        if (a->nsDecl || fmIEq(a->local, "Key")) continue;
        property = fmProperty(def, a->local);
        if (!property || (a->bare && property->kind != PK_Bool)) continue;   /* reported by CheckAttributes */
        value = fmbReadValue(b, a->value, a->line, a->pos);
        if (value) {
            FmAttr* at = fmAttr(b->c, property->name, value, a->line);
            at->col = a->pos;
            at->prop = property;
            fcListAdd(b->c, element->attributes, at);
        }
    }
    view = (FmView*)fcAlloc(b->c, sizeof *view);
    view->key = key;
    view->line = node->line;
    view->col = node->pos;
    view->element = element;
    fcListAdd(b->c, b->doc->views, view);
}

static void fmbReadResources(FmbCtx* b, const FcXNode* resources) {
    FcList* items = fmXElements(b->c, resources);
    int i, k;
    for (i = 0; i < items->count; i++) {
        const FcXNode* item = (const FcXNode*)items->items[i];
        const char* kind = item->local;
        const char* key;
        const char* type;
        bool twice = false;
        if (fmIEq(kind, "Style")) { fmbReadStyle(b, item); continue; }
        if (fmIEq(kind, "ControlTemplate")) { fmbReadTemplate(b, item); continue; }
        if (fmIEq(kind, "DataTemplate")) { fmbReadDataTemplate(b, item); continue; }
        if (fmIEq(kind, "CollectionView")) { fmbReadView(b, item); continue; }
        if (!fmIEq(kind, "Converter")) {
            fmbPN(b, FMB_E_RESOURCE, item, fcFmt(b->c, "Unknown resource '%s' (Converter, Style, ControlTemplate, DataTemplate, CollectionView).", item->local));
            continue;
        }
        for (k = 0; k < item->attrs->count; k++) if (!((const FcXAttr*)item->attrs->items[k])->nsDecl) fmbSwitch(b, (const FcXAttr*)item->attrs->items[k], NULL, NULL);
        key = fmXAttr(item, "Key");
        type = fmXAttr(item, "Type");
        if (fmIsBlank(key) || fmIsBlank(type)) {
            fmbPN(b, FMB_E_RESOURCE, item, "A 'Converter' needs Key=\"...\" and Type=\"...\" (the class).");
            continue;
        }
        for (k = 0; k < b->doc->converters->count; k++) if (strcmp(((FmConverter*)b->doc->converters->items[k])->key, key) == 0) twice = true;
        if (!fmIsIdentifier(key)) fmbPN(b, FMB_E_RESOURCE, item, fcFmt(b->c, "'%s' is not a valid converter key.", key));
        else if (!fmIsTypeName(type)) fmbPN(b, FMB_E_RESOURCE, item, fcFmt(b->c, "'%s' is not a valid class name.", type));
        else if (twice) fmbPN(b, FMB_E_RESOURCE, item, fcFmt(b->c, "The converter '%s' is declared twice.", key));
        else {
            FcList* errors = fcListNew(b->c);
            const char* qualified = fmQualifyName(b->c, b->scope, type, item->line, errors);
            if (errors->count > 0) fmbP(b, FMB_E_PREFIX, item->line, item->pos, ((const FmDiag*)errors->items[0])->message);
            if (qualified) {
                FmConverter* conv = (FmConverter*)fcAlloc(b->c, sizeof *conv);
                conv->key = key;
                conv->type = qualified;
                conv->line = item->line;
                conv->col = item->pos;
                fcListAdd(b->c, b->doc->converters, conv);
            }
        }
    }
}

/* ---- elements ---- */
static int fmbCountNotContextMenu(FcList* children) { return fmCountNotContextMenu(children); }

/* ---- property elements: `<Owner.Member>` inside an element ---- */
/* is the class of `d` the class of `base`, or derived from it (the elements without a class - parts of the table - only when they are the same) */
static bool fmbDerivesFrom(const FmbCtx* b, const FmElementDef* d, const char* cls) {
    if (!b->st || !d->cls[0]) return false;
    return fmdIsA(b->st, fdxClassGet(b->st->index, d->cls), cls);
}
static bool fmbDerives(const FmbCtx* b, const FmElementDef* d, const FmElementDef* base) {
    if (d == base) return true;
    if (!b->st || !d->cls[0] || !base->cls[0]) return fmIEq(d->tag, base->tag);
    return fmbDerivesFrom(b, d, base->cls);
}
/* the text between the tags of a node (text and CDATA, in their order) */
static const char* fmbNodeText(FcCtx* c, const FcXNode* node) {
    FcBuf buf = {0};
    int i;
    fcBufStr(&buf, "");
    for (i = 0; i < node->nodes->count; i++) {
        const FcXNode* part = (const FcXNode*)node->nodes->items[i];
        if (part->kind == FCX_TEXT || part->kind == FCX_CDATA) fcBufStr(&buf, part->text);
    }
    return fcBufDone(c, &buf);
}
/* can a member of this kind hold an object that is made from an element (not a number, a text, a colour of the table's kinds, ...: those are written as text) */
static bool fmbHoldsObject(const FmPropDef* p) {
    switch (p->kind) {
        case PK_Collection: case PK_Any: case PK_Code: case PK_Parse: case PK_Color: case PK_Pen: return true;
        default: return false;
    }
}

static void fmbReadElement(FmbCtx* b, const FcXNode* node, FcList* into, const FmElementDef* parent);

/* `<Owner.Member>text</Owner.Member>` is `Member="text"` (for a value too big for an attribute: a long text, a binding with many parts);
 * `<Owner.Member><local:Thing/></Owner.Member>` gives the member an object made from the element - or, for a member of type List<T>, adds each element to the list.
 * `Owner` is the element or a class it derives from. The elements inside are bound like any, and checked against the type of the member. */
static void fmbReadPropertyElement(FmbCtx* b, const FcXNode* node, FmElement* element, const FmElementDef* def) {
    FcCtx* c = b->c;
    const FmPropDef* property = NULL;
    const char* dot = strrchr(node->local, '.');
    FcList* attrs = fmXAttrs(c, node);
    FcList* children = fmXElements(c, node);
    const char* text;
    const char* member;
    int i, k, mode;
    if (!node->prefix[0] && (property = fmProperty(def, node->local)) != NULL) {
        /* an attached property written as an element (`<Grid.Row>2</Grid.Row>`): its name is the whole tag */
    } else {
        const char* ownerLocal = fcStrN(c, node->local, (size_t)(dot - node->local));
        const FmElementDef* owner;
        FcXNode ownerNode = *node;
        member = dot + 1;
        if (!ownerLocal[0] || !member[0]) { fmbPN(b, FMB_E_MEMBER, node, fcFmt(c, "'%s' is no property element: it is written Owner.Member.", node->name)); return; }
        ownerNode.local = ownerLocal;
        ownerNode.name = node->prefix[0] ? fcFmt(c, "%s:%s", node->prefix, ownerLocal) : ownerLocal;
        owner = fmbResolve(b, &ownerNode, NULL);
        if (!owner) return;
        if (!fmbDerives(b, def, owner)) {
            fmbPN(b, FMB_E_MEMBER, node, fcFmt(c, "'%s' is a property of '%s', not of '%s'.", node->name, ownerNode.name, def->tag));
            return;
        }
        property = fmProperty(def, member);
        if (!property) {
            FcList* names = fcListNew(c);
            for (k = 0; k < def->properties->count; k++) fcListAdd(c, names, (void*)((const FmPropDef*)def->properties->items[k])->name);
            fmbPN(b, FMB_E_MEMBER, node, fmbWithHint(c, fcFmt(c, "'%s' has no property '%s'.", ownerNode.name, member), fmbNearest(member, names)));
            return;
        }
    }
    if (attrs->count > 0) {
        const FcXAttr* a = (const FcXAttr*)attrs->items[0];
        fmbP(b, FMB_E_MEMBER, a->line, a->pos, fcFmt(c, "A property element has no attributes ('%s' has '%s').", node->name, a->name));
    }
    {
        bool twice = fmFind(element, property->name) != NULL;
        for (i = 0; i < element->children->count && !twice; i++) if (((const FmElement*)element->children->items[i])->via == property) twice = true;
        if (twice) { fmbPN(b, FMB_E_MEMBER, node, fcFmt(c, "'%s' is given twice (as an attribute or as another property element).", property->name)); return; }
    }
    text = fmTrim(c, fmbNodeText(c, node));
    if (children->count > 0 && text[0]) { fmbPN(b, FMB_E_MEMBER_CONTENT, node, fcFmt(c, "'%s' contains text and elements: write a value or the elements.", node->name)); return; }
    if (children->count == 0) {
        FmValue* value;
        FmAttr* at;
        if (!text[0]) { fmbPN(b, FMB_E_MEMBER_CONTENT, node, fcFmt(c, "'%s' is empty: write the value, or the element that it is.", node->name)); return; }
        value = fmbReadValue(b, text, node->line, node->pos);
        if (!value) return;
        at = fmAttr(c, property->name, value, node->line);
        at->col = node->pos;
        at->prop = property;
        fcListAdd(c, element->attributes, at);
        return;
    }
    if (!fmbHoldsObject(property)) {
        fmbPN(b, FMB_E_MEMBER_CONTENT, node, fcFmt(c, "'%s' is a value written as text; it holds no element (write %s=\"...\" or text inside the tags).", property->name, property->name));
        return;
    }
    mode = property->itemType ? FM_VIA_ADD : property->method ? FM_VIA_CALL : FM_VIA_ASSIGN;
    if (mode != FM_VIA_ADD && children->count > 1) {
        fmbPN(b, FMB_E_MEMBER_CONTENT, (const FcXNode*)children->items[1], fcFmt(c, "'%s' takes one element%s.", node->name, property->kind == PK_Collection || property->kind == PK_Any ? "" : " (an object, not a list)"));
        return;
    }
    for (i = 0; i < children->count; i++) {
        const FcXNode* child = (const FcXNode*)children->items[i];
        FcList* made = fcListNew(c);
        const char* want = property->itemType ? property->itemType : property->typeName;
        fmbReadElement(b, child, made, NULL);
        for (k = 0; k < made->count; k++) {
            FmElement* e = (FmElement*)made->items[k];
            const FdxClass* wantClass = want && b->st && strcmp(want, "any") != 0 ? fdxClassGet(b->st->index, want) : NULL;
            if (wantClass && wantClass->kind == FDX_CLASS && e->def && e->def->cls[0] && !fmbDerivesFrom(b, e->def, wantClass->name)) {
                fmbPN(b, FMB_E_MEMBER_CONTENT, child, fcFmt(c, "'%s' is no %s: '%s' takes %s.", child->name, wantClass->name, node->name, property->itemType ? fcFmt(c, "elements of %s", wantClass->name) : fcFmt(c, "an object of %s", wantClass->name)));
                continue;
            }
            e->via = property;
            e->viaMode = mode;
            fcListAdd(c, element->children, e);
        }
    }
}

static void fmbReadElement(FmbCtx* b, const FcXNode* node, FcList* into, const FmElementDef* parent) {
    FcCtx* c = b->c;
    const FmElementDef* def;
    if (strchr(node->local, '.')) {
        fmbPN(b, FMB_E_MEMBER, node, fcFmt(c, "'%s' is a property element: it belongs inside the element that has the property (<Owner.Member> as a child of Owner).", node->name));
        return;
    }
    def = fmbResolve(b, node, parent);
    FmElement* element;
    FcList* attrs;
    FcList* children;
    int i, k;
    if (!def) return;
    if (fmIsPart(def)) {
        bool inside = false;
        if (parent) for (k = 0; def->partOf[k]; k++) if (strcmp(def->partOf[k], parent->tag) == 0 || (strcmp(def->partOf[k], "*") == 0 && !fmIsPart(parent))) inside = true;
        if (!inside) {
            if (strcmp(def->partOf[0], "*") == 0) fmbPN(b, FMB_E_PART, node, fcFmt(c, "'%s' can only be inside an element of the interface.", def->tag));
            else fmbPN(b, FMB_E_PART, node, fcFmt(c, "'%s' can only be inside %s.", def->tag, fmJoinTags(c, def->partOf, " or ")));
            return;
        }
    }
    if (!fmIsPart(def) && parent && parent->children == CM_Parts) {
        fmbPN(b, FMB_E_PART, node, fcFmt(c, "'%s' can only contain %s, not '%s'.", parent->tag, fmJoinTags(c, parent->partTags, ", "), def->tag));
        return;
    }

    element = fmElement(c, def->tag, node->line);
    element->col = node->pos;
    element->def = def;
    attrs = fmXAttrs(c, node);
    for (i = 0; i < attrs->count; i++) {
        const FcXAttr* attribute = (const FcXAttr*)attrs->items[i];
        const char* name = attribute->local;
        int line = attribute->line, col = attribute->pos;
        const FmEventDef* eventDef;
        const FmPropDef* property;
        if (node == b->rootNode && (strcmp(attribute->ns, FM_NAMESPACE_PREFIX_URI) == 0 || (!attribute->prefix[0] && (fmIEq(name, "Class") || fmIEq(name, "Base") || fmIEq(name, "namespace") || fmIEq(name, "Binding") || fmIEq(name, "DataType"))))) continue;   /* (the document's, read above) */
        if (attribute->prefix[0]) {
            fmbP(b, FMB_E_ATTRIBUTE, line, col, fcFmt(c, "'%s' has no attribute '%s'.", def->tag, attribute->name));
            continue;
        }
        if (node == b->rootNode && fmIEq(name, "name")) {
            fmbP(b, FMB_E_NAME, line, col, "The root is the object itself: it has no name (Name=\"...\" is for the elements inside it).");
        } else if (fmIEq(name, "name")) {
            if (!fmbSwitch(b, attribute, NULL, NULL)) continue;
            if (!fmIsIdentifier(attribute->value)) fmbP(b, FMB_E_NAME, line, col, fcFmt(c, "'%s' is not a valid name.", attribute->value));
            else element->name = attribute->value;
        } else if ((eventDef = fmEvent(def, name)) != NULL) {
            if (!fmbSwitch(b, attribute, NULL, eventDef)) continue;
            fmbReadHandler(b, element, attribute, eventDef);
        } else if ((property = fmProperty(def, name)) != NULL) {
            FmValue* value = fmbSwitch(b, attribute, property, NULL) ? fmbReadValue(b, attribute->value, line, col) : NULL;
            if (value) {
                FmAttr* at = fmAttr(c, property->name, value, line);
                at->col = col;
                at->prop = property;
                fcListAdd(c, element->attributes, at);
            }
        } else {
            const char* renamed = fmRenamedAttribute(name);
            if (renamed && fmProperty(def, renamed)) fmbP(b, FMB_E_RENAMED, line, col, fcFmt(c, "'%s' is now called '%s'.", name, renamed));
            else {
                FcList* names = fcListNew(c);
                for (k = 0; k < def->properties->count; k++) fcListAdd(c, names, (void*)((const FmPropDef*)def->properties->items[k])->name);
                for (k = 0; k < def->events->count; k++) fcListAdd(c, names, (void*)((const FmEventDef*)def->events->items[k])->name);
                fcListAdd(c, names, (void*)"Name");
                fmbP(b, FMB_E_ATTRIBUTE, line, col, fmbWithHint(c, fcFmt(c, "'%s' has no attribute '%s'.", def->tag, name), fmbNearest(name, names)));
            }
        }
    }

    /* a FlowPanel: its text and its elements in their order - every piece of text between the elements is a Run (spaces folded to one) */
    if (strcmp(def->tag, "FlowPanel") == 0) {
        const FmElementDef* runDef = fmbFindTag(b, "Run");
        for (i = 0; i < node->nodes->count; i++) {
            const FcXNode* part = (const FcXNode*)node->nodes->items[i];
            if (part->kind == FCX_TEXT || part->kind == FCX_CDATA) {
                const char* folded = fmFoldSpace(c, part->text);
                FmElement* run;
                if (folded[0] == 0 || (strcmp(folded, " ") == 0 && (part->index == 0 || part->index == node->nodes->count - 1))) continue;
                run = fmElement(c, "Run", node->line);
                run->col = node->pos;
                run->def = runDef;
                {
                    FmAttr* at = fmAttr(c, "Text", fmValue(c, FM_LITERAL, folded), node->line);
                    at->col = node->pos;
                    at->prop = runDef ? fmProperty(runDef, "Text") : NULL;
                    fcListAdd(c, run->attributes, at);
                }
                fcListAdd(c, element->children, run);
            } else if (part->kind == FCX_ELEMENT) {
                if (strchr(part->local, '.')) fmbReadPropertyElement(b, part, element, def);
                else fmbReadElement(b, part, element->children, def);
            }
        }
        fcListAdd(c, into, element);
        return;
    }

    /* the text between the tags is the text of the element: <Button>OK</Button> */
    {
        FcBuf buf = {0};
        const char* content;
        fcBufStr(&buf, "");
        for (i = 0; i < node->nodes->count; i++) {
            const FcXNode* part = (const FcXNode*)node->nodes->items[i];
            if (part->kind == FCX_TEXT || part->kind == FCX_CDATA) fcBufStr(&buf, part->text);
        }
        content = fmTrim(c, fcBufDone(c, &buf));
        if (content[0]) {
            /* the text goes to `Text`, else to the [Content] member of type string */
            const FmPropDef* textProp = fmProperty(def, "Text");
            if (!textProp) textProp = def->textProp;
            if (!textProp) fmbPN(b, FMB_E_TEXT, node, fcFmt(c, "'%s' cannot have text content.", def->tag));
            else if (fmFind(element, textProp->name)) fmbPN(b, FMB_E_TEXT, node, "The text is given twice (attribute and content).");
            else {
                FmValue* v = fmbReadValue(b, fmFoldSpace(c, content), node->line, node->pos);
                FmAttr* at = fmAttr(c, textProp->name, v ? v : fmValue(c, FM_LITERAL, content), node->line);
                at->col = node->pos;
                at->prop = textProp;
                fcListAdd(c, element->attributes, at);
            }
        }
    }

    children = fmXElements(c, node);
    for (i = 0; i < children->count; i++) {
        const FcXNode* child = (const FcXNode*)children->items[i];
        if (node == b->rootNode && !child->prefix[0] && fmIEq(child->local, "Resources")) { fmbReadResources(b, child); continue; }
        if (strchr(child->local, '.')) { fmbReadPropertyElement(b, child, element, def); continue; }
        if (fmIsContextMenuTag(child->local) && !child->prefix[0] && !fmIsPart(def)) { fmbReadElement(b, child, element->children, def); continue; }
        if (def->children == CM_None) {
            fmbPN(b, FMB_E_CHILDREN, child, fcFmt(c, "'%s' cannot contain elements.", def->tag));
            continue;
        }
        if (def->maxChildren > 0 && fmbCountNotContextMenu(element->children) >= def->maxChildren) {
            fmbPN(b, FMB_E_CHILDREN, child, fcFmt(c, "'%s' contains at most %d elements.", def->tag, def->maxChildren));
            continue;
        }
        if (def->children == CM_Single && fmbCountNotContextMenu(element->children) >= 1) {
            fmbPN(b, FMB_E_CHILDREN, child, fcFmt(c, "'%s' contains only one element.", def->tag));
            continue;
        }
        fmbReadElement(b, child, element->children, def);
    }
    fcListAdd(c, into, element);
}

/* ---- the document ---- */
static int fmbReadSize(FmbCtx* b, const FcXAttr* attribute, int fallback) {
    int n;
    if (fmTryParseInt(attribute->value, &n) && n > 0) return n;
    fmbP(b, FMB_E_SIZE, attribute->line, attribute->pos, fcFmt(b->c, "'%s' must be a positive whole number, not '%s'.", attribute->local, attribute->value));
    return fallback;
}

/* does a tag of the document carry a prefix (the markup of a project needs the classes of the project for it) */
static bool fmbUsesPrefix(const FcXNode* x) {
    int i;
    if (x->prefix[0]) return true;
    /* a DataType names a class of the project too: the sources of the project are needed to look it up */
    for (i = 0; i < x->attrs->count; i++) {
        const FcXAttr* a = (const FcXAttr*)x->attrs->items[i];
        if (!a->nsDecl && !a->prefix[0] && fmIEq(a->local, "DataType") && !fmIsBlank(a->value)) return true;
    }
    for (i = 0; i < x->nodes->count; i++) {
        const FcXNode* ch = (const FcXNode*)x->nodes->items[i];
        if (ch->kind == FCX_ELEMENT && fmbUsesPrefix(ch)) return true;
    }
    return false;
}

/* the classes that the markup root `start` (the class it generates) leads to: its bases, and what the markup of a generated class puts inside; a way back to `start` is a cycle (a control that contains
 * itself would be created without end, one that derives from itself cannot be compiled). Code classes lead to their bases only - what they create in code is not seen. */
static bool fmbCycleWalk(FmbCtx* b, const FdxClass* start, const FdxClass* k, FcList* path, FcList* seen) {
    FcList* next = fcListNew(b->c);
    int i;
    for (i = 0; i < k->bases->count; i++) fcListAdd(b->c, next, (void*)fdxQualified(b->st->index, k, (const char*)k->bases->items[i]));
    if (k->generated && k->uses) for (i = 0; i < k->uses->count; i++) fcListAdd(b->c, next, k->uses->items[i]);
    for (i = 0; i < next->count; i++) {
        const char* name = (const char*)next->items[i];
        const FdxClass* n = fdxClassGet(b->st->index, name);
        if (!n) continue;
        if (n == start) { fcListAdd(b->c, path, (void*)name); return true; }
        if (fcListHasStr(seen, name)) continue;
        fcListAdd(b->c, seen, (void*)name);
        fcListAdd(b->c, path, (void*)name);
        if (fmbCycleWalk(b, start, n, path, seen)) return true;
        path->count--;
    }
    return false;
}
static void fmbCheckCycle(FmbCtx* b, const FcXNode* root, const char* generated) {
    const FdxClass* start;
    FcList* path;
    FcList* seen;
    FcBuf text = {0};
    int i;
    if (!b->st || !generated) return;
    start = fdxClassGet(b->st->index, generated);
    if (!start) return;
    path = fcListNew(b->c);
    seen = fcListNew(b->c);
    fcListAdd(b->c, path, (void*)generated);
    if (!fmbCycleWalk(b, start, start, path, seen)) return;
    fcBufStr(&text, "");
    for (i = 0; i < path->count; i++) fcBufFmt(&text, "%s%s", i ? " -> " : "", (const char*)path->items[i]);
    fmbPN(b, FMB_E_CYCLE, root, fcFmt(b->c, "'%s' contains itself or derives from itself: %s.", generated, fcBufDone(b->c, &text)));
}

static void fmbValidate(FmbCtx* b);
static int fmbCmpDiag(const void* x, const void* y) {
    const FmDiag* p = *(const FmDiag* const*)x;
    const FmDiag* q = *(const FmDiag* const*)y;
    if (p->line != q->line) return p->line - q->line;
    return p->col - q->col;
}

/* Bind: the text of a markup file as a document. Never throws: the problems are in document->diagnostics, with codes and places. */
static FmDocument* fmbBind(FcCtx* c, const uint16_t* source, int length) {
    FmbCtx bind, *b = &bind;
    FmScope* scope = (FmScope*)fcAlloc(c, sizeof *scope);
    FmpDoc* parsed = fmpParse(c, source, length);
    FcXNode* root;
    FmRootKind kind;
    const char* className = NULL;
    const char* baseName = NULL;
    const char* title = NULL;
    int width = 640, height = 480, binding = 0;
    const char* dataTypeText = NULL;
    int dataTypeLine = 0, dataTypeCol = 0;
    FcList* rootAttributes = fcListNew(c);
    FcList* attrs;
    FcList* children;
    FmDocument* document = fmDocument(c);
    const FmSchema* schema = fmSchema(c);
    const FmElementDef* rootDef;
    int i;
    memset(b, 0, sizeof *b);
    b->c = c;
    b->doc = document;
    b->scope = scope;
    b->problems = fcListNew(c);
    scope->boundPrefixes = fcListNew(c);
    scope->boundValues = fcListNew(c);
    if (fmdMarkupSourcesMissing(c)) {
        /* no schema, no binding: the one problem is the missing sources (not the "unknown element" of every tag) */
        fmbP(b, FMB_E_SOURCES, 1, 1, fmdMissingMessage(c));
        document->kind = FM_WINDOW;
        document->diagnostics = b->problems;
        return document;
    }
    for (i = 0; i < parsed->problems->count; i++) {
        const FmpProblem* p = (const FmpProblem*)parsed->problems->items[i];
        fmbP(b, p->code, p->line, p->col, p->message);
    }
    root = fmpToXmlLoose(c, parsed);
    if (!root) {
        document->kind = FM_WINDOW;
        document->diagnostics = b->problems;
        return document;
    }
    /* the schema: the packages', or - when a tag has a prefix and the project hands in its sources - the one that has the classes of the project too */
    if (fmbContext && fmbContext->count > 0 && fmbUsesPrefix(root)) {
        FmdState* st = fmdProjectState(c, fmbContext);
        if (st) schema = &st->schema;
    }
    b->schema = schema;
    b->st = (FmdState*)schema->derived;

    /* `Window` and `View` are the reserved roots (a window with its framebuffer, a panel); any other root is an element and the generated class derives from its class (phase 5) */
    kind = root->prefix[0] ? FM_ELEMENT : fmIEq(root->local, "View") ? FM_VIEW : fmIEq(root->local, "Window") ? FM_WINDOW : FM_ELEMENT;
    rootDef = kind == FM_WINDOW ? schema->windowRoot : kind == FM_VIEW ? schema->viewRoot : NULL;
    if (kind == FM_ELEMENT) b->rootNode = root;

    attrs = fmXAttrs(c, root);
    for (i = 0; i < attrs->count; i++) {
        const FcXAttr* attribute = (const FcXAttr*)attrs->items[i];
        const char* name = attribute->local;
        int line = attribute->line, col = attribute->pos;
        const char* lower;
        const FmPropDef* rootProperty = NULL;
        const FmEventDef* rootEvent = rootDef && !attribute->prefix[0] ? fmEvent(rootDef, name) : NULL;
        if (rootEvent) {   /* OnClosing="Leave": an event of the window or the view itself */
            if (!fmbSwitch(b, attribute, NULL, rootEvent)) continue;
            if (!document->rootEvents) {
                document->rootEvents = fmElement(c, rootDef->tag, root->line);
                document->rootEvents->col = root->pos;
                document->rootEvents->def = rootDef;
            }
            fmbReadHandler(b, document->rootEvents, attribute, rootEvent);
            continue;
        }
        if (attribute->bare) {   /* (of the document itself only the properties of the root of a window can be a switch: Resizable, UIRoot.ShowTitleBar) */
            static const char* const own[] = { "Class", "Base", "namespace", "Binding", "DataType", "Title", "Width", "Height", NULL };
            bool mine = strcmp(attribute->prefix, "namespace") == 0;
            int k;
            for (k = 0; !mine && !attribute->prefix[0] && own[k] && k < (kind == FM_ELEMENT ? 5 : 8); k++) if (fmIEq(name, own[k])) mine = true;
            if (!mine && kind == FM_WINDOW && !attribute->prefix[0]) rootProperty = fmRootProperty(name);
            if ((mine || rootProperty) && !fmbSwitch(b, attribute, rootProperty, NULL)) continue;
        }
        if (strcmp(attribute->ns, FM_NAMESPACE_PREFIX_URI) == 0 && strcmp(attribute->prefix, "namespace") == 0) {
            /* namespace:prefix="Name.Space": binds another namespace */
            const char* bound = fmTrim(c, attribute->value);
            if (strcmp(name, "local") == 0) fmbP(b, FMB_E_NAMESPACE, line, col, "The prefix 'local' is the namespace of the markup (namespace=\"...\"); bind another one under another prefix.");
            else if (!fmIsDottedName(bound)) fmbP(b, FMB_E_NAMESPACE, line, col, fcFmt(c, "'%s' is not a valid namespace name.", bound));
            else fmScopeBind(c, scope, name, bound);
            continue;
        }
        if (attribute->prefix[0]) {
            if (kind != FM_ELEMENT) fmbP(b, FMB_E_ROOT_ATTRIBUTE, line, col, fcFmt(c, "'%s' has no attribute '%s'.", root->local, attribute->name));
            continue;
        }
        lower = fmToLower(c, name);
        if (strcmp(lower, "namespace") == 0) {
            if (!fmIsDottedName(fmTrim(c, attribute->value))) fmbP(b, FMB_E_NAMESPACE, line, col, fcFmt(c, "'%s' is not a valid namespace name.", attribute->value));
            else scope->own = fmTrim(c, attribute->value);
        } else if (strcmp(lower, "class") == 0) className = attribute->value;
        else if (strcmp(lower, "base") == 0) baseName = attribute->value;
        else if (strcmp(lower, "binding") == 0) {
            /* Binding="lax|strict": how a converter of a class (Parse/TryParse) treats a text it cannot read (the default is the one of the project: settings.markupBinding, else typeChecking) */
            const char* mode = fmToLower(c, fmTrim(c, attribute->value));
            if (strcmp(mode, "lax") == 0) binding = 1;
            else if (strcmp(mode, "strict") == 0) binding = 2;
            else fmbP(b, FMB_E_VALUE, line, col, fcFmt(c, "'%s' is not a binding mode (Binding needs lax or strict).", attribute->value));
        }
        else if (strcmp(lower, "datatype") == 0) { dataTypeText = attribute->value; dataTypeLine = line; dataTypeCol = col; }   /* DataType="local:Person": resolved below, when all prefixes are bound */
        else if (kind == FM_ELEMENT) continue;   /* (the attributes of the element: read with it, below) */
        else if (strcmp(lower, "title") == 0 && kind == FM_WINDOW) title = attribute->value;
        else if (strcmp(lower, "width") == 0) width = fmbReadSize(b, attribute, width);
        else if (strcmp(lower, "height") == 0) height = fmbReadSize(b, attribute, height);
        else if (kind == FM_WINDOW && (rootProperty = fmRootProperty(name)) != NULL) {
            /* UIRoot.WindowBackdrop="Acrylic": a property of the UI root of the window */
            FmValue* rootValue = fmbReadValue(b, attribute->value, line, col);
            if (rootValue && (rootValue->kind == FM_BINDING || rootValue->kind == FM_TEMPLATEBINDING)) fmbP(b, FMB_E_BINDING, line, col, fcFmt(c, "'%s' cannot be bound.", rootProperty->name));
            else if (rootValue) {
                FmAttr* at = fmAttr(c, rootProperty->name, rootValue, line);
                at->col = col;
                at->prop = rootProperty;
                fmbCheckValue(b, rootProperty, rootValue, line, col);
                fcListAdd(c, rootAttributes, at);
            }
        } else {
            FcList* names = fcListNew(c);
            size_t k;
            fcListAdd(c, names, (void*)"Class"); fcListAdd(c, names, (void*)"Base"); fcListAdd(c, names, (void*)"namespace"); fcListAdd(c, names, (void*)"Binding"); fcListAdd(c, names, (void*)"DataType"); fcListAdd(c, names, (void*)"Width"); fcListAdd(c, names, (void*)"Height");
            if (kind == FM_WINDOW) {
                fcListAdd(c, names, (void*)"Title");
                fcListAdd(c, names, (void*)"AutoSize"); fcListAdd(c, names, (void*)"Resizable"); fcListAdd(c, names, (void*)"MinWidth"); fcListAdd(c, names, (void*)"MinHeight"); fcListAdd(c, names, (void*)"MaxWidth"); fcListAdd(c, names, (void*)"MaxHeight");
                if (b->st) { for (k = 0; k < (size_t)b->st->roots->count; k++) fcListAdd(c, names, (void*)((const FmPropDef*)b->st->roots->items[k])->name); }
                if (fmIEq(name, "OnTick")) { fmbP(b, FMB_E_ROOT_ATTRIBUTE, line, col, "'Window' has no attribute 'OnTick': the class of the window has the method OnTick() - override it in the code-behind."); continue; }
            }
            for (k = 0; k < (size_t)rootDef->events->count; k++) fcListAdd(c, names, (void*)((const FmEventDef*)rootDef->events->items[k])->name);
            fmbP(b, FMB_E_ROOT_ATTRIBUTE, line, col, fmbWithHint(c, fcFmt(c, "'%s' has no attribute '%s'.", root->local, name), fmbNearest(name, names)));
        }
    }

    if (fmIsBlank(className)) {
        fmbPN(b, FMB_E_CLASS, root, fcFmt(c, "'%s' needs the attribute Class=\"...\": the class of the code-behind.", root->local));
        className = "Ui";
    } else if (!fmIsIdentifier(className)) fmbPN(b, FMB_E_CLASS, root, fcFmt(c, "'%s' is not a valid class name.", className));

    if (fmIsBlank(baseName)) baseName = fcFmt(c, "%sBase", className);
    else if (!fmIsIdentifier(baseName)) fmbPN(b, FMB_E_CLASS, root, fcFmt(c, "'%s' is not a valid class name.", baseName));

    document->kind = kind;
    document->binding = binding;
    document->className = className;
    document->baseName = baseName;
    document->title = title ? title : className;
    document->width = width;
    document->height = height;
    document->ns = scope->own;
    for (i = 0; i < scope->boundPrefixes->count; i++) { fcListAdd(c, document->nsPrefixes, scope->boundPrefixes->items[i]); fcListAdd(c, document->nsValues, scope->boundValues->items[i]); }
    for (i = 0; i < rootAttributes->count; i++) fcListAdd(c, document->rootAttributes, rootAttributes->items[i]);
    /* a namespace of the framework that the root binds is an import of the generated code (the markup says which packages it uses; the generator brings the `#import`) */
    for (i = 0; i < scope->boundValues->count; i++) {
        const char* package = fmdNamespacePackage(b->st, (const char*)scope->boundValues->items[i]);
        int k;
        bool seen = false;
        if (!package) continue;
        for (k = 0; k < document->imports->count; k++) if (strcmp((const char*)document->imports->items[k], package) == 0) seen = true;
        if (!seen) fcListAdd(c, document->imports, (void*)package);
    }

    if (dataTypeText) {
        document->dataTypeText = dataTypeText;
        b->dataClass = fmbDataClassOf(b, dataTypeText, dataTypeLine, dataTypeCol, &document->dataType);
    }

    if (kind == FM_ELEMENT) {
        /* the root is an element: read like any (its attributes, its children - in `Resources` the resources - and the content rule of its class); it is the one element of the document */
        fmbReadElement(b, root, document->children, NULL);
        if (document->children->count == 1) {
            FmElement* rootElement = (FmElement*)document->children->items[0];
            document->root = rootElement;
            fmbCheckCycle(b, root, scope->own ? fcFmt(c, "%s.%s", scope->own, baseName) : baseName);
            if (rootElement->def && (fmIsPart(rootElement->def) || !rootElement->def->cls[0]))
                fmbPN(b, FMB_E_ROOT, root, fcFmt(c, "'%s' is a part of another element and cannot be the root (a window, a view or an element that stands for itself).", root->name));
        }
    } else {
        children = fmXElements(c, root);
        for (i = 0; i < children->count; i++) {
            const FcXNode* child = (const FcXNode*)children->items[i];
            if (!child->prefix[0] && fmIEq(child->local, "Resources")) fmbReadResources(b, child);
            else fmbReadElement(b, child, document->children, NULL);
        }
    }

    fmbValidate(b);
    if (b->problems->count > 1) qsort(b->problems->items, (size_t)b->problems->count, sizeof(void*), fmbCmpDiag);
    document->diagnostics = b->problems;
    return document;
}

/* ---- Validate: unique names, references, the rules of the templates ---- */
static bool fmbHasConverter(const FmDocument* d, const char* key) { return fmHasConverter(d, key); }

static void fmbCheckConverter(FmbCtx* b, const FmValue* binding, int line, int col) {
    if (binding->converter && !fmbHasConverter(b->doc, binding->converter) && !fmBuiltInConverter(binding->converter))
        fmbP(b, FMB_E_REFERENCE, line, col, fcFmt(b->c, "Unknown converter '%s' (declare it in <Resources>, or use one of: %s).", binding->converter, fmBuiltInConverterKeys));
}
static void fmbCheckReference(FmbCtx* b, const FmPropDef* property, const char* text, int line, int col) {
    FmDocument* document = b->doc;
    const char* key = fmTrim(b->c, text);
    int i;
    bool found;
    if (!property) return;
    if (property->kind == PK_StyleRef && !fmStyleByKey(document, key)) fmbP(b, FMB_E_REFERENCE, line, col, fcFmt(b->c, "Unknown style '%s' (give a <Style Key=\"...\"> in the Resources).", key));
    if (property->kind == PK_TemplateRef) {
        found = false;
        for (i = 0; i < document->templates->count; i++) if (strcmp(((FmTemplate*)document->templates->items[i])->key, key) == 0) found = true;
        if (!found) fmbP(b, FMB_E_REFERENCE, line, col, fcFmt(b->c, "Unknown template '%s' (give a <ControlTemplate Key=\"...\"> in the Resources).", key));
    }
    if (property->kind == PK_DataTemplateRef) {
        found = false;
        for (i = 0; i < document->dataTemplates->count; i++) if (strcmp(((FmDataTemplate*)document->dataTemplates->items[i])->key, key) == 0) found = true;
        if (!found) fmbP(b, FMB_E_REFERENCE, line, col, fcFmt(b->c, "Unknown data template '%s' (give a <DataTemplate Key=\"...\"> in the Resources).", key));
    }
    if (property->kind == PK_ViewRef) {
        found = false;
        for (i = 0; i < document->views->count; i++) if (strcmp(((FmView*)document->views->items[i])->key, key) == 0) found = true;
        if (!found) fmbP(b, FMB_E_REFERENCE, line, col, fcFmt(b->c, "Unknown view '%s' (give a <CollectionView Key=\"...\"> in the Resources).", key));
    }
}

/* the attributes of an element: references, kinds, the conversion of the plain texts, bindings where they can be */
static void fmbCheckAttributesOf(FmbCtx* b, FmElement* element, bool inDataTemplate) {
    FcCtx* c = b->c;
    int k;
    for (k = 0; k < element->attributes->count; k++) {
        FmAttr* attribute = (FmAttr*)element->attributes->items[k];
        const FmPropDef* property = attribute->prop ? attribute->prop : fmProperty(element->def, attribute->name);
        int before = b->problems->count;
        if (attribute->value->kind == FM_LITERAL) fmbCheckReference(b, property, attribute->value->text, attribute->line, attribute->col);
        if (b->problems->count == before) fmbCheckValue(b, property, attribute->value, attribute->line, attribute->col);
        else if (property) {
            /* (only the kind checks: the key is wrong, the text of the kind is not to be tested) */
        }
        if (attribute->value->kind == FM_BINDING && property && (property->method || element->def->cls[0] == 0))
            fmbP(b, FMB_E_BINDING, attribute->line, attribute->col, fcFmt(c, "'%s' of '%s' cannot be bound.", attribute->name, element->def->tag));
    }
    (void)inDataTemplate;
}

/* the value a trigger waits for: one of the property (`Value="5cm"` of a length) */
static void fmbCheckCondition(FmbCtx* b, const FmCondition* cond, const FmElementDef* def) {
    const FmPropDef* property = def && !cond->source && cond->property ? fmProperty(def, cond->property) : NULL;
    if (property && !property->method && cond->value && cond->value->kind == FM_LITERAL && (property->kind == PK_Int || property->kind == PK_Number || property->kind == PK_Any))
        fmbCheckValue(b, property, cond->value, cond->line, cond->col);
}

static void fmbValidateResources(FmbCtx* b) {
    FmDocument* document = b->doc;
    FcCtx* c = b->c;
    FcList* keys = fcListNew(c);
    FcList* implicitTargets = fcListNew(c);
    FcList* all;
    int i, k, m;
    for (i = 0; i < document->views->count; i++) {
        FmView* view = (FmView*)document->views->items[i];
        for (k = 0; k < view->element->attributes->count; k++) {
            FmAttr* attribute = (FmAttr*)view->element->attributes->items[k];
            if (attribute->value->kind != FM_BINDING) continue;
            if (attribute->value->path[0] == 0) fmbP(b, FMB_E_BINDING, attribute->line, attribute->col, "A binding needs a path like Name or Player.Hp.");
            fmbCheckConverter(b, attribute->value, attribute->line, attribute->col);
        }
    }
    {
        /* the keys of styles, templates, data templates and views share one namespace */
        struct { FcList* list; int kind; } groups[4] = { { document->styles, 0 }, { document->templates, 1 }, { document->dataTemplates, 2 }, { document->views, 3 } };
        int g;
        for (g = 0; g < 4; g++)
            for (i = 0; i < groups[g].list->count; i++) {
                void* x = groups[g].list->items[i];
                const char* key = g == 0 ? ((FmStyle*)x)->key : g == 1 ? ((FmTemplate*)x)->key : g == 2 ? ((FmDataTemplate*)x)->key : ((FmView*)x)->key;
                int line = g == 0 ? ((FmStyle*)x)->line : g == 1 ? ((FmTemplate*)x)->line : g == 2 ? ((FmDataTemplate*)x)->line : ((FmView*)x)->line;
                int col = g == 0 ? ((FmStyle*)x)->col : g == 1 ? ((FmTemplate*)x)->col : g == 2 ? ((FmDataTemplate*)x)->col : ((FmView*)x)->col;
                if (!key) continue;
                if (fcListHasStr(keys, key)) fmbP(b, FMB_E_RESOURCE, line, col, fcFmt(c, "The key '%s' of a style or template is used twice.", key));
                else fcListAdd(c, keys, (void*)key);
            }
    }
    for (i = 0; i < document->styles->count; i++) {
        FmStyle* style = (FmStyle*)document->styles->items[i];
        if (!style->key) {
            if (fcListHasStr(implicitTargets, style->target)) fmbP(b, FMB_E_STYLE, style->line, style->col, fcFmt(c, "There are two styles without a key for '%s'.", style->target));
            else fcListAdd(c, implicitTargets, (void*)style->target);
        }
        if (style->basedOn) {
            FmStyle* based = fmStyleByKey(document, style->basedOn);
            if (!based) fmbP(b, FMB_E_STYLE, style->line, style->col, fcFmt(c, "The style 'BasedOn=\"%s\"' does not exist (it needs a key).", style->basedOn));
            else {
                /* a cycle of basedOn */
                FcList* seen = fcListNew(c);
                FmStyle* next;
                fcListAdd(c, seen, style);
                for (next = based; next; next = next->basedOn ? fmStyleByKey(document, next->basedOn) : NULL) {
                    bool dup = false;
                    for (k = 0; k < seen->count; k++) if (seen->items[k] == next) dup = true;
                    if (dup) { fmbP(b, FMB_E_STYLE, style->line, style->col, fcFmt(c, "The styles '%s' and '%s' are based on each other.", style->key ? style->key : "", style->basedOn)); break; }
                    fcListAdd(c, seen, next);
                }
            }
        }
    }

    /* references from the attributes */
    all = fmAllElements(c, document);
    {
        FcList* t = fmTemplateElements(c, document);
        FcList* dt = fmDataTemplateElements(c, document);
        for (i = 0; i < t->count; i++) fcListAdd(c, all, t->items[i]);
        for (i = 0; i < dt->count; i++) fcListAdd(c, all, dt->items[i]);
    }
    for (i = 0; i < all->count; i++) {
        FmElement* element = (FmElement*)all->items[i];
        fmbCheckAttributesOf(b, element, false);
        if (fmFind(element, "view") && fmFind(element, "itemsSource"))
            fmbP(b, FMB_E_KIND, element->line, element->col, fcFmt(c, "'%s' shows a 'View' or an 'ItemsSource', not both.", element->tag));
    }
    for (i = 0; i < document->views->count; i++) {
        FmView* view = (FmView*)document->views->items[i];
        for (k = 0; k < view->element->attributes->count; k++) {
            FmAttr* attribute = (FmAttr*)view->element->attributes->items[k];
            const FmPropDef* property = fmProperty(b->schema->collectionView, attribute->name);
            fmbCheckValue(b, property, attribute->value, attribute->line, attribute->col);
            if (attribute->value->kind == FM_BINDING && attribute->value->mode == FM_TWOWAY)
                fmbP(b, FMB_E_BINDING, attribute->line, attribute->col, "The source of a 'CollectionView' is read only (Mode=OneWay or OneTime).");
            if (fmIEq(attribute->name, "SortBy") && attribute->value->kind == FM_LITERAL && !fmIsIdentifier(fmTrim(c, attribute->value->text)))
                fmbP(b, FMB_E_VALUE, attribute->line, attribute->col, fcFmt(c, "'SortBy' needs the name of a property, not '%s'.", attribute->value->text));
            if (fmIEq(attribute->name, "Descending") && attribute->value->kind != FM_LITERAL) fmbP(b, FMB_E_KIND, attribute->line, attribute->col, "'Descending' needs true or false.");
            else if (fmIEq(attribute->name, "Descending") && attribute->value->kind == FM_LITERAL && !fmIEq(fmTrim(c, attribute->value->text), "true") && !fmIEq(fmTrim(c, attribute->value->text), "false"))
                fmbP(b, FMB_E_VALUE, attribute->line, attribute->col, fcFmt(c, "'Descending' needs true or false, not '%s'.", attribute->value->text));
        }
    }
    for (i = 0; i < document->styles->count; i++) {
        FmStyle* style = (FmStyle*)document->styles->items[i];
        FcList* setters = fcListCopy(c, style->setters);
        for (k = 0; k < style->triggers->count; k++) {
            FmTrigger* t = (FmTrigger*)style->triggers->items[k];
            for (m = 0; m < t->setters->count; m++) fcListAdd(c, setters, t->setters->items[m]);
            for (m = 0; m < t->conditions->count; m++) fmbCheckCondition(b, (FmCondition*)t->conditions->items[m], style->def);
        }
        for (k = 0; k < setters->count; k++) {
            FmSetter* setter = (FmSetter*)setters->items[k];
            const FmElementDef* def = style->def;
            const FmPropDef* property = def ? fmProperty(def, setter->property) : NULL;
            int before = b->problems->count;
            if (setter->value->kind == FM_LITERAL) fmbCheckReference(b, property, setter->value->text, setter->line, setter->col);
            if (b->problems->count == before) fmbCheckValue(b, property, setter->value, setter->line, setter->col);
            if (property && property->method) fmbP(b, FMB_E_STYLE, setter->line, setter->col, fcFmt(c, "'%s' is set by a method and cannot be part of a style.", setter->property));
        }
    }

    /* inside a template */
    for (i = 0; i < document->templates->count; i++) {
        FmTemplate* template = (FmTemplate*)document->templates->items[i];
        const FmElementDef* target;
        FcList* partNames;
        FcList* partElements;
        FcList* walk;
        if (!template->root) continue;
        target = template->def;
        partNames = fcListNew(c);
        partElements = fcListNew(c);
        walk = fmStackWalk(c, template->root);
        for (k = 0; k < walk->count; k++) {
            FmElement* e = (FmElement*)walk->items[k];
            if (e->name) {
                if (fcListHasStr(partNames, e->name)) fmbP(b, FMB_E_NAME, e->line, e->col, fcFmt(c, "The part name '%s' is used twice in the template '%s'.", e->name, template->key));
                else { fcListAdd(c, partNames, (void*)e->name); fcListAdd(c, partElements, e); }
            }
            if (e->handlers->count > 0) fmbP(b, FMB_E_BINDING, e->line, e->col, "Event handlers are not available inside a ControlTemplate (react to the control itself).");
            for (m = 0; m < e->attributes->count; m++) {
                FmAttr* attribute = (FmAttr*)e->attributes->items[m];
                if (attribute->value->kind == FM_BINDING && !attribute->value->elementName && attribute->value->relative == FM_REL_NONE)
                    fmbP(b, FMB_E_BINDING, attribute->line, attribute->col, "'{Binding ...}' needs a source inside a ControlTemplate: 'RelativeSource=TemplatedParent' (the control), 'ElementName=...' or another RelativeSource; or use '{TemplateBinding Property}'.");
                if (attribute->value->kind == FM_TEMPLATEBINDING && !fmProperty(target, attribute->value->text) && !fmStateProperty(attribute->value->text))
                    fmbP(b, FMB_E_REFERENCE, attribute->line, attribute->col, fcFmt(c, "'%s' has no property '%s' to bind to.", template->target, attribute->value->text));
            }
        }
        for (k = 0; k < template->triggers->count; k++) {
            FmTrigger* trigger = (FmTrigger*)template->triggers->items[k];
            for (m = 0; m < trigger->conditions->count; m++) {
                FmCondition* cond = (FmCondition*)trigger->conditions->items[m];
                if (!cond->source) fmbCheckCondition(b, cond, target);
                if (cond->source && !fcListHasStr(partNames, cond->source))
                    fmbP(b, FMB_E_TEMPLATE, cond->line, cond->col, fcFmt(c, "The template '%s' has no part '%s'.", template->key, cond->source));
            }
            for (m = 0; m < trigger->setters->count; m++) {
                FmSetter* setter = (FmSetter*)trigger->setters->items[m];
                if (!setter->target) {
                    if (!fmProperty(target, setter->property)) fmbP(b, FMB_E_TEMPLATE, setter->line, setter->col, fcFmt(c, "'%s' has no property '%s'.", template->target, setter->property));
                } else {
                    int at = -1, q;
                    for (q = 0; q < partNames->count; q++) if (strcmp((const char*)partNames->items[q], setter->target) == 0) at = q;
                    if (at < 0) fmbP(b, FMB_E_TEMPLATE, setter->line, setter->col, fcFmt(c, "The template '%s' has no part '%s'.", template->key, setter->target));
                    else {
                        FmElement* part = (FmElement*)partElements->items[at];
                        if (!part->def || !fmProperty(part->def, setter->property)) fmbP(b, FMB_E_TEMPLATE, setter->line, setter->col, fcFmt(c, "'%s' has no property '%s'.", part->tag, setter->property));
                    }
                }
            }
        }
    }
    /* inside a data template: bindings go to the item; nothing that needs a name or a handler */
    for (i = 0; i < document->dataTemplates->count; i++) {
        FmDataTemplate* template = (FmDataTemplate*)document->dataTemplates->items[i];
        FcList* walk;
        if (!template->root) continue;
        walk = fmStackWalk(c, template->root);
        for (k = 0; k < walk->count; k++) {
            FmElement* e = (FmElement*)walk->items[k];
            if (e->name) fmbP(b, FMB_E_NAME, e->line, e->col, "Elements inside a DataTemplate have no name (there is one set of elements per item).");
            if (e->handlers->count > 0) fmbP(b, FMB_E_BINDING, e->line, e->col, "Event handlers are not available inside a DataTemplate (the rows only show data).");
            for (m = 0; m < e->attributes->count; m++) {
                FmAttr* attribute = (FmAttr*)e->attributes->items[m];
                const FmValue* binding = attribute->value;
                if (binding->kind == FM_TEMPLATEBINDING) fmbP(b, FMB_E_BINDING, attribute->line, attribute->col, "'{TemplateBinding ...}' is only for the elements inside a ControlTemplate.");
                if (binding->kind != FM_BINDING) continue;
                if (binding->path[0] == 0 && binding->mode == FM_TWOWAY && !binding->elementName && binding->relative == FM_REL_NONE)
                    fmbP(b, FMB_E_BINDING, attribute->line, attribute->col, "A binding to the item itself is read only (Mode=OneWay or OneTime).");
                fmbCheckConverter(b, binding, attribute->line, attribute->col);
            }
        }
    }
    /* a trigger of a style cannot name parts */
    for (i = 0; i < document->styles->count; i++) {
        FmStyle* style = (FmStyle*)document->styles->items[i];
        for (k = 0; k < style->triggers->count; k++) {
            FmTrigger* trigger = (FmTrigger*)style->triggers->items[k];
            for (m = 0; m < trigger->setters->count; m++) {
                FmSetter* setter = (FmSetter*)trigger->setters->items[m];
                if (setter->target) fmbP(b, FMB_E_STYLE, setter->line, setter->col, "'Target' is only for the setters of a ControlTemplate.");
            }
        }
    }
}


/* ---- where a binding reads from besides the data context: ElementName, RelativeSource (docs/ui/markup.md, "RelativeSource") ---- */
/* the class `Ancestor:Type` names, qualified: an element of the default namespaces by its tag, `prefix:Tag` of a bound namespace, or a class of ui that is no tag (`ItemsControl`,
 * `Element`); it must derive from UI.Element. NULL: there is none (the problem is told) */
static const char* fmbAncestorClass(FmbCtx* b, const char* type, int line, int col) {
    FcCtx* c = b->c;
    const char* colon = strchr(type, ':');
    const char* q = NULL;
    const FmElementDef* def;
    const FdxClass* k;
    if (colon) {
        const char* prefix = fcStrN(c, type, (size_t)(colon - type));
        q = fmbQualified(b, prefix, colon + 1);
        if (!q) {
            fmbP(b, FMB_E_REFERENCE, line, col, fcFmt(c, "The binding names the type '%s', but the prefix '%s' is not bound: namespace:%s=\"...\" on the root.", type, prefix, prefix));
            return NULL;
        }
        if ((def = fmbFindClass(b, q)) != NULL) return def->cls;
        {
            /* the tag a class of a package has without a prefix (`dock:Documents` is DocumentArea) */
            const char* dotq = strrchr(q, '.');
            size_t nl = dotq ? (size_t)(dotq - q) : 0;
            int i;
            for (i = 0; i < b->schema->elements->count; i++) {
                const FmElementDef* d = (const FmElementDef*)b->schema->elements->items[i];
                const char* dd = strrchr(d->cls, '.');
                if (d->custom || !d->cls[0] || !dd || (size_t)(dd - d->cls) != nl || strncmp(d->cls, q, nl) != 0) continue;
                if (fmIEq(d->tag, colon + 1)) return d->cls;
            }
        }
    } else {
        if ((def = fmbFindTag(b, type)) != NULL && def->cls[0]) return def->cls;
        q = fcFmt(c, "UI.%s", type);
    }
    k = b->st ? fdxClassGet(b->st->index, q) : NULL;
    if (k && k->kind == FDX_CLASS && fmdIsA(b->st, k, "UI.Element")) return k->name;
    if (!b->st && !colon && (strcmp(type, "Element") == 0 || strcmp(type, "ItemsControl") == 0)) return q;
    {
        FcList* names = fcListNew(c);
        int i;
        for (i = 0; i < b->schema->elements->count; i++) {
            const FmElementDef* d = (const FmElementDef*)b->schema->elements->items[i];
            if (!d->custom && !fmIsPart(d) && d->cls[0]) fcListAdd(c, names, (void*)d->tag);
        }
        fmbP(b, FMB_E_REFERENCE, line, col, fmbWithHint(c, fcFmt(c, "The binding names the type '%s', which is no element%s.", type, colon ? "" : " (give the tag of an element or a class of ui: ListBox, ItemsControl, Panel)"), colon ? NULL : fmbNearest(type, names)));
    }
    return NULL;
}
/* the key of the class in UI.Element.StyleKeys at run time: a class of ui (or markdown) by its simple name, any other by its qualified name */
static const char* fmbStyleKeyOfClass(FcCtx* c, const char* cls) {
    if (fcStartsWith(cls, "UI.") || fcStartsWith(cls, "Markdown.")) return fcFmt(c, "%s", strrchr(cls, '.') + 1);
    return cls;
}
static bool fmbListHasPtr(const FcList* l, const void* p) { int i; for (i = 0; i < l->count; i++) if (l->items[i] == p) return true; return false; }
/* the member of that name of the class or of one it derives from - a field, a property, a method, one of any access; `get_X`/`set_X` stand for the property X (its type is the one the getter
 * gives back) - and the class that declares it; NULL when there is none. The members of the interfaces a class names are searched too. `complete`: the whole chain of base classes is
 * known and none of them is made from markup (a class made from markup has the fields of its named elements, the code-behind has more): only then does a name that is not there
 * say something */
static const FdxMember* fmbMemberFind(FmbCtx* b, const char* cls, const char* name, bool* complete, const FdxClass** owner) {
    const FdxClass* k;
    FcList* chain;
    FcList* all;
    const char* unknown = NULL;
    const char* getter;
    const char* setter;
    int i, m, depth;
    *complete = false;
    if (owner) *owner = NULL;
    if (!b->st) return NULL;
    k = fdxClassGet(b->st->index, cls);
    if (!k) return NULL;
    getter = fcFmt(b->c, "get_%s", name);
    setter = fcFmt(b->c, "set_%s", name);
    chain = fdxChain(b->st->index, k, &unknown);
    {
        /* the top of the chain: no base written, or only interfaces - else a base that the index does not know ends it (another module) */
        const FdxClass* top = chain->count > 0 ? (const FdxClass*)chain->items[chain->count - 1] : k;
        bool closed = !unknown;
        for (m = 0; m < top->bases->count && closed; m++) {
            const char* full = (const char*)top->bases->items[m];
            const char* lt = strchr(full, '<');
            const FdxClass* bk = fdxFind(b->st->index, top, lt ? fcStrN(b->c, full, (size_t)(lt - full)) : full);
            if (!bk || bk->kind != FDX_INTERFACE) closed = false;
        }
        *complete = closed;
    }
    /* the classes to look in: the class, its bases, then the interfaces they name (and those interfaces' own), a few levels deep */
    all = fcListNew(b->c);
    fcListAdd(b->c, all, (void*)k);
    for (i = 0; i < chain->count; i++) fcListAdd(b->c, all, chain->items[i]);
    for (depth = 0, i = 0; i < all->count && depth < 64; i++, depth++) {
        const FdxClass* x = (const FdxClass*)all->items[i];
        for (m = 0; m < x->bases->count; m++) {
            const char* full = (const char*)x->bases->items[m];
            const char* lt = strchr(full, '<');
            const FdxClass* bk = fdxFind(b->st->index, x, lt ? fcStrN(b->c, full, (size_t)(lt - full)) : full);
            if (bk && bk->kind == FDX_INTERFACE && !fmbListHasPtr(all, bk)) fcListAdd(b->c, all, (void*)bk);
        }
    }
    for (i = 0; i < all->count; i++) {
        const FdxClass* x = (const FdxClass*)all->items[i];
        if (x->generated) *complete = false;
        for (m = 0; m < x->members->count; m++) {
            const FdxMember* mem = (const FdxMember*)x->members->items[m];
            if (mem->kind == FDX_CONSTRUCTOR) continue;
            if (strcmp(mem->name, name) == 0 || strcmp(mem->name, getter) == 0 || strcmp(mem->name, setter) == 0) { if (owner) *owner = x; return mem; }
        }
    }
    return NULL;
}
static bool fmbMemberKnown(FmbCtx* b, const char* cls, const char* name, bool* complete) { return fmbMemberFind(b, cls, name, complete, NULL) != NULL; }
static bool fmbStrictMode(const FmbCtx* b) { return b->doc->binding ? b->doc->binding == 2 : fmBindingDefault == 1; }

/* the checks of one binding that has an ElementName or a RelativeSource: `where` 0 an element of the markup, 1 a ControlTemplate, 2 a DataTemplate, 3 a CollectionView; `ancestors` (where 0): the elements
 * around it in the file, the outermost first; `names`: the named elements of the markup, `named` their list */
static void fmbCheckSource(FmbCtx* b, FmAttr* attribute, FmElement* element, int where, FcList* ancestors, FcList* names, FcList* named, bool checkName) {
    FcCtx* c = b->c;
    FmValue* v = attribute->value;
    const char* cls = NULL;          /* the class the binding reads from, when it is known */
    bool exact = false;              /* the object is of exactly this class (a derived one could have more members) */
    const char* first;
    int line = attribute->line, col = attribute->col;
    if (v->kind != FM_BINDING) return;
    if (v->elementName && checkName && !fcListHasStr(names, v->elementName))
        fmbP(b, FMB_E_REFERENCE, line, col, fcFmt(c, "The binding names the element '%s', which does not exist (give it Name=\"...\").", v->elementName));
    if (v->relative != FM_REL_NONE && where == 3) {
        fmbP(b, FMB_E_BINDING, line, col, "A 'CollectionView' is no element: its source has no RelativeSource (use the data context or ElementName).");
        return;
    }
    if (v->relative == FM_REL_TEMPLATED && where != 1) {
        fmbP(b, FMB_E_BINDING, line, col, "'RelativeSource=TemplatedParent' is only for the elements inside a ControlTemplate (the control that the template is for).");
        return;
    }
    if (v->path[0] == 0 && v->mode == FM_TWOWAY) {
        fmbP(b, FMB_E_BINDING, line, col, "A binding without a path reads the source itself and is read only (Mode=OneWay or OneTime).");
    }
    if (v->relative == FM_REL_ANCESTOR) {
        cls = fmbAncestorClass(b, v->relType, line, col);
        if (!cls) return;
        v->relKey = fmbStyleKeyOfClass(c, cls);
        /* an ancestor of that class in the tree of the file (a window knows the top of its tree; a view or an element root is put into other trees later: it cannot be told) */
        if (where == 0 && b->doc->kind == FM_WINDOW && b->st) {
            int found = 0, i;
            const FdxClass* top = fdxClassGet(b->st->index, "UI.Panel");
            for (i = 0; i < ancestors->count; i++) {
                const FmElement* a = (const FmElement*)ancestors->items[i];
                if (a->def && a->def->cls[0] && fmbDerivesFrom(b, a->def, cls)) found++;
            }
            if (top && fmdIsA(b->st, top, cls)) found++;   /* (the panel the window puts its elements into) */
            if (found < v->relLevel)
                fcListAdd(b->c, b->problems, fmDiagWarn(c, FMB_E_REFERENCE, line, col, fcFmt(c,
                    "The binding looks for %s of type '%s' above this element, and there %s none in this file (a binding of an element that is put into another tree later is fine).",
                    v->relLevel > 1 ? fcFmt(c, "the ancestor number %d", v->relLevel) : "an ancestor", v->relType, found == 0 ? "is" : "are fewer than that: there are")));
        }
    } else if (v->relative == FM_REL_SELF) {
        if (where != 3 && element && element->def && element->def->cls[0] && element != b->doc->root) { cls = element->def->cls; exact = true; }
    } else if (v->elementName) {
        int i;
        for (i = 0; i < named->count; i++) {
            const FmElement* n = (const FmElement*)named->items[i];
            if (n->name && strcmp(n->name, v->elementName) == 0) {
                if (n->def && n->def->cls[0] && n != b->doc->root) { cls = n->def->cls; exact = true; }
                break;
            }
        }
    }
    /* the first step of the path against the members of the class: a name that is not there is a mistake in the markup - a warning, and an error in the strict mode (decision of
     * 13.12.2026, docs/ROADMAP_FXML.md 7a); only when the class is known completely, and for an ancestor only as a warning (the element can be of a derived class) */
    if (cls && v->path[0]) {
        const char* dot = strchr(v->path, '.');
        bool complete = false;
        first = dot ? fcStrN(c, v->path, (size_t)(dot - v->path)) : v->path;
        if (!fmbMemberKnown(b, cls, first, &complete) && complete) {
            const char* message = fcFmt(c, "'%s' has no member '%s' (the binding reads it from %s).", cls, first,
                v->relative == FM_REL_ANCESTOR ? fcFmt(c, "the ancestor of type '%s'", v->relType) : v->relative == FM_REL_SELF ? "the element itself" : fcFmt(c, "the element '%s'", v->elementName));
            if (exact && fmbStrictMode(b)) fmbP(b, FMB_E_REFERENCE, line, col, message);
            else fcListAdd(c, b->problems, fmDiagWarn(c, FMB_E_REFERENCE, line, col, message));
        }
    }
}

/* walks the elements of a tree, the elements around each one on `ancestors` */
static void fmbWalkSources(FmbCtx* b, FmElement* e, int where, FcList* ancestors, FcList* names, FcList* named, bool checkName) {
    int k;
    for (k = 0; k < e->attributes->count; k++) {
        FmAttr* attribute = (FmAttr*)e->attributes->items[k];
        if (attribute->value->kind == FM_BINDING && (attribute->value->elementName || attribute->value->relative != FM_REL_NONE))
            fmbCheckSource(b, attribute, e, where, ancestors, names, named, checkName);
    }
    fcListAdd(b->c, ancestors, e);
    for (k = 0; k < e->children->count; k++) fmbWalkSources(b, (FmElement*)e->children->items[k], where, ancestors, names, named, checkName);
    ancestors->count--;
}
static void fmbCheckSources(FmbCtx* b, FcList* all) {
    FmDocument* document = b->doc;
    FcList* named = fcListNew(b->c);
    FcList* names = fcListNew(b->c);
    FcList* ancestors = fcListNew(b->c);
    int i, k;
    for (i = 0; i < all->count; i++) {
        FmElement* e = (FmElement*)all->items[i];
        if (e->name) { fcListAdd(b->c, named, e); fcListAdd(b->c, names, (void*)e->name); }
    }
    for (i = 0; i < document->children->count; i++) fmbWalkSources(b, (FmElement*)document->children->items[i], 0, ancestors, names, named, false);
    /* (the check of the name of an element of the markup itself is in Validate) */
    for (i = 0; i < document->templates->count; i++) {
        FmTemplate* t = (FmTemplate*)document->templates->items[i];
        if (t->root) fmbWalkSources(b, t->root, 1, ancestors, names, named, true);
    }
    for (i = 0; i < document->dataTemplates->count; i++) {
        FmDataTemplate* t = (FmDataTemplate*)document->dataTemplates->items[i];
        if (t->root) fmbWalkSources(b, t->root, 2, ancestors, names, named, true);
    }
    for (i = 0; i < document->views->count; i++) {
        FmView* view = (FmView*)document->views->items[i];
        for (k = 0; k < view->element->attributes->count; k++) {
            FmAttr* attribute = (FmAttr*)view->element->attributes->items[k];
            if (attribute->value->kind == FM_BINDING && attribute->value->relative != FM_REL_NONE) fmbCheckSource(b, attribute, NULL, 3, ancestors, names, named, false);
        }
    }
}


/* ---- a declared data type: DataType="local:Person" (docs/ui/markup.md "A declared data type") ----
 * The data context is set by the code (`SetDataContext(model)`), so the markup knows nothing about its class - unless the root says: `DataType` on the root is the class of the data context
 * of the whole document, `DataType` on a `DataTemplate` the class of its items. A binding path that reads the data context is then checked against the members of that class, step by
 * step through the declared types of the members (the first step the class has no member for: a warning in the lax mode, an error in the strict mode; a class that is not completely
 * known - a base the index does not know, a class made from markup - says nothing, nor does a type that is no class of the index: `any`, a number, a text, a generic list).
 * The class of the items of a list that uses a template without DataType is the element type (`List<T>`, `T[]`) of its `ItemsSource` (or of the `Source` of its `View`) when that is known
 * - and the same for every list that uses the template. An inner `DataContext="{Binding Path}"` gives the elements below the class of that path. */
typedef struct FmbPathEnd {
    const FdxClass* cls;        /* the class the whole path ends at (NULL: not known, or no class of the index) */
    const char* typeText;       /* the qualified type of the last member (`List<App.Person>`, `string`), NULL: not known */
    bool array;                 /* the last member is an array of that type */
    const FdxClass* missingIn;  /* the class that has no member `missing` (NULL: every step was found, or could not be told) */
    const char* missing;
} FmbPathEnd;

static bool fmbPlainIdentifier(const char* s) {
    if (!(isalpha((unsigned char)s[0]) || s[0] == '_')) return false;
    for (; *s; s++) if (!(isalnum((unsigned char)*s) || *s == '_')) return false;
    return true;
}
/* the steps of a path from the class `start`; stops at the first step it cannot tell anything about */
static FmbPathEnd fmbWalkPath(FmbCtx* b, const FdxClass* start, const char* path) {
    FmbPathEnd end;
    const FdxClass* cur = start;
    const char* p = path;
    memset(&end, 0, sizeof end);
    end.cls = start;
    end.typeText = start ? start->name : NULL;
    while (cur && *p) {
        const char* dot = strchr(p, '.');
        const char* step = dot ? fcStrN(b->c, p, (size_t)(dot - p)) : p;
        bool complete = false;
        const FdxClass* owner = NULL;
        const FdxMember* mem;
        const FdxClass* next = NULL;
        p = dot ? dot + 1 : p + strlen(p);
        end.cls = NULL; end.typeText = NULL; end.array = false;
        if (!fmbPlainIdentifier(step)) return end;
        mem = fmbMemberFind(b, cur->name, step, &complete, &owner);
        if (!mem) {
            if (complete) { end.missingIn = cur; end.missing = step; }
            return end;
        }
        if (mem->kind == FDX_METHOD && strcmp(mem->name, step) == 0) return end;   /* (a method: a command - nothing is known about the path behind it) */
        if (!mem->type || mem->lambda || !owner) return end;
        end.typeText = fdxQualified(b->st->index, owner, mem->type);
        end.array = mem->isArray;
        if (!mem->isArray && !strchr(end.typeText, '<')) next = fdxClassGet(b->st->index, end.typeText);
        if (next && next->kind == FDX_ENUM) next = NULL;
        end.cls = next;
        cur = next;
    }
    return end;
}
/* the class of the elements of a list type: `List<App.Person>`, or `App.Person[]` (array) */
static const FdxClass* fmbElementClassOf(FmbCtx* b, const FmbPathEnd* e) {
    const char* t = e->typeText;
    size_t n;
    if (!t) return NULL;
    if (e->array) return strchr(t, '<') ? NULL : fdxClassGet(b->st->index, t);
    n = strlen(t);
    if (n > 6 && strncmp(t, "List<", 5) == 0 && t[n - 1] == '>') {
        const char* inner = fcStrN(b->c, t + 5, n - 6);
        if (strchr(inner, '<') || strchr(inner, ',')) return NULL;
        return fdxClassGet(b->st->index, inner);
    }
    return NULL;
}

typedef struct FmbDt {
    FmbCtx* b;
    bool report;                /* the last pass: tell what is wrong (the passes before only find the classes of the templates) */
    bool changed;
    int templates;
    const FdxClass** tcls;      /* per DataTemplate: the class of its items (NULL: not known) */
    int* tstate;                /* 0 not used by a list yet, 1 the element type of the lists that use it, 2 not known (a list without a known element type, or two classes), 3 declared by DataType */
    const char** torigin;       /* what the messages call the data of the template */
    const FdxClass** vcls;      /* per CollectionView: the class of its items (the element type of its Source) */
} FmbDt;

static int fmbDtTemplate(const FmbDt* d, const char* key) {
    int i;
    for (i = 0; i < d->templates; i++) if (strcmp(((const FmDataTemplate*)d->b->doc->dataTemplates->items[i])->key, key) == 0) return i;
    return -1;
}
/* a list uses the template `key` for items of the class `cls` (NULL: not known) */
static void fmbDtUse(FmbDt* d, const char* key, const FdxClass* cls) {
    int t = fmbDtTemplate(d, key);
    if (t < 0 || d->tstate[t] == 3 || d->tstate[t] == 2) return;
    if (!cls) { d->tstate[t] = 2; d->tcls[t] = NULL; d->changed = true; }
    else if (d->tstate[t] == 0) {
        d->tstate[t] = 1; d->tcls[t] = cls; d->changed = true;
        d->torigin[t] = fcFmt(d->b->c, "the item of the list (the element type of its ItemsSource: '%s')", cls->name);
    } else if (d->tcls[t] != cls) { d->tstate[t] = 2; d->tcls[t] = NULL; d->changed = true; }
}
/* a binding that reads the data context: its path against the class of the context */
static FmbPathEnd fmbDtCheck(FmbDt* d, const FmAttr* a, const FdxClass* ctx, const char* origin) {
    FmbCtx* b = d->b;
    FmbPathEnd end;
    memset(&end, 0, sizeof end);
    if (!ctx) return end;
    end = fmbWalkPath(b, ctx, a->value->path);
    if (d->report && end.missingIn) {
        const char* message = fcFmt(b->c, "'%s' has no member '%s' (the binding path '%s' reads %s).", end.missingIn->name, end.missing, a->value->path, origin);
        if (fmbStrictMode(b)) fmbP(b, FMB_E_DATAPATH, a->line, a->col, message);
        else fcListAdd(b->c, b->problems, fmDiagWarn(b->c, FMB_E_DATAPATH, a->line, a->col, message));
    }
    return end;
}
static bool fmbReadsContext(const FmValue* v) { return v->kind == FM_BINDING && !v->elementName && v->relative == FM_REL_NONE; }
static void fmbDtElement(FmbDt* d, const FmElement* e, const FdxClass* ctx, const char* origin) {
    const FdxClass* mine = ctx;
    const char* mineOrigin = origin;
    const FmAttr* itemsSource = NULL;
    const char* template = NULL;
    const char* view = NULL;
    FmbPathEnd items;
    int i;
    memset(&items, 0, sizeof items);
    /* a DataContext of its own: the path starts at the context of the parent; what is below follows the class that it ends at */
    for (i = 0; i < e->attributes->count; i++) {
        const FmAttr* a = (const FmAttr*)e->attributes->items[i];
        if (!a->prop || !a->prop->context) continue;
        if (fmbReadsContext(a->value)) {
            FmbPathEnd end = fmbDtCheck(d, a, ctx, origin);
            mine = end.cls;
            mineOrigin = "the DataContext of an element above it";
        } else mine = NULL;
    }
    for (i = 0; i < e->attributes->count; i++) {
        const FmAttr* a = (const FmAttr*)e->attributes->items[i];
        FmbPathEnd end;
        if (a->prop && a->prop->context) continue;
        if (fmbReadsContext(a->value)) {
            end = fmbDtCheck(d, a, mine, mineOrigin);
            if (fmIEq(a->name, "ItemsSource")) { itemsSource = a; items = end; }
        }
        if (a->value->kind == FM_LITERAL && fmIEq(a->name, "ItemTemplate")) template = fmTrim(d->b->c, a->value->text);
        if (a->value->kind == FM_LITERAL && fmIEq(a->name, "View")) view = fmTrim(d->b->c, a->value->text);
    }
    if (template) {
        const FdxClass* cls = NULL;
        if (itemsSource) cls = fmbElementClassOf(d->b, &items);
        else if (view) {
            int v;
            for (v = 0; v < d->b->doc->views->count; v++) if (strcmp(((const FmView*)d->b->doc->views->items[v])->key, view) == 0) cls = d->vcls[v];
        }
        fmbDtUse(d, template, cls);
    }
    for (i = 0; i < e->children->count; i++) fmbDtElement(d, (const FmElement*)e->children->items[i], mine, mineOrigin);
}
static void fmbDtAll(FmbDt* d) {
    FmbCtx* b = d->b;
    FmDocument* doc = b->doc;
    const char* rootOrigin = fcFmt(b->c, "the data context (DataType=\"%s\")", doc->dataTypeText ? doc->dataTypeText : "");
    int i, k;
    for (i = 0; i < doc->views->count; i++) {
        const FmView* view = (const FmView*)doc->views->items[i];
        d->vcls[i] = NULL;
        for (k = 0; k < view->element->attributes->count; k++) {
            const FmAttr* a = (const FmAttr*)view->element->attributes->items[k];
            if (!fmbReadsContext(a->value)) continue;
            {
                FmbPathEnd end = fmbDtCheck(d, a, b->dataClass, rootOrigin);
                if (fmIEq(a->name, "Source")) d->vcls[i] = fmbElementClassOf(b, &end);
            }
        }
    }
    for (i = 0; i < doc->children->count; i++) fmbDtElement(d, (const FmElement*)doc->children->items[i], b->dataClass, rootOrigin);
    for (i = 0; i < d->templates; i++) {
        const FmDataTemplate* t = (const FmDataTemplate*)doc->dataTemplates->items[i];
        if (t->root && (d->tstate[i] == 1 || d->tstate[i] == 3)) fmbDtElement(d, t->root, d->tcls[i], d->torigin[i]);
    }
}
static void fmbCheckDataTypes(FmbCtx* b) {
    FmDocument* doc = b->doc;
    FmbDt d;
    int i, passes = 0;
    bool any = b->dataClass != NULL;
    if (!b->st) return;
    for (i = 0; i < doc->dataTemplates->count; i++) if (((const FmDataTemplate*)doc->dataTemplates->items[i])->dataType) any = true;
    if (!any) return;
    memset(&d, 0, sizeof d);
    d.b = b;
    d.templates = doc->dataTemplates->count;
    d.tcls = (const FdxClass**)fcAlloc(b->c, sizeof(void*) * (size_t)(d.templates + 1));
    d.tstate = (int*)fcAlloc(b->c, sizeof(int) * (size_t)(d.templates + 1));
    d.torigin = (const char**)fcAlloc(b->c, sizeof(void*) * (size_t)(d.templates + 1));
    d.vcls = (const FdxClass**)fcAlloc(b->c, sizeof(void*) * (size_t)(doc->views->count + 1));
    for (i = 0; i < d.templates; i++) {
        const FmDataTemplate* t = (const FmDataTemplate*)doc->dataTemplates->items[i];
        if (!t->dataType) continue;
        d.tcls[i] = fdxClassGet(b->st->index, t->dataType);
        d.tstate[i] = d.tcls[i] ? 3 : 0;
        d.torigin[i] = fcFmt(b->c, "the item of the DataTemplate '%s' (DataType=\"%s\")", t->key, t->dataTypeText);
    }
    /* the passes that only find the classes of the templates (a list inside a template can give its own template a class), until nothing changes; then the one that tells */
    do { d.changed = false; fmbDtAll(&d); } while (d.changed && ++passes < d.templates + 3);
    d.report = true;
    fmbDtAll(&d);
}

/* the method names the handlers use: one signature each */
static void fmbValidateHandlers(FmbCtx* b, FcList* all) {
    FcCtx* c = b->c;
    FcList* names = fcListNew(c);
    FcList* defs = fcListNew(c);
    int i, k, m;
    for (i = 0; i < all->count; i++) {
        FmElement* element = (FmElement*)all->items[i];
        for (k = 0; k < element->handlers->count; k++) {
            FmHandler* h = (FmHandler*)element->handlers->items[k];
            const FmEventDef* eventDef = h->ev;
            int at = -1;
            if (!eventDef) continue;
            for (m = 0; m < names->count; m++) if (strcmp((const char*)names->items[m], h->handler) == 0) at = m;
            if (at >= 0 && strcmp(fmSignature(c, (const FmEventDef*)defs->items[at]), fmSignature(c, eventDef)) != 0) {
                const FmEventDef* existing = (const FmEventDef*)defs->items[at];
                FcBuf x = {0}, y = {0};
                fcBufStr(&x, "");
                fcBufStr(&y, "");
                for (m = 0; m < fmArgCount(existing); m++) fcBufFmt(&x, ", %s", existing->args[m]);
                for (m = 0; m < fmArgCount(eventDef); m++) fcBufFmt(&y, ", %s", eventDef->args[m]);
                fmbP(b, FMB_E_HANDLER, h->line, h->col, fcFmt(c, "The method '%s' handles events with different parameters (sender%s and sender%s).", h->handler, fcBufDone(c, &x), fcBufDone(c, &y)));
            } else if (at >= 0) defs->items[at] = (void*)eventDef;
            else { fcListAdd(c, names, (void*)h->handler); fcListAdd(c, defs, (void*)eventDef); }
        }
    }
}

static void fmbValidate(FmbCtx* b) {
    FmDocument* document = b->doc;
    FcCtx* c = b->c;
    FcList* names = fcListNew(c);
    FcList* all = fmAllElements(c, document);
    FcList* withHandlers;
    int i, k;
    for (i = 0; i < all->count; i++) {
        FmElement* element = (FmElement*)all->items[i];
        if (!element->name) continue;
        if (fmIsReserved(element->name) || fcStartsWith(element->name, "fx"))
            fmbP(b, FMB_E_NAME, element->line, element->col, fcFmt(c, "The name '%s' is used by the generated class.", element->name));
        else if (fcListHasStr(names, element->name)) fmbP(b, FMB_E_NAME, element->line, element->col, fcFmt(c, "The name '%s' is used twice.", element->name));
        else fcListAdd(c, names, (void*)element->name);
    }
    withHandlers = fmHandlerElements(c, document);
    for (i = 0; i < withHandlers->count; i++) {
        FmElement* element = (FmElement*)withHandlers->items[i];
        for (k = 0; k < element->handlers->count; k++) {
            FmHandler* h = (FmHandler*)element->handlers->items[k];
            if (fcListHasStr(names, h->handler) || fmIsReserved(h->handler))
                fmbP(b, FMB_E_HANDLER, h->line, h->col, fcFmt(c, "The method name '%s' is already used.", h->handler));
        }
    }
    fmbValidateHandlers(b, withHandlers);

    fmbValidateResources(b);
    fmbCheckSources(b, all);
    fmbCheckDataTypes(b);

    for (i = 0; i < document->views->count; i++) {
        FmView* view = (FmView*)document->views->items[i];
        for (k = 0; k < view->element->attributes->count; k++) {
            FmAttr* attribute = (FmAttr*)view->element->attributes->items[k];
            if (attribute->value->kind == FM_BINDING && attribute->value->elementName && !fcListHasStr(names, attribute->value->elementName))
                fmbP(b, FMB_E_REFERENCE, attribute->line, attribute->col, fcFmt(c, "The binding names the element '%s', which does not exist (give it Name=\"...\").", attribute->value->elementName));
        }
    }

    for (i = 0; i < all->count; i++) {
        FmElement* element = (FmElement*)all->items[i];
        for (k = 0; k < element->attributes->count; k++) {
            FmAttr* attribute = (FmAttr*)element->attributes->items[k];
            const FmValue* binding = attribute->value;
            if (binding->kind == FM_TEMPLATEBINDING) fmbP(b, FMB_E_BINDING, attribute->line, attribute->col, "'{TemplateBinding ...}' is only for the elements inside a ControlTemplate.");
            if (binding->kind != FM_BINDING) continue;
            if (binding->path[0] == 0 && !binding->elementName && binding->relative == FM_REL_NONE)
                fmbP(b, FMB_E_BINDING, attribute->line, attribute->col, "A binding needs a path like Name or Player.Hp (a binding without a path is for the elements of a DataTemplate, or has a source: ElementName or RelativeSource).");
            if (binding->elementName && !fcListHasStr(names, binding->elementName))
                fmbP(b, FMB_E_REFERENCE, attribute->line, attribute->col, fcFmt(c, "The binding names the element '%s', which does not exist (give it Name=\"...\").", binding->elementName));
            if (binding->converter && !fmbHasConverter(document, binding->converter) && !fmBuiltInConverter(binding->converter))
                fmbP(b, FMB_E_REFERENCE, attribute->line, attribute->col, fcFmt(c, "Unknown converter '%s' (declare it in <Resources>, or use one of: %s).", binding->converter, fmBuiltInConverterKeys));
        }
    }
}

/* the script of a markup file by the Bind and Emit steps (an FC_ERR_MARKUP with the problems when there are any) */
static FcList* fmbLastWarnings;   /* the warnings of the last file that was translated (`forge ui` prints them; a project plan takes them into the PjSource of the file, a build prints them) */
/* the warnings of a markup file as the diagnostics of a build (`file(line,column): warning E8053: ...`; the report gives the severity and the column to the Error List) */
static FcDiagnostic* fmbWarningDiagnostic(FcCtx* c, const char* path, const FmDiag* w) {
    FcDiagnostic* d = fcDiagNew(c, w->line, w->message, FC_SEV_WARNING, fcFmt(c, "E%d", w->code), path, w->col);
    d->showColumn = true;
    return d;
}
static const char* fmbGenerateScript(FcCtx* c, const char* path, const uint16_t* text, int n) {
    FmDocument* document = fmbBind(c, text, n);
    const char* script = fmUiGenerateScript(c, document, path);
    c->markupClass = document->ns ? fcFmt(c, "%s.%s", document->ns, document->baseName) : document->baseName;
    {
        FcList* warnings = fcListNew(c);
        int i;
        for (i = 0; i < document->diagnostics->count; i++) if (((const FmDiag*)document->diagnostics->items[i])->warning) fcListAdd(c, warnings, document->diagnostics->items[i]);
        fmbLastWarnings = warnings;
        /* (a context that collects the warnings of the build - a file that a script includes: they are the build's; a project plan takes them from fmbLastWarnings) */
        if (c->collecting) for (i = 0; i < warnings->count; i++) fcCollect(c, fmbWarningDiagnostic(c, path, (const FmDiag*)warnings->items[i]));
    }
    return script;
}
