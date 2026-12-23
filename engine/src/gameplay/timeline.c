// Timeline: tracks of keys along one clock (timeline.h)
#include "engine/timeline.h"
#include "engine/assets.h"
#include "engine/audio.h"
#include "engine/log.h"
#include "engine/scene.h"
#include "engine/sprite2d.h"
#include "engine/vfs.h"
#include "cJSON.h"
#include <raylib.h>
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const FieldInfo timeline_fields[] = {
    REFLECT_FIELD(CTimeline, asset, FIELD_ASSET, .tooltip = "A .timeline file: the tracks of keys it plays"),
    REFLECT_FIELD(CTimeline, speed, FIELD_F32, .min = 0, .max = 10),
    REFLECT_FIELD(CTimeline, playing, FIELD_BOOL, .tooltip = "Plays from the start of the game. Off: a script starts it (Timeline.play)"),
    REFLECT_FIELD(CTimeline, restore, FIELD_BOOL, .tooltip = "When it ends or is stopped, everything it changed goes back as it was"),
    REFLECT_FIELD(CTimeline, time, FIELD_F32, .flags = FIELD_TRANSIENT | FIELD_HIDDEN),
    REFLECT_FIELD(CTimeline, finished, FIELD_BOOL, .flags = FIELD_TRANSIENT | FIELD_HIDDEN),
    REFLECT_FIELD(CTimeline, began, FIELD_BOOL, .flags = FIELD_TRANSIENT | FIELD_HIDDEN),
    REFLECT_FIELD(CTimeline, dirty, FIELD_BOOL, .flags = FIELD_TRANSIENT | FIELD_HIDDEN),
};
static const CTimeline timeline_defaults = { .speed = 1, .playing = true };
const TypeInfo CTimelineType = REFLECT_NAMED_TYPE(CTimeline, "Timeline", timeline_fields, &timeline_defaults,
                                                  .tooltip = "Plays a .timeline: cutscenes, camera moves and timed events");

static const char *const kind_names[TRACK_KIND_COUNT] = { "property", "event", "audio", "animation", "camera" };
static const char *const ease_names[EASE_COUNT] = { "linear", "step", "in", "out", "inout" };

const char *Timeline_KindName(int kind) { return kind >= 0 && kind < TRACK_KIND_COUNT ? kind_names[kind] : "property"; }
const char *Timeline_EaseName(int ease) { return ease >= 0 && ease < EASE_COUNT ? ease_names[ease] : "linear"; }

// ---------- The file ----------

static const char *string_of(const cJSON *o, const char *key) {
    const char *s = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, key));
    return s ? s : "";
}
static double number_of(const cJSON *o, const char *key, double fallback) {
    const cJSON *n = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsNumber(n) ? n->valuedouble : fallback;
}
static int index_of(const char *const *names, int count, const char *name, int fallback) {
    for (int i = 0; i < count; i++) if (strcmp(names[i], name) == 0) return i;
    return fallback;
}

static void copy_text(char *to, size_t size, const char *from) { snprintf(to, size, "%s", from); }

void Timeline_SortKeys(TimelineTrack *track) {
    for (int i = 1; i < track->key_count; i++) {                 // insertion sort: stable, and the keys are few
        TimelineKey k = track->keys[i];
        int j = i - 1;
        while (j >= 0 && track->keys[j].time > k.time) { track->keys[j + 1] = track->keys[j]; j--; }
        track->keys[j + 1] = k;
    }
}

int Timeline_AddKey(TimelineTrack *track, TimelineKey key) {
    if (track->key_count >= TIMELINE_KEYS) return -1;
    int at = track->key_count;
    while (at > 0 && track->keys[at - 1].time > key.time) { track->keys[at] = track->keys[at - 1]; at--; }
    track->keys[at] = key;
    track->key_count++;
    return at;
}

void Timeline_RemoveKey(TimelineTrack *track, int index) {
    if (index < 0 || index >= track->key_count) return;
    memmove(&track->keys[index], &track->keys[index + 1], (size_t)(track->key_count - index - 1) * sizeof(TimelineKey));
    track->key_count--;
}

bool Timeline_FromText(Timeline *timeline, const char *text) {
    memset(timeline, 0, sizeof *timeline);
    timeline->length = 5;
    cJSON *json = text ? cJSON_Parse(text) : NULL;
    if (!cJSON_IsObject(json)) { cJSON_Delete(json); return false; }
    timeline->length = (float)number_of(json, "length", 5);
    if (timeline->length < 0.1f) timeline->length = 0.1f;
    timeline->loop = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(json, "loop"));
    const cJSON *t, *k;
    cJSON_ArrayForEach(t, cJSON_GetObjectItemCaseSensitive(json, "tracks")) {
        if (timeline->track_count == TIMELINE_TRACKS) break;
        TimelineTrack *track = &timeline->tracks[timeline->track_count++];
        track->kind = index_of(kind_names, TRACK_KIND_COUNT, string_of(t, "kind"), TRACK_PROPERTY);
        copy_text(track->name, sizeof track->name, string_of(t, "name"));
        copy_text(track->target, sizeof track->target, string_of(t, "target"));
        copy_text(track->component, sizeof track->component, string_of(t, "component"));
        copy_text(track->field, sizeof track->field, string_of(t, "field"));
        copy_text(track->bus, sizeof track->bus, string_of(t, "bus"));
        track->muted = cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(t, "muted"));
        track->width = (int32_t)number_of(t, "width", 1);
        if (track->width < 1) track->width = 1;
        if (track->width > 4) track->width = 4;
        cJSON_ArrayForEach(k, cJSON_GetObjectItemCaseSensitive(t, "keys")) {
            if (track->key_count == TIMELINE_KEYS) break;
            TimelineKey *key = &track->keys[track->key_count++];
            key->time = (float)number_of(k, "t", 0);
            if (key->time < 0) key->time = 0;
            const cJSON *v = cJSON_GetObjectItemCaseSensitive(k, "v"), *n;
            int i = 0;
            if (cJSON_IsArray(v)) cJSON_ArrayForEach(n, v) { if (i < 4 && cJSON_IsNumber(n)) key->value[i] = (float)n->valuedouble; i++; }
            key->ease = index_of(ease_names, EASE_COUNT, string_of(k, "ease"), EASE_LINEAR);
            copy_text(key->text, sizeof key->text, string_of(k, "text"));
            key->amount = (float)number_of(k, "amount", track->kind == TRACK_AUDIO ? 1 : 0);
        }
        Timeline_SortKeys(track);
    }
    cJSON_Delete(json);
    return true;
}

bool Timeline_Load(Timeline *timeline, const char *path) {
    int size = 0;
    unsigned char *data = VirtualFiles_Exists(path) ? LoadFileData(path, &size) : NULL;
    char *text = data ? malloc((size_t)size + 1) : NULL;
    if (text) { memcpy(text, data, (size_t)size); text[size] = 0; }
    if (data) UnloadFileData(data);
    bool ok = Timeline_FromText(timeline, text);
    free(text);
    if (!ok) Log_Warning("Timeline: cannot read %s", path);
    return ok;
}

char *Timeline_ToText(const Timeline *timeline) {
    cJSON *json = cJSON_CreateObject();
    cJSON_AddNumberToObject(json, "length", Reflect_ShortFloat(timeline->length));
    cJSON_AddBoolToObject(json, "loop", timeline->loop);
    cJSON *tracks = cJSON_AddArrayToObject(json, "tracks");
    for (int i = 0; i < timeline->track_count; i++) {
        const TimelineTrack *track = &timeline->tracks[i];
        cJSON *t = cJSON_CreateObject();
        cJSON_AddItemToArray(tracks, t);
        cJSON_AddStringToObject(t, "kind", Timeline_KindName(track->kind));
        if (track->name[0]) cJSON_AddStringToObject(t, "name", track->name);
        if (track->muted) cJSON_AddBoolToObject(t, "muted", true);
        if (track->kind == TRACK_PROPERTY || track->kind == TRACK_ANIMATION) cJSON_AddStringToObject(t, "target", track->target);
        if (track->kind == TRACK_PROPERTY) {
            cJSON_AddStringToObject(t, "component", track->component);
            cJSON_AddStringToObject(t, "field", track->field);
            cJSON_AddNumberToObject(t, "width", track->width);
        }
        if (track->kind == TRACK_AUDIO && track->bus[0]) cJSON_AddStringToObject(t, "bus", track->bus);
        cJSON *keys = cJSON_AddArrayToObject(t, "keys");
        for (int k = 0; k < track->key_count; k++) {
            const TimelineKey *key = &track->keys[k];
            cJSON *o = cJSON_CreateObject();
            cJSON_AddItemToArray(keys, o);
            cJSON_AddNumberToObject(o, "t", Reflect_ShortFloat(key->time));
            if (track->kind == TRACK_PROPERTY) {
                cJSON *v = cJSON_AddArrayToObject(o, "v");
                for (int n = 0; n < track->width && n < 4; n++) cJSON_AddItemToArray(v, cJSON_CreateNumber(Reflect_ShortFloat(key->value[n])));
                if (key->ease != EASE_LINEAR) cJSON_AddStringToObject(o, "ease", Timeline_EaseName(key->ease));
            } else {
                cJSON_AddStringToObject(o, "text", key->text);
                if (track->kind == TRACK_AUDIO || track->kind == TRACK_ANIMATION) cJSON_AddNumberToObject(o, "amount", Reflect_ShortFloat(key->amount));
            }
        }
    }
    char *text = Scene_Text(json);
    cJSON_Delete(json);
    char *copy = text ? malloc(strlen(text) + 1) : NULL;        // plain malloc, so callers need no cJSON
    if (copy) memcpy(copy, text, strlen(text) + 1);
    cJSON_free(text);
    return copy;
}

bool Timeline_Save(const Timeline *timeline, const char *path) {
    char *text = Timeline_ToText(timeline);
    bool ok = text && SaveFileText(path, text);
    free(text);
    return ok;
}

// ---------- Fields ----------

int Timeline_FieldWidth(const FieldInfo *f) {
    if (!f || f->count != 1) return 0;
    switch (f->kind) {
        case FIELD_BOOL: case FIELD_I32: case FIELD_U32: case FIELD_F32: case FIELD_ENUM: return 1;
        case FIELD_VEC2: return 2;
        case FIELD_VEC3: case FIELD_QUAT: return 3;       // a rotation as three angles
        case FIELD_VEC4: case FIELD_COLOR: return 4;
        default: return 0;
    }
}

static bool discrete(FieldKind k) { return k == FIELD_BOOL || k == FIELD_ENUM; }

static void read_field(FieldKind kind, const void *p, float out[4]) {
    memset(out, 0, 4 * sizeof(float));
    switch (kind) {
        case FIELD_BOOL: out[0] = *(const bool *)p ? 1.0f : 0.0f; break;
        case FIELD_I32: case FIELD_ENUM: out[0] = (float)*(const int32_t *)p; break;
        case FIELD_U32: out[0] = (float)*(const uint32_t *)p; break;
        case FIELD_F32: out[0] = *(const float *)p; break;
        case FIELD_VEC2: memcpy(out, p, 8); break;
        case FIELD_VEC3: memcpy(out, p, 12); break;
        case FIELD_VEC4: memcpy(out, p, 16); break;
        case FIELD_COLOR: for (int i = 0; i < 4; i++) out[i] = ((const unsigned char *)p)[i]; break;
        case FIELD_QUAT: {
            Quaternion q; memcpy(&q, p, 16);
            Vector3 e = QuaternionToEuler(q);
            out[0] = e.x * RAD2DEG; out[1] = e.y * RAD2DEG; out[2] = e.z * RAD2DEG;
            break;
        }
        default: break;
    }
}

static void write_field(FieldKind kind, void *p, const float v[4]) {
    switch (kind) {
        case FIELD_BOOL: *(bool *)p = v[0] >= 0.5f; break;
        case FIELD_I32: case FIELD_ENUM: *(int32_t *)p = (int32_t)lroundf(v[0]); break;
        case FIELD_U32: *(uint32_t *)p = v[0] <= 0 ? 0u : (uint32_t)lroundf(v[0]); break;
        case FIELD_F32: *(float *)p = v[0]; break;
        case FIELD_VEC2: memcpy(p, v, 8); break;
        case FIELD_VEC3: memcpy(p, v, 12); break;
        case FIELD_VEC4: memcpy(p, v, 16); break;
        case FIELD_COLOR: for (int i = 0; i < 4; i++) ((unsigned char *)p)[i] = (unsigned char)Clamp(v[i] + 0.5f, 0, 255); break;
        case FIELD_QUAT: {
            Quaternion q = QuaternionFromEuler(v[0] * DEG2RAD, v[1] * DEG2RAD, v[2] * DEG2RAD);
            memcpy(p, &q, 16);
            break;
        }
        default: break;
    }
}

static float eased(int ease, float u) {
    switch (ease) {
        case EASE_STEP: return 0;
        case EASE_IN: return u * u;
        case EASE_OUT: return 1 - (1 - u) * (1 - u);
        case EASE_IN_OUT: return u * u * (3 - 2 * u);
        default: return u;
    }
}

// The value a property track has at 'time' (the keys are in order); false with no keys
static bool value_at(const TimelineTrack *track, FieldKind kind, float time, float out[4]) {
    int n = track->key_count;
    if (n == 0) return false;
    if (time <= track->keys[0].time || n == 1) { memcpy(out, track->keys[0].value, 4 * sizeof(float)); return true; }
    if (time >= track->keys[n - 1].time) { memcpy(out, track->keys[n - 1].value, 4 * sizeof(float)); return true; }
    int i = 0;
    while (i + 1 < n - 1 && track->keys[i + 1].time <= time) i++;
    const TimelineKey *a = &track->keys[i], *b = &track->keys[i + 1];
    float span = b->time - a->time;
    float u = span > 1e-6f ? (time - a->time) / span : 1;
    u = discrete(kind) ? 0 : eased(a->ease, Clamp(u, 0, 1));
    for (int c = 0; c < 4; c++) out[c] = a->value[c] + (b->value[c] - a->value[c]) * u;
    return true;
}

// ---------- Finding things ----------

static const char *name_of(const World *world, Entity e) {
    const CName *n = World_GetRaw(world, e, World_FindComponent(world, "Name"));
    return n ? n->text : "";
}

static Entity find_below(const World *world, Entity root, const char *name, ComponentId hid) {
    const CHierarchy *h = World_GetRaw(world, root, hid);
    for (Entity c = h ? h->first_child : ENTITY_NULL; c; ) {
        if (strcmp(name_of(world, c), name) == 0) return c;
        Entity found = find_below(world, c, name, hid);
        if (found) return found;
        const CHierarchy *ch = World_GetRaw(world, c, hid);
        c = ch ? ch->next_sibling : ENTITY_NULL;
    }
    return ENTITY_NULL;
}

typedef struct { const World *world; Entity owner, found; char name[64]; } Found;
static Found found_cache[64];
static int   found_next;

Entity Timeline_FindTarget(const World *world, Entity owner, const char *name) {
    if (!name || !name[0] || strcmp(name, "self") == 0) return owner && World_IsAlive(world, owner) ? owner : ENTITY_NULL;
    for (int i = 0; i < 64; i++) {                               // asked before, and still the one
        Found *f = &found_cache[i];
        if (f->world == world && f->owner == owner && strcmp(f->name, name) == 0 && World_IsAlive(world, f->found) &&
            strcmp(name_of(world, f->found), name) == 0) return f->found;
    }
    Entity e = ENTITY_NULL;
    ComponentId hid = World_FindComponent(world, "Hierarchy");
    if (owner && World_IsAlive(world, owner)) e = find_below(world, owner, name, hid);
    for (uint32_t i = 0; !e && i < World_SlotCount(world); i++) {
        Entity c = World_EntityInSlot(world, i);
        if (c && strcmp(name_of(world, c), name) == 0) e = c;
    }
    if (e) {
        found_cache[found_next] = (Found){ .world = world, .owner = owner, .found = e };
        copy_text(found_cache[found_next].name, sizeof found_cache[found_next].name, name);
        found_next = (found_next + 1) % 64;
    }
    return e;
}

static bool field_of(const World *world, Entity owner, const TimelineTrack *track, Entity *target, ComponentId *id, const FieldInfo **field) {
    *target = Timeline_FindTarget(world, owner, track->target);
    if (!*target || !track->component[0]) return false;
    *id = World_FindComponent(world, track->component);
    if (*id == COMPONENT_NONE || !World_Has(world, *target, *id)) return false;
    const TypeInfo *type = World_ComponentType(world, *id);
    *field = type ? Reflect_FindField(type, track->field) : NULL;
    return *field && Timeline_FieldWidth(*field) > 0;
}

bool Timeline_ReadField(const World *world, Entity owner, const TimelineTrack *track, float out[4]) {
    Entity target; ComponentId id; const FieldInfo *field;
    if (!field_of(world, owner, track, &target, &id, &field)) return false;
    read_field(field->kind, Reflect_FieldPtr(World_GetRaw(world, target, id), field), out);
    return true;
}

// ---------- What was there before ----------

#define RECORD_BYTES 384
#define RECORD_MAX   512
typedef struct { const World *world; Entity owner, target; ComponentId id; uint32_t offset, size; unsigned char bytes[RECORD_BYTES]; } Record;
static Record records[RECORD_MAX];
static int    record_count;

static void record(World *world, Entity owner, Entity target, ComponentId id, uint32_t offset, uint32_t size) {
    if (size > RECORD_BYTES) return;
    for (int i = 0; i < record_count; i++)
        if (records[i].world == world && records[i].target == target && records[i].id == id && records[i].offset == offset) return;
    if (record_count == RECORD_MAX) return;
    unsigned char *p = World_GetRaw(world, target, id);
    if (!p) return;
    Record *r = &records[record_count++];
    r->world = world; r->owner = owner; r->target = target; r->id = id; r->offset = offset; r->size = size;
    memcpy(r->bytes, p + offset, size);
}

void Timeline_Restore(World *world, Entity owner) {
    int kept = 0;
    for (int i = 0; i < record_count; i++) {
        Record r = records[i];
        if (r.world != world || r.owner != owner) { records[kept++] = r; continue; }
        unsigned char *p = World_IsAlive(world, r.target) ? World_GetRaw(world, r.target, r.id) : NULL;
        if (p) memcpy(p + r.offset, r.bytes, r.size);
    }
    record_count = kept;
}

bool Timeline_HasRecorded(const World *world) {
    for (int i = 0; i < record_count; i++) if (records[i].world == world) return true;
    return false;
}

// ---------- Setting a moment ----------

static const TimelineKey *key_before(const TimelineTrack *track, float time) {      // the last key at or before time
    const TimelineKey *found = NULL;
    for (int i = 0; i < track->key_count && track->keys[i].time <= time; i++) found = &track->keys[i];
    return found;
}

static void cut_to(World *world, Entity owner, Entity chosen, bool keep) {
    ComponentId cam = World_FindComponent(world, "Camera"), cam2 = World_FindComponent(world, "Camera2D");
    ComponentId ids[2] = { cam, cam2 };
    for (int k = 0; k < 2; k++) {
        if (ids[k] == COMPONENT_NONE) continue;
        const TypeInfo *type = World_ComponentType(world, ids[k]);
        const FieldInfo *main = type ? Reflect_FindField(type, "main") : NULL;
        if (!main) continue;
        for (Query q = World_Query(world, &ids[k], 1); Query_Next(&q);) {
            bool want = q.entity == chosen;
            bool *flag = (bool *)Reflect_FieldPtr(q.data[0], main);
            if (*flag == want) continue;
            if (keep) record(world, owner, q.entity, ids[k], main->offset, main->size);
            *flag = want;
        }
    }
}

static void pose_animation(World *world, Entity owner, const TimelineTrack *track, float time, bool keep) {
    const TimelineKey *key = key_before(track, time);
    Entity target = Timeline_FindTarget(world, owner, track->target);
    if (!key || !target || !key->text[0]) return;
    ComponentId aid = World_FindComponent(world, "Animator"), sid = World_FindComponent(world, "SpriteAnimator");
    if (aid != COMPONENT_NONE && World_Has(world, target, aid)) {
        if (keep) record(world, owner, target, aid, 0, (uint32_t)sizeof(CAnimator));
        CAnimator *a = World_GetRaw(world, target, aid);
        snprintf(a->clip, sizeof a->clip, "%s", key->text);
        a->time = (time - key->time) * (a->speed > 0 ? a->speed : 1);
        a->playing = false;
        a->fade = a->fade_time = 0;
        a->from[0] = 0;
    } else if (sid != COMPONENT_NONE && World_Has(world, target, sid)) {
        ComponentId pid = World_FindComponent(world, "Sprite");
        if (keep) {
            record(world, owner, target, sid, 0, (uint32_t)sizeof(CSpriteAnimator));
            if (pid != COMPONENT_NONE) record(world, owner, target, pid, 0, (uint32_t)sizeof(CSprite));
        }
        CSpriteAnimator *a = World_GetRaw(world, target, sid);
        snprintf(a->clip, sizeof a->clip, "%s", key->text);
        snprintf(a->current, sizeof a->current, "%s", key->text);
        a->time = (time - key->time) * (a->speed > 0 ? a->speed : 1);
        a->position = -1;
        a->playing = false;
        a->finished = false;
    }
}

static void evaluate(World *world, Entity owner, const Timeline *timeline, float time, bool keep, bool pose) {
    for (int i = 0; i < timeline->track_count; i++) {
        const TimelineTrack *track = &timeline->tracks[i];
        if (track->muted) continue;
        if (track->kind == TRACK_PROPERTY) {
            Entity target; ComponentId id; const FieldInfo *field;
            if (!field_of(world, owner, track, &target, &id, &field)) continue;
            float v[4];
            if (!value_at(track, field->kind, time, v)) continue;
            if (keep) record(world, owner, target, id, field->offset, field->size);
            write_field(field->kind, Reflect_FieldPtr(World_GetRaw(world, target, id), field), v);
        } else if (track->kind == TRACK_CAMERA) {
            const TimelineKey *key = key_before(track, time);
            Entity chosen = key ? Timeline_FindTarget(world, owner, key->text) : ENTITY_NULL;
            if (chosen) cut_to(world, owner, chosen, keep);
        } else if (track->kind == TRACK_ANIMATION && pose) {
            pose_animation(world, owner, track, time, keep);        // posed only for a preview; playing starts clips by Fire
        }
    }
}

void Timeline_Evaluate(World *world, Entity owner, const Timeline *timeline, float time, bool keep) { evaluate(world, owner, timeline, time, keep, false); }
void Timeline_Preview(World *world, Entity owner, const Timeline *timeline, float time) { evaluate(world, owner, timeline, time, true, true); }

// ---------- Playing ----------

void Timeline_Fire(World *world, Entity owner, const Timeline *timeline, float from, float to, const TimelineHooks *hooks) {
    for (int i = 0; i < timeline->track_count; i++) {
        const TimelineTrack *track = &timeline->tracks[i];
        if (track->muted || track->kind == TRACK_PROPERTY || track->kind == TRACK_CAMERA) continue;
        for (int k = 0; k < track->key_count; k++) {
            const TimelineKey *key = &track->keys[k];
            if (!(key->time > from && key->time <= to) || !key->text[0]) continue;
            if (track->kind == TRACK_EVENT) {
                if (hooks && hooks->event) hooks->event(owner, key->text, false, hooks->user);
            } else if (track->kind == TRACK_AUDIO) {
                if (hooks && hooks->audio) hooks->audio(key->text, track->bus[0] ? track->bus : "sfx", key->amount, hooks->user);
            } else if (track->kind == TRACK_ANIMATION) {
                Entity target = Timeline_FindTarget(world, owner, track->target);
                if (!target) continue;
                if (!Animator_Play(world, target, key->text, key->amount)) SpriteAnimator_Play(world, target, key->text);
            }
        }
    }
}

typedef struct { Entity owner; char text[64]; char bus[24]; float volume; bool end, audio; } Happened;
typedef struct { Happened *list; int n, cap; } Happenings;

static void add_happened(Happenings *h, Happened x) {
    if (h->n == h->cap) {
        int cap = h->cap ? h->cap * 2 : 16;
        Happened *grown = realloc(h->list, sizeof *grown * (size_t)cap);
        if (!grown) return;
        h->list = grown; h->cap = cap;
    }
    h->list[h->n++] = x;
}
static void collect_event(Entity owner, const char *name, bool end, void *user) {
    Happened x = { .owner = owner, .end = end };
    copy_text(x.text, sizeof x.text, name);
    add_happened(user, x);
}
static void collect_audio(const char *sound, const char *bus, float volume, void *user) {
    Happened x = { .audio = true, .volume = volume };
    copy_text(x.text, sizeof x.text, sound);
    copy_text(x.bus, sizeof x.bus, bus);
    add_happened(user, x);
}

// ---------- Loaded timelines ----------

typedef struct { char name[128], full[1200]; long mtime, checked; bool ok; Timeline timeline; } Cached;
static Cached **cache;
static int      cache_n, cache_cap;
static char     cache_root[1024];
static long     updates;

const Timeline *Timeline_Asset(const char *root, const char *name) {
    if (!root) root = "";
    if (strcmp(cache_root, root) != 0) {
        for (int i = 0; i < cache_n; i++) free(cache[i]);
        cache_n = 0;
        copy_text(cache_root, sizeof cache_root, root);
    }
    Cached *c = NULL;
    for (int i = 0; i < cache_n && !c; i++) if (strcmp(cache[i]->name, name) == 0) c = cache[i];
    if (!c) {
        if (cache_n == cache_cap) {
            int cap = cache_cap ? cache_cap * 2 : 8;
            Cached **grown = realloc(cache, sizeof *cache * (size_t)cap);
            if (!grown) return NULL;
            cache = grown; cache_cap = cap;
        }
        c = calloc(1, sizeof *c);
        if (!c) return NULL;
        cache[cache_n++] = c;
        copy_text(c->name, sizeof c->name, name);
        const char *rel = Asset_IsRef(name) ? Assets_Resolve(root, name) : name;
        if (rel) {
            bool absolute = rel[0] == '/' || rel[0] == '\\' || (rel[0] && rel[1] == ':');
            if (absolute || !root[0]) copy_text(c->full, sizeof c->full, rel);
            else snprintf(c->full, sizeof c->full, "%s/%s", root, rel);
        }
        c->mtime = -1;
    }
    if (c->mtime == -1 || updates - c->checked >= 30) {         // an edited file is read again
        c->checked = updates;
        long mtime = VirtualFiles_ModTime(c->full);
        if (mtime != c->mtime) { c->mtime = mtime; c->ok = Timeline_Load(&c->timeline, c->full); }
    }
    return c->ok ? &c->timeline : NULL;
}

void Timelines_Update(World *world, const char *root, float dt, const TimelineHooks *hooks) {
    ComponentId id = World_FindComponent(world, "Timeline");
    if (id == COMPONENT_NONE || !World_ComponentCount(world, id)) return;
    updates++;
    Happenings h = { 0 };
    TimelineHooks collect = { collect_event, collect_audio, &h };
    for (Query q = World_Query(world, &id, 1); Query_Next(&q);) {
        CTimeline *c = q.data[0];
        if (!c->asset[0]) continue;
        const Timeline *tl = Timeline_Asset(root, c->asset);
        if (!tl) continue;
        if (!c->playing) {
            if (c->dirty) { Timeline_Evaluate(world, q.entity, tl, c->time, c->restore); c->dirty = false; }
            continue;
        }
        float prev = c->began ? c->time : -1.0f;
        c->began = true;
        c->dirty = false;
        c->time += dt * c->speed;
        if (c->speed < 0 && c->time <= 0) { c->time = 0; c->playing = false; }
        else if (c->speed >= 0 && c->time >= tl->length) {
            Timeline_Fire(world, q.entity, tl, prev, tl->length, &collect);
            if (tl->loop && tl->length > 0) {
                c->time = fmodf(c->time, tl->length);
                prev = -1;
                Timeline_Fire(world, q.entity, tl, prev, c->time, &collect);
            } else {
                c->time = tl->length;
                c->playing = false;
                c->finished = true;
            }
        } else if (c->speed > 0) Timeline_Fire(world, q.entity, tl, prev, c->time, &collect);
        Timeline_Evaluate(world, q.entity, tl, c->time, c->restore);
        if (c->finished) {
            Happened x = { .owner = q.entity, .end = true };
            add_happened(&h, x);
            if (c->restore) Timeline_Restore(world, q.entity);
        }
    }
    for (int i = 0; hooks && i < h.n; i++) {
        const Happened *x = &h.list[i];
        if (x->audio) { if (hooks->audio) hooks->audio(x->text, x->bus, x->volume, hooks->user); }
        else if (hooks->event && World_IsAlive(world, x->owner)) hooks->event(x->owner, x->text, x->end, hooks->user);
    }
    free(h.list);
}

// ---------- For scripts ----------

static CTimeline *component_of(const World *world, Entity e) {
    ComponentId id = World_FindComponent(world, "Timeline");
    return id == COMPONENT_NONE || !World_IsAlive(world, e) ? NULL : World_GetRaw(world, e, id);
}

bool Timeline_Play(World *world, Entity e, bool restart) {
    CTimeline *c = component_of(world, e);
    if (!c) return false;
    if (restart || c->finished) { c->time = 0; c->began = false; c->finished = false; }
    c->playing = true;
    return true;
}

bool Timeline_Pause(World *world, Entity e) {
    CTimeline *c = component_of(world, e);
    if (!c) return false;
    c->playing = false;
    return true;
}

bool Timeline_Stop(World *world, Entity e) {
    CTimeline *c = component_of(world, e);
    if (!c) return false;
    c->playing = false;
    c->time = 0;
    c->began = false;
    c->finished = false;
    if (c->restore) Timeline_Restore(world, e);
    else c->dirty = true;
    return true;
}

bool Timeline_Seek(World *world, Entity e, float seconds) {
    CTimeline *c = component_of(world, e);
    if (!c) return false;
    c->time = seconds > 0 ? seconds : 0;
    c->began = true;
    c->finished = false;
    c->dirty = true;
    return true;
}

bool  Timeline_IsPlaying(const World *world, Entity e) { const CTimeline *c = component_of(world, e); return c && c->playing; }
bool  Timeline_Finished(const World *world, Entity e)  { const CTimeline *c = component_of(world, e); return c && c->finished; }
float Timeline_Time(const World *world, Entity e)      { const CTimeline *c = component_of(world, e); return c ? c->time : 0; }
