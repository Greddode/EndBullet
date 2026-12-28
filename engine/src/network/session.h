#ifndef ENGINE_NETWORK_SESSION_H
#define ENGINE_NETWORK_SESSION_H
#include "engine/network.h"
#include "engine/transport.h"
#include "engine/bytes.h"
#include "engine/scene.h"

// A multiplayer session over one world: what network.h's functions work on. There can be
// several in one program, which is how the tests play host and clients at once.
//   session.c    connections, players, levels, messages
//   replicate.c  the shared entities: who has which, what changed, smoothing
//   network.c    the running game's session, network.h's functions, and the Lua side

#define NET_FOUND_MAX 128          // hosts that one search tells apart
#define NO_NAME "Player"          // a player who gave none; the host adds a number

typedef struct NetSession NetSession;

typedef enum {
    NET_EVENT_CONNECTED,          // client: joined, everything is here
    NET_EVENT_DISCONNECTED,       // client: refused, lost, kicked or left (text: why)
    NET_EVENT_JOINED,             // player, text: name
    NET_EVENT_LEFT,               // player, text: name, text2: why
    NET_EVENT_LEVEL,              // client: the host is on level 'text', which is no scene file: load it yourself
    NET_EVENT_SPAWNED,            // entity, player: owner. Client: the host's prefab appeared here
    NET_EVENT_OWNER,              // entity, player: its new owner
    NET_EVENT_DATA,               // client: a data block (text: its name) is complete and as the host has it
} NetEventType;
typedef struct { NetEventType type; int player; Entity entity; const char *text, *text2; } NetEvent;

typedef struct { char address[48]; int port, players, max_players; bool password; char title[64]; } NetFound;

// All may be NULL. They are called from Session_Update (and for what a machine sends itself,
// from the sending function) and may use every function here but Session_Destroy.
typedef struct {
    void (*event)(const NetEvent *e, void *user);
    void (*message)(int sender, uint8_t channel, const char *name, const void *data, int size, void *user);
    void (*call)(int sender, Entity entity, const char *method, const void *data, int size, void *user);
    void (*changed)(Entity entity, const char *key, const void *data, int size, const void *old, int old_size, void *user);
    void (*found)(const NetFound *found, void *user);
    // Client: go to this level; Session_LevelLoaded follows when it is there. False: it cannot.
    bool (*load_level)(const char *name, void *user);
    void *user;
} SessionCallbacks;

NetSession *Session_Create(World *world, const char *root);     // root: the project folder prefabs are in
void        Session_Destroy(NetSession *s);
void        Session_SetCallbacks(NetSession *s, const SessionCallbacks *table);
void        Session_SetGame(NetSession *s, const char *name, const char *version);    // both must match to play together

bool        Session_Host(NetSession *s, int port, int max_players);
bool        Session_Join(NetSession *s, const char *address, int port);
void        Session_Leave(NetSession *s, const char *reason);
const char *Session_Status(const NetSession *s);
bool        Session_IsHost(const NetSession *s);                // decides (offline too)
bool        Session_IsOnline(const NetSession *s);

// Once a frame each; now: seconds, only ever forward. Update before the game's update (it
// applies what came), Send after it (it sends what changed).
void        Session_Update(NetSession *s, double now);
void        Session_Send(NetSession *s, double now);
// Changing level: Unloaded when the old one is gone (what is still there was kept), Loaded when the
// scene of the new one is in the world, called name ("" for the scene a game starts with).
void        Session_LevelUnloaded(NetSession *s);
void        Session_LevelLoaded(NetSession *s, const char *name);

// player: a player, or NETWORK_ALL. channel: whose message it is (scripts, C)
enum { NET_CHANNEL_SCRIPT, NET_CHANNEL_C };
bool        Session_SendMessage(NetSession *s, int player, uint8_t channel, const char *name, const void *data, int size);
bool        Session_Call(NetSession *s, int player, Entity entity, const char *method, const void *data, int size);

Entity      Session_Spawn(NetSession *s, const char *prefab, Entity parent, Vector3 position, Quaternion rotation, int owner);
uint32_t    Session_IdOf(NetSession *s, Entity entity);          // on the host this shares it if it was not yet
Entity      Session_Find(const NetSession *s, uint32_t id);
int         Session_OwnerOf(NetSession *s, Entity entity);
bool        Session_SetOwner(NetSession *s, Entity entity, int player);
bool        Session_Teleport(NetSession *s, Entity entity, Vector3 position, const Quaternion *rotation);

// Named values, on an entity or (ENTITY_NULL) on the game. size 0 removes one.
#define NET_KEY_MAX   64
#define NET_VALUE_MAX 4096
bool        Session_SetValue(NetSession *s, Entity entity, const char *key, const void *data, int size);
const void *Session_GetValue(NetSession *s, Entity entity, const char *key, int *size);    // NULL if there is none

// ---------- Between session.c and replicate.c ----------

#define NET_TICK_RATE      30
#define NET_MAX_FIELDS     64           // of one entity: bits of a mask
#define NET_SNAPSHOTS      256          // remembered for each peer until acknowledged
#define NET_SAMPLES        24

enum { FIELD_NET_OWNER, FIELD_NET_PARENT, FIELD_NET_TRANSFORM, FIELD_NET_SCALE, FIELD_NET_FIRST };   // then the components'

typedef struct {
    ComponentId component;
    uint32_t    offset, size, count;    // in the component, as in FieldInfo
    uint32_t    at;                     // in NetObject.values
    FieldKind   kind;
    int         enum_count;
    bool        by_owner;
} NetField;
typedef struct { char key[NET_KEY_MAX]; uint8_t *data; int size; } NetValue;
typedef struct { NetValue *items; int count; } NetValues;
typedef struct { double time; Vector3 position; Quaternion rotation; } NetSample;

typedef enum { OBJECT_FREE, OBJECT_SCENE, OBJECT_PREFAB, OBJECT_CHILD } NetObjectKind;

typedef struct {
    NetObjectKind kind;
    uint32_t id;
    Entity   entity;                    // may be dead: a client's script destroyed it, or the host's just did
    char     prefab[128];
    uint32_t root;                      // OBJECT_CHILD: which prefab's, and the how-manieth shared entity in it
    int      index;
    bool     announce;                  // host: made, but not told to the clients yet
    // Settings, the host's on every machine
    bool     owner_moves, sync_transform, sync_scale, smooth, keep;
    char     components[128], owner_components[128];
    float    rate, far_distance, max_speed;
    // The newest value of every field, whoever decides it
    int      owner;
    uint32_t parent;
    Vector3  position, scale;
    Quaternion rotation;
    uint16_t  epoch;                     // goes up with each teleport
    double   sampled;                   // when position and rotation were like that, on our clock
    NetField *fields;                   // the components' (from FIELD_NET_FIRST on)
    int      field_count;
    uint8_t *values;                    // their bytes, one after another (entities as ids)
    uint32_t layout;
    bool     mismatch;                  // the components are not the same here as on the host
    uint32_t *field_seen;               // receiving: the snapshot each field last came in
    bool     unresolved;                // a parent or entity field names an entity that is not here yet
    // Smoothing
    NetSample samples[NET_SAMPLES];
    int      sample_count;
    bool     settled;                   // it stands where the last sample says
    float    allowance;                 // max_speed: metres it may still move
    double   allowance_time, refused;
    NetValues named;
} NetObject;

// What one peer still has to be told about one object
typedef struct { uint64_t dirty; double sent; } NetPeerObject;
typedef struct { uint32_t object; uint64_t mask; } NetSent;
typedef struct { uint32_t sequence; double time; NetSent *items; int count, room; } NetSnapshot;

typedef struct {
    bool     ready;                     // it has the level and gets updates
    NetPeerObject *objects;             // one per s->objects
    int      object_room;
    uint32_t sequence;                  // of the last snapshot sent to it
    NetSnapshot *sent;                  // NET_SNAPSHOTS
    double   last_send;
    // What came from it
    uint32_t newest;                    // snapshot; 0 = none yet
    uint64_t received;                  // the 64 before it
    bool     owes_ack;
    double   offset, jitter;            // our clock - its clock (with the journey), and how much that varies
    int      offset_count;
    int      messages;                  // in this second
    double   second;
} NetPeer;

// ---------- Shared data blocks (netdata.c) ----------
#define NET_DATA_CHUNK   4096           // the unit that is checksummed and sent
#define NET_DATA_BLOCKS  32
#define NET_DATA_MAX     (512u * 1024 * 1024)    // one block
typedef struct {
    bool      used;
    char      name[NET_KEY_MAX];
    uint32_t  id;                       // unique per block made (a removed name made again is a new one)
    uint8_t  *bytes;
    uint32_t  size, version, chunks;
    uint64_t *sums;                     // per chunk, never 0
    uint64_t  total;
    bool      complete;                 // client: all of this version has come
} NetBlock;
typedef struct { uint32_t block_id, version, cursor; uint64_t *sums; uint32_t chunks; bool begun, ended; } NetDataPeerBlock;
typedef struct { NetDataPeerBlock b[NET_DATA_BLOCKS]; bool synced; } NetDataPeer;
typedef struct {
    NetBlock    blocks[NET_DATA_BLOCKS];
    uint32_t    next_id;
    int         bytes_per_second;       // what the host spends on each client
    double      budget, budget_time;
    NetDataPeer *peers;                 // host: TRANSPORT_MAX_PEERS of them, made when needed
    bool        ready;                  // client: everything the host has is here
} NetData;

typedef enum { SESSION_OFFLINE, SESSION_HOST, SESSION_JOINING, SESSION_CLIENT } SessionMode;

struct NetSession {
    World      *world;
    ComponentId network, transform, character, body2d;
    char        root[512];
    SessionCallbacks on;
    SessionMode mode;
    Transport  *transport, *searcher;
    uint32_t    found[NET_FOUND_MAX];             // the hosts this search has found, by their host_number
    int         found_count;
    uint32_t    game, host_number;
    double      now, next_tick, smoothed;
    int         tick_rate, max_players, me;
    uint32_t    generation;             // goes up when the connection is another one
    char        name[NETWORK_NAME], password[64], title[64];
    float       sim_latency, sim_jitter, sim_loss;
    struct { bool used; char name[NETWORK_NAME]; } players[NETWORK_MAX_PLAYERS];
    NetPeer     peers[TRANSPORT_MAX_PEERS];       // a client's only one, the host, is 0
    // Levels
    char        level[256], wanted_level[256];
    uint16_t    level_number;
    bool        waiting_for_level, welcomed, announced;    // announced: the scripts know that we are connected
    // Shared entities
    NetObject  *objects;
    int         object_count, object_room;        // slots used up to here (some may be free)
    uint32_t   *table;                            // id -> slot + 1, open addressing
    uint32_t    table_room, table_used;
    uint32_t    next_id;
    NetValues   named;                            // the game's own
    // What came in, handled after the transport is done with it
    uint8_t    *inbox;
    int         inbox_size, inbox_room;
    double      rate_second;
    uint64_t    rate_bytes;
    int         bytes_per_second;
    uint8_t    *scratch;                          // NET_SCRATCH bytes to build a message in
    uint32_t    warned;                           // the last warning about a component, not to repeat it
    NetData     data;
};
#define NET_SCRATCH TRANSPORT_MAX_MESSAGE
#define NET_MAX_VALUES 240              // in one place; all of them fit in a message

// Messages: the first byte. Fast ones: SNAPSHOT.
enum {
    MSG_WELCOME = 1, MSG_PLAYER_JOINED, MSG_PLAYER_LEFT, MSG_LEVEL, MSG_READY, MSG_OBJECTS, MSG_OBJECTS_END,
    MSG_DESPAWN, MSG_VALUE, MSG_MESSAGE, MSG_CALL, MSG_TELEPORT, MSG_SNAPSHOT, MSG_DATA,
};
enum { DATA_BEGIN = 1, DATA_CHUNK, DATA_END, DATA_REMOVE, DATA_SYNCED, DATA_REQUEST };

void       Net_Emit(NetSession *s, NetEventType type, int player, Entity entity, const char *text, const char *text2);
bool       Net_ReadText(ByteReader *r, char *out, int size);     // printable, no control characters

bool       Net_SafePath(const char *path);                       // a file inside the project
void       Objects_Clear(NetSession *s);                         // forget them all; the entities stay
void       Objects_RegisterNew(NetSession *s, bool level_start); // host: entities not shared yet
void       Objects_Announce(NetSession *s);                      // host: tells the clients about new ones
void       Objects_SendAll(NetSession *s, int peer);             // host: everything, to one who has the level now
void       Objects_Read(NetSession *s, ByteReader *r);           // client: MSG_OBJECTS
void       Objects_DropUnshared(NetSession *s);                  // client: the host has no such entity
void       Objects_Despawn(NetSession *s, uint32_t id);          // client
void       Objects_PlayerLeft(NetSession *s, int player);        // host
void       Objects_AfterLeaving(NetSession *s, bool was_client); // back to playing alone
void       Objects_Tick(NetSession *s);                          // finds what changed, sends snapshots
void       Objects_Smooth(NetSession *s);
void       Objects_ReadSnapshot(NetSession *s, int peer, ByteReader *r);
void       Objects_ReadTeleport(NetSession *s, ByteReader *r);
void       Objects_PeerReset(NetSession *s, int peer);
NetObject *Objects_Of(NetSession *s, Entity entity);             // host: shares it if need be; NULL if it cannot be
NetObject *Objects_Find(const NetSession *s, uint32_t id);
// Shared data blocks (netdata.c). The host owns them; a client gets them in pieces, a few KB a tick.
bool       Data_Set(NetSession *s, const char *name, const void *data, int size);        // host
bool       Data_Patch(NetSession *s, const char *name, int offset, const void *data, int size);   // host
bool       Data_Remove(NetSession *s, const char *name);                               // host
const void *Data_Get(NetSession *s, const char *name, int *size);                       // NULL if there is none; a client's may be half way (Data_Complete)
bool       Data_Complete(NetSession *s, const char *name);
uint32_t   Data_Version(NetSession *s, const char *name);
uint64_t   Data_Checksum(NetSession *s, const char *name);
bool       Data_Ready(NetSession *s);                                                   // host: always; client: everything the host had at the join is here
void       Data_SetRate(NetSession *s, int bytes_per_second);
void       Data_Verify(NetSession *s);                                                  // client: tell the host what we hold; it sends what differs
void       Data_Tick(NetSession *s);                                                    // host: sends the next pieces (once a network tick)
void       Data_Read(NetSession *s, int peer, ByteReader *r);                           // peer: -1 on a client (from the host)
void       Data_PeerReset(NetSession *s, int peer);
void       Data_ClientReset(NetSession *s);                                             // client: back to playing alone
void       Data_Free(NetSession *s);
bool       Values_Set(NetValues *v, const char *key, const void *data, int size);
NetValue  *Values_Find(const NetValues *v, const char *key);
void       Values_Clear(NetValues *v);
void       Values_Write(const NetValues *v, ByteWriter *w);
bool       Values_Read(NetValues *v, ByteReader *r);

#endif
