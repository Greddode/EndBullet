#include "scripting/save_lua.h"
#include "engine/script.h"
#include "engine/savefile.h"
#include "engine/bytes.h"
#include "engine/crash.h"
#include "engine/log.h"
#include <raylib.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_DEPTH   32
#define FIRST_BYTES (8 * 1024 * 1024)
#define MAX_BYTES   (512 * 1024 * 1024)
#define SLOT_MAX    64
#define TOO_BIG     "it is too big to save"

enum { T_NIL, T_FALSE, T_TRUE, T_INT, T_NUM, T_STR, T_TABLE, T_END };
#define FORMAT 1

typedef struct { ByteWriter *w; char *err; int err_size; int depth; } Enc;

static void put_i64(ByteWriter *w, int64_t v) { Bytes_PutU32(w, (uint32_t)(uint64_t)v); Bytes_PutU32(w, (uint32_t)((uint64_t)v >> 32)); }
static int64_t get_i64(ByteReader *r) { uint32_t lo = Bytes_U32(r); uint32_t hi = Bytes_U32(r); return (int64_t)(((uint64_t)hi << 32) | lo); }

static bool enc_value(lua_State *L, int idx, Enc *e) {
    idx = lua_absindex(L, idx);
    ByteWriter *w = e->w;
    switch (lua_type(L, idx)) {
    case LUA_TNIL: Bytes_PutU8(w, T_NIL); return true;
    case LUA_TBOOLEAN: Bytes_PutU8(w, lua_toboolean(L, idx) ? T_TRUE : T_FALSE); return true;
    case LUA_TNUMBER:
        if (lua_isinteger(L, idx)) { Bytes_PutU8(w, T_INT); put_i64(w, lua_tointeger(L, idx)); }
        else { double d = lua_tonumber(L, idx); int64_t b; memcpy(&b, &d, 8); Bytes_PutU8(w, T_NUM); put_i64(w, b); }
        return w->ok;
    case LUA_TSTRING: {
        size_t n; const char *s = lua_tolstring(L, idx, &n);
        Bytes_PutU8(w, T_STR); Bytes_PutU32(w, (uint32_t)n); Bytes_PutBytes(w, s, (int)n);
        return w->ok;
    }
    case LUA_TTABLE:
        if (++e->depth > MAX_DEPTH) { snprintf(e->err, (size_t)e->err_size, "the table is nested too deeply (or refers to itself)"); return false; }
        Bytes_PutU8(w, T_TABLE);
        lua_pushnil(L);
        while (lua_next(L, idx)) {
            int kt = lua_type(L, -2);
            if (kt != LUA_TSTRING && kt != LUA_TNUMBER && kt != LUA_TBOOLEAN) {
                snprintf(e->err, (size_t)e->err_size, "a table key is a %s, which cannot be saved", luaL_typename(L, -2));
                lua_pop(L, 2); return false;
            }
            if (!enc_value(L, -2, e) || !enc_value(L, -1, e)) { lua_pop(L, 2); return false; }
            lua_pop(L, 1);
        }
        Bytes_PutU8(w, T_END);
        e->depth--;
        return w->ok;
    default:
        snprintf(e->err, (size_t)e->err_size, "a %s cannot be saved", luaL_typename(L, idx));
        return false;
    }
}

int SaveLua_Encode(lua_State *L, int idx, uint8_t *out, int cap, char *err, int err_size) {
    ByteWriter w = Bytes_Writer(out, cap);
    Enc e = { &w, err, err_size, 0 };
    if (err_size) err[0] = 0;
    if (!enc_value(L, idx, &e)) {
        if (err_size && !err[0]) snprintf(err, (size_t)err_size, "%s", TOO_BIG);
        return -1;
    }
    return w.len;
}

static bool dec_value(lua_State *L, ByteReader *r, int depth, int *end_marker) {
    if (depth > MAX_DEPTH || !lua_checkstack(L, 4)) return false;
    int t = Bytes_U8(r);
    if (!r->ok) return false;
    switch (t) {
    case T_NIL: lua_pushnil(L); return true;
    case T_FALSE: lua_pushboolean(L, 0); return true;
    case T_TRUE: lua_pushboolean(L, 1); return true;
    case T_INT: lua_pushinteger(L, (lua_Integer)get_i64(r)); return r->ok;
    case T_NUM: { int64_t b = get_i64(r); double d; memcpy(&d, &b, 8); lua_pushnumber(L, d); return r->ok; }
    case T_STR: {
        uint32_t n = Bytes_U32(r);
        if (!r->ok || n > (uint32_t)(r->len - r->pos)) return false;
        lua_pushlstring(L, (const char *)r->buf + r->pos, n);
        r->pos += (int)n;
        return true;
    }
    case T_TABLE:
        lua_newtable(L);
        for (;;) {
            if (r->pos < r->len && r->buf[r->pos] == T_END) { r->pos++; return true; }
            if (!dec_value(L, r, depth + 1, end_marker)) return false;      // key
            if (!dec_value(L, r, depth + 1, end_marker)) return false;      // value
            if (lua_isnil(L, -2)) return false;
            lua_rawset(L, -3);
        }
    default: return false;
    }
}

bool SaveLua_Decode(lua_State *L, const uint8_t *data, int len) {
    ByteReader r = Bytes_Reader(data, len);
    int top = lua_gettop(L), dummy = 0;
    if (!dec_value(L, &r, 0, &dummy) || r.pos != r.len) { lua_settop(L, top); return false; }
    return true;
}

// ---------- The Save table ----------

static char saves_dir[512];

static const char *slot_path(lua_State *L, int idx) {
    static char path[640];
    const char *slot = luaL_checkstring(L, idx);
    size_t n = strlen(slot);
    if (n == 0 || n > SLOT_MAX) luaL_error(L, "Save: a slot name is 1 to %d characters", SLOT_MAX);
    for (size_t i = 0; i < n; i++) {
        char c = slot[i];
        if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
            luaL_error(L, "Save: a slot name uses letters, digits, _ and - only (got \"%s\")", slot);
    }
    snprintf(path, sizeof path, "%s/%s.sav", saves_dir, slot);
    return path;
}

// Save.write(slot, table) -> true, or false and a message
static int l_write(lua_State *L) {
    const char *path = slot_path(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    char err[200];
    uint8_t *buf = NULL;
    int n = -1;
    for (size_t size = FIRST_BYTES; n < 0 && size <= MAX_BYTES; size *= 4) {      // (a game with whole levels in it can be big)
        free(buf);
        buf = malloc(size);
        n = buf ? SaveLua_Encode(L, 2, buf, (int)size, err, sizeof err) : -1;
        if (!buf || (n < 0 && strcmp(err, TOO_BIG) != 0)) break;
    }
    if (!buf) snprintf(err, sizeof err, "out of memory");
    bool ok = false;
    if (n >= 0 && SaveFile_MakeFolder(saves_dir)) {
        SaveFile *sf = SaveFile_Create();
        ByteWriter *m = SaveFile_BeginSection(sf, "META", 16);
        Bytes_PutU32(m, FORMAT);
        SaveFile_EndSection(sf);
        ByteWriter *d = SaveFile_BeginSection(sf, "LUAD", n + 8);
        Bytes_PutBytes(d, buf, n);
        ok = SaveFile_EndSection(sf) && SaveFile_Write(sf, path);
        SaveFile_Free(sf);
        if (!ok) snprintf(err, sizeof err, "could not write %s", path);
    }
    free(buf);
    lua_pushboolean(L, ok);
    if (ok) return 1;
    Log_Error("Save.write: %s", err);
    lua_pushstring(L, err);
    return 2;
}

// Save.read(slot) -> the table, or nil
static int l_read(lua_State *L) {
    SaveFile *sf = SaveFile_Load(slot_path(L, 1));
    if (!sf) { lua_pushnil(L); return 1; }
    ByteReader r, meta;
    bool ok = SaveFile_Find(sf, "META", &meta) && Bytes_U32(&meta) <= FORMAT && SaveFile_Find(sf, "LUAD", &r)
              && SaveLua_Decode(L, r.buf + r.pos, r.len - r.pos);
    SaveFile_Free(sf);
    if (!ok) { Log_Error("Save.read: the slot is damaged"); lua_pushnil(L); }
    return 1;
}

static int l_exists(lua_State *L) { lua_pushboolean(L, FileExists(slot_path(L, 1))); return 1; }

static int l_delete(lua_State *L) {
    const char *p = slot_path(L, 1);
    char bak[700];
    snprintf(bak, sizeof bak, "%s.bak", p);
    bool gone = FileExists(p) && remove(p) == 0;
    if (FileExists(bak)) remove(bak);
    lua_pushboolean(L, gone);
    return 1;
}

static int cmp_names(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static int l_list(lua_State *L) {
    lua_newtable(L);
    if (!DirectoryExists(saves_dir)) return 1;
    FilePathList files = LoadDirectoryFilesEx(saves_dir, ".sav", false);
    char **names = files.count ? calloc(files.count, sizeof *names) : NULL;
    int n = 0;
    for (unsigned i = 0; names && i < files.count; i++) {
        const char *nm = GetFileNameWithoutExt(files.paths[i]);
        size_t len = strlen(nm) + 1;
        names[n] = malloc(len);
        if (names[n]) memcpy(names[n], nm, len), n++;
    }
    if (names) qsort(names, (size_t)n, sizeof *names, cmp_names);
    for (int i = 0; i < n; i++) { lua_pushstring(L, names[i]); lua_rawseti(L, -2, i + 1); free(names[i]); }
    free(names);
    UnloadDirectoryFiles(files);
    return 1;
}

static int l_folder(lua_State *L) { lua_pushstring(L, saves_dir); return 1; }

void Save_OpenLua(ScriptVM *vm, const char *folder_parent) {
    const char *base = folder_parent && folder_parent[0] ? folder_parent : Crash_Folder();
    snprintf(saves_dir, sizeof saves_dir, "%s/%s", base ? base : ".", folder_parent && folder_parent[0] ? ".saves" : "saves");
    static const luaL_Reg fns[] = {
        { "write", l_write }, { "read", l_read }, { "exists", l_exists }, { "delete", l_delete },
        { "list", l_list }, { "folder", l_folder }, { NULL, NULL },
    };
    Script_OpenModule(ScriptVM_Lua(vm), "Save", fns);
}
