// Fog of war (strategy.h): per team, a grid of cells that are unexplored, explored or in sight. Sight is cast in rays
// over a copy of the terrain's heights, so hills hide what is behind them.
#include "engine/strategy.h"
#include "engine/scene.h"
#include <math.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    bool           on;
    int            w, h, teams;
    float          x, z, sx, sz, cw, ch;
    float         *height;                      // each cell's ground height; NULL: flat at 0
    unsigned char *cells[FOG_MAX_TEAMS];        // 0 unexplored, 1 explored, 2 in sight
    float          interval, timer;
    int            viewer;
    int            overlay_slot;                // -1: none
    int            overlay_team_shown;
    int            changes;
    bool           overlay_dirty;
} Fog;

static Fog fog = { .interval = 0.2f, .viewer = -1, .overlay_slot = -1 };

void Fog_Clear(void) {
    free(fog.height);
    for (int i = 0; i < FOG_MAX_TEAMS; i++) free(fog.cells[i]);
    fog = (Fog){ .interval = fog.interval, .viewer = -1, .overlay_slot = -1 };
}

bool Fog_Active(void) { return fog.on; }

static float ground_at(const Terrain *terrain, float x, float z) { return terrain ? Terrain_HeightAt(terrain, x, z) : 0.0f; }

void Fog_RefreshHeights(const Terrain *terrain) {
    if (!fog.on) return;
    for (int j = 0; j < fog.h; j++)
        for (int i = 0; i < fog.w; i++)
            fog.height[j * fog.w + i] = ground_at(terrain, fog.x + ((float)i + 0.5f) * fog.cw, fog.z + ((float)j + 0.5f) * fog.ch);
}

bool Fog_Setup(const Terrain *terrain, int width, int height, float x, float z, float size_x, float size_z, int teams) {
    float interval = fog.interval;
    Fog_Clear();
    fog.interval = interval;
    if (width < 1 || height < 1 || width > FOG_MAX_CELLS || height > FOG_MAX_CELLS || size_x <= 0 || size_z <= 0) return false;
    if (teams < 1) teams = 1;
    if (teams > FOG_MAX_TEAMS) teams = FOG_MAX_TEAMS;
    fog.w = width; fog.h = height; fog.x = x; fog.z = z; fog.sx = size_x; fog.sz = size_z;
    fog.cw = size_x / (float)width; fog.ch = size_z / (float)height;
    fog.teams = teams;
    fog.height = malloc(sizeof(float) * (size_t)width * (size_t)height);
    bool ok = fog.height != NULL;
    for (int t = 0; t < teams && ok; t++) { fog.cells[t] = calloc((size_t)width * (size_t)height, 1); ok = fog.cells[t] != NULL; }
    if (!ok) { Fog_Clear(); return false; }
    fog.on = true;
    fog.overlay_slot = -1;
    Fog_RefreshHeights(terrain);
    fog.changes++;
    return true;
}

void Fog_SetInterval(float seconds) { fog.interval = seconds < 0 ? 0 : seconds; }
void Fog_SetViewer(int team) { fog.viewer = team; fog.overlay_dirty = true; }
int  Fog_Viewer(void) { return fog.viewer; }
int  Fog_Changes(void) { return fog.changes; }

static bool team_ok(int team) { return fog.on && team >= 0 && team < fog.teams; }

static int cell_index(float x, float z) {
    float fx = (x - fog.x) / fog.cw, fz = (z - fog.z) / fog.ch;
    if (fx < 0 || fz < 0 || fx >= (float)fog.w || fz >= (float)fog.h) return -1;
    return (int)fz * fog.w + (int)fx;
}

void Fog_Reveal(int team, float px, float pz, float radius, float eye_height) {
    if (!team_ok(team) || radius <= 0) return;
    unsigned char *cells = fog.cells[team];
    float c = fminf(fog.cw, fog.ch);
    int home = cell_index(px, pz);
    float eye = (home >= 0 ? fog.height[home] : 0.0f) + eye_height;
    if (eye_height < 0.1f) eye = (home >= 0 ? fog.height[home] : 0.0f) + 0.1f;
    int rays = (int)ceilf(6.2832f * radius / c * 1.5f);
    if (rays < 16) rays = 16;
    if (home >= 0) { if (cells[home] != 2) fog.changes++; cells[home] = 2; }
    for (int r = 0; r < rays; r++) {
        float a = 6.2831853f * (float)r / (float)rays, dx = cosf(a), dz = sinf(a);
        float maxslope = -1e9f;
        for (float s = c; s <= radius; s += c) {
            int idx = cell_index(px + dx * s, pz + dz * s);
            if (idx < 0) break;
            float ground = fog.height[idx];
            float slope = (ground - eye) / s;
            if ((ground + 1.0f - eye) / s >= maxslope) {         // the top of something one metre tall there is above the ridge before it
                if (cells[idx] != 2) fog.changes++;
                cells[idx] = 2;
            }
            if (slope > maxslope) maxslope = slope;
        }
    }
    fog.overlay_dirty = true;
}

static void demote(void) {
    for (int t = 0; t < fog.teams; t++) {
        unsigned char *cells = fog.cells[t];
        size_t n = (size_t)fog.w * (size_t)fog.h;
        for (size_t i = 0; i < n; i++) if (cells[i] == 2) { cells[i] = 1; }
    }
}

static void hide_models(World *world) {
    ComponentId vid = World_FindComponent(world, "Vision"), mid = World_FindComponent(world, "Model");
    if (vid == COMPONENT_NONE || mid == COMPONENT_NONE) return;
    ComponentId ids[2] = { vid, mid };
    for (Query q = World_Query(world, ids, 2); Query_Next(&q);) {
        const CVision *v = q.data[0];
        CModel *m = q.data[1];
        if (!v->hide_in_fog) { continue; }
        bool hide = false;
        if (fog.viewer >= 0 && v->team != fog.viewer) {
            Vector3 p = Scene_WorldPosition(world, q.entity);
            hide = Fog_StateAt(fog.viewer, p.x, p.z) != 2;
        }
        m->hidden = hide;
    }
}

void Fog_Update(World *world) {
    if (!fog.on) return;
    demote();
    ComponentId vid = World_FindComponent(world, "Vision");
    if (vid != COMPONENT_NONE) {
        for (Query q = World_Query(world, &vid, 1); Query_Next(&q);) {
            const CVision *v = q.data[0];
            if (v->radius <= 0) continue;
            Vector3 p = Scene_WorldPosition(world, q.entity);
            Fog_Reveal(v->team, p.x, p.z, v->radius, v->eye_height);
        }
    }
    hide_models(world);
    fog.changes++;
    fog.overlay_dirty = true;
}

int Fog_StateAt(int team, float x, float z) {
    if (!team_ok(team)) return -1;
    int i = cell_index(x, z);
    return i < 0 ? -1 : fog.cells[team][i];
}
bool Fog_Visible(int team, float x, float z) { return Fog_StateAt(team, x, z) == 2; }
bool Fog_Explored(int team, float x, float z) { return Fog_StateAt(team, x, z) >= 1; }

void Fog_ExploreAll(int team, bool explored) {
    if (!team_ok(team)) return;
    memset(fog.cells[team], explored ? 1 : 0, (size_t)fog.w * (size_t)fog.h);
    fog.changes++;
    fog.overlay_dirty = true;
}

const unsigned char *Fog_Cells(int team, int *width, int *height, float *x, float *z, float *size_x, float *size_z) {
    if (!team_ok(team)) return NULL;
    if (width) *width = fog.w;
    if (height) *height = fog.h;
    if (x) *x = fog.x;
    if (z) *z = fog.z;
    if (size_x) *size_x = fog.sx;
    if (size_z) *size_z = fog.sz;
    return fog.cells[team];
}

// ---------- On the terrain ----------

static void push_overlay(Terrain *terrain) {
    if (!terrain || fog.overlay_slot < 0 || !fog.on) return;
    int team = fog.viewer;
    size_t n = (size_t)fog.w * (size_t)fog.h;
    float *v = malloc(sizeof(float) * n);
    if (!v) return;
    if (team_ok(team)) { const unsigned char *c = fog.cells[team]; for (size_t i = 0; i < n; i++) v[i] = c[i] == 2 ? 100.0f : c[i] == 1 ? 50.0f : 0.0f; }
    else for (size_t i = 0; i < n; i++) v[i] = 100.0f;                  // nobody's eyes: nothing is dark
    Terrain_UpdateOverlay(terrain, fog.overlay_slot, 0, 0, fog.w, fog.h, v);
    free(v);
}

bool Fog_Show(Terrain *terrain, int slot) {
    if (!fog.on || !terrain) return false;
    if (slot < 0) {
        if (fog.overlay_slot >= 0) Terrain_SetOverlay(terrain, fog.overlay_slot, 0, 0, 0, 0, 0, 0);
        fog.overlay_slot = -1;
        return true;
    }
    if (slot >= TERRAIN_OVERLAYS) return false;
    if (!Terrain_SetOverlay(terrain, slot, fog.w, fog.h, fog.x, fog.z, fog.sx, fog.sz)) return false;
    Terrain_SetOverlayColors(terrain, slot, (Color){ 0, 0, 0, 235 }, (Color){ 0, 0, 0, 120 }, (Color){ 0, 0, 0, 0 }, 0, 100);
    fog.overlay_slot = slot;
    push_overlay(terrain);
    fog.overlay_dirty = false;
    return true;
}

void Fog_Step(World *world, Terrain *terrain, float dt) {
    if (!fog.on) return;
    if (fog.interval > 0) {
        fog.timer += dt;
        if (fog.timer >= fog.interval) { fog.timer = 0; Fog_Update(world); }
    }
    if (fog.overlay_dirty) { push_overlay(terrain); fog.overlay_dirty = false; }
}

// ---------- Saving ----------

static char *dump_buf;
static size_t dump_cap;

const char *Fog_Dump(int team) {
    if (!team_ok(team)) return "";
    size_t n = (size_t)fog.w * (size_t)fog.h;
    size_t need = 64 + n * 3;                                            // worst case: every cell its own run
    if (need > dump_cap) { char *g = realloc(dump_buf, need); if (!g) return ""; dump_buf = g; dump_cap = need; }
    const unsigned char *c = fog.cells[team];
    size_t len = (size_t)snprintf(dump_buf, dump_cap, "%d,%d:", fog.w, fog.h);
    for (size_t i = 0; i < n;) {
        size_t j = i;
        while (j < n && (c[j] ? 1 : 0) == (c[i] ? 1 : 0)) j++;          // explored or not: sight is not saved, it is worked out again
        len += (size_t)snprintf(dump_buf + len, dump_cap - len, "%c%zu", c[i] ? 'e' : 'u', j - i);
        i = j;
    }
    return dump_buf;
}

bool Fog_Restore(int team, const char *text) {
    if (!team_ok(team) || !text) return false;
    int w, h, used = 0;
    if (sscanf(text, "%d,%d:%n", &w, &h, &used) < 2 || w != fog.w || h != fog.h) return false;
    size_t n = (size_t)w * (size_t)h, at = 0;
    const char *p = text + used;
    unsigned char *c = fog.cells[team];
    memset(c, 0, n);
    while (*p && at < n) {
        char kind = *p++;
        if (kind != 'e' && kind != 'u') return false;
        char *end;
        unsigned long run = strtoul(p, &end, 10);
        if (end == p || at + run > n) return false;
        if (kind == 'e') memset(c + at, 1, run);
        at += run;
        p = end;
    }
    fog.changes++;
    fog.overlay_dirty = true;
    return at == n;
}
