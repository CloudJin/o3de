/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

// Proof that the gem headers build when Qt's `#define slots` is in effect (i.e. without
// CL=/DQT_NO_KEYWORDS). A leftover identifier named `slots` in these headers would be erased and
// fail this translation unit. The JSON / on-wire field is still the string "slots"; only the C++
// identifier changed.

#include <AzTest/AzTest.h>

#define slots

#include <IsaacLabBridge/Protocol.h>
#include <IsaacLabBridge/RobotStateMapper.h>
#include <IsaacLabBridge/SceneStateReceiver.h>

#undef slots

static_assert(sizeof(IsaacLabBridge::Protocol::ShmFileHeader) == 32,
    "Renaming ShmFileHeader::slotCount must not change the 32-byte wire layout");

namespace UnitTest
{
    TEST(IsaacLabBridgeHeaders, SlotCountBuildsUnderQtSlotsMacro)
    {
        IsaacLabBridge::Protocol::ShmFileHeader header{};
        header.slotCount = 2;
        IsaacLabBridge::StateChannelSpec channel;
        channel.slotCount = 3;
        EXPECT_EQ(header.slotCount + channel.slotCount, 5u);
    }
} // namespace UnitTest
