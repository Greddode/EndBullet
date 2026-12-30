#ifndef ENGINE_CAMERA_RAIL_H
#define ENGINE_CAMERA_RAIL_H
// CameraRail: a camera that flies along a curve. Put it on the camera's entity (at the top of the hierarchy, not inside another
// entity) and name the entity that holds a Spline (spline.h). The camera goes from the first point to the last in `duration`
// seconds and looks at another entity, or where the curve is going. For films: with the capture mode (app.h, docs/capture.md)
// the flight is exactly the same, smooth, on every run.
//
// `time` is the seconds flown so far. A Timeline can animate it (a property track on CameraRail.time) instead of `playing`.
#include "engine/ecs.h"
#include "engine/reflect.h"
#include <stdbool.h>

typedef enum { RAIL_LINEAR, RAIL_EASE_IN, RAIL_EASE_OUT, RAIL_EASE_IN_OUT, RAIL_EASE_COUNT } RailEase;

typedef struct {
    Entity  path;            // the entity with the Spline
    Entity  look_at;         // looks at this one (none: along the way the curve goes)
    float   duration;        // seconds for the whole curve
    float   time;            // seconds flown (a timeline may set it)
    bool    playing;         // flies by itself; stops at the end unless it loops
    bool    loop;
    int32_t ease;            // RailEase: how the speed changes over the flight
    float   height;          // metres above the curve
    float   look_ahead;      // metres ahead on the curve it looks at, when it has nothing to look at (more: wider, calmer turns)
} CCameraRail;                                          // "CameraRail"

extern EB_DATA const TypeInfo CCameraRailType;

ComponentId CameraRail_Register(World *world);          // harmless if already there
// Plays and places every CameraRail. Transforms are left for Scene_UpdateTransforms. dt 0 only places them.
void CameraRail_Update(World *world, float dt);

#endif
