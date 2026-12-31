// The voxel tool: dig and build a VoxelWorld in the viewport. Left mouse applies the brush; each
// press-to-release is one undo step. The edits are kept in the world's .voxels file (made on first use).
#include "app/editor.h"
#include "ui/nk_palette.h"
#include "engine/draw3d.h"
#include "engine/project.h"
#include "engine/savefile.h"
#include "engine/voxelworld.h"
#include "undo/command.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static VoxelToolSettings set = { .mode = VOXEL_TOOL_DIG, .radius = 3.0f, .material = 1 };
static bool   stroking, has_hit;
static Vector3 hit;
static double  last_apply;
static ChunkMap *stroke_map;
static Entity    stroke_entity;

VoxelToolSettings *VoxelTool_Settings(void) { return &set; }

void VoxelTool_ResetStroke(void) {
    if (stroking && stroke_map && stroke_map == VoxelWorld_Map(stroke_entity)) VoxelUndo_Free(ChunkMap_EndEdit(stroke_map));
    stroking = false;
    stroke_map = NULL;
}

// The world to edit: the selected entity's, else the first one in the scene
Entity VoxelTool_Target(void) {
    if (!ed.world) return ENTITY_NULL;
    ComponentId id = World_FindComponent(ed.world, "VoxelWorld");
    if (id == COMPONENT_NONE) return ENTITY_NULL;
    Entity sel = Selection_Primary();
    if (sel != ENTITY_NULL && World_GetRaw(ed.world, sel, id)) return sel;
    for (Query q = World_Query(ed.world, &id, 1); Query_Next(&q);) return q.entity;
    return ENTITY_NULL;
}

const char *VoxelTool_Hint(void) {
    return set.mode == VOXEL_TOOL_DIG ? "Left: dig   Middle: pan" : "Left: build   Middle: pan";
}

// ---------- Undo ----------

typedef struct { Entity entity; VoxelUndo *undo; } VoxelStep;

static bool step_redo(void *d) {
    VoxelStep *s = d;
    ChunkMap *map = VoxelWorld_Map(s->entity);
    if (!map) return false;
    ChunkMap_Redo(map, s->undo);
    VoxelWorld_SaveEdits(ed.world, s->entity);
    return true;
}
static void step_undo(void *d) {
    VoxelStep *s = d;
    ChunkMap *map = VoxelWorld_Map(s->entity);
    if (!map) return;
    ChunkMap_Undo(map, s->undo);
    VoxelWorld_SaveEdits(ed.world, s->entity);
}
static void step_free(void *d) { VoxelUndo_Free(((VoxelStep *)d)->undo); }
static long long step_bytes(const void *d) { return VoxelUndo_Bytes(((const VoxelStep *)d)->undo); }
static const CommandType voxel_cmd = { "Voxels", NULL, step_redo, step_undo, NULL, step_free, step_bytes };

// A world with no file for its edits gets one, named after the entity, so that what is dug is kept
static void ensure_edits_file(Entity entity) {
    ComponentId id = World_FindComponent(ed.world, "VoxelWorld");
    CVoxelWorld *c = World_GetRaw(ed.world, entity, id);
    if (!c || c->edits[0]) return;
    SaveFile_MakeFolder(Project_Path(&ed.project, "voxels"));
    char name[64];
    snprintf(name, sizeof name, "%s", Scene_Name(ed.world, entity));
    for (char *p = name; *p; p++) if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9'))) *p = '_';
    snprintf(c->edits, sizeof c->edits, "voxels/%s.voxels", name[0] ? name : "world");
}

static void finish_stroke(void) {
    VoxelUndo *u = ChunkMap_EndEdit(stroke_map);
    stroking = false;
    if (!u) return;
    if (VoxelUndo_Count(u) == 0) { VoxelUndo_Free(u); return; }
    VoxelStep s = { stroke_entity, u };
    Command_Record(&voxel_cmd, &s, sizeof s, false);
    VoxelWorld_SaveEdits(ed.world, stroke_entity);
    Editor_MarkDirty();
}

void VoxelTool_Frame(float dt) {
    (void)dt;
    has_hit = false;
    Entity target = VoxelTool_Target();
    if (!ed.world || target == ENTITY_NULL || Play_IsPlaying()) { if (stroking) VoxelTool_ResetStroke(); return; }
    if (Viewport_Hovered() && !Viewport_Flying()) {
        Ray ray = Viewport_MouseRay();
        has_hit = VoxelWorld_Raycast(ed.world, target, ray.position, ray.direction, 2000.0f, &hit);
        if (has_hit && set.mode == VOXEL_TOOL_BUILD) {       // built a little out of the ground, towards the camera
            Vector3 back = Vector3Normalize(Vector3Negate(ray.direction));
            hit = Vector3Add(hit, Vector3Scale(back, set.radius * 0.3f));
        }
    }
    ChunkMap *map = VoxelWorld_Map(target);
    if (!map) return;
    if (stroking && map != stroke_map) { stroking = false; stroke_map = NULL; }   // the world was rebuilt under the stroke
    if (!stroking && has_hit && IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) {
        ensure_edits_file(target);
        stroke_map = map; stroke_entity = target;
        ChunkMap_BeginEdit(map);
        stroking = true;
        last_apply = -1;
    }
    if (stroking) {
        double now = GetTime();
        if (has_hit && IsMouseButtonDown(MOUSE_BUTTON_LEFT) && now - last_apply > (set.mode == VOXEL_TOOL_BUILD ? 0.15 : 0.06)) {
            last_apply = now;
            if (set.mode == VOXEL_TOOL_DIG) VoxelWorld_Dig(ed.world, target, hit.x, hit.y, hit.z, set.radius);
            else VoxelWorld_Build(ed.world, target, hit.x, hit.y, hit.z, set.radius, set.material);
        }
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) finish_stroke();
    }
}

static void ring3(Vector3 c, float r, Color col, int axis) {
    const int N = 48;
    Vector3 prev = { 0 };
    for (int i = 0; i <= N; i++) {
        float a = (float)i / N * 2.0f * PI, u = cosf(a) * r, v = sinf(a) * r;
        Vector3 p = axis == 0 ? (Vector3){ c.x, c.y + u, c.z + v } : axis == 1 ? (Vector3){ c.x + u, c.y, c.z + v } : (Vector3){ c.x + u, c.y + v, c.z };
        if (i > 0) Draw3D_Line(prev, p, col);
        prev = p;
    }
}

void VoxelTool_Draw3D(void) {
    if (!has_hit) return;
    Color c = set.mode == VOXEL_TOOL_DIG ? Pal_Raylib(Pal()->orange) : Pal_Raylib(Pal()->green);
    for (int axis = 0; axis < 3; axis++) ring3(hit, set.radius, c, axis);
}
