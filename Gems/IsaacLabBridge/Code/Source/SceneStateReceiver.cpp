/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <IsaacLabBridge/SceneStateReceiver.h>

#include "BridgeLogging.h"

#include <AzCore/Debug/Trace.h>
#include <AzCore/std/parallel/atomic.h>

#include <cstring>

#include <windows.h>

namespace IsaacLabBridge
{

    SceneStateReceiver::~SceneStateReceiver()
    {
        Close();
    }

    void SceneStateReceiver::Close()
    {
        if (m_mappedView != nullptr)
        {
            ::UnmapViewOfFile(m_mappedView);
            m_mappedView = nullptr;
        }
        if (m_mappingHandle != nullptr)
        {
            ::CloseHandle(static_cast<HANDLE>(m_mappingHandle));
            m_mappingHandle = nullptr;
        }
        if (m_fileHandle != nullptr)
        {
            ::CloseHandle(static_cast<HANDLE>(m_fileHandle));
            m_fileHandle = nullptr;
        }
        m_mappedBytes = 0;
    }

    bool SceneStateReceiver::Open(const char* path, AZ::u32 headerBytes, AZ::u32 slotCount, AZ::u32 slotBytes)
    {
        Close();

        if (path == nullptr || path[0] == '\0')
        {
            BridgeLogError("Cannot open the state channel: the load_scene message carried no path");
            return false;
        }
        if (headerBytes != sizeof(Protocol::ShmFileHeader))
        {
            BridgeLogError("Cannot open the state channel '%s': header_bytes is %u, expected %zu",
                path, headerBytes, sizeof(Protocol::ShmFileHeader));
            return false;
        }
        if (slotCount == 0 || slotBytes == 0)
        {
            BridgeLogError("Cannot open the state channel '%s': slotCount (%u) and slot_bytes (%u) must both be positive",
                path, slotCount, slotBytes);
            return false;
        }

        const AZ::u64 slotStride = slotBytes + sizeof(Protocol::ShmSlotTrailer);
        const AZ::u64 totalBytes = headerBytes + static_cast<AZ::u64>(slotCount) * slotStride;

        // Try a named file-mapping object first. The Python channel memory-maps a real file,
        // so on Windows the expected outcome of this call is a miss and the file-backed path
        // below runs; the named attempt is kept so a writer that publishes a named mapping
        // instead of a file interops without any protocol change.
        HANDLE mapping = ::OpenFileMappingA(FILE_MAP_READ | FILE_MAP_WRITE, FALSE, path);
        HANDLE file = INVALID_HANDLE_VALUE;
        if (mapping != nullptr)
        {
            BridgeLogInfo("Attaching to the named file-mapping object '%s'", path);
        }
        else
        {
            // File-backed: open the backing file (created empty when missing) and let the
            // mapping object grow it to the advertised layout size.
            file = ::CreateFileA(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (file == INVALID_HANDLE_VALUE)
            {
                BridgeLogError("Failed to open the shared-memory state file '%s' (Win32 error %lu)",
                    path, ::GetLastError());
                return false;
            }
            mapping = ::CreateFileMappingA(file, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(totalBytes), nullptr);
            if (mapping == nullptr)
            {
                BridgeLogError("Failed to create the file mapping for '%s' (%llu bytes, Win32 error %lu)",
                    path, totalBytes, ::GetLastError());
                ::CloseHandle(file);
                return false;
            }
        }

        void* view = ::MapViewOfFile(mapping, FILE_MAP_READ | FILE_MAP_WRITE, 0, 0, static_cast<SIZE_T>(totalBytes));
        if (view == nullptr)
        {
            BridgeLogError("Failed to map the view of the state channel '%s' (Win32 error %lu)", path, ::GetLastError());
            ::CloseHandle(mapping);
            if (file != INVALID_HANDLE_VALUE)
            {
                ::CloseHandle(file);
            }
            return false;
        }

        m_fileHandle = (file != INVALID_HANDLE_VALUE) ? file : nullptr;
        m_mappingHandle = mapping;
        m_mappedView = static_cast<unsigned char*>(view);
        m_mappedBytes = totalBytes;
        m_slots = slotCount;
        m_slotBytes = slotBytes;
        m_lastSequence = 0;
        m_gateArmed = false;
        m_droppingFrames = false;
        // Same stale-frame guard as ResetSequenceGate: a pre-existing file may still carry
        // the previous run's last frame; the first accepted frame must have a sequence that
        // differs from this snapshot, so a fresh publisher restarting at 1 is not read as
        // a regression against the old run's tail.
        {
            const auto* header = reinterpret_cast<const volatile Protocol::ShmFileHeader*>(m_mappedView);
            m_resetBaselineSequence = header->writeSequence;
            m_awaitingFreshFrame = true;
        }
        m_path = path;

        // Validate-or-initialize, mirroring the Python channel's create-or-validate
        // semantics: an existing state header must describe exactly the advertised layout,
        // a file without one is initialized as an empty channel both ends can use.
        const auto* header = reinterpret_cast<const Protocol::ShmFileHeader*>(m_mappedView);
        const bool hasStateHeader =
            header->magic == Protocol::ShmFileMagic && header->version == Protocol::ShmLayoutVersion;
        if (hasStateHeader)
        {
            if (header->slotCount == slotCount && header->slotBytes == slotBytes)
            {
                BridgeLogInfo("Mapped the shared-memory state file '%s' (%llu bytes, %u slot(s) of %u payload bytes)",
                    path, totalBytes, slotCount, slotBytes);
                return true;
            }
            BridgeLogError("The shared-memory state file '%s' has %u slot(s) of %u bytes, expected %u slot(s) of %u",
                path, header->slotCount, header->slotBytes, slotCount, slotBytes);
            Close();
            return false;
        }

        if (m_fileHandle == nullptr)
        {
            // The named mapping exists but does not carry our layout: refuse it rather than
            // corrupting an object some other writer owns.
            BridgeLogError("The named file-mapping object '%s' does not carry a state-channel header; refusing to read it",
                path);
            Close();
            return false;
        }

        InitializeFreshFile();
        BridgeLogInfo("Created and initialized the shared-memory state file '%s' (%llu bytes, %u slot(s) of %u payload bytes)",
            path, totalBytes, slotCount, slotBytes);
        return true;
    }

    void SceneStateReceiver::InitializeFreshFile()
    {
        // Same empty state the Python channel writes for a fresh file: header with
        // writeSequence 0 / activeSlot 0, and trailers with zero sequence and zero payload -
        // a state every reader correctly reports as "no frame yet", because no real frame is
        // ever empty.
        auto* header = reinterpret_cast<Protocol::ShmFileHeader*>(m_mappedView);
        header->magic = Protocol::ShmFileMagic;
        header->version = Protocol::ShmLayoutVersion;
        header->slotCount = static_cast<AZ::u16>(m_slots);
        header->slotBytes = m_slotBytes;
        header->reserved = 0;
        header->writeSequence = 0;
        header->activeSlot = 0;
        header->pad = 0;

        const AZ::u64 slotStride = m_slotBytes + sizeof(Protocol::ShmSlotTrailer);
        for (AZ::u32 slot = 0; slot < m_slots; ++slot)
        {
            const AZ::u64 trailerOffset = sizeof(Protocol::ShmFileHeader) + slot * slotStride + m_slotBytes;
            auto* trailer = reinterpret_cast<Protocol::ShmSlotTrailer*>(m_mappedView + trailerOffset);
            trailer->magic = Protocol::ShmSlotMagic;
            trailer->sequence = 0;
            trailer->payloadBytes = 0;
        }
    }

    SceneStateReceiver::ReadResult SceneStateReceiver::ReadLatest(StateFrame& outFrame)
    {
        if (m_mappedView == nullptr)
        {
            return ReadResult::NoChannel;
        }

        // Drops log only when the channel first transitions into a dropping state; a
        // persistent fault must not flood the log once per frame.
        auto dropFrame = [this](const char* reason) -> ReadResult
        {
            if (!m_droppingFrames)
            {
                BridgeLogWarning("Dropping state frames from '%s': %s (further drops stay silent until recovery)",
                    m_path.c_str(), reason);
                m_droppingFrames = true;
            }
            return ReadResult::DroppedFrame;
        };

        // Read order: header snapshot first - everything below must agree with THIS snapshot.
        //
        // The header is published by another process behind the C++ abstract machine's
        // back, so every field is read through a volatile lvalue into a local exactly once -
        // a genuine load the optimizer cannot cache, coalesce or reorder with the payload
        // and trailer reads below - and the acquire fence pins every later slot/payload
        // read below the snapshot: MSVC must not hoist payload or trailer reads outside
        // (above) the header read. The Python writer needs no matching barrier: its stores
        // pass through opaque C calls (struct.pack_into / memoryview stores) that cannot
        // be reordered, and x86-64 TSO delivers them in program order - the asymmetry is
        // deliberate, the reader carries the ordering obligation.
        const volatile Protocol::ShmFileHeader* header =
            reinterpret_cast<const volatile Protocol::ShmFileHeader*>(m_mappedView);
        const AZ::u32 fileMagic = header->magic;
        const AZ::u16 fileVersion = header->version;
        const AZ::u32 fileSlots = header->slotCount;
        const AZ::u32 fileSlotBytes = header->slotBytes;
        const AZ::u64 fileWriteSequence = header->writeSequence;
        const AZ::u32 fileActiveSlot = header->activeSlot;
        AZStd::atomic_thread_fence(AZStd::memory_order_acquire);

        if (fileMagic != Protocol::ShmFileMagic || fileVersion != Protocol::ShmLayoutVersion)
        {
            return dropFrame("the state-file header magic or version does not match this bridge");
        }
        if (fileSlots != m_slots || fileSlotBytes != m_slotBytes)
        {
            return dropFrame("the state-file layout changed underneath the bridge");
        }
        if (fileActiveSlot >= fileSlots)
        {
            // A torn header write can point anywhere; treat it as no usable frame.
            return dropFrame("the active slot index is out of range");
        }

        const AZ::u64 slotStride = fileSlotBytes + sizeof(Protocol::ShmSlotTrailer);
        const AZ::u64 slotOffset = sizeof(Protocol::ShmFileHeader) + static_cast<AZ::u64>(fileActiveSlot) * slotStride;
        const AZ::u64 trailerOffset = slotOffset + fileSlotBytes;
        if (trailerOffset + sizeof(Protocol::ShmSlotTrailer) > m_mappedBytes)
        {
            return dropFrame("the slot trailer lies outside the mapped view");
        }

        // Trailer first read: volatile lvalues again, so the load is genuine and stays
        // ordered with the header snapshot above.
        const volatile Protocol::ShmSlotTrailer* trailer =
            reinterpret_cast<const volatile Protocol::ShmSlotTrailer*>(m_mappedView + trailerOffset);
        const AZ::u32 trailerMagic = trailer->magic;
        const AZ::u64 trailerSequence = trailer->sequence;
        const AZ::u32 trailerPayloadBytes = trailer->payloadBytes;

        if (trailerMagic != Protocol::ShmSlotMagic)
        {
            return dropFrame("the slot trailer magic does not match");
        }
        if (trailerSequence != fileWriteSequence)
        {
            return dropFrame("the slot trailer predates or postdates the header snapshot (torn write)");
        }
        if (trailerPayloadBytes == 0)
        {
            if (fileWriteSequence == 0 && trailerSequence == 0)
            {
                // Fresh channel: header and trailer still carry their initialization
                // values, nothing has ever been published - the documented "no frame
                // yet" state, silently skipped rather than logged as a fault.
                return ReadResult::NoNewFrame;
            }
            return dropFrame("the slot payload size is empty (never initialized or corrupt)");
        }
        if (trailerPayloadBytes > fileSlotBytes)
        {
            return dropFrame("the slot payload size is oversized (corrupt)");
        }

        const auto* frameHeader = reinterpret_cast<const Protocol::StateFrameHeader*>(m_mappedView + slotOffset);
        if (frameHeader->magic != Protocol::StateFrameMagic)
        {
            return dropFrame("the state-frame magic does not match");
        }
        if (frameHeader->version != Protocol::StateFrameVersion)
        {
            return dropFrame("the state-frame protocol version is not implemented");
        }
        const AZ::u64 expectedFrameBytes = sizeof(Protocol::StateFrameHeader) +
            static_cast<AZ::u64>(frameHeader->objectCount) * sizeof(Protocol::ObjectStateRecord);
        if (expectedFrameBytes != trailerPayloadBytes)
        {
            return dropFrame("the frame length does not match its object count");
        }

        // Sequence gate: while armed, a repeat means an idle writer (nothing new to apply)
        // and a regression means a stale or bogus slot (dropped). Disarmed - after Open or
        // a scene_reset - the next frame is accepted whatever its sequence and the gate
        // re-arms with it: the Python publisher restarts its sequence at 1 after a reset
        // and must not be read as a regression.
        if (m_awaitingFreshFrame)
        {
            // Post-reset/open stale-frame guard: a frame still at the pre-reset snapshot's
            // sequence is the old run's tail replayed by an idle file - skipped silently,
            // exactly like the equal-sequence idle case below. The first frame at any other
            // sequence is genuinely new and clears the guard.
            if (frameHeader->sequence == m_resetBaselineSequence)
            {
                return ReadResult::NoNewFrame;
            }
            m_awaitingFreshFrame = false;
        }
        if (m_gateArmed)
        {
            if (frameHeader->sequence == m_lastSequence)
            {
                // Same frame as the last tick: the writer is idle, nothing new to apply.
                return ReadResult::NoNewFrame;
            }
            if (frameHeader->sequence < m_lastSequence)
            {
                return dropFrame("the frame sequence regressed");
            }
        }

        // Payload copy: memcpy keeps the read safe against the unaligned packed layout.
        // The frame is committed only after the trailer re-read below still agrees.
        const AZ::u32 objectCount = frameHeader->objectCount;
        outFrame.records.resize(objectCount);
        if (objectCount > 0)
        {
            memcpy(outFrame.records.data(), frameHeader + 1,
                static_cast<size_t>(objectCount) * sizeof(Protocol::ObjectStateRecord));
        }

        // Trailer re-read: the writer publishes payload -> trailer -> header, so the first
        // trailer read alone leaves a torn-write window roughly one write wide - a payload
        // store can land while the copy is in flight and still validate. The acq_rel fence
        // pins the copy above and the re-read below, and the volatile re-read is a genuine
        // second load: if the slot's trailer sequence changed while the payload was being
        // read, the copy is torn and this frame is discarded undecoded - the residual
        // window is the fenced gap around the copy, three orders of magnitude narrower.
        // The Python reference read_latest applies the same re-read; both ends of the
        // protocol agree.
        AZStd::atomic_thread_fence(AZStd::memory_order_acq_rel);
        if (trailer->sequence != trailerSequence)
        {
            return dropFrame("the slot's trailer changed while its payload was read (torn write)");
        }

        // Commit: only now does the frame exist for the caller.
        outFrame.sequence = frameHeader->sequence;
        outFrame.simTime = frameHeader->simTime;
        outFrame.publishTimeMs = frameHeader->publishTimeMs;
        m_lastSequence = frameHeader->sequence;
        m_gateArmed = true;

        if (m_droppingFrames)
        {
            BridgeLogInfo("State frames from '%s' recovered at sequence %llu", m_path.c_str(),
                static_cast<unsigned long long>(frameHeader->sequence));
            m_droppingFrames = false;
        }
        return ReadResult::FrameRead;
    }

    void SceneStateReceiver::ResetSequenceGate()
    {
        // scene_reset pairing: a reset publisher restarts its frame sequence (Python starts
        // at 1 again), so the armed gate must not read the restart as a regression. Disarm:
        // the next frame is accepted from any sequence, and the gate re-arms with it. The
        // drop-episode guard resets alongside, so a fresh post-reset fault logs anew.
        //
        // Stale-frame guard: the file still holds the PRE-RESET run's last frame, and the
        // very next read would otherwise accept it and re-arm the gate at the old sequence -
        // after which every restarted frame (sequence 1, 2, ...) reads as a regression and
        // the viewport freezes forever. Snapshot the current write sequence as a baseline
        // and skip frames at exactly that sequence until a different sequence appears; the
        // first genuinely new frame clears the guard and arms the gate with its own value.
        if (m_mappedView != nullptr)
        {
            const auto* header = reinterpret_cast<const volatile Protocol::ShmFileHeader*>(m_mappedView);
            m_resetBaselineSequence = header->writeSequence;
            m_awaitingFreshFrame = true;
        }
        else
        {
            // No channel: nothing is stale, the guard is pointless; Open disarms anyway.
            m_awaitingFreshFrame = false;
            m_resetBaselineSequence = 0;
        }
        m_lastSequence = 0;
        m_gateArmed = false;
        m_droppingFrames = false;
    }
} // namespace IsaacLabBridge
