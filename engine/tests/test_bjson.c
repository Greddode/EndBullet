// The binary JSON form: exact round trips of any tree, and damaged input refused cleanly.
#include "test.h"
#include "engine/bjson.h"
#include "cJSON.h"
#include <float.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

uint32_t Pack_Crc32(uint32_t crc, const void *data, size_t size);   // engine-internal (pack.c)

static bool same_numbers_exactly(const cJSON *a, const cJSON *b) {
    if ((a->type & 0xFF) != (b->type & 0xFF)) return false;
    if (cJSON_IsNumber(a) && memcmp(&a->valuedouble, &b->valuedouble, sizeof(double)) != 0) return false;
    if ((a->string == NULL) != (b->string == NULL)) return false;
    if (a->string && strcmp(a->string, b->string) != 0) return false;
    if ((cJSON_IsString(a) || cJSON_IsRaw(a)) && strcmp(a->valuestring, b->valuestring) != 0) return false;
    const cJSON *x = a->child, *y = b->child;
    for (; x && y; x = x->next, y = y->next)
        if (!same_numbers_exactly(x, y)) return false;
    return x == NULL && y == NULL;
}

static cJSON *round_trip(const cJSON *j, size_t *size) {
    size_t n = 0;
    void *bin = BinaryJson_Encode(j, &n);
    CHECK(bin != NULL);
    CHECK(BinaryJson_Is(bin, n));
    cJSON *back = BinaryJson_Decode(bin, n);
    if (size) *size = n;
    BinaryJson_Free(bin);
    return back;
}

TEST(documents_round_trip) {
    const char *docs[] = {
        "{}", "[]", "null", "true", "false", "0", "-0", "1", "-1", "42", "1e300", "-1e-300",
        "9007199254740992", "-9007199254740992", "9007199254740993", "1.5", "0.1", "3.14159265358979",
        "123456789012", "-2147483649", "\"\"", "\"plain\"",
        "\"caf\\u00e9 \\u65e5\\u672c\\u8a9e \\ud83d\\ude00 tab\\t nl\\n quote\\\" back\\\\\"",
        "[[], {}, [[]], {\"a\": {}}]",
        "{\"a\": 1, \"b\": [1, 2, {\"a\": 2, \"c\": null}], \"c\": \"x\", \"\": \"empty key\"}",
        "{\"dup\": 1, \"dup\": 2}",
        ("{\"format\": 1, \"entities\": [{\"id\": 1, \"components\": {\"Transform\": {\"position\": [0.5, 2, -3.25],"
        " \"rotation\": [0, 0, 0, 1], \"scale\": [1, 1, 1]}, \"Name\": {\"text\": \"Rock\"}}, \"parent\": 0}]}"),   // one string, split over two lines
    };
    for (size_t i = 0; i < sizeof docs / sizeof *docs; i++) {
        cJSON *j = cJSON_Parse(docs[i]);
        CHECK(j != NULL);
        if (!j) continue;
        cJSON *back = round_trip(j, NULL);
        // (cJSON_Compare finds members by name, so it cannot tell a repeated key apart)
        if (!strstr(docs[i], "dup")) CHECK(back && cJSON_Compare(j, back, true));
        CHECK(back && same_numbers_exactly(j, back));
        if (!(back && same_numbers_exactly(j, back))) printf("    doc %zu: %s\n", i, docs[i]);
        cJSON_Delete(back);
        cJSON_Delete(j);
    }
}

TEST(numbers_keep_their_bits) {
    double values[] = { 0.0, -0.0, 1.0, -1.0, 0.1, 1.0 / 3.0, 3.4028234663852886e38, 1.17549435e-38, 5e-324,
                        DBL_MAX, -DBL_MAX, 9007199254740991.0, 9007199254740993.0, 1e16, 4294967296.0,
                        -4294967297.0, 2.5f, 0.15625, 1e-7, 16777217.0 };
    cJSON *a = cJSON_CreateArray();
    for (size_t i = 0; i < sizeof values / sizeof *values; i++) cJSON_AddItemToArray(a, cJSON_CreateNumber(values[i]));
    cJSON *back = round_trip(a, NULL);
    CHECK(back && same_numbers_exactly(a, back));
    for (int i = 0; back && i < cJSON_GetArraySize(back); i++)
        CHECK(cJSON_GetArrayItem(back, i)->valueint == cJSON_GetArrayItem(a, i)->valueint);
    cJSON_Delete(back);
    cJSON_Delete(a);
}

TEST(raw_and_deep) {
    cJSON *o = cJSON_CreateObject();
    cJSON_AddItemToObject(o, "raw", cJSON_CreateRaw("{\"x\":1}"));
    cJSON *back = round_trip(o, NULL);
    CHECK(back && cJSON_IsRaw(cJSON_GetObjectItem(back, "raw")));
    cJSON_Delete(back);
    cJSON_Delete(o);

    cJSON *root = cJSON_CreateArray(), *cur = root;           // 900 levels: allowed
    for (int i = 0; i < 900; i++) { cJSON *n = cJSON_CreateArray(); cJSON_AddItemToArray(cur, n); cur = n; }
    back = round_trip(root, NULL);
    CHECK(back && cJSON_Compare(root, back, true));
    cJSON_Delete(back);
    for (int i = 0; i < 200; i++) { cJSON *n = cJSON_CreateArray(); cJSON_AddItemToArray(cur, n); cur = n; }
    CHECK(BinaryJson_Encode(root, NULL) == NULL);                  // 1100 levels: refused
    cJSON_Delete(root);
}

// A pseudo-random tree
static uint32_t rng = 12345;
static uint32_t rnd(void) { rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5; return rng; }

static cJSON *random_tree(int depth) {
    int kind = (int)(rnd() % (depth > 5 ? 6 : 8));
    switch (kind) {
    case 0: return cJSON_CreateNull();
    case 1: return cJSON_CreateBool(rnd() & 1);
    case 2: return cJSON_CreateNumber((double)(int32_t)rnd());
    case 3: return cJSON_CreateNumber((double)rnd() / 7.0 - 1e5);
    case 4: return cJSON_CreateNumber((float)((double)rnd() / 1000.0));
    case 5: {
        char s[32];
        int n = (int)(rnd() % 20);
        for (int i = 0; i < n; i++) s[i] = (char)('a' + rnd() % 26);
        s[n] = 0;
        return cJSON_CreateString(s);
    }
    case 6: {
        cJSON *a = cJSON_CreateArray();
        int n = (int)(rnd() % 6);
        for (int i = 0; i < n; i++) cJSON_AddItemToArray(a, random_tree(depth + 1));
        return a;
    }
    default: {
        cJSON *o = cJSON_CreateObject();
        int n = (int)(rnd() % 6);
        for (int i = 0; i < n; i++) {
            char k[8];
            snprintf(k, sizeof k, "k%u", rnd() % 10);
            cJSON_AddItemToObject(o, k, random_tree(depth + 1));
        }
        return o;
    }
    }
}

TEST(random_trees_round_trip) {
    for (int t = 0; t < 300; t++) {
        cJSON *j = random_tree(0);
        cJSON *back = round_trip(j, NULL);
        CHECK(back && same_numbers_exactly(j, back));
        cJSON_Delete(back);
        cJSON_Delete(j);
    }
}

// Every truncation and many corruptions of real encodings: NULL or a valid tree, never a
// crash (the address sanitizer build checks the "never reads outside" part).
TEST(damaged_input) {
    cJSON *j = cJSON_Parse("{\"name\":\"Rock\",\"list\":[1,2.5,-3,\"\\u00e9\",{\"a\":[]},true,null],\"n\":1e100}");
    size_t n = 0;
    unsigned char *bin = BinaryJson_Encode(j, &n);
    CHECK(bin && n > BINARY_JSON_HEADER);
    unsigned char *copy = malloc(n);
    for (size_t cut = 0; cut < n; cut++) {
        memcpy(copy, bin, cut);
        CHECK(BinaryJson_Decode(copy, cut) == NULL);
    }
    int survived = 0;
    for (size_t at = 0; at < n; at++)
        for (int bit = 0; bit < 8; bit++) {
            memcpy(copy, bin, n);
            copy[at] ^= (unsigned char)(1u << bit);
            cJSON *d = BinaryJson_Decode(copy, n);
            if (d) survived++;
            cJSON_Delete(d);
        }
    CHECK_EQ_INT(survived, 0);                                  // the CRC catches every one

    // Body changed and the CRC fixed up to match: the structure checks alone must hold.
    unsigned char *big = malloc(n + 64);
    for (int t = 0; t < 20000; t++) {
        size_t len = n;
        memcpy(big, bin, n);
        int edits = 1 + (int)(rnd() % 4);
        for (int e = 0; e < edits; e++) big[BINARY_JSON_HEADER + rnd() % (n - BINARY_JSON_HEADER)] = (unsigned char)rnd();
        if (rnd() % 4 == 0) len = BINARY_JSON_HEADER + rnd() % (n - BINARY_JSON_HEADER + 1);
        big[8] = (unsigned char)(len - BINARY_JSON_HEADER); big[9] = big[10] = big[11] = 0;
        uint32_t c = Pack_Crc32(0, big + BINARY_JSON_HEADER, len - BINARY_JSON_HEADER);
        big[12] = (unsigned char)c; big[13] = (unsigned char)(c >> 8); big[14] = (unsigned char)(c >> 16); big[15] = (unsigned char)(c >> 24);
        cJSON_Delete(BinaryJson_Decode(big, len));
    }
    // Absurd counts and lengths
    unsigned char evil[] = { 'L', 'B', 'J', 'S', 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
                             0x00, 0x07, 0xFF, 0xFF, 0xFF, 0xFF, 0x0F };
    evil[8] = sizeof evil - BINARY_JSON_HEADER;
    uint32_t c = 0;
    { extern uint32_t Pack_Crc32(uint32_t, const void *, size_t); c = Pack_Crc32(0, evil + 16, sizeof evil - 16); }
    evil[12] = (unsigned char)c; evil[13] = (unsigned char)(c >> 8); evil[14] = (unsigned char)(c >> 16); evil[15] = (unsigned char)(c >> 24);
    CHECK(BinaryJson_Decode(evil, sizeof evil) == NULL);

    CHECK(BinaryJson_Decode(NULL, 0) == NULL);
    CHECK(BinaryJson_Decode("EBJS", 4) == NULL);
    CHECK(!BinaryJson_Is("{\"a\":1}", 7));
    cJSON *text = BinaryJson_Parse("\xEF\xBB\xBF{\"a\":1}", 10);    // text, with a UTF-8 mark
    CHECK(text && cJSON_GetObjectItem(text, "a")->valueint == 1);
    cJSON_Delete(text);
    cJSON *viabin = BinaryJson_Parse(bin, n);
    CHECK(viabin && cJSON_Compare(viabin, j, true));
    cJSON_Delete(viabin);
    free(big);
    free(copy);
    BinaryJson_Free(bin);
    cJSON_Delete(j);
}

TEST(smaller_than_text) {
    cJSON *scene = cJSON_CreateObject();
    cJSON *ents = cJSON_AddArrayToObject(scene, "entities");
    for (int i = 0; i < 200; i++) {
        cJSON *e = cJSON_CreateObject();
        cJSON_AddNumberToObject(e, "id", i + 1);
        cJSON *t = cJSON_AddObjectToObject(e, "Transform");
        float pos[3] = { i * 0.5f, 1.25f, -i * 2.0f };
        cJSON_AddItemToObject(t, "position", cJSON_CreateFloatArray(pos, 3));
        cJSON_AddItemToArray(ents, e);
    }
    size_t bn = 0;
    void *bin = BinaryJson_Encode(scene, &bn);
    char *text = cJSON_Print(scene);
    CHECK(bin && text && bn < strlen(text) / 2);
    BinaryJson_Free(bin);
    cJSON_free(text);
    cJSON_Delete(scene);
}

int main(void) {
    RUN(documents_round_trip);
    RUN(numbers_keep_their_bits);
    RUN(raw_and_deep);
    RUN(random_trees_round_trip);
    RUN(damaged_input);
    RUN(smaller_than_text);
    return TEST_RESULT();
}
