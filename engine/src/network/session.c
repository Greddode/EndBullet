#include "network/session.h"
#include "engine/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Connections, players, levels and messages. What the transport brings is first put in an
// inbox and handled when the transport is done, so a script may leave, host or join from
// inside any event.

#define SESSION_TIMEOUT   20            // a machine may be this long busy loading a level
#define MESSAGES_A_SECOND 2000          // from one client, before it is thrown out
#define INBOX_MAX         (64 * 1024 * 1024)

enum { IN_CONNECTED, IN_DISCONNECTED, IN_MESSAGE, IN_FAST, IN_FOUND };

// ---------- Small things ----------

void Net_Emit(NetSession *s, NetEventType type, int player, Entity entity, const char *text, const char *text2) {
    NetEvent e = { type, player, entity, text ? text : "", text2 ? text2 : "" };
    if (s->on.event) s->on.event(&e, s->on.user);
}

static void clean_text(char *text) {                    // control characters and broken UTF-8 leads could upset a UI
    for (unsigned char *c = (unsigned char *)text; *c; c++) if (*c < 32 || *c == 127) *c = ' ';
}

bool Net_ReadText(ByteReader *r, char *out, int size) {
    Bytes_String(r, out, size);
    if (strlen(out) != 0) clean_text(out);
    return r->ok;
}

static void put_text(ByteWriter *w, const char *text) {
    char cut[256];
    snprintf(cut, sizeof cut, "%s", text);
    Bytes_PutString(w, cut);
}

static uint32_t hash_text(uint32_t h, const char *text) {
    for (const unsigned char *c = (const unsigned char *)text; *c; c++) h = (h ^ *c) * 16777619u;
    return (h ^ 0xFF) * 16777619u;
}

// A level or prefab the host names: a file of the project, nothing outside it
bool Net_SafePath(const char *path) {
    return path[0] && path[0] != '/' && path[0] != '\\' && !strstr(path, "..") &&
           (!strchr(path, ':') || strncmp(path, "guid:", 5) == 0);
}

static ByteWriter begin(NetSession *s, uint8_t type) {
    ByteWriter w = Bytes_Writer(s->scratch, NET_SCRATCH);
    Bytes_PutU8(&w, type);
    return w;
}

static bool send_to(NetSession *s, int peer, const ByteWriter *w) {
    if (!w->ok) { Log_Error("Network: a message is too long; not sent"); return false; }
    return Transport_Send(s->transport, peer, w->buf, w->len);
}

// To every client that is in the game (ready_only: and has the level), but one
static void send_all(NetSession *s, const ByteWriter *w, int except_peer, bool ready_only) {
    for (int i = 0; i < TRANSPORT_MAX_PEERS; i++)
        if (i != except_peer && s->players[i + 1].used && (!ready_only || s->peers[i].ready)) send_to(s, i, w);
}

// ---------- Creating ----------

NetSession *Session_Create(World *world, const char *root) {
    NetSession *s = calloc(1, sizeof *s);
    if (!s) return NULL;
    s->scratch = malloc(NET_SCRATCH);
    if (!s->scratch) { free(s); return NULL; }
    s->world = world;
    s->transform = Scene_Register(world).transform;
    s->network = World_RegisterComponent(world, &CNetworkEntityType);
    s->character = World_FindComponent(world, "CharacterController");
    s->body2d = World_FindComponent(world, "Body2D");
    snprintf(s->root, sizeof s->root, "%s", root ? root : "");
    snprintf(s->name, sizeof s->name, NO_NAME);
    s->tick_rate = NET_TICK_RATE;
    s->next_id = 1;
    s->players[0].used = true;
    snprintf(s->players[0].name, sizeof s->players[0].name, "%s", s->name);
    Session_SetGame(s, "", "");
    return s;
}

void Session_Destroy(NetSession *s) {
    if (!s) return;
    s->on = (SessionCallbacks){ 0 };
    Transport_Stop(s->transport, NULL);
    Transport_Stop(s->searcher, NULL);
    s->transport = NULL;
    Objects_Clear(s);
    for (int i = 0; i < TRANSPORT_MAX_PEERS; i++) Objects_PeerReset(s, i);
    Data_Free(s);
    Values_Clear(&s->named);
    free(s->objects);
    free(s->table);
    free(s->inbox);
    free(s->scratch);
    free(s);
}

void Session_SetCallbacks(NetSession *s, const SessionCallbacks *table) { s->on = *table; }

void Session_SetGame(NetSession *s, const char *name, const char *version) {
    s->game = hash_text(hash_text(2166136261u, name), version);
}

bool Session_IsHost(const NetSession *s)   { return s->mode != SESSION_CLIENT; }
bool Session_IsOnline(const NetSession *s) { return s->mode == SESSION_HOST || s->mode == SESSION_CLIENT; }

const char *Session_Status(const NetSession *s) {
    switch (s->mode) {
    case SESSION_HOST:    return "hosting";
    case SESSION_JOINING: return "connecting";
    case SESSION_CLIENT:  return s->announced ? "connected" : "connecting";
    default:              return "offline";
    }
}

// ---------- Hosting, joining, leaving ----------

static void set_player(NetSession *s, int player, const char *name) {
    s->players[player].used = true;
    snprintf(s->players[player].name, sizeof s->players[player].name, "%s", name);
}

static void reset_connection(NetSession *s) {
    for (int i = 0; i < TRANSPORT_MAX_PEERS; i++) { Objects_PeerReset(s, i); Data_PeerReset(s, i); }
    memset(s->players, 0, sizeof s->players);
    s->inbox_size = 0;
    s->generation++;
    s->me = 0;
    s->waiting_for_level = s->welcomed = s->announced = false;
    set_player(s, 0, s->name);
}

static void close_transport(NetSession *s, const char *reason) {
    Transport *t = s->transport;
    s->transport = NULL;
    Transport_Stop(t, reason);
}

void Session_Leave(NetSession *s, const char *reason) {
    SessionMode was = s->mode;
    if (was == SESSION_OFFLINE) return;
    close_transport(s, reason);
    s->mode = SESSION_OFFLINE;
    reset_connection(s);
    if (was == SESSION_CLIENT || was == SESSION_JOINING) Data_ClientReset(s);      // what the host shared goes with it
    if (was != SESSION_JOINING) Objects_AfterLeaving(s, was == SESSION_CLIENT);
}

static void update_info(NetSession *s) {                // what a search is told
    uint8_t info[TRANSPORT_MAX_INFO];
    int players = 0;
    for (int i = 0; i < NETWORK_MAX_PLAYERS; i++) players += s->players[i].used;
    ByteWriter w = Bytes_Writer(info, sizeof info);
    Bytes_PutU32(&w, s->host_number);
    Bytes_PutU8(&w, (uint8_t)players);
    Bytes_PutU8(&w, (uint8_t)s->max_players);
    Bytes_PutU8(&w, s->password[0] != 0);
    put_text(&w, s->title);
    Transport_SetInfo(s->transport, info, s->title[0] && w.ok ? w.len : 0);
}

bool Session_Host(NetSession *s, int port, int max_players) {
    if (port < 0 || port > 65535) { Log_Error("Network.Host: a port is 0 to 65535"); return false; }
    if (max_players < 2) max_players = 2;
    if (max_players > NETWORK_MAX_PLAYERS) max_players = NETWORK_MAX_PLAYERS;
    Session_Leave(s, NULL);
    TransportConfig config = { .game = s->game, .max_peers = max_players - 1, .password = s->password, .timeout = SESSION_TIMEOUT };
    s->transport = Transport_Host((uint16_t)port, &config);
    if (!s->transport) return false;
    reset_connection(s);
    s->mode = SESSION_HOST;
    if (strcmp(s->name, NO_NAME) == 0) set_player(s, 0, NO_NAME " 1");
    s->max_players = max_players;
    s->host_number = Scene_RandomId();
    s->next_tick = 0;
    Transport_Simulate(s->transport, s->sim_latency, s->sim_jitter, s->sim_loss);
    update_info(s);
    Log_Info("Network: hosting on UDP port %u, up to %d players", (unsigned)Transport_Port(s->transport), max_players);
    return true;
}

bool Session_Join(NetSession *s, const char *address, int port) {
    if (port < 1 || port > 65535) { Log_Error("Network.Join: a port is 1 to 65535"); return false; }
    Session_Leave(s, NULL);
    uint8_t hello[64];
    ByteWriter w = Bytes_Writer(hello, sizeof hello);
    put_text(&w, s->name);
    TransportConfig config = { .game = s->game, .password = s->password, .hello = hello, .hello_size = w.len, .timeout = SESSION_TIMEOUT };
    s->transport = Transport_Join(address, (uint16_t)port, &config);
    if (!s->transport) return false;
    reset_connection(s);
    s->mode = SESSION_JOINING;
    s->next_tick = 0;
    Transport_Simulate(s->transport, s->sim_latency, s->sim_jitter, s->sim_loss);
    Log_Info("Network: joining %s, port %d", address, port);
    return true;
}

// ---------- The inbox ----------

static void inbox_add(NetSession *s, uint8_t type, int from, const void *data, int size) {
    int need = s->inbox_size + 6 + size;
    if (need > INBOX_MAX) return;
    if (need > s->inbox_room) {
        int room = s->inbox_room ? s->inbox_room : 16384;
        while (room < need) room *= 2;
        uint8_t *bigger = realloc(s->inbox, (size_t)room);
        if (!bigger) return;
        s->inbox = bigger;
        s->inbox_room = room;
    }
    uint8_t *p = s->inbox + s->inbox_size;
    p[0] = type;
    p[1] = (uint8_t)from;
    memcpy(p + 2, &size, 4);
    if (size) memcpy(p + 6, data, (size_t)size);
    s->inbox_size = need;
}

static void on_connected(int peer, const uint8_t *hello, int size, void *user) { inbox_add(user, IN_CONNECTED, peer, hello, size); }
static void on_disconnected(int peer, const char *reason, void *user) {
    inbox_add(user, IN_DISCONNECTED, peer, reason, (int)strlen(reason) + 1);
}
static void on_message(int peer, const uint8_t *data, int size, bool fast, void *user) {
    inbox_add(user, fast ? IN_FAST : IN_MESSAGE, peer, data, size);
}
static void on_found(const char *address, uint16_t port, const uint8_t *info, int size, void *user) {
    uint8_t b[TRANSPORT_MAX_INFO + 64];
    ByteWriter w = Bytes_Writer(b, sizeof b);
    put_text(&w, address);
    Bytes_PutU16(&w, port);
    Bytes_PutBytes(&w, info, size);
    if (w.ok) inbox_add(user, IN_FOUND, 0, b, w.len);
}

// ---------- Levels ----------

static void client_ready(NetSession *s) {               // we stand on the host's level
    s->waiting_for_level = false;
    ByteWriter w = begin(s, MSG_READY);
    Bytes_PutU16(&w, s->level_number);
    send_to(s, 0, &w);
}

static void go_to_level(NetSession *s, const char *name) {
    snprintf(s->wanted_level, sizeof s->wanted_level, "%s", name);
    s->waiting_for_level = true;
    if (s->on.load_level && (!name[0] || Net_SafePath(name)) && s->on.load_level(name, s->on.user)) return;
    Net_Emit(s, NET_EVENT_LEVEL, 0, ENTITY_NULL, name, NULL);         // a level made by code: the scripts know how
}

void Session_LevelUnloaded(NetSession *s) {
    for (int i = 0; i < TRANSPORT_MAX_PEERS; i++) s->peers[i].ready = false;
    Objects_Clear(s);
    if (s->mode != SESSION_CLIENT) Objects_RegisterNew(s, false);       // the kept ones: the clients get them anew
}

void Session_LevelLoaded(NetSession *s, const char *name) {
    snprintf(s->level, sizeof s->level, "%s", name);
    if (s->mode == SESSION_CLIENT) {
        if (!s->waiting_for_level) Log_Warning("Network: only the host changes the level; this machine left it");
        else if (strcmp(name, s->wanted_level) == 0) client_ready(s);
        else Log_Warning("Network: the host is on level \"%s\", not \"%s\"", s->wanted_level, name);
        return;
    }
    s->level_number++;
    for (int i = 0; i < TRANSPORT_MAX_PEERS; i++) s->peers[i].ready = false;
    Objects_RegisterNew(s, true);
    if (s->mode != SESSION_HOST) return;
    ByteWriter w = begin(s, MSG_LEVEL);
    Bytes_PutU16(&w, s->level_number);
    put_text(&w, name);
    send_all(s, &w, -1, false);
}

// ---------- Messages the host handles ----------

static void host_connected(NetSession *s, int peer, ByteReader *r) {
    char name[NETWORK_NAME];
    int player = peer + 1;
    if (!Net_ReadText(r, name, sizeof name) || !name[0] || strcmp(name, NO_NAME) == 0) snprintf(name, sizeof name, NO_NAME " %d", player + 1);
    Objects_PeerReset(s, peer);
    Data_PeerReset(s, peer);
    set_player(s, player, name);
    ByteWriter w = begin(s, MSG_WELCOME);
    Bytes_PutU8(&w, (uint8_t)player);
    Bytes_PutU8(&w, (uint8_t)s->tick_rate);
    int count = 0;
    for (int i = 0; i < NETWORK_MAX_PLAYERS; i++) count += s->players[i].used;
    Bytes_PutU8(&w, (uint8_t)count);
    for (int i = 0; i < NETWORK_MAX_PLAYERS; i++)
        if (s->players[i].used) { Bytes_PutU8(&w, (uint8_t)i); put_text(&w, s->players[i].name); }
    Values_Write(&s->named, &w);
    Bytes_PutU16(&w, s->level_number);
    put_text(&w, s->level);
    if (!send_to(s, peer, &w)) return;
    w = begin(s, MSG_PLAYER_JOINED);
    Bytes_PutU8(&w, (uint8_t)player);
    put_text(&w, name);
    send_all(s, &w, peer, false);
    update_info(s);
    Log_Info("Network: %s joined as player %d", name, player);
    Net_Emit(s, NET_EVENT_JOINED, player, ENTITY_NULL, name, NULL);
}

static void host_disconnected(NetSession *s, int peer, const char *reason) {
    int player = peer + 1;
    if (!s->players[player].used) return;
    char name[NETWORK_NAME];
    snprintf(name, sizeof name, "%s", s->players[player].name);
    s->players[player].used = false;
    Objects_PeerReset(s, peer);
    Data_PeerReset(s, peer);
    ByteWriter w = begin(s, MSG_PLAYER_LEFT);
    Bytes_PutU8(&w, (uint8_t)player);
    put_text(&w, reason);
    send_all(s, &w, -1, false);
    update_info(s);
    Log_Info("Network: %s (player %d) left: %s", name, player, reason);
    uint32_t generation = s->generation;
    Net_Emit(s, NET_EVENT_LEFT, player, ENTITY_NULL, name, reason);    // before their things go
    if (s->generation == generation) Objects_PlayerLeft(s, player);
}

static void read_message(NetSession *s, int sender, ByteReader *r) {
    uint8_t channel = Bytes_U8(r);
    char name[NET_KEY_MAX];
    if (!Net_ReadText(r, name, sizeof name)) return;
    if (s->on.message) s->on.message(sender, channel, name, r->buf + r->pos, r->len - r->pos, s->on.user);
}

static void read_call(NetSession *s, int sender, ByteReader *r) {
    uint32_t id = Bytes_U32(r);
    char method[NET_KEY_MAX];
    if (!Net_ReadText(r, method, sizeof method)) return;
    Entity e = Session_Find(s, id);
    if (e && s->on.call) s->on.call(sender, e, method, r->buf + r->pos, r->len - r->pos, s->on.user);
}

static void host_message(NetSession *s, int peer, ByteReader *r) {
    NetPeer *p = &s->peers[peer];
    if (s->now - p->second >= 1) { p->second = s->now; p->messages = 0; }
    if (++p->messages > MESSAGES_A_SECOND) { Transport_Kick(s->transport, peer, "Too many messages"); return; }
    switch (Bytes_U8(r)) {
    case MSG_READY:
        if (Bytes_U16(r) == s->level_number && r->ok && !p->ready) Objects_SendAll(s, peer);
        break;
    case MSG_MESSAGE: read_message(s, peer + 1, r); break;
    case MSG_CALL:    if (p->ready) read_call(s, peer + 1, r); break;
    case MSG_DATA:    if (p->ready) Data_Read(s, peer, r); break;
    default: break;
    }
}

// ---------- Messages a client handles ----------

static void client_welcome(NetSession *s, ByteReader *r) {
    if (s->welcomed) return;
    int me = Bytes_U8(r), rate = Bytes_U8(r), count = Bytes_U8(r);
    if (!r->ok || me < 1 || me >= NETWORK_MAX_PLAYERS || rate < 1) return;
    Objects_Clear(s);
    Values_Clear(&s->named);
    s->mode = SESSION_CLIENT;
    s->welcomed = true;
    s->me = me;
    s->tick_rate = rate;
    memset(s->players, 0, sizeof s->players);
    for (int i = 0; i < count; i++) {
        int player = Bytes_U8(r);
        char name[NETWORK_NAME];
        if (!Net_ReadText(r, name, sizeof name) || player >= NETWORK_MAX_PLAYERS) break;
        set_player(s, player, name);
    }
    char level[256];
    bool ok = Values_Read(&s->named, r);
    s->level_number = Bytes_U16(r);
    Bytes_String(r, level, sizeof level);
    if (!ok || !Bytes_Done(r)) { Session_Leave(s, NULL); Net_Emit(s, NET_EVENT_DISCONNECTED, 0, ENTITY_NULL, "The host's welcome made no sense", NULL); return; }
    Log_Info("Network: joined as player %d", me);
    if (strcmp(level, s->level) == 0) { snprintf(s->wanted_level, sizeof s->wanted_level, "%s", level); client_ready(s); }
    else go_to_level(s, level);
}

static void client_value(NetSession *s, ByteReader *r) {
    uint32_t id = Bytes_U32(r);
    char key[NET_KEY_MAX];
    if (!Net_ReadText(r, key, sizeof key)) return;
    int size = r->len - r->pos;
    NetObject *o = id ? Objects_Find(s, id) : NULL;
    if ((id && !o) || size > NET_VALUE_MAX) return;
    NetValues *values = o ? &o->named : &s->named;
    Entity e = o ? o->entity : ENTITY_NULL;
    NetValue *v = Values_Find(values, key);
    uint8_t *old = NULL;
    int old_size = v ? v->size : 0;
    if (old_size && (old = malloc((size_t)old_size)) != NULL) memcpy(old, v->data, (size_t)old_size);
    if (Values_Set(values, key, r->buf + r->pos, size) && s->on.changed && (!id || World_IsAlive(s->world, e)))
        s->on.changed(e, key, r->buf + r->pos, size, old, old ? old_size : 0, s->on.user);
    free(old);
}

static void client_message(NetSession *s, ByteReader *r) {
    uint8_t type = Bytes_U8(r);
    if (type == MSG_WELCOME) { client_welcome(s, r); return; }
    if (!s->welcomed) return;
    switch (type) {
    case MSG_PLAYER_JOINED: {
        int player = Bytes_U8(r);
        char name[NETWORK_NAME];
        if (!Net_ReadText(r, name, sizeof name) || player >= NETWORK_MAX_PLAYERS || player == s->me) return;
        set_player(s, player, name);
        Net_Emit(s, NET_EVENT_JOINED, player, ENTITY_NULL, name, NULL);
        break;
    }
    case MSG_PLAYER_LEFT: {
        int player = Bytes_U8(r);
        char why[TRANSPORT_REASON], name[NETWORK_NAME];
        if (!Net_ReadText(r, why, sizeof why) || player >= NETWORK_MAX_PLAYERS || !s->players[player].used || player == s->me) return;
        snprintf(name, sizeof name, "%s", s->players[player].name);
        s->players[player].used = false;
        Net_Emit(s, NET_EVENT_LEFT, player, ENTITY_NULL, name, why);
        break;
    }
    case MSG_LEVEL: {
        uint16_t number = Bytes_U16(r);
        char name[256];
        Bytes_String(r, name, sizeof name);
        if (!Bytes_Done(r)) return;
        s->level_number = number;
        go_to_level(s, name);
        break;
    }
    case MSG_OBJECTS: if (!s->waiting_for_level) Objects_Read(s, r); break;
    case MSG_OBJECTS_END:
        if (Bytes_U16(r) != s->level_number || s->waiting_for_level) return;
        Objects_DropUnshared(s);
        s->peers[0].ready = true;
        if (!s->announced) { s->announced = true; Net_Emit(s, NET_EVENT_CONNECTED, s->me, ENTITY_NULL, NULL, NULL); }
        break;
    case MSG_DESPAWN:  { uint32_t id = Bytes_U32(r); if (r->ok) Objects_Despawn(s, id); break; }
    case MSG_VALUE:    client_value(s, r); break;
    case MSG_MESSAGE:  read_message(s, 0, r); break;
    case MSG_CALL:     read_call(s, 0, r); break;
    case MSG_TELEPORT: Objects_ReadTeleport(s, r); break;
    case MSG_DATA:     Data_Read(s, -1, r); break;
    default: break;
    }
}

// ---------- A frame ----------

static void handle(NetSession *s, uint8_t type, int from, const uint8_t *data, int size) {
    ByteReader r = Bytes_Reader(data, size);
    if (type == IN_FOUND) {
        NetFound f = { 0 };
        char address[48];
        Bytes_String(&r, address, sizeof address);
        f.port = Bytes_U16(&r);
        uint32_t host = Bytes_U32(&r);
        f.players = Bytes_U8(&r);
        f.max_players = Bytes_U8(&r);
        f.password = Bytes_U8(&r) != 0;
        if (!Net_ReadText(&r, f.title, sizeof f.title)) return;
        for (int i = 0; i < s->found_count; i++) if (s->found[i] == host) return;      // it answers from each of its addresses
        if (s->found_count < NET_FOUND_MAX) s->found[s->found_count++] = host;
        snprintf(f.address, sizeof f.address, "%s", address);
        if (s->on.found) s->on.found(&f, s->on.user);
        return;
    }
    if (s->mode == SESSION_HOST) {
        if (type == IN_CONNECTED) host_connected(s, from, &r);
        else if (type == IN_DISCONNECTED) host_disconnected(s, from, (const char *)data);
        else if (!s->players[from + 1].used) return;
        else if (type == IN_MESSAGE) host_message(s, from, &r);
        else Objects_ReadSnapshot(s, from, &r);
        return;
    }
    if (type == IN_DISCONNECTED) {
        char why[TRANSPORT_REASON];
        snprintf(why, sizeof why, "%s", (const char *)data);
        clean_text(why);
        Log_Info("Network: %s", why);
        Session_Leave(s, NULL);
        Net_Emit(s, NET_EVENT_DISCONNECTED, 0, ENTITY_NULL, why, NULL);
    } else if (type == IN_MESSAGE) client_message(s, &r);
    else if (type == IN_FAST && s->welcomed) Objects_ReadSnapshot(s, 0, &r);
}

void Session_Update(NetSession *s, double now) {
    s->now = now;
    if (!s->transport && !s->searcher) return;
    TransportCallbacks cb = { .connected = on_connected, .disconnected = on_disconnected, .message = on_message, .found = on_found, .user = s };
    Transport_Poll(s->transport, now, &cb);
    Transport_Poll(s->searcher, now, &cb);

    // Take the inbox: handling a message may start another connection, which empties it
    uint8_t *inbox = s->inbox;
    int size = s->inbox_size, room = s->inbox_room;
    s->inbox = NULL;
    s->inbox_size = s->inbox_room = 0;
    uint32_t generation = s->generation;
    for (int at = 0; at < size;) {
        int n;
        memcpy(&n, inbox + at + 2, 4);
        if (inbox[at] == IN_FOUND || s->generation == generation) handle(s, inbox[at], inbox[at + 1], inbox + at + 6, n);
        at += 6 + n;
    }
    if (s->inbox) free(inbox);
    else { s->inbox = inbox; s->inbox_room = room; s->inbox_size = 0; }

    Objects_Smooth(s);
}

void Session_Send(NetSession *s, double now) {
    s->now = now;
    if (s->mode != SESSION_CLIENT) Objects_RegisterNew(s, false);
    if (!s->transport) { Transport_Flush(s->searcher, now); return; }
    if (s->mode == SESSION_HOST) Objects_Announce(s);
    if (Session_IsOnline(s) && now >= s->next_tick) {
        double tick = 1.0 / s->tick_rate;
        s->next_tick = s->next_tick + tick > now ? s->next_tick + tick : now + tick;     // steady, but never a burst
        Objects_Tick(s);
        Data_Tick(s);
    }
    Transport_Flush(s->transport, now);
    Transport_Flush(s->searcher, now);
    if (now - s->rate_second >= 1) {
        uint64_t bytes = 0;
        for (int i = 0; i < TRANSPORT_MAX_PEERS; i++) {
            TransportStats t = Transport_PeerStats(s->transport, i);
            bytes += t.bytes_sent + t.bytes_received;
        }
        s->bytes_per_second = bytes >= s->rate_bytes ? (int)((double)(bytes - s->rate_bytes) / (now - s->rate_second)) : 0;
        s->rate_bytes = bytes;
        s->rate_second = now;
    }
}

// ---------- Sending messages ----------

static bool send_or_local(NetSession *s, int player, const ByteWriter *w, bool *local, bool ready_only) {
    *local = false;
    if (s->mode == SESSION_CLIENT) {
        if (player == 0) return send_to(s, 0, w);
        Log_Error("Network: only the host can send to other players; ask it to pass the message on");
        return false;
    }
    if (player == 0 || player == NETWORK_ALL) *local = true;
    if (player == NETWORK_ALL) { if (s->mode == SESSION_HOST) send_all(s, w, -1, ready_only); return true; }
    if (player == 0) return true;
    if (s->mode != SESSION_HOST || player < 1 || player >= NETWORK_MAX_PLAYERS || !s->players[player].used) return false;
    return (!ready_only || s->peers[player - 1].ready) && send_to(s, player - 1, w);
}

bool Session_SendMessage(NetSession *s, int player, uint8_t channel, const char *name, const void *data, int size) {
    if (!name[0] || strlen(name) >= NET_KEY_MAX) { Log_Error("Network: a message's name is 1 to %d characters", NET_KEY_MAX - 1); return false; }
    if (size < 0 || size > NETWORK_MAX_DATA) { Log_Error("Network: the message \"%s\" is too long", name); return false; }
    if (s->mode == SESSION_HOST) Objects_Announce(s);               // what it is about has to be there first
    ByteWriter w = begin(s, MSG_MESSAGE);
    Bytes_PutU8(&w, channel);
    Bytes_PutString(&w, name);
    Bytes_PutBytes(&w, data, size);
    bool local, ok = send_or_local(s, player, &w, &local, false);
    if (local && s->on.message) s->on.message(0, channel, name, data, size, s->on.user);
    return ok;
}

bool Session_Call(NetSession *s, int player, Entity entity, const char *method, const void *data, int size) {
    if (!method[0] || strlen(method) >= NET_KEY_MAX || size < 0 || size > NETWORK_MAX_DATA) { Log_Error("Network: the call \"%s\" is too long", method); return false; }
    uint32_t id = Session_IdOf(s, entity);
    if (!id) { Log_Error("Network: a call needs a shared entity (one with a NetworkEntity component)"); return false; }
    if (s->mode == SESSION_HOST) Objects_Announce(s);
    ByteWriter w = begin(s, MSG_CALL);
    Bytes_PutU32(&w, id);
    Bytes_PutString(&w, method);
    Bytes_PutBytes(&w, data, size);
    bool local, ok = send_or_local(s, player, &w, &local, true);
    if (local && s->on.call) s->on.call(0, entity, method, data, size, s->on.user);
    return ok;
}

// ---------- Named values ----------

NetValue *Values_Find(const NetValues *v, const char *key) {
    for (int i = 0; i < v->count; i++) if (strcmp(v->items[i].key, key) == 0) return &v->items[i];
    return NULL;
}

bool Values_Set(NetValues *v, const char *key, const void *data, int size) {
    NetValue *at = Values_Find(v, key);
    if (size == 0) {
        if (!at) return false;
        free(at->data);
        *at = v->items[--v->count];
        return true;
    }
    if (at && at->size == size && memcmp(at->data, data, (size_t)size) == 0) return false;
    uint8_t *copy = malloc((size_t)size);
    if (!copy) return false;
    memcpy(copy, data, (size_t)size);
    if (!at) {
        NetValue *bigger = realloc(v->items, (size_t)(v->count + 1) * sizeof *bigger);
        if (!bigger) { free(copy); return false; }
        v->items = bigger;
        at = &v->items[v->count++];
        snprintf(at->key, sizeof at->key, "%s", key);
        at->data = NULL;
    }
    free(at->data);
    at->data = copy;
    at->size = size;
    return true;
}

void Values_Clear(NetValues *v) {
    for (int i = 0; i < v->count; i++) free(v->items[i].data);
    free(v->items);
    *v = (NetValues){ 0 };
}

void Values_Write(const NetValues *v, ByteWriter *w) {
    Bytes_PutU16(w, (uint16_t)v->count);
    for (int i = 0; i < v->count; i++) {
        Bytes_PutString(w, v->items[i].key);
        Bytes_PutU16(w, (uint16_t)v->items[i].size);
        Bytes_PutBytes(w, v->items[i].data, v->items[i].size);
    }
}

bool Values_Read(NetValues *v, ByteReader *r) {
    int count = Bytes_U16(r);
    for (int i = 0; i < count && r->ok; i++) {
        char key[NET_KEY_MAX];
        bool ok = Net_ReadText(r, key, sizeof key);
        int size = Bytes_U16(r);
        if (!ok || !r->ok || size > NET_VALUE_MAX || size > r->len - r->pos) return false;
        Values_Set(v, key, r->buf + r->pos, size);
        r->pos += size;
    }
    return r->ok;
}

bool Session_SetValue(NetSession *s, Entity entity, const char *key, const void *data, int size) {
    if (s->mode == SESSION_CLIENT) { Log_Error("Network.Set: only the host sets shared values; send it a message"); return false; }
    if (!key[0] || strlen(key) >= NET_KEY_MAX) { Log_Error("Network.Set: a name is 1 to %d characters", NET_KEY_MAX - 1); return false; }
    if (size < 0 || size > NET_VALUE_MAX) { Log_Error("Network.Set: the value of \"%s\" is too big (%d bytes at most)", key, NET_VALUE_MAX); return false; }
    NetObject *o = entity ? Objects_Of(s, entity) : NULL;
    if (entity && !o) { Log_Error("Network.Set: the entity is not shared (it needs a NetworkEntity component)"); return false; }
    NetValues *values = o ? &o->named : &s->named;
    if (size && values->count >= NET_MAX_VALUES && !Values_Find(values, key)) { Log_Error("Network.Set: more than %d values in one place", NET_MAX_VALUES); return false; }
    NetValue *v = Values_Find(values, key);
    uint8_t *old = NULL;
    int old_size = v ? v->size : 0;
    if (old_size && (old = malloc((size_t)old_size)) != NULL) memcpy(old, v->data, (size_t)old_size);
    bool changed = Values_Set(values, key, data, size);
    if (changed && s->mode == SESSION_HOST && !(o && o->announce)) {      // a new entity takes its values along
        ByteWriter w = begin(s, MSG_VALUE);
        Bytes_PutU32(&w, o ? o->id : 0);
        Bytes_PutString(&w, key);
        Bytes_PutBytes(&w, data, size);
        send_all(s, &w, -1, o != NULL);
    }
    if (changed && s->on.changed) s->on.changed(entity, key, data, size, old, old ? old_size : 0, s->on.user);
    free(old);
    return true;
}

const void *Session_GetValue(NetSession *s, Entity entity, const char *key, int *size) {
    NetObject *o = entity ? Objects_Of(s, entity) : NULL;
    NetValue *v = entity && !o ? NULL : Values_Find(o ? &o->named : &s->named, key);
    *size = v ? v->size : 0;
    return v ? v->data : NULL;
}
