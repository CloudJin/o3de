/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <Host/NativeHost.h>

#include <AzCore/Component/TickBus.h>
#include <AzCore/Component/Entity.h>
#include <AzCore/Component/TransformBus.h>
#include <AzCore/Console/IConsole.h>
#include <AzCore/Debug/Trace.h>
#include <AzCore/Interface/Interface.h>
#include <AzCore/IO/Path/Path.h>
#include <AzCore/IO/SystemFile.h>
#include <AzCore/Math/Matrix4x4.h>
#include <AzCore/Math/Quaternion.h>
#include <AzCore/Math/Transform.h>
#include <AzCore/Math/Vector3.h>
#include <AzCore/Module/DynamicModuleHandle.h>
#include <AzCore/Settings/SettingsRegistry.h>
#include <AzCore/Settings/SettingsRegistryMergeUtils.h>
#include <AzCore/Component/ComponentApplicationLifecycle.h>
#include <AzCore/std/smart_ptr/unique_ptr.h>
#include <AzFramework/API/ApplicationAPI.h>
#include <AzFramework/Components/NativeUISystemComponent.h>
#include <AzFramework/Components/TransformComponent.h>
#include <AzFramework/Entity/GameEntityContextBus.h>
#include <AzGameFramework/Application/GameApplication.h>
#include <Atom/RPI.Public/ViewportContext.h>
#include <Atom/RPI.Public/ViewportContextBus.h>
#include <Atom/Bootstrap/DefaultWindowBus.h>

#include <ISystem.h>

#include <cmath>
#include <limits>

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
        class HostGameApplication final : public AzGameFramework::GameApplication
        {
        public:
            using AzGameFramework::GameApplication::GameApplication;

        protected:
            void MergeSettingsToRegistry(AZ::SettingsRegistryInterface& registry) override
            {
                AzGameFramework::GameApplication::MergeSettingsToRegistry(registry);
                // Release does not replay CLI overrides after target registries merge.
                // Filter the provider before CreateCommon can load/activate its module.
                registry.Remove("/O3DE/Gems/IsaacLabBridge");
                if (registry.GetType("/O3DE/Gems/IsaacLabBridge") != AZ::SettingsRegistryInterface::Type::NoType)
                {
                    m_startupParameters.m_loadDynamicModules = false;
                }
                registry.Set("/Amazon/AzCore/Bootstrap/wait_for_connect", AZ::s64{0});
                registry.Set("/Amazon/AzCore/Bootstrap/connect_to_remote", AZ::s64{0});
            }
        };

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

        bool IsFinite3(const float* v)
        {
            return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
        }

        bool IsFinite4(const float* v)
        {
            return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]) && std::isfinite(v[3]);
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
        m_sceneLoaded = false;
        m_boundGeneration = 0;
        m_assignedGeneration.store(0);
        m_hasAssigned.store(false);
        m_sceneReady.store(false);
        ClearPending();
        m_lastAcceptedFrameId = -1;
        m_lastTickReceipt = {};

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

        s_app = AZStd::make_unique<HostGameApplication>(argc, argv, AZStd::move(componentAppSettings));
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

        if (!m_busConnected)
        {
            AzFramework::RootSpawnableNotificationBus::Handler::BusConnect();
            m_busConnected = true;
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
        if (m_levelRequested)
        {
            error = "LoadLevel was already requested in this context; load_min_scene may be called only once.";
            return false;
        }
        auto* console = AZ::Interface<AZ::IConsole>::Get();
        if (!console)
        {
            error = "IConsole is not available; cannot load IsaacLabEmpty.";
            return false;
        }

        // autoexec.cfg already contains "LoadLevel isaaclabempty". Issuing that command
        // again is not idempotent: SpawnableLevelSystem unloads the first generation
        // and AssignRootSpawnable starts a new one. Request the level once.
        bool requested = false;
        if (!m_cacheRoot.empty())
        {
            AZ::IO::FixedMaxPath autoExec{ m_cacheRoot.c_str() };
            autoExec /= "autoexec.cfg";
            if (AZ::IO::SystemFile::Exists(autoExec.c_str()))
            {
                console->ExecuteConfigFile(autoExec.Native());
                requested = true;
            }
        }
        if (!requested)
        {
            console->PerformCommand("LoadLevel isaaclabempty");
        }
        if (s_system)
        {
            s_system->ExecuteCommandLine(false);
        }
        m_levelRequested = true;
        return true;
    }

    void NativeHost::OnRootSpawnableAssigned(AZ::Data::Asset<AzFramework::Spawnable>, std::uint32_t generation)
    {
        // May be invoked from a non-main thread. Only atomics are touched here.
        m_assignedGeneration.store(generation);
        m_hasAssigned.store(true);
        m_sceneReady.store(false);
    }

    void NativeHost::OnRootSpawnableReady(AZ::Data::Asset<AzFramework::Spawnable>, std::uint32_t generation)
    {
        if (m_hasAssigned.load() && generation == m_assignedGeneration.load())
        {
            m_sceneReady.store(true);
        }
    }

    void NativeHost::OnRootSpawnableReleased(std::uint32_t generation)
    {
        if (m_hasAssigned.load() && generation == m_assignedGeneration.load())
        {
            m_sceneReady.store(false);
        }
    }

    void NativeHost::ClearPending()
    {
        m_pendingOccupied = false;
        m_pendingFrameId = -1;
        m_pendingIds.clear();
        m_pendingPositions.clear();
        m_pendingQuaternions.clear();
    }

    void NativeHost::DestroyProbeEntities()
    {
        if (s_app && !m_entities.empty())
        {
            for (const auto& entry : m_entities)
            {
                AzFramework::GameEntityContextRequestBus::Broadcast(
                    &AzFramework::GameEntityContextRequestBus::Events::DestroyGameEntity, entry.second);
            }
        }
        m_entities.clear();
        m_sceneLoaded = false;
        m_boundGeneration = 0;
    }

    bool NativeHost::WaitForFinalGenerationReady(AZStd::string& error)
    {
        for (unsigned i = 0; i < ReadyTickLimit; ++i)
        {
            if (m_sceneReady.load() && m_hasAssigned.load())
            {
                return true;
            }
            if (!Tick(error))
            {
                return false;
            }
        }
        error = "Timed out waiting for OnRootSpawnableReady of the final level generation; level_requested is not a ready barrier.";
        return false;
    }

    bool NativeHost::LoadScene(const std::int64_t* ids, size_t count, AZStd::string& error)
    {
        if (!m_open || !s_app)
        {
            error = "NativeHost is not open.";
            return false;
        }
        if (m_sceneLoaded)
        {
            error = "A scene is already loaded in this context; load_scene may be called only once.";
            return false;
        }
        if (count == 0 || ids == nullptr)
        {
            error = "load_scene requires a non-empty ids array.";
            return false;
        }
        for (size_t i = 0; i < count; ++i)
        {
            for (size_t j = i + 1; j < count; ++j)
            {
                if (ids[i] == ids[j])
                {
                    error = "load_scene ids must be unique.";
                    return false;
                }
            }
        }
        if (!WaitForFinalGenerationReady(error))
        {
            return false;
        }
        const std::uint32_t generation = m_assignedGeneration.load();
        if (!m_sceneReady.load() || !m_hasAssigned.load())
        {
            error = "Final root spawnable generation is not ready.";
            return false;
        }

        for (size_t i = 0; i < count; ++i)
        {
            const AZStd::string name = AZStd::string::format("n02_probe_%lld", static_cast<long long>(ids[i]));
            AZ::Entity* entity = nullptr;
            AzFramework::GameEntityContextRequestBus::BroadcastResult(
                entity, &AzFramework::GameEntityContextRequestBus::Events::CreateGameEntity, name.c_str());
            if (entity == nullptr)
            {
                error = "CreateGameEntity failed for probe id " + AZStd::string::format("%lld", static_cast<long long>(ids[i]));
                DestroyProbeEntities();
                return false;
            }
            if (entity->CreateComponent<AzFramework::TransformComponent>() == nullptr)
            {
                error = "Failed to add TransformComponent to probe entity.";
                DestroyProbeEntities();
                AzFramework::GameEntityContextRequestBus::Broadcast(
                    &AzFramework::GameEntityContextRequestBus::Events::DestroyGameEntity, entity->GetId());
                return false;
            }
            // CreateGameEntity already adds the entity to the game context. Init/Activate
            // only if the context has not already taken the entity past those states.
            if (entity->GetState() == AZ::Entity::State::Constructed)
            {
                entity->Init();
            }
            if (entity->GetState() == AZ::Entity::State::Init)
            {
                entity->Activate();
            }
            AZ::TransformBus::Event(entity->GetId(), &AZ::TransformBus::Events::SetWorldTM, AZ::Transform::CreateIdentity());
            m_entities.emplace(ids[i], entity->GetId());
        }
        if (!m_sceneReady.load() || !m_hasAssigned.load() || m_assignedGeneration.load() != generation)
        {
            error = "Root spawnable generation changed during probe entity creation; refusing stale handles.";
            DestroyProbeEntities();
            return false;
        }
        m_sceneLoaded = true;
        m_boundGeneration = m_assignedGeneration.load();
        return true;
    }

    bool NativeHost::UpdateTransforms(
        std::int64_t frameId,
        const std::int64_t* ids,
        const float* positions,
        const float* quaternions,
        size_t count,
        SubmitReceipt& receipt,
        AZStd::string& error)
    {
        receipt = {};
        if (!m_open || !s_app)
        {
            error = "NativeHost is not open.";
            return false;
        }
        if (!m_sceneLoaded)
        {
            error = "load_scene has not completed; refusing update_transforms.";
            return false;
        }
        if (!EnsureBoundGenerationReady(error))
        {
            return false;
        }
        if (frameId < 0)
        {
            error = "frame_id must be a non-negative strictly increasing integer.";
            return false;
        }
        if (m_lastAcceptedFrameId >= 0 && frameId <= m_lastAcceptedFrameId)
        {
            error = "frame_id must strictly increase for this context.";
            return false;
        }
        if (m_pendingOccupied)
        {
            error = "A pending transform batch has not been ticked; refusing to overwrite it.";
            return false;
        }
        if (count > 0 && (ids == nullptr || positions == nullptr || quaternions == nullptr))
        {
            error = "ids, positions and quaternions are required unless the batch is empty.";
            return false;
        }

        AZStd::unordered_map<std::int64_t, size_t> seen;
        seen.reserve(count);
        for (size_t i = 0; i < count; ++i)
        {
            const std::int64_t id = ids[i];
            if (m_entities.find(id) == m_entities.end())
            {
                error = AZStd::string::format("Unknown entity id %lld in update_transforms.", static_cast<long long>(id));
                return false;
            }
            if (seen.find(id) != seen.end())
            {
                error = AZStd::string::format("Duplicate entity id %lld in update_transforms.", static_cast<long long>(id));
                return false;
            }
            seen.emplace(id, i);
            if (!IsFinite3(positions + i * 3))
            {
                error = "positions must be finite float32 values.";
                return false;
            }
            const float* q = quaternions + i * 4;
            if (!IsFinite4(q))
            {
                error = "quaternions must be finite float32 values.";
                return false;
            }
            const float norm = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
            if (norm == 0.0f || std::abs(norm - 1.0f) > QuatNormTolerance)
            {
                error = "quaternion must have unit length within the frozen 1e-4 tolerance.";
                return false;
            }
        }

        // Full validation passed; copy into native-owned pending storage before return.
        m_pendingIds.assign(ids, ids + count);
        m_pendingPositions.assign(positions, positions + count * 3);
        m_pendingQuaternions.assign(quaternions, quaternions + count * 4);
        // Normalize accepted quaternions in the native copy.
        for (size_t i = 0; i < count; ++i)
        {
            float* q = m_pendingQuaternions.data() + i * 4;
            const float norm = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
            q[0] /= norm;
            q[1] /= norm;
            q[2] /= norm;
            q[3] /= norm;
        }
        m_pendingFrameId = frameId;
        m_pendingOccupied = true;
        m_lastAcceptedFrameId = frameId;
        receipt.frameId = frameId;
        receipt.acceptedCount = static_cast<unsigned>(count);
        receipt.copiedBytes = static_cast<unsigned>(count * 36u);
        return true;
    }

    bool NativeHost::EnsureBoundGenerationReady(AZStd::string& error) const
    {
        if (!m_sceneReady.load() || !m_hasAssigned.load())
        {
            error = "Final root spawnable generation is not ready.";
            return false;
        }
        if (m_boundGeneration != m_assignedGeneration.load())
        {
            error = "Root spawnable generation changed after load_scene; probe handles are invalid.";
            return false;
        }
        return true;
    }

    bool NativeHost::ApplyPendingTransforms(AZStd::string& error)
    {
        if (!m_pendingOccupied)
        {
            return true;
        }
        if (!EnsureBoundGenerationReady(error))
        {
            return false;
        }
        for (size_t i = 0; i < m_pendingIds.size(); ++i)
        {
            auto found = m_entities.find(m_pendingIds[i]);
            if (found == m_entities.end())
            {
                error = "Pending entity id is no longer registered.";
                return false;
            }
            const float* p = m_pendingPositions.data() + i * 3;
            const float* q = m_pendingQuaternions.data() + i * 4;
            const AZ::Quaternion rotation(q[0], q[1], q[2], q[3]);
            const AZ::Vector3 translation(p[0], p[1], p[2]);
            const AZ::Transform world = AZ::Transform::CreateFromQuaternionAndTranslation(rotation, translation);
            AZ::TransformBus::Event(found->second, &AZ::TransformBus::Events::SetWorldTM, world);
        }
        return true;
    }

    bool NativeHost::GetWorldTransforms(const std::int64_t* ids, size_t count, float* matrices4x4, AZStd::string& error) const
    {
        if (!m_open || !s_app)
        {
            error = "NativeHost is not open.";
            return false;
        }
        if (!m_sceneLoaded)
        {
            error = "load_scene has not completed; refusing get_world_transforms.";
            return false;
        }
        if (!EnsureBoundGenerationReady(error))
        {
            return false;
        }
        if (count > 0 && (ids == nullptr || matrices4x4 == nullptr))
        {
            error = "ids and an output buffer are required.";
            return false;
        }
        for (size_t i = 0; i < count; ++i)
        {
            auto found = m_entities.find(ids[i]);
            if (found == m_entities.end())
            {
                error = AZStd::string::format("Unknown entity id %lld in get_world_transforms.", static_cast<long long>(ids[i]));
                return false;
            }
            AZ::Transform world = AZ::Transform::CreateIdentity();
            AZ::TransformBus::EventResult(world, found->second, &AZ::TransformBus::Events::GetWorldTM);
            const AZ::Matrix4x4 matrix = AZ::Matrix4x4::CreateFromTransform(world);
            float* out = matrices4x4 + i * 16;
            for (int row = 0; row < 4; ++row)
            {
                for (int col = 0; col < 4; ++col)
                {
                    out[row * 4 + col] = matrix.GetElement(row, col);
                }
            }
        }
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
            m_lastTickReceipt.closeRequested = true;
            return false;
        }

        s_app->PumpSystemEventLoopUntilEmpty();
        if (s_app->WasExitMainLoopRequested())
        {
            error = "GameApplication requested main-loop exit while pumping messages.";
            m_lastTickReceipt.closeRequested = true;
            return false;
        }

        const bool hadPending = m_pendingOccupied;
        const std::int64_t pendingFrame = m_pendingFrameId;
        const unsigned pendingCount = static_cast<unsigned>(m_pendingIds.size());
        if (hadPending)
        {
            if (!ApplyPendingTransforms(error))
            {
                return false;
            }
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

        if (hadPending)
        {
            m_lastTickReceipt.lastAppliedFrameId = pendingFrame;
            m_lastTickReceipt.appliedCount = pendingCount;
            ClearPending();
        }
        else
        {
            m_lastTickReceipt.appliedCount = 0;
        }
        m_lastTickReceipt.closeRequested = s_app->WasExitMainLoopRequested();
        return true;
    }

    void NativeHost::Close()
    {
        Shutdown();
    }

    void NativeHost::Shutdown()
    {
        DestroyProbeEntities();
        ClearPending();
        m_lastAcceptedFrameId = -1;
        m_lastTickReceipt = {};
        if (m_busConnected)
        {
            AzFramework::RootSpawnableNotificationBus::Handler::BusDisconnect();
            m_busConnected = false;
        }
        m_hasAssigned.store(false);
        m_sceneReady.store(false);
        m_assignedGeneration.store(0);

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