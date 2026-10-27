/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#pragma once

#include <IsaacLabBridge/IsaacLabBridgeTypeIds.h>

#include <AzCore/EBus/EBus.h>
#include <AzCore/Interface/Interface.h>

namespace IsaacLabBridge
{
    class IsaacLabBridgeRequests
    {
    public:
        AZ_RTTI(IsaacLabBridgeRequests, IsaacLabBridgeRequestsTypeId);
        virtual ~IsaacLabBridgeRequests() = default;
        // Put your public methods here
    };

    class IsaacLabBridgeBusTraits
        : public AZ::EBusTraits
    {
    public:
        //////////////////////////////////////////////////////////////////////////
        // EBusTraits overrides
        static constexpr AZ::EBusHandlerPolicy HandlerPolicy = AZ::EBusHandlerPolicy::Single;
        static constexpr AZ::EBusAddressPolicy AddressPolicy = AZ::EBusAddressPolicy::Single;
        //////////////////////////////////////////////////////////////////////////
    };

    using IsaacLabBridgeRequestBus = AZ::EBus<IsaacLabBridgeRequests, IsaacLabBridgeBusTraits>;
    using IsaacLabBridgeInterface = AZ::Interface<IsaacLabBridgeRequests>;

} // namespace IsaacLabBridge
