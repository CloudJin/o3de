/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */
#pragma once

#include <Host/NativeHost.h>

#include <Atom/RHI.Reflect/Format.h>
#include <Atom/RPI.Public/RenderPipeline.h>
#include <Atom/RPI.Public/View.h>
#include <Atom/Feature/Utils/FrameCaptureBus.h>
#include <Atom/RHI/ScopeProducerFunction.h>
#include <Atom/RPI.Public/Pass/AttachmentReadback.h>
#include <Atom/RHI.Reflect/ImageDescriptor.h>
#include <AzCore/std/containers/unordered_map.h>
#include <AzCore/std/smart_ptr/shared_ptr.h>

#include <AzCore/std/containers/vector.h>
#include <AzCore/std/parallel/atomic.h>
#include <AzCore/std/string/string.h>

#include <cstdint>

namespace IsaacLabBridge
{
    namespace Host
    {
        struct NativeHost::OffscreenViewState
        {
            std::int32_t viewId = 0;
            std::int32_t width = 0;
            std::int32_t height = 0;
            //! When tiled: width/height are atlas size; tile* describe each env cell.
            bool tiled = false;
            std::int32_t tileWidth = 0;
            std::int32_t tileHeight = 0;
            std::uint32_t tileCount = 0;
            std::uint32_t tileCols = 0;
            std::uint32_t tileRows = 0;
            AZStd::vector<AZ::RPI::ViewPtr> tileViews;
            AZStd::string pipelineTemplate;
            AZStd::string pipelineName;
            AZ::RPI::RenderPipelinePtr pipeline;
            AZ::RPI::ViewPtr view;
            AZStd::vector<AZStd::string> colorHierarchy;
            AZStd::string colorSlot;
            AZStd::string colorAttachmentPath;
            AZ::RHI::Format colorFormat = AZ::RHI::Format::Unknown;
            std::uint32_t colorSampleCount = 0;
            AZStd::vector<AZStd::string> depthHierarchy;
            AZStd::string depthSlot;
            AZStd::string depthAttachmentPath;
            AZ::RHI::Format depthFormat = AZ::RHI::Format::Unknown;
            std::uint32_t depthSampleCount = 0;
            AZStd::vector<AZStd::string> segmentationHierarchy;
            AZStd::string segmentationSlot;
            AZStd::string segmentationAttachmentPath;
            AZ::RHI::Format segmentationFormat = AZ::RHI::Format::Unknown;
            std::uint32_t segmentationSampleCount = 0;
            AZStd::atomic<bool> destroying{ false };
        };

        struct NativeHost::OffscreenLifetime
        {
            AZStd::atomic<bool> valid{ true };
            AZStd::atomic<std::uint64_t> generation{ 1 };
        };

        struct NativeHost::OffscreenCaptureState
        {
            std::uint64_t captureId = 0;
            std::int32_t viewId = 0;
            NativeHost::OffscreenAov aov = NativeHost::OffscreenAov::Color;
            NativeHost::FramePin pin;
            NativeHost::OffscreenReadbackState state = NativeHost::OffscreenReadbackState::Pending;
            AZ::RPI::AttachmentReadback::ReadbackState atomState = AZ::RPI::AttachmentReadback::ReadbackState::Idle;
            AZ::RHI::ImageDescriptor imageDescriptor{};
            AZStd::vector<std::uint8_t> staging;
            AZStd::vector<AZStd::string> passHierarchy;
            AZStd::string slotName;
            AZStd::string attachmentPath;
            AZStd::atomic<bool> completed{ false };
            AZStd::atomic<bool> abandoned{ false };
            std::uint64_t lifetimeGeneration = 0;
            AZStd::shared_ptr<OffscreenLifetime> lifetime;
            AZ::Render::FrameCaptureId atomCaptureId = AZ::Render::InvalidFrameCaptureId;
            std::uint64_t callbackThreadId = 0;
            AZStd::string callbackThreadName;
            bool discarded = false;
            AZStd::string discardReason;
            // PTC-76: Vulkan CapturePass AttachmentReadback UseCopyAttachment hangs on live color.
            // Out-of-band CPU path skips FrameCapture bus; copy is recorded on the FrameGraph
            // command list (no external vkQueueSubmit) to avoid DEVICE_LOST races.
            bool vulkanCpuOutOfBand = false;
            bool oobScopeImported = false;
            bool oobCopyRecorded = false;
            bool oobFailed = false;
            AZStd::string oobError;
            AZStd::shared_ptr<AZ::RHI::ScopeProducerFunctionNoData> oobScopeProducer;
            void* oobVkDevice = nullptr;
            void* oobVkBuffer = nullptr;
            void* oobVkMemory = nullptr;
            void* oobVkImage = nullptr;
            void* oobVkImageObject = nullptr;
            AZ::RHI::AttachmentId oobAttachmentId;
            // Non-owning; set only when OOB uses detached copy ImportImage.
            void* oobDetachedRhiImage = nullptr;
            // TRANSIENT_SHADER_READ_COPY_V1 for CapturePass OOB Transient Output.
            bool oobTransientShaderCopy = false;
            std::uint32_t oobWidth = 0;
            std::uint32_t oobHeight = 0;
            std::uint32_t oobBpp = 0;
            AZ::RHI::Format oobFormat = AZ::RHI::Format::Unknown;
        };
    }
}
