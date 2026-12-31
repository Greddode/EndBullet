#include "app/editor.h"
#include "scene/inspector.h"
#include "ui/nk_config.h"
#include "engine/navmesh.h"
#include "engine/draw3d.h"
#include "engine/savefile.h"
#include "engine/scene_render.h"
#include "engine/vfs.h"
#include "engine/log.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// Navigation in the editor (engine/navmesh.h): the NavSurface's Bake button in the Inspector,
// and its box and baked mesh drawn in the viewport while 'show' is on. Baking reads the scene's
// colliders (and terrain) as the game will; the file is written at once and is not an undo step,
// so bake again after changing the level.

static NavigationMesh *shown;                 // the mesh file drawn, kept until the file or the entity changes
static char shown_path[PROJECT_PATH_MAX];
static long shown_time;

static NavigationBakeSettings settings_of(const CNavSurface *s) {
    NavigationBakeSettings b = NavBakeSettings_Default();
    Vector3 c = s->center;
    b.min = (Vector3){ c.x - s->size.x * 0.5f, c.y - s->size.y * 0.5f, c.z - s->size.z * 0.5f };
    b.max = (Vector3){ c.x + s->size.x * 0.5f, c.y + s->size.y * 0.5f, c.z + s->size.z * 0.5f };
    b.cell = s->cell; b.agent_radius = s->agent_radius; b.agent_height = s->agent_height;
    b.step_height = s->step_height; b.max_slope = s->max_slope * 0.01745329252f; b.mask = s->mask;
    return b;
}

static bool bake(const CNavSurface *s) {
    if (!ed.world || !s->data[0]) { Log_Warning("NavSurface: name a .navmesh file first"); return false; }
    PhysicsWorld *physics = Physics_Create(ed.world);
    if (!physics) return false;
    if (ed.terrain) Physics_SetTerrain(physics, ed.terrain, PHYS_LAYER_DEFAULT);
    if (ed.models) Physics_SetMeshSource(physics, ModelCache_PhysicsMesh, ed.models);
    Scene_UpdateTransforms(ed.world);
    Physics_Sync(physics);
    NavigationBakeSettings b = settings_of(s);
    NavigationMesh *navigation_mesh = NavigationMesh_Bake(physics, &b);
    Physics_Destroy(physics);
    if (!navigation_mesh) { Log_Warning("NavSurface: nothing walkable in the box (does the level have colliders?)"); return false; }
    char full[PROJECT_PATH_MAX], folder[PROJECT_PATH_MAX];
    snprintf(full, sizeof full, "%s", Project_Path(&ed.project, s->data));
    snprintf(folder, sizeof folder, "%s", full);
    char *slash = strrchr(folder, '/');
    if (slash) { *slash = 0; SaveFile_MakeFolder(folder); }
    bool ok = NavigationMesh_Save(navigation_mesh, full);
    if (ok) Log_Info("Baked %s: %d walkable cells, %d links", s->data, NavigationMesh_SpanCount(navigation_mesh), NavigationMesh_LinkCount(navigation_mesh));
    NavigationMesh_Free(navigation_mesh);
    AssetDatabase_Poll(ed.assets);
    shown_time = 0;                                // reload the drawn mesh
    return ok;
}

static bool drawer(struct nk_context *ctx, Entity entity, void *data) {
    (void)entity;
    CNavSurface *s = data;
    nk_layout_row_dynamic(ctx, 26, 2);
    bool playing = Play_IsPlaying();
    if (nk_button_label(ctx, "Bake") && !playing) bake(s);
    if (nk_button_label(ctx, "Frame the level")) {   // the box around everything with a collider
        BoundingBox all = { { 1e9f, 1e9f, 1e9f }, { -1e9f, -1e9f, -1e9f } };
        bool any = false;
        ComponentId cid = World_FindComponent(ed.world, "Collider");
        ComponentId ids[] = { ed.ids.world_transform };
        for (Query q = World_Query(ed.world, ids, 1); Query_Next(&q);) {
            if (cid == COMPONENT_NONE || !World_GetRaw(ed.world, q.entity, cid)) continue;
            BoundingBox b = Scene_EntityBounds(ed.world, ed.models, q.entity);
            all.min = (Vector3){ fminf(all.min.x, b.min.x), fminf(all.min.y, b.min.y), fminf(all.min.z, b.min.z) };
            all.max = (Vector3){ fmaxf(all.max.x, b.max.x), fmaxf(all.max.y, b.max.y), fmaxf(all.max.z, b.max.z) };
            any = true;
        }
        if (any) {
            s->center = (Vector3){ (all.min.x + all.max.x) * 0.5f, (all.min.y + all.max.y) * 0.5f, (all.min.z + all.max.z) * 0.5f };
            s->size = (Vector3){ all.max.x - all.min.x + 2, all.max.y - all.min.y + 4, all.max.z - all.min.z + 2 };
            return true;
        }
    }
    if (playing) { nk_layout_row_dynamic(ctx, 20, 1); nk_label_colored(ctx, "Stop playing to bake", NK_TEXT_LEFT, nk_rgb(140, 140, 140)); }
    return false;
}

void NavEdit_Register(void) { Inspector_AddComponentDrawer("NavSurface", drawer); }

static void load_shown(const CNavSurface *s) {
    const char *full = Project_Path(&ed.project, s->data);
    long t = VirtualFiles_ModTime(full);
    if (shown && strcmp(shown_path, full) == 0 && t == shown_time) return;
    NavigationMesh_Free(shown);
    shown = VirtualFiles_Exists(full) ? NavigationMesh_Load(full) : NULL;
    snprintf(shown_path, sizeof shown_path, "%s", full);
    shown_time = t;
}

// A NavObstacle's shape (orange; brighter when selected) as lines
static void draw_obstacles(void) {
    ComponentId oid = World_FindComponent(ed.world, "NavObstacle");
    if (oid == COMPONENT_NONE) return;
    ComponentId ids[] = { oid };
    for (Query q = World_Query(ed.world, ids, 1); Query_Next(&q);) {
        const CNavObstacle *o = q.data[0];
        bool sel = Selection_Has(q.entity);
        if (!o->show && !sel) continue;
        const CWorldTransform *wt = World_GetRaw(ed.world, q.entity, ed.ids.world_transform);
        if (!wt) continue;
        Color col = !o->enabled ? (Color){ 120, 120, 120, 255 } : sel ? (Color){ 255, 190, 60, 255 } : (Color){ 220, 120, 40, 255 };
        Vector3 h = { o->size.x * 0.5f, o->size.y * 0.5f, o->size.z * 0.5f };
        if (o->shape == NAV_BLOCK_CYLINDER) {
            float r = o->size.x * 0.5f;
            Vector3 prev[2] = { 0 };
            for (int i = 0; i <= 24; i++) {
                float a = (float)i / 24 * 6.2831853f;
                Vector3 pt[2];
                for (int k = 0; k < 2; k++)
                    pt[k] = Vector3Transform((Vector3){ o->offset.x + cosf(a) * r, o->offset.y + (k ? h.y : -h.y), o->offset.z + sinf(a) * r }, wt->matrix);
                if (i) { Draw3D_Line(prev[0], pt[0], col); Draw3D_Line(prev[1], pt[1], col); }
                if (i % 6 == 0) Draw3D_Line(pt[0], pt[1], col);
                prev[0] = pt[0]; prev[1] = pt[1];
            }
        } else {
            Vector3 c[8];
            for (int i = 0; i < 8; i++)
                c[i] = Vector3Transform((Vector3){ o->offset.x + ((i & 1) ? h.x : -h.x), o->offset.y + ((i & 2) ? h.y : -h.y),
                                                   o->offset.z + ((i & 4) ? h.z : -h.z) }, wt->matrix);
            for (int i = 0; i < 8; i++)
                for (int b = 1; b <= 4; b <<= 1)
                    if (!(i & b)) Draw3D_Line(c[i], c[i | b], col);
        }
    }
}

static bool in_play;
void NavEdit_ShowInPlay(bool on) { in_play = on; }
bool NavEdit_ShownInPlay(void) { return in_play; }

void NavEdit_Draw(void) {
    draw_obstacles();
    ComponentId id = World_FindComponent(ed.world, "NavSurface");
    if (id == COMPONENT_NONE) return;
    ComponentId ids[] = { id };
    for (Query q = World_Query(ed.world, ids, 1); Query_Next(&q);) {
        const CNavSurface *s = q.data[0];
        bool selected = Selection_Has(q.entity);
        bool shown_now = s->show || (in_play && Play_IsPlaying());     // (the menu's "Show navigation while playing")
        if (!shown_now && !selected) continue;
        if (selected) {
            Vector3 c = s->center, h = { s->size.x * 0.5f, s->size.y * 0.5f, s->size.z * 0.5f };
            Draw3D_WireBox((BoundingBox){ { c.x - h.x, c.y - h.y, c.z - h.z }, { c.x + h.x, c.y + h.y, c.z + h.z } }, (Color){ 90, 170, 255, 255 });
        }
        if (!shown_now) continue;
        load_shown(s);
        NavigationMesh_DrawDebug(shown, (Color){ 70, 190, 255, 255 }, (Color){ 255, 200, 80, 255 });
        if (shown) {                               // the cells the obstacles block, as they stand now
            Navigation_ApplyObstacles(ed.world, shown);
            NavigationMesh_DrawBlocked(shown, (Color){ 255, 70, 60, 255 });
        }
        return;                                    // one mesh is drawn
    }
}

void NavEdit_Shutdown(void) { NavigationMesh_Free(shown); shown = NULL; }
