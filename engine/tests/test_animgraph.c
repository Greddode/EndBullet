// Animation graphs: reading the asset, transitions and their conditions, triggers, blends.
// Runs without a window or a model: the Animator is plain data.
#include "test.h"
#include "engine/animgraph.h"
#include "engine/graph.h"
#include "engine/scene.h"
#include "engine/log.h"
#include <raylib.h>
#include <stdio.h>
#include <string.h>

#define DIR "test_animgraph_tmp"

static int state_node(Graph *g, const char *type, const char *clip) {
    int n = Graph_AddNode(g, type, 0, 0);
    Graph_SetProp(Graph_FindNode(g, n), "clip", clip);
    return n;
}

static void transition(Graph *g, int from, int to, const char *when, const char *fade, const char *min_time) {
    CHECK(Graph_Connect(g, from, "out", to, "in"));
    GraphLink *l = &g->links[g->link_count - 1];
    Graph_SetLinkProp(l, "when", when);
    if (fade) Graph_SetLinkProp(l, "fade", fade);
    if (min_time) Graph_SetLinkProp(l, "min_time", min_time);
}

static Entity actor(World *world, const char *path) {
    Entity entity = Scene_Create(world, "Actor", ENTITY_NULL);
    CAnimator *a = World_AddRaw(world, entity, World_FindComponent(world, "Animator"));
    Reflect_SetDefaults(&CAnimatorType, a);
    CAnimGraph *ag = World_AddRaw(world, entity, World_FindComponent(world, "AnimGraph"));
    Reflect_SetDefaults(&CAnimGraphType, ag);
    snprintf(ag->path, sizeof ag->path, "%s", path);
    return entity;
}

static CAnimator *anim_of(World *world, Entity entity) { return World_GetRaw(world, entity, World_FindComponent(world, "Animator")); }

// idle <-> walk (speed > 0.1), attack (trigger, any state, back to idle after 0.5 s)
static void make_locomotion(const char *file) {
    Graph *g = Graph_New(GRAPH_ANIM);
    Graph_AddVar(g, "speed", "float", "0");
    Graph_AddVar(g, "attack", "trigger", "0");
    int entry = Graph_AddNode(g, "anim.entry", 0, 0), any = Graph_AddNode(g, "anim.any", 0, 0);
    int idle = state_node(g, "anim.state", "idle"), walk = state_node(g, "anim.state", "walk"), hit = state_node(g, "anim.state", "attack");
    Graph_SetProp(Graph_FindNode(g, hit), "loop", "false");
    Graph_SetProp(Graph_FindNode(g, walk), "speed", "1.5");
    CHECK(Graph_Connect(g, entry, "out", idle, "in"));
    transition(g, any, hit, "attack", "0.1", NULL);
    transition(g, hit, idle, "", "0.2", "0.5");
    transition(g, idle, walk, "speed > 0.1", "0.2", NULL);
    transition(g, walk, idle, "speed <= 0.1", "0.2", NULL);
    char path[128];
    snprintf(path, sizeof path, DIR "/%s", file);
    Graph_Save(g, path);
    Graph_Free(g);
}

TEST(state_machine) {
    MakeDirectory(DIR);
    make_locomotion("loco.animgraph");
    World *world = World_Create();
    Scene_Register(world);
    Entity entity = actor(world, "loco.animgraph");
    AnimationGraph_Update(world, DIR, 0.1f);
    CHECK(strcmp(anim_of(world, entity)->clip, "idle") == 0);
    CHECK(strcmp(AnimationGraph_State(world, entity), "idle") == 0);
    CHECK(anim_of(world, entity)->loop);
    AnimationGraph_Update(world, DIR, 0.1f);
    CHECK(strcmp(AnimationGraph_State(world, entity), "idle") == 0);              // nothing holds yet
    CHECK(AnimationGraph_SetFloat(world, entity, "speed", 3.0f));
    CHECK(!AnimationGraph_SetFloat(world, entity, "nope", 3.0f));
    AnimationGraph_Update(world, DIR, 0.1f);
    CHECK(strcmp(anim_of(world, entity)->clip, "walk") == 0);
    CHECK_NEAR(anim_of(world, entity)->speed, 1.5, 1e-6);
    CHECK(strcmp(anim_of(world, entity)->from, "idle") == 0);                // crossfaded from idle
    CHECK_NEAR(AnimationGraph_GetFloat(world, entity, "speed"), 3.0, 1e-6);
    AnimationGraph_SetFloat(world, entity, "speed", 0.0f);
    AnimationGraph_Update(world, DIR, 0.1f);
    CHECK(strcmp(AnimationGraph_State(world, entity), "idle") == 0);

    // A trigger from any state, used up by the transition, and the one-shot clip's min_time
    CHECK(AnimationGraph_Trigger(world, entity, "attack"));
    AnimationGraph_Update(world, DIR, 0.1f);
    CHECK(strcmp(AnimationGraph_State(world, entity), "attack") == 0);
    CHECK(!anim_of(world, entity)->loop);
    CHECK_NEAR(AnimationGraph_GetFloat(world, entity, "attack"), 0.0, 1e-6);
    for (int i = 0; i < 3; i++) AnimationGraph_Update(world, DIR, 0.1f);     // 0.4 s
    CHECK(strcmp(AnimationGraph_State(world, entity), "attack") == 0);
    for (int i = 0; i < 3; i++) AnimationGraph_Update(world, DIR, 0.1f);     // past 0.5 s
    CHECK(strcmp(AnimationGraph_State(world, entity), "idle") == 0);
    World_Destroy(world);
}

TEST(blend_state_holds_the_weight) {
    Graph *g = Graph_New(GRAPH_ANIM);
    Graph_AddVar(g, "speed", "float", "0");
    int entry = Graph_AddNode(g, "anim.entry", 0, 0);
    int b = Graph_AddNode(g, "anim.blend", 0, 0);
    GraphNode *n = Graph_FindNode(g, b);
    Graph_SetProp(n, "clip_a", "walk");
    Graph_SetProp(n, "clip_b", "run");
    Graph_SetProp(n, "param", "speed");
    Graph_SetProp(n, "min", "2");
    Graph_SetProp(n, "max", "6");
    CHECK(Graph_Connect(g, entry, "out", b, "in"));
    Graph_Save(g, DIR "/blend.animgraph");
    Graph_Free(g);
    World *world = World_Create();
    Scene_Register(world);
    Entity entity = actor(world, "blend.animgraph");
    AnimationGraph_Update(world, DIR, 0.1f);
    CHECK(strcmp(anim_of(world, entity)->clip, "run") == 0);
    CHECK(strcmp(anim_of(world, entity)->from, "walk") == 0);
    CHECK_NEAR(anim_of(world, entity)->fade_time / anim_of(world, entity)->fade, 0.0, 1e-4);        // speed 0 is below min: all walk
    AnimationGraph_SetFloat(world, entity, "speed", 4.0f);
    AnimationGraph_Update(world, DIR, 0.1f);
    CHECK_NEAR(anim_of(world, entity)->fade_time / anim_of(world, entity)->fade, 0.5, 1e-3);        // halfway
    Scene_Animate(world, 0.1f);                                                        // Animator's own step keeps it
    CHECK(Animator_Fading(world, entity));
    CHECK_NEAR(anim_of(world, entity)->fade_time / anim_of(world, entity)->fade, 0.5, 2e-3);
    AnimationGraph_SetFloat(world, entity, "speed", 99.0f);
    AnimationGraph_Update(world, DIR, 0.1f);
    CHECK(anim_of(world, entity)->fade_time / anim_of(world, entity)->fade < 1.0f);                  // never finishes by itself
    World_Destroy(world);
}

TEST(bad_conditions_never_fire) {
    Graph *g = Graph_New(GRAPH_ANIM);
    Graph_AddVar(g, "speed", "float", "5");
    int entry = Graph_AddNode(g, "anim.entry", 0, 0);
    int a = state_node(g, "anim.state", "a"), b = state_node(g, "anim.state", "b"), c = state_node(g, "anim.state", "c");
    CHECK(Graph_Connect(g, entry, "out", a, "in"));
    transition(g, a, b, "nosuchparam > 1", NULL, NULL);       // names no parameter: invalid, skipped
    transition(g, a, c, "speed > 1 & speed < 10 and !speed == 0", NULL, NULL);
    Graph_Save(g, DIR "/bad.animgraph");
    Graph_Free(g);
    World *world = World_Create();
    Scene_Register(world);
    Entity entity = actor(world, "bad.animgraph");
    AnimationGraph_Update(world, DIR, 0.1f);
    AnimationGraph_Update(world, DIR, 0.1f);
    CHECK(strcmp(AnimationGraph_State(world, entity), "a") == 0 || strcmp(AnimationGraph_State(world, entity), "c") == 0);
    CHECK(strcmp(AnimationGraph_State(world, entity), "b") != 0);
    World_Destroy(world);
}

int main(void) {
    RUN(state_machine);
    RUN(blend_state_holds_the_weight);
    RUN(bad_conditions_never_fire);
    return TEST_RESULT();
}
