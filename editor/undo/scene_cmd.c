#include "undo/scene_cmd.h"
#include "undo/command.h"
#include "undo/entity_record.h"
#include "engine/scene.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- Create and Delete: a subtree's entities, kept as records ----------

typedef struct {
    World **world;                 // where the World lives
    Entity parent, next;           // where the root sat: under parent, before next
    int count, cap;                // entities[0] is the root, then its children depth first
    Entity *entities;
    unsigned char **records;
    long long bytes;
} Subtree;

static void subtree_free(void *d) {
    Subtree *s = d;
    for (int i = 0; i < s->count; i++) free(s->records[i]);
    free(s->entities); free(s->records);
}

static bool subtree_add(Subtree *s, Entity entity) {
    if (s->count == s->cap) {
        int cap = s->cap ? s->cap * 2 : 8;
        Entity *ne = realloc(s->entities, (size_t)cap * sizeof *ne);
        if (!ne) return false;
        s->entities = ne;
        unsigned char **nr = realloc(s->records, (size_t)cap * sizeof *nr);
        if (!nr) return false;
        s->records = nr;
        s->cap = cap;
    }
    size_t size = 0;
    unsigned char *r = EntityRecord_Take((*s->world), entity, &size);
    if (!r) return false;
    s->entities[s->count] = entity;
    s->records[s->count++] = r;
    s->bytes += (long long)(size + sizeof(Entity) + sizeof r);
    for (Entity c = Scene_FirstChild((*s->world), entity); c; c = Scene_NextSibling((*s->world), c))
        if (!subtree_add(s, c)) return false;
    return true;
}

static bool subtree_take(World **world, Entity root, Subtree *out) {
    memset(out, 0, sizeof *out);
    out->world = world;
    World *w = world ? *world : NULL;
    if (!w || !World_IsAlive(w, root)) return false;
    out->parent = Scene_Parent(w, root);
    out->next = Scene_NextSibling(w, root);
    if (subtree_add(out, root)) return true;
    subtree_free(out);
    return false;
}

static bool subtree_insert(void *d) {
    Subtree *s = d;
    for (int i = 0; i < s->count; i++) {
        if (EntityRecord_Put((*s->world), s->entities[i], s->records[i])) continue;
        while (i-- > 0) World_DestroyEntity((*s->world), s->entities[i]);   // a slot was taken
        return false;
    }
    // The root's own links are relinked: its old siblings may have changed since
    Entity root = s->entities[0];
    CHierarchy *h = World_GetRaw((*s->world), root, World_FindComponent((*s->world), "Hierarchy"));
    if (h) {
        h->parent = h->next_sibling = h->prev_sibling = ENTITY_NULL;
        Entity parent = World_IsAlive((*s->world), s->parent) ? s->parent : ENTITY_NULL;
        Scene_SetParent((*s->world), root, parent, s->next, false);
    }
    return true;
}

static void subtree_remove(void *d) {
    Subtree *s = d;
    Scene_DestroyTree((*s->world), s->entities[0]);
}

static bool subtree_delete(void *d) { subtree_remove(d); return true; }
static void subtree_undelete(void *d) { subtree_insert(d); }
static long long subtree_bytes(const void *d) { return ((const Subtree *)d)->bytes; }

static const CommandType create_cmd = { "Create", NULL, subtree_insert, subtree_remove, NULL, subtree_free, subtree_bytes };
static const CommandType delete_cmd = { "Delete", NULL, subtree_delete, subtree_undelete, NULL, subtree_free, subtree_bytes };

bool SceneCmd_Created(World **world, Entity root) {
    Subtree s;
    if (!subtree_take(world, root, &s)) return false;
    Command_Record(&create_cmd, &s, sizeof s, false);
    return true;
}

bool SceneCmd_Delete(World **world, Entity root) {
    Subtree s;
    if (!subtree_take(world, root, &s)) return false;
    return Command_Run(&delete_cmd, &s, sizeof s);
}

// ---------- Reparent ----------

typedef struct {
    World **world;                 // where the World lives
    Entity child, parent, before;
    bool keep_world, done;
    Entity old_parent, old_next;
    CTransform old_t, new_t;        // local Transform before and after
} Reparent;

static CTransform *transform_of(World *world, Entity entity) {
    return World_GetRaw(world, entity, World_FindComponent(world, "Transform"));
}

static bool reparent_valid(const void *d) {
    const Reparent *r = d;
    return World_IsAlive((*r->world), r->child) && (!r->parent || World_IsAlive((*r->world), r->parent));
}

static bool reparent_do(void *d) {
    Reparent *r = d;
    CTransform *t = transform_of((*r->world), r->child);
    if (r->done) {                                           // redo
        Scene_SetParent((*r->world), r->child, r->parent, r->before, false);
        if (t) *t = r->new_t;
        return true;
    }
    r->old_parent = Scene_Parent((*r->world), r->child);
    r->old_next = Scene_NextSibling((*r->world), r->child);
    if (t) r->old_t = *t;
    if (!Scene_SetParent((*r->world), r->child, r->parent, r->before, r->keep_world)) return false;
    if (Scene_Parent((*r->world), r->child) == r->old_parent && Scene_NextSibling((*r->world), r->child) == r->old_next) {
        if (t) *t = r->old_t;                                // same place: nothing changed
        return false;
    }
    if (t) r->new_t = *t;
    r->done = true;
    return true;
}

static void reparent_undo(void *d) {
    Reparent *r = d;
    Scene_SetParent((*r->world), r->child, r->old_parent, r->old_next, false);
    CTransform *t = transform_of((*r->world), r->child);
    if (t) *t = r->old_t;
}

static const CommandType reparent_cmd = { "Reparent", reparent_valid, reparent_do, reparent_undo, NULL, NULL, NULL };

bool SceneCmd_Reparent(World **world, Entity child, Entity parent, Entity before, bool keep_world) {
    if (!world || !*world) return false;
    Reparent r;
    memset(&r, 0, sizeof r);
    r.world = world; r.child = child; r.parent = parent; r.before = before; r.keep_world = keep_world;
    return Command_Run(&reparent_cmd, &r, sizeof r);
}

// ---------- Add and remove a component ----------

typedef struct {
    World **world;                 // where the World lives
    Entity e;
    ComponentId c;
    unsigned size;
    unsigned char *bytes;           // its value (NULL until an Add first runs)
} CompEdit;

static bool comp_valid(const void *d) { const CompEdit *x = d; return World_IsAlive((*x->world), x->e); }

static bool comp_add(void *d) {
    CompEdit *x = d;
    if (!x->bytes && World_Has((*x->world), x->e, x->c)) return false;
    void *data = World_AddRaw((*x->world), x->e, x->c);
    if (!data) return false;
    if (x->bytes) { memcpy(data, x->bytes, x->size); return true; }
    const TypeInfo *t = World_ComponentType((*x->world), x->c);
    x->size = t ? (unsigned)t->size : 0;
    x->bytes = malloc(x->size ? x->size : 1);
    if (!x->bytes) { World_Remove((*x->world), x->e, x->c); return false; }
    memcpy(x->bytes, data, x->size);
    return true;
}

static bool comp_remove(void *d) {
    CompEdit *x = d;
    if (!World_Has((*x->world), x->e, x->c)) return false;
    World_Remove((*x->world), x->e, x->c);
    return true;
}

static void comp_unadd(void *d) { comp_remove(d); }
static void comp_unremove(void *d) { comp_add(d); }
static void comp_free(void *d) { free(((CompEdit *)d)->bytes); }
static long long comp_bytes(const void *d) { return ((const CompEdit *)d)->size; }

static const CommandType add_cmd    = { "Add component", comp_valid, comp_add, comp_unadd, NULL, comp_free, comp_bytes };
static const CommandType remove_cmd = { "Remove component", comp_valid, comp_remove, comp_unremove, NULL, comp_free, comp_bytes };

bool SceneCmd_AddComponent(World **world, Entity entity, ComponentId c) {
    if (!world || !*world) return false;
    CompEdit x = { world, entity, c, 0, NULL };
    return Command_Run(&add_cmd, &x, sizeof x);
}

bool SceneCmd_RemoveComponent(World **world, Entity entity, ComponentId c) {
    const void *data = world && *world ? World_GetRaw(*world, entity, c) : NULL;
    const TypeInfo *t = data ? World_ComponentType(*world, c) : NULL;
    if (!t) return false;
    CompEdit x = { world, entity, c, (unsigned)t->size, malloc(t->size ? t->size : 1) };
    if (!x.bytes) return false;
    memcpy(x.bytes, data, t->size);
    return Command_Run(&remove_cmd, &x, sizeof x);
}

// ---------- Rename ----------

typedef struct {
    World **world;                 // where the World lives
    Entity e;
    CName before, after;
} Rename;

static CName *name_of(World *world, Entity entity) { return World_GetRaw(world, entity, World_FindComponent(world, "Name")); }

static bool rename_valid(const void *d) { const Rename *r = d; return name_of((*r->world), r->e) != NULL; }
static bool rename_do(void *d) {
    Rename *r = d;
    CName *n = name_of((*r->world), r->e);
    if (!n || strcmp(n->text, r->after.text) == 0) return false;
    r->before = *n;
    *n = r->after;
    return true;
}
static void rename_undo(void *d) {
    Rename *r = d;
    CName *n = name_of((*r->world), r->e);
    if (n) *n = r->before;
}

static const CommandType rename_cmd = { "Rename", rename_valid, rename_do, rename_undo, NULL, NULL, NULL };

bool SceneCmd_Rename(World **world, Entity entity, const char *name) {
    if (!world || !*world || !name) return false;
    Rename r;
    memset(&r, 0, sizeof r);
    r.world = world; r.e = entity;
    snprintf(r.after.text, sizeof r.after.text, "%s", name);
    return Command_Run(&rename_cmd, &r, sizeof r);
}
