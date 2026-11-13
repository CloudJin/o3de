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
#include <AzCore/Math/Vector3.h>
#include <AzCore/Socket/AzSocket.h>
#include <AzCore/std/parallel/atomic.h>
#include <AzCore/std/parallel/mutex.h>
#include <AzCore/std/parallel/thread.h>
#include <AzCore/std/optional.h>
#include <AzCore/std/smart_ptr/unique_ptr.h>
#include <AzCore/std/string/string.h>
#include <IsaacLabBridge/IsaacLabBridgeBus.h>
#include <IsaacLabBridge/CursorModeController.h>
#include <IsaacLabBridge/InputForwarder.h>
#include <IsaacLabBridge/RobotStateMapper.h>
#include <IsaacLabBridge/SceneStateReceiver.h>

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
        // Control-channel listener.
        //
        // Serves the newline-delimited JSON control protocol spoken by the Isaac Lab Python
        // client (isaaclab_o3de.bridge): answers handshake_request with handshake_response,
        // silently consumes heartbeat and state_frame messages (protocol no-echo rule),
        // parses load_scene messages into a pending scene request, echoes any other control
        // message back unchanged, and serves connections until the component deactivates -
        // after every connection ends (peer disconnect, shutdown request, or socket error,
        // each logged) the listener returns to accepting the next client.
        //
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
        //! Moves the viewport camera (entity "Camera") to the eye/target of a set_camera_view message.
        void ApplySetCameraView(const rapidjson::Document& document);
        bool SendControlMessage(AZSOCKET connectionSocket, const AZStd::string& message);
        SocketWaitResult WaitUntilReadableOrStop(AZSOCKET socket);

        // Outbound keyboard shortcuts (InputForwarder queue -> control socket).
        //
        // The forwarder's input handler runs on the main thread and only queues serialized
        // JSON lines; the socket belongs exclusively to the listener thread, which drains
        // the queue from its existing 200 ms poll loop - FlushQueuedShortcutMessages sends
        // over the live connection inside ServeControlConnection, and the accept loop's
        // DropQueuedShortcutMessages discards whatever was queued while no client was
        // connected, warning once per disconnected episode.
        bool FlushQueuedShortcutMessages(AZSOCKET connectionSocket);
        void DropQueuedShortcutMessages();

        // Scene loading and state application (main thread, driven by OnTick).
        //
        // The listener thread parses a load_scene message into a SceneLoadRequest and parks
        // it in a mutex-guarded pending slot; OnTick moves it out and applies it - entities
        // must be created and activated on the main thread, and the shared-memory state
        // channel is opened after the spawn. Every tick then pulls the newest complete state
        // frame and hands its records to the mapper.
        void ProcessPendingSceneLoad();
        void ReadAndApplyState();
        void QueuePendingSceneLoad(AZStd::unique_ptr<SceneLoadRequest> request);

        // set_camera_view is parsed on the listener thread and parked (newest wins); the main
        // thread moves the camera entity on the next tick. Camera follow sends one view per
        // published frame, so the move is logged on the first and every 300th application only.
        struct CameraView
        {
            AZ::Vector3 m_eye;
            AZ::Vector3 m_target;
        };
        void ProcessPendingCameraView();

        AZStd::thread m_listenerThread;
        AZStd::atomic_bool m_stopRequested{ false };

        InputForwarder m_inputForwarder; //!< Captures the P/R shortcuts (main thread) and queues outbound messages.

        //! Viewport cursor mode: visible (UI mode) until a click captures the cursor for
        //! free-look, Escape releases it back. Owns the startup restore that undoes the
        //! engine's default hidden game cursor on the first tick.
        CursorModeController m_cursorModeController;

        //! Listener-thread-only guard for the no-client drop warning: warns on the first
        //! drop of a disconnected episode and re-arms when the next client connects, so a
        //! held key cannot flood the log.
        bool m_shortcutDropWarned = false;

        //! Set by the listener thread when a scene_reset control message arrives; consumed
        //! by the main thread in ReadAndApplyState, because the sequence gate it clears is
        //! receiver state owned by the main thread.
        AZStd::atomic_bool m_sceneResetRequested{ false };

        AZStd::mutex m_pendingCameraViewMutex; //!< Guards m_pendingCameraView across threads.
        AZStd::optional<CameraView> m_pendingCameraView; //!< Newest set_camera_view awaiting the main thread.
        AZ::u64 m_appliedCameraViews = 0; //!< Main thread only: camera moves applied (log rate limit).

        AZStd::mutex m_pendingLoadSceneMutex; //!< Guards m_pendingLoadScene across threads.
        AZStd::unique_ptr<SceneLoadRequest> m_pendingLoadScene; //!< Parsed load_scene awaiting the main thread.

        RobotStateMapper m_stateMapper; //!< Spawns scene entities and applies per-frame state.
        SceneStateReceiver m_stateReceiver; //!< Reads the shared-memory state channel.
        SceneStateReceiver::StateFrame m_latestFrame; //!< Reused decode buffer (keeps its capacity across ticks).
    };

} // namespace IsaacLabBridge
