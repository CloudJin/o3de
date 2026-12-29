/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */
#pragma once

#include <Atom/RPI.Public/Pass/ParentPass.h>
#include <Atom/RPI.Reflect/Pass/RenderToTexturePassData.h>
#include <Atom/RHI.Reflect/RenderStates.h>
#include <Atom/RHI.Reflect/Viewport.h>
#include <Atom/RHI.Reflect/Scissor.h>

namespace IsaacLabBridge::Host
{
    //! Offscreen RTT root pass. RenderToTexturePass is final in Atom and must not
    //! be modified, so this ParentPass reimplements the small RTT contract
    //! (Output slot, viewport, ResizeOutput) and promotes Output to an
    //! imported/persistent AttachmentImage for later DX12 shared-handle export.
    class IsaacLabOffscreenRTPass final
        : public AZ::RPI::ParentPass
    {
    public:
        AZ_RTTI(IsaacLabOffscreenRTPass, "{08C2D93F-D66F-4A94-A0A3-886F348F411C}", AZ::RPI::ParentPass);
        AZ_CLASS_ALLOCATOR(IsaacLabOffscreenRTPass, AZ::SystemAllocator);

        static AZ::RPI::Ptr<IsaacLabOffscreenRTPass> Create(const AZ::RPI::PassDescriptor& descriptor);

        explicit IsaacLabOffscreenRTPass(const AZ::RPI::PassDescriptor& descriptor);
        ~IsaacLabOffscreenRTPass() override = default;

        AZ::RPI::Ptr<AZ::RPI::ParentPass> Recreate() const override;

        void ResizeOutput(uint32_t width, uint32_t height);

    protected:
        void BuildInternal() override;
        void FrameBeginInternal(AZ::RPI::Pass::FramePrepareParams params) override;

    private:
        void OnUpdateOutputSize();
        bool CreateImportedOutputAttachment();

        AZ::RHI::Scissor m_scissor;
        AZ::RHI::Viewport m_viewport;
        AZ::RPI::Ptr<AZ::RPI::PassAttachment> m_outputAttachment;
        AZ::RPI::RenderToTexturePassData m_passData;
    };
}