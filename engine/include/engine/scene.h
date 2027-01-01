#ifndef ENGINE_SCENE_H
#define ENGINE_SCENE_H
#include "engine/script_bind.h"
#include <stdbool.h>
#include <raylib.h>
#include "engine/ecs.h"

// Scenes: the tree of named, placed things in a world, built on the ECS.
//
// A scene entity has four core components:
//   Name            what the editor's Scene panel calls it
//   Transform       position, rotation and scale relative to its parent
//   WorldTransform  where that puts it in the world (worked out by Scene_UpdateTransforms)
//   Hierarchy       its parent, first child and siblings (a linked tree, children in order)
// plus whatever else the game gives it. Every game needs a few more, defined here too:
//   Model    a model file to draw
//   Camera   a view into the world (the game looks through the main one)
//   Terrain  the scene's terrain: a .terrain file in the project (one per scene is used)
//
// A scene FILE is JSON: a list of entities, each with an id and its components by type
// name, written field by field through reflection. An id is the entity's own for life (a
// random number given when it is made), so saving an edited scene changes only the lines
// of what was edited, which is what git wants. "parent" and entity references inside
// components are written as those ids, so a file loads into any world, next to anything
// already there. Component types the loading world does not know are skipped (logged).
// Its "format" is SCENE_FORMAT; older files are upgraded as they load (migrate.h).
// Prefab files (".prefab") are scene files too.

#define SCENE_FORMAT 2

// C types carry a C prefix (raylib already has a Transform); in files and in the editor
// they are called Name, Transform, WorldTransform, Hierarchy and Model.
typedef struct { char text[64]; } CName;
typedef struct { Vector3 position; Quaternion rotation; Vector3 scale; } CTransform;
// matrix is where the entity is in the world. The rest is what Scene_UpdateTransforms last worked
// it out from, so an entity whose Transform, parent and parent's matrix are the same is skipped.
typedef struct { Matrix matrix; CTransform seen; Entity seen_parent; bool seen_valid; } CWorldTransform;
// last_child is a shortcut for adding children; kept by the Scene_ functions (as the other links are)
// id: the entity's id in scene files (Scene_Id); not a link, kept here because every scene entity has one
typedef struct { Entity parent, first_child, next_sibling, prev_sibling, last_child; uint32_t id; } CHierarchy;
// material: a .mat (material.h) for every slot of the model, "" = the model's own materials
// (or its import settings' slot materials and textures: scene_render.h)
typedef struct { char path[128]; Color tint; char material[128]; float draw_distance; bool hidden; bool no_decals; } CModel;   // distance: scene_render.h; hidden: not drawn (fog of war sets it); no_decals: decal.h
// "ModelLod": simpler files for the same Model, each drawn from its distance on (mesh2 further than mesh1)
typedef struct { char mesh1[128]; float distance1; char mesh2[128]; float distance2; } CModelLod;
// Looks down its -Z axis with +Y up (raylib's and glTF's convention), like any entity.
typedef struct { float fov; bool main; } CCamera;   // fov: vertical, in degrees
// path: the .terrain file, relative to the project. surface: a shader of its own for the ground (terrain.h,
// Terrain_SetSurfaceShader) with param0..3 / map0..3 as its userParam0..3 / userMap0..3; "" = the standard look
typedef struct { char path[128]; char surface[128]; Vector4 param0, param1, param2, param3; char map0[128], map1[128], map2[128], map3[128]; } CTerrain;
// Plays one of its entity's Model's animation clips (Scene_Animate moves it on, Scene_Draw
// poses the model). clip: the clip's name, "" for the first one.
// Animator_Play changes clip with a crossfade: from/from_time is the clip fading out, for
// fade seconds (fade_time of them gone). Not saved in scenes.
typedef struct { char clip[64]; float speed; bool loop; bool playing; float time;
                 char from[64]; float from_time, fade, fade_time; } CAnimator;
// Pins its entity to a bone of its PARENT's animated Model: its Transform is then relative
// to that bone (a sword in a hand, a torch on a belt). bone: the bone's name in the model.
typedef struct { char bone[64]; } CSocket;
// Marks an entity, and everything under it, as seen in first person: drawn after the world
// with the depth cleared and its own field of view, so it never sinks into a wall
// (Scene_DrawViewModels). Parent it to the camera. fov: vertical, degrees. shadows: it also
// casts shadows into the world, from where it is.
typedef struct { float fov; bool shadows; } CViewModel;

extern EB_DATA const TypeInfo CNameType, CTransformType, CWorldTransformType, CHierarchyType, CModelType, CModelLodType,
                      CCameraType, CTerrainType, CAnimatorType, CSocketType, CViewModelType;

typedef struct {
    ComponentId name, transform, world_transform, hierarchy, model, camera, terrain, animator;
} SceneIds;

// Registers the core types in a world (harmless if already there) and returns their ids.
SceneIds Scene_Register(World *world);

// The camera to look through: a Camera2D marked main (sprite2d.h), else the first Camera
// marked main, else the first Camera, else any Camera2D, placed by its WorldTransform (call Scene_UpdateTransforms first). ENTITY_NULL (and *out
// untouched) if the world has no Camera.
Entity Scene_MainCamera(const World *world, Camera3D *out);
// Where a world point is on a screen of width x height pixels, seen through the main camera (call
// Scene_UpdateTransforms first). False (and *out untouched) when there is no camera or the point is behind it.
EB_SCRIPT bool Scene_WorldToScreen(const World *world, Vector3 point, int width, int height, Vector2 *out);
// The ray through the pixel (x, y) of a screen of width x height pixels, seen through the main camera: where it starts
// (the camera; for an orthographic one, the point on the camera plane) and the unit direction it goes. False when there is
// no camera. With Physics_Raycast or Scene_Pick this finds what is under the mouse.
bool Scene_ScreenRay(const World *world, int width, int height, float x, float y, Vector3 *origin, Vector3 *direction);
// The entities with the component 'with' (a name; NULL or "": a Model) whose world position is inside a screen
// rectangle (pixels, any corner order), for dragging a box over units. Up to 'max' are written to out; returns how
// many there are in all. Works at any zoom and with perspective or orthographic cameras.
int Scene_EntitiesInRect(const World *world, int width, int height, Rectangle rect, const char *with, Entity *out, int max);
// The scene's terrain file (the first Terrain component's path), "" if it has none.
const char *Scene_TerrainPath(const World *world, Entity *out_entity);

// ---------- Building the tree ----------

// A new entity with the four core components, as the last child of 'parent' (or a root).
Entity Scene_Create(World *world, const char *name, Entity parent);
// Moves 'child' under 'parent' (ENTITY_NULL = make it a root), as the last child or
// before 'before'. keep_world: it stays where it is in the world (its local transform is
// recomputed); otherwise its local transform is kept and it moves with its new parent.
// Refuses to put an entity under itself or its own descendant.
bool   Scene_SetParent(World *world, Entity child, Entity parent, Entity before, bool keep_world);
EB_SCRIPT void   Scene_DestroyTree(World *world, Entity root);        // it and everything under it

// Takes these root entities and everything under them out of the world for a while (World_Park in ecs.h). Scene_UnparkTrees puts
// them back as the last roots, in the same order, under the same handles. World_DropPark forgets them instead.
WorldPark *Scene_ParkTrees(World *world, const Entity *roots, int count);
bool       Scene_UnparkTrees(World *world, WorldPark *park);
// For a saved game: puts entities that are not in the scene tree yet into it, each under its parent (ENTITY_NULL: a root) and with
// that scene id, in the order of the list (a parent comes before its children).
void       Scene_PlaceTrees(World *world, const Entity *entities, const Entity *parents, const uint32_t *ids, int count);

EB_SCRIPT Entity Scene_Parent(const World *world, Entity entity);
EB_SCRIPT Entity Scene_FirstChild(const World *world, Entity entity);
EB_SCRIPT Entity Scene_NextSibling(const World *world, Entity entity);
EB_SCRIPT bool   Scene_IsAncestor(const World *world, Entity ancestor, Entity entity);
// Root entities in order: Scene_FirstRoot, then Scene_NextSibling.
EB_SCRIPT Entity Scene_FirstRoot(const World *world);
EB_SCRIPT const char *Scene_Name(const World *world, Entity entity);       // "" if it has none
EB_SCRIPT void   Scene_SetName(World *world, Entity entity, const char *name);

// ---------- Transforms ----------

Matrix Scene_LocalMatrix(const CTransform *t);
EB_SCRIPT void   Scene_UpdateTransforms(World *world);                 // every WorldTransform, parents first
EB_SCRIPT void   Scene_Animate(World *world, float dt);                // moves every playing Animator on by dt seconds
// Starts clip ("" = the first one) on e's Animator, fading from what it plays now over fade
// seconds (0 = cut). Playing it again while it is already the current clip changes nothing.
// Adds no Animator: false if e has none. Starts it playing from time 0.
EB_SCRIPT bool   Animator_Play(World *world, Entity entity, const char *clip, float fade);
EB_SCRIPT const char *Animator_Clip(const World *world, Entity entity);     // the clip it plays ("" if none)
EB_SCRIPT bool   Animator_Fading(const World *world, Entity entity);        // a crossfade is still running
// Where a bone's socket is (in the model's own space): set by the renderer (scene_render.c),
// which knows the models; Scene_UpdateTransforms asks it for every Socket.
typedef bool (*SceneBoneFn)(const World *w, Entity model_entity, const char *bone, Matrix *out, void *user);
void             Scene_SetBoneResolver(SceneBoneFn fn, void *user);
Matrix Scene_WorldMatrix(const World *world, Entity entity);      // works it out now (no cache needed)
EB_SCRIPT Vector3 Scene_WorldPosition(const World *world, Entity entity);
EB_SCRIPT void   Scene_SetWorldPosition(World *world, Entity entity, Vector3 p);

// ---------- Files and copies ----------

// The entity's id in scene files, 1 .. 2^31-1; 0 if it is not a scene entity.
uint32_t Scene_Id(const World *world, Entity entity);
// New ids for root and everything under it: call after copying entities.
void     Scene_NewIds(World *world, Entity root);
uint32_t Scene_RandomId(void);                       // a new one, for code that writes scene JSON

struct cJSON;
// A scene's or prefab's JSON as the text its file holds: one value per line (lists of
// numbers on one line), ending in a newline. Free with cJSON_free.
char  *Scene_Text(const struct cJSON *json);
// The given entities and everything under them (or the whole world with roots = NULL).
// Components are listed by name. An entity with no id, or one that repeats an earlier
// one's, is given a new id, which it keeps.
struct cJSON *Scene_ToJSON(const World *world, const Entity *roots, int root_count);
// Creates what the JSON describes; its roots go under 'parent'. Writes up to max of the new
// root entities to out_roots (may be NULL) and returns how many roots there were.
int    Scene_FromJSON(World *world, const struct cJSON *json, Entity parent, Entity *out_roots, int max);
bool   Scene_Save(const World *world, const char *path);
bool   Scene_Load(World *world, const char *path);           // adds the file's entities to w

// The same, in slices, so a loading screen can go on drawing (loading.h). Begin reads nothing yet.
//   SceneLoad *l = Scene_LoadBegin(world, path);
//   while (!Scene_LoadStep(l, 30)) { Loading_Update(Scene_LoadProgress(l), Scene_LoadDetail(l)); ... a frame ... }
//   bool ok = Scene_LoadEnd(l, NULL);
// Step works for about budget_ms (a negative budget: to the end) and returns true when everything is in. The file's
// text is read and parsed in one piece at the first step. End finishes what is left, frees the loader and returns
// whether the scene could be read; roots gets how many root entities were made (may be NULL).
typedef struct SceneLoad SceneLoad;
SceneLoad  *Scene_LoadBegin(World *world, const char *path);
bool        Scene_LoadStep(SceneLoad *load, double budget_ms);
float       Scene_LoadProgress(const SceneLoad *load);          // 0 to 1
const char *Scene_LoadDetail(const SceneLoad *load);            // what it is doing now
int         Scene_LoadEntities(const SceneLoad *load);          // how many the file holds (0 until read)
bool        Scene_LoadEnd(SceneLoad *load, int *roots);
void        Scene_LoadCancel(SceneLoad *load);                  // gives up: frees the loader without finishing

// ---------- Asset fields (scene_assets.c) ----------
// Every FIELD_ASSET of every component (nested structs too) that is not "".

// Each one that cannot be loaded (Assets_Problem): fn(entity, "Component.field", the value,
// why) for each; returns how many. fn may be NULL.
typedef void (*SceneMissingFn)(Entity e, const char *field, const char *value, const char *problem, void *user);
int    Scene_MissingAssets(const World *world, const char *root, SceneMissingFn fn, void *user);
// A file or folder moved (project-relative paths): each asset field naming it, or a file
// under it, by its path now names the new place. Returns how many fields changed.
int    Scene_RetargetPaths(World *world, const char *from, const char *to);

#endif
