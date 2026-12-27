/* native/forge/markupvalue.c - what Bind (markupbind.c) and the generator (fireuigenerator.c) share for reading markup (the markup:
 * docs/ui/markup.md): the namespaces of the file that is read (FmScope), the helpers of the XML tree (fmXAttrs, fmXElements), and the reading of the text of an
 * attribute value - `{Binding ...}`, `{I18n ...}`, `[Type ...]`, numbers, plain text - into an FmValue (fmReadValue). */

#define FM_NAMESPACE_PREFIX_URI "urn:fire:namespace"

/* NamespaceScope */
typedef struct FmScope {
    const char* own;
    FcList* boundPrefixes;   /* Dictionary<string, string> Bound: keys and values in insertion order */
    FcList* boundValues;
} FmScope;

static void fmScopeBind(FcCtx* c, FmScope* s, const char* prefix, const char* ns) {
    int i;
    for (i = 0; i < s->boundPrefixes->count; i++) if (strcmp((const char*)s->boundPrefixes->items[i], prefix) == 0) { s->boundValues->items[i] = (void*)ns; return; }
    fcListAdd(c, s->boundPrefixes, (void*)prefix);
    fcListAdd(c, s->boundValues, (void*)ns);
}


/* QualifyName */
static const char* fmQualifyName(FcCtx* c, FmScope* scope, const char* name, int line, FcList* errors) {
    const char* colon = strchr(name, ':');
    const char* prefix;
    const char* rest;
    int i;
    if (!colon) return name;
    prefix = fcStrN(c, name, (size_t)(colon - name));
    rest = colon + 1;
    if (strcmp(prefix, "local") == 0) return !scope || !scope->own ? rest : fcFmt(c, "%s.%s", scope->own, rest);
    if (scope) for (i = 0; i < scope->boundPrefixes->count; i++)
        if (strcmp((const char*)scope->boundPrefixes->items[i], prefix) == 0) return fcFmt(c, "%s.%s", (const char*)scope->boundValues->items[i], rest);
    fcListAdd(c, errors, fmDiag(c, line, fcFmt(c, "Unknown namespace prefix '%s' (bind it on the root element: namespace:%s=\"Name.Space\"; 'local' is the namespace of the markup).", prefix, prefix)));
    return NULL;
}


/* the attributes of an element that are no namespace declarations */
static FcList* fmXAttrs(FcCtx* c, const FcXNode* e) {
    FcList* l = fcListNew(c);
    int i;
    for (i = 0; i < e->attrs->count; i++) if (!((FcXAttr*)e->attrs->items[i])->nsDecl) fcListAdd(c, l, e->attrs->items[i]);
    return l;
}
static FcList* fmXElements(FcCtx* c, const FcXNode* e) {
    FcList* l = fcListNew(c);
    int i;
    for (i = 0; i < e->nodes->count; i++) if (((FcXNode*)e->nodes->items[i])->kind == FCX_ELEMENT) fcListAdd(c, l, e->nodes->items[i]);
    return l;
}

/* int.TryParse(text, out n) (NumberStyles.Integer, the invariant culture): white space around, a sign, digits */
static bool fmNumWhite(char ch) { return ch == ' ' || (ch >= 0x09 && ch <= 0x0D); }   /* (the white space allowed around a number) */
static bool fmTryParseInt(const char* text, int* out) {
    const char* p = text;
    bool neg = false, any = false;
    int64_t v = 0;
    while (fmNumWhite(*p)) p++;
    if (*p == '+' || *p == '-') { neg = *p == '-'; p++; }
    while (*p >= '0' && *p <= '9') {
        v = v * 10 + (*p - '0');
        if (v > 2147483648LL) return false;
        p++;
        any = true;
    }
    if (!any) return false;
    while (fmNumWhite(*p)) p++;
    if (*p) return false;
    if (neg) v = -v;
    if (v > 2147483647LL) return false;
    *out = (int)v;
    return true;
}

static FmValue* fmReadValue(FcCtx* c, FmScope* scope, const char* raw, int line, FcList* errors);
static bool fmIsTypeName(const char* text);
/* the children of an element without its context menu */
static int fmCountNotContextMenu(FcList* children) {
    int i, n = 0;
    for (i = 0; i < children->count; i++) if (!fmIsContextMenuTag(((FmElement*)children->items[i])->tag) && !((FmElement*)children->items[i])->via) n++;
    return n;
}


/* Attr: the value of an attribute, whatever the case of its name; NULL if it is missing */
static const char* fmXAttr(const FcXNode* node, const char* name) {
    int i;
    for (i = 0; i < node->attrs->count; i++) {
        const FcXAttr* a = (const FcXAttr*)node->attrs->items[i];
        if (!a->nsDecl && a->ns[0] == 0 && fmIEq(a->local, name)) return a->value;
    }
    return NULL;
}

/* Regex.Replace(text, @"\s+", " ") */
static const char* fmFoldSpace(FcCtx* c, const char* s) {
    FcBuf b = {0};
    const unsigned char* p = (const unsigned char*)s;
    bool inSpace = false;
    fcBufStr(&b, "");
    while (*p) {
        uint16_t u = fc8Next(&p);
        if (fcIsWhiteSpace(u)) { if (!inSpace) fcBufChar(&b, ' '); inSpace = true; continue; }
        inSpace = false;
        fcBufUnit(&b, u);
    }
    return fcBufDone(c, &b);
}

static const char* fmJoinTags(FcCtx* c, const char* const* tags, const char* sep) {
    FcBuf b = {0};
    int i;
    fcBufStr(&b, "");
    for (i = 0; tags && tags[i]; i++) { if (i) fcBufStr(&b, sep); fcBufFmt(&b, "'%s'", tags[i]); }
    return fcBufDone(c, &b);
}

/* ---- the patterns ---- */

/* ObjectStart: ^\[\s*([A-Za-z_][A-Za-z0-9_]*:)?[A-Za-z_][A-Za-z0-9_.]*(\s|\]) */
static bool fmObjectStart(const char* text) {
    const unsigned char* p = (const unsigned char*)text;
    const unsigned char* q;
    int attempt;
    if (*p != '[') return false;
    p++;
    for (;;) { q = p; if (!*q || !fcIsWhiteSpace(fc8Next(&q))) break; p = q; }
    for (attempt = 0; attempt < 2; attempt++) {
        const char* s = (const char*)p;
        if (attempt == 0) {
            const char* e = fmMatchIdent(s);
            if (!e || *e != ':') continue;
            s = e + 1;
        }
        if (!fmAsciiLetter(*s)) continue;
        s++;
        while (fmAsciiAlnum(*s) || *s == '.') s++;
        if (*s == ']') return true;
        q = (const unsigned char*)s;
        if (*q && fcIsWhiteSpace(fc8Next(&q))) return true;
    }
    return false;
}
/* TypeNamePattern: ^([A-Za-z_][A-Za-z0-9_]*:)?[A-Za-z_][A-Za-z0-9_]*(\.[A-Za-z_][A-Za-z0-9_]*)*$ */
static bool fmIsTypeName(const char* text) {
    const char* e = fmMatchIdent(text);
    if (e && *e == ':' && fmIsDottedName(e + 1)) return true;
    return fmIsDottedName(text);
}
/* NumberArgument: ^-?(\d+(\.\d+)?|\.\d+)([eE][+-]?\d+)?[A-Za-z]*$ (\d: the digits of Unicode) */
static const unsigned char* fmDigits(const unsigned char* p) {
    const unsigned char* q = p;
    const unsigned char* last = NULL;
    while (*q) { const unsigned char* at = q; if (!fcIsDigit(fc8Next(&q))) { q = at; break; } last = q; }
    return last;
}
static bool fmNumberArgument(const char* text) {
    const unsigned char* p = (const unsigned char*)text;
    const unsigned char* d;
    const unsigned char* rest;
    int attempt;
    if (*p == '-') p++;
    if (*p == '.') { d = fmDigits(p + 1); if (!d) return false; p = d; }
    else {
        d = fmDigits(p);
        if (!d) return false;
        p = d;
        if (*p == '.' && (d = fmDigits(p + 1)) != NULL) p = d;
    }
    for (attempt = 0; attempt < 2; attempt++) {
        rest = p;
        if (attempt == 0) {
            const unsigned char* e = rest;
            if (*e != 'e' && *e != 'E') continue;
            e++;
            if (*e == '+' || *e == '-') e++;
            d = fmDigits(e);
            if (!d) continue;
            rest = d;
        }
        while (fmAsciiLetter((char)*rest) && *rest != '_') rest++;
        if (fmRegexEnd((const char*)rest)) return true;
    }
    return false;
}

/* ---- numbers with a unit ---- */
/* a number literal of the language as an attribute may hold it (`700ms`, `-2.5cm`, `9m2`): read by the lexer, so that it is what the same text in code is. `code`: the text itself
 * (it goes into the script as it is, and the assignment there has the rules of any other: docs/language/05-units.md) */
typedef struct FmNumber { bool isFloat; double value; const char* unit; /* "": none */ const char* code; } FmNumber;
static bool fmReadNumber(FcCtx* c, const char* text, FmNumber* out) {
    const char* p = fmTrim(c, text);
    const char* digits = *p == '-' ? p + 1 : p;
    volatile bool ok = false;
    FcTokens ts;
    if (!(*digits >= '0' && *digits <= '9') && !(*digits == '.' && digits[1] >= '0' && digits[1] <= '9')) return false;
    if (strpbrk(p, "\r\n\"'")) return false;
    FC_TRY(c) {
        const FcToken* t;
        ts = fcTokenizeFc8(c, digits);
        t = ts.count == 2 && ts.items[1].type == TT_Eof ? &ts.items[0] : NULL;
        if (t && (t->type == TT_IntLiteral || t->type == TT_FloatLiteral)) {
            out->isFloat = t->type == TT_FloatLiteral;
            out->value = out->isFloat ? t->floatValue : (double)t->intValue;
            if (digits != p) out->value = -out->value;
            out->unit = t->unitSuffix ? t->unitSuffix : "";
            out->code = p;
            ok = true;
        }
    } FC_CATCH(c) {
        ok = false;
    } FC_END_TRY;
    return ok;
}

/* IsLibraryClass */
static bool fmIsLibraryClass(const char* name) {
    return fcStartsWith(name, "UI.") || strcmp(name, "SolidBrush") == 0 || strcmp(name, "Pen") == 0 || strcmp(name, "Font") == 0 || strcmp(name, "Fonts") == 0;
}

static const char* fmUiQuote(FcCtx* c, const char* text);
static bool fmTryParseColor(const char* text, int* r, int* g, int* b);

/* SplitArguments */
static FcList* fmSplitArguments(FcCtx* c, const char* text, int line, FcList* errors) {
    FcList* result = fcListNew(c);
    FcBuf current = {0};
    int depth = 0;
    char quote = 0;
    size_t i, n = strlen(text);
    if (fmTrim(c, text)[0] == 0) return result;
    fcBufStr(&current, "");
    for (i = 0; i < n; i++) {
        char ch = text[i];
        if (quote) {
            fcBufChar(&current, ch);
            if (ch == quote) {
                if (i + 1 < n && text[i + 1] == quote) { fcBufChar(&current, text[++i]); continue; }
                quote = 0;
            }
            continue;
        }
        if (ch == '\'' || ch == '"') quote = ch;
        else if (ch == '[' || ch == '{') depth++;
        else if (ch == ']' || ch == '}') depth--;
        else if (ch == ',' && depth == 0) { fcListAdd(c, result, (void*)fcStrN(c, current.p, current.len)); current.len = 0; current.p[0] = 0; continue; }
        fcBufChar(&current, ch);
    }
    if (quote || depth != 0) {
        fcBufFree(&current);
        fcListAdd(c, errors, fmDiag(c, line, quote ? "A text in an object value is not closed (a quote is missing)." : "The brackets of an object value do not match."));
        return NULL;
    }
    fcListAdd(c, result, (void*)fcBufDone(c, &current));
    return result;
}

/* ReadObject: `[Type Arg1, Arg2]` */
static FmValue* fmReadObject(FcCtx* c, FmScope* scope, const char* text, int line, FcList* errors) {
    const char* inner;
    const unsigned char* p;
    const char* type;
    const char* qualified;
    FcList* arguments;
    FcBuf codes = {0};
    bool safe;
    int i;
    FmValue* v;
    inner = fmTrim(c, fcStrN(c, text + 1, strlen(text) - 2));
    p = (const unsigned char*)inner;
    for (;;) { const unsigned char* q = p; if (!*q || fcIsWhiteSpace(fc8Next(&q))) break; p = q; }
    type = fcStrN(c, inner, (size_t)((const char*)p - inner));
    if (!fmIsTypeName(type)) {
        fcListAdd(c, errors, fmDiag(c, line, fcFmt(c, "'[%s ...]' needs a class name, not '%s'.", type, type)));
        return NULL;
    }
    qualified = fmQualifyName(c, scope, type, line, errors);
    if (!qualified) return NULL;
    arguments = fmSplitArguments(c, (const char*)p, line, errors);
    if (!arguments) return NULL;
    safe = fmIsLibraryClass(qualified);
    fcBufStr(&codes, "");
    for (i = 0; i < arguments->count; i++) {
        const char* a = fmTrim(c, (const char*)arguments->items[i]);
        size_t n = strlen(a);
        FmNumber number;
        int r, g, b;
        if (i) fcBufStr(&codes, ", ");
        if (n == 0) {
            fcBufFree(&codes);
            fcListAdd(c, errors, fmDiag(c, line, fcFmt(c, "An argument of '[%s ...]' is empty.", type)));
            return NULL;
        }
        if (n >= 2 && (a[0] == '\'' || a[0] == '"') && a[n - 1] == a[0]) {
            char q[2] = { a[0], 0 }, qq[3] = { a[0], a[0], 0 };
            fcBufStr(&codes, fmUiQuote(c, fmReplace(c, fcStrN(c, a + 1, n - 2), qq, q)));
        }
        else if (fmNumberArgument(a) || fmReadNumber(c, a, &number) || strcmp(a, "true") == 0 || strcmp(a, "false") == 0 || strcmp(a, "undefined") == 0) fcBufStr(&codes, a);
        else if (a[0] == '#' && fmTryParseColor(a, &r, &g, &b)) fcBufFmt(&codes, "UI.Color.Rgb(%d, %d, %d)", r, g, b);
        else if (a[0] == '[' || a[0] == '{') {
            FmValue* value = fmReadValue(c, scope, a, line, errors);
            if (!value) { fcBufFree(&codes); return NULL; }
            if (value->kind == FM_OBJECT) { fcBufStr(&codes, value->text); safe = safe && value->previewSafe; }
            else if (value->kind == FM_EXPRESSION) { fcBufStr(&codes, value->text); safe = false; }
            else {
                fcBufFree(&codes);
                fcListAdd(c, errors, fmDiag(c, line, fcFmt(c, "'%s' cannot be an argument of '[%s ...]' (a binding is no value).", a, type)));
                return NULL;
            }
        } else {
            fcBufFree(&codes);
            fcListAdd(c, errors, fmDiag(c, line, fcFmt(c, "'%s' is no argument value: write a text in quotes ('%s'), a number, true/false, #RRGGBB, [Type ...] or {Static Type.Member}.", a, a)));
            return NULL;
        }
    }
    v = fmValue(c, FM_OBJECT, fcFmt(c, "new %s(%s)", qualified, fcBufDone(c, &codes)));
    v->typeName = qualified;
    v->previewSafe = safe;
    return v;
}

/* Enum.TryParse(value, true, out BindingMode) && Enum.IsDefined */
static bool fmParseBindingMode(FcCtx* c, const char* value, FmBindingMode* mode) {
    const char* t = fmTrim(c, value);
    int n, i;
    if (!t[0]) return false;
    if ((t[0] >= '0' && t[0] <= '9') || t[0] == '-' || t[0] == '+') {
        if (!fmTryParseInt(t, &n)) return false;
        if (n < 0 || n > 2) return false;
        *mode = (FmBindingMode)n;
        return true;
    }
    for (i = 0; i < 3; i++) if (fmIEq(t, fmBindingModeNames[i])) { *mode = (FmBindingMode)i; return true; }
    return false;
}

/* ReadBinding */
static FmValue* fmReadBinding(FcCtx* c, const char* arguments, int line, FcList* errors) {
    const char* path = NULL;
    const char* converter = NULL;
    const char* elementName = NULL;
    const char* relativeSource = NULL;
    FmRelative relative = FM_REL_NONE;
    const char* relType = NULL;
    int relLevel = 1;
    FmBindingMode mode = FM_ONEWAY;
    bool ok = true;
    int position = 0;
    const char* p = arguments;
    FmValue* v;
    for (;;) {
        const char* comma = strchr(p, ',');
        const char* part = fmTrim(c, comma ? fcStrN(c, p, (size_t)(comma - p)) : p);
        if (part[0]) {
            const char* equals = strchr(part, '=');
            const char* key = !equals ? (position == 0 ? "Path" : "") : fmTrim(c, fcStrN(c, part, (size_t)(equals - part)));
            const char* value = !equals ? part : fmTrim(c, equals + 1);
            const char* lower = fmToLower(c, key);
            position++;
            if (strcmp(lower, "path") == 0) path = value;
            else if (strcmp(lower, "converter") == 0) converter = value;
            else if (strcmp(lower, "elementname") == 0) elementName = value;
            else if (strcmp(lower, "relativesource") == 0) relativeSource = value;
            else if (strcmp(lower, "mode") == 0) {
                if (!fmParseBindingMode(c, value, &mode)) {
                    fcListAdd(c, errors, fmDiag(c, line, fcFmt(c, "Unknown binding mode '%s' (known: OneWay, TwoWay, OneTime).", value)));
                    ok = false;
                }
            } else {
                fcListAdd(c, errors, fmDiag(c, line, fcFmt(c, "Unknown binding option '%s' (known: Path, Mode, Converter, ElementName, RelativeSource).", key[0] == 0 ? part : key)));
                ok = false;
            }
        }
        if (!comma) break;
        p = comma + 1;
    }
    if (relativeSource) {
        /* Self, Parent, TemplatedParent, Ancestor:Type or Ancestor:Type:n (Type: a tag, `prefix:Tag` too; n counts the ancestors of that class, 1 = the nearest) */
        if (fmIEq(relativeSource, "Self")) relative = FM_REL_SELF;
        else if (fmIEq(relativeSource, "Parent")) relative = FM_REL_PARENT;
        else if (fmIEq(relativeSource, "TemplatedParent")) relative = FM_REL_TEMPLATED;
        else if (strlen(relativeSource) >= 8 && fmIEq(fcStrN(c, relativeSource, 8), "Ancestor") && (relativeSource[8] == ':' || relativeSource[8] == 0)) {
            const char* type = relativeSource[8] == ':' ? relativeSource + 9 : "";
            const char* last = strrchr(type, ':');
            const char* colon = strchr(type, ':');
            if (last && last[1] && last[1] >= '0' && last[1] <= '9') {
                int n = 0;
                if (!fmTryParseInt(last + 1, &n) || n < 1) {
                    fcListAdd(c, errors, fmDiag(c, line, fcFmt(c, "The level of 'Ancestor:...:%s' must be a whole number from 1 (1 is the nearest ancestor of that type).", last + 1)));
                    ok = false;
                } else relLevel = n;
                type = fcStrN(c, type, (size_t)(last - type));
                colon = strchr(type, ':');
            }
            if (!type[0] || !(fmIsIdentifier(type) || (colon && colon == strrchr(type, ':') && colon > type && fmIsIdentifier(colon + 1) && fmIsIdentifier(fcStrN(c, type, (size_t)(colon - type)))))) {
                fcListAdd(c, errors, fmDiag(c, line, fcFmt(c, "'RelativeSource=Ancestor:' needs the type of an element (Ancestor:ListBox, Ancestor:ListBox:2, Ancestor:dock:DockManager), not '%s'.", relativeSource)));
                ok = false;
            } else {
                relative = FM_REL_ANCESTOR;
                relType = type;
            }
        } else {
            fcListAdd(c, errors, fmDiag(c, line, fcFmt(c, "Unknown RelativeSource '%s' (known: Self, Parent, TemplatedParent, Ancestor:Type, Ancestor:Type:n).", relativeSource)));
            ok = false;
        }
        if (elementName) {
            fcListAdd(c, errors, fmDiag(c, line, "A binding has either 'ElementName' or 'RelativeSource' as its source, not both."));
            ok = false;
        }
    }
    /* no path (or `.`): the item itself, which only a DataTemplate can bind to (checked in Validate) */
    if (!path || !path[0] || strcmp(path, ".") == 0) path = "";
    else if (!fmIsDottedName(path)) {
        fcListAdd(c, errors, fmDiag(c, line, fcFmt(c, "A binding needs a path like Name or Player.Hp, not '%s'.", path)));
        return NULL;
    }
    if (!ok) return NULL;
    v = fmValue(c, FM_BINDING, NULL);
    v->path = path;
    v->mode = mode;
    v->converter = converter;
    v->elementName = elementName;
    v->relative = relative;
    v->relType = relType;
    v->relLevel = relLevel;
    return v;
}

/* ReadValue: a plain value or a markup extension in braces */
static FmValue* fmReadValue(FcCtx* c, FmScope* scope, const char* raw, int line, FcList* errors) {
    const char* text = fmTrim(c, raw);
    size_t n = strlen(text);
    const char* inner;
    const char* keyword;
    const char* rest;
    const char* space;
    const char* lower;
    if (fcStartsWith(raw, "{}")) return fmValue(c, FM_LITERAL, raw + 2);
    if (fmObjectStart(text) && n > 0 && text[n - 1] == ']') return fmReadObject(c, scope, text, line, errors);
    if (!(n > 0 && text[0] == '{' && text[n - 1] == '}')) return fmValue(c, FM_LITERAL, raw);
    inner = fmTrim(c, n >= 2 ? fcStrN(c, text + 1, n - 2) : "");
    space = inner;
    while (*space && *space != ' ' && *space != '\t') space++;
    keyword = *space ? fcStrN(c, inner, (size_t)(space - inner)) : inner;
    rest = *space ? fmTrim(c, space + 1) : "";
    lower = fmToLower(c, keyword);
    if (strcmp(lower, "enum") == 0 || strcmp(lower, "static") == 0) {
        const char* member;
        if (!fmIsTypeName(rest) || !strchr(rest, '.')) {
            fcListAdd(c, errors, fmDiag(c, line, fcFmt(c, "'{%s ...}' needs a name like Type.Member, not '%s'.", keyword, rest)));
            return NULL;
        }
        member = fmQualifyName(c, scope, rest, line, errors);
        return member ? fmValue(c, FM_EXPRESSION, member) : NULL;
    }
    if (strcmp(lower, "expr") == 0) {
        FmValue* v;
        if (!rest[0]) {
            fcListAdd(c, errors, fmDiag(c, line, "'{Expr ...}' needs an expression."));
            return NULL;
        }
        v = fmValue(c, FM_EXPRESSION, rest);
        v->isRaw = true;
        return v;
    }
    if (strcmp(lower, "binding") == 0) return fmReadBinding(c, rest, line, errors);
    if (strcmp(lower, "i18n") == 0) {
        /* a translated text: {I18n domain:key}, {I18n key} in the domain "app" (docs/i18n/README.md) */
        const char* colon = strchr(rest, ':');
        const char* domain = colon ? fmTrim(c, fcStrN(c, rest, (size_t)(colon - rest))) : "app";
        const char* key = colon ? fmTrim(c, colon + 1) : rest;
        FmValue* v;
        if (!fmIsTextKey(domain) || !fmIsTextKey(key)) {
            fcListAdd(c, errors, fmDiag(c, line, fcFmt(c, "'{I18n ...}' needs a key like domain:key or key (letters, digits, '.', '-', '_'), not '%s'.", rest)));
            return NULL;
        }
        v = fmValue(c, FM_TEXTKEY, domain);
        v->path = key;
        return v;
    }
    if (strcmp(lower, "templatebinding") == 0) {
        if (!fmIsIdentifier(rest)) {
            fcListAdd(c, errors, fmDiag(c, line, fcFmt(c, "'{TemplateBinding ...}' needs a property name, not '%s'.", rest)));
            return NULL;
        }
        return fmValue(c, FM_TEMPLATEBINDING, rest);
    }
    fcListAdd(c, errors, fmDiag(c, line, fcFmt(c, "Unknown markup extension '{%s ...}' (known: Binding, TemplateBinding, Enum, Static, Expr, I18n; use '{}' in front of a text that starts with a brace).", keyword)));
    return NULL;
}


static bool fmHasConverter(const FmDocument* d, const char* key) {
    int i;
    for (i = 0; i < d->converters->count; i++) if (strcmp(((FmConverter*)d->converters->items[i])->key, key) == 0) return true;
    return false;
}
static FmStyle* fmStyleByKey(const FmDocument* d, const char* key) {
    int i;
    for (i = 0; i < d->styles->count; i++) { FmStyle* s = (FmStyle*)d->styles->items[i]; if (s->key && key && strcmp(s->key, key) == 0) return s; }
    return NULL;
}
/* new Stack<MarkupElement>(new[] { root }) popped, children pushed: the order of that walk */
static FcList* fmStackWalk(FcCtx* c, FmElement* root) {
    FcList* stack = fcListNew(c);
    FcList* out = fcListNew(c);
    int i;
    fcListAdd(c, stack, root);
    while (stack->count > 0) {
        FmElement* e = (FmElement*)stack->items[--stack->count];
        fcListAdd(c, out, e);
        for (i = 0; i < e->children->count; i++) fcListAdd(c, stack, e->children->items[i]);
    }
    return out;
}
