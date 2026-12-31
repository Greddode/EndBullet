// Baking LightVolumes from the Inspector (light_volume.h): one after another, a slice of each frame, so the editor stays usable.
#include "app/editor.h"
#include "ui/nk_palette.h"
#include "engine/light_volume.h"
#include "engine/log.h"
#include "scene/inspector.h"
#include "ui/nk_config.h"
#include <raymath.h>
#include <stdio.h>
#include <string.h>

#define MAX_QUEUE 256
static Entity     queue[MAX_QUEUE];
static int        queue_n;
static LightBake *bake;                 // queue[0]'s
static World     *world;                // the one they are in
static float      done;
static double     began;

static CLightVolume *volume_of(Entity e) {
    ComponentId id = ed.world ? World_FindComponent(ed.world, "LightVolume") : COMPONENT_NONE;
    return id != COMPONENT_NONE && World_IsAlive(ed.world, e) ? World_GetRaw(ed.world, e, id) : NULL;
}

void LightBakeEdit_Cancel(void) {
    LightBake_Free(bake);
    bake = NULL;
    queue_n = 0;
}

static void ask(Entity e) {
    if (world != ed.world) LightBakeEdit_Cancel();
    world = ed.world;
    for (int i = 0; i < queue_n; i++) if (queue[i] == e) return;
    if (queue_n < MAX_QUEUE) queue[queue_n++] = e;
}

static void next(void) {
    LightBake_Free(bake);
    bake = NULL;
    memmove(queue, queue + 1, (size_t)(--queue_n) * sizeof *queue);
}

void LightBakeEdit_Frame(void) {
    if (!queue_n) return;
    if (world != ed.world || Play_IsPlaying() || !ed.models) { LightBakeEdit_Cancel(); return; }
    CLightVolume *v = volume_of(queue[0]);
    if (!v) { next(); return; }
    if (!bake) {
        began = GetTime();
        bake = LightBake_Start(ed.world, ed.models, ed.terrain, queue[0]);
        if (!bake) { next(); return; }
        done = 0;
    }
    done = LightBake_Step(bake, 25);
    if (done < 1) return;
    char scene[128], rel[sizeof v->data];
    snprintf(scene, sizeof scene, "%s", GetFileNameWithoutExt(Project_GetString(&ed.project, "main_scene", "scene")));
    MakeDirectory(Project_Path(&ed.project, "assets/baked"));
    snprintf(rel, sizeof rel, "assets/baked/%.60s_%08x%s", scene, Scene_Id(ed.world, queue[0]), LIGHT_VOLUME_EXT);
    if (LightBake_Finish(bake, Project_Path(&ed.project, rel))) {
        if (strcmp(v->data, rel) != 0) {
            CLightVolume before = *v;
            memset(v->data, 0, sizeof v->data);
            snprintf(v->data, sizeof v->data, "%s", rel);
            History_Begin("Bake light");
            History_Values(queue[0], World_FindComponent(ed.world, "LightVolume"), &before, v, sizeof *v);
            History_End();
            Editor_MarkDirty();
        }
        Log_Info("Baked %s: %d triangles, %.1f seconds", rel, LightBake_Triangles(bake), GetTime() - began);
    }
    next();
}

static bool drawer(struct nk_context *ctx, Entity entity, void *data) {
    const CLightVolume *v = data;
    char text[96];
    int n[3], at = -1;
    const CWorldTransform *wt = World_GetRaw(ed.world, entity, ed.ids.world_transform);
    Matrix m = wt ? wt->matrix : MatrixIdentity();
    int points = LightVolume_Points(v, &m, n);
    for (int i = 0; i < queue_n && world == ed.world; i++) if (queue[i] == entity) at = i;
    nk_layout_row_dynamic(ctx, 20, 1);
    if (at == 0) snprintf(text, sizeof text, "Baking: %d%%", (int)(done * 100));
    else if (at > 0) snprintf(text, sizeof text, "Waiting to be baked");
    else snprintf(text, sizeof text, "%d x %d x %d = %d points%s", n[0], n[1], n[2], points, v->data[0] ? "" : ", not baked yet");
    nk_label_colored(ctx, text, NK_TEXT_LEFT, Pal()->overlay1);
    nk_layout_row_dynamic(ctx, 26, 2);
    if (at >= 0) {
        if (nk_button_label(ctx, "Cancel")) LightBakeEdit_Cancel();
        return false;
    }
    if (Play_IsPlaying()) return false;
    if (nk_button_label(ctx, "Bake")) ask(entity);
    if (nk_button_label(ctx, "Bake all")) {
        ComponentId id = World_FindComponent(ed.world, "LightVolume");
        for (Query q = World_Query(ed.world, &id, 1); Query_Next(&q);) ask(q.entity);
    }
    return false;
}

void LightBakeEdit_Register(void) { Inspector_AddComponentDrawer("LightVolume", drawer); }
