// Sprite sheets and the SpriteAnimator (sprite2d.h)
#include "engine/sprite2d.h"
#include "engine/assets.h"
#include "engine/log.h"
#include "engine/scene.h"
#include "engine/vfs.h"
#include "cJSON.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const FieldInfo animator_fields[] = {
    REFLECT_FIELD(CSpriteAnimator, sheet, FIELD_ASSET, .tooltip = "A .sheet file: the picture, its grid and its clips"),
    REFLECT_FIELD(CSpriteAnimator, clip, FIELD_STRING, .tooltip = "The clip's name; empty = the first"),
    REFLECT_FIELD(CSpriteAnimator, speed, FIELD_F32, .min = 0, .max = 20),
    REFLECT_FIELD(CSpriteAnimator, playing, FIELD_BOOL),
    REFLECT_FIELD(CSpriteAnimator, time, FIELD_F32, .flags = FIELD_TRANSIENT | FIELD_HIDDEN),
    REFLECT_FIELD(CSpriteAnimator, position, FIELD_I32, .flags = FIELD_TRANSIENT | FIELD_HIDDEN),
    REFLECT_FIELD(CSpriteAnimator, current, FIELD_STRING, .flags = FIELD_TRANSIENT | FIELD_HIDDEN),
    REFLECT_FIELD(CSpriteAnimator, finished, FIELD_BOOL, .flags = FIELD_TRANSIENT | FIELD_HIDDEN),
};
static const CSpriteAnimator animator_defaults = { .speed = 1, .playing = true, .position = -1 };
const TypeInfo CSpriteAnimatorType = REFLECT_NAMED_TYPE(CSpriteAnimator, "SpriteAnimator", animator_fields, &animator_defaults,
                                                        .tooltip = "Plays a sprite sheet's clips on the Sprite");

// ---------- The file ----------

static const char *string_of(const cJSON *o, const char *key) {
    const char *s = cJSON_GetStringValue(cJSON_GetObjectItemCaseSensitive(o, key));
    return s ? s : "";
}

static double number_of(const cJSON *o, const char *key, double fallback) {
    const cJSON *n = cJSON_GetObjectItemCaseSensitive(o, key);
    return cJSON_IsNumber(n) ? n->valuedouble : fallback;
}

bool SpriteSheet_Load(SpriteSheet *sheet, const char *path) {
    memset(sheet, 0, sizeof *sheet);
    sheet->columns = sheet->rows = 1;
    int size = 0;
    unsigned char *data = VirtualFiles_Exists(path) ? LoadFileData(path, &size) : NULL;
    cJSON *json = data ? cJSON_ParseWithLength((const char *)data, (size_t)size) : NULL;
    if (data) UnloadFileData(data);
    if (!cJSON_IsObject(json)) {
        Log_Warning("Sprite sheet: cannot read %s", path);
        cJSON_Delete(json);
        return false;
    }
    snprintf(sheet->texture, sizeof sheet->texture, "%s", string_of(json, "texture"));
    sheet->columns = (int)number_of(json, "columns", 1);
    sheet->rows = (int)number_of(json, "rows", 1);
    if (sheet->columns < 1) sheet->columns = 1;
    if (sheet->rows < 1) sheet->rows = 1;
    const cJSON *c, *f, *e;
    cJSON_ArrayForEach(c, cJSON_GetObjectItemCaseSensitive(json, "clips")) {
        if (sheet->clip_count == SHEET_CLIPS) break;
        SpriteClip *clip = &sheet->clips[sheet->clip_count++];
        snprintf(clip->name, sizeof clip->name, "%s", string_of(c, "name"));
        clip->fps = (float)number_of(c, "fps", 8);
        clip->loop = !cJSON_IsFalse(cJSON_GetObjectItemCaseSensitive(c, "loop"));
        cJSON_ArrayForEach(f, cJSON_GetObjectItemCaseSensitive(c, "frames"))
            if (clip->frame_count < SHEET_FRAMES && cJSON_IsNumber(f)) clip->frames[clip->frame_count++] = f->valueint;
        cJSON_ArrayForEach(e, cJSON_GetObjectItemCaseSensitive(c, "events")) {
            if (clip->event_count == SHEET_EVENTS) break;
            SpriteEvent *event = &clip->events[clip->event_count++];
            event->at = (int)number_of(e, "at", 0);
            snprintf(event->name, sizeof event->name, "%s", string_of(e, "name"));
        }
    }
    cJSON_Delete(json);
    return true;
}

bool SpriteSheet_Save(const SpriteSheet *sheet, const char *path) {
    cJSON *json = cJSON_CreateObject();
    cJSON_AddStringToObject(json, "texture", sheet->texture);
    cJSON_AddNumberToObject(json, "columns", sheet->columns);
    cJSON_AddNumberToObject(json, "rows", sheet->rows);
    cJSON *clips = cJSON_AddArrayToObject(json, "clips");
    for (int i = 0; i < sheet->clip_count; i++) {
        const SpriteClip *clip = &sheet->clips[i];
        cJSON *c = cJSON_CreateObject();
        cJSON_AddItemToArray(clips, c);
        cJSON_AddStringToObject(c, "name", clip->name);
        cJSON_AddItemToObject(c, "frames", cJSON_CreateIntArray(clip->frames, clip->frame_count));
        cJSON_AddNumberToObject(c, "fps", Reflect_ShortFloat(clip->fps));
        cJSON_AddBoolToObject(c, "loop", clip->loop);
        cJSON *events = clip->event_count ? cJSON_AddArrayToObject(c, "events") : NULL;
        for (int k = 0; k < clip->event_count; k++) {
            cJSON *e = cJSON_CreateObject();
            cJSON_AddItemToArray(events, e);
            cJSON_AddNumberToObject(e, "at", clip->events[k].at);
            cJSON_AddStringToObject(e, "name", clip->events[k].name);
        }
    }
    char *text = Scene_Text(json);
    cJSON_Delete(json);
    bool ok = text && SaveFileText(path, text);
    cJSON_free(text);
    return ok;
}

int SpriteSheet_Clip(const SpriteSheet *sheet, const char *name) {
    if (!name || !name[0]) return sheet->clip_count ? 0 : -1;
    for (int i = 0; i < sheet->clip_count; i++) if (strcmp(sheet->clips[i].name, name) == 0) return i;
    return -1;
}

// ---------- Loaded sheets ----------

typedef struct { char name[128], full[1200]; long mtime, checked; bool ok; SpriteSheet sheet; } CachedSheet;
static CachedSheet **sheets;
static int           sheet_n, sheet_cap;
static char          sheet_root[1024];
static long          updates;            // how many times the animators have been moved on

static const SpriteSheet *cached_sheet(const char *root, const char *name) {
    if (strcmp(sheet_root, root) != 0) {                  // another project: its own sheets
        for (int i = 0; i < sheet_n; i++) free(sheets[i]);
        sheet_n = 0;
        snprintf(sheet_root, sizeof sheet_root, "%s", root);
    }
    CachedSheet *s = NULL;
    for (int i = 0; i < sheet_n && !s; i++) if (strcmp(sheets[i]->name, name) == 0) s = sheets[i];
    if (!s) {
        if (sheet_n == sheet_cap) {
            int cap = sheet_cap ? sheet_cap * 2 : 8;
            CachedSheet **grown = realloc(sheets, sizeof *sheets * (size_t)cap);
            if (!grown) return NULL;
            sheets = grown; sheet_cap = cap;
        }
        s = calloc(1, sizeof *s);
        if (!s) return NULL;
        sheets[sheet_n++] = s;
        snprintf(s->name, sizeof s->name, "%s", name);
        const char *rel = Asset_IsRef(name) ? Assets_Resolve(root, name) : name;
        if (rel) {
            bool absolute = rel[0] == '/' || rel[0] == '\\' || (rel[0] && rel[1] == ':');
            if (absolute || !root[0]) snprintf(s->full, sizeof s->full, "%s", rel);
            else snprintf(s->full, sizeof s->full, "%s/%s", root, rel);
        }
        s->mtime = -1;
    }
    if (s->mtime == -1 || updates - s->checked >= 30) {   // an edited sheet is read again
        s->checked = updates;
        long mtime = VirtualFiles_ModTime(s->full);
        if (mtime != s->mtime) { s->mtime = mtime; s->ok = SpriteSheet_Load(&s->sheet, s->full); }
    }
    return s->ok ? &s->sheet : NULL;
}

// ---------- Playing ----------

typedef struct { Entity entity; char name[64]; bool end; } Happened;
typedef struct { Happened *list; int n, cap; } Happenings;

static void happened(Happenings *h, Entity e, const char *name, bool end) {
    if (h->n == h->cap) {
        int cap = h->cap ? h->cap * 2 : 16;
        Happened *grown = realloc(h->list, sizeof *grown * (size_t)cap);
        if (!grown) return;
        h->list = grown; h->cap = cap;
    }
    Happened *x = &h->list[h->n++];
    x->entity = e; x->end = end;
    snprintf(x->name, sizeof x->name, "%s", name);
}

static void advance(CSpriteAnimator *a, CSprite *s, const SpriteSheet *sheet, Entity e, float dt, Happenings *h) {
    int index = SpriteSheet_Clip(sheet, a->clip);
    if (index < 0) return;
    const SpriteClip *clip = &sheet->clips[index];
    if (!clip->frame_count) return;
    if (strcmp(a->current, clip->name) != 0) {             // a new clip starts at its beginning
        snprintf(a->current, sizeof a->current, "%s", clip->name);
        a->time = 0; a->position = -1; a->finished = false;
    } else if (a->playing && !a->finished) a->time += dt * a->speed;
    float fps = clip->fps > 0 ? clip->fps : 8;
    long step = (long)(a->time * fps);
    bool ended = false;
    if (!clip->loop && step >= clip->frame_count) { step = clip->frame_count - 1; ended = !a->finished; }
    int position = (int)(step % clip->frame_count);
    if (a->playing && (position != a->position || ended)) {
        // every step passed since last time, at most once round the clip
        int count = a->position < 0 ? position + 1 : (position - a->position + clip->frame_count) % clip->frame_count;
        int from = a->position < 0 ? 0 : a->position + 1;
        for (int i = 0; i < count; i++)
            for (int k = 0; k < clip->event_count; k++)
                if (clip->events[k].at == (from + i) % clip->frame_count) happened(h, e, clip->events[k].name, false);
    }
    a->position = position;
    if (ended) { a->finished = true; happened(h, e, clip->name, true); }
    if (sheet->texture[0]) snprintf(s->texture, sizeof s->texture, "%s", sheet->texture);
    s->columns = sheet->columns;
    s->rows = sheet->rows;
    s->frame = clip->frames[position];
}

void SpriteAnimators_Update(World *world, const char *root, float dt, SpriteEventFn fn, void *user) {
    ComponentId ids[] = { World_FindComponent(world, "SpriteAnimator"), World_FindComponent(world, "Sprite") };
    if (ids[0] == COMPONENT_NONE || ids[1] == COMPONENT_NONE || !World_ComponentCount(world, ids[0])) return;
    updates++;
    Happenings h = { 0 };
    for (Query q = World_Query(world, ids, 2); Query_Next(&q);) {
        CSpriteAnimator *a = q.data[0];
        if (!a->sheet[0]) continue;
        const SpriteSheet *sheet = cached_sheet(root ? root : "", a->sheet);
        if (sheet) advance(a, q.data[1], sheet, q.entity, dt, &h);
    }
    for (int i = 0; fn && i < h.n; i++)
        if (World_IsAlive(world, h.list[i].entity)) fn(h.list[i].entity, h.list[i].name, h.list[i].end, user);
    free(h.list);
}

bool SpriteAnimator_Play(World *world, Entity e, const char *clip) {
    CSpriteAnimator *a = World_GetRaw(world, e, World_FindComponent(world, "SpriteAnimator"));
    if (!a) return false;
    if (strcmp(a->clip, clip ? clip : "") != 0 || a->finished) {
        snprintf(a->clip, sizeof a->clip, "%s", clip ? clip : "");
        a->current[0] = 0;                                 // starts over on the next update
        a->finished = false;
    }
    a->playing = true;
    return true;
}

bool SpriteAnimator_Finished(const World *world, Entity e) {
    const CSpriteAnimator *a = World_GetRaw(world, e, World_FindComponent(world, "SpriteAnimator"));
    return a && a->finished;
}
