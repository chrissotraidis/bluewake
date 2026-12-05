// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_input.h"

#include <math.h>
#include <string.h>

static const BlueWakeCoopInput kNeutralSimulatorInput = {0};

bool bluewake_coop_actor_input_scope_push(
    BlueWakeCoopActorInputScope scopes[
        BLUEWAKE_COOP_ACTOR_INPUT_SCOPE_CAPACITY], uint16_t* count,
    uint32_t actor, uint32_t stack_pointer) {
    if (scopes == NULL || count == NULL || actor == 0u ||
        stack_pointer == 0u ||
        *count >= BLUEWAKE_COOP_ACTOR_INPUT_SCOPE_CAPACITY)
        return false;
    scopes[*count] = (BlueWakeCoopActorInputScope){
        .actor = actor,
        .stack_pointer = stack_pointer,
    };
    ++*count;
    return true;
}

bool bluewake_coop_actor_input_scope_pop(
    BlueWakeCoopActorInputScope scopes[
        BLUEWAKE_COOP_ACTOR_INPUT_SCOPE_CAPACITY], uint16_t* count,
    uint32_t actor, uint32_t stack_pointer, bool* outermost) {
    if (scopes == NULL || count == NULL || *count == 0u || actor == 0u ||
        stack_pointer == 0u || outermost == NULL)
        return false;
    const BlueWakeCoopActorInputScope* top = &scopes[*count - 1u];
    // The guest return hook may expose a caller's saved r30 rather than the
    // actor passed at entry. The PPC stack pointer is the reliable frame key;
    // keep actor only as diagnostic evidence.
    if (top->stack_pointer != stack_pointer)
        return false;
    --*count;
    scopes[*count] = (BlueWakeCoopActorInputScope){0};
    *outermost = *count == 0u;
    return true;
}

bool bluewake_coop_actor_input_scope_unwind(
    BlueWakeCoopActorInputScope scopes[
        BLUEWAKE_COOP_ACTOR_INPUT_SCOPE_CAPACITY], uint16_t* count,
    uint32_t stack_pointer, bool* outermost) {
    if (scopes == NULL || count == NULL || *count == 0u ||
        stack_pointer == 0u || outermost == NULL ||
        *count > BLUEWAKE_COOP_ACTOR_INPUT_SCOPE_CAPACITY)
        return false;

    uint16_t match = *count;
    for (uint16_t i = *count; i > 0u; --i) {
        if (scopes[i - 1u].stack_pointer == stack_pointer) {
            match = (uint16_t)(i - 1u);
            break;
        }
    }
    if (match == *count)
        return false;

    for (uint16_t i = match; i < *count; ++i)
        scopes[i] = (BlueWakeCoopActorInputScope){0};
    *count = match;
    *outermost = *count == 0u;
    return true;
}

enum {
    CPAD_MAIN_STICK_X = 0x00,
    CPAD_MAIN_STICK_Y = 0x04,
    CPAD_MAIN_STICK_VALUE = 0x08,
    CPAD_MAIN_STICK_ANGLE = 0x0C,
    CPAD_C_STICK_X = 0x10,
    CPAD_C_STICK_Y = 0x14,
    CPAD_C_STICK_VALUE = 0x18,
    CPAD_C_STICK_ANGLE = 0x1C,
    CPAD_ANALOG_A = 0x20,
    CPAD_ANALOG_B = 0x24,
    CPAD_TRIGGER_LEFT = 0x28,
    CPAD_TRIGGER_RIGHT = 0x2C,
    CPAD_BUTTON_HOLD = 0x30,
    CPAD_BUTTON_TRIGGER = 0x32,
    CPAD_HOLD_LOCK_R = 0x37,
    CPAD_TRIGGER_LOCK_R = 0x38,
};

static void write_u16_be(uint8_t* bytes, unsigned offset, uint16_t value) {
    bytes[offset] = (uint8_t)(value >> 8);
    bytes[offset + 1u] = (uint8_t)value;
}

static uint16_t read_u16_be(const uint8_t* bytes, unsigned offset) {
    return (uint16_t)(((uint16_t)bytes[offset] << 8) | bytes[offset + 1u]);
}

static void write_f32_be(uint8_t* bytes, unsigned offset, float value) {
    uint32_t bits;
    memcpy(&bits, &value, sizeof(bits));
    bytes[offset] = (uint8_t)(bits >> 24);
    bytes[offset + 1u] = (uint8_t)(bits >> 16);
    bytes[offset + 2u] = (uint8_t)(bits >> 8);
    bytes[offset + 3u] = (uint8_t)bits;
}

static uint16_t translate_buttons(uint16_t buttons) {
    uint16_t hold = 0u;
    if ((buttons & 0x0001u) != 0u) hold |= 0x8000u; // left
    if ((buttons & 0x0002u) != 0u) hold |= 0x4000u; // right
    if ((buttons & 0x0004u) != 0u) hold |= 0x2000u; // down
    if ((buttons & 0x0008u) != 0u) hold |= 0x1000u; // up
    if ((buttons & 0x0010u) != 0u) hold |= 0x0800u; // Z
    if ((buttons & 0x0020u) != 0u) hold |= 0x0400u; // R
    if ((buttons & 0x0040u) != 0u) hold |= 0x0200u; // L
    if ((buttons & 0x0100u) != 0u) hold |= 0x0100u; // A
    if ((buttons & 0x0200u) != 0u) hold |= 0x0080u; // B
    if ((buttons & 0x0400u) != 0u) hold |= 0x0040u; // X
    if ((buttons & 0x0800u) != 0u) hold |= 0x0020u; // Y
    if ((buttons & 0x1000u) != 0u) hold |= 0x0010u; // Start
    return hold;
}

static void write_stick(uint8_t* cpad_info, unsigned offset, int8_t x, int8_t y,
                        float clamp) {
    float pos_x = (float)x / clamp;
    float pos_y = (float)y / clamp;
    float magnitude = sqrtf(pos_x * pos_x + pos_y * pos_y);
    if (magnitude > 1.0f) {
        pos_x /= magnitude;
        pos_y /= magnitude;
        magnitude = 1.0f;
    }
    int16_t angle = 0;
    if (magnitude > 0.0f)
        angle = (int16_t)(10430.379f * atan2f(pos_x, -pos_y));

    write_f32_be(cpad_info, offset, pos_x);
    write_f32_be(cpad_info, offset + 4u, pos_y);
    write_f32_be(cpad_info, offset + 8u, magnitude);
    write_u16_be(cpad_info, offset + 0x0Cu, (uint16_t)angle);
}

uint16_t bluewake_coop_actor_input_apply(
    uint8_t cpad_info[BLUEWAKE_COOP_CPAD_INFO_SIZE],
    const BlueWakeCoopInput* input) {
    if (cpad_info == NULL || input == NULL)
        return 0u;

    const uint16_t previous_hold = read_u16_be(cpad_info, CPAD_BUTTON_HOLD);
    const uint16_t hold = translate_buttons(input->buttons);
    const uint16_t trigger = (uint16_t)(hold & (uint16_t)~previous_hold);

    // GZLE01's JUTGamePad stick clamps are 54 for the main stick and 42 for
    // the C stick. Keep these in the same [-1, 1] coordinate space the
    // game's mDoCPd_Convert stores in interface_of_controller_pad.
    write_stick(cpad_info, CPAD_MAIN_STICK_X, input->stick_x,
                input->stick_y, 54.0f);
    write_stick(cpad_info, CPAD_C_STICK_X, input->substick_x,
                input->substick_y, 42.0f);

    write_f32_be(cpad_info, CPAD_ANALOG_A, (float)input->analog_a / 255.0f);
    write_f32_be(cpad_info, CPAD_ANALOG_B, (float)input->analog_b / 255.0f);
    float trigger_left = (float)input->trigger_left / 150.0f;
    const bool digital_r = (input->buttons & 0x0020u) != 0u;
    float trigger_right = (float)input->trigger_right / 150.0f;
    // TWW's daPy_lk_c::setStickData reads the special R action from
    // mTrigLockR/mHoldLockR, which mDoCPd_Read normally derives from the
    // analog trigger. A network BTN_R only carries the digital button bit, and
    // our per-Link CPAD override happens after mDoCPd_Read. Synthesize the
    // retail trigger-lock state here so R reaches Link's action state machine.
    if (digital_r) {
        trigger_right = 1.0f;
        cpad_info[CPAD_HOLD_LOCK_R] = 1u;
        cpad_info[CPAD_TRIGGER_LOCK_R] =
            (previous_hold & 0x0400u) == 0u ? 1u : 0u;
    } else {
        cpad_info[CPAD_HOLD_LOCK_R] = 0u;
        cpad_info[CPAD_TRIGGER_LOCK_R] = 0u;
    }
    if (trigger_left > 1.0f) trigger_left = 1.0f;
    if (trigger_right > 1.0f) trigger_right = 1.0f;
    write_f32_be(cpad_info, CPAD_TRIGGER_LEFT, trigger_left);
    write_f32_be(cpad_info, CPAD_TRIGGER_RIGHT, trigger_right);
    write_u16_be(cpad_info, CPAD_BUTTON_HOLD, hold);
    write_u16_be(cpad_info, CPAD_BUTTON_TRIGGER, trigger);
    return hold;
}

bool bluewake_coop_actor_spawn_transform_apply(
    uint8_t current[BLUEWAKE_COOP_ACTOR_CURRENT_TRANSFORM_SIZE],
    const BlueWakeCoopTransform* transform) {
    if (current == NULL || transform == NULL || !transform->active)
        return false;
    for (unsigned axis = 0; axis < 3; ++axis) {
        const uint32_t bits = transform->position_bits[axis];
        const unsigned offset = axis * 4u;
        current[offset] = (uint8_t)(bits >> 24);
        current[offset + 1u] = (uint8_t)(bits >> 16);
        current[offset + 2u] = (uint8_t)(bits >> 8);
        current[offset + 3u] = (uint8_t)bits;
    }
    // actor_place::angle begins at +0x0C: X, Y, Z as big-endian s16s.
    // The owner's current yaw belongs at +0x0E, never in shape_angle.y.
    write_u16_be(current, 0x0Cu, 0u);
    write_u16_be(current, 0x0Eu, (uint16_t)transform->yaw);
    write_u16_be(current, 0x10u, 0u);
    return true;
}

const BlueWakeCoopInput* bluewake_coop_simulator_scene_input(
    const BlueWakeCoopFrame* frame, uint8_t channel,
    const BlueWakeCoopTransform* simulator_scene) {
    if (frame == NULL || channel >= BLUEWAKE_COOP_PLAYERS ||
        simulator_scene == NULL)
        return NULL;
    const BlueWakeCoopTransform* player = &frame->transforms[channel];
    bool scene_has_name = false;
    for (unsigned i = 0u; i < BLUEWAKE_COOP_STAGE_NAME_SIZE; ++i)
        scene_has_name |= simulator_scene->stage_name[i] != 0u;
    if (!scene_has_name || simulator_scene->active == 0u ||
        player->active == 0u || simulator_scene->room != player->room ||
        memcmp(simulator_scene->stage_name, player->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
        return &kNeutralSimulatorInput;
    return &frame->players[channel];
}

static bool simulator_player_shares_scene(
    const BlueWakeCoopFrame* frame, uint8_t slot,
    const BlueWakeCoopTransform* simulator_scene) {
    if (frame == NULL || slot >= BLUEWAKE_COOP_PLAYERS ||
        simulator_scene == NULL || simulator_scene->active == 0u)
        return false;
    bool scene_has_name = false;
    for (unsigned i = 0u; i < BLUEWAKE_COOP_STAGE_NAME_SIZE; ++i)
        scene_has_name |= simulator_scene->stage_name[i] != 0u;
    const BlueWakeCoopTransform* player = &frame->transforms[slot];
    return scene_has_name && player->active != 0u &&
        player->room == simulator_scene->room &&
        memcmp(player->stage_name, simulator_scene->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0;
}

const BlueWakeCoopInput* bluewake_coop_simulator_world_input(
    const BlueWakeCoopFrame* frame, uint8_t preferred_slot,
    const BlueWakeCoopTransform* simulator_scene) {
    if (frame == NULL || simulator_scene == NULL ||
        simulator_scene->active == 0u)
        return &kNeutralSimulatorInput;

    if (preferred_slot < BLUEWAKE_COOP_PLAYERS &&
        simulator_player_shares_scene(
            frame, preferred_slot, simulator_scene))
        return &frame->players[preferred_slot];

    for (uint8_t slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        if (slot != preferred_slot &&
            simulator_player_shares_scene(
                frame, slot, simulator_scene))
            return &frame->players[slot];
    }
    return &kNeutralSimulatorInput;
}

const BlueWakeCoopInput* bluewake_coop_simulator_actor_input(
    const BlueWakeCoopFrame* frame, uint8_t active_actor_slot,
    uint8_t channel, const BlueWakeCoopTransform* simulator_scene) {
    uint8_t input_slot;
    if (active_actor_slot < BLUEWAKE_COOP_PLAYERS) {
        input_slot = active_actor_slot;
    } else if (active_actor_slot == BLUEWAKE_COOP_SIMULATOR_SLOT) {
        // Only the explicit unscoped/simulator marker may fall back to the
        // gamepad channel. Other invalid values must not borrow a player's
        // controls and accidentally drive an unrelated actor.
        input_slot = channel;
    } else {
        return &kNeutralSimulatorInput;
    }
    return bluewake_coop_simulator_scene_input(
        frame, input_slot, simulator_scene);
}

bool bluewake_coop_simulator_consume_input_event(
    const BlueWakeCoopFrame* frame, uint8_t player_slot,
    uint64_t* consumed_sequence, BlueWakeCoopInputEvent* event_out) {
    if (frame == NULL || player_slot >= BLUEWAKE_COOP_PLAYERS ||
        consumed_sequence == NULL || event_out == NULL ||
        *consumed_sequence == UINT64_MAX)
        return false;
    const BlueWakeCoopInput* input = &frame->players[player_slot];
    for (uint8_t i = 0u; i < input->event_count; ++i) {
        const BlueWakeCoopInputEvent* candidate = &input->events[i];
        if (candidate->sequence <= *consumed_sequence)
            continue;
        if (candidate->sequence != *consumed_sequence + 1u)
            return false;
        *event_out = *candidate;
        *consumed_sequence = candidate->sequence;
        return true;
    }
    return false;
}
