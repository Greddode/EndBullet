#ifndef ENGINE_FRUSTUM_H
#define ENGINE_FRUSTUM_H
// A view frustum as six planes, for skipping what cannot be seen. Built from the current
// view and projection (render.h); a box is "visible" unless it is wholly outside a plane
// (a box is never wrongly dropped, only sometimes kept when it is close to the edge).
#include <raylib.h>
#include <stdbool.h>

typedef struct { float a, b, c, d; } FrustumPlane;      // a x + b y + c z + d >= 0 is inside
typedef struct { FrustumPlane p[6]; } Frustum;          // left, right, bottom, top, near, far

// view_projection = MatrixMultiply(view, projection), raylib's order
Frustum Frustum_FromMatrix(Matrix view_projection);
Frustum Frustum_Current(void);                          // from Render_View and Render_Projection
bool    Frustum_SeesBox(const Frustum *f, BoundingBox box);
bool    Frustum_SeesSphere(const Frustum *f, Vector3 centre, float radius);
#endif
