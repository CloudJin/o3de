/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#pragma once

#include <AzCore/base.h>
#include <AzCore/std/string/string.h>
#include <AzCore/std/containers/vector.h>

#include <IsaacLabBridge/Protocol.h>

namespace IsaacLabBridge
{
    //! Reads the double-buffered shared-memory state channel published by the Isaac Lab side
    //! (isaaclab_o3de.bridge.transport.SharedMemoryStateChannel).
    //!
    //! The backing store is a memory-mapped file laid out per Protocol.h: a 32-byte header,
    //! then `slotCount` slots, each `slotBytes` of payload followed by a 16-byte trailer. The
    //! reader mirrors the writer's protocol exactly: snapshot the header, read the active
    //! slot, require the slot's trailer to agree with the snapshot (magic and sequence) and
    //! to describe a payload of sane size, copy the payload, and then re-read the trailer
    //! sequence - the copy is kept only when the trailer still agrees. Anything else yields
    //! "no frame" rather than a half frame; the re-read pins the residual tear window to the
    //! fenced gap around the copy itself, three orders of magnitude narrower than the read
    //! as a whole (the Python reference read_latest applies the same re-read, so both ends
    //! of the protocol agree).
    //!
    //! Memory ordering is asymmetric by design. The reader (this code, MSVC) reads the
    //! header and trailer fields through volatile lvalues fenced with acquire/acq_rel
    //! barriers: the optimizer cannot hoist the payload or trailer reads above the header
    //! snapshot, cannot cache or coalesce a field load, and cannot sink the trailer re-read
    //! below the payload copy. The Python writer carries no matching barrier obligation:
    //! its stores pass through opaque C calls (struct.pack_into / memoryview stores) that
    //! cannot be reordered, and x86-64 TSO delivers them in program order - the reader's
    //! acquire loads pair with those naturally ordered stores.
    //!
    //! Sequence gate: once a frame has been accepted, repeats mean an idle writer (no new
    //! frame) and regressions are dropped. A scene_reset control message disarms the gate
    //! (ResetSequenceGate): the Python publisher restarts its sequence at 1 after a reset,
    //! so the next frame is accepted from any sequence and the gate re-arms with it -
    //! without the pairing every post-reset frame would read as a regression and be
    //! dropped forever.
    //!
    //! Thread model: Open/Close/ReadLatest/ResetSequenceGate are main-thread only. The
    //! receiver never locks: the header/trailer sequence handshake is the only
    //! synchronization, which is why exactly one writer may exist for a given file.
    class SceneStateReceiver final
    {
    public:
        SceneStateReceiver() = default;
        ~SceneStateReceiver();

        SceneStateReceiver(const SceneStateReceiver&) = delete;
        SceneStateReceiver& operator=(const SceneStateReceiver&) = delete;

        //! One decoded state frame, ready for RobotStateMapper::Apply.
        struct StateFrame
        {
            AZ::u64 sequence = 0; //!< Frame sequence number.
            double simTime = 0.0; //!< Frame simulation time stamp, in seconds.
            AZ::u32 publishTimeMs = 0; //!< Publisher wall clock (low 32 bits of epoch ms); 0 = not stamped.
            AZStd::vector<Protocol::ObjectStateRecord> records; //!< Decoded per-object records, wire order.
        };

        enum class ReadResult
        {
            NoChannel, //!< No shared memory is open (no load_scene arrived yet).
            NoNewFrame, //!< Nothing new to read: idle writer, or the same frame as last tick.
            FrameRead, //!< A new frame was decoded into outFrame.
            DroppedFrame, //!< A frame was readable but failed validation; dropped (logged once per episode).
        };

        //! Maps the backing store described by the "shm" block of a load_scene message.
        //! Tries a named file-mapping object first, then falls back to the real file at
        //! `path` (the layout the Python channel publishes): the file is opened or created,
        //! sized to the advertised layout, and initialized when it is not a state channel
        //! yet. Returns false when the store cannot be opened or an existing state header
        //! does not match the advertised layout.
        bool Open(const char* path, AZ::u32 headerBytes, AZ::u32 slotCount, AZ::u32 slotBytes);

        //! Unmaps the backing store and closes every handle. Idempotent.
        void Close();

        bool IsOpen() const
        {
            return m_mappedView != nullptr;
        }

        //! Reads the newest complete frame per the mirror read protocol: header snapshot,
        //! active slot, trailer agreement, frame-header validation, decode. `outFrame` is
        //! reused across calls so its record buffer keeps its capacity in the steady state.
        ReadResult ReadLatest(StateFrame& outFrame);

        //! Disarms the sequence gate after a scene_reset control message: the next frame is
        //! accepted whatever its sequence (the Python publisher restarts at 1 after a
        //! reset), then the gate re-arms with it. Main thread only.
        void ResetSequenceGate();

    private:
        void InitializeFreshFile();

        // Opaque Win32 handles (void* keeps windows.h out of this public header).
        void* m_fileHandle = nullptr; //!< HANDLE of the backing file, null when unnamed-mapping or closed.
        void* m_mappingHandle = nullptr; //!< HANDLE of the file-mapping object.
        unsigned char* m_mappedView = nullptr; //!< Read/write view of the whole state file.
        AZStd::string m_path; //!< Backing store path, for diagnostics.
        AZ::u64 m_mappedBytes = 0; //!< Total mapped size, header plus every slot.
        AZ::u32 m_slots = 0; //!< Advertised slot count, validated against the file header.
        AZ::u32 m_slotBytes = 0; //!< Advertised slot capacity, validated against the file header.
        AZ::u64 m_lastSequence = 0; //!< Last sequence handed out; equal or lower is skipped/dropped while the gate is armed.
        bool m_gateArmed = false; //!< False after Open/ResetSequenceGate: the next frame is accepted from any sequence.
        bool m_droppingFrames = false; //!< Warning-flood guard: consecutive drops log one line.
        bool m_awaitingFreshFrame = false; //!< True between a scene_reset and the first frame whose sequence differs from the pre-reset snapshot.
        AZ::u64 m_resetBaselineSequence = 0; //!< Pre-reset file write sequence: while awaiting, a frame at this sequence is the stale pre-reset frame and is skipped.
    };
} // namespace IsaacLabBridge
