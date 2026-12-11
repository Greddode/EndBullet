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

#define PREFAB_EXT ".prefab"

typedef struct { char path[128]; } CPrefab;    // "Prefab": the file (a "guid:..." reference or a path)
extern EB_DATA const TypeInfo CPrefabType;
ComponentId Prefab_Register(World *w);         // harmless if already there (Scene_Register does it)

struct cJSON;
// The prefab file's JSON for root and everything under it (without root's Prefab component).
struct cJSON *Prefab_ToJSON(const World *w, Entity root);
bool          Prefab_Save(const World *w, Entity root, const char *path);
// Reads a prefab: ref is a path or "guid:..." reference, relative to the project folder base
// ("" for the working folder). Works from packs. NULL (logged) if it cannot be read.
struct cJSON *Prefab_Load(const char *base, const char *ref);

// A new instance of the prefab JSON under parent, its root at local position pos, its Prefab
// component naming ref. ENTITY_NULL if the JSON has no entities.
Entity Prefab_Instantiate(World *w, const struct cJSON *prefab, const char *ref, Entity parent, Vector3 pos);
// Prefab_Load + Prefab_Instantiate.
Entity Prefab_Spawn(World *w, const char *base, const char *ref, Entity parent, Vector3 pos);

// The instance's JSON (Scene_ToJSON of it) with the change from old_base to new_base merged
// in, as described above. old_base NULL: revert, so nothing but the root's Transform and
// Prefab component is kept.
struct cJSON *Prefab_Merge(const struct cJSON *instance, const struct cJSON *old_base, const struct cJSON *new_base);
// Rebuilds the instance from Prefab_Merge, in the same place in the tree. Its entities are
// new ones; returns the new root.
Entity Prefab_Update(World *w, Entity instance, const struct cJSON *old_base, const struct cJSON *new_base);

#endif
