// SPDX-License-Identifier: GPL-3.0-or-later
// The numbers a performance overlay shows (perf_monitor.c): the frame rate and
// frame times of the presents, and the machine's CPU, memory and graphics card
// load, temperatures, power and clocks. A value the machine does not give is
// negative, and the overlay prints "-" for it.
//
// The frame numbers come from the presents themselves (bw_perf_present, once per
// drawn frame); the machine is sampled twice a second from there, and only while
// the overlay is on, so leaving it off costs one comparison per frame.
#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BW_PERF_HISTORY 120 // frame times kept for the graph

// Off, the frame rate alone (Aurora draws that one), or the full panel.
enum { BW_PERF_OFF = 0, BW_PERF_FPS = 1, BW_PERF_FULL = 2 };

typedef struct {
    // The presents of the last half second, and the frame times kept for the graph (oldest first).
    float fps, frame_ms_avg, frame_ms_max;
    float frame_ms[BW_PERF_HISTORY];
    // The machine, sampled twice a second while the overlay is on.
    char cpu_name[64], gpu_name[96];
    float cpu_total_pct, cpu_temp_c;
    // This process's share of all the machine's processors: 100% is every core
    // busy, so a game on two of eight cores reads 25%, never 200%.
    float cpu_game_pct;
    // The mean clock of the cores and the fastest a core can go: what a platform that will not say how busy it
    // is (a phone: /proc/stat is denied to apps) does say about the same thing.
    float cpu_clock_mhz, cpu_clock_max_mhz;
    float ram_used_mb, ram_total_mb, ram_game_mb;
    float gpu_pct, gpu_temp_c, gpu_power_w, gpu_clock_mhz, vram_used_mb, vram_total_mb;
    // The memory above is the machine's own, shared with the card (an APU's GTT), not a
    // card's own: the panel labels the row for it (#535).
    bool vram_shared;
} BwPerfStats;

// One card's counters as the scan found them: whether each file is there at all, beside
// what it reads. A card with no such files is not a candidate; a card whose files read 0
// is — an idle card, or an APU whose VRAM is a carve-out it does not use (#535).
typedef struct {
    bool has_vram_total, has_busy;
    unsigned long long vram_total, busy;
} BwPerfCardProbe;

// Which probe's card the panel reports, or -1: the first with memory of its own (a
// discrete card beside an APU), then the first that publishes the counters at all.
int bw_perf_card_choice(const BwPerfCardProbe* probes, int count);

// One Windows DXGI adapter as enumeration found it: software flag, dedicated
// and shared memory pools, and QueryVideoMemoryInfo readings for local (VRAM
// or carve-out) and non-local (shared system) segments (#535).
typedef struct {
    bool is_software;
    unsigned long long dedicated_bytes;
    unsigned long long shared_bytes;
    unsigned long long local_used_bytes;
    unsigned long long local_budget_bytes;
    unsigned long long nonlocal_used_bytes;
    unsigned long long nonlocal_budget_bytes;
    bool has_local_usage;
    bool has_nonlocal_usage;
} BwPerfDxgiProbe;

// Resolved GPU memory for the panel: MB used and total (negative when
// unavailable), and whether it is shared system memory (APU / unified).
typedef struct {
    float used_mb;
    float total_mb;
    bool shared;
} BwPerfGpuMemory;

// Pick the best hardware DXGI adapter (largest dedicated VRAM first, then
// largest shared pool), or -1 if no hardware adapter is present.
int bw_perf_dxgi_adapter_choice(const BwPerfDxgiProbe* probes, int count);

// Resolve dedicated VRAM vs shared GPU memory for a chosen DXGI adapter.
// Integrated GPUs (dedicated carve-out <= 512 MiB) report shared memory as SHARED.
BwPerfGpuMemory bw_perf_dxgi_memory(const BwPerfDxgiProbe* probe);

// Match a Windows PDH GPU Engine instance name against a DXGI adapter LUID
// ("luid_0xHHHHHHHH_0xLLLLLLLL", case-insensitive).
bool bw_perf_pdh_matches_luid(const char* instance_name, unsigned high_part, unsigned low_part);

// Sum valid non-negative GPU 3D engine utilization samples (clamped to 0..100),
// or -1 when no valid sample is present.
float bw_perf_gpu_engine_sum(const double* values, int count);

// System CPU busy percentage from two (total, idle) tick snapshots, or -1
// when the counter did not advance or wrapped backwards.
float bw_perf_cpu_delta_pct(unsigned long long total_now, unsigned long long idle_now,
                            unsigned long long total_prev, unsigned long long idle_prev);

// macOS used RAM in bytes from Mach VM counters (internal - purgeable +
// wired + compressed), safely clamped to total_bytes.
unsigned long long bw_perf_mac_vm_used_bytes(unsigned long long internal_pages,
                                             unsigned long long purgeable_pages,
                                             unsigned long long wired_pages,
                                             unsigned long long compressed_pages,
                                             unsigned long long page_size,
                                             unsigned long long total_bytes);

// macOS GPU memory resolution: dedicated VRAM when the accelerator reports a
// non-zero dedicated total, otherwise unified/shared system memory.
BwPerfGpuMemory bw_perf_mac_gpu_memory(bool has_vram_used, unsigned long long vram_used_bytes,
                                       unsigned long long vram_total_mb, bool has_sys_used,
                                       unsigned long long sys_used_bytes,
                                       unsigned long long system_ram_bytes);

// Copy src into dst, stripping leading and trailing ASCII whitespace.
void bw_perf_trim_spaces(char* dst, size_t dst_size, const char* src);

// A stored setting ("off", "fps", "full") as the mode, and the mode as it is stored.
int bw_perf_mode_of(const char* value);
const char* bw_perf_mode_value(int mode);

// Start again: no frame time from before, and the machine sampled at once.
void bw_perf_reset(void);
// A frame was drawn (the overlay's own clock).
void bw_perf_present(unsigned long long now_ns);
// The latest numbers.
void bw_perf_snapshot(BwPerfStats* out);

// Pure, shared with the test: a rate from frames seen over a time, the average
// of the frame times, and a percentage from two readings of a counter.
float bw_perf_rate(unsigned long long frames, unsigned long long ns);
float bw_perf_average(const float* values, int count);
float bw_perf_percent(unsigned long long current, unsigned long long previous, unsigned long long wall_ns);

#ifdef __cplusplus
}
#endif
