// VoxelWorld: a voxel world as a scene component (voxelworld.h)
#include "engine/voxelworld.h"
#include "engine/chunkmap.h"
#include "engine/log.h"
#include "engine/render.h"
#include "engine/scene.h"
#include "engine/savefile.h"
#include "engine/physics.h"
#include "engine/character.h"
#include <math.h>
#include <stdio.h>
#include <raymath.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

static const char *const generator_names[VOXELGEN_COUNT] = { "Flat", "Noise", "Sphere", "Custom" };

static const FieldInfo fields[] = {
    REFLECT_FIELD(CVoxelWorld, generator, FIELD_ENUM, .enum_names = generator_names, .enum_count = VOXELGEN_COUNT,
                  .tooltip = "How the ground is made. Custom: a generator your game registered"),
    REFLECT_FIELD(CVoxelWorld, custom, FIELD_STRING, .visible_if = "generator==Custom", .tooltip = "The registered generator's name"),
    REFLECT_FIELD(CVoxelWorld, seed, FIELD_I32, .visible_if = "generator!=Flat", .tooltip = "A different seed makes different hills"),
    REFLECT_FIELD(CVoxelWorld, ground_height, FIELD_F32, .min = 0, .max = 100000, .step = 0.5f, .visible_if = "generator!=Custom",
                  .tooltip = "Metres. For a Sphere: the radius"),
    REFLECT_FIELD(CVoxelWorld, amplitude, FIELD_F32, .min = 0, .max = 1000, .step = 0.5f, .visible_if = "generator!=Flat",
                  .tooltip = "How high the hills rise and how deep the valleys go, metres"),
    REFLECT_FIELD(CVoxelWorld, wavelength, FIELD_F32, .min = 2, .max = 10000, .step = 1, .visible_if = "generator!=Flat",
                  .tooltip = "Metres from one hill to the next"),
    REFLECT_FIELD(CVoxelWorld, octaves, FIELD_I32, .min = 1, .max = 6, .visible_if = "generator!=Flat",
                  .tooltip = "Layers of finer detail on the hills"),
    REFLECT_FIELD(CVoxelWorld, water, FIELD_BOOL, .visible_if = "generator!=Custom", .tooltip = "Water fills the low ground up to the sea level"),
    REFLECT_FIELD(CVoxelWorld, sea_level, FIELD_F32, .min = -100000, .max = 100000, .step = 0.5f, .visible_if = "water",
                  .tooltip = "Height of the water. For a Sphere: its distance from the centre"),
    REFLECT_FIELD(CVoxelWorld, view_chunks, FIELD_I32, .min = 1, .max = 40, .tooltip = "How far chunks load, in chunks of 16 m"),
    REFLECT_FIELD(CVoxelWorld, depth_chunks, FIELD_I32, .min = 0, .max = 64, .visible_if = "generator!=Sphere",
                  .tooltip = "How many chunks (16 m) down the world goes"),
    REFLECT_FIELD(CVoxelWorld, height_chunks, FIELD_I32, .min = 0, .max = 64, .visible_if = "generator!=Sphere",
                  .tooltip = "How many chunks (16 m) up"),
    REFLECT_FIELD(CVoxelWorld, lod1, FIELD_I32, .min = 0, .max = 40, .tooltip = "From this many chunks away, ground is drawn simpler (0: never)"),
    REFLECT_FIELD(CVoxelWorld, lod2, FIELD_I32, .min = 0, .max = 40, .tooltip = "From this many chunks away, simpler still (0: never)"),
    REFLECT_FIELD(CVoxelWorld, cave_light, FIELD_BOOL,
                  .tooltip = "Light inside caves: what the sky does not reach is dark, and a cave mouth fades. On a round world the sky is outwards"),
    REFLECT_FIELD(CVoxelWorld, background, FIELD_BOOL, .tooltip = "Build chunks on worker threads, so moving fast does not stall the frame"),
    REFLECT_FIELD(CVoxelWorld, edits, FIELD_ASSET, .tooltip = "A .voxels file that keeps what was dug and built, so it comes back with the scene"),
    REFLECT_FIELD(CVoxelWorld, ground_top, FIELD_COLOR),
    REFLECT_FIELD(CVoxelWorld, ground_side, FIELD_COLOR),
    REFLECT_FIELD(CVoxelWorld, water_color, FIELD_COLOR),
};

static const CVoxelWorld defaults = {
    .generator = VOXELGEN_NOISE, .seed = 1, .ground_height = 8, .amplitude = 10, .wavelength = 60, .octaves = 3,
    .water = true, .sea_level = 5, .view_chunks = 8, .depth_chunks = 3, .height_chunks = 6, .lod1 = 4, .lod2 = 7,
    .cave_light = true, .background = true,
    .ground_top = { 96, 160, 72, 255 }, .ground_side = { 120, 96, 72, 255 }, .water_color = { 52, 110, 214, 150 },
};

const TypeInfo CVoxelWorldType = REFLECT_NAMED_TYPE(CVoxelWorld, "VoxelWorld", fields, &defaults,
                                                    .tooltip = "A world of voxels around the camera: flat, hills, a planet, or your own generator");

// ---------- Generators ----------

// What a generator needs, copied out of the component so worker threads never read the scene
typedef struct {
    CVoxelWorld p;
    DensityFn   custom;
    void       *custom_user;
    bool        script;      // Custom: a Lua function of that name (main thread only)
} Gen;

static ScriptVM *script_vm;
void VoxelWorlds_SetScripts(ScriptVM *vm) { script_vm = vm; }

static float hash3(int x, int y, int z, uint32_t seed) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)z * 2147483647u + seed * 0x9E3779B1u;
    h = (h ^ (h >> 13)) * 1274126177u;
    h ^= h >> 16;
    return (float)(h & 0xFFFFFF) / 16777215.0f * 2.0f - 1.0f;
}

static float noise3(float x, float y, float z, uint32_t seed) {
    int xi = (int)floorf(x), yi = (int)floorf(y), zi = (int)floorf(z);
    float fx = x - xi, fy = y - yi, fz = z - zi;
    fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy); fz = fz * fz * (3 - 2 * fz);
    float c[8];
    for (int k = 0; k < 8; k++) c[k] = hash3(xi + (k & 1), yi + ((k >> 1) & 1), zi + ((k >> 2) & 1), seed);
    float x00 = c[0] + (c[1] - c[0]) * fx, x10 = c[2] + (c[3] - c[2]) * fx;
    float x01 = c[4] + (c[5] - c[4]) * fx, x11 = c[6] + (c[7] - c[6]) * fx;
    float y0 = x00 + (x10 - x00) * fy, y1 = x01 + (x11 - x01) * fy;
    return y0 + (y1 - y0) * fz;
}

static float fractal(float x, float y, float z, int octaves, uint32_t seed) {
    float sum = 0, amp = 1, total = 0;
    for (int i = 0; i < octaves; i++) {
        sum += noise3(x, y, z, seed + (uint32_t)i * 101u) * amp;
        total += amp;
        x *= 2; y *= 2; z *= 2; amp *= 0.5f;
    }
    return sum / total;
}

// Water: a liquid sample's density is its fill, -1 brim full to 0 empty (voxel.h). A sample is
// brim full at 0.3 m below the sea level and the fill falls to 0.7 at the level itself, so the
// surface sits exactly at sea_level and curves with it.
static float water_density(float depth_below_sea, VoxelMaterial *mat) {
    float fill = 0.7f + depth_below_sea;
    if (fill <= 0.0f) { *mat = 0; return VOXEL_AIR; }
    *mat = VOXELWORLD_MAT_WATER;
    return -(fill > 1.0f ? 1.0f : fill);
}

static float generate(float x, float y, float z, void *user, VoxelMaterial *mat) {
    const Gen *g = user;
    const CVoxelWorld *p = &g->p;
    uint32_t seed = (uint32_t)p->seed;
    int oct = p->octaves < 1 ? 1 : p->octaves > 6 ? 6 : p->octaves;
    float wl = p->wavelength < 1 ? 1 : p->wavelength;
    float ground, sea_depth;
    switch (p->generator) {
    case VOXELGEN_CUSTOM:
        if (g->script) {
            double d = -1, m = 0;
            if (!script_vm || !ScriptVM_Call(script_vm, p->custom, "nnn>nn", (double)x, (double)y, (double)z, &d, &m)) { *mat = 0; return VOXEL_AIR; }
            *mat = m < 0 || m >= VOXEL_MAT_MAX ? 0 : (VoxelMaterial)m;
            return (float)d;
        }
        return g->custom ? g->custom(x, y, z, g->custom_user, mat) : (*mat = 0, VOXEL_AIR);
    case VOXELGEN_SPHERE: {
        float r = sqrtf(x * x + y * y + z * z);
        float hills = p->amplitude * fractal(x / wl, y / wl, z / wl, oct, seed);
        ground = p->ground_height + hills - r;
        sea_depth = p->sea_level - r;
        break;
    }
    case VOXELGEN_FLAT:
        ground = p->ground_height - y;
        sea_depth = p->sea_level - y;
        break;
    default:   // Noise
        ground = p->ground_height + p->amplitude * fractal(x / wl, 0.37f, z / wl, oct, seed) - y;
        sea_depth = p->sea_level - y;
        break;
    }
    if (ground > 0.0f) { *mat = VOXELWORLD_MAT_GROUND; return ground; }
    if (p->water) return water_density(sea_depth, mat);
    *mat = 0;
    return VOXEL_AIR;
}

// ---------- Registered generators ----------

#define MAX_CUSTOM 16
static struct { char name[48]; DensityFn fn; void *user; } custom_gens[MAX_CUSTOM];
static int custom_count;

void VoxelWorld_RegisterGenerator(const char *name, DensityFn fn, void *user) {
    if (!name || !fn) return;
    for (int i = 0; i < custom_count; i++)
        if (strcmp(custom_gens[i].name, name) == 0) { custom_gens[i].fn = fn; custom_gens[i].user = user; return; }
    if (custom_count >= MAX_CUSTOM) { Log_Error("VoxelWorld: too many generators"); return; }
    snprintf(custom_gens[custom_count].name, sizeof custom_gens[0].name, "%s", name);
    custom_gens[custom_count].fn = fn;
    custom_gens[custom_count].user = user;
    custom_count++;
}

float VoxelWorld_Density(const CVoxelWorld *world, float x, float y, float z, VoxelMaterial *material) {
    Gen g = { .p = *world };
    if (world->generator == VOXELGEN_CUSTOM) {
        for (int i = 0; i < custom_count; i++)
            if (strcmp(custom_gens[i].name, world->custom) == 0) { g.custom = custom_gens[i].fn; g.custom_user = custom_gens[i].user; }
        g.script = !g.custom && script_vm && world->custom[0];
    }
    return generate(x, y, z, &g, material);
}

// ---------- Kept edits ----------

static char root_dir[512];
void VoxelWorlds_SetRoot(const char *root) { snprintf(root_dir, sizeof root_dir, "%s", root ? root : ""); }

static void edits_path(char *out, size_t size, const char *name) {
    bool absolute = name[0] == '/' || name[0] == '\\' || (name[0] && name[1] == ':');
    if (absolute || !root_dir[0]) snprintf(out, size, "%s", name);
    else snprintf(out, size, "%s/%s", root_dir, name);
}

#define EDITS_MAGIC 0x58564245u   // "EBVX"

static bool save_edits(const ChunkMap *map, const char *path) {
    char folder[640];                                   // the folder may not exist yet
    snprintf(folder, sizeof folder, "%s", path);
    char *slash = strrchr(folder, '/');
    if (!slash) slash = strrchr(folder, '\\');
    if (slash) { *slash = 0; SaveFile_MakeFolder(folder); }
    FILE *f = fopen(path, "wb");
    if (!f) return false;
    uint32_t head[2] = { EDITS_MAGIC, (uint32_t)ChunkMap_EditCount(map) };
    bool ok = fwrite(head, sizeof head, 1, f) == 1;
    VoxelEdit e;
    for (int i = 0, n = ChunkMap_EditCapacity(map); ok && i < n; i++) {
        if (!ChunkMap_EditAt(map, i, &e)) continue;
        int32_t xyz[3] = { e.x, e.y, e.z };
        uint16_t mat = e.material;
        ok = fwrite(xyz, sizeof xyz, 1, f) == 1 && fwrite(&e.density, sizeof e.density, 1, f) == 1 && fwrite(&mat, sizeof mat, 1, f) == 1;
    }
    return fclose(f) == 0 && ok;
}

// The edits of a saved game, for worlds that have not started yet
typedef struct SavedEdits { struct SavedEdits *next; Entity entity; int size; unsigned char bytes[]; } SavedEdits;
static SavedEdits *saved_edits;

#define EDIT_BYTES 18                                    // x, y, z, density, material

static void apply_edits(ChunkMap *map, const unsigned char *bytes, int size) {
    for (; size >= EDIT_BYTES; bytes += EDIT_BYTES, size -= EDIT_BYTES) {
        int32_t xyz[3]; float d; uint16_t mat;
        memcpy(xyz, bytes, 12); memcpy(&d, bytes + 12, 4); memcpy(&mat, bytes + 16, 2);
        ChunkMap_SetVoxel(map, xyz[0], xyz[1], xyz[2], d, mat);
    }
}

static void load_edits(ChunkMap *map, const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return;
    uint32_t head[2];
    if (fread(head, sizeof head, 1, f) == 1 && head[0] == EDITS_MAGIC) {
        for (uint32_t i = 0; i < head[1]; i++) {
            int32_t xyz[3]; float d; uint16_t mat;
            if (fread(xyz, sizeof xyz, 1, f) != 1 || fread(&d, sizeof d, 1, f) != 1 || fread(&mat, sizeof mat, 1, f) != 1) break;
            ChunkMap_SetVoxel(map, xyz[0], xyz[1], xyz[2], d, mat);
        }
    }
    fclose(f);
}

// ---------- Running worlds ----------

typedef struct {
    Entity       entity;
    CVoxelWorld  made_from;       // the component as the map was built from it: any change rebuilds it
    Gen         *gen;
    ChunkMap     map;
    bool         seen;            // drawn this frame
    Matrix       carried_xf;      // where the grid was when things on it were last carried
    bool         carry_valid;
} Running;

#define MAX_WORLDS 8
static Running *running[MAX_WORLDS];
static int      running_count;
static Running *resting[MAX_WORLDS * 8];              // of levels that are parked: not updated, drawn or solid, but what was dug stays dug
static int      resting_count;
static bool     renderer_tried, renderer_ok;

static Vector3 radial_up(Vector3 p) {
    float len = sqrtf(p.x * p.x + p.y * p.y + p.z * p.z);
    return len < 1e-3f ? (Vector3){ 0, 1, 0 } : (Vector3){ p.x / len, p.y / len, p.z / len };
}

static void stop(Running *r) {
    ChunkMap_Free(&r->map);
    free(r->gen);
    free(r);
}

static PhysicsWorld *physics_world;

static void connect_physics(void) {
    if (physics_world) Physics_SetVoxels(physics_world, running_count ? &running[0]->map : NULL, PHYS_LAYER_DEFAULT);
}

void VoxelWorlds_SetPhysics(PhysicsWorld *physics) {
    if (physics_world && physics_world != physics) Physics_SetVoxels(physics_world, NULL, PHYS_LAYER_DEFAULT);
    physics_world = physics;
    connect_physics();
}

static void update_up_function(void) {
    connect_physics();
    bool round = false;
    for (int i = 0; i < running_count; i++) round |= running[i]->made_from.generator == VOXELGEN_SPHERE;
    Voxel_SetUpFn(round ? radial_up : NULL);
}

static Running *start(Entity e, const CVoxelWorld *c) {
    if (running_count >= MAX_WORLDS) { Log_Error("VoxelWorld: at most %d worlds at once", MAX_WORLDS); return NULL; }
    Running *r = calloc(1, sizeof *r);
    Gen *g = calloc(1, sizeof *g);
    if (!r || !g) { free(r); free(g); return NULL; }
    r->entity = e;
    r->made_from = *c;
    g->p = *c;
    if (c->generator == VOXELGEN_CUSTOM) {
        for (int i = 0; i < custom_count; i++)
            if (strcmp(custom_gens[i].name, c->custom) == 0) { g->custom = custom_gens[i].fn; g->custom_user = custom_gens[i].user; }
        g->script = !g->custom && script_vm && c->custom[0];
        if (!g->custom && !g->script) Log_Warning("VoxelWorld: no generator called \"%s\" (VoxelWorld_RegisterGenerator, or a Lua function of that name)", c->custom);
    }
    r->gen = g;
    int view = c->view_chunks < 1 ? 1 : c->view_chunks;
    bool round = c->generator == VOXELGEN_SPHERE;
    // Sphere and Custom worlds load in a ball and have no fixed floor or ceiling
    int min_cy = round || c->generator == VOXELGEN_CUSTOM ? -100000 : -(c->depth_chunks < 0 ? 0 : c->depth_chunks);
    int max_cy = round || c->generator == VOXELGEN_CUSTOM ? 100000 : (c->height_chunks < 0 ? 0 : c->height_chunks) - 1;
    ChunkMap_Init(&r->map, generate, NULL, g, view, 2, min_cy, max_cy);
    if (round || c->generator == VOXELGEN_CUSTOM) ChunkMap_SetBall(&r->map, view);
    ChunkMap_SetLod(&r->map, c->lod1, c->lod2, 0);
    if (c->cave_light) ChunkMap_SetCaveLight(&r->map, true);
    if (!IsWindowReady()) ChunkMap_SetMeshing(&r->map, false);
    else if (c->background && !g->script) ChunkMap_SetBackground(&r->map, true);
    if (c->edits[0]) { char path[640]; edits_path(path, sizeof path, c->edits); load_edits(&r->map, path); }
    for (SavedEdits **s = &saved_edits; *s; s = &(*s)->next) {
        SavedEdits *found = *s;
        if (found->entity != e) continue;
        apply_edits(&r->map, found->bytes, found->size);
        *s = found->next;
        free(found);
        break;
    }
    running[running_count++] = r;
    update_up_function();
    return r;
}

static void remove_at(int i) {
    stop(running[i]);
    running[i] = running[--running_count];
    update_up_function();
}

// The one that rested with its parked level, running again. NULL if there is none
static Running *wake(Entity e) {
    for (int i = 0; i < resting_count; i++) {
        Running *r = resting[i];
        if (r->entity != e || running_count >= MAX_WORLDS) continue;
        resting[i] = resting[--resting_count];
        running[running_count++] = r;
        update_up_function();
        return r;
    }
    return NULL;
}

static bool rest(const World *world, int i) {
    if (!World_IsParked(world, running[i]->entity) || resting_count == (int)(sizeof resting / sizeof *resting)) return false;
    resting[resting_count++] = running[i];
    running[i] = running[--running_count];
    resting[resting_count - 1]->carry_valid = false;
    update_up_function();
    return true;
}

static Camera3D camera_from_view(void) {
    Matrix v = Render_View(), proj = Render_Projection();
    Matrix inv = MatrixInvert(v);
    Camera3D cam = { 0 };
    cam.position = (Vector3){ inv.m12, inv.m13, inv.m14 };
    Vector3 fwd = { -v.m2, -v.m6, -v.m10 };                 // the view looks down -z
    cam.target = Vector3Add(cam.position, fwd);
    cam.up = (Vector3){ 0, 1, 0 };
    float f = proj.m5 != 0 ? proj.m5 : 1.0f;
    cam.fovy = 2.0f * atanf(1.0f / f) * RAD2DEG;
    cam.projection = CAMERA_PERSPECTIVE;
    return cam;
}

static Matrix grid_matrix(const World *world, Entity e) {
    ComponentId id = World_FindComponent(world, "WorldTransform");
    const CWorldTransform *w = id == COMPONENT_NONE ? NULL : World_GetRaw((World *)world, e, id);
    return w ? w->matrix : MatrixIdentity();
}

void VoxelWorlds_Update(const World *world, Vector3 eye) {
    ComponentId id = World_FindComponent(world, "VoxelWorld");
    if (id == COMPONENT_NONE) { VoxelWorlds_FreeAll(); return; }
    for (int i = 0; i < running_count; i++) running[i]->seen = false;
    for (Query q = World_Query((World *)world, &id, 1); Query_Next(&q);) {
        const CVoxelWorld *c = q.data[0];
        Running *r = wake(q.entity);
        for (int i = 0; i < running_count; i++) if (running[i]->entity == q.entity) r = running[i];
        if (r && memcmp(r->made_from.edits, c->edits, sizeof c->edits) != 0) {      // only the edits file named: nothing to rebuild
            CVoxelWorld same = *c;
            memcpy(same.edits, r->made_from.edits, sizeof same.edits);
            if (memcmp(&r->made_from, &same, sizeof same) == 0) memcpy(r->made_from.edits, c->edits, sizeof c->edits);
        }
        if (r && memcmp(&r->made_from, c, sizeof *c) != 0) {              // edited: start over
            VoxelEdit *carry = NULL;
            int carried = 0;
            if (!c->edits[0] || strcmp(c->edits, r->made_from.edits) == 0) {       // the edits stay, unless another file is named
                int cap = ChunkMap_EditCapacity(&r->map);
                carry = malloc((size_t)(cap > 0 ? cap : 1) * sizeof *carry);
                for (int k = 0; carry && k < cap; k++) if (ChunkMap_EditAt(&r->map, k, &carry[carried])) carried++;
            }
            for (int i = 0; i < running_count; i++) if (running[i] == r) { remove_at(i); break; }
            r = start(q.entity, c);
            for (int k = 0; r && k < carried; k++) ChunkMap_SetVoxel(&r->map, carry[k].x, carry[k].y, carry[k].z, carry[k].density, carry[k].material);
            free(carry);
        }
        if (!r) r = start(q.entity, c);
        if (r) r->seen = true;
    }
    for (int i = 0; i < running_count; ) { if (running[i]->seen) i++; else if (!rest(world, i)) remove_at(i); }
    for (int i = 0; i < resting_count; ) {                             // their level was forgotten
        if (World_IsParked(world, resting[i]->entity)) { i++; continue; }
        stop(resting[i]);
        resting[i] = resting[--resting_count];
    }
    for (int i = 0; i < running_count; i++) {
        Running *r = running[i];
        ChunkMap_SetTransform(&r->map, grid_matrix(world, r->entity));
        Vector3 local = ChunkMap_ToGrid(&r->map, eye);                 // chunks load around the camera as the grid sees it
        ChunkMap_Update(&r->map, local.x, local.y, local.z);
    }
}

static bool is_identity(Matrix m) {
    const float *a = (const float *)&m, *b = (const float *)&(Matrix){ 1,0,0,0, 0,1,0,0, 0,0,1,0, 0,0,0,1 };
    for (int i = 0; i < 16; i++) if (fabsf(a[i] - b[i]) > 1e-6f) return false;
    return true;
}

// The voxel ground under (or next to) a body's lowest point, in the direction gravity pulls
static bool stands_on_grid(const PhysicsWorld *physics, Vector3 low, Vector3 down) {
    return Physics_VoxelSupport(physics, low, down, 0.15f);
}

static void carry_along(World *world, PhysicsWorld *physics, Matrix delta) {
    Vector3 g = Physics_Gravity(physics);
    if (Vector3Length(g) < 1e-4f) return;
    Vector3 down = Vector3Normalize(g);
    Quaternion turn = QuaternionNormalize(QuaternionFromMatrix(delta));
    PhysicsIds ph = Physics_Register(world);
    ComponentId tid = World_FindComponent(world, "Transform"), cid = World_FindComponent(world, "CharacterController");
    // Rigid bodies: those whose lowest point rests on the grid (looked for where the grid has moved to)
    for (Query q = World_Query(world, &ph.rigid_body, 1); Query_Next(&q);) {
        CRigidBody *rb = q.data[0];
        const CCollider *cc = World_GetRaw(world, q.entity, ph.collider);
        CTransform *t = World_GetRaw(world, q.entity, tid);
        if (!cc || !t || rb->mass <= 0) continue;
        Matrix wm = Scene_WorldMatrix(world, q.entity);
        PhysicsShape sh = Physics_ColliderShape(cc, wm);
        BoundingBox bb = PhysicsShape_Bounds(&sh);
        Vector3 centre = Vector3Scale(Vector3Add(bb.min, bb.max), 0.5f), half = Vector3Scale(Vector3Subtract(bb.max, bb.min), 0.5f);
        float reach = fabsf(down.x) * half.x + fabsf(down.y) * half.y + fabsf(down.z) * half.z;
        Vector3 low = Vector3Add(Vector3Transform(centre, delta), Vector3Scale(down, reach));
        if (!stands_on_grid(physics, low, down)) continue;
        Scene_SetWorldPosition(world, q.entity, Vector3Transform(Scene_WorldPosition(world, q.entity), delta));
        t->rotation = QuaternionNormalize(QuaternionMultiply(turn, t->rotation));
        rb->velocity = Vector3RotateByQuaternion(rb->velocity, turn);
        rb->angular_velocity = Vector3RotateByQuaternion(rb->angular_velocity, turn);
        Physics_WakeBody(physics, q.entity);
    }
    // Characters that are standing on it
    for (Query q = World_Query(world, &cid, 1); cid != COMPONENT_NONE && Query_Next(&q);) {
        CCharacter *c = q.data[0];
        CTransform *t = World_GetRaw(world, q.entity, tid);
        if (!c->grounded || !t) continue;
        Vector3 feet = Vector3Transform(Scene_WorldPosition(world, q.entity), delta);
        if (!stands_on_grid(physics, feet, down)) continue;
        Scene_SetWorldPosition(world, q.entity, feet);
        t->rotation = QuaternionNormalize(QuaternionMultiply(turn, t->rotation));
    }
}

void VoxelWorlds_Carry(World *world, PhysicsWorld *physics) {
    for (int i = 0; i < running_count; i++) {
        Running *r = running[i];
        if (!World_IsAlive(world, r->entity)) continue;
        Matrix now = grid_matrix(world, r->entity);
        Matrix delta = r->carry_valid ? MatrixMultiply(MatrixInvert(r->carried_xf), now) : MatrixIdentity();
        r->carried_xf = now;
        r->carry_valid = true;
        ChunkMap_SetTransform(&r->map, now);                // the ground is where the entity is now, before the step
        if (physics && Physics_Voxels(physics) == &r->map && !is_identity(delta)) carry_along(world, physics, delta);
    }
}

void VoxelWorlds_DrawSolids(const World *world) {
    Camera3D cam = camera_from_view();
    VoxelWorlds_Update(world, cam.position);
    if (!running_count) return;
    if (!renderer_tried) { renderer_tried = true; renderer_ok = Voxel_InitRenderer(); }
    for (int i = 0; i < running_count; i++) {
        Running *r = running[i];
        const CVoxelWorld *c = &r->made_from;
        Voxel_SetMaterial(VOXELWORLD_MAT_GROUND, c->ground_side, c->ground_top);
        Voxel_SetMaterial(VOXELWORLD_MAT_WATER, c->water_color, c->water_color);
        Voxel_SetLiquid(VOXELWORLD_MAT_WATER, true);
        ChunkMap_Draw(&r->map, cam);
    }
    (void)renderer_ok;
}

void VoxelWorlds_DrawLiquids(const World *world) {
    (void)world;
    if (!running_count) return;
    Camera3D cam = camera_from_view();
    for (int i = 0; i < running_count; i++) ChunkMap_DrawLiquids(&running[i]->map, cam);
}

void VoxelWorlds_Draw(const World *world) {
    VoxelWorlds_DrawSolids(world);
    VoxelWorlds_DrawLiquids(world);
}

unsigned char *VoxelWorld_EditBytes(Entity entity, int *size) {
    *size = 0;
    const ChunkMap *map = NULL;
    for (int i = 0; i < running_count; i++) if (running[i]->entity == entity) map = &running[i]->map;
    for (int i = 0; i < resting_count; i++) if (resting[i]->entity == entity) map = &resting[i]->map;
    int count = map ? ChunkMap_EditCount(map) : 0;
    unsigned char *bytes = count > 0 ? malloc((size_t)count * EDIT_BYTES) : NULL;
    VoxelEdit e;
    for (int i = 0, n = bytes ? ChunkMap_EditCapacity(map) : 0; i < n && *size < count * EDIT_BYTES; i++) {
        if (!ChunkMap_EditAt(map, i, &e)) continue;
        int32_t xyz[3] = { e.x, e.y, e.z };
        uint16_t mat = e.material;
        unsigned char *at = bytes + *size;
        memcpy(at, xyz, 12); memcpy(at + 12, &e.density, 4); memcpy(at + 16, &mat, 2);
        *size += EDIT_BYTES;
    }
    return bytes;
}

void VoxelWorld_KeepEdits(Entity entity, const void *bytes, int size) {
    SavedEdits *s = malloc(sizeof *s + (size_t)size);
    if (!s) return;
    s->entity = entity;
    s->size = size;
    memcpy(s->bytes, bytes, (size_t)size);
    s->next = saved_edits;
    saved_edits = s;
}

void VoxelWorlds_ForgetEdits(void) {
    while (saved_edits) { SavedEdits *s = saved_edits; saved_edits = s->next; free(s); }
}

void VoxelWorlds_FreeAll(void) {
    VoxelWorlds_ForgetEdits();
    while (running_count) remove_at(running_count - 1);
    while (resting_count) stop(resting[--resting_count]);
}

ChunkMap *VoxelWorld_Map(Entity entity) {
    for (int i = 0; i < running_count; i++) if (running[i]->entity == entity) return &running[i]->map;
    return NULL;
}

// ---------- Script functions ----------

static ChunkMap *map_of(const World *world, Entity entity) {
    (void)world;
    return VoxelWorld_Map(entity);
}

float VoxelWorld_GetDensity(const World *world, Entity entity, float x, float y, float z) {
    ChunkMap *m = map_of(world, entity);
    if (m) {                                               // blended between the 8 voxels around the point
        Vector3 g = ChunkMap_ToGrid(m, (Vector3){ x, y, z });
        int x0 = (int)floorf(g.x), y0 = (int)floorf(g.y), z0 = (int)floorf(g.z);
        float fx = g.x - x0, fy = g.y - y0, fz = g.z - z0, sum = 0.0f;
        for (int k = 0; k < 8; k++) {
            float d; VoxelMaterial mat;
            ChunkMap_GetVoxel(m, x0 + (k & 1), y0 + ((k >> 1) & 1), z0 + ((k >> 2) & 1), &d, &mat);
            float w = ((k & 1) ? fx : 1 - fx) * ((k & 2) ? fy : 1 - fy) * ((k & 4) ? fz : 1 - fz);
            sum += d * w;
        }
        return sum;
    }
    ComponentId id = World_FindComponent(world, "VoxelWorld");
    const CVoxelWorld *c = id == COMPONENT_NONE ? NULL : World_GetRaw((World *)world, entity, id);
    VoxelMaterial mat;
    return c ? VoxelWorld_Density(c, x, y, z, &mat) : VOXEL_AIR;
}

int VoxelWorld_GetMaterial(const World *world, Entity entity, float x, float y, float z) {
    ChunkMap *m = map_of(world, entity);
    if (m) {
        Vector3 g = ChunkMap_ToGrid(m, (Vector3){ x, y, z });
        float d; VoxelMaterial mat = 0;
        ChunkMap_GetVoxel(m, (int)floorf(g.x + 0.5f), (int)floorf(g.y + 0.5f), (int)floorf(g.z + 0.5f), &d, &mat);
        return mat;
    }
    ComponentId id = World_FindComponent(world, "VoxelWorld");
    const CVoxelWorld *c = id == COMPONENT_NONE ? NULL : World_GetRaw((World *)world, entity, id);
    VoxelMaterial mat = 0;
    if (c) VoxelWorld_Density(c, x, y, z, &mat);
    return mat;
}

bool VoxelWorld_IsSolid(const World *world, Entity entity, float x, float y, float z) {
    return VoxelWorld_GetDensity(world, entity, x, y, z) > 0.0f;
}

bool VoxelWorld_SetVoxel(const World *world, Entity entity, int x, int y, int z, float density, int material) {
    ChunkMap *m = map_of(world, entity);
    if (!m || material < 0 || material >= VOXEL_MAT_MAX) return false;
    return ChunkMap_SetVoxel(m, x, y, z, density, (VoxelMaterial)material);
}

int VoxelWorld_Dig(const World *world, Entity entity, float x, float y, float z, float radius) {
    ChunkMap *m = map_of(world, entity);
    if (!m || radius <= 0.0f) return 0;
    Vector3 g = ChunkMap_ToGrid(m, (Vector3){ x, y, z });
    x = g.x; y = g.y; z = g.z;
    int n = 0, r = (int)ceilf(radius) + 1;
    int cx = (int)floorf(x + 0.5f), cy = (int)floorf(y + 0.5f), cz = (int)floorf(z + 0.5f);
    for (int k = cz - r; k <= cz + r; k++) for (int j = cy - r; j <= cy + r; j++) for (int i = cx - r; i <= cx + r; i++) {
        float dx = i - x, dy = j - y, dz = k - z;
        float dist = sqrtf(dx * dx + dy * dy + dz * dz);
        if (dist > radius) continue;
        float d; VoxelMaterial mat;
        ChunkMap_GetVoxel(m, i, j, k, &d, &mat);
        if (d <= 0.0f) continue;
        float left = radius - dist;                        // a smooth bowl: deepest in the middle
        float nd = d - left * 2.0f;
        if (nd > 0.0f) { if (nd < d && ChunkMap_SetVoxel(m, i, j, k, nd, mat)) n++; }
        else if (ChunkMap_SetVoxel(m, i, j, k, VOXEL_AIR, 0)) n++;
    }
    return n;
}

int VoxelWorld_Build(const World *world, Entity entity, float x, float y, float z, float radius, int material) {
    ChunkMap *m = map_of(world, entity);
    if (!m || radius <= 0.0f || material <= 0 || material >= VOXEL_MAT_MAX) return 0;
    Vector3 g = ChunkMap_ToGrid(m, (Vector3){ x, y, z });
    x = g.x; y = g.y; z = g.z;
    int n = 0, r = (int)ceilf(radius) + 1;
    int cx = (int)floorf(x + 0.5f), cy = (int)floorf(y + 0.5f), cz = (int)floorf(z + 0.5f);
    for (int k = cz - r; k <= cz + r; k++) for (int j = cy - r; j <= cy + r; j++) for (int i = cx - r; i <= cx + r; i++) {
        float dx = i - x, dy = j - y, dz = k - z;
        float dist = sqrtf(dx * dx + dy * dy + dz * dz);
        if (dist > radius) continue;
        float d; VoxelMaterial mat;
        ChunkMap_GetVoxel(m, i, j, k, &d, &mat);
        float nd = (radius - dist) * 2.0f + 0.1f;
        if (nd > VOXEL_SOLID) nd = VOXEL_SOLID;
        if (nd <= d) continue;
        if (ChunkMap_SetVoxel(m, i, j, k, nd, (VoxelMaterial)material)) n++;
    }
    return n;
}

bool VoxelWorld_Raycast(const World *world, Entity entity, Vector3 origin, Vector3 direction, float max_distance, Vector3 *hit) {
    float len = sqrtf(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
    if (len < 1e-6f || max_distance <= 0.0f || !map_of(world, entity)) return false;
    Vector3 d = { direction.x / len, direction.y / len, direction.z / len };
    const float step = 0.25f;
    float prev = 0.0f;
    for (float t = 0.0f; t <= max_distance; t += step) {
        if (VoxelWorld_GetDensity(world, entity, origin.x + d.x * t, origin.y + d.y * t, origin.z + d.z * t) > 0.0f) {
            float lo = prev, hi = t;                         // refine the crossing by halving
            for (int i = 0; i < 8; i++) {
                float mid = 0.5f * (lo + hi);
                if (VoxelWorld_GetDensity(world, entity, origin.x + d.x * mid, origin.y + d.y * mid, origin.z + d.z * mid) > 0.0f) hi = mid; else lo = mid;
            }
            if (hit) *hit = (Vector3){ origin.x + d.x * hi, origin.y + d.y * hi, origin.z + d.z * hi };
            return true;
        }
        prev = t;
    }
    return false;
}

bool VoxelWorld_SaveEdits(const World *world, Entity entity) {
    ChunkMap *m = map_of(world, entity);
    ComponentId id = World_FindComponent(world, "VoxelWorld");
    const CVoxelWorld *c = id == COMPONENT_NONE ? NULL : World_GetRaw((World *)world, entity, id);
    if (!m || !c || !c->edits[0]) return false;
    char path[640];
    edits_path(path, sizeof path, c->edits);
    return save_edits(m, path);
}
