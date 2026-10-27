/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include "IsaacLabBridgeSystemComponent.h"

#include <IsaacLabBridge/IsaacLabBridgeTypeIds.h>

#include <AzCore/Debug/Trace.h>
#include <AzCore/Serialization/SerializeContext.h>

namespace IsaacLabBridge
{
    AZ_COMPONENT_IMPL(IsaacLabBridgeSystemComponent, "IsaacLabBridgeSystemComponent",
        IsaacLabBridgeSystemComponentTypeId);

    void IsaacLabBridgeSystemComponent::Reflect(AZ::ReflectContext* context)
    {
        if (auto serializeContext = azrtti_cast<AZ::SerializeContext*>(context))
        {
            serializeContext->Class<IsaacLabBridgeSystemComponent, AZ::Component>()
                ->Version(0)
                ;
        }
    }

    void IsaacLabBridgeSystemComponent::GetProvidedServices(AZ::ComponentDescriptor::DependencyArrayType& provided)
    {
        provided.push_back(AZ_CRC_CE("IsaacLabBridgeService"));
    }

    void IsaacLabBridgeSystemComponent::GetIncompatibleServices(AZ::ComponentDescriptor::DependencyArrayType& incompatible)
    {
        incompatible.push_back(AZ_CRC_CE("IsaacLabBridgeService"));
    }

    void IsaacLabBridgeSystemComponent::GetRequiredServices([[maybe_unused]] AZ::ComponentDescriptor::DependencyArrayType& required)
    {
    }

    void IsaacLabBridgeSystemComponent::GetDependentServices([[maybe_unused]] AZ::ComponentDescriptor::DependencyArrayType& dependent)
    {
    }

    IsaacLabBridgeSystemComponent::IsaacLabBridgeSystemComponent()
    {
        if (IsaacLabBridgeInterface::Get() == nullptr)
        {
            IsaacLabBridgeInterface::Register(this);
        }
    }

    IsaacLabBridgeSystemComponent::~IsaacLabBridgeSystemComponent()
    {
        if (IsaacLabBridgeInterface::Get() == this)
        {
            IsaacLabBridgeInterface::Unregister(this);
        }
    }

    void IsaacLabBridgeSystemComponent::Init()
    {
    }

    void IsaacLabBridgeSystemComponent::Activate()
    {
        AZ_Printf("IsaacLabBridge", "System component activated");
        IsaacLabBridgeRequestBus::Handler::BusConnect();
        AZ::TickBus::Handler::BusConnect();
    }

    void IsaacLabBridgeSystemComponent::Deactivate()
    {
        AZ::TickBus::Handler::BusDisconnect();
        IsaacLabBridgeRequestBus::Handler::BusDisconnect();
    }

    void IsaacLabBridgeSystemComponent::OnTick([[maybe_unused]] float deltaTime, [[maybe_unused]] AZ::ScriptTimePoint time)
    {
    }

} // namespace IsaacLabBridge
