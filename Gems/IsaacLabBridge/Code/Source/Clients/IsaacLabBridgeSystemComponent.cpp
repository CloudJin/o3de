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
#include <AzCore/JSON/document.h>
#include <AzCore/JSON/stringbuffer.h>
#include <AzCore/JSON/writer.h>
#include <AzCore/Serialization/SerializeContext.h>
#include <AzCore/Socket/AzSocket.h>
#include <AzCore/std/string/string.h>

#include <cstdarg>
#include <cstdio>

namespace IsaacLabBridge
{
    namespace
    {
        // Control-channel endpoint; must match transport.DEFAULT_CONTROL_PORT on the Python side.
        constexpr AZ::u16 ControlChannelPort = 7432;
        constexpr const char* ControlChannelHost = "127.0.0.1";

        // Wire protocol version this bridge implements; must stay in sync with
        // isaaclab_o3de.bridge.protocol (snake_case field names, newline framing).
        constexpr AZ::s32 SupportedProtocolVersion = 1;

        // How long a single socket poll waits before re-checking the stop flag. Every wait in
        // the listener uses this poll interval, so deactivation joins the thread within one
        // interval instead of blocking on a kernel socket call.
        constexpr AZ::s32 SocketPollMicroseconds = 200000;

        // One liveness heartbeat per 300 polls = one line every ~60 s of idle accepting. Quiet
        // enough not to spam long-running sessions, still greppable as a liveness marker.
        constexpr AZ::u32 ListenerHeartbeatPollInterval = 300;

        constexpr const char* LogWindow = "IsaacLabBridge";

        // Diagnostic durability: the launcher runs with stdout redirected to a file, and smoke
        // runs terminate it with taskkill /F. The C runtime fully buffers redirected stdout,
        // so the buffered tail - historically exactly the lines showing why the control
        // channel died - was lost on force-kill. Every listener log line therefore flushes
        // stdout immediately; at a few lines per second worst case, the cost is negligible.
        void BridgeLogInfo(const char* format, ...)
        {
            char buffer[2048];
            va_list args;
            va_start(args, format);
            azvsnprintf(buffer, AZ_ARRAY_SIZE(buffer), format, args);
            va_end(args);
            AZ_Info(LogWindow, "%s", buffer);
            fflush(stdout);
        }

        void BridgeLogWarning(const char* format, ...)
        {
            char buffer[2048];
            va_list args;
            va_start(args, format);
            azvsnprintf(buffer, AZ_ARRAY_SIZE(buffer), format, args);
            va_end(args);
            AZ_Warning(LogWindow, false, "%s", buffer);
            fflush(stdout);
        }

        void BridgeLogError(const char* format, ...)
        {
            char buffer[2048];
            va_list args;
            va_start(args, format);
            azvsnprintf(buffer, AZ_ARRAY_SIZE(buffer), format, args);
            va_end(args);
            AZ_Error(LogWindow, false, "%s", buffer);
            fflush(stdout);
        }
    }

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
        BridgeLogInfo("System component activated");
        IsaacLabBridgeRequestBus::Handler::BusConnect();
        AZ::TickBus::Handler::BusConnect();

        if (m_listenerThread.joinable())
        {
            // Should not happen: Activate/Deactivate are paired by the component application.
            BridgeLogError("Control-channel listener is already running; refusing to start a second thread");
            return;
        }

        // P0: start the localhost TCP listener the Isaac Lab Python client connects to.
        m_stopRequested.store(false);
        AZStd::thread_desc threadDesc;
        threadDesc.m_name = "IsaacLabBridgeListener";
        m_listenerThread = AZStd::thread(threadDesc, [this] { ListenForControlConnections(); });
    }

    void IsaacLabBridgeSystemComponent::Deactivate()
    {
        AZ::TickBus::Handler::BusDisconnect();
        IsaacLabBridgeRequestBus::Handler::BusDisconnect();

        if (m_listenerThread.joinable())
        {
            // Every socket wait in the listener is a short poll (SocketPollMicroseconds), so the
            // thread observes the stop flag and exits within one poll interval. All sockets are
            // created and closed inside the listener thread, so this join cannot race a close.
            m_stopRequested.store(true);
            m_listenerThread.join();
            BridgeLogInfo("Control-channel listener stopped");
        }
    }

    void IsaacLabBridgeSystemComponent::OnTick([[maybe_unused]] float deltaTime, [[maybe_unused]] AZ::ScriptTimePoint time)
    {
    }

    void IsaacLabBridgeSystemComponent::ListenForControlConnections()
    {
        BridgeLogInfo("Listener thread starting");

        // AzSock requires a matching Startup/Cleanup pair. On Windows WSAStartup is reference
        // counted and the AZ framework may already have called it, so calling it again is safe.
        AZ::s32 result = AZ::AzSock::Startup();
        BridgeLogInfo("Listener thread: AzSock::Startup returned %d (%s)",
            result, AZ::AzSock::GetStringForError(result));
        if (AZ::AzSock::SocketErrorOccured(result))
        {
            BridgeLogError("AzSock::Startup failed: %s", AZ::AzSock::GetStringForError(result));
            return;
        }

        AZSOCKET listenSocket = AZ::AzSock::Socket();
        if (!AZ::AzSock::IsAzSocketValid(listenSocket))
        {
            BridgeLogError("Failed to create the control-channel listen socket: %s (%d)",
                AZ::AzSock::GetStringForError(static_cast<AZ::s32>(listenSocket)), static_cast<AZ::s32>(listenSocket));
            AZ::AzSock::Cleanup();
            return;
        }
        BridgeLogInfo("Listener thread: listen socket created, handle %d", static_cast<AZ::s32>(listenSocket));

        const AZ::s32 reuseAddrResult = AZ::AzSock::SetSocketOption(listenSocket, AZ::AzSock::AzSocketOption::REUSEADDR, true);
        if (AZ::AzSock::SocketErrorOccured(reuseAddrResult))
        {
            BridgeLogWarning("SetSocketOption(REUSEADDR) failed on the control channel: %s (%d); continuing",
                AZ::AzSock::GetStringForError(reuseAddrResult), reuseAddrResult);
        }

        AZ::AzSock::AzSocketAddress listenAddress;
        if (!listenAddress.SetAddress(ControlChannelHost, ControlChannelPort))
        {
            BridgeLogError("Failed to resolve control-channel address %s:%u",
                ControlChannelHost, static_cast<AZ::u32>(ControlChannelPort));
            AZ::AzSock::CloseSocket(listenSocket);
            AZ::AzSock::Cleanup();
            return;
        }

        result = AZ::AzSock::Bind(listenSocket, listenAddress);
        if (AZ::AzSock::SocketErrorOccured(result))
        {
            BridgeLogError("Failed to bind the control channel to %s:%u: %s (%d)",
                ControlChannelHost, static_cast<AZ::u32>(ControlChannelPort),
                AZ::AzSock::GetStringForError(result), result);
            AZ::AzSock::CloseSocket(listenSocket);
            AZ::AzSock::Cleanup();
            return;
        }

        result = AZ::AzSock::Listen(listenSocket, 1);
        if (AZ::AzSock::SocketErrorOccured(result))
        {
            BridgeLogError("Failed to listen on the control channel: %s (%d)",
                AZ::AzSock::GetStringForError(result), result);
            AZ::AzSock::CloseSocket(listenSocket);
            AZ::AzSock::Cleanup();
            return;
        }

        BridgeLogInfo("Control channel listening on %s:%u", ControlChannelHost,
            static_cast<AZ::u32>(ControlChannelPort));

        // P0 limitation: exactly one client connection is served, and after that connection
        // ends the listener exits instead of accepting a new client. Multi-client support and
        // reconnect handling are deferred to P1.
        bool connectionServed = false;
        AZ::u32 pollCount = 0;
        while (!connectionServed && !m_stopRequested.load())
        {
            const SocketWaitResult waitResult = WaitUntilReadableOrStop(listenSocket);
            ++pollCount;
            if (waitResult == SocketWaitResult::Timeout)
            {
                if (pollCount % ListenerHeartbeatPollInterval == 0)
                {
                    BridgeLogInfo("listener alive, poll %u (listen socket handle %d)",
                        pollCount, static_cast<AZ::s32>(listenSocket));
                }
                continue;
            }
            if (waitResult != SocketWaitResult::Readable)
            {
                break;
            }

            AZ::AzSock::AzSocketAddress peerAddress;
            AZSOCKET connectionSocket = AZ::AzSock::Accept(listenSocket, peerAddress);
            if (!AZ::AzSock::IsAzSocketValid(connectionSocket))
            {
                BridgeLogError("Accept failed on the control channel: %s (%d)",
                    AZ::AzSock::GetStringForError(static_cast<AZ::s32>(connectionSocket)),
                    static_cast<AZ::s32>(connectionSocket));
                break;
            }

            BridgeLogInfo("Control channel accepted a client connection from %s",
                peerAddress.GetAddress().c_str());
            AZ::AzSock::EnableTCPNoDelay(connectionSocket, true);

            // Follow the engine's single-accept precedent (AssetProcessorConnection::ListenThread):
            // once the one P0 client is connected, the listen socket is no longer needed.
            AZ::AzSock::CloseSocket(listenSocket);
            listenSocket = AZ_SOCKET_INVALID;

            ServeControlConnection(connectionSocket);
            connectionServed = true;
        }

        if (AZ::AzSock::IsAzSocketValid(listenSocket))
        {
            AZ::AzSock::CloseSocket(listenSocket);
        }
        AZ::AzSock::Cleanup();
        BridgeLogInfo("Control-channel listener thread exiting");
    }

    void IsaacLabBridgeSystemComponent::ServeControlConnection(AZSOCKET connectionSocket)
    {
        AZStd::string pendingLine;
        char chunk[4096];

        while (!m_stopRequested.load())
        {
            const SocketWaitResult waitResult = WaitUntilReadableOrStop(connectionSocket);
            if (waitResult == SocketWaitResult::Timeout)
            {
                // An idle control connection is normal: the Python client only speaks when a
                // heartbeat (every 2 s) or a real message is due, so idle polls must keep
                // waiting. Only an error, a stop request, or a peer disconnect ends the session.
                continue;
            }
            if (waitResult != SocketWaitResult::Readable)
            {
                if (waitResult == SocketWaitResult::Error)
                {
                    BridgeLogError("Control-channel socket poll failed; dropping the connection");
                }
                break;
            }

            const AZ::s32 received = AZ::AzSock::Recv(connectionSocket, chunk, static_cast<AZ::s32>(sizeof(chunk)), 0);
            if (received == 0)
            {
                BridgeLogInfo("Control-channel peer disconnected");
                break;
            }
            if (AZ::AzSock::SocketErrorOccured(received))
            {
                BridgeLogError("Control-channel receive failed: %s (%d)",
                    AZ::AzSock::GetStringForError(received), received);
                break;
            }

            pendingLine.append(chunk, static_cast<size_t>(received));

            // Drain every complete newline-terminated message currently buffered.
            size_t newlinePos = pendingLine.find('\n');
            while (newlinePos != AZStd::string::npos)
            {
                AZStd::string line(pendingLine.substr(0, newlinePos));
                pendingLine.erase(0, newlinePos + 1);
                if (!line.empty() && line.back() == '\r')
                {
                    // Tolerate CRLF line endings.
                    line.erase(line.size() - 1);
                }
                if (!line.empty() && !HandleControlLine(connectionSocket, line))
                {
                    // The peer requested shutdown (or the reply send failed); close now.
                    AZ::AzSock::Shutdown(connectionSocket, SD_BOTH);
                    AZ::AzSock::CloseSocket(connectionSocket);
                    BridgeLogInfo("Control channel closed after shutdown request");
                    return;
                }
                newlinePos = pendingLine.find('\n');
            }
        }

        AZ::AzSock::Shutdown(connectionSocket, SD_BOTH);
        AZ::AzSock::CloseSocket(connectionSocket);
        BridgeLogInfo("Control-channel connection closed");
    }

    bool IsaacLabBridgeSystemComponent::HandleControlLine(AZSOCKET connectionSocket, const AZStd::string& line)
    {
        rapidjson::Document message;
        message.Parse(line.c_str());
        if (message.HasParseError() || !message.IsObject())
        {
            // A malformed line is skipped without dropping the connection.
            BridgeLogError("Discarding malformed control message (%zu bytes, parse error at offset %zu)",
                line.size(), message.GetErrorOffset());
            return true;
        }

        const rapidjson::Value::MemberIterator typeMember = message.FindMember("type");
        if (typeMember == message.MemberEnd() || !typeMember->value.IsString())
        {
            BridgeLogError("Discarding control message without a string 'type' field (%zu bytes)",
                line.size());
            return true;
        }
        AZStd::string messageType;
        messageType.assign(typeMember->value.GetString(), typeMember->value.GetStringLength());

        if (messageType == "heartbeat" || messageType == "state_frame")
        {
            // Protocol no-echo rule: the Python client does not drain its receive buffer in the
            // steady state, so echoing heartbeat or state_frame messages would fill the socket
            // buffers and wedge the control channel. Consume them silently.
            BridgeLogInfo("Received '%s' control message (%zu bytes); no reply per protocol",
                messageType.c_str(), line.size());
            return true;
        }

        if (messageType == "handshake_request")
        {
            const char* clientName = "unknown";
            const rapidjson::Value::MemberIterator clientMember = message.FindMember("client");
            if (clientMember != message.MemberEnd() && clientMember->value.IsString())
            {
                clientName = clientMember->value.GetString();
            }
            BridgeLogInfo("Received handshake request from client '%s'", clientName);

            AZ::s32 requestedProtocolVersion = SupportedProtocolVersion;
            const rapidjson::Value::MemberIterator versionMember = message.FindMember("protocol_version");
            if (versionMember != message.MemberEnd() && versionMember->value.IsInt())
            {
                requestedProtocolVersion = versionMember->value.GetInt();
            }
            if (requestedProtocolVersion != SupportedProtocolVersion)
            {
                BridgeLogWarning("Handshake requested protocol version %d; this bridge implements %d",
                    requestedProtocolVersion, SupportedProtocolVersion);
            }

            // P0 echoes the requested version and accepts every handshake; the single-version
            // Python client validates the echoed value on its side. Real version negotiation
            // is deferred to P1.
            rapidjson::StringBuffer buffer;
            rapidjson::Writer<rapidjson::StringBuffer> writer(buffer);
            writer.StartObject();
            writer.Key("type");
            writer.String("handshake_response");
            writer.Key("protocol_version");
            writer.Int(requestedProtocolVersion);
            writer.Key("server");
            writer.String("o3de");
            writer.Key("accepted");
            writer.Bool(true);
            writer.EndObject();

            BridgeLogInfo("Sending handshake response (protocol_version=%d, server=o3de, accepted=true)",
                requestedProtocolVersion);
            AZStd::string response;
            response.assign(buffer.GetString(), buffer.GetSize());
            response.push_back('\n');
            return SendControlMessage(connectionSocket, response);
        }

        if (messageType == "shutdown")
        {
            BridgeLogInfo("Received shutdown request; closing the control channel");
            return false;
        }

        // Unknown control message: echo it back unchanged per the P0 echo-channel contract.
        BridgeLogInfo("Echoing control message of type '%s' (%zu bytes)", messageType.c_str(), line.size());
        AZStd::string echo(line);
        echo.push_back('\n');
        return SendControlMessage(connectionSocket, echo);
    }

    bool IsaacLabBridgeSystemComponent::SendControlMessage(AZSOCKET connectionSocket, const AZStd::string& message)
    {
        const char* remainingData = message.c_str();
        AZ::s32 remainingSize = static_cast<AZ::s32>(message.size());
        while (remainingSize > 0)
        {
            const AZ::s32 sent = AZ::AzSock::Send(connectionSocket, remainingData, remainingSize, 0);
            if (AZ::AzSock::SocketErrorOccured(sent))
            {
                BridgeLogError("Control-channel send failed: %s (%d)",
                    AZ::AzSock::GetStringForError(sent), sent);
                return false;
            }
            remainingData += sent;
            remainingSize -= sent;
        }
        return true;
    }

    IsaacLabBridgeSystemComponent::SocketWaitResult IsaacLabBridgeSystemComponent::WaitUntilReadableOrStop(AZSOCKET socket)
    {
        AZTIMEVAL timeout;
        timeout.tv_sec = 0;
        timeout.tv_usec = SocketPollMicroseconds;

        const AZ::s32 result = AZ::AzSock::IsRecvPending(socket, &timeout);
        if (result > 0)
        {
            return SocketWaitResult::Readable;
        }
        if (result == 0)
        {
            return SocketWaitResult::Timeout;
        }
        if (m_stopRequested.load())
        {
            // A socket-layer failure during teardown is expected as the connection drops.
            BridgeLogInfo("Socket layer reported %s (%d) on socket %d during stop; treating as stop request",
                AZ::AzSock::GetStringForError(result), result, static_cast<AZ::s32>(socket));
            return SocketWaitResult::StopRequested;
        }
        BridgeLogError("Control-channel socket poll failed on socket %d: %s (%d)",
            static_cast<AZ::s32>(socket), AZ::AzSock::GetStringForError(result), result);
        return SocketWaitResult::Error;
    }

} // namespace IsaacLabBridge
