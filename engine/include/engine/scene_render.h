#ifndef ENGINE_SCENE_RENDER_H
#define ENGINE_SCENE_RENDER_H
#include <stdbool.h>
#include <raylib.h>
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
int          ModelCache_Count(const ModelCache *c);          // paths in the cache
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
void        Scene_Lighting(const World *w, ModelCache *c, struct Terrain *t, Vector3 eye);
// Draws every entity with Model + WorldTransform in its tint (a Model with path "" is
// not drawn), with its materials and the lights. Call between BeginMode3D and EndMode3D.
// Does nothing when gpu = false.
void        Scene_Draw(const World *w, ModelCache *c);
// Models outside the view are skipped (in the shadow passes: outside the light's view). On by default.
typedef struct { int drawn, culled; } SceneCullStats;    // models, in the last Scene_Draw
void           Scene_SetCulling(bool on);
bool           Scene_Culling(void);
SceneCullStats Scene_CullStats(void);
// Draws what is in first person (a ViewModel, scene.h, and what is under it), which Scene_Draw
// leaves out: clears the depth and uses the ViewModel's own field of view, so it is in front of
// the whole world. Call after everything else in the 3D pass, with the camera's view still set.
// Returns how many models it drew (0: nothing was in first person, nothing was cleared).
int         Scene_DrawViewModels(const World *w, ModelCache *c);
// World-space AABB of an entity: the 8 corners of its model's local bounds put through
// its world matrix. Entities without a Model: a 0.5 m box centred on their world position.
BoundingBox Scene_EntityBounds(const World *w, ModelCache *c, Entity e);
// The nearest entity (with a WorldTransform) the ray hits, or ENTITY_NULL. World AABBs
// are tested first; when the model is loaded on the GPU side the hit is refined against
// its meshes' triangles, so a ray through an empty corner of the box misses. Entities
// without a Model are picked by their 0.5 m box. A ray that starts inside a box hits it
// where it leaves, so something in front still wins over a big thing around the camera.
// The direction need not be normalized; *out_dist (may be NULL) gets the hit distance in
// metres from the ray's start (0 when nothing is hit).
Entity      Scene_Pick(const World *w, ModelCache *c, Ray ray, float *out_dist);

#endif
