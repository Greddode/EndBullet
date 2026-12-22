#ifdef _WIN32
  #define _CRT_RAND_S                 // rand_s, from stdlib.h
#endif
#include "engine/transport.h"
#include "engine/bytes.h"
#include "engine/log.h"
#include "engine/thread.h"
#include <math.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
  #include <winsock2.h>
  #include <ws2tcpip.h>
  typedef SOCKET sock_t;
  typedef int    bytes_t;             // what sendto takes a size as
  #define SOCK_BAD      INVALID_SOCKET
  #define sock_close(s) closesocket(s)
  static bool nothing_there(void) { return WSAGetLastError() == WSAEWOULDBLOCK; }
#else
  #include <arpa/inet.h>
  #include <errno.h>
  #include <fcntl.h>
  #include <netdb.h>
  #include <netinet/in.h>
  #include <sys/socket.h>
  #include <unistd.h>
  typedef int    sock_t;
  typedef size_t bytes_t;
  #define SOCK_BAD      (-1)
  #define sock_close(s) close(s)
  static bool nothing_there(void) { return errno == EWOULDBLOCK || errno == EAGAIN; }
#endif

// ---------- The packets ----------
//
// Every packet starts with MAGIC and its type. Until a connection is made:
//   REQUEST    client  game, protocol, salt; padded, so the host never answers with more than it got
//   CHALLENGE  host    salt, token
//   RESPONSE   client  game, protocol, salt, token, password proof, hello
//   ACCEPT     host    salt, session           (again for every RESPONSE, since it may be lost)
//   DENY       host    salt, reason
// then DATA packets, and BYE to end it. QUERY and INFO find hosts on the local network.
//
// DATA is: session, sequence number, the newest sequence number received, a bit field of the
// ones received before it, how long ago the newest came; then any number of frames. A PIECE
// frame is a part of a reliable message, numbered on its own: pieces are sent again until a
// packet that carried them is acknowledged. A FAST frame is a whole fast message.

#define MAGIC            0xEB
#define PROTOCOL         1
#define PACKET_MAX       1200          // fits every ordinary network path unsplit
#define RECEIVE_MAX      2048
#define REQUEST_SIZE     1000
#define QUERY_SIZE       (TRANSPORT_MAX_INFO + 40)

enum { P_REQUEST = 1, P_CHALLENGE, P_RESPONSE, P_ACCEPT, P_DENY, P_DATA, P_BYE, P_QUERY, P_INFO };
enum { F_PIECE = 1, F_PIECE_END, F_FAST };          // PIECE_END: the message's last piece

#define ACK_BYTES        32                         // 256 packets back
#define HEADER_MAX       (2 + 8 + 2 + 2 + 1 + 1 + ACK_BYTES)
#define PIECE_MAX        1100                       // bytes of a message in one frame
#define WINDOW           256                        // pieces on their way at once, at most
#define WINDOW_MIN       32                         // small enough for any network
#define SENT_RECORDS     1024                       // packets remembered until acknowledged
#define PACKET_PIECES    64                         // pieces in one packet, at most
#define FLUSH_PACKETS    64                         // packets to one peer in one Flush, at most
#define QUEUE_MAX        (16 * 1024 * 1024)         // reliable bytes waiting for one peer, at most
#define FAST_QUEUE       (128 * 1024)
#define HANDSHAKE_EVERY  0.25
#define JOIN_TIMEOUT     10.0
#define KEEP_ALIVE       0.1                        // silence longer than this is filled with an empty packet
#define TOKEN_SECONDS    16                         // how long a token holds (up to twice that)

typedef struct sockaddr_in Address;

typedef struct {
    uint8_t *data;
    uint16_t size;
    bool     last, arrived;
    double   sent;                                  // < 0: not yet
} Piece;

typedef struct {
    bool     used;
    uint16_t sequence;
    double   time;
    int      count;
    uint16_t pieces[PACKET_PIECES];
} SentPacket;

typedef struct {
    bool     used, closing;
    char     reason[TRANSPORT_REASON];
    Address  address;
    uint64_t salt, session;
    double   heard, spoke;                          // when it last sent us something, and we it

    // Sending
    uint16_t sequence;                              // of the next packet
    SentPacket *sent;                               // SENT_RECORDS of them
    Piece   *pieces;                                // a ring of 'piece_room' (a power of two)
    uint32_t piece_room;
    uint32_t first, next;                           // numbers of the oldest unacknowledged piece and the next new one
    int      in_flight;                             // bytes
    int      queued;
    float    window, slow_start;                    // how much may be on its way, counted in full pieces
    double   slowed;                                // when the window was last cut
    double   arrived_sent;                          // when the newest packet known to have arrived was sent
    uint8_t *fast;                                  // [size u16, bytes] one after another
    int      fast_size;

    // Receiving
    bool     received_any, owes_ack;
    uint16_t newest;
    double   newest_time;
    uint8_t  received[ACK_BYTES];                   // bit i: packet newest - 1 - i arrived
    uint32_t expected;                              // the piece that comes next
    struct { uint8_t *data; uint16_t size; bool last; } waiting[WINDOW];
    uint8_t *message;
    int      message_size, message_room;

    float    ping, ping_varies, loss;
    bool     ping_known;
    uint64_t bytes_sent, bytes_received;
} Peer;

typedef struct Delayed { struct Delayed *next; double due; bool incoming; Address address; int size; uint8_t data[RECEIVE_MAX]; } Delayed;

typedef struct Lookup { Thread thread; atomic_int done; bool ok; char name[256]; Address address; struct Lookup *next; } Lookup;

struct Transport {
    bool     is_host, closed;
    sock_t   socket;
    uint32_t game;
    uint64_t password;                              // hashed; 0 = none
    double   timeout, now;
    Peer    *peers;
    int      max_peers;
    uint64_t secret[2];                             // host: the key of its tokens
    uint8_t  info[TRANSPORT_MAX_INFO];
    int      info_size;
    uint32_t query;                                 // the number our last search carried
    // Client, until connected
    Lookup  *lookup;
    bool     joining, challenged;
    Address  host;
    uint64_t salt, token;
    double   join_started, join_sent;
    uint8_t  hello[TRANSPORT_MAX_HELLO];
    int      hello_size;
    // Simulated trouble
    float    latency, jitter, loss;
    Delayed *delayed;
    uint32_t dice;
};

// ---------- Small things ----------

static bool platform_start(void) {
#ifdef _WIN32
    static bool done;
    if (!done) {
        WSADATA d;
        if (WSAStartup(MAKEWORD(2, 2), &d) != 0) { Log_Error("Network: WSAStartup failed"); return false; }
        done = true;
    }
#endif
    return true;
}

static uint64_t random_number(void) {
    uint64_t v = 0;
#ifdef _WIN32
    unsigned a = 0, b = 0;
    if (rand_s(&a) == 0 && rand_s(&b) == 0) v = ((uint64_t)a << 32) | b;
#else
    FILE *f = fopen("/dev/urandom", "rb");
    if (f) { if (fread(&v, 1, sizeof v, f) != sizeof v) v = 0; fclose(f); }
#endif
    static uint64_t fallback;
    if (!v) v = (uint64_t)time(NULL) * 0x9E3779B97F4A7C15u ^ ++fallback * 0xBF58476D1CE4E5B9u ^ (uint64_t)clock();
    return v ? v : 1;
}

// SipHash-2-4: a keyed hash that cannot be guessed without the key
static uint64_t rotate(uint64_t x, int b) { return (x << b) | (x >> (64 - b)); }
static void sip_round(uint64_t v[4]) {
    v[0] += v[1]; v[1] = rotate(v[1], 13); v[1] ^= v[0]; v[0] = rotate(v[0], 32);
    v[2] += v[3]; v[3] = rotate(v[3], 16); v[3] ^= v[2];
    v[0] += v[3]; v[3] = rotate(v[3], 21); v[3] ^= v[0];
    v[2] += v[1]; v[1] = rotate(v[1], 17); v[1] ^= v[2]; v[2] = rotate(v[2], 32);
}
static uint64_t keyed_hash(uint64_t k0, uint64_t k1, const void *data, size_t size) {
    const uint8_t *p = data;
    uint64_t v[4] = { k0 ^ 0x736f6d6570736575u, k1 ^ 0x646f72616e646f6du, k0 ^ 0x6c7967656e657261u, k1 ^ 0x7465646279746573u };
    uint64_t tail = (uint64_t)size << 56;
    size_t whole = size & ~(size_t)7;
    for (size_t i = 0; i < whole; i += 8) {
        uint64_t m = 0;
        for (int b = 0; b < 8; b++) m |= (uint64_t)p[i + (size_t)b] << (8 * b);
        v[3] ^= m; sip_round(v); sip_round(v); v[0] ^= m;
    }
    for (size_t i = whole; i < size; i++) tail |= (uint64_t)p[i] << (8 * (i - whole));
    v[3] ^= tail; sip_round(v); sip_round(v); v[0] ^= tail;
    v[2] ^= 0xFF;
    for (int i = 0; i < 4; i++) sip_round(v);
    return v[0] ^ v[1] ^ v[2] ^ v[3];
}

static uint64_t password_key(const char *password) {
    return password && password[0] ? keyed_hash(0x456e6442756c6c65u, 0x7450617373776f72u, password, strlen(password)) | 1 : 0;
}

static void put_u64(ByteWriter *w, uint64_t v) { Bytes_PutU32(w, (uint32_t)v); Bytes_PutU32(w, (uint32_t)(v >> 32)); }
static uint64_t get_u64(ByteReader *r) { uint64_t lo = Bytes_U32(r); return lo | ((uint64_t)Bytes_U32(r) << 32); }

static bool same_address(const Address *a, const Address *b) {
    return a->sin_addr.s_addr == b->sin_addr.s_addr && a->sin_port == b->sin_port;
}

static uint64_t make_token(const Transport *t, const Address *a, uint64_t salt, uint32_t period) {
    uint8_t b[18];
    ByteWriter w = Bytes_Writer(b, sizeof b);
    Bytes_PutU32(&w, a->sin_addr.s_addr);
    Bytes_PutU16(&w, a->sin_port);
    put_u64(&w, salt);
    Bytes_PutU32(&w, period);
    return keyed_hash(t->secret[0], t->secret[1], b, (size_t)w.len);
}

static float dice(Transport *t) {                       // 0..1; only for simulated trouble
    t->dice ^= t->dice << 13; t->dice ^= t->dice >> 17; t->dice ^= t->dice << 5;
    return (float)(t->dice >> 8) / 16777216.0f;
}

// ---------- The socket ----------

static void socket_send(Transport *t, const Address *a, const uint8_t *data, int size) {
    // What the system refuses is lost, like anything else on a network
    (void)sendto(t->socket, (const char *)data, (bytes_t)size, 0, (const struct sockaddr *)a, sizeof *a);
}

static bool trouble(const Transport *t) { return t->latency > 0 || t->jitter > 0 || t->loss > 0; }

// Simulated trouble: loses the packet, or keeps it for later. False: the network is fine.
static bool delay_packet(Transport *t, const Address *a, const uint8_t *data, int size, bool incoming) {
    if (!trouble(t)) return false;
    if (dice(t) < t->loss) return true;
    Delayed *d = malloc(sizeof *d);
    if (!d) return true;
    d->due = t->now + t->latency + t->jitter * dice(t);
    d->incoming = incoming;
    d->address = *a;
    d->size = size;
    memcpy(d->data, data, (size_t)size);
    Delayed **at = &t->delayed;
    while (*at && (*at)->due <= d->due) at = &(*at)->next;
    d->next = *at;
    *at = d;
    return true;
}

static void send_packet(Transport *t, const Address *a, const uint8_t *data, int size) {
    if (!delay_packet(t, a, data, size, false)) socket_send(t, a, data, size);
}

static ByteWriter begin(uint8_t *buffer, int size, uint8_t type) {
    ByteWriter w = Bytes_Writer(buffer, size);
    Bytes_PutU8(&w, MAGIC);
    Bytes_PutU8(&w, type);
    return w;
}

static sock_t open_socket(uint16_t port, bool any_port_on_failure) {
    if (!platform_start()) return SOCK_BAD;
    sock_t s = socket(AF_INET, SOCK_DGRAM, 0);
    if (s == SOCK_BAD) { Log_Error("Network: could not make a socket"); return SOCK_BAD; }
    Address a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_ANY);
    a.sin_port = htons(port);
    if (bind(s, (struct sockaddr *)&a, sizeof a) != 0) {
        a.sin_port = 0;
        if (!any_port_on_failure || bind(s, (struct sockaddr *)&a, sizeof a) != 0) {
            Log_Error("Network: could not use UDP port %u (is something else using it?)", (unsigned)port);
            sock_close(s);
            return SOCK_BAD;
        }
    }
    int big = 1024 * 1024, on = 1;
    setsockopt(s, SOL_SOCKET, SO_RCVBUF, (const char *)&big, sizeof big);
    setsockopt(s, SOL_SOCKET, SO_SNDBUF, (const char *)&big, sizeof big);
    setsockopt(s, SOL_SOCKET, SO_BROADCAST, (const char *)&on, sizeof on);
#ifdef _WIN32
    u_long yes = 1;
    ioctlsocket(s, FIONBIO, &yes);
#else
    fcntl(s, F_SETFL, fcntl(s, F_GETFL, 0) | O_NONBLOCK);
#endif
    return s;
}

// ---------- Looking up a name ----------
// getaddrinfo can take many seconds, so it runs on a thread. One that is still running when its
// transport goes is put aside and joined later.

static Lookup *abandoned;

static void lookup_run(void *arg) {
    Lookup *l = arg;
    struct addrinfo hints, *res = NULL;
    memset(&hints, 0, sizeof hints);
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_DGRAM;
    if (getaddrinfo(l->name, NULL, &hints, &res) == 0 && res) {
        memcpy(&l->address, res->ai_addr, sizeof l->address);
        l->ok = true;
    }
    if (res) freeaddrinfo(res);
    atomic_store(&l->done, 1);
}

static void lookup_reap(void) {
    for (Lookup **at = &abandoned; *at;) {
        Lookup *l = *at;
        if (!atomic_load(&l->done)) { at = &l->next; continue; }
        *at = l->next;
        Thread_Join(&l->thread);
        free(l);
    }
}

// ---------- Peers ----------

static Piece *piece_at(Peer *p, uint32_t number) { return &p->pieces[number & (p->piece_room - 1)]; }

static void peer_free(Peer *p) {
    if (p->pieces) for (uint32_t i = p->first; i != p->next; i++) free(piece_at(p, i)->data);
    for (int i = 0; i < WINDOW; i++) free(p->waiting[i].data);
    free(p->pieces);
    free(p->sent);
    free(p->fast);
    free(p->message);
    memset(p, 0, sizeof *p);
}

static bool peer_open(Transport *t, Peer *p, const Address *a, uint64_t salt, uint64_t session) {
    memset(p, 0, sizeof *p);
    p->piece_room = 64;
    p->pieces = calloc(p->piece_room, sizeof *p->pieces);
    p->sent = calloc(SENT_RECORDS, sizeof *p->sent);
    p->fast = malloc(FAST_QUEUE);
    if (!p->pieces || !p->sent || !p->fast) { peer_free(p); Log_Error("Network: out of memory"); return false; }
    p->used = true;
    p->address = *a;
    p->salt = salt;
    p->session = session;
    p->heard = t->now;
    p->spoke = -1;
    p->window = WINDOW_MIN;
    p->slow_start = WINDOW;
    p->ping = 0.1f;                                 // a guess, until it is measured
    return true;
}

static Peer *peer_of(const Transport *t, int peer) {
    return t && peer >= 0 && peer < t->max_peers && t->peers[peer].used && !t->peers[peer].closing ? &t->peers[peer] : NULL;
}

static void close_peer(Peer *p, const char *reason) {      // removed at the end of the next Poll
    if (p->closing) return;
    p->closing = true;
    snprintf(p->reason, sizeof p->reason, "%s", reason ? reason : "");
}

static void send_bye(Transport *t, const Peer *p, const char *reason) {
    uint8_t b[TRANSPORT_REASON + 16];
    ByteWriter w = begin(b, sizeof b, P_BYE);
    put_u64(&w, p->session);
    char text[TRANSPORT_REASON];
    snprintf(text, sizeof text, "%s", reason);
    Bytes_PutString(&w, text);
    for (int i = 0; i < 3; i++) send_packet(t, &p->address, b, w.len);     // nobody will ask again: one may get lost
}

// ---------- Sending ----------

static bool grow_pieces(Peer *p) {
    uint32_t room = p->piece_room * 2;
    Piece *bigger = calloc(room, sizeof *bigger);
    if (!bigger) return false;
    for (uint32_t i = p->first; i != p->next; i++) bigger[i & (room - 1)] = *piece_at(p, i);
    free(p->pieces);
    p->pieces = bigger;
    p->piece_room = room;
    return true;
}

bool Transport_Send(Transport *t, int peer, const void *data, int size) {
    Peer *p = peer_of(t, peer);
    if (!p || size <= 0 || size > TRANSPORT_MAX_MESSAGE) return false;
    if (p->queued + size > QUEUE_MAX) { close_peer(p, "The connection is too slow"); return false; }
    uint32_t start = p->next;
    for (int at = 0; at < size; at += PIECE_MAX) {
        int n = size - at < PIECE_MAX ? size - at : PIECE_MAX;
        uint8_t *copy = malloc((size_t)n);
        if (!copy || (p->next - p->first == p->piece_room && !grow_pieces(p))) {
            free(copy);
            while (p->next != start) { Piece *q = piece_at(p, --p->next); p->queued -= q->size; free(q->data); q->data = NULL; }
            close_peer(p, "Out of memory");
            return false;
        }
        memcpy(copy, (const uint8_t *)data + at, (size_t)n);
        *piece_at(p, p->next++) = (Piece){ copy, (uint16_t)n, at + n == size, false, -1 };
        p->queued += n;
    }
    return true;
}

bool Transport_SendFast(Transport *t, int peer, const void *data, int size) {
    Peer *p = peer_of(t, peer);
    if (!p || size <= 0 || size > TRANSPORT_MAX_FAST || p->fast_size + 2 + size > FAST_QUEUE) return false;
    p->fast[p->fast_size] = (uint8_t)size;
    p->fast[p->fast_size + 1] = (uint8_t)(size >> 8);
    memcpy(p->fast + p->fast_size + 2, data, (size_t)size);
    p->fast_size += 2 + size;
    return true;
}

static double resend_after(const Peer *p) {
    double s = p->ping + 4 * p->ping_varies + 0.03;
    return s < 0.06 ? 0.06 : s > 2 ? 2 : s;
}

static ByteWriter begin_data(Peer *p, uint8_t *buffer, double now) {
    ByteWriter w = begin(buffer, PACKET_MAX, P_DATA);
    put_u64(&w, p->session);
    Bytes_PutU16(&w, p->sequence);
    Bytes_PutU16(&w, p->newest);
    double held = p->received_any ? (now - p->newest_time) * 1000 : 0;
    Bytes_PutU8(&w, (uint8_t)(held > 254 ? 254 : held < 0 ? 0 : held));      // so the ping leaves our own waiting out
    int bytes = ACK_BYTES;
    while (bytes > 0 && !p->received[bytes - 1]) bytes--;
    Bytes_PutU8(&w, p->received_any ? (uint8_t)bytes : 0xFF);                // 0xFF: nothing to acknowledge
    if (p->received_any) Bytes_PutBytes(&w, p->received, bytes);
    return w;
}

static void end_data(Transport *t, Peer *p, ByteWriter *w, SentPacket *record, double now) {
    record->used = true;
    record->sequence = p->sequence++;
    record->time = now;
    send_packet(t, &p->address, w->buf, w->len);
    p->bytes_sent += (uint64_t)w->len;
    p->spoke = now;
    p->owes_ack = false;
}

static void flush_peer(Transport *t, Peer *p, double now) {
    // Packets that were never acknowledged count as lost
    double lost_after = resend_after(p) * 2 + 0.25, again = resend_after(p), reordered = p->ping_varies * 2 + 0.02;

    uint32_t piece = p->first;                      // the next one to look at
    int fast_at = 0;
    for (int packets = 0; packets < FLUSH_PACKETS; packets++) {
        SentPacket *record = &p->sent[p->sequence % SENT_RECORDS];
        if (record->used) p->loss += (1 - p->loss) * 0.02f;
        *record = (SentPacket){ 0 };
        uint8_t buffer[PACKET_MAX];
        ByteWriter w = begin_data(p, buffer, now);
        int empty = w.len;

        // Reliable pieces: first those due again, then new ones, as many as the window lets out
        for (; piece != p->next && piece - p->first < WINDOW && record->count < PACKET_PIECES; piece++) {
            Piece *q = piece_at(p, piece);
            if (q->arrived) continue;
            bool is_new = q->sent < 0;
            if (is_new && (float)p->in_flight >= p->window * PIECE_MAX) { piece = p->next; break; }
            // Due again: no answer for too long, or packets sent well after it have arrived
            if (!is_new && now - q->sent < again && q->sent > p->arrived_sent - reordered) continue;
            if (w.len + 7 + q->size > PACKET_MAX) break;
            if (is_new) p->in_flight += q->size;
            else if (now - p->slowed > again) {     // something got lost: slow down, once per round trip
                p->window = p->window * 0.7f < WINDOW_MIN ? WINDOW_MIN : p->window * 0.7f;
                p->slow_start = p->window;
                p->slowed = now;
            }
            Bytes_PutU8(&w, q->last ? F_PIECE_END : F_PIECE);
            Bytes_PutU32(&w, piece);
            Bytes_PutU16(&w, q->size);
            Bytes_PutBytes(&w, q->data, q->size);
            q->sent = now;
            record->pieces[record->count++] = (uint16_t)piece;
        }
        while (fast_at < p->fast_size) {
            int size = p->fast[fast_at] | (p->fast[fast_at + 1] << 8);
            if (w.len + 3 + size > PACKET_MAX) break;
            Bytes_PutU8(&w, F_FAST);
            Bytes_PutU16(&w, (uint16_t)size);
            Bytes_PutBytes(&w, p->fast + fast_at + 2, size);
            fast_at += 2 + size;
        }
        if (w.len == empty && (packets > 0 || (!p->owes_ack && now - p->spoke < KEEP_ALIVE))) break;
        end_data(t, p, &w, record, now);
        if (w.len == empty) break;
    }
    p->fast_size = 0;

    for (int back = 1; back < SENT_RECORDS; back++) {
        SentPacket *r = &p->sent[(uint16_t)(p->sequence - back) % SENT_RECORDS];
        if (!r->used) continue;
        if (now - r->time > lost_after * 4) break;                 // older ones were looked at before
        if (now - r->time > lost_after) { r->used = false; p->loss += (1 - p->loss) * 0.02f; }
    }
}

static void put_client_hello(Transport *t, ByteWriter *w) {
    Bytes_PutU32(w, t->game);
    Bytes_PutU16(w, PROTOCOL);
    put_u64(w, t->salt);
}

static void send_handshake(Transport *t) {
    uint8_t b[REQUEST_SIZE];
    memset(b, 0, sizeof b);
    if (!t->challenged) {
        ByteWriter w = begin(b, sizeof b, P_REQUEST);
        put_client_hello(t, &w);
        send_packet(t, &t->host, b, REQUEST_SIZE);
        return;
    }
    ByteWriter w = begin(b, sizeof b, P_RESPONSE);
    put_client_hello(t, &w);
    put_u64(&w, t->token);
    uint8_t token[8];
    ByteWriter k = Bytes_Writer(token, sizeof token);
    put_u64(&k, t->token);
    put_u64(&w, keyed_hash(t->password, t->salt, token, sizeof token));
    Bytes_PutU16(&w, (uint16_t)t->hello_size);
    Bytes_PutBytes(&w, t->hello, t->hello_size);
    send_packet(t, &t->host, b, w.len);
}

void Transport_Flush(Transport *t, double now) {
    if (!t) return;
    t->now = now;
    if (t->joining && !t->lookup && now - t->join_sent >= HANDSHAKE_EVERY) {
        t->join_sent = now;
        send_handshake(t);
    }
    for (int i = 0; i < t->max_peers; i++)
        if (t->peers[i].used && !t->peers[i].closing) flush_peer(t, &t->peers[i], now);
}

// ---------- Receiving ----------

static void piece_arrived(Peer *p, uint16_t low) {
    // The number was cut to 16 bits; the window is far smaller, so it can be told
    uint32_t number = p->first + (uint16_t)(low - (uint16_t)p->first);
    if (number - p->first >= p->next - p->first) return;            // acknowledged long ago
    Piece *q = piece_at(p, number);
    if (q->arrived || q->sent < 0) return;
    q->arrived = true;
    p->queued -= q->size;
    p->in_flight -= q->size;
    float part = (float)q->size / PIECE_MAX;
    free(q->data);
    q->data = NULL;
    p->window += p->window < p->slow_start ? part : part / p->window;
    if (p->window > WINDOW) p->window = WINDOW;
    while (p->first != p->next && piece_at(p, p->first)->arrived) p->first++;
}

static void packet_arrived(Peer *p, uint16_t sequence, double now, double held) {
    SentPacket *r = &p->sent[sequence % SENT_RECORDS];
    if (!r->used || r->sequence != sequence) return;
    r->used = false;
    if (held >= 0) {
        float s = (float)(now - r->time - held);
        if (s < 0) s = 0;
        if (!p->ping_known) { p->ping = s; p->ping_varies = s / 2; p->ping_known = true; }
        p->ping_varies += (fabsf(s - p->ping) - p->ping_varies) * 0.1f;
        p->ping += (s - p->ping) * 0.1f;
    }
    if (r->time > p->arrived_sent) p->arrived_sent = r->time;
    p->loss *= 0.98f;
    for (int i = 0; i < r->count; i++) piece_arrived(p, r->pieces[i]);
}

// Moves the bit field on by n packets; bit 0 is then the old newest one's place
static void shift_received(Peer *p, int n) {
    if (n > ACK_BYTES * 8) { memset(p->received, 0, sizeof p->received); return; }
    for (; n >= 8; n -= 8) { memmove(p->received + 1, p->received, ACK_BYTES - 1); p->received[0] = 0; }
    if (n > 0) for (int i = ACK_BYTES - 1; i >= 0; i--)
        p->received[i] = (uint8_t)((p->received[i] << n) | (i > 0 ? p->received[i - 1] >> (8 - n) : 0));
}

// False if this packet came before
static bool note_received(Peer *p, uint16_t sequence, double now) {
    int16_t ahead = (int16_t)(sequence - p->newest);
    if (!p->received_any || ahead > 0) {
        if (p->received_any) {
            shift_received(p, ahead);
            if (ahead <= ACK_BYTES * 8) p->received[(ahead - 1) / 8] |= (uint8_t)(1 << ((ahead - 1) % 8));
        }
        p->received_any = true;
        p->newest = sequence;
        p->newest_time = now;
        return true;
    }
    int back = -ahead - 1;
    if (ahead == 0 || back >= ACK_BYTES * 8) return false;
    if (p->received[back / 8] & (1 << (back % 8))) return false;
    p->received[back / 8] |= (uint8_t)(1 << (back % 8));
    return true;
}

static bool add_to_message(Peer *p, const uint8_t *data, int size) {
    if (p->message_size + size > TRANSPORT_MAX_MESSAGE) return false;
    if (p->message_size + size > p->message_room) {
        int room = p->message_room ? p->message_room * 2 : 4096;
        while (room < p->message_size + size) room *= 2;
        uint8_t *bigger = realloc(p->message, (size_t)room);
        if (!bigger) return false;
        p->message = bigger;
        p->message_room = room;
    }
    memcpy(p->message + p->message_size, data, (size_t)size);
    p->message_size += size;
    return true;
}

static void deliver(Transport *t, int peer, const TransportCallbacks *cb) {
    Peer *p = &t->peers[peer];
    for (;;) {
        int slot = (int)(p->expected % WINDOW);
        if (!p->waiting[slot].data || p->closing) return;
        bool last = p->waiting[slot].last;
        bool ok = add_to_message(p, p->waiting[slot].data, p->waiting[slot].size);
        free(p->waiting[slot].data);
        p->waiting[slot].data = NULL;
        p->expected++;
        if (!ok) { close_peer(p, "It sent a message that is too long"); return; }
        if (!last) continue;
        int size = p->message_size;
        p->message_size = 0;
        if (cb->message) cb->message(peer, p->message, size, false, cb->user);
    }
}

// Goes over the frames of a packet. take = false only checks them, so a packet that is
// damaged, or whose pieces do not fit in the window, is dropped whole and not acknowledged.
static bool read_frames(Transport *t, int peer, ByteReader r, bool take, const TransportCallbacks *cb) {
    Peer *p = &t->peers[peer];
    while (r.pos < r.len) {
        uint8_t type = Bytes_U8(&r);
        uint32_t number = type == F_PIECE || type == F_PIECE_END ? Bytes_U32(&r) : 0;
        int size = Bytes_U16(&r);
        if (!r.ok || type < F_PIECE || type > F_FAST || size == 0 || size > r.len - r.pos) return false;
        const uint8_t *data = r.buf + r.pos;
        r.pos += size;
        if (type == F_FAST) {
            if (take && cb->message) cb->message(peer, data, size, true, cb->user);
            if (p->closing) return true;
            continue;
        }
        uint32_t ahead = number - p->expected;
        if (ahead >= 0x80000000u) continue;                          // it came before
        if (ahead >= WINDOW) return false;
        if (!take) continue;
        int slot = (int)(number % WINDOW);
        if (p->waiting[slot].data) continue;
        uint8_t *copy = malloc((size_t)size);
        if (!copy) { close_peer(p, "Out of memory"); return false; }
        memcpy(copy, data, (size_t)size);
        p->waiting[slot].data = copy;
        p->waiting[slot].size = (uint16_t)size;
        p->waiting[slot].last = type == F_PIECE_END;
        p->owes_ack = true;
    }
    return true;
}

static void read_data(Transport *t, int peer, ByteReader *r, const TransportCallbacks *cb) {
    Peer *p = &t->peers[peer];
    uint16_t sequence = Bytes_U16(r), newest = Bytes_U16(r);
    uint8_t held = Bytes_U8(r), bytes = Bytes_U8(r), bits[ACK_BYTES] = { 0 };
    bool acks = bytes != 0xFF;
    if (acks && bytes > ACK_BYTES) return;
    if (acks) Bytes_Get(r, bits, bytes);
    if (!r->ok || !read_frames(t, peer, *r, false, cb)) return;
    p->heard = t->now;
    if (acks) {
        packet_arrived(p, newest, t->now, held / 1000.0);
        for (int i = 0; i < bytes * 8; i++)
            if (bits[i / 8] & (1 << (i % 8))) packet_arrived(p, (uint16_t)(newest - 1 - i), t->now, -1);
    }
    if (!note_received(p, sequence, t->now)) {
        p->owes_ack = true;                         // they send it again: our answer got lost
        return;
    }
    read_frames(t, peer, *r, true, cb);
    deliver(t, peer, cb);
}

static void send_deny(Transport *t, const Address *a, uint64_t salt, const char *reason) {
    uint8_t b[TRANSPORT_REASON + 16];
    ByteWriter w = begin(b, sizeof b, P_DENY);
    put_u64(&w, salt);
    char text[TRANSPORT_REASON];
    snprintf(text, sizeof text, "%s", reason);
    Bytes_PutString(&w, text);
    send_packet(t, a, b, w.len);
}

static void send_accept(Transport *t, const Peer *p) {
    uint8_t b[32];
    ByteWriter w = begin(b, sizeof b, P_ACCEPT);
    put_u64(&w, p->salt);
    put_u64(&w, p->session);
    send_packet(t, &p->address, b, w.len);
}

// Host: a stranger's packet
static void read_stranger(Transport *t, const Address *from, uint8_t type, ByteReader *r, const TransportCallbacks *cb) {
    uint32_t game = Bytes_U32(r);
    if (type == P_QUERY) {
        uint32_t number = Bytes_U32(r);
        if (!r->ok || r->len < QUERY_SIZE || game != t->game || !t->info_size) return;
        uint8_t b[TRANSPORT_MAX_INFO + 16];
        ByteWriter w = begin(b, sizeof b, P_INFO);
        Bytes_PutU32(&w, number);
        Bytes_PutBytes(&w, t->info, t->info_size);
        send_packet(t, from, b, w.len);
        return;
    }
    uint16_t protocol = Bytes_U16(r);
    uint64_t salt = get_u64(r);
    if (!r->ok || (type == P_REQUEST && r->len < REQUEST_SIZE)) return;
    if (protocol != PROTOCOL || game != t->game) {
        if (type == P_REQUEST) send_deny(t, from, salt, "The host runs another game or another version of it");
        return;
    }
    uint32_t period = (uint32_t)(t->now / TOKEN_SECONDS);
    if (type == P_REQUEST) {
        uint8_t b[32];
        ByteWriter w = begin(b, sizeof b, P_CHALLENGE);
        put_u64(&w, salt);
        put_u64(&w, make_token(t, from, salt, period));
        send_packet(t, from, b, w.len);
        return;
    }
    if (type != P_RESPONSE) return;
    uint64_t token = get_u64(r), proof = get_u64(r);
    int size = Bytes_U16(r);
    uint8_t hello[TRANSPORT_MAX_HELLO];
    if (size > TRANSPORT_MAX_HELLO) return;
    Bytes_Get(r, hello, size);
    if (!r->ok) return;
    if (token != make_token(t, from, salt, period) && (period == 0 || token != make_token(t, from, salt, period - 1))) return;
    int free_slot = -1;
    for (int i = 0; i < t->max_peers; i++) {
        Peer *p = &t->peers[i];
        if (!p->used) { if (free_slot < 0) free_slot = i; continue; }
        if (!same_address(&p->address, from)) continue;
        if (p->salt == salt) { if (!p->closing) send_accept(t, p); return; }     // our ACCEPT got lost
        close_peer(p, "It joined again");                      // the same machine, started anew
        return;                                                // (its next RESPONSE finds the place free)
    }
    uint8_t bytes[8];
    ByteWriter k = Bytes_Writer(bytes, sizeof bytes);
    put_u64(&k, token);
    char why[TRANSPORT_REASON] = "The host refused";
    if (proof != keyed_hash(t->password, salt, bytes, sizeof bytes)) { send_deny(t, from, salt, "Wrong password"); return; }
    if (free_slot < 0) { send_deny(t, from, salt, "The game is full"); return; }
    if (cb->accept && !cb->accept(hello, size, why, sizeof why, cb->user)) { send_deny(t, from, salt, why); return; }
    Peer *p = &t->peers[free_slot];
    if (!peer_open(t, p, from, salt, random_number())) return;
    send_accept(t, p);
    if (cb->connected) cb->connected(free_slot, hello, size, cb->user);
}

static void join_failed(Transport *t, const char *reason, const TransportCallbacks *cb) {
    t->joining = false;
    t->closed = true;
    if (cb->disconnected) cb->disconnected(0, reason, cb->user);
}

// Client: the host's answers while joining
static void read_answer(Transport *t, uint8_t type, ByteReader *r, const TransportCallbacks *cb) {
    if (get_u64(r) != t->salt || !r->ok) return;
    if (type == P_CHALLENGE) {
        uint64_t token = get_u64(r);
        if (!r->ok) return;
        if (!t->challenged) t->join_sent = -1;                 // answer at once
        t->challenged = true;
        t->token = token;
    } else if (type == P_ACCEPT && t->challenged) {
        uint64_t session = get_u64(r);
        if (!r->ok || !peer_open(t, &t->peers[0], &t->host, t->salt, session)) return;
        t->joining = false;
        if (cb->connected) cb->connected(0, NULL, 0, cb->user);
    } else if (type == P_DENY) {
        char why[TRANSPORT_REASON];
        Bytes_String(r, why, sizeof why);
        if (r->ok) join_failed(t, why, cb);
    }
}

static void read_packet(Transport *t, const Address *from, const uint8_t *data, int size, const TransportCallbacks *cb) {
    ByteReader r = Bytes_Reader(data, size);
    if (Bytes_U8(&r) != MAGIC) return;
    uint8_t type = Bytes_U8(&r);
    if (!r.ok) return;
    if (type == P_INFO) {
        uint32_t number = Bytes_U32(&r);
        if (!r.ok || !t->query || number != t->query || !cb->found) return;
        char address[INET_ADDRSTRLEN] = "";
        inet_ntop(AF_INET, (void *)&from->sin_addr, address, sizeof address);
        cb->found(address, ntohs(from->sin_port), data + r.pos, size - r.pos, cb->user);
        return;
    }
    if (type == P_DATA || type == P_BYE) {
        uint64_t session = get_u64(&r);
        for (int i = 0; i < t->max_peers; i++) {
            Peer *p = &t->peers[i];
            if (!p->used || !same_address(&p->address, from)) continue;
            if (p->closing || !r.ok || p->session != session) return;
            p->bytes_received += (uint64_t)size;
            if (type == P_DATA) { read_data(t, i, &r, cb); return; }
            char why[TRANSPORT_REASON];
            Bytes_String(&r, why, sizeof why);
            close_peer(p, r.ok && why[0] ? why : "It left");
            p->session = 0;                                    // (no BYE in return)
            return;
        }
        return;
    }
    if (t->is_host) read_stranger(t, from, type, &r, cb);
    else if (t->joining && !t->lookup && same_address(from, &t->host)) read_answer(t, type, &r, cb);
}

static void release_delayed(Transport *t, const TransportCallbacks *cb) {
    while (t->delayed && t->delayed->due <= t->now) {
        Delayed *d = t->delayed;
        t->delayed = d->next;
        if (d->incoming) read_packet(t, &d->address, d->data, d->size, cb);
        else socket_send(t, &d->address, d->data, d->size);
        free(d);
    }
}

void Transport_Poll(Transport *t, double now, const TransportCallbacks *callbacks) {
    static const TransportCallbacks none = { 0 };
    const TransportCallbacks *cb = callbacks ? callbacks : &none;
    if (!t) return;
    t->now = now;
    if (t->joining && t->join_started < 0) t->join_started = now;
    if (t->lookup && atomic_load(&t->lookup->done)) {
        Lookup *l = t->lookup;
        t->lookup = NULL;
        Thread_Join(&l->thread);
        uint16_t port = t->host.sin_port;
        bool ok = l->ok;
        t->host = l->address;
        t->host.sin_port = port;
        free(l);
        if (!ok) join_failed(t, "There is no machine with that name", cb);
    }
    release_delayed(t, cb);
    for (int i = 0; i < 4096; i++) {                            // bounded: a flood must not hold the frame
        uint8_t data[RECEIVE_MAX];
        Address from;
        memset(&from, 0, sizeof from);
        socklen_t from_size = sizeof from;
        int size = (int)recvfrom(t->socket, (char *)data, sizeof data, 0, (struct sockaddr *)&from, &from_size);
        if (size < 0) { if (nothing_there()) break; continue; }  // e.g. "nobody at that port", for an earlier packet
        if (!delay_packet(t, &from, data, size, true)) read_packet(t, &from, data, size, cb);
    }
    if (t->joining && now - t->join_started > JOIN_TIMEOUT)
        join_failed(t, t->lookup ? "The host's name could not be looked up" : "The host did not answer", cb);
    for (int i = 0; i < t->max_peers; i++) {
        Peer *p = &t->peers[i];
        if (!p->used) continue;
        if (!p->closing && now - p->heard > t->timeout) close_peer(p, "The connection was lost");
        if (!p->closing) continue;
        char reason[TRANSPORT_REASON];
        snprintf(reason, sizeof reason, "%s", p->reason);
        if (p->session) send_bye(t, p, reason);
        peer_free(p);
        if (!t->is_host) t->closed = true;
        if (cb->disconnected) cb->disconnected(i, reason, cb->user);
    }
}

// ---------- Starting and stopping ----------

static Transport *create(sock_t s, uint32_t game, int max_peers, const TransportConfig *config) {
    Transport *t = calloc(1, sizeof *t);
    Peer *peers = max_peers ? calloc((size_t)max_peers, sizeof *peers) : NULL;
    if (!t || (max_peers && !peers)) { free(t); free(peers); sock_close(s); Log_Error("Network: out of memory"); return NULL; }
    t->socket = s;
    t->game = game;
    t->peers = peers;
    t->max_peers = max_peers;
    t->password = config ? password_key(config->password) : 0;
    t->timeout = config && config->timeout > 0 ? config->timeout : 10;
    t->dice = (uint32_t)random_number() | 1;
    t->secret[0] = random_number();
    t->secret[1] = random_number();
    return t;
}

Transport *Transport_Host(uint16_t port, const TransportConfig *config) {
    int peers = config->max_peers < 1 ? 1 : config->max_peers > TRANSPORT_MAX_PEERS ? TRANSPORT_MAX_PEERS : config->max_peers;
    sock_t s = open_socket(port, false);
    if (s == SOCK_BAD) return NULL;
    Transport *t = create(s, config->game, peers, config);
    if (t) t->is_host = true;
    return t;
}

Transport *Transport_Join(const char *address, uint16_t port, const TransportConfig *config) {
    lookup_reap();
    if (!address || !address[0] || strlen(address) >= sizeof ((Lookup *)0)->name || !port) {
        Log_Error("Network: joining needs an address and a port");
        return NULL;
    }
    if (config->hello_size < 0 || config->hello_size > TRANSPORT_MAX_HELLO) return NULL;
    sock_t s = open_socket(0, false);
    if (s == SOCK_BAD) return NULL;
    Transport *t = create(s, config->game, 1, config);
    if (!t) return NULL;
    if (config->hello_size) memcpy(t->hello, config->hello, (size_t)config->hello_size);
    t->hello_size = config->hello_size;
    t->salt = random_number();
    t->joining = true;
    t->join_started = t->join_sent = -1;
    t->host.sin_family = AF_INET;
    t->host.sin_port = htons(port);
    if (inet_pton(AF_INET, address, &t->host.sin_addr) == 1) return t;
    Lookup *l = calloc(1, sizeof *l);
    if (l) {
        snprintf(l->name, sizeof l->name, "%s", address);
        t->lookup = l;
        if (Thread_Create(&l->thread, lookup_run, l)) return t;
        free(l);
        t->lookup = NULL;
    }
    Transport_Stop(t, NULL);
    return NULL;
}

Transport *Transport_Searcher(uint32_t game) {
    sock_t s = open_socket(0, false);
    if (s == SOCK_BAD) return NULL;
    return create(s, game, 0, NULL);
}

void Transport_Stop(Transport *t, const char *reason) {
    if (!t) return;
    t->latency = t->jitter = t->loss = 0;                       // the goodbyes go out now or never
    for (Delayed *d = t->delayed, *next; d; d = next) {
        next = d->next;
        if (!d->incoming) socket_send(t, &d->address, d->data, d->size);
        free(d);
    }
    for (int i = 0; i < t->max_peers; i++) {
        if (!t->peers[i].used) continue;
        if (t->peers[i].session) send_bye(t, &t->peers[i], reason && reason[0] ? reason : t->is_host ? "The host left" : "It left");
        peer_free(&t->peers[i]);
    }
    if (t->lookup) { t->lookup->next = abandoned; abandoned = t->lookup; }
    sock_close(t->socket);
    free(t->peers);
    free(t);
    lookup_reap();
}

// ---------- The rest ----------

void Transport_Kick(Transport *t, int peer, const char *reason) {
    Peer *p = peer_of(t, peer);
    if (p) close_peer(p, reason && reason[0] ? reason : "The host removed you");
}

bool Transport_IsHost(const Transport *t) { return t && t->is_host; }

TransportState Transport_GetState(const Transport *t) {
    if (!t || t->closed) return TRANSPORT_CLOSED;
    return t->joining ? TRANSPORT_CONNECTING : TRANSPORT_CONNECTED;
}

bool Transport_PeerConnected(const Transport *t, int peer) { return peer_of(t, peer) != NULL; }

uint16_t Transport_Port(const Transport *t) {
    Address a;
    socklen_t size = sizeof a;
    if (!t || getsockname(t->socket, (struct sockaddr *)&a, &size) != 0) return 0;
    return ntohs(a.sin_port);
}

const char *Transport_PeerAddress(const Transport *t, int peer) {
    static char text[INET_ADDRSTRLEN + 8];
    const Peer *p = peer_of(t, peer);
    char address[INET_ADDRSTRLEN] = "";
    if (!p) return "";
    inet_ntop(AF_INET, (void *)&p->address.sin_addr, address, sizeof address);
    snprintf(text, sizeof text, "%s:%u", address, (unsigned)ntohs(p->address.sin_port));
    return text;
}

TransportStats Transport_PeerStats(const Transport *t, int peer) {
    const Peer *p = peer_of(t, peer);
    if (!p) return (TransportStats){ 0 };
    return (TransportStats){ p->ping_known ? p->ping : 0, p->loss, p->bytes_sent, p->bytes_received, p->queued };
}

void Transport_SetInfo(Transport *t, const void *info, int size) {
    if (!t || size < 0 || size > TRANSPORT_MAX_INFO) return;
    if (size) memcpy(t->info, info, (size_t)size);
    t->info_size = size;
}

void Transport_Search(Transport *t, uint16_t port) {
    if (!t) return;
    if (!t->query) t->query = (uint32_t)random_number() | 1;    // the same for every search, so late answers count
    uint8_t b[QUERY_SIZE];
    memset(b, 0, sizeof b);
    ByteWriter w = begin(b, sizeof b, P_QUERY);
    Bytes_PutU32(&w, t->game);
    Bytes_PutU32(&w, t->query);
    Address a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET;
    a.sin_port = htons(port);
    a.sin_addr.s_addr = htonl(INADDR_BROADCAST);
    socket_send(t, &a, b, sizeof b);
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);                 // a host on this machine, with no network at all
    socket_send(t, &a, b, sizeof b);
}

void Transport_Simulate(Transport *t, float latency, float jitter, float loss) {
    if (!t) return;
    t->latency = latency > 0 ? latency : 0;
    t->jitter = jitter > 0 ? jitter : 0;
    t->loss = loss < 0 ? 0 : loss > 1 ? 1 : loss;
}
