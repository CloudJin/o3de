/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <AzCore/Serialization/SerializeContext.h>
#include "IsaacLabBridgeEditorSystemComponent.h"

#include <IsaacLabBridge/IsaacLabBridgeTypeIds.h>

namespace IsaacLabBridge
{
    AZ_COMPONENT_IMPL(IsaacLabBridgeEditorSystemComponent, "IsaacLabBridgeEditorSystemComponent",
        IsaacLabBridgeEditorSystemComponentTypeId, BaseSystemComponent);

    void IsaacLabBridgeEditorSystemComponent::Reflect(AZ::ReflectContext* context)
    {
        if (auto serializeContext = azrtti_cast<AZ::SerializeContext*>(context))
        {
            serializeContext->Class<IsaacLabBridgeEditorSystemComponent, IsaacLabBridgeSystemComponent>()
                ->Version(0);
        }
    }

    IsaacLabBridgeEditorSystemComponent::IsaacLabBridgeEditorSystemComponent() = default;

    IsaacLabBridgeEditorSystemComponent::~IsaacLabBridgeEditorSystemComponent() = default;

    void IsaacLabBridgeEditorSystemComponent::GetProvidedServices(AZ::ComponentDescriptor::DependencyArrayType& provided)
    {
        BaseSystemComponent::GetProvidedServices(provided);
        provided.push_back(AZ_CRC_CE("IsaacLabBridgeEditorService"));
    }

    void IsaacLabBridgeEditorSystemComponent::GetIncompatibleServices(AZ::ComponentDescriptor::DependencyArrayType& incompatible)
    {
        BaseSystemComponent::GetIncompatibleServices(incompatible);
        incompatible.push_back(AZ_CRC_CE("IsaacLabBridgeEditorService"));
    }

    void IsaacLabBridgeEditorSystemComponent::GetRequiredServices([[maybe_unused]] AZ::ComponentDescriptor::DependencyArrayType& required)
    {
        BaseSystemComponent::GetRequiredServices(required);
    }

    void IsaacLabBridgeEditorSystemComponent::GetDependentServices([[maybe_unused]] AZ::ComponentDescriptor::DependencyArrayType& dependent)
    {
        BaseSystemComponent::GetDependentServices(dependent);
    }

    void IsaacLabBridgeEditorSystemComponent::Activate()
    {
        IsaacLabBridgeSystemComponent::Activate();
        AzToolsFramework::EditorEvents::Bus::Handler::BusConnect();
    }

    void IsaacLabBridgeEditorSystemComponent::Deactivate()
    {
        AzToolsFramework::EditorEvents::Bus::Handler::BusDisconnect();
        IsaacLabBridgeSystemComponent::Deactivate();
    }

} // namespace IsaacLabBridge
