// Graphics quality levels (quality.h)
#include "engine/quality.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include "cJSON.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const FieldInfo fields[] = {
    REFLECT_FIELD(GraphicsQuality, render_scale, FIELD_F32, .min = 0.25f, .max = 1, .step = 0.05f, .drawer = "slider",
                  .tooltip = "The 3D picture is drawn at this part of the window's size and stretched. The strongest way to help a slow graphics card. The UI stays sharp"),
    REFLECT_FIELD(GraphicsQuality, shadow_size, FIELD_I32, .min = 512, .max = 4096, .step = 512, .tooltip = "Pixels across each of the sun's shadow maps"),
    REFLECT_FIELD(GraphicsQuality, shadow_cascades, FIELD_I32, .min = 0, .max = 3, .tooltip = "At most this many of the Light's cascades; 0: the sun casts no shadow"),
    REFLECT_FIELD(GraphicsQuality, shadow_distance, FIELD_F32, .min = 0.1f, .max = 2, .step = 0.05f, .tooltip = "Times the Light's own"),
    REFLECT_FIELD(GraphicsQuality, lamp_shadows, FIELD_I32, .min = 0, .max = 16, .tooltip = "Shadow maps for lamps: a spot light takes one, a point light six"),
    REFLECT_FIELD(GraphicsQuality, draw_distance, FIELD_F32, .min = 0.1f, .max = 4, .step = 0.05f, .tooltip = "Times the distances where models vanish or get simpler"),
    REFLECT_FIELD(GraphicsQuality, relief, FIELD_BOOL, .tooltip = "Materials' height maps"),
    REFLECT_FIELD(GraphicsQuality, bloom, FIELD_BOOL),
    REFLECT_FIELD(GraphicsQuality, occlusion, FIELD_BOOL),
    REFLECT_FIELD(GraphicsQuality, screen_reflections, FIELD_BOOL),
    REFLECT_FIELD(GraphicsQuality, sun_rays, FIELD_BOOL),
    REFLECT_FIELD(GraphicsQuality, focus, FIELD_BOOL),
    REFLECT_FIELD(GraphicsQuality, motion_blur, FIELD_BOOL),
    REFLECT_FIELD(GraphicsQuality, mist, FIELD_BOOL, .tooltip = "Volumetric fog"),
    REFLECT_FIELD(GraphicsQuality, flares, FIELD_BOOL, .tooltip = "Lens flares"),
    REFLECT_FIELD(GraphicsQuality, antialiasing, FIELD_I32, .min = 0, .max = 2, .tooltip = "Smooth edges. 0: none, 1: at most Edges, 2: Temporal too"),
    REFLECT_FIELD(GraphicsQuality, texture_size, FIELD_I32, .min = 0, .max = 8192, .step = 256, .tooltip = "Materials' pictures are at most this many pixels wide and high: for graphics cards with little memory. 0: as large as they are"),
    REFLECT_FIELD(GraphicsQuality, texture_filter, FIELD_I32, .min = 1, .max = 16, .tooltip = "Keeps floors and roads sharp in the distance: 1, 2, 4, 8 or 16 reads"),
    REFLECT_FIELD(GraphicsQuality, grass, FIELD_F32, .min = 0, .max = 1, .step = 0.05f, .drawer = "slider", .tooltip = "This share of the tufts of Grass"),
    REFLECT_FIELD(GraphicsQuality, texture_streaming, FIELD_BOOL, .tooltip = "Pictures are loaded as sharp as what shows them needs, and smaller again when it goes away"),
    REFLECT_FIELD(GraphicsQuality, texture_budget, FIELD_I32, .min = 0, .max = 16384, .step = 128, .tooltip = "MB of picture memory that streaming keeps to, making the farthest pictures smaller first. 0: no limit"),
};
#define FIELDS (int)(sizeof fields / sizeof *fields)

#define EVERYTHING { 1, 2048, 3, 1, 16, 1, true, true, true, true, true, true, true, true, true, 2, 0, 8, 1, true, 0 }
static const GraphicsQuality everything = EVERYTHING;
const TypeInfo GraphicsQualityType = REFLECT_NAMED_TYPE(GraphicsQuality, "GraphicsQuality", fields, &everything);

static const char *const names[QUALITY_LEVELS] = { "Low", "Medium", "High", "Ultra" };
static const QualityLevels defaults = {
    .level = {
        { 0.6f, 1024, 1, 0.5f, 0, 0.5f, false, false, false, false, false, false, false, false, false, 1, 1024, 2, 0.25f, true, 512 },
        { 0.8f, 1024, 2, 0.75f, 6, 0.75f, false, true, false, false, true, true, false, true, true, 1, 2048, 4, 0.5f, true, 1024 },
        { 1, 2048, 3, 1, 12, 1, true, true, true, false, true, true, true, true, true, 2, 4096, 8, 0.8f, true, 2048 },
        EVERYTHING,
    },
    .windows = QUALITY_ULTRA, .linux_ = QUALITY_ULTRA,
};

static struct {
    GraphicsQuality now;
    bool            set;                   // now holds something
    QualityLevels   levels;
    int             level;                 // QUALITY_LEVELS: Custom
    bool            running, changed;
    char            cfg[640];
} Q;

const GraphicsQuality *Quality_Now(void) { return Q.set ? &Q.now : &everything; }

static float read(const GraphicsQuality *q, const FieldInfo *f) {
    const char *p = (const char *)q + f->offset;
    return f->kind == FIELD_BOOL ? (*(const bool *)p ? 1.0f : 0.0f) : f->kind == FIELD_I32 ? (float)*(const int32_t *)p : *(const float *)p;
}

static void write(GraphicsQuality *q, const FieldInfo *f, float v) {
    char *p = (char *)q + f->offset;
    if (f->kind == FIELD_BOOL) { *(bool *)p = v != 0; return; }
    float lo = (float)f->min, hi = (float)f->max;
    if (!(v >= lo)) v = lo;                // (not a number too)
    if (v > hi) v = hi;
    if (f->kind == FIELD_I32) *(int32_t *)p = (int32_t)(v + 0.5f);
    else *(float *)p = v;
}

static void into_range(GraphicsQuality *q) { for (int i = 0; i < FIELDS; i++) write(q, &fields[i], read(q, &fields[i])); }

static const FieldInfo *field_of(const char *name) {
    for (int i = 0; name && i < FIELDS; i++) if (strcmp(fields[i].name, name) == 0) return &fields[i];
    return NULL;
}

static int level_of(const char *name, int fallback) {
    for (int i = 0; name && i < QUALITY_LEVELS; i++) if (strcmp(names[i], name) == 0) return i;
    return fallback;
}

// ---------- The project's file ----------

void Quality_Defaults(QualityLevels *q) { *q = defaults; }

bool Quality_Load(QualityLevels *q, const char *path) {
    Quality_Defaults(q);
    if (!path || !path[0] || !VirtualFiles_Exists(path)) return false;
    cJSON *doc = VirtualFiles_LoadJSON(path);
    if (!doc) { Log_Warning("Quality: cannot read %s", path); return false; }
    q->windows = level_of(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(doc, "windows")), q->windows);
    q->linux_ = level_of(cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(doc, "linux")), q->linux_);
    for (int i = 0; i < QUALITY_LEVELS; i++) {
        const cJSON *it = cJSON_GetObjectItemCaseSensitive(doc, names[i]);
        if (it) Reflect_FromJSON(&GraphicsQualityType, &q->level[i], it, NULL, NULL);
        into_range(&q->level[i]);
    }
    cJSON_Delete(doc);
    return true;
}

bool Quality_Save(const QualityLevels *q, const char *path) {
    cJSON *doc = cJSON_CreateObject();
    cJSON_AddStringToObject(doc, "windows", names[q->windows]);
    cJSON_AddStringToObject(doc, "linux", names[q->linux_]);
    for (int i = 0; i < QUALITY_LEVELS; i++) cJSON_AddItemToObject(doc, names[i], Reflect_ToJSON(&GraphicsQualityType, &q->level[i], NULL, NULL));
    char *text = cJSON_Print(doc);
    cJSON_Delete(doc);
    FILE *f = text ? fopen(path, "wb") : NULL;
    bool ok = f && fputs(text, f) >= 0 && fputc('\n', f) != EOF;
    if (f && fclose(f) != 0) ok = false;
    if (!ok) Log_Error("Quality: cannot write %s", path);
    free(text);
    return ok;
}

// ---------- The player's choice ----------

static int first_level(void) {
#if defined(_WIN32)
    return Q.levels.windows;
#else
    return Q.levels.linux_;
#endif
}

static void take(int level) {
    Q.level = level;
    Q.now = Q.levels.level[level];
    Q.set = true;
}

static void keep(void) {
    if (!Q.running || !Q.changed || !Q.cfg[0]) return;
    Q.changed = false;
    FILE *f = fopen(Q.cfg, "w");
    if (!f) { Log_Warning("Quality: cannot write %s", Q.cfg); return; }
    fprintf(f, "EBGRAPHICS 1\nlevel %s\n", Quality_Level());
    if (Q.level == QUALITY_LEVELS)
        for (int i = 0; i < FIELDS; i++) fprintf(f, "%s %g\n", fields[i].name, read(&Q.now, &fields[i]));
    fclose(f);
}

void Quality_Start(const char *path, const char *cfg) {
    Quality_Stop();
    Quality_Load(&Q.levels, path);
    snprintf(Q.cfg, sizeof Q.cfg, "%s", cfg ? cfg : "");
    Q.running = true;
    take(first_level());
    FILE *f = Q.cfg[0] ? fopen(Q.cfg, "r") : NULL;
    if (!f) return;
    char line[128], name[32], value[32];
    if (fgets(line, sizeof line, f) && strncmp(line, "EBGRAPHICS 1", 12) == 0)
        while (fgets(line, sizeof line, f)) {
            if (sscanf(line, "%31s %31s", name, value) != 2) continue;
            const FieldInfo *fi = field_of(name);
            if (strcmp(name, "level") == 0) {
                if (strcmp(value, "Custom") == 0) Q.level = QUALITY_LEVELS;
                else take(level_of(value, Q.level));
            } else if (fi && Q.level == QUALITY_LEVELS) write(&Q.now, fi, strtof(value, NULL));
        }
    fclose(f);
}

void Quality_Stop(void) {
    keep();
    Q.running = Q.changed = Q.set = false;
    Q.cfg[0] = 0;
}

void Quality_Use(const GraphicsQuality *q) {
    Q.set = q != NULL;
    if (!q) return;
    Q.now = *q;
    into_range(&Q.now);
}

const char *Quality_Level(void) { return !Q.running ? names[QUALITY_ULTRA] : Q.level < QUALITY_LEVELS ? names[Q.level] : "Custom"; }

bool Quality_SetLevel(const char *name) {
    int level = level_of(name, -1);
    if (level < 0) return false;
    if (!Q.running) return true;
    take(level);
    Q.changed = true;
    keep();
    return true;
}

float Quality_Get(const char *name) {
    const FieldInfo *f = field_of(name);
    return f ? read(Quality_Now(), f) : 0;
}

bool Quality_Set(const char *name, float value) {
    const FieldInfo *f = field_of(name);
    if (!f) return false;
    if (!Q.running) return true;
    GraphicsQuality was = Q.now;
    write(&Q.now, f, value);
    if (read(&was, f) == read(&Q.now, f)) return true;
    Q.level = QUALITY_LEVELS;
    Q.changed = true;                      // (written when the game ends or a level is picked: a slider sends many)
    return true;
}

void Quality_Reset(void) {
    if (!Q.running) return;
    take(first_level());
    Q.changed = true;
    keep();
}
