/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <Host/NativeHost.h>
#include <Host/NativeHostOffscreenViewState.h>
#include <Host/NativeHostSharedExportState.h>
#include <chrono>
#include <cctype>
#include <cmath>

#include <Atom/RPI.Public/Model/Model.h>
#include <Atom/RPI.Public/Scene.h>
#include <Atom/Feature/Mesh/MeshFeatureProcessorInterface.h>
#include <Atom/RPI.Reflect/Model/ModelAsset.h>
#include <Atom/RPI.Reflect/Image/StreamingImageAsset.h>
#include <Atom/RPI.Public/Image/StreamingImage.h>
#include <Atom/RPI.Public/Image/StreamingImagePool.h>
#include <Atom/RPI.Public/Image/ImageSystemInterface.h>
#include <Atom/RPI.Public/ColorManagement/TransformColor.h>
#include <Atom/RHI.Reflect/ImageDescriptor.h>
#include <AtomLyIntegration/CommonFeatures/Material/MaterialComponentBus.h>
#include <AtomLyIntegration/CommonFeatures/Material/MaterialComponentConstants.h>
#include <AtomLyIntegration/CommonFeatures/Mesh/MeshComponentBus.h>
#include <AtomLyIntegration/CommonFeatures/Mesh/MeshComponentConstants.h>
#include <AtomLyIntegration/CommonFeatures/Mesh/MeshHandleStateBus.h>
#include <IsaacLabBridge/RobotStateMapper.h>
#include <AzCore/Asset/AssetManagerBus.h>
#include <AzCore/Component/ComponentApplicationBus.h>
#include <AzCore/Component/NonUniformScaleBus.h>
#include <AzCore/JSON/document.h>
#include <AzCore/JSON/stringbuffer.h>
#include <AzCore/JSON/writer.h>
#include <AzCore/std/any.h>
#include <AzCore/Name/Name.h>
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
#include <AzCore/Math/Color.h>
#include <AzCore/Math/MathUtils.h>
#include <AzCore/Math/Matrix3x3.h>
#include <AzCore/Math/Matrix3x4.h>
#include <AzCore/Math/MatrixUtils.h>
#include <AzCore/Module/DynamicModuleHandle.h>
#include <AzCore/Settings/SettingsRegistry.h>
#include <AzCore/Settings/SettingsRegistryMergeUtils.h>
#include <AzCore/Component/ComponentApplicationLifecycle.h>
#include <AzCore/std/smart_ptr/shared_ptr.h>
#include <AzCore/std/smart_ptr/unique_ptr.h>
#include <AzCore/StringFunc/StringFunc.h>
#include <AzCore/std/smart_ptr/weak_ptr.h>
#include <AzFramework/API/ApplicationAPI.h>
#include <AzFramework/Scene/Scene.h>
#include <AzFramework/Scene/SceneSystemInterface.h>
#include <AzFramework/Components/NativeUISystemComponent.h>
#include <AzFramework/Components/TransformComponent.h>
#include <AzFramework/Entity/GameEntityContextBus.h>
#include <AzGameFramework/Application/GameApplication.h>
#include <Atom/RPI.Public/ViewportContext.h>
#include <Atom/RPI.Public/WindowContext.h>
#include <Atom/RPI.Public/RenderPipeline.h>
#include <Atom/RPI.Public/Pass/ParentPass.h>
#include <Atom/RPI.Public/Pass/PassAttachment.h>
#include <Atom/RPI.Public/Pass/MSAAResolvePass.h>
#include <Atom/RPI.Public/Pass/Specific/MSAAResolveFullScreenPass.h>
#include <Atom/RPI.Public/Pass/Specific/RenderToTexturePass.h>
#include <Host/IsaacLabOffscreenRTPass.h>
#include <Atom/RPI.Public/Pass/Specific/SwapChainPass.h>
#include <Atom/RHI/Factory.h>
#include <Atom/RHI/ScopeProducerFunction.h>
#include <Atom/RHI/RHIUtils.h>
#include <Atom/RHI/SwapChain.h>
#include <Atom/RHI.Reflect/AttachmentEnums.h>
#include <Atom/RHI.Reflect/Format.h>
#include <Atom/RPI.Public/ViewportContextBus.h>
#include <Atom/Bootstrap/DefaultWindowBus.h>
#include <Atom/RPI.Public/View.h>
#include <Atom/RPI.Public/TiledAtlasRegistry.h>
#include <Atom/RPI.Public/RPISystemInterface.h>
#include <Atom/RPI.Public/Pass/PassSystemInterface.h>
#include <Atom/RHI.Reflect/MultisampleState.h>
#include <Atom/RPI.Reflect/System/RenderPipelineDescriptor.h>
#include <Atom/RPI.Public/Pass/Pass.h>
#include <AzCore/std/parallel/lock.h>

#include <ISystem.h>
#include <IConsole.h>

#include <cmath>
#include <cstdio>
#include <limits>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <atomic>
#include <cstdio>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#if defined(AZ_PLATFORM_WINDOWS)
namespace {
    std::atomic<int> g_isaaclab_nr_close_destroy_all_asyncupload{0};
    void IsaacLabNrCloseEvidenceLine(const char* line)
    {
        FILE* f = nullptr;
        if (fopen_s(&f, R"(C:\Users\cloud.jin\Workspace\tmp\ptc76_nr_close_destroy_all_evidence.txt)", "a") != 0 || !f) { return; }
        SYSTEMTIME st{}; GetLocalTime(&st);
        fprintf(f, "%04u-%02u-%02u %02u:%02u:%02u.%03u +0800 | %s\n",
            (unsigned)st.wYear,(unsigned)st.wMonth,(unsigned)st.wDay,
            (unsigned)st.wHour,(unsigned)st.wMinute,(unsigned)st.wSecond,(unsigned)st.wMilliseconds, line);
        fflush(f); fclose(f);
    }
    bool IsaacLabSha256FileUtf8(const char* utf8Path, char outHex[65])
    {
        outHex[0]=0;
        wchar_t wpath[MAX_PATH*2]={0};
        if (MultiByteToWideChar(CP_UTF8,0,utf8Path,-1,wpath,MAX_PATH*2)<=0) return false;
        HANDLE h=CreateFileW(wpath,GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
        if (h==INVALID_HANDLE_VALUE) return false;
        BCRYPT_ALG_HANDLE alg=nullptr; BCRYPT_HASH_HANDLE hash=nullptr;
        UCHAR digest[32]; DWORD cb=0, objLen=0;
        PUCHAR obj=nullptr; bool ok=false;
        if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0)<0) goto done;
        if (BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&objLen, sizeof(objLen), &cb, 0)<0) goto done;
        obj=(PUCHAR)HeapAlloc(GetProcessHeap(),0,objLen); if(!obj) goto done;
        if (BCryptCreateHash(alg,&hash,obj,objLen,nullptr,0,0)<0) goto done;
        for(;;){
            UCHAR buf[1<<16]; DWORD n=0;
            if(!ReadFile(h,buf,sizeof(buf),&n,nullptr)) goto done;
            if(n==0) break;
            if(BCryptHashData(hash,buf,n,0)<0) goto done;
        }
        if(BCryptFinishHash(hash,digest,32,0)<0) goto done;
        static const char* hexd="0123456789abcdef";
        for(int i=0;i<32;i++){ outHex[i*2]=hexd[digest[i]>>4]; outHex[i*2+1]=hexd[digest[i]&0xf]; }
        outHex[64]=0; ok=true;
    done:
        if(hash) BCryptDestroyHash(hash);
        if(alg) BCryptCloseAlgorithmProvider(alg,0);
        if(obj) HeapFree(GetProcessHeap(),0,obj);
        CloseHandle(h); return ok;
    }
}
extern "C" __declspec(dllexport) int IsaacLab_NonReleaseCloseDestroyAllAsyncUploadGate()
{
    return g_isaaclab_nr_close_destroy_all_asyncupload.load(std::memory_order_acquire);
}
    void IsaacLabNrRootcauseLine(const char* line)
    {
        FILE* f = nullptr;
        if (fopen_s(&f, R"(C:\Users\cloud.jin\Workspace\tmp\ptc76_nr_close_release_rootcause_evidence.txt)", "a") != 0 || !f) { return; }
        SYSTEMTIME st{}; GetLocalTime(&st);
        fprintf(f, "%04u-%02u-%02u %02u:%02u:%02u.%03u +0800 | %s\n",
            (unsigned)st.wYear,(unsigned)st.wMonth,(unsigned)st.wDay,
            (unsigned)st.wHour,(unsigned)st.wMinute,(unsigned)st.wSecond,(unsigned)st.wMilliseconds, line);
        fflush(f); fclose(f);
    }
    void IsaacLabNrStopReleaseGapLine(const char* line)
    {
        FILE* f = nullptr;
        if (fopen_s(&f, R"(C:\Users\cloud.jin\Workspace\tmp\ptc76_nr_close_stop_release_gap_evidence.txt)", "a") != 0 || !f) { return; }
        SYSTEMTIME st{}; GetLocalTime(&st);
        fprintf(f, "%04u-%02u-%02u %02u:%02u:%02u.%03u +0800 | %s\n",
            (unsigned)st.wYear,(unsigned)st.wMonth,(unsigned)st.wDay,
            (unsigned)st.wHour,(unsigned)st.wMinute,(unsigned)st.wSecond,(unsigned)st.wMilliseconds, line);
        fflush(f); fclose(f);
    }
    void IsaacLabNrEnvcloseProgressLine(const char* line)
    {
        FILE* f = nullptr;
        if (fopen_s(&f, R"(C:\Users\cloud.jin\Workspace\tmp\ptc76_nr_close_envclose_progress_evidence.txt)", "a") != 0 || !f) { return; }
        SYSTEMTIME st{}; GetLocalTime(&st);
        fprintf(f, "%04u-%02u-%02u %02u:%02u:%02u.%03u +0800 | %s\n",
            (unsigned)st.wYear,(unsigned)st.wMonth,(unsigned)st.wDay,
            (unsigned)st.wHour,(unsigned)st.wMinute,(unsigned)st.wSecond,(unsigned)st.wMilliseconds, line);
        fflush(f); fclose(f);
    }
    bool IsaacLabNrCloseDestroyAllGateArmed()
    {
        if (g_isaaclab_nr_close_destroy_all_asyncupload.load(std::memory_order_acquire) != 0) return true;
        char* v = nullptr; size_t len = 0;
        if (_dupenv_s(&v, &len, "ISAACLAB_NR_CLOSE_DESTROY_ALL_ASYNCUPLOAD") == 0 && v && v[0] == '1') { free(v); return true; }
        if (v) free(v);
        return false;
    }



static void IsaacLabArmDestroyAllAsyncUploadAndLogModule(const char* site)
{
    // NONRELEASE_CLOSE_DESTROY_ALL_ASYNCUPLOAD_ARM_V1
    g_isaaclab_nr_close_destroy_all_asyncupload.store(1, std::memory_order_release);
    _putenv_s("ISAACLAB_NR_CLOSE_DESTROY_ALL_ASYNCUPLOAD", "1");
    // RELEASE_CLOSE_AV_V1: arm STRING/UF ENVFIX at Destroy/Shutdown gate (not only at ISystem::Release).
    // Profile green HITs need these env vars live during Destroy/Remove; Release AV was earlier.
    _putenv_s("ISAACLAB_NR_AZCORE_STRING_GUARD", "1");
    SetEnvironmentVariableA("ISAACLAB_NR_AZCORE_STRING_GUARD", "1");
    _putenv_s("ISAACLAB_NR_AZCORE_UNREGISTER_FUNCTOR_GUARD", "1");
    SetEnvironmentVariableA("ISAACLAB_NR_AZCORE_UNREGISTER_FUNCTOR_GUARD", "1");
    {
        char* en = nullptr; size_t enLen = 0;
        const bool seen = (_dupenv_s(&en, &enLen, "ISAACLAB_NR_AZCORE_STRING_GUARD") == 0) && en && en[0] == '1';
        if (en) { free(en); }
        char eline[320];
        _snprintf_s(eline, _TRUNCATE,
            "NONRELEASE_CLOSE_AZCORE_STRING_ENVFIX_F955_V1: early arm at %s _dupenv_s STRING_GUARD seen=%d",
            site ? site : "?", seen ? 1 : 0);
        IsaacLabNrCloseEvidenceLine(eline);
        AZ_Printf("IsaacLabBridge", "%s\n", eline);
    }
    char line[1024];
    _snprintf_s(line, _TRUNCATE, "NONRELEASE_CLOSE_DESTROY_ALL_ASYNCUPLOAD_ARM_V1: %s arm AsyncUpload gate COMPLETE", site);
    IsaacLabNrCloseEvidenceLine(line);
    AZ_Printf("IsaacLabBridge", "%s\n", line);
    HMODULE mod = ::GetModuleHandleW(L"Atom_RHI_Vulkan.Private.dll");
    if (!mod) {
        IsaacLabNrCloseEvidenceLine("NONRELEASE_CLOSE_DESTROY_ALL_ASYNCUPLOAD_ARM_V1: module Atom_RHI_Vulkan.Private.dll NOT loaded");
        AZ_Printf("IsaacLabBridge", "NONRELEASE_CLOSE_DESTROY_ALL_ASYNCUPLOAD_ARM_V1: module NOT loaded\n");
        return;
    }
    wchar_t wpath[MAX_PATH]={0};
    DWORD n=::GetModuleFileNameW(mod,wpath,MAX_PATH);
    if(n==0||n>=MAX_PATH){
        IsaacLabNrCloseEvidenceLine("NONRELEASE_CLOSE_DESTROY_ALL_ASYNCUPLOAD_ARM_V1: GetModuleFileNameW failed");
        return;
    }
    char path[MAX_PATH*4]={0};
    WideCharToMultiByte(CP_UTF8,0,wpath,-1,path,(int)sizeof(path),nullptr,nullptr);
    char hex[65]={0};
    bool hashed=IsaacLabSha256FileUtf8(path,hex);
    _snprintf_s(line,_TRUNCATE,
        "NONRELEASE_CLOSE_DESTROY_ALL_ASYNCUPLOAD_ARM_V1: loaded Atom_RHI_Vulkan.Private.dll path=%s sha256=%s handle=%p",
        path, hashed?hex:"HASH_FAIL", (void*)mod);
    IsaacLabNrCloseEvidenceLine(line);
    AZ_Printf("IsaacLabBridge", "%s\n", line);
}
#endif


namespace IsaacLabBridge::Host
{
    void IsaacLabRegisterVulkanExportExtensions();

    namespace
    {
        // Declared before HostGameApplication so MergeSettingsToRegistry can
        // see it. Default remains windowed.
        bool s_createWindowRequested = true;

        class HostGameApplication final : public AzGameFramework::GameApplication
        {
        public:
            using AzGameFramework::GameApplication::GameApplication;

        protected:
            // RELEASE_STOP_AV_ROOTCAUSE_V1: Stop AV rootcause fixed in ComponentApplication::Destroy
            // (skip ExecuteQueuedEvents when DESTROY_ALL gate armed). No phased SEH success path.
            void Stop() override
            {
#if defined(AZ_PLATFORM_WINDOWS)
                IsaacLabNrEnvcloseProgressLine("RELEASE_STOP_AV_ROOTCAUSE_V1: HostGameApplication::Stop -> base (no phase SEH)");
                AZ_Printf("IsaacLabBridge", "RELEASE_STOP_AV_ROOTCAUSE_V1: HostGameApplication::Stop -> base (no phase SEH)\n");
#endif
                AzGameFramework::GameApplication::Stop();
#if defined(AZ_PLATFORM_WINDOWS)
                IsaacLabNrEnvcloseProgressLine("RELEASE_STOP_AV_ROOTCAUSE_V1: HostGameApplication::Stop base returned");
                AZ_Printf("IsaacLabBridge", "RELEASE_STOP_AV_ROOTCAUSE_V1: HostGameApplication::Stop base returned\n");
#endif
            }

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
                // Windowless DX12 probe (R04): official Atom path for "no
                // NativeWindow but still real RHI + RTT" is ConsoleMode, which
                // still runs the BRDF pipeline. Do not set this on the default
                // windowed path.
                if (!s_createWindowRequested)
                {
                    registry.Set("/O3DE/Launcher/Bootstrap/ConsoleMode", true);
                }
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
            s_createWindowRequested = params.createWindow;
            if (!params.createWindow)
            {
                // Explicit real RHI, never NullRHI. --console-mode asks
                // GameApplication to skip NativeWindow creation.
                if (params.rhiName.empty())
                {
                    s_argStorage.push_back("--rhi=dx12");
                }
                s_argStorage.push_back("--console-mode");
                s_argStorage.push_back("--regset=/O3DE/Launcher/Bootstrap/ConsoleMode=true");
            }
            if (!params.rhiName.empty())
            {
                s_argStorage.push_back("--rhi=" + params.rhiName);
            }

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

        AZ::RPI::ViewportContextPtr ResolveDefaultViewport()
        {
            auto* contexts = AZ::RPI::ViewportContextRequests::Get();
            return contexts ? contexts->GetDefaultViewportContext() : nullptr;
        }

        AZ::RPI::ScenePtr ResolveDefaultRenderScene()
        {
            if (auto viewport = ResolveDefaultViewport())
            {
                if (auto scene = viewport->GetRenderScene())
                {
                    return scene;
                }
            }
            // Windowless console-mode has no default ViewportContext. The Atom
            // scene is still registered on the AzFramework Main scene.
            auto* sceneSystem = AzFramework::SceneSystemInterface::Get();
            if (!sceneSystem)
            {
                return {};
            }
            auto frameworkScene = sceneSystem->GetScene(AzFramework::Scene::MainSceneName);
            if (!frameworkScene)
            {
                return {};
            }
            if (AZ::RPI::ScenePtr* atomScene = frameworkScene->FindSubsystem<AZ::RPI::ScenePtr>())
            {
                return *atomScene;
            }
            return {};
        }

        void WriteApplicationType(rapidjson::Writer<rapidjson::StringBuffer>& w)
        {
            AZ::ApplicationTypeQuery appType;
            AZ::ComponentApplicationBus::Broadcast(&AZ::ComponentApplicationBus::Events::QueryApplicationType, appType);
            w.Key("app_is_headless"); w.Bool(appType.IsHeadless());
            w.Key("app_is_console_mode"); w.Bool(appType.IsConsoleMode());
            w.Key("app_is_game"); w.Bool(appType.IsGame());
        }

        void TraceShutdown(const char* msg)
        {
            // R06 / PTC-33: default Close must not append to a hardcoded author
            // evidence path. Only write when ISAACLAB_O3DE_SHUTDOWN_TRACE is set
            // to a writable file path; unset/empty means the diagnostic is off.
            char path[MAX_PATH] = {};
            const DWORD n = ::GetEnvironmentVariableA("ISAACLAB_O3DE_SHUTDOWN_TRACE", path, MAX_PATH);
            if (n == 0 || n >= MAX_PATH)
            {
                return;
            }
            FILE* file = nullptr;
            if (fopen_s(&file, path, "a") == 0 && file)
            {
                SYSTEMTIME st{};
                ::GetLocalTime(&st);
                fprintf(
                    file,
                    "%04d-%02d-%02d %02d:%02d:%02d.%03d %s\n",
                    st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond, st.wMilliseconds,
                    msg);
                fflush(file);
                fclose(file);
            }
        }

        AZStd::string QueryCurrentThreadName()
        {
            PWSTR desc = nullptr;
            AZStd::string name;
            const HRESULT hr = ::GetThreadDescription(::GetCurrentThread(), &desc);
            if (SUCCEEDED(hr) && desc != nullptr && desc[0] != L'\0')
            {
                const int bytes = ::WideCharToMultiByte(CP_UTF8, 0, desc, -1, nullptr, 0, nullptr, nullptr);
                if (bytes > 1)
                {
                    name.resize(static_cast<size_t>(bytes - 1));
                    ::WideCharToMultiByte(CP_UTF8, 0, desc, -1, name.data(), bytes, nullptr, nullptr);
                }
            }
            if (desc)
            {
                ::LocalFree(desc);
            }
            return name;
        }

        void EnsureCurrentThreadName(const wchar_t* fallback)
        {
            if (fallback == nullptr || fallback[0] == L'\0')
            {
                return;
            }
            if (!QueryCurrentThreadName().empty())
            {
                return;
            }
            ::SetThreadDescription(::GetCurrentThread(), fallback);
        }
    }


    // NativeHost::OffscreenLifetime + OffscreenCaptureState defined in NativeHostOffscreenViewState.h


    NativeHost& NativeHost::Instance()
    {
        static NativeHost s_instance;
        return s_instance;
    }


    struct NativeHost::RuntimeUploadedTextureHold
    {
        AZStd::vector<AZ::Data::Instance<AZ::RPI::StreamingImage>> images;
    };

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
        m_createWindowRequested = params.createWindow;
        if (!(params.multisampleSamples == 1u || params.multisampleSamples == 2u ||
              params.multisampleSamples == 4u || params.multisampleSamples == 8u))
        {
            error = AZStd::string::format(
                "CreateParams.multisampleSamples must be 1, 2, 4, or 8; got %u",
                params.multisampleSamples);
            return false;
        }
        m_multisampleSamples = params.multisampleSamples;
        s_createWindowRequested = params.createWindow;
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

        // Default path stays windowed (SetHeadless(false), console-mode off).
        // Windowless DX12 probe uses ConsoleMode, not SetHeadless(true):
        // BootstrapSystemComponent::Activate() takes the IsHeadless() branch
        // first and skips both SetApplicationMultisampleState and the
        // Initialize() BRDF pipeline that comments say is required "to use it
        // in render-to-texture pipelines". ConsoleMode skips NativeWindow and
        // the default swapchain pipeline, but still runs those RTT prerequisites.
        s_app->SetHeadless(false);
        s_app->SetConsoleModeSupported(!params.createWindow);

        // RELEASE_STOP_AV_ROOTCAUSE_V1: DeviceRequirementBus must be connected before RHI
        // Device::Init so VK_KHR_external_memory/semaphore_win32 are enabled; otherwise
        // GetDeviceProcAddr returns null intermittently and measure fails closed.
        IsaacLabRegisterVulkanExportExtensions();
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

        // Apply application-level MSAA before any offscreen view is created so the
        // window pipeline (bootstrap default samples=2 from MainRenderPipeline.azasset)
        // and NoMSAA/MSAA supervariant match CreateParams.multisampleSamples (default 1).
        {
            AZStd::string msaaError;
            if (!SetApplicationMultisampleSamples(m_multisampleSamples, msaaError))
            {
                error = msaaError;
                Shutdown();
                return false;
            }
        }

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

        m_rhiName = params.rhiName;
        m_open = true;
        m_shuttingDown.store(false, AZStd::memory_order_release);
        RecordHostThread();
        {
            AZStd::scoped_lock lock(m_offscreenMutex);
            EnsureOffscreenLifetimeLocked();
        }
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
        if (m_runtimeUploadedTextureHold)
        {
            m_runtimeUploadedTextureHold->images.clear();
        }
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
            AZStd::vector<IsaacLabBridge::MaterialOverrideSpec> materials;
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


        bool ReadUnitScalar(const rapidjson::Value& object, const char* key, bool& has, float& value)
        {
            if (!object.HasMember(key))
            {
                return true;
            }
            const auto& number = object[key];
            if (!number.IsNumber())
            {
                return false;
            }
            const float parsed = number.GetFloat();
            if (!std::isfinite(parsed) || parsed < 0.0f || parsed > 1.0f)
            {
                return false;
            }
            has = true;
            value = parsed;
            return true;
        }

        bool ReadUnitRgb(const rapidjson::Value& object, const char* key, bool& has, float (&rgb)[3])
        {
            if (!object.HasMember(key))
            {
                return true;
            }
            const auto& array = object[key];
            if (!array.IsArray() || array.Size() != 3)
            {
                return false;
            }
            for (size_t i = 0; i < 3; ++i)
            {
                if (!array[static_cast<rapidjson::SizeType>(i)].IsNumber())
                {
                    return false;
                }
                rgb[i] = array[static_cast<rapidjson::SizeType>(i)].GetFloat();
                if (!std::isfinite(rgb[i]) || rgb[i] < 0.0f || rgb[i] > 1.0f)
                {
                    return false;
                }
            }
            has = true;
            return true;
        }

        bool ReadOptionalPathString(const rapidjson::Value& object, const char* key, bool& has, AZStd::string& value)
        {
            if (!object.HasMember(key))
            {
                return true;
            }
            const auto& text = object[key];
            if (!text.IsString())
            {
                return false;
            }
            value.assign(text.GetString(), text.GetStringLength());
            if (value.empty() || value.size() > 2048)
            {
                return false;
            }
            has = true;
            return true;
        }

        bool ReadOptionalFiniteFloat2(const rapidjson::Value& object, const char* key, bool& has, float (&values)[2])
        {
            if (!object.HasMember(key))
            {
                return true;
            }
            const auto& array = object[key];
            if (!array.IsArray() || array.Size() != 2)
            {
                return false;
            }
            for (size_t i = 0; i < 2; ++i)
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
            has = true;
            return true;
        }

        bool ParseMaterialOverrides(const rapidjson::Value& visualValue, AZStd::vector<IsaacLabBridge::MaterialOverrideSpec>& materials)
        {
            if (!visualValue.HasMember("materials"))
            {
                return true;
            }
            const auto& array = visualValue["materials"];
            if (!array.IsArray() || array.Size() > 32)
            {
                return false;
            }
            AZStd::unordered_set<AZStd::string> slots;
            for (const auto& item : array.GetArray())
            {
                if (!OnlyMembers(item, { "slot", "base_color", "roughness", "metallic", "base_color_texture", "roughness_texture", "uv_scale" }) ||
                    !item.HasMember("slot") || !item["slot"].IsString())
                {
                    return false;
                }
                IsaacLabBridge::MaterialOverrideSpec override;
                override.slot.assign(item["slot"].GetString(), item["slot"].GetStringLength());
                if (override.slot.empty() || override.slot.size() > 256 || !slots.insert(override.slot).second)
                {
                    return false;
                }
                if (!ReadUnitRgb(item, "base_color", override.hasBaseColor, override.baseColor) ||
                    !ReadUnitScalar(item, "roughness", override.hasRoughness, override.roughness) ||
                    !ReadUnitScalar(item, "metallic", override.hasMetallic, override.metallic) ||
                    !ReadOptionalPathString(item, "base_color_texture", override.hasBaseColorTexture, override.baseColorTexture) ||
                    !ReadOptionalPathString(item, "roughness_texture", override.hasRoughnessTexture, override.roughnessTexture) ||
                    !ReadOptionalFiniteFloat2(item, "uv_scale", override.hasUvScale, override.uvScale))
                {
                    return false;
                }
                materials.push_back(AZStd::move(override));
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
                    if (!OnlyMembers(visualValue, { "product", "position", "quaternion", "scale", "materials" }) ||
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
                    if (!ParseMaterialOverrides(visualValue, visual.materials))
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
                object.visuals.push_back(MappedVisual{ entity->GetId(), visual.product, visual.materials });
                if (entity->CreateComponent<AzFramework::TransformComponent>() == nullptr ||
                    entity->CreateComponent<AzFramework::NonUniformScaleComponent>() == nullptr ||
                    entity->CreateComponent(AZ::Render::MeshComponentTypeId) == nullptr ||
                    entity->CreateComponent(AZ::Render::MaterialComponentTypeId) == nullptr)
                {
                    error = "Could not add native visual transform/scale/mesh/material components.";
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
        if (!ApplyMappedMaterials(error))
        {
            DestroyProbeEntities();
            return false;
        }
        if (!TagMappedMeshEnvironments(error))
        {
            DestroyProbeEntities();
            return false;
        }
        return true;
    }

    namespace
    {
        bool ParseMappedEnvironmentId(const AZStd::string& path, std::uint32_t& environmentId)
        {
            const AZStd::string token = "/env_";
            const size_t tokenPos = path.find(token);
            if (tokenPos == AZStd::string::npos)
            {
                return false;
            }
            size_t pos = tokenPos + token.size();
            if (pos >= path.size() || path[pos] < '0' || path[pos] > '9')
            {
                return false;
            }
            std::uint32_t value = 0;
            while (pos < path.size() && path[pos] >= '0' && path[pos] <= '9')
            {
                value = value * 10u + static_cast<std::uint32_t>(path[pos] - '0');
                ++pos;
            }
            environmentId = value;
            return true;
        }
    }

    bool NativeHost::TagMappedMeshEnvironments(AZStd::string& error)
    {
        std::uint32_t taggedVisuals = 0;
        std::uint32_t sharedVisuals = 0;
        for (const auto& object : m_mappedObjects)
        {
            std::uint32_t environmentId = 0;
            if (!ParseMappedEnvironmentId(object.path, environmentId))
            {
                sharedVisuals += static_cast<std::uint32_t>(object.visuals.size());
                continue;
            }
            for (const auto& visual : object.visuals)
            {
                const AZ::Render::MeshFeatureProcessorInterface::MeshHandle* meshHandle = nullptr;
                AZ::Render::MeshHandleStateRequestBus::EventResult(
                    meshHandle, visual.entityId, &AZ::Render::MeshHandleStateRequestBus::Events::GetMeshHandle);
                auto* featureProcessor =
                    AZ::RPI::Scene::GetFeatureProcessorForEntity<AZ::Render::MeshFeatureProcessorInterface>(visual.entityId);
                if (meshHandle == nullptr || !meshHandle->IsValid() || featureProcessor == nullptr)
                {
                    error = AZStd::string::format(
                        "Mapped visual '%s' has no mesh handle; cannot assign environment id %u.",
                        object.path.c_str(),
                        environmentId);
                    return false;
                }
                featureProcessor->SetEnvironmentId(*meshHandle, environmentId);
                if (featureProcessor->GetEnvironmentId(*meshHandle) != environmentId)
                {
                    error = AZStd::string::format(
                        "Mapped visual '%s' environment id write failed (wanted %u, got %u).",
                        object.path.c_str(),
                        environmentId,
                        featureProcessor->GetEnvironmentId(*meshHandle));
                    return false;
                }
                ++taggedVisuals;
            }
        }
        AZ_Printf(
            "NativeHost",
            "TagMappedMeshEnvironments tagged=%u shared_uncloned=%u\n",
            taggedVisuals,
            sharedVisuals);
        return true;
    }

    namespace
    {
        // Phase 1 StandardPBR property names, copied byte-for-byte from
        // RobotStateMapper.cpp. Do not call the TCP soft-fail material applier.
        // Values written here are already pre-multiplied and clamped by the
        // Python payload; this path must not invent a second multiply, and must
        // not rewrite a missing roughness/metallic field to 0.5. Cartpole has
        // no roughness/metallic mapping entries, so those properties fall
        // through to StandardPBR type defaults 1.0 / 0.0.
        constexpr const char* BaseColorProperty = "baseColor.color";
        constexpr const char* RoughnessProperty = "roughness.factor";
        constexpr const char* MetallicProperty = "metallic.factor";
        constexpr const char* BaseColorTextureMapProperty = "baseColor.textureMap";
        constexpr const char* BaseColorUseTextureProperty = "baseColor.useTexture";
        constexpr const char* RoughnessTextureMapProperty = "roughness.textureMap";
        constexpr const char* RoughnessUseTextureProperty = "roughness.useTexture";
        constexpr const char* RoughnessLowerBoundProperty = "roughness.lowerBound";
        constexpr const char* RoughnessUpperBoundProperty = "roughness.upperBound";
        constexpr const char* MetallicTextureMapProperty = "metallic.textureMap";
        constexpr const char* MetallicUseTextureProperty = "metallic.useTexture";
        constexpr const char* UvTileUProperty = "uv.tileU";
        constexpr const char* UvTileVProperty = "uv.tileV";
        constexpr const char* StreamingImageProductSuffix = ".streamingimage";

        AZStd::string SanitizedLabel(const AZStd::string& label)
        {
            AZStd::string result;
            result.reserve(label.size());
            for (const char character : label)
            {
                const bool isAlnum = (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') ||
                    (character >= '0' && character <= '9');
                result.push_back(isAlnum ? static_cast<char>(tolower(static_cast<unsigned char>(character))) : '_');
            }
            return result;
        }

        void CollectModelWideSlotLabels(
            const AZ::EntityId& entityId,
            AZStd::vector<AZStd::pair<AZ::Render::MaterialAssignmentId, AZStd::string>>& slotLabels)
        {
            AZ::Render::MaterialAssignmentLabelMap labels;
            AZ::Render::MaterialConsumerRequestBus::EventResult(
                labels, entityId, &AZ::Render::MaterialConsumerRequestBus::Events::GetMaterialLabels);
            for (const auto& label : labels)
            {
                // Model-wide slot ids only: one override covers every LOD of that slot. Same test as
                // MaterialAssignmentId::IsSlotIdOnly, spelled out on the public members because that
                // function lives in the CommonFeatures static library this gem does not link.
                if (label.first.m_lodIndex == AZ::Render::MaterialAssignmentId::NonLodIndex &&
                    label.first.m_materialSlotStableId != AZ::RPI::ModelMaterialSlot::InvalidStableId)
                {
                    slotLabels.emplace_back(label.first, label.second);
                }
            }
        }

        const AZ::Render::MaterialAssignmentId* MatchMaterialSlot(
            const AZStd::vector<AZStd::pair<AZ::Render::MaterialAssignmentId, AZStd::string>>& slotLabels,
            const IsaacLabBridge::MaterialOverrideSpec& material,
            const AZStd::vector<IsaacLabBridge::MaterialOverrideSpec>& overrides)
        {
            // Exact glTF material name first; then the sanitized form; then, for a single-slot
            // model with a single override, the only slot there is.
            const AZ::Render::MaterialAssignmentId* slotId = nullptr;
            for (const auto& slot : slotLabels)
            {
                if (slot.second == material.slot)
                {
                    slotId = &slot.first;
                    break;
                }
            }
            if (slotId == nullptr)
            {
                const AZStd::string wanted = SanitizedLabel(material.slot);
                for (const auto& slot : slotLabels)
                {
                    if (SanitizedLabel(slot.second) == wanted)
                    {
                        slotId = &slot.first;
                        break;
                    }
                }
            }
            if (slotId == nullptr && slotLabels.size() == 1 && overrides.size() == 1)
            {
                slotId = &slotLabels.front().first;
            }
            return slotId;
        }

        bool SetMaterialPropertyValue(
            const AZ::EntityId& entityId,
            const AZ::Render::MaterialAssignmentId& slotId,
            const char* propertyName,
            const AZStd::any& value,
            AZStd::string& error)
        {
            if (AZ::Render::MaterialComponentRequestBus::FindFirstHandler(entityId) == nullptr)
            {
                error = AZStd::string::format(
                    "MaterialComponent is missing on the mapped visual; cannot write %s.", propertyName);
                return false;
            }
            AZ::Render::MaterialComponentRequestBus::Event(
                entityId,
                &AZ::Render::MaterialComponentRequestBus::Events::SetPropertyValue,
                slotId,
                AZStd::string(propertyName),
                value);
            AZStd::any written;
            AZ::Render::MaterialComponentRequestBus::EventResult(
                written,
                entityId,
                &AZ::Render::MaterialComponentRequestBus::Events::GetPropertyValue,
                slotId,
                AZStd::string(propertyName));
            if (written.empty())
            {
                error = AZStd::string::format(
                    "SetPropertyValue failed for %s; the property value is empty after the write.", propertyName);
                return false;
            }
            return true;
        }

        bool SafeRelativeAssetPath(const AZStd::string& path)
        {
            if (path.empty() || path.size() > 2048)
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

        AZStd::string NormalizeAssetPathSlashes(const AZStd::string& path)
        {
            AZStd::string result = path;
            for (char& character : result)
            {
                if (character == '\\')
                {
                    character = '/';
                }
            }
            return result;
        }

        bool EndsWithStreamingImageSuffix(const AZStd::string& path)
        {
            // ".streamingimage" is 16 characters.
            const size_t suffixSize = 16;
            return path.size() >= suffixSize &&
                path.compare(path.size() - suffixSize, suffixSize, StreamingImageProductSuffix) == 0;
        }

        bool ResolveProjectRoot(AZStd::string& projectRoot, AZStd::string& error)
        {
            auto* registry = AZ::SettingsRegistry::Get();
            if (registry == nullptr)
            {
                error = "Settings registry is not available; cannot resolve mapped textures.";
                return false;
            }
            AZ::SettingsRegistryInterface::FixedValueString value;
            if (!registry->Get(value, AZ::SettingsRegistryMergeUtils::FilePathKey_ProjectPath) || value.empty())
            {
                error = "Project path is not available in the settings registry; cannot resolve mapped textures.";
                return false;
            }
            projectRoot.assign(value.c_str());
            return true;
        }

        bool BindMappedTexture(
            const AZ::EntityId& entityId,
            const AZ::Render::MaterialAssignmentId& slotId,
            const char* textureMapProperty,
            const char* useTextureProperty,
            const AZStd::string& authoredPath,
            AZStd::string& error)
        {
            if (!SafeRelativeAssetPath(authoredPath))
            {
                error = AZStd::string::format(
                    "Mapped texture path is not a safe project-relative asset path: %s", authoredPath.c_str());
                return false;
            }
            AZStd::string projectRoot;
            if (!ResolveProjectRoot(projectRoot, error))
            {
                return false;
            }
            AZ::IO::FixedMaxPath absolute(projectRoot.c_str());
            absolute /= authoredPath.c_str();
            const AZStd::string absoluteNative(absolute.LexicallyNormal().Native().c_str());
            if (!AZ::IO::SystemFile::Exists(absoluteNative.c_str()))
            {
                error = AZStd::string::format("Declared mapped texture is not on disk: %s", authoredPath.c_str());
                return false;
            }
            AZStd::string catalogPath = NormalizeAssetPathSlashes(authoredPath);
            if (!EndsWithStreamingImageSuffix(catalogPath))
            {
                catalogPath += StreamingImageProductSuffix;
            }
            AZ::Data::AssetId assetId;
            AZ::Data::AssetCatalogRequestBus::BroadcastResult(
                assetId,
                &AZ::Data::AssetCatalogRequestBus::Events::GetAssetIdByPath,
                catalogPath.c_str(),
                AZ::RPI::StreamingImageAsset::RTTI_Type(),
                false);
            if (!assetId.IsValid())
            {
                error = AZStd::string::format(
                    "Mapped texture product was not found in the catalog: %s", catalogPath.c_str());
                return false;
            }
            if (!SetMaterialPropertyValue(entityId, slotId, textureMapProperty, AZStd::any(assetId), error))
            {
                return false;
            }
            if (!SetMaterialPropertyValue(entityId, slotId, useTextureProperty, AZStd::any(true), error))
            {
                return false;
            }
            return true;
        }

        bool PropertyIsOverridden(const AZ::Render::MaterialPropertyOverrideMap& values, const char* propertyName)
        {
            return values.find(AZ::Name(propertyName)) != values.end();
        }
    }

    bool NativeHost::ApplyMappedMaterials(AZStd::string& error)
    {
        for (const auto& object : m_mappedObjects)
        {
            for (size_t visualIndex = 0; visualIndex < object.visuals.size(); ++visualIndex)
            {
                const MappedVisual& visual = object.visuals[visualIndex];
                if (visual.materials.empty())
                {
                    // No mapping fields were requested. Leave asset defaults in place.
                    // Cartpole has no roughness/metallic mapping entries; those
                    // properties fall through to StandardPBR type defaults 1.0 / 0.0.
                    continue;
                }
                AZStd::vector<AZStd::pair<AZ::Render::MaterialAssignmentId, AZStd::string>> slotLabels;
                bool haveLabels = false;
                for (unsigned tick = 0; tick < ReadyTickLimit; ++tick)
                {
                    slotLabels.clear();
                    CollectModelWideSlotLabels(visual.entityId, slotLabels);
                    if (!slotLabels.empty())
                    {
                        haveLabels = true;
                        break;
                    }
                    if (!Tick(error))
                    {
                        return false;
                    }
                }
                if (!haveLabels)
                {
                    error = AZStd::string::format(
                        "Mapped visual '%s/visual_%zu' still has no material labels after the bounded ReadyTickLimit wait; refusing to skip overrides.",
                        object.path.c_str(), visualIndex);
                    return false;
                }
                for (const IsaacLabBridge::MaterialOverrideSpec& material : visual.materials)
                {
                    const AZ::Render::MaterialAssignmentId* slotId =
                        MatchMaterialSlot(slotLabels, material, visual.materials);
                    if (slotId == nullptr)
                    {
                        error = AZStd::string::format(
                            "Mapped visual '%s/visual_%zu' has no material slot '%s'; refusing to skip the unmatched override.",
                            object.path.c_str(), visualIndex, material.slot.c_str());
                        return false;
                    }
                    if (material.hasBaseColor)
                    {
                        // Python payload is already pre-multiplied and clamped. Do not multiply again.
                        if (!SetMaterialPropertyValue(
                                visual.entityId,
                                *slotId,
                                BaseColorProperty,
                                AZStd::any(AZ::Color(
                                    material.baseColor[0], material.baseColor[1], material.baseColor[2], 1.0f)),
                                error))
                        {
                            return false;
                        }
                    }
                    if (material.hasRoughness)
                    {
                        if (!SetMaterialPropertyValue(
                                visual.entityId, *slotId, RoughnessProperty, AZStd::any(material.roughness), error))
                        {
                            return false;
                        }
                    }
                    if (material.hasMetallic)
                    {
                        if (!SetMaterialPropertyValue(
                                visual.entityId, *slotId, MetallicProperty, AZStd::any(material.metallic), error))
                        {
                            return false;
                        }
                    }
                    // Constant color/factors are written first, including when a
                    // texture is also present. StandardPBR baseColor.textureBlendMode
                    // defaults to Multiply (color x texture); writing baseColor.color
                    // first does not overwrite or prevent the later textureMap bind,
                    // so the constant is not skipped. If that were ever shown to
                    // clobber the bind, stop and report; do not silently drop the
                    // constant write. roughness.factor is still written before a
                    // roughness texture. Only the two payload texture keys are
                    // bound; normal / clearcoat / opacity are not.
                    if (material.hasBaseColorTexture)
                    {
                        if (!BindMappedTexture(
                                visual.entityId,
                                *slotId,
                                BaseColorTextureMapProperty,
                                BaseColorUseTextureProperty,
                                material.baseColorTexture,
                                error))
                        {
                            return false;
                        }
                    }
                    if (material.hasRoughnessTexture)
                    {
                        if (!BindMappedTexture(
                                visual.entityId,
                                *slotId,
                                RoughnessTextureMapProperty,
                                RoughnessUseTextureProperty,
                                material.roughnessTexture,
                                error))
                        {
                            return false;
                        }
                    }
                    // Mapping-authored uv_scale only. Do not invent tiling defaults.
                    if (material.hasUvScale)
                    {
                        if (!SetMaterialPropertyValue(
                                visual.entityId, *slotId, UvTileUProperty, AZStd::any(material.uvScale[0]), error))
                        {
                            return false;
                        }
                        if (!SetMaterialPropertyValue(
                                visual.entityId, *slotId, UvTileVProperty, AZStd::any(material.uvScale[1]), error))
                        {
                            return false;
                        }
                    }
                    // Missing has* fields are not written. Never write a 0.5 stand-in.
                }
            }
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

    bool NativeHost::GetMappedMaterials(AZStd::string& result, AZStd::string& error) const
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

        auto readColor = [](const AZStd::any& value, float out[4], bool* ok) {
            *ok = false;
            if (value.empty())
            {
                return;
            }
            if (value.is<AZ::Color>())
            {
                const auto color = AZStd::any_cast<AZ::Color>(value);
                out[0] = color.GetR();
                out[1] = color.GetG();
                out[2] = color.GetB();
                out[3] = color.GetA();
                *ok = true;
                return;
            }
        };
        auto readScalar = [](const AZStd::any& value, float& out, bool* ok) {
            *ok = false;
            if (value.empty())
            {
                return;
            }
            if (value.is<float>())
            {
                out = AZStd::any_cast<float>(value);
                *ok = true;
                return;
            }
            if (value.is<double>())
            {
                out = static_cast<float>(AZStd::any_cast<double>(value));
                *ok = true;
            }
        };

        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
        writer.StartObject();
        writer.Key("generation"); writer.Uint(m_boundGeneration);
        writer.Key("source"); writer.String("native_mapped_materials");
        writer.Key("visuals"); writer.StartArray();
        bool wroteVisual = false;
        for (const auto& object : m_mappedObjects)
        {
            for (size_t visualIndex = 0; visualIndex < object.visuals.size(); ++visualIndex)
            {
                const MappedVisual& visual = object.visuals[visualIndex];
                AZStd::vector<AZStd::pair<AZ::Render::MaterialAssignmentId, AZStd::string>> slotLabels;
                CollectModelWideSlotLabels(visual.entityId, slotLabels);
                bool requestedAny = false;
                for (const auto& material : visual.materials)
                {
                    if (material.hasBaseColor || material.hasRoughness || material.hasMetallic ||
                        material.hasBaseColorTexture || material.hasRoughnessTexture || material.hasUvScale)
                    {
                        requestedAny = true;
                        break;
                    }
                }
                if (requestedAny && slotLabels.empty())
                {
                    error = AZStd::string::format(
                        "GetMappedMaterials: mapped visual '%s/visual_%zu' has requested overrides but no material labels.",
                        object.path.c_str(), visualIndex);
                    return false;
                }
                writer.StartObject();
                writer.Key("path"); writer.String(object.path.c_str());
                writer.Key("visual_index"); writer.Uint64(static_cast<AZ::u64>(visualIndex));
                writer.Key("entity_id"); writer.Uint64(static_cast<AZ::u64>(visual.entityId));
                writer.Key("product"); writer.String(visual.product.c_str());
                writer.Key("slots"); writer.StartArray();
                for (const auto& slot : slotLabels)
                {
                    bool slotHasOverrides = false;
                    AZ::Render::MaterialComponentRequestBus::EventResult(
                        slotHasOverrides,
                        visual.entityId,
                        &AZ::Render::MaterialComponentRequestBus::Events::HasPropertiesOverridden,
                        slot.first);
                    AZ::Render::MaterialPropertyOverrideMap overrideMap;
                    AZ::Render::MaterialComponentRequestBus::EventResult(
                        overrideMap,
                        visual.entityId,
                        &AZ::Render::MaterialComponentRequestBus::Events::GetPropertyValues,
                        slot.first);
                    (void)slotHasOverrides; // Per-property flags come from the override map, not this slot-wide bit.
                    const IsaacLabBridge::MaterialOverrideSpec* requested = nullptr;
                    for (const auto& material : visual.materials)
                    {
                        const AZ::Render::MaterialAssignmentId* matched =
                            MatchMaterialSlot(slotLabels, material, visual.materials);
                        if (matched != nullptr &&
                            matched->m_lodIndex == slot.first.m_lodIndex &&
                            matched->m_materialSlotStableId == slot.first.m_materialSlotStableId)
                        {
                            requested = &material;
                            break;
                        }
                    }
                    const bool baseRequested = requested && requested->hasBaseColor;
                    const bool roughRequested = requested && requested->hasRoughness;
                    const bool metalRequested = requested && requested->hasMetallic;
                    const bool baseTexRequested = requested && requested->hasBaseColorTexture;
                    const bool roughTexRequested = requested && requested->hasRoughnessTexture;
                    const bool uvScaleRequested = requested && requested->hasUvScale;
                    const bool baseOverridden = PropertyIsOverridden(overrideMap, BaseColorProperty);
                    const bool roughOverridden = PropertyIsOverridden(overrideMap, RoughnessProperty);
                    const bool metalOverridden = PropertyIsOverridden(overrideMap, MetallicProperty);
                    const bool baseTexMapOverridden = PropertyIsOverridden(overrideMap, BaseColorTextureMapProperty);
                    const bool baseUseTexOverridden = PropertyIsOverridden(overrideMap, BaseColorUseTextureProperty);
                    const bool roughTexMapOverridden = PropertyIsOverridden(overrideMap, RoughnessTextureMapProperty);
                    const bool roughUseTexOverridden = PropertyIsOverridden(overrideMap, RoughnessUseTextureProperty);
                    const bool uvTileUOverridden = PropertyIsOverridden(overrideMap, UvTileUProperty);
                    const bool uvTileVOverridden = PropertyIsOverridden(overrideMap, UvTileVProperty);

                    auto getValue = [&](const char* propertyName, AZStd::any& value)
                    {
                        value.clear();
                        AZ::Render::MaterialComponentRequestBus::EventResult(
                            value,
                            visual.entityId,
                            &AZ::Render::MaterialComponentRequestBus::Events::GetPropertyValue,
                            slot.first,
                            AZStd::string(propertyName));
                    };

                    AZStd::any baseValue;
                    getValue(BaseColorProperty, baseValue);
                    if ((baseRequested || baseOverridden) && baseValue.empty())
                    {
                        error = AZStd::string::format(
                            "GetMappedMaterials: requested or overridden baseColor.color on '%s/visual_%zu' slot '%s' could not be read.",
                            object.path.c_str(), visualIndex, slot.second.c_str());
                        return false;
                    }
                    float color[4]{ 0, 0, 0, 1 };
                    bool colorOk = false;
                    readColor(baseValue, color, &colorOk);
                    if ((baseRequested || baseOverridden) && !colorOk)
                    {
                        error = AZStd::string::format(
                            "GetMappedMaterials: requested or overridden baseColor.color on '%s/visual_%zu' slot '%s' is not a Color.",
                            object.path.c_str(), visualIndex, slot.second.c_str());
                        return false;
                    }

                    AZStd::any roughValue;
                    getValue(RoughnessProperty, roughValue);
                    float roughness = 0.0f;
                    bool roughOk = false;
                    readScalar(roughValue, roughness, &roughOk);
                    if (roughRequested && !roughOk)
                    {
                        error = AZStd::string::format(
                            "GetMappedMaterials: requested roughness.factor on '%s/visual_%zu' slot '%s' could not be read.",
                            object.path.c_str(), visualIndex, slot.second.c_str());
                        return false;
                    }

                    AZStd::any metalValue;
                    getValue(MetallicProperty, metalValue);
                    float metallic = 0.0f;
                    bool metalOk = false;
                    readScalar(metalValue, metallic, &metalOk);
                    if (metalRequested && !metalOk)
                    {
                        error = AZStd::string::format(
                            "GetMappedMaterials: requested metallic.factor on '%s/visual_%zu' slot '%s' could not be read.",
                            object.path.c_str(), visualIndex, slot.second.c_str());
                        return false;
                    }

                    auto readBool = [](const AZStd::any& value, bool& out, bool* ok)
                    {
                        *ok = false;
                        if (value.empty() || !value.is<bool>())
                        {
                            return;
                        }
                        out = AZStd::any_cast<bool>(value);
                        *ok = true;
                    };
                    auto readTextureMap = [](const AZStd::any& value, AZStd::string& assetIdText, AZStd::string& catalogPath, bool* ok)
                    {
                        *ok = false;
                        assetIdText.clear();
                        catalogPath.clear();
                        if (value.empty() || !value.is<AZ::Data::AssetId>())
                        {
                            return;
                        }
                        const auto assetId = AZStd::any_cast<AZ::Data::AssetId>(value);
                        if (!assetId.IsValid())
                        {
                            return;
                        }
                        assetIdText = assetId.ToString<AZStd::string>();
                        AZ::Data::AssetCatalogRequestBus::BroadcastResult(
                            catalogPath, &AZ::Data::AssetCatalogRequestBus::Events::GetAssetPathById, assetId);
                        *ok = true;
                    };

                    AZStd::any baseTexMapValue;
                    getValue(BaseColorTextureMapProperty, baseTexMapValue);
                    AZStd::string baseTexAssetId;
                    AZStd::string baseTexPath;
                    bool baseTexMapOk = false;
                    readTextureMap(baseTexMapValue, baseTexAssetId, baseTexPath, &baseTexMapOk);
                    if (baseTexRequested && !baseTexMapOk)
                    {
                        error = AZStd::string::format(
                            "GetMappedMaterials: requested baseColor.textureMap on '%s/visual_%zu' slot '%s' could not be read.",
                            object.path.c_str(), visualIndex, slot.second.c_str());
                        return false;
                    }

                    AZStd::any baseUseTexValue;
                    getValue(BaseColorUseTextureProperty, baseUseTexValue);
                    bool baseUseTexture = false;
                    bool baseUseTexOk = false;
                    readBool(baseUseTexValue, baseUseTexture, &baseUseTexOk);
                    if (baseTexRequested && !baseUseTexOk)
                    {
                        error = AZStd::string::format(
                            "GetMappedMaterials: requested baseColor.useTexture on '%s/visual_%zu' slot '%s' could not be read.",
                            object.path.c_str(), visualIndex, slot.second.c_str());
                        return false;
                    }

                    AZStd::any roughTexMapValue;
                    getValue(RoughnessTextureMapProperty, roughTexMapValue);
                    AZStd::string roughTexAssetId;
                    AZStd::string roughTexPath;
                    bool roughTexMapOk = false;
                    readTextureMap(roughTexMapValue, roughTexAssetId, roughTexPath, &roughTexMapOk);
                    if (roughTexRequested && !roughTexMapOk)
                    {
                        error = AZStd::string::format(
                            "GetMappedMaterials: requested roughness.textureMap on '%s/visual_%zu' slot '%s' could not be read.",
                            object.path.c_str(), visualIndex, slot.second.c_str());
                        return false;
                    }

                    AZStd::any roughUseTexValue;
                    getValue(RoughnessUseTextureProperty, roughUseTexValue);
                    bool roughUseTexture = false;
                    bool roughUseTexOk = false;
                    readBool(roughUseTexValue, roughUseTexture, &roughUseTexOk);
                    if (roughTexRequested && !roughUseTexOk)
                    {
                        error = AZStd::string::format(
                            "GetMappedMaterials: requested roughness.useTexture on '%s/visual_%zu' slot '%s' could not be read.",
                            object.path.c_str(), visualIndex, slot.second.c_str());
                        return false;
                    }

                    AZStd::any roughLowerValue;
                    getValue(RoughnessLowerBoundProperty, roughLowerValue);
                    float roughLower = 0.0f;
                    bool roughLowerOk = false;
                    readScalar(roughLowerValue, roughLower, &roughLowerOk);

                    AZStd::any roughUpperValue;
                    getValue(RoughnessUpperBoundProperty, roughUpperValue);
                    float roughUpper = 0.0f;
                    bool roughUpperOk = false;
                    readScalar(roughUpperValue, roughUpper, &roughUpperOk);

                    AZStd::any metalTexMapValue;
                    getValue(MetallicTextureMapProperty, metalTexMapValue);
                    AZStd::string metalTexAssetId;
                    AZStd::string metalTexPath;
                    bool metalTexMapOk = false;
                    readTextureMap(metalTexMapValue, metalTexAssetId, metalTexPath, &metalTexMapOk);

                    AZStd::any metalUseTexValue;
                    getValue(MetallicUseTextureProperty, metalUseTexValue);
                    bool metalUseTexture = false;
                    bool metalUseTexOk = false;
                    readBool(metalUseTexValue, metalUseTexture, &metalUseTexOk);

                    AZStd::any uvTileUValue;
                    getValue(UvTileUProperty, uvTileUValue);
                    float uvTileU = 0.0f;
                    bool uvTileUOk = false;
                    readScalar(uvTileUValue, uvTileU, &uvTileUOk);
                    if (uvScaleRequested && !uvTileUOk)
                    {
                        error = AZStd::string::format(
                            "GetMappedMaterials: requested uv.tileU on '%s/visual_%zu' slot '%s' could not be read.",
                            object.path.c_str(), visualIndex, slot.second.c_str());
                        return false;
                    }
                    AZStd::any uvTileVValue;
                    getValue(UvTileVProperty, uvTileVValue);
                    float uvTileV = 0.0f;
                    bool uvTileVOk = false;
                    readScalar(uvTileVValue, uvTileV, &uvTileVOk);
                    if (uvScaleRequested && !uvTileVOk)
                    {
                        error = AZStd::string::format(
                            "GetMappedMaterials: requested uv.tileV on '%s/visual_%zu' slot '%s' could not be read.",
                            object.path.c_str(), visualIndex, slot.second.c_str());
                        return false;
                    }

                    writer.StartObject();
                    writer.Key("slot"); writer.String(slot.second.c_str());
                    writer.Key("overridden"); writer.StartObject();
                    writer.Key(BaseColorProperty); writer.Bool(baseOverridden);
                    writer.Key(RoughnessProperty); writer.Bool(roughOverridden);
                    writer.Key(MetallicProperty); writer.Bool(metalOverridden);
                    writer.Key(BaseColorTextureMapProperty); writer.Bool(baseTexMapOverridden);
                    writer.Key(BaseColorUseTextureProperty); writer.Bool(baseUseTexOverridden);
                    writer.Key(RoughnessTextureMapProperty); writer.Bool(roughTexMapOverridden);
                    writer.Key(RoughnessUseTextureProperty); writer.Bool(roughUseTexOverridden);
                    writer.Key(UvTileUProperty); writer.Bool(uvTileUOverridden);
                    writer.Key(UvTileVProperty); writer.Bool(uvTileVOverridden);
                    writer.EndObject();
                    writer.Key(BaseColorProperty);
                    if (colorOk)
                    {
                        writer.StartArray();
                        writer.Double(static_cast<double>(color[0]));
                        writer.Double(static_cast<double>(color[1]));
                        writer.Double(static_cast<double>(color[2]));
                        writer.Double(static_cast<double>(color[3]));
                        writer.EndArray();
                    }
                    else
                    {
                        writer.Null();
                    }
                    writer.Key(RoughnessProperty);
                    if (roughOk)
                    {
                        writer.Double(static_cast<double>(roughness));
                    }
                    else
                    {
                        // overridden=false and asset default unreadable: null is allowed for this field only.
                        // Recorded as 【未读到资产默认】 in the Phase 1 D status, not as success for a requested write.
                        writer.Null();
                    }
                    writer.Key(MetallicProperty);
                    if (metalOk)
                    {
                        writer.Double(static_cast<double>(metallic));
                    }
                    else
                    {
                        // 【未读到资产默认】 allowed only when metallic was not requested/overridden.
                        writer.Null();
                    }

                    auto writeTextureMap = [&](const char* propertyName, bool ok, const AZStd::string& assetIdText, const AZStd::string& catalogPath)
                    {
                        writer.Key(propertyName);
                        if (ok)
                        {
                            writer.StartObject();
                            writer.Key("asset_id"); writer.String(assetIdText.c_str());
                            writer.Key("path");
                            if (catalogPath.empty())
                            {
                                writer.Null();
                            }
                            else
                            {
                                writer.String(catalogPath.c_str());
                            }
                            writer.EndObject();
                        }
                        else
                        {
                            writer.Null();
                        }
                    };
                    auto writeUseTexture = [&](const char* propertyName, bool ok, bool value)
                    {
                        writer.Key(propertyName);
                        if (ok)
                        {
                            writer.Bool(value);
                        }
                        else
                        {
                            writer.Null();
                        }
                    };
                    writeTextureMap(BaseColorTextureMapProperty, baseTexMapOk, baseTexAssetId, baseTexPath);
                    writeUseTexture(BaseColorUseTextureProperty, baseUseTexOk, baseUseTexture);
                    writeTextureMap(RoughnessTextureMapProperty, roughTexMapOk, roughTexAssetId, roughTexPath);
                    writeUseTexture(RoughnessUseTextureProperty, roughUseTexOk, roughUseTexture);
                    writer.Key(RoughnessLowerBoundProperty);
                    if (roughLowerOk)
                    {
                        writer.Double(static_cast<double>(roughLower));
                    }
                    else
                    {
                        writer.Null();
                    }
                    writer.Key(RoughnessUpperBoundProperty);
                    if (roughUpperOk)
                    {
                        writer.Double(static_cast<double>(roughUpper));
                    }
                    else
                    {
                        writer.Null();
                    }
                    writeTextureMap(MetallicTextureMapProperty, metalTexMapOk, metalTexAssetId, metalTexPath);
                    writeUseTexture(MetallicUseTextureProperty, metalUseTexOk, metalUseTexture);
                    writer.Key(UvTileUProperty);
                    if (uvTileUOk)
                    {
                        writer.Double(static_cast<double>(uvTileU));
                    }
                    else
                    {
                        writer.Null();
                    }
                    writer.Key(UvTileVProperty);
                    if (uvTileVOk)
                    {
                        writer.Double(static_cast<double>(uvTileV));
                    }
                    else
                    {
                        writer.Null();
                    }
                    writer.EndObject();
                }
                writer.EndArray();
                writer.EndObject();
                wroteVisual = true;
            }
        }
        writer.EndArray();
        writer.EndObject();
        if (!wroteVisual)
        {
            error = "No native mapped scene is loaded.";
            return false;
        }
        result.assign(buffer.GetString(), buffer.GetSize());
        if (result.empty() || result == "{}")
        {
            error = "GetMappedMaterials refused to return an empty JSON object as success.";
            result.clear();
            return false;
        }
        return true;
    }


    bool NativeHost::SetMappedMaterialProperties(const AZStd::string& descriptor, AZStd::string& error)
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

        rapidjson::Document document;
        document.Parse(descriptor.c_str());
        if (document.HasParseError() || !document.IsObject())
        {
            error = "SetMappedMaterialProperties descriptor must be a JSON object.";
            return false;
        }
        if (!OnlyMembers(document, { "writes" }) || !document.HasMember("writes") || !document["writes"].IsArray())
        {
            error = "SetMappedMaterialProperties requires a writes array and no other top-level members.";
            return false;
        }
        const auto& writes = document["writes"].GetArray();
        if (writes.Empty())
        {
            error = "SetMappedMaterialProperties writes array is empty.";
            return false;
        }

        for (const auto& item : writes)
        {
            if (!item.IsObject() ||
                !OnlyMembers(item, { "path", "visual_index", "slot", "base_color", "roughness", "metallic" }) ||
                !item.HasMember("path") || !item["path"].IsString() ||
                !item.HasMember("visual_index") || !item["visual_index"].IsUint() ||
                !item.HasMember("slot") || !item["slot"].IsString())
            {
                error = "SetMappedMaterialProperties write entries must contain path, visual_index, slot, "
                        "and only optional base_color/roughness/metallic.";
                return false;
            }

            const AZStd::string path(item["path"].GetString(), item["path"].GetStringLength());
            const size_t visualIndex = static_cast<size_t>(item["visual_index"].GetUint());
            const AZStd::string slot(item["slot"].GetString(), item["slot"].GetStringLength());
            if (path.empty() || slot.empty())
            {
                error = "SetMappedMaterialProperties path/slot must be non-empty.";
                return false;
            }

            bool hasBaseColor = false;
            float baseColor[3] = { 1.0f, 1.0f, 1.0f };
            bool hasRoughness = false;
            float roughness = 0.0f;
            bool hasMetallic = false;
            float metallic = 0.0f;
            if (!ReadUnitRgb(item, "base_color", hasBaseColor, baseColor) ||
                !ReadUnitScalar(item, "roughness", hasRoughness, roughness) ||
                !ReadUnitScalar(item, "metallic", hasMetallic, metallic))
            {
                error = AZStd::string::format(
                    "SetMappedMaterialProperties base_color/roughness/metallic invalid for path '%s' slot '%s'.",
                    path.c_str(), slot.c_str());
                return false;
            }
            if (!hasBaseColor && !hasRoughness && !hasMetallic)
            {
                error = "SetMappedMaterialProperties write entry must include at least one of "
                        "base_color, roughness, metallic (missing values are not invented).";
                return false;
            }

            const MappedObject* object = nullptr;
            for (const auto& candidate : m_mappedObjects)
            {
                if (candidate.path == path)
                {
                    object = &candidate;
                    break;
                }
            }
            if (object == nullptr)
            {
                error = AZStd::string::format(
                    "SetMappedMaterialProperties: mapped path '%s' not found after LoadMappedScene.",
                    path.c_str());
                return false;
            }
            if (visualIndex >= object->visuals.size())
            {
                error = AZStd::string::format(
                    "SetMappedMaterialProperties: visual_index %zu out of range for path '%s'.",
                    visualIndex, path.c_str());
                return false;
            }
            const MappedVisual& visual = object->visuals[visualIndex];

            const IsaacLabBridge::MaterialOverrideSpec* authored = nullptr;
            for (const auto& material : visual.materials)
            {
                if (material.slot == slot)
                {
                    authored = &material;
                    break;
                }
            }
            const bool textured = authored != nullptr && authored->hasBaseColorTexture;

            AZStd::vector<AZStd::pair<AZ::Render::MaterialAssignmentId, AZStd::string>> slotLabels;
            CollectModelWideSlotLabels(visual.entityId, slotLabels);
            if (slotLabels.empty())
            {
                error = AZStd::string::format(
                    "SetMappedMaterialProperties: path '%s'/visual_%zu has no material labels.",
                    path.c_str(), visualIndex);
                return false;
            }

            IsaacLabBridge::MaterialOverrideSpec probe;
            probe.slot = slot;
            if (hasBaseColor)
            {
                probe.hasBaseColor = true;
                probe.baseColor[0] = baseColor[0];
                probe.baseColor[1] = baseColor[1];
                probe.baseColor[2] = baseColor[2];
            }
            if (hasRoughness)
            {
                probe.hasRoughness = true;
                probe.roughness = roughness;
            }
            if (hasMetallic)
            {
                probe.hasMetallic = true;
                probe.metallic = metallic;
            }
            AZStd::vector<IsaacLabBridge::MaterialOverrideSpec> probeList;
            if (authored != nullptr)
            {
                probeList = visual.materials;
            }
            else
            {
                probeList.push_back(probe);
            }
            const AZ::Render::MaterialAssignmentId* slotId = MatchMaterialSlot(slotLabels, probe, probeList);
            if (slotId == nullptr)
            {
                error = AZStd::string::format(
                    "SetMappedMaterialProperties: path '%s'/visual_%zu has no material slot '%s'.",
                    path.c_str(), visualIndex, slot.c_str());
                return false;
            }

            if (hasBaseColor)
            {
                if (textured)
                {
                    // PTC-64/65: textured color corresponds to tint x texture under Multiply.
                    // Keep useTexture=true; never turn the texture off as a fake tint; do not change blend mode.
                    AZStd::any useTextureValue;
                    AZ::Render::MaterialComponentRequestBus::EventResult(
                        useTextureValue,
                        visual.entityId,
                        &AZ::Render::MaterialComponentRequestBus::Events::GetPropertyValue,
                        *slotId,
                        AZStd::string(BaseColorUseTextureProperty));
                    const bool useTextureOn =
                        !useTextureValue.empty() && useTextureValue.is<bool>() && AZStd::any_cast<bool>(useTextureValue);
                    if (!useTextureOn)
                    {
                        if (!SetMaterialPropertyValue(
                                visual.entityId,
                                *slotId,
                                BaseColorUseTextureProperty,
                                AZStd::any(true),
                                error))
                        {
                            return false;
                        }
                    }
                }
                else
                {
                    // Untextured path: asset defaults may leave useTexture=true without a mapping texture;
                    // force false so baseColor.color is sampled (PTC-60 first-cut behavior, must not regress).
                    AZStd::any useTextureValue;
                    AZ::Render::MaterialComponentRequestBus::EventResult(
                        useTextureValue,
                        visual.entityId,
                        &AZ::Render::MaterialComponentRequestBus::Events::GetPropertyValue,
                        *slotId,
                        AZStd::string(BaseColorUseTextureProperty));
                    if (!useTextureValue.empty() && useTextureValue.is<bool>() && AZStd::any_cast<bool>(useTextureValue))
                    {
                        if (!SetMaterialPropertyValue(
                                visual.entityId,
                                *slotId,
                                BaseColorUseTextureProperty,
                                AZStd::any(false),
                                error))
                        {
                            return false;
                        }
                    }
                }

                if (!SetMaterialPropertyValue(
                        visual.entityId,
                        *slotId,
                        BaseColorProperty,
                        AZStd::any(AZ::Color(baseColor[0], baseColor[1], baseColor[2], 1.0f)),
                        error))
                {
                    return false;
                }
            }

            if (hasRoughness)
            {
                // PTC-68: with roughness texture keep useTexture=true and write lowerBound=0 / upperBound=value
                // (Atom RoughnessInput: lerp(lower,upper,sample)). Without texture, write factor only.
                AZStd::any roughUseTexValue;
                AZ::Render::MaterialComponentRequestBus::EventResult(
                    roughUseTexValue,
                    visual.entityId,
                    &AZ::Render::MaterialComponentRequestBus::Events::GetPropertyValue,
                    *slotId,
                    AZStd::string(RoughnessUseTextureProperty));
                const bool roughUseTexOn =
                    !roughUseTexValue.empty() && roughUseTexValue.is<bool>() && AZStd::any_cast<bool>(roughUseTexValue);
                AZStd::any roughTexMapValue;
                AZ::Render::MaterialComponentRequestBus::EventResult(
                    roughTexMapValue,
                    visual.entityId,
                    &AZ::Render::MaterialComponentRequestBus::Events::GetPropertyValue,
                    *slotId,
                    AZStd::string(RoughnessTextureMapProperty));
                const bool roughTexMapValid =
                    !roughTexMapValue.empty() && roughTexMapValue.is<AZ::Data::AssetId>() &&
                    AZStd::any_cast<AZ::Data::AssetId>(roughTexMapValue).IsValid();
                if (roughUseTexOn && roughTexMapValid)
                {
                    if (!SetMaterialPropertyValue(
                            visual.entityId, *slotId, RoughnessLowerBoundProperty, AZStd::any(0.0f), error))
                    {
                        return false;
                    }
                    if (!SetMaterialPropertyValue(
                            visual.entityId, *slotId, RoughnessUpperBoundProperty, AZStd::any(roughness), error))
                    {
                        return false;
                    }
                    // Keep useTexture=true; do not turn the roughness texture off.
                }
                else
                {
                    if (!SetMaterialPropertyValue(
                            visual.entityId, *slotId, RoughnessProperty, AZStd::any(roughness), error))
                    {
                        return false;
                    }
                }
            }
            if (hasMetallic)
            {
                // PTC-68: with metallic texture, fail closed (no factor×map in Atom MetallicInput).
                // Without metallic texture, write metallic.factor only.
                AZStd::any metalUseTexValue;
                AZ::Render::MaterialComponentRequestBus::EventResult(
                    metalUseTexValue,
                    visual.entityId,
                    &AZ::Render::MaterialComponentRequestBus::Events::GetPropertyValue,
                    *slotId,
                    AZStd::string(MetallicUseTextureProperty));
                const bool metalUseTexOn =
                    !metalUseTexValue.empty() && metalUseTexValue.is<bool>() && AZStd::any_cast<bool>(metalUseTexValue);
                AZStd::any metalTexMapValue;
                AZ::Render::MaterialComponentRequestBus::EventResult(
                    metalTexMapValue,
                    visual.entityId,
                    &AZ::Render::MaterialComponentRequestBus::Events::GetPropertyValue,
                    *slotId,
                    AZStd::string(MetallicTextureMapProperty));
                const bool metalTexMapValid =
                    !metalTexMapValue.empty() && metalTexMapValue.is<AZ::Data::AssetId>() &&
                    AZStd::any_cast<AZ::Data::AssetId>(metalTexMapValue).IsValid();
                if (metalUseTexOn && metalTexMapValid)
                {
                    error = AZStd::string::format(
                        "SetMappedMaterialProperties: metallic texture is bound (metallic.useTexture=true and "
                        "metallic.textureMap valid) on '%s'/visual; runtime metallic write fail-closed — "
                        "Atom MetallicInput has no factor×texture or bounds. Not turning useTexture off.",
                        path.c_str());
                    return false;
                }
                if (!SetMaterialPropertyValue(
                        visual.entityId, *slotId, MetallicProperty, AZStd::any(metallic), error))
                {
                    return false;
                }
            }
        }
        return true;
    }



    bool NativeHost::UploadAndBindMappedMaterialTexture(
        const AZStd::string& path,
        size_t visualIndex,
        const AZStd::string& slot,
        const AZStd::string& textureSlot,
        uint32_t height,
        uint32_t width,
        uint32_t channels,
        const uint8_t* pixels,
        size_t pixelBytes,
        AZStd::string& error)
    {
        // PTC-74: separate from official VisualMaterial runtime numeric channels.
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
        if (path.empty() || slot.empty())
        {
            error = "UploadAndBindMappedMaterialTexture path/slot must be non-empty.";
            return false;
        }
        if (pixels == nullptr || pixelBytes == 0 || height == 0 || width == 0)
        {
            error = "UploadAndBindMappedMaterialTexture refuses empty texture.";
            return false;
        }
        if (!(channels == 1 || channels == 3 || channels == 4))
        {
            error = "UploadAndBindMappedMaterialTexture channels must be 1, 3, or 4.";
            return false;
        }
        const size_t expectedBytes = static_cast<size_t>(height) * static_cast<size_t>(width) * static_cast<size_t>(channels);
        if (pixelBytes != expectedBytes)
        {
            error = AZStd::string::format(
                "UploadAndBindMappedMaterialTexture pixelBytes %zu does not match height*width*channels=%zu.",
                pixelBytes,
                expectedBytes);
            return false;
        }

        const char* textureMapProperty = nullptr;
        const char* useTextureProperty = nullptr;
        const bool isBaseColor = (textureSlot == "base_color");
        const bool isRoughness = (textureSlot == "roughness");
        if (isBaseColor)
        {
            textureMapProperty = "baseColor.textureMap";
            useTextureProperty = "baseColor.useTexture";
        }
        else if (isRoughness)
        {
            textureMapProperty = "roughness.textureMap";
            useTextureProperty = "roughness.useTexture";
        }
        else
        {
            error = AZStd::string::format(
                "UploadAndBindMappedMaterialTexture unsupported texture_slot '%s' "
                "(supported: base_color, roughness).",
                textureSlot.c_str());
            return false;
        }

        const MappedObject* object = nullptr;
        for (const auto& candidate : m_mappedObjects)
        {
            if (candidate.path == path)
            {
                object = &candidate;
                break;
            }
        }
        if (object == nullptr)
        {
            error = AZStd::string::format(
                "UploadAndBindMappedMaterialTexture: mapped path '%s' not found after LoadMappedScene.",
                path.c_str());
            return false;
        }
        if (visualIndex >= object->visuals.size())
        {
            error = AZStd::string::format(
                "UploadAndBindMappedMaterialTexture: visual_index %zu out of range for path '%s'.",
                visualIndex,
                path.c_str());
            return false;
        }
        const MappedVisual& visual = object->visuals[visualIndex];

        AZStd::vector<AZStd::pair<AZ::Render::MaterialAssignmentId, AZStd::string>> slotLabels;
        CollectModelWideSlotLabels(visual.entityId, slotLabels);
        if (slotLabels.empty())
        {
            error = AZStd::string::format(
                "UploadAndBindMappedMaterialTexture: path '%s'/visual_%zu has no material labels.",
                path.c_str(),
                visualIndex);
            return false;
        }

        IsaacLabBridge::MaterialOverrideSpec probe;
        probe.slot = slot;
        AZStd::vector<IsaacLabBridge::MaterialOverrideSpec> probeList = visual.materials;
        if (probeList.empty())
        {
            probeList.push_back(probe);
        }
        const AZ::Render::MaterialAssignmentId* slotId = MatchMaterialSlot(slotLabels, probe, probeList);
        if (slotId == nullptr)
        {
            error = AZStd::string::format(
                "UploadAndBindMappedMaterialTexture: path '%s'/visual_%zu has no material slot '%s'.",
                path.c_str(),
                visualIndex,
                slot.c_str());
            return false;
        }

        // Expand to RGBA8; for base_color convert LinearSRGB -> ACEScg (same transform Atom Material uses).
        AZStd::vector<uint8_t> rgba;
        rgba.resize(static_cast<size_t>(height) * static_cast<size_t>(width) * 4u);
        for (uint32_t y = 0; y < height; ++y)
        {
            for (uint32_t x = 0; x < width; ++x)
            {
                const size_t src = (static_cast<size_t>(y) * width + x) * channels;
                const size_t dst = (static_cast<size_t>(y) * width + x) * 4u;
                float r = 0.0f;
                float g = 0.0f;
                float b = 0.0f;
                float a = 1.0f;
                if (channels == 1)
                {
                    r = g = b = pixels[src] / 255.0f;
                }
                else if (channels == 3)
                {
                    r = pixels[src + 0] / 255.0f;
                    g = pixels[src + 1] / 255.0f;
                    b = pixels[src + 2] / 255.0f;
                }
                else
                {
                    r = pixels[src + 0] / 255.0f;
                    g = pixels[src + 1] / 255.0f;
                    b = pixels[src + 2] / 255.0f;
                    a = pixels[src + 3] / 255.0f;
                }
                if (isBaseColor)
                {
                    const AZ::Color linearSrgb(r, g, b, a);
                    const AZ::Color acescg = AZ::RPI::TransformColor(
                        linearSrgb, AZ::RPI::ColorSpaceId::LinearSRGB, AZ::RPI::ColorSpaceId::ACEScg);
                    r = AZ::GetClamp(acescg.GetR(), 0.0f, 1.0f);
                    g = AZ::GetClamp(acescg.GetG(), 0.0f, 1.0f);
                    b = AZ::GetClamp(acescg.GetB(), 0.0f, 1.0f);
                    a = AZ::GetClamp(acescg.GetA(), 0.0f, 1.0f);
                }
                rgba[dst + 0] = static_cast<uint8_t>(AZ::GetClamp(r * 255.0f + 0.5f, 0.0f, 255.0f));
                rgba[dst + 1] = static_cast<uint8_t>(AZ::GetClamp(g * 255.0f + 0.5f, 0.0f, 255.0f));
                rgba[dst + 2] = static_cast<uint8_t>(AZ::GetClamp(b * 255.0f + 0.5f, 0.0f, 255.0f));
                rgba[dst + 3] = static_cast<uint8_t>(AZ::GetClamp(a * 255.0f + 0.5f, 0.0f, 255.0f));
            }
        }

        auto* imageSystem = AZ::RPI::ImageSystemInterface::Get();
        if (imageSystem == nullptr)
        {
            error = "UploadAndBindMappedMaterialTexture: ImageSystemInterface is unavailable.";
            return false;
        }
        AZ::Data::Instance<AZ::RPI::StreamingImagePool> pool = imageSystem->GetSystemStreamingPool();
        if (!pool)
        {
            error = "UploadAndBindMappedMaterialTexture: system streaming image pool is unavailable.";
            return false;
        }

        const AZ::Uuid imageId = AZ::Uuid::CreateRandom();
        AZ::Data::Instance<AZ::RPI::StreamingImage> streamingImage = AZ::RPI::StreamingImage::CreateFromCpuData(
            *pool.get(),
            AZ::RHI::ImageDimension::Image2D,
            AZ::RHI::Size(width, height, 1),
            AZ::RHI::Format::R8G8B8A8_UNORM,
            rgba.data(),
            rgba.size(),
            imageId);
        if (!streamingImage)
        {
            error = "UploadAndBindMappedMaterialTexture: StreamingImage::CreateFromCpuData failed.";
            return false;
        }

        // Bind the live Image instance (runtime CreateFromCpuData is not a catalog asset).
        AZ::Data::Instance<AZ::RPI::Image> imageInstance = streamingImage;
        if (!SetMaterialPropertyValue(
                visual.entityId, *slotId, textureMapProperty, AZStd::any(imageInstance), error))
        {
            return false;
        }
        // Keep the corresponding useTexture switch ON; never turn it off for an upload.
        if (!SetMaterialPropertyValue(
                visual.entityId, *slotId, useTextureProperty, AZStd::any(true), error))
        {
            return false;
        }

        if (!m_runtimeUploadedTextureHold)
        {
            m_runtimeUploadedTextureHold = AZStd::make_unique<RuntimeUploadedTextureHold>();
        }
        m_runtimeUploadedTextureHold->images.push_back(streamingImage);
        return true;
    }

    bool NativeHost::GetSegmentationIdTable(AZStd::string& result, AZStd::string& error) const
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
        writer.Key("source"); writer.String("native_mapped_scene");
        writer.Key("usd_semantics_labels_api"); writer.Bool(false);
        writer.Key("shader_written_id_rule"); writer.String("object_id + 1; written 0 is BACKGROUND/clear");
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
            writer.Key("visuals"); writer.StartArray();
            for (size_t visualIndex = 0; visualIndex < object.visuals.size(); ++visualIndex)
            {
                const auto& visual = object.visuals[visualIndex];
                writer.StartObject();
                writer.Key("visual_index"); writer.Uint(static_cast<unsigned>(visualIndex));
                writer.Key("entity_id"); writer.Uint64(static_cast<AZ::u64>(visual.entityId));
                writer.Key("product"); writer.String(visual.product.c_str());
                const AZ::Render::MeshFeatureProcessorInterface::MeshHandle* meshHandle = nullptr;
                AZ::Render::MeshHandleStateRequestBus::EventResult(
                    meshHandle, visual.entityId, &AZ::Render::MeshHandleStateRequestBus::Events::GetMeshHandle);
                auto* featureProcessor =
                    AZ::RPI::Scene::GetFeatureProcessorForEntity<AZ::Render::MeshFeatureProcessorInterface>(visual.entityId);
                const bool handleValid = (meshHandle != nullptr && meshHandle->IsValid());
                writer.Key("mesh_handle_valid"); writer.Bool(handleValid);
                writer.Key("mesh_feature_processor"); writer.Bool(featureProcessor != nullptr);
                if (handleValid && featureProcessor != nullptr)
                {
                    const auto objectId = featureProcessor->GetObjectId(*meshHandle);
                    const std::uint32_t raw = objectId.GetIndex();
                    writer.Key("object_id"); writer.Uint(raw);
                    writer.Key("written_id"); writer.Uint(raw + 1u);
                }
                else
                {
                    writer.Key("object_id"); writer.Null();
                    writer.Key("written_id"); writer.Null();
                }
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
        if (m_pendingOffscreenCaptureId != 0)
        {
            error = "one offscreen readback is already pending";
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


    namespace
    {
        const char* PassSlotTypeName(AZ::RPI::PassSlotType type)
        {
            switch (type)
            {
            case AZ::RPI::PassSlotType::Input: return "Input";
            case AZ::RPI::PassSlotType::Output: return "Output";
            case AZ::RPI::PassSlotType::InputOutput: return "InputOutput";
            default: return "Uninitialized";
            }
        }

        const char* LifetimeName(AZ::RHI::AttachmentLifetimeType lifetime)
        {
            switch (lifetime)
            {
            case AZ::RHI::AttachmentLifetimeType::Transient: return "Transient";
            case AZ::RHI::AttachmentLifetimeType::Imported: return "Imported";
            default: return "Unknown";
            }
        }

        const char* LoadActionName(AZ::RHI::AttachmentLoadAction action)
        {
            switch (action)
            {
            case AZ::RHI::AttachmentLoadAction::Load: return "Load";
            case AZ::RHI::AttachmentLoadAction::Clear: return "Clear";
            case AZ::RHI::AttachmentLoadAction::DontCare: return "DontCare";
            case AZ::RHI::AttachmentLoadAction::None: return "None";
            default: return "Unknown";
            }
        }

        const char* StoreActionName(AZ::RHI::AttachmentStoreAction action)
        {
            switch (action)
            {
            case AZ::RHI::AttachmentStoreAction::Store: return "Store";
            case AZ::RHI::AttachmentStoreAction::DontCare: return "DontCare";
            case AZ::RHI::AttachmentStoreAction::None: return "None";
            default: return "Unknown";
            }
        }

        const char* SafeFormatName(AZ::RHI::Format format)
        {
            const char* name = AZ::RHI::ToString(format);
            return name ? name : "Unknown";
        }

        const char* SafeCStr(const char* value)
        {
            return value ? value : "";
        }

        void WriteNullOrString(rapidjson::Writer<rapidjson::StringBuffer>& w, const char* value)
        {
            if (value && value[0] != '\0')
            {
                w.String(value);
            }
            else
            {
                w.Null();
            }
        }

        void WriteImageDescriptor(rapidjson::Writer<rapidjson::StringBuffer>& w, const AZ::RHI::ImageDescriptor& desc)
        {
            w.StartObject();
            w.Key("width"); w.Uint(desc.m_size.m_width);
            w.Key("height"); w.Uint(desc.m_size.m_height);
            w.Key("depth"); w.Uint(desc.m_size.m_depth);
            w.Key("format"); w.String(SafeFormatName(desc.m_format));
            w.Key("sample_count"); w.Uint(desc.m_multisampleState.m_samples);
            w.Key("mip_levels"); w.Uint(desc.m_mipLevels);
            w.Key("array_size"); w.Uint(desc.m_arraySize);
            w.EndObject();
        }

        void WriteClearValue(rapidjson::Writer<rapidjson::StringBuffer>& w, const AZ::RHI::ClearValue& value)
        {
            w.StartObject();
            if (value.m_type == AZ::RHI::ClearValueType::Vector4Float)
            {
                w.Key("type"); w.String("Vector4Float");
                w.Key("rgba"); w.StartArray();
                for (float channel : value.m_vector4Float)
                {
                    w.Double(channel);
                }
                w.EndArray();
            }
            else if (value.m_type == AZ::RHI::ClearValueType::DepthStencil)
            {
                w.Key("type"); w.String("DepthStencil");
                w.Key("depth"); w.Double(value.m_depthStencil.m_depth);
                w.Key("stencil"); w.Uint(value.m_depthStencil.m_stencil);
            }
            else
            {
                w.Key("type"); w.String("Other");
            }
            w.EndObject();
        }

        void ClassifySizeSource(
            const AZ::RPI::PassAttachment* attachment,
            const AZ::RHI::SwapChainDimensions* swapchainDims,
            AZStd::string& kind,
            AZStd::string& detail)
        {
            kind = "local_descriptor";
            detail.clear();
            if (!attachment)
            {
                kind = "none";
                return;
            }
            if (attachment->m_getSizeFromPipeline && attachment->m_renderPipelineSource)
            {
                const auto& settings = attachment->m_renderPipelineSource->GetRenderSettings();
                const auto window = attachment->m_renderPipelineSource->GetWindowHandle();
                kind = window ? "pipeline_render_settings_windowed" : "pipeline_render_settings_no_window";
                detail = AZStd::string::format(
                    "pipeline=%s size=%ux%u window=%s",
                    SafeCStr(attachment->m_renderPipelineSource->GetId().GetCStr()),
                    settings.m_size.m_width,
                    settings.m_size.m_height,
                    window ? "yes" : "no");
                if (swapchainDims && window &&
                    settings.m_size.m_width == swapchainDims->m_imageWidth &&
                    settings.m_size.m_height == swapchainDims->m_imageHeight)
                {
                    kind = "window_swapchain_via_pipeline_settings";
                }
                return;
            }
            if (attachment->m_sizeSource)
            {
                const auto* sourceAttachment = attachment->m_sizeSource->GetAttachment().get();
                const char* sourceName = SafeCStr(attachment->m_sizeSource->m_name.GetCStr());
                const char* sourcePath = sourceAttachment ? SafeCStr(sourceAttachment->m_path.GetCStr()) : "";
                kind = "connected_attachment";
                detail = AZStd::string::format("binding=%s path=%s", sourceName, sourcePath);
                if (sourceAttachment)
                {
                    const AZStd::string path(sourcePath);
                    const AZStd::string name(SafeCStr(sourceAttachment->m_name.GetCStr()));
                    if (path.find("SwapChain") != AZStd::string::npos || name.find("SwapChain") != AZStd::string::npos ||
                        (sourceAttachment->m_lifetime == AZ::RHI::AttachmentLifetimeType::Imported &&
                         swapchainDims &&
                         sourceAttachment->m_descriptor.m_type == AZ::RHI::AttachmentType::Image &&
                         sourceAttachment->m_descriptor.m_image.m_size.m_width == swapchainDims->m_imageWidth &&
                         sourceAttachment->m_descriptor.m_image.m_size.m_height == swapchainDims->m_imageHeight))
                    {
                        kind = "window_swapchain_via_connected_attachment";
                    }
                    else if (name == "Output" || name == "RenderTarget" || path.find("RenderToTexture") != AZStd::string::npos ||
                             path.find("RenderTarget") != AZStd::string::npos)
                    {
                        kind = "offscreen_output_via_connected_attachment";
                    }
                }
                return;
            }
        }

        void WritePassTree(
            rapidjson::Writer<rapidjson::StringBuffer>& w,
            const AZ::RPI::Pass* pass,
            const AZ::RHI::SwapChainDimensions* swapchainDims,
            AZStd::vector<AZStd::string>& candidates,
            AZStd::vector<AZStd::string>& clearEvents)
        {
            if (!pass)
            {
                w.Null();
                return;
            }

            const char* typeName = pass->RTTI_GetTypeName();
            const AZStd::string typeNameStr(typeName ? typeName : "");
            const bool isResolve =
                azrtti_cast<const AZ::RPI::MSAAResolvePass*>(pass) != nullptr ||
                azrtti_cast<const AZ::RPI::MSAAResolveFullScreenPass*>(pass) != nullptr ||
                (typeNameStr.find("MSAAResolve") != AZStd::string::npos || typeNameStr.find("Resolve") != AZStd::string::npos);
            const bool isSwapChainRoot = azrtti_cast<const AZ::RPI::SwapChainPass*>(pass) != nullptr;
            const bool isRenderToTexture = azrtti_cast<const AZ::RPI::RenderToTexturePass*>(pass) != nullptr;
            const bool isIsaacLabOffscreenRT = azrtti_cast<const IsaacLabOffscreenRTPass*>(pass) != nullptr;

            w.StartObject();
            w.Key("name"); w.String(SafeCStr(pass->GetName().GetCStr()));
            w.Key("path"); w.String(SafeCStr(pass->GetPathName().GetCStr()));
            w.Key("type"); WriteNullOrString(w, typeName);
            const auto* passTemplate = pass->GetPassTemplate();
            w.Key("template");
            WriteNullOrString(w, passTemplate ? passTemplate->m_name.GetCStr() : nullptr);
            w.Key("enabled"); w.Bool(pass->IsEnabled());
            w.Key("is_resolve"); w.Bool(isResolve);
            w.Key("is_swapchain_root"); w.Bool(isSwapChainRoot);
            w.Key("is_render_to_texture"); w.Bool(isRenderToTexture);
            w.Key("is_isaaclab_offscreen_rt"); w.Bool(isIsaacLabOffscreenRT);

            AZStd::vector<AZStd::string> hierarchy;
            const AZStd::string path(SafeCStr(pass->GetPathName().GetCStr()));
            AZStd::string token;
            for (size_t i = 0; i <= path.size(); ++i)
            {
                if (i == path.size() || path[i] == '.')
                {
                    if (!token.empty())
                    {
                        hierarchy.push_back(token);
                        token.clear();
                    }
                }
                else
                {
                    token.push_back(path[i]);
                }
            }
            w.Key("pass_hierarchy");
            w.StartArray();
            for (const auto& name : hierarchy)
            {
                w.String(name.c_str());
            }
            w.EndArray();

            w.Key("bindings");
            w.StartArray();
            for (const auto& binding : pass->GetAttachmentBindings())
            {
                w.StartObject();
                w.Key("slot"); w.String(SafeCStr(binding.m_name.GetCStr()));
                w.Key("slot_type"); w.String(PassSlotTypeName(binding.m_slotType));
                w.Key("usage"); w.String(SafeCStr(AZ::RHI::ToString(binding.m_scopeAttachmentUsage)));
                w.Key("connected_slot");
                if (binding.m_connectedBinding)
                {
                    w.String(SafeCStr(binding.m_connectedBinding->m_name.GetCStr()));
                }
                else
                {
                    w.Null();
                }
                w.Key("connected_attachment_path");
                if (binding.m_connectedBinding && binding.m_connectedBinding->GetAttachment())
                {
                    w.String(SafeCStr(binding.m_connectedBinding->GetAttachment()->m_path.GetCStr()));
                }
                else
                {
                    w.Null();
                }

                const auto& loadStore = binding.m_unifiedScopeDesc.m_loadStoreAction;
                w.Key("load_action"); w.String(LoadActionName(loadStore.m_loadAction));
                w.Key("store_action"); w.String(StoreActionName(loadStore.m_storeAction));
                w.Key("clear");
                if (loadStore.m_loadAction == AZ::RHI::AttachmentLoadAction::Clear)
                {
                    WriteClearValue(w, loadStore.m_clearValue);
                    if (loadStore.m_clearValue.m_type == AZ::RHI::ClearValueType::Vector4Float)
                    {
                        clearEvents.push_back(AZStd::string::format(
                            "%s.%s rgba=[%g, %g, %g, %g]",
                            SafeCStr(pass->GetPathName().GetCStr()),
                            SafeCStr(binding.m_name.GetCStr()),
                            loadStore.m_clearValue.m_vector4Float[0],
                            loadStore.m_clearValue.m_vector4Float[1],
                            loadStore.m_clearValue.m_vector4Float[2],
                            loadStore.m_clearValue.m_vector4Float[3]));
                    }
                }
                else
                {
                    w.Null();
                }

                const auto attachment = binding.GetAttachment();
                w.Key("attachment");
                if (!attachment)
                {
                    w.Null();
                }
                else
                {
                    w.StartObject();
                    w.Key("name"); w.String(SafeCStr(attachment->m_name.GetCStr()));
                    w.Key("path"); w.String(SafeCStr(attachment->m_path.GetCStr()));
                    w.Key("type"); w.String(SafeCStr(AZ::RHI::ToString(attachment->GetAttachmentType())));
                    w.Key("lifetime"); w.String(LifetimeName(attachment->m_lifetime));
                    w.Key("imported_resource"); w.Bool(attachment->m_importedResource != nullptr);
                    w.Key("imported_type");
                    WriteNullOrString(w, attachment->m_importedResource ? attachment->m_importedResource->RTTI_GetTypeName() : nullptr);
                    w.Key("get_size_from_pipeline"); w.Bool(static_cast<bool>(attachment->m_getSizeFromPipeline));
                    w.Key("get_format_from_pipeline"); w.Bool(static_cast<bool>(attachment->m_getFormatFromPipeline));
                    w.Key("get_msaa_from_pipeline"); w.Bool(static_cast<bool>(attachment->m_getMultisampleStateFromPipeline));
                    AZStd::string sizeKind;
                    AZStd::string sizeDetail;
                    ClassifySizeSource(attachment.get(), swapchainDims, sizeKind, sizeDetail);
                    w.Key("size_source_kind"); w.String(sizeKind.c_str());
                    w.Key("size_source_detail"); w.String(sizeDetail.c_str());
                    w.Key("size_source_binding");
                    WriteNullOrString(w, attachment->m_sizeSource ? attachment->m_sizeSource->m_name.GetCStr() : nullptr);
                    w.Key("size_source_path");
                    WriteNullOrString(w, (attachment->m_sizeSource && attachment->m_sizeSource->GetAttachment())
                        ? attachment->m_sizeSource->GetAttachment()->m_path.GetCStr() : nullptr);
                    w.Key("format_source_binding");
                    WriteNullOrString(w, attachment->m_formatSource ? attachment->m_formatSource->m_name.GetCStr() : nullptr);
                    w.Key("msaa_source_binding");
                    WriteNullOrString(w, attachment->m_multisampleSource ? attachment->m_multisampleSource->m_name.GetCStr() : nullptr);
                    w.Key("image_descriptor");
                    if (attachment->m_descriptor.m_type == AZ::RHI::AttachmentType::Image)
                    {
                        WriteImageDescriptor(w, attachment->m_descriptor.m_image);
                    }
                    else
                    {
                        w.Null();
                    }
                    w.EndObject();

                    const AZStd::string slot(SafeCStr(binding.m_name.GetCStr()));
                    if (slot == "PipelineOutput" || slot == "Output" || slot == "DepthLinear" ||
                        slot == "LinearDepth" || slot == "Depth" || slot == "DepthMSAA")
                    {
                        const auto& image = attachment->m_descriptor.m_image;
                        candidates.push_back(AZStd::string::format(
                            "path=%s slot=%s slotType=%s format=%s size=%ux%u samples=%u resolvePass=%s sizeSource=%s lifetime=%s",
                            SafeCStr(pass->GetPathName().GetCStr()),
                            slot.c_str(),
                            PassSlotTypeName(binding.m_slotType),
                            attachment->m_descriptor.m_type == AZ::RHI::AttachmentType::Image ? SafeFormatName(image.m_format) : "n/a",
                            attachment->m_descriptor.m_type == AZ::RHI::AttachmentType::Image ? image.m_size.m_width : 0,
                            attachment->m_descriptor.m_type == AZ::RHI::AttachmentType::Image ? image.m_size.m_height : 0,
                            attachment->m_descriptor.m_type == AZ::RHI::AttachmentType::Image ? image.m_multisampleState.m_samples : 0,
                            isResolve ? "true" : "false",
                            sizeKind.c_str(),
                            LifetimeName(attachment->m_lifetime)));
                    }
                }
                w.EndObject();
            }
            w.EndArray();

            w.Key("children");
            w.StartArray();
            if (const auto* parent = azrtti_cast<const AZ::RPI::ParentPass*>(pass))
            {
                for (const auto& child : parent->GetChildren())
                {
                    WritePassTree(w, child.get(), swapchainDims, candidates, clearEvents);
                }
            }
            w.EndArray();
            w.EndObject();
        }
    }

    // R00 / PTC-26 live Pass-tree freeze from the 2026-11-26 16:45:38 Asia/Shanghai
    // author-side diagnostic (isaaclabempty, 60 ticks, scene_ready, dx12, 1920x1080
    // window). Values come from DumpLivePassTree / m_imageDescriptor, not from static
    // pass templates. The live root pass name carried a process-specific suffix
    // (MainPipeline_-10); R01 must resolve the live path at runtime and must not
    // hard-code that suffix.
    //
    // Live scene has exactly one pipeline: descriptor Name/RootPassTemplate=MainPipeline,
    // DefaultAAMethod=MSAA, root class=SwapChainPass. No MainPipelineRenderToTexture /
    // RenderToTexturePass is instantiated in the current Host path.
    // PipelineRenderSettings in this session were width=1,height=1,format=Unknown,
    // sample_count=2 and were NOT the attachment size source (get_size_from_pipeline=false
    // on the frozen slots).
    //
    // Color candidate (resolved 8bit 4ch, NOT the MSAA HDR buffers):
    //   passHierarchy = ["Root", "<live MainPipeline name>"]  slotName = "PipelineOutput"
    //   equivalent: ["Root", "<live MainPipeline name>", "CopyToSwapChain"] slotName = "Output"
    //   descriptor: 1920x1080, R8G8B8A8_UNORM, sampleCount=1, att_name=SwapChainOutput,
    //   att_path=WindowContextAttachment_<hwnd>. This is the post-tonemap display target
    //   written by CopyToSwapChain (Input is DisplayMapperOutput R16G16B16A16_FLOAT s=1).
    // Raw MSAA color (do not capture for Phase 1 rgba): OpaquePass.Forward Diffuse/Specular
    //   are R16G16B16A16_FLOAT sampleCount=2, sized from the same window swapchain
    //   attachment, then resolved by MSAAResolveDiffusePass / MSAAResolveSpecularPass to s=1.
    //
    // DepthLinear candidate:
    //   passHierarchy = ["Root", "<live MainPipeline name>", "DepthPrePass"] slotName = "DepthLinear"
    //   equivalent: [..., "DepthPrePass", "DepthToLinearDepthPass"] slotName = "Output"
    //   descriptor: 1920x1080, R32_FLOAT, sampleCount=1, att_path=...DepthToLinearDepthPass.LinearDepth.
    //   Input is resolve-after depth (MSAAResolveDepthPass.ResolvedDepthOutput,
    //   D32_FLOAT_S8X24_UINT s=1), not DepthMSAA. DepthMSAA / DepthPass.DepthStencil is
    //   D32_FLOAT_S8X24_UINT sampleCount=2 and must not be used as training depth.
    //   Color and DepthLinear sizes matched in this session (1920x1080).
    //
    // PipelineOutput size source (review R3): in this live window pipeline, PipelineOutput
    //   is the window swapchain image (att_path WindowContextAttachment_*), and DepthMSAA
    //   / Forward MSAA color size_source_kind=window_swapchain_via_connected_attachment
    //   via binding=PipelineOutput to that same attachment. This is NOT an offscreen
    //   RenderToTexture Output. Code path for a future RTT pipeline (not live here):
    //   RenderToTexturePass::BuildInternal creates parent Output/RenderTarget from
    //   PassData OutputWidth/Height/Format (template default 512x512 R8G8B8A8_UNORM,
    //   to be set to camera W*H); MainPipelineRenderToTexture.pass connects child
    //   PipelineOutput to Parent Output. R01 must prove the live att_path then becomes
    //   the RTT RenderTarget rather than WindowContextAttachment_*.
    //
    // A.14 background_color=None: the swapchain/PipelineOutput itself is not cleared
    //   (CopyToSwapChain Output load=DontCare; root PipelineOutput load=Load). No SlowClear
    //   on the display target was present. Measured lighting-target clears include
    //   OpaquePass.Forward.DiffuseOutput rgba=[0,0,0,0] and SpecularOutput rgba=[0.4,0.4,0.4,0].
    //   SkyBoxPass draws with load=Load (no clear). A single default RGB for the final
    //   image background is therefore not established from descriptors alone.
    //   R01-R06 did not close pixel-level background semantics; A.14 remains open.
    //
    // A.3 PipelineOutput typeness is R8G8B8A8_UNORM (not R8G8B8A8_UNORM_SRGB). Upstream
    //   lighting is R16G16B16A16_FLOAT before DisplayMapper. sRGB vs linear encoding,
    //   alpha meaning, and premultiply remain unverified (A.3 still open after R06).
    //
    // R01 / PTC-28 live offscreen RTT freeze from the 2026-11-26 17:46:56-17:46:58
    // Asia/Shanghai author-side probe (isaaclabempty, exclusive Create, 60 startup
    // ticks then create_offscreen_view(1, 320, 240); the RTT attachments compiled
    // after one additional Tick). Values come from DumpLivePassTree of the live
    // offscreen pipeline and from CapturePassAttachmentWithCallback
    // m_imageDescriptor / C++ staging. Do not hard-code process-local names.
    //
    // After create_offscreen_view the scene has two pipelines:
    //   - the existing window SwapChainPass (this run: id MainPipeline_-10,
    //     1920x1080 WindowContextAttachment_*). Still not an RTT contract.
    //   - a new RenderToTexturePass, descriptor Name/RootPassTemplate=
    //     MainPipelineRenderToTexture, live id IsaacLabOffscreen_1 in this run,
    //     pipeline_window_handle=0.
    //
    // Color (capture this Output, not MSAA HDR intermediates):
    //   passHierarchy = ["Root", "<live offscreen pipeline name>"]
    //   slotName = "Output"
    //   descriptor: 320x240, R8G8B8A8_UNORM, sampleCount=1
    //   att_name=RenderTarget
    //   att_path=Root.<live offscreen pipeline name>.RenderTarget
    //   size_source_kind=local_descriptor (RenderToTexturePass OutputWidth/Height),
    //   not the window swapchain.
    //
    // DepthLinear:
    //   passHierarchy = ["Root", "<live offscreen pipeline name>", "Pipeline", "DepthPrePass"]
    //   slotName = "DepthLinear"
    //   descriptor: 320x240, R32_FLOAT, sampleCount=1
    //   att_path=Root.<live name>.Pipeline.DepthPrePass.DepthToLinearDepthPass.LinearDepth
    //   size source is the resolve-after depth
    //   (MSAAResolveDepthPass.ResolvedDepthOutput).
    //
    // Readback (callback copies into C++ staging; poll/copy on the calling thread
    // never pump Tick):
    //   Color: ReadbackState::Success, 307200 bytes, not all-zero
    //     (this run: unique_rgb=29672, nonzero_pixels=76790,
    //     channel means ~110.58/95.94/79.66/253.22).
    //   DepthLinear: ReadbackState::Success, 307200 bytes, all finite, uniform 1024.0
    //     in that empty-level session. R03 showed this value is exactly far (the
    //     session far was 1024), not a magic constant and not +inf / 0.0.
    //   A.19 (R01 minimized smoke; closed quantitatively by R04): window
    //     minimized (IsIconic=true) still Success at 320x240, not all-zero.
    //
    // R02 / PTC-29 camera convention (source + implementation, 2026-11-26):
    //   Lab update_camera orientations are quat_w_world (C2): +X forward, +Y left,
    //   +Z up, xyzw. They are not OpenGL.
    //   Atom View::SetCameraTransform (View.cpp) takes a Z-up camera matrix whose
    //   identity faces +Y with Z up (+X right) and then applies RotX(+pi/2) to
    //   produce the Y-up, look-(-Z) view matrix. Therefore
    //     R_atom = R_world * RotZ(-pi/2), T_atom translation = p_world.
    //   Projection is written with View::SetViewToClipMatrix using reverse-Z
    //   MakeFrustumMatrixRH from (fx,fy,cx,cy,near,far,width,height). Do not
    //   hard-code live pipeline instance names when resolving the RTT tree.
    //
    // R03 / PTC-30 DepthLinear formula (numerical oracle; written back by R06):
    //   Quantity is meters of distance_to_image_plane, already linearized under
    //   reverseDepth=true. Do not invert reversed-Z again. The current API does
    //   not expose reverseDepth=false; no false comparison was performed.
    //   Raw miss/sky/clear sentinel: DepthLinear == far (exact on this path;
    //   implementations may use z >= far - 1e-3). Not 0.0, not +inf, not NaN.
    //   Lab conversion, default depth_clipping_behavior="none" (align with RTX;
    //   never default-rewrite miss to 0.0 unless the user set "zero"):
    //     miss -> +inf if "none"; 0.0 if "zero"; far if "max"; else z.
    //   A.2 distance_to_camera remains unverified.
    //
    // R04 / PTC-31 and R05 / PTC-32 lifecycle boundaries (R06 write-back):
    //   A.19 is closed: foreground, unfocused-not-minimized, and minimized
    //   offscreen Color+Depth readbacks are Success and non-black; Depth matches
    //   the foreground buffer. Capture does not depend on swapchain present.
    //   A.6 is feasible (console-mode + real DX12, window_handle=0,
    //   swapchain=null, is_null_rhi=false) but windowless sessions must be
    //   process-isolated: windowless Close is not a clean destructor (the
    //   process may exit 0xC0000005 after results are written). A single rc=0
    //   is not a no-leak proof. Phase 1 still defaults to headless=False and
    //   does not open O3DERendererCfg.headless=True. CanCapture() is only
    //   !IsNullRHI() and does not close A.6 by itself.
    //   Same-process Close() followed by Create() is known to crash
    //   (0xC0000005) and is forbidden. New sessions require a new process.
    //   N02 resource-release assertion gap remains open.
    //   Always resolve the live RTT tree; do not treat 1920x1080,
    //   WindowContextAttachment_*, MainPipeline_-10, or a single run's
    //   IsaacLabOffscreen_1 as a stable contract.
    //   TraceShutdown is off by default; set ISAACLAB_O3DE_SHUTDOWN_TRACE to
    //   a writable file path to append diagnostics. Do not hard-code an
    //   author evidence directory.
    //

    bool NativeHost::DumpLivePassTree(AZStd::string& result, AZStd::string& error) const
    {
        if (!m_open)
        {
            error = "native host is not open";
            return false;
        }
        if (m_tickCount < 1)
        {
            error = "DumpLivePassTree requires at least one successful Tick after the pipeline has compiled";
            return false;
        }

        auto viewport = ResolveDefaultViewport();
        auto scene = ResolveDefaultRenderScene();
        if (!scene)
        {
            error = "default render scene is unavailable (no viewport scene and no AzFramework Main Atom scene)";
            return false;
        }
        if (scene->GetRenderPipelines().empty())
        {
            error = "render scene has no live render pipelines";
            return false;
        }

        auto window = viewport ? viewport->GetWindowContext() : nullptr;
        auto swapchain = window ? window->GetSwapChain() : nullptr;
        const AZ::RHI::SwapChainDimensions* swapchainDims = nullptr;
        AZ::RHI::SwapChainDimensions swapchainStorage{};
        if (swapchain)
        {
            swapchainStorage = swapchain->GetDescriptor().m_dimensions;
            swapchainDims = &swapchainStorage;
        }

        AZStd::vector<AZStd::string> candidates;
        AZStd::vector<AZStd::string> clearEvents;

        rapidjson::StringBuffer buffer;
        rapidjson::Writer<rapidjson::StringBuffer> w(buffer);
        w.StartObject();
        w.Key("api"); w.String("dump_live_pass_tree");
        w.Key("task"); w.String("R00/PTC-26");
        w.Key("pid"); w.Uint(GetCurrentProcessId());
        w.Key("tick_count"); w.Uint(m_tickCount);
        w.Key("level_requested"); w.Bool(m_levelRequested);
        w.Key("scene_ready"); w.Bool(m_sceneReady.load());
        w.Key("scene_generation"); w.Uint(m_assignedGeneration.load());
        w.Key("hwnd"); w.Uint64(reinterpret_cast<std::uintptr_t>(WindowHandle()));
        w.Key("create_window_requested"); w.Bool(m_createWindowRequested);
        w.Key("default_viewport_available"); w.Bool(viewport != nullptr);
        w.Key("can_capture"); w.Bool(CanCapture());
        w.Key("is_null_rhi"); w.Bool(AZ::RHI::IsNullRHI());
        WriteApplicationType(w);
        if (viewport)
        {
            const auto viewportSize = viewport->GetViewportSize();
            w.Key("viewport_id"); w.Int(viewport->GetId());
            w.Key("viewport_width"); w.Uint(viewportSize.m_width);
            w.Key("viewport_height"); w.Uint(viewportSize.m_height);
        }
        else
        {
            w.Key("viewport_id"); w.Null();
            w.Key("viewport_width"); w.Null();
            w.Key("viewport_height"); w.Null();
        }
        w.Key("scene_name"); w.String(SafeCStr(scene->GetName().GetCStr()));
        w.Key("rhi");
        if (AZ::RHI::Factory::IsReady()) { w.String(SafeCStr(AZ::RHI::Factory::Get().GetName().GetCStr())); }
        else { w.Null(); }

        w.Key("swapchain");
        if (swapchainDims)
        {
            w.StartObject();
            w.Key("width"); w.Uint(swapchainDims->m_imageWidth);
            w.Key("height"); w.Uint(swapchainDims->m_imageHeight);
            w.Key("format"); w.String(SafeFormatName(swapchainDims->m_imageFormat));
            w.Key("image_count"); w.Uint(swapchainDims->m_imageCount);
            w.Key("vsync_interval"); w.Uint(swapchain->GetDescriptor().m_verticalSyncInterval);
            w.EndObject();
        }
        else
        {
            w.Null();
        }

        AZ::RPI::RenderPipelinePtr currentPipeline = viewport ? viewport->GetCurrentPipeline() : nullptr;
        w.Key("current_pipeline_id");
        WriteNullOrString(w, currentPipeline ? currentPipeline->GetId().GetCStr() : nullptr);

        w.Key("pipelines");
        w.StartArray();
        bool anyCompiledAttachment = false;
        for (const auto& pipeline : scene->GetRenderPipelines())
        {
            if (!pipeline)
            {
                continue;
            }
            w.StartObject();
            w.Key("id"); w.String(SafeCStr(pipeline->GetId().GetCStr()));
            const auto& desc = pipeline->GetDescriptor();
            w.Key("name"); w.String(desc.m_name.c_str());
            w.Key("root_pass_template"); w.String(desc.m_rootPassTemplate.c_str());
            w.Key("main_view_tag"); w.String(desc.m_mainViewTagName.c_str());
            w.Key("default_aa_method"); w.String(desc.m_defaultAAMethod.c_str());
            w.Key("window_handle"); w.Uint64(reinterpret_cast<std::uintptr_t>(pipeline->GetWindowHandle()));
            w.Key("is_current_viewport_pipeline"); w.Bool(pipeline.get() == currentPipeline.get());
            const auto& settings = pipeline->GetRenderSettings();
            w.Key("pipeline_render_settings");
            w.StartObject();
            w.Key("width"); w.Uint(settings.m_size.m_width);
            w.Key("height"); w.Uint(settings.m_size.m_height);
            w.Key("format"); w.String(SafeFormatName(settings.m_format));
            w.Key("sample_count"); w.Uint(settings.m_multisampleState.m_samples);
            w.EndObject();

            auto root = pipeline->GetRootPass();
            w.Key("root_pass_type");
            WriteNullOrString(w, root ? root->RTTI_GetTypeName() : nullptr);
            w.Key("root_pass_name");
            WriteNullOrString(w, root ? root->GetName().GetCStr() : nullptr);
            w.Key("root_pass_path");
            WriteNullOrString(w, root ? root->GetPathName().GetCStr() : nullptr);
            if (root)
            {
                for (const auto& binding : root->GetAttachmentBindings())
                {
                    const auto attachment = binding.GetAttachment();
                    if (attachment && attachment->m_descriptor.m_type == AZ::RHI::AttachmentType::Image &&
                        attachment->m_descriptor.m_image.m_size.m_width > 0 &&
                        attachment->m_descriptor.m_image.m_size.m_height > 0)
                    {
                        anyCompiledAttachment = true;
                        break;
                    }
                }
            }
            w.Key("tree");
            WritePassTree(w, root.get(), swapchainDims, candidates, clearEvents);
            w.EndObject();
        }
        w.EndArray();

        if (!anyCompiledAttachment)
        {
            error = "live pipelines have no compiled image attachments with non-zero size; pipeline may not have executed yet";
            return false;
        }

        w.Key("candidate_slots");
        w.StartArray();
        for (const auto& line : candidates)
        {
            w.String(line.c_str());
        }
        w.EndArray();
        w.Key("color_clear_events");
        w.StartArray();
        for (const auto& line : clearEvents)
        {
            w.String(line.c_str());
        }
        w.EndArray();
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


    namespace
    {
        AZStd::vector<AZStd::string> HierarchyFromPath(const AZ::Name& pathName)
        {
            AZStd::vector<AZStd::string> hierarchy;
            const AZStd::string path(pathName.GetCStr() ? pathName.GetCStr() : "");
            AZStd::string token;
            for (size_t i = 0; i <= path.size(); ++i)
            {
                if (i == path.size() || path[i] == '.')
                {
                    if (!token.empty())
                    {
                        hierarchy.push_back(token);
                        token.clear();
                    }
                }
                else
                {
                    token.push_back(path[i]);
                }
            }
            return hierarchy;
        }

        const AZ::RPI::Pass* FindPassWithSlot(
            const AZ::RPI::Pass* pass, const char* slotName, const AZ::RPI::PassAttachmentBinding** outBinding)
        {
            if (!pass)
            {
                return nullptr;
            }
            for (const auto& binding : pass->GetAttachmentBindings())
            {
                if (binding.m_name == AZ::Name(slotName) && binding.GetAttachment())
                {
                    if (outBinding)
                    {
                        *outBinding = &binding;
                    }
                    return pass;
                }
            }
            if (const auto* parent = azrtti_cast<const AZ::RPI::ParentPass*>(pass))
            {
                for (const auto& child : parent->GetChildren())
                {
                    if (const AZ::RPI::Pass* found = FindPassWithSlot(child.get(), slotName, outBinding))
                    {
                        return found;
                    }
                }
            }
            return nullptr;
        }

        const char* ReadbackStateName(AZ::RPI::AttachmentReadback::ReadbackState state)
        {
            switch (state)
            {
            case AZ::RPI::AttachmentReadback::ReadbackState::Uninitialized: return "Uninitialized";
            case AZ::RPI::AttachmentReadback::ReadbackState::Idle: return "Idle";
            case AZ::RPI::AttachmentReadback::ReadbackState::AttachmentSet: return "AttachmentSet";
            case AZ::RPI::AttachmentReadback::ReadbackState::Reading: return "Reading";
            case AZ::RPI::AttachmentReadback::ReadbackState::Success: return "Success";
            case AZ::RPI::AttachmentReadback::ReadbackState::Failed: return "Failed";
            default: return "Unknown";
            }
        }

        std::uint32_t ChannelCountFromFormat(AZ::RHI::Format format, NativeHost::OffscreenAov aov)
        {
            switch (format)
            {
            case AZ::RHI::Format::R8G8B8A8_UNORM:
            case AZ::RHI::Format::R8G8B8A8_UNORM_SRGB:
            case AZ::RHI::Format::B8G8R8A8_UNORM:
            case AZ::RHI::Format::B8G8R8A8_UNORM_SRGB:
                return 4;
            case AZ::RHI::Format::R32_FLOAT:
            case AZ::RHI::Format::R32_UINT:
            case AZ::RHI::Format::R32_SINT:
            case AZ::RHI::Format::R16_FLOAT:
            case AZ::RHI::Format::R8_UNORM:
                return 1;
            default:
                return aov == NativeHost::OffscreenAov::Color ? 4u : 1u;
            }
        }
    }

    namespace
    {
        constexpr const char* IsaacLabPassTemplateMapping = "Passes/IsaacLabBridge/AutoLoadPassTemplates.azasset";

        // NativeHost deliberately removes the IsaacLabBridge gem from the settings
        // registry so IsaacLabBridgeSystemComponent does not start its TCP listener.
        // PassTemplatesAutoLoader therefore never sees Passes/IsaacLabBridge/AutoLoadPassTemplates.azasset.
        // Without this load, CreateRenderPipeline(IsaacLabOffscreenRT) leaves m_rootPass
        // null and Release InitializeRenderPipeline dereferences it (HOST4 AV at
        // Atom_RPI.Public+0x144438).
        bool EnsureIsaacLabPassTemplatesLoaded(AZStd::string& error)
        {
            static bool s_attempted = false;
            static bool s_ok = false;
            if (s_attempted)
            {
                if (!s_ok)
                {
                    error = "IsaacLab pass templates failed to load earlier in this host process";
                }
                return s_ok;
            }
            s_attempted = true;
            auto* passSystem = AZ::RPI::PassSystemInterface::Get();
            if (!passSystem)
            {
                error = "PassSystem is unavailable; cannot load IsaacLab pass templates";
                return false;
            }
            // NativeHost does not load the IsaacLabBridge gem, so this PassClass
            // must be registered here. Otherwise CreateRenderPipeline would fail
            // to instantiate IsaacLabOffscreenRTPass and leave an empty root pass.
            passSystem->AddPassCreator(
                AZ::Name("IsaacLabOffscreenRTPass"),
                &IsaacLabOffscreenRTPass::Create);
            if (!passSystem->LoadPassTemplateMappings(IsaacLabPassTemplateMapping))
            {
                error = AZStd::string::format(
                    "failed to load pass template mappings from %s", IsaacLabPassTemplateMapping);
                return false;
            }
            s_ok = true;
            return true;
        }
    }


    bool NativeHost::SetApplicationMultisampleSamples(std::uint32_t samples, AZStd::string& error)
    {
        error.clear();
        if (!(samples == 1u || samples == 2u || samples == 4u || samples == 8u))
        {
            error = AZStd::string::format(
                "multisample_samples must be 1, 2, 4, or 8; got %u", samples);
            return false;
        }
        auto* rpi = AZ::RPI::RPISystemInterface::Get();
        if (rpi == nullptr)
        {
            error = "RPISystemInterface is unavailable; cannot set application multisample state";
            return false;
        }
        m_multisampleSamples = samples;
        const AZ::RHI::MultisampleState state(static_cast<uint16_t>(samples), 0);
        rpi->SetApplicationMultisampleState(state);
        AZ_Printf(
            "NativeHost",
            "SetApplicationMultisampleState samples=%u (supervariant=%s; rewrites all scene pipelines)\n",
            samples,
            samples == 1u ? "NoMSAA" : "MSAA");
        return true;
    }

    bool NativeHost::CreateOffscreenView(std::int32_t viewId, const OffscreenDesc& desc, AZStd::string& error)
    {
        if (!m_open)
        {
            error = "native host is not open";
            return false;
        }
        if (viewId <= 0)
        {
            error = "view_id must be a positive integer";
            return false;
        }
        if (desc.width <= 0 || desc.height <= 0)
        {
            error = "offscreen view width and height must be positive";
            return false;
        }
        {
            AZStd::scoped_lock lock(m_offscreenMutex);
            if (m_offscreenViews.find(viewId) != m_offscreenViews.end())
            {
                error = "offscreen view already exists";
                return false;
            }
        }

        auto viewport = ResolveDefaultViewport();
        auto scene = ResolveDefaultRenderScene();
        if (!scene)
        {
            error = "default render scene is unavailable (no viewport scene and no AzFramework Main Atom scene)";
            return false;
        }

        const AZStd::string templateName = desc.pipelineTemplate.empty()
            ? AZStd::string("MainPipelineRenderToTexture")
            : desc.pipelineTemplate;
        const AZStd::string pipelineName = AZStd::string::format("IsaacLabOffscreen_%d", viewId);

        AZ::RPI::RenderPipelineDescriptor pipelineDesc;
        pipelineDesc.m_name = pipelineName;
        pipelineDesc.m_rootPassTemplate = templateName;
        pipelineDesc.m_mainViewTagName = "MainCamera";
        if (!EnsureIsaacLabPassTemplatesLoaded(error))
        {
            return false;
        }

        // Keep AAMethod=MSAA (do NOT use SMAA_1X — DEVICELOST_CLOSE). Sample count comes from
        // application-level SetApplicationMultisampleState (default 1; allow 1/2/4/8) so the
        // NoMSAA/MSAA supervariant and every scene pipeline (window + offscreen) stay consistent.
        pipelineDesc.m_defaultAAMethod = "MSAA";
        {
            AZStd::string msaaError;
            if (!SetApplicationMultisampleSamples(m_multisampleSamples, msaaError))
            {
                error = msaaError;
                return false;
            }
            if (auto* rpi = AZ::RPI::RPISystemInterface::Get())
            {
                pipelineDesc.m_renderSettings.m_multisampleState = rpi->GetApplicationMultisampleState();
            }
            else
            {
                pipelineDesc.m_renderSettings.m_multisampleState =
                    AZ::RHI::MultisampleState(static_cast<uint16_t>(m_multisampleSamples), 0);
            }
        }
        AZ_Printf(
            "NativeHost",
            "OFFSCREEN_MSAA_SAMPLES_CFG: offscreen MultisampleState samples=%u (AAMethod=MSAA; app-level)\n",
            m_multisampleSamples);
        pipelineDesc.m_renderSettings.m_size.m_width = static_cast<uint32_t>(desc.width);
        pipelineDesc.m_renderSettings.m_size.m_height = static_cast<uint32_t>(desc.height);
        pipelineDesc.m_renderSettings.m_format = AZ::RHI::Format::R8G8B8A8_UNORM;

        AZ::RPI::RenderPipelinePtr pipeline = AZ::RPI::RenderPipeline::CreateRenderPipeline(pipelineDesc);
        if (!pipeline || !pipeline->GetRootPass())
        {
            error = "failed to create offscreen render pipeline from template " + templateName;
            return false;
        }
        if (pipeline->GetWindowHandle() != nullptr)
        {
            if (auto* scenePtr = pipeline->GetScene())
            {
                scenePtr->RemoveRenderPipeline(pipeline->GetId());
            }
            error = "offscreen pipeline unexpectedly bound a window swapchain";
            return false;
        }

        auto* rootPass = pipeline->GetRootPass().get();
        if (auto* isaacOffscreen = azrtti_cast<IsaacLabOffscreenRTPass*>(rootPass))
        {
            isaacOffscreen->ResizeOutput(static_cast<uint32_t>(desc.width), static_cast<uint32_t>(desc.height));
        }
        else if (auto* renderToTexture = azrtti_cast<AZ::RPI::RenderToTexturePass*>(rootPass))
        {
            renderToTexture->ResizeOutput(static_cast<uint32_t>(desc.width), static_cast<uint32_t>(desc.height));
        }
        else
        {
            error = "root pass is not IsaacLabOffscreenRTPass or RenderToTexturePass";
            return false;
        }

        scene->AddRenderPipeline(pipeline);

        auto view = AZ::RPI::View::CreateView(
            AZ::Name(AZStd::string::format("IsaacLabOffscreenCamera_%d", viewId)),
            AZ::RPI::View::UsageCamera);
        if (!view)
        {
            scene->RemoveRenderPipeline(pipeline->GetId());
            error = "failed to create offscreen view";
            return false;
        }
        if (viewport)
        {
            if (auto defaultView = viewport->GetDefaultView())
            {
                view->SetWorldToViewMatrix(defaultView->GetWorldToViewMatrix());
                view->SetViewToClipMatrix(defaultView->GetViewToClipMatrix());
            }
        }
        pipeline->SetDefaultView(view);

        auto state = AZStd::make_shared<OffscreenViewState>();
        state->viewId = viewId;
        state->width = desc.width;
        state->height = desc.height;
        state->pipelineTemplate = templateName;
        state->pipelineName = pipeline->GetId().GetCStr() ? pipeline->GetId().GetCStr() : pipelineName.c_str();
        state->pipeline = pipeline;
        state->view = view;

        AZStd::scoped_lock lock(m_offscreenMutex);
        m_offscreenViews.emplace(viewId, AZStd::move(state));
        return true;
    }

    bool NativeHost::CreateOffscreenTiledView(std::int32_t viewId, const OffscreenTiledDesc& desc, AZStd::string& error)
    {
        if (!m_open)
        {
            error = "native host is not open";
            return false;
        }
        if (viewId <= 0)
        {
            error = "view_id must be a positive integer";
            return false;
        }
        if (desc.tileWidth <= 0 || desc.tileHeight <= 0)
        {
            error = "tiled offscreen tile width and height must be positive";
            return false;
        }
        if (desc.tileCount == 0)
        {
            error = "tiled offscreen tile_count must be positive";
            return false;
        }

        std::uint32_t cols = desc.cols;
        std::uint32_t rows = desc.rows;
        if (cols == 0)
        {
            cols = static_cast<std::uint32_t>(std::ceil(std::sqrt(static_cast<double>(desc.tileCount))));
        }
        if (rows == 0)
        {
            rows = static_cast<std::uint32_t>(
                std::ceil(static_cast<double>(desc.tileCount) / static_cast<double>(cols)));
        }
        if (cols == 0 || rows == 0)
        {
            error = "tiled offscreen cols/rows must be positive";
            return false;
        }
        if (cols * rows < desc.tileCount)
        {
            error = "tiled offscreen cols*rows is smaller than tile_count";
            return false;
        }

        const std::int32_t atlasWidth = static_cast<std::int32_t>(cols) * desc.tileWidth;
        const std::int32_t atlasHeight = static_cast<std::int32_t>(rows) * desc.tileHeight;
        OffscreenDesc atlasDesc;
        atlasDesc.width = atlasWidth;
        atlasDesc.height = atlasHeight;
        atlasDesc.pipelineTemplate = desc.pipelineTemplate.empty()
            ? AZStd::string("IsaacLabOffscreenRT")
            : desc.pipelineTemplate;

        if (!CreateOffscreenView(viewId, atlasDesc, error))
        {
            return false;
        }

        AZStd::shared_ptr<OffscreenViewState> state;
        {
            AZStd::scoped_lock lock(m_offscreenMutex);
            auto it = m_offscreenViews.find(viewId);
            if (it == m_offscreenViews.end() || !it->second)
            {
                error = "tiled offscreen view missing after CreateOffscreenView";
                return false;
            }
            state = it->second;
        }

        state->tiled = true;
        state->tileWidth = desc.tileWidth;
        state->tileHeight = desc.tileHeight;
        state->tileCount = desc.tileCount;
        state->tileCols = cols;
        state->tileRows = rows;
        state->tileViews.clear();
        state->tileViews.reserve(desc.tileCount);

        // Every atlas cell gets its own View. Do not reuse the pipeline default
        // View as tile 0: that View can be overwritten by viewport/camera sync,
        // which then poisons cull + View SRG for the whole atlas when any tile
        // pose diverges (phase-1 swap_elev / yaw / pitch leak).
        for (std::uint32_t tile = 0; tile < desc.tileCount; ++tile)
        {
            auto tileView = AZ::RPI::View::CreateView(
                AZ::Name(AZStd::string::format("IsaacLabOffscreenTile_%d_%u", viewId, tile)),
                AZ::RPI::View::UsageCamera);
            if (!tileView)
            {
                AZStd::string destroyError;
                DestroyOffscreenView(viewId, destroyError);
                error = "failed to create tiled offscreen tile View";
                return false;
            }
            if (state->view)
            {
                tileView->SetWorldToViewMatrix(state->view->GetWorldToViewMatrix());
                tileView->SetViewToClipMatrix(state->view->GetViewToClipMatrix());
            }
            // Tile index is the environment index. Empty atlas cells are not given a View.
            tileView->SetIsaacLabEnvironmentId(tile);
            state->tileViews.push_back(tileView);
        }

        AZ::RPI::TiledAtlasEntry entry;
        entry.m_pipelineName = state->pipeline ? state->pipeline->GetId() : AZ::Name(state->pipelineName.c_str());
        entry.m_pipeline = state->pipeline.get();
        entry.m_tileCount = desc.tileCount;
        entry.m_cols = cols;
        entry.m_rows = rows;
        entry.m_tileWidth = static_cast<std::uint32_t>(desc.tileWidth);
        entry.m_tileHeight = static_cast<std::uint32_t>(desc.tileHeight);
        entry.m_tileViews = state->tileViews;
        AZ::RPI::TiledAtlasRegistry::Instance().Register(AZStd::move(entry));

        AZ_Printf(
            "NativeHost",
            "CreateOffscreenTiledView view_id=%d atlas=%dx%d tiles=%u grid=%ux%u tile=%dx%d pipeline=%s\n",
            viewId,
            atlasWidth,
            atlasHeight,
            desc.tileCount,
            cols,
            rows,
            desc.tileWidth,
            desc.tileHeight,
            state->pipelineName.c_str());
        return true;
    }

    bool NativeHost::SetOffscreenCameraPose(
        std::int32_t viewId,
        const float posXyz[3],
        const float quatXyzw[4],
        OffscreenCameraPoseInfo& info,
        AZStd::string& error)
    {
        info = OffscreenCameraPoseInfo{};
        if (!m_open)
        {
            error = "native host is not open";
            return false;
        }
        if (!posXyz || !quatXyzw)
        {
            error = "set_offscreen_camera_pose requires pos_xyz[3] and quat_xyzw[4]";
            return false;
        }
        for (int i = 0; i < 3; ++i)
        {
            if (!std::isfinite(posXyz[i]))
            {
                error = "camera position must be finite";
                return false;
            }
            info.inputPos[i] = posXyz[i];
        }
        for (int i = 0; i < 4; ++i)
        {
            if (!std::isfinite(quatXyzw[i]))
            {
                error = "camera quaternion must be finite";
                return false;
            }
            info.inputQuatXyzw[i] = quatXyzw[i];
        }
        const float quatNormSq =
            quatXyzw[0] * quatXyzw[0] + quatXyzw[1] * quatXyzw[1] +
            quatXyzw[2] * quatXyzw[2] + quatXyzw[3] * quatXyzw[3];
        if (std::fabs(quatNormSq - 1.0f) > QuatNormTolerance)
        {
            error = "camera quaternion is not unit length (xyzw, tolerance 1e-4)";
            return false;
        }

        AZStd::shared_ptr<OffscreenViewState> state;
        {
            AZStd::scoped_lock lock(m_offscreenMutex);
            auto it = m_offscreenViews.find(viewId);
            if (it == m_offscreenViews.end() || !it->second)
            {
                error = "offscreen view does not exist";
                return false;
            }
            if (it->second->destroying.load())
            {
                error = "offscreen view is being destroyed";
                return false;
            }
            state = it->second;
        }
        if (state->tiled)
        {
            error = "tiled offscreen view requires set_offscreen_tile_camera_pose";
            return false;
        }
        if (!state->view)
        {
            error = "offscreen view has no Atom View";
            return false;
        }

        // C2 / A.7: input is quat_w_world (Isaac Lab world camera convention:
        // +X forward, +Y left, +Z up), NOT OpenGL / USD -Z forward.
        //
        // Atom View::SetCameraTransform (View.cpp) expects a Z-up world camera
        // matrix whose identity "faces along the positive-Y axis and Z is up"
        // (local +X right, +Y forward, +Z up). It then multiplies RotX(+pi/2)
        // internally to go from that Z-up camera to the Y-up, look-(-Z) view matrix.
        // Callers must pass the Z-up camera transform, not a pre-converted view matrix.
        //
        // Fixed change-of-basis from Atom local to world-convention local:
        //   C = RotZ(-pi/2) = [[ 0, 1, 0],
        //                      [-1, 0, 0],
        //                      [ 0, 0, 1]]
        //   R_atom = R_world * C
        //   T_atom translation = p_world (same origin)
        // Identity quat_w_world therefore looks along world +X with +Z up, +Y left.
        const AZ::Quaternion quatWorld(
            quatXyzw[0], quatXyzw[1], quatXyzw[2], quatXyzw[3]);
        const AZ::Quaternion quatWorldN = quatWorld.GetNormalized();
        const AZ::Quaternion quatBasis = AZ::Quaternion::CreateRotationZ(-AZ::Constants::HalfPi);
        const AZ::Quaternion quatAtom = (quatWorldN * quatBasis).GetNormalized();
        const AZ::Vector3 translation(posXyz[0], posXyz[1], posXyz[2]);
        const AZ::Transform cameraTm =
            AZ::Transform::CreateFromQuaternionAndTranslation(quatAtom, translation).GetOrthogonalized();
        const AZ::Matrix3x4 cameraTransform = AZ::Matrix3x4::CreateFromTransform(cameraTm);
        state->view->SetCameraTransform(cameraTransform);

        const AZ::Matrix3x4 zUpToYUp = AZ::Matrix3x4::CreateRotationX(AZ::Constants::HalfPi);
        const AZ::Matrix3x4 yUpWorld = cameraTransform * zUpToYUp;
        float viewToWorldRaw[16] = {
            1, 0, 0, 0,
            0, 1, 0, 0,
            0, 0, 1, 0,
            0, 0, 0, 1
        };
        yUpWorld.StoreToRowMajorFloat12(viewToWorldRaw);
        const AZ::Matrix4x4 viewToWorld = AZ::Matrix4x4::CreateFromRowMajorFloat16(viewToWorldRaw);
        const AZ::Matrix4x4 worldToView = viewToWorld.GetInverseFast();

        info.basisQuatXyzw[0] = quatBasis.GetX();
        info.basisQuatXyzw[1] = quatBasis.GetY();
        info.basisQuatXyzw[2] = quatBasis.GetZ();
        info.basisQuatXyzw[3] = quatBasis.GetW();
        info.appliedQuatXyzw[0] = quatAtom.GetX();
        info.appliedQuatXyzw[1] = quatAtom.GetY();
        info.appliedQuatXyzw[2] = quatAtom.GetZ();
        info.appliedQuatXyzw[3] = quatAtom.GetW();
        const AZ::Matrix3x3 rot = AZ::Matrix3x3::CreateFromQuaternion(quatAtom);
        for (int r = 0; r < 3; ++r)
        {
            for (int c = 0; c < 3; ++c)
            {
                info.appliedRotation3x3[r * 3 + c] = rot.GetElement(r, c);
            }
        }
        cameraTransform.StoreToRowMajorFloat12(info.atomCameraTransform3x4);
        for (int r = 0; r < 4; ++r)
        {
            for (int c = 0; c < 4; ++c)
            {
                info.viewToWorld[r * 4 + c] = viewToWorld.GetElement(r, c);
                info.worldToView[r * 4 + c] = worldToView.GetElement(r, c);
            }
        }

        // Prefer the matrices actually stored on the View after SetCameraTransform.
        const AZ::Matrix4x4 viewToWorldLive = state->view->GetViewToWorldMatrix();
        const AZ::Matrix4x4 worldToViewLive = state->view->GetWorldToViewMatrix();
        for (int r = 0; r < 4; ++r)
        {
            for (int c = 0; c < 4; ++c)
            {
                info.viewToWorld[r * 4 + c] = viewToWorldLive.GetElement(r, c);
                info.worldToView[r * 4 + c] = worldToViewLive.GetElement(r, c);
            }
        }

        AZ_Printf(
            "IsaacLabBridge",
            "R02 set_offscreen_camera_pose view_id=%d convention=world quat_w_world="
            "(%.6f, %.6f, %.6f, %.6f) pos=(%.6f, %.6f, %.6f) "
            "atom_basis=RotZ(-pi/2) quat_xyzw=(%.6f, %.6f, %.6f, %.6f) "
            "applied_quat_xyzw=(%.6f, %.6f, %.6f, %.6f) "
            "R_atom=R_world*RotZ(-pi/2) (Atom identity: +Y forward, +Z up, +X right; "
            "Lab world camera identity: +X forward, +Z up, +Y left). "
            "Input is NOT treated as OpenGL/USD -Z forward.\n",
            viewId,
            info.inputQuatXyzw[0], info.inputQuatXyzw[1], info.inputQuatXyzw[2], info.inputQuatXyzw[3],
            info.inputPos[0], info.inputPos[1], info.inputPos[2],
            info.basisQuatXyzw[0], info.basisQuatXyzw[1], info.basisQuatXyzw[2], info.basisQuatXyzw[3],
            info.appliedQuatXyzw[0], info.appliedQuatXyzw[1], info.appliedQuatXyzw[2], info.appliedQuatXyzw[3]);
        return true;
    }

    bool NativeHost::SetOffscreenCameraProjection(
        std::int32_t viewId,
        float fx, float fy, float cx, float cy,
        float nearZ, float farZ,
        std::int32_t width, std::int32_t height,
        OffscreenCameraProjectionInfo& info,
        AZStd::string& error)
    {
        info = OffscreenCameraProjectionInfo{};
        if (!m_open)
        {
            error = "native host is not open";
            return false;
        }
        if (!(std::isfinite(fx) && fx > 0.0f && std::isfinite(fy) && fy > 0.0f &&
              std::isfinite(cx) && std::isfinite(cy) &&
              std::isfinite(nearZ) && std::isfinite(farZ) && nearZ > 0.0f && farZ > nearZ))
        {
            error = "projection requires finite fx,fy>0, finite cx,cy, and 0<near<far";
            return false;
        }
        if (width <= 0 || height <= 0)
        {
            error = "projection width and height must be positive";
            return false;
        }

        AZStd::shared_ptr<OffscreenViewState> state;
        {
            AZStd::scoped_lock lock(m_offscreenMutex);
            auto it = m_offscreenViews.find(viewId);
            if (it == m_offscreenViews.end() || !it->second)
            {
                error = "offscreen view does not exist";
                return false;
            }
            if (it->second->destroying.load())
            {
                error = "offscreen view is being destroyed";
                return false;
            }
            state = it->second;
        }
        if (state->tiled)
        {
            error = "tiled offscreen view requires set_offscreen_tile_camera_projection "
                    "(width/height must be the tile size, not the atlas)";
            return false;
        }
        if (!state->view)
        {
            error = "offscreen view has no Atom View";
            return false;
        }
        if (width != state->width || height != state->height)
        {
            error = AZStd::string::format(
                "projection width/height %dx%d does not match offscreen view %dx%d",
                width, height, state->width, state->height);
            return false;
        }

        // Image convention: u right, v down. Atom view space after SetCameraTransform:
        // x right, y up, negative z forward (View.cpp / MakePerspectiveFovMatrixRH).
        //   u = fx * (x / -z) + cx
        //   v = fy * (-y / -z) + cy
        // Frustum planes at the near plane (view z = -near):
        const float left = nearZ * (0.0f - cx) / fx;
        const float right = nearZ * (static_cast<float>(width) - cx) / fx;
        const float bottom = nearZ * (cy - static_cast<float>(height)) / fy;
        const float top = nearZ * (cy - 0.0f) / fy;
        if (!(right > left && top > bottom))
        {
            error = "computed view frustum is degenerate (check fx,fy,cx,cy,width,height)";
            return false;
        }

        const bool squarePixels = std::fabs(fx - fy) <= 1.0e-4f * (std::fabs(fx) + std::fabs(fy) + 1.0f);
        const bool centeredPrincipal =
            std::fabs(cx - 0.5f * static_cast<float>(width)) <= 0.5f &&
            std::fabs(cy - 0.5f * static_cast<float>(height)) <= 0.5f;
        const bool usedCustomFrustum = !squarePixels || !centeredPrincipal;

        AZ::Matrix4x4 viewToClip = AZ::Matrix4x4::CreateIdentity();
        // CameraComponentController always builds reverse-Z RH projection matrices.
        if (!AZ::MakeFrustumMatrixRH(viewToClip, left, right, bottom, top, nearZ, farZ, true))
        {
            error = "MakeFrustumMatrixRH failed; custom projection is fail-closed";
            return false;
        }
        state->view->SetViewToClipMatrix(viewToClip);

        info.fx = fx;
        info.fy = fy;
        info.cx = cx;
        info.cy = cy;
        info.nearZ = nearZ;
        info.farZ = farZ;
        info.width = width;
        info.height = height;
        info.reverseDepth = true;
        info.squarePixels = squarePixels;
        info.centeredPrincipal = centeredPrincipal;
        info.usedCustomFrustum = usedCustomFrustum;
        info.left = left;
        info.right = right;
        info.bottom = bottom;
        info.top = top;
        const AZ::Matrix4x4 viewToClipLive = state->view->GetViewToClipMatrix();
        const AZ::Matrix4x4 worldToClipLive = state->view->GetWorldToClipMatrix();
        for (int r = 0; r < 4; ++r)
        {
            for (int c = 0; c < 4; ++c)
            {
                info.viewToClip[r * 4 + c] = viewToClipLive.GetElement(r, c);
                info.worldToClip[r * 4 + c] = worldToClipLive.GetElement(r, c);
            }
        }

        AZ_Printf(
            "IsaacLabBridge",
            "R02 set_offscreen_camera_projection view_id=%d fx=%.6f fy=%.6f cx=%.6f cy=%.6f "
            "near=%.6f far=%.6f width=%d height=%d reverseDepth=1 square_pixels=%d "
            "centered_principal=%d custom_frustum=%d frustum(l,r,b,t)=(%.6f, %.6f, %.6f, %.6f) "
            "via View::SetViewToClipMatrix + MakeFrustumMatrixRH.\n",
            viewId, fx, fy, cx, cy, nearZ, farZ, width, height,
            squarePixels ? 1 : 0, centeredPrincipal ? 1 : 0, usedCustomFrustum ? 1 : 0,
            left, right, bottom, top);
        return true;
    }

    bool NativeHost::SetOffscreenTileCameraPose(
        std::int32_t viewId,
        std::uint32_t tileIndex,
        const float posXyz[3],
        const float quatXyzw[4],
        OffscreenCameraPoseInfo& info,
        AZStd::string& error)
    {
        info = OffscreenCameraPoseInfo{};
        if (!m_open)
        {
            error = "native host is not open";
            return false;
        }
        if (!posXyz || !quatXyzw)
        {
            error = "set_offscreen_tile_camera_pose requires pos_xyz[3] and quat_xyzw[4]";
            return false;
        }
        for (int i = 0; i < 3; ++i)
        {
            if (!std::isfinite(posXyz[i]))
            {
                error = "camera position must be finite";
                return false;
            }
            info.inputPos[i] = posXyz[i];
        }
        for (int i = 0; i < 4; ++i)
        {
            if (!std::isfinite(quatXyzw[i]))
            {
                error = "camera quaternion must be finite";
                return false;
            }
            info.inputQuatXyzw[i] = quatXyzw[i];
        }
        const float quatNormSq =
            quatXyzw[0] * quatXyzw[0] + quatXyzw[1] * quatXyzw[1] +
            quatXyzw[2] * quatXyzw[2] + quatXyzw[3] * quatXyzw[3];
        if (std::fabs(quatNormSq - 1.0f) > QuatNormTolerance)
        {
            error = "camera quaternion is not unit length (xyzw, tolerance 1e-4)";
            return false;
        }

        AZStd::shared_ptr<OffscreenViewState> state;
        {
            AZStd::scoped_lock lock(m_offscreenMutex);
            auto it = m_offscreenViews.find(viewId);
            if (it == m_offscreenViews.end() || !it->second)
            {
                error = "offscreen view does not exist";
                return false;
            }
            if (it->second->destroying.load())
            {
                error = "offscreen view is being destroyed";
                return false;
            }
            state = it->second;
        }
        if (!state->tiled)
        {
            error = "set_offscreen_tile_camera_pose requires a tiled offscreen view";
            return false;
        }
        if (tileIndex >= state->tileCount || tileIndex >= state->tileViews.size() || !state->tileViews[tileIndex])
        {
            error = AZStd::string::format(
                "tile_index %u out of range for tiled view (tile_count=%u)",
                tileIndex,
                state->tileCount);
            return false;
        }

        AZ::RPI::ViewPtr view = state->tileViews[tileIndex];
        const AZ::Quaternion quatWorld(quatXyzw[0], quatXyzw[1], quatXyzw[2], quatXyzw[3]);
        const AZ::Quaternion quatWorldN = quatWorld.GetNormalized();
        const AZ::Quaternion quatBasis = AZ::Quaternion::CreateRotationZ(-AZ::Constants::HalfPi);
        const AZ::Quaternion quatAtom = (quatWorldN * quatBasis).GetNormalized();
        const AZ::Vector3 translation(posXyz[0], posXyz[1], posXyz[2]);
        const AZ::Transform cameraTm =
            AZ::Transform::CreateFromQuaternionAndTranslation(quatAtom, translation).GetOrthogonalized();
        const AZ::Matrix3x4 cameraTransform = AZ::Matrix3x4::CreateFromTransform(cameraTm);
        view->SetCameraTransform(cameraTransform);
        // Do NOT call View::UpdateSrg here. Serial set_offscreen_camera_pose only updates
        // the current WorldToView; the frame's Scene::UpdateSrgs writes View SRG and then
        // copies current→previous. Calling UpdateSrg in this setter collapses previous=current
        // before the next frame UpdateSrgs, which zeros CameraMotionVector for every tile.
        // SkyBox/geometry bind the tile View SRG after that same frame UpdateSrgs.

        info.basisQuatXyzw[0] = quatBasis.GetX();
        info.basisQuatXyzw[1] = quatBasis.GetY();
        info.basisQuatXyzw[2] = quatBasis.GetZ();
        info.basisQuatXyzw[3] = quatBasis.GetW();
        info.appliedQuatXyzw[0] = quatAtom.GetX();
        info.appliedQuatXyzw[1] = quatAtom.GetY();
        info.appliedQuatXyzw[2] = quatAtom.GetZ();
        info.appliedQuatXyzw[3] = quatAtom.GetW();
        const AZ::Matrix3x3 rot = AZ::Matrix3x3::CreateFromQuaternion(quatAtom);
        for (int r = 0; r < 3; ++r)
        {
            for (int c = 0; c < 3; ++c)
            {
                info.appliedRotation3x3[r * 3 + c] = rot.GetElement(r, c);
            }
        }
        cameraTransform.StoreToRowMajorFloat12(info.atomCameraTransform3x4);
        const AZ::Matrix4x4 viewToWorldLive = view->GetViewToWorldMatrix();
        const AZ::Matrix4x4 worldToViewLive = view->GetWorldToViewMatrix();
        for (int r = 0; r < 4; ++r)
        {
            for (int c = 0; c < 4; ++c)
            {
                info.viewToWorld[r * 4 + c] = viewToWorldLive.GetElement(r, c);
                info.worldToView[r * 4 + c] = worldToViewLive.GetElement(r, c);
            }
        }
        return true;
    }

    bool NativeHost::SetOffscreenTileCameraProjection(
        std::int32_t viewId,
        std::uint32_t tileIndex,
        float fx,
        float fy,
        float cx,
        float cy,
        float nearZ,
        float farZ,
        std::int32_t width,
        std::int32_t height,
        OffscreenCameraProjectionInfo& info,
        AZStd::string& error)
    {
        info = OffscreenCameraProjectionInfo{};
        if (!m_open)
        {
            error = "native host is not open";
            return false;
        }
        if (!(std::isfinite(fx) && fx > 0.0f && std::isfinite(fy) && fy > 0.0f &&
              std::isfinite(cx) && std::isfinite(cy) &&
              std::isfinite(nearZ) && std::isfinite(farZ) && nearZ > 0.0f && farZ > nearZ))
        {
            error = "projection requires finite fx,fy>0, finite cx,cy, and 0<near<far";
            return false;
        }
        if (width <= 0 || height <= 0)
        {
            error = "projection width and height must be positive";
            return false;
        }

        AZStd::shared_ptr<OffscreenViewState> state;
        {
            AZStd::scoped_lock lock(m_offscreenMutex);
            auto it = m_offscreenViews.find(viewId);
            if (it == m_offscreenViews.end() || !it->second)
            {
                error = "offscreen view does not exist";
                return false;
            }
            if (it->second->destroying.load())
            {
                error = "offscreen view is being destroyed";
                return false;
            }
            state = it->second;
        }
        if (!state->tiled)
        {
            error = "set_offscreen_tile_camera_projection requires a tiled offscreen view";
            return false;
        }
        if (tileIndex >= state->tileCount || tileIndex >= state->tileViews.size() || !state->tileViews[tileIndex])
        {
            error = AZStd::string::format(
                "tile_index %u out of range for tiled view (tile_count=%u)",
                tileIndex,
                state->tileCount);
            return false;
        }
        if (width != state->tileWidth || height != state->tileHeight)
        {
            error = AZStd::string::format(
                "tiled projection width/height %dx%d does not match tile %dx%d (atlas is %dx%d)",
                width,
                height,
                state->tileWidth,
                state->tileHeight,
                state->width,
                state->height);
            return false;
        }

        AZ::RPI::ViewPtr view = state->tileViews[tileIndex];
        const float left = nearZ * (0.0f - cx) / fx;
        const float right = nearZ * (static_cast<float>(width) - cx) / fx;
        const float bottom = nearZ * (cy - static_cast<float>(height)) / fy;
        const float top = nearZ * (cy - 0.0f) / fy;
        if (!(right > left && top > bottom))
        {
            error = "computed view frustum is degenerate (check fx,fy,cx,cy,width,height)";
            return false;
        }

        const bool squarePixels = std::fabs(fx - fy) <= 1.0e-4f * (std::fabs(fx) + std::fabs(fy) + 1.0f);
        const bool centeredPrincipal =
            std::fabs(cx - 0.5f * static_cast<float>(width)) <= 0.5f &&
            std::fabs(cy - 0.5f * static_cast<float>(height)) <= 0.5f;
        const bool usedCustomFrustum = !squarePixels || !centeredPrincipal;

        AZ::Matrix4x4 viewToClip = AZ::Matrix4x4::CreateIdentity();
        if (!AZ::MakeFrustumMatrixRH(viewToClip, left, right, bottom, top, nearZ, farZ, true))
        {
            error = "MakeFrustumMatrixRH failed; custom projection is fail-closed";
            return false;
        }
        view->SetViewToClipMatrix(viewToClip);
        // Do NOT call View::UpdateSrg here (matches SetOffscreenCameraProjection and
        // SetOffscreenTileCameraPose). Scene::UpdateSrgs calls UpdateSrg once per frame;
        // calling it here queues an SRG compile with the pre-tick state and causes
        // DeviceShaderResourceGroupPool::QueueForCompile to drop the frame's later update.

        info.fx = fx;
        info.fy = fy;
        info.cx = cx;
        info.cy = cy;
        info.nearZ = nearZ;
        info.farZ = farZ;
        info.width = width;
        info.height = height;
        info.reverseDepth = true;
        info.squarePixels = squarePixels;
        info.centeredPrincipal = centeredPrincipal;
        info.usedCustomFrustum = usedCustomFrustum;
        info.left = left;
        info.right = right;
        info.bottom = bottom;
        info.top = top;
        const AZ::Matrix4x4 viewToClipLive = view->GetViewToClipMatrix();
        const AZ::Matrix4x4 worldToClipLive = view->GetWorldToClipMatrix();
        for (int r = 0; r < 4; ++r)
        {
            for (int c = 0; c < 4; ++c)
            {
                info.viewToClip[r * 4 + c] = viewToClipLive.GetElement(r, c);
                info.worldToClip[r * 4 + c] = worldToClipLive.GetElement(r, c);
            }
        }
        return true;
    }

    void NativeHost::EnsureOffscreenLifetimeLocked()
    {
        if (!m_offscreenLifetime)
        {
            m_offscreenLifetime = AZStd::make_shared<OffscreenLifetime>();
        }
    }

    void NativeHost::RecordHostThread()
    {
        EnsureCurrentThreadName(L"NativeHost Tick Thread");
        m_hostThreadId = static_cast<std::uint64_t>(::GetCurrentThreadId());
        m_hostThreadName = QueryCurrentThreadName();
        if (m_hostThreadName.empty())
        {
            m_hostThreadName = "NativeHost Tick Thread";
        }
    }

    void NativeHost::BeginOutstandingCallbackLocked()
    {
        ++m_outstandingOffscreenCallbacks;
    }

    void NativeHost::EndOutstandingCallbackLocked()
    {
        if (m_outstandingOffscreenCallbacks > 0)
        {
            --m_outstandingOffscreenCallbacks;
        }
        m_offscreenCv.notify_all();
    }

    void NativeHost::DiscardCaptureLocked(OffscreenCaptureState& capture, const char* reason)
    {
        capture.discarded = true;
        capture.discardReason = reason ? reason : "discarded";
        capture.state = OffscreenReadbackState::Discarded;
        capture.staging.clear();
        capture.completed.store(true, AZStd::memory_order_release);
        m_lastDiscardedCaptureId = capture.captureId;
        m_lastDiscardReason = capture.discardReason;
        ++m_discardedCallbackCount;
        AZ_Printf(
            "IsaacLabBridge",
            "Offscreen readback discarded capture_id=%llu frame_id=%lld reason=%s\n",
            static_cast<unsigned long long>(capture.captureId),
            static_cast<long long>(capture.pin.frameId),
            capture.discardReason.c_str());
    }

    bool NativeHost::WaitForOffscreenDrainLocked(
        AZStd::unique_lock<AZStd::mutex>& lock, std::int32_t viewId, unsigned timeoutMs)
    {
        const ULONGLONG deadline = ::GetTickCount64() + timeoutMs;
        while (true)
        {
            bool callbacksPending = false;
            if (viewId < 0)
            {
                callbacksPending = m_outstandingOffscreenCallbacks > 0 || m_offscreenViewsInUse > 0;
            }
            else
            {
                callbacksPending = m_offscreenViewsInUse > 0;
                if (m_outstandingOffscreenCallbacks > 0)
                {
                    for (const auto& entry : m_offscreenCaptures)
                    {
                        if (entry.second && entry.second->viewId == viewId && !entry.second->completed.load())
                        {
                            callbacksPending = true;
                            break;
                        }
                    }
                    // A callback may still be running after completed was set; drain the global counter
                    // when this view has no incomplete captures but outstanding is still non-zero and
                    // no other view is alive. For a single-view test this waits fully.
                    if (!callbacksPending && m_offscreenViews.size() <= 1)
                    {
                        callbacksPending = m_outstandingOffscreenCallbacks > 0;
                    }
                }
            }
            if (!callbacksPending)
            {
                return true;
            }
            if (::GetTickCount64() >= deadline)
            {
                AZ_Printf(
                    "IsaacLabBridge",
                    "Timed out waiting for offscreen callbacks (outstanding=%u viewsInUse=%u viewId=%d). "
                    "Late callbacks will be dropped; N02 resource-release gap remains open.\n",
                    m_outstandingOffscreenCallbacks,
                    m_offscreenViewsInUse,
                    viewId);
                return false;
            }
            // Unlock so Tick() can run the Atom frame that retires the DeviceFence
            // callback. Close/destroy must not tear down the pipeline or ISystem
            // while that callback is still outstanding.
            lock.unlock();
            const bool onHostThread =
                m_hostThreadId != 0 &&
                static_cast<std::uint64_t>(::GetCurrentThreadId()) == m_hostThreadId;
            if (m_open && s_app && s_system && onHostThread)
            {
                AZStd::string ignored;
                Tick(ignored);
            }
            else
            {
                ::Sleep(20);
            }
            lock.lock();
        }
    }

    void NativeHost::DestroyAllOffscreenViews()
    {
#if defined(AZ_PLATFORM_WINDOWS)
        // NONRELEASE_CLOSE_DESTROY_ALL_ASYNCUPLOAD_ARM_V1: arm at DestroyAllOffscreenViews enter (Shutdown path).
        IsaacLabArmDestroyAllAsyncUploadAndLogModule("DestroyAllOffscreenViews enter");
#endif
        AZStd::vector<AZ::RPI::RenderPipelinePtr> pipelines;
        {
            AZStd::unique_lock lock(m_offscreenMutex);
            if (m_offscreenLifetime)
            {
                m_offscreenLifetime->valid.store(false, AZStd::memory_order_release);
                m_offscreenLifetime->generation.fetch_add(1, AZStd::memory_order_acq_rel);
            }
            m_pendingOffscreenCaptureId = 0;
            for (auto& entry : m_offscreenCaptures)
            {
                if (!entry.second)
                {
                    continue;
                }
                entry.second->abandoned.store(true, AZStd::memory_order_release);
                if (!entry.second->completed.load())
                {
                    entry.second->state = OffscreenReadbackState::Failed;
                    entry.second->completed.store(true, AZStd::memory_order_release);
                }
            }
            for (auto& entry : m_offscreenViews)
            {
                if (entry.second)
                {
                    entry.second->destroying.store(true, AZStd::memory_order_release);
                    if (entry.second->tiled)
                    {
                        if (entry.second->pipeline)
                        {
                            AZ::RPI::TiledAtlasRegistry::Instance().UnregisterByPipeline(
                                entry.second->pipeline.get());
                        }
                        else if (!entry.second->pipelineName.empty())
                        {
                            AZ::RPI::TiledAtlasRegistry::Instance().UnregisterByPipelineName(
                                AZ::Name(entry.second->pipelineName.c_str()));
                        }
                    }
                    if (entry.second->pipeline)
                    {
                        pipelines.push_back(entry.second->pipeline);
                    }
                }
            }
#if defined(AZ_PLATFORM_WINDOWS)
            const unsigned drainMs = IsaacLabVulkanDeviceUnhealthy() ? 0u : 10000u;
#else
            const unsigned drainMs = 10000u;
#endif
            WaitForOffscreenDrainLocked(lock, -1, drainMs);
            // Idle GPU before destroying ScopeProducers / Vk export objects (Failed teardown AV).
            lock.unlock();
#if defined(AZ_PLATFORM_WINDOWS)
            IsaacLabVulkanWaitDeviceIdle();
#endif
            lock.lock();
            // m_sharedExports.clear() below runs destructors (ReleaseHandles) under this lock;
            // do not call ReleaseAllSharedExports() here — it re-locks m_offscreenMutex.
            for (auto& kv : m_sharedExports)
            {
                if (kv.second)
                {
                    kv.second->scopeProducer.reset();
                }
            }
            for (auto& kv : m_offscreenCaptures)
            {
                if (kv.second)
                {
                    IsaacLabVulkanReleaseOobHandles(
                        kv.second->oobVkDevice,
                        kv.second->oobVkBuffer,
                        kv.second->oobVkMemory,
                        kv.second->oobVkImage,
                        kv.second->oobVkImageObject);
                    kv.second->oobScopeProducer.reset();
                }
            }
            m_offscreenCaptures.clear();
            m_sharedExports.clear();
            m_offscreenViews.clear();
#if defined(AZ_PLATFORM_WINDOWS)
            IsaacLabVulkanFlushRetainedExports();
#endif

            m_offscreenViewsInUse = 0;
            // Rotate the lifetime so any late callback still holding the old shared_ptr observes invalid+new gen.
            m_offscreenLifetime = AZStd::make_shared<OffscreenLifetime>();
        }
#if defined(AZ_PLATFORM_WINDOWS)
        if (IsaacLabVulkanDeviceUnhealthy() && !IsaacLabNrCloseDestroyAllGateArmed())
        {
            AZ_Printf(
                "IsaacLabBridge",
                "DestroyAllOffscreenViews: Vulkan unhealthy; skipping RemoveRenderPipeline for %zu pipelines\n",
                pipelines.size());
            pipelines.clear();
            return;
        }
        if (IsaacLabVulkanDeviceUnhealthy() && IsaacLabNrCloseDestroyAllGateArmed())
        {
            // NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: gate armed — still Remove (do not skip).
            IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: DestroyAll unhealthy but gate armed; forcing RemoveRenderPipeline");
            AZ_Printf(
                "IsaacLabBridge",
                "NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: DestroyAll unhealthy but gate armed; forcing RemoveRenderPipeline for %zu pipelines\n",
                pipelines.size());
        }
#endif
        for (auto& pipeline : pipelines)
        {
            if (pipeline)
            {
                if (AZ::RPI::Scene* scene = pipeline->GetScene())
                {
#if defined(AZ_PLATFORM_WINDOWS)
                    __try
                    {
                        scene->RemoveRenderPipeline(pipeline->GetId());
                        IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: DestroyAll RemoveRenderPipeline done");
                        AZ_Printf("IsaacLabBridge", "NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: DestroyAll RemoveRenderPipeline done\n");
                    }
                    __except(EXCEPTION_EXECUTE_HANDLER)
                    {
                        char eline[256];
                        _snprintf_s(eline, _TRUNCATE, "NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: DestroyAll RemoveRenderPipeline SEH code=0x%08X", (unsigned)GetExceptionCode());
                        IsaacLabNrEnvcloseProgressLine(eline);
                        AZ_Printf("IsaacLabBridge", "%s\n", eline);
                    }
#else
                    scene->RemoveRenderPipeline(pipeline->GetId());
#endif
                }
            }
        }
    }

    bool NativeHost::DestroyOffscreenView(std::int32_t viewId, AZStd::string& error)
    {
#if defined(AZ_PLATFORM_WINDOWS)
        // NONRELEASE_CLOSE_DESTROY_ALL_ASYNCUPLOAD_ARM_V1: secondary arm single-view Destroy enter.
        IsaacLabArmDestroyAllAsyncUploadAndLogModule("DestroyOffscreenView enter");
#endif
        AZ::RPI::RenderPipelinePtr pipeline;
        {
            AZStd::unique_lock lock(m_offscreenMutex);
            auto it = m_offscreenViews.find(viewId);
            if (it == m_offscreenViews.end() || !it->second)
            {
                error = "offscreen view not found";
                return false;
            }
            it->second->destroying.store(true, AZStd::memory_order_release);
            pipeline = it->second->pipeline;
            if (it->second->tiled)
            {
                if (pipeline)
                {
                    AZ::RPI::TiledAtlasRegistry::Instance().UnregisterByPipeline(pipeline.get());
                }
                else if (!it->second->pipelineName.empty())
                {
                    AZ::RPI::TiledAtlasRegistry::Instance().UnregisterByPipelineName(
                        AZ::Name(it->second->pipelineName.c_str()));
                }
            }
            for (auto& entry : m_offscreenCaptures)
            {
                auto& capture = entry.second;
                if (!capture || capture->viewId != viewId)
                {
                    continue;
                }
                capture->abandoned.store(true, AZStd::memory_order_release);
                if (m_pendingOffscreenCaptureId == entry.first)
                {
                    m_pendingOffscreenCaptureId = 0;
                }
                if (!capture->completed.load())
                {
                    capture->state = OffscreenReadbackState::Failed;
                    capture->completed.store(true, AZStd::memory_order_release);
                }
            }
#if defined(AZ_PLATFORM_WINDOWS)
            // PTC-76: CapturePass OOB fail-closed must not sit in a 10s drain (observed hang
            // after fail-closed printf before Streamer teardown). Unhealthy or OOB → 0.
            bool oobDrain = IsaacLabVulkanDeviceUnhealthy();
            if (!oobDrain)
            {
                for (auto& entry : m_offscreenCaptures)
                {
                    if (entry.second && entry.second->viewId == viewId
                        && (entry.second->oobFailed || entry.second->vulkanCpuOutOfBand))
                    {
                        oobDrain = true;
                        break;
                    }
                }
            }
            const unsigned drainMs = oobDrain ? 0u : 10000u;
#else
            const unsigned drainMs = 10000u;
#endif
            WaitForOffscreenDrainLocked(lock, viewId, drainMs);
            for (auto& entry : m_offscreenCaptures)
            {
                if (entry.second && entry.second->viewId == viewId)
                {
                    IsaacLabVulkanReleaseOobHandles(
                        entry.second->oobVkDevice,
                        entry.second->oobVkBuffer,
                        entry.second->oobVkMemory,
                        entry.second->oobVkImage,
                        entry.second->oobVkImageObject);
                    entry.second->oobScopeProducer.reset();
                }
            }
            m_offscreenViews.erase(it);
        }
        // Pipelines are removed only after outstanding DeviceFence callbacks for this view
        // have returned (or the wait timed out and callbacks are marked abandoned).
        // PTC-76: when Vulkan device is unhealthy (DEVICE_LOST), skip RemoveRenderPipeline to
        // avoid teardown AV; leak the pipeline and return success so Python can env.close.
#if defined(AZ_PLATFORM_WINDOWS)
        if (IsaacLabVulkanDeviceUnhealthy() && !IsaacLabNrCloseDestroyAllGateArmed())
        {
            AZ_Printf(
                "IsaacLabBridge",
                "DestroyOffscreenView: Vulkan unhealthy; skipping RemoveRenderPipeline viewId=%d\n",
                viewId);
            // NONRELEASE_FORENSIC_FIX_V1: drop local pipeline ref before return so Shutdown
            // refcount is closer to 1 (do NOT RemoveRenderPipeline while unhealthy).
            pipeline = nullptr;
            return true;
        }
        // PTC-76: skip RemoveRenderPipeline ONLY when device already unhealthy
        // (DEVICE_LOST). CapturePass OOB fail-closed keeps device healthy so Remove
        // can drop Scene/Device refs before Stop (avoids RHISystem refcount AV).
        if (IsaacLabVulkanDeviceUnhealthy() && !IsaacLabNrCloseDestroyAllGateArmed())
        {
            AZ_Printf(
                "IsaacLabBridge",
                "DestroyOffscreenView: Vulkan unhealthy; skipping RemoveRenderPipeline viewId=%d\n",
                viewId);
            pipeline = nullptr;
            return true;
        }
        if (IsaacLabVulkanDeviceUnhealthy() && IsaacLabNrCloseDestroyAllGateArmed())
        {
            // NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1
            IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: DestroyOffscreenView unhealthy but gate armed; forcing Remove");
            AZ_Printf("IsaacLabBridge", "NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: DestroyOffscreenView unhealthy but gate armed; forcing Remove\n");
        }
        if (pipeline)
        {
            AZ_Printf(
                "IsaacLabBridge",
                "DestroyOffscreenView: healthy RemoveRenderPipeline after CapturePass/OOB viewId=%d\n",
                viewId);
        }
#endif
        if (pipeline)
        {
            if (AZ::RPI::Scene* scene = pipeline->GetScene())
            {
#if defined(AZ_PLATFORM_WINDOWS)
                // RELEASE_CLOSE_AV_V1: SEH around single-view Remove (fb AV near healthy Remove).
                __try
                {
                    scene->RemoveRenderPipeline(pipeline->GetId());
                    AZ_Printf(
                        "IsaacLabBridge",
                        "DestroyOffscreenView: RemoveRenderPipeline done viewId=%d\n",
                        viewId);
                    IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: DestroyOffscreenView RemoveRenderPipeline done");
                }
                __except(EXCEPTION_EXECUTE_HANDLER)
                {
                    char eline[256];
                    _snprintf_s(eline, _TRUNCATE,
                        "NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: DestroyOffscreenView RemoveRenderPipeline SEH code=0x%08X viewId=%d",
                        (unsigned)GetExceptionCode(), (int)viewId);
                    IsaacLabNrEnvcloseProgressLine(eline);
                    AZ_Printf("IsaacLabBridge", "%s\n", eline);
                }
#else
                scene->RemoveRenderPipeline(pipeline->GetId());
                AZ_Printf(
                    "IsaacLabBridge",
                    "DestroyOffscreenView: RemoveRenderPipeline done viewId=%d\n",
                    viewId);
#endif
            }
        }
        return true;
    }

    bool NativeHost::ResolveLiveOffscreenSlots(OffscreenViewState& view, AZStd::string& error) const
    {
        if (!view.pipeline || !view.pipeline->GetRootPass())
        {
            error = "offscreen pipeline has no live root pass";
            return false;
        }
        const AZ::RPI::Pass* root = view.pipeline->GetRootPass().get();
        const AZ::RPI::PassAttachmentBinding* colorBinding = nullptr;
        const AZ::RPI::Pass* colorPass = FindPassWithSlot(root, "Output", &colorBinding);
        // Prefer the offscreen root Output, not a nested child Output.
        if (azrtti_cast<const AZ::RPI::RenderToTexturePass*>(root) ||
            azrtti_cast<const IsaacLabOffscreenRTPass*>(root))
        {
            if (const auto* rootBinding = [&]() -> const AZ::RPI::PassAttachmentBinding* {
                    for (const auto& binding : root->GetAttachmentBindings())
                    {
                        if (binding.m_name == AZ::Name("Output") && binding.GetAttachment())
                        {
                            return &binding;
                        }
                    }
                    return nullptr;
                }())
            {
                colorPass = root;
                colorBinding = rootBinding;
            }
        }
        if (!colorPass || !colorBinding || !colorBinding->GetAttachment())
        {
            error = "failed to resolve live offscreen color Output slot";
            return false;
        }
        const auto colorAttachment = colorBinding->GetAttachment();
        if (colorAttachment->m_descriptor.m_type != AZ::RHI::AttachmentType::Image)
        {
            error = "offscreen color attachment is not an image";
            return false;
        }
        const auto& colorImage = colorAttachment->m_descriptor.m_image;
        if (colorImage.m_size.m_width != static_cast<uint32_t>(view.width) ||
            colorImage.m_size.m_height != static_cast<uint32_t>(view.height))
        {
            error = AZStd::string::format(
                "offscreen color attachment size %ux%u does not match declared %dx%d; pipeline may not have rebuilt yet",
                colorImage.m_size.m_width, colorImage.m_size.m_height, view.width, view.height);
            return false;
        }
        const AZStd::string colorPath(colorAttachment->m_path.GetCStr() ? colorAttachment->m_path.GetCStr() : "");
        if (colorPath.find("WindowContextAttachment_") != AZStd::string::npos)
        {
            error = "offscreen color att_path is still a window swapchain attachment";
            return false;
        }
        view.colorHierarchy = HierarchyFromPath(colorPass->GetPathName());
        view.colorSlot = "Output";
        view.colorAttachmentPath = colorPath;
        view.colorFormat = colorImage.m_format;
        view.colorSampleCount = colorImage.m_multisampleState.m_samples;

        const AZ::RPI::PassAttachmentBinding* depthBinding = nullptr;
        const AZ::RPI::Pass* depthPass = FindPassWithSlot(root, "DepthLinear", &depthBinding);
        AZStd::string depthSlot = "DepthLinear";
        if (!depthPass)
        {
            depthBinding = nullptr;
            depthPass = FindPassWithSlot(root, "LinearDepth", &depthBinding);
            depthSlot = "LinearDepth";
        }
        if (!depthPass || !depthBinding || !depthBinding->GetAttachment())
        {
            error = "failed to resolve live offscreen DepthLinear/LinearDepth slot";
            return false;
        }
        const auto depthAttachment = depthBinding->GetAttachment();
        if (depthAttachment->m_descriptor.m_type != AZ::RHI::AttachmentType::Image)
        {
            error = "offscreen depth attachment is not an image";
            return false;
        }
        const auto& depthImage = depthAttachment->m_descriptor.m_image;
        if (depthImage.m_size.m_width != static_cast<uint32_t>(view.width) ||
            depthImage.m_size.m_height != static_cast<uint32_t>(view.height))
        {
            error = AZStd::string::format(
                "offscreen depth attachment size %ux%u does not match declared %dx%d; pipeline may not have rebuilt yet",
                depthImage.m_size.m_width, depthImage.m_size.m_height, view.width, view.height);
            return false;
        }
        view.depthHierarchy = HierarchyFromPath(depthPass->GetPathName());
        view.depthSlot = depthSlot;
        view.depthAttachmentPath = depthAttachment->m_path.GetCStr() ? depthAttachment->m_path.GetCStr() : "";
        view.depthFormat = depthImage.m_format;
        view.depthSampleCount = depthImage.m_multisampleState.m_samples;

        // Optional. Missing ID pass is not a Color/Depth failure; Submit of SegmentationId
        // fail-closes if these fields stay empty or violate A.17 (MSAA / non-R32_UINT).
        view.segmentationHierarchy.clear();
        view.segmentationSlot.clear();
        view.segmentationAttachmentPath.clear();
        view.segmentationFormat = AZ::RHI::Format::Unknown;
        view.segmentationSampleCount = 0;
        const AZ::RPI::PassAttachmentBinding* segBinding = nullptr;
        const AZ::RPI::Pass* segPass = FindPassWithSlot(root, "IdOutput", &segBinding);
        if (segPass && segBinding && segBinding->GetAttachment() &&
            segBinding->GetAttachment()->m_descriptor.m_type == AZ::RHI::AttachmentType::Image)
        {
            const auto& segImage = segBinding->GetAttachment()->m_descriptor.m_image;
            if (segImage.m_size.m_width == static_cast<uint32_t>(view.width) &&
                segImage.m_size.m_height == static_cast<uint32_t>(view.height))
            {
                view.segmentationHierarchy = HierarchyFromPath(segPass->GetPathName());
                view.segmentationSlot = "IdOutput";
                view.segmentationAttachmentPath =
                    segBinding->GetAttachment()->m_path.GetCStr() ? segBinding->GetAttachment()->m_path.GetCStr() : "";
                view.segmentationFormat = segImage.m_format;
                view.segmentationSampleCount = segImage.m_multisampleState.m_samples;
            }
        }
        return true;
    }

    void NativeHost::OnOffscreenAttachmentReadback(
        std::uint64_t captureId, const AZ::RPI::AttachmentReadback::ReadbackResult& result)
    {
        // Runs on Atom's "DeviceFence WaitOnCpu Thread". Copy into C++ staging only.
        // Do not touch Python objects, the GIL, Tick, Lab physics, or device tensors.
        AZStd::scoped_lock lock(m_offscreenMutex);
        const std::uint64_t tid = static_cast<std::uint64_t>(::GetCurrentThreadId());
        const AZStd::string tname = QueryCurrentThreadName();
        m_lastCallbackThreadId = tid;
        m_lastCallbackThreadName = tname.empty() ? AZStd::string("DeviceFence WaitOnCpu Thread") : tname;

        auto finish = [this]()
        {
            EndOutstandingCallbackLocked();
        };

        if (m_shuttingDown.load(AZStd::memory_order_acquire))
        {
            ++m_lateCallbackCount;
            m_lastDiscardedCaptureId = captureId;
            m_lastDiscardReason = "late callback during shutdown";
            finish();
            return;
        }

        if (!m_offscreenLifetime || !m_offscreenLifetime->valid.load(AZStd::memory_order_acquire))
        {
            ++m_lateCallbackCount;
            m_lastDiscardedCaptureId = captureId;
            m_lastDiscardReason = "late callback after abandon/close";
            AZ_Printf(
                "IsaacLabBridge",
                "Dropping late offscreen callback capture_id=%llu after abandon/close (thread=%s tid=%llu)\n",
                static_cast<unsigned long long>(captureId),
                m_lastCallbackThreadName.c_str(),
                static_cast<unsigned long long>(tid));
            finish();
            return;
        }

        auto it = m_offscreenCaptures.find(captureId);
        if (it == m_offscreenCaptures.end() || !it->second)
        {
            ++m_lateCallbackCount;
            ++m_discardedCallbackCount;
            m_lastDiscardedCaptureId = captureId;
            m_lastDiscardReason = "unknown or already dropped capture_id";
            AZ_Printf(
                "IsaacLabBridge",
                "Dropping offscreen callback for unknown capture_id=%llu (thread=%s tid=%llu)\n",
                static_cast<unsigned long long>(captureId),
                m_lastCallbackThreadName.c_str(),
                static_cast<unsigned long long>(tid));
            finish();
            return;
        }

        OffscreenCaptureState& capture = *it->second;
        capture.callbackThreadId = tid;
        capture.callbackThreadName = m_lastCallbackThreadName;

        if (capture.abandoned.load(AZStd::memory_order_acquire) ||
            (capture.lifetime && capture.lifetime.get() != m_offscreenLifetime.get()) ||
            (capture.lifetime && capture.lifetimeGeneration != capture.lifetime->generation.load(AZStd::memory_order_acquire)))
        {
            DiscardCaptureLocked(capture, "late/abandoned generation mismatch");
            finish();
            return;
        }
        if (capture.completed.load(AZStd::memory_order_acquire) && capture.state != OffscreenReadbackState::Pending)
        {
            DiscardCaptureLocked(capture, "duplicate/late callback for already completed capture");
            finish();
            return;
        }
        if (capture.captureId != captureId)
        {
            DiscardCaptureLocked(capture, "capture_id mismatch");
            finish();
            return;
        }
        if (m_pendingOffscreenCaptureId != 0 && m_pendingOffscreenCaptureId != captureId)
        {
            DiscardCaptureLocked(capture, "out-of-order capture_id; a newer capture is pending");
            finish();
            return;
        }

        capture.atomState = result.m_state;
        capture.imageDescriptor = result.m_imageDescriptor;
        if (result.m_state == AZ::RPI::AttachmentReadback::ReadbackState::Success && result.m_dataBuffer)
        {
            capture.staging.assign(result.m_dataBuffer->begin(), result.m_dataBuffer->end());
            capture.state = OffscreenReadbackState::Success;
        }
        else
        {
            capture.staging.clear();
            capture.state = OffscreenReadbackState::Failed;
        }
        if (m_pendingOffscreenCaptureId == captureId)
        {
            m_pendingOffscreenCaptureId = 0;
        }
        capture.completed.store(true, AZStd::memory_order_release);
        finish();
    }

    bool NativeHost::FillReadbackInfoLocked(const OffscreenCaptureState& capture, ReadbackInfo& info) const
    {
        info = {};
        info.pin = capture.pin;
        info.pin.captureId = capture.captureId;
        info.aov = capture.aov;
        info.state = capture.state;
        info.format = capture.imageDescriptor.m_format;
        info.formatName = AZ::RHI::ToString(capture.imageDescriptor.m_format);
        if (info.formatName.empty())
        {
            info.formatName = "Unknown";
        }
        info.width = capture.imageDescriptor.m_size.m_width;
        info.height = capture.imageDescriptor.m_size.m_height;
        info.sampleCount = capture.imageDescriptor.m_multisampleState.m_samples;
        info.channels = ChannelCountFromFormat(info.format, capture.aov);
        info.byteCount = capture.staging.size();
        const std::uint32_t formatSize = AZ::RHI::GetFormatSize(info.format);
        if (info.height > 0 && (info.byteCount % info.height) == 0)
        {
            info.bytesPerRow = static_cast<std::uint32_t>(info.byteCount / info.height);
        }
        else if (formatSize > 0)
        {
            info.bytesPerRow = info.width * formatSize;
        }
        info.passHierarchy = capture.passHierarchy;
        info.slotName = capture.slotName;
        info.attachmentPath = capture.attachmentPath;
        info.readbackStateName = ReadbackStateName(capture.atomState);
        if (capture.state == OffscreenReadbackState::Pending)
        {
            info.readbackStateName = "Pending";
        }
        else if (capture.state == OffscreenReadbackState::Discarded)
        {
            info.readbackStateName = "Discarded";
        }
        else if (capture.state == OffscreenReadbackState::Failed &&
                 capture.atomState != AZ::RPI::AttachmentReadback::ReadbackState::Failed)
        {
            if (info.readbackStateName != AZStd::string("Failed"))
            {
                info.readbackStateName = "Failed";
            }
        }
        info.callbackThreadId = capture.callbackThreadId;
        info.callbackThreadName = capture.callbackThreadName;
        info.mainThreadId = m_hostThreadId;
        info.mainThreadName = m_hostThreadName;
        info.discarded = capture.discarded;
        info.discardReason = capture.discardReason;
        return true;
    }

    bool NativeHost::SubmitOffscreenReadback(
        std::int32_t viewId,
        std::uint32_t aovs,
        const FramePin& pin,
        std::uint64_t& captureId,
        AZStd::string& error,
        const OffscreenSubmitOverrides* overrides)
    {
        captureId = 0;
        if (!m_open)
        {
            error = "native host is not open";
            return false;
        }
        if (m_captureState == "pending")
        {
            error = "one capture is already pending";
            return false;
        }
        const bool wantColor = (aovs & static_cast<std::uint32_t>(OffscreenAov::Color)) != 0;
        const bool wantDepth = (aovs & static_cast<std::uint32_t>(OffscreenAov::DepthLinear)) != 0;
        const bool wantSeg = (aovs & static_cast<std::uint32_t>(OffscreenAov::SegmentationId)) != 0;
        const int wantCount = (wantColor ? 1 : 0) + (wantDepth ? 1 : 0) + (wantSeg ? 1 : 0);
        if (wantCount != 1)
        {
            error = "submit_offscreen_readback requires exactly one of Color, DepthLinear, or SegmentationId";
            return false;
        }

        AZStd::shared_ptr<OffscreenViewState> view;
        std::uint64_t newId = 0;
        {
            AZStd::scoped_lock lock(m_offscreenMutex);
            if (m_pendingOffscreenCaptureId != 0)
            {
                error = "one offscreen readback is already pending";
                return false;
            }
            auto it = m_offscreenViews.find(viewId);
            if (it == m_offscreenViews.end() || !it->second)
            {
                error = "offscreen view not found";
                return false;
            }
            if (it->second->destroying.load(AZStd::memory_order_acquire))
            {
                error = "offscreen view is being destroyed";
                return false;
            }
            view = it->second;
            EnsureOffscreenLifetimeLocked();
            newId = m_nextOffscreenCaptureId++;
            ++m_offscreenViewsInUse;
        }

        struct ViewUseGuard
        {
            NativeHost* host = nullptr;
            ~ViewUseGuard()
            {
                if (host)
                {
                    AZStd::scoped_lock lock(host->m_offscreenMutex);
                    if (host->m_offscreenViewsInUse > 0)
                    {
                        --host->m_offscreenViewsInUse;
                    }
                    host->m_offscreenCv.notify_all();
                }
            }
        } viewGuard;
        viewGuard.host = this;

        if (!overrides || !overrides->hasSlotOverride)
        {
            if (!ResolveLiveOffscreenSlots(*view, error))
            {
                return false;
            }
        }

        bool canCapture = false;
        AZ::Render::FrameCaptureRequestBus::BroadcastResult(canCapture, &AZ::Render::FrameCaptureRequests::CanCapture);
        if (!canCapture)
        {
            error = "capture unavailable: Atom readback handler or RHI is not ready";
            return false;
        }

        const OffscreenAov aov = wantColor
            ? OffscreenAov::Color
            : (wantDepth ? OffscreenAov::DepthLinear : OffscreenAov::SegmentationId);
        if (wantSeg)
        {
            if (view->segmentationHierarchy.empty() || view->segmentationSlot.empty())
            {
                error = "IsaacLabIdPass.IdOutput was not resolved; SegmentationId stays fail-closed";
                return false;
            }
            if (view->segmentationSampleCount != 1)
            {
                error = AZStd::string::format(
                    "A.17: refusing MSAA or non-1x segmentation readback (sample_count=%u)",
                    view->segmentationSampleCount);
                return false;
            }
            if (view->segmentationFormat != AZ::RHI::Format::R32_UINT)
            {
                error = AZStd::string::format(
                    "A.17: refusing segmentation attachment format %s (expected R32_UINT, sample_count=1, no average resolve)",
                    AZ::RHI::ToString(view->segmentationFormat));
                return false;
            }
        }
        AZStd::vector<AZStd::string> hierarchy;
        AZStd::string slot;
        AZStd::string attPath;
        if (overrides && overrides->hasSlotOverride)
        {
            hierarchy = overrides->passHierarchy;
            slot = overrides->slotName;
            if (hierarchy.empty())
            {
                hierarchy.push_back("__invalid_slot_probe__");
            }
            if (slot.empty())
            {
                slot = "__invalid_slot__";
            }
        }
        else if (wantColor)
        {
            hierarchy = view->colorHierarchy;
            slot = view->colorSlot;
            attPath = view->colorAttachmentPath;
        }
        else if (wantDepth)
        {
            hierarchy = view->depthHierarchy;
            slot = view->depthSlot;
            attPath = view->depthAttachmentPath;
        }
        else
        {
            hierarchy = view->segmentationHierarchy;
            slot = view->segmentationSlot;
            attPath = view->segmentationAttachmentPath;
        }
        if (hierarchy.empty() || slot.empty())
        {
            error = "live pass hierarchy for the requested AOV is empty";
            return false;
        }

        auto capture = AZStd::make_shared<OffscreenCaptureState>();
        capture->captureId = newId;
        capture->viewId = viewId;
        capture->aov = aov;
        capture->pin = pin;
        capture->pin.captureId = newId;
        if (capture->pin.sceneGeneration == 0)
        {
            capture->pin.sceneGeneration = m_assignedGeneration.load();
        }
        capture->pin.frameId = (pin.frameId >= 0) ? pin.frameId : m_lastTickReceipt.lastAppliedFrameId;
        capture->passHierarchy = hierarchy;
        capture->slotName = slot;
        capture->attachmentPath = attPath;
        capture->state = OffscreenReadbackState::Pending;
        {
            AZStd::scoped_lock lock(m_offscreenMutex);
            if (m_pendingOffscreenCaptureId != 0)
            {
                error = "one offscreen readback is already pending";
                return false;
            }
            if (view->destroying.load(AZStd::memory_order_acquire) ||
                m_offscreenViews.find(viewId) == m_offscreenViews.end())
            {
                error = "offscreen view is being destroyed";
                return false;
            }
            EnsureOffscreenLifetimeLocked();
            capture->lifetime = m_offscreenLifetime;
            capture->lifetimeGeneration = m_offscreenLifetime->generation.load();
            m_offscreenCaptures.emplace(newId, capture);
            m_pendingOffscreenCaptureId = newId;
            if (IsVulkanRHIFactory())
            {
                // FrameGraph OOB CPU copy to host-visible buffer. AttachmentReadback hangs on Vulkan.
                capture->vulkanCpuOutOfBand = true;
            }
            else
            {
                BeginOutstandingCallbackLocked();
            }
        }

        if (capture->vulkanCpuOutOfBand)
        {
            captureId = newId;
            return true;
        }

        const AZStd::weak_ptr<OffscreenCaptureState> weakCapture(capture);
        const AZStd::shared_ptr<OffscreenLifetime> lifetime = capture->lifetime;
        const std::uint64_t generation = capture->lifetimeGeneration;
        AZ::RPI::AttachmentReadback::CallbackFunction callback =
            [this, weakCapture, lifetime, generation, newId](const AZ::RPI::AttachmentReadback::ReadbackResult& result)
        {
            // Do not use NativeHost members without first checking the lifetime token.
            // The singleton `this` outlives Close(), but staging/maps do not.
            if (!lifetime || !lifetime->valid.load(AZStd::memory_order_acquire) ||
                lifetime->generation.load(AZStd::memory_order_acquire) != generation)
            {
                AZStd::scoped_lock lock(this->m_offscreenMutex);
                ++this->m_lateCallbackCount;
                this->m_lastDiscardedCaptureId = newId;
                this->m_lastDiscardReason = "late callback after abandon/close";
                this->m_lastCallbackThreadId = static_cast<std::uint64_t>(::GetCurrentThreadId());
                AZStd::string tname = QueryCurrentThreadName();
                this->m_lastCallbackThreadName = tname.empty() ? AZStd::string("DeviceFence WaitOnCpu Thread") : tname;
                if (!this->m_shuttingDown.load(AZStd::memory_order_acquire))
                {
                    AZ_Printf(
                        "IsaacLabBridge",
                        "Dropping late offscreen callback capture_id=%llu at lifetime gate (thread=%s tid=%llu)\n",
                        static_cast<unsigned long long>(newId),
                        this->m_lastCallbackThreadName.c_str(),
                        static_cast<unsigned long long>(this->m_lastCallbackThreadId));
                }
                // Do not inspect `result` — Atom objects may already be tearing down.
                this->EndOutstandingCallbackLocked();
                return;
            }
            if (!weakCapture.lock())
            {
                AZStd::scoped_lock lock(this->m_offscreenMutex);
                ++this->m_lateCallbackCount;
                this->m_lastDiscardedCaptureId = newId;
                this->m_lastDiscardReason = "late callback after capture state released";
                this->EndOutstandingCallbackLocked();
                return;
            }
            this->OnOffscreenAttachmentReadback(newId, result);
        };

        AZ::Render::FrameCaptureOutcome outcome = AZ::Failure(AZ::Render::FrameCaptureError{});
        AZ::Render::FrameCaptureRequestBus::BroadcastResult(
            outcome,
            &AZ::Render::FrameCaptureRequests::CapturePassAttachmentWithCallback,
            callback,
            hierarchy,
            slot,
            AZ::RPI::PassAttachmentReadbackOption::Output);
        if (!outcome.IsSuccess())
        {
            AZStd::scoped_lock lock(m_offscreenMutex);
            if (m_pendingOffscreenCaptureId == newId)
            {
                m_pendingOffscreenCaptureId = 0;
            }
            if (auto it = m_offscreenCaptures.find(newId); it != m_offscreenCaptures.end() && it->second)
            {
                it->second->state = OffscreenReadbackState::Failed;
                it->second->completed.store(true, AZStd::memory_order_release);
            }
            EndOutstandingCallbackLocked();
            error = "CapturePassAttachmentWithCallback failed: " + outcome.GetError().m_errorMessage;
            return false;
        }
        {
            AZStd::scoped_lock lock(m_offscreenMutex);
            if (auto it = m_offscreenCaptures.find(newId); it != m_offscreenCaptures.end() && it->second)
            {
                it->second->atomCaptureId = outcome.GetValue();
            }
        }
        captureId = newId;
        return true;
    }

    bool NativeHost::PollOffscreenReadback(
        std::uint64_t captureId,
        OffscreenReadbackState& state,
        ReadbackInfo& info,
        AZStd::string& error)
    {
        // Must never pump Tick and must never expose a pointer into staging.
        state = OffscreenReadbackState::Idle;
        if (!m_open)
        {
            error = "native host is not open";
            return false;
        }
        AZStd::shared_ptr<OffscreenCaptureState> held;
        bool tryOob = false;
        {
            AZStd::scoped_lock lock(m_offscreenMutex);
            auto it = m_offscreenCaptures.find(captureId);
            if (it == m_offscreenCaptures.end() || !it->second)
            {
                error = "offscreen capture_id not found";
                return false;
            }
            held = it->second;
            if (held->vulkanCpuOutOfBand && held->state == OffscreenReadbackState::Pending
                && !held->abandoned.load(AZStd::memory_order_acquire)
                && !held->completed.load(AZStd::memory_order_acquire))
            {
                tryOob = true;
            }
            else
            {
                FillReadbackInfoLocked(*held, info);
                state = held->state;
                return true;
            }
        }
        if (tryOob && held)
        {
            AZStd::vector<std::uint8_t> staging;
            AZ::RHI::ImageDescriptor desc{};
            AZStd::string oobError;
            bool ready = false;
            if (held->oobFailed)
            {
                oobError = held->oobError.empty() ? "Vulkan CPU OOB failed" : held->oobError.c_str();
            }
            else if (held->oobCopyRecorded && held->oobVkDevice && held->oobVkMemory)
            {
                ready = IsaacLabVulkanMapCpuOobStaging(
                    held->oobVkDevice,
                    held->oobVkMemory,
                    held->oobWidth,
                    held->oobHeight,
                    held->oobBpp,
                    held->oobFormat,
                    staging,
                    desc,
                    oobError);
            }
            // else: FrameGraph ScopeProducer not finished — stay Pending
            AZStd::scoped_lock lock(m_offscreenMutex);
            auto it = m_offscreenCaptures.find(captureId);
            if (it == m_offscreenCaptures.end() || !it->second || it->second.get() != held.get())
            {
                error = "offscreen capture_id disappeared during Vulkan CPU OOB";
                return false;
            }
            OffscreenCaptureState& capture = *held;
            if (capture.state != OffscreenReadbackState::Pending)
            {
                FillReadbackInfoLocked(capture, info);
                state = capture.state;
                return true;
            }
            if (ready)
            {
                capture.imageDescriptor = desc;
                capture.staging = AZStd::move(staging);
                capture.state = OffscreenReadbackState::Success;
                capture.atomState = AZ::RPI::AttachmentReadback::ReadbackState::Success;
                // CLEAR_ATTACHMENT_BINDING_ON_SUCCESS_V1 for CapturePass OOB path
                capture.oobScopeProducer.reset();
                capture.oobScopeImported = false;
                capture.oobAttachmentId = AZ::RHI::AttachmentId{};
                capture.oobDetachedRhiImage = nullptr;
                capture.completed.store(true, AZStd::memory_order_release);
                if (m_pendingOffscreenCaptureId == captureId)
                {
                    m_pendingOffscreenCaptureId = 0;
                }
                IsaacLabVulkanReleaseOobHandles(
                    capture.oobVkDevice,
                    capture.oobVkBuffer,
                    capture.oobVkMemory,
                    capture.oobVkImage,
                    capture.oobVkImageObject);
                capture.oobScopeProducer.reset();
            }
            else if (!oobError.empty())
            {
                capture.staging.clear();
                capture.state = OffscreenReadbackState::Failed;
                capture.atomState = AZ::RPI::AttachmentReadback::ReadbackState::Failed;
                capture.discardReason = oobError;
                capture.completed.store(true, AZStd::memory_order_release);
                if (m_pendingOffscreenCaptureId == captureId)
                {
                    m_pendingOffscreenCaptureId = 0;
                }
                IsaacLabVulkanReleaseOobHandles(
                    capture.oobVkDevice,
                    capture.oobVkBuffer,
                    capture.oobVkMemory,
                    capture.oobVkImage,
                    capture.oobVkImageObject);
                capture.oobScopeProducer.reset();
                AZ_Printf(
                    "IsaacLabBridge",
                    "Vulkan CPU OOB readback failed capture_id=%llu: %s\n",
                    static_cast<unsigned long long>(captureId),
                    oobError.c_str());
            }
            // else: attachment not ready yet — stay Pending
            // else: attachment not ready yet — stay Pending
            FillReadbackInfoLocked(capture, info);
            state = capture.state;
            return true;
        }
        AZStd::scoped_lock lock(m_offscreenMutex);
        FillReadbackInfoLocked(*held, info);
        state = held->state;
        return true;
    }

    bool NativeHost::CopyOffscreenReadback(
        std::uint64_t captureId, void* dst, size_t dstBytes, ReadbackInfo& info, AZStd::string& error)
    {
        if (!m_open)
        {
            error = "native host is not open";
            return false;
        }
        AZStd::scoped_lock lock(m_offscreenMutex);
        auto it = m_offscreenCaptures.find(captureId);
        if (it == m_offscreenCaptures.end() || !it->second)
        {
            error = "offscreen capture_id not found";
            return false;
        }
        const OffscreenCaptureState& capture = *it->second;
        FillReadbackInfoLocked(capture, info);
        if (capture.discarded || capture.state == OffscreenReadbackState::Discarded)
        {
            error = AZStd::string::format(
                "offscreen readback was discarded (reason=%s)",
                capture.discardReason.c_str());
            return false;
        }
        if (capture.state != OffscreenReadbackState::Success)
        {
            error = AZStd::string::format(
                "offscreen readback is not Success (state=%s)",
                info.readbackStateName.c_str());
            return false;
        }
        if (dst == nullptr)
        {
            error = "destination buffer is null";
            return false;
        }
        if (dstBytes < capture.staging.size())
        {
            error = AZStd::string::format(
                "destination buffer is too small: need %zu bytes, got %zu",
                capture.staging.size(), dstBytes);
            return false;
        }
        if (!capture.staging.empty())
        {
            memcpy(dst, capture.staging.data(), capture.staging.size());
        }
        return true;
    }

    bool NativeHost::GetHostThreadInfo(HostThreadInfo& info, AZStd::string& error) const
    {
        (void)error;
        AZStd::scoped_lock lock(m_offscreenMutex);
        info = {};
        info.mainThreadId = m_hostThreadId;
        info.mainThreadName = m_hostThreadName;
        info.lastCallbackThreadId = m_lastCallbackThreadId;
        info.lastCallbackThreadName = m_lastCallbackThreadName;
        info.nextCaptureId = m_nextOffscreenCaptureId;
        info.pendingCaptureId = m_pendingOffscreenCaptureId;
        info.lastDiscardedCaptureId = m_lastDiscardedCaptureId;
        info.lastDiscardReason = m_lastDiscardReason;
        info.discardedCallbackCount = m_discardedCallbackCount;
        info.lateCallbackCount = m_lateCallbackCount;
        info.outstandingCallbacks = m_outstandingOffscreenCallbacks;
        return true;
    }

    bool NativeHost::DebugInjectOffscreenReadback(
        std::uint64_t captureId,
        const FramePin& pin,
        OffscreenReadbackState state,
        const void* data,
        size_t bytes,
        AZStd::string& error)
    {
        // Runs on the caller thread. Uses the same validation as the DeviceFence callback
        // so a stale capture_id / frame_id cannot overwrite the current pending capture.
        (void)error;
        AZStd::scoped_lock lock(m_offscreenMutex);
        const std::uint64_t tid = static_cast<std::uint64_t>(::GetCurrentThreadId());
        m_lastCallbackThreadId = tid;
        AZStd::string tname = QueryCurrentThreadName();
        if (!tname.empty())
        {
            m_lastCallbackThreadName = tname;
        }

        if (m_pendingOffscreenCaptureId != 0 && m_pendingOffscreenCaptureId != captureId)
        {
            auto pendingIt = m_offscreenCaptures.find(m_pendingOffscreenCaptureId);
            if (pendingIt != m_offscreenCaptures.end() && pendingIt->second)
            {
                // Leave the pending capture untouched.
                (void)pendingIt;
            }
            m_lastDiscardedCaptureId = captureId;
            m_lastDiscardReason = "injected out-of-order capture_id; a newer capture is pending";
            ++m_discardedCallbackCount;
            ++m_lateCallbackCount;
            AZ_Printf(
                "IsaacLabBridge",
                "Discarding injected out-of-order capture_id=%llu (pending=%llu)\n",
                static_cast<unsigned long long>(captureId),
                static_cast<unsigned long long>(m_pendingOffscreenCaptureId));
            return true;
        }

        auto it = m_offscreenCaptures.find(captureId);
        if (it == m_offscreenCaptures.end() || !it->second)
        {
            m_lastDiscardedCaptureId = captureId;
            m_lastDiscardReason = "injected unknown capture_id";
            ++m_discardedCallbackCount;
            ++m_lateCallbackCount;
            AZ_Printf(
                "IsaacLabBridge",
                "Discarding injected unknown capture_id=%llu\n",
                static_cast<unsigned long long>(captureId));
            return true;
        }

        OffscreenCaptureState& capture = *it->second;
        if (pin.captureId != 0 && pin.captureId != capture.captureId)
        {
            DiscardCaptureLocked(capture, "injected capture_id does not match stored pin");
            return true;
        }
        if (pin.frameId >= 0 && capture.pin.frameId >= 0 && pin.frameId != capture.pin.frameId)
        {
            DiscardCaptureLocked(capture, "injected frame_id does not match stored pin");
            return true;
        }
        if (capture.abandoned.load() || capture.discarded)
        {
            DiscardCaptureLocked(capture, "injected callback for abandoned capture");
            return true;
        }

        // Matching inject: only used if a test deliberately delivers a consistent pin.
        if (state == OffscreenReadbackState::Success && data != nullptr && bytes > 0)
        {
            const auto* bytesPtr = static_cast<const std::uint8_t*>(data);
            capture.staging.assign(bytesPtr, bytesPtr + bytes);
            capture.state = OffscreenReadbackState::Success;
        }
        else if (state == OffscreenReadbackState::Failed || state == OffscreenReadbackState::Discarded)
        {
            capture.staging.clear();
            capture.state = state;
        }
        capture.completed.store(true, AZStd::memory_order_release);
        if (m_pendingOffscreenCaptureId == captureId)
        {
            m_pendingOffscreenCaptureId = 0;
        }
        return true;
    }


    // RELEASE_CLOSE_AV_V1: noinline SEH wrapper for Shutdown pre-flush Tick (avoid C4714 in Shutdown).

    // RELEASE_CLOSE_AV_V1: noinline SEH around GameApplication::Stop (Release AV after Destroy; evidence stops at before Stop).

    // RELEASE_CLOSE_AV_V1: SEH around deferred s_app.reset after Stop SEH / SafeRelease (AV was post-COMPLETE).
    __declspec(noinline) static void IsaacLabNrSafeResetAppVulkan()
    {
        // RELEASE_STOP_AV_ROOTCAUSE_V1: Stop/Destroy already completed; use real reset (no leak success path).
        if (!s_app)
        {
            IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: SafeReset skip (s_app null)");
            return;
        }
        s_app.reset();
        IsaacLabNrRootcauseLine("NONRELEASE_CLOSE_RELEASE_ROOTCAUSE_V1: deferred s_app.reset done (no leak)");
        IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: deferred s_app.reset done (no leak)");
        AZ_Printf("IsaacLabBridge", "NONRELEASE_CLOSE_RELEASE_ROOTCAUSE_V1: deferred s_app.reset done (no leak)\n");
    }

    __declspec(noinline) static void IsaacLabNrSafeStopAppVulkan()
    {
        // RELEASE_STOP_AV_ROOTCAUSE_V1: no SEH swallow — Destroy gate fix should make Stop succeed.
        if (!s_app)
        {
            IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: SafeStop skip (s_app null)");
            return;
        }
        s_app->Stop();
        IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: after GameApplication::Stop (vulkan) OK");
        AZ_Printf("IsaacLabBridge", "NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: after GameApplication::Stop (vulkan) OK\n");
    }

    __declspec(noinline) static bool IsaacLabNrSafePreflushTick(AZStd::string& ignored, int i)
    {
#if defined(AZ_PLATFORM_WINDOWS)
        __try
        {
            NativeHost::Instance().Tick(ignored);
            return true;
        }
        __except(EXCEPTION_EXECUTE_HANDLER)
        {
            char eline[256];
            _snprintf_s(eline, _TRUNCATE,
                "NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: Shutdown pre-flush Tick SEH code=0x%08X i=%d",
                (unsigned)GetExceptionCode(), i);
            IsaacLabNrEnvcloseProgressLine(eline);
            AZ_Printf("IsaacLabBridge", "%s\n", eline);
            return false;
        }
#else
        NativeHost::Instance().Tick(ignored);
        return true;
#endif
    }

    void NativeHost::Close()
    {
        Shutdown();
    }

    // NONRELEASE_CLOSE_RELEASE_ROOTCAUSE_V1: SEH filter logs fault VA/module/RVA; COMPLETE only on real success.
    static char g_isaaclab_release_seh_line[640];
    static int IsaacLabNrReleaseExceptionFilter(EXCEPTION_POINTERS* ep)
    {
        g_isaaclab_release_seh_line[0] = 0;
        if (!ep || !ep->ExceptionRecord)
        {
            _snprintf_s(g_isaaclab_release_seh_line, _TRUNCATE,
                "NONRELEASE_CLOSE_RELEASE_ROOTCAUSE_V1: ISystem::Release SEH code=? faultVA=? module=? base=? RVA=? (null EXCEPTION_POINTERS)");
            return EXCEPTION_EXECUTE_HANDLER;
        }
        const unsigned code = (unsigned)ep->ExceptionRecord->ExceptionCode;
        void* addr = ep->ExceptionRecord->ExceptionAddress;
        HMODULE mod = nullptr;
        char modPath[MAX_PATH] = { '?' , 0 };
        uintptr_t base = 0;
        unsigned long long rva = 0;
        if (addr && GetModuleHandleExA(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCSTR>(addr), &mod) && mod)
        {
            base = reinterpret_cast<uintptr_t>(mod);
            rva = static_cast<unsigned long long>(reinterpret_cast<uintptr_t>(addr) - base);
            GetModuleFileNameA(mod, modPath, MAX_PATH);
        }
        _snprintf_s(g_isaaclab_release_seh_line, _TRUNCATE,
            "NONRELEASE_CLOSE_RELEASE_ROOTCAUSE_V1: ISystem::Release SEH code=0x%08X faultVA=%p module=%s base=%p RVA=0x%llX; nulling s_system",
            code, addr, modPath, reinterpret_cast<void*>(base), rva);
        return EXCEPTION_EXECUTE_HANDLER;
    }
    __declspec(noinline) static void IsaacLabNrSafeReleaseISystemVulkan()
    {
#if defined(AZ_PLATFORM_WINDOWS)
        IsaacLabNrRootcauseLine("NONRELEASE_CLOSE_RELEASE_ROOTCAUSE_V1: SafeRelease enter");
        // NONRELEASE_CLOSE_AZCORE_STRING_ENVFIX_F955_V1: CRT _dupenv_s cannot see SetEnvironmentVariableA.
        // Arm with _putenv_s (same as DESTROY_ALL); keep SetEnvironmentVariableA for Win32 readers.
        _putenv_s("ISAACLAB_NR_AZCORE_STRING_GUARD", "1");
        SetEnvironmentVariableA("ISAACLAB_NR_AZCORE_STRING_GUARD", "1");
        _putenv_s("ISAACLAB_NR_AZCORE_UNREGISTER_FUNCTOR_GUARD", "1");
        SetEnvironmentVariableA("ISAACLAB_NR_AZCORE_UNREGISTER_FUNCTOR_GUARD", "1");
        {
            char* en = nullptr; size_t enLen = 0;
            const bool seen = (_dupenv_s(&en, &enLen, "ISAACLAB_NR_AZCORE_STRING_GUARD") == 0) && en && en[0] == '1';
            if (en) { free(en); }
            char line[256];
            _snprintf_s(line, _TRUNCATE,
                "NONRELEASE_CLOSE_AZCORE_STRING_ENVFIX_F955_V1: after arm _dupenv_s STRING_GUARD seen=%d", seen ? 1 : 0);
            IsaacLabNrRootcauseLine(line);
            AZ_Printf("IsaacLabBridge", "%s\n", line);
            {
                const unsigned long pid = static_cast<unsigned long>(::GetCurrentProcessId());
                char path[512];
                _snprintf_s(path, _TRUNCATE,
                    "C:\\Users\\cloud.jin\\Workspace\\tmp\\ptc76_nr_close_azcore_string_envfix_f955_evidence_pid%lu.txt", pid);
                FILE* ef = nullptr;
                if (fopen_s(&ef, path, "a") == 0 && ef)
                {
                    fprintf(ef, "%s\n", line);
                    fclose(ef);
                }
            }
        }
        __try
        {
#endif
            if (s_system)
            {
                s_system->Release();
                s_system = nullptr;
            }
            IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: after ISystem::Release (vulkan)");
            IsaacLabNrStopReleaseGapLine("NONRELEASE_CLOSE_STOP_RELEASE_GAP_V1: after ISystem::Release COMPLETE");
            _putenv_s("ISAACLAB_NR_AZCORE_STRING_GUARD", "0");
            SetEnvironmentVariableA("ISAACLAB_NR_AZCORE_STRING_GUARD", "0");
            _putenv_s("ISAACLAB_NR_AZCORE_UNREGISTER_FUNCTOR_GUARD", "0");
            SetEnvironmentVariableA("ISAACLAB_NR_AZCORE_UNREGISTER_FUNCTOR_GUARD", "0");
            IsaacLabNrRootcauseLine("NONRELEASE_CLOSE_RELEASE_ROOTCAUSE_V1: after ISystem::Release COMPLETE");
            AZ_Printf("IsaacLabBridge", "NONRELEASE_CLOSE_RELEASE_ROOTCAUSE_V1: after ISystem::Release COMPLETE\n");
#if defined(AZ_PLATFORM_WINDOWS)
        }
        __except(IsaacLabNrReleaseExceptionFilter(GetExceptionInformation()))
        {
            _putenv_s("ISAACLAB_NR_AZCORE_STRING_GUARD", "0");
            SetEnvironmentVariableA("ISAACLAB_NR_AZCORE_STRING_GUARD", "0");
            _putenv_s("ISAACLAB_NR_AZCORE_UNREGISTER_FUNCTOR_GUARD", "0");
            SetEnvironmentVariableA("ISAACLAB_NR_AZCORE_UNREGISTER_FUNCTOR_GUARD", "0");
            IsaacLabNrRootcauseLine(g_isaaclab_release_seh_line);
            IsaacLabNrStopReleaseGapLine(g_isaaclab_release_seh_line);
            IsaacLabNrEnvcloseProgressLine(g_isaaclab_release_seh_line);
            AZ_Printf("IsaacLabBridge", "%s\n", g_isaaclab_release_seh_line);
            s_system = nullptr;
        }
#endif
    }

    void NativeHost::Shutdown()
    {
        // Idempotent: a second Close/destructor must not re-enter teardown after
        // Vulkan Stop has already destroyed the RHI factory (PTC-76 AV).
        if (!m_open && s_app == nullptr && s_system == nullptr)
        {
            TraceShutdown("Shutdown early-return (already closed)");
            return;
        }
        // Wait for DeviceFence callbacks before tearing down pipelines / ISystem.
        // N02 historical resource-release assertion gap remains OPEN; this only
        // closes the R01 pending-callback UAF / staging-lifetime hole.
        TraceShutdown("Shutdown enter");
#if defined(AZ_PLATFORM_WINDOWS)
        IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: Shutdown enter");
        // RELEASE_CLOSE_AV_V1: arm keep-chain gates before pre-flush Tick / Destroy (full AV was pre-Destroy).
        IsaacLabArmDestroyAllAsyncUploadAndLogModule("Shutdown enter");
#endif
        if (m_open && s_app && s_system &&
            m_hostThreadId != 0 &&
            static_cast<std::uint64_t>(::GetCurrentThreadId()) == m_hostThreadId)
        {
            for (int i = 0; i < 30; ++i)
            {
                std::uint32_t outstanding = 0;
                {
                    AZStd::scoped_lock lock(m_offscreenMutex);
                    outstanding = m_outstandingOffscreenCallbacks;
                }
                if (outstanding == 0)
                {
                    break;
                }
                AZStd::string ignored;
#if defined(AZ_PLATFORM_WINDOWS)
                // RELEASE_CLOSE_AV_V1: SEH in noinline helper (C4714 forbids __try in Shutdown).
                if (!IsaacLabNrSafePreflushTick(ignored, i))
                {
                    break;
                }
#else
                Tick(ignored);
#endif
            }
        }
        TraceShutdown("Shutdown after pre-flush");
#if defined(AZ_PLATFORM_WINDOWS)
        IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: Shutdown after pre-flush");
#endif
        m_shuttingDown.store(true, AZStd::memory_order_release);
        // PTC-76: destroy Vulkan offscreen/exports properly (no leak-to-exit).
        DestroyAllOffscreenViews();
        TraceShutdown("Shutdown after DestroyAllOffscreenViews");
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
        // Give any DeviceFence thread that already passed outstanding==0 a moment to
        // observe m_shuttingDown / the invalidated lifetime before ISystem is released.
        TraceShutdown("Shutdown before settle sleep");
        ::Sleep(50);
        // PTC-76: Vulkan RHI AVs inside GameApplication::Stop() if ISystem was
        // already Release()'d (DX12 tolerated the historical Launcher order).
        // For Vulkan, Stop the app first while ISystem is still alive, then Release.
        bool vulkanRhi = (m_rhiName == "vulkan");
        // Factory may already be gone on a re-entrant Shutdown; never throw.
        if (!vulkanRhi && m_open && AZ::RHI::Factory::IsReady())
        {
            vulkanRhi = IsVulkanRHIFactory();
        }
        if (vulkanRhi)
        {
            // PTC-76: Stop while ISystem is alive, then Release (no leak-to-exit).
            // NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: evidence only here; no __try in Shutdown (C4714).
            TraceShutdown("Shutdown before GameApplication::Stop (vulkan)");
            IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: before GameApplication::Stop (vulkan)");
            // RELEASE_CLOSE_AV_V1: SEH-wrapped Stop (not skip; not only defer reset). Then continue SafeRelease.
            IsaacLabNrSafeStopAppVulkan();
            // NONRELEASE_CLOSE_RELEASE_ROOTCAUSE_V1: defer s_app.reset() until after SafeRelease (keep host alive during Release).
            TraceShutdown("Shutdown after GameApplication::Stop (vulkan)");
            IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: after GameApplication::Stop (vulkan) wrapper");
            IsaacLabNrStopReleaseGapLine("NONRELEASE_CLOSE_STOP_RELEASE_GAP_V1: after GameApplication::Stop (kept)");
            IsaacLabNrRootcauseLine("NONRELEASE_CLOSE_RELEASE_ROOTCAUSE_V1: after Stop; s_app.reset deferred");
            TraceShutdown("Shutdown before ISystem::Release (vulkan)");
            IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: before ISystem::Release (vulkan)");
            IsaacLabNrStopReleaseGapLine("NONRELEASE_CLOSE_STOP_RELEASE_GAP_V1: before ISystem::Release (vulkan)");
            IsaacLabNrRootcauseLine("NONRELEASE_CLOSE_RELEASE_ROOTCAUSE_V1: before ISystem::Release (vulkan)");
            AZ_Printf("IsaacLabBridge", "NONRELEASE_CLOSE_RELEASE_ROOTCAUSE_V1: before ISystem::Release (vulkan)\n");
            // NONRELEASE_CLOSE_RELEASE_ROOTCAUSE_V1: Release via noinline SEH helper with fault VA/module/RVA (Shutdown itself has no __try).
            IsaacLabNrSafeReleaseISystemVulkan();
            TraceShutdown("Shutdown after ISystem::Release (vulkan)");
            IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: after ISystem::Release (vulkan)");
            // RELEASE_CLOSE_AV_V1: SEH-wrapped deferred reset (not "only defer"; Stop already SEH'd; COMPLETE may precede reset AV).
            IsaacLabNrSafeResetAppVulkan();
#if !defined(SYS_ENV_AS_STRUCT)
            gEnv = nullptr;
#endif
        }
        else
        {
            TraceShutdown("Shutdown before ISystem::Release");
            if (s_system)
            {
                s_system->Release();
                s_system = nullptr;
            }
            TraceShutdown("Shutdown after ISystem::Release");
#if !defined(SYS_ENV_AS_STRUCT)
            gEnv = nullptr;
#endif
            TraceShutdown("Shutdown before GameApplication::Stop");
            if (s_app)
            {
                s_app->Stop();
                s_app.reset();
            }
            TraceShutdown("Shutdown after GameApplication::Stop");
        }
        // PTC-76: after Vulkan GameApplication::Stop, unloading CrySystem via
        // Module reset deadlocks on this stack. Skip the explicit unload for Vulkan;
        // process exit still releases the module. DX12 keeps the historical reset.
        TraceShutdown("Shutdown before CrySystemLib reset");
        if (!vulkanRhi)
        {
            s_crySystemLib.reset();
            TraceShutdown("Shutdown after CrySystemLib reset");
        }
        else
        {
            TraceShutdown("Shutdown skip CrySystemLib reset (vulkan)");
        }
        m_open = false;
#if defined(AZ_PLATFORM_WINDOWS)
        IsaacLabNrEnvcloseProgressLine("NONRELEASE_CLOSE_ENVCLOSE_PROGRESS_V1: Shutdown returning to Python (m_open=false)");
        IsaacLabNrStopReleaseGapLine("NONRELEASE_CLOSE_STOP_RELEASE_GAP_V1: Shutdown returning to Python (m_open=false)");
        AZ_Printf("IsaacLabBridge", "NONRELEASE_CLOSE_STOP_RELEASE_GAP_V1: Shutdown returning to Python\n");
#endif
        m_levelRequested = false;
        m_tickCount = 0;
        m_cacheRoot.clear();
        TraceShutdown("Shutdown exit");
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

    bool NativeHost::CanCapture() const
    {
        bool canCapture = false;
        AZ::Render::FrameCaptureRequestBus::BroadcastResult(
            canCapture, &AZ::Render::FrameCaptureRequests::CanCapture);
        return canCapture;
    }

    bool NativeHost::IsNullRhi() const
    {
        return AZ::RHI::IsNullRHI();
    }

    bool NativeHost::DefaultViewportAvailable() const
    {
        return ResolveDefaultViewport() != nullptr;
    }

    NativeHost::CaptureDiagnostics NativeHost::GetCaptureDiagnostics() const
    {
        CaptureDiagnostics diag;
        diag.windowHandle = WindowHandle();
        diag.canCapture = CanCapture();
        diag.isNullRhi = IsNullRhi();
        diag.defaultViewportAvailable = DefaultViewportAvailable();
        diag.createWindowRequested = m_createWindowRequested;
        if (AZ::RHI::Factory::IsReady())
        {
            diag.rhiName = SafeCStr(AZ::RHI::Factory::Get().GetName().GetCStr());
        }
        AZ::ApplicationTypeQuery appType;
        AZ::ComponentApplicationBus::Broadcast(&AZ::ComponentApplicationBus::Events::QueryApplicationType, appType);
        diag.appIsHeadless = appType.IsHeadless();
        diag.appIsConsoleMode = appType.IsConsoleMode();
        diag.appIsGame = appType.IsGame();
        return diag;
    }
}
