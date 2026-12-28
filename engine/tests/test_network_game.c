// Multiplayer in a running game: the Network module from Lua, JavaScript and Python, the runtime's
// levels and physics. The other player is a bare session (network/session.h) in this program.
#include "test.h"
#include "test_files.h"
#include "network/session.h"
#include "scripting/save_lua.h"
#include "engine/game_runtime.h"
#include "engine/network.h"
#include "engine/character.h"
#include "engine/physics.h"
#include "engine/prefab.h"
#include "engine/script.h"
#include <lua.h>
#include <lauxlib.h>
#include <lualib.h>

#define DIR "test_network_game_tmp"

static Project     project;
static GameHost    game;
static World      *other_world;
static NetSession *other;
static lua_State  *bytes;                        // to make and read what scripts send
static int         other_connected, other_calls;
static char        other_said[256], other_level[128];

static void on_event(const NetEvent *e, void *user) { (void)user; if (e->type == NET_EVENT_CONNECTED) other_connected++; }
static void on_message(int sender, uint8_t channel, const char *name, const void *data, int size, void *user) {
    (void)user; (void)sender; (void)channel;
    snprintf(other_said, sizeof other_said, "%s", name);
    if (!SaveLua_Decode(bytes, data, size)) return;
    lua_getfield(bytes, -1, "n");
    int n = (int)lua_tointeger(bytes, -1);
    lua_pop(bytes, 1);
    for (int i = 1; i <= n; i++) {
        lua_rawgeti(bytes, -1, i);
        size_t used = strlen(other_said);
        snprintf(other_said + used, sizeof other_said - used, " %s", luaL_tolstring(bytes, -1, NULL));
        lua_pop(bytes, 2);
    }
    lua_settop(bytes, 0);
}
static void on_call(int sender, Entity e, const char *method, const void *data, int size, void *user) {
    (void)sender; (void)e; (void)method; (void)data; (void)size; (void)user;
    other_calls++;
}
static bool on_load(const char *name, void *user) {
    (void)user;
    snprintf(other_level, sizeof other_level, "%s", name);
    return true;
}

static void write_prefab(void) {
    World *w = World_Create();
    Scene_Register(w);
    Physics_Register(w);
    Entity hero = Scene_Create(w, "hero", ENTITY_NULL);
    CNetworkEntity *n = World_AddRaw(w, hero, World_FindComponent(w, "NetworkEntity"));
    n->owner_moves = true;
    World_AddRaw(w, hero, World_FindComponent(w, "CharacterController"));
    CScript *s = World_AddRaw(w, hero, Script_Register(w));
    strcpy(s->path, "hero.lua");
    s->enabled = true;
    CHECK(Prefab_Save(w, hero, DIR "/hero.prefab"));
    Entity crate = Scene_Create(w, "crate", ENTITY_NULL);
    World_AddRaw(w, crate, World_FindComponent(w, "NetworkEntity"));
    World_AddRaw(w, crate, World_FindComponent(w, "RigidBody"));
    World_AddRaw(w, crate, World_FindComponent(w, "BoxCollider"));
    CHECK(Prefab_Save(w, crate, DIR "/crate.prefab"));
    World_Destroy(w);
}

static void begin(void) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_text(DIR "/hero.lua",
        "local M = {}\n"
        "function M:start() self.said = '' end\n"
        "function M:net_say(sender, text) self.said = self.said .. sender .. text; heard = self.said end\n"
        "function M:secret() heard = 'secret' end\n"
        "function M:on_network_changed(name, value, old) seen = name .. tostring(value) .. tostring(old) end\n"
        "return M\n");
    write_prefab();
    project = (Project){ 0 };
    snprintf(project.root, sizeof project.root, "%s", DIR);
    snprintf(project.name, sizeof project.name, "Net game");
    World *w = World_Create();
    Scene_Register(w);
    Physics_Register(w);
    game = (GameHost){ .api_version = GAME_API_VERSION, .project = &project, .world = w, .in_editor = true };
    GameRuntime_Start(&game, NULL);

    other_world = World_Create();
    Scene_Register(other_world);
    Physics_Register(other_world);
    Script_Register(other_world);
    other = Session_Create(other_world, DIR);
    Session_SetGame(other, project.name, project.version);
    SessionCallbacks cb = { on_event, on_message, on_call, NULL, NULL, on_load, NULL };
    Session_SetCallbacks(other, &cb);
    snprintf(other->title, sizeof other->title, "Other game");
    Session_LevelLoaded(other, "");
    bytes = luaL_newstate();
    luaL_openlibs(bytes);
    other_connected = other_calls = 0;
    other_said[0] = other_level[0] = '\0';
}

static void end(void) {
    Session_Destroy(other);
    World_Destroy(other_world);
    World *w = game.world;
    GameRuntime_Stop(&game);
    World_Destroy(w);
    lua_close(bytes);
    remove_tree(DIR);
}

static void frames(int n) {
    for (int i = 0; i < n; i++) {
        GameRuntime_PreUpdate(&game, 1.0f / 60);
        Session_Update(other, GetTime());
        GameRuntime_PostUpdate(&game, 1.0f / 60);
        Session_Send(other, GetTime());
        WaitTime(0.004);
    }
}

// Runs code; true if there was no error and every is(got, want) in it held
static bool lua(const char *code) {
    static char text[8192];
    snprintf(text, sizeof text, "local function is(a, b) if a ~= b then error('got ' .. tostring(a) .. ', expected ' .. tostring(b), 2) end end\n"
                                "local function fails(what, f, ...) local ok, e = pcall(f, ...); if ok or not e:find(what, 1, true) then error('expected the error ' .. what .. ', got ' .. tostring(e), 2) end end\n%s", code);
    int before = ScriptVM_ErrorCount(game.scripts);
    return ScriptVM_RunString(game.scripts, text, "test") && ScriptVM_ErrorCount(game.scripts) == before;
}

static void other_sends(const char *name, const char *code) {       // code: the arguments, in Lua
    char text[512], why[128];
    static uint8_t data[4096];
    snprintf(text, sizeof text, "return table.pack(%s)", code);
    CHECK(luaL_dostring(bytes, text) == LUA_OK);
    int n = SaveLua_Encode(bytes, -1, data, sizeof data, why, sizeof why);
    CHECK(n > 0);
    CHECK(Session_SendMessage(other, 0, NET_CHANNEL_SCRIPT, name, data, n));
    lua_settop(bytes, 0);
}

TEST(playing_alone) {
    begin();
    CHECK(lua("is(Network.IsHost(), true); is(Network.IsOnline(), false); is(Network.LocalPlayer(), 0); is(Network.PlayerCount(), 1)\n"
              "is(Network.Status(), 'offline'); is(#Network.Players(), 1); is(Network.Players()[1].id, 0)\n"
              "Network.On('hit', function(sender, a, b, c) got = sender .. a.x .. tostring(b) .. c end)\n"
              "is(Network.SendHost('hit', { x = 5 }, nil, 'z'), true); is(got, '05nilz')\n"
              "is(Network.SendAll('hit', { x = 6 }, true, ''), true); is(got, '06true')\n"
              "Events.on('network.changed', function(e, k, v, old) change = tostring(e) .. k .. tostring(v) .. tostring(old) end)\n"
              "Network.Set(nil, 'round', 3); is(Network.Get(nil, 'round'), 3); is(change, 'nilround3nil'); is(Network.Get(nil, 'x', 9), 9)\n"
              "hero = Network.Spawn('hero.prefab', vector3(1, 2, 3), { values = { health = 100 } })\n"
              "is(Network.Get(hero, 'health'), 100); is(Network.IsMine(hero), true); is(Network.Owner(hero), 0)\n"));
    frames(2);
    CHECK(lua("Network.CallAll(hero, 'say', 'hi'); Network.CallHost(hero, 'say', '!'); Network.CallOwner(hero, 'say', '?'); is(heard, '0hi0!0?')\n"
              "Network.CallHost(hero, 'secret'); is(heard, '0hi0!0?')\n"         // only net_ functions
              "Network.Set(hero, 'health', 90); is(seen, 'health90100')\n"
              "Network.Set(hero, 'health', nil); is(Network.Get(hero, 'health', 1), 1)\n"
              "fails('cannot be sent', Network.SendHost, 'hit', print)\n"
              "fails('no player', Network.Spawn, 'hero.prefab', nil, { owner = 4 })\n"
              "fails('could not place', Network.Spawn, 'none.prefab')\n"
              "is(Network.EntityFromId(Network.EntityId(hero)), hero)\n"
              "is(Network.DataReady(), true); is(Network.GetData('sim'), nil); is(Network.DataVersion('sim'), 0)\n"
              "is(Network.SetData('sim', 'a\\0bcd'), true); is(Network.GetData('sim'), 'a\\0bcd'); is(Network.DataVersion('sim'), 1)\n"
              "is(Network.PatchData('sim', 2, 'XY'), true); is(Network.GetData('sim'), 'a\\0XYd'); is(Network.PatchData('sim', 4, 'XY'), false)\n"
              "is(Network.RemoveData('sim'), true); is(Network.GetData('sim'), nil)\n") == true);
    end();
}

TEST(hosting_from_lua) {
    begin();
    CHECK(lua("Network.SetPlayerName('Ann'); is(Network.Host(0, 4), true); is(Network.IsOnline(), true); is(Network.Status(), 'hosting')\n"
              "Events.on('network.joined', function(p, name) joined = p .. name; mine = Network.Spawn('hero.prefab', vector3(p, 0, 0), { owner = p }) end)\n"
              "Events.on('network.left', function(p, name) left = p .. name end)\n"
              "Network.On('hello', function(sender, what) Network.SendTo(sender, 'reply', what, sender); Network.SendAll('news', 7) end)\n"
              "Network.On('news', function(sender, n) news = sender + n end)\n"));
    snprintf(other->name, sizeof other->name, "Bob");
    CHECK(Session_Join(other, "127.0.0.1", Network_Port()));
    frames(40);
    CHECK_EQ_INT(other_connected, 1);
    CHECK(lua("is(joined, '1Bob'); is(Network.PlayerName(1), 'Bob'); is(Network.PlayerCount(), 2); is(Network.Owner(mine), 1); is(Network.IsMine(mine), false)"));
    CHECK_EQ_INT((int)World_ComponentCount(other_world, World_FindComponent(other_world, "CharacterController")), 1);
    // Player 1's character is not walked here: no falling
    CHECK(lua("x = world:get(mine, 'Transform').position.y"));
    frames(20);
    CHECK(lua("is(world:get(mine, 'Transform').position.y, x)"));
    other_sends("hello", "'abc'");
    frames(10);
    CHECK(strcmp(other_said, "news 7") == 0);
    CHECK(lua("is(news, 7)"));
    Entity theirs = ENTITY_NULL;
    for (Query q = World_Query(other_world, &other->network, 1); Query_Next(&q);) theirs = q.entity;
    CHECK(luaL_dostring(bytes, "return { 'yo', n = 1 }") == LUA_OK);
    uint8_t data[256]; char why[64];
    int n = SaveLua_Encode(bytes, -1, data, sizeof data, why, sizeof why);
    CHECK(Session_Call(other, 0, theirs, "say", data, n));
    CHECK(lua("Network.CallOwner(mine, 'wave')"));
    // Nonsense for arguments does nothing
    CHECK(Session_SendMessage(other, 0, NET_CHANNEL_SCRIPT, "news", "\xff\xfe\x01zz", 5));
    CHECK(Session_Call(other, 0, theirs, "say", "\x05", 1));
    frames(10);
    CHECK(lua("is(heard, '1yo'); is(news, 7)"));
    CHECK_EQ_INT(other_calls, 1);
    Session_Leave(other, NULL);
    frames(10);
    CHECK(lua("is(left, '1Bob'); is(world:alive(mine), false); Network.Leave(); is(Network.IsOnline(), false)"));
    end();
}

TEST(joining_from_lua) {
    begin();
    CHECK(Session_Host(other, 0, 4));
    char code[512];
    snprintf(code, sizeof code, "Events.on('network.connected', function() connected = Network.LocalPlayer() end)\n"
        "Events.on('network.disconnected', function(why) gone = why end)\n"
        "Events.on('network.spawned', function(e, owner) spawned = e; spawned_for = owner end)\n"
        "is(Network.Join('127.0.0.1', %d), true); is(Network.Status(), 'connecting'); is(Network.IsOnline(), false)\n", Transport_Port(other->transport));
    CHECK(lua(code));
    frames(40);
    CHECK(lua("is(connected, 1); is(Network.IsHost(), false)\n"
              "fails('only the host', Network.Spawn, 'hero.prefab'); fails('only the host', Network.Set, nil, 'a', 1)"));
    Entity mine = Session_Spawn(other, "hero.prefab", ENTITY_NULL, (Vector3){ 0, 50, 0 }, (Quaternion){ 0, 0, 0, 1 }, 1);
    Entity crate = Session_Spawn(other, "crate.prefab", ENTITY_NULL, (Vector3){ 5, 50, 0 }, (Quaternion){ 0, 0, 0, 1 }, 0);
    frames(60);
    // Ours falls here and the host hears of it; the host's crate stays where the host has it
    CHECK(lua("is(spawned ~= nil, true)"));
    CHECK(Scene_WorldPosition(other_world, mine).y < 49.5f);
    World *w = game.world;
    CHECK_NEAR(Scene_WorldPosition(w, Session_Find(other, 0) ? 0 : (Entity)Network_EntityFromId((int)Session_IdOf(other, crate))).y, 50, 1e-3);
    CHECK(lua("Network.SendHost('fire', 1, 'two')"));
    frames(5);
    CHECK(strcmp(other_said, "fire 1 two") == 0);
    Session_Leave(other, NULL);
    frames(10);
    CHECK(lua("is(gone, 'The host left'); is(Network.IsHost(), true); is(Network.LocalPlayer(), 0)"));
    CHECK(lua("Network.Join('127.0.0.1', 1); Network.Leave(); is(gone, 'You left the game'); is(Network.Status(), 'offline')"));
    // A host answers a search from each of its addresses, and is told once
    CHECK(Session_Host(other, 0, 4));
    snprintf(code, sizeof code, "hosts = 0; Events.on('network.found', function(h) hosts = hosts + 1; players = h.players .. '/' .. h.max_players end); Network.Search(%d)", Transport_Port(other->transport));
    CHECK(lua(code));
    frames(20);
    CHECK(lua("is(hosts, 1); is(players, '1/4')"));
    end();
}

TEST(levels_are_followed) {
    begin();
    World *w = World_Create();
    Scene_Register(w);
    Entity gate = Scene_Create(w, "gate", ENTITY_NULL);
    World_AddRaw(w, gate, World_FindComponent(w, "NetworkEntity"));
    Scene_NewIds(w, gate);
    CHECK(Scene_Save(w, DIR "/two.scene"));
    World_Destroy(w);
    CHECK(lua("Network.Host(0, 4)"));
    CHECK(Session_Join(other, "127.0.0.1", Network_Port()));
    frames(30);
    CHECK(lua("Level.load('two.scene')"));
    frames(10);
    CHECK(strcmp(other_level, "two.scene") == 0);
    CHECK(lua("Network.Leave()"));
    frames(5);
    // The other way round: the host goes, this game follows
    CHECK(Session_Host(other, 0, 4));
    char code[128];
    snprintf(code, sizeof code, "Network.Join('127.0.0.1', %d)", Transport_Port(other->transport));
    CHECK(lua(code));
    frames(30);
    Session_LevelUnloaded(other);
    CHECK(Scene_Load(other_world, DIR "/two.scene"));
    Session_LevelLoaded(other, "two.scene");
    frames(30);
    CHECK(lua("is(Level.current(), 'two.scene')"));
    Entity here = ENTITY_NULL;
    for (Query q = World_Query(game.world, &other->network, 1); Query_Next(&q);) here = q.entity;
    CHECK(here && Network_EntityId(here) > 0);
    end();
}

TEST(from_javascript) {
    begin();
    put_text(DIR "/net.js",
        "Network.On('add', (sender, a, b) => { globalThis.sum = sender + a + b; });\n"
        "Network.SendHost('add', 2, 3);\n"
        "if (globalThis.sum !== 5) throw new Error('sum is ' + globalThis.sum);\n"
        "Network.Set(null, 'names', ['a', 'b']);\n"
        "if (Network.Get(null, 'names')[1] !== 'b') throw new Error('names');\n"
        "const e = Network.Spawn('hero.prefab', vector3(1, 2, 3), { values: { hp: 5 } });\n"
        "if (Network.Get(e, 'hp') !== 5 || !Network.IsMine(e)) throw new Error('spawn');\n");
    int before = ScriptVM_ErrorCount(game.scripts);
    CHECK(ScriptVM_RunFile(game.scripts, "net.js"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(game.scripts), before);
    end();
}

TEST(from_python) {
    begin();
    put_text(DIR "/net.py",
        "total = []\n"
        "Network.On('add', lambda sender, a, b: total.append(sender + a + b))\n"
        "Network.SendHost('add', 2, 3)\n"
        "if total != [5]: raise Exception(f'total is {total}')\n"
        "Network.Set(None, 'names', ['a', 'b'])\n"
        "if Network.Get(None, 'names')[1] != 'b': raise Exception('names')\n"
        "e = Network.Spawn('hero.prefab', vector3(1, 2, 3), {'values': {'hp': 5}})\n"
        "if Network.Get(e, 'hp') != 5 or not Network.IsMine(e): raise Exception('spawn')\n");
    int before = ScriptVM_ErrorCount(game.scripts);
    CHECK(ScriptVM_RunFile(game.scripts, "net.py"));
    CHECK_EQ_INT(ScriptVM_ErrorCount(game.scripts), before);
    end();
}

int main(void) {
    RUN(playing_alone);
    RUN(hosting_from_lua);
    RUN(joining_from_lua);
    RUN(levels_are_followed);
    RUN(from_javascript);
    RUN(from_python);
    return TEST_RESULT();
}
