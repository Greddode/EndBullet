#include "network/session.h"
#include "engine/character.h"
#include "engine/physics2d.h"
#include "engine/prefab.h"
#include "engine/log.h"
#include <raymath.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Shared entities. Each has an object here on every machine, with the newest value of
// everything that is sent about it (its FIELDS). A field is decided by one machine, the host
// or the entity's owner; that machine compares it with the world every tick, and what changed
// becomes DIRTY for the peers who have to hear of it.
//
// Fields go in SNAPSHOTS, fast messages that may get lost. What a snapshot told is no longer
// dirty, but the snapshot is remembered; if the other side does not say in time that it came,
// its fields are dirty again and go out with the value they have by then. So everybody ends
// up with the right values, and nothing waits for something old to be repeated.
//
// New and destroyed entities, named values and messages are reliable messages (session.c).

#define PEER_BANDWIDTH   (256 * 1024)       // bytes a second of snapshots to one peer, at most
#define FIELD_BYTES      900                // of one field, at most: it has to fit in a snapshot
#define OBJECTS_MESSAGE  (32 * 1024)        // new entities go in messages of about this size
#define NOT_SHARED       0xFFFFFFFFu        // CNetworkEntity.id: cannot be (logged); as a parent: not a shared entity
#define SPAWNED          0x80000000u        // ids of entities the host placed; scene entities have their scene id
#define GONE             0xFFFFFFFFu        // in the table: a removed id
#define BIT(f)           ((uint64_t)1 << (f))

static const FieldInfo fields[] = {
    REFLECT_FIELD(CNetworkEntity, owner_moves, FIELD_BOOL, .tooltip = "The player who owns it decides where it is (their character). Off: the host does"),
    REFLECT_FIELD(CNetworkEntity, sync_transform, FIELD_BOOL, .tooltip = "Share its position and rotation"),
    REFLECT_FIELD(CNetworkEntity, sync_scale, FIELD_BOOL, .tooltip = "Share its scale"),
    REFLECT_FIELD(CNetworkEntity, smooth, FIELD_BOOL, .tooltip = "Glide between updates instead of jumping", .visible_if = "sync_transform"),
    REFLECT_FIELD(CNetworkEntity, components, FIELD_STRING, .tooltip = "Components whose fields the host shares, by name: Health, Light"),
    REFLECT_FIELD(CNetworkEntity, owner_components, FIELD_STRING, .tooltip = "Components whose fields its owner shares: Animator"),
    REFLECT_FIELD(CNetworkEntity, rate, FIELD_F32, .min = 0, .max = 120, .tooltip = "Updates a second at most (0: every network tick)"),
    REFLECT_FIELD(CNetworkEntity, far_distance, FIELD_F32, .min = 0, .max = 100000, .tooltip = "Metres from a player's own entity beyond which they get one update a second (0: never)"),
    REFLECT_FIELD(CNetworkEntity, max_speed, FIELD_F32, .min = 0, .max = 1000, .tooltip = "The host refuses to let its owner move it faster, falling included (m/s; 0: not checked)", .visible_if = "owner_moves"),
    REFLECT_FIELD(CNetworkEntity, keep_without_owner, FIELD_BOOL, .tooltip = "When its owner leaves the game it stays, and the host has it. Off: it goes with them"),
    REFLECT_FIELD(CNetworkEntity, id, FIELD_U32, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
    REFLECT_FIELD(CNetworkEntity, owner, FIELD_I32, .flags = FIELD_READONLY | FIELD_TRANSIENT, .tooltip = "The player it belongs to; 0 is the host"),
    REFLECT_FIELD(CNetworkEntity, remote, FIELD_BOOL, .flags = FIELD_HIDDEN | FIELD_TRANSIENT),
};
static const CNetworkEntity defaults = { .sync_transform = true, .smooth = true };
const TypeInfo CNetworkEntityType = REFLECT_NAMED_TYPE(CNetworkEntity, "NetworkEntity", fields, &defaults,
    .tooltip = "Shares this entity between the players of a multiplayer game");

bool Network_IsRemote(const World *world, Entity entity) {
    ComponentId id = World_FindComponent(world, "NetworkEntity");
    const CNetworkEntity *n = id == COMPONENT_NONE ? NULL : World_GetRaw(world, entity, id);
    return n && n->remote;
}

static CNetworkEntity *component(const NetSession *s, Entity e) {
    return e && World_IsAlive(s->world, e) ? World_GetRaw(s->world, e, s->network) : NULL;
}
static CTransform *transform(const NetSession *s, Entity e) {
    return e && World_IsAlive(s->world, e) ? World_GetRaw(s->world, e, s->transform) : NULL;
}

// ---------- Objects by id ----------

static uint32_t slot_for(const NetSession *s, uint32_t id) { return (id * 2654435761u) & (s->table_room - 1); }

static int find_index(const NetSession *s, uint32_t id) {
    if (!id || id == NOT_SHARED || !s->table_room) return -1;
    for (uint32_t i = slot_for(s, id); s->table[i]; i = (i + 1) & (s->table_room - 1))
        if (s->table[i] != GONE && s->objects[s->table[i] - 1].id == id) return (int)s->table[i] - 1;
    return -1;
}

NetObject *Objects_Find(const NetSession *s, uint32_t id) {
    int i = find_index(s, id);
    return i < 0 ? NULL : &s->objects[i];
}

static void table_put(NetSession *s, int index) {
    uint32_t i = slot_for(s, s->objects[index].id);
    while (s->table[i] && s->table[i] != GONE) i = (i + 1) & (s->table_room - 1);
    if (!s->table[i]) s->table_used++;
    s->table[i] = (uint32_t)index + 1;
}

static bool table_grow(NetSession *s) {
    if ((s->table_used + 1) * 2 <= s->table_room) return true;
    uint32_t live = 0;
    for (int i = 0; i < s->object_count; i++) live += s->objects[i].kind != OBJECT_FREE;
    uint32_t room = 256;
    while (room < (live + 1) * 4) room *= 2;
    uint32_t *bigger = calloc(room, sizeof *bigger);
    if (!bigger) return false;
    free(s->table);
    s->table = bigger;
    s->table_room = room;
    s->table_used = 0;
    for (int i = 0; i < s->object_count; i++) if (s->objects[i].kind != OBJECT_FREE) table_put(s, i);
    return true;
}

// A new object, or -1. Pointers to others are no longer good afterwards.
static int object_new(NetSession *s, uint32_t id, NetObjectKind kind) {
    int at = 0;
    if (s->object_count < s->object_room) at = s->object_count;
    else while (at < s->object_count && s->objects[at].kind != OBJECT_FREE) at++;
    if (at == s->object_room) {
        int room = s->object_room ? s->object_room * 2 : 64;
        NetObject *bigger = realloc(s->objects, (size_t)room * sizeof *bigger);
        if (!bigger) return -1;
        s->objects = bigger;
        s->object_room = room;
    }
    if (!table_grow(s)) return -1;
    if (at == s->object_count) s->object_count++;
    s->objects[at] = (NetObject){ .kind = kind, .id = id, .rotation = { 0, 0, 0, 1 }, .scale = { 1, 1, 1 } };
    table_put(s, at);
    for (int i = 0; i < TRANSPORT_MAX_PEERS; i++)               // nothing of what had this slot before
        if (at < s->peers[i].object_room) s->peers[i].objects[at] = (NetPeerObject){ 0 };
    return at;
}

static void object_free(NetSession *s, int index) {
    NetObject *o = &s->objects[index];
    for (uint32_t i = slot_for(s, o->id); s->table[i]; i = (i + 1) & (s->table_room - 1))
        if (s->table[i] == (uint32_t)index + 1) { s->table[i] = GONE; break; }
    free(o->fields);
    free(o->values);
    free(o->field_seen);
    Values_Clear(&o->named);
    *o = (NetObject){ 0 };
}

void Objects_PeerReset(NetSession *s, int peer) {
    NetPeer *p = &s->peers[peer];
    if (p->sent) for (int i = 0; i < NET_SNAPSHOTS; i++) free(p->sent[i].items);
    free(p->sent);
    free(p->objects);
    *p = (NetPeer){ 0 };
}

void Objects_Clear(NetSession *s) {
    for (int i = 0; i < s->object_count; i++) {
        if (s->objects[i].kind == OBJECT_FREE) continue;
        CNetworkEntity *n = component(s, s->objects[i].entity);
        if (n) { n->id = 0; n->owner = 0; n->remote = false; }
        object_free(s, i);
    }
    s->object_count = 0;
    if (s->table) memset(s->table, 0, s->table_room * sizeof *s->table);
    s->table_used = 0;
    for (int i = 0; i < TRANSPORT_MAX_PEERS; i++) {
        NetPeer *p = &s->peers[i];
        if (p->objects) memset(p->objects, 0, (size_t)p->object_room * sizeof *p->objects);
        if (p->sent) for (int k = 0; k < NET_SNAPSHOTS; k++) p->sent[k].count = 0;
    }
}

static NetPeerObject *peer_object(NetPeer *p, int index) {
    if (index >= p->object_room) {
        int room = p->object_room ? p->object_room : 64;
        while (room <= index) room *= 2;
        NetPeerObject *bigger = realloc(p->objects, (size_t)room * sizeof *bigger);
        if (!bigger) return NULL;
        memset(bigger + p->object_room, 0, (size_t)(room - p->object_room) * sizeof *bigger);
        p->objects = bigger;
        p->object_room = room;
    }
    return &p->objects[index];
}

// ---------- Who decides what ----------

static uint64_t all_fields(const NetObject *o) {
    uint64_t m = BIT(FIELD_NET_OWNER) | BIT(FIELD_NET_PARENT);
    if (o->sync_transform) m |= BIT(FIELD_NET_TRANSFORM);
    if (o->sync_scale) m |= BIT(FIELD_NET_SCALE);
    for (int i = 0; i < o->field_count; i++) m |= BIT(FIELD_NET_FIRST + i);
    return m;
}

static uint64_t owner_fields(const NetObject *o) {              // the ones its owner decides
    uint64_t m = o->owner_moves ? BIT(FIELD_NET_TRANSFORM) | BIT(FIELD_NET_SCALE) : 0;
    for (int i = 0; i < o->field_count; i++) if (o->fields[i].by_owner) m |= BIT(FIELD_NET_FIRST + i);
    return m & all_fields(o);
}

static uint64_t decided_here(const NetSession *s, const NetObject *o) {
    if (s->mode == SESSION_CLIENT) return o->owner == s->me ? owner_fields(o) : 0;
    return o->owner == s->me ? all_fields(o) : all_fields(o) & ~owner_fields(o);
}

// What this machine tells that peer about it. A client tells the host what it decides; the
// host tells a client everything but what that client decides itself.
static uint64_t told_to(const NetSession *s, const NetObject *o, int peer) {
    if (s->mode == SESSION_CLIENT) return decided_here(s, o);
    return o->owner == peer + 1 ? all_fields(o) & ~owner_fields(o) : all_fields(o);
}

static void make_dirty(NetSession *s, int index, uint64_t mask, int except_peer) {
    if (!mask || s->objects[index].announce) return;            // a new one is told as a whole
    for (int i = 0; i < TRANSPORT_MAX_PEERS; i++) {
        if (i == except_peer || !s->peers[i].ready) continue;
        uint64_t m = mask & told_to(s, &s->objects[index], i);
        NetPeerObject *p = m ? peer_object(&s->peers[i], index) : NULL;
        if (p) p->dirty |= m;
    }
}

static void update_role(NetSession *s, NetObject *o) {
    CNetworkEntity *n = component(s, o->entity);
    if (!n) return;
    n->owner = o->owner;
    n->remote = o->sync_transform && !(decided_here(s, o) & BIT(FIELD_NET_TRANSFORM));
}

// ---------- The fields of components ----------

static bool shareable(const char *name) {
    static const char *const not[] = { "Name", "Transform", "WorldTransform", "Hierarchy", "Prefab", "NetworkEntity", "Script" };
    for (size_t i = 0; i < sizeof not / sizeof *not; i++) if (strcmp(name, not[i]) == 0) return false;
    return true;
}

static uint32_t hash_bytes(uint32_t h, const void *data, size_t size) {
    const uint8_t *p = data;
    for (size_t i = 0; i < size; i++) h = (h ^ p[i]) * 16777619u;
    return h;
}

typedef struct { NetField list[NET_MAX_FIELDS]; int count; uint32_t bytes, layout; } FieldList;

static bool add_fields(FieldList *l, ComponentId id, const TypeInfo *t, uint32_t base, bool by_owner) {
    for (int i = 0; i < t->field_count; i++) {
        const FieldInfo *f = &t->fields[i];
        if (f->flags & FIELD_TRANSIENT) continue;
        if (f->kind == FIELD_STRUCT) {
            if (f->type && !add_fields(l, id, f->type, base + f->offset, by_owner)) return false;
            continue;
        }
        if (l->count == NET_MAX_FIELDS - FIELD_NET_FIRST) return false;
        if (f->size > FIELD_BYTES) { Log_Warning("Network: %s.%s is too big to share", t->name, f->name); continue; }
        l->list[l->count++] = (NetField){ id, base + f->offset, f->size, f->count, l->bytes, f->kind, f->enum_count, by_owner };
        l->bytes += f->size;
        uint32_t shape[4] = { (uint32_t)f->kind, f->size, f->count, by_owner };
        l->layout = hash_bytes(l->layout, f->name, strlen(f->name));
        for (int k = 0; k < 4; k++) {
            uint8_t b[4] = { (uint8_t)shape[k], (uint8_t)(shape[k] >> 8), (uint8_t)(shape[k] >> 16), (uint8_t)(shape[k] >> 24) };
            l->layout = hash_bytes(l->layout, b, 4);
        }
    }
    return true;
}

// Reads "Health, Light" into fields. On the host what cannot be shared is left out of the list;
// a client has to have it all.
static void list_components(NetSession *s, Entity e, char *names, size_t size, bool by_owner, FieldList *l) {
    char text[128], good[128] = "";
    snprintf(text, sizeof text, "%s", names);
    for (char *at = text; *at;) {
        at += strspn(at, ", ;");
        size_t n = strcspn(at, ", ;");
        if (!n) break;
        bool more = at[n] != '\0';
        at[n] = '\0';
        ComponentId id = World_FindComponent(s->world, at);
        const TypeInfo *t = id == COMPONENT_NONE ? Reflect_Find(at) : NULL;
        if (t) id = World_RegisterComponent(s->world, t);
        const char *problem = NULL;
        int before = l->count;
        if (!shareable(at)) problem = "is not shared this way";
        else if (id == COMPONENT_NONE) problem = "is no component this game has";
        else if (s->mode != SESSION_CLIENT && !World_Has(s->world, e, id)) problem = "is not on the entity";
        else if (!add_fields(l, id, World_ComponentType(s->world, id), 0, by_owner)) { problem = "has too many fields"; l->count = before; }
        if (problem) {                                          // once, not for every copy of a prefab
            uint32_t h = hash_bytes(hash_bytes(2166136261u, at, strlen(at)), Scene_Name(s->world, e), strlen(Scene_Name(s->world, e)));
            if (s->warned != h) Log_Warning("Network: \"%s\" of %s's NetworkEntity %s", at, Scene_Name(s->world, e), problem);
            s->warned = h;
        } else snprintf(good + strlen(good), sizeof good - strlen(good), "%s%s", good[0] ? "," : "", at);
        at += n + (more ? 1 : 0);
    }
    snprintf(names, size, "%s", good);
}

static bool build_fields(NetSession *s, NetObject *o) {
    FieldList l = { .layout = 2166136261u };
    list_components(s, o->entity, o->components, sizeof o->components, false, &l);
    list_components(s, o->entity, o->owner_components, sizeof o->owner_components, true, &l);
    o->field_seen = calloc((size_t)(FIELD_NET_FIRST + l.count), sizeof *o->field_seen);
    o->fields = l.count ? malloc((size_t)l.count * sizeof *o->fields) : NULL;
    o->values = l.bytes ? calloc(l.bytes, 1) : NULL;
    if (!o->field_seen || (l.count && !o->fields) || (l.bytes && !o->values)) return false;
    if (l.count) memcpy(o->fields, l.list, (size_t)l.count * sizeof *o->fields);
    o->field_count = l.count;
    o->layout = l.layout;
    return true;
}

static uint32_t id_of(const NetSession *s, Entity e) {
    const CNetworkEntity *n = component(s, e);
    return n && n->id != NOT_SHARED ? n->id : 0;
}

// The field as the world has it: entities as ids, text with nothing after its end
static bool read_world_field(const NetSession *s, const NetObject *o, const NetField *f, uint8_t *out) {
    const uint8_t *c = World_GetRaw(s->world, o->entity, f->component);
    if (!c) return false;
    memcpy(out, c + f->offset, f->size);
    if (f->kind == FIELD_STRING || f->kind == FIELD_ASSET) {
        size_t n = 0;
        while (n < f->size - 1 && out[n]) n++;
        memset(out + n, 0, f->size - n);
    } else if (f->kind == FIELD_ENTITY) {
        for (uint32_t i = 0; i < f->count; i++) {
            Entity e;
            memcpy(&e, out + i * 4, 4);
            uint32_t id = id_of(s, e);
            memcpy(out + i * 4, &id, 4);
        }
    }
    return true;
}

static void write_world_field(NetSession *s, NetObject *o, const NetField *f) {
    if (!World_IsAlive(s->world, o->entity)) return;
    uint8_t *c = World_AddRaw(s->world, o->entity, f->component);
    if (!c) return;
    if (f->kind != FIELD_ENTITY) { memcpy(c + f->offset, o->values + f->at, f->size); return; }
    for (uint32_t i = 0; i < f->count; i++) {
        uint32_t id;
        memcpy(&id, o->values + f->at + i * 4, 4);
        Entity e = Session_Find(s, id);
        if (id && !e) o->unresolved = true;
        memcpy(c + f->offset + i * 4, &e, 4);
    }
}

// Compares what this machine decides with the world, keeps it, and returns the fields that changed
static uint64_t take_changes(NetSession *s, NetObject *o) {
    uint64_t here = decided_here(s, o), changed = 0;
    if (here & BIT(FIELD_NET_PARENT)) {
        Entity p = Scene_Parent(s->world, o->entity);
        uint32_t id = p ? id_of(s, p) : 0;
        if (p && !id) id = NOT_SHARED;
        if (id != o->parent) { o->parent = id; changed |= BIT(FIELD_NET_PARENT); }
    }
    const CTransform *t = transform(s, o->entity);
    if (t && (here & BIT(FIELD_NET_TRANSFORM))) {
        Vector3 p = t->position;
        Quaternion r = QuaternionNormalize(t->rotation);
        float sign = r.x * o->rotation.x + r.y * o->rotation.y + r.z * o->rotation.z + r.w * o->rotation.w < 0 ? -1.0f : 1.0f;
        float dx = r.x * sign - o->rotation.x, dy = r.y * sign - o->rotation.y, dz = r.z * sign - o->rotation.z, dw = r.w * sign - o->rotation.w;
        bool moved = Vector3LengthSqr(Vector3Subtract(p, o->position)) > 1e-7f || dx * dx + dy * dy + dz * dz + dw * dw > 1e-8f;
        if (moved && isfinite(p.x + p.y + p.z + r.x + r.y + r.z + r.w)) {
            o->position = p;
            o->rotation = r;
            o->sampled = s->now;
            changed |= BIT(FIELD_NET_TRANSFORM);
        }
    }
    if (t && (here & BIT(FIELD_NET_SCALE)) && memcmp(&t->scale, &o->scale, sizeof o->scale) != 0) {
        o->scale = t->scale;
        changed |= BIT(FIELD_NET_SCALE);
    }
    for (int i = 0; i < o->field_count; i++) {
        const NetField *f = &o->fields[i];
        uint8_t v[FIELD_BYTES];
        if (!(here & BIT(FIELD_NET_FIRST + i)) || !read_world_field(s, o, f, v)) continue;
        if (memcmp(v, o->values + f->at, f->size) == 0) continue;
        memcpy(o->values + f->at, v, f->size);
        changed |= BIT(FIELD_NET_FIRST + i);
    }
    return changed;
}

// ---------- Fields as bytes ----------

static void put_mask(ByteWriter *w, uint64_t m) {               // 7 bits a byte: most are short
    for (; m >= 0x80; m >>= 7) Bytes_PutU8(w, (uint8_t)(m | 0x80));
    Bytes_PutU8(w, (uint8_t)m);
}
static uint64_t get_mask(ByteReader *r) {
    uint64_t m = 0;
    for (int shift = 0; shift < 64; shift += 7) {
        uint8_t b = Bytes_U8(r);
        m |= (uint64_t)(b & 0x7F) << shift;
        if (!(b & 0x80)) return m;
    }
    r->ok = false;
    return 0;
}

static void put_vector(ByteWriter *w, Vector3 v) { Bytes_PutF32(w, v.x); Bytes_PutF32(w, v.y); Bytes_PutF32(w, v.z); }
static Vector3 get_vector(ByteReader *r) {
    Vector3 v;
    v.x = Bytes_F32(r); v.y = Bytes_F32(r); v.z = Bytes_F32(r);
    if (!isfinite(v.x) || !isfinite(v.y) || !isfinite(v.z)) r->ok = false;
    return v;
}

// A rotation in 6 bytes: which part is the largest, and the other three in 15 bits each
static void put_rotation(ByteWriter *w, Quaternion q) {
    float v[4] = { q.x, q.y, q.z, q.w };
    int largest = 0;
    for (int i = 1; i < 4; i++) if (fabsf(v[i]) > fabsf(v[largest])) largest = i;
    float sign = v[largest] < 0 ? -1.0f : 1.0f;
    uint64_t bits = (uint64_t)largest;
    for (int i = 0; i < 4; i++) {
        if (i == largest) continue;
        float unit = v[i] * sign * 0.70710678f + 0.5f;           // -0.7071 .. 0.7071 to 0 .. 1
        unit = unit < 0 ? 0 : unit > 1 ? 1 : unit;
        bits = (bits << 15) | (uint64_t)(unit * 32766.0f + 0.5f);     // even, so that 0 is exactly 0
    }
    Bytes_PutU32(w, (uint32_t)bits);
    Bytes_PutU16(w, (uint16_t)(bits >> 32));
}
static Quaternion get_rotation(ByteReader *r) {
    uint64_t bits = Bytes_U32(r);
    bits |= (uint64_t)Bytes_U16(r) << 32;
    int largest = (int)(bits >> 45) & 3;
    float v[4], rest = 1;
    for (int i = 3; i >= 0; i--) {
        if (i == largest) continue;
        v[i] = ((float)(bits & 0x7FFF) / 32766.0f - 0.5f) * 1.41421356f;
        rest -= v[i] * v[i];
        bits >>= 15;
    }
    v[largest] = sqrtf(rest > 0 ? rest : 0);
    return QuaternionNormalize((Quaternion){ v[0], v[1], v[2], v[3] });
}

static void put_field(const NetSession *s, const NetObject *o, int field, ByteWriter *w) {
    switch (field) {
    case FIELD_NET_OWNER:  Bytes_PutU8(w, (uint8_t)o->owner); return;
    case FIELD_NET_PARENT: Bytes_PutU32(w, o->parent); return;
    case FIELD_NET_SCALE:  put_vector(w, o->scale); return;
    case FIELD_NET_TRANSFORM: {
        double age = (s->now - o->sampled) * 1000;
        Bytes_PutU16(w, o->epoch);
        Bytes_PutU16(w, (uint16_t)(age < 0 ? 0 : age > 65535 ? 65535 : age));
        put_vector(w, o->position);
        put_rotation(w, o->rotation);
        return;
    }
    }
    const NetField *f = &o->fields[field - FIELD_NET_FIRST];
    const uint8_t *v = o->values + f->at;
    if (f->kind == FIELD_STRING || f->kind == FIELD_ASSET) {
        size_t n = strlen((const char *)v);
        Bytes_PutU16(w, (uint16_t)n);
        Bytes_PutBytes(w, v, (int)n);
    } else if (f->kind == FIELD_BOOL || f->kind == FIELD_COLOR) {
        Bytes_PutBytes(w, v, (int)f->size);
    } else {
        for (uint32_t i = 0; i + 4 <= f->size; i += 4) { uint32_t x; memcpy(&x, v + i, 4); Bytes_PutU32(w, x); }
    }
}

// Reads one component field into out, checked: the other side may be broken or hostile
static bool get_value(ByteReader *r, const NetField *f, uint8_t *out) {
    memset(out, 0, f->size);
    switch (f->kind) {
    case FIELD_STRING: case FIELD_ASSET: {
        uint32_t n = Bytes_U16(r);
        if (n >= f->size) return r->ok = false;
        Bytes_Get(r, out, (int)n);
        return r->ok && !memchr(out, 0, n) && !(f->kind == FIELD_ASSET && n && !Net_SafePath((const char *)out));
    }
    case FIELD_BOOL:
        for (uint32_t i = 0; i < f->size; i++) out[i] = Bytes_U8(r) != 0;
        return r->ok;
    case FIELD_COLOR:
        Bytes_Get(r, out, (int)f->size);
        return r->ok;
    default: break;
    }
    bool good = true, real = f->kind == FIELD_F32 || f->kind == FIELD_VEC2 || f->kind == FIELD_VEC3 || f->kind == FIELD_VEC4 || f->kind == FIELD_QUAT;
    for (uint32_t i = 0; i + 4 <= f->size; i += 4) {
        uint32_t x = Bytes_U32(r);
        float v;
        memcpy(&v, &x, 4);
        if (real && !isfinite(v)) good = false;
        if (f->kind == FIELD_ENUM && x >= (uint32_t)(f->enum_count > 0 ? f->enum_count : 1)) good = false;
        memcpy(out + i, &x, 4);
    }
    return r->ok && good;
}

// Writes as many of the mask's fields as fit and returns which. Nothing is written if none does.
static uint64_t put_fields(const NetSession *s, const NetObject *o, uint64_t mask, ByteWriter *w) {
    uint8_t body[TRANSPORT_MAX_MESSAGE / 16];
    int room = w->cap - w->len - 10;                            // (the mask takes up to 10 bytes)
    if (room <= 0) return 0;
    ByteWriter b = Bytes_Writer(body, room < (int)sizeof body ? room : (int)sizeof body);
    uint64_t written = 0;
    for (int f = 0; f < FIELD_NET_FIRST + o->field_count; f++) {
        if (!(mask & BIT(f))) continue;
        int before = b.len;
        put_field(s, o, f, &b);
        if (!b.ok) { b.ok = true; b.len = before; continue; }   // a smaller one may still fit
        written |= BIT(f);
    }
    if (!written) return 0;
    put_mask(w, written);
    Bytes_PutBytes(w, body, b.len);
    return written;
}

// ---------- Movement from another machine ----------

static double tick_of(const NetSession *s, const NetObject *o) {
    double tick = 1.0 / s->tick_rate;
    return o->rate > 0 && 1.0 / o->rate > tick ? 1.0 / o->rate : tick;
}

static void place(NetSession *s, NetObject *o, Vector3 position, Quaternion rotation) {
    CTransform *t = transform(s, o->entity);
    if (t) { t->position = position; t->rotation = rotation; }
}

static void jump(NetSession *s, NetObject *o) {                 // there at once, no gliding
    o->sample_count = 0;
    o->settled = true;
    place(s, o, o->position, o->rotation);
}

static void add_sample(NetSession *s, NetObject *o) {
    if (!o->smooth) { jump(s, o); return; }
    NetSample *last = o->sample_count ? &o->samples[o->sample_count - 1] : NULL;
    if (last && o->sampled <= last->time) {                     // our idea of its clock moved a little: it is still the newest
        last->position = o->position;
        last->rotation = o->rotation;
        o->settled = false;
        return;
    }
    double tick = tick_of(s, o);
    // It stood still for a while: it sets off now, not back when we last heard of it
    bool rested = !last || o->sampled - last->time > tick * 2.5;
    if (rested) {
        const CTransform *t = transform(s, o->entity);
        if (!t) return;
        NetSample from = last ? *last : (NetSample){ 0, t->position, t->rotation };
        from.time = o->sampled - tick;
        if (o->settled) o->sample_count = 0;
        if (o->sample_count < NET_SAMPLES - 1) o->samples[o->sample_count++] = from;
    }
    if (o->sample_count == NET_SAMPLES) memmove(o->samples, o->samples + 1, (size_t)--o->sample_count * sizeof *o->samples);
    o->samples[o->sample_count++] = (NetSample){ o->sampled, o->position, o->rotation };
    o->settled = false;
}

void Objects_Smooth(NetSession *s) {
    double dt = s->now - s->smoothed;
    s->smoothed = s->now;
    if (!Session_IsOnline(s)) return;
    for (int i = 0; i < s->object_count; i++) {
        NetObject *o = &s->objects[i];
        if (o->kind == OBJECT_FREE) continue;
        if (o->unresolved) {                                    // something it names may have come meanwhile
            o->unresolved = false;
            for (int k = 0; k < o->field_count; k++) if (o->fields[k].kind == FIELD_ENTITY && !(decided_here(s, o) & BIT(FIELD_NET_FIRST + k))) write_world_field(s, o, &o->fields[k]);
            Entity p = Session_Find(s, o->parent);
            if (o->parent && o->parent != NOT_SHARED && !(decided_here(s, o) & BIT(FIELD_NET_PARENT)) && World_IsAlive(s->world, o->entity)) {
                if (!p) o->unresolved = true;
                else if (Scene_Parent(s->world, o->entity) != p) { Scene_SetParent(s->world, o->entity, p, ENTITY_NULL, false); jump(s, o); }
            }
        }
        if (o->settled || !o->sample_count) continue;
        CTransform *t = transform(s, o->entity);
        if (!t) continue;
        // Behind the newest by enough that the next one is normally here before it is needed,
        // even with one lost on the way. What an owner decides comes in two steps.
        const NetPeer *from = &s->peers[s->mode == SESSION_CLIENT ? 0 : o->owner > 0 ? o->owner - 1 : 0];
        double ticks = s->mode == SESSION_CLIENT && o->owner_moves && o->owner != 0 ? 3 : 2;
        double delay = ticks * tick_of(s, o) + 2 * from->jitter;
        double at = s->now - (delay > 1 ? 1 : delay);
        int k = 0;
        while (k < o->sample_count - 1 && o->samples[k + 1].time <= at) k++;
        Vector3 before = t->position;
        const NetSample *a = &o->samples[k];
        if (k == o->sample_count - 1) {
            t->position = a->position;
            t->rotation = a->rotation;
            o->settled = at >= a->time;
        } else if (at > a->time) {
            const NetSample *b = a + 1;
            float f = (float)((at - a->time) / (b->time - a->time));
            t->position = Vector3Lerp(a->position, b->position, f);
            t->rotation = QuaternionSlerp(a->rotation, b->rotation, f);
        }
        if (k > 0) { o->sample_count -= k; memmove(o->samples, o->samples + k, (size_t)o->sample_count * sizeof *o->samples); }

        // A character walked by someone else still says how fast it goes, for its animation
        if (dt <= 0) continue;
        CCharacter *c = s->character == COMPONENT_NONE ? NULL : World_GetRaw(s->world, o->entity, s->character);
        CBody2D *b = s->body2d == COMPONENT_NONE ? NULL : World_GetRaw(s->world, o->entity, s->body2d);
        if (!c && !b) continue;
        Vector3 v = o->settled ? (Vector3){ 0 } : Vector3Scale(Vector3Subtract(t->position, before), (float)(1 / dt));
        float blend = o->settled ? 1 : 1 - expf(-20 * (float)dt);
        if (c) {
            c->velocity = Vector3Lerp(c->velocity, v, blend);
            c->vertical_speed = c->velocity.y;
            c->grounded = fabsf(c->vertical_speed) < 1.0f;
        }
        if (b) {
            b->velocity = Vector2Lerp(b->velocity, (Vector2){ v.x, v.y }, blend);
            b->on_floor = fabsf(b->velocity.y) < 1.0f;
        }
    }
}

// Host: an owner says their entity is somewhere else now. False: it cannot have got there.
static bool speed_allowed(NetSession *s, NetObject *o, Vector3 to) {
    if (o->max_speed <= 0) return true;
    float most = o->max_speed + 1;                              // a second's worth, and a metre for good measure
    if (o->allowance_time == 0) o->allowance = most;
    else o->allowance += (float)(s->now - o->allowance_time) * o->max_speed * 1.25f;
    o->allowance_time = s->now;
    if (o->allowance > most) o->allowance = most;
    float d = Vector3Distance(o->position, to);
    if (d > o->allowance) return false;
    o->allowance -= d;
    return true;
}

// ---------- Fields from another machine ----------

// Host: tells the owner, who moves it, where it is now. A handover: they are its new owner,
// and may have missed the last news of it.
static void tell_owner_where(NetSession *s, const NetObject *o, bool handover) {
    if (o->owner < 1 || !s->peers[o->owner - 1].ready) return;
    uint8_t b[64];
    ByteWriter w = Bytes_Writer(b, sizeof b);
    Bytes_PutU8(&w, MSG_TELEPORT);
    Bytes_PutU32(&w, o->id);
    Bytes_PutU16(&w, o->epoch);
    Bytes_PutU8(&w, handover);
    put_vector(&w, o->position);
    put_rotation(&w, o->rotation);
    Transport_Send(s->transport, o->owner - 1, b, w.len);
}

static void owner_changed(NetSession *s, int index, int owner) {
    NetObject *o = &s->objects[index];
    int before = o->owner;
    if (before == owner) return;
    uint64_t theirs = owner_fields(o);
    o->owner = owner;
    o->allowance_time = 0;
    if (s->mode != SESSION_CLIENT) for (int f = 0; f < FIELD_NET_FIRST + o->field_count; f++) o->field_seen[f] = 0;   // another machine's count
    if (s->mode == SESSION_CLIENT) { if (owner == s->me) make_dirty(s, index, theirs, -1); }
    else {
        make_dirty(s, index, BIT(FIELD_NET_OWNER), -1);
        if (before > 0) {
            NetPeer *p = &s->peers[before - 1];
            NetPeerObject *po = p->ready && !o->announce ? peer_object(p, index) : NULL;
            if (po) po->dirty |= theirs;                        // they had decided it: now they have to be told
        }
        if (!o->announce && (theirs & BIT(FIELD_NET_TRANSFORM))) tell_owner_where(s, o, true);
    }
    if (decided_here(s, o) & BIT(FIELD_NET_TRANSFORM)) { o->sample_count = 0; o->settled = true; }
    update_role(s, o);
    Entity e = o->entity;
    if (!o->announce && World_IsAlive(s->world, e)) Net_Emit(s, NET_EVENT_OWNER, owner, e, NULL, NULL);
}

// Reads the fields of one object and applies the ones that are newer than what we have and
// not ours to decide. sequence 0: everything counts (a new entity).
// False if the bytes make no sense. *again: the host decides something that we think is ours,
// so the news that it is not is still on its way, and the host has to repeat this after it.
static bool read_fields(NetSession *s, int index, ByteReader *r, uint32_t sequence, int peer, double sent_at, bool *again) {
    NetObject *o = &s->objects[index];
    uint64_t mask = get_mask(r), changed = 0;
    bool host = s->mode != SESSION_CLIENT;
    uint64_t allowed = host ? (o->owner == peer + 1 ? owner_fields(o) : 0) : all_fields(o) & ~decided_here(s, o);
    if (!sequence) allowed = all_fields(o);
    if (mask & ~(FIELD_NET_FIRST + o->field_count >= 64 ? ~(uint64_t)0 : BIT(FIELD_NET_FIRST + o->field_count) - 1)) return false;
    int owner = o->owner;
    for (int f = 0; f < FIELD_NET_FIRST + o->field_count; f++) {
        if (!(mask & BIT(f))) continue;
        bool take = (allowed & BIT(f)) && (!sequence || sequence > o->field_seen[f]);
        if (!host && !(allowed & BIT(f))) *again = true;
        if (f == FIELD_NET_OWNER) {
            int v = Bytes_U8(r);
            if (!r->ok || v >= NETWORK_MAX_PLAYERS) return false;
            if (!take) continue;
            owner = v;                                          // it comes first, and says who decides the rest
            if (!host && sequence) allowed = v == s->me ? all_fields(o) & ~owner_fields(o) : all_fields(o);
        } else if (f == FIELD_NET_PARENT) {
            uint32_t v = Bytes_U32(r);
            if (!r->ok) return false;
            if (take && v != o->parent) {
                o->parent = v;
                if (v == 0 && World_IsAlive(s->world, o->entity) && Scene_Parent(s->world, o->entity)) {
                    Scene_SetParent(s->world, o->entity, ENTITY_NULL, ENTITY_NULL, false);
                    o->sample_count = 0;                        // the old places were relative to the old parent
                } else if (v && v != NOT_SHARED) { o->unresolved = true; o->sample_count = 0; }
            }
        } else if (f == FIELD_NET_SCALE) {
            Vector3 v = get_vector(r);
            if (!r->ok) return false;
            if (take) {
                CTransform *t = transform(s, o->entity);
                o->scale = v;
                if (t) t->scale = v;
            }
        } else if (f == FIELD_NET_TRANSFORM) {
            uint16_t epoch = Bytes_U16(r);
            double age = Bytes_U16(r) / 1000.0;
            Vector3 position = get_vector(r);
            Quaternion rotation = get_rotation(r);
            if (!r->ok) return false;
            if (!take) continue;
            bool teleported = epoch != o->epoch;
            if (sequence && (uint16_t)(epoch - o->epoch) >= 0x8000) continue;       // from before it was put elsewhere
            if (host && !speed_allowed(s, o, position)) {
                if (s->now - o->refused > 0.25) {
                    o->refused = s->now;
                    CTransform *t = transform(s, o->entity);
                    Log_Info("Network: %s moved too fast; put back", s->players[o->owner].name);
                    if (t) { t->position = o->position; Session_Teleport(s, o->entity, Scene_WorldPosition(s->world, o->entity), &o->rotation); }
                }
                continue;
            }
            o->epoch = epoch;
            o->position = position;
            o->rotation = rotation;
            o->sampled = sent_at - age;
            if (teleported || !sequence) jump(s, o);
            else add_sample(s, o);
        } else {
            const NetField *nf = &o->fields[f - FIELD_NET_FIRST];
            uint8_t v[FIELD_BYTES];
            bool good = get_value(r, nf, v);
            if (!r->ok) return false;
            if (!take || !good) continue;
            memcpy(o->values + nf->at, v, nf->size);
            write_world_field(s, o, nf);
        }
        if (take) { changed |= BIT(f); if (sequence) o->field_seen[f] = sequence; }
    }
    if (host && peer >= 0) make_dirty(s, index, changed, peer);             // the others hear of it from us
    if (!sequence) o->owner = owner;
    else if (owner != o->owner) owner_changed(s, index, owner);
    else if (!host && owner == s->me && (changed & BIT(FIELD_NET_OWNER))) make_dirty(s, index, owner_fields(o), -1);
    return true;                                                // (it was someone else's for a moment, who missed what we said)
}

// ---------- New entities, on the host ----------

static int share(NetSession *s, Entity e, uint32_t id, NetObjectKind kind) {
    int index = object_new(s, id, kind);
    if (index < 0) return -1;
    NetObject *o = &s->objects[index];
    CNetworkEntity *n = component(s, e);
    o->entity = e;
    o->announce = true;
    o->owner_moves = n->owner_moves;
    o->sync_transform = n->sync_transform && transform(s, e);
    o->sync_scale = n->sync_scale && transform(s, e);
    o->smooth = n->smooth;
    o->keep = n->keep_without_owner;
    o->rate = n->rate;
    o->far_distance = n->far_distance;
    o->max_speed = n->max_speed;
    o->settled = true;
    snprintf(o->components, sizeof o->components, "%s", n->components);
    snprintf(o->owner_components, sizeof o->owner_components, "%s", n->owner_components);
    ComponentId prefab = World_FindComponent(s->world, "Prefab");
    const CPrefab *p = prefab == COMPONENT_NONE ? NULL : World_GetRaw(s->world, e, prefab);
    if (p && kind != OBJECT_CHILD) snprintf(o->prefab, sizeof o->prefab, "%s", p->path);
    n->id = id;
    if (!build_fields(s, o)) { Log_Error("Network: out of memory"); object_free(s, index); n->id = NOT_SHARED; return -1; }
    take_changes(s, o);
    update_role(s, o);
    return index;
}

static uint32_t new_id(NetSession *s) {
    uint32_t id;
    do id = SPAWNED | (s->next_id++ & 0x7FFFFFFF); while (id == NOT_SHARED || id == SPAWNED || Objects_Find(s, id));
    return id;
}

// The entities under root that have a NetworkEntity, numbered as they come in the tree. The
// numbers are the same on every machine, since every machine has the same prefab.
typedef void (*TreeFn)(NetSession *s, Entity e, int number, void *user);
static void walk_tree(NetSession *s, Entity e, int *number, TreeFn fn, void *user) {
    for (Entity c = Scene_FirstChild(s->world, e), next; c; c = next) {
        next = Scene_NextSibling(s->world, c);
        if (component(s, c)) fn(s, c, ++*number, user);
        if (World_IsAlive(s->world, c)) walk_tree(s, c, number, fn, user);
    }
}

static void share_child(NetSession *s, Entity e, int number, void *user) {
    CNetworkEntity *n = component(s, e);
    if (n->id && n->id != NOT_SHARED && Session_Find(s, n->id) == e) return;
    int i = share(s, e, new_id(s), OBJECT_CHILD);
    if (i >= 0) { s->objects[i].root = *(const uint32_t *)user; s->objects[i].index = number; }
}

void Objects_RegisterNew(NetSession *s, bool level_start) {
    Entity list[256];
    for (;;) {                                                  // (sharing one may share others with it)
        int n = 0;
        for (Query q = World_Query(s->world, &s->network, 1); n < 256 && Query_Next(&q);) {
            const CNetworkEntity *c = q.data[0];
            if (c->id == 0 || (c->id != NOT_SHARED && Session_Find(s, c->id) != q.entity)) list[n++] = q.entity;     // (a copy has its original's id)
        }
        if (!n) return;
        ComponentId prefab = World_FindComponent(s->world, "Prefab");
        for (int i = n - 1; i >= 0; i--) {
            CNetworkEntity *c = component(s, list[i]);
            if (!c || (c->id == NOT_SHARED) || (c->id && Session_Find(s, c->id) == list[i])) continue;
            c->id = NOT_SHARED;                                 // until it is
            if (level_start) {
                uint32_t id = Scene_Id(s->world, list[i]);
                if (id && !Objects_Find(s, id)) share(s, list[i], id, OBJECT_SCENE);
                else Log_Error("Network: %s has no scene id of its own; it is not shared", Scene_Name(s->world, list[i]));
                continue;
            }
            Entity root = list[i];
            for (Entity p = root; p; p = Scene_Parent(s->world, p)) if (component(s, p) && !(component(s, p)->id && component(s, p)->id != NOT_SHARED)) root = p;
            if (prefab == COMPONENT_NONE || !World_Has(s->world, root, prefab)) {
                Log_Error("Network: %s is not shared: an entity made while playing has to come from a prefab with a NetworkEntity on its top entity",
                          Scene_Name(s->world, list[i]));
                continue;
            }
            uint32_t id = new_id(s);
            if (share(s, root, id, OBJECT_PREFAB) < 0) continue;
            int number = 0;
            walk_tree(s, root, &number, share_child, &id);
        }
    }
}

static void put_object(NetSession *s, NetObject *o, ByteWriter *w) {
    Bytes_PutU32(w, o->id);
    Bytes_PutU8(w, (uint8_t)o->kind);
    Bytes_PutString(w, o->prefab);
    Bytes_PutU32(w, o->root);
    Bytes_PutU16(w, (uint16_t)o->index);
    Bytes_PutU8(w, (uint8_t)(o->owner_moves | o->sync_transform << 1 | o->sync_scale << 2 | o->smooth << 3));
    Bytes_PutF32(w, o->rate);
    Bytes_PutString(w, o->components);
    Bytes_PutString(w, o->owner_components);
    Bytes_PutU32(w, o->layout);
    int at = w->len;
    Bytes_PutU16(w, 0);
    put_fields(s, o, all_fields(o), w);
    if (w->ok) { int n = w->len - at - 2; w->buf[at] = (uint8_t)n; w->buf[at + 1] = (uint8_t)(n >> 8); }
    Values_Write(&o->named, w);
}

// Tells one peer (or with -1 all that are ready) about objects: the new ones, or all of them
static void send_objects(NetSession *s, int peer, bool only_new) {
    ByteWriter w = Bytes_Writer(s->scratch, NET_SCRATCH);
    for (int pass = 0; pass < 2; pass++)                        // what a prefab holds comes after the prefab
        for (int i = 0; i <= s->object_count; i++) {
            NetObject *o = i < s->object_count ? &s->objects[i] : NULL;
            bool last = !o && pass == 1;
            if (o && (o->kind == OBJECT_FREE || (o->kind == OBJECT_CHILD) != (pass == 1) || (only_new && !o->announce))) continue;
            if (o && !component(s, o->entity)) continue;        // it is gone already; the next tick notices
            if (w.len && (last || w.len > OBJECTS_MESSAGE)) {
                for (int k = 0; k < TRANSPORT_MAX_PEERS; k++)
                    if (peer == k || (peer < 0 && s->peers[k].ready)) Transport_Send(s->transport, k, w.buf, w.len);
                w.len = 0;
            }
            if (!o) continue;
            if (!w.len) { Bytes_PutU8(&w, MSG_OBJECTS); Bytes_PutU16(&w, s->level_number); }
            if (o->announce) take_changes(s, o);
            put_object(s, o, &w);
        }
    if (!w.ok) Log_Error("Network: an entity has too much to share");
}

void Objects_Announce(NetSession *s) {
    bool any = false;
    for (int i = 0; i < s->object_count && !any; i++) any = s->objects[i].kind != OBJECT_FREE && s->objects[i].announce;
    if (!any) return;
    send_objects(s, -1, true);
    for (int i = 0; i < s->object_count; i++) s->objects[i].announce = false;
}

void Objects_SendAll(NetSession *s, int peer) {
    Objects_RegisterNew(s, false);
    Objects_Announce(s);
    send_objects(s, peer, false);
    uint8_t b[4];
    ByteWriter w = Bytes_Writer(b, sizeof b);
    Bytes_PutU8(&w, MSG_OBJECTS_END);
    Bytes_PutU16(&w, s->level_number);
    Transport_Send(s->transport, peer, b, w.len);
    NetPeer *p = &s->peers[peer];
    if (p->objects) memset(p->objects, 0, (size_t)p->object_room * sizeof *p->objects);
    if (p->sent) for (int k = 0; k < NET_SNAPSHOTS; k++) p->sent[k].count = 0;
    p->ready = true;
}

// ---------- New entities, on a client ----------

typedef struct { int number; Entity found; } FindNumber;
static void match_number(NetSession *s, Entity e, int number, void *user) {
    (void)s;
    FindNumber *f = user;
    if (number == f->number) f->found = e;
}

static void drop_unshared_child(NetSession *s, Entity e, int number, void *user) {
    (void)number; (void)user;
    CNetworkEntity *n = component(s, e);
    if (n && !n->id) Scene_DestroyTree(s->world, e);
}

typedef struct { uint32_t id; Entity entity; } SceneEntity;
static int by_scene_id(const void *a, const void *b) {
    uint32_t x = ((const SceneEntity *)a)->id, y = ((const SceneEntity *)b)->id;
    return x < y ? -1 : x > y;
}

static Entity place_prefab(NetSession *s, const char *path) {
    size_t n = strlen(path), e = strlen(PREFAB_EXT);
    bool ok = Net_SafePath(path) && (strncmp(path, "guid:", 5) == 0 || (n > e && strcmp(path + n - e, PREFAB_EXT) == 0));
    Entity root = ok ? Prefab_Spawn(s->world, s->root, path, ENTITY_NULL, (Vector3){ 0 }) : ENTITY_NULL;
    if (!root) Log_Error("Network: the host placed the prefab \"%s\", which this machine cannot", path);
    return root;
}

void Objects_Read(NetSession *s, ByteReader *r) {
    if (Bytes_U16(r) != s->level_number || !r->ok) return;
    // The scene's entities that are not matched yet, by their ids
    int count = 0, new_count = 0;
    SceneEntity *scene = malloc((World_ComponentCount(s->world, s->network) + 1) * sizeof *scene);
    uint32_t *placed = malloc((size_t)(r->len / 16 + 1) * sizeof *placed);          // an object takes more bytes than that
    if (!scene || !placed) { free(scene); free(placed); return; }
    for (Query q = World_Query(s->world, &s->network, 1); Query_Next(&q);)
        if (((CNetworkEntity *)q.data[0])->id == 0) scene[count++] = (SceneEntity){ Scene_Id(s->world, q.entity), q.entity };
    qsort(scene, (size_t)count, sizeof *scene, by_scene_id);

    while (r->ok && r->pos < r->len) {
        uint32_t id = Bytes_U32(r), root;
        uint8_t kind = Bytes_U8(r), flags;
        char prefab[128], components[128], owner_components[128];
        Bytes_String(r, prefab, sizeof prefab);
        root = Bytes_U32(r);
        int number = Bytes_U16(r);
        flags = Bytes_U8(r);
        float rate = Bytes_F32(r);
        Bytes_String(r, components, sizeof components);
        Bytes_String(r, owner_components, sizeof owner_components);
        uint32_t layout = Bytes_U32(r);
        int state = Bytes_U16(r), state_end = r->pos + state;
        if (!r->ok || state_end > r->len || !id || id == NOT_SHARED || kind < OBJECT_SCENE || kind > OBJECT_CHILD) { r->ok = false; break; }
        if (Objects_Find(s, id)) { r->ok = false; break; }

        Entity e = ENTITY_NULL;
        if (kind == OBJECT_SCENE) {
            SceneEntity key = { id, ENTITY_NULL }, *found = bsearch(&key, scene, (size_t)count, sizeof *scene, by_scene_id);
            if (found && component(s, found->entity) && !component(s, found->entity)->id) e = found->entity;
            else if (prefab[0]) e = place_prefab(s, prefab);
            else Log_Error("Network: the host's level has a shared entity that this machine's does not; are the files the same?");
        } else if (kind == OBJECT_PREFAB) {
            e = place_prefab(s, prefab);
        } else {
            NetObject *top = Objects_Find(s, root);
            FindNumber f = { number, ENTITY_NULL };
            int n = 0;
            if (top && World_IsAlive(s->world, top->entity)) walk_tree(s, top->entity, &n, match_number, &f);
            e = f.found;
        }
        CNetworkEntity *n = component(s, e);
        if (e && (!n || n->id)) { if (kind == OBJECT_PREFAB) Log_Error("Network: %s has no NetworkEntity on this machine", prefab); e = ENTITY_NULL; n = NULL; }
        int index = object_new(s, id, (NetObjectKind)kind);
        if (index < 0) break;
        NetObject *o = &s->objects[index];
        o->entity = e;
        o->root = root;
        o->index = number;
        o->owner_moves = flags & 1;
        o->sync_transform = (flags & 2) != 0;
        o->sync_scale = (flags & 4) != 0;
        o->smooth = (flags & 8) != 0;
        o->rate = rate > 0 && rate < 1000 ? rate : 0;
        o->settled = true;
        o->parent = NOT_SHARED;
        snprintf(o->prefab, sizeof o->prefab, "%s", prefab);
        snprintf(o->components, sizeof o->components, "%s", components);
        snprintf(o->owner_components, sizeof o->owner_components, "%s", owner_components);
        if (n) n->id = id;
        if (!build_fields(s, o)) { object_free(s, index); if (n) n->id = 0; break; }
        o->mismatch = o->layout != layout;
        if (o->mismatch) Log_Error("Network: the components of %s are not the same here as on the host; their fields are not shared", e ? Scene_Name(s->world, e) : prefab);
        else {
            bool again = false;
            ByteReader fields_reader = Bytes_Reader(r->buf + r->pos, state);
            if (!read_fields(s, index, &fields_reader, 0, 0, s->now, &again)) o->mismatch = true;
        }
        r->pos = state_end;
        update_role(s, o);
        Values_Read(&o->named, r);
        if (kind == OBJECT_PREFAB && e) placed[new_count++] = id;
    }
    if (!r->ok) Log_Error("Network: the host sent entities that make no sense");
    free(scene);
    Objects_Smooth(s);                                          // parents that came later in the same message
    Scene_UpdateTransforms(s->world);
    uint32_t generation = s->generation;
    for (int i = 0; i < new_count && s->generation == generation; i++) {
        NetObject *o = Objects_Find(s, placed[i]);
        if (!o || !World_IsAlive(s->world, o->entity)) continue;
        int number = 0;
        walk_tree(s, o->entity, &number, drop_unshared_child, NULL);        // the host's lost these before we came
        o = Objects_Find(s, placed[i]);
        if (o) Net_Emit(s, NET_EVENT_SPAWNED, o->owner, o->entity, NULL, NULL);
    }
    free(placed);
}

void Objects_DropUnshared(NetSession *s) {
    for (;;) {
        Entity list[256];
        int n = 0;
        for (Query q = World_Query(s->world, &s->network, 1); n < 256 && Query_Next(&q);)
            if (((CNetworkEntity *)q.data[0])->id == 0) list[n++] = q.entity;
        if (!n) return;
        for (int i = 0; i < n; i++) if (World_IsAlive(s->world, list[i])) Scene_DestroyTree(s->world, list[i]);
    }
}

// ---------- Going ----------

void Objects_Despawn(NetSession *s, uint32_t id) {
    int i = find_index(s, id);
    if (i < 0) return;
    Entity e = s->objects[i].entity;
    object_free(s, i);
    if (e && World_IsAlive(s->world, e)) Scene_DestroyTree(s->world, e);
}

static void send_despawn(NetSession *s, uint32_t id) {
    uint8_t b[8];
    ByteWriter w = Bytes_Writer(b, sizeof b);
    Bytes_PutU8(&w, MSG_DESPAWN);
    Bytes_PutU32(&w, id);
    for (int i = 0; i < TRANSPORT_MAX_PEERS; i++) if (s->peers[i].ready) Transport_Send(s->transport, i, b, w.len);
}

// player's entities, or with -1 everybody's but the host's, go or become the host's
static void take_over(NetSession *s, int player, bool prefabs_go) {
    for (int i = 0; i < s->object_count; i++) {
        NetObject *o = &s->objects[i];
        if (o->kind == OBJECT_FREE) continue;
        bool theirs = player >= 0 ? o->owner == player : o->owner != 0;
        if (o->kind == OBJECT_PREFAB && (prefabs_go || (theirs && !o->keep))) {
            if (World_IsAlive(s->world, o->entity)) Scene_DestroyTree(s->world, o->entity);     // the next tick tells everyone
        } else if (theirs) owner_changed(s, i, 0);
    }
}

void Objects_PlayerLeft(NetSession *s, int player) { take_over(s, player, false); }

void Objects_AfterLeaving(NetSession *s, bool was_client) {
    take_over(s, -1, was_client);
    for (int i = 0; i < s->object_count; i++) {
        NetObject *o = &s->objects[i];
        if (o->kind == OBJECT_FREE) continue;
        if (!component(s, o->entity)) { object_free(s, i); continue; }
        o->sample_count = 0;
        o->settled = true;
        update_role(s, o);
    }
}

// ---------- Snapshots ----------

static NetSnapshot *begin_snapshot(NetSession *s, NetPeer *p, ByteWriter *w, uint8_t *buffer) {
    if (!p->sent && !(p->sent = calloc(NET_SNAPSHOTS, sizeof *p->sent))) return NULL;
    uint32_t sequence = ++p->sequence;
    *w = Bytes_Writer(buffer, TRANSPORT_MAX_FAST);
    Bytes_PutU8(w, MSG_SNAPSHOT);
    Bytes_PutU16(w, s->level_number);
    Bytes_PutU32(w, sequence);
    Bytes_PutU32(w, (uint32_t)(uint64_t)(s->now * 1000));
    Bytes_PutU32(w, p->newest);
    Bytes_PutU32(w, (uint32_t)p->received);
    Bytes_PutU32(w, (uint32_t)(p->received >> 32));
    return &p->sent[sequence % NET_SNAPSHOTS];
}

static void tell_again(NetSession *s, NetPeer *p, NetSnapshot *n) {
    int peer = (int)(p - s->peers);
    for (int i = 0; i < n->count; i++) {
        int index = (int)n->items[i].object;
        if (index >= s->object_count || s->objects[index].kind == OBJECT_FREE) continue;
        NetPeerObject *po = peer_object(p, index);
        if (po) po->dirty |= n->items[i].mask & told_to(s, &s->objects[index], peer);
    }
    n->count = 0;
}

typedef struct { int index; double waited; } Candidate;
static int longest_first(const void *a, const void *b) {
    double x = ((const Candidate *)a)->waited, y = ((const Candidate *)b)->waited;
    return x > y ? -1 : x < y;
}

static void send_snapshots(NetSession *s, int peer) {
    NetPeer *p = &s->peers[peer];
    double tick = 1.0 / s->tick_rate;
    double lost_after = Transport_PeerStats(s->transport, peer).ping * 1.25 + 3 * tick + 0.05;
    if (p->sent) for (int i = 0; i < NET_SNAPSHOTS; i++)
        if (p->sent[i].count && s->now - p->sent[i].time > lost_after) tell_again(s, p, &p->sent[i]);

    // Where this player is, to update what is far from them less often
    Vector3 eye = { 0 };
    bool has_eye = false;
    if (s->mode == SESSION_HOST) for (int i = 0; i < s->object_count && !has_eye; i++) {
        const NetObject *o = &s->objects[i];
        if (o->kind != OBJECT_FREE && o->owner == peer + 1 && o->owner_moves) { eye = o->position; has_eye = true; }
    }
    Candidate few[256], *list = few;
    int count = 0, room = 256, object_count = s->object_count < p->object_room ? s->object_count : p->object_room;
    for (int i = 0; i < object_count; i++) {
        const NetObject *o = &s->objects[i];
        NetPeerObject *po = &p->objects[i];
        if (!po->dirty || o->kind == OBJECT_FREE) continue;
        double waited = s->now - po->sent, every = 0;
        if (o->rate > 0) every = 1.0 / o->rate;
        if (has_eye && o->far_distance > 0 && every < 1 && Vector3Distance(eye, o->position) > o->far_distance) every = 1;
        if (waited < every - tick * 0.5) continue;
        if (count == room) {
            Candidate *bigger = malloc((size_t)room * 2 * sizeof *bigger);
            if (!bigger) break;
            memcpy(bigger, list, (size_t)count * sizeof *bigger);
            if (list != few) free(list);
            list = bigger;
            room *= 2;
        }
        list[count++] = (Candidate){ i, waited };
    }
    int budget = PEER_BANDWIDTH / s->tick_rate;
    if (count > 40) qsort(list, (size_t)count, sizeof *list, longest_first);        // they may not all fit

    uint8_t buffer[TRANSPORT_MAX_FAST];
    ByteWriter w = { 0 };
    NetSnapshot *n = NULL;
    for (int i = 0; i < count && budget >= TRANSPORT_MAX_FAST;) {
        if (!n) {
            n = begin_snapshot(s, p, &w, buffer);
            if (!n) break;
            if (n->count) tell_again(s, p, n);                  // this place's last one was never confirmed
            *n = (NetSnapshot){ p->sequence, s->now, n->items, 0, n->room };
        }
        int index = list[i].index;
        const NetObject *o = &s->objects[index];
        NetPeerObject *po = &p->objects[index];
        uint64_t mask = po->dirty & told_to(s, o, peer), written = 0;
        int start = w.len;
        if (mask) {
            Bytes_PutU32(&w, o->id);
            Bytes_PutU16(&w, 0);
            if (w.ok) written = put_fields(s, o, mask, &w);
            if (written) { int size = w.len - start - 6; w.buf[start + 4] = (uint8_t)size; w.buf[start + 5] = (uint8_t)(size >> 8); }
            else { w.ok = true; w.len = start; }
        }
        if (written && n->count == n->room) {
            NetSent *bigger = realloc(n->items, (size_t)(n->room + 32) * sizeof *bigger);
            if (bigger) { n->items = bigger; n->room += 32; }
            else { w.len = start; break; }
        }
        if (written) {
            n->items[n->count++] = (NetSent){ (uint32_t)index, written };
            po->dirty = mask & ~written;
            po->sent = s->now;
        } else if (!mask) po->dirty = 0;
        if (!mask || written == mask) i++;                      // all of it is in: the next one
        if ((mask && written != mask) || w.len > w.cap - 40) {  // full
            Transport_SendFast(s->transport, peer, w.buf, w.len);
            budget -= w.len;
            n = NULL;
        }
    }
    if (list != few) free(list);
    if (n && n->count) Transport_SendFast(s->transport, peer, w.buf, w.len);
    else if (!n && !count && (p->owes_ack || s->now - p->last_send > 0.2)) {        // nothing to tell but what we have heard
        if (begin_snapshot(s, p, &w, buffer)) Transport_SendFast(s->transport, peer, w.buf, w.len);
    } else if (!count) return;
    p->last_send = s->now;
    p->owes_ack = false;
}

void Objects_Tick(NetSession *s) {
    for (int i = 0; i < s->object_count; i++) {
        NetObject *o = &s->objects[i];
        if (o->kind == OBJECT_FREE) continue;
        if (!component(s, o->entity)) {
            if (s->mode == SESSION_CLIENT) continue;            // ours is gone, but the host's is not
            uint32_t id = o->id;
            bool known = !o->announce;
            object_free(s, i);
            if (known) send_despawn(s, id);
            continue;
        }
        uint64_t changed = take_changes(s, o);
        if (changed) make_dirty(s, i, changed, -1);
    }
    for (int i = 0; i < TRANSPORT_MAX_PEERS; i++) if (s->peers[i].ready) send_snapshots(s, i);
}

static void confirmed(NetPeer *p, uint32_t newest, uint64_t before) {
    if (!p->sent || !newest) return;
    for (int i = 0; i <= 64; i++) {
        if (i > 0 && !(before & BIT(i - 1))) continue;
        NetSnapshot *n = &p->sent[(newest - (uint32_t)i) % NET_SNAPSHOTS];
        if (n->sequence == newest - (uint32_t)i) n->count = 0;
    }
}

static void hear_clock(NetSession *s, NetPeer *p, double theirs) {
    double d = s->now - theirs;
    if (p->offset_count == 0 || fabs(d - p->offset) > 2) { p->offset = d; p->jitter = 0; p->offset_count = 1; return; }
    if (p->offset_count < 40) p->offset_count++;
    double f = 1.0 / p->offset_count, off = d - p->offset;
    p->offset += off * f;
    p->jitter += (fabs(off) - p->jitter) * 0.05;
}

void Objects_ReadSnapshot(NetSession *s, int peer, ByteReader *r) {
    NetPeer *p = &s->peers[peer];
    uint8_t type = Bytes_U8(r);
    uint16_t level = Bytes_U16(r);
    uint32_t sequence = Bytes_U32(r), time = Bytes_U32(r), newest = Bytes_U32(r);
    uint64_t before = Bytes_U32(r);
    before |= (uint64_t)Bytes_U32(r) << 32;
    if (!r->ok || type != MSG_SNAPSHOT || !sequence) return;
    confirmed(p, newest, before);
    hear_clock(s, p, time / 1000.0);
    if (level != s->level_number || !p->ready) return;
    double sent_at = time / 1000.0 + p->offset;                 // on our clock, the journey taken off
    bool complete = true, any = false;
    uint32_t generation = s->generation;
    while (r->pos < r->len) {
        uint32_t id = Bytes_U32(r);
        int size = Bytes_U16(r);
        if (!r->ok || size > r->len - r->pos) return;
        ByteReader record = Bytes_Reader(r->buf + r->pos, size);
        r->pos += size;
        any = true;
        int index = find_index(s, id);
        if (index < 0) { if (s->mode == SESSION_CLIENT) complete = false; continue; }    // news of it is still on its way: hear this again
        if (s->objects[index].mismatch) continue;
        bool again = false;
        read_fields(s, index, &record, sequence, peer, sent_at, &again);
        if (again) complete = false;
        if (s->generation != generation) return;                // a script left the game over it
    }
    if (!complete) return;
    if (sequence > p->newest) {
        uint32_t ahead = sequence - p->newest;
        p->received = ahead >= 64 ? 0 : p->received << ahead;
        if (p->newest && ahead <= 64) p->received |= BIT(ahead - 1);
        p->newest = sequence;
    } else if (p->newest - sequence <= 64 && sequence != p->newest) p->received |= BIT(p->newest - sequence - 1);
    if (any) p->owes_ack = true;
}

// ---------- The functions of session.h ----------

NetObject *Objects_Of(NetSession *s, Entity entity) {
    CNetworkEntity *n = component(s, entity);
    if (!n) return NULL;
    if (s->mode != SESSION_CLIENT && (n->id == 0 || (n->id != NOT_SHARED && Session_Find(s, n->id) != entity))) {
        Objects_RegisterNew(s, false);
        n = component(s, entity);
    }
    return Objects_Find(s, n->id);
}

uint32_t Session_IdOf(NetSession *s, Entity entity) {
    NetObject *o = Objects_Of(s, entity);
    return o ? o->id : 0;
}

Entity Session_Find(const NetSession *s, uint32_t id) {
    NetObject *o = Objects_Find(s, id);
    return o && o->entity && World_IsAlive(s->world, o->entity) ? o->entity : ENTITY_NULL;
}

int Session_OwnerOf(NetSession *s, Entity entity) {
    NetObject *o = Objects_Of(s, entity);
    return o ? o->owner : 0;
}

Entity Session_Spawn(NetSession *s, const char *prefab, Entity parent, Vector3 position, Quaternion rotation, int owner) {
    if (s->mode == SESSION_CLIENT) { Log_Error("Network.Spawn: only the host places shared entities; send it a message"); return ENTITY_NULL; }
    if (owner < 0 || owner >= NETWORK_MAX_PLAYERS || !s->players[owner].used) { Log_Error("Network.Spawn: there is no player %d", owner); return ENTITY_NULL; }
    Entity e = Prefab_Spawn(s->world, s->root, prefab, parent, position);
    if (!e) return ENTITY_NULL;
    CTransform *t = transform(s, e);
    if (t) t->rotation = QuaternionNormalize(rotation);
    Scene_UpdateTransforms(s->world);
    if (!component(s, e)) { Log_Error("Network.Spawn: the top entity of %s has no NetworkEntity; only this machine has it", prefab); return e; }
    if (!Objects_Of(s, e)) return e;
    if (owner) Session_SetOwner(s, e, owner);
    return e;
}

typedef struct { int owner; } OwnTree;
static void own_child(NetSession *s, Entity e, int number, void *user) {
    (void)number;
    int i = find_index(s, id_of(s, e));
    if (i >= 0) owner_changed(s, i, ((OwnTree *)user)->owner);
}

bool Session_SetOwner(NetSession *s, Entity entity, int player) {
    if (s->mode == SESSION_CLIENT) { Log_Error("Network.SetOwner: only the host gives entities away"); return false; }
    if (player < 0 || player >= NETWORK_MAX_PLAYERS || !s->players[player].used) { Log_Error("Network.SetOwner: there is no player %d", player); return false; }
    if (!Objects_Of(s, entity)) { Log_Error("Network.SetOwner: the entity is not shared (it needs a NetworkEntity component)"); return false; }
    OwnTree own = { player };
    int number = 0;
    owner_changed(s, find_index(s, id_of(s, entity)), player);
    if (World_IsAlive(s->world, entity)) walk_tree(s, entity, &number, own_child, &own);        // and what it carries
    return true;
}

bool Session_Teleport(NetSession *s, Entity entity, Vector3 position, const Quaternion *rotation) {
    NetObject *o = Objects_Of(s, entity);
    CTransform *t = transform(s, entity);
    if (!t) return false;
    bool ours = !o || !o->sync_transform || (decided_here(s, o) & BIT(FIELD_NET_TRANSFORM));
    if (!ours && s->mode == SESSION_CLIENT) { Log_Error("Network.Teleport: the entity is not this machine's to move"); return false; }
    Scene_SetWorldPosition(s->world, entity, position);
    if (rotation) t->rotation = *rotation;
    if (!o) return true;
    o->position = t->position;
    o->rotation = QuaternionNormalize(t->rotation);
    o->epoch++;
    o->sampled = s->now;
    o->sample_count = 0;
    o->settled = true;
    o->allowance_time = 0;
    make_dirty(s, (int)(o - s->objects), BIT(FIELD_NET_TRANSFORM), -1);
    if (!ours && !o->announce) tell_owner_where(s, o, false);
    return true;
}

void Objects_ReadTeleport(NetSession *s, ByteReader *r) {
    int index = find_index(s, Bytes_U32(r));
    uint16_t epoch = Bytes_U16(r);
    bool handover = Bytes_U8(r) != 0;
    Vector3 position = get_vector(r);
    Quaternion rotation = get_rotation(r);
    if (!Bytes_Done(r) || index < 0) return;
    NetObject *o = &s->objects[index];
    // It becomes ours: we go on from where we see it, if that is about right
    if (handover && epoch == o->epoch && (o->owner == s->me || Vector3Distance(position, o->position) < 2)) return;
    o->epoch = epoch;
    o->position = position;
    o->rotation = rotation;
    o->sampled = s->now;
    jump(s, o);
    CCharacter *c = s->character == COMPONENT_NONE || !World_IsAlive(s->world, o->entity) ? NULL : World_GetRaw(s->world, o->entity, s->character);
    if (c) { c->velocity = (Vector3){ 0 }; c->vertical_speed = 0; }
    if (o->owner == s->me) make_dirty(s, index, BIT(FIELD_NET_TRANSFORM), -1);
}
