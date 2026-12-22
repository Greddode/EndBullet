#ifndef ENGINE_DRAW3D_H
#define ENGINE_DRAW3D_H
// Lines and simple solids in 3D, for tools and debug views (the editor's handles, collider
// and camera outlines, brushes; a game's debug drawing). They go into eb_render's batch
// (render.h) with its current view, projection and state, and are drawn in order with meshes.
//
// UNSTABLE: not versioned, no ABI promise (see render.h).
#include <raylib.h>

void Draw3D_Line(Vector3 a, Vector3 b, Color c);
void Draw3D_WireBox(BoundingBox box, Color c);
void Draw3D_Circle(Vector3 center, Vector3 axis_u, Vector3 axis_v, float radius, int segments, Color c);   // in the plane of u and v (unit vectors)
void Draw3D_Grid(int slices, float spacing);                     // on y = 0, centred on the origin
void Draw3D_Cube(Vector3 center, Vector3 size, Color c);         // solid, axis-aligned
void Draw3D_Sphere(Vector3 center, float radius, Color c);       // solid
void Draw3D_Cylinder(Vector3 a, Vector3 b, float radius_a, float radius_b, int sides, Color c);   // solid, capped; radius 0 makes a cone

#endif
