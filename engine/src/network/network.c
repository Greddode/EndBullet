#include "network/network_runtime.h"
#include "network/session.h"
#include "gameplay/game_core.h"
#include "scripting/save_lua.h"
#include "scripting/script_internal.h"
#include "engine/log.h"
#include "engine/app.h"
#include <raylib.h>
#include <raymath.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// The running game's session. One game runs at a time, so there is one.

static NetSession *net;
static lua_State  *net_L;
static struct ScriptVM *net_vm;
static int         handlers = LUA_NOREF;         // registry: message name -> function
static NetworkMessageFn c_message;
static void       *c_user;

// ---------- Lua values as bytes ----------

#define MESSAGE_ROOM NETWORK_MAX_DATA
static uint8_t message[MESSAGE_ROOM];

// The arguments from 'first' on, as a table with their number in n, encoded in 'message'
static int pack_arguments(lua_State *L, int first) {
    int n = lua_gettop(L) - first + 1;
    if (n < 0) n = 0;
    lua_createtable(L, n, 1);
    for (int i = 0; i < n; i++) { lua_pushvalue(L, first + i); lua_rawseti(L, -2, i + 1); }
    lua_pushinteger(L, n);
    lua_setfield(L, -2, "n");
    char why[128];
    int size = SaveLua_Encode(L, -1, message, MESSAGE_ROOM, why, sizeof why);
    lua_pop(L, 1);
    if (size < 0) return luaL_error(L, "this cannot be sent: %s (copy a vector with vector3(v))", why);
    return size;
}

// Pushes the arguments; -1 if the bytes make no sense
static int unpack_arguments(lua_State *L, const void *data, int size) {
    if (!SaveLua_Decode(L, data, size)) return -1;
    int table = lua_gettop(L), n = -1;
    if (lua_istable(L, table)) {
        lua_getfield(L, table, "n");
        n = lua_isinteger(L, -1) && lua_tointeger(L, -1) >= 0 && lua_tointeger(L, -1) <= 32 ? (int)lua_tointeger(L, -1) : -1;
        lua_pop(L, 1);
    }
    if (n >= 0 && lua_checkstack(L, n + 4)) for (int i = 1; i <= n; i++) lua_rawgeti(L, table, i);
    else n = -1;
    lua_remove(L, table);
    return n;
}

static void push_value(lua_State *L, const void *data, int size) {
    if (!size || !SaveLua_Decode(L, data, size)) lua_pushnil(L);
}

// ---------- What the session tells ----------

static void on_event(const NetEvent *e, void *user) {
    (void)user;
    lua_State *L = net_L;
    if (!L) return;
    int top = lua_gettop(L);
    const char *name = "";
    switch (e->type) {
    case NET_EVENT_CONNECTED:    name = "network.connected"; break;
    case NET_EVENT_DISCONNECTED: name = "network.disconnected"; lua_pushstring(L, e->text); break;
    case NET_EVENT_JOINED:       name = "network.joined"; lua_pushinteger(L, e->player); lua_pushstring(L, e->text); break;
    case NET_EVENT_LEFT:         name = "network.left"; lua_pushinteger(L, e->player); lua_pushstring(L, e->text); lua_pushstring(L, e->text2); break;
    case NET_EVENT_LEVEL:        name = "network.level"; lua_pushstring(L, e->text); break;
    case NET_EVENT_SPAWNED:      name = "network.spawned"; Script_PushEntity(L, e->entity); lua_pushinteger(L, e->player); break;
    case NET_EVENT_OWNER:        name = "network.owner"; Script_PushEntity(L, e->entity); lua_pushinteger(L, e->player); break;
    case NET_EVENT_DATA:         name = "network.data"; lua_pushstring(L, e->text); break;
    }
    GameCore_EmitStack(name, lua_gettop(L) - top);
}

static void on_message(int sender, uint8_t channel, const char *name, const void *data, int size, void *user) {
    (void)user;
    if (channel == NET_CHANNEL_C) { if (c_message) c_message(sender, name, data, size, c_user); return; }
    lua_State *L = net_L;
    if (!L) return;
    int top = lua_gettop(L);
    lua_rawgeti(L, LUA_REGISTRYINDEX, handlers);
    if (lua_getfield(L, -1, name) == LUA_TFUNCTION) {
        lua_pushinteger(L, sender);
        int n = unpack_arguments(L, data, size);
        if (n >= 0) Script_PCall(net_vm, n + 1, 0);
    } else if (sender == 0) Log_Warning("Network: nothing handles the message \"%s\" here (Network.On)", name);
    lua_settop(L, top);
}

// A call reaches only functions called net_..., so nobody can run a script's others from outside
static void on_call(int sender, Entity entity, const char *method, const void *data, int size, void *user) {
    (void)user;
    lua_State *L = net_L;
    if (!L) return;
    int top = lua_gettop(L);
    char name[NET_KEY_MAX + 8];
    snprintf(name, sizeof name, "net_%s", method);
    lua_pushinteger(L, sender);
    int n = unpack_arguments(L, data, size);
    if (n >= 0) Script_CallMethodN(net_vm, entity, name, n + 1);
    lua_settop(L, top);
}

static void on_changed(Entity entity, const char *key, const void *data, int size, const void *old, int old_size, void *user) {
    (void)user;
    lua_State *L = net_L;
    if (!L) return;
    int top = lua_gettop(L);
    if (entity) {
        lua_pushstring(L, key);
        push_value(L, data, size);
        push_value(L, old, old_size);
        Script_CallMethodN(net_vm, entity, "on_network_changed", 3);
        lua_settop(L, top);
    }
    Script_PushEntity(L, entity);
    lua_pushstring(L, key);
    push_value(L, data, size);
    push_value(L, old, old_size);
    GameCore_EmitStack("network.changed", 4);
}

static void on_found(const NetFound *f, void *user) {
    (void)user;
    lua_State *L = net_L;
    if (!L) return;
    lua_createtable(L, 0, 6);
    lua_pushstring(L, f->address);      lua_setfield(L, -2, "address");
    lua_pushinteger(L, f->port);        lua_setfield(L, -2, "port");
    lua_pushstring(L, f->title);        lua_setfield(L, -2, "title");
    lua_pushinteger(L, f->players);     lua_setfield(L, -2, "players");
    lua_pushinteger(L, f->max_players); lua_setfield(L, -2, "max_players");
    lua_pushboolean(L, f->password);    lua_setfield(L, -2, "password");
    GameCore_EmitStack("network.found", 1);
}

// ---------- The Lua functions ----------

static NetSession *session(lua_State *L) {
    if (!net) luaL_error(L, "there is no game running");
    return net;
}

static int player_argument(lua_State *L, int idx) { return (int)luaL_checkinteger(L, idx); }

// Network.Spawn(prefab [, position [, { owner, rotation, parent, values }]]) -> entity
static int l_spawn(lua_State *L) {
    NetSession *s = session(L);
    const char *prefab = luaL_checkstring(L, 1);
    Vector3 position = lua_isnoneornil(L, 2) ? (Vector3){ 0 } : Script_CheckVector3(L, 2);
    Quaternion rotation = QuaternionIdentity();
    Entity parent = ENTITY_NULL;
    int owner = 0;
    if (!lua_isnoneornil(L, 3)) {
        luaL_checktype(L, 3, LUA_TTABLE);
        if (lua_getfield(L, 3, "rotation") != LUA_TNIL) rotation = Script_CheckQuaternion(L, -1);
        if (lua_getfield(L, 3, "parent") != LUA_TNIL) parent = Script_CheckEntity(L, -1);
        if (lua_getfield(L, 3, "owner") != LUA_TNIL) owner = (int)luaL_checkinteger(L, -1);
        lua_settop(L, 3);
    }
    if (!Session_IsHost(s)) return luaL_error(L, "Network.Spawn: only the host places shared entities; send it a message");
    if (!Network_HasPlayer(owner)) return luaL_error(L, "Network.Spawn: there is no player %d", owner);
    Entity e = Session_Spawn(s, prefab, parent, position, rotation, owner);
    if (!e) return luaL_error(L, "Network.Spawn: could not place %s", prefab);
    if (lua_istable(L, 3) && lua_getfield(L, 3, "values") == LUA_TTABLE) {
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            char why[128];
            uint8_t value[NET_VALUE_MAX];
            if (lua_type(L, -2) != LUA_TSTRING) return luaL_error(L, "Network.Spawn: values go by names");
            int n = SaveLua_Encode(L, -1, value, sizeof value, why, sizeof why);
            if (n < 0) return luaL_error(L, "Network.Spawn: the value \"%s\": %s", lua_tostring(L, -2), why);
            Session_SetValue(s, e, lua_tostring(L, -2), value, n);
            lua_pop(L, 1);
        }
    }
    Script_PushEntity(L, e);
    return 1;
}

// Network.Players() -> { { id, name, ping }, ... }, the host first
static int l_players(lua_State *L) {
    lua_newtable(L);
    int n = 0;
    for (int i = 0; i < NETWORK_MAX_PLAYERS; i++) {
        if (!Network_HasPlayer(i)) continue;
        lua_createtable(L, 0, 3);
        lua_pushinteger(L, i);                      lua_setfield(L, -2, "id");
        lua_pushstring(L, Network_PlayerName(i));   lua_setfield(L, -2, "name");
        lua_pushnumber(L, Network_Ping(i));         lua_setfield(L, -2, "ping");
        lua_rawseti(L, -2, ++n);
    }
    return 1;
}

// Network.Set(entity | nil, name, value)
static int l_set(lua_State *L) {
    NetSession *s = session(L);
    Entity e = lua_isnil(L, 1) ? ENTITY_NULL : Script_CheckEntity(L, 1);
    const char *key = luaL_checkstring(L, 2);
    luaL_checkany(L, 3);
    uint8_t value[NET_VALUE_MAX];
    char why[128];
    int n = lua_isnil(L, 3) ? 0 : SaveLua_Encode(L, 3, value, sizeof value, why, sizeof why);
    if (n < 0) return luaL_error(L, "Network.Set: \"%s\": %s (%d bytes at most)", key, why, NET_VALUE_MAX);
    if (!Session_IsHost(s)) return luaL_error(L, "Network.Set: only the host sets shared values; send it a message");
    if (!Session_SetValue(s, e, key, value, n)) return luaL_error(L, "Network.Set: \"%s\" could not be set (see the log)", key);
    return 0;
}

// Network.Get(entity | nil, name [, default])
static int l_get(lua_State *L) {
    NetSession *s = session(L);
    Entity e = lua_isnil(L, 1) ? ENTITY_NULL : Script_CheckEntity(L, 1);
    int size;
    const void *data = Session_GetValue(s, e, luaL_checkstring(L, 2), &size);
    if (data && SaveLua_Decode(L, data, size)) return 1;
    lua_settop(L, 3);
    return 1;
}

// Network.On(name, fn | nil): one function for each message; a new one takes the old one's place
static int l_on(lua_State *L) {
    luaL_checkstring(L, 1);
    if (!lua_isnoneornil(L, 2)) luaL_checktype(L, 2, LUA_TFUNCTION);
    lua_settop(L, 2);
    lua_rawgeti(L, LUA_REGISTRYINDEX, handlers);
    lua_insert(L, 1);
    lua_settable(L, 1);
    return 0;
}

static int send_message(lua_State *L, int player, int name) {
    NetSession *s = session(L);
    const char *what = luaL_checkstring(L, name);
    int size = pack_arguments(L, name + 1);
    uint8_t *own = lua_newuserdatauv(L, (size_t)size, 0);     // a handler on this machine may send in turn
    memcpy(own, message, (size_t)size);
    lua_pushboolean(L, Session_SendMessage(s, player, NET_CHANNEL_SCRIPT, what, own, size));
    return 1;
}
static int l_send_host(lua_State *L) { return send_message(L, 0, 1); }
static int l_send_all(lua_State *L)  { return send_message(L, NETWORK_ALL, 1); }
static int l_send_to(lua_State *L)   { return send_message(L, player_argument(L, 1) < 0 ? NETWORK_MAX_PLAYERS : player_argument(L, 1), 2); }

static int send_call(lua_State *L, int player) {
    NetSession *s = session(L);
    Entity e = Script_CheckEntity(L, 1);
    const char *method = luaL_checkstring(L, 2);
    int size = pack_arguments(L, 3);
    uint8_t *own = lua_newuserdatauv(L, (size_t)size, 0);
    memcpy(own, message, (size_t)size);
    lua_pushboolean(L, Session_Call(s, player, e, method, own, size));
    return 1;
}
static int l_call_host(lua_State *L)  { return send_call(L, 0); }
static int l_call_all(lua_State *L)   { return send_call(L, NETWORK_ALL); }
static int l_call_owner(lua_State *L) { return send_call(L, Session_OwnerOf(session(L), Script_CheckEntity(L, 1))); }

// Network.SetData(name, bytes), Network.PatchData(name, offset, bytes), Network.GetData(name) -> bytes | nil, ...: shared data blocks (Lua strings are plain bytes)
static int l_set_data(lua_State *L) {
    size_t n;
    const char *name = luaL_checkstring(L, 1), *bytes = luaL_checklstring(L, 2, &n);
    if (!Session_IsHost(session(L))) return luaL_error(L, "Network.SetData: only the host shares data; send it a message");
    lua_pushboolean(L, n <= INT32_MAX && Data_Set(net, name, bytes, (int)n));
    return 1;
}
static int l_patch_data(lua_State *L) {
    size_t n;
    const char *name = luaL_checkstring(L, 1), *bytes = luaL_checklstring(L, 3, &n);
    lua_Integer at = luaL_checkinteger(L, 2);
    if (!Session_IsHost(session(L))) return luaL_error(L, "Network.PatchData: only the host shares data");
    lua_pushboolean(L, at >= 0 && at <= INT32_MAX && n <= INT32_MAX && Data_Patch(net, name, (int)at, bytes, (int)n));
    return 1;
}
static int l_get_data(lua_State *L) {
    int size;
    const void *p = Data_Get(session(L), luaL_checkstring(L, 1), &size);
    if (!p) lua_pushnil(L); else lua_pushlstring(L, p, (size_t)size);
    return 1;
}

static void open_lua(struct ScriptVM *vm) {
    static const luaL_Reg fns[] = {
        { "Spawn", l_spawn }, { "Players", l_players }, { "Set", l_set }, { "Get", l_get }, { "On", l_on },
        { "SendHost", l_send_host }, { "SendAll", l_send_all }, { "SendTo", l_send_to },
        { "SetData", l_set_data }, { "PatchData", l_patch_data }, { "GetData", l_get_data },
        { "CallHost", l_call_host }, { "CallAll", l_call_all }, { "CallOwner", l_call_owner }, { NULL, NULL },
    };
    net_vm = vm;
    net_L = ScriptVM_Lua(vm);
    lua_newtable(net_L);
    handlers = luaL_ref(net_L, LUA_REGISTRYINDEX);
    Script_OpenModule(net_L, "Network", fns);
}

// ---------- The runtime ----------

// EB_NETWORK=host[:port] or join[:address[:port]]: a game that hosts or joins as it starts. The
// editor plays a multiplayer game with several windows this way (Play > Players).
static void start_from_environment(void) {
    const char *e = getenv("EB_NETWORK");
    if (!e || !e[0]) return;
    const char *name = getenv("EB_NETWORK_NAME");
    if (name && name[0]) Network_SetPlayerName(name);
    char text[256];
    snprintf(text, sizeof text, "%s", e);
    char *what = text, *rest = strchr(text, ':');
    if (rest) *rest++ = '\0';
    if (strcmp(what, "host") == 0) Network_Host(rest ? atoi(rest) : NETWORK_PORT, NETWORK_MAX_PLAYERS);
    else if (strcmp(what, "join") == 0) {
        char *port = rest ? strchr(rest, ':') : NULL;
        if (port) *port++ = '\0';
        Network_Join(rest && rest[0] ? rest : "127.0.0.1", port ? atoi(port) : NETWORK_PORT);
    } else Log_Warning("EB_NETWORK is host:port or join:address:port, not %s", e);
}

void Network_Open(GameHost *h, bool (*load_level)(const char *name, void *user)) {
    net = Session_Create(h->world, h->project ? h->project->root : "");
    if (!net) return;
    if (h->project) Session_SetGame(net, h->project->name, h->project->version);
    if (h->project) snprintf(net->title, sizeof net->title, "%s", h->project->name);
    SessionCallbacks cb = { .event = on_event, .message = on_message, .call = on_call, .changed = on_changed,
                            .found = on_found, .load_level = load_level };
    Session_SetCallbacks(net, &cb);
    if (h->scripts) open_lua(h->scripts);
    Session_LevelLoaded(net, "");
    start_from_environment();
}

void Network_Close(void) {
    Session_Destroy(net);
    net = NULL;
    net_L = NULL;                                // the scripts' state closes with its VM
    net_vm = NULL;
    handlers = LUA_NOREF;
    c_message = NULL;
    c_user = NULL;
}

void Network_BeginFrame(void)               { if (net) Session_Update(net, GetTime()); }
void Network_EndFrame(void)                 { if (net) Session_Send(net, GetTime()); }
void Network_LevelGone(void)                { if (net) Session_LevelUnloaded(net); }
void Network_LevelHere(const char *name)    { if (net) Session_LevelLoaded(net, name); }

// ---------- network.h ----------

static void set_text(char *out, size_t size, const char *text) { snprintf(out, size, "%s", text ? text : ""); }

bool Network_Host(int port, int max_players)        { return net && Session_Host(net, port, max_players); }
bool Network_Join(const char *address, int port)    { return net && Session_Join(net, address, port); }
void Network_Leave(void) {
    if (!net) return;
    bool was_guest = net->mode == SESSION_CLIENT || net->mode == SESSION_JOINING;
    Session_Leave(net, NULL);
    if (was_guest) on_event(&(NetEvent){ .type = NET_EVENT_DISCONNECTED, .text = "You left the game" }, NULL);
}
bool Network_IsDedicated(void)                      { return App_IsHeadless(); }
bool Network_IsHost(void)                           { return !net || Session_IsHost(net); }
bool Network_IsOnline(void)                         { return net && Session_IsOnline(net); }
const char *Network_Status(void)                    { return net ? Session_Status(net) : "offline"; }
int  Network_Port(void)                             { return net && net->mode == SESSION_HOST ? Transport_Port(net->transport) : 0; }

void Network_SetPlayerName(const char *name) {
    if (!net) return;
    set_text(net->name, sizeof net->name, name && name[0] ? name : NO_NAME);
    if (!Session_IsOnline(net)) snprintf(net->players[0].name, sizeof net->players[0].name, "%s", net->name);
}
void Network_SetPassword(const char *password)      { if (net) set_text(net->password, sizeof net->password, password); }
void Network_SetGameTitle(const char *title)        { if (net) set_text(net->title, sizeof net->title, title); }

int  Network_LocalPlayer(void)                      { return net ? net->me : 0; }
bool Network_HasPlayer(int player)                  { return net ? player >= 0 && player < NETWORK_MAX_PLAYERS && net->players[player].used : player == 0; }
int  Network_PlayerCount(void) {
    int n = 0;
    for (int i = 0; i < NETWORK_MAX_PLAYERS; i++) n += Network_HasPlayer(i);
    return n;
}
const char *Network_PlayerName(int player)          { return net && Network_HasPlayer(player) ? net->players[player].name : ""; }
float Network_Ping(int player) {
    if (!net || player < 0 || player >= NETWORK_MAX_PLAYERS) return 0;
    int peer = net->mode == SESSION_HOST ? player - 1 : net->mode == SESSION_CLIENT && player == 0 ? 0 : -1;
    return Transport_PeerStats(net->transport, peer).ping * 1000;
}
void Network_Kick(int player, const char *reason) {
    if (net && net->mode == SESSION_HOST && player > 0 && Network_HasPlayer(player)) Transport_Kick(net->transport, player - 1, reason);
}
void Network_Search(int port) {
    if (!net || port < 1 || port > 65535) return;
    if (!net->searcher) net->searcher = Transport_Searcher(net->game);
    net->found_count = 0;
    Transport_Search(net->searcher, (uint16_t)port);
}

int    Network_EntityId(Entity entity)              { return net ? (int)Session_IdOf(net, entity) : 0; }
Entity Network_EntityFromId(int id)                 { return net ? Session_Find(net, (uint32_t)id) : ENTITY_NULL; }
int    Network_Owner(Entity entity)                 { return net ? Session_OwnerOf(net, entity) : 0; }
bool   Network_IsMine(Entity entity)                { return Network_Owner(entity) == Network_LocalPlayer(); }
void   Network_SetOwner(Entity entity, int player)  { if (net) Session_SetOwner(net, entity, player); }
void   Network_Teleport(Entity entity, Vector3 position) { if (net) Session_Teleport(net, entity, position, NULL); }

double Network_Time(void) {
    if (!net) return 0;
    if (net->mode != SESSION_CLIENT || !net->peers[0].offset_count) return net->now;
    return net->now - net->peers[0].offset + Transport_PeerStats(net->transport, 0).ping / 2;
}
void Network_SetTickRate(int per_second) {
    if (net && net->mode != SESSION_CLIENT) net->tick_rate = per_second < 5 ? 5 : per_second > 120 ? 120 : per_second;
}
void Network_Simulate(float latency_ms, float jitter_ms, float loss_percent) {
    if (!net) return;
    net->sim_latency = latency_ms / 1000;
    net->sim_jitter = jitter_ms / 1000;
    net->sim_loss = loss_percent / 100;
    Transport_Simulate(net->transport, net->sim_latency, net->sim_jitter, net->sim_loss);
}
int Network_BytesPerSecond(void)                    { return net && net->transport ? net->bytes_per_second : 0; }

void Network_OnMessage(NetworkMessageFn fn, void *user) { c_message = fn; c_user = user; }
bool Network_SendData(int player, const char *name, const void *data, int size) {
    return net && Session_SendMessage(net, player, NET_CHANNEL_C, name, data, size);
}
Entity Network_SpawnPrefab(const char *prefab, Vector3 position, Quaternion rotation, int owner) {
    return net ? Session_Spawn(net, prefab, ENTITY_NULL, position, rotation, owner) : ENTITY_NULL;
}

// ---------- Shared data blocks ----------
bool Network_SetData(const char *name, const void *data, int size)   { return net && name && Data_Set(net, name, data, size); }
bool Network_PatchData(const char *name, int offset, const void *data, int size) { return net && name && Data_Patch(net, name, offset, data, size); }
bool Network_RemoveData(const char *name)                            { return net && name && Data_Remove(net, name); }
const void *Network_GetData(const char *name, int *size)             { if (size) *size = 0; return net && name ? Data_Get(net, name, size) : NULL; }
bool Network_DataComplete(const char *name)                          { return net && name && Data_Complete(net, name); }
int  Network_DataVersion(const char *name)                           { return net && name ? (int)Data_Version(net, name) : 0; }
bool Network_DataReady(void)                                         { return !net || Data_Ready(net); }
void Network_VerifyData(void)                                        { if (net) Data_Verify(net); }
void Network_SetDataRate(int bytes_per_second)                       { if (net) Data_SetRate(net, bytes_per_second); }
uint64_t Network_DataChecksum(const char *name)                      { return net && name ? Data_Checksum(net, name) : 0; }
