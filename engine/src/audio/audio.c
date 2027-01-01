// Audio (audio.h): buses, 3D sounds, sources and music over raylib's Sound and Music.
#include "engine/audio.h"
#include "engine/scene.h"
#include "engine/log.h"
#include "engine/app.h"
#include "engine/vfs.h"
#include "engine/savefile.h"
#include <math.h>
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// ---------- Components ----------

static const char *const bus_names[AUDIO_BUS_COUNT] = { "master", "music", "sfx", "voice", "ambient", "ui" };
static const char *rolloff_names[] = { "Linear", "Inverse" };

static const FieldInfo source_fields[] = {
    REFLECT_FIELD(CAudioSource, sound, FIELD_ASSET, .tooltip = "The sound file (.wav, .ogg, .mp3, .flac)"),
    REFLECT_FIELD(CAudioSource, bus, FIELD_ENUM, .enum_names = bus_names, .enum_count = AUDIO_BUS_COUNT,
                  .tooltip = "The volume group: players set these in an options screen"),
    REFLECT_FIELD(CAudioSource, volume, FIELD_F32, .min = 0, .max = 2, .step = 0.05f),
    REFLECT_FIELD(CAudioSource, pitch, FIELD_F32, .min = 0.1f, .max = 4, .step = 0.05f),
    REFLECT_FIELD(CAudioSource, loop, FIELD_BOOL),
    REFLECT_FIELD(CAudioSource, spatial, FIELD_BOOL, .tooltip = "Quieter with distance, panned by where it is. Off: the same in both ears"),
    REFLECT_FIELD(CAudioSource, play_on_start, FIELD_BOOL, .tooltip = "Starts when the game starts"),
    REFLECT_FIELD(CAudioSource, min_distance, FIELD_F32, .min = 0, .max = 1000, .step = 0.5f, .visible_if = "spatial", .tooltip = "Full volume inside this"),
    REFLECT_FIELD(CAudioSource, max_distance, FIELD_F32, .min = 0, .max = 5000, .step = 1, .visible_if = "spatial", .tooltip = "Silent beyond this"),
    REFLECT_FIELD(CAudioSource, rolloff, FIELD_ENUM, .enum_names = rolloff_names, .enum_count = 2, .visible_if = "spatial",
                  .tooltip = "Linear: straight down to silence. Inverse: loud near, then dropping fast"),
};
static const CAudioSource source_defaults = {
    .bus = AUDIO_BUS_SFX, .volume = 1, .pitch = 1, .spatial = true, .play_on_start = true, .min_distance = 2, .max_distance = 40,
};
const TypeInfo CAudioSourceType = REFLECT_NAMED_TYPE(CAudioSource, "AudioSource", source_fields, &source_defaults,
    .tooltip = "Plays a sound from this entity, louder when the listener is near");

static const FieldInfo listener_fields[] = {
    REFLECT_FIELD(CAudioListener, volume, FIELD_F32, .min = 0, .max = 2, .step = 0.05f),
};
static const CAudioListener listener_defaults = { .volume = 1 };
const TypeInfo CAudioListenerType = REFLECT_NAMED_TYPE(CAudioListener, "AudioListener", listener_fields, &listener_defaults,
    .tooltip = "Where the player hears from (default: the main camera). Put it on the player's head");

// ---------- Maths ----------

float Audio_Gain(float d, float min_d, float max_d, int rolloff) {
    if (min_d < 0.01f) min_d = 0.01f;
    if (max_d <= min_d) return d <= min_d ? 1.0f : 0.0f;
    if (d <= min_d) return 1.0f;
    if (d >= max_d) return 0.0f;
    if (rolloff == AUDIO_ROLLOFF_INVERSE) {
        float g = min_d / d;
        float fade = (max_d - d) / (0.25f * (max_d - min_d));       // fades out over the last quarter
        return g * (fade < 1.0f ? fade : 1.0f);
    }
    return 1.0f - (d - min_d) / (max_d - min_d);
}

float Audio_Pan(Vector3 listener, Vector3 right, Vector3 source) {
    Vector3 d = Vector3Subtract(source, listener);
    float len = Vector3Length(d);
    if (len < 0.05f) return 0.0f;
    float p = Vector3DotProduct(Vector3Scale(d, 1.0f / len), right);
    return Clamp(p, -1.0f, 1.0f) * 0.9f;
}

// ---------- State ----------

#define MAX_VOICES 48
#define MAX_SOURCES 128

typedef struct {
    bool     used;
    unsigned gen;
    Sound    alias;
    bool     spatial, loop;
    int      bus;
    float    volume, min_d, max_d;
    int      rolloff;
    Vector3  pos;
    Entity   source;                 // the AudioSource entity that owns it (ENTITY_NULL: a one-shot)
    float    gain, pan;
} Voice;

typedef struct { char path[192]; Sound snd; bool ok; } CachedSound;
typedef struct { Entity e; int handle; bool started, again; } SourceState;       // again: it was playing when its level was parked
typedef struct { Music m; bool valid; char path[192]; float level, rate; bool fading_out; } MusicSlot;

static struct {
    char        root[512];
    char        settings[512];            // the file the buses are kept in ("": none)
    bool        settings_dirty;
    float       settings_wait;            // seconds since the last change (saved once it has been quiet a moment)
    float       bus_volume[AUDIO_BUS_COUNT];
    bool        bus_muted[AUDIO_BUS_COUNT];
    bool        init;
    Voice       voices[MAX_VOICES];
    unsigned    next_gen;
    CachedSound *sounds;                  // grows with the different sounds a game uses
    int         sound_n, sound_cap;
    SourceState sources[MAX_SOURCES];
    int         source_n;
    MusicSlot   music, old_music;
    Vector3     listener, right;
} A;

static void ensure_init(void) {
    if (A.init) return;
    A.init = true;
    for (int i = 0; i < AUDIO_BUS_COUNT; i++) A.bus_volume[i] = 1.0f;
    A.right = (Vector3){ 1, 0, 0 };
}

void Audio_SetRoot(const char *root) { snprintf(A.root, sizeof A.root, "%s", root ? root : ""); }

static int bus_of(const char *name) {
    for (int i = 0; name && i < AUDIO_BUS_COUNT; i++) if (strcmp(name, bus_names[i]) == 0) return i;
    return -1;
}

// ---------- Remembered settings ----------
// A small text file: "EBAUDIO 1", then a line "<bus> <volume> <muted 0 or 1>" for each bus. A line for
// a bus that is not there is skipped, and a bus with no line keeps its value, so files from older and
// newer versions load.

static void changed(void) {
    if (!A.settings[0]) return;
    A.settings_dirty = true;
    A.settings_wait = 0;
}

bool Audio_LoadSettings(void) {
    ensure_init();
    if (!A.settings[0]) return false;
    FILE *f = fopen(A.settings, "r");
    if (!f) return false;
    char line[128];
    bool head = false;
    while (fgets(line, sizeof line, f)) {
        if (!head) { head = strncmp(line, "EBAUDIO", 7) == 0; if (!head) break; continue; }
        char name[32];
        float vol;
        int muted = 0;
        if (sscanf(line, "%31s %f %d", name, &vol, &muted) < 2) continue;
        int b = bus_of(name);
        if (b < 0 || vol != vol) continue;
        A.bus_volume[b] = Clamp(vol, 0.0f, 1.0f);
        A.bus_muted[b] = muted != 0;
    }
    fclose(f);
    A.settings_dirty = false;
    return head;
}

bool Audio_SaveSettings(void) {
    ensure_init();
    A.settings_dirty = false;
    if (!A.settings[0]) return false;
    char folder[512];
    snprintf(folder, sizeof folder, "%s", A.settings);
    char *slash = strrchr(folder, '/');
    if (!slash) slash = strrchr(folder, '\\');
    if (slash) { *slash = 0; if (folder[0] && !SaveFile_MakeFolder(folder)) return false; }
    char tmp[560];
    snprintf(tmp, sizeof tmp, "%s.tmp", A.settings);
    FILE *f = fopen(tmp, "w");
    if (!f) return false;
    fprintf(f, "EBAUDIO 1\n");
    for (int i = 0; i < AUDIO_BUS_COUNT; i++) fprintf(f, "%s %.4f %d\n", bus_names[i], A.bus_volume[i], A.bus_muted[i] ? 1 : 0);
    bool ok = fclose(f) == 0;
    if (ok) {
        remove(A.settings);                       // (Windows will not rename over a file)
        ok = rename(tmp, A.settings) == 0;
    }
    if (!ok) remove(tmp);
    return ok;
}

void Audio_SetSettingsFile(const char *path) {
    ensure_init();
    snprintf(A.settings, sizeof A.settings, "%s", path ? path : "");
    A.settings_dirty = false;
    Audio_LoadSettings();
}

void Audio_ResetBuses(void) {
    ensure_init();
    for (int i = 0; i < AUDIO_BUS_COUNT; i++) { A.bus_volume[i] = 1.0f; A.bus_muted[i] = false; }
    changed();
}

float Audio_BusVolume(const char *bus) { ensure_init(); int b = bus_of(bus); return b < 0 ? 1.0f : A.bus_volume[b]; }
void  Audio_SetBusVolume(const char *bus, float v) {
    ensure_init();
    int b = bus_of(bus);
    if (b < 0) { Log_Warning("Audio: no bus called '%s' (master, music, sfx, voice, ambient, ui)", bus ? bus : ""); return; }
    if (v != v) return;                       // not a number: keep the volume it has
    v = Clamp(v, 0.0f, 1.0f);
    if (v != A.bus_volume[b]) { A.bus_volume[b] = v; changed(); }
}
void Audio_SetBusMuted(const char *bus, bool m) {
    ensure_init();
    int b = bus_of(bus);
    if (b >= 0 && A.bus_muted[b] != m) { A.bus_muted[b] = m; changed(); }
}
bool Audio_BusMuted(const char *bus) { ensure_init(); int b = bus_of(bus); return b >= 0 && A.bus_muted[b]; }

static float bus_gain(int bus) {
    if (A.bus_muted[AUDIO_BUS_MASTER] || A.bus_muted[bus]) return 0.0f;
    return A.bus_volume[AUDIO_BUS_MASTER] * (bus == AUDIO_BUS_MASTER ? 1.0f : A.bus_volume[bus]);
}

static void full_path(const char *rel, char *out, size_t size) {
    if (A.root[0] && rel[0] != '/' && !strchr(rel, ':')) snprintf(out, size, "%s/%s", A.root, rel);
    else snprintf(out, size, "%s", rel);
}

static void device(void) {
    static bool tried;                       // one attempt: a machine without sound stays quiet, not noisy
    if (tried) return;
    tried = true;
    if (!IsAudioDeviceReady()) InitAudioDevice();
    const char *mute = getenv("EB_MUTE");    // the editor's extra player windows are silent
    if (mute && mute[0]) SetMasterVolume(0);
}

static CachedSound *sound_for(const char *rel) {
    for (int i = 0; i < A.sound_n; i++) if (strcmp(A.sounds[i].path, rel) == 0) return A.sounds[i].ok ? &A.sounds[i] : NULL;
    if (App_IsHeadless()) return NULL;       // a server has no speakers: sounds are accepted and ignored
    if (A.sound_n == A.sound_cap) {
        int cap = A.sound_cap ? A.sound_cap * 2 : 128;
        CachedSound *grown = realloc(A.sounds, sizeof *grown * (size_t)cap);
        if (!grown) { Log_Error("Audio: out of memory for another sound"); return NULL; }
        A.sounds = grown; A.sound_cap = cap;
    }
    device();
    CachedSound *c = &A.sounds[A.sound_n++];
    memset(c, 0, sizeof *c);
    snprintf(c->path, sizeof c->path, "%s", rel);
    char full[1024];
    full_path(rel, full, sizeof full);
    if (!VirtualFiles_Exists(full)) { Log_Error("Audio: no sound file %s", rel); return NULL; }
    c->snd = LoadSound(full);
    c->ok = IsSoundValid(c->snd);
    if (!c->ok) Log_Error("Audio: cannot read %s", rel);
    return c->ok ? c : NULL;
}

static void free_voice(Voice *v) {
    if (!v->used) return;
    StopSound(v->alias);
    UnloadSoundAlias(v->alias);
    v->used = false;
}

static int handle_of(int idx) { return (int)((A.voices[idx].gen << 8) | (unsigned)(idx + 1)); }
static Voice *voice_of(int handle) {
    int idx = (handle & 0xFF) - 1;
    if (handle <= 0 || idx < 0 || idx >= MAX_VOICES) return NULL;
    Voice *v = &A.voices[idx];
    return v->used && (v->gen & 0xFFFFFFu) == ((unsigned)handle >> 8) ? v : NULL;
}

static void apply(Voice *v) {
    float gain = v->spatial ? Audio_Gain(Vector3Distance(A.listener, v->pos), v->min_d, v->max_d, v->rolloff) : 1.0f;
    v->gain = gain * v->volume * bus_gain(v->bus);
    v->pan = v->spatial ? Audio_Pan(A.listener, A.right, v->pos) : 0.0f;
    SetSoundVolume(v->alias, v->gain);
    SetSoundPan(v->alias, v->pan);
}

static int start(const char *rel, bool spatial, Vector3 pos, int bus, float volume, float min_d, float max_d, int rolloff, bool loop,
                 float pitch, Entity source) {
    ensure_init();
    if (!rel || !rel[0]) return 0;
    CachedSound *c = sound_for(rel);
    if (!c) return 0;
    int idx = -1;
    for (int i = 0; i < MAX_VOICES; i++) if (!A.voices[i].used) { idx = i; break; }
    if (idx < 0) {                                           // all busy: take the quietest one-shot
        float lowest = 1e9f;
        for (int i = 0; i < MAX_VOICES; i++)
            if (!A.voices[i].loop && A.voices[i].source == ENTITY_NULL && A.voices[i].gain < lowest) { lowest = A.voices[i].gain; idx = i; }
        if (idx < 0) return 0;
        free_voice(&A.voices[idx]);
    }
    Voice *v = &A.voices[idx];
    unsigned gen = (++A.next_gen) & 0xFFFFFFu;
    if (!gen) gen = ++A.next_gen & 0xFFFFFFu;
    *v = (Voice){ .used = true, .gen = gen, .alias = LoadSoundAlias(c->snd), .spatial = spatial, .loop = loop,
                  .bus = bus < 0 ? AUDIO_BUS_SFX : bus, .volume = volume, .min_d = min_d > 0 ? min_d : 2.0f,
                  .max_d = max_d > 0 ? max_d : 40.0f, .rolloff = rolloff, .pos = pos, .source = source };
    SetSoundPitch(v->alias, pitch > 0 ? pitch : 1.0f);
    apply(v);
    PlaySound(v->alias);
    return handle_of(idx);
}

int Audio_Play(const char *sound, const char *bus, float volume) {
    return start(sound, false, (Vector3){ 0 }, bus_of(bus), volume > 0 ? volume : 1.0f, 0, 0, 0, false, 1.0f, ENTITY_NULL);
}
int Audio_PlayAt(const char *sound, Vector3 pos, const char *bus, float volume, float min_d, float max_d) {
    return start(sound, true, pos, bus_of(bus), volume > 0 ? volume : 1.0f, min_d, max_d, 0, false, 1.0f, ENTITY_NULL);
}
int Audio_PlayLoop(const char *sound, Vector3 pos, const char *bus, float volume, float min_d, float max_d) {
    return start(sound, true, pos, bus_of(bus), volume > 0 ? volume : 1.0f, min_d, max_d, 0, true, 1.0f, ENTITY_NULL);
}
void Audio_Stop(int handle) { Voice *v = voice_of(handle); if (v) free_voice(v); }
bool Audio_IsPlaying(int handle) { Voice *v = voice_of(handle); return v && (v->loop || IsSoundPlaying(v->alias)); }
void Audio_SetPosition(int handle, Vector3 p) { Voice *v = voice_of(handle); if (v) { v->pos = p; apply(v); } }
void Audio_SetVolume(int handle, float volume) { Voice *v = voice_of(handle); if (v) { v->volume = volume; apply(v); } }
int  Audio_VoiceCount(void) { int n = 0; for (int i = 0; i < MAX_VOICES; i++) n += A.voices[i].used; return n; }

bool Audio_DebugVoice(int handle, float *gain, float *pan) {
    Voice *v = voice_of(handle);
    if (!v) return false;
    if (gain) *gain = v->gain;
    if (pan) *pan = v->pan;
    return true;
}

// ---------- Music ----------

static void slot_free(MusicSlot *s) {
    if (s->valid) { StopMusicStream(s->m); UnloadMusicStream(s->m); }
    memset(s, 0, sizeof *s);
}

void Audio_PlayMusic(const char *rel, float fade) {
    ensure_init();
    if (!rel || !rel[0]) { Audio_StopMusic(fade); return; }
    if (A.music.valid && strcmp(A.music.path, rel) == 0 && !A.music.fading_out) return;     // already on
    if (App_IsHeadless()) return;
    char full[1024];
    full_path(rel, full, sizeof full);
    if (!VirtualFiles_Exists(full)) { Log_Error("Audio: no music file %s", rel); return; }
    device();
    Music m = LoadMusicStream(full);
    if (!IsMusicValid(m)) { Log_Error("Audio: cannot read %s", rel); return; }
    if (A.music.valid) {                                      // the playing one fades out (a still-fading one is dropped)
        slot_free(&A.old_music);
        A.old_music = A.music;
        A.old_music.fading_out = true;
        A.old_music.rate = fade > 0 ? A.old_music.level / fade : 1e9f;
    }
    memset(&A.music, 0, sizeof A.music);
    A.music.m = m;
    A.music.m.looping = true;
    A.music.valid = true;
    snprintf(A.music.path, sizeof A.music.path, "%s", rel);
    A.music.level = fade > 0 ? 0.0f : 1.0f;
    A.music.rate = fade > 0 ? 1.0f / fade : 1e9f;
    PlayMusicStream(A.music.m);
    SetMusicVolume(A.music.m, A.music.level * bus_gain(AUDIO_BUS_MUSIC));
}

void Audio_StopMusic(float fade) {
    if (!A.music.valid) return;
    slot_free(&A.old_music);
    A.old_music = A.music;
    A.old_music.fading_out = true;
    A.old_music.rate = fade > 0 ? A.old_music.level / fade : 1e9f;
    memset(&A.music, 0, sizeof A.music);
}

bool Audio_MusicPlaying(void) { return A.music.valid && IsMusicStreamPlaying(A.music.m); }

static void music_step(float dt) {
    if (A.music.valid) {
        A.music.level = fminf(1.0f, A.music.level + A.music.rate * dt);
        UpdateMusicStream(A.music.m);
        SetMusicVolume(A.music.m, A.music.level * bus_gain(AUDIO_BUS_MUSIC));
    }
    if (A.old_music.valid) {
        A.old_music.level -= A.old_music.rate * dt;
        if (A.old_music.level <= 0.0f) { slot_free(&A.old_music); return; }
        UpdateMusicStream(A.old_music.m);
        SetMusicVolume(A.old_music.m, A.old_music.level * bus_gain(AUDIO_BUS_MUSIC));
    }
}

// ---------- Sources ----------

static Vector3 world_pos(const World *world, Entity entity) {
    ComponentId wt = World_FindComponent(world, "WorldTransform");
    const CWorldTransform *t = wt == COMPONENT_NONE ? NULL : World_GetRaw(world, entity, wt);
    return t ? (Vector3){ t->matrix.m12, t->matrix.m13, t->matrix.m14 } : (Vector3){ 0 };
}

static SourceState *state_of(Entity entity, bool make) {
    for (int i = 0; i < A.source_n; i++) if (A.sources[i].e == entity) return &A.sources[i];
    if (!make || A.source_n >= MAX_SOURCES) return NULL;
    A.sources[A.source_n] = (SourceState){ .e = entity };
    return &A.sources[A.source_n++];
}

static int start_source(const World *world, Entity entity, const CAudioSource *c) {
    return start(c->sound, c->spatial, world_pos(world, entity), c->bus, c->volume > 0 ? c->volume : 1.0f, c->min_distance, c->max_distance,
                 c->rolloff, c->loop, c->pitch, entity);
}

void Audio_PlaySource(const World *world, Entity entity) {
    ComponentId id = World_FindComponent(world, CAudioSourceType.name);
    const CAudioSource *c = id == COMPONENT_NONE ? NULL : World_GetRaw(world, entity, id);
    SourceState *s = c ? state_of(entity, true) : NULL;
    if (!s) return;
    if (voice_of(s->handle)) Audio_Stop(s->handle);
    s->handle = start_source(world, entity, c);
    s->started = true;
}

void Audio_StopSource(const World *world, Entity entity) {
    (void)world;
    SourceState *s = state_of(entity, false);
    if (s) { Audio_Stop(s->handle); s->handle = 0; }
}

// ---------- The frame ----------

static void find_listener(World *world) {
    ComponentId lid = World_FindComponent(world, CAudioListenerType.name);
    if (lid != COMPONENT_NONE) {
        Query q = World_Query(world, &lid, 1);
        if (Query_Next(&q)) {
            ComponentId wt = World_FindComponent(world, "WorldTransform");
            const CWorldTransform *t = wt == COMPONENT_NONE ? NULL : World_GetRaw(world, q.entity, wt);
            if (t) {
                A.listener = (Vector3){ t->matrix.m12, t->matrix.m13, t->matrix.m14 };
                A.right = Vector3Normalize((Vector3){ t->matrix.m0, t->matrix.m1, t->matrix.m2 });      // the entity's +X
                return;
            }
        }
    }
    Camera3D cam;
    if (Scene_MainCamera(world, &cam)) {
        Vector3 fwd = Vector3Normalize(Vector3Subtract(cam.target, cam.position));
        A.listener = cam.position;
        if (cam.projection == CAMERA_ORTHOGRAPHIC) A.listener = cam.target;   // 2D: ears in the plane, not at the lens
        Vector3 r = Vector3CrossProduct(fwd, cam.up);
        A.right = Vector3Length(r) > 1e-4f ? Vector3Normalize(r) : (Vector3){ 1, 0, 0 };
    } else {
        A.listener = (Vector3){ 0 };
        A.right = (Vector3){ 1, 0, 0 };
    }
}

void Audio_Update(World *world, float dt) {
    ensure_init();
    if (!world) return;
    find_listener(world);

    // Sources: start the ones that play on start, move the voices with their entities, drop what is gone
    ComponentId sid = World_FindComponent(world, CAudioSourceType.name);
    if (sid != COMPONENT_NONE) {
        for (Query q = World_Query(world, &sid, 1); Query_Next(&q);) {
            const CAudioSource *c = q.data[0];
            SourceState *s = state_of(q.entity, true);
            if (!s) continue;
            if ((!s->started && c->play_on_start) || s->again) { s->handle = start_source(world, q.entity, c); }
            s->started = true;
            s->again = false;
            Voice *v = voice_of(s->handle);
            if (v) { v->pos = world_pos(world, q.entity); v->volume = c->volume > 0 ? c->volume : 1.0f; }
        }
    }
    for (int i = 0; i < A.source_n;) {
        SourceState *s = &A.sources[i];
        if (World_IsParked(world, s->e)) {                       // silent until its level is back
            if (voice_of(s->handle)) { s->again = true; Audio_Stop(s->handle); }
            s->handle = 0;
            i++;
        } else if (!World_IsAlive(world, s->e)) { Audio_Stop(A.sources[i].handle); A.sources[i] = A.sources[--A.source_n]; }
        else i++;
    }

    for (int i = 0; i < MAX_VOICES; i++) {
        Voice *v = &A.voices[i];
        if (!v->used) continue;
        if (!v->loop && !IsSoundPlaying(v->alias)) { free_voice(v); continue; }
        if (v->loop && !IsSoundPlaying(v->alias)) PlaySound(v->alias);          // loops restart (the device was busy)
        apply(v);
    }
    music_step(dt);
    if (A.settings_dirty && (A.settings_wait += dt) >= 0.5f) Audio_SaveSettings();
}

void Audio_StopAll(void) {
    if (A.settings_dirty) Audio_SaveSettings();
    for (int i = 0; i < MAX_VOICES; i++) free_voice(&A.voices[i]);
    slot_free(&A.music);
    slot_free(&A.old_music);
    for (int i = 0; i < A.sound_n; i++) if (A.sounds[i].ok) UnloadSound(A.sounds[i].snd);
    A.sound_n = 0;
    free(A.sounds); A.sounds = NULL; A.sound_cap = 0;
    A.source_n = 0;
}

void Audio_Shutdown(void) { Audio_StopAll(); }
