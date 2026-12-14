// SPDX-License-Identifier: GPL-3.0-or-later
// Cross-platform unit and live-sampling tests for the performance overlay's
// machine counters (perf_monitor.c, #535): Windows DXGI/PDH/CPU selection and
// accounting, macOS Mach/IOKit helpers, and live OS sampling on Mac, Linux and
// Windows.
#ifdef NDEBUG
#undef NDEBUG
#endif

#include "perf_monitor.h"

#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <thread>

namespace {

bool near(float a, float b, float eps = 0.05f) { return std::fabs(a - b) < eps; }

unsigned long long monotonic_ns() {
    const auto now = std::chrono::steady_clock::now().time_since_epoch();
    return static_cast<unsigned long long>(std::chrono::duration_cast<std::chrono::nanoseconds>(now).count());
}

void test_trim_spaces() {
    char buf[32];
    bw_perf_trim_spaces(buf, sizeof buf, "   AMD Ryzen 9 5900X   \r\n");
    assert(std::strcmp(buf, "AMD Ryzen 9 5900X") == 0);

    bw_perf_trim_spaces(buf, sizeof buf, " \t\r\n ");
    assert(buf[0] == '\0');

    bw_perf_trim_spaces(buf, sizeof buf, nullptr);
    assert(buf[0] == '\0');

    char small[6];
    bw_perf_trim_spaces(small, sizeof small, "  Apple M3 Max  ");
    assert(std::strcmp(small, "Apple") == 0);

    // Aliasing dst == src must stay safe.
    std::strcpy(buf, "  Radeon  ");
    bw_perf_trim_spaces(buf, sizeof buf, buf);
    assert(std::strcmp(buf, "Radeon") == 0);

    // Zero-length or null dst must not crash.
    bw_perf_trim_spaces(nullptr, 10, "abc");
    bw_perf_trim_spaces(buf, 0, "abc");
}

void test_cpu_delta_pct() {
    // Regression check for the Windows GetSystemTimes user-time drop:
    // total advanced by 1000, idle by 250 -> 75% busy.
    assert(near(bw_perf_cpu_delta_pct(2000, 500, 1000, 250), 75.f));
    // All idle -> 0%.
    assert(near(bw_perf_cpu_delta_pct(2000, 1250, 1000, 250), 0.f));
    // Fully busy -> 100%.
    assert(near(bw_perf_cpu_delta_pct(2000, 250, 1000, 250), 100.f));
    // Idle jitter slightly above total -> clamped to 0%.
    assert(near(bw_perf_cpu_delta_pct(1100, 400, 1000, 250), 0.f));
    // Non-advancing or reversed counters -> unknown (-1).
    assert(bw_perf_cpu_delta_pct(1000, 250, 1000, 250) < 0.f);
    assert(bw_perf_cpu_delta_pct(900, 250, 1000, 250) < 0.f);
    assert(bw_perf_cpu_delta_pct(2000, 200, 1000, 250) < 0.f);
}

BwPerfDxgiProbe make_dxgi(bool is_software, unsigned long long dedicated_bytes, unsigned long long shared_bytes,
                          bool has_local = false, unsigned long long local_used = 0, unsigned long long local_budget = 0,
                          bool has_nonlocal = false, unsigned long long nonlocal_used = 0,
                          unsigned long long nonlocal_budget = 0) {
    BwPerfDxgiProbe p{};
    p.is_software = is_software;
    p.dedicated_bytes = dedicated_bytes;
    p.shared_bytes = shared_bytes;
    p.local_used_bytes = local_used;
    p.local_budget_bytes = local_budget;
    p.nonlocal_used_bytes = nonlocal_used;
    p.nonlocal_budget_bytes = nonlocal_budget;
    p.has_local_usage = has_local;
    p.has_nonlocal_usage = has_nonlocal;
    return p;
}

void test_dxgi_adapter_choice() {
    constexpr unsigned long long kMiB = 1024ull * 1024ull;
    constexpr unsigned long long kGiB = 1024ull * kMiB;

    assert(bw_perf_dxgi_adapter_choice(nullptr, 3) == -1);
    const BwPerfDxgiProbe software_only[] = {
        make_dxgi(true, 0, 8 * kGiB),
    };
    assert(bw_perf_dxgi_adapter_choice(software_only, 0) == -1);
    assert(bw_perf_dxgi_adapter_choice(software_only, 1) == -1);

    // Software renderer followed by an integrated Radeon APU -> picks the APU.
    const BwPerfDxgiProbe sw_then_apu[] = {
        make_dxgi(true, 0, 16 * kGiB),
        make_dxgi(false, 512 * kMiB, 7680 * kMiB),
    };
    assert(bw_perf_dxgi_adapter_choice(sw_then_apu, 2) == 1);

    // Hybrid laptop: Intel iGPU (128 MiB) + discrete RTX (8 GiB) + software -> picks RTX.
    const BwPerfDxgiProbe hybrid[] = {
        make_dxgi(false, 128 * kMiB, 16 * kGiB),
        make_dxgi(false, 8 * kGiB, 16 * kGiB),
        make_dxgi(true, 0, 16 * kGiB),
    };
    assert(bw_perf_dxgi_adapter_choice(hybrid, 3) == 1);

    // Two adapters with equal dedicated memory -> larger shared pool wins.
    const BwPerfDxgiProbe tied[] = {
        make_dxgi(false, 0, 4 * kGiB),
        make_dxgi(false, 0, 8 * kGiB),
    };
    assert(bw_perf_dxgi_adapter_choice(tied, 2) == 1);
}

void test_dxgi_memory() {
    constexpr unsigned long long kMiB = 1024ull * 1024ull;
    constexpr unsigned long long kGiB = 1024ull * kMiB;

    const BwPerfGpuMemory empty = bw_perf_dxgi_memory(nullptr);
    assert(empty.used_mb < 0.f && empty.total_mb < 0.f && !empty.shared);

    // Discrete GPU: 8 GiB VRAM, 1.5 GiB used.
    const BwPerfDxgiProbe discrete = make_dxgi(false, 8 * kGiB, 16 * kGiB, true, 1536 * kMiB, 7400 * kMiB);
    const BwPerfGpuMemory dmem = bw_perf_dxgi_memory(&discrete);
    assert(!dmem.shared);
    assert(near(dmem.total_mb, 8192.f));
    assert(near(dmem.used_mb, 1536.f));

    // Discrete GPU without QueryVideoMemoryInfo -> total known, used "-".
    BwPerfDxgiProbe discrete_no_usage = discrete;
    discrete_no_usage.has_local_usage = false;
    const BwPerfGpuMemory dmem_no_u = bw_perf_dxgi_memory(&discrete_no_usage);
    assert(!dmem_no_u.shared);
    assert(near(dmem_no_u.total_mb, 8192.f));
    assert(dmem_no_u.used_mb < 0.f);

    // Integrated Radeon APU with 512 MiB UMA carve-out + 7.5 GiB shared -> SHARED.
    const BwPerfDxgiProbe radeon_apu =
        make_dxgi(false, 512 * kMiB, 7680 * kMiB, true, 256 * kMiB, 450 * kMiB, true, 768 * kMiB, 7000 * kMiB);
    const BwPerfGpuMemory amem = bw_perf_dxgi_memory(&radeon_apu);
    assert(amem.shared);
    assert(near(amem.total_mb, 8192.f));
    assert(near(amem.used_mb, 1024.f));

    // Zero-carve-out APU -> still SHARED, sums local + non-local usage.
    const BwPerfDxgiProbe zero_carve_apu =
        make_dxgi(false, 0, 8 * kGiB, true, 512 * kMiB, 0, true, 0, 0);
    const BwPerfGpuMemory zmem = bw_perf_dxgi_memory(&zero_carve_apu);
    assert(zmem.shared);
    assert(near(zmem.total_mb, 8192.f));
    assert(near(zmem.used_mb, 512.f));

    // Overshoot usage clamps to total.
    BwPerfDxgiProbe overshoot = zero_carve_apu;
    overshoot.local_used_bytes = 12 * kGiB;
    const BwPerfGpuMemory omem = bw_perf_dxgi_memory(&overshoot);
    assert(omem.shared && near(omem.used_mb, 8192.f));

    // Budget fallback when dedicated and shared are both 0.
    const BwPerfDxgiProbe budget_only = make_dxgi(false, 0, 0, true, 100 * kMiB, 2048 * kMiB);
    const BwPerfGpuMemory bmem = bw_perf_dxgi_memory(&budget_only);
    assert(bmem.shared && near(bmem.total_mb, 2048.f) && near(bmem.used_mb, 100.f));
}

void test_pdh_luid_and_sum() {
    assert(bw_perf_pdh_matches_luid("pid_4321_luid_0x00000000_0x00012A4F_phys_0_eng_0_engtype_3D", 0u, 0x12A4Fu));
    assert(bw_perf_pdh_matches_luid("pid_100_LUID_0X00000001_0XDEADBEEF_phys_0_eng_2_engtype_3D", 1u, 0xDEADBEEFu));
    assert(!bw_perf_pdh_matches_luid("pid_4321_luid_0x00000000_0x00012A4E_phys_0_eng_0_engtype_3D", 0u, 0x12A4Fu));
    assert(!bw_perf_pdh_matches_luid("no_luid_here", 0u, 0u));
    assert(!bw_perf_pdh_matches_luid(nullptr, 0u, 0u));

    assert(bw_perf_gpu_engine_sum(nullptr, 2) < 0.f);
    const double idle[] = {0.0, 0.0};
    assert(bw_perf_gpu_engine_sum(idle, 0) < 0.f);
    assert(near(bw_perf_gpu_engine_sum(idle, 2), 0.f));

    const double mixed[] = {12.5, 48.25, -5.0, std::numeric_limits<double>::quiet_NaN(),
                            std::numeric_limits<double>::infinity()};
    assert(near(bw_perf_gpu_engine_sum(mixed, 5), 60.75f));

    const double over[] = {65.0, 55.0};
    assert(near(bw_perf_gpu_engine_sum(over, 2), 100.f));

    const double invalid[] = {-1.0, std::numeric_limits<double>::quiet_NaN()};
    assert(bw_perf_gpu_engine_sum(invalid, 2) < 0.f);
}

void test_mac_helpers() {
    constexpr unsigned long long kMiB = 1024ull * 1024ull;
    constexpr unsigned long long kGiB = 1024ull * kMiB;

    // (1000 - 200 + 300 + 100) * 16384 = 1200 * 16384 = 19,660,800 bytes.
    assert(bw_perf_mac_vm_used_bytes(1000, 200, 300, 100, 16384, 64 * kGiB) == 1200ull * 16384ull);
    // purgeable > internal must not underflow.
    assert(bw_perf_mac_vm_used_bytes(100, 500, 300, 50, 16384, 64 * kGiB) == 350ull * 16384ull);
    // Exceeding total_bytes clamps cleanly.
    assert(bw_perf_mac_vm_used_bytes(1000000, 0, 0, 0, 16384, 4 * kGiB) == 4 * kGiB);
    // Zero page size returns 0 safely.
    assert(bw_perf_mac_vm_used_bytes(1000, 0, 0, 0, 0, 4 * kGiB) == 0ull);

    // Apple Silicon unified memory.
    const BwPerfGpuMemory unified = bw_perf_mac_gpu_memory(false, 0, 0, true, 5 * kGiB, 128 * kGiB);
    assert(unified.shared);
    assert(near(unified.used_mb, 5120.f));
    assert(near(unified.total_mb, 131072.f));

    // Discrete Intel/AMD Mac GPU.
    const BwPerfGpuMemory discrete = bw_perf_mac_gpu_memory(true, 1536 * kMiB, 4096, true, 512 * kMiB, 32 * kGiB);
    assert(!discrete.shared);
    assert(near(discrete.used_mb, 1536.f));
    assert(near(discrete.total_mb, 4096.f));

    // Discrete Mac without vramUsedBytes -> total known, used "-".
    const BwPerfGpuMemory discrete_no_u = bw_perf_mac_gpu_memory(false, 0, 4096, false, 0, 32 * kGiB);
    assert(!discrete_no_u.shared);
    assert(discrete_no_u.used_mb < 0.f);
    assert(near(discrete_no_u.total_mb, 4096.f));

    // Nothing reported -> unknown.
    const BwPerfGpuMemory none = bw_perf_mac_gpu_memory(false, 0, 0, false, 0, 0);
    assert(none.used_mb < 0.f && none.total_mb < 0.f && !none.shared);
}

void test_live_machine_sampling() {
    bw_perf_reset();
    BwPerfStats stats{};
    bw_perf_snapshot(&stats);
    assert(stats.cpu_total_pct < 0.f && stats.cpu_game_pct < 0.f);
    assert(stats.ram_used_mb < 0.f && stats.ram_total_mb < 0.f && stats.ram_game_mb < 0.f);
    assert(stats.gpu_pct < 0.f && stats.vram_used_mb < 0.f && stats.vram_total_mb < 0.f);
    assert(!stats.vram_shared && stats.cpu_name[0] == '\0' && stats.gpu_name[0] == '\0');

    // Run ~600 ms of real time with a bit of CPU work so system and process
    // CPU counters both cross the 500 ms sampling interval.
    const unsigned long long start = monotonic_ns();
    while (monotonic_ns() - start < 650000000ull) {
        bw_perf_present(monotonic_ns());
        volatile unsigned long long spin = 0ull;
        for (int k = 0; k < 250000; ++k)
            spin += static_cast<unsigned long long>(k);
        (void)spin;
        std::this_thread::sleep_for(std::chrono::milliseconds(4));
    }
    bw_perf_present(monotonic_ns());
    bw_perf_snapshot(&stats);

    assert(stats.cpu_name[0] != '\0');
    assert(stats.cpu_name[0] != ' ' && stats.cpu_name[std::strlen(stats.cpu_name) - 1] != ' ');
    assert(stats.ram_total_mb > 0.f);
    assert(stats.ram_used_mb > 0.f && stats.ram_used_mb <= stats.ram_total_mb);
    assert(stats.ram_game_mb > 0.f && stats.ram_game_mb <= stats.ram_total_mb);
    assert(stats.cpu_total_pct >= 0.f && stats.cpu_total_pct <= 100.f);
    assert(stats.cpu_game_pct > 0.f && stats.cpu_game_pct <= 100.f);
    assert(stats.gpu_pct < 0.f || (stats.gpu_pct >= 0.f && stats.gpu_pct <= 100.f));
    assert(stats.vram_total_mb < 0.f || stats.vram_used_mb < 0.f || stats.vram_used_mb <= stats.vram_total_mb);

    std::printf(
        "perf_monitor_platform_test: cpu=\"%s\" %.1f%% (game %.1f%%), ram=%.0f/%.0f MB (game %.1f MB), "
        "gpu=\"%s\" %.1f%% %s=%.0f/%.0f MB\n",
        stats.cpu_name, stats.cpu_total_pct, stats.cpu_game_pct, stats.ram_used_mb, stats.ram_total_mb,
        stats.ram_game_mb, stats.gpu_name[0] != '\0' ? stats.gpu_name : "-", stats.gpu_pct,
        stats.vram_shared ? "shared" : "vram", stats.vram_used_mb, stats.vram_total_mb);

    // Reset clears everything cleanly back to unknown.
    bw_perf_reset();
    bw_perf_snapshot(&stats);
    assert(stats.cpu_total_pct < 0.f && stats.gpu_pct < 0.f && stats.vram_total_mb < 0.f);
    assert(!stats.vram_shared && stats.cpu_name[0] == '\0' && stats.gpu_name[0] == '\0');
}

} // namespace

int main() {
    test_trim_spaces();
    test_cpu_delta_pct();
    test_dxgi_adapter_choice();
    test_dxgi_memory();
    test_pdh_luid_and_sum();
    test_mac_helpers();
    test_live_machine_sampling();
    std::printf("perf_monitor_platform_test: ok\n");
    return 0;
}
