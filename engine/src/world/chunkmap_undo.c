#include "world/chunkmap_internal.h"
#include <stdlib.h>
#include <string.h>

// Undo for voxel edits. While a stroke is recorded, the first change to each voxel keeps
// what it was before (its edit, or "no edit": the generator's value). EndEdit reads what each
// one is now and keeps the voxels that differ: one before/after pair per voxel.

typedef struct {
    float         density;
    VoxelMaterial material;
    bool          set;              // false: no edit (the generator's value)
} VoxelState;

typedef struct {
    int32_t    x, y, z;
    VoxelState before, after;
} VoxelChange;

typedef struct {
    int32_t    x, y, z;
    VoxelState before;
    bool       used;
} Noted;

struct VoxelRecording {             // a hash set of the voxels changed so far
    Noted *slots;
    int    count, cap;
};

struct VoxelUndo {
    VoxelChange *changes;
    int          count;
};

#define RECORD_START 1024           // slots; a power of two

static uint32_t hash3(int x, int y, int z) {
    return (uint32_t)x * 73856093u ^ (uint32_t)y * 19349663u ^ (uint32_t)z * 83492791u;
}

static Noted *probe(Noted *slots, int cap, int x, int y, int z) {
    uint32_t mask = (uint32_t)cap - 1;
    for (uint32_t i = hash3(x, y, z) & mask;; i = (i + 1) & mask) {
        Noted *n = &slots[i];
        if (!n->used || (n->x == x && n->y == y && n->z == z)) return n;
    }
}

static bool grow(struct VoxelRecording *r) {
    int cap = r->cap * 2;
    Noted *bigger = calloc((size_t)cap, sizeof *bigger);
    if (!bigger) return false;
    for (int i = 0; i < r->cap; i++)
        if (r->slots[i].used) *probe(bigger, cap, r->slots[i].x, r->slots[i].y, r->slots[i].z) = r->slots[i];
    free(r->slots);
    r->slots = bigger;
    r->cap = cap;
    return true;
}

static VoxelState state_of(ChunkMap *chunk_map, int x, int y, int z) {
    VoxelState s = { 0 };
    s.set = ChunkMap_EditOf_(chunk_map, x, y, z, &s.density, &s.material);
    return s;
}

static bool same(VoxelState a, VoxelState b) {
    if (a.set != b.set) return false;
    return !a.set || (a.density == b.density && a.material == b.material);
}

void ChunkMap_BeginEdit(ChunkMap *chunk_map) {
    if (chunk_map->recording) return;                       // one stroke at a time
    struct VoxelRecording *r = calloc(1, sizeof *r);
    if (!r) return;
    r->slots = calloc(RECORD_START, sizeof *r->slots);
    if (!r->slots) { free(r); return; }
    r->cap = RECORD_START;
    chunk_map->recording = r;
}

void ChunkMap_Note_(ChunkMap *chunk_map, int x, int y, int z) {
    struct VoxelRecording *r = chunk_map->recording;
    if (r->count >= r->cap / 2 && !grow(r)) return;   // out of memory: this voxel is not undone
    Noted *n = probe(r->slots, r->cap, x, y, z);
    if (n->used) return;                               // its first change is already kept
    n->x = x; n->y = y; n->z = z;
    n->before = state_of(chunk_map, x, y, z);
    n->used = true;
    r->count++;
}

VoxelUndo *ChunkMap_EndEdit(ChunkMap *chunk_map) {
    struct VoxelRecording *r = chunk_map->recording;
    if (!r) return NULL;
    chunk_map->recording = NULL;
    VoxelUndo *u = calloc(1, sizeof *u);
    if (u && r->count) u->changes = malloc((size_t)r->count * sizeof *u->changes);
    if (u && u->changes) {
        for (int i = 0; i < r->cap; i++) {
            const Noted *n = &r->slots[i];
            if (!n->used) continue;
            VoxelState now = state_of(chunk_map, n->x, n->y, n->z);
            if (same(n->before, now)) continue;        // changed and changed back
            u->changes[u->count++] = (VoxelChange){ n->x, n->y, n->z, n->before, now };
        }
    }
    free(r->slots);
    free(r);
    if (u && u->count) return u;
    VoxelUndo_Free(u);
    return NULL;
}

static void put(ChunkMap *chunk_map, const VoxelChange *c, VoxelState s) {
    if (s.set) ChunkMap_SetVoxel(chunk_map, c->x, c->y, c->z, s.density, s.material);
    else       ChunkMap_ClearVoxel_(chunk_map, c->x, c->y, c->z);
}

void ChunkMap_Undo(ChunkMap *chunk_map, const VoxelUndo *u) {
    if (!u) return;
    struct VoxelRecording *r = chunk_map->recording;
    chunk_map->recording = NULL;                               // not a change to record
    for (int i = 0; i < u->count; i++) put(chunk_map, &u->changes[i], u->changes[i].before);
    chunk_map->recording = r;
}

void ChunkMap_Redo(ChunkMap *chunk_map, const VoxelUndo *u) {
    if (!u) return;
    struct VoxelRecording *r = chunk_map->recording;
    chunk_map->recording = NULL;
    for (int i = 0; i < u->count; i++) put(chunk_map, &u->changes[i], u->changes[i].after);
    chunk_map->recording = r;
}

int VoxelUndo_Count(const VoxelUndo *u) { return u ? u->count : 0; }

long long VoxelUndo_Bytes(const VoxelUndo *u) {
    return u ? (long long)sizeof *u + (long long)u->count * (long long)sizeof(VoxelChange) : 0;
}

void VoxelUndo_Free(VoxelUndo *u) {
    if (!u) return;
    free(u->changes);
    free(u);
}
