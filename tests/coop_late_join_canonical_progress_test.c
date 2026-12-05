// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "coop_protocol.h"

// A late join receives one canonical progress snapshot repeated across every
// world-object page. Keep the unlocked door on page two so this catches a
// replay that accidentally couples canonical inventory/progression to page 0.
int main(void) {
    static BlueWakeCoopFrame frame;
    static BlueWakeCoopWorldObject objects[257];
    static BlueWakeCoopFramePageEncoder encoder;
    static uint8_t packet[BLUEWAKE_COOP_MAX_FRAME_PACKET_SIZE];
    static BlueWakeCoopFrame received;

    memset(&frame, 0, sizeof(frame));
    memset(objects, 0, sizeof(objects));
    frame.frame = 1u;
    frame.progress.ready = 1u;
    frame.progress.item_ownership_flags[0] = 0x80u;
    frame.progress.collectible_flags[3] = 0x42u;
    frame.progress.letter_registers[7] = 3u;
    frame.progress.shared_event_registers[11] = 0xA5u;
    frame.progress.item_slots[8] = 0x20u;
    frame.progress.stage_keys[12] = 2u;
    frame.progress.rupees = 0x1234u;
    frame.progress.bag_items[9] = 0x37u;
    frame.progress.bag_counts[9] = 4u;
    frame.progress.resources[2] = 17u;
    frame.progress.switch_sample_ready = 1u;
    frame.progress.switch_save_slot = 3u;
    memcpy(frame.progress.switch_stage_name, "M_NewD2", 7u);
    frame.progress.dan_switches[1] = 0x80402010u;
    frame.progress.zone_switches[63][2] = 0x4102u;

    for (uint16_t i = 0u; i < 257u; ++i) {
        objects[i].entity_id = (uint64_t)i + 1u;
        objects[i].revision = 1u;
        objects[i].kind = BLUEWAKE_COOP_WORLD_MUTABLE_STATE;
        objects[i].room = 0;
        memcpy(objects[i].stage_name, "M_NewD2", 7u);
    }
    objects[256].kind = BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED;
    objects[256].room = 1;
    objects[256].source_parameters =
        BLUEWAKE_COOP_DOOR_SWITCH_METADATA_PACK(0x3Cu, 0u);

    assert(bluewake_coop_frame_page_encoder_init(
        &encoder, &frame, objects, 257u));
    assert(encoder.world_object_page_count == 2u);

    const size_t packet_size = bluewake_coop_encode_frame_page(
        packet, sizeof(packet), &encoder, 1u, 0u);
    assert(packet_size != 0u);
    memset(&received, 0, sizeof(received));
    assert(bluewake_coop_decode_frame(packet, packet_size, &received));

    assert(received.world_object_page_index == 1u);
    assert(received.world_object_page_count == 2u);
    assert(received.world_object_total_count == 257u);
    assert(received.world_object_count == 1u);
    assert(received.world_objects[0].entity_id == objects[256].entity_id);
    assert(received.world_objects[0].kind ==
           BLUEWAKE_COOP_WORLD_DOOR_UNLOCKED);
    assert(received.world_objects[0].source_parameters ==
           objects[256].source_parameters);
    assert(received.progress.item_ownership_flags[0] == 0x80u);
    assert(received.progress.collectible_flags[3] == 0x42u);
    assert(received.progress.letter_registers[7] == 3u);
    assert(received.progress.shared_event_registers[11] == 0xA5u);
    assert(received.progress.item_slots[8] == 0x20u);
    assert(received.progress.stage_keys[12] == 2u);
    assert(received.progress.rupees == 0x1234u);
    assert(received.progress.bag_items[9] == 0x37u);
    assert(received.progress.bag_counts[9] == 4u);
    assert(received.progress.resources[2] == 17u);
    assert(received.progress.switch_sample_ready == 1u);
    assert(received.progress.switch_save_slot == 3u);
    assert(memcmp(received.progress.switch_stage_name, "M_NewD2", 7u) == 0);
    assert(received.progress.dan_switches[1] == 0x80402010u);
    assert(received.progress.zone_switches[63][2] == 0x4102u);
    assert(bluewake_coop_progress_content_equal(
        &frame.progress, &received.progress));

    puts("Late-join page 2 preserves canonical progression, stage switches, and unlocked door: PASS");
    return 0;
}
