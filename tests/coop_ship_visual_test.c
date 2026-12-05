// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_ship_visual.h"

#include <assert.h>

int main(void) {
    const uint32_t protected_models[] = {
        0x81001000u, 0x81002000u, 0x83001000u, 0x83002000u, 0u};
    assert(bluewake_coop_ship_visual_models_are_isolated(
        0x82001000u, 0x82002000u, protected_models, 5u));

    // Recalculating the boat body or sail through a Link clone would replace
    // that rider's J3D node matrices and produce stretched limbs/attachments.
    assert(!bluewake_coop_ship_visual_models_are_isolated(
        protected_models[0], 0x82002000u, protected_models, 5u));
    assert(!bluewake_coop_ship_visual_models_are_isolated(
        0x82001000u, protected_models[1], protected_models, 5u));
    assert(!bluewake_coop_ship_visual_models_are_isolated(
        protected_models[2], 0x82002000u, protected_models, 5u));
    assert(!bluewake_coop_ship_visual_models_are_isolated(
        0x82001000u, protected_models[3], protected_models, 5u));
    assert(!bluewake_coop_ship_visual_models_are_isolated(
        0x82001000u, 0x82001000u, protected_models, 5u));
    assert(!bluewake_coop_ship_visual_models_are_isolated(
        0u, 0x82002000u, protected_models, 5u));
    assert(!bluewake_coop_ship_visual_models_are_isolated(
        0x82001000u, 0x82002000u, NULL, 1u));
    assert(bluewake_coop_ship_visual_models_are_isolated(
        0x82001000u, 0x82002000u, NULL, 0u));

    // Distinct J3DModel objects are unsafe if their writable joint matrix
    // storage aliases a Link or another boat model.
    const BlueWakeCoopShipVisualRange protected_ranges[] = {
        {0x90000000u, 0x180u}, {0x90001000u, 0x90u}};
    assert(bluewake_coop_ship_visual_ranges_are_isolated(
        (BlueWakeCoopShipVisualRange){0x91000000u, 0x180u},
        (BlueWakeCoopShipVisualRange){0x91001000u, 0x90u},
        protected_ranges, 2u));
    assert(!bluewake_coop_ship_visual_ranges_are_isolated(
        (BlueWakeCoopShipVisualRange){0x90000030u, 0x60u},
        (BlueWakeCoopShipVisualRange){0x91001000u, 0x90u},
        protected_ranges, 2u));
    // A boat's SetBaseTRM writes model+0x24, and the sail attachment path
    // writes the sail model's base matrix. Those ranges must also stay clear
    // of Link's writable joint matrices, even when model objects differ.
    const BlueWakeCoopShipVisualRange link_joint_matrices =
        {0x90000000u, 0x180u};
    const BlueWakeCoopShipVisualRange link_base_matrix =
        {0x90001000u, 0x30u};
    assert(!bluewake_coop_ship_visual_ranges_are_isolated(
        (BlueWakeCoopShipVisualRange){0x90000030u, 0x30u},
        (BlueWakeCoopShipVisualRange){0x91001000u, 0x90u},
        &link_joint_matrices, 1u));
    assert(!bluewake_coop_ship_visual_ranges_are_isolated(
        (BlueWakeCoopShipVisualRange){0x91000000u, 0x180u},
        (BlueWakeCoopShipVisualRange){0x90001010u, 0x30u},
        &link_base_matrix, 1u));
    // The body and sail have independent model records, but a bad J3D
    // allocation can still alias a base transform with the other model's
    // joint-matrix block.
    assert(!bluewake_coop_ship_visual_ranges_are_isolated(
        (BlueWakeCoopShipVisualRange){0x92000000u, 0x30u},
        (BlueWakeCoopShipVisualRange){0x92000020u, 0x90u},
        NULL, 0u));
    assert(bluewake_coop_ship_visual_ranges_are_isolated(
        (BlueWakeCoopShipVisualRange){0x92000000u, 0x30u},
        (BlueWakeCoopShipVisualRange){0x92000030u, 0x90u},
        NULL, 0u));
    assert(!bluewake_coop_ship_visual_ranges_are_isolated(
        (BlueWakeCoopShipVisualRange){0x91000000u, 0x180u},
        (BlueWakeCoopShipVisualRange){0x91000120u, 0x90u},
        NULL, 0u));
    assert(!bluewake_coop_ship_visual_ranges_are_isolated(
        (BlueWakeCoopShipVisualRange){0xFFFFFFF0u, 0x40u},
        (BlueWakeCoopShipVisualRange){0x91001000u, 0x90u},
        NULL, 0u));

    // The Red Lions head/sail base is attached to body joint 4. Guest RAM
    // validity alone is insufficient: the joint must be inside this model's
    // allocated matrix block, or unrelated data can become its transform.
    assert(bluewake_coop_ship_visual_range_contains_joint(
        (BlueWakeCoopShipVisualRange){0x93000000u, 0xF0u}, 4u));
    assert(!bluewake_coop_ship_visual_range_contains_joint(
        (BlueWakeCoopShipVisualRange){0x93000000u, 0xF0u}, 5u));
    assert(!bluewake_coop_ship_visual_range_contains_joint(
        (BlueWakeCoopShipVisualRange){0x93000000u, 0xE0u}, 4u));
    assert(!bluewake_coop_ship_visual_range_contains_joint(
        (BlueWakeCoopShipVisualRange){0xFFFFFFF0u, 0x40u}, 0u));
    assert(!bluewake_coop_ship_visual_range_contains_joint(
        (BlueWakeCoopShipVisualRange){0u, 0xF0u}, 4u));
    return 0;
}
