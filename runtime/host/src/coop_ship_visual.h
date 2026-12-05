// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_SHIP_VISUAL_H
#define BLUEWAKE_COOP_SHIP_VISUAL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef struct BlueWakeCoopShipVisualRange {
    uint32_t address;
    uint32_t size;
} BlueWakeCoopShipVisualRange;

// A remote Red Lions visual pass recalculates its own body and sail/head
// models. Never let those calculations run on a protected actor model or on
// the same model twice: that would overwrite another actor's joint matrices.
bool bluewake_coop_ship_visual_models_are_isolated(
    uint32_t body_model, uint32_t head_model,
    const uint32_t* protected_models, size_t protected_model_count);

// Distinct model objects can still point at the same writable J3D joint
// matrices. Check storage ranges as well as object identity before recalcing.
bool bluewake_coop_ship_visual_ranges_are_isolated(
    BlueWakeCoopShipVisualRange body,
    BlueWakeCoopShipVisualRange head,
    const BlueWakeCoopShipVisualRange* protected_ranges,
    size_t protected_range_count);

// Verify that a joint matrix is inside the model's allocated matrix block.
// J3D matrices are 3x4 float transforms (0x30 bytes each).
bool bluewake_coop_ship_visual_range_contains_joint(
    BlueWakeCoopShipVisualRange matrices, uint32_t joint_index);

#endif
