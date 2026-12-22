// The timeline open in the editor (timeline_edit.h)
#include "script/timeline_edit.h"
#include "app/editor.h"
#include "undo/command.h"
#include "assets/files.h"
#include "engine/sprite2d.h"
#include "engine/log.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static TimelineDoc doc;
static bool        open_doc;

static char *dup(const char *s) {
    if (!s) return NULL;
    size_t n = strlen(s) + 1;
    char *c = malloc(n);
    if (c) memcpy(c, s, n);
    return c;
}

static const char *full_path(void) { return Project_Path(&ed.project, doc.rel); }

TimelineDoc *TimelineEdit_Doc(void) { return open_doc ? &doc : NULL; }

bool TimelineEdit_Modified(void) {
    if (!open_doc) return false;
    char *now = Timeline_ToText(doc.tl);
    bool changed = now && (!doc.saved || strcmp(now, doc.saved) != 0);
    free(now);
    return changed;
}

bool TimelineEdit_Save(void) {
    if (!open_doc || !TimelineEdit_Modified()) return true;
    if (!Timeline_Save(doc.tl, full_path())) { Log_Error("Timeline: could not write %s", doc.rel); return false; }
    free(doc.saved);
    doc.saved = Timeline_ToText(doc.tl);
    Log_Info("Saved %s", doc.rel);
    return true;
}

// ---------- Preview ----------

static Entity preview_owner;
static bool   applied;
static float  applied_time;
static unsigned applied_edits, edits;          // counts changes to the data
static unsigned drawn_frame, frame;
static float  written[TIMELINE_TRACKS][4];     // what the preview put in each animated field
static bool   written_ok[TIMELINE_TRACKS];

static void forget(void) { applied = false; }

void TimelineEdit_ClearPreview(void) {
    if (applied && ed.world) Timeline_Restore(ed.world, preview_owner);
    applied = false;
}

Entity TimelineEdit_Owner(void) {
    if (!open_doc || !ed.world) return ENTITY_NULL;
    ComponentId id = World_FindComponent(ed.world, "Timeline");
    if (id == COMPONENT_NONE) return ENTITY_NULL;
    Entity first = ENTITY_NULL;
    Entity selected = Selection_Primary();
    for (Query q = World_Query(ed.world, &id, 1); Query_Next(&q);) {
        const CTimeline *c = q.data[0];
        if (strcmp(c->asset, doc.rel) != 0) continue;
        if (q.entity == selected) return q.entity;
        first = q.entity;
    }
    return first;
}

static void refresh_written(void) {
    for (int i = 0; i < doc.tl->track_count; i++) {
        const TimelineTrack *t = &doc.tl->tracks[i];
        written_ok[i] = t->kind == TRACK_PROPERTY && Timeline_ReadField(ed.world, preview_owner, t, written[i]);
    }
}

static void apply(void) {
    TimelineEdit_ClearPreview();
    preview_owner = TimelineEdit_Owner();
    Timeline_Preview(ed.world, preview_owner, doc.tl, doc.time);
    SpriteAnimators_Update(ed.world, ed.project.root, 0, NULL, NULL);       // a sprite shows its frame
    Scene_UpdateTransforms(ed.world);
    refresh_written();
    applied = true;
    applied_time = doc.time;
    applied_edits = edits;
}

void TimelineEdit_Reapply(void) { edits++; }

// Something in the scene changed an animated field since the preview wrote it: a key
static void keys_from_edits(void) {
    static unsigned last_press;
    bool any = false;
    for (int i = 0; i < doc.tl->track_count; i++) {
        TimelineTrack *t = &doc.tl->tracks[i];
        float now[4];
        if (!written_ok[i] || t->muted || !Timeline_ReadField(ed.world, preview_owner, t, now)) continue;
        bool differs = false;
        for (int c = 0; c < t->width && c < 4; c++) if (fabsf(now[c] - written[i][c]) > 1e-4f * (1 + fabsf(written[i][c]))) differs = true;
        if (!differs) continue;
        int at = -1;
        for (int k = 0; k < t->key_count; k++) if (fabsf(t->keys[k].time - doc.time) < 0.0005f) at = k;
        if (at < 0) at = Timeline_AddKey(t, (TimelineKey){ .time = doc.time });
        if (at < 0) continue;
        memcpy(t->keys[at].value, now, sizeof now);
        doc.track = i;
        doc.key = at;
        any = true;
    }
    if (!any) return;
    bool join = History_PressId() == last_press;                  // one drag, one step
    last_press = History_PressId();
    TimelineEdit_Commit(join);
}

void TimelineEdit_Touch(void) { drawn_frame = frame; }

void TimelineEdit_Frame(float dt) {
    frame++;
    if (!open_doc || !ed.has_project || !ed.world) { applied = false; return; }
    bool shown = drawn_frame + 2 >= frame;
    if (Play_IsPlaying() || !shown || !doc.preview) {
        doc.playing = false;
        TimelineEdit_ClearPreview();
        return;
    }
    if (doc.playing) {
        doc.time += dt;
        if (doc.time >= doc.tl->length) {
            if (doc.tl->loop && doc.tl->length > 0) doc.time = fmodf(doc.time, doc.tl->length);
            else { doc.time = doc.tl->length; doc.playing = false; }
        }
    }
    if (applied && doc.record && !doc.playing) keys_from_edits();
    if (!applied || applied_time != doc.time || applied_edits != edits || preview_owner != TimelineEdit_Owner()) apply();
}

// ---------- Undo ----------

typedef struct { char rel[256]; char *before, *after; } Change;

static void set_text(const char *rel, const char *text) {
    if (!open_doc || strcmp(doc.rel, rel) != 0) {
        if (!TimelineEdit_Open(rel)) return;
    }
    Timeline *t = calloc(1, sizeof *t);
    if (!t || !Timeline_FromText(t, text)) { free(t); return; }
    free(doc.tl);
    doc.tl = t;
    free(doc.committed);
    doc.committed = dup(text);
    if (doc.track >= t->track_count) doc.track = t->track_count - 1;
    doc.key = -1;
    edits++;
    Editor_MarkDirty();
}

static bool change_redo(void *p) { Change *c = p; set_text(c->rel, c->after); return true; }
static void change_undo(void *p) { Change *c = p; set_text(c->rel, c->before); }
static bool change_merge(void *p, const void *next) {
    Change *c = p;
    const Change *n = next;
    if (strcmp(c->rel, n->rel) != 0) return false;
    char *after = dup(n->after);
    if (!after) return false;
    free(c->after);
    c->after = after;
    return true;
}
static void change_free(void *p) { Change *c = p; free(c->before); free(c->after); }
static long long change_bytes(const void *p) { const Change *c = p; return (long long)(strlen(c->before) + strlen(c->after)); }
static const CommandType change_cmd = { "Edit timeline", NULL, change_redo, change_undo, change_merge, change_free, change_bytes };

void TimelineEdit_Commit(bool join) {
    if (!open_doc) return;
    char *now = Timeline_ToText(doc.tl);
    if (!now) return;
    if (doc.committed && strcmp(doc.committed, now) == 0) { free(now); return; }
    Change c;
    snprintf(c.rel, sizeof c.rel, "%s", doc.rel);
    c.before = doc.committed ? doc.committed : dup("{}");
    c.after = dup(now);
    doc.committed = now;
    if (c.after) Command_Record(&change_cmd, &c, sizeof c, join);
    else free(c.before);
    edits++;
    Editor_MarkDirty();
}

// ---------- Files ----------

bool TimelineEdit_Open(const char *rel) {
    if (!ed.has_project) return false;
    if (open_doc && strcmp(doc.rel, rel) == 0) return true;
    if (open_doc && !TimelineEdit_Save()) return false;
    Timeline *t = calloc(1, sizeof *t);
    if (!t || !Timeline_Load(t, Project_Path(&ed.project, rel))) { free(t); return false; }
    TimelineEdit_ClearPreview();
    TimelineEdit_CloseAll();
    doc = (TimelineDoc){ .tl = t, .preview = true, .scale = 90, .track = t->track_count ? 0 : -1, .key = -1 };
    snprintf(doc.rel, sizeof doc.rel, "%s", rel);
    doc.committed = Timeline_ToText(t);
    doc.saved = dup(doc.committed);
    open_doc = true;
    edits++;
    return true;
}

void TimelineEdit_CloseAll(void) {
    TimelineEdit_ClearPreview();
    if (open_doc) { free(doc.tl); free(doc.committed); free(doc.saved); }
    doc = (TimelineDoc){ 0 };
    open_doc = false;
    forget();
}

bool TimelineEdit_New(char *rel, size_t size) {
    if (!ed.has_project) return false;
    MakeDirectory(Project_Path(&ed.project, "assets"));
    MakeDirectory(Project_Path(&ed.project, "assets/timelines"));
    for (int i = 1; i < 1000; i++) {
        if (i == 1) snprintf(rel, size, "assets/timelines/Timeline.timeline");
        else snprintf(rel, size, "assets/timelines/Timeline%d.timeline", i);
        if (!FileExists(Project_Path(&ed.project, rel))) break;
    }
    Timeline *t = calloc(1, sizeof *t);
    if (!t) return false;
    t->length = 5;
    bool ok = Timeline_Save(t, Project_Path(&ed.project, rel));
    free(t);
    return ok;
}

void TimelineEdit_Moved(const char *from, const char *to) {
    if (!open_doc) return;
    size_t n = strlen(from);
    if (strncmp(doc.rel, from, n) == 0 && (doc.rel[n] == 0 || doc.rel[n] == '/')) {
        char moved[256];
        snprintf(moved, sizeof moved, "%s%s", to, doc.rel + n);
        snprintf(doc.rel, sizeof doc.rel, "%s", moved);
    }
}

// ---------- Editing ----------

static TimelineTrack *current_track(void) {
    return open_doc && doc.track >= 0 && doc.track < doc.tl->track_count ? &doc.tl->tracks[doc.track] : NULL;
}

bool TimelineEdit_AddProperty(const char *target, const char *component, const char *field) {
    if (!open_doc || doc.tl->track_count >= TIMELINE_TRACKS) return false;
    TimelineTrack *t = &doc.tl->tracks[doc.tl->track_count];
    memset(t, 0, sizeof *t);
    t->kind = TRACK_PROPERTY;
    snprintf(t->target, sizeof t->target, "%s", target);
    snprintf(t->component, sizeof t->component, "%s", component);
    snprintf(t->field, sizeof t->field, "%s", field);
    snprintf(t->name, sizeof t->name, "%s %s", target[0] ? target : "self", field);
    ComponentId id = World_FindComponent(ed.world, component);
    const TypeInfo *type = id == COMPONENT_NONE ? NULL : World_ComponentType(ed.world, id);
    t->width = Timeline_FieldWidth(type ? Reflect_FindField(type, field) : NULL);
    if (t->width == 0) t->width = 1;
    doc.tl->track_count++;
    doc.track = doc.tl->track_count - 1;
    doc.key = -1;
    TimelineEdit_Commit(false);
    return true;
}

void TimelineEdit_AddKeyAtPlayhead(void) {
    TimelineTrack *t = current_track();
    if (!t) return;
    TimelineKey k = { .time = doc.time, .amount = t->kind == TRACK_AUDIO ? 1.0f : 0.0f };
    if (t->kind == TRACK_PROPERTY) {
        bool had = applied;
        TimelineEdit_ClearPreview();                           // the scene's own value, not the preview's
        if (!Timeline_ReadField(ed.world, TimelineEdit_Owner(), t, k.value) && t->key_count) memcpy(k.value, t->keys[t->key_count - 1].value, sizeof k.value);
        if (had) edits++;
    } else if (t->kind == TRACK_EVENT) snprintf(k.text, sizeof k.text, "event");
    int at = Timeline_AddKey(t, k);
    if (at < 0) { Log_Warning("Timeline: a track holds %d keys", TIMELINE_KEYS); return; }
    doc.key = at;
    TimelineEdit_Commit(false);
}

void TimelineEdit_DeleteKey(void) {
    TimelineTrack *t = current_track();
    if (!t || doc.key < 0) return;
    Timeline_RemoveKey(t, doc.key);
    doc.key = -1;
    TimelineEdit_Commit(false);
}

void TimelineEdit_DeleteTrack(void) {
    if (!current_track()) return;
    memmove(&doc.tl->tracks[doc.track], &doc.tl->tracks[doc.track + 1], (size_t)(doc.tl->track_count - doc.track - 1) * sizeof(TimelineTrack));
    doc.tl->track_count--;
    if (doc.track >= doc.tl->track_count) doc.track = doc.tl->track_count - 1;
    doc.key = -1;
    TimelineEdit_Commit(false);
}
