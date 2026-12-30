// SplineMeshes_Update (splinemesh.h): the meshes built along splines, handed to the model cache
#include "engine/splinemesh.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include "engine/physics.h"
#include "engine/terrain.h"
#include "engine/log.h"
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void SplineMesh_PathOf(const World *world, Entity entity, char *out, size_t size) {
    uint32_t id = Scene_Id(world, entity);
    snprintf(out, size, "gen:spline/%u", id ? id : (unsigned)entity);
}

typedef struct { const Terrain *terrain; } Ground;

static float ground_height(float x, float z, void *user) {
    const Ground *g = user;
    return g && g->terrain ? Terrain_HeightAt(g->terrain, x, z) : 0;
}

// A model's meshes as a piece to build from. The arrays are the model's own: valid while it is.
typedef struct { SplinePiece piece; SplinePiecePart *parts; Model model; bool have; int materials; } Source;

static void source_load(Source *s, ModelCache *models, const char *path) {
    memset(s, 0, sizeof *s);
    if (!path[0]) return;
    const Model *m = ModelCache_Get(models, path);
    if (!m || m->meshCount <= 0) return;
    s->parts = calloc((size_t)m->meshCount, sizeof *s->parts);
    if (!s->parts) return;
    int n = 0;
    for (int i = 0; i < m->meshCount; i++) {
        const Mesh *mesh = &m->meshes[i];
        if (!mesh->vertices || mesh->vertexCount <= 0) continue;
        s->parts[n++] = (SplinePiecePart){ m->meshMaterial ? m->meshMaterial[i] : 0, mesh->vertexCount, mesh->vertices, mesh->normals,
                                           mesh->texcoords, mesh->indices, mesh->triangleCount };
        if (m->meshMaterial && m->meshMaterial[i] + 1 > s->materials) s->materials = m->meshMaterial[i] + 1;
    }
    s->piece = (SplinePiece){ s->parts, n };
    s->model = *m;
    s->have = n > 0;
}

static void source_free(Source *s) { free(s->parts); memset(s, 0, sizeof *s); }

// raylib's Model from the built triangles. Materials are fresh defaults, or copies of the model's own when a piece gave the
// geometry (their textures are borrowed from it).
static bool make_model(const SplineGeo *geo, const Source *piece, const Source *point, Model *out) {
    *out = (Model){ 0 };
    int materials = 1;
    for (int i = 0; i < geo->part_count; i++) if (geo->parts[i].material + 1 > materials) materials = geo->parts[i].material + 1;
    out->transform = MatrixIdentity();
    out->meshCount = geo->part_count;
    out->meshes = MemAlloc((unsigned)(sizeof(Mesh) * (size_t)geo->part_count));
    out->meshMaterial = MemAlloc((unsigned)(sizeof(int) * (size_t)geo->part_count));
    out->materialCount = materials;
    out->materials = MemAlloc((unsigned)(sizeof(Material) * (size_t)materials));
    if (!out->meshes || !out->meshMaterial || !out->materials) {
        MemFree(out->meshes); MemFree(out->meshMaterial); MemFree(out->materials);
        *out = (Model){ 0 };
        return false;
    }
    const Model *from = piece->have ? &piece->model : point->have ? &point->model : NULL;
    for (int i = 0; i < materials; i++) {
        if (from && i < from->materialCount) {                       // a copy of the piece's: its textures stay the piece's
            Material m = from->materials[i];
            m.maps = MemAlloc((unsigned)(sizeof(MaterialMap) * 12));
            if (m.maps) memcpy(m.maps, from->materials[i].maps, sizeof(MaterialMap) * 12);
            else m = LoadMaterialDefault();
            out->materials[i] = m;
        } else {
            out->materials[i] = LoadMaterialDefault();
        }
    }
    for (int i = 0; i < geo->part_count; i++) {
        const SplineGeoPart *p = &geo->parts[i];
        Mesh *mesh = &out->meshes[i];
        memset(mesh, 0, sizeof *mesh);
        mesh->vertexCount = p->vertex_count;
        mesh->triangleCount = p->vertex_count / 3;
        mesh->vertices = MemAlloc((unsigned)((size_t)p->vertex_count * 3 * sizeof(float)));
        mesh->normals = MemAlloc((unsigned)((size_t)p->vertex_count * 3 * sizeof(float)));
        mesh->texcoords = MemAlloc((unsigned)((size_t)p->vertex_count * 2 * sizeof(float)));
        if (mesh->vertices) memcpy(mesh->vertices, p->positions, (size_t)p->vertex_count * 3 * sizeof(float));
        if (mesh->normals) memcpy(mesh->normals, p->normals, (size_t)p->vertex_count * 3 * sizeof(float));
        if (mesh->texcoords) memcpy(mesh->texcoords, p->uvs, (size_t)p->vertex_count * 2 * sizeof(float));
        UploadMesh(mesh, false);
        out->meshMaterial[i] = p->material;
    }
    return true;
}

// A cheap look at the ground under a draped curve, so editing the terrain remakes the mesh
static uint32_t ground_stamp(const CSpline *s, const CSplineMesh *m, Matrix world, const Terrain *terrain) {
    if (!m->drape || !terrain || s->count < 1) return 0;
    uint32_t h = 2166136261u;
    SplineLine line;
    if (!SplineLine_Build(&line, s, 2.0f)) return 0;
    int steps = (int)(line.length / 2.0f) + 1;
    if (steps > 400) steps = 400;
    for (int i = 0; i <= steps; i++) {
        Vector3 p, d;
        SplineLine_At(&line, line.length * (float)i / (float)steps, &p, &d);
        p = Vector3Transform(p, world);
        float y = Terrain_HeightAt(terrain, p.x, p.z);
        uint32_t bits;
        memcpy(&bits, &y, sizeof bits);
        h = (h ^ bits) * 16777619u;
    }
    SplineLine_Free(&line);
    return h;
}

int SplineMeshes_Update(World *world, ModelCache *models, const Terrain *terrain) {
    if (!world || !models || !ModelCache_Gpu(models)) return 0;
    ComponentId spline_id = World_FindComponent(world, "Spline"), mesh_id = World_FindComponent(world, "SplineMesh");
    if (spline_id == COMPONENT_NONE || mesh_id == COMPONENT_NONE || World_ComponentCount(world, mesh_id) == 0) return 0;
    ComponentId model_id = World_RegisterComponent(world, &CModelType), col_id = World_RegisterComponent(world, &CColliderType);
    ComponentId ids[] = { spline_id, mesh_id };
    uint32_t cap = World_ComponentCount(world, mesh_id), n = 0;
    Entity *list = malloc((size_t)(cap ? cap : 1) * sizeof *list);
    if (!list) return 0;
    for (Query q = World_Query(world, ids, 2); Query_Next(&q);) if (n < cap) list[n++] = q.entity;
    int built = 0;
    for (uint32_t i = 0; i < n; i++) {
        Entity e = list[i];
        const CSpline *sp = World_GetRaw(world, e, spline_id);
        CSplineMesh *sm = World_GetRaw(world, e, mesh_id);
        if (!sp || !sm) continue;
        char path[64];
        SplineMesh_PathOf(world, e, path, sizeof path);

        CModel *model = World_GetRaw(world, e, model_id);
        if (!model) {
            if (!(model = World_AddRaw(world, e, model_id))) continue;
            Reflect_SetDefaults(&CModelType, model);
            model->tint = WHITE;
        }
        if (strcmp(model->path, path) != 0) snprintf(model->path, sizeof model->path, "%s", path);
        if (sm->collider == SPLINE_COLLIDER_MESH && !World_Has(world, e, col_id)) {
            CCollider *c = World_AddRaw(world, e, col_id);
            if (c) { Reflect_SetDefaults(&CColliderType, c); c->shape = PHYS_SHAPE_MESH; }
        }

        Matrix world_matrix = Scene_WorldMatrix(world, e);
        uint32_t hash = Spline_Hash(sp) * 31u + SplineMesh_Hash(sm);
        hash = hash * 31u + ModelCache_Loads(models, sm->piece) * 7u + ModelCache_Loads(models, sm->point_piece);
        hash = hash * 31u + ground_stamp(sp, sm, world_matrix, terrain);
        if (hash == 0) hash = 1;
        if (sm->built == hash && ModelCache_Loads(models, path) > 0) continue;

        Source piece, point;
        bool piece_kind = sm->kind == SPLINE_MESH_BEND || sm->kind == SPLINE_MESH_REPEAT;
        source_load(&piece, models, piece_kind ? sm->piece : "");
        source_load(&point, models, sm->point_piece);
        Ground ground = { terrain };
        SplineBuildContext ctx = { piece.have ? &piece.piece : NULL, point.have ? &point.piece : NULL, world_matrix, ground_height, &ground };
        SplineGeo geo;
        if (SplineGeo_Build(sp, sm, &ctx, &geo)) {
            Model out;
            if (geo.part_count > 0 && make_model(&geo, &piece, &point, &out)) ModelCache_SetGenerated(models, path, &out);
            else ModelCache_SetGenerated(models, path, NULL);
            sm->built = hash;
            built++;
        } else {
            Log_Error("SplineMesh: out of memory building %s", Scene_Name(world, e));
        }
        SplineGeo_Free(&geo);
        source_free(&piece);
        source_free(&point);
    }
    free(list);
    return built;
}
