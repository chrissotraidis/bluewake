// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_render_clone.h"

#include <stdio.h>

static unsigned g_failures;

static void check(bool expected, bool actual, const char* name) {
    if (expected == actual)
        return;
    fprintf(stderr, "%s: expected %u, got %u\n", name,
            expected ? 1u : 0u, actual ? 1u : 0u);
    ++g_failures;
}

int main(void) {
    check(true, bluewake_coop_clone_can_replace_native_draw(true, true, true),
          "ready clone replaces native draw");
    check(false, bluewake_coop_clone_can_replace_native_draw(false, true, true),
          "missing clone keeps native draw");
    check(false, bluewake_coop_clone_can_replace_native_draw(true, false, true),
          "invalid guest model keeps native draw");
    check(false, bluewake_coop_clone_can_replace_native_draw(true, true, false),
          "pose mismatch keeps native draw");
    check(false, bluewake_coop_clone_can_replace_native_draw(false, false, false),
          "all clone prerequisites fail closed");
    const float eye[3] = {0.0f, 0.0f, 0.0f};
    const float center[3] = {0.0f, 0.0f, 1.0f};
    const float behind[3] = {0.0f, 0.0f, -5.0f};
    const float in_front[3] = {0.0f, 0.0f, 5.0f};
    const float to_side[3] = {5.0f, 0.0f, 0.0f};
    const float near_behind[3] = {0.0f, 0.0f, -0.5f};
    check(true, bluewake_coop_clone_is_well_behind_camera(
                    eye, center, behind),
          "distant clone well behind camera is culled");
    check(false, bluewake_coop_clone_is_well_behind_camera(
                     eye, center, in_front),
          "clone in front of camera is retained");
    check(false, bluewake_coop_clone_is_well_behind_camera(
                     eye, center, to_side),
          "clone beside camera is retained");
    check(false, bluewake_coop_clone_is_well_behind_camera(
                     eye, center, near_behind),
          "clone near camera is retained");
    check(false, bluewake_coop_clone_is_well_behind_camera(
                     NULL, center, behind),
          "invalid camera data fails open");
    return g_failures == 0u ? 0 : 1;
}
