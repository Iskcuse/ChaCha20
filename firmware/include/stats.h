/**
 * @file stats.h
 * @brief Small descriptive-statistics helper for timing samples.
 *
 * We report the median (robust against the occasional interrupt or Wi-Fi
 * retransmission), the mean, the 95th percentile and min/max.
 */
#ifndef STATS_H
#define STATS_H

#include <stddef.h>
#include <stdint.h>

#include <algorithm>

struct Stats {
    uint32_t min = 0;
    uint32_t max = 0;
    uint32_t median = 0;
    uint32_t p95 = 0;
    double mean = 0.0;
    size_t n = 0;
};

/** Compute statistics. NOTE: sorts `values` in place. */
inline Stats computeStats(uint32_t *values, size_t n)
{
    Stats s;
    s.n = n;
    if (n == 0) {
        return s;
    }
    std::sort(values, values + n);

    double sum = 0.0;
    for (size_t i = 0; i < n; i++) {
        sum += values[i];
    }
    s.mean = sum / (double)n;
    s.min = values[0];
    s.max = values[n - 1];
    s.median = (n % 2) ? values[n / 2]
                       : (uint32_t)(((uint64_t)values[n / 2 - 1] + values[n / 2]) / 2);
    /* nearest-rank 95th percentile */
    size_t rank = (size_t)((95 * n + 99) / 100);  /* ceil(0.95 * n) */
    if (rank < 1) {
        rank = 1;
    }
    s.p95 = values[rank - 1];
    return s;
}

#endif  // STATS_H
