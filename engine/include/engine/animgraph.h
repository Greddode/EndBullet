#ifndef ENGINE_ANIMGRAPH_H
#define ENGINE_ANIMGRAPH_H
// Animation graphs (.animgraph): a state machine that picks which clip an entity's Animator
// plays. It is a graph (graph.h) drawn in the editor's node canvas:
//
//   State       plays one clip (speed, loop). Its name is shown on the node.
//   Blend       plays two clips mixed by a parameter: weight 0 at min is clip_a, 1 at max
//               is clip_b (a walk-to-run blend of speed)
//   Entry       its link points at the first state
//   Any state   its links are transitions that can start from every state
//
// A link from one state to another is a TRANSITION. It has a condition ("when"), a fade
// in seconds, and "min_time": seconds the state must have played first.
//
//   when:  terms joined with & (or "and", or a comma); a transition fires when all hold
//          speed > 0.1 & grounded          grounded       a bool or trigger that is set
//          !attacking                      attacking      "not attacking" works too
//          health <= 0                     ==, !=, <, >, <=, >= with a number, true or false
//   An empty "when" is always true: the transition fires once min_time has passed
//   (a one-shot clip that goes back to idle).
//
// Transitions are tried in the order they were drawn: the first that holds wins. A
// trigger parameter is set by AnimationGraph.Trigger and cleared when a transition that
// names it fires.
//
// The AnimGraph component names the asset and holds the current state and parameter values
// of its entity (plain data: any number of entities share one graph). Add it next to an
// Animator; AnimationGraph_Update (called once a frame by the game runtime, before Scene_Animate)
// is the system that moves them, and the scripts set the parameters:
//
//     AnimationGraph.SetFloat(e, "speed", 4.2)       AnimationGraph.SetBool(e, "grounded", true)
//     AnimationGraph.Trigger(e, "attack")            AnimationGraph.State(e)
//
// Blending uses the Animator's crossfade: a blend state holds the crossfade at the weight,
// so it mixes exactly two clips.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/script_bind.h"
#include <stdbool.h>

#define ANIMGRAPH_MAX_PARAMS 16

typedef struct {
    char    path[128];                       // an .animgraph file in the project
    bool    enabled;
    // What it is doing now (not saved): the state's number and how long it has played, and the
    // parameters in the order the asset lists them.
    bool    started;
    int32_t state;
    float   time;
    float   params[ANIMGRAPH_MAX_PARAMS];
} CAnimGraph;

extern EB_DATA const TypeInfo CAnimGraphType;       // "AnimGraph"
ComponentId AnimationGraph_Register(World *world);           // also done by Scene_Register

// The folder asset paths are relative to (the project's root). Set by the game runtime.
void AnimationGraph_SetBaseDir(const char *dir);
// The system: reads each AnimGraph entity's parameters, takes its transitions, and tells its
// Animator what to play. Call it before Scene_Animate. base: as AnimationGraph_SetBaseDir.
void AnimationGraph_Update(World *world, const char *base, float dt);
// Forgets the loaded graphs (a file changed, or the project closes)
void AnimationGraph_Unload(void);

EB_SCRIPT bool  AnimationGraph_SetFloat(World *world, Entity entity, const char *name, float value);
EB_SCRIPT bool  AnimationGraph_SetBool(World *world, Entity entity, const char *name, bool value);
EB_SCRIPT bool  AnimationGraph_Trigger(World *world, Entity entity, const char *name);
EB_SCRIPT float AnimationGraph_GetFloat(const World *world, Entity entity, const char *name);
EB_SCRIPT const char *AnimationGraph_State(const World *world, Entity entity);     // the state's name ("" if none yet)

#endif
