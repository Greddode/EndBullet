// A generated large world, to see what a frame costs as the number of entities grows: models,
// colliders, animations, scripts with AI, navigation agents, particles, lights and a streamed
// terrain, with the camera flying across it. Not run by ctest; run it on a Release build.
//
//   ./bench_stress [--stress 10000,50000,200000] [--frames 300] [--report out.json]
//                  [--load 1000,5000,10000,20000] [--window] [--dir folder] [--threads n]
//                  [--draw-distance metres] [--cards metres] [--lod] [--no-batching]
//                  [--scene city|battle|town] [--max-ms limit]
//
// --scene city: 5,000 props, 200 walkers and a sortable 10,000-row table. --scene battle: 1,000 animated soldiers
// in 40 squads crossing a map with 300 obstacles. Each runs headless on its own, and with --max-ms the program
// fails (exit 2) if a frame's average work is over the limit: CI runs both as a speed check.
//
// By default no window is opened: every system runs and the models are culled, nothing is drawn.
// --window draws the world too (one --stress count per run; needs a display). No sound is made:
// the world has no audio sources. The frame's zones are the profiler's (profiler.h).
#include "engine/app.h"
#include "engine/character.h"
#include "engine/game_runtime.h"
#include "engine/gui.h"
#include "engine/jobs.h"
#include "engine/lighting.h"
#include "engine/log.h"
#include "engine/material.h"
#include "engine/navmesh.h"
#include "engine/particles.h"
#include "engine/physics.h"
#include "engine/profiler.h"
#include "engine/render.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include "engine/scatter.h"
#include "engine/terrain.h"
#include <raylib.h>
#include "rlcompat.h"
#include <raymath.h>
#include <cJSON.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define AREA       2048.0f          // metres: the square the entities stand in
#define GROUP_SIDE 16               // entities are parented to a group for every 16 x 16 of them
#define WARMUP     30               // frames run before the numbers are kept
#define DT         (1.0f / 60.0f)
#define MAX_SIZES  8

static int   counts[MAX_SIZES] = { 10000, 50000, 200000 }, count_n = 3;
static int   load_counts[MAX_SIZES] = { 1000, 5000, 10000, 20000 }, load_n = 4;
static int   frames = 300;
static const char *scene;           // --scene: city or battle
static double max_ms, last_avg;               // --max-ms: fail when the average work of a frame is over it
static int agents_override = -1;
static int crowd_n;                // --crowd: animated soldiers placed where the camera looks at mid-flight
static float cam_height = 30;       // --camera-height: metres above the ground
static int posts_n;                 // --posts: tall posts along the camera's way at mid-flight, for looking at shadows
static int cascades_n = 1;          // --cascades: the sun's shadow maps
static float shadow_dist = 60;      // --shadow-distance
static float draw_distance;        // --draw-distance: the default for every model (0: no limit)
static float card_distance;        // --cards: from here on models are flat pictures (0: never)
static bool  lods;                 // --lod: the bigger models get simpler ones far away
static int   threads;              // job workers (0: one per core but one, as a game has)
static bool  window_mode;
static char  dir[512] = "bench_stress_tmp";
static const char *report_path;

typedef struct { int models, static_boxes, static_meshes, animated, scripts, agents, bodies, emitters, lights; } Mix;

typedef struct {
    World     *world;
    Project    project;
    GameHost   host;
    Terrain   *terrain;
    NavigationMesh *nav;
    Entity     camera;
    Entity    *agents;
    Mix        mix;
    int        frame;
    Vector3    eye;
    double     setup_ms, first_frame_ms;
} Stress;

// ---------- Timing and results ----------

static float *samples;              // [frames][PROFILE_MAX_ZONES + 1]: each zone's ms, then the frame's work
static int    sample_n;
static double drawn_sum;             // models drawn over the kept frames
static int    last_drawn;
#define STRIDE (PROFILE_MAX_ZONES + 2)

static void keep_last_frame(void) {
    if (sample_n >= frames) return;
    float *s = samples + (size_t)sample_n++ * STRIDE;
    for (int z = 0; z < PROFILE_MAX_ZONES; z++) s[z] = z < Profiler_ZoneCount() ? Profiler_ZoneMs(z, 0) : 0;
    s[PROFILE_MAX_ZONES] = Profiler_WorkMs(0);
    s[PROFILE_MAX_ZONES + 1] = Profiler_FrameMs(0);
    drawn_sum += last_drawn;
}

static int by_value(const void *a, const void *b) {
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

typedef struct { double avg, p95, max; } Summary;

static Summary summarise(int column) {
    Summary out = { 0 };
    if (!sample_n) return out;
    float *v = malloc(sizeof *v * (size_t)sample_n);
    if (!v) return out;
    for (int i = 0; i < sample_n; i++) { v[i] = samples[(size_t)i * STRIDE + column]; out.avg += v[i]; }
    qsort(v, (size_t)sample_n, sizeof *v, by_value);
    out.avg /= sample_n;
    out.p95 = v[(sample_n - 1) * 95 / 100];
    out.max = v[sample_n - 1];
    free(v);
    return out;
}

static cJSON *summary_json(Summary s) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "avg_ms", s.avg);
    cJSON_AddNumberToObject(o, "p95_ms", s.p95);
    cJSON_AddNumberToObject(o, "max_ms", s.max);
    return o;
}

// ---------- The project's files ----------

static void write_text(const char *name, const char *text) {
    char path[700];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (!SaveFileText(path, (char *)text)) Log_Error("Could not write %s", path);
}

// A ball of rings x sides, as an OBJ
static void write_ball(const char *name, int rings, int sides) {
    size_t size = (size_t)(rings + 1) * (size_t)sides * 100 + 1000, at = 0;
    char *text = malloc(size);
    if (!text) return;
    for (int r = 0; r <= rings; r++)
        for (int s = 0; s < sides; s++) {
            float a = PI * (float)r / (float)rings, b = 2 * PI * (float)s / (float)sides;
            at += (size_t)snprintf(text + at, size - at, "v %.4f %.4f %.4f\n", 0.5f * sinf(a) * cosf(b), 0.5f - 0.5f * cosf(a), 0.5f * sinf(a) * sinf(b));
        }
    for (int r = 0; r < rings; r++)
        for (int s = 0; s < sides; s++) {
            int i = r * sides + s + 1, j = r * sides + (s + 1) % sides + 1;
            at += (size_t)snprintf(text + at, size - at, "f %d %d %d\nf %d %d %d\n", i, i + sides, j, j, i + sides, j + sides);
        }
    write_text(name, text);
    free(text);
}

// A skinned column of 8 joints that sways: what a character's pose costs
#define JOINTS 8
#define RINGS  40
#define SIDES  12
static void write_animated(void) {
    enum { VERTS = (RINGS + 1) * SIDES, INDICES = RINGS * SIDES * 6 };
    static float    position[VERTS][3], normal[VERTS][3], weight[VERTS][4], bind[JOINTS][16], times[3], turn[3][4];
    static uint8_t  joint[VERTS][4];
    static uint16_t index[INDICES];
    for (int r = 0; r <= RINGS; r++)
        for (int s = 0; s < SIDES; s++) {
            int v = r * SIDES + s;
            float a = 2 * PI * (float)s / SIDES, y = 2.0f * (float)r / RINGS;
            float at = (float)r / RINGS * (JOINTS - 1);
            int low = (int)at < JOINTS - 1 ? (int)at : JOINTS - 2;
            position[v][0] = 0.2f * cosf(a); position[v][1] = y; position[v][2] = 0.2f * sinf(a);
            normal[v][0] = cosf(a); normal[v][1] = 0; normal[v][2] = sinf(a);
            joint[v][0] = (uint8_t)low; joint[v][1] = (uint8_t)(low + 1);
            weight[v][0] = 1 - (at - (float)low); weight[v][1] = at - (float)low;
        }
    int k = 0;
    for (int r = 0; r < RINGS; r++)
        for (int s = 0; s < SIDES; s++) {
            int i = r * SIDES + s, j = r * SIDES + (s + 1) % SIDES;
            int six[6] = { i, i + SIDES, j, j, i + SIDES, j + SIDES };
            for (int n = 0; n < 6; n++) index[k++] = (uint16_t)six[n];
        }
    for (int j = 0; j < JOINTS; j++) {
        memset(bind[j], 0, sizeof bind[j]);
        bind[j][0] = bind[j][5] = bind[j][10] = bind[j][15] = 1;
        bind[j][13] = -2.0f * (float)j / (JOINTS - 1);
    }
    for (int i = 0; i < 3; i++) {
        float half = (i == 1 ? 0.12f : -0.12f) * 0.5f;
        times[i] = (float)i * 0.5f;
        turn[i][0] = 0; turn[i][1] = 0; turn[i][2] = sinf(half); turn[i][3] = cosf(half);
    }
    const struct { const void *data; size_t size; } parts[] = {
        { position, sizeof position }, { normal, sizeof normal }, { joint, sizeof joint }, { weight, sizeof weight },
        { index, sizeof index }, { bind, sizeof bind }, { times, sizeof times }, { turn, sizeof turn },
    };
    unsigned char *bin = malloc(sizeof position + sizeof normal + sizeof joint + sizeof weight + sizeof index +
                                sizeof bind + sizeof times + sizeof turn + 64);
    if (!bin) return;
    size_t at = 0, offset[8];
    for (int i = 0; i < 8; i++) {
        offset[i] = at;
        memcpy(bin + at, parts[i].data, parts[i].size);
        at += (parts[i].size + 3) & ~(size_t)3;
    }
    char path[700];
    snprintf(path, sizeof path, "%s/anim.bin", dir);
    SaveFileData(path, bin, (int)at);
    free(bin);

    static char g[16384];
    int n = snprintf(g, sizeof g,
        "{\"asset\":{\"version\":\"2.0\"},\"scene\":0,\"scenes\":[{\"nodes\":[0,1]}],\"nodes\":[{\"mesh\":0,\"skin\":0}");
    for (int j = 0; j < JOINTS; j++) {
        n += snprintf(g + n, sizeof g - (size_t)n, ",{\"name\":\"j%d\",\"translation\":[0,%f,0]", j, j ? 2.0f / (JOINTS - 1) : 0.0f);
        if (j + 1 < JOINTS) n += snprintf(g + n, sizeof g - (size_t)n, ",\"children\":[%d]", j + 2);
        n += snprintf(g + n, sizeof g - (size_t)n, "}");
    }
    n += snprintf(g + n, sizeof g - (size_t)n,
        "],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0,\"NORMAL\":1,\"JOINTS_0\":2,\"WEIGHTS_0\":3},\"indices\":4}]}],"
        "\"skins\":[{\"joints\":[1,2,3,4,5,6,7,8],\"inverseBindMatrices\":5}],"
        "\"animations\":[{\"name\":\"sway\",\"samplers\":[{\"input\":6,\"output\":7}],\"channels\":[");
    for (int j = 1; j < JOINTS; j++)
        n += snprintf(g + n, sizeof g - (size_t)n, "%s{\"sampler\":0,\"target\":{\"node\":%d,\"path\":\"rotation\"}}", j > 1 ? "," : "", j + 1);
    n += snprintf(g + n, sizeof g - (size_t)n, "]}],\"buffers\":[{\"uri\":\"anim.bin\",\"byteLength\":%zu}],\"bufferViews\":[", at);
    for (int i = 0; i < 8; i++)
        n += snprintf(g + n, sizeof g - (size_t)n, "%s{\"buffer\":0,\"byteOffset\":%zu,\"byteLength\":%zu}", i ? "," : "", offset[i], parts[i].size);
    snprintf(g + n, sizeof g - (size_t)n,
        "],\"accessors\":["
        "{\"bufferView\":0,\"componentType\":5126,\"count\":%d,\"type\":\"VEC3\",\"min\":[-0.2,0,-0.2],\"max\":[0.2,2,0.2]},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":%d,\"type\":\"VEC3\"},"
        "{\"bufferView\":2,\"componentType\":5121,\"count\":%d,\"type\":\"VEC4\"},"
        "{\"bufferView\":3,\"componentType\":5126,\"count\":%d,\"type\":\"VEC4\"},"
        "{\"bufferView\":4,\"componentType\":5123,\"count\":%d,\"type\":\"SCALAR\"},"
        "{\"bufferView\":5,\"componentType\":5126,\"count\":%d,\"type\":\"MAT4\"},"
        "{\"bufferView\":6,\"componentType\":5126,\"count\":3,\"type\":\"SCALAR\",\"min\":[0],\"max\":[1]},"
        "{\"bufferView\":7,\"componentType\":5126,\"count\":3,\"type\":\"VEC4\"}]}",
        VERTS, VERTS, VERTS, VERTS, INDICES, JOINTS);
    write_text("anim.gltf", g);
}

static const char *SCRIPT =
    "AI.define('stress', { start = 'idle', states = { idle = { think = function(b)\n"
    "    local p = world:position(b.entity)\n"
    "    b.cfg.far = p.x * p.x + p.z * p.z > 250000\n"
    "end } } })\n"
    "local S = {}\n"
    "function S.start(self)\n"
    "    self.t, self.home = 0, world:position(self.entity)\n"
    "    if self.entity % 2 == 0 then AI.attach(self.entity, 'stress') end\n"
    "end\n"
    "function S.update(self, dt)\n"
    "    self.t = self.t + dt\n"
    "    world:set_position(self.entity, vector3(self.home.x + math.sin(self.t) * 0.5, self.home.y, self.home.z + math.cos(self.t) * 0.5))\n"
    "end\n"
    "return S\n";

static Entity city_table;
static void city_cell(Entity t, int row, int col, char *out, size_t cap, void *user) {
    (void)t; (void)user;
    if (col == 0) snprintf(out, cap, "Town %d", row);
    else if (col == 1) snprintf(out, cap, "%d", (row * 7919) % 100000);
    else snprintf(out, cap, "%.2f", (double)(row % 1000) / 10.0);
}

static float ground(float x, float z) { return 6.0f * sinf(x * 0.006f) * cosf(z * 0.005f) + 6.0f; }

static void write_terrain(void) {
    Terrain *t = Terrain_CreateWorld((int)AREA / 512, 512, 1.0f);
    char path[700];
    snprintf(path, sizeof path, "%s/world.terrain", dir);
    for (int rz = 0; rz < (int)AREA / 512; rz++)
        for (int rx = 0; rx < (int)AREA / 512; rx++) {
            Terrain_LoadRegion(t, rx, rz);
            Terrain *r = Terrain_Region(t, rx, rz);
            for (int z = 0; z <= 512; z++)
                for (int x = 0; x <= 512; x++) Terrain_SetSample(r, x, z, ground((float)(rx * 512 + x), (float)(rz * 512 + z)));
            Terrain_Save(t, path);
            Terrain_UnloadRegion(t, rx, rz);
        }
    Terrain_Free(t);
}

static void write_project(void) {
    MakeDirectory(dir);
    write_ball("small.obj", 4, 6);
    write_ball("medium.obj", 8, 12);
    write_ball("large.obj", 16, 24);
    if (scene && strcmp(scene, "town") == 0)                              // 300 different kit pieces, 40 to 1,500 triangles, and 8% of them 60,000 to 500,000
        for (int k = 0; k < 300; k++) { char name[32]; snprintf(name, sizeof name, "kit%d.obj", k); if (k % 12 == 0) { int rings = (int)sqrtf((60000.0f + (float)(k / 12) * 18000.0f) / 4.0f); write_ball(name, rings, 2 * rings); }     // the heavy 8%: 60,000 to 500,000 triangles
            else write_ball(name, 3 + k % 15, 6 + k % 20); }
    if (scene && strcmp(scene, "town") == 0) {                            // 200 materials over 50 noisy 512 px pictures, as a pack has
        for (int k = 0; k < 50; k++) {
            Image im = GenImageWhiteNoise(512, 512, 0.5f);
            char p[700];
            snprintf(p, sizeof p, "%s/tex%d.png", dir, k);
            ExportImage(im, p);
            UnloadImage(im);
        }
        for (int k = 0; k < 200; k++) {
            SurfaceMaterial m;
            Material_Defaults(&m);
            m.albedo = (Color){ (unsigned char)(90 + k * 7 % 160), (unsigned char)(90 + k * 13 % 160), (unsigned char)(90 + k * 29 % 160), 255 };
            snprintf(m.albedo_map, sizeof m.albedo_map, "tex%d.png", k % 50);
            char p[700];
            snprintf(p, sizeof p, "%s/kit%d.mat", dir, k);
            Material_Save(&m, p);
        }
    }
    write_animated();
    write_text("stress.lua", SCRIPT);
    write_terrain();
}

// ---------- The world ----------

static void *add(World *w, Entity e, const char *component) { return World_AddRaw(w, e, World_FindComponent(w, component)); }

// n entities in a grid over the area, parented by block so that building the world stays fast
static void fill(World *w, int n, Mix *mix) {
    static const char *models[] = { "small.obj", "medium.obj", "large.obj" };
    int cols = (int)ceilf(sqrtf((float)n));
    float step = AREA / (float)cols;
    int blocks = (cols + GROUP_SIDE - 1) / GROUP_SIDE;
    Entity *group = calloc((size_t)blocks * (size_t)blocks, sizeof *group);
    if (!group) return;
    for (int i = 0; i < n; i++) {
        int x = i % cols, z = i / cols, block = z / GROUP_SIDE * blocks + x / GROUP_SIDE;
        if (!group[block]) group[block] = Scene_Create(w, "group", ENTITY_NULL);
        Entity e = Scene_Create(w, "thing", group[block]);
        float px = ((float)x + 0.5f) * step, pz = ((float)z + 0.5f) * step;
        CTransform *t = World_GetRaw(w, e, World_FindComponent(w, "Transform"));
        t->position = (Vector3){ px, ground(px, pz), pz };
        unsigned role = ((unsigned)i * 2654435761u >> 8) % 1000u;
        CModel *m = add(w, e, "Model");
        if (scene && strcmp(scene, "town") == 0 && role >= 20) snprintf(m->path, sizeof m->path, "kit%d.obj", (int)(((unsigned)i * 40503u >> 4) % 300u));
        else snprintf(m->path, sizeof m->path, "%s", role >= 15 && role < 20 ? "anim.gltf" : models[i % 3]);
        if (scene && strcmp(scene, "town") == 0 && role >= 20) snprintf(m->material, sizeof m->material, "kit%d.mat", (int)(((unsigned)i * 2654435761u >> 12) % 200u));
        m->tint = WHITE;
        mix->models++;
        if (lods && i % 3 && !(role >= 15 && role < 20)) {             // the medium and large balls
            CModelLod *lod = add(w, e, "ModelLod");
            snprintf(lod->mesh1, sizeof lod->mesh1, "small.obj");
            lod->distance1 = 60;
        }
        if (role < 15) {
            CCollider *c = add(w, e, "Collider");
            *c = (CCollider){ .shape = role < 10 ? PHYS_SHAPE_BOX : PHYS_SHAPE_MESH, .half_extents = { 0.5f, 0.5f, 0.5f },
                              .offset = { 0, role < 10 ? 0.5f : 0, 0 }, .layer = 1, .mask = PHYS_LAYER_ALL };
            if (role < 10) mix->static_boxes++; else mix->static_meshes++;
        } else if (role < 20) {
            CAnimator *a = add(w, e, "Animator");
            *a = (CAnimator){ .speed = 1, .loop = true, .playing = true, .time = (float)(i % 100) * 0.01f };
            mix->animated++;
        } else if (role < 25) {
            CScript *s = add(w, e, "Script");
            snprintf(s->path, sizeof s->path, "stress.lua");
            s->enabled = true;
            mix->scripts++;
        }
    }
    free(group);
}

static bool build(Stress *s, int n) {
    World *w = s->world;
    double t0 = GetTime();
    Scene_Register(w);
    Physics_Register(w);
    fill(w, n, &s->mix);

    if (crowd_n > 0) {                                                  // a crowd of animated copies in view at mid-flight
        float along = (float)(WARMUP + frames / 2) / (float)(frames + WARMUP), mid = 150.0f + (AREA - 300.0f) * along;     // where the camera is at the screenshot
        Vector3 fwd = Vector3RotateByQuaternion((Vector3){ 0, 0, -1 }, QuaternionFromEuler(0, -3.0f * PI / 4.0f, 0));
        int cols = (int)ceilf(sqrtf((float)crowd_n));
        for (int i = 0; i < crowd_n; i++) {
            float px = mid + fwd.x * 38 + ((float)(i % cols) - (float)cols / 2) * 1.6f, pz = mid + fwd.z * 38 + ((float)(i / cols) - (float)cols / 2) * 1.6f;
            Entity e = Scene_Create(w, "soldier", ENTITY_NULL);
            CTransform *t = World_GetRaw(w, e, World_FindComponent(w, "Transform"));
            t->position = (Vector3){ px, ground(px, pz), pz };
            t->rotation = QuaternionFromEuler(0, (float)(i % 7), 0);
            CModel *m = add(w, e, "Model");
            snprintf(m->path, sizeof m->path, "anim.gltf");
            m->tint = (Color){ (unsigned char)(120 + (i * 37) % 136), (unsigned char)(120 + (i * 91) % 136), (unsigned char)(120 + (i * 53) % 136), 255 };
            CAnimator *a = add(w, e, "Animator");
            *a = (CAnimator){ .speed = 1, .loop = true, .playing = true, .time = (float)(i % 100) * 0.01f };
            s->mix.animated++;
        }
    }

    if (posts_n > 0) {                                                  // two lines of posts, 6 to 260 m ahead of the camera at the screenshot
        float along = (float)(WARMUP + frames / 2) / (float)(frames + WARMUP), mid = 150.0f + (AREA - 300.0f) * along;
        Vector3 fwd = Vector3RotateByQuaternion((Vector3){ 0, 0, -1 }, QuaternionFromEuler(0, -3.0f * PI / 4.0f, 0));
        Vector3 side = { -fwd.z, 0, fwd.x };
        for (int i = 0; i < posts_n; i++) {
            float ahead = 6.0f + 254.0f * powf((float)i / (float)(posts_n > 1 ? posts_n - 1 : 1), 2.0f), lat = (i % 2 ? 6.0f : -6.0f);
            float px = mid + fwd.x * ahead + side.x * lat, pz = mid + fwd.z * ahead + side.z * lat;
            Entity e = Scene_Create(w, "post", ENTITY_NULL);
            CTransform *t = World_GetRaw(w, e, World_FindComponent(w, "Transform"));
            t->position = (Vector3){ px, ground(px, pz) + 3.0f, pz };
            t->scale = (Vector3){ 0.5f, 3.0f, 0.5f };
            CModel *m = add(w, e, "Model");
            snprintf(m->path, sizeof m->path, "large.obj");
            m->tint = WHITE;
        }
    }
    s->camera = Scene_Create(w, "camera", ENTITY_NULL);
    CCamera *cam = add(w, s->camera, "Camera");
    *cam = (CCamera){ 60.0f, true };

    Entity sun = Scene_Create(w, "sun", ENTITY_NULL);
    CTransform *st = World_GetRaw(w, sun, World_FindComponent(w, "Transform"));
    st->rotation = QuaternionFromEuler(-1.0f, 0.5f, 0);
    CLight *l = add(w, sun, "Light");
    l->type = LIGHT_DIRECTIONAL;
    l->color = WHITE; l->intensity = 1;
    l->shadows = SHADOWS_SOFT; l->shadow_mode = SHADOWS_REALTIME; l->shadow_strength = 0.7f; l->shadow_distance = shadow_dist; l->shadow_cascades = cascades_n;
    for (int i = 0; i < 200; i++) {                                     // along the camera's path
        Entity e = Scene_Create(w, "lamp", ENTITY_NULL);
        float d = 100.0f + (AREA - 200) * (float)i / 200;
        Scene_SetWorldPosition(w, e, (Vector3){ d + (float)(i % 5) * 8, ground(d, d) + 4, d - (float)(i % 3) * 8 });
        CLight *p = add(w, e, "Light");
        p->type = LIGHT_POINT; p->color = (Color){ 255, 200, 140, 255 }; p->intensity = 2; p->range = 12;
        s->mix.lights++;
    }
    for (int i = 0; i < 64; i++) {
        Entity e = Scene_Create(w, "smoke", ENTITY_NULL);
        float d = 150.0f + (AREA - 300) * (float)i / 64;
        Scene_SetWorldPosition(w, e, (Vector3){ d + 10, ground(d, d) + 1, d });
        CParticles *p = add(w, e, "Particles");
        *p = Particles_FogPreset();
        p->shape_size = (Vector3){ 2, 1, 2 }; p->rate = 30; p->max = 200; p->life_min = 3; p->life_max = 5;
        p->size_start = 0.5f; p->size_end = 1.5f;
        s->mix.emitters++;
    }
    int bodies = n / 1000;
    for (int i = 0; i < bodies; i++) {                                  // loose balls, falling and rolling
        Entity e = Scene_Create(w, "ball", ENTITY_NULL);
        float px = 200.0f + (float)(i % 20) * 1.5f, pz = 200.0f + (float)(i / 20) * 1.5f;
        Scene_SetWorldPosition(w, e, (Vector3){ px, ground(px, pz) + 3 + (float)(i % 7), pz });
        CCollider *c = add(w, e, "Collider");
        *c = (CCollider){ .shape = PHYS_SHAPE_SPHERE, .radius = 0.5f, .layer = 1, .mask = PHYS_LAYER_ALL };
        CRigidBody *rb = add(w, e, "RigidBody");
        *rb = (CRigidBody){ .mass = 1, .friction = 0.5f, .restitution = 0.2f, .gravity_scale = 1 };
        s->mix.bodies++;
    }
    int agents = agents_override >= 0 ? agents_override : (n / 500 < 400 ? n / 500 : 400);
    s->agents = calloc((size_t)(agents ? agents : 1), sizeof *s->agents);
    Entity surface = Scene_Create(w, "navigation", ENTITY_NULL);
    CNavSurface *ns = add(w, surface, "NavSurface");
    *ns = (CNavSurface){ .center = { AREA / 2, 10, AREA / 2 }, .size = { 200, 40, 200 }, .cell = 0.5f, .agent_radius = 0.4f,
                         .agent_height = 1.8f, .step_height = 0.4f, .max_slope = 45, .mask = PHYS_LAYER_ALL };
    for (int i = 0; s->agents && i < agents; i++) {
        Entity e = Scene_Create(w, "walker", ENTITY_NULL);
        float px = AREA / 2 - 80 + (float)(i % 20) * 8, pz = AREA / 2 - 80 + (float)(i / 20) * 8;
        Scene_SetWorldPosition(w, e, (Vector3){ px, ground(px, pz), pz });
        CCharacter *c = add(w, e, "CharacterController");
        *c = (CCharacter){ .radius = 0.4f, .height = 1.8f, .step_height = 0.4f, .max_slope = 0.8f, .walk_speed = 3, .run_speed = 5,
                           .jump_speed = 4, .acceleration = 20, .gravity_scale = 1, .face_move = true };
        CNavAgent *a = add(w, e, "NavAgent");
        a->speed = 3; a->stopping_distance = 0.5f; a->turn_speed = 360; a->face_move = true; a->partial = true;
        s->agents[i] = e;
        s->mix.agents++;
    }
    if (scene && strcmp(scene, "battle") == 0) {                       // 1,000 soldiers in 40 squads, and 300 obstacles to cross
        float cx = AREA / 2, cz = AREA / 2;
        uint32_t dice = 99;
        for (int i = 0; i < 300; i++) {
            dice = dice * 1664525u + 1013904223u; float ox = cx - 70 + (float)((dice >> 8) % 1400) / 10.0f;
            dice = dice * 1664525u + 1013904223u; float oz = cz - 90 + (float)((dice >> 8) % 1800) / 10.0f;
            Entity e = Scene_Create(w, "obstacle", ENTITY_NULL);
            Scene_SetWorldPosition(w, e, (Vector3){ ox, ground(ox, oz) + 1, oz });
            CNavObstacle *o = add(w, e, "NavObstacle");
            *o = *(const CNavObstacle *)CNavObstacleType.defaults;
            o->shape = NAV_BLOCK_BOX; o->size = (Vector3){ 3, 2, 3 };
            CModel *m = add(w, e, "Model");
            snprintf(m->path, sizeof m->path, "medium.obj");
            m->tint = WHITE;
        }
        for (int i = 0; i < 1000; i++) {
            int squad = i / 25;
            Entity e = Scene_Create(w, "soldier", ENTITY_NULL);
            float px = cx - 95 + (float)(i % 5) * 0.8f, pz = cz - 95 + (float)squad * 4.7f + (float)((i % 25) / 5) * 0.8f;
            Scene_SetWorldPosition(w, e, (Vector3){ px, ground(px, pz), pz });
            CModel *m = add(w, e, "Model");
            snprintf(m->path, sizeof m->path, "anim.gltf");
            m->tint = WHITE;
            CAnimator *a = add(w, e, "Animator");
            *a = (CAnimator){ .speed = 1, .loop = true, .playing = true, .time = (float)(i % 100) * 0.01f };
            CNavAgent *na = add(w, e, "NavAgent");
            *na = *(const CNavAgent *)CNavAgentType.defaults;
            na->speed = 4; na->group = squad + 1; na->radius = 0.3f; na->stopping_distance = 0.5f;
            na->slot = (Vector2){ (float)(i % 5 - 2) * 0.8f, (float)((i % 25) / 5) * -0.8f };
            s->mix.animated++; s->mix.agents++;
        }
    }
    if (scene && strcmp(scene, "town") == 0) {                         // 2 million scatter copies in 20 files, as an imported town has
        Scatter_SetRoot(dir);
        for (int f = 0; f < 20; f++) {
            char name[64];
            snprintf(name, sizeof name, "town%d", f);
            CScatter *sc = add(w, Scene_Create(w, name, ENTITY_NULL), "Scatter");
            *sc = *(const CScatter *)CScatterType.defaults;
            snprintf(sc->model, sizeof sc->model, "%s", f % 2 ? "medium.obj" : "small.obj");
            snprintf(sc->data, sizeof sc->data, "%s.scatter", name);
            sc->cull_distance = 200;
            ScatterSet *set = Scatter_Get(dir, sc->data);
            unsigned r = 12345u + (unsigned)f;
            for (int k = 0; k < 100000; k++) {
                r = r * 1664525u + 1013904223u; float x = (float)(r >> 8) / 16777216.0f * AREA;
                r = r * 1664525u + 1013904223u; float z = (float)(r >> 8) / 16777216.0f * AREA;
                ScatterSet_Add(set, (ScatterInstance){ x, ground(x, z), z, (float)(r & 255) * 0.0246f, 0.6f + (float)(k % 7) * 0.2f });
            }
        }
    }
    if (scene && strcmp(scene, "city") == 0) {                         // a table of 10,000 rows, open
        Entity ui = Scene_Create(w, "city ui", ENTITY_NULL);
        Entity canvas = Gui_CreateCanvas(w, "UI", ui);
        city_table = Gui_Create(w, GUI_KIND_DATATABLE, "Table", canvas);
        CControl *c = World_GetRaw(w, city_table, World_FindComponent(w, "Control"));
        c->offset_left = 10; c->offset_top = 10; c->offset_right = 520; c->offset_bottom = 700;
        CDataTable *t = World_GetRaw(w, city_table, World_FindComponent(w, "DataTable"));
        snprintf(t->columns, sizeof t->columns, "Name:200\nPopulation:150\nGrowth:120");
        t->row_count = 10000;
        Gui_SetTableProvider(w, city_table, city_cell, NULL);
    }
    Entity canvas = Scene_Create(w, "hud", ENTITY_NULL);               // a small HUD, as a game has
    add(w, canvas, "Canvas");
    for (int i = 0; i < 8; i++) {
        CControl *c = add(w, Scene_Create(w, "panel", canvas), "Control");
        *c = *(const CControl *)CControlType.defaults;
    }
    Scene_UpdateTransforms(w);

    char path[700];
    snprintf(path, sizeof path, "%s/world.terrain", dir);
    s->terrain = Terrain_Load(path);
    if (!s->terrain) { Log_Error("No terrain at %s", path); return false; }
    Terrain_StreamSettings(s->terrain, 1, 1, 8, true);
    Terrain_Stream(s->terrain, AREA / 2, AREA / 2);                 // the navigation mesh is baked on the ground here
    Terrain_StreamWait(s->terrain);

    snprintf(s->project.root, sizeof s->project.root, "%s", dir);
    s->host = (GameHost){ .api_version = GAME_API_VERSION, .project = &s->project, .world = w, .terrain = s->terrain,
                          .width = 1280, .height = 720 };
    GameRuntime_Start(&s->host, NULL);
    if (!s->host.scripts || !s->host.physics) return false;
    Scene_SetDrawDistance(draw_distance);
    Scene_SetCardDistance(card_distance);
    if (!window_mode) {                                             // there is no GPU to load models on to
        ModelCache_Destroy(s->host.models);
        s->host.models = ModelCache_Create(dir, false);
        Physics_SetMeshSource(s->host.physics, ModelCache_PhysicsMesh, s->host.models);
    }
    Physics_Sync(s->host.physics);
    if (Navigation_BakeScene(w, s->host.physics, &s->nav)) Navigation_SetActive(s->nav);
    else Log_Error("The navigation mesh did not bake");
    s->setup_ms = (GetTime() - t0) * 1000.0;
    return true;
}

static void destroy_world(World *w) {
    for (Entity r = Scene_FirstRoot(w), next; r; r = next) {
        next = Scene_NextSibling(w, r);
        Scene_DestroyTree(w, r);
    }
    World_Flush(w);
}

static void finish(Stress *s) {
    GameRuntime_Stop(&s->host);
    Navigation_SetActive(NULL);
    Terrain_Free(s->terrain);
    Particles_Clear();
    free(s->agents);
}

// ---------- A frame ----------

static void step(Stress *s) {
    World *w = s->world;
    float along = (float)s->frame / (float)(frames + WARMUP);      // a flight along the diagonal, the same every run
    float d = 150.0f + (AREA - 300.0f) * along;
    s->eye = (Vector3){ d, ground(d, d) + cam_height, d };
    CTransform *t = World_GetRaw(w, s->camera, World_FindComponent(w, "Transform"));
    t->position = s->eye;
    t->rotation = QuaternionFromEuler(-0.25f, -3.0f * PI / 4.0f, 0);

    if (s->frame % 60 == 0)                                         // walkers that stopped get somewhere new to go
        for (int i = 0; i < s->mix.agents; i++) {
            if (Navigation_State(w, s->agents[i]) == NAV_MOVING) continue;
            float tx = AREA / 2 - 90 + (float)((i * 37 + s->frame) % 180), tz = AREA / 2 - 90 + (float)((i * 91 + s->frame) % 180);
            Navigation_SetTarget(w, s->agents[i], (Vector3){ tx, ground(tx, tz), tz });
        }
    if (scene && strcmp(scene, "battle") == 0 && s->frame % 240 == 1) {      // the squads cross, then back
        bool east = (s->frame / 240) % 2 == 0;
        for (int sq = 0; sq < 40; sq++) {
            float tx = AREA / 2 + (east ? 90.0f : -90.0f), tz = AREA / 2 - 95 + (float)sq * 4.7f;
            Navigation_SetGroupTarget(w, sq + 1, (Vector3){ tx, ground(tx, tz), tz });
        }
    }
    PROFILE_ZONE(z_stream, "Terrain stream");
    Profiler_Begin(z_stream);
    Terrain_Stream(s->terrain, s->eye.x, s->eye.z);
    Profiler_End(z_stream);
    GameRuntime_PreUpdate(&s->host, DT);                            // as a game's frame does (templates/game.c.in)
    Particles_Update(w, DT);
    Scene_Animate(w, DT);
    Scene_UpdateTransforms(w);
    GameRuntime_PostUpdate(&s->host, DT);
    s->frame++;
}

static Camera3D view_of(const Stress *s) {
    Camera3D cam = { 0 };
    Scene_MainCamera(s->world, &cam);
    return cam;
}

// ---------- Results ----------

static cJSON *report_run(const Stress *s, int n) {
    cJSON *run = cJSON_CreateObject();
    cJSON_AddNumberToObject(run, "entities", n);
    cJSON *mix = cJSON_AddObjectToObject(run, "mix");
    const struct { const char *name; int v; } parts[] = {
        { "models", s->mix.models }, { "static_box_colliders", s->mix.static_boxes }, { "static_mesh_colliders", s->mix.static_meshes },
        { "animated", s->mix.animated }, { "scripts", s->mix.scripts }, { "nav_agents", s->mix.agents },
        { "rigid_bodies", s->mix.bodies }, { "emitters", s->mix.emitters }, { "point_lights", s->mix.lights },
    };
    for (size_t i = 0; i < sizeof parts / sizeof *parts; i++) cJSON_AddNumberToObject(mix, parts[i].name, parts[i].v);
    cJSON_AddNumberToObject(run, "setup_ms", s->setup_ms);
    cJSON_AddNumberToObject(run, "first_frame_ms", s->first_frame_ms);
    cJSON_AddNumberToObject(run, "frames", sample_n);
    Summary work = summarise(PROFILE_MAX_ZONES);
    last_avg = work.avg;
    cJSON_AddItemToObject(run, "work", summary_json(work));
    Summary whole = summarise(PROFILE_MAX_ZONES + 1);
    cJSON_AddItemToObject(run, "frame", summary_json(whole));
    cJSON_AddNumberToObject(run, "draw_distance", draw_distance);
    cJSON_AddBoolToObject(run, "lod", lods);
    double drawn = sample_n ? drawn_sum / sample_n : 0;
    cJSON_AddNumberToObject(run, "models_drawn", drawn);
    cJSON *zones = cJSON_AddObjectToObject(run, "zones");
    printf("\n%d entities: %.2f ms of work a frame (p95 %.2f, worst %.2f); first frame %.0f ms\n", n, work.avg, work.p95,
           work.max, s->first_frame_ms);
    if (window_mode)
        printf("Frame time: %.2f ms (%.0f fps)\n", whole.avg, whole.avg > 0 ? 1000 / whole.avg : 0);
    if (window_mode) printf("GPU: %s\n", RLC_GpuName());
    printf("Models drawn: %.0f a frame\n", drawn);
    for (int z = 0; z < Profiler_ZoneCount(); z++) {
        Summary sm = summarise(z);
        if (sm.max <= 0) continue;
        cJSON_AddItemToObject(zones, Profiler_ZoneName(z), summary_json(sm));
        printf("  %-22s avg %9.3f ms   p95 %9.3f   max %9.3f\n", Profiler_ZoneName(z), sm.avg, sm.p95, sm.max);
    }
    cJSON *curve = cJSON_AddArrayToObject(run, "work_ms");
    for (int i = 0; i < sample_n; i++)
        cJSON_AddItemToArray(curve, cJSON_CreateNumber(round(samples[(size_t)i * STRIDE + PROFILE_MAX_ZONES] * 100) / 100));
    fflush(stdout);
    return run;
}

// Saving, loading and unloading a scene of n entities: what one world cell of that size would cost
static cJSON *load_test(int n) {
    World *w = World_Create();
    Scene_Register(w);
    Physics_Register(w);
    Mix mix = { 0 };
    fill(w, n, &mix);
    char path[700];
    snprintf(path, sizeof path, "%s/load.scene", dir);
    double t0 = GetTime();
    Scene_Save(w, path);
    double saved = GetTime();
    World_Destroy(w);

    w = World_Create();
    Scene_Register(w);
    Physics_Register(w);
    double t1 = GetTime();
    Scene_Load(w, path);
    double loaded = GetTime();
    destroy_world(w);
    double gone = GetTime();
    World_Destroy(w);

    cJSON *o = cJSON_CreateObject();
    cJSON_AddNumberToObject(o, "entities", n);
    cJSON_AddNumberToObject(o, "save_ms", (saved - t0) * 1000);
    cJSON_AddNumberToObject(o, "load_ms", (loaded - t1) * 1000);
    cJSON_AddNumberToObject(o, "unload_ms", (gone - loaded) * 1000);
    printf("  %6d entities: save %8.1f ms   load %8.1f ms   unload %6.1f ms\n", n, (saved - t0) * 1000,
           (loaded - t1) * 1000, (gone - loaded) * 1000);
    fflush(stdout);
    return o;
}

static void save_report(cJSON *report) {
    if (report_path) {
        char *text = cJSON_Print(report);
        if (text && SaveFileText(report_path, text)) printf("\nReport: %s\n", report_path);
        cJSON_free(text);
    }
    cJSON_Delete(report);
}

static void quiet_log(int level, const char *text, va_list args) {
    if (level < LOG_WARNING) return;
    vfprintf(stderr, text, args);
    fputc('\n', stderr);
}

// ---------- Headless ----------

static void run_headless(cJSON *report) {
    cJSON *runs = cJSON_AddArrayToObject(report, "runs");
    for (int k = 0; k < count_n; k++) {
        Stress s = { 0 };
        s.world = World_Create();
        printf("Building %d entities...\n", counts[k]);
        fflush(stdout);
        if (!build(&s, counts[k])) exit(1);
        sample_n = 0;
        drawn_sum = 0;
        Profiler_Reset();
        for (int f = 0; f < frames + WARMUP; f++) {
            Profiler_FrameBegin();
            step(&s);
            World_Flush(s.world);
            Camera3D cam = view_of(&s);
            Matrix view = MatrixLookAt(cam.position, cam.target, cam.up);
            Matrix proj = MatrixPerspective(cam.fovy * DEG2RAD, 16.0 / 9.0, 0.1, 1000.0);
            Frustum frustum = Frustum_FromMatrix(MatrixMultiply(view, proj));
            last_drawn = Scene_Cull(s.world, s.host.models, &frustum, cam.position).drawn;
            Profiler_FrameEnd();
            if (f == 0) s.first_frame_ms = Profiler_WorkMs(0);
            if (f >= WARMUP) keep_last_frame();
        }
        cJSON_AddItemToArray(runs, report_run(&s, counts[k]));
        finish(&s);
        World_Destroy(s.world);
    }
    if (load_n) {
        printf("\nScene files (what loading a world cell costs):\n");
        cJSON *loads = cJSON_AddArrayToObject(report, "load");
        for (int k = 0; k < load_n; k++) cJSON_AddItemToArray(loads, load_test(load_counts[k]));
    }
}

// ---------- In a window ----------

static int last_calls;           // meshes sent to the GPU in the last frame
static Stress shown;
static cJSON *window_report;

static void on_init(World *w) {
    shown.world = w;
    if (!build(&shown, counts[0])) App_RequestQuit();
    SetTargetFPS(0);
}

static void on_update(World *w, float dt) {
    (void)w; (void)dt;
    if (!shown.host.scripts) return;
    if (shown.frame == 1) shown.first_frame_ms = Profiler_WorkMs(0);
    if (shown.frame > WARMUP) keep_last_frame();                    // the frame before this one
    if (sample_n >= frames) { App_RequestQuit(); return; }
    step(&shown);
}

static void on_draw(World *w) {
    if (!shown.host.scripts) return;
    Camera3D cam = view_of(&shown);
    ClearBackground((Color){ 150, 185, 220, 255 });
    BeginMode3D(cam);
    Render_ResetPhaseStats();
    Scene_Lighting(w, shown.host.models, shown.terrain, cam.position);
    Terrain_Draw(shown.terrain, cam.position);
    Scene_Draw(w, shown.host.models);
    last_drawn = Scene_CullStats().drawn;
    last_calls = Scene_DrawCalls();
    if (shown.frame == WARMUP + frames / 2) {
        static const char *const names[] = { "other", "models", "scatter", "shadow passes", "far pictures" };
        for (int ph = 1; ph < 5; ph++) { RenderPhaseStats st = Render_PhaseStats(ph); printf("  %-14s %7ld draw calls %10ld triangles\n", names[ph], st.draws, st.triangles); }
    }
    if (shown.frame == WARMUP + frames / 2) printf("Frame %d: %d models drawn in %d mesh draw calls, %d animated copies skinned on the GPU\n", shown.frame, last_drawn, last_calls, Scene_GpuSkinned());
    Particles_Draw(w, cam, dir);
    EndMode3D();
    if (shown.frame == WARMUP + frames / 2) TakeScreenshot("bench_stress.png");
}

static void on_shutdown(World *w) {
    (void)w;
    if (!shown.host.scripts) return;
    cJSON_AddItemToArray(cJSON_AddArrayToObject(window_report, "runs"), report_run(&shown, counts[0]));
    finish(&shown);
    Terrain_UnloadShared();
}

// ---------- main ----------

static int read_counts(const char *text, int *out) {
    int n = 0;
    while (*text && n < MAX_SIZES) {
        char *end;
        long v = strtol(text, &end, 10);
        if (end == text) break;
        if (v > 0 && v <= 1000000) out[n++] = (int)v;
        text = *end == ',' ? end + 1 : end;
    }
    return n;
}

int main(int argc, char **argv) {
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : "";
        if (strcmp(a, "--stress") == 0) { count_n = read_counts(v, counts); i++; }
        else if (strcmp(a, "--load") == 0) { load_n = read_counts(v, load_counts); i++; }
        else if (strcmp(a, "--frames") == 0) { frames = atoi(v); i++; }
        else if (strcmp(a, "--report") == 0) { report_path = v; i++; }
        else if (strcmp(a, "--dir") == 0) { snprintf(dir, sizeof dir, "%s", v); i++; }
        else if (strcmp(a, "--draw-distance") == 0) { draw_distance = (float)atof(v); i++; }
        else if (strcmp(a, "--lod") == 0) lods = true;
        else if (strcmp(a, "--cards") == 0) { card_distance = (float)atof(v); i++; }
        else if (strcmp(a, "--crowd") == 0) { crowd_n = atoi(v); i++; }
        else if (strcmp(a, "--no-gpu-skinning") == 0) Scene_SetGpuSkinning(0);
        else if (strcmp(a, "--camera-height") == 0) { cam_height = (float)atof(v); i++; }
        else if (strcmp(a, "--posts") == 0) { posts_n = atoi(v); i++; }
        else if (strcmp(a, "--cascades") == 0) { cascades_n = atoi(v); i++; }
        else if (strcmp(a, "--shadow-distance") == 0) { shadow_dist = (float)atof(v); i++; }
        else if (strcmp(a, "--scene") == 0) { scene = v; i++; }
        else if (strcmp(a, "--max-ms") == 0) { max_ms = atof(v); i++; }
        else if (strcmp(a, "--no-batching") == 0) Scene_SetBatching(false);
        else if (strcmp(a, "--threads") == 0) { threads = atoi(v); i++; }
        else if (strcmp(a, "--window") == 0) window_mode = true;
        else { printf("Unknown option %s (see the top of bench_stress.c)\n", a); return 1; }
    }
    if (scene) {
        if (strcmp(scene, "city") == 0) { counts[0] = 5000; agents_override = 200; }
        else if (strcmp(scene, "battle") == 0) { counts[0] = 300; agents_override = 0; }
        else if (strcmp(scene, "town") == 0) { counts[0] = 40000; agents_override = 0; }
        else { printf("--scene is city, battle or town\n"); return 1; }
        count_n = 1; load_n = 0;
    }
    if (frames < 1) frames = 1;
    samples = malloc(sizeof *samples * STRIDE * (size_t)frames);
    if (!samples) return 1;
    SetTraceLogCallback(quiet_log);
    write_project();
    cJSON *report = cJSON_CreateObject();
    cJSON_AddStringToObject(report, "mode", window_mode ? "window" : "headless");
    if (window_mode) {
        window_report = report;
        AppConfig cfg = { .title = "EndBullet stress scene", .width = 1280, .height = 720,
                          .on_init = on_init, .on_update = on_update, .on_draw = on_draw, .on_shutdown = on_shutdown };
        App_Run(&cfg);
    } else {
        Jobs_Init(threads);
        run_headless(report);
        Jobs_Shutdown();
    }
    save_report(report);
    free(samples);
    if (max_ms > 0 && last_avg > max_ms) { printf("FAILED: %.2f ms of work a frame is over the limit of %.2f ms\n", last_avg, max_ms); return 2; }
    return 0;
}
