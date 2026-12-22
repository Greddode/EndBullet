// The `ui` table Lua add-ons draw their panels with (lua_addon.h): a few Nuklear widgets
#include "addons/lua_addon.h"
#include "ui/nk_config.h"
#include "lua.h"
#include "lauxlib.h"
#include <stdio.h>
#include <string.h>

#define ROW 24

static struct nk_context *ctx_of(lua_State *L) { return lua_touserdata(L, lua_upvalueindex(1)); }

static int ui_label(lua_State *L) {
    nk_layout_row_dynamic(ctx_of(L), 20, 1);
    nk_label(ctx_of(L), luaL_checkstring(L, 1), NK_TEXT_LEFT);
    return 0;
}

static int ui_button(lua_State *L) {
    nk_layout_row_dynamic(ctx_of(L), ROW, 1);
    lua_pushboolean(L, nk_button_label(ctx_of(L), luaL_checkstring(L, 1)));
    return 1;
}

static int ui_checkbox(lua_State *L) {
    nk_bool on = lua_toboolean(L, 2);
    nk_layout_row_dynamic(ctx_of(L), ROW, 1);
    nk_checkbox_label(ctx_of(L), luaL_checkstring(L, 1), &on);
    lua_pushboolean(L, on);
    return 1;
}

static int ui_slider(lua_State *L) {
    float v = (float)luaL_checknumber(L, 2), lo = (float)luaL_checknumber(L, 3), hi = (float)luaL_checknumber(L, 4);
    nk_layout_row_dynamic(ctx_of(L), ROW, 2);
    nk_label(ctx_of(L), luaL_checkstring(L, 1), NK_TEXT_LEFT);
    nk_slider_float(ctx_of(L), lo, &v, hi, (hi - lo) / 100.0f);
    lua_pushnumber(L, v);
    return 1;
}

// A text field: its buffer lives here, keyed by id; the script's own value wins when it changes it
#define FIELDS 16
#define FIELD_LEN 256
static struct { char id[48]; char buf[FIELD_LEN]; char last[FIELD_LEN]; } fields[FIELDS];

static void copy(char *dst, const char *src) {
    size_t n = strnlen(src, FIELD_LEN - 1);
    memmove(dst, src, n);
    dst[n] = '\0';
}

static int ui_input(lua_State *L) {
    const char *id = luaL_checkstring(L, 1), *text = luaL_optstring(L, 2, "");
    int f = -1;
    for (int i = 0; i < FIELDS; i++) if (strcmp(fields[i].id, id) == 0) { f = i; break; }
    if (f < 0) {
        for (int i = 0; i < FIELDS && f < 0; i++) if (!fields[i].id[0]) f = i;
        if (f < 0) f = 0;
        memset(&fields[f], 0, sizeof fields[f]);
        snprintf(fields[f].id, sizeof fields[f].id, "%s", id);
        copy(fields[f].buf, text);
        copy(fields[f].last, text);
    } else if (strcmp(text, fields[f].last) != 0) {
        copy(fields[f].buf, text);
    }
    nk_layout_row_dynamic(ctx_of(L), ROW, 1);
    nk_edit_string_zero_terminated(ctx_of(L), NK_EDIT_FIELD, fields[f].buf, FIELD_LEN, nk_filter_default);
    copy(fields[f].last, fields[f].buf);
    lua_pushstring(L, fields[f].buf);
    return 1;
}

static int ui_separator(lua_State *L) {
    nk_layout_row_dynamic(ctx_of(L), 8, 1);
    nk_spacing(ctx_of(L), 1);
    return 0;
}

static void push_ui(lua_State *L, struct nk_context *ctx) {
    static const luaL_Reg fns[] = {
        { "label", ui_label }, { "button", ui_button }, { "checkbox", ui_checkbox }, { "slider", ui_slider },
        { "input", ui_input }, { "separator", ui_separator }, { NULL, NULL }
    };
    lua_newtable(L);
    lua_pushlightuserdata(L, ctx);
    luaL_setfuncs(L, fns, 1);
}

void LuaAddonUI_Install(void) { LuaAddon_SetUIBinder(push_ui); }
