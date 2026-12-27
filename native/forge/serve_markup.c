/* native/forge/serve_markup.c - the completion of markup files (.fxml) of `forge serve`: elements, attributes, values, prefixes and
 * extensions, and what the document itself declares, on the
 * markup schema (markupdefs.c and markupderive.c: FmSchema, fmFindDef, fmFindTarget, the root and state properties). A small scanner reads the
 * text up to the caret (it is being typed: not well formed); what the document declares (keys, names, handlers, prefixes) is read with patterns.
 * Included by serve.c when markupdefs.c is part of the program (FM_P defined). */

typedef enum SmKind { MK_ELEMENT, MK_ATTRIBUTE, MK_VALUE, MK_EXTENSION, MK_NAMESPACE } SmKind;
static const char* const smKindNames[] = { "element", "attribute", "value", "extension", "namespace" };
typedef struct SmItem { const char* text; SmKind kind; const char* detail; int caretBack; const char* display; } SmItem;

typedef struct SmOpen { const char* tag; FcList* attrNames; FcList* attrValues; } SmOpen;   /* attributes: names compared ignoring case, the last value wins */

typedef struct SmInfo {
    FcList* styles; FcList* templates; FcList* dataTemplates; FcList* views; FcList* converters; FcList* names; FcList* handlers;
    FcList* prefixKeys; FcList* prefixValues;
    const char* ownNamespace;
} SmInfo;

typedef struct SmCtx {
    FcCtx* t; FcCtx* sc; const uint16_t* s; int n;   /* t: the request's scratch, sc: the context of the schema */
    SmInfo* info;                                    /* what the document declares (NULL: not read) */
    const FmSchema* ps;                              /* the schema with the classes of the project (docs/ROADMAP_FXML.md phase 7): NULL without a context or without a prefix in the document */
} SmCtx;

static const char* smLabel(const SmItem* i) { return i->display ? i->display : i->text; }
static SmItem* smItem(FcCtx* t, const char* text, SmKind kind, const char* detail, int caretBack, const char* display) {
    SmItem* i = (SmItem*)fcAlloc(t, sizeof *i);
    i->text = text; i->kind = kind; i->detail = detail; i->caretBack = caretBack; i->display = display;
    return i;
}
static const char* smSub(SmCtx* m, int from, int to) { return fc8FromU16(m->t, m->s + from, to - from); }

static SmOpen* smOpenNew(FcCtx* t) { SmOpen* o = (SmOpen*)fcAlloc(t, sizeof *o); o->tag = ""; o->attrNames = fcListNew(t); o->attrValues = fcListNew(t); return o; }
static const char* smAttr(const SmOpen* o, const char* name) {
    int i;
    for (i = 0; i < o->attrNames->count; i++) if (fmIEq((const char*)o->attrNames->items[i], name)) return (const char*)o->attrValues->items[i];
    return NULL;
}
static void smSetAttr(FcCtx* t, SmOpen* o, const char* name, const char* value) {
    int i;
    for (i = 0; i < o->attrNames->count; i++) if (fmIEq((const char*)o->attrNames->items[i], name)) { o->attrValues->items[i] = (void*)value; return; }
    fcListAdd(t, o->attrNames, (void*)name);
    fcListAdd(t, o->attrValues, (void*)value);
}

/* Rank: what starts with the typed text first, then what contains it */
static FcList* smRank(FcCtx* t, FcList* items, const char* typed) {
    FcList* r;
    int i;
    if (!typed[0]) return items;
    r = fcListNew(t);
    for (i = 0; i < items->count; i++) if (svStartsWithIC(smLabel((SmItem*)items->items[i]), typed)) fcListAdd(t, r, items->items[i]);
    for (i = 0; i < items->count; i++) { const char* l = smLabel((SmItem*)items->items[i]); if (!svStartsWithIC(l, typed) && svContainsIC(l, typed)) fcListAdd(t, r, items->items[i]); }
    return r;
}

/* ---- DocumentInfo (read from the tree of the parser) ---- */
static void smAddOnce(FcCtx* t, FcList* l, const char* v) { if (!fcListHasStr(l, v)) fcListAdd(t, l, (void*)v); }

/* the last run of word characters of a name: `Grid.Name` and `x:Name` end in `Name` (a pattern with \b finds them there) */
static const char* smWordTail(const char* name) {
    const char* p = name + strlen(name);
    while (p > name && (isalnum((unsigned char)p[-1]) || p[-1] == '_' || (unsigned char)p[-1] >= 0x80)) p--;
    return p;
}
static bool smIdentifierValue(const FmpAttr* a) {
    const char* v = a->value;
    if (!a->quoted || !a->closed || !(isalpha((unsigned char)v[0]) || v[0] == '_')) return false;
    for (; *v; v++) if (!(isalnum((unsigned char)*v) || *v == '_')) return false;
    return true;
}

/* DocumentInfo: what the document declares, read from the attributes of the tree (markupparse.c): the keys of the resources, the names, the handlers
 * (`On...` attributes), the prefixes (`namespace:p="..."`) and the namespace of the markup itself */
static SmInfo* smReadInfo(SmCtx* m) {
    FcCtx* t = m->t;
    SmInfo* info = (SmInfo*)fcAlloc(t, sizeof *info);
    static const char* const keyed[] = { "Style", "ControlTemplate", "DataTemplate", "CollectionView", "Converter" };
    FmpDoc* doc = fmpParse(t, m->s, m->n);
    int i, k, a;
    info->styles = fcListNew(t); info->templates = fcListNew(t); info->dataTemplates = fcListNew(t); info->views = fcListNew(t);
    info->converters = fcListNew(t); info->names = fcListNew(t); info->handlers = fcListNew(t); info->prefixKeys = fcListNew(t); info->prefixValues = fcListNew(t);
    /* the keys: the first attribute `key` with a word as its value of a Style, ControlTemplate, DataTemplate, CollectionView or Converter (any case of the tag;
     * a tag in another case than the schema's is a converter) */
    for (i = 0; i < doc->elements->count; i++) {
        const FmpNode* x = (const FmpNode*)doc->elements->items[i];
        int which = -1;
        for (k = 0; k < 5 && which < 0; k++) if (fmIEq(x->name, keyed[k])) which = k;
        if (which < 0) continue;
        for (a = 0; a < x->attrs->count; a++) {
            const FmpAttr* at = (const FmpAttr*)x->attrs->items[a];
            FcList* l;
            if (!fmIEq(smWordTail(at->name), "key") || !smIdentifierValue(at)) continue;
            if (strcmp(x->name, keyed[which]) != 0) which = 4;
            l = which == 0 ? info->styles : which == 1 ? info->templates : which == 2 ? info->dataTemplates : which == 3 ? info->views : info->converters;
            smAddOnce(t, l, at->value);
            break;
        }
    }
    for (i = 0; i < doc->elements->count; i++) {
        const FmpNode* x = (const FmpNode*)doc->elements->items[i];
        for (a = 0; a < x->attrs->count; a++) {
            const FmpAttr* at = (const FmpAttr*)x->attrs->items[a];
            const char* tail = smWordTail(at->name);
            if (fmIEq(tail, "name") && smIdentifierValue(at)) smAddOnce(t, info->names, at->value);
            if ((tail[0] == 'o' || tail[0] == 'O') && tail[1] == 'n' && tail[2] >= 'A' && tail[2] <= 'Z' && smIdentifierValue(at)) smAddOnce(t, info->handlers, at->value);
            if (at->quoted && at->closed && strncmp(at->name, "namespace", 9) == 0 && (at->name[9] == ':' || at->name[9] == 0) && !strpbrk(at->value, "\"'")) {
                /* `namespace:prefix="Name.Space"` binds a prefix (the last of a prefix wins); `namespace="..."` is the namespace of the markup itself (the first) */
                if (at->name[9] == ':' && (isalpha((unsigned char)at->name[10]) || at->name[10] == '_')) {
                    const char* key = at->name + 10;
                    int k2;
                    for (k2 = 0; k2 < info->prefixKeys->count; k2++) if (strcmp((const char*)info->prefixKeys->items[k2], key) == 0) { info->prefixValues->items[k2] = (void*)at->value; break; }
                    if (k2 == info->prefixKeys->count) { fcListAdd(t, info->prefixKeys, (void*)key); fcListAdd(t, info->prefixValues, (void*)at->value); }
                } else if (at->name[9] == 0 && !info->ownNamespace) info->ownNamespace = at->value;
            }
        }
    }
    return info;
}

/* ---- the classes of the project (a prefixed tag: `local:Toolbar`) ---- */
/* the schema that has the classes of the project, when the request has the project's sources (serve.c svMarkupSources) and the document binds a prefix */
static void smUseProject(SmCtx* m, SmInfo* info) {
    FmdState* st;
    m->info = info;
    m->ps = NULL;
    if (!fmbContext || fmbContext->count == 0 || (info->prefixKeys->count == 0 && !info->ownNamespace)) return;
    st = fmdProjectState(m->t, fmbContext);
    if (st) m->ps = &st->schema;
}
/* the namespace a prefix of the document is bound to (`local`: the namespace of the markup itself) */
static const char* smPrefixNamespace(const SmInfo* info, const char* prefix, size_t n) {
    int i;
    if (n == 5 && strncmp(prefix, "local", 5) == 0) return info->ownNamespace;
    for (i = 0; i < info->prefixKeys->count; i++) {
        const char* key = (const char*)info->prefixKeys->items[i];
        if (strlen(key) == n && strncmp(key, prefix, n) == 0) return (const char*)info->prefixValues->items[i];
    }
    return NULL;
}
/* FindDef of a tag: the element of the packages, or - a prefixed tag - the class of the project the prefix names */
static const FmElementDef* smFindDef(SmCtx* m, const char* tag) {
    const char* colon = strchr(tag, ':');
    const char* ns;
    const char* q;
    int i;
    if (!colon) return fmFindDef(m->sc, tag);
    if (!m->ps || !m->info || !(ns = smPrefixNamespace(m->info, tag, (size_t)(colon - tag)))) return NULL;
    q = fcFmt(m->t, "%s.%s", ns, colon + 1);
    for (i = 0; i < m->ps->elements->count; i++) {
        const FmElementDef* d = (const FmElementDef*)m->ps->elements->items[i];
        if (d->custom && strcmp(d->cls, q) == 0) return d;
    }
    return NULL;
}
/* the elements of the project the prefixes of the document name: `local:Toolbar` */
static void smProjectElements(SmCtx* m, FcList* out) {
    int i, k;
    if (!m->ps || !m->info) return;
    for (i = 0; i < m->ps->elements->count; i++) {
        const FmElementDef* d = (const FmElementDef*)m->ps->elements->items[i];
        const char* dot = d->custom && d->cls ? strrchr(d->cls, '.') : NULL;
        const FdxClass* cls;
        if (!dot || fmIsPart(d)) continue;
        /* (the base class a markup file generates is not the element: its code-behind, `Class`, is - when there is one) */
        cls = fdxClassGet(((const FmdState*)m->ps->derived)->index, d->cls);
        if (cls && cls->generated && cls->rootClass && fdxClassGet(((const FmdState*)m->ps->derived)->index, fcFmt(m->t, "%.*s.%s", (int)(dot - d->cls), d->cls, cls->rootClass))) continue;
        for (k = -1; k < m->info->prefixKeys->count; k++) {
            const char* key = k < 0 ? "local" : (const char*)m->info->prefixKeys->items[k];
            const char* ns = k < 0 ? m->info->ownNamespace : (const char*)m->info->prefixValues->items[k];
            if (ns && strlen(ns) == (size_t)(dot - d->cls) && strncmp(ns, d->cls, (size_t)(dot - d->cls)) == 0)
                fcListAdd(m->t, out, smItem(m->t, fcFmt(m->t, "%s:%s", key, dot + 1), MK_ELEMENT, d->cls, 0, NULL));
        }
    }
}
/* ---- elements ---- */
static void smInterfaceElements(SmCtx* m, FcList* out) {
    FmSchema* s = fmSchema(m->sc);
    int i;
    smProjectElements(m, out);
    for (i = 0; i < s->elements->count; i++) {
        FmElementDef* d = (FmElementDef*)s->elements->items[i];
        if (fmIsPart(d)) continue;
        fcListAdd(m->t, out, smItem(m->t, d->tag, MK_ELEMENT, d->cls && d->cls[0] ? d->cls : "part", 0, NULL));
    }
}

static FcList* smElementsIn(SmCtx* m, SmOpen* parent) {
    FcCtx* t = m->t;
    FcList* r = fcListNew(t);
    static const char* const resourceKinds[] = { "Converter", "Style", "ControlTemplate", "DataTemplate", "CollectionView" };
    const char* tag;
    const FmElementDef* def;
    int i;
    if (!parent) {
        fcListAdd(t, r, smItem(t, "Window", MK_ELEMENT, "a window of its own", 0, NULL));
        fcListAdd(t, r, smItem(t, "View", MK_ELEMENT, "a panel that a window attaches", 0, NULL));
        return r;
    }
    tag = parent->tag;
    if (fmIEq(tag, "Window") || fmIEq(tag, "View")) { fcListAdd(t, r, smItem(t, "Resources", MK_ELEMENT, "styles, templates, converters, views", 0, NULL)); smInterfaceElements(m, r); }
    else if (fmIEq(tag, "Resources")) { for (i = 0; i < 5; i++) fcListAdd(t, r, smItem(t, resourceKinds[i], MK_ELEMENT, "resource", 0, NULL)); }
    else if (fmIEq(tag, "Style")) { fcListAdd(t, r, smItem(t, "Setter", MK_ELEMENT, "a value", 0, NULL)); fcListAdd(t, r, smItem(t, "Trigger", MK_ELEMENT, "values while a condition holds", 0, NULL)); }
    else if (fmIEq(tag, "Trigger")) { fcListAdd(t, r, smItem(t, "Condition", MK_ELEMENT, "another condition", 0, NULL)); fcListAdd(t, r, smItem(t, "Setter", MK_ELEMENT, "a value", 0, NULL)); }
    else if (fmIEq(tag, "ControlTemplate")) { fcListAdd(t, r, smItem(t, "Trigger", MK_ELEMENT, "values while a condition holds", 0, NULL)); smInterfaceElements(m, r); }
    else if (fmIEq(tag, "DataTemplate")) smInterfaceElements(m, r);
    else if ((def = smFindDef(m, tag)) != NULL) {
        if (def->children == CM_Parts) { for (i = 0; def->partTags && def->partTags[i]; i++) fcListAdd(t, r, smItem(t, def->partTags[i], MK_ELEMENT, fcFmt(t, "part of %s", def->tag), 0, NULL)); }
        else if (def->children == CM_Elements || def->children == CM_Single) smInterfaceElements(m, r);
        if (!fmIsPart(def)) fcListAdd(t, r, smItem(t, "ContextMenu", MK_ELEMENT, "the menu of a right click", 0, NULL));
    }
    return r;
}

/* ---- attributes ---- */
/* the units a value of the member may be written in: of its dimension the usual ones, else the one it names */
static const char* const* smUnitsOf(FcCtx* t, const FmPropDef* p) {
    static const char* const times[] = { "ms", "s", "min", "h", NULL };
    static const char* const lengths[] = { "mm", "cm", "m", "km", NULL };
    static const char* const masses[] = { "g", "kg", "mg", NULL };
    static const char* const none[] = { "", NULL };
    const char** own;
    const char* unit = p->unit;
    FcUnit u;
    if (!unit || !strcmp(unit, "any")) return none;
    if (!strncmp(unit, "any ", 4)) unit += 4;
    if (fcTryBuiltIn(unit, &u) && u.dimCount == 1 && u.dimExp[0] == 1) {
        if (!strcmp(u.dimSym[0], "s")) return times;
        if (!strcmp(u.dimSym[0], "m")) return lengths;
        if (!strcmp(u.dimSym[0], "g")) return masses;
    }
    if (strpbrk(unit, "/*^-( ")) return none;   /* (`m/s`: no unit of a literal) */
    own = (const char**)fcAlloc(t, sizeof(char*) * 2);
    own[0] = unit;
    return own;
}
static const char* smDescribe(FcCtx* t, const FmPropDef* p) {
    static const char* const kinds[] = { "int", "number", "bool", "text", "color", "orientation", "pen", "thickness", "enum", "image", "geometry", "styleref", "templateref", "datatemplateref", "viewref", "collection", "code", "parse", "any" };
    switch (p->kind) {
        case PK_Enum: {
            FcBuf b = {0};
            int i;
            fcBufStr(&b, "");
            for (i = 0; p->choices && p->choices[i]; i++) fcBufFmt(&b, "%s%s", i ? " | " : "", p->choices[i]);
            if (p->flags) fcBufStr(&b, " (several, separated by commas)");
            return fcBufDone(t, &b);
        }
        case PK_Int: return p->unit ? fcFmt(t, "int in %s: 5%s", p->unit, smUnitsOf(t, p)[0]) : kinds[p->kind];
        case PK_Number: return p->unit ? fcFmt(t, "number in %s: 0.5%s", p->unit, smUnitsOf(t, p)[0]) : "number: 0.5, 100";
        case PK_Any: return p->unit ? fcFmt(t, "number in %s, or with a unit: 5%s", p->unit, smUnitsOf(t, p)[0]) : "any value: 5, 5cm, true, text";
        case PK_Color: return "colour: #RRGGBB";
        case PK_Pen: return "pen: #RRGGBB or #RRGGBB,width";
        case PK_Thickness: return "4 | 4,2 | 1,2,3,4";
        case PK_Orientation: return "Horizontal | Vertical";
        case PK_StyleRef: return "the key of a Style";
        case PK_TemplateRef: return "the key of a ControlTemplate";
        case PK_DataTemplateRef: return "the key of a DataTemplate";
        case PK_ViewRef: return "the key of a CollectionView";
        case PK_Collection: return "a list: {Binding ...}";
        case PK_Code: return "{Expr ...}";
        case PK_Parse: return p->typeName ? fcFmt(t, "text for %s.%s", p->typeName, p->parse) : "text";
        case PK_Image: return "the path of an image";
        case PK_Geometry: return "a symbol (Up, Home, ...) or path data";
        default: return kinds[p->kind];
    }
}

typedef struct SmAttrInfo { const char* name; const char* detail; bool isBool; /* can be written as a switch */ } SmAttrInfo;
static void smAddAttr(FcCtx* t, FcList* l, const char* name, const char* detail) { SmAttrInfo* a = (SmAttrInfo*)fcAlloc(t, sizeof *a); a->name = name; a->detail = detail; a->isBool = false; fcListAdd(t, l, a); }
static void smAddProp(FcCtx* t, FcList* l, const char* name, const FmPropDef* p, const char* detail) { smAddAttr(t, l, name, detail); ((SmAttrInfo*)l->items[l->count - 1])->isBool = p->kind == PK_Bool; }

/* the events of an element or of a root, with the parameters of the handler */
static void smAddEvents(FcCtx* t, FcList* items, const FmElementDef* def) {
    int i;
    for (i = 0; i < def->events->count; i++) {
        const FmEventDef* e = (const FmEventDef*)def->events->items[i];
        FcBuf b = {0};
        int a, n = fmArgCount(e);
        fcBufStr(&b, "event: the name of a method");
        if (n > 0) { fcBufStr(&b, " (sender, "); for (a = 0; a < n; a++) fcBufFmt(&b, "%s%s", a ? ", " : "", e->args[a]); fcBufChar(&b, ')'); }
        else fcBufStr(&b, " (sender)");
        smAddAttr(t, items, e->name, fcBufDone(t, &b));
    }
}

/* AttributesFor */
static FcList* smAttributesFor(SmCtx* m, const char* tag, FcList* stack) {
    FcCtx* t = m->t;
    FcList* items = fcListNew(t);
    bool inTemplate = false;
    const FmElementDef* def;
    int i;
    for (i = 0; i < stack->count; i++) if (fmIEq(((SmOpen*)stack->items[i])->tag, "ControlTemplate")) inTemplate = true;
    if (fmIEq(tag, "Window") || fmIEq(tag, "View")) {
        smAddAttr(t, items, "Class", "the class of the code-behind");
        smAddAttr(t, items, "Base", "the name of the generated base class");
        smAddAttr(t, items, "namespace", "the namespace of the markup (local:)");
        smAddAttr(t, items, "Binding", "lax or strict: a text that a converter (Parse/TryParse) cannot read gives undefined or throws");
        smAddAttr(t, items, "DataType", "the class of the data context: local:Person - the paths of the bindings are checked against it");
        if (fmIEq(tag, "Window")) smAddAttr(t, items, "Title", "the title of the window");
        smAddAttr(t, items, "Width", "pixels");
        smAddAttr(t, items, "Height", "pixels");
        if (fmIEq(tag, "Window")) {
            /* (the settings of the root that the window has under a shorter name: UIRoot.AutoSize, UIRoot.Resizable, UIRoot.MinWidth ...) */
            static const char* const shortNames[] = { "AutoSize", "Resizable", "MinWidth", "MinHeight", "MaxWidth", "MaxHeight", NULL };
            int k;
            for (k = 0; shortNames[k]; k++) {
                const FmPropDef* rp = fmRootProperty(shortNames[k]);
                if (rp) smAddProp(t, items, shortNames[k], rp, fcFmt(t, "the window: %s", smDescribe(t, rp)));
            }
        }
        if (fmIEq(tag, "Window") && fmdRootProperties())
            for (i = 0; i < fmdRootProperties()->count; i++) {
                const FmPropDef* rp = (const FmPropDef*)fmdRootProperties()->items[i];
                smAddProp(t, items, rp->name, rp, fcFmt(t, "the UI root: %s", smDescribe(t, rp)));
            }
        smAddEvents(t, items, fmRootDef(m->sc, tag));
        return items;
    }
    if (fmIEq(tag, "CollectionView")) {
        FmElementDef* cv = fmSchema(m->sc)->collectionView;
        smAddAttr(t, items, "Key", NULL);
        for (i = 0; i < cv->properties->count; i++) { const FmPropDef* p = (const FmPropDef*)cv->properties->items[i]; smAddProp(t, items, p->name, p, smDescribe(t, p)); }
        return items;
    }
    {
        const char* fixed[4] = { NULL, NULL, NULL, NULL };
        bool known = true;
        if (fmIEq(tag, "converter")) { fixed[0] = "Key"; fixed[1] = "Type"; }
        else if (fmIEq(tag, "style")) { fixed[0] = "Key"; fixed[1] = "Target"; fixed[2] = "BasedOn"; }
        else if (fmIEq(tag, "setter")) { fixed[0] = "Property"; fixed[1] = "Value"; if (inTemplate) fixed[2] = "Target"; }
        else if (fmIEq(tag, "trigger") || fmIEq(tag, "condition")) { fixed[0] = "Property"; fixed[1] = "Value"; if (inTemplate) fixed[2] = "Source"; }
        else if (fmIEq(tag, "controltemplate")) { fixed[0] = "Key"; fixed[1] = "Target"; }
        else if (fmIEq(tag, "datatemplate")) { fixed[0] = "Key"; fixed[1] = "DataType"; }
        else if (fmIEq(tag, "resources")) { }
        else known = false;
        if (known) { for (i = 0; fixed[i]; i++) smAddAttr(t, items, fixed[i], NULL); return items; }
    }
    if ((def = smFindDef(m, tag)) == NULL) return items;
    if (def->cls && def->cls[0]) smAddAttr(t, items, "Name", "a field of the generated class");
    for (i = 0; i < def->properties->count; i++) { const FmPropDef* p = (const FmPropDef*)def->properties->items[i]; smAddProp(t, items, p->name, p, smDescribe(t, p)); }
    smAddEvents(t, items, def);
    return items;
}

/* the attributes the tag does not have yet, `Text=""`; a bool one also as a switch, `Docked`. `negated` (a `!` was typed): only the switches, `!Docked` */
static FcList* smAttributesOf(SmCtx* m, SmOpen* tag, FcList* stack, bool negated) {
    FcCtx* t = m->t;
    FcList* infos = smAttributesFor(m, tag->tag, stack);
    FcList* items = fcListNew(t);
    int i;
    for (i = 0; i < infos->count; i++) {
        SmAttrInfo* a = (SmAttrInfo*)infos->items[i];
        if (smAttr(tag, a->name)) continue;
        if (negated) {
            if (a->isBool) fcListAdd(t, items, smItem(t, fcFmt(t, "!%s", a->name), MK_ATTRIBUTE, "a switch: false", 0, NULL));
            continue;
        }
        fcListAdd(t, items, smItem(t, fcFmt(t, "%s=\"\"", a->name), MK_ATTRIBUTE, a->detail, 1, a->name));
        if (a->isBool) fcListAdd(t, items, smItem(t, a->name, MK_ATTRIBUTE, "a switch: true (!: false)", 0, NULL));
        if (strcmp(a->name, "namespace") == 0) fcListAdd(t, items, smItem(t, "namespace:", MK_NAMESPACE, "binds another namespace to a prefix: namespace:m=\"App.Models\"", 0, "namespace:prefix"));
    }
    return items;
}

/* ---- values ---- */
static FcList* smPrefixes(SmCtx* m, SmInfo* info) {
    FcCtx* t = m->t;
    FcList* r = fcListNew(t);
    int i;
    fcListAdd(t, r, smItem(t, "local:", MK_NAMESPACE, info->ownNamespace ? info->ownNamespace : "the namespace of the markup", 0, NULL));
    for (i = 0; i < info->prefixKeys->count; i++) fcListAdd(t, r, smItem(t, fcFmt(t, "%s:", (const char*)info->prefixKeys->items[i]), MK_NAMESPACE, (const char*)info->prefixValues->items[i], 0, NULL));
    return r;
}
static void smWords(FcCtx* t, FcList* out, const char* const* words, int n, const char* detail) { int i; for (i = 0; n < 0 ? words[i] != NULL : i < n; i++) fcListAdd(t, out, smItem(t, words[i], MK_VALUE, detail, 0, NULL)); }
static void smWordList(FcCtx* t, FcList* out, FcList* words, const char* detail) { int i; for (i = 0; i < words->count; i++) fcListAdd(t, out, smItem(t, (const char*)words->items[i], MK_VALUE, detail, 0, NULL)); }

static FcList* smValuesOf(SmCtx* m, const FmPropDef* p, SmInfo* info) {
    FcCtx* t = m->t;
    FcList* r = fcListNew(t);
    static const char* const bools[] = { "true", "false" };
    static const char* const orient[] = { "Horizontal", "Vertical" };
    static const char* const colors[] = { "#000000", "#FFFFFF" };
    bool refKind = p->kind == PK_StyleRef || p->kind == PK_TemplateRef || p->kind == PK_DataTemplateRef || p->kind == PK_ViewRef;
    switch (p->kind) {
        case PK_Bool: smWords(t, r, bools, 2, NULL); break;
        case PK_Orientation: smWords(t, r, orient, 2, NULL); break;
        case PK_Enum: if (p->choices) smWords(t, r, p->choices, -1, NULL); break;
        case PK_StyleRef: smWordList(t, r, info->styles, "style"); break;
        case PK_TemplateRef: smWordList(t, r, info->templates, "control template"); break;
        case PK_DataTemplateRef: smWordList(t, r, info->dataTemplates, "data template"); break;
        case PK_ViewRef: smWordList(t, r, info->views, "collection view"); break;
        case PK_Color: smWords(t, r, colors, 2, "colour"); break;
        case PK_Geometry: smWords(t, r, fmIconNames, -1, "symbol"); break;
        default: break;
    }
    if (refKind) return r;
    fcListAdd(t, r, smItem(t, "{Binding }", MK_EXTENSION, "the value follows the data context", 1, NULL));
    fcListAdd(t, r, smItem(t, "{Enum }", MK_EXTENSION, "an enum member of your script", 1, NULL));
    fcListAdd(t, r, smItem(t, "{Static }", MK_EXTENSION, "a constant of your script", 1, NULL));
    fcListAdd(t, r, smItem(t, "{Expr }", MK_EXTENSION, "any fire expression", 1, NULL));
    if (p->kind == PK_Text) fcListAdd(t, r, smItem(t, "{I18n }", MK_EXTENSION, "a translated text: domain:key", 1, NULL));
    fcListAdd(t, r, smItem(t, "[]", MK_EXTENSION, "a new object: [Type Arg1, Arg2]", 1, "[Type ...]"));
    return r;
}

static const FmElementDef* smTargetOf(SmCtx* m, FcList* stack) {
    int i;
    for (i = stack->count - 1; i >= 0; i--) {
        SmOpen* o = (SmOpen*)stack->items[i];
        const char* target;
        if ((fmIEq(o->tag, "Style") || fmIEq(o->tag, "ControlTemplate")) && (target = smAttr(o, "target")) != NULL) return fmFindTarget(m->sc, target);
    }
    return NULL;
}

typedef struct SmResult { int replaceStart; FcList* items; } SmResult;
static SmResult smResult(int start, FcList* items) { SmResult r; r.replaceStart = start; r.items = items; return r; }

static SmResult smExtensionValues(SmCtx* m, FcList* stack, SmInfo* info, const char* inside, int insideStart) {
    FcCtx* t = m->t;
    static const char* const extensions[] = { "Binding", "TemplateBinding", "Enum", "Static", "Expr", "I18n" };
    const char* space = inside;
    const char* keyword;
    const char* rest;
    int restStart, i;
    while (*space && *space != ' ' && *space != '\t') space++;
    if (!*space) {
        FcList* items = fcListNew(t);
        for (i = 0; i < 6; i++) fcListAdd(t, items, smItem(t, fcFmt(t, "%s ", extensions[i]), MK_EXTENSION, NULL, 0, extensions[i]));
        return smResult(insideStart, smRank(t, items, inside));
    }
    keyword = fcStrN(t, inside, (size_t)(space - inside));
    restStart = insideStart + fc8Units(keyword) + 1;
    rest = space + 1;
    if (fmIEq(keyword, "binding")) {
        const char* comma = strrchr(rest, ',');
        const char* part = comma ? comma + 1 : rest;
        const char* equals;
        int partStart;
        static const char* const options[] = { "Mode=", "Converter=", "ElementName=", "RelativeSource=", "Path=" };
        FcList* items;
        while (*part == ' ') part++;
        partStart = fc8Units(fcStrN(t, rest, (size_t)(part - rest)));
        equals = strchr(part, '=');
        if (equals) {
            const char* option = fcStrN(t, part, (size_t)(equals - part));
            const char* value = equals + 1;
            FcList* values = fcListNew(t);
            const char* a = option;
            const char* b = option + strlen(option);
            while (*a && fcIsWhiteSpace((uint16_t)(unsigned char)*a)) a++;
            while (b > a && fcIsWhiteSpace((uint16_t)(unsigned char)b[-1])) b--;
            option = fcStrN(t, a, (size_t)(b - a));
            if (fmIEq(option, "mode")) { static const char* const modes[] = { "OneWay", "TwoWay", "OneTime" }; smWords(t, values, modes, 3, NULL); }
            else if (fmIEq(option, "converter")) {
                FcList* keys = fcListNew(t);
                for (i = 0; i < info->converters->count; i++) smAddOnce(t, keys, (const char*)info->converters->items[i]);
                for (i = 0; fmBuiltInConverters[i]; i += 2) smAddOnce(t, keys, fmBuiltInConverters[i]);
                smWordList(t, values, keys, "converter");
            } else if (fmIEq(option, "elementname")) smWordList(t, values, info->names, "element");
            else if (fmIEq(option, "relativesource")) {
                /* Self, Parent, TemplatedParent, and Ancestor:Tag of every element (`Ancestor:ListBox:2` - the level - is typed after it) */
                FcList* words = fcListNew(t);
                FmSchema* sch = fmSchema(m->sc);
                fcListAdd(t, words, (void*)"Self");
                fcListAdd(t, words, (void*)"Parent");
                fcListAdd(t, words, (void*)"TemplatedParent");
                for (i = 0; i < sch->elements->count; i++) {
                    const FmElementDef* d = (const FmElementDef*)sch->elements->items[i];
                    if (!d->custom && !fmIsPart(d) && d->cls[0]) fcListAdd(t, words, (void*)fcFmt(t, "Ancestor:%s", d->tag));
                }
                fcListAdd(t, words, (void*)"Ancestor:ItemsControl");
                smWordList(t, values, words, "relative source");
            }
            return smResult(restStart + partStart + fc8Units(fcStrN(t, part, (size_t)(equals - part))) + 1, smRank(t, values, value));
        }
        items = fcListNew(t);
        for (i = 0; i < 5; i++) fcListAdd(t, items, smItem(t, options[i], MK_EXTENSION, "binding option", 0, NULL));
        return smResult(restStart + partStart, partStart == 0 && !part[0] ? items : smRank(t, items, part));
    }
    if (fmIEq(keyword, "templatebinding")) {
        const FmElementDef* target = NULL;
        FcList* props = fcListNew(t);
        for (i = stack->count - 1; i >= 0; i--) {
            SmOpen* o = (SmOpen*)stack->items[i];
            if (fmIEq(o->tag, "ControlTemplate")) { const char* name = smAttr(o, "target"); if (name) target = fmFindTarget(m->sc, name); break; }
        }
        if (target) for (i = 0; i < target->properties->count; i++) { const FmPropDef* p = (const FmPropDef*)target->properties->items[i]; fcListAdd(t, props, smItem(t, p->name, MK_VALUE, smDescribe(t, p), 0, NULL)); }
        for (i = 0; i < (int)(sizeof fmStateProperties / sizeof fmStateProperties[0]); i++) fcListAdd(t, props, smItem(t, fmStateProperties[i].name, MK_VALUE, smDescribe(t, &fmStateProperties[i]), 0, NULL));
        return smResult(restStart, smRank(t, props, rest));
    }
    if (fmIEq(keyword, "enum") || fmIEq(keyword, "static"))
        return strchr(rest, ':') || strchr(rest, '.') ? smResult(0, fcListNew(t)) : smResult(restStart, smRank(t, smPrefixes(m, info), rest));
    return smResult(0, fcListNew(t));
}

/* the classes a DataType names: the prefixes, and after `prefix:` the classes of its namespace */
static SmResult smDataTypes(SmCtx* m, SmInfo* info, const char* typed, int valueStart) {
    FcCtx* t = m->t;
    const char* colon = strchr(typed, ':');
    FcList* items = fcListNew(t);
    const char* ns;
    int i;
    if (!colon) return smResult(valueStart, smRank(t, smPrefixes(m, info), typed));
    if (!m->ps || !m->info) return smResult(0, items);
    ns = smPrefixNamespace(info, typed, (size_t)(colon - typed));
    if (!ns) return smResult(0, items);
    {
        const FdxIndex* index = ((const FmdState*)m->ps->derived)->index;
        for (i = 0; i < index->order->count; i++) {
            const FdxClass* k = (const FdxClass*)index->order->items[i];
            if (k->kind == FDX_ENUM || !k->ns || strcmp(k->ns, ns) != 0) continue;
            fcListAdd(t, items, smItem(t, k->simple, MK_VALUE, k->name, 0, NULL));
        }
    }
    return smResult(valueStart + fc8Units(fcStrN(t, typed, (size_t)(colon - typed))) + 1, smRank(t, items, colon + 1));
}

static SmResult smValues(SmCtx* m, SmOpen* tag, const char* attribute, FcList* stack, SmInfo* info, int valueStart, int offset) {
    FcCtx* t = m->t;
    const char* typed = smSub(m, valueStart, offset);
    const char* brace = strrchr(typed, '{');
    const FmElementDef* target;
    const FmPropDef* property = NULL;
    FcList* items = fcListNew(t);
    int i;
    if (brace && !strchr(brace, '}')) return smExtensionValues(m, stack, info, brace + 1, valueStart + fc8Units(fcStrN(t, typed, (size_t)(brace - typed))) + 1);
    if (typed[0] == '[' && !strchr(typed, ' ')) return smResult(valueStart + 1, smRank(t, smPrefixes(m, info), typed + 1));
    target = smTargetOf(m, stack);
    if (fmIEq(tag->tag, "converter") && fmIEq(attribute, "type")) items = smPrefixes(m, info);
    else if ((fmIEq(tag->tag, "style") || fmIEq(tag->tag, "controltemplate")) && fmIEq(attribute, "target")) {
        FmSchema* s = fmSchema(m->sc);
        for (i = 0; i < s->elements->count; i++) { FmElementDef* d = (FmElementDef*)s->elements->items[i]; if (!fmIsPart(d)) fcListAdd(t, items, smItem(t, d->tag, MK_VALUE, NULL, 0, NULL)); }
        fcListAdd(t, items, smItem(t, "Element", MK_VALUE, NULL, 0, NULL));
    } else if (fmIEq(tag->tag, "style") && fmIEq(attribute, "basedon")) smWordList(t, items, info->styles, "style");
    else if ((fmIEq(tag->tag, "setter") || fmIEq(tag->tag, "trigger") || fmIEq(tag->tag, "condition")) && fmIEq(attribute, "property")) {
        if (target) {
            for (i = 0; i < target->properties->count; i++) { const FmPropDef* p = (const FmPropDef*)target->properties->items[i]; fcListAdd(t, items, smItem(t, p->name, MK_VALUE, smDescribe(t, p), 0, NULL)); }
            if (!fmIEq(tag->tag, "setter")) for (i = 0; i < (int)(sizeof fmStateProperties / sizeof fmStateProperties[0]); i++) fcListAdd(t, items, smItem(t, fmStateProperties[i].name, MK_VALUE, "state", 0, NULL));
        }
    } else if ((fmIEq(tag->tag, "setter") || fmIEq(tag->tag, "trigger") || fmIEq(tag->tag, "condition")) && fmIEq(attribute, "value")) {
        const char* propertyName = smAttr(tag, "property");
        property = !propertyName ? NULL : (target ? fmProperty(target, propertyName) : NULL);
        if (propertyName && !property) property = fmStateProperty(propertyName);
    } else if (fmIEq(attribute, "datatype") && (fmIEq(tag->tag, "window") || fmIEq(tag->tag, "view") || fmIEq(tag->tag, "datatemplate"))) return smDataTypes(m, info, typed, valueStart);
    else if (fmIEq(tag->tag, "window") && fmRootProperty(attribute)) property = fmRootProperty(attribute);
    else {
        const FmElementDef* def = fmIEq(tag->tag, "collectionview") ? fmSchema(m->sc)->collectionView : fmRootDef(m->sc, tag->tag) ? fmRootDef(m->sc, tag->tag) : smFindDef(m, tag->tag);
        if (def && fmEvent(def, attribute)) smWordList(t, items, info->handlers, "handler");
        else property = def ? fmProperty(def, attribute) : NULL;
    }
    if (property) items = smValuesOf(m, property, info);
    if (property && property->unit) {
        /* a number is typed: it with the units of the member (`700` - 700ms, 700s, ...) */
        const char* const* units = smUnitsOf(t, property);
        size_t n = typed[0] == '-' ? 1 : 0;
        while ((typed[n] >= '0' && typed[n] <= '9') || (n > 0 && typed[n] == '.')) n++;
        if (n > 0 && typed[n - 1] >= '0' && typed[n - 1] <= '9')
            for (i = 0; units[i] && units[i][0]; i++) fcListInsert(t, items, i, smItem(t, fcFmt(t, "%s%s", fcStrN(t, typed, n), units[i]), MK_VALUE, "a value with its unit", 0, NULL));
    }
    return smResult(valueStart, smRank(t, items, typed));
}

typedef enum SmState { SS_TEXT, SS_TAGNAME, SS_CLOSETAGNAME, SS_INTAG, SS_ATTRNAME, SS_AFTEREQUALS, SS_VALUE } SmState;

/* a start tag of the tree as the completion sees it: its name and the attributes whose value is complete (raw text of the value; the last of a name wins) and
 * the switches (`typing`: not the one whose name ends at the end of the text, it is being typed) */
static SmOpen* smOpenOf(SmCtx* m, const FmpNode* x, bool typing) {
    SmOpen* o = smOpenNew(m->t);
    int k;
    o->tag = x->name;
    for (k = 0; k < x->attrs->count; k++) {
        const FmpAttr* a = (const FmpAttr*)x->attrs->items[k];
        if (a->quoted && a->closed) smSetAttr(m->t, o, a->name, smSub(m, a->valueStart + 1, a->valueEnd - 1));
        else if (a->bare && !(typing && k == x->attrs->count - 1)) smSetAttr(m->t, o, a->name, a->value);
    }
    return o;
}

/* smSuggest: the text up to the caret is parsed (markupparse.c, as far as it goes: the tree and where the parser stopped say what is being typed
 * - a tag name, an attribute, a value - and which elements are open around it) */
static SmResult smSuggest(SmCtx* m, int offset) {
    FcCtx* t = m->t;
    FcList* stack = fcListNew(t);
    SmState state = SS_TEXT;
    SmOpen* tag = NULL;
    int wordStart = 0, valueStart = 0, i = 0;
    const char* attribute = "";
    SmInfo* info;
    SmOpen* parent;
    FmpDoc* doc;
    if (offset < 0) offset = 0;
    if (offset > m->n) offset = m->n;
    doc = fmpParse(t, m->s, offset);
    for (i = 0; i < doc->open->count; i++) {
        const FmpNode* x = (const FmpNode*)doc->open->items[i];
        if (x == doc->tag) continue;   /* (the start tag that is being typed is not an ancestor) */
        fcListAdd(t, stack, smOpenOf(m, x, false));
    }
    switch (doc->state) {
        case FMP_S_TAGNAME:
            state = SS_TAGNAME;
            wordStart = doc->wordStart;
            /* (the caret stands right behind a `<`: what follows it decides - the start of a comment, a declaration or an instruction offers nothing, an end tag offers its closing) */
            if (wordStart == offset && offset < m->n && (m->s[offset] == '!' || m->s[offset] == '?')) return smResult(0, fcListNew(t));
            if (wordStart == offset && offset < m->n && m->s[offset] == '/') { state = SS_CLOSETAGNAME; wordStart = offset + 1; }
            break;
        case FMP_S_CLOSETAG: state = SS_CLOSETAGNAME; wordStart = doc->wordStart; break;
        case FMP_S_INTAG: state = SS_INTAG; tag = smOpenOf(m, doc->tag, false); break;
        case FMP_S_ATTRNAME: state = SS_ATTRNAME; wordStart = doc->wordStart; tag = smOpenOf(m, doc->tag, wordStart < offset && !(wordStart + 1 == offset && m->s[wordStart] == '!')); break;
        case FMP_S_AFTERNAME: state = SS_INTAG; tag = smOpenOf(m, doc->tag, false); break;   /* (a name and a blank: a switch - the next attribute, or its `=`) */
        case FMP_S_AFTEREQUALS: state = SS_AFTEREQUALS; break;
        case FMP_S_VALUE: state = SS_VALUE; valueStart = doc->valueStart; attribute = doc->attribute; tag = smOpenOf(m, doc->tag, false); break;
        case FMP_S_SKIPPED: return smResult(0, fcListNew(t));   /* (inside a comment, a processing instruction, a declaration) */
        case FMP_S_TEXT: break;
    }
    info = smReadInfo(m);
    smUseProject(m, info);
    parent = stack->count > 0 ? (SmOpen*)stack->items[stack->count - 1] : NULL;
    switch (state) {
        case SS_TAGNAME: return smResult(wordStart, smRank(t, smElementsIn(m, parent), smSub(m, wordStart, offset)));
        case SS_CLOSETAGNAME: {
            FcList* items = fcListNew(t);
            if (!parent) return smResult(0, items);
            fcListAdd(t, items, smItem(t, fcFmt(t, "%s>", parent->tag), MK_ELEMENT, fcFmt(t, "closes <%s>", parent->tag), 0, NULL));
            return smResult(wordStart, items);
        }
        case SS_INTAG: return smResult(offset, smAttributesOf(m, tag, stack, false));
        case SS_ATTRNAME: return smResult(wordStart, smRank(t, smAttributesOf(m, tag, stack, m->s[wordStart] == '!'), smSub(m, wordStart, offset)));
        case SS_VALUE: return smValues(m, tag, attribute, stack, info, valueStart, offset);
        default: return smResult(0, fcListNew(t));
    }
}

static void svMarkupCompletionIn(SvServer* S, const uint16_t* text, int n, int offset, FcBuf* b, FcList* sources) {
    SmCtx m;
    SmResult r;
    FcList* old;
    int i;
    m.t = S->lang.tmp;
    m.sc = &S->lang.pctx;
    m.s = text;
    m.n = n;
    m.info = NULL;
    m.ps = NULL;
    old = sources ? svMarkupEnter(sources) : NULL;
    FC_TRY(m.t) {
        r = smSuggest(&m, offset);
    } FC_CATCH(m.t) {
        if (sources) svMarkupLeave(old);
        fcRethrow(m.t);
    } FC_END_TRY;
    if (sources) svMarkupLeave(old);
    fcBufFmt(b, "{\"replaceStart\":%d,\"items\":[", r.replaceStart);
    for (i = 0; i < r.items->count; i++) {
        SmItem* it = (SmItem*)r.items->items[i];
        if (i) fcBufChar(b, ',');
        fcBufStr(b, "{\"text\":");
        svJsonEsc(b, it->text);
        fcBufFmt(b, ",\"kind\":\"%s\",\"caretBack\":%d", smKindNames[it->kind], it->caretBack);
        if (it->detail) { fcBufStr(b, ",\"detail\":"); svJsonEsc(b, it->detail); }
        if (it->display) { fcBufStr(b, ",\"display\":"); svJsonEsc(b, it->display); }
        fcBufChar(b, '}');
    }
    fcBufStr(b, "]}");
}

/* ---- the model of the designer (spark.markup, ROADMAP_IDE F4): `markupModel` and `markupAttributes` ---- */

/* The elements read straight from the text, also while it is half typed (it never fails) - for an
 * editor that changes attributes in place without rewriting the file. Offsets in UTF-16 units. */
typedef struct SmTAttr { const char* name; const char* value; int nameStart, valueStart, valueEnd; bool bare; } SmTAttr;
typedef struct SmTElem { const char* tag; int start, startTagEnd, end, insertAt, parent, line; bool selfClosing; FcList* attrs; } SmTElem;

static bool smTStarts(const uint16_t* s, int n, int at, const char* w) { int i; for (i = 0; w[i]; i++) if (at + i >= n || s[at + i] != (uint16_t)w[i]) return false; return true; }
/* the value of an attribute without its entities (&quot; &apos; &lt; &gt; &#10; &amp;) */
static const char* smTUnescape(FcCtx* t, const uint16_t* s, int from, int to) {
    static const char* const ents[] = { "&quot;", "\"", "&apos;", "'", "&lt;", "<", "&gt;", ">", "&#10;", "\n", "&amp;", "&", NULL };
    FcBuf b = {0};
    int i = from, k;
    fcBufStr(&b, "");
    while (i < to) {
        bool done = false;
        if (s[i] == '&') {
            for (k = 0; ents[k]; k += 2) {
                int len = (int)strlen(ents[k]);
                if (i + len <= to && smTStarts(s, to, i, ents[k])) { fcBufStr(&b, ents[k + 1]); i += len; done = true; break; }
            }
        }
        if (!done) { fcBufUnit(&b, s[i]); i++; }
    }
    return fcBufDone(t, &b);
}
static int smTLine(const uint16_t* s, int at) { int line = 1, i; for (i = 0; i < at; i++) if (s[i] == '\n') line++; return line; }

/* the elements of the tree of the parser (markupparse.c) in the shape the designer's model has - offsets in UTF-16 units; an attribute
 * is there when its value is in quotes (its text is what is between them, without entities) or when it is a switch (`bare`: nameStart is where it starts - its
 * `!` or its name -, the value "true" or "false", valueStart and valueEnd the end of the name) */
static FcList* smTElements(FcCtx* t, const uint16_t* s, int n) {
    FmpDoc* doc = fmpParse(t, s, n);
    FcList* result = fcListNew(t);
    int i, k;
    for (i = 0; i < doc->elements->count; i++) {
        const FmpNode* x = (const FmpNode*)doc->elements->items[i];
        SmTElem* e = (SmTElem*)fcAlloc(t, sizeof *e);
        e->tag = x->name;
        e->attrs = fcListNew(t);
        e->start = x->start;
        e->line = smTLine(s, x->start);
        e->parent = x->parent ? x->parent->order : -1;
        e->startTagEnd = x->startTagEnd;
        e->end = x->end;
        e->selfClosing = x->selfClosing;
        e->insertAt = x->insertAt;
        for (k = 0; k < x->attrs->count; k++) {
            const FmpAttr* at = (const FmpAttr*)x->attrs->items[k];
            SmTAttr* a;
            if (!at->quoted && !at->bare) continue;
            a = (SmTAttr*)fcAlloc(t, sizeof *a);
            a->name = at->name;
            a->bare = at->bare;
            a->value = at->bare ? at->value : smTUnescape(t, s, at->valueStart + 1, at->closed ? at->valueEnd - 1 : at->valueEnd);
            a->nameStart = at->bare ? fmpAttrStart(at) : at->nameStart;
            a->valueStart = at->bare ? at->nameEnd : at->valueStart;
            a->valueEnd = at->bare ? at->nameEnd : at->valueEnd;
            fcListAdd(t, e->attrs, a);
        }
        fcListAdd(t, result, e);
    }
    return result;
}

/* `markupModel`: path, text? (else the open document, else the file), preview? (true: also the script of the design view), width?, height? (the
 * size of the picture of the design view instead of the markup's Width/Height - the size of the pane that shows it). Result:
 * {"elements":[{"tag","line","start","startTagEnd","end","insertAt","selfClosing","parent","attributes":[{"name","value","nameStart","valueStart","valueEnd","switch"?}]}],
 *   ("switch": true: written without a value, `Docked` or `!Docked`: "value" is "true" or "false", nameStart..valueEnd is all of it with its `!`)
 *  "problems":[{"line","column","code","message"}] (column and code: of the problems of Bind), "preview": the script | null, "previewLines":[the line of the element of each `@N` the script prints],
 *  "previewSandbox": the policy the script is to run with (`fire --sandbox`, FIRE_SANDBOX: "design" and the categories the classes of the elements ask for with [DesignAllow]) | null}
 * `real` (with preview): the classes of the project run in the script - the files of the project that only declare are included, the script sets UI.Design.Active; a class that
 * throws ends it with `@fail <class>|<message>` and exit code 3, `skip` {class: reason} asks again with those as placeholders (docs/spec/SANDBOX.md).
 * `defaults` [element] (with preview): after the picture the script makes a fresh instance of each element class it runs that is not among these and prints its values
 * (`@default <element>|<attribute>|<value>`, then `@defaults <element>` or `@defaults <element>|<message>`: fmDefaultsCode) - the defaults of the Properties panel */
static void svMarkupModel(SvServer* S, FcJson* params, FcBuf* b, FcCtx* mc) {
    FcCtx t;
    const char* path = params ? svJStr(params, "path") : NULL;
    FcJson* wantPreview = params ? fcJsonGet(params, "preview") : NULL;
    uint8_t* bytes;
    size_t n = 0;
    FcU16 u = {0};
    FcList* elements;
    FcList* volatile problems;
    FcList* lines;
    const char* volatile script = NULL;
    const char* volatile sandbox = NULL;
    volatile bool other = false;
    FcList* sources;
    FcList* contextOld = NULL;
    double width = 0, height = 0;
    int i, k;
    if (!path) fcThrow(mc, FC_ERR_INTERNAL, 0, 0, NULL, "params");
    svJNum(params, "width", &width);
    svJNum(params, "height", &height);
    bytes = svBytesOf(S, path, svJStr(params, "text"), &n);
    if (!bytes) fcThrow(mc, FC_ERR_INTERNAL, 0, 0, NULL, "document");
    fcCtxInit(&t);
    fcDecodeText(bytes, n, &u);
    free(bytes);
    elements = smTElements(&t, u.p, u.len);
    problems = fcListNew(&t);
    lines = fcListNew(&t);
    sources = svMarkupSources(&t, S, svMarkupProjectOf(S, path, params), NULL, path, u.p, u.len);
    if (sources) { gxInit(); gxLock(); contextOld = fmbSetContext(sources); }
    FC_TRY(&t) {
        FmDocument* doc = fmbBind(&t, u.p, u.len);
        if (fmDiagsHaveErrors(doc->diagnostics)) problems = doc->diagnostics;
        else {
            problems = doc->diagnostics;   /* (the warnings only: the script is made all the same) */
            /* (the program's script first: its mistakes are the ones of the file; the preview leaves out what it would not run) */
            fmUiGenerateScript(&t, doc, path);
            if (wantPreview && wantPreview->kind == FJ_BOOL && wantPreview->b) {
                FmDocument* shown = fmbBind(&t, u.p, u.len);
                /* (the design view lays the interface out in the size of its pane, as the window of the program is laid out when it is resized) */
                if (width >= 1 && width <= 16384) shown->width = (int)width;
                if (height >= 1 && height <= 16384) shown->height = (int)height;
                FcJson* real = params ? fcJsonGet(params, "real") : NULL;
                /* `defaults` [tags]: the script also reads the defaults of the designer, of the elements that are not among these (fmDefaultsCode) */
                FcJson* given = params ? fcJsonGet(params, "defaults") : NULL;
                FcList* known = NULL;
                if (given && given->kind == FJ_ARR) {
                    int q;
                    known = fcListNew(&t);
                    for (q = 0; q < given->items->count; q++) {
                        FcJson* x = (FcJson*)given->items->items[q];
                        if (x && x->kind == FJ_STR && x->s) fcListAdd(&t, known, (void*)x->s);
                    }
                }
                if (real && real->kind == FJ_BOOL && real->b) {
                    /* the classes of the project run in the preview (docs/spec/SANDBOX.md): `skip` {class: reason} are those that failed before */
                    FcJson* skip = fcJsonGet(params, "skip");
                    FcList* pairs = fcListNew(&t);
                    int q;
                    for (q = 0; skip && skip->kind == FJ_OBJ && skip->keys && q < skip->keys->count; q++) {
                        FcJson* reason = (FcJson*)skip->items->items[q];
                        fcListAdd(&t, pairs, (void*)skip->keys->items[q]);
                        fcListAdd(&t, pairs, (void*)(reason && reason->kind == FJ_STR && reason->s ? reason->s : ""));
                    }
                    script = fmUiGeneratePreviewReal(&t, shown, path, lines, svPreviewIncludes(&t, S, svMarkupProjectOf(S, path, params), path), pairs, known);
                } else script = fmUiGeneratePreview(&t, shown, path, lines, known);
                sandbox = fmPreviewSandbox(&t, shown);
            }
        }
    } FC_CATCH(&t) {
        if (t.err.kind != FC_ERR_MARKUP) other = true;
        else problems = t.err.list ? t.err.list : fcListNew(&t);
        script = NULL;
    } FC_END_TRY;
    if (sources) { fmbSetContext(contextOld); gxUnlock(); }
    if (other) {
        fcU16Free(&u);
        fcCtxFree(&t);
        fcThrow(mc, FC_ERR_INTERNAL, 0, 0, NULL, "internal");
    }
    fcBufStr(b, "{\"elements\":[");
    for (i = 0; i < elements->count; i++) {
        const SmTElem* e = (const SmTElem*)elements->items[i];
        if (i) fcBufChar(b, ',');
        fcBufStr(b, "{\"tag\":");
        svJsonEsc(b, e->tag);
        fcBufFmt(b, ",\"line\":%d,\"start\":%d,\"startTagEnd\":%d,\"end\":%d,\"insertAt\":%d,\"selfClosing\":%s,\"parent\":%d,\"attributes\":[",
                 e->line, e->start, e->startTagEnd, e->end, e->insertAt, e->selfClosing ? "true" : "false", e->parent);
        for (k = 0; k < e->attrs->count; k++) {
            const SmTAttr* a = (const SmTAttr*)e->attrs->items[k];
            if (k) fcBufChar(b, ',');
            fcBufStr(b, "{\"name\":");
            svJsonEsc(b, a->name);
            fcBufStr(b, ",\"value\":");
            svJsonEsc(b, a->value);
            fcBufFmt(b, ",\"nameStart\":%d,\"valueStart\":%d,\"valueEnd\":%d%s}", a->nameStart, a->valueStart, a->valueEnd, a->bare ? ",\"switch\":true" : "");
        }
        fcBufStr(b, "]}");
    }
    fcBufStr(b, "],\"problems\":[");
    for (i = 0; i < problems->count; i++) {
        const FmDiag* d = (const FmDiag*)problems->items[i];
        if (i) fcBufChar(b, ',');
        fcBufFmt(b, "{\"line\":%d,", d->line);
        if (d->code) fcBufFmt(b, "\"column\":%d,\"code\":\"E%d\",", d->col, d->code);
        if (d->warning) fcBufStr(b, "\"severity\":\"warning\",");
        fcBufStr(b, "\"message\":");
        svJsonEsc(b, d->message);
        fcBufChar(b, '}');
    }
    fcBufStr(b, "],\"preview\":");
    if (script) svJsonEsc(b, script); else fcBufStr(b, "null");
    fcBufStr(b, ",\"previewLines\":[");
    for (i = 0; script && i < lines->count; i++) fcBufFmt(b, "%s%d", i ? "," : "", (int)(intptr_t)lines->items[i]);
    fcBufStr(b, "],\"previewSandbox\":");
    if (script && sandbox) svJsonEsc(b, sandbox); else fcBufStr(b, "null");
    fcBufStr(b, "}");
    fcU16Free(&u);
    fcCtxFree(&t);
}

/* the editor of an attribute in the designer's property grid: its kind and choices from the schema */
static void smAttrKind(FcBuf* b, const FmPropDef* p, bool event) {
    int i;
    if (event) { fcBufStr(b, ",\"kind\":\"event\""); return; }
    if (!p) { fcBufStr(b, ",\"kind\":\"text\""); return; }
    switch (p->kind) {
        case PK_Bool: fcBufStr(b, ",\"kind\":\"bool\""); return;
        case PK_Int: fcBufStr(b, ",\"kind\":\"integer\""); return;
        case PK_Number: fcBufStr(b, ",\"kind\":\"number\""); return;
        case PK_Any: fcBufStr(b, p->unit ? ",\"kind\":\"number\"" : ",\"kind\":\"text\""); return;
        case PK_Color: fcBufStr(b, ",\"kind\":\"color\""); return;
        case PK_Orientation: fcBufStr(b, ",\"kind\":\"choice\",\"choices\":[\"Horizontal\",\"Vertical\"]"); return;
        case PK_Enum:
            fcBufStr(b, p->flags ? ",\"kind\":\"flags\",\"choices\":[" : ",\"kind\":\"choice\",\"choices\":[");
            {
                bool first = true;
                for (i = 0; p->choices && p->choices[i]; i++) {
                    if (p->flags && p->flagNone && !strcmp(p->choices[i], p->flagNone)) continue;   /* (no check box for None: none checked is None) */
                    if (!first) fcBufChar(b, ',');
                    first = false;
                    svJsonEsc(b, p->choices[i]);
                }
            }
            fcBufChar(b, ']');
            return;
        default: fcBufStr(b, ",\"kind\":\"text\""); return;
    }
}

/* What the handler of an event looks like: "parameters" ("any sender, int x"), and when it gives back a value "returns" (its type) and "result" (what the empty
 * handler of the generated class gives back); "common": an event every element has. */
static void smEventJson(FcCtx* t, FcBuf* b, const FmElementDef* every, const FmEventDef* e) {
    fcBufStr(b, ",\"parameters\":");
    svJsonEsc(b, fcFmt(t, "any sender%s", fmParameters(t, e)));
    if (e->ret) {
        fcBufStr(b, ",\"returns\":");
        svJsonEsc(b, e->ret);
        fcBufStr(b, ",\"result\":");
        svJsonEsc(b, e->retDefault ? e->retDefault : "undefined");
    }
    if (every && fmEvent(every, e->name)) fcBufStr(b, ",\"common\":true");
}

/* `markupAttributes`: tag, ancestors? (the tags around it, outermost first). Result {"known","attributes":[{"name","kind","choices"?,"detail"?,"category","default"?,
 * "parameters"?,"returns"?,"result"?,"common"?}],"element"?}: (the last four: smEventJson)
 * what the schema has for the element (smAttributesFor), with the editor of each value - the properties of spark's designer.
 * category: "" (its own), "layout" (Grid.Row, DockPanel.Dock: the container's), "events"; default: the value while the attribute is not given, as markup
 * text (the [Default v] of the member: `Anchor` "Top, Left"; the designer prefers the value of a fresh instance, `@default` of markupModel). `element`: the name of the
 * element the `@default` lines of markupModel's script give for the tag (a class of the project: its qualified name). `known` false: no element of the markup. */
static void svMarkupAttributes(SvServer* S, FcJson* params, FcBuf* b, FcCtx* mc) {
    SmCtx m;
    const char* tag = params ? svJStr(params, "tag") : NULL;
    FcJson* anc = params ? fcJsonGet(params, "ancestors") : NULL;
    FcList* stack;
    FcList* infos;
    const FmElementDef* def;
    bool root, window, known;
    FcU16 keep = {0};
    FcList* held = NULL;
    bool haveKeep = false, locked = false;
    int i;
    if (!tag) fcThrow(mc, FC_ERR_INTERNAL, 0, 0, NULL, "params");
    m.t = S->lang.tmp;
    m.sc = &S->lang.pctx;
    m.s = NULL;
    m.n = 0;
    m.info = NULL;
    m.ps = NULL;
    /* a prefixed tag (`local:Toolbar`): `path` (and `text`, else the document or the file) says what its prefixes name, the project (`key`, else the document's) what the class has */
    if (strchr(tag, ':') && svJStr(params, "path")) {
        const char* path = svJStr(params, "path");
        size_t bn = 0;
        uint8_t* bytes = svBytesOf(S, path, svJStr(params, "text"), &bn);
        if (bytes) {
            FcU16 u = {0};
            FcList* sources;
            fcDecodeText(bytes, bn, &u);
            free(bytes);
            m.s = u.p;
            m.n = u.len;
            sources = svMarkupSources(m.t, S, svMarkupProjectOf(S, path, params), NULL, path, u.p, u.len);
            if (sources) {   /* (the cache of the binder holds the schema: the lock stays until the answer is made) */
                held = svMarkupEnter(sources);
                locked = true;
                smUseProject(&m, smReadInfo(&m));
            }
            keep = u;
            haveKeep = true;
        }
    }
    stack = fcListNew(m.t);
    if (anc && anc->kind == FJ_ARR)
        for (i = 0; i < anc->items->count; i++) {
            FcJson* a = (FcJson*)anc->items->items[i];
            SmOpen* o;
            if (a->kind != FJ_STR) continue;
            o = smOpenNew(m.t);
            o->tag = a->s;
            fcListAdd(m.t, stack, o);
        }
    infos = smAttributesFor(&m, tag, stack);
    window = fmIEq(tag, "Window");
    root = window || fmIEq(tag, "View");
    def = root ? NULL : fmIEq(tag, "CollectionView") ? fmSchema(m.sc)->collectionView : smFindDef(&m, tag);
    known = infos->count > 0 || def != NULL || fmIEq(tag, "Resources");
    fcBufFmt(b, "{\"known\":%s,\"attributes\":[", known ? "true" : "false");
    for (i = 0; i < infos->count; i++) {
        const SmAttrInfo* a = (const SmAttrInfo*)infos->items[i];
        const FmPropDef* p = def ? fmProperty(def, a->name) : window ? fmRootProperty(a->name) : NULL;
        const FmElementDef* events = root ? fmRootDef(m.sc, tag) : def;   /* (the events of the window or the view itself) */
        bool event = events && !p && fmEvent(events, a->name) != NULL;
        if (i) fcBufChar(b, ',');
        fcBufStr(b, "{\"name\":");
        svJsonEsc(b, a->name);
        smAttrKind(b, p, event);
        if (a->detail) { fcBufStr(b, ",\"detail\":"); svJsonEsc(b, a->detail); }
        if (event) smEventJson(m.t, b, root && window ? NULL : fmSchema(m.sc)->elementTarget, fmEvent(events, a->name));
        fcBufFmt(b, ",\"category\":\"%s\"", event ? "events" : strchr(a->name, '.') ? "layout" : "");
        if (p && p->shown) { fcBufStr(b, ",\"default\":"); svJsonEsc(b, p->shown); }
        fcBufChar(b, '}');
    }
    fcBufChar(b, ']');
    /* (the element the `@default` lines of the preview are of: fmDefaultsCode) */
    if (def && def->tag) { fcBufStr(b, ",\"element\":"); svJsonEsc(b, def->tag); }
    fcBufChar(b, '}');
    if (locked) svMarkupLeave(held);
    if (haveKeep) fcU16Free(&keep);
}

static void svMarkupCompletion(SvServer* S, SvDoc* d, int offset, FcBuf* b) {
    svMarkupCompletionIn(S, d->text->p, d->text->len, offset, b, svMarkupSources(S->lang.tmp, S, svFindProject(S, d->project), NULL, NULL, NULL, 0));
}

/* ---- the toolbox of the designer: `markupElements` ---- */

/* how a container lays out its children, by the class it derives from (the strategy of the designer's drop: docs/tools/spark.md "The markup designer") */
/* does a class from k up to (not including) `base` override ArrangeCore - a panel that places its children itself (ToolStrip), not at Left/Top */
static bool smArrangesItself(FmdState* st, const FdxClass* k, const char* base) {
    FcList* chain = fdxChain(st->index, k, NULL);
    int ci, i;
    for (ci = 0; ci <= chain->count; ci++) {
        const FdxClass* c = ci == 0 ? k : (const FdxClass*)chain->items[ci - 1];
        if (!strcmp(c->name, base)) return false;
        for (i = 0; c->members && i < c->members->count; i++) {
            const FdxMember* m = (const FdxMember*)c->members->items[i];
            if (m->kind == FDX_METHOD && m->isOverride && !strcmp(m->name, "ArrangeCore")) return true;
        }
    }
    return false;
}
static const char* smLayoutOf(const FmElementDef* d, FmdState* st) {
    static const char* const bases[] = { "UI.Grid", "grid", "UI.DockPanel", "dock", "UI.StackPanel", "stack", "UI.WrapPanel", "wrap", "UI.FlowPanel", "flow", "UI.Panel", "canvas", NULL };
    const FdxClass* k;
    int i;
    if (d->children == CM_Single) return "single";
    if (d->children == CM_Parts) return "parts";
    if (d->children != CM_Elements) return "";
    k = st && d->cls ? fdxClassGet(st->index, d->cls) : NULL;
    for (i = 0; k && bases[i]; i += 2)
        if (fmdIsA(st, k, bases[i])) {
            /* (a Panel that arranges its children itself, a ToolStrip, is no absolute container: they follow one another) */
            if (!strcmp(bases[i + 1], "canvas") && smArrangesItself(st, k, bases[i])) return "stack";
            return bases[i + 1];
        }
    return "stack";
}
/* does the class draw its children by ZIndex (a UI.Panel: Panel.ZOrder) */
static bool smIsPanel(const FmElementDef* d, FmdState* st) {
    const FdxClass* k = st && d->cls ? fdxClassGet(st->index, d->cls) : NULL;
    return k && d->children == CM_Elements && fmdIsA(st, k, "UI.Panel");
}
static void smElementJson(FcBuf* b, const char* tag, const FmElementDef* d, FmdState* st, bool* first) {
    static const char* const modes[] = { "none", "elements", "single", "parts" };
    int i;
    if (!*first) fcBufChar(b, ',');
    *first = false;
    fcBufStr(b, "{\"tag\":");
    svJsonEsc(b, tag);
    fcBufStr(b, ",\"class\":");
    svJsonEsc(b, d->cls ? d->cls : "");
    fcBufFmt(b, ",\"children\":\"%s\",\"layout\":\"%s\",\"panel\":%s,\"max\":%d,\"custom\":%s,\"package\":", modes[d->children], smLayoutOf(d, st), smIsPanel(d, st) ? "true" : "false",
              d->maxChildren, d->custom ? "true" : "false");
    if (d->package) svJsonEsc(b, d->package); else if (d->custom) fcBufStr(b, "\"\""); else fcBufStr(b, "\"ui\"");
    fcBufStr(b, ",\"parts\":[");
    for (i = 0; d->children == CM_Parts && d->partTags && d->partTags[i]; i++) { if (i) fcBufChar(b, ','); svJsonEsc(b, d->partTags[i]); }
    fcBufStr(b, "]}");
}
/* `markupElements`: path, text? (else the open document, else the file), key?. Result {"elements":[{"tag","class","children":"none|elements|single|parts",
 * "layout":"grid|dock|stack|wrap|flow|canvas|single|parts|"" (how a container places its children; canvas: at Left/Top - a UI.Panel that does not arrange them
 * itself), "panel" (a UI.Panel: its children are drawn by ZIndex), "max" (at most so many children; 0: any), "custom" (a class of the
 * project or of a library of it: its tag carries the prefix the document binds, `local:Title`), "package", "parts" (the tags of the parts of a CM_Parts element)}]}: the elements
 * the document can hold (the [Markup] classes of the packages and those of its project, under the prefixes of the document) - the Toolbox of spark's designer. Parts
 * (Item, Column, ...) are not listed on their own. */
static void svMarkupElements(SvServer* S, FcJson* params, FcBuf* b, FcCtx* mc) {
    SmCtx m;
    const char* path = params ? svJStr(params, "path") : NULL;
    FcU16 u = {0};
    FcList* sources = NULL;
    FcList* held = NULL;
    FmSchema* s;
    bool first = true;
    int i, k;
    if (!path) fcThrow(mc, FC_ERR_INTERNAL, 0, 0, NULL, "params");
    m.t = S->lang.tmp;
    m.sc = &S->lang.pctx;
    m.s = NULL;
    m.n = 0;
    m.info = NULL;
    m.ps = NULL;
    {
        size_t bn = 0;
        uint8_t* bytes = svBytesOf(S, path, svJStr(params, "text"), &bn);
        if (bytes) {
            fcDecodeText(bytes, bn, &u);
            free(bytes);
            m.s = u.p;
            m.n = u.len;
            sources = svMarkupSources(m.t, S, svMarkupProjectOf(S, path, params), NULL, path, u.p, u.len);
        }
    }
    if (sources) held = svMarkupEnter(sources);
    FC_TRY(m.t) {
        if (m.s) {
            SmInfo* info = smReadInfo(&m);
            if (sources) smUseProject(&m, info); else m.info = info;
        }
        s = fmSchema(m.sc);
        fcBufStr(b, "{\"elements\":[");
        /* the classes of the project (as smProjectElements offers them: under each prefix that names their namespace) */
        if (m.ps && m.info) {
            FmdState* ps = (FmdState*)m.ps->derived;
            for (i = 0; i < m.ps->elements->count; i++) {
                const FmElementDef* d = (const FmElementDef*)m.ps->elements->items[i];
                const char* dot = d->custom && d->cls ? strrchr(d->cls, '.') : NULL;
                const FdxClass* cls;
                if (!dot || fmIsPart(d)) continue;
                cls = fdxClassGet(ps->index, d->cls);
                if (cls && cls->generated && cls->rootClass && fdxClassGet(ps->index, fcFmt(m.t, "%.*s.%s", (int)(dot - d->cls), d->cls, cls->rootClass))) continue;
                for (k = -1; k < m.info->prefixKeys->count; k++) {
                    const char* key = k < 0 ? "local" : (const char*)m.info->prefixKeys->items[k];
                    const char* ns = k < 0 ? m.info->ownNamespace : (const char*)m.info->prefixValues->items[k];
                    if (ns && strlen(ns) == (size_t)(dot - d->cls) && strncmp(ns, d->cls, (size_t)(dot - d->cls)) == 0)
                        smElementJson(b, fcFmt(m.t, "%s:%s", key, dot + 1), d, ps, &first);
                }
            }
        }
        for (i = 0; i < s->elements->count; i++) {
            const FmElementDef* d = (const FmElementDef*)s->elements->items[i];
            if (fmIsPart(d) || d->custom || !d->cls || !d->cls[0]) continue;
            smElementJson(b, d->tag, d, (FmdState*)s->derived, &first);
        }
        fcBufStr(b, "]}");
    } FC_CATCH(m.t) {
        if (sources) svMarkupLeave(held);
        fcU16Free(&u);
        fcRethrow(m.t);
    } FC_END_TRY;
    if (sources) svMarkupLeave(held);
    fcU16Free(&u);
}
