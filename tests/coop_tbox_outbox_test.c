// SPDX-License-Identifier: GPL-3.0-or-later
#include "coop_tbox_outbox.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#include <windows.h>
#else
#include <unistd.h>
#endif

static void corrupt_byte(const char* path, long offset) {
    FILE* file = fopen(path, "r+b");
    assert(file != NULL);
    assert(fseek(file, offset, SEEK_SET) == 0);
    const int byte = fgetc(file);
    assert(byte != EOF && fseek(file, offset, SEEK_SET) == 0);
    assert(fputc(byte ^ 0x40, file) != EOF);
    assert(fclose(file) == 0);
}

int main(void) {
    const uint8_t campaign[16] = {
        0x42, 0x57, 0x2D, 0x54, 0x42, 0x4F, 0x58, 0x2D,
        0x43, 0x41, 0x4D, 0x50, 0x41, 0x49, 0x47, 0x4E};
    const uint8_t other_campaign[16] = {
        0x42, 0x57, 0x2D, 0x54, 0x42, 0x4F, 0x58, 0x2D,
        0x4F, 0x54, 0x48, 0x45, 0x52, 0x00, 0x00, 0x01};
    char path[512];
#if defined(_WIN32)
    char temporary[MAX_PATH];
    assert(GetTempPathA((DWORD)sizeof(temporary), temporary) != 0u);
    (void)snprintf(path, sizeof(path), "%sbluewake-tbox-%lu.bin", temporary,
                   (unsigned long)GetCurrentProcessId());
#else
    (void)snprintf(path, sizeof(path), "/tmp/bluewake-tbox-%ld.bin",
                   (long)getpid());
#endif
    (void)remove(path);

    BlueWakeCoopTboxOutbox outbox;
    assert(bluewake_coop_tbox_outbox_load(path, campaign, &outbox));
    assert(outbox.count == 0u && bluewake_coop_tbox_outbox_validate(&outbox));

    BlueWakeCoopWorldEvent receipt = {0};
    receipt.event_id = 91u;
    receipt.entity_id = UINT64_C(0xAABBCCDDEEFF0011);
    receipt.observed_revision = 3u;
    receipt.origin_slot = 2u;
    receipt.kind = BLUEWAKE_COOP_WORLD_TBOX_SMALL_KEY_RECEIPT;
    memcpy(receipt.stage_name, "M_NewD2", 7u);
    receipt.room = 4;
    receipt.value = 0x15u;
    receipt.source_parameters = 0x12345678u;
    receipt.award_before_sequence = 100u;
    receipt.award_after_sequence = 101u;
    receipt.award_stage_slot = 12u;
    receipt.award_before_stage_keys = 1u;
    receipt.award_after_stage_keys = 2u;
    assert(bluewake_coop_tbox_outbox_append(&outbox, &receipt));
    assert(bluewake_coop_tbox_outbox_append(&outbox, &receipt));
    assert(outbox.count == 1u);
    assert(bluewake_coop_tbox_outbox_save(path, &outbox));

    BlueWakeCoopTboxOutbox loaded;
    assert(bluewake_coop_tbox_outbox_load(path, campaign, &loaded));
    assert(loaded.count == 1u);
    const BlueWakeCoopWorldEvent* saved = &loaded.events[0];
    assert(saved->event_id == 0u && saved->origin_slot == 0u);
    assert(saved->entity_id == receipt.entity_id &&
           saved->observed_revision == receipt.observed_revision &&
           saved->kind == receipt.kind && saved->value == receipt.value &&
           saved->source_parameters == receipt.source_parameters &&
           saved->award_before_sequence == 100u &&
           saved->award_after_sequence == 101u &&
           saved->award_before_stage_keys == 1u &&
           saved->award_after_stage_keys == 2u);

    BlueWakeCoopWorldEvent pickup = {0};
    pickup.entity_id = UINT64_C(0x1122334455667788);
    pickup.observed_revision = 7u;
    pickup.kind = BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT;
    memcpy(pickup.stage_name, "sea", 3u);
    pickup.room = 13;
    pickup.value = 0x04u;
    pickup.award_before_sequence = 201u;
    pickup.award_after_sequence = 202u;
    pickup.award_before_rupees = 15u;
    pickup.award_after_rupees = 20u;
    assert(bluewake_coop_tbox_outbox_append(&outbox, &pickup));
    assert(bluewake_coop_tbox_outbox_append(&outbox, &pickup));
    assert(outbox.count == 2u);
    assert(bluewake_coop_tbox_outbox_save(path, &outbox));
    assert(bluewake_coop_tbox_outbox_load(path, campaign, &loaded));
    assert(loaded.count == 2u);
    bool found_pickup = false;
    for (uint8_t i = 0u; i < loaded.count; ++i) {
        if (loaded.events[i].kind ==
                BLUEWAKE_COOP_WORLD_PICKUP_AWARD_RECEIPT) {
            found_pickup = loaded.events[i].entity_id == pickup.entity_id &&
                loaded.events[i].award_before_sequence == 201u &&
                loaded.events[i].award_after_sequence == 202u &&
                loaded.events[i].award_before_rupees == 15u &&
                loaded.events[i].award_after_rupees == 20u;
        }
    }
    assert(found_pickup);
    assert(bluewake_coop_tbox_outbox_acknowledge(&loaded, &pickup));
    assert(loaded.count == 1u);
    assert(bluewake_coop_tbox_outbox_save(path, &loaded));
    assert(bluewake_coop_tbox_outbox_load(path, campaign, &loaded));
    assert(loaded.count == 1u &&
           loaded.events[0].kind == receipt.kind &&
           loaded.events[0].entity_id == receipt.entity_id);
    assert(!bluewake_coop_tbox_outbox_load(path, other_campaign, &loaded));

    BlueWakeCoopWorldEvent changed = receipt;
    changed.award_after_stage_keys = 3u;
    assert(bluewake_coop_tbox_outbox_acknowledge(&loaded, &changed));
    assert(loaded.count == 1u);
    assert(bluewake_coop_tbox_outbox_acknowledge(&loaded, &receipt));
    assert(loaded.count == 0u && bluewake_coop_tbox_outbox_validate(&loaded));
    assert(bluewake_coop_tbox_outbox_save(path, &loaded));
    assert(bluewake_coop_tbox_outbox_load(path, campaign, &loaded));
    assert(loaded.count == 0u);
    corrupt_byte(path, 50L);
    assert(!bluewake_coop_tbox_outbox_load(path, campaign, &loaded));
    (void)remove(path);
    return 0;
}
