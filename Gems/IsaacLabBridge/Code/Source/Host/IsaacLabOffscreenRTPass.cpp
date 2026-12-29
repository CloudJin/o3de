/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <Host/IsaacLabOffscreenRTPass.h>
#include <Host/NativeHost.h>

#include <Atom/RHI.Reflect/ImageEnums.h>
#include <Atom/RPI.Public/Pass/PassAttachment.h>
#include <Atom/RPI.Public/Pass/PassUtils.h>
#include <AzCore/Debug/Trace.h>
#include <Atom/RHI/Factory.h>

namespace IsaacLabBridge::Host
{
    AZ::RPI::Ptr<IsaacLabOffscreenRTPass> IsaacLabOffscreenRTPass::Create(const AZ::RPI::PassDescriptor& descriptor)
    {
        AZ::RPI::Ptr<IsaacLabOffscreenRTPass> pass = aznew IsaacLabOffscreenRTPass(descriptor);
        return pass;
    }

    IsaacLabOffscreenRTPass::IsaacLabOffscreenRTPass(const AZ::RPI::PassDescriptor& descriptor)
        : AZ::RPI::ParentPass(descriptor)
    {
        const auto* passData = AZ::RPI::PassUtils::GetPassData<AZ::RPI::RenderToTexturePassData>(descriptor);
        if (passData)
        {
            m_passData = *passData;
        }
        OnUpdateOutputSize();
    }

    AZ::RPI::Ptr<AZ::RPI::ParentPass> IsaacLabOffscreenRTPass::Recreate() const
    {
        // PassDescriptor keeps the template PassData (default 512x512). Runtime
        // ResizeOutput only updates this instance's m_passData; a naive Recreate
        // would drop the camera resolution and break later submits with
        // "attachment size 512x512 does not match declared WxH".
        AZ::RPI::PassDescriptor desc = GetPassDescriptor();
        AZ::RPI::Ptr<IsaacLabOffscreenRTPass> pass = aznew IsaacLabOffscreenRTPass(desc);
        pass->m_passData = m_passData;
        pass->OnUpdateOutputSize();
        return pass;
    }

    void IsaacLabOffscreenRTPass::ResizeOutput(uint32_t width, uint32_t height)
    {
        m_passData.m_width = width;
        m_passData.m_height = height;
        OnUpdateOutputSize();
        QueueForBuildAndInitialization();
    }

    void IsaacLabOffscreenRTPass::OnUpdateOutputSize()
    {
        m_scissor.m_minX = 0;
        m_scissor.m_maxX = m_passData.m_width;
        m_scissor.m_minY = 0;
        m_scissor.m_maxY = m_passData.m_height;

        m_viewport.m_minX = 0.0f;
        m_viewport.m_maxX = static_cast<float>(m_passData.m_width);
        m_viewport.m_minY = 0.0f;
        m_viewport.m_maxY = static_cast<float>(m_passData.m_height);
        m_viewport.m_minZ = 0.0f;
        m_viewport.m_maxZ = 1.0f;
    }

    void IsaacLabOffscreenRTPass::BuildInternal()
    {
        if (!CreateImportedOutputAttachment())
        {
            AZ_Error("IsaacLabOffscreenRTPass", false, "failed to create imported Output attachment");
        }
        AZ::RPI::ParentPass::BuildInternal();
    }

    void IsaacLabOffscreenRTPass::FrameBeginInternal(AZ::RPI::Pass::FramePrepareParams params)
    {
        params.m_scissorState = m_scissor;
        params.m_viewportState = m_viewport;
        AZ::RPI::ParentPass::FrameBeginInternal(params);
        // After children have declared transient attachments for this frame, import any
        // deferred DX12 shared-export copy scopes (motion/depth/seg/GBuffer AOVs).
        NativeHost::Instance().FlushPendingSharedExportScopes(params.m_frameGraphBuilder);
    }

    bool IsaacLabOffscreenRTPass::CreateImportedOutputAttachment()
    {
        m_outputAttachment = aznew AZ::RPI::PassAttachment();
        m_outputAttachment->m_name = "RenderTarget";
        m_outputAttachment->ComputePathName(GetPathName());

        AZ::RHI::ImageDescriptor outputImageDesc;
        outputImageDesc.m_bindFlags =
            AZ::RHI::ImageBindFlags::Color |
            AZ::RHI::ImageBindFlags::ShaderRead |
            AZ::RHI::ImageBindFlags::CopyRead |
            AZ::RHI::ImageBindFlags::CopyWrite;
        outputImageDesc.m_size.m_width = m_passData.m_width;
        outputImageDesc.m_size.m_height = m_passData.m_height;
        outputImageDesc.m_format = m_passData.m_format;
        m_outputAttachment->m_descriptor = outputImageDesc;
        m_ownedAttachments.push_back(m_outputAttachment);

        // PTC-76 VULKAN_TRANSIENT_OUTPUT_V1: Vulkan shared-export copies into a separate
        // exportable buffer; the Offscreen Output need not be an Imported persistent
        // colorful RT. Use Transient (FrameGraph-owned) like Atom RenderToTexturePass so
        // UseCopyAttachment does not pull a live Imported colorful target into copy scope.
        // DX12 keeps Imported + UpdateImportedAttachmentImage for shared-handle export.
        const bool vulkanRhi = AZ::RHI::Factory::Get().GetName() == AZ::Name("vulkan");
        if (vulkanRhi)
        {
            m_outputAttachment->m_lifetime = AZ::RHI::AttachmentLifetimeType::Transient;
            m_outputAttachment->m_importedResource = {};
            AZ_Printf(
                "IsaacLabOffscreenRTPass",
                "VULKAN_TRANSIENT_OUTPUT_V1: Offscreen Output lifetime=Transient (not Imported)\n");
        }
        else
        {
            m_outputAttachment->m_lifetime = AZ::RHI::AttachmentLifetimeType::Imported;
            // PTC-76: Imported lifetime requires m_importedResource BEFORE SetAttachment
            // (PassAttachment.cpp:355 assert + type mismatch vs unified scope descriptor).
            const AZ::RHI::ImageBindFlags bindFlags =
                AZ::RHI::ImageBindFlags::Color |
                AZ::RHI::ImageBindFlags::ShaderRead |
                AZ::RHI::ImageBindFlags::CopyRead |
                AZ::RHI::ImageBindFlags::CopyWrite;
            if (!UpdateImportedAttachmentImage(m_outputAttachment, bindFlags, AZ::RHI::ImageAspectFlags::Color))
            {
                AZ_Error(
                    "IsaacLabOffscreenRTPass",
                    false,
                    "UpdateImportedAttachmentImage failed for offscreen Output; leaving no imported resource");
                m_outputAttachment->m_lifetime = AZ::RHI::AttachmentLifetimeType::Transient;
                m_outputAttachment->m_importedResource = {};
                return false;
            }
            if (!m_outputAttachment->m_importedResource)
            {
                AZ_Error(
                    "IsaacLabOffscreenRTPass",
                    false,
                    "offscreen Output still lacks m_importedResource after UpdateImportedAttachmentImage");
                m_outputAttachment->m_lifetime = AZ::RHI::AttachmentLifetimeType::Transient;
                return false;
            }
        }

        // NONRELEASE_FORENSIC_FIX_V1: PassAttachment.cpp:355/:368 — Imported without
        // m_importedResource (or type mismatch vs unified scope) asserts then Device lost.
        // Never SetAttachment an Imported Output lacking m_importedResource; demote to Transient
        // (same as Vulkan VULKAN_TRANSIENT_OUTPUT_V1 intent). Do not pull type-mismatched live color.
        if (m_outputAttachment->m_lifetime == AZ::RHI::AttachmentLifetimeType::Imported
            && !m_outputAttachment->m_importedResource)
        {
            AZ_Printf(
                "IsaacLabOffscreenRTPass",
                "NONRELEASE_FORENSIC_FIX_V1: demote Imported→Transient before SetAttachment "
                "(missing m_importedResource; avoids PassAttachment.cpp:355/:368)\n");
            m_outputAttachment->m_lifetime = AZ::RHI::AttachmentLifetimeType::Transient;
            m_outputAttachment->m_importedResource = {};
        }
        AZ::RPI::PassAttachmentBinding outputBinding;
        outputBinding.m_name = "Output";
        outputBinding.m_slotType = AZ::RPI::PassSlotType::Output;
        outputBinding.m_scopeAttachmentUsage = AZ::RHI::ScopeAttachmentUsage::RenderTarget;
        outputBinding.SetAttachment(m_outputAttachment);
        AddAttachmentBinding(outputBinding);
        return true;
    }
}
