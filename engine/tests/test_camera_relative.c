// Tests for r_camera_relative (engine/render/src/render_draw.c): far from the origin the mvp is
// built with the camera at the origin, so a vertex lands where exact arithmetic puts it.
#include "test.h"
#include <raylib.h>
#include <raymath.h>
#include <math.h>
#include <stdio.h>

bool r_view_eye(Matrix view, double eye[3]);
Matrix r_view_without_eye(Matrix view);
bool r_camera_relative(Matrix model, Matrix view, Matrix *model_out, Matrix *view_out);

// Two points 20 m in front of the camera, in different chunks. What matters on screen is where they
// are against each other (the camera's own float rounding shifts both the same), so the error is
// how far the gap between them is from the exact gap.
static Vector3 through(Matrix model, Matrix view, int cx, int cy, int cz, double vx, double vy, double vz) {
    (void)model;
    Vector3 local = { (float)(vx - cx), (float)(vy - cy), (float)(vz - cz) };
    return Vector3Transform(local, MatrixMultiply(MatrixTranslate((float)cx, (float)cy, (float)cz), view));
}

static void trial(double dist, double *old_err, double *new_err) {
    *old_err = *new_err = 0;
    for (int t = 0; t < 400; t++) {
        double a = t * 0.0071;
        double ex = dist + 37.1 * sin(a * 7), ey = dist * 0.5 + 1.7, ez = dist + 11.9 * cos(a * 3);
        double dx = cos(a), dz = sin(a);
        Vector3 eye = { (float)ex, (float)ey, (float)ez };
        Matrix view = MatrixLookAt(eye, (Vector3){ (float)(ex + dx), (float)ey, (float)(ez + dz) }, (Vector3){ 0, 1, 0 });
        double v[2][3] = { { ex + dx * 20, ey, ez + dz * 20 }, { ex + dx * 20 + 9.3, ey + 2.5, ez + dz * 20 - 7.1 } };
        Vector3 po[2], pn[2];
        double q[2][3];
        for (int k = 0; k < 2; k++) {
            int cx = (int)floor(v[k][0] / 16) * 16, cy = (int)floor(v[k][1] / 16) * 16, cz = (int)floor(v[k][2] / 16) * 16;
            po[k] = through(MatrixIdentity(), view, cx, cy, cz, v[k][0], v[k][1], v[k][2]);
            Matrix m = MatrixTranslate((float)cx, (float)cy, (float)cz), m2, v2;
            CHECK(r_camera_relative(m, view, &m2, &v2));
            Vector3 local = { (float)(v[k][0] - cx), (float)(v[k][1] - cy), (float)(v[k][2] - cz) };
            pn[k] = Vector3Transform(local, MatrixMultiply(m2, v2));
            double rx = v[k][0] - ex, ry = v[k][1] - ey, rz = v[k][2] - ez;
            q[k][0] = view.m0*rx + view.m4*ry + view.m8*rz;
            q[k][1] = view.m1*rx + view.m5*ry + view.m9*rz;
            q[k][2] = view.m2*rx + view.m6*ry + view.m10*rz;
        }
        double eo = 0, en = 0;
        const float *a0 = &po[0].x, *a1 = &po[1].x, *b0 = &pn[0].x, *b1 = &pn[1].x;
        for (int i = 0; i < 3; i++) {
            double gap = q[1][i] - q[0][i];
            eo = fmax(eo, fabs((a1[i] - a0[i]) - gap));
            en = fmax(en, fabs((b1[i] - b0[i]) - gap));
        }
        if (eo > *old_err) *old_err = eo;
        if (en > *new_err) *new_err = en;
    }
}

TEST(far_from_the_origin_is_exact_to_a_hundredth_of_a_millimetre) {
    double dists[] = { 5000, 50000, 500000 };
    for (int i = 0; i < 3; i++) {
        double o, n;
        trial(dists[i], &o, &n);
        CHECK(n < 1e-4);
        CHECK(n < o);
        printf("  %7.0f m: old %.5f m, new %.6f m\n", dists[i], o, n);
    }
}

TEST(near_the_origin_nothing_changes) {
    Matrix view = MatrixLookAt((Vector3){ 10, 5, 10 }, (Vector3){ 0, 0, 0 }, (Vector3){ 0, 1, 0 });
    Matrix m2, v2;
    CHECK(!r_camera_relative(MatrixIdentity(), view, &m2, &v2));
}

TEST(a_view_that_is_not_a_camera_is_left_alone) {
    Matrix view = MatrixScale(2, 2, 2);
    view.m12 = 90000;
    Matrix m2, v2;
    CHECK(!r_camera_relative(MatrixIdentity(), view, &m2, &v2));
}

TEST(the_eye_is_found_from_the_view) {
    Matrix view = MatrixLookAt((Vector3){ 123456.0f, 789.0f, -45678.0f }, (Vector3){ 123400.0f, 800.0f, -45600.0f }, (Vector3){ 0, 1, 0 });
    double eye[3];
    CHECK(r_view_eye(view, eye));
    CHECK_NEAR(eye[0], 123456.0, 0.05);
    CHECK_NEAR(eye[1], 789.0, 0.05);
    CHECK_NEAR(eye[2], -45678.0, 0.05);
    Matrix bare = r_view_without_eye(view);
    CHECK_NEAR(bare.m12 + bare.m13 + bare.m14, 0.0, 0.0);
    CHECK_NEAR(bare.m0, view.m0, 0.0);
}

int main(void) {
    RUN(the_eye_is_found_from_the_view);
    RUN(far_from_the_origin_is_exact_to_a_hundredth_of_a_millimetre);
    RUN(near_the_origin_nothing_changes);
    RUN(a_view_that_is_not_a_camera_is_left_alone);
    return TEST_RESULT();
}
