#include "app/editor.h"
#include "undo/command.h"
#include "undo/entity_delta.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Undo history: the editor's commands (command.c holds the steps). Each step keeps the
// selection before and after it.
//
// Commands:
//   Create, Delete, Reparent, Add / Remove component, Rename   scene_cmd.c (scene_edit.c
//             runs them), each keeping only what it changed
//   Terrain   a brush stroke or import (the engine's TerrainUndo record)
//   Change    component bytes before and after, for one (entity, component). Edits made
//             while one mouse press lasts (dragging a number, moving with the gizmo) or
//             while typing join one step.
//   File      a project file's text before and after (a prefab written)
//   Prefab sync   the entities a prefab Apply or Revert touched, before and after: those
//             merge a prefab into instances in ways too varied for their own commands, so
//             they are found by comparing the World with a copy taken before (entity_delta.c)
//
// The history holds component bytes, so it is cleared when the game's types are reloaded
// (play.c): their sizes may have changed.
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

void History_SetRecording(bool on) { Command_SetRecording(on); }
unsigned History_PressId(void) { return press_id; }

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
    if (data) { memcpy(data, bytes, v->size); World_Modified(ed.world, v->entity, v->component); }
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

static void values(Entity entity, ComponentId c, const void *before, const void *after, unsigned size, bool also) {
    if (!size || memcmp(before, after, size) == 0 || Play_IsPlaying()) return;
    Editor_MarkDirty();
    World_Modified(ed.world, entity, c);
    const ValueEdit *last = Command_Last(&value_cmd);
    bool join = also || Command_InTransaction() ||
                (last && ((last->press == press_id && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) || Editor_TextEditing()));   // one drag, or typing
    ValueEdit v = { entity, c, size, press_id, malloc(size), malloc(size) };
    if (!v.before || !v.after) { free(v.before); free(v.after); return; }
    memcpy(v.before, before, size);
    memcpy(v.after, after, size);
    Command_Record(&value_cmd, &v, sizeof v, join);
}

void History_Values(Entity entity, ComponentId c, const void *before, const void *after, unsigned size) {
    values(entity, c, before, after, size, false);
}

// The same edit made to more entities: joins the step History_Values just made or joined
void History_ValuesAlso(Entity entity, ComponentId c, const void *before, const void *after, unsigned size) {
    values(entity, c, before, after, size, true);
}

// ---------- Project files ----------

typedef struct {
    char *rel;                                    // project-relative
    char *before, *after;                         // its text (NULL: it did not exist)
} FileEdit;

static char *dup_text(const char *t) {
    if (!t) return NULL;
    char *d = malloc(strlen(t) + 1);
    if (d) strcpy(d, t);
    return d;
}

static void file_put(const FileEdit *f, const char *text) {
    const char *path = Project_Path(&ed.project, f->rel);
    if (text) SaveFileText(path, (char *)text);
    else remove(path);
    AssetDatabase_Poll(ed.assets);
    Files_Refresh();
}
static bool file_redo(void *d) { FileEdit *f = d; file_put(f, f->after); return true; }
static void file_undo(void *d) { FileEdit *f = d; file_put(f, f->before); }
static void file_free(void *d) { FileEdit *f = d; free(f->rel); free(f->before); free(f->after); }
static long long file_bytes(const void *d) {
    const FileEdit *f = d;
    return (f->before ? (long long)strlen(f->before) : 0) + (f->after ? (long long)strlen(f->after) : 0);
}

static const CommandType file_cmd = { "File", NULL, file_redo, file_undo, NULL, file_free, file_bytes };

void History_File(const char *rel, const char *before, const char *after) {
    FileEdit f = { dup_text(rel), dup_text(before), dup_text(after) };
    if (!f.rel || (before && !f.before) || (after && !f.after)) { file_free(&f); return; }
    Command_Record(&file_cmd, &f, sizeof f, false);
}

// ---------- Prefab sync ----------

static void sync_apply(EntityDelta *d, bool undo) {
    EntityDelta_Apply(ed.world, d, undo);
    Selection_Validate();
}
static bool sync_redo(void *d) { sync_apply(*(EntityDelta **)d, false); return true; }
static void sync_undo(void *d) { sync_apply(*(EntityDelta **)d, true); }
static void sync_free(void *d) { EntityDelta_Free(*(EntityDelta **)d); }
static long long sync_bytes(const void *d) { return EntityDelta_Bytes(*(EntityDelta *const *)d); }

static const CommandType sync_cmd = { "Prefab sync", NULL, sync_redo, sync_undo, NULL, sync_free, sync_bytes };

static World *pending_before;       // History_BeginWorld .. History_EndWorld (a scratch copy)

void History_BeginWorld(const char *label) {
    if (pending_before) World_Destroy(pending_before);
    pending_before = ed.world && !Play_IsPlaying() ? World_Clone(ed.world) : NULL;
    Command_Begin(label);
}

void History_CancelWorld(void) {
    if (pending_before) World_Destroy(pending_before);
    pending_before = NULL;
    Command_Cancel();
}

void History_EndWorld(void) {
    EntityDelta *d = pending_before && ed.world ? EntityDelta_Diff(pending_before, ed.world) : NULL;
    if (pending_before) World_Destroy(pending_before);
    pending_before = NULL;
    if (d && !EntityDelta_IsEmpty(d)) Command_Record(&sync_cmd, &d, sizeof d, false);
    else EntityDelta_Free(d);
    Command_End(NULL);
    if (!Play_IsPlaying()) Editor_MarkDirty();
}

// ---------- Undo and redo ----------

void History_Begin(const char *label) { Command_Begin(label); }
void History_End(void) { Command_End(NULL); }

void History_Clear(void) {
    Command_Clear();
    if (pending_before) World_Destroy(pending_before);
    pending_before = NULL;
}

bool History_CanUndo(void) { return Command_CanUndo(); }
bool History_CanRedo(void) { return Command_CanRedo(); }
const char *History_UndoLabel(void) { return Command_UndoLabel(); }
const char *History_RedoLabel(void) { return Command_RedoLabel(); }

bool History_Undo(void) {
    if (!Command_Undo()) return false;
    Editor_MarkDirty();
    return true;
}

bool History_Redo(void) {
    if (!Command_Redo()) return false;
    Editor_MarkDirty();
    return true;
}
