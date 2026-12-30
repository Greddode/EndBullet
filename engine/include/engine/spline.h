#ifndef ENGINE_SPLINE_H
#define ENGINE_SPLINE_H
#include <stdbool.h>
#include <stdint.h>
#include <raylib.h>
#include "engine/ecs.h"
#include "engine/reflect.h"
#include "engine/script_bind.h"

// Splines: a smooth curve through points, which scripts can follow and which can build things
// (splinemesh.h: walls, fences, roads, rivers, pipes).
//
// THE COMPONENT "Spline" holds up to SPLINE_MAX_POINTS points in the entity's own space (so
// moving, turning or scaling the entity moves the whole curve). Between two points the curve is
// a cubic Bezier. Each point has a handle: the direction the curve leaves it and how far it
// carries on that way (the curve arrives from the opposite side). A point whose handle is zero
// has an AUTOMATIC handle, which makes the curve run smoothly through it. A CORNER point has no
// handle: the curve meets it at an angle (the curve is straight toward it). 'closed' joins the
// last point back to the first.
//
// FOLLOWING THE CURVE from a script or C: distances are metres along the curve in the world
// (scale included), 0 at the first point and Spline_Length at the last. With a closed curve a
// distance past the end carries on from the start.
//
//     local length = Spline.Length(road)
//     local ok, pos, dir = Spline.PointAt(road, distance)     -- position and unit direction
//     local ok, at, pos = Spline.Closest(road, unit_position) -- how far along, and where
//
// Points are counted from 1 in scripts.
#define SPLINE_MAX_POINTS 64

// "Spline" in files and in the editor. points and handles are local; handles[i] is the
// offset from points[i] to the control point ahead of it (zero: automatic).
typedef struct {
    int32_t count;
    bool    closed;
    bool    show;                           // drawn in the editor when not selected too
    Vector3 points[SPLINE_MAX_POINTS];
    Vector3 handles[SPLINE_MAX_POINTS];
    bool    corner[SPLINE_MAX_POINTS];
} CSpline;

extern EB_DATA const TypeInfo CSplineType;

// ---------- The curve ----------

int     Spline_SegmentCount(const CSpline *s);                 // curves between points: count - 1, or count when closed (0 under 2 points)
Vector3 Spline_Handle(const CSpline *s, int i);                // the handle point i has now: its own, or the automatic one
void    Spline_Segment(const CSpline *s, int i, Vector3 out[4]);   // segment i as a Bezier: start, 1st control, 2nd control, end
// Position on segment i at t (0..1), and the direction there (not unit length; may be NULL)
Vector3 Spline_Evaluate(const CSpline *s, int i, float t, Vector3 *tangent);
uint32_t Spline_Hash(const CSpline *s);                         // changes when the shape does

// Edits (the point arrays stay packed); false if refused (full, bad index)
bool SplineData_Insert(CSpline *s, int index, Vector3 p);      // before index (count = at the end); handles of its neighbours stay
bool SplineData_Remove(CSpline *s, int index);
void SplineData_Reverse(CSpline *s);                                // the same curve, run the other way
// A new point on the curve nearest to p, between its neighbours: its index, or -1
int  SplineData_InsertNear(CSpline *s, Vector3 p);

// ---------- A measured copy ----------

// The curve cut into short straight pieces, with the distance along it at each cut, so a
// position can be found by distance. Build it, use it, free it.
typedef struct {
    Vector3 *pos, *dir;      // n samples: where, and the unit direction there
    float   *dist;           // distance along the curve at each sample
    int      n;
    float    length;
    bool     closed;
    float   *at_point;       // distance at each control point (count + 1 entries; the last is the length when closed)
    int      point_count;
} SplineLine;

// step: roughly how far apart samples are (metres; 0 = 0.25); a curve gets at least 8 samples a segment
bool  SplineLine_Build(SplineLine *line, const CSpline *s, float step);
void  SplineLine_Free(SplineLine *line);
// Where distance d is (past the ends: clamped, or wrapped when closed). dir may be NULL.
void  SplineLine_At(const SplineLine *line, float d, Vector3 *pos, Vector3 *dir);
// The distance along the curve of the point nearest to p; *at gets that point (may be NULL)
float SplineLine_Closest(const SplineLine *line, Vector3 p, Vector3 *at);

// Right (level, to the right of the direction) and up (across it) for a direction of travel;
// straight up or down has no right: X is used.
void  Spline_Frame(Vector3 dir, Vector3 *right, Vector3 *up);

// The entity's Spline put into the world: points and handles through its world matrix (m may be NULL).
// False if it has none.
bool Spline_ToWorld(const World *world, Entity entity, CSpline *out, Matrix *m);

// ---------- Scripts: the entity's curve in the world ----------

EB_SCRIPT int   Spline_PointCount(const World *world, Entity entity);          // 0 if it has no Spline
EB_SCRIPT bool  Spline_IsClosed(const World *world, Entity entity);
EB_SCRIPT float Spline_Length(const World *world, Entity entity);              // metres, in the world
// Where the entity's curve is a distance along it, and the unit direction it runs there. False if it has no curve.
EB_SCRIPT bool  Spline_PointAt(const World *world, Entity entity, float distance, Vector3 *position, Vector3 *direction);
// The point on the entity's curve nearest to a world point: how far along it is, and where. False if it has no curve.
EB_SCRIPT bool  Spline_Closest(const World *world, Entity entity, Vector3 point, float *distance, Vector3 *position);
// Control point number (from 1) in the world; zero when there is none
EB_SCRIPT Vector3 Spline_Point(const World *world, Entity entity, int number);
EB_SCRIPT bool  Spline_SetPoint(World *world, Entity entity, int number, Vector3 position);   // moves a control point (world position)
EB_SCRIPT bool  Spline_AddPoint(World *world, Entity entity, Vector3 position);                // at the end
EB_SCRIPT bool  Spline_RemovePoint(World *world, Entity entity, int number);

#endif
