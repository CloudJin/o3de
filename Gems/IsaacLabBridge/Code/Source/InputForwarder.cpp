/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <IsaacLabBridge/InputForwarder.h>

#include "BridgeLogging.h"

#include <AzCore/JSON/stringbuffer.h>
#include <AzCore/JSON/writer.h>
#include <AzCore/std/parallel/lock.h>
#include <AzCore/std/smart_ptr/make_shared.h>
#include <AzFramework/Input/Channels/InputChannelId.h>
#include <AzFramework/Input/Devices/Keyboard/InputDeviceKeyboard.h>
#include <AzFramework/Input/Events/InputChannelEventFilter.h>

namespace IsaacLabBridge
{
    namespace
    {
        // Serializes one shortcut message as a single JSON object (without the newline
        // terminator - the socket send path appends it, exactly like the handshake and
        // echo replies are framed). The shapes match what the Python visualizer's
        // _apply_control_message expects: {"type":"pause","value":<bool>} and
        // {"type":"reset_request"}.
        AZStd::string SerializePauseMessage(bool pause)
        {
            rapidjson::StringBuffer buffer;
            rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
            writer.StartObject();
            writer.Key("type");
            writer.String("pause");
            writer.Key("value");
            writer.Bool(pause);
            writer.EndObject();

            AZStd::string message;
            message.assign(buffer.GetString(), buffer.GetSize());
            return message;
        }

        AZStd::string SerializeResetMessage()
        {
            rapidjson::StringBuffer buffer;
            rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
            writer.StartObject();
            writer.Key("type");
            writer.String("reset_request");
            writer.EndObject();

            AZStd::string message;
            message.assign(buffer.GetString(), buffer.GetSize());
            return message;
        }
    }

    InputForwarder::InputForwarder()
    {
        // Admit only the two shortcut channels: every other input event (mouse motion,
        // camera keys, auto-repeat, releases) is filtered out before it reaches
        // OnInputChannelEventFiltered. This mirrors the fly camera's listener, which
        // receives every event but ignores all but its own bindings.
        //
        // NOTE (P1 known issue): in the GameLauncher this listener receives no events even
        // at debug priority with the filter removed, while the DefaultLevel fly camera on
        // the same InputChannelNotificationBus works. The delivery gap is engine-level
        // (input context capture or launcher input plumbing), not this filter; see the
        // Task 1.5 record in docs/plans/2026-10-27-o3de-visualizer-renderer.md before
        // touching this.
        AZStd::shared_ptr<AzFramework::InputChannelEventFilterInclusionList> filter =
            AZStd::make_shared<AzFramework::InputChannelEventFilterInclusionList>();
        filter->IncludeChannelName(AzFramework::InputDeviceKeyboard::Key::AlphanumericP.GetNameCrc32());
        filter->IncludeChannelName(AzFramework::InputDeviceKeyboard::Key::AlphanumericR.GetNameCrc32());
        SetFilter(filter);
    }

    InputForwarder::~InputForwarder()
    {
        // The base listener does not disconnect on destruction; pair the connect here in
        // case a Deactivate was missed (BusDisconnect is a no-op when not connected).
        Disconnect();
    }

    void InputForwarder::Activate()
    {
        Connect();
    }

    void InputForwarder::Deactivate()
    {
        Disconnect();
    }

    bool InputForwarder::HasQueuedMessages() const
    {
        AZStd::lock_guard<AZStd::mutex> lock(m_queueMutex);
        return !m_queuedMessages.empty();
    }

    AZStd::vector<AZStd::string> InputForwarder::DrainQueuedMessages()
    {
        AZStd::vector<AZStd::string> messages;
        AZStd::lock_guard<AZStd::mutex> lock(m_queueMutex);
        messages.swap(m_queuedMessages);
        return messages;
    }

    bool InputForwarder::OnInputChannelEventFiltered(const AzFramework::InputChannel& inputChannel)
    {
        // One message per physical press: 'Began' fires exactly once per press, while
        // auto-repeat produces 'Updated' and the release produces 'Ended' events.
        if (!inputChannel.IsStateBegan())
        {
            return false;
        }

        const AzFramework::InputChannelId& channelId = inputChannel.GetInputChannelId();
        if (channelId == AzFramework::InputDeviceKeyboard::Key::AlphanumericP)
        {
            // The local state flips first, then the message carries the new value - the
            // Python side only applies the value it receives, so both ends agree.
            m_pauseToggled = !m_pauseToggled;
            QueueMessage(SerializePauseMessage(m_pauseToggled));
            BridgeLogInfo("Keyboard shortcut 'P' pressed; queueing pause=%s for the control channel",
                m_pauseToggled ? "true" : "false");
        }
        else
        {
            // The inclusion filter admits only P and R, so the only other 'Began'
            // keyboard channel that can reach here is R.
            QueueMessage(SerializeResetMessage());
            BridgeLogInfo("Keyboard shortcut 'R' pressed; queueing reset_request for the control channel");
        }

        // Never consume: the fly camera (and any other listener) still sees the event.
        return false;
    }

    void InputForwarder::QueueMessage(AZStd::string message)
    {
        AZStd::lock_guard<AZStd::mutex> lock(m_queueMutex);
        m_queuedMessages.push_back(AZStd::move(message));
    }
} // namespace IsaacLabBridge
