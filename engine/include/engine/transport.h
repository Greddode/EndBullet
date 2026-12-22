#ifndef ENGINE_TRANSPORT_H
#define ENGINE_TRANSPORT_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// Messages between machines over UDP: what multiplayer (network.h) is built on. A game rarely
// needs this header; it is here for tools and for C games with a protocol of their own.
//
// One machine hosts, the others join it (a client's only peer, the host, is peer 0). There
// are two ways to send:
//   Transport_Send      arrives, once, in the order sent, whatever the network loses. Up to
//                       TRANSPORT_MAX_MESSAGE bytes; long messages go in pieces.
//   Transport_SendFast  goes out in the next packet and is never repeated: it may be lost or
//                       come late. For what is replaced soon anyway, such as positions.
//
// JOINING. The host answers a stranger with a token made from the stranger's address and
// keeps nothing until the token comes back, so connections cannot be faked in someone else's
// name or used to fill the host's memory. Each connection then has a random 64-bit number
// that every packet carries. Both sides must have the same 'game' number. A password is
// checked without being sent, but NOTHING IS ENCRYPTED: do not send secrets.
//
// Everything runs on the calling thread, in Transport_Poll and Transport_Flush; only looking
// up a host's name uses a thread of its own. IPv4 only.

typedef struct Transport Transport;

#define TRANSPORT_MAX_PEERS    64
#define TRANSPORT_MAX_MESSAGE  (1024 * 1024)
#define TRANSPORT_MAX_FAST     1100              // bytes of one fast message
#define TRANSPORT_MAX_HELLO    512
#define TRANSPORT_MAX_INFO     256
#define TRANSPORT_REASON       128

typedef struct {
    uint32_t    game;            // machines with another number cannot join or be found
    int         max_peers;       // host: 1 .. TRANSPORT_MAX_PEERS
    const char *password;        // NULL or "" = none
    const void *hello;           // client: given to the host's 'accept' and 'connected'
    int         hello_size;      // up to TRANSPORT_MAX_HELLO
    double      timeout;         // seconds of silence until a peer counts as gone; 0 = 10
} TransportConfig;

// Any may be NULL. They are called from Transport_Poll. Sending and Transport_Kick are fine
// inside them, Transport_Stop is not.
typedef struct {
    // Host: may this stranger join? If not, write why (it is shown to them) and return false.
    bool (*accept)(const uint8_t *hello, int size, char *why, size_t why_size, void *user);
    void (*connected)(int peer, const uint8_t *hello, int size, void *user);     // a client has no hello here
    void (*disconnected)(int peer, const char *reason, void *user);   // also: joining failed
    void (*message)(int peer, const uint8_t *data, int size, bool fast, void *user);
    // Transport_Search found a host: its address, and what it gave Transport_SetInfo
    void (*found)(const char *address, uint16_t port, const uint8_t *info, int size, void *user);
    void *user;
} TransportCallbacks;

typedef enum { TRANSPORT_CONNECTING, TRANSPORT_CONNECTED, TRANSPORT_CLOSED } TransportState;

// port 0: any free one (Transport_Port tells). NULL (logged) if it cannot be opened.
Transport *Transport_Host(uint16_t port, const TransportConfig *config);
// address: a name or a.b.c.d. Returns at once; 'connected' or 'disconnected' follows.
Transport *Transport_Join(const char *address, uint16_t port, const TransportConfig *config);
void       Transport_Stop(Transport *t, const char *reason);     // tells the others; NULL is fine

// now: a clock in seconds that only goes forward, the same for every call. Poll once a frame
// before the game's update, Flush once after it.
void       Transport_Poll(Transport *t, double now, const TransportCallbacks *callbacks);
void       Transport_Flush(Transport *t, double now);

// False if there is no such peer, it is too long, or the peer has fallen so far behind that
// it is being dropped.
bool       Transport_Send(Transport *t, int peer, const void *data, int size);
bool       Transport_SendFast(Transport *t, int peer, const void *data, int size);
void       Transport_Kick(Transport *t, int peer, const char *reason);

bool           Transport_IsHost(const Transport *t);
TransportState Transport_GetState(const Transport *t);           // a host is always connected
bool           Transport_PeerConnected(const Transport *t, int peer);
uint16_t       Transport_Port(const Transport *t);               // this machine's own
const char    *Transport_PeerAddress(const Transport *t, int peer);     // "a.b.c.d:port"

typedef struct {
    float    ping;               // seconds there and back
    float    loss;               // 0..1 of the packets sent lately that never arrived
    uint64_t bytes_sent, bytes_received;
    int      queued;             // bytes of reliable messages not yet known to have arrived
} TransportStats;
TransportStats Transport_PeerStats(const Transport *t, int peer);

// ---------- Finding hosts on the local network ----------

// Host: what a search is answered with (a name, how many players ...). size 0: stay hidden.
void       Transport_SetInfo(Transport *t, const void *info, int size);
// Asks every machine on the local network at that port. Works on any transport, but usually on
// one made for it: Transport_Searcher has no peers. Answers come through 'found'.
Transport *Transport_Searcher(uint32_t game);
void       Transport_Search(Transport *t, uint16_t port);

// ---------- Testing ----------

// Makes this machine's connection bad on purpose, for what it sends and what it receives:
// seconds of delay each way, up to 'jitter' more at random, and loss 0..1.
void       Transport_Simulate(Transport *t, float latency, float jitter, float loss);

#endif
