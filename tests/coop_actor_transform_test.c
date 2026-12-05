// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_transform.h"

#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>

enum { GUEST_BASE = 0x80001000u, GUEST_BYTES = 0x500u };

static uint32_t f32_bits(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static float bits_f32(uint32_t bits) {
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

typedef struct FakeGuestMemory {
    uint8_t bytes[GUEST_BYTES];
    unsigned writes;
    uint8_t checked_ranges;
} FakeGuestMemory;

static bool range_check(void* context, uint32_t address, uint32_t size) {
    FakeGuestMemory* memory = (FakeGuestMemory*)context;
    if (memory == NULL || address < GUEST_BASE || size > GUEST_BYTES)
        return false;
    const uint32_t actor = GUEST_BASE + 0x40u;
    if (address == actor + 0x1E4u && size == 0x18u)
        memory->checked_ranges |= 1u << 0;
    if (address == actor + 0x1F8u && size == 0x0Cu)
        memory->checked_ranges |= 1u << 1;
    if (address == actor + 0x206u && size == 0x0Cu)
        memory->checked_ranges |= 1u << 2;
    if (address == actor + 0x220u && size == 0x0Cu)
        memory->checked_ranges |= 1u << 3;
    if (address == actor + 0x254u && size == 4u)
        memory->checked_ranges |= 1u << 4;
    if (address == actor + 0x284u && size == 2u)
        memory->checked_ranges |= 1u << 5;
    const uint32_t offset = address - GUEST_BASE;
    return offset <= GUEST_BYTES - size;
}

static void write8(void* context, uint32_t address, uint8_t value) {
    FakeGuestMemory* memory = (FakeGuestMemory*)context;
    assert(range_check(context, address, 1u));
    memory->bytes[address - GUEST_BASE] = value;
    ++memory->writes;
}

static void write16(void* context, uint32_t address, uint16_t value) {
    write8(context, address, (uint8_t)(value >> 8));
    write8(context, address + 1u, (uint8_t)value);
}

static void write32(void* context, uint32_t address, uint32_t value) {
    write8(context, address, (uint8_t)(value >> 24));
    write8(context, address + 1u, (uint8_t)(value >> 16));
    write8(context, address + 2u, (uint8_t)(value >> 8));
    write8(context, address + 3u, (uint8_t)value);
}

static uint32_t read32(const FakeGuestMemory* memory, uint32_t address) {
    const uint8_t* bytes = &memory->bytes[address - GUEST_BASE];
    return ((uint32_t)bytes[0] << 24) | ((uint32_t)bytes[1] << 16) |
           ((uint32_t)bytes[2] << 8) | (uint32_t)bytes[3];
}

static uint16_t read16(const FakeGuestMemory* memory, uint32_t address) {
    const uint8_t* bytes = &memory->bytes[address - GUEST_BASE];
    return (uint16_t)(((uint16_t)bytes[0] << 8) | bytes[1]);
}

int main(void) {
    // Expanded logical actor snapshots make frames large; keep fixtures out
    // of the small Windows test-thread stack.
    static BlueWakeCoopFrame shared_spawn;
    memset(&shared_spawn, 0, sizeof(shared_spawn));
    BlueWakeCoopTransform spaced[BLUEWAKE_COOP_PLAYERS];
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        BlueWakeCoopTransform* peer = &shared_spawn.transforms[slot];
        peer->position_bits[0] = f32_bits(1000.0f);
        peer->position_bits[1] = f32_bits(25.0f);
        peer->position_bits[2] = f32_bits(-500.0f);
        peer->room = 44;
        peer->active = 1u;
        memcpy(peer->stage_name, "sea", 3u);
    }
    shared_spawn.sea_spawn_anchor = shared_spawn.transforms[0];
    for (uint8_t slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        assert(bluewake_coop_actor_spawn_spacing(&shared_spawn, slot,
                                                 &spaced[slot]));
        assert(spaced[slot].position_bits[1] ==
               shared_spawn.transforms[slot].position_bits[1]);
        // Facing straight along Z must not scatter owners across a narrow
        // bridge. Player 1 stays at the original spawn.
        assert(spaced[slot].position_bits[0] == f32_bits(1000.0f));
        assert(spaced[slot].position_bits[2] ==
               f32_bits(-500.0f + (float)slot * 1800.0f));
        if (slot == 0u) {
            assert(spaced[slot].yaw == shared_spawn.transforms[slot].yaw);
            assert(spaced[slot].shape_yaw ==
                   shared_spawn.transforms[slot].shape_yaw);
        } else {
            assert(spaced[slot].yaw == INT16_MIN);
            assert(spaced[slot].shape_yaw == INT16_MIN);
        }
    }
    for (unsigned first = 0; first < BLUEWAKE_COOP_PLAYERS; ++first)
        for (unsigned second = first + 1u;
             second < BLUEWAKE_COOP_PLAYERS; ++second)
            assert(spaced[first].position_bits[0] !=
                       spaced[second].position_bits[0] ||
                   spaced[first].position_bits[2] !=
                       spaced[second].position_bits[2]);

    // A client and its headless shard may reach spawn spacing with different
    // local positions/headings, and Player 1 may have moved since the first
    // sea snapshot. All copies must use the relay's immutable session anchor.
    static BlueWakeCoopFrame divergent_views;
    divergent_views = shared_spawn;
    divergent_views.transforms[0].position_bits[0] = f32_bits(5000.0f);
    divergent_views.transforms[0].position_bits[2] = f32_bits(7000.0f);
    divergent_views.transforms[0].shape_yaw = 0x4000;
    divergent_views.transforms[1].position_bits[0] = f32_bits(9000.0f);
    divergent_views.transforms[1].position_bits[2] = f32_bits(10000.0f);
    divergent_views.transforms[1].shape_yaw = 0x2000;
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        assert(bluewake_coop_actor_spawn_spacing(
            &divergent_views, slot, &spaced[slot]));
        assert(spaced[slot].position_bits[0] == f32_bits(1000.0f));
        assert(spaced[slot].position_bits[2] ==
               f32_bits(-500.0f + (float)slot * 1800.0f));
        if (slot != 0u) {
            assert(spaced[slot].yaw == INT16_MIN);
            assert(spaced[slot].shape_yaw == INT16_MIN);
        }
    }

    static BlueWakeCoopFrame split_rooms;
    split_rooms = shared_spawn;
    split_rooms.transforms[3].room = 45;
    assert(bluewake_coop_actor_spawn_spacing(
        &split_rooms, 1u, &spaced[1]));
    assert(spaced[1].position_bits[2] == f32_bits(-500.0f + 1800.0f));

    // The opposite heading is a half-turn modulo 16-bit angles. Exercise
    // signed endpoints and values adjacent to the wrap boundary for every
    // sea slot; both actor and shape yaw must face back toward slot 0.
    const int16_t sea_headings[] = {INT16_MIN, INT16_MAX, -1, 0};
    const int16_t facing_origin[] = {0, -1, INT16_MAX, INT16_MIN};
    for (unsigned heading_index = 0u;
         heading_index < sizeof(sea_headings) / sizeof(sea_headings[0]);
         ++heading_index) {
        static BlueWakeCoopFrame wrapped_heading;
        wrapped_heading = shared_spawn;
        for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
            wrapped_heading.transforms[slot].yaw = (int16_t)(1000 + slot);
            wrapped_heading.transforms[slot].shape_yaw =
                sea_headings[heading_index];
        }
        wrapped_heading.sea_spawn_anchor.shape_yaw =
            sea_headings[heading_index];
        for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
            assert(bluewake_coop_actor_spawn_spacing(
                &wrapped_heading, slot, &spaced[slot]));
            if (slot == 0u) {
                assert(spaced[slot].yaw == 1000);
                assert(spaced[slot].shape_yaw == sea_headings[heading_index]);
            } else {
                assert(spaced[slot].yaw == facing_origin[heading_index]);
                assert(spaced[slot].shape_yaw ==
                       facing_origin[heading_index]);
            }
        }
    }

    static BlueWakeCoopFrame solo;
    memset(&solo, 0, sizeof(solo));
    solo.transforms[2] = shared_spawn.transforms[2];
    assert(!bluewake_coop_actor_spawn_spacing(&solo, 2u, &spaced[2]));
    assert(!bluewake_coop_actor_spawn_spacing(&solo, 0u, &spaced[0]));

    // Never fall back to a live Player 1 transform when the stable sea anchor
    // is missing or belongs to a different stage. Different client/simulator
    // snapshots would otherwise silently choose different spawn targets.
    static BlueWakeCoopFrame no_sea_anchor;
    no_sea_anchor = shared_spawn;
    memset(&no_sea_anchor.sea_spawn_anchor, 0,
           sizeof(no_sea_anchor.sea_spawn_anchor));
    no_sea_anchor.transforms[0].position_bits[0] = f32_bits(5000.0f);
    no_sea_anchor.transforms[0].position_bits[2] = f32_bits(7000.0f);
    assert(!bluewake_coop_actor_spawn_spacing(&no_sea_anchor, 1u,
                                              &spaced[1]));
    no_sea_anchor.sea_spawn_anchor = shared_spawn.sea_spawn_anchor;
    memcpy(no_sea_anchor.sea_spawn_anchor.stage_name, "Outset", 6u);
    assert(!bluewake_coop_actor_spawn_spacing(&no_sea_anchor, 1u,
                                              &spaced[1]));

    // Stage matching is exact: sea_T is not the canonical sea stage and
    // therefore uses ordinary land spacing without consulting the sea anchor.
    static BlueWakeCoopFrame sea_t_spawn;
    sea_t_spawn = shared_spawn;
    memset(sea_t_spawn.sea_spawn_anchor.stage_name, 0,
           sizeof(sea_t_spawn.sea_spawn_anchor.stage_name));
    memcpy(sea_t_spawn.sea_spawn_anchor.stage_name, "sea_T", 5u);
    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        memcpy(sea_t_spawn.transforms[slot].stage_name, "sea_T", 5u);
    assert(bluewake_coop_actor_spawn_spacing(&sea_t_spawn, 1u, &spaced[1]));
    assert(spaced[1].position_bits[2] == f32_bits(-200.0f));
    sea_t_spawn.transforms[1] = shared_spawn.transforms[1];
    assert(!bluewake_coop_actor_spawn_spacing(&sea_t_spawn, 1u, &spaced[1]));

    // These coordinates are finite, but float ULPs at this magnitude exceed
    // the 1800-unit scatter distance. Spacing must fail instead of claiming
    // success while all four players collapse onto one position.
    static BlueWakeCoopFrame imprecise_spawn;
    imprecise_spawn = shared_spawn;
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        imprecise_spawn.transforms[slot].position_bits[0] =
            f32_bits(1.0e20f);
        imprecise_spawn.transforms[slot].position_bits[2] =
            f32_bits(1.0e20f);
    }
    imprecise_spawn.sea_spawn_anchor.position_bits[0] = f32_bits(1.0e20f);
    imprecise_spawn.sea_spawn_anchor.position_bits[2] = f32_bits(1.0e20f);
    assert(!bluewake_coop_actor_spawn_spacing(&imprecise_spawn, 1u,
                                              &spaced[1]));

    static BlueWakeCoopFrame land_spawn;
    land_spawn = shared_spawn;
    memcpy(land_spawn.transforms[0].stage_name, "Outset", 6u);
    memcpy(land_spawn.transforms[1].stage_name, "Outset", 6u);
    memcpy(land_spawn.transforms[2].stage_name, "Outset", 6u);
    memcpy(land_spawn.transforms[3].stage_name, "Outset", 6u);
    for (uint8_t slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        assert(bluewake_coop_actor_spawn_spacing(&land_spawn, slot,
                                                 &spaced[slot]));
        assert(spaced[slot].position_bits[2] ==
               f32_bits(-500.0f + (float)slot * 300.0f));
        assert(spaced[slot].yaw == land_spawn.transforms[slot].yaw);
        assert(spaced[slot].shape_yaw ==
               land_spawn.transforms[slot].shape_yaw);
    }

    const uint32_t boat_position[3] = {
        f32_bits(100000.0f), f32_bits(0.6f), f32_bits(14000.0f)};
    uint32_t shifted_boat[3] = {0u, 0u, 0u};
    assert(bluewake_coop_actor_spawn_translate_xz(
        boat_position, 0.0f, 1800.0f, shifted_boat));
    assert(shifted_boat[0] == boat_position[0]);
    assert(shifted_boat[1] == boat_position[1]);
    assert(shifted_boat[2] == f32_bits(15800.0f));
    assert(!bluewake_coop_actor_spawn_translate_xz(
        boat_position, 1.0f / 0.0f, 0.0f, shifted_boat));

    static BlueWakeCoopFrame overlapping_boats;
    memset(&overlapping_boats, 0, sizeof(overlapping_boats));
    for (uint8_t slot = 0u; slot < 2u; ++slot) {
        overlapping_boats.transforms[slot].active = 1u;
        overlapping_boats.transforms[slot].room = 26;
        overlapping_boats.transforms[slot].position_bits[0] =
            boat_position[0];
        overlapping_boats.transforms[slot].position_bits[1] =
            boat_position[1];
        overlapping_boats.transforms[slot].position_bits[2] =
            boat_position[2];
        memcpy(overlapping_boats.transforms[slot].stage_name, "sea", 3u);
    }
    overlapping_boats.sea_spawn_anchor = overlapping_boats.transforms[0];
    overlapping_boats.actor_count = 1u;
    overlapping_boats.actors[0].active = 1u;
    overlapping_boats.actors[0].owner_player = 1u;
    overlapping_boats.actors[0].profile_name = BLUEWAKE_COOP_SHIP_PROFILE;
    overlapping_boats.actors[0].room = 26;
    memcpy(overlapping_boats.actors[0].stage_name, "sea", 3u);
    memcpy(overlapping_boats.actors[0].position_bits, boat_position,
           sizeof(boat_position));
    float boat_delta_x = 0.0f;
    float boat_delta_z = 0.0f;
    assert(bluewake_coop_actor_boat_spawn_delta(
        &overlapping_boats, 1u, boat_position,
        &boat_delta_x, &boat_delta_z));
    assert(boat_delta_x == 0.0f);
    assert(boat_delta_z == 1800.0f);
    // Red Lions are stage-global; another owner's boat remains relevant even
    // when that owner's current room differs from the local Link's room.
    overlapping_boats.actors[0].room = 27;
    assert(bluewake_coop_actor_boat_spawn_delta(
        &overlapping_boats, 1u, boat_position,
        &boat_delta_x, &boat_delta_z));
    assert(boat_delta_z == 1800.0f);
    overlapping_boats.actors[0].room = 26;
    memcpy(overlapping_boats.transforms[1].stage_name, "sea_T", 5u);
    assert(!bluewake_coop_actor_boat_spawn_delta(
        &overlapping_boats, 1u, boat_position,
        &boat_delta_x, &boat_delta_z));
    memcpy(overlapping_boats.transforms[1].stage_name, "sea", 3u);
    overlapping_boats.actors[0].position_bits[2] = f32_bits(15800.0f);
    assert(!bluewake_coop_actor_boat_spawn_delta(
        &overlapping_boats, 1u, boat_position,
        &boat_delta_x, &boat_delta_z));

    uint32_t base_matrix[12] = {0};
    const int16_t no_rotation[3] = {0, 0, 0};
    assert(bluewake_coop_actor_base_matrix(
        boat_position, no_rotation, base_matrix));
    assert(base_matrix[0] == f32_bits(1.0f));
    assert(base_matrix[5] == f32_bits(1.0f));
    assert(base_matrix[10] == f32_bits(1.0f));
    assert(base_matrix[3] == boat_position[0]);
    assert(base_matrix[7] == boat_position[1]);
    assert(base_matrix[11] == boat_position[2]);
    const int16_t yaw_quarter_turn[3] = {0, 0x4000, 0};
    assert(bluewake_coop_actor_base_matrix(
        boat_position, yaw_quarter_turn, base_matrix));
    assert(fabsf(bits_f32(base_matrix[2]) - 1.0f) < 0.00001f);
    assert(fabsf(bits_f32(base_matrix[8]) + 1.0f) < 0.00001f);
    assert(base_matrix[3] == boat_position[0]);
    assert(base_matrix[7] == boat_position[1]);
    assert(base_matrix[11] == boat_position[2]);
    const uint32_t invalid_position[3] = {
        0x7FC00000u, boat_position[1], boat_position[2]};
    assert(!bluewake_coop_actor_base_matrix(
        invalid_position, no_rotation, base_matrix));

    BlueWakeCoopPose base_pose = {.joint_count = 2u};
    base_pose.matrices[0][0] = f32_bits(1.0f);
    base_pose.matrices[0][3] = f32_bits(1000.0f);
    base_pose.matrices[0][7] = f32_bits(25.0f);
    base_pose.matrices[0][11] = f32_bits(-500.0f);
    base_pose.matrices[1][1] = f32_bits(0.5f);
    base_pose.matrices[1][3] = f32_bits(1010.0f);
    base_pose.matrices[1][7] = f32_bits(35.0f);
    base_pose.matrices[1][11] = f32_bits(-490.0f);
    BlueWakeCoopPose render_poses[BLUEWAKE_COOP_PLAYERS];
    for (uint8_t slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        assert(bluewake_coop_pose_spawn_offset(&base_pose, slot,
                                               &render_poses[slot]));
        assert(render_poses[slot].matrices[0][0] ==
               base_pose.matrices[0][0]);
        assert(render_poses[slot].matrices[0][7] ==
               base_pose.matrices[0][7]);
        assert(render_poses[slot].matrices[1][1] ==
               base_pose.matrices[1][1]);
        assert(render_poses[slot].matrices[1][3] !=
               base_pose.matrices[1][3] ||
               render_poses[slot].matrices[1][11] !=
               base_pose.matrices[1][11]);
    }
    assert(render_poses[0].matrices[0][3] == f32_bits(0.0f));
    assert(render_poses[0].matrices[0][11] == f32_bits(-1500.0f));
    assert(render_poses[3].matrices[0][3] == f32_bits(2000.0f));
    assert(render_poses[3].matrices[0][11] == f32_bits(500.0f));
    for (unsigned first = 0; first < BLUEWAKE_COOP_PLAYERS; ++first)
        for (unsigned second = first + 1u;
             second < BLUEWAKE_COOP_PLAYERS; ++second)
            assert(render_poses[first].matrices[0][3] !=
                       render_poses[second].matrices[0][3] ||
                   render_poses[first].matrices[0][11] !=
                       render_poses[second].matrices[0][11]);
    assert(!bluewake_coop_pose_spawn_offset(&base_pose,
                                            BLUEWAKE_COOP_PLAYERS,
                                            &render_poses[0]));

    FakeGuestMemory memory = {0};
    const uint32_t actor = GUEST_BASE + 0x40u;
    const BlueWakeCoopTransform transform = {
        .position_bits = {0x41200000u, 0xC2480000u, 0x42F60000u},
        .speed_bits = {0x3F800000u, 0xC0000000u, 0x40400000u},
        .speed_f_bits = 0x40A00000u,
        .yaw = -12345,
        .shape_yaw = 23456,
        .room = -7,
        .active = 1u,
    };

    assert(bluewake_coop_actor_transform_apply(
        &memory, actor, &transform, range_check, write8, write16, write32));
    for (unsigned axis = 0; axis < 3u; ++axis) {
        assert(read32(&memory, actor + 0x1E4u + axis * 4u) ==
               transform.position_bits[axis]);
        assert(read32(&memory, actor + 0x1F8u + axis * 4u) ==
               transform.position_bits[axis]);
        assert(read32(&memory, actor + 0x220u + axis * 4u) ==
               transform.speed_bits[axis]);
    }
    assert(read16(&memory, actor + 0x206u) == (uint16_t)transform.yaw);
    assert(memory.bytes[actor + 0x20Au - GUEST_BASE] ==
           (uint8_t)transform.room);
    assert(read16(&memory, actor + 0x20Eu) ==
           (uint16_t)transform.shape_yaw);
    assert(read32(&memory, actor + 0x254u) == transform.speed_f_bits);
    assert(memory.writes == 45u);
    assert(memory.checked_ranges == 0x1Fu);

    assert(bluewake_coop_actor_health_apply(
        &memory, actor, 8, 5, range_check, write8));
    assert(memory.bytes[actor + 0x284u - GUEST_BASE] == 8u);
    assert(memory.bytes[actor + 0x285u - GUEST_BASE] == 5u);
    assert(memory.writes == 47u);
    assert(memory.checked_ranges == 0x3Fu);
    // Zero is a valid dying/dead state; valid damage and healing both apply.
    assert(bluewake_coop_actor_health_apply(
        &memory, actor, 8, 0, range_check, write8));
    assert(memory.bytes[actor + 0x285u - GUEST_BASE] == 0u);
    assert(bluewake_coop_actor_health_apply(
        &memory, actor, 8, 8, range_check, write8));
    assert(memory.bytes[actor + 0x285u - GUEST_BASE] == 8u);
    const unsigned health_writes = memory.writes;
    // Reject impossible health before touching guest memory: negative values
    // wrap as unsigned bytes, while values above max can resurrect/heal mobs.
    assert(!bluewake_coop_actor_health_apply(
        &memory, actor, 8, -1, range_check, write8));
    assert(!bluewake_coop_actor_health_apply(
        &memory, actor, 8, 9, range_check, write8));
    assert(!bluewake_coop_actor_health_apply(
        &memory, actor, 0, 0, range_check, write8));
    assert(!bluewake_coop_actor_health_apply(
        &memory, actor, -1, 0, range_check, write8));
    assert(memory.writes == health_writes);
    assert(!bluewake_coop_actor_health_apply(
        &memory, GUEST_BASE + GUEST_BYTES, 8, 5, range_check, write8));
    assert(memory.writes == health_writes);
    assert(!bluewake_coop_actor_health_apply(
        &memory, actor, 8, 5, range_check, NULL));
    assert(memory.writes == health_writes);

    FakeGuestMemory unchanged = {0};
    BlueWakeCoopTransform inactive = transform;
    inactive.active = 0u;
    assert(!bluewake_coop_actor_transform_apply(
        &unchanged, actor, &inactive, range_check, write8, write16, write32));
    assert(unchanged.writes == 0u);
    assert(!bluewake_coop_actor_transform_apply(
        &unchanged, GUEST_BASE + GUEST_BYTES, &transform,
        range_check, write8, write16, write32));
    assert(unchanged.writes == 0u);
    assert(!bluewake_coop_actor_transform_apply(
        &unchanged, actor, &transform, range_check, write8, write16, NULL));
    assert(unchanged.writes == 0u);

    // A decoded or otherwise malformed remote transform must never inject
    // NaN/Inf into guest movement state, and validation must precede writes.
    for (unsigned axis = 0; axis < 3u; ++axis) {
        BlueWakeCoopTransform invalid = transform;
        invalid.position_bits[axis] = 0x7FC00000u; // quiet NaN
        assert(!bluewake_coop_actor_transform_apply(
            &unchanged, actor, &invalid, range_check, write8, write16,
            write32));
        invalid = transform;
        invalid.speed_bits[axis] = 0x7F800000u; // +infinity
        assert(!bluewake_coop_actor_transform_apply(
            &unchanged, actor, &invalid, range_check, write8, write16,
            write32));
        assert(unchanged.writes == 0u);
    }
    BlueWakeCoopTransform invalid_speed_f = transform;
    invalid_speed_f.speed_f_bits = 0xFF800000u; // -infinity
    assert(!bluewake_coop_actor_transform_apply(
        &unchanged, actor, &invalid_speed_f, range_check, write8, write16,
        write32));
    assert(unchanged.writes == 0u);

    // The pig offset must be composed from its paired carrier sample. A newer
    // Link transform elsewhere in the frame (here, at x=1000) cannot affect it.
    BlueWakeCoopActorSnapshot carried_pig = {0};
    carried_pig.profile_name = BLUEWAKE_COOP_PIG_PROFILE;
    carried_pig.active = 1u;
    carried_pig.room = 2;
    memcpy(carried_pig.stage_name, "sea", 4u);
    carried_pig.pig_behavior = 1u;
    carried_pig.pig_carrier_player = 1u;
    carried_pig.pig_target_valid = 1u;
    carried_pig.pig_carrier_sample_id = 42u;
    carried_pig.pig_carrier_position_bits[0] = f32_bits(10.0f);
    carried_pig.pig_carrier_position_bits[1] = f32_bits(5.0f);
    carried_pig.pig_carrier_position_bits[2] = f32_bits(20.0f);
    carried_pig.pig_target_position_bits[0] = f32_bits(1.0f);
    carried_pig.pig_target_position_bits[1] = f32_bits(2.0f);
    carried_pig.pig_target_position_bits[2] = f32_bits(3.0f);
    uint32_t attached_position[3] = {0};
    int16_t attached_yaw = 0;
    BlueWakeCoopTransform newer_link_sample = {0};
    newer_link_sample.active = 1u;
    newer_link_sample.position_bits[0] = f32_bits(1000.0f);
    assert(bits_f32(newer_link_sample.position_bits[0]) == 1000.0f);
    assert(bluewake_coop_pig_attachment_compose(
        &carried_pig, attached_position, &attached_yaw));
    assert(bits_f32(attached_position[0]) == 11.0f &&
           bits_f32(attached_position[1]) == 7.0f &&
           bits_f32(attached_position[2]) == 23.0f);
    carried_pig.pig_carrier_sample_id = 0u;
    attached_position[0] = f32_bits(-999.0f);
    assert(!bluewake_coop_pig_attachment_compose(
        &carried_pig, attached_position, &attached_yaw));
    assert(bits_f32(attached_position[0]) == -999.0f);

    BlueWakeCoopActorSnapshot carried_item = {0};
    carried_item.profile_name = BLUEWAKE_COOP_MOVEBOX_PROFILE;
    carried_item.active = 1u;
    carried_item.room = 2;
    memcpy(carried_item.stage_name, "sea", 4u);
    carried_item.carrier_player = 2u;
    carried_item.carrier_offset_valid = 1u;
    carried_item.carrier_offset_position_bits[0] = f32_bits(1.0f);
    carried_item.carrier_offset_position_bits[1] = f32_bits(2.0f);
    carried_item.carrier_offset_position_bits[2] = f32_bits(3.0f);
    carried_item.carrier_offset_yaw = 0x1000;
    BlueWakeCoopTransform item_carrier = {0};
    item_carrier.active = 1u;
    item_carrier.room = 2;
    memset(item_carrier.stage_name, 0, sizeof(item_carrier.stage_name));
    memcpy(item_carrier.stage_name, "sea", 3u);
    item_carrier.position_bits[0] = f32_bits(10.0f);
    item_carrier.position_bits[1] = f32_bits(20.0f);
    item_carrier.position_bits[2] = f32_bits(30.0f);
    assert(bluewake_coop_actor_carrier_compose(
        &carried_item, &item_carrier, attached_position, &attached_yaw));
    assert(bits_f32(attached_position[0]) == 11.0f &&
           bits_f32(attached_position[1]) == 22.0f &&
           bits_f32(attached_position[2]) == 33.0f &&
           attached_yaw == 0x1000);

    // Capture at sea-scale coordinates, then compose back. The offsets must
    // remain local even though the absolute coordinates are around 200 km.
    const uint32_t large_carrier_position[3] = {
        f32_bits(198000.0f), f32_bits(125.0f), f32_bits(-203000.0f)};
    const uint32_t local_item_position[3] = {
        f32_bits(37.0f), f32_bits(-4.0f), f32_bits(19.0f)};
    BlueWakeCoopTransform large_carrier = {0};
    large_carrier.active = 1u;
    large_carrier.shape_yaw = 0x2000;
    memcpy(large_carrier.position_bits, large_carrier_position,
           sizeof(large_carrier_position));
    uint32_t large_world_item[3] = {0};
    int16_t large_world_yaw = 0;
    assert(bluewake_coop_actor_attachment_compose(
        &large_carrier, local_item_position, 0x3100,
        large_world_item, &large_world_yaw));
    uint32_t captured_offset[3] = {0};
    int16_t captured_yaw = 0;
    assert(bluewake_coop_actor_attachment_capture(
        large_carrier_position, large_carrier.shape_yaw, large_world_item,
        large_world_yaw, captured_offset, &captured_yaw));
    assert(fabsf(bits_f32(captured_offset[0]) - 37.0f) < 0.05f &&
           fabsf(bits_f32(captured_offset[1]) + 4.0f) < 0.01f &&
           fabsf(bits_f32(captured_offset[2]) - 19.0f) < 0.05f &&
           captured_yaw == 0x3100);
    uint32_t roundtrip_position[3] = {0};
    int16_t roundtrip_yaw = 0;
    assert(bluewake_coop_actor_attachment_compose(
        &large_carrier, captured_offset, captured_yaw,
        roundtrip_position, &roundtrip_yaw));
    for (unsigned axis = 0u; axis < 3u; ++axis)
        assert(fabsf(bits_f32(roundtrip_position[axis]) -
                     bits_f32(large_world_item[axis])) < 0.05f);
    uint32_t distant_item[3] = {
        f32_bits(206000.0f), f32_bits(125.0f), f32_bits(-203000.0f)};
    captured_offset[0] = f32_bits(99.0f);
    assert(!bluewake_coop_actor_attachment_capture(
        large_carrier_position, large_carrier.shape_yaw, distant_item,
        0, captured_offset, &captured_yaw));
    assert(bits_f32(captured_offset[0]) == 0.0f);
    assert(bits_f32(captured_offset[1]) == 0.0f &&
           bits_f32(captured_offset[2]) == 0.0f);
    item_carrier.shape_yaw = 16384;
    assert(bluewake_coop_actor_carrier_compose(
        &carried_item, &item_carrier, attached_position, &attached_yaw));
    assert(bits_f32(attached_position[0]) == 13.0f &&
           bits_f32(attached_position[2]) == 29.0f &&
           attached_yaw == 0x5000);
    item_carrier.room++;
    assert(!bluewake_coop_actor_carrier_compose(
        &carried_item, &item_carrier, attached_position, &attached_yaw));
    carried_item.room = item_carrier.room;
    assert(bluewake_coop_actor_carrier_compose(
        &carried_item, &item_carrier, attached_position, &attached_yaw));
    assert(bits_f32(attached_position[0]) == 13.0f &&
           bits_f32(attached_position[1]) == 22.0f &&
           bits_f32(attached_position[2]) == 29.0f &&
           attached_yaw == 0x5000);
    memcpy(item_carrier.stage_name, "sea_T", 5u);
    assert(!bluewake_coop_actor_carrier_compose(
        &carried_item, &item_carrier, attached_position, &attached_yaw));
    carried_item.position_bits[0] = f32_bits(100.0f);
    carried_item.position_bits[1] = f32_bits(200.0f);
    carried_item.position_bits[2] = f32_bits(300.0f);
    carried_item.shape_angles[1] = 0x2300;
    bool used_carrier_transform = true;
    assert(bluewake_coop_actor_carrier_pose_resolve(
        &carried_item, &item_carrier, attached_position, &attached_yaw,
        &used_carrier_transform));
    assert(!used_carrier_transform &&
           bits_f32(attached_position[0]) == 100.0f &&
           bits_f32(attached_position[1]) == 200.0f &&
           bits_f32(attached_position[2]) == 300.0f &&
           attached_yaw == 0x2300);
    memset(item_carrier.stage_name, 0, sizeof(item_carrier.stage_name));
    memcpy(item_carrier.stage_name, "sea", 3u);
    const uint32_t saved_carrier_offset[3] = {
        carried_item.carrier_offset_position_bits[0],
        carried_item.carrier_offset_position_bits[1],
        carried_item.carrier_offset_position_bits[2]};
    const int16_t saved_carrier_offset_yaw =
        carried_item.carrier_offset_yaw;
    carried_item.carrier_offset_valid = 0u;
    memset(carried_item.carrier_offset_position_bits, 0,
           sizeof(carried_item.carrier_offset_position_bits));
    carried_item.carrier_offset_yaw = 0;
    used_carrier_transform = true;
    assert(bluewake_coop_actor_carrier_pose_resolve(
        &carried_item, &item_carrier, attached_position, &attached_yaw,
        &used_carrier_transform));
    assert(!used_carrier_transform &&
           bits_f32(attached_position[0]) == 100.0f &&
           bits_f32(attached_position[1]) == 200.0f &&
           bits_f32(attached_position[2]) == 300.0f &&
           attached_yaw == 0x2300);
    carried_item.carrier_offset_valid = 1u;
    memcpy(carried_item.carrier_offset_position_bits, saved_carrier_offset,
           sizeof(saved_carrier_offset));
    carried_item.carrier_offset_yaw = saved_carrier_offset_yaw;
    assert(bluewake_coop_actor_carrier_pose_resolve(
        &carried_item, &item_carrier, attached_position, &attached_yaw,
        &used_carrier_transform));
    assert(used_carrier_transform &&
           bits_f32(attached_position[0]) == 13.0f &&
           bits_f32(attached_position[1]) == 22.0f &&
           bits_f32(attached_position[2]) == 29.0f &&
           attached_yaw == 0x5000);
    puts("Carried actor pose follows the latest same-room carrier transform: PASS");

    // Per-retrace revisions change even when an idle Movebox's replicated
    // pose and movement state do not. They must not trigger another guest
    // model-matrix/collision refresh.
    BlueWakeCoopActorSnapshot movebox = {0};
    movebox.actor_id = UINT64_C(0xAC71000000000031);
    movebox.profile_name = BLUEWAKE_COOP_MOVEBOX_PROFILE;
    movebox.active = 1u;
    movebox.state_flags = BLUEWAKE_COOP_ACTOR_STATE_MOVEBOX_RUNTIME;
    movebox.position_bits[0] = f32_bits(3.0f);
    movebox.position_bits[2] = f32_bits(7.0f);
    movebox.shape_angles[1] = 0x1234;
    movebox.movebox_mode = 1u;
    movebox.movebox_path_x = 4;
    movebox.movebox_walk_frames = 18u;
    BlueWakeCoopActorSnapshot next_movebox = movebox;
    next_movebox.revision = movebox.revision + 1u;
    assert(bluewake_coop_movebox_refresh_state_equal(
        &movebox, &next_movebox));

#define ASSERT_MOVEBOX_REFRESH_CHANGE(field, value) do { \
        next_movebox = movebox; \
        next_movebox.field = (value); \
        assert(!bluewake_coop_movebox_refresh_state_equal( \
            &movebox, &next_movebox)); \
    } while (0)
    ASSERT_MOVEBOX_REFRESH_CHANGE(position_bits[0], f32_bits(4.0f));
    ASSERT_MOVEBOX_REFRESH_CHANGE(speed_bits[2], f32_bits(1.0f));
    ASSERT_MOVEBOX_REFRESH_CHANGE(speed_f_bits, f32_bits(2.0f));
    ASSERT_MOVEBOX_REFRESH_CHANGE(current_angles[1], 0x2345);
    ASSERT_MOVEBOX_REFRESH_CHANGE(shape_angles[1], 0x2345);
    ASSERT_MOVEBOX_REFRESH_CHANGE(movebox_mode, 2u);
    ASSERT_MOVEBOX_REFRESH_CHANGE(movebox_afloat_phase, 12);
    ASSERT_MOVEBOX_REFRESH_CHANGE(movebox_path_x, 5);
    ASSERT_MOVEBOX_REFRESH_CHANGE(movebox_path_z, -5);
    ASSERT_MOVEBOX_REFRESH_CHANGE(movebox_walk_rate_bits, f32_bits(1.5f));
    ASSERT_MOVEBOX_REFRESH_CHANGE(movebox_walk_direction, 2);
    ASSERT_MOVEBOX_REFRESH_CHANGE(movebox_walk_frames, 19u);
    ASSERT_MOVEBOX_REFRESH_CHANGE(movebox_land_delay, 4u);
    ASSERT_MOVEBOX_REFRESH_CHANGE(actor_id, UINT64_C(0xAC71000000000032));
    ASSERT_MOVEBOX_REFRESH_CHANGE(state_flags, 0u);
    ASSERT_MOVEBOX_REFRESH_CHANGE(profile_name, BLUEWAKE_COOP_SHIP_PROFILE);
#undef ASSERT_MOVEBOX_REFRESH_CHANGE

    return 0;
}
