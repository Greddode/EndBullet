// World cells: a big world as many small scene files, loaded and unloaded around the viewer (worldcells.h)
#include "engine/worldcells.h"
#include "engine/scene.h"
#include "engine/jobs.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "engine/profiler.h"
#include "engine/savefile.h"
#include "engine/navmesh.h"
#include "cJSON.h"
#include <raylib.h>
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *const axis_names[WORLDCELLS_AXIS_COUNT] = { "XZ", "XY" };

static const FieldInfo fields[] = {
    REFLECT_FIELD(CWorldCells, folder, FIELD_STRING, .tooltip = "Project folder with the cell files: c<x>_<z>.scene, such as c-1_3.scene"),
    REFLECT_FIELD(CWorldCells, cell_size, FIELD_F32, .min = 4, .max = 100000, .step = 8, .tooltip = "Side of one cell. Dense areas want a smaller one"),
    REFLECT_FIELD(CWorldCells, load_radius, FIELD_I32, .min = 0, .max = 16, .tooltip = "Cells loaded around the focus: 1 is a block of 3 x 3"),
    REFLECT_FIELD(CWorldCells, keep_radius, FIELD_I32, .min = 0, .max = 20, .tooltip = "Cells further away unload. A little more than the load radius, so walking back and forth does not reload"),
    REFLECT_FIELD(CWorldCells, axis, FIELD_ENUM, .enum_names = axis_names, .enum_count = WORLDCELLS_AXIS_COUNT, .tooltip = "XZ: ground of a 3D world. XY: a 2D world"),
    REFLECT_FIELD(CWorldCells, follow, FIELD_STRING, .tooltip = "Name of the entity to load around (the player). Empty: the main camera"),
    REFLECT_FIELD(CWorldCells, keep_changes, FIELD_BOOL, .tooltip = "Remember what changed in a cell when it unloads, and put it back when it loads"),
    REFLECT_FIELD(CWorldCells, budget_ms, FIELD_F32, .min = 0.2f, .max = 20, .step = 0.2f, .tooltip = "Most milliseconds a frame spends on comparing and unloading cells"),
};

static const CWorldCells defaults = {
    .folder = "world/cells", .cell_size = 512, .load_radius = 1, .keep_radius = 2, .axis = WORLDCELLS_XZ,
    .keep_changes = true, .budget_ms = 2,
};

const TypeInfo CWorldCellsType = REFLECT_NAMED_TYPE(CWorldCells, "WorldCells", fields, &defaults,
                                                    .tooltip = "Loads the world in pieces around the player: one scene file per cell, and only what changed is saved");

// ---------- Remembered changes ----------

// What differs from a cell's file: entities that are gone, and entities that are new or changed (whole
// entity objects of a scene file, found by their id)
typedef struct {
    char     folder[96];
    int      x, z;
    uint32_t *removed;      // sorted
    int      n_removed;
    cJSON    *set;          // array of entity objects
} Delta;

static Delta *deltas;
static int n_deltas, cap_deltas;

static char project_root[512];

void WorldCells_SetRoot(const char *root) {
    if (root == project_root) return;
    snprintf(project_root, sizeof project_root, "%s", root ? root : "");
}

static Delta *delta_find(const char *folder, int x, int z) {
    for (int i = 0; i < n_deltas; i++)
        if (deltas[i].x == x && deltas[i].z == z && strcmp(deltas[i].folder, folder) == 0) return &deltas[i];
    return NULL;
}

static void delta_free(Delta *d) { free(d->removed); cJSON_Delete(d->set); memset(d, 0, sizeof *d); }

static void delta_drop(Delta *d) {
    delta_free(d);
    *d = deltas[--n_deltas];
}

static Delta *delta_make(const char *folder, int x, int z) {
    Delta *d = delta_find(folder, x, z);
    if (d) return d;
    if (n_deltas == cap_deltas) {
        int cap = cap_deltas ? cap_deltas * 2 : 16;
        Delta *grown = realloc(deltas, sizeof *deltas * (size_t)cap);
        if (!grown) return NULL;
        deltas = grown;
        cap_deltas = cap;
    }
    d = &deltas[n_deltas++];
    memset(d, 0, sizeof *d);
    snprintf(d->folder, sizeof d->folder, "%s", folder);
    d->x = x; d->z = z;
    d->set = cJSON_CreateArray();
    return d;
}

static void deltas_clear(void) {
    for (int i = 0; i < n_deltas; i++) delta_free(&deltas[i]);
    n_deltas = 0;
}

static uint32_t entity_id(const cJSON *je) {
    const cJSON *id = cJSON_GetObjectItemCaseSensitive(je, "id");
    return cJSON_IsNumber(id) && id->valuedouble >= 1 && id->valuedouble <= 0x7FFFFFFF ? (uint32_t)id->valuedouble : 0;
}

static int cmp_u32(const void *a, const void *b) {
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return x < y ? -1 : x > y;
}

typedef struct { uint32_t id; uint64_t hash; cJSON *obj; } IdHash;

static int cmp_idhash(const void *a, const void *b) {
    uint32_t x = ((const IdHash *)a)->id, y = ((const IdHash *)b)->id;
    return x < y ? -1 : x > y;
}

// Puts a delta's changes into a cell file's JSON, before the entities are made
static void delta_apply(const Delta *d, cJSON *json) {
    cJSON *ents = cJSON_GetObjectItemCaseSensitive(json, "entities");
    if (!cJSON_IsArray(ents)) return;
    int n_set = cJSON_GetArraySize(d->set);
    IdHash *set = calloc((size_t)(n_set ? n_set : 1), sizeof *set);
    bool *used = calloc((size_t)(n_set ? n_set : 1), sizeof *used);
    if (!set || !used) { free(set); free(used); return; }
    int k = 0;
    for (cJSON *s = d->set->child; s; s = s->next) set[k++] = (IdHash){ entity_id(s), 0, s };
    n_set = k;
    qsort(set, (size_t)n_set, sizeof *set, cmp_idhash);
    for (cJSON *je = ents->child, *next; je; je = next) {
        next = je->next;
        uint32_t id = entity_id(je);
        if (d->n_removed && bsearch(&id, d->removed, (size_t)d->n_removed, sizeof *d->removed, cmp_u32)) {
            cJSON_Delete(cJSON_DetachItemViaPointer(ents, je));
            continue;
        }
        IdHash *found = n_set ? bsearch(&(IdHash){ id, 0, NULL }, set, (size_t)n_set, sizeof *set, cmp_idhash) : NULL;
        if (found) {
            cJSON *copy = cJSON_Duplicate(found->obj, true);
            if (copy) cJSON_ReplaceItemViaPointer(ents, je, copy);
            used[found - set] = true;
        }
    }
    for (int i = 0; i < n_set; i++) {
        if (used[i]) continue;
        cJSON *copy = cJSON_Duplicate(set[i].obj, true);
        if (copy) cJSON_AddItemToArray(ents, copy);
    }
    free(set);
    free(used);
}

// ---------- Layers and cells ----------

typedef enum { CELL_READING, CELL_READY, CELL_BASELINE, CELL_LOADED, CELL_DIFF, CELL_DESTROY } CellState;

typedef struct {
    char    path[600];
    char    nav_path[600];
    cJSON   *json;
    NavigationMesh *nav;       // the cell's baked navigation, if it has one
    atomic_int done;
} ReadJob;

typedef struct {
    int       x, z;
    CellState state;
    Entity    root;
    ReadJob   *job;
    NavigationMesh *nav;       // this cell's navigation tile, while it is loaded (the tiles own it)
    IdHash    *base;           // what the cell held when it was made (or last compared): id and a hash of its entity
    int       n_base;
    // A pass over the cell's entities (the baseline after loading, or a comparison for unloading)
    bool      diffing;         // comparing (else: taking the baseline)
    Entity    *roots;
    int       n_roots, pos;
    IdHash    *live;
    int       n_live, cap_live;
    cJSON     *changed;        // entity objects that are new or differ from base
    bool      staying;         // after the pass the cell stays loaded (a save), else it is unloaded
    bool      has_base;        // base is complete (an empty cell has one too)
} Cell;

typedef struct {
    Entity       owner;
    CWorldCells  s;
    Cell         **cells;
    int          n, cap;
    JobCounter   inflight;
    int          mig_cell, mig_pos;
    Entity       follow_entity;
    int          follow_tick;
} Layer;

#define MAX_LAYERS 16
static Layer *layers[MAX_LAYERS];
static int n_layers;

static ComponentId cells_id(const World *world) { return World_FindComponent(world, "WorldCells"); }

static void cell_name(char *out, size_t cap, int x, int z) { snprintf(out, cap, "Cell %d,%d", x, z); }

static void cell_path(const Layer *l, int x, int z, char *out, size_t cap) {
    if (project_root[0] && l->s.folder[0] != '/')
        snprintf(out, cap, "%.400s/%.95s/c%d_%d.scene", project_root, l->s.folder, x, z);
    else snprintf(out, cap, "%s/c%d_%d.scene", l->s.folder, x, z);
}

static Cell *layer_find(const Layer *l, int x, int z) {
    for (int i = 0; i < l->n; i++) if (l->cells[i]->x == x && l->cells[i]->z == z) return l->cells[i];
    return NULL;
}

static void cell_free(Cell *c) {
    if (c->nav) NavTiles_Remove(c->nav);
    if (c->job) { cJSON_Delete(c->job->json); NavigationMesh_Free(c->job->nav); free(c->job); }
    free(c->base); free(c->roots); free(c->live);
    cJSON_Delete(c->changed);
    free(c);
}

static void layer_remove(Layer *l, int i) {
    cell_free(l->cells[i]);
    l->cells[i] = l->cells[--l->n];
}

static void layer_free(Layer *l, World *world, bool destroy_entities) {
    Jobs_Wait(&l->inflight);                              // a worker may still be reading a cell
    for (int i = 0; i < l->n; i++) {
        Cell *c = l->cells[i];
        if (destroy_entities && c->root && World_IsAlive(world, c->root)) Scene_DestroyTree(world, c->root);
        cell_free(c);
    }
    free(l->cells);
    free(l);
}

static double now(void) { return GetTime(); }

static uint64_t fnv(const char *s) {
    uint64_t h = 1469598103934665603ULL;
    for (; *s; s++) { h ^= (unsigned char)*s; h *= 1099511628211ULL; }
    return h;
}

// ---------- Reading a cell (worker thread) ----------

static void read_job(void *data) {
    ReadJob *j = data;
    if (VirtualFiles_Exists(j->path)) j->json = VirtualFiles_LoadJSON(j->path);
    if (VirtualFiles_Exists(j->nav_path)) j->nav = NavigationMesh_Load(j->nav_path);
    atomic_store(&j->done, 1);
}

static cJSON *empty_scene(void) {
    cJSON *json = cJSON_CreateObject();
    cJSON_AddNumberToObject(json, "format", SCENE_FORMAT);
    cJSON_AddArrayToObject(json, "entities");
    return json;
}

static Cell *cell_start(Layer *l, int x, int z, bool inline_now) {
    if (l->n == l->cap) {
        int cap = l->cap ? l->cap * 2 : 16;
        Cell **grown = realloc(l->cells, sizeof *grown * (size_t)cap);
        if (!grown) return NULL;
        l->cells = grown;
        l->cap = cap;
    }
    Cell *c = calloc(1, sizeof *c);
    ReadJob *j = calloc(1, sizeof *j);
    if (!c || !j) { free(c); free(j); return NULL; }
    c->x = x; c->z = z; c->job = j; c->state = CELL_READING;
    cell_path(l, x, z, j->path, sizeof j->path);
    snprintf(j->nav_path, sizeof j->nav_path, "%.*s", (int)strlen(j->path) - 6, j->path);       // c<x>_<z>.navmesh beside the scene
    strncat(j->nav_path, ".navmesh", sizeof j->nav_path - strlen(j->nav_path) - 1);
    l->cells[l->n++] = c;
    if (inline_now) read_job(j);
    else Jobs_Run(read_job, j, &l->inflight);             // no Jobs_Init: runs now
    return c;
}

// ---------- Making a cell's entities (main thread) ----------

static void cell_make(Layer *l, World *world, Cell *c) {
    PROFILE_ZONE(z, "Cell make");
    Profiler_Begin(z);
    cJSON *json = c->job->json;
    c->job->json = NULL;
    if (!json) json = empty_scene();
    if (l->s.keep_changes) {
        const Delta *d = delta_find(l->s.folder, c->x, c->z);
        if (d) delta_apply(d, json);
    }
    char name[48];
    cell_name(name, sizeof name, c->x, c->z);
    c->root = Scene_Create(world, name, ENTITY_NULL);
    Scene_FromJSON(world, json, c->root, NULL, 0);
    cJSON_Delete(json);
    if (c->job->nav) { c->nav = c->job->nav; if (!NavTiles_Add(c->nav)) c->nav = NULL; }
    free(c->job);
    c->job = NULL;
    c->state = l->s.keep_changes ? CELL_BASELINE : CELL_LOADED;
    Profiler_End(z);
}

// ---------- Passes over a cell's entities ----------

static void pass_begin(Cell *c, World *world, bool diffing, bool staying) {
    free(c->roots); free(c->live);
    cJSON_Delete(c->changed);
    c->roots = NULL; c->live = NULL; c->changed = NULL;
    c->n_roots = c->pos = c->n_live = c->cap_live = 0;
    c->diffing = diffing;
    c->staying = staying;
    if (diffing) c->changed = cJSON_CreateArray();
    int n = 0;
    for (Entity e = Scene_FirstChild(world, c->root); e; e = Scene_NextSibling(world, e)) n++;
    c->roots = malloc(sizeof *c->roots * (size_t)(n ? n : 1));
    if (!c->roots) return;
    for (Entity e = Scene_FirstChild(world, c->root); e && c->n_roots < n; e = Scene_NextSibling(world, e)) c->roots[c->n_roots++] = e;
}

static const IdHash *base_find(const Cell *c, uint32_t id) {
    return c->n_base ? bsearch(&(IdHash){ id, 0, NULL }, c->base, (size_t)c->n_base, sizeof *c->base, cmp_idhash) : NULL;
}

// Looks at up to the next few roots; returns true when every root has been looked at
static bool pass_step(Cell *c, const World *world, double deadline) {
    while (c->pos < c->n_roots) {
        Entity batch[32];
        int nb = 0;
        while (nb < 32 && c->pos < c->n_roots) {
            Entity e = c->roots[c->pos++];
            if (World_IsAlive(world, e)) batch[nb++] = e;
        }
        if (nb) {
            cJSON *json = Scene_ToJSON(world, batch, nb);
            cJSON *ents = json ? cJSON_GetObjectItemCaseSensitive(json, "entities") : NULL;
            for (cJSON *je = ents ? ents->child : NULL, *next; je; je = next) {
                next = je->next;
                uint32_t id = entity_id(je);
                char *text = cJSON_PrintUnformatted(je);
                uint64_t h = text ? fnv(text) : 0;
                cJSON_free(text);
                if (c->n_live == c->cap_live) {
                    int cap = c->cap_live ? c->cap_live * 2 : 256;
                    IdHash *grown = realloc(c->live, sizeof *grown * (size_t)cap);
                    if (!grown) break;
                    c->live = grown;
                    c->cap_live = cap;
                }
                c->live[c->n_live++] = (IdHash){ id, h, NULL };
                if (c->diffing) {
                    const IdHash *was = base_find(c, id);
                    if (!was || was->hash != h) cJSON_AddItemToArray(c->changed, cJSON_DetachItemViaPointer(ents, je));
                }
            }
            cJSON_Delete(json);
        }
        if (deadline > 0 && now() > deadline) break;
    }
    return c->pos >= c->n_roots;
}

// The pass is done: the live list is the new baseline
static void take_baseline(Cell *c) {
    if (c->n_live) qsort(c->live, (size_t)c->n_live, sizeof *c->live, cmp_idhash);
    free(c->base);
    c->base = c->live;
    c->has_base = true;
    c->n_base = c->n_live;
    c->live = NULL; c->n_live = c->cap_live = 0;
}

// Works out what differs from the file: the old delta, plus the changes since the cell was made or last compared
static void commit_delta(const Layer *l, Cell *c) {
    if (c->n_live) qsort(c->live, (size_t)c->n_live, sizeof *c->live, cmp_idhash);
    Delta *old = delta_find(l->s.folder, c->x, c->z);
    // removed: ids the cell held that are gone now, and the old delta's removed that did not come back
    uint32_t *removed = malloc(sizeof *removed * (size_t)(c->n_base + (old ? old->n_removed : 0) + 1));
    cJSON *set = cJSON_CreateArray();
    if (!removed || !set) { free(removed); cJSON_Delete(set); return; }
    int n_removed = 0;
    for (int i = 0; i < c->n_base; i++) {
        uint32_t id = c->base[i].id;
        if (!bsearch(&(IdHash){ id, 0, NULL }, c->live, (size_t)c->n_live, sizeof *c->live, cmp_idhash)) removed[n_removed++] = id;
    }
    if (old) {
        for (int i = 0; i < old->n_removed; i++) {
            uint32_t id = old->removed[i];
            if (!bsearch(&(IdHash){ id, 0, NULL }, c->live, (size_t)c->n_live, sizeof *c->live, cmp_idhash)) removed[n_removed++] = id;
        }
        // old entries for entities that are still there and did not change since: the cell was made from them
        for (cJSON *s = old->set->child; s; s = s->next) {
            uint32_t id = entity_id(s);
            bool live = c->n_live && bsearch(&(IdHash){ id, 0, NULL }, c->live, (size_t)c->n_live, sizeof *c->live, cmp_idhash);
            bool changed = false;
            for (cJSON *ch = c->changed->child; ch && !changed; ch = ch->next) changed = entity_id(ch) == id;
            if (live && !changed) cJSON_AddItemToArray(set, cJSON_Duplicate(s, true));
        }
    }
    for (cJSON *ch = c->changed->child; ch;) {
        cJSON *next = ch->next;
        cJSON_AddItemToArray(set, cJSON_DetachItemViaPointer(c->changed, ch));
        ch = next;
    }
    qsort(removed, (size_t)n_removed, sizeof *removed, cmp_u32);
    if (!n_removed && !cJSON_GetArraySize(set)) {
        if (old) delta_drop(old);
        free(removed);
        cJSON_Delete(set);
        return;
    }
    Delta *d = delta_make(l->s.folder, c->x, c->z);
    if (!d) { free(removed); cJSON_Delete(set); return; }
    free(d->removed);
    cJSON_Delete(d->set);
    d->removed = removed;
    d->n_removed = n_removed;
    d->set = set;
}

// A finished pass: a baseline, or a comparison (kept, then the cell stays or goes)
static void pass_finish(Layer *l, Cell *c) {
    if (c->diffing) {
        commit_delta(l, c);
        if (c->staying) { take_baseline(c); c->state = CELL_LOADED; }
        else c->state = CELL_DESTROY;
        cJSON_Delete(c->changed);
        c->changed = NULL;
    } else {
        take_baseline(c);
        c->state = CELL_LOADED;
    }
    free(c->roots);
    c->roots = NULL;
    c->n_roots = c->pos = 0;
}

// Runs a pass to its end at once
static void pass_all(Layer *l, World *world, Cell *c) {
    while (!pass_step(c, world, 0)) {}
    pass_finish(l, c);
}

// ---------- Layers ----------

static int cell_of(float v, float size) { return (int)floorf(v / size); }

static void split_point(const Layer *l, Vector3 p, int *x, int *z) {
    float b = l->s.axis == WORLDCELLS_XY ? p.y : p.z;
    *x = cell_of(p.x, l->s.cell_size);
    *z = cell_of(b, l->s.cell_size);
}

static Entity find_named(World *world, const char *name) {
    ComponentId nid = World_FindComponent(world, "Name");
    if (nid == COMPONENT_NONE) return ENTITY_NULL;
    for (Query q = World_Query(world, &nid, 1); Query_Next(&q);)
        if (strcmp(Scene_Name(world, q.entity), name) == 0) return q.entity;
    return ENTITY_NULL;
}

static bool focus_of(Layer *l, World *world, Vector3 *out) {
    if (l->s.follow[0]) {
        if (!World_IsAlive(world, l->follow_entity) || strcmp(Scene_Name(world, l->follow_entity), l->s.follow) != 0) {
            l->follow_entity = ENTITY_NULL;
            if (l->follow_tick++ % 30 == 0) l->follow_entity = find_named(world, l->s.follow);
        }
        if (l->follow_entity) { *out = Scene_WorldPosition(world, l->follow_entity); return true; }
    }
    Camera3D cam;
    if (Scene_MainCamera(world, &cam)) { *out = cam.position; return true; }
    return false;
}

static void sanitize(CWorldCells *s) {
    if (!(s->cell_size >= 4)) s->cell_size = 4;
    if (s->load_radius < 0) s->load_radius = 0;
    if (s->keep_radius < s->load_radius) s->keep_radius = s->load_radius;
    if (!(s->budget_ms > 0.1f)) s->budget_ms = 0.1f;
}

static bool same_layout(const CWorldCells *a, const CWorldCells *b) {
    return strcmp(a->folder, b->folder) == 0 && a->cell_size == b->cell_size && a->axis == b->axis;
}

static int dist(const Cell *c, int fx, int fz) {
    int dx = abs(c->x - fx), dz = abs(c->z - fz);
    return dx > dz ? dx : dz;
}

// The cells near the focus that are not there yet, nearest first
static void want_cells(Layer *l, int fx, int fz, int max_new, bool inline_now) {
    int started = 0;
    for (int ring = 0; ring <= l->s.load_radius && started < max_new; ring++)
        for (int dz = -ring; dz <= ring && started < max_new; dz++)
            for (int dx = -ring; dx <= ring && started < max_new; dx++) {
                if (abs(dx) != ring && abs(dz) != ring) continue;
                if (layer_find(l, fx + dx, fz + dz)) continue;
                if (cell_start(l, fx + dx, fz + dz, inline_now)) started++;
            }
}

static int pending_in(const Layer *l) {
    int n = 0;
    for (int i = 0; i < l->n; i++) {
        CellState st = l->cells[i]->state;
        if (st == CELL_READING || st == CELL_READY || st == CELL_BASELINE) n++;
    }
    return n;
}

static Layer *layer_new(Entity owner, const CWorldCells *s) {
    Layer *l = calloc(1, sizeof *l);
    if (!l) return NULL;
    l->owner = owner;
    l->s = *s;
    sanitize(&l->s);
    return l;
}

// Hands a top-level entity that has walked into another loaded cell over to it
static void migrate(Layer *l, World *world, int budget) {
    if (!l->n) return;
    if (l->mig_cell >= l->n) { l->mig_cell = 0; l->mig_pos = 0; }
    int guard = l->n;
    while (budget > 0 && guard-- > 0) {
        Cell *c = l->cells[l->mig_cell];
        if (c->state != CELL_LOADED || !World_IsAlive(world, c->root)) { l->mig_cell = (l->mig_cell + 1) % l->n; l->mig_pos = 0; continue; }
        int skip = l->mig_pos;
        Entity e = Scene_FirstChild(world, c->root);
        while (e && skip-- > 0) e = Scene_NextSibling(world, e);       // a slice per frame; the list does not change much
        int seen = 0;
        while (e && budget > 0) {
            Entity next = Scene_NextSibling(world, e);
            Vector3 p = Scene_WorldPosition(world, e);
            int x, z;
            split_point(l, p, &x, &z);
            if (x != c->x || z != c->z) {
                Cell *to = layer_find(l, x, z);
                if (to && to->state == CELL_LOADED && World_IsAlive(world, to->root)) {
                    Scene_SetParent(world, e, to->root, ENTITY_NULL, true);
                    seen--;                                   // it left this list: the next one takes its place
                }
            }
            seen++;
            budget--;
            e = next;
        }
        l->mig_pos += seen;
        if (!e) { l->mig_cell = (l->mig_cell + 1) % l->n; l->mig_pos = 0; }
        else break;
    }
}

static void layer_update(Layer *l, World *world, float dt, bool blocking) {
    (void)dt;
    double start = now();
    double deadline = start + l->s.budget_ms / 1000.0;
    Vector3 focus;
    if (!focus_of(l, world, &focus)) return;
    int fx, fz;
    split_point(l, focus, &fx, &fz);

    // Cells to bring in (a few reads at a time)
    int reading = 0;
    for (int i = 0; i < l->n; i++) if (l->cells[i]->state == CELL_READING) reading++;
    int room = 4 - reading;
    if (blocking) room = 1 << 20;
    if (room > 0) want_cells(l, fx, fz, room, blocking);

    // Reads that finished become entities: one cell a frame (all of them when blocking)
    int made = 0;
    for (int i = 0; i < l->n; i++) {
        Cell *c = l->cells[i];
        if (c->state == CELL_READING && atomic_load(&c->job->done)) c->state = CELL_READY;
    }
    for (int ring = 0; ring <= l->s.load_radius + 1; ring++)
        for (int i = 0; i < l->n; i++) {
            Cell *c = l->cells[i];
            if (c->state != CELL_READY || dist(c, fx, fz) != ring) continue;
            if (made && !blocking) continue;
            cell_make(l, world, c);
            made++;
        }

    // Slices of work: baselines of new cells, comparisons and removal of far ones
    for (int i = 0; i < l->n; i++) {
        Cell *c = l->cells[i];
        if (c->state == CELL_LOADED && dist(c, fx, fz) > l->s.keep_radius) {
            if (l->s.keep_changes) {
                pass_begin(c, world, true, false);
                c->state = CELL_DIFF;
            } else c->state = CELL_DESTROY;
        }
    }
    for (int i = 0; i < l->n; i++) {
        Cell *c = l->cells[i];
        if (c->state == CELL_BASELINE) {
            if (!c->roots) pass_begin(c, world, false, true);
            if (blocking) { pass_all(l, world, c); continue; }
            if (pass_step(c, world, deadline)) pass_finish(l, c);
        } else if (c->state == CELL_DIFF) {
            if (blocking) { pass_all(l, world, c); continue; }
            if (pass_step(c, world, deadline)) pass_finish(l, c);
        }
        if (!blocking && now() > deadline) break;
    }
    for (int i = 0; i < l->n; i++) {
        Cell *c = l->cells[i];
        if (c->state != CELL_DESTROY) continue;
        if (!c->root || !World_IsAlive(world, c->root)) { layer_remove(l, i--); continue; }
        // children one by one while time lasts, then the root
        for (Entity e = Scene_FirstChild(world, c->root), next; e; e = next) {
            next = Scene_NextSibling(world, e);
            Scene_DestroyTree(world, e);
            if (!blocking && now() > deadline) break;
        }
        if (!Scene_FirstChild(world, c->root)) { Scene_DestroyTree(world, c->root); layer_remove(l, i--); }
        if (!blocking && now() > deadline) break;
    }
    if (!blocking) migrate(l, world, 1500);
}

// ---------- Public ----------

void WorldCells_Update(World *world, const char *root, float dt) {
    PROFILE_ZONE(z, "World cells");
    WorldCells_SetRoot(root);
    ComponentId cid = cells_id(world);
    if (cid == COMPONENT_NONE && !n_layers) return;
    Profiler_Begin(z);
    // Layers follow the components: new ones start, changed ones restart, missing ones go
    for (int i = 0; i < n_layers; i++) {
        Layer *l = layers[i];
        CWorldCells *s = cid != COMPONENT_NONE && World_IsAlive(world, l->owner) ? World_GetRaw(world, l->owner, cid) : NULL;
        CWorldCells now_s;
        if (s) { now_s = *s; sanitize(&now_s); }
        if (!s || !same_layout(&l->s, &now_s)) {
            layer_free(l, world, true);
            layers[i--] = layers[--n_layers];
        } else l->s = now_s;
    }
    bool fresh = false;
    for (Query q = World_Query(world, &cid, 1); cid != COMPONENT_NONE && Query_Next(&q);) {
        bool known = false;
        for (int i = 0; i < n_layers; i++) known = known || layers[i]->owner == q.entity;
        if (known) continue;
        if (n_layers == MAX_LAYERS) {                      // said once per component, not every frame
            static Entity warned;
            if (warned != q.entity) { warned = q.entity; Log_Error("WorldCells: at most %d layers work at once; this one is left out", MAX_LAYERS); }
            continue;
        }
        Layer *l = layer_new(q.entity, q.data[0]);
        if (l) { layers[n_layers++] = l; fresh = true; }
    }
    if (fresh) { Scene_UpdateTransforms(world); }
    for (int i = 0; i < n_layers; i++) layer_update(layers[i], world, dt, fresh && layers[i]->n == 0);
    Profiler_End(z);
}

void WorldCells_LoadNow(World *world) {
    ComponentId cid = cells_id(world);
    if (cid == COMPONENT_NONE) return;
    Scene_UpdateTransforms(world);
    WorldCells_Update(world, project_root, 0);                  // makes the layers
    for (int i = 0; i < n_layers; i++) layer_update(layers[i], world, 0, true);
}

void WorldCells_Reset(void) {
    for (int i = 0; i < n_layers; i++) {
        Jobs_Wait(&layers[i]->inflight);
        for (int k = 0; k < layers[i]->n; k++) cell_free(layers[i]->cells[k]);
        free(layers[i]->cells);
        free(layers[i]);
    }
    n_layers = 0;
    deltas_clear();
}

void WorldCells_Forget(void) { deltas_clear(); }

// Compares every loaded cell with what it was made from, now
static void flush_all(World *world, bool staying) {
    for (int i = 0; i < n_layers; i++) {
        Layer *l = layers[i];
        if (!l->s.keep_changes) continue;
        for (int k = 0; k < l->n; k++) {
            Cell *c = l->cells[k];
            if (!c->root || !World_IsAlive(world, c->root)) continue;
            if (c->state == CELL_BASELINE) { if (!c->roots) pass_begin(c, world, false, true); pass_all(l, world, c); }
            if (c->state == CELL_DIFF) { pass_all(l, world, c); continue; }
            if (c->state != CELL_LOADED || !c->has_base) continue;
            pass_begin(c, world, true, staying);
            pass_all(l, world, c);
        }
    }
}

void WorldCells_LevelLeave(World *world) {
    if (!n_layers) return;
    flush_all(world, false);
    for (int i = 0; i < n_layers; i++) {
        Layer *l = layers[i];
        Jobs_Wait(&l->inflight);
        for (int k = 0; k < l->n; k++) cell_free(l->cells[k]);       // the level's entities are destroyed by the caller
        free(l->cells);
        free(l);
    }
    n_layers = 0;
}

struct WorldCellsPark { Layer *layers[MAX_LAYERS]; int count; };

WorldCellsPark *WorldCells_LevelPark(World *world) {
    if (!n_layers) return NULL;
    WorldCellsPark *park = calloc(1, sizeof *park);
    if (!park) return NULL;
    flush_all(world, true);
    for (int i = 0; i < n_layers; i++) {
        Jobs_Wait(&layers[i]->inflight);
        for (int k = 0; k < layers[i]->n; k++) if (layers[i]->cells[k]->nav) NavTiles_Take(layers[i]->cells[k]->nav);
        park->layers[park->count++] = layers[i];
    }
    n_layers = 0;
    return park;
}

void WorldCells_LevelReturn(WorldCellsPark *park) {
    if (!park) return;
    for (int i = 0; i < park->count; i++) {
        Layer *l = park->layers[i];
        if (n_layers == MAX_LAYERS) { layer_free(l, NULL, false); continue; }
        for (int k = 0; k < l->n; k++) if (l->cells[k]->nav && !NavTiles_Add(l->cells[k]->nav)) l->cells[k]->nav = NULL;
        layers[n_layers++] = l;
    }
    free(park);
}

void WorldCells_ParkedFree(WorldCellsPark *park) {
    if (!park) return;
    for (int i = 0; i < park->count; i++) {
        Layer *l = park->layers[i];
        for (int k = 0; k < l->n; k++) { NavigationMesh_Free(l->cells[k]->nav); l->cells[k]->nav = NULL; }      // not among the tiles
        layer_free(l, NULL, false);
    }
    free(park);
}

bool WorldCells_IsRoot(const WorldCellsPark *park, Entity entity) {
    for (int i = 0; i < (park ? park->count : n_layers); i++) {
        const Layer *l = park ? park->layers[i] : layers[i];
        for (int k = 0; k < l->n; k++) if (l->cells[k]->root == entity) return true;
    }
    return false;
}

bool WorldCells_IsLoaded(const World *world, float a, float b) {
    for (int i = 0; i < n_layers; i++) {
        const Layer *l = layers[i];
        Cell *c = layer_find(l, cell_of(a, l->s.cell_size), cell_of(b, l->s.cell_size));
        if (!c || c->state == CELL_READING || c->state == CELL_READY) return false;
    }
    (void)world;
    return true;
}

int WorldCells_Loaded(const World *world) {
    (void)world;
    int n = 0;
    for (int i = 0; i < n_layers; i++)
        for (int k = 0; k < layers[i]->n; k++) n += layers[i]->cells[k]->state == CELL_LOADED || layers[i]->cells[k]->state == CELL_BASELINE;
    return n;
}

int WorldCells_Pending(const World *world) {
    (void)world;
    int n = 0;
    for (int i = 0; i < n_layers; i++) n += pending_in(layers[i]);
    return n;
}

Entity WorldCells_RootAt(const World *world, float a, float b) {
    (void)world;
    for (int i = 0; i < n_layers; i++) {
        const Layer *l = layers[i];
        Cell *c = layer_find(l, cell_of(a, l->s.cell_size), cell_of(b, l->s.cell_size));
        if (c && (c->state == CELL_LOADED || c->state == CELL_BASELINE) && c->root) return c->root;
    }
    return ENTITY_NULL;
}

// ---------- Saving the changes ----------

static char *state_text;

const char *WorldCells_State(World *world) {
    flush_all(world, true);
    cJSON_free(state_text);
    state_text = NULL;
    if (!n_deltas) return "";
    cJSON *doc = cJSON_CreateObject();
    cJSON_AddNumberToObject(doc, "format", 1);
    cJSON *list = cJSON_AddArrayToObject(doc, "cells");
    for (int i = 0; i < n_deltas; i++) {
        const Delta *d = &deltas[i];
        cJSON *jd = cJSON_CreateObject();
        cJSON_AddStringToObject(jd, "folder", d->folder);
        cJSON_AddNumberToObject(jd, "x", d->x);
        cJSON_AddNumberToObject(jd, "z", d->z);
        cJSON *rem = cJSON_AddArrayToObject(jd, "removed");
        for (int k = 0; k < d->n_removed; k++) cJSON_AddItemToArray(rem, cJSON_CreateNumber(d->removed[k]));
        cJSON_AddItemToObject(jd, "set", cJSON_Duplicate(d->set, true));
        cJSON_AddItemToArray(list, jd);
    }
    state_text = cJSON_PrintUnformatted(doc);
    cJSON_Delete(doc);
    return state_text ? state_text : "";
}

bool WorldCells_Restore(World *world, const char *state) {
    cJSON *doc = state && state[0] ? cJSON_Parse(state) : NULL;
    if (state && state[0] && !doc) { Log_Error("WorldCells: the saved changes are not valid"); return false; }
    // What is loaded was made without them: it is made again
    for (int i = 0; i < n_layers; i++) {
        Layer *l = layers[i];
        Jobs_Wait(&l->inflight);
        for (int k = 0; k < l->n; k++)
            if (l->cells[k]->root && World_IsAlive(world, l->cells[k]->root)) Scene_DestroyTree(world, l->cells[k]->root);
        for (int k = 0; k < l->n; k++) cell_free(l->cells[k]);
        l->n = 0;
    }
    deltas_clear();
    const cJSON *list = doc ? cJSON_GetObjectItemCaseSensitive(doc, "cells") : NULL;
    const cJSON *jd;
    cJSON_ArrayForEach(jd, list) {
        const cJSON *folder = cJSON_GetObjectItemCaseSensitive(jd, "folder");
        const cJSON *x = cJSON_GetObjectItemCaseSensitive(jd, "x"), *z = cJSON_GetObjectItemCaseSensitive(jd, "z");
        if (!cJSON_IsString(folder) || !cJSON_IsNumber(x) || !cJSON_IsNumber(z)) continue;
        Delta *d = delta_make(folder->valuestring, (int)x->valuedouble, (int)z->valuedouble);
        if (!d) continue;
        const cJSON *rem = cJSON_GetObjectItemCaseSensitive(jd, "removed");
        int n = cJSON_GetArraySize(rem);
        free(d->removed);
        d->removed = malloc(sizeof *d->removed * (size_t)(n ? n : 1));
        d->n_removed = 0;
        const cJSON *r;
        cJSON_ArrayForEach(r, rem) if (d->removed && cJSON_IsNumber(r)) d->removed[d->n_removed++] = (uint32_t)r->valuedouble;
        if (d->removed) qsort(d->removed, (size_t)d->n_removed, sizeof *d->removed, cmp_u32);
        const cJSON *set = cJSON_GetObjectItemCaseSensitive(jd, "set");
        cJSON_Delete(d->set);
        d->set = cJSON_IsArray(set) ? cJSON_Duplicate(set, true) : cJSON_CreateArray();
    }
    cJSON_Delete(doc);
    if (n_layers) WorldCells_LoadNow(world);
    return true;
}

// ---------- Cutting a scene into cells ----------

static void project_file(const char *rel, char *out, size_t cap) {
    if (project_root[0] && rel[0] != '/' && !strchr(rel, ':')) snprintf(out, cap, "%s/%s", project_root, rel);
    else snprintf(out, cap, "%s", rel);
}

// Things that belong to the whole scene, not to a place: they stay out of the cells
static const char *const scene_wide[] = { "WorldCells", "Camera", "Camera2D", "Light", "Sky", "PostFx", "PostEffect", "Terrain", "VoxelWorld", "AudioListener" };

static bool root_is_scene_wide(const World *world, Entity e) {
    for (size_t i = 0; i < sizeof scene_wide / sizeof *scene_wide; i++) {
        ComponentId id = World_FindComponent(world, scene_wide[i]);
        if (id != COMPONENT_NONE && World_GetRaw(world, e, id)) return true;
    }
    return false;
}

static bool json_is_scene_wide(const cJSON *je) {
    const cJSON *comps = cJSON_GetObjectItemCaseSensitive(je, "components");
    for (size_t i = 0; i < sizeof scene_wide / sizeof *scene_wide; i++)
        if (cJSON_GetObjectItemCaseSensitive(comps, scene_wide[i])) return true;
    return false;
}

static int count_tree(const World *world, Entity e) {
    int n = 1;
    for (Entity c = Scene_FirstChild(world, e); c; c = Scene_NextSibling(world, c)) n += count_tree(world, c);
    return n;
}

void WorldCells_Census(const World *world, float cell_size, int axis, WorldCellsCensusFn fn, void *user) {
    if (!fn || !(cell_size >= 4)) return;
    for (Entity r = Scene_FirstRoot(world); r; r = Scene_NextSibling(world, r)) {
        if (root_is_scene_wide(world, r)) continue;
        Vector3 p = Scene_WorldPosition(world, r);
        fn(cell_of(p.x, cell_size), cell_of(axis == WORLDCELLS_XY ? p.y : p.z, cell_size), count_tree(world, r), user);
    }
}

// Writes the cell files for a scene's JSON
static int split_json(const cJSON *json, const char *folder, float cell_size, int axis) {
    const cJSON *ents = cJSON_GetObjectItemCaseSensitive(json, "entities");
    if (!cJSON_IsArray(ents)) return -1;
    int count = cJSON_GetArraySize(ents);
    // The cell of every entity: a top-level one by its position, the others with their parent (entities follow their parents)
    int *cx = calloc((size_t)(count ? count : 1), sizeof *cx);
    int *cz = calloc((size_t)(count ? count : 1), sizeof *cz);
    uint32_t *ids = calloc((size_t)(count ? count : 1), sizeof *ids);
    bool *skip = calloc((size_t)(count ? count : 1), sizeof *skip);
    bool *done = calloc((size_t)(count ? count : 1), sizeof *done);
    if (!cx || !cz || !ids || !skip || !done) { free(cx); free(cz); free(ids); free(skip); free(done); return -1; }
    int i = 0;
    for (const cJSON *je = ents->child; je; je = je->next, i++) {
        ids[i] = entity_id(je);
        const cJSON *parent = cJSON_GetObjectItemCaseSensitive(je, "parent");
        uint32_t pid = cJSON_IsNumber(parent) ? (uint32_t)parent->valuedouble : 0;
        int pj = -1;
        if (pid) for (int k = 0; k < i; k++) if (ids[k] == pid) { pj = k; break; }
        if (pj >= 0) { cx[i] = cx[pj]; cz[i] = cz[pj]; skip[i] = skip[pj]; continue; }
        skip[i] = json_is_scene_wide(je);
        float px = 0, pb = 0;
        const cJSON *tf = cJSON_GetObjectItemCaseSensitive(cJSON_GetObjectItemCaseSensitive(je, "components"), "Transform");
        const cJSON *pos = cJSON_GetObjectItemCaseSensitive(tf, "position");
        if (cJSON_GetArraySize(pos) >= 3) {
            px = (float)cJSON_GetArrayItem(pos, 0)->valuedouble;
            pb = (float)cJSON_GetArrayItem(pos, axis == WORLDCELLS_XY ? 1 : 2)->valuedouble;
        }
        cx[i] = cell_of(px, cell_size);
        cz[i] = cell_of(pb, cell_size);
    }
    char dir[600];
    project_file(folder, dir, sizeof dir);
    SaveFile_MakeFolder(dir);
    int written = 0;
    for (int a = 0; a < count; a++) {
        if (done[a] || skip[a]) continue;
        cJSON *out = empty_scene();
        cJSON *list = cJSON_GetObjectItemCaseSensitive(out, "entities");
        int b = a;
        for (const cJSON *je = cJSON_GetArrayItem(ents, a); je; je = je->next, b++) {
            if (skip[b] || cx[b] != cx[a] || cz[b] != cz[a] || done[b]) continue;
            done[b] = true;
            cJSON_AddItemToArray(list, cJSON_Duplicate(je, true));
        }
        char file[700];
        snprintf(file, sizeof file, "%s/c%d_%d.scene", dir, cx[a], cz[a]);
        char *text = Scene_Text(out);
        if (text && SaveFileText(file, text)) written++;
        cJSON_free(text);
        cJSON_Delete(out);
    }
    free(done); free(skip); free(cx); free(cz); free(ids);
    return written;
}

int WorldCells_Split(const char *scene, const char *folder, float cell_size, int axis) {
    if (!scene || !folder || !(cell_size >= 4)) return -1;
    char path[600];
    project_file(scene, path, sizeof path);
    cJSON *json = VirtualFiles_LoadJSON(path);
    if (!json) return -1;
    int n = split_json(json, folder, cell_size, axis);
    cJSON_Delete(json);
    return n;
}

int WorldCells_CutScene(World *world, const char *folder, float cell_size, int axis, bool remove) {
    if (!world || !folder || !(cell_size >= 4)) return -1;
    cJSON *json = Scene_ToJSON(world, NULL, 0);
    if (!json) return -1;
    int n = split_json(json, folder, cell_size, axis);
    cJSON_Delete(json);
    if (n > 0 && remove)
        for (Entity r = Scene_FirstRoot(world), next; r; r = next) {
            next = Scene_NextSibling(world, r);
            if (!root_is_scene_wide(world, r)) Scene_DestroyTree(world, r);
        }
    return n;
}

// ---------- Navigation per cell ----------

int WorldCells_BakeNav(World *world, PhysicsWorld *physics, bool overwrite) {
    if (!world || !physics) return -1;
    NavigationBakeSettings b = NavBakeSettings_Default();
    ComponentId nid = World_FindComponent(world, "NavSurface");
    float y0 = -50, y1 = 150;
    for (Query q = nid == COMPONENT_NONE ? (Query){ 0 } : World_Query(world, &nid, 1); nid != COMPONENT_NONE && Query_Next(&q);) {
        const CNavSurface *ns = q.data[0];
        b.cell = ns->cell; b.agent_radius = ns->agent_radius; b.agent_height = ns->agent_height;
        b.step_height = ns->step_height; b.max_slope = ns->max_slope * 0.01745329252f; b.mask = ns->mask;
        y0 = ns->center.y - ns->size.y * 0.5f;
        y1 = ns->center.y + ns->size.y * 0.5f;
        break;
    }
    Scene_UpdateTransforms(world);
    Physics_Sync(physics);
    int baked = 0;
    for (int i = 0; i < n_layers; i++) {
        Layer *l = layers[i];
        if (l->s.axis != WORLDCELLS_XZ) continue;
        for (int k = 0; k < l->n; k++) {
            Cell *c = l->cells[k];
            if (c->state != CELL_LOADED && c->state != CELL_BASELINE) continue;
            char file[640];
            cell_path(l, c->x, c->z, file, sizeof file);
            snprintf(file + strlen(file) - 6, sizeof file - strlen(file) + 6, ".navmesh");
            if (!overwrite && VirtualFiles_Exists(file)) continue;
            b.min = (Vector3){ c->x * l->s.cell_size, y0, c->z * l->s.cell_size };
            b.max = (Vector3){ (c->x + 1) * l->s.cell_size, y1, (c->z + 1) * l->s.cell_size };
            NavigationMesh *m = NavigationMesh_Bake(physics, &b);
            if (!m) continue;                                   // nothing to walk on in this cell
            if (NavigationMesh_Save(m, file)) baked++;
            if (c->nav) NavTiles_Remove(c->nav);
            c->nav = NavTiles_Add(m) ? m : NULL;
        }
    }
    return baked;
}
