"""Source contract checks, not a substitute for a real GPU/RemoteConsole run."""
from pathlib import Path
import os
import unittest

ROOT = Path(os.environ.get("NATIVE_SOURCE_ROOT", Path(__file__).resolve().parents[1] / "Source/Host"))

class NativeEvidenceContract(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cpp = (ROOT / "NativeHost.cpp").read_text(encoding="utf-8")
        cls.header = (ROOT / "NativeHost.h").read_text(encoding="utf-8")
        cls.binding = (ROOT / "NativeHostPython.cpp").read_text(encoding="utf-8")

    def test_owned_swapchain_only(self):
        self.assertIn("CaptureScreenshotForWindow", self.cpp)
        self.assertIn("GetWindowThreadProcessId", self.cpp)
        self.assertIn("owner != GetCurrentProcessId()", self.cpp)
        self.assertNotIn("&AZ::Render::FrameCaptureRequests::CaptureScreenshot,", self.cpp)

    def test_async_completion_is_id_bound(self):
        self.assertIn("FrameCaptureNotificationBus::Handler::BusConnect(m_captureId)", self.cpp)
        self.assertIn("OnFrameCaptureFinished", self.header)
        self.assertIn('m_captureState = "pending"', self.cpp)
        self.assertIn("FrameCaptureResult::Success", self.cpp)

    def test_capture_is_new_basename_under_explicit_log_directory(self):
        self.assertIn('fileName.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_-."', self.cpp)
        self.assertIn("GetFileAttributesA(m_capturePath.c_str())", self.cpp)
        self.assertIn("m_captureDirectory.empty()", self.cpp)
        self.assertIn("one capture is already pending", self.cpp)

    def test_ten_bit_default_swapchain_has_lossless_dds_path(self):
        self.assertIn('fileName.substr(fileName.size() - 4) != ".dds"', self.cpp)

    def test_receipt_has_applied_frame_generation_and_qpc(self):
        for key in ("source_frame_id", "generation", "request_qpc", "completion_qpc", "request_tick", "completion_tick", "serial"):
            self.assertIn('"'+key+'"', self.cpp)

    def test_disconnect_precedes_engine_shutdown(self):
        body=self.cpp.split("void NativeHost::Shutdown()",1)[1]
        self.assertIn("FrameCaptureNotificationBus::Handler::BusDisconnect()", body)
        self.assertLess(body.index("FrameCaptureNotificationBus::Handler::BusDisconnect()"), body.index("s_system->Release()"))

    def test_specific_remote_console_disable_only(self):
        self.assertIn('PerformCommand("log_EnableRemoteConsole false")', self.cpp)
        self.assertIn("GetIRemoteConsole()", self.cpp)
        self.assertIn("remote->Update()", self.cpp)
        self.assertNotIn('PerformCommand("log_EnableRemoteConsole true")', self.cpp)
        self.assertIn('"before_started"', self.cpp)
        self.assertIn('"after_started"', self.cpp)

    def test_binding_exports_targeted_not_arbitrary_console(self):
        for key in ("request_frame_capture", "frame_capture_status", "remote_console"):
            self.assertIn('"'+key+'"', self.binding)
        self.assertNotIn('"console_command"', self.binding)

    def test_legacy_provider_fail_closed_remains(self):
        self.assertIn('registry.Remove("/O3DE/Gems/IsaacLabBridge")', self.cpp)
        self.assertIn("m_startupParameters.m_loadDynamicModules = false", self.cpp)

if __name__ == "__main__":
    unittest.main()
