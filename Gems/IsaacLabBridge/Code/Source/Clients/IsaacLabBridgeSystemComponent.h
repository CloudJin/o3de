/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#pragma once

#include <AzCore/Component/Component.h>
#include <AzCore/Component/TickBus.h>
#include <AzCore/Socket/AzSocket.h>
#include <AzCore/std/parallel/atomic.h>
#include <AzCore/std/parallel/thread.h>
#include <AzCore/std/string/string.h>
#include <IsaacLabBridge/IsaacLabBridgeBus.h>

namespace IsaacLabBridge
{
    class IsaacLabBridgeSystemComponent
        : public AZ::Component
        , protected IsaacLabBridgeRequestBus::Handler
        , public AZ::TickBus::Handler
    {
    public:
        AZ_COMPONENT_DECL(IsaacLabBridgeSystemComponent);

        static void Reflect(AZ::ReflectContext* context);

        static void GetProvidedServices(AZ::ComponentDescriptor::DependencyArrayType& provided);
        static void GetIncompatibleServices(AZ::ComponentDescriptor::DependencyArrayType& incompatible);
        static void GetRequiredServices(AZ::ComponentDescriptor::DependencyArrayType& required);
        static void GetDependentServices(AZ::ComponentDescriptor::DependencyArrayType& dependent);

        IsaacLabBridgeSystemComponent();
        ~IsaacLabBridgeSystemComponent();

    protected:
        ////////////////////////////////////////////////////////////////////////
        // IsaacLabBridgeRequestBus interface implementation

        ////////////////////////////////////////////////////////////////////////

        ////////////////////////////////////////////////////////////////////////
        // AZ::Component interface implementation
        void Init() override;
        void Activate() override;
        void Deactivate() override;
        ////////////////////////////////////////////////////////////////////////

        ////////////////////////////////////////////////////////////////////////
        // AZTickBus interface implementation
        void OnTick(float deltaTime, AZ::ScriptTimePoint time) override;
        ////////////////////////////////////////////////////////////////////////

    private:
        // Control-channel listener (P0).
        //
        // Serves the newline-delimited JSON control protocol spoken by the Isaac Lab Python
        // client (isaaclab_o3de.bridge): answers handshake_request with handshake_response,
        // silently consumes heartbeat and state_frame messages (protocol no-echo rule), echoes
        // any other control message back unchanged, and closes the connection on shutdown.
        // The listener owns its sockets exclusively; they are created and closed inside the
        // listener thread, so shutdown never touches a socket from another thread.
        enum class SocketWaitResult
        {
            Readable, //!< Socket has data (or a pending connection) ready.
            Timeout, //!< No activity within the poll interval; keep waiting.
            StopRequested, //!< The component is deactivating; exit promptly.
            Error //!< The socket layer reported an error; exit.
        };

        void ListenForControlConnections();
        void ServeControlConnection(AZSOCKET connectionSocket);
        //! Handles one complete JSON line. Returns false when the connection should close.
        bool HandleControlLine(AZSOCKET connectionSocket, const AZStd::string& line);
        bool SendControlMessage(AZSOCKET connectionSocket, const AZStd::string& message);
        SocketWaitResult WaitUntilReadableOrStop(AZSOCKET socket);

        AZStd::thread m_listenerThread;
        AZStd::atomic_bool m_stopRequested{ false };
    };

} // namespace IsaacLabBridge
