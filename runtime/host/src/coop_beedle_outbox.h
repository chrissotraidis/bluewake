// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef BLUEWAKE_COOP_BEEDLE_OUTBOX_H
#define BLUEWAKE_COOP_BEEDLE_OUTBOX_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define BLUEWAKE_COOP_BEEDLE_OUTBOX_CAPACITY 64u

typedef enum BlueWakeCoopBeedleOperationKind {
    BLUEWAKE_COOP_BEEDLE_OPERATION_POINT_AWARD = 1,
    BLUEWAKE_COOP_BEEDLE_OPERATION_BUY = 2,
    BLUEWAKE_COOP_BEEDLE_OPERATION_SELL = 3
} BlueWakeCoopBeedleOperationKind;

typedef enum BlueWakeCoopBeedleTradePhase {
    BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVE_PENDING = 1,
    BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVED = 2,
    BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_COMMIT_REQUESTED = 3,
    BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_CANCEL_REQUESTED = 4
} BlueWakeCoopBeedleTradePhase;

typedef struct BlueWakeCoopBeedleOperation {
    uint64_t operation_id;
    BlueWakeCoopBeedleOperationKind kind;
    uint16_t item_id;
    uint16_t quantity;
    uint16_t message_id;
    uint32_t price;
    uint16_t unit_price;
    uint32_t pre_transaction_rupees;
    // Kept for source compatibility with the existing point-award caller.
    // It is nonzero only for POINT_AWARD and mirrors quantity there.
    uint8_t delta;
    // Zero for point awards. Trade rows loaded from older v2 files (byte 24
    // was reserved and zero) are interpreted as RESERVE_PENDING.
    BlueWakeCoopBeedleTradePhase trade_phase;
} BlueWakeCoopBeedleOperation;

typedef struct BlueWakeCoopBeedleOutbox {
    uint8_t campaign_id[16];
    uint64_t next_operation_id;
    uint8_t count;
    BlueWakeCoopBeedleOperation operations[
        BLUEWAKE_COOP_BEEDLE_OUTBOX_CAPACITY];
} BlueWakeCoopBeedleOutbox;

void bluewake_coop_beedle_outbox_init(BlueWakeCoopBeedleOutbox* outbox);
bool bluewake_coop_beedle_outbox_validate(
    const BlueWakeCoopBeedleOutbox* outbox);
// Construct one positive award delta. Persist the candidate with save() before
// publishing it to the network mailbox.
bool bluewake_coop_beedle_outbox_append(
    BlueWakeCoopBeedleOutbox* outbox, uint8_t delta,
    BlueWakeCoopBeedleOperation* operation_out);
// Construct one typed buy request. Sales must use the unit-price variant
// below so their payout can be checked by the relay.
bool bluewake_coop_beedle_outbox_append_transaction(
    BlueWakeCoopBeedleOutbox* outbox, BlueWakeCoopBeedleOperationKind kind,
    uint16_t item_id, uint16_t quantity, uint16_t message_id,
    uint32_t price,
    uint32_t pre_transaction_rupees,
    BlueWakeCoopBeedleOperation* operation_out);
bool bluewake_coop_beedle_outbox_append_transaction_with_unit_price(
    BlueWakeCoopBeedleOutbox* outbox,
    BlueWakeCoopBeedleOperationKind kind, uint16_t item_id,
    uint16_t quantity, uint16_t message_id, uint32_t total_price,
    uint16_t unit_price, uint32_t pre_transaction_rupees,
    BlueWakeCoopBeedleOperation* operation_out);
bool bluewake_coop_beedle_outbox_acknowledge(
    BlueWakeCoopBeedleOutbox* outbox, uint64_t operation_id);
// Retire only acknowledged point-award operations through this ID. Trade
// requests remain durable until the retail transaction explicitly completes.
bool bluewake_coop_beedle_outbox_acknowledge_points_through(
    BlueWakeCoopBeedleOutbox* outbox, uint64_t operation_id);
// Retire exactly one durable trade after its matching world-event result is
// terminal. Unlike cumulative transport receipts, this does not touch peers.
bool bluewake_coop_beedle_outbox_acknowledge_trade(
    BlueWakeCoopBeedleOutbox* outbox, uint64_t operation_id);
bool bluewake_coop_beedle_outbox_get_trade_phase(
    const BlueWakeCoopBeedleOutbox* outbox, uint64_t operation_id,
    BlueWakeCoopBeedleTradePhase* phase_out);
// Apply only valid forward phase changes; repeating the current phase is
// idempotent. Point awards cannot have a trade phase.
bool bluewake_coop_beedle_outbox_set_trade_phase(
    BlueWakeCoopBeedleOutbox* outbox, uint64_t operation_id,
    BlueWakeCoopBeedleTradePhase phase);
bool bluewake_coop_beedle_outbox_load(
    const char* path, const uint8_t campaign_id[16],
    BlueWakeCoopBeedleOutbox* outbox);
bool bluewake_coop_beedle_outbox_save(
    const char* path, const BlueWakeCoopBeedleOutbox* outbox);

#endif
