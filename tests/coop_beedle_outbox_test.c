// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_beedle_outbox.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#endif

enum { HEADER_SIZE = 40u, V1_RECORD_SIZE = 9u,
       V1_FILE_SIZE = HEADER_SIZE + BLUEWAKE_COOP_BEEDLE_OUTBOX_CAPACITY * V1_RECORD_SIZE,
       V2_RECORD_SIZE = 25u,
       V2_FILE_SIZE = HEADER_SIZE + BLUEWAKE_COOP_BEEDLE_OUTBOX_CAPACITY * V2_RECORD_SIZE };

static void put_u64(uint8_t* p, uint64_t v) {
    for (unsigned i = 0; i < 8u; ++i) p[i] = (uint8_t)(v >> (56u - 8u * i));
}
static uint64_t get_u64(const uint8_t* p) {
    uint64_t v = 0u; for (unsigned i = 0; i < 8u; ++i) v = (v << 8u) | p[i]; return v;
}
static uint32_t crc32(const uint8_t* data, size_t size) {
    uint32_t crc = UINT32_C(0xFFFFFFFF);
    for (size_t i = 0; i < size; ++i) {
        uint8_t b = i >= 20u && i < 24u ? 0u : data[i]; crc ^= b;
        for (unsigned bit = 0; bit < 8u; ++bit)
            crc = (crc >> 1u) ^ (UINT32_C(0xEDB88320) & (uint32_t)-(int32_t)(crc & 1u));
    }
    return ~crc;
}
static void write_v1(const char* path, const uint8_t campaign[16]) {
    uint8_t bytes[V1_FILE_SIZE] = {0};
    const uint8_t magic[8] = {'B','W','B','E','E','D','L','E'};
    memcpy(bytes, magic, sizeof(magic)); bytes[8] = 1u; bytes[9] = 1u;
    put_u64(bytes + 10u, 2u); memcpy(bytes + 24u, campaign, 16u);
    put_u64(bytes + HEADER_SIZE, 1u); bytes[HEADER_SIZE + 8u] = 3u;
    uint32_t crc = crc32(bytes, sizeof(bytes));
    bytes[20] = (uint8_t)(crc >> 24u); bytes[21] = (uint8_t)(crc >> 16u);
    bytes[22] = (uint8_t)(crc >> 8u); bytes[23] = (uint8_t)crc;
    FILE* f = fopen(path, "wb"); assert(f != NULL);
    assert(fwrite(bytes, 1u, sizeof(bytes), f) == sizeof(bytes)); assert(fclose(f) == 0);
}
static void flip_file_byte(const char* path, long offset) {
    FILE* f = fopen(path, "r+b"); assert(f != NULL);
    assert(fseek(f, offset, SEEK_SET) == 0); int c = fgetc(f); assert(c != EOF);
    assert(fseek(f, offset, SEEK_SET) == 0); assert(fputc(c ^ 0x40, f) != EOF);
    assert(fclose(f) == 0);
}
static void make_semantically_invalid_v2(const char* path) {
    uint8_t bytes[V2_FILE_SIZE]; FILE* f = fopen(path, "rb"); assert(f != NULL);
    assert(fread(bytes, 1u, sizeof(bytes), f) == sizeof(bytes)); assert(fclose(f) == 0);
    // The remaining first live transaction has an invalid zero item ID.
    const size_t row = HEADER_SIZE;
    bytes[row + 9u] = 0u; bytes[row + 10u] = 0u;
    uint32_t crc = crc32(bytes, sizeof(bytes));
    bytes[20] = (uint8_t)(crc >> 24u); bytes[21] = (uint8_t)(crc >> 16u);
    bytes[22] = (uint8_t)(crc >> 8u); bytes[23] = (uint8_t)crc;
    f = fopen(path, "wb"); assert(f != NULL);
    assert(fwrite(bytes, 1u, sizeof(bytes), f) == sizeof(bytes)); assert(fclose(f) == 0);
}
static void rewrite_v2_crc(const char* path, uint8_t bytes[V2_FILE_SIZE]) {
    uint32_t crc = crc32(bytes, V2_FILE_SIZE);
    bytes[20] = (uint8_t)(crc >> 24u); bytes[21] = (uint8_t)(crc >> 16u);
    bytes[22] = (uint8_t)(crc >> 8u); bytes[23] = (uint8_t)crc;
    FILE* f = fopen(path, "wb"); assert(f != NULL);
    assert(fwrite(bytes, 1u, V2_FILE_SIZE, f) == V2_FILE_SIZE);
    assert(fclose(f) == 0);
}
static void make_legacy_zero_trade_phase_v2(const char* path) {
    uint8_t bytes[V2_FILE_SIZE]; FILE* f = fopen(path, "rb"); assert(f != NULL);
    assert(fread(bytes, 1u, sizeof(bytes), f) == sizeof(bytes)); assert(fclose(f) == 0);
    // Operations 1 and 2 are point awards; operation 3 is the first trade.
    bytes[HEADER_SIZE + 2u * V2_RECORD_SIZE + 24u] = 0u;
    rewrite_v2_crc(path, bytes);
}

int main(void) {
    const uint8_t campaign[16] = "BW-CAMPAIGN-TEST";
    const uint8_t other_campaign[16] = "BW-CAMPAIGN-ALT";
    char path[512];
#if defined(_WIN32)
    char temp[MAX_PATH]; assert(GetTempPathA((DWORD)sizeof(temp), temp) != 0u);
    (void)snprintf(path, sizeof(path), "%sbluewake-beedle-%lu.bin", temp,
        (unsigned long)GetCurrentProcessId());
#else
    (void)snprintf(path, sizeof(path), "/tmp/bluewake-beedle-%ld.bin", (long)getpid());
#endif
    remove(path);
    BlueWakeCoopBeedleOutbox box; BlueWakeCoopBeedleOperation op;
    assert(bluewake_coop_beedle_outbox_load(path, campaign, &box));
    assert(box.count == 0u && box.next_operation_id == 1u);

    // Existing v1 fixture loads as a typed point award and migrates on save.
    write_v1(path, campaign);
    assert(bluewake_coop_beedle_outbox_load(path, campaign, &box));
    assert(box.count == 1u && box.next_operation_id == 2u);
    assert(box.operations[0].kind == BLUEWAKE_COOP_BEEDLE_OPERATION_POINT_AWARD);
    assert(box.operations[0].delta == 3u && box.operations[0].quantity == 3u);
    assert(bluewake_coop_beedle_outbox_save(path, &box));
    FILE* f = fopen(path, "rb"); assert(f != NULL);
    uint8_t version = 0u; assert(fseek(f, 8, SEEK_SET) == 0); assert(fread(&version, 1u, 1u, f) == 1u); assert(fclose(f) == 0);
    assert(version == 2u);

    // Append point and trade requests; all typed fields survive persistence.
    assert(bluewake_coop_beedle_outbox_append(&box, 1u, &op));
    assert(op.operation_id == 2u && op.kind == BLUEWAKE_COOP_BEEDLE_OPERATION_POINT_AWARD && op.delta == 1u);
    assert(bluewake_coop_beedle_outbox_append_transaction(&box,
        BLUEWAKE_COOP_BEEDLE_OPERATION_BUY, 0x31u, 2u, 0xF45u, 180u, 900u, &op));
    assert(op.operation_id == 3u);
    assert(bluewake_coop_beedle_outbox_append_transaction_with_unit_price(
        &box, BLUEWAKE_COOP_BEEDLE_OPERATION_SELL, 0x42u, 1u, 0xF7Cu,
        35u, 35u, 720u, &op));
    assert(op.operation_id == 4u && bluewake_coop_beedle_outbox_validate(&box));
    assert(bluewake_coop_beedle_outbox_save(path, &box));
    BlueWakeCoopBeedleOutbox loaded;
    assert(bluewake_coop_beedle_outbox_load(path, campaign, &loaded));
    assert(loaded.count == 4u && loaded.next_operation_id == 5u);
    assert(loaded.operations[2].kind == BLUEWAKE_COOP_BEEDLE_OPERATION_BUY);
    assert(loaded.operations[2].item_id == 0x31u && loaded.operations[2].quantity == 2u);
    assert(loaded.operations[2].message_id == 0xF45u);
    assert(loaded.operations[2].price == 180u && loaded.operations[2].pre_transaction_rupees == 900u);
    assert(loaded.operations[3].kind == BLUEWAKE_COOP_BEEDLE_OPERATION_SELL);
    assert(loaded.operations[3].item_id == 0x42u && loaded.operations[3].quantity == 1u);
    assert(loaded.operations[3].message_id == 0xF7Cu);
    assert(loaded.operations[3].unit_price == 35u);
    assert(loaded.operations[3].price == 35u && loaded.operations[3].pre_transaction_rupees == 720u);
    BlueWakeCoopBeedleTradePhase phase;
    assert(bluewake_coop_beedle_outbox_get_trade_phase(&loaded, 3u, &phase));
    assert(phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVE_PENDING);
    assert(bluewake_coop_beedle_outbox_get_trade_phase(&loaded, 4u, &phase));
    assert(phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVE_PENDING);
    assert(!bluewake_coop_beedle_outbox_get_trade_phase(&loaded, 2u, &phase));
    assert(!bluewake_coop_beedle_outbox_get_trade_phase(&loaded, 99u, &phase));

    // Phase changes are monotonic, trade-only, and survive v2 persistence.
    assert(bluewake_coop_beedle_outbox_set_trade_phase(&loaded, 3u,
        BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVED));
    assert(bluewake_coop_beedle_outbox_set_trade_phase(&loaded, 3u,
        BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVED)); // idempotent
    assert(!bluewake_coop_beedle_outbox_set_trade_phase(&loaded, 3u,
        BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVE_PENDING));
    // Build a genuine v2 fixture before mutating its legacy zero phase. The
    // outbox is otherwise v3 because operation 4 carries a unit price, and
    // truncating that file as v2 corrupts every record after the first.
    for (uint8_t i = 0u; i < loaded.count; ++i)
        loaded.operations[i].unit_price = 0u;
    assert(bluewake_coop_beedle_outbox_save(path, &loaded));
    assert(bluewake_coop_beedle_outbox_load(path, campaign, &box));
    assert(bluewake_coop_beedle_outbox_get_trade_phase(&box, 3u, &phase));
    assert(phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVED);
    loaded = box;
    assert(bluewake_coop_beedle_outbox_set_trade_phase(&loaded, 3u,
        BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_COMMIT_REQUESTED));
    assert(!bluewake_coop_beedle_outbox_set_trade_phase(&loaded, 3u,
        BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_CANCEL_REQUESTED));
    assert(!bluewake_coop_beedle_outbox_set_trade_phase(&loaded, 2u,
        BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVED));
    assert(!bluewake_coop_beedle_outbox_set_trade_phase(&loaded, 4u,
        (BlueWakeCoopBeedleTradePhase)0));
    assert(bluewake_coop_beedle_outbox_set_trade_phase(&loaded, 4u,
        BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_CANCEL_REQUESTED));
    assert(bluewake_coop_beedle_outbox_save(path, &loaded));
    assert(bluewake_coop_beedle_outbox_load(path, campaign, &box));
    assert(bluewake_coop_beedle_outbox_get_trade_phase(&box, 3u, &phase));
    assert(phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_COMMIT_REQUESTED);
    assert(bluewake_coop_beedle_outbox_get_trade_phase(&box, 4u, &phase));
    assert(phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_CANCEL_REQUESTED);

    // A pre-phase v2 row (reserved byte zero) loads as reserve pending and is
    // rewritten with the normalized phase on the next save.
    make_legacy_zero_trade_phase_v2(path);
    assert(bluewake_coop_beedle_outbox_load(path, campaign, &loaded));
    assert(bluewake_coop_beedle_outbox_get_trade_phase(&loaded, 3u, &phase));
    assert(phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVE_PENDING);
    assert(bluewake_coop_beedle_outbox_save(path, &loaded));

    // A cumulative transport receipt may cover trade ID 3, but must only
    // retire point awards; purchases/sales await a retail completion signal.
    BlueWakeCoopBeedleOutbox receipt_candidate = loaded;
    assert(bluewake_coop_beedle_outbox_acknowledge_points_through(
        &receipt_candidate, 3u));
    assert(receipt_candidate.count == 2u);
    assert(receipt_candidate.operations[0].operation_id == 3u &&
           receipt_candidate.operations[0].kind ==
               BLUEWAKE_COOP_BEEDLE_OPERATION_BUY);
    assert(receipt_candidate.operations[1].operation_id == 4u &&
           receipt_candidate.operations[1].kind ==
               BLUEWAKE_COOP_BEEDLE_OPERATION_SELL);
    // A terminal outcome retires exactly its transaction. It cannot erase a
    // later sale or an interleaved point award from the durable replay queue.
    assert(bluewake_coop_beedle_outbox_append(&receipt_candidate, 2u, &op));
    assert(op.operation_id == 5u);
    assert(bluewake_coop_beedle_outbox_acknowledge_trade(
        &receipt_candidate, 3u));
    assert(receipt_candidate.count == 2u);
    assert(receipt_candidate.operations[0].operation_id == 4u &&
           receipt_candidate.operations[0].kind ==
               BLUEWAKE_COOP_BEEDLE_OPERATION_SELL);
    assert(receipt_candidate.operations[1].operation_id == 5u &&
           receipt_candidate.operations[1].kind ==
               BLUEWAKE_COOP_BEEDLE_OPERATION_POINT_AWARD);
    assert(!bluewake_coop_beedle_outbox_acknowledge_trade(
        &receipt_candidate, 5u));

    // Invalid transaction shapes are rejected without mutating the queue.
    BlueWakeCoopBeedleOutbox before = box;
    assert(!bluewake_coop_beedle_outbox_append_transaction(&box,
        BLUEWAKE_COOP_BEEDLE_OPERATION_BUY, 0u, 1u, 0xF45u, 2u, 3u, &op));
    assert(!bluewake_coop_beedle_outbox_append_transaction(&box,
        BLUEWAKE_COOP_BEEDLE_OPERATION_BUY, 1u, 0u, 0xF45u, 2u, 3u, &op));
    assert(!bluewake_coop_beedle_outbox_append_transaction(&box,
        BLUEWAKE_COOP_BEEDLE_OPERATION_SELL, 1u, 1u, 0xF7Cu, 2u, 10000u, &op));
    assert(!bluewake_coop_beedle_outbox_append_transaction(&box,
        BLUEWAKE_COOP_BEEDLE_OPERATION_BUY, 256u, 1u, 0xF45u, 2u, 3u, &op));
    assert(!bluewake_coop_beedle_outbox_append_transaction(&box,
        BLUEWAKE_COOP_BEEDLE_OPERATION_BUY, 1u, 256u, 0xF45u, 2u, 3u, &op));
    assert(!bluewake_coop_beedle_outbox_append_transaction(&box,
        BLUEWAKE_COOP_BEEDLE_OPERATION_BUY, 1u, 1u, 0xF7Cu, 2u, 3u, &op));
    assert(!bluewake_coop_beedle_outbox_append_transaction(&box,
        BLUEWAKE_COOP_BEEDLE_OPERATION_SELL, 1u, 1u, 0xF45u, 2u, 3u, &op));
    assert(!bluewake_coop_beedle_outbox_append_transaction(&box,
        BLUEWAKE_COOP_BEEDLE_OPERATION_BUY, 1u, 1u, 0xF45u, 5001u, 3u, &op));
    assert(memcmp(&before, &box, sizeof(box)) == 0);

    // Ack is durable only after caller saves the candidate; replay IDs persist.
    assert(bluewake_coop_beedle_outbox_acknowledge(&box, 3u));
    assert(box.count == 1u && box.operations[0].operation_id == 4u);
    assert(bluewake_coop_beedle_outbox_save(path, &box));
    assert(bluewake_coop_beedle_outbox_load(path, campaign, &loaded));
    assert(loaded.count == 1u && loaded.operations[0].operation_id == 4u);
    assert(!bluewake_coop_beedle_outbox_load(path, other_campaign, &loaded));

    // CRC corruption and a semantically invalid but CRC-correct v2 file fail.
    flip_file_byte(path, HEADER_SIZE + 8);
    assert(!bluewake_coop_beedle_outbox_load(path, campaign, &loaded));
    assert(bluewake_coop_beedle_outbox_save(path, &box));
    make_semantically_invalid_v2(path);
    assert(!bluewake_coop_beedle_outbox_load(path, campaign, &loaded));
    remove(path);
    puts("coop Beedle durable outbox tests passed");
    return 0;
}
