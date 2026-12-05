// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_actor_input.h"

#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

static uint16_t read_u16_be(const uint8_t* bytes, unsigned offset) {
    return (uint16_t)(((uint16_t)bytes[offset] << 8) | bytes[offset + 1u]);
}

static float read_f32_be(const uint8_t* bytes, unsigned offset) {
    const uint32_t bits = ((uint32_t)bytes[offset] << 24) |
                          ((uint32_t)bytes[offset + 1u] << 16) |
                          ((uint32_t)bytes[offset + 2u] << 8) |
                          (uint32_t)bytes[offset + 3u];
    float value;
    memcpy(&value, &bits, sizeof(value));
    return value;
}

int main(void) {
    BlueWakeCoopActorInputScope scopes[
        BLUEWAKE_COOP_ACTOR_INPUT_SCOPE_CAPACITY] = {0};
    uint16_t scope_count = 0u;
    bool outermost = false;
    const uint32_t owned_ship = 0x81001000u;
    const uint32_t replacement_ship = 0x81002000u;
    assert(bluewake_coop_actor_input_scope_push(
        scopes, &scope_count, owned_ship, 0x1000u));
    assert(bluewake_coop_actor_input_scope_push(
        scopes, &scope_count, owned_ship, 0x0F00u));
    assert(bluewake_coop_actor_input_scope_push(
        scopes, &scope_count, replacement_ship, 0x0E00u));
    assert(scope_count == 3u);
    assert(!bluewake_coop_actor_input_scope_pop(
        scopes, &scope_count, owned_ship, 0x0D00u, &outermost));
    assert(scope_count == 3u);
    assert(bluewake_coop_actor_input_scope_pop(
        scopes, &scope_count, owned_ship, 0x0E00u, &outermost));
    assert(!outermost && scope_count == 2u);
    assert(bluewake_coop_actor_input_scope_pop(
        scopes, &scope_count, owned_ship, 0x0F00u, &outermost));
    assert(!outermost && scope_count == 1u);
    assert(bluewake_coop_actor_input_scope_pop(
        scopes, &scope_count, owned_ship, 0x1000u, &outermost));
    assert(outermost && scope_count == 0u);
    assert(!bluewake_coop_actor_input_scope_pop(
        scopes, &scope_count, owned_ship, 0x1000u, &outermost));
    assert(bluewake_coop_actor_input_scope_push(
        scopes, &scope_count, owned_ship, 0x2000u));
    assert(bluewake_coop_actor_input_scope_push(
        scopes, &scope_count, replacement_ship, 0x1F00u));
    assert(bluewake_coop_actor_input_scope_push(
        scopes, &scope_count, replacement_ship, 0x1E00u));
    assert(bluewake_coop_actor_input_scope_unwind(
        scopes, &scope_count, 0x1F00u, &outermost));
    assert(!outermost && scope_count == 1u);
    assert(scopes[0].stack_pointer == 0x2000u);
    assert(scopes[1].stack_pointer == 0u && scopes[2].stack_pointer == 0u);
    assert(!bluewake_coop_actor_input_scope_unwind(
        scopes, &scope_count, 0x1D00u, &outermost));
    assert(scope_count == 1u);
    assert(bluewake_coop_actor_input_scope_unwind(
        scopes, &scope_count, 0x2000u, &outermost));
    assert(outermost && scope_count == 0u);
    for (uint16_t i = 0u; i < BLUEWAKE_COOP_ACTOR_INPUT_SCOPE_CAPACITY; ++i)
        assert(bluewake_coop_actor_input_scope_push(
            scopes, &scope_count, owned_ship, (uint32_t)i + 1u));
    assert(!bluewake_coop_actor_input_scope_push(
        scopes, &scope_count, owned_ship, 0xFFFFu));

    BlueWakeCoopFrame scene_frame = {0};
    BlueWakeCoopTransform simulator_scene = {
        .active = 1u,
        .room = 7,
        .stage_name = {'C','a','v','e','0','2','\0','\0'},
    };
    scene_frame.transforms[0] = simulator_scene;
    scene_frame.players[0].buttons = 0x0100u;
    scene_frame.transforms[1] = simulator_scene;
    scene_frame.players[1].buttons = 0x0200u;
    scene_frame.players[1].stick_y = 54;
    scene_frame.transforms[2] = simulator_scene;
    scene_frame.transforms[2].room = 8;
    scene_frame.players[2].buttons = 0x0400u;
    scene_frame.transforms[3] = simulator_scene;
    scene_frame.transforms[3].stage_name[0] = 'O';
    scene_frame.transforms[3].stage_name[1] = 'u';
    scene_frame.transforms[3].stage_name[2] = 't';
    scene_frame.transforms[3].stage_name[3] = 's';
    scene_frame.transforms[3].stage_name[4] = 'e';
    scene_frame.transforms[3].stage_name[5] = 't';
    scene_frame.players[3].buttons = 0x0800u;
    const BlueWakeCoopInput* routed =
        bluewake_coop_simulator_scene_input(&scene_frame, 1u,
                                             &simulator_scene);
    assert(routed == &scene_frame.players[1] && routed->buttons == 0x0200u);
    // Pad channel zero is still used by the game while a non-local Link is
    // executing on the simulator. Its active actor slot must select that
    // player's controls instead of reusing Player 1's input.
    routed = bluewake_coop_simulator_actor_input(
        &scene_frame, 1u, 0u, &simulator_scene);
    assert(routed == &scene_frame.players[1] && routed->buttons == 0x0200u &&
           routed->stick_y == 54);
    routed = bluewake_coop_simulator_actor_input(
        &scene_frame, BLUEWAKE_COOP_SIMULATOR_SLOT, 0u, &simulator_scene);
    assert(routed == &scene_frame.players[0] && routed->buttons == 0x0100u);
    // Only the explicit simulator marker may use hardware-channel fallback.
    // A stale/corrupt out-of-range actor slot must not route Player 1's input
    // into an unrelated actor execution scope.
    routed = bluewake_coop_simulator_actor_input(
        &scene_frame, BLUEWAKE_COOP_PLAYERS, 0u, &simulator_scene);
    assert(routed != NULL && routed->buttons == 0u);
    routed = bluewake_coop_simulator_actor_input(
        &scene_frame, 0xFEu, 0u, &simulator_scene);
    assert(routed != NULL && routed->buttons == 0u);
    // A global world actor (not executing under a Link's input scope) must
    // use the player followed by this shard, not always hardware channel 0.
    routed = bluewake_coop_simulator_world_input(
        &scene_frame, 1u, &simulator_scene);
    assert(routed == &scene_frame.players[1] && routed->buttons == 0x0200u);
    // If that player's scene no longer matches this shard, use another active
    // player in the shard's scene instead of borrowing unrelated controls.
    scene_frame.transforms[1].room = 8;
    routed = bluewake_coop_simulator_world_input(
        &scene_frame, 1u, &simulator_scene);
    assert(routed == &scene_frame.players[0] && routed->buttons == 0x0100u);
    scene_frame.transforms[1].room = 7;
    routed = bluewake_coop_simulator_scene_input(&scene_frame, 2u,
                                                  &simulator_scene);
    assert(routed != NULL && routed->buttons == 0u);
    routed = bluewake_coop_simulator_scene_input(&scene_frame, 3u,
                                                  &simulator_scene);
    assert(routed != NULL && routed->buttons == 0u);
    // Active transforms with an empty stage name are not a valid shared
    // scene. They must not route input merely because both names are zeroed.
    BlueWakeCoopTransform invalid_scene = {
        .active = 1u,
        .room = 0,
    };
    BlueWakeCoopTransform invalid_player = {
        .active = 1u,
        .room = 0,
    };
    scene_frame.transforms[0] = invalid_player;
    scene_frame.players[0].buttons = 0x0100u;
    routed = bluewake_coop_simulator_scene_input(
        &scene_frame, 0u, &invalid_scene);
    assert(routed != NULL && routed->buttons == 0u);

    simulator_scene.active = 0u;
    routed = bluewake_coop_simulator_scene_input(&scene_frame, 0u,
                                                  &simulator_scene);
    assert(routed != NULL && routed->buttons == 0u);
    assert(bluewake_coop_simulator_scene_input(&scene_frame, 4u,
                                                &simulator_scene) == NULL);

    uint8_t current[BLUEWAKE_COOP_ACTOR_CURRENT_TRANSFORM_SIZE];
    memset(current, 0xA5, sizeof(current));
    BlueWakeCoopTransform transform = {
        .position_bits = {0x41200000u, 0xC2480000u, 0x42F60000u},
        .yaw = -12345,
        .shape_yaw = 23456,
        .room = 7,
        .active = 1,
    };
    assert(bluewake_coop_actor_spawn_transform_apply(current, &transform));
    assert(current[0] == 0x41 && current[1] == 0x20 &&
           current[2] == 0x00 && current[3] == 0x00);
    assert(current[4] == 0xC2 && current[5] == 0x48 &&
           current[6] == 0x00 && current[7] == 0x00);
    assert(current[8] == 0x42 && current[9] == 0xF6 &&
           current[10] == 0x00 && current[11] == 0x00);
    assert(read_u16_be(current, 0x0Cu) == 0u);
    assert(read_u16_be(current, 0x0Eu) == (uint16_t)-12345);
    assert(read_u16_be(current, 0x10u) == 0u);
    uint8_t mapped[sizeof(current)];
    memcpy(mapped, current, sizeof(mapped));
    transform.active = 0;
    assert(!bluewake_coop_actor_spawn_transform_apply(current, &transform));
    assert(memcmp(current, mapped, sizeof(current)) == 0);
    assert(bluewake_coop_actor_spawn_transform_apply(NULL, &transform) == false);

    uint8_t cpad[BLUEWAKE_COOP_CPAD_INFO_SIZE] = {0};
    BlueWakeCoopInput input = {
        .buttons = 0x0100u | 0x0020u | 0x0008u, // A, R, up
        .stick_x = 54,
        .stick_y = 54,
        .substick_x = -42,
        .substick_y = 0,
        .trigger_left = 75,
        .trigger_right = 255,
        .analog_a = 255,
        .analog_b = 128,
    };

    const uint16_t hold = bluewake_coop_actor_input_apply(cpad, &input);
    assert(hold == 0x1500u); // up, R and A in interface_of_controller_pad
    assert(read_u16_be(cpad, 0x30u) == 0x1500u);
    assert(read_u16_be(cpad, 0x32u) == 0x1500u);
    assert(cpad[0x37u] == 1u); // analog R hold lock for retail Link action
    assert(cpad[0x38u] == 1u); // fresh R edge for this frame
    assert(fabsf(read_f32_be(cpad, 0x00u) - 0.7071067f) < 0.0001f);
    assert(fabsf(read_f32_be(cpad, 0x04u) - 0.7071067f) < 0.0001f);
    assert(fabsf(read_f32_be(cpad, 0x08u) - 1.0f) < 0.0001f);
    assert(fabsf(read_f32_be(cpad, 0x10u) + 1.0f) < 0.0001f);
    assert(fabsf(read_f32_be(cpad, 0x20u) - 1.0f) < 0.0001f);
    assert(fabsf(read_f32_be(cpad, 0x24u) - (128.0f / 255.0f)) < 0.0001f);
    assert(fabsf(read_f32_be(cpad, 0x28u) - 0.5f) < 0.0001f);
    assert(fabsf(read_f32_be(cpad, 0x2Cu) - 1.0f) < 0.0001f);

    input.buttons = 0x0100u | 0x0040u; // keep A; press L
    const uint16_t next_hold = bluewake_coop_actor_input_apply(cpad, &input);
    assert(next_hold == 0x0300u);
    assert(read_u16_be(cpad, 0x32u) == 0x0200u); // only L is newly pressed
    assert(cpad[0x37u] == 0u && cpad[0x38u] == 0u); // R released

    // An all-zero player sample clears previous holds and generated edges.
    memset(&input, 0, sizeof(input));
    assert(bluewake_coop_actor_input_apply(cpad, &input) == 0u);
    assert(read_u16_be(cpad, 0x30u) == 0u);
    assert(read_u16_be(cpad, 0x32u) == 0u);

    // The game consumes a 16-bit polar angle as well as the stick vector.
    // Verify cardinal directions and center so remote actors cannot receive a
    // malformed angle that turns continuously while their stick is neutral.
    input = (BlueWakeCoopInput){.stick_y = -54};
    (void)bluewake_coop_actor_input_apply(cpad, &input);
    assert(read_u16_be(cpad, 0x0Cu) == 0x0000u); // up
    input = (BlueWakeCoopInput){.stick_x = 54};
    (void)bluewake_coop_actor_input_apply(cpad, &input);
    assert(read_u16_be(cpad, 0x0Cu) == 0x4000u); // right
    input = (BlueWakeCoopInput){.stick_y = 54};
    (void)bluewake_coop_actor_input_apply(cpad, &input);
    assert(read_u16_be(cpad, 0x0Cu) == 0x8000u); // down
    input = (BlueWakeCoopInput){.stick_x = -54};
    (void)bluewake_coop_actor_input_apply(cpad, &input);
    assert(read_u16_be(cpad, 0x0Cu) == 0xC000u); // left
    input = (BlueWakeCoopInput){0};
    (void)bluewake_coop_actor_input_apply(cpad, &input);
    assert(read_u16_be(cpad, 0x0Cu) == 0x0000u); // centered
    return 0;
}
