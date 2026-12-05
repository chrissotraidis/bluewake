// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_SESSION_STORE_H
#define BLUEWAKE_COOP_SESSION_STORE_H

#include "coop_save_progress.h"
#include "coop_world_state.h"
#include "coop_beedle_outbox.h"

#include <stddef.h>
#include <stdbool.h>
#include <stdint.h>

#define BLUEWAKE_COOP_SESSION_STORE_VERSION 24u
#define BLUEWAKE_COOP_SESSION_STORE_MAX_BYTES 1000000u
#define BLUEWAKE_COOP_SESSION_TERMINAL_ENEMY_CAPACITY 1024u
// This is a session-lifetime history, not the simultaneous actor limit. The
// server retains one row for each issued runtime actor ID so later births
// cannot reuse tombstoned IDs after a restart.
#define BLUEWAKE_COOP_SESSION_RUNTIME_IDENTITY_CAPACITY 4096u
// Persist every possible actor slot across all independent simulator shards.
#define BLUEWAKE_COOP_SESSION_RUNTIME_REWARD_CAPACITY \
    (BLUEWAKE_COOP_SIMULATOR_SHARDS * BLUEWAKE_COOP_ACTOR_MAX_ENTITIES)
#define BLUEWAKE_COOP_BOMB_TXN_LEDGER_CAPACITY 4096u
#define BLUEWAKE_COOP_BEEDLE_TXN_LEDGER_CAPACITY 1024u
enum {
    BLUEWAKE_COOP_BOMB_TXN_EMPTY = 0u,
    BLUEWAKE_COOP_BOMB_TXN_RESERVED = 1u,
    BLUEWAKE_COOP_BOMB_TXN_COMMITTED = 2u,
    BLUEWAKE_COOP_BOMB_TXN_CANCELLED = 3u,
    BLUEWAKE_COOP_BOMB_TXN_REJECTED = 4u,
};
typedef struct BlueWakeCoopBombTxnRecord {
    uint64_t operation_id;
    uint64_t before_sequence;
    uint64_t after_sequence;
    uint8_t before_count;
    uint8_t after_count;
    uint8_t slot;
    uint8_t state;
} BlueWakeCoopBombTxnRecord;
enum {
    BLUEWAKE_COOP_BEEDLE_TXN_RESERVED = 1u,
    BLUEWAKE_COOP_BEEDLE_TXN_COMMITTED = 2u,
    BLUEWAKE_COOP_BEEDLE_TXN_CANCELLED = 3u,
    BLUEWAKE_COOP_BEEDLE_TXN_REJECTED = 4u,
};
typedef struct BlueWakeCoopBeedleTxnRecord {
    uint64_t operation_id;
    uint16_t price;
    uint16_t before_rupees;
    uint16_t after_rupees;
    uint16_t message_id;
    uint16_t unit_price;
    uint8_t item_id;
    uint8_t quantity;
    uint8_t kind;
    uint8_t slot;
    uint8_t state;
} BlueWakeCoopBeedleTxnRecord;

// In-flight authorizations let a validated key pickup/reward and keyed-door
// spend survive a server restart until the claimant's save delta is merged.
typedef struct BlueWakeCoopSessionKeyAuth {
    // Stable identities for the players whose key rewards/door spends are
    // retained in this authorization ledger. Zero rows denote unbound slots.
    uint8_t player_identity[BLUEWAKE_COOP_PLAYERS][16];
    uint8_t reward_stage_names[BLUEWAKE_COOP_PLAYERS]
                              [BLUEWAKE_COOP_PROGRESS_STAGES]
                              [BLUEWAKE_COOP_STAGE_NAME_SIZE];
    uint16_t reward_counts[BLUEWAKE_COOP_PLAYERS]
                           [BLUEWAKE_COOP_PROGRESS_STAGES];
    uint8_t door_spend_counts[BLUEWAKE_COOP_PLAYERS]
                             [BLUEWAKE_COOP_PROGRESS_STAGES];
    // Reward credits are usable only by the exact inventory sample/count
    // transition they were issued for. Zero metadata means no pending reward.
    uint64_t reward_after_sequences[BLUEWAKE_COOP_PLAYERS]
                                    [BLUEWAKE_COOP_PROGRESS_STAGES];
    uint8_t reward_after_stage_keys[BLUEWAKE_COOP_PLAYERS]
                                   [BLUEWAKE_COOP_PROGRESS_STAGES];
    BlueWakeCoopBombTxnRecord
        bomb_transactions[BLUEWAKE_COOP_BOMB_TXN_LEDGER_CAPACITY];
    uint16_t bomb_transaction_count;
    BlueWakeCoopBeedleTxnRecord beedle_transactions[
        BLUEWAKE_COOP_BEEDLE_TXN_LEDGER_CAPACITY];
    uint16_t beedle_transaction_count;
} BlueWakeCoopSessionKeyAuth;

// Compact durable identity rows for runtime-created actors. One row records
// one issued ordinal, rather than a mutable high-water mark, so its actor ID
// can be validated from the same signature/ordinal pair used by clients.
// Persistence alone does not reconcile a client that resets/reassigns its
// local ordinals; a server-issued birth ticket is a separate protocol change.
typedef struct BlueWakeCoopRuntimeIdentityRecord {
    uint64_t signature_id;
    uint64_t actor_id;
    uint16_t spawn_ordinal;
} BlueWakeCoopRuntimeIdentityRecord;

typedef struct BlueWakeCoopRuntimeIdentityLedger {
    uint16_t count;
    BlueWakeCoopRuntimeIdentityRecord records[
        BLUEWAKE_COOP_SESSION_RUNTIME_IDENTITY_CAPACITY];
} BlueWakeCoopRuntimeIdentityLedger;

// Durable deletion proof for one placed terminal enemy. This deliberately
// stores stable placement identity and the exact death branch evidence only;
// it is not an actor snapshot and contains no live transform or AI state.
typedef struct BlueWakeCoopTerminalEnemyTombstone {
    uint64_t actor_id;
    uint32_t parameters;
    uint8_t stage_name[BLUEWAKE_COOP_STAGE_NAME_SIZE];
    uint32_t spawn_position_bits[3];
    int16_t spawn_angle_z;
    int8_t room;
    int8_t spawn_room;
    uint16_t profile_name;
    int8_t max_health;
    int8_t health;
    uint8_t state_flags;
    int16_t bokoblin_action;
    int16_t moblin_action;
    int16_t darknut_action;
    uint16_t bokoblin_death_reaction_state;
    uint8_t stalfos_death_switch_proof;
    uint8_t stalfos_death_switch_id;
    uint8_t stalfos_death_switch_room;
    // 0 is the legacy retail-death proof format; 1 is a retail terminal
    // action; 2 is a server-observed canonical zero-health proof.
    uint8_t death_proof_kind;
    // Runtime enemy deaths use stable server-issued runtime identities. These
    // fields are zero for placed enemies and retain enough lineage to validate
    // a runtime tombstone after a server restart.
    uint64_t parent_actor_id;
    uint16_t runtime_spawn_ordinal;
    uint8_t runtime_created;
    uint8_t parent_is_root;
} BlueWakeCoopTerminalEnemyTombstone;

typedef struct BlueWakeCoopTerminalEnemyLedger {
    uint16_t count;
    BlueWakeCoopTerminalEnemyTombstone records[
        BLUEWAKE_COOP_SESSION_TERMINAL_ENEMY_CAPACITY];
} BlueWakeCoopTerminalEnemyLedger;

// Unclaimed, runtime-created ITEM drops are durable session actors. The store
// keeps only the portable creation/pose state needed to recreate the actor;
// renderer and process-local state remain local to each game.
typedef struct BlueWakeCoopRuntimeRewardLedger {
    uint16_t count;
    BlueWakeCoopActorSnapshot records[
        BLUEWAKE_COOP_SESSION_RUNTIME_REWARD_CAPACITY];
} BlueWakeCoopRuntimeRewardLedger;

typedef enum BlueWakeCoopSessionStoreEncodeError {
    BLUEWAKE_COOP_SESSION_STORE_ENCODE_OK = 0,
    BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_ARGUMENT,
    BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_KEY_AUTH,
    BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_IDENTITIES,
    BLUEWAKE_COOP_SESSION_STORE_ENCODE_TOO_MANY_SWITCH_STAGES,
    BLUEWAKE_COOP_SESSION_STORE_ENCODE_TOO_MANY_WORLD_OBJECTS,
    BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_PIG_FEED,
    BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_WORLD_RECEIPT,
    BLUEWAKE_COOP_SESSION_STORE_ENCODE_DUPLICATE_WORLD_OBJECT,
    BLUEWAKE_COOP_SESSION_STORE_ENCODE_DUPLICATE_SWITCH_STAGE,
    BLUEWAKE_COOP_SESSION_STORE_ENCODE_INVALID_RUNTIME_REWARDS,
} BlueWakeCoopSessionStoreEncodeError;

BlueWakeCoopSessionStoreEncodeError bluewake_coop_session_store_validate(
    const BlueWakeCoopProgressReducer* reducer,
    const BlueWakeCoopWorldState* world,
    const BlueWakeCoopSessionKeyAuth* key_auth,
    const BlueWakeCoopRuntimeIdentityLedger* identities);

size_t bluewake_coop_session_store_max_size(void);

// Encodes canonical shared progress, validated latching switch cache entries,
// and completed persistent world records. Pending TBOX progression receipts
// retain their pre-award baseline and advance it to the last accepted
// pre-restart progress sequence. Per-player server generations and sequence
// watermarks plus outstanding small-key reward/spend authorizations persist so
// the next connection cannot confirm from stale data or lose a validated key
// transaction during a server restart. Other connection baselines and
// unfinished interactions are omitted. Version 9 also persists the bounded
// pig-combat receipt ledger; versions 1-8 decode with that ledger empty. A
// NULL output queries encoded size.
// Returns zero on invalid input, insufficient capacity, or malformed data.
size_t bluewake_coop_session_store_encode(
    const BlueWakeCoopProgressReducer* reducer,
    const BlueWakeCoopWorldState* world,
    const BlueWakeCoopSessionKeyAuth* key_auth,
    uint8_t* output, size_t capacity);

// Fully validates into temporary state before publishing either destination.
// On failure, neither destination is changed.
bool bluewake_coop_session_store_decode(
    const uint8_t* data, size_t size,
    BlueWakeCoopProgressReducer* reducer_out,
    BlueWakeCoopWorldState* world_out,
    BlueWakeCoopSessionKeyAuth* key_auth_out);

// Version-6+ variants persist the bounded runtime identity ledger. The legacy
// entry points above remain source-compatible and encode an empty ledger or
// discard decoded ledger records, respectively.
size_t bluewake_coop_session_store_encode_with_runtime_identities(
    const BlueWakeCoopProgressReducer* reducer,
    const BlueWakeCoopWorldState* world,
    const BlueWakeCoopSessionKeyAuth* key_auth,
    const BlueWakeCoopRuntimeIdentityLedger* identities,
    uint8_t* output, size_t capacity);

bool bluewake_coop_session_store_decode_with_runtime_identities(
    const uint8_t* data, size_t size,
    BlueWakeCoopProgressReducer* reducer_out,
    BlueWakeCoopWorldState* world_out,
    BlueWakeCoopSessionKeyAuth* key_auth_out,
    BlueWakeCoopRuntimeIdentityLedger* identities_out);

size_t bluewake_coop_session_store_encode_with_enemy_tombstones(
    const BlueWakeCoopProgressReducer* reducer,
    const BlueWakeCoopWorldState* world,
    const BlueWakeCoopSessionKeyAuth* key_auth,
    const BlueWakeCoopRuntimeIdentityLedger* identities,
    const BlueWakeCoopTerminalEnemyLedger* enemy_tombstones,
    uint8_t* output, size_t capacity);

bool bluewake_coop_session_store_decode_with_enemy_tombstones(
    const uint8_t* data, size_t size,
    BlueWakeCoopProgressReducer* reducer_out,
    BlueWakeCoopWorldState* world_out,
    BlueWakeCoopSessionKeyAuth* key_auth_out,
    BlueWakeCoopRuntimeIdentityLedger* identities_out,
    BlueWakeCoopTerminalEnemyLedger* enemy_tombstones_out);

size_t bluewake_coop_session_store_encode_with_runtime_rewards(
    const BlueWakeCoopProgressReducer* reducer,
    const BlueWakeCoopWorldState* world,
    const BlueWakeCoopSessionKeyAuth* key_auth,
    const BlueWakeCoopRuntimeIdentityLedger* identities,
    const BlueWakeCoopTerminalEnemyLedger* enemy_tombstones,
    const BlueWakeCoopRuntimeRewardLedger* runtime_rewards,
    uint8_t* output, size_t capacity);

bool bluewake_coop_session_store_decode_with_runtime_rewards(
    const uint8_t* data, size_t size,
    BlueWakeCoopProgressReducer* reducer_out,
    BlueWakeCoopWorldState* world_out,
    BlueWakeCoopSessionKeyAuth* key_auth_out,
    BlueWakeCoopRuntimeIdentityLedger* identities_out,
    BlueWakeCoopTerminalEnemyLedger* enemy_tombstones_out,
    BlueWakeCoopRuntimeRewardLedger* runtime_rewards_out);

#endif
