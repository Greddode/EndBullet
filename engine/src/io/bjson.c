#include "engine/bjson.h"
#include "engine/pack.h"
#include "cJSON.h"
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

enum { T_NULL, T_FALSE, T_TRUE, T_INT, T_F32, T_F64, T_STRING, T_ARRAY, T_OBJECT, T_RAW };

#define MAX_DEPTH  1000                       // as cJSON's own nesting limit
#define MAX_BODY   ((size_t)1 << 31)

// ---------- Output buffer ----------

typedef struct { unsigned char *buf; size_t len, cap; bool ok; } Out;

static void out_bytes(Out *o, const void *p, size_t n) {
    if (!o->ok) return;
    if (o->len + n > o->cap) {
        size_t cap = o->cap ? o->cap : 256;
        while (cap < o->len + n) cap *= 2;
        unsigned char *b = realloc(o->buf, cap);
        if (!b) { o->ok = false; return; }
        o->buf = b;
        o->cap = cap;
    }
    if (n) memcpy(o->buf + o->len, p, n);
    o->len += n;
}

static void out_u8(Out *o, unsigned v) { unsigned char b = (unsigned char)v; out_bytes(o, &b, 1); }

static void out_varint(Out *o, uint64_t v) {
    unsigned char b[10];
    int n = 0;
    do { b[n] = (unsigned char)(v & 0x7F); v >>= 7; if (v) b[n] |= 0x80; n++; } while (v);
    out_bytes(o, b, (size_t)n);
}

static void out_le(Out *o, uint64_t v, int n) {
    unsigned char b[8];
    for (int i = 0; i < n; i++) b[i] = (unsigned char)(v >> (8 * i));
    out_bytes(o, b, (size_t)n);
}

static void put_le32(unsigned char *p, uint32_t v) {
    p[0] = (unsigned char)v; p[1] = (unsigned char)(v >> 8); p[2] = (unsigned char)(v >> 16); p[3] = (unsigned char)(v >> 24);
}

static uint32_t get_le32(const unsigned char *p) {
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

// ---------- Key table (encoding) ----------

typedef struct {
    const char **keys;        // by index, first seen first (pointers into the tree)
    int count, cap;
    int *slots;               // hash -> index + 1 (0 = empty)
    int nslots;
    bool ok;
} Keys;

static uint32_t hash_str(const char *s) {
    uint32_t h = 2166136261u;
    for (; *s; s++) h = (h ^ (unsigned char)*s) * 16777619u;
    return h;
}

static int keys_find(const Keys *k, const char *s, int *slot) {
    if (!k->nslots) { *slot = -1; return -1; }
    int i = (int)(hash_str(s) & (uint32_t)(k->nslots - 1));
    while (k->slots[i]) {
        if (strcmp(k->keys[k->slots[i] - 1], s) == 0) { *slot = i; return k->slots[i] - 1; }
        i = (i + 1) & (k->nslots - 1);
    }
    *slot = i;
    return -1;
}

static int keys_add(Keys *k, const char *s) {
    int slot, found = keys_find(k, s, &slot);
    if (found >= 0) return found;
    if ((k->count + 1) * 2 > k->nslots) {                // keep the table at most half full
        int n = k->nslots ? k->nslots * 2 : 64;
        int *slots = calloc((size_t)n, sizeof *slots);
        if (!slots) { k->ok = false; return -1; }
        free(k->slots);
        k->slots = slots;
        k->nslots = n;
        for (int i = 0; i < k->count; i++) {
            int j = (int)(hash_str(k->keys[i]) & (uint32_t)(n - 1));
            while (slots[j]) j = (j + 1) & (n - 1);
            slots[j] = i + 1;
        }
        keys_find(k, s, &slot);
    }
    if (k->count == k->cap) {
        int cap = k->cap ? k->cap * 2 : 32;
        const char **keys = realloc((void *)k->keys, sizeof *keys * (size_t)cap);
        if (!keys) { k->ok = false; return -1; }
        k->keys = keys;
        k->cap = cap;
    }
    k->keys[k->count] = s;
    k->slots[slot] = k->count + 1;
    return k->count++;
}

static bool collect_keys(Keys *k, const cJSON *v, int depth) {
    if (depth > MAX_DEPTH) return false;
    if (cJSON_IsObject(v)) {
        for (const cJSON *c = v->child; c; c = c->next) {
            if (!c->string || keys_add(k, c->string) < 0 || !collect_keys(k, c, depth + 1)) return false;
        }
    } else if (cJSON_IsArray(v)) {
        for (const cJSON *c = v->child; c; c = c->next)
            if (!collect_keys(k, c, depth + 1)) return false;
    }
    return k->ok;
}

// ---------- Encoding ----------

static size_t count_children(const cJSON *v) {
    size_t n = 0;
    for (const cJSON *c = v->child; c; c = c->next) n++;
    return n;
}

static bool encode_value(Out *o, const Keys *k, const cJSON *v, int depth) {
    if (depth > MAX_DEPTH) return false;
    switch (v->type & 0xFF) {
    case cJSON_NULL:  out_u8(o, T_NULL); break;
    case cJSON_False: out_u8(o, T_FALSE); break;
    case cJSON_True:  out_u8(o, T_TRUE); break;
    case cJSON_Number: {
        double d = v->valuedouble;
        if (isfinite(d) && d == floor(d) && fabs(d) <= 9007199254740992.0 && !(d == 0 && signbit(d))) {
            int64_t i = (int64_t)d;
            out_u8(o, T_INT);
            out_varint(o, ((uint64_t)i << 1) ^ (uint64_t)(i >> 63));       // zig-zag
        } else if (!isnan(d) && (double)(float)d == d) {
            float f = (float)d;
            uint32_t u; memcpy(&u, &f, 4);
            out_u8(o, T_F32);
            out_le(o, u, 4);
        } else {
            uint64_t u; memcpy(&u, &d, 8);
            out_u8(o, T_F64);
            out_le(o, u, 8);
        }
        break;
    }
    case cJSON_String:
    case cJSON_Raw: {
        const char *s = v->valuestring ? v->valuestring : "";
        size_t n = strlen(s);
        out_u8(o, (v->type & 0xFF) == cJSON_String ? T_STRING : T_RAW);
        out_varint(o, n);
        out_bytes(o, s, n);
        break;
    }
    case cJSON_Array:
        out_u8(o, T_ARRAY);
        out_varint(o, count_children(v));
        for (const cJSON *c = v->child; c; c = c->next)
            if (!encode_value(o, k, c, depth + 1)) return false;
        break;
    case cJSON_Object:
        out_u8(o, T_OBJECT);
        out_varint(o, count_children(v));
        for (const cJSON *c = v->child; c; c = c->next) {
            int slot, idx = keys_find(k, c->string, &slot);
            if (idx < 0) return false;
            out_varint(o, (uint64_t)idx);
            if (!encode_value(o, k, c, depth + 1)) return false;
        }
        break;
    default:
        return false;                                     // cJSON_Invalid
    }
    return o->ok;
}

void *BinaryJson_Encode(const cJSON *json, size_t *out_size) {
    if (out_size) *out_size = 0;
    if (!json) return NULL;
    Keys k = { .ok = true };
    Out o = { .ok = true };
    unsigned char header[BINARY_JSON_HEADER] = { 0 };
    bool ok = collect_keys(&k, json, 0);
    if (ok) {
        out_bytes(&o, header, sizeof header);                // filled in below
        out_varint(&o, (uint64_t)k.count);
        for (int i = 0; i < k.count; i++) {
            size_t n = strlen(k.keys[i]);
            out_varint(&o, n);
            out_bytes(&o, k.keys[i], n);
        }
        ok = encode_value(&o, &k, json, 0) && o.ok && o.len - BINARY_JSON_HEADER < MAX_BODY;
    }
    free((void *)k.keys);
    free(k.slots);
    if (!ok) { free(o.buf); return NULL; }
    size_t body = o.len - BINARY_JSON_HEADER;
    memcpy(o.buf, BINARY_JSON_MAGIC, 4);
    o.buf[4] = BINARY_JSON_VERSION;
    o.buf[5] = o.buf[6] = o.buf[7] = 0;
    put_le32(o.buf + 8, (uint32_t)body);
    put_le32(o.buf + 12, Pack_Crc32(0, o.buf + BINARY_JSON_HEADER, body));
    if (out_size) *out_size = o.len;
    return o.buf;
}

void BinaryJson_Free(void *data) { free(data); }

// ---------- Decoding ----------

typedef struct {
    const unsigned char *p, *end;
    char **keys;
    uint64_t key_count;
    bool ok;
} In;

static unsigned in_u8(In *in) {
    if (!in->ok || in->p >= in->end) { in->ok = false; return 0; }
    return *in->p++;
}

static uint64_t in_varint(In *in) {
    uint64_t v = 0;
    for (int i = 0; i < 10; i++) {
        unsigned b = in_u8(in);
        if (!in->ok) return 0;
        if (i == 9 && b > 1) { in->ok = false; return 0; }   // more than 64 bits
        v |= (uint64_t)(b & 0x7F) << (7 * i);
        if (!(b & 0x80)) return v;
    }
    in->ok = false;
    return 0;
}

static uint64_t in_le(In *in, int n) {
    if (!in->ok || in->end - in->p < n) { in->ok = false; return 0; }
    uint64_t v = 0;
    for (int i = 0; i < n; i++) v |= (uint64_t)in->p[i] << (8 * i);
    in->p += n;
    return v;
}

static size_t in_left(const In *in) { return (size_t)(in->end - in->p); }

// A string of n bytes as a new C string (no zero bytes allowed inside).
static char *in_string(In *in) {
    uint64_t n = in_varint(in);
    if (!in->ok || n > in_left(in) || memchr(in->p, 0, (size_t)n)) { in->ok = false; return NULL; }
    char *s = malloc((size_t)n + 1);
    if (!s) { in->ok = false; return NULL; }
    memcpy(s, in->p, (size_t)n);
    s[n] = '\0';
    in->p += n;
    return s;
}

static cJSON *decode_value(In *in, int depth) {
    if (depth > MAX_DEPTH) { in->ok = false; return NULL; }
    unsigned tag = in_u8(in);
    if (!in->ok) return NULL;
    cJSON *v = NULL;
    switch (tag) {
    case T_NULL:  return cJSON_CreateNull();
    case T_FALSE: return cJSON_CreateFalse();
    case T_TRUE:  return cJSON_CreateTrue();
    case T_INT: {
        uint64_t z = in_varint(in);
        int64_t i = (int64_t)(z >> 1) ^ -(int64_t)(z & 1);
        if (!in->ok || i > 9007199254740992LL || i < -9007199254740992LL) { in->ok = false; return NULL; }
        return cJSON_CreateNumber((double)i);
    }
    case T_F32: {
        uint32_t u = (uint32_t)in_le(in, 4);
        float f; memcpy(&f, &u, 4);
        return in->ok ? cJSON_CreateNumber((double)f) : NULL;
    }
    case T_F64: {
        uint64_t u = in_le(in, 8);
        double d; memcpy(&d, &u, 8);
        return in->ok ? cJSON_CreateNumber(d) : NULL;
    }
    case T_STRING:
    case T_RAW: {
        char *s = in_string(in);
        if (!s) return NULL;
        v = tag == T_STRING ? cJSON_CreateString(s) : cJSON_CreateRaw(s);
        free(s);
        return v;
    }
    case T_ARRAY:
    case T_OBJECT: {
        uint64_t n = in_varint(in);
        // every element takes at least one byte (two for a member), so a count past what is
        // left is damage, not a reason to loop for a long time
        if (!in->ok || n > in_left(in)) { in->ok = false; return NULL; }
        v = tag == T_ARRAY ? cJSON_CreateArray() : cJSON_CreateObject();
        if (!v) { in->ok = false; return NULL; }
        for (uint64_t i = 0; i < n && in->ok; i++) {
            uint64_t key = 0;
            if (tag == T_OBJECT) {
                key = in_varint(in);
                if (!in->ok || key >= in->key_count) { in->ok = false; break; }
            }
            cJSON *c = decode_value(in, depth + 1);
            if (!c) { in->ok = false; break; }
            bool added = tag == T_ARRAY ? cJSON_AddItemToArray(v, c) : cJSON_AddItemToObject(v, in->keys[key], c);
            if (!added) { cJSON_Delete(c); in->ok = false; }
        }
        if (!in->ok) { cJSON_Delete(v); return NULL; }
        return v;
    }
    default:
        in->ok = false;
        return NULL;
    }
}

bool BinaryJson_Is(const void *data, size_t size) {
    return data && size >= 4 && memcmp(data, BINARY_JSON_MAGIC, 4) == 0;
}

cJSON *BinaryJson_Decode(const void *data, size_t size) {
    const unsigned char *b = data;
    if (!BinaryJson_Is(data, size) || size < BINARY_JSON_HEADER) return NULL;
    if (b[4] != BINARY_JSON_VERSION || b[5] || b[6] || b[7]) return NULL;
    uint32_t body = get_le32(b + 8);
    if ((size_t)body != size - BINARY_JSON_HEADER) return NULL;
    if (Pack_Crc32(0, b + BINARY_JSON_HEADER, body) != get_le32(b + 12)) return NULL;

    In in = { b + BINARY_JSON_HEADER, b + size, NULL, 0, true };
    in.key_count = in_varint(&in);
    if (!in.ok || in.key_count > in_left(&in)) return NULL;
    in.keys = calloc(in.key_count ? (size_t)in.key_count : 1, sizeof *in.keys);
    if (!in.keys) return NULL;
    for (uint64_t i = 0; i < in.key_count && in.ok; i++) in.keys[i] = in_string(&in);
    cJSON *root = in.ok ? decode_value(&in, 0) : NULL;
    if (root && (!in.ok || in.p != in.end)) { cJSON_Delete(root); root = NULL; }
    for (uint64_t i = 0; i < in.key_count; i++) free(in.keys[i]);
    free(in.keys);
    return root;
}

cJSON *BinaryJson_Parse(const void *data, size_t size) {
    if (!data) return NULL;
    if (BinaryJson_Is(data, size)) return BinaryJson_Decode(data, size);
    const char *t = data;
    if (size >= 3 && memcmp(t, "\xEF\xBB\xBF", 3) == 0) { t += 3; size -= 3; }
    return cJSON_ParseWithLength(t, size);
}
