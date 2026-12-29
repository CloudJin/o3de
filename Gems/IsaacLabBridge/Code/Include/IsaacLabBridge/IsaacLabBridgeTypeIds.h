/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#pragma once

namespace IsaacLabBridge
{
    // System Component TypeIds
    inline constexpr const char* IsaacLabBridgeSystemComponentTypeId = "{9DBDEF3F-4A8A-43CF-9F9C-F7FED470C70E}";
    inline constexpr const char* IsaacLabBridgeEditorSystemComponentTypeId = "{B15BC50D-4717-45B8-AD50-8ABF1EC6E3F5}";

    // Module derived classes TypeIds
    inline constexpr const char* IsaacLabBridgeModuleInterfaceTypeId = "{B3B10273-FC19-444C-A80E-C0326C3EF069}";
    inline constexpr const char* IsaacLabBridgeModuleTypeId = "{C512AC7B-B6C0-4315-B79B-F5CBC742144D}";
    // The Editor Module by default is mutually exclusive with the Client Module
    // so they use the Same TypeId
    inline constexpr const char* IsaacLabBridgeEditorModuleTypeId = IsaacLabBridgeModuleTypeId;

    // Interface TypeIds
    inline constexpr const char* IsaacLabBridgeRequestsTypeId = "{0A67F76C-3D8D-4590-B7D7-CC6E0C2DCF3D}";
} // namespace IsaacLabBridge
