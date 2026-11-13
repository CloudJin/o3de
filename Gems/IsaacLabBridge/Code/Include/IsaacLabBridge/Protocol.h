/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#pragma once

#include <AzCore/base.h>

namespace IsaacLabBridge::Protocol
{
    // Magic values as they appear in a little-endian memory read: the on-wire byte order spells
    // "O3SB", "O3SL" and "B34S". Mirrors isaaclab_o3de.bridge.transport / .protocol on the
    // Python side - the single source of truth for this layout is shared, byte for byte.
    constexpr AZ::u32 ShmFileMagic = 0x4253334F; //!< "O3SB": header of the shared-memory state file.
    constexpr AZ::u32 ShmSlotMagic = 0x4C53334F; //!< "O3SL": trailer of every state-file slot.
    constexpr AZ::u32 StateFrameMagic = 0x53343342; //!< "B34S": header of every state frame.

    constexpr AZ::u16 ShmLayoutVersion = 1; //!< Layout version of the shared-memory state file.
    //! Wire protocol version carried in every state frame and checked at the handshake.
    //! Version 2 repurposed the frame header's trailing pad word as publishTimeMs. Version 3
    //! keeps that frame layout and changes the control vocabulary: the handshake negotiates
    //! the scene mapping version (see SupportedMappingVersions) and load_scene names it.
    constexpr AZ::u16 StateFrameVersion = 3;

    constexpr AZ::u32 ObjectFlagVisible = 0x1; //!< Bit 0 of ObjectStateRecord::flags.

    // The shared-memory state file is [ShmFileHeader][slot 0][slot 1]..., where each slot is
    // slotBytes of payload followed by one ShmSlotTrailer. The single writer publishes the
    // payload first, then the trailer, and the header last; readers snapshot the header
    // (acquire semantics), require the active slot's trailer to agree with that snapshot,
    // copy the payload, and re-read the trailer sequence before keeping the copy - a writer
    // that died mid-write leaves the checks disagreeing and the read yields nothing, and a
    // write that lands inside the copy is caught by the re-read.
    // Mirrors SHM_HEADER_STRUCT ("<4s H H I I Q I I") in isaaclab_o3de.bridge.transport.
#pragma pack(push, 1)
    struct ShmFileHeader
    {
        AZ::u32 magic; //!< ShmFileMagic.
        AZ::u16 version; //!< ShmLayoutVersion.
        //! Slot count (2: double buffered). Named slotCount, not slots: Qt's moc `#define slots`
        //! (unless QT_NO_KEYWORDS) would erase a member named slots and break IsaacLabBridge.Editor.
        AZ::u16 slotCount;
        AZ::u32 slotBytes; //!< Payload capacity of one slot.
        AZ::u32 reserved; //!< Future expansion; senders write zero, readers must ignore.
        AZ::u64 writeSequence; //!< Sequence of the newest complete frame.
        AZ::u32 activeSlot; //!< Slot index the newest complete frame lives in.
        AZ::u32 pad; //!< Future expansion; senders write zero, readers must ignore.
    };

    // Mirrors SHM_SLOT_TRAILER_STRUCT ("<4s Q I"): 16 bytes on the nose - the size is the
    // contract, so there is no padding word after the magic.
    struct ShmSlotTrailer
    {
        AZ::u32 magic; //!< ShmSlotMagic.
        AZ::u64 sequence; //!< Sequence of the frame this slot holds.
        AZ::u32 payloadBytes; //!< Wire size of the frame stored in this slot.
    };

    // Mirrors STATE_HEADER_STRUCT ("<I H H Q d I I") of protocol versions 2 and 3.
    struct StateFrameHeader
    {
        AZ::u32 magic; //!< StateFrameMagic.
        AZ::u16 version; //!< StateFrameVersion.
        AZ::u16 reserved; //!< Future expansion; senders write zero, readers must ignore.
        AZ::u64 sequence; //!< Monotonic frame sequence number.
        double simTime; //!< Simulation time stamp of the snapshot, in seconds.
        AZ::u32 objectCount; //!< Number of ObjectStateRecord entries that follow.
        //! Low 32 bits of the publisher's Unix-epoch wall clock, in milliseconds, when the frame
        //! was assembled; 0 = not stamped. Both ends share one machine, so the receiver measures
        //! publish-to-apply latency as (now - publishTimeMs) in wrapping u32 arithmetic.
        AZ::u32 publishTimeMs;
    };

    // Mirrors OBJECT_RECORD_STRUCT ("<i 3f 4f I"). object_id is a SIGNED 32-bit integer:
    // negative ids are valid and must survive the round trip unchanged.
    struct ObjectStateRecord
    {
        AZ::s32 objectId; //!< Object id exactly as the load_scene table assigned it.
        float position[3]; //!< World-space position, in meters.
        float quatXyzw[4]; //!< Orientation in (x, y, z, w) component order - pass-through.
        AZ::u32 flags; //!< Bit field; bit 0 is ObjectFlagVisible.
    };
#pragma pack(pop)

    // The wire sizes are the contract: any layout change lands on both ends (Python and C++)
    // in the same change and must keep these checks passing.
    static_assert(sizeof(ShmFileHeader) == 32, "The 32-byte shared-memory file header is a wire contract");
    static_assert(sizeof(ShmSlotTrailer) == 16, "The 16-byte slot trailer is a wire contract");
    static_assert(sizeof(StateFrameHeader) == 32, "The 32-byte state-frame header is a wire contract");
    static_assert(sizeof(ObjectStateRecord) == 36, "The 36-byte object record is a wire contract");
} // namespace IsaacLabBridge::Protocol
