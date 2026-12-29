/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#include <IsaacLabBridge/CursorModeController.h>

#include "BridgeLogging.h"

#include <AzCore/PlatformIncl.h>

#include <AzFramework/Input/Buses/Requests/InputSystemCursorRequestBus.h>
#include <AzFramework/Input/Devices/Mouse/InputDeviceMouse.h>

namespace IsaacLabBridge
{
    namespace
    {
        void SetCursorState(AzFramework::SystemCursorState state)
        {
            AzFramework::InputSystemCursorRequestBus::Event(
                AzFramework::InputDeviceMouse::Id,
                &AzFramework::InputSystemCursorRequests::SetSystemCursorState, state);
        }
    }

    CursorModeController::~CursorModeController()
    {
        Deactivate();
    }

    void CursorModeController::Activate()
    {
        AzFramework::RawInputNotificationBusWindows::Handler::BusConnect();
    }

    void CursorModeController::Deactivate()
    {
        if (!AzFramework::RawInputNotificationBusWindows::Handler::BusIsConnected())
        {
            return;
        }
        AzFramework::RawInputNotificationBusWindows::Handler::BusDisconnect();
        if (IsCursorCaptured())
        {
            SetCursorState(AzFramework::SystemCursorState::UnconstrainedAndVisible);
        }
    }

    bool CursorModeController::IsCursorCaptured()
    {
        AzFramework::SystemCursorState cursorState = AzFramework::SystemCursorState::Unknown;
        AzFramework::InputSystemCursorRequestBus::EventResult(
            cursorState, AzFramework::InputDeviceMouse::Id,
            &AzFramework::InputSystemCursorRequests::GetSystemCursorState);
        return cursorState == AzFramework::SystemCursorState::ConstrainedAndHidden;
    }

    void CursorModeController::RestoreVisibleCursorOnStartup()
    {
        if (m_startupRestoreDone)
        {
            return;
        }
        m_startupRestoreDone = true;
        if (IsCursorCaptured())
        {
            SetCursorState(AzFramework::SystemCursorState::UnconstrainedAndVisible);
            BridgeLogInfo("Cursor restored to visible on startup (UI mode: camera idle;"
                " click the window for free-look, Esc to release)");
        }
    }

    void CursorModeController::OnRawInputEvent(const RAWINPUT& rawInput)
    {
        if (!m_startupRestoreDone)
        {
            // Engine boot is still settling the cursor (CSystem::Init has not hidden it
            // yet, or the first tick has not run): toggling modes here would race the
            // startup restore, so stay hands-off until then.
            return;
        }

        if (rawInput.header.dwType == RIM_TYPEMOUSE)
        {
            const USHORT buttonFlags = rawInput.data.mouse.usButtonFlags;
            const bool buttonPressed = (buttonFlags &
                (RI_MOUSE_LEFT_BUTTON_DOWN | RI_MOUSE_RIGHT_BUTTON_DOWN | RI_MOUSE_MIDDLE_BUTTON_DOWN)) != 0;
            if (buttonPressed && !IsCursorCaptured())
            {
                SetCursorState(AzFramework::SystemCursorState::ConstrainedAndHidden);
                BridgeLogInfo("Cursor captured (free-look mode); Esc releases it");
            }
        }
        else if (rawInput.header.dwType == RIM_TYPEKEYBOARD)
        {
            const RAWKEYBOARD& keyboard = rawInput.data.keyboard;
            const bool escapePressed = keyboard.VKey == VK_ESCAPE &&
                (keyboard.Message == WM_KEYDOWN || keyboard.Message == WM_SYSKEYDOWN);
            if (escapePressed && IsCursorCaptured())
            {
                SetCursorState(AzFramework::SystemCursorState::UnconstrainedAndVisible);
                BridgeLogInfo("Cursor released (UI mode: camera idle, UI clickable)");
            }
        }
    }
} // namespace IsaacLabBridge
