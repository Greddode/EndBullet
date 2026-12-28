#include "network/session.h"
#include "engine/log.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Shared data blocks: named blobs of bytes (a simulation's state) that the host owns and every player holds a copy of.
//
// A block is cut into chunks of NET_DATA_CHUNK bytes, each with a checksum. The host keeps, for every client, the checksum of
// every chunk that client holds, so when the block changes only the chunks that differ are sent, and a player who joins late
// (holding nothing) is sent the lot, a little each tick so the game is not held up. At the end the whole block's checksum is
// compared; a client can also send what it holds (Data_Verify) and be sent whatever differs.

#define DEFAULT_RATE (1024 * 1024)      // bytes a second to each client

static uint64_t sum_bytes(const uint8_t *p, size_t n) {         // FNV-1a, 64 bits; never 0
    uint64_t h = 14695981039346656037ull;
    for (size_t i = 0; i < n; i++) h = (h ^ p[i]) * 1099511628211ull;
    return h ? h : 1;
}

static uint32_t chunk_len(const NetBlock *b, uint32_t i) {
    uint32_t at = i * NET_DATA_CHUNK;
    return b->size - at < NET_DATA_CHUNK ? b->size - at : NET_DATA_CHUNK;
}

static uint64_t total_of(const uint64_t *sums, uint32_t chunks, uint32_t size) {
    uint64_t h = 14695981039346656037ull ^ size;
    for (uint32_t i = 0; i < chunks; i++) h = (h ^ sums[i]) * 1099511628211ull;
    return h ? h : 1;
}

static NetBlock *find(NetSession *s, const char *name) {
    for (int i = 0; i < NET_DATA_BLOCKS; i++) if (s->data.blocks[i].used && strcmp(s->data.blocks[i].name, name) == 0) return &s->data.blocks[i];
    return NULL;
}

static void block_free(NetBlock *b) {
    free(b->bytes); free(b->sums);
    *b = (NetBlock){ 0 };
}

static void sums_all(NetBlock *b) {
    for (uint32_t i = 0; i < b->chunks; i++) b->sums[i] = sum_bytes(b->bytes + (size_t)i * NET_DATA_CHUNK, chunk_len(b, i));
    b->total = total_of(b->sums, b->chunks, b->size);
}

static bool block_resize(NetBlock *b, uint32_t size) {          // keeps what fits
    uint32_t chunks = (size + NET_DATA_CHUNK - 1) / NET_DATA_CHUNK;
    uint8_t *bytes = realloc(b->bytes, size ? size : 1);
    uint64_t *sums = realloc(b->sums, sizeof *sums * (chunks ? chunks : 1));
    if (!bytes || !sums) { if (bytes) b->bytes = bytes; if (sums) b->sums = sums; return false; }
    if (size > b->size) memset(bytes + b->size, 0, size - b->size);
    b->bytes = bytes; b->sums = sums; b->size = size; b->chunks = chunks;
    return true;
}

// ---------- Host ----------

bool Data_Set(NetSession *s, const char *name, const void *data, int size) {
    if (s->mode == SESSION_CLIENT || !name || !name[0] || strlen(name) >= NET_KEY_MAX || size < 0 || (uint32_t)size > NET_DATA_MAX) return false;
    NetBlock *b = find(s, name);
    if (!b) {
        for (int i = 0; i < NET_DATA_BLOCKS && !b; i++) if (!s->data.blocks[i].used) b = &s->data.blocks[i];
        if (!b) { Log_Error("Network: no room for another data block (%d at most)", NET_DATA_BLOCKS); return false; }
        *b = (NetBlock){ .used = true, .id = ++s->data.next_id, .version = 0, .complete = true };
        snprintf(b->name, sizeof b->name, "%s", name);
    }
    if (!block_resize(b, (uint32_t)size)) return false;
    if (size) memcpy(b->bytes, data, (size_t)size);
    sums_all(b);
    b->version++;
    return true;
}

bool Data_Patch(NetSession *s, const char *name, int offset, const void *data, int size) {
    NetBlock *b = s->mode == SESSION_CLIENT ? NULL : find(s, name);
    if (!b || offset < 0 || size < 0 || (uint32_t)offset + (uint32_t)size > b->size) return false;
    if (size == 0) return true;
    memcpy(b->bytes + offset, data, (size_t)size);
    uint32_t first = (uint32_t)offset / NET_DATA_CHUNK, last = ((uint32_t)offset + (uint32_t)size - 1) / NET_DATA_CHUNK;
    for (uint32_t i = first; i <= last; i++) b->sums[i] = sum_bytes(b->bytes + (size_t)i * NET_DATA_CHUNK, chunk_len(b, i));
    b->total = total_of(b->sums, b->chunks, b->size);
    b->version++;
    return true;
}

bool Data_Remove(NetSession *s, const char *name) {
    NetBlock *b = s->mode == SESSION_CLIENT ? NULL : find(s, name);
    if (!b) return false;
    if (s->mode == SESSION_HOST) {
        ByteWriter w = Bytes_Writer(s->scratch, NET_SCRATCH);
        Bytes_PutU8(&w, MSG_DATA); Bytes_PutU8(&w, DATA_REMOVE); Bytes_PutString(&w, name);
        for (int i = 0; i < TRANSPORT_MAX_PEERS; i++)
            if (s->players[i + 1].used && s->peers[i].ready && s->data.peers) {
                NetDataPeerBlock *pb = &s->data.peers[i].b[b - s->data.blocks];
                if (pb->block_id == b->id) Transport_Send(s->transport, i, w.buf, w.len);
            }
    }
    int slot = (int)(b - s->data.blocks);
    if (s->data.peers) for (int i = 0; i < TRANSPORT_MAX_PEERS; i++) { free(s->data.peers[i].b[slot].sums); s->data.peers[i].b[slot] = (NetDataPeerBlock){ 0 }; }
    block_free(b);
    return true;
}

void Data_SetRate(NetSession *s, int bps) { s->data.bytes_per_second = bps < 4096 ? 4096 : bps; }

static void put_sums(ByteWriter *w, uint64_t v) { Bytes_PutU32(w, (uint32_t)(v & 0xFFFFFFFFu)); Bytes_PutU32(w, (uint32_t)(v >> 32)); }
static uint64_t get_sum(ByteReader *r) { uint64_t lo = Bytes_U32(r); uint64_t hi = Bytes_U32(r); return lo | (hi << 32); }

// Sends one client its next pieces, within the budget; returns the bytes spent
static int feed(NetSession *s, int peer, int budget) {
    NetDataPeer *dp = &s->data.peers[peer];
    int spent = 0;
    bool all_done = true;
    for (int slot = 0; slot < NET_DATA_BLOCKS; slot++) {
        NetBlock *b = &s->data.blocks[slot];
        NetDataPeerBlock *pb = &dp->b[slot];
        if (!b->used) continue;
        if (pb->block_id != b->id) { free(pb->sums); *pb = (NetDataPeerBlock){ .block_id = b->id }; }
        if (pb->begun && pb->version == b->version && pb->ended) continue;
        all_done = false;
        if (spent >= budget && pb->begun) break;
        if (!pb->begun || pb->version != b->version) {                   // a new version: say so; what the client holds of it stays
            if (pb->chunks != b->chunks) {
                uint64_t *sums = calloc(b->chunks ? b->chunks : 1, sizeof *sums);
                if (!sums) continue;
                if (pb->sums) memcpy(sums, pb->sums, sizeof *sums * (pb->chunks < b->chunks ? pb->chunks : b->chunks));
                free(pb->sums); pb->sums = sums; pb->chunks = b->chunks;
            }
            ByteWriter w = Bytes_Writer(s->scratch, NET_SCRATCH);
            Bytes_PutU8(&w, MSG_DATA); Bytes_PutU8(&w, DATA_BEGIN); Bytes_PutString(&w, b->name);
            Bytes_PutU32(&w, b->version); Bytes_PutU32(&w, b->size); put_sums(&w, b->total);
            Transport_Send(s->transport, peer, w.buf, w.len);
            pb->begun = true; pb->version = b->version; pb->cursor = 0; pb->ended = false;
        }
        while (pb->cursor < b->chunks && spent < budget) {
            uint32_t i = pb->cursor++;
            if (pb->sums[i] == b->sums[i]) continue;                     // it has this one already
            uint32_t n = chunk_len(b, i);
            ByteWriter w = Bytes_Writer(s->scratch, NET_SCRATCH);
            Bytes_PutU8(&w, MSG_DATA); Bytes_PutU8(&w, DATA_CHUNK); Bytes_PutString(&w, b->name);
            Bytes_PutU32(&w, b->version); Bytes_PutU32(&w, i); put_sums(&w, b->sums[i]);
            Bytes_PutBytes(&w, b->bytes + (size_t)i * NET_DATA_CHUNK, (int)n);
            Transport_Send(s->transport, peer, w.buf, w.len);
            pb->sums[i] = b->sums[i];
            spent += (int)n + 40;
        }
        if (pb->cursor >= b->chunks) {
            ByteWriter w = Bytes_Writer(s->scratch, NET_SCRATCH);
            Bytes_PutU8(&w, MSG_DATA); Bytes_PutU8(&w, DATA_END); Bytes_PutString(&w, b->name);
            Bytes_PutU32(&w, b->version); put_sums(&w, b->total);
            Transport_Send(s->transport, peer, w.buf, w.len);
            pb->ended = true;
        } else all_done = false;
    }
    if (all_done && !dp->synced) {
        ByteWriter w = Bytes_Writer(s->scratch, NET_SCRATCH);
        Bytes_PutU8(&w, MSG_DATA); Bytes_PutU8(&w, DATA_SYNCED);
        Transport_Send(s->transport, peer, w.buf, w.len);
        dp->synced = true;
    } else if (!all_done) dp->synced = false;
    return spent;
}

void Data_Tick(NetSession *s) {
    if (s->mode != SESSION_HOST) return;
    if (!s->data.peers) { s->data.peers = calloc(TRANSPORT_MAX_PEERS, sizeof *s->data.peers); if (!s->data.peers) return; }
    int rate = s->data.bytes_per_second > 0 ? s->data.bytes_per_second : DEFAULT_RATE;
    int budget = (int)((double)rate / (double)(s->tick_rate > 0 ? s->tick_rate : NET_TICK_RATE));
    for (int p = 0; p < TRANSPORT_MAX_PEERS; p++)
        if (s->players[p + 1].used && s->peers[p].ready) feed(s, p, budget);
}

// A client's REQUEST: the checksums of what it holds, so only what differs is sent again
static void host_request(NetSession *s, int peer, ByteReader *r) {
    char name[NET_KEY_MAX];
    if (!Net_ReadText(r, name, sizeof name) || !s->data.peers) return;
    NetBlock *b = find(s, name);
    uint32_t chunks = Bytes_U32(r);
    if (!b || !r->ok || chunks > (NET_DATA_MAX / NET_DATA_CHUNK) + 1) return;
    int slot = (int)(b - s->data.blocks);
    NetDataPeerBlock *pb = &s->data.peers[peer].b[slot];
    free(pb->sums);
    *pb = (NetDataPeerBlock){ .block_id = b->id, .chunks = b->chunks, .sums = calloc(b->chunks ? b->chunks : 1, sizeof(uint64_t)) };
    if (!pb->sums) { *pb = (NetDataPeerBlock){ 0 }; return; }
    for (uint32_t i = 0; i < chunks && r->ok; i++) { uint64_t v = get_sum(r); if (i < b->chunks) pb->sums[i] = v; }
    s->data.peers[peer].synced = false;                 // BEGIN goes again (pb->begun is false), then the chunks that differ
}

// ---------- Client ----------

static void client_begin(NetSession *s, ByteReader *r) {
    char name[NET_KEY_MAX];
    if (!Net_ReadText(r, name, sizeof name)) return;
    uint32_t version = Bytes_U32(r), size = Bytes_U32(r);
    uint64_t total = get_sum(r);
    if (!r->ok || size > NET_DATA_MAX) return;
    NetBlock *b = find(s, name);
    if (!b) {
        for (int i = 0; i < NET_DATA_BLOCKS && !b; i++) if (!s->data.blocks[i].used) b = &s->data.blocks[i];
        if (!b) return;
        *b = (NetBlock){ .used = true, .id = ++s->data.next_id };
        snprintf(b->name, sizeof b->name, "%s", name);
        b->sums = NULL; b->size = 0; b->chunks = 0;
    }
    uint32_t old_chunks = b->chunks;
    if (!block_resize(b, size)) return;
    for (uint32_t i = old_chunks; i < b->chunks; i++) b->sums[i] = 0;
    b->version = version;
    b->total = total;
    b->complete = false;
    s->data.ready = false;
}

static void client_chunk(NetSession *s, ByteReader *r) {
    char name[NET_KEY_MAX];
    if (!Net_ReadText(r, name, sizeof name)) return;
    uint32_t version = Bytes_U32(r), index = Bytes_U32(r);
    uint64_t sum = get_sum(r);
    NetBlock *b = find(s, name);
    if (!r->ok || !b || b->version != version || index >= b->chunks) return;
    uint32_t n = chunk_len(b, index);
    if ((uint32_t)(r->len - r->pos) != n) return;
    memcpy(b->bytes + (size_t)index * NET_DATA_CHUNK, r->buf + r->pos, n);
    b->sums[index] = sum_bytes(b->bytes + (size_t)index * NET_DATA_CHUNK, n);
    (void)sum;                                                           // the host's own sum is checked in the whole block's total
}

static void request(NetSession *s, NetBlock *b) {
    for (uint32_t i = 0; i < b->chunks; i++) b->sums[i] = sum_bytes(b->bytes + (size_t)i * NET_DATA_CHUNK, chunk_len(b, i));    // what is really held
    ByteWriter w = Bytes_Writer(s->scratch, NET_SCRATCH);
    Bytes_PutU8(&w, MSG_DATA); Bytes_PutU8(&w, DATA_REQUEST); Bytes_PutString(&w, b->name); Bytes_PutU32(&w, b->chunks);
    for (uint32_t i = 0; i < b->chunks; i++) put_sums(&w, b->sums[i]);
    Transport_Send(s->transport, 0, w.buf, w.len);
}

static void client_end(NetSession *s, ByteReader *r) {
    char name[NET_KEY_MAX];
    if (!Net_ReadText(r, name, sizeof name)) return;
    uint32_t version = Bytes_U32(r);
    uint64_t total = get_sum(r);
    NetBlock *b = find(s, name);
    if (!r->ok || !b || b->version != version) return;
    if (total_of(b->sums, b->chunks, b->size) == total) {
        b->complete = true;
        Net_Emit(s, NET_EVENT_DATA, 0, ENTITY_NULL, b->name, NULL);
    } else {
        Log_Info("Network: data block \"%s\" differs from the host's after it arrived; asking for what differs", name);
        request(s, b);
    }
}

void Data_Verify(NetSession *s) {
    if (s->mode != SESSION_CLIENT) return;
    s->data.ready = false;
    for (int i = 0; i < NET_DATA_BLOCKS; i++) if (s->data.blocks[i].used) request(s, &s->data.blocks[i]);
}

void Data_Read(NetSession *s, int peer, ByteReader *r) {
    uint8_t type = Bytes_U8(r);
    if (peer >= 0) {                                    // on the host: from a client
        if (type == DATA_REQUEST && peer < TRANSPORT_MAX_PEERS) host_request(s, peer, r);
        return;
    }
    switch (type) {
    case DATA_BEGIN:  client_begin(s, r); break;
    case DATA_CHUNK:  client_chunk(s, r); break;
    case DATA_END:    client_end(s, r); break;
    case DATA_REMOVE: { char name[NET_KEY_MAX]; if (Net_ReadText(r, name, sizeof name)) { NetBlock *b = find(s, name); if (b) block_free(b); } break; }
    case DATA_SYNCED: {
        bool all = true;
        for (int i = 0; i < NET_DATA_BLOCKS; i++) if (s->data.blocks[i].used && !s->data.blocks[i].complete) all = false;
        s->data.ready = all;
        break;
    }
    default: break;
    }
}

// ---------- Reading and cleaning up ----------

const void *Data_Get(NetSession *s, const char *name, int *size) {
    NetBlock *b = find(s, name);
    if (size) *size = b ? (int)b->size : 0;
    return b ? (b->bytes ? (const void *)b->bytes : (const void *)"") : NULL;
}
bool     Data_Complete(NetSession *s, const char *name) { NetBlock *b = find(s, name); return b && (s->mode != SESSION_CLIENT || b->complete); }
uint32_t Data_Version(NetSession *s, const char *name) { NetBlock *b = find(s, name); return b ? b->version : 0; }
uint64_t Data_Checksum(NetSession *s, const char *name) { NetBlock *b = find(s, name); return b ? b->total : 0; }
bool     Data_Ready(NetSession *s) { return s->mode != SESSION_CLIENT || s->data.ready; }

void Data_PeerReset(NetSession *s, int peer) {
    if (!s->data.peers || peer < 0 || peer >= TRANSPORT_MAX_PEERS) return;
    for (int i = 0; i < NET_DATA_BLOCKS; i++) free(s->data.peers[peer].b[i].sums);
    memset(&s->data.peers[peer], 0, sizeof s->data.peers[peer]);
}

void Data_ClientReset(NetSession *s) {
    for (int i = 0; i < NET_DATA_BLOCKS; i++) if (s->data.blocks[i].used) block_free(&s->data.blocks[i]);
    s->data.ready = false;
}

void Data_Free(NetSession *s) {
    if (s->data.peers) { for (int p = 0; p < TRANSPORT_MAX_PEERS; p++) Data_PeerReset(s, p); free(s->data.peers); s->data.peers = NULL; }
    for (int i = 0; i < NET_DATA_BLOCKS; i++) if (s->data.blocks[i].used) block_free(&s->data.blocks[i]);
}
