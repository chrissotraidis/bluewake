// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_transform.h"

#include <limits.h>
#include <float.h>
#include <math.h>
#include <string.h>

static float coop_spawn_f32(uint32_t bits) {
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

static uint32_t coop_spawn_f32_bits(float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    return bits;
}

static bool coop_actor_float_bits_finite(uint32_t bits) {
    return (bits & 0x7F800000u) != 0x7F800000u;
}

static bool coop_actor_is_canonical_sea_stage(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE]) {
    static const uint8_t sea_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        's', 'e', 'a', 0u};
    return stage_name != NULL &&
           memcmp(stage_name, sea_stage, sizeof(sea_stage)) == 0;
}

static int16_t coop_actor_opposite_yaw(int16_t yaw) {
    // Add a half-turn in the signed domain without overflowing int16_t.
    const int32_t opposite = yaw >= 0 ? (int32_t)yaw - 32768
                                      : (int32_t)yaw + 32768;
    return (int16_t)opposite;
}

bool bluewake_coop_actor_spawn_spacing(
    const BlueWakeCoopFrame* frame, uint8_t local_slot,
    BlueWakeCoopTransform* spaced_transform_out) {
    if (frame == NULL || spaced_transform_out == NULL ||
        local_slot >= BLUEWAKE_COOP_PLAYERS)
        return false;

    const BlueWakeCoopTransform* local = &frame->transforms[local_slot];
    if (!local->active)
        return false;
    for (uint8_t slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        const BlueWakeCoopTransform* peer = &frame->transforms[slot];
        if (!peer->active)
            continue;
        for (unsigned axis = 0; axis < 3u; ++axis)
            if ((peer->position_bits[axis] & 0x7F800000u) == 0x7F800000u)
                return false;
    }

    *spaced_transform_out = *local;
    const bool sea_stage =
        coop_actor_is_canonical_sea_stage(local->stage_name);
    // Sea clients and their headless simulator shards can enter gameplay on
    // different frames. Use the relay's immutable first-sea anchor so late
    // joins do not derive a different spawn from Player 1's moving transform.
    const BlueWakeCoopTransform* anchor = local;
    if (sea_stage) {
        if (frame->sea_spawn_anchor.active == 0u ||
            !coop_actor_is_canonical_sea_stage(
                frame->sea_spawn_anchor.stage_name))
            return false;
        anchor = &frame->sea_spawn_anchor;
    }
    // A square scatters players sideways off the starting bridge. Place
    // them in a short line along one shared heading instead.
    const float heading = (float)anchor->shape_yaw *
                          (6.2831853071795864769f / 65536.0f);
    // Keep owners far enough apart in the sea that their Red Lions do not
    // occupy the same model pixels. In other areas, retain the smaller offset
    // that keeps players close on narrow paths. The offset remains along the
    // existing safe forward line.
    const float slot_spacing = sea_stage ? 1800.0f : 300.0f;
    const float base_x = coop_spawn_f32(anchor->position_bits[0]);
    const float base_z = coop_spawn_f32(anchor->position_bits[2]);
    float slot_x[BLUEWAKE_COOP_PLAYERS];
    float slot_z[BLUEWAKE_COOP_PLAYERS];
    for (uint8_t slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        const float distance = (float)slot * slot_spacing;
        slot_x[slot] = base_x + sinf(heading) * distance;
        slot_z[slot] = base_z + cosf(heading) * distance;
        if (!coop_actor_float_bits_finite(coop_spawn_f32_bits(slot_x[slot])) ||
            !coop_actor_float_bits_finite(coop_spawn_f32_bits(slot_z[slot])))
            return false;
    }
    // At extreme but finite coordinates, float precision can erase the
    // spacing offsets. Do not report success unless every slot gets a unique
    // world position; otherwise players silently stack on the same point.
    for (uint8_t first = 0; first < BLUEWAKE_COOP_PLAYERS; ++first)
        for (uint8_t second = (uint8_t)(first + 1u);
             second < BLUEWAKE_COOP_PLAYERS; ++second)
            if (slot_x[first] == slot_x[second] &&
                slot_z[first] == slot_z[second])
                return false;
    spaced_transform_out->position_bits[0] =
        coop_spawn_f32_bits(slot_x[local_slot]);
    spaced_transform_out->position_bits[2] =
        coop_spawn_f32_bits(slot_z[local_slot]);
    if (sea_stage && local_slot != 0u) {
        const int16_t facing_origin =
            coop_actor_opposite_yaw(anchor->shape_yaw);
        spaced_transform_out->yaw = facing_origin;
        spaced_transform_out->shape_yaw = facing_origin;
    }
    return true;
}

bool bluewake_coop_actor_boat_spawn_delta(
    const BlueWakeCoopFrame* frame, uint8_t local_slot,
    const uint32_t local_boat_position_bits[3],
    float* delta_x_out, float* delta_z_out) {
    if (frame == NULL || local_boat_position_bits == NULL ||
        delta_x_out == NULL || delta_z_out == NULL ||
        local_slot >= BLUEWAKE_COOP_PLAYERS ||
        frame->actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
        return false;
    const BlueWakeCoopTransform* local = &frame->transforms[local_slot];
    if (!local->active ||
        !coop_actor_is_canonical_sea_stage(local->stage_name) ||
        !coop_actor_float_bits_finite(local_boat_position_bits[0]) ||
        !coop_actor_float_bits_finite(local_boat_position_bits[2]))
        return false;

    const double local_x = coop_spawn_f32(local_boat_position_bits[0]);
    const double local_z = coop_spawn_f32(local_boat_position_bits[2]);
    bool overlaps_owner_boat = false;
    for (uint16_t i = 0u; i < frame->actor_count; ++i) {
        const BlueWakeCoopActorSnapshot* actor = &frame->actors[i];
        if (actor->active == 0u ||
            actor->profile_name != BLUEWAKE_COOP_SHIP_PROFILE ||
            actor->owner_player == 0u ||
            actor->owner_player > BLUEWAKE_COOP_PLAYERS ||
            actor->owner_player == (uint8_t)(local_slot + 1u) ||
            memcmp(actor->stage_name, local->stage_name,
                   BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0 ||
            !coop_actor_float_bits_finite(actor->position_bits[0]) ||
            !coop_actor_float_bits_finite(actor->position_bits[2]))
            continue;

        const double dx = local_x -
            coop_spawn_f32(actor->position_bits[0]);
        const double dz = local_z -
            coop_spawn_f32(actor->position_bits[2]);
        if (dx * dx + dz * dz < 1500.0 * 1500.0) {
            overlaps_owner_boat = true;
            break;
        }
    }
    if (!overlaps_owner_boat)
        return false;

    BlueWakeCoopTransform spaced;
    if (!bluewake_coop_actor_spawn_spacing(frame, local_slot, &spaced))
        return false;
    float delta_x = coop_spawn_f32(spaced.position_bits[0]) -
                    coop_spawn_f32(local->position_bits[0]);
    float delta_z = coop_spawn_f32(spaced.position_bits[2]) -
                    coop_spawn_f32(local->position_bits[2]);
    if (!isfinite(delta_x) || !isfinite(delta_z))
        return false;

    *delta_x_out = delta_x;
    *delta_z_out = delta_z;
    return true;
}

bool bluewake_coop_actor_spawn_translate_xz(
    const uint32_t position_bits[3], float delta_x, float delta_z,
    uint32_t translated_position_bits_out[3]) {
    if (position_bits == NULL || translated_position_bits_out == NULL ||
        !isfinite(delta_x) || !isfinite(delta_z))
        return false;
    for (unsigned axis = 0; axis < 3u; ++axis)
        if (!coop_actor_float_bits_finite(position_bits[axis]))
            return false;

    const float translated_x = coop_spawn_f32(position_bits[0]) + delta_x;
    const float translated_z = coop_spawn_f32(position_bits[2]) + delta_z;
    const uint32_t translated_x_bits = coop_spawn_f32_bits(translated_x);
    const uint32_t translated_z_bits = coop_spawn_f32_bits(translated_z);
    if (!coop_actor_float_bits_finite(translated_x_bits) ||
        !coop_actor_float_bits_finite(translated_z_bits))
        return false;

    memcpy(translated_position_bits_out, position_bits,
           3u * sizeof(position_bits[0]));
    translated_position_bits_out[0] = translated_x_bits;
    translated_position_bits_out[2] = translated_z_bits;
    return true;
}

bool bluewake_coop_actor_base_matrix(
    const uint32_t position_bits[3], const int16_t shape_angles[3],
    uint32_t matrix_bits_out[12]) {
    if (position_bits == NULL || shape_angles == NULL ||
        matrix_bits_out == NULL)
        return false;
    for (unsigned axis = 0u; axis < 3u; ++axis)
        if (!coop_actor_float_bits_finite(position_bits[axis]))
            return false;

    const double radians_per_angle =
        3.14159265358979323846 / 32768.0;
    const double x = (double)shape_angles[0] * radians_per_angle;
    const double y = (double)shape_angles[1] * radians_per_angle;
    const double z = (double)shape_angles[2] * radians_per_angle;
    const float sx = (float)sin(x), cx = (float)cos(x);
    const float sy = (float)sin(y), cy = (float)cos(y);
    const float sz = (float)sin(z), cz = (float)cos(z);
    const float rotation_x[3][3] = {
        {1.0f, 0.0f, 0.0f},
        {0.0f, cx, -sx},
        {0.0f, sx, cx},
    };
    const float rotation_y[3][3] = {
        {cy, 0.0f, sy},
        {0.0f, 1.0f, 0.0f},
        {-sy, 0.0f, cy},
    };
    const float rotation_z[3][3] = {
        {cz, -sz, 0.0f},
        {sz, cz, 0.0f},
        {0.0f, 0.0f, 1.0f},
    };
    float rotation_yx[3][3];
    float rotation[3][3];
    for (unsigned row = 0u; row < 3u; ++row) {
        for (unsigned column = 0u; column < 3u; ++column) {
            rotation_yx[row][column] = 0.0f;
            for (unsigned inner = 0u; inner < 3u; ++inner) {
                rotation_yx[row][column] +=
                    rotation_y[row][inner] * rotation_x[inner][column];
            }
        }
    }

    // Complete Y*X before reading its columns for the final (Y*X)*Z pass.
    // Interleaving these loops reads uninitialized cells on non-zeroed stacks,
    // yielding NaNs in otherwise valid zero-angle ship base matrices.
    for (unsigned row = 0u; row < 3u; ++row) {
        for (unsigned column = 0u; column < 3u; ++column) {
            rotation[row][column] = 0.0f;
            for (unsigned inner = 0u; inner < 3u; ++inner) {
                rotation[row][column] +=
                    rotation_yx[row][inner] * rotation_z[inner][column];
            }
        }
    }

    for (unsigned row = 0u; row < 3u; ++row) {
        for (unsigned column = 0u; column < 3u; ++column)
            matrix_bits_out[row * 4u + column] =
                coop_spawn_f32_bits(rotation[row][column]);
        matrix_bits_out[row * 4u + 3u] = position_bits[row];
    }
    return true;
}

bool bluewake_coop_movebox_refresh_state_equal(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second) {
    return first != NULL && second != NULL &&
        first->actor_id == second->actor_id &&
        first->profile_name == BLUEWAKE_COOP_MOVEBOX_PROFILE &&
        second->profile_name == BLUEWAKE_COOP_MOVEBOX_PROFILE &&
        first->active == second->active &&
        first->runtime_created == second->runtime_created &&
        ((first->state_flags ^ second->state_flags) &
         BLUEWAKE_COOP_ACTOR_STATE_MOVEBOX_RUNTIME) == 0u &&
        memcmp(first->position_bits, second->position_bits,
               sizeof(first->position_bits)) == 0 &&
        memcmp(first->speed_bits, second->speed_bits,
               sizeof(first->speed_bits)) == 0 &&
        first->speed_f_bits == second->speed_f_bits &&
        memcmp(first->current_angles, second->current_angles,
               sizeof(first->current_angles)) == 0 &&
        memcmp(first->shape_angles, second->shape_angles,
               sizeof(first->shape_angles)) == 0 &&
        first->movebox_mode == second->movebox_mode &&
        first->movebox_afloat_phase == second->movebox_afloat_phase &&
        first->movebox_path_x == second->movebox_path_x &&
        first->movebox_path_z == second->movebox_path_z &&
        first->movebox_walk_rate_bits == second->movebox_walk_rate_bits &&
        first->movebox_walk_direction == second->movebox_walk_direction &&
        first->movebox_walk_frames == second->movebox_walk_frames &&
        first->movebox_land_delay == second->movebox_land_delay;
}

bool bluewake_coop_pose_spawn_offset(
    const BlueWakeCoopPose* pose, uint8_t player_slot,
    BlueWakeCoopPose* offset_pose_out) {
    static const float offsets[BLUEWAKE_COOP_PLAYERS][2] = {
        {-1000.0f, -1000.0f}, {1000.0f, -1000.0f},
        {-1000.0f, 1000.0f},  {1000.0f, 1000.0f},
    };
    if (pose == NULL || offset_pose_out == NULL ||
        player_slot >= BLUEWAKE_COOP_PLAYERS || pose->joint_count == 0u ||
        pose->joint_count > BLUEWAKE_COOP_MAX_JOINTS)
        return false;

    *offset_pose_out = *pose;
    for (uint16_t joint = 0; joint < pose->joint_count; ++joint) {
        const uint32_t x_bits = pose->matrices[joint][3];
        const uint32_t z_bits = pose->matrices[joint][11];
        if ((x_bits & 0x7F800000u) == 0x7F800000u ||
            (z_bits & 0x7F800000u) == 0x7F800000u)
            return false;
        offset_pose_out->matrices[joint][3] = coop_spawn_f32_bits(
            coop_spawn_f32(x_bits) + offsets[player_slot][0]);
        offset_pose_out->matrices[joint][11] = coop_spawn_f32_bits(
            coop_spawn_f32(z_bits) + offsets[player_slot][1]);
        if ((offset_pose_out->matrices[joint][3] & 0x7F800000u) ==
                0x7F800000u ||
            (offset_pose_out->matrices[joint][11] & 0x7F800000u) ==
                0x7F800000u)
            return false;
    }
    return true;
}

enum {
    ACTOR_OLD_POSITION = 0x1E4u,
    ACTOR_CURRENT_POSITION = 0x1F8u,
    ACTOR_CURRENT_YAW = 0x206u,
    ACTOR_ROOM = 0x20Au,
    ACTOR_SPEED = 0x220u,
    ACTOR_SPEED_F = 0x254u,
    ACTOR_SHAPE_YAW = 0x20Eu,
    ACTOR_MAX_OFFSET = 0x258u,
};

bool bluewake_coop_actor_transform_apply(
    void* context, uint32_t actor, const BlueWakeCoopTransform* transform,
    BlueWakeCoopGuestRangeCheck range_check,
    BlueWakeCoopGuestWrite8 write8, BlueWakeCoopGuestWrite16 write16,
    BlueWakeCoopGuestWrite32 write32) {
    if (actor == 0u || transform == NULL || !transform->active ||
        range_check == NULL || write8 == NULL || write16 == NULL ||
        write32 == NULL || actor > UINT32_MAX - ACTOR_MAX_OFFSET)
        return false;

    // The protocol carries IEEE-754 bits verbatim. Reject malformed remote
    // state here as well as at ingress so no caller can poison actor physics
    // with a NaN or infinity.
    for (unsigned axis = 0; axis < 3u; ++axis)
        if (!coop_actor_float_bits_finite(transform->position_bits[axis]) ||
            !coop_actor_float_bits_finite(transform->speed_bits[axis]))
            return false;
    if (!coop_actor_float_bits_finite(transform->speed_f_bits))
        return false;

    if (!range_check(context, actor + ACTOR_OLD_POSITION, 0x18u) ||
        !range_check(context, actor + ACTOR_CURRENT_POSITION, 0x0Cu) ||
        !range_check(context, actor + ACTOR_CURRENT_YAW, 0x0Cu) ||
        !range_check(context, actor + ACTOR_SPEED, 0x0Cu) ||
        !range_check(context, actor + ACTOR_SPEED_F, 4u))
        return false;

    for (unsigned axis = 0; axis < 3u; ++axis) {
        const uint32_t position = transform->position_bits[axis];
        write32(context, actor + ACTOR_OLD_POSITION + axis * 4u, position);
        write32(context, actor + ACTOR_CURRENT_POSITION + axis * 4u,
                position);
        write32(context, actor + ACTOR_SPEED + axis * 4u,
                transform->speed_bits[axis]);
    }
    write16(context, actor + ACTOR_CURRENT_YAW,
            (uint16_t)transform->yaw);
    write8(context, actor + ACTOR_ROOM, (uint8_t)transform->room);
    write16(context, actor + ACTOR_SHAPE_YAW,
            (uint16_t)transform->shape_yaw);
    write32(context, actor + ACTOR_SPEED_F, transform->speed_f_bits);
    return true;
}

bool bluewake_coop_actor_attachment_compose(
    const BlueWakeCoopTransform* carrier,
    const uint32_t relative_position_bits[3], int16_t relative_yaw,
    uint32_t world_position_bits_out[3], int16_t* world_yaw_out) {
    if (carrier == NULL || relative_position_bits == NULL ||
        world_position_bits_out == NULL || world_yaw_out == NULL ||
        carrier->active == 0u)
        return false;
    for (unsigned axis = 0u; axis < 3u; ++axis)
        if (!coop_actor_float_bits_finite(carrier->position_bits[axis]) ||
            !coop_actor_float_bits_finite(relative_position_bits[axis]))
            return false;

    // GZLE01 mDoMtx Y rotation maps local (x,z) to
    // (cos(yaw)*x + sin(yaw)*z, -sin(yaw)*x + cos(yaw)*z).
    const double radians = (double)carrier->shape_yaw *
        (6.2831853071795864769 / 65536.0);
    const double cosine = cos(radians);
    const double sine = sin(radians);
    const double local_x = coop_spawn_f32(relative_position_bits[0]);
    const double local_y = coop_spawn_f32(relative_position_bits[1]);
    const double local_z = coop_spawn_f32(relative_position_bits[2]);
    const double world_x = coop_spawn_f32(carrier->position_bits[0]) +
        cosine * local_x + sine * local_z;
    const double world_y = coop_spawn_f32(carrier->position_bits[1]) +
        local_y;
    const double world_z = coop_spawn_f32(carrier->position_bits[2]) -
        sine * local_x + cosine * local_z;
    if (!isfinite(world_x) || !isfinite(world_y) || !isfinite(world_z) ||
        world_x > FLT_MAX || world_x < -FLT_MAX ||
        world_y > FLT_MAX || world_y < -FLT_MAX ||
        world_z > FLT_MAX || world_z < -FLT_MAX)
        return false;

    const float world_position[3] = {
        (float)world_x, (float)world_y, (float)world_z};
    uint32_t staged[3];
    for (unsigned axis = 0u; axis < 3u; ++axis) {
        staged[axis] = coop_spawn_f32_bits(world_position[axis]);
        if (!coop_actor_float_bits_finite(staged[axis]))
            return false;
    }
    world_position_bits_out[0] = staged[0];
    world_position_bits_out[1] = staged[1];
    world_position_bits_out[2] = staged[2];
    *world_yaw_out = (int16_t)((uint16_t)carrier->shape_yaw +
                               (uint16_t)relative_yaw);
    return true;
}

bool bluewake_coop_actor_attachment_capture(
    const uint32_t carrier_position_bits[3], int16_t carrier_yaw,
    const uint32_t actor_position_bits[3], int16_t actor_yaw,
    uint32_t relative_position_bits_out[3], int16_t* relative_yaw_out) {
    if (carrier_position_bits == NULL || actor_position_bits == NULL ||
        relative_position_bits_out == NULL || relative_yaw_out == NULL)
        return false;

    memset(relative_position_bits_out, 0, 3u * sizeof(uint32_t));
    *relative_yaw_out = 0;
    for (unsigned axis = 0u; axis < 3u; ++axis)
        if (!coop_actor_float_bits_finite(carrier_position_bits[axis]) ||
            !coop_actor_float_bits_finite(actor_position_bits[axis]))
            return false;

    const double radians = (double)carrier_yaw *
        (6.2831853071795864769 / 65536.0);
    const double cosine = cos(radians);
    const double sine = sin(radians);
    const double dx = (double)coop_spawn_f32(actor_position_bits[0]) -
        (double)coop_spawn_f32(carrier_position_bits[0]);
    const double dy = (double)coop_spawn_f32(actor_position_bits[1]) -
        (double)coop_spawn_f32(carrier_position_bits[1]);
    const double dz = (double)coop_spawn_f32(actor_position_bits[2]) -
        (double)coop_spawn_f32(carrier_position_bits[2]);
    const double local[3] = {
        cosine * dx - sine * dz, dy, sine * dx + cosine * dz};
    uint32_t relative_bits[3];
    for (unsigned axis = 0u; axis < 3u; ++axis) {
        if (!isfinite(local[axis]) || fabs(local[axis]) > 5000.0 ||
            local[axis] > FLT_MAX || local[axis] < -FLT_MAX)
            return false;
        relative_bits[axis] = coop_spawn_f32_bits((float)local[axis]);
    }
    memcpy(relative_position_bits_out, relative_bits, sizeof(relative_bits));
    *relative_yaw_out = (int16_t)((uint16_t)actor_yaw -
                                  (uint16_t)carrier_yaw);
    return true;
}

bool bluewake_coop_pig_attachment_compose(
    const BlueWakeCoopActorSnapshot* pig,
    uint32_t world_position_bits_out[3], int16_t* world_yaw_out) {
    if (pig == NULL || world_position_bits_out == NULL || world_yaw_out == NULL ||
        pig->profile_name != BLUEWAKE_COOP_PIG_PROFILE || pig->active == 0u ||
        pig->pig_behavior != 1u || pig->pig_target_valid == 0u ||
        pig->pig_carrier_player < 1u ||
        pig->pig_carrier_player > BLUEWAKE_COOP_PLAYERS ||
        pig->pig_carrier_sample_id == 0u)
        return false;
    BlueWakeCoopTransform carrier = {0};
    carrier.active = 1u;
    carrier.room = pig->room;
    carrier.shape_yaw = pig->pig_carrier_shape_yaw;
    memcpy(carrier.position_bits, pig->pig_carrier_position_bits,
           sizeof(carrier.position_bits));
    return bluewake_coop_actor_attachment_compose(
        &carrier, pig->pig_target_position_bits, pig->pig_target_yaw,
        world_position_bits_out, world_yaw_out);
}

bool bluewake_coop_actor_carrier_compose(
    const BlueWakeCoopActorSnapshot* actor,
    const BlueWakeCoopTransform* carrier,
    uint32_t world_position_bits_out[3], int16_t* world_yaw_out) {
    if (actor == NULL || carrier == NULL ||
        world_position_bits_out == NULL || world_yaw_out == NULL ||
        actor->active == 0u || actor->carrier_player == 0u ||
        actor->carrier_player > BLUEWAKE_COOP_PLAYERS ||
        actor->carrier_offset_valid == 0u || carrier->active == 0u ||
        actor->room != carrier->room ||
        memcmp(actor->stage_name, carrier->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
        return false;
    return bluewake_coop_actor_attachment_compose(
        carrier, actor->carrier_offset_position_bits,
        actor->carrier_offset_yaw, world_position_bits_out,
        world_yaw_out);
}

bool bluewake_coop_actor_carrier_pose_resolve(
    const BlueWakeCoopActorSnapshot* actor,
    const BlueWakeCoopTransform* carrier,
    uint32_t world_position_bits_out[3], int16_t* world_yaw_out,
    bool* used_carrier_transform_out) {
    if (actor == NULL || world_position_bits_out == NULL ||
        world_yaw_out == NULL || actor->active == 0u ||
        actor->carrier_player == 0u ||
        actor->carrier_player > BLUEWAKE_COOP_PLAYERS)
        return false;

    if (used_carrier_transform_out != NULL)
        *used_carrier_transform_out = false;
    memcpy(world_position_bits_out, actor->position_bits,
           sizeof(actor->position_bits));
    *world_yaw_out = actor->shape_angles[1];

    if (carrier != NULL && bluewake_coop_actor_carrier_compose(
            actor, carrier, world_position_bits_out, world_yaw_out)) {
        if (used_carrier_transform_out != NULL)
            *used_carrier_transform_out = true;
    }
    return true;
}

bool bluewake_coop_actor_health_apply(
    void* context, uint32_t actor, int8_t max_health, int8_t health,
    BlueWakeCoopGuestRangeCheck range_check,
    BlueWakeCoopGuestWrite8 write8) {
    const uint32_t max_health_offset = 0x284u;
    const uint32_t health_offset = 0x285u;
    // Health is a signed byte in fopAc_ac_c. Invalid network values must not
    // be allowed to wrap into a large positive value or resurrect an actor
    // above its authored maximum. Zero current health remains valid for the
    // short interval before the simulator publishes the death tombstone.
    if (max_health <= 0 || health < 0 || health > max_health ||
        actor == 0u || actor > UINT32_MAX - health_offset ||
        range_check == NULL || write8 == NULL ||
        !range_check(context, actor + max_health_offset, 2u))
        return false;
    write8(context, actor + max_health_offset, (uint8_t)max_health);
    write8(context, actor + health_offset, (uint8_t)health);
    return true;
}

bool bluewake_coop_actor_health_reduce_to_canonical(
    void* context, uint32_t actor, int8_t canonical_max_health,
    int8_t canonical_health, BlueWakeCoopGuestRangeCheck range_check,
    BlueWakeCoopGuestRead8 read8, BlueWakeCoopGuestWrite8 write8) {
    const uint32_t max_health_offset = 0x284u;
    const uint32_t health_offset = 0x285u;
    if (canonical_max_health <= 0 || canonical_health < 0 ||
        canonical_health > canonical_max_health || actor == 0u ||
        actor > UINT32_MAX - health_offset || range_check == NULL ||
        read8 == NULL || write8 == NULL ||
        !range_check(context, actor + max_health_offset, 2u))
        return false;

    const int8_t local_max_health =
        (int8_t)read8(context, actor + max_health_offset);
    const int8_t local_health = (int8_t)read8(context, actor + health_offset);
    if (local_max_health <= 0 || local_health < 0 ||
        local_health > local_max_health || canonical_health >= local_health)
        return false;

    write8(context, actor + health_offset, (uint8_t)canonical_health);
    return true;
}
