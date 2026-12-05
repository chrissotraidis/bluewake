// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_PROTOCOL_H
#define BLUEWAKE_COOP_PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "coop_save_progress.h"
#include "coop_input_events.h"

#define BLUEWAKE_COOP_PLAYERS 4u
#define BLUEWAKE_COOP_PROTOCOL_VERSION 141u
#define BLUEWAKE_COOP_ITEM_PROFILE 0x0101u
#define BLUEWAKE_COOP_DRC_STONE_PROFILE 0x01CCu
#define BLUEWAKE_COOP_STONE2_PROFILE 0x01CDu
#define BLUEWAKE_COOP_PLAYER_MASK 0x0Fu
#define BLUEWAKE_COOP_SIMULATOR_SLOT 0xFFu
#define BLUEWAKE_COOP_SIMULATOR_SHARDS 4u
#define BLUEWAKE_COOP_BOAT_OWNER_UNREPORTED 0xFFu
#define BLUEWAKE_COOP_ACTOR_OWNER_UNASSIGNED 0xFFu
#define BLUEWAKE_COOP_ACTOR_OWNER_SIMULATOR 0xFEu
#define BLUEWAKE_COOP_HELLO_PACKET_SIZE 106u
#define BLUEWAKE_COOP_TRANSFORM_WIRE_SIZE 43u
#define BLUEWAKE_COOP_INPUT_EVENT_BATCH_CAPACITY 1u
#define BLUEWAKE_COOP_INPUT_EVENT_WIRE_SIZE 12u
#define BLUEWAKE_COOP_INPUT_EVENT_BATCH_WIRE_SIZE (1u + BLUEWAKE_COOP_INPUT_EVENT_BATCH_CAPACITY * BLUEWAKE_COOP_INPUT_EVENT_WIRE_SIZE)
#define BLUEWAKE_COOP_INPUT_WIRE_SIZE (10u + BLUEWAKE_COOP_INPUT_EVENT_BATCH_WIRE_SIZE)
#define BLUEWAKE_COOP_PROGRESS_WIRE_SIZE (BLUEWAKE_COOP_PROGRESS_OR_BYTES + BLUEWAKE_COOP_PROGRESS_ITEM_OWNERSHIP_BYTES + BLUEWAKE_COOP_PROGRESS_COLLECT_BYTES + 3u + BLUEWAKE_COOP_PROGRESS_LETTER_REGISTERS + BLUEWAKE_COOP_PROGRESS_SHARED_EVENT_REGISTERS + BLUEWAKE_COOP_PROGRESS_ITEM_SLOTS + 4u + 2u + BLUEWAKE_COOP_PROGRESS_CAPACITY_BYTES + BLUEWAKE_COOP_PROGRESS_STAGES + 2u + (4u * 8u) + 2u + 1u + BLUEWAKE_COOP_PROGRESS_BAG_ITEMS + BLUEWAKE_COOP_PROGRESS_BAG_ITEMS + 4u + BLUEWAKE_COOP_PROGRESS_BAG_EVER_BYTES + BLUEWAKE_COOP_PROGRESS_RESOURCES + 1u + 8u + 1u + 1u + 8u + (64u * 3u * 2u) + 1u)
#define BLUEWAKE_COOP_INPUT_BASE_PACKET_SIZE (89u + BLUEWAKE_COOP_PROGRESS_WIRE_SIZE + BLUEWAKE_COOP_INPUT_EVENT_BATCH_WIRE_SIZE)
#define BLUEWAKE_COOP_INPUT_EVENT_EXTENSION_TAG_SIZE 4u
#define BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_CAPACITY 4u
#define BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_WIRE_SIZE 23u
#define BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_TAG_SIZE 4u
#define BLUEWAKE_COOP_PIG_HIT_COMMAND_CAPACITY 4u
#define BLUEWAKE_COOP_PIG_HIT_COMMAND_TAG_SIZE 4u
#define BLUEWAKE_COOP_PIG_HIT_COMMAND_WIRE_SIZE (8u + 8u + 8u + 4u + 1u + 1u + BLUEWAKE_COOP_STAGE_NAME_SIZE + 5u)
#define BLUEWAKE_COOP_SIMULATOR_PIG_HIT_ACK_BYTES (2u * BLUEWAKE_COOP_PLAYERS * 8u)
#define BLUEWAKE_COOP_FRAME_BASE_PACKET_SIZE (297u + BLUEWAKE_COOP_TRANSFORM_WIRE_SIZE + BLUEWAKE_COOP_PROGRESS_WIRE_SIZE + (BLUEWAKE_COOP_PLAYERS * BLUEWAKE_COOP_INPUT_EVENT_BATCH_WIRE_SIZE) + (2u * BLUEWAKE_COOP_PLAYERS * 8u) + (BLUEWAKE_COOP_PLAYERS * 9u) + BLUEWAKE_COOP_INPUT_EVENT_EXTENSION_TAG_SIZE + (2u * BLUEWAKE_COOP_PLAYERS) + BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_TAG_SIZE + 1u + BLUEWAKE_COOP_PIG_HIT_COMMAND_TAG_SIZE + 1u)
#define BLUEWAKE_COOP_MAX_JOINTS 126u
#define BLUEWAKE_COOP_MATRIX_WORDS 12u
#define BLUEWAKE_COOP_MATRIX_BYTES 48u
#define BLUEWAKE_COOP_WORLD_MAX_ENTITIES 256u
#define BLUEWAKE_COOP_WORLD_TOTAL_MAX_ENTITIES 1024u
// Logical actor snapshots may span bounded wire pages. The per-frame page
// size preserves the 16-bit payload ceiling; simulator polls are separately
// capped to fit their one-packet 16-bit payload.
#define BLUEWAKE_COOP_ACTOR_MAX_ENTITIES 1023u
#define BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES 165u
#define BLUEWAKE_COOP_SIMULATOR_POLL_MAX_ACTORS 347u
// A simulator sends its local actor cache plus up to three remote boats.
#define BLUEWAKE_COOP_SIMULATOR_ACTOR_MAX_ENTITIES \
    (BLUEWAKE_COOP_SIMULATOR_POLL_MAX_ACTORS - \
     (BLUEWAKE_COOP_PLAYERS - 1u))
#define BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE 188u
#define BLUEWAKE_COOP_KAMOME_TARGET_MAX_ENTITIES BLUEWAKE_COOP_ACTOR_MAX_ENTITIES
#define BLUEWAKE_COOP_KAMOME_TARGET_WIRE_SIZE 36u
#define BLUEWAKE_COOP_KAMOME_TARGET_PACKET_BASE_SIZE 18u
#define BLUEWAKE_COOP_KAMOME_TARGET_PACKET_MAX_SIZE \
    (BLUEWAKE_COOP_KAMOME_TARGET_PACKET_BASE_SIZE + \
     BLUEWAKE_COOP_KAMOME_TARGET_MAX_ENTITIES * \
         BLUEWAKE_COOP_KAMOME_TARGET_WIRE_SIZE)
#define BLUEWAKE_COOP_ACTOR_SNAPSHOT_MAX_BYTES (BLUEWAKE_COOP_ACTOR_MAX_ENTITIES * BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE)
#define BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_BYTES (BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_ENTITIES * BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE)
#define BLUEWAKE_COOP_WORLD_OBJECT_WIRE_SIZE 30u
#define BLUEWAKE_COOP_WORLD_MAX_BYTES (BLUEWAKE_COOP_WORLD_MAX_ENTITIES * BLUEWAKE_COOP_WORLD_OBJECT_WIRE_SIZE)
#define BLUEWAKE_COOP_WORLD_EVENTS_PER_TICK 8u
#define BLUEWAKE_COOP_MAX_POSE_BYTES (BLUEWAKE_COOP_PLAYERS * BLUEWAKE_COOP_MAX_JOINTS * BLUEWAKE_COOP_MATRIX_BYTES)
#define BLUEWAKE_COOP_MAX_INPUT_PACKET_SIZE (BLUEWAKE_COOP_INPUT_BASE_PACKET_SIZE + BLUEWAKE_COOP_MAX_JOINTS * BLUEWAKE_COOP_MATRIX_BYTES)
#define BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE (BLUEWAKE_COOP_FRAME_BASE_PACKET_SIZE + BLUEWAKE_COOP_MAX_POSE_BYTES + BLUEWAKE_COOP_WORLD_MAX_BYTES + BLUEWAKE_COOP_ACTOR_FRAME_PAGE_MAX_BYTES + BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_CAPACITY * BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_WIRE_SIZE + BLUEWAKE_COOP_PIG_HIT_COMMAND_CAPACITY * BLUEWAKE_COOP_PIG_HIT_COMMAND_WIRE_SIZE)
#define BLUEWAKE_COOP_READY_PACKET_SIZE 34u
#define BLUEWAKE_COOP_REJECT_PACKET_SIZE 9u
#define BLUEWAKE_COOP_STOP_PACKET_SIZE 9u
#define BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE 76u
#define BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE (54u + BLUEWAKE_COOP_SIMULATOR_PIG_HIT_ACK_BYTES)
#define BLUEWAKE_COOP_SIMULATOR_POLL_MAX_PACKET_SIZE (BLUEWAKE_COOP_SIMULATOR_POLL_BASE_PACKET_SIZE + (BLUEWAKE_COOP_SIMULATOR_POLL_MAX_ACTORS * BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE))
#define BLUEWAKE_COOP_PLAYER_ACTOR_POLL_BASE_PACKET_SIZE 18u
#define BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_ACTORS 347u
#define BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_PACKET_SIZE \
    (BLUEWAKE_COOP_PLAYER_ACTOR_POLL_BASE_PACKET_SIZE + \
     (BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_ACTORS * \
      BLUEWAKE_COOP_ACTOR_SNAPSHOT_WIRE_SIZE))
#define BLUEWAKE_COOP_MAX_CLIENT_PACKET_SIZE \
    (BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE > \
             BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_PACKET_SIZE \
         ? BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE \
         : BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_PACKET_SIZE)
#define BLUEWAKE_COOP_ACTOR_STATE_ANIMATION_FRAME 0x01u
// Profile-scoped with BOKOBLIN_ACTION; ChuChu, Armos, and Wizzrobe reuse this
// bit for mutually exclusive actor payloads in the fixed-size actor record.
#define BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ACTION 0x02u
#define BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_DEATH 0x04u
// Peahat's propeller uses a second morf controller; its frame is stored in
// the profile-scoped actor payload at bytes 128..131.
#define BLUEWAKE_COOP_ACTOR_STATE_PEAHAT_PROP_FRAME 0x08u
// Profile-scoped with Bokoblin action state; bytes 123..127 carry the active
// BCK clip, J3D loop mode, playback rate, and local morph duration.
#define BLUEWAKE_COOP_ACTOR_STATE_BOKOBLIN_ANIMATION 0x40u
#define BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ANIMATION 0x02u
#define BLUEWAKE_COOP_ACTOR_STATE_STALFOS_ACTION 0x04u
#define BLUEWAKE_COOP_ACTOR_STATE_CHUCHU_ACTION 0x02u
#define BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ACTION 0x02u
#define BLUEWAKE_COOP_ACTOR_STATE_ARMOS_ANIMATION 0x04u
#define BLUEWAKE_COOP_ACTOR_STATE_WIZZROBE_ANIMATION 0x02u
#define BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ACTION 0x02u
#define BLUEWAKE_COOP_ACTOR_STATE_PIG_ACTION 0x02u
#define BLUEWAKE_COOP_ACTOR_STATE_RAT_ACTION 0x02u
#define BLUEWAKE_COOP_ACTOR_STATE_RAT_TARGET 0x04u
#define BLUEWAKE_COOP_ACTOR_STATE_RAT_ANIMATION 0x08u
#define BLUEWAKE_COOP_ACTOR_STATE_BOMB_REST_TIME 0x02u
#define BLUEWAKE_COOP_ACTOR_STATE_BOMB_EXPLOSION_VISUAL 0x04u
#define BLUEWAKE_COOP_BOMB_VISUAL_NONE 0u
#define BLUEWAKE_COOP_BOMB_VISUAL_NORMAL 1u
#define BLUEWAKE_COOP_BOMB_VISUAL_WATER 2u
#define BLUEWAKE_COOP_ACTOR_STATE_CRAB_ACTION 0x02u
#define BLUEWAKE_COOP_PIG_BEHAVIOR_FEED_VISUAL 4u
#define BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ACTION 0x04u
#define BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ACTION 0x08u
#define BLUEWAKE_COOP_ACTOR_STATE_KAMOME 0x10u
#define BLUEWAKE_COOP_ACTOR_STATE_KAMOME_ANIMATION 0x20u
#define BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_ANIMATION 0x40u
#define BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ANIMATION 0x40u
#define BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_SHIELD_ANIMATION 0x20u
#define BLUEWAKE_COOP_ACTOR_STATE_DARKNUT_ARMOR_ANIMATION 0x10u
#define BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_PLAYBACK 0x80u
// Profile-scoped with MOBLIN_PLAYBACK; carries the native Movebox movement
// mode and path/push interpolation scalars for placed boxes.
#define BLUEWAKE_COOP_ACTOR_STATE_MOVEBOX_RUNTIME 0x80u
// SWHEAVY type-2 spring scalar and top point; profile-specific overlap with
// the KAMOME animation bit. The four float words occupy bytes 111..126.
#define BLUEWAKE_COOP_ACTOR_STATE_SWHEAVY_SPRING 0x20u
// Profile-scoped with other Moblin state flags: eye texture-animation state.
#define BLUEWAKE_COOP_ACTOR_STATE_MOBLIN_EYES 0x10u
#define BLUEWAKE_COOP_ACTOR_STATE_REDEAD_MODE 0x02u
#define BLUEWAKE_COOP_WARP_POT_PROFILE 0x0043u
#define BLUEWAKE_COOP_MOBLIN_PROFILE 0x00BDu
#define BLUEWAKE_COOP_BOKO_PROFILE 0x01D5u
#define BLUEWAKE_COOP_BOKO_TYPE_MOBLIN_SPEAR 4u
#define BLUEWAKE_COOP_BOKO_MODE_THROW 6u
#define BLUEWAKE_COOP_TBOX_PROFILE 0x0126u
#define BLUEWAKE_COOP_KARGAROC_PROFILE 0x00B6u
#define BLUEWAKE_COOP_BOKO_BABA_PROFILE 0x00D7u
#define BLUEWAKE_COOP_PEAHAT_PROFILE 0x00D2u
#define BLUEWAKE_COOP_BOKOBLIN_PROFILE 0x00BEu
#define BLUEWAKE_COOP_STALFOS_PROFILE 0x00BFu
#define BLUEWAKE_COOP_CHUCHU_PROFILE 0x00CFu
#define BLUEWAKE_COOP_KEESE_PROFILE 0x00D8u
#define BLUEWAKE_COOP_DARKNUT_PROFILE 0x00C0u
#define BLUEWAKE_COOP_ARMOS_PROFILE 0x00CCu
#define BLUEWAKE_COOP_WIZZROBE_PROFILE 0x00D1u
#define BLUEWAKE_COOP_MORTH_PROFILE 0x00CEu
#define BLUEWAKE_COOP_PIG_PROFILE 0x00DDu
#define BLUEWAKE_COOP_ESA_PROFILE 0x00DEu
#define BLUEWAKE_COOP_KAMOME_PROFILE 0x00C3u
#define BLUEWAKE_COOP_RAT_PROFILE 0x00C7u
#define BLUEWAKE_COOP_BOMB_PROFILE 0x0128u
#define BLUEWAKE_COOP_CRAB_PROFILE 0x00C9u
#define BLUEWAKE_COOP_REDEAD_PROFILE 0x00E1u
#define BLUEWAKE_COOP_MAGTAIL_PROFILE 0x00D9u
#define BLUEWAKE_COOP_GYORG_PROFILE 0x00E5u
#define BLUEWAKE_COOP_MOLGERA_PROFILE 0x00DAu
#define BLUEWAKE_COOP_MOVEBOX_PROFILE 0x002Du
#define BLUEWAKE_COOP_DISAPPEAR_PROFILE 0x0193u
// GZLE01 d_a_rd.h mode values. Only modes whose INIT path is explicitly
// permitted for replicas are accepted by the protocol.
#define BLUEWAKE_COOP_REDEAD_MODE_WAIT 0u
#define BLUEWAKE_COOP_REDEAD_MODE_DAMAGE 1u
#define BLUEWAKE_COOP_REDEAD_MODE_PARALYSIS 2u
#define BLUEWAKE_COOP_REDEAD_MODE_DEATH 3u
#define BLUEWAKE_COOP_REDEAD_MODE_MOVE 4u
#define BLUEWAKE_COOP_REDEAD_MODE_CRY 5u
#define BLUEWAKE_COOP_REDEAD_MODE_CRY_WAIT 6u
#define BLUEWAKE_COOP_REDEAD_MODE_ATTACK 7u
#define BLUEWAKE_COOP_REDEAD_MODE_RETURN 8u
#define BLUEWAKE_COOP_REDEAD_MODE_SILENT_PRAY 9u
#define BLUEWAKE_COOP_REDEAD_MODE_SW_WAIT 10u
#define BLUEWAKE_COOP_REDEAD_MODE_KANOKE 11u
#define BLUEWAKE_COOP_ARMOS_ANIMATION_BURUBURU 6u
#define BLUEWAKE_COOP_ARMOS_ANIMATION_DAMAGE 7u
#define BLUEWAKE_COOP_ARMOS_ANIMATION_DEAD1 8u
#define BLUEWAKE_COOP_ARMOS_ANIMATION_DEAD2 9u
#define BLUEWAKE_COOP_ARMOS_ANIMATION_DEAD3 10u
#define BLUEWAKE_COOP_ARMOS_ANIMATION_JUMP 11u
#define BLUEWAKE_COOP_ARMOS_ANIMATION_MAHI 12u
#define BLUEWAKE_COOP_ARMOS_ANIMATION_SLEEP 13u
#define BLUEWAKE_COOP_ARMOS_ANIMATION_START 14u
#define BLUEWAKE_COOP_ARMOS_ANIMATION_WAIT 15u
#define BLUEWAKE_COOP_DOOR10_PROFILE 0x012Eu
#define BLUEWAKE_COOP_DOOR12_PROFILE 0x012Fu
#define BLUEWAKE_COOP_KDDOOR_PROFILE 0x0132u
#define BLUEWAKE_COOP_KUI_PROFILE 0x00FCu
#define BLUEWAKE_COOP_SWPUSH_PROFILE 0x001Du
// GZLE01 fpcNm_Obj_Swheavy_e: Iron Boots switch. Type 3 can run its native
// visual/collision update from shared save state. Type 2 uses an explicit
// authoritative spring snapshot and local matrix/collision refresh.
#define BLUEWAKE_COOP_SWHEAVY_PROFILE 0x001Eu
// BlueWake runtime alias for d_a_ship, not the retail GZLE01 enum value:
// retail SHIP is 0x00A7 and AGB is 0x01B5. In this translated build the SHIP
// table entry resolves to a short DOL stub, so host_activate_ship_profile()
// repairs the 0x01B5 slot to use d_a_ship's REL lifecycle methods. Keep this
// protocol identity paired with that runtime repair and its actor-factory hook.
#define BLUEWAKE_COOP_SHIP_PROFILE 0x01B5u
// GZLE01 d_a_item::create's ITEM actor profile. Kept distinct from the
// lifecycle header's enum spelling so both protocol and lifecycle APIs can
// be included together without a macro collision.
#define BLUEWAKE_COOP_ITEM_ACTOR_PROFILE 0x0101u
#define BLUEWAKE_COOP_PLAYER_PROFILE 0x00A9u
#define BLUEWAKE_COOP_CARRY_CAP_POWER_BRACELET_OWNED 0x01u
#define BLUEWAKE_COOP_CARRY_CAP_POWER_BRACELET_EQUIPPED 0x02u
#define BLUEWAKE_COOP_CARRY_CAP_MASK 0x03u

typedef enum BlueWakeCoopDoorLockState {
    // Unknown is also required for non-key door types. This snapshot does not
    // include the global save-switch state that persists a retail unlock.
    BLUEWAKE_COOP_DOOR_LOCK_UNKNOWN = 0u,
    BLUEWAKE_COOP_DOOR_LOCK_LOCKED = 1u,
    BLUEWAKE_COOP_DOOR_LOCK_UNLOCKED = 2u,
} BlueWakeCoopDoorLockState;

bool bluewake_coop_door_type_is_keyed(uint16_t profile_name,
                                      uint32_t parameters);
bool bluewake_coop_door_profile_supported(uint16_t profile_name);
bool bluewake_coop_door_key_spend_count(uint16_t profile_name,
                                        uint32_t parameters,
                                        uint8_t* spend_count_out);
bool bluewake_coop_redead_mode_valid(uint8_t mode);
bool bluewake_coop_pig_mode_valid(int16_t mode);
bool bluewake_coop_pig_carry_mode_valid(int16_t mode);
bool bluewake_coop_pig_swim_mode_valid(int16_t mode);
bool bluewake_coop_pig_combat_mode_valid(int16_t mode);

typedef struct BlueWakeCoopInput {
    uint16_t buttons;
    int8_t stick_x;
    int8_t stick_y;
    int8_t substick_x;
    int8_t substick_y;
    uint8_t trigger_left;
    uint8_t trigger_right;
    uint8_t analog_a;
    uint8_t analog_b;
    // The 64-event local queue is sent one edge per snapshot/ack cycle to keep
    // worst-case actor+pose frames within the 16-bit packet limit. When full,
    // the source queue refuses new transitions instead of overwriting them.
    // The ordinary buttons mask above remains the current held state; wire
    // edge records carry only sequence, pressed, and released masks.
    uint8_t event_count;
    BlueWakeCoopInputEvent events[BLUEWAKE_COOP_INPUT_EVENT_CAPACITY];
} BlueWakeCoopInput;

// Remote Link replicas receive movement/camera axes only; action buttons,
// analog actions, triggers, and queued edges remain exclusive to the owner.
bool bluewake_coop_remote_link_motion_input(
    const BlueWakeCoopInput* owner_input, BlueWakeCoopInput* remote_input);

// Finite guest IEEE-754 float bit patterns are relayed unchanged; yaw is in
// the game's s16 angle units. Inactive means Link is not currently in a stage.
typedef struct BlueWakeCoopTransform {
    uint32_t position_bits[3];
    // Actor velocity is part of shared motion state, not just render pose.
    uint32_t speed_bits[3];
    uint32_t speed_f_bits;
    int16_t yaw;
    int16_t shape_yaw;
    int8_t room;
    uint8_t active;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    // Sea-space eligibility marker derived from GrpSoundId and Link's grounded,
    // swimming, and aboard-ship state. The sea's room zero is open water.
    uint8_t sea_floor_group;
} BlueWakeCoopTransform;

// Row-major 3x4 joint matrices as finite guest IEEE-754 bit patterns.
// Variable counts keep ordinary frames compact; the wire format caps this at 128.
typedef struct BlueWakeCoopPose {
    uint16_t joint_count;
    uint32_t matrices[BLUEWAKE_COOP_MAX_JOINTS][BLUEWAKE_COOP_MATRIX_WORDS];
} BlueWakeCoopPose;

typedef struct BlueWakeCoopHello {
    uint8_t slot;
    // Simulators use one authenticated connection per scene shard. Players
    // must set this to zero; simulator shard zero is the backward-default role.
    uint8_t simulator_shard;
    uint8_t session_token[16];
    uint8_t game_build_id[32];
    uint8_t starting_save_id[32];
    // Stable per-install player identity used only to bind pending player
    // authorizations across a reconnect. Simulators must leave it zero.
    uint8_t player_identity[16];
} BlueWakeCoopHello;

typedef struct BlueWakeCoopWorldObject {
    uint64_t entity_id;
    uint32_t revision;
    uint32_t value;
    uint8_t kind;
    int8_t room;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    // Server-only TBOX source identity and one-shot reward receipt state.
    // These are intentionally omitted from the fixed-size world snapshot.
    uint32_t source_parameters;
    bool tbox_small_key_receipt_committed;
    uint64_t tbox_dungeon_item_baseline_sequence;
    uint8_t tbox_dungeon_item_baseline_save_slot;
    bool tbox_dungeon_item_baseline_valid;
    bool tbox_dungeon_item_receipt_pending;
    bool tbox_dungeon_item_receipt_committed;
    // TBOX heart-reward receipt state is server-only. The claimant's
    // post-award callback is followed by a fresh exact maximum-health delta.
    uint64_t tbox_heart_baseline_sequence;
    uint16_t tbox_heart_baseline_maximum_health;
    uint8_t tbox_heart_item_number;
    bool tbox_heart_baseline_valid;
    bool tbox_heart_receipt_pending;
    bool tbox_heart_receipt_committed;
    // Generic exact TBOX receipts are limited to known setItem/setCollect
    // mappings. The post-award callback starts a pending receipt; a newer
    // claimant progress sample must prove the mapped state transition.
    uint64_t tbox_exact_baseline_sequence;
    uint8_t tbox_exact_item_number;
    uint8_t tbox_exact_flag_byte;
    uint8_t tbox_exact_flag_mask;
    uint8_t tbox_exact_kind;
    uint8_t tbox_exact_baseline_item_slot;
    uint8_t tbox_exact_baseline_count;
    uint8_t tbox_exact_baseline_bottle_slots[4];
    bool tbox_exact_baseline_valid;
    bool tbox_exact_receipt_pending;
    bool tbox_exact_receipt_committed;
    // Set only after the exact placed pickup's reward-dispatch callback has
    // returned. Green rupees use this to prove the synchronous itemGetExecute
    // reward ran; Heart Piece/Container pickups use it to avoid publishing a
    // claim when itemGetExecute merely started their get-demo sequence.
    bool pickup_award_receipt_committed;
    // Server-only per-player occupancy for momentary pressure switches.
    // The wire value remains the derived pressed boolean.
    uint8_t transient_switch_holder_mask;
} BlueWakeCoopWorldObject;

// Persistent world-object kinds shared by game runtimes. Values are part of
// the wire protocol; add new kinds without renumbering existing ones.
enum {
    BLUEWAKE_COOP_WORLD_TBOX_OPEN = 1u,
    BLUEWAKE_COOP_WORLD_MUTABLE_STATE = 2u,
    // A collectible pickup is first reserved by one claimant, then changed to
    // PICKUP_CLAIM after that game's itemGetExecute returns. For Small Keys,
    // the server still requires a newer key-count progress receipt before it
    // commits the claim; itemGetExecute itself only starts the get-demo flow.
    // Both values carry the 8-bit game item number plus claimant slot + 1 in
    // bits 8..15 in authoritative snapshots.
    BLUEWAKE_COOP_WORLD_PICKUP_RESERVED = 3u,
    BLUEWAKE_COOP_WORLD_PICKUP_CLAIM = 4u,
    // A placed locked-door actor has been unlocked. The server validates the
    // live Door10/Door12 actor. value records key stage/spend count, while
    // source_parameters carries its authenticated room-switch identity.
    BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED = 5u,
    // A claimant-bound receipt emitted only after the chest's Demo_Item
    // get-demo synchronously dispatches the Small Key award. This is an
    // event against an existing TBOX_OPEN object, not a new world object.
    BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT = 6u,
    // A live, momentary SWPUSH type-1 state. value is 0 (release) or 1
    // (pressed); server state combines independent player holder bits.
    BLUEWAKE_COOP_WORLD_TRANSIENT_SWITCH = 7u,
    // A placed Heart Piece/Container, dungeon Map/Compass/Boss Key callback
    // returned. This is a receipt against the claimant's existing reservation.
    BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT = 8u,
    // A claimant-bound receipt emitted after a chest awards a dungeon item.
    // Save ownership itself is shared through the stage progress OR.
    BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT = 9u,
    // A claimant-bound TBOX heart-reward receipt awaiting a fresh sample that
    // proves its exact maximum-health award.
    BLUEWAKE_COOP_WORLD_TBOX_HEART_RECEIPT = 10u,
    // Claimant-bound post-award receipt for a strictly mapped inventory slot
    // or monotonic progression flag, followed by a newer progress sample.
    BLUEWAKE_COOP_WORLD_TBOX_EXACT_RECEIPT = 12u,
    // Absolute persistent toggle result for a placed SWHEAVY type-2 actor.
    // value is 0 (off) or 1 (on); source_parameters carries its actor params.
    BLUEWAKE_COOP_WORLD_SWHEAVY_TOGGLE = 11u,
    // Transient, client-originated hit claim against a live placed pig.
    // entity_id is the pig ID; observed_revision is the pig snapshot revision;
    // source_parameters carries the authenticated attacker's player slot + 1.
    // value is reserved and must remain zero: this observation is authenticated
    // and deduplicated separately from persistent world-object state, but it
    // is not itself a damage command or damage authority.
    BLUEWAKE_COOP_WORLD_PIG_HIT = 13u,
    // Post-hit result observation. value packs health-before, health-after,
    // pig behavior-after, and pig mode-after into successive low-to-high bytes.
    BLUEWAKE_COOP_WORLD_PIG_HIT_RESULT = 14u,
    // Atomic absolute state for one placed Movebox path node. value bit 0 is
    // switch1, bit 1 is switch2, and bit 2 says whether switch2 is configured.
    // source_parameters and entity_id bind it to the exact placed actor.
    BLUEWAKE_COOP_WORLD_MOVEBOX_PATH_NODE = 15u,
    // Beedle membership-point award. entity_id is the durable per-player
    // operation ID, value is a positive delta; it never creates a world row.
    BLUEWAKE_COOP_WORLD_BEEDLE_POINT_AWARD = 16u,
    // Beedle buy/sell request. entity_id is the durable per-player operation
    // ID; value packs item ID, quantity, and (for sales) per-item rupee value;
    // source_parameters packs message ID and total rupee amount.
    // award_before_rupees is the local pre-trade wallet snapshot. It never
    // creates a world row.
    BLUEWAKE_COOP_WORLD_BEEDLE_TRADE = 17u,
    // Authenticated bomb use transaction. entity_id is the caller's durable
    // operation ID. RESERVE binds award_before_sequence/resources[1] to the
    // latest accepted player sample. FINISH uses value=1 for commit and 0 for
    // cancel; after_sequence/resources[1] carry the post-factory sample.
    BLUEWAKE_COOP_WORLD_BOMB_RESERVE = 18u,
    BLUEWAKE_COOP_WORLD_BOMB_FINISH = 19u,
    // Beedle reservation and terminal result share the durable operation ID
    // used by the client outbox. Reserve carries the trade request fields;
    // finish carries value=1 for commit or 0 for cancel, repeats the before
    // wallet, and supplies the expected after wallet on commit.
    BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_RESERVE = 20u,
    BLUEWAKE_COOP_WORLD_BEEDLE_TRADE_FINISH = 21u,
};

#define BLUEWAKE_COOP_BEEDLE_TRADE_VALUE(item_id, quantity) \
    (((uint32_t)(item_id) & 0xFFu) | (((uint32_t)(quantity) & 0xFFu) << 8u))
#define BLUEWAKE_COOP_BEEDLE_TRADE_VALUE_WITH_UNIT_PRICE( \
    item_id, quantity, unit_price) \
    (BLUEWAKE_COOP_BEEDLE_TRADE_VALUE(item_id, quantity) | \
     (((uint32_t)(unit_price) & 0xFFFFu) << 16u))
#define BLUEWAKE_COOP_BEEDLE_TRADE_ITEM(value) ((uint8_t)((value) & 0xFFu))
#define BLUEWAKE_COOP_BEEDLE_TRADE_QUANTITY(value) \
    ((uint8_t)(((value) >> 8u) & 0xFFu))
#define BLUEWAKE_COOP_BEEDLE_TRADE_UNIT_PRICE(value) \
    ((uint16_t)(((value) >> 16u) & 0xFFFFu))
#define BLUEWAKE_COOP_BEEDLE_TRADE_MESSAGE(source) \
    ((uint16_t)(((source) >> 16u) & 0xFFFFu))
#define BLUEWAKE_COOP_BEEDLE_TRADE_RUPEES(source) \
    ((uint16_t)((source) & 0xFFFFu))
#define BLUEWAKE_COOP_BEEDLE_TRADE_SOURCE(message, rupees) \
    ((((uint32_t)(message) & 0xFFFFu) << 16u) | \
     ((uint32_t)(rupees) & 0xFFFFu))

bool bluewake_coop_beedle_trade_message_valid(uint16_t message_id);
bool bluewake_coop_beedle_trade_message_is_sale(uint16_t message_id);
// Resolve a confirmed sale dialogue to the exact retail spoil-bag item ID.
// Returns false for non-sale messages or an unknown sale message.
bool bluewake_coop_beedle_sale_item(uint16_t message_id,
                                    uint8_t* item_id_out);

#define BLUEWAKE_COOP_MOVEBOX_PATH_PACK(switch1, switch2, has_switch2) \
    (((uint32_t)(switch1) & 1u) | (((uint32_t)(switch2) & 1u) << 1u) | \
     ((has_switch2) ? 4u : 0u))
#define BLUEWAKE_COOP_MOVEBOX_PATH_SWITCH1(value) ((uint8_t)((value) & 1u))
#define BLUEWAKE_COOP_MOVEBOX_PATH_SWITCH2(value) ((uint8_t)(((value) >> 1u) & 1u))
#define BLUEWAKE_COOP_MOVEBOX_PATH_HAS_SWITCH2(value) (((value) & 4u) != 0u)
// Build the atomic absolute pair from one retail switch callback and the
// already-known state of its peer bit. The callback's bit always wins.
bool bluewake_coop_movebox_path_value_from_callback(
    uint8_t switch1, uint8_t switch2, bool has_switch2,
    uint8_t callback_switch, bool callback_pressed, bool peer_value,
    uint32_t* value_out);

#define BLUEWAKE_COOP_PIG_HIT_RESULT_PACK(health_before, health_after, behavior_after, mode_after) \
    (((uint32_t)(health_before) & 0xFFu) | (((uint32_t)(health_after) & 0xFFu) << 8) | \
     (((uint32_t)(behavior_after) & 0xFFu) << 16) | (((uint32_t)(mode_after) & 0xFFu) << 24))
#define BLUEWAKE_COOP_PIG_HIT_RESULT_HEALTH_BEFORE(value) ((uint8_t)((value) & 0xFFu))
#define BLUEWAKE_COOP_PIG_HIT_RESULT_HEALTH_AFTER(value) ((uint8_t)(((value) >> 8) & 0xFFu))
#define BLUEWAKE_COOP_PIG_HIT_RESULT_BEHAVIOR_AFTER(value) ((uint8_t)(((value) >> 16) & 0xFFu))
#define BLUEWAKE_COOP_PIG_HIT_RESULT_MODE_AFTER(value) ((uint8_t)(((value) >> 24) & 0xFFu))

// A TBOX/pickup proposal carries the 8-bit game item number. The authoritative
// snapshot adds (claimant slot + 1) in bits 8..15; zero means unclaimed.
#define BLUEWAKE_COOP_TBOX_ITEM_VALUE(value) ((uint8_t)((value) & 0xFFu))
#define BLUEWAKE_COOP_TBOX_CLAIMANT_SLOT(value) \
    ((uint8_t)(((value) >> 8) - 1u))
#define BLUEWAKE_COOP_TBOX_CLAIMANT_ENCODE(slot) \
    (((uint32_t)(slot) + 1u) << 8)
#define BLUEWAKE_COOP_PICKUP_ITEM_VALUE(value) ((uint8_t)((value) & 0xFFu))
#define BLUEWAKE_COOP_PICKUP_CLAIMANT_SLOT(value) \
    ((uint8_t)(((value) >> 8) - 1u))
#define BLUEWAKE_COOP_PICKUP_CLAIMANT_ENCODE(slot) \
    (((uint32_t)(slot) + 1u) << 8)
#define BLUEWAKE_COOP_DOOR_KEY_STAGE(value) ((uint8_t)((value) & 0x0Fu))
#define BLUEWAKE_COOP_DOOR_KEY_SPEND_COUNT(value) \
    ((uint8_t)(((value) >> 4) & 0x0Fu))
#define BLUEWAKE_COOP_DOOR_EVENT_VALUE(stage, spend_count) \
    (((uint32_t)(stage) & 0x0Fu) | (((uint32_t)(spend_count) & 0x0Fu) << 4))
// Door world objects carry enough switch identity for peers that are in a
// different room and have no local copy of the door actor. source_parameters
// uses a validity bit, the placed switch ID, and its save-switch room.
#define BLUEWAKE_COOP_DOOR_SWITCH_METADATA_VALID 0x4000u
#define BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(switch_id, switch_room) \
    (BLUEWAKE_COOP_DOOR_SWITCH_METADATA_VALID | \
     ((uint32_t)(switch_room) & 0x3Fu) << 8u | \
     ((uint32_t)(switch_id) & 0xFFu))
#define BLUEWAKE_COOP_DOOR_SWITCH_METADATA_VALID_VALUE(value) \
    ((((uint32_t)(value) & BLUEWAKE_COOP_DOOR_SWITCH_METADATA_VALID) != 0u) && \
     (((uint32_t)(value) & ~0x7FFFu) == 0u) && \
     (((uint32_t)(value) & 0xFFu) < 0xF0u))
#define BLUEWAKE_COOP_DOOR_SWITCH_ID(value) ((uint8_t)((value) & 0xFFu))
#define BLUEWAKE_COOP_DOOR_SWITCH_ROOM(value) \
    ((uint8_t)(((value) >> 8u) & 0x3Fu))

// Portable subset of fopAc_ac_c. This is explicitly serialized; never send
// guest pointers or raw actor memory. actor_id comes from a stage placement's
// stable setID or a unique runtime creation signature, never the
// process-local actor ID. Runtime signatures are experimental and ambiguous
// duplicates are excluded on each process. For nonzero actor IDs, active == 0
// is an authoritative deletion tombstone. The special zero-ID/inactive record
// is a simulator scene-scope reset marker; it clears that shard's stale active
// cache without telling clients that actors in the prior scene died. Both are
// distinct from an omitted snapshot.
typedef struct BlueWakeCoopActorSnapshot {
    uint64_t actor_id;
    uint32_t revision;
    uint16_t profile_name;
    uint32_t parameters;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    int8_t room;
    uint8_t active;
    uint32_t position_bits[3];
    uint32_t speed_bits[3];
    int16_t current_angles[3];
    int16_t shape_angles[3];
    // GZLE01 fopAc_ac_c base fields at 0x284/0x285.
    int8_t max_health;
    int8_t health;
    // fopAcM_createDisappear copies the defeated actor's itemTableIdx into
    // the short-lived DISAPPEAR actor. The owning simulator alone executes
    // its timer and creates the reward; replicas need this value on the actor
    // so their native creation path has the same drop context.
    uint32_t disappear_item_table_idx;
    // fopAcM_create inputs needed to recreate an actor on another process.
    // These remain explicit values; parent process IDs and guest pointers are
    // never serialized. parent_is_root is false until parent ID mapping exists.
    uint32_t spawn_position_bits[3];
    int16_t spawn_angles[3];
    uint32_t scale_bits[3];
    int8_t argument;
    uint8_t parent_is_root;
    int8_t spawn_room;
    uint8_t runtime_created;
    // Simulator-assigned sequence among actors with the same runtime
    // creation signature. Zero is valid for the first instance.
    uint16_t runtime_spawn_ordinal;
    // Nonzero only while this connection awaits the server's authoritative
    // ordinal grant for this exact factory-created root actor.
    uint32_t runtime_birth_token;
    // fopAc_ac_c::speedF; alongside xyz velocity this is needed by actors
    // whose movement logic consumes forward speed independently.
    uint32_t speed_f_bits;
    // Optional actor-specific scalar state. Only the frame value is sent;
    // renderer/animation pointers always remain process-local.
    uint8_t state_flags;
    uint32_t animation_frame_bits;
    // GZLE01 bk_class::dr plain scalar state; process-local pointers are not
    // serialized. The action words are profile-scoped and reused by Darknut
    // and ChuChu because those profiles are mutually exclusive. These Bokoblin
    // fields are meaningful only for the Bokoblin profile and action flag.
    int16_t bokoblin_mode;
    int16_t bokoblin_action;
    uint16_t bokoblin_animation_clip;
    uint8_t bokoblin_animation_loop_mode;
    int8_t bokoblin_animation_speed_q4_4;
    uint8_t bokoblin_animation_morph_frames;
    // GZLE01 c_damagereaction::mInvincibleTimer for Bokoblins, at actor
    // +0x83E. Nonnegative signed-16-bit countdown in fixed wire bytes 128..129.
    int16_t bokoblin_invincible_timer;
    // Death-only c_damagereaction scalars, valid only with the death flag
    // and canonical health==0. Captured from GZLE01 bk_class::dr.
    uint16_t bokoblin_death_reaction_state; // dr.m488: 1=fall, 2=settled
    int16_t bokoblin_death_yaw;
    int16_t bokoblin_death_joint_angle;
    uint32_t bokoblin_death_knockback_bits; // dr.m478 float
    uint32_t bokoblin_death_joint_phase;
    int16_t bokoblin_death_joint_random[4]; // dr.m4A8..dr.m4AE
    // ChuChu d_a_cc::mCurrAction/m2F5 (GZLE01 offsets +0x2F4/+0x2F5).
    // The state flag aliases BOKOBLIN_ACTION and wire words are profile-scoped.
    uint8_t chuchu_current_action;
    uint8_t chuchu_state;
    // ChuChu secondary morf (m2BC) playback frame, only during death state
    // 0x35; bytes 128..131 are profile-scoped and hold this float bit pattern.
    uint32_t chuchu_death_animation_frame_bits;
    uint8_t chuchu_death_animation_frame_valid;
    // Peahat propeller morf frame; valid only for Peahat with the dedicated
    // state flag. Reuses the existing profile-scoped bytes 128..131.
    uint32_t peahat_propeller_frame_bits;
    // Bounded d_a_kb pig state; the action flag aliases other profile-scoped
    // action flags. pig_behavior is 0=roam, 1=carried, 2=swim, 3=combat.
    // A carried pig names its carrier as player number 1..4; zero means not
    // carried. Combat snapshots replicate the server's bounded attack substate.
    int16_t pig_mode;
    int16_t pig_target_yaw;
    // GZLE01 d_a_nz actor behavior selector/substate at +0x2BC/+0x2BD.
    // These fields project authoritative visual state; clients do not run
    // rat AI or local bomb/object interactions for remote rat actors.
    uint8_t rat_behavior_mode;
    uint8_t rat_behavior_substate;
    // Active d_a_nz::anm_init request. Morph and speed retain their exact
    // GZLE01 float bits; the remote client substitutes the no-sound sentinel.
    uint16_t rat_animation_clip;
    uint8_t rat_animation_loop_mode;
    uint32_t rat_animation_morph_bits;
    uint32_t rat_animation_speed_bits;
    // Rat +0x2C4 is a local fpc process ID for the BOMB spawned by its
    // bomb-catch routine. Only the stable co-op actor identity is serialized.
    uint64_t rat_target_actor_id;
    // daBomb_c::mRestTime at GZLE01 actor +0x6FC. The native draw path uses
    // this countdown to select the bomb fuse animation frame. Replicas write
    // this presentation scalar while their gameplay Execute remains skipped.
    int16_t bomb_rest_time;
    // One-shot result observed at the authority's exact retail visual branch:
    // normal particles or the water pillar. Never represents bomb gameplay.
    uint8_t bomb_explosion_visual_kind;
    // GZLE01 d_a_kn movement mode/flags and m2CC vertical model offset.
    // Remote crab AI is skipped; these values project the authoritative
    // burrow/water presentation alongside the actor transform and morf frame.
    uint8_t crab_movement_mode;
    uint8_t crab_water_state;
    uint8_t crab_burrow_state;
    uint8_t crab_state;
    uint32_t crab_vertical_offset_bits;
    uint16_t crab_animation_clip;
    int8_t crab_animation_speed_q4_4;
    // d_a_kn countdowns at +0x2C2..+0x2C8 and turn target/step at
    // +0x2D0/+0x2D2. Remote crab AI is skipped, so these must follow the
    // authoritative crab rather than remain at each client's spawn values.
    int16_t crab_timers[4];
    int16_t crab_target_yaw;
    int16_t crab_turn_step;
    // Combat-only presentation state from kb_class::m44C and m4B0.
    // m44C is the hurt/anger color-oscillation phase; the blend is Q8.8 in
    // [0, 256], derived from the finite m4B0 float in [0, 1].
    int16_t pig_combat_flash_phase;
    uint16_t pig_combat_flash_blend_q8_8;
    // GZLE01 kb_class::m426[0] normal_move countdown for modes 0..5. Mode 6
    // does not use this element and must carry zero here.
    int16_t pig_wander_timer;
    // Swimming outer state (m41E == 2) is a distinct payload. The 16-bit
    // m436 bob phase, m426[6] ambient timer, and m440 surface state are
    // replicated only for this state.
    uint8_t pig_behavior;
    uint8_t pig_carrier_player;
    // GZLE01 kb_class::m4F4.x/z model tilt. draw_SUB applies these in all pig
    // modes; the historic field names remain for wire/source compatibility.
    int16_t pig_carry_tilt_x;
    int16_t pig_carry_tilt_z;
    int16_t pig_swim_phase;
    int16_t pig_swim_timer;
    uint8_t pig_swim_surface_state;
    // Optional pig carry/swim/combat anm_init scalars. Clip IDs remain indices into
    // each process's local Kb resource; no animation pointers cross the wire.
    uint16_t pig_swim_animation_clip;
    uint8_t pig_swim_animation_loop_mode;
    int8_t pig_swim_animation_speed_q4_4;
    uint8_t pig_swim_animation_morph_frames;
    int16_t pig_swim_animation_aux_clip;
    uint8_t pig_swim_animation_valid;
    // Pig target sidecar is profile/state scoped: roaming destination for
    // normal_move, or Link-local attachment position/yaw while carried.
    uint8_t pig_target_valid;
    uint32_t pig_target_position_bits[3];
    // A carried pig's Link-local pose is valid only with the exact carrier
    // transform sample used to derive it. This paired sample prevents clients
    // from composing the offset with a newer/different Link frame.
    uint64_t pig_carrier_sample_id;
    uint32_t pig_carrier_position_bits[3];
    int16_t pig_carrier_shape_yaw;
    // Optional identity-keyed ESA bait relationship. This contains only the
    // stable co-op actor ID; the local ESA process ID is never serialized.
    uint64_t pig_feed_bait_actor_id;
    // AM2 action/mode/branch and resource animation index. The animation
    // frame remains in animation_frame_bits; guest pointers never cross wire.
    uint8_t armos_action;
    uint8_t armos_mode;
    uint8_t armos_state;
    uint16_t armos_animation_clip;
    uint8_t armos_animation_loop_mode;
    int8_t armos_animation_speed_q4_4;
    uint8_t armos_animation_morph_frames;
    // Wizzrobe's active anm_init request. The 0x02 state bit and bytes
    // 123..127 are profile-scoped with other actor payloads.
    uint16_t wizzrobe_animation_clip;
    uint8_t wizzrobe_animation_loop_mode;
    int8_t wizzrobe_animation_speed_q4_4;
    uint8_t wizzrobe_animation_morph_frames;
    // ReDead d_a_rd::mMode (+0x2AC), valid only for the ReDead profile and
    // replicated by invoking modeProc(PROC_INIT, mode) on a replica.
    uint8_t redead_mode;
    // Moblin damagereaction::mMode/mAction, meaningful only with the flag.
    int16_t moblin_mode;
    int16_t moblin_action;
    // GZLE01 mo2_class::mDamageReaction.mInvincibleTimer at actor +0xAE2.
    // Nonnegative signed-16 countdown, carried in the Moblin action payload.
    int16_t moblin_invincible_timer;
    // Darknut damagereaction::mMode/mAction, meaningful only with the flag;
    // the wire reuses the Bokoblin's 4-byte action slot.
    int16_t darknut_mode;
    int16_t darknut_action;
    // Darknut body animation request captured from d_a_tn::anm_init. The
    // sound resource is omitted so replicas do not replay local cues.
    uint16_t darknut_animation_clip;
    uint8_t darknut_animation_loop_mode;
    int8_t darknut_animation_speed_q4_4;
    uint8_t darknut_animation_morph_frames;
    // Shield and armor use separate McaMorf objects in d_a_tn. These two
    // profile-scoped records occupy the otherwise-unused Darknut extension.
    uint16_t darknut_shield_animation_clip;
    uint8_t darknut_shield_animation_loop_mode;
    int8_t darknut_shield_animation_speed_q4_4;
    uint8_t darknut_shield_animation_morph_frames;
    uint16_t darknut_armor_animation_clip;
    uint8_t darknut_armor_animation_loop_mode;
    int8_t darknut_armor_animation_speed_q4_4;
    uint8_t darknut_armor_animation_morph_frames;
    // Proven only by the exact GZLE01 dSv_info_c::onSwitch call reached from
    // Stalfos' terminal death branch. It is bound to this placed root actor.
    uint8_t stalfos_death_switch_proof;
    uint8_t stalfos_death_switch_id;
    uint8_t stalfos_death_switch_room;
    // KAMOME (ordinary seagull) animation metadata from anm_init. The clip
    // and sound IDs are stable resource indices; no process-local pointers
    // cross the wire. Playback speed is signed Q4.4 and morph duration is
    // quantized to whole frames. Root KAMOME action/move state is carried in
    // a separate profile-scoped action payload.
    uint16_t kamome_animation_clip;
    uint8_t kamome_animation_loop_mode;
    int8_t kamome_animation_speed_q4_4;
    uint8_t kamome_animation_morph_frames;
    uint8_t kamome_sound_animation;
    int16_t kamome_joint_rotations[2];
    // GZLE01 d_a_kamome target joint angles at +0x2B0/+0x2B2. Root KAMOME
    // actions reuse profile-scoped bytes in the fixed record; parented actors
    // use the appended KAMOME action extension so their parent identity stays
    // intact.
    int16_t kamome_joint_target_rotations[2];
    // GZLE01 d_a_kamome fields at +0x2A8/+0x2A9. The action bit gates the
    // profile-specific KAMOME action payload in the wire record/extension.
    uint8_t kamome_anim_state;
    int8_t kamome_move_state;
    // Moblin's active setAnm request, captured from d_a_mo2::anm_init. The
    // sound resource is intentionally omitted so replicas don't replay voice
    // cues independently; clients initialize the same clip without a sound.
    uint16_t moblin_animation_clip;
    uint8_t moblin_animation_loop_mode;
    int8_t moblin_animation_speed_q4_4;
    uint8_t moblin_animation_morph_frames;
    // Moblin's bounded eye-blink sequence; the BTP object/resource remains
    // process-local and is initialized from the retail eye animation locally.
    uint8_t moblin_eye_frame;
    uint8_t moblin_eye_active;
    uint8_t moblin_eye_max_frame;
    uint8_t moblin_eye_timer;
    // Stable network identity of this actor's parent (never its local process
    // ID). Zero means the actor is a root or the parent is not yet resolved.
    uint64_t parent_actor_id;
    // For the Red Lions, zero means unassigned; 1..4 is the owning player
    // slot plus one. Other profiles must leave this zero. The wire byte is
    // profile-scoped so this doesn't enlarge actor snapshots.
    uint8_t owner_player;
    // daShip_c model-joint inputs from GZLE01 offsets +0x364/+0x366.
    // These profile-specific values occupy the ship fields in the fixed
    // 188-byte actor record.
    int16_t ship_sail_angle;
    int16_t ship_steering_angle;
    // daShip_c head-joint callback inputs at GZLE01 +0x3A0/+0x3A2.
    int16_t ship_head_angle_3a0;
    int16_t ship_head_angle_3a2;
    // daShip_c native movement/display state (GZLE01): state flags at +0x358,
    // current/next mode and active part at +0x34C..+0x34E, and target speed at
    // +0x3E0. The ship is always a root actor, so these profile-specific values
    // reuse its otherwise-empty parent/moblin payload bytes on the wire.
    uint32_t ship_state_flags;
    uint32_t ship_target_speed_bits;
    uint8_t ship_mode;
    uint8_t ship_next_mode;
    uint8_t ship_part;
    // daShip_c::attention_info ACTION_SHIP bit (0x80), captured by the owner
    // for transport only. Meaningful only for the ship profile; reuses its
    // reserved byte in the fixed 128-byte actor record.
    uint8_t ship_attention_flags;
    // Physical actor carry relationship. Zero means loose/released; 1..4 is
    // the player carrying this active actor. Held actors are rooted locally;
    // this stable slot metadata replaces process-local parenting.
    uint8_t carrier_player;
    // Host-sampled Link capability at the time of a physical carry claim.
    // Meaningful only for heavy DRC stones and Stone2. Ownership is checked
    // against server-observed save progress; equipped state mirrors retail's
    // selected Power Bracelet equipment slot.
    uint8_t carry_capability_flags;
    // Latched by the relay after a generic ITEM has been physically carried.
    // Released props remain distinct from collectible ITEM actors so clients
    // do not run synthetic reward-pickup logic on them.
    uint8_t carry_prop;
    // Retail daItemBase_c::mDrawFlags bit 0 controls show/hide. Replicate
    // only this visual bit for generic ITEM props; bits 1 and 2 are local
    // dead/load-error state and must never be copied between clients.
    uint8_t carry_draw_visible;
    uint8_t carry_draw_visible_valid;
    // Link-local pose for a carried actor. Clients compose this with the
    // carrier's newest transform so delayed actor polls do not leave props
    // floating at an old world position. Bits are finite IEEE-754 values.
    uint32_t carrier_offset_position_bits[3];
    int16_t carrier_offset_yaw;
    uint8_t carrier_offset_valid;
    // daObjMovebox::Act_c placed-actor runtime scalars from GZLE01. Pointers,
    // model state, and collision objects remain local to each game process.
    uint8_t movebox_mode;
    int16_t movebox_afloat_phase;
    int32_t movebox_path_x;
    int32_t movebox_path_z;
    uint32_t movebox_walk_rate_bits;
    int32_t movebox_walk_direction;
    int16_t movebox_walk_frames;
    int16_t movebox_land_delay;
    // SWHEAVY type-2 remote spring state: actor m328 and cXyz mTopPos.
    // Each field is carried as IEEE-754 bits; guest pointers never cross wire.
    uint32_t swheavy_m328_bits;
    uint32_t swheavy_top_pos_bits[3];
    // Snapshot of the actor-local key-lock component. It is meaningful only
    // for keyed Door10/Door12 placements; it does not prove the global event
    // switch used by retail logic has or has not been set.
    uint8_t door_lock_state;
    // Runtime-only sidecar state. It is deliberately excluded from the fixed
    // actor record and transported in a bounded Kamome-target packet.
    uint8_t kamome_target_valid;
    uint32_t kamome_target_position_bits[3];
    // GZLE01 d_a_kamome::mVelocityFwdTarget (+0x2CC), carried in the
    // identity-keyed sidecar as finite IEEE-754 bits for flight pacing.
    uint8_t kamome_forward_target_valid;
    uint32_t kamome_forward_target_bits;
    // ACTR placement identity for root placed KAMOME. Zero for runtime-born,
    // parented, and non-KAMOME actors; shares the profile-scoped wire word at
    // bytes 134..135 with pig animation's auxiliary clip.
    uint16_t placement_set_id;
    // Server-arbitrated simulation authority. owner_slot is zero-based or
    // ACTOR_OWNER_UNASSIGNED; the epoch changes whenever ownership is handed
    // off so stale snapshots from a prior owner can be rejected.
    uint8_t owner_slot;
    uint32_t ownership_epoch;
} BlueWakeCoopActorSnapshot;

typedef enum BlueWakeCoopRuntimeBirthGrantStatus {
    BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_ACCEPTED = 1,
    BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_REJECTED = 2,
} BlueWakeCoopRuntimeBirthGrantStatus;

typedef struct BlueWakeCoopRuntimeBirthGrant {
    uint32_t token;
    uint64_t signature_id;
    uint64_t actor_id;
    uint16_t spawn_ordinal;
    uint8_t status;
} BlueWakeCoopRuntimeBirthGrant;

// Reliable authority-targeted observation of a pig's post-hit retail state.
typedef struct BlueWakeCoopPigHitCommand {
    uint64_t event_id;
    uint64_t origin_connection_generation;
    uint64_t actor_id;
    uint32_t observed_revision;
    // Origin identifies the observer for reliable delivery/acknowledgment;
    // attacker is independently authenticated by the result event payload.
    uint8_t origin_slot;
    uint8_t attacker_slot;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    int8_t room;
    uint8_t health_before;
    uint8_t health_after;
    uint8_t pig_behavior;
    uint8_t pig_mode;
} BlueWakeCoopPigHitCommand;

typedef struct BlueWakeCoopFrame {
    uint64_t frame;
    // Latest headless-simulator poll included in this snapshot. Player input
    // packets acknowledge the newest sequence applied by the local game loop.
    uint64_t simulator_sequence;
    // Server-owned admission state, independent of transient transforms.
    uint8_t connected_player_mask;
    // Set while the separate headless game simulator is connected. Rendered
    // clients can then stop simulating remote Link actors and use owner poses.
    uint8_t simulator_active;
    // Session-latched d_a_kb module state after any pig is lethally hit.
    uint8_t pig_all_anger_active;
    // Boarding relation reported by each player's assigned simulator. Zero
    // means ashore; 1..4 identifies the stable owner identity of the boat.
    // The server accepts only connected owners with a live authoritative ship.
    uint8_t player_boat_owner[BLUEWAKE_COOP_PLAYERS];
    // Current driver of each owner-identified boat, indexed by boat owner
    // slot. Values are zero when unassigned, otherwise rider player number
    // (1..4). A newly boarding player takes control; leaving releases it and
    // hands control to another remaining rider when one exists.
    uint8_t player_boat_driver[BLUEWAKE_COOP_PLAYERS];
    // Grants are addressed to this TCP connection's local birth tokens and
    // are returned only in that connection's response frame.
    uint8_t runtime_birth_grant_count;
    BlueWakeCoopRuntimeBirthGrant runtime_birth_grants[
        BLUEWAKE_COOP_RUNTIME_BIRTH_GRANT_CAPACITY];
    uint8_t pig_hit_command_count;
    BlueWakeCoopPigHitCommand pig_hit_commands[
        BLUEWAKE_COOP_PIG_HIT_COMMAND_CAPACITY];
    BlueWakeCoopInput players[BLUEWAKE_COOP_PLAYERS];
    // Highest input-event sequence each simulator has cumulatively consumed.
    uint64_t input_event_acknowledged[BLUEWAKE_COOP_PLAYERS];
    // Highest world-interaction event completely processed by the server for
    // each owning connection. Clients retain proposals until this advances.
    uint64_t world_event_acknowledged[BLUEWAKE_COOP_PLAYERS];
    // Outcome for that connection's latest completed world event: 0 unknown,
    // 1 applied/duplicate, 2 rejected. Event ID binds it to a specific request;
    // the high-watermark ACK alone cannot authorize a gameplay transaction.
    uint64_t world_event_result_id[BLUEWAKE_COOP_PLAYERS];
    uint8_t world_event_result[BLUEWAKE_COOP_PLAYERS];
    BlueWakeCoopTransform transforms[BLUEWAKE_COOP_PLAYERS];
    // First active sea transform observed by the relay in this session. This
    // immutable anchor keeps late-join spawn/boat spacing identical on the
    // rendered client and its independently running simulator shard.
    BlueWakeCoopTransform sea_spawn_anchor;
    // FNV-1a fingerprints of a fixed game-info memory range containing
    // save/event state. These are coarse diagnostics, not canonical save
    // checksums; they do not synchronize/repair guest state or cover live
    // actors and world objects.
    uint64_t game_info_hashes[BLUEWAKE_COOP_PLAYERS];
    BlueWakeCoopPose poses[BLUEWAKE_COOP_PLAYERS];
    // Server-merged inventory ownership, world/story flags, upgrade
    // capacities, per-stage small-key deltas, shared rupees, and pouch bags.
    // Current health and live combat state remain local.
    BlueWakeCoopProgress progress;
    // Canonical server-side world state, included in each exchange so late or
    // temporarily stalled clients converge without requiring event history.
    uint16_t world_object_count;
    uint16_t world_object_total_count;
    uint16_t world_object_page_index;
    uint16_t world_object_page_count;
    BlueWakeCoopWorldObject world_objects[BLUEWAKE_COOP_WORLD_TOTAL_MAX_ENTITIES];
    // Latest snapshots and explicit deletion tombstones from the headless
    // simulator; an omitted actor is not itself proof of deletion.
    uint16_t actor_count;
    // Actor snapshots are paged independently of world-object pages. In a
    // decoded page, actor_count is that page's count and actor_total_count is
    // the complete logical scene snapshot size.
    uint16_t actor_total_count;
    uint16_t actor_page_index;
    uint16_t actor_page_count;
// Actor target vectors (KAMOME and roaming Pig) follow the complete set of
// frame pages in a separate identity-keyed sidecar packet. This count is
// repeated on every frame page.
    uint16_t kamome_target_count;
    BlueWakeCoopActorSnapshot actors[BLUEWAKE_COOP_ACTOR_MAX_ENTITIES];
} BlueWakeCoopFrame;

// Reusable encoder for one logical server frame split across world-object
// and actor pages. Initialization validates the complete immutable actor set
// once; page encoding then reads each slice directly without copying the
// large frame structure or revalidating every actor for every page.
typedef struct BlueWakeCoopFramePageEncoder {
    const BlueWakeCoopFrame* frame;
    const BlueWakeCoopWorldObject* world_objects;
    uint16_t world_object_total_count;
    uint16_t world_object_page_count;
    uint16_t actor_page_count;
    uint8_t valid;
} BlueWakeCoopFramePageEncoder;

typedef enum BlueWakeCoopWorldEventResult {
    BLUEWAKE_COOP_WORLD_EVENT_RESULT_UNKNOWN = 0u,
    BLUEWAKE_COOP_WORLD_EVENT_RESULT_ACCEPTED = 1u,
    BLUEWAKE_COOP_WORLD_EVENT_RESULT_REJECTED = 2u,
} BlueWakeCoopWorldEventResult;

typedef struct BlueWakeCoopReady {
    uint8_t slot;
    uint8_t player_count;
    // New, monotonically assigned connection generation for this slot.
    // Event IDs are scoped to this generation to avoid stale dedup hits
    // after a client reconnects and starts its sequence counter over.
    uint64_t connection_generation;
    // Stable shared-world identity persisted by the server. Unlike the
    // rotating authentication token, this survives a server restart and
    // separates durable client outboxes between campaigns.
    uint8_t campaign_id[16];
} BlueWakeCoopReady;

// The headless simulator is an authenticated fifth connection, not a player
// slot. It polls at its own cadence and receives the latest independent player
// inputs/state without making the four player clients wait for a shared tick.
typedef struct BlueWakeCoopSimulatorPoll {
    uint64_t sequence;
    // The game slot this shard follows; distinct from connection identity.
    uint8_t followed_player_slot;
    // Shard-scoped cumulative edge acknowledgements; the server accepts only
    // the owning player's shard and only through an event it has relayed.
    uint64_t input_event_acknowledged[BLUEWAKE_COOP_PLAYERS];
    // Boat owner slot plus one for the followed player, or zero when ashore.
    // The server accepts it only from the shard assigned to that player.
    uint8_t boat_owner_player;
    uint16_t actor_count;
    // Actor target vectors follow the poll in a separate sidecar packet.
    uint16_t kamome_target_count;
    // Highest pig-hit result event delivered/consumed per player origin slot.
    uint64_t pig_hit_acknowledged[BLUEWAKE_COOP_PLAYERS];
    uint64_t pig_hit_ack_generation[BLUEWAKE_COOP_PLAYERS];
    BlueWakeCoopActorSnapshot actors[BLUEWAKE_COOP_ACTOR_MAX_ENTITIES];
} BlueWakeCoopSimulatorPoll;

// Full bounded scene snapshot supplied by the authenticated player connection
// that owns the actors. No slot/token is repeated in this packet: the relay
// associates it with the slot admitted by that TCP connection's hello.
typedef struct BlueWakeCoopPlayerActorPoll {
    uint64_t sequence;
    uint16_t actor_count;
    BlueWakeCoopActorSnapshot actors[BLUEWAKE_COOP_PLAYER_ACTOR_POLL_MAX_ACTORS];
} BlueWakeCoopPlayerActorPoll;

// A world interaction proposal. The server assigns the authoritative
// revision when it accepts the event; event_id is supplied by the origin and
// must be unique within that connection generation. This packet only transports
// events; game-specific validation and applying them are separate layers.
typedef struct BlueWakeCoopWorldEvent {
    uint64_t event_id;
    uint64_t entity_id;
    uint32_t observed_revision;
    uint8_t origin_slot;
    uint8_t kind;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    int8_t room;
    uint32_t value;
    // For TBOX_OPEN and TBOX reward receipts, lets the server validate the
    // stable chest identity. Zero for other world-event kinds.
    uint32_t source_parameters;
    // Placed pickup receipts carry source-ordered snapshots taken immediately
    // before the game reward and immediately after it returns. Rupee pickups
    // use the scalar fields for wallet values; heart pickups use them for
    // maximum-health values without changing the packet layout.
    // The relay verifies the item delta and applies one idempotent transaction
    // before accepting later periodic balance samples.
    uint64_t award_before_sequence;
    uint64_t award_after_sequence;
    union {
        uint16_t award_before_rupees;
        uint16_t award_before_maximum_health;
    };
    union {
        uint16_t award_after_rupees;
        uint16_t award_after_maximum_health;
    };
    uint8_t award_before_resources[BLUEWAKE_COOP_PROGRESS_RESOURCES];
    uint8_t award_after_resources[BLUEWAKE_COOP_PROGRESS_RESOURCES];
    // TBOX Small Key receipts bind authorization to one sampled dungeon-key
    // transition. Zero for every other world-event kind.
    uint8_t award_stage_slot;
    uint8_t award_before_stage_keys;
    uint8_t award_after_stage_keys;
} BlueWakeCoopWorldEvent;

typedef enum BlueWakeCoopRejectReason {
    BLUEWAKE_COOP_REJECT_INVALID_HANDSHAKE = 1,
    BLUEWAKE_COOP_REJECT_SESSION_TOKEN = 2,
    BLUEWAKE_COOP_REJECT_DUPLICATE_SLOT = 3,
    BLUEWAKE_COOP_REJECT_BUILD_MISMATCH = 4,
    BLUEWAKE_COOP_REJECT_SAVE_MISMATCH = 5,
    BLUEWAKE_COOP_REJECT_PLAYER_IDENTITY_MISMATCH = 6,
} BlueWakeCoopRejectReason;

typedef enum BlueWakeCoopStopReason {
    BLUEWAKE_COOP_STOP_SERVER_ERROR = 1,
    BLUEWAKE_COOP_STOP_PEER_TIMEOUT = 2,
    BLUEWAKE_COOP_STOP_PEER_DISCONNECTED = 3,
    BLUEWAKE_COOP_STOP_INVALID_FRAME = 4,
} BlueWakeCoopStopReason;

// Wire packets are fixed-size, big-endian and versioned. Encoders return the
// exact packet size or zero for invalid input/capacity. Decoders reject wrong
// magic, type, version, size, or player slot; they never accept trailing data.
size_t bluewake_coop_encode_hello(uint8_t* out, size_t capacity,
                                  const BlueWakeCoopHello* hello);
bool bluewake_coop_decode_hello(const uint8_t* packet, size_t size,
                                BlueWakeCoopHello* hello_out);
size_t bluewake_coop_encode_ready(uint8_t* out, size_t capacity,
                                  const BlueWakeCoopReady* ready);
bool bluewake_coop_decode_ready(const uint8_t* packet, size_t size,
                                BlueWakeCoopReady* ready_out);
size_t bluewake_coop_encode_simulator_poll(
    uint8_t* out, size_t capacity,
    const BlueWakeCoopSimulatorPoll* poll);
bool bluewake_coop_decode_simulator_poll(
    const uint8_t* packet, size_t size,
    BlueWakeCoopSimulatorPoll* poll_out);
size_t bluewake_coop_encode_player_actor_poll(
    uint8_t* out, size_t capacity, const BlueWakeCoopPlayerActorPoll* poll);
bool bluewake_coop_decode_player_actor_poll(
    const uint8_t* packet, size_t size, BlueWakeCoopPlayerActorPoll* poll_out);
size_t bluewake_coop_encode_kamome_target_sidecar(
    uint8_t* out, size_t capacity, uint64_t sequence,
    const BlueWakeCoopActorSnapshot* actors, uint16_t actor_count);
bool bluewake_coop_decode_kamome_target_sidecar(
    const uint8_t* packet, size_t size, uint64_t expected_sequence,
    uint16_t expected_target_count, BlueWakeCoopActorSnapshot* actors,
    uint16_t actor_count);
bool bluewake_coop_actor_snapshot_valid(
    const BlueWakeCoopActorSnapshot* actor);
// Compares serialized actor behavior while ignoring publisher-local revisions,
// transform/velocity, health and animation-frame progression.
bool bluewake_coop_actor_snapshot_equal_except_pose(
    const BlueWakeCoopActorSnapshot* first,
    const BlueWakeCoopActorSnapshot* second);
// Enemy profiles whose base-health state and runtime-created births are
// shared across publishers. Profile-specific AI remains separately typed.
bool bluewake_coop_actor_profile_has_shared_enemy_state(uint16_t profile_name);
// If a carried pig's named player is no longer connected, turn the snapshot
// into a normal roaming state at its last authoritative transform. Returns
// false for malformed carry metadata; otherwise leaves unrelated snapshots
// unchanged.
bool bluewake_coop_actor_snapshot_release_disconnected_pig_carrier(
    BlueWakeCoopActorSnapshot* actor, uint8_t connected_player_mask);
bool bluewake_coop_armos_animation_clip_valid(uint16_t clip);
bool bluewake_coop_kamome_animation_clip_valid(uint16_t clip);
bool bluewake_coop_stalfos_animation_clip_valid(uint8_t clip);
bool bluewake_coop_stalfos_action_valid(uint8_t action_state,
                                         uint8_t fight_behavior,
                                         uint8_t combat_substate);
bool bluewake_coop_wizzrobe_animation_clip_valid(uint16_t clip);
bool bluewake_coop_armos_action_valid(uint8_t action, uint8_t mode,
                                      uint8_t state);
bool bluewake_coop_armos_animation_valid(uint16_t clip, uint8_t loop_mode,
                                         int8_t speed_q4_4,
                                         uint8_t morph_frames);
size_t bluewake_coop_encode_reject(uint8_t* out, size_t capacity,
                                   BlueWakeCoopRejectReason reason);
bool bluewake_coop_decode_reject(const uint8_t* packet, size_t size,
                                 BlueWakeCoopRejectReason* reason_out);
const char* bluewake_coop_reject_reason_string(BlueWakeCoopRejectReason reason);
size_t bluewake_coop_encode_stop(uint8_t* out, size_t capacity,
                                 BlueWakeCoopStopReason reason);
bool bluewake_coop_decode_stop(const uint8_t* packet, size_t size,
                               BlueWakeCoopStopReason* reason_out);
// Versioned transport for a world-state change. This is a protocol primitive;
// a server must still validate, sequence, deduplicate, and distribute events.
size_t bluewake_coop_encode_world_event(
    uint8_t* out, size_t capacity, const BlueWakeCoopWorldEvent* event);
bool bluewake_coop_decode_world_event(
    const uint8_t* packet, size_t size, BlueWakeCoopWorldEvent* event_out);
const char* bluewake_coop_stop_reason_string(BlueWakeCoopStopReason reason);
bool bluewake_coop_stage_name_valid(
    const uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE]);
// Initial canonical save state is sourced from the first active gameplay
// scene, after the local save has loaded, rather than the title screen's
// temporary zeroed progress sample.
bool bluewake_coop_transform_has_gameplay_scene(
    const BlueWakeCoopTransform* transform);
// Native remote Link actors must execute in the same room. Render-only Link
// clones may be drawn across room boundaries when both peers share a stage.
bool bluewake_coop_transforms_share_room(
    const BlueWakeCoopTransform* first,
    const BlueWakeCoopTransform* second);
// The open sea is one continuous play space despite retail Link room IDs
// occasionally differing between clients at the same world coordinates.
// Other stages still require exact room equality for native actor logic.
bool bluewake_coop_transforms_share_play_space(
    const BlueWakeCoopTransform* first,
    const BlueWakeCoopTransform* second);
// Kamome roam across retail room IDs in the open sea. Other actor snapshots
// remain room-local so native room-scoped behavior is not leaked to peers.
bool bluewake_coop_actor_snapshot_in_play_space(
    const BlueWakeCoopActorSnapshot* actor,
    const BlueWakeCoopTransform* scene);
// True in the gameplay sea stage while over a sea-floor collision group, or
// in room zero (open water). Island ground and the sea_T title stage are false.
bool bluewake_coop_transform_is_at_sea(
    const BlueWakeCoopTransform* transform);
bool bluewake_coop_transforms_share_stage(
    const BlueWakeCoopTransform* first,
    const BlueWakeCoopTransform* second);
size_t bluewake_coop_encode_input(uint8_t* out, size_t capacity,
                                  uint64_t frame, uint8_t slot,
                                  const BlueWakeCoopInput* input,
                                  const BlueWakeCoopTransform* transform,
                                  uint64_t game_info_hash,
                                  const BlueWakeCoopPose* pose,
                                  const BlueWakeCoopProgress* progress,
                                  uint64_t simulator_ack,
                                  uint8_t boat_owner_player);
bool bluewake_coop_decode_input(const uint8_t* packet, size_t size,
                                uint64_t* frame_out, uint8_t* slot_out,
                                BlueWakeCoopInput* input_out,
                                BlueWakeCoopTransform* transform_out,
                                uint64_t* game_info_hash_out,
                                BlueWakeCoopPose* pose_out,
                                BlueWakeCoopProgress* progress_out,
                                uint64_t* simulator_ack_out,
                                uint8_t* boat_owner_player_out);
size_t bluewake_coop_encode_frame(uint8_t* out, size_t capacity,
                                  const BlueWakeCoopFrame* frame);
bool bluewake_coop_frame_page_encoder_init(
    BlueWakeCoopFramePageEncoder* encoder,
    const BlueWakeCoopFrame* frame,
    const BlueWakeCoopWorldObject* world_objects,
    uint16_t world_object_total_count);
size_t bluewake_coop_encode_frame_page(
    uint8_t* out, size_t capacity,
    const BlueWakeCoopFramePageEncoder* encoder,
    uint16_t world_object_page_index, uint16_t actor_page_index);
bool bluewake_coop_decode_frame(const uint8_t* packet, size_t size,
                                BlueWakeCoopFrame* frame_out);

// Select the input owned by one local computer from a relayed frame. Each
// computer maps this input to its own guest controller 0; server slots are not
// guest controller channel numbers.
const BlueWakeCoopInput* bluewake_coop_frame_local_input(
    const BlueWakeCoopFrame* frame, uint8_t local_slot);

// Route each remote player to one distinct controller channel while keeping
// this computer's player on channel 0, which is the Wind Waker player slot.
const BlueWakeCoopInput* bluewake_coop_frame_controller_input(
    const BlueWakeCoopFrame* frame, uint8_t local_slot, uint8_t channel);

// Select a fixed network-slot input for shared game/global reads. Unlike a
// physical controller channel, this mapping must not rotate with local_slot:
// all peers need to observe the same input for a given global channel.
const BlueWakeCoopInput* bluewake_coop_frame_global_input(
    const BlueWakeCoopFrame* frame, uint8_t channel);

// Select the owner input for a Link actor running on this computer. The local
// actor and remote actors all read guest controller channel 0; actor_slot is
// the network slot assigned to that Link, not its guest pad channel.
const BlueWakeCoopInput* bluewake_coop_frame_actor_input(
    const BlueWakeCoopFrame* frame, uint8_t actor_slot);

// Route a guest SI channel on one computer. During a Link actor callback,
// channels cycle from that actor's network slot so channel 0 receives its
// owner's input. Outside actor callbacks, channel 0 is this PC's own input,
// so menus, loading and a late join never require another player's input.
const BlueWakeCoopInput* bluewake_coop_frame_guest_pad_input(
    const BlueWakeCoopFrame* frame, uint8_t local_slot,
    uint8_t active_actor_slot, bool control_admitted, uint8_t channel);

#endif
