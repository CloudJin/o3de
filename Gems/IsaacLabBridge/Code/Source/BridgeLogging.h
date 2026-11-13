/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#pragma once

#include <AzCore/Debug/Trace.h>
#include <AzCore/base.h>
#include <AzCore/std/chrono/chrono.h>

#include <cstdarg>
#include <cstdio>

namespace IsaacLabBridge
{
    //! Unix-epoch wall clock in milliseconds - the clock the Python publisher stamps frames
    //! with (time.time_ns() // 1_000_000), so the two ends' values compare directly.
    inline AZ::u64 WallClockMs()
    {
        return static_cast<AZ::u64>(AZStd::chrono::duration_cast<AZStd::chrono::milliseconds>(
            AZStd::chrono::system_clock::now().time_since_epoch()).count());
    }

    // Every bridge line starts with "[t=<epoch seconds>.<ms>]": the engine's own log prefix
    // has one-second resolution, too coarse to line bridge events up against the Python
    // side's timestamps (same clock, see WallClockMs).
    inline void FormatBridgeLogLine(char* buffer, size_t bufferSize, const char* format, va_list args)
    {
        const AZ::u64 nowMs = WallClockMs();
        const int prefixLength = azsnprintf(buffer, bufferSize, "[t=%llu.%03llu] ",
            static_cast<unsigned long long>(nowMs / 1000), static_cast<unsigned long long>(nowMs % 1000));
        const size_t offset = prefixLength > 0 && static_cast<size_t>(prefixLength) < bufferSize ? prefixLength : 0;
        azvsnprintf(buffer + offset, bufferSize - offset, format, args);
    }

    // Diagnostic durability: the launcher runs with stdout redirected to a file, and smoke
    // runs terminate it with taskkill /F. The C runtime fully buffers redirected stdout,
    // so every bridge log line flushes stdout immediately; at a few lines per second worst
    // case, the cost is negligible. The helpers live in this shared header because the
    // private sources compile into a single unity-build unit - a file-local copy of the
    // same name in every source would collide there.
    inline void BridgeLogInfo(const char* format, ...)
    {
        char buffer[2048];
        va_list args;
        va_start(args, format);
        FormatBridgeLogLine(buffer, AZ_ARRAY_SIZE(buffer), format, args);
        va_end(args);
        AZ_Info("IsaacLabBridge", "%s", buffer);
        fflush(stdout);
    }

    inline void BridgeLogWarning(const char* format, ...)
    {
        char buffer[2048];
        va_list args;
        va_start(args, format);
        FormatBridgeLogLine(buffer, AZ_ARRAY_SIZE(buffer), format, args);
        va_end(args);
        AZ_Warning("IsaacLabBridge", false, "%s", buffer);
        fflush(stdout);
    }

    inline void BridgeLogError(const char* format, ...)
    {
        char buffer[2048];
        va_list args;
        va_start(args, format);
        FormatBridgeLogLine(buffer, AZ_ARRAY_SIZE(buffer), format, args);
        va_end(args);
        AZ_Error("IsaacLabBridge", false, "%s", buffer);
        fflush(stdout);
    }
} // namespace IsaacLabBridge
