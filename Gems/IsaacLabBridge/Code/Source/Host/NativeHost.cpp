/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <Host/NativeHost.h>
#include <chrono>

#include <Atom/RPI.Public/Model/Model.h>
#include <Atom/RPI.Public/Scene.h>
#include <Atom/Feature/Mesh/MeshFeatureProcessorInterface.h>
#include <Atom/RPI.Reflect/Model/ModelAsset.h>
#include <AtomLyIntegration/CommonFeatures/Mesh/MeshComponentBus.h>
#include <AtomLyIntegration/CommonFeatures/Mesh/MeshComponentConstants.h>
#include <AzCore/Asset/AssetManagerBus.h>
#include <AzCore/Component/ComponentApplicationBus.h>
#include <AzCore/Component/NonUniformScaleBus.h>
#include <AzCore/JSON/document.h>
#include <AzCore/JSON/stringbuffer.h>
#include <AzCore/JSON/writer.h>
#include <AzCore/std/containers/unordered_set.h>
#include <AzFramework/Components/NonUniformScaleComponent.h>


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
#include <Atom/RPI.Public/WindowContext.h>
#include <Atom/RPI.Public/RenderPipeline.h>
#include <Atom/RPI.Public/Pass/ParentPass.h>
#include <Atom/RHI/Factory.h>
#include <Atom/RHI/SwapChain.h>
#include <Atom/RPI.Public/ViewportContextBus.h>
#include <Atom/Bootstrap/DefaultWindowBus.h>

#include <ISystem.h>
#include <IConsole.h>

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
        m_captureDirectory = params.logPath;
        m_captureState = "idle";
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
        // Visuals borrow their owner transforms; release all children before their owners.
        if (s_app)
        {
            for (const auto& object : m_mappedObjects)
            {
                for (const auto& visual : object.visuals)
                {
                    AzFramework::GameEntityContextRequestBus::Broadcast(
                        &AzFramework::GameEntityContextRequestBus::Events::DestroyGameEntity, visual.entityId);
                }
            }
        }
        m_mappedObjects.clear();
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

    bool NativeHost::LoadScene(
        const std::int64_t* ids, size_t count, AZStd::string& error,
        const AZStd::vector<AZStd::string>* names)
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
        if (count == 0 || ids == nullptr || (names && names->size() != count))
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
            const AZStd::string name = names ? (*names)[i] : AZStd::string::format("n02_probe_%lld", static_cast<long long>(ids[i]));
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
            m_entities.emplace(ids[i], entity->GetId());
            // Direct Activate() leaves CreateGameEntity's effective-active bit false.
            // Parenting a visual to that owner would deactivate its mesh controller.
            AzFramework::GameEntityContextRequestBus::Broadcast(
                &AzFramework::GameEntityContextRequestBus::Events::ActivateGameEntity, entity->GetId());
            if (entity->GetState() != AZ::Entity::State::Active || !entity->IsEffectivelyActive())
            {
                error = "Mapped owner did not become effectively active through its game context.";
                DestroyProbeEntities();
                return false;
            }
            AZ::TransformBus::Event(entity->GetId(), &AZ::TransformBus::Events::SetWorldTM, AZ::Transform::CreateIdentity());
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

    namespace
    {
        struct NativeVisualSpec
        {
            AZStd::string product;
            float position[3]{ 0, 0, 0 };
            float quaternion[4]{ 0, 0, 0, 1 };
            float scale[3]{ 1, 1, 1 };
            AZ::Data::AssetId assetId;
        };
        struct NativeObjectSpec
        {
            std::int64_t id;
            AZStd::string path;
            AZStd::vector<NativeVisualSpec> visuals;
        };

        bool OnlyMembers(const rapidjson::Value& value, const AZStd::unordered_set<AZStd::string>& allowed)
        {
            if (!value.IsObject())
            {
                return false;
            }
            AZStd::unordered_set<AZStd::string> seen;
            for (const auto& member : value.GetObject())
            {
                const AZStd::string name(member.name.GetString(), member.name.GetStringLength());
                if (allowed.find(name) == allowed.end() || !seen.insert(name).second)
                {
                    return false;
                }
            }
            return true;
        }

        template<size_t Count>
        bool ReadLocalVector(const rapidjson::Value& object, const char* key, float (&values)[Count])
        {
            if (!object.HasMember(key))
            {
                return true;
            }
            const auto& array = object[key];
            if (!array.IsArray() || array.Size() != Count)
            {
                return false;
            }
            for (size_t i = 0; i < Count; ++i)
            {
                if (!array[static_cast<rapidjson::SizeType>(i)].IsNumber())
                {
                    return false;
                }
                values[i] = array[static_cast<rapidjson::SizeType>(i)].GetFloat();
                if (!std::isfinite(values[i]))
                {
                    return false;
                }
            }
            return true;
        }

        bool SafeProduct(const AZStd::string& path)
        {
            if (path.size() < 8 || path.compare(path.size() - 8, 8, ".azmodel") != 0)
            {
                return false;
            }
            size_t begin = 0;
            for (size_t i = 0; i <= path.size(); ++i)
            {
                if (i < path.size() && (path[i] == '\\' || path[i] == ':' || static_cast<unsigned char>(path[i]) < 32))
                {
                    return false;
                }
                if (i == path.size() || path[i] == '/')
                {
                    const auto part = path.substr(begin, i - begin);
                    if (part.empty() || part == "." || part == "..")
                    {
                        return false;
                    }
                    begin = i + 1;
                }
            }
            return true;
        }

        bool ParseNativeScene(const AZStd::string& descriptor, AZStd::vector<NativeObjectSpec>& objects)
        {
            if (descriptor.size() > 4 * 1024 * 1024)
            {
                return false;
            }
            rapidjson::Document doc;
            doc.Parse(descriptor.c_str(), descriptor.size());
            if (doc.HasParseError() || !OnlyMembers(doc, { "objects" }) || !doc.HasMember("objects") ||
                !doc["objects"].IsArray() || doc["objects"].Empty() || doc["objects"].Size() > 4096)
            {
                return false;
            }
            AZStd::unordered_set<std::int64_t> ids;
            AZStd::unordered_set<AZStd::string> paths;
            for (const auto& value : doc["objects"].GetArray())
            {
                if (!OnlyMembers(value, { "id", "path", "visuals" }) || value.MemberCount() != 3 ||
                    !value.HasMember("id") || !value["id"].IsInt64() || !value.HasMember("path") || !value["path"].IsString() ||
                    !value.HasMember("visuals") || !value["visuals"].IsArray() || value["visuals"].Empty() || value["visuals"].Size() > 32)
                {
                    return false;
                }
                NativeObjectSpec object;
                object.id = value["id"].GetInt64();
                object.path.assign(value["path"].GetString(), value["path"].GetStringLength());
                if (object.path.empty() || object.path[0] != '/' || object.path.size() > 1024 ||
                    !ids.insert(object.id).second || !paths.insert(object.path).second)
                {
                    return false;
                }
                for (const unsigned char c : object.path)
                {
                    if (c < 32)
                    {
                        return false;
                    }
                }
                for (const auto& visualValue : value["visuals"].GetArray())
                {
                    if (!OnlyMembers(visualValue, { "product", "position", "quaternion", "scale" }) ||
                        !visualValue.HasMember("product") || !visualValue["product"].IsString())
                    {
                        return false;
                    }
                    NativeVisualSpec visual;
                    visual.product.assign(visualValue["product"].GetString(), visualValue["product"].GetStringLength());
                    if (!SafeProduct(visual.product) || !ReadLocalVector(visualValue, "position", visual.position) ||
                        !ReadLocalVector(visualValue, "quaternion", visual.quaternion) || !ReadLocalVector(visualValue, "scale", visual.scale))
                    {
                        return false;
                    }
                    const float norm = visual.quaternion[0] * visual.quaternion[0] + visual.quaternion[1] * visual.quaternion[1] +
                        visual.quaternion[2] * visual.quaternion[2] + visual.quaternion[3] * visual.quaternion[3];
                    if (!std::isfinite(norm) || std::fabs(norm - 1.0f) > NativeHost::QuatNormTolerance ||
                        visual.scale[0] <= 0 || visual.scale[1] <= 0 || visual.scale[2] <= 0)
                    {
                        return false;
                    }
                    object.visuals.push_back(AZStd::move(visual));
                }
                objects.push_back(AZStd::move(object));
            }
            return true;
        }
    }

    bool NativeHost::LoadMappedScene(const AZStd::string& descriptor, AZStd::string& error)
    {
        AZStd::vector<NativeObjectSpec> objects;
        if (!ParseNativeScene(descriptor, objects))
        {
            error = "Invalid native scene descriptor: require unique int64 ids/provider paths, safe model products and finite unit transforms; no transport fields.";
            return false;
        }
        if (!m_open || !s_app)
        {
            error = "NativeHost is not open.";
            return false;
        }
        if (m_sceneLoaded)
        {
            error = "A scene is already loaded in this context.";
            return false;
        }
        if (!WaitForFinalGenerationReady(error))
        {
            return false;
        }
        // Resolve the entire batch before creating any owner or visual: missing models are hard errors.
        AZStd::vector<std::int64_t> ids;
        AZStd::vector<AZStd::string> names;
        for (auto& object : objects)
        {
            ids.push_back(object.id);
            names.push_back(object.path);
            for (auto& visual : object.visuals)
            {
                AZ::Data::AssetCatalogRequestBus::BroadcastResult(
                    visual.assetId, &AZ::Data::AssetCatalogRequestBus::Events::GetAssetIdByPath,
                    visual.product.c_str(), AZ::RPI::ModelAsset::RTTI_Type(), false);
                if (!visual.assetId.IsValid())
                {
                    error = "Native scene model product was not found in the catalog: " + visual.product;
                    return false;
                }
            }
        }
        if (!LoadScene(ids.data(), ids.size(), error, &names))
        {
            return false;
        }
        for (const auto& spec : objects)
        {
            m_mappedObjects.push_back(MappedObject{ spec.id, spec.path, {} });
            auto& object = m_mappedObjects.back();
            for (const auto& visual : spec.visuals)
            {
                AZ::Entity* entity = nullptr;
                const auto name = AZStd::string::format("%s/visual_%zu", spec.path.c_str(), object.visuals.size());
                AzFramework::GameEntityContextRequestBus::BroadcastResult(
                    entity, &AzFramework::GameEntityContextRequestBus::Events::CreateGameEntity, name.c_str());
                if (entity == nullptr)
                {
                    error = "CreateGameEntity failed for mapped visual.";
                    DestroyProbeEntities();
                    return false;
                }
                object.visuals.push_back(MappedVisual{ entity->GetId(), visual.product });
                if (entity->CreateComponent<AzFramework::TransformComponent>() == nullptr ||
                    entity->CreateComponent<AzFramework::NonUniformScaleComponent>() == nullptr ||
                    entity->CreateComponent(AZ::Render::MeshComponentTypeId) == nullptr)
                {
                    error = "Could not add native visual transform/scale/mesh components.";
                    DestroyProbeEntities();
                    return false;
                }
                AzFramework::GameEntityContextRequestBus::Broadcast(
                    &AzFramework::GameEntityContextRequestBus::Events::ActivateGameEntity, entity->GetId());
                if (entity->GetState() != AZ::Entity::State::Active)
                {
                    error = "Mapped visual did not activate in the game entity context.";
                    DestroyProbeEntities();
                    return false;
                }
                AZ::TransformBus::Event(entity->GetId(), &AZ::TransformBus::Events::SetParent, m_entities.at(spec.id));
                if (entity->GetState() != AZ::Entity::State::Active || !entity->IsEffectivelyActive() ||
                    AZ::Render::MeshComponentRequestBus::FindFirstHandler(entity->GetId()) == nullptr)
                {
                    error = "Mapped visual lost its effective-active mesh controller after parenting.";
                    DestroyProbeEntities();
                    return false;
                }
                const AZ::Quaternion rotation(visual.quaternion[0], visual.quaternion[1], visual.quaternion[2], visual.quaternion[3]);
                const AZ::Vector3 position(visual.position[0], visual.position[1], visual.position[2]);
                AZ::TransformBus::Event(entity->GetId(), &AZ::TransformBus::Events::SetLocalTM,
                    AZ::Transform::CreateFromQuaternionAndTranslation(rotation, position));
                AZ::NonUniformScaleRequestBus::Event(entity->GetId(), &AZ::NonUniformScaleRequests::SetScale,
                    AZ::Vector3(visual.scale[0], visual.scale[1], visual.scale[2]));
                AZ::Render::MeshComponentRequestBus::Event(
                    entity->GetId(), &AZ::Render::MeshComponentRequestBus::Events::SetModelAssetId, visual.assetId);
            }
        }
        if (!EnsureBoundGenerationReady(error))
        {
            DestroyProbeEntities();
            return false;
        }
        return true;
    }

    bool NativeHost::GetMappedScene(AZStd::string& result, AZStd::string& error) const
    {
        if (!m_open || !s_app)
        {
            error = "NativeHost is not open.";
            return false;
        }
        if (!m_sceneLoaded || m_mappedObjects.empty() || !EnsureBoundGenerationReady(error))
        {
            if (error.empty())
            {
                error = "No native mapped scene is loaded.";
            }
            return false;
        }
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        writer.StartObject();
        writer.Key("generation"); writer.Uint(m_boundGeneration);
        writer.Key("objects"); writer.StartArray();
        for (const auto& object : m_mappedObjects)
        {
            const auto ownerId = m_entities.at(object.id);
            AZ::Entity* owner = nullptr;
            AZ::ComponentApplicationBus::BroadcastResult(owner, &AZ::ComponentApplicationRequests::FindEntity, ownerId);
            if (owner == nullptr)
            {
                error = "Mapped owner entity no longer exists.";
                return false;
            }
            writer.StartObject();
            writer.Key("id"); writer.Int64(object.id);
            writer.Key("path"); writer.String(object.path.c_str());
            writer.Key("entity_id"); writer.Uint64(static_cast<AZ::u64>(ownerId));
            writer.Key("name"); writer.String(owner->GetName().c_str());
            writer.Key("effective_active"); writer.Bool(owner->IsEffectivelyActive());
            writer.Key("visuals"); writer.StartArray();
            for (const auto& visual : object.visuals)
            {
                AZ::Data::Asset<const AZ::RPI::ModelAsset> modelAsset;
                AZ::Data::Instance<AZ::RPI::Model> model;
                AZ::Render::MeshComponentRequestBus::EventResult(
                    modelAsset, visual.entityId, &AZ::Render::MeshComponentRequestBus::Events::GetModelAsset);
                AZ::Render::MeshComponentRequestBus::EventResult(
                    model, visual.entityId, &AZ::Render::MeshComponentRequestBus::Events::GetModel);
                const auto assetId = modelAsset.GetId().ToString<AZStd::string>();
                writer.StartObject();
                writer.Key("entity_id"); writer.Uint64(static_cast<AZ::u64>(visual.entityId));
                writer.Key("product"); writer.String(visual.product.c_str());
                AZ::Entity* visualEntity = nullptr;
                AZ::ComponentApplicationBus::BroadcastResult(
                    visualEntity, &AZ::ComponentApplicationRequests::FindEntity, visual.entityId);
                AZ::EntityId parentId;
                AZ::TransformBus::EventResult(parentId, visual.entityId, &AZ::TransformBus::Events::GetParentId);
                writer.Key("effective_active"); writer.Bool(visualEntity && visualEntity->IsEffectivelyActive());
                writer.Key("parent_id"); writer.Uint64(static_cast<AZ::u64>(parentId));
                writer.Key("asset_id"); writer.String(assetId.c_str());
                writer.Key("model_ready"); writer.Bool(model && modelAsset.IsReady());
                writer.Key("asset_ready"); writer.Bool(modelAsset.IsReady());
                writer.Key("asset_status"); writer.Int(static_cast<int>(modelAsset.GetStatus()));
                writer.Key("model_instance"); writer.Bool(static_cast<bool>(model));
                writer.Key("mesh_handler"); writer.Bool(AZ::Render::MeshComponentRequestBus::FindFirstHandler(visual.entityId) != nullptr);
                writer.Key("render_scene"); writer.Bool(AZ::RPI::Scene::GetSceneForEntityId(visual.entityId) != nullptr);
                writer.Key("mesh_feature_processor"); writer.Bool(
                    AZ::RPI::Scene::GetFeatureProcessorForEntity<AZ::Render::MeshFeatureProcessorInterface>(visual.entityId) != nullptr);
                writer.EndObject();
            }
            writer.EndArray();
            writer.EndObject();
        }
        writer.EndArray();
        writer.EndObject();
        result.assign(buffer.GetString(), buffer.GetSize());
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
        const auto validationStart = std::chrono::steady_clock::now();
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

        const auto copyStart = std::chrono::steady_clock::now();
        receipt.validationNs = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(copyStart - validationStart).count());
        const auto oldIdsCapacity = m_pendingIds.capacity();
        const auto oldPositionsCapacity = m_pendingPositions.capacity();
        const auto oldQuaternionsCapacity = m_pendingQuaternions.capacity();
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
        receipt.copiedBytes = static_cast<unsigned>(
            count * sizeof(*ids) + count * 3 * sizeof(*positions) + count * 4 * sizeof(*quaternions));
        receipt.copyOperations = count == 0 ? 0 : 3;
        receipt.capacityGrowths = static_cast<unsigned>(m_pendingIds.capacity() > oldIdsCapacity)
            + static_cast<unsigned>(m_pendingPositions.capacity() > oldPositionsCapacity)
            + static_cast<unsigned>(m_pendingQuaternions.capacity() > oldQuaternionsCapacity);
        receipt.copyNormalizeNs = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - copyStart).count());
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

        const auto pumpStart = std::chrono::steady_clock::now();
        s_app->PumpSystemEventLoopUntilEmpty();
        m_lastTickReceipt.messagePumpNs = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - pumpStart).count());
        if (s_app->WasExitMainLoopRequested())
        {
            error = "GameApplication requested main-loop exit while pumping messages.";
            m_lastTickReceipt.closeRequested = true;
            return false;
        }

        const bool hadPending = m_pendingOccupied;
        const std::int64_t pendingFrame = m_pendingFrameId;
        const unsigned pendingCount = static_cast<unsigned>(m_pendingIds.size());
        const auto entityStart = std::chrono::steady_clock::now();
        if (hadPending)
        {
            if (!ApplyPendingTransforms(error))
            {
                return false;
            }
        }

        const auto engineStart = std::chrono::steady_clock::now();
        m_lastTickReceipt.entityUpdateNs = hadPending ? static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(engineStart - entityStart).count()) : 0;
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
        m_lastTickReceipt.engineTickNs = static_cast<std::uint64_t>(
            std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now() - engineStart).count());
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


    bool NativeHost::RequestFrameCapture(const AZStd::string& fileName, AZStd::string& result, AZStd::string& error)
    {
        if (!m_open || !EnsureBoundGenerationReady(error))
        {
            if (error.empty()) { error = "host is not open"; }
            return false;
        }
        if (m_captureState == "pending")
        {
            error = "one capture is already pending";
            return false;
        }
        if (m_captureDirectory.empty() || fileName.size() < 5 || fileName.size() > 80 ||
            (fileName.substr(fileName.size() - 4) != ".ppm" && fileName.substr(fileName.size() - 4) != ".dds") ||
            fileName.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-.") != AZStd::string::npos)
        {
            error = "capture requires a .ppm/.dds basename and explicit host log_path";
            return false;
        }
        const HWND window = static_cast<HWND>(WindowHandle());
        DWORD owner = 0;
        if (!window || !IsWindow(window) || !GetWindowThreadProcessId(window, &owner) || owner != GetCurrentProcessId())
        {
            error = "native capture window is not owned by this process";
            return false;
        }
        bool canCapture = false;
        AZ::Render::FrameCaptureRequestBus::BroadcastResult(canCapture, &AZ::Render::FrameCaptureRequests::CanCapture);
        if (!canCapture)
        {
            error = "capture unavailable: Atom readback handler or RHI is not ready";
            return false;
        }
        m_capturePath = (AZ::IO::Path(m_captureDirectory) / fileName).LexicallyNormal().String();
        if (GetFileAttributesA(m_capturePath.c_str()) != INVALID_FILE_ATTRIBUTES || GetLastError() != ERROR_FILE_NOT_FOUND)
        {
            error = "capture requires a new file in an existing log directory";
            return false;
        }
        LARGE_INTEGER qpc{};
        QueryPerformanceCounter(&qpc);
        m_captureRequestQpc = qpc.QuadPart;
        m_captureCompletionQpc = 0;
        m_captureRequestTick = m_tickCount;
        m_captureCompletionTick = 0;
        m_captureSourceFrame = m_lastTickReceipt.lastAppliedFrameId;
        m_captureGeneration = m_boundGeneration;
        m_captureInfo.clear();
        AZ::Render::FrameCaptureOutcome outcome = AZ::Failure(AZ::Render::FrameCaptureError{});
        AZ::Render::FrameCaptureRequestBus::BroadcastResult(outcome,
            &AZ::Render::FrameCaptureRequests::CaptureScreenshotForWindow, m_capturePath, WindowHandle());
        if (!outcome.IsSuccess())
        {
            error = "capture unavailable: " + outcome.GetError().m_errorMessage;
            return false;
        }
        m_captureId = outcome.GetValue();
        ++m_captureSerial;
        m_captureState = "pending";
        AZ::Render::FrameCaptureNotificationBus::Handler::BusConnect(m_captureId);
        return GetFrameCaptureStatus(result, error);
    }

    void NativeHost::OnFrameCaptureFinished(AZ::Render::FrameCaptureResult result, const AZStd::string& info)
    {
        LARGE_INTEGER qpc{};
        QueryPerformanceCounter(&qpc);
        m_captureCompletionQpc = qpc.QuadPart;
        m_captureCompletionTick = m_tickCount;
        m_captureState = result == AZ::Render::FrameCaptureResult::Success ? "success" : "failed";
        m_captureInfo = info;
        AZ::Render::FrameCaptureNotificationBus::Handler::BusDisconnect();
    }

    bool NativeHost::GetFrameCaptureStatus(AZStd::string& result, AZStd::string& error) const
    {
        if (!m_open)
        {
            error = "host is not open";
            return false;
        }
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
        w.StartObject();
        w.Key("state"); w.String(m_captureState.c_str());
        w.Key("path"); w.String(m_capturePath.c_str());
        w.Key("info"); w.String(m_captureInfo.c_str());
        w.Key("serial"); w.Uint64(m_captureSerial);
        w.Key("capture_id"); w.Uint(m_captureId);
        w.Key("pid"); w.Uint(GetCurrentProcessId());
        w.Key("hwnd"); w.Uint64(reinterpret_cast<std::uintptr_t>(WindowHandle()));
        w.Key("generation"); w.Uint(m_captureGeneration);
        w.Key("source_frame_id"); w.Int64(m_captureSourceFrame);
        w.Key("request_tick"); w.Uint(m_captureRequestTick);
        w.Key("completion_tick"); w.Uint(m_captureCompletionTick);
        w.Key("request_qpc"); w.Int64(m_captureRequestQpc);
        w.Key("completion_qpc"); w.Int64(m_captureCompletionQpc);
        w.EndObject();
        result.assign(buffer.GetString(), buffer.GetSize());
        return true;
    }

    bool NativeHost::RuntimeMetadata(AZStd::string& result, AZStd::string& error) const
    {
        if (!m_open)
        {
            error = "native host is not open";
            return false;
        }
        auto* contexts = AZ::RPI::ViewportContextRequests::Get();
        auto viewport = contexts ? contexts->GetDefaultViewportContext() : nullptr;
        if (!viewport)
        {
            error = "default native viewport is unavailable";
            return false;
        }
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
        w.StartObject();
        w.Key("pid"); w.Uint(GetCurrentProcessId());
        w.Key("tick"); w.Uint(m_tickCount);
        w.Key("viewport_id"); w.Uint(viewport->GetId());
        const auto size = viewport->GetViewportSize();
        w.Key("width"); w.Uint(size.m_width);
        w.Key("height"); w.Uint(size.m_height);
        w.Key("rhi");
        if (AZ::RHI::Factory::IsReady()) { w.String(AZ::RHI::Factory::Get().GetName().GetCStr()); }
        else { w.Null(); }
        const auto writeMatrix = [&w](const char* key, const AZ::Matrix4x4& matrix)
        {
            w.Key(key); w.StartArray();
            for (int row = 0; row < 4; ++row)
            {
                for (int column = 0; column < 4; ++column) { w.Double(matrix.GetElement(row, column)); }
            }
            w.EndArray();
        };
        writeMatrix("view_row_major", viewport->GetCameraViewMatrix());
        writeMatrix("projection_row_major", viewport->GetCameraProjectionMatrix());
        auto window = viewport->GetWindowContext();
        auto swapchain = window ? window->GetSwapChain() : nullptr;
        w.Key("vsync_interval");
        if (swapchain) { w.Uint(swapchain->GetDescriptor().m_verticalSyncInterval); }
        else { w.Null(); }
        auto pipeline = viewport->GetCurrentPipeline();
        w.Key("root_pass_timestamp_query_enabled");
        if (pipeline && pipeline->GetRootPass()) { w.Bool(pipeline->GetRootPass()->IsTimestampQueryEnabled()); }
        else { w.Null(); }
        w.EndObject();
        result.assign(buffer.GetString(), buffer.GetSize());
        return true;
    }

    bool NativeHost::RemoteConsole(bool disable, AZStd::string& result, AZStd::string& error)
    {
        auto* console = AZ::Interface<AZ::IConsole>::Get();
        auto* remote = s_system ? s_system->GetIRemoteConsole() : nullptr;
        if (!m_open || !console || !remote)
        {
            error = "native RemoteConsole interface is unavailable";
            return false;
        }
        bool beforeEnabled = false;
        int port = 0;
        if (console->GetCvarValue("log_EnableRemoteConsole", beforeEnabled) != AZ::GetValueResult::Success ||
            console->GetCvarValue("log_RemoteConsolePort", port) != AZ::GetValueResult::Success)
        {
            error = "native RemoteConsole CVars are unavailable";
            return false;
        }
        const bool beforeStarted = remote->IsStarted();
        if (disable)
        {
            auto command = console->PerformCommand("log_EnableRemoteConsole false");
            if (!command.IsSuccess())
            {
                error = "host RemoteConsole disable command failed";
                return false;
            }
            remote->Update();
        }
        bool afterEnabled = true;
        if (console->GetCvarValue("log_EnableRemoteConsole", afterEnabled) != AZ::GetValueResult::Success)
        {
            error = "cannot verify host RemoteConsole CVar";
            return false;
        }
        const bool afterStarted = remote->IsStarted();
        if (disable && (afterEnabled || afterStarted))
        {
            error = "host RemoteConsole disable did not take effect";
            return false;
        }
        LARGE_INTEGER qpc{};
        QueryPerformanceCounter(&qpc);
        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
        w.StartObject();
        w.Key("pid"); w.Uint(GetCurrentProcessId());
        w.Key("tick"); w.Uint(m_tickCount);
        w.Key("qpc"); w.Int64(qpc.QuadPart);
        w.Key("system"); w.Uint64(reinterpret_cast<std::uintptr_t>(s_system));
        w.Key("remote_console"); w.Uint64(reinterpret_cast<std::uintptr_t>(remote));
        w.Key("port"); w.Int(port);
        w.Key("disable_requested"); w.Bool(disable);
        w.Key("before_enabled"); w.Bool(beforeEnabled);
        w.Key("before_started"); w.Bool(beforeStarted);
        w.Key("after_enabled"); w.Bool(afterEnabled);
        w.Key("after_started"); w.Bool(afterStarted);
        w.EndObject();
        result.assign(buffer.GetString(), buffer.GetSize());
        return true;
    }

    void NativeHost::Close()
    {
        Shutdown();
    }

    void NativeHost::Shutdown()
    {
        AZ::Render::FrameCaptureNotificationBus::Handler::BusDisconnect();
        if (m_captureState == "pending")
        {
            m_captureState = "cancelled";
        }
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