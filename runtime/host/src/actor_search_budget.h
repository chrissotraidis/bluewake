#ifndef BLUEWAKE_ACTOR_SEARCH_BUDGET_H
#define BLUEWAKE_ACTOR_SEARCH_BUDGET_H

#include <stdbool.h>
#include <stdint.h>

// The native no-match iteration visits blocks of 10,4,2,5,2,3,2,2,5
// instructions. All costs are positive: fitting the last deadline and the
// next chassis boundary proves that every intervening leader also fits.
// Compare before subtracting, including at the signed counter limits.
static inline bool bluewake_actor_search_iteration_fits(
    int64_t downcount, int64_t budget, int64_t deadline) {
    return budget > 0 && downcount > -budget + 35 &&
           (deadline <= 0 || downcount >= -deadline + 35);
}

// The native search loop consumes exactly 35 cycles for every skipped node,
// while its budget and deadline remain fixed for the whole host-side walk.
// Compute how many iterations can fit once instead of repeating the two
// signed comparisons for every node. Unsigned differences avoid overflow when
// downcount and a threshold have opposite signs.
static inline uint64_t bluewake_actor_search_iteration_limit(
    int64_t downcount, int64_t budget, int64_t deadline) {
    if (budget <= 0)
        return 0u;

    const int64_t budget_threshold = -budget + 35;
    if (downcount <= budget_threshold)
        return 0u;
    const uint64_t budget_delta = (uint64_t)downcount -
                                  (uint64_t)budget_threshold;
    uint64_t limit = budget_delta / 35u +
                     (budget_delta % 35u != 0u ? 1u : 0u);

    if (deadline > 0) {
        const int64_t deadline_threshold = -deadline + 35;
        if (downcount < deadline_threshold)
            return 0u;
        const uint64_t deadline_delta = (uint64_t)downcount -
                                        (uint64_t)deadline_threshold;
        const uint64_t deadline_limit = deadline_delta / 35u + 1u;
        if (deadline_limit < limit)
            limit = deadline_limit;
    }
    return limit;
}

#endif
