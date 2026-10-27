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

#include <cstdarg>
#include <cstdio>

namespace IsaacLabBridge
{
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
        azvsnprintf(buffer, AZ_ARRAY_SIZE(buffer), format, args);
        va_end(args);
        AZ_Info("IsaacLabBridge", "%s", buffer);
        fflush(stdout);
    }

    inline void BridgeLogWarning(const char* format, ...)
    {
        char buffer[2048];
        va_list args;
        va_start(args, format);
        azvsnprintf(buffer, AZ_ARRAY_SIZE(buffer), format, args);
        va_end(args);
        AZ_Warning("IsaacLabBridge", false, "%s", buffer);
        fflush(stdout);
    }

    inline void BridgeLogError(const char* format, ...)
    {
        char buffer[2048];
        va_list args;
        va_start(args, format);
        azvsnprintf(buffer, AZ_ARRAY_SIZE(buffer), format, args);
        va_end(args);
        AZ_Error("IsaacLabBridge", false, "%s", buffer);
        fflush(stdout);
    }
} // namespace IsaacLabBridge
