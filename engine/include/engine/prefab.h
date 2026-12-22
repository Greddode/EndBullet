#ifndef ENGINE_PREFAB_H
#define ENGINE_PREFAB_H
#include <stdbool.h>
#include <raylib.h>
#include "engine/ecs.h"

// Prefabs: an entity with its components and everything under it, saved as a file
// (".prefab", the scene JSON format) and placed as many times as you like.
//
// An INSTANCE is an ordinary copy of the prefab's entities whose root carries a Prefab
// component naming the file. A scene keeps the instance's full data, so it loads without the
// prefab file. When the prefab changes, Prefab_Update merges the change into each instance:
//   - entities match by their order in the tree (the prefab's order);
//   - a field the instance still has at the prefab's old value takes the new value; a field
//     it changed (an override) is kept;
//   - components and child entities the instance added are kept, components it removed stay
//     removed, and the root's Transform is always the instance's own.

// VARIANTS. A prefab file may be a variant of another: it names a base prefab and keeps its
// own entities as they differ from it (the same override rules as an instance's: a field that
// still has the base's value follows the base, a field it changed is its own; added children and
// components stay, removed ones stay removed; the root's Transform is its own). Loading a variant
// (Prefab_Load) gives the flat, resolved result, so instances, Lua's Prefab.spawn and exports need
// nothing special; the base can itself be a variant (up to 8 deep). In the file, besides the
// usual "entities", a variant has
//     "variant": { "of": <base ref>, "base": <the base as it was when the variant was saved> }
// and that saved copy is what tells its overrides from what it merely inherited. A missing base
// is logged and the variant loads as it was saved.

#define PREFAB_EXT ".prefab"

typedef struct { char path[128]; } CPrefab;    // "Prefab": the file (a "guid:..." reference or a path)
extern EB_DATA const TypeInfo CPrefabType;
ComponentId Prefab_Register(World *world);         // harmless if already there (Scene_Register does it)

struct cJSON;
// The prefab file's JSON for root and everything under it (without root's Prefab component).
struct cJSON *Prefab_ToJSON(const World *world, Entity root);
bool          Prefab_Save(const World *world, Entity root, const char *path);
// Reads a prefab: ref is a path or "guid:..." reference, relative to the project folder base
// ("" for the working folder). Works from packs. NULL (logged) if it cannot be read.
struct cJSON *Prefab_Load(const char *base, const char *ref);

// The prefab file as it is on disk: a variant stays a variant (Prefab_Load resolves it).
struct cJSON *Prefab_LoadRaw(const char *base, const char *ref);
// The base prefab's reference if the JSON is a variant file, else NULL
const char *Prefab_VariantOf(const struct cJSON *file);
// A variant file's JSON: 'resolved' (a flat prefab: Prefab_ToJSON of an instance, say) saved as a variant of
// base_ref, whose resolved JSON now is base_resolved. Its overrides are what differs from base_resolved.
struct cJSON *Prefab_MakeVariant(const struct cJSON *resolved, const char *base_ref, const struct cJSON *base_resolved);

// Gives the entities of doc (a prefab's JSON) the ids of from's, matched by their order, with
// "parent" and entity references following. Entities past from's end keep their own. Used
// when a prefab file is written over, so its ids stay.
void Prefab_KeepIds(struct cJSON *doc, const struct cJSON *from);

// A new instance of the prefab JSON under parent, its root at local position pos, its Prefab
// component naming ref. ENTITY_NULL if the JSON has no entities.
Entity Prefab_Instantiate(World *world, const struct cJSON *prefab, const char *ref, Entity parent, Vector3 pos);
// Prefab_Load + Prefab_Instantiate.
Entity Prefab_Spawn(World *world, const char *base, const char *ref, Entity parent, Vector3 pos);

// The instance's JSON (Scene_ToJSON of it) with the change from old_base to new_base merged
// in, as described above. old_base NULL: revert, so nothing but the root's Transform and
// Prefab component is kept.
struct cJSON *Prefab_Merge(const struct cJSON *instance, const struct cJSON *old_base, const struct cJSON *new_base);
// Rebuilds the instance from Prefab_Merge, in the same place in the tree. Its entities are
// new ones; returns the new root.
Entity Prefab_Update(World *world, Entity instance, const struct cJSON *old_base, const struct cJSON *new_base);

#endif
