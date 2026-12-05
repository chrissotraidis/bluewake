// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_ship_visual.h"

bool bluewake_coop_ship_visual_models_are_isolated(
    uint32_t body_model, uint32_t head_model,
    const uint32_t* protected_models, size_t protected_model_count) {
    if (body_model == 0u || head_model == 0u || body_model == head_model ||
        (protected_model_count != 0u && protected_models == NULL))
        return false;

    for (size_t i = 0u; i < protected_model_count; ++i) {
        const uint32_t protected_model = protected_models[i];
        if (protected_model != 0u &&
            (body_model == protected_model || head_model == protected_model))
            return false;
    }
    return true;
}

static bool ranges_overlap(BlueWakeCoopShipVisualRange left,
                           BlueWakeCoopShipVisualRange right) {
    if (left.address == 0u || left.size == 0u || right.address == 0u ||
        right.size == 0u || left.address > UINT32_MAX - left.size ||
        right.address > UINT32_MAX - right.size)
        return true;
    return left.address < right.address + right.size &&
           right.address < left.address + left.size;
}

bool bluewake_coop_ship_visual_ranges_are_isolated(
    BlueWakeCoopShipVisualRange body,
    BlueWakeCoopShipVisualRange head,
    const BlueWakeCoopShipVisualRange* protected_ranges,
    size_t protected_range_count) {
    if (protected_range_count != 0u && protected_ranges == NULL)
        return false;
    if (ranges_overlap(body, head))
        return false;
    for (size_t i = 0u; i < protected_range_count; ++i) {
        if (ranges_overlap(body, protected_ranges[i]) ||
            ranges_overlap(head, protected_ranges[i]))
            return false;
    }
    return true;
}

bool bluewake_coop_ship_visual_range_contains_joint(
    BlueWakeCoopShipVisualRange matrices, uint32_t joint_index) {
    const uint32_t matrix_size = 0x30u;
    if (matrices.address == 0u || matrices.size == 0u ||
        matrices.address > UINT32_MAX - matrices.size ||
        joint_index > UINT32_MAX / matrix_size)
        return false;
    const uint32_t offset = joint_index * matrix_size;
    return offset <= matrices.size &&
           matrix_size <= matrices.size - offset;
}
