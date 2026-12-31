#ifndef ENGINE_GROUPS_H
#define ENGINE_GROUPS_H
// Groups: names an entity belongs to ("enemy", "flying"), so a game can find, count or act on all of them
// without keeping its own lists. An entity has a Groups component holding its names, separated by spaces
// or commas; names are compared whole and are case sensitive. Set them in the editor (Inspector) or
// from scripts.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/script_bind.h"

#define GROUPS_TEXT 96

typedef struct {
    char names[GROUPS_TEXT];   // e.g. "enemy flying"
} CGroups;

extern EB_DATA const TypeInfo CGroupsType;

void Groups_Register(World *world);

EB_SCRIPT bool Groups_Has(const World *world, Entity entity, const char *name);        // is it in the group?
EB_SCRIPT bool Groups_Add(World *world, Entity entity, const char *name);              // false if it was in it already, or the names do not fit
EB_SCRIPT bool Groups_Remove(World *world, Entity entity, const char *name);           // false if it was not in it
EB_SCRIPT int  Groups_Count(World *world, const char *name);                           // how many entities are in the group
EB_SCRIPT Entity Groups_Nth(World *world, const char *name, int n);                    // the n-th (from 1) in the group, none past the last; together with Count this walks it
#endif
