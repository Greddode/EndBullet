// The Lua Mesh table: making, changing, combining, saving and showing meshes from scripts
#include "test.h"
#include "engine/savefile.h"
#include "engine/script.h"
#include "engine/scene.h"
#include "engine/editmesh.h"
#include "engine/log.h"
#include "scripting/mesh_lua.h"
#include <stdio.h>
#include <string.h>

#define TEST_TMP_DIR "mesh_lua_test_files"

static ScriptVM *vm;
static World *w;

static bool run(const char *code) { return ScriptVM_RunString(vm, code, "test"); }

TEST(make_and_read) {
    CHECK(run("local m = Mesh.New()\n"
              "local a = m:AddVertex(vector3(0, 0, 0)); local b = m:AddVertex(vector3(1, 0, 0)); local c = m:AddVertex(vector3(0, 0, -1))\n"
              "assert(a == 1 and c == 3)\n"
              "local f = m:AddFace({a, b, c})\n"
              "assert(f == 1 and m:FaceCount() == 1 and m:VertexCount() == 3)\n"
              "assert(m:FaceNormal(1).y > 0.99)\n"
              "assert(#m:Face(1) == 3 and m:Face(1)[2] == 2)\n"
              "m:SetVertex(2, vector3(2, 0, 0)); assert(m:Vertex(2).x == 2)\n"
              "assert(tostring(m):find('3 vertices'))\n"));
    CHECK(run("local names = Mesh.Shapes(); assert(#names >= 9)\n"
              "local c = Mesh.Shape('Cube', {2, 2, 2})\n"
              "assert(c:FaceCount() == 6 and c:VertexCount() == 8)\n"
              "local lo, hi = c:Bounds(); assert(hi.x == 1 and lo.y == 0 and hi.y == 2)\n"
              "local s = Mesh.Shape('sphere', {Radius = 2}); local _, top = s:Bounds(); assert(math.abs(top.y - 4) < 0.01 or math.abs(top.y - 2) < 0.01)\n"
              "local o = Mesh.FromOutline({vector2(0, 0), vector2(1, 0), vector2(1, 1)}, 2); assert(o:FaceCount() == 5)\n"));
    CHECK(!run("Mesh.Shape('nothing')"));
    CHECK(!run("Mesh.New():Vertex(1)"));                        // out of range: an error
    CHECK(!run("local m = Mesh.New(); m:AddVertex(vector3(0,0,0)); m:AddFace({1, 2, 3})"));
}

TEST(operations) {
    CHECK(run("local c = Mesh.Shape('Cube', {2, 2, 2})\n"
              "local top\n"
              "for f = 1, c:FaceCount() do if c:FaceNormal(f).y > 0.9 then top = f end end\n"
              "assert(c:Extrude(top, 1))\n"
              "local _, hi = c:Bounds(); assert(math.abs(hi.y - 3) < 1e-4)\n"
              "assert(c:Inset(top, 0.2)); assert(c:FaceCount() == 14)\n"
              "c:Subdivide(); assert(c:FaceCount() == 56)\n"
              "c:SetColor(nil, color(255, 0, 0, 255)); c:SetMaterial({1, 2}, 1); c:SetSmooth(nil, 1)\n"
              "c:SetVertexColor(1, color(0, 255, 0, 255)); assert(c:VertexColor(1).g == 255 and c:VertexColor(1).r == 0)\n"
              "c:Unwrap(nil, 'box'); local uv = c:UV(1, 1); assert(uv.x >= 0 and uv.x <= 1)\n"
              "c:SetUV(1, 1, vector2(0.5, 0.25)); assert(c:UV(1, 1).y == 0.25)\n"
              "c:Move(vector3(0, 1, 0)):Scale(2):Rotate(vector3(0, 1, 0), 90)\n"
              "local lo = c:Bounds(); assert(math.abs(lo.y - 2) < 1e-3)\n"
              "local d = c:Copy(); d:Flip(); assert(d:FaceNormal(1).y ~= c:FaceNormal(1).y or d:FaceNormal(1).x ~= c:FaceNormal(1).x)\n"
              "local p = Mesh.Shape('Plane', {4, 4, 8, 8})\n"
              "local n = p:Brush({mode = 'raise', center = vector3(0, 0, 0), radius = 1, strength = 0.5}); assert(n > 0)\n"
              "local _, ph = p:Bounds(); assert(math.abs(ph.y - 0.5) < 1e-4)\n"
              "assert(p:Brush({mode = 'paint', center = vector3(0, 0.5, 0), radius = 1, strength = 1, color = color(0, 0, 255, 255)}) > 0)\n"
              "local f, dist, at = p:Raycast({position = vector3(1.5, 5, 1.5), direction = vector3(0, -1, 0)})\n"
              "assert(f and math.abs(dist - 5) < 1e-3 and math.abs(at.y) < 1e-3)\n"
              "assert(p:Raycast({position = vector3(10, 5, 0), direction = vector3(0, -1, 0)}) == nil)\n"));
    CHECK(!run("Mesh.New():Brush({mode = 'stretch', center = vector3(0,0,0)})"));
}

TEST(booleans) {
    CHECK(run("local a = Mesh.Shape('Cube', {2, 2, 2})\n"
              "local b = Mesh.Shape('Cube', {2, 2, 2})\n"
              "local i = a:Intersect(b, vector3(1, 1, 1)); assert(i:FaceCount() == 6)\n"
              "local lo, hi = i:Bounds(); assert(math.abs(lo.x) < 1e-4 and math.abs(hi.x - 1) < 1e-4)\n"
              "local u = a:Union(b, vector3(1, 1, 1)); local ulo, uhi = u:Bounds(); assert(math.abs(uhi.y - 3) < 1e-4)\n"
              "local s = a:Subtract(b, vector3(1, 1, 1)); assert(s:FaceCount() > 6)\n"
              "local both = a:Copy():Append(b, vector3(5, 0, 0)); assert(both:FaceCount() == 12)\n"
              "a:Append(a); assert(a:FaceCount() == 12)\n"));
}

// The example on the wiki's Mesh Tool page
TEST(wiki_example) {
    CHECK(run("local wall = Mesh.Shape('Cube', { 4, 3, 0.5 })\n"
              "local hole = Mesh.Shape('Cylinder', { Radius = 0.8, Height = 2 }):Rotate(vector3(1, 0, 0), 90)\n"
              "local arch = wall:Subtract(hole, vector3(0, 1.2, -1))\n"
              "arch:SetColor(nil, color(180, 170, 150, 255))\n"
              "assert(arch:FaceCount() > 10)\n"
              "assert(arch:Raycast({position = vector3(0, 1.2, -5), direction = vector3(0, 0, 1)}) == nil)\n"     // through the hole
              "assert(arch:Raycast({position = vector3(1.5, 1.2, -5), direction = vector3(0, 0, 1)}) ~= nil)\n"   // the wall beside it
              "arch:Show(world:spawn('Arch'))\n"));
}

TEST(save_load_show) {
    CHECK(run("local c = Mesh.Shape('Cube')\n"
              "assert(c:Save('assets/meshes/lua_cube.emesh'))\n"
              "local back = Mesh.Load('assets/meshes/lua_cube.emesh'); assert(back and back:FaceCount() == 6)\n"
              "local none, why = Mesh.Load('assets/meshes/missing.emesh'); assert(none == nil and why)\n"));
    CHECK(!run("Mesh.New():Save('../outside.emesh')"));          // only inside the project
    CHECK(!run("Mesh.New():Save('/tmp/x.emesh')"));
    CHECK(!run("Mesh.New():Save('assets/notes.txt')"));        // only mesh files
    CHECK(run("local e = world:spawn('Rock')\n"
              "rock = Mesh.Shape('Cylinder')\n"
              "rock:Show(e)\n"
              "rock_entity = e\n"));
    CHECK(run("local m = world:get(rock_entity, 'Model'); assert(m and m.path:find('%.emesh$'))\n"));
    // the cache would bake the live copy for that path
    char full[1100];
    snprintf(full, sizeof full, "%s/.script_meshes/", TEST_TMP_DIR);
    int live = 0;
    for (int id = 1; id < 64; id++) {
        char p[1200];
        snprintf(p, sizeof p, "%smesh%d.emesh", full, id);
        if (EditMesh_Live(p)) live++;
    }
    CHECK_EQ_INT(live, 2);                                      // the arch and the rock
    Mesh_CloseLua();
    live = 0;
    for (int id = 1; id < 64; id++) {
        char p[1200];
        snprintf(p, sizeof p, "%smesh%d.emesh", full, id);
        if (EditMesh_Live(p)) live++;
    }
    CHECK_EQ_INT(live, 0);
}

int main(void) {
    SaveFile_MakeFolder(TEST_TMP_DIR);
    w = World_Create();
    vm = ScriptVM_Create(w, NULL);
    Mesh_OpenLua(vm, NULL, TEST_TMP_DIR);
    RUN(make_and_read);
    RUN(operations);
    RUN(booleans);
    RUN(wiki_example);
    RUN(save_load_show);
    ScriptVM_Destroy(vm);
    World_Destroy(w);
    return TEST_RESULT();
}
