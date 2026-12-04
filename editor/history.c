#include "editor.h"
#include "command.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Undo history: the editor's commands (command.c holds the steps). Each step keeps the
// selection before and after it.
//
// Commands so far:
//   Terrain   a brush stroke or import (the engine's TerrainUndo record)
//   Change    component bytes before and after, for one (entity, component). Edits made
//             while one mouse press lasts (dragging a number, moving with the gizmo) or
//             while typing join one step.
//   World     a copy of the whole World before and after a change to its structure
//             (create, delete, duplicate, reparent, add or remove a component), and any
//             project file the change wrote (a prefab). Copies keep entity handles, so
//             value steps around them stay valid.
//
// Nothing is recorded while playing: Play mode puts the scene back as it was on Stop
// (play.c), so changes made meanwhile are not steps.

#define MAX_PICKED 64          // selected entities kept with a step

typedef struct { int n; Entity e[MAX_PICKED]; } Picked;

static void save_selection(void *out) {
    Picked *p = out;
    p->n = Selection_Count() < MAX_PICKED ? Selection_Count() : MAX_PICKED;
    for (int i = 0; i < p->n; i++) p->e[i] = Selection_Get(i);
}

static void load_selection(const void *in) {
    const Picked *p = in;
    Selection_Clear();
    for (int i = 0; i < p->n; i++) if (World_IsAlive(ed.world, p->e[i])) Selection_Add(p->e[i]);
}

void History_Init(void) {
    Command_SetContext(sizeof(Picked), save_selection, load_selection);
}

static unsigned press_id;           // counts left-mouse presses (joining)

void History_Frame(void) {
    if (IsMouseButtonPressed(MOUSE_BUTTON_LEFT)) press_id++;
}

// ---------- Terrain ----------

static bool terrain_redo(void *d) {
    if (ed.terrain) Terrain_Redo(ed.terrain, *(TerrainUndo **)d);
    return true;
}
static void terrain_undo(void *d) { if (ed.terrain) Terrain_Undo(ed.terrain, *(TerrainUndo **)d); }
static void terrain_free(void *d) { Terrain_FreeUndo(*(TerrainUndo **)d); }
static long long terrain_bytes(const void *d) { return Terrain_UndoBytes(*(TerrainUndo *const *)d); }

static const CommandType terrain_cmd = { "Terrain", NULL, terrain_redo, terrain_undo, NULL, terrain_free, terrain_bytes };

void History_Push(TerrainUndo *u) {
    if (!u) return;
    if (Play_IsPlaying()) { Terrain_FreeUndo(u); return; }
    Command_Record(&terrain_cmd, &u, sizeof u, false);
}

// ---------- Component values ----------

typedef struct {
    Entity      entity;
    ComponentId component;
    unsigned    size;
    unsigned    press;
    unsigned char *before, *after;
} ValueEdit;

static void value_put(const ValueEdit *v, const unsigned char *bytes) {
    void *data = World_GetRaw(ed.world, v->entity, v->component);
    if (data) memcpy(data, bytes, v->size);
}
static bool value_redo(void *d) { value_put(d, ((ValueEdit *)d)->after); return true; }
static void value_undo(void *d) { value_put(d, ((ValueEdit *)d)->before); }
static bool value_merge(void *d, const void *next) {
    ValueEdit *v = d;
    const ValueEdit *n = next;
    if (v->entity != n->entity || v->component != n->component || v->size != n->size) return false;
    memcpy(v->after, n->after, v->size);
    v->press = n->press;
    return true;
}
static void value_free(void *d) { ValueEdit *v = d; free(v->before); free(v->after); }
static long long value_bytes(const void *d) { return 2LL * ((const ValueEdit *)d)->size; }

static const CommandType value_cmd = { "Change", NULL, value_redo, value_undo, value_merge, value_free, value_bytes };

void History_Values(Entity e, ComponentId c, const void *before, const void *after, unsigned size) {
    if (!size || memcmp(before, after, size) == 0 || Play_IsPlaying()) return;
    ed.dirty = true;
    const ValueEdit *last = Command_Last(&value_cmd);
    bool join = last && ((last->press == press_id && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) || Editor_TextEditing());
    ValueEdit v = { e, c, size, press_id, malloc(size), malloc(size) };
    if (!v.before || !v.after) { free(v.before); free(v.after); return; }
    memcpy(v.before, before, size);
    memcpy(v.after, after, size);
    Command_Record(&value_cmd, &v, sizeof v, join);
}

// ---------- World copies (structure changes) ----------

typedef struct {
    World *before, *after;
    char  *file;                                  // project-relative, or NULL
    char  *file_before, *file_after;              // its text (NULL: it did not exist)
    long long bytes;
} WorldEdit;

static World *pending_before;       // History_BeginWorld .. History_EndWorld
static char  *pending_file, *pending_file_before, *pending_file_after;

static char *dup_text(const char *t) {
    if (!t) return NULL;
    char *d = malloc(strlen(t) + 1);
    if (d) strcpy(d, t);
    return d;
}

static void drop_pending_file(void) {
    free(pending_file); free(pending_file_before); free(pending_file_after);
    pending_file = pending_file_before = pending_file_after = NULL;
}

static void use_world(const World *w) {
    World *copy = World_Clone(w);
    if (!copy) return;
    World_Destroy(ed.world);
    ed.world = copy;
    Play_ApplyGameTypes(ed.world);       // the copy may predate a rebuild of the game
    Selection_Validate();
}

static void world_apply(const WorldEdit *w, bool undo) {
    use_world(undo ? w->before : w->after);
    if (w->file) {
        const char *text = undo ? w->file_before : w->file_after;
        const char *path = Project_Path(&ed.project, w->file);
        if (text) SaveFileText(path, (char *)text);
        else remove(path);
        AssetDB_Poll(ed.assets);
        Files_Refresh();
    }
}
static bool world_redo(void *d) { world_apply(d, false); return true; }
static void world_undo(void *d) { world_apply(d, true); }
static void world_free(void *d) {
    WorldEdit *w = d;
    World_Destroy(w->before); World_Destroy(w->after);
    free(w->file); free(w->file_before); free(w->file_after);
}
static long long world_bytes(const void *d) { return ((const WorldEdit *)d)->bytes; }

static const CommandType world_cmd = { "World", NULL, world_redo, world_undo, NULL, world_free, world_bytes };

void History_BeginWorld(void) {
    if (pending_before) World_Destroy(pending_before);
    drop_pending_file();
    pending_before = ed.world && !Play_IsPlaying() ? World_Clone(ed.world) : NULL;
    Command_Begin(NULL);
}

void History_File(const char *rel, const char *before, const char *after) {
    drop_pending_file();
    if (!pending_before) return;
    pending_file = dup_text(rel);
    pending_file_before = dup_text(before);
    pending_file_after = dup_text(after);
}

void History_CancelWorld(void) {
    if (pending_before) World_Destroy(pending_before);
    pending_before = NULL;
    drop_pending_file();
    Command_Cancel();
}

void History_EndWorld(const char *label) {
    World *after = pending_before && ed.world ? World_Clone(ed.world) : NULL;
    if (!after) { History_CancelWorld(); return; }
    WorldEdit w = { pending_before, after, pending_file, pending_file_before, pending_file_after, 0 };
    pending_before = NULL;
    pending_file = pending_file_before = pending_file_after = NULL;
    // A rough size: what the entities and their components take
    w.bytes = 2LL * (World_SlotCount(after) * 16LL);
    for (int i = 0; i < World_ComponentTypeCount(after); i++) {
        const TypeInfo *t = World_ComponentType(after, (ComponentId)i);
        if (t) w.bytes += 2LL * World_ComponentCount(after, (ComponentId)i) * (t->size + 8);
    }
    Command_Record(&world_cmd, &w, sizeof w, false);
    Command_End(label);
    ed.dirty = true;
}

// ---------- Undo and redo ----------

void History_Clear(void) {
    Command_Clear();
    if (pending_before) World_Destroy(pending_before);
    pending_before = NULL;
    drop_pending_file();
}

bool History_CanUndo(void) { return Command_CanUndo(); }
bool History_CanRedo(void) { return Command_CanRedo(); }
const char *History_UndoLabel(void) { return Command_UndoLabel(); }
const char *History_RedoLabel(void) { return Command_RedoLabel(); }

bool History_Undo(void) {
    if (!Command_Undo()) return false;
    ed.dirty = true;
    return true;
}

bool History_Redo(void) {
    if (!Command_Redo()) return false;
    ed.dirty = true;
    return true;
}
