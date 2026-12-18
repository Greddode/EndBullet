// Frustum culling: a box in view, behind, beside, too far and too near.
#include "test.h"
#include "engine/frustum.h"
#include <raymath.h>

static BoundingBox box_at(float x, float y, float z, float r) {
    return (BoundingBox){ { x - r, y - r, z - r }, { x + r, y + r, z + r } };
}

TEST(perspective_view) {
    Matrix view = MatrixLookAt((Vector3){ 0, 0, 0 }, (Vector3){ 0, 0, -1 }, (Vector3){ 0, 1, 0 });
    Matrix proj = MatrixPerspective(60.0 * DEG2RAD, 16.0 / 9.0, 0.1, 100.0);
    Frustum f = Frustum_FromMatrix(MatrixMultiply(view, proj));
    CHECK(Frustum_SeesBox(&f, box_at(0, 0, -10, 1)));          // ahead
    CHECK(!Frustum_SeesBox(&f, box_at(0, 0, 10, 1)));          // behind
    CHECK(!Frustum_SeesBox(&f, box_at(30, 0, -10, 1)));        // far to the right
    CHECK(!Frustum_SeesBox(&f, box_at(-30, 0, -10, 1)));       // far to the left
    CHECK(!Frustum_SeesBox(&f, box_at(0, 30, -10, 1)));        // far above
    CHECK(!Frustum_SeesBox(&f, box_at(0, -30, -10, 1)));       // far below
    CHECK(!Frustum_SeesBox(&f, box_at(0, 0, -200, 1)));        // beyond the far plane
    CHECK(Frustum_SeesBox(&f, box_at(0, 0, -99, 2)));          // straddling the far plane
    CHECK(Frustum_SeesBox(&f, box_at(5, 0, -10, 1)));          // a bit to the right, still in view
    CHECK(Frustum_SeesBox(&f, (BoundingBox){ { -500, -1, -500 }, { 500, 1, 500 } }));   // a big floor around the camera
    CHECK(Frustum_SeesSphere(&f, (Vector3){ 0, 0, -10 }, 1));
    CHECK(!Frustum_SeesSphere(&f, (Vector3){ 0, 0, 10 }, 1));
}

TEST(turned_and_moved_view) {
    Matrix view = MatrixLookAt((Vector3){ 100, 5, 100 }, (Vector3){ 110, 5, 100 }, (Vector3){ 0, 1, 0 });    // looks along +X
    Matrix proj = MatrixPerspective(90.0 * DEG2RAD, 1.0, 0.1, 50.0);
    Frustum f = Frustum_FromMatrix(MatrixMultiply(view, proj));
    CHECK(Frustum_SeesBox(&f, box_at(120, 5, 100, 1)));
    CHECK(!Frustum_SeesBox(&f, box_at(80, 5, 100, 1)));
    CHECK(!Frustum_SeesBox(&f, box_at(120, 5, 160, 1)));
    CHECK(!Frustum_SeesBox(&f, box_at(0, 0, 0, 1)));
}

TEST(orthographic_view) {                                       // a shadow map's view: a box under the light
    Matrix view = MatrixLookAt((Vector3){ 0, 50, 0 }, (Vector3){ 0, 0, 0 }, (Vector3){ 0, 0, -1 });
    Matrix proj = MatrixOrtho(-20, 20, -20, 20, 0.1, 200);
    Frustum f = Frustum_FromMatrix(MatrixMultiply(view, proj));
    CHECK(Frustum_SeesBox(&f, box_at(5, 0, 5, 1)));
    CHECK(!Frustum_SeesBox(&f, box_at(60, 0, 0, 1)));
    CHECK(!Frustum_SeesBox(&f, box_at(0, 120, 0, 1)));           // behind the light
}

int main(void) {
    RUN(perspective_view);
    RUN(turned_and_moved_view);
    RUN(orthographic_view);
    return TEST_RESULT();
}
