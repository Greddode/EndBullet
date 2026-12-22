// Tests for snap.c: grid, rotation and scale steps, and what Ctrl does.
#include "test.h"
#include "viewport/snap.h"
#include <math.h>

static int near(float a, float b) { return fabsf(a - b) < 1e-4f; }

TEST(steps) {
    CHECK(near(Snap_Step(0.74f, 0.5f), 0.5f));
    CHECK(near(Snap_Step(0.76f, 0.5f), 1.0f));
    CHECK(near(Snap_Step(-0.3f, 0.5f), -0.5f));
    CHECK(near(Snap_Step(0.3f, 0), 0.3f));            // no step: unchanged
}

TEST(ctrl_flips_the_toggle) {
    CHECK(!Snap_Active(false, false));
    CHECK(Snap_Active(false, true));
    CHECK(Snap_Active(true, false));
    CHECK(!Snap_Active(true, true));
}

TEST(move_to_the_world_grid) {
    // starting off the grid at 0.3: a world grid lands on 1.0, relative steps keep the 0.3 offset
    CHECK(near(0.3f + Snap_Move(0.6f, 0.3f, 0.5f, true), 1.0f));
    CHECK(near(0.3f + Snap_Move(0.6f, 0.3f, 0.5f, false), 0.8f));
    CHECK(near(5.0f + Snap_Move(-0.1f, 5.0f, 1.0f, true), 5.0f));
}

TEST(rotation_steps) {
    float r = Snap_Rotate(0.30f, 15);                  // 17.2 degrees: 15
    CHECK(near(r, 15 * 3.14159265f / 180));
    CHECK(near(Snap_Rotate(1.0f, 0), 1.0f));
    CHECK(near(Snap_Rotate(1.6f, 90), 3.14159265f / 2));
}

TEST(scale_never_collapses) {
    CHECK(near(Snap_Scale(1.04f, 0.1f), 1.0f));
    CHECK(near(Snap_Scale(0.01f, 0.1f), 0.1f));
    CHECK(near(Snap_Scale(-1.0f, 0.25f), 0.25f));
}

int main(void) {
    RUN(steps);
    RUN(ctrl_flips_the_toggle);
    RUN(move_to_the_world_grid);
    RUN(rotation_steps);
    RUN(scale_never_collapses);
    return TEST_RESULT();
}
