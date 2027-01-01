/* native/forge/markupparse.c - Parse, the first of the three steps of the markup (docs/ROADMAP_FXML.md, Phase 1): one tolerant parser for `.fxml`.
 *
 * It has no schema and it never fails: whatever text it is given (half typed, cut in the middle of a tag, with a stray `<`, with an attribute that has no
 * quotes) it returns a tree of what is there plus a list of problems, each with its place (offsets in UTF-16 units, line and column from 1). Everything
 * that reads markup text builds on it:
 *   - the designer's model (`markupModel` of serve: smTElements is a projection of this tree),
 *   - completion (smSuggest parses the text up to the caret and reads where the parser stopped; smReadInfo reads keys, names, handlers and prefixes from the
 *     attributes of the tree),
 *   - the build (Bind, markupbind.c: fmpToXmlLoose turns the tree into the FcXNode tree that it reads - the same tree xml.c made).
 * xml.c stays for the Falstad import.
 *
 * What it knows: elements with attributes (names `Prefix:Local` and `Owner.Member` are plain names: prefix and local part are split at the first ':'),
 * text, CDATA, comments, processing instructions and `<!...>` declarations; the five entities and character references; line and column by the rules of
 * the XML reader (\r\n, \r and \n are each one line break). The problems carry the texts of the strict reader (xml.c) where the same mistake is
 * found, so a file that was an error before is the same error now (messages of rare XML details - an entity that is not closed, `--` in a comment - are
 * not reproduced: they are no problem here). One thing is markup's own: an attribute without a value is a switch - `Docked` is true, `!Docked` false (whether the
 * property is a bool is Bind's question). Codes 8001 and up (docs/tools/errors.md: E1-E7 are taken; Bind will use the same range).
 *
 * The rules of the tree follow the scanner of serve that it replaces (smTElements), so the designer's model does not change: an end tag closes the
 * innermost open element of that name and everything inside it that was left open (those end where the end tag starts); an end tag of no open
 * element is ignored; a start tag that is not finished (no `>` before the next `<`) is an element all the same; an element that is never closed ends at
 * the end of the text; a `<` that does not start a tag is text. */

typedef enum FmpKind { FMP_ELEMENT, FMP_TEXT, FMP_COMMENT, FMP_CDATA, FMP_PI, FMP_DECL } FmpKind;
/* where the text ended (the parse of the text up to a caret answers "what is being typed here") */
typedef enum FmpState { FMP_S_TEXT, FMP_S_TAGNAME, FMP_S_CLOSETAG, FMP_S_INTAG, FMP_S_ATTRNAME, FMP_S_AFTERNAME, FMP_S_AFTEREQUALS, FMP_S_VALUE, FMP_S_SKIPPED } FmpState;

enum {
    FMP_E_END_TAG = 8001,        /* an end tag without an open element */
    FMP_E_MISMATCH,              /* an end tag that is not the one of the innermost open element */
    FMP_E_UNCLOSED,              /* the text ends inside open elements */
    FMP_E_LITERAL,               /* an attribute value without its closing quote */
    FMP_E_ATTRIBUTE,             /* a mistake in a start tag: a value without quotes, a switch `!X` with a value, no space between attributes */
    FMP_E_DUPLICATE,             /* an attribute name twice in a start tag */
    FMP_E_NAME,                  /* a `<` that starts no name, a character in a name that does not belong there */
    FMP_E_ROOT,                  /* text at the root level, a second root, no root */
    FMP_E_ENTITY,                /* an entity that is not one of the five, a character reference that is not a number */
    FMP_E_UNTERMINATED,          /* a comment, CDATA section, processing instruction or declaration without its end */
    FMP_E_DEPTH,                 /* more than FMP_MAX_DEPTH open elements */
    FMP_E_NAMESPACE              /* (fmpToXml) a prefix that no `xmlns:` declares */
};
#define FMP_MAX_DEPTH 2000

typedef struct FmpAttr {
    const char* name;            /* as written */
    const char* prefix;          /* "" without one */
    const char* local;
    const char* value;           /* decoded like an XML reader does (entities, \t \n \r to a space); a switch: "true" or "false" */
    int nameStart, nameEnd;
    int valueStart, valueEnd;    /* valueStart: the opening quote (or the first character of a value without quotes), valueEnd: after the closing quote; -1 without a value */
    int line, col;               /* of the name */
    bool hasValue;               /* `name=...` */
    bool quoted;                 /* the value is in quotes */
    bool closed;                 /* the closing quote is there */
    bool bare;                   /* a switch: the name alone */
    bool negated;                /* ... with a `!` right before the name (at nameStart - 1): false */
} FmpAttr;
static int fmpAttrStart(const FmpAttr* a) { return a->negated ? a->nameStart - 1 : a->nameStart; }
static int fmpAttrEnd(const FmpAttr* a) { return a->valueEnd > a->nameEnd ? a->valueEnd : a->nameEnd; }

typedef struct FmpNode FmpNode;
struct FmpNode {
    FmpKind kind;
    FmpNode* parent;             /* NULL: at the root level */
    int index;                   /* among the children of the parent (root level: among FmpDoc.nodes) */
    int order;                   /* an element: its place in FmpDoc.elements, else -1 */
    const char* name;            /* an element: as written */
    const char* prefix;
    const char* local;
    const char* text;            /* text (decoded), CDATA, comment, the data of a processing instruction, a declaration */
    const char* target;          /* a processing instruction */
    int start, end;              /* the whole node; an element that is not closed ends where its parent's end tag starts, or at the end of the text */
    int nameStart, nameEnd;      /* an element */
    int startTagEnd;             /* an element: after `>` (or `/>`); where the start tag stopped when it is not finished */
    int insertAt;                /* an element: where a new attribute goes (after the last name or value of the start tag) */
    int endTagStart;             /* an element with an end tag: where it starts, else -1 */
    int line, col;               /* an element: its name; else its start */
    bool selfClosing;            /* `/>` */
    bool openTag;                /* the start tag has no `>` (it stops at the next `<` or at the end of the text) */
    bool closed;                 /* its own end tag is there */
    bool spaceOnly;              /* text: nothing but white space (an XML reader drops it) */
    FcList* attrs;               /* FmpAttr* */
    FcList* children;            /* FmpNode* */
};

typedef struct FmpProblem { int code; int start, end; int line, col; const char* message; } FmpProblem;

typedef struct FmpDoc {
    FcCtx* c;
    const uint16_t* s;
    int n;
    FcList* nodes;               /* the nodes at the root level (elements, comments, ...; text only when it is not white space) */
    FcList* elements;            /* every element, in the order of the text (FmpNode.order) */
    FcList* problems;            /* FmpProblem*, in the order they were found */
    FcList* open;                /* the elements still open at the end of the text, outermost first */
    int* lineStarts;
    int nLines;
    /* where the text ended */
    FmpState state;
    int wordStart;               /* TAGNAME, CLOSETAG, ATTRNAME: where the word typed so far starts */
    int valueStart;              /* VALUE: after the opening quote */
    const char* attribute;       /* VALUE: the attribute the value belongs to */
    FmpNode* tag;                /* INTAG and the states after it: the start tag that is not finished */
} FmpDoc;

static bool fmpNameChar(uint16_t c) { return fcIsLetterOrDigit(c) || c == '_' || c == '.' || c == ':' || c == '-'; }
static bool fmpNameStart(uint16_t c) { return fcIsLetter(c) || c == '_'; }
static bool fmpSpace(uint16_t c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r'; }
static bool fmpAt(const FmpDoc* d, int at, const char* w) { int i; for (i = 0; w[i]; i++) if (at + i >= d->n || d->s[at + i] != (uint16_t)(unsigned char)w[i]) return false; return true; }
static int fmpFind(const FmpDoc* d, int from, const char* w) {
    int k;
    for (k = from; k < d->n; k++) if (fmpAt(d, k, w)) return k;
    return -1;
}

/* line and column (from 1) of an offset, by the rules of the XML reader */
static void fmpLineTable(FmpDoc* d) {
    int i, cap = 1;
    for (i = 0; i < d->n; i++) if (d->s[i] == '\n' || d->s[i] == '\r') cap++;
    d->lineStarts = (int*)fcAlloc(d->c, sizeof(int) * (size_t)cap);
    d->nLines = 0;
    d->lineStarts[d->nLines++] = 0;
    for (i = 0; i < d->n; i++) {
        if (d->s[i] == '\n') d->lineStarts[d->nLines++] = i + 1;
        else if (d->s[i] == '\r') {
            if (i + 1 < d->n && d->s[i + 1] == '\n') i++;
            d->lineStarts[d->nLines++] = i + 1;
        }
    }
}
static void fmpLineCol(const FmpDoc* d, int at, int* line, int* col) {
    int lo = 0, hi = d->nLines - 1;
    if (at < 0) at = 0;
    if (at > d->n) at = d->n;
    while (lo < hi) {
        int mid = (lo + hi + 1) / 2;
        if (d->lineStarts[mid] <= at) lo = mid; else hi = mid - 1;
    }
    *line = lo + 1;
    *col = at - d->lineStarts[lo] + 1;
}

/* a problem: its span, and the place it is reported at (`at`; the strict reader names that one) */
static void fmpProblem(FmpDoc* d, int code, int start, int end, int at, const char* message) {
    FmpProblem* p = (FmpProblem*)fcAlloc(d->c, sizeof *p);
    p->code = code;
    p->start = start;
    p->end = end < start ? start : end;
    p->message = message;
    fmpLineCol(d, at, &p->line, &p->col);
    fcListAdd(d->c, d->problems, p);
}
static const char* fmpCharMessage(FcCtx* c, uint16_t u) {
    FcBuf b = {0};
    fcBufStr(&b, "");
    fcBufUnit(&b, u);
    return fcFmt(c, "Name cannot begin with the '%s' character, hexadecimal value 0x%02X.", fcBufDone(c, &b), u);
}

static FmpNode* fmpNewNode(FmpDoc* d, FmpKind kind, int start) {
    FmpNode* x = (FmpNode*)fcAlloc(d->c, sizeof *x);
    x->kind = kind;
    x->order = -1;
    x->start = start;
    x->end = start;
    x->endTagStart = -1;
    x->name = x->prefix = x->local = x->text = x->target = "";
    x->attrs = fcListNew(d->c);
    x->children = fcListNew(d->c);
    fmpLineCol(d, start, &x->line, &x->col);
    return x;
}
static void fmpAddNode(FmpDoc* d, FmpNode* parent, FmpNode* x) {
    x->parent = parent;
    x->index = parent ? parent->children->count : d->nodes->count;
    fcListAdd(d->c, parent ? parent->children : d->nodes, x);
}

/* the characters s[from, to) as an XML reader reads them: the five entities and character references, `\r\n` and `\r` as a line break; in an attribute
 * value every \t \n \r is a space. A reference that is none of these is a problem, its text stays as it was written. */
static const char* fmpDecode(FmpDoc* d, int from, int to, bool attribute, bool* spaceOnly) {
    FcBuf b = {0};
    int i = from;
    bool only = true;
    fcBufStr(&b, "");
    while (i < to) {
        uint16_t u = d->s[i];
        if (u == '&') {
            int e = i + 1;
            bool done = false;
            if (e < to && d->s[e] == '#') {
                uint32_t v = 0;
                bool hex = false, any = false, bad = false;
                e++;
                if (e < to && d->s[e] == 'x') { hex = true; e++; }
                while (e < to && d->s[e] != ';') {
                    uint16_t h = d->s[e];
                    int digit = h >= '0' && h <= '9' ? h - '0' : hex && h >= 'a' && h <= 'f' ? h - 'a' + 10 : hex && h >= 'A' && h <= 'F' ? h - 'A' + 10 : -1;
                    if (digit < 0) { bad = true; break; }
                    v = v * (hex ? 16u : 10u) + (uint32_t)digit;
                    if (v > 0x10FFFF) v = 0x110000;
                    any = true;
                    e++;
                }
                if (!bad && any && e < to && v <= 0x10FFFF && !(v < 0x20 && v != 9 && v != 10 && v != 13) && !(v >= 0xD800 && v <= 0xDFFF) && v != 0xFFFE && v != 0xFFFF) {
                    if (v >= 0x10000) { fcBufUnit(&b, (uint16_t)(0xD800 + ((v - 0x10000) >> 10))); fcBufUnit(&b, (uint16_t)(0xDC00 + ((v - 0x10000) & 0x3FF))); }
                    else fcBufUnit(&b, (uint16_t)v);
                    i = e + 1;
                    only = false;
                    done = true;
                } else {
                    fmpProblem(d, FMP_E_ENTITY, i, e < to ? e + 1 : to, i + 2, hex ? "Invalid syntax for a hexadecimal numeric entity reference." : "Invalid syntax for a decimal numeric entity reference.");
                }
            } else {
                int ns = e;
                while (e < to && (fcIsLetterOrDigit(d->s[e]) || d->s[e] == '_' || d->s[e] == '-' || d->s[e] == '.')) e++;
                if (e > ns && e < to && d->s[e] == ';') {
                    const char* name = fc8FromU16(d->c, d->s + ns, e - ns);
                    const char* value = strcmp(name, "lt") == 0 ? "<" : strcmp(name, "gt") == 0 ? ">" : strcmp(name, "amp") == 0 ? "&" : strcmp(name, "quot") == 0 ? "\"" : strcmp(name, "apos") == 0 ? "'" : NULL;
                    if (value) { fcBufStr(&b, value); i = e + 1; only = false; done = true; }
                    else fmpProblem(d, FMP_E_ENTITY, i, e + 1, ns, fcFmt(d->c, "Reference to undeclared entity '%s'.", name));
                } else {
                    fmpProblem(d, FMP_E_ENTITY, i, e, i + 1, "An error occurred while parsing EntityName.");
                }
            }
            if (done) continue;
            fcBufUnit(&b, '&');
            only = false;
            i++;
            continue;
        }
        if (u == '\r') {
            if (i + 1 < to && d->s[i + 1] == '\n') i++;
            fcBufChar(&b, attribute ? ' ' : '\n');
            i++;
            continue;
        }
        if (attribute && (u == '\n' || u == '\t')) { fcBufChar(&b, ' '); i++; continue; }
        if (!fmpSpace(u)) only = false;
        fcBufUnit(&b, u);
        i++;
    }
    if (spaceOnly) *spaceOnly = only;
    return fcBufDone(d->c, &b);
}

/* text s[from, to) at the end of the markup so far: a node in the innermost open element */
static void fmpText(FmpDoc* d, int from, int to) {
    FmpNode* parent = d->open->count > 0 ? (FmpNode*)d->open->items[d->open->count - 1] : NULL;
    FmpNode* x;
    bool only;
    if (to <= from) return;
    x = fmpNewNode(d, FMP_TEXT, from);
    x->end = to;
    x->text = fmpDecode(d, from, to, false, &only);
    x->spaceOnly = only;
    if (!parent) {
        if (only) return;   /* (white space between the nodes of the root level is nothing) */
        {
            int k = from;
            while (k < to && fmpSpace(d->s[k])) k++;
            fmpProblem(d, FMP_E_ROOT, from, to, k, "Data at the root level is invalid.");
        }
    }
    fmpAddNode(d, parent, x);
}

static void fmpSplitName(FmpDoc* d, const char* name, const char** prefix, const char** local) {
    const char* colon = strchr(name, ':');
    if (!colon) { *prefix = ""; *local = name; return; }
    *prefix = fcStrN(d->c, name, (size_t)(colon - name));
    *local = colon + 1;
}

/* an end of the text inside a construct that has no end: `what` names it for the message of the strict reader */
static void fmpUnterminated(FmpDoc* d, int start, const char* what) {
    fmpProblem(d, FMP_E_UNTERMINATED, start, d->n, d->n, fcFmt(d->c, "Unexpected end of file while parsing %s has occurred.", what));
    d->state = FMP_S_SKIPPED;
}

/* Parse: s[0, n) */
static FmpDoc* fmpParse(FcCtx* c, const uint16_t* s, int n) {
    FmpDoc* d = (FmpDoc*)fcAlloc(c, sizeof *d);
    int i = 0, textFrom = 0, k;
    bool deepReported = false;
    d->c = c;
    d->s = s;
    d->n = n;
    d->nodes = fcListNew(c);
    d->elements = fcListNew(c);
    d->problems = fcListNew(c);
    d->open = fcListNew(c);
    d->state = FMP_S_TEXT;
    fmpLineTable(d);
    while (i < n) {
        int lt = -1, q;
        FmpNode* e;
        FmpNode* top;
        for (k = i; k < n; k++) if (s[k] == '<') { lt = k; break; }
        if (lt < 0) break;
        top = d->open->count > 0 ? (FmpNode*)d->open->items[d->open->count - 1] : NULL;
        if (fmpAt(d, lt, "<!--")) {
            int close = -1;
            FmpNode* x;
            for (k = lt + 4; k < n; k++) {
                if (fmpAt(d, k, "-->")) { close = k; break; }
                if (fmpAt(d, k, "--")) { fmpProblem(d, FMP_E_UNTERMINATED, k, k + 2, k, "An XML comment cannot contain '--', and '-' cannot be the last character."); k++; }
            }
            fmpText(d, textFrom, lt);
            x = fmpNewNode(d, FMP_COMMENT, lt);
            x->end = close < 0 ? n : close + 3;
            x->text = fc8FromU16(c, s + lt + 4, (close < 0 ? n : close) - (lt + 4));
            fmpAddNode(d, top, x);
            if (close < 0) { fmpUnterminated(d, lt, "Comment"); i = n; textFrom = n; break; }
            i = textFrom = close + 3;
            continue;
        }
        if (fmpAt(d, lt, "<![CDATA[")) {
            int close = fmpFind(d, lt + 9, "]]>");
            FmpNode* x;
            fmpText(d, textFrom, lt);
            x = fmpNewNode(d, FMP_CDATA, lt);
            x->end = close < 0 ? n : close + 3;
            x->text = fc8FromU16(c, s + lt + 9, (close < 0 ? n : close) - (lt + 9));
            fmpAddNode(d, top, x);
            if (close < 0) { fmpUnterminated(d, lt, "CDATA"); i = n; textFrom = n; break; }
            i = textFrom = close + 3;
            continue;
        }
        if (fmpAt(d, lt, "<?")) {
            int close = fmpFind(d, lt + 2, "?>");
            int p = lt + 2, dataFrom;
            FmpNode* x;
            fmpText(d, textFrom, lt);
            x = fmpNewNode(d, FMP_PI, lt);
            while (p < n && fmpNameChar(s[p])) p++;
            x->target = fc8FromU16(c, s + lt + 2, p - (lt + 2));
            dataFrom = p;
            while (dataFrom < n && fmpSpace(s[dataFrom])) dataFrom++;
            x->end = close < 0 ? n : close + 2;
            x->text = close >= 0 && close >= dataFrom ? fc8FromU16(c, s + dataFrom, close - dataFrom) : "";
            fmpAddNode(d, top, x);
            if (close < 0) { fmpUnterminated(d, lt, "PI"); i = n; textFrom = n; break; }
            i = textFrom = close + 2;
            continue;
        }
        if (fmpAt(d, lt, "<!")) {
            /* a declaration: up to the next `>` (a DOCTYPE: as far as its quotes and brackets say) */
            int p = lt + 2, close = -1, depth = 0;
            uint16_t quote = 0;
            FmpNode* x;
            fmpText(d, textFrom, lt);
            if (fmpAt(d, lt, "<!DOCTYPE")) {
                for (p = lt + 9; p < n; p++) {
                    uint16_t u = s[p];
                    if (quote) { if (u == quote) quote = 0; }
                    else if (u == '"' || u == '\'') quote = u;
                    else if (u == '[') depth++;
                    else if (u == ']') depth--;
                    else if (u == '>' && depth <= 0) { close = p; break; }
                }
            } else close = fmpFind(d, lt + 2, ">");
            x = fmpNewNode(d, FMP_DECL, lt);
            x->end = close < 0 ? n : close + 1;
            x->text = fc8FromU16(c, s + lt + 2, (close < 0 ? n : close) - (lt + 2));
            fmpAddNode(d, top, x);
            if (close < 0) { fmpUnterminated(d, lt, "DOCTYPE"); i = n; textFrom = n; break; }
            i = textFrom = close + 1;
            continue;
        }
        if (fmpAt(d, lt, "</")) {
            int p = lt + 2, nameStart = lt + 2, gt = -1, after, found = -1, m;
            const char* name;
            fmpText(d, textFrom, lt);
            while (p < n && fmpNameChar(s[p])) p++;
            name = fc8FromU16(c, s + nameStart, p - nameStart);
            for (m = p; m < n; m++) if (s[m] == '>') { gt = m; break; }
            after = gt < 0 ? n : gt + 1;
            for (m = d->open->count - 1; m >= 0; m--) if (strcmp(((FmpNode*)d->open->items[m])->name, name) == 0) { found = m; break; }
            if (d->open->count == 0) fmpProblem(d, FMP_E_END_TAG, lt, after, nameStart, "Unexpected end tag.");
            else if (found != d->open->count - 1) {
                const FmpNode* inner = (const FmpNode*)d->open->items[d->open->count - 1];
                if (gt < 0 && p >= n) fmpProblem(d, FMP_E_NAME, lt, n, n, "Unexpected end of file while parsing Name has occurred.");   /* (the name is cut) */
                else fmpProblem(d, FMP_E_MISMATCH, lt, after, nameStart,
                                fcFmt(c, "The '%s' start tag on line %d position %d does not match the end tag of '%s'.", inner->name, inner->line, inner->col, name));
            } else {
                /* the end tag of the innermost element: `>` must follow (after white space) */
                int z = p;
                while (z < n && fmpSpace(s[z])) z++;
                if (z < n && s[z] != '>') fmpProblem(d, FMP_E_NAME, lt, z + 1, z, fcFmt(c, "'%s' is an unexpected token. The expected token is '>'.", fcxToken(c, s, n, z)));
                else if (z >= n) {   /* (the end of the text: the element is not closed) */
                    FcBuf b = {0};
                    int m2;
                    fcBufStr(&b, "Unexpected end of file has occurred. The following elements are not closed: ");
                    for (m2 = d->open->count - 1; m2 >= 0; m2--) {
                        const FmpNode* o = (const FmpNode*)d->open->items[m2];
                        if (o->openTag) continue;
                        fcBufStr(&b, o->name);
                        fcBufStr(&b, m2 > 0 ? ", " : ".");
                    }
                    fmpProblem(d, FMP_E_UNCLOSED, lt, n, n, fcBufDone(c, &b));
                }
            }
            if (found >= 0) {
                for (m = d->open->count - 1; m >= found; m--) {
                    FmpNode* o = (FmpNode*)d->open->items[m];
                    o->end = m == found ? after : lt;
                    if (m == found) { o->closed = true; o->endTagStart = lt; }
                }
                if (gt >= 0) d->open->count = found;   /* (an end tag that is not finished closes nothing yet: what is typed there still has its element open) */
            }
            if (gt < 0) { d->state = FMP_S_CLOSETAG; d->wordStart = nameStart; i = textFrom = n; break; }
            i = textFrom = after;
            continue;
        }
        /* a start tag, or a `<` that is only text */
        q = lt + 1;
        if (q >= n) {
            if (!top) fmpProblem(d, FMP_E_ROOT, lt, n, lt, "Data at the root level is invalid.");   /* (inside an element the missing end tags are the problem) */
            fmpText(d, textFrom, lt);
            d->state = FMP_S_TAGNAME;
            d->wordStart = n;
            textFrom = i = n;
            break;
        }
        if (!fmpNameStart(s[q])) {
            fmpProblem(d, FMP_E_NAME, lt, q + 1, q, fmpCharMessage(c, s[q]));
            i = lt + 1;   /* (the `<` stays in the text) */
            continue;
        }
        fmpText(d, textFrom, lt);
        {
            int lastContent, end = -1, startTagEnd;
            bool selfClosing = false, broke = false;
            e = fmpNewNode(d, FMP_ELEMENT, lt);
            e->nameStart = lt + 1;
            while (q < n && fmpNameChar(s[q])) q++;
            e->nameEnd = q;
            e->name = fc8FromU16(c, s + e->nameStart, q - e->nameStart);
            fmpSplitName(d, e->name, &e->prefix, &e->local);
            fmpLineCol(d, e->nameStart, &e->line, &e->col);
            if (!top && d->elements->count > 0 && d->nodes->count > 0) {
                for (k = 0; k < d->nodes->count; k++) if (((FmpNode*)d->nodes->items[k])->kind == FMP_ELEMENT) { fmpProblem(d, FMP_E_ROOT, lt, lt + 1, lt + 1, "There are multiple root elements."); break; }
            }
            fmpAddNode(d, top, e);
            e->order = d->elements->count;
            fcListAdd(c, d->elements, e);
            lastContent = q;
            if (q >= n) { d->state = FMP_S_TAGNAME; d->wordStart = e->nameStart; d->tag = e; }
            else if (!fmpSpace(s[q]) && s[q] != '/' && s[q] != '>') {
                uint16_t u = s[q];
                FcBuf b = {0};
                fcBufStr(&b, "");
                fcBufUnit(&b, u);
                fmpProblem(d, FMP_E_NAME, q, q + 1, q, fcFmt(c, "The '%s' character, hexadecimal value 0x%02X, cannot be included in a name.", fcBufDone(c, &b), u));
            }
            while (q < n && d->state != FMP_S_TAGNAME) {
                uint16_t ch = s[q];
                if (ch == '>') { end = q + 1; break; }
                if (ch == '/' && q + 1 < n && s[q + 1] == '>') { end = q + 2; selfClosing = true; break; }
                if (ch == '<') { broke = true; break; }   /* a tag that was not finished: the next one starts here */
                if (ch == '/') {
                    if (q + 1 < n) {
                        int at = s[q + 1] == ' ' ? q : q + 1;   /* (the strict reader names the `/` when a space follows it) */
                        fmpProblem(d, FMP_E_NAME, q, q + 2, at, fcFmt(c, "'%s' is an unexpected token. The expected token is '>'.", fcxToken(c, s, n, at)));
                    }
                    q++;
                    continue;
                }
                if (ch == '!' && q + 1 >= n) {   /* (the caret stands behind the `!` of a switch: its name comes next) */
                    fmpProblem(d, FMP_E_ATTRIBUTE, q, n, n, "Unexpected end of file while parsing Name has occurred.");
                    d->state = FMP_S_ATTRNAME;
                    d->wordStart = q;
                    q = n;
                    break;
                }
                if (!fmpNameStart(ch) && !fmpSpace(ch) && !(ch == '!' && fmpNameStart(s[q + 1]))) fmpProblem(d, FMP_E_NAME, q, q + 1, q, fmpCharMessage(c, ch));
                if (fmpNameStart(ch) || (ch == '!' && fmpNameStart(s[q + 1]))) {
                    FmpAttr* a = (FmpAttr*)fcAlloc(c, sizeof *a);
                    int r;
                    if (ch == '!') { a->negated = true; q++; }
                    a->nameStart = q;
                    while (q < n && fmpNameChar(s[q])) q++;
                    a->nameEnd = q;
                    a->name = fc8FromU16(c, s + a->nameStart, q - a->nameStart);
                    fmpSplitName(d, a->name, &a->prefix, &a->local);
                    fmpLineCol(d, a->nameStart, &a->line, &a->col);
                    a->value = a->negated ? "false" : "true";
                    a->bare = true;
                    a->valueStart = a->valueEnd = -1;
                    lastContent = q;
                    fcListAdd(c, e->attrs, a);
                    if (e->attrs->count > 1 && fmpAttrStart(a) == fmpAttrEnd((const FmpAttr*)e->attrs->items[e->attrs->count - 2]))
                        fmpProblem(d, FMP_E_ATTRIBUTE, a->nameStart, q, a->nameStart, fcFmt(c, "'%s' is an unexpected token. Expecting whitespace.", a->name));
                    for (k = 0; k + 1 < e->attrs->count; k++)
                        if (strcmp(((FmpAttr*)e->attrs->items[k])->name, a->name) == 0) { fmpProblem(d, FMP_E_DUPLICATE, a->nameStart, q, a->nameStart, fcFmt(c, "'%s' is a duplicate attribute name.", a->name)); break; }
                    if (q >= n) { d->state = FMP_S_ATTRNAME; d->wordStart = fmpAttrStart(a); d->tag = e; fmpProblem(d, FMP_E_ATTRIBUTE, a->nameStart, q, n, "Unexpected end of file while parsing Name has occurred."); break; }
                    r = q;
                    while (r < n && fmpSpace(s[r])) r++;
                    if (r >= n) { d->state = FMP_S_AFTERNAME; d->tag = e; q = n; break; }
                    if (s[r] != '=') {   /* a switch: the name alone */
                        if (strcmp(a->name, "xmlns") == 0 || strcmp(a->prefix, "xmlns") == 0) fmpProblem(d, FMP_E_ATTRIBUTE, a->nameStart, q, a->nameStart, fcFmt(c, "'%s' needs a value: only a bool property can be written without one.", a->name));
                        continue;
                    }
                    if (a->negated) fmpProblem(d, FMP_E_ATTRIBUTE, a->nameStart - 1, q, a->nameStart, fcFmt(c, "'!%s' is a switch and takes no value: write !%s, or %s=\"...\".", a->name, a->name, a->name));
                    a->bare = false;
                    a->hasValue = true;
                    a->value = "";
                    r++;
                    while (r < n && fmpSpace(s[r])) r++;
                    if (r >= n) { d->state = FMP_S_AFTEREQUALS; d->tag = e; fmpProblem(d, FMP_E_ATTRIBUTE, a->nameStart, r, r, "Unexpected end of file has occurred."); q = n; break; }
                    if (s[r] == '"' || s[r] == '\'') {
                        uint16_t quote = s[r];
                        int close = -1;
                        for (k = r + 1; k < n; k++) if (s[k] == quote) { close = k; break; }
                        a->quoted = true;
                        a->valueStart = r;
                        a->valueEnd = close < 0 ? n : close + 1;
                        a->closed = close >= 0;
                        a->value = fmpDecode(d, r + 1, close < 0 ? n : close, true, NULL);
                        for (k = r + 1; k < (close < 0 ? n : close); k++)
                            if (s[k] == '<') { fmpProblem(d, FMP_E_ATTRIBUTE, k, k + 1, k, "'<', hexadecimal value 0x3C, is an invalid attribute character."); break; }
                        q = a->valueEnd;
                        lastContent = q;
                        if (close < 0) {
                            d->state = FMP_S_VALUE; d->valueStart = r + 1; d->attribute = a->name; d->tag = e;
                            fmpProblem(d, FMP_E_LITERAL, r, n, n, "There is an unclosed literal string.");
                            break;
                        }
                        continue;
                    }
                    if (s[r] != '>' && s[r] != '<' && !(s[r] == '/' && r + 1 < n && s[r + 1] == '>')) {
                        /* a value without quotes: it is the value all the same */
                        int t = r;
                        while (t < n && !fmpSpace(s[t]) && s[t] != '>' && s[t] != '<' && !(s[t] == '/' && t + 1 < n && s[t + 1] == '>')) t++;
                        a->valueStart = r;
                        a->valueEnd = t;
                        a->value = fmpDecode(d, r, t, true, NULL);
                        fmpProblem(d, FMP_E_ATTRIBUTE, r, t, r, fcFmt(c, "'%s' is an unexpected token. The expected token is '\"' or '''.", fcxToken(c, s, n, r)));
                        q = t;
                        lastContent = q;
                        continue;
                    }
                    fmpProblem(d, FMP_E_ATTRIBUTE, a->nameStart, r, r, fcFmt(c, "'%s' is an unexpected token. The expected token is '\"' or '''.", fcxToken(c, s, n, r)));
                    q = r;
                    continue;
                }
                q++;
            }
            if (broke) fmpProblem(d, FMP_E_NAME, q, q + 1, q, fmpCharMessage(c, '<') );
            startTagEnd = end < 0 ? q : end;
            e->startTagEnd = startTagEnd;
            e->end = n;
            e->selfClosing = selfClosing;
            e->openTag = end < 0;
            e->insertAt = lastContent;
            if (d->state == FMP_S_TAGNAME || d->state == FMP_S_ATTRNAME || d->state == FMP_S_AFTERNAME || d->state == FMP_S_AFTEREQUALS || d->state == FMP_S_VALUE) {
                /* the text ended inside this start tag */
                d->tag = e;
                if (d->state == FMP_S_TAGNAME) fmpProblem(d, FMP_E_NAME, lt, n, n, "Unexpected end of file while parsing Name has occurred.");
            }
            if (end < 0 && q >= n && d->state == FMP_S_TEXT) { d->state = FMP_S_INTAG; d->tag = e; }   /* (the text ends between the attributes of the tag) */
            if (selfClosing) e->end = startTagEnd;
            else if (d->open->count >= FMP_MAX_DEPTH) {
                e->end = startTagEnd;
                if (!deepReported) { fmpProblem(d, FMP_E_DEPTH, lt, startTagEnd, lt, "The elements are nested too deeply."); deepReported = true; }
            } else fcListAdd(c, d->open, e);
            i = startTagEnd > lt ? startTagEnd : lt + 1;
            textFrom = i;
            if (d->state != FMP_S_TEXT) { i = n; textFrom = n; break; }
        }
    }
    fmpText(d, textFrom, n);
    /* the end of the text: elements that are not closed */
    if (d->state != FMP_S_SKIPPED) {
        bool reported = d->state == FMP_S_VALUE || d->state == FMP_S_AFTEREQUALS || (d->state == FMP_S_TAGNAME && d->tag) || d->state == FMP_S_ATTRNAME || d->state == FMP_S_CLOSETAG;
        if (d->open->count > 0 && !reported) {
            FcBuf b = {0};
            int m, shown = 0;
            fcBufStr(&b, "Unexpected end of file has occurred. The following elements are not closed: ");
            for (m = d->open->count - 1; m >= 0; m--) if (!((FmpNode*)d->open->items[m])->openTag) shown++;
            for (m = d->open->count - 1; m >= 0; m--) {
                const FmpNode* o = (const FmpNode*)d->open->items[m];
                if (o->openTag) continue;
                fcBufStr(&b, o->name);
                fcBufStr(&b, --shown > 0 ? ", " : ".");
            }
            fmpProblem(d, FMP_E_UNCLOSED, n, n, n, fcBufDone(c, &b));
        }
    }
    {
        bool hasRoot = false;
        for (k = 0; k < d->nodes->count; k++) if (((FmpNode*)d->nodes->items[k])->kind == FMP_ELEMENT) hasRoot = true;
        if (!hasRoot) {
            FmpProblem* p = (FmpProblem*)fcAlloc(c, sizeof *p);
            p->code = FMP_E_ROOT;
            p->start = p->end = 0;
            p->line = 0;
            p->col = 0;
            p->message = "Root element is missing.";
            fcListAdd(c, d->problems, p);
        }
    }
    return d;
}

/* ---- from the tree to the FcXNode tree Bind reads ---- */

typedef struct FmpNs { FcList* pairs; } FmpNs;   /* prefix, uri, prefix, uri ... (innermost last) */

static const char* fmpLookupNs(const FmpNs* ns, const char* prefix) {
    int k;
    if (strcmp(prefix, "xml") == 0) return FCX_XML_NS;
    if (strcmp(prefix, "xmlns") == 0) return FCX_XMLNS_NS;
    for (k = ns->pairs->count - 2; k >= 0; k -= 2)
        if (strcmp((const char*)ns->pairs->items[k], prefix) == 0) return (const char*)ns->pairs->items[k + 1];
    return prefix[0] ? NULL : "";
}

typedef struct FmpConv { FmpDoc* d; FmpNs ns; FcXmlError* error; jmp_buf fail; bool loose; } FmpConv;

static _Noreturn void fmpConvFail(FmpConv* v, int line, int col, const char* message) {
    v->error->message = fcFmt(v->d->c, "%s Line %d, position %d.", message, line, col);
    v->error->line = line;
    v->error->pos = col;
    longjmp(v->fail, 1);
}

static FcXNode* fmpConvElement(FmpConv* v, const FmpNode* x, FcXNode* parent) {
    FcCtx* c = v->d->c;
    FcXNode* e = (FcXNode*)fcAlloc(c, sizeof *e);
    int mark = v->ns.pairs->count;
    int k, m, i;
    e->kind = FCX_ELEMENT;
    e->line = x->line;
    e->pos = x->col;
    e->name = x->name;
    e->prefix = x->prefix;
    e->local = x->local;
    e->attrs = fcListNew(c);
    e->nodes = fcListNew(c);
    e->empty = x->selfClosing;
    if (parent) { e->parent = parent; e->index = parent->nodes->count; fcListAdd(c, parent->nodes, e); }
    for (k = 0; k < x->attrs->count; k++) {
        const FmpAttr* a = (const FmpAttr*)x->attrs->items[k];
        FcXAttr* y = (FcXAttr*)fcAlloc(c, sizeof *y);
        y->name = a->name;
        y->prefix = a->prefix;
        y->local = a->local;
        y->value = a->value;
        y->bare = a->bare;
        y->line = a->line;
        y->pos = a->col;
        fcListAdd(c, e->attrs, y);
        if (strcmp(a->name, "xmlns") == 0) { y->nsDecl = true; fcListAdd(c, v->ns.pairs, (void*)""); fcListAdd(c, v->ns.pairs, (void*)a->value); }
        else if (strcmp(a->prefix, "xmlns") == 0) { y->nsDecl = true; fcListAdd(c, v->ns.pairs, (void*)a->local); fcListAdd(c, v->ns.pairs, (void*)a->value); }
    }
    e->ns = fmpLookupNs(&v->ns, e->prefix);
    if (!e->ns && v->loose) e->ns = "";   /* (Bind: the prefix of a tag is a prefix of the markup - `local:`, `namespace:p="..."` - not an XML namespace) */
    if (!e->ns) fmpConvFail(v, e->line, e->pos, fcFmt(c, "'%s' is an undeclared prefix.", e->prefix));
    for (k = 0; k < e->attrs->count; k++) {
        FcXAttr* a = (FcXAttr*)e->attrs->items[k];
        if (strcmp(a->name, "xmlns") == 0) { a->ns = FCX_XMLNS_NS; continue; }
        if (!a->prefix[0]) { a->ns = ""; continue; }
        a->ns = fmpLookupNs(&v->ns, a->prefix);
        if (!a->ns && v->loose) a->ns = strcmp(a->prefix, "namespace") == 0 ? "urn:fire:namespace" : "";
        if (!a->ns) fmpConvFail(v, a->line, a->pos, fcFmt(c, "'%s' is an undeclared prefix.", a->prefix));
        for (m = 0; m < k && !v->loose; m++) {
            FcXAttr* b = (FcXAttr*)e->attrs->items[m];
            if (b->ns && strcmp(b->ns, a->ns) == 0 && strcmp(b->local, a->local) == 0 && a->ns[0]) fmpConvFail(v, a->line, a->pos, fcFmt(c, "'%s' is a duplicate attribute name.", a->name));
        }
    }
    for (k = 0; k < e->attrs->count; k++) {
        FcXAttr* a = (FcXAttr*)e->attrs->items[k];
        if (strcmp(a->name, "xmlns") == 0) a->ns = "";
    }
    for (i = 0; i < x->children->count; i++) {
        const FmpNode* ch = (const FmpNode*)x->children->items[i];
        FcXNode* y;
        switch (ch->kind) {
            case FMP_ELEMENT: fmpConvElement(v, ch, e); break;
            case FMP_TEXT: {
                FcXNode* last = e->nodes->count ? (FcXNode*)e->nodes->items[e->nodes->count - 1] : NULL;
                if (ch->spaceOnly) break;   /* (only white space: dropped) */
                if (last && last->kind == FCX_TEXT) {
                    FcBuf j = {0};
                    fcBufStr(&j, last->text);
                    fcBufStr(&j, ch->text);
                    last->text = fcBufDone(c, &j);
                    break;
                }
                y = (FcXNode*)fcAlloc(c, sizeof *y);
                y->kind = FCX_TEXT;
                y->text = ch->text;
                y->parent = e;
                y->index = e->nodes->count;
                fcListAdd(c, e->nodes, y);
                break;
            }
            case FMP_CDATA: case FMP_COMMENT: case FMP_PI:
                y = (FcXNode*)fcAlloc(c, sizeof *y);
                y->kind = ch->kind == FMP_CDATA ? FCX_CDATA : ch->kind == FMP_COMMENT ? FCX_COMMENT : FCX_PI;
                y->text = ch->text;
                y->target = ch->target;
                y->parent = e;
                y->index = e->nodes->count;
                fcListAdd(c, e->nodes, y);
                break;
            case FMP_DECL: break;
        }
    }
    v->ns.pairs->count = mark;
    return e;
}

/* ---- the same tree as a text (`forge-c markup --parse`) and a check of its rules ---- */

static void fmpDumpNode(FcBuf* b, const FmpNode* x, int depth) {
    int k;
    fcBufFmt(b, "%*s", depth * 2, "");
    switch (x->kind) {
        case FMP_ELEMENT:
            fcBufFmt(b, "<%s> %d..%d tag %d..%d insert %d line %d col %d%s%s%s%s", x->name, x->start, x->end, x->nameStart, x->startTagEnd, x->insertAt, x->line, x->col,
                     x->selfClosing ? " selfclosing" : "", x->openTag ? " opentag" : "", x->closed ? " closed" : "", x->endTagStart >= 0 ? " endtag" : "");
            for (k = 0; k < x->attrs->count; k++) {
                const FmpAttr* a = (const FmpAttr*)x->attrs->items[k];
                fcBufFmt(b, " [%s%s%s%s %d..%d", a->negated ? "!" : "", a->name, a->hasValue ? (a->quoted ? "=\"" : "=") : "", a->hasValue ? a->value : "", a->nameStart, a->valueEnd);
                fcBufStr(b, a->hasValue ? (a->quoted ? (a->closed ? "\"]" : "?]") : "]") : "]");
            }
            fcBufChar(b, '\n');
            for (k = 0; k < x->children->count; k++) fmpDumpNode(b, (const FmpNode*)x->children->items[k], depth + 1);
            return;
        case FMP_TEXT: fcBufFmt(b, "text %d..%d%s\n", x->start, x->end, x->spaceOnly ? " space" : ""); return;
        case FMP_COMMENT: fcBufFmt(b, "comment %d..%d\n", x->start, x->end); return;
        case FMP_CDATA: fcBufFmt(b, "cdata %d..%d\n", x->start, x->end); return;
        case FMP_PI: fcBufFmt(b, "pi %s %d..%d\n", x->target, x->start, x->end); return;
        case FMP_DECL: fcBufFmt(b, "decl %d..%d\n", x->start, x->end); return;
    }
}

/* the rules every tree keeps, whatever the text: spans inside the text and inside their parent, in order, no overlap; links and counts right */
static void fmpCheckNode(const FmpDoc* d, const FmpNode* x, const FmpNode* parent, int* prevEnd, int* elements, FcBuf* bad, const char* file) {
    int k, inner = x->start;
#define FMP_BAD(msg) fcBufFmt(bad, "%s: INVARIANT %s (%s at %d)\n", file, msg, x->kind == FMP_ELEMENT ? x->name : "node", x->start)
    if (x->start < 0 || x->end < x->start || x->end > d->n) FMP_BAD("span outside the text");
    if (x->start < *prevEnd) FMP_BAD("overlaps the node before it");
    if (x->parent != parent) FMP_BAD("parent link");
    if (parent && (x->start < parent->startTagEnd || x->end > parent->end)) FMP_BAD("outside its parent");
    if (x->line < 1 || x->col < 1) FMP_BAD("line or column");
    *prevEnd = x->end;
    if (x->kind != FMP_ELEMENT) return;
    (*elements)++;
    if (x->order < 0 || x->order >= d->elements->count || d->elements->items[x->order] != x) FMP_BAD("order");
    if (!(x->start < x->nameStart && x->nameStart <= x->nameEnd && x->nameEnd <= x->startTagEnd && x->startTagEnd <= x->end)) FMP_BAD("tag spans");
    if (x->insertAt < x->nameEnd || x->insertAt > x->startTagEnd) FMP_BAD("insertAt");
    inner = x->nameEnd;
    for (k = 0; k < x->attrs->count; k++) {
        const FmpAttr* a = (const FmpAttr*)x->attrs->items[k];
        if (fmpAttrStart(a) < inner || a->nameEnd < a->nameStart) FMP_BAD("attribute order");
        if (a->hasValue && a->valueStart >= 0 && (a->valueEnd < a->valueStart || a->valueEnd > x->startTagEnd)) FMP_BAD("attribute value span");
        inner = fmpAttrEnd(a);
        if (inner > x->startTagEnd) FMP_BAD("attribute past its tag");
    }
    {
        int childEnd = x->startTagEnd;
        for (k = 0; k < x->children->count; k++) {
            const FmpNode* ch = (const FmpNode*)x->children->items[k];
            if (ch->index != k) FMP_BAD("child index");
            fmpCheckNode(d, ch, x, &childEnd, elements, bad, file);
        }
    }
#undef FMP_BAD
}
static void fmpCheck(const FmpDoc* d, FcBuf* bad, const char* file) {
    int k, prevEnd = 0, elements = 0;
    for (k = 0; k < d->nodes->count; k++) fmpCheckNode(d, (const FmpNode*)d->nodes->items[k], NULL, &prevEnd, &elements, bad, file);
    if (elements != d->elements->count) fcBufFmt(bad, "%s: INVARIANT element count %d against %d\n", file, elements, d->elements->count);
    for (k = 0; k < d->problems->count; k++) {
        const FmpProblem* p = (const FmpProblem*)d->problems->items[k];
        if (p->start < 0 || p->end < p->start || p->end > d->n || p->line < 0 || (p->line > 0 && p->col < 1) || !p->message || !p->message[0] || p->code < 8001)
            fcBufFmt(bad, "%s: INVARIANT problem %d\n", file, k);
    }
}

/* The tree for Bind (markupbind.c): the same FcXNode tree whatever the problems of the text are (they are reported by whoever parsed it), and a prefix needs no
 * declaration: `local:Toolbar`, `namespace:p="..."` are prefixes of the markup. NULL: there is no root element. */
static FcXNode* fmpToXmlLoose(FcCtx* c, FmpDoc* d) {
    FmpConv* v;
    const FmpNode* root = NULL;
    FcXmlError error = {0};
    int k;
    for (k = 0; k < d->nodes->count; k++) if (((FmpNode*)d->nodes->items[k])->kind == FMP_ELEMENT) { root = (const FmpNode*)d->nodes->items[k]; break; }
    if (!root) return NULL;
    v = (FmpConv*)fcAlloc(c, sizeof *v);
    v->d = d;
    v->ns.pairs = fcListNew(c);
    v->error = &error;
    v->loose = true;
    if (setjmp(v->fail) != 0) return NULL;
    return fmpConvElement(v, root, NULL);
}
