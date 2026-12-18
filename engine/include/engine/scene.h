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
// A scene FILE is JSON: a list of entities, each with a local id and its components by
// type name, written field by field through reflection. Entity references inside
// components are written as those ids, so a file loads into any world, next to anything
// already there. Component types the loading world does not know are skipped (logged).
// Its "format" is SCENE_FORMAT; older files are upgraded as they load (migrate.h).
// Prefab files (".prefab") are scene files too.

#define SCENE_FORMAT 1

// C types carry a C prefix (raylib already has a Transform); in files and in the editor
// they are called Name, Transform, WorldTransform, Hierarchy and Model.
typedef struct { char text[64]; } CName;
typedef struct { Vector3 position; Quaternion rotation; Vector3 scale; } CTransform;
typedef struct { Matrix matrix; } CWorldTransform;
typedef struct { Entity parent, first_child, next_sibling, prev_sibling; } CHierarchy;
// material: a .mat (material.h) for every slot of the model, "" = the model's own materials
// (or its import settings' slot materials and textures: scene_render.h)
typedef struct { char path[128]; Color tint; char material[128]; } CModel;
// Looks down its -Z axis with +Y up (raylib's and glTF's convention), like any entity.
typedef struct { float fov; bool main; } CCamera;   // fov: vertical, in degrees
typedef struct { char path[128]; } CTerrain;        // relative to the project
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

extern EB_DATA const TypeInfo CNameType, CTransformType, CWorldTransformType, CHierarchyType, CModelType,
                      CCameraType, CTerrainType, CAnimatorType, CSocketType, CViewModelType;

typedef struct {
    ComponentId name, transform, world_transform, hierarchy, model, camera, terrain, animator;
} SceneIds;

// Registers the core types in a world (harmless if already there) and returns their ids.
SceneIds Scene_Register(World *w);

// The camera to look through: the first Camera marked main, else the first Camera, placed
// by its WorldTransform (call Scene_UpdateTransforms first). ENTITY_NULL (and *out
// untouched) if the world has no Camera.
Entity Scene_MainCamera(const World *w, Camera3D *out);
// The scene's terrain file (the first Terrain component's path), "" if it has none.
const char *Scene_TerrainPath(const World *w, Entity *out_entity);

// ---------- Building the tree ----------

// A new entity with the four core components, as the last child of 'parent' (or a root).
Entity Scene_Create(World *w, const char *name, Entity parent);
// Moves 'child' under 'parent' (ENTITY_NULL = make it a root), as the last child or
// before 'before'. keep_world: it stays where it is in the world (its local transform is
// recomputed); otherwise its local transform is kept and it moves with its new parent.
// Refuses to put an entity under itself or its own descendant.
bool   Scene_SetParent(World *w, Entity child, Entity parent, Entity before, bool keep_world);
EB_SCRIPT void   Scene_DestroyTree(World *w, Entity root);        // it and everything under it

EB_SCRIPT Entity Scene_Parent(const World *w, Entity e);
EB_SCRIPT Entity Scene_FirstChild(const World *w, Entity e);
EB_SCRIPT Entity Scene_NextSibling(const World *w, Entity e);
EB_SCRIPT bool   Scene_IsAncestor(const World *w, Entity ancestor, Entity e);
// Root entities in order: Scene_FirstRoot, then Scene_NextSibling.
EB_SCRIPT Entity Scene_FirstRoot(const World *w);
EB_SCRIPT const char *Scene_Name(const World *w, Entity e);       // "" if it has none
EB_SCRIPT void   Scene_SetName(World *w, Entity e, const char *name);

// ---------- Transforms ----------

Matrix Scene_LocalMatrix(const CTransform *t);
EB_SCRIPT void   Scene_UpdateTransforms(World *w);                 // every WorldTransform, parents first
EB_SCRIPT void   Scene_Animate(World *w, float dt);                // moves every playing Animator on by dt seconds
// Starts clip ("" = the first one) on e's Animator, fading from what it plays now over fade
// seconds (0 = cut). Playing it again while it is already the current clip changes nothing.
// Adds no Animator: false if e has none. Starts it playing from time 0.
EB_SCRIPT bool   Animator_Play(World *w, Entity e, const char *clip, float fade);
EB_SCRIPT const char *Animator_Clip(const World *w, Entity e);     // the clip it plays ("" if none)
EB_SCRIPT bool   Animator_Fading(const World *w, Entity e);        // a crossfade is still running
// Where a bone's socket is (in the model's own space): set by the renderer (scene_render.c),
// which knows the models; Scene_UpdateTransforms asks it for every Socket.
typedef bool (*SceneBoneFn)(const World *w, Entity model_entity, const char *bone, Matrix *out, void *user);
void             Scene_SetBoneResolver(SceneBoneFn fn, void *user);
Matrix Scene_WorldMatrix(const World *w, Entity e);      // works it out now (no cache needed)
EB_SCRIPT Vector3 Scene_WorldPosition(const World *w, Entity e);
EB_SCRIPT void   Scene_SetWorldPosition(World *w, Entity e, Vector3 p);

// ---------- Files and copies ----------

struct cJSON;
// The given entities and everything under them (or the whole world with roots = NULL).
struct cJSON *Scene_ToJSON(const World *w, const Entity *roots, int root_count);
// Creates what the JSON describes; its roots go under 'parent'. Writes up to max of the new
// root entities to out_roots (may be NULL) and returns how many roots there were.
int    Scene_FromJSON(World *w, const struct cJSON *json, Entity parent, Entity *out_roots, int max);
bool   Scene_Save(const World *w, const char *path);
bool   Scene_Load(World *w, const char *path);           // adds the file's entities to w

// ---------- Asset fields (scene_assets.c) ----------
// Every FIELD_ASSET of every component (nested structs too) that is not "".

// Each one that cannot be loaded (Assets_Problem): fn(entity, "Component.field", the value,
// why) for each; returns how many. fn may be NULL.
typedef void (*SceneMissingFn)(Entity e, const char *field, const char *value, const char *problem, void *user);
int    Scene_MissingAssets(const World *w, const char *root, SceneMissingFn fn, void *user);
// A file or folder moved (project-relative paths): each asset field naming it, or a file
// under it, by its path now names the new place. Returns how many fields changed.
int    Scene_RetargetPaths(World *w, const char *from, const char *to);

#endif
