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
        AZ::RPI::PassDescriptor desc = GetPassDescriptor();
        AZ::RPI::Ptr<AZ::RPI::ParentPass> pass = aznew IsaacLabOffscreenRTPass(desc);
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
        m_outputAttachment->m_lifetime = AZ::RHI::AttachmentLifetimeType::Imported;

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

        AZ::RPI::PassAttachmentBinding outputBinding;
        outputBinding.m_name = "Output";
        outputBinding.m_slotType = AZ::RPI::PassSlotType::Output;
        outputBinding.m_scopeAttachmentUsage = AZ::RHI::ScopeAttachmentUsage::RenderTarget;
        outputBinding.SetAttachment(m_outputAttachment);
        AddAttachmentBinding(outputBinding);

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
        return true;
    }
}