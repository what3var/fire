/* fire native bridge "scene3d" (C): the natives behind `#import "scene3d"` (docs/graphics/3d.md) - meshes, textures and the renderer that draws them into RGBA pixels. The fire side (Scene,
 * Camera, Object, Light, Texture, Material, Template, Model - fire source) is the same in the VM and in a native build; this file is what its `__S3D...` functions do.
 *
 * This file is the one implementation, in C99 ("language": "c"): the native build puts it into the generated program, and the virtual machine runs it in a shared library built from it
 * (native/abi/fire_pkg_abi.h). The renderer itself is s3d_engine.h (plain C; the software renderer) with its hardware backend s3d_gpu_vk.h (Vulkan, loaded when it is first asked for).
 * Meshes, textures and the scene itself (objects, lights, cameras, materials, scenes: "items") live here and are used by handle - the fire classes are thin, their properties read
 * and write the items, and `Render` draws a scene in one call. The pixels are a byte buffer of the fire program (the camera copies it into its framebuffer with `WriteBytes`).
 *
 * Threads: the package is thread safe (`"threadSafe": true` in the manifest - fire threads call its natives side by side). The tables and the items (everything a
 * handle names, and the users they count) are behind ONE lock of the bridge (g_s3dLock), held for a few instructions by a property and for the snapshot of a
 * picture; the work that takes long holds none: a mesh, a model or a texture is built before it is put into its table (Model.FromArrays on a worker thread
 * holds nobody up), and a picture is drawn from a snapshot (FireS3dShot: the queue of the frame - each object's matrices, surface, mesh and texture -, the
 * lights, the settings, the effects) with no lock of the bridge - the meshes, textures and models of the snapshot are pinned (one user more each) until it is
 * drawn, a texture that is drawn with is changed (SetBump) only after that picture. The hardware backend has its own lock (s3d_gpu_vk.h: one queue, one
 * command buffer); the order is always the bridge's lock first, the backend's second, and what goes on another thread does not wait for the GPU (its copy
 * there goes to a graveyard the next picture empties). A camera draws one picture at a time (`busy`).
 * Camera.RenderAsync draws in a thread of the bridge's own (one for all cameras, started with the first such picture): the snapshot is taken in the caller,
 * the picture goes into memory of the snapshot, and RenderEnd (Camera.WaitRender) waits for it and copies it into the camera's buffer - the framebuffer is only
 * ever written by the program's thread. Without threads (a target that has none) RenderBegin draws at once: the same pictures, only not side by side. */
#ifndef FIRE_BRIDGE_SCENE3D_H
#define FIRE_BRIDGE_SCENE3D_H

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

/* (a package puts its files into one source, the engine first: then it is there already) */
#ifndef FIRE_S3D_ENGINE_H
#include "s3d_engine.h"
#endif
#ifndef FIRE_S3D_LEAN_H
#include "s3d_lean.h"
#endif
#ifndef FIRE_S3D_MODEL_H
#include "s3d_model.h"
#endif
#ifndef FIRE_S3D_EFFECTS_H
#include "s3d_effects.h"
#endif
#ifndef FIRE_S3D_SIMPLIFY_H
#include "s3d_simplify.h"
#endif
#ifndef FIRE_S3D_PHYSICS_H
#include "s3d_physics.h"
#endif

/* ---- the tables: slot 0 is never used (handle 0 is "none"), a free slot is used again ---- */
typedef struct FireS3dTable { void** items; s3d_size count, cap; } FireS3dTable;
static FireS3dTable g_s3dMeshes, g_s3dTextures, g_s3dModels;
/* The lock of the tables and the items (see "Threads" above) and the signal of a picture that is done (its pins given back, a RenderAsync picture ready). */
static S3dMutex g_s3dLock = S3D_MUTEX_INIT;
static S3dCond g_s3dDone = S3D_COND_INIT;
static void fire_s3d_lock(void) { s3d_mutexLock(&g_s3dLock); }
static void fire_s3d_unlock(void) { s3d_mutexUnlock(&g_s3dLock); }

static void* fire_s3d_find(FireS3dTable* t, Value h) {
    int64_t i = h.i;
    if (i <= 0 || (s3d_size)i >= t->count) return NULL;
    return t->items[i];
}

/* The handle of `item` (0 when the memory is gone: the caller frees the item then). */
static int64_t fire_s3d_add(FireS3dTable* t, void* item) {
    s3d_size i;
    if (item == NULL) return 0;
    for (i = 1; i < t->count; i++)
        if (t->items[i] == NULL) { t->items[i] = item; return (int64_t)i; }
    if (t->count == 0) {
        if (!S3D_GROW(t->items, t->cap, 1)) return 0;
        t->items[0] = NULL;
        t->count = 1;
    }
    if (!S3D_GROW(t->items, t->cap, t->count + 1)) return 0;
    t->items[t->count] = item;
    return (int64_t)t->count++;
}


static Value fire_s3d_meshHandle(S3dMesh* m) {
    int64_t h = fire_s3d_add(&g_s3dMeshes, m);
    if (h == 0) s3d_meshFree(m);
    return Int(h);
}

/* The numbers of a mesh (Model.FromArrays): an array - a typed one is read in place (`float[32] p[]`: the floats as they are), nothing is unpacked -, or a byte
 * buffer of float32 numbers (the indices: uint32), little endian like glTF. The count of numbers; -1 for anything else. */
static int64_t fire_s3d_len(Value v) {
    if (v.kind == K_Array) return (int64_t)arrOf(v)->length;
    if (v.kind == K_Buffer && bufIsBytes(bufOf(v))) return (int64_t)(bufOf(v)->length / 4u);
    return -1;
}
static uint32_t fire_s3d_le32(Value v, uint32_t i) {
    const uint8_t* b = bufOf(v)->data + (size_t)i * 4u;
    return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}
static float fire_s3d_num(Value v, uint32_t i) {
    Arr* a;
    if (v.kind == K_Buffer) { uint32_t u = fire_s3d_le32(v, i); float f; memcpy(&f, &u, sizeof f); return f; }
    a = arrOf(v);
    if (a->typed && a->typed->packed && a->typed->elem == E_F32) return ((const float*)a->typed->data)[i];
    return (float)toR(arrElemGet(a, i));
}
static int64_t fire_s3d_index(Value v, uint32_t i) {
    Value e;
    if (v.kind == K_Buffer) return (int64_t)fire_s3d_le32(v, i);
    e = arrElemGet(arrOf(v), i);
    return e.kind == K_Int ? (int64_t)e.i : e.kind == K_Float && e.f == (Real)(int64_t)e.f ? (int64_t)e.f : -1;
}

/* Mesh from three arrays or float32 buffers: positions (x, y, z per vertex), texture coordinates (u, v per vertex; may be empty) and indices (three per triangle).
 * NULL on bad data. (Built without the lock: the mesh is nobody's yet - Model.FromArrays on a worker thread holds nobody up.) */
static S3dMesh* fire_s3d_meshBuild(Value positions, Value uvs, Value indices) {
    int64_t pn = fire_s3d_len(positions), tn = fire_s3d_len(uvs), xn = fire_s3d_len(indices);
    uint32_t vertices, i;
    S3dMesh* mesh;
    if (pn <= 0 || pn % 3 != 0 || tn < 0 || xn <= 0 || xn % 3 != 0 || pn > 0x7FFFFFFF || xn > 0x7FFFFFFF) return NULL;
    vertices = (uint32_t)(pn / 3);
    if (tn != 0 && tn != (int64_t)vertices * 2) return NULL;
    mesh = s3d_meshNew();
    if (mesh == NULL) return NULL;
    if (!S3D_GROW(mesh->pos, mesh->posCap, (s3d_size)pn) || !S3D_GROW(mesh->uv, mesh->uvCap, (s3d_size)vertices * 2) || !S3D_GROW(mesh->idx, mesh->idxCap, (s3d_size)xn)) { s3d_meshFree(mesh); return NULL; }
    for (i = 0; i < (uint32_t)pn; i++) mesh->pos[i] = fire_s3d_num(positions, i);
    mesh->posN = (s3d_size)pn;
    for (i = 0; i < vertices * 2; i++) mesh->uv[i] = tn != 0 ? fire_s3d_num(uvs, i) : 0.0f;
    mesh->uvN = (s3d_size)vertices * 2;
    for (i = 0; i < (uint32_t)xn; i++) {
        int64_t k = fire_s3d_index(indices, i);
        if (k < 0 || (uint64_t)k >= vertices) { s3d_meshFree(mesh); return NULL; }
        mesh->idx[i] = (uint32_t)k;
    }
    mesh->idxN = (s3d_size)xn;
    if (!s3d_meshFinish(mesh)) { s3d_meshFree(mesh); return NULL; }
    return mesh;
}
/* (the natives: the mesh into its table under the lock - a few instructions) */
static Value fire_s3d_lockedMesh(S3dMesh* m) {
    Value r;
    if (m == NULL) return Int(0);
    fire_s3d_lock();
    r = fire_s3d_meshHandle(m);
    fire_s3d_unlock();
    return r;
}
static Value fire_s3dL_MeshNew(Value positions, Value uvs, Value indices) { return fire_s3d_lockedMesh(fire_s3d_meshBuild(positions, uvs, indices)); }

/* A template mesh: 0 box, 1 sphere, 2 cylinder, 3 cone, 4 plane, 5 quad; `detail` is the number of segments around. */
static S3dMesh* fire_s3d_templateBuild(Value kind, Value detail) { return kind.i < 0 || kind.i > 5 ? NULL : s3d_makeTemplate((int)kind.i, (int)detail.i); }
static Value fire_s3d_MeshTemplate(Value kind, Value detail) {
    S3dMesh* m = fire_s3d_templateBuild(kind, detail);
    return m ? fire_s3d_meshHandle(m) : Int(0);
}
static Value fire_s3dL_MeshTemplate(Value kind, Value detail) { return fire_s3d_lockedMesh(fire_s3d_templateBuild(kind, detail)); }

/* A mesh from the text of a Wavefront OBJ file; 0 when there is nothing usable in it. */
static Value fire_s3dL_MeshFromObj(Value text) {
    const Str* s;
    char* ascii;
    FireLen i;
    S3dMesh* m;
    if (text.kind != K_String) return Int(0);
    s = strOf(text);
    ascii = (char*)S3D_MALLOC(blockSize(1, s->length, 1));
    if (ascii == NULL) return Int(0);
    for (i = 0; i < s->length; i++) ascii[i] = s->data[i] < 128 ? (char)s->data[i] : '?';
    ascii[s->length] = 0;
    m = s3d_parseObj(ascii, (s3d_size)s->length);
    S3D_FREE(ascii);
    return fire_s3d_lockedMesh(m);
}

/* Another user of the mesh (an object that shares the mesh of a model): the mesh lives until every user has released it. */
static Value fire_s3d_MeshRetain(Value h) {
    S3dMesh* m = (S3dMesh*)fire_s3d_find(&g_s3dMeshes, h);
    if (m) m->refs++;
    return Bool(m != NULL);
}

static Value fire_s3d_MeshFree(Value h) {
    S3dMesh* m = (S3dMesh*)fire_s3d_find(&g_s3dMeshes, h);
    if (m && --m->refs <= 0) { s3d_meshFree(m); g_s3dMeshes.items[h.i] = NULL; }
    return Bool(true);
}

static Value fire_s3d_MeshTriangleCount(Value h) {
    S3dMesh* m = (S3dMesh*)fire_s3d_find(&g_s3dMeshes, h);
    return Int(m ? (int64_t)(m->idxN / 3) : 0);
}

/* A new texture into its table (made and looked at before, without the lock: it is nobody's yet). */
static Value fire_s3d_lockedTexture(S3dTexture* t) {
    int64_t h;
    if (t == NULL) return Int(0);
    s3d_texPrepare(t);
    t->refs = 1;
    t->strength = 1.0f;
#ifndef S3D_MIPS_ASKED
    t->mipOn = 1;   /* (a small machine: only when the program asks for them) */
#endif
    fire_s3d_lock();
    h = fire_s3d_add(&g_s3dTextures, t);
    fire_s3d_unlock();
    if (h == 0) s3d_texFree(t);
    return Int(h);
}

/* A texture from `width * height * 4` bytes (R, G, B, A); copied. Returns the handle, 0 on bad data. */
static Value fire_s3dL_TexNew(Value width, Value height, Value buffer) {
    s3d_size n;
    S3dTexture* tex;
    FireBytes in;
    if (!bytesArg(buffer, "Scene3D.Texture", &in)) return Undef();
    if (width.i <= 0 || height.i <= 0 || width.i > 16384 || height.i > 16384) return Int(0);
    n = (s3d_size)width.i * (s3d_size)height.i * 4;
    if ((s3d_size)in.length < n) return Int(0);
    tex = (S3dTexture*)s3d_calloc(1, sizeof(S3dTexture));
    if (tex == NULL) return Int(0);
    tex->rgba = (uint8_t*)S3D_MALLOC(n);
    if (tex->rgba == NULL) { S3D_FREE(tex); return Int(0); }
    tex->w = (int)width.i; tex->h = (int)height.i;
    S3D_COPY(tex->rgba, in.data, n);
    return fire_s3d_lockedTexture(tex);
}

/* A checker board of `cells` x `cells` squares in two colours (0xAABBGGRR), in a picture of `size` x `size` pixels. */
static Value fire_s3dL_TexChecker(Value size, Value cells, Value colorA, Value colorB) {
    S3dTexture* tex;
    int n, x, y;
    if (size.i <= 0 || size.i > 4096 || cells.i <= 0 || cells.i > size.i) return Int(0);
    tex = (S3dTexture*)s3d_calloc(1, sizeof(S3dTexture));
    if (tex == NULL) return Int(0);
    n = (int)size.i;
    tex->w = tex->h = n;
    tex->rgba = (uint8_t*)S3D_MALLOC((s3d_size)n * (s3d_size)n * 4);
    if (tex->rgba == NULL) { S3D_FREE(tex); return Int(0); }
    for (y = 0; y < n; y++)
        for (x = 0; x < n; x++) {
            uint32_t c = ((x * cells.i / n + y * cells.i / n) & 1) ? (uint32_t)colorB.i : (uint32_t)colorA.i;
            uint8_t* p = &tex->rgba[((s3d_size)y * (s3d_size)n + (s3d_size)x) * 4];
            p[0] = (uint8_t)(c & 255); p[1] = (uint8_t)((c >> 8) & 255); p[2] = (uint8_t)((c >> 16) & 255); p[3] = (uint8_t)((c >> 24) & 255);
        }
    return fire_s3d_lockedTexture(tex);
}

/* A texture whose texels or bump map change: after the pictures that are drawn with it now (the lock held; it is given back while they are waited for).
 * NULL: the handle is gone (meanwhile). */
static S3dTexture* fire_s3d_texToChange(Value h) {
    S3dTexture* t;
    while ((t = (S3dTexture*)fire_s3d_find(&g_s3dTextures, h)) != NULL && t->busy > 0) s3d_condWait(&g_s3dDone, &g_s3dLock);
    return t;
}
/* Gives a texture a bump map made from its own brightness. */
static Value fire_s3d_TexBumpAuto(Value h) {
    S3dTexture* t = fire_s3d_texToChange(h);
    return Bool(t != NULL && s3d_texBumpFromColors(t));
}

/* Gives a texture a bump map from a picture: `channels` bytes per pixel (1: heights; 3 or 4: colours, whose brightness is the height); the picture is scaled to the texture. */
static Value fire_s3dL_TexBump(Value h, Value width, Value height, Value channels, Value buffer) {
    S3dTexture* t;
    FireBytes in;
    int ok;
    if (!bytesArg(buffer, "Scene3D.Texture.SetBump", &in)) return Undef();
    if (width.i <= 0 || height.i <= 0 || width.i > 16384 || height.i > 16384 || (channels.i != 1 && channels.i != 3 && channels.i != 4)) return Bool(false);
    if ((s3d_size)in.length < (s3d_size)width.i * (s3d_size)height.i * (s3d_size)channels.i) return Bool(false);
    fire_s3d_lock();
    t = fire_s3d_texToChange(h);
    ok = t != NULL && s3d_texSetBump(t, in.data, (int)width.i, (int)height.i, (int)channels.i) != 0;
    fire_s3d_unlock();
    return Bool(ok);
}

/* Takes the bump map away again. */
static Value fire_s3d_TexBumpClear(Value h) {
    S3dTexture* t = fire_s3d_texToChange(h);
    if (!t) return Bool(false);
    s3d_texClearBump(t);
    return Bool(true);
}

/* A user of the texture lets go of it (its fire object, or an object that showed it): it goes with the last one. */
static void fire_s3d_texRelease(int64_t h) {
    S3dTexture* t = h > 0 && (s3d_size)h < g_s3dTextures.count ? (S3dTexture*)g_s3dTextures.items[h] : NULL;
    if (t && --t->refs <= 0) { s3d_texFree(t); g_s3dTextures.items[h] = NULL; }
}
static Value fire_s3d_TexFree(Value h) { fire_s3d_texRelease(h.i); return Bool(true); }

/* Whether the texture has a bump map; its strength (Texture.BumpStrength). */
static Value fire_s3d_TexHasBump(Value h) {
    S3dTexture* t = (S3dTexture*)fire_s3d_find(&g_s3dTextures, h);
    return Bool(t != NULL && t->bump != NULL);
}
static Value fire_s3d_TexStrength(Value h) {
    S3dTexture* t = (S3dTexture*)fire_s3d_find(&g_s3dTextures, h);
    return Float(t ? (Real)t->strength : (Real)1);
}
static Value fire_s3d_TexSetStrength(Value h, Value v) {
    S3dTexture* t = (S3dTexture*)fire_s3d_find(&g_s3dTextures, h);
    if (t) t->strength = (float)toR(v);
    return Bool(t != NULL);
}
/* How the colours are read between the texels (Texture.Filter: S3D_FILTER_*). */
static Value fire_s3d_TexFilter(Value h) {
    S3dTexture* t = (S3dTexture*)fire_s3d_find(&g_s3dTextures, h);
    return Int(t ? (int64_t)t->filter : 0);
}
static Value fire_s3d_TexSetFilter(Value h, Value v) {
    S3dTexture* t = (S3dTexture*)fire_s3d_find(&g_s3dTextures, h);
    if (t && v.i >= S3D_FILTER_BILINEAR && v.i <= S3D_FILTER_SHARP) t->filter = (int)v.i;
    return Bool(t != NULL);
}

/* Texture.Mipmaps */
static bool fire_s3d_TexMips(int32_t h) { S3dTexture* t = (S3dTexture*)fire_s3d_find(&g_s3dTextures, Int(h)); return t != NULL && t->mipOn; }
static bool fire_s3d_TexSetMips(int32_t h, bool on) {
    S3dTexture* t = (S3dTexture*)fire_s3d_find(&g_s3dTextures, Int(h));
    if (t) t->mipOn = on;
#ifdef S3D_MIPS_ASKED
    if (on) g_s3dMipsMake = s3d_texMipsMake;
#endif
    return t != NULL;
}

/* ---- the scene: objects, lights, cameras, materials and scenes live here as items (the fire objects hold their handles) --------------------------------------------------------
 * An item is a block of numbers (`f`: floats, `n`: integers and flags; the slots are listed below and in the prelude) and what its kind needs besides. The properties of the fire
 * classes read and write the slots; Render draws a scene in one call: the objects, lights and settings are taken from here, nothing is put together in fire for every picture.
 * An item lives while someone uses it: its fire object (until its destructor: FIRE_S3D_ITEM_ALIVE is cleared, a scene skips it), the scenes it is in, the objects that use a
 * material. A mesh and a texture are counted the same way (an object that shows them is a user). */
enum { FIRE_S3D_OBJECT = 1, FIRE_S3D_LIGHT = 2, FIRE_S3D_CAMERA = 3, FIRE_S3D_SCENE = 4, FIRE_S3D_MATERIAL = 5 };
#define FIRE_S3D_FLOATS 28
#define FIRE_S3D_INTS 10

/* object: f = x, y, z, rotation x, y, z, scale x, y, z, anchor x, y, z, texture x, y, width, height, rotation, opacity, alpha cutoff, spin x, y, z (rad/s),
 *             texture scroll x, y (m/s: Advance moves them on), the strength of the emission map, reflectivity;
 *         n = colour, visible, two sided, lit, casts shadows, receives shadows, layers, billboard, keep the mesh coordinates (the pivot is the origin of the mesh),
 *             background (a backdrop: drawn first, without depth and fog - S3dSurface.background) */
enum { OF_PX = 0, OF_RX = 3, OF_SX = 6, OF_AX = 9, OF_TX = 12, OF_TY, OF_TW, OF_TH, OF_TROT, OF_OPACITY, OF_CUTOFF, OF_SPIN, OF_SCROLL = OF_SPIN + 3, OF_GLOW = OF_SCROLL + 2, OF_REFLECT };
enum { ON_COLOR = 0, ON_VISIBLE, ON_TWOSIDED, ON_LIT, ON_CAST, ON_RECEIVE, ON_LAYERS, ON_BILLBOARD, ON_KEEPCOORDS, ON_BACKGROUND };
/* light: f = intensity, x, y, z, direction x, y, z, range, cutoff (a point light lights nothing beyond it; 0: no end); n = kind, colour, enabled, casts shadows, layers */
enum { LF_INTENSITY = 0, LF_X, LF_Y, LF_Z, LF_DX, LF_DY, LF_DZ, LF_RANGE, LF_CUTOFF };
enum { LN_KIND = 0, LN_COLOR, LN_ENABLED, LN_CAST, LN_LAYERS };
/* camera: f = x, y, z, rotation x, y, z, field of view, near, far; n = background, direct drawing (and what the last picture says, see CN_*) */
enum { CF_X = 0, CF_RX = 3, CF_FOV = 6, CF_NEAR, CF_FAR };
enum { CN_BACKGROUND = 0, CN_DIRECT, CN_LAST, CN_DRAWN, CN_CULLED };   /* (CN_LAST: who drew the last picture - 0 software, 1 GPU, 2 GPU into the windows, 3 the lean renderer;
                                                                          CN_DRAWN, CN_CULLED: the objects it drew, and the ones that were outside the view) */
/* scene: f = ambient intensity, fog start, fog end, tint amount, gravity (m/s^2, down); n = ambient colour, shadows, shadow resolution, threads, renderer, fog colour, tint colour,
 *        light culling (the point lights with an end are culled per tile: Scene.LightCulling) */
enum { SF_AMBIENT = 0, SF_FOGSTART, SF_FOGEND, SF_TINT, SF_GRAVITY };
enum { SN_AMBIENT = 0, SN_SHADOWS, SN_SHADOWRES, SN_THREADS, SN_RENDERER, SN_FOGCOLOR, SN_TINTCOLOR, SN_CULLING };
/* material: f = specular, shininess; n = smooth, two sided, emissive */
enum { MN_SMOOTH = 0, MN_TWOSIDED, MN_EMISSIVE };

/* A coarser mesh for an object: from this distance to the camera on (0: nothing is drawn there). */
typedef struct FireS3dLod { Real from; int64_t mesh; } FireS3dLod;
/* What only some objects have: a parent they go along with, parts that go along with them (Object.Parent). `base`: the scale of the parent when the part was attached - the part
 * keeps its meters, only what the parent grows after that makes it grow. Coarser meshes for the distance (Object.AddLod), the near ones first; `lodNow`: the one the last picture
 * took (0: the object's own mesh). */
typedef struct FireS3dMore {
    int64_t parent; int parts;
    Real base[3];
    FireS3dLod* lods; s3d_size lodCap; int lodN, lodNow;
} FireS3dMore;
typedef struct FireS3dItem {
    int kind, refs, alive;
    Real f[FIRE_S3D_FLOATS];
    int64_t n[FIRE_S3D_INTS];
    int64_t mesh, tex, mat;          /* object: the handles it uses (it is one of their users) */
    int64_t glow;                    /* object: its emission map (Object.EmissiveTexture), a texture it is one of the users of */
    S3dMesh* tris; int trisDirty;    /* object: the triangles of AddTriangle (made into its mesh when it is needed) */
    S3dFrame* frame; int directOn;   /* camera: its depth buffer and queue; whether it draws straight into the windows */
    S3dLean* lean;                   /* camera: the lean renderer (RenderMode.Fast) */
    int64_t* objects; s3d_size objectN, objectCap;   /* scene: its objects and lights, in the order they were added */
    int64_t* lights; s3d_size lightN, lightCap;
    float* terrain; int tCols, tRows, tHard; float tCell, tStep;   /* object, a terrain: its heights (in steps), cells, how it is built */
    int64_t model; int clip, playing, loop; Real time;             /* object of a model: the model (it is one of its users), the clip that plays and its time */
    S3dEmitter* emitter;                                           /* object, an emitter: its particles (scene3d.effects) */
    S3dBody* body; Real acc;                                       /* object: its body (scene3d.physics); scene: the time not yet stepped */
    struct FireS3dJointRec* joints; s3d_size jointN, jointCap;     /* scene: its joints (scene3d.physics) */
    struct FireS3dShot* shot; int busy;                            /* camera: its RenderAsync picture (drawn now or done, until RenderEnd takes it); a picture of it is drawn now */
    uint8_t* spare; s3d_size spareCap;                             /* camera: the memory of a picture that was taken (the next RenderAsync draws into it) */
    FireS3dMore* more;                                             /* object: what only some have (made when it is first used), or NULL */
} FireS3dItem;
/* a joint as the scene keeps it: the objects by their handles (b 0: lb is a point of the world) */
typedef struct FireS3dJointRec { int kind, alive; int64_t a, b; S3dVec3 la, lb; float length, stiffness, damping; } FireS3dJointRec;
/* the physics, once a body is made (so that a program without one carries none of it): a scene's step, a body's end */
static void (*g_s3dPhysics)(FireS3dItem* scene, Real dt);
static void (*g_s3dBodyFree)(S3dBody* body);
/* the effects, once the program asks for them (an emitter, scene.Fog / Tint): the emitters' steps and ends, the effects of a picture - a program without
 * them carries none of their code */
static void (*g_s3dEmitterAdvance)(S3dEmitter* e, S3dVec3 origin, float dt);
static void (*g_s3dEmitterFree)(S3dEmitter* e);
static int (*g_s3dFxOf)(const FireS3dItem* s, const S3dCamera* cam, int w, int h, S3dFx* fx);
static void (*g_s3dLeanFx)(void* ctx, S3dLean* L, int top, int rows);
static void (*g_s3dFxApply)(const S3dFxTarget* t, S3dFx* fx);
static void fire_s3d_effectsOn(void);
/* the hierarchy, once an object gets a parent: the place of a part in the world (into what the renderer takes), and its parts let go when an object ends */
static int (*g_s3dPlaceOf)(const FireS3dItem* o, S3dMat4* frame);
static void (*g_s3dPartsGo)(int64_t h);
/* the coarser meshes, once an object has some: 1 the object is drawn with `*mesh` (NULL: not at all), 0 it is drawn as it is; and their end */
static int (*g_s3dLodOf)(FireS3dItem* o, const S3dCamera* cam, const S3dObjectParams* op, const S3dSurface* s, S3dMesh** mesh);
static void (*g_s3dLodsGo)(FireS3dMore* more);
static FireS3dTable g_s3dItems;

static FireS3dItem* fire_s3d_itemAt(int64_t h, int kind) {
    FireS3dItem* it = h > 0 && (s3d_size)h < g_s3dItems.count ? (FireS3dItem*)g_s3dItems.items[h] : NULL;
    return it && (kind == 0 || it->kind == kind) ? it : NULL;
}
static void fire_s3d_meshRelease(int64_t h) {
    S3dMesh* m = h > 0 && (s3d_size)h < g_s3dMeshes.count ? (S3dMesh*)g_s3dMeshes.items[h] : NULL;
    if (m && --m->refs <= 0) { s3d_meshFree(m); g_s3dMeshes.items[h] = NULL; }
}
static void fire_s3d_modelRelease(int64_t h) {
    S3dModel* m = h > 0 && (s3d_size)h < g_s3dModels.count ? (S3dModel*)g_s3dModels.items[h] : NULL;
    if (m && --m->refs <= 0) { s3d_modelFree(m); g_s3dModels.items[h] = NULL; }
}
static void fire_s3d_itemRelease(int64_t h);
static void fire_s3d_shotFree(struct FireS3dShot* sh);
static void fire_s3d_itemDestroy(int64_t h, FireS3dItem* it) {
    s3d_size i;
    g_s3dItems.items[h] = NULL;
    if (it->shot) fire_s3d_shotFree(it->shot);   /* (a picture nobody took: it was drawn - a picture that is drawn holds its camera) */
    S3D_FREE(it->spare);
    fire_s3d_meshRelease(it->mesh);
    fire_s3d_texRelease(it->tex);
    fire_s3d_texRelease(it->glow);
    if (it->mat) fire_s3d_itemRelease(it->mat);
    if (it->tris) s3d_meshFree(it->tris);
#ifndef FIRE_S3D_LEAN_ONLY
    if (it->frame) s3d_frameFree(it->frame);
#endif
    if (it->lean) s3d_leanFree(it->lean);
    for (i = 0; i < it->objectN; i++) fire_s3d_itemRelease(it->objects[i]);
    for (i = 0; i < it->lightN; i++) fire_s3d_itemRelease(it->lights[i]);
    S3D_FREE(it->objects); S3D_FREE(it->lights); S3D_FREE(it->terrain);
    fire_s3d_modelRelease(it->model);
    if (it->emitter && g_s3dEmitterFree) g_s3dEmitterFree(it->emitter);
    S3D_FREE(it->joints);
    if (it->body && g_s3dBodyFree) g_s3dBodyFree(it->body);
    if (it->more) {
        FireS3dItem* p = fire_s3d_itemAt(it->more->parent, FIRE_S3D_OBJECT);
        if (p && p->more) p->more->parts--;
        if (g_s3dLodsGo) g_s3dLodsGo(it->more);
        S3D_FREE(it->more);
    }
    S3D_FREE(it);
}
static void fire_s3d_itemRelease(int64_t h) {
    FireS3dItem* it = fire_s3d_itemAt(h, 0);
    if (it && --it->refs <= 0) fire_s3d_itemDestroy(h, it);
}

/* A new item of a kind (FIRE_S3D_*) with the defaults of its fire class; 0 when the memory is gone. */
static Value fire_s3d_New(Value kind) {
    FireS3dItem* it;
    int64_t h;
    if (kind.i < FIRE_S3D_OBJECT || kind.i > FIRE_S3D_MATERIAL) return Int(0);
    it = (FireS3dItem*)s3d_calloc(1, sizeof(FireS3dItem));
    if (it == NULL) return Int(0);
    it->kind = (int)kind.i; it->refs = 1; it->alive = 1;
    switch (it->kind) {
        case FIRE_S3D_OBJECT:
            it->f[OF_SX] = it->f[OF_SX + 1] = it->f[OF_SX + 2] = 1;
            it->f[OF_AX] = it->f[OF_AX + 1] = it->f[OF_AX + 2] = (Real)0.5;
            it->f[OF_OPACITY] = 1; it->f[OF_GLOW] = 1;
            it->n[ON_COLOR] = 4291611852LL; it->n[ON_VISIBLE] = 1; it->n[ON_LIT] = 1; it->n[ON_CAST] = 1; it->n[ON_RECEIVE] = 1; it->n[ON_LAYERS] = 16777215;
            break;
        case FIRE_S3D_LIGHT:
            it->f[LF_INTENSITY] = 1; it->f[LF_Y] = 2; it->f[LF_DX] = (Real)-0.5; it->f[LF_DY] = -1; it->f[LF_DZ] = (Real)-0.5; it->f[LF_RANGE] = 10;
            it->n[LN_KIND] = S3D_LIGHT_POINT; it->n[LN_COLOR] = 4294967295LL; it->n[LN_ENABLED] = 1; it->n[LN_CAST] = 1; it->n[LN_LAYERS] = 16777215;
            break;
        case FIRE_S3D_CAMERA:
            it->f[CF_FOV] = (Real)1.0471975511965976; it->f[CF_NEAR] = (Real)0.1; it->f[CF_FAR] = 500;
            it->n[CN_BACKGROUND] = 4282198552LL;
            break;
        case FIRE_S3D_SCENE:
            it->f[0] = (Real)0.25;
            it->n[SN_AMBIENT] = 4294967295LL; it->n[SN_SHADOWS] = 1; it->n[SN_SHADOWRES] = 1024; it->n[SN_FOGCOLOR] = 4290822336LL; it->n[SN_TINTCOLOR] = 4278190080LL;
            it->n[SN_CULLING] = 1;
            it->f[SF_GRAVITY] = (Real)9.81;
            break;
        default:   /* material */
            it->f[1] = 32; it->n[MN_SMOOTH] = 1;
            break;
    }
    h = fire_s3d_add(&g_s3dItems, it);
    if (h == 0) S3D_FREE(it);
    return Int(h);
}

/* The fire object is gone: the item is no longer drawn, and it goes when nobody else uses it. */
static Value fire_s3d_Free(Value h) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, 0);
    if (it) {
        if (it->more && it->more->parts > 0 && g_s3dPartsGo) g_s3dPartsGo(h.i);   /* (they stay where they are, without a parent) */
        it->alive = 0; fire_s3d_itemRelease(h.i);
    }
    return Bool(true);
}

/* (typed natives, "parameters" in the manifest: the hot getters and setters of the prelude take and give C numbers - docs/packages/README.md "Typed functions") */
static Real fire_s3d_GetF(int32_t h, int32_t slot) {
    FireS3dItem* it = fire_s3d_itemAt(h, 0);
    return it && slot >= 0 && slot < FIRE_S3D_FLOATS ? it->f[slot] : (Real)0;
}
static bool fire_s3d_SetF(int32_t h, int32_t slot, Real v) {
    FireS3dItem* it = fire_s3d_itemAt(h, 0);
    if (!it || slot < 0 || slot >= FIRE_S3D_FLOATS) return false;
    it->f[slot] = v;
    return true;
}
/* Three slots at once (a position, a rotation, ...); `add`: added to them. */
static bool fire_s3d_SetF3(int32_t h, int32_t slot, Real x, Real y, Real z, bool add) {
    FireS3dItem* it = fire_s3d_itemAt(h, 0);
    if (!it || slot < 0 || slot + 3 > FIRE_S3D_FLOATS) return false;
    if (add) { it->f[slot] = it->f[slot] + x; it->f[slot + 1] = it->f[slot + 1] + y; it->f[slot + 2] = it->f[slot + 2] + z; }
    else { it->f[slot] = x; it->f[slot + 1] = y; it->f[slot + 2] = z; }
    return true;
}
static int64_t fire_s3d_GetI(int32_t h, int32_t slot) {
    FireS3dItem* it = fire_s3d_itemAt(h, 0);
    return it && slot >= 0 && slot < FIRE_S3D_INTS ? it->n[slot] : 0;
}
static bool fire_s3d_GetB(int32_t h, int32_t slot) {
    FireS3dItem* it = fire_s3d_itemAt(h, 0);
    return it && slot >= 0 && slot < FIRE_S3D_INTS && it->n[slot] != 0;
}
static bool fire_s3d_SetI(int32_t h, int32_t slot, int64_t v) {
    FireS3dItem* it = fire_s3d_itemAt(h, 0);
    if (!it || slot < 0 || slot >= FIRE_S3D_INTS) return false;
    it->n[slot] = v;
    return true;
}

/* ---- objects ---- */
/* Where an object is in the world: its position, or - a part - what its parents make of it. */
static S3dVec3 fire_s3d_placeOf(const FireS3dItem* o) {
    S3dMat4 m;
    if (g_s3dPlaceOf && g_s3dPlaceOf(o, &m)) return s3d_v3(S3D_AT(m, 0, 3), S3D_AT(m, 1, 3), S3D_AT(m, 2, 3));
    return s3d_v3((float)o->f[OF_PX], (float)o->f[OF_PX + 1], (float)o->f[OF_PX + 2]);
}
/* Whether an object is drawn: it is there and visible, and so are the ones it is a part of. */
static int fire_s3d_shown(const FireS3dItem* o) {
    if (o == NULL || !o->alive) return 0;
    while (o->n[ON_VISIBLE]) {
        if (o->more == NULL || o->more->parent == 0) return 1;
        if ((o = fire_s3d_itemAt(o->more->parent, FIRE_S3D_OBJECT)) == NULL) return 1;
    }
    return 0;
}
/* What an object has besides (made when it is first asked for); NULL: no object, no memory. */
static FireS3dMore* fire_s3d_moreOf(FireS3dItem* o) {
    if (o != NULL && o->more == NULL) o->more = (FireS3dMore*)s3d_calloc(1, sizeof(FireS3dMore));
    return o ? o->more : NULL;
}

/* ---- parts (Object.Parent) ---- */
/* The frame of an object in the world: where its position is and how it is turned (and what the growth of its parents makes of its size), without its own scale. A part: 1, and the
 * chain of its parents is walked; an object without a parent: 0 (`frame` untouched) - `any`: its frame all the same. */
static int fire_s3d_frameOf(const FireS3dItem* o, S3dMat4* frame, int any) {
    const FireS3dItem* p = o->more && o->more->parent ? fire_s3d_itemAt(o->more->parent, FIRE_S3D_OBJECT) : NULL;
    S3dMat4 own, up;
    if (p == NULL && !any) return 0;
    own = s3d_mul(s3d_translation(s3d_v3((float)o->f[OF_PX], (float)o->f[OF_PX + 1], (float)o->f[OF_PX + 2])),
                  s3d_rotationXYZ((float)o->f[OF_RX], (float)o->f[OF_RX + 1], (float)o->f[OF_RX + 2]));
    if (p == NULL) { *frame = own; return 1; }
    fire_s3d_frameOf(p, &up, 1);
    if (p->f[OF_SX] != o->more->base[0] || p->f[OF_SX + 1] != o->more->base[1] || p->f[OF_SX + 2] != o->more->base[2]) {
        float k[3];
        int i;
        for (i = 0; i < 3; i++) k[i] = o->more->base[i] != 0 ? (float)(p->f[OF_SX + i] / o->more->base[i]) : (float)p->f[OF_SX + i];
        up = s3d_mul(up, s3d_scaling(s3d_v3(k[0], k[1], k[2])));
    }
    *frame = s3d_mul(up, own);
    return 1;
}
static int fire_s3d_partFrame(const FireS3dItem* o, S3dMat4* frame) { return fire_s3d_frameOf(o, frame, 0); }
/* A part is on its own again: it stays where it is, turned and as big as it is now - its numbers become those of the world. */
static void fire_s3d_partGo(FireS3dItem* o) {
    S3dMat4 m;
    FireS3dItem* p;
    int i;
    if (!fire_s3d_frameOf(o, &m, 0)) { if (o->more) o->more->parent = 0; return; }
    p = fire_s3d_itemAt(o->more->parent, FIRE_S3D_OBJECT);
    if (p && p->more) p->more->parts--;
    o->more->parent = 0;
    for (i = 0; i < 3; i++) {
        float l = s3d_length(s3d_v3(S3D_AT(m, 0, i), S3D_AT(m, 1, i), S3D_AT(m, 2, i)));
        int r;
        o->f[OF_PX + i] = (Real)S3D_AT(m, i, 3);
        if (l > 1.00001f || l < 0.99999f) o->f[OF_SX + i] *= (Real)l;
        for (r = 0; r < 3 && l > 0; r++) S3D_AT(m, r, i) /= l;
    }
    /* (the angles of Ry * Rx * Rz: s3d_rotationXYZ) */
    {
        float sx = -S3D_AT(m, 1, 2);
        if (sx > 0.99999f || sx < -0.99999f) {   /* (straight up or down: the turns about y and z are the same one) */
            o->f[OF_RX] = sx > 0 ? (Real)1.5707963267948966 : (Real)-1.5707963267948966;
            o->f[OF_RX + 1] = (Real)atan2f(-S3D_AT(m, 2, 0), S3D_AT(m, 0, 0)); o->f[OF_RX + 2] = 0;
        } else {
            o->f[OF_RX] = (Real)asinf(sx);
            o->f[OF_RX + 1] = (Real)atan2f(S3D_AT(m, 0, 2), S3D_AT(m, 2, 2));
            o->f[OF_RX + 2] = (Real)atan2f(S3D_AT(m, 1, 0), S3D_AT(m, 1, 1));
        }
    }
}
static void fire_s3d_partsGo(int64_t h) {
    s3d_size i;
    for (i = 1; i < g_s3dItems.count; i++) {
        FireS3dItem* o = (FireS3dItem*)g_s3dItems.items[i];
        if (o && o->more && o->more->parent == h) fire_s3d_partGo(o);
    }
}
/* Object.Parent: `h` becomes a part of `parent` (0: of nothing - it stays where it is). 0 done, 1 the parent is the object itself or one of its parts, 2 the object has a body, 3 the
 * memory, 4 no such object. */
static Value fire_s3d_ObjParent(Value h, Value parent) {
    FireS3dItem* o = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    FireS3dItem* p = parent.i ? fire_s3d_itemAt(parent.i, FIRE_S3D_OBJECT) : NULL;
    const FireS3dItem* up;
    int i;
    if (!o || (parent.i && (!p || !p->alive))) return Int(4);
    if (p == NULL) { if (o->more && o->more->parent) fire_s3d_partGo(o); return Int(0); }
    if (o->body) return Int(2);
    for (up = p; up; up = up->more && up->more->parent ? fire_s3d_itemAt(up->more->parent, FIRE_S3D_OBJECT) : NULL) if (up == o) return Int(1);
    if (!fire_s3d_moreOf(o) || !fire_s3d_moreOf(p)) return Int(3);
    if (o->more->parent == parent.i) return Int(0);
    if ((up = o->more->parent ? fire_s3d_itemAt(o->more->parent, FIRE_S3D_OBJECT) : NULL) != NULL) up->more->parts--;
    o->more->parent = parent.i;
    p->more->parts++;
    for (i = 0; i < 3; i++) o->more->base[i] = p->f[OF_SX + i];
    g_s3dPlaceOf = fire_s3d_partFrame; g_s3dPartsGo = fire_s3d_partsGo;
    return Int(0);
}
/* Whether the object has a parent now (a parent that ended let it go). */
static bool fire_s3d_ObjIsPart(int32_t h) { FireS3dItem* o = fire_s3d_itemAt(h, FIRE_S3D_OBJECT); return o && o->more && o->more->parent != 0; }
/* The position of an object in the world: axis 0 x, 1 y, 2 z. */
static Real fire_s3d_ObjWorld(int32_t h, int32_t axis) {
    FireS3dItem* o = fire_s3d_itemAt(h, FIRE_S3D_OBJECT);
    S3dMat4 m;
    if (!o || axis < 0 || axis > 2) return 0;
    if (g_s3dPlaceOf && g_s3dPlaceOf(o, &m)) return (Real)m.m[axis * 4 + 3];
    return o->f[OF_PX + axis];
}
/* The mesh of an object: it becomes one of the mesh's users (0: none). */
static Value fire_s3d_ObjMesh(Value h, Value mesh) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    S3dMesh* m = mesh.i > 0 ? (S3dMesh*)fire_s3d_find(&g_s3dMeshes, mesh) : NULL;
    if (!it || (mesh.i > 0 && !m)) return Bool(false);
    if (m) m->refs++;
    fire_s3d_meshRelease(it->mesh);
    it->mesh = m ? mesh.i : 0;
    return Bool(true);
}
static Value fire_s3d_ObjTexture(Value h, Value tex) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    S3dTexture* t = tex.i > 0 ? (S3dTexture*)fire_s3d_find(&g_s3dTextures, tex) : NULL;
    if (!it) return Bool(false);
    if (t) t->refs++;
    fire_s3d_texRelease(it->tex);
    it->tex = t ? tex.i : 0;
    return Bool(true);
}
/* The emission map of an object (0: none): it becomes one of the texture's users. */
static Value fire_s3d_ObjEmissiveTexture(Value h, Value tex) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    S3dTexture* t = tex.i > 0 ? (S3dTexture*)fire_s3d_find(&g_s3dTextures, tex) : NULL;
    if (!it) return Bool(false);
    if (t) t->refs++;
    fire_s3d_texRelease(it->glow);
    it->glow = t ? tex.i : 0;
    return Bool(true);
}
static Value fire_s3d_ObjMaterial(Value h, Value mat) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    FireS3dItem* m = fire_s3d_itemAt(mat.i, FIRE_S3D_MATERIAL);
    if (!it) return Bool(false);
    if (m) m->refs++;
    if (it->mat) fire_s3d_itemRelease(it->mat);
    it->mat = m ? mat.i : 0;
    return Bool(true);
}

/* ---- models (.f3d, s3d_model.h) ---- */
static S3dModel* fire_s3d_objModel(const FireS3dItem* it);
/* A model from the bytes of an .f3d file: its handle, 0 when they are not one. */
static Value fire_s3dL_ModelRead(Value bytes) {
    FireBytes in;
    S3dModel* m;
    int64_t h;
    if (!bytesArg(bytes, "Scene3D.Model", &in)) return Undef();
    m = s3d_modelRead(in.data, (s3d_size)in.length);   /* (read without the lock: the model is nobody's yet) */
    if (m == NULL) return Int(0);
    fire_s3d_lock();
    h = fire_s3d_add(&g_s3dModels, m);
    fire_s3d_unlock();
    if (h == 0) s3d_modelFree(m);
    return Int(h);
}
static Value fire_s3d_ModelFree(Value h) { fire_s3d_modelRelease(h.i); return Bool(true); }
static S3dModel* fire_s3d_modelAt(Value h) { return (S3dModel*)fire_s3d_find(&g_s3dModels, h); }
/* 0 the parts, 1 the clips, 2 the triangles */
static Value fire_s3d_ModelInfo(Value h, Value what) {
    S3dModel* m = fire_s3d_modelAt(h);
    if (m == NULL) return Int(0);
    switch ((int)what.i) {
        case 0: return Int(m->partN);
        case 1: return Int(m->clipN);
        case 2: return Int((int64_t)m->triangles);
        default: return Int(0);
    }
}
static Value fire_s3d_strOf(const char* text, OwnList* list) {
    s3d_size len = strlen(text), i;
    Str* str = allocStr((FireLen)len, list);
    for (i = 0; i < len; i++) strChars(str)[i] = (fire_char16)(uint8_t)text[i];
    return StrV(str);
}
/* The name of clip `i` (kind 0), of part `i` (kind 1), or "" (copied under the lock, made a string of fire after it) */
static Value fire_s3dL_ModelName(Value h, Value kind, Value i, OwnList* list) {
    char text[40];
    S3dModel* m;
    text[0] = 0;
    fire_s3d_lock();
    m = fire_s3d_modelAt(h);
    if (m && kind.i == 0 && i.i >= 0 && i.i < m->clipN) snprintf(text, sizeof text, "%s", m->clips[i.i].name);
    if (m && kind.i == 1 && i.i >= 0 && i.i < m->partN) snprintf(text, sizeof text, "%s", m->parts[i.i].name);
    fire_s3d_unlock();
    return fire_s3d_strOf(text, list);
}
/* The length of clip `i` in seconds (0 when there is none). */
static Value fire_s3d_ModelClipLength(Value h, Value i) {
    S3dModel* m = fire_s3d_modelAt(h);
    return Float(m && i.i >= 0 && i.i < m->clipN ? (Real)s3d_clipLength(&m->clips[i.i]) : (Real)0);
}

/* The object shows the model (it becomes one of its users; 0: none) - in its rest pose until a clip plays. */
static Value fire_s3d_ObjModel(Value h, Value model) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    S3dModel* m = model.i > 0 ? fire_s3d_modelAt(model) : NULL;
    if (!it || (model.i > 0 && !m)) return Bool(false);
    if (m) m->refs++;
    fire_s3d_modelRelease(it->model);
    it->model = m ? model.i : 0;
    it->clip = -1; it->time = 0; it->playing = 0; it->loop = 0;
    return Bool(true);
}
/* Plays the clip `name` from its start (`loop`: 1 repeats, 0 stops at the end, -1 as the clip says); "" stops and shows the rest pose. false: no such clip. */
static Value fire_s3d_ObjPlay(Value h, Value name, Value loop) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    S3dModel* m = it ? fire_s3d_objModel(it) : NULL;
    char text[32];
    const Str* str;
    uint32_t i;
    int clip;
    if (!m || name.kind != K_String) return Bool(false);
    str = strOf(name);
    for (i = 0; i < str->length && i < 31; i++) text[i] = str->data[i] < 128 ? (char)str->data[i] : '?';
    text[i] = 0;
    if (str->length == 0) { it->clip = -1; it->time = 0; it->playing = 0; return Bool(true); }
    if (str->length > 31 || (clip = s3d_modelClipIndex(m, text)) < 0) return Bool(false);
    it->clip = clip; it->time = 0; it->playing = 1;
    it->loop = loop.i < 0 ? m->clips[clip].loop : loop.i != 0;
    return Bool(true);
}
/* The animation: mode 0 moves on by `value` seconds (when it plays), 1 sets the time, 2 only asks, 3 stops it where it is; returns the time. A clip that does not loop
 * stops at its end. */
static Value fire_s3d_ObjAnimate(Value h, Value mode, Value value) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    S3dModel* m = it ? fire_s3d_objModel(it) : NULL;
    Real len;
    if (!m || it->clip < 0) return Float((Real)0);
    len = (Real)s3d_clipLength(&m->clips[it->clip]);
    if (mode.i == 0 && it->playing) it->time += toR(value);
    else if (mode.i == 1) it->time = toR(value);
    else if (mode.i == 3) it->playing = 0;
    if (it->time < 0) it->time = 0;
    if (len > 0 && it->time >= len) {
        if (it->loop) it->time = it->time - (Real)floor((double)(it->time / len)) * len;
        else { it->time = len; it->playing = 0; }
    }
    return Float(it->time);
}
/* The clip that plays ("" none) - kind 0 its name, 1 "playing" or "" */
static Value fire_s3dL_ObjClip(Value h, Value kind, OwnList* list) {
    char text[40];
    FireS3dItem* it;
    S3dModel* m;
    text[0] = 0;
    fire_s3d_lock();
    it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    m = it ? fire_s3d_objModel(it) : NULL;
    if (m && it->clip >= 0) snprintf(text, sizeof text, "%s", kind.i == 1 ? (it->playing ? "playing" : "") : m->clips[it->clip].name);
    fire_s3d_unlock();
    return fire_s3d_strOf(text, list);
}

/* ---- emitters (scene3d.effects): an object with particles ---- */
static S3dEmitter* fire_s3d_emitterAt(Value h) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    return it ? it->emitter : NULL;
}
/* The object becomes an emitter (its place is where the particles come from). */
static Value fire_s3d_Emitter(Value h) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    if (!it) return Bool(false);
    fire_s3d_effectsOn();
    if (it->emitter == NULL) it->emitter = s3d_emitterNew();
    return Bool(it->emitter != NULL);
}
static S3dEmitter* fire_s3d_emitterOf(int32_t h) { FireS3dItem* it = fire_s3d_itemAt(h, FIRE_S3D_OBJECT); return it ? it->emitter : NULL; }
static bool fire_s3d_EmitterSet(int32_t h, int32_t slot, Real v) {
    S3dEmitter* e = fire_s3d_emitterOf(h);
    if (!e || slot < 0 || slot >= S3D_EM_COUNT_SETTINGS) return false;
    e->st[slot] = (float)v;
    return true;
}
static Real fire_s3d_EmitterGet(int32_t h, int32_t slot) {
    S3dEmitter* e = fire_s3d_emitterOf(h);
    return e && slot >= 0 && slot < S3D_EM_COUNT_SETTINGS ? (Real)e->st[slot] : (Real)0;
}
/* `which`: 0 the colour at the start of a life, 1 at its end, 2 the seed of its chance, 3 how many particles live (read only); `set`: v becomes it. Returns it. */
static int64_t fire_s3d_EmitterInt(int32_t h, int32_t which, int64_t v, bool set) {
    S3dEmitter* e = fire_s3d_emitterOf(h);
    uint32_t* at;
    if (!e) return 0;
    if (which == 3) return e->n;
    at = which == 0 ? &e->color0 : which == 1 ? &e->color1 : &e->seed;
    if (set) { *at = (uint32_t)v; if (which == 2 && *at == 0) *at = 1; }
    return (int64_t)*at;
}
/* A ready emitter (s3d_emitterPreset): its settings and colours. */
static Value fire_s3d_EmitterPreset(Value h, Value kind, Value size) {
    S3dEmitter* e = fire_s3d_emitterAt(h);
    if (!e) return Bool(false);
    s3d_emitterPreset(e, (int)kind.i, (float)toR(size));
    return Bool(true);
}
/* `count` particles at once (an explosion); below 0: all particles go. */
static Value fire_s3d_EmitterBurst(Value h, Value count) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    if (!it || !it->emitter) return Bool(false);
    if (count.i < 0) { it->emitter->n = 0; it->emitter->due = 0; }
    else s3d_emitterBurst(it->emitter, fire_s3d_placeOf(it), (int)(count.i > 16000 ? 16000 : count.i));
    return Bool(true);
}

static Value fire_s3d_ObjAnimate(Value h, Value mode, Value value);
/* The time goes on for an object by dt seconds: its animation, its spin, the scroll of its texture, its particles. */
static void fire_s3d_objAdvance(int64_t h, FireS3dItem* o, Real dt) {
    int i;
    if (o->model) fire_s3d_ObjAnimate(Int(h), Int(0), Float(dt));
    for (i = 0; i < 3; i++) o->f[OF_RX + i] += o->f[OF_SPIN + i] * dt;
    o->f[OF_TX] += o->f[OF_SCROLL] * dt; o->f[OF_TY] += o->f[OF_SCROLL + 1] * dt;
    if (o->emitter && g_s3dEmitterAdvance) g_s3dEmitterAdvance(o->emitter, fire_s3d_placeOf(o), (float)dt);
}
static Value fire_s3d_ObjAdvance(Value h, Value dt) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    if (!it) return Bool(false);
    fire_s3d_objAdvance(h.i, it, toR(dt));
    return Bool(true);
}

/* The triangles of AddTriangle become the mesh of the object (when they changed). */
static S3dMesh* fire_s3d_objMesh(FireS3dItem* it) {
    if (it->trisDirty && it->tris) {
        S3dMesh* src = it->tris;
        S3dMesh* m = s3d_meshNew();
        int64_t h;
        it->trisDirty = 0;
        if (m == NULL || !S3D_GROW(m->pos, m->posCap, src->posN) || !S3D_GROW(m->uv, m->uvCap, src->uvN) || !S3D_GROW(m->idx, m->idxCap, src->idxN)) { s3d_meshFree(m); return NULL; }
        S3D_COPY(m->pos, src->pos, src->posN * sizeof(float)); m->posN = src->posN;
        S3D_COPY(m->uv, src->uv, src->uvN * sizeof(float)); m->uvN = src->uvN;
        S3D_COPY(m->idx, src->idx, src->idxN * sizeof(uint32_t)); m->idxN = src->idxN;
        if (!s3d_meshFinish(m)) { s3d_meshFree(m); return NULL; }
        h = fire_s3d_add(&g_s3dMeshes, m);
        if (h == 0) { s3d_meshFree(m); return NULL; }
        fire_s3d_meshRelease(it->mesh);
        it->mesh = h;
    }
    return it->mesh > 0 ? (S3dMesh*)g_s3dMeshes.items[it->mesh] : NULL;
}

/* A triangle of an empty object (meters; counter clockwise seen from outside): a corner at a time, every third one closes a triangle. */
static Value fire_s3d_ObjCorner(Value h, Value x, Value y, Value z) {
    static const float uv[6] = { 0, 1, 1, 1, 0, 0 };
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    S3dMesh* m;
    s3d_size k;
    if (!it || (it->mesh != 0 && it->tris == NULL)) return Bool(false);   /* (only an empty object takes triangles) */
    if (it->tris == NULL && (it->tris = s3d_meshNew()) == NULL) return Bool(false);
    m = it->tris;
    k = m->posN / 3;
    s3d_addVertex(m, (float)toR(x), (float)toR(y), (float)toR(z), uv[(k % 3) * 2], uv[(k % 3) * 2 + 1]);
    if (k % 3 == 2) s3d_addTriangle(m, (uint32_t)(k - 2), (uint32_t)(k - 1), (uint32_t)k);
    it->trisDirty = 1;
    return Bool(!m->bad);
}
static int fire_s3d_objectOf(FireS3dItem* o, S3dMesh** mesh, S3dTexture** texture, S3dObjectParams* opOut, S3dSurface* sOut);

/* ---- terrains (scene3d.terrain): a mesh from a grid of heights ----------------------------------------------------------------------------------------------------------
 * The grid has `cols` x `rows` heights (in steps: a height of 1 is `step` meters). Smooth: every height is a corner, the cells between them are two triangles with shared corners (the
 * normals are smoothed); the diagonal of a cell goes from (i+1, j) to (i, j+1). Hard: every height is a block of `cell` x `cell` - a flat top at its height and upright walls only
 * where a neighbour is lower (the border goes down to the lowest of 0 and the heights): what cannot be seen is not built; neighbouring tops of the same height are one rectangle,
 * walls in a line with the same heights on both sides one quad. The terrain lies centred on x and z, height 0 at y = 0 (its anchor). Texture coordinates follow the ground: u across
 * the width, v across the depth (measured like the object's height, so that TextureWidth / TextureHeight tile in meters). */
typedef struct FireS3dTerrainBuild { S3dMesh* m; float x0, z0, uScale, vScale, yTop; } FireS3dTerrainBuild;

static void fire_s3d_quad(FireS3dTerrainBuild* b, const float* p /* 4 corners x, y, z: counter clockwise seen from the front */, int wall, int alongX) {
    uint32_t base = (uint32_t)(b->m->posN / 3);
    int k;
    for (k = 0; k < 4; k++) {
        float x = p[k * 3], y = p[k * 3 + 1], z = p[k * 3 + 2], u, v;
        if (!wall) { u = (x - b->x0) / b->uScale; v = (z - b->z0) / b->vScale; }
        else { u = (alongX ? x - b->x0 : z - b->z0) / b->uScale; v = (b->yTop - y) / b->vScale; }
        s3d_addVertex(b->m, x, y, z, u, v);
    }
    s3d_addTriangle(b->m, base, base + 1, base + 2);
    s3d_addTriangle(b->m, base, base + 2, base + 3);
}

static S3dMesh* fire_s3d_terrainMesh(const float* H, int cols, int rows, float cell, float step, int hard) {
    FireS3dTerrainBuild b;
    float minH = H[0], maxH = H[0], W, D, height;
    int i, j;
    s3d_size n = (s3d_size)cols * (s3d_size)rows, k;
    for (k = 1; k < n; k++) { if (H[k] < minH) minH = H[k]; if (H[k] > maxH) maxH = H[k]; }
    b.m = s3d_meshNew();
    if (b.m == NULL) return NULL;
    W = (float)(hard ? cols : cols - 1) * cell; D = (float)(hard ? rows : rows - 1) * cell;
    b.x0 = -W * 0.5f; b.z0 = -D * 0.5f;
    if (hard && minH > 0) minH = 0;
    height = (maxH - minH) * step;
    b.uScale = W > 0 ? W : 1;
    b.vScale = height >= 0.000001f ? height : (D > 0 ? D : 1);
    b.yTop = maxH * step;
    if (!hard) {
        for (j = 0; j < rows; j++)
            for (i = 0; i < cols; i++) {
                float x = b.x0 + (float)i * cell, z = b.z0 + (float)j * cell;
                s3d_addVertex(b.m, x, H[(s3d_size)j * cols + i] * step, z, (x - b.x0) / b.uScale, (z - b.z0) / b.vScale);
            }
        for (j = 0; j + 1 < rows; j++)
            for (i = 0; i + 1 < cols; i++) {
                uint32_t a = (uint32_t)((s3d_size)j * cols + i), r = a + 1, d = a + (uint32_t)cols, rd = d + 1;
                s3d_addTriangle(b.m, a, d, r);
                s3d_addTriangle(b.m, r, d, rd);
            }
    } else {
        uint8_t* done = (uint8_t*)s3d_calloc(n, 1);
        if (done == NULL) { s3d_meshFree(b.m); return NULL; }
        /* the tops: rectangles of the same height (greedy: as wide as it goes, then as deep as the whole width goes) */
        for (j = 0; j < rows; j++)
            for (i = 0; i < cols; i++) {
                float h = H[(s3d_size)j * cols + i], p[12], y, xa, xb, za, zb;
                int w = 1, d = 1, ok = 1, t;
                if (done[(s3d_size)j * cols + i]) continue;
                while (i + w < cols && !done[(s3d_size)j * cols + i + w] && H[(s3d_size)j * cols + i + w] == h) w++;
                while (ok && j + d < rows) {
                    for (t = 0; t < w; t++) if (done[(s3d_size)(j + d) * cols + i + t] || H[(s3d_size)(j + d) * cols + i + t] != h) { ok = 0; break; }
                    if (ok) d++;
                }
                for (k = 0; k < (s3d_size)d; k++) for (t = 0; t < w; t++) done[(s3d_size)(j + (int)k) * cols + i + t] = 1;
                y = h * step; xa = b.x0 + (float)i * cell; xb = xa + (float)w * cell; za = b.z0 + (float)j * cell; zb = za + (float)d * cell;
                p[0] = xa; p[1] = y; p[2] = za;  p[3] = xa; p[4] = y; p[5] = zb;  p[6] = xb; p[7] = y; p[8] = zb;  p[9] = xb; p[10] = y; p[11] = za;
                fire_s3d_quad(&b, p, 0, 0);
            }
        S3D_FREE(done);
        /* the walls across x (between column i-1 and i, at x = x0 + i * cell): runs along z with the same two heights */
        for (i = 0; i <= cols; i++)
            for (j = 0; j < rows; ) {
                float l = i > 0 ? H[(s3d_size)j * cols + i - 1] : minH, r = i < cols ? H[(s3d_size)j * cols + i] : minH;
                int run = 1;
                if (l == r) { j++; continue; }
                while (j + run < rows && (i > 0 ? H[(s3d_size)(j + run) * cols + i - 1] : minH) == l && (i < cols ? H[(s3d_size)(j + run) * cols + i] : minH) == r) run++;
                {
                    float x = b.x0 + (float)i * cell, za = b.z0 + (float)j * cell, zb = za + (float)run * cell, lo = (l < r ? l : r) * step, hi = (l < r ? r : l) * step, p[12];
                    if (l > r) {   /* the left one is higher: the wall faces +x */
                        p[0] = x; p[1] = lo; p[2] = zb;  p[3] = x; p[4] = lo; p[5] = za;  p[6] = x; p[7] = hi; p[8] = za;  p[9] = x; p[10] = hi; p[11] = zb;
                    } else {
                        p[0] = x; p[1] = lo; p[2] = za;  p[3] = x; p[4] = lo; p[5] = zb;  p[6] = x; p[7] = hi; p[8] = zb;  p[9] = x; p[10] = hi; p[11] = za;
                    }
                    fire_s3d_quad(&b, p, 1, 0);
                }
                j += run;
            }
        /* the walls across z (between row j-1 and j): runs along x */
        for (j = 0; j <= rows; j++)
            for (i = 0; i < cols; ) {
                float f = j > 0 ? H[(s3d_size)(j - 1) * cols + i] : minH, bk = j < rows ? H[(s3d_size)j * cols + i] : minH;
                int run = 1;
                if (f == bk) { i++; continue; }
                while (i + run < cols && (j > 0 ? H[(s3d_size)(j - 1) * cols + i + run] : minH) == f && (j < rows ? H[(s3d_size)j * cols + i + run] : minH) == bk) run++;
                {
                    float z = b.z0 + (float)j * cell, xa = b.x0 + (float)i * cell, xb = xa + (float)run * cell, lo = (f < bk ? f : bk) * step, hi = (f < bk ? bk : f) * step, p[12];
                    if (f > bk) {   /* the row before is higher: the wall faces +z */
                        p[0] = xa; p[1] = lo; p[2] = z;  p[3] = xb; p[4] = lo; p[5] = z;  p[6] = xb; p[7] = hi; p[8] = z;  p[9] = xa; p[10] = hi; p[11] = z;
                    } else {
                        p[0] = xb; p[1] = lo; p[2] = z;  p[3] = xa; p[4] = lo; p[5] = z;  p[6] = xa; p[7] = hi; p[8] = z;  p[9] = xb; p[10] = hi; p[11] = z;
                    }
                    fire_s3d_quad(&b, p, 1, 1);
                }
                i += run;
            }
    }
    if (!s3d_meshFinish(b.m)) { s3d_meshFree(b.m); return NULL; }
    return b.m;
}

/* Makes the object a terrain: `heights` is a byte buffer (cols * rows heights 0..255, or cols * rows * 4 bytes R, G, B, A whose brightness is the height) or an array of numbers;
 * `cell` the size of a cell (meters), `step` the height of 1 (meters), `hard` 0 smooth / 1 blocks. false: the data do not fit (or the memory is gone). */
/* (the heights and the mesh are made without the lock - they are nobody's yet -, the object gets them under it) */
static Value fire_s3dL_Terrain(Value h, Value heights, Value cols, Value rows, Value cell, Value step, Value hard) {
    FireS3dItem* it;
    s3d_size n, k;
    float* H;
    S3dMesh* m;
    int64_t mh;
    if (cols.i < (hard.i ? 1 : 2) || rows.i < (hard.i ? 1 : 2) || cols.i > 4096 || rows.i > 4096 || toR(cell) <= 0) return Bool(false);
    n = (s3d_size)cols.i * (s3d_size)rows.i;
    H = (float*)S3D_MALLOC(n * sizeof(float));
    if (H == NULL) return Bool(false);
    if (heights.kind == K_Array) {
        Arr* a = arrOf(heights);
        const Value* v;
        if ((s3d_size)a->length != n) { S3D_FREE(H); return Bool(false); }
        v = arrItems(a);
        for (k = 0; k < n; k++) H[k] = (float)toR(v[k]);
    } else {
        FireBytes in;
        if (!bytesArg(heights, "Scene3D.Terrain", &in)) { S3D_FREE(H); return Undef(); }
        if ((s3d_size)in.length == n) for (k = 0; k < n; k++) H[k] = (float)in.data[k];
        else if ((s3d_size)in.length == n * 4) for (k = 0; k < n; k++) H[k] = (float)(((int)in.data[k * 4] * 3 + (int)in.data[k * 4 + 1] * 6 + (int)in.data[k * 4 + 2]) / 10);
        else { S3D_FREE(H); return Bool(false); }
    }
    m = fire_s3d_terrainMesh(H, (int)cols.i, (int)rows.i, (float)toR(cell), (float)toR(step), hard.i != 0);
    if (m == NULL) { S3D_FREE(H); return Bool(false); }
    fire_s3d_lock();
    it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    if (it == NULL || (mh = fire_s3d_add(&g_s3dMeshes, m)) == 0) { fire_s3d_unlock(); s3d_meshFree(m); S3D_FREE(H); return Bool(false); }
    fire_s3d_meshRelease(it->mesh);
    it->mesh = mh;
    S3D_FREE(it->terrain);
    it->terrain = H; it->tCols = (int)cols.i; it->tRows = (int)rows.i; it->tHard = hard.i != 0; it->tCell = (float)toR(cell); it->tStep = (float)toR(step);
    /* the anchor: x and z in the middle, y where the height 0 is */
    it->f[OF_AX] = (Real)0.5; it->f[OF_AX + 2] = (Real)0.5;
    it->f[OF_AX + 1] = m->bmax.y - m->bmin.y > 1e-6f ? (Real)(-m->bmin.y / (m->bmax.y - m->bmin.y)) : (Real)0;
    fire_s3d_unlock();
    return Bool(true);
}

/* The height of the ground of a terrain below the world point (x, z): its y in the world (undefined outside the terrain). The terrain may be moved, scaled and turned around
 * the vertical axis. */
static Value fire_s3d_TerrainHeight(Value h, Value wx, Value wz) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    S3dMesh* m;
    S3dTexture* tex;
    S3dObjectParams op;
    S3dSurface s;
    S3dMat4 model, normalM;
    S3dCamera cam;
    float a, b, c, d, e, f, det, px, pz, lx, lz, gx, gz, y;
    int i, j, cols, rows;
    if (!it || it->terrain == NULL || !fire_s3d_objectOf(it, &m, &tex, &op, &s)) return Undef();
    memset(&cam, 0, sizeof cam);
    s.billboard = 0;
    s3d_objectMatrices(&cam, &op, &s, &model, &normalM);
    /* local x, z from world x, z: the inverse of the x/z part of the model (a turn around y and a scale) */
    a = S3D_AT(model, 0, 0); b = S3D_AT(model, 0, 2); c = S3D_AT(model, 2, 0); d = S3D_AT(model, 2, 2);
    e = (float)toR(wx) - S3D_AT(model, 0, 3); f = (float)toR(wz) - S3D_AT(model, 2, 3);
    det = a * d - b * c;
    if (det == 0) return Undef();
    lx = (d * e - b * f) / det; lz = (a * f - c * e) / det;
    cols = it->tCols; rows = it->tRows;
    if (it->tHard) {
        gx = lx / it->tCell + (float)cols * 0.5f; gz = lz / it->tCell + (float)rows * 0.5f;
        if (gx < 0 || gz < 0 || gx >= (float)cols || gz >= (float)rows) return Undef();
        y = it->terrain[(s3d_size)(int)gz * cols + (int)gx] * it->tStep;
    } else {
        float fx, fz, h00, h10, h01, h11;
        gx = lx / it->tCell + (float)(cols - 1) * 0.5f; gz = lz / it->tCell + (float)(rows - 1) * 0.5f;
        if (gx < 0 || gz < 0 || gx > (float)(cols - 1) || gz > (float)(rows - 1)) return Undef();
        i = (int)gx; j = (int)gz;
        if (i > cols - 2) i = cols - 2;
        if (j > rows - 2) j = rows - 2;
        fx = gx - (float)i; fz = gz - (float)j;
        h00 = it->terrain[(s3d_size)j * cols + i]; h10 = it->terrain[(s3d_size)j * cols + i + 1];
        h01 = it->terrain[(s3d_size)(j + 1) * cols + i]; h11 = it->terrain[(s3d_size)(j + 1) * cols + i + 1];
        /* the two triangles of the cell (the diagonal from (1, 0) to (0, 1)) */
        if (fx + fz <= 1) y = h00 + fx * (h10 - h00) + fz * (h01 - h00);
        else y = h11 + (1 - fx) * (h01 - h11) + (1 - fz) * (h10 - h11);
        y *= it->tStep;
    }
    px = lx; pz = lz;
    return Float((Real)s3d_transformPoint(&model, s3d_v3(px, y, pz)).y);
}

static S3dModel* fire_s3d_objModel(const FireS3dItem* it) {
    return it->model > 0 && (s3d_size)it->model < g_s3dModels.count ? (S3dModel*)g_s3dModels.items[it->model] : NULL;
}

/* The box of what an object shows in its own space (its mesh, or its model in the rest pose); 0: nothing. */
static int fire_s3d_bounds(FireS3dItem* it, S3dVec3* lo, S3dVec3* hi) {
    S3dModel* md = fire_s3d_objModel(it);
    S3dMesh* m;
    if (md) { *lo = md->bmin; *hi = md->bmax; return 1; }
    m = fire_s3d_objMesh(it);
    if (m == NULL) return 0;
    *lo = m->bmin; *hi = m->bmax;
    return 1;
}

static Value fire_s3d_ObjTriangles(Value h) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    S3dModel* md = it ? fire_s3d_objModel(it) : NULL;
    S3dMesh* m = it && !md ? fire_s3d_objMesh(it) : NULL;
    return Int(md ? (int64_t)md->triangles : m ? (int64_t)(m->idxN / 3) : 0);
}

static Real fire_s3d_extent(FireS3dItem* it, int axis) {
    S3dVec3 lo, hi;
    if (!fire_s3d_bounds(it, &lo, &hi)) return 0;
    return axis == 0 ? (Real)hi.x - (Real)lo.x : axis == 1 ? (Real)hi.y - (Real)lo.y : (Real)hi.z - (Real)lo.z;
}
/* The size of the mesh along an axis (0 x, 1 y, 2 z) - `scaled`: times the scale of the object (its outer dimension, meters). */
static Value fire_s3d_ObjExtent(Value h, Value axis, Value scaled) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    Real e;
    if (!it || axis.i < 0 || axis.i > 2) return Float((Real)0);
    e = fire_s3d_extent(it, (int)axis.i);
    return Float(scaled.i ? it->f[OF_SX + axis.i] * e : e);
}
/* The outer dimension along an axis becomes the scale of that axis; false when the mesh has no extent there. */
static Value fire_s3d_ObjSize(Value h, Value axis, Value meters) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    Real e;
    if (!it || axis.i < 0 || axis.i > 2) return Bool(false);
    e = fire_s3d_extent(it, (int)axis.i);
    if (e < (Real)0.000001) return Bool(false);
    it->f[OF_SX + axis.i] = toR(meters) / e;
    return Bool(true);
}

/* An object from a template (kind 0 box .. 5 quad, `detail` segments around), at x, y, z, the outer sizes w, h, d (a plane has no height, a quad no depth: those are
 * left). false: no such template, or no memory. */
static Value fire_s3d_ObjTemplate(Value h, Value kind, Value detail, Value x, Value y, Value z, Value w, Value hgt, Value d) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    Value m;
    if (!it || (m = fire_s3d_MeshTemplate(kind, detail)).i == 0) return Bool(false);
    fire_s3d_ObjMesh(h, m);
    fire_s3d_MeshFree(m);
    if (kind.i == 4 || kind.i == 5) it->n[ON_TWOSIDED] = 1;
    it->f[OF_PX] = toR(x); it->f[OF_PX + 1] = toR(y); it->f[OF_PX + 2] = toR(z);
    fire_s3d_ObjSize(h, Int(0), w);
    if (kind.i != 4) fire_s3d_ObjSize(h, Int(1), hgt);
    if (kind.i != 5) fire_s3d_ObjSize(h, Int(2), d);
    return Bool(true);
}

/* ---- cameras and scenes ---- */
static Value fire_s3d_CamLookAt(Value h, Value x, Value y, Value z) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_CAMERA);
    float rx, ry;
    if (!it) return Bool(false);
    s3d_lookAngles(s3d_v3((float)it->f[CF_X], (float)it->f[CF_X + 1], (float)it->f[CF_X + 2]), s3d_v3((float)toR(x), (float)toR(y), (float)toR(z)), &rx, &ry);
    it->f[CF_RX] = (Real)rx; it->f[CF_RX + 1] = (Real)ry; it->f[CF_RX + 2] = 0;
    return Bool(true);
}
static Value fire_s3d_CamRenderer(Value h) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_CAMERA);
    return Int(it ? it->n[CN_LAST] : 0);
}

/* Adds an object or a light to a scene (the scene becomes one of its users; cameras and textures need nothing here). */
static Value fire_s3d_SceneAdd(Value scene, Value item) {
    FireS3dItem* s = fire_s3d_itemAt(scene.i, FIRE_S3D_SCENE);
    FireS3dItem* it = fire_s3d_itemAt(item.i, 0);
    if (!s || !it) return Bool(false);
    if (it->kind == FIRE_S3D_OBJECT) { if (!S3D_GROW(s->objects, s->objectCap, s->objectN + 1)) return Bool(false); s->objects[s->objectN++] = item.i; }
    else if (it->kind == FIRE_S3D_LIGHT) { if (!S3D_GROW(s->lights, s->lightCap, s->lightN + 1)) return Bool(false); s->lights[s->lightN++] = item.i; }
    else return Bool(true);
    it->refs++;
    return Bool(true);
}
static int fire_s3d_listRemove(int64_t* list, s3d_size* n, int64_t h) {
    s3d_size i;
    for (i = 0; i < *n; i++)
        if (list[i] == h) {
            for (; i + 1 < *n; i++) list[i] = list[i + 1];
            (*n)--;
            return 1;
        }
    return 0;
}
static Value fire_s3d_SceneRemove(Value scene, Value item) {
    FireS3dItem* s = fire_s3d_itemAt(scene.i, FIRE_S3D_SCENE);
    if (!s) return Bool(false);
    if (fire_s3d_listRemove(s->objects, &s->objectN, item.i) || fire_s3d_listRemove(s->lights, &s->lightN, item.i)) fire_s3d_itemRelease(item.i);
    return Bool(true);
}

static Real fire_s3d_channel(int64_t c, int shift) { return (Real)((c >> shift) & 255) / (Real)255.0; }

/* What the renderers take for an object (the numbers are worked out as the fire side did before, in Real, and then made floats - the pictures stay the same). 0: it has no mesh. */
static int fire_s3d_objectOf(FireS3dItem* o, S3dMesh** mesh, S3dTexture** texture, S3dObjectParams* opOut, S3dSurface* sOut) {
    const Real* F = o->f;
    const int64_t* N = o->n;
    S3dMesh* m = fire_s3d_objModel(o) ? NULL : fire_s3d_objMesh(o);
    S3dTexture* tex = o->tex > 0 ? (S3dTexture*)g_s3dTextures.items[o->tex] : NULL;
    FireS3dItem* mat = o->mat ? fire_s3d_itemAt(o->mat, FIRE_S3D_MATERIAL) : NULL;
    S3dVec3 blo, bhi;
    Real minX, minY, minZ, w, hgt, d;
    Real spec = 0, shin = 32, opacity, repU = 1, repV = 1, offU = 0, offV = 0;
    int smooth = 1, two = N[ON_TWOSIDED] != 0;
    int64_t emissive = 0;
    S3dObjectParams op;
    S3dSurface s;
    if (!fire_s3d_bounds(o, &blo, &bhi)) return 0;
    minX = (Real)blo.x; minY = (Real)blo.y; minZ = (Real)blo.z;
    w = (Real)bhi.x - minX; hgt = (Real)bhi.y - minY; d = (Real)bhi.z - minZ;
    if (mat) {
        spec = mat->f[0]; shin = mat->f[1];
        if (!mat->n[MN_SMOOTH]) smooth = 0;
        if (mat->n[MN_TWOSIDED]) two = 1;
        emissive = mat->n[MN_EMISSIVE];
    }
    if (tex) {
        Real objectWidth = F[OF_SX] * w, objectHeight = F[OF_SX + 1] * hgt, tileW, tileH;
        if (objectHeight < (Real)0.000001) objectHeight = F[OF_SX + 2] * d;
        tileW = objectWidth; tileH = objectHeight;
        if (F[OF_TW] > 0) tileW = F[OF_TW];
        if (F[OF_TH] > 0) tileH = F[OF_TH];
        if (F[OF_TW] > 0 && objectWidth > (Real)0.000001) repU = objectWidth / F[OF_TW];
        if (F[OF_TH] > 0 && objectHeight > (Real)0.000001) repV = objectHeight / F[OF_TH];
        if (tileW > (Real)0.000001) offU = F[OF_TX] / tileW;
        if (tileH > (Real)0.000001) offV = F[OF_TY] / tileH;
    }
    opacity = F[OF_OPACITY];
    if (opacity < 0) opacity = 0;
    if (opacity > 1) opacity = 1;
    op.hasMatrix = 0;
    op.pos = s3d_v3((float)F[OF_PX], (float)F[OF_PX + 1], (float)F[OF_PX + 2]);
    op.rx = (float)F[OF_RX]; op.ry = (float)F[OF_RX + 1]; op.rz = (float)F[OF_RX + 2];
    op.scale = s3d_v3((float)F[OF_SX], (float)F[OF_SX + 1], (float)F[OF_SX + 2]);
    /* (KeepMeshCoordinates: the origin of the mesh sits at the position - the coordinates of the mesh are those of the world at position 0, 0, 0) */
    op.pivot = N[ON_KEEPCOORDS] ? s3d_v3(0, 0, 0) : s3d_v3((float)(minX + F[OF_AX] * w), (float)(minY + F[OF_AX + 1] * hgt), (float)(minZ + F[OF_AX + 2] * d));
    s = s3d_surfaceDefault();
    s.color = s3d_v3((float)fire_s3d_channel(N[ON_COLOR], 0), (float)fire_s3d_channel(N[ON_COLOR], 8), (float)fire_s3d_channel(N[ON_COLOR], 16));
    s.specular = (float)spec; s.shininess = (float)shin;
    s.smooth = smooth; s.twoSided = two;
    s.emissive = s3d_v3((float)fire_s3d_channel(emissive, 0), (float)fire_s3d_channel(emissive, 8), (float)fire_s3d_channel(emissive, 16));
    s.useTexture = tex != NULL;
    {   /* the texture mapping: scale by the repeats, rotate, move: u' = c*ru*u - s*rv*v + ou ; v' = s*ru*u + c*rv*v + ov */
        float ru = (float)repU, rv = (float)repV, rot = (float)F[OF_TROT], ou = (float)offU, ov = (float)offV;
        float cs = cosf(rot), sn = sinf(rot);
        s.tm[0] = cs * ru; s.tm[1] = -sn * rv; s.tm[2] = ou;
        s.tm[3] = sn * ru; s.tm[4] = cs * rv; s.tm[5] = ov;
    }
    s.opacity = (float)opacity; s.cutoff = (float)F[OF_CUTOFF];
    s.lit = N[ON_LIT] != 0; s.castShadows = N[ON_CAST] != 0; s.receiveShadows = N[ON_RECEIVE] != 0;
    s.layers = (int)(float)N[ON_LAYERS];
    s.bump = tex && tex->bump ? tex->strength : 0.0f;
    s.billboard = (int)N[ON_BILLBOARD];
    s.emissiveTex = o->glow > 0 ? (S3dTexture*)g_s3dTextures.items[o->glow] : NULL;
    s.emissiveStrength = (float)F[OF_GLOW];
    s.reflect = F[OF_REFLECT] <= 0 ? 0.0f : F[OF_REFLECT] >= 1 ? 1.0f : (float)F[OF_REFLECT];
    if (g_s3dPlaceOf) {
        /* a part: its place in the world (a billboard: where it is and how big, it turns to the camera by itself) */
        S3dMat4 m;
        if (g_s3dPlaceOf(o, &m)) {
            if (s.billboard) {
                op.pos = s3d_v3(S3D_AT(m, 0, 3), S3D_AT(m, 1, 3), S3D_AT(m, 2, 3));
                op.scale.x *= s3d_length(s3d_v3(m.m[0], m.m[4], m.m[8])); op.scale.y *= s3d_length(s3d_v3(m.m[1], m.m[5], m.m[9])); op.scale.z *= s3d_length(s3d_v3(m.m[2], m.m[6], m.m[10]));
            } else {
                op.hasMatrix = 1;
                op.model = s3d_mul(m, s3d_mul(s3d_scaling(op.scale), s3d_translation(s3d_scale(op.pivot, -1.0f))));
                op.normalM = s3d_normalMatrix(&op.model);
            }
        }
    }
    if (N[ON_BACKGROUND]) { s.background = 1; s.castShadows = 0; s.receiveShadows = 0; s.reflect = 0; }   /* (a backdrop: no shadows, no reflection) */
    *mesh = m; *texture = tex; *opOut = op; *sOut = s;
    return 1;
}

/* One mesh of an object to a renderer: the full one queues it into `f`, the lean one (`L`) transforms and lights it at once. 0: it is outside the view. */
static int fire_s3d_queueMesh(S3dFrame* f, S3dLean* L, const S3dCamera* cam, S3dMesh* m, const S3dObjectParams* op, const S3dSurface* s, S3dTexture* tex) {
#ifdef FIRE_S3D_LEAN_ONLY
    (void)f; (void)cam;
    return L ? s3d_leanObject(L, m, op, s, tex) : 0;
#else
    return L ? s3d_leanObject(L, m, op, s, tex) : s3d_queueMesh(f, cam, m, op, s, tex);
#endif
}

/* The parts of an object's model in the world, as they stand now (its clip and time): `mats` partN matrices (the object's matrix times the part's). 0: the memory. */
static S3dMat4* fire_s3d_partMatrices(FireS3dItem* o, S3dModel* md, const S3dCamera* cam, const S3dObjectParams* op, const S3dSurface* s) {
    S3dMat4 objM, objN;
    S3dMat4* mats = (S3dMat4*)S3D_MALLOC(sizeof(S3dMat4) * (s3d_size)md->partN);
    S3dSurface plain = *s;
    int i;
    if (mats == NULL) return NULL;
    plain.billboard = 0;
    s3d_objectMatrices(cam, op, &plain, &objM, &objN);
    s3d_modelPose(md, o->clip, (float)o->time, mats);
    for (i = 0; i < md->partN; i++) mats[i] = s3d_mul(objM, mats[i]);
    return mats;
}

/* ---- coarser meshes for the distance (Object.AddLod) ---- */
static int fire_s3d_lodOf(FireS3dItem* o, const S3dCamera* cam, const S3dObjectParams* op, const S3dSurface* s, S3dMesh** mesh) {
    FireS3dMore* e = o->more;
    S3dVec3 lo, hi, mid;
    S3dMat4 model, normalM;
    float d;
    int i, level = 0;
    if (e == NULL || e->lodN == 0 || !fire_s3d_bounds(o, &lo, &hi)) return 0;
    s3d_objectMatrices(cam, op, s, &model, &normalM);
    mid = s3d_transformPoint(&model, s3d_scale(s3d_add(lo, hi), 0.5f));
    d = s3d_length(s3d_sub(mid, cam->pos));
    /* (back to a finer mesh only a tenth nearer: at the limit the picture does not flicker between two) */
    for (i = 0; i < e->lodN; i++) if (d >= (float)e->lods[i].from * (i < e->lodNow ? 0.9f : 1.0f)) level = i + 1;
    e->lodNow = level;
    if (level == 0) return 0;
    *mesh = e->lods[level - 1].mesh > 0 ? (S3dMesh*)g_s3dMeshes.items[e->lods[level - 1].mesh] : NULL;
    return 1;
}
static void fire_s3d_lodsGo(FireS3dMore* e) {
    int i;
    for (i = 0; i < e->lodN; i++) fire_s3d_meshRelease(e->lods[i].mesh);
    S3D_FREE(e->lods);
    e->lods = NULL; e->lodCap = 0; e->lodN = e->lodNow = 0;
}
/* From `from` meters on the object is drawn with this mesh (it becomes one of its users; 0: with none); a negative distance: no coarser meshes any more. False: no such object or
 * mesh, or no memory. */
static bool fire_s3d_ObjLod(int32_t h, Real from, int32_t mesh) {
    FireS3dItem* o = fire_s3d_itemAt(h, FIRE_S3D_OBJECT);
    S3dMesh* m = mesh > 0 ? (S3dMesh*)fire_s3d_find(&g_s3dMeshes, Int(mesh)) : NULL;
    FireS3dMore* e;
    int i;
    if (!o || (mesh > 0 && !m)) return false;
    if (from < 0) { if (o->more) fire_s3d_lodsGo(o->more); return true; }
    if ((e = fire_s3d_moreOf(o)) == NULL) return false;
    if (!S3D_GROW(e->lods, e->lodCap, (s3d_size)e->lodN + 1)) return false;
    for (i = e->lodN; i > 0 && e->lods[i - 1].from > from; i--) e->lods[i] = e->lods[i - 1];
    e->lods[i].from = from; e->lods[i].mesh = m ? mesh : 0;
    if (m) m->refs++;
    e->lodN++; e->lodNow = 0;
    g_s3dLodOf = fire_s3d_lodOf; g_s3dLodsGo = fire_s3d_lodsGo;
    return true;
}
/* Which of its meshes the last picture drew the object with: 0 its own, 1 the first coarser one ... */
static int32_t fire_s3d_ObjLodLevel(int32_t h) { FireS3dItem* o = fire_s3d_itemAt(h, FIRE_S3D_OBJECT); return o && o->more ? o->more->lodNow : 0; }
/* A coarser mesh with about `keep` of the triangles (s3d_simplify.h): its handle, 0 when the memory is gone. */
static int32_t fire_s3dL_MeshSimplify(int32_t h, Real keep) {
    S3dMesh *m, *r;
    fire_s3d_lock();
    m = (S3dMesh*)fire_s3d_find(&g_s3dMeshes, Int(h));
    if (m) m->refs++;   /* (it works without the lock) */
    fire_s3d_unlock();
    if (m == NULL) return 0;
    r = s3d_meshSimplify(m, (float)keep);
    fire_s3d_lock();
    fire_s3d_meshRelease(h);
    fire_s3d_unlock();
    return r ? (int32_t)fire_s3d_lockedMesh(r).i : 0;
}

/* An object to a renderer: its mesh, or the parts of its model (each with the object's look; a part with a colour of its own keeps it). `counts`: the camera, which counts the
 * objects that it draws and the ones outside its view. */
static void fire_s3d_queueObject(S3dFrame* f, S3dLean* L, const S3dCamera* cam, FireS3dItem* o, FireS3dItem* counts) {
    S3dMesh* m;
    S3dTexture* tex;
    S3dObjectParams op;
    S3dSurface s;
    S3dModel* md;
    int seen = 0;
    if (!fire_s3d_objectOf(o, &m, &tex, &op, &s)) return;
    md = g_s3dLodOf && g_s3dLodOf(o, cam, &op, &s, &m) ? NULL : fire_s3d_objModel(o);
    if (md == NULL) { if (m) seen = fire_s3d_queueMesh(f, L, cam, m, &op, &s, tex); }
    else {
        S3dMat4* mats = fire_s3d_partMatrices(o, md, cam, &op, &s);
        int i;
        if (mats == NULL) return;
        for (i = 0; i < md->partN; i++) {
            const S3dModelPart* p = &md->parts[i];
            S3dObjectParams pp = op;
            S3dSurface ps = s;
            if (p->mesh == NULL) continue;
            pp.hasMatrix = 1;
            pp.model = mats[i];
            pp.normalM = s3d_normalMatrix(&mats[i]);
            ps.billboard = 0;
            if (p->hasColor) ps.color = p->color;
            seen |= fire_s3d_queueMesh(f, L, cam, p->mesh, &pp, &ps, tex);
        }
        S3D_FREE(mats);
    }
    counts->n[seen ? CN_DRAWN : CN_CULLED]++;
}

/* The lean renderer's shadow map covers the objects that cast shadows (their boxes in the world). */
static void fire_s3d_leanShadows(S3dLean* L, const S3dCamera* cam, const FireS3dItem* scene) {
    S3dVec3 lo = s3d_v3(1e30f, 1e30f, 1e30f), hi = s3d_v3(-1e30f, -1e30f, -1e30f);
    s3d_size i;
    if (L->shadowLight < 0) return;
    for (i = 0; i < scene->objectN; i++) {
        FireS3dItem* o = fire_s3d_itemAt(scene->objects[i], FIRE_S3D_OBJECT);
        S3dMesh* m;
        S3dTexture* tex;
        S3dObjectParams op;
        S3dSurface s;
        S3dMat4 model, normalM;
        int c;
        S3dVec3 blo, bhi;
        if (!fire_s3d_shown(o) || !fire_s3d_objectOf(o, &m, &tex, &op, &s) || !s.castShadows || s.opacity < 1 || !fire_s3d_bounds(o, &blo, &bhi)) continue;
        s3d_objectMatrices(cam, &op, &s, &model, &normalM);
        for (c = 0; c < 8; c++) {
            S3dVec3 q = s3d_transformPoint(&model, s3d_v3((c & 1) ? bhi.x : blo.x, (c & 2) ? bhi.y : blo.y, (c & 4) ? bhi.z : blo.z));
            lo = s3d_v3(s3d_minf(lo.x, q.x), s3d_minf(lo.y, q.y), s3d_minf(lo.z, q.z));
            hi = s3d_v3(s3d_maxf(hi.x, q.x), s3d_maxf(hi.y, q.y), s3d_maxf(hi.z, q.z));
        }
    }
    s3d_leanShadows(L, lo, hi, (int)(float)scene->n[SN_SHADOWRES]);
}



static void fire_s3d_lightOf(S3dLight* light, int64_t kind, int64_t color, Real intensity, const Real* pos, const Real* dir, Real range, Real cutoff, int shadows, int64_t layers) {
    light->kind = (int)kind;
    light->color = s3d_v3((float)fire_s3d_channel(color, 0), (float)fire_s3d_channel(color, 8), (float)fire_s3d_channel(color, 16));
    light->intensity = (float)intensity;
    light->pos = s3d_v3((float)pos[0], (float)pos[1], (float)pos[2]);
    light->dir = s3d_normalize(s3d_v3((float)dir[0], (float)dir[1], (float)dir[2]));
    light->range = (float)range;
    light->cutoff = cutoff > 0 ? (float)cutoff : 0.0f;
    light->castShadows = shadows;
    light->mask = (int)(float)layers;
}

static S3dCamera fire_s3d_cameraOf(const FireS3dItem* c) {
    S3dCamera cam;
    cam.pos = s3d_v3((float)c->f[CF_X], (float)c->f[CF_X + 1], (float)c->f[CF_X + 2]);
    cam.rx = (float)c->f[CF_RX]; cam.ry = (float)c->f[CF_RX + 1]; cam.rz = (float)c->f[CF_RX + 2];
    cam.fovY = (float)c->f[CF_FOV]; cam.nearPlane = (float)c->f[CF_NEAR]; cam.farPlane = (float)c->f[CF_FAR];
    return cam;
}

/* The lights of a scene: its ambient light first, then the ones that are on (`*n` of them); NULL when the memory is gone. */
static S3dLight* fire_s3d_lightsOf(const FireS3dItem* s, s3d_size* n) {
    static const Real zero3[3] = { 0, 0, 0 };
    S3dLight* ls = (S3dLight*)S3D_MALLOC(sizeof(S3dLight) * (s->lightN + 1));
    s3d_size i;
    *n = 0;
    if (ls == NULL) return NULL;
    fire_s3d_lightOf(&ls[(*n)++], S3D_LIGHT_AMBIENT, s->n[SN_AMBIENT], s->f[0], zero3, zero3, 1, 0, 0, 16777215);
    for (i = 0; i < s->lightN; i++) {
        FireS3dItem* L = fire_s3d_itemAt(s->lights[i], FIRE_S3D_LIGHT);
        if (!L || !L->alive || !L->n[LN_ENABLED]) continue;
        fire_s3d_lightOf(&ls[(*n)++], L->n[LN_KIND], L->n[LN_COLOR], L->f[LF_INTENSITY], &L->f[LF_X], &L->f[LF_DX], L->f[LF_RANGE], L->f[LF_CUTOFF], L->n[LN_CAST] && L->n[LN_KIND] != S3D_LIGHT_AMBIENT, L->n[LN_LAYERS]);
    }
    return ls;
}

/* ---- physics (scene3d.physics, s3d_physics.h): a body belongs to an object; Scene.Advance steps the bodies of the scene and its joints ---- */
#define FIRE_S3D_STEP ((Real)1 / (Real)60)
/* the model matrix of an object as it stands now */
static int fire_s3d_modelOf(FireS3dItem* o, S3dMat4* model) {
    S3dMesh* m;
    S3dTexture* tex;
    S3dObjectParams op;
    S3dSurface s;
    S3dCamera cam;
    S3dMat4 nm;
    if (!fire_s3d_objectOf(o, &m, &tex, &op, &s)) return 0;
    memset(&cam, 0, sizeof cam);
    s.billboard = 0;
    s3d_objectMatrices(&cam, &op, &s, model, &nm);
    return 1;
}
/* the box of an object in the world (its corners turned and moved) */
static int fire_s3d_worldBox(FireS3dItem* o, S3dVec3* lo, S3dVec3* hi) {
    S3dVec3 blo, bhi;
    S3dMat4 model;
    int c;
    if (!fire_s3d_bounds(o, &blo, &bhi) || !fire_s3d_modelOf(o, &model)) return 0;
    *lo = s3d_v3(1e30f, 1e30f, 1e30f); *hi = s3d_v3(-1e30f, -1e30f, -1e30f);
    for (c = 0; c < 8; c++) {
        S3dVec3 q = s3d_transformPoint(&model, s3d_v3((c & 1) ? bhi.x : blo.x, (c & 2) ? bhi.y : blo.y, (c & 4) ? bhi.z : blo.z));
        *lo = s3d_v3(s3d_minf(lo->x, q.x), s3d_minf(lo->y, q.y), s3d_minf(lo->z, q.z));
        *hi = s3d_v3(s3d_maxf(hi->x, q.x), s3d_maxf(hi->y, q.y), s3d_maxf(hi->z, q.z));
    }
    return 1;
}
static S3dVec3 fire_s3d_objAt(const FireS3dItem* o) { return s3d_v3((float)o->f[OF_PX], (float)o->f[OF_PX + 1], (float)o->f[OF_PX + 2]); }
static void fire_s3d_bodyKey(FireS3dItem* o, S3dBody* b) { int k; for (k = 0; k < 12; k++) b->key[k] = (float)o->f[k]; }
/* whether the object was turned or scaled (or, for triangles in the world, moved) since its shape was made */
static int fire_s3d_bodyKeyChanged(FireS3dItem* o, S3dBody* b) {
    int k;
    for (k = b->shape == S3D_SHAPE_MESH ? 0 : 3; k < 12; k++) if (b->key[k] != (float)o->f[k]) return 1;
    return 0;
}
/* The shape fitted to what the object shows: a body that turns gets the object's own box (its centre and half sizes in the object's turn, the turn as its
 * own); any other the box around the object in the world (a sphere in it, an upright capsule in it). */
static void fire_s3d_bodyFit(FireS3dItem* o, S3dBody* b) {
    S3dVec3 at = fire_s3d_objAt(o), lo, hi, h;
    if (b->rotates) {
        S3dMesh* m;
        S3dTexture* tex;
        S3dObjectParams op;
        S3dSurface s;
        S3dVec3 blo, bhi;
        b->local = h = s3d_v3(0, 0, 0);
        if (fire_s3d_bounds(o, &blo, &bhi) && fire_s3d_objectOf(o, &m, &tex, &op, &s)) {
            S3dVec3 mid = s3d_scale(s3d_add(blo, bhi), 0.5f);
            b->local = s3d_v3(op.scale.x * (mid.x - op.pivot.x), op.scale.y * (mid.y - op.pivot.y), op.scale.z * (mid.z - op.pivot.z));
            h = s3d_v3(fabsf(op.scale.x) * (bhi.x - blo.x) * 0.5f, fabsf(op.scale.y) * (bhi.y - blo.y) * 0.5f, fabsf(op.scale.z) * (bhi.z - blo.z) * 0.5f);
        }
        s3d_qFromEuler((float)o->f[OF_RX], (float)o->f[OF_RX + 1], (float)o->f[OF_RX + 2], b->q);
    } else {
        if (!fire_s3d_worldBox(o, &lo, &hi)) lo = hi = at;
        h = s3d_scale(s3d_sub(hi, lo), 0.5f);
        b->local = s3d_sub(s3d_scale(s3d_add(lo, hi), 0.5f), at);
        b->q[0] = 1; b->q[1] = b->q[2] = b->q[3] = 0;
    }
    s3d_qMatrix(b->q, b->R);
    if (b->shape == S3D_SHAPE_SPHERE) b->half = s3d_v3(s3d_max3f(h.x, h.y, h.z), 0, 0);
    else if (b->shape == S3D_SHAPE_CAPSULE) { float r = s3d_maxf(h.x, h.z); b->half = s3d_v3(r, s3d_maxf(0, h.y - r), 0); }
    else b->half = h;
    s3d_vrot(&b->c, b->R, &b->local); s3d_vadd(&b->c, &b->c, &at);
    s3d_bodyInertia(b);
    fire_s3d_bodyKey(o, b);
}
/* the triangles of a static (or kinematic) mesh body in the world - or, for a terrain, its heights, where it stands and its box */
static int fire_s3d_bodyMesh(FireS3dItem* o, S3dBody* b) {
    S3dMat4 model;
    S3dModel* md = fire_s3d_objModel(o);
    float* v = NULL;
    uint32_t* idx = NULL;
    s3d_size vN = 0, iN = 0, vCap = 0, iCap = 0, i;
    int p, parts;
    s3d_soupFree(b->soup); b->soup = NULL; b->hasHeights = 0;
    fire_s3d_bodyKey(o, b);
    b->q[0] = 1; b->q[1] = b->q[2] = b->q[3] = 0; s3d_qMatrix(b->q, b->R);
    b->local = s3d_v3(0, 0, 0); b->c = fire_s3d_objAt(o);
    if (!fire_s3d_modelOf(o, &model)) return 0;
    if (o->terrain) {
        S3dHeights* h = &b->heights;
        s3d_size k, n = (s3d_size)o->tCols * (s3d_size)o->tRows;
        float maxH = o->terrain[0], hw, hd;
        int c;
        h->H = o->terrain; h->cols = o->tCols; h->rows = o->tRows; h->hard = o->tHard; h->cell = o->tCell; h->step = o->tStep;
        h->minH = o->terrain[0];
        for (k = 1; k < n; k++) { if (o->terrain[k] < h->minH) h->minH = o->terrain[k]; if (o->terrain[k] > maxH) maxH = o->terrain[k]; }
        if (h->hard && h->minH > 0) h->minH = 0;
        h->model = model; h->inv = s3d_affineInverse(&model);
        hw = (float)(h->hard ? h->cols : h->cols - 1) * h->cell * 0.5f; hd = (float)(h->hard ? h->rows : h->rows - 1) * h->cell * 0.5f;
        h->lo = s3d_v3(1e30f, 1e30f, 1e30f); h->hi = s3d_v3(-1e30f, -1e30f, -1e30f);
        for (c = 0; c < 8; c++) {
            S3dVec3 q = s3d_transformPoint(&model, s3d_v3((c & 1) ? hw : -hw, (c & 2) ? maxH * h->step : h->minH * h->step, (c & 4) ? hd : -hd));
            h->lo = s3d_v3(s3d_minf(h->lo.x, q.x), s3d_minf(h->lo.y, q.y), s3d_minf(h->lo.z, q.z));
            h->hi = s3d_v3(s3d_maxf(h->hi.x, q.x), s3d_maxf(h->hi.y, q.y), s3d_maxf(h->hi.z, q.z));
        }
        b->hasHeights = 1;
        return 1;
    }
    parts = md ? md->partN : 1;
    {
        S3dMat4* mats = NULL;
        if (md) {
            S3dMesh* m0;
            S3dTexture* tex;
            S3dObjectParams op;
            S3dSurface s;
            S3dCamera cam;
            memset(&cam, 0, sizeof cam);
            if (!fire_s3d_objectOf(o, &m0, &tex, &op, &s) || (mats = fire_s3d_partMatrices(o, md, &cam, &op, &s)) == NULL) return 0;
        }
        for (p = 0; p < parts; p++) {
            S3dMesh* m = md ? md->parts[p].mesh : fire_s3d_objMesh(o);
            S3dMat4* mm = md ? &mats[p] : &model;
            s3d_size n, base = vN;
            if (m == NULL) continue;
            n = m->posN / 3;
            if (!S3D_GROW(v, vCap, (vN + n) * 3) || !S3D_GROW(idx, iCap, iN + m->idxN)) { S3D_FREE(v); S3D_FREE(idx); S3D_FREE(mats); return 0; }
            for (i = 0; i < n; i++) {
                S3dVec3 q = s3d_transformPoint(mm, s3d_meshPos(m, i));
                v[vN * 3] = q.x; v[vN * 3 + 1] = q.y; v[vN * 3 + 2] = q.z; vN++;
            }
            for (i = 0; i < m->idxN; i++) idx[iN++] = (uint32_t)(base + s3d_meshIdx(m, i));
        }
        S3D_FREE(mats);
    }
    if (iN >= 3) b->soup = s3d_soupNew(v, vN, idx, iN);
    S3D_FREE(v); S3D_FREE(idx);
    return b->soup != NULL;
}
/* The body takes the object as the program left it: turned or scaled anew (the shape again), moved (a kinematic one: that is its velocity). */
static void fire_s3d_bodyTake(FireS3dItem* o, S3dBody* b, Real dt) {
    S3dVec3 at;
    if (fire_s3d_bodyKeyChanged(o, b)) {
        if (b->shape == S3D_SHAPE_MESH) fire_s3d_bodyMesh(o, b);
        else fire_s3d_bodyFit(o, b);
        s3d_wake(b);
    }
    if (b->shape == S3D_SHAPE_MESH) return;
    s3d_vrot(&at, b->R, &b->local); at = s3d_add(fire_s3d_objAt(o), at);
    b->moved = b->kind == S3D_BODY_KINEMATIC && dt > 0 ? s3d_add(b->vel, s3d_scale(s3d_sub(at, b->c), (float)(1 / dt))) : b->vel;
    if (s3d_dot(s3d_sub(at, b->c), s3d_sub(at, b->c)) > 1e-6f) { b->c = at; s3d_wake(b); }
}
/* and back: the object's position (and turn) from the body's */
static void fire_s3d_bodyGive(FireS3dItem* o, S3dBody* b) {
    S3dVec3 at;
    s3d_vrot(&at, b->R, &b->local); s3d_vsub(&at, &b->c, &at);
    o->f[OF_PX] = at.x; o->f[OF_PX + 1] = at.y; o->f[OF_PX + 2] = at.z;
    if (b->rotates) {
        float rx, ry, rz;
        s3d_eulerOf(b->R, &rx, &ry, &rz);
        o->f[OF_RX] = rx; o->f[OF_RX + 1] = ry; o->f[OF_RX + 2] = rz;
    }
    fire_s3d_bodyKey(o, b);
}

/* The scene's time goes on for its bodies: in steps of 1/60 s (at most 8 in one call - a long pause does not make the world race). */
static void fire_s3d_physicsAdvance(FireS3dItem* s, Real dt) {
    S3dBody** list;
    FireS3dItem** owners;
    S3dJoint* joints = NULL;
    s3d_size i;
    int n = 0, k, steps = 0, jn = 0;
    if (dt <= 0) return;
    list = (S3dBody**)S3D_MALLOC(sizeof(S3dBody*) * (s->objectN + 1));
    owners = (FireS3dItem**)S3D_MALLOC(sizeof(FireS3dItem*) * (s->objectN + 1));
    if (s->jointN > 0) joints = (S3dJoint*)S3D_MALLOC(sizeof(S3dJoint) * s->jointN);
    if (list == NULL || owners == NULL || (s->jointN > 0 && joints == NULL)) { S3D_FREE(list); S3D_FREE(owners); S3D_FREE(joints); return; }
    for (i = 0; i < s->objectN; i++) {
        FireS3dItem* o = fire_s3d_itemAt(s->objects[i], FIRE_S3D_OBJECT);
        if (!o || !o->alive || o->body == NULL) continue;
        fire_s3d_bodyTake(o, o->body, dt);
        list[n] = o->body; owners[n] = o; n++;
    }
    for (i = 0; i < s->jointN; i++) {
        FireS3dJointRec* r = &s->joints[i];
        FireS3dItem* a = r->alive ? fire_s3d_itemAt(r->a, FIRE_S3D_OBJECT) : NULL;
        FireS3dItem* b = r->alive && r->b ? fire_s3d_itemAt(r->b, FIRE_S3D_OBJECT) : NULL;
        if (!a || !a->alive || !a->body || (r->b && (!b || !b->alive || !b->body))) continue;
        joints[jn].kind = r->kind; joints[jn].a = a->body; joints[jn].b = b ? b->body : NULL; joints[jn].la = r->la; joints[jn].lb = r->lb;
        joints[jn].length = r->length; joints[jn].stiffness = r->stiffness; joints[jn].damping = r->damping;
        jn++;
    }
    s->acc += dt;
    while (s->acc >= FIRE_S3D_STEP && steps < 8) {
        S3dVec3 g;
        s3d_vset(&g, 0, -(float)s->f[SF_GRAVITY], 0);
        s3d_physicsStep(list, n, joints, jn, &g, (float)FIRE_S3D_STEP);
        s->acc -= FIRE_S3D_STEP;
        steps++;
    }
    if (steps == 8) s->acc = 0;
    /* (a kinematic body of triangles that moved gets them anew at the next call: its key still says where they were made) */
    for (k = 0; k < n; k++) if (list[k]->kind != S3D_BODY_STATIC && list[k]->shape != S3D_SHAPE_MESH) fire_s3d_bodyGive(owners[k], list[k]);
    S3D_FREE(list); S3D_FREE(owners); S3D_FREE(joints);
}

/* The object gets a body: kind 0 static, 1 dynamic, 2 kinematic, 3 a character (a dynamic capsule that walks); shape 0 its triangles (static and kinematic only),
 * 1 a box, 2 a sphere, 3 a capsule - fitted to what it shows. A dynamic box or sphere turns. false: no such object, or no memory. */
static Value fire_s3d_Body(Value h, Value kind, Value shape) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    S3dBody* b;
    if (!it || kind.i < 0 || kind.i > 3 || shape.i < 0 || shape.i > 3) return Bool(false);
    if ((b = s3d_bodyNew()) == NULL) return Bool(false);
    if (it->more && it->more->parent) fire_s3d_partGo(it);   /* (the physics places it from now on: it falls off its parent, where it is) */
    g_s3dPhysics = fire_s3d_physicsAdvance; g_s3dBodyFree = s3d_bodyFree;
    b->id = h.i;
    b->kind = kind.i == 3 ? S3D_BODY_DYNAMIC : (int)kind.i;
    b->character = kind.i == 3;
    b->shape = kind.i == 3 ? S3D_SHAPE_CAPSULE : (int)shape.i;
    if (b->shape == S3D_SHAPE_MESH && b->kind == S3D_BODY_DYNAMIC) b->shape = S3D_SHAPE_BOX;
    if (b->kind != S3D_BODY_DYNAMIC) b->invMass = 0;
    if (b->character) { b->bounce = 0; b->friction = 0; }
    b->rotates = b->kind == S3D_BODY_DYNAMIC && !b->character && (b->shape == S3D_SHAPE_BOX || b->shape == S3D_SHAPE_SPHERE);
    b->twoSided = it->n[ON_TWOSIDED] != 0 || (it->mat && fire_s3d_itemAt(it->mat, FIRE_S3D_MATERIAL) && fire_s3d_itemAt(it->mat, FIRE_S3D_MATERIAL)->n[MN_TWOSIDED]);
    if (b->shape == S3D_SHAPE_MESH) { if (!fire_s3d_bodyMesh(it, b)) { s3d_bodyFree(b); return Bool(false); } }
    else fire_s3d_bodyFit(it, b);
    s3d_bodyFree(it->body);
    it->body = b;
    return Bool(true);
}
static Value fire_s3d_BodyRemove(Value h) {
    FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT);
    if (!it || !it->body) return Bool(false);
    s3d_bodyFree(it->body); it->body = NULL;
    return Bool(true);
}
/* The numbers of a body: 0 mass (kg; 0: it cannot be moved), 1 bounce, 2 friction, 3 damping, 4 gravity (times the scene's), 5..7 velocity, 8..10 the size of the shape
 * (a box: half its sizes; a sphere: 8 the radius; a capsule: 8 the radius, 9 half its middle), 11..13 its centre from the position, 14 step height, 15 the steepest slope
 * (radians), 16, 17 walk x, z (m/s), 18 jump (m/s), 19 trigger, 24 whether it turns, 25..27 angular velocity (rad/s), 28 angular damping, 29 asleep;
 * read only: 20 on the ground, 21 kind, 22 shape, 23 how many it touches. Setting anything wakes it. */
static S3dBody* fire_s3d_bodyAt(Value h) { FireS3dItem* it = fire_s3d_itemAt(h.i, FIRE_S3D_OBJECT); return it ? it->body : NULL; }
static S3dBody* fire_s3d_bodyOf(int32_t h) { FireS3dItem* it = fire_s3d_itemAt(h, FIRE_S3D_OBJECT); return it ? it->body : NULL; }
static bool fire_s3d_BodySet(int32_t h, int32_t slot, Real value) {
    FireS3dItem* it = fire_s3d_itemAt(h, FIRE_S3D_OBJECT);
    S3dBody* b = it ? it->body : NULL;
    float v = (float)value;
    if (!b) return false;
    s3d_wake(b);
    switch ((int)slot) {
        case 0: b->invMass = b->kind == S3D_BODY_DYNAMIC && v > 0 ? 1 / v : 0; s3d_bodyInertia(b); break;
        case 1: b->bounce = v; break;
        case 2: b->friction = v; break;
        case 3: b->damping = v; break;
        case 4: b->gravity = v; break;
        case 5: b->vel.x = v; break;
        case 6: b->vel.y = v; break;
        case 7: b->vel.z = v; break;
        case 8: b->half.x = v; s3d_bodyInertia(b); break;
        case 9: b->half.y = v; s3d_bodyInertia(b); break;
        case 10: b->half.z = v; s3d_bodyInertia(b); break;
        case 11: b->local.x = v; break;
        case 12: b->local.y = v; break;
        case 13: b->local.z = v; break;
        case 14: b->stepHeight = v; break;
        case 15: b->slopeCos = cosf(v); break;
        case 16: b->walkX = v; break;
        case 17: b->walkZ = v; break;
        case 18: b->jump = v; break;
        case 19: b->trigger = v != 0; break;
        case 24:
            if ((v != 0) != (b->rotates != 0) && b->kind == S3D_BODY_DYNAMIC && !b->character && (b->shape == S3D_SHAPE_BOX || b->shape == S3D_SHAPE_SPHERE)) {
                b->rotates = v != 0; b->w = s3d_v3(0, 0, 0); fire_s3d_bodyFit(it, b);
            }
            break;
        case 25: b->w.x = v; break;
        case 26: b->w.y = v; break;
        case 27: b->w.z = v; break;
        case 28: b->angularDamping = v; break;
        case 29: if (v != 0 && b->kind == S3D_BODY_DYNAMIC) { b->asleep = 1; b->vel = b->w = s3d_v3(0, 0, 0); } break;
        default: return false;
    }
    return true;
}
static Real fire_s3d_BodyGet(int32_t h, int32_t slot) {
    S3dBody* b = fire_s3d_bodyOf(h);
    float v = 0;
    if (!b) return (Real)0;
    switch ((int)slot) {
        case 0: v = b->invMass > 0 ? 1 / b->invMass : 0; break;
        case 1: v = b->bounce; break;
        case 2: v = b->friction; break;
        case 3: v = b->damping; break;
        case 4: v = b->gravity; break;
        case 5: v = b->vel.x; break;
        case 6: v = b->vel.y; break;
        case 7: v = b->vel.z; break;
        case 8: v = b->half.x; break;
        case 9: v = b->half.y; break;
        case 10: v = b->half.z; break;
        case 11: v = b->local.x; break;
        case 12: v = b->local.y; break;
        case 13: v = b->local.z; break;
        case 14: v = b->stepHeight; break;
        case 15: v = acosf(b->slopeCos < -1 ? -1 : b->slopeCos > 1 ? 1 : b->slopeCos); break;
        case 16: v = b->walkX; break;
        case 17: v = b->walkZ; break;
        case 18: v = b->jump; break;
        case 19: v = (float)b->trigger; break;
        case 20: v = (float)b->onGround; break;
        case 21: v = (float)(b->character ? 3 : b->kind); break;
        case 22: v = (float)b->shape; break;
        case 23: v = (float)b->touchN; break;
        case 24: v = (float)b->rotates; break;
        case 25: v = b->w.x; break;
        case 26: v = b->w.y; break;
        case 27: v = b->w.z; break;
        case 28: v = b->angularDamping; break;
        case 29: v = (float)b->asleep; break;
        default: break;
    }
    return (Real)v;
}
/* The object the body touched in the last step (i: 0 .. how many - 1; 0 none) - and whether it touched `other`. */
static Value fire_s3d_BodyTouch(Value h, Value i) {
    S3dBody* b = fire_s3d_bodyAt(h);
    return Int(b && i.i >= 0 && i.i < b->touchN ? b->touch[i.i] : 0);
}
static Value fire_s3d_BodyTouches(Value h, Value other) {
    S3dBody* b = fire_s3d_bodyAt(h);
    int k;
    if (!b) return Bool(false);
    for (k = 0; k < b->touchN; k++) if (b->touch[k] == other.i) return Bool(true);
    return Bool(false);
}

/* ---- joints: kept by the scene (they join two of its objects, or one and a point of the world) ---- */
/* where the middle of an object's body is now (as the program left the object) */
static S3dVec3 fire_s3d_bodyCentre(FireS3dItem* o) { S3dVec3 r; s3d_vrot(&r, o->body->R, &o->body->local); return s3d_add(fire_s3d_objAt(o), r); }
/* A joint: kind 0 a rope, 1 a rod, 2 a spring between the objects a and b (b 0: to the point x, y, z of the world) at their middles; length <= 0: as far as they
 * are apart now. Returns its number (1, 2, ...) or 0 (no such objects, no bodies, no memory). */
static Value fire_s3d_Joint(Value scene, Value kind, Value a, Value b, Value x, Value y, Value z, Value length, Value stiffness, Value damping) {
    FireS3dItem* s = fire_s3d_itemAt(scene.i, FIRE_S3D_SCENE);
    FireS3dItem* oa = fire_s3d_itemAt(a.i, FIRE_S3D_OBJECT);
    FireS3dItem* ob = b.i ? fire_s3d_itemAt(b.i, FIRE_S3D_OBJECT) : NULL;
    FireS3dJointRec r;
    s3d_size i;
    if (!s || !oa || !oa->body || (b.i && (!ob || !ob->body)) || kind.i < 0 || kind.i > 2) return Int(0);
    memset(&r, 0, sizeof r);
    r.kind = (int)kind.i; r.alive = 1; r.a = a.i; r.b = b.i;
    r.lb = ob ? s3d_v3(0, 0, 0) : s3d_v3((float)toR(x), (float)toR(y), (float)toR(z));
    r.length = (float)toR(length);
    if (r.length <= 0) r.length = s3d_length(s3d_sub(ob ? fire_s3d_bodyCentre(ob) : r.lb, fire_s3d_bodyCentre(oa)));
    r.stiffness = (float)toR(stiffness); r.damping = (float)toR(damping);
    s3d_wake(oa->body); if (ob) s3d_wake(ob->body);
    for (i = 0; i < s->jointN; i++) if (!s->joints[i].alive) { s->joints[i] = r; return Int((int64_t)i + 1); }
    if (!S3D_GROW(s->joints, s->jointCap, s->jointN + 1)) return Int(0);
    s->joints[s->jointN++] = r;
    return Int((int64_t)s->jointN);
}
/* 0 length, 1 stiffness, 2 damping; set 3: the joint goes; get 3: how far apart the two ends are now, 4: whether it is there */
static FireS3dJointRec* fire_s3d_jointAt(Value scene, Value id) {
    FireS3dItem* s = fire_s3d_itemAt(scene.i, FIRE_S3D_SCENE);
    return s && id.i >= 1 && (s3d_size)id.i <= s->jointN ? &s->joints[id.i - 1] : NULL;
}
static Value fire_s3d_JointSet(Value scene, Value id, Value slot, Value value) {
    FireS3dJointRec* r = fire_s3d_jointAt(scene, id);
    if (!r || !r->alive) return Bool(false);
    if (slot.i == 0) r->length = (float)toR(value);
    else if (slot.i == 1) r->stiffness = (float)toR(value);
    else if (slot.i == 2) r->damping = (float)toR(value);
    else if (slot.i == 3) r->alive = 0;
    else return Bool(false);
    return Bool(true);
}
static Value fire_s3d_JointGet(Value scene, Value id, Value slot) {
    FireS3dJointRec* r = fire_s3d_jointAt(scene, id);
    if (!r) return Float((Real)0);
    if (slot.i == 0) return Float((Real)r->length);
    if (slot.i == 1) return Float((Real)r->stiffness);
    if (slot.i == 2) return Float((Real)r->damping);
    if (slot.i == 4) return Float((Real)r->alive);
    if (slot.i == 3 && r->alive) {
        FireS3dItem* a = fire_s3d_itemAt(r->a, FIRE_S3D_OBJECT);
        FireS3dItem* b = r->b ? fire_s3d_itemAt(r->b, FIRE_S3D_OBJECT) : NULL;
        if (!a || !a->body || (r->b && (!b || !b->body))) return Float((Real)0);
        return Float((Real)s3d_length(s3d_sub(b ? fire_s3d_bodyCentre(b) : r->lb, fire_s3d_bodyCentre(a))));
    }
    return Float((Real)0);
}

/* The first body of the scene a ray meets (from x, y, z towards dx, dy, dz, up to `max` meters): the handle of its object (0 none); RayInfo tells the rest. */
static FIRE_TLS S3dRayHit g_s3dRay;   /* (per fire thread: RayInfo reads the ray of the same thread) */
static Value fire_s3d_Raycast(Value scene, Value x, Value y, Value z, Value dx, Value dy, Value dz, Value max) {
    FireS3dItem* s = fire_s3d_itemAt(scene.i, FIRE_S3D_SCENE);
    S3dBody** list;
    int64_t* ids;
    s3d_size i;
    int n = 0, found;
    S3dVec3 d = s3d_v3((float)toR(dx), (float)toR(dy), (float)toR(dz));
    int64_t result = 0;
    memset(&g_s3dRay, 0, sizeof g_s3dRay);
    if (!s || s3d_length(d) < 1e-12f) return Int(0);
    d = s3d_normalize(d);
    list = (S3dBody**)S3D_MALLOC(sizeof(S3dBody*) * (s->objectN + 1));
    ids = (int64_t*)S3D_MALLOC(sizeof(int64_t) * (s->objectN + 1));
    if (list == NULL || ids == NULL) { S3D_FREE(list); S3D_FREE(ids); return Int(0); }
    for (i = 0; i < s->objectN; i++) {
        FireS3dItem* o = fire_s3d_itemAt(s->objects[i], FIRE_S3D_OBJECT);
        if (!o || !o->alive || !o->body) continue;
        fire_s3d_bodyTake(o, o->body, 0);
        list[n] = o->body; ids[n] = s->objects[i]; n++;
    }
    {
        S3dVec3 o = s3d_v3((float)toR(x), (float)toR(y), (float)toR(z));
        found = s3d_raycast(list, n, &o, &d, (float)toR(max), -1, &g_s3dRay);
    }
    if (found >= 0) result = ids[found];
    S3D_FREE(list); S3D_FREE(ids);
    return Int(result);
}
/* the last ray's hit: 0 distance, 1..3 the point, 4..6 the normal */
static Real fire_s3d_RayInfo(int32_t k) {
    float v = k == 0 ? g_s3dRay.dist : k == 1 ? g_s3dRay.point.x : k == 2 ? g_s3dRay.point.y : k == 3 ? g_s3dRay.point.z
            : k == 4 ? g_s3dRay.normal.x : k == 5 ? g_s3dRay.normal.y : k == 6 ? g_s3dRay.normal.z : 0;
    return (Real)v;
}

/* ---- picking (Camera.Pick): what the camera shows at a point of the picture, without physics ---- */
/* The nearest triangle of a mesh that the ray from `eye` along `d` (its length: one meter of depth) meets nearer than *best (depths): 1 and *best, *normal. The ball around the box first, then the
 * triangles in the world - a mesh that is flat, turned over or part of something needs nothing of its own. */
static int fire_s3d_pickMesh(const S3dMesh* m, const S3dMat4* model, int twoSided, S3dVec3 eye, S3dVec3 d, float nearest, float* best, S3dVec3* normal) {
    s3d_size n = m->posN / 3, t;
    S3dVec3 mid = s3d_scale(s3d_add(m->bmin, m->bmax), 0.5f), half = s3d_scale(s3d_sub(m->bmax, m->bmin), 0.5f), c = s3d_transformPoint(model, mid), to = s3d_sub(c, eye), off;
    S3dVec3 *w, ax = s3d_transformDir(model, s3d_v3(half.x, 0, 0)), ay = s3d_transformDir(model, s3d_v3(0, half.y, 0)), az = s3d_transformDir(model, s3d_v3(0, 0, half.z));
    float r = s3d_length(ax) + s3d_length(ay) + s3d_length(az);
    int hit = 0;
    off = s3d_sub(to, s3d_scale(d, s3d_dot(to, d) / s3d_dot(d, d)));   /* (from the ray to the middle) */
    if (s3d_length(off) > r) return 0;
    w = (S3dVec3*)S3D_MALLOC((n + 1) * sizeof(S3dVec3));
    if (w == NULL) return 0;
    for (t = 0; t < n; t++) w[t] = s3d_transformPoint(model, s3d_meshPos(m, t));
    for (t = 0; t + 2 < m->idxN; t += 3) {
        uint32_t i0 = s3d_meshIdx(m, t), i1 = s3d_meshIdx(m, t + 1), i2 = s3d_meshIdx(m, t + 2);
        S3dVec3 e1, e2, nn, s, q;
        float det, u, v, depth;
        if (i0 >= n || i1 >= n || i2 >= n) continue;
        e1 = s3d_sub(w[i1], w[i0]); e2 = s3d_sub(w[i2], w[i0]);
        nn = s3d_cross(e1, e2);
        det = -s3d_dot(nn, d);                       /* (above 0: its front shows) */
        if (det == 0 || (det < 0 && !twoSided)) continue;
        s = s3d_sub(eye, w[i0]);
        q = s3d_cross(s, d);
        u = s3d_dot(e2, q) / det; v = -s3d_dot(e1, q) / det;
        if (u < 0 || v < 0 || u + v > 1) continue;
        depth = s3d_dot(nn, s) / det;
        if (depth < nearest || depth >= *best) continue;
        *best = depth;
        *normal = s3d_normalize(det > 0 ? nn : s3d_scale(nn, -1.0f));
        hit = 1;
    }
    S3D_FREE(w);
    return hit;
}
/* The object that the camera shows at (x, y) of a picture of w x h: its handle, 0 none (RayInfo tells the rest). What Render would draw there: visible objects between Near and Far, a model at
 * its place in the animation, a coarser mesh in the distance, billboards; not backdrops. */
static Value fire_s3d_Pick(Value camera, Value scene, Value width, Value height, Value x, Value y) {
    FireS3dItem* c = fire_s3d_itemAt(camera.i, FIRE_S3D_CAMERA);
    FireS3dItem* s = fire_s3d_itemAt(scene.i, FIRE_S3D_SCENE);
    S3dCamera cam;
    S3dVec3 d, n;
    S3dMat4 turn;
    float best, tf;
    s3d_size i;
    int64_t result = 0;
    memset(&g_s3dRay, 0, sizeof g_s3dRay);
    if (!c || !s || width.i <= 0 || height.i <= 0) return Int(0);
    cam = fire_s3d_cameraOf(c);
    tf = tanf(cam.fovY * 0.5f);
    d = s3d_v3((2 * (float)toR(x) / (float)width.i - 1) * tf * (float)width.i / (float)height.i, (1 - 2 * (float)toR(y) / (float)height.i) * tf, -1);
    turn = s3d_rotationXYZ(cam.rx, cam.ry, cam.rz);
    d = s3d_transformDir(&turn, d);
    best = cam.farPlane;
    for (i = 0; i < s->objectN; i++) {
        FireS3dItem* o = fire_s3d_itemAt(s->objects[i], FIRE_S3D_OBJECT);
        S3dMesh* m;
        S3dTexture* tex;
        S3dObjectParams op;
        S3dSurface sf;
        S3dMat4 model, normalM;
        S3dModel* md;
        int hit = 0;
        if (!fire_s3d_shown(o) || !fire_s3d_objectOf(o, &m, &tex, &op, &sf) || sf.background || sf.opacity <= 0) continue;
        md = g_s3dLodOf && g_s3dLodOf(o, &cam, &op, &sf, &m) ? NULL : fire_s3d_objModel(o);
        if (md == NULL) {
            if (m == NULL) continue;
            s3d_objectMatrices(&cam, &op, &sf, &model, &normalM);
            hit = fire_s3d_pickMesh(m, &model, sf.twoSided, cam.pos, d, cam.nearPlane, &best, &n);
        } else {
            S3dMat4* mats = fire_s3d_partMatrices(o, md, &cam, &op, &sf);
            int k;
            for (k = 0; mats && k < md->partN; k++)
                if (md->parts[k].mesh) hit |= fire_s3d_pickMesh(md->parts[k].mesh, &mats[k], sf.twoSided, cam.pos, d, cam.nearPlane, &best, &n);
            S3D_FREE(mats);
        }
        if (hit) { result = s->objects[i]; g_s3dRay.normal = n; }
    }
    if (result) {
        g_s3dRay.dist = best * s3d_length(d);
        g_s3dRay.point = s3d_add(cam.pos, s3d_scale(d, best));
    }
    return Int(result);
}

/* ---- the effects of a picture (s3d_effects.h): fog, particles, tint ---- */
/* The time goes on for all objects of a scene by dt seconds (Object.Advance for each of them). */
static Value fire_s3d_SceneAdvance(Value scene, Value dt) {
    FireS3dItem* s = fire_s3d_itemAt(scene.i, FIRE_S3D_SCENE);
    s3d_size i;
    if (!s) return Bool(false);
    for (i = 0; i < s->objectN; i++) {
        FireS3dItem* o = fire_s3d_itemAt(s->objects[i], FIRE_S3D_OBJECT);
        if (o && o->alive) fire_s3d_objAdvance(s->objects[i], o, toR(dt));
    }
    if (g_s3dPhysics) g_s3dPhysics(s, toR(dt));
    return Bool(true);
}
/* The effects of the scene for a picture of w x h: 0 none (nothing to do); the splats are the caller's to free (fx->splats). */
static int fire_s3d_fxOf(const FireS3dItem* s, const S3dCamera* cam, int w, int h, S3dFx* fx) {
    S3dEmitter* list[64];
    s3d_size i, en = 0;
    memset(fx, 0, sizeof(*fx));
    fx->fogStart = (float)s->f[SF_FOGSTART]; fx->fogEnd = (float)s->f[SF_FOGEND]; fx->fogColor = (uint32_t)s->n[SN_FOGCOLOR];
    fx->tint = (float)s->f[SF_TINT]; fx->tintColor = (uint32_t)s->n[SN_TINTCOLOR];
    for (i = 0; i < s->objectN && en < 64; i++) {
        FireS3dItem* o = fire_s3d_itemAt(s->objects[i], FIRE_S3D_OBJECT);
        if (fire_s3d_shown(o) && o->emitter && o->emitter->n > 0) list[en++] = o->emitter;
    }
    if (en) fx->splats = s3d_splatsOf(list, en, cam, w, h, &fx->splatN);
    return fx->fogEnd > fx->fogStart || fx->tint > 0 || fx->splatN > 0;
}
/* The lean renderer: the effects on each band, as soon as its triangles are drawn. */
static void fire_s3d_leanFx(void* ctx, S3dLean* L, int top, int rows) {
    S3dFxTarget t;
    memset(&t, 0, sizeof(t));
    t.px = L->band; t.w = L->w; t.y0 = top; t.y1 = top + rows - 1; t.bpp = L->bpp;
    t.pal = L->pal; t.inverse = L->inverse;
    t.qdepth = L->depth; t.qScale = L->nearPlane * 65535.0f;
    s3d_fxApply(&t, (S3dFx*)ctx);
}

static void fire_s3d_effectsOn(void) {
    g_s3dEmitterAdvance = s3d_emitterAdvance; g_s3dEmitterFree = s3d_emitterFree;
    g_s3dFxOf = fire_s3d_fxOf; g_s3dLeanFx = fire_s3d_leanFx; g_s3dFxApply = s3d_fxApply;
}
/* The program uses fog or a tint (Scene.Fog, Scene.Tint): their code is wanted. */
static Value fire_s3d_Effects(void) { fire_s3d_effectsOn(); return Bool(true); }

/* ---- a picture: its snapshot (under the lock), its drawing (without), its end (under the lock) ----
 * The snapshot is the queue of the camera's frame (each visible object with its matrices, surface, mesh and texture - s3d_queueMesh, which transforms
 * nothing), the lights, the settings and the effects (the particles as splats) as they are when the picture starts; the meshes, textures and models the queue
 * points to are pinned (a user more each; a texture also `busy`), and the camera (its frame). What the program changes while the picture is drawn shows in the
 * next one. Render draws in the caller's thread straight into the camera's buffer, RenderBegin in the render thread (or, without threads, at once) into memory
 * of its own that RenderEnd copies into the camera's buffer. */
typedef struct FireS3dShot {
    struct FireS3dShot* next;      /* (the queue of the render thread) */
    int64_t camera;                /* (pinned) */
    S3dFrame* f;
    S3dCamera cam;
    S3dLight* lights; s3d_size lightN;
    S3dFlushSettings fs;
    S3dFx fx; int fxOn;
    int w, h, clearDepth; uint32_t clear;
    uint8_t* pix; s3d_size pixCap; /* where it is drawn (RenderAsync: memory of its own) */
    int64_t* pins; s3d_size pinN, pinCap;   /* handle * 4 + kind: 1 mesh, 2 texture, 3 model */
    int drawn;                     /* who drew (S3D_BACKEND_*) */
    int done;                      /* RenderAsync: drawn, its pins given back */
} FireS3dShot;
static void fire_s3d_shotFree(FireS3dShot* sh) {
    if (sh == NULL) return;
    S3D_FREE(sh->pix); S3D_FREE(sh->pins);
    S3D_FREE(sh);
}
#ifndef FIRE_S3D_LEAN_ONLY
static void fire_s3d_pin(FireS3dShot* sh, int64_t h, int kind) {
    if (h <= 0) return;
    if (kind == 1) { S3dMesh* m = (S3dMesh*)g_s3dMeshes.items[h]; m->refs++; }
    else if (kind == 2) { S3dTexture* t = (S3dTexture*)g_s3dTextures.items[h]; t->refs++; t->busy++; }
    else { S3dModel* m = (S3dModel*)g_s3dModels.items[h]; m->refs++; }
    sh->pins[sh->pinN++] = h * 4 + kind;   /* (room was made before) */
}
/* The snapshot (the lock held): 0, or -1 (a size or handle that is not usable), -2 (the memory). It waits for the picture of the camera that is drawn now. */
static int fire_s3d_shoot(FireS3dShot* sh, int64_t camera, int64_t scene, int w, int h, int64_t fb) {
    FireS3dItem* c = fire_s3d_itemAt(camera, FIRE_S3D_CAMERA);
    FireS3dItem* s;
    S3dFrame* f;
    s3d_size i;
    int direct;
    while (c && c->busy) { s3d_condWait(&g_s3dDone, &g_s3dLock); c = fire_s3d_itemAt(camera, FIRE_S3D_CAMERA); }
    s = fire_s3d_itemAt(scene, FIRE_S3D_SCENE);
    if (!c || !s || w <= 0 || h <= 0 || w > 16384 || h > 16384) return -1;
    if (c->frame == NULL && (c->frame = s3d_frameNew(w, h)) == NULL) return -1;
    f = c->frame;
    /* DirectDrawing: the frame draws into the windows of the framebuffer (or no longer) */
    direct = c->n[CN_DIRECT] != 0 && s->n[SN_RENDERER] == S3D_BACKEND_HARDWARE;
    if (direct != c->directOn) {
        if (direct) c->directOn = s3d_gpu_attach(f, fb) != 0;
        else { s3d_gpu_detach(f); c->directOn = 0; }
    }
    sh->clearDepth = 1;
    if (f->w != w || f->h != h) { if (!s3d_frameResize(f, w, h)) return -2; sh->clearDepth = 0; }
    else s3d_frameEmpty(f);   /* (the depth is cleared when the picture is drawn) */
    if (!S3D_GROW(sh->pins, sh->pinCap, s->objectN * 5 + 1)) return -2;
    if ((sh->lights = fire_s3d_lightsOf(s, &sh->lightN)) == NULL) return -2;
    f->clearColor = (uint32_t)c->n[CN_BACKGROUND];
    sh->camera = camera; sh->f = f; sh->w = w; sh->h = h; sh->clear = (uint32_t)c->n[CN_BACKGROUND];
    sh->cam = fire_s3d_cameraOf(c);
    c->n[CN_DRAWN] = c->n[CN_CULLED] = 0;
    for (i = 0; i < s->objectN; i++) {
        FireS3dItem* o = fire_s3d_itemAt(s->objects[i], FIRE_S3D_OBJECT);
        if (!fire_s3d_shown(o)) continue;
        fire_s3d_queueObject(f, NULL, &sh->cam, o, c);
        fire_s3d_pin(sh, o->mesh, 1); fire_s3d_pin(sh, o->tex, 2); fire_s3d_pin(sh, o->glow, 2); fire_s3d_pin(sh, o->model, 3);
        if (o->more && o->more->lodNow) fire_s3d_pin(sh, o->more->lods[o->more->lodNow - 1].mesh, 1);
    }
    sh->fs.shadows = s->n[SN_SHADOWS] != 0;
    sh->fs.shadowResolution = (int)(float)s->n[SN_SHADOWRES];
    sh->fs.threads = (int)(float)s->n[SN_THREADS];
    sh->fs.backend = s->n[SN_RENDERER] == S3D_BACKEND_HARDWARE ? S3D_BACKEND_HARDWARE : S3D_BACKEND_SOFTWARE;
    sh->fs.noLightCulling = s->n[SN_CULLING] == 0;
    sh->fs.sky = (uint32_t)(s->f[SF_FOGEND] > s->f[SF_FOGSTART] ? s->n[SN_FOGCOLOR] : c->n[CN_BACKGROUND]);   /* (what a reflection shows where it finds nothing) */
    sh->fs.fogStart = (float)s->f[SF_FOGSTART]; sh->fs.fogEnd = (float)s->f[SF_FOGEND]; sh->fs.fogColor = (uint32_t)s->n[SN_FOGCOLOR];
    memset(&sh->fx, 0, sizeof sh->fx);
    sh->fxOn = g_s3dFxOf != NULL && g_s3dFxOf(s, &sh->cam, w, h, &sh->fx);
    c->busy = 1;
    c->refs++;   /* (the camera and its frame live until the picture is drawn) */
    return 0;
}
/* The drawing (no lock: what it reads is the snapshot's, or pinned) into sh->pix. */
static void fire_s3d_shotDraw(FireS3dShot* sh) {
    S3dFrame* f = sh->f;
    if (sh->clearDepth) { s3d_size i, n = (s3d_size)f->w * (s3d_size)f->h; for (i = 0; i < n; i++) f->depth[i] = 1e30f; }
    s3d_clearPixels(sh->pix, sh->w, sh->h, sh->clear);
    s3d_flush(sh->pix, f, &sh->cam, sh->lights, sh->lightN, &sh->fs);
    if (f->lastBackend != S3D_BACKEND_DIRECT && sh->fxOn) {   /* (DirectDrawing: the picture is in the windows, not here) */
        S3dFxTarget t;
        s3d_fxTargetFull(&t, sh->pix, sh->w, sh->h, f->lastBackend == S3D_BACKEND_SOFTWARE ? f->depth : NULL, sh->cam.nearPlane, sh->cam.farPlane);
        t.noFog = f->fogDone;
        sh->fx.backdrop = f->backdrop;
        g_s3dFxApply(&t, &sh->fx);
    }
    if (sh->fx.splats) S3D_FREE((void*)sh->fx.splats);
    sh->fx.splats = NULL;
    S3D_FREE(sh->lights); sh->lights = NULL;
    sh->drawn = f->lastBackend;
}
/* The end (the lock held): the pins go back, the camera is free for its next picture. Nothing of `sh` may be touched after it (the camera may go with its pin,
 * and its picture with it). */
static void fire_s3d_shotEnd(FireS3dShot* sh) {
    FireS3dItem* c = fire_s3d_itemAt(sh->camera, FIRE_S3D_CAMERA);
    s3d_size i;
    for (i = 0; i < sh->pinN; i++) {
        int64_t h = sh->pins[i] >> 2;
        int kind = (int)(sh->pins[i] & 3);
        if (kind == 1) fire_s3d_meshRelease(h);
        else if (kind == 2) { S3dTexture* t = (S3dTexture*)g_s3dTextures.items[h]; t->busy--; fire_s3d_texRelease(h); }
        else fire_s3d_modelRelease(h);
    }
    sh->pinN = 0;
    if (c) { c->n[CN_LAST] = sh->drawn; c->busy = 0; }
    sh->done = 1;
    s3d_condWake(&g_s3dDone);
    fire_s3d_itemRelease(sh->camera);
}

/* ---- the render thread (RenderAsync): one for all cameras, started with the first picture; it draws the snapshots in the order they came ---- */
static FireS3dShot* g_s3dQueue;
static FireS3dShot* g_s3dQueueTail;
static int g_s3dRenderThread;   /* 0 not started, 1 running, -1 it could not be started (RenderBegin draws at once) */
static int g_s3dDrawing;        /* pictures of the render thread not yet ended (in the queue or drawn now) */
static S3dCond g_s3dWork = S3D_COND_INIT;
static void fire_s3d_renderMain(void* arg) {
    (void)arg;
    fire_s3d_lock();
    for (;;) {
        FireS3dShot* sh;
        while (g_s3dQueue == NULL) s3d_condWait(&g_s3dWork, &g_s3dLock);
        sh = g_s3dQueue;
        g_s3dQueue = sh->next;
        if (g_s3dQueue == NULL) g_s3dQueueTail = NULL;
        fire_s3d_unlock();
        fire_s3d_shotDraw(sh);
        fire_s3d_lock();
        fire_s3d_shotEnd(sh);
        g_s3dDrawing--;
        s3d_condWake(&g_s3dDone);
    }
}
#endif

/* Draws the scene as the camera sees it into `buffer` (width * height * 4 bytes, the picture of the camera's framebuffer `fb`). Returns who drew (0 software, 1 the GPU, 2 the GPU
 * straight into the windows of the framebuffer), -1 when the size is not usable, -2 when the frame cannot be cleared (the memory). In the caller's thread: the
 * snapshot under the lock, the drawing without. */
static Value fire_s3dL_Render(Value camera, Value scene, Value buffer, Value width, Value height, Value fb) {
#ifdef FIRE_S3D_LEAN_ONLY
    (void)camera; (void)scene; (void)buffer; (void)width; (void)height; (void)fb;
    return Int(-1);   /* (only the lean renderer here: the camera asks it) */
#else
    Buf* b = bufferArg(buffer, "Scene3D.Camera.Render");
    FireS3dShot sh;
    int r;
    if (b == NULL) return Undef();
    if (width.i <= 0 || height.i <= 0 || width.i > 16384 || height.i > 16384) return Int(-1);
    if ((s3d_size)b->length < (s3d_size)width.i * (s3d_size)height.i * 4) return Int(-1);
    memset(&sh, 0, sizeof sh);
    fire_s3d_lock();
    r = fire_s3d_shoot(&sh, camera.i, scene.i, (int)width.i, (int)height.i, fb.i);
    fire_s3d_unlock();
    if (r < 0) { S3D_FREE(sh.lights); S3D_FREE(sh.pins); return Int(r); }
    sh.pix = b->data;
    fire_s3d_shotDraw(&sh);
    fire_s3d_lock();
    fire_s3d_shotEnd(&sh);
    fire_s3d_unlock();
    S3D_FREE(sh.pins);
    return Int(sh.drawn);
#endif
}

/* A picture of the camera that was drawn and not taken: dropped (its memory is the next one's). The lock held, the picture done. */
static void fire_s3d_dropShot(FireS3dItem* c) {
    FireS3dShot* old = c->shot;
    if (old == NULL) return;
    c->shot = NULL;
    if (c->spare == NULL) { c->spare = old->pix; c->spareCap = old->pixCap; old->pix = NULL; }
    fire_s3d_shotFree(old);
}
/* Camera.RenderAsync: the snapshot now, the drawing in the render thread (without threads: at once). 0 started, -1 a size or handle that is not usable, -2
 * the memory. A picture of the camera that nobody took is dropped. */
static Value fire_s3dL_RenderBegin(Value camera, Value scene, Value width, Value height, Value fb) {
#ifdef FIRE_S3D_LEAN_ONLY
    (void)camera; (void)scene; (void)width; (void)height; (void)fb;
    return Int(-1);
#else
    FireS3dShot* sh;
    FireS3dItem* c;
    s3d_size bytes = (s3d_size)(width.i > 0 ? width.i : 0) * (s3d_size)(height.i > 0 ? height.i : 0) * 4;
    int r;
    if (width.i <= 0 || height.i <= 0 || width.i > 16384 || height.i > 16384) return Int(-1);
    if ((sh = (FireS3dShot*)s3d_calloc(1, sizeof(FireS3dShot))) == NULL) return Int(-2);
    fire_s3d_lock();
    c = fire_s3d_itemAt(camera.i, FIRE_S3D_CAMERA);
    /* (the picture before: drawn first, then dropped - its memory is the next one's) */
    while (c && c->shot && !c->shot->done) { s3d_condWait(&g_s3dDone, &g_s3dLock); c = fire_s3d_itemAt(camera.i, FIRE_S3D_CAMERA); }
    if (c) fire_s3d_dropShot(c);
    if (c && c->spare && c->spareCap >= bytes) { sh->pix = c->spare; sh->pixCap = c->spareCap; c->spare = NULL; c->spareCap = 0; }
    else if ((sh->pix = (uint8_t*)S3D_MALLOC(bytes)) == NULL) { fire_s3d_unlock(); fire_s3d_shotFree(sh); return Int(-2); }
    else sh->pixCap = bytes;
    r = fire_s3d_shoot(sh, camera.i, scene.i, (int)width.i, (int)height.i, fb.i);
    if (r < 0) {
        fire_s3d_unlock();
        S3D_FREE(sh->lights);
        fire_s3d_shotFree(sh);
        return Int(r);
    }
    c = fire_s3d_itemAt(camera.i, FIRE_S3D_CAMERA);
    fire_s3d_dropShot(c);   /* (another thread began one meanwhile - one thread per camera is the rule: the later one wins) */
    c->shot = sh;
    if (g_s3dRenderThread == 0) g_s3dRenderThread = s3d_threadDetached(fire_s3d_renderMain, NULL) ? 1 : -1;
    if (g_s3dRenderThread == 1) {
        g_s3dDrawing++;
        if (g_s3dQueueTail) g_s3dQueueTail->next = sh; else g_s3dQueue = sh;
        g_s3dQueueTail = sh;
        s3d_condWake(&g_s3dWork);
        fire_s3d_unlock();
        return Int(0);
    }
    fire_s3d_unlock();
    fire_s3d_shotDraw(sh);   /* (no thread: at once, the same picture) */
    fire_s3d_lock();
    fire_s3d_shotEnd(sh);
    fire_s3d_unlock();
    return Int(0);
#endif
}

/* Camera.WaitRender: waits for the picture of RenderBegin and copies it into `buffer` (width * height * 4 bytes: the size it was begun with). Returns who drew
 * (as Render), -1 the buffer is too small (the picture is dropped), -3 no picture was begun. */
static Value fire_s3dL_RenderEnd(Value camera, Value buffer) {
#ifdef FIRE_S3D_LEAN_ONLY
    (void)camera; (void)buffer;
    return Int(-3);
#else
    Buf* b = bufferArg(buffer, "Scene3D.Camera.WaitRender");
    FireS3dItem* c;
    FireS3dShot* sh;
    int drawn;
    if (b == NULL) return Undef();
    fire_s3d_lock();
    c = fire_s3d_itemAt(camera.i, FIRE_S3D_CAMERA);
    while (c && c->shot && !c->shot->done) { s3d_condWait(&g_s3dDone, &g_s3dLock); c = fire_s3d_itemAt(camera.i, FIRE_S3D_CAMERA); }
    sh = c ? c->shot : NULL;
    if (sh) c->shot = NULL;
    fire_s3d_unlock();
    if (sh == NULL) return Int(-3);
    /* (the picture is the caller's now: copied without the lock) */
    drawn = sh->drawn;
    if ((s3d_size)b->length < (s3d_size)sh->w * (s3d_size)sh->h * 4) drawn = -1;
    else if (drawn != S3D_BACKEND_DIRECT) S3D_COPY(b->data, sh->pix, (s3d_size)sh->w * (s3d_size)sh->h * 4);
    fire_s3d_lock();
    c = fire_s3d_itemAt(camera.i, FIRE_S3D_CAMERA);
    if (c && c->spare == NULL) { c->spare = sh->pix; c->spareCap = sh->pixCap; sh->pix = NULL; }
    fire_s3d_unlock();
    fire_s3d_shotFree(sh);
    return Int(drawn);
#endif
}

/* Camera.Rendering: a picture of RenderBegin that RenderEnd has not taken (it may be drawn already). */
static Value fire_s3d_RenderBusy(Value camera) {
    FireS3dItem* c = fire_s3d_itemAt(camera.i, FIRE_S3D_CAMERA);
    return Bool(c != NULL && c->shot != NULL);
}

/* ---- the lean renderer (RenderMode.Fast, s3d_lean.h) ---- */
/* Where its rows go: the framebuffer itself (a native build has the graphics bridge: no picture of the camera at all), or a buffer of the whole picture (the VM). */
typedef struct FireS3dRows { uint8_t* data; s3d_size rowBytes; } FireS3dRows;
static void fire_s3d_rowsToBuffer(void* ctx, int y, int rows, const uint8_t* data) {
    FireS3dRows* r = (FireS3dRows*)ctx;
    S3D_COPY(r->data + (s3d_size)y * r->rowBytes, data, (s3d_size)rows * r->rowBytes);
}
#if defined(FIRE_BRIDGE_GRAPHICS_H) && !defined(FIRE_LIBRARY)
#define FIRE_S3D_LEAN_DIRECT 1
static void fire_s3d_rowsToFramebuffer(void* ctx, int y, int rows, const uint8_t* data) {
    FireGfxFramebuffer* fb = (FireGfxFramebuffer*)ctx;
    s3d_size i, n = (s3d_size)fb->width * (s3d_size)rows;
    if (fb->indices) S3D_COPY(fb->indices + (s3d_size)y * (s3d_size)fb->width, data, n);
    else {
        uint32_t* to = fb->pixels + (s3d_size)y * (s3d_size)fb->width;
        for (i = 0; i < n; i++) to[i] = data[i * 4] | ((uint32_t)data[i * 4 + 1] << 8) | ((uint32_t)data[i * 4 + 2] << 16) | ((uint32_t)data[i * 4 + 3] << 24);
    }
}
#endif

/* What the lean renderer can do here: 1 it writes straight into a framebuffer (the camera needs no picture of its own), 2 it is the only renderer of this build (a small target). */
static Value fire_s3d_Lean(void) {
    int64_t bits = 0;
#ifdef FIRE_S3D_LEAN_DIRECT
    bits |= 1;
#endif
#ifdef FIRE_S3D_LEAN_ONLY
    bits |= 2;
#endif
    return Int(bits);
}

/* Draws the scene with the lean renderer into the framebuffer `fb` (width x height, `mode` 0 RGBA / 1 palette): straight into it (returns 3), or into `buffer` (width * height * 4
 * or width * height bytes; `palette`: the framebuffer's 1024 bytes RGBA when it has a palette; returns 0). -1: a size or handle that is not usable, -2: the memory. */
/* (the arguments are looked at first, the picture is drawn under the lock: the lean renderer transforms and lights while it queues - a renderer for small machines) */
static Value fire_s3dL_RenderLean(Value camera, Value scene, Value fb, Value width, Value height, Value mode, Value buffer, Value palette) {
    FireS3dItem* c;
    FireS3dItem* s;
    int w = (int)width.i, h = (int)height.i, bpp = mode.i == 1 ? 1 : 4, result = 0;
    uint32_t pal[256];
    S3dLeanSink sink = fire_s3d_rowsToBuffer;
    void* ctx;
    FireS3dRows rows;
    S3dCamera cam;
    S3dLight* ls;
    s3d_size i, n = 0;
    if (width.i <= 0 || height.i <= 0 || width.i > 16384 || height.i > 16384) return Int(-1);
#ifdef FIRE_S3D_LEAN_DIRECT
    if (buffer.kind == K_Undefined) {
        FireGfxTables* t = fire_gfxb_tables();
        FireGfxFramebuffer* f = fb.i > 0 && (fire_gfx_size)fb.i < t->fbCount ? t->framebuffers[(fire_gfx_size)fb.i] : NULL;
        if (f == NULL || f->width != w || f->height != h || (f->indices != NULL) != (bpp == 1)) return Int(-1);
        fire_gfx_fbCpu(f, 1);
        for (i = 0; i < 256; i++) pal[i] = f->palette.entries[i];
        sink = fire_s3d_rowsToFramebuffer; ctx = f;
        result = 3;
    } else
#endif
    {
        Buf* b = bufferArg(buffer, "Scene3D.Camera.Render");
        if (b == NULL) return Undef();
        if ((s3d_size)b->length < (s3d_size)w * (s3d_size)h * (s3d_size)bpp) return Int(-1);
        if (bpp == 1) {
            FireBytes p;
            if (!bytesArg(palette, "Scene3D.Camera.Render", &p)) return Undef();
            if (p.length < 1024) return Int(-1);
            for (i = 0; i < 256; i++) pal[i] = p.data[i * 4] | ((uint32_t)p.data[i * 4 + 1] << 8) | ((uint32_t)p.data[i * 4 + 2] << 16) | ((uint32_t)p.data[i * 4 + 3] << 24);
        }
        rows.data = b->data; rows.rowBytes = (s3d_size)w * (s3d_size)bpp;
        ctx = &rows;
    }
    fire_s3d_lock();
    c = fire_s3d_itemAt(camera.i, FIRE_S3D_CAMERA);
    s = fire_s3d_itemAt(scene.i, FIRE_S3D_SCENE);
    if (!c || !s) { fire_s3d_unlock(); return Int(-1); }
    if (c->lean == NULL && (c->lean = s3d_leanNew()) == NULL) { fire_s3d_unlock(); return Int(-2); }
    cam = fire_s3d_cameraOf(c);
    if ((ls = fire_s3d_lightsOf(s, &n)) == NULL) { fire_s3d_unlock(); return Int(-2); }
    if (!s3d_leanBegin(c->lean, w, h, bpp, pal, &cam, ls, n, (uint32_t)c->n[CN_BACKGROUND], s->n[SN_SHADOWS] != 0)) { S3D_FREE(ls); fire_s3d_unlock(); return Int(-2); }
    S3D_FREE(ls);
    fire_s3d_leanShadows(c->lean, &cam, s);
    c->n[CN_DRAWN] = c->n[CN_CULLED] = 0;
    for (i = 0; i < s->objectN; i++) {
        FireS3dItem* o = fire_s3d_itemAt(s->objects[i], FIRE_S3D_OBJECT);
        if (fire_s3d_shown(o)) fire_s3d_queueObject(NULL, c->lean, &cam, o, c);
    }
    {
        S3dFx fx;
        memset(&fx, 0, sizeof fx);
        if (g_s3dFxOf && g_s3dFxOf(s, &cam, w, h, &fx)) { fx.backdrop = c->lean->backdrop; c->lean->post = g_s3dLeanFx; c->lean->postCtx = &fx; }
        s3d_leanEnd(c->lean, sink, ctx);
        c->lean->post = NULL; c->lean->postCtx = NULL;
        if (fx.splats) S3D_FREE((void*)fx.splats);
        if (fx.fogMap) S3D_FREE(fx.fogMap);
    }
    c->n[CN_LAST] = 3;
    fire_s3d_unlock();
    return Int(result);
}

static void fire_s3d_reset(void) {
    s3d_size i;
    fire_s3d_lock();
#ifndef FIRE_S3D_LEAN_ONLY
    while (g_s3dDrawing > 0) s3d_condWait(&g_s3dDone, &g_s3dLock);   /* (the pictures of the render thread first: they hold what goes now) */
#endif
    for (i = 1; i < g_s3dItems.count; i++) if (g_s3dItems.items[i]) fire_s3d_itemDestroy((int64_t)i, (FireS3dItem*)g_s3dItems.items[i]);
    for (i = 1; i < g_s3dMeshes.count; i++) s3d_meshFree((S3dMesh*)g_s3dMeshes.items[i]);
    for (i = 1; i < g_s3dTextures.count; i++) s3d_texFree((S3dTexture*)g_s3dTextures.items[i]);
    for (i = 1; i < g_s3dModels.count; i++) s3d_modelFree((S3dModel*)g_s3dModels.items[i]);
    g_s3dItems.count = g_s3dMeshes.count = g_s3dTextures.count = g_s3dModels.count = 0;
    fire_s3d_unlock();
    s3d_gpu_shutdown();
}

/* The GPU the hardware renderer uses ("" when there is none: no Vulkan, no device, or it is switched off); asking for it starts the backend. */
static Value fire_s3d_HardwareName(OwnList* list) {
    const char* name = s3d_gpu_deviceName();
    s3d_size len = strlen(name), i;
    Str* s = allocStr((FireLen)len, list);
    for (i = 0; i < len; i++) strChars(s)[i] = (fire_char16)(uint8_t)name[i];
    return StrV(s);
}

/* Why there is no GPU ("" when there is one, or when nobody asked yet). */
static Value fire_s3d_HardwareError(OwnList* list) {
    const char* text = s3d_gpu_error();
    s3d_size len = strlen(text), i;
    Str* s = allocStr((FireLen)len, list);
    for (i = 0; i < len; i++) strChars(s)[i] = (fire_char16)(uint8_t)text[i];
    return StrV(s);
}

/* ---- the natives as the program calls them (the manifest names these): each holds the lock of the bridge while it runs - a few instructions; the ones that
 * build, read or draw something big are above (fire_s3dL_MeshNew, TexNew, ModelRead, Terrain, Render, RenderBegin, ...: the work without the lock) ---- */
#define FIRE_S3D_LOCKED(call) do { fire_s3d_lock(); r = (call); fire_s3d_unlock(); } while (0)
static Value fire_s3dL_MeshRetain(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_MeshRetain(a0)); return r; }
static Value fire_s3dL_MeshFree(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_MeshFree(a0)); return r; }
static Value fire_s3dL_MeshTriangleCount(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_MeshTriangleCount(a0)); return r; }
static Value fire_s3dL_TexFree(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_TexFree(a0)); return r; }
static Value fire_s3dL_TexBumpAuto(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_TexBumpAuto(a0)); return r; }
static Value fire_s3dL_TexBumpClear(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_TexBumpClear(a0)); return r; }
static Value fire_s3dL_TexHasBump(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_TexHasBump(a0)); return r; }
static Value fire_s3dL_TexStrength(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_TexStrength(a0)); return r; }
static Value fire_s3dL_TexSetStrength(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_TexSetStrength(a0, a1)); return r; }
static bool fire_s3dL_TexMips(int32_t a0) { bool r; FIRE_S3D_LOCKED(fire_s3d_TexMips(a0)); return r; }
static bool fire_s3dL_TexSetMips(int32_t a0, bool a1) { bool r; FIRE_S3D_LOCKED(fire_s3d_TexSetMips(a0, a1)); return r; }
static Value fire_s3dL_TexFilter(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_TexFilter(a0)); return r; }
static Value fire_s3dL_TexSetFilter(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_TexSetFilter(a0, a1)); return r; }
static Value fire_s3dL_New(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_New(a0)); return r; }
static Value fire_s3dL_Free(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_Free(a0)); return r; }
static Real fire_s3dL_GetF(int32_t a0, int32_t a1) { Real r; FIRE_S3D_LOCKED(fire_s3d_GetF(a0, a1)); return r; }
static bool fire_s3dL_SetF(int32_t a0, int32_t a1, Real a2) { bool r; FIRE_S3D_LOCKED(fire_s3d_SetF(a0, a1, a2)); return r; }
static bool fire_s3dL_SetF3(int32_t a0, int32_t a1, Real a2, Real a3, Real a4, bool a5) { bool r; FIRE_S3D_LOCKED(fire_s3d_SetF3(a0, a1, a2, a3, a4, a5)); return r; }
static int64_t fire_s3dL_GetI(int32_t a0, int32_t a1) { int64_t r; FIRE_S3D_LOCKED(fire_s3d_GetI(a0, a1)); return r; }
static bool fire_s3dL_GetB(int32_t a0, int32_t a1) { bool r; FIRE_S3D_LOCKED(fire_s3d_GetB(a0, a1)); return r; }
static bool fire_s3dL_SetI(int32_t a0, int32_t a1, int64_t a2) { bool r; FIRE_S3D_LOCKED(fire_s3d_SetI(a0, a1, a2)); return r; }
static Value fire_s3dL_ObjMesh(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_ObjMesh(a0, a1)); return r; }
static Value fire_s3dL_ObjParent(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_ObjParent(a0, a1)); return r; }
static bool fire_s3dL_ObjIsPart(int32_t a0) { bool r; FIRE_S3D_LOCKED(fire_s3d_ObjIsPart(a0)); return r; }
static bool fire_s3dL_ObjLod(int32_t a0, Real a1, int32_t a2) { bool r; FIRE_S3D_LOCKED(fire_s3d_ObjLod(a0, a1, a2)); return r; }
static int32_t fire_s3dL_ObjLodLevel(int32_t a0) { int32_t r; FIRE_S3D_LOCKED(fire_s3d_ObjLodLevel(a0)); return r; }
static Real fire_s3dL_ObjWorld(int32_t a0, int32_t a1) { Real r; FIRE_S3D_LOCKED(fire_s3d_ObjWorld(a0, a1)); return r; }
static Value fire_s3dL_ObjTexture(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_ObjTexture(a0, a1)); return r; }
static Value fire_s3dL_ObjEmissiveTexture(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_ObjEmissiveTexture(a0, a1)); return r; }
static Value fire_s3dL_ObjMaterial(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_ObjMaterial(a0, a1)); return r; }
static Value fire_s3dL_ObjCorner(Value a0, Value a1, Value a2, Value a3) { Value r; FIRE_S3D_LOCKED(fire_s3d_ObjCorner(a0, a1, a2, a3)); return r; }
static Value fire_s3dL_ObjTriangles(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_ObjTriangles(a0)); return r; }
static Value fire_s3dL_ObjExtent(Value a0, Value a1, Value a2) { Value r; FIRE_S3D_LOCKED(fire_s3d_ObjExtent(a0, a1, a2)); return r; }
static Value fire_s3dL_ObjSize(Value a0, Value a1, Value a2) { Value r; FIRE_S3D_LOCKED(fire_s3d_ObjSize(a0, a1, a2)); return r; }
static Value fire_s3dL_ObjTemplate(Value a0, Value a1, Value a2, Value a3, Value a4, Value a5, Value a6, Value a7, Value a8) { Value r; FIRE_S3D_LOCKED(fire_s3d_ObjTemplate(a0, a1, a2, a3, a4, a5, a6, a7, a8)); return r; }
static Value fire_s3dL_Effects(void) { Value r; FIRE_S3D_LOCKED(fire_s3d_Effects()); return r; }
static Value fire_s3dL_CamLookAt(Value a0, Value a1, Value a2, Value a3) { Value r; FIRE_S3D_LOCKED(fire_s3d_CamLookAt(a0, a1, a2, a3)); return r; }
static Value fire_s3dL_CamRenderer(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_CamRenderer(a0)); return r; }
static Value fire_s3dL_SceneAdd(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_SceneAdd(a0, a1)); return r; }
static Value fire_s3dL_SceneRemove(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_SceneRemove(a0, a1)); return r; }
static Value fire_s3dL_TerrainHeight(Value a0, Value a1, Value a2) { Value r; FIRE_S3D_LOCKED(fire_s3d_TerrainHeight(a0, a1, a2)); return r; }
static Value fire_s3dL_ModelFree(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_ModelFree(a0)); return r; }
static Value fire_s3dL_ModelInfo(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_ModelInfo(a0, a1)); return r; }
static Value fire_s3dL_ModelClipLength(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_ModelClipLength(a0, a1)); return r; }
static Value fire_s3dL_ObjModel(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_ObjModel(a0, a1)); return r; }
static Value fire_s3dL_ObjPlay(Value a0, Value a1, Value a2) { Value r; FIRE_S3D_LOCKED(fire_s3d_ObjPlay(a0, a1, a2)); return r; }
static Value fire_s3dL_ObjAnimate(Value a0, Value a1, Value a2) { Value r; FIRE_S3D_LOCKED(fire_s3d_ObjAnimate(a0, a1, a2)); return r; }
static Value fire_s3dL_Emitter(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_Emitter(a0)); return r; }
static bool fire_s3dL_EmitterSet(int32_t a0, int32_t a1, Real a2) { bool r; FIRE_S3D_LOCKED(fire_s3d_EmitterSet(a0, a1, a2)); return r; }
static Real fire_s3dL_EmitterGet(int32_t a0, int32_t a1) { Real r; FIRE_S3D_LOCKED(fire_s3d_EmitterGet(a0, a1)); return r; }
static int64_t fire_s3dL_EmitterInt(int32_t a0, int32_t a1, int64_t a2, bool a3) { int64_t r; FIRE_S3D_LOCKED(fire_s3d_EmitterInt(a0, a1, a2, a3)); return r; }
static Value fire_s3dL_EmitterBurst(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_EmitterBurst(a0, a1)); return r; }
static Value fire_s3dL_EmitterPreset(Value a0, Value a1, Value a2) { Value r; FIRE_S3D_LOCKED(fire_s3d_EmitterPreset(a0, a1, a2)); return r; }
static Value fire_s3dL_Body(Value a0, Value a1, Value a2) { Value r; FIRE_S3D_LOCKED(fire_s3d_Body(a0, a1, a2)); return r; }
static Value fire_s3dL_BodyRemove(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_BodyRemove(a0)); return r; }
static bool fire_s3dL_BodySet(int32_t a0, int32_t a1, Real a2) { bool r; FIRE_S3D_LOCKED(fire_s3d_BodySet(a0, a1, a2)); return r; }
static Real fire_s3dL_BodyGet(int32_t a0, int32_t a1) { Real r; FIRE_S3D_LOCKED(fire_s3d_BodyGet(a0, a1)); return r; }
static Value fire_s3dL_BodyTouch(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_BodyTouch(a0, a1)); return r; }
static Value fire_s3dL_BodyTouches(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_BodyTouches(a0, a1)); return r; }
static Value fire_s3dL_Raycast(Value a0, Value a1, Value a2, Value a3, Value a4, Value a5, Value a6, Value a7) { Value r; FIRE_S3D_LOCKED(fire_s3d_Raycast(a0, a1, a2, a3, a4, a5, a6, a7)); return r; }
static Value fire_s3dL_Pick(Value a0, Value a1, Value a2, Value a3, Value a4, Value a5) { Value r; FIRE_S3D_LOCKED(fire_s3d_Pick(a0, a1, a2, a3, a4, a5)); return r; }
static Real fire_s3dL_RayInfo(int32_t a0) { Real r; FIRE_S3D_LOCKED(fire_s3d_RayInfo(a0)); return r; }
static Value fire_s3dL_Joint(Value a0, Value a1, Value a2, Value a3, Value a4, Value a5, Value a6, Value a7, Value a8, Value a9) { Value r; FIRE_S3D_LOCKED(fire_s3d_Joint(a0, a1, a2, a3, a4, a5, a6, a7, a8, a9)); return r; }
static Value fire_s3dL_JointSet(Value a0, Value a1, Value a2, Value a3) { Value r; FIRE_S3D_LOCKED(fire_s3d_JointSet(a0, a1, a2, a3)); return r; }
static Value fire_s3dL_JointGet(Value a0, Value a1, Value a2) { Value r; FIRE_S3D_LOCKED(fire_s3d_JointGet(a0, a1, a2)); return r; }
static Value fire_s3dL_ObjAdvance(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_ObjAdvance(a0, a1)); return r; }
static Value fire_s3dL_SceneAdvance(Value a0, Value a1) { Value r; FIRE_S3D_LOCKED(fire_s3d_SceneAdvance(a0, a1)); return r; }
static Value fire_s3dL_RenderBusy(Value a0) { Value r; FIRE_S3D_LOCKED(fire_s3d_RenderBusy(a0)); return r; }

#endif /* FIRE_BRIDGE_SCENE3D_H */
