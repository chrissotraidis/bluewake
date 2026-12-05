// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_protocol.h"

#include <string.h>

static BlueWakeCoopInput kRemoteLinkMotionInputs[BLUEWAKE_COOP_PLAYERS];

bool bluewake_coop_remote_link_motion_input(
    const BlueWakeCoopInput* owner_input, BlueWakeCoopInput* remote_input) {
    if (owner_input == NULL || remote_input == NULL)
        return false;
    *remote_input = *owner_input;
    // Remote replicas move and turn the camera from the two sticks. Their
    // buttons have no movement role and can trigger actions on this PC.
    remote_input->buttons = 0u;
    remote_input->trigger_left = 0u;
    remote_input->trigger_right = 0u;
    remote_input->analog_a = 0u;
    remote_input->analog_b = 0u;
    remote_input->event_count = 0u;
    memset(remote_input->events, 0, sizeof(remote_input->events));
    return true;
}

enum {
    kHeaderSize = 8,
    kHelloPayloadSize = 98,
    kInputBasePayloadSize = 71 + BLUEWAKE_COOP_PROGRESS_WIRE_SIZE,
    kFrameBasePayloadSize = 265 + BLUEWAKE_COOP_TRANSFORM_WIRE_SIZE +
                            BLUEWAKE_COOP_PROGRESS_WIRE_SIZE,
    kTypeHello = 1,
    kTypeInput = 2,
    kTypeFrame = 3,
    kTypeReady = 4,
    kTypeReject = 5,
    kTypeStop = 6,
    kTypeWorldEvent = 7,
    kTypeSimulatorPoll = 8,
    kTypeKamomeTargetSidecar = 9,
    kTypePlayerActorPoll = 10,
};

#if defined(_MSC_VER)
static_assert(BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE <= UINT16_MAX + 8u,
              "maximum co-op frame must fit the 16-bit wire payload length");
#else
_Static_assert(BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE <= UINT16_MAX + 8u,
               "maximum co-op frame must fit the 16-bit wire payload length");
#endif

#if defined(_MSC_VER)
static_assert(BLUEWAKE_COOP_SIMULATOR_POLL_MAX_PACKET_SIZE <= UINT16_MAX + 8u,
              "maximum simulator poll must fit the 16-bit wire payload length");
static_assert(BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_PACKET_SIZE <= UINT16_MAX + 8u,
              "maximum player actor poll must fit the 16-bit wire payload length");
static_assert(BLUEWAKE_COOP_MAX_CLIENT_PACKET_SIZE >=
                  BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_PACKET_SIZE,
              "server receive capacity must accept maximum player actor poll");
#else
_Static_assert(BLUEWAKE_COOP_SIMULATOR_POLL_MAX_PACKET_SIZE <= UINT16_MAX + 8u,
               "maximum simulator poll must fit the 16-bit wire payload length");
_Static_assert(BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_PACKET_SIZE <= UINT16_MAX + 8u,
               "maximum player actor poll must fit the 16-bit wire payload length");
_Static_assert(BLUEWAKE_COOP_MAX_CLIENT_PACKET_SIZE >=
                   BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_PACKET_SIZE,
               "server receive capacity must accept maximum player actor poll");
#endif

static const uint8_t kMagic[4] = {'B', 'W', 'C', 'P'};

bool bluewake_coop_actor_profile_has_shared_enemy_state(
    uint16_t profile_name) {
    return profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE ||
        profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE ||
        // GZLE01 f_pc_name.h: BB is Kargaroc; BO is Boko Baba. Both inherit
        // the common enemy health fields.
        profile_name == BLUEWAKE_COOP_KARGAROC_PROFILE ||
        profile_name == BLUEWAKE_COOP_BOKO_BABA_PROFILE ||
        profile_name == BLUEWAKE_COOP_PEAHAT_PROFILE ||
        // GZLE01 st_class derives from fopEn_enemy_c; use its common HP bytes.
        profile_name == BLUEWAKE_COOP_STALFOS_PROFILE ||
        profile_name == BLUEWAKE_COOP_CHUCHU_PROFILE ||
        profile_name == BLUEWAKE_COOP_KEESE_PROFILE ||
        profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE ||
        profile_name == BLUEWAKE_COOP_ARMOS_PROFILE ||
        profile_name == BLUEWAKE_COOP_WIZZROBE_PROFILE ||
        // GZLE01 kb_class writes actor.health in pl_attack_hit_check.
        profile_name == BLUEWAKE_COOP_PIG_PROFILE ||
        // Morth and ReDead inherit the common enemy health fields.
        profile_name == BLUEWAKE_COOP_MORTH_PROFILE ||
        profile_name == BLUEWAKE_COOP_REDEAD_PROFILE ||
        // GZLE01 d_a_mt.h derives mt_class from fopEn_enemy_c.
        profile_name == BLUEWAKE_COOP_MAGTAIL_PROFILE ||
        // GZLE01 d_a_gy.h derives daGy_c from fopEn_enemy_c.
        profile_name == BLUEWAKE_COOP_GYORG_PROFILE ||
        // GZLE01 d_a_bwd.h stores Molgera health in fopEn_enemy_c.
        profile_name == BLUEWAKE_COOP_MOLGERA_PROFILE;
}

// Validate actor IDs in deterministic linear time without changing snapshot
// order. Callers validate their actor-count bounds before reaching this helper.
static bool actor_ids_unique(const BlueWakeCoopActorSnapshot* actors,
                             uint16_t actor_count) {
    uint64_t ids[BLUEWAKE_COOP_ACTOR_MAX_ENTITIES];
    uint64_t scratch[BLUEWAKE_COOP_ACTOR_MAX_ENTITIES];
    uint16_t counts[256];
    uint16_t offsets[256];
    uint64_t* source = ids;
    uint64_t* destination = scratch;

    for (uint16_t i = 0u; i < actor_count; ++i)
        ids[i] = actors[i].actor_id;

    for (unsigned byte = 0u; byte < sizeof(uint64_t); ++byte) {
        memset(counts, 0, sizeof(counts));
        const unsigned shift = byte * 8u;
        for (uint16_t i = 0u; i < actor_count; ++i)
            ++counts[(source[i] >> shift) & 0xFFu];

        uint16_t offset = 0u;
        for (unsigned bucket = 0u; bucket < 256u; ++bucket) {
            offsets[bucket] = offset;
            offset = (uint16_t)(offset + counts[bucket]);
        }
        for (uint16_t i = 0u; i < actor_count; ++i) {
            const unsigned bucket = (unsigned)((source[i] >> shift) & 0xFFu);
            destination[offsets[bucket]++] = source[i];
        }

        uint64_t* temporary = source;
        source = destination;
        destination = temporary;
    }

    for (uint16_t i = 1u; i < actor_count; ++i)
        if (source[i - 1u] == source[i])
            return false;
    return true;
}

bool bluewake_coop_door_type_is_keyed(uint16_t profile_name,
                                      uint32_t parameters) {
    const uint32_t door_type = (parameters >> 8u) & 0x0Fu;
    if (profile_name == BLUEWAKE_COOP_DOOR10_PROFILE)
        return door_type == 1u || door_type == 4u || door_type == 5u;
    if (profile_name == BLUEWAKE_COOP_DOOR12_PROFILE)
        return door_type == 1u || door_type == 3u;
    if (profile_name == BLUEWAKE_COOP_KDDOOR_PROFILE)
        return door_type == 2u;
    return false;
}

bool bluewake_coop_door_profile_supported(uint16_t profile_name) {
    return profile_name == BLUEWAKE_COOP_DOOR10_PROFILE ||
           profile_name == BLUEWAKE_COOP_DOOR12_PROFILE ||
           profile_name == BLUEWAKE_COOP_KDDOOR_PROFILE;
}

bool bluewake_coop_door_key_spend_count(uint16_t profile_name,
                                        uint32_t parameters,
                                        uint8_t* spend_count_out) {
    if (spend_count_out == NULL ||
        !bluewake_coop_door_type_is_keyed(profile_name, parameters))
        return false;
    const uint32_t door_type = (parameters >> 8u) & 0x0Fu;
    *spend_count_out = door_type == 1u ? 0u : 1u;
    return true;
}

bool bluewake_coop_redead_mode_valid(uint8_t mode) {
    switch (mode) {
    case BLUEWAKE_COOP_REDEAD_MODE_WAIT:
    // ZeldaRET d_a_rd::modeDamageInit only selects the damage animation,
    // stops forward motion, and emits a sound. Replicas call INIT only;
    // player-dependent modeDamage EXEC remains authoritative on its owner.
    case BLUEWAKE_COOP_REDEAD_MODE_DAMAGE:
    case BLUEWAKE_COOP_REDEAD_MODE_DEATH:
    case BLUEWAKE_COOP_REDEAD_MODE_PARALYSIS:
    case BLUEWAKE_COOP_REDEAD_MODE_MOVE:
    case BLUEWAKE_COOP_REDEAD_MODE_CRY_WAIT:
    case BLUEWAKE_COOP_REDEAD_MODE_RETURN:
    case BLUEWAKE_COOP_REDEAD_MODE_SILENT_PRAY:
    case BLUEWAKE_COOP_REDEAD_MODE_SW_WAIT:
    case BLUEWAKE_COOP_REDEAD_MODE_KANOKE:
        return true;
    default:
        return false;
    }
}

static bool actor_has_shared_combat_health(uint16_t profile_name) {
    return bluewake_coop_actor_profile_has_shared_enemy_state(profile_name);
}

bool bluewake_coop_pig_mode_valid(int16_t mode) {
    // GZLE01 normal_move's shared ambient states.
    return mode >= 0 && mode <= 6;
}

bool bluewake_coop_pig_carry_mode_valid(int16_t mode) {
    // d_a_kb::carry_check enters 0xA; carry_move advances to 0xB.
    return mode == 0x0A || mode == 0x0B;
}

bool bluewake_coop_pig_swim_mode_valid(int16_t mode) {
    // GZLE01 d_a_kb::swim_move states entered after the outer m41E == 2
    // transition: water entry through the first surface/emerge sequence.
    return mode >= 0x14 && mode <= 0x19;
}

bool bluewake_coop_pig_combat_mode_valid(int16_t mode) {
    // GZLE01 attack_move modes reached by hit reactions, anger and recovery.
    return mode >= 0x1Eu && mode <= 0x24;
}

static bool pig_feed_visual_mode_valid(int16_t mode) {
    // ZeldaRET GZLE01 d_a_kb::esa_demo_move has explicit cases 0x28..0x31.
    return mode >= 0x28 && mode <= 0x31;
}

bool bluewake_coop_armos_animation_clip_valid(uint16_t clip) {
    // GZLE01 Rev 0 res/Object/Am2.arc assigns these ten BCK resources file
    // IDs 6-15. Keep this explicit so a corrupt peer cannot pass another
    // AM2 resource index to the guest animation initializer.
    switch (clip) {
        case BLUEWAKE_COOP_ARMOS_ANIMATION_BURUBURU:
        case BLUEWAKE_COOP_ARMOS_ANIMATION_DAMAGE:
        case BLUEWAKE_COOP_ARMOS_ANIMATION_DEAD1:
        case BLUEWAKE_COOP_ARMOS_ANIMATION_DEAD2:
        case BLUEWAKE_COOP_ARMOS_ANIMATION_DEAD3:
        case BLUEWAKE_COOP_ARMOS_ANIMATION_JUMP:
        case BLUEWAKE_COOP_ARMOS_ANIMATION_MAHI:
        case BLUEWAKE_COOP_ARMOS_ANIMATION_SLEEP:
        case BLUEWAKE_COOP_ARMOS_ANIMATION_START:
        case BLUEWAKE_COOP_ARMOS_ANIMATION_WAIT:
            return true;
        default:
            return false;
    }
}

bool bluewake_coop_kamome_animation_clip_valid(uint16_t clip) {
    // KAMOME requests name resources in the Kamome object archive. Keep this
    // visual-only ID inside the bounded 8-bit archive-local resource range.
    return clip <= 0x00FFu;
}

bool bluewake_coop_stalfos_animation_clip_valid(uint8_t clip) {
    // GZLE01 res/Object/St.arc assigns its BCK resources from 0x04 through 0x35.
    return clip >= 0x04u && clip <= 0x35u;
}

bool bluewake_coop_stalfos_action_valid(uint8_t action_state,
                                        uint8_t fight_behavior,
                                        uint8_t combat_substate) {
    // GZLE01 d_a_st uses top-level action states through 0x21, combat
    // behaviors through 0x65, and m02CC as a binary attack-side selector.
    return action_state <= 0x21u && fight_behavior <= 0x65u &&
           combat_substate <= 1u;
}

bool bluewake_coop_wizzrobe_animation_clip_valid(uint16_t clip) {
    // The full GZLE01 resource table is not yet enumerated; constrain this
    // visual-only metadata to an 8-bit animation resource index.
    return clip <= 0x00FFu;
}

static bool stalfos_animation_payload_valid(
    const BlueWakeCoopActorSnapshot* actor) {
    const bool flagged = (actor->state_flags &
        BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ANIMATION) != 0u;
    if (actor->profile_name != BLUEWAKE_COOP_STALFOS_PROFILE)
        return true;
    if (!flagged)
        return actor->pig_target_valid == 0u &&
            actor->pig_target_position_bits[0] == 0u &&
            actor->pig_target_position_bits[1] == 0u &&
            actor->pig_target_position_bits[2] == 0u;
    if ((actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME) == 0u)
        return false;
    const uint32_t body = actor->pig_target_position_bits[0];
    const uint32_t head = actor->pig_target_position_bits[1];
    return actor->pig_target_valid == 0u &&
        bluewake_coop_stalfos_animation_clip_valid((uint8_t)body) &&
        bluewake_coop_stalfos_animation_clip_valid((uint8_t)head) &&
        ((body >> 8u) & 0xFFu) <= 3u &&
        ((head >> 8u) & 0xFFu) <= 3u &&
        (body >> 24u) <= 32u && (head >> 24u) <= 32u &&
        (actor->pig_target_position_bits[2] & 0x7F800000u) !=
            0x7F800000u;
}

bool bluewake_coop_armos_action_valid(uint8_t action, uint8_t mode,
                                      uint8_t state) {
    return action <= 4u && mode <= 42u && state <= 8u;
}

bool bluewake_coop_armos_animation_valid(uint16_t clip, uint8_t loop_mode,
                                         int8_t speed_q4_4,
                                         uint8_t morph_frames) {
    return bluewake_coop_armos_animation_clip_valid(clip) &&
           loop_mode <= 3u && speed_q4_4 >= -64 && speed_q4_4 <= 64 &&
           morph_frames <= 32u;
}

static bool transform_valid(const BlueWakeCoopTransform* transform) {
    if (transform == NULL || transform->active > 1u)
        return false;
    for (unsigned axis = 0; axis < 3; ++axis) {
        if ((transform->position_bits[axis] & 0x7F800000u) == 0x7F800000u ||
            (transform->speed_bits[axis] & 0x7F800000u) == 0x7F800000u)
            return false;
    }
    return (transform->speed_f_bits & 0x7F800000u) != 0x7F800000u;
}

static bool pose_valid(const BlueWakeCoopPose* pose) {
    if (pose == NULL || pose->joint_count > BLUEWAKE_COOP_MAX_JOINTS)
        return false;
    for (uint16_t joint = 0; joint < pose->joint_count; ++joint)
        for (unsigned word = 0; word < BLUEWAKE_COOP_MATRIX_WORDS; ++word)
            if ((pose->matrices[joint][word] & 0x7F800000u) == 0x7F800000u)
                return false;
    return true;
}

static void write_u16(uint8_t* out, uint16_t value) {
    out[0] = (uint8_t)(value >> 8);
    out[1] = (uint8_t)value;
}

static uint16_t read_u16(const uint8_t* in) {
    return (uint16_t)(((uint16_t)in[0] << 8) | in[1]);
}

static void write_u32(uint8_t* out, uint32_t value) {
    out[0] = (uint8_t)(value >> 24);
    out[1] = (uint8_t)(value >> 16);
    out[2] = (uint8_t)(value >> 8);
    out[3] = (uint8_t)value;
}

static uint32_t read_u32(const uint8_t* in) {
    return ((uint32_t)in[0] << 24) | ((uint32_t)in[1] << 16) |
           ((uint32_t)in[2] << 8) | (uint32_t)in[3];
}

static void write_u64(uint8_t* out, uint64_t value) {
    for (unsigned i = 0; i < 8; ++i)
        out[i] = (uint8_t)(value >> (56u - 8u * i));
}

static uint64_t read_u64(const uint8_t* in) {
    uint64_t value = 0;
    for (unsigned i = 0; i < 8; ++i)
        value = (value << 8) | in[i];
    return value;
}

static bool pig_hit_command_valid(const BlueWakeCoopPigHitCommand* command) {
    return command != NULL && command->event_id != 0u &&
        command->origin_connection_generation != 0u &&
        command->actor_id != 0u && command->observed_revision != 0u &&
        command->origin_slot < BLUEWAKE_COOP_PLAYERS &&
        command->attacker_slot < BLUEWAKE_COOP_PLAYERS &&
        bluewake_coop_stage_name_valid(command->stage_name) &&
        command->health_before > 0 && command->health_before <= 127 &&
        command->health_after > 0 && command->health_after <= 127 &&
        ((command->health_after < command->health_before &&
          command->pig_behavior == 0u &&
          (command->pig_mode == 4 || command->pig_mode == 5)) ||
         (command->health_after == 10 && command->pig_behavior == 3u &&
          command->pig_mode == 0x21));
}

static bool pig_hit_result_value_valid(uint32_t value) {
    const uint8_t health_before =
        BLUEWAKE_COOP_PIG_HIT_RESULT_HEALTH_BEFORE(value);
    const uint8_t health_after =
        BLUEWAKE_COOP_PIG_HIT_RESULT_HEALTH_AFTER(value);
    const uint8_t behavior_after =
        BLUEWAKE_COOP_PIG_HIT_RESULT_BEHAVIOR_AFTER(value);
    const int16_t mode_after = (int16_t)(uint8_t)(value >> 24u);
    return health_before > 0u && health_before <= 127u &&
        health_after > 0u && health_after <= 127u &&
        ((health_after < health_before && behavior_after == 0u &&
          (mode_after == 4 || mode_after == 5)) ||
         (health_after == 10u && behavior_after == 3u &&
          mode_after == 0x21));
}

static bool world_event_awards_zero(const BlueWakeCoopWorldEvent* event) {
    static const uint8_t zero_resources[BLUEWAKE_COOP_PROGRESS_RESOURCES] = {0};
    return event->award_before_sequence == 0u &&
        event->award_after_sequence == 0u &&
        event->award_before_rupees == 0u && event->award_after_rupees == 0u &&
        event->award_stage_slot == 0u &&
        event->award_before_stage_keys == 0u &&
        event->award_after_stage_keys == 0u &&
        memcmp(event->award_before_resources, zero_resources,
               sizeof(zero_resources)) == 0 &&
        memcmp(event->award_after_resources, zero_resources,
               sizeof(zero_resources)) == 0;
}

bool bluewake_coop_beedle_trade_message_is_sale(uint16_t message_id) {
    switch (message_id) {
    case 0x0F7Cu: case 0x0F84u: case 0x0F89u: case 0x0F8Eu:
    case 0x0F93u: case 0x0F98u: case 0x0F9Du: case 0x0FD3u:
        return true;
    default:
        return false;
    }
}

bool bluewake_coop_beedle_sale_item(uint16_t message_id,
                                    uint8_t* item_id_out) {
    if (item_id_out == NULL)
        return false;
    switch (message_id) {
    case 0x0F7Cu: *item_id_out = 0x46u; return true; // Bokobaba Seed
    case 0x0F84u: *item_id_out = 0x45u; return true; // Skull Necklace
    case 0x0F89u: *item_id_out = 0x49u; return true; // Red Jelly
    case 0x0F8Eu: *item_id_out = 0x4Au; return true; // Green Jelly
    case 0x0F93u: *item_id_out = 0x4Bu; return true; // Blue Jelly
    case 0x0F98u: *item_id_out = 0x1Fu; return true; // Joy Pendant
    case 0x0F9Du: *item_id_out = 0x47u; return true; // Golden Feather
    case 0x0FD3u: *item_id_out = 0x48u; return true; // Knight's Crest
    default:
        *item_id_out = 0u;
        return false;
    }
}

bool bluewake_coop_beedle_trade_message_valid(uint16_t message_id) {
    if (bluewake_coop_beedle_trade_message_is_sale(message_id))
        return true;
    switch (message_id) {
    case 0x0F45u: case 0x0F46u: case 0x0F47u: case 0x0F68u:
    case 0x0F6Au: case 0x0F6Cu: case 0x0F6Eu: case 0x2F4Du:
    case 0x2F4Eu: case 0x2F4Fu: case 0x2F73u: case 0x2F75u:
    case 0x2F77u:
        return true;
    default:
        return false;
    }
}

static bool beedle_trade_event_valid(const BlueWakeCoopWorldEvent* event) {
    static const uint8_t zero_resources[BLUEWAKE_COOP_PROGRESS_RESOURCES] = {0};
    const uint16_t message =
        BLUEWAKE_COOP_BEEDLE_TRADE_MESSAGE(event->source_parameters);
    const bool sale = bluewake_coop_beedle_trade_message_is_sale(message);
    const uint16_t unit_price =
        BLUEWAKE_COOP_BEEDLE_TRADE_UNIT_PRICE(event->value);
    return event->value != 0u && (sale || unit_price == 0u) &&
        unit_price <= 5000u &&
        BLUEWAKE_COOP_BEEDLE_TRADE_ITEM(event->value) != 0u &&
        BLUEWAKE_COOP_BEEDLE_TRADE_QUANTITY(event->value) != 0u &&
        bluewake_coop_beedle_trade_message_valid(message) &&
        (bluewake_coop_beedle_trade_message_is_sale(message) ==
         (BLUEWAKE_COOP_BEEDLE_TRADE_ITEM(event->value) == 0x1Fu ||
          (BLUEWAKE_COOP_BEEDLE_TRADE_ITEM(event->value) >= 0x45u &&
           BLUEWAKE_COOP_BEEDLE_TRADE_ITEM(event->value) <= 0x4Bu))) &&
        BLUEWAKE_COOP_BEEDLE_TRADE_RUPEES(event->source_parameters) != 0u &&
        memcmp(event->stage_name, "Beedle", 6u) == 0 && event->room == 0 &&
        event->award_before_sequence == 0u &&
        event->award_after_sequence == 0u &&
        event->award_before_rupees <= 5000u &&
        event->award_after_rupees == 0u &&
        event->award_stage_slot == 0u &&
        event->award_before_stage_keys == 0u &&
        event->award_after_stage_keys == 0u &&
        memcmp(event->award_before_resources, zero_resources,
               sizeof(zero_resources)) == 0 &&
        memcmp(event->award_after_resources, zero_resources,
               sizeof(zero_resources)) == 0;
}

static bool beedle_trade_reserve_event_valid(
    const BlueWakeCoopWorldEvent* event) {
    return beedle_trade_event_valid(event);
}

static bool beedle_trade_finish_event_valid(
    const BlueWakeCoopWorldEvent* event) {
    static const uint8_t zero_resources[BLUEWAKE_COOP_PROGRESS_RESOURCES] = {0};
    return event->value <= 1u && event->source_parameters == 0u &&
        event->award_before_rupees <= 5000u &&
        (event->value != 0u
            ? event->award_after_rupees <= 5000u &&
              event->award_after_rupees != event->award_before_rupees
            : event->award_after_rupees == 0u) &&
        event->award_before_sequence == 0u &&
        event->award_after_sequence == 0u &&
        event->award_stage_slot == 0u &&
        event->award_before_stage_keys == 0u &&
        event->award_after_stage_keys == 0u &&
        memcmp(event->award_before_resources, zero_resources,
               sizeof(zero_resources)) == 0 &&
        memcmp(event->award_after_resources, zero_resources,
               sizeof(zero_resources)) == 0 &&
        memcmp(event->stage_name, "Beedle", 6u) == 0 && event->room == 0;
}

static void write_world_object(uint8_t* out,
                               const BlueWakeCoopWorldObject* object) {
    write_u64(out, object->entity_id);
    write_u32(out + 8u, object->revision);
    write_u32(out + 12u, object->value);
    out[16] = object->kind;
    out[17] = (uint8_t)object->room;
    memcpy(out + 18u, object->stage_name, BLUEWAKE_COOP_STAGE_NAME_SIZE);
    write_u32(out + 26u, object->source_parameters);
}

static bool read_world_object(const uint8_t* in,
                              BlueWakeCoopWorldObject* object) {
    object->entity_id = read_u64(in);
    object->revision = read_u32(in + 8u);
    object->value = read_u32(in + 12u);
    object->kind = in[16];
    object->room = (int8_t)in[17];
    memcpy(object->stage_name, in + 18u, BLUEWAKE_COOP_STAGE_NAME_SIZE);
    object->source_parameters = read_u32(in + 26u);
    object->tbox_small_key_receipt_committed = false;
    object->tbox_dungeon_item_baseline_sequence = 0u;
    object->tbox_dungeon_item_baseline_save_slot = 0u;
    object->tbox_dungeon_item_baseline_valid = false;
    object->tbox_dungeon_item_receipt_pending = false;
    object->tbox_dungeon_item_receipt_committed = false;
    object->tbox_heart_baseline_sequence = 0u;
    object->tbox_heart_baseline_maximum_health = 0u;
    object->tbox_heart_item_number = 0u;
    object->tbox_heart_baseline_valid = false;
    object->tbox_heart_receipt_pending = false;
    object->tbox_heart_receipt_committed = false;
    object->tbox_exact_baseline_sequence = 0u;
    object->tbox_exact_item_number = 0u;
    object->tbox_exact_flag_byte = 0u;
    object->tbox_exact_flag_mask = 0u;
    object->tbox_exact_kind = 0u;
    object->tbox_exact_baseline_item_slot = 0u;
    object->tbox_exact_baseline_count = 0u;
    memset(object->tbox_exact_baseline_bottle_slots, 0,
           sizeof(object->tbox_exact_baseline_bottle_slots));
    object->tbox_exact_baseline_valid = false;
    object->tbox_exact_receipt_pending = false;
    object->tbox_exact_receipt_committed = false;
    return object->entity_id != 0u && object->revision != 0u &&
           object->kind != 0u &&
           bluewake_coop_stage_name_valid(object->stage_name);
}

bool bluewake_coop_actor_snapshot_valid(
    const BlueWakeCoopActorSnapshot* actor) {
    if (actor == NULL || actor->revision == 0u || actor->active > 1u ||
        !bluewake_coop_stage_name_valid(actor->stage_name))
        return false;
    if (!stalfos_animation_payload_valid(actor))
        return false;
    const bool heavy_stone_profile =
        actor->profile_name == BLUEWAKE_COOP_DRC_STONE_PROFILE ||
        actor->profile_name == BLUEWAKE_COOP_STONE2_PROFILE;
    if (actor->carry_capability_flags &
            (uint8_t)~BLUEWAKE_COOP_CARRY_CAP_MASK ||
        (actor->carry_capability_flags != 0u &&
         (!heavy_stone_profile || actor->carrier_player == 0u)) ||
        actor->carry_prop > 1u ||
        actor->carry_draw_visible > 1u ||
        actor->carry_draw_visible_valid > 1u ||
        (actor->carry_draw_visible != 0u &&
         actor->carry_draw_visible_valid == 0u) ||
        (actor->carry_draw_visible_valid != 0u &&
         actor->profile_name != BLUEWAKE_COOP_ITEM_PROFILE) ||
        (actor->carry_draw_visible != 0u &&
         actor->profile_name != BLUEWAKE_COOP_ITEM_PROFILE) ||
        (actor->carry_prop != 0u && actor->active == 0u) ||
        (actor->carry_prop != 0u &&
         actor->profile_name != BLUEWAKE_COOP_ITEM_PROFILE &&
         actor->profile_name != BLUEWAKE_COOP_DRC_STONE_PROFILE &&
         actor->profile_name != BLUEWAKE_COOP_STONE2_PROFILE &&
         actor->profile_name != BLUEWAKE_COOP_BOMB_PROFILE))
        return false;
    if (actor->active != 0u) {
        if (actor->carrier_player > BLUEWAKE_COOP_PLAYERS ||
            actor->carrier_offset_valid > 1u ||
            (actor->carrier_offset_valid != 0u &&
             (actor->carrier_player == 0u ||
              (actor->carrier_offset_position_bits[0] &
               0x7F800000u) == 0x7F800000u ||
              (actor->carrier_offset_position_bits[1] &
               0x7F800000u) == 0x7F800000u ||
              (actor->carrier_offset_position_bits[2] &
               0x7F800000u) == 0x7F800000u)) ||
            (actor->carrier_offset_valid == 0u &&
             (actor->carrier_offset_position_bits[0] != 0u ||
              actor->carrier_offset_position_bits[1] != 0u ||
              actor->carrier_offset_position_bits[2] != 0u ||
              actor->carrier_offset_yaw != 0)))
        return false;
    } else if (actor->carrier_player != 0u ||
               actor->carrier_offset_valid != 0u ||
               actor->carrier_offset_position_bits[0] != 0u ||
               actor->carrier_offset_position_bits[1] != 0u ||
               actor->carrier_offset_position_bits[2] != 0u ||
               actor->carrier_offset_yaw != 0) {
        // A deletion tombstone cannot still be held. This applies to every
        // profile so a deleted prop cannot retain stale carrier state.
        return false;
    }
    if (actor->stalfos_death_switch_proof != 0u) {
        if (actor->profile_name != BLUEWAKE_COOP_STALFOS_PROFILE ||
            actor->active != 0u || actor->max_health <= 0 ||
            actor->health != 0 ||
            actor->runtime_created != 0u || actor->parent_is_root == 0u ||
            actor->parent_actor_id != 0u || actor->actor_id == 0u ||
            actor->stalfos_death_switch_id == 0xFFu ||
            actor->stalfos_death_switch_id >= 0xF0u ||
            actor->stalfos_death_switch_room >= 64u ||
            actor->room != (int8_t)actor->stalfos_death_switch_room ||
            (uint8_t)actor->spawn_angles[2] !=
                actor->stalfos_death_switch_id)
            return false;
    } else if (actor->stalfos_death_switch_id != 0u ||
               actor->stalfos_death_switch_room != 0u) {
        return false;
    }
    const bool rat_animation =
        actor->profile_name == BLUEWAKE_COOP_RAT_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_RAT_ANIMATION) != 0u;
    if (rat_animation) {
        if (actor->profile_name != BLUEWAKE_COOP_RAT_PROFILE ||
            (actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_RAT_ACTION) == 0u ||
            actor->rat_animation_clip == 0u ||
            (actor->rat_animation_loop_mode != 0u &&
             actor->rat_animation_loop_mode != 2u) ||
            (actor->rat_animation_morph_bits & 0x80000000u) != 0u ||
            (actor->rat_animation_morph_bits & 0x7F800000u) == 0x7F800000u ||
            actor->rat_animation_morph_bits > 0x437F0000u ||
            (actor->rat_animation_speed_bits & 0x80000000u) != 0u ||
            (actor->rat_animation_speed_bits & 0x7F800000u) == 0x7F800000u ||
            actor->rat_animation_speed_bits > 0x40800000u)
            return false;
    } else if (actor->rat_animation_clip != 0u ||
               actor->rat_animation_loop_mode != 0u ||
               actor->rat_animation_morph_bits != 0u ||
               actor->rat_animation_speed_bits != 0u) {
        return false;
    }
    // Actor-state bits are profile-scoped. 0x04 is also MOBLIN_ACTION, so
    // interpreting it as death without checking the profile rejects valid
    // Moblin action snapshots.
    const bool bokoblin_death_payload =
        actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
        (actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH) != 0u;
    if (bokoblin_death_payload) {
        if (actor->profile_name != BLUEWAKE_COOP_BOKOBLIN_PROFILE ||
            actor->health != 0 ||
            (actor->bokoblin_death_reaction_state != 1u &&
             actor->bokoblin_death_reaction_state != 2u) ||
            (actor->bokoblin_death_knockback_bits & 0x7F800000u) ==
                0x7F800000u)
            return false;
    } else if (actor->bokoblin_death_reaction_state != 0u ||
               actor->bokoblin_death_yaw != 0 ||
               actor->bokoblin_death_joint_angle != 0 ||
               actor->bokoblin_death_knockback_bits != 0u ||
               actor->bokoblin_death_joint_phase != 0u ||
               actor->bokoblin_death_joint_random[0] != 0 ||
               actor->bokoblin_death_joint_random[1] != 0 ||
               actor->bokoblin_death_joint_random[2] != 0 ||
               actor->bokoblin_death_joint_random[3] != 0) {
        return false;
    }
    if (actor->actor_id == 0u) {
        // Zero ID is reserved for a simulator scene-scope marker. It carries
        // no actor payload and is never a deletion tombstone. Its stage/room
        // identify the current publisher scope when the local Link actor is
        // temporarily unavailable.
        return actor->active == 0u && actor->profile_name == 0u &&
            actor->parameters == 0u &&
            actor->runtime_created == 0u &&
            actor->runtime_spawn_ordinal == 0u &&
            actor->runtime_birth_token == 0u &&
            actor->placement_set_id == 0u &&
            actor->owner_player == 0u &&
            (actor->owner_slot == BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED ||
             actor->owner_slot == 0u) &&
            actor->ownership_epoch == 0u &&
            actor->redead_mode == 0u &&
            actor->bokoblin_death_reaction_state == 0u &&
            actor->bokoblin_animation_clip == 0u &&
            actor->bokoblin_animation_loop_mode == 0u &&
            actor->bokoblin_animation_speed_q4_4 == 0 &&
            actor->bokoblin_animation_morph_frames == 0u &&
            actor->bokoblin_death_yaw == 0 &&
            actor->bokoblin_death_joint_angle == 0 &&
            actor->bokoblin_death_knockback_bits == 0u &&
            actor->bokoblin_death_joint_phase == 0u &&
            actor->bokoblin_death_joint_random[0] == 0 &&
            actor->bokoblin_death_joint_random[1] == 0 &&
            actor->bokoblin_death_joint_random[2] == 0 &&
            actor->bokoblin_death_joint_random[3] == 0 &&
            actor->disappear_item_table_idx == 0u &&
            actor->ship_sail_angle == 0 &&
            actor->ship_steering_angle == 0 &&
            actor->ship_head_angle_3a0 == 0 &&
            actor->ship_head_angle_3a2 == 0 &&
            actor->ship_state_flags == 0u &&
            actor->ship_target_speed_bits == 0u &&
            actor->ship_mode == 0u && actor->ship_next_mode == 0u &&
            actor->ship_part == 0u && actor->ship_attention_flags == 0u &&
            actor->movebox_mode == 0u && actor->movebox_afloat_phase == 0 &&
            actor->movebox_path_x == 0 && actor->movebox_path_z == 0 &&
            actor->movebox_walk_rate_bits == 0u &&
            actor->movebox_walk_direction == 0 &&
            actor->movebox_walk_frames == 0 &&
            actor->movebox_land_delay == 0 &&
            actor->state_flags == 0u && actor->moblin_mode == 0 &&
            actor->moblin_action == 0 && actor->darknut_mode == 0 &&
            actor->darknut_action == 0 &&
            actor->darknut_animation_clip == 0u &&
            actor->darknut_animation_loop_mode == 0u &&
            actor->darknut_animation_speed_q4_4 == 0 &&
            actor->darknut_animation_morph_frames == 0u &&
            actor->darknut_shield_animation_clip == 0u &&
            actor->darknut_shield_animation_loop_mode == 0u &&
            actor->darknut_shield_animation_speed_q4_4 == 0 &&
            actor->darknut_shield_animation_morph_frames == 0u &&
            actor->darknut_armor_animation_clip == 0u &&
            actor->darknut_armor_animation_loop_mode == 0u &&
            actor->darknut_armor_animation_speed_q4_4 == 0 &&
            actor->darknut_armor_animation_morph_frames == 0u &&
            actor->moblin_eye_frame == 0u &&
            actor->moblin_eye_active == 0u &&
            actor->moblin_eye_max_frame == 0u &&
            actor->moblin_eye_timer == 0u &&
            actor->chuchu_current_action == 0u && actor->chuchu_state == 0u &&
            actor->chuchu_death_animation_frame_bits == 0u &&
            actor->chuchu_death_animation_frame_valid == 0u &&
            actor->peahat_propeller_frame_bits == 0u &&
            actor->pig_mode == 0 && actor->pig_target_yaw == 0 &&
            actor->pig_carry_tilt_x == 0 &&
            actor->pig_carry_tilt_z == 0 &&
            actor->pig_combat_flash_phase == 0 &&
            actor->pig_combat_flash_blend_q8_8 == 0u &&
            actor->pig_wander_timer == 0 &&
            actor->pig_behavior == 0u && actor->pig_swim_phase == 0 &&
            actor->pig_carrier_player == 0u &&
            actor->pig_swim_timer == 0 &&
            actor->pig_swim_surface_state == 0u &&
            actor->pig_swim_animation_clip == 0u &&
            actor->pig_swim_animation_loop_mode == 0u &&
            actor->pig_swim_animation_speed_q4_4 == 0 &&
            actor->pig_swim_animation_morph_frames == 0u &&
            actor->pig_swim_animation_aux_clip == 0 &&
            actor->pig_swim_animation_valid == 0u &&
            actor->pig_target_valid == 0u &&
            actor->pig_feed_bait_actor_id == 0u &&
            actor->pig_target_position_bits[0] == 0u &&
            actor->pig_target_position_bits[1] == 0u &&
            actor->pig_target_position_bits[2] == 0u &&
            actor->armos_action == 0u && actor->armos_mode == 0u &&
            actor->armos_state == 0u && actor->armos_animation_clip == 0u &&
            actor->armos_animation_loop_mode == 0u &&
            actor->armos_animation_speed_q4_4 == 0 &&
            actor->armos_animation_morph_frames == 0u &&
            actor->wizzrobe_animation_clip == 0u &&
            actor->wizzrobe_animation_loop_mode == 0u &&
            actor->wizzrobe_animation_speed_q4_4 == 0 &&
            actor->wizzrobe_animation_morph_frames == 0u &&
            actor->kamome_animation_clip == 0u &&
            actor->kamome_animation_loop_mode == 0u &&
            actor->kamome_animation_speed_q4_4 == 0 &&
            actor->kamome_animation_morph_frames == 0u &&
            actor->kamome_sound_animation == 0u &&
            actor->kamome_target_valid == 0u &&
            actor->kamome_target_position_bits[0] == 0u &&
            actor->kamome_target_position_bits[1] == 0u &&
            actor->kamome_target_position_bits[2] == 0u &&
            actor->kamome_forward_target_valid == 0u &&
            actor->kamome_forward_target_bits == 0u &&
            actor->kamome_joint_rotations[0] == 0 &&
            actor->kamome_joint_rotations[1] == 0 &&
            actor->kamome_anim_state == 0u &&
            actor->kamome_move_state == 0 &&
            actor->moblin_animation_clip == 0u &&
            actor->moblin_animation_loop_mode == 0u &&
            actor->moblin_animation_speed_q4_4 == 0 &&
            actor->moblin_animation_morph_frames == 0u &&
            actor->swheavy_m328_bits == 0u &&
            actor->swheavy_top_pos_bits[0] == 0u &&
            actor->swheavy_top_pos_bits[1] == 0u &&
            actor->swheavy_top_pos_bits[2] == 0u &&
            actor->door_lock_state == BLUEWAKE_COOP_DOOR_LOCK_UNKNOWN;
    }
    if (actor->profile_name == UINT16_MAX)
        return false;
    if ((actor->profile_name == BLUEWAKE_COOP_DISAPPEAR_PROFILE &&
         (actor->runtime_created != 1u ||
          actor->disappear_item_table_idx > UINT16_MAX)) ||
        (actor->profile_name != BLUEWAKE_COOP_DISAPPEAR_PROFILE &&
         actor->disappear_item_table_idx != 0u))
        return false;
    // Shared-enemy HP is optional for profiles/states whose capture path has
    // no verified health source; 0/0 is the explicit unavailable sentinel.
    // Once present, require a positive maximum and an in-range current value.
    if (actor->active != 0u &&
        actor_has_shared_combat_health(actor->profile_name) &&
        !(actor->max_health == 0 && actor->health == 0) &&
        (actor->max_health <= 0 || actor->health < 0 ||
         actor->health > actor->max_health))
        return false;
    const bool swheavy_spring_state =
        actor->profile_name == BLUEWAKE_COOP_SWHEAVY_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_SWHEAVY_SPRING) != 0u;
    const bool swheavy_type2 =
        actor->profile_name == BLUEWAKE_COOP_SWHEAVY_PROFILE &&
        ((actor->parameters >> 24u) & 3u) == 2u;
    if ((swheavy_type2 && actor->active != 0u &&
         (!swheavy_spring_state || actor->parent_is_root == 0u ||
          actor->parent_actor_id != 0u)) ||
        (swheavy_spring_state &&
         (!swheavy_type2 || actor->active == 0u ||
          actor->parent_is_root == 0u || actor->parent_actor_id != 0u ||
          (actor->swheavy_m328_bits & 0x7F800000u) == 0x7F800000u ||
          (actor->swheavy_top_pos_bits[0] & 0x7F800000u) == 0x7F800000u ||
          (actor->swheavy_top_pos_bits[1] & 0x7F800000u) == 0x7F800000u ||
          (actor->swheavy_top_pos_bits[2] & 0x7F800000u) == 0x7F800000u)) ||
        (!swheavy_spring_state &&
         (actor->swheavy_m328_bits != 0u ||
          actor->swheavy_top_pos_bits[0] != 0u ||
          actor->swheavy_top_pos_bits[1] != 0u ||
          actor->swheavy_top_pos_bits[2] != 0u)))
        return false;
    if (actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE) {
        if (actor->pig_feed_bait_actor_id != 0u &&
            (actor->active == 0u ||
             actor->pig_feed_bait_actor_id == actor->actor_id))
            return false;
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION) != 0u) {
            if (actor->pig_behavior == 0u) {
                if (!bluewake_coop_pig_mode_valid(actor->pig_mode) ||
                    actor->pig_carrier_player != 0u ||
                    actor->pig_wander_timer < 0 ||
                    actor->pig_wander_timer > 100 ||
                    (actor->pig_mode == 6 &&
                     actor->pig_wander_timer != 0) ||
                    actor->pig_swim_phase != 0 ||
                    actor->pig_swim_timer != 0 ||
                    actor->pig_swim_surface_state != 0u ||
                    actor->pig_combat_flash_phase != 0 ||
                    actor->pig_combat_flash_blend_q8_8 != 0u)
                    return false;
            } else if (actor->pig_behavior == 1u) {
                if (!bluewake_coop_pig_carry_mode_valid(actor->pig_mode) ||
                    actor->pig_carrier_player < 1u ||
                    actor->pig_carrier_player > BLUEWAKE_COOP_PLAYERS ||
                    actor->pig_wander_timer != 0 ||
                    actor->pig_swim_phase != 0 ||
                    actor->pig_swim_timer != 0 ||
                    actor->pig_swim_surface_state != 0u ||
                    actor->pig_combat_flash_phase != 0 ||
                    actor->pig_combat_flash_blend_q8_8 != 0u)
                    return false;
            } else if (actor->pig_behavior == 2u) {
                if (!bluewake_coop_pig_swim_mode_valid(actor->pig_mode) ||
                    actor->pig_carrier_player != 0u ||
                    actor->pig_target_yaw != 0 ||
                    actor->pig_wander_timer != 0 ||
                    actor->pig_swim_timer < 0 ||
                    actor->pig_swim_timer > 30 ||
                    actor->pig_swim_surface_state > 1u ||
                    actor->pig_combat_flash_phase != 0 ||
                    actor->pig_combat_flash_blend_q8_8 != 0u ||
                    actor->pig_target_valid != 0u ||
                    actor->pig_target_position_bits[0] != 0u ||
                    actor->pig_target_position_bits[1] != 0u ||
                    actor->pig_target_position_bits[2] != 0u)
                    return false;
            } else if (actor->pig_behavior == 3u) {
                if (!bluewake_coop_pig_combat_mode_valid(actor->pig_mode) ||
                    actor->pig_carrier_player != 0u ||
                    actor->pig_target_yaw != 0 ||
                    actor->pig_wander_timer != 0 ||
                    actor->pig_swim_phase != 0 ||
                    actor->pig_swim_timer != 0 ||
                    actor->pig_swim_surface_state != 0u ||
                    actor->pig_combat_flash_blend_q8_8 > 256u ||
                    actor->pig_target_valid != 0u)
                    return false;
            } else if (actor->pig_behavior ==
                       BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL) {
                if (!pig_feed_visual_mode_valid(actor->pig_mode) ||
                    actor->pig_carrier_player != 0u ||
                    actor->pig_target_yaw != 0 ||
                    actor->pig_wander_timer != 0 ||
                    actor->pig_swim_phase != 0 ||
                    actor->pig_swim_timer != 0 ||
                    actor->pig_swim_surface_state != 0u ||
                    actor->pig_combat_flash_phase != 0 ||
                    actor->pig_combat_flash_blend_q8_8 != 0u ||
                    actor->pig_target_valid != 0u)
                    return false;
            } else {
                return false;
            }
        } else if (actor->pig_mode != 0 || actor->pig_target_yaw != 0 ||
                   actor->pig_wander_timer != 0 ||
                   actor->pig_behavior != 0u ||
                   actor->pig_carrier_player != 0u ||
                   actor->pig_swim_phase != 0 ||
                   actor->pig_swim_timer != 0 ||
                   actor->pig_swim_surface_state != 0u ||
                   actor->pig_combat_flash_phase != 0 ||
                   actor->pig_combat_flash_blend_q8_8 != 0u) {
            return false;
        }
        if (actor->pig_swim_animation_valid > 1u ||
            (actor->pig_swim_animation_valid == 0u &&
             (actor->pig_swim_animation_clip != 0u ||
              actor->pig_swim_animation_loop_mode != 0u ||
              actor->pig_swim_animation_speed_q4_4 != 0 ||
              actor->pig_swim_animation_morph_frames != 0u ||
              actor->pig_swim_animation_aux_clip != 0)) ||
            (actor->pig_swim_animation_valid != 0u &&
             ((actor->pig_behavior != 1u && actor->pig_behavior != 2u &&
               actor->pig_behavior != 3u &&
               actor->pig_behavior !=
                   BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL) ||
              actor->pig_swim_animation_clip == 0u ||
              actor->pig_swim_animation_clip > INT16_MAX ||
              actor->pig_swim_animation_loop_mode > 3u ||
              actor->pig_swim_animation_speed_q4_4 < -64 ||
              actor->pig_swim_animation_speed_q4_4 > 64 ||
              actor->pig_swim_animation_morph_frames > 32u ||
              actor->pig_swim_animation_aux_clip < -1)))
            return false;
    } else if (actor->pig_feed_bait_actor_id != 0u ||
               actor->pig_mode != 0 || actor->pig_target_yaw != 0 ||
               actor->pig_wander_timer != 0 || actor->pig_behavior != 0u ||
               actor->pig_swim_phase != 0 || actor->pig_swim_timer != 0 ||
               actor->pig_swim_surface_state != 0u ||
               actor->pig_swim_animation_clip != 0u ||
               actor->pig_swim_animation_loop_mode != 0u ||
               actor->pig_swim_animation_speed_q4_4 != 0 ||
               actor->pig_swim_animation_morph_frames != 0u ||
               actor->pig_swim_animation_aux_clip != 0 ||
               actor->pig_swim_animation_valid != 0u) {
        return false;
    }
    if (actor->profile_name != BLUEWAKE_COOP_PIG_PROFILE &&
        (actor->pig_feed_bait_actor_id != 0u ||
         actor->pig_swim_animation_clip != 0u ||
         actor->pig_swim_animation_loop_mode != 0u ||
         actor->pig_swim_animation_speed_q4_4 != 0 ||
         actor->pig_swim_animation_morph_frames != 0u ||
         actor->pig_swim_animation_aux_clip != 0 ||
         actor->pig_swim_animation_valid != 0u ||
         actor->pig_carrier_player != 0u ||
         actor->pig_combat_flash_phase != 0 ||
         actor->pig_combat_flash_blend_q8_8 != 0u))
        return false;
    if ((actor->pig_carry_tilt_x != 0 || actor->pig_carry_tilt_z != 0) &&
        !(actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
          actor->active != 0u &&
          (actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION) != 0u))
        return false;
    for (unsigned axis = 0; axis < 3u; ++axis)
        if ((actor->position_bits[axis] & 0x7F800000u) == 0x7F800000u ||
            (actor->speed_bits[axis] & 0x7F800000u) == 0x7F800000u ||
            (actor->spawn_position_bits[axis] & 0x7F800000u) == 0x7F800000u ||
            (actor->scale_bits[axis] & 0x7F800000u) == 0x7F800000u)
            return false;
    if ((actor->speed_f_bits & 0x7F800000u) == 0x7F800000u)
        return false;
    if (actor->kamome_target_valid > 1u || actor->pig_target_valid > 1u ||
        actor->kamome_forward_target_valid > 1u ||
        (actor->kamome_forward_target_valid == 0u &&
         actor->kamome_forward_target_bits != 0u) ||
        (actor->kamome_forward_target_valid != 0u &&
         (actor->profile_name != BLUEWAKE_COOP_KAMOME_PROFILE ||
          actor->active == 0u ||
          (actor->kamome_forward_target_bits & 0x7F800000u) ==
              0x7F800000u)) ||
        (actor->kamome_target_valid != 0u &&
         actor->pig_target_valid != 0u) ||
        (actor->kamome_target_valid == 0u &&
         (actor->kamome_target_position_bits[0] != 0u ||
          actor->kamome_target_position_bits[1] != 0u ||
          actor->kamome_target_position_bits[2] != 0u)) ||
        (actor->kamome_target_valid != 0u &&
         (actor->profile_name != BLUEWAKE_COOP_KAMOME_PROFILE ||
          actor->active == 0u ||
          (actor->kamome_target_position_bits[0] & 0x7F800000u) ==
              0x7F800000u ||
          (actor->kamome_target_position_bits[1] & 0x7F800000u) ==
              0x7F800000u ||
          (actor->kamome_target_position_bits[2] & 0x7F800000u) ==
              0x7F800000u)) ||
        (actor->pig_target_valid == 0u &&
         !(actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE &&
           (actor->state_flags &
            BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ANIMATION) != 0u) &&
         (actor->pig_target_position_bits[0] != 0u ||
          actor->pig_target_position_bits[1] != 0u ||
          actor->pig_target_position_bits[2] != 0u)) ||
        (actor->pig_target_valid == 0u &&
         (actor->pig_carrier_sample_id != 0u ||
          actor->pig_carrier_position_bits[0] != 0u ||
          actor->pig_carrier_position_bits[1] != 0u ||
          actor->pig_carrier_position_bits[2] != 0u ||
          actor->pig_carrier_shape_yaw != 0)) ||
        (actor->pig_target_valid != 0u &&
         (actor->profile_name != BLUEWAKE_COOP_PIG_PROFILE ||
          actor->active == 0u ||
          (actor->state_flags &
           BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION) == 0u ||
          (actor->pig_behavior == 0u ? actor->pig_mode > 5
                                     : actor->pig_behavior != 1u) ||
          (actor->pig_target_position_bits[0] & 0x7F800000u) ==
              0x7F800000u ||
          (actor->pig_target_position_bits[1] & 0x7F800000u) ==
              0x7F800000u ||
          (actor->pig_target_position_bits[2] & 0x7F800000u) ==
              0x7F800000u ||
          (actor->pig_behavior == 1u &&
           (actor->pig_carrier_sample_id == 0u ||
            (actor->pig_carrier_position_bits[0] & 0x7F800000u) ==
                0x7F800000u ||
            (actor->pig_carrier_position_bits[1] & 0x7F800000u) ==
                0x7F800000u ||
            (actor->pig_carrier_position_bits[2] & 0x7F800000u) ==
                0x7F800000u)) ||
          (actor->pig_behavior == 0u &&
           (actor->pig_carrier_sample_id != 0u ||
            actor->pig_carrier_position_bits[0] != 0u ||
            actor->pig_carrier_position_bits[1] != 0u ||
            actor->pig_carrier_position_bits[2] != 0u ||
            actor->pig_carrier_shape_yaw != 0)))))
        return false;
    if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
        (((actor->ship_target_speed_bits & 0x7F800000u) == 0x7F800000u) ||
         actor->ship_mode > 16u || actor->ship_next_mode > 16u ||
         actor->ship_part > 3u ||
         (actor->ship_attention_flags != 0u &&
          actor->ship_attention_flags != 0x80u) ||
         actor->parent_actor_id != 0u))
        return false;
    const bool movebox_runtime_state =
        actor->profile_name == BLUEWAKE_COOP_MOVEBOX_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_MOVEBOX_RUNTIME) != 0u;
    if (movebox_runtime_state) {
        if (actor->active == 0u || actor->runtime_created != 0u ||
            actor->parent_is_root == 0u || actor->parent_actor_id != 0u ||
            actor->movebox_mode > 2u ||
            (actor->movebox_walk_rate_bits & 0x7F800000u) == 0x7F800000u ||
            (actor->movebox_mode == 1u &&
             (actor->movebox_walk_direction < 0 ||
              actor->movebox_walk_direction > 3 ||
              (actor->movebox_walk_rate_bits & 0x7FFFFFFFu) == 0u)))
            return false;
    } else if (actor->movebox_mode != 0u ||
               actor->movebox_afloat_phase != 0 ||
               actor->movebox_path_x != 0 || actor->movebox_path_z != 0 ||
               actor->movebox_walk_rate_bits != 0u ||
               actor->movebox_walk_direction != 0 ||
               actor->movebox_walk_frames != 0 ||
               actor->movebox_land_delay != 0) {
        return false;
    }
    const bool is_door_profile =
        bluewake_coop_door_profile_supported(actor->profile_name);
    if (is_door_profile) {
        if (actor->door_lock_state > BLUEWAKE_COOP_DOOR_LOCK_UNLOCKED ||
            (!bluewake_coop_door_type_is_keyed(actor->profile_name,
                                               actor->parameters) &&
             actor->door_lock_state != BLUEWAKE_COOP_DOOR_LOCK_UNKNOWN))
            return false;
    } else if (actor->door_lock_state != BLUEWAKE_COOP_DOOR_LOCK_UNKNOWN) {
        return false;
    }
    if (actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE) {
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ACTION) == 0u) {
            if (actor->kamome_anim_state != 0u ||
                actor->kamome_move_state != 0 ||
                actor->kamome_joint_target_rotations[0] != 0 ||
                actor->kamome_joint_target_rotations[1] != 0)
                return false;
        } else if ((actor->state_flags &
                    BLUEWAKE_COOP_ACTOR_STATE_KAMOME) == 0u ||
                   (actor->parent_actor_id == 0u
                        ? actor->parent_is_root == 0u
                        : actor->parent_is_root != 0u) ||
                   !(actor->kamome_anim_state == 0u ||
                     actor->kamome_anim_state == 1u ||
                     actor->kamome_anim_state == 2u ||
                     actor->kamome_anim_state == 10u ||
                     actor->kamome_anim_state == 20u) ||
                   !(actor->kamome_move_state == -1 ||
                     actor->kamome_move_state == 0 ||
                     actor->kamome_move_state == 1 ||
                     actor->kamome_move_state == 10 ||
                     (actor->kamome_move_state >= 0x13 &&
                      actor->kamome_move_state <= 0x19))) {
            return false;
        }
    } else if (actor->kamome_anim_state != 0u ||
               actor->kamome_move_state != 0 ||
               actor->kamome_joint_target_rotations[0] != 0 ||
               actor->kamome_joint_target_rotations[1] != 0) {
        return false;
    }
    const bool root_placed_visibility_actor =
        actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
        actor->runtime_created == 0u && actor->parent_is_root != 0u &&
        actor->parent_actor_id == 0u;
    if (!root_placed_visibility_actor && actor->placement_set_id != 0u)
        return false;
    return actor->parent_is_root <= 1u && actor->runtime_created <= 1u &&
           (actor->owner_slot < BLUEWAKE_COOP_PLAYERS ||
            actor->owner_slot == BLUEWAKE_COOP_ACTOR_OWNER_SIMULATOR ||
            actor->owner_slot == BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED) &&
           ((actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
             actor->owner_player <= BLUEWAKE_COOP_PLAYERS) ||
            (actor->profile_name != BLUEWAKE_COOP_SHIP_PROFILE &&
             actor->owner_player == 0u &&
             actor->ship_sail_angle == 0 &&
             actor->ship_steering_angle == 0 &&
             actor->ship_head_angle_3a0 == 0 &&
             actor->ship_head_angle_3a2 == 0 &&
             actor->ship_state_flags == 0u &&
             actor->ship_target_speed_bits == 0u &&
             actor->ship_mode == 0u && actor->ship_next_mode == 0u &&
             actor->ship_part == 0u &&
             actor->ship_attention_flags == 0u)) &&
           (actor->runtime_created != 0u ||
            actor->runtime_spawn_ordinal == 0u) &&
           (actor->runtime_birth_token == 0u ||
            (actor->runtime_created == 1u && actor->active == 1u)) &&
           (actor->state_flags & (uint8_t)~(
                BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME |
                BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION |
                BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH |
                BLUEWAKE_COOP_ACTOR_STATE_PEAHAT_PROP_FRAME |
                BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ANIMATION |
                BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION |
                BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION |
                BLUEWAKE_COOP_ACTOR_STATE_KAMOME |
                BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION |
                BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ANIMATION |
                BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_PLAYBACK |
                BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_EYES |
                BLUEWAKE_COOP_ACTOR_STATE_SWHEAVY_SPRING |
                BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ANIMATION |
                BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ACTION |
                BLUEWAKE_COOP_ACTOR_STATE_RAT_TARGET |
                BLUEWAKE_COOP_ACTOR_STATE_BOMB_REST_TIME |
                BLUEWAKE_COOP_ACTOR_STATE_BOMB_EXPLOSION_VISUAL)) == 0u &&
           (((actor->profile_name == BLUEWAKE_COOP_BOMB_PROFILE &&
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_BOMB_REST_TIME) != 0u &&
              actor->bomb_rest_time >= 0 &&
              actor->bomb_rest_time <= 150) ||
             ((actor->profile_name != BLUEWAKE_COOP_BOMB_PROFILE ||
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_BOMB_REST_TIME) == 0u) &&
              actor->bomb_rest_time == 0))) &&
           (((actor->profile_name == BLUEWAKE_COOP_BOMB_PROFILE &&
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_BOMB_EXPLOSION_VISUAL) != 0u &&
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_BOMB_REST_TIME) != 0u &&
              actor->bomb_rest_time == 0 &&
              (actor->bomb_explosion_visual_kind ==
                   BLUEWAKE_COOP_BOMB_VISUAL_NORMAL ||
               actor->bomb_explosion_visual_kind ==
                   BLUEWAKE_COOP_BOMB_VISUAL_WATER)) ||
             ((actor->profile_name != BLUEWAKE_COOP_BOMB_PROFILE ||
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_BOMB_EXPLOSION_VISUAL) == 0u) &&
              actor->bomb_explosion_visual_kind ==
                  BLUEWAKE_COOP_BOMB_VISUAL_NONE))) &&
           ((actor->profile_name != BLUEWAKE_COOP_REDEAD_PROFILE &&
             actor->redead_mode == 0u) ||
            (actor->profile_name == BLUEWAKE_COOP_REDEAD_PROFILE &&
             (((actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_REDEAD_MODE) == 0u &&
               actor->redead_mode == 0u) ||
              ((actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_REDEAD_MODE) != 0u &&
               bluewake_coop_redead_mode_valid(actor->redead_mode) &&
               (actor->redead_mode != BLUEWAKE_COOP_REDEAD_MODE_DEATH ||
                actor->health == 0))))) &&
           (((actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME) == 0u &&
             actor->animation_frame_bits == 0u) ||
            ((actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME) != 0u &&
             (actor->profile_name == BLUEWAKE_COOP_TBOX_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_KEESE_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_CHUCHU_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_PEAHAT_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_ARMOS_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_WIZZROBE_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_KARGAROC_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_MORTH_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_GYORG_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_MOLGERA_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_RAT_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_CRAB_PROFILE ||
              actor->profile_name == BLUEWAKE_COOP_REDEAD_PROFILE) &&
             (actor->animation_frame_bits & 0x7F800000u) != 0x7F800000u)) &&
           (((actor->profile_name == BLUEWAKE_COOP_RAT_PROFILE &&
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_RAT_ACTION) != 0u &&
              actor->rat_behavior_mode <= 5u) ||
             (actor->rat_behavior_mode == 0u &&
              actor->rat_behavior_substate == 0u))) &&
           ((actor->profile_name == BLUEWAKE_COOP_RAT_PROFILE &&
             (actor->state_flags &
              BLUEWAKE_COOP_ACTOR_STATE_RAT_TARGET) != 0u)
                ? ((actor->state_flags &
                    BLUEWAKE_COOP_ACTOR_STATE_RAT_ACTION) != 0u &&
                   actor->rat_target_actor_id != 0u)
                : actor->rat_target_actor_id == 0u) &&
           (((actor->profile_name == BLUEWAKE_COOP_CRAB_PROFILE &&
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_CRAB_ACTION) != 0u &&
              actor->crab_movement_mode <= 10u &&
              actor->crab_water_state <= 1u &&
              actor->crab_burrow_state <= 1u &&
              (actor->crab_vertical_offset_bits & 0x7F800000u) !=
                  0x7F800000u &&
              (actor->crab_vertical_offset_bits & 0x7FFFFFFFu) <=
                  0x41B00000u &&
              ((actor->crab_animation_clip == 0u &&
                actor->crab_animation_speed_q4_4 == 0) ||
               (actor->crab_animation_clip != 0u &&
                actor->crab_animation_speed_q4_4 >= 0 &&
                actor->crab_animation_speed_q4_4 <= 64))) ||
             (actor->crab_movement_mode == 0u &&
              actor->crab_water_state == 0u &&
              actor->crab_burrow_state == 0u && actor->crab_state == 0u &&
              actor->crab_vertical_offset_bits == 0u &&
              actor->crab_animation_clip == 0u &&
              actor->crab_animation_speed_q4_4 == 0 &&
              actor->crab_timers[0] == 0 &&
              actor->crab_timers[1] == 0 &&
              actor->crab_timers[2] == 0 &&
              actor->crab_timers[3] == 0 &&
              actor->crab_target_yaw == 0 &&
              actor->crab_turn_step == 0))) &&
           ((actor->chuchu_death_animation_frame_valid == 0u &&
             actor->chuchu_death_animation_frame_bits == 0u) ||
            (actor->profile_name == BLUEWAKE_COOP_CHUCHU_PROFILE &&
             actor->chuchu_death_animation_frame_valid == 1u &&
             actor->chuchu_current_action == 4u &&
             actor->chuchu_state == 0x35u &&
             (actor->chuchu_death_animation_frame_bits &
              0x7F800000u) != 0x7F800000u)) &&
           ((actor->profile_name == BLUEWAKE_COOP_PEAHAT_PROFILE &&
             (((actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_PEAHAT_PROP_FRAME) == 0u &&
               actor->peahat_propeller_frame_bits == 0u) ||
              ((actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_PEAHAT_PROP_FRAME) != 0u &&
               (actor->peahat_propeller_frame_bits & 0x7F800000u) !=
                   0x7F800000u))) ||
            (actor->profile_name != BLUEWAKE_COOP_PEAHAT_PROFILE &&
             actor->peahat_propeller_frame_bits == 0u)) &&
           (((actor->profile_name != BLUEWAKE_COOP_BOKOBLIN_PROFILE ||
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ANIMATION) == 0u) &&
             (actor->state_flags &
              BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION) == 0u &&
             actor->bokoblin_mode == 0 && actor->bokoblin_action == 0 &&
             actor->bokoblin_animation_clip == 0u &&
             actor->bokoblin_animation_loop_mode == 0u &&
             actor->bokoblin_animation_speed_q4_4 == 0 &&
             actor->bokoblin_animation_morph_frames == 0u &&
             actor->bokoblin_invincible_timer == 0 &&
             actor->chuchu_current_action == 0u && actor->chuchu_state == 0u &&
            actor->pig_mode == 0 && actor->pig_target_yaw == 0 &&
            actor->pig_wander_timer == 0 &&
            actor->pig_behavior == 0u && actor->pig_swim_phase == 0 &&
            actor->pig_swim_timer == 0 &&
            actor->pig_swim_surface_state == 0u &&
             actor->armos_action == 0u && actor->armos_mode == 0u &&
             actor->armos_state == 0u && actor->armos_animation_clip == 0u &&
             actor->armos_animation_loop_mode == 0u &&
             actor->armos_animation_speed_q4_4 == 0 &&
             actor->armos_animation_morph_frames == 0u &&
             actor->wizzrobe_animation_clip == 0u &&
             actor->wizzrobe_animation_loop_mode == 0u &&
             actor->wizzrobe_animation_speed_q4_4 == 0 &&
             actor->wizzrobe_animation_morph_frames == 0u) ||
            ((actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_WIZZROBE_ANIMATION) != 0u &&
             actor->profile_name == BLUEWAKE_COOP_WIZZROBE_PROFILE &&
             bluewake_coop_wizzrobe_animation_clip_valid(
                 actor->wizzrobe_animation_clip) &&
             actor->wizzrobe_animation_loop_mode <= 3u &&
             actor->wizzrobe_animation_speed_q4_4 >= -64 &&
             actor->wizzrobe_animation_speed_q4_4 <= 64 &&
             actor->wizzrobe_animation_morph_frames <= 32u &&
             actor->armos_action == 0u && actor->armos_mode == 0u &&
             actor->armos_state == 0u &&
             actor->armos_animation_clip == 0u &&
             actor->armos_animation_loop_mode == 0u &&
             actor->armos_animation_speed_q4_4 == 0 &&
             actor->armos_animation_morph_frames == 0u &&
             actor->bokoblin_mode == 0 &&
             actor->bokoblin_action == 0 && actor->chuchu_current_action == 0u &&
             actor->chuchu_state == 0u) ||
            ((actor->state_flags &
              (BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ANIMATION |
               BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ACTION)) != 0u &&
             actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE &&
             (((actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ACTION) == 0u &&
               actor->armos_action == 0u && actor->armos_mode == 0u &&
               actor->armos_state == 0u) ||
              (((actor->state_flags &
                 BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ACTION) != 0u) &&
               bluewake_coop_stalfos_action_valid(
                   actor->armos_action, actor->armos_mode,
                   actor->armos_state))) &&
             actor->bokoblin_mode == 0 && actor->bokoblin_action == 0 &&
             actor->chuchu_current_action == 0u && actor->chuchu_state == 0u &&
             actor->armos_animation_clip == 0u &&
             actor->armos_animation_loop_mode == 0u &&
             actor->armos_animation_speed_q4_4 == 0 &&
             actor->armos_animation_morph_frames == 0u) ||
            ((actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION) != 0u &&
             actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
             actor->bokoblin_invincible_timer >= 0 &&
             (((actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ANIMATION) == 0u &&
               actor->bokoblin_animation_clip == 0u &&
               actor->bokoblin_animation_loop_mode == 0u &&
               actor->bokoblin_animation_speed_q4_4 == 0 &&
               actor->bokoblin_animation_morph_frames == 0u) ||
              ((actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ANIMATION) != 0u &&
               actor->bokoblin_animation_loop_mode <= 4u &&
               actor->bokoblin_animation_speed_q4_4 >= -64 &&
               actor->bokoblin_animation_speed_q4_4 <= 64 &&
               actor->bokoblin_animation_morph_frames <= 32u)) &&
             actor->chuchu_current_action == 0u && actor->chuchu_state == 0u &&
             actor->armos_action == 0u && actor->armos_mode == 0u &&
             actor->armos_state == 0u && actor->armos_animation_clip == 0u &&
             actor->armos_animation_loop_mode == 0u &&
             actor->armos_animation_speed_q4_4 == 0 &&
             actor->armos_animation_morph_frames == 0u) ||
            (((actor->state_flags & (BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION |
                                     BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ANIMATION)) != 0u) &&
             actor->profile_name == BLUEWAKE_COOP_ARMOS_PROFILE &&
             (((actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION) == 0u &&
               actor->armos_action == 0u && actor->armos_mode == 0u &&
               actor->armos_state == 0u) ||
              ((actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION) != 0u &&
               bluewake_coop_armos_action_valid(actor->armos_action,
                   actor->armos_mode, actor->armos_state))) &&
             (((actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ANIMATION) == 0u &&
               actor->armos_animation_clip == 0u &&
               actor->armos_animation_loop_mode == 0u &&
               actor->armos_animation_speed_q4_4 == 0 &&
               actor->armos_animation_morph_frames == 0u) ||
              ((actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ANIMATION) != 0u &&
               bluewake_coop_armos_animation_valid(actor->armos_animation_clip,
                   actor->armos_animation_loop_mode,
                   actor->armos_animation_speed_q4_4,
                   actor->armos_animation_morph_frames))) &&
             actor->bokoblin_mode == 0 && actor->bokoblin_action == 0 &&
             actor->chuchu_current_action == 0u && actor->chuchu_state == 0u) ||
            ((actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_CHUCHU_ACTION) != 0u &&
             actor->profile_name == BLUEWAKE_COOP_CHUCHU_PROFILE &&
             actor->bokoblin_mode == 0 && actor->bokoblin_action == 0 &&
             actor->armos_action == 0u && actor->armos_mode == 0u &&
             actor->armos_state == 0u && actor->armos_animation_clip == 0u &&
             actor->armos_animation_loop_mode == 0u &&
             actor->armos_animation_speed_q4_4 == 0 &&
             actor->armos_animation_morph_frames == 0u) ||
            ((actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_RAT_ACTION) != 0u &&
             actor->profile_name == BLUEWAKE_COOP_RAT_PROFILE &&
             actor->bokoblin_mode == 0 && actor->bokoblin_action == 0 &&
             actor->bokoblin_invincible_timer == 0 &&
             actor->chuchu_current_action == 0u && actor->chuchu_state == 0u &&
             actor->pig_mode == 0 && actor->pig_target_yaw == 0 &&
             actor->pig_wander_timer == 0 && actor->pig_behavior == 0u &&
             actor->pig_swim_phase == 0 && actor->pig_swim_timer == 0 &&
             actor->pig_swim_surface_state == 0u &&
             actor->armos_action == 0u && actor->armos_mode == 0u &&
             actor->armos_state == 0u && actor->armos_animation_clip == 0u &&
             actor->armos_animation_loop_mode == 0u &&
             actor->armos_animation_speed_q4_4 == 0 &&
             actor->armos_animation_morph_frames == 0u &&
             actor->wizzrobe_animation_clip == 0u &&
             actor->wizzrobe_animation_loop_mode == 0u &&
             actor->wizzrobe_animation_speed_q4_4 == 0 &&
             actor->wizzrobe_animation_morph_frames == 0u) ||
            ((actor->state_flags &
              BLUEWAKE_COOP_ACTOR_STATE_BOMB_REST_TIME) != 0u &&
             actor->profile_name == BLUEWAKE_COOP_BOMB_PROFILE &&
             actor->bomb_rest_time >= 0 && actor->bomb_rest_time <= 150 &&
             (((actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_BOMB_EXPLOSION_VISUAL) == 0u &&
               actor->bomb_explosion_visual_kind ==
                   BLUEWAKE_COOP_BOMB_VISUAL_NONE) ||
              ((actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_BOMB_EXPLOSION_VISUAL) != 0u &&
               actor->bomb_rest_time == 0 &&
               (actor->bomb_explosion_visual_kind ==
                    BLUEWAKE_COOP_BOMB_VISUAL_NORMAL ||
                actor->bomb_explosion_visual_kind ==
                    BLUEWAKE_COOP_BOMB_VISUAL_WATER)))) ||
            ((actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_CRAB_ACTION) != 0u &&
             actor->profile_name == BLUEWAKE_COOP_CRAB_PROFILE) ||
            ((actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION) != 0u &&
             actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
             ((actor->pig_behavior == 0u &&
               bluewake_coop_pig_mode_valid(actor->pig_mode) &&
               actor->pig_wander_timer >= 0 &&
               actor->pig_wander_timer <= 100 &&
               actor->pig_swim_phase == 0 && actor->pig_swim_timer == 0 &&
               actor->pig_swim_surface_state == 0u &&
               actor->pig_combat_flash_phase == 0 &&
               actor->pig_combat_flash_blend_q8_8 == 0u) ||
              (actor->pig_behavior == 1u &&
               bluewake_coop_pig_carry_mode_valid(actor->pig_mode) &&
               actor->pig_carrier_player >= 1u &&
               actor->pig_carrier_player <= BLUEWAKE_COOP_PLAYERS &&
               actor->pig_target_yaw == 0 && actor->pig_wander_timer == 0 &&
               actor->pig_swim_phase == 0 && actor->pig_swim_timer == 0 &&
               actor->pig_swim_surface_state == 0u &&
               actor->pig_combat_flash_phase == 0 &&
               actor->pig_combat_flash_blend_q8_8 == 0u) ||
              (actor->pig_behavior == 2u &&
               bluewake_coop_pig_swim_mode_valid(actor->pig_mode) &&
               actor->pig_carrier_player == 0u &&
               actor->pig_target_yaw == 0 && actor->pig_wander_timer == 0 &&
               actor->pig_swim_timer >= 0 &&
               actor->pig_swim_timer <= 30 &&
               actor->pig_swim_surface_state <= 1u &&
               actor->pig_combat_flash_phase == 0 &&
               actor->pig_combat_flash_blend_q8_8 == 0u &&
               actor->pig_target_valid == 0u) ||
              (actor->pig_behavior == 3u &&
               bluewake_coop_pig_combat_mode_valid(actor->pig_mode) &&
               actor->pig_carrier_player == 0u &&
               actor->pig_target_yaw == 0 && actor->pig_wander_timer == 0 &&
               actor->pig_swim_phase == 0 && actor->pig_swim_timer == 0 &&
               actor->pig_swim_surface_state == 0u &&
               actor->pig_combat_flash_blend_q8_8 <= 256u &&
               actor->pig_target_valid == 0u) ||
              (actor->pig_behavior ==
                   BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL &&
               pig_feed_visual_mode_valid(actor->pig_mode) &&
               actor->pig_carrier_player == 0u &&
               actor->pig_target_yaw == 0 && actor->pig_wander_timer == 0 &&
               actor->pig_swim_phase == 0 && actor->pig_swim_timer == 0 &&
               actor->pig_swim_surface_state == 0u &&
               actor->pig_combat_flash_phase == 0 &&
               actor->pig_combat_flash_blend_q8_8 == 0u &&
               actor->pig_target_valid == 0u)) &&
             actor->bokoblin_mode == 0 && actor->bokoblin_action == 0 &&
             actor->chuchu_current_action == 0u && actor->chuchu_state == 0u &&
             actor->armos_action == 0u && actor->armos_mode == 0u &&
             actor->armos_state == 0u && actor->armos_animation_clip == 0u &&
             actor->armos_animation_loop_mode == 0u &&
             actor->armos_animation_speed_q4_4 == 0 &&
             actor->armos_animation_morph_frames == 0u) ||
            ((actor->state_flags &
              BLUEWAKE_COOP_ACTOR_STATE_REDEAD_MODE) != 0u &&
             actor->profile_name == BLUEWAKE_COOP_REDEAD_PROFILE &&
             bluewake_coop_redead_mode_valid(actor->redead_mode)) ||
            ((actor->state_flags &
              BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ACTION) != 0u &&
             actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
             actor->bokoblin_mode == 0 && actor->bokoblin_action == 0 &&
             actor->chuchu_current_action == 0u && actor->chuchu_state == 0u &&
             actor->armos_action == 0u && actor->armos_mode == 0u &&
             actor->armos_state == 0u && actor->armos_animation_clip == 0u &&
             actor->armos_animation_loop_mode == 0u &&
             actor->armos_animation_speed_q4_4 == 0 &&
             actor->armos_animation_morph_frames == 0u)) &&
           ((actor->profile_name != BLUEWAKE_COOP_MOBLIN_PROFILE &&
             actor->moblin_mode == 0 && actor->moblin_action == 0 &&
             actor->moblin_invincible_timer == 0) ||
            (actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
             (((actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION) == 0u &&
               actor->moblin_mode == 0 && actor->moblin_action == 0 &&
               actor->moblin_invincible_timer == 0) ||
              ((actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION) != 0u &&
               actor->moblin_invincible_timer >= 0)))) &&
           (((actor->profile_name != BLUEWAKE_COOP_DARKNUT_PROFILE ||
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION) == 0u) &&
             actor->darknut_mode == 0 && actor->darknut_action == 0) ||
            (actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE &&
             (actor->state_flags &
              BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION) != 0u)) &&
           (((actor->profile_name != BLUEWAKE_COOP_DARKNUT_PROFILE ||
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ANIMATION) == 0u) &&
             actor->darknut_animation_clip == 0u &&
             actor->darknut_animation_loop_mode == 0u &&
             actor->darknut_animation_speed_q4_4 == 0 &&
             actor->darknut_animation_morph_frames == 0u) ||
            ((actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE &&
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ANIMATION) != 0u) &&
             actor->darknut_animation_loop_mode <= 3u)) &&
           (((actor->profile_name != BLUEWAKE_COOP_DARKNUT_PROFILE ||
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_SHIELD_ANIMATION) == 0u) &&
             actor->darknut_shield_animation_clip == 0u &&
             actor->darknut_shield_animation_loop_mode == 0u &&
             actor->darknut_shield_animation_speed_q4_4 == 0 &&
             actor->darknut_shield_animation_morph_frames == 0u) ||
            ((actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE &&
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_SHIELD_ANIMATION) != 0u) &&
             actor->darknut_shield_animation_loop_mode <= 3u)) &&
           (((actor->profile_name != BLUEWAKE_COOP_DARKNUT_PROFILE ||
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ARMOR_ANIMATION) == 0u) &&
             actor->darknut_armor_animation_clip == 0u &&
             actor->darknut_armor_animation_loop_mode == 0u &&
             actor->darknut_armor_animation_speed_q4_4 == 0 &&
             actor->darknut_armor_animation_morph_frames == 0u) ||
            ((actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE &&
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ARMOR_ANIMATION) != 0u) &&
             actor->darknut_armor_animation_loop_mode <= 3u)) &&
            (((actor->profile_name == BLUEWAKE_COOP_WIZZROBE_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_WIZZROBE_ANIMATION) != 0u)) ||
             (actor->wizzrobe_animation_clip == 0u &&
              actor->wizzrobe_animation_loop_mode == 0u &&
              actor->wizzrobe_animation_speed_q4_4 == 0 &&
              actor->wizzrobe_animation_morph_frames == 0u)) &&
            (((actor->profile_name != BLUEWAKE_COOP_KAMOME_PROFILE ||
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_KAMOME) == 0u) &&
             actor->kamome_joint_rotations[0] == 0 &&
             actor->kamome_joint_rotations[1] == 0) ||
            ((actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_KAMOME) != 0u) &&
             actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE)) &&
           ((((actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION) == 0u ||
              actor->profile_name != BLUEWAKE_COOP_KAMOME_PROFILE) &&
             actor->kamome_animation_clip == 0u &&
             actor->kamome_animation_loop_mode == 0u &&
             actor->kamome_animation_speed_q4_4 == 0 &&
             actor->kamome_animation_morph_frames == 0u &&
             actor->kamome_sound_animation == 0u) ||
            ((actor->state_flags &
              (BLUEWAKE_COOP_ACTOR_STATE_KAMOME |
               BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION)) ==
             (BLUEWAKE_COOP_ACTOR_STATE_KAMOME |
              BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION) &&
              actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
              bluewake_coop_kamome_animation_clip_valid(
                  actor->kamome_animation_clip) &&
              actor->kamome_animation_loop_mode <= 3u)) &&
           (((actor->profile_name != BLUEWAKE_COOP_MOBLIN_PROFILE ||
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ANIMATION) == 0u) &&
             actor->moblin_animation_clip == 0u &&
             actor->moblin_animation_loop_mode == 0u &&
             actor->moblin_animation_speed_q4_4 == 0 &&
             actor->moblin_animation_morph_frames == 0u) ||
            ((actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ANIMATION) == 0u) &&
             actor->moblin_animation_clip == 0u &&
             actor->moblin_animation_morph_frames == 0u) ||
            ((actor->state_flags &
              BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ANIMATION) != 0u &&
             actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
             actor->moblin_animation_loop_mode <=
                (((actor->state_flags &
                   BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_PLAYBACK) != 0u)
                    ? 4u : 3u))) &&
           (((actor->state_flags &
              BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_PLAYBACK) == 0u &&
             actor->moblin_animation_loop_mode == 0u &&
             actor->moblin_animation_speed_q4_4 == 0) ||
            ((actor->state_flags &
              BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_PLAYBACK) != 0u &&
             actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
             actor->moblin_animation_loop_mode <= 4u) ||
            ((actor->state_flags &
              BLUEWAKE_COOP_ACTOR_STATE_MOVEBOX_RUNTIME) != 0u &&
             actor->profile_name == BLUEWAKE_COOP_MOVEBOX_PROFILE &&
             actor->moblin_animation_clip == 0u &&
             actor->moblin_animation_loop_mode == 0u &&
             actor->moblin_animation_speed_q4_4 == 0 &&
             actor->moblin_animation_morph_frames == 0u)) &&
           (((actor->profile_name != BLUEWAKE_COOP_MOBLIN_PROFILE ||
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_EYES) == 0u) &&
             actor->moblin_eye_frame == 0u &&
             actor->moblin_eye_active == 0u &&
             actor->moblin_eye_max_frame == 0u &&
             actor->moblin_eye_timer == 0u) ||
            ((actor->state_flags &
              BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_EYES) != 0u &&
             actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
             actor->moblin_eye_frame <= 12u &&
             actor->moblin_eye_active <= 1u &&
             (actor->moblin_eye_max_frame == 0u ||
              actor->moblin_eye_max_frame == 12u) &&
             (actor->moblin_eye_active == 0u ||
              actor->moblin_eye_max_frame == 12u) &&
             actor->moblin_eye_frame <= actor->moblin_eye_max_frame &&
             actor->moblin_eye_timer <= 59u)) &&
           (actor->pig_swim_animation_valid <= 1u);
}

bool bluewake_coop_actor_snapshot_release_disconnected_pig_carrier(
    BlueWakeCoopActorSnapshot* actor, uint8_t connected_player_mask) {
    if (actor == NULL)
        return false;
    if (actor->profile_name != BLUEWAKE_COOP_PIG_PROFILE ||
        actor->pig_behavior != 1u)
        return true;
    if (actor->pig_carrier_player < 1u ||
        actor->pig_carrier_player > BLUEWAKE_COOP_PLAYERS ||
        !bluewake_coop_pig_carry_mode_valid(actor->pig_mode))
        return false;
    const uint8_t carrier_bit =
        (uint8_t)(1u << (actor->pig_carrier_player - 1u));
    if ((connected_player_mask & carrier_bit) != 0u)
        return true;

    // Keep the pig at its last authoritative transform, but stop sending a
    // carry state that would bind the replica to a departed local Link.
    // State 0/mode 0 makes the client resume ordinary roaming AI.
    actor->pig_behavior = 0u;
    actor->pig_carrier_player = 0u;
    actor->pig_mode = 0;
    actor->pig_target_yaw = 0;
    actor->pig_wander_timer = 0;
    actor->pig_swim_phase = 0;
    actor->pig_swim_timer = 0;
    actor->pig_swim_surface_state = 0u;
    actor->pig_swim_animation_clip = 0u;
    actor->pig_swim_animation_loop_mode = 0u;
    actor->pig_swim_animation_speed_q4_4 = 0;
    actor->pig_swim_animation_morph_frames = 0u;
    actor->pig_swim_animation_aux_clip = 0;
    actor->pig_swim_animation_valid = 0u;
    actor->pig_target_valid = 0u;
    actor->pig_feed_bait_actor_id = 0u;
    actor->pig_combat_flash_phase = 0;
    actor->pig_combat_flash_blend_q8_8 = 0u;
    memset(actor->pig_target_position_bits, 0,
           sizeof(actor->pig_target_position_bits));
    actor->pig_carrier_sample_id = 0u;
    memset(actor->pig_carrier_position_bits, 0,
           sizeof(actor->pig_carrier_position_bits));
    actor->pig_carrier_shape_yaw = 0;
    return true;
}

// Incoming actor updates are untrusted state deltas. Keep their transforms
// usable when a secondary enemy's HP sample is corrupt; the relay's enemy
// merge path independently rejects that HP pair and retains canonical health.
// Outgoing frames still use the strict validator above.
static bool actor_snapshot_update_valid(
    const BlueWakeCoopActorSnapshot* actor) {
    if (bluewake_coop_actor_snapshot_valid(actor))
        return true;
    if (actor == NULL || actor->active == 0u ||
        !actor_has_shared_combat_health(actor->profile_name))
        return false;
    BlueWakeCoopActorSnapshot sanitized = *actor;
    sanitized.max_health = 1;
    sanitized.health = 0;
    return bluewake_coop_actor_snapshot_valid(&sanitized);
}

static void write_actor_snapshot(uint8_t* out,
                                 const BlueWakeCoopActorSnapshot* actor) {
    memset(out, 0, BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE);
    write_u64(out, actor->actor_id);
    write_u32(out + 8u, actor->revision);
    write_u16(out + 12u, actor->profile_name);
    write_u32(out + 14u, actor->parameters);
    memcpy(out + 18u, actor->stage_name, BLUEWAKE_COOP_STAGE_NAME_SIZE);
    out[26] = (uint8_t)actor->room;
    out[27] = actor->active;
    for (unsigned axis = 0; axis < 3u; ++axis) {
        write_u32(out + 28u + axis * 4u, actor->position_bits[axis]);
        write_u32(out + 40u + axis * 4u, actor->speed_bits[axis]);
    }
    for (unsigned axis = 0; axis < 3u; ++axis) {
        write_u16(out + 52u + axis * 2u,
                  (uint16_t)actor->current_angles[axis]);
        write_u16(out + 58u + axis * 2u,
                  (uint16_t)actor->shape_angles[axis]);
    }
    if (actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION) != 0u) {
        // KAMOME has no shared health gameplay. Reuse its two health bytes
        // for the visual transition's quantized morph duration and Q4.4 speed.
        out[64] = actor->kamome_animation_morph_frames;
        out[65] = (uint8_t)actor->kamome_animation_speed_q4_4;
    } else {
        out[64] = (uint8_t)actor->max_health;
        out[65] = (uint8_t)actor->health;
    }
    for (unsigned axis = 0u; axis < 3u; ++axis) {
        write_u32(out + 66u + axis * 4u,
                  actor->spawn_position_bits[axis]);
        write_u16(out + 78u + axis * 2u,
                  (uint16_t)actor->spawn_angles[axis]);
        write_u32(out + 84u + axis * 4u, actor->scale_bits[axis]);
    }
    out[96] = (uint8_t)actor->argument;
    out[97] = actor->parent_is_root;
    out[98] = (uint8_t)actor->spawn_room;
    out[99] = actor->runtime_created;
    write_u16(out + 100u, actor->runtime_spawn_ordinal);
    out[102] = actor->state_flags;
    write_u32(out + 103u, actor->animation_frame_bits);
    write_u32(out + 107u, actor->speed_f_bits);
    if (actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
        actor->pig_behavior == 1u && actor->pig_target_valid != 0u) {
        write_u64(out + 149u, actor->pig_carrier_sample_id);
        for (unsigned axis = 0u; axis < 3u; ++axis)
            write_u32(out + 157u + axis * 4u,
                      actor->pig_carrier_position_bits[axis]);
        write_u16(out + 169u,
                  (uint16_t)actor->pig_carrier_shape_yaw);
    }
    if (actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH) != 0u) {
        out[149] = (uint8_t)actor->bokoblin_death_reaction_state;
        write_u16(out + 150u, (uint16_t)actor->bokoblin_death_yaw);
        write_u16(out + 152u,
                  (uint16_t)actor->bokoblin_death_joint_angle);
        write_u32(out + 154u, actor->bokoblin_death_knockback_bits);
        write_u32(out + 158u, actor->bokoblin_death_joint_phase);
        for (unsigned i = 0u; i < 4u; ++i)
            write_u16(out + 162u + i * 2u,
                      (uint16_t)actor->bokoblin_death_joint_random[i]);
    }
    if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE) {
        write_u16(out + 149u, (uint16_t)actor->ship_head_angle_3a0);
        write_u16(out + 151u, (uint16_t)actor->ship_head_angle_3a2);
    }
    if (actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE) {
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_SHIELD_ANIMATION) != 0u) {
            write_u16(out + 149u, actor->darknut_shield_animation_clip);
            out[151] = actor->darknut_shield_animation_loop_mode;
            out[152] = (uint8_t)actor->darknut_shield_animation_speed_q4_4;
            out[153] = actor->darknut_shield_animation_morph_frames;
        }
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ARMOR_ANIMATION) != 0u) {
            write_u16(out + 154u, actor->darknut_armor_animation_clip);
            out[156] = actor->darknut_armor_animation_loop_mode;
            out[157] = (uint8_t)actor->darknut_armor_animation_speed_q4_4;
            out[158] = actor->darknut_armor_animation_morph_frames;
        }
    }
    if (actor->profile_name == BLUEWAKE_COOP_SWHEAVY_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_SWHEAVY_SPRING) != 0u) {
        // SWHEAVY is a root placement; its four spring words replace fields
        // used by unrelated actor profiles in this fixed record.
        write_u32(out + 111u, actor->swheavy_m328_bits);
        write_u32(out + 115u, actor->swheavy_top_pos_bits[0]);
        write_u32(out + 119u, actor->swheavy_top_pos_bits[1]);
        write_u32(out + 123u, actor->swheavy_top_pos_bits[2]);
    } else if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE) {
        write_u16(out + 111u, (uint16_t)actor->ship_sail_angle);
        write_u16(out + 113u, (uint16_t)actor->ship_steering_angle);
        write_u32(out + 115u, actor->ship_state_flags);
        out[119] = actor->ship_mode;
        out[120] = actor->ship_next_mode;
        out[121] = actor->ship_part;
        out[122] = actor->ship_attention_flags;
        write_u32(out + 123u, actor->ship_target_speed_bits);
    } else if (actor->profile_name == BLUEWAKE_COOP_MOVEBOX_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_MOVEBOX_RUNTIME) != 0u) {
        out[149] = actor->movebox_mode;
        write_u16(out + 150u, (uint16_t)actor->movebox_afloat_phase);
        write_u32(out + 152u, (uint32_t)actor->movebox_path_x);
        write_u32(out + 156u, (uint32_t)actor->movebox_path_z);
        write_u32(out + 160u, actor->movebox_walk_rate_bits);
        write_u32(out + 164u, (uint32_t)actor->movebox_walk_direction);
        write_u16(out + 168u, (uint16_t)actor->movebox_walk_frames);
        write_u16(out + 170u, (uint16_t)actor->movebox_land_delay);
    } else if (actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_KAMOME) != 0u) {
        write_u16(out + 111u,
                  (uint16_t)actor->kamome_joint_rotations[0]);
        write_u16(out + 113u,
                  (uint16_t)actor->kamome_joint_rotations[1]);
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ACTION) != 0u) {
            if (actor->parent_actor_id != 0u) {
                out[128] = actor->kamome_anim_state;
                out[129] = (uint8_t)actor->kamome_move_state;
                write_u16(out + 130u,
                          (uint16_t)actor->kamome_joint_target_rotations[0]);
                write_u16(out + 132u,
                          (uint16_t)actor->kamome_joint_target_rotations[1]);
            } else {
                out[115] = actor->kamome_anim_state;
                out[116] = (uint8_t)actor->kamome_move_state;
                write_u16(out + 117u,
                          (uint16_t)actor->kamome_joint_target_rotations[0]);
                write_u16(out + 119u,
                          (uint16_t)actor->kamome_joint_target_rotations[1]);
                memset(out + 121u, 0, 2u);
            }
        }
    } else if (actor->profile_name == BLUEWAKE_COOP_REDEAD_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_REDEAD_MODE) != 0u) {
        out[111] = actor->redead_mode;
        out[112] = 0u;
        out[113] = 0u;
        out[114] = 0u;
    } else if (actor->profile_name == BLUEWAKE_COOP_DISAPPEAR_PROFILE) {
        write_u32(out + 111u, actor->disappear_item_table_idx);
    } else if (actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ACTION) != 0u) {
        write_u16(out + 111u, actor->armos_action);
        out[113] = actor->armos_mode;
        out[114] = actor->armos_state;
    } else if (actor->profile_name == BLUEWAKE_COOP_RAT_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_RAT_ACTION) != 0u) {
        out[111] = actor->rat_behavior_mode;
        out[112] = actor->rat_behavior_substate;
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_RAT_ANIMATION) != 0u) {
            write_u16(out + 113u, actor->rat_animation_clip);
            out[115] = actor->rat_animation_loop_mode;
            write_u32(out + 116u, actor->rat_animation_morph_bits);
            write_u32(out + 120u, actor->rat_animation_speed_bits);
        }
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_RAT_TARGET) != 0u)
            write_u64(out + 128u, actor->rat_target_actor_id);
    } else if (actor->profile_name == BLUEWAKE_COOP_BOMB_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_BOMB_REST_TIME) != 0u) {
        write_u16(out + 111u, (uint16_t)actor->bomb_rest_time);
        if (actor->profile_name == BLUEWAKE_COOP_BOMB_PROFILE &&
            (actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_BOMB_EXPLOSION_VISUAL) != 0u)
            out[113] = actor->bomb_explosion_visual_kind;
    } else if (actor->profile_name == BLUEWAKE_COOP_CRAB_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_CRAB_ACTION) != 0u) {
        out[111] = actor->crab_movement_mode;
        out[112] = actor->crab_water_state;
        out[113] = actor->crab_burrow_state;
        out[114] = actor->crab_state;
        write_u32(out + 149u, actor->crab_vertical_offset_bits);
        write_u16(out + 153u, actor->crab_animation_clip);
        out[155] = (uint8_t)actor->crab_animation_speed_q4_4;
        for (unsigned i = 0u; i < 4u; ++i)
            write_u16(out + 156u + i * 2u,
                      (uint16_t)actor->crab_timers[i]);
        write_u16(out + 164u, (uint16_t)actor->crab_target_yaw);
        write_u16(out + 166u, (uint16_t)actor->crab_turn_step);
    } else if (actor->profile_name == BLUEWAKE_COOP_ARMOS_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION) != 0u) {
        out[111] = actor->armos_action;
        out[112] = actor->armos_mode;
        out[113] = actor->armos_state;
        out[114] = 0u;
    } else if (actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION) != 0u) {
        write_u16(out + 111u, (uint16_t)actor->moblin_mode);
        write_u16(out + 113u, (uint16_t)actor->moblin_action);
        write_u16(out + 132u, (uint16_t)actor->moblin_invincible_timer);
    } else if ((actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION) != 0u) {
        write_u16(out + 111u, (uint16_t)actor->darknut_mode);
        write_u16(out + 113u, (uint16_t)actor->darknut_action);
    } else if (actor->profile_name == BLUEWAKE_COOP_CHUCHU_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_CHUCHU_ACTION) != 0u) {
        write_u16(out + 111u, actor->chuchu_current_action);
        write_u16(out + 113u, actor->chuchu_state);
    } else {
        if (actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
            (actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION) != 0u) {
            write_u16(out + 111u, (uint16_t)actor->pig_mode);
            write_u16(out + 113u, (uint16_t)(actor->pig_behavior == 2u
                ? actor->pig_swim_phase
                : actor->pig_behavior == 3u
                    ? actor->pig_combat_flash_phase
                    : actor->pig_target_yaw));
        } else {
            write_u16(out + 111u, (uint16_t)actor->bokoblin_mode);
            write_u16(out + 113u, (uint16_t)actor->bokoblin_action);
        }
    }
    if (actor->profile_name == BLUEWAKE_COOP_RAT_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_RAT_ANIMATION) != 0u) {
        write_u16(out + 149u, actor->rat_animation_clip);
        out[151] = actor->rat_animation_loop_mode;
        write_u32(out + 152u, actor->rat_animation_morph_bits);
        write_u32(out + 156u, actor->rat_animation_speed_bits);
    }
    if (actor->profile_name != BLUEWAKE_COOP_SHIP_PROFILE &&
        !(actor->profile_name == BLUEWAKE_COOP_SWHEAVY_PROFILE &&
          (actor->state_flags &
           BLUEWAKE_COOP_ACTOR_STATE_SWHEAVY_SPRING) != 0u) &&
        !(actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
          (actor->state_flags &
           BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ACTION) != 0u &&
          actor->parent_actor_id == 0u))
        write_u64(out + 115u, actor->parent_actor_id);
    if (actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION) != 0u) {
        write_u16(out + 123u, actor->kamome_animation_clip);
        out[125] = actor->kamome_animation_loop_mode;
        out[126] = actor->kamome_sound_animation;
    } else if (actor->profile_name == BLUEWAKE_COOP_SWHEAVY_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_SWHEAVY_SPRING) != 0u) {
        // Spring words were written in the profile-specific block above.
    } else if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE) {
        // The trailing profile-scoped word above is Red Lions target speed.
    } else if (actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ANIMATION) != 0u) {
        const uint32_t body = actor->pig_target_position_bits[0];
        const uint32_t head = actor->pig_target_position_bits[1];
        out[123] = (uint8_t)body;
        out[124] = (uint8_t)(body >> 8u);
        out[125] = (uint8_t)(body >> 16u);
        out[126] = (uint8_t)(body >> 24u);
        out[127] = (uint8_t)head;
        out[128] = (uint8_t)(head >> 8u);
        out[129] = (uint8_t)(head >> 16u);
        out[130] = (uint8_t)(head >> 24u);
    } else if (actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ANIMATION) != 0u) {
        write_u16(out + 123u, actor->bokoblin_animation_clip);
        out[125] = actor->bokoblin_animation_loop_mode;
        out[126] = (uint8_t)actor->bokoblin_animation_speed_q4_4;
        out[127] = actor->bokoblin_animation_morph_frames;
    } else if (actor->profile_name == BLUEWAKE_COOP_WIZZROBE_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_WIZZROBE_ANIMATION) != 0u) {
        write_u16(out + 123u, actor->wizzrobe_animation_clip);
        out[125] = actor->wizzrobe_animation_loop_mode;
        out[126] = (uint8_t)actor->wizzrobe_animation_speed_q4_4;
        out[127] = actor->wizzrobe_animation_morph_frames;
    } else if (actor->profile_name == BLUEWAKE_COOP_ARMOS_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ANIMATION) != 0u) {
        write_u16(out + 123u, actor->armos_animation_clip);
        out[125] = actor->armos_animation_loop_mode;
        out[126] = (uint8_t)actor->armos_animation_speed_q4_4;
        out[127] = actor->armos_animation_morph_frames;
    } else if (actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_KAMOME) != 0u) {
        write_u32(out + 123u, 0u);
    } else if (actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
               (actor->state_flags &
                (BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ANIMATION |
                 BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_PLAYBACK)) != 0u) {
        write_u16(out + 123u,
            (actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ANIMATION) != 0u
                ? actor->moblin_animation_clip : 0u);
        out[125] = actor->moblin_animation_loop_mode;
        out[126] = (uint8_t)actor->moblin_animation_speed_q4_4;
        out[127] = (actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ANIMATION) != 0u
            ? actor->moblin_animation_morph_frames : 0u;
    } else if (actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ANIMATION) != 0u) {
        write_u16(out + 123u, actor->darknut_animation_clip);
        out[125] = actor->darknut_animation_loop_mode;
        out[126] = (uint8_t)actor->darknut_animation_speed_q4_4;
        out[127] = actor->darknut_animation_morph_frames;
    } else if (actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE) {
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION) != 0u) {
            write_u16(out + 123u,
                (uint16_t)(actor->pig_behavior == 2u
                    ? actor->pig_swim_timer
                    : actor->pig_behavior == 3u
                        ? actor->pig_combat_flash_blend_q8_8
                        : actor->pig_wander_timer));
            out[125] = actor->pig_behavior;
            out[126] = actor->pig_swim_surface_state;
            out[127] = actor->pig_carrier_player;
        } else {
            write_u32(out + 123u, 0u);
            out[127] = 0u;
        }
    } else {
        write_u16(out + 123u, (uint16_t)actor->moblin_mode);
        write_u16(out + 125u, (uint16_t)actor->moblin_action);
    }
    if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE)
        out[127] = actor->owner_player;
    else if (bluewake_coop_door_profile_supported(actor->profile_name))
        out[127] = actor->door_lock_state;
    out[172] = actor->carrier_player;
    if (actor->carrier_offset_valid != 0u) {
        for (unsigned axis = 0u; axis < 3u; ++axis)
            write_u32(out + 173u + axis * 4u,
                      actor->carrier_offset_position_bits[axis]);
        write_u16(out + 185u,
                  (uint16_t)actor->carrier_offset_yaw);
        out[187] |= 0x01u;
    }
    if (actor->carry_prop != 0u)
        out[187] |= 0x02u;
    if (actor->carry_draw_visible != 0u)
        out[187] |= 0x04u;
    if (actor->carry_draw_visible_valid != 0u)
        out[187] |= 0x08u;
    if ((actor->carry_capability_flags &
         BLUEWAKE_COOP_CARRY_CAP_POWER_BRACELET_OWNED) != 0u)
        out[187] |= 0x10u;
    if ((actor->carry_capability_flags &
         BLUEWAKE_COOP_CARRY_CAP_POWER_BRACELET_EQUIPPED) != 0u)
        out[187] |= 0x20u;
    if (actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_EYES) != 0u) {
        out[128] = actor->moblin_eye_frame;
        out[129] = actor->moblin_eye_active;
        out[130] = actor->moblin_eye_max_frame;
        out[131] = actor->moblin_eye_timer;
    }
    if (actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION) != 0u)
        write_u16(out + 128u,
                  (uint16_t)actor->bokoblin_invincible_timer);
    if (actor->profile_name == BLUEWAKE_COOP_CHUCHU_PROFILE &&
        actor->chuchu_death_animation_frame_valid != 0u) {
        write_u32(out + 128u,
                  actor->chuchu_death_animation_frame_bits);
        out[132] = 1u;
    }
    if (actor->profile_name == BLUEWAKE_COOP_PEAHAT_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_PEAHAT_PROP_FRAME) != 0u)
        write_u32(out + 128u, actor->peahat_propeller_frame_bits);
    if (actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
        actor->pig_swim_animation_valid != 0u) {
        write_u16(out + 128u, actor->pig_swim_animation_clip);
        out[130] = actor->pig_swim_animation_loop_mode;
        out[131] = (uint8_t)actor->pig_swim_animation_speed_q4_4;
        out[132] = actor->pig_swim_animation_morph_frames;
        out[133] = 1u;
        write_u16(out + 134u,
                  (uint16_t)actor->pig_swim_animation_aux_clip);
    }
    if (actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
        actor->runtime_created == 0u && actor->parent_is_root != 0u &&
        actor->parent_actor_id == 0u)
        write_u16(out + 134u, actor->placement_set_id);
    out[136] = actor->owner_slot;
    write_u32(out + 137u, actor->ownership_epoch);
    write_u32(out + 141u, actor->runtime_birth_token);
    write_u16(out + 145u, (uint16_t)actor->pig_carry_tilt_x);
    write_u16(out + 147u, (uint16_t)actor->pig_carry_tilt_z);
    if (actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE &&
        actor->stalfos_death_switch_proof != 0u) {
        out[168] = 0xA5u;
        out[169] = actor->stalfos_death_switch_id;
        out[170] = actor->stalfos_death_switch_room;
    }
    if (actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ANIMATION) != 0u)
        write_u32(out + 131u, actor->pig_target_position_bits[2]);
}

bool bluewake_coop_actor_snapshot_equal_except_pose(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second) {
    if (first == NULL || second == NULL)
        return false;
    uint8_t first_wire[BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE];
    uint8_t second_wire[BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE];
    write_actor_snapshot(first_wire, first);
    write_actor_snapshot(second_wire, second);
    memset(first_wire + 8u, 0, sizeof(uint32_t));
    memset(second_wire + 8u, 0, sizeof(uint32_t));
    memset(first_wire + 28u, 0, 36u);
    memset(second_wire + 28u, 0, 36u);
    memset(first_wire + 64u, 0, 2u);
    memset(second_wire + 64u, 0, 2u);
    memset(first_wire + 103u, 0, 8u);
    memset(second_wire + 103u, 0, 8u);
    return memcmp(first_wire, second_wire, sizeof(first_wire)) == 0;
}

static bool read_actor_snapshot(const uint8_t* in,
                                BlueWakeCoopActorSnapshot* actor,
                                bool allow_invalid_enemy_health) {
    actor->actor_id = read_u64(in);
    actor->revision = read_u32(in + 8u);
    actor->profile_name = read_u16(in + 12u);
    actor->parameters = read_u32(in + 14u);
    memcpy(actor->stage_name, in + 18u, BLUEWAKE_COOP_STAGE_NAME_SIZE);
    actor->room = (int8_t)in[26];
    actor->active = in[27];
    for (unsigned axis = 0; axis < 3u; ++axis) {
        actor->position_bits[axis] = read_u32(in + 28u + axis * 4u);
        actor->speed_bits[axis] = read_u32(in + 40u + axis * 4u);
    }
    for (unsigned axis = 0; axis < 3u; ++axis) {
        actor->current_angles[axis] =
            (int16_t)read_u16(in + 52u + axis * 2u);
        actor->shape_angles[axis] =
            (int16_t)read_u16(in + 58u + axis * 2u);
    }
    actor->max_health = (int8_t)in[64];
    actor->health = (int8_t)in[65];
    for (unsigned axis = 0u; axis < 3u; ++axis) {
        actor->spawn_position_bits[axis] = read_u32(in + 66u + axis * 4u);
        actor->spawn_angles[axis] = (int16_t)read_u16(in + 78u + axis * 2u);
        actor->scale_bits[axis] = read_u32(in + 84u + axis * 4u);
    }
    actor->argument = (int8_t)in[96];
    actor->parent_is_root = in[97];
    actor->spawn_room = (int8_t)in[98];
    actor->runtime_created = in[99];
    actor->runtime_spawn_ordinal = read_u16(in + 100u);
    actor->state_flags = in[102];
    actor->animation_frame_bits = read_u32(in + 103u);
    actor->speed_f_bits = read_u32(in + 107u);
    actor->kamome_animation_clip = 0u;
    actor->kamome_animation_loop_mode = 0u;
    actor->kamome_animation_speed_q4_4 = 0;
    actor->kamome_animation_morph_frames = 0u;
    actor->kamome_sound_animation = 0u;
    actor->kamome_anim_state = 0u;
    actor->kamome_move_state = 0;
    actor->kamome_joint_target_rotations[0] = 0;
    actor->kamome_joint_target_rotations[1] = 0;
    actor->moblin_animation_clip = 0u;
    actor->moblin_animation_loop_mode = 0u;
    actor->moblin_animation_speed_q4_4 = 0;
    actor->moblin_animation_morph_frames = 0u;
    actor->moblin_invincible_timer = 0;
    actor->moblin_eye_frame = 0u;
    actor->moblin_eye_active = 0u;
    actor->moblin_eye_max_frame = 0u;
    actor->moblin_eye_timer = 0u;
    actor->disappear_item_table_idx = 0u;
    actor->owner_slot = BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED;
    actor->ownership_epoch = 0u;
    actor->runtime_birth_token = read_u32(in + 141u);
    actor->pig_carry_tilt_x = (int16_t)read_u16(in + 145u);
    actor->pig_carry_tilt_z = (int16_t)read_u16(in + 147u);
    actor->bokoblin_death_reaction_state = 0u;
    actor->bokoblin_death_yaw = 0;
    actor->bokoblin_death_joint_angle = 0;
    actor->bokoblin_death_knockback_bits = 0u;
    actor->bokoblin_death_joint_phase = 0u;
    memset(actor->bokoblin_death_joint_random, 0,
           sizeof(actor->bokoblin_death_joint_random));
    actor->ship_sail_angle = 0;
    actor->ship_steering_angle = 0;
    actor->ship_head_angle_3a0 = 0;
    actor->ship_head_angle_3a2 = 0;
    actor->ship_state_flags = 0u;
    actor->ship_target_speed_bits = 0u;
    actor->ship_mode = 0u;
    actor->ship_next_mode = 0u;
    actor->ship_part = 0u;
    actor->ship_attention_flags = 0u;
    actor->carrier_player = 0u;
    memset(actor->carrier_offset_position_bits, 0,
           sizeof(actor->carrier_offset_position_bits));
    actor->carrier_offset_yaw = 0;
    actor->carrier_offset_valid = 0u;
    actor->movebox_mode = 0u;
    actor->movebox_afloat_phase = 0;
    actor->movebox_path_x = 0;
    actor->movebox_path_z = 0;
    actor->movebox_walk_rate_bits = 0u;
    actor->movebox_walk_direction = 0;
    actor->movebox_walk_frames = 0;
    actor->movebox_land_delay = 0;
    actor->swheavy_m328_bits = 0u;
    memset(actor->swheavy_top_pos_bits, 0,
           sizeof(actor->swheavy_top_pos_bits));
    actor->door_lock_state = 0u;
    actor->kamome_target_valid = 0u;
    actor->kamome_forward_target_valid = 0u;
    actor->kamome_forward_target_bits = 0u;
    actor->placement_set_id = 0u;
    memset(actor->kamome_target_position_bits, 0,
           sizeof(actor->kamome_target_position_bits));
    actor->pig_target_valid = 0u;
    actor->pig_feed_bait_actor_id = 0u;
    actor->pig_combat_flash_phase = 0;
    actor->pig_combat_flash_blend_q8_8 = 0u;
    memset(actor->pig_target_position_bits, 0,
           sizeof(actor->pig_target_position_bits));
    actor->pig_carrier_sample_id = 0u;
    memset(actor->pig_carrier_position_bits, 0,
           sizeof(actor->pig_carrier_position_bits));
    actor->pig_carrier_shape_yaw = 0;
    actor->rat_behavior_mode = 0u;
    actor->rat_behavior_substate = 0u;
    actor->rat_target_actor_id = 0u;
    actor->rat_animation_clip = 0u;
    actor->rat_animation_loop_mode = 0u;
    actor->rat_animation_morph_bits = 0u;
    actor->rat_animation_speed_bits = 0u;
    actor->bomb_rest_time = 0;
    actor->bomb_explosion_visual_kind = BLUEWAKE_COOP_BOMB_VISUAL_NONE;
    actor->crab_movement_mode = 0u;
    actor->crab_water_state = 0u;
    actor->crab_burrow_state = 0u;
    actor->crab_state = 0u;
    actor->crab_vertical_offset_bits = 0u;
    actor->crab_animation_clip = 0u;
    actor->crab_animation_speed_q4_4 = 0;
    memset(actor->crab_timers, 0, sizeof(actor->crab_timers));
    actor->crab_target_yaw = 0;
    actor->crab_turn_step = 0;
    if (actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION) != 0u) {
        actor->kamome_animation_morph_frames = in[64];
        actor->kamome_animation_speed_q4_4 = (int8_t)in[65];
        actor->max_health = 0;
        actor->health = 0;
    }
    actor->bokoblin_mode = 0;
    actor->bokoblin_action = 0;
    actor->bokoblin_animation_clip = 0u;
    actor->bokoblin_animation_loop_mode = 0u;
    actor->bokoblin_animation_speed_q4_4 = 0;
    actor->bokoblin_animation_morph_frames = 0u;
    actor->bokoblin_invincible_timer = 0;
    actor->bokoblin_death_reaction_state = 0u;
    actor->bokoblin_death_yaw = 0;
    actor->bokoblin_death_joint_angle = 0;
    actor->bokoblin_death_knockback_bits = 0u;
    actor->bokoblin_death_joint_phase = 0u;
    memset(actor->bokoblin_death_joint_random, 0,
           sizeof(actor->bokoblin_death_joint_random));
    actor->moblin_mode = 0;
    actor->moblin_action = 0;
    actor->chuchu_current_action = 0u;
    actor->chuchu_state = 0u;
    actor->chuchu_death_animation_frame_bits = 0u;
    actor->chuchu_death_animation_frame_valid = 0u;
    actor->peahat_propeller_frame_bits = 0u;
    actor->pig_mode = 0;
    actor->pig_target_yaw = 0;
    actor->pig_carry_tilt_x = 0;
    actor->pig_carry_tilt_z = 0;
    actor->pig_wander_timer = 0;
    actor->pig_behavior = 0u;
    actor->pig_swim_phase = 0;
    actor->pig_swim_timer = 0;
    actor->pig_swim_surface_state = 0u;
    actor->pig_carrier_player = 0u;
    actor->pig_swim_animation_clip = 0u;
    actor->pig_swim_animation_loop_mode = 0u;
    actor->pig_swim_animation_speed_q4_4 = 0;
    actor->pig_swim_animation_morph_frames = 0u;
    actor->pig_swim_animation_aux_clip = 0;
    actor->pig_swim_animation_valid = 0u;
    actor->armos_action = 0u;
    actor->armos_mode = 0u;
    actor->armos_state = 0u;
    actor->armos_animation_clip = 0u;
    actor->armos_animation_loop_mode = 0u;
    actor->armos_animation_speed_q4_4 = 0;
    actor->armos_animation_morph_frames = 0u;
    actor->wizzrobe_animation_clip = 0u;
    actor->wizzrobe_animation_loop_mode = 0u;
    actor->wizzrobe_animation_speed_q4_4 = 0;
    actor->wizzrobe_animation_morph_frames = 0u;
    actor->redead_mode = 0u;
    actor->darknut_mode = 0;
    actor->darknut_action = 0;
    actor->darknut_animation_clip = 0u;
    actor->darknut_animation_loop_mode = 0u;
    actor->darknut_animation_speed_q4_4 = 0;
    actor->darknut_animation_morph_frames = 0u;
    actor->darknut_shield_animation_clip = 0u;
    actor->darknut_shield_animation_loop_mode = 0u;
    actor->darknut_shield_animation_speed_q4_4 = 0;
    actor->darknut_shield_animation_morph_frames = 0u;
    actor->darknut_armor_animation_clip = 0u;
    actor->darknut_armor_animation_loop_mode = 0u;
    actor->darknut_armor_animation_speed_q4_4 = 0;
    actor->darknut_armor_animation_morph_frames = 0u;
    actor->stalfos_death_switch_proof = 0u;
    actor->stalfos_death_switch_id = 0u;
    actor->stalfos_death_switch_room = 0u;
    if (actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ACTION) != 0u) {
        const uint16_t action_state = read_u16(in + 111u);
        if (action_state > UINT8_MAX ||
            !bluewake_coop_stalfos_action_valid(
                (uint8_t)action_state, in[113], in[114]))
            return false;
        actor->armos_action = (uint8_t)action_state;
        actor->armos_mode = in[113];
        actor->armos_state = in[114];
    }
    if (actor->profile_name == BLUEWAKE_COOP_SWHEAVY_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_SWHEAVY_SPRING) != 0u) {
        actor->swheavy_m328_bits = read_u32(in + 111u);
        actor->swheavy_top_pos_bits[0] = read_u32(in + 115u);
        actor->swheavy_top_pos_bits[1] = read_u32(in + 119u);
        actor->swheavy_top_pos_bits[2] = read_u32(in + 123u);
    } else if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE) {
        actor->ship_sail_angle = (int16_t)read_u16(in + 111u);
        actor->ship_steering_angle = (int16_t)read_u16(in + 113u);
        actor->ship_state_flags = read_u32(in + 115u);
        actor->ship_mode = in[119];
        actor->ship_next_mode = in[120];
        actor->ship_part = in[121];
        actor->ship_attention_flags = in[122];
        if (actor->ship_attention_flags != 0u &&
            actor->ship_attention_flags != 0x80u)
            return false;
        actor->ship_target_speed_bits = read_u32(in + 123u);
    } else if (actor->profile_name == BLUEWAKE_COOP_CHUCHU_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_CHUCHU_ACTION) != 0u) {
        const uint16_t current_action = read_u16(in + 111u);
        const uint16_t action_state = read_u16(in + 113u);
        if (current_action > UINT8_MAX || action_state > UINT8_MAX)
            return false;
        actor->chuchu_current_action = (uint8_t)current_action;
        actor->chuchu_state = (uint8_t)action_state;
    } else if (actor->profile_name == BLUEWAKE_COOP_RAT_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_RAT_ACTION) != 0u) {
        actor->rat_behavior_mode = in[111];
        actor->rat_behavior_substate = in[112];
        if (actor->rat_behavior_mode > 5u || in[124] != 0u ||
            in[125] != 0u || in[126] != 0u || in[127] != 0u)
            return false;
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_RAT_ANIMATION) != 0u) {
            actor->rat_animation_clip = read_u16(in + 113u);
            actor->rat_animation_loop_mode = in[115];
            actor->rat_animation_morph_bits = read_u32(in + 116u);
            actor->rat_animation_speed_bits = read_u32(in + 120u);
        } else {
            for (size_t i = 113u; i < 124u; ++i)
                if (in[i] != 0u)
                    return false;
        }
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_RAT_TARGET) != 0u) {
            actor->rat_target_actor_id = read_u64(in + 128u);
            if (actor->rat_target_actor_id == 0u)
                return false;
        }
    } else if (actor->profile_name == BLUEWAKE_COOP_BOMB_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_BOMB_REST_TIME) != 0u) {
        actor->bomb_rest_time = (int16_t)read_u16(in + 111u);
        if (actor->bomb_rest_time < 0 || actor->bomb_rest_time > 150 ||
            in[114] != 0u)
            return false;
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_BOMB_EXPLOSION_VISUAL) != 0u) {
            actor->bomb_explosion_visual_kind = in[113];
            if (actor->bomb_rest_time != 0 ||
                (actor->bomb_explosion_visual_kind !=
                     BLUEWAKE_COOP_BOMB_VISUAL_NORMAL &&
                 actor->bomb_explosion_visual_kind !=
                     BLUEWAKE_COOP_BOMB_VISUAL_WATER))
                return false;
        } else if (in[113] != 0u) {
            return false;
        }
    } else if (actor->profile_name == BLUEWAKE_COOP_CRAB_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_CRAB_ACTION) != 0u) {
        actor->crab_movement_mode = in[111];
        actor->crab_water_state = in[112];
        actor->crab_burrow_state = in[113];
        actor->crab_state = in[114];
        actor->crab_vertical_offset_bits = read_u32(in + 149u);
        actor->crab_animation_clip = read_u16(in + 153u);
        actor->crab_animation_speed_q4_4 = (int8_t)in[155];
        for (unsigned i = 0u; i < 4u; ++i)
            actor->crab_timers[i] = (int16_t)read_u16(in + 156u + i * 2u);
        actor->crab_target_yaw = (int16_t)read_u16(in + 164u);
        actor->crab_turn_step = (int16_t)read_u16(in + 166u);
        for (size_t i = 168u; i < 172u; ++i)
            if (in[i] != 0u)
                return false;
    } else if (actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION) != 0u) {
        actor->pig_mode = (int16_t)read_u16(in + 111u);
        actor->pig_behavior = in[125];
        actor->pig_swim_surface_state = in[126];
        actor->pig_carrier_player = in[127];
        if (actor->pig_behavior == 2u) {
            actor->pig_swim_phase = (int16_t)read_u16(in + 113u);
            actor->pig_swim_timer = (int16_t)read_u16(in + 123u);
        } else if (actor->pig_behavior == 3u) {
            actor->pig_combat_flash_phase = (int16_t)read_u16(in + 113u);
            actor->pig_combat_flash_blend_q8_8 = read_u16(in + 123u);
        } else {
            actor->pig_target_yaw = (int16_t)read_u16(in + 113u);
            actor->pig_wander_timer = (int16_t)read_u16(in + 123u);
            if (in[126] != 0u)
                return false;
        }
        if (actor->pig_behavior != 1u && in[127] != 0u)
            return false;
    } else if (actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
               in[127] != 0u) {
        return false;
    } else if (actor->profile_name == BLUEWAKE_COOP_REDEAD_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_REDEAD_MODE) != 0u) {
        actor->redead_mode = in[111];
        if (in[112] != 0u || in[113] != 0u || in[114] != 0u)
            return false;
    } else if (actor->profile_name == BLUEWAKE_COOP_DISAPPEAR_PROFILE) {
        actor->disappear_item_table_idx = read_u32(in + 111u);
        if (actor->disappear_item_table_idx > UINT16_MAX)
            return false;
    } else if (actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE) {
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION) != 0u) {
            actor->darknut_mode = (int16_t)read_u16(in + 111u);
            actor->darknut_action = (int16_t)read_u16(in + 113u);
        }
    } else if (actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ACTION) != 0u &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ANIMATION) == 0u) {
        // Action scalars were decoded above; bytes 115..122 remain the
        // actor's normal parent identity.
    } else if (actor->profile_name == BLUEWAKE_COOP_WIZZROBE_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_WIZZROBE_ANIMATION) != 0u) {
        actor->wizzrobe_animation_clip = read_u16(in + 123u);
        actor->wizzrobe_animation_loop_mode = in[125];
        actor->wizzrobe_animation_speed_q4_4 = (int8_t)in[126];
        actor->wizzrobe_animation_morph_frames = in[127];
        if (in[111] != 0u || in[112] != 0u || in[113] != 0u || in[114] != 0u)
            return false;
    } else if (actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ANIMATION) != 0u) {
        actor->pig_target_position_bits[0] = (uint32_t)in[123] |
            ((uint32_t)in[124] << 8u) | ((uint32_t)in[125] << 16u) |
            ((uint32_t)in[126] << 24u);
        actor->pig_target_position_bits[1] = (uint32_t)in[127] |
            ((uint32_t)in[128] << 8u) | ((uint32_t)in[129] << 16u) |
            ((uint32_t)in[130] << 24u);
        actor->pig_target_position_bits[2] = read_u32(in + 131u);
        if (in[135] != 0u)
            return false;
    } else if (actor->profile_name == BLUEWAKE_COOP_ARMOS_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION) != 0u) {
        actor->armos_action = in[111];
        actor->armos_mode = in[112];
        actor->armos_state = in[113];
        if (in[114] != 0u)
            return false;
    } else if (actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ACTION) != 0u) {
        // The Stalfos values occupy the profile-scoped Armos scalar slots.
    } else if ((actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION) != 0u) {
        actor->darknut_mode = (int16_t)read_u16(in + 111u);
        actor->darknut_action = (int16_t)read_u16(in + 113u);
    } else if (actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION) != 0u) {
        actor->moblin_mode = (int16_t)read_u16(in + 111u);
        actor->moblin_action = (int16_t)read_u16(in + 113u);
    } else {
        actor->bokoblin_mode = (int16_t)read_u16(in + 111u);
        actor->bokoblin_action = (int16_t)read_u16(in + 113u);
    }
    if (actor->profile_name == BLUEWAKE_COOP_ARMOS_PROFILE &&
        (actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ANIMATION) != 0u) {
        actor->armos_animation_clip = read_u16(in + 123u);
        actor->armos_animation_loop_mode = in[125];
        actor->armos_animation_speed_q4_4 = (int8_t)in[126];
        actor->armos_animation_morph_frames = in[127];
    }
    if (actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ANIMATION) != 0u) {
        actor->bokoblin_animation_clip = read_u16(in + 123u);
        actor->bokoblin_animation_loop_mode = in[125];
        actor->bokoblin_animation_speed_q4_4 = (int8_t)in[126];
        actor->bokoblin_animation_morph_frames = in[127];
    }
    if (actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH) != 0u) {
        actor->bokoblin_death_reaction_state = in[149];
        actor->bokoblin_death_yaw = (int16_t)read_u16(in + 150u);
        actor->bokoblin_death_joint_angle =
            (int16_t)read_u16(in + 152u);
        actor->bokoblin_death_knockback_bits = read_u32(in + 154u);
        actor->bokoblin_death_joint_phase = read_u32(in + 158u);
        for (unsigned i = 0u; i < 4u; ++i)
            actor->bokoblin_death_joint_random[i] =
                (int16_t)read_u16(in + 162u + i * 2u);
        if (in[170] != 0u || in[171] != 0u)
            return false;
    } else if (actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
        actor->pig_behavior == 1u && read_u64(in + 149u) != 0u) {
        actor->pig_carrier_sample_id = read_u64(in + 149u);
        for (unsigned axis = 0u; axis < 3u; ++axis)
            actor->pig_carrier_position_bits[axis] =
                read_u32(in + 157u + axis * 4u);
        actor->pig_carrier_shape_yaw = (int16_t)read_u16(in + 169u);
        if (in[171] != 0u)
            return false;
        // The offset itself arrives in the identity-keyed target sidecar.
        // Mark attachment presence here so base actor validation can enforce
        // that a carried-pig sidecar is paired with a carrier sample.
        actor->pig_target_valid = 1u;
    } else if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE) {
        actor->ship_head_angle_3a0 = (int16_t)read_u16(in + 149u);
        actor->ship_head_angle_3a2 = (int16_t)read_u16(in + 151u);
    } else if (actor->profile_name == BLUEWAKE_COOP_RAT_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_RAT_ANIMATION) != 0u) {
        actor->rat_animation_clip = read_u16(in + 149u);
        actor->rat_animation_loop_mode = in[151];
        actor->rat_animation_morph_bits = read_u32(in + 152u);
        actor->rat_animation_speed_bits = read_u32(in + 156u);
        for (size_t i = 160u; i < 172u; ++i)
            if (in[i] != 0u)
                return false;
    } else if (actor->profile_name == BLUEWAKE_COOP_MOVEBOX_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_MOVEBOX_RUNTIME) != 0u) {
        actor->movebox_mode = in[149];
        actor->movebox_afloat_phase = (int16_t)read_u16(in + 150u);
        actor->movebox_path_x = (int32_t)read_u32(in + 152u);
        actor->movebox_path_z = (int32_t)read_u32(in + 156u);
        actor->movebox_walk_rate_bits = read_u32(in + 160u);
        actor->movebox_walk_direction = (int32_t)read_u32(in + 164u);
        actor->movebox_walk_frames = (int16_t)read_u16(in + 168u);
        actor->movebox_land_delay = (int16_t)read_u16(in + 170u);
    } else if (actor->profile_name == BLUEWAKE_COOP_CRAB_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_CRAB_ACTION) != 0u) {
        actor->crab_vertical_offset_bits = read_u32(in + 149u);
        actor->crab_animation_clip = read_u16(in + 153u);
        actor->crab_animation_speed_q4_4 = (int8_t)in[155];
        for (unsigned i = 0u; i < 4u; ++i)
            actor->crab_timers[i] = (int16_t)read_u16(in + 156u + i * 2u);
        actor->crab_target_yaw = (int16_t)read_u16(in + 164u);
        actor->crab_turn_step = (int16_t)read_u16(in + 166u);
        for (size_t i = 168u; i < 172u; ++i)
            if (in[i] != 0u)
                return false;
    } else if (actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE) {
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_SHIELD_ANIMATION) != 0u) {
            actor->darknut_shield_animation_clip = read_u16(in + 149u);
            actor->darknut_shield_animation_loop_mode = in[151];
            actor->darknut_shield_animation_speed_q4_4 = (int8_t)in[152];
            actor->darknut_shield_animation_morph_frames = in[153];
        } else if (in[149] != 0u || in[150] != 0u || in[151] != 0u ||
                   in[152] != 0u || in[153] != 0u) {
            return false;
        }
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ARMOR_ANIMATION) != 0u) {
            actor->darknut_armor_animation_clip = read_u16(in + 154u);
            actor->darknut_armor_animation_loop_mode = in[156];
            actor->darknut_armor_animation_speed_q4_4 = (int8_t)in[157];
            actor->darknut_armor_animation_morph_frames = in[158];
        } else if (in[154] != 0u || in[155] != 0u || in[156] != 0u ||
                   in[157] != 0u || in[158] != 0u) {
            return false;
        }
        for (size_t i = 159u; i < 172u; ++i)
            if (in[i] != 0u)
                return false;
    } else if (actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE &&
               in[168] != 0u) {
        if (in[168] != 0xA5u || in[171] != 0u)
            return false;
        for (size_t i = 149u; i < 168u; ++i)
            if (in[i] != 0u)
                return false;
        actor->stalfos_death_switch_proof = 1u;
        actor->stalfos_death_switch_id = in[169];
        actor->stalfos_death_switch_room = in[170];
    } else {
        for (size_t i = 149u; i < 172u; ++i)
            if (in[i] != 0u)
                return false;
    }
    const bool kamome_action_state =
        actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ACTION) != 0u;
    actor->parent_actor_id = actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE ||
        (actor->profile_name == BLUEWAKE_COOP_SWHEAVY_PROFILE &&
         (actor->state_flags &
          BLUEWAKE_COOP_ACTOR_STATE_SWHEAVY_SPRING) != 0u) ||
        (kamome_action_state && actor->parent_is_root != 0u)
            ? 0u : read_u64(in + 115u);
    if (kamome_action_state) {
        if (actor->parent_actor_id != 0u) {
            if (in[134] != 0u || in[135] != 0u)
                return false;
            actor->kamome_anim_state = in[128];
            actor->kamome_move_state = (int8_t)in[129];
            actor->kamome_joint_target_rotations[0] =
                (int16_t)read_u16(in + 130u);
            actor->kamome_joint_target_rotations[1] =
                (int16_t)read_u16(in + 132u);
        } else {
            if (in[121] != 0u || in[122] != 0u)
                return false;
            actor->kamome_anim_state = in[115];
            actor->kamome_move_state = (int8_t)in[116];
            actor->kamome_joint_target_rotations[0] =
                (int16_t)read_u16(in + 117u);
            actor->kamome_joint_target_rotations[1] =
                (int16_t)read_u16(in + 119u);
        }
    }
    const bool moblin_eyes =
        actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_EYES) != 0u;
    const bool root_placed_visibility_actor =
        actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
        actor->runtime_created == 0u && actor->parent_is_root != 0u &&
        actor->parent_actor_id == 0u;
    if (kamome_action_state && actor->parent_actor_id != 0u) {
        // The child KAMOME extension owns all eight trailing bytes.
    } else if (actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
               in[133] == 1u) {
        actor->pig_swim_animation_clip = read_u16(in + 128u);
        actor->pig_swim_animation_loop_mode = in[130];
        actor->pig_swim_animation_speed_q4_4 = (int8_t)in[131];
        actor->pig_swim_animation_morph_frames = in[132];
        actor->pig_swim_animation_aux_clip = (int16_t)read_u16(in + 134u);
        actor->pig_swim_animation_valid = 1u;
    } else if (root_placed_visibility_actor) {
        if (read_u32(in + 128u) != 0u || in[132] != 0u || in[133] != 0u)
            return false;
        actor->placement_set_id = read_u16(in + 134u);
    } else if (moblin_eyes ||
               (actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
                (actor->state_flags &
                 BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION) != 0u)) {
        const bool moblin_action =
            (actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION) != 0u;
        if (in[134] != 0u || in[135] != 0u)
            return false;
        if (moblin_action)
            actor->moblin_invincible_timer = (int16_t)read_u16(in + 132u);
        if (moblin_eyes) {
            actor->moblin_eye_frame = in[128];
            actor->moblin_eye_active = in[129];
            actor->moblin_eye_max_frame = in[130];
            actor->moblin_eye_timer = in[131];
        } else if (in[128] != 0u || in[129] != 0u ||
                   in[130] != 0u || in[131] != 0u) {
            return false;
        }
    } else if (actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION) != 0u) {
        actor->bokoblin_invincible_timer =
            (int16_t)read_u16(in + 128u);
    } else if (actor->profile_name == BLUEWAKE_COOP_CHUCHU_PROFILE &&
               in[132] != 0u) {
        if (in[132] != 1u || in[133] != 0u || in[134] != 0u ||
            in[135] != 0u)
            return false;
        actor->chuchu_death_animation_frame_bits = read_u32(in + 128u);
        actor->chuchu_death_animation_frame_valid = 1u;
    } else if (actor->profile_name == BLUEWAKE_COOP_PEAHAT_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_PEAHAT_PROP_FRAME) != 0u) {
        if (in[132] != 0u || in[133] != 0u || in[134] != 0u ||
            in[135] != 0u)
            return false;
        actor->peahat_propeller_frame_bits = read_u32(in + 128u);
    } else if (actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ANIMATION) != 0u) {
        if (in[135] != 0u)
            return false;
    } else if (actor->profile_name == BLUEWAKE_COOP_RAT_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_RAT_TARGET) != 0u) {
        actor->rat_target_actor_id = read_u64(in + 128u);
        if (actor->rat_target_actor_id == 0u)
            return false;
    } else if (read_u64(in + 128u) != 0u) {
        return false;
    }
    actor->owner_slot = in[136];
    actor->ownership_epoch = read_u32(in + 137u);
    actor->owner_player = actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE
        ? in[127] : 0u;
    if (bluewake_coop_door_profile_supported(actor->profile_name))
        actor->door_lock_state = in[127];
    actor->carrier_player = in[172];
    if ((in[187] & (uint8_t)~0x3Fu) != 0u)
        return false;
    actor->carry_prop = (uint8_t)((in[187] >> 1u) & 0x01u);
    actor->carry_draw_visible = (uint8_t)((in[187] >> 2u) & 0x01u);
    actor->carry_draw_visible_valid = (uint8_t)((in[187] >> 3u) & 0x01u);
    actor->carry_capability_flags =
        (uint8_t)((in[187] >> 4u) & BLUEWAKE_COOP_CARRY_CAP_MASK);
    if ((in[187] & 0x01u) != 0u) {
        for (unsigned axis = 0u; axis < 3u; ++axis)
            actor->carrier_offset_position_bits[axis] =
                read_u32(in + 173u + axis * 4u);
        actor->carrier_offset_yaw = (int16_t)read_u16(in + 185u);
        actor->carrier_offset_valid = 1u;
    } else {
        for (size_t i = 173u; i < 187u; ++i)
            if (in[i] != 0u)
                return false;
    }
    if (actor->profile_name == BLUEWAKE_COOP_DARKNUT_PROFILE &&
        (actor->state_flags &
         BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ANIMATION) != 0u) {
        actor->darknut_animation_clip = read_u16(in + 123u);
        actor->darknut_animation_loop_mode = in[125];
        actor->darknut_animation_speed_q4_4 = (int8_t)in[126];
        actor->darknut_animation_morph_frames = in[127];
    } else if (actor->profile_name == BLUEWAKE_COOP_MOBLIN_PROFILE &&
        (actor->state_flags &
         (BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ANIMATION |
          BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_PLAYBACK)) != 0u) {
        actor->moblin_animation_clip = read_u16(in + 123u);
        actor->moblin_animation_loop_mode = in[125];
        actor->moblin_animation_speed_q4_4 = (int8_t)in[126];
        actor->moblin_animation_morph_frames = in[127];
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ANIMATION) == 0u) {
            actor->moblin_animation_clip = 0u;
            actor->moblin_animation_morph_frames = 0u;
        }
    } else if (actor->profile_name == BLUEWAKE_COOP_BOKOBLIN_PROFILE &&
               (actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ANIMATION) != 0u) {
        // Bytes 123..127 contain the profile-scoped Bokoblin clip fields.
    } else if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE ||
               actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE ||
               actor->profile_name == BLUEWAKE_COOP_ARMOS_PROFILE ||
               actor->profile_name == BLUEWAKE_COOP_WIZZROBE_PROFILE ||
               actor->profile_name == BLUEWAKE_COOP_STALFOS_PROFILE ||
               actor->profile_name == BLUEWAKE_COOP_SWHEAVY_PROFILE) {
        // The trailing profile-scoped word is Red Lions target-speed state.
    } else if ((actor->state_flags &
                BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION) == 0u) {
        actor->moblin_mode = (int16_t)read_u16(in + 123u);
        actor->moblin_action = (int16_t)read_u16(in + 125u);
    }
    actor->kamome_joint_rotations[0] = 0;
    actor->kamome_joint_rotations[1] = 0;
    if (actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE &&
        (actor->state_flags & BLUEWAKE_COOP_ACTOR_STATE_KAMOME) != 0u) {
        actor->kamome_joint_rotations[0] = (int16_t)read_u16(in + 111u);
        actor->kamome_joint_rotations[1] = (int16_t)read_u16(in + 113u);
        if ((actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION) != 0u) {
            actor->kamome_animation_clip = read_u16(in + 123u);
            actor->kamome_animation_loop_mode = in[125];
            actor->kamome_sound_animation = in[126];
        }
        actor->bokoblin_mode = 0;
        actor->bokoblin_action = 0;
        actor->moblin_mode = 0;
        actor->moblin_action = 0;
        actor->moblin_invincible_timer = 0;
        actor->darknut_mode = 0;
        actor->darknut_action = 0;
    }
    const bool snapshot_valid = allow_invalid_enemy_health
        ? actor_snapshot_update_valid(actor)
        : bluewake_coop_actor_snapshot_valid(actor);
    return snapshot_valid;
}

static void write_transform(uint8_t* out, const BlueWakeCoopTransform* transform) {
    for (unsigned i = 0; i < 3; ++i) {
        out[i * 4] = (uint8_t)(transform->position_bits[i] >> 24);
        out[i * 4 + 1] = (uint8_t)(transform->position_bits[i] >> 16);
        out[i * 4 + 2] = (uint8_t)(transform->position_bits[i] >> 8);
        out[i * 4 + 3] = (uint8_t)transform->position_bits[i];
        const size_t speed_offset = 26u + i * 4u;
        out[speed_offset] = (uint8_t)(transform->speed_bits[i] >> 24);
        out[speed_offset + 1u] = (uint8_t)(transform->speed_bits[i] >> 16);
        out[speed_offset + 2u] = (uint8_t)(transform->speed_bits[i] >> 8);
        out[speed_offset + 3u] = (uint8_t)transform->speed_bits[i];
    }
    out[38] = (uint8_t)(transform->speed_f_bits >> 24);
    out[39] = (uint8_t)(transform->speed_f_bits >> 16);
    out[40] = (uint8_t)(transform->speed_f_bits >> 8);
    out[41] = (uint8_t)transform->speed_f_bits;
    write_u16(out + 12, (uint16_t)transform->yaw);
    write_u16(out + 14, (uint16_t)transform->shape_yaw);
    out[16] = (uint8_t)transform->room;
    out[17] = transform->active ? 1u : 0u;
    memcpy(out + 18, transform->stage_name, BLUEWAKE_COOP_STAGE_NAME_SIZE);
    out[42] = transform->sea_floor_group;
}

static bool read_transform(const uint8_t* in, BlueWakeCoopTransform* transform) {
    for (unsigned i = 0; i < 3; ++i) {
        transform->position_bits[i] = ((uint32_t)in[i * 4] << 24) |
                                      ((uint32_t)in[i * 4 + 1] << 16) |
                                      ((uint32_t)in[i * 4 + 2] << 8) |
                                      in[i * 4 + 3];
        const size_t speed_offset = 26u + i * 4u;
        transform->speed_bits[i] = ((uint32_t)in[speed_offset] << 24) |
                                   ((uint32_t)in[speed_offset + 1u] << 16) |
                                   ((uint32_t)in[speed_offset + 2u] << 8) |
                                   in[speed_offset + 3u];
    }
    transform->speed_f_bits = ((uint32_t)in[38] << 24) |
                              ((uint32_t)in[39] << 16) |
                              ((uint32_t)in[40] << 8) | in[41];
    transform->yaw = (int16_t)read_u16(in + 12);
    transform->shape_yaw = (int16_t)read_u16(in + 14);
    transform->room = (int8_t)in[16];
    transform->active = in[17];
    memcpy(transform->stage_name, in + 18, BLUEWAKE_COOP_STAGE_NAME_SIZE);
    transform->sea_floor_group = in[42];
    return transform_valid(transform);
}

static bool write_header(uint8_t* out, size_t capacity, size_t packet_size,
                         uint8_t type, uint16_t payload_size) {
    if (out == NULL || capacity < packet_size)
        return false;
    memcpy(out, kMagic, sizeof(kMagic));
    out[4] = BLUEWAKE_COOP_PROTOCOL_VERSION;
    out[5] = type;
    write_u16(out + 6, payload_size);
    return true;
}

static bool check_header(const uint8_t* packet, size_t size,
                         size_t packet_size, uint8_t type,
                         uint16_t payload_size) {
    return packet != NULL && size == packet_size &&
           memcmp(packet, kMagic, sizeof(kMagic)) == 0 &&
           packet[4] == BLUEWAKE_COOP_PROTOCOL_VERSION &&
           packet[5] == type && read_u16(packet + 6) == payload_size;
}

static void write_input(uint8_t* out, const BlueWakeCoopInput* input) {
    write_u16(out, input->buttons);
    out[2] = (uint8_t)input->stick_x;
    out[3] = (uint8_t)input->stick_y;
    out[4] = (uint8_t)input->substick_x;
    out[5] = (uint8_t)input->substick_y;
    out[6] = input->trigger_left;
    out[7] = input->trigger_right;
    out[8] = input->analog_a;
    out[9] = input->analog_b;
}

static void read_input(const uint8_t* in, BlueWakeCoopInput* input) {
    input->buttons = read_u16(in);
    input->stick_x = (int8_t)in[2];
    input->stick_y = (int8_t)in[3];
    input->substick_x = (int8_t)in[4];
    input->substick_y = (int8_t)in[5];
    input->trigger_left = in[6];
    input->trigger_right = in[7];
    input->analog_a = in[8];
    input->analog_b = in[9];
}

static bool input_events_valid(const BlueWakeCoopInput* input) {
    if (input->event_count > BLUEWAKE_COOP_INPUT_EVENT_BATCH_CAPACITY)
        return false;
    uint64_t previous = 0u;
    for (uint8_t i = 0u; i < input->event_count; ++i) {
        const BlueWakeCoopInputEvent* event = &input->events[i];
        if (event->sequence == 0u || event->sequence <= previous ||
            (event->buttons_pressed & event->buttons_released) != 0u ||
            ((event->buttons_pressed | event->buttons_released) == 0u))
            return false;
        previous = event->sequence;
    }
    return true;
}

static void write_input_events(uint8_t* out, const BlueWakeCoopInput* input) {
    out[0] = input->event_count;
    out += 1u;
    for (uint8_t i = 0u; i < BLUEWAKE_COOP_INPUT_EVENT_BATCH_CAPACITY; ++i) {
        const BlueWakeCoopInputEvent empty = {0};
        const BlueWakeCoopInputEvent* event = i < input->event_count
            ? &input->events[i] : &empty;
        write_u64(out, event->sequence);
        write_u16(out + 8u, event->buttons_pressed);
        write_u16(out + 10u, event->buttons_released);
        out += BLUEWAKE_COOP_INPUT_EVENT_WIRE_SIZE;
    }
}

static bool read_input_events(const uint8_t* in, BlueWakeCoopInput* input) {
    input->event_count = in[0];
    if (input->event_count > BLUEWAKE_COOP_INPUT_EVENT_BATCH_CAPACITY)
        return false;
    in += 1u;
    memset(input->events, 0, sizeof(input->events));
    for (uint8_t i = 0u; i < BLUEWAKE_COOP_INPUT_EVENT_BATCH_CAPACITY; ++i) {
        BlueWakeCoopInputEvent* event = &input->events[i];
        event->sequence = read_u64(in);
        event->buttons_held = 0u; // The ordinary snapshot carries current holds.
        event->buttons_pressed = read_u16(in + 8u);
        event->buttons_released = read_u16(in + 10u);
        in += BLUEWAKE_COOP_INPUT_EVENT_WIRE_SIZE;
    }
    return input_events_valid(input);
}

static void write_player_input(uint8_t* out,
                               const BlueWakeCoopInput* input) {
    write_input(out, input);
    write_input_events(out + 10u, input);
}

static bool read_player_input(const uint8_t* in, BlueWakeCoopInput* input) {
    read_input(in, input);
    return read_input_events(in + 10u, input);
}

static void write_pose(uint8_t* out, const BlueWakeCoopPose* pose) {
    write_u16(out, pose->joint_count);
    out += 2;
    for (uint16_t joint = 0; joint < pose->joint_count; ++joint) {
        for (unsigned word = 0; word < BLUEWAKE_COOP_MATRIX_WORDS; ++word) {
            const uint32_t bits = pose->matrices[joint][word];
            out[0] = (uint8_t)(bits >> 24);
            out[1] = (uint8_t)(bits >> 16);
            out[2] = (uint8_t)(bits >> 8);
            out[3] = (uint8_t)bits;
            out += 4;
        }
    }
}

static bool read_pose(const uint8_t* in, size_t available,
                      BlueWakeCoopPose* pose, size_t* consumed) {
    if (available < 2)
        return false;
    const uint16_t count = read_u16(in);
    if (count > BLUEWAKE_COOP_MAX_JOINTS ||
        available < 2u + (size_t)count * BLUEWAKE_COOP_MATRIX_BYTES)
        return false;
    pose->joint_count = count;
    in += 2;
    for (uint16_t joint = 0; joint < count; ++joint) {
        for (unsigned word = 0; word < BLUEWAKE_COOP_MATRIX_WORDS; ++word) {
            pose->matrices[joint][word] = ((uint32_t)in[0] << 24) |
                                          ((uint32_t)in[1] << 16) |
                                          ((uint32_t)in[2] << 8) | in[3];
            if ((pose->matrices[joint][word] & 0x7F800000u) == 0x7F800000u)
                return false;
            in += 4;
        }
    }
    *consumed = 2u + (size_t)count * BLUEWAKE_COOP_MATRIX_BYTES;
    return true;
}

static void write_progress(uint8_t* out, const BlueWakeCoopProgress* progress) {
    memcpy(out, progress->or_bytes, BLUEWAKE_COOP_PROGRESS_OR_BYTES);
    size_t offset = BLUEWAKE_COOP_PROGRESS_OR_BYTES;
    memcpy(out + offset, progress->item_ownership_flags,
           BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES);
    offset += BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES;
    memcpy(out + offset, progress->collectible_flags,
           BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES);
    offset += BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES;
    out[offset++] = progress->tact_flags;
    out[offset++] = progress->triforce_flags;
    out[offset++] = progress->symbol_flags;
    memcpy(out + offset, progress->letter_registers,
           BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS);
    offset += BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS;
    memcpy(out + offset, progress->shared_event_registers,
           BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS);
    offset += BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS;
    memcpy(out + offset, progress->item_slots,
           BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS);
    offset += BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS;
    write_u32(out + offset, progress->item_slot_dirty_mask);
    offset += 4u;
    write_u16(out + offset,
              progress->maximum_health);
    offset += 2u;
    memcpy(out + offset, progress->capacities,
           BLUEWAKE_COOP_PROGRESS_CAPACITY_BYTES);
    offset += BLUEWAKE_COOP_PROGRESS_CAPACITY_BYTES;
    memcpy(out + offset, progress->stage_keys,
           BLUEWAKE_COOP_PROGRESS_STAGES);
    offset += BLUEWAKE_COOP_PROGRESS_STAGES;
    write_u16(out + offset, progress->stage_key_dirty_mask);
    offset += 2u;
    for (uint32_t slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        write_u64(out + offset, progress->inventory_key_sequence[slot]);
        offset += 8u;
    }
    write_u16(out + offset, progress->rupees);
    offset += 2u;
    out[offset++] = progress->rupees_dirty;
    memcpy(out + offset, progress->bag_items,
           BLUEWAKE_COOP_PROGRESS_BAG_ITEMS);
    offset += BLUEWAKE_COOP_PROGRESS_BAG_ITEMS;
    memcpy(out + offset, progress->bag_counts,
           BLUEWAKE_COOP_PROGRESS_BAG_ITEMS);
    offset += BLUEWAKE_COOP_PROGRESS_BAG_ITEMS;
    write_u32(out + offset, progress->bag_dirty_mask);
    offset += 4u;
    memcpy(out + offset, progress->bag_ever_owned,
           BLUEWAKE_COOP_PROGRESS_BAG_EVER_BYTES);
    offset += BLUEWAKE_COOP_PROGRESS_BAG_EVER_BYTES;
    memcpy(out + offset, progress->resources,
           BLUEWAKE_COOP_PROGRESS_RESOURCES);
    offset += BLUEWAKE_COOP_PROGRESS_RESOURCES;
    out[offset++] = progress->resource_dirty_mask;
    memcpy(out + offset, progress->switch_stage_name,
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    offset += BLUEWAKE_COOP_STAGE_NAME_SIZE;
    out[offset++] = progress->switch_save_slot;
    out[offset++] = progress->switch_sample_ready;
    for (uint32_t i = 0; i < 2u; ++i) {
        write_u32(out + offset, progress->dan_switches[i]);
        offset += 4u;
    }
    for (uint32_t room = 0; room < 64u; ++room) {
        for (uint32_t word = 0; word < 3u; ++word) {
            write_u16(out + offset, progress->zone_switches[room][word]);
            offset += 2u;
        }
    }
    out[offset] = progress->ready;
}

static bool read_progress(const uint8_t* in, BlueWakeCoopProgress* progress) {
    memcpy(progress->or_bytes, in, BLUEWAKE_COOP_PROGRESS_OR_BYTES);
    size_t offset = BLUEWAKE_COOP_PROGRESS_OR_BYTES;
    memcpy(progress->item_ownership_flags, in + offset,
           BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES);
    offset += BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES;
    memcpy(progress->collectible_flags, in + offset,
           BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES);
    offset += BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES;
    progress->tact_flags = in[offset++];
    progress->triforce_flags = in[offset++];
    progress->symbol_flags = in[offset++];
    memcpy(progress->letter_registers, in + offset,
           BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS);
    offset += BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS;
    memcpy(progress->shared_event_registers, in + offset,
           BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS);
    offset += BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS;
    memcpy(progress->item_slots, in + offset,
           BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS);
    offset += BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS;
    progress->item_slot_dirty_mask = read_u32(in + offset);
    offset += 4u;
    progress->maximum_health = read_u16(in + offset);
    offset += 2u;
    memcpy(progress->capacities, in + offset,
           BLUEWAKE_COOP_PROGRESS_CAPACITY_BYTES);
    offset += BLUEWAKE_COOP_PROGRESS_CAPACITY_BYTES;
    memcpy(progress->stage_keys, in + offset,
           BLUEWAKE_COOP_PROGRESS_STAGES);
    offset += BLUEWAKE_COOP_PROGRESS_STAGES;
    progress->stage_key_dirty_mask = read_u16(in + offset);
    offset += 2u;
    for (uint32_t slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        progress->inventory_key_sequence[slot] = read_u64(in + offset);
        offset += 8u;
    }
    progress->rupees = read_u16(in + offset);
    offset += 2u;
    progress->rupees_dirty = in[offset++];
    memcpy(progress->bag_items, in + offset,
           BLUEWAKE_COOP_PROGRESS_BAG_ITEMS);
    offset += BLUEWAKE_COOP_PROGRESS_BAG_ITEMS;
    memcpy(progress->bag_counts, in + offset,
           BLUEWAKE_COOP_PROGRESS_BAG_ITEMS);
    offset += BLUEWAKE_COOP_PROGRESS_BAG_ITEMS;
    progress->bag_dirty_mask = read_u32(in + offset);
    offset += 4u;
    memcpy(progress->bag_ever_owned, in + offset,
           BLUEWAKE_COOP_PROGRESS_BAG_EVER_BYTES);
    offset += BLUEWAKE_COOP_PROGRESS_BAG_EVER_BYTES;
    memcpy(progress->resources, in + offset,
           BLUEWAKE_COOP_PROGRESS_RESOURCES);
    offset += BLUEWAKE_COOP_PROGRESS_RESOURCES;
    progress->resource_dirty_mask = in[offset++];
    memcpy(progress->switch_stage_name, in + offset,
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    offset += BLUEWAKE_COOP_STAGE_NAME_SIZE;
    progress->switch_save_slot = in[offset++];
    progress->switch_sample_ready = in[offset++];
    for (uint32_t i = 0; i < 2u; ++i) {
        progress->dan_switches[i] = read_u32(in + offset);
        offset += 4u;
    }
    for (uint32_t room = 0; room < 64u; ++room) {
        for (uint32_t word = 0; word < 3u; ++word) {
            progress->zone_switches[room][word] = read_u16(in + offset);
            offset += 2u;
        }
    }
    progress->ready = in[offset];
    return progress->ready <= 1u &&
           progress->switch_sample_ready <= 1u &&
           (progress->switch_sample_ready == 0u ||
            (progress->switch_save_slot < BLUEWAKE_COOP_PROGRESS_STAGES &&
             bluewake_coop_stage_name_valid(progress->switch_stage_name))) &&
           (progress->item_slot_dirty_mask & ~0x001FFFFFu) == 0u &&
           (progress->collectible_flags[4] &
            (uint8_t)~BLUEWAKE_COOP_COLLECT_FLAG4_MONOTONIC_MASK) == 0u &&
           progress->rupees_dirty <= 1u &&
           (progress->bag_dirty_mask & ~0x00FFFFFFu) == 0u &&
           (progress->resource_dirty_mask & ~0x07u) == 0u;
}

size_t bluewake_coop_encode_hello(uint8_t* out, size_t capacity,
                                  const BlueWakeCoopHello* hello) {
    if (hello == NULL ||
        (hello->slot >= BLUEWAKE_COOP_PLAYERS &&
         hello->slot != BLUEWAKE_COOP_SIMULATOR_SLOT) ||
        (hello->slot == BLUEWAKE_COOP_SIMULATOR_SLOT
             ? hello->simulator_shard >= BLUEWAKE_COOP_SIMULATOR_SHARDS
             : hello->simulator_shard != 0u) ||
        !write_header(out, capacity, BLUEWAKE_COOP_HELLO_PACKET_SIZE,
                      kTypeHello, kHelloPayloadSize))
        return 0;
    out[kHeaderSize] = hello->slot;
    out[kHeaderSize + 1] = hello->simulator_shard;
    memcpy(out + kHeaderSize + 2, hello->session_token, 16);
    memcpy(out + kHeaderSize + 18, hello->game_build_id, 32);
    memcpy(out + kHeaderSize + 50, hello->starting_save_id, 32);
    memcpy(out + kHeaderSize + 82, hello->player_identity, 16);
    return BLUEWAKE_COOP_HELLO_PACKET_SIZE;
}

bool bluewake_coop_decode_hello(const uint8_t* packet, size_t size,
                                BlueWakeCoopHello* hello_out) {
    if (hello_out == NULL ||
        !check_header(packet, size, BLUEWAKE_COOP_HELLO_PACKET_SIZE,
                      kTypeHello, kHelloPayloadSize) ||
        (packet[kHeaderSize] >= BLUEWAKE_COOP_PLAYERS &&
         packet[kHeaderSize] != BLUEWAKE_COOP_SIMULATOR_SLOT) ||
        (packet[kHeaderSize] == BLUEWAKE_COOP_SIMULATOR_SLOT
             ? packet[kHeaderSize + 1] >= BLUEWAKE_COOP_SIMULATOR_SHARDS
             : packet[kHeaderSize + 1] != 0u))
        return false;
    hello_out->slot = packet[kHeaderSize];
    hello_out->simulator_shard = packet[kHeaderSize + 1];
    memcpy(hello_out->session_token, packet + kHeaderSize + 2, 16);
    memcpy(hello_out->game_build_id, packet + kHeaderSize + 18, 32);
    memcpy(hello_out->starting_save_id, packet + kHeaderSize + 50, 32);
    memcpy(hello_out->player_identity, packet + kHeaderSize + 82, 16);
    return true;
}

size_t bluewake_coop_encode_ready(uint8_t* out, size_t capacity,
                                  const BlueWakeCoopReady* ready) {
    if (ready == NULL ||
        (ready->slot >= BLUEWAKE_COOP_PLAYERS &&
         ready->slot != BLUEWAKE_COOP_SIMULATOR_SLOT) ||
        ready->player_count != BLUEWAKE_COOP_PLAYERS ||
        ready->connection_generation == 0u ||
        memcmp(ready->campaign_id, "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 16u) == 0 ||
        !write_header(out, capacity, BLUEWAKE_COOP_READY_PACKET_SIZE,
                      kTypeReady, 26))
        return 0;
    out[kHeaderSize] = ready->slot;
    out[kHeaderSize + 1] = ready->player_count;
    write_u64(out + kHeaderSize + 2, ready->connection_generation);
    memcpy(out + kHeaderSize + 10, ready->campaign_id, 16u);
    return BLUEWAKE_COOP_READY_PACKET_SIZE;
}

bool bluewake_coop_decode_ready(const uint8_t* packet, size_t size,
                                BlueWakeCoopReady* ready_out) {
    if (ready_out == NULL ||
        !check_header(packet, size, BLUEWAKE_COOP_READY_PACKET_SIZE,
                      kTypeReady, 26) ||
        (packet[kHeaderSize] >= BLUEWAKE_COOP_PLAYERS &&
         packet[kHeaderSize] != BLUEWAKE_COOP_SIMULATOR_SLOT) ||
        packet[kHeaderSize + 1] != BLUEWAKE_COOP_PLAYERS ||
        read_u64(packet + kHeaderSize + 2) == 0u ||
        memcmp(packet + kHeaderSize + 10,
               "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0", 16u) == 0)
        return false;
    ready_out->slot = packet[kHeaderSize];
    ready_out->player_count = packet[kHeaderSize + 1];
    ready_out->connection_generation = read_u64(packet + kHeaderSize + 2);
    memcpy(ready_out->campaign_id, packet + kHeaderSize + 10, 16u);
    return true;
}

size_t bluewake_coop_encode_simulator_poll(
    uint8_t* out, size_t capacity,
    const BlueWakeCoopSimulatorPoll* poll) {
    uint16_t target_count = 0u;
    if (poll == NULL ||
        poll->actor_count > BLUEWAKE_COOP_SIMULATOR_POLL_MAX_ACTORS ||
        poll->boat_owner_player > BLUEWAKE_COOP_PLAYERS ||
        (poll->followed_player_slot >= BLUEWAKE_COOP_PLAYERS &&
         poll->followed_player_slot != BLUEWAKE_COOP_SIMULATOR_SLOT) ||
        poll->kamome_target_count > poll->actor_count)
        return 0u;
    for (uint16_t i = 0u; i < poll->actor_count; ++i)
        target_count += (poll->actors[i].kamome_target_valid != 0u ||
                         poll->actors[i].kamome_forward_target_valid != 0u ||
                         poll->actors[i].pig_target_valid != 0u ||
                         poll->actors[i].pig_feed_bait_actor_id != 0u) ? 1u : 0u;
    if (target_count != poll->kamome_target_count)
        return 0u;
    if (!actor_ids_unique(poll->actors, poll->actor_count))
        return 0u;
    const size_t size = BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE +
        (size_t)poll->actor_count * BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE;
    if (!write_header(out, capacity, size, kTypeSimulatorPoll,
                      (uint16_t)(size - kHeaderSize)))
        return 0u;
    write_u64(out + kHeaderSize, poll->sequence);
    write_u16(out + kHeaderSize + 8u, poll->actor_count);
    size_t offset = kHeaderSize + 10u;
    for (uint16_t i = 0; i < poll->actor_count; ++i) {
        if (!actor_snapshot_update_valid(&poll->actors[i]))
            return 0u;
        write_actor_snapshot(out + offset, &poll->actors[i]);
        offset += BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE;
    }
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        write_u64(out + offset, poll->input_event_acknowledged[slot]);
        offset += 8u;
    }
    out[offset] = poll->boat_owner_player;
    write_u16(out + offset + 1u, poll->kamome_target_count);
    out[offset + 3u] = poll->followed_player_slot;
    offset += 4u;
    for (unsigned slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        write_u64(out + offset, poll->pig_hit_acknowledged[slot]);
        offset += 8u;
    }
    for (unsigned slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        if (poll->pig_hit_acknowledged[slot] != 0u &&
            poll->pig_hit_ack_generation[slot] == 0u)
            return 0u;
        write_u64(out + offset, poll->pig_hit_ack_generation[slot]);
        offset += 8u;
    }
    return size;
}

bool bluewake_coop_decode_simulator_poll(
    const uint8_t* packet, size_t size,
    BlueWakeCoopSimulatorPoll* poll_out) {
    if (poll_out == NULL || packet == NULL ||
        size < BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE ||
        memcmp(packet, kMagic, sizeof(kMagic)) != 0 ||
        packet[4] != BLUEWAKE_COOP_PROTOCOL_VERSION ||
        packet[5] != kTypeSimulatorPoll ||
        (size_t)read_u16(packet + 6u) + kHeaderSize != size)
        return false;
    poll_out->sequence = read_u64(packet + kHeaderSize);
    poll_out->actor_count = read_u16(packet + kHeaderSize + 8u);
    if (poll_out->actor_count > BLUEWAKE_COOP_SIMULATOR_POLL_MAX_ACTORS ||
        size - BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE !=
            (size_t)poll_out->actor_count *
                BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE)
        return false;
    size_t offset = kHeaderSize + 10u;
    for (uint16_t i = 0; i < poll_out->actor_count; ++i) {
        if (!read_actor_snapshot(packet + offset, &poll_out->actors[i], true))
            return false;
        offset += BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE;
    }
    if (!actor_ids_unique(poll_out->actors, poll_out->actor_count))
        return false;
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        poll_out->input_event_acknowledged[slot] = read_u64(packet + offset);
        offset += 8u;
    }
    poll_out->boat_owner_player = packet[offset++];
    poll_out->kamome_target_count = read_u16(packet + offset);
    offset += 2u;
    poll_out->followed_player_slot = packet[offset++];
    for (unsigned slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        poll_out->pig_hit_acknowledged[slot] = read_u64(packet + offset);
        offset += 8u;
    }
    for (unsigned slot = 0u; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        poll_out->pig_hit_ack_generation[slot] = read_u64(packet + offset);
        if (poll_out->pig_hit_acknowledged[slot] != 0u &&
            poll_out->pig_hit_ack_generation[slot] == 0u)
            return false;
        offset += 8u;
    }
    return poll_out->boat_owner_player <= BLUEWAKE_COOP_PLAYERS &&
        (poll_out->followed_player_slot < BLUEWAKE_COOP_PLAYERS ||
         poll_out->followed_player_slot == BLUEWAKE_COOP_SIMULATOR_SLOT) &&
        poll_out->kamome_target_count <= poll_out->actor_count &&
        offset == size;
}

size_t bluewake_coop_encode_player_actor_poll(
    uint8_t* out, size_t capacity, const BlueWakeCoopPlayerActorPoll* poll) {
    if (poll == NULL ||
        poll->actor_count > BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_ACTORS)
        return 0u;
    const size_t size = BLUEWAKE_COOP_PLAYER_ACTOR_POLL_BASE_PACKET_SIZE +
        (size_t)poll->actor_count * BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE;
    if (!write_header(out, capacity, size, kTypePlayerActorPoll,
                      (uint16_t)(size - kHeaderSize)))
        return 0u;
    write_u64(out + kHeaderSize, poll->sequence);
    write_u16(out + kHeaderSize + 8u, poll->actor_count);
    size_t offset = kHeaderSize + 10u;
    if (!actor_ids_unique(poll->actors, poll->actor_count))
        return 0u;
    for (uint16_t i = 0u; i < poll->actor_count; ++i) {
        if (!actor_snapshot_update_valid(&poll->actors[i]))
            return 0u;
        write_actor_snapshot(out + offset, &poll->actors[i]);
        offset += BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE;
    }
    return size;
}

bool bluewake_coop_decode_player_actor_poll(
    const uint8_t* packet, size_t size,
    BlueWakeCoopPlayerActorPoll* poll_out) {
    if (poll_out == NULL || packet == NULL ||
        size < BLUEWAKE_COOP_PLAYER_ACTOR_POLL_BASE_PACKET_SIZE ||
        memcmp(packet, kMagic, sizeof(kMagic)) != 0 ||
        packet[4] != BLUEWAKE_COOP_PROTOCOL_VERSION ||
        packet[5] != kTypePlayerActorPoll ||
        (size_t)read_u16(packet + 6u) + kHeaderSize != size)
        return false;
    poll_out->sequence = read_u64(packet + kHeaderSize);
    poll_out->actor_count = read_u16(packet + kHeaderSize + 8u);
    if (poll_out->actor_count > BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_ACTORS ||
        size - BLUEWAKE_COOP_PLAYER_ACTOR_POLL_BASE_PACKET_SIZE !=
            (size_t)poll_out->actor_count *
                BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE)
        return false;
    size_t offset = kHeaderSize + 10u;
    for (uint16_t i = 0u; i < poll_out->actor_count; ++i) {
        if (!read_actor_snapshot(packet + offset, &poll_out->actors[i], true))
            return false;
        offset += BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE;
    }
    if (!actor_ids_unique(poll_out->actors, poll_out->actor_count))
        return false;
    return offset == size;
}

size_t bluewake_coop_encode_kamome_target_sidecar(
    uint8_t* out, size_t capacity, uint64_t sequence,
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count) {
    if (actors == NULL || actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
        return 0u;
    uint16_t target_count = 0u;
    for (uint16_t i = 0u; i < actor_count; ++i) {
        if (!bluewake_coop_actor_snapshot_valid(&actors[i]))
            return 0u;
        const BlueWakeCoopActorSnapshot* actor = &actors[i];
        if (actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
            (actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION) != 0u &&
            actor->pig_behavior ==
                BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL) {
            const bool pre_consumption = actor->pig_mode <= 0x2B;
            if ((pre_consumption && actor->pig_feed_bait_actor_id == 0u) ||
                (!pre_consumption && actor->pig_feed_bait_actor_id != 0u))
                return 0u;
            if (pre_consumption) {
                uint16_t bait_index = 0u;
                while (bait_index < actor_count &&
                       actors[bait_index].actor_id !=
                           actor->pig_feed_bait_actor_id)
                    ++bait_index;
                if (bait_index == actor_count ||
                    actors[bait_index].active == 0u ||
                    actors[bait_index].profile_name !=
                        BLUEWAKE_COOP_ESA_PROFILE ||
                    actors[bait_index].room != actor->room ||
                    memcmp(actors[bait_index].stage_name, actor->stage_name,
                           BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
                    return 0u;
            }
        }
        target_count += (actors[i].kamome_target_valid != 0u ||
                         actors[i].kamome_forward_target_valid != 0u ||
                         actors[i].pig_target_valid != 0u ||
                         actors[i].pig_feed_bait_actor_id != 0u) ? 1u : 0u;
    }
    const size_t size = BLUEWAKE_COOP_KAMOME_TARGET_PACKET_BASE_SIZE +
        (size_t)target_count * BLUEWAKE_COOP_KAMOME_TARGET_WIRE_SIZE;
    if (!write_header(out, capacity, size, kTypeKamomeTargetSidecar,
                      (uint16_t)(size - kHeaderSize)))
        return 0u;
    write_u64(out + kHeaderSize, sequence);
    write_u16(out + kHeaderSize + 8u, target_count);
    size_t offset = BLUEWAKE_COOP_KAMOME_TARGET_PACKET_BASE_SIZE;
    for (uint16_t i = 0u; i < actor_count; ++i) {
        const BlueWakeCoopActorSnapshot* actor = &actors[i];
        if (actor->kamome_target_valid == 0u &&
            actor->kamome_forward_target_valid == 0u &&
            actor->pig_target_valid == 0u &&
            actor->pig_feed_bait_actor_id == 0u)
            continue;
        write_u64(out + offset, actor->actor_id);
        const uint32_t* target_bits = actor->pig_target_valid != 0u
            ? actor->pig_target_position_bits
            : actor->kamome_target_position_bits;
        for (unsigned axis = 0u; axis < 3u; ++axis)
            write_u32(out + offset + 8u + axis * 4u,
                      target_bits[axis]);
        write_u32(out + offset + 20u,
            actor->kamome_forward_target_valid != 0u
                ? actor->kamome_forward_target_bits : 0u);
        write_u64(out + offset + 24u, actor->pig_feed_bait_actor_id);
        const uint32_t flags =
            (actor->kamome_target_valid != 0u ? 1u : 0u) |
            (actor->pig_target_valid != 0u ? 2u : 0u) |
            (actor->kamome_forward_target_valid != 0u ? 4u : 0u) |
            (actor->pig_feed_bait_actor_id != 0u ? 8u : 0u);
        write_u32(out + offset + 32u, flags);
        offset += BLUEWAKE_COOP_KAMOME_TARGET_WIRE_SIZE;
    }
    return size;
}

bool bluewake_coop_decode_kamome_target_sidecar(
    const uint8_t* packet, size_t size, uint64_t expected_sequence,
    uint16_t expected_target_count, BlueWakeCoopActorSnapshot* actors,
    uint16_t actor_count) {
    if (packet == NULL || actors == NULL ||
        actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES ||
        expected_target_count > BLUEWAKE_COOP_KAMOME_TARGET_MAX_ENTITIES ||
        size != BLUEWAKE_COOP_KAMOME_TARGET_PACKET_BASE_SIZE +
            (size_t)expected_target_count *
                BLUEWAKE_COOP_KAMOME_TARGET_WIRE_SIZE ||
        memcmp(packet, kMagic, sizeof(kMagic)) != 0 ||
        packet[4] != BLUEWAKE_COOP_PROTOCOL_VERSION ||
        packet[5] != kTypeKamomeTargetSidecar ||
        (size_t)read_u16(packet + 6u) + kHeaderSize != size ||
        read_u64(packet + kHeaderSize) != expected_sequence ||
        read_u16(packet + kHeaderSize + 8u) != expected_target_count)
        return false;
    for (uint16_t i = 0u; i < actor_count; ++i) {
        actors[i].kamome_target_valid = 0u;
        actors[i].kamome_forward_target_valid = 0u;
        actors[i].kamome_forward_target_bits = 0u;
        memset(actors[i].kamome_target_position_bits, 0,
               sizeof(actors[i].kamome_target_position_bits));
        actors[i].pig_target_valid = 0u;
        actors[i].pig_feed_bait_actor_id = 0u;
        if (actors[i].profile_name != BLUEWAKE_COOP_STALFOS_PROFILE ||
            (actors[i].state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ANIMATION) == 0u)
            memset(actors[i].pig_target_position_bits, 0,
                   sizeof(actors[i].pig_target_position_bits));
    }
    size_t offset = BLUEWAKE_COOP_KAMOME_TARGET_PACKET_BASE_SIZE;
    for (uint16_t target_index = 0u;
         target_index < expected_target_count; ++target_index) {
        const uint64_t actor_id = read_u64(packet + offset);
        if (actor_id == 0u)
            return false;
        uint16_t actor_index = 0u;
        while (actor_index < actor_count &&
               actors[actor_index].actor_id != actor_id)
            ++actor_index;
        if (actor_index == actor_count || actors[actor_index].active == 0u ||
            (actors[actor_index].profile_name !=
                 BLUEWAKE_COOP_KAMOME_PROFILE &&
             actors[actor_index].profile_name !=
                 BLUEWAKE_COOP_PIG_PROFILE) ||
            actors[actor_index].kamome_target_valid != 0u ||
            actors[actor_index].kamome_forward_target_valid != 0u ||
            actors[actor_index].pig_target_valid != 0u ||
            actors[actor_index].pig_feed_bait_actor_id != 0u)
            return false;
        BlueWakeCoopActorSnapshot* actor = &actors[actor_index];
        const uint32_t forward_target_bits = read_u32(packet + offset + 20u);
        const uint64_t bait_actor_id = read_u64(packet + offset + 24u);
        const uint32_t flags = read_u32(packet + offset + 32u);
        if ((flags & ~0x0Fu) != 0u || flags == 0u ||
            ((flags & 1u) != 0u && actor->profile_name !=
                 BLUEWAKE_COOP_KAMOME_PROFILE) ||
            ((flags & 2u) != 0u &&
             (actor->profile_name != BLUEWAKE_COOP_PIG_PROFILE ||
              (actor->state_flags &
               BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION) == 0u)) ||
            ((flags & 4u) != 0u && actor->profile_name !=
                 BLUEWAKE_COOP_KAMOME_PROFILE) ||
            (((flags & 8u) != 0u) != (bait_actor_id != 0u)))
            return false;
        if ((flags & 1u) != 0u) {
            uint32_t target_bits[3];
            bool target_finite = true;
            for (unsigned axis = 0u; axis < 3u; ++axis)
                target_bits[axis] =
                    read_u32(packet + offset + 8u + axis * 4u);
            for (unsigned axis = 0u; axis < 3u; ++axis)
                target_finite &=
                    (target_bits[axis] & 0x7F800000u) != 0x7F800000u;
            // A bird's steering destination is optional presentation/motion
            // data. A transient invalid float must not discard its base
            // actor snapshot or the independent forward-speed sidecar.
            if (target_finite) {
                actor->kamome_target_valid = 1u;
                memcpy(actor->kamome_target_position_bits, target_bits,
                       sizeof(target_bits));
            }
        }
        if ((flags & 2u) != 0u) {
            actor->pig_target_valid = 1u;
            for (unsigned axis = 0u; axis < 3u; ++axis)
                actor->pig_target_position_bits[axis] =
                    read_u32(packet + offset + 8u + axis * 4u);
        }
        if ((flags & 4u) != 0u) {
            if ((forward_target_bits & 0x7F800000u) != 0x7F800000u) {
                actor->kamome_forward_target_valid = 1u;
                actor->kamome_forward_target_bits = forward_target_bits;
            }
        } else if (forward_target_bits != 0u) {
            return false;
        }
        if (bait_actor_id != 0u) {
            if (actor->profile_name != BLUEWAKE_COOP_PIG_PROFILE ||
                bait_actor_id == actor->actor_id)
                return false;
            uint16_t bait_index = 0u;
            while (bait_index < actor_count &&
                   actors[bait_index].actor_id != bait_actor_id)
                ++bait_index;
            if (bait_index == actor_count ||
                actors[bait_index].active == 0u ||
                actors[bait_index].profile_name != BLUEWAKE_COOP_ESA_PROFILE ||
                actors[bait_index].room != actor->room ||
                memcmp(actors[bait_index].stage_name, actor->stage_name,
                       BLUEWAKE_COOP_STAGE_NAME_SIZE) != 0)
                return false;
            actor->pig_feed_bait_actor_id = bait_actor_id;
        }
        if (actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
            actor->pig_behavior == BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL &&
            ((actor->pig_mode <= 0x2B) !=
             (actor->pig_feed_bait_actor_id != 0u)))
            return false;
        if (!bluewake_coop_actor_snapshot_valid(actor))
            return false;
        offset += BLUEWAKE_COOP_KAMOME_TARGET_WIRE_SIZE;
    }
    if (offset != size)
        return false;
    for (uint16_t i = 0u; i < actor_count; ++i) {
        const BlueWakeCoopActorSnapshot* actor = &actors[i];
        if (actor->profile_name == BLUEWAKE_COOP_PIG_PROFILE &&
            (actor->state_flags &
             BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION) != 0u &&
            actor->pig_behavior == BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL &&
            ((actor->pig_mode <= 0x2B) !=
             (actor->pig_feed_bait_actor_id != 0u)))
            return false;
    }
    return true;
}

size_t bluewake_coop_encode_reject(uint8_t* out, size_t capacity,
                                   BlueWakeCoopRejectReason reason) {
    if (reason < BLUEWAKE_COOP_REJECT_INVALID_HANDSHAKE ||
        reason > BLUEWAKE_COOP_REJECT_PLAYER_IDENTITY_MISMATCH ||
        !write_header(out, capacity, BLUEWAKE_COOP_REJECT_PACKET_SIZE,
                      kTypeReject, 1))
        return 0;
    out[kHeaderSize] = (uint8_t)reason;
    return BLUEWAKE_COOP_REJECT_PACKET_SIZE;
}

bool bluewake_coop_decode_reject(const uint8_t* packet, size_t size,
                                 BlueWakeCoopRejectReason* reason_out) {
    if (reason_out == NULL ||
        !check_header(packet, size, BLUEWAKE_COOP_REJECT_PACKET_SIZE,
                      kTypeReject, 1) ||
        packet[kHeaderSize] < BLUEWAKE_COOP_REJECT_INVALID_HANDSHAKE ||
        packet[kHeaderSize] >
            BLUEWAKE_COOP_REJECT_PLAYER_IDENTITY_MISMATCH)
        return false;
    *reason_out = (BlueWakeCoopRejectReason)packet[kHeaderSize];
    return true;
}

const char* bluewake_coop_reject_reason_string(BlueWakeCoopRejectReason reason) {
    switch (reason) {
    case BLUEWAKE_COOP_REJECT_INVALID_HANDSHAKE:
        return "server rejected an invalid handshake";
    case BLUEWAKE_COOP_REJECT_SESSION_TOKEN:
        return "session token does not match the server";
    case BLUEWAKE_COOP_REJECT_DUPLICATE_SLOT:
        return "that player number is already connected";
    case BLUEWAKE_COOP_REJECT_BUILD_MISMATCH:
        return "Client build/settings do not match the session (BlueWake.exe, module, prepared game files, disc, mods, options, or co-op mode). Use the same co-op test ZIP on the server and every player PC";
    case BLUEWAKE_COOP_REJECT_SAVE_MISMATCH:
        return "starting memory-card file does not match the session";
    case BLUEWAKE_COOP_REJECT_PLAYER_IDENTITY_MISMATCH:
        return "player slot has pending rewards from a different PC identity";
    default:
        return "server rejected the join";
    }
}

size_t bluewake_coop_encode_stop(uint8_t* out, size_t capacity,
                                 BlueWakeCoopStopReason reason) {
    if (reason < BLUEWAKE_COOP_STOP_SERVER_ERROR ||
        reason > BLUEWAKE_COOP_STOP_INVALID_FRAME ||
        !write_header(out, capacity, BLUEWAKE_COOP_STOP_PACKET_SIZE,
                      kTypeStop, 1))
        return 0;
    out[kHeaderSize] = (uint8_t)reason;
    return BLUEWAKE_COOP_STOP_PACKET_SIZE;
}

bool bluewake_coop_decode_stop(const uint8_t* packet, size_t size,
                               BlueWakeCoopStopReason* reason_out) {
    if (reason_out == NULL ||
        !check_header(packet, size, BLUEWAKE_COOP_STOP_PACKET_SIZE,
                      kTypeStop, 1) ||
        packet[kHeaderSize] < BLUEWAKE_COOP_STOP_SERVER_ERROR ||
        packet[kHeaderSize] > BLUEWAKE_COOP_STOP_INVALID_FRAME)
        return false;
    *reason_out = (BlueWakeCoopStopReason)packet[kHeaderSize];
    return true;
}

size_t bluewake_coop_encode_world_event(
    uint8_t* out, size_t capacity, const BlueWakeCoopWorldEvent* event) {
    if (event == NULL || event->event_id == 0u || event->entity_id == 0u ||
        event->origin_slot >= BLUEWAKE_COOP_PLAYERS || event->kind == 0u ||
        !bluewake_coop_stage_name_valid(event->stage_name) ||
        capacity < BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE || out == NULL)
        return 0u;
      if (event->kind == BLUEWAKE_COOP_WORLD_PIG_HIT &&
          (event->source_parameters != (uint32_t)event->origin_slot + 1u ||
           event->value != 0u || event->award_before_sequence != 0u ||
           event->award_after_sequence != 0u ||
           event->award_before_rupees != 0u ||
           event->award_after_rupees != 0u ||
           event->award_stage_slot != 0u ||
           event->award_before_stage_keys != 0u ||
           event->award_after_stage_keys != 0u ||
           memcmp(event->award_before_resources, "\0\0\0", 3u) != 0 ||
           memcmp(event->award_after_resources, "\0\0\0", 3u) != 0))
          return 0u;
    if (event->kind == BLUEWAKE_COOP_WORLD_PIG_HIT_RESULT &&
        (!pig_hit_result_value_valid(event->value) ||
         event->source_parameters == 0u ||
         event->source_parameters > BLUEWAKE_COOP_PLAYERS ||
         !world_event_awards_zero(event)))
        return 0u;
    if (event->kind == BLUEWAKE_COOP_WORLD_BEEDLE_POINT_AWARD &&
        (event->value == 0u || event->value > UINT8_MAX ||
         event->source_parameters != 0u ||
         memcmp(event->stage_name, "Beedle", 6u) != 0 ||
         event->room != 0 || !world_event_awards_zero(event)))
        return 0u;
    if (event->kind == BLUEWAKE_COOP_WORLD_BEEDLE_TRADE &&
        !beedle_trade_event_valid(event))
        return 0u;
    if (event->kind == BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE &&
        !beedle_trade_reserve_event_valid(event))
        return 0u;
    if (event->kind == BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_FINISH &&
        !beedle_trade_finish_event_valid(event))
        return 0u;
    if (event->kind == BLUEWAKE_COOP_WORLD_BOMB_RESERVE &&
        (event->value != 0u || event->source_parameters != 0u ||
         event->award_before_sequence == 0u ||
         event->award_after_sequence != 0u ||
         event->award_before_resources[1] == 0u ||
         event->award_before_rupees != 0u || event->award_after_rupees != 0u ||
         event->award_after_resources[0] != 0u ||
         event->award_after_resources[1] != 0u ||
         event->award_after_resources[2] != 0u ||
         event->award_before_resources[0] != 0u ||
         event->award_before_resources[2] != 0u ||
         event->award_stage_slot != 0u ||
         event->award_before_stage_keys != 0u ||
         event->award_after_stage_keys != 0u || event->room != 0 ||
         memcmp(event->stage_name, "BOMB", 4u) != 0))
        return 0u;
    if (event->kind == BLUEWAKE_COOP_WORLD_BOMB_FINISH &&
        (event->value > 1u || event->source_parameters != 0u ||
         event->award_before_sequence == 0u ||
         event->award_before_resources[1] == 0u ||
         (event->value != 0u &&
          (event->award_after_sequence <= event->award_before_sequence ||
           event->award_after_resources[1] + 1u !=
               event->award_before_resources[1])) ||
         (event->value == 0u &&
          (event->award_after_sequence != 0u ||
           event->award_after_resources[1] != 0u)) ||
         event->award_before_rupees != 0u || event->award_after_rupees != 0u ||
         event->award_before_resources[0] != 0u ||
         event->award_before_resources[2] != 0u ||
         event->award_after_resources[0] != 0u ||
         event->award_after_resources[2] != 0u ||
         event->award_stage_slot != 0u ||
         event->award_before_stage_keys != 0u ||
         event->award_after_stage_keys != 0u || event->room != 0 ||
         memcmp(event->stage_name, "BOMB", 4u) != 0))
        return 0u;
    if (!write_header(out, capacity, BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE,
                      kTypeWorldEvent,
                      BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE - kHeaderSize))
        return 0u;
    write_u64(out + kHeaderSize, event->event_id);
    write_u64(out + kHeaderSize + 8u, event->entity_id);
    write_u32(out + kHeaderSize + 16u, event->observed_revision);
    out[kHeaderSize + 20u] = event->origin_slot;
    out[kHeaderSize + 21u] = event->kind;
    memcpy(out + kHeaderSize + 22u, event->stage_name,
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    out[kHeaderSize + 30u] = (uint8_t)event->room;
    write_u32(out + kHeaderSize + 31u, event->value);
    write_u32(out + kHeaderSize + 35u, event->source_parameters);
    write_u64(out + kHeaderSize + 39u, event->award_before_sequence);
    write_u64(out + kHeaderSize + 47u, event->award_after_sequence);
    write_u16(out + kHeaderSize + 55u, event->award_before_rupees);
    write_u16(out + kHeaderSize + 57u, event->award_after_rupees);
    memcpy(out + kHeaderSize + 59u, event->award_before_resources,
           BLUEWAKE_COOP_PROGRESS_RESOURCES);
    memcpy(out + kHeaderSize + 62u, event->award_after_resources,
           BLUEWAKE_COOP_PROGRESS_RESOURCES);
    out[kHeaderSize + 65u] = event->award_stage_slot;
    out[kHeaderSize + 66u] = event->award_before_stage_keys;
    out[kHeaderSize + 67u] = event->award_after_stage_keys;
    return BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE;
}

bool bluewake_coop_movebox_path_value_from_callback(
    uint8_t switch1, uint8_t switch2, bool has_switch2,
    uint8_t callback_switch, bool callback_pressed, bool peer_value,
    uint32_t* value_out) {
    if (value_out == NULL || switch1 >= 0xF0u ||
        (has_switch2 && (switch2 >= 0xF0u || switch1 == switch2)) ||
        (!has_switch2 && switch2 != 0xFFu))
        return false;
    if (callback_switch == switch1) {
        *value_out = BLUEWAKE_COOP_MOVEBOX_PATH_PACK(
            callback_pressed, has_switch2 ? peer_value : false,
            has_switch2);
        return true;
    }
    if (has_switch2 && callback_switch == switch2) {
        *value_out = BLUEWAKE_COOP_MOVEBOX_PATH_PACK(
            peer_value, callback_pressed, true);
        return true;
    }
    return false;
}

bool bluewake_coop_decode_world_event(
    const uint8_t* packet, size_t size, BlueWakeCoopWorldEvent* event_out) {
    if (event_out == NULL ||
        !check_header(packet, size, BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE,
                      kTypeWorldEvent,
                      BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE - kHeaderSize))
        return false;
    BlueWakeCoopWorldEvent event = {0};
    event.event_id = read_u64(packet + kHeaderSize);
    event.entity_id = read_u64(packet + kHeaderSize + 8u);
    event.observed_revision = read_u32(packet + kHeaderSize + 16u);
    event.origin_slot = packet[kHeaderSize + 20u];
    event.kind = packet[kHeaderSize + 21u];
    memcpy(event.stage_name, packet + kHeaderSize + 22u,
           BLUEWAKE_COOP_STAGE_NAME_SIZE);
    event.room = (int8_t)packet[kHeaderSize + 30u];
    event.value = read_u32(packet + kHeaderSize + 31u);
    event.source_parameters = read_u32(packet + kHeaderSize + 35u);
    event.award_before_sequence = read_u64(packet + kHeaderSize + 39u);
    event.award_after_sequence = read_u64(packet + kHeaderSize + 47u);
    event.award_before_rupees = read_u16(packet + kHeaderSize + 55u);
    event.award_after_rupees = read_u16(packet + kHeaderSize + 57u);
    memcpy(event.award_before_resources, packet + kHeaderSize + 59u,
           BLUEWAKE_COOP_PROGRESS_RESOURCES);
    memcpy(event.award_after_resources, packet + kHeaderSize + 62u,
           BLUEWAKE_COOP_PROGRESS_RESOURCES);
    event.award_stage_slot = packet[kHeaderSize + 65u];
    event.award_before_stage_keys = packet[kHeaderSize + 66u];
    event.award_after_stage_keys = packet[kHeaderSize + 67u];
    if (event.event_id == 0u || event.entity_id == 0u ||
        event.origin_slot >= BLUEWAKE_COOP_PLAYERS || event.kind == 0u ||
        !bluewake_coop_stage_name_valid(event.stage_name))
        return false;
      if (event.kind == BLUEWAKE_COOP_WORLD_PIG_HIT &&
          (event.source_parameters != (uint32_t)event.origin_slot + 1u ||
           event.value != 0u || event.award_before_sequence != 0u ||
           event.award_after_sequence != 0u ||
           event.award_before_rupees != 0u ||
           event.award_after_rupees != 0u ||
           event.award_stage_slot != 0u ||
           event.award_before_stage_keys != 0u ||
           event.award_after_stage_keys != 0u ||
           memcmp(event.award_before_resources, "\0\0\0", 3u) != 0 ||
           memcmp(event.award_after_resources, "\0\0\0", 3u) != 0))
          return false;
    if (event.kind == BLUEWAKE_COOP_WORLD_PIG_HIT_RESULT &&
        (!pig_hit_result_value_valid(event.value) ||
         event.source_parameters == 0u ||
         event.source_parameters > BLUEWAKE_COOP_PLAYERS ||
         !world_event_awards_zero(&event)))
        return false;
    if (event.kind == BLUEWAKE_COOP_WORLD_BEEDLE_POINT_AWARD &&
        (event.value == 0u || event.value > UINT8_MAX ||
         event.source_parameters != 0u ||
         memcmp(event.stage_name, "Beedle", 6u) != 0 ||
         event.room != 0 || !world_event_awards_zero(&event)))
        return false;
    if (event.kind == BLUEWAKE_COOP_WORLD_BEEDLE_TRADE &&
        !beedle_trade_event_valid(&event))
        return false;
    if (event.kind == BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE &&
        !beedle_trade_reserve_event_valid(&event))
        return false;
    if (event.kind == BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_FINISH &&
        !beedle_trade_finish_event_valid(&event))
        return false;
    if (event.kind == BLUEWAKE_COOP_WORLD_BOMB_RESERVE ||
        event.kind == BLUEWAKE_COOP_WORLD_BOMB_FINISH ||
        event.kind == BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE ||
        event.kind == BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_FINISH) {
        uint8_t encoded[BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE];
        if (bluewake_coop_encode_world_event(encoded, sizeof(encoded),
                                             &event) == 0u)
            return false;
    }
    *event_out = event;
    return true;
}

const char* bluewake_coop_stop_reason_string(BlueWakeCoopStopReason reason) {
    switch (reason) {
    case BLUEWAKE_COOP_STOP_PEER_TIMEOUT:
        return "the co-op session ended because a player timed out";
    case BLUEWAKE_COOP_STOP_PEER_DISCONNECTED:
        return "the co-op session ended because a player disconnected";
    case BLUEWAKE_COOP_STOP_INVALID_FRAME:
        return "the co-op session ended after invalid frame data";
    case BLUEWAKE_COOP_STOP_SERVER_ERROR:
    default:
        return "the co-op server ended the session unexpectedly";
    }
}

bool bluewake_coop_stage_name_valid(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE]) {
    if (stage_name == NULL)
        return false;
    for (unsigned i = 0; i < BLUEWAKE_COOP_STAGE_NAME_SIZE; ++i)
        if (stage_name[i] != 0u)
            return true;
    return false;
}

bool bluewake_coop_transform_has_gameplay_scene(
    const BlueWakeCoopTransform* transform) {
    static const uint8_t title_scene[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        'N', 'a', 'm', 'e', 0u};
    return transform != NULL && transform->active != 0u &&
           transform->room >= 0 &&
           bluewake_coop_stage_name_valid(transform->stage_name) &&
           memcmp(transform->stage_name, title_scene,
                  sizeof(title_scene)) != 0;
}

bool bluewake_coop_transforms_share_room(
    const BlueWakeCoopTransform* first,
    const BlueWakeCoopTransform* second) {
    return bluewake_coop_transforms_share_stage(first, second) &&
           first->room == second->room;
}

bool bluewake_coop_transforms_share_play_space(
    const BlueWakeCoopTransform* first,
    const BlueWakeCoopTransform* second) {
    if (bluewake_coop_transforms_share_room(first, second))
        return true;
    static const uint8_t sea_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        's', 'e', 'a', 0u};
    return bluewake_coop_transforms_share_stage(first, second) &&
           memcmp(first->stage_name, sea_stage, sizeof(sea_stage)) == 0;
}

bool bluewake_coop_transform_is_at_sea(
    const BlueWakeCoopTransform* transform) {
    static const uint8_t sea_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        's', 'e', 'a', 0u};
    return transform != NULL && transform->active != 0u &&
           memcmp(transform->stage_name, sea_stage, sizeof(sea_stage)) == 0 &&
           transform->sea_floor_group != 0u;
}

bool bluewake_coop_actor_snapshot_in_play_space(
    const BlueWakeCoopActorSnapshot* actor,
    const BlueWakeCoopTransform* scene) {
    if (actor == NULL || scene == NULL)
        return false;
    // Red Lions are sea-scene actors. Treating them as ordinary placed actors
    // makes their room=-1/global identity leak into islands and dungeons.
    // Gameplay's Great Sea is exactly "sea". sea_T is the title stage; keep
    // it out of boat routing, along with island land and other stage names.
    static const uint8_t sea_stage[BLUEWAKE_COOP_STAGE_NAME_SIZE] = {
        's', 'e', 'a', 0u};
    if (actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE &&
        (memcmp(actor->stage_name, sea_stage, sizeof(sea_stage)) != 0 ||
         !bluewake_coop_transform_is_at_sea(scene)))
        return false;
    BlueWakeCoopTransform actor_scene = {0};
    // Caller controls whether inactive snapshots (deletion tombstones) are
    // eligible; room routing itself must preserve them.
    actor_scene.active = 1u;
    actor_scene.room = actor->room;
    memcpy(actor_scene.stage_name, actor->stage_name,
           sizeof(actor_scene.stage_name));
    if (bluewake_coop_transforms_share_room(&actor_scene, scene))
        return true;
    return (actor->profile_name == BLUEWAKE_COOP_KAMOME_PROFILE ||
            actor->profile_name == BLUEWAKE_COOP_SHIP_PROFILE) &&
           bluewake_coop_transforms_share_play_space(&actor_scene, scene);
}

bool bluewake_coop_transforms_share_stage(
    const BlueWakeCoopTransform* first,
    const BlueWakeCoopTransform* second) {
    return first != NULL && second != NULL && first->active && second->active &&
           bluewake_coop_stage_name_valid(first->stage_name) &&
           bluewake_coop_stage_name_valid(second->stage_name) &&
           memcmp(first->stage_name, second->stage_name,
                  BLUEWAKE_COOP_STAGE_NAME_SIZE) == 0;
}

size_t bluewake_coop_encode_input(uint8_t* out, size_t capacity,
                                  uint64_t frame, uint8_t slot,
                                  const BlueWakeCoopInput* input,
                                  const BlueWakeCoopTransform* transform,
                                  uint64_t game_info_hash,
                                  const BlueWakeCoopPose* pose,
                                  const BlueWakeCoopProgress* progress,
                                  uint64_t simulator_ack,
                                  uint8_t boat_owner_player) {
    if (input == NULL || !input_events_valid(input) ||
        !transform_valid(transform) ||
        slot >= BLUEWAKE_COOP_PLAYERS ||
        (boat_owner_player > BLUEWAKE_COOP_PLAYERS &&
         boat_owner_player != BLUEWAKE_COOP_BOAT_OWNER_UNREPORTED) ||
        !pose_valid(pose) ||
        progress == NULL || progress->ready != 1u ||
        (progress->item_slot_dirty_mask & ~0x001FFFFFu) != 0u ||
        (progress->collectible_flags[4] &
         (uint8_t)~BLUEWAKE_COOP_COLLECT_FLAG4_MONOTONIC_MASK) != 0u ||
        (progress->bag_dirty_mask & ~0x00FFFFFFu) != 0u ||
        (progress->resource_dirty_mask & ~0x07u) != 0u ||
        progress->rupees_dirty > 1u || progress->switch_sample_ready > 1u ||
        (progress->switch_sample_ready != 0u &&
         (progress->switch_save_slot >= BLUEWAKE_COOP_PROGRESS_STAGES ||
          !bluewake_coop_stage_name_valid(progress->switch_stage_name))))
        return 0;
    const size_t size = BLUEWAKE_COOP_INPUT_BASE_PACKET_SIZE +
                        (size_t)pose->joint_count * BLUEWAKE_COOP_MATRIX_BYTES;
    if (!write_header(out, capacity, size, kTypeInput,
                      (uint16_t)(size - kHeaderSize))) return 0;
    write_u64(out + kHeaderSize, frame);
    out[kHeaderSize + 8] = slot;
    write_input(out + kHeaderSize + 9, input);
    write_transform(out + kHeaderSize + 19, transform);
    write_u64(out + kHeaderSize + 62u, game_info_hash);
    write_pose(out + kHeaderSize + 70u, pose);
    write_progress(out + kHeaderSize + 70u + 2u +
                   (size_t)pose->joint_count * BLUEWAKE_COOP_MATRIX_BYTES,
                   progress);
    write_input_events(out + size - 9u - (1u +
        BLUEWAKE_COOP_INPUT_EVENT_BATCH_CAPACITY * BLUEWAKE_COOP_INPUT_EVENT_WIRE_SIZE),
        input);
    write_u64(out + size - 9u, simulator_ack);
    out[size - 1u] = boat_owner_player;
    return size;
}

bool bluewake_coop_decode_input(const uint8_t* packet, size_t size,
                                uint64_t* frame_out, uint8_t* slot_out,
                                BlueWakeCoopInput* input_out,
                                BlueWakeCoopTransform* transform_out,
                                uint64_t* game_info_hash_out,
                                BlueWakeCoopPose* pose_out,
                                BlueWakeCoopProgress* progress_out,
                                uint64_t* simulator_ack_out,
                                uint8_t* boat_owner_player_out) {
    if (frame_out == NULL || slot_out == NULL || input_out == NULL ||
        transform_out == NULL || game_info_hash_out == NULL ||
        pose_out == NULL || progress_out == NULL || simulator_ack_out == NULL ||
        packet == NULL ||
        size < BLUEWAKE_COOP_INPUT_BASE_PACKET_SIZE ||
        memcmp(packet, kMagic, sizeof(kMagic)) != 0 ||
        packet[4] != BLUEWAKE_COOP_PROTOCOL_VERSION || packet[5] != kTypeInput ||
        (size_t)read_u16(packet + 6) + kHeaderSize != size ||
        packet[kHeaderSize + 8] >= BLUEWAKE_COOP_PLAYERS)
        return false;
    *frame_out = read_u64(packet + kHeaderSize);
    *slot_out = packet[kHeaderSize + 8];
    read_input(packet + kHeaderSize + 9, input_out);
    if (!read_transform(packet + kHeaderSize + 19, transform_out)) return false;
    *game_info_hash_out = read_u64(packet + kHeaderSize + 62u);
    size_t pose_size = 0;
    if (!read_pose(packet + kHeaderSize + 70u,
                   size - (kHeaderSize + 70u),
                   pose_out, &pose_size) ||
        kHeaderSize + 70u + pose_size + BLUEWAKE_COOP_PROGRESS_WIRE_SIZE +
            1u + BLUEWAKE_COOP_INPUT_EVENT_BATCH_CAPACITY *
                     BLUEWAKE_COOP_INPUT_EVENT_WIRE_SIZE + 9u != size)
        return false;
    if (!read_progress(packet + kHeaderSize + 70u + pose_size, progress_out) ||
        progress_out->ready != 1u)
        return false;
    if (!read_input_events(packet + size - 9u - (1u +
            BLUEWAKE_COOP_INPUT_EVENT_BATCH_CAPACITY *
                BLUEWAKE_COOP_INPUT_EVENT_WIRE_SIZE), input_out))
        return false;
    *simulator_ack_out = read_u64(packet + size - 9u);
    if (packet[size - 1u] > BLUEWAKE_COOP_PLAYERS &&
        packet[size - 1u] != BLUEWAKE_COOP_BOAT_OWNER_UNREPORTED)
        return false;
    if (boat_owner_player_out != NULL)
        *boat_owner_player_out = packet[size - 1u];
    return true;
}

static size_t encode_frame_page_impl(
    uint8_t* out, size_t capacity, const BlueWakeCoopFrame* frame,
    const BlueWakeCoopWorldObject* world_objects,
    uint16_t world_object_count, uint16_t world_total_count,
    uint16_t world_page_index, uint16_t world_page_count,
    uint16_t actor_page_index, uint16_t actor_page_count,
    bool actor_set_prevalidated) {
    if (frame == NULL)
        return 0u;
    const uint16_t actor_total_count = frame->actor_total_count != 0u
        ? frame->actor_total_count : frame->actor_count;
    const uint16_t expected_page_count = world_total_count == 0u ? 1u :
        (uint16_t)((world_total_count + BLUEWAKE_COOP_WORLD_MAX_ENTITIES - 1u) /
                   BLUEWAKE_COOP_WORLD_MAX_ENTITIES);
    const uint32_t page_start =
        (uint32_t)world_page_index * BLUEWAKE_COOP_WORLD_MAX_ENTITIES;
    const uint16_t expected_page_size = page_start >= world_total_count ? 0u :
        (uint16_t)(((uint32_t)world_total_count - page_start) >
                           BLUEWAKE_COOP_WORLD_MAX_ENTITIES
                       ? BLUEWAKE_COOP_WORLD_MAX_ENTITIES
                       : (uint32_t)world_total_count - page_start);
    const uint16_t expected_actor_page_count = frame->actor_count == 0u ? 1u :
        (uint16_t)((frame->actor_count +
                    BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES - 1u) /
                   BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES);
    if (actor_page_count == 0u && actor_page_index == 0u)
        actor_page_count = expected_actor_page_count;
    const uint32_t actor_page_start =
        (uint32_t)actor_page_index *
        BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES;
    const uint16_t actor_page_size =
        actor_page_start >= frame->actor_count ? 0u :
        (uint16_t)(((uint32_t)frame->actor_count - actor_page_start) >
                           BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES
                       ? BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES
                       : (uint32_t)frame->actor_count - actor_page_start);
    if (frame == NULL ||
        world_object_count > BLUEWAKE_COOP_WORLD_MAX_ENTITIES ||
        world_total_count > BLUEWAKE_COOP_WORLD_TOTAL_MAX_ENTITIES ||
        world_page_count != expected_page_count ||
        world_page_index >= world_page_count ||
        world_object_count != expected_page_size ||
        (world_object_count != 0u && world_objects == NULL) ||
        frame->actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES ||
        frame->runtime_birth_grant_count >
            BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_CAPACITY ||
        frame->pig_hit_command_count >
            BLUEWAKE_COOP_PIG_HIT_COMMAND_CAPACITY ||
        actor_total_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES ||
        actor_total_count < frame->actor_count ||
        frame->kamome_target_count > actor_total_count ||
        actor_page_count != expected_actor_page_count ||
        actor_page_index >= actor_page_count ||
        frame->simulator_active > 1u ||
        frame->pig_all_anger_active > 1u ||
        (frame->connected_player_mask & (uint8_t)~BLUEWAKE_COOP_PLAYER_MASK) != 0u)
        return 0;
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        if (frame->player_boat_owner[slot] > BLUEWAKE_COOP_PLAYERS ||
            frame->player_boat_driver[slot] > BLUEWAKE_COOP_PLAYERS)
            return 0u;
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        if (frame->world_event_result[slot] >
            BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED)
            return 0u;
    for (uint8_t i = 0u; i < frame->runtime_birth_grant_count; ++i) {
        const BlueWakeCoopRuntimeBirthGrant* grant =
            &frame->runtime_birth_grants[i];
        if (grant->token == 0u || grant->signature_id == 0u ||
            (grant->status != BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_ACCEPTED &&
             grant->status != BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_REJECTED) ||
            (grant->status == BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_ACCEPTED &&
             grant->actor_id == 0u) ||
            (grant->status == BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_REJECTED &&
             (grant->actor_id != 0u || grant->spawn_ordinal != 0u)))
            return 0u;
        for (uint8_t j = 0u; j < i; ++j)
            if (frame->runtime_birth_grants[j].token == grant->token)
                return 0u;
    }
    for (uint8_t i = 0u; i < frame->pig_hit_command_count; ++i) {
        if (!pig_hit_command_valid(&frame->pig_hit_commands[i]))
            return 0u;
        for (uint8_t j = 0u; j < i; ++j)
            if (frame->pig_hit_commands[j].event_id ==
                frame->pig_hit_commands[i].event_id)
                return 0u;
    }
    size_t size = BLUEWAKE_COOP_FRAME_BASE_PACKET_SIZE;
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        if (!pose_valid(&frame->poses[slot]) ||
            !transform_valid(&frame->transforms[slot]))
            return 0;
        size += (size_t)frame->poses[slot].joint_count * BLUEWAKE_COOP_MATRIX_BYTES;
    }
    if (!transform_valid(&frame->sea_spawn_anchor))
        return 0u;
    for (uint16_t i = 0; i < world_object_count; ++i) {
        const BlueWakeCoopWorldObject* object = &world_objects[i];
        if (object->entity_id == 0u || object->revision == 0u ||
            object->kind == 0u ||
            !bluewake_coop_stage_name_valid(object->stage_name))
            return 0;
    }
    size += (size_t)world_object_count *
            BLUEWAKE_COOP_WORLD_OBJECT_WIRE_SIZE;
    if (!actor_set_prevalidated) {
        for (uint16_t i = 0; i < frame->actor_count; ++i) {
            if (!bluewake_coop_actor_snapshot_valid(&frame->actors[i]))
                return 0u;
        }
        if (!actor_ids_unique(frame->actors, frame->actor_count))
            return 0u;
    }
    size += (size_t)actor_page_size *
            BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE;
    size += (size_t)frame->runtime_birth_grant_count *
            BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_WIRE_SIZE;
    size += (size_t)frame->pig_hit_command_count *
            BLUEWAKE_COOP_PIG_HIT_COMMAND_WIRE_SIZE;
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        if (!input_events_valid(&frame->players[slot]))
            return 0u;
    if (!write_header(out, capacity, size, kTypeFrame,
                      (uint16_t)(size - kHeaderSize))) return 0;
    write_u64(out + kHeaderSize, frame->frame);
    write_u64(out + kHeaderSize + 8u, frame->simulator_sequence);
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        write_input(out + kHeaderSize + 16u + slot * 10u,
                    &frame->players[slot]);
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        write_transform(out + kHeaderSize + 56u +
                            slot * BLUEWAKE_COOP_TRANSFORM_WIRE_SIZE,
                        &frame->transforms[slot]);
    size_t offset = kHeaderSize + 16u + BLUEWAKE_COOP_PLAYERS * 10u +
                    BLUEWAKE_COOP_PLAYERS * BLUEWAKE_COOP_TRANSFORM_WIRE_SIZE;
    write_transform(out + offset, &frame->sea_spawn_anchor);
    offset += BLUEWAKE_COOP_TRANSFORM_WIRE_SIZE;
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        write_u64(out + offset, frame->game_info_hashes[slot]);
        offset += 8u;
    }
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        write_pose(out + offset, &frame->poses[slot]);
        offset += 2u + (size_t)frame->poses[slot].joint_count * BLUEWAKE_COOP_MATRIX_BYTES;
    }
    write_progress(out + offset, &frame->progress);
    offset += BLUEWAKE_COOP_PROGRESS_WIRE_SIZE;
    write_u16(out + offset, world_object_count);
    offset += 2u;
    write_u16(out + offset, world_total_count);
    offset += 2u;
    write_u16(out + offset, world_page_index);
    offset += 2u;
    write_u16(out + offset, world_page_count);
    offset += 2u;
    for (uint16_t i = 0; i < world_object_count; ++i) {
        write_world_object(out + offset, &world_objects[i]);
        offset += BLUEWAKE_COOP_WORLD_OBJECT_WIRE_SIZE;
    }
    out[offset++] = frame->connected_player_mask;
    out[offset] = frame->simulator_active;
    ++offset;
    out[offset++] = frame->pig_all_anger_active;
    write_u16(out + offset, actor_page_size);
    offset += 2u;
    write_u16(out + offset, frame->actor_count);
    offset += 2u;
    write_u16(out + offset, actor_page_index);
    offset += 2u;
    write_u16(out + offset, actor_page_count);
    offset += 2u;
    write_u16(out + offset, frame->kamome_target_count);
    offset += 2u;
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        write_input_events(out + offset, &frame->players[slot]);
        offset += BLUEWAKE_COOP_INPUT_EVENT_BATCH_WIRE_SIZE;
    }
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        write_u64(out + offset, frame->input_event_acknowledged[slot]);
        offset += 8u;
    }
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        write_u64(out + offset, frame->world_event_acknowledged[slot]);
        offset += 8u;
    }
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        write_u64(out + offset, frame->world_event_result_id[slot]);
        offset += 8u;
        out[offset++] = frame->world_event_result[slot];
    }
    memcpy(out + offset, "IEV1", BLUEWAKE_COOP_INPUT_EVENT_EXTENSION_TAG_SIZE);
    offset += BLUEWAKE_COOP_INPUT_EVENT_EXTENSION_TAG_SIZE;
    memcpy(out + offset, frame->player_boat_owner,
           sizeof(frame->player_boat_owner));
    offset += sizeof(frame->player_boat_owner);
    memcpy(out + offset, frame->player_boat_driver,
           sizeof(frame->player_boat_driver));
    offset += sizeof(frame->player_boat_driver);
    memcpy(out + offset, "BGT1", BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_TAG_SIZE);
    offset += BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_TAG_SIZE;
    out[offset++] = frame->runtime_birth_grant_count;
    for (uint8_t i = 0u; i < frame->runtime_birth_grant_count; ++i) {
        const BlueWakeCoopRuntimeBirthGrant* grant =
            &frame->runtime_birth_grants[i];
        write_u32(out + offset, grant->token);
        offset += 4u;
        write_u64(out + offset, grant->signature_id);
        offset += 8u;
        write_u64(out + offset, grant->actor_id);
        offset += 8u;
        write_u16(out + offset, grant->spawn_ordinal);
        offset += 2u;
        out[offset++] = grant->status;
    }
    memcpy(out + offset, "PHT1", BLUEWAKE_COOP_PIG_HIT_COMMAND_TAG_SIZE);
    offset += BLUEWAKE_COOP_PIG_HIT_COMMAND_TAG_SIZE;
    out[offset++] = frame->pig_hit_command_count;
    for (uint8_t i = 0u; i < frame->pig_hit_command_count; ++i) {
        const BlueWakeCoopPigHitCommand* command =
            &frame->pig_hit_commands[i];
        write_u64(out + offset, command->event_id);
        offset += 8u;
        write_u64(out + offset, command->origin_connection_generation);
        offset += 8u;
        write_u64(out + offset, command->actor_id);
        offset += 8u;
        write_u32(out + offset, command->observed_revision);
        offset += 4u;
        out[offset++] = command->origin_slot;
        out[offset++] = command->attacker_slot;
        memcpy(out + offset, command->stage_name,
               BLUEWAKE_COOP_STAGE_NAME_SIZE);
        offset += BLUEWAKE_COOP_STAGE_NAME_SIZE;
        out[offset++] = (uint8_t)command->room;
        out[offset++] = command->health_before;
        out[offset++] = command->health_after;
        out[offset++] = command->pig_behavior;
        out[offset++] = command->pig_mode;
    }
    for (uint16_t i = 0; i < actor_page_size; ++i) {
        write_actor_snapshot(out + offset,
                             &frame->actors[actor_page_start + i]);
        offset += BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE;
    }
    return size;
}

size_t bluewake_coop_encode_frame(uint8_t* out, size_t capacity,
                                  const BlueWakeCoopFrame* frame) {
    if (frame == NULL)
        return 0u;
    uint16_t world_total_count = frame->world_object_total_count;
    uint16_t world_page_count = frame->world_object_page_count;
    if (world_total_count == 0u && frame->world_object_page_index == 0u &&
        world_page_count == 0u) {
        world_total_count = frame->world_object_count;
        world_page_count = 1u;
    }
    const uint16_t actor_page_count = frame->actor_page_count != 0u
        ? frame->actor_page_count
        : (frame->actor_count == 0u ? 1u : (uint16_t)(
              (frame->actor_count +
               BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES - 1u) /
              BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES));
    return encode_frame_page_impl(
        out, capacity, frame, frame->world_objects,
        frame->world_object_count, world_total_count,
        frame->world_object_page_index, world_page_count,
        frame->actor_page_index, actor_page_count, false);
}

bool bluewake_coop_frame_page_encoder_init(
    BlueWakeCoopFramePageEncoder* encoder,
    const BlueWakeCoopFrame* frame,
    const BlueWakeCoopWorldObject* world_objects,
    uint16_t world_object_total_count) {
    if (encoder == NULL)
        return false;
    memset(encoder, 0, sizeof(*encoder));
    if (frame == NULL || frame->actor_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES ||
        world_object_total_count > BLUEWAKE_COOP_WORLD_TOTAL_MAX_ENTITIES ||
        (world_object_total_count != 0u && world_objects == NULL))
        return false;
    for (uint16_t i = 0u; i < frame->actor_count; ++i)
        if (!bluewake_coop_actor_snapshot_valid(&frame->actors[i]))
            return false;
    if (!actor_ids_unique(frame->actors, frame->actor_count))
        return false;
    encoder->frame = frame;
    encoder->world_objects = world_objects;
    encoder->world_object_total_count = world_object_total_count;
    encoder->world_object_page_count = world_object_total_count == 0u ? 1u :
        (uint16_t)((world_object_total_count +
                    BLUEWAKE_COOP_WORLD_MAX_ENTITIES - 1u) /
                   BLUEWAKE_COOP_WORLD_MAX_ENTITIES);
    encoder->actor_page_count = frame->actor_count == 0u ? 1u :
        (uint16_t)((frame->actor_count +
                    BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES - 1u) /
                   BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES);
    encoder->valid = 1u;
    return true;
}

size_t bluewake_coop_encode_frame_page(
    uint8_t* out, size_t capacity,
    const BlueWakeCoopFramePageEncoder* encoder,
    uint16_t world_object_page_index, uint16_t actor_page_index) {
    if (encoder == NULL || encoder->valid == 0u || encoder->frame == NULL ||
        world_object_page_index >= encoder->world_object_page_count ||
        actor_page_index >= encoder->actor_page_count)
        return 0u;
    const uint32_t world_start =
        (uint32_t)world_object_page_index * BLUEWAKE_COOP_WORLD_MAX_ENTITIES;
    const uint16_t world_page_size = world_start >=
            encoder->world_object_total_count
        ? 0u
        : (uint16_t)(((uint32_t)encoder->world_object_total_count - world_start) >
                             BLUEWAKE_COOP_WORLD_MAX_ENTITIES
                         ? BLUEWAKE_COOP_WORLD_MAX_ENTITIES
                         : (uint32_t)encoder->world_object_total_count - world_start);
    const BlueWakeCoopWorldObject* world_page =
        world_page_size == 0u ? NULL : encoder->world_objects + world_start;
    return encode_frame_page_impl(
        out, capacity, encoder->frame, world_page, world_page_size,
        encoder->world_object_total_count, world_object_page_index,
        encoder->world_object_page_count, actor_page_index,
        encoder->actor_page_count, true);
}

bool bluewake_coop_decode_frame(const uint8_t* packet, size_t size,
                                BlueWakeCoopFrame* frame_out) {
    if (frame_out == NULL || packet == NULL || size < BLUEWAKE_COOP_FRAME_BASE_PACKET_SIZE ||
        memcmp(packet, kMagic, sizeof(kMagic)) != 0 ||
        packet[4] != BLUEWAKE_COOP_PROTOCOL_VERSION || packet[5] != kTypeFrame ||
        (size_t)read_u16(packet + 6) + kHeaderSize != size)
        return false;
    frame_out->frame = read_u64(packet + kHeaderSize);
    frame_out->simulator_sequence = read_u64(packet + kHeaderSize + 8u);
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        read_input(packet + kHeaderSize + 16u + slot * 10u,
                   &frame_out->players[slot]);
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        if (!read_transform(packet + kHeaderSize + 56u +
                            slot * BLUEWAKE_COOP_TRANSFORM_WIRE_SIZE,
                            &frame_out->transforms[slot]))
            return false;
    }
    size_t offset = kHeaderSize + 16u + BLUEWAKE_COOP_PLAYERS * 10u +
                    BLUEWAKE_COOP_PLAYERS * BLUEWAKE_COOP_TRANSFORM_WIRE_SIZE;
    if (size - offset < BLUEWAKE_COOP_TRANSFORM_WIRE_SIZE ||
        !read_transform(packet + offset, &frame_out->sea_spawn_anchor))
        return false;
    offset += BLUEWAKE_COOP_TRANSFORM_WIRE_SIZE;
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        frame_out->game_info_hashes[slot] = read_u64(packet + offset);
        offset += 8u;
    }
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        size_t consumed = 0;
        if (!read_pose(packet + offset, size - offset, &frame_out->poses[slot], &consumed)) return false;
        offset += consumed;
    }
    if (size - offset < BLUEWAKE_COOP_PROGRESS_WIRE_SIZE)
        return false;
    if (!read_progress(packet + offset, &frame_out->progress))
        return false;
    offset += BLUEWAKE_COOP_PROGRESS_WIRE_SIZE;
    if (offset + 2u > size)
        return false;
    frame_out->world_object_count = read_u16(packet + offset);
    offset += 2u;
    if (size - offset < 6u)
        return false;
    frame_out->world_object_total_count = read_u16(packet + offset);
    offset += 2u;
    frame_out->world_object_page_index = read_u16(packet + offset);
    offset += 2u;
    frame_out->world_object_page_count = read_u16(packet + offset);
    offset += 2u;
    if (frame_out->world_object_total_count == 0u &&
        frame_out->world_object_page_index == 0u &&
        frame_out->world_object_page_count == 0u) {
        frame_out->world_object_total_count = frame_out->world_object_count;
        frame_out->world_object_page_count = 1u;
    }
    const uint16_t expected_page_count =
        frame_out->world_object_total_count == 0u ? 1u :
        (uint16_t)((frame_out->world_object_total_count +
                    BLUEWAKE_COOP_WORLD_MAX_ENTITIES - 1u) /
                   BLUEWAKE_COOP_WORLD_MAX_ENTITIES);
    const uint32_t page_start =
        (uint32_t)frame_out->world_object_page_index *
        BLUEWAKE_COOP_WORLD_MAX_ENTITIES;
    const uint16_t expected_page_size =
        page_start >= frame_out->world_object_total_count ? 0u :
        (uint16_t)(((uint32_t)frame_out->world_object_total_count - page_start) >
                           BLUEWAKE_COOP_WORLD_MAX_ENTITIES
                       ? BLUEWAKE_COOP_WORLD_MAX_ENTITIES
                       : (uint32_t)frame_out->world_object_total_count - page_start);
    if (frame_out->world_object_count > BLUEWAKE_COOP_WORLD_MAX_ENTITIES ||
        frame_out->world_object_total_count >
            BLUEWAKE_COOP_WORLD_TOTAL_MAX_ENTITIES ||
        frame_out->world_object_page_count != expected_page_count ||
        frame_out->world_object_page_index >=
            frame_out->world_object_page_count ||
        frame_out->world_object_count != expected_page_size ||
        size - offset < (size_t)frame_out->world_object_count *
                          BLUEWAKE_COOP_WORLD_OBJECT_WIRE_SIZE + 13u)
        return false;
    for (uint16_t i = 0; i < frame_out->world_object_count; ++i) {
        if (!read_world_object(packet + offset, &frame_out->world_objects[i]))
            return false;
        offset += BLUEWAKE_COOP_WORLD_OBJECT_WIRE_SIZE;
    }
    frame_out->connected_player_mask = packet[offset++];
    if ((frame_out->connected_player_mask &
         (uint8_t)~BLUEWAKE_COOP_PLAYER_MASK) != 0u)
        return false;
    frame_out->simulator_active = packet[offset++];
    if (frame_out->simulator_active > 1u)
        return false;
    frame_out->pig_all_anger_active = packet[offset++];
    if (frame_out->pig_all_anger_active > 1u)
        return false;
    frame_out->actor_count = read_u16(packet + offset);
    offset += 2u;
    if (size - offset < 6u)
        return false;
    frame_out->actor_total_count = read_u16(packet + offset);
    offset += 2u;
    frame_out->actor_page_index = read_u16(packet + offset);
    offset += 2u;
    frame_out->actor_page_count = read_u16(packet + offset);
    offset += 2u;
    frame_out->kamome_target_count = read_u16(packet + offset);
    offset += 2u;
    const uint16_t expected_actor_page_count =
        frame_out->actor_total_count == 0u ? 1u :
        (uint16_t)((frame_out->actor_total_count +
                    BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES - 1u) /
                   BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES);
    const uint32_t actor_page_start =
        (uint32_t)frame_out->actor_page_index *
        BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES;
    const uint16_t expected_actor_page_size =
        actor_page_start >= frame_out->actor_total_count ? 0u :
        (uint16_t)(((uint32_t)frame_out->actor_total_count -
                    actor_page_start) >
                           BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES
                       ? BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES
                       : (uint32_t)frame_out->actor_total_count -
                             actor_page_start);
    if (frame_out->actor_count > BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES ||
        frame_out->actor_total_count > BLUEWAKE_COOP_ACTOR_MAX_ENTITIES ||
        frame_out->actor_page_count != expected_actor_page_count ||
        frame_out->actor_page_index >= frame_out->actor_page_count ||
        frame_out->kamome_target_count > frame_out->actor_total_count ||
        frame_out->actor_count != expected_actor_page_size ||
        size - offset < (size_t)frame_out->actor_count *
                        BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE +
                        BLUEWAKE_COOP_PLAYERS *
                            BLUEWAKE_COOP_INPUT_EVENT_BATCH_WIRE_SIZE +
                        BLUEWAKE_COOP_PLAYERS * 8u +
                        BLUEWAKE_COOP_PLAYERS * 8u +
                        BLUEWAKE_COOP_PLAYERS * 9u +
                        BLUEWAKE_COOP_INPUT_EVENT_EXTENSION_TAG_SIZE +
                        (2u * BLUEWAKE_COOP_PLAYERS) +
                        BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_TAG_SIZE + 1u +
                        BLUEWAKE_COOP_PIG_HIT_COMMAND_TAG_SIZE + 1u)
        return false;
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        if (!read_input_events(packet + offset, &frame_out->players[slot]))
            return false;
        offset += BLUEWAKE_COOP_INPUT_EVENT_BATCH_WIRE_SIZE;
    }
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        frame_out->input_event_acknowledged[slot] = read_u64(packet + offset);
        offset += 8u;
    }
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        frame_out->world_event_acknowledged[slot] = read_u64(packet + offset);
        offset += 8u;
    }
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot) {
        frame_out->world_event_result_id[slot] = read_u64(packet + offset);
        offset += 8u;
        frame_out->world_event_result[slot] = packet[offset++];
        if (frame_out->world_event_result[slot] > 2u) return false;
    }
    if (memcmp(packet + offset, "IEV1",
               BLUEWAKE_COOP_INPUT_EVENT_EXTENSION_TAG_SIZE) != 0)
        return false;
    offset += BLUEWAKE_COOP_INPUT_EVENT_EXTENSION_TAG_SIZE;
    memcpy(frame_out->player_boat_owner, packet + offset,
           sizeof(frame_out->player_boat_owner));
    offset += sizeof(frame_out->player_boat_owner);
    memcpy(frame_out->player_boat_driver, packet + offset,
           sizeof(frame_out->player_boat_driver));
    offset += sizeof(frame_out->player_boat_driver);
    if (size - offset < BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_TAG_SIZE + 1u ||
        memcmp(packet + offset, "BGT1",
               BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_TAG_SIZE) != 0)
        return false;
    offset += BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_TAG_SIZE;
    frame_out->runtime_birth_grant_count = packet[offset++];
    if (frame_out->runtime_birth_grant_count >
            BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_CAPACITY ||
        size - offset <
            (size_t)frame_out->runtime_birth_grant_count *
                BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_WIRE_SIZE +
            BLUEWAKE_COOP_PIG_HIT_COMMAND_TAG_SIZE + 1u +
            (size_t)frame_out->actor_count *
                BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE)
        return false;
    for (uint8_t i = 0u; i < frame_out->runtime_birth_grant_count; ++i) {
        BlueWakeCoopRuntimeBirthGrant* grant =
            &frame_out->runtime_birth_grants[i];
        grant->token = read_u32(packet + offset);
        offset += 4u;
        grant->signature_id = read_u64(packet + offset);
        offset += 8u;
        grant->actor_id = read_u64(packet + offset);
        offset += 8u;
        grant->spawn_ordinal = read_u16(packet + offset);
        offset += 2u;
        grant->status = packet[offset++];
        if (grant->token == 0u || grant->signature_id == 0u ||
            (grant->status != BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_ACCEPTED &&
             grant->status != BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_REJECTED) ||
            (grant->status == BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_ACCEPTED &&
             grant->actor_id == 0u) ||
            (grant->status == BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_REJECTED &&
             (grant->actor_id != 0u || grant->spawn_ordinal != 0u)))
            return false;
        for (uint8_t j = 0u; j < i; ++j)
            if (frame_out->runtime_birth_grants[j].token == grant->token)
                return false;
    }
    if (size - offset < BLUEWAKE_COOP_PIG_HIT_COMMAND_TAG_SIZE + 1u ||
        memcmp(packet + offset, "PHT1",
               BLUEWAKE_COOP_PIG_HIT_COMMAND_TAG_SIZE) != 0)
        return false;
    offset += BLUEWAKE_COOP_PIG_HIT_COMMAND_TAG_SIZE;
    const uint8_t command_count = packet[offset++];
    frame_out->pig_hit_command_count = command_count;
    if (command_count > BLUEWAKE_COOP_PIG_HIT_COMMAND_CAPACITY ||
        size - offset != (size_t)command_count *
                             BLUEWAKE_COOP_PIG_HIT_COMMAND_WIRE_SIZE +
                         (size_t)frame_out->actor_count *
                             BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE)
        return false;
    for (uint8_t i = 0u; i < command_count; ++i) {
        BlueWakeCoopPigHitCommand* command = &frame_out->pig_hit_commands[i];
        command->event_id = read_u64(packet + offset);
        offset += 8u;
        command->origin_connection_generation = read_u64(packet + offset);
        offset += 8u;
        command->actor_id = read_u64(packet + offset);
        offset += 8u;
        command->observed_revision = read_u32(packet + offset);
        offset += 4u;
        command->origin_slot = packet[offset++];
        command->attacker_slot = packet[offset++];
        memcpy(command->stage_name, packet + offset,
               BLUEWAKE_COOP_STAGE_NAME_SIZE);
        offset += BLUEWAKE_COOP_STAGE_NAME_SIZE;
        command->room = (int8_t)packet[offset++];
        command->health_before = packet[offset++];
        command->health_after = packet[offset++];
        command->pig_behavior = packet[offset++];
        command->pig_mode = packet[offset++];
        if (!pig_hit_command_valid(command))
            return false;
        for (uint8_t j = 0u; j < i; ++j)
            if (frame_out->pig_hit_commands[j].event_id == command->event_id)
                return false;
    }
    for (unsigned slot = 0; slot < BLUEWAKE_COOP_PLAYERS; ++slot)
        if (frame_out->player_boat_owner[slot] > BLUEWAKE_COOP_PLAYERS ||
            frame_out->player_boat_driver[slot] > BLUEWAKE_COOP_PLAYERS)
            return false;
    for (uint16_t i = 0; i < frame_out->actor_count; ++i) {
        if (!read_actor_snapshot(packet + offset, &frame_out->actors[i], false))
            return false;
        offset += BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE;
    }
    if (!actor_ids_unique(frame_out->actors, frame_out->actor_count))
        return false;
    return offset == size;
}

const BlueWakeCoopInput* bluewake_coop_frame_local_input(
    const BlueWakeCoopFrame* frame, uint8_t local_slot) {
    if (frame == NULL || local_slot >= BLUEWAKE_COOP_PLAYERS)
        return NULL;
    return &frame->players[local_slot];
}

const BlueWakeCoopInput* bluewake_coop_frame_controller_input(
    const BlueWakeCoopFrame* frame, uint8_t local_slot, uint8_t channel) {
    if (frame == NULL || local_slot >= BLUEWAKE_COOP_PLAYERS ||
        channel >= BLUEWAKE_COOP_PLAYERS)
        return NULL;
    const uint8_t player_slot =
        (uint8_t)((local_slot + channel) % BLUEWAKE_COOP_PLAYERS);
    return &frame->players[player_slot];
}

const BlueWakeCoopInput* bluewake_coop_frame_global_input(
    const BlueWakeCoopFrame* frame, uint8_t channel) {
    if (frame == NULL || channel >= BLUEWAKE_COOP_PLAYERS)
        return NULL;
    return &frame->players[channel];
}

const BlueWakeCoopInput* bluewake_coop_frame_actor_input(
    const BlueWakeCoopFrame* frame, uint8_t actor_slot) {
    if (frame == NULL || actor_slot >= BLUEWAKE_COOP_PLAYERS)
        return NULL;
    return &frame->players[actor_slot];
}

const BlueWakeCoopInput* bluewake_coop_frame_guest_pad_input(
    const BlueWakeCoopFrame* frame, uint8_t local_slot,
    uint8_t active_actor_slot, bool control_admitted, uint8_t channel) {
    if (frame == NULL || local_slot >= BLUEWAKE_COOP_PLAYERS ||
        channel >= BLUEWAKE_COOP_PLAYERS)
        return NULL;
    // Each PC owns its menus and game clock. Outside a remote actor callback,
    // controller zero always belongs to this PC, including a late join.
    const uint8_t owner_slot = control_admitted &&
                                       active_actor_slot < BLUEWAKE_COOP_PLAYERS
                                   ? active_actor_slot : local_slot;
    const uint8_t player_slot =
        (uint8_t)((owner_slot + channel) % BLUEWAKE_COOP_PLAYERS);
    if (owner_slot != local_slot) {
        BlueWakeCoopInput* motion_input =
            &kRemoteLinkMotionInputs[player_slot];
        if (!bluewake_coop_remote_link_motion_input(
                &frame->players[player_slot], motion_input))
            return NULL;
        return motion_input;
    }
    return &frame->players[player_slot];
}
