// The Lua Mesh table (mesh_lua.h). A mesh is a userdata holding an EditMesh; vertex and face
// numbers count from 1, as Lua does.
#include "scripting/mesh_lua.h"
#include "scripting/script_internal.h"
#include "engine/editmesh.h"
#include "engine/scene.h"
#include "engine/scene_render.h"
#include "engine/log.h"
#include "engine/savefile.h"
#include "runtime/level_save.h"
#include "cJSON.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MESH_META "EndBullet.Mesh"
#define MAX_SHOWN 64

typedef struct { EditMesh *m; int id; } LuaMesh;

static struct ModelCache *models;
static char root_dir[512];
static int next_id = 1;
static char shown[MAX_SHOWN][1100];       // live meshes scripts made (full paths)
static int shown_id[MAX_SHOWN];
static int shown_count;

// ---------- Arguments ----------

static LuaMesh *check(lua_State *L, int idx) {
    LuaMesh *u = luaL_checkudata(L, idx, MESH_META);
    if (!u->m) luaL_error(L, "the mesh was freed");
    return u;
}

static LuaMesh *push_mesh(lua_State *L, EditMesh *mesh) {
    if (!mesh) { lua_pushnil(L); return NULL; }
    LuaMesh *u = lua_newuserdatauv(L, sizeof *u, 0);
    u->m = mesh;
    u->id = next_id++;
    luaL_setmetatable(L, MESH_META);
    return u;
}

static int check_vertex(lua_State *L, const EditMesh *mesh, int idx) {
    lua_Integer v = luaL_checkinteger(L, idx);
    if (v < 1 || v > mesh->vert_count) luaL_error(L, "vertex %d: the mesh has %d", (int)v, mesh->vert_count);
    return (int)v - 1;
}

static int check_face(lua_State *L, const EditMesh *mesh, int idx) {
    lua_Integer f = luaL_checkinteger(L, idx);
    if (f < 1 || f > mesh->face_count) luaL_error(L, "face %d: the mesh has %d", (int)f, mesh->face_count);
    return (int)f - 1;
}

// A list of faces: nil (all of them), one number or a table of numbers. Returns a malloc'd
// array of 0-based indices (freed by the caller); count through *n.
static int *face_list(lua_State *L, const EditMesh *mesh, int idx, int *n) {
    int *out;
    if (lua_isnoneornil(L, idx)) {
        out = malloc(((size_t)mesh->face_count + 1) * sizeof *out);
        if (!out) luaL_error(L, "out of memory");
        for (int f = 0; f < mesh->face_count; f++) out[f] = f;
        *n = mesh->face_count;
        return out;
    }
    if (lua_isinteger(L, idx)) {
        out = malloc(sizeof *out);
        if (!out) luaL_error(L, "out of memory");
        out[0] = check_face(L, mesh, idx);
        *n = 1;
        return out;
    }
    luaL_checktype(L, idx, LUA_TTABLE);
    int len = (int)luaL_len(L, idx);
    out = malloc(((size_t)len + 1) * sizeof *out);
    if (!out) luaL_error(L, "out of memory");
    int k = 0;
    for (int i = 1; i <= len; i++) {
        lua_geti(L, idx, i);
        lua_Integer f = lua_tointeger(L, -1);
        lua_pop(L, 1);
        if (f >= 1 && f <= mesh->face_count) out[k++] = (int)f - 1;
    }
    *n = k;
    return out;
}

// A path under the root: relative, no "..", with the .emesh extension (for writing)
static const char *safe_path(lua_State *L, const char *rel, bool for_writing, char *out, size_t size) {
    if (!rel[0] || rel[0] == '/' || rel[0] == '\\' || (rel[0] && rel[1] == ':') || strstr(rel, ".."))
        luaL_error(L, "'%s': give a path inside the project, such as assets/meshes/rock.emesh", rel);
    size_t len = strlen(rel), ext = strlen(EDITMESH_EXT);
    if (for_writing && (len <= ext || strcmp(rel + len - ext, EDITMESH_EXT) != 0))
        luaL_error(L, "'%s': mesh files end in " EDITMESH_EXT, rel);
    if (root_dir[0]) snprintf(out, size, "%s/%s", root_dir, rel);
    else snprintf(out, size, "%s", rel);
    return out;
}

// ---------- Making meshes ----------

static int l_new(lua_State *L) {
    EditMesh *mesh = EditMesh_New();
    if (!mesh) return luaL_error(L, "out of memory");
    push_mesh(L, mesh);
    return 1;
}

static int l_shape(lua_State *L) {
    const char *name = luaL_checkstring(L, 1);
    const EditMeshShape *s = EditMesh_FindShape(name);
    if (!s) return luaL_error(L, "no shape called '%s' (Mesh.Shapes() lists them)", name);
    float p[EDITMESH_SHAPE_PARAMS];
    memcpy(p, s->defaults, sizeof p);
    if (lua_istable(L, 2)) {
        for (int i = 0; i < EDITMESH_SHAPE_PARAMS && s->param_names[i]; i++) {
            lua_geti(L, 2, i + 1);                               // by position ...
            if (lua_isnumber(L, -1)) p[i] = (float)lua_tonumber(L, -1);
            lua_pop(L, 1);
            lua_getfield(L, 2, s->param_names[i]);               // ... or by name
            if (lua_isnumber(L, -1)) p[i] = (float)lua_tonumber(L, -1);
            lua_pop(L, 1);
            p[i] = Clamp(p[i], s->min[i], s->max[i]);
        }
    }
    push_mesh(L, EditMesh_MakeShape(s->name, p));
    return 1;
}

static int l_shapes(lua_State *L) {
    lua_newtable(L);
    for (int i = 0; i < EditMesh_ShapeCount(); i++) { lua_pushstring(L, EditMesh_ShapeAt(i)->name); lua_rawseti(L, -2, i + 1); }
    return 1;
}

static int l_from_outline(lua_State *L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    float h = (float)luaL_optnumber(L, 2, 0);
    int n = (int)luaL_len(L, 1);
    if (n < 3) return luaL_error(L, "an outline needs 3 points or more");
    Vector2 *pts = malloc((size_t)n * sizeof *pts);
    if (!pts) return luaL_error(L, "out of memory");
    for (int i = 0; i < n; i++) {
        lua_geti(L, 1, i + 1);
        pts[i] = Script_CheckVector2(L, -1);
        lua_pop(L, 1);
    }
    EditMesh *mesh = EditMesh_FromOutline(pts, n, h);
    free(pts);
    push_mesh(L, mesh);
    return 1;
}

static int l_load(lua_State *L) {
    char full[1100];
    safe_path(L, luaL_checkstring(L, 1), false, full, sizeof full);
    EditMesh *mesh = EditMesh_Load(full);
    if (!mesh) { lua_pushnil(L); lua_pushfstring(L, "could not read %s", lua_tostring(L, 1)); return 2; }
    push_mesh(L, mesh);
    return 1;
}

// ---------- Data ----------

static int m_gc(lua_State *L) {
    LuaMesh *u = luaL_checkudata(L, 1, MESH_META);
    EditMesh_Free(u->m);
    u->m = NULL;
    return 0;
}

static int m_tostring(lua_State *L) {
    LuaMesh *u = luaL_checkudata(L, 1, MESH_META);
    if (!u->m) lua_pushliteral(L, "Mesh (freed)");
    else lua_pushfstring(L, "Mesh (%d vertices, %d faces)", u->m->vert_count, u->m->face_count);
    return 1;
}

static int m_vertex_count(lua_State *L) { lua_pushinteger(L, check(L, 1)->m->vert_count); return 1; }
static int m_face_count(lua_State *L) { lua_pushinteger(L, check(L, 1)->m->face_count); return 1; }

static int m_add_vertex(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    int v = EditMesh_AddVertex(mesh, Script_CheckVector3(L, 2));
    if (v < 0) return luaL_error(L, "out of memory");
    lua_pushinteger(L, v + 1);
    return 1;
}

static int m_vertex(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    Script_PushVector3(L, mesh->verts[check_vertex(L, mesh, 2)]);
    return 1;
}

static int m_set_vertex(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    int v = check_vertex(L, mesh, 2);
    mesh->verts[v] = Script_CheckVector3(L, 3);
    mesh->version++;
    return 0;
}

static int m_add_face(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    luaL_checktype(L, 2, LUA_TTABLE);
    int n = (int)luaL_len(L, 2);
    if (n < 3) return luaL_error(L, "a face needs 3 vertices or more");
    int *v = malloc((size_t)n * sizeof *v);
    if (!v) return luaL_error(L, "out of memory");
    for (int i = 0; i < n; i++) {
        lua_geti(L, 2, i + 1);
        lua_Integer x = lua_tointeger(L, -1);
        lua_pop(L, 1);
        if (x < 1 || x > mesh->vert_count) { free(v); return luaL_error(L, "face corner %d: no vertex %d", i + 1, (int)x); }
        v[i] = (int)x - 1;
    }
    int f = EditMesh_AddFace(mesh, v, n);
    free(v);
    if (f < 0) return luaL_error(L, "out of memory");
    lua_pushinteger(L, f + 1);
    return 1;
}

static int m_face(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    int f = check_face(L, mesh, 2);
    lua_createtable(L, mesh->faces[f].count, 0);
    for (int i = 0; i < mesh->faces[f].count; i++) { lua_pushinteger(L, EditMesh_FaceVertex(mesh, f, i) + 1); lua_rawseti(L, -2, i + 1); }
    return 1;
}

static int m_face_normal(lua_State *L) { EditMesh *mesh = check(L, 1)->m; Script_PushVector3(L, EditMesh_FaceNormal(mesh, check_face(L, mesh, 2))); return 1; }
static int m_face_center(lua_State *L) { EditMesh *mesh = check(L, 1)->m; Script_PushVector3(L, EditMesh_FaceCenter(mesh, check_face(L, mesh, 2))); return 1; }

static int m_bounds(lua_State *L) {
    BoundingBox b = EditMesh_Bounds(check(L, 1)->m);
    Script_PushVector3(L, b.min);
    Script_PushVector3(L, b.max);
    return 2;
}

static int m_copy(lua_State *L) {
    EditMesh *c = EditMesh_Copy(check(L, 1)->m);
    if (!c) return luaL_error(L, "out of memory");
    push_mesh(L, c);
    return 1;
}

// ---------- Look ----------

static int m_set_color(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    Color c = Script_CheckColor(L, 3);
    int n, *f = face_list(L, mesh, 2, &n);
    EditMesh_SetFaceColor(mesh, f, n, c);
    free(f);
    return 0;
}

static int m_set_material(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    lua_Integer slot = luaL_checkinteger(L, 3);
    if (slot < 0 || slot > 31) return luaL_error(L, "material slots are 0 to 31");
    int n, *f = face_list(L, mesh, 2, &n);
    EditMesh_SetFaceMaterial(mesh, f, n, (int)slot);
    free(f);
    return 0;
}

static int m_set_smooth(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    lua_Integer group = luaL_optinteger(L, 3, 1);
    int n, *f = face_list(L, mesh, 2, &n);
    EditMesh_SetFaceSmooth(mesh, f, n, (int)group);
    free(f);
    return 0;
}

static int m_set_vertex_color(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    EditMesh_SetVertexColor(mesh, check_vertex(L, mesh, 2), Script_CheckColor(L, 3));
    return 0;
}

static int m_vertex_color(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    Script_PushColor(L, EditMesh_VertexColor(mesh, check_vertex(L, mesh, 2)));
    return 1;
}

static int m_unwrap(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    const char *how = luaL_optstring(L, 3, "box");
    EditMeshUnwrap mode = strcmp(how, "planar") == 0 ? EDITMESH_UNWRAP_PLANAR : EDITMESH_UNWRAP_BOX;
    if (mode == EDITMESH_UNWRAP_BOX && strcmp(how, "box") != 0) return luaL_error(L, "unwrap \"planar\" or \"box\", not '%s'", how);
    int n, *f = face_list(L, mesh, 2, &n);
    EditMesh_UnwrapFaces(mesh, f, n, mode);
    free(f);
    return 0;
}

static int m_uv(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    int f = check_face(L, mesh, 2);
    lua_Integer c = luaL_checkinteger(L, 3);
    if (c < 1 || c > mesh->faces[f].count) return luaL_error(L, "face %d has %d corners", f + 1, mesh->faces[f].count);
    Script_PushVector2(L, EditMesh_CornerUV(mesh, f, (int)c - 1));
    return 1;
}

static int m_set_uv(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    int f = check_face(L, mesh, 2);
    lua_Integer c = luaL_checkinteger(L, 3);
    if (c < 1 || c > mesh->faces[f].count) return luaL_error(L, "face %d has %d corners", f + 1, mesh->faces[f].count);
    EditMesh_SetCornerUV(mesh, f, (int)c - 1, Script_CheckVector2(L, 4));
    return 0;
}

// ---------- Operations ----------

static int faces_and_number(lua_State *L, bool (*fn)(EditMesh *, const int *, int, float), float def) {
    EditMesh *mesh = check(L, 1)->m;
    float x = (float)luaL_optnumber(L, 3, def);
    int n, *f = face_list(L, mesh, 2, &n);
    bool ok = fn(mesh, f, n, x);
    free(f);
    lua_pushboolean(L, ok);
    return 1;
}

static int faces_only(lua_State *L, bool (*fn)(EditMesh *, const int *, int)) {
    EditMesh *mesh = check(L, 1)->m;
    int n, *f = face_list(L, mesh, 2, &n);
    bool ok = fn(mesh, f, n);
    free(f);
    lua_pushboolean(L, ok);
    return 1;
}

static int m_extrude(lua_State *L) { return faces_and_number(L, EditMesh_ExtrudeFaces, 0.5f); }
static int m_inset(lua_State *L) { return faces_and_number(L, EditMesh_InsetFaces, 0.1f); }
static int m_subdivide(lua_State *L) { return faces_only(L, EditMesh_SubdivideFaces); }
static int m_flip(lua_State *L) { return faces_only(L, EditMesh_FlipFaces); }
static int m_delete_faces(lua_State *L) { return faces_only(L, EditMesh_DeleteFaces); }
static int m_detach(lua_State *L) { return faces_only(L, EditMesh_DetachFaces); }

static int m_bevel(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    luaL_checktype(L, 2, LUA_TTABLE);
    float amount = (float)luaL_optnumber(L, 3, 0.1f);
    int n = (int)luaL_len(L, 2);
    EMEdge *e = malloc(((size_t)n + 1) * sizeof *e);
    if (!e) return luaL_error(L, "out of memory");
    int k = 0;
    for (int i = 1; i <= n; i++) {
        lua_geti(L, 2, i);
        if (lua_istable(L, -1)) {
            lua_geti(L, -1, 1); lua_geti(L, -2, 2);
            lua_Integer a = lua_tointeger(L, -2), b = lua_tointeger(L, -1);
            lua_pop(L, 2);
            if (a >= 1 && b >= 1 && a <= mesh->vert_count && b <= mesh->vert_count) e[k++] = EMEdge_Make((int)a - 1, (int)b - 1);
        }
        lua_pop(L, 1);
    }
    bool ok = EditMesh_BevelEdges(mesh, e, k, amount);
    free(e);
    lua_pushboolean(L, ok);
    return 1;
}

static int m_weld(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    lua_pushinteger(L, EditMesh_Weld(mesh, NULL, 0, (float)luaL_optnumber(L, 2, 0.001)));
    return 1;
}

static void transform_all(EditMesh *mesh, Matrix t) {
    for (int v = 0; v < mesh->vert_count; v++) mesh->verts[v] = Vector3Transform(mesh->verts[v], t);
    if (MatrixDeterminant(t) < 0) {                           // mirrored: keep the faces facing out
        int *all = malloc(((size_t)mesh->face_count + 1) * sizeof *all);
        if (all) { for (int f = 0; f < mesh->face_count; f++) all[f] = f; EditMesh_FlipFaces(mesh, all, mesh->face_count); free(all); }
    }
    mesh->version++;
}

static int m_move(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    Vector3 d = Script_CheckVector3(L, 2);
    transform_all(mesh, MatrixTranslate(d.x, d.y, d.z));
    lua_settop(L, 1);
    return 1;
}

static int m_scale(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    Vector3 s;
    if (lua_isnumber(L, 2)) { float k = (float)lua_tonumber(L, 2); s = (Vector3){ k, k, k }; }
    else s = Script_CheckVector3(L, 2);
    transform_all(mesh, MatrixScale(s.x, s.y, s.z));
    lua_settop(L, 1);
    return 1;
}

static int m_rotate(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    Vector3 axis = Script_CheckVector3(L, 2);
    float deg = (float)luaL_checknumber(L, 3);
    if (Vector3LengthSqr(axis) < 1e-12f) return luaL_error(L, "rotate round an axis, such as vector3(0, 1, 0)");
    transform_all(mesh, MatrixRotate(Vector3Normalize(axis), deg * DEG2RAD));
    lua_settop(L, 1);
    return 1;
}

// b's placement for booleans and Append: an offset vector, or nothing
static Matrix placement(lua_State *L, int idx) {
    if (lua_isnoneornil(L, idx)) return MatrixIdentity();
    Vector3 d = Script_CheckVector3(L, idx);
    return MatrixTranslate(d.x, d.y, d.z);
}

static int boolean(lua_State *L, EditMeshBoolean op) {
    EditMesh *a = check(L, 1)->m, *b = check(L, 2)->m;
    EditMesh *r = EditMesh_Boolean(a, b, placement(L, 3), op);
    if (!r) return luaL_error(L, "out of memory");
    push_mesh(L, r);
    return 1;
}
static int m_union(lua_State *L) { return boolean(L, EDITMESH_UNION); }
static int m_subtract(lua_State *L) { return boolean(L, EDITMESH_SUBTRACT); }
static int m_intersect(lua_State *L) { return boolean(L, EDITMESH_INTERSECT); }

static int m_append(lua_State *L) {
    EditMesh *a = check(L, 1)->m, *b = check(L, 2)->m;
    if (a == b) { EditMesh *c = EditMesh_Copy(b); EditMesh_Append(a, c, placement(L, 3)); EditMesh_Free(c); }
    else EditMesh_Append(a, b, placement(L, 3));
    lua_settop(L, 1);
    return 1;
}

static int m_brush(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    luaL_checktype(L, 2, LUA_TTABLE);
    static const char *const modes[] = { "raise", "lower", "smooth", "flatten", "pinch", "paint", NULL };
    EditMeshBrush b = { 0, { 0 }, { 0, 1, 0 }, 1, 0.1f, 0.5f, { 255, 255, 255, 255 } };
    lua_getfield(L, 2, "mode");
    const char *mode = luaL_optstring(L, -1, "raise");
    b.mode = -1;
    for (int i = 0; modes[i]; i++) if (strcmp(modes[i], mode) == 0) b.mode = i;
    if (b.mode < 0) return luaL_error(L, "no brush called '%s' (raise, lower, smooth, flatten, pinch, paint)", mode);
    lua_pop(L, 1);
    lua_getfield(L, 2, "center");
    b.center = Script_CheckVector3(L, -1);
    lua_pop(L, 1);
    if (lua_getfield(L, 2, "normal") != LUA_TNIL) b.normal = Script_CheckVector3(L, -1);
    lua_pop(L, 1);
    if (lua_getfield(L, 2, "radius") != LUA_TNIL) b.radius = (float)luaL_checknumber(L, -1);
    lua_pop(L, 1);
    if (lua_getfield(L, 2, "strength") != LUA_TNIL) b.strength = (float)luaL_checknumber(L, -1);
    lua_pop(L, 1);
    if (lua_getfield(L, 2, "hardness") != LUA_TNIL) b.hardness = (float)luaL_checknumber(L, -1);
    lua_pop(L, 1);
    if (lua_getfield(L, 2, "color") != LUA_TNIL) b.color = Script_CheckColor(L, -1);
    lua_pop(L, 1);
    lua_pushinteger(L, EditMesh_Brush(mesh, &b));
    return 1;
}

static int m_raycast(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    Ray r = Script_CheckRay(L, 2);
    float d;
    int f = EditMesh_RayFace(mesh, r, &d);
    if (f < 0) { lua_pushnil(L); return 1; }
    lua_pushinteger(L, f + 1);
    lua_pushnumber(L, d);
    Script_PushVector3(L, Vector3Add(r.position, Vector3Scale(r.direction, d)));
    return 3;
}

// ---------- Out ----------

static int m_save(lua_State *L) {
    EditMesh *mesh = check(L, 1)->m;
    char full[1100];
    safe_path(L, luaL_checkstring(L, 2), true, full, sizeof full);
    char dir[1100];
    snprintf(dir, sizeof dir, "%s", full);
    char *slash = strrchr(dir, '/');
    if (slash) { *slash = '\0'; SaveFile_MakeFolder(dir); }
    bool ok = EditMesh_Save(mesh, full);
    lua_pushboolean(L, ok);
    return 1;
}

static void live_path(int id, char *rel, size_t rel_size, char *full, size_t full_size) {
    snprintf(rel, rel_size, ".script_meshes/mesh%d" EDITMESH_EXT, id);
    if (models) ModelCache_FullPath(models, rel, full, full_size);
    else if (root_dir[0]) snprintf(full, full_size, "%s/%s", root_dir, rel);
    else snprintf(full, full_size, "%s", rel);
}

static void remember_shown(const char *full, int id) {
    for (int i = 0; i < shown_count; i++) if (strcmp(shown[i], full) == 0) return;
    if (shown_count >= MAX_SHOWN) return;
    shown_id[shown_count] = id;
    snprintf(shown[shown_count++], sizeof shown[0], "%s", full);
}

// The entity draws this mesh (as it is now: call again after changing it)
static int m_show(lua_State *L) {
    LuaMesh *u = check(L, 1);
    Entity entity = Script_CheckEntity(L, 2);
    World *world = Script_ContextWorld(L);
    if (!entity || !World_IsAlive(world, entity)) return luaL_error(L, "no such entity");
    if (shown_count >= MAX_SHOWN) {
        bool known = false;
        char rel0[64];
        snprintf(rel0, sizeof rel0, ".script_meshes/mesh%d" EDITMESH_EXT, u->id);
        for (int i = 0; i < shown_count && !known; i++) known = strstr(shown[i], rel0) != NULL;
        if (!known) return luaL_error(L, "scripts can show at most %d different meshes", MAX_SHOWN);
    }
    char rel[64], full[1100];
    live_path(u->id, rel, sizeof rel, full, sizeof full);
    EditMesh_SetLive(full, u->m);
    remember_shown(full, u->id);
    SceneIds ids = Scene_Register(world);
    CModel *mc = World_GetRaw(world, entity, ids.model);
    if (!mc) {
        mc = World_AddRaw(world, entity, ids.model);
        if (!mc) return luaL_error(L, "out of memory");
        Reflect_SetDefaults(&CModelType, mc);
        mc->tint = WHITE;
    }
    snprintf(mc->path, sizeof mc->path, "%s", rel);
    if (models) ModelCache_Refresh(models, rel);
    return 0;
}

// ---------- In a saved game ----------

static void forget_shown(void) {
    for (int i = 0; i < shown_count; i++) EditMesh_SetLive(shown[i], NULL);
    shown_count = 0;
}

char *Mesh_ToText(lua_State *L, int idx, int *id) {
    const LuaMesh *u = luaL_testudata(L, idx, MESH_META);
    if (!u || !u->m) return NULL;
    cJSON *json = EditMesh_ToJSON(u->m);
    char *text = cJSON_PrintUnformatted(json);
    cJSON_Delete(json);
    *id = u->id;
    return text;
}

static EditMesh *from_text(const char *text) {
    char why[128] = "";
    cJSON *json = cJSON_Parse(text);
    EditMesh *mesh = json ? EditMesh_FromJSON(json, why, sizeof why) : NULL;
    cJSON_Delete(json);
    if (!mesh) Log_Error("Load: a mesh made by a script is damaged: %s", why);
    return mesh;
}

void Mesh_PushText(lua_State *L, const char *text, int id) {
    LuaMesh *u = push_mesh(L, from_text(text));
    if (u) u->id = id;                                     // what is drawn under that number changes when it is shown again
}

void Mesh_PushShown(lua_State *L) {
    lua_newtable(L);
    lua_pushinteger(L, next_id);
    lua_setfield(L, -2, "next");
    int n = 0;
    for (int i = 0; i < shown_count; i++) {
        const EditMesh *mesh = EditMesh_Live(shown[i]);
        if (!mesh) continue;
        cJSON *json = EditMesh_ToJSON(mesh);
        char *text = cJSON_PrintUnformatted(json);
        cJSON_Delete(json);
        if (!text) continue;
        lua_newtable(L);
        lua_pushinteger(L, shown_id[i]);
        lua_setfield(L, -2, "id");
        LevelSave_PushBytes(L, text, strlen(text));
        lua_setfield(L, -2, "mesh");
        lua_rawseti(L, -2, ++n);
        cJSON_free(text);
    }
}

void Mesh_TakeShown(lua_State *L, int idx) {
    int top = lua_gettop(L);
    idx = lua_absindex(L, idx);
    forget_shown();
    if (!lua_istable(L, idx)) return;
    lua_getfield(L, idx, "next");
    if ((int)lua_tointeger(L, -1) > next_id) next_id = (int)lua_tointeger(L, -1);      // the numbers of the saved ones are taken
    lua_settop(L, top);
    for (int i = 1; shown_count < MAX_SHOWN && lua_rawgeti(L, idx, i) == LUA_TTABLE; i++, lua_settop(L, top)) {
        lua_getfield(L, top + 1, "id");
        int id = (int)lua_tointeger(L, -1);
        lua_getfield(L, top + 1, "mesh");
        size_t size = 0;
        char *text = LevelSave_GetBytes(L, &size);
        EditMesh *mesh = text ? from_text(text) : NULL;
        free(text);
        if (!mesh) continue;
        char rel[64], full[1100];
        live_path(id, rel, sizeof rel, full, sizeof full);
        EditMesh_SetLive(full, mesh);
        EditMesh_Free(mesh);
        remember_shown(full, id);
        if (models) ModelCache_Refresh(models, rel);
    }
    lua_settop(L, top);
}

void Mesh_CloseLua(void) {
    forget_shown();
    models = NULL;
}

void Mesh_OpenLua(struct ScriptVM *vm, struct ModelCache *cache, const char *root) {
    lua_State *L = ScriptVM_Lua(vm);
    models = cache;
    snprintf(root_dir, sizeof root_dir, "%s", root ? root : "");
    static const luaL_Reg methods[] = {
        { "VertexCount", m_vertex_count }, { "FaceCount", m_face_count },
        { "AddVertex", m_add_vertex }, { "Vertex", m_vertex }, { "SetVertex", m_set_vertex },
        { "AddFace", m_add_face }, { "Face", m_face }, { "FaceNormal", m_face_normal }, { "FaceCenter", m_face_center },
        { "Bounds", m_bounds }, { "Copy", m_copy },
        { "SetColor", m_set_color }, { "SetMaterial", m_set_material }, { "SetSmooth", m_set_smooth },
        { "SetVertexColor", m_set_vertex_color }, { "VertexColor", m_vertex_color },
        { "Unwrap", m_unwrap }, { "UV", m_uv }, { "SetUV", m_set_uv },
        { "Extrude", m_extrude }, { "Inset", m_inset }, { "Subdivide", m_subdivide }, { "Flip", m_flip },
        { "DeleteFaces", m_delete_faces }, { "Detach", m_detach }, { "Bevel", m_bevel }, { "Weld", m_weld },
        { "Move", m_move }, { "Scale", m_scale }, { "Rotate", m_rotate },
        { "Union", m_union }, { "Subtract", m_subtract }, { "Intersect", m_intersect }, { "Append", m_append },
        { "Brush", m_brush }, { "Raycast", m_raycast },
        { "Save", m_save }, { "Show", m_show },
        { NULL, NULL },
    };
    if (luaL_newmetatable(L, MESH_META)) {
        lua_newtable(L);
        luaL_setfuncs(L, methods, 0);
        lua_setfield(L, -2, "__index");
        lua_pushcfunction(L, m_gc);
        lua_setfield(L, -2, "__gc");
        lua_pushcfunction(L, m_tostring);
        lua_setfield(L, -2, "__tostring");
        lua_pushliteral(L, "Mesh");
        lua_setfield(L, -2, "__name");
    }
    lua_pop(L, 1);
    static const luaL_Reg fns[] = {
        { "New", l_new }, { "Shape", l_shape }, { "Shapes", l_shapes }, { "FromOutline", l_from_outline }, { "Load", l_load },
        { NULL, NULL },
    };
    Script_OpenModule(L, "Mesh", fns);
}
