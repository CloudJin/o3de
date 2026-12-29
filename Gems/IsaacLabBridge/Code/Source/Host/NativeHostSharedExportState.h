/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */
#pragma once

#include <Host/NativeHost.h>

#include <Atom/RHI/ScopeProducerFunction.h>
#include <Atom/RHI/FrameGraphBuilder.h>

#if defined(AZ_PLATFORM_WINDOWS)
#include <AzCore/PlatformIncl.h>
#include <wrl/client.h>
#include <d3d12.h>
#endif

#include <cstdint>

namespace IsaacLabBridge
{
    namespace Host
    {
#if defined(AZ_PLATFORM_WINDOWS)
        struct NativeHost::OffscreenSharedExportState
        {
            NativeHost::SharedExportInfo info{};
            Microsoft::WRL::ComPtr<ID3D12Resource> resource;
            Microsoft::WRL::ComPtr<ID3D12Fence> fence;
            HANDLE resourceHandle = nullptr;
            HANDLE fenceHandle = nullptr;
            bool released = false;
            bool deferredTransient = false;
            bool scopeImported = false;
            bool blitRecorded = false;
            AZ::RHI::AttachmentId attachmentId;
            // Detached FrameGraph id for UseCopyAttachment when pass binding is RenderTarget.
            AZ::RHI::AttachmentId copyScopeAttachmentId;
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
            AZStd::shared_ptr<AZ::RHI::ScopeProducerFunctionNoData> scopeProducer;
            Microsoft::WRL::ComPtr<ID3D12Resource> compiledSource;
            int compiledDeviceIndex = 0;

            // Vulkan GPU-copy path (blit into an exportable buffer, NT handle to CUDA).
            bool vulkanBackend = false;
            // TRANSIENT_SHADER_READ_COPY_V1: Transient src via UseShaderAttachment, not UseCopyAttachment.
            bool vulkanTransientShaderCopy = false;
            std::uint64_t vkDevice = 0;
            std::uint64_t vkBuffer = 0;
            std::uint64_t vkMemory = 0;
            std::uint64_t vkSemaphore = 0;
            std::uint64_t vkCompiledImage = 0;
            std::uint64_t vkImageObject = 0; // AZ::Vulkan::Image* for layout restore
            std::uint32_t vkRowPitch = 0;
            std::uint32_t vkBytesPerPixel = 0;
            std::uint32_t vkWidth = 0;
            std::uint32_t vkHeight = 0;
            void* vkGetDeviceProcAddr = nullptr;

            void ReleaseHandles();
            ~OffscreenSharedExportState()
            {
                ReleaseHandles();
            }
        };
#else
        struct NativeHost::OffscreenSharedExportState
        {
            NativeHost::SharedExportInfo info{};
            bool released = false;
            void ReleaseHandles() { released = true; }
        };
#endif

        bool IsVulkanRHIFactory();
        void IsaacLabRegisterVulkanExportExtensions();
        void IsaacLabVulkanReleaseExport(NativeHost::OffscreenSharedExportState& state);
        void IsaacLabVulkanFlushRetainedExports();
        void IsaacLabVulkanTickRetainedExportsOnFrameGraphFlush();
        void IsaacLabVulkanWaitDeviceIdle();
        void IsaacLabVulkanMarkDeviceUnhealthy(const char* reason);
        bool IsaacLabVulkanDeviceUnhealthy();
        void IsaacLabVulkanReleaseOobHandles(
            void*& vkDevice,
            void*& vkBuffer,
            void*& vkMemory,
            void*& vkImage,
            void*& vkImageObject);
        bool IsaacLabVulkanMapCpuOobStaging(
            void* vkDevice,
            void* vkMemory,
            std::uint32_t width,
            std::uint32_t height,
            std::uint32_t bpp,
            AZ::RHI::Format format,
            AZStd::vector<std::uint8_t>& outStaging,
            AZ::RHI::ImageDescriptor& outDesc,
            AZStd::string& error);

        bool IsaacLabVulkanTryCpuOutOfBandReadback(
            const AZStd::vector<AZStd::string>& passHierarchy,
            const AZStd::string& slotName,
            AZStd::vector<std::uint8_t>& outStaging,
            AZ::RHI::ImageDescriptor& outDesc,
            AZStd::string& error);
    }
}
