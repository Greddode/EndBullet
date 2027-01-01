// Tests for the Lua script help (editor/script/lua_ide.c, lua_api.c).
#include "test.h"
#include "script/lua_ide.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const char *API =
    "{\"modules\":[{\"name\":\"Physics\",\"functions\":[{\"name\":\"raycast\",\"params\":[{\"name\":\"origin\",\"type\":\"vector3\"},{\"name\":\"direction\",\"type\":\"vector3\"},{\"name\":\"max_distance\",\"type\":\"number\",\"optional\":true}],\"returns\":[\"RayHit?\"],\"doc\":\"casts a ray\"}]}],"
    "\"classes\":[{\"name\":\"Inventory\",\"fields\":[{\"name\":\"money\",\"type\":\"number\"}],\"functions\":[{\"name\":\"add\",\"params\":[{\"name\":\"item\",\"type\":\"string\"},{\"name\":\"count\",\"type\":\"integer\"}],\"returns\":[\"integer\"]}]}],"
    "\"records\":[],\"globals\":{\"doc\":\"\",\"functions\":[{\"name\":\"vector3\",\"params\":[{\"name\":\"x\",\"type\":\"number\",\"optional\":true},{\"name\":\"y\",\"type\":\"number\",\"optional\":true},{\"name\":\"z\",\"type\":\"number\",\"optional\":true}],\"returns\":[\"vector3\"]},"
    "{\"name\":\"new_inventory\",\"params\":[],\"returns\":[\"Inventory\"]}]},\"hooks\":{\"doc\":\"\",\"functions\":[{\"name\":\"update\",\"params\":[{\"name\":\"dt\",\"type\":\"number\"}],\"returns\":[]}]},"
    "\"events\":{\"doc\":\"\"},\"constants\":[{\"name\":\"Mouse\",\"values\":[\"LEFT\",\"RIGHT\"]}]}";

static LuaIdeDoc *analyze(const LuaApi *api, const char *text) { return LuaIde_Analyze(text, (int)strlen(text), api); }

static bool has_diag(const LuaIdeDoc *d, const char *part) {
    for (int i = 0; i < LuaIde_DiagCount(d); i++) if (strstr(LuaIde_Diag(d, i)->message, part)) return true;
    return false;
}
static bool has_item(const LuaIdeItem *items, int n, const char *label) {
    for (int i = 0; i < n; i++) if (strcmp(items[i].label, label) == 0) return true;
    return false;
}
static int at(const char *text, const char *needle, int extra) { return (int)(strstr(text, needle) - text) + extra; }

int main(void) {
    test_current = "lua_ide";
    LuaApi *api = LuaApi_Parse(API);
    CHECK(api != NULL);
    CHECK(LuaApi_Parse("{}") == NULL);
    const LuaApiItem *rc = LuaApi_Find(api, "Physics", "raycast");
    CHECK(rc != NULL);
    char sig[256];
    LuaApi_Signature(rc, sig, sizeof sig);
    CHECK(strcmp(sig, "raycast(origin: vector3, direction: vector3, max_distance?: number): RayHit?") == 0);
    int lo, hi;
    LuaApi_ArgRange(rc, &lo, &hi);
    CHECK(lo == 2 && hi == 3);

    // Warnings
    {
        const char *src = "local x = Phyisics.raycast(a, b)\nlocal y = Physics.raycast(1)\nlocal z = Physics.raycast(1, 2, 3, 4)\nlocal w = Physics.raycastt(1, 2)\nprint(undefinedname)\nlocal u = vector3(1,2,3,4)\nfunction update(dt) return x, y, z, w, u end\nfoo = 1\nprint(foo, Mouse.LEFT, Mouse.MIDDLE)\n";
        LuaIdeDoc *d = analyze(api, src);
        CHECK(has_diag(d, "Unknown name 'Phyisics'. Did you mean 'Physics'?"));
        CHECK(has_diag(d, "raycast needs at least 2 values, but is given 1"));
        CHECK(has_diag(d, "raycast takes at most 3 values, but is given 4"));
        CHECK(has_diag(d, "Physics has no 'raycastt'. Did you mean 'raycast'?"));
        CHECK(has_diag(d, "Unknown name 'undefinedname'"));
        CHECK(has_diag(d, "vector3 takes at most 3"));
        CHECK(!has_diag(d, "'foo'"));          // assigned: a global the script defines
        CHECK(!has_diag(d, "Unknown name 'update'"));
        CHECK(has_diag(d, "Mouse has no 'MIDDLE'"));
        LuaIde_Free(d);
    }
    {   // a call that ends with a call may give many values
        LuaIdeDoc *d = analyze(api, "local a = Physics.raycast(table.unpack(t))\nprint(a)\n");
        CHECK(!has_diag(d, "needs"));
        LuaIde_Free(d);
    }
    {   // a typed local: its class's names are checked
        LuaIdeDoc *d = analyze(api, "local inv = new_inventory()\ninv:add('sword')\ninv:ad('x', 1)\nprint(inv.money, inv.cash)\n");
        CHECK(has_diag(d, "add needs 2 values, but is given 1"));
        CHECK(has_diag(d, "Inventory has no 'ad'. Did you mean 'add'?"));
        CHECK(has_diag(d, "Inventory has no 'cash'"));
        LuaIde_Free(d);
    }
    {   // scopes: a local is not visible after its block, a table key is no name, unused locals are hinted
        LuaIdeDoc *d = analyze(api, "do local hidden = 1 print(hidden) end\nprint(hidden)\nlocal t = { key = 1, other = 2 }\nlocal unused = 3\nprint(t)\nfor i = 1, 3 do print(i) end\n");
        CHECK(has_diag(d, "Unknown name 'hidden'"));
        CHECK(!has_diag(d, "Unknown name 'key'"));
        CHECK(has_diag(d, "'unused' is never used"));
        CHECK(!has_diag(d, "'i' is never used"));
        LuaIde_Free(d);
    }
    {   // a script that is fine has no warnings, long strings and comments hold no names
        LuaIdeDoc *d = analyze(api, "-- nothing here: Phyisics\nlocal s = [[ Phyisics ]]\nlocal function f(a, b) return a + b end\nprint(f(1, 2), s, #s)\nfunction update(dt) self_test = dt end\nlocal o = {}\nfunction o:go(x) return self, x end\nprint(o)\n");
        CHECK(LuaIde_DiagCount(d) == 0);
        LuaIde_Free(d);
    }
    {   // without the list: no warnings about the engine's names
        LuaIdeDoc *d = analyze(NULL, "print(Whatever.thing(1, 2))\n");
        CHECK(LuaIde_DiagCount(d) == 0);
        LuaIde_Free(d);
    }

    // Completion
    {
        const char *src = "local speed = 3\nlocal function jump(height, time) end\nPhy\nphysics_x = 1\n";
        LuaIdeDoc *d = analyze(api, src);
        LuaIdeItem it[64];
        int start;
        int n = LuaIde_Complete(d, at(src, "Phy", 3), it, 64, &start);
        CHECK(n >= 1 && strcmp(it[0].label, "Physics") == 0 && start == at(src, "Phy", 0));
        n = LuaIde_Complete(d, at(src, "Phy", 0), it, 64, &start);
        CHECK(has_item(it, n, "speed") && has_item(it, n, "jump") && has_item(it, n, "vector3") && has_item(it, n, "function") && has_item(it, n, "math"));
        LuaIde_Free(d);
        src = "local inv = new_inventory()\ninv:\nPhysics.\nmath.fl\nlocal s = \"Phy\"\nlocal q = 1 -- Phy\n";
        d = analyze(api, src);
        n = LuaIde_Complete(d, at(src, "inv:", 4), it, 64, &start);
        CHECK(n == 2 && has_item(it, n, "money") && has_item(it, n, "add"));
        n = LuaIde_Complete(d, at(src, "inv:", 4), it, 64, &start);
        CHECK(strcmp(it[0].label, "add") == 0 || strcmp(it[1].label, "add") == 0);
        CHECK(strstr(it[0].detail, "add(item") || strstr(it[1].detail, "add(item: string, count: integer): integer"));
        n = LuaIde_Complete(d, at(src, "Physics.", 8), it, 64, &start);
        CHECK(n == 1 && strcmp(it[0].label, "raycast") == 0 && it[0].doc && strcmp(it[0].doc, "casts a ray") == 0);
        n = LuaIde_Complete(d, at(src, "math.fl", 7), it, 64, &start);
        CHECK(n == 1 && strcmp(it[0].label, "floor") == 0);
        n = LuaIde_Complete(d, at(src, "\"Phy", 4), it, 64, &start);
        CHECK(n == 0);
        n = LuaIde_Complete(d, at(src, "-- Phy", 6), it, 64, &start);
        CHECK(n == 0);
        LuaIde_Free(d);
    }

    // Signature help
    {
        const char *src = "local function area(w, h) return w * h end\nlocal a = area(2, \nlocal r = Physics.raycast(v, vector3(1, 2), \nlocal m = Physics.raycast({1, 2, 3}, \n";
        LuaIdeDoc *d = analyze(api, src);
        int active = -1;
        const char *doc = NULL;
        CHECK(LuaIde_Signature(d, at(src, "area(2, ", 8), sig, sizeof sig, &active, &doc));
        CHECK(strcmp(sig, "area(w, h)") == 0 && active == 1);
        CHECK(LuaIde_Signature(d, at(src, "vector3(1, 2), ", 15), sig, sizeof sig, &active, &doc));
        CHECK(strncmp(sig, "raycast(origin", 14) == 0 && active == 2 && doc && strcmp(doc, "casts a ray") == 0);
        CHECK(LuaIde_Signature(d, at(src, "vector3(1, ", 11), sig, sizeof sig, &active, &doc));
        CHECK(strncmp(sig, "vector3(x?", 10) == 0 && active == 1);
        CHECK(LuaIde_Signature(d, at(src, "({1, 2, 3}, ", 12), sig, sizeof sig, &active, &doc));
        CHECK(active == 1);
        CHECK(!LuaIde_Signature(d, 0, sig, sizeof sig, &active, &doc));
        LuaIde_Free(d);
    }

    // Definition, uses, rename
    {
        const char *src = "local count = 0\nlocal function bump(n)\n  count = count + n\n  return count\nend\nbump(1)\nlocal count2 = 5\nfunction helper() return bump(2) + count2 end\nprint(helper())\n";
        LuaIdeDoc *d = analyze(api, src);
        int def;
        CHECK(LuaIde_Definition(d, at(src, "bump(1)", 1), &def) && def == at(src, "bump(n)", 0));
        CHECK(LuaIde_Definition(d, at(src, "count + n", 1), &def) && def == at(src, "count = 0", 0));
        CHECK(!LuaIde_Definition(d, at(src, "print(", 1), &def));         // Lua's own
        LuaIdeSpan sp[32];
        CHECK(LuaIde_Uses(d, at(src, "count + n", 1), sp, 32) == 4);       // declaration, 3 uses (count2 is another name)
        CHECK(LuaIde_Uses(d, at(src, "helper()", 1), sp, 32) == 2);
        char err[128];
        int cnt = 0;
        char *out = LuaIde_Rename(d, src, (int)strlen(src), at(src, "count + n", 1), "total", &cnt, err, sizeof err);
        CHECK(out && cnt == 4 && strstr(out, "local total = 0") && strstr(out, "total = total + n") && strstr(out, "count2"));
        free(out);
        CHECK(LuaIde_Rename(d, src, (int)strlen(src), at(src, "(n)", 1), "count", &cnt, err, sizeof err) == NULL);
        CHECK(LuaIde_Rename(d, src, (int)strlen(src), at(src, "count + n", 1), "end", &cnt, err, sizeof err) == NULL);
        CHECK(LuaIde_Rename(d, src, (int)strlen(src), at(src, "print(", 1), "say", &cnt, err, sizeof err) == NULL);
        // a global: renamed by its name, in any script
        out = LuaIde_RenameGlobal(d, src, (int)strlen(src), "helper", "assist", &cnt);
        CHECK(out && cnt == 2 && strstr(out, "function assist()") && strstr(out, "print(assist())"));
        free(out);
        bool global = false;
        char nm[64];
        CHECK(LuaIde_NameAt(d, at(src, "helper()", 2), nm, sizeof nm, &global) && global && strcmp(nm, "helper") == 0);
        LuaIde_Free(d);
    }
    {   // two locals of one name in different scopes are different names
        const char *src = "local function a() local v = 1 return v end\nlocal function b() local v = 2 return v end\nprint(a(), b())\n";
        LuaIdeDoc *d = analyze(api, src);
        LuaIdeSpan sp[8];
        CHECK(LuaIde_Uses(d, at(src, "v = 1", 0), sp, 8) == 2);
        CHECK(LuaIde_Uses(d, at(src, "v = 2", 0), sp, 8) == 2);
        LuaIde_Free(d);
    }
    // JavaScript and Python: the engine names are checked and offered, the script's own names are offered
    {
        const char *js = "// Phyisics.raycast(1)\nconst speed = 3;\nfunction jump(h, t) { return h * t; }\nlet r = Physics.raycast(a, b, 5, 6);\nlet q = Physics.raycastt(1, 2);\nlet s = `Physics.nothing`;\nPhys\nPhysics.\nspe\n";
        LuaIdeDoc *d = LuaIde_AnalyzeLang(js, (int)strlen(js), api, NULL, 0, LUAIDE_JS);
        CHECK(has_diag(d, "raycast takes at most 3 values, but is given 4"));
        CHECK(has_diag(d, "Physics has no 'raycastt'. Did you mean 'raycast'?"));
        CHECK(!has_diag(d, "Unknown name"));
        CHECK(!has_diag(d, "nothing") && !has_diag(d, "Phyisics"));
        LuaIdeItem it[64];
        int start;
        int n = LuaIde_Complete(d, at(js, "Phys\n", 4), it, 64, &start);
        CHECK(n >= 1 && strcmp(it[0].label, "Physics") == 0);
        n = LuaIde_Complete(d, at(js, "spe\n", 3), it, 64, &start);
        CHECK(has_item(it, n, "speed") && !has_item(it, n, "function") && !has_item(it, n, "math"));
        n = LuaIde_Complete(d, at(js, "Physics.\n", 8), it, 64, &start);
        CHECK(n == 1 && strcmp(it[0].label, "raycast") == 0);
        int active;
        const char *doc;
        CHECK(LuaIde_Signature(d, at(js, "raycast(a, b, ", 14), sig, sizeof sig, &active, &doc) && active == 2);
        LuaIde_Free(d);
        const char *py = "# Physics.nothing(1)\nx = Physics.raycast(1)\ndef area(w, h):\n    \"\"\"Physics.bad\"\"\"\n    return w * h\ny = Physics.raycast(1, 2, 3)\n";
        d = LuaIde_AnalyzeLang(py, (int)strlen(py), api, NULL, 0, LUAIDE_PYTHON);
        CHECK(has_diag(d, "raycast needs at least 2 values, but is given 1"));
        CHECK(LuaIde_DiagCount(d) == 1);
        LuaIde_Free(d);
    }
    LuaApi_Free(api);
    return TEST_RESULT();
}
