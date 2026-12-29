/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#pragma once

#include <AzCore/std/containers/vector.h>
#include <AzCore/std/parallel/mutex.h>
#include <AzCore/std/string/string.h>
#include <AzFramework/Input/Events/InputChannelEventListener.h>

namespace IsaacLabBridge
{
    //! Forwards viewport keyboard shortcuts to the Isaac Lab Python client as control
    //! messages: P toggles pause and sends {"type":"pause","value":<new state>}, R sends
    //! {"type":"reset_request"} - exactly the shapes the Python visualizer's
    //! _apply_control_message applies.
    //!
    //! Bus precedent: the DefaultLevel fly camera consumes keyboard input through
    //! AzFramework::InputChannelEventListener, and its camera controls work in the game
    //! launcher, so the forwarder listens on the same notification bus. An inclusion
    //! filter admits only the two shortcut channels, the handler never consumes an
    //! event, and the fly camera's own bindings (W/A/S/D/E/Q plus mouse) do not overlap
    //! P or R, so the two listeners coexist without interference.
    //!
    //! Thread model: OnInputChannelEventFiltered runs on the main thread and only pushes
    //! an already-serialized JSON line into a mutex-guarded queue - it never touches a
    //! socket. The control-channel listener thread (the socket's sole owner) drains the
    //! queue from its existing 200 ms poll loop and either sends the messages to the
    //! connected client or, with no client connected, drops them and warns once.
    class InputForwarder final
        : public AzFramework::InputChannelEventListener
    {
    public:
        InputForwarder();
        ~InputForwarder();

        InputForwarder(const InputForwarder&) = delete;
        InputForwarder& operator=(const InputForwarder&) = delete;

        //! Connects to the input notification bus (main thread).
        void Activate();
        //! Disconnects from the input notification bus (main thread); queued messages stay queued.
        void Deactivate();

        //! Returns whether at least one shortcut message is queued; the listener
        //! thread's cheap per-poll check before a full drain.
        bool HasQueuedMessages() const;

        //! Atomically takes every queued shortcut message, oldest first. Called by the
        //! control-channel listener thread, which either sends or drops the batch.
        AZStd::vector<AZStd::string> DrainQueuedMessages();

    private:
        ////////////////////////////////////////////////////////////////////////
        // AzFramework::InputChannelEventListener interface implementation
        bool OnInputChannelEventFiltered(const AzFramework::InputChannel& inputChannel) override;
        ////////////////////////////////////////////////////////////////////////

        void QueueMessage(AZStd::string message);

        mutable AZStd::mutex m_queueMutex; //!< Guards m_queuedMessages across the main and listener threads.
        AZStd::vector<AZStd::string> m_queuedMessages; //!< Serialized JSON messages (no newline), oldest first.

        //! Local pause state: the P key flips it and the message carries the new value,
        //! so the O3DE and Python sides agree by construction - the Python side only
        //! applies the value it receives.
        bool m_pauseToggled = false;
    };
} // namespace IsaacLabBridge
