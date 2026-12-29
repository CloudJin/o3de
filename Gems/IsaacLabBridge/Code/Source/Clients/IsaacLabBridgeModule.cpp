/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <IsaacLabBridge/IsaacLabBridgeTypeIds.h>
#include <IsaacLabBridgeModuleInterface.h>
#include "IsaacLabBridgeSystemComponent.h"

namespace IsaacLabBridge
{
    class IsaacLabBridgeModule
        : public IsaacLabBridgeModuleInterface
    {
    public:
        AZ_RTTI(IsaacLabBridgeModule, IsaacLabBridgeModuleTypeId, IsaacLabBridgeModuleInterface);
        AZ_CLASS_ALLOCATOR(IsaacLabBridgeModule, AZ::SystemAllocator);
    };
}// namespace IsaacLabBridge

#if defined(O3DE_GEM_NAME)
AZ_DECLARE_MODULE_CLASS(AZ_JOIN(Gem_, O3DE_GEM_NAME), IsaacLabBridge::IsaacLabBridgeModule)
#else
AZ_DECLARE_MODULE_CLASS(Gem_IsaacLabBridge, IsaacLabBridge::IsaacLabBridgeModule)
#endif
