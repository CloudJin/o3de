/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <AzTest/AzTest.h>

#include <IsaacLabBridge/LatencyStats.h>

#include <cstdint>

namespace UnitTest
{
    using IsaacLabBridge::LatencyStats;

    TEST(IsaacLabBridgeLatencyStats, ResetClearsEverySample)
    {
        // A new window (and, on the mapper, a new LoadScene/Clear) starts empty so the first
        // liveness line cannot mix samples from the previous session.
        LatencyStats stats;
        EXPECT_TRUE(stats.Empty());
        stats.Record(10);
        stats.Record(20);
        stats.Reset();
        EXPECT_TRUE(stats.Empty());
        EXPECT_EQ(stats.Count(), 0u);
    }

    TEST(IsaacLabBridgeLatencyStats, EvenCountMedianAndNearestRankP95)
    {
        // 20 samples 1..20: min 1, max 20, mean 10.5, median 10.5, nearest-rank p95 = 19
        // (ceil(0.95*20)-1 = 18, 0-based -> 19).
        LatencyStats stats;
        for (std::uint32_t value = 1; value <= 20; ++value)
        {
            stats.Record(value);
        }
        EXPECT_EQ(stats.Count(), 20u);
        EXPECT_DOUBLE_EQ(stats.Min(), 1.0);
        EXPECT_DOUBLE_EQ(stats.Max(), 20.0);
        EXPECT_DOUBLE_EQ(stats.Mean(), 10.5);
        EXPECT_DOUBLE_EQ(stats.Median(), 10.5);
        EXPECT_DOUBLE_EQ(stats.P95(), 19.0);
    }

    TEST(IsaacLabBridgeLatencyStats, OddCountUnsortedInput)
    {
        LatencyStats stats;
        stats.Record(4);
        stats.Record(1);
        stats.Record(9);
        EXPECT_DOUBLE_EQ(stats.Median(), 4.0);
        EXPECT_DOUBLE_EQ(stats.P95(), 9.0);
        EXPECT_DOUBLE_EQ(stats.Min(), 1.0);
        EXPECT_DOUBLE_EQ(stats.Max(), 9.0);
    }

    TEST(IsaacLabBridgeLatencyStats, NewSessionUsesOnlyNewSamples)
    {
        LatencyStats stats;
        stats.Record(100);
        stats.Record(200);
        stats.Reset();
        stats.Record(7);
        EXPECT_EQ(stats.Count(), 1u);
        EXPECT_DOUBLE_EQ(stats.Min(), 7.0);
        EXPECT_DOUBLE_EQ(stats.Max(), 7.0);
        EXPECT_DOUBLE_EQ(stats.Median(), 7.0);
        EXPECT_DOUBLE_EQ(stats.P95(), 7.0);
        EXPECT_DOUBLE_EQ(stats.Mean(), 7.0);
    }
} // namespace UnitTest
