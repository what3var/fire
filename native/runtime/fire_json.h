/* JSON (docs/stdlib/json.md, `#import "json"`) for native programs, in C: the tables of the program's classes that the engine reads (the program defines them and the
 * functions declared below: generated, after this file) and the engine itself (FIRE_JSON_IMPLEMENTATION). The program includes this file after fire_rt.h. */
#ifndef FIRE_JSON_H
#define FIRE_JSON_H

#include <errno.h>

FIRE_BEGIN

/* A field as JSON sees it: the name in the JSON text, the slot in the object, the declared type (`int`, `Point`, `List<Point>`, `$0`, "" for
 * an untyped one) and the unit it is declared with (0: none). */
/* `arr`: a field declared as a typed array (FieldInfo.RequiredArray: the element | the rank << 8; 0: none) - what is read for it is typed */
typedef struct JsonFieldInfo { const char* name; uint32_t slot; const char* type; uint32_t unit; uint16_t arr; uint8_t defined; uint8_t raw; uint16_t rawOff; int8_t half; uint32_t arrClass; const uint32_t* arrMap; } JsonFieldInfo;   /* (arrClass: `Dog pets[]` - the entry of the elements in g_arrClasses, 0: a number array; arrMap: a library module's - the entry is arrMap[arrClass], see TArg) */   /* (half: a narrow field - nvGet/nvSet, 0 or 1; -1: a whole slot) */   /* (raw: a packed field - FIRE_RAW_*, at rawOff of objRaw) */   /* (defined: the kind of a `defined` field, SPEC 8.10b) */
/* A class: its name (as the program knows it, `Box`1` for a generic one whose plain name is taken), the plain name, its fields, `flags` (1 actor, 2 has
 * OnDeserialized(), 4 the List of the prelude, 8 JsonObject, 16 not serializable: `[NotSerializable]` or `"serializable": false` in its package) and the number of its
 * type parameters. */
/* (fields: the njson fields that go to JSON, then the `defined` fields that do not, then a row with a NULL name) */
typedef struct JsonClassInfo { const char* name; const char* plain; uint32_t nfields; const JsonFieldInfo* fields; uint32_t njson; uint8_t flags; uint8_t ntparams; uint16_t nraw; } JsonClassInfo;   /* (nraw: the bytes of its packed fields) */
/* The slots of the classes JSON fills itself (-1: not in the program). */
typedef struct JsonSpecial { int32_t listCls, listItems, listCount; int32_t objCls, objKeys, objValues, objCount; int32_t listOwns, ownsEnum; int8_t listCountHalf, objCountHalf; } JsonSpecial;   /* (the halves: a narrow count - nvGet/nvSet; -1: a whole slot; -2: a packed int, listCount/objCount its offset in objRaw) */

/* Generated (the program): the class with this id (null: none), the id of a class name (-1: none), the text of a type argument (null: not known), the type
 * argument of a text (null: none), the special slots. */
FIRE_HOST_EXTERN const JsonClassInfo* jsonClassAt(uint32_t cls);
FIRE_HOST_EXTERN int32_t jsonClassNamed(const char* name);
/* A class of the program that is not serializable and not in the tables (the native build left it out): its name, null for any other name. */
FIRE_HOST_EXTERN const char* jsonExcludedNamed(const char* name);
FIRE_HOST_EXTERN const char* jsonTArgText(const TArg* t);
FIRE_HOST_EXTERN const TArg* jsonTArgFor(const char* text);
FIRE_HOST_EXTERN const JsonSpecial* jsonSpecial(void);
/* A field of an object by its place: a narrow one (two share the slot: `half` 0 or 1) or a whole slot (`half` -1). */
/* (half -2: a packed int - the count of a List in a program of modules - at the offset `slot` of objRaw) */
static Value jsFieldGet(Obj* o, uint32_t slot, int half) { return half == -2 ? rawGet(o, FIRE_RAW_INT, (uint16_t)slot, 0) : half >= 0 ? nvGet(&objFields(o)[slot], half) : objFields(o)[slot]; }

/* The engine (below, in the program): `__JsonCall(id, ...)` - 1 Serialize(value, flags), 2 Deserialize(text[, typeName]) -> [value, objects with
 * OnDeserialized], 3 Parse(text). `callType` is the type argument of the generic method that calls it (`Json.Deserialize<Person>`), null when there is none. */
Value fire_jsonCall(int argc, Value op, Value a1, Value a2, const char* callType, OwnList* list);

/* ==== The engine: the same as fire.Standard.JsonMethods of the VM - the same text, the same errors. In the program (C) that defines FIRE_JSON_IMPLEMENTATION
 * before it includes this file. Errors are not exceptions while it works: the first one is kept in the context, every step returns early once there is one,
 * and the end of the call throws it (a JsonException, or what the error says). Everything the engine makes for itself - texts, lists, the parsed tree - comes
 * from the arena of the call and is freed at its end. ==== */
#ifdef FIRE_JSON_IMPLEMENTATION

enum { JSON_FLAG_ACTOR = 1, JSON_FLAG_HOOK = 2, JSON_FLAG_LIST = 4, JSON_FLAG_OBJECT = 8, JSON_FLAG_EXCLUDED = 16 };

/* What a class that is not serializable says (the same text as the VM). */
#define JSON_NOT_SERIALIZABLE "it is not serializable ([NotSerializable] on it or a base class, or \"serializable\": false in its package)."

typedef struct JsCtx {
    bool failed;
    const char* message;
    const char* errorClass;
    void** blocks;      /* the arena: every block that was allocated (malloc), freed at the end */
    size_t nblocks, capBlocks;
} JsCtx;

static void* jsAlloc(JsCtx* J, size_t n) {
    void* p = fire_malloc(n ? n : 1);
    if (FIRE_UNLIKELY(!p)) allocFailed();
    if (J->nblocks == J->capBlocks) {
        size_t cap = J->capBlocks ? J->capBlocks * 2 : 64;
        void** grown = (void**)fire_realloc(J->blocks, cap * sizeof(void*));
        if (FIRE_UNLIKELY(!grown)) allocFailed();
        J->blocks = grown;
        J->capBlocks = cap;
    }
    J->blocks[J->nblocks++] = p;
    return p;
}
static void jsFreeAll(JsCtx* J) {
    size_t i;
    for (i = 0; i < J->nblocks; i++) free(J->blocks[i]);
    free(J->blocks);
    J->blocks = NULL;
    J->nblocks = J->capBlocks = 0;
}
/* A list that grows (from the arena): `*items` with `*n` of `*cap` elements of `size` bytes; room for one more. */
static void jsGrow(JsCtx* J, void** items, size_t n, size_t* cap, size_t size) {
    size_t newCap;
    void* grown;
    if (n < *cap) return;
    newCap = *cap ? *cap * 2 : 8;
    grown = jsAlloc(J, newCap * size);
    if (n) memcpy(grown, *items, n * size);
    *items = grown;
    *cap = newCap;
}

/* ---- texts (UTF-8, from the arena) ---- */
static const char* jsDup(JsCtx* J, const char* s, size_t n) {
    char* r = (char*)jsAlloc(J, n + 1);
    if (n) memcpy(r, s, n);
    r[n] = 0;
    return r;
}
static const char* jsCat(JsCtx* J, const char* a, const char* b) {
    size_t na = strlen(a), nb = strlen(b);
    char* r = (char*)jsAlloc(J, na + nb + 1);
    memcpy(r, a, na);
    memcpy(r + na, b, nb + 1);
    return r;
}
static const char* jsCat3(JsCtx* J, const char* a, const char* b, const char* c) { return jsCat(J, jsCat(J, a, b), c); }
static const char* jsCat5(JsCtx* J, const char* a, const char* b, const char* c, const char* d, const char* e) { return jsCat(J, jsCat(J, jsCat3(J, a, b, c), d), e); }
static bool jsEq(const char* a, const char* b) { return strcmp(a, b) == 0; }
static bool jsEndsWith(const char* s, const char* tail) { size_t n = strlen(tail), m = strlen(s); return m >= n && memcmp(s + m - n, tail, n) == 0; }

/* A destroyed object, array or buffer met while writing: the DestroyedException any access gives, not a silent `null`. */
#define JSON_DESTROYED "A value to write to JSON is destroyed: an object, array or buffer that belonged to a block that has ended (give it with `take` to what keeps it) or that was deleted."
static void jsFail(JsCtx* J, const char* text, const char* cls) {
    if (J->failed) return;
    J->failed = true;
    J->message = text;
    J->errorClass = cls;
}

/* UTF-16 <-> UTF-8 */
typedef struct JsU16 { fire_char16* p; size_t n, cap; } JsU16;
typedef struct JsBytes { uint8_t* p; size_t n, cap; } JsBytes;
typedef struct JsStrs { const char** p; size_t n, cap; } JsStrs;

static void jsPush16(JsCtx* J, JsU16* out, fire_char16 c) {
    jsGrow(J, (void**)&out->p, out->n, &out->cap, sizeof(fire_char16));
    out->p[out->n++] = c;
}
static void jsAscii(JsCtx* J, JsU16* out, const char* text) { for (; *text; text++) jsPush16(J, out, (fire_char16)(unsigned char)*text); }
static void jsPushStr(JsCtx* J, JsStrs* list, const char* s) {
    jsGrow(J, (void**)&list->p, list->n, &list->cap, sizeof(const char*));
    list->p[list->n++] = s;
}

static size_t jsUtf8Put(char* out, uint32_t c) {
    if (c < 0x80) { out[0] = (char)c; return 1; }
    if (c < 0x800) { out[0] = (char)(0xC0 | (c >> 6)); out[1] = (char)(0x80 | (c & 0x3F)); return 2; }
    if (c < 0x10000) { out[0] = (char)(0xE0 | (c >> 12)); out[1] = (char)(0x80 | ((c >> 6) & 0x3F)); out[2] = (char)(0x80 | (c & 0x3F)); return 3; }
    out[0] = (char)(0xF0 | (c >> 18)); out[1] = (char)(0x80 | ((c >> 12) & 0x3F)); out[2] = (char)(0x80 | ((c >> 6) & 0x3F)); out[3] = (char)(0x80 | (c & 0x3F));
    return 4;
}
static const char* jsUtf8(JsCtx* J, const fire_char16* p, size_t n) {
    char* out = (char*)jsAlloc(J, n * 3 + 1);
    size_t k = 0, i;
    for (i = 0; i < n; i++) {
        uint32_t c = p[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < n && p[i + 1] >= 0xDC00 && p[i + 1] < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (uint32_t)(p[i + 1] - 0xDC00); i++; }
        k += jsUtf8Put(out + k, c);
    }
    out[k] = 0;
    return out;
}
static const char* jsUtf8Char(JsCtx* J, uint32_t c) { char text[5]; size_t n = jsUtf8Put(text, c); return jsDup(J, text, n); }
static JsU16 jsUtf16(JsCtx* J, const char* s) {
    JsU16 out = {NULL, 0, 0};
    size_t i = 0, len = strlen(s);
    while (i < len) {
        uint8_t c = (uint8_t)s[i];
        uint32_t cp;
        int extra, k;
        if (c < 0x80) { cp = c; extra = 0; }
        else if ((c & 0xE0) == 0xC0) { cp = c & 0x1F; extra = 1; }
        else if ((c & 0xF0) == 0xE0) { cp = c & 0x0F; extra = 2; }
        else { cp = c & 0x07; extra = 3; }
        i++;
        for (k = 0; k < extra && i < len; k++, i++) cp = (cp << 6) | ((uint8_t)s[i] & 0x3F);
        if (cp >= 0x10000) { cp -= 0x10000; jsPush16(J, &out, (fire_char16)(0xD800 + (cp >> 10))); jsPush16(J, &out, (fire_char16)(0xDC00 + (cp & 0x3FF))); }
        else jsPush16(J, &out, (fire_char16)cp);
    }
    return out;
}
static bool js16IsAscii(const fire_char16* p, size_t n, const char* ascii) {
    size_t m = strlen(ascii), i;
    if (n != m) return false;
    for (i = 0; i < n; i++) if (p[i] != (fire_char16)(unsigned char)ascii[i]) return false;
    return true;
}

/* ---- type names ---- */
static const char* jsTrim(JsCtx* J, const char* s, size_t a, size_t b) {
    while (a < b && s[a] == ' ') a++;
    while (b > a && s[b - 1] == ' ') b--;
    return jsDup(J, s + a, b - a);
}
/* A `defined` type argument is "!int" in the texts of the compiler, "defined int" where a person reads it: in `$type` and in the messages. */
static const char* jsShown(JsCtx* J, const char* type) {
    const char* at;
    while ((at = strchr(type, '!')) != NULL) {
        size_t n = (size_t)(at - type), from = n;
        if (at[1] == '[') {   /* ("int![]": `defined int[]` - the word goes before the type the brackets belong to) */
            int depth = 0;
            for (; from > 0 && (depth > 0 || (type[from - 1] != '<' && type[from - 1] != ',')); from--) depth += type[from - 1] == '>' ? 1 : type[from - 1] == '<' ? -1 : 0;
        }
        type = jsCat5(J, jsDup(J, type, from), "defined ", jsDup(J, type + from, n - from), at + 1, "");
    }
    while ((at = strchr(type, '~')) != NULL) {   /* ("int~[]": `frozen int[]`, "int~[][]": `(frozen int[])[]`) */
        size_t n = (size_t)(at - type), from = n;
        int depth = 0;
        bool open = at[3] == '[';
        for (; from > 0 && (depth > 0 || (type[from - 1] != '<' && type[from - 1] != ',' && !(type[from - 1] == ' ' && from > 1 && type[from - 2] == ','))); from--) depth += type[from - 1] == '>' ? 1 : type[from - 1] == '<' ? -1 : 0;
        type = jsCat5(J, jsDup(J, type, from), open ? "(" : "", fireIsFrozenShown(type + from) ? "" : "frozen ", jsDup(J, type + from, n - from), jsCat3(J, "[]", open ? ")" : "", at + 3));
    }
    return type;
}
static const char* jsMarked(JsCtx* J, const char* type) {
    const char* at = type;
    while ((at = strstr(at, "frozen ")) != NULL) {   /* (the way back of jsShown) */
        size_t n = (size_t)(at - type), len, e;
        int depth = 0;
        bool paren = n > 0 && type[n - 1] == '(';
        const char* marks = "";
        if (n > 0 && !strchr("<, (", type[n - 1])) { at += 7; continue; }
        at += 7;
        for (len = 0; at[len] && (depth > 0 || (at[len] != ',' && at[len] != '>' && at[len] != ')')); len++) depth += at[len] == '<' ? 1 : at[len] == '>' ? -1 : 0;
        for (e = len; fireIsArrText(at, e); e -= 2) marks = jsCat(J, "~[]", marks);
        type = jsCat5(J, jsDup(J, type, n - paren), jsDup(J, at, e), marks, at + len + (paren && at[len] == ')'), "");
        at = type + (n - paren);
    }
    at = type;
    while ((at = strstr(at, "defined ")) != NULL) {
        size_t n = (size_t)(at - type), len;
        int depth = 0;
        if (n > 0 && type[n - 1] != '<' && type[n - 1] != ',' && type[n - 1] != ' ') { at += 8; continue; }
        at += 8;
        for (len = 0; at[len] && (depth > 0 || (at[len] != ',' && at[len] != '>')); len++) depth += at[len] == '<' ? 1 : at[len] == '>' ? -1 : 0;
        if (fireIsArrText(at, len)) type = jsCat5(J, jsDup(J, type, n), jsDup(J, at, len - 2), "!", at + len - 2, "");   /* ("int~[]": "int~![]") */
        else type = jsCat3(J, jsDup(J, type, n), "!", at);
        at = type + n;
    }
    return type;
}
/* `List<Point>` -> ("List", ["Point"]), `Point` -> ("Point", []). */
static const char* jsSplitGeneric(JsCtx* J, const char* type, JsStrs* args) {
    const char* lt = strchr(type[0] == '!' ? ++type : type, '<');
    size_t len = strlen(type), start, i;
    int depth = 0;
    if (!lt || len == 0 || type[len - 1] != '>') return type;
    start = (size_t)(lt - type) + 1;
    for (i = start; i + 1 < len; i++) {
        char ch = type[i];
        if (ch == '<') depth++;
        else if (ch == '>') depth--;
        else if (ch == ',' && depth == 0) { if (args) jsPushStr(J, args, jsTrim(J, type, start, i)); start = i + 1; }
    }
    if (args) jsPushStr(J, args, jsTrim(J, type, start, len - 1));
    return jsTrim(J, type, 0, (size_t)(lt - type));
}
/* The plain name of a class: `Box`1` -> `Box`. */
static const char* jsPlainName(JsCtx* J, const char* name) {
    const char* tick = strchr(name, '`');
    return tick ? jsDup(J, name, (size_t)(tick - name)) : name;
}
static const char* jsPlain(JsCtx* J, const char* type) { return jsPlainName(J, jsSplitGeneric(J, type, NULL)); }
static const char* jsElementType(JsCtx* J, const char* type) {
    JsStrs args = {NULL, 0, 0};
    if (jsEndsWith(type, "[]")) return jsDup(J, type, fireArrTextElem(type, strlen(type)));
    if (jsEq(jsSplitGeneric(J, type, &args), "List") && args.n == 1) return args.p[0];
    return "";
}
/* The text of a type argument as the VM keeps it ("" when not known). */
static const char* jsTArgName(JsCtx* J, const TArg* t) {
    const char* text;
    const char* at;
    if (!t) return "";
    text = jsonTArgText(t);
    if (text) return text;
    text = t->display ? jsMarked(J, t->display) : "";
    while ((at = strstr(text, " : ")) != NULL) text = jsCat3(J, jsDup(J, text, (size_t)(at - text)), ":", at + 3);   /* ("List<int : cm>": a unit found at run time) */
    return text;
}
/* the unit a type text names ("cm" of "int:cm"); false: none of the program, or no single one ("any", "any m") */
static bool jsUnitNamed(const char* name, uint32_t* unit) {
    uint32_t i;
    for (i = 0; i < g_udCount; i++) if (g_ud[i].name && strcmp(g_ud[i].name, name) == 0) { *unit = i; return true; }
    return false;
}
/* The type arguments of an object (none when it has none or one is not known). */
static JsStrs jsTypeArgs(JsCtx* J, Obj* o, const JsonClassInfo* c) {
    JsStrs result = {NULL, 0, 0};
    uint32_t k;
    if (!objTArgs(o) || !c || c->ntparams == 0) return result;
    for (k = 0; k < c->ntparams; k++) jsPushStr(J, &result, jsTArgName(J, objTArgs(o)[k]));
    return result;
}
/* The text of a slot's type with the type parameters of the class (`$0`, `List<$0>[]`) replaced by `args`, from *s on; not known (NULL, ""): `any` inside of
 * another type, else nothing. Written at out + pos, the new end is returned. (The generator has the same: fgJsonSubst.) */
static size_t jsSubstPut(char* out, size_t pos, size_t cap, const char* t, size_t n) {
    if (pos + n >= cap) n = cap > pos + 1 ? cap - pos - 1 : 0;
    memcpy(out + pos, t, n);
    return pos + n;
}
static size_t jsSubstAt(const char** s, const char* const* args, uint32_t nargs, bool nested, char* out, size_t pos, size_t cap) {
    const char* p = *s;
    char mark = *p == '!' || *p == '?' ? *p++ : 0;
    size_t start = pos;
    if (*p == '$') {
        uint32_t k = (uint32_t)atoi(p + 1);
        const char* arg = k < nargs && args[k] && args[k][0] ? args[k] : nested ? "any" : "";
        for (p++; *p >= '0' && *p <= '9'; p++) {}
        pos = jsSubstPut(out, pos, cap, arg, strlen(arg));
    } else {
        const char* e = p;
        while (*e && *e != '<' && *e != ',' && *e != '>') e++;
        pos = jsSubstPut(out, pos, cap, p, (size_t)(e - p));
        p = e;
        if (*p == '<') {
            for (;;) {
                pos = jsSubstPut(out, pos, cap, p, 1);   /* (`<`, `,`) */
                for (p++; *p == ' '; p++) {}
                pos = jsSubstAt(&p, args, nargs, true, out, pos, cap);
                if (*p != ',') break;
            }
            if (*p == '>') p++;
            pos = jsSubstPut(out, pos, cap, ">", 1);
        }
    }
    while (*p == '[' || *p == '~' || (*p == '!' && p[1] == '[')) {   /* (`T items[]`: the elements of a plain array; an array of what is not known is not known) */
        bool frozen = *p == '~', defined = p[frozen] == '!', known = pos > start && !(pos - start == 3 && !memcmp(out + start, "any", 3));
        p += (defined ? 3 : 2) + frozen;
        if (!known) continue;
        if (out[start] == '!') { memmove(out + start, out + start + 1, pos - start - 1); pos--; }
        if (fireIsDefinedArrText(out + start, pos - start)) { memcpy(out + pos - 3, "[]", 2); pos--; }
        pos = jsSubstPut(out, pos, cap, frozen ? "~[]" : "[]", frozen ? 3 : 2);
        if (defined && fireCanDefineArrText(out + start, pos - start)) pos = jsSubstPut(out, pos - 2, cap, "![]", 3);
    }
    if (mark == '!' && pos > start && out[start] != '!' && !fireIsDefinedArrText(out + start, pos - start) && !(pos - start == 3 && !memcmp(out + start, "any", 3)) && pos + 2 < cap) {
        if (fireCanDefineArrText(out + start, pos - start)) pos = jsSubstPut(out, pos - 2, cap, "![]", 3);
        else if (!fireIsArrText(out + start, pos - start)) { memmove(out + start + 1, out + start, pos - start); out[start] = '!'; pos++; }
    } else if (mark == '?' && pos > start && pos + 2 < cap) {   /* (`undefined T v`: null is a value of it) */
        if (out[start] == '!') { memmove(out + start, out + start + 1, pos - start - 1); pos--; }
        else if (out[start] == '$') { memmove(out + start + 1, out + start, pos - start); out[start] = '?'; pos++; }
    }
    *s = p;
    return pos;
}
/* The type of a slot with the type parameters of the class replaced by the object's type arguments. */
static const char* jsSubstitute(JsCtx* J, const char* type, Obj* o, const JsonClassInfo* c) {
    const char* args[FIRE_TARGS_MAX];
    char out[1024];
    uint32_t k, n = o && objTArgs(o) && c ? c->ntparams : 0;
    size_t len;
    if (!strchr(type, '$')) return type[0] == '?' ? type + 1 : type;
    if (n > FIRE_TARGS_MAX) n = FIRE_TARGS_MAX;
    for (k = 0; k < n; k++) args[k] = jsTArgName(J, objTArgs(o)[k]);
    len = jsSubstAt(&type, args, n, false, out, 0, sizeof out);
    return len ? jsDup(J, out, len) : "";
}

static const char* const kJsB64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
static const char* jsBase64(JsCtx* J, const uint8_t* p, FireLen n) {
    char* out = (char*)jsAlloc(J, (size_t)(n + 2) / 3 * 4 + 1);
    size_t k = 0;
    FireLen i;
    for (i = 0; i < n; i += 3) {
        uint32_t b = (uint32_t)p[i] << 16 | (i + 1 < n ? (uint32_t)p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0);
        out[k++] = kJsB64[(b >> 18) & 63];
        out[k++] = kJsB64[(b >> 12) & 63];
        out[k++] = i + 1 < n ? kJsB64[(b >> 6) & 63] : '=';
        out[k++] = i + 2 < n ? kJsB64[b & 63] : '=';
    }
    out[k] = 0;
    return out;
}
/* Base64 like Convert.FromBase64String (spaces are skipped); false when the text is not base64. */
static bool jsFromBase64(JsCtx* J, const fire_char16* s, size_t n, JsBytes* out) {
    uint32_t acc = 0;
    int bits = 0, chars = 0, pad = 0;
    size_t i;
    for (i = 0; i < n; i++) {
        fire_char16 ch = s[i];
        int v;
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') continue;
        if (ch >= 'A' && ch <= 'Z') v = ch - 'A';
        else if (ch >= 'a' && ch <= 'z') v = ch - 'a' + 26;
        else if (ch >= '0' && ch <= '9') v = ch - '0' + 52;
        else if (ch == '+') v = 62;
        else if (ch == '/') v = 63;
        else if (ch == '=') { pad++; chars++; continue; }
        else return false;
        if (pad > 0) return false;
        chars++;
        acc = (acc << 6) | (uint32_t)v;
        bits += 6;
        if (bits >= 8) {
            bits -= 8;
            jsGrow(J, (void**)&out->p, out->n, &out->cap, 1);
            out->p[out->n++] = (uint8_t)((acc >> bits) & 0xFF);
        }
    }
    return chars % 4 == 0 && pad <= 2;
}

/* A float as JSON: the shortest text that reads back as the same number, always with a `.` or an exponent. */
static void jsFloat(JsCtx* J, JsU16* out, double d) {
    char text[48];
    int n = formatFloating(d, false, text);
    text[n] = 0;
    jsAscii(J, out, text);
    if (!strchr(text, '.') && !strchr(text, 'E') && !strchr(text, 'e')) jsAscii(J, out, ".0");
}
static void jsString(JsCtx* J, JsU16* out, const fire_char16* p, size_t n) {
    size_t i;
    jsPush16(J, out, '"');
    for (i = 0; i < n; i++) {
        fire_char16 c = p[i];
        switch (c) {
            case '"': jsAscii(J, out, "\\\""); break;
            case '\\': jsAscii(J, out, "\\\\"); break;
            case '\n': jsAscii(J, out, "\\n"); break;
            case '\r': jsAscii(J, out, "\\r"); break;
            case '\t': jsAscii(J, out, "\\t"); break;
            case '\b': jsAscii(J, out, "\\b"); break;
            case '\f': jsAscii(J, out, "\\f"); break;
            default:
                if (c < 0x20) { char esc[8]; snprintf(esc, sizeof esc, "\\u%04x", (unsigned)c); jsAscii(J, out, esc); }
                else jsPush16(J, out, c);
        }
    }
    jsPush16(J, out, '"');
}
static void jsStringUtf8(JsCtx* J, JsU16* out, const char* utf8) { JsU16 s = jsUtf16(J, utf8); jsString(J, out, s.p, s.n); }

/* ---- a map of pointers (the writer: how often an object is reached, its id, whether it is written, whether its owner is in the graph) ---- */
typedef struct JsSeen { const void* key; int seen; int id; uint8_t written; uint8_t ownerInGraph; } JsSeen;
typedef struct JsSeenMap { JsSeen* items; size_t count, cap; } JsSeenMap;
static size_t jsHashPtr(const void* p) { uintptr_t x = (uintptr_t)p; x ^= x >> 33; x *= (uintptr_t)0xff51afd7ed558ccdULL; x ^= x >> 33; return (size_t)x; }
static JsSeen* jsSeenFind(JsSeenMap* m, const void* key) {
    size_t i;
    if (!m->cap) return NULL;
    for (i = jsHashPtr(key) & (m->cap - 1); m->items[i].key; i = (i + 1) & (m->cap - 1))
        if (m->items[i].key == key) return &m->items[i];
    return NULL;
}
static JsSeen* jsSeenGet(JsCtx* J, JsSeenMap* m, const void* key) {
    JsSeen* e = jsSeenFind(m, key);
    size_t i;
    if (e) return e;
    if ((m->count + 1) * 2 > m->cap) {
        size_t cap = m->cap ? m->cap * 2 : 64, k;
        JsSeen* old = m->items;
        size_t oldCap = m->cap;
        m->items = (JsSeen*)jsAlloc(J, cap * sizeof(JsSeen));
        memset(m->items, 0, cap * sizeof(JsSeen));
        m->cap = cap;
        for (k = 0; k < oldCap; k++)
            if (old[k].key) {
                for (i = jsHashPtr(old[k].key) & (cap - 1); m->items[i].key; i = (i + 1) & (cap - 1)) { }
                m->items[i] = old[k];
            }
    }
    for (i = jsHashPtr(key) & (m->cap - 1); m->items[i].key; i = (i + 1) & (m->cap - 1)) { }
    m->items[i].key = key;
    m->count++;
    return &m->items[i];
}

/* ---- writing ---- */
typedef struct JsWriter {
    JsCtx* J;
    bool indent, typeNames;
    JsU16 out;
    JsSeenMap map;
    const void** order;   /* (the order of discovery: the ids follow it, like the VM) */
    size_t norder, capOrder;
    int depth;
} JsWriter;
typedef struct JsPending { Value v; const void* container; uint8_t containerKind; } JsPending;

/* Does the container (an object or an array) own the item? */
static bool jsOwns(const void* container, uint8_t containerKind, const Owned* item) {
    if (!item->owner) return false;
    if (containerKind == K_Class) return objOwns((const Obj*)container, item);
    if (containerKind == K_Array) { const Arr* a = (const Arr*)container; return a->parts && item->owner == a->parts; }
    return false;
}
/* A Dictionary is an object of its entries (`{"a": 5}`): the slot of a field of its table, by its name; false: `c` is no Dictionary (of the prelude) */
static const JsonFieldInfo* jsFieldNamed(const JsonClassInfo* c, const char* name) {
    uint32_t i;
    for (i = 0; i < c->njson; i++) if (jsEq(c->fields[i].name, name)) return &c->fields[i];
    return NULL;
}
static bool jsIsDictionary(const JsonClassInfo* c) { return jsEq(c->plain, "Dictionary") && jsFieldNamed(c, "keys") && jsFieldNamed(c, "vals") && jsFieldNamed(c, "live") && jsFieldNamed(c, "used"); }
typedef struct JsEntries { Value *keys, *vals, *live; int64_t n; } JsEntries;
static Value jsNamedGet(Obj* o, const JsonFieldInfo* f) { return f->raw ? rawGet(o, f->raw, f->rawOff, f->unit) : jsFieldGet(o, f->slot, f->half); }
/* its entries: the places 0..n-1 of the three arrays, those with `live` true (n 0: destroyed or empty) */
static JsEntries jsEntriesOf(Obj* o, const JsonClassInfo* c) {
    JsEntries e = {NULL, NULL, NULL, 0};
    Value k = jsNamedGet(o, jsFieldNamed(c, "keys")), v = jsNamedGet(o, jsFieldNamed(c, "vals")), l = jsNamedGet(o, jsFieldNamed(c, "live")), used = jsNamedGet(o, jsFieldNamed(c, "used"));
    if (k.kind != K_Array || v.kind != K_Array || l.kind != K_Array || !leafAlive(k) || !leafAlive(v) || !leafAlive(l) || used.kind != K_Int) return e;
    e.n = used.i;
    if (e.n > (int64_t)arrOf(k)->length) e.n = arrOf(k)->length;
    if (e.n > (int64_t)arrOf(v)->length) e.n = arrOf(v)->length;
    if (e.n > (int64_t)arrOf(l)->length) e.n = arrOf(l)->length;
    e.keys = arrItems(arrOf(k)); e.vals = arrItems(arrOf(v)); e.live = arrItems(arrOf(l));
    return e;
}
static bool jsLiveEntry(const JsEntries* e, int64_t i) { return e->live[i].kind == K_Bool && e->live[i].i != 0; }
/* the members of an object can only be named by texts, and a name with `$` in front is JSON's own: false - it is written as `"$entries": [[key, value], ...]` */
static bool jsPlainKeys(const JsEntries* e) {
    int64_t i;
    for (i = 0; i < e->n; i++) if (jsLiveEntry(e, i)) { const Str* s; if (e->keys[i].kind != K_String) return false; s = strOf(e->keys[i]); if (s->length > 0 && s->data[0] == '$') return false; }
    return true;
}
static int jsIdOf(JsWriter* w, const void* key) { JsSeen* e = jsSeenFind(&w->map, key); return e ? e->id : 0; }

static void jsDiscover(JsWriter* w, Value start) {
    JsCtx* J = w->J;
    JsPending* stack = NULL;
    size_t n = 0, cap = 0, i;
    int next = 1;
    jsGrow(J, (void**)&stack, n, &cap, sizeof(JsPending));
    stack[n].v = start; stack[n].container = NULL; stack[n].containerKind = K_Undefined; n++;
    while (n > 0) {
        JsPending p = stack[--n];
        Value v = p.v;
        const void* key;
        JsSeen* e;
        if (v.kind != K_Class && v.kind != K_Array && v.kind != K_Buffer) continue;
        if (!leafAlive(v)) continue;
        key = leafOf(v);
        e = jsSeenGet(J, &w->map, key);
        if (p.container && jsOwns(p.container, p.containerKind, (const Owned*)key)) e->ownerInGraph = 1;
        if (e->seen > 0) { e->seen++; continue; }
        e->seen = 1;
        jsGrow(J, (void**)&w->order, w->norder, &w->capOrder, sizeof(const void*));
        w->order[w->norder++] = key;
        if (v.kind == K_Class) {
            Obj* o = objAt(v);
            const JsonClassInfo* c = jsonClassAt(o->cls);
            int64_t k;
            if (!c) continue;
            if (c->flags & JSON_FLAG_LIST) {
                const JsonSpecial* sp = jsonSpecial();
                Value items = objFields(o)[sp->listItems], count = jsFieldGet(o, (uint32_t)sp->listCount, sp->listCountHalf);
                if (items.kind == K_Array && leafAlive(items)) {
                    Arr* a = arrOf(items);
                    int64_t m = count.kind == K_Int ? count.i : 0;
                    if (m > (int64_t)a->length) m = a->length;
                    /* (the elements belong to the list, not to its array - as Add and the reader give them) */
                    for (k = m - 1; k >= 0; k--) {
                        jsGrow(J, (void**)&stack, n, &cap, sizeof(JsPending));
                        stack[n].v = arrItems(a)[k]; stack[n].container = o; stack[n].containerKind = K_Class; n++;
                    }
                }
                continue;
            }
            if (c->flags & JSON_FLAG_OBJECT) {
                /* (the values belong to the JsonObject - Set and the reader give them to it; the keys are strings) */
                const JsonSpecial* sp = jsonSpecial();
                Value values = objFields(o)[sp->objValues], count = jsFieldGet(o, (uint32_t)sp->objCount, sp->objCountHalf);
                if (values.kind == K_Array && leafAlive(values)) {
                    Arr* a = arrOf(values);
                    int64_t m = count.kind == K_Int ? count.i : 0;
                    if (m > (int64_t)a->length) m = a->length;
                    for (k = m - 1; k >= 0; k--) {
                        jsGrow(J, (void**)&stack, n, &cap, sizeof(JsPending));
                        stack[n].v = arrItems(a)[k]; stack[n].container = o; stack[n].containerKind = K_Class; n++;
                    }
                }
                continue;
            }
            if (jsIsDictionary(c)) {   /* (keys and values belong to the dictionary) */
                JsEntries en = jsEntriesOf(o, c);
                for (k = en.n * 2 - 1; k >= 0; k--) {
                    if (!jsLiveEntry(&en, k / 2)) continue;
                    jsGrow(J, (void**)&stack, n, &cap, sizeof(JsPending));
                    stack[n].v = (k & 1 ? en.vals : en.keys)[k / 2]; stack[n].container = o; stack[n].containerKind = K_Class; n++;
                }
                continue;
            }
            for (k = (int64_t)c->njson - 1; k >= 0; k--) {
                if (c->fields[k].raw) continue;   /* (a packed field: a number, nothing to walk) */
                jsGrow(J, (void**)&stack, n, &cap, sizeof(JsPending));
                stack[n].v = objFields(o)[c->fields[k].slot]; stack[n].container = o; stack[n].containerKind = K_Class; n++;
            }
        } else if (v.kind == K_Array) {
            Arr* a = arrOf(v);
            int64_t k;
            for (k = (int64_t)a->length - 1; k >= 0; k--) {
                jsGrow(J, (void**)&stack, n, &cap, sizeof(JsPending));
                stack[n].v = arrItems(a)[k]; stack[n].container = a; stack[n].containerKind = K_Array; n++;
            }
        }
    }
    for (i = 0; i < w->norder; i++) {
        JsSeen* e = jsSeenFind(&w->map, w->order[i]);
        if (e->seen > 1) e->id = next++;
    }
}

static void jsNewLine(JsWriter* w) {
    int i;
    if (!w->indent) return;
    jsPush16(w->J, &w->out, '\n');
    for (i = 0; i < w->depth * 2; i++) jsPush16(w->J, &w->out, ' ');
}
static void jsKey16(JsWriter* w, const fire_char16* p, size_t n, bool* first) {
    if (!*first) jsPush16(w->J, &w->out, ',');
    *first = false;
    jsNewLine(w);
    jsString(w->J, &w->out, p, n);
    jsAscii(w->J, &w->out, w->indent ? ": " : ":");
}
static void jsKey(JsWriter* w, const char* name, bool* first) { JsU16 s = jsUtf16(w->J, name); jsKey16(w, s.p, s.n, first); }
static void jsNumber(JsWriter* w, int64_t i) { char text[32]; snprintf(text, sizeof text, "%lld", (long long)i); jsAscii(w->J, &w->out, text); }
static void jsRef(JsWriter* w, int id) { jsAscii(w->J, &w->out, "{\"$ref\":"); jsNumber(w, id); jsPush16(w->J, &w->out, '}'); }

static bool jsCanDefine(JsWriter* w, const void* key, const void* container, uint8_t containerKind) {
    JsSeen* e = jsSeenFind(&w->map, key);
    if (e && e->written) return false;
    if (e && e->ownerInGraph && container && !jsOwns(container, containerKind, (const Owned*)key)) return false;
    return true;
}
static void jsMarkWritten(JsWriter* w, const void* key) { jsSeenGet(w->J, &w->map, key)->written = 1; }

static void jsWriteNumber(JsWriter* w, Value v, uint32_t fieldUnit) {
    bool plain = v.unit == 0 || unitIsUnitless(v.unit) || (fieldUnit != 0 && unitEq(v.unit, fieldUnit));
    if (!plain) jsAscii(w->J, &w->out, "{\"$value\":");
    if (v.kind == K_Int) jsNumber(w, v.i);
    else {
        double d = (double)v.f;
        if (isnan(d)) jsAscii(w->J, &w->out, "\"NaN\"");
        else if (isinf(d)) jsAscii(w->J, &w->out, d > 0 ? "\"Infinity\"" : "\"-Infinity\"");
        else jsFloat(w->J, &w->out, d);
    }
    if (!plain) {
        jsAscii(w->J, &w->out, ",\"$unit\":");
        jsStringUtf8(w->J, &w->out, g_ud[v.unit].name);
        jsPush16(w->J, &w->out, '}');
    }
}

static void jsWriteValue(JsWriter* w, Value v, const char* type, const void* container, uint8_t containerKind, bool isRoot, uint32_t unit);

static void jsWriteItems(JsWriter* w, const Value* items, int64_t count, const char* elementType, const void* container, uint8_t containerKind) {
    int64_t i;
    jsPush16(w->J, &w->out, '[');
    w->depth++;
    for (i = 0; i < count && !w->J->failed; i++) {
        Value item = items[i];
        if (i > 0) jsPush16(w->J, &w->out, ',');
        jsNewLine(w);
        if (item.kind == K_Lambda || isPtr(item)) { jsAscii(w->J, &w->out, "null"); continue; }
        jsWriteValue(w, item, elementType, container, containerKind, false, 0);
    }
    w->depth--;
    if (count > 0) jsNewLine(w);
    jsPush16(w->J, &w->out, ']');
}

static void jsWriteArray(JsWriter* w, Arr* a, const char* elementType, const void* container, uint8_t containerKind) {
    int id = jsIdOf(w, a);
    if (id) {
        if (!jsCanDefine(w, a, container, containerKind)) { jsRef(w, id); return; }
        jsMarkWritten(w, a);
        jsAscii(w->J, &w->out, "{\"$id\":");
        jsNumber(w, id);
        jsAscii(w->J, &w->out, w->indent ? ", \"$values\": " : ",\"$values\":");
        jsWriteItems(w, arrItems(a), a->length, elementType, a, K_Array);
        jsPush16(w->J, &w->out, '}');
        return;
    }
    jsWriteItems(w, arrItems(a), a->length, elementType, a, K_Array);
}

static const char* jsTypeName(JsWriter* w, Obj* o, const JsonClassInfo* c) {
    JsStrs args = jsTypeArgs(w->J, o, c);
    const char* joined = "";
    size_t i;
    bool known = false;
    for (i = 0; i < args.n; i++) {   /* (`any`: an argument that is not known; none is: the class alone) */
        const char* one = args.p[i][0] ? args.p[i] : "any";
        if (!jsEq(one, "any")) known = true;
        joined = i ? jsCat3(w->J, joined, ",", one) : one;
    }
    if (!known) return c->plain;
    return jsCat5(w->J, c->plain, "<", jsShown(w->J, joined), ">", "");
}

static void jsWriteObject(JsWriter* w, Obj* o, const char* type, const void* container, uint8_t containerKind, bool isRoot) {
    JsCtx* J = w->J;
    const JsonClassInfo* c = jsonClassAt(o->cls);
    const JsonSpecial* sp = jsonSpecial();
    JsStrs typeArgs = {NULL, 0, 0};
    bool shared, withType, first = true;
    int id;
    if (!c) { jsAscii(J, &w->out, "null"); return; }
    if ((c->flags & JSON_FLAG_ACTOR) || (o->h.flags & 8)) { jsFail(J, jsCat3(J, "An actor ('", c->name, "') cannot be written to JSON."), "JsonException"); return; }
    if (c->flags & JSON_FLAG_EXCLUDED) { jsFail(J, jsCat3(J, "The class '", c->name, "' cannot be written to JSON: " JSON_NOT_SERIALIZABLE), "ArgumentException"); return; }
    id = jsIdOf(w, o);
    shared = id != 0;
    if (shared && !(isRoot || jsCanDefine(w, o, container, containerKind))) { jsRef(w, id); return; }
    if (shared) jsMarkWritten(w, o);
    jsSplitGeneric(J, type, &typeArgs);
    withType = w->typeNames && (isRoot || type[0] == 0 || !jsEq(jsPlain(J, type), c->plain) || (typeArgs.n == 0 && objTArgs(o) && c->ntparams > 0));
    if (c->flags & JSON_FLAG_OBJECT) withType = false;

    if (c->flags & JSON_FLAG_LIST) {
        Value items = objFields(o)[sp->listItems], countV = jsFieldGet(o, (uint32_t)sp->listCount, sp->listCountHalf);
        int64_t count = countV.kind == K_Int ? countV.i : 0;
        JsStrs own = jsTypeArgs(J, o, c);
        const char* elementType = own.n == 1 ? own.p[0] : jsElementType(J, type);
        Arr* a = items.kind == K_Array && leafAlive(items) ? arrOf(items) : NULL;
        bool firstL = true;
        if (!a) count = 0;
        else if (count > (int64_t)a->length) count = a->length;
        if (!shared && !withType) { jsWriteItems(w, a ? arrItems(a) : NULL, count, elementType, o, K_Class); return; }
        jsPush16(J, &w->out, '{');
        w->depth++;
        if (withType) { jsKey(w, "$type", &firstL); jsStringUtf8(J, &w->out, jsTypeName(w, o, c)); }
        if (shared) { jsKey(w, "$id", &firstL); jsNumber(w, id); }
        jsKey(w, "$values", &firstL);
        jsWriteItems(w, a ? arrItems(a) : NULL, count, elementType, o, K_Class);
        w->depth--;
        jsNewLine(w);
        jsPush16(J, &w->out, '}');
        return;
    }

    jsPush16(J, &w->out, '{');
    w->depth++;
    if (withType) { jsKey(w, "$type", &first); jsStringUtf8(J, &w->out, jsTypeName(w, o, c)); }
    if (shared) { jsKey(w, "$id", &first); jsNumber(w, id); }
    if (c->flags & JSON_FLAG_OBJECT) {
        Value keys = objFields(o)[sp->objKeys], values = objFields(o)[sp->objValues], countV = jsFieldGet(o, (uint32_t)sp->objCount, sp->objCountHalf);
        int64_t n = countV.kind == K_Int ? countV.i : 0, i;
        if (keys.kind == K_Array && values.kind == K_Array && leafAlive(keys) && leafAlive(values)) {
            Arr* ka = arrOf(keys);
            Arr* va = arrOf(values);
            for (i = 0; i < n && i < (int64_t)ka->length && i < (int64_t)va->length && !J->failed; i++) {
                Value k = arrItems(ka)[i];
                if (k.kind == K_String) { const Str* s = strOf(k); jsKey16(w, s->data, s->length, &first); }
                else jsKey(w, "", &first);
                jsWriteValue(w, arrItems(va)[i], "", o, K_Class, false, 0);
            }
        }
    } else if (jsIsDictionary(c)) {
        JsEntries en = jsEntriesOf(o, c);
        JsStrs own = jsTypeArgs(J, o, c);
        const char* keyType;
        const char* valueType;
        bool plain = jsPlainKeys(&en), firstE = true;
        int64_t i;
        if (own.n != 2) { own.n = 0; jsSplitGeneric(J, type, &own); }
        keyType = own.n == 2 ? own.p[0] : ""; valueType = own.n == 2 ? own.p[1] : "";
        if (!plain) { jsKey(w, "$entries", &first); jsPush16(J, &w->out, '['); w->depth++; }
        for (i = 0; i < en.n && !J->failed; i++) {
            Value item;
            if (!jsLiveEntry(&en, i)) continue;
            if (plain) { const Str* s = strOf(en.keys[i]); jsKey16(w, s->data, s->length, &first); }
            else {
                if (!firstE) jsPush16(J, &w->out, ',');
                firstE = false;
                jsNewLine(w);
                jsPush16(J, &w->out, '[');
                jsWriteValue(w, en.keys[i], keyType, o, K_Class, false, 0);
                jsAscii(J, &w->out, w->indent ? ", " : ",");
            }
            item = en.vals[i];
            if (item.kind == K_Lambda || isPtr(item)) jsAscii(J, &w->out, "null");
            else jsWriteValue(w, item, valueType, o, K_Class, false, 0);
            if (!plain) jsPush16(J, &w->out, ']');
        }
        if (!plain) { w->depth--; if (!firstE) jsNewLine(w); jsPush16(J, &w->out, ']'); }
    } else {
        uint32_t i;
        for (i = 0; i < c->njson && !J->failed; i++) {
            const JsonFieldInfo* f = &c->fields[i];
            Value value = f->raw ? rawGet(o, f->raw, f->rawOff, f->unit) : jsFieldGet(o, f->slot, f->half);
            if (value.kind == K_Lambda || isPtr(value)) continue;
            jsKey(w, f->name, &first);
            jsWriteValue(w, value, jsSubstitute(J, f->type, o, c), o, K_Class, false, f->unit);
        }
    }
    w->depth--;
    if (!first) jsNewLine(w);
    jsPush16(J, &w->out, '}');
}

static void jsWriteValue(JsWriter* w, Value v, const char* type, const void* container, uint8_t containerKind, bool isRoot, uint32_t unit) {
    JsCtx* J = w->J;
    if (J->failed) return;
    if (type[0] == '!') type++;
    switch (v.kind) {
        case K_Undefined: jsAscii(J, &w->out, "null"); return;
        case K_Bool: jsAscii(J, &w->out, v.i ? "true" : "false"); return;
        case K_Int: case K_Float: jsWriteNumber(w, v, unit); return;
        case K_Word: { char t[24]; jsAscii(J, &w->out, (snprintf(t, sizeof t, "%llu", (unsigned long long)v.w), t)); return; }   /* (a number, unsigned) */
        case K_String: { const Str* s = strOf(v); jsString(J, &w->out, s->data, s->length); return; }
        case K_Char: {
            fire_char16 c = (fire_char16)v.i;
            if (jsEq(type, "char")) jsString(J, &w->out, &c, 1);
            else { jsAscii(J, &w->out, "{\"$char\":"); jsString(J, &w->out, &c, 1); jsPush16(J, &w->out, '}'); }
            return;
        }
        case K_Buffer: {
            Buf* b;
            int id;
            JsSeen* e;
            const char* b64;
            if (!leafAlive(v)) { jsFail(J, JSON_DESTROYED, "DestroyedException"); return; }
            b = bufOf(v);
            if (!bufIsBytes(b)) {
                /* a buffer of machine words (SPEC 8.10): an array of numbers (unsigned) */
                FireLen k;
                char t[24];
                jsPush16(J, &w->out, '[');
                for (k = 0; k < b->length; k++) {
                    if (k) jsPush16(J, &w->out, ',');
                    snprintf(t, sizeof t, "%llu", (unsigned long long)bufWordGet(b, k));
                    jsAscii(J, &w->out, t);
                }
                jsPush16(J, &w->out, ']');
                return;
            }
            id = jsIdOf(w, b);
            e = jsSeenFind(&w->map, b);
            if (id && e && e->written) { jsRef(w, id); return; }
            if (id) jsMarkWritten(w, b);
            b64 = jsBase64(J, bufBytes(b), b->length);
            if ((jsEq(type, "byte[]") || jsEq(type, "buffer")) && !id) { jsStringUtf8(J, &w->out, b64); return; }
            jsPush16(J, &w->out, '{');
            if (id) { jsAscii(J, &w->out, "\"$id\":"); jsNumber(w, id); jsPush16(J, &w->out, ','); }
            jsAscii(J, &w->out, "\"$buffer\":");
            jsStringUtf8(J, &w->out, b64);
            jsPush16(J, &w->out, '}');
            return;
        }
        case K_Array:
            if (!leafAlive(v)) { jsFail(J, JSON_DESTROYED, "DestroyedException"); return; }
            jsWriteArray(w, arrOf(v), jsElementType(J, type), container, containerKind);
            return;
        case K_Class:
            if (!leafAlive(v)) { jsFail(J, JSON_DESTROYED, "DestroyedException"); return; }
            jsWriteObject(w, objAt(v), type, container, containerKind, isRoot);
            return;
        default:
            jsAscii(J, &w->out, "null");   /* a lambda or pointer in an array (a field of that kind is left out) */
            return;
    }
}

/* ---- parsing (the VM runs it too, native/vm/vm_json.c) ---- */
enum { JN_NULL, JN_BOOL, JN_NUMBER, JN_STRING, JN_ARRAY, JN_OBJECT };
typedef struct JsNode JsNode;
typedef struct JsMember { const fire_char16* key; size_t klen; JsNode* node; } JsMember;
struct JsNode {
    uint8_t kind;
    bool b, isInt;
    const char* num;
    const fire_char16* str;
    size_t slen;
    JsNode** items;
    size_t nitems, capItems;
    JsMember* members;
    size_t nmembers, capMembers;
};
static JsNode* jsNodeGet(JsNode* node, const char* key) {
    size_t i;
    for (i = 0; i < node->nmembers; i++) if (js16IsAscii(node->members[i].key, node->members[i].klen, key)) return node->members[i].node;
    return NULL;
}

typedef struct JsParser { JsCtx* J; const fire_char16* text; size_t n, pos; } JsParser;

static JsNode* jsMake(JsParser* ps, uint8_t kind) {
    JsNode* node = (JsNode*)jsAlloc(ps->J, sizeof(JsNode));
    memset(node, 0, sizeof *node);
    node->kind = kind;
    return node;
}
static JsNode* jsParseFail(JsParser* ps, size_t at, const char* what) {
    int line = 1, column = 1;
    size_t i;
    char where[64];
    for (i = 0; i < at && i < ps->n; i++) { if (ps->text[i] == '\n') { line++; column = 1; } else column++; }
    snprintf(where, sizeof where, " (line %d, column %d).", line, column);
    jsFail(ps->J, jsCat(ps->J, what, where), "JsonException");
    return NULL;
}
static void jsSkipSpace(JsParser* ps) { while (ps->pos < ps->n && (ps->text[ps->pos] == ' ' || ps->text[ps->pos] == '\t' || ps->text[ps->pos] == '\n' || ps->text[ps->pos] == '\r')) ps->pos++; }
static bool jsMatches(JsParser* ps, const char* word) {
    size_t len = strlen(word), i;
    if (ps->pos + len > ps->n) return false;
    for (i = 0; i < len; i++) if (ps->text[ps->pos + i] != (fire_char16)word[i]) return false;
    return true;
}
static bool jsDigit(fire_char16 c) { return c >= '0' && c <= '9'; }

static bool jsParseString(JsParser* ps, JsU16* out) {
    size_t start = ps->pos;
    ps->pos++;   /* '"' */
    for (;;) {
        fire_char16 c, e;
        if (ps->pos >= ps->n) { jsParseFail(ps, start, "Unterminated string"); return false; }
        c = ps->text[ps->pos++];
        if (c == '"') return true;
        if (c != '\\') { jsPush16(ps->J, out, c); continue; }
        if (ps->pos >= ps->n) { jsParseFail(ps, start, "Unterminated string"); return false; }
        e = ps->text[ps->pos++];
        switch (e) {
            case '"': jsPush16(ps->J, out, '"'); break;
            case '\\': jsPush16(ps->J, out, '\\'); break;
            case '/': jsPush16(ps->J, out, '/'); break;
            case 'n': jsPush16(ps->J, out, '\n'); break;
            case 'r': jsPush16(ps->J, out, '\r'); break;
            case 't': jsPush16(ps->J, out, '\t'); break;
            case 'b': jsPush16(ps->J, out, '\b'); break;
            case 'f': jsPush16(ps->J, out, '\f'); break;
            case 'u': {
                uint32_t code = 0;
                bool ok = ps->pos + 4 <= ps->n;
                size_t i;
                for (i = 0; ok && i < 4; i++) {
                    fire_char16 h = ps->text[ps->pos + i];
                    int v = h >= '0' && h <= '9' ? h - '0' : h >= 'a' && h <= 'f' ? h - 'a' + 10 : h >= 'A' && h <= 'F' ? h - 'A' + 10 : -1;
                    if (v < 0) ok = false; else code = code * 16 + (uint32_t)v;
                }
                if (!ok) { jsParseFail(ps, ps->pos, "Invalid \\u escape"); return false; }
                jsPush16(ps->J, out, (fire_char16)code);
                ps->pos += 4;
                break;
            }
            default:
                jsParseFail(ps, ps->pos - 1, jsCat3(ps->J, "Invalid escape '\\", jsUtf8Char(ps->J, e), "'"));
                return false;
        }
    }
}

static JsNode* jsParseValue(JsParser* ps, int depth) {
    fire_char16 c;
    if (depth > 512) return jsParseFail(ps, ps->pos, "JSON nested too deeply");
    jsSkipSpace(ps);
    if (ps->pos >= ps->n) return jsParseFail(ps, ps->pos, "Unexpected end of the JSON text");
    c = ps->text[ps->pos];
    if (c == '{') {
        JsNode* obj;
        ps->pos++;
        obj = jsMake(ps, JN_OBJECT);
        jsSkipSpace(ps);
        if (ps->pos < ps->n && ps->text[ps->pos] == '}') { ps->pos++; return obj; }
        for (;;) {
            JsU16 key = {NULL, 0, 0};
            JsNode* item;
            jsSkipSpace(ps);
            if (ps->pos >= ps->n || ps->text[ps->pos] != '"') return jsParseFail(ps, ps->pos, "Expected a name in quotes");
            if (!jsParseString(ps, &key)) return NULL;
            jsSkipSpace(ps);
            if (ps->pos >= ps->n || ps->text[ps->pos] != ':') return jsParseFail(ps, ps->pos, "Expected ':' after a name");
            ps->pos++;
            item = jsParseValue(ps, depth + 1);
            if (!item) return NULL;
            jsGrow(ps->J, (void**)&obj->members, obj->nmembers, &obj->capMembers, sizeof(JsMember));
            obj->members[obj->nmembers].key = key.p;
            obj->members[obj->nmembers].klen = key.n;
            obj->members[obj->nmembers].node = item;
            obj->nmembers++;
            jsSkipSpace(ps);
            if (ps->pos < ps->n && ps->text[ps->pos] == ',') { ps->pos++; continue; }
            if (ps->pos < ps->n && ps->text[ps->pos] == '}') { ps->pos++; return obj; }
            return jsParseFail(ps, ps->pos, "Expected ',' or '}' in an object");
        }
    }
    if (c == '[') {
        JsNode* array;
        ps->pos++;
        array = jsMake(ps, JN_ARRAY);
        jsSkipSpace(ps);
        if (ps->pos < ps->n && ps->text[ps->pos] == ']') { ps->pos++; return array; }
        for (;;) {
            JsNode* item = jsParseValue(ps, depth + 1);
            if (!item) return NULL;
            jsGrow(ps->J, (void**)&array->items, array->nitems, &array->capItems, sizeof(JsNode*));
            array->items[array->nitems++] = item;
            jsSkipSpace(ps);
            if (ps->pos < ps->n && ps->text[ps->pos] == ',') { ps->pos++; continue; }
            if (ps->pos < ps->n && ps->text[ps->pos] == ']') { ps->pos++; return array; }
            return jsParseFail(ps, ps->pos, "Expected ',' or ']' in an array");
        }
    }
    if (c == '"') {
        JsNode* s = jsMake(ps, JN_STRING);
        JsU16 text = {NULL, 0, 0};
        if (!jsParseString(ps, &text)) return NULL;
        s->str = text.p;
        s->slen = text.n;
        return s;
    }
    if (c == 't' && jsMatches(ps, "true")) { JsNode* b; ps->pos += 4; b = jsMake(ps, JN_BOOL); b->b = true; return b; }
    if (c == 'f' && jsMatches(ps, "false")) { ps->pos += 5; return jsMake(ps, JN_BOOL); }
    if (c == 'n' && jsMatches(ps, "null")) { ps->pos += 4; return jsMake(ps, JN_NULL); }
    if (c == '-' || jsDigit(c)) {
        size_t start = ps->pos, i;
        bool isInt = true;
        char* number;
        JsNode* node;
        if (ps->text[ps->pos] == '-') ps->pos++;
        while (ps->pos < ps->n && jsDigit(ps->text[ps->pos])) ps->pos++;
        if (ps->pos < ps->n && ps->text[ps->pos] == '.') { isInt = false; ps->pos++; while (ps->pos < ps->n && jsDigit(ps->text[ps->pos])) ps->pos++; }
        if (ps->pos < ps->n && (ps->text[ps->pos] == 'e' || ps->text[ps->pos] == 'E')) {
            isInt = false;
            ps->pos++;
            if (ps->pos < ps->n && (ps->text[ps->pos] == '+' || ps->text[ps->pos] == '-')) ps->pos++;
            while (ps->pos < ps->n && jsDigit(ps->text[ps->pos])) ps->pos++;
        }
        number = (char*)jsAlloc(ps->J, ps->pos - start + 1);
        for (i = start; i < ps->pos; i++) number[i - start] = (char)ps->text[i];
        number[ps->pos - start] = 0;
        if (jsEq(number, "-") || number[0] == 0) return jsParseFail(ps, start, "Invalid number");
        node = jsMake(ps, JN_NUMBER);
        node->num = number;
        node->isInt = isInt;
        return node;
    }
    return jsParseFail(ps, ps->pos, jsCat3(ps->J, "Unexpected character '", jsUtf8Char(ps->J, c), "'"));
}

static JsNode* jsParse(JsParser* ps) {
    JsNode* node = jsParseValue(ps, 0);
    if (!node) return NULL;
    jsSkipSpace(ps);
    if (ps->pos < ps->n) return jsParseFail(ps, ps->pos, "Unexpected text after the JSON value");
    return node;
}

/* ---- reading: the parsed tree into fire values ---- */
typedef struct JsFixup { Value container; FireLen slot; int64_t id; } JsFixup;
typedef struct JsSlot { Value container; FireLen index; bool has; } JsSlot;
typedef struct JsIdEntry { int64_t id; Value value; bool used; } JsIdEntry;
typedef struct JsReader {
    JsCtx* J;
    OwnList* scope;   /* the temporaries (strings) and the owner of the root */
    bool plain;
    JsIdEntry* byId;
    size_t nids, capIds;
    JsFixup* fixups;
    size_t nfixups, capFixups;
    Value* hooks;
    size_t nhooks, capHooks;
    Value* fills;     /* the dictionaries that were read: each one, its keys and its values (two arrays) - Json fills them (Dictionary.__JsonFill), inner ones first */
    size_t nfills, capFills;
} JsReader;

static size_t jsHashId(int64_t id) { uint64_t x = (uint64_t)id; x ^= x >> 33; x *= 0xff51afd7ed558ccdULL; x ^= x >> 33; return (size_t)x; }
static JsIdEntry* jsIdFind(JsReader* r, int64_t id) {
    size_t i;
    if (!r->capIds) return NULL;
    for (i = jsHashId(id) & (r->capIds - 1); r->byId[i].used; i = (i + 1) & (r->capIds - 1))
        if (r->byId[i].id == id) return &r->byId[i];
    return NULL;
}
static void jsIdSet(JsReader* r, int64_t id, Value v) {
    JsIdEntry* e = jsIdFind(r, id);
    size_t i;
    if (e) { e->value = v; return; }
    if ((r->nids + 1) * 2 > r->capIds) {
        size_t cap = r->capIds ? r->capIds * 2 : 32, k;
        JsIdEntry* old = r->byId;
        size_t oldCap = r->capIds;
        r->byId = (JsIdEntry*)jsAlloc(r->J, cap * sizeof(JsIdEntry));
        memset(r->byId, 0, cap * sizeof(JsIdEntry));
        r->capIds = cap;
        for (k = 0; k < oldCap; k++)
            if (old[k].used) {
                for (i = jsHashId(old[k].id) & (cap - 1); r->byId[i].used; i = (i + 1) & (cap - 1)) { }
                r->byId[i] = old[k];
            }
    }
    for (i = jsHashId(id) & (r->capIds - 1); r->byId[i].used; i = (i + 1) & (r->capIds - 1)) { }
    r->byId[i].used = true;
    r->byId[i].id = id;
    r->byId[i].value = v;
    r->nids++;
}

static Value jsReadFail(JsReader* r, const char* text) { jsFail(r->J, text, "JsonException"); return Undef(); }

/* The list that owns what is made inside a container: an object's own list, an array's parts. */
static OwnList* jsOwnerIn(Value container) {
    Arr* a;
    if (container.kind == K_Class) return objOwned(objAt(container));
    a = arrOf(container);
    if (!a->parts) a->parts = newPartsList(&a->h);
    return a->parts;
}
static void jsStore(Value container, FireLen slot, Value v) {
    Value* target = container.kind == K_Class ? &objFields(objAt(container))[slot] : &arrItems(arrOf(container))[slot];
    release(*target);
    *target = v;
    retain(v);
}
/* A field of an object by its place: a narrow one (two share the slot: `half` 0 or 1 - only a number of its kind or undefined is there, the reader checked it) or a
 * whole slot (`half` -1). */
/* (a packed field: not inlined into the reader - GCC then takes the bytes behind the object's head for a write past it, -Wstringop-overflow) */
static FIRE_COLD void jsRawStore(Obj* o, uint8_t raw, uint16_t off, Value v) { rawSet(o, raw, off, v); }
static void jsFieldStore(Value obj, uint32_t slot, int half, Value v) { if (half == -2) rawSet(objAt(obj), FIRE_RAW_INT, (uint16_t)slot, v); else if (half >= 0) nvSet(&objFields(objAt(obj))[slot], half, v); else jsStore(obj, slot, v); }

static const char* jsDescribe(JsCtx* J, const char* type) {
    if (type[0] == 0) return "a value";
    if (jsEndsWith(type, "[]")) return "an array";
    return jsCat3(J, "'", jsShown(J, type), "'");
}
static Value jsMismatch(JsReader* r, const char* path, const char* type, const char* found) {
    return jsReadFail(r, jsCat(r->J, jsCat5(r->J, path, ": expected ", jsDescribe(r->J, type), ", found ", found), "."));
}

static bool jsParseLong(const char* text, int64_t* out) {
    char* end = NULL;
    long long v;
    if (!text[0]) return false;
    errno = 0;
    v = strtoll(text, &end, 10);
    if (errno != 0 || !end || *end) return false;
    *out = v;
    return true;
}

static Value jsBuild(JsReader* r, JsNode* node, const char* type, OwnList* owner, const char* path, uint32_t unit, JsSlot slot);

/* (a slot of an enum: its number in the table of the program, 1-based; 0 when `type` names none) */
static uint16_t jsEnumIndex(const char* type) {
    uint32_t i;
    for (i = g_enumCount; i > 0; i--) if (strcmp(g_enums[i - 1].name, type) == 0) return (uint16_t)i;
    return 0;
}
/* (the value of a member's name - `a, b` for a flag enum; false when it is none) */
static bool jsEnumParse(const FireEnum* e, const fire_char16* s, size_t n, int64_t* out) {
    size_t at = 0;
    int64_t result = 0;
    while (at <= n) {
        size_t end = at, from, to;
        uint32_t m;
        bool found = false;
        while (end < n && !(e->flags && s[end] == ',')) end++;
        from = at; to = end;
        while (from < to && s[from] == ' ') from++;
        while (to > from && s[to - 1] == ' ') to--;
        for (m = 0; m < e->count && !found; m++) {
            const char* name = e->members[m].name;
            size_t k = 0;
            while (from + k < to && name[k] && (fire_char16)(unsigned char)name[k] == s[from + k]) k++;
            if (from + k == to && !name[k]) { result |= e->members[m].value; found = true; }
        }
        if (!found) return false;
        at = end + 1;
        if (end >= n) break;
    }
    *out = result;
    return true;
}

/* What a type text demands of the unit of its numbers ("int", "float:cm", "int:any", "int:any m"), as the declaration does (SPEC 4.3): JU_NONE no unit, JU_ONE the unit
 * *want, JU_DIM one of its dimension, JU_ANY every one - also a unit the program does not know; `unit`: that of a field of an older program, whose text names none.
 * *head: how much of the text is the number. JU_ANY and *head 0: the text is no number type ("", "any", a class). */
enum { JU_ANY, JU_NONE, JU_ONE, JU_DIM };
static int jsUnitDemand(const char* type, uint32_t unit, uint32_t* want, size_t* head) {
    TNum num;
    *want = unit; *head = 0;
    if (!targNumParse(type, strlen(type), &num)) return jsEq(type, "word") ? JU_NONE : JU_ANY;
    *head = num.head;
    if (num.demand == NULL) return unit ? JU_ONE : JU_NONE;
    if (jsEq(num.demand, "any")) return JU_ANY;
    if (strncmp(num.demand, "any ", 4) == 0) return jsUnitNamed(num.demand + 4, want) ? JU_DIM : JU_ANY;
    if (unit || jsUnitNamed(num.demand, want)) return unitIsUnitless(*want) ? JU_NONE : JU_ONE;
    return JU_ANY;
}
#define JS_NO_UNIT 0xFFFFFFFFu
/* The kind and the width of a number type of a slot ("byte", "int[16]", "float32"): false for any other type; bits 0: the plain `int` or `float`. */
static bool jsNumType(const char* type, TNum* num) {
    size_t n = strlen(type), k;
    if (targNumParse(type, n, num)) return true;
    memset(num, 0, sizeof *num);
    num->head = n;
    if (jsEq(type, "long")) { num->bits = 64; return true; }
    if (jsEq(type, "short")) { num->bits = 16; return true; }
    if (jsEq(type, "double")) { num->isFloat = true; return true; }
    if (type[0] == 'u') { num->isUnsigned = true; type++; }
    k = strncmp(type, "int", 3) == 0 ? 3 : !num->isUnsigned && strncmp(type, "float", 5) == 0 ? 5 : 0;
    if (!k || type[k] < '1' || type[k] > '9') return false;
    num->isFloat = k == 5;
    num->bits = atoi(type + k);
    return true;
}
static Value jsReadPlain(JsReader* r, const char* text, bool isInt, const char* type, uint32_t unit, const char* path);
/* A number for the type `type`; `unit`: the unit of the field, `given`: the one written in the text (`$unit`; JS_NO_UNIT: none). It is checked as an assignment to
 * the field is: converted into the unit of the type, an error where it is no unit of it - a number without one in the text has that of the type. An int must fit
 * the width of its slot (`byte b`, `List<int[16]>`, an `int` of 32 bits), a float is rounded to it. */
static Value jsReadNumber(JsReader* r, const char* text, bool isInt, const char* type, uint32_t unit, uint32_t given, const char* path) {
    size_t head;
    uint32_t want;
    int demand = jsUnitDemand(type, unit, &want, &head);
    const char* plain = head ? jsDup(r->J, type, head) : type;
    TNum num;
    Value v = jsReadPlain(r, text, isInt, plain, given != JS_NO_UNIT ? given : demand == JU_ONE ? want : unit, path);
    if (r->J->failed) return v;
    if (!(given == JS_NO_UNIT || demand == JU_ANY || (demand == JU_NONE ? unitIsUnitless(given) : unitEq(given, want)))) {
        if (demand == JU_NONE ? !(head && g_ud[given].ulconv >= 0) : !unitCompatible(given, want))   /* (dB becomes the plain number it stands for) */
            return jsMismatch(r, path, type, jsCat5(r->J, "'", v.kind == K_Float ? "float" : "int", ":", g_ud[given].name, "'"));
        v = adaptUnit(v, demand == JU_NONE ? 0 : want, demand == JU_DIM, v.kind == K_Float, Undef());
    }
    if (jsNumType(plain, &num)) {
        if (num.isFloat) { if (v.kind == K_Float && num.bits > 0 && num.bits < 64) v = fire_FloatU((Real)roundFloatToWidth((double)v.f, num.bits), v.unit); }
        else if (v.kind == K_Int) {
            if (num.bits ? !fire_intFitsWidth(v.i, num.bits, num.isUnsigned) : FIRE_INT_CUT(v.i) != v.i)
                return jsMismatch(r, path, type, given == JS_NO_UNIT || unitIsUnitless(given) ? text : jsCat(r->J, text, g_ud[given].name));
            if (!num.bits) v = fire_IntU(v.i, v.unit);
        }
    }
    return v;
}
/* ... the number itself, in the unit `unit` */
static Value jsReadPlain(JsReader* r, const char* text, bool isInt, const char* type, uint32_t unit, const char* path) {
    int64_t i;
    TNum num;
    if (jsNumType(type, &num)) {
        double d = strtod(text, NULL);
        if (num.isFloat) return fire_FloatU((Real)d, unit);
        if (isInt && jsParseLong(text, &i)) return IntNativeU(i, unit);
        if (d == floor(d) && fabs(d) < 9.2e18) return IntNativeU((int64_t)d, unit);
        if (d == floor(d)) return jsMismatch(r, path, type, text);   /* (it fits no int) */
        return jsReadFail(r, jsCat3(r->J, path, ": expected a whole number, found ", jsCat(r->J, text, ".")));
    }
    if (jsEq(type, "word")) {
        /* a machine word (SPEC 8.10): a whole number up to 2^64-1 (a negative one in two's complement), cut to the width */
        char* end = NULL;
        unsigned long long u;
        if (isInt && text[0] != '-') { errno = 0; u = strtoull(text, &end, 10); if (errno == 0 && end && !*end) return WordV((uint64_t)u); }
        if (isInt && jsParseLong(text, &i)) return WordV((uint64_t)i);
        return jsReadFail(r, jsCat3(r->J, path, ": expected a whole number, found ", jsCat(r->J, text, ".")));
    }
    if (type[0] == 0 || jsEq(type, "any")) {
        if (isInt && jsParseLong(text, &i) && FIRE_INT_CUT(i) == i) return fire_IntU(i, unit);
        return fire_FloatU((Real)strtod(text, NULL), unit);
    }
    {   /* (a slot of an enum: its number - what Serialize writes) */
        uint16_t e = jsEnumIndex(type);
        if (e && isInt && jsParseLong(text, &i)) return EnumV(i, e);
    }
    return jsMismatch(r, path, type, text);
}

static Value jsNewString(JsReader* r, const fire_char16* s, size_t n) { return newStrFrom(s, (FireLen)n, r->scope); }

static Value jsFromString(JsReader* r, const fire_char16* s, size_t n, const char* type, OwnList* owner, const char* path, uint32_t unit) {
    if (type[0] == 0 || jsEq(type, "any") || jsEq(type, "string")) return jsNewString(r, s, n);
    if (jsEq(type, "char")) {
        if (n == 1) return Char(s[0]);
        return jsReadFail(r, jsCat5(r->J, path, ": expected one character, found \"", jsUtf8(r->J, s, n), "\".", ""));
    }
    if (jsEq(type, "float") || strncmp(type, "float:", 6) == 0 || jsEq(type, "double") || jsEq(type, "float32") || jsEq(type, "float64")) {
        uint32_t want;
        size_t head;
        if (jsUnitDemand(type, unit, &want, &head) == JU_ONE) unit = want;
        if (js16IsAscii(s, n, "NaN")) return fire_FloatU((Real)NAN, unit);
        if (js16IsAscii(s, n, "Infinity")) return fire_FloatU((Real)INFINITY, unit);
        if (js16IsAscii(s, n, "-Infinity")) return fire_FloatU((Real)-INFINITY, unit);
    }
    if (jsEq(type, "byte[]") || jsEq(type, "buffer")) {
        JsBytes bytes = {NULL, 0, 0};
        Buf* b;
        if (!jsFromBase64(r->J, s, n, &bytes)) return jsReadFail(r, jsCat(r->J, path, ": expected base64 bytes."));
        b = allocBuf((FireLen)bytes.n, owner);
        bufSetLittle(b, true);
        if (bytes.n) memcpy(bufBytes(b), bytes.p, bytes.n);
        return BufV(b);
    }
    {   /* (a slot of an enum: the name of a member) */
        uint16_t e = jsEnumIndex(type);
        int64_t v;
        if (e) {
            if (jsEnumParse(&g_enums[e - 1], s, n, &v)) return EnumV(v, e);
            return jsReadFail(r, jsCat5(r->J, path, ": '", jsUtf8(r->J, s, n), "' is no member of '", jsCat(r->J, type, "'.")));
        }
    }
    return jsMismatch(r, path, type, "a string");
}

static const char* jsIndexPath(JsCtx* J, const char* path, size_t i) {
    char index[32];
    snprintf(index, sizeof index, "[%llu]", (unsigned long long)i);
    return jsCat(J, path, index);
}

/* The type argument of a text: one the program names, or - `List<Dog>` of a field `List<List<T>>` of a `Rows<Dog>` - made of its parts (native; the VM knows every
 * text). NULL: not known. */
static const TArg* jsTArgOf(JsCtx* J, const char* text) {
    size_t n = strlen(text);
    const TArg* t = n ? jsonTArgFor(text) : NULL;
    if (t || !n || jsEq(text, "any")) return t;
    {   /* ("int:cm": a unit no type argument of the program names) */
        TNum num;
        uint32_t unit;
        if (targNumParse(text, n, &num) && num.demand && jsUnitNamed(num.demand, &unit) && (t = jsonTArgFor(jsDup(J, text, num.head))) != NULL) return fireTArgUnit(t, unit);
    }
    if (text[0] == '!') return fireTArgDefined(jsTArgOf(J, text + 1));
    if (fireIsArrText(text, n)) {
        bool defined = fireIsDefinedArrText(text, n);
        t = fireTArgArray(jsTArgOf(J, jsDup(J, text, fireArrTextElem(text, n))), false);
        if (fireIsFrozenArrText(text, n)) t = fireTArgFrozen(t);
        return t && defined ? fireTArgDefined(t) : t;
    }
    if (text[n - 1] == '>') {
        JsStrs args = {NULL, 0, 0};
        const TArg* items[FIRE_TARGS_MAX];
        const char* tmpl = jsCat(J, jsSplitGeneric(J, text, &args), "<any");
        size_t i;
        if (args.n == 0 || args.n > FIRE_TARGS_MAX) return NULL;
        for (i = 0; i < args.n; i++) { items[i] = jsTArgOf(J, args.p[i]); if (i) tmpl = jsCat(J, tmpl, ",any"); }
        return fireTArgComposeN(jsonTArgFor(jsCat(J, tmpl, ">")), items, (uint32_t)args.n);
    }
    return NULL;
}

/* The TArgs for these type argument texts (null when none is known). */
static TArgs jsTypeArgsFor(JsCtx* J, const char* const* args, size_t n) {
    const TArg** found;
    bool any = false;
    size_t i;
    if (n == 0) return NULL;
    found = (const TArg**)jsAlloc(J, n * sizeof(const TArg*));
    for (i = 0; i < n; i++) { found[i] = jsTArgOf(J, args[i]); any = any || found[i]; }
    return any ? internTArgsN(found, (uint32_t)n) : NULL;
}

static Value jsBuildList(JsReader* r, JsNode* a, const char* type, OwnList* owner, const char* path, bool hasId, int64_t id) {
    const JsonSpecial* sp = jsonSpecial();
    const JsonClassInfo* c;
    Value list, itemsV;
    JsStrs args = {NULL, 0, 0};
    const char* element;
    size_t n, i;
    Arr* items;
    if (sp->listCls < 0) return jsReadFail(r, jsCat(r->J, path, ": the class 'List' is not known."));
    c = jsonClassAt((uint32_t)sp->listCls);
    list = newObjectR((uint32_t)sp->listCls, c->nfields, c->nraw, owner);
    jsSplitGeneric(r->J, type, &args);
    element = args.n == 1 ? args.p[0] : "";
    if (element[0]) objSetTArgs(objAt(list), jsTypeArgsFor(r->J, &element, 1));
    if (hasId) jsIdSet(r, id, list);
    n = a->nitems;
    items = allocArr((FireLen)(n > 8 ? n : 8), objOwned(objAt(list)));
    itemsV = ArrV(items);
    for (i = 0; i < n && !r->J->failed; i++) {
        JsSlot s;
        Value item;
        s.container = itemsV; s.index = (FireLen)i; s.has = true;
        /* (the elements belong to the list itself, as Add gives them - not to its array: Grow deletes the old array, and RemoveAt, Take and TakeAt ask
         * `is from this`, DECISIONS D3) */
        item = jsBuild(r, a->items[i], element, objOwned(objAt(list)), jsIndexPath(r->J, path, i), 0, s);
        jsStore(itemsV, (FireLen)i, item);
    }
    jsStore(list, (uint32_t)sp->listItems, itemsV);
    jsFieldStore(list, (uint32_t)sp->listCount, sp->listCountHalf, fire_IntU((int64_t)n, 0));
    /* (what the field initialiser of List gives - the reader runs no initialisers: Add/Insert ask `owns`) */
    if (sp->listOwns >= 0) jsStore(list, (uint32_t)sp->listOwns, EnumV(0, (uint16_t)sp->ownsEnum));
    return list;
}

/* Is `v` a value of the type argument `t` (its text `type`) - an array without an element type becomes one of it when its elements fit */
#ifndef FIRE_JSON_HOLDS
#define FIRE_JSON_HOLDS(v, t, type) (!(t) || targHolds(v, t))
#endif
static Value jsBuildArray(JsReader* r, JsNode* a, const char* type, OwnList* owner, const char* path, bool hasId, int64_t id) {
    JsCtx* J = r->J;
    if (jsEndsWith(type, "[]") || type[0] == 0 || jsEq(type, "any") || jsEq(type, "class")) {
        const char* element = fireIsDefinedArrText(type, strlen(type)) ? jsCat(J, "!", jsDup(J, type, fireArrTextElem(type, strlen(type))))   /* (`defined int[]`: a null is none of its elements) */
            : jsEndsWith(type, "[]") ? jsDup(J, type, fireArrTextElem(type, strlen(type))) : "";
        Arr* arr;
        Value value;
        size_t i;
        if (jsEq(element, "byte") && !r->plain) {
            /* a byte array written as numbers: a buffer */
            uint8_t* bytes = (uint8_t*)jsAlloc(J, a->nitems);
            Buf* buf;
            Value bv;
            for (i = 0; i < a->nitems; i++) {
                JsNode* item = a->items[i];
                int64_t b;
                if (item->kind != JN_NUMBER || !jsParseLong(item->num, &b) || b < 0 || b > 255) return jsReadFail(r, jsCat(J, jsIndexPath(J, path, i), ": expected a byte."));
                bytes[i] = (uint8_t)b;
            }
            buf = allocBuf((FireLen)a->nitems, owner);
            bufSetLittle(buf, true);
            if (a->nitems) memcpy(bufBytes(buf), bytes, a->nitems);
            bv = BufV(buf);
            if (hasId) jsIdSet(r, id, bv);
            return bv;
        }
        if (jsEq(element, "word") && !r->plain) {
            /* a word array (`word data[]`): a buffer of machine words (SPEC 8.10) */
            Buf* buf = allocBufOf((FireLen)a->nitems, FIRE_WORD_ELEM, owner);
            Value bv = BufV(buf);
            for (i = 0; i < a->nitems; i++) {
                JsNode* item = a->items[i];
                Value wv;
                if (item->kind != JN_NUMBER) return jsReadFail(r, jsCat(J, jsIndexPath(J, path, i), ": expected a whole number."));
                wv = jsReadNumber(r, item->num, true, "word", 0, JS_NO_UNIT, jsIndexPath(J, path, i));
                if (J->failed) return bv;
                bufWordSet(buf, (FireLen)i, wv.w);
            }
            if (hasId) jsIdSet(r, id, bv);
            return bv;
        }
        arr = allocArr((FireLen)a->nitems, owner);
        value = ArrV(arr);
        if (hasId) jsIdSet(r, id, value);
        for (i = 0; i < a->nitems && !J->failed; i++) {
            JsSlot s;
            Value item;
            s.container = value; s.index = (FireLen)i; s.has = true;
            item = jsBuild(r, a->items[i], element, jsOwnerIn(value), jsIndexPath(J, path, i), 0, s);
            jsStore(value, (FireLen)i, item);
        }
        if (fireIsFrozenArrText(type, strlen(type)) && !J->failed) {   /* (an element of a container: nothing later gives it its type, and until then it could be written) */
            const TArg* t = jsTArgOf(J, type);
            if (!FIRE_JSON_HOLDS(value, t, type)) return jsMismatch(r, path, type, "an array of other elements");
        }
        return value;
    }
    if (jsEq(jsPlain(J, type), "List") && !r->plain) return jsBuildList(r, a, type, owner, path, hasId, id);
    return jsMismatch(r, path, type, "an array");
}

static bool jsIdOfNode(JsReader* r, JsNode* node, const char* path, int64_t* id) {
    if (node->kind == JN_NUMBER && jsParseLong(node->num, id)) return true;
    jsReadFail(r, jsCat(r->J, path, ": an id must be a whole number."));
    return false;
}

/* A class name of JSON (`Point`, `Box<int>`) as the program knows it (with the arity when the plain name is taken: `Box`1`). */
static int32_t jsClassFor(JsCtx* J, const char* name, JsStrs* args) {
    const char* plainName = jsSplitGeneric(J, name, args);
    if (args->n > 0) {
        char count[24];
        int32_t generic;
        snprintf(count, sizeof count, "`%llu", (unsigned long long)args->n);
        generic = jsonClassNamed(jsCat(J, plainName, count));
        if (generic >= 0) return generic;
    }
    return jsonClassNamed(plainName);
}
/* The same lookup for the classes that are not serializable and not in the tables (jsonExcludedNamed): the name of the class, or null. */
static const char* jsExcludedFor(JsCtx* J, const char* name) {
    JsStrs args = {NULL, 0, 0};
    const char* plainName = jsSplitGeneric(J, name, &args);
    if (args.n > 0) {
        char count[24];
        const char* generic;
        snprintf(count, sizeof count, "`%llu", (unsigned long long)args.n);
        generic = jsonExcludedNamed(jsCat(J, plainName, count));
        if (generic) return generic;
    }
    return jsonExcludedNamed(plainName);
}
static bool jsSameIgnoreCase(const char* a, const char* b) {
    size_t i, n = strlen(a);
    if (n != strlen(b)) return false;
    for (i = 0; i < n; i++) {
        char x = a[i], y = b[i];
        if (x >= 'A' && x <= 'Z') x = (char)(x - 'A' + 'a');
        if (y >= 'A' && y <= 'Z') y = (char)(y - 'A' + 'a');
        if (x != y) return false;
    }
    return true;
}

/* 0, false, "", the first value of an enum: what a slot of this type starts with; false: a class, an array - nothing */
static bool jsFirstValue(JsCtx* J, const char* type, OwnList* owner, Value* v) {
    static const fire_char16 kNone = 0;
    TNum num;
    uint16_t e;
    (void)J;
    if (targNumParse(type, strlen(type), &num)) {
        uint32_t u = 0, i;
        if (num.demand && strncmp(num.demand, "any", 3))
            for (i = 1; i < g_udCount && !u; i++) if ((g_ud[i].name && !strcmp(g_ud[i].name, num.demand)) || (g_ud[i].display && !strcmp(g_ud[i].display, num.demand))) u = i;
        *v = num.isFloat ? Float((Real)0, u) : num.bits == 64 ? IntW(0, u, 64) : Int(0, u);
    }
    else if (jsEq(type, "bool")) *v = Bool(false);
    else if (jsEq(type, "char")) *v = Char(0);
    else if (jsEq(type, "word")) *v = WordV(0);
    else if (jsEq(type, "string")) *v = newStrFrom(&kNone, 0, owner);
    else if ((e = jsEnumIndex(type)) != 0 && g_enums[e - 1].count > 0) *v = EnumV(g_enums[e - 1].members[0].value, e);
    else return false;
    return true;
}
/* an array of numbers read for a field that declares one (`int a[]`, `int a[] : cm`): typed as the declaration types it, with the unit its messages name */
static void jsTypeNumbers(Value v, const JsonFieldInfo* field) {
    char text[200];
    size_t n = strlen(field->type), head;
    uint32_t want;
    uint8_t flags = (uint8_t)(((field->arr & 0x40) ? TU_DEFINED : 0) | ((field->arr & 0x80) ? TU_FROZEN : 0));
    const char* shown = "(no unit)";
    int demand;
    while (n > 2 && field->type[n - 1] == ']' && field->type[n - 2] == '[') n = fireArrTextElem(field->type, n);   /* ("int[16]:m[]": the number) */
    if (n >= sizeof text) return;
    memcpy(text, field->type, n); text[n] = 0;
    demand = jsUnitDemand(text, field->unit, &want, &head);
    if (demand == JU_ANY && head && !jsEq(text + head, ":any")) return;   /* (a unit that is not known here) */
    if (demand == JU_ANY && head) { flags |= TU_ANY; shown = "any"; }
    else if (demand == JU_ONE) { flags |= TU_UNIT; shown = g_ud[want].display ? g_ud[want].display : g_ud[want].name; }
    else if (demand == JU_DIM) { flags |= TU_UNIT | TU_DIMONLY; shown = text + head + 1; }
    typeArray(v, (uint8_t)(field->arr & 0x3F), field->arr >> 8, (flags & TU_UNIT) ? want : 0, flags, fireImmortalText(shown), 1);
}
/* A Dictionary: the members are its entries, or `"$entries": [[key, value], ...]` where a key is no text. The hashes are the program's (GetHashCode of a key):
 * what is read here waits in two arrays until the program fills the table. */
static Value jsBuildDictionary(JsReader* r, JsNode* o, const char* type, const JsStrs* args, const JsonClassInfo* c, uint32_t cls, OwnList* owner, const char* path, bool hasId, int64_t id) {
    JsCtx* J = r->J;
    JsNode* entries = jsNodeGet(o, "$entries");
    const char* keyType = args->n == 2 ? args->p[0] : "";
    const char* valueType = args->n == 2 ? args->p[1] : "";
    const char* bareKey = keyType[0] == '!' ? keyType + 1 : keyType;
    bool textKeys = bareKey[0] == 0 || jsEq(bareKey, "any") || jsEq(bareKey, "string");
    Value dict, keys, vals;
    OwnList* own;
    size_t n = 0, i;
    for (i = 0; i < o->nmembers; i++) {
        const JsMember* m = &o->members[i];
        if (js16IsAscii(m->key, m->klen, "$type") || js16IsAscii(m->key, m->klen, "$id") || js16IsAscii(m->key, m->klen, "$entries")) continue;
        n++;
    }
    if (n && !textKeys) return jsReadFail(r, jsCat5(J, path, ": a ", jsDescribe(J, type), " has no text keys: its entries are read from \"$entries\": [[key, value], ...].", ""));
    if (entries && entries->kind != JN_ARRAY) return jsReadFail(r, jsCat(J, path, ": '$entries' is no array."));
    dict = newObjectR(cls, c->nfields, c->nraw, owner);
    own = objOwned(objAt(dict));
    if (args->n > 0) objSetTArgs(objAt(dict), jsTypeArgsFor(J, args->p, args->n));
    if (hasId) jsIdSet(r, id, dict);
    if (entries) n += entries->nitems;
    keys = ArrV(allocArr((FireLen)n, r->scope));
    vals = ArrV(allocArr((FireLen)n, r->scope));
    n = 0;
    for (i = 0; i < (entries ? entries->nitems : 0) && !J->failed; i++) {
        JsNode* e = entries->items[i];
        const char* at = jsIndexPath(J, jsCat(J, path, ".$entries"), i);
        JsSlot s;
        s.has = true; s.index = (FireLen)n;
        if (e->kind != JN_ARRAY || e->nitems != 2) return jsReadFail(r, jsCat(J, at, ": expected [key, value]."));
        s.container = keys;
        jsStore(keys, (FireLen)n, jsBuild(r, e->items[0], keyType, own, jsIndexPath(J, at, 0), 0, s));
        s.container = vals;
        jsStore(vals, (FireLen)n, jsBuild(r, e->items[1], valueType, own, jsIndexPath(J, at, 1), 0, s));
        n++;
    }
    for (i = 0; i < o->nmembers && !J->failed; i++) {
        const JsMember* m = &o->members[i];
        JsSlot s;
        if (js16IsAscii(m->key, m->klen, "$type") || js16IsAscii(m->key, m->klen, "$id") || js16IsAscii(m->key, m->klen, "$entries")) continue;
        s.container = vals; s.index = (FireLen)n; s.has = true;
        jsStore(keys, (FireLen)n, jsNewString(r, m->key, m->klen));
        jsStore(vals, (FireLen)n, jsBuild(r, m->node, valueType, own, jsCat3(J, path, ".", jsUtf8(J, m->key, m->klen)), 0, s));
        n++;
    }
    for (i = 0; i < 3; i++) {
        jsGrow(J, (void**)&r->fills, r->nfills, &r->capFills, sizeof(Value));
        r->fills[r->nfills++] = i == 0 ? dict : i == 1 ? keys : vals;
    }
    return dict;
}
/* (a Dictionary written before it had a form of its own: the fields of its table) */
static bool jsIsTableText(JsNode* o) {
    JsNode* k = jsNodeGet(o, "keys");
    JsNode* b = jsNodeGet(o, "buckets");
    JsNode* h = jsNodeGet(o, "hashes");
    return k && b && h && k->kind == JN_ARRAY && b->kind == JN_ARRAY && h->kind == JN_ARRAY && jsNodeGet(o, "used") && jsNodeGet(o, "live");
}
static Value jsBuildInstance(JsReader* r, JsNode* o, const char* type, OwnList* owner, const char* path, bool hasId, int64_t id) {
    JsCtx* J = r->J;
    JsStrs args = {NULL, 0, 0};
    int32_t cls = jsClassFor(J, type, &args);
    const JsonClassInfo* c;
    Value obj;
    Obj* o2;
    size_t m;
    if (cls < 0) {
        const char* excluded = jsExcludedFor(J, type);
        if (excluded) { jsFail(J, jsCat5(J, path, ": the class '", excluded, "' cannot be read from JSON: ", JSON_NOT_SERIALIZABLE), "ArgumentException"); return Undef(); }
        return jsReadFail(r, jsCat5(J, path, ": unknown class '", jsShown(J, type), "'.", ""));
    }
    c = jsonClassAt((uint32_t)cls);
    if (c->flags & JSON_FLAG_ACTOR) return jsReadFail(r, jsCat5(J, path, ": an actor ('", c->name, "') cannot be read from JSON.", ""));
    if (c->flags & JSON_FLAG_EXCLUDED) { jsFail(J, jsCat5(J, path, ": the class '", c->name, "' cannot be read from JSON: ", JSON_NOT_SERIALIZABLE), "ArgumentException"); return Undef(); }
    if (jsIsDictionary(c) && !jsIsTableText(o)) return jsBuildDictionary(r, o, type, &args, c, (uint32_t)cls, owner, path, hasId, id);
    obj = newObjectR((uint32_t)cls, c->nfields, c->nraw, owner);
    o2 = objAt(obj);
    if (args.n > 0) objSetTArgs(o2, jsTypeArgsFor(J, args.p, args.n));
    if (hasId) jsIdSet(r, id, obj);
    /* `defined int n` (SPEC 8.10b): a field that is not in the text holds zero - also one that does not go to JSON (the rows behind njson; a row without a
     * name ends the table) */
    for (m = 0; c->fields && c->fields[m].name; m++) {
        const JsonFieldInfo* df = &c->fields[m];
        uint8_t dk = (uint8_t)(df->defined & 0x7F);   /* (0x80: derived `defined`, FieldInfo.DerivedDefined) */
        if (!df->defined) continue;
        if (df->raw) continue;   /* (a packed field starts at zero anyway) */
        if (df->defined & 0x40) {   /* (`defined string s` holds "", `defined Color c` its first value; `defined Dog d` has none - checked below) */
            static const fire_char16 kNone = 0;
            uint16_t e = (df->defined & 0x3F) == 2 ? jsEnumIndex(df->type) : 0;
            if ((df->defined & 0x3F) == 1) jsFieldStore(obj, df->slot, df->half, newStrFrom(&kNone, 0, objOwned(o2)));
            else if (e && g_enums[e - 1].count > 0) jsFieldStore(obj, df->slot, df->half, EnumV(g_enums[e - 1].members[0].value, e));
            continue;
        }
        jsFieldStore(obj, df->slot, df->half, dk == K_Int ? Int(0, df->unit) : dk == K_Float ? Float((Real)0, df->unit) : dk == K_Bool ? Bool(false)
            : dk == K_Word ? WordV(0) : Char(0));
    }
    for (m = 0; m < o->nmembers; m++) {
        JsMember* member = &o->members[m];
        const JsonFieldInfo* field = NULL;
        const char* key;
        uint32_t i;
        JsSlot s;
        Value v;
        if (J->failed) break;
        if (member->klen > 0 && member->key[0] == '$') continue;
        key = jsUtf8(J, member->key, member->klen);
        for (i = 0; i < c->njson && !field; i++) if (jsEq(key, c->fields[i].name)) field = &c->fields[i];
        for (i = 0; i < c->njson && !field; i++) if (jsSameIgnoreCase(key, c->fields[i].name)) field = &c->fields[i];
        if (!field) continue;   /* (a member the class does not have: left out) */
        s.container = obj; s.index = field->slot; s.has = true;
        v = jsBuild(r, member->node, jsSubstitute(J, field->type, o2, c), objOwned(o2), jsCat3(J, path, ".", key), field->unit, s);
        /* (`defined int a[]`: 0x40 beside the element type - its elements are never undefined) */
        if (field->arr && !J->failed && v.kind == K_Array) {
            uint32_t ac = field->arrClass && field->arrMap ? field->arrMap[field->arrClass] : field->arrClass;
            if (ac || (field->arr & 0x3F) == 13) typeArray(v, (uint8_t)(field->arr & 0x3F), field->arr >> 8, ac, (uint8_t)(((field->arr & 0x40) ? TU_DEFINED : 0) | ((field->arr & 0x80) ? TU_FROZEN : 0) | (ac ? TU_CLASS : 0)), Undef(), 1);
            else jsTypeNumbers(v, field);
        }
        if ((field->defined & 0x40) && !J->failed && v.kind == K_Undefined) {   /* (`defined Dog d`: null is no object) */
            jsFail(J, jsCat3(J, jsCat3(J, path, ".", key), " is ", jsCat3(J, fire_typeArticle(field->type), " ", jsCat3(J, field->type, " and never undefined.", ""))), "ArgumentException");
            break;
        }
        if (field->defined && !J->failed && v.kind == K_Undefined) {
            uint8_t fk = field->defined & 0x7F;
            jsFail(J, jsCat3(J, jsCat3(J, path, ".", key), fk == K_Int ? " is an int" : fk == K_Float ? " is a float" : fk == K_Word ? " is a word"
                : fk == K_Char ? " is a char" : " is a bool", (field->defined & 0x80) ? " and never undefined (derived: nothing in the program stores undefined in it)." : " and never undefined."), "ArgumentException");
            break;
        }
        if (field->raw) jsRawStore(o2, field->raw, field->rawOff, v);
        else jsFieldStore(obj, field->slot, field->half, v);
    }
    /* (a field `T v` the text does not give, with a `defined` type argument: its first value; a class has none here - as `defined Dog d`) */
    for (m = 0; !J->failed && objTArgs(o2) && c->fields && c->fields[m].name; m++) {
        const JsonFieldInfo* tf = &c->fields[m];
        const char* text;
        Value first;
        if ((tf->type[0] != '$' && tf->type[0] != '!') || tf->raw || jsFieldGet(o2, tf->slot, tf->half).kind != K_Undefined) continue;
        text = jsSubstitute(J, tf->type, o2, c);
        if (text[0] != '!') continue;
        if (!jsFirstValue(J, text + 1, objOwned(o2), &first)) {
            jsFail(J, jsCat3(J, jsCat3(J, path, ".", tf->name), " is ", jsCat3(J, fire_typeArticle(text + 1), " ", jsCat3(J, jsShown(J, text + 1), " and never undefined.", ""))), "ArgumentException");
            break;
        }
        jsFieldStore(obj, tf->slot, tf->half, first);
    }
    /* `defined Dog d` (SPEC 8.10b): a field the text does not give is no object - an ArgumentException like a `null` */
    for (m = 0; !J->failed && c->fields && c->fields[m].name; m++) {
        const JsonFieldInfo* df = &c->fields[m];
        if ((df->defined & 0x40) && !df->raw && jsFieldGet(o2, df->slot, df->half).kind == K_Undefined) {
            jsFail(J, jsCat3(J, jsCat3(J, path, ".", df->name), " is ", jsCat3(J, fire_typeArticle(df->type), " ", jsCat3(J, df->type, " and never undefined.", ""))), "ArgumentException");
            break;
        }
    }
    if (c->flags & JSON_FLAG_HOOK) {
        jsGrow(J, (void**)&r->hooks, r->nhooks, &r->capHooks, sizeof(Value));
        r->hooks[r->nhooks++] = obj;
    }
    return obj;
}

static Value jsBuildJsonObject(JsReader* r, JsNode* o, OwnList* owner, const char* path, bool hasId, int64_t id) {
    JsCtx* J = r->J;
    const JsonSpecial* sp = jsonSpecial();
    const JsonClassInfo* c;
    Value obj, keys, values;
    JsMember** members;
    size_t n = 0, i;
    FireLen size;
    OwnList* own;
    if (sp->objCls < 0) return jsReadFail(r, jsCat(J, path, ": an object without '$type' needs a class to read into (or the class JsonObject of `#import \"json\"`)."));
    c = jsonClassAt((uint32_t)sp->objCls);
    obj = newObjectR((uint32_t)sp->objCls, c->nfields, c->nraw, owner);
    if (hasId) jsIdSet(r, id, obj);
    members = (JsMember**)jsAlloc(J, (o->nmembers ? o->nmembers : 1) * sizeof(JsMember*));
    for (i = 0; i < o->nmembers; i++) if (r->plain || o->members[i].klen == 0 || o->members[i].key[0] != '$') members[n++] = &o->members[i];
    size = (FireLen)(n > 4 ? n : 4);
    own = objOwned(objAt(obj));
    keys = ArrV(allocArr(size, own));
    values = ArrV(allocArr(size, own));
    for (i = 0; i < n && !J->failed; i++) {
        JsSlot s;
        Value v;
        jsStore(keys, (FireLen)i, jsNewString(r, members[i]->key, members[i]->klen));
        s.container = values; s.index = (FireLen)i; s.has = true;
        /* (the values belong to the JsonObject, as Set gives them - not to its array, which Set replaces when it grows) */
        v = jsBuild(r, members[i]->node, "", own, jsCat3(J, path, ".", jsUtf8(J, members[i]->key, members[i]->klen)), 0, s);
        jsStore(values, (FireLen)i, v);
    }
    jsStore(obj, (uint32_t)sp->objKeys, keys);
    jsStore(obj, (uint32_t)sp->objValues, values);
    jsFieldStore(obj, (uint32_t)sp->objCount, sp->objCountHalf, fire_IntU((int64_t)n, 0));
    return obj;
}

/* Does a value read from JSON fit the type it is read for (TYPING 2, P3)? 1 yes, 0 no, -1 the program cannot tell (native: no TArg of that text). The VM
 * defines FIRE_JSON_FITS (its type texts); a native program asks the TArg of the text (the generator registers the declared types JSON reads into). */
#ifndef FIRE_JSON_FITS
static int jsFits(Value v, const char* type) { const TArg* t = jsonTArgFor(type); if (!t) return -1; return fitsTArg(&v, t) ? 1 : 0; }
#define FIRE_JSON_FITS jsFits
#endif
/* A type that no JSON object is read into without a `$type` (a number, a string, a bool, a char, a word, a buffer, an array, a List, an enum). */
static bool jsNoObjectType(JsCtx* J, const char* type) {
    static const char* const values[] = {"int", "byte", "long", "short", "int8", "int16", "int32", "int64", "uint8", "uint16", "uint32", "uint64", "float", "double",
        "float32", "float64", "bool", "char", "string", "word", "buffer", "lambda"};
    size_t k;
    TNum num;
    if (targNumParse(type, strlen(type), &num)) return true;   /* ("int:cm") */
    for (k = 0; k < sizeof values / sizeof values[0]; k++) if (jsEq(type, values[k])) return true;
    return jsEndsWith(type, "[]") || jsEq(jsPlain(J, type), "List") || jsEnumIndex(type) != 0;
}
/* A typed slot read from an object with `$type` (or a List from `$values`): the class it names must fit the declared type - `$type` "Cat" is no `Dog`, "List<string>"
 * no `List<int>` (TYPING 8 phase 4): "$.d: expected 'Dog', found 'Cat'." */
static Value jsCheckDeclared(JsReader* r, Value v, const char* type, const char* named, const char* path) {
    if (r->J->failed || v.kind == K_Undefined || type[0] == 0 || jsEq(type, "any") || jsEq(type, "class") || jsEq(type, named)) return v;
    if (FIRE_JSON_FITS(v, type) == 0) return jsMismatch(r, path, type, jsCat3(r->J, "'", jsShown(r->J, named), "'"));
    return v;
}
static Value jsBuildObject(JsReader* r, JsNode* o, const char* type, OwnList* owner, const char* path, uint32_t unit, JsSlot slot) {
    JsCtx* J = r->J;
    JsNode *refNode, *idNode, *numberNode, *ch, *b64, *t, *values;
    bool hasId = false;
    int64_t id = 0;
    const char* declared;
    if (r->plain) return jsBuildJsonObject(r, o, owner, path, false, 0);
    if ((refNode = jsNodeGet(o, "$ref")) != NULL) {
        int64_t refId;
        JsIdEntry* e;
        if (!jsIdOfNode(r, refNode, path, &refId)) return Undef();
        e = jsIdFind(r, refId);
        if (e) return e->value;
        if (!slot.has) return jsReadFail(r, jsCat(J, path, ": '$ref' to an object that is not written out before."));
        jsGrow(J, (void**)&r->fixups, r->nfixups, &r->capFixups, sizeof(JsFixup));
        r->fixups[r->nfixups].container = slot.container;
        r->fixups[r->nfixups].slot = slot.index;
        r->fixups[r->nfixups].id = refId;
        r->nfixups++;
        return Undef();
    }
    if ((idNode = jsNodeGet(o, "$id")) != NULL) { if (!jsIdOfNode(r, idNode, path, &id)) return Undef(); hasId = true; }
    if ((numberNode = jsNodeGet(o, "$value")) != NULL) {
        uint32_t withUnit = JS_NO_UNIT;
        JsNode* u = jsNodeGet(o, "$unit");
        if (u && u->kind == JN_STRING) {
            const char* name = jsUtf8(J, u->str, u->slen);
            bool found = false;
            uint32_t i;
            for (i = 0; i < g_udCount; i++)
                if (strcmp(g_ud[i].name, name) == 0) { withUnit = i; found = true; break; }
            if (!found) return jsReadFail(r, jsCat5(J, path, ": unknown unit '", name, "'.", ""));
        }
        if (numberNode->kind != JN_NUMBER) return jsReadFail(r, jsCat(J, path, ": '$value' is no number."));
        return jsReadNumber(r, numberNode->num, numberNode->isInt, type, unit, withUnit, path);
    }
    ch = jsNodeGet(o, "$char");
    if (ch && ch->kind == JN_STRING) {
        if (ch->slen == 1) return Char(ch->str[0]);
        return jsReadFail(r, jsCat(J, path, ": '$char' must be one character."));
    }
    b64 = jsNodeGet(o, "$buffer");
    if (b64 && b64->kind == JN_STRING) {
        Value v = jsFromString(r, b64->str, b64->slen, "byte[]", owner, path, 0);
        if (hasId && !J->failed) jsIdSet(r, id, v);
        return v;
    }
    t = jsNodeGet(o, "$type");
    declared = t && t->kind == JN_STRING ? jsMarked(J, jsUtf8(J, t->str, t->slen)) : type;
    values = jsNodeGet(o, "$values");
    if (values && values->kind == JN_ARRAY) {
        const char* as = declared[0] && jsEq(jsPlain(J, declared), "List") ? declared : type;
        Value v = jsBuildArray(r, values, as, owner, path, hasId, id);
        return as == declared && declared != type ? jsCheckDeclared(r, v, type, declared, path) : v;
    }
    if (declared[0] == 0 || jsEq(declared, "any") || jsEq(declared, "class") || jsEq(declared, "JsonObject")) {
        /* (an object without `$type` where a number, a string, an array or a List is declared is none of them - not an empty List) */
        if (declared == type || !type[0] || jsEq(type, "any") || jsEq(type, "class") || jsEq(type, "JsonObject")) {
            if (type[0] && jsNoObjectType(J, type)) return jsMismatch(r, path, type, "an object");
            return jsBuildJsonObject(r, o, owner, path, hasId, id);
        }
        return jsMismatch(r, path, type, jsCat3(J, "'", jsShown(J, declared), "'"));
    }
    if (declared == type && jsNoObjectType(J, type)) return jsMismatch(r, path, type, "an object");
    if (declared != type && type[0] && jsNoObjectType(J, type) && !jsEq(jsPlain(J, type), "List")) return jsMismatch(r, path, type, jsCat3(J, "'", jsShown(J, declared), "'"));
    return declared == type ? jsBuildInstance(r, o, declared, owner, path, hasId, id) : jsCheckDeclared(r, jsBuildInstance(r, o, declared, owner, path, hasId, id), type, declared, path);
}

static Value jsBuild(JsReader* r, JsNode* node, const char* type, OwnList* owner, const char* path, uint32_t unit, JsSlot slot) {
    const char* bare;
    if (r->J->failed) return Undef();
    bare = type[0] == '#' ? type + 1 : type;
    if (bare[0] == '!') {   /* (an element of a `List<defined int>`, a field `T v` of a `Box<defined int>`: never undefined) */
        if (node->kind == JN_NULL) return jsMismatch(r, path, bare, "null");
        bare++;
    }
    switch (node->kind) {
        case JN_NULL: return Undef();
        case JN_BOOL:
            if (bare[0] == 0 || jsEq(bare, "bool") || jsEq(bare, "any")) return Bool(node->b);
            return jsMismatch(r, path, bare, "true/false");
        case JN_NUMBER: return jsReadNumber(r, node->num, node->isInt, bare, unit, JS_NO_UNIT, path);
        case JN_STRING: return jsFromString(r, node->str, node->slen, bare, owner, path, unit);
        case JN_ARRAY: return jsBuildArray(r, node, bare, owner, path, false, 0);
        case JN_OBJECT: return jsBuildObject(r, node, bare, owner, path, unit, slot);
        default: return Undef();
    }
}

static Value jsRead(JsReader* r, JsNode* root, const char* type, bool plainMode) {
    JsSlot none;
    Value value;
    size_t i;
    none.container = Undef(); none.index = 0; none.has = false;
    r->plain = plainMode;
    value = jsBuild(r, root, type, r->scope, "$", 0, none);
    if (r->J->failed) return Undef();
    for (i = 0; i < r->nfixups; i++) {
        JsFixup* f = &r->fixups[i];
        JsIdEntry* e = jsIdFind(r, f->id);
        if (!e) {
            char text[96];
            snprintf(text, sizeof text, "'$ref': %lld names no object of the JSON text.", (long long)f->id);
            return jsReadFail(r, jsDup(r->J, text, strlen(text)));
        }
        jsStore(f->container, f->slot, e->value);
    }
    return value;
}

Value fire_jsonCall(int argc, Value op, Value a1, Value a2, const char* callType, OwnList* list) {
    JsCtx ctx;
    Value result = Undef();
    int64_t id = op.kind == K_Int ? op.i : 0;
    memset(&ctx, 0, sizeof ctx);
    if (id == 1) {
        JsWriter writer;
        int flags = argc > 2 && a2.kind == K_Int ? (int)a2.i : 0;
        memset(&writer, 0, sizeof writer);
        writer.J = &ctx;
        writer.indent = (flags & 1) != 0;
        writer.typeNames = (flags & 2) == 0;
        jsDiscover(&writer, a1);
        jsWriteValue(&writer, a1, "", NULL, K_Undefined, true, 0);
        if (!ctx.failed) result = newStrFrom(writer.out.p, (FireLen)writer.out.n, list);
    } else if ((id == 2 || id == 3) && a1.kind == K_String) {
        const Str* s = strOf(a1);
        JsParser parser;
        JsNode* root;
        parser.J = &ctx; parser.text = s->data; parser.n = s->length; parser.pos = 0;
        root = jsParse(&parser);
        if (root) {
            const char* type = "";
            JsReader reader;
            Value value;
            if (id == 2) {
                if (argc > 2 && a2.kind == K_String) type = jsMarked(&ctx, jsUtf8(&ctx, strOf(a2)->data, strOf(a2)->length));
                else if (callType) type = callType;
            }
            memset(&reader, 0, sizeof reader);
            reader.J = &ctx;
            reader.scope = list;
            value = jsRead(&reader, root, type, id == 3);
            if (!ctx.failed) {
                if (id == 3) result = value;
                else {
                    Arr* pair = allocArr(3, list);
                    Arr* fills = allocArr((FireLen)reader.nfills, list);
                    Arr* hooks = allocArr((FireLen)reader.nhooks, list);
                    size_t i;
                    arrItems(pair)[0] = value;
                    retain(value);
                    for (i = 0; i < reader.nhooks; i++) arrItems(hooks)[i] = reader.hooks[i];
                    arrItems(pair)[1] = ArrV(hooks);
                    for (i = 0; i < reader.nfills; i++) { arrItems(fills)[i] = reader.fills[i]; if (i % 3) retain(reader.fills[i]); }
                    arrItems(pair)[2] = ArrV(fills);
                    result = ArrV(pair);
                }
            }
        }
    } else jsFail(&ctx, id == 2 || id == 3 ? "JSON text expected." : "Unknown JSON function.", "ArgumentException");
    if (ctx.failed) {
        /* (the texts live in the arena: copied before it is freed) */
        char cls[96], message[1024];
        snprintf(cls, sizeof cls, "%s", ctx.errorClass ? ctx.errorClass : "JsonException");
        snprintf(message, sizeof message, "%s", ctx.message ? ctx.message : "");
        jsFreeAll(&ctx);
        return fireError(cls, message);
    }
    jsFreeAll(&ctx);
    return result;
}

#endif /* FIRE_JSON_IMPLEMENTATION */

FIRE_END

#endif
