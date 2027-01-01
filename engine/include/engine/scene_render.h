#ifndef ENGINE_SCENE_RENDER_H
#define ENGINE_SCENE_RENDER_H
#include <stdbool.h>
#include <raylib.h>
#include "engine/frustum.h"
#include "engine/script_bind.h"
#include "engine/ecs.h"

// Drawing and picking a scene's models (scene.h): every entity with a Model and a
// WorldTransform, drawn from a cache that loads each model file once.
//
// MODEL CACHE. Model paths in CModel are relative to the cache's root (the project folder),
// or asset references ("guid:...", resolved through Assets_Resolve: see assets.h).
// Each path is loaded the first time it is asked for and kept until the cache is destroyed.
// A missing or unreadable file gives a shared placeholder (a 1 m cube) and is logged once
// per path; it is tried again if the file appears or changes (ModelCache_ReloadChanged).
//
// COOKING. With gpu = true, a model loaded from its source file (FBX, glTF, OBJ) is also
// written to <root>/.ebcache/cooked as a cooked model: raylib's meshes, materials, texture
// pixels, skeleton and clips, ready to read straight back. Later loads take the cooked file
// while its source and dependencies are unchanged (about 7x faster for a folder of FBX and
// OBJ models), and Export packs current cooked models next to their sources.
//
// gpu = false never touches the GPU, for tools and tests that have no window: no models
// are loaded (ModelCache_Get returns NULL), only their bounds are known, read from the
// file where that needs no GL (.gltf, .glb: the POSITION accessors' min/max placed by the
// nodes; .obj: its vertices), otherwise a 1 m cube.
//
// Bounds, picking and drawing all use the entity's WorldTransform, so call
// Scene_UpdateTransforms after moving things.

typedef struct ModelCache ModelCache;

ModelCache  *ModelCache_Create(const char *root, bool gpu);   // root is copied
void         ModelCache_Destroy(ModelCache *c);              // unloads every model
// Loads once. "" or NULL -> NULL; missing/bad file -> the placeholder cube. Always NULL
// when gpu = false. The pointer stays valid until the cache is destroyed (a reload
// changes the Model it points at, not the pointer).
const Model *ModelCache_Get(ModelCache *c, const char *path);
// Local-space bounds (the model's own transform included); a 1 m cube centred on the
// origin for "", missing and bad files.
BoundingBox  ModelCache_Bounds(ModelCache *c, const char *path);
// Reloads every file whose modification time changed since it was loaded (including
// missing files that now exist). Cheap enough to call every second or so.
void         ModelCache_ReloadChanged(ModelCache *c);
// Loads one again even if its own file did not change (a texture or buffer it reads did).
void         ModelCache_Reload(ModelCache *c, const char *path);
// The same without a log line: for a model that changes often (an editable mesh being dragged)
void         ModelCache_Refresh(ModelCache *c, const char *path);
// The file a path names (an asset ref resolved, under the cache's root)
void         ModelCache_FullPath(const ModelCache *c, const char *path, char *out, size_t size);
int          ModelCache_Count(const ModelCache *c);          // paths in the cache
// GENERATED MODELS. A path starting "gen:" names a model made in memory, never read from a file (a SplineMesh's, splinemesh.h).
// Until one is set, drawing it draws nothing. SetGenerated gives the cache the model (a raylib Model on the GPU, with the
// meshes and arrays allocated with MemAlloc: it is freed with the cache; textures its materials point to are not unloaded, so
// they may be shared with another model). NULL clears it. False without a GPU or for a path not starting "gen:".
bool         ModelCache_SetGenerated(ModelCache *c, const char *path, const Model *model);
// How many times a path has been loaded or set: it changes when a model is reloaded, for things built from it
unsigned     ModelCache_Loads(ModelCache *c, const char *path);
bool         ModelCache_Gpu(const ModelCache *c);
// The model's triangles in its own space (its transform included): 3 * count vertices,
// valid until the model is reloaded or the cache destroyed. 0 when gpu = false or the
// file is missing or bad.
int          ModelCache_Triangles(ModelCache *c, const char *path, const Vector3 **tris);
// The model's animation clips (loaded the first time they are asked for); 0 when it has
// none or gpu = false. An entity with an Animator (scene.h) plays one when drawn.
int          ModelCache_Clips(ModelCache *c, const char *path, const ModelAnimation **clips);
float        ModelCache_ClipLength(const ModelAnimation *clip);   // seconds
// The same as a PhysicsMeshFn (physics.h), with the cache as 'user'.
bool         ModelCache_PhysicsMesh(const char *path, const Vector3 **tris, int *count, void *cache);

// LOADERS. A file whose extension has a loader is loaded by it (not cooked): .emesh, the
// editable meshes (editmesh.h), is built in. More can be added (an editor add-on, a game);
// a later one for the same extension replaces it. load fills a Model on the GPU; bounds (may
// be NULL) gives local bounds without a GPU (gpu = false caches). Functions must stay loaded.
typedef struct {
    const char *ext;                                      // ".emesh"
    bool (*load)(const char *full_path, Model *out);
    bool (*bounds)(const char *full_path, BoundingBox *out);
} ModelLoader;
bool         ModelCache_AddLoader(const ModelLoader *l);   // false if the table is full

// MATERIAL SLOTS. Each material of a model file is a slot (ModelCache_Slots counts them).
// The model's import settings (its .meta, assets.h) can give a slot a material (a .mat,
// material.h) or just another texture:
//     "settings": { "slots": [ { "material": "guid:...", "texture": "" },
//                              { "material": "", "texture": "assets/textures/bark.png" } ] }
// An entity's Model.material, when set, is used for every slot instead.
int          ModelCache_Slots(ModelCache *c, const char *path);   // 0 when not loaded

// The scene's lights (lighting.h) and the sun's shadows (shadows.h) for this frame, seen
// from eye, and its sky (sky.h, drawn now): call before drawing the terrain and the scene. The shadow map has the terrain
// t (may be NULL) and every model in it. Without this call, Scene_Draw still gathers the
// lights itself, with no shadows.
struct Terrain;
void        Scene_Lighting(const World *world, ModelCache *c, struct Terrain *terrain, Vector3 eye);
// Draws every entity with Model + WorldTransform in its tint (a Model with path "" is
// not drawn), with its materials and the lights. Call between BeginMode3D and EndMode3D.
// Does nothing when gpu = false.
void        Scene_Draw(const World *world, ModelCache *c);
// Models outside the view are skipped (in the shadow passes: outside the light's view). On by default.
typedef struct { int drawn, culled, hidden; } SceneCullStats;    // models, in the last Scene_Draw; hidden: of the culled, how many lay behind something
void           Scene_SetCulling(bool on);
bool           Scene_Culling(void);
SceneCullStats Scene_CullStats(void);
// So are models, Scatter chunks and grass behind something large: still, solid models and the ground hide what is behind them. On by default.
EB_SCRIPT void Scene_SetHiding(bool on);
EB_SCRIPT bool Scene_Hiding(void);
// Meshes sent to the GPU in the last Scene_Draw. Opaque, still models with the same mesh and material are drawn together,
// up to 128 copies a call, so a city of 5,000 props takes a few hundred.
int Scene_DrawCalls(void);
void Scene_SetBatching(bool on);
// Animated models with at least this many copies in view are skinned on the GPU (the clips are baked into a texture once, a copy is
// a few numbers; default 4, 0 = always on the CPU). Their shadows show the last CPU pose.
void Scene_SetGpuSkinning(int min_copies);
int  Scene_GpuSkinned(void);            // animated copies drawn on the GPU since Scene_Draw began      // false: one call for every mesh (to compare, or to find a problem); on by default
// The models' visibility test on its own, drawing nothing (works on a cache made with gpu
// false): for measuring what culling costs. Profiler zone "Cull", as in Scene_Draw.
SceneCullStats Scene_Cull(const World *world, ModelCache *c, const Frustum *view, Vector3 eye);

// DISTANCE. A Model is not drawn further from the camera than its draw_distance (metres, to the
// nearest point of its box); 0 takes the default set here, and -1 always draws it. A ModelLod
// component gives the simpler files to draw it from further away. A game's default is
// "draw_distance" in project.json.
EB_SCRIPT void  Scene_SetDrawDistance(float metres);      // 0 = no limit
EB_SCRIPT float Scene_DrawDistance(void);

// SIMPLIFIED COPIES. A model of 3,000 triangles or more that is far away is drawn from a simpler copy of itself: the engine makes
// one with a quarter of the triangles (from about 8 times the model's size away) and one with a sixteenth (from about 24 times),
// the first time they are needed, on a job thread, and keeps the file's materials, textures, seams and outline. Not for animated
// models, and not where a ModelLod gives the simpler files itself. On by default; a game turns it off (or changes the size from
// which a model is worth it) with "auto_lod": "off" and "auto_lod_min_triangles" in project.json, and one model with
// "simplify": "off" (or "on": at any size from 200 triangles) in its .meta "settings" (the Import settings of the model in the editor).
void Scene_SetAutoLod(bool on, int min_triangles);
bool Scene_AutoLod(void);
// Triangles in the model's ready copy for level 1 or 2, or 0 when there is none (yet, or never: too small, animated, turned off)
int  ModelCache_SimplifiedTriangles(ModelCache *c, const char *path, int level);
// Draws what is in first person (a ViewModel, scene.h, and what is under it), which Scene_Draw
// leaves out: clears the depth and uses the ViewModel's own field of view, so it is in front of
// the whole world. Call after everything else in the 3D pass, with the camera's view still set.
// Returns how many models it drew (0: nothing was in first person, nothing was cleared).
int         Scene_DrawViewModels(const World *world, ModelCache *c);
// World-space AABB of an entity: the 8 corners of its model's local bounds put through
// its world matrix. Entities without a Model: a 0.5 m box centred on their world position.
BoundingBox Scene_EntityBounds(const World *world, ModelCache *c, Entity entity);
// The nearest entity (with a WorldTransform) the ray hits, or ENTITY_NULL. World AABBs
// are tested first; when the model is loaded on the GPU side the hit is refined against
// its meshes' triangles, so a ray through an empty corner of the box misses. Entities
// without a Model are picked by their 0.5 m box. A ray that starts inside a box hits it
// where it leaves, so something in front still wins over a big thing around the camera.
// The direction need not be normalized; *out_dist (may be NULL) gets the hit distance in
// metres from the ray's start (0 when nothing is hit).
Entity      Scene_Pick(const World *world, ModelCache *c, Ray ray, float *out_dist);
// The same, but only entities that have a Model (or a Sprite): a camera, light or empty at the ray's start is not hit. A hidden Model is never hit.
Entity      Scene_PickModel(const World *world, ModelCache *c, Ray ray, float *out_dist);

#endif
