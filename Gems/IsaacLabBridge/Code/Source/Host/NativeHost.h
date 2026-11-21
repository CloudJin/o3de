/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */
#pragma once

#include <AzCore/std/string/string.h>

namespace IsaacLabBridge::Host
{
    //! In-process Atom/Game host used by the Lab Python 3.12 extension.
    //! Does not activate IsaacLabBridgeSystemComponent (no TCP listener, no pose shm).
    class NativeHost
    {
    public:
        struct CreateParams
        {
            AZStd::string enginePath;
            AZStd::string projectPath;
            AZStd::string projectBuildPath{ "build/windows" };
            AZStd::string profileBinPath;
            AZStd::string logPath;
        };

        static NativeHost& Instance();

        //! Starts GameApplication, loads CrySystem from the existing profile bin by absolute path,
        //! and queues LoadLevel isaaclabempty via the project's cached autoexec.cfg.
        bool Create(const CreateParams& params, AZStd::string& error);

        //! One launcher-equivalent frame: pump Windows messages, TickSystem, ISystem pre/tick/post.
        bool Tick(AZStd::string& error);

        bool LoadMinScene(AZStd::string& error);

        //! Launcher shutdown order: Release ISystem, GameApplication::Stop, unload CrySystem.
        void Close();

        bool IsOpen() const;
        unsigned long ProcessId() const;
        void* WindowHandle() const;
        unsigned TickCount() const { return m_tickCount; }
        bool LevelRequested() const { return m_levelRequested; }

    private:
        NativeHost() = default;
        ~NativeHost();
        NativeHost(const NativeHost&) = delete;
        NativeHost& operator=(const NativeHost&) = delete;

        void Shutdown();

        bool m_open = false;
        bool m_levelRequested = false;
        unsigned m_tickCount = 0;
        AZStd::string m_profileBinPath;
        AZStd::string m_cacheRoot;
    };
}