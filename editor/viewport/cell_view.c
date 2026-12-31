#include "app/editor.h"
#include "ui/nk_palette.h"
#include "engine/draw3d.h"
#include "engine/worldcells.h"
#include "engine/vfs.h"
#include <raylib.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

// World cells in the viewport: the grid of every WorldCells component around the camera, one square per cell.
// A square is coloured by how many entities of the scene fall in it (grey: none, teal: some, yellow: a lot,
// red: more than a cell should hold), and a green inner square shows that the cell has a file in the folder.

#define CELL_REACH 5          // squares drawn each way from the camera's cell
#define MAX_COUNTED 1024
#define BUSY 2000
#define TOO_MUCH 5000

typedef struct { int x, z, count; } Counted;
typedef struct { Counted cells[MAX_COUNTED]; int n; } Census;

static void add_count(int x, int z, int count, void *user) {
    Census *c = user;
    for (int i = 0; i < c->n; i++) if (c->cells[i].x == x && c->cells[i].z == z) { c->cells[i].count += count; return; }
    if (c->n < MAX_COUNTED) c->cells[c->n++] = (Counted){ x, z, count };
}

static int count_of(const Census *c, int x, int z) {
    for (int i = 0; i < c->n; i++) if (c->cells[i].x == x && c->cells[i].z == z) return c->cells[i].count;
    return 0;
}

// What the panel and the drawing both need, worked out twice a second
typedef struct { double at; Entity owner; Census census; } Cache;
static Cache cache[4];

static Cache *cache_for(const World *world, Entity owner, const CWorldCells *c) {
    int slot = -1;
    for (int i = 0; i < 4 && slot < 0; i++) if (cache[i].owner == owner && cache[i].at > 0) slot = i;
    for (int i = 0; i < 4 && slot < 0; i++) if (cache[i].at == 0) slot = i;
    if (slot < 0) slot = 0;
    Cache *k = &cache[slot];
    if (k->owner != owner || GetTime() - k->at > 0.5) {
        k->owner = owner;
        k->at = GetTime();
        k->census.n = 0;
        WorldCells_Census(world, c->cell_size, c->axis, add_count, &k->census);
    }
    return k;
}

bool CellView_Stats(Entity owner, int *cells_used, int *densest, int *dx, int *dz) {
    if (!ed.world) return false;
    ComponentId id = World_FindComponent(ed.world, "WorldCells");
    const CWorldCells *c = id == COMPONENT_NONE ? NULL : World_GetRaw(ed.world, owner, id);
    if (!c) return false;
    const Cache *k = cache_for(ed.world, owner, c);
    *cells_used = k->census.n; *densest = 0; *dx = *dz = 0;
    for (int i = 0; i < k->census.n; i++)
        if (k->census.cells[i].count > *densest) { *densest = k->census.cells[i].count; *dx = k->census.cells[i].x; *dz = k->census.cells[i].z; }
    return true;
}

static Vector3 corner(const CWorldCells *c, float a, float b, float h) {
    return c->axis == WORLDCELLS_XY ? (Vector3){ a, b, h } : (Vector3){ a, h, b };
}

static void square(const CWorldCells *c, int x, int z, float inset, float h, Color col) {
    float s = c->cell_size;
    float a0 = x * s + inset, a1 = (x + 1) * s - inset, b0 = z * s + inset, b1 = (z + 1) * s - inset;
    Draw3D_Line(corner(c, a0, b0, h), corner(c, a1, b0, h), col);
    Draw3D_Line(corner(c, a1, b0, h), corner(c, a1, b1, h), col);
    Draw3D_Line(corner(c, a1, b1, h), corner(c, a0, b1, h), col);
    Draw3D_Line(corner(c, a0, b1, h), corner(c, a0, b0, h), col);
}

void CellView_Draw(void) {
    ComponentId id = World_FindComponent(ed.world, "WorldCells");
    if (id == COMPONENT_NONE) return;
    Vector3 eye = Viewport_Eye();
    for (Query q = World_Query(ed.world, &id, 1); Query_Next(&q);) {
        const CWorldCells *c = q.data[0];
        if (!(c->cell_size >= 4)) continue;
        Cache *k = cache_for(ed.world, q.entity, c);
        float a = eye.x, b = c->axis == WORLDCELLS_XY ? eye.y : eye.z;
        int cx = (int)floorf(a / c->cell_size), cz = (int)floorf(b / c->cell_size);
        for (int dz = -CELL_REACH; dz <= CELL_REACH; dz++)
            for (int dx = -CELL_REACH; dx <= CELL_REACH; dx++) {
                int n = count_of(&k->census, cx + dx, cz + dz);
                Color col = n >= TOO_MUCH ? Pal_Raylib(Pal()->red) : n >= BUSY ? Pal_Raylib(Pal()->yellow)
                          : n > 0 ? (Color){ 70, 190, 190, 255 } : Pal_Raylib(Pal_Alpha(Pal()->overlay1, 120));
                square(c, cx + dx, cz + dz, 0, 0.05f, col);
                if (n > 0) {                                   // a faint floor, so the busy cells stand out from afar
                    Color fill = col;
                    fill.a = 60;
                    float s = c->cell_size, ma = (cx + dx + 0.5f) * s, mb = (cz + dz + 0.5f) * s;
                    Vector3 mid = corner(c, ma, mb, 0);
                    Vector3 size = c->axis == WORLDCELLS_XY ? (Vector3){ s * 0.98f, s * 0.98f, 0.05f } : (Vector3){ s * 0.98f, 0.05f, s * 0.98f };
                    Draw3D_Cube(mid, size, fill);
                }
            }
    }
}
