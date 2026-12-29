/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */
#pragma once


#include <Atom/Feature/Utils/FrameCaptureBus.h>
#include <Atom/RHI.Reflect/Format.h>
#include <Atom/RPI.Public/Pass/AttachmentReadback.h>
#include <AzCore/Component/EntityId.h>
#include <AzCore/std/containers/unordered_map.h>
#include <AzCore/std/containers/vector.h>
#include <AzCore/std/parallel/atomic.h>
#include <AzCore/std/parallel/condition_variable.h>
#include <AzCore/std/parallel/mutex.h>
#include <AzCore/std/smart_ptr/shared_ptr.h>
#include <AzCore/std/smart_ptr/unique_ptr.h>
#include <AzCore/std/string/string.h>
#include <AzFramework/Spawnable/RootSpawnableInterface.h>
#include <IsaacLabBridge/RobotStateMapper.h>

#include <cstdint>

namespace IsaacLabBridge::Host
{
    //! In-process Atom/Game host used by the Lab Python 3.12 extension.
    //! Does not activate IsaacLabBridgeSystemComponent (no TCP listener, no pose shm).
    class NativeHost
        : public AzFramework::RootSpawnableNotificationBus::Handler
        , public AZ::Render::FrameCaptureNotificationBus::Handler
    {
    public:
        struct CreateParams
        {
            AZStd::string enginePath;
            AZStd::string projectPath;
            AZStd::string projectBuildPath{ "build/windows" };
            AZStd::string profileBinPath;
            AZStd::string logPath;
            // R04 / PTC-31 probe-only. Default remains true so the Phase 1
            // windowed host path is unchanged. When false (or headless_probe),
            // skip default NativeWindow / swapchain via GameApplication
            // console-mode + --rhi=dx12. This is not NullRHI, and it is not
            // SetHeadless(true): Bootstrap's IsHeadless() branch skips the
            // BRDF pipeline and windowless MSAA init required for RTT.
            bool createWindow = true;
            // Empty keeps current product behavior (windowed: no --rhi flag;
            // windowless: --rhi=dx12). "vulkan" selects the Vulkan RHI for
            // the optional vulkan_gpu_copy transport. Product default stays dx12.
            AZStd::string rhiName;
            // Application-level MSAA sample count for window + offscreen pipelines.
            // Allowed: 1, 2, 4, 8. Default 1 (Cloud 2026-12-09). Atom applies this via
            // RPISystem::SetApplicationMultisampleState (supervariant + all scene pipelines).
            std::uint32_t multisampleSamples = 1;
        };

        struct CaptureDiagnostics
        {
            void* windowHandle = nullptr;
            bool canCapture = false;
            bool isNullRhi = false;
            bool defaultViewportAvailable = false;
            bool createWindowRequested = true;
            bool appIsHeadless = false;
            bool appIsConsoleMode = false;
            bool appIsGame = false;
            AZStd::string rhiName;
        };

        struct SubmitReceipt
        {
            std::int64_t frameId = -1;
            unsigned acceptedCount = 0;
            unsigned copiedBytes = 0;
            // Successful-batch observations; allocator totals remain unmeasured.
            unsigned copyOperations = 0;
            unsigned capacityGrowths = 0;
            std::uint64_t validationNs = 0;
            std::uint64_t copyNormalizeNs = 0;
        };

        struct TickReceipt
        {
            std::int64_t lastAppliedFrameId = -1;
            unsigned appliedCount = 0;
            bool closeRequested = false;
            // Disjoint CPU regions, not GPU execution/completion durations.
            std::uint64_t messagePumpNs = 0;
            std::uint64_t entityUpdateNs = 0;
            std::uint64_t engineTickNs = 0;
        };

        enum class OffscreenAov : std::uint32_t
        {
            Color = 1u,
            DepthLinear = 2u,
            SegmentationId = 4u
        };

        struct FramePin
        {
            std::uint64_t session = 0;
            std::uint32_t sceneGeneration = 0;
            std::uint64_t resetEpoch = 0;
            std::uint64_t cameraConfigVersion = 0;
            std::uint64_t captureId = 0;
            std::int64_t frameId = -1;
            double simTime = 0.0;
            std::uint64_t physicsStepCount = 0;
        };

        struct OffscreenDesc
        {
            std::int32_t width = 0;
            std::int32_t height = 0;
            AZStd::string pipelineTemplate{ "MainPipelineRenderToTexture" };
        };

        //! One atlas offscreen target with N tile Views (product tiled path).
        //! Atlas size is (cols * tileWidth, rows * tileHeight).
        struct OffscreenTiledDesc
        {
            std::int32_t tileWidth = 0;
            std::int32_t tileHeight = 0;
            std::uint32_t tileCount = 0;
            std::uint32_t cols = 0; //!< 0 = ceil(sqrt(tileCount))
            std::uint32_t rows = 0; //!< 0 = ceil(tileCount / cols)
            AZStd::string pipelineTemplate{ "IsaacLabOffscreenRT" };
        };

        enum class OffscreenReadbackState : std::uint32_t
        {
            Idle = 0,
            Pending,
            Success,
            Failed,
            Discarded
        };

        struct OffscreenSubmitOverrides
        {
            bool hasSlotOverride = false;
            AZStd::vector<AZStd::string> passHierarchy;
            AZStd::string slotName;
        };

        struct ReadbackInfo
        {
            FramePin pin;
            std::uint32_t width = 0;
            std::uint32_t height = 0;
            std::uint32_t bytesPerRow = 0;
            std::uint32_t channels = 0;
            std::uint32_t sampleCount = 0;
            AZ::RHI::Format format = AZ::RHI::Format::Unknown;
            OffscreenAov aov = OffscreenAov::Color;
            OffscreenReadbackState state = OffscreenReadbackState::Idle;
            AZStd::string formatName;
            AZStd::string readbackStateName;
            AZStd::vector<AZStd::string> passHierarchy;
            AZStd::string slotName;
            AZStd::string attachmentPath;
            size_t byteCount = 0;
            std::uint64_t callbackThreadId = 0;
            AZStd::string callbackThreadName;
            std::uint64_t mainThreadId = 0;
            AZStd::string mainThreadName;
            bool discarded = false;
            AZStd::string discardReason;
        };

        struct HostThreadInfo
        {
            std::uint64_t mainThreadId = 0;
            AZStd::string mainThreadName;
            std::uint64_t lastCallbackThreadId = 0;
            AZStd::string lastCallbackThreadName;
            std::uint64_t nextCaptureId = 0;
            std::uint64_t pendingCaptureId = 0;
            std::uint64_t lastDiscardedCaptureId = 0;
            AZStd::string lastDiscardReason;
            std::uint64_t discardedCallbackCount = 0;
            std::uint64_t lateCallbackCount = 0;
            std::uint32_t outstandingCallbacks = 0;
        };

        static constexpr float QuatNormTolerance = 1.0e-4f;
        static constexpr unsigned ReadyTickLimit = 300;

        static NativeHost& Instance();

        //! Starts GameApplication, loads CrySystem from the existing profile bin by absolute path,
        //! and queues LoadLevel isaaclabempty via the project's cached autoexec.cfg.
        bool Create(const CreateParams& params, AZStd::string& error);
        //! Atom application-level MSAA (1/2/4/8). Updates supervariant + every scene pipeline.
        bool SetApplicationMultisampleSamples(std::uint32_t samples, AZStd::string& error);
        std::uint32_t GetApplicationMultisampleSamples() const { return m_multisampleSamples; }

        //! One launcher-equivalent frame: pump Windows messages, apply any pending transforms,
        //! TickSystem, ISystem pre/tick/post.
        bool Tick(AZStd::string& error);

        bool LoadMinScene(AZStd::string& error);

        //! Wait for the latest root-spawnable generation to become ready, then create probe entities
        //! for the supplied stable int64 ids. May be called once per open context.
        bool LoadScene(
            const std::int64_t* ids, size_t count, AZStd::string& error,
            const AZStd::vector<AZStd::string>* names = nullptr);

        //! Native-only cached model descriptor. No legacy transport or provider component is activated.
        bool LoadMappedScene(const AZStd::string& descriptor, AZStd::string& error);
        bool GetMappedScene(AZStd::string& result, AZStd::string& error) const;
        bool GetMappedMaterials(AZStd::string& result, AZStd::string& error) const;
        //! Runtime sky / IBL / Sun switch for the already loaded IsaacLabEmpty level.
        //! JSON: skybox/diffuse/specular product paths, exposures, sun_enabled, sun_color, sun_intensity.
        bool ApplyTaskLighting(const AZStd::string& descriptor, AZStd::string& error);
        bool GetTaskLighting(AZStd::string& result, AZStd::string& error) const;
        //! Runtime write of already-loaded mapped Atom material properties (PTC-60).
        //! JSON: {"writes":[{"path":...,"visual_index":N,"slot":...,"base_color":[r,g,b]}, ...]}.
        //! First cut: base_color only; textured slots and unknown keys fail closed.
        bool SetMappedMaterialProperties(const AZStd::string& descriptor, AZStd::string& error);
        //! PTC-74: upload CPU pixel buffer and bind to a mapped material texture slot.
        //! Not part of the official VisualMaterial runtime channel table.
        //! textureSlot: "base_color" (baseColor.textureMap) or "roughness" (roughness.textureMap).
        //! pixels: contiguous uint8 HxWxC (C in {1,3,4}); base_color converts LinearSRGB->ACEScg like load path.
        //! Keeps useTexture=true. Fail-closed when Host closed / invalid entity-slot / empty / unsupported slot.
        bool UploadAndBindMappedMaterialTexture(
            const AZStd::string& path,
            size_t visualIndex,
            const AZStd::string& slot,
            const AZStd::string& textureSlot,
            uint32_t height,
            uint32_t width,
            uint32_t channels,
            const uint8_t* pixels,
            size_t pixelBytes,
            AZStd::string& error);
        //! Runtime objectId / entityId table for the loaded mapped scene.
        //! Joins to the Python baked stable-id table by (path, visual_index).
        //! Does not invent labels and is not a UsdSemantics.LabelsAPI runtime.
        //! Shader writes (object_id + 1); 0 remains the BACKGROUND/clear sentinel.
        bool GetSegmentationIdTable(AZStd::string& result, AZStd::string& error) const;

        //! Read back only this host's swapchain into a new basename under explicit logPath.
        //! Completion is delivered by Atom on SystemTick; native ticks do not step the Lab solver.
        //! This file API is not an observation path and must not be used as one.
        bool RequestFrameCapture(const AZStd::string& fileName, AZStd::string& result, AZStd::string& error);
        bool GetFrameCaptureStatus(AZStd::string& result, AZStd::string& error) const;
        void OnFrameCaptureFinished(AZ::Render::FrameCaptureResult result, const AZStd::string& info) override;

        //! Inspect the actual CrySystem RemoteConsole; optionally disable this host-local CVar.
        //! Never accepts arbitrary commands, enables a listener, or changes system networking.
        bool RemoteConsole(bool disable, AZStd::string& result, AZStd::string& error);
        //! Read actual viewport camera/swapchain state without modifying render settings or enabling queries.
        bool RuntimeMetadata(AZStd::string& result, AZStd::string& error) const;

        //! R00 / PTC-26 read-only diagnostic. Requires the host to be open and at least one successful
        //! Tick() after the isaaclabempty pipeline has been compiled/executed. Returns JSON describing
        //! the live Atom Pass tree, each slot's image descriptor (width/height/format/sampleCount),
        //! attachment lifetime, size/format/MSAA sources, resolve flags, and color clear values.
        //! Does not create views, change pipeline bindings, invoke request_frame_capture, or start a
        //! second Host. Freeze conclusions from the live dump are recorded in NativeHost.cpp.
        bool DumpLivePassTree(AZStd::string& result, AZStd::string& error) const;

        //! R01 / PTC-28: add a non-swapchain MainPipelineRenderToTexture pipeline to the existing
        //! scene on this singleton Host. Does not start a second Atom Host. The live pass tree must
        //! be dumped after Tick() — do not treat the R00 window 1920x1080 path as the RTT contract.
        bool CreateOffscreenView(std::int32_t viewId, const OffscreenDesc& desc, AZStd::string& error);
        //! Product tiled path: one atlas pipeline + N tile Views. Keeps CreateOffscreenView for serial.
        bool CreateOffscreenTiledView(std::int32_t viewId, const OffscreenTiledDesc& desc, AZStd::string& error);
        bool DestroyOffscreenView(std::int32_t viewId, AZStd::string& error);

        //! Submit CapturePassAttachmentWithCallback for exactly one AOV. Does not pump Tick.
        //! Conflicts with a pending file capture or another pending offscreen readback.
        //! Optional overrides are for fail-closed tests (wrong slot name); production callers pass null.
        bool SubmitOffscreenReadback(
            std::int32_t viewId,
            std::uint32_t aovs,
            const FramePin& pin,
            std::uint64_t& captureId,
            AZStd::string& error,
            const OffscreenSubmitOverrides* overrides = nullptr);

        //! Inspect a submitted capture. Never pumps Tick and never returns a pointer into staging.
        //! Returns true with state=Pending while the C++ staging copy has not completed;
        //! Success/Failed/Discarded once the callback has finished or been dropped.
        bool PollOffscreenReadback(
            std::uint64_t captureId,
            OffscreenReadbackState& state,
            ReadbackInfo& info,
            AZStd::string& error);

        //! Copy CPU staging into a caller-owned contiguous buffer on the calling thread.
        //! The destination is independent of the C++ staging allocation.
        bool CopyOffscreenReadback(
            std::uint64_t captureId, void* dst, size_t dstBytes, ReadbackInfo& info, AZStd::string& error);

        //! NVIDIA experimental path: blit an Atom attachment into a DX12 shared buffer and
        //! export NT handles. Not a product default and not attachment-resident zero-copy.
        struct SharedExportInfo
        {
            FramePin pin;
            std::uint32_t width = 0;
            std::uint32_t height = 0;
            std::uint32_t bytesPerRow = 0;
            std::uint32_t channels = 0;
            std::uint32_t sampleCount = 0;
            AZ::RHI::Format format = AZ::RHI::Format::Unknown;
            OffscreenAov aov = OffscreenAov::Color;
            OffscreenReadbackState state = OffscreenReadbackState::Idle;
            AZStd::string formatName;
            AZStd::vector<AZStd::string> passHierarchy;
            AZStd::string slotName;
            AZStd::string attachmentPath;
            size_t byteCount = 0;
            std::uint64_t resourceHandle = 0;
            std::uint64_t fenceHandle = 0;
            std::uint64_t fenceValue = 0;
            AZStd::string apiName;
            AZStd::string memoryHandleType;
            AZStd::string semaphoreHandleType;
        };

        bool SubmitOffscreenSharedExport(
            std::int32_t viewId,
            std::uint32_t aovs,
            const FramePin& pin,
            std::uint64_t& captureId,
            AZStd::string& error,
            const OffscreenSubmitOverrides* overrides = nullptr);

        bool PollOffscreenSharedExport(
            std::uint64_t captureId,
            OffscreenReadbackState& state,
            SharedExportInfo& info,
            AZStd::string& error);

        bool ReleaseOffscreenSharedExport(std::uint64_t captureId, AZStd::string& error);

        //! Import deferred shared-export copy scopes for transient AOVs (called from IsaacLabOffscreenRTPass).
        void FlushPendingSharedExportScopes(AZ::RHI::FrameGraphBuilder* frameGraphBuilder);

        //! Test / diagnostics: host tick thread, last callback thread, capture ids, discard counters.
        bool GetHostThreadInfo(HostThreadInfo& info, AZStd::string& error) const;

        struct OffscreenCameraPoseInfo
        {
            float inputPos[3]{};
            float inputQuatXyzw[4]{};
            float basisQuatXyzw[4]{};
            float appliedQuatXyzw[4]{};
            float appliedRotation3x3[9]{};
            float atomCameraTransform3x4[12]{};
            float viewToWorld[16]{};
            float worldToView[16]{};
        };

        struct OffscreenCameraProjectionInfo
        {
            float fx = 0.f;
            float fy = 0.f;
            float cx = 0.f;
            float cy = 0.f;
            float nearZ = 0.f;
            float farZ = 0.f;
            std::int32_t width = 0;
            std::int32_t height = 0;
            bool reverseDepth = true;
            bool squarePixels = false;
            bool centeredPrincipal = false;
            bool usedCustomFrustum = false;
            float left = 0.f;
            float right = 0.f;
            float bottom = 0.f;
            float top = 0.f;
            float viewToClip[16]{};
            float worldToClip[16]{};
        };

        //! R02 / PTC-29: write a world-convention camera pose (`quat_w_world`, +X forward /
        //! +Z up / +Y left) onto the offscreen Atom View. Applies a fixed RotZ(-pi/2) so
        //! Atom's identity (faces +Y, +Z up, +X right) looks along world +X when the
        //! input quaternion is identity. The input is not treated as OpenGL / USD -Z forward.
        bool SetOffscreenCameraPose(
            std::int32_t viewId,
            const float posXyz[3],
            const float quatXyzw[4],
            OffscreenCameraPoseInfo& info,
            AZStd::string& error);

        //! Tiled product path: pose one atlas cell. tileIndex is row-major env index.
        bool SetOffscreenTileCameraPose(
            std::int32_t viewId,
            std::uint32_t tileIndex,
            const float posXyz[3],
            const float quatXyzw[4],
            OffscreenCameraPoseInfo& info,
            AZStd::string& error);

        //! R02 / PTC-29: pinhole projection (fx, fy, cx, cy) on the offscreen View via
        //! SetViewToClipMatrix (reverse-Z RH, matching CameraComponentController).
        //! width/height must match the view created by CreateOffscreenView. Non-square
        //! pixels (fx != fy) or a non-centered principal point use MakeFrustumMatrixRH.
        bool SetOffscreenCameraProjection(
            std::int32_t viewId,
            float fx,
            float fy,
            float cx,
            float cy,
            float nearZ,
            float farZ,
            std::int32_t width,
            std::int32_t height,
            OffscreenCameraProjectionInfo& info,
            AZStd::string& error);

        //! Tiled product path: projection width/height must equal the tile size, not the atlas.
        bool SetOffscreenTileCameraProjection(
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
            AZStd::string& error);


        //! Test-only: deliver a synthetic/late callback through the same capture_id/frame_id
        //! validation path used by the Atom DeviceFence callback. Never touches Python/GIL.
        bool DebugInjectOffscreenReadback(
            std::uint64_t captureId,
            const FramePin& pin,
            OffscreenReadbackState state,
            const void* data,
            size_t bytes,
            AZStd::string& error);

        bool UpdateTransforms(
            std::int64_t frameId,
            const std::int64_t* ids,
            const float* positions,
            const float* quaternions,
            size_t count,
            SubmitReceipt& receipt,
            AZStd::string& error);

        bool GetWorldTransforms(const std::int64_t* ids, size_t count, float* matrices4x4, AZStd::string& error) const;

        //! Launcher shutdown order: wait for outstanding offscreen callbacks, then
        //! Release ISystem, GameApplication::Stop, unload CrySystem.
        //! Historical N02 resource-release assertion gap remains open; this does not close it.
        void Close();

        bool IsOpen() const;
        unsigned long ProcessId() const;
        void* WindowHandle() const;
        //! FrameCaptureSystemComponent::CanCapture() is only !IsNullRHI();
        //! it does not inspect HWND and cannot close appendix A.6 by itself.
        bool CanCapture() const;
        bool IsNullRhi() const;
        bool DefaultViewportAvailable() const;
        bool CreateWindowRequested() const { return m_createWindowRequested; }
        CaptureDiagnostics GetCaptureDiagnostics() const;
        unsigned TickCount() const { return m_tickCount; }
        bool LevelRequested() const { return m_levelRequested; }
        bool SceneReady() const { return m_sceneReady.load(); }
        std::uint32_t SceneGeneration() const { return m_assignedGeneration.load(); }
        bool SceneLoaded() const { return m_sceneLoaded; }
        const TickReceipt& LastTickReceipt() const { return m_lastTickReceipt; }

        // AzFramework::RootSpawnableNotifications
        void OnRootSpawnableAssigned(AZ::Data::Asset<AzFramework::Spawnable> rootSpawnable, std::uint32_t generation) override;
        void OnRootSpawnableReady(AZ::Data::Asset<AzFramework::Spawnable> rootSpawnable, std::uint32_t generation) override;
        void OnRootSpawnableReleased(std::uint32_t generation) override;

    private:
        NativeHost() = default;
        ~NativeHost();
        NativeHost(const NativeHost&) = delete;
        NativeHost& operator=(const NativeHost&) = delete;

        void Shutdown();
        void DestroyProbeEntities();
        void ClearPending();
        bool WaitForFinalGenerationReady(AZStd::string& error);
        bool EnsureBoundGenerationReady(AZStd::string& error) const;
        bool ApplyMappedMaterials(AZStd::string& error);
        bool TagMappedMeshEnvironments(AZStd::string& error);
        bool ApplyPendingTransforms(AZStd::string& error);

        struct OffscreenViewState;
        struct OffscreenCaptureState;
        struct OffscreenLifetime;

        void DestroyAllOffscreenViews();
        bool ResolveLiveOffscreenSlots(OffscreenViewState& view, AZStd::string& error) const;
        void OnOffscreenAttachmentReadback(std::uint64_t captureId, const AZ::RPI::AttachmentReadback::ReadbackResult& result);
        bool FillReadbackInfoLocked(const OffscreenCaptureState& capture, ReadbackInfo& info) const;
        void EnsureOffscreenLifetimeLocked();
        void RecordHostThread();
        void DiscardCaptureLocked(OffscreenCaptureState& capture, const char* reason);
        bool WaitForOffscreenDrainLocked(AZStd::unique_lock<AZStd::mutex>& lock, std::int32_t viewId, unsigned timeoutMs);
        void BeginOutstandingCallbackLocked();
        void EndOutstandingCallbackLocked();

        struct OffscreenSharedExportState;
        friend void IsaacLabVulkanReleaseExport(OffscreenSharedExportState& state);
        void ReleaseAllSharedExports();
        bool SubmitOffscreenSharedExportVulkan(
            std::int32_t viewId,
            std::uint32_t aovs,
            const FramePin& pin,
            std::uint64_t& captureId,
            AZStd::string& error,
            const OffscreenSubmitOverrides* overrides);
        bool PollOffscreenSharedExportVulkan(OffscreenSharedExportState& state);
        void FlushPendingSharedExportScopesVulkan(AZ::RHI::FrameGraphBuilder* frameGraphBuilder);

        bool m_open = false;
        AZStd::string m_rhiName;
        bool m_createWindowRequested = true;
        std::uint32_t m_multisampleSamples = 1;
        bool m_levelRequested = false;
        bool m_busConnected = false;
        bool m_sceneLoaded = false;
        unsigned m_tickCount = 0;
        AZStd::string m_profileBinPath;
        AZStd::string m_cacheRoot;

        AZStd::atomic<std::uint32_t> m_assignedGeneration{ 0 };
        AZStd::atomic<bool> m_hasAssigned{ false };
        AZStd::atomic<bool> m_sceneReady{ false };
        std::uint32_t m_boundGeneration = 0;

        AZStd::unordered_map<std::int64_t, AZ::EntityId> m_entities;
        struct MappedVisual
        {
            AZ::EntityId entityId;
            AZStd::string product;
            AZStd::vector<IsaacLabBridge::MaterialOverrideSpec> materials;
        };
        struct MappedObject
        {
            std::int64_t id;
            AZStd::string path;
            AZStd::vector<MappedVisual> visuals;
        };
        AZStd::vector<MappedObject> m_mappedObjects;
        //! PTC-74: opaque holder for runtime StreamingImage instances (defined in NativeHost.cpp).
        struct RuntimeUploadedTextureHold;
        AZStd::unique_ptr<RuntimeUploadedTextureHold> m_runtimeUploadedTextureHold;
        AZStd::string m_taskLightingDescriptor;

        bool m_pendingOccupied = false;
        std::int64_t m_pendingFrameId = -1;
        std::int64_t m_lastAcceptedFrameId = -1;
        AZStd::vector<std::int64_t> m_pendingIds;
        AZStd::vector<float> m_pendingPositions;
        AZStd::vector<float> m_pendingQuaternions;
        TickReceipt m_lastTickReceipt{};
        AZStd::string m_captureDirectory;
        AZStd::string m_capturePath;
        AZStd::string m_captureState{ "idle" };
        AZStd::string m_captureInfo;
        AZ::Render::FrameCaptureId m_captureId = AZ::Render::InvalidFrameCaptureId;
        std::uint64_t m_captureSerial = 0;
        std::uint32_t m_captureGeneration = 0;
        std::int64_t m_captureSourceFrame = -1;
        unsigned m_captureRequestTick = 0;
        unsigned m_captureCompletionTick = 0;
        std::int64_t m_captureRequestQpc = 0;
        std::int64_t m_captureCompletionQpc = 0;

        AZStd::unordered_map<std::int32_t, AZStd::shared_ptr<OffscreenViewState>> m_offscreenViews;
        AZStd::unordered_map<std::uint64_t, AZStd::shared_ptr<OffscreenCaptureState>> m_offscreenCaptures;
        AZStd::unordered_map<std::uint64_t, AZStd::shared_ptr<OffscreenSharedExportState>> m_sharedExports;
        mutable AZStd::mutex m_offscreenMutex;
        AZStd::condition_variable m_offscreenCv;
        AZStd::shared_ptr<OffscreenLifetime> m_offscreenLifetime;
        std::uint64_t m_nextOffscreenCaptureId = 1;
        std::uint64_t m_pendingOffscreenCaptureId = 0;
        std::uint32_t m_outstandingOffscreenCallbacks = 0;
        std::uint32_t m_offscreenViewsInUse = 0;
        std::uint64_t m_hostThreadId = 0;
        AZStd::string m_hostThreadName;
        std::uint64_t m_lastCallbackThreadId = 0;
        AZStd::string m_lastCallbackThreadName;
        std::uint64_t m_lastDiscardedCaptureId = 0;
        AZStd::string m_lastDiscardReason;
        std::uint64_t m_discardedCallbackCount = 0;
        std::uint64_t m_lateCallbackCount = 0;
        AZStd::atomic<bool> m_shuttingDown{ false };
    };
}
