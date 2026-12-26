// How a walk across a big cell world costs per frame: bench_worldcells [entities_per_cell] [cell_size]
// Builds a grid of cell files in a temp folder, flies across it and reports the work per frame.
#include "engine/worldcells.h"
#include "engine/scene.h"
#include "engine/jobs.h"
#include "engine/savefile.h"
#include "engine/ecs.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int main(int argc, char **argv) {
    int per = argc > 1 ? atoi(argv[1]) : 2000;
    float size = argc > 2 ? (float)atof(argv[2]) : 512;
    const char *root = "/tmp/eb_bench_cells";
    SetTraceLogLevel(LOG_NONE);
    SaveFile_MakeFolder("/tmp/eb_bench_cells/w");
    for (int x = 0; x < 8; x++) {
        World *w = World_Create();
        SceneIds ids = Scene_Register(w);
        for (int z = 0; z < 3; z++) {
            for (int i = 0; i < per; i++) {
                char name[32];
                snprintf(name, sizeof name, "e%d", i);
                Entity e = Scene_Create(w, name, ENTITY_NULL);
                CTransform *t = World_GetRaw(w, e, ids.transform);
                t->position = (Vector3){ x * size + (float)(rand() % 1000) / 1000 * size, 0, z * size + (float)(rand() % 1000) / 1000 * size };
                CModel *m = World_AddRaw(w, e, ids.model);
                strcpy(m->path, "tree.glb");
            }
            char path[256];
            snprintf(path, sizeof path, "%s/w/c%d_%d.scene", root, x, z);
            Scene_Save(w, path);
            for (Entity r = Scene_FirstRoot(w), n; r; r = n) { n = Scene_NextSibling(w, r); Scene_DestroyTree(w, r); }
        }
        World_Destroy(w);
    }
    Jobs_Init(0);
    World *w = World_Create();
    Scene_Register(w);
    Entity player = Scene_Create(w, "Player", ENTITY_NULL);
    Entity ce = Scene_Create(w, "Cells", ENTITY_NULL);
    CWorldCells *c = World_AddRaw(w, ce, World_FindComponent(w, "WorldCells"));
    Reflect_SetDefaults(&CWorldCellsType, c);
    snprintf(c->folder, sizeof c->folder, "w");
    snprintf(c->follow, sizeof c->follow, "Player");
    c->cell_size = size;
    WorldCells_SetRoot(root);
    CTransform *pt = World_GetRaw(w, player, World_FindComponent(w, "Transform"));
    pt->position = (Vector3){ size * 0.5f, 0, size * 1.5f };
    double t0 = GetTime();
    WorldCells_LoadNow(w);
    printf("first 9 cells (%d entities each): %.0f ms, %d loaded\n", per, (GetTime() - t0) * 1000, WorldCells_Loaded(w));
    double worst = 0, total = 0;
    int frames = 0;
    for (int i = 0; i < 6 * 60 * 2; i++) {
        pt = World_GetRaw(w, player, World_FindComponent(w, "Transform"));        // storage may move
        pt->position.x += size * 6.5f / (6 * 60 * 2) ;                   // across about six cells
        double a = GetTime();
        Scene_UpdateTransforms(w);
        WorldCells_Update(w, root, 1.0f / 60);
        double ms = (GetTime() - a) * 1000;
        if (ms > worst) worst = ms;
        total += ms;
        frames++;
    }
    printf("walk: %d frames, average %.2f ms, worst %.1f ms, loaded %d, pending %d\n", frames, total / frames, worst, WorldCells_Loaded(w), WorldCells_Pending(w));
    t0 = GetTime();
    const char *state = WorldCells_State(w);
    printf("save of all changes: %.0f ms, %zu bytes\n", (GetTime() - t0) * 1000, strlen(state));
    WorldCells_Reset();
    World_Destroy(w);
    Jobs_Shutdown();
    return 0;
}
