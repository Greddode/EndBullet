#include "engine/groups.h"
#include <ctype.h>
#include <string.h>

static const FieldInfo group_fields[] = {
    REFLECT_FIELD(CGroups, names, FIELD_STRING, .tooltip = "Names this entity is a member of, separated by spaces or commas. Scripts find all members with Groups.Count and Groups.Nth"),
};
const TypeInfo CGroupsType = REFLECT_NAMED_TYPE(CGroups, "Groups", group_fields, NULL,
    .tooltip = "Names this entity belongs to, to find or act on all of a kind (Groups, in scripts)");

static ComponentId id_of(const World *world) { return World_FindComponent(world, "Groups"); }
void Groups_Register(World *world) { World_RegisterComponent(world, &CGroupsType); }

static bool sep(char c) { return c == ' ' || c == ',' || c == '\t' || c == '\0'; }

// Where in names the whole word is, or NULL
static const char *find(const char *names, const char *name, size_t len) {
    for (const char *p = names; *p; ) {
        while (*p && sep(*p)) p++;
        const char *start = p;
        while (*p && !sep(*p)) p++;
        if ((size_t)(p - start) == len && !strncmp(start, name, len)) return start;
    }
    return NULL;
}

static bool valid(const char *name) {
    if (!name || !*name) return false;
    for (const char *p = name; *p; p++) if (sep(*p)) return false;
    return true;
}

bool Groups_Has(const World *world, Entity entity, const char *name) {
    if (!valid(name)) return false;
    const CGroups *g = World_GetRaw(world, entity, id_of(world));
    return g && find(g->names, name, strlen(name));
}

bool Groups_Add(World *world, Entity entity, const char *name) {
    ComponentId id = id_of(world);
    if (!valid(name) || id == COMPONENT_NONE || !World_IsAlive(world, entity)) return false;
    size_t len = strlen(name);
    CGroups *g = World_GetRaw(world, entity, id);
    size_t have = g ? strlen(g->names) : 0;
    if (g && find(g->names, name, len)) return false;
    if (have + len + 2 > GROUPS_TEXT) return false;
    if (!g) { g = World_AddRaw(world, entity, id); have = 0; }
    if (have) g->names[have++] = ' ';
    memcpy(g->names + have, name, len + 1);
    World_Modified(world, entity, id);
    return true;
}

bool Groups_Remove(World *world, Entity entity, const char *name) {
    ComponentId id = id_of(world);
    if (!valid(name) || id == COMPONENT_NONE) return false;
    CGroups *g = World_GetRaw(world, entity, id);
    if (!g) return false;
    size_t len = strlen(name);
    const char *at = find(g->names, name, len);
    if (!at) return false;
    char kept[GROUPS_TEXT] = "";
    size_t n = 0;
    for (const char *p = g->names; *p; ) {
        while (*p && sep(*p)) p++;
        const char *start = p;
        while (*p && !sep(*p)) p++;
        if (p == start || start == at) continue;
        if (n) kept[n++] = ' ';
        memcpy(kept + n, start, (size_t)(p - start));
        n += (size_t)(p - start);
        kept[n] = '\0';
    }
    memcpy(g->names, kept, sizeof kept);
    World_Modified(world, entity, id);
    return true;
}

int Groups_Count(World *world, const char *name) {
    ComponentId id = id_of(world);
    if (!valid(name) || id == COMPONENT_NONE) return 0;
    int n = 0;
    size_t len = strlen(name);
    for (Query q = World_Query(world, &id, 1); Query_Next(&q); ) if (find(((CGroups *)q.data[0])->names, name, len)) n++;
    return n;
}

Entity Groups_Nth(World *world, const char *name, int n) {
    ComponentId id = id_of(world);
    if (!valid(name) || id == COMPONENT_NONE || n < 1) return ENTITY_NULL;
    int at = 0;
    size_t len = strlen(name);
    for (Query q = World_Query(world, &id, 1); Query_Next(&q); ) if (find(((CGroups *)q.data[0])->names, name, len) && ++at == n) return q.entity;
    return ENTITY_NULL;
}
