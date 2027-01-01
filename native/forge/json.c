/* native/forge/json.c - JSON for the markup generators, the data models, the project files and the packages: reading with trailing commas allowed and comments skipped (an
 * error as its text with the line and the byte in it, both from 0), the start of every token (from which the data model generator knows the line of an
 * element), fjProp (the last property of a name wins), numbers as int and as double,
 * and writing an element (compact, only what JSON demands is escaped) and a string (everything outside ASCII and what HTML gives a meaning is escaped too).
 * The JSON is read as UTF-8; strings are fc8. fjExpected is the message about a value of the wrong kind - ember says it the same way (tools/ember/json.fire). */

typedef enum FjKind { FJK_OBJECT, FJK_ARRAY, FJK_STRING, FJK_NUMBER, FJK_TRUE, FJK_FALSE, FJK_NULL } FjKind;

typedef struct FjValue FjValue;
struct FjValue {
    FjKind kind;
    const char* text;     /* a string: its value (fc8); a number: as written */
    FcList* names;        /* an object: the names of the properties (fc8), parallel to `items` */
    FcList* items;        /* an object: the values; an array: the elements */
    size_t start;         /* the byte where the token starts */
};

typedef struct FjError { const char* message; int64_t line; int64_t pos; } FjError;

typedef struct FjReader {
    FcCtx* c;
    const unsigned char* s;
    size_t n, i;
    int64_t line;         /* 0-based, as the reader counts */
    size_t lineStart;     /* the byte after the last \n */
    int depth;
    jmp_buf fail;
    FjError error;
    FcList* tokens;       /* (DataModelGenerator.LineIndex) the tokens in order: FjToken* */
    FcBuf* pending;       /* the text being read: freed when the reader fails */
    bool strict;          /* JsonDocument.Parse without options (ModelConverter, glTF): no comments, no trailing commas, no BOM skipped */
} FjReader;

/* a token as Utf8JsonReader.Read gives them, for LineIndex */
typedef enum FjTokenType { FJT_START_OBJECT, FJT_END_OBJECT, FJT_START_ARRAY, FJT_END_ARRAY, FJT_PROPERTY, FJT_VALUE } FjTokenType;
typedef struct FjToken { FjTokenType type; size_t start; const char* name; } FjToken;

static const char* fjPrintable(FcCtx* c, unsigned char b) { return b >= 0x20 && b < 0x7F ? fcFmt(c, "%c", b) : fcFmt(c, "0x%02X", b); }

static _Noreturn void fjFailAt(FjReader* r, size_t at, const char* message) {
    size_t k;
    int64_t line = 0;
    size_t ls = 0;
    for (k = 0; k < at && k < r->n; k++) if (r->s[k] == '\n') { line++; ls = k + 1; }
    r->error.message = message;
    r->error.line = line;
    r->error.pos = (int64_t)(at - ls);
    if (r->pending) { fcBufFree(r->pending); r->pending = NULL; }
    longjmp(r->fail, 1);
}

static void fjToken(FjReader* r, FjTokenType type, size_t start, const char* name) {
    FjToken* t;
    if (!r->tokens) return;
    t = (FjToken*)fcAlloc(r->c, sizeof *t);
    t->type = type;
    t->start = start;
    t->name = name;
    fcListAdd(r->c, r->tokens, t);
}

/* white space and comments (CommentHandling.Skip) */
static void fjSkip(FjReader* r) {
    for (;;) {
        while (r->i < r->n && (r->s[r->i] == ' ' || r->s[r->i] == '\t' || r->s[r->i] == '\n' || r->s[r->i] == '\r')) r->i++;
        if (r->i < r->n && r->s[r->i] == '/' && !r->strict) {
            size_t at = r->i;
            if (r->i + 1 >= r->n) fjFailAt(r, at, "'/' stands where a value is expected.");
            if (r->s[r->i + 1] == '/') {
                r->i += 2;
                while (r->i < r->n && r->s[r->i] != '\n' && r->s[r->i] != '\r') r->i++;
                continue;
            }
            if (r->s[r->i + 1] == '*') {
                size_t k = r->i + 2;
                while (k + 1 < r->n && !(r->s[k] == '*' && r->s[k + 1] == '/')) k++;
                if (k + 1 >= r->n) fjFailAt(r, at, "The comment '/*' has no '*/'.");
                r->i = k + 2;
                continue;
            }
            fjFailAt(r, at, "'/' stands where a value is expected.");
        }
        return;
    }
}

static int fjHex(unsigned char b) { return b >= '0' && b <= '9' ? b - '0' : b >= 'a' && b <= 'f' ? b - 'a' + 10 : b >= 'A' && b <= 'F' ? b - 'A' + 10 : -1; }

/* a string (the reader stands on '"'): its value as fc8 */
static const char* fjString(FjReader* r) {
    FcBuf b = {0};
    fcBufStr(&b, "");
    r->pending = &b;   /* (freed if the reader fails) */
    r->i++;
    for (;;) {
        unsigned char ch;
        if (r->i >= r->n) { fcBufFree(&b); r->pending = NULL; fjFailAt(r, r->n, "The string has no '\"' at its end."); }
        ch = r->s[r->i];
        if (ch == '"') { r->i++; break; }
        if (ch < 0x20) { fcBufFree(&b); r->pending = NULL; fjFailAt(r, r->i, fcFmt(r->c, "'%s' cannot stand in a string: write it as an escape ('\\n', '\\u0009').", fjPrintable(r->c, ch))); }
        if (ch == '\\') {
            unsigned char e;
            if (r->i + 1 >= r->n) { fcBufFree(&b); r->pending = NULL; fjFailAt(r, r->n, "The string has no '\"' at its end."); }
            e = r->s[r->i + 1];
            r->i += 2;
            switch (e) {
                case '"': fcBufChar(&b, '"'); break;
                case '\\': fcBufChar(&b, '\\'); break;
                case '/': fcBufChar(&b, '/'); break;
                case 'b': fcBufChar(&b, '\b'); break;
                case 'f': fcBufChar(&b, '\f'); break;
                case 'n': fcBufChar(&b, '\n'); break;
                case 'r': fcBufChar(&b, '\r'); break;
                case 't': fcBufChar(&b, '\t'); break;
                case 'u': {
                    int k, v = 0;
                    for (k = 0; k < 4; k++) {
                        int h;
                        if (r->i + (size_t)k >= r->n) { fcBufFree(&b); r->pending = NULL; fjFailAt(r, r->n, "The string has no '\"' at its end."); }
                        h = fjHex(r->s[r->i + (size_t)k]);
                        if (h < 0) { fcBufFree(&b); r->pending = NULL; fjFailAt(r, r->i + (size_t)k, fcFmt(r->c, "'%s' is no hexadecimal digit: '\\u' takes four of them.", fjPrintable(r->c, r->s[r->i + (size_t)k]))); }
                        v = v * 16 + h;
                    }
                    r->i += 4;
                    fcBufUnit(&b, (uint16_t)v);
                    break;
                }
                default:
                    fcBufFree(&b); r->pending = NULL;
                    fjFailAt(r, r->i - 1, fcFmt(r->c, "'\\%s' is no escape of a string.", fjPrintable(r->c, e)));
            }
            continue;
        }
        if (ch < 0x80) { fcBufChar(&b, (char)ch); r->i++; continue; }
        {
            /* a UTF-8 sequence: as UTF-16 units (fc8) */
            uint32_t cp;
            int len = (ch & 0xE0) == 0xC0 ? 2 : (ch & 0xF0) == 0xE0 ? 3 : 4;
            cp = len == 2 ? (ch & 0x1Fu) : len == 3 ? (ch & 0x0Fu) : (ch & 0x07u);
            {
                int k;
                for (k = 1; k < len && r->i + (size_t)k < r->n; k++) cp = (cp << 6) | (r->s[r->i + (size_t)k] & 0x3Fu);
            }
            r->i += (size_t)len;
            if (cp >= 0x10000) { fcBufUnit(&b, (uint16_t)(0xD800 + ((cp - 0x10000) >> 10))); fcBufUnit(&b, (uint16_t)(0xDC00 + ((cp - 0x10000) & 0x3FF))); }
            else fcBufUnit(&b, (uint16_t)cp);
        }
    }
    return (r->pending = NULL, fcBufDone(r->c, &b));
}

static bool fjDelimiter(unsigned char b) { return b == ',' || b == '}' || b == ']' || b == ' ' || b == '\n' || b == '\r' || b == '\t' || b == '/'; }

/* a number (the reader stands on '-' or a digit) */
static const char* fjNumber(FjReader* r) {
    size_t start = r->i;
    if (r->s[r->i] == '-') {
        r->i++;
        if (r->i >= r->n) fjFailAt(r, r->n, "The number ends where a digit is expected.");
        if (!(r->s[r->i] >= '0' && r->s[r->i] <= '9'))
            fjFailAt(r, r->i, fcFmt(r->c, "'%s' stands where the number needs a digit.", fjPrintable(r->c, r->s[r->i])));
    }
    if (r->s[r->i] == '0') {
        r->i++;
        if (r->i < r->n && r->s[r->i] >= '0' && r->s[r->i] <= '9') fjFailAt(r, r->i, fcFmt(r->c, "A number does not start with '0' before other digits ('%s').", fjPrintable(r->c, r->s[r->i])));
    } else while (r->i < r->n && r->s[r->i] >= '0' && r->s[r->i] <= '9') r->i++;
    if (r->i < r->n && r->s[r->i] == '.') {
        r->i++;
        if (r->i >= r->n) fjFailAt(r, r->n, "The number ends where a digit is expected.");
        if (!(r->s[r->i] >= '0' && r->s[r->i] <= '9'))
            fjFailAt(r, r->i, fcFmt(r->c, "'%s' stands where the number needs a digit.", fjPrintable(r->c, r->s[r->i])));
        while (r->i < r->n && r->s[r->i] >= '0' && r->s[r->i] <= '9') r->i++;
    }
    if (r->i < r->n && (r->s[r->i] == 'e' || r->s[r->i] == 'E')) {
        r->i++;
        if (r->i < r->n && (r->s[r->i] == '+' || r->s[r->i] == '-')) r->i++;
        if (r->i >= r->n) fjFailAt(r, r->n, "The number ends where a digit is expected.");
        if (!(r->s[r->i] >= '0' && r->s[r->i] <= '9'))
            fjFailAt(r, r->i, fcFmt(r->c, "'%s' stands where the number needs a digit.", fjPrintable(r->c, r->s[r->i])));
        while (r->i < r->n && r->s[r->i] >= '0' && r->s[r->i] <= '9') r->i++;
    }
    if (r->i < r->n && !fjDelimiter(r->s[r->i]))   /* (after the fraction the reader still takes an exponent) */
        fjFailAt(r, r->i, fcFmt(r->c, "'%s' cannot follow a number.",
            fjPrintable(r->c, r->s[r->i])));
    /* (a number that ends with the data inside an object or array: the reader cannot know it ended) */
    if (r->i >= r->n && r->depth > 0)
        fjFailAt(r, r->n, "The text ends inside an object or a list: a '}' or ']' is missing.");
    return fcStrN(r->c, (const char*)r->s + start, r->i - start);
}

/* a literal: a mismatch shows the word that stands there */
static void fjLiteral(FjReader* r, const char* lit, const char* what) {
    size_t k, len = strlen(lit);
    for (k = 0; k < len; k++)
        if (r->i + k >= r->n || r->s[r->i + k] != (unsigned char)lit[k]) {
            FcBuf b = {0};
            fcBufStr(&b, "'");
            for (len = 0; r->i + len < r->n && !fjDelimiter(r->s[r->i + len]) && r->s[r->i + len] >= 0x20; len++) {}
            fcBufPut(&b, (const char*)r->s + r->i, len);
            fcBufFmt(&b, "' is no value: '%s' is expected.", what);
            fjFailAt(r, r->i + k, (r->pending = NULL, fcBufDone(r->c, &b)));
        }
    r->i += len;
}

static FjValue* fjValue(FjReader* r);

/* past a ',': the data must go on */
static void fjAfterComma(FjReader* r) {
    size_t at = r->i;
    r->i++;
    if (r->i >= r->n) fjFailAt(r, at, "The text ends after a ','.");
    fjSkip(r);
    if (r->i >= r->n) fjFailAt(r, r->n, "The text ends after a ','.");
    if (r->strict && r->s[r->i] == '}') fjFailAt(r, r->i, "A comma after the last member of an object is not allowed here.");
    if (r->strict && r->s[r->i] == ']') fjFailAt(r, r->i, "A comma after the last element of a list is not allowed here.");
}

static FjValue* fjNew(FjReader* r, FjKind kind) {
    FjValue* v = (FjValue*)fcAlloc(r->c, sizeof *v);
    v->kind = kind;
    v->start = r->i;
    return v;
}

static FjValue* fjValue(FjReader* r) {
    FjValue* v;
    unsigned char ch;
    fjSkip(r);
    if (r->i >= r->n) fjFailAt(r, r->n, r->depth == 0 ? "The text is empty."
        : "The text ends inside an object or a list: a '}' or ']' is missing.");
    ch = r->s[r->i];
    if (ch == '{') {
        v = fjNew(r, FJK_OBJECT);
        v->names = fcListNew(r->c);
        v->items = fcListNew(r->c);
        fjToken(r, FJT_START_OBJECT, r->i, NULL);
        r->i++;
        r->depth++;
        if (r->depth > 64) fjFailAt(r, r->i - 1, "Objects and lists stand in each other more than 64 times.");
        for (;;) {
            const char* name;
            size_t at;
            fjSkip(r);
            if (r->i >= r->n) fjFailAt(r, r->n, "The text ends inside an object or a list: a '}' or ']' is missing.");
            if (r->s[r->i] == '}') { fjToken(r, FJT_END_OBJECT, r->i, NULL); r->i++; break; }
            if (r->s[r->i] != '"')
                fjFailAt(r, r->i, fcFmt(r->c, "'%s' stands where the name of a member in '\"' or a '}' is expected.", fjPrintable(r->c, r->s[r->i])));
            at = r->i;
            name = fjString(r);
            fjToken(r, FJT_PROPERTY, at, name);
            fjSkip(r);
            if (r->i >= r->n) fjFailAt(r, r->n, "The text ends after the name of a member: ':' and a value are missing.");
            if (r->s[r->i] != ':')
                fjFailAt(r, r->i, fcFmt(r->c, "'%s' stands after the name of a member, where a ':' is expected.", fjPrintable(r->c, r->s[r->i])));
            r->i++;
            fcListAdd(r->c, v->names, (void*)name);
            fcListAdd(r->c, v->items, fjValue(r));
            fjSkip(r);
            if (r->i >= r->n) fjFailAt(r, r->n, "The text ends inside an object or a list: a '}' or ']' is missing.");
            if (r->s[r->i] == ',') { fjAfterComma(r); continue; }
            if (r->s[r->i] == '}') continue;
            if (r->s[r->i] == ']') fjFailAt(r, r->i, "']' stands inside an object: ',' or '}' is expected.");
            fjFailAt(r, r->i, fcFmt(r->c, "'%s' stands after a value, where ',' or '}' is expected.", fjPrintable(r->c, r->s[r->i])));
        }
        r->depth--;
        return v;
    }
    if (ch == '[') {
        v = fjNew(r, FJK_ARRAY);
        v->items = fcListNew(r->c);
        fjToken(r, FJT_START_ARRAY, r->i, NULL);
        r->i++;
        r->depth++;
        if (r->depth > 64) fjFailAt(r, r->i - 1, "Objects and lists stand in each other more than 64 times.");
        for (;;) {
            fjSkip(r);
            if (r->i >= r->n) fjFailAt(r, r->n, "The text ends inside an object or a list: a '}' or ']' is missing.");
            if (r->s[r->i] == ']') { fjToken(r, FJT_END_ARRAY, r->i, NULL); r->i++; break; }
            fcListAdd(r->c, v->items, fjValue(r));
            fjSkip(r);
            if (r->i >= r->n) fjFailAt(r, r->n, "The text ends inside an object or a list: a '}' or ']' is missing.");
            if (r->s[r->i] == ',') { fjAfterComma(r); continue; }
            if (r->s[r->i] == ']') continue;
            if (r->s[r->i] == '}') fjFailAt(r, r->i, "'}' stands inside a list: ',' or ']' is expected.");
            fjFailAt(r, r->i, fcFmt(r->c, "'%s' stands after a value, where ',' or ']' is expected.", fjPrintable(r->c, r->s[r->i])));
        }
        r->depth--;
        return v;
    }
    if (ch == '"') { v = fjNew(r, FJK_STRING); fjToken(r, FJT_VALUE, r->i, NULL); v->text = fjString(r); return v; }
    if (ch == '-' || (ch >= '0' && ch <= '9')) { v = fjNew(r, FJK_NUMBER); fjToken(r, FJT_VALUE, r->i, NULL); v->text = fjNumber(r); return v; }
    if (ch == 't') { v = fjNew(r, FJK_TRUE); fjToken(r, FJT_VALUE, r->i, NULL); fjLiteral(r, "true", "true"); return v; }
    if (ch == 'f') { v = fjNew(r, FJK_FALSE); fjToken(r, FJT_VALUE, r->i, NULL); fjLiteral(r, "false", "false"); return v; }
    if (ch == 'n') { v = fjNew(r, FJK_NULL); fjToken(r, FJT_VALUE, r->i, NULL); fjLiteral(r, "null", "null"); return v; }
    fjFailAt(r, r->i, fcFmt(r->c, "'%s' stands where a value is expected.", fjPrintable(r->c, ch)));
}

/* the text (fc8) as UTF-8 bytes (a lone surrogate: U+FFFD) */
static const unsigned char* fjBytes(FcCtx* c, const char* text, size_t* n) {
    FcBuf b = {0};
    fcBufStr(&b, "");
    fcOut8(&b, text);
    *n = b.len;
    return (const unsigned char*)fcBufDone(c, &b);
}

/* JsonDocument.Parse: the root, or NULL and the JsonReaderException in `error`; `tokens` (may be NULL) gets the tokens in order */
static FjValue* fjParse(FcCtx* c, const char* text, FjError* error, FcList* tokens) {
    FjReader* r = (FjReader*)fcAlloc(c, sizeof *r);
    FjValue* volatile root;
    r->c = c;
    r->s = fjBytes(c, text, &r->n);
    r->tokens = tokens;
    if (setjmp(r->fail) != 0) {
        *error = r->error;
        return NULL;
    }
    /* (a UTF-8 BOM at the start is skipped) */
    if (r->n >= 3 && r->s[0] == 0xEF && r->s[1] == 0xBB && r->s[2] == 0xBF) r->i = 3;
    root = fjValue(r);
    fjSkip(r);
    if (r->i < r->n)
        fjFailAt(r, r->i, fcFmt(c, "'%s' stands after the end of the value.", fjPrintable(c, r->s[r->i])));
    return root;
}

/* strict JSON (glTF is read so): the root, or NULL and the error in `error` */
static FjValue* fjParseStrict(FcCtx* c, const unsigned char* bytes, size_t n, FjError* error) {
    FjReader* r = (FjReader*)fcAlloc(c, sizeof *r);
    FjValue* volatile root;
    r->c = c;
    r->s = bytes;
    r->n = n;
    r->strict = true;
    if (setjmp(r->fail) != 0) {
        *error = r->error;
        return NULL;
    }
    root = fjValue(r);
    fjSkip(r);
    if (r->i < r->n)
        fjFailAt(r, r->i, fcFmt(c, "'%s' stands after the end of the value.", fjPrintable(c, r->s[r->i])));
    return root;
}

/* JsonElement.TryGetProperty (the last property of the name) */
static FjValue* fjProp(const FjValue* o, const char* name) {
    int i;
    if (!o || o->kind != FJK_OBJECT) return NULL;
    for (i = o->names->count - 1; i >= 0; i--) if (strcmp((const char*)o->names->items[i], name) == 0) return (FjValue*)o->items->items[i];
    return NULL;
}
/* an int: a number without fraction or exponent in the range of int */
static bool fjTryGetInt32(const FjValue* v, int* out) {
    const char* p;
    int64_t x = 0;
    bool neg = false;
    if (!v || v->kind != FJK_NUMBER) return false;
    p = v->text;
    if (*p == '-') { neg = true; p++; }
    while (*p >= '0' && *p <= '9') { x = x * 10 + (*p - '0'); if (x > 2147483648LL) return false; p++; }
    if (*p) return false;
    if (neg) x = -x;
    if (x > 2147483647LL || x < -2147483648LL) return false;
    *out = (int)x;
    return true;
}
static FC_LATER bool fjTryGetDouble(const FjValue* v, double* out) {
    if (!v || v->kind != FJK_NUMBER) return false;
    *out = strtod(v->text, NULL);
    return isfinite(*out);
}

/* the JSON escaping of a text: `relaxed` keeps '"'-free HTML characters and non-ASCII; the default encoder escapes
 * those as \uXXXX (and '"' as ") */
static void fjEscape(FcBuf* b, const char* s, bool relaxed) {
    const unsigned char* p = (const unsigned char*)s;
    fcBufChar(b, '"');
    while (*p) {
        uint16_t u = fc8Next(&p);
        switch (u) {
            case '\b': fcBufStr(b, "\\b"); continue;
            case '\t': fcBufStr(b, "\\t"); continue;
            case '\n': fcBufStr(b, "\\n"); continue;
            case '\f': fcBufStr(b, "\\f"); continue;
            case '\r': fcBufStr(b, "\\r"); continue;
            case '\\': fcBufStr(b, "\\\\"); continue;
            case '"': fcBufStr(b, relaxed ? "\\\"" : "\\u0022"); continue;
            default: break;
        }
        if (u < 0x20 || (u >= 0x7F && u <= 0x9F) || u == 0x2028 || u == 0x2029 || (u >= 0xD800 && u <= 0xDFFF) || (u >= 0xE000 && u <= 0xF8FF) || u == 0xFFFE || u == 0xFFFF)
            fcBufFmt(b, "\\u%04X", u);
        else if (!relaxed && (u >= 0x80 || u == '<' || u == '>' || u == '&' || u == '\'' || u == '+' || u == '`'))
            fcBufFmt(b, "\\u%04X", u);
        else fcBufUnit(b, u);
    }
    fcBufChar(b, '"');
}

/* JsonSerializer.Serialize(element, { WriteIndented = false, Encoder = UnsafeRelaxedJsonEscaping }) */
static void fjWrite(FcBuf* b, const FjValue* v) {
    int i;
    switch (v->kind) {
        case FJK_OBJECT:
            fcBufChar(b, '{');
            for (i = 0; i < v->items->count; i++) {
                if (i) fcBufChar(b, ',');
                fjEscape(b, (const char*)v->names->items[i], true);
                fcBufChar(b, ':');
                fjWrite(b, (const FjValue*)v->items->items[i]);
            }
            fcBufChar(b, '}');
            return;
        case FJK_ARRAY:
            fcBufChar(b, '[');
            for (i = 0; i < v->items->count; i++) { if (i) fcBufChar(b, ','); fjWrite(b, (const FjValue*)v->items->items[i]); }
            fcBufChar(b, ']');
            return;
        case FJK_STRING: fjEscape(b, v->text, true); return;
        case FJK_NUMBER: fcBufStr(b, v->text); return;
        case FJK_TRUE: fcBufStr(b, "true"); return;
        case FJK_FALSE: fcBufStr(b, "false"); return;
        case FJK_NULL: fcBufStr(b, "null"); return;
    }
}

/* the error of a file that has its line itself (the markup generators) */
static _Noreturn void fjThrowInvalid(FcCtx* c, const FjError* e) { fmThrow1(c, (int)(e->line + 1), fcFmt(c, "The file is no valid JSON: %s", e->message)); }
/* the error with its place, both counted from 1: "']' stands inside an object: ',' or '}' is expected (line 3, column 7)." */
static FC_LATER const char* fjErrorText(FcCtx* c, const FjError* e) {
    size_t n = strlen(e->message);
    if (n && e->message[n - 1] == '.') n--;
    return fcFmt(c, "%.*s (line %" PRId64 ", column %" PRId64 ").", (int)n, e->message, e->line + 1, e->pos + 1);
}

/* what a value is, for a message */
static const char* fjFound(FcCtx* c, const FjValue* v) {
    if (!v) return "nothing";
    switch (v->kind) {
        case FJK_OBJECT: return "an object";
        case FJK_ARRAY: return "a list";
        case FJK_STRING: return "a string";
        case FJK_NUMBER: return fcFmt(c, "the number %s", v->text);
        case FJK_TRUE: return "true";
        case FJK_FALSE: return "false";
        default: return "null";
    }
}
/* where a value stands in the file: "imports[0].native.sources" ("": the whole file); NULL: not below `at` */
static const char* fjPathBelow(FcCtx* c, const FjValue* at, const FjValue* v, const char* path) {
    int i;
    if (at == v) return path;
    if (at->kind != FJK_OBJECT && at->kind != FJK_ARRAY) return NULL;
    for (i = 0; i < at->items->count; i++) {
        const FjValue* x = (const FjValue*)at->items->items[i];
        const char* found;
        if (x != v && x->kind != FJK_OBJECT && x->kind != FJK_ARRAY) continue;
        found = fjPathBelow(c, x, v, at->kind == FJK_ARRAY ? fcFmt(c, "%s[%d]", path, i) : fcFmt(c, *path ? "%s.%s" : "%s%s", path, (const char*)at->names->items[i]));
        if (found) return found;
    }
    return NULL;
}
/* "'imports[0].name' must be a string, not the number 5." - `path` as fjPathBelow gives it, also with "$." in front ("" or "$": the whole file) */
static const char* fjExpected(FcCtx* c, const FjValue* v, const char* expected, const char* path) {
    if (*path == '$') path += path[1] == '.' ? 2 : 1;
    return fcFmt(c, "%s must be %s, not %s.", *path ? fcFmt(c, "'%s'", path) : "The file", expected, fjFound(c, v));
}
