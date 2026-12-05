// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_tbox_outbox.h"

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
    HEADER_SIZE = 32u,
    RECORD_SIZE = BLUEWAKE_COOP_WORLD_EVENT_PACKET_SIZE,
    FILE_SIZE = HEADER_SIZE + BLUEWAKE_COOP_TBOX_OUTBOX_CAPACITY * RECORD_SIZE,
    CRC_OFFSET = 12u
};

static const uint8_t kMagic[8] = {'B','W','T','B','O','X','0','1'};

static void put_u32(uint8_t* p, uint32_t value) {
    p[0] = (uint8_t)(value >> 24u);
    p[1] = (uint8_t)(value >> 16u);
    p[2] = (uint8_t)(value >> 8u);
    p[3] = (uint8_t)value;
}

static uint32_t get_u32(const uint8_t* p) {
    return ((uint32_t)p[0] << 24u) | ((uint32_t)p[1] << 16u) |
           ((uint32_t)p[2] << 8u) | (uint32_t)p[3];
}

static uint32_t file_crc32(const uint8_t* bytes, size_t size) {
    uint32_t crc = UINT32_C(0xFFFFFFFF);
    for (size_t i = 0u; i < size; ++i) {
        const uint8_t byte = i >= CRC_OFFSET && i < CRC_OFFSET + 4u
            ? 0u : bytes[i];
        crc ^= byte;
        for (unsigned bit = 0u; bit < 8u; ++bit)
            crc = (crc >> 1u) ^
                (UINT32_C(0xEDB88320) & (uint32_t)-(int32_t)(crc & 1u));
    }
    return ~crc;
}

static bool campaign_valid(const uint8_t campaign_id[16]) {
    static const uint8_t zero[16] = {0};
    return campaign_id != NULL &&
        memcmp(campaign_id, zero, sizeof(zero)) != 0;
}

static bool receipt_kind(uint8_t kind) {
    return kind == BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT ||
        kind == BLUEWAKE_COOP_WORLD_TBOX_DUNGEON_ITEM_RECEIPT ||
        kind == BLUEWAKE_COOP_WORLD_TBOX_HEART_RECEIPT ||
        kind == BLUEWAKE_COOP_WORLD_TBOX_EXACT_RECEIPT ||
        kind == BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT;
}

static bool canonical_record(const BlueWakeCoopWorldEvent* event,
                             uint8_t record[RECORD_SIZE]) {
    if (event == NULL || !receipt_kind(event->kind))
        return false;
    BlueWakeCoopWorldEvent canonical = *event;
    canonical.event_id = 1u;
    canonical.origin_slot = 0u;
    return bluewake_coop_encode_world_event(record, RECORD_SIZE,
                                             &canonical) == RECORD_SIZE;
}

static bool same_receipt(const BlueWakeCoopWorldEvent* a,
                         const BlueWakeCoopWorldEvent* b) {
    uint8_t a_record[RECORD_SIZE];
    uint8_t b_record[RECORD_SIZE];
    return canonical_record(a, a_record) &&
        canonical_record(b, b_record) &&
        memcmp(a_record, b_record, sizeof(a_record)) == 0;
}

void bluewake_coop_tbox_outbox_init(BlueWakeCoopTboxOutbox* outbox,
                                    const uint8_t campaign_id[16]) {
    if (outbox == NULL)
        return;
    memset(outbox, 0, sizeof(*outbox));
    if (campaign_id != NULL)
        memcpy(outbox->campaign_id, campaign_id, sizeof(outbox->campaign_id));
}

bool bluewake_coop_tbox_outbox_validate(
    const BlueWakeCoopTboxOutbox* outbox) {
    if (outbox == NULL || !campaign_valid(outbox->campaign_id) ||
        outbox->count > BLUEWAKE_COOP_TBOX_OUTBOX_CAPACITY)
        return false;
    uint8_t record[RECORD_SIZE];
    for (uint8_t i = 0u; i < outbox->count; ++i) {
        const BlueWakeCoopWorldEvent* event = &outbox->events[i];
        if (!canonical_record(event, record) || event->entity_id == 0u ||
            event->observed_revision == 0u ||
            !bluewake_coop_stage_name_valid(event->stage_name))
            return false;
        for (uint8_t j = 0u; j < i; ++j)
            if (same_receipt(event, &outbox->events[j]))
                return false;
    }
    for (uint8_t i = outbox->count;
         i < BLUEWAKE_COOP_TBOX_OUTBOX_CAPACITY; ++i) {
        static const BlueWakeCoopWorldEvent empty = {0};
        if (memcmp(&outbox->events[i], &empty, sizeof(empty)) != 0)
            return false;
    }
    return true;
}

bool bluewake_coop_tbox_outbox_append(
    BlueWakeCoopTboxOutbox* outbox, const BlueWakeCoopWorldEvent* event) {
    if (outbox == NULL || event == NULL || !receipt_kind(event->kind) ||
        event->entity_id == 0u || event->observed_revision == 0u ||
        !bluewake_coop_stage_name_valid(event->stage_name) ||
        !bluewake_coop_tbox_outbox_validate(outbox))
        return false;
    for (uint8_t i = 0u; i < outbox->count; ++i)
        if (same_receipt(event, &outbox->events[i]))
            return true;
    if (outbox->count >= BLUEWAKE_COOP_TBOX_OUTBOX_CAPACITY)
        return false;
    BlueWakeCoopWorldEvent stored = *event;
    stored.event_id = 0u;
    stored.origin_slot = 0u;
    outbox->events[outbox->count++] = stored;
    return true;
}

bool bluewake_coop_tbox_outbox_acknowledge(
    BlueWakeCoopTboxOutbox* outbox, const BlueWakeCoopWorldEvent* event) {
    if (outbox == NULL || event == NULL ||
        !bluewake_coop_tbox_outbox_validate(outbox))
        return false;
    for (uint8_t i = 0u; i < outbox->count; ++i) {
        if (!same_receipt(event, &outbox->events[i]))
            continue;
        --outbox->count;
        if (i < outbox->count)
            memmove(&outbox->events[i], &outbox->events[i + 1u],
                    (size_t)(outbox->count - i) * sizeof(outbox->events[0]));
        memset(&outbox->events[outbox->count], 0,
               sizeof(outbox->events[0]));
        return true;
    }
    return true;
}

bool bluewake_coop_tbox_outbox_save(
    const char* path, const BlueWakeCoopTboxOutbox* outbox) {
    if (path == NULL || path[0] == '\0' || strlen(path) > 4000u ||
        !bluewake_coop_tbox_outbox_validate(outbox))
        return false;
    char* temporary = (char*)malloc(strlen(path) + 5u);
    uint8_t* bytes = (uint8_t*)calloc(1u, FILE_SIZE);
    if (temporary == NULL || bytes == NULL) {
        free(temporary);
        free(bytes);
        return false;
    }
    memcpy(temporary, path, strlen(path));
    memcpy(temporary + strlen(path), ".tmp", 5u);
    memcpy(bytes, kMagic, sizeof(kMagic));
    bytes[8] = 1u;
    bytes[9] = outbox->count;
    memcpy(bytes + 16u, outbox->campaign_id, sizeof(outbox->campaign_id));
    for (uint8_t i = 0u; i < outbox->count; ++i) {
        if (!canonical_record(&outbox->events[i],
                bytes + HEADER_SIZE + (size_t)i * RECORD_SIZE)) {
            free(temporary);
            free(bytes);
            return false;
        }
    }
    put_u32(bytes + CRC_OFFSET, file_crc32(bytes, FILE_SIZE));
    bool ok = false;
#if defined(_WIN32)
    HANDLE file = CreateFileA(temporary, GENERIC_WRITE, 0, NULL,
        CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (file != INVALID_HANDLE_VALUE) {
        DWORD written = 0u;
        ok = WriteFile(file, bytes, FILE_SIZE, &written, NULL) != 0 &&
            written == FILE_SIZE && FlushFileBuffers(file) != 0;
        CloseHandle(file);
        if (ok)
            ok = MoveFileExA(temporary, path,
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
    }
#else
    int fd = open(temporary, O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd >= 0) {
        size_t written = 0u;
        while (written < FILE_SIZE) {
            const ssize_t count = write(fd, bytes + written,
                                        FILE_SIZE - written);
            if (count <= 0) {
                if (errno == EINTR)
                    continue;
                break;
            }
            written += (size_t)count;
        }
        ok = written == FILE_SIZE && fsync(fd) == 0;
        if (close(fd) != 0)
            ok = false;
        if (ok)
            ok = rename(temporary, path) == 0;
    }
#endif
    if (!ok)
        (void)remove(temporary);
    free(temporary);
    free(bytes);
    return ok;
}

static bool read_exact(const char* path, uint8_t bytes[FILE_SIZE]) {
    FILE* file = fopen(path, "rb");
    if (file == NULL)
        return false;
    const size_t count = fread(bytes, 1u, FILE_SIZE, file);
    const int extra = fgetc(file);
    const bool ok = count == FILE_SIZE && extra == EOF && ferror(file) == 0;
    return fclose(file) == 0 && ok;
}

bool bluewake_coop_tbox_outbox_load(
    const char* path, const uint8_t campaign_id[16],
    BlueWakeCoopTboxOutbox* outbox) {
    if (path == NULL || path[0] == '\0' || !campaign_valid(campaign_id) ||
        outbox == NULL)
        return false;
    FILE* probe = fopen(path, "rb");
    if (probe == NULL) {
        if (errno != ENOENT)
            return false;
        bluewake_coop_tbox_outbox_init(outbox, campaign_id);
        return true;
    }
    if (fclose(probe) != 0)
        return false;
    uint8_t* bytes = (uint8_t*)malloc(FILE_SIZE);
    if (bytes == NULL)
        return false;
    bool ok = read_exact(path, bytes) && memcmp(bytes, kMagic, 8u) == 0 &&
        bytes[8] == 1u && bytes[9] <= BLUEWAKE_COOP_TBOX_OUTBOX_CAPACITY &&
        bytes[10] == 0u && bytes[11] == 0u &&
        memcmp(bytes + 16u, campaign_id, 16u) == 0 &&
        get_u32(bytes + CRC_OFFSET) == file_crc32(bytes, FILE_SIZE);
    for (size_t i = 32u; ok && i < HEADER_SIZE; ++i)
        if (bytes[i] != 0u)
            ok = false;
    if (ok) {
        BlueWakeCoopTboxOutbox loaded;
        bluewake_coop_tbox_outbox_init(&loaded, campaign_id);
        loaded.count = bytes[9];
        for (uint8_t i = 0u; ok && i < loaded.count; ++i) {
            const uint8_t* record = bytes + HEADER_SIZE +
                (size_t)i * RECORD_SIZE;
            BlueWakeCoopWorldEvent event;
            ok = bluewake_coop_decode_world_event(
                record, RECORD_SIZE, &event) && receipt_kind(event.kind) &&
                event.entity_id != 0u && event.observed_revision != 0u &&
                bluewake_coop_stage_name_valid(event.stage_name);
            if (ok) {
                event.event_id = 0u;
                event.origin_slot = 0u;
                loaded.events[i] = event;
            }
        }
        for (size_t i = HEADER_SIZE + (size_t)loaded.count * RECORD_SIZE;
             ok && i < FILE_SIZE; ++i)
            if (bytes[i] != 0u)
                ok = false;
        if (ok)
            ok = bluewake_coop_tbox_outbox_validate(&loaded);
        if (ok)
            *outbox = loaded;
    }
    free(bytes);
    return ok;
}
