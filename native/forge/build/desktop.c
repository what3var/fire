/* native/forge/build/desktop.c - a program with a window (subsystem gui) built for Linux gets what a Linux desktop needs to show and start it, written next
 * to the program (docs/tools/projects.md "Desktop entry and file types (Linux)"):
 *   <name>.desktop                              the freedesktop Desktop Entry: Name, Comment, Exec, TryExec, Icon, Categories, StartupWMClass, MimeType
 *   <name>.png, icons/hicolor/<w>x<h>/apps/     the icon of the settings (`icon`): a .png as it is; of an .ico every image as a PNG (PNG images as they are,
 *                                               the others - BMP - decoded and written as PNG), the largest as <name>.png
 *   icons/hicolor/<w>x<h>/mimetypes/            the icon of each file type the project declares (`fileTypes`), named after its MIME type (text-x-fire.png)
 *   <name>-mime.xml                             the shared-mime-info description of those types (not of the types marked `openWithOnly`)
 * <name> is the file name of the program. Exec, TryExec and Icon name the program and the icon where they were built (absolute paths: a desktop entry has
 * no relative paths) - what installs the program elsewhere writes them anew (spark's file association does: Exec the running spark, Icon the name of
 * the icon it installs into ~/.local/share/icons). StartupWMClass is <name>: the window class (X11) and app_id (Wayland) of fire's windows are the file
 * name of the program (packages/windows/native/fire_display_common.h fire_display_appId), so the desktop finds the entry of a running window.
 * Only for a project (`"desktopEntry": false` turns it off); another target or a console program: nothing is written. */

/* ---- PNG: the size of one, and one written from RGBA ---- */
static bool nbPngSize(const uint8_t* p, size_t n, int* w, int* h) {
    static const uint8_t sig[8] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
    if (n < 24 || memcmp(p, sig, 8) != 0 || memcmp(p + 12, "IHDR", 4) != 0) return false;
    *w = (int)(((uint32_t)p[16] << 24) | ((uint32_t)p[17] << 16) | ((uint32_t)p[18] << 8) | p[19]);
    *h = (int)(((uint32_t)p[20] << 24) | ((uint32_t)p[21] << 16) | ((uint32_t)p[22] << 8) | p[23]);
    return *w > 0 && *h > 0;
}
static void nbPngPut32(FcBuf* b, uint32_t v) { fcBufChar(b, (char)(v >> 24)); fcBufChar(b, (char)(v >> 16)); fcBufChar(b, (char)(v >> 8)); fcBufChar(b, (char)v); }
static void nbPngChunk(FcBuf* b, const char* type, const uint8_t* data, size_t n) {
    uint32_t crc;
    nbPngPut32(b, (uint32_t)n);
    fcBufPut(b, type, 4);
    if (n) fcBufPut(b, (const char*)data, n);
    crc = fire_cmp_crc(0, (const uint8_t*)type, 4);
    crc = fire_cmp_crc(crc, data, n);
    nbPngPut32(b, crc);
}
/* rgba: w*h pixels, top row first; a PNG (8 bit RGBA, filter none, zlib of the deflater of packages/compression) - malloc'd in *out */
static bool nbPngEncode(const uint8_t* rgba, int w, int h, uint8_t** out, size_t* outLen) {
    FcBuf b = {0};
    uint8_t ihdr[13];
    uint8_t* raw;
    uint8_t* packed = NULL;
    size_t rawLen = (size_t)h * ((size_t)w * 4 + 1), packedLen = 0, cap = 0, got;
    uint8_t buf[65536];
    FireDeflate* d;
    int y;
    if (!(d = fire_def_new(FIRE_CMP_ZLIB, 6))) return false;
    raw = (uint8_t*)malloc(rawLen);
    for (y = 0; y < h; y++) {
        raw[(size_t)y * ((size_t)w * 4 + 1)] = 0;
        memcpy(raw + (size_t)y * ((size_t)w * 4 + 1) + 1, rgba + (size_t)y * w * 4, (size_t)w * 4);
    }
    fire_def_write(d, raw, rawLen);
    fire_def_flush(d, 1);
    while ((got = fire_def_read(d, buf, sizeof buf)) > 0) {
        if (packedLen + got > cap) { cap = (packedLen + got) * 2; packed = (uint8_t*)realloc(packed, cap); }
        memcpy(packed + packedLen, buf, got);
        packedLen += got;
    }
    fire_def_free(d);
    free(raw);
    fcBufPut(&b, "\x89PNG\r\n\x1A\n", 8);
    ihdr[0] = (uint8_t)(w >> 24); ihdr[1] = (uint8_t)(w >> 16); ihdr[2] = (uint8_t)(w >> 8); ihdr[3] = (uint8_t)w;
    ihdr[4] = (uint8_t)(h >> 24); ihdr[5] = (uint8_t)(h >> 16); ihdr[6] = (uint8_t)(h >> 8); ihdr[7] = (uint8_t)h;
    ihdr[8] = 8; ihdr[9] = 6; ihdr[10] = 0; ihdr[11] = 0; ihdr[12] = 0;
    nbPngChunk(&b, "IHDR", ihdr, 13);
    nbPngChunk(&b, "IDAT", packed, packedLen);
    nbPngChunk(&b, "IEND", NULL, 0);
    free(packed);
    *out = (uint8_t*)b.p;
    *outLen = b.len;
    return true;
}
/* An image of an .ico that is a DIB (BITMAPINFOHEADER, the colours, the XOR rows and the AND mask, bottom row first; 1, 4, 8, 24 or 32 bits) as RGBA
 * (malloc'd; NULL: not one this reads). */
static uint8_t* nbDibToRgba(const uint8_t* p, size_t n, int* width, int* height) {
    uint32_t hs, comp, colors;
    int32_t w, h2;
    int bits, h, x, y;
    size_t pal, stride, maskStride, xorAt, andAt;
    uint8_t* rgba;
    bool anyAlpha = false;
    if (n < 40) return NULL;
    hs = (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    w = (int32_t)((uint32_t)p[4] | ((uint32_t)p[5] << 8) | ((uint32_t)p[6] << 16) | ((uint32_t)p[7] << 24));
    h2 = (int32_t)((uint32_t)p[8] | ((uint32_t)p[9] << 8) | ((uint32_t)p[10] << 16) | ((uint32_t)p[11] << 24));
    bits = p[14] | (p[15] << 8);
    comp = (uint32_t)p[16] | ((uint32_t)p[17] << 8) | ((uint32_t)p[18] << 16) | ((uint32_t)p[19] << 24);
    colors = (uint32_t)p[32] | ((uint32_t)p[33] << 8) | ((uint32_t)p[34] << 16) | ((uint32_t)p[35] << 24);
    h = h2 / 2;
    if (hs < 40 || hs > n || w <= 0 || w > 1024 || h <= 0 || h > 1024 || comp != 0 || !(bits == 1 || bits == 4 || bits == 8 || bits == 24 || bits == 32)) return NULL;
    if (bits <= 8 && colors == 0) colors = 1u << bits;
    pal = bits <= 8 ? (size_t)colors * 4 : 0;
    stride = (((size_t)w * bits + 31) / 32) * 4;
    maskStride = (((size_t)w + 31) / 32) * 4;
    xorAt = hs + pal;
    andAt = xorAt + stride * h;
    if (andAt > n) return NULL;
    rgba = (uint8_t*)malloc((size_t)w * h * 4);
    for (y = 0; y < h; y++) {
        const uint8_t* row = p + xorAt + stride * (size_t)(h - 1 - y);
        for (x = 0; x < w; x++) {
            uint8_t* o = rgba + ((size_t)y * w + x) * 4;
            if (bits == 32) { o[0] = row[x * 4 + 2]; o[1] = row[x * 4 + 1]; o[2] = row[x * 4]; o[3] = row[x * 4 + 3]; if (o[3]) anyAlpha = true; }
            else if (bits == 24) { o[0] = row[x * 3 + 2]; o[1] = row[x * 3 + 1]; o[2] = row[x * 3]; o[3] = 255; }
            else {
                int index = bits == 8 ? row[x] : bits == 4 ? (row[x / 2] >> (x % 2 ? 0 : 4)) & 15 : (row[x / 8] >> (7 - x % 8)) & 1;
                const uint8_t* c = p + hs + (size_t)index * 4;
                if ((uint32_t)index >= colors) c = p + hs;
                o[0] = c[2]; o[1] = c[1]; o[2] = c[0]; o[3] = 255;
            }
        }
    }
    /* (without alpha of its own: the AND mask says what is transparent) */
    if (!anyAlpha && andAt + maskStride * h <= n)
        for (y = 0; y < h; y++) {
            const uint8_t* row = p + andAt + maskStride * (size_t)(h - 1 - y);
            for (x = 0; x < w; x++) if ((row[x / 8] >> (7 - x % 8)) & 1) rgba[((size_t)y * w + x) * 4 + 3] = 0;
        }
    *width = w;
    *height = h;
    return rgba;
}
/* the images of an icon as PNG: a .png as it is, an .ico each of its images (per size the one with the most bits); NULL: none (*error: why) */
typedef struct NbPngImage { int w, h, bits; uint8_t* data; size_t n; } NbPngImage;
static FcList* nbIconPngs(FcCtx* c, const char* path, const char** error) {
    FcList* out = fcListNew(c);
    *error = NULL;
    if (!nbFileExists(path)) { *error = fcFmt(c, "the icon '%s' was not found", path); return NULL; }
    if (nbEndsWithI(path, ".png")) {
        NbPngImage* x = (NbPngImage*)fcAlloc(c, sizeof *x);
        x->data = fbReadFile(path, &x->n);
        if (!x->data || !nbPngSize(x->data, x->n, &x->w, &x->h)) { free(x->data); *error = fcFmt(c, "'%s' is not a PNG file", path); return NULL; }
        x->bits = 32;
        fcListAdd(c, out, x);
        return out;
    }
    if (nbEndsWithI(path, ".ico")) {
        FcList* images = nbPeReadIconImages(c, path, error);
        int i, k;
        if (!images) return NULL;
        for (i = 0; i < images->count; i++) {
            const NbPeIcon* icon = (const NbPeIcon*)images->items[i];
            NbPngImage x;
            memset(&x, 0, sizeof x);
            if (nbPngSize(icon->data, icon->size, &x.w, &x.h)) {
                x.data = (uint8_t*)malloc(icon->size);
                memcpy(x.data, icon->data, icon->size);
                x.n = icon->size;
                x.bits = 32;
            } else {
                uint8_t* rgba = nbDibToRgba(icon->data, icon->size, &x.w, &x.h);
                bool ok;
                if (!rgba) continue;
                x.bits = icon->data[14] | (icon->data[15] << 8);
                ok = nbPngEncode(rgba, x.w, x.h, &x.data, &x.n);
                free(rgba);
                if (!ok) continue;
            }
            for (k = 0; k < out->count; k++) if (((NbPngImage*)out->items[k])->w == x.w && ((NbPngImage*)out->items[k])->h == x.h) break;
            if (k < out->count) {
                NbPngImage* had = (NbPngImage*)out->items[k];
                if (had->bits >= x.bits) { free(x.data); continue; }
                free(had->data);
                *had = x;
            } else {
                NbPngImage* y = (NbPngImage*)fcAlloc(c, sizeof *y);
                *y = x;
                fcListAdd(c, out, y);
            }
        }
        if (out->count == 0) { *error = fcFmt(c, "'%s' has no image this reads (PNG, or BMP with 1, 4, 8, 24 or 32 bits)", path); return NULL; }
        return out;
    }
    *error = fcFmt(c, "the icon '%s' is no .png or .ico", path);
    return NULL;
}
static void nbIconPngsFree(FcList* l) { int i; for (i = 0; l && i < l->count; i++) free(((NbPngImage*)l->items[i])->data); }

/* ---- the texts of a desktop entry and of the XML ---- */
/* a value of type string/localestring: \ \n \t \r escaped */
static void nbDeskString(FcBuf* out, const char* fc8) {
    const char* p;
    for (p = fc8 ? fc8 : ""; *p; p++) {
        if (*p == '\\') fcBufStr(out, "\\\\");
        else if (*p == '\n') fcBufStr(out, "\\n");
        else if (*p == '\t') fcBufStr(out, "\\t");
        else if (*p == '\r') fcBufStr(out, "\\r");
        else fcBufChar(out, *p);
    }
}
/* an argument of Exec: quoted when it has a reserved character (inside the quotes " ` $ \ with a \), % as %% - then as a string (\ doubled again) */
static const char* nbDeskExecArg(FcCtx* c, const char* arg) {
    FcBuf q = {0};
    const char* p;
    bool quote = false;
    for (p = arg; *p; p++) if (strchr(" \t\n\"'\\><~|&;$*?#()`=", *p)) quote = true;
    fcBufStr(&q, "");
    if (quote) fcBufChar(&q, '"');
    for (p = arg; *p; p++) {
        if (quote && strchr("\"`$\\", *p)) fcBufChar(&q, '\\');
        if (*p == '%') fcBufChar(&q, '%');
        fcBufChar(&q, *p);
    }
    if (quote) fcBufChar(&q, '"');
    return fcBufDone(c, &q);
}
static void nbXmlText(FcBuf* out, const char* fc8) {
    const char* p;
    for (p = fc8 ? fc8 : ""; *p; p++) {
        if (*p == '&') fcBufStr(out, "&amp;");
        else if (*p == '<') fcBufStr(out, "&lt;");
        else if (*p == '>') fcBufStr(out, "&gt;");
        else if (*p == '"') fcBufStr(out, "&quot;");
        else if ((unsigned char)*p < 0x20 && *p != '\t' && *p != '\n') fcBufChar(out, ' ');
        else fcBufChar(out, *p);
    }
}
/* the name of the icon of a MIME type (the default of shared-mime-info: text/x-fire is text-x-fire) */
static const char* nbMimeIconName(FcCtx* c, const char* mime) { return pjReplaceChar(c, mime, '/', '-'); }
static bool nbTargetIsLinux(const FgTarget* target) {
    int i;
    if (streq0(target->name, "linux")) return true;
    for (i = 0; i < target->symbolCount; i++) if (streq0(target->symbols[i], "linux")) return true;
    return false;
}
static const PjProject* pjNbProject(const NbBuild* b);   /* (project/command.c: the project the program is; NULL: none) */
/* the images as icons/hicolor/<w>x<h>/<context>/<name>.png below dir; the largest one's path */
static const char* nbWriteHicolor(FcCtx* c, const char* dir, const char* context, const char* name, FcList* pngs) {
    const char* largest = NULL;
    int i, best = 0;
    for (i = 0; i < pngs->count; i++) {
        const NbPngImage* x = (const NbPngImage*)pngs->items[i];
        const char* file = nbCombine(c, dir, fcFmt(c, "icons/hicolor/%dx%d/%s/%s.png", x->w, x->h, context, name));
        nbWriteBytes(c, file, x->data, x->n);
        if (x->w * x->h > best) { best = x->w * x->h; largest = file; }
    }
    return largest;
}

/* Writes the desktop entry, icons and MIME types of a program with a window built for Linux (see the head of the file); a line of the log says so. */
static void nbDesktopEntry(FcCtx* c, const NbBuild* b, const char* exe, const FcAsmInfo* info, const FgTarget* target, FcBuf* log) {
    const PjProject* p = pjNbProject(b);
    const char* dir = nbDirName(c, exe);
    const char* name = fcBaseName(exe);
    const char* desktop;
    const char* iconFile = NULL;
    FcList* types = p && p->fileTypes ? p->fileTypes : fcListNew(c);
    FcBuf d = {0};
    FcBuf mimeList = {0};
    FcBuf xml = {0};
    int i, k, declared = 0;
    if (!p || !info || !info->gui || !nbTargetIsLinux(target) || p->desktopEntry == 0 || b->dryRun) return;
    if (nbEndsWithI(name, ".exe")) name = fcStrN(c, name, strlen(name) - 4);
    desktop = nbCombine(c, dir, fcFmt(c, "%s.desktop", name));
    /* the icon of the program */
    if (info->iconPath && *info->iconPath) {
        const char* error = NULL;
        FcList* pngs = nbIconPngs(c, info->iconPath, &error);
        if (!pngs) fcBufFmt(log, "Desktop entry: %s - written without an icon.\n", error);
        else {
            const char* largest = nbWriteHicolor(c, dir, "apps", name, pngs);
            iconFile = nbCombine(c, dir, fcFmt(c, "%s.png", name));
            nbCopyFile(c, largest, iconFile);
            nbIconPngsFree(pngs);
        }
    }
    /* the file types: their icons, the MIME description */
    fcBufStr(&mimeList, "");
    fcBufStr(&xml, "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<!-- Generated by forge: the file types of the project (docs/tools/projects.md \"Desktop entry and file types (Linux)\"). -->\n"
        "<mime-info xmlns=\"http://www.freedesktop.org/standards/shared-mime-info\">\n");
    for (i = 0; i < types->count; i++) {
        const PjFileType* t = (const PjFileType*)types->items[i];
        nbDeskString(&mimeList, t->mimeType);
        fcBufChar(&mimeList, ';');
        if (t->openWithOnly) continue;   /* (a type of the system: its icon and description stay the system's) */
        if (t->icon && *t->icon) {
            const char* error = NULL;
            FcList* pngs = nbIconPngs(c, t->icon, &error);
            if (!pngs) fcBufFmt(log, "Desktop entry: the file type %s: %s - no icon.\n", t->mimeType, error);
            else { nbWriteHicolor(c, dir, "mimetypes", nbMimeIconName(c, t->mimeType), pngs); nbIconPngsFree(pngs); }
        }
        declared++;
        fcBufStr(&xml, "  <mime-type type=\"");
        nbXmlText(&xml, t->mimeType);
        fcBufStr(&xml, "\">\n");
        if (t->name && *t->name) { fcBufStr(&xml, "    <comment>"); nbXmlText(&xml, t->name); fcBufStr(&xml, "</comment>\n"); }
        if (t->subClassOf && *t->subClassOf) { fcBufStr(&xml, "    <sub-class-of type=\""); nbXmlText(&xml, t->subClassOf); fcBufStr(&xml, "\"/>\n"); }
        if (t->icon && *t->icon) { fcBufStr(&xml, "    <icon name=\""); nbXmlText(&xml, nbMimeIconName(c, t->mimeType)); fcBufStr(&xml, "\"/>\n"); }
        for (k = 0; k < t->extensions->count; k++) { fcBufStr(&xml, "    <glob pattern=\"*"); nbXmlText(&xml, (const char*)t->extensions->items[k]); fcBufStr(&xml, "\"/>\n"); }
        fcBufStr(&xml, "  </mime-type>\n");
    }
    fcBufStr(&xml, "</mime-info>\n");
    if (declared > 0) nbWriteText(c, nbCombine(c, dir, fcFmt(c, "%s-mime.xml", name)), fcBufDone(c, &xml));
    else { fcBufFree(&xml); remove(nbCombine(c, dir, fcFmt(c, "%s-mime.xml", name))); }
    /* the entry */
    fcBufStr(&d, "[Desktop Entry]\nType=Application\nVersion=1.5\nName=");
    nbDeskString(&d, info->productName && *info->productName ? info->productName : name);
    fcBufChar(&d, '\n');
    if (info->fileDescription && *info->fileDescription) { fcBufStr(&d, "Comment="); nbDeskString(&d, info->fileDescription); fcBufChar(&d, '\n'); }
    fcBufStr(&d, "Exec=");
    nbDeskString(&d, fcFmt(c, "%s%s", nbDeskExecArg(c, exe), types->count > 0 ? " %f" : ""));
    fcBufStr(&d, "\nTryExec=");
    nbDeskString(&d, exe);
    fcBufChar(&d, '\n');
    if (iconFile) { fcBufStr(&d, "Icon="); nbDeskString(&d, iconFile); fcBufChar(&d, '\n'); }
    fcBufStr(&d, "Terminal=false\nCategories=");
    if (p->desktopCategories && p->desktopCategories->count > 0)
        for (i = 0; i < p->desktopCategories->count; i++) { nbDeskString(&d, (const char*)p->desktopCategories->items[i]); fcBufChar(&d, ';'); }
    else fcBufStr(&d, "Utility;");
    fcBufStr(&d, "\nStartupWMClass=");
    nbDeskString(&d, name);
    fcBufChar(&d, '\n');
    if (types->count > 0) { fcBufStr(&d, "MimeType="); fcBufStr(&d, fcBufDone(c, &mimeList)); fcBufChar(&d, '\n'); }
    else fcBufFree(&mimeList);
    nbWriteText(c, desktop, fcBufDone(c, &d));
    fcBufFmt(log, "Desktop entry: %s.desktop%s%s next to the program.\n", name, iconFile ? ", the icon" : "", declared > 0 ? fcFmt(c, ", %s-mime.xml (%d file types)", name, declared) : "");
}

/* ---- Windows: the icons of the file types (build/builder.c nbResourcesFor, build/peres.c nbPeProjectRc) ----
 * Of each type of the project with an icon for Windows (PjFileType.winIcon: its .ico, else its .png): the ID of its icon group (pjFileTypeIconId) and the
 * file - not where the program's own resources give an icon group that ID (ownIds; the log says so). NbPeTypeIcon*, NULL: none. */
static FcList* nbTypeIconsFor(FcCtx* c, const NbBuild* b, FcDict* ownIds, FcBuf* log) {
    const PjProject* p = pjNbProject(b);
    FcList* out;
    int i;
    if (!p || !p->fileTypes || p->fileTypes->count == 0) return NULL;
    out = fcListNew(c);
    for (i = 0; i < p->fileTypes->count; i++) {
        const PjFileType* t = (const PjFileType*)p->fileTypes->items[i];
        int id = pjFileTypeIconId(t, i);
        NbPeTypeIcon* x;
        if (id == 0 || !t->winIcon || !*t->winIcon) continue;
        if (ownIds && fcDictHas(ownIds, fcFmt(c, "%d", id))) {
            fcBufFmt(log, "The Win32 resources of the program have the icon %d: the icon of the file type %s is not written.\n", id, t->mimeType ? t->mimeType : pjFileTypeId(c, t));
            continue;
        }
        x = (NbPeTypeIcon*)fcAlloc(c, sizeof *x);
        x->id = id;
        x->path = t->winIcon;
        x->what = t->mimeType ? t->mimeType : pjFileTypeId(c, t);
        fcListAdd(c, out, x);
    }
    return out;
}
