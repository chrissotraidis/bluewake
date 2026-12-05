// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_RENDER_CLONE_H
#define BLUEWAKE_COOP_RENDER_CLONE_H

#include <stdbool.h>

/* A remote J3D clone may replace the native actor draw only when the clone
 * has a validated model and a pose compatible with the active local rig. */
bool bluewake_coop_clone_can_replace_native_draw(
    bool model_exists, bool model_valid, bool pose_matches_local_rig);

/* Conservative camera-space rejection for remote clone draws. Returns true
 * only when the model origin is well behind the camera; invalid or near-camera
 * inputs fail open so the player remains visible. */
bool bluewake_coop_clone_is_well_behind_camera(
    const float eye[3], const float center[3], const float position[3]);

#endif
