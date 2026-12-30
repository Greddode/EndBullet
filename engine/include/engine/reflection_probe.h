#ifndef ENGINE_REFLECTION_PROBE_H
#define ENGINE_REFLECTION_PROBE_H
// Reflection probes: a ReflectionProbe component on an entity takes a picture of everything
// around the entity, and models, terrain and water inside its box are lit by that picture and
// reflect it, instead of the sky (sky.h). Put one in each room, cave or street: shiny floors
// then mirror the room, and the sky's light stays outdoors.
//
//   Once      taken when the scene starts, and again when the probe is moved or
//             ReflectionProbe_Capture asks for it (a door opened, a wall fell). Costs nothing
//             afterwards. Animated models are left out: they would stay in the picture.
//   Realtime  taken again and again, one side a frame, so moving things show. Each costs
//             drawing the scene once more per frame.
//
// Boxes may overlap: the smaller box wins, and 'blend' metres inside its walls it fades into
// what lies behind. The nearest ones to the camera are used (11 at a time).
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/script_bind.h"
#include <raylib.h>

typedef enum { PROBE_ONCE, PROBE_REALTIME } ReflectionProbeMode;

typedef struct {
    int32_t mode;                // ReflectionProbeMode
    Vector3 size;                // the box around the entity, metres (turned and scaled with it)
    float   blend;               // metres over which it fades in from the box's walls
    float   intensity;           // multiplies its light
    bool    box_projection;      // reflections line up with the box's walls (rooms); off: as if far away (open places)
    float   distance;            // metres: how far it sees
} CReflectionProbe;

extern EB_DATA const TypeInfo CReflectionProbeType;

// Takes a probe's picture again, over the next frames. ENTITY_NULL: every probe's.
EB_SCRIPT void ReflectionProbe_Capture(Entity entity);
int            ReflectionProbe_Captures(void);          // pictures finished (tests, the editor's status)
#endif
