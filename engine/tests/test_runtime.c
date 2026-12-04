// The game runtime (game_runtime.h): scripts and physics together, as a host runs them.
// A scripted ball falls onto a static box, hears on_collision, hops once with
// Physics.impulse and sees the ground with Physics.raycast. Runs without a window.
#include "test.h"
#include "test_files.h"
#include "engine/game_runtime.h"
#include "engine/physics.h"
#include "engine/scene.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

#define DIR "test_runtime_tmp"

static const char *BALL =
    "local Ball = {}\n"
    "function Ball.start(self) self.hits = 0 end\n"
    "function Ball.on_collision(self, other)\n"
    "    self.hits = self.hits + 1\n"
    "    hits = self.hits; hit_other = other\n"
    "    if self.hits == 1 then Physics.impulse(self.entity, vec3(0, 6, 0)) end\n"
    "    local h = Physics.raycast(vec3(5, 10, 5), vec3(0, -1, 0))\n"
    "    ground_y = h and h.point.y or -1\n"
    "end\n"
    "return Ball\n";

TEST(ball_bounces_and_hears_it) {
    remove_tree(DIR);
    MakeDirectory(DIR);
    put_text(DIR "/ball.lua", BALL);
    World *w = World_Create();
    SceneIds ids = Scene_Register(w);
    PhysicsIds pids = Physics_Register(w);
    Project pr = { 0 };
    snprintf(pr.root, sizeof pr.root, "%s", DIR);
    Entity ground = Scene_Create(w, "ground", ENTITY_NULL);
    *(CCollider *)World_AddRaw(w, ground, pids.collider) =
        (CCollider){ .shape = PHYS_SHAPE_BOX, .half_extents = { 10, 0.5f, 10 }, .layer = 1, .mask = PHYS_LAYER_ALL };
    Entity ball = Scene_Create(w, "ball", ENTITY_NULL);
    Scene_SetWorldPosition(w, ball, (Vector3){ 0, 3, 0 });
    *(CCollider *)World_AddRaw(w, ball, pids.collider) =
        (CCollider){ .shape = PHYS_SHAPE_SPHERE, .radius = 0.5f, .layer = 1, .mask = PHYS_LAYER_ALL };
    *(CRigidBody *)World_AddRaw(w, ball, pids.rigid_body) = (CRigidBody){ .mass = 1, .friction = 0.5f, .gravity_scale = 1 };
    CScript *s = World_AddRaw(w, ball, Script_Register(w));
    strcpy(s->path, "ball.lua");
    s->enabled = true;

    GameHost h = { .api_version = GAME_API_VERSION, .project = &pr, .world = w };
    GameRuntime_Start(&h, NULL);
    CHECK(h.scripts && h.physics && h.models);
    float top_after_landing = 0;
    bool landed = false;
    for (int i = 0; i < 240; i++) {
        GameRuntime_PreUpdate(&h, 1.0f / 60);
        GameRuntime_PostUpdate(&h, 1.0f / 60);
        float y = ((CTransform *)World_GetRaw(w, ball, ids.transform))->position.y;
        if (y < 1.1f) landed = true;
        if (landed && y > top_after_landing) top_after_landing = y;
    }
    double hits = 0, ground_y = 0, other = 0;
    CHECK(ScriptVM_RunString(h.scripts, "function q() return hits, ground_y, hit_other end", "q"));
    CHECK(ScriptVM_Call(h.scripts, "q", ">nnn", &hits, &ground_y, &other));
    CHECK(hits >= 2);                                   // landed, hopped, landed again
    CHECK_NEAR(ground_y, 0.5, 1e-3);                    // the box's top
    CHECK(other == (double)ground);
    CHECK(top_after_landing > 1.5f);                    // the hop
    CHECK_NEAR(((CTransform *)World_GetRaw(w, ball, ids.transform))->position.y, 1.0, 0.05);
    GameRuntime_Stop(&h);
    World_Destroy(w);
    remove_tree(DIR);
}

int main(void) {
    RUN(ball_bounces_and_hears_it);
    return TEST_RESULT();
}
