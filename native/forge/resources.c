/* native/forge/resources.c - the embedded files of a program (docs/stdlib/resources.md): the entries of a linked program, and those of a large file. A file of 1 MB
 * or more is not read into memory: its entry names it, and whoever needs the bytes (the writer of the program file, the packer of the VM, the native build)
 * reads them in pieces of 64 KB. A converted resource (a model: model/command.c) is made in memory and stays there. */

#define FC_RESOURCE_LARGE ((size_t)1 << 20)
#define FC_RESOURCE_MAX   ((size_t)0x7FFFFFFF)   /* (the program file counts in `int`) */
#define FC_RESOURCE_CHUNK 65536

/* the size of a file, -1 when it cannot be read */
static long long fcFileSize(const char* path) {
    struct stat st;
    return stat(path, &st) == 0 && (st.st_mode & S_IFMT) == S_IFREG ? (long long)st.st_size : -1;
}

/* the entry of the file `path` under `name` */
FcResourceEntry* fcResourceEntry(FcCtx* c, const char* path, const char* name) {
    FcResourceEntry* r = (FcResourceEntry*)fcAlloc(c, sizeof *r);
    size_t n = 0;
    uint8_t* data;
    long long size = fcResourceIsConverted(c, path) ? -1 : fcFileSize(path);
    r->name = name;
    if (size > (long long)FC_RESOURCE_MAX)
        fcThrow(c, FC_ERR_LINKER, 0, 0, NULL, fcFmt(c, "The resource '%s' has %lld bytes: a resource has at most %lld (2 GB).", name, size, (long long)FC_RESOURCE_MAX));
    if (size >= (long long)FC_RESOURCE_LARGE) {
        r->file = fcFullPath(c, ".", path);
        r->size = (size_t)size;
        return r;
    }
    data = fcResourceRead(c, path, &n);   /* (a model: its model file) */
    r->data = (uint8_t*)fcAlloc(c, n + 1);
    if (data && n) memcpy((void*)r->data, data, n);
    free(data);
    r->size = n;
    return r;
}
/* the entries of the files the sources name */
void fcResourceEntries(FcCtx* c, FcList* resources) {
    int i;
    for (i = 0; i < c->resourcePaths->count; i++) fcListAdd(c, resources, fcResourceEntry(c, (const char*)c->resourcePaths->items[i], (const char*)c->resourceNames->items[i]));
}

/* The bytes of an entry, piece by piece; `take` false: stop. NULL when all of them came, else why not. */
const char* fcResourceEach(FcCtx* c, const FcResourceEntry* r, bool (*take)(void* to, const uint8_t* data, size_t n), void* to) {
    uint8_t* chunk;
    FILE* f;
    size_t left = r->size;
    const char* problem = NULL;
    if (!r->file) return r->size == 0 || take(to, r->data, r->size) ? NULL : "it cannot be written";
    f = fopen(r->file, "rb");
    if (!f) return fcFmt(c, "the file '%s' of the resource '%s' cannot be read", r->file, r->name);
    chunk = (uint8_t*)malloc(FC_RESOURCE_CHUNK);
    if (!chunk) fbOutOfMemory();
    while (left > 0 && !problem) {
        size_t want = left < FC_RESOURCE_CHUNK ? left : FC_RESOURCE_CHUNK, got = fread(chunk, 1, want, f);
        if (got != want) problem = "";
        else if (!take(to, chunk, got)) problem = "it cannot be written";
        left -= got;
    }
    if (!problem && fread(chunk, 1, 1, f) == 1) problem = "";   /* (longer than when the program was linked) */
    if (problem && !*problem) problem = fcFmt(c, "the file '%s' of the resource '%s' changed while the program was built", r->file, r->name);
    free(chunk);
    fclose(f);
    return problem;
}
static bool fcResourceToBuf(void* to, const uint8_t* data, size_t n) { fcBufPut((FcBuf*)to, (const char*)data, n); return true; }
bool fcResourceToFile(void* to, const uint8_t* data, size_t n) { return fwrite(data, 1, n, (FILE*)to) == n; }
/* the same, with an error for a problem */
void fcResourceEachOrThrow(FcCtx* c, const FcResourceEntry* r, bool (*take)(void* to, const uint8_t* data, size_t n), void* to) {
    const char* problem = fcResourceEach(c, r, take, to);
    if (problem) fcThrow(c, FC_ERR_LINKER, 0, 0, NULL, fcFmt(c, "%c%s.", toupper((unsigned char)*problem), problem + 1));
}
