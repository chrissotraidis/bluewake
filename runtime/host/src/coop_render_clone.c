// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_render_clone.h"

#include <math.h>

bool bluewake_coop_clone_can_replace_native_draw(
    bool model_exists, bool model_valid, bool pose_matches_local_rig) {
    return model_exists && model_valid && pose_matches_local_rig;
}

bool bluewake_coop_clone_is_well_behind_camera(
    const float eye[3], const float center[3], const float position[3]) {
    if (eye == NULL || center == NULL || position == NULL)
        return false;

    float view[3];
    float to_player[3];
    float view_length_squared = 0.0f;
    float player_length_squared = 0.0f;
    float dot = 0.0f;
    for (unsigned axis = 0u; axis < 3u; ++axis) {
        if (!isfinite(eye[axis]) || !isfinite(center[axis]) ||
            !isfinite(position[axis]))
            return false;
        view[axis] = center[axis] - eye[axis];
        to_player[axis] = position[axis] - eye[axis];
        view_length_squared += view[axis] * view[axis];
        player_length_squared += to_player[axis] * to_player[axis];
        dot += view[axis] * to_player[axis];
    }

    // Fail open when the camera is degenerate, or when the clone is very
    // close to the eye where its body may cross the camera plane.
    if (!isfinite(view_length_squared) || !isfinite(player_length_squared) ||
        !isfinite(dot) || view_length_squared <= 0.0f ||
        player_length_squared <= 1.0f || dot >= 0.0f)
        return false;

    // Keep a generous angular margin: cull only when cos(angle) <= -0.25
    // (more than 104 degrees from view-forward), not at the side plane.
    return dot * dot >= 0.0625f * view_length_squared *
                            player_length_squared;
}
