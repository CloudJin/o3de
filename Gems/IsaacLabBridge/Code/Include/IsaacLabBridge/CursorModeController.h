/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#pragma once

#include <AzFramework/Input/Buses/Notifications/RawInputNotificationBus_Windows.h>

namespace IsaacLabBridge
{
    //! Viewport cursor-mode controller: visible-and-free by default, captured on click,
    //! released on Escape.
    //!
    //! The GameLauncher boots with the system cursor hidden and clipped - CSystem::Init applies
    //! ConstrainedAndHidden to every non-editor, non-dedicated process - but this bridge viewport
    //! is a viewer with a normal window, so the desired default is the opposite: on the first
    //! engine tick this controller restores the cursor to UnconstrainedAndVisible (**UI mode**),
    //! where the fly camera stays inert (the AtomBridge fork gates free-look on the captured
    //! state) and clicks reach the window's UI. Any mouse button pressed inside the window
    //! switches to **capture mode** (ConstrainedAndHidden: free-look active); Escape switches
    //! back to UI mode.
    //!
    //! Input arrives through RawInputNotificationBusWindows rather than the InputChannel
    //! notification bus the P/R InputForwarder uses: that higher-level bus delivers nothing to
    //! this Gem's listeners inside the GameLauncher (P1 known issue, see the InputForwarder
    //! note), while the raw bus is the one the engine's own Windows mouse device consumes, so
    //! its delivery is proven. Raw input is dispatched from the window's WndProc on the main
    //! thread, matching this class's main-thread-only contract.
    class CursorModeController final
        : public AzFramework::RawInputNotificationBusWindows::Handler
    {
    public:
        CursorModeController() = default;
        ~CursorModeController();

        CursorModeController(const CursorModeController&) = delete;
        CursorModeController& operator=(const CursorModeController&) = delete;

        //! Connects the raw input listener. Main thread only.
        void Activate();

        //! Disconnects the raw input listener and, if the cursor is currently captured,
        //! releases it back to visible so a deactivating bridge never strands a hidden
        //! cursor. Idempotent.
        void Deactivate();

        //! Restores the visible cursor once, after the engine finished booting.
        //!
        //! Component activation runs before CSystem::Init hides the cursor, so the restore
        //! must happen later - call this from the system component's first engine tick.
        //! Repeated calls are no-ops; until the first call arrives, raw input toggles are
        //! suppressed so a click cannot flip modes before the startup state is settled.
        void RestoreVisibleCursorOnStartup();

    private:
        ////////////////////////////////////////////////////////////////////////
        // RawInputNotificationBusWindows
        void OnRawInputEvent(const RAWINPUT& rawInput) override;

        //! True while the system cursor is captured (hidden + constrained).
        static bool IsCursorCaptured();

        bool m_startupRestoreDone = false; //!< One-shot guard for RestoreVisibleCursorOnStartup.
    };
} // namespace IsaacLabBridge
