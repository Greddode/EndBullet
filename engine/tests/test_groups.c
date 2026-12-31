// Groups (groups.h): names an entity belongs to, in C and from scripts.
#include "test.h"
#include "engine/groups.h"
#include "engine/game_runtime.h"
#include "engine/scene.h"
#include <string.h>

static World *make_world(void) {
    World *w = World_Create();
    Scene_Register(w);
    return w;
}

TEST(names_are_added_found_and_removed) {
    World *w = make_world();
    Entity a = Scene_Create(w, "A", ENTITY_NULL), b = Scene_Create(w, "B", ENTITY_NULL), c = Scene_Create(w, "C", ENTITY_NULL);
    CHECK(!Groups_Has(w, a, "enemy"));
    CHECK(Groups_Add(w, a, "enemy"));
    CHECK(!Groups_Add(w, a, "enemy"));
    CHECK(Groups_Add(w, a, "flying"));
    CHECK(Groups_Add(w, b, "enemy"));
    CHECK(Groups_Has(w, a, "enemy") && Groups_Has(w, a, "flying") && !Groups_Has(w, b, "flying"));
    CHECK(!Groups_Has(w, a, "enem"));                     // whole names only
    CHECK(!Groups_Has(w, c, "enemy"));
    CHECK(Groups_Count(w, "enemy") == 2 && Groups_Count(w, "flying") == 1 && Groups_Count(w, "none") == 0);
    Entity first = Groups_Nth(w, "enemy", 1), second = Groups_Nth(w, "enemy", 2);
    CHECK(first != second && (first == a || first == b) && (second == a || second == b));
    CHECK(Groups_Nth(w, "enemy", 3) == ENTITY_NULL && Groups_Nth(w, "enemy", 0) == ENTITY_NULL);
    CHECK(Groups_Remove(w, a, "enemy"));
    CHECK(!Groups_Remove(w, a, "enemy"));
    CHECK(!Groups_Has(w, a, "enemy") && Groups_Has(w, a, "flying"));
    CHECK(Groups_Count(w, "enemy") == 1);
    CHECK(!Groups_Add(w, a, "two words") && !Groups_Add(w, a, ""));
    World_Destroy(w);
}

TEST(names_set_by_hand_may_be_separated_by_commas) {
    World *w = make_world();
    Entity a = Scene_Create(w, "A", ENTITY_NULL);
    CGroups *g = World_AddRaw(w, a, World_FindComponent(w, "Groups"));
    strcpy(g->names, "red,  big ,round");
    CHECK(Groups_Has(w, a, "red") && Groups_Has(w, a, "big") && Groups_Has(w, a, "round"));
    CHECK(Groups_Remove(w, a, "big"));
    CHECK(Groups_Has(w, a, "red") && Groups_Has(w, a, "round") && !Groups_Has(w, a, "big"));
    World_Destroy(w);
}

TEST(a_full_list_refuses_more) {
    World *w = make_world();
    Entity a = Scene_Create(w, "A", ENTITY_NULL);
    int added = 0;
    for (int i = 0; i < 40; i++) {
        char name[16];
        snprintf(name, sizeof name, "group%d", i);
        if (Groups_Add(w, a, name)) added++;
    }
    CHECK(added > 5 && added < 40);
    CHECK(Groups_Has(w, a, "group0"));
    World_Destroy(w);
}

TEST(scripts_use_groups) {
    Project pr = { 0 };
    World *w = make_world();
    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = w };
    GameRuntime_Start(&h, NULL);
    Entity a = Scene_Create(w, "A", ENTITY_NULL), b = Scene_Create(w, "B", ENTITY_NULL);
    CHECK(Groups_Add(w, a, "tree"));
    char code[256];
    snprintf(code, sizeof code, "function q() Groups.Add(%u, 'tree'); local n = Groups.Count('tree'); local e = Groups.Nth('tree', 2); "
             "if Groups.Has(e, 'tree') and not Groups.Has(e, 'rock') then return n end return -1 end", (unsigned)b);
    double r = 0;
    CHECK(ScriptVM_RunString(h.scripts, code, "q"));
    CHECK(ScriptVM_Call(h.scripts, "q", ">n", &r));
    CHECK_NEAR(r, 2.0, 1e-9);
    CHECK(Groups_Has(w, b, "tree"));
    GameRuntime_Stop(&h);
    World_Destroy(w);
}

int main(void) {
    RUN(names_are_added_found_and_removed);
    RUN(names_set_by_hand_may_be_separated_by_commas);
    RUN(a_full_list_refuses_more);
    RUN(scripts_use_groups);
    return TEST_RESULT();
}
