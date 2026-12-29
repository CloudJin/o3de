/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#define AZ_STRING_EXPLICIT_SPECIALIZATION
#include <AzCore/std/string/string.h>
#undef AZ_STRING_EXPLICIT_SPECIALIZATION

namespace AZStd
{
    // explicit specialization
    template class AZCORE_API_EXPORT basic_string<char>;
    //template class basic_string<wchar_t>;
}

// NONRELEASE_CLOSE_AZCORE_STRING_GUARD_V1 + ENVFIX_F955_V1: forensic only.
// Arm via CRT env ISAACLAB_NR_AZCORE_STRING_GUARD=1 (_putenv_s from NativeHost; SetEnvironmentVariableA alone is invisible to _dupenv_s).
#include <AzCore/base.h>
#include <cstdio>
#include <cstring>
#include <excpt.h>
#include <process.h>
#include <stdlib.h>

static void IsaacLabNrAzCoreStringHitLog(const char* tag, const char* p, int nlog)
{
    const unsigned long pid = static_cast<unsigned long>(_getpid());
    char path[512];
    _snprintf_s(
        path,
        _TRUNCATE,
        "C:\\Users\\cloud.jin\\Workspace\\tmp\\ptc76_nr_close_azcore_string_envfix_f955_evidence_pid%lu.txt",
        pid);
    FILE* ef = nullptr;
    if (fopen_s(&ef, path, "a") == 0 && ef)
    {
        fprintf(ef, "%s: HIT bad C-str pid=%lu ptr=%p hit#=%d\n", tag, pid, static_cast<const void*>(p), nlog);
        fclose(ef);
    }
    fprintf(stderr, "AzCore: %s: HIT bad C-str pid=%lu ptr=%p hit#=%d\n", tag, pid, static_cast<const void*>(p), nlog);
}

// Always SEH-protected length. Used by r==2 (disabled) path so Traits::length is never unguarded (0xF955).
extern "C" AZCORE_API int IsaacLabNrAzCoreCStrLengthSeh(const char* p, size_t* out_len)
{
    if (out_len)
    {
        *out_len = 0;
    }
    if (!p)
    {
        return 0;
    }
    size_t n = 0;
    __try
    {
        while (p[n] != '\0')
        {
            ++n;
            if (n > (16u * 1024u * 1024u))
            {
                return 0;
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        static int s_hit_logs = 0;
        const int nlog = ++s_hit_logs;
        if (nlog <= 8)
        {
            IsaacLabNrAzCoreStringHitLog("NONRELEASE_CLOSE_AZCORE_STRING_ENVFIX_F955_V1", p, nlog);
        }
        return 0;
    }
    if (out_len)
    {
        *out_len = n;
    }
    return 1;
}

extern "C" AZCORE_API int IsaacLabNrAzCoreCStrReadable(const char* p, size_t* out_len)
{
    if (out_len)
    {
        *out_len = 0;
    }
    char* en = nullptr;
    size_t enLen = 0;
    if (_dupenv_s(&en, &enLen, "ISAACLAB_NR_AZCORE_STRING_GUARD") != 0 || en == nullptr || en[0] == '\0' || en[0] == '0')
    {
        if (en)
        {
            free(en);
        }
        return 2; // disabled (caller must still use LengthSeh — never unguarded Traits::length)
    }
    free(en);
    static int s_armed_seen_logs = 0;
    if (s_armed_seen_logs < 2)
    {
        ++s_armed_seen_logs;
        const unsigned long pid = static_cast<unsigned long>(_getpid());
        fprintf(stderr, "AzCore: NONRELEASE_CLOSE_AZCORE_STRING_ENVFIX_F955_V1: armed visible via _dupenv_s pid=%lu\n", pid);
        char path[512];
        _snprintf_s(path, _TRUNCATE, "C:\\Users\\cloud.jin\\Workspace\\tmp\\ptc76_nr_close_azcore_string_envfix_f955_evidence_pid%lu.txt", pid);
        FILE* ef = nullptr;
        if (fopen_s(&ef, path, "a") == 0 && ef)
        {
            fprintf(ef, "NONRELEASE_CLOSE_AZCORE_STRING_ENVFIX_F955_V1: armed visible via _dupenv_s pid=%lu\n", pid);
            fclose(ef);
        }
    }
    static int s_tripped = 0;
    if (s_tripped)
    {
        return 0;
    }
    if (!p)
    {
        return 0;
    }
    size_t n = 0;
    __try
    {
        while (p[n] != '\0')
        {
            ++n;
            if (n > (16u * 1024u * 1024u))
            {
                return 0;
            }
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        s_tripped = 1;
        static int s_hit_logs = 0;
        const int nlog = ++s_hit_logs;
        if (nlog <= 8)
        {
            IsaacLabNrAzCoreStringHitLog("NONRELEASE_CLOSE_AZCORE_STRING_GUARD_V1", p, nlog);
        }
        return 0;
    }
    if (out_len)
    {
        *out_len = n;
    }
    return 1;
}
