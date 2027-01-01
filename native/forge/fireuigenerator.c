/* native/forge/fireuigenerator.c - the generator of the interface: an FmDocument as the fire script of the
 * interface (docs/ui/markup.md) - ONE class, the base class of the code-behind, with the elements, the handlers, the data bindings (probes, with the
 * undefined that a broken path passes on) and Run()/Attach(). Whether it writes the code of the design preview is in FmGen. Also the
 * numbers of the markup: how they are read from an attribute (integers, doubles) and written ("0.0###..."). */

/* ---- numbers ---- */

/* the digits of a double for the format "0.0###...": 15 significant digits, trailing zeros dropped; scale: the
 * position of the decimal point */
static void fmDigits15(double a, char* digits, int* scale) {
    char buf[64];
    int k = 0, e, i;
    char* p;
    if (a == 0) { digits[0] = 0; *scale = 0; return; }
    snprintf(buf, sizeof buf, "%.14e", a);
    for (p = buf; *p && *p != 'e'; p++) if (*p >= '0' && *p <= '9') digits[k++] = *p;
    digits[k] = 0;
    e = atoi(p + 1);
    *scale = e + 1;
    for (i = k - 1; i >= 0 && digits[i] == '0'; i--) digits[i] = 0;
}
/* double.ToString("0.0##...") style: at least minFrac, at most maxFrac decimals (RoundNumber: half up on the 15 digits) */
static const char* fmFormatCustom(FcCtx* c, double v, int minFrac, int maxFrac) {
    char d[40];
    int scale, len, pos, i;
    FcBuf b = {0};
    if (isnan(v)) return "NaN";
    if (isinf(v)) return v > 0 ? "Infinity" : "-Infinity";
    fmDigits15(fabs(v), d, &scale);
    len = (int)strlen(d);
    pos = scale + maxFrac;
    i = 0;
    while (i < pos && i < len) i++;
    if (i == pos && pos >= 0 && pos < len && d[pos] >= '5') {
        while (i > 0 && d[i - 1] == '9') i--;
        if (i > 0) d[i - 1]++;
        else { scale++; d[0] = '1'; i = 1; }
    } else {
        if (pos < 0) i = 0;
        while (i > 0 && d[i - 1] == '0') i--;
    }
    if (i == 0) scale = 0;
    d[i] = 0;
    len = i;
    fcBufStr(&b, "");
    if (signbit(v)) fcBufChar(&b, '-');
    if (scale <= 0) fcBufChar(&b, '0');
    else for (i = 0; i < scale; i++) fcBufChar(&b, i < len ? d[i] : '0');
    {
        char frac[64];
        int n = 0;
        for (i = 0; i < maxFrac; i++) {
            int at = scale + i;
            frac[n++] = at >= 0 && at < len ? d[at] : '0';
        }
        while (n > minFrac && frac[n - 1] == '0') n--;
        if (n > 0) { fcBufChar(&b, '.'); fcBufPut(&b, frac, (size_t)n); }
    }
    return fcBufDone(c, &b);
}

/* int.TryParse(text, NumberStyles.AllowLeadingSign or None, CultureInfo.InvariantCulture) */
static bool fmParseIntStyle(const char* p, bool sign, int* out) {
    bool neg = false, any = false;
    int64_t v = 0;
    if (sign && (*p == '+' || *p == '-')) { neg = *p == '-'; p++; }
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p - '0');
        if (v > 2147483648LL) return false;
        p++;
        any = true;
    }
    if (!any || *p) return false;
    if (neg) v = -v;
    if (v > 2147483647LL) return false;
    *out = (int)v;
    return true;
}
/* int.TryParse(text, NumberStyles.HexNumber): white space around, hex digits, the bits of a uint */
static bool fmParseHex(const char* p, int* out) {
    uint64_t v = 0;
    bool any = false;
    while (fmNumWhite(*p)) p++;
    while (isxdigit((unsigned char)*p)) {
        int d = *p >= '0' && *p <= '9' ? *p - '0' : (*p | 0x20) - 'a' + 10;
        v = v * 16 + (uint64_t)d;
        if (v > 0xFFFFFFFFull) return false;
        p++;
        any = true;
    }
    if (!any) return false;
    while (fmNumWhite(*p)) p++;
    if (*p) return false;
    *out = (int)(uint32_t)v;
    return true;
}
/* a number: a sign and a decimal point are allowed, no exponent and no white space - and the names of the infinities and of NaN */
static bool fmParseNumber(const char* t, double* out) {
    const char* p = t;
    bool any = false;
    const char* s = t;
    if (*p == '+' || *p == '-') p++;
    while (*p >= '0' && *p <= '9') { p++; any = true; }
    if (*p == '.') { p++; while (*p >= '0' && *p <= '9') { p++; any = true; } }
    if (any && !*p) { *out = strtod(t, NULL); return true; }
    if (*s == '+' || *s == '-') s++;
    if (fmIEq(t, "Infinity") || fmIEq(t, "+Infinity") || strcmp(t, "\xE2\x88\x9E") == 0) { *out = INFINITY; return true; }
    if (fmIEq(t, "-Infinity") || strcmp(t, "-\xE2\x88\x9E") == 0) { *out = -INFINITY; return true; }
    if (fmIEq(s, "NaN")) { *out = NAN; return true; }
    return false;
}

/* ---- the generator ---- */

/* the binding mode that a markup file gets when its root says none (`Binding="lax|strict"`): 0 lax, 1 strict. The project sets it while its markup is generated
 * (project/workspace.c: settings.markupBinding, else `--types` of the command line, else typeChecking). docs/ui/markup.md "Converters" */
static int fmBindingDefault = 0;

typedef struct FmInfo {
    FmElement* element;
    const FmElementDef* def;
    const char* local;
    const char* field;          /* NULL: none */
    const char* handlerField;
    bool inTemplate;
} FmInfo;

typedef struct FmBinding {
    int index;
    FmInfo* target;
    const FmPropDef* property;
    const FmValue* value;
    const char* source;
    const FmElement* owner;     /* the element whose data context the binding reads: the nearest one above (or itself) with a `DataContext="{Binding ...}"`; NULL: that of the markup */
    const char* converterField;
    bool found;                 /* the source is found from the element at run time (RelativeSource=Parent, Ancestor:...): the element tells when its chain of parents changes */
} FmBinding;

typedef struct FmTemplatePartBinding { const char* part; const char* partProperty; const char* ownerProperty; } FmTemplatePartBinding;

typedef struct FmGen {
    FcCtx* c;
    bool preview;               /* s_preview */
    FcList* previewLines;       /* (the design view of spark) the line of each element of fxAll, in its order (int as pointer); NULL: not wanted */
    FcList* errors;             /* FmDiag* */
    FcList* infoKeys;           /* Dictionary<MarkupElement, Info>: keys and values in insertion order */
    FcList* infoValues;
    FcBuf text;                 /* Writer */
    int indent;
    const FmElement* self;      /* an element root (not in the design view): the generated class is this element, its object is `this` */
    bool strict;                /* the binding mode of the document: strict (a text a converter cannot read is an exception) or lax (it gives undefined, the property keeps its default) */
    const char* dataType;       /* DataType of the root, qualified (the declared class of the data context; NULL: none), with the text as written and the generated class: the strict mode checks it */
    const char* dataTypeText;
    const char* className;
    int parseCount;             /* the variables fxP1, fxP2, ... of the lax conversions that are assigned only when they have a value */
} FmGen;

static FmInfo* fmInfoOf(FmGen* g, const FmElement* e) {
    int i;
    for (i = 0; i < g->infoKeys->count; i++) if (g->infoKeys->items[i] == e) return (FmInfo*)g->infoValues->items[i];
    return NULL;
}
static void fmInfoSet(FmGen* g, FmElement* e, FmInfo* info) {
    int i;
    for (i = 0; i < g->infoKeys->count; i++) if (g->infoKeys->items[i] == e) { g->infoValues->items[i] = info; return; }
    fcListAdd(g->c, g->infoKeys, e);
    fcListAdd(g->c, g->infoValues, info);
}
static FmInfo* fmNewInfo(FmGen* g, FmElement* e, const FmElementDef* def, const char* local, const char* field) {
    FmInfo* info = (FmInfo*)fcAlloc(g->c, sizeof *info);
    info->element = e;
    info->def = def;
    info->local = local;
    info->field = field;
    return info;
}

/* Writer.Line */
static void fmLine(FmGen* g, const char* text) {
    int i;
    if (text[0]) { for (i = 0; i < g->indent * 4; i++) fcBufChar(&g->text, ' '); fcBufStr(&g->text, text); }
    fcBufChar(&g->text, '\n');
}
static void fmLineF(FmGen* g, const char* fmt, ...) {
    va_list ap;
    FcBuf b = {0};
    char tmp[1];
    int n;
    va_start(ap, fmt);
    n = vsnprintf(tmp, 1, fmt, ap);
    va_end(ap);
    b.p = (char*)malloc((size_t)n + 1);
    va_start(ap, fmt);
    vsnprintf(b.p, (size_t)n + 1, fmt, ap);
    va_end(ap);
    fmLine(g, b.p);
    free(b.p);
}

/* Quote: a fire string literal */
static const char* fmUiQuote(FcCtx* c, const char* text) {
    FcBuf b = {0};
    const char* p;
    fcBufChar(&b, '"');
    for (p = text; *p; p++) {
        switch (*p) {
            case '\\': fcBufStr(&b, "\\\\"); break;
            case '"': fcBufStr(&b, "\\\""); break;
            case '\n': fcBufStr(&b, "\\n"); break;
            case '\r': fcBufStr(&b, "\\r"); break;
            case '\t': fcBufStr(&b, "\\t"); break;
            default: fcBufChar(&b, *p);
        }
    }
    fcBufChar(&b, '"');
    return fcBufDone(c, &b);
}

/* TryParseColor: #RRGGBB (or #RGB) */
static bool fmTryParseColor(const char* text, int* r, int* g, int* b) {
    char hex[16];
    int rgb, n;
    *r = *g = *b = 0;
    if (text[0] != '#') return false;
    n = fc8Units(text + 1);
    if (n == 3 && strlen(text + 1) == 3) {
        int k;
        for (k = 0; k < 3; k++) { hex[2 * k] = text[1 + k]; hex[2 * k + 1] = text[1 + k]; }
        hex[6] = 0;
    } else if (n == 6 && strlen(text + 1) == 6) memcpy(hex, text + 1, 7);
    else return false;
    if (!fmParseHex(hex, &rgb)) return false;
    *r = (rgb >> 16) & 0xFF;
    *g = (rgb >> 8) & 0xFF;
    *b = rgb & 0xFF;
    return true;
}

/* the element a bound element stands for (Bind sets it; without, the tag finds it) */
static const FmElementDef* fmElDef(FcCtx* c, const FmElement* e) { return e->def ? e->def : fmFindDef(c, e->tag); }
static void fmError(FmGen* g, int line, const char* message) { fcListAdd(g->c, g->errors, fmDiag(g->c, line, message)); }

static const char* fmJoinChoices(FcCtx* c, const char* const* choices) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, "");
    for (i = 0; choices && choices[i]; i++) { if (i) fcBufStr(&b, ", "); fcBufStr(&b, choices[i]); }
    return fcBufDone(c, &b);
}

/* String.Split with TrimEntries (and RemoveEmptyEntries) on the given separators */
static FcList* fmSplitTrim(FcCtx* c, const char* s, const char* separators, bool removeEmpty) {
    FcList* l = fcListNew(c);
    const char* p = s;
    for (;;) {
        const char* q = p;
        const char* e;
        while (*q && !strchr(separators, *q)) q++;
        e = fmTrim(c, fcStrN(c, p, (size_t)(q - p)));
        if (!removeEmpty || e[0]) fcListAdd(c, l, (void*)e);
        if (!*q) break;
        p = q + 1;
    }
    return l;
}

/* the code of a plain value for a member of type `any`: a number (also with a unit), true or false, a text - in quotes (`'5'`) always a text, as an argument of `[Type ...]` is.
 * A member that holds a quantity ([MarkupUnit "ms"]) takes only a number */
static const char* fmAnyCode(FmGen* g, const FmPropDef* property, const char* text, int line) {
    FcCtx* c = g->c;
    const char* t = fmTrim(c, text);
    size_t n = strlen(t);
    FmNumber number;
    if (fmReadNumber(c, t, &number)) return number.code;
    if (property->unit) {
        fmError(g, line, fcFmt(c, "'%s' needs a number (a plain one counts in '%s') or one with a unit (5%s), not '%s'.", property->name, property->unit, property->unit, text));
        return NULL;
    }
    if (strcmp(t, "true") == 0 || strcmp(t, "false") == 0) return t;
    if (n >= 2 && (t[0] == '\'' || t[0] == '"') && t[n - 1] == t[0]) {
        char q[2] = { t[0], 0 }, qq[3] = { t[0], t[0], 0 };
        return fmUiQuote(c, fmReplace(c, fcStrN(c, t + 1, n - 2), qq, q));
    }
    return fmUiQuote(c, text);
}

/* Convert: the fire expression of a plain value, by the type of the property */
static const char* fmConvert(FmGen* g, const FmPropDef* property, const char* text, int line) {
    FcCtx* c = g->c;
    const char* trimmed = fmTrim(c, text);
    FmNumber number;
    int n, r, gg, b, i;
    double d;
    switch (property->kind) {
        case PK_Any:
            return fmAnyCode(g, property, text, line);
        case PK_Text:
            return fmUiQuote(c, text);
        case PK_Int:
            if (fmParseIntStyle(trimmed, true, &n)) return fcFmt(c, "%d", n);
            if ((fcStartsWith(trimmed, "0x") || fcStartsWith(trimmed, "0X")) && fmParseHex(trimmed + 2, &n)) return fcFmt(c, "0x%X", (unsigned)n);
            if (fmReadNumber(c, trimmed, &number) && number.unit[0] && !number.isFloat) return number.code;   /* `5cm`: as it is (what it converts to is the member's matter) */
            fmError(g, line, fcFmt(c, "'%s' needs a whole number (or {Enum Type.Member}), not '%s'.", property->name, text));
            return NULL;
        case PK_Number:
            if (fmParseNumber(trimmed, &d)) return fmFormatCustom(c, d, 1, 16);
            if (fmReadNumber(c, trimmed, &number) && number.unit[0]) return number.code;
            fmError(g, line, fcFmt(c, "'%s' needs a number (0.5, -2, 100), not '%s'.", property->name, text));
            return NULL;
        case PK_Bool:
            if (fmIEq(trimmed, "true")) return "true";
            if (fmIEq(trimmed, "false")) return "false";
            fmError(g, line, fcFmt(c, "'%s' needs true or false, not '%s'.", property->name, text));
            return NULL;
        case PK_Orientation:
            if (fmIEq(trimmed, "Horizontal")) return "true";
            if (fmIEq(trimmed, "Vertical")) return "false";
            fmError(g, line, fcFmt(c, "'%s' needs Horizontal or Vertical, not '%s'.", property->name, text));
            return NULL;
        case PK_Color:
            if (fmTryParseColor(trimmed, &r, &gg, &b)) return fcFmt(c, "new SolidBrush(UI.Color.Rgb(%d, %d, %d))", r, gg, b);
            if (fmParseIntStyle(trimmed, true, &n)) return fcFmt(c, "new SolidBrush(%d)", n);
            fmError(g, line, fcFmt(c, "'%s' needs a colour like #RRGGBB (or a whole number or {Enum Type.Member}), not '%s'.", property->name, text));
            return NULL;
        case PK_Pen: {
            FcList* parts = fmSplitTrim(c, trimmed, ",", false);
            const char* colorCode = NULL;
            int width;
            const char* p0 = (const char*)parts->items[0];
            if (fmTryParseColor(p0, &r, &gg, &b)) colorCode = fcFmt(c, "UI.Color.Rgb(%d, %d, %d)", r, gg, b);
            else if (fmParseIntStyle(p0, true, &n)) colorCode = fcFmt(c, "%d", n);
            if (colorCode && parts->count == 1) return fcFmt(c, "new Pen(%s)", colorCode);
            if (colorCode && parts->count == 2 && fmParseIntStyle((const char*)parts->items[1], false, &width) && width > 0) return fcFmt(c, "new Pen(%s, %d)", colorCode, width);
            fmError(g, line, fcFmt(c, "'%s' needs a pen like #RRGGBB or #RRGGBB,3 (colour and width), not '%s'.", property->name, text));
            return NULL;
        }
        case PK_Thickness: {
            FcList* numbers = fmSplitTrim(c, trimmed, ", ", true);
            bool ok = numbers->count == 1 || numbers->count == 2 || numbers->count == 4;
            FcBuf o = {0};
            for (i = 0; ok && i < numbers->count; i++) if (!fmParseIntStyle((const char*)numbers->items[i], true, &n)) ok = false;
            if (ok) {
                fcBufStr(&o, "new UI.Thickness(");
                for (i = 0; i < numbers->count; i++) { fmParseIntStyle((const char*)numbers->items[i], true, &n); if (i) fcBufStr(&o, ", "); fcBufFmt(&o, "%d", n); }
                fcBufChar(&o, ')');
                return fcBufDone(c, &o);
            }
            fmError(g, line, fcFmt(c, "'%s' needs 1 number (all sides), 2 (horizontal, vertical) or 4 (left, top, right, bottom), not '%s'.", property->name, text));
            return NULL;
        }
        case PK_Enum:
            if (property->flags) {
                /* a flag enum: one member or several, separated by commas or | (`Top, Right`): combined with | */
                FcList* parts = fmSplitTrim(c, trimmed, ",|", false);
                FcBuf o = {0};
                bool ok = parts->count > 0;
                for (i = 0; ok && i < parts->count; i++) {
                    const char* member = fmEnumChoice(property, (const char*)parts->items[i]);
                    if (!member) { ok = false; break; }
                    if (i) fcBufStr(&o, " | ");
                    fcBufFmt(&o, "%s.%s", property->enumType, member);
                }
                if (ok) return parts->count == 1 ? fcBufDone(c, &o) : fcFmt(c, "(%s)", fcBufDone(c, &o));
                fcBufDone(c, &o);
                fmError(g, line, fcFmt(c, "'%s' needs one or more of %s (several: separated by commas), not '%s'.", property->name, fmJoinChoices(c, property->choices), text));
                return NULL;
            }
            {
                const char* member = fmEnumChoice(property, trimmed);
                if (member) return fcFmt(c, "%s.%s", property->enumType, member);
            }
            fmError(g, line, fcFmt(c, "'%s' needs one of %s, not '%s'.", property->name, fmJoinChoices(c, property->choices), text));
            return NULL;
        case PK_Image:
            if (!trimmed[0]) {
                fmError(g, line, fcFmt(c, "'%s' needs the path of an image file.", property->name));
                return NULL;
            }
            return fcFmt(c, "Framebuffer.FromResource(new Resource(%s))", fmUiQuote(c, trimmed));
        case PK_Geometry:
            if (!trimmed[0]) {
                fmError(g, line, fcFmt(c, "'%s' needs the name of a symbol (%s) or path data like M 8 1 L 15 8 L 1 8 Z.", property->name, fmJoinChoices(c, fmIconNames)));
                return NULL;
            }
            for (i = 0; fmIconNames[i]; i++) if (fmIEq(fmIconNames[i], trimmed)) return fcFmt(c, "UI.Icons.%s()", fmIconNames[i]);
            return fcFmt(c, "UI.Geometry.Parse(%s)", fmUiQuote(c, trimmed));
        case PK_StyleRef: return fcFmt(c, "this.fxStyle_%s", trimmed);
        case PK_TemplateRef: return fcFmt(c, "this.fxTemplate_%s", trimmed);
        case PK_DataTemplateRef: return fcFmt(c, "this.fxData_%s", trimmed);
        case PK_ViewRef: return fcFmt(c, "this.fxView_%s, false", trimmed);   /* the view belongs to the window, not to the list (SetView(view, own)) */
        case PK_Parse: {
            /* a class with `static T Parse(string)` and/or `static T TryParse(string)`: the text is handed to it at run time (the generator cannot run fire code). The binding mode
             * of the document says which: strict - Parse (it throws); a class with only TryParse: an `undefined` is an exception (UI.Markup.Conversion.Required) -,
             * lax - TryParse (undefined); a class with only Parse: its exception is caught (UI.Markup.Conversion.Lax) and gives undefined. An undefined is not assigned (EmitElement) */
            const char* quoted = fmUiQuote(c, text);
            if (g->strict) {
                if (property->hasParse) return fcFmt(c, "%s.Parse(%s)", property->typeName, quoted);
                return fcFmt(c, "UI.Markup.Conversion.Required(%s.TryParse(%s), %s, %s)!%s", property->typeName, quoted, fmUiQuote(c, property->typeName), quoted, property->typeName);
            }
            if (property->hasTryParse) return fcFmt(c, "%s.TryParse(%s)", property->typeName, quoted);
            return fcFmt(c, "UI.Markup.Conversion.Lax(func () => { return %s.Parse(%s) })!%s", property->typeName, quoted, property->typeName);
        }
        case PK_Collection:
        case PK_Code:
            fmError(g, line, fcFmt(c, "'%s' needs {Binding ...} or {Expr ...}.", property->name));
            return NULL;
    }
    return NULL;
}

/* ValueCode: the fire expression of the value of an attribute (a literal, `{Enum}`, `{Expr}`), by the type of the property */
static const char* fmValueCode(FmGen* g, const FmPropDef* property, const FmValue* value, int line) {
    switch (value->kind) {
        case FM_EXPRESSION:
            if (g->preview) return NULL;   /* code of the program: the design view does not run it */
            if (property->kind == PK_Color && !value->isRaw) return fcFmt(g->c, "new SolidBrush(%s)", value->text);
            if (property->kind == PK_Pen && !value->isRaw) return fcFmt(g->c, "new Pen(%s)", value->text);
            return value->text;
        case FM_OBJECT:
            if (!value->previewSafe && g->preview) return NULL;
            return value->text;   /* a ready value (a brush, a pen, any object): no SolidBrush/Pen around it */
        case FM_LITERAL:
            return fmConvert(g, property, value->text, line);
        case FM_TEXTKEY:
            /* the text of the key in the culture of now (EmitElement binds it, so that it follows a change: I18n.Bind) */
            return fcFmt(g->c, "I18n.Text(%s, %s)", fmUiQuote(g->c, value->text), fmUiQuote(g->c, value->path));
        default:
            return NULL;
    }
}

/* the member an attribute was bound to (Bind knows it; without, it is found by the name) */
static const FmPropDef* fmAttrProp(const FmElementDef* def, const FmAttr* a) { return a->prop ? a->prop : fmProperty(def, a->name); }

/* has the element a `DataContext="{Binding ...}"`? */
static bool fmHasContextBinding(FmGen* g, const FmElement* e) {
    const FmInfo* info = fmInfoOf(g, e);
    int k;
    if (!info || !info->def) return false;
    for (k = 0; k < e->attributes->count; k++) {
        const FmAttr* a = (const FmAttr*)e->attributes->items[k];
        const FmPropDef* p = fmAttrProp(info->def, a);
        if (a->value->kind == FM_BINDING && p && p->context) return true;
    }
    return false;
}

/* the element that has the data context an element follows inside the markup: the nearest one with a bound `DataContext` attribute, `includeSelf`: the element itself counts */
static const FmElement* fmParentOf(FcList* all, const FmElement* e) {
    int i, k;
    for (i = 0; i < all->count; i++) {
        const FmElement* p = (const FmElement*)all->items[i];
        for (k = 0; k < p->children->count; k++) if (p->children->items[k] == e) return p;
    }
    return NULL;
}
static const FmElement* fmContextOwner(FmGen* g, FcList* all, const FmElement* e, bool includeSelf) {
    const FmElement* x = includeSelf ? e : fmParentOf(all, e);
    for (; x; x = fmParentOf(all, x)) if (fmHasContextBinding(g, x)) return x;
    return NULL;
}

static const char* fmReplacePlaceholder(FcCtx* c, const char* s, const char* placeholder, const char* value) { return fmReplace(c, s, placeholder, value); }

/* EmitElement */
/* The design view does not have the classes of the project (docs/ROADMAP_FXML.md decision 10): an element of a class of the project - or of a package that is not of the ui
 * family: `custom` - is a placeholder there: a stack panel with a label that names the tag, taking the layout attributes of any element (what `UI.Element` has) and the
 * children that a container takes with `Add`. Its own properties, its bindings, its list rows and its property elements are left out. */
/* The design view that runs the classes of the project (docs/spec/SANDBOX.md, phase 9): `fmPreviewIncludes` - the files of the project that hold only declarations - makes the
 * classes of those files real (the script includes them and creates them); a class that is [RuntimeOnly], whose file is not included, or that failed in an earlier run
 * (`fmPreviewSkip`: pairs of class and reason) stays a placeholder, now with its reason in a second label. NULL: all classes of the project are placeholders. */
static FcList* fmPreviewIncludes = NULL;
static FcList* fmPreviewSkip = NULL;
static const char* fmSkipReason(const FmElementDef* def) {
    int i;
    for (i = 0; fmPreviewSkip && i + 1 < fmPreviewSkip->count; i += 2) if (strcmp((const char*)fmPreviewSkip->items[i], def->cls) == 0) return (const char*)fmPreviewSkip->items[i + 1];
    return NULL;
}
static bool fmReal(const FmElementDef* def) {
    return fmPreviewIncludes && def->custom && !def->runtimeOnly && !def->topLevelCode && def->file && fcListHasStr(fmPreviewIncludes, def->file) && !fmSkipReason(def);
}
static const char* fmWhyPlaceholder(const FmElementDef* def) {
    const char* r = fmSkipReason(def);
    if (r) return r;
    if (def->runtimeOnly) return "[RuntimeOnly]: the class is not created in the design view";
    if (def->custom && def->topLevelCode) return "its file has statements outside of classes: it is not run in the design view";
    return NULL;
}
static bool fmPlaceholder(const FmGen* g, const FmElementDef* def) { return g->preview && def->custom && !fmReal(def); }
static const char* fmClassOf(const FmGen* g, const FmElementDef* def) { return fmPlaceholder(g, def) ? "UI.StackPanel" : def->cls; }

/* `target.OnX = func (...) on this => { Method(sender, ...) }`; a handler that gives back a value: the lambda returns it (OnClosing, OnCommit) */
static void fmEmitHandler(FmGen* g, const char* target, const FmEventDef* ev, const char* method, const char* sender) {
    FcCtx* c = g->c;
    FcBuf params = {0}, args = {0};
    int k;
    fcBufStr(&params, "");
    fcBufStr(&args, "");
    for (k = 0; k < fmArgCount(ev); k++) {
        if (k) fcBufStr(&params, ", ");
        fcBufFmt(&params, "%s %s", fmArgType(ev, k), ev->args[k]);
        fcBufFmt(&args, ", %s", ev->args[k]);
    }
    fmLineF(g, "%s.%s = func (%s) on this => { %s%s(%s%s) }", target, fmEventField(ev), fcBufDone(c, &params), ev->ret ? "return " : "", method, sender, fcBufDone(c, &args));
}

static void fmEmitElement(FmGen* g, FmElement* element, const char* parent, const FmElementDef* parentDef, FcList* partBindings,
                          const FmElementDef* templateTarget, const char* dataItem) {
    FcCtx* c = g->c;
    FmInfo* info = fmInfoOf(g, element);
    const char* local = info->local;
    const char* partName = NULL;
    int i;

    /* a part without an object of its own (a list item, a column, a menu separator): only the call that adds it */
    if (info->def->cls[0] == 0) {
        const char* call = parentDef ? fmAddCallIn(info->def, parentDef->tag) : info->def->addCall;
        call = fmReplacePlaceholder(c, call, "{p}", parent ? parent : "");
        for (i = 0; i < info->def->properties->count; i++) {
            const FmPropDef* property = (const FmPropDef*)info->def->properties->items[i];
            const char* placeholder = fcFmt(c, "{%s}", property->name);
            FmAttr* attribute;
            const char* value = NULL;
            if (!strstr(call, placeholder)) continue;
            attribute = fmFind(element, property->name);
            if (attribute) value = fmValueCode(g, property, attribute->value, attribute->line);
            call = fmReplacePlaceholder(c, call, placeholder, value ? value : property->def ? property->def : "\"\"");
        }
        fmLine(g, call);
        return;
    }

    if (fmPlaceholder(g, info->def) && element != g->self) {
        fmLineF(g, "var %s = new UI.StackPanel(0, 0, -1, -1)", local);
        fmLineF(g, "var %sName = new UI.Label(%s, 0, 0)", local, fmUiQuote(c, fcFmt(c, "\xE2\x80\xB9%s\xE2\x80\xBA", element->tag)));
        fmLineF(g, "%s.Add(%sName)", local, local);
        if (fmPreviewIncludes && fmWhyPlaceholder(info->def)) {
            fmLineF(g, "var %sWhy = new UI.Label(%s, 0, 0)", local, fmUiQuote(c, fmWhyPlaceholder(info->def)));
            fmLineF(g, "%s.Add(%sWhy)", local, local);
        }
    } else
    if (element != g->self) {
        if (g->preview && fmReal(info->def)) {
            /* (the class that is made now: a failure names it; `@cur` says it to the host before the class is made - a class that never returns is named by the last one) */
            fmLineF(g, "FxPreview.Current = %s", fmUiQuote(c, info->def->cls));
            fmLine(g, "print(\"@cur \" + FxPreview.Current)");
        }
        fmLineF(g, "var %s = %s", local, info->def->create);
    }
    if (g->preview && !partBindings && !fmIsPart(info->def) && !element->via) {
        fmLineF(g, "this.fxAll.Add(%s)", local);
        if (g->previewLines) fcListAdd(c, g->previewLines, (void*)(intptr_t)element->line);
    }

    if (partBindings) {
        bool bound = false;
        for (i = 0; i < element->attributes->count; i++) if (((FmAttr*)element->attributes->items[i])->value->kind == FM_TEMPLATEBINDING) bound = true;
        if (element->name || bound) {
            partName = element->name ? element->name : fcFmt(c, "fxPart%s", local + 1);
            fmLineF(g, "%s.Name = %s", local, fmUiQuote(c, partName));
        }
    }

    for (i = 0; i < element->attributes->count; i++) {
        FmAttr* attribute = (FmAttr*)element->attributes->items[i];
        const FmPropDef* property;
        const char* value;
        if (fmPlaceholder(g, info->def)) {   /* (only what every element has: size, margin, alignment, the attached properties of the containers) */
            const FmPropDef* own = fmAttrProp(info->def, attribute);
            if (!own || !fmSchema(c)->elementTarget || !fmProperty(fmSchema(c)->elementTarget, own->name)) continue;
        }
        if (attribute->value->kind == FM_BINDING) {
            const FmValue* shown = attribute->value;
            const FmPropDef* textProperty = fmAttrProp(info->def, attribute);
            /* the design view shows the path of a bound text; the other bound properties keep their default */
            if (g->preview && textProperty && textProperty->kind == PK_Text && !textProperty->method)
                fmLineF(g, "%s.%s = %s", local, fmFieldName(textProperty), fmUiQuote(c, fcFmt(c, "\xE2\x80\xB9%s\xE2\x80\xBA", shown->path[0] == 0 ? (shown->elementName || shown->relative != FM_REL_NONE ? "source" : "item") : shown->path)));
            else if ((dataItem || partBindings) && !g->preview) {
                /* inside a data template: the property follows a property of the item (checked at every layout, see UI.Binding); with a source of its own - ElementName, RelativeSource - it
                 * follows that one (in a control template only those have a source: TemplatedParent is the control, `owner` of the factory) */
                const FmPropDef* bound = fmAttrProp(info->def, attribute);
                if (bound->method) fmError(g, attribute->line, fcFmt(c, "'%s' of '%s' cannot be bound.", attribute->name, info->def->tag));
                else {
                    const char* converter = shown->converter ? fcFmt(c, "this.fxConv_%s", shown->converter) : "undefined";
                    const char* object = dataItem ? dataItem : "undefined";
                    const char* relation = "";
                    if (shown->elementName) object = fcFmt(c, "this.%s", shown->elementName);
                    else if (shown->relative == FM_REL_TEMPLATED) object = "owner";
                    else if (shown->relative == FM_REL_SELF) relation = ", UI.BindingSource.Self";
                    else if (shown->relative == FM_REL_PARENT) relation = ", UI.BindingSource.Parent";
                    else if (shown->relative == FM_REL_ANCESTOR && shown->relKey) relation = fcFmt(c, ", UI.BindingSource.Ancestor, %s, %d", fmUiQuote(c, shown->relKey), shown->relLevel);
                    if (shown->relative != FM_REL_NONE || shown->elementName) {
                        if (shown->relative == FM_REL_SELF || shown->relative == FM_REL_PARENT || shown->relative == FM_REL_ANCESTOR) object = "undefined";
                    }
                    /* (the strict mode of the document is the last argument: a step of the path that names a member the source does not have is an exception; lax: it shows nothing) */
                    if (g->strict && !relation[0]) relation = ", UI.BindingSource.Object, \"\", 1";
                    fmLineF(g, "%s.Bind(%s, %s, %s, %s, %s, %s%s%s)", local, fmUiQuote(c, fmFieldName(bound)), object, fmUiQuote(c, shown->path),
                        shown->mode == FM_TWOWAY ? "true" : "false", converter, shown->mode == FM_ONETIME ? "true" : "false", relation, g->strict ? ", true" : "");
                }
            }
            continue;   /* made by the binding */
        }
        property = fmAttrProp(info->def, attribute);
        if (attribute->value->kind == FM_TEMPLATEBINDING) {
            if (partBindings && partName) {
                const FmPropDef* owner = templateTarget ? fmProperty(templateTarget, attribute->value->text) : NULL;
                const FmPropDef* state = fmStateProperty(attribute->value->text);
                FmTemplatePartBinding* pb = (FmTemplatePartBinding*)fcAlloc(c, sizeof *pb);
                pb->part = partName;
                pb->partProperty = fmFieldName(property);
                pb->ownerProperty = owner ? fmFieldName(owner) : state ? fmFieldName(state) : attribute->value->text;
                fcListAdd(c, partBindings, pb);
            }
            continue;
        }
        if (g->preview && property->kind == PK_ViewRef) continue;   /* the design view shows sample rows instead */
        if (attribute->value->kind == FM_TEXTKEY && !property->method && !g->preview) {
            fmLineF(g, "I18n.Bind(%s, %s, %s, %s)", local, fmUiQuote(c, fmFieldName(property)), fmUiQuote(c, attribute->value->text), fmUiQuote(c, attribute->value->path));
            continue;
        }
        value = fmValueCode(g, property, attribute->value, attribute->line);
        if (!value) continue;
        if (property->method) fmLineF(g, "%s.%s(%s)", local, property->method, value);
        else if (property->kind == PK_Parse && attribute->value->kind == FM_LITERAL && !g->strict) {
            /* lax: a text the converter cannot read gives undefined, and the property keeps what it had */
            const char* v = fcFmt(c, "fxP%d", ++g->parseCount);
            fmLineF(g, "%s %s = %s", property->typeName, v, value);
            fmLineF(g, "if (%s != undefined) { %s.%s = take %s }", v, local, fmFieldName(property), v);
        }
        else fmLineF(g, "%s.%s = %s", local, fmFieldName(property), value);
    }

    /* the design view cannot run the data: a list that gets its rows from one shows three empty ones */
    if (g->preview && !fmPlaceholder(g, info->def) && fmProperty(info->def, "itemsSource") && (fmFind(element, "itemsSource") || fmFind(element, "view"))) {
        bool items = false;
        for (i = 0; i < element->children->count; i++) if (strcmp(((FmElement*)element->children->items[i])->tag, "Item") == 0) items = true;
        if (!items) for (i = 0; i < 3; i++) fmLineF(g, "%s.Add(\"\")", local);
    }

    if (!g->preview && element->handlers->count > 0) {
        if (info->handlerField) fmLineF(g, "this.%s = %s", info->handlerField, local);
        else if (info->inTemplate && !info->field) { fmLineF(g, "var %sAt = this.fxTemplateEls.Count", local); fmLineF(g, "this.fxTemplateEls.Add(%s)", local); }
    }
    if (!g->preview)
        for (i = 0; i < element->handlers->count; i++) {
            FmHandler* h = (FmHandler*)element->handlers->items[i];
            const FmEventDef* ev = fmEvent(info->def, h->event);
            const char* element0;
            /* (the handler finds its element through `this` - a field, or its place in the list of the template parts) */
            element0 = element == g->self ? "this" : info->field ? fcFmt(c, "this.%s", info->field) : info->handlerField ? fcFmt(c, "this.%s", info->handlerField) : fcFmt(c, "this.fxTemplateEls[(taking %sAt)]", local);
            fmEmitHandler(g, local, ev, h->handler, element0);
        }

    for (i = 0; i < element->children->count; i++) {
        FmElement* child = (FmElement*)element->children->items[i];
        /* (a placeholder takes the elements that a container takes with `Add`: no property elements, no parts of a container it does not have) */
        if (fmPlaceholder(g, info->def) && (child->via || fmIsPart(fmInfoOf(g, child)->def))) continue;
        fmEmitElement(g, child, local, info->def, partBindings, templateTarget, dataItem);
    }
    if (parent && element != g->self) {
        /* a part knows how its container takes it; any other element is taken the way its container says (`Add`, `SetChild`, `SetContent`); what a property element
         * made goes where the property says: assigned, added to its list, or handed to its method; `take`, because the variable of the element belongs to the
         * constructor and a plain field or list does not take it over by itself (docs/language/13-ownership.md) */
        const char* add = element->via ? (element->viaMode == FM_VIA_ADD ? fcFmt(c, "{p}.%s.Add(take {e})", fmFieldName(element->via)) : element->viaMode == FM_VIA_CALL ? fcFmt(c, "{p}.%s(take {e})", element->via->method) : fcFmt(c, "{p}.%s = take {e}", fmFieldName(element->via)))
            : parentDef && fmPlaceholder(g, parentDef) ? "{p}.Add({e})"
            : fmIsPart(info->def) && parentDef ? fmAddCallIn(info->def, parentDef->tag) : parentDef ? parentDef->addCall : "{p}.Add({e})";
        fmLine(g, fmReplace(c, fmReplace(c, add, "{p}", parent), "{e}", local));
    }
    if (info->field) fmLineF(g, "this.%s = %s", info->field, local);
}

/* EmitResources: SetterCode */
static const char* fmSetterCode(FmGen* g, const FmSetter* setter, const FmElementDef* def, const char* owner) {
    FcCtx* c = g->c;
    const FmPropDef* property = fmProperty(def, setter->property);
    const char* value;
    if (!property) return "";
    if (property->method) {
        fmError(g, setter->line, fcFmt(c, "'%s' is set by a method and cannot be part of a style.", setter->property));
        return "";
    }
    value = fmValueCode(g, property, setter->value, setter->line);
    if (!value) return "";
    return fcFmt(c, "%s.Set(%s, %s%s)", owner, fmUiQuote(c, fmFieldName(property)), value, setter->target ? fcFmt(c, ", %s", fmUiQuote(c, setter->target)) : "");
}

/* a part of a template by its name (the dictionary `parts`: the last element of a name wins) */
static FmElement* fmPartOf(FcList* partNames, FcList* partElements, const char* name) {
    int i;
    if (!partNames || !name) return NULL;
    for (i = 0; i < partNames->count; i++) if (strcmp((const char*)partNames->items[i], name) == 0) return (FmElement*)partElements->items[i];
    return NULL;
}

static void fmEmitTriggers(FmGen* g, FcList* triggers, const FmElementDef* def, const char* owner, const char* addCall, FcList* partNames, FcList* partElements, int* counter) {
    FcCtx* c = g->c;
    int i, k;
    for (i = 0; i < triggers->count; i++) {
        FmTrigger* trigger = (FmTrigger*)triggers->items[i];
        const char* t = fcFmt(c, "tr%d", (*counter)++);
        for (k = 0; k < trigger->conditions->count; k++) {
            FmCondition* cond = (FmCondition*)trigger->conditions->items[k];
            FmElement* part = cond->source ? fmPartOf(partNames, partElements, cond->source) : NULL;
            const FmElementDef* sourceDef = part ? fmElDef(c, part) : (cond->source && partNames && !part ? def : def);
            const FmPropDef* property;
            const char* code1;
            if (cond->source && partNames && part) sourceDef = fmElDef(c, part);
            else sourceDef = def;
            property = sourceDef ? fmProperty(sourceDef, cond->property) : NULL;
            if (!property) property = fmStateProperty(cond->property);
            if (!property) continue;
            code1 = fmValueCode(g, property, cond->value, cond->line);
            if (!code1) continue;
            if (k == 0) fmLineF(g, "var %s = new UI.Trigger(%s, %s%s)", t, fmUiQuote(c, fmFieldName(property)), code1, cond->source ? fcFmt(c, ", %s", fmUiQuote(c, cond->source)) : "");
            else fmLineF(g, "%s.And(%s, %s%s)", t, fmUiQuote(c, fmFieldName(property)), code1, cond->source ? fcFmt(c, ", %s", fmUiQuote(c, cond->source)) : "");
        }
        for (k = 0; k < trigger->setters->count; k++) {
            FmSetter* setter = (FmSetter*)trigger->setters->items[k];
            FmElement* part = setter->target ? fmPartOf(partNames, partElements, setter->target) : NULL;
            const FmElementDef* setterDef = setter->target && part ? fmElDef(c, part) : def;
            const char* line;
            if (!setterDef) continue;
            line = fmSetterCode(g, setter, setterDef, t);
            if (line[0]) fmLine(g, line);
        }
        fmLineF(g, "%s.%s(%s)", owner, addCall, t);
    }
}

static void fmEmitResources(FmGen* g, FmDocument* document, const char* resources) {
    FcCtx* c = g->c;
    int counter = 0, i, k;
    FcList* ordered;
    FcList* pending;
    if (document->styles->count == 0 && document->templates->count == 0 && document->dataTemplates->count == 0 && document->views->count == 0) return;

    /* styles: the ones that others are based on first */
    ordered = fcListNew(c);
    pending = fcListCopy(c, document->styles);
    while (pending->count > 0) {
        FmStyle* ready = NULL;
        for (i = 0; i < pending->count && !ready; i++) {
            FmStyle* st = (FmStyle*)pending->items[i];
            bool basedReady = !st->basedOn;
            for (k = 0; k < ordered->count && !basedReady; k++) { FmStyle* o = (FmStyle*)ordered->items[k]; if (o->key && strcmp(o->key, st->basedOn) == 0) basedReady = true; }
            if (basedReady) ready = st;
        }
        if (!ready) ready = (FmStyle*)pending->items[0];
        fcListAdd(c, ordered, ready);
        for (i = 0; i < pending->count; i++) if (pending->items[i] == ready) { fcListRemoveAt(pending, i); break; }
    }
    for (i = 0; i < ordered->count; i++) {
        FmStyle* style = (FmStyle*)ordered->items[i];
        const FmElementDef* def = style->def ? style->def : fmFindTarget(c, style->target);
        const char* v = fcFmt(c, "st%d", counter++);
        fmLineF(g, "var %s = new UI.Style(%s)", v, fmUiQuote(c, fmStyleTarget(def)));
        if (style->basedOn) fmLineF(g, "%s.BasedOn = this.fxStyle_%s", v, style->basedOn);
        for (k = 0; k < style->setters->count; k++) {
            const char* line = fmSetterCode(g, (FmSetter*)style->setters->items[k], def, v);
            if (line[0]) fmLine(g, line);
        }
        fmEmitTriggers(g, style->triggers, def, v, "AddTrigger", NULL, NULL, &counter);
        if (style->key) {
            fmLineF(g, "%s.Set(%s, %s)", resources, fmUiQuote(c, style->key), v);
            fmLineF(g, "this.fxStyle_%s = %s", style->key, v);
        } else fmLineF(g, "%s.AddStyle(%s)", resources, v);
    }

    /* collection views and data templates (the views first: a list refers to them) */
    for (i = 0; i < document->views->count; i++) {
        FmView* view = (FmView*)document->views->items[i];
        const char* v = fcFmt(c, "vw%d", counter++);
        FmElement* element = view->element;
        FmAttr* sort = fmFind(element, "sortBy");
        FmAttr* desc = fmFind(element, "descending");
        const char* sortBy = sort && sort->value->kind == FM_LITERAL ? fmTrim(c, sort->value->text) : NULL;
        bool descending = desc && desc->value->kind == FM_LITERAL && fmIEq(fmTrim(c, desc->value->text), "true");
        static const char* const names[] = { "Filter", "Comparer", "Source" };
        fmLineF(g, "var %s = %s", v, fmSchema(c)->collectionView->create);
        if (desc && desc->value->kind == FM_LITERAL && !fmIEq(fmTrim(c, desc->value->text), "true") && !fmIEq(fmTrim(c, desc->value->text), "false"))
            fmError(g, desc->line, fcFmt(c, "'Descending' needs true or false, not '%s'.", desc->value->text));
        if (sortBy) fmLineF(g, "%s.SortBy(%s, %s)", v, fmUiQuote(c, sortBy), descending ? "true" : "false");
        else if (descending) fmLineF(g, "%s.Descending = true", v);
        for (k = 0; k < 3; k++) {
            FmAttr* attribute = fmFind(element, names[k]);
            const FmPropDef* property;
            const char* value;
            if (!attribute || attribute->value->kind == FM_BINDING) continue;   /* a binding makes the source */
            property = fmProperty(fmSchema(c)->collectionView, names[k]);
            value = fmValueCode(g, property, attribute->value, attribute->line);
            if (value) fmLineF(g, "%s.%s = %s", v, fmFieldName(property), value);
        }
        fmLineF(g, "%s.Set(%s, %s)", resources, fmUiQuote(c, view->key), v);
        fmLineF(g, "this.fxView_%s = %s", view->key, v);
    }
    for (i = 0; i < document->dataTemplates->count; i++) {
        FmDataTemplate* template = (FmDataTemplate*)document->dataTemplates->items[i];
        const char* v;
        if (!template->root) continue;
        v = fcFmt(c, "dt%d", counter++);
        fmLineF(g, "var %s = new UI.DataTemplate(func (any item) on this => {", v);
        g->indent++;
        fmEmitElement(g, template->root, NULL, NULL, NULL, NULL, "item");
        fmLineF(g, "return %s", fmInfoOf(g, template->root)->local);
        g->indent--;
        fmLine(g, "})");
        fmLineF(g, "%s.Set(%s, %s)", resources, fmUiQuote(c, template->key), v);
        fmLineF(g, "this.fxData_%s = %s", template->key, v);
    }

    for (i = 0; i < document->templates->count; i++) {
        FmTemplate* template = (FmTemplate*)document->templates->items[i];
        const FmElementDef* def;
        const char* v;
        FcList* bindings;
        FcList* partNames;
        FcList* partElements;
        FcList* stack;
        if (!template->root) continue;
        def = template->def ? template->def : fmFindTarget(c, template->target);
        v = fcFmt(c, "tp%d", counter++);
        bindings = fcListNew(c);
        fmLineF(g, "var %s = new UI.ControlTemplate(func (UI.Element owner) on this => {", v);
        g->indent++;
        fmEmitElement(g, template->root, NULL, NULL, bindings, def, NULL);
        fmLineF(g, "return %s", fmInfoOf(g, template->root)->local);
        g->indent--;
        fmLine(g, "})");
        for (k = 0; k < bindings->count; k++) {
            FmTemplatePartBinding* pb = (FmTemplatePartBinding*)bindings->items[k];
            fmLineF(g, "%s.Bind(%s, %s, %s)", v, fmUiQuote(c, pb->part), fmUiQuote(c, pb->partProperty), fmUiQuote(c, pb->ownerProperty));
        }
        /* the parts by name (parts[e.Name] = e: the last one of a name wins) */
        partNames = fcListNew(c);
        partElements = fcListNew(c);
        stack = fcListNew(c);
        fcListAdd(c, stack, template->root);
        while (stack->count > 0) {
            FmElement* e = (FmElement*)stack->items[--stack->count];
            if (e->name) {
                bool found = false;
                for (k = 0; k < partNames->count; k++) if (strcmp((const char*)partNames->items[k], e->name) == 0) { partElements->items[k] = e; found = true; }
                if (!found) { fcListAdd(c, partNames, (void*)e->name); fcListAdd(c, partElements, e); }
            }
            for (k = 0; k < e->children->count; k++) fcListAdd(c, stack, e->children->items[k]);
        }
        fmEmitTriggers(g, template->triggers, def, v, "AddTrigger", partNames, partElements, &counter);
        fmLineF(g, "%s.Set(%s, %s)", resources, fmUiQuote(c, template->key), v);
        fmLineF(g, "this.fxTemplate_%s = %s", template->key, v);
    }
}

/* the value `v` (an `any`) of a binding goes into the property: by the type of the property with a test and a cast, so that the type checker of the program has nothing to say about the
 * generated code. What the property takes is what `property = v` takes (an int where a float is declared, an enum value as its number, everything as text; `undefined` everywhere); any other
 * value is an ArgumentException that names the property and the binding (UI.Markup.Conversion.Wrong). A cast alone would convert too much (2.6 to 3, 5 to an enum) or too little (5 to a text). */
static void fmBoundStore(FmGen* g, const FmBinding* b, const char* target, const char* fieldName, int x) {
    FcCtx* c = g->c;
    const char* type = b->property->valueType;
    const char* what = fcFmt(c, "%s, %s", fmUiQuote(c, fcFmt(c, "%s.%s", b->target->def->tag, b->property->name)), fmUiQuote(c, b->value->path));
    const char* value = NULL;
    if (type && !strcmp(type, "genericList")) type = "generic List";
    if (!type || !strcmp(type, "any") || !strcmp(type, "class")) value = "v";
    else if (!strcmp(type, "string")) value = "\"\" + v";
    else if (!strcmp(type, "int")) value = fcFmt(c, "UI.Markup.Conversion.Int(v, %s)!int", what);
    else if (!strcmp(type, "float")) value = fcFmt(c, "UI.Markup.Conversion.Float(v, %s)!float", what);
    else {
        bool generic = strncmp(type, "generic ", 8) == 0;
        const char* name = generic ? type + 8 : type;
        const char* end = strchr(name, '<');
        const char* cls = end ? fcStrN(c, name, (size_t)(end - name)) : name;
        bool known = !strcmp(type, "bool") || (!strpbrk(cls, "[]: ") && !strchr(end ? end : "", '[') &&
            (!strcmp(cls, "List") || !strcmp(cls, "Brush") || !strcmp(cls, "Pen") || !strcmp(cls, "Framebuffer") || (fmdState && fdxClassGet(fmdState->index, cls))));
        if (known) {
            fmLineF(g, "if (v != undefined && !(v is %s%s)) { UI.Markup.Conversion.Wrong(v, %s, %s) }", generic ? "" : "of ", type, what, fmUiQuote(c, type));
            value = fcFmt(c, "v!%s", type);
        }
    }
    fmLineF(g, "this.fxBusy%d = true", x);
    if (value) fmLineF(g, "%s.%s = %s", target, fieldName, value);
    else {   /* (an array, a width, a unit: the member is looked up at run time and its declaration checks the value) */
        fmLineF(g, "any t = %s", target);
        fmLineF(g, "t.%s = v", fieldName);
    }
}

/* EmitBindings */
static void fmEmitBindings(FmGen* g, FcList* bindings) {
    FcCtx* c = g->c;
    int i, s;
    fmLine(g, "");
    fmLine(g, "// ---- data binding: the properties follow the data context (probes, SPEC 8.14) ----");
    if (g->preview) {
        fmLine(g, "// sets the object the bindings read from (and write to) and connects them; null disconnects");
        fmLine(g, "public undefined SetDataContext(any context) {");
        fmLine(g, "    this.fxUnbindAll()");
        fmLine(g, "    this.DataContext = context");
        fmLine(g, "    // a context handed over (`SetDataContext(new Model())`, `SetDataContext(take model)`) belongs to this object from now on; a variable of the");
        fmLine(g, "    // caller (`SetDataContext(model)`) stays the caller's - this object only refers to it");
        fmLine(g, "    try context??.TakeTo(this)");
        fmLine(g, "    this.fxBindAll()");
        fmLine(g, "}");
    } else {
        /* the data context is the one of the element (UI.Element.SetDataContext) or of UI.Markup.Window/View; a change - an own one, or the one of the parent that this
         * element follows (decision 11) - connects the bindings to the new object */
        fmLine(g, "// the bindings follow the data context: SetDataContext(object) of the element (or of the window/view), or the context of the parent that this one follows");
        fmLine(g, "public override undefined OnDataContextChanged() {");
        if (g->self) fmLine(g, "    base.OnDataContextChanged()");
        /* DataType="..." in the strict mode: what is given as the data context is of that class (the paths of the bindings were checked against it while translating) */
        if (g->strict && g->dataType) {
            fmLine(g, "    var fxContext = this.DataContext");
            fmLineF(g, "    if (fxContext != undefined && !(fxContext is of %s)) {", g->dataType);
            fmLineF(g, "        throw new ArgumentException(%s + fxContext)", fmUiQuote(c, fcFmt(c, "The data context of '%s' is declared as DataType=\"%s\" (%s), not ", g->className, g->dataTypeText, g->dataType)));
            fmLine(g, "    }");
        }
        fmLine(g, "    this.fxUnbindAll()");
        fmLine(g, "    this.fxBindAll()");
        fmLine(g, "}");
    }
    fmLine(g, "");
    fmLine(g, "undefined fxBindAll() {");
    g->indent++;
    for (i = 0; i < bindings->count; i++) fmLineF(g, "this.fxBind%d()", ((FmBinding*)bindings->items[i])->index);
    g->indent--;
    fmLine(g, "}");
    fmLine(g, "");
    fmLine(g, "undefined fxUnbindAll() {");
    g->indent++;
    for (i = 0; i < bindings->count; i++) fmLineF(g, "this.fxUnbind%d()", ((FmBinding*)bindings->items[i])->index);
    g->indent--;
    fmLine(g, "}");
    if (!g->preview) {
        /* the bindings whose source is found from their element (RelativeSource=Parent, Ancestor:...): the element tells when its chain of parents changes (Element.WatchTree), they connect again */
        bool any = false;
        for (i = 0; i < bindings->count; i++) if (((FmBinding*)bindings->items[i])->found) any = true;
        if (any) {
            fmLine(g, "");
            fmLine(g, "undefined fxWatchTree() {");
            g->indent++;
            for (i = 0; i < bindings->count; i++) {
                FmBinding* first = (FmBinding*)bindings->items[i];
                bool seen = false;
                int k2;
                if (!first->found) continue;
                for (k2 = 0; k2 < i; k2++) if (((FmBinding*)bindings->items[k2])->found && ((FmBinding*)bindings->items[k2])->target == first->target) seen = true;
                if (seen) continue;
                fmLineF(g, "%s.WatchTree(func () on this => {", first->target->element == g->self ? "this" : fcFmt(c, "this.%s", first->target->field));
                g->indent++;
                for (k2 = i; k2 < bindings->count; k2++) {
                    FmBinding* other = (FmBinding*)bindings->items[k2];
                    if (other->found && other->target == first->target) fmLineF(g, "this.fxBind%d()", other->index);
                }
                g->indent--;
                fmLine(g, "})");
            }
            g->indent--;
            fmLine(g, "}");
        }
    }

    for (i = 0; i < bindings->count; i++) {
        FmBinding* b = (FmBinding*)bindings->items[i];
        FcList* path = fcListNew(c);
        const char* target = b->target->element == g->self ? "this" : fcFmt(c, "this.%s", b->target->field);
        const char* fieldName = fmFieldName(b->property);
        int x = b->index;
        int n;
        if (b->value->path[0]) {
            /* Segments: Path.Split('.') (no path: the source itself - a RelativeSource or an ElementName) */
            const char* p = b->value->path;
            for (;;) {
                const char* dot = strchr(p, '.');
                fcListAdd(c, path, (void*)(dot ? fcStrN(c, p, (size_t)(dot - p)) : p));
                if (!dot) break;
                p = dot + 1;
            }
        }
        n = path->count;
        fmLine(g, "");
        fmLineF(g, "// %s.%s <- %s%s (%s)", b->target->def->tag, b->property->name,
            b->value->elementName ? fcFmt(c, "%s.", b->value->elementName) : b->value->relative == FM_REL_SELF ? "Self." : b->value->relative == FM_REL_PARENT ? "Parent." :
            b->value->relative == FM_REL_ANCESTOR ? fcFmt(c, "Ancestor:%s%s.", b->value->relType, b->value->relLevel > 1 ? fcFmt(c, ":%d", b->value->relLevel) : "") : "",
            b->value->path, fmBindingModeNames[b->value->mode]);

        /* unbind: silence every probe of the binding */
        fmLineF(g, "undefined fxUnbind%d() {", x);
        fmLineF(g, "    for (var i = 0; i < this.fxHandles%d.Count; i = i + 1) {", x);
        fmLineF(g, "        any h = this.fxHandles%d[i]", x);
        fmLine(g, "        silence h");
        fmLine(g, "    }");
        fmLineF(g, "    this.fxHandles%d = new List<any>()", x);
        fmLine(g, "}");
        fmLine(g, "");

        /* bind: a probe on every step of the path (the last one updates the target, an earlier one connects the path again), and for two-way the probe on the target */
        fmLineF(g, "undefined fxBind%d() {", x);
        g->indent++;
        fmLineF(g, "this.fxUnbind%d()", x);
        if (b->value->mode != FM_ONETIME) {
            if (n > 0) fmLineF(g, "any o0 = %s", b->source);
            for (s = 0; s < n; s++) {
                const char* handler = s == n - 1 ? fcFmt(c, "fxUpdate%d()", x) : fcFmt(c, "fxBind%d()", x);
                /* (a step that names a member the object does not have - a typo, or a source that is found at run time and is of another class than the markup knows: an Ancestor can be a derived
                 * class - is in the lax mode a broken path: no probe, no message; the strict mode keeps the MissingMemberException of the probe, docs/ui/markup.md "Broken bindings") */
                if (!g->strict) fmLineF(g, "if (o%d != undefined && Reflect.Has(o%d, \"%s\")) {", s, s, (const char*)path->items[s]);
                else fmLineF(g, "if (o%d != undefined) {", s);
                g->indent++;
                fmLineF(g, "var f%d = func (any o, any v) on this => { %s }", s, handler);
                fmLineF(g, "any p%d = probe o%d.%s changed f%d", s, s, (const char*)path->items[s], s);
                fmLineF(g, "this.fxHandles%d.Add(p%d)", x, s);
                if (s < n - 1) fmLineF(g, "any o%d = o%d.%s", s + 1, s, (const char*)path->items[s]);
            }
            for (s = n - 1; s >= 0; s--) {
                g->indent--;
                fmLine(g, "}");
            }
            if (b->value->mode == FM_TWOWAY) {
                fmLineF(g, "var g = func (any o, any v) on this => { fxPush%d(v) }", x);
                fmLineF(g, "any pg = probe %s.%s changed g", target, fieldName);
                fmLineF(g, "this.fxHandles%d.Add(pg)", x);
            }
        }
        fmLineF(g, "this.fxUpdate%d()", x);
        g->indent--;
        fmLine(g, "}");
        fmLine(g, "");

        /* update: read the source, convert, write the target. An undefined on the way (no data context, nothing selected, a step that is undefined)
         * goes on as undefined: the converter gets it, and the property gets it - a text property as "", any other its default (the value before the binding) */
        fmLineF(g, "undefined fxUpdate%d() {", x);
        g->indent++;
        fmLineF(g, "if (this.fxBusy%d) { return }", x);
        if (b->property->kind != PK_Text && !b->property->context) {
            fmLineF(g, "if (!this.fxDefaulted%d) {", x);
            fmLineF(g, "    this.fxDefault%d = %s.%s", x, target, fieldName);
            fmLineF(g, "    this.fxDefaulted%d = true", x);
            fmLine(g, "}");
        }
        fmLineF(g, "any v = %s", b->source);
        if (!g->strict) for (s = 0; s < n; s++) fmLineF(g, "v = UI.M.Step(v, \"%s\")", (const char*)path->items[s]);   /* (lax: a member that is not there gives undefined) */
        else for (s = 0; s < n; s++) fmLineF(g, "v = v?.%s", (const char*)path->items[s]);
        if (b->converterField) fmLineF(g, "v = this.%s.Convert(v)", b->converterField);
        if (b->property->kind == PK_Text) fmLine(g, "if (v == undefined) { v = \"\" }");
        else if (!b->property->context) fmLineF(g, "if (v == undefined) { v = this.fxDefault%d }", x);   /* (a context that is undefined gives the parent's back) */
        fmBoundStore(g, b, target, fieldName, x);
        fmLineF(g, "this.fxBusy%d = false", x);
        if (b->property->context) {
            /* the bindings below this element read its context: connect them to the new one (a context of the root element reaches them through OnDataContextChanged) */
            int d;
            for (d = 0; d < bindings->count; d++) {
                const FmBinding* dep = (const FmBinding*)bindings->items[d];
                if (dep != b && dep->owner && dep->owner == b->target->element) fmLineF(g, "this.fxBind%d()", dep->index);
            }
        }
        g->indent--;
        fmLine(g, "}");

        /* push: the other direction */
        if (b->value->mode == FM_TWOWAY) {
            fmLine(g, "");
            fmLineF(g, "undefined fxPush%d(any value) {", x);
            g->indent++;
            fmLineF(g, "if (this.fxBusy%d) { return }", x);
            fmLineF(g, "any o = %s", b->source);
            fmLine(g, "if (o == undefined) { return }");
            if (!g->strict) {
                fmLineF(g, "if (!UI.M.PathHas(o, %s)) { return }", fmUiQuote(c, b->value->path));
                if (n > 1) fmLineF(g, "o = UI.M.PathGet(o, %s)", fmUiQuote(c, fcFmt(c, "%.*s", (int)(strrchr(b->value->path, '.') - b->value->path), b->value->path)));
            } else
            for (s = 0; s < n - 1; s++) {
                fmLineF(g, "o = o.%s", (const char*)path->items[s]);
                fmLine(g, "if (o == undefined) { return }");
            }
            if (b->converterField) fmLineF(g, "value = this.%s.ConvertBack(value)", b->converterField);
            fmLineF(g, "this.fxBusy%d = true", x);
            fmLineF(g, "o.%s = value", (const char*)path->items[n - 1]);
            fmLineF(g, "this.fxBusy%d = false", x);
            g->indent--;
            fmLine(g, "}");
        }
    }
}

/* Parameters(EventDef): `, int x, int y` */
static const char* fmParameters(FcCtx* c, const FmEventDef* e) {
    FcBuf b = {0};
    int k;
    fcBufStr(&b, "");
    for (k = 0; k < fmArgCount(e); k++) fcBufFmt(&b, ", %s %s", fmArgType(e, k), e->args[k]);
    return fcBufDone(c, &b);
}
/* the signature of a handler: what it gives back and its parameters (two events with the same handler must agree on both) */
static const char* fmSignature(FcCtx* c, const FmEventDef* e) { return fcFmt(c, "%s%s", e->ret ? e->ret : "undefined", fmParameters(c, e)); }

/* the converters in use (key, type) */
typedef struct FmConvUse { FcList* keys; FcList* types; } FmConvUse;
static const char* fmConverterField(FcCtx* c, FmConvUse* conv, const char* key) {
    int i;
    bool known = false;
    const char* builtIn;
    for (i = 0; i < conv->keys->count; i++) if (strcmp((const char*)conv->keys->items[i], key) == 0) known = true;
    if (!known && (builtIn = fmBuiltInConverter(key)) != NULL) { fcListAdd(c, conv->keys, (void*)key); fcListAdd(c, conv->types, (void*)builtIn); }
    return fcFmt(c, "fxConv_%s", key);
}

/* Generate(document, sourceName, preview); `previewLines` (preview only, may be NULL) gets the line of every element the design view reports with `@N` */
static const char* fmUiGenerateLines(FcCtx* c, FmDocument* document, const char* sourceName, bool preview, FcList* previewLines) {
    FmGen gen, *g = &gen;
    int counter = 0, i, k;
    FcList* all = fmAllElements(c, document);
    FcList* templateEls = fmTemplateElements(c, document);
    FcList* dataEls = fmDataTemplateElements(c, document);
    FmConvUse conv;
    FcList* bindings = fcListNew(c);
    FcList* bindSources;
    bool inNamespace;
    const char* file;
    const char* container;
    FcList* handlerNames;
    FcList* withHandlers;
    FcList* handlerDefs;
    bool anyInTemplate = false;
    memset(g, 0, sizeof *g);
    g->c = c;
    g->strict = document->binding ? document->binding == 2 : fmBindingDefault == 1;
    g->dataType = document->dataType;
    g->dataTypeText = document->dataTypeText;
    g->className = document->className;
    g->preview = preview;
    g->previewLines = previewLines;
    g->errors = fcListCopy(c, document->diagnostics);
    g->infoKeys = fcListNew(c);
    g->infoValues = fcListNew(c);
    fcBufStr(&g->text, "");
    if (!preview && document->kind == FM_ELEMENT) g->self = document->root;
    for (i = 0; i < all->count; i++) {
        FmElement* element = (FmElement*)all->items[i];
        const FmElementDef* def = fmElDef(c, element);
        if (element == g->self) { fmInfoSet(g, element, fmNewInfo(g, element, def, "this", NULL)); continue; }
        fmInfoSet(g, element, fmNewInfo(g, element, def, fcFmt(c, "e%d", counter++), def->cls[0] == 0 ? NULL : element->name));
    }
    /* the elements inside control templates have no fields (their names are the names of the parts) */
    for (i = 0; i < templateEls->count; i++) {
        FmElement* element = (FmElement*)templateEls->items[i];
        fmInfoSet(g, element, fmNewInfo(g, element, fmElDef(c, element), fcFmt(c, "e%d", counter++), NULL));
    }
    /* the elements inside data templates have none either (there is one set of elements per item) */
    for (i = 0; i < dataEls->count; i++) {
        FmElement* element = (FmElement*)dataEls->items[i];
        fmInfoSet(g, element, fmNewInfo(g, element, fmElDef(c, element), fcFmt(c, "e%d", counter++), NULL));
    }
    /* a collection view is held by a field `fxView_Key` (a binding of its `source` needs it) */
    for (i = 0; i < document->views->count; i++) {
        FmView* view = (FmView*)document->views->items[i];
        fmInfoSet(g, view->element, fmNewInfo(g, view->element, fmSchema(c)->collectionView, fcFmt(c, "vw%d", counter++), fcFmt(c, "fxView_%s", view->key)));
    }

    /* converters: the declared ones and the built-in ones that are used */
    conv.keys = fcListNew(c);
    conv.types = fcListNew(c);
    for (i = 0; i < document->converters->count; i++) {
        FmConverter* declared = (FmConverter*)document->converters->items[i];
        fcListAdd(c, conv.keys, (void*)declared->key);
        fcListAdd(c, conv.types, (void*)declared->type);
    }
    /* the converters that templates use */
    for (i = 0; i < dataEls->count + templateEls->count; i++) {
        FmElement* element = (FmElement*)(i < dataEls->count ? dataEls->items[i] : templateEls->items[i - dataEls->count]);
        for (k = 0; k < element->attributes->count; k++) {
            FmAttr* attribute = (FmAttr*)element->attributes->items[k];
            if (attribute->value->kind == FM_BINDING && attribute->value->converter) fmConverterField(c, &conv, attribute->value->converter);
        }
    }
    bindSources = fcListNew(c);
    if (!preview) {
        for (i = 0; i < all->count; i++) fcListAdd(c, bindSources, all->items[i]);
        for (i = 0; i < document->views->count; i++) fcListAdd(c, bindSources, ((FmView*)document->views->items[i])->element);
    }
    for (i = 0; i < bindSources->count; i++) {
        FmElement* element = (FmElement*)bindSources->items[i];
        FmInfo* info = fmInfoOf(g, element);
        for (k = 0; k < element->attributes->count; k++) {
            FmAttr* attribute = (FmAttr*)element->attributes->items[k];
            const FmValue* value = attribute->value;
            const FmPropDef* property;
            const char* converterField;
            const char* source;
            const FmElement* owner;
            bool found = false;
            FmBinding* b;
            if (value->kind != FM_BINDING) continue;
            property = fmAttrProp(info->def, attribute);
            if (property->method || info->def->cls[0] == 0) {
                fmError(g, attribute->line, fcFmt(c, "'%s' of '%s' cannot be bound.", attribute->name, info->def->tag));
                continue;
            }
            if (!info->field && element != g->self) info->field = fcFmt(c, "fxEl%s", info->local + 1);
            converterField = value->converter ? fmConverterField(c, &conv, value->converter) : NULL;
            /* the context the binding reads: the nearest element above with a bound DataContext of its own (the element itself counts, but not for its own DataContext: that one
             * follows its parent), else that of the markup; the root element's own DataContext follows the parent it is added to */
            owner = fmContextOwner(g, all, element, !property->context);
            if (property->context && element == g->self) source = "this.Parent?.DataContext";
            else if (owner && owner != g->self) {
                FmInfo* oi = fmInfoOf(g, owner);
                if (!oi->field) oi->field = fcFmt(c, "fxEl%s", oi->local + 1);
                source = fcFmt(c, "this.%s.DataContext", oi->field);
            } else source = "this.DataContext";
            if (value->elementName) {
                int m;
                for (m = 0; m < all->count; m++) {
                    FmElement* named = (FmElement*)all->items[m];
                    if (named->name && strcmp(named->name, value->elementName) == 0) { source = fcFmt(c, "this.%s", value->elementName); break; }
                }
            }
            if (value->relative != FM_REL_NONE) {
                /* RelativeSource: the element itself, its parent, its nearest ancestor of a class (UI.Element.FindAncestor) - the path starts at that element */
                const char* self = element == g->self ? "this" : fcFmt(c, "this.%s", info->field);
                if (value->relative == FM_REL_SELF) source = self;
                else if (value->relative == FM_REL_PARENT) { source = fcFmt(c, "%s.Parent", self); found = true; }
                else if (value->relative == FM_REL_ANCESTOR && value->relKey) { source = fcFmt(c, "%s.FindAncestor(%s, %d)", self, fmUiQuote(c, value->relKey), value->relLevel); found = true; }
                /* (TemplatedParent outside a template: Bind has told) */
            }
            b = (FmBinding*)fcAlloc(c, sizeof *b);
            b->found = found;
            b->index = bindings->count;
            b->target = info;
            b->property = property;
            b->value = value;
            b->source = source;
            b->owner = owner && owner != g->self ? owner : NULL;
            b->converterField = converterField;
            if (property->context && value->mode == FM_TWOWAY) fmError(g, attribute->line, "A data context cannot be bound two-way (it is the object that other bindings read).");
            fcListAdd(c, bindings, b);
        }
    }

    if (fmDiagsHaveErrors(g->errors)) { fcBufFree(&g->text); fmThrow(c, g->errors); }

    file = !sourceName || !sourceName[0] ? "the markup" : fcBaseName(sourceName);
    fmLineF(g, "// Generated from %s - do not edit, change the markup. Derive from the class and override the methods named in on...=\"...\":", file);
    fmLineF(g, "//     class %s : %s { public override undefined Save(any sender) { ... } }", document->className, document->baseName);
    fmLine(g, "#import \"ui\"");
    /* the packages of the elements that are not in ui (the code editor: ui.code) */
    {
        FcList* imports = fcListNew(c);
        FcList* lists[3];
        int l;
        lists[0] = all;
        lists[1] = templateEls;
        lists[2] = dataEls;
        for (l = 0; l < 3; l++)
            for (i = 0; i < lists[l]->count; i++) {
                const FmElement* impEl = (const FmElement*)lists[l]->items[i];
                const char* imp = impEl->def ? impEl->def->package : fmElementImport(impEl->tag);
                bool seen = false;
                if (!imp) continue;
                for (k = 0; k < imports->count; k++) if (strcmp((const char*)imports->items[k], imp) == 0) seen = true;
                if (seen) continue;
                fcListAdd(c, imports, (void*)imp);
                fmLineF(g, "#import \"%s\"", imp);
            }
        /* the packages whose namespaces the markup binds (`namespace:dock="UI.Docking"`) - the markup says what it imports, the generator writes the `#import` */
        for (i = 0; i < document->imports->count; i++) {
            const char* imp = (const char*)document->imports->items[i];
            bool seen = false;
            for (k = 0; k < imports->count; k++) if (strcmp((const char*)imports->items[k], imp) == 0) seen = true;
            if (seen) continue;
            fcListAdd(c, imports, (void*)imp);
            fmLineF(g, "#import \"%s\"", imp);
        }
    }
    /* the files of the classes of the project that the design view makes real: before the `#using` lines of the document */
    for (i = 0; preview && fmPreviewIncludes && i < fmPreviewIncludes->count; i++) {
        const char* path = (const char*)fmPreviewIncludes->items[i];
        char* slashed = (char*)fcStr(c, path);
        char* q;
        for (q = slashed; *q; q++) if (*q == '\\') *q = '/';
        fmLineF(g, "#include %s", fmUiQuote(c, slashed));
    }
    /* the namespaces of the markup: an unqualified type name is looked up in them (a name that two of them have must be written with its prefix) */
    for (i = 0; i < document->nsValues->count; i++) {
        bool dup = false;
        for (k = 0; k < i; k++) if (strcmp((const char*)document->nsValues->items[k], (const char*)document->nsValues->items[i]) == 0) dup = true;
        if (!dup) fmLineF(g, "#using %s", (const char*)document->nsValues->items[i]);
    }
    inNamespace = document->ns && !preview;
    if (inNamespace) fmLineF(g, "#using %s", document->ns);
    fmLine(g, "");
    if (inNamespace) {
        fmLineF(g, "namespace %s {", document->ns);
        g->indent++;
    }
    /* the window and the view are classes of the library (UI.Markup.Window, UI.Markup.View, packages/ui/94_markup.fire): the framebuffer, the window, the UI.Root, Run/Show/Open/Attach are theirs */
    if (preview) fmLine(g, "class FxPreview {");
    else if (document->kind == FM_ELEMENT) {
        /* an element root: the generated class is the element - [Markup], so that a class that derives from it (with its own [Markup]) is an element of the markup as well */
        fmLine(g, "[Markup]");
        fmLineF(g, "class %s : %s {", document->baseName, fmElDef(c, document->root)->cls);
    } else fmLineF(g, "class %s : %s {", document->baseName, document->kind == FM_VIEW ? "UI.Markup.View" : "UI.Markup.Window");
    g->indent++;

    /* ---- fields ---- */
    if (preview) {
        fmLine(g, "public Framebuffer Framebuffer");
        fmLine(g, "public Window Window");
        fmLine(g, "public UI.Root UIRoot");
        if (document->kind == FM_VIEW) fmLine(g, "public UI.Panel View");   /* (the panel the view's elements go into: `this.View` below) */
    }
    if (preview) fmLine(g, "List<any> fxAll");
    if (preview) fmLine(g, "public static string Current = \"\"");   /* (the class of the project made last: the design view says which class failed) */
    for (i = 0; i < g->infoValues->count; i++) {
        FmInfo* info = (FmInfo*)g->infoValues->items[i];
        if (info->field) fmLineF(g, "%spublic %s %s", document->kind == FM_ELEMENT ? "[NoMarkup] " : "", fmClassOf(g, info->def), info->field);
    }
    /* (the elements the handlers reach through `this`: a field each, the parts of templates in one list) */
    {
        FcList* inTemplates = fcListNew(c);
        for (i = 0; i < document->dataTemplates->count; i++) { FmDataTemplate* t = (FmDataTemplate*)document->dataTemplates->items[i]; if (t->root) fmWalkInto(c, inTemplates, t->root); }
        for (i = 0; i < document->templates->count; i++) { FmTemplate* t = (FmTemplate*)document->templates->items[i]; if (t->root) fmWalkInto(c, inTemplates, t->root); }
        for (i = 0; i < g->infoValues->count; i++) {
            FmInfo* info = (FmInfo*)g->infoValues->items[i];
            bool inside = false;
            if (info->field || info->element == g->self || info->def->cls[0] == 0 || info->element->handlers->count == 0) continue;
            for (k = 0; k < inTemplates->count; k++) if (inTemplates->items[k] == info->element) inside = true;
            if (inside) { info->inTemplate = true; continue; }
            info->handlerField = fcFmt(c, "fxEl_%s", info->local);
            fmLineF(g, "%s %s", fmClassOf(g, info->def), info->handlerField);
        }
        for (i = 0; i < g->infoValues->count; i++) if (((FmInfo*)g->infoValues->items[i])->inTemplate) anyInTemplate = true;
        if (!preview && anyInTemplate) fmLine(g, "List<any> fxTemplateEls");
    }
    for (i = 0; i < document->styles->count; i++) { FmStyle* st = (FmStyle*)document->styles->items[i]; if (st->key) fmLineF(g, "UI.Style fxStyle_%s", st->key); }
    for (i = 0; i < document->templates->count; i++) fmLineF(g, "UI.ControlTemplate fxTemplate_%s", ((FmTemplate*)document->templates->items[i])->key);
    for (i = 0; i < document->dataTemplates->count; i++) fmLineF(g, "UI.DataTemplate fxData_%s", ((FmDataTemplate*)document->dataTemplates->items[i])->key);
    /* the design view does not run the program, so the classes of its converters do not exist there (and nothing uses them) */
    if (!preview) for (i = 0; i < conv.keys->count; i++) fmLineF(g, "%s fxConv_%s", (const char*)conv.types->items[i], (const char*)conv.keys->items[i]);
    if (bindings->count > 0) {
        if (preview) {
            fmLine(g, "// the data context of the bindings: set it with SetDataContext(object)");
            fmLine(g, "public class DataContext");
        }
        for (i = 0; i < bindings->count; i++) {
            FmBinding* b = (FmBinding*)bindings->items[i];
            fmLineF(g, "List<any> fxHandles%d", b->index);
            fmLineF(g, "bool fxBusy%d = false", b->index);
            /* the value the property had before the binding first wrote it (the default of the control): it comes back when the path is broken */
            if (b->property->kind != PK_Text) {
                fmLineF(g, "any fxDefault%d", b->index);
                fmLineF(g, "bool fxDefaulted%d = false", b->index);
            }
        }
    }
    fmLine(g, "");

    /* ---- constructor ---- */
    if (preview) fmLine(g, "construct() {");
    else if (document->kind == FM_ELEMENT) {
        /* the arguments the element is created with (`new UI.Stack(0, 0, 100, 100)` gives `base(0, 0, 100, 100)`) */
        const char* create = fmElDef(c, document->root)->create;
        const char* open = strchr(create, '(');
        const char* close = strrchr(create, ')');
        fmLineF(g, "construct() : base(%s) {", open && close && close > open ? fcStrN(c, open + 1, (size_t)(close - open - 1)) : "");
    }
    else if (document->kind == FM_VIEW) fmLineF(g, "construct() : base(%d, %d) {", document->width, document->height);
    else fmLineF(g, "construct() : base(%d, %d, %s) {", document->width, document->height, fmUiQuote(c, document->title));
    g->indent++;
    if (preview) {
        fmLineF(g, "this.Framebuffer = new Framebuffer(%d, %d)", document->width, document->height);
        fmLineF(g, "this.Window = new Window(this.Framebuffer, %s)", fmUiQuote(c, document->title));
        fmLine(g, "this.UIRoot = new UI.Root(this.Framebuffer, this.Window)");
    }
    if (document->kind == FM_WINDOW || preview) {
        /* UIRoot.WindowBackdrop="Acrylic", ...: the properties of the root (the design view draws no material of the desktop behind it) */
        for (i = 0; i < document->rootAttributes->count; i++) {
            FmAttr* attribute = (FmAttr*)document->rootAttributes->items[i];
            const FmPropDef* property = fmRootProperty(attribute->name);
            const char* value;
            if (preview && strcmp(fmFieldName(property), "WindowBackdrop") == 0) continue;
            value = fmValueCode(g, property, attribute->value, attribute->line);
            if (value) fmLineF(g, "this.UIRoot.%s = %s", fmFieldName(property), value);
        }
    }
    if (document->kind == FM_VIEW && preview) {
        fmLineF(g, "this.View = new UI.Panel(0, 0, %d, %d)", document->width, document->height);
        fmLine(g, "this.UIRoot.Add(this.View)");
    }
    if (preview) fmLine(g, "this.fxAll = new List<any>()");
    if (!preview && anyInTemplate) fmLine(g, "this.fxTemplateEls = new List<any>()");
    if (!preview) for (i = 0; i < conv.keys->count; i++) fmLineF(g, "this.fxConv_%s = new %s()", (const char*)conv.keys->items[i], (const char*)conv.types->items[i]);
    for (i = 0; i < bindings->count; i++) fmLineF(g, "this.fxHandles%d = new List<any>()", ((FmBinding*)bindings->items[i])->index);

    container = document->kind == FM_WINDOW ? "this.UIRoot" : document->kind == FM_ELEMENT ? (preview ? "this.UIRoot" : "this") : "this.View";
    fmEmitResources(g, document, document->kind == FM_WINDOW ? "this.UIRoot.Resources" : document->kind == FM_ELEMENT && !preview ? "this.Resources()" : document->kind == FM_ELEMENT ? "this.UIRoot.Resources" : "this.View.Resources()");
    for (i = 0; i < document->children->count; i++) fmEmitElement(g, (FmElement*)document->children->items[i], container, NULL, NULL, NULL, NULL);
    for (i = 0; i < bindings->count; i++) if (((FmBinding*)bindings->items[i])->found) { fmLine(g, "this.fxWatchTree()"); break; }
    if (bindings->count > 0) fmLine(g, "this.fxBindAll()");
    /* the events of the window (UI.Root has them) or of the view (its panel, UI.Markup.ViewPanel): last, so that nothing the constructor does calls a handler */
    if (!preview && document->rootEvents && document->rootEvents->handlers->count > 0) {
        FcList* handlers = document->rootEvents->handlers;
        const char* target = "this.UIRoot";
        if (document->kind == FM_VIEW) {
            target = "fxView";
            fmLine(g, "var fxView = this.View!UI.Markup.ViewPanel");
            for (i = 0; i < handlers->count; i++) {
                const char* event = ((FmHandler*)handlers->items[i])->event;
                if (strcmp(event, "OnDrop") != 0 && strcmp(event, "OnDragOver") != 0) continue;
                fmLine(g, "fxView.AllowDrop = true");
                break;
            }
        }
        for (i = 0; i < handlers->count; i++) {
            FmHandler* h = (FmHandler*)handlers->items[i];
            fmEmitHandler(g, target, h->ev, h->handler, "this");
        }
    }
    g->indent--;
    fmLine(g, "}");
    fmLine(g, "");

    /* ---- handlers (empty here: the derived class overrides them) ---- */
    withHandlers = fmHandlerElements(c, document);
    handlerNames = fcListNew(c);
    handlerDefs = fcListNew(c);
    if (!preview)
        for (i = 0; i < withHandlers->count; i++) {
            FmElement* element = (FmElement*)withHandlers->items[i];
            for (k = 0; k < element->handlers->count; k++) {
                FmHandler* h = (FmHandler*)element->handlers->items[k];
                const FmEventDef* eventDef = element == document->rootEvents ? h->ev : fmEvent(fmInfoOf(g, element)->def, h->event);
                int at = -1, m;
                for (m = 0; m < handlerNames->count; m++) if (strcmp((const char*)handlerNames->items[m], h->handler) == 0) at = m;
                if (at >= 0 && strcmp(fmSignature(c, (const FmEventDef*)handlerDefs->items[at]), fmSignature(c, eventDef)) != 0) {
                    const FmEventDef* existing = (const FmEventDef*)handlerDefs->items[at];
                    FcBuf a = {0}, b2 = {0};
                    fcBufStr(&a, "");
                    fcBufStr(&b2, "");
                    for (m = 0; m < fmArgCount(existing); m++) fcBufFmt(&a, ", %s", existing->args[m]);
                    for (m = 0; m < fmArgCount(eventDef); m++) fcBufFmt(&b2, ", %s", eventDef->args[m]);
                    fmError(g, h->line, fcFmt(c, "The method '%s' handles events with different parameters (sender%s and sender%s).", h->handler, fcBufDone(c, &a), fcBufDone(c, &b2)));
                } else if (at >= 0) handlerDefs->items[at] = (void*)eventDef;
                else { fcListAdd(c, handlerNames, (void*)h->handler); fcListAdd(c, handlerDefs, (void*)eventDef); }
            }
        }
    for (i = 0; i < handlerNames->count; i++) {
        const FmEventDef* ev = (const FmEventDef*)handlerDefs->items[i];
        fmLine(g, "// the handler of an event in the markup - override it in the derived class");
        if (ev->ret) fmLineF(g, "public %s %s(any sender%s) { return %s }", ev->ret, (const char*)handlerNames->items[i], fmParameters(c, ev), ev->retDefault);
        else fmLineF(g, "public undefined %s(any sender%s) { }", (const char*)handlerNames->items[i], fmParameters(c, ev));
    }
    if (handlerNames->count > 0) fmLine(g, "");

    /* ---- run / attach ---- */
    if (preview) {
        fmLine(g, "// where every element ended up, for the design view");
        fmLine(g, "public undefined FxDump() {");
        fmLine(g, "    print(\"@fb \" + this.Framebuffer.Id)");
        fmLine(g, "    for (var i = 0; i < this.fxAll.Count; i = i + 1) {");
        fmLine(g, "        any e = this.fxAll[i]");
        fmLine(g, "        print(\"@\" + i + \" \" + e.Ax + \" \" + e.Ay + \" \" + e.ActualWidth + \" \" + e.ActualHeight)");
        fmLine(g, "    }");
        fmLine(g, "}");
    }

    if (bindings->count > 0) fmEmitBindings(g, bindings);

    g->indent--;
    fmLine(g, "}");
    if (inNamespace) {
        g->indent--;
        fmLine(g, "}");
    }

    if (fmDiagsHaveErrors(g->errors)) { fcBufFree(&g->text); fmThrow(c, g->errors); }
    return fcBufDone(c, &g->text);
}

static const char* fmUiGenerate(FcCtx* c, FmDocument* document, const char* sourceName, bool preview) { return fmUiGenerateLines(c, document, sourceName, preview, NULL); }

/* FireUiGenerator.Generate */
static const char* fmUiGenerateScript(FcCtx* c, FmDocument* document, const char* sourceName) { return fmUiGenerate(c, document, sourceName, false); }

/* The defaults of the designer (docs/ui/markup.md "Defaults for the designer"): after the picture, the script makes a fresh instance of each element class of the document
 * that runs in the design view (not a placeholder, not [RuntimeOnly]) with the constructor the markup uses, reads the properties the Properties panel edits by reflection and
 * prints them as markup text: `@default <tag>|<attribute>|<value>` (a value it cannot read or write as text - undefined, a member without a getter, a brush that is no
 * colour - is left out), then `@defaults <tag>`, or `@defaults <tag>|<message>` when the class threw. `known` are the tags whose defaults the host has already (NULL: no
 * defaults at all - the script is the plain preview). */
static const char* fmDefaultsKind(const FmPropDef* p) {
    if (p->method) return NULL;
    switch (p->kind) {
        case PK_Int: case PK_Number: return "Plain";
        case PK_Bool: return "Bool";
        case PK_Text: return "Text";
        case PK_Color: return "Color";
        case PK_Orientation: return "Orientation";
        case PK_Enum: return "Plain";
        case PK_Any: return p->unit ? "Plain" : NULL;
        default: return NULL;
    }
}
static const char* fmDefaultsCode(FcCtx* c, FmDocument* document, FcList* known) {
    FcList* lists[3];
    FcList* done = fcListNew(c);
    FcBuf b = {0};
    int l, i, k, n = 0;
    if (!known) return "";
    lists[0] = fmAllElements(c, document);
    lists[1] = fmTemplateElements(c, document);
    lists[2] = fmDataTemplateElements(c, document);
    fcBufStr(&b, "class FxDefaults {\n"
                 "    static any Get(any o, string field) {\n"
                 "        try { return Reflect.Get(o, field) } catch (Exception e) { return undefined }\n"
                 "    }\n"
                 "    static undefined Say(string tag, string name, string text) { print(\"@default \" + tag + \"|\" + name + \"|\" + text) }\n"
                 "    public static undefined Plain(string tag, any o, string name, string field) {\n"
                 "        any v = FxDefaults.Get(o, field)\n"
                 "        if (v != undefined) { FxDefaults.Say(tag, name, \"\" + v) }\n"
                 "    }\n"
                 "    public static undefined Bool(string tag, any o, string name, string field) {\n"
                 "        any v = FxDefaults.Get(o, field)\n"
                 "        if (v == true) { FxDefaults.Say(tag, name, \"true\") } else if (v == false) { FxDefaults.Say(tag, name, \"false\") }\n"
                 "    }\n"
                 "    public static undefined Orientation(string tag, any o, string name, string field) {\n"
                 "        any v = FxDefaults.Get(o, field)\n"
                 "        if (v == true) { FxDefaults.Say(tag, name, \"Horizontal\") } else if (v == false) { FxDefaults.Say(tag, name, \"Vertical\") }\n"
                 "    }\n"
                 "    public static undefined Text(string tag, any o, string name, string field) {\n"
                 "        any v = FxDefaults.Get(o, field)\n"
                 "        if (v is of string s) { if (!s.Contains(\"\\n\") && !s.Contains(\"\\r\")) { FxDefaults.Say(tag, name, s) } }\n"
                 "    }\n"
                 "    public static undefined Color(string tag, any o, string name, string field) {\n"
                 "        any v = FxDefaults.Get(o, field)\n"
                 "        if (v is of SolidBrush b) {\n"
                 "            defined int n = b.Color\n"
                 "            if (((n >> 24) & 255) != 255) { return }\n"
                 "            defined int rgb = (n & 255) * 65536 + (n & 65280) + ((n >> 16) & 255)\n"
                 "            var digits = \"0123456789ABCDEF\"\n"
                 "            var t = \"#\"\n"
                 "            for (var i = 5; i >= 0; i = i - 1) { t = t + digits.Substring((rgb >> (i * 4)) & 15, 1) }\n"
                 "            FxDefaults.Say(tag, name, t)\n"
                 "        }\n"
                 "    }\n"
                 "}\n");
    for (l = 0; l < 3; l++)
        for (i = 0; i < lists[l]->count; i++) {
            const FmElement* e = (const FmElement*)lists[l]->items[i];
            const FmElementDef* def = fmElDef(c, e);
            const char* tag;
            if (!def || !def->cls || !def->cls[0] || !def->create || !def->create[0] || strchr(def->create, '{')) continue;
            if (def->custom ? !fmReal(def) : def->runtimeOnly) continue;
            if (fcListHasStr(done, def->tag) || fcListHasStr(known, def->tag)) continue;
            fcListAdd(c, done, (void*)def->tag);
            tag = fmUiQuote(c, def->tag);
            fcBufStr(&b, "try {\n");
            /* (a class of the project that never returns here is named like one of the picture: `@cur`) */
            if (def->custom) fcBufFmt(&b, "    print(\"@cur \" + %s)\n", fmUiQuote(c, def->cls));
            fcBufFmt(&b, "    any fxD%d = %s\n", n, def->create);
            for (k = 0; k < def->properties->count; k++) {
                const FmPropDef* p = (const FmPropDef*)def->properties->items[k];
                const char* how = fmDefaultsKind(p);
                if (how) fcBufFmt(&b, "    FxDefaults.%s(%s, fxD%d, %s, %s)\n", how, tag, n, fmUiQuote(c, p->name), fmUiQuote(c, fmFieldName(p)));
            }
            fcBufFmt(&b, "    print(\"@defaults \" + %s)\n", tag);
            fcBufFmt(&b, "} catch (Exception fxDE%d) {\n    print(\"@defaults \" + %s + \"|\" + fxDE%d.Message.Replace(\"\\n\", \" \"))\n}\n", n, tag, n);
            n++;
        }
    if (n == 0) { fcBufFree(&b); return ""; }
    return fcBufDone(c, &b);
}

/* GeneratePreview: a script that only draws the interface, for the design view of the editor; `known` (NULL: none) as in fmDefaultsCode */
static FC_LATER const char* fmUiGeneratePreview(FcCtx* c, FmDocument* document, const char* sourceName, FcList* previewLines, FcList* known) {
    const char* text = fmUiGenerateLines(c, document, sourceName, true, previewLines);
    return fcFmt(c, "%s\nvar fxP = new FxPreview()\nfxP.UIRoot.Draw()\nfxP.UIRoot.Draw()\nfxP.FxDump()\nfxP.Window.Cycle()\n%s", text, fmDefaultsCode(c, document, known));
}

/* The sandbox policy the design view of a document runs with: `design` and the categories that the classes of its elements ask for with [DesignAllow] (docs/spec/SANDBOX.md) */
static FC_LATER const char* fmPreviewSandbox(FcCtx* c, FmDocument* document) {
    FcList* lists[3];
    const char* spec = "design";
    int l, i;
    lists[0] = fmAllElements(c, document);
    lists[1] = fmTemplateElements(c, document);
    lists[2] = fmDataTemplateElements(c, document);
    for (l = 0; l < 3; l++)
        for (i = 0; i < lists[l]->count; i++) {
            const FmElement* e = (const FmElement*)lists[l]->items[i];
            const char* allow = e->def ? e->def->allow : NULL;
            const char* p = allow;
            while (p && *p) {
                const char* end = strchr(p, ',');
                size_t n = end ? (size_t)(end - p) : strlen(p);
                const char* item = fcFmt(c, ",+%s", fcStrN(c, p, n));
                if (!strstr(spec, item)) spec = fcFmt(c, "%s%s", spec, item);
                p = end ? end + 1 : p + n;
            }
        }
    return spec;
}

/* GeneratePreview with the classes of the project (docs/spec/SANDBOX.md): `includes` are the files of the project that hold only declarations (NULL: none - the placeholders
 * of the plain preview), `skip` the classes that failed before, in pairs with the reason. The script sets UI.Design.Active, builds the preview, and when that throws it prints
 * `@fail <class>|<message>` and ends with the code 3: the host asks again with that class in `skip`. The script says `@start` when it begins to run (after the compile and the
 * start of the VM: the host's time limit counts from there) and `@cur <class>` before it makes each class of the project (a class that never returns is the last one named).
 * `known`: the defaults of the designer, as in fmDefaultsCode (they come after the picture). */
static FC_LATER const char* fmUiGeneratePreviewReal(FcCtx* c, FmDocument* document, const char* sourceName, FcList* previewLines, FcList* includes, FcList* skip, FcList* known) {
    const char* text;
    const char* defaults = "";
    FcList* oldIncludes = fmPreviewIncludes;
    FcList* oldSkip = fmPreviewSkip;
    fmPreviewIncludes = includes;
    fmPreviewSkip = skip;
    FC_TRY(c) {
        text = fmUiGenerateLines(c, document, sourceName, true, previewLines);
        defaults = fmDefaultsCode(c, document, known);
    } FC_CATCH(c) {
        fmPreviewIncludes = oldIncludes;
        fmPreviewSkip = oldSkip;
        fcRethrow(c);
    } FC_END_TRY;
    fmPreviewIncludes = oldIncludes;
    fmPreviewSkip = oldSkip;
    return fcFmt(c, "%s\nprint(\"@start\")\nUI.Design.Active = true\nFxPreview fxP\ntry {\n    fxP = new FxPreview()\n} catch (Exception fxE) {\n    print(\"@fail \" + FxPreview.Current + \"|\" + fxE.Message.Replace(\"\\n\", \" \"))\n    terminate(3)\n}\nfxP.UIRoot.Draw()\nfxP.UIRoot.Draw()\nfxP.FxDump()\nfxP.Window.Cycle()\n%s", text, defaults);
}
