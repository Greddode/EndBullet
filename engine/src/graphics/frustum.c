#include "engine/frustum.h"
#include "engine/render.h"
#include <math.h>
#include <raymath.h>

static FrustumPlane make(float a, float b, float c, float d) {
    float len = sqrtf(a * a + b * b + c * c);
    if (len < 1e-12f) return (FrustumPlane){ 0, 0, 0, 1 };            // degenerate: everything is inside
    return (FrustumPlane){ a / len, b / len, c / len, d / len };
}

// A point is inside when its clip coordinates satisfy -w <= x, y, z <= w. With raylib's matrices
// (clip = point * M), clip.x is m0 x + m4 y + m8 z + m12, and so on.
Frustum Frustum_FromMatrix(Matrix m) {
    Frustum f;
    f.p[0] = make(m.m3 + m.m0, m.m7 + m.m4, m.m11 + m.m8,  m.m15 + m.m12);    // left:   w + x
    f.p[1] = make(m.m3 - m.m0, m.m7 - m.m4, m.m11 - m.m8,  m.m15 - m.m12);    // right:  w - x
    f.p[2] = make(m.m3 + m.m1, m.m7 + m.m5, m.m11 + m.m9,  m.m15 + m.m13);    // bottom: w + y
    f.p[3] = make(m.m3 - m.m1, m.m7 - m.m5, m.m11 - m.m9,  m.m15 - m.m13);    // top:    w - y
    f.p[4] = make(m.m3 + m.m2, m.m7 + m.m6, m.m11 + m.m10, m.m15 + m.m14);    // near:   w + z
    f.p[5] = make(m.m3 - m.m2, m.m7 - m.m6, m.m11 - m.m10, m.m15 - m.m14);    // far:    w - z
    return f;
}

Frustum Frustum_Current(void) { return Frustum_FromMatrix(MatrixMultiply(Render_View(), Render_Projection())); }

bool Frustum_SeesBox(const Frustum *f, BoundingBox b) {
    for (int i = 0; i < 6; i++) {
        const FrustumPlane *p = &f->p[i];
        // the corner furthest along the plane's normal: if even that is outside, the box is
        float x = p->a >= 0 ? b.max.x : b.min.x, y = p->b >= 0 ? b.max.y : b.min.y, z = p->c >= 0 ? b.max.z : b.min.z;
        if (p->a * x + p->b * y + p->c * z + p->d < 0) return false;
    }
    return true;
}

bool Frustum_SeesSphere(const Frustum *f, Vector3 c, float r) {
    for (int i = 0; i < 6; i++)
        if (f->p[i].a * c.x + f->p[i].b * c.y + f->p[i].c * c.z + f->p[i].d < -r) return false;
    return true;
}
