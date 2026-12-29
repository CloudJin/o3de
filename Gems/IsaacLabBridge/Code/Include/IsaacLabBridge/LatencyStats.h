/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace IsaacLabBridge
{
    //! Publish-to-apply latency samples for one liveness window (or one scene, until Reset).
    //!
    //! Pure C++ so the percentiles can be unit-tested without the engine. Samples are in
    //! milliseconds. Median is the middle sample, or the average of the two central samples
    //! when the count is even. Percentile p in (0, 1] uses the nearest-rank method:
    //! index = ceil(p * n) - 1.
    class LatencyStats
    {
    public:
        void Record(std::uint32_t milliseconds)
        {
            m_samples.push_back(milliseconds);
        }

        void Reset()
        {
            m_samples.clear();
        }

        bool Empty() const
        {
            return m_samples.empty();
        }

        std::size_t Count() const
        {
            return m_samples.size();
        }

        std::uint32_t Min() const
        {
            return *std::min_element(m_samples.begin(), m_samples.end());
        }

        std::uint32_t Max() const
        {
            return *std::max_element(m_samples.begin(), m_samples.end());
        }

        double Mean() const
        {
            double sum = 0.0;
            for (const std::uint32_t sample : m_samples)
            {
                sum += static_cast<double>(sample);
            }
            return sum / static_cast<double>(m_samples.size());
        }

        double Median() const
        {
            std::vector<std::uint32_t> sorted = m_samples;
            std::sort(sorted.begin(), sorted.end());
            const std::size_t count = sorted.size();
            if ((count % 2u) == 1u)
            {
                return static_cast<double>(sorted[count / 2u]);
            }
            const double lo = static_cast<double>(sorted[(count / 2u) - 1u]);
            const double hi = static_cast<double>(sorted[count / 2u]);
            return (lo + hi) * 0.5;
        }

        //! \param proportion in (0, 1], e.g. 0.95 for p95. Empty windows or non-positive
        //! proportions are not valid and must not be called.
        double Percentile(double proportion) const
        {
            std::vector<std::uint32_t> sorted = m_samples;
            std::sort(sorted.begin(), sorted.end());
            const auto rank = static_cast<std::size_t>(std::ceil(proportion * static_cast<double>(sorted.size())));
            const std::size_t index = rank == 0 ? 0 : std::min(sorted.size() - 1, rank - 1);
            return static_cast<double>(sorted[index]);
        }

        double P95() const
        {
            return Percentile(0.95);
        }

    private:
        std::vector<std::uint32_t> m_samples;
    };
} // namespace IsaacLabBridge
