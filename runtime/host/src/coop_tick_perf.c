// SPDX-License-Identifier: GPL-3.0-or-later
//
// BlueWake coop tick-perf instrumentation (2026-12-02).
//
// Translation unit kept as a non-empty compilation unit so builds that
// list src/coop_tick_perf.c in their source list still find a file to
// compile. All logic is static-inline inside coop_tick_perf.h; each
// translation unit that includes the header gets its own per-process
// state.

#include "coop_tick_perf.h"
