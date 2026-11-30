/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <Host/NativeHost.h>

#include <Atom/RHI.Reflect/Format.h>
#include <Atom/RPI.Public/Image/AttachmentImage.h>
#include <Atom/RPI.Public/Pass/Pass.h>
#include <Atom/RPI.Public/Pass/PassAttachment.h>
#include <Atom/RPI.Public/Pass/PassFilter.h>
#include <Atom/RPI.Public/Pass/PassSystemInterface.h>
#include <Atom/RPI.Reflect/Image/Image.h>

#if defined(AZ_PLATFORM_WINDOWS)

#include <AzCore/PlatformIncl.h>
#include <wrl/client.h>

#include <RHI/Device.h>
#include <RHI/Image.h>
#include <RHI/MemoryView.h>

#endif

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

            void ReleaseHandles()
            {
                if (resourceHandle)
                {
                    ::CloseHandle(resourceHandle);
                    resourceHandle = nullptr;
                }
                if (fenceHandle)
                {
                    ::CloseHandle(fenceHandle);
                    fenceHandle = nullptr;
                }
                resource.Reset();
                fence.Reset();
                released = true;
            }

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

        void NativeHost::ReleaseAllSharedExports()
        {
            AZStd::scoped_lock lock(m_offscreenMutex);
            m_sharedExports.clear();
        }

        bool NativeHost::PollOffscreenSharedExport(
            std::uint64_t captureId,
            OffscreenReadbackState& state,
            SharedExportInfo& info,
            AZStd::string& error)
        {
            AZStd::scoped_lock lock(m_offscreenMutex);
            auto it = m_sharedExports.find(captureId);
            if (it == m_sharedExports.end() || !it->second)
            {
                error = "shared export capture_id not found";
                state = OffscreenReadbackState::Failed;
                return false;
            }
            info = it->second->info;
            state = info.state;
            return true;
        }

        bool NativeHost::ReleaseOffscreenSharedExport(std::uint64_t captureId, AZStd::string& error)
        {
            AZStd::scoped_lock lock(m_offscreenMutex);
            auto it = m_sharedExports.find(captureId);
            if (it == m_sharedExports.end() || !it->second)
            {
                error = "shared export capture_id not found";
                return false;
            }
            it->second->ReleaseHandles();
            m_sharedExports.erase(it);
            return true;
        }

#if !defined(AZ_PLATFORM_WINDOWS)
        bool NativeHost::SubmitOffscreenSharedExport(
            std::int32_t,
            std::uint32_t,
            const FramePin&,
            std::uint64_t& captureId,
            AZStd::string& error,
            const OffscreenSubmitOverrides*)
        {
            captureId = 0;
            error = "DX12 shared export is a Windows NVIDIA experimental path and is not available on this platform";
            return false;
        }
#else

        static std::uint32_t ChannelCountForFormat(AZ::RHI::Format format)
        {
            using F = AZ::RHI::Format;
            switch (format)
            {
            case F::R8G8B8A8_UNORM:
            case F::R8G8B8A8_UNORM_SRGB:
            case F::R8G8B8A8_UINT:
            case F::R8G8B8A8_SNORM:
                return 4;
            case F::R32_FLOAT:
            case F::R32_UINT:
            case F::R32_SINT:
            case F::D32_FLOAT:
                return 1;
            default:
                break;
            }
            const std::uint32_t size = AZ::RHI::GetFormatSize(format);
            return size == 0 ? 1u : (size <= 4u ? 1u : 4u);
        }

        bool NativeHost::SubmitOffscreenSharedExport(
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
                error = "submit_offscreen_shared_export requires exactly one of Color, DepthLinear, or SegmentationId";
                return false;
            }

            AZStd::shared_ptr<OffscreenViewState> view;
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
            }

            if (!overrides || !overrides->hasSlotOverride)
            {
                if (!ResolveLiveOffscreenSlots(*view, error))
                {
                    return false;
                }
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
                        "A.17: refusing MSAA or non-1x segmentation export (sample_count=%u)",
                        view->segmentationSampleCount);
                    return false;
                }
                if (view->segmentationFormat != AZ::RHI::Format::R32_UINT)
                {
                    error = AZStd::string::format(
                        "A.17: refusing segmentation attachment format %s (expected R32_UINT)",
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

            AZ::RPI::PassFilter passFilter = AZ::RPI::PassFilter::CreateWithPassHierarchy(hierarchy);
            AZ::RPI::Pass* pass = AZ::RPI::PassSystemInterface::Get()->FindFirstPass(passFilter);
            if (!pass)
            {
                error = "Failed to find pass from hierarchy for shared export";
                return false;
            }
            const AZ::RPI::PassAttachmentBinding* binding = pass->FindAttachmentBinding(AZ::Name(slot.c_str()));
            AZ::RPI::Ptr<AZ::RPI::PassAttachment> attachment = binding ? binding->GetAttachment() : nullptr;
            if (!attachment)
            {
                error = AZStd::string::format(
                    "Failed to find attachment for pass slot %s", slot.c_str());
                return false;
            }
            if (attachment->GetAttachmentType() != AZ::RHI::AttachmentType::Image)
            {
                error = "shared export requires an image attachment";
                return false;
            }
            if (!attachment->m_importedResource)
            {
                error = "shared export fail-closed: attachment has no imported resource (transient-only attachments are unmeasured in this prototype)";
                return false;
            }
            auto* attImage = static_cast<AZ::RPI::AttachmentImage*>(attachment->m_importedResource.get());
            AZ::RHI::Image* rhiImage = attImage ? attImage->GetRHIImage() : nullptr;
            if (!rhiImage)
            {
                error = "shared export fail-closed: imported attachment has no RHI image";
                return false;
            }
            const AZ::RHI::ImageDescriptor imageDesc = rhiImage->GetDescriptor();
            if (imageDesc.m_multisampleState.m_samples != 1)
            {
                error = AZStd::string::format(
                    "shared export refuses MSAA attachments (sample_count=%u)",
                    imageDesc.m_multisampleState.m_samples);
                return false;
            }

            AZ::RHI::Ptr<AZ::RHI::DeviceImage> deviceImage = rhiImage->GetDeviceImage(0);
            if (!deviceImage)
            {
                error = "shared export fail-closed: no DeviceImage at device index 0";
                return false;
            }
            auto& dx12Image = static_cast<AZ::DX12::Image&>(*deviceImage);
            AZ::DX12::Memory* memory = dx12Image.GetMemoryView().GetMemory();
            if (!memory)
            {
                error = "shared export fail-closed: DX12 image has no ID3D12Resource";
                return false;
            }
            ID3D12Resource* source = memory;

            AZ::RHI::Device& rhiDevice = deviceImage->GetDevice();
            // Conservative sync: wait for Atom work so the attachment is stable.
            // Overlap with the frame graph is deliberately unmeasured in this prototype.
            rhiDevice.WaitForIdle();
            auto& dx12Device = static_cast<AZ::DX12::Device&>(rhiDevice);
            ID3D12Device* nativeDevice = dx12Device.GetDevice();
            if (!nativeDevice)
            {
                error = "shared export fail-closed: DX12 device pointer is null";
                return false;
            }
            D3D12_COMMAND_QUEUE_DESC queueDesc{};
            queueDesc.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
            Microsoft::WRL::ComPtr<ID3D12CommandQueue> queue;
            HRESULT hr = nativeDevice->CreateCommandQueue(&queueDesc, IID_PPV_ARGS(&queue));
            if (FAILED(hr) || !queue)
            {
                error = AZStd::string::format(
                    "CreateCommandQueue failed: HRESULT=0x%08X", static_cast<unsigned>(hr));
                return false;
            }

            D3D12_RESOURCE_STATES srcState = D3D12_RESOURCE_STATE_COMMON;
            auto states = dx12Image.GetAttachmentStateByRange();
            if (!states.empty())
            {
                srcState = states.front().m_property;
            }

            D3D12_RESOURCE_DESC srcDesc = source->GetDesc();
            D3D12_PLACED_SUBRESOURCE_FOOTPRINT footprint{};
            UINT numRows = 0;
            UINT64 rowSizeInBytes = 0;
            UINT64 totalBytes = 0;
            nativeDevice->GetCopyableFootprints(&srcDesc, 0, 1, 0, &footprint, &numRows, &rowSizeInBytes, &totalBytes);
            if (totalBytes == 0)
            {
                error = "shared export fail-closed: GetCopyableFootprints returned 0 bytes";
                return false;
            }

            D3D12_HEAP_PROPERTIES heapProps{};
            heapProps.Type = D3D12_HEAP_TYPE_DEFAULT;
            heapProps.CPUPageProperty = D3D12_CPU_PAGE_PROPERTY_UNKNOWN;
            heapProps.MemoryPoolPreference = D3D12_MEMORY_POOL_UNKNOWN;

            D3D12_RESOURCE_DESC bufDesc{};
            bufDesc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
            bufDesc.Alignment = 0;
            bufDesc.Width = totalBytes;
            bufDesc.Height = 1;
            bufDesc.DepthOrArraySize = 1;
            bufDesc.MipLevels = 1;
            bufDesc.Format = DXGI_FORMAT_UNKNOWN;
            bufDesc.SampleDesc.Count = 1;
            bufDesc.SampleDesc.Quality = 0;
            bufDesc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
            bufDesc.Flags = D3D12_RESOURCE_FLAG_NONE;

            auto exportState = AZStd::make_shared<OffscreenSharedExportState>();
            hr = nativeDevice->CreateCommittedResource(
                &heapProps,
                D3D12_HEAP_FLAG_SHARED,
                &bufDesc,
                D3D12_RESOURCE_STATE_COPY_DEST,
                nullptr,
                IID_PPV_ARGS(&exportState->resource));
            if (FAILED(hr) || !exportState->resource)
            {
                error = AZStd::string::format(
                    "CreateCommittedResource(HEAP_FLAG_SHARED) failed: HRESULT=0x%08X", static_cast<unsigned>(hr));
                return false;
            }
            hr = nativeDevice->CreateSharedHandle(
                exportState->resource.Get(), nullptr, GENERIC_ALL, nullptr, &exportState->resourceHandle);
            if (FAILED(hr) || !exportState->resourceHandle)
            {
                error = AZStd::string::format(
                    "CreateSharedHandle(resource) failed: HRESULT=0x%08X", static_cast<unsigned>(hr));
                return false;
            }
            hr = nativeDevice->CreateFence(0, D3D12_FENCE_FLAG_SHARED, IID_PPV_ARGS(&exportState->fence));
            if (FAILED(hr) || !exportState->fence)
            {
                error = AZStd::string::format("CreateFence(SHARED) failed: HRESULT=0x%08X", static_cast<unsigned>(hr));
                return false;
            }
            hr = nativeDevice->CreateSharedHandle(
                exportState->fence.Get(), nullptr, GENERIC_ALL, nullptr, &exportState->fenceHandle);
            if (FAILED(hr) || !exportState->fenceHandle)
            {
                error = AZStd::string::format(
                    "CreateSharedHandle(fence) failed: HRESULT=0x%08X", static_cast<unsigned>(hr));
                return false;
            }

            Microsoft::WRL::ComPtr<ID3D12CommandAllocator> allocator;
            hr = nativeDevice->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT, IID_PPV_ARGS(&allocator));
            if (FAILED(hr))
            {
                error = AZStd::string::format("CreateCommandAllocator failed: HRESULT=0x%08X", static_cast<unsigned>(hr));
                return false;
            }
            Microsoft::WRL::ComPtr<ID3D12GraphicsCommandList> commandList;
            hr = nativeDevice->CreateCommandList(
                0, D3D12_COMMAND_LIST_TYPE_DIRECT, allocator.Get(), nullptr, IID_PPV_ARGS(&commandList));
            if (FAILED(hr))
            {
                error = AZStd::string::format("CreateCommandList failed: HRESULT=0x%08X", static_cast<unsigned>(hr));
                return false;
            }

            if (srcState != D3D12_RESOURCE_STATE_COPY_SOURCE)
            {
                D3D12_RESOURCE_BARRIER barrier{};
                barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                barrier.Transition.pResource = source;
                barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
                barrier.Transition.StateBefore = srcState;
                barrier.Transition.StateAfter = D3D12_RESOURCE_STATE_COPY_SOURCE;
                commandList->ResourceBarrier(1, &barrier);
            }

            D3D12_TEXTURE_COPY_LOCATION srcLoc{};
            srcLoc.pResource = source;
            srcLoc.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
            srcLoc.SubresourceIndex = 0;
            D3D12_TEXTURE_COPY_LOCATION dstLoc{};
            dstLoc.pResource = exportState->resource.Get();
            dstLoc.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
            dstLoc.PlacedFootprint = footprint;
            commandList->CopyTextureRegion(&dstLoc, 0, 0, 0, &srcLoc, nullptr);

            if (srcState != D3D12_RESOURCE_STATE_COPY_SOURCE)
            {
                D3D12_RESOURCE_BARRIER barrier{};
                barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
                barrier.Transition.pResource = source;
                barrier.Transition.Subresource = D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES;
                barrier.Transition.StateBefore = D3D12_RESOURCE_STATE_COPY_SOURCE;
                barrier.Transition.StateAfter = srcState;
                commandList->ResourceBarrier(1, &barrier);
            }

            hr = commandList->Close();
            if (FAILED(hr))
            {
                error = AZStd::string::format("command list Close failed: HRESULT=0x%08X", static_cast<unsigned>(hr));
                return false;
            }
            ID3D12CommandList* lists[] = { commandList.Get() };
            queue->ExecuteCommandLists(1, lists);
            const UINT64 fenceValue = 1;
            hr = queue->Signal(exportState->fence.Get(), fenceValue);
            if (FAILED(hr))
            {
                error = AZStd::string::format("queue Signal failed: HRESULT=0x%08X", static_cast<unsigned>(hr));
                return false;
            }
            rhiDevice.WaitForIdle();

            const std::uint64_t newId = [&]()
            {
                AZStd::scoped_lock lock(m_offscreenMutex);
                return m_nextOffscreenCaptureId++;
            }();

            SharedExportInfo& info = exportState->info;
            info.pin = pin;
            info.pin.captureId = newId;
            if (info.pin.sceneGeneration == 0)
            {
                info.pin.sceneGeneration = m_assignedGeneration.load();
            }
            info.pin.frameId = (pin.frameId >= 0) ? pin.frameId : m_lastTickReceipt.lastAppliedFrameId;
            info.width = imageDesc.m_size.m_width;
            info.height = imageDesc.m_size.m_height;
            info.bytesPerRow = footprint.Footprint.RowPitch;
            info.channels = ChannelCountForFormat(imageDesc.m_format);
            info.sampleCount = imageDesc.m_multisampleState.m_samples;
            info.format = imageDesc.m_format;
            info.aov = aov;
            info.state = OffscreenReadbackState::Success;
            info.formatName = AZ::RHI::ToString(imageDesc.m_format);
            if (info.formatName.empty())
            {
                info.formatName = "Unknown";
            }
            info.passHierarchy = hierarchy;
            info.slotName = slot;
            info.attachmentPath = attPath;
            info.byteCount = static_cast<size_t>(totalBytes);
            info.resourceHandle = static_cast<std::uint64_t>(reinterpret_cast<uintptr_t>(exportState->resourceHandle));
            info.fenceHandle = static_cast<std::uint64_t>(reinterpret_cast<uintptr_t>(exportState->fenceHandle));
            info.fenceValue = fenceValue;

            {
                AZStd::scoped_lock lock(m_offscreenMutex);
                m_sharedExports.emplace(newId, exportState);
            }
            captureId = newId;
            return true;
        }
#endif
    }
}

// Local copies of a few DX12 gem accessors. Atom_RHI_DX12.Private.dll does not
// export them, and linking Atom_RHI_DX12.Private.Static into this pyd would
// duplicate the RHI factory. These operate on the in-process gem's objects
// using the same headers; they are not a second RHI backend.
namespace AZ
{
    namespace DX12
    {
        ID3D12DeviceX* Device::GetDevice()
        {
            return m_dx12Device.get();
        }

        MemoryView& Image::GetMemoryView()
        {
            return m_memoryView;
        }

        const MemoryView& Image::GetMemoryView() const
        {
            return m_memoryView;
        }

        AZStd::vector<Image::SubresourceRangeAttachmentState> Image::GetAttachmentStateByRange(
            const RHI::ImageSubresourceRange* range) const
        {
            return m_attachmentState.Get(range ? *range : RHI::ImageSubresourceRange(GetDescriptor()));
        }

        Memory* MemoryView::GetMemory() const
        {
            return m_memoryAllocation.m_memory.get();
        }
    }
}
