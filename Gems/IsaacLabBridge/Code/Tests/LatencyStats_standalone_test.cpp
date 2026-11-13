/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

// Standalone (no AzCore): g++ -std=c++17 -o latency_stats_test LatencyStats_standalone_test.cpp
//   or cl /std:c++17 /EHsc LatencyStats_standalone_test.cpp

#include <IsaacLabBridge/LatencyStats.h>

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace
{
    int g_failures = 0;

    void ExpectTrue(bool condition, const char* message)
    {
        if (!condition)
        {
            std::fprintf(stderr, "FAIL: %s\n", message);
            ++g_failures;
        }
    }

    void ExpectEq(double actual, double expected, const char* message)
    {
        if (std::fabs(actual - expected) > 1e-9)
        {
            std::fprintf(stderr, "FAIL: %s (got %.3f, expected %.3f)\n", message, actual, expected);
            ++g_failures;
        }
    }
}

int main()
{
    using IsaacLabBridge::LatencyStats;

    // A new window (and, on the mapper, a new LoadScene/Clear) starts empty so the first
    // liveness line cannot mix samples from the previous session.
    LatencyStats stats;
    ExpectTrue(stats.Empty(), "fresh stats start empty");
    stats.Record(10);
    stats.Record(20);
    stats.Reset();
    ExpectTrue(stats.Empty(), "Reset clears every sample");
    ExpectTrue(stats.Count() == 0, "Reset count is 0");

    // 20 samples 1..20: min 1, max 20, mean 10.5, median 10.5, nearest-rank p95 = 19
    // (ceil(0.95*20)-1 = 18, 0-based -> 19).
    for (std::uint32_t value = 1; value <= 20; ++value)
    {
        stats.Record(value);
    }
    ExpectTrue(stats.Count() == 20, "recorded 20 samples");
    ExpectEq(stats.Min(), 1.0, "min");
    ExpectEq(stats.Max(), 20.0, "max");
    ExpectEq(stats.Mean(), 10.5, "mean of 1..20");
    ExpectEq(stats.Median(), 10.5, "even-count median is the average of 10 and 11");
    ExpectEq(stats.P95(), 19.0, "nearest-rank p95 of 1..20 is 19");

    stats.Reset();
    stats.Record(4);
    stats.Record(1);
    stats.Record(9);
    ExpectEq(stats.Median(), 4.0, "odd-count median is the middle sample");
    ExpectEq(stats.P95(), 9.0, "nearest-rank p95 of 3 samples is the last");
    ExpectEq(stats.Min(), 1.0, "min of unsorted input");
    ExpectEq(stats.Max(), 9.0, "max of unsorted input");

    // After Reset, a later session's first line uses only the new samples.
    stats.Reset();
    stats.Record(7);
    ExpectTrue(stats.Count() == 1, "new session has one sample");
    ExpectEq(stats.Min(), 7.0, "new session min is not a leftover");
    ExpectEq(stats.Max(), 7.0, "new session max is not a leftover");
    ExpectEq(stats.Median(), 7.0, "new session median is not a leftover");
    ExpectEq(stats.P95(), 7.0, "new session p95 is not a leftover");
    ExpectEq(stats.Mean(), 7.0, "new session mean is not a leftover");

    if (g_failures != 0)
    {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return 1;
    }
    std::puts("LatencyStats standalone tests passed");
    return 0;
}
