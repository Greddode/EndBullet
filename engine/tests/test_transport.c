// Messages over UDP (transport.h), on this machine's own network and on a clock the tests turn:
// joining, refusals, order and completeness under loss, long messages, fast messages, leaving,
// searching, and garbage.
#include "test.h"
#include "engine/transport.h"
#include <raylib.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    int      connected, disconnected, messages, fast, found, peer;
    uint32_t next;                  // the number the next reliable message should carry
    int      wrong, longest;
    char     reason[TRANSPORT_REASON], hello[64], address[32];
    bool     refuse;
} Side;

static double now;

static bool on_accept(const uint8_t *hello, int size, char *why, size_t why_size, void *user) {
    (void)hello; (void)size;
    if (((Side *)user)->refuse) { snprintf(why, why_size, "Not today"); return false; }
    return true;
}
static void on_connected(int peer, const uint8_t *hello, int size, void *user) {
    Side *s = user;
    s->connected++;
    s->peer = peer;
    if (size > 0 && size < (int)sizeof s->hello) memcpy(s->hello, hello, (size_t)size);
}
static void on_disconnected(int peer, const char *reason, void *user) {
    Side *s = user;
    (void)peer;
    s->disconnected++;
    snprintf(s->reason, sizeof s->reason, "%s", reason);
}
// Reliable messages: a number, then as many bytes as it says, all the same
static void on_message(int peer, const uint8_t *data, int size, bool fast, void *user) {
    Side *s = user;
    (void)peer;
    if (fast) { s->fast++; return; }
    s->messages++;
    uint32_t n;
    if (size < 4) { s->wrong++; return; }
    memcpy(&n, data, 4);
    if (n != s->next++) s->wrong++;
    for (int i = 4; i < size; i++) if (data[i] != (uint8_t)n) { s->wrong++; break; }
    if (size > s->longest) s->longest = size;
}
static void on_found(const char *address, uint16_t port, const uint8_t *info, int size, void *user) {
    Side *s = user;
    (void)port;
    if (size == 5 && memcmp(info, "hello", 5) == 0) s->found++;
    snprintf(s->address, sizeof s->address, "%s", address);
}

static TransportCallbacks calls(Side *s) {
    return (TransportCallbacks){ on_accept, on_connected, on_disconnected, on_message, on_found, s };
}

static void frame(Transport *a, Side *sa, Transport *b, Side *sb) {
    TransportCallbacks ca = calls(sa), cb = calls(sb);
    now += 1.0 / 60;
    Transport_Poll(a, now, &ca);
    Transport_Poll(b, now, &cb);
    Transport_Flush(a, now);
    Transport_Flush(b, now);
}

static bool send_number(Transport *t, int peer, uint32_t n, int size) {
    uint8_t *b = malloc((size_t)size);
    memset(b, (uint8_t)n, (size_t)size);
    memcpy(b, &n, 4);
    bool ok = Transport_Send(t, peer, b, size);
    free(b);
    return ok;
}

static bool join(Transport **host, Side *h, Transport **client, Side *c, const char *password) {
    TransportConfig hc = { .game = 7, .max_peers = 2, .password = "secret", .timeout = 3 };
    TransportConfig cc = { .game = 7, .password = password, .hello = "Ann", .hello_size = 4, .timeout = 3 };
    *host = Transport_Host(0, &hc);
    if (!*host) return false;
    *client = Transport_Join("127.0.0.1", Transport_Port(*host), &cc);
    for (int i = 0; i < 120 && *client && !c->connected && !c->disconnected; i++) frame(*host, h, *client, c);
    return c->connected == 1;
}

TEST(joins_talks_and_leaves) {
    Transport *host, *client;
    Side h = { 0 }, c = { 0 };
    CHECK(join(&host, &h, &client, &c, "secret"));
    CHECK_EQ_INT(h.connected, 1);
    CHECK(strcmp(h.hello, "Ann") == 0);
    CHECK(Transport_GetState(client) == TRANSPORT_CONNECTED);
    for (uint32_t i = 0; i < 100; i++) { send_number(client, 0, i, 4 + (int)i); send_number(host, 0, i, 10); }
    for (int i = 0; i < 30; i++) frame(host, &h, client, &c);
    CHECK_EQ_INT(h.messages, 100);
    CHECK_EQ_INT(c.messages, 100);
    CHECK_EQ_INT(h.wrong + c.wrong, 0);
    CHECK_EQ_INT(Transport_PeerStats(host, 0).queued, 0);
    CHECK(Transport_PeerStats(host, 0).ping < 0.05f);
    CHECK(!Transport_Send(host, 1, "x", 1));                    // nobody there
    Transport_Stop(client, NULL);
    for (int i = 0; i < 5; i++) { TransportCallbacks cb = calls(&h); Transport_Poll(host, now += 0.02, &cb); }
    CHECK_EQ_INT(h.disconnected, 1);
    CHECK(strcmp(h.reason, "It left") == 0);
    Transport_Stop(host, NULL);
}

TEST(refusals_say_why) {
    Transport *host, *client;
    Side h = { 0 }, c = { 0 };
    CHECK(!join(&host, &h, &client, &c, "wrong"));
    CHECK(strcmp(c.reason, "Wrong password") == 0);
    Transport_Stop(client, NULL); Transport_Stop(host, NULL);

    h = c = (Side){ 0 };
    h.refuse = true;
    CHECK(!join(&host, &h, &client, &c, "secret"));
    CHECK(strcmp(c.reason, "Not today") == 0);
    CHECK_EQ_INT(h.connected, 0);
    Transport_Stop(client, NULL);

    c = (Side){ 0 };
    TransportConfig other = { .game = 8 };                      // another game
    client = Transport_Join("127.0.0.1", Transport_Port(host), &other);
    for (int i = 0; i < 60 && !c.disconnected; i++) frame(host, &h, client, &c);
    CHECK(strstr(c.reason, "another game") != NULL);
    Transport_Stop(client, NULL);

    // Nobody there at all
    uint16_t port = Transport_Port(host);
    Transport_Stop(host, NULL);
    c = (Side){ 0 };
    client = Transport_Join("127.0.0.1", port, &other);
    for (int i = 0; i < 700 && !c.disconnected; i++) frame(NULL, &h, client, &c);
    CHECK_EQ_INT(c.disconnected, 1);
    CHECK(Transport_GetState(client) == TRANSPORT_CLOSED);
    Transport_Stop(client, NULL);
}

TEST(the_game_is_full) {
    Side h = { 0 }, c[3] = { { 0 } };
    Transport *client[3];
    TransportConfig config = { .game = 7, .max_peers = 2 };
    Transport *host = Transport_Host(0, &config);
    for (int k = 0; k < 3; k++) {
        client[k] = Transport_Join("127.0.0.1", Transport_Port(host), &config);
        for (int i = 0; i < 60 && !c[k].connected && !c[k].disconnected; i++) frame(host, &h, client[k], &c[k]);
    }
    CHECK(c[0].connected && c[1].connected && !c[2].connected);
    CHECK(strcmp(c[2].reason, "The game is full") == 0);
    for (int k = 0; k < 3; k++) Transport_Stop(client[k], NULL);
    Transport_Stop(host, NULL);
}

TEST(everything_arrives_over_a_bad_network) {
    Transport *host, *client;
    Side h = { 0 }, c = { 0 };
    CHECK(join(&host, &h, &client, &c, "secret"));
    Transport_Simulate(client, 0.05f, 0.04f, 0.2f);             // 20 % lost each way, and out of order
    uint32_t to_host = 0, to_client = 0;
    int fast_sent = 0;
    for (int i = 0; i < 600; i++) {
        send_number(client, 0, to_host++, 4 + (i * 37) % 3000);
        send_number(host, 0, to_client++, 4 + (i * 53) % 900);
        if (Transport_SendFast(host, 0, "fast", 4)) fast_sent++;
        frame(host, &h, client, &c);
    }
    for (int i = 0; i < 1200 && (h.next < to_host || c.next < to_client); i++) frame(host, &h, client, &c);
    CHECK_EQ_INT(h.messages, 600);
    CHECK_EQ_INT(c.messages, 600);
    CHECK_EQ_INT(h.wrong + c.wrong, 0);
    CHECK(c.fast > fast_sent * 6 / 10 && c.fast < fast_sent);   // some lost, none twice
    TransportStats s = Transport_PeerStats(host, 0);
    printf("    ping %.0f ms, loss %.0f %%\n", s.ping * 1000, s.loss * 100);
    CHECK(s.ping > 0.08f && s.ping < 0.3f);
    CHECK(s.loss > 0.05f && s.loss < 0.5f);
    CHECK_EQ_INT(h.disconnected + c.disconnected, 0);
    Transport_Stop(client, NULL); Transport_Stop(host, NULL);
}

TEST(long_messages) {
    Transport *host, *client;
    Side h = { 0 }, c = { 0 };
    CHECK(join(&host, &h, &client, &c, "secret"));
    CHECK(send_number(host, 0, 0, TRANSPORT_MAX_MESSAGE));
    CHECK(!send_number(host, 0, 1, TRANSPORT_MAX_MESSAGE + 1));
    int frames = 0;
    for (; frames < 600 && !c.messages; frames++) frame(host, &h, client, &c);
    CHECK_EQ_INT(c.longest, TRANSPORT_MAX_MESSAGE);
    CHECK_EQ_INT(c.wrong, 0);
    printf("    1 MB in %d frames\n", frames);
    CHECK(frames < 300);
    Transport_Stop(client, NULL); Transport_Stop(host, NULL);
}

TEST(silence_ends_a_connection) {
    Transport *host, *client;
    Side h = { 0 }, c = { 0 };
    CHECK(join(&host, &h, &client, &c, "secret"));
    for (int i = 0; i < 400; i++) frame(host, &h, client, &c);  // idle for longer than the timeout is fine
    CHECK_EQ_INT(h.disconnected + c.disconnected, 0);
    TransportCallbacks cb = calls(&h);
    for (int i = 0; i < 240; i++) { Transport_Poll(host, now += 1.0 / 60, &cb); Transport_Flush(host, now); }
    CHECK_EQ_INT(h.disconnected, 1);
    CHECK(strcmp(h.reason, "The connection was lost") == 0);
    Transport_Stop(client, NULL); Transport_Stop(host, NULL);
}

TEST(kicked_with_a_reason) {
    Transport *host, *client;
    Side h = { 0 }, c = { 0 };
    CHECK(join(&host, &h, &client, &c, "secret"));
    Transport_Kick(host, 0, "Be nice");
    CHECK(!Transport_Send(host, 0, "x", 1));
    for (int i = 0; i < 10; i++) frame(host, &h, client, &c);
    CHECK_EQ_INT(c.disconnected, 1);
    CHECK(strcmp(c.reason, "Be nice") == 0);
    Transport_Stop(client, NULL); Transport_Stop(host, NULL);
}

TEST(found_on_the_network) {
    TransportConfig config = { .game = 7, .max_peers = 2 };
    Side h = { 0 }, s = { 0 };
    Transport *host = Transport_Host(0, &config), *searcher = Transport_Searcher(7), *other = Transport_Searcher(9);
    Transport_Search(searcher, Transport_Port(host));
    for (int i = 0; i < 10; i++) frame(host, &h, searcher, &s);
    CHECK_EQ_INT(s.found, 0);                                   // it did not say what it is: hidden
    Transport_SetInfo(host, "hello", 5);
    Transport_Search(searcher, Transport_Port(host));
    for (int i = 0; i < 10; i++) frame(host, &h, searcher, &s);
    CHECK(s.found >= 1);
    CHECK(s.address[0] != 0);
    s.found = 0;
    Transport_Search(other, Transport_Port(host));              // a search for another game
    for (int i = 0; i < 10; i++) frame(host, &h, other, &s);
    CHECK_EQ_INT(s.found, 0);
    Transport_Stop(searcher, NULL); Transport_Stop(other, NULL); Transport_Stop(host, NULL);
}

TEST(names_are_looked_up) {
    TransportConfig config = { .game = 7, .max_peers = 2 };
    Side h = { 0 }, c = { 0 };
    Transport *host = Transport_Host(0, &config);
    Transport *client = Transport_Join("localhost", Transport_Port(host), &config);
    for (int i = 0; i < 8000 && !c.connected && !c.disconnected; i++) {      // the look-up takes real time
        Transport_Poll(NULL, 0, NULL);
        frame(host, &h, client, &c);
        now -= 1.0 / 60 - 1.0 / 600;
        WaitTime(0.001);
    }
    CHECK(c.connected == 1 || c.disconnected == 1);
    Transport_Stop(client, NULL); Transport_Stop(host, NULL);
    CHECK(Transport_Join("", 1, &config) == NULL);
}

int main(void) {
    RUN(joins_talks_and_leaves);
    RUN(refusals_say_why);
    RUN(the_game_is_full);
    RUN(everything_arrives_over_a_bad_network);
    RUN(long_messages);
    RUN(silence_ends_a_connection);
    RUN(kicked_with_a_reason);
    RUN(found_on_the_network);
    RUN(names_are_looked_up);
    return TEST_RESULT();
}
