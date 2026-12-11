// SPDX-License-Identifier: GPL-3.0-or-later
// Not on the Mac: its headers declare sysconf and the rest by default, and under
// _POSIX_C_SOURCE <sys/sysctl.h> loses the BSD types it needs (u_int).
#if !defined(_WIN32) && !defined(__APPLE__)
#define _POSIX_C_SOURCE 200809L   // sysconf, clock_gettime, nanosleep
#endif

#include "perf_monitor.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#if defined(_WIN32)
#ifndef COBJMACROS
#define COBJMACROS
#endif
#include <windows.h>
#include <dxgi1_4.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <psapi.h>
#elif defined(__APPLE__)
#include <TargetConditionals.h>
#include <dlfcn.h>
#if !defined(TARGET_OS_IPHONE) || !TARGET_OS_IPHONE
#include <mach/mach.h>
#include <mach/mach_host.h>
#include <mach/processor_info.h>
#include <mach/task_info.h>
#include <mach/vm_map.h>
#include <sys/resource.h>
#endif
#include <sys/sysctl.h>
#include <unistd.h>
#else
#include <dirent.h>
#include <dlfcn.h>
#include <unistd.h>
#endif

// Twice a second, as the panel's numbers are read at a glance; a longer gap
// between two frames is a stall (a load, the window dragged), not a frame time.
#define SAMPLE_NS 500000000ull
#define STALL_NS 2000000000ull

static struct {
    unsigned long long last_ns;    // the frame before, 0 before the first
    unsigned long long window_ns;  // when the rate's half second began
    unsigned long long window_frames;
    float window_max_ms;
    int count;                     // frame times kept, oldest first
    unsigned long long sampled_ns;
    BwPerfStats stats;
} g;

float bw_perf_rate(unsigned long long frames, unsigned long long ns) {
    return ns == 0ull ? 0.f : (float)((double)frames * 1e9 / (double)ns);
}

float bw_perf_average(const float* values, int count) {
    if (values == NULL || count <= 0)
        return 0.f;
    double sum = 0.0;
    for (int i = 0; i < count; ++i)
        sum += (double)values[i];
    return (float)(sum / (double)count);
}

// A counter read in microseconds, over a wall time in nanoseconds: a share of
// one core, as the frame-time diagnostics already report the host's threads.
float bw_perf_percent(unsigned long long current, unsigned long long previous, unsigned long long wall_ns) {
    if (wall_ns == 0ull || current < previous)
        return 0.f;
    return (float)(100.0 * (double)(current - previous) * 1000.0 / (double)wall_ns);
}

// How many processors are online: the divisor that turns a share of one core into a
// share of the whole machine. Windows answers from its own API — there is no sysconf
// there — and the POSIX hosts from sysconf.
static long online_cpus(void) {
#if defined(_WIN32)
    const DWORD count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    return count > 0 ? (long)count : 1L;
#else
    const long count = sysconf(_SC_NPROCESSORS_ONLN);
    return count > 0 ? count : 1L;
#endif
}

// The same reading as a share of the whole machine: the per-core percentage
// divided by how many processors are online, so nine cores at 236% of one core
// reads 26% of the phone. It cannot go above 100% by construction, and the
// clamp keeps a rounding overshoot at 100.
static float bw_perf_machine_percent(unsigned long long current, unsigned long long previous,
                                     unsigned long long wall_ns) {
    float pct = bw_perf_percent(current, previous, wall_ns);
    pct /= (float)online_cpus();
    return pct > 100.f ? 100.f : pct;
}

int bw_perf_mode_of(const char* value) {
    if (value == NULL)
        return BW_PERF_OFF;
    if (strcmp(value, "full") == 0 || strcmp(value, "2") == 0)
        return BW_PERF_FULL;
    if (strcmp(value, "fps") == 0 || strcmp(value, "1") == 0)
        return BW_PERF_FPS;
    return BW_PERF_OFF;
}

const char* bw_perf_mode_value(int mode) {
    return mode == BW_PERF_FULL ? "full" : mode == BW_PERF_FPS ? "fps" : "off";
}

void bw_perf_snapshot(BwPerfStats* out) {
    if (out != NULL)
        *out = g.stats;
}

// The sysfs scan is Linux's and Android's, but the choice it makes is pure, and every
// platform's test binary links it.
int bw_perf_card_choice(const BwPerfCardProbe* probes, int count) {
    if (probes == NULL || count <= 0)
        return -1;
    // A card with memory of its own first (a discrete card beside an APU), then any card
    // that publishes the counters: an APU's VRAM is a carve-out that reads 0, and skipping
    // zeroes found no card at all on an integrated Radeon (#535).
    for (int i = 0; i < count; ++i)
        if (probes[i].has_vram_total && probes[i].vram_total != 0ull)
            return i;
    for (int i = 0; i < count; ++i)
        if (probes[i].has_vram_total || probes[i].has_busy)
            return i;
    return -1;
}

static bool is_ascii_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

static char ascii_lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }

void bw_perf_trim_spaces(char* dst, size_t dst_size, const char* src) {
    if (dst == NULL || dst_size == 0)
        return;
    if (src == NULL) {
        dst[0] = '\0';
        return;
    }
    while (*src != '\0' && is_ascii_space(*src))
        ++src;
    size_t len = strlen(src);
    while (len > 0 && is_ascii_space(src[len - 1]))
        --len;
    if (len >= dst_size)
        len = dst_size - 1;
    if (len > 0)
        memmove(dst, src, len);
    dst[len] = '\0';
}

float bw_perf_cpu_delta_pct(unsigned long long total_now, unsigned long long idle_now,
                            unsigned long long total_prev, unsigned long long idle_prev) {
    if (total_now <= total_prev || idle_now < idle_prev)
        return -1.f;
    const unsigned long long d_total = total_now - total_prev;
    const unsigned long long d_idle = idle_now - idle_prev;
    if (d_idle >= d_total)
        return 0.f;
    const float pct = (float)(100.0 * (double)(d_total - d_idle) / (double)d_total);
    return pct > 100.f ? 100.f : pct;
}

int bw_perf_dxgi_adapter_choice(const BwPerfDxgiProbe* probes, int count) {
    if (probes == NULL || count <= 0)
        return -1;
    int best = -1;
    for (int i = 0; i < count; ++i) {
        if (probes[i].is_software)
            continue;
        if (best < 0 || probes[i].dedicated_bytes > probes[best].dedicated_bytes ||
            (probes[i].dedicated_bytes == probes[best].dedicated_bytes &&
             probes[i].shared_bytes > probes[best].shared_bytes)) {
            best = i;
        }
    }
    return best;
}

BwPerfGpuMemory bw_perf_dxgi_memory(const BwPerfDxgiProbe* probe) {
    BwPerfGpuMemory out = {-1.f, -1.f, false};
    if (probe == NULL)
        return out;
    // Integrated Radeon and Intel GPUs on Windows commonly expose a small UMA
    // carve-out (128-512 MiB) as DedicatedVideoMemory and the rest as shared
    // system memory; discrete cards expose > 512 MiB of dedicated VRAM (#535).
    static const unsigned long long kApuCarveoutLimit = 512ull * 1024ull * 1024ull;
    if (probe->dedicated_bytes > kApuCarveoutLimit) {
        out.shared = false;
        out.total_mb = (float)((double)probe->dedicated_bytes / 1048576.0);
        if (probe->has_local_usage) {
            const unsigned long long used =
                probe->local_used_bytes > probe->dedicated_bytes ? probe->dedicated_bytes : probe->local_used_bytes;
            out.used_mb = (float)((double)used / 1048576.0);
        }
        return out;
    }
    unsigned long long total = probe->dedicated_bytes + probe->shared_bytes;
    if (total == 0ull)
        total = probe->local_budget_bytes + probe->nonlocal_budget_bytes;
    if (total == 0ull)
        return out;
    out.shared = true;
    out.total_mb = (float)((double)total / 1048576.0);
    if (probe->has_local_usage || probe->has_nonlocal_usage) {
        unsigned long long used = (probe->has_local_usage ? probe->local_used_bytes : 0ull) +
                                  (probe->has_nonlocal_usage ? probe->nonlocal_used_bytes : 0ull);
        if (used > total)
            used = total;
        out.used_mb = (float)((double)used / 1048576.0);
    }
    return out;
}

bool bw_perf_pdh_matches_luid(const char* instance_name, unsigned high_part, unsigned low_part) {
    if (instance_name == NULL)
        return false;
    char needle[32];
    snprintf(needle, sizeof needle, "luid_0x%08x_0x%08x", high_part, low_part);
    const size_t nlen = strlen(needle);
    for (const char* p = instance_name; *p != '\0'; ++p) {
        size_t k = 0;
        while (k < nlen && p[k] != '\0' && ascii_lower(p[k]) == needle[k])
            ++k;
        if (k == nlen)
            return true;
    }
    return false;
}

float bw_perf_gpu_engine_sum(const double* values, int count) {
    if (values == NULL || count <= 0)
        return -1.f;
    double sum = 0.0;
    int valid = 0;
    for (int i = 0; i < count; ++i) {
        const double v = values[i];
        if (v >= 0.0 && v <= 1e6) {
            sum += v;
            ++valid;
        }
    }
    if (valid == 0)
        return -1.f;
    if (sum > 100.0)
        sum = 100.0;
    return (float)sum;
}

unsigned long long bw_perf_mac_vm_used_bytes(unsigned long long internal_pages,
                                             unsigned long long purgeable_pages,
                                             unsigned long long wired_pages,
                                             unsigned long long compressed_pages,
                                             unsigned long long page_size,
                                             unsigned long long total_bytes) {
    if (page_size == 0ull)
        return 0ull;
    const unsigned long long app_pages = internal_pages > purgeable_pages ? internal_pages - purgeable_pages : 0ull;
    const unsigned long long used_pages = app_pages + wired_pages + compressed_pages;
    if (used_pages > (~0ull) / page_size)
        return total_bytes;
    const unsigned long long bytes = used_pages * page_size;
    return (total_bytes != 0ull && bytes > total_bytes) ? total_bytes : bytes;
}

BwPerfGpuMemory bw_perf_mac_gpu_memory(bool has_vram_used, unsigned long long vram_used_bytes,
                                       unsigned long long vram_total_mb, bool has_sys_used,
                                       unsigned long long sys_used_bytes,
                                       unsigned long long system_ram_bytes) {
    BwPerfGpuMemory out = {-1.f, -1.f, false};
    if (vram_total_mb != 0ull) {
        const unsigned long long total_bytes = vram_total_mb * 1048576ull;
        out.total_mb = (float)vram_total_mb;
        out.shared = false;
        if (has_vram_used) {
            const unsigned long long clamped = vram_used_bytes > total_bytes ? total_bytes : vram_used_bytes;
            out.used_mb = (float)((double)clamped / 1048576.0);
        }
        return out;
    }
    if (has_sys_used && system_ram_bytes != 0ull) {
        const unsigned long long clamped = sys_used_bytes > system_ram_bytes ? system_ram_bytes : sys_used_bytes;
        out.total_mb = (float)((double)system_ram_bytes / 1048576.0);
        out.used_mb = (float)((double)clamped / 1048576.0);
        out.shared = true;
        return out;
    }
    return out;
}

// The machine's counters as they were at the last read, for the deltas that
// make a load a share rather than a total since the machine came up.
static struct {
    unsigned long long at_ns, cpu_total, cpu_busy, cpu_idle, cpu_process_us;
} machine;

static void sample_machine(unsigned long long now_ns);
static void reset_machine(void);

// The parts' names and the sensor directory, read once: they do not change
// while the game runs (a reset reads them again).
static int named;
#if defined(__linux__) || defined(__ANDROID__)
static char cpu_sensor_dir[192];
#endif

void bw_perf_reset(void) {
    named = 0;   // the names are read again; the sensor directory is kept
    reset_machine();
    memset(&g, 0, sizeof g);
    memset(&machine, 0, sizeof machine);
    g.stats.cpu_total_pct = g.stats.cpu_game_pct = g.stats.cpu_temp_c = -1.f;
    g.stats.cpu_clock_mhz = g.stats.cpu_clock_max_mhz = -1.f;
    g.stats.ram_used_mb = g.stats.ram_total_mb = g.stats.ram_game_mb = -1.f;
    g.stats.gpu_pct = g.stats.gpu_temp_c = g.stats.gpu_power_w = g.stats.gpu_clock_mhz = -1.f;
    g.stats.vram_used_mb = g.stats.vram_total_mb = -1.f;
}

void bw_perf_present(unsigned long long now_ns) {
    if (g.last_ns == 0ull) {      // the first frame: the rate starts at the next one
        g.last_ns = now_ns;
        g.window_ns = now_ns;
        sample_machine(now_ns);
        return;
    }
    const unsigned long long dt = now_ns - g.last_ns;
    g.last_ns = now_ns;
    if (dt > STALL_NS) {          // a stall, counted in neither the rate nor the graph
        g.window_ns = now_ns;
        g.window_frames = 0ull;
        g.window_max_ms = 0.f;
        return;
    }
    const float ms = (float)((double)dt / 1e6);
    if (g.count < BW_PERF_HISTORY) {
        g.stats.frame_ms[g.count++] = ms;
    } else {                      // oldest first: the graph reads it as it is
        memmove(g.stats.frame_ms, g.stats.frame_ms + 1, sizeof g.stats.frame_ms - sizeof g.stats.frame_ms[0]);
        g.stats.frame_ms[BW_PERF_HISTORY - 1] = ms;
    }
    ++g.window_frames;
    if (ms > g.window_max_ms)
        g.window_max_ms = ms;
    const unsigned long long span = now_ns - g.window_ns;
    if (span >= SAMPLE_NS) {
        g.stats.fps = bw_perf_rate(g.window_frames, span);
        g.stats.frame_ms_avg = bw_perf_average(g.stats.frame_ms, g.count);
        g.stats.frame_ms_max = g.window_max_ms;
        g.window_ns = now_ns;
        g.window_frames = 0ull;
        g.window_max_ms = 0.f;
    }
    if (now_ns - machine.at_ns >= SAMPLE_NS)
        sample_machine(now_ns);
}

// Dynamic library loading shared by Vulkan, Windows DXGI/PDH/Registry, and
// macOS IOKit/CoreFoundation so the host needs no extra link libraries.
#if defined(_WIN32)
static void* library_open(const char* name) { return (void*)LoadLibraryA(name); }
static void* library_symbol(void* library, const char* name) { return (void*)GetProcAddress((HMODULE)library, name); }
static void library_close(void* library) {
    if (library != NULL)
        FreeLibrary((HMODULE)library);
}
#else
static void* library_open(const char* name) { return dlopen(name, RTLD_NOW | RTLD_LOCAL); }
static void* library_symbol(void* library, const char* name) { return dlsym(library, name); }
static void library_close(void* library) {
    if (library != NULL)
        dlclose(library);
}
#endif

// dlsym/GetProcAddress hand back an object pointer and C says a function pointer is
// not one; POSIX and Windows both guarantee the conversion, and going through
// memcpy keeps the cast ISO C forbids out of the source. Like the renderer's own
// loader does.
static void library_function(void* target, size_t size, void* symbol) { memcpy(target, &symbol, size); }

// --- the card, as Vulkan names it --------------------------------------------
//
// The card's counters come from the driver's sysfs, but its name does not: sysfs
// knows the PCI ids, not "Radeon RX 6600", and the host does not link Vulkan while
// the renderer does. So the loader already in the process is asked at run time for
// the device's own name and its device-local memory — the same two facts the TotK
// port's overlay takes from its device. Nothing here is required: a machine with no
// loader, or one whose first device is not the renderer's, leaves the name empty
// and the panel's line reads "-".
#if defined(_WIN32) || !defined(__APPLE__)

#if defined(_WIN32)
#define BW_VK_LIBRARY "vulkan-1.dll"
#else
#define BW_VK_LIBRARY "libvulkan.so.1"
#endif

// Only the head of VkPhysicalDeviceProperties is read, and its fields up to the
// name are fixed; the rest is written by the driver into a buffer far larger than
// the structure. The layouts are checked against the real headers in
// tests/perf_monitor_vk_layout_test.c.
typedef struct {
    int sType;
    const void* pNext;
    const char* pApplicationName;
    unsigned applicationVersion;
    const char* pEngineName;
    unsigned engineVersion;
    unsigned apiVersion;
} BwVkApplicationInfo;

typedef struct {
    int sType;
    const void* pNext;
    unsigned flags;
    const void* pApplicationInfo;
    unsigned enabledLayerCount;
    const char* const* ppEnabledLayerNames;
    unsigned enabledExtensionCount;
    const char* const* ppEnabledExtensionNames;
} BwVkInstanceCreateInfo;

typedef struct {
    unsigned apiVersion, driverVersion, vendorID, deviceID;
    int deviceType;
    char deviceName[256];
} BwVkDeviceHead;

typedef struct {
    unsigned flags, heapIndex;
} BwVkMemoryType;
typedef struct {
    unsigned long long size;
    unsigned flags;
} BwVkMemoryHeap;
typedef struct {
    unsigned memoryTypeCount, memoryHeapCount;
    BwVkMemoryType memoryTypes[32];
    BwVkMemoryHeap memoryHeaps[16];
} BwVkMemoryProperties;

enum {
    BW_VK_APPLICATION_INFO = 0,
    BW_VK_INSTANCE_CREATE_INFO = 1,
    BW_VK_DEVICE_LOCAL_HEAP = 1u,
    BW_VK_API_1_0 = 1u << 22,
};

// The device's name into name, and its device-local memory into vram_mb (left
// alone when the driver reports none). 1 when a device answered.
static int vulkan_device(char* name, size_t size, float* vram_mb) {
    typedef int (*CreateInstance)(const BwVkInstanceCreateInfo*, const void*, void**);
    typedef void (*DestroyInstance)(void*, const void*);
    typedef int (*EnumerateDevices)(void*, unsigned*, void**);
    typedef void (*DeviceProperties)(void*, void*);
    typedef void (*DeviceMemory)(void*, BwVkMemoryProperties*);
    void* library = library_open(BW_VK_LIBRARY);
    if (library == NULL)
        return 0;
    CreateInstance create = NULL;
    DestroyInstance destroy = NULL;
    EnumerateDevices enumerate = NULL;
    DeviceProperties properties = NULL;
    DeviceMemory memory = NULL;
    library_function(&create, sizeof create, library_symbol(library, "vkCreateInstance"));
    library_function(&destroy, sizeof destroy, library_symbol(library, "vkDestroyInstance"));
    library_function(&enumerate, sizeof enumerate, library_symbol(library, "vkEnumeratePhysicalDevices"));
    library_function(&properties, sizeof properties, library_symbol(library, "vkGetPhysicalDeviceProperties"));
    library_function(&memory, sizeof memory, library_symbol(library, "vkGetPhysicalDeviceMemoryProperties"));
    int found = 0;
    void* instance = NULL;
    if (create != NULL && destroy != NULL && enumerate != NULL && properties != NULL && memory != NULL) {
        BwVkApplicationInfo app = {BW_VK_APPLICATION_INFO, NULL, "BlueWake", 1u, "BlueWake", 1u, BW_VK_API_1_0};
        BwVkInstanceCreateInfo info = {BW_VK_INSTANCE_CREATE_INFO, NULL, 0u, &app, 0u, NULL, 0u, NULL};
        if (create(&info, NULL, &instance) == 0 && instance != NULL) {
            unsigned count = 0;
            if (enumerate(instance, &count, NULL) == 0 && count > 0u) {
                void* devices[8];
                if (count > 8u)
                    count = 8u;
                if (enumerate(instance, &count, devices) == 0) {
                    unsigned char raw[4096];
                    memset(raw, 0, sizeof raw);
                    properties(devices[0], raw);
                    const BwVkDeviceHead* head = (const BwVkDeviceHead*)raw;
                    snprintf(name, size, "%.*s", (int)size - 1, head->deviceName);
                    BwVkMemoryProperties heaps;
                    memset(&heaps, 0, sizeof heaps);
                    memory(devices[0], &heaps);
                    unsigned long long total = 0ull;
                    for (unsigned i = 0u; i < heaps.memoryHeapCount && i < 16u; ++i)
                        if ((heaps.memoryHeaps[i].flags & BW_VK_DEVICE_LOCAL_HEAP) != 0u)
                            total += heaps.memoryHeaps[i].size;
                    if (total != 0ull && vram_mb != NULL)
                        *vram_mb = (float)((double)total / 1048576.0);
                    found = name[0] != '\0';
                }
            }
            destroy(instance, NULL);
        }
    }
    library_close(library);
    return found;
}
#endif

// --- the machine, as each system reports it ----------------------------------

#if defined(__linux__) || defined(__ANDROID__)

static int read_line(const char* path, char* out, size_t size) {
    FILE* f = fopen(path, "r");
    if (f == NULL)
        return 0;
    const int ok = fgets(out, (int)size, f) != NULL;
    fclose(f);
    if (ok) {
        char* end = strpbrk(out, "\r\n");
        if (end != NULL)
            *end = '\0';
    }
    return ok;
}

// A number in a file of one, as sysfs keeps them: 0 when it is not there.
static unsigned long long read_number(const char* dir, const char* name) {
    unsigned long long value = 0ull;
    char path[224], line[64];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (!read_line(path, line, sizeof line))
        return 0ull;
    value = strtoull(line, NULL, 10);
    return value;
}

// The value, and whether the counter exists at all. 0 is a reading on an idle card and a
// missing file everywhere else, and the card scan has to tell them apart (#535).
static bool read_number_if(const char* dir, const char* name, unsigned long long* out) {
    char path[224], line[64];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    if (!read_line(path, line, sizeof line))
        return false;
    *out = strtoull(line, NULL, 10);
    return true;
}

// Where the cards' counters are read from: /sys/class/drm, unless a test points it at a
// prepared tree (the APU case needs a card no CI machine has).
static const char* drm_root(void) {
    const char* root = getenv("BLUEWAKE_DRM_ROOT");
    return root != NULL && root[0] != '\0' ? root : "/sys/class/drm";
}

// The hwmon directory called one of these (k10temp, amdgpu...), so the
// temperature, power and clock beside it are that part's.
static int find_hwmon(const char* root, const char* const* names, int count, char* out, size_t size) {
    for (int i = 0; i < 8; ++i) {
        char dir[192], path[224], name[64];
        snprintf(dir, sizeof dir, "%s/hwmon%d", root, i);
        snprintf(path, sizeof path, "%s/name", dir);
        if (!read_line(path, name, sizeof name))
            continue;
        for (int w = 0; w < count; ++w)
            if (strcmp(name, names[w]) == 0) {
                snprintf(out, size, "%s", dir);
                return 1;
            }
    }
    return 0;
}

static void read_cpu_name(char* out, size_t size) {
    FILE* f = fopen("/proc/cpuinfo", "r");
    if (f == NULL)
        return;
    char line[256];
    while (fgets(line, sizeof line, f) != NULL) {
        if (strncmp(line, "model name", 10) != 0)
            continue;
        const char* colon = strchr(line, ':');
        const char* name = colon != NULL ? colon + 1 : line + 10;
        while (*name == ' ' || *name == '\t')
            ++name;
        snprintf(out, size, "%.*s", (int)size - 1, name);
        char* end = out + strlen(out);
        while (end > out && (end[-1] == '\n' || end[-1] == '\r' || end[-1] == ' '))
            --end;
        *end = '\0';
        break;
    }
    fclose(f);
}

// This process's own work, in microseconds, from /proc/self/stat (utime and
// stime are the 12th and 13th after the command's name, which may hold spaces).
static unsigned long long process_cpu_us(void) {
    char line[512];
    if (!read_line("/proc/self/stat", line, sizeof line))
        return 0ull;
    const char* p = strrchr(line, ')');
    if (p == NULL)
        return 0ull;
    ++p;
    unsigned long long field = 3ull, utime = 0ull, stime = 0ull;
    char* at = (char*)p;
    while (*at != '\0' && field < 15ull) {
        while (*at == ' ')
            ++at;
        if (field == 14ull)
            utime = strtoull(at, NULL, 10);
        else if (field == 15ull)
            stime = strtoull(at, NULL, 10);
        while (*at != ' ' && *at != '\0')
            ++at;
        ++field;
    }
    const long hz = sysconf(_SC_CLK_TCK);
    return hz > 0 ? (utime + stime) * 1000000ull / (unsigned long long)hz : 0ull;
}


#if defined(__ANDROID__)
// --- Android: what a phone's kernel lets an app read -------------------------
//
// A desktop's numbers come from hwmon (the processor's and the card's
// temperatures) and /sys/class/drm (the card's counters). A phone has neither
// that a third-party app may read: SELinux denies /sys/class/hwmon and the
// thermal zones are named by each vendor (cpu, soc, big, little, gpu), while
// the graphics card is a Mali or an Adreno whose clock and load live under
// /sys/class/devfreq or /sys/class/kgsl. Everything here is best effort — a file
// the phone does not let this app read leaves its number "-" — and one line in
// the log says what was found, so a missing number is one line from its reason.
static int android_file(const char* dir, const char* name, char* out, size_t size) {
    char path[256];
    snprintf(path, sizeof path, "%s/%s", dir, name);
    return read_line(path, out, size);
}

// A thermal zone's temperature in degrees, by the first zone whose type holds
// one of these words: 1 when one read a plausible temperature.
static int android_zone(const char* const* words, int count, float* celsius, char* seen, size_t seen_size) {
    for (int i = 0; i < 40; ++i) {
        char dir[96], type[64], temp[64];
        snprintf(dir, sizeof dir, "/sys/class/thermal/thermal_zone%d", i);
        if (!android_file(dir, "type", type, sizeof type))
            continue;
        if (seen != NULL && seen_size > 0 && strlen(seen) + strlen(type) + 2 < seen_size)
            strcat(strcat(seen, seen[0] != '\0' ? " " : ""), type);
        int match = 0;
        for (int w = 0; w < count; ++w)
            match |= strstr(type, words[w]) != NULL;
        if (!match || !android_file(dir, "temp", temp, sizeof temp))
            continue;
        const long milli = strtol(temp, NULL, 10);
        if (milli > 1000 && milli < 150000) {   // 1-150 C: a sensor that is reading
            *celsius = (float)((double)milli / 1000.0);
            return 1;
        }
    }
    return 0;
}

// The card's clock (and a Mali's load, when its devfreq entry publishes one):
// the entry whose name says mali or gpu carries them in Hz and percent.
static void android_card(BwPerfStats* s) {
    DIR* dir = opendir("/sys/class/devfreq");
    if (dir == NULL)
        return;
    struct dirent* entry;
    while ((entry = readdir(dir)) != NULL) {
        if (entry->d_name[0] == '.')
            continue;
        char base[192], name[64], value[64];
        snprintf(base, sizeof base, "/sys/class/devfreq/%s", entry->d_name);
        if (!android_file(base, "name", name, sizeof name))
            continue;
        if (strstr(name, "mali") == NULL && strstr(name, "gpu") == NULL)
            continue;
        if (s->gpu_clock_mhz < 0.f && android_file(base, "cur_freq", value, sizeof value)) {
            const unsigned long long hz = strtoull(value, NULL, 10);
            if (hz >= 1000000ull && hz <= 10000000000ull)
                s->gpu_clock_mhz = (float)((double)hz / 1e6);
        }
        if (s->gpu_pct < 0.f && android_file(base, "gpu_load", value, sizeof value))
            s->gpu_pct = (float)strtod(value, NULL);
    }
    closedir(dir);
}

static void android_parts(BwPerfStats* s) {
    static int logged;
    char cpu_seen[400] = "";
    static const char* const kCpuZones[] = {"cpu", "soc", "big", "little", "mid", "cluster", "core"};
    static const char* const kGpuZones[] = {"gpu", "GPUSS", "mali"};
    // The processor's temperature, where hwmon gave none.
    if (s->cpu_temp_c < 0.f)
        android_zone(kCpuZones, (int)(sizeof kCpuZones / sizeof kCpuZones[0]), &s->cpu_temp_c, cpu_seen, sizeof cpu_seen);
    // An Adreno publishes its load as a percentage; a Mali's is not readable.
    if (s->gpu_pct < 0.f) {
        char line[64];
        if (android_file("/sys/class/kgsl/kgsl-3d0", "gpu_busy_percentage", line, sizeof line))
            s->gpu_pct = (float)strtod(line, NULL);
    }
    if (s->gpu_temp_c < 0.f)
        android_zone(kGpuZones, (int)(sizeof kGpuZones / sizeof kGpuZones[0]), &s->gpu_temp_c, NULL, 0);
    if (s->gpu_clock_mhz < 0.f)
        android_card(s);
    // A phone's graphics memory is the system's RAM the panel already shows: the
    // device-local heap Vulkan reports is that same memory, so both stay unknown
    // rather than reading as a second pool.
    s->vram_used_mb = s->vram_total_mb = -1.f;
    // An ARM /proc/cpuinfo has no "model name": the SoC is named in sysfs.
    if (s->cpu_name[0] == '\0') {
        char line[128];
        if (android_file("/sys/devices/soc0", "machine", line, sizeof line))
            snprintf(s->cpu_name, sizeof s->cpu_name, "%.*s", (int)sizeof s->cpu_name - 1, line);
        if (s->cpu_name[0] == '\0' && android_file("/sys/devices/soc0", "family", line, sizeof line))
            snprintf(s->cpu_name, sizeof s->cpu_name, "%.*s", (int)sizeof s->cpu_name - 1, line);
    }
    if (!logged) {
        logged = 1;
        // The machine-wide share is the one number a phone usually withholds: /proc/stat is
        // denied to apps, so the panel keeps the game's own share and says why the other is "-".
        FILE* stat = fopen("/proc/stat", "r");
        const int machine_cpu = stat != NULL;
        if (stat != NULL)
            fclose(stat);
        fprintf(stderr,
                "[perf] panel (android): zones %s; cpu %.0f C, gpu %.0f%%, %.0f MHz, %.0f C; soc \"%s\", card \"%s\"; "
                "machine-wide CPU %s\n",
                cpu_seen[0] != '\0' ? cpu_seen : "none readable", s->cpu_temp_c, s->gpu_pct, s->gpu_clock_mhz,
                s->gpu_temp_c, s->cpu_name[0] != '\0' ? s->cpu_name : "?", s->gpu_name[0] != '\0' ? s->gpu_name : "?",
                machine_cpu ? "from /proc/stat"
                            : "not readable (denied to apps), so the panel shows the game's own share only");
    }
}
#endif

// The processors' clocks in MHz: the mean of what the cores run at now, and the fastest any of them can go.
// cpufreq has them on Linux and on Android alike, and where the machine will not say how busy it is this is the
// platform's own answer to the same question.
static void read_cpu_clock(BwPerfStats* s) {
    double sum = 0.0, top = 0.0;
    int cores = 0;
    for (int i = 0; i < 16; ++i) {
        char dir[96];
        snprintf(dir, sizeof dir, "/sys/devices/system/cpu/cpu%d/cpufreq", i);
        const unsigned long long now = read_number(dir, "scaling_cur_freq");
        const unsigned long long max = read_number(dir, "cpuinfo_max_freq");
        if (max < 100000ull || max > 10000000ull)
            continue;   // no cpufreq here (a core that is offline), or not a clock the panel can show
        sum += (double)now / 1e3;
        if ((double)max / 1e3 > top)
            top = (double)max / 1e3;
        ++cores;
    }
    if (cores > 0) {
        s->cpu_clock_mhz = (float)(sum / (double)cores);
        s->cpu_clock_max_mhz = (float)top;
    }
}

static void sample_machine(unsigned long long now_ns) {
    BwPerfStats* s = &g.stats;
    // The whole machine: busy over the time since the last read.
    unsigned long long total = 0ull, idle = 0ull;
    FILE* f = fopen("/proc/stat", "r");
    if (f != NULL) {
        char line[256];
        if (fgets(line, sizeof line, f) != NULL && strncmp(line, "cpu ", 4) == 0) {
            unsigned long long v[8] = {0};
            const int n = sscanf(line + 4, "%llu %llu %llu %llu %llu %llu %llu %llu",
                                 &v[0], &v[1], &v[2], &v[3], &v[4], &v[5], &v[6], &v[7]);
            for (int i = 0; i < n && i < 8; ++i)
                total += v[i];
            idle = v[3] + (n > 4 ? v[4] : 0ull);   // idle and iowait
        }
        fclose(f);
    }
    const unsigned long long busy = total - idle;
    const unsigned long long wall = machine.at_ns != 0ull ? now_ns - machine.at_ns : 0ull;
    if (machine.at_ns != 0ull && total > machine.cpu_total) {
        const unsigned long long d_total = total - machine.cpu_total, d_busy = busy - machine.cpu_busy;
        s->cpu_total_pct = d_total != 0ull ? (float)(100.0 * (double)d_busy / (double)d_total) : 0.f;
    }
    machine.cpu_total = total;
    machine.cpu_busy = busy;
    const unsigned long long process_us = process_cpu_us();
    if (machine.at_ns != 0ull && wall != 0ull)
        s->cpu_game_pct = bw_perf_machine_percent(process_us, machine.cpu_process_us, wall);
    machine.cpu_process_us = process_us;
    machine.at_ns = now_ns;

    // Memory: what the machine has free to give, and what this process holds.
    FILE* mem = fopen("/proc/meminfo", "r");
    if (mem != NULL) {
        char key[32], unit[8];
        unsigned long long value = 0ull, total_kb = 0ull, available_kb = 0ull;
        while (fscanf(mem, "%31s %llu %7s", key, &value, unit) == 3) {
            if (strcmp(key, "MemTotal:") == 0)
                total_kb = value;
            else if (strcmp(key, "MemAvailable:") == 0)
                available_kb = value;
            if (total_kb != 0ull && available_kb != 0ull)
                break;
        }
        fclose(mem);
        if (total_kb != 0ull) {
            s->ram_total_mb = (float)total_kb / 1024.f;
            s->ram_used_mb = (float)(total_kb - available_kb) / 1024.f;
        }
    }
    char statm[128];
    if (read_line("/proc/self/statm", statm, sizeof statm)) {
        unsigned long long pages_all = 0ull, pages_resident = 0ull;
        const long page = sysconf(_SC_PAGESIZE);
        if (sscanf(statm, "%llu %llu", &pages_all, &pages_resident) == 2 && page > 0)
            s->ram_game_mb = (float)((double)pages_resident * (double)page / 1048576.0);
    }

    read_cpu_clock(s);

    // The parts' names and temperatures, once: they do not change while the game runs.
    if (!named) {
        named = 1;
        read_cpu_name(s->cpu_name, sizeof s->cpu_name);
        // The card's name is Vulkan's to give (sysfs knows only the PCI ids), and its
        // device-local memory comes with it: what sysfs reports for that is used first
        // when the loop below finds it.
        float device_local_mb = -1.f;
        if (vulkan_device(s->gpu_name, sizeof s->gpu_name, &device_local_mb) && device_local_mb > 0.f)
            s->vram_total_mb = device_local_mb;
    }
    // The card's own sensor is not the CPU's, and a disk's is not either; when no
    // sensor is called one of the names the CPUs use, the first that reads a
    // plausible temperature and is not one of those parts is taken instead. What
    // was there is said once, in the log, so a missing temperature is one line
    // away from its reason.
    static int sensors_logged;
    static const char* const kCpuSensors[] = {"k10temp", "coretemp", "zenpower", "cpu_thermal", "acpitz"};
    static const char* const kNotTheCpu[] = {"amdgpu", "radeon", "nvme", "iwlwifi_1", "mt7921", "acpitz_ac"};
    if (!sensors_logged) {
        sensors_logged = 1;
        char seen[512] = "";
        size_t at = 0;
        for (int i = 0; i < 8; ++i) {
            char dir[192], path[224], name[64];
            snprintf(dir, sizeof dir, "/sys/class/hwmon/hwmon%d", i);
            snprintf(path, sizeof path, "%s/name", dir);
            if (!read_line(path, name, sizeof name))
                continue;
            const unsigned long long milli = read_number(dir, "temp1_input");
            if (name[0] != '\0' && at < sizeof seen)
                at += (size_t)snprintf(seen + at, sizeof seen - at, "%s%s=%llu", at != 0 ? " " : "", name, milli);
            if (cpu_sensor_dir[0] == '\0' && milli > 1000ull && milli < 150000ull) {
                int is_cpu = 0;
                for (int w = 0; w < (int)(sizeof kCpuSensors / sizeof kCpuSensors[0]); ++w)
                    is_cpu |= strcmp(name, kCpuSensors[w]) == 0;
                int skip = 0;
                for (int w = 0; w < (int)(sizeof kNotTheCpu / sizeof kNotTheCpu[0]); ++w)
                    skip |= strcmp(name, kNotTheCpu[w]) == 0;
                if (is_cpu || !skip)
                    snprintf(cpu_sensor_dir, sizeof cpu_sensor_dir, "%s", dir);
            }
        }
        fprintf(stderr, "[perf] panel sensors: %s\n", seen[0] != '\0' ? seen : "none under /sys/class/hwmon");
    }
    if (cpu_sensor_dir[0] == '\0')
        find_hwmon("/sys/class/hwmon", kCpuSensors, (int)(sizeof kCpuSensors / sizeof kCpuSensors[0]),
                   cpu_sensor_dir, sizeof cpu_sensor_dir);
    if (cpu_sensor_dir[0] != '\0') {
        // Every sample, not once: a temperature frozen at the launch is worse than
        // none. A sensor reading 0 or 150 C is a sensor that is not reading, and the
        // panel says "-" instead of a temperature nobody has.
        const unsigned long long millidegrees = read_number(cpu_sensor_dir, "temp1_input");
        s->cpu_temp_c = millidegrees > 1000ull && millidegrees < 150000ull
                            ? (float)((double)millidegrees / 1000.0)
                            : -1.f;
    }

    // The card the game draws on, chosen by what it publishes rather than by what it reads
    // at this instant: a card's counters read 0 while it is idle, and an APU's VRAM is a
    // carve-out that reads 0 always — the memory is the system's, accounted in
    // mem_info_gtt_* — so a scan that skipped zeroes found no card on an integrated
    // Radeon at all and left every GPU cell at "-" (#535). The counters are read on every
    // sample; only the line below is once.
    static int card_logged;
    BwPerfCardProbe probes[10];
    memset(probes, 0, sizeof probes);
    for (int card = 0; card < 10; ++card) {
        char probe_base[96];
        snprintf(probe_base, sizeof probe_base, "%s/card%d/device", drm_root(), card);
        probes[card].has_vram_total = read_number_if(probe_base, "mem_info_vram_total", &probes[card].vram_total);
        probes[card].has_busy = read_number_if(probe_base, "gpu_busy_percent", &probes[card].busy);
    }
    const int chosen = bw_perf_card_choice(probes, 10);
    if (chosen >= 0) {
        char base[96];
        snprintf(base, sizeof base, "%s/card%d/device", drm_root(), chosen);
        const unsigned long long vram_total = probes[chosen].vram_total;
        const unsigned long long busy = probes[chosen].busy;
        if (vram_total != 0ull) {
            s->vram_total_mb = (float)((double)vram_total / 1048576.0);
            s->vram_used_mb = (float)((double)read_number(base, "mem_info_vram_used") / 1048576.0);
        } else {
            // An APU's memory is the machine's: amdgpu accounts what it hands the card in
            // mem_info_gtt_*, and the row is labelled shared rather than as the card's own.
            const unsigned long long shared_total = read_number(base, "mem_info_gtt_total");
            if (shared_total != 0ull) {
                s->vram_total_mb = (float)((double)shared_total / 1048576.0);
                s->vram_used_mb = (float)((double)read_number(base, "mem_info_gtt_used") / 1048576.0);
                s->vram_shared = true;
            }
        }
        s->gpu_pct = (float)busy;
        char hwmon_root[128], hwmon[192];
        snprintf(hwmon_root, sizeof hwmon_root, "%s/hwmon", base);
        static const char* const kGpuSensors[] = {"amdgpu", "radeon"};
        if (find_hwmon(hwmon_root, kGpuSensors, (int)(sizeof kGpuSensors / sizeof kGpuSensors[0]), hwmon, sizeof hwmon)) {
            const unsigned long long millidegrees = read_number(hwmon, "temp1_input");
            if (millidegrees != 0ull)
                s->gpu_temp_c = (float)((double)millidegrees / 1000.0);
            const unsigned long long microwatts = read_number(hwmon, "power1_average");
            if (microwatts != 0ull)
                s->gpu_power_w = (float)((double)microwatts / 1e6);
            // The clock is in Hz (amdgpu's freq1_input), so a bare 43 MHz idle
            // reads as 43000000 — and 699000000 is 699 MHz, not 699 GHz. Anything
            // outside 1-10 GHz is not a clock the panel can show.
            const unsigned long long hz = read_number(hwmon, "freq1_input");
            if (hz >= 1000000ull && hz <= 10000000000ull)
                s->gpu_clock_mhz = (float)((double)hz / 1e6);
        }
        if (!card_logged) {
            card_logged = 1;
            fprintf(stderr,
                    "[perf] panel card: \"%s\" (vulkan), %s %.0f/%.0f MB; %s: busy %.0f%%, temp %.0f C, "
                    "power %.0f W, clock %.0f MHz (from freq1_input)\n",
                    s->gpu_name[0] != '\0' ? s->gpu_name : "?", s->vram_shared ? "shared" : "vram",
                    s->vram_used_mb, s->vram_total_mb, base, s->gpu_pct,
                    s->gpu_temp_c, s->gpu_power_w, s->gpu_clock_mhz);
        }
    } else if (!card_logged) {
        card_logged = 1;
        fprintf(stderr, "[perf] panel card: no %s/card*/device reports counters (gpu name from "
                        "vulkan: \"%s\", vram total %.0f MB)\n",
                drm_root(), s->gpu_name[0] != '\0' ? s->gpu_name : "?", s->vram_total_mb);
    }
#if defined(__ANDROID__)
    android_parts(s);
#endif
}

static void reset_machine(void) {}

#elif defined(_WIN32)
// Windows: system CPU and RAM counters, CPU model from the registry, GPU name
// and VRAM/shared memory via DXGI (handling both discrete cards and integrated
// Radeon/Intel APUs), and 3D GPU load via PDH (#535).
static const GUID kIidDxgiFactory1 = {
    0x770aae78u, 0xf26fu, 0x4dbau, {0xa8u, 0x29u, 0x25u, 0x3cu, 0x83u, 0xd1u, 0xb3u, 0x87u}};
static const GUID kIidDxgiAdapter3 = {
    0x645967a4u, 0x1392u, 0x4310u, {0xa7u, 0x98u, 0x80u, 0x53u, 0xceu, 0x3eu, 0x93u, 0xfdu}};

typedef HRESULT(WINAPI* BwCreateDXGIFactory1)(REFIID, void**);
typedef PDH_STATUS(WINAPI* BwPdhOpenQueryW)(LPCWSTR, DWORD_PTR, PDH_HQUERY*);
typedef PDH_STATUS(WINAPI* BwPdhAddEnglishCounterW)(PDH_HQUERY, LPCWSTR, DWORD_PTR, PDH_HCOUNTER*);
typedef PDH_STATUS(WINAPI* BwPdhCollectQueryData)(PDH_HQUERY);
typedef PDH_STATUS(WINAPI* BwPdhGetFormattedCounterArrayW)(PDH_HCOUNTER, DWORD, LPDWORD, LPDWORD,
                                                           PPDH_FMT_COUNTERVALUE_ITEM_W);
typedef PDH_STATUS(WINAPI* BwPdhCloseQuery)(PDH_HQUERY);
typedef LSTATUS(WINAPI* BwRegOpenKeyExA)(HKEY, LPCSTR, DWORD, REGSAM, PHKEY);
typedef LSTATUS(WINAPI* BwRegQueryValueExA)(HKEY, LPCSTR, LPDWORD, LPDWORD, LPBYTE, LPDWORD);
typedef LSTATUS(WINAPI* BwRegCloseKey)(HKEY);

static struct {
    int dxgi_tried;
    void* dxgi_lib;
    BwCreateDXGIFactory1 create_factory1;
    int pdh_tried;
    void* pdh_lib;
    BwPdhCollectQueryData pdh_collect;
    BwPdhGetFormattedCounterArrayW pdh_array;
    BwPdhCloseQuery pdh_close;
    PDH_HQUERY pdh_query;
    PDH_HCOUNTER pdh_gpu_counter;
    int pdh_primed;
    int has_luid;
    unsigned luid_high, luid_low;
    int card_logged;
} win_perf;

static void reset_machine(void) {
    if (win_perf.pdh_query != NULL && win_perf.pdh_close != NULL)
        win_perf.pdh_close(win_perf.pdh_query);
    library_close(win_perf.pdh_lib);
    library_close(win_perf.dxgi_lib);
    memset(&win_perf, 0, sizeof win_perf);
}

static unsigned long long filetime_to_u64(FILETIME time) {
    ULARGE_INTEGER value;
    value.LowPart = time.dwLowDateTime;
    value.HighPart = time.dwHighDateTime;
    return (unsigned long long)value.QuadPart;
}

static unsigned long long process_cpu_us(void) {
    FILETIME created, exited, kernel, user;
    if (!GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user))
        return 0ull;
    return (filetime_to_u64(kernel) + filetime_to_u64(user)) / 10ull;   // 100 ns units
}

static void win_read_cpu_name(char* out, size_t size) {
    void* advapi = library_open("advapi32.dll");
    if (advapi == NULL)
        return;
    BwRegOpenKeyExA reg_open = NULL;
    BwRegQueryValueExA reg_query = NULL;
    BwRegCloseKey reg_close = NULL;
    library_function(&reg_open, sizeof reg_open, library_symbol(advapi, "RegOpenKeyExA"));
    library_function(&reg_query, sizeof reg_query, library_symbol(advapi, "RegQueryValueExA"));
    library_function(&reg_close, sizeof reg_close, library_symbol(advapi, "RegCloseKey"));
    if (reg_open != NULL && reg_query != NULL && reg_close != NULL) {
        HKEY key = NULL;
        if (reg_open(HKEY_LOCAL_MACHINE, "HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", 0u, KEY_READ, &key) ==
                ERROR_SUCCESS &&
            key != NULL) {
            char raw[128];
            DWORD type = 0u;
            DWORD bytes = (DWORD)(sizeof raw - 1);
            if (reg_query(key, "ProcessorNameString", NULL, &type, (LPBYTE)raw, &bytes) == ERROR_SUCCESS &&
                (type == REG_SZ || type == REG_EXPAND_SZ) && bytes > 0u) {
                raw[bytes < sizeof raw ? bytes : sizeof raw - 1] = '\0';
                bw_perf_trim_spaces(out, size, raw);
            }
            reg_close(key);
        }
    }
    library_close(advapi);
}

static void win_sample_dxgi(BwPerfStats* s) {
    if (!win_perf.dxgi_tried) {
        win_perf.dxgi_tried = 1;
        win_perf.dxgi_lib = library_open("dxgi.dll");
        if (win_perf.dxgi_lib != NULL) {
            library_function(&win_perf.create_factory1, sizeof win_perf.create_factory1,
                             library_symbol(win_perf.dxgi_lib, "CreateDXGIFactory1"));
        }
    }
    if (win_perf.create_factory1 != NULL) {
        IDXGIFactory1* factory = NULL;
        if (SUCCEEDED(win_perf.create_factory1(&kIidDxgiFactory1, (void**)&factory)) && factory != NULL) {
            BwPerfDxgiProbe probes[16];
            DXGI_ADAPTER_DESC1 descs[16];
            int count = 0;
            for (UINT i = 0u; i < 16u; ++i) {
                IDXGIAdapter1* adapter = NULL;
                const HRESULT hr = IDXGIFactory1_EnumAdapters1(factory, i, &adapter);
                if (hr == DXGI_ERROR_NOT_FOUND)
                    break;
                if (FAILED(hr) || adapter == NULL)
                    continue;
                DXGI_ADAPTER_DESC1 desc;
                memset(&desc, 0, sizeof desc);
                if (SUCCEEDED(IDXGIAdapter1_GetDesc1(adapter, &desc))) {
                    BwPerfDxgiProbe p;
                    memset(&p, 0, sizeof p);
                    p.is_software = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0u;
                    p.dedicated_bytes = (unsigned long long)desc.DedicatedVideoMemory;
                    p.shared_bytes = (unsigned long long)desc.SharedSystemMemory;
                    IDXGIAdapter3* adapter3 = NULL;
                    if (SUCCEEDED(IDXGIAdapter1_QueryInterface(adapter, &kIidDxgiAdapter3, (void**)&adapter3)) &&
                        adapter3 != NULL) {
                        DXGI_QUERY_VIDEO_MEMORY_INFO local_info, nonlocal_info;
                        memset(&local_info, 0, sizeof local_info);
                        memset(&nonlocal_info, 0, sizeof nonlocal_info);
                        if (SUCCEEDED(IDXGIAdapter3_QueryVideoMemoryInfo(adapter3, 0u, DXGI_MEMORY_SEGMENT_GROUP_LOCAL,
                                                                         &local_info))) {
                            p.has_local_usage = true;
                            p.local_used_bytes = (unsigned long long)local_info.CurrentUsage;
                            p.local_budget_bytes = (unsigned long long)local_info.Budget;
                        }
                        if (SUCCEEDED(IDXGIAdapter3_QueryVideoMemoryInfo(
                                adapter3, 0u, DXGI_MEMORY_SEGMENT_GROUP_NON_LOCAL, &nonlocal_info))) {
                            p.has_nonlocal_usage = true;
                            p.nonlocal_used_bytes = (unsigned long long)nonlocal_info.CurrentUsage;
                            p.nonlocal_budget_bytes = (unsigned long long)nonlocal_info.Budget;
                        }
                        IDXGIAdapter3_Release(adapter3);
                    }
                    probes[count] = p;
                    descs[count] = desc;
                    ++count;
                }
                IDXGIAdapter1_Release(adapter);
            }
            const int chosen = bw_perf_dxgi_adapter_choice(probes, count);
            if (chosen >= 0) {
                char utf8[256];
                const int n = WideCharToMultiByte(CP_UTF8, 0u, descs[chosen].Description, -1, utf8,
                                                  (int)sizeof utf8, NULL, NULL);
                if (n > 0)
                    bw_perf_trim_spaces(s->gpu_name, sizeof s->gpu_name, utf8);
                win_perf.has_luid = 1;
                win_perf.luid_high = (unsigned)descs[chosen].AdapterLuid.HighPart;
                win_perf.luid_low = (unsigned)descs[chosen].AdapterLuid.LowPart;
                const BwPerfGpuMemory mem = bw_perf_dxgi_memory(&probes[chosen]);
                s->vram_used_mb = mem.used_mb;
                s->vram_total_mb = mem.total_mb;
                s->vram_shared = mem.shared;
            }
            IDXGIFactory1_Release(factory);
        }
    }
    if (s->gpu_name[0] == '\0') {
        float vk_vram = -1.f;
        if (vulkan_device(s->gpu_name, sizeof s->gpu_name, &vk_vram) && s->vram_total_mb < 0.f && vk_vram > 0.f)
            s->vram_total_mb = vk_vram;
    }
}

static void win_sample_pdh(BwPerfStats* s) {
    if (!win_perf.pdh_tried) {
        win_perf.pdh_tried = 1;
        win_perf.pdh_lib = library_open("pdh.dll");
        if (win_perf.pdh_lib != NULL) {
            BwPdhOpenQueryW pdh_open = NULL;
            BwPdhAddEnglishCounterW pdh_add = NULL;
            library_function(&pdh_open, sizeof pdh_open, library_symbol(win_perf.pdh_lib, "PdhOpenQueryW"));
            library_function(&pdh_add, sizeof pdh_add, library_symbol(win_perf.pdh_lib, "PdhAddEnglishCounterW"));
            library_function(&win_perf.pdh_collect, sizeof win_perf.pdh_collect,
                             library_symbol(win_perf.pdh_lib, "PdhCollectQueryData"));
            library_function(&win_perf.pdh_array, sizeof win_perf.pdh_array,
                             library_symbol(win_perf.pdh_lib, "PdhGetFormattedCounterArrayW"));
            library_function(&win_perf.pdh_close, sizeof win_perf.pdh_close,
                             library_symbol(win_perf.pdh_lib, "PdhCloseQuery"));
            if (pdh_open != NULL && pdh_add != NULL && win_perf.pdh_collect != NULL && win_perf.pdh_array != NULL &&
                win_perf.pdh_close != NULL) {
                if (pdh_open(NULL, 0u, &win_perf.pdh_query) == ERROR_SUCCESS && win_perf.pdh_query != NULL) {
                    if (pdh_add(win_perf.pdh_query, L"\\GPU Engine(*engtype_3D)\\Utilization Percentage", 0u,
                                &win_perf.pdh_gpu_counter) == ERROR_SUCCESS) {
                        if (win_perf.pdh_collect(win_perf.pdh_query) == ERROR_SUCCESS)
                            win_perf.pdh_primed = 1;
                    } else {
                        win_perf.pdh_close(win_perf.pdh_query);
                        win_perf.pdh_query = NULL;
                    }
                }
            }
        }
        return;
    }
    if (win_perf.pdh_query == NULL || win_perf.pdh_gpu_counter == NULL || win_perf.pdh_collect == NULL ||
        win_perf.pdh_array == NULL)
        return;
    if (win_perf.pdh_collect(win_perf.pdh_query) != ERROR_SUCCESS)
        return;
    if (!win_perf.pdh_primed) {
        win_perf.pdh_primed = 1;
        return;
    }
    DWORD buf_size = 0u, item_count = 0u;
    const PDH_STATUS first =
        win_perf.pdh_array(win_perf.pdh_gpu_counter, PDH_FMT_DOUBLE, &buf_size, &item_count, NULL);
    if (first != (PDH_STATUS)PDH_MORE_DATA || buf_size == 0u || item_count == 0u)
        return;
    const DWORD alloc_items = item_count;
    PDH_FMT_COUNTERVALUE_ITEM_W* items = (PDH_FMT_COUNTERVALUE_ITEM_W*)malloc(buf_size);
    double* matched = (double*)malloc((size_t)alloc_items * sizeof(double));
    double* all = (double*)malloc((size_t)alloc_items * sizeof(double));
    if (items != NULL && matched != NULL && all != NULL) {
        if (win_perf.pdh_array(win_perf.pdh_gpu_counter, PDH_FMT_DOUBLE, &buf_size, &item_count, items) ==
            ERROR_SUCCESS) {
            const DWORD count = item_count < alloc_items ? item_count : alloc_items;
            int matched_n = 0, all_n = 0;
            for (DWORD i = 0u; i < count; ++i) {
                const DWORD st = items[i].FmtValue.CStatus;
                if (st != (DWORD)PDH_CSTATUS_VALID_DATA && st != (DWORD)PDH_CSTATUS_NEW_DATA)
                    continue;
                const double val = items[i].FmtValue.doubleValue;
                all[all_n++] = val;
                if (win_perf.has_luid && items[i].szName != NULL) {
                    char name_utf8[256];
                    if (WideCharToMultiByte(CP_UTF8, 0u, items[i].szName, -1, name_utf8, (int)sizeof name_utf8, NULL,
                                            NULL) > 0 &&
                        bw_perf_pdh_matches_luid(name_utf8, win_perf.luid_high, win_perf.luid_low)) {
                        matched[matched_n++] = val;
                    }
                }
            }
            const float pct = matched_n > 0 ? bw_perf_gpu_engine_sum(matched, matched_n)
                                            : bw_perf_gpu_engine_sum(all, all_n);
            if (pct >= 0.f)
                s->gpu_pct = pct;
        }
    }
    free(all);
    free(matched);
    free(items);
}

static void sample_machine(unsigned long long now_ns) {
    BwPerfStats* s = &g.stats;
    if (!named) {
        named = 1;
        win_read_cpu_name(s->cpu_name, sizeof s->cpu_name);
    }
    FILETIME idle_time, kernel_time, user_time;
    const unsigned long long wall = machine.at_ns != 0ull ? now_ns - machine.at_ns : 0ull;
    if (GetSystemTimes(&idle_time, &kernel_time, &user_time)) {
        const unsigned long long idle = filetime_to_u64(idle_time);
        const unsigned long long kernel = filetime_to_u64(kernel_time);   // includes idle
        const unsigned long long total = kernel + filetime_to_u64(user_time);
        if (machine.at_ns != 0ull) {
            const float pct = bw_perf_cpu_delta_pct(total, idle, machine.cpu_total, machine.cpu_idle);
            if (pct >= 0.f)
                s->cpu_total_pct = pct;
        }
        machine.cpu_total = total;
        machine.cpu_idle = idle;
    }
    const unsigned long long process_us = process_cpu_us();
    if (machine.at_ns != 0ull && wall != 0ull)
        s->cpu_game_pct = bw_perf_machine_percent(process_us, machine.cpu_process_us, wall);
    machine.cpu_process_us = process_us;
    MEMORYSTATUSEX status;
    memset(&status, 0, sizeof status);
    status.dwLength = sizeof status;
    if (GlobalMemoryStatusEx(&status)) {
        s->ram_total_mb = (float)((double)status.ullTotalPhys / 1048576.0);
        s->ram_used_mb = (float)((double)(status.ullTotalPhys - status.ullAvailPhys) / 1048576.0);
    }
    PROCESS_MEMORY_COUNTERS counters;
    if (K32GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof counters))
        s->ram_game_mb = (float)((double)counters.WorkingSetSize / 1048576.0);
    win_sample_dxgi(s);
    win_sample_pdh(s);
    if (!win_perf.card_logged && machine.at_ns != 0ull && s->gpu_name[0] != '\0') {
        win_perf.card_logged = 1;
        fprintf(stderr, "[perf] panel card: \"%s\" (dxgi), %s %.0f/%.0f MB; busy %.0f%%\n", s->gpu_name,
                s->vram_shared ? "shared" : "vram", s->vram_used_mb, s->vram_total_mb, s->gpu_pct);
    }
    machine.at_ns = now_ns;
}

#elif defined(__APPLE__) && (!defined(TARGET_OS_IPHONE) || !TARGET_OS_IPHONE)
// macOS: CPU and RAM from Mach and sysctl, and GPU model, utilization and
// memory from IOAccelerator via dynamically loaded IOKit and CoreFoundation
// so the host needs no extra framework link flags (#535).
enum {
    BW_CF_STRING_UTF8 = 0x08000100u,
    BW_CF_NUMBER_SINT64 = 4,
    BW_CF_NUMBER_DOUBLE = 13,
};

typedef void* (*BwIOServiceMatching)(const char*);
typedef int (*BwIOServiceGetMatchingServices)(unsigned int, void*, unsigned int*);
typedef unsigned int (*BwIOIteratorNext)(unsigned int);
typedef int (*BwIOObjectRelease)(unsigned int);
typedef const void* (*BwIORegistryEntryCreateCFProperty)(unsigned int, const void*, const void*, unsigned int);
typedef int (*BwIORegistryEntryGetParentEntry)(unsigned int, const char*, unsigned int*);

typedef const void* (*BwCFStringCreateWithCString)(const void*, const char*, unsigned int);
typedef unsigned char (*BwCFStringGetCString)(const void*, char*, long, unsigned int);
typedef unsigned long (*BwCFGetTypeID)(const void*);
typedef unsigned long (*BwCFTypeIDFn)(void);
typedef long (*BwCFDataGetLength)(const void*);
typedef const unsigned char* (*BwCFDataGetBytePtr)(const void*);
typedef const void* (*BwCFDictionaryGetValue)(const void*, const void*);
typedef unsigned char (*BwCFNumberGetValue)(const void*, long, void*);
typedef void (*BwCFRelease)(const void*);

static struct {
    int tried;
    int ready;
    void* iokit_lib;
    void* cf_lib;
    BwIOServiceMatching matching;
    BwIOServiceGetMatchingServices get_services;
    BwIOIteratorNext next;
    BwIOObjectRelease release_obj;
    BwIORegistryEntryCreateCFProperty create_prop;
    BwIORegistryEntryGetParentEntry get_parent;
    BwCFStringCreateWithCString cf_str;
    BwCFStringGetCString cf_cstr;
    BwCFGetTypeID cf_type;
    BwCFTypeIDFn cf_str_type;
    BwCFTypeIDFn cf_data_type;
    BwCFTypeIDFn cf_dict_type;
    BwCFTypeIDFn cf_num_type;
    BwCFDataGetLength cf_data_len;
    BwCFDataGetBytePtr cf_data_ptr;
    BwCFDictionaryGetValue cf_dict_get;
    BwCFNumberGetValue cf_num_get;
    BwCFRelease cf_release;
    int card_logged;
} mac_io;

static void reset_machine(void) { mac_io.card_logged = 0; }

static int mac_load_iokit(void) {
    if (mac_io.tried)
        return mac_io.ready;
    mac_io.tried = 1;
    mac_io.iokit_lib = library_open("/System/Library/Frameworks/IOKit.framework/IOKit");
    mac_io.cf_lib = library_open("/System/Library/Frameworks/CoreFoundation.framework/CoreFoundation");
    if (mac_io.iokit_lib == NULL || mac_io.cf_lib == NULL) {
        library_close(mac_io.iokit_lib);
        library_close(mac_io.cf_lib);
        mac_io.iokit_lib = mac_io.cf_lib = NULL;
        return 0;
    }
    library_function(&mac_io.matching, sizeof mac_io.matching, library_symbol(mac_io.iokit_lib, "IOServiceMatching"));
    library_function(&mac_io.get_services, sizeof mac_io.get_services,
                     library_symbol(mac_io.iokit_lib, "IOServiceGetMatchingServices"));
    library_function(&mac_io.next, sizeof mac_io.next, library_symbol(mac_io.iokit_lib, "IOIteratorNext"));
    library_function(&mac_io.release_obj, sizeof mac_io.release_obj,
                     library_symbol(mac_io.iokit_lib, "IOObjectRelease"));
    library_function(&mac_io.create_prop, sizeof mac_io.create_prop,
                     library_symbol(mac_io.iokit_lib, "IORegistryEntryCreateCFProperty"));
    library_function(&mac_io.get_parent, sizeof mac_io.get_parent,
                     library_symbol(mac_io.iokit_lib, "IORegistryEntryGetParentEntry"));
    library_function(&mac_io.cf_str, sizeof mac_io.cf_str,
                     library_symbol(mac_io.cf_lib, "CFStringCreateWithCString"));
    library_function(&mac_io.cf_cstr, sizeof mac_io.cf_cstr, library_symbol(mac_io.cf_lib, "CFStringGetCString"));
    library_function(&mac_io.cf_type, sizeof mac_io.cf_type, library_symbol(mac_io.cf_lib, "CFGetTypeID"));
    library_function(&mac_io.cf_str_type, sizeof mac_io.cf_str_type,
                     library_symbol(mac_io.cf_lib, "CFStringGetTypeID"));
    library_function(&mac_io.cf_data_type, sizeof mac_io.cf_data_type,
                     library_symbol(mac_io.cf_lib, "CFDataGetTypeID"));
    library_function(&mac_io.cf_dict_type, sizeof mac_io.cf_dict_type,
                     library_symbol(mac_io.cf_lib, "CFDictionaryGetTypeID"));
    library_function(&mac_io.cf_num_type, sizeof mac_io.cf_num_type,
                     library_symbol(mac_io.cf_lib, "CFNumberGetTypeID"));
    library_function(&mac_io.cf_data_len, sizeof mac_io.cf_data_len, library_symbol(mac_io.cf_lib, "CFDataGetLength"));
    library_function(&mac_io.cf_data_ptr, sizeof mac_io.cf_data_ptr,
                     library_symbol(mac_io.cf_lib, "CFDataGetBytePtr"));
    library_function(&mac_io.cf_dict_get, sizeof mac_io.cf_dict_get,
                     library_symbol(mac_io.cf_lib, "CFDictionaryGetValue"));
    library_function(&mac_io.cf_num_get, sizeof mac_io.cf_num_get, library_symbol(mac_io.cf_lib, "CFNumberGetValue"));
    library_function(&mac_io.cf_release, sizeof mac_io.cf_release, library_symbol(mac_io.cf_lib, "CFRelease"));
    mac_io.ready = mac_io.matching != NULL && mac_io.get_services != NULL && mac_io.next != NULL &&
                   mac_io.release_obj != NULL && mac_io.create_prop != NULL && mac_io.get_parent != NULL &&
                   mac_io.cf_str != NULL && mac_io.cf_cstr != NULL && mac_io.cf_type != NULL &&
                   mac_io.cf_str_type != NULL && mac_io.cf_data_type != NULL && mac_io.cf_dict_type != NULL &&
                   mac_io.cf_num_type != NULL && mac_io.cf_data_len != NULL && mac_io.cf_data_ptr != NULL &&
                   mac_io.cf_dict_get != NULL && mac_io.cf_num_get != NULL && mac_io.cf_release != NULL;
    if (!mac_io.ready) {
        library_close(mac_io.iokit_lib);
        library_close(mac_io.cf_lib);
        mac_io.iokit_lib = mac_io.cf_lib = NULL;
    }
    return mac_io.ready;
}

static bool mac_cf_read_u64(const void* val, unsigned long long* out) {
    if (val == NULL || out == NULL)
        return false;
    const unsigned long tid = mac_io.cf_type(val);
    if (tid == mac_io.cf_num_type()) {
        long long s64 = 0;
        if (mac_io.cf_num_get(val, BW_CF_NUMBER_SINT64, &s64) && s64 >= 0) {
            *out = (unsigned long long)s64;
            return true;
        }
        double d = 0.0;
        if (mac_io.cf_num_get(val, BW_CF_NUMBER_DOUBLE, &d) && d >= 0.0) {
            *out = (unsigned long long)d;
            return true;
        }
    } else if (tid == mac_io.cf_data_type()) {
        const long len = mac_io.cf_data_len(val);
        const unsigned char* bytes = mac_io.cf_data_ptr(val);
        if (bytes != NULL && (len == 4 || len == 8)) {
            unsigned long long v = 0ull;
            for (long i = 0; i < len; ++i)
                v |= ((unsigned long long)bytes[i]) << (8 * i);
            *out = v;
            return true;
        }
    }
    return false;
}

static bool mac_cf_read_string(const void* val, char* out, size_t size) {
    if (val == NULL || out == NULL || size == 0)
        return false;
    const unsigned long tid = mac_io.cf_type(val);
    char raw[128];
    if (tid == mac_io.cf_str_type()) {
        if (mac_io.cf_cstr(val, raw, (long)sizeof raw, BW_CF_STRING_UTF8)) {
            bw_perf_trim_spaces(out, size, raw);
            return out[0] != '\0';
        }
    } else if (tid == mac_io.cf_data_type()) {
        const long len = mac_io.cf_data_len(val);
        const unsigned char* bytes = mac_io.cf_data_ptr(val);
        if (bytes != NULL && len > 0) {
            const size_t n = (size_t)len < sizeof raw - 1 ? (size_t)len : sizeof raw - 1;
            memcpy(raw, bytes, n);
            raw[n] = '\0';
            bw_perf_trim_spaces(out, size, raw);
            return out[0] != '\0';
        }
    }
    return false;
}

static bool mac_dict_u64(const void* dict, const char* key_name, unsigned long long* out) {
    const void* key = mac_io.cf_str(NULL, key_name, BW_CF_STRING_UTF8);
    if (key == NULL)
        return false;
    const void* val = mac_io.cf_dict_get(dict, key);
    mac_io.cf_release(key);
    return mac_cf_read_u64(val, out);
}

static unsigned long long mac_prop_u64(unsigned int entry, const char* key_name) {
    const void* key = mac_io.cf_str(NULL, key_name, BW_CF_STRING_UTF8);
    if (key == NULL)
        return 0ull;
    const void* val = mac_io.create_prop(entry, key, NULL, 0u);
    mac_io.cf_release(key);
    unsigned long long out = 0ull;
    if (val != NULL) {
        mac_cf_read_u64(val, &out);
        mac_io.cf_release(val);
    }
    return out;
}

static void mac_sample_gpu(BwPerfStats* s, unsigned long long ram_total_bytes) {
    if (!mac_load_iokit())
        return;
    void* match = mac_io.matching("IOAccelerator");
    if (match == NULL)
        return;
    unsigned int iter = 0u;
    if (mac_io.get_services(0u, match, &iter) != 0)
        return;
    const void* kModel = mac_io.cf_str(NULL, "model", BW_CF_STRING_UTF8);
    const void* kStats = mac_io.cf_str(NULL, "PerformanceStatistics", BW_CF_STRING_UTF8);
    int best_rank = -1;
    char best_name[96] = {0};
    float best_pct = -1.f;
    BwPerfGpuMemory best_mem = {-1.f, -1.f, false};

    unsigned int svc = 0u;
    while ((svc = mac_io.next(iter)) != 0u) {
        char name[96] = {0};
        if (kModel != NULL) {
            const void* model_prop = mac_io.create_prop(svc, kModel, NULL, 0u);
            if (model_prop != NULL) {
                mac_cf_read_string(model_prop, name, sizeof name);
                mac_io.cf_release(model_prop);
            }
        }
        unsigned long long vram_total_mb = mac_prop_u64(svc, "VRAM,totalMB");
        if (vram_total_mb == 0ull || name[0] == '\0') {
            unsigned int parent = 0u;
            if (mac_io.get_parent(svc, "IOService", &parent) == 0 && parent != 0u) {
                if (vram_total_mb == 0ull)
                    vram_total_mb = mac_prop_u64(parent, "VRAM,totalMB");
                if (name[0] == '\0' && kModel != NULL) {
                    const void* pmodel = mac_io.create_prop(parent, kModel, NULL, 0u);
                    if (pmodel != NULL) {
                        mac_cf_read_string(pmodel, name, sizeof name);
                        mac_io.cf_release(pmodel);
                    }
                }
                mac_io.release_obj(parent);
            }
        }
        float util_pct = -1.f;
        bool has_vram_used = false, has_sys_used = false;
        unsigned long long vram_used = 0ull, sys_used = 0ull;
        if (kStats != NULL) {
            const void* stats_prop = mac_io.create_prop(svc, kStats, NULL, 0u);
            if (stats_prop != NULL && mac_io.cf_type(stats_prop) == mac_io.cf_dict_type()) {
                unsigned long long busy = 0ull;
                if (mac_dict_u64(stats_prop, "Device Utilization %", &busy) ||
                    mac_dict_u64(stats_prop, "GPU Activity(%)", &busy)) {
                    util_pct = busy > 100ull ? 100.f : (float)busy;
                }
                has_vram_used = mac_dict_u64(stats_prop, "vramUsedBytes", &vram_used);
                has_sys_used = mac_dict_u64(stats_prop, "In use system memory", &sys_used) ||
                               mac_dict_u64(stats_prop, "Alloc system memory", &sys_used);
            }
            if (stats_prop != NULL)
                mac_io.cf_release(stats_prop);
        }
        const BwPerfGpuMemory mem = bw_perf_mac_gpu_memory(has_vram_used, vram_used, vram_total_mb, has_sys_used,
                                                           sys_used, ram_total_bytes);
        int rank = 0;
        if (!mem.shared && mem.total_mb > 0.f)
            rank = 3;
        else if (util_pct >= 0.f || mem.total_mb > 0.f)
            rank = 2;
        else if (name[0] != '\0')
            rank = 1;
        if (rank > best_rank) {
            best_rank = rank;
            snprintf(best_name, sizeof best_name, "%s", name);
            best_pct = util_pct;
            best_mem = mem;
        }
        mac_io.release_obj(svc);
    }
    if (kModel != NULL)
        mac_io.cf_release(kModel);
    if (kStats != NULL)
        mac_io.cf_release(kStats);
    mac_io.release_obj(iter);

    if (best_rank > 0) {
        if (best_name[0] != '\0')
            snprintf(s->gpu_name, sizeof s->gpu_name, "%s", best_name);
        if (best_pct >= 0.f)
            s->gpu_pct = best_pct;
        if (best_mem.total_mb > 0.f) {
            s->vram_total_mb = best_mem.total_mb;
            s->vram_used_mb = best_mem.used_mb;
            s->vram_shared = best_mem.shared;
        }
        if (!mac_io.card_logged) {
            mac_io.card_logged = 1;
            fprintf(stderr, "[perf] panel card: \"%s\" (iokit), %s %.0f/%.0f MB; busy %.0f%%\n",
                    s->gpu_name[0] != '\0' ? s->gpu_name : "?", s->vram_shared ? "shared" : "vram", s->vram_used_mb,
                    s->vram_total_mb, s->gpu_pct);
        }
    }
}

static void sample_machine(unsigned long long now_ns) {
    BwPerfStats* s = &g.stats;
    if (!named) {
        named = 1;
        char brand[128];
        size_t len = sizeof brand;
        if (sysctlbyname("machdep.cpu.brand_string", brand, &len, NULL, 0) == 0 && len > 0) {
            brand[len < sizeof brand ? len : sizeof brand - 1] = '\0';
            bw_perf_trim_spaces(s->cpu_name, sizeof s->cpu_name, brand);
        }
    }
    const unsigned long long wall = machine.at_ns != 0ull ? now_ns - machine.at_ns : 0ull;
    unsigned long long ram_total_bytes = 0ull;
    {
        uint64_t memsize = 0;
        size_t len = sizeof memsize;
        if (sysctlbyname("hw.memsize", &memsize, &len, NULL, 0) == 0 && memsize > 0u) {
            ram_total_bytes = (unsigned long long)memsize;
            s->ram_total_mb = (float)((double)ram_total_bytes / 1048576.0);
        }
    }
    const mach_port_t host = mach_host_self();
    natural_t cpu_count = 0u;
    processor_info_array_t cpu_info = NULL;
    mach_msg_type_number_t cpu_info_count = 0u;
    if (host_processor_info(host, PROCESSOR_CPU_LOAD_INFO, &cpu_count, &cpu_info, &cpu_info_count) == KERN_SUCCESS &&
        cpu_info != NULL) {
        unsigned long long total = 0ull, idle = 0ull;
        for (natural_t i = 0u; i < cpu_count; ++i) {
            const integer_t* ticks = &cpu_info[i * CPU_STATE_MAX];
            const unsigned long long u = (unsigned long long)(unsigned int)ticks[CPU_STATE_USER];
            const unsigned long long sy = (unsigned long long)(unsigned int)ticks[CPU_STATE_SYSTEM];
            const unsigned long long ni = (unsigned long long)(unsigned int)ticks[CPU_STATE_NICE];
            const unsigned long long id = (unsigned long long)(unsigned int)ticks[CPU_STATE_IDLE];
            total += u + sy + ni + id;
            idle += id;
        }
        vm_deallocate(mach_task_self(), (vm_address_t)cpu_info, (vm_size_t)cpu_info_count * sizeof(integer_t));
        if (machine.at_ns != 0ull) {
            const float pct = bw_perf_cpu_delta_pct(total, idle, machine.cpu_total, machine.cpu_idle);
            if (pct >= 0.f)
                s->cpu_total_pct = pct;
        }
        machine.cpu_total = total;
        machine.cpu_idle = idle;
    }
    vm_size_t page_size = 0;
    vm_statistics64_data_t vm;
    mach_msg_type_number_t vm_count = HOST_VM_INFO64_COUNT;
    if (host_page_size(host, &page_size) == KERN_SUCCESS && page_size > 0 &&
        host_statistics64(host, HOST_VM_INFO64, (host_info64_t)&vm, &vm_count) == KERN_SUCCESS) {
        const unsigned long long used_bytes = bw_perf_mac_vm_used_bytes(
            (unsigned long long)vm.internal_page_count, (unsigned long long)vm.purgeable_count,
            (unsigned long long)vm.wire_count, (unsigned long long)vm.compressor_page_count,
            (unsigned long long)page_size, ram_total_bytes);
        if (used_bytes > 0ull)
            s->ram_used_mb = (float)((double)used_bytes / 1048576.0);
    }
    mach_port_deallocate(mach_task_self(), host);

    struct rusage ru;
    if (getrusage(RUSAGE_SELF, &ru) == 0) {
        const unsigned long long process_us =
            (unsigned long long)ru.ru_utime.tv_sec * 1000000ull + (unsigned long long)ru.ru_utime.tv_usec +
            (unsigned long long)ru.ru_stime.tv_sec * 1000000ull + (unsigned long long)ru.ru_stime.tv_usec;
        if (machine.at_ns != 0ull && wall != 0ull)
            s->cpu_game_pct = bw_perf_machine_percent(process_us, machine.cpu_process_us, wall);
        machine.cpu_process_us = process_us;
    }
    task_vm_info_data_t tvm;
    mach_msg_type_number_t tvm_count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&tvm, &tvm_count) == KERN_SUCCESS &&
        tvm.phys_footprint > 0u) {
        s->ram_game_mb = (float)((double)tvm.phys_footprint / 1048576.0);
    }
    mac_sample_gpu(s, ram_total_bytes);
    machine.at_ns = now_ns;
}

#else
static void reset_machine(void) {}
static void sample_machine(unsigned long long now_ns) { (void)now_ns; }

#endif
