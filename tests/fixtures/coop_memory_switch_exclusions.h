/* Minimal synthetic switch table for protocol/world unit tests. */
#ifndef BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_H
#define BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_H
#define BLUEWAKE_COOP_MEMORY_SWITCH_EXCLUSIONS_GENERATED 1
#define BLUEWAKE_COOP_STAGE_SWITCH_TABLE_GENERATED 1
#define BLUEWAKE_COOP_SWITCH_STAGE_COUNT 1u
static const unsigned char bluewake_coop_memory_switch_exclusions[16][16] = {{0}};
typedef struct BlueWakeCoopStageSwitchTable {
    unsigned char stage_name[8];
    unsigned char save_slot;
    unsigned int memory_words[4];
    unsigned int dan_words[2];
    unsigned short zone_words[64][3];
    unsigned int toggle_memory_words[2];
} BlueWakeCoopStageSwitchTable;
static const BlueWakeCoopStageSwitchTable
bluewake_coop_stage_switch_table[BLUEWAKE_COOP_SWITCH_STAGE_COUNT] = {
    {{'M', '_', 'N', 'e', 'w', 'D', '2', 0}, 6u, {0u}, {0u, 0u}, {{0}},
     {0u, 0x10000000u}},
};
#endif
