// Multiplayer sessions (network/session.h): a host and its clients, each with a world of its own,
// in one program on a clock the test turns. Shared entities, owners, components, values,
// messages, levels, joining late, leaving, bad networks and hostile machines.
#include "test.h"
#include "test_files.h"
#include "network/session.h"
#include "engine/character.h"
#include "engine/physics.h"
#include "engine/lighting.h"
#include "engine/prefab.h"
#include <raymath.h>

#define DIR "test_network_tmp"
#define CLIENTS 3

typedef struct {
    World      *world;
    NetSession *net;
    int   events[16], messages, calls, changes;
    int   last_sender, last_player;
    char  last_text[128], last_name[64], last_data[128];
    Entity last_entity, spawned;
    char  load[128];                    // the level it was told to go to
    bool  knows_level;
} Side;

static Side   host, client[CLIENTS];
static double now;
static int    port;

static void on_event(const NetEvent *e, void *user) {
    Side *s = user;
    s->events[e->type]++;
    if (e->type == NET_EVENT_LEFT) s->last_player = e->player;
    snprintf(s->last_text, sizeof s->last_text, "%s", e->type == NET_EVENT_LEFT ? e->text2 : e->text);
    if (e->type == NET_EVENT_SPAWNED) s->spawned = e->entity;
}
static void on_message(int sender, uint8_t channel, const char *name, const void *data, int size, void *user) {
    Side *s = user;
    (void)channel;
    s->messages++;
    s->last_sender = sender;
    snprintf(s->last_name, sizeof s->last_name, "%s", name);
    snprintf(s->last_data, sizeof s->last_data, "%.*s", size, (const char *)data);
}
static void on_call(int sender, Entity e, const char *method, const void *data, int size, void *user) {
    Side *s = user;
    (void)data; (void)size;
    s->calls++;
    s->last_sender = sender;
    s->last_entity = e;
    snprintf(s->last_name, sizeof s->last_name, "%s", method);
}
static void on_changed(Entity e, const char *key, const void *data, int size, const void *old, int old_size, void *user) {
    Side *s = user;
    (void)key; (void)data; (void)size; (void)old; (void)old_size;
    s->changes++;
    s->last_entity = e;
}
static bool on_load(const char *name, void *user) {
    Side *s = user;
    snprintf(s->load, sizeof s->load, "%s", name);
    return s->knows_level;
}

static ComponentId comp(World *w, const char *name) { return World_FindComponent(w, name); }
static CNetworkEntity *shared(World *w, Entity e) { return World_GetRaw(w, e, comp(w, "NetworkEntity")); }
static CTransform *place_of(World *w, Entity e) { return World_GetRaw(w, e, comp(w, "Transform")); }

// The scene every machine starts with: two shared entities and one that is not
static Entity crate[2];                 // the same handles everywhere, since every world is filled the same way
static void fill(World *w) {
    for (int i = 0; i < 2; i++) {
        crate[i] = Scene_Create(w, i ? "crate 2" : "crate 1", ENTITY_NULL);
        ((CHierarchy *)World_GetRaw(w, crate[i], comp(w, "Hierarchy")))->id = 100 + (uint32_t)i;
        World_AddRaw(w, crate[i], comp(w, "NetworkEntity"));
    }
    Scene_Create(w, "tree", ENTITY_NULL);
}

static void open_side(Side *s) {
    *s = (Side){ .knows_level = true };
    s->world = World_Create();
    Scene_Register(s->world);
    fill(s->world);
    s->net = Session_Create(s->world, DIR);
    Session_SetGame(s->net, "test", "1");
    SessionCallbacks cb = { on_event, on_message, on_call, on_changed, NULL, on_load, s };
    Session_SetCallbacks(s->net, &cb);
    Session_LevelLoaded(s->net, "");
}
static void close_side(Side *s) {
    if (!s->net) return;
    Session_Destroy(s->net);
    World_Destroy(s->world);
    *s = (Side){ 0 };
}

static void frames(int n) {
    for (int i = 0; i < n; i++) {
        now += 1.0 / 60;
        if (host.net) Session_Update(host.net, now);
        for (int c = 0; c < CLIENTS; c++) if (client[c].net) Session_Update(client[c].net, now);
        if (host.net) Session_Send(host.net, now);
        for (int c = 0; c < CLIENTS; c++) if (client[c].net) Session_Send(client[c].net, now);
    }
}

static void begin(int clients) {
    open_side(&host);
    CHECK(Session_Host(host.net, 0, 8));
    port = Transport_Port(host.net->transport);
    for (int c = 0; c < clients; c++) {
        open_side(&client[c]);
        snprintf(client[c].net->name, sizeof client[c].net->name, "Player %d", c + 1);
        CHECK(Session_Join(client[c].net, "127.0.0.1", port));
        frames(20);
        CHECK_EQ_INT(client[c].events[NET_EVENT_CONNECTED], 1);
        CHECK_EQ_INT(client[c].net->me, c + 1);
    }
}
static void end(void) {
    for (int c = 0; c < CLIENTS; c++) close_side(&client[c]);
    close_side(&host);
}

static Entity same(Side *s, Entity on_host) { return Session_Find(s->net, Session_IdOf(host.net, on_host)); }
static float apart(Side *s, Entity on_host) {
    Entity e = same(s, on_host);
    if (!e) return 1e9f;
    return Vector3Distance(Scene_WorldPosition(host.world, on_host), Scene_WorldPosition(s->world, e));
}

static void write_prefabs(void) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    World *w = World_Create();
    Scene_Register(w);
    Entity hero = Scene_Create(w, "hero", ENTITY_NULL);
    CNetworkEntity *n = World_AddRaw(w, hero, comp(w, "NetworkEntity"));
    n->owner_moves = true;
    strcpy(n->components, "Light, Nonsense");
    strcpy(n->owner_components, "Animator");
    World_AddRaw(w, hero, comp(w, "Light"));
    World_AddRaw(w, hero, comp(w, "Animator"));
    World_AddRaw(w, hero, comp(w, "CharacterController"));
    Entity arm = Scene_Create(w, "arm", hero);
    for (int i = 0; i < 2; i++) {
        Entity finger = Scene_Create(w, i ? "finger 2" : "finger 1", arm);
        World_AddRaw(w, finger, comp(w, "NetworkEntity"));
    }
    CHECK(Prefab_Save(w, hero, DIR "/hero.prefab"));
    Entity camera = Scene_Create(w, "watcher", ENTITY_NULL);        // it names another entity
    n = World_AddRaw(w, camera, comp(w, "NetworkEntity"));
    strcpy(n->components, "FollowCamera");
    World_AddRaw(w, camera, comp(w, "FollowCamera"));
    CHECK(Prefab_Save(w, camera, DIR "/watcher.prefab"));
    Entity bare = Scene_Create(w, "bare", ENTITY_NULL);
    CHECK(Prefab_Save(w, bare, DIR "/bare.prefab"));
    World_Destroy(w);
}

static Entity spawn(const char *prefab, Vector3 at, int owner) {
    return Session_Spawn(host.net, prefab, ENTITY_NULL, at, QuaternionIdentity(), owner);
}

// ---------- Tests ----------

TEST(scene_entities_follow_the_host) {
    begin(1);
    CHECK(same(&client[0], crate[0]) == crate[0]);
    CHECK(shared(client[0].world, crate[0])->remote);
    CHECK(!shared(host.world, crate[0])->remote);
    // It glides: never backwards, never a jump, and ends where the host's stands
    float last = 0, biggest = 0;
    for (int i = 0; i < 120; i++) {
        place_of(host.world, crate[0])->position.x += 0.1f;
        frames(1);
        float x = place_of(client[0].world, crate[0])->position.x;
        CHECK(x >= last - 1e-4f);
        if (x - last > biggest) biggest = x - last;
        last = x;
    }
    CHECK(last > 10.5f);
    CHECK(biggest < 0.2f);
    place_of(host.world, crate[0])->rotation = QuaternionFromAxisAngle((Vector3){ 0, 1, 0 }, 1.0f);
    frames(30);
    CHECK_NEAR(apart(&client[0], crate[0]), 0, 1e-3);
    CHECK_NEAR(fabsf(place_of(client[0].world, crate[0])->rotation.y), sinf(0.5f), 1e-3);
    // The client's own changes do not count
    place_of(client[0].world, crate[1])->position.x = 50;
    frames(30);
    CHECK_NEAR(place_of(host.world, crate[1])->position.x, 0, 1e-6);
    // The parent is shared too
    CHECK(Scene_SetParent(host.world, crate[1], crate[0], ENTITY_NULL, false));
    frames(30);
    CHECK(Scene_Parent(client[0].world, crate[1]) == crate[0]);
    CHECK_NEAR(apart(&client[0], crate[1]), 0, 1e-3);
    CHECK(Scene_SetParent(host.world, crate[1], ENTITY_NULL, ENTITY_NULL, true));
    frames(30);
    CHECK(Scene_Parent(client[0].world, crate[1]) == ENTITY_NULL);
    CHECK_NEAR(apart(&client[0], crate[1]), 0, 1e-3);
    end();
}

TEST(prefabs_appear_everywhere) {
    begin(2);
    Entity hero = spawn("hero.prefab", (Vector3){ 1, 2, 3 }, 1);
    CHECK(hero != ENTITY_NULL);
    frames(10);
    for (int c = 0; c < 2; c++) {
        Entity e = same(&client[c], hero);
        CHECK(e != ENTITY_NULL);
        CHECK(client[c].spawned == e);
        CHECK_NEAR(apart(&client[c], hero), 0, 1e-3);
        CHECK_EQ_INT(Session_OwnerOf(client[c].net, e), 1);
        CHECK_EQ_INT(client[c].events[NET_EVENT_SPAWNED], 1);
    }
    CHECK(!shared(client[0].world, same(&client[0], hero))->remote);
    CHECK(shared(client[1].world, same(&client[1], hero))->remote);
    CHECK(shared(host.world, hero)->remote);
    // What is inside the prefab is shared as well
    Entity arm = Scene_FirstChild(host.world, hero), finger = Scene_NextSibling(host.world, Scene_FirstChild(host.world, arm));
    CHECK(strcmp(Scene_Name(client[1].world, same(&client[1], finger)), "finger 2") == 0);
    // Destroying a part, then someone new, then the whole
    Scene_DestroyTree(host.world, Scene_FirstChild(host.world, arm));
    frames(10);
    open_side(&client[2]);
    CHECK(Session_Join(client[2].net, "127.0.0.1", port));
    frames(20);
    for (int c = 0; c < 3; c++) {
        Entity a = Scene_FirstChild(client[c].world, same(&client[c], hero)), f = Scene_FirstChild(client[c].world, a);
        CHECK(strcmp(Scene_Name(client[c].world, f), "finger 2") == 0);
        CHECK(Scene_NextSibling(client[c].world, f) == ENTITY_NULL);
        CHECK(same(&client[c], finger) == f);
    }
    Entity theirs = same(&client[2], hero);
    Scene_DestroyTree(host.world, hero);
    frames(10);
    CHECK(!World_IsAlive(client[2].world, theirs));
    // Placed some other way: shared all the same. One with no NetworkEntity: not
    Entity other = Prefab_Spawn(host.world, DIR, "hero.prefab", ENTITY_NULL, (Vector3){ 5, 0, 0 });
    frames(10);
    CHECK_NEAR(apart(&client[0], other), 0, 1e-3);
    CHECK(spawn("bare.prefab", (Vector3){ 0 }, 0) != ENTITY_NULL);
    CHECK(Session_Spawn(client[0].net, "hero.prefab", ENTITY_NULL, (Vector3){ 0 }, QuaternionIdentity(), 0) == ENTITY_NULL);
    end();
}

TEST(late_joiners_see_it_as_it_is) {
    begin(0);
    place_of(host.world, crate[0])->position = (Vector3){ 7, 0, 0 };
    Scene_DestroyTree(host.world, crate[1]);
    Entity hero = spawn("hero.prefab", (Vector3){ 1, 0, 0 }, 0);
    CHECK(Session_SetValue(host.net, hero, "health", "80", 3));
    CHECK(Session_SetValue(host.net, ENTITY_NULL, "round", "3", 2));
    frames(30);
    open_side(&client[0]);
    CHECK(Session_Join(client[0].net, "127.0.0.1", port));
    frames(20);
    CHECK_NEAR(place_of(client[0].world, crate[0])->position.x, 7, 1e-3);
    CHECK(!World_IsAlive(client[0].world, crate[1]));
    int size;
    const char *v = Session_GetValue(client[0].net, same(&client[0], hero), "health", &size);
    CHECK(v && strcmp(v, "80") == 0);
    v = Session_GetValue(client[0].net, ENTITY_NULL, "round", &size);
    CHECK(v && strcmp(v, "3") == 0);
    end();
}

TEST(owners_move_their_own) {
    begin(2);
    Entity hero = spawn("hero.prefab", (Vector3){ 0 }, 1);
    frames(20);
    Entity mine = same(&client[0], hero);
    for (int i = 0; i < 60; i++) { place_of(client[0].world, mine)->position.z += 0.1f; frames(1); }
    frames(40);
    CHECK_NEAR(place_of(host.world, hero)->position.z, 6, 1e-2);
    CHECK_NEAR(apart(&client[1], hero), 0, 1e-2);
    // Someone it does not belong to cannot
    place_of(client[1].world, same(&client[1], hero))->position.z = -50;
    frames(20);
    CHECK_NEAR(place_of(host.world, hero)->position.z, 6, 1e-2);
    // Neither can the host by just writing to it, but it can teleport it
    CHECK(Session_Teleport(host.net, hero, (Vector3){ 100, 0, 0 }, NULL));
    frames(20);
    CHECK_NEAR(place_of(client[0].world, mine)->position.x, 100, 1e-3);
    CHECK_NEAR(apart(&client[1], hero), 0, 1e-3);
    CHECK_NEAR(place_of(host.world, hero)->position.x, 100, 1e-3);
    // The owner decides its Animator, the host its Light
    ((CAnimator *)World_GetRaw(client[0].world, mine, comp(client[0].world, "Animator")))->speed = 2.5f;
    strcpy(((CAnimator *)World_GetRaw(client[0].world, mine, comp(client[0].world, "Animator")))->clip, "run");
    ((CLight *)World_GetRaw(host.world, hero, comp(host.world, "Light")))->intensity = 0.25f;
    frames(20);
    const CAnimator *a = World_GetRaw(client[1].world, same(&client[1], hero), comp(client[1].world, "Animator"));
    CHECK(strcmp(a->clip, "run") == 0);
    CHECK_NEAR(a->speed, 2.5, 1e-6);
    CHECK_NEAR(((CLight *)World_GetRaw(client[0].world, mine, comp(client[0].world, "Light")))->intensity, 0.25, 1e-6);
    // Given to another player, it is theirs to move
    CHECK(Session_SetOwner(host.net, hero, 2));
    frames(10);
    CHECK_EQ_INT(client[1].events[NET_EVENT_OWNER], 3);              // it and its two fingers
    CHECK(shared(client[0].world, mine)->remote);
    place_of(client[1].world, same(&client[1], hero))->position = (Vector3){ 1, 1, 1 };
    frames(40);
    CHECK_NEAR(apart(&client[0], hero), 0, 1e-3);
    CHECK_NEAR(place_of(host.world, hero)->position.y, 1, 1e-3);
    // Back to the host
    CHECK(Session_SetOwner(host.net, hero, 0));
    place_of(host.world, hero)->position = (Vector3){ 2, 2, 2 };
    frames(40);
    CHECK_NEAR(place_of(client[1].world, same(&client[1], hero))->position.y, 2, 1e-3);
    CHECK_NEAR(apart(&client[0], hero), 0, 1e-3);
    CHECK(!Session_SetOwner(client[0].net, mine, 1));
    end();
}

TEST(too_fast_is_put_back) {
    begin(1);
    Entity hero = Prefab_Spawn(host.world, DIR, "hero.prefab", ENTITY_NULL, (Vector3){ 0 });
    shared(host.world, hero)->max_speed = 10;
    CHECK(Session_SetOwner(host.net, hero, 1));
    frames(20);
    Entity mine = same(&client[0], hero);
    for (int i = 0; i < 120; i++) { place_of(client[0].world, mine)->position.x += 9.0f / 60; frames(1); }
    frames(30);
    CHECK_NEAR(place_of(host.world, hero)->position.x, 18, 0.1);        // at its speed: fine
    place_of(client[0].world, mine)->position.x = 500;
    frames(60);
    CHECK_NEAR(place_of(host.world, hero)->position.x, 18, 0.1);
    CHECK_NEAR(place_of(client[0].world, mine)->position.x, 18, 0.1);
    place_of(client[0].world, mine)->position.x += 1;                   // and it can go on from there
    frames(60);
    CHECK_NEAR(place_of(host.world, hero)->position.x, 19, 0.1);
    end();
}

TEST(entity_fields_name_the_same_entity) {
    begin(1);
    Entity watcher = spawn("watcher.prefab", (Vector3){ 0 }, 0), hero = spawn("hero.prefab", (Vector3){ 0 }, 0);
    ((CFollowCamera *)World_GetRaw(host.world, watcher, comp(host.world, "FollowCamera")))->target = hero;
    frames(20);
    const CFollowCamera *f = World_GetRaw(client[0].world, same(&client[0], watcher), comp(client[0].world, "FollowCamera"));
    CHECK(f && f->target == same(&client[0], hero) && f->target);
    end();
}

TEST(messages_calls_and_values) {
    begin(2);
    CHECK(Session_SendMessage(client[0].net, 0, NET_CHANNEL_SCRIPT, "hello", "abc", 4));
    CHECK(!Session_SendMessage(client[0].net, 2, NET_CHANNEL_SCRIPT, "hello", "abc", 4));     // only through the host
    frames(5);
    CHECK_EQ_INT(host.messages, 1);
    CHECK_EQ_INT(host.last_sender, 1);
    CHECK(strcmp(host.last_name, "hello") == 0 && strcmp(host.last_data, "abc") == 0);
    CHECK(Session_SendMessage(host.net, NETWORK_ALL, NET_CHANNEL_SCRIPT, "all", "x", 2));
    CHECK(Session_SendMessage(host.net, 2, NET_CHANNEL_SCRIPT, "you", "y", 2));
    frames(5);
    CHECK_EQ_INT(host.messages, 2);
    CHECK_EQ_INT(client[0].messages, 1);
    CHECK_EQ_INT(client[1].messages, 2);
    CHECK_EQ_INT(client[1].last_sender, 0);
    // A call and a value about an entity made in the same frame find it there
    Entity hero = spawn("hero.prefab", (Vector3){ 0 }, 0);
    CHECK(Session_Call(host.net, NETWORK_ALL, hero, "wave", "", 0));
    CHECK(Session_SetValue(host.net, hero, "hat", "red", 4));
    frames(5);
    CHECK_EQ_INT(host.calls, 1);
    CHECK_EQ_INT(client[0].calls, 1);
    CHECK_EQ_INT(client[0].changes, 1);
    CHECK(client[0].last_entity == same(&client[0], hero));
    CHECK(Session_SetValue(host.net, hero, "hat", "red", 4));           // the same: nobody is told
    CHECK(Session_SetValue(host.net, hero, "hat", NULL, 0));            // none any more
    CHECK(!Session_SetValue(client[0].net, ENTITY_NULL, "hat", "x", 2));
    CHECK(Session_Call(client[1].net, 0, same(&client[1], hero), "poke", "", 0));
    frames(5);
    CHECK_EQ_INT(client[0].changes, 2);
    int size;
    CHECK(!Session_GetValue(client[0].net, same(&client[0], hero), "hat", &size));
    CHECK_EQ_INT(host.last_sender, 2);
    CHECK(host.last_entity == hero && strcmp(host.last_name, "poke") == 0);
    end();
}

static void change_level(Side *s, const char *name) {
    for (Entity r = Scene_FirstRoot(s->world), next; r; r = next) { next = Scene_NextSibling(s->world, r); Scene_DestroyTree(s->world, r); }
    Session_LevelUnloaded(s->net);
    fill(s->world);
    Session_LevelLoaded(s->net, name);
}

TEST(everyone_follows_to_the_next_level) {
    begin(2);
    spawn("hero.prefab", (Vector3){ 0 }, 1);
    frames(10);
    change_level(&host, "scenes/two.scene");
    Entity hero = spawn("hero.prefab", (Vector3){ 3, 0, 0 }, 1);
    frames(5);
    CHECK(strcmp(client[0].load, "scenes/two.scene") == 0);
    change_level(&client[0], "scenes/two.scene");                       // the other one takes its time
    place_of(host.world, crate[0])->position.x = 4;
    frames(60);
    CHECK_NEAR(apart(&client[0], hero), 0, 1e-3);
    CHECK_NEAR(place_of(client[0].world, crate[0])->position.x, 4, 1e-3);
    change_level(&client[1], "scenes/two.scene");
    frames(20);
    CHECK_NEAR(apart(&client[1], hero), 0, 1e-3);
    CHECK_NEAR(place_of(client[1].world, crate[0])->position.x, 4, 1e-3);
    CHECK_EQ_INT(client[1].events[NET_EVENT_CONNECTED], 1);
    // Made by code: the scripts are told, and a newcomer goes there first too
    client[0].knows_level = false;
    change_level(&host, "cave 7");
    frames(5);
    CHECK_EQ_INT(client[0].events[NET_EVENT_LEVEL], 1);
    CHECK(strcmp(client[0].last_text, "cave 7") == 0);
    open_side(&client[2]);
    CHECK(Session_Join(client[2].net, "127.0.0.1", port));
    frames(20);
    CHECK(strcmp(client[2].load, "cave 7") == 0);
    CHECK_EQ_INT(client[2].events[NET_EVENT_CONNECTED], 0);
    change_level(&client[2], "cave 7");
    frames(20);
    CHECK_EQ_INT(client[2].events[NET_EVENT_CONNECTED], 1);
    end();
}

TEST(leaving) {
    begin(3);
    Entity hero = spawn("hero.prefab", (Vector3){ 0 }, 1), other = spawn("hero.prefab", (Vector3){ 0 }, 2);
    shared(host.world, other)->keep_without_owner = true;               // too late: it was read when it was shared
    Entity kept = Prefab_Spawn(host.world, DIR, "hero.prefab", ENTITY_NULL, (Vector3){ 0 });
    shared(host.world, kept)->keep_without_owner = true;
    CHECK(Session_SetOwner(host.net, kept, 2));
    CHECK(Session_SetOwner(host.net, crate[0], 1));
    frames(20);
    Entity theirs = same(&client[2], hero);
    Session_Leave(client[0].net, NULL);
    CHECK(Session_IsHost(client[0].net) && !Session_IsOnline(client[0].net));
    CHECK_EQ_INT(client[0].net->me, 0);
    CHECK(World_IsAlive(client[0].world, crate[0]) && !shared(client[0].world, crate[0])->remote);
    CHECK_EQ_INT((int)World_ComponentCount(client[0].world, comp(client[0].world, "CharacterController")), 0);     // the host's prefabs are gone
    frames(10);
    CHECK_EQ_INT(host.events[NET_EVENT_LEFT], 1);
    CHECK_EQ_INT(host.last_player, 1);
    CHECK_EQ_INT(client[2].events[NET_EVENT_LEFT], 1);
    CHECK(!World_IsAlive(host.world, hero) && !World_IsAlive(client[2].world, theirs));
    CHECK(World_IsAlive(host.world, crate[0]) && Session_OwnerOf(host.net, crate[0]) == 0);
    CHECK_EQ_INT(Session_OwnerOf(client[2].net, crate[0]), 0);
    Transport_Kick(host.net->transport, 1, "Bye");
    frames(10);
    CHECK(strcmp(client[1].last_text, "Bye") == 0);
    CHECK_EQ_INT(client[1].events[NET_EVENT_DISCONNECTED], 1);
    CHECK(!World_IsAlive(host.world, other));
    CHECK(World_IsAlive(host.world, kept) && Session_OwnerOf(host.net, kept) == 0 && !shared(host.world, kept)->remote);
    // It can come back, and host a game of its own after that
    CHECK(Session_Join(client[0].net, "127.0.0.1", port));
    frames(20);
    CHECK_EQ_INT(client[0].events[NET_EVENT_CONNECTED], 2);
    CHECK(same(&client[0], kept) != ENTITY_NULL);
    close_side(&host);
    frames(10);
    CHECK_EQ_INT(client[0].events[NET_EVENT_DISCONNECTED], 1);
    CHECK(strcmp(client[0].last_text, "The host left") == 0);
    CHECK(Session_Host(client[0].net, 0, 4));
    port = Transport_Port(client[0].net->transport);
    CHECK(Session_Join(client[1].net, "127.0.0.1", port));
    frames(20);
    CHECK_EQ_INT(client[1].events[NET_EVENT_CONNECTED], 2);
    end();
}

TEST(alone_is_a_host_with_one_player) {
    open_side(&host);
    Entity hero = spawn("hero.prefab", (Vector3){ 1, 0, 0 }, 0);
    CHECK(hero != ENTITY_NULL && Session_IsHost(host.net) && !Session_IsOnline(host.net));
    CHECK(Session_SendMessage(host.net, 0, NET_CHANNEL_SCRIPT, "a", "", 0));
    CHECK(Session_SendMessage(host.net, NETWORK_ALL, NET_CHANNEL_SCRIPT, "b", "", 0));
    CHECK_EQ_INT(host.messages, 2);
    CHECK(Session_SetValue(host.net, hero, "hp", "5", 2));
    int size;
    CHECK(Session_GetValue(host.net, hero, "hp", &size) && size == 2);
    CHECK(Session_Call(host.net, 0, hero, "c", "", 0));
    CHECK_EQ_INT(host.calls, 1);
    frames(5);
    // Opening it to others later takes along what is there
    CHECK(Session_Host(host.net, 0, 4));
    port = Transport_Port(host.net->transport);
    open_side(&client[0]);
    CHECK(Session_Join(client[0].net, "127.0.0.1", port));
    frames(20);
    CHECK_NEAR(apart(&client[0], hero), 0, 1e-3);
    CHECK(Session_GetValue(client[0].net, same(&client[0], hero), "hp", &size) && size == 2);
    end();
}

// Hundreds of entities that move, change, come and go over a network that loses a fifth of
// everything: when it calms down, every machine has the same world.
TEST(bad_networks_end_up_the_same) {
    begin(3);
    for (int c = 0; c < 3; c++) Transport_Simulate(client[c].net->transport, 0.04f, 0.03f, 0.2f);
    enum { MANY = 300 };
    static Entity e[MANY];
    uint32_t dice = 12345;
#define DICE(n) ((dice = dice * 1664525u + 1013904223u) >> 8) % (n)
    for (int i = 0; i < MANY; i++) e[i] = ENTITY_NULL;
    for (int f = 0; f < 600; f++) {
        for (int k = 0; k < 20; k++) {
            int i = (int)(DICE(MANY));
            if (!e[i]) { e[i] = spawn("hero.prefab", (Vector3){ (float)i, 0, 0 }, (int)(DICE(4))); continue; }
            switch (DICE(12)) {
            case 0: Scene_DestroyTree(host.world, e[i]); e[i] = ENTITY_NULL; break;
            case 1: ((CLight *)World_GetRaw(host.world, e[i], comp(host.world, "Light")))->intensity = (float)(DICE(100)); break;
            case 2: Session_SetOwner(host.net, e[i], (int)(DICE(4))); break;
            case 3: Session_Teleport(host.net, e[i], (Vector3){ (float)(DICE(50)), 0, 0 }, NULL); break;
            case 4: Session_SetValue(host.net, e[i], "n", &dice, 4); break;
            default: {                                                  // its owner moves it
                int owner = Session_OwnerOf(host.net, e[i]);
                Side *s = owner ? &client[owner - 1] : &host;
                Entity m = owner ? same(s, e[i]) : e[i];
                if (m && Session_OwnerOf(s->net, m) == owner) place_of(s->world, m)->position.z += 0.1f;
            }
            }
        }
        frames(1);
    }
    frames(240);
    int alive = 0, wrong = 0;
    for (int i = 0; i < MANY; i++) {
        if (!e[i]) continue;
        alive++;
        int size, size2 = 0;
        const void *v = Session_GetValue(host.net, e[i], "n", &size);
        for (int c = 0; c < 3; c++) {
            Entity m = same(&client[c], e[i]);
            const void *v2 = m ? Session_GetValue(client[c].net, m, "n", &size2) : NULL;
            bool ok = m && apart(&client[c], e[i]) < 2e-3f && Session_OwnerOf(client[c].net, m) == Session_OwnerOf(host.net, e[i]) &&
                ((CLight *)World_GetRaw(client[c].world, m, comp(client[c].world, "Light")))->intensity ==
                ((CLight *)World_GetRaw(host.world, e[i], comp(host.world, "Light")))->intensity &&
                size == size2 && (!size || memcmp(v, v2, (size_t)size) == 0);
            if (!ok) wrong++;
        }
    }
    CHECK(alive > 100);
    CHECK_EQ_INT(wrong, 0);
    for (int c = 0; c < 3; c++)
        CHECK_EQ_INT((int)World_ComponentCount(client[c].world, comp(client[c].world, "NetworkEntity")), (int)World_ComponentCount(host.world, comp(host.world, "NetworkEntity")));
    end();
}

// Random and half-right bytes from a machine that got in: nothing breaks, on either end
TEST(nonsense_does_no_harm) {
    begin(2);
    Entity hero = spawn("hero.prefab", (Vector3){ 0 }, 1);
    frames(10);
    uint32_t dice = 99;
    uint32_t id = Session_IdOf(host.net, hero);
    for (int i = 0; i < 6000; i++) {
        uint8_t b[200];
        int size = 1 + (int)(DICE(sizeof b - 1));
        for (int k = 0; k < size; k++) b[k] = DICE(3) ? (uint8_t)(DICE(256)) : (uint8_t)(DICE(4));
        bool fast = DICE(2);
        b[0] = fast ? MSG_SNAPSHOT : (uint8_t)(1 + DICE(MSG_SNAPSHOT));
        bool to_client = DICE(2);
        if (to_client && b[0] == MSG_LEVEL) b[0] = MSG_VALUE;            // (it would just go there)
        if (size > 40 && DICE(3)) {                                     // a believable start
            uint16_t level = host.net->level_number;
            if (fast) { memcpy(b + 1, &level, 2); memcpy(b + 23, &id, 4); b[27] = (uint8_t)(size - 29); b[28] = 0; uint32_t seq = 1000000u + (uint32_t)i; memcpy(b + 3, &seq, 4); }
            else if (b[0] == MSG_OBJECTS) memcpy(b + 1, &level, 2);
            else memcpy(b + 1, &id, 4);
        }
        Transport *t = to_client ? host.net->transport : client[0].net->transport;
        int peer = to_client ? 1 : 0;
        if (fast) Transport_SendFast(t, peer, b, size); else Transport_Send(t, peer, b, size);
        if (i % 20 == 0) frames(1);
    }
    frames(120);
    CHECK(Session_IsOnline(host.net));
    const CTransform *t = World_IsAlive(host.world, hero) ? place_of(host.world, hero) : NULL;
    CHECK(!t || isfinite(t->position.x + t->position.y + t->position.z + t->rotation.x + t->rotation.w));
    CHECK(World_IsAlive(host.world, crate[0]));
    CHECK_NEAR(place_of(host.world, crate[0])->position.x, 0, 1e-6);    // not that client's
    end();
}

TEST(a_quiet_game_sends_little) {
    begin(1);
    for (int i = 0; i < 200; i++) spawn("hero.prefab", (Vector3){ (float)i, 0, 0 }, 0);
    frames(120);
    uint64_t before = Transport_PeerStats(host.net->transport, 0).bytes_sent;
    frames(600);
    int quiet = (int)((Transport_PeerStats(host.net->transport, 0).bytes_sent - before) / 10);
    before = Transport_PeerStats(host.net->transport, 0).bytes_sent;
    for (int f = 0; f < 600; f++) {
        for (Query q = World_Query(host.world, &host.net->network, 1); Query_Next(&q);) place_of(host.world, q.entity)->position.y += 0.01f;
        frames(1);
    }
    int busy = (int)((Transport_PeerStats(host.net->transport, 0).bytes_sent - before) / 10);
    printf("    602 entities to one player: %d bytes a second at rest, %d KB when all move\n", quiet, busy / 1024);
    CHECK(quiet < 2000);
    CHECK(busy < 270 * 1024);
    end();
}

// ---------- Shared data blocks ----------

static void fill_bytes(uint8_t *p, size_t n, uint32_t seed) {
    for (size_t i = 0; i < n; i++) { seed = seed * 1664525u + 1013904223u; p[i] = (uint8_t)(seed >> 24); }
}

TEST(a_late_player_gets_a_big_block_in_pieces) {
    begin(0);
    enum { SIZE = 10 * 1024 * 1024 };
    uint8_t *big = malloc(SIZE);
    fill_bytes(big, SIZE, 7);
    CHECK(Session_IsHost(host.net));
    CHECK(Data_Set(host.net, "empire", big, SIZE));
    CHECK(Data_Set(host.net, "small", "hello", 5));
    Data_SetRate(host.net, 4 * 1024 * 1024);
    frames(30);
    open_side(&client[0]);
    CHECK(Session_Join(client[0].net, "127.0.0.1", port));
    frames(20);
    CHECK_EQ_INT(client[0].events[NET_EVENT_CONNECTED], 1);                 // joined at once: the data is no part of joining
    CHECK(!Data_Ready(client[0].net));
    int f = 0;
    while (!Data_Ready(client[0].net) && f++ < 900) frames(1);
    printf("    10 MB reached a late player in %d frames (4 MB/s)\n", f);
    CHECK(Data_Ready(client[0].net));
    int size;
    const void *got = Data_Get(client[0].net, "empire", &size);
    CHECK(got && size == SIZE && memcmp(got, big, SIZE) == 0);
    CHECK(Data_Checksum(client[0].net, "empire") == Data_Checksum(host.net, "empire"));
    CHECK(client[0].events[NET_EVENT_DATA] >= 2);
    got = Data_Get(client[0].net, "small", &size);
    CHECK(got && size == 5 && memcmp(got, "hello", 5) == 0);
    free(big);
    end();
}

TEST(only_what_changed_is_sent) {
    begin(2);
    enum { SIZE = 2 * 1024 * 1024 };
    uint8_t *big = malloc(SIZE);
    fill_bytes(big, SIZE, 9);
    Data_SetRate(host.net, 8 * 1024 * 1024);
    CHECK(Data_Set(host.net, "state", big, SIZE));
    frames(400);
    CHECK(Data_Ready(client[0].net) && Data_Ready(client[1].net));
    uint32_t v = Data_Version(client[0].net, "state");
    uint64_t before = Transport_PeerStats(host.net->transport, 0).bytes_sent;
    uint8_t patch[100];
    memset(patch, 0xAB, sizeof patch);
    CHECK(Data_Patch(host.net, "state", 1000000, patch, sizeof patch));
    memcpy(big + 1000000, patch, sizeof patch);
    frames(60);
    uint64_t spent = Transport_PeerStats(host.net->transport, 0).bytes_sent - before;
    printf("    patching 100 bytes of 2 MB cost %d bytes to a player\n", (int)spent);
    CHECK(spent < 12000);
    CHECK(Data_Version(client[0].net, "state") == v + 1);
    for (int c = 0; c < 2; c++) {
        int size;
        const void *got = Data_Get(client[c].net, "state", &size);
        CHECK(got && size == SIZE && memcmp(got, big, SIZE) == 0);
    }
    // The block grows and shrinks
    uint8_t *more = malloc(SIZE + 5000);
    memcpy(more, big, SIZE);
    fill_bytes(more + SIZE, 5000, 3);
    CHECK(Data_Set(host.net, "state", more, SIZE + 5000));
    frames(100);
    int size;
    const void *got = Data_Get(client[1].net, "state", &size);
    CHECK(got && size == SIZE + 5000 && memcmp(got, more, SIZE + 5000) == 0);
    CHECK(Data_Remove(host.net, "state"));
    frames(20);
    CHECK(Data_Get(client[0].net, "state", &size) == NULL);
    free(big); free(more);
    end();
}

TEST(a_checksum_finds_what_differs) {
    begin(1);
    enum { SIZE = 300 * 1024 };
    uint8_t *data = malloc(SIZE);
    fill_bytes(data, SIZE, 5);
    CHECK(Data_Set(host.net, "map", data, SIZE));
    frames(300);
    CHECK(Data_Ready(client[0].net));
    // Break the client's copy in three places, as a bug or a bad packet might
    NetBlock *b = NULL;
    for (int i = 0; i < NET_DATA_BLOCKS; i++) if (client[0].net->data.blocks[i].used) b = &client[0].net->data.blocks[i];
    CHECK(b != NULL);
    if (b) { b->bytes[10] ^= 1; b->bytes[100000] ^= 1; b->bytes[SIZE - 1] ^= 1; }
    CHECK(memcmp(Data_Get(client[0].net, "map", &(int){ 0 }), data, SIZE) != 0);
    uint64_t before = Transport_PeerStats(host.net->transport, 0).bytes_sent;
    Data_Verify(client[0].net);
    frames(120);
    CHECK(Data_Ready(client[0].net));
    CHECK(memcmp(Data_Get(client[0].net, "map", &(int){ 0 }), data, SIZE) == 0);
    uint64_t spent = Transport_PeerStats(host.net->transport, 0).bytes_sent - before;
    printf("    repairing 3 chunks of 300 KB cost %d bytes\n", (int)spent);
    CHECK(spent < 20000);
    free(data);
    end();
}

TEST(data_is_the_same_over_a_bad_network) {
    begin(2);
    for (int c = 0; c < 2; c++) Transport_Simulate(client[c].net->transport, 0.04f, 0.03f, 0.2f);
    enum { SIZE = 1024 * 1024 };
    uint8_t *data = malloc(SIZE);
    fill_bytes(data, SIZE, 11);
    Data_SetRate(host.net, 8 * 1024 * 1024);
    CHECK(Data_Set(host.net, "world", data, SIZE));
    for (int round = 0; round < 5; round++) {
        frames(240);
        uint8_t patch[64];
        fill_bytes(patch, sizeof patch, (uint32_t)round);
        int at = round * 150000 + 77;
        CHECK(Data_Patch(host.net, "world", at, patch, sizeof patch));
        memcpy(data + at, patch, sizeof patch);
    }
    frames(600);
    for (int c = 0; c < 2; c++) {
        CHECK(Data_Ready(client[c].net));
        int size;
        const void *got = Data_Get(client[c].net, "world", &size);
        CHECK(got && size == SIZE && memcmp(got, data, SIZE) == 0);
    }
    free(data);
    end();
}

TEST(data_works_alone) {
    open_side(&host);
    CHECK(Data_Ready(host.net));
    CHECK(Data_Set(host.net, "x", "abc", 3));
    int size;
    CHECK(memcmp(Data_Get(host.net, "x", &size), "abc", 3) == 0 && size == 3);
    CHECK(Data_Patch(host.net, "x", 1, "Z", 1));
    CHECK(memcmp(Data_Get(host.net, "x", &size), "aZc", 3) == 0);
    CHECK(!Data_Patch(host.net, "x", 3, "Z", 1));               // past the end
    CHECK(!Data_Set(host.net, "", "a", 1));
    CHECK_EQ_INT((int)Data_Version(host.net, "x"), 2);
    CHECK(Data_Remove(host.net, "x"));
    CHECK(Data_Get(host.net, "x", &size) == NULL);
    close_side(&host);
}

int main(void) {
    write_prefabs();
    RUN(scene_entities_follow_the_host);
    RUN(prefabs_appear_everywhere);
    RUN(late_joiners_see_it_as_it_is);
    RUN(owners_move_their_own);
    RUN(too_fast_is_put_back);
    RUN(entity_fields_name_the_same_entity);
    RUN(messages_calls_and_values);
    RUN(everyone_follows_to_the_next_level);
    RUN(leaving);
    RUN(alone_is_a_host_with_one_player);
    RUN(bad_networks_end_up_the_same);
    RUN(nonsense_does_no_harm);
    RUN(a_quiet_game_sends_little);
    RUN(a_late_player_gets_a_big_block_in_pieces);
    RUN(only_what_changed_is_sent);
    RUN(a_checksum_finds_what_differs);
    RUN(data_is_the_same_over_a_bad_network);
    RUN(data_works_alone);
    remove_tree(DIR);
    return TEST_RESULT();
}
