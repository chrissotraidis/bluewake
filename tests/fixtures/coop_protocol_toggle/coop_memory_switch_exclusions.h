/* Synthetic switch table used by coop_protocol_test only. */
#ifndef BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_H
#define BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_H

#include <stdint.h>

#define BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_GENERATED 1
#define BLUEWAKE_COOP_STAGE_SWITCH_TABLE_GENERATED 1
#define BLUEWAKE_COOP_SWITCH_STAGE_COUNT 1u

static const uint8_t bluewake_coop_memory_switch_exclusions[16][16] = {{0}};

typedef struct BlueWakeCoopStageSwitchTable {
    uint8_t stage_name[8];
    uint8_t save_slot;
    uint32_t memory_words[4];
    uint32_t dan_words[2];
    uint16_t zone_words[64][3];
    uint32_t toggle_memory_words[2];
} BlueWakeCoopStageSwitchTable;

static const BlueWakeCoopStageSwitchTable
bluewake_coop_stage_switch_table[BLUEWAKE_COOP_SWITCH_STAGE_COUNT] = {
    {{'M', '_', 'N', 'e', 'w', 'D', '2', 0u}, 3u, {0u}, {0u, 0u}, {{0u}},
     {0u, UINT32_C(0x10000000)}},
};

#endif
