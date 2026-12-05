/* Synthetic stage map for cooperative progress unit tests only. */
#ifndef BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_H
#define BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_H

#include <stdint.h>

#define BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_GENERATED 1
#define BLUEWAKE_COOP_STAGE_SWITCH_TABLE_GENERATED 1
#define BLUEWAKE_COOP_SWITCH_STAGE_COUNT 4u

static const uint8_t bluewake_coop_memory_switch_exclusions[16][16] = {
    [3] = {[7] = 0x6Fu},
    // Synthetic Cave01/Cave02 fixture stages also default-deny legacy memory
    // switches. Tests must add any exact synthetic memory-switch case they
    // exercise instead of inheriting an all-enabled row.
    [12] = {0x7Eu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
            0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu},
    [15] = {0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu,
            0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu, 0xFFu},
};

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
    {{'C', 'a', 'v', 'e', '0', '1', 0u, 0u}, 12u, {0u}, {1u, 0u},
     {[0] = {0u, 0u, 0x10u}}, {0u, 0u}},
    {{'C', 'a', 'v', 'e', '0', '2', 0u, 0u}, 12u, {0x81u}, {0u, 0u},
     {[0] = {0u, 0u, 0xF0u}}, {0u, 0u}},
    {{'M', '_', 'N', 'e', 'w', 'D', '2', 0u}, 3u,
     {0u, 0x90000000u, 0u, 0u},
     {1u, 0u}, {{0u}},
     {0u, 0u}},
    {{'K', '_', 'T', 'e', 's', 't', '2', 0u}, 15u, {0u}, {0u, 0u}, {{0u}},
     {0x00000300u, 0u}},
};

#endif
