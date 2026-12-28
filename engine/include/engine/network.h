#ifndef ENGINE_NETWORK_H
#define ENGINE_NETWORK_H
#include <raylib.h>
#include <stdbool.h>
#include <stdint.h>
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/script_bind.h"

// Multiplayer. The whole story, with examples: docs/multiplayer.md.
//
// One player HOSTS: their machine runs the game that counts. The others JOIN it and see what
// it shows them. The host is player 0, the others are 1 and up.
//
// WITHOUT A NETWORK this machine is player 0 and the host of a game with one player:
// Network.IsHost() is true, everything is Network.IsMine, messages to the host come straight
// back. So one set of scripts runs a single-player game, the host and those who join.
//
// WHAT IS SHARED: entities with a NetworkEntity component. The ones in a scene are matched up
// by themselves; prefabs the host places (Network.Spawn, or any other way) appear on every
// machine, and what the host destroys goes everywhere. For each of them the engine sends:
//   - where it is (and smooths the movement between updates)
//   - the fields of the components it lists
//   - named values set from scripts (Network.Set)
// Players who join later get everything as it is by then, on the level the host is on; when
// the host changes level (Level.load), everybody follows.
//
// WHO DECIDES: the host, about everything, but with owner_moves an entity's OWNER decides
// where it is: a player's own character moves without delay on their screen. The host can
// check how fast (max_speed) and put it elsewhere (Network.Teleport).
//
// Everything else goes by messages (Network.SendHost, SendAll, CallHost ...). The host should
// treat what it is sent as a request: check it, then do it.
//
// Traffic is not encrypted. Over the internet the host's UDP port must be reachable (port
// forwarding on their router); there is no relay or account service.

#define NETWORK_PORT         7777        // the usual one
#define NETWORK_MAX_PLAYERS  65          // the host and 64 more
#define NETWORK_NAME         32          // bytes of a player's name with its end

// "NetworkEntity": everything above, for one entity
typedef struct {
    bool     owner_moves;            // its owner decides where it is, else the host
    bool     sync_transform;         // position and rotation
    bool     sync_scale;
    bool     smooth;                 // glide between updates instead of jumping
    char     components[128];        // "Health, Light": components whose fields the host decides
    char     owner_components[128];  // the same for ones its owner decides ("Animator")
    float    rate;                   // updates a second at most; 0 = every network tick
    float    far_distance;           // further than this from a player's own entity: once a second; 0 = never
    float    max_speed;              // owner_moves: the host refuses faster movement (m/s); 0 = unchecked
    bool     keep_without_owner;     // its owner left: the host takes it over (else it goes)
    // State (not saved)
    uint32_t id;                     // the same on every machine; 0 = not shared (yet)
    int32_t  owner;                  // a player
    bool     remote;                 // moved from another machine: physics and controllers here leave it alone
} CNetworkEntity;

extern EB_DATA const TypeInfo CNetworkEntityType;

// True for an entity that another machine moves (for systems that move entities)
bool Network_IsRemote(const World *world, Entity entity);

// ---------- Playing together ----------

EB_SCRIPT bool  Network_Host(int port, int max_players);       // opens this game to others (port 0: any free one); it goes on as it was. max_players counts the host. False if the port cannot be used
EB_SCRIPT bool  Network_Join(const char *address, int port);   // returns at once; the event "network.connected" or "network.disconnected" (with the reason) follows
EB_SCRIPT void  Network_Leave(void);                           // or stop hosting; back to playing alone
EB_SCRIPT bool  Network_IsHost(void);                          // this machine decides: hosting, or playing alone
EB_SCRIPT bool  Network_IsOnline(void);                        // hosting, or joined to a host
EB_SCRIPT const char *Network_Status(void);                    // "offline", "hosting", "connecting" or "connected"
EB_SCRIPT bool  Network_IsDedicated(void);                     // this program runs with no window (a server): there is no local player, so do not place a character for player 0
EB_SCRIPT int   Network_Port(void);                            // the port this machine hosts on; 0 if it does not

// Before hosting or joining
EB_SCRIPT void  Network_SetPlayerName(const char *name);       // what the others see; up to 31 bytes
EB_SCRIPT void  Network_SetPassword(const char *password);     // a host's joiners must have set the same one; "" = none
EB_SCRIPT void  Network_SetGameTitle(const char *title);       // what a search shows for this host; "" = hide from searches

EB_SCRIPT int   Network_LocalPlayer(void);                     // which player this machine is; the host is 0
EB_SCRIPT int   Network_PlayerCount(void);                     // with the host; 1 when playing alone
EB_SCRIPT bool  Network_HasPlayer(int player);
EB_SCRIPT const char *Network_PlayerName(int player);          // "" if there is no such player
EB_SCRIPT float Network_Ping(int player);                      // milliseconds there and back; the host knows everyone's, others only the host's
EB_SCRIPT void  Network_Kick(int player, const char *reason);  // host

EB_SCRIPT void  Network_Search(int port);                      // looks for hosts on the local network; the event "network.found" follows for each

// ---------- Shared entities ----------

EB_SCRIPT int    Network_EntityId(Entity entity);              // its number, the same on every machine, to put in a message; 0 if it is not shared
EB_SCRIPT Entity Network_EntityFromId(int id);                 // nothing if there is no such entity (any more)
EB_SCRIPT int    Network_Owner(Entity entity);                 // the player it belongs to; 0 (the host) unless given away
EB_SCRIPT bool   Network_IsMine(Entity entity);                // it belongs to the player at this machine
EB_SCRIPT void   Network_SetOwner(Entity entity, int player);  // host
EB_SCRIPT void   Network_Teleport(Entity entity, Vector3 position);   // puts it there with no gliding; the host for any entity, an owner for theirs

// ---------- Tuning and testing ----------

EB_SCRIPT double Network_Time(void);                           // seconds, the same moment on every machine (to within a few hundredths)
EB_SCRIPT void   Network_SetTickRate(int per_second);          // host: updates sent a second; 30 to begin with, 5 to 120
EB_SCRIPT void   Network_Simulate(float latency_ms, float jitter_ms, float loss_percent);   // a bad connection on purpose, each way; 0, 0, 0 ends it
EB_SCRIPT int    Network_BytesPerSecond(void);                 // sent and received lately

// ---------- For games in C ----------
// What scripts do with Network.Send*, .Set and the network.* events, as functions. Data is any
// bytes, up to NETWORK_MAX_DATA. Scripts on the other side do not see these messages.

#define NETWORK_MAX_DATA (64 * 1024)

typedef void (*NetworkMessageFn)(int sender, const char *name, const void *data, int size, void *user);
void   Network_OnMessage(NetworkMessageFn fn, void *user);     // every message a C game sent this machine; forgotten when the game stops
// player: who gets it; NETWORK_ALL = everybody, this machine too (host only)
#define NETWORK_ALL (-1)
bool   Network_SendData(int player, const char *name, const void *data, int size);
// Places a prefab (path or "guid:...", relative to the project) for everyone. Host only: ENTITY_NULL elsewhere.
Entity Network_SpawnPrefab(const char *prefab, Vector3 position, Quaternion rotation, int owner);

// ---------- Shared data blocks ----------
// Named blobs of bytes that the host owns and every player holds a copy of: a simulation's state, a map, anything too big for
// Network.Set (4 KB) or that is not entities. Up to 32 blocks of 512 MB. The host sets or patches one; the engine cuts it into 4 KB chunks with a checksum each
// and sends each player only the chunks that differ from what they hold, a little every network tick (1 MB/s to each player by default,
// Network_SetDataRate), so a player who joins late is brought up to date without a stall and a changed block costs what changed.
// Players read it with Network_GetData once Network_DataReady (everything the host had when they joined is here) or the
// event "network.data" (a block's name) says it is complete. Offline everything works on this machine alone.
bool             Network_SetData(const char *name, const void *data, int size);          // host: makes or replaces a block
bool             Network_PatchData(const char *name, int offset, const void *data, int size);   // host: changes bytes inside it (only the chunks touched are sent)
EB_SCRIPT bool   Network_RemoveData(const char *name);                                   // host
const void      *Network_GetData(const char *name, int *size);                           // NULL if there is none; valid until the block next changes
bool             Network_DataComplete(const char *name);                                 // a client's copy has all of the host's latest version
EB_SCRIPT int    Network_DataVersion(const char *name);                                  // goes up with every change; 0 if there is no such block
EB_SCRIPT bool   Network_DataReady(void);                                                // everything the host shared is here (always true on the host)
EB_SCRIPT void   Network_VerifyData(void);                                               // client: tell the host what is held; it sends whatever differs
EB_SCRIPT void   Network_SetDataRate(int bytes_per_second);                              // host: what each player is sent a second
// A checksum of a block's whole content, to compare machines (0 if there is none)
uint64_t         Network_DataChecksum(const char *name);

#endif
