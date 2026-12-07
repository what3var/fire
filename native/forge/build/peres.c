/* native/forge/build/peres.c - the version info and the icon of a Windows program (Phase D 2, commit de45e7e4): src/fire/Utilities/PeResourceEditor.cs (the
 * resources it writes - VS_VERSIONINFO, the RT_ICON images and their RT_GROUP_ICON of an .ico file -, SetSubsystem), PeVersionInfo, src/fire.Compiler/Assembly/
 * AssemblyInfo.cs (ToVersionInfo) and NativeBuilder.ApplyPeMetadata. The C# forge writes the resources with the Win32 resource API (UpdateResource) and only on
 * Windows; forge-c builds on POSIX only, so ApplyPeMetadata leaves the program alone as the C# forge does there - what is ported is the content of the
 * resources, measured with `forge-c peres <file.fire>` against FrontendDump.DumpPeResources. */

/* PeVersionInfo (the fields ToVersionInfo sets; OriginalFilename and LegalCopyright stay null in a native build) */
typedef struct NbPeVersionInfo {
    int fileVersion[4], productVersion[4];
    int subsystem;              /* SubsystemType: 2 GUI, 3 Console */
    const char* companyName; const char* fileDescription; const char* productName; const char* legalCopyright; const char* originalFilename; const char* internalName; const char* comments;
} NbPeVersionInfo;
/* AssemblyInfo.ToVersionInfo */
static NbPeVersionInfo nbPeVersionInfoOf(const FcAsmInfo* a) {
    NbPeVersionInfo v;
    int k;
    bool fileSet = false;
    memset(&v, 0, sizeof v);
    for (k = 0; k < 4; k++) { v.productVersion[k] = a->productVersion[k]; if (a->fileVersion[k] != 0) fileSet = true; }
    for (k = 0; k < 4; k++) v.fileVersion[k] = fileSet ? a->fileVersion[k] : a->productVersion[k];
    v.subsystem = a->gui ? 2 : 3;
    v.comments = a->comments; v.companyName = a->companyName; v.fileDescription = a->fileDescription; v.internalName = a->internalName; v.productName = a->productName;
    return v;
}

/* a growing little-endian buffer with positions (BinaryWriter over a MemoryStream) */
typedef struct NbPeW { uint8_t* p; size_t len, cap; } NbPeW;
static void nbPeByte(NbPeW* w, unsigned v) { if (w->len == w->cap) { w->cap = w->cap ? w->cap * 2 : 256; w->p = (uint8_t*)realloc(w->p, w->cap); } w->p[w->len++] = (uint8_t)v; }
static void nbPe16(NbPeW* w, unsigned v) { nbPeByte(w, v & 0xFF); nbPeByte(w, (v >> 8) & 0xFF); }
static void nbPe32(NbPeW* w, uint32_t v) { nbPe16(w, v & 0xFFFF); nbPe16(w, v >> 16); }
static void nbPePatch16(NbPeW* w, size_t at, unsigned v) { w->p[at] = (uint8_t)v; w->p[at + 1] = (uint8_t)(v >> 8); }
static void nbPeAlign4(NbPeW* w) { while (w->len % 4 != 0) nbPeByte(w, 0); }
/* WriteUnicodeZ: the text as UTF-16 (little endian) and a 0 */
static void nbPeUnicodeZ(NbPeW* w, const char* fc8) {
    const unsigned char* p = (const unsigned char*)fc8;
    while (*p) nbPe16(w, fc8Next(&p));
    nbPe16(w, 0);
}
static size_t nbPeBeginBlock(NbPeW* w, const char* key, bool valueIsText) {
    size_t at = w->len;
    nbPe16(w, 0);                       /* wLength - placeholder, see EndBlock */
    nbPe16(w, 0);                       /* wValueLength */
    nbPe16(w, valueIsText ? 1 : 0);     /* wType */
    nbPeUnicodeZ(w, key);
    nbPeAlign4(w);
    return at;
}
static void nbPeEndBlock(NbPeW* w, size_t at) { nbPePatch16(w, at, (unsigned)((w->len - at) & 0xFFFF)); nbPeAlign4(w); }
static void nbPeStringEntry(NbPeW* w, const char* key, const char* value) {
    size_t at = w->len;
    nbPe16(w, 0);
    nbPe16(w, (unsigned)(fc8Units(value) + 1));   /* wValueLength in WCHARs with the 0 */
    nbPe16(w, 1);
    nbPeUnicodeZ(w, key);
    nbPeAlign4(w);
    nbPeUnicodeZ(w, value);
    nbPeAlign4(w);
    nbPePatch16(w, at, (unsigned)((w->len - at) & 0xFFFF));
}
/* PackVersion: two of the four numbers as 16 bits each (a negative one is 0) */
static uint32_t nbPePack(const int* v, bool high) {
    int a = high ? v[0] : v[2], b = high ? v[1] : v[3];
    return ((uint32_t)(uint16_t)(a > 0 ? a : 0) << 16) | (uint16_t)(b > 0 ? b : 0);
}
/* Version.ToString() of the four numbers */
static const char* nbPeVersionText(FcCtx* c, const int* v) { return fcFmt(c, "%d.%d.%d.%d", v[0], v[1], v[2], v[3]); }
/* BuildVersionInfoResource: VS_VERSIONINFO with VS_FIXEDFILEINFO, one StringTable (040904B0) and the Translation (malloc'd bytes in *out) */
static size_t nbPeBuildVersionInfo(FcCtx* c, const NbPeVersionInfo* info, uint8_t** out) {
    NbPeW w = { NULL, 0, 0 };
    size_t root = nbPeBeginBlock(&w, "VS_VERSION_INFO", false), sfi, table, vfi, tr;
    const char* keys[9];
    const char* values[9];
    int i, n = 0;
    nbPe32(&w, 0xFEEF04BDu);                          /* dwSignature */
    nbPe32(&w, 0x00010000u);                          /* dwStrucVersion (1.0) */
    nbPe32(&w, nbPePack(info->fileVersion, true));
    nbPe32(&w, nbPePack(info->fileVersion, false));
    nbPe32(&w, nbPePack(info->productVersion, true));
    nbPe32(&w, nbPePack(info->productVersion, false));
    nbPe32(&w, 0);                                    /* dwFileFlagsMask */
    nbPe32(&w, 0);                                    /* dwFileFlags */
    nbPe32(&w, 0x00000004u);                          /* dwFileOS = VOS_NT_WINDOWS32 */
    nbPe32(&w, 0x00000001u);                          /* dwFileType = VFT_APP */
    nbPe32(&w, (uint32_t)info->subsystem);            /* dwFileSubtype */
    nbPe32(&w, 0);                                    /* dwFileDateMS */
    nbPe32(&w, 0);                                    /* dwFileDateLS */
    nbPePatch16(&w, root + 2, 13 * 4);
    nbPeAlign4(&w);
    sfi = nbPeBeginBlock(&w, "StringFileInfo", true);
    table = nbPeBeginBlock(&w, "040904B0", true);
    /* EnumerateStrings */
    keys[n] = "CompanyName"; values[n++] = info->companyName;
    keys[n] = "FileDescription"; values[n++] = info->fileDescription;
    keys[n] = "FileVersion"; values[n++] = nbPeVersionText(c, info->fileVersion);
    keys[n] = "InternalName"; values[n++] = info->internalName;
    keys[n] = "LegalCopyright"; values[n++] = info->legalCopyright;
    keys[n] = "OriginalFilename"; values[n++] = info->originalFilename;
    keys[n] = "ProductName"; values[n++] = info->productName;
    keys[n] = "ProductVersion"; values[n++] = nbPeVersionText(c, info->productVersion);
    if (info->comments && *info->comments) { keys[n] = "Comments"; values[n++] = info->comments; }
    for (i = 0; i < n; i++) nbPeStringEntry(&w, keys[i], values[i] ? values[i] : "");
    nbPeEndBlock(&w, table);
    nbPeEndBlock(&w, sfi);
    vfi = nbPeBeginBlock(&w, "VarFileInfo", false);
    tr = nbPeBeginBlock(&w, "Translation", false);
    nbPe16(&w, 0x0409);
    nbPe16(&w, 0x04B0);
    nbPePatch16(&w, tr + 2, 4);
    nbPeEndBlock(&w, tr);
    nbPeEndBlock(&w, vfi);
    nbPeEndBlock(&w, root);
    *out = w.p;
    return w.len;
}

/* ReadIconImages: the images of an .ico file (each becomes an RT_ICON resource); NULL with *error: no icon file (InvalidDataException) */
typedef struct NbPeIcon { uint8_t width, height, colorCount; uint16_t planes, bitCount; const uint8_t* data; uint32_t size; } NbPeIcon;
static FcList* nbPeReadIconImages(FcCtx* c, const char* icoPath, const char** error) {
    size_t n = 0;
    uint8_t* f = fbReadFile(icoPath, &n);
    FcList* images;
    unsigned type, count, i;
    if (!f) { *error = fcFmt(c, "Could not find file '%s'.", icoPath); return NULL; }
    if (n < 6) { free(f); *error = "Unable to read beyond the end of the stream."; return NULL; }
    type = (unsigned)(f[2] | (f[3] << 8));
    if (type != 1) { free(f); *error = fcFmt(c, "'%s' is not a valid .ico file (type %u, expected 1).", icoPath, type); return NULL; }
    count = (unsigned)(f[4] | (f[5] << 8));
    images = fcListNew(c);
    for (i = 0; i < count; i++) {
        const uint8_t* e = f + 6 + i * 16;
        NbPeIcon* x;
        uint32_t offset, avail;
        uint8_t* copy;
        if (6 + (size_t)(i + 1) * 16 > n) { free(f); *error = "Unable to read beyond the end of the stream."; return NULL; }
        x = (NbPeIcon*)fcAlloc(c, sizeof *x);
        x->width = e[0]; x->height = e[1]; x->colorCount = e[2];
        x->planes = (uint16_t)(e[4] | (e[5] << 8)); x->bitCount = (uint16_t)(e[6] | (e[7] << 8));
        x->size = (uint32_t)e[8] | ((uint32_t)e[9] << 8) | ((uint32_t)e[10] << 16) | ((uint32_t)e[11] << 24);
        offset = (uint32_t)e[12] | ((uint32_t)e[13] << 8) | ((uint32_t)e[14] << 16) | ((uint32_t)e[15] << 24);
        /* (BinaryReader.ReadBytes: what is there, up to the size) */
        avail = offset < n ? (uint32_t)(n - offset) : 0;
        if (x->size > avail) x->size = avail;
        copy = (uint8_t*)fcAlloc(c, x->size + 1);
        if (x->size) memcpy(copy, f + offset, x->size);
        x->data = copy;
        fcListAdd(c, images, x);
    }
    free(f);
    return images;
}
/* BuildGroupIconResource: the directory of the images with the ids first..first+N-1 (1..N) in place of their offsets */
static size_t nbPeBuildGroupIcon(FcList* images, int first, uint8_t** out) {
    NbPeW w = { NULL, 0, 0 };
    int i;
    nbPe16(&w, 0);
    nbPe16(&w, 1);
    nbPe16(&w, (unsigned)images->count);
    for (i = 0; i < images->count; i++) {
        const NbPeIcon* img = (const NbPeIcon*)images->items[i];
        nbPeByte(&w, img->width); nbPeByte(&w, img->height); nbPeByte(&w, img->colorCount); nbPeByte(&w, 0);
        nbPe16(&w, img->planes); nbPe16(&w, img->bitCount);
        nbPe32(&w, img->size);
        nbPe16(&w, (unsigned)(i + first));
    }
    *out = w.p;
    return w.len;
}
/* ---- the icon and the version info as a generated .rc (a Windows target with a resource compiler: build/builder.c nbResourcesFor) ----
 * forge writes fire_project.rc into the build folder and compiles it with the resource compiler of the toolchain, like the files of the build action
 * win32Resource: the program gets them at the link, on any machine - a program cross-built from Linux (MinGW, clang) too. The values are those of
 * nbPeVersionInfoOf (what UpdateResource writes after the link on Windows when there is no resource compiler, nbApplyPeMetadata). The icon's images go
 * in as raw RT_ICON resources (`<id> 3 "file"`) with the IDs NB_PE_RC_ICON_BASE..: a resource compiler numbers the images of the ICON statements of a .rc
 * from 1 in each .rc it compiles, so the project's icon - compiled on its own - would collide with those of the program's own .rc (the icons of file
 * types); its group is the raw RT_GROUP_ICON 1 (`1 14 "file"`) that names these IDs. */
#define NB_PE_RC_ICON_BASE 32001
/* a string of a .rc: \ and " escaped (\\, ""), control characters as blanks, the rest as it is (UTF-8: #pragma code_page(65001)) */
static void nbPeRcString(FcBuf* out, const char* fc8) {
    const char* p;
    fcBufChar(out, '"');
    for (p = fc8 ? fc8 : ""; *p; p++) {
        if (*p == '\\') fcBufStr(out, "\\\\");
        else if (*p == '"') fcBufStr(out, "\"\"");
        else if ((unsigned char)*p < 0x20) fcBufChar(out, ' ');
        else fcBufChar(out, *p);
    }
    fcBufChar(out, '"');
}
static int nbPeClip16(int v) { return v < 0 ? 0 : v > 65535 ? 65535 : v; }
/* The icon of a file type (`fileTypes`, PjFileType.winIcon) as the images of an icon group: an .ico as it is (nbPeReadIconImages), a .png wrapped as the one
 * image of the group (an ICO may hold a PNG image; 256 and more pixels are written 0 in the directory, as for any PNG image of 256). NULL: *error says why. */
static FcList* nbPeTypeIconImages(FcCtx* c, const char* path, const char** error) {
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    size_t n = 0;
    uint8_t* f;
    uint8_t* copy;
    NbPeIcon* x;
    FcList* images;
    uint32_t w, h;
    if (!nbFileExists(path)) { *error = fcFmt(c, "the icon '%s' was not found", path); return NULL; }
    if (!nbEndsWithI(path, ".png")) return nbPeReadIconImages(c, path, error);
    f = fbReadFile(path, &n);
    if (!f || n < 24 || memcmp(f, sig, 8) != 0 || memcmp(f + 12, "IHDR", 4) != 0) { free(f); *error = fcFmt(c, "'%s' is not a PNG file", path); return NULL; }
    w = ((uint32_t)f[16] << 24) | ((uint32_t)f[17] << 16) | ((uint32_t)f[18] << 8) | f[19];
    h = ((uint32_t)f[20] << 24) | ((uint32_t)f[21] << 16) | ((uint32_t)f[22] << 8) | f[23];
    x = (NbPeIcon*)fcAlloc(c, sizeof *x);
    x->width = (uint8_t)(w >= 256 ? 0 : w);
    x->height = (uint8_t)(h >= 256 ? 0 : h);
    x->colorCount = 0;
    x->planes = 1;
    x->bitCount = 32;
    copy = (uint8_t*)fcAlloc(c, n + 1);
    memcpy(copy, f, n);
    free(f);
    x->data = copy;
    x->size = (uint32_t)n;
    images = fcListNew(c);
    fcListAdd(c, images, x);
    return images;
}
/* ---- the icons as a .res written by forge (fire_project_icons.res) ----
 * rc.exe does not take raw RT_ICON/RT_GROUP_ICON resources from a .rc (`<id> 3 "file"` is read as an ICON statement: RC2169 "not in 2.03 format"), so the
 * images and their groups are not in the .rc but in a .res that forge writes itself: link.exe and lld take it as it is, windres turns it into COFF. A .res is
 * an empty first entry, then per resource a 32-byte header (DataSize, HeaderSize, TYPE 0xFFFF+id, NAME 0xFFFF+id, DataVersion, MemoryFlags, LanguageId,
 * Version, Characteristics) and the data, each padded to 4 bytes. */
typedef struct NbResOut { uint8_t* p; size_t len, cap; } NbResOut;
static void nbResBytes(NbResOut* o, const void* d, size_t n) {
    if (o->len + n + 4 > o->cap) { o->cap = (o->len + n + 4) * 2 + 256; o->p = (uint8_t*)realloc(o->p, o->cap); }
    if (n) memcpy(o->p + o->len, d, n);
    o->len += n;
}
static void nbResU16(NbResOut* o, unsigned v) { uint8_t b[2] = { (uint8_t)v, (uint8_t)(v >> 8) }; nbResBytes(o, b, 2); }
static void nbResU32(NbResOut* o, uint32_t v) { uint8_t b[4] = { (uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24) }; nbResBytes(o, b, 4); }
static void nbResEntry(NbResOut* o, int type, int id, unsigned memoryFlags, const void* data, size_t n) {
    static const uint8_t zero[4] = { 0, 0, 0, 0 };
    nbResU32(o, (uint32_t)n); nbResU32(o, 32);
    nbResU16(o, 0xFFFF); nbResU16(o, (unsigned)type); nbResU16(o, 0xFFFF); nbResU16(o, (unsigned)id);
    nbResU32(o, 0); nbResU16(o, memoryFlags); nbResU16(o, 0); nbResU32(o, 0); nbResU32(o, 0);
    nbResBytes(o, data, n);
    if (n % 4) nbResBytes(o, zero, 4 - n % 4);
}
/* the images of an icon group as RT_ICON resources from `first` on and the group itself (RT_GROUP_ICON `group`) into the .res; the next free image ID */
static int nbPeResIconGroup(NbResOut* res, FcList* images, int first, int group) {
    uint8_t* data;
    size_t n;
    int i;
    for (i = 0; i < images->count; i++) {
        const NbPeIcon* image = (const NbPeIcon*)images->items[i];
        nbResEntry(res, 3, first + i, 0x1010, image->data, image->size);
    }
    n = nbPeBuildGroupIcon(images, first, &data);
    nbResEntry(res, 14, group, 0x1030, data, n);
    free(data);
    return first + images->count;
}
/* An icon of a file type for the generated .rc (build/builder.c nbResourcesFor): the ID of its group, the file, the MIME type (for the log) */
struct NbPeTypeIcon { int id; const char* path; const char* what; };   /* (the typedef: build/builder.c) */
/* Writes what is asked for: `version` the VERSIONINFO into <workDir>/fire_project.rc, `icon` the icon of the settings and `typeIcons` (NbPeTypeIcon*, NULL:
 * none) the icons of the file types - each an icon group with its ID (101, ...: `program.exe,-101`), its images after those of the program's icon - into
 * <workDir>/fire_project_icons.res (*iconsRes, NULL: no icon). Returns the path of the .rc, NULL when there is no version info to write (the log says why
 * when an icon cannot be read). */
static const char* nbPeProjectRc(FcCtx* c, const FcAsmInfo* info, bool version, bool icon, FcList* typeIcons, const char* workDir, FcBuf* log, const char** iconsRes) {
    NbPeVersionInfo v;
    FcList* images = NULL;
    FcList* groups = fcListNew(c);   /* (pairs: NbPeTypeIcon*, its images) */
    FcBuf rc = {0};
    const char* path = nbCombine(c, workDir, "fire_project.rc");
    int i;
    *iconsRes = NULL;
    if (!info) return NULL;
    for (i = 0; typeIcons && i < typeIcons->count; i++) {
        const NbPeTypeIcon* t = (const NbPeTypeIcon*)typeIcons->items[i];
        const char* error = NULL;
        FcList* x = nbPeTypeIconImages(c, t->path, &error);
        if (!x) fcBufFmt(log, "The icon of the file type %s: %s - not written into the program.\n", t->what, error);
        else if (x->count > 0) { fcListAdd(c, groups, (void*)t); fcListAdd(c, groups, x); }
    }
    v = nbPeVersionInfoOf(info);
    if (icon && info->iconPath && *info->iconPath) {
        const char* error = NULL;
        if (!nbFileExists(info->iconPath)) fcBufFmt(log, "Icon '%s' not found: the program keeps the default icon.\n", info->iconPath);
        else if (!(images = nbPeReadIconImages(c, info->iconPath, &error))) fcBufFmt(log, "Could not write the icon into the program: %s\n", error);
        else if (images->count == 0) images = NULL;
    }
    if (images || groups->count > 0) {
        NbResOut res = { NULL, 0, 0 };
        int next = NB_PE_RC_ICON_BASE;
        nbResEntry(&res, 0, 0, 0, NULL, 0);
        if (images) next = nbPeResIconGroup(&res, images, next, 1);
        for (i = 0; i < groups->count; i += 2) {
            const NbPeTypeIcon* t = (const NbPeTypeIcon*)groups->items[i];
            next = nbPeResIconGroup(&res, (FcList*)groups->items[i + 1], next, t->id);
        }
        if (groups->count > 0) fcBufFmt(log, "The icons of the file types (%d): icon groups in fire_project_icons.res.\n", groups->count / 2);
        *iconsRes = nbCombine(c, workDir, "fire_project_icons.res");
        nbWriteBytes(c, *iconsRes, res.p, res.len);
        free(res.p);
    }
    if (!version) return NULL;
    fcBufStr(&rc, "// Generated by forge: the version info of the program's settings (docs/tools/projects.md \"Win32 resources\"; the icons: fire_project_icons.res).\n"
        "#pragma code_page(65001)\nLANGUAGE 0, 0\n");
    {
        const char* keys[9];
        const char* values[9];
        int n = 0;
        fcBufFmt(&rc, "\n1 VERSIONINFO\nFILEVERSION %d,%d,%d,%d\nPRODUCTVERSION %d,%d,%d,%d\n", nbPeClip16(v.fileVersion[0]), nbPeClip16(v.fileVersion[1]),
            nbPeClip16(v.fileVersion[2]), nbPeClip16(v.fileVersion[3]), nbPeClip16(v.productVersion[0]), nbPeClip16(v.productVersion[1]),
            nbPeClip16(v.productVersion[2]), nbPeClip16(v.productVersion[3]));
        fcBufFmt(&rc, "FILEFLAGSMASK 0x0L\nFILEFLAGS 0x0L\nFILEOS 0x4L\nFILETYPE 0x1L\nFILESUBTYPE 0x%xL\nBEGIN\n    BLOCK \"StringFileInfo\"\n    BEGIN\n"
            "        BLOCK \"040904B0\"\n        BEGIN\n", (unsigned)v.subsystem);
        keys[n] = "CompanyName"; values[n++] = v.companyName;
        keys[n] = "FileDescription"; values[n++] = v.fileDescription;
        keys[n] = "FileVersion"; values[n++] = nbPeVersionText(c, v.fileVersion);
        keys[n] = "InternalName"; values[n++] = v.internalName;
        keys[n] = "LegalCopyright"; values[n++] = v.legalCopyright;
        keys[n] = "OriginalFilename"; values[n++] = v.originalFilename;
        keys[n] = "ProductName"; values[n++] = v.productName;
        keys[n] = "ProductVersion"; values[n++] = nbPeVersionText(c, v.productVersion);
        if (v.comments && *v.comments) { keys[n] = "Comments"; values[n++] = v.comments; }
        for (i = 0; i < n; i++) {
            fcBufFmt(&rc, "            VALUE \"%s\", ", keys[i]);
            nbPeRcString(&rc, values[i]);
            fcBufChar(&rc, '\n');
        }
        fcBufStr(&rc, "        END\n    END\n    BLOCK \"VarFileInfo\"\n    BEGIN\n        VALUE \"Translation\", 0x409, 1200\n    END\nEND\n");
    }
    nbWriteText(c, path, fcBufDone(c, &rc));
    return path;
}

/* What the program's own resources define of what the settings would add: version info (RT_VERSION) and the icon group 1 - read from the files before
 * anything is compiled. A .res is read as it is (its resource headers). A .rc is read lightly, not preprocessed: the word VERSIONINFO, and an ICON
 * statement (an ID at the start of a line, then ICON) whose ID is 1 - the number, or a name that a #define of the .rc or of a file it #includes with
 * quotes (resource.h, found next to the including file) makes 1. Comments and strings are skipped; a .rc in UTF-16 (with its BOM) is read as well. */
typedef struct NbRcScan { FcCtx* c; FcDict* defines; bool version, icon1; int depth; FcDict* iconIds; /* the numeric IDs of their icon groups ("101") */ } NbRcScan;
static bool nbRcIdent(int ch) { return isalnum(ch) || ch == '_'; }
static long nbRcNumber(const char* t, bool* ok) {
    char* end;
    long v;
    *ok = false;
    if (!isdigit((unsigned char)t[0])) return 0;
    v = strtol(t, &end, 0);
    while (*end == 'L' || *end == 'l' || *end == 'U' || *end == 'u') end++;
    *ok = *end == 0;
    return v;
}
static void nbRcScanFile(NbRcScan* s, const char* path);
static void nbRcScanText(NbRcScan* s, const char* text, const char* dir) {
    const char* p = text;
    const char* lineFirst = NULL;   /* the first word of the line */
    int wordsOnLine = 0;
    while (*p) {
        if (*p == '\n') { lineFirst = NULL; wordsOnLine = 0; p++; continue; }
        if (p[0] == '/' && p[1] == '/') { while (*p && *p != '\n') p++; continue; }
        if (p[0] == '/' && p[1] == '*') { p += 2; while (*p && !(p[0] == '*' && p[1] == '/')) p++; if (*p) p += 2; continue; }
        if (*p == '"') { p++; while (*p && *p != '"' && *p != '\n') { if (*p == '\\' && p[1]) p++; p++; } if (*p == '"') p++; wordsOnLine++; continue; }
        if (*p == '#' && wordsOnLine == 0) {
            /* a directive: #define NAME VALUE, #include "file" (the rest is skipped, with its continued lines) */
            const char* q = p + 1;
            const char* e;
            while (*q == ' ' || *q == '\t') q++;
            if (strncmp(q, "define", 6) == 0 && (q[6] == ' ' || q[6] == '\t')) {
                const char* name;
                q += 6;
                while (*q == ' ' || *q == '\t') q++;
                for (e = q; nbRcIdent((unsigned char)*e); e++) {}
                name = fcStrN(s->c, q, (size_t)(e - q));
                q = e;
                while (*q == ' ' || *q == '\t') q++;
                for (e = q; *e && *e != '\n' && *e != '\r' && *e != ' ' && *e != '\t' && !(e[0] == '/' && (e[1] == '/' || e[1] == '*')); e++) {}
                if (*name && e > q) fcDictPut(s->defines, name, (void*)fcStrN(s->c, q, (size_t)(e - q)));
            } else if (strncmp(q, "include", 7) == 0) {
                q += 7;
                while (*q == ' ' || *q == '\t') q++;
                if (*q == '"' && (e = strchr(q + 1, '"')) != NULL && s->depth < 8) {
                    const char* file = fgReplace(s->c, fcStrN(s->c, q + 1, (size_t)(e - q - 1)), "\\", "/");
                    const char* full = file[0] == '/' ? file : nbCombine(s->c, dir, file);
                    if (nbFileExists(full)) nbRcScanFile(s, full);
                }
            }
            while (*p && *p != '\n') { if (p[0] == '\\' && p[1] == '\r' && p[2] == '\n') p += 2; else if (p[0] == '\\' && p[1] == '\n') p++; p++; }
            continue;
        }
        if (nbRcIdent((unsigned char)*p)) {
            const char* e = p;
            const char* word;
            while (nbRcIdent((unsigned char)*e)) e++;
            word = fcStrN(s->c, p, (size_t)(e - p));
            p = e;
            wordsOnLine++;
            if (fcAsciiIEq(word, "VERSIONINFO")) s->version = true;
            else if (fcAsciiIEq(word, "ICON") && wordsOnLine == 2 && lineFirst) {
                /* (the ID: a number, or a name #defined as one - through a few names) */
                const char* id = lineFirst;
                bool ok = false;
                long n = 0;
                int hops;
                for (hops = 0; hops < 8; hops++) {
                    const char* to;
                    n = nbRcNumber(id, &ok);
                    if (ok || !(to = (const char*)fcDictGet(s->defines, id))) break;
                    while (*to == '(') to++;
                    id = fcStrN(s->c, to, strcspn(to, ")"));
                }
                if (ok && n == 1) s->icon1 = true;
                if (ok && s->iconIds) fcSetAdd(s->iconIds, fcFmt(s->c, "%ld", n));
            }
            if (wordsOnLine == 1) lineFirst = word;
            continue;
        }
        if (*p != ' ' && *p != '\t' && *p != '\r') wordsOnLine++;
        p++;
    }
}
static void nbRcScanFile(NbRcScan* s, const char* path) {
    size_t n = 0, i;
    uint8_t* data = fbReadFile(path, &n);
    char* text;
    if (!data) return;
    text = (char*)fcAlloc(s->c, n + 1);
    if (n >= 2 && data[0] == 0xFF && data[1] == 0xFE) {
        /* (UTF-16 LE: the low bytes - what is looked for is ASCII) */
        size_t k = 0;
        for (i = 2; i + 1 < n; i += 2) text[k++] = data[i + 1] ? '?' : (char)data[i];
        text[k] = 0;
    } else {
        memcpy(text, data, n);
        text[n] = 0;
        for (i = 0; i < n; i++) if (!text[i]) text[i] = ' ';
    }
    free(data);
    s->depth++;
    nbRcScanText(s, text, nbDirName(s->c, path));
    s->depth--;
}
/* a .res: its resources one after the other (each header: DataSize, HeaderSize, TYPE, NAME - 0xFFFF and a number, or a text -, ...; the data DWORD-aligned) */
static void nbResScanFile(NbRcScan* s, const char* path) {
    size_t n = 0, at = 0;
    uint8_t* d = fbReadFile(path, &n);
    if (!d) return;
    while (at + 16 <= n) {
        uint32_t dataSize = (uint32_t)d[at] | ((uint32_t)d[at + 1] << 8) | ((uint32_t)d[at + 2] << 16) | ((uint32_t)d[at + 3] << 24);
        uint32_t headerSize = (uint32_t)d[at + 4] | ((uint32_t)d[at + 5] << 8) | ((uint32_t)d[at + 6] << 16) | ((uint32_t)d[at + 7] << 24);
        size_t q = at + 8, end = at + headerSize;
        int type = -1, name = -1;
        if (headerSize < 16 || end > n) break;
        if (d[q] == 0xFF && d[q + 1] == 0xFF) { type = d[q + 2] | (d[q + 3] << 8); q += 4; }
        else { while (q + 1 < end && (d[q] || d[q + 1])) q += 2; q += 2; }
        if (q + 4 <= end && d[q] == 0xFF && d[q + 1] == 0xFF) name = d[q + 2] | (d[q + 3] << 8);
        if (type == 16) s->version = true;
        if (type == 14 && name == 1) s->icon1 = true;
        if (type == 14 && name >= 0 && s->iconIds) fcSetAdd(s->iconIds, fcFmt(s->c, "%d", name));
        at = (end + dataSize + 3) & ~(size_t)3;
    }
    free(d);
}
/* the program's own resources (the files of the build action win32Resource): *version / *icon1 when they define them, and the numeric IDs of their icon
 * groups into iconIds (NULL: not wanted) - an icon of a file type with such an ID is left out of the generated .rc: the program's own wins */
static void nbPeOwnResources(FcCtx* c, FcList* files, bool* version, bool* icon1, FcDict* iconIds) {
    NbRcScan s;
    int i;
    memset(&s, 0, sizeof s);
    s.c = c;
    s.iconIds = iconIds;
    for (i = 0; files && i < files->count; i++) {
        const char* file = (const char*)files->items[i];
        s.defines = fcDictNew(c, FC_KEY_STR);   /* (each .rc is compiled on its own) */
        if (nbEndsWithI(file, ".res")) nbResScanFile(&s, file);
        else if (nbEndsWithI(file, ".rc")) nbRcScanFile(&s, file);
    }
    *version = s.version;
    *icon1 = s.icon1;
}
/* SetSubsystem: the field Subsystem of the optional header (offset 68 in PE32 and PE32+) - plain bytes, any OS; a file that is no PE file is left alone */
static void nbPeSetSubsystem(const char* exePath, int subsystem) {
    FILE* f = fopen(exePath, "r+b");
    uint8_t head[0x40], sig[4], v[2];
    long size;
    int32_t pe;
    if (!f) return;
    fseek(f, 0, SEEK_END);
    size = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (fread(head, 1, sizeof head, f) != sizeof head || head[0] != 'M' || head[1] != 'Z') { fclose(f); return; }
    pe = (int32_t)((uint32_t)head[0x3C] | ((uint32_t)head[0x3D] << 8) | ((uint32_t)head[0x3E] << 16) | ((uint32_t)head[0x3F] << 24));
    if (pe <= 0 || size < (long)pe + 24 + 70) { fclose(f); return; }
    fseek(f, pe, SEEK_SET);
    if (fread(sig, 1, 4, f) != 4 || sig[0] != 'P' || sig[1] != 'E') { fclose(f); return; }
    fseek(f, pe + 24 + 68, SEEK_SET);
    v[0] = (uint8_t)subsystem; v[1] = (uint8_t)(subsystem >> 8);
    fwrite(v, 1, 2, f);
    fclose(f);
}
/* NativeBuilder.ApplyPeMetadata: version info and icon into a Windows program the toolchain made - with the Win32 resource API, so only on Windows (any other
 * platform leaves the file alone, as the C# forge does). PeResourceEditor.SetVersionInfo (RT_VERSION 1), SetIcon (the old images removed, the new ones as 1..N, the
 * group under the names it had, else 1); a failure of the API is the line of the log and the program stays as it was.
 * A program with Win32 resources of its own (ownResources: the build action win32Resource of the project, build/builder.c nbResourcesFor) keeps them - what
 * the .rc says wins: version info only when it has none (RT_VERSION), the icon of the project's settings only when it has no icon group 1 - then as the group
 * 1 (the icon of the program: Explorer shows the group with the lowest id, the window class loads 1) with its images behind the program's own (the ids after
 * the highest RT_ICON), the other groups and images (the icons of file types, spark.exe,-101 ...) left alone. */
#ifdef _WIN32
typedef struct NbPeNames { FcCtx* c; FcList* names; } NbPeNames;
static BOOL CALLBACK nbPeCollectName(HMODULE module, LPCSTR type, LPSTR name, LONG_PTR param) {
    NbPeNames* n = (NbPeNames*)param;
    (void)module; (void)type;
    if (IS_INTRESOURCE(name) && n->names->count < 4096) fcListAdd(n->c, n->names, (void*)name);   /* (the names fire writes are numbers) */
    return TRUE;
}
static FcList* nbPeResourceNames(FcCtx* c, const char* exe, LPCSTR type) {
    FcList* names = fcListNew(c);
    NbPeNames state;
    HMODULE m = LoadLibraryExA(exe, NULL, LOAD_LIBRARY_AS_DATAFILE);
    if (!m) return names;
    state.c = c; state.names = names;
    EnumResourceNamesA(m, type, nbPeCollectName, (LONG_PTR)&state);
    FreeLibrary(m);
    return names;
}
/* the message of the last Win32 error (Win32Exception.Message) */
static const char* nbPeLastError(FcCtx* c, const char* what) {
    char buf[512];
    DWORD n = FormatMessageA(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, GetLastError(), 0, buf, sizeof buf, NULL);
    while (n > 0 && (buf[n - 1] == '\n' || buf[n - 1] == '\r' || buf[n - 1] == '.')) n--;
    buf[n] = 0;
    return n ? fcFmt(c, "%s.", buf) : what;
}
static const char* nbPeWrite(FcCtx* c, const char* exe, const NbPeVersionInfo* v, FcList* images, bool ownResources, FcBuf* log) {
    HANDLE h;
    uint8_t* data;
    size_t n;
    int i, first = 1;
    FcList* oldGroups = images ? nbPeResourceNames(c, exe, RT_GROUP_ICON) : NULL;
    FcList* oldIcons = images ? nbPeResourceNames(c, exe, RT_ICON) : NULL;
    bool version = true;
    if (ownResources) {
        /* (the program's own resources win: their version info, their icon 1; the project's icon behind their images) */
        if (nbPeResourceNames(c, exe, RT_VERSION)->count > 0) { version = false; fcBufStr(log, "The Win32 resources of the program have version info: the project's is not written.\n"); }
        if (images) {
            bool hasOne = false;
            for (i = 0; i < oldGroups->count; i++) if ((uintptr_t)oldGroups->items[i] == 1) hasOne = true;
            for (i = 0; i < oldIcons->count; i++) if ((int)(uintptr_t)oldIcons->items[i] >= first) first = (int)(uintptr_t)oldIcons->items[i] + 1;
            if (hasOne) { images = NULL; fcBufStr(log, "The Win32 resources of the program have the icon 1: the project's icon is not written.\n"); }
        }
        if (!version && !images) return "";   /* (nothing to write) */
    }
    if (!(h = BeginUpdateResourceA(exe, FALSE))) return nbPeLastError(c, fcFmt(c, "BeginUpdateResource for '%s' failed.", exe));
    if (version) {
        n = nbPeBuildVersionInfo(c, v, &data);
        if (!UpdateResourceA(h, RT_VERSION, MAKEINTRESOURCEA(1), MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL), data, (DWORD)n)) { free(data); EndUpdateResourceA(h, TRUE); return nbPeLastError(c, "UpdateResource failed."); }
        free(data);
    }
    if (images && ownResources) {
        for (i = 0; i < images->count; i++) {
            const NbPeIcon* image = (const NbPeIcon*)images->items[i];
            if (!UpdateResourceA(h, RT_ICON, MAKEINTRESOURCEA(first + i), MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL), (void*)image->data, image->size)) { EndUpdateResourceA(h, TRUE); return nbPeLastError(c, "UpdateResource failed."); }
        }
        n = nbPeBuildGroupIcon(images, first, &data);
        if (!UpdateResourceA(h, RT_GROUP_ICON, MAKEINTRESOURCEA(1), MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL), data, (DWORD)n)) { free(data); EndUpdateResourceA(h, TRUE); return nbPeLastError(c, "UpdateResource failed."); }
        free(data);
    } else if (images) {
        for (i = 0; i < oldIcons->count; i++) UpdateResourceA(h, RT_ICON, (LPCSTR)oldIcons->items[i], MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL), NULL, 0);
        for (i = 0; i < images->count; i++) {
            const NbPeIcon* image = (const NbPeIcon*)images->items[i];
            if (!UpdateResourceA(h, RT_ICON, MAKEINTRESOURCEA(i + 1), MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL), (void*)image->data, image->size)) { EndUpdateResourceA(h, TRUE); return nbPeLastError(c, "UpdateResource failed."); }
        }
        n = nbPeBuildGroupIcon(images, 1, &data);
        if (oldGroups->count == 0) fcListAdd(c, oldGroups, (void*)MAKEINTRESOURCEA(1));
        for (i = 0; i < oldGroups->count; i++)
            if (!UpdateResourceA(h, RT_GROUP_ICON, (LPCSTR)oldGroups->items[i], MAKELANGID(LANG_NEUTRAL, SUBLANG_NEUTRAL), data, (DWORD)n)) { free(data); EndUpdateResourceA(h, TRUE); return nbPeLastError(c, "UpdateResource failed."); }
        free(data);
    }
    if (!EndUpdateResourceA(h, FALSE)) return nbPeLastError(c, "EndUpdateResource failed.");
    return NULL;
}
#endif
static void nbApplyPeMetadata(FcCtx* c, const char* exe, const FcAsmInfo* info, const FgTarget* target, bool ownResources, FcBuf* log) {
#ifdef _WIN32
    NbPeVersionInfo v;
    FcList* images = NULL;
    const char* error = NULL;
    if (!streq0(target->name, "windows") || !nbFileExists(exe) || !info) return;
    v = nbPeVersionInfoOf(info);
    if (info->iconPath && *info->iconPath) {
        if (!nbFileExists(info->iconPath)) fcBufFmt(log, "Icon '%s' not found: the program keeps the default icon.\n", info->iconPath);
        else if (!(images = nbPeReadIconImages(c, info->iconPath, &error))) { fcBufFmt(log, "Could not write version info/icon into the program: %s\n", error); return; }
    }
    if ((error = nbPeWrite(c, exe, &v, images, ownResources, log)) != NULL) { if (*error) fcBufFmt(log, "Could not write version info/icon into the program: %s\n", error); return; }
    fcBufStr(log, "Version info and icon written into the program.\n");
#else
    (void)c; (void)exe; (void)info; (void)ownResources; (void)log;
    if (!streq0(target->name, "windows")) return;
#endif
}

/* `peres <file.fire|project>`: the PE resources a native build for Windows writes for a source (its #noconsole, #name, ... #icon) or a project (its settings
 * `subsystem`, `name`, ... `icon` over the tags of its sources): the subsystem, VS_VERSIONINFO and, with an icon, its images and the group, each as its length
 * and hex (FrontendDump.DumpPeResources of the C# forge) */
static FcLinked* pjLinkProjectFile(FcCtx* c, const char* path, const char* prelude, const char* storeRoot, int mode, bool native);   /* (project/cli.c) */
static void nbHexLine(FcBuf* out, const char* what, const uint8_t* p, size_t n) {
    size_t i;
    fcBufFmt(out, "%s %d ", what, (int)n);
    for (i = 0; i < n; i++) fcBufFmt(out, "%02x", p[i]);
    fcBufChar(out, '\n');
}
static void nbDumpPeResources(FcCtx* c, const char* path, const char* prelude, const char* storeRoot, FcBuf* out) {
    FgOptions o;
    FcNatives* registry;
    FcLinked* linked;
    NbPeVersionInfo v;
    uint8_t* data;
    size_t n;
    memset(&o, 0, sizeof o);
    o.target = fgTargetNamed("windows");
    o.mode = -1;
    o.optimize = -1;
    if (fcEndsWith(path, ".fireproj") || fcEndsWith(path, ".firesln")) linked = pjLinkProjectFile(c, path, prelude, storeRoot, -1, false);
    else linked = fgLinkNativeKind(c, path, prelude, storeRoot, fcStrictTag(path), &o, &registry, "gcc");
    v = nbPeVersionInfoOf(linked->asmInfo);
    fcBufFmt(out, "subsystem %d\n", v.subsystem);
    n = nbPeBuildVersionInfo(c, &v, &data);
    nbHexLine(out, "version", data, n);
    free(data);
    if (linked->asmInfo->iconPath && *linked->asmInfo->iconPath) {
        const char* error = NULL;
        FcList* images;
        int i;
        fcBufStr(out, "icon ");
        fcOut8(out, linked->asmInfo->iconPath);
        fcBufChar(out, '\n');
        if (!nbFileExists(linked->asmInfo->iconPath)) { fcBufStr(out, "icon not found\n"); return; }
        if (!(images = nbPeReadIconImages(c, linked->asmInfo->iconPath, &error))) { fcBufStr(out, "error "); fcOut8(out, error); fcBufChar(out, '\n'); return; }
        for (i = 0; i < images->count; i++) nbHexLine(out, fcFmt(c, "image %d", i + 1), ((NbPeIcon*)images->items[i])->data, ((NbPeIcon*)images->items[i])->size);
        n = nbPeBuildGroupIcon(images, 1, &data);
        nbHexLine(out, "group", data, n);
        free(data);
    }
}
