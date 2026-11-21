/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <Host/NativeHost.h>

#include <AzCore/Component/TickBus.h>
#include <AzCore/Console/IConsole.h>
#include <AzCore/Debug/Trace.h>
#include <AzCore/Interface/Interface.h>
#include <AzCore/IO/Path/Path.h>
#include <AzCore/Module/DynamicModuleHandle.h>
#include <AzCore/Settings/SettingsRegistry.h>
#include <AzCore/Settings/SettingsRegistryMergeUtils.h>
#include <AzCore/Component/ComponentApplicationLifecycle.h>
#include <AzCore/std/smart_ptr/unique_ptr.h>
#include <AzFramework/API/ApplicationAPI.h>
#include <AzFramework/Components/NativeUISystemComponent.h>
#include <AzGameFramework/Application/GameApplication.h>
#include <Atom/RPI.Public/ViewportContext.h>
#include <Atom/RPI.Public/ViewportContextBus.h>
#include <Atom/Bootstrap/DefaultWindowBus.h>

#include <ISystem.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

namespace IsaacLabBridge::Host
{
    namespace
    {
        AZStd::unique_ptr<AzGameFramework::GameApplication> s_app;
        AZStd::unique_ptr<AZ::DynamicModuleHandle> s_crySystemLib;
        ISystem* s_system = nullptr;
        AZStd::vector<AZStd::string> s_argStorage;
        AZStd::vector<char*> s_argPointers;

        void BuildArgv(const NativeHost::CreateParams& params, int& outArgc, char**& outArgv)
        {
            s_argStorage.clear();
            s_argPointers.clear();
            s_argStorage.push_back("isaaclab_o3de_native");
            s_argStorage.push_back("--project-path=" + params.projectPath);
            s_argStorage.push_back("--engine-path=" + params.enginePath);
            s_argStorage.push_back("--project-build-path=" + params.projectBuildPath);
            if (!params.logPath.empty())
            {
                s_argStorage.push_back("--project-log-path=" + params.logPath);
            }
            s_argStorage.push_back("--regset=/Amazon/AzCore/Bootstrap/wait_for_connect=0");
            s_argStorage.push_back("--regset=/Amazon/AzCore/Bootstrap/connect_to_remote=0");
            s_argStorage.push_back("--regset=/Amazon/AzCore/Streamer/UseAllHardware=true");
            // Prevent the project gem list from loading IsaacLabBridge.dll, which would
            // Activate the TCP/shm system component.
            s_argStorage.push_back("--regremove=/O3DE/Gems/IsaacLabBridge");
            s_argStorage.push_back("--regremove=/O3DE/Gems/IsaacLabBridge/Targets/IsaacLabBridge/Modules");

            s_argPointers.reserve(s_argStorage.size());
            for (AZStd::string& arg : s_argStorage)
            {
                s_argPointers.push_back(arg.data());
            }
            outArgc = static_cast<int>(s_argPointers.size());
            outArgv = s_argPointers.data();
        }

        AZStd::string Join(const AZStd::string& dir, const char* file)
        {
            AZ::IO::FixedMaxPath path(dir);
            path /= file;
            return AZStd::string(path.LexicallyNormal().Native().c_str());
        }
    }

    NativeHost& NativeHost::Instance()
    {
        static NativeHost s_instance;
        return s_instance;
    }

    NativeHost::~NativeHost()
    {
        Shutdown();
    }

    bool NativeHost::Create(const CreateParams& params, AZStd::string& error)
    {
        if (m_open)
        {
            error = "NativeHost is already open; close it before creating a new context.";
            return false;
        }
        if (AZ::Interface<AZ::ComponentApplicationRequests>::Get() != nullptr)
        {
            error = "An O3DE ComponentApplication is already registered in this process.";
            return false;
        }
        if (params.enginePath.empty() || params.projectPath.empty() || params.profileBinPath.empty())
        {
            error = "engine_path, project_path and profile_bin_path are required.";
            return false;
        }

        m_profileBinPath = params.profileBinPath;
        m_levelRequested = false;
        m_tickCount = 0;

        const AZStd::string bootstrapJson = R"([
            { "op": "add", "path": "/O3DE", "value": { "Runtime": { "Manifest": { "Project": { "project_name": "IsaacLabO3DEProject" } } } } },
            { "op": "add", "path": "/Amazon", "value": { "AzCore": { "Bootstrap": {} } } }
        ])";

        AZ::ComponentApplicationSettings componentAppSettings;
        componentAppSettings.m_setregBootstrapJson = bootstrapJson;
        componentAppSettings.m_setregFormat = AZ::SettingsRegistryInterface::Format::JsonPatch;

        int argc = 0;
        char** argv = nullptr;
        BuildArgv(params, argc, argv);

        s_app = AZStd::make_unique<AzGameFramework::GameApplication>(argc, argv, AZStd::move(componentAppSettings));
        auto* registry = AZ::SettingsRegistry::Get();
        if (registry == nullptr)
        {
            error = "Settings registry was not created by GameApplication.";
            s_app.reset();
            return false;
        }

        constexpr AZStd::string_view launcherTypeTag = "/O3DE/Runtime/LauncherType";
        registry->Set(launcherTypeTag, "client");
        AZ::SettingsRegistryMergeUtils::MergeSettingsToRegistry_AddSpecialization(*registry, "client");
        AZ::SettingsRegistryMergeUtils::MergeSettingsToRegistry_AddSpecialization(*registry, "launcher");
        AZ::SettingsRegistryMergeUtils::MergeSettingsToRegistry_AddBuildSystemTargetSpecialization(
            *registry, "IsaacLabO3DEProject_GameLauncher");

        s_app->SetHeadless(false);
        s_app->SetConsoleModeSupported(false);

        AzGameFramework::GameApplication::StartupParameters startupParams;
        s_app->Start({}, startupParams);

        // The command-line --regremove should already have dropped the gem, but refuse to continue
        // if IsaacLabBridge is still listed (that would Activate the TCP listener).
        const bool gemPresent =
            registry->GetType("/O3DE/Gems/IsaacLabBridge") != AZ::SettingsRegistryInterface::Type::NoType ||
            registry->GetType("/O3DE/Gems/IsaacLabBridge/Targets/IsaacLabBridge/Modules") != AZ::SettingsRegistryInterface::Type::NoType;
        if (gemPresent)
        {
            error = "IsaacLabBridge gem remained in the settings registry; refusing to start so SystemComponent::Activate is not invoked.";
            Shutdown();
            return false;
        }

        AZ::TickBus::ExecuteQueuedEvents();

        if (auto nativeUI = AZ::Interface<AZ::NativeUI::NativeUIRequests>::Get(); nativeUI != nullptr)
        {
            nativeUI->SetMode(AZ::NativeUI::Mode::ENABLED);
        }

        const AZStd::string cryPath = Join(m_profileBinPath, "CrySystem.dll");
        s_crySystemLib = AZ::DynamicModuleHandle::Create(cryPath.c_str());
        if (!s_crySystemLib || !s_crySystemLib->Load(AZ::DynamicModuleHandle::LoadFlags::InitFuncRequired))
        {
            error = "Failed to load CrySystem.dll from " + cryPath;
            Shutdown();
            return false;
        }
        auto createSystem = s_crySystemLib->GetFunction<PFNCREATESYSTEMINTERFACE>("CreateSystemInterface");
        if (!createSystem)
        {
            error = "CrySystem.dll is missing CreateSystemInterface.";
            Shutdown();
            return false;
        }

        SSystemInitParams systemInitParams;
        memset(&systemInitParams, 0, sizeof(systemInitParams));
        systemInitParams.sLogFileName = "@log@/NativeHost.log";
        systemInitParams.hInstance = GetModuleHandleW(nullptr);
        s_system = createSystem(systemInitParams);
        if (!s_system)
        {
            error = "CreateSystemInterface returned null.";
            Shutdown();
            return false;
        }

#if !defined(SYS_ENV_AS_STRUCT)
        gEnv = s_system->GetGlobalEnvironment();
#endif
        AZ::ComponentApplicationLifecycle::SignalEvent(*registry, "LegacySystemInterfaceCreated", R"({})");
        AZ::TickBus::ExecuteQueuedEvents();

        AZ::SettingsRegistryInterface::FixedValueString cacheRoot;
        if (registry->Get(cacheRoot, AZ::SettingsRegistryMergeUtils::FilePathKey_CacheRootFolder))
        {
            m_cacheRoot = cacheRoot.c_str();
        }

        m_open = true;
        if (!LoadMinScene(error))
        {
            Shutdown();
            return false;
        }
        return true;
    }

    bool NativeHost::LoadMinScene(AZStd::string& error)
    {
        if (!m_open || !s_system)
        {
            error = "NativeHost is not open.";
            return false;
        }
        auto* console = AZ::Interface<AZ::IConsole>::Get();
        if (!console)
        {
            error = "IConsole is not available; cannot load IsaacLabEmpty.";
            return false;
        }

        if (!m_cacheRoot.empty())
        {
            AZ::IO::FixedMaxPath autoExec{ m_cacheRoot.c_str() };
            autoExec /= "autoexec.cfg";
            console->ExecuteConfigFile(autoExec.Native());
        }
        // Idempotent explicit load so a missing autoexec still uses the existing level product.
        console->PerformCommand("LoadLevel isaaclabempty");
        if (s_system)
        {
            s_system->ExecuteCommandLine(false);
        }
        m_levelRequested = true;
        return true;
    }

    bool NativeHost::Tick(AZStd::string& error)
    {
        if (!m_open || !s_app)
        {
            error = "NativeHost is not open.";
            return false;
        }
        if (s_app->WasExitMainLoopRequested())
        {
            error = "GameApplication requested main-loop exit (for example the window was closed).";
            return false;
        }

        s_app->PumpSystemEventLoopUntilEmpty();
        if (s_app->WasExitMainLoopRequested())
        {
            error = "GameApplication requested main-loop exit while pumping messages.";
            return false;
        }
        s_app->TickSystem();
        if (s_system)
        {
            s_system->UpdatePreTickBus();
        }
        s_app->Tick();
        if (s_system)
        {
            s_system->UpdatePostTickBus();
        }
        ++m_tickCount;
        return true;
    }

    void NativeHost::Close()
    {
        Shutdown();
    }

    void NativeHost::Shutdown()
    {
        // Match Launcher.cpp: Release ISystem, Stop the application, then unload CrySystem.
        if (s_system)
        {
            s_system->Release();
            s_system = nullptr;
        }
#if !defined(SYS_ENV_AS_STRUCT)
        gEnv = nullptr;
#endif
        if (s_app)
        {
            s_app->Stop();
            s_app.reset();
        }
        s_crySystemLib.reset();
        m_open = false;
        m_levelRequested = false;
        m_tickCount = 0;
        m_cacheRoot.clear();
    }

    bool NativeHost::IsOpen() const
    {
        return m_open && s_app != nullptr;
    }

    unsigned long NativeHost::ProcessId() const
    {
        return GetCurrentProcessId();
    }

    void* NativeHost::WindowHandle() const
    {
        AZStd::shared_ptr<AZ::RPI::WindowContext> windowContext;
        AZ::Render::Bootstrap::DefaultWindowBus::BroadcastResult(
            windowContext, &AZ::Render::Bootstrap::DefaultWindowBus::Events::GetDefaultWindowContext);
        if (windowContext)
        {
            return windowContext->GetWindowHandle();
        }
        void* handle = nullptr;
        AzFramework::NativeWindowHandle nativeHandle = nullptr;
        AzFramework::WindowSystemRequestBus::BroadcastResult(nativeHandle, &AzFramework::WindowSystemRequestBus::Events::GetDefaultWindowHandle);
        handle = nativeHandle;
        return handle;
    }
}