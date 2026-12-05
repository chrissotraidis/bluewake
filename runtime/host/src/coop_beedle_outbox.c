// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_beedle_outbox.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <fcntl.h>
#include <unistd.h>
#endif

enum {
    HEADER_SIZE = 40u,
    V1_RECORD_SIZE = 9u,
    V2_RECORD_SIZE = 25u,
    V3_RECORD_SIZE = 27u,
    V1_FILE_SIZE = HEADER_SIZE + BLUEWAKE_COOP_BEEDLE_OUTBOX_CAPACITY * V1_RECORD_SIZE,
    V2_FILE_SIZE = HEADER_SIZE + BLUEWAKE_COOP_BEEDLE_OUTBOX_CAPACITY * V2_RECORD_SIZE,
    V3_FILE_SIZE = HEADER_SIZE + BLUEWAKE_COOP_BEEDLE_OUTBOX_CAPACITY * V3_RECORD_SIZE
};
static const uint8_t kMagic[8] = {'B','W','B','E','E','D','L','E'};

static void put_u16(uint8_t* p, uint16_t v) {
    p[0] = (uint8_t)(v >> 8u); p[1] = (uint8_t)v;
}
static uint16_t get_u16(const uint8_t* p) {
    return (uint16_t)(((uint16_t)p[0] << 8u) | p[1]);
}
static void put_u32(uint8_t* p, uint32_t v) {
    p[0] = (uint8_t)(v >> 24u); p[1] = (uint8_t)(v >> 16u);
    p[2] = (uint8_t)(v >> 8u); p[3] = (uint8_t)v;
}
static uint32_t get_u32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24u) | ((uint32_t)p[1] << 16u) |
           ((uint32_t)p[2] << 8u) | (uint32_t)p[3];
}
static void put_u64(uint8_t* p, uint64_t v) {
    for (unsigned i = 0; i < 8u; ++i) p[i] = (uint8_t)(v >> (56u - i * 8u));
}
static uint64_t get_u64(const uint8_t* p) {
    uint64_t v = 0u;
    for (unsigned i = 0; i < 8u; ++i) v = (v << 8u) | p[i];
    return v;
}
static uint32_t file_crc32(const uint8_t* data, size_t size) {
    uint32_t crc = UINT32_C(0xFFFFFFFF);
    for (size_t i = 0; i < size; ++i) {
        const uint8_t b = i >= 20u && i < 24u ? 0u : data[i];
        crc ^= b;
        for (unsigned bit = 0; bit < 8u; ++bit)
            crc = (crc >> 1u) ^ (UINT32_C(0xEDB88320) &
                (uint32_t)-(int32_t)(crc & 1u));
    }
    return ~crc;
}
static bool campaign_valid(const uint8_t id[16]) {
    static const uint8_t zero[16] = {0};
    return id != NULL && memcmp(id, zero, sizeof(zero)) != 0;
}
static bool trade_message_is_sale(uint16_t id) {
    switch (id) {
    case 0x0F7Cu: case 0x0F84u: case 0x0F89u: case 0x0F8Eu:
    case 0x0F93u: case 0x0F98u: case 0x0F9Du: case 0x0FD3u:
        return true;
    default: return false;
    }
}
static bool trade_message_valid(uint16_t id) {
    if (trade_message_is_sale(id)) return true;
    switch (id) {
    case 0x0F45u: case 0x0F46u: case 0x0F47u: case 0x0F68u:
    case 0x0F6Au: case 0x0F6Cu: case 0x0F6Eu: case 0x2F4Du:
    case 0x2F4Eu: case 0x2F4Fu: case 0x2F73u: case 0x2F75u:
    case 0x2F77u:
        return true;
    default: return false;
    }
}
static bool operation_valid(const BlueWakeCoopBeedleOperation* op) {
    if (op == NULL || op->operation_id == 0u) return false;
    switch (op->kind) {
    case BLUEWAKE_COOP_BEEDLE_OPERATION_POINT_AWARD:
        return op->delta != 0u && op->quantity == op->delta && op->message_id == 0u &&
               op->item_id == 0u && op->price == 0u && op->unit_price == 0u &&
               op->pre_transaction_rupees == 0u && op->trade_phase == 0;
    case BLUEWAKE_COOP_BEEDLE_OPERATION_BUY:
    case BLUEWAKE_COOP_BEEDLE_OPERATION_SELL:
        return op->delta == 0u && op->item_id != 0u && op->item_id <= 255u &&
               op->quantity != 0u && op->quantity <= 255u && op->price != 0u &&
               op->pre_transaction_rupees <= 5000u && op->price <= 5000u &&
               trade_message_valid(op->message_id) &&
               (op->kind == BLUEWAKE_COOP_BEEDLE_OPERATION_SELL ||
                op->unit_price == 0u) && op->unit_price <= 5000u &&
               op->trade_phase >= BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVE_PENDING &&
               op->trade_phase <= BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_CANCEL_REQUESTED &&
               (op->kind == BLUEWAKE_COOP_BEEDLE_OPERATION_SELL) ==
                   trade_message_is_sale(op->message_id);
    default: return false;
    }
}

void bluewake_coop_beedle_outbox_init(BlueWakeCoopBeedleOutbox* outbox) {
    if (outbox == NULL) return;
    memset(outbox, 0, sizeof(*outbox));
    outbox->next_operation_id = 1u;
}

bool bluewake_coop_beedle_outbox_validate(const BlueWakeCoopBeedleOutbox* outbox) {
    if (outbox == NULL || outbox->next_operation_id == 0u ||
        outbox->count > BLUEWAKE_COOP_BEEDLE_OUTBOX_CAPACITY ||
        !campaign_valid(outbox->campaign_id)) return false;
    uint64_t prior = 0u;
    for (uint8_t i = 0; i < outbox->count; ++i) {
        const BlueWakeCoopBeedleOperation* op = &outbox->operations[i];
        if (!operation_valid(op) || op->operation_id <= prior ||
            op->operation_id >= outbox->next_operation_id) return false;
        prior = op->operation_id;
    }
    for (uint8_t i = outbox->count; i < BLUEWAKE_COOP_BEEDLE_OUTBOX_CAPACITY; ++i) {
        const BlueWakeCoopBeedleOperation* op = &outbox->operations[i];
        if (op->operation_id != 0u || op->kind != 0 || op->item_id != 0u ||
            op->quantity != 0u || op->message_id != 0u || op->price != 0u ||
            op->unit_price != 0u ||
            op->pre_transaction_rupees != 0u || op->delta != 0u) return false;
        if (op->trade_phase != 0) return false;
    }
    return true;
}

bool bluewake_coop_beedle_outbox_append(BlueWakeCoopBeedleOutbox* outbox,
    uint8_t delta, BlueWakeCoopBeedleOperation* operation_out) {
    if (outbox == NULL || operation_out == NULL || delta == 0u ||
        outbox->count >= BLUEWAKE_COOP_BEEDLE_OUTBOX_CAPACITY ||
        outbox->next_operation_id == UINT64_MAX ||
        !bluewake_coop_beedle_outbox_validate(outbox)) return false;
    BlueWakeCoopBeedleOutbox next = *outbox;
    BlueWakeCoopBeedleOperation op = {0};
    op.operation_id = next.next_operation_id++;
    op.kind = BLUEWAKE_COOP_BEEDLE_OPERATION_POINT_AWARD;
    op.delta = delta; op.quantity = delta;
    next.operations[next.count++] = op;
    *outbox = next; *operation_out = op;
    return true;
}

bool bluewake_coop_beedle_outbox_append_transaction(
    BlueWakeCoopBeedleOutbox* outbox, BlueWakeCoopBeedleOperationKind kind,
    uint16_t item_id, uint16_t quantity, uint16_t message_id, uint32_t price,
    uint32_t pre_transaction_rupees, BlueWakeCoopBeedleOperation* operation_out) {
    if (kind == BLUEWAKE_COOP_BEEDLE_OPERATION_SELL) return false;
    return bluewake_coop_beedle_outbox_append_transaction_with_unit_price(
        outbox, kind, item_id, quantity, message_id, price, 0u,
        pre_transaction_rupees, operation_out);
}

bool bluewake_coop_beedle_outbox_append_transaction_with_unit_price(
    BlueWakeCoopBeedleOutbox* outbox, BlueWakeCoopBeedleOperationKind kind,
    uint16_t item_id, uint16_t quantity, uint16_t message_id, uint32_t price,
    uint16_t unit_price, uint32_t pre_transaction_rupees,
    BlueWakeCoopBeedleOperation* operation_out) {
    if (outbox == NULL || operation_out == NULL ||
        (kind != BLUEWAKE_COOP_BEEDLE_OPERATION_BUY &&
         kind != BLUEWAKE_COOP_BEEDLE_OPERATION_SELL) ||
        (kind == BLUEWAKE_COOP_BEEDLE_OPERATION_SELL && unit_price == 0u) ||
        outbox->count >= BLUEWAKE_COOP_BEEDLE_OUTBOX_CAPACITY ||
        outbox->next_operation_id == UINT64_MAX ||
        !bluewake_coop_beedle_outbox_validate(outbox)) return false;
    BlueWakeCoopBeedleOperation op = {0};
    op.operation_id = outbox->next_operation_id;
    op.kind = kind; op.item_id = item_id; op.quantity = quantity;
    op.message_id = message_id;
    op.price = price; op.unit_price = unit_price;
    op.pre_transaction_rupees = pre_transaction_rupees;
    op.trade_phase = BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVE_PENDING;
    if (!operation_valid(&op)) return false;
    BlueWakeCoopBeedleOutbox next = *outbox;
    ++next.next_operation_id;
    next.operations[next.count++] = op;
    *outbox = next; *operation_out = op;
    return true;
}

bool bluewake_coop_beedle_outbox_acknowledge(BlueWakeCoopBeedleOutbox* outbox,
    uint64_t operation_id) {
    if (outbox == NULL || operation_id == 0u ||
        !bluewake_coop_beedle_outbox_validate(outbox)) return false;
    uint8_t remove = 0u;
    while (remove < outbox->count && outbox->operations[remove].operation_id <= operation_id) ++remove;
    if (remove == 0u) return true;
    outbox->count = (uint8_t)(outbox->count - remove);
    memmove(outbox->operations, outbox->operations + remove,
            (size_t)outbox->count * sizeof(outbox->operations[0]));
    memset(outbox->operations + outbox->count, 0,
           (size_t)remove * sizeof(outbox->operations[0]));
    return true;
}

bool bluewake_coop_beedle_outbox_acknowledge_points_through(
    BlueWakeCoopBeedleOutbox* outbox, uint64_t operation_id) {
    if (outbox == NULL || operation_id == 0u ||
        !bluewake_coop_beedle_outbox_validate(outbox)) return false;
    uint8_t kept = 0u;
    for (uint8_t i = 0u; i < outbox->count; ++i) {
        const BlueWakeCoopBeedleOperation operation = outbox->operations[i];
        if (operation.operation_id <= operation_id &&
            operation.kind == BLUEWAKE_COOP_BEEDLE_OPERATION_POINT_AWARD)
            continue;
        outbox->operations[kept++] = operation;
    }
    const uint8_t removed = (uint8_t)(outbox->count - kept);
    memset(outbox->operations + kept, 0,
           (size_t)removed * sizeof(outbox->operations[0]));
    outbox->count = kept;
    return bluewake_coop_beedle_outbox_validate(outbox);
}

bool bluewake_coop_beedle_outbox_acknowledge_trade(
    BlueWakeCoopBeedleOutbox* outbox, uint64_t operation_id) {
    if (outbox == NULL || operation_id == 0u ||
        !bluewake_coop_beedle_outbox_validate(outbox)) return false;
    for (uint8_t i = 0u; i < outbox->count; ++i) {
        BlueWakeCoopBeedleOperation* operation = &outbox->operations[i];
        if (operation->operation_id != operation_id) continue;
        if (operation->kind != BLUEWAKE_COOP_BEEDLE_OPERATION_BUY &&
            operation->kind != BLUEWAKE_COOP_BEEDLE_OPERATION_SELL)
            return false;
        memmove(operation, operation + 1,
                (size_t)(outbox->count - i - 1u) * sizeof(*operation));
        --outbox->count;
        memset(&outbox->operations[outbox->count], 0, sizeof(*operation));
        return bluewake_coop_beedle_outbox_validate(outbox);
    }
    return true;
}

bool bluewake_coop_beedle_outbox_get_trade_phase(
    const BlueWakeCoopBeedleOutbox* outbox, uint64_t operation_id,
    BlueWakeCoopBeedleTradePhase* phase_out) {
    if (outbox == NULL || operation_id == 0u || phase_out == NULL ||
        !bluewake_coop_beedle_outbox_validate(outbox)) return false;
    for (uint8_t i = 0; i < outbox->count; ++i) {
        const BlueWakeCoopBeedleOperation* op = &outbox->operations[i];
        if (op->operation_id != operation_id) continue;
        if (op->kind != BLUEWAKE_COOP_BEEDLE_OPERATION_BUY &&
            op->kind != BLUEWAKE_COOP_BEEDLE_OPERATION_SELL) return false;
        *phase_out = op->trade_phase;
        return true;
    }
    return false;
}

bool bluewake_coop_beedle_outbox_set_trade_phase(
    BlueWakeCoopBeedleOutbox* outbox, uint64_t operation_id,
    BlueWakeCoopBeedleTradePhase phase) {
    if (outbox == NULL || operation_id == 0u ||
        phase < BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVE_PENDING ||
        phase > BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_CANCEL_REQUESTED ||
        !bluewake_coop_beedle_outbox_validate(outbox)) return false;
    for (uint8_t i = 0; i < outbox->count; ++i) {
        BlueWakeCoopBeedleOperation* op = &outbox->operations[i];
        if (op->operation_id != operation_id) continue;
        if (op->kind != BLUEWAKE_COOP_BEEDLE_OPERATION_BUY &&
            op->kind != BLUEWAKE_COOP_BEEDLE_OPERATION_SELL) return false;
        if (op->trade_phase == phase) return true;
        const bool allowed =
            (op->trade_phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVE_PENDING &&
             (phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVED ||
              phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_CANCEL_REQUESTED)) ||
            (op->trade_phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVED &&
             (phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_COMMIT_REQUESTED ||
              phase == BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_CANCEL_REQUESTED));
        if (!allowed) return false;
        op->trade_phase = phase;
        return bluewake_coop_beedle_outbox_validate(outbox);
    }
    return false;
}

bool bluewake_coop_beedle_outbox_save(const char* path,
    const BlueWakeCoopBeedleOutbox* outbox) {
    if (path == NULL || path[0] == '\0' || !bluewake_coop_beedle_outbox_validate(outbox)) return false;
    bool has_unit_price = false;
    for (uint8_t i = 0u; i < outbox->count; ++i)
        if (outbox->operations[i].unit_price != 0u) has_unit_price = true;
    const uint8_t file_version = has_unit_price ? 3u : 2u;
    const size_t record_size = has_unit_price ? V3_RECORD_SIZE : V2_RECORD_SIZE;
    const size_t file_size = has_unit_price ? V3_FILE_SIZE : V2_FILE_SIZE;
    const size_t path_len = strlen(path);
    if (path_len > 4000u) return false;
    char* temporary = (char*)malloc(path_len + 5u);
    uint8_t* bytes = (uint8_t*)calloc(1u, V3_FILE_SIZE);
    if (temporary == NULL || bytes == NULL) { free(temporary); free(bytes); return false; }
    memcpy(temporary, path, path_len); memcpy(temporary + path_len, ".tmp", 5u);
    memcpy(bytes, kMagic, sizeof(kMagic)); bytes[8] = file_version; bytes[9] = outbox->count;
    put_u64(bytes + 10u, outbox->next_operation_id);
    memcpy(bytes + 24u, outbox->campaign_id, 16u);
    for (uint8_t i = 0; i < outbox->count; ++i) {
        uint8_t* row = bytes + HEADER_SIZE + (size_t)i * record_size;
        const BlueWakeCoopBeedleOperation* op = &outbox->operations[i];
        put_u64(row, op->operation_id); row[8] = (uint8_t)op->kind;
        put_u16(row + 9u, op->item_id); put_u16(row + 11u, op->quantity);
        put_u32(row + 13u, op->price); put_u32(row + 17u, op->pre_transaction_rupees);
        put_u16(row + 21u, op->message_id); row[23] = op->delta;
        row[24] = (uint8_t)op->trade_phase;
        if (has_unit_price) put_u16(row + 25u, op->unit_price);
    }
    const uint32_t crc = file_crc32(bytes, file_size); put_u32(bytes + 20u, crc);
    bool ok = false;
#if defined(_WIN32)
    HANDLE file = CreateFileA(temporary, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file != INVALID_HANDLE_VALUE) {
        DWORD written = 0u;
        ok = WriteFile(file, bytes, (DWORD)file_size, &written, NULL) != 0 && written == file_size && FlushFileBuffers(file) != 0;
        CloseHandle(file);
        if (ok) ok = MoveFileExA(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    }
#else
    int fd = open(temporary, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd >= 0) {
        size_t done = 0u;
        while (done < file_size) { ssize_t n = write(fd, bytes + done, file_size - done); if (n <= 0) { if (errno == EINTR) continue; break; } done += (size_t)n; }
        ok = done == file_size && fsync(fd) == 0;
        if (close(fd) != 0) ok = false;
        if (ok) ok = rename(temporary, path) == 0;
    }
#endif
    if (!ok) remove(temporary);
    free(temporary); free(bytes); return ok;
}

static bool read_exact_file(const char* path, uint8_t* bytes, size_t expected) {
    FILE* f = fopen(path, "rb"); if (f == NULL) return false;
    size_t got = fread(bytes, 1u, expected, f); int extra = fgetc(f);
    bool no_error = ferror(f) == 0;
    bool closed = fclose(f) == 0;
    bool ok = no_error && closed && got == expected && extra == EOF;
    return ok;
}

bool bluewake_coop_beedle_outbox_load(const char* path,
    const uint8_t campaign_id[16], BlueWakeCoopBeedleOutbox* outbox) {
    if (path == NULL || path[0] == '\0' || !campaign_valid(campaign_id) || outbox == NULL) return false;
    FILE* probe = fopen(path, "rb");
    if (probe == NULL) {
        if (errno != ENOENT) return false;
        bluewake_coop_beedle_outbox_init(outbox); memcpy(outbox->campaign_id, campaign_id, 16u); return true;
    }
    fclose(probe);
    uint8_t* bytes = (uint8_t*)malloc(V3_FILE_SIZE);
    if (bytes == NULL) return false;
    bool ok = false; size_t size = 0u;
    // Read the version prefix first so v1 remains accepted at its original size.
    FILE* f = fopen(path, "rb");
    if (f != NULL) {
        uint8_t prefix[9];
        if (fread(prefix, 1u, sizeof(prefix), f) == sizeof(prefix) && memcmp(prefix, kMagic, 8u) == 0) {
            if (prefix[8] == 1u) size = V1_FILE_SIZE;
            else if (prefix[8] == 2u) size = V2_FILE_SIZE;
            else if (prefix[8] == 3u) size = V3_FILE_SIZE;
        }
        fclose(f);
    }
    if (size != 0u && read_exact_file(path, bytes, size)) {
        const size_t record_size = bytes[8] == 1u ? V1_RECORD_SIZE :
            bytes[8] == 2u ? V2_RECORD_SIZE : V3_RECORD_SIZE;
        const uint32_t expected_crc = get_u32(bytes + 20u);
        ok = memcmp(bytes, kMagic, 8u) == 0 && bytes[9] <= BLUEWAKE_COOP_BEEDLE_OUTBOX_CAPACITY &&
             bytes[18] == 0u && bytes[19] == 0u &&
             expected_crc == file_crc32(bytes, size) && memcmp(bytes + 24u, campaign_id, 16u) == 0;
        if (ok) {
            BlueWakeCoopBeedleOutbox temp; bluewake_coop_beedle_outbox_init(&temp);
            temp.count = bytes[9]; temp.next_operation_id = get_u64(bytes + 10u);
            memcpy(temp.campaign_id, bytes + 24u, 16u);
            for (uint8_t i = 0; i < temp.count; ++i) {
                const uint8_t* row = bytes + HEADER_SIZE + (size_t)i * record_size;
                BlueWakeCoopBeedleOperation* op = &temp.operations[i];
                op->operation_id = get_u64(row);
                if (bytes[8] == 1u) { op->kind = BLUEWAKE_COOP_BEEDLE_OPERATION_POINT_AWARD; op->delta = row[8]; op->quantity = row[8]; }
                else {
                    op->kind = (BlueWakeCoopBeedleOperationKind)row[8];
                    op->item_id = get_u16(row + 9u);
                    op->quantity = get_u16(row + 11u);
                    op->price = get_u32(row + 13u);
                    op->pre_transaction_rupees = get_u32(row + 17u);
                    op->message_id = get_u16(row + 21u);
                    op->delta = row[23];
                    if (bytes[8] >= 3u)
                        op->unit_price = get_u16(row + 25u);
                    if (op->kind == BLUEWAKE_COOP_BEEDLE_OPERATION_BUY ||
                        op->kind == BLUEWAKE_COOP_BEEDLE_OPERATION_SELL) {
                        op->trade_phase = row[24] == 0u ?
                            BLUEWAKE_COOP_BEEDLE_TRADE_PHASE_RESERVE_PENDING :
                            (BlueWakeCoopBeedleTradePhase)row[24];
                    } else if (row[24] != 0u) {
                        ok = false;
                    }
                }
            }
            if (ok) ok = bluewake_coop_beedle_outbox_validate(&temp);
            if (ok) *outbox = temp;
        }
    }
    free(bytes); return ok;
}
