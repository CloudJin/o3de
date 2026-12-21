/*
 * Copyright (c) Contributors to the Open 3D Engine Project.
 * For complete copyright and license terms please see the LICENSE at the root of this distribution.
 *
 * SPDX-License-Identifier: Apache-2.0 OR MIT
 *
 */

#define PY_SSIZE_T_CLEAN
#include <Python.h>

#include <Host/NativeHost.h>

#include <AzCore/std/string/string.h>

#include <cstdint>
#include <cstring>
#include <bit>
#include <vector>

namespace
{
    PyObject* RaiseRuntime(const AZStd::string& message)
    {
        PyErr_SetString(PyExc_RuntimeError, message.c_str());
        return nullptr;
    }

    PyObject* RaiseValue(const AZStd::string& message)
    {
        PyErr_SetString(PyExc_ValueError, message.c_str());
        return nullptr;
    }

    bool ParseCreateArgs(PyObject* args, PyObject* kwargs, IsaacLabBridge::Host::NativeHost::CreateParams& params)
    {
        static const char* kwlist[] = {
            "engine_path", "project_path", "profile_bin_path", "project_build_path", "log_path",
            "create_window", "headless_probe", "rhi", "multisample_samples", nullptr
        };
        const char* enginePath = nullptr;
        const char* projectPath = nullptr;
        const char* profileBinPath = nullptr;
        const char* projectBuildPath = "build/windows";
        const char* logPath = "";
        int createWindow = 1;
        int headlessProbe = 0;
        const char* rhiName = nullptr;
        int multisampleSamples = 1;
        if (!PyArg_ParseTupleAndKeywords(
                args,
                kwargs,
                "sss|ss$ppzi:create",
                const_cast<char**>(kwlist),
                &enginePath,
                &projectPath,
                &profileBinPath,
                &projectBuildPath,
                &logPath,
                &createWindow,
                &headlessProbe,
                &rhiName,
                &multisampleSamples))
        {
            return false;
        }
        params.enginePath = enginePath;
        params.projectPath = projectPath;
        params.profileBinPath = profileBinPath;
        if (projectBuildPath && projectBuildPath[0] != '\0')
        {
            params.projectBuildPath = projectBuildPath;
        }
        if (logPath)
        {
            params.logPath = logPath;
        }
        // Default remains windowed. headless_probe=True or create_window=False
        // selects the R04 windowless DX12 console-mode path only.
        params.createWindow = (createWindow != 0) && (headlessProbe == 0);
        if (rhiName && rhiName[0] != '\0')
        {
            params.rhiName = rhiName;
        }
        if (!(multisampleSamples == 1 || multisampleSamples == 2 ||
              multisampleSamples == 4 || multisampleSamples == 8))
        {
            PyErr_Format(PyExc_ValueError,
                "multisample_samples must be 1, 2, 4, or 8; got %d", multisampleSamples);
            return false;
        }
        params.multisampleSamples = static_cast<std::uint32_t>(multisampleSamples);
        return true;
    }

    struct BufferView
    {
        Py_buffer view{};
        bool acquired = false;

        ~BufferView()
        {
            if (acquired)
            {
                PyBuffer_Release(&view);
            }
        }


        static bool FormatIsNativeEndian(const char* fmt, const char* expectedFormat, Py_ssize_t itemsize)
        {
            // Accept default (no prefix), explicit native ('@' / '='), and explicit
            // same-endian prefixes ('<' on little-endian hosts). Reject non-native
            // endian ('>' / '!' on little-endian). Never byteswap.
            if (fmt == nullptr)
            {
                fmt = "B";
            }
            char prefix = '\0';
            const char* type = fmt;
            if (fmt[0] == '@' || fmt[0] == '=' || fmt[0] == '<' || fmt[0] == '>' || fmt[0] == '!')
            {
                if (fmt[1] == '\0')
                {
                    return false;
                }
                prefix = fmt[0];
                type = fmt + 1;
            }
            if (std::strcmp(type, expectedFormat) != 0)
            {
                return false;
            }
            const bool hostLittle = (std::endian::native == std::endian::little);
            bool nativeEndian = false;
            if (prefix == '\0' || prefix == '@' || prefix == '=')
            {
                nativeEndian = true;
            }
            else if (prefix == '<')
            {
                nativeEndian = hostLittle;
            }
            else if (prefix == '>' || prefix == '!')
            {
                nativeEndian = !hostLittle;
            }
            if (!nativeEndian)
            {
                return false;
            }
            if (expectedFormat[0] == 'f' && expectedFormat[1] == '\0' && itemsize != 4)
            {
                return false;
            }
            if (expectedFormat[0] == 'q' && expectedFormat[1] == '\0' && itemsize != 8)
            {
                return false;
            }
            return true;
        }

        bool Acquire(PyObject* obj, const char* name, const char* expectedFormat, int ndim, const Py_ssize_t* expectedShape)
        {
            if (!PyObject_CheckBuffer(obj))
            {
                PyErr_Format(PyExc_TypeError, "%s must be a C-contiguous buffer", name);
                return false;
            }
            if (PyObject_GetBuffer(obj, &view, PyBUF_ND | PyBUF_C_CONTIGUOUS | PyBUF_FORMAT) != 0)
            {
                return false;
            }
            acquired = true;
            if (view.ndim != ndim)
            {
                PyErr_Format(PyExc_ValueError, "%s must have ndim %d, got %d", name, ndim, view.ndim);
                return false;
            }
            for (int i = 0; i < ndim; ++i)
            {
                if (expectedShape[i] >= 0 && view.shape[i] != expectedShape[i])
                {
                    PyErr_Format(PyExc_ValueError, "%s has unexpected shape at axis %d", name, i);
                    return false;
                }
            }
            const char* fmt = view.format ? view.format : "B";
            if (!FormatIsNativeEndian(fmt, expectedFormat, view.itemsize))
            {
                PyErr_Format(
                    PyExc_ValueError,
                    "%s has dtype '%s', expected native-endian '%s'",
                    name,
                    fmt,
                    expectedFormat);
                return false;
            }
            return true;
        }
    };

    PyObject* ReceiptToDict(const IsaacLabBridge::Host::NativeHost::SubmitReceipt& receipt)
    {
        return Py_BuildValue("{s:L,s:I,s:I,s:I,s:I,s:K,s:K}",
            "frame_id", receipt.frameId, "accepted_count", receipt.acceptedCount, "copied_bytes", receipt.copiedBytes,
            "copy_operations", receipt.copyOperations, "capacity_growths", receipt.capacityGrowths,
            "validation_ns", static_cast<unsigned long long>(receipt.validationNs),
            "copy_normalize_ns", static_cast<unsigned long long>(receipt.copyNormalizeNs));
    }

    PyObject* TickReceiptToDict(const IsaacLabBridge::Host::NativeHost::TickReceipt& receipt)
    {
        return Py_BuildValue(
            "{s:L,s:I,s:O,s:K,s:K,s:K}",
            "last_applied_frame_id",
            receipt.lastAppliedFrameId,
            "applied_count",
            receipt.appliedCount,
            "close_requested",
            receipt.closeRequested ? Py_True : Py_False,
            "message_pump_ns", static_cast<unsigned long long>(receipt.messagePumpNs),
            "entity_update_ns", static_cast<unsigned long long>(receipt.entityUpdateNs),
            "engine_tick_ns", static_cast<unsigned long long>(receipt.engineTickNs));
    }

    bool ParseUInt64(PyObject* obj, std::uint64_t& out)
    {
        if (obj == nullptr || obj == Py_None)
        {
            return true;
        }
        const unsigned long long value = PyLong_AsUnsignedLongLong(obj);
        if (PyErr_Occurred())
        {
            return false;
        }
        out = static_cast<std::uint64_t>(value);
        return true;
    }

    bool ParseInt64(PyObject* obj, std::int64_t& out)
    {
        if (obj == nullptr || obj == Py_None)
        {
            return true;
        }
        const long long value = PyLong_AsLongLong(obj);
        if (PyErr_Occurred())
        {
            return false;
        }
        out = static_cast<std::int64_t>(value);
        return true;
    }

    bool ParseFramePin(PyObject* obj, IsaacLabBridge::Host::NativeHost::FramePin& pin)
    {
        if (obj == nullptr || obj == Py_None)
        {
            return true;
        }
        if (!PyDict_Check(obj))
        {
            PyErr_SetString(PyExc_TypeError, "pin must be a dict or None");
            return false;
        }
        auto get = [&](const char* key) -> PyObject* {
            PyObject* item = PyDict_GetItemString(obj, key);
            return item;
        };
        if (!ParseUInt64(get("session"), pin.session) ||
            !ParseUInt64(get("reset_epoch"), pin.resetEpoch) ||
            !ParseUInt64(get("camera_config_version"), pin.cameraConfigVersion) ||
            !ParseUInt64(get("capture_id"), pin.captureId) ||
            !ParseUInt64(get("physics_step_count"), pin.physicsStepCount) ||
            !ParseInt64(get("frame_id"), pin.frameId))
        {
            return false;
        }
        if (PyObject* gen = get("scene_generation"))
        {
            if (gen != Py_None)
            {
                const unsigned long value = PyLong_AsUnsignedLong(gen);
                if (PyErr_Occurred())
                {
                    return false;
                }
                pin.sceneGeneration = static_cast<std::uint32_t>(value);
            }
        }
        if (PyObject* sim = get("sim_time"))
        {
            if (sim != Py_None)
            {
                const double value = PyFloat_AsDouble(sim);
                if (PyErr_Occurred())
                {
                    return false;
                }
                pin.simTime = value;
            }
        }
        return true;
    }

    PyObject* PinToDict(const IsaacLabBridge::Host::NativeHost::FramePin& pin)
    {
        return Py_BuildValue(
            "{s:K,s:I,s:K,s:K,s:K,s:L,s:d,s:K}",
            "session", static_cast<unsigned long long>(pin.session),
            "scene_generation", pin.sceneGeneration,
            "reset_epoch", static_cast<unsigned long long>(pin.resetEpoch),
            "camera_config_version", static_cast<unsigned long long>(pin.cameraConfigVersion),
            "capture_id", static_cast<unsigned long long>(pin.captureId),
            "frame_id", pin.frameId,
            "sim_time", pin.simTime,
            "physics_step_count", static_cast<unsigned long long>(pin.physicsStepCount));
    }

    PyObject* HierarchyToList(const AZStd::vector<AZStd::string>& hierarchy)
    {
        PyObject* list = PyList_New(static_cast<Py_ssize_t>(hierarchy.size()));
        if (list == nullptr)
        {
            return nullptr;
        }
        for (size_t i = 0; i < hierarchy.size(); ++i)
        {
            PyObject* item = PyUnicode_FromStringAndSize(hierarchy[i].data(), static_cast<Py_ssize_t>(hierarchy[i].size()));
            if (item == nullptr)
            {
                Py_DECREF(list);
                return nullptr;
            }
            PyList_SET_ITEM(list, static_cast<Py_ssize_t>(i), item);
        }
        return list;
    }

    bool ParseStringList(PyObject* obj, AZStd::vector<AZStd::string>& out)
    {
        if (obj == nullptr || obj == Py_None)
        {
            return true;
        }
        if (!PyList_Check(obj) && !PyTuple_Check(obj))
        {
            PyErr_SetString(PyExc_TypeError, "pass_hierarchy must be a sequence of strings");
            return false;
        }
        const Py_ssize_t n = PySequence_Size(obj);
        if (n < 0)
        {
            return false;
        }
        out.clear();
        out.reserve(static_cast<size_t>(n));
        for (Py_ssize_t i = 0; i < n; ++i)
        {
            PyObject* item = PySequence_GetItem(obj, i);
            if (item == nullptr)
            {
                return false;
            }
            if (!PyUnicode_Check(item))
            {
                Py_DECREF(item);
                PyErr_SetString(PyExc_TypeError, "pass_hierarchy items must be strings");
                return false;
            }
            Py_ssize_t size = 0;
            const char* value = PyUnicode_AsUTF8AndSize(item, &size);
            if (value == nullptr)
            {
                Py_DECREF(item);
                return false;
            }
            out.emplace_back(value, static_cast<size_t>(size));
            Py_DECREF(item);
        }
        return true;
    }

    PyObject* ReadbackInfoToDict(const IsaacLabBridge::Host::NativeHost::ReadbackInfo& info)
    {
        PyObject* pin = PinToDict(info.pin);
        if (pin == nullptr)
        {
            return nullptr;
        }
        PyObject* hierarchy = HierarchyToList(info.passHierarchy);
        if (hierarchy == nullptr)
        {
            Py_DECREF(pin);
            return nullptr;
        }
        // "buffer" is always None: poll must not alias C++ staging with a memoryview.
        PyObject* dict = Py_BuildValue(
            "{s:N,s:I,s:I,s:I,s:I,s:I,s:s,s:I,s:s,s:N,s:s,s:s,s:K,s:O,s:K,s:s,s:K,s:s,s:O,s:s}",
            "pin", pin,
            "width", info.width,
            "height", info.height,
            "bytes_per_row", info.bytesPerRow,
            "channels", info.channels,
            "sample_count", info.sampleCount,
            "format", info.formatName.c_str(),
            "aov", static_cast<unsigned>(info.aov),
            "readback_state", info.readbackStateName.c_str(),
            "pass_hierarchy", hierarchy,
            "slot_name", info.slotName.c_str(),
            "attachment_path", info.attachmentPath.c_str(),
            "byte_count", static_cast<unsigned long long>(info.byteCount),
            "buffer", Py_None,
            "callback_thread_id", static_cast<unsigned long long>(info.callbackThreadId),
            "callback_thread_name", info.callbackThreadName.c_str(),
            "main_thread_id", static_cast<unsigned long long>(info.mainThreadId),
            "main_thread_name", info.mainThreadName.c_str(),
            "discarded", info.discarded ? Py_True : Py_False,
            "discard_reason", info.discardReason.c_str());
        return dict;
    }


    PyObject* SharedExportInfoToDict(const IsaacLabBridge::Host::NativeHost::SharedExportInfo& info)
    {
        PyObject* pin = PinToDict(info.pin);
        if (pin == nullptr)
        {
            return nullptr;
        }
        PyObject* hierarchy = HierarchyToList(info.passHierarchy);
        if (hierarchy == nullptr)
        {
            Py_DECREF(pin);
            return nullptr;
        }
        const char* stateName = "idle";
        switch (info.state)
        {
        case IsaacLabBridge::Host::NativeHost::OffscreenReadbackState::Pending:
            stateName = "pending";
            break;
        case IsaacLabBridge::Host::NativeHost::OffscreenReadbackState::Success:
            stateName = "success";
            break;
        case IsaacLabBridge::Host::NativeHost::OffscreenReadbackState::Failed:
            stateName = "failed";
            break;
        case IsaacLabBridge::Host::NativeHost::OffscreenReadbackState::Discarded:
            stateName = "discarded";
            break;
        default:
            break;
        }
        return Py_BuildValue(
            "{s:N,s:I,s:I,s:I,s:I,s:I,s:s,s:I,s:s,s:N,s:s,s:s,s:K,s:K,s:K,s:K,s:s,s:s,s:s}",
            "pin", pin,
            "width", info.width,
            "height", info.height,
            "bytes_per_row", info.bytesPerRow,
            "channels", info.channels,
            "sample_count", info.sampleCount,
            "format_name", info.formatName.c_str(),
            "aov", static_cast<unsigned>(info.aov),
            "state", stateName,
            "pass_hierarchy", hierarchy,
            "slot_name", info.slotName.c_str(),
            "attachment_path", info.attachmentPath.c_str(),
            "byte_count", static_cast<unsigned long long>(info.byteCount),
            "resource_handle", static_cast<unsigned long long>(info.resourceHandle),
            "fence_handle", static_cast<unsigned long long>(info.fenceHandle),
            "fence_value", static_cast<unsigned long long>(info.fenceValue),
            "api_name", info.apiName.c_str(),
            "memory_handle_type", info.memoryHandleType.c_str(),
            "semaphore_handle_type", info.semaphoreHandleType.c_str());
    }

    PyObject* HostThreadInfoToDict(const IsaacLabBridge::Host::NativeHost::HostThreadInfo& info)
    {
        return Py_BuildValue(
            "{s:K,s:s,s:K,s:s,s:K,s:K,s:K,s:s,s:K,s:K,s:I}",
            "main_thread_id", static_cast<unsigned long long>(info.mainThreadId),
            "main_thread_name", info.mainThreadName.c_str(),
            "callback_thread_id", static_cast<unsigned long long>(info.lastCallbackThreadId),
            "callback_thread_name", info.lastCallbackThreadName.c_str(),
            "next_capture_id", static_cast<unsigned long long>(info.nextCaptureId),
            "pending_capture_id", static_cast<unsigned long long>(info.pendingCaptureId),
            "last_discarded_capture_id", static_cast<unsigned long long>(info.lastDiscardedCaptureId),
            "last_discard_reason", info.lastDiscardReason.c_str(),
            "discarded_callback_count", static_cast<unsigned long long>(info.discardedCallbackCount),
            "late_callback_count", static_cast<unsigned long long>(info.lateCallbackCount),
            "outstanding_callbacks", info.outstandingCallbacks);
    }

}

extern "C"
{
    static PyObject* NativeCreate(PyObject*, PyObject* args, PyObject* kwargs)
    {
        IsaacLabBridge::Host::NativeHost::CreateParams params;
        if (!ParseCreateArgs(args, kwargs, params))
        {
            return nullptr;
        }
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().Create(params, error))
        {
            return RaiseRuntime(error);
        }
        Py_RETURN_NONE;
    }

    static PyObject* NativeTick(PyObject*, PyObject*)
    {
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().Tick(error))
        {
            return RaiseRuntime(error);
        }
        Py_RETURN_NONE;
    }

    static PyObject* NativeLoadMinScene(PyObject*, PyObject*)
    {
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().LoadMinScene(error))
        {
            return RaiseRuntime(error);
        }
        Py_RETURN_NONE;
    }


    static PyObject* NativeSetApplicationMultisampleSamples(PyObject*, PyObject* args)
    {
        unsigned long samples = 1;
        if (!PyArg_ParseTuple(args, "k:set_application_multisample_samples", &samples))
        {
            return nullptr;
        }
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().SetApplicationMultisampleSamples(
                static_cast<std::uint32_t>(samples), error))
        {
            return RaiseRuntime(error);
        }
        Py_RETURN_NONE;
    }

    static PyObject* NativeGetApplicationMultisampleSamples(PyObject*, PyObject*)
    {
        return PyLong_FromUnsignedLong(
            IsaacLabBridge::Host::NativeHost::Instance().GetApplicationMultisampleSamples());
    }

    static PyObject* NativeClose(PyObject*, PyObject*)
    {
        IsaacLabBridge::Host::NativeHost::Instance().Close();
        Py_RETURN_NONE;
    }

    static PyObject* NativeIsOpen(PyObject*, PyObject*)
    {
        if (IsaacLabBridge::Host::NativeHost::Instance().IsOpen())
        {
            Py_RETURN_TRUE;
        }
        Py_RETURN_FALSE;
    }

    static PyObject* NativePid(PyObject*, PyObject*)
    {
        return PyLong_FromUnsignedLong(IsaacLabBridge::Host::NativeHost::Instance().ProcessId());
    }

    static PyObject* NativeWindowHandle(PyObject*, PyObject*)
    {
        return PyLong_FromVoidPtr(IsaacLabBridge::Host::NativeHost::Instance().WindowHandle());
    }

    static PyObject* NativeCanCapture(PyObject*, PyObject*)
    {
        if (IsaacLabBridge::Host::NativeHost::Instance().CanCapture())
        {
            Py_RETURN_TRUE;
        }
        Py_RETURN_FALSE;
    }

    static PyObject* NativeIsNullRhi(PyObject*, PyObject*)
    {
        if (IsaacLabBridge::Host::NativeHost::Instance().IsNullRhi())
        {
            Py_RETURN_TRUE;
        }
        Py_RETURN_FALSE;
    }

    static PyObject* NativeDefaultViewportAvailable(PyObject*, PyObject*)
    {
        if (IsaacLabBridge::Host::NativeHost::Instance().DefaultViewportAvailable())
        {
            Py_RETURN_TRUE;
        }
        Py_RETURN_FALSE;
    }

    static PyObject* NativeCaptureDiagnostics(PyObject*, PyObject*)
    {
        const auto diag = IsaacLabBridge::Host::NativeHost::Instance().GetCaptureDiagnostics();
        PyObject* result = PyDict_New();
        if (result == nullptr)
        {
            return nullptr;
        }
        auto setItem = [result](const char* key, PyObject* value) -> bool
        {
            if (value == nullptr)
            {
                Py_DECREF(result);
                return false;
            }
            const int rc = PyDict_SetItemString(result, key, value);
            Py_DECREF(value);
            if (rc != 0)
            {
                Py_DECREF(result);
                return false;
            }
            return true;
        };
        if (!setItem("window_handle", PyLong_FromVoidPtr(diag.windowHandle)))
        {
            return nullptr;
        }
        if (!setItem("can_capture", PyBool_FromLong(diag.canCapture ? 1 : 0)))
        {
            return nullptr;
        }
        if (!setItem("is_null_rhi", PyBool_FromLong(diag.isNullRhi ? 1 : 0)))
        {
            return nullptr;
        }
        if (!setItem("default_viewport_available", PyBool_FromLong(diag.defaultViewportAvailable ? 1 : 0)))
        {
            return nullptr;
        }
        if (!setItem("create_window_requested", PyBool_FromLong(diag.createWindowRequested ? 1 : 0)))
        {
            return nullptr;
        }
        if (!setItem("app_is_headless", PyBool_FromLong(diag.appIsHeadless ? 1 : 0)))
        {
            return nullptr;
        }
        if (!setItem("app_is_console_mode", PyBool_FromLong(diag.appIsConsoleMode ? 1 : 0)))
        {
            return nullptr;
        }
        if (!setItem("app_is_game", PyBool_FromLong(diag.appIsGame ? 1 : 0)))
        {
            return nullptr;
        }
        if (!setItem("rhi_name", PyUnicode_FromString(diag.rhiName.c_str())))
        {
            return nullptr;
        }
        return result;
    }

    static PyObject* NativeTickCount(PyObject*, PyObject*)
    {
        return PyLong_FromUnsignedLong(IsaacLabBridge::Host::NativeHost::Instance().TickCount());
    }

    static PyObject* NativeLevelRequested(PyObject*, PyObject*)
    {
        if (IsaacLabBridge::Host::NativeHost::Instance().LevelRequested())
        {
            Py_RETURN_TRUE;
        }
        Py_RETURN_FALSE;
    }

    static PyObject* NativeSceneReady(PyObject*, PyObject*)
    {
        if (IsaacLabBridge::Host::NativeHost::Instance().SceneReady())
        {
            Py_RETURN_TRUE;
        }
        Py_RETURN_FALSE;
    }

    static PyObject* NativeSceneGeneration(PyObject*, PyObject*)
    {
        return PyLong_FromUnsignedLong(IsaacLabBridge::Host::NativeHost::Instance().SceneGeneration());
    }

    static PyObject* NativeLastTickReceipt(PyObject*, PyObject*)
    {
        return TickReceiptToDict(IsaacLabBridge::Host::NativeHost::Instance().LastTickReceipt());
    }

    static PyObject* NativeLoadScene(PyObject*, PyObject* args, PyObject* kwargs)
    {
        static const char* kwlist[] = { "ids", nullptr };
        PyObject* idsObj = nullptr;
        if (!PyArg_ParseTupleAndKeywords(args, kwargs, "O:load_scene", const_cast<char**>(kwlist), &idsObj))
        {
            return nullptr;
        }
        BufferView ids;
        const Py_ssize_t shape[] = { -1 };
        if (!ids.Acquire(idsObj, "ids", "q", 1, shape))
        {
            return nullptr;
        }
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().LoadScene(
                static_cast<const std::int64_t*>(ids.view.buf), static_cast<size_t>(ids.view.shape[0]), error))
        {
            if (error.find("ids") != AZStd::string::npos || error.find("non-empty") != AZStd::string::npos)
            {
                return RaiseValue(error);
            }
            return RaiseRuntime(error);
        }
        return PyLong_FromLongLong(static_cast<long long>(IsaacLabBridge::Host::NativeHost::Instance().SceneGeneration()));
    }

    static PyObject* NativeLoadMappedScene(PyObject*, PyObject* args, PyObject* kwargs)
    {
        static const char* kwlist[] = { "descriptor", nullptr };
        const char* descriptor = nullptr;
        if (!PyArg_ParseTupleAndKeywords(args, kwargs, "s:load_mapped_scene", const_cast<char**>(kwlist), &descriptor))
        {
            return nullptr;
        }
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().LoadMappedScene(descriptor, error))
        {
            if (error.find("descriptor") != AZStd::string::npos)
            {
                return RaiseValue(error);
            }
            return RaiseRuntime(error);
        }
        return PyLong_FromUnsignedLong(IsaacLabBridge::Host::NativeHost::Instance().SceneGeneration());
    }

    static PyObject* NativeGetMappedScene(PyObject*, PyObject*)
    {
        AZStd::string result;
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().GetMappedScene(result, error))
        {
            return RaiseRuntime(error);
        }
        return PyUnicode_FromStringAndSize(result.data(), static_cast<Py_ssize_t>(result.size()));
    }

    static PyObject* NativeGetMappedMaterials(PyObject*, PyObject*)
    {
        AZStd::string result;
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().GetMappedMaterials(result, error))
        {
            return RaiseRuntime(error);
        }
        return PyUnicode_FromStringAndSize(result.data(), static_cast<Py_ssize_t>(result.size()));
    }

    static PyObject* NativeApplyTaskLighting(PyObject*, PyObject* args, PyObject* kwargs)
    {
        static const char* kwlist[] = { "descriptor", nullptr };
        const char* descriptor = nullptr;
        if (!PyArg_ParseTupleAndKeywords(
                args, kwargs, "s:apply_task_lighting", const_cast<char**>(kwlist), &descriptor))
        {
            return nullptr;
        }
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().ApplyTaskLighting(descriptor, error))
        {
            if (error.find("descriptor") != AZStd::string::npos)
            {
                return RaiseValue(error);
            }
            return RaiseRuntime(error);
        }
        Py_RETURN_NONE;
    }

    static PyObject* NativeGetTaskLighting(PyObject*, PyObject*)
    {
        AZStd::string result;
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().GetTaskLighting(result, error))
        {
            return RaiseRuntime(error);
        }
        return PyUnicode_FromStringAndSize(result.data(), static_cast<Py_ssize_t>(result.size()));
    }

    static PyObject* NativeSetMappedMaterialProperties(PyObject*, PyObject* args, PyObject* kwargs)
    {
        static const char* kwlist[] = { "descriptor", nullptr };
        const char* descriptor = nullptr;
        if (!PyArg_ParseTupleAndKeywords(
                args, kwargs, "s:set_mapped_material_properties", const_cast<char**>(kwlist), &descriptor))
        {
            return nullptr;
        }
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().SetMappedMaterialProperties(descriptor, error))
        {
            if (error.find("descriptor") != AZStd::string::npos || error.find("writes") != AZStd::string::npos ||
                error.find("entries must") != AZStd::string::npos || error.find("base_color invalid") != AZStd::string::npos)
            {
                return RaiseValue(error);
            }
            return RaiseRuntime(error);
        }
        Py_RETURN_NONE;
    }


    static PyObject* NativeUploadAndBindMappedMaterialTexture(PyObject*, PyObject* args, PyObject* kwargs)
    {
        // PTC-74: runtime texture upload + bind. Not a VisualMaterial channel.
        static const char* kwlist[] = {
            "path", "visual_index", "slot", "texture_slot", "pixels", nullptr};
        const char* path = nullptr;
        unsigned long long visualIndex = 0;
        const char* slot = nullptr;
        const char* textureSlot = nullptr;
        PyObject* pixelsObj = nullptr;
        if (!PyArg_ParseTupleAndKeywords(
                args,
                kwargs,
                "sKssO:upload_and_bind_mapped_material_texture",
                const_cast<char**>(kwlist),
                &path,
                &visualIndex,
                &slot,
                &textureSlot,
                &pixelsObj))
        {
            return nullptr;
        }
        if (pixelsObj == nullptr || pixelsObj == Py_None)
        {
            return RaiseValue("upload_and_bind_mapped_material_texture refuses empty pixels");
        }
        BufferView buffer;
        // Accept HxWxC uint8; shape validated below after acquire with free last dim.
        const Py_ssize_t freeShape[3] = { -1, -1, -1 };
        if (!buffer.Acquire(pixelsObj, "pixels", "B", 3, freeShape))
        {
            // Acquire already set error for non-buffer / wrong ndim / dtype.
            // Also allow HxW for single-channel by retrying ndim=2.
            PyErr_Clear();
            BufferView buffer2;
            const Py_ssize_t freeShape2[2] = { -1, -1 };
            if (!buffer2.Acquire(pixelsObj, "pixels", "B", 2, freeShape2))
            {
                return nullptr;
            }
            const uint32_t height = static_cast<uint32_t>(buffer2.view.shape[0]);
            const uint32_t width = static_cast<uint32_t>(buffer2.view.shape[1]);
            const uint32_t channels = 1u;
            const size_t bytes = static_cast<size_t>(buffer2.view.len);
            AZStd::string error;
            if (!IsaacLabBridge::Host::NativeHost::Instance().UploadAndBindMappedMaterialTexture(
                    path,
                    static_cast<size_t>(visualIndex),
                    slot,
                    textureSlot,
                    height,
                    width,
                    channels,
                    static_cast<const uint8_t*>(buffer2.view.buf),
                    bytes,
                    error))
            {
                if (error.find("unsupported") != AZStd::string::npos ||
                    error.find("empty") != AZStd::string::npos ||
                    error.find("channels") != AZStd::string::npos ||
                    error.find("pixelBytes") != AZStd::string::npos ||
                    error.find("must be") != AZStd::string::npos)
                {
                    return RaiseValue(error);
                }
                return RaiseRuntime(error);
            }
            Py_RETURN_NONE;
        }
        const uint32_t height = static_cast<uint32_t>(buffer.view.shape[0]);
        const uint32_t width = static_cast<uint32_t>(buffer.view.shape[1]);
        const uint32_t channels = static_cast<uint32_t>(buffer.view.shape[2]);
        const size_t bytes = static_cast<size_t>(buffer.view.len);
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().UploadAndBindMappedMaterialTexture(
                path,
                static_cast<size_t>(visualIndex),
                slot,
                textureSlot,
                height,
                width,
                channels,
                static_cast<const uint8_t*>(buffer.view.buf),
                bytes,
                error))
        {
            if (error.find("unsupported") != AZStd::string::npos ||
                error.find("empty") != AZStd::string::npos ||
                error.find("channels") != AZStd::string::npos ||
                error.find("pixelBytes") != AZStd::string::npos ||
                error.find("must be") != AZStd::string::npos)
            {
                return RaiseValue(error);
            }
            return RaiseRuntime(error);
        }
        Py_RETURN_NONE;
    }

    static PyObject* NativeGetSegmentationIdTable(PyObject*, PyObject*)
    {
        AZStd::string result;
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().GetSegmentationIdTable(result, error))
        {
            return RaiseRuntime(error);
        }
        return PyUnicode_FromStringAndSize(result.data(), static_cast<Py_ssize_t>(result.size()));
    }


    static PyObject* NativeRequestFrameCapture(PyObject*, PyObject* args)
    {
        const char* fileName = nullptr;
        if (!PyArg_ParseTuple(args, "s:request_frame_capture", &fileName)) { return nullptr; }
        AZStd::string result, error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().RequestFrameCapture(fileName, result, error)) { return RaiseRuntime(error); }
        return PyUnicode_FromStringAndSize(result.data(), static_cast<Py_ssize_t>(result.size()));
    }

    static PyObject* NativeFrameCaptureStatus(PyObject*, PyObject*)
    {
        AZStd::string result, error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().GetFrameCaptureStatus(result, error)) { return RaiseRuntime(error); }
        return PyUnicode_FromStringAndSize(result.data(), static_cast<Py_ssize_t>(result.size()));
    }

    static PyObject* NativeRuntimeMetadata(PyObject*, PyObject*)
    {
        AZStd::string result, error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().RuntimeMetadata(result, error)) { return RaiseRuntime(error); }
        return PyUnicode_FromStringAndSize(result.c_str(), static_cast<Py_ssize_t>(result.size()));
    }

    static PyObject* NativeDumpLivePassTree(PyObject*, PyObject*)
    {
        AZStd::string result, error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().DumpLivePassTree(result, error)) { return RaiseRuntime(error); }
        return PyUnicode_FromStringAndSize(result.c_str(), static_cast<Py_ssize_t>(result.size()));
    }

    PyObject* FloatList(const float* values, int count)
    {
        PyObject* list = PyList_New(count);
        if (list == nullptr)
        {
            return nullptr;
        }
        for (int i = 0; i < count; ++i)
        {
            PyList_SET_ITEM(list, i, PyFloat_FromDouble(static_cast<double>(values[i])));
        }
        return list;
    }

    bool ParseFloatVec(PyObject* obj, const char* name, float* out, int count)
    {
        const Py_ssize_t shape[1] = { count };
        BufferView buffer;
        if (!buffer.Acquire(obj, name, "f", 1, shape))
        {
            return false;
        }
        std::memcpy(out, buffer.view.buf, static_cast<size_t>(count) * sizeof(float));
        return true;
    }

    static PyObject* NativeSetOffscreenCameraPose(PyObject*, PyObject* args, PyObject* kwargs)
    {
        static const char* kwlist[] = { "view_id", "pos_xyz", "quat_xyzw", nullptr };
        int viewId = 0;
        PyObject* posObj = nullptr;
        PyObject* quatObj = nullptr;
        if (!PyArg_ParseTupleAndKeywords(
                args, kwargs, "iOO:set_offscreen_camera_pose", const_cast<char**>(kwlist),
                &viewId, &posObj, &quatObj))
        {
            return nullptr;
        }
        float pos[3];
        float quat[4];
        if (!ParseFloatVec(posObj, "pos_xyz", pos, 3) || !ParseFloatVec(quatObj, "quat_xyzw", quat, 4))
        {
            return nullptr;
        }
        IsaacLabBridge::Host::NativeHost::OffscreenCameraPoseInfo info;
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().SetOffscreenCameraPose(viewId, pos, quat, info, error))
        {
            return RaiseRuntime(error);
        }
        PyObject* dict = PyDict_New();
        if (dict == nullptr)
        {
            return nullptr;
        }
        auto setStr = [&](const char* key, const char* value) {
            PyObject* s = PyUnicode_FromString(value);
            PyDict_SetItemString(dict, key, s);
            Py_DECREF(s);
        };
        auto setList = [&](const char* key, const float* values, int n) {
            PyObject* list = FloatList(values, n);
            PyDict_SetItemString(dict, key, list);
            Py_DECREF(list);
        };
        setStr("input_convention", "world");
        setStr("input_quat_name", "quat_w_world");
        setStr("world_camera_identity", "+X forward, +Y left, +Z up");
        setStr("atom_camera_identity", "+Y forward, +Z up, +X right (SetCameraTransform Z-up identity)");
        setStr("change_of_basis", "R_atom = R_world * RotZ(-pi/2); translation unchanged");
        setStr("source", "View.cpp SetCameraTransform: identity faces +Y and Z is up; then RotX(+pi/2) to Y-up look(-Z)");
        setList("input_pos_xyz", info.inputPos, 3);
        setList("input_quat_xyzw", info.inputQuatXyzw, 4);
        setList("basis_quat_xyzw", info.basisQuatXyzw, 4);
        setList("applied_quat_xyzw", info.appliedQuatXyzw, 4);
        setList("applied_rotation_matrix_3x3", info.appliedRotation3x3, 9);
        setList("atom_camera_transform_3x4", info.atomCameraTransform3x4, 12);
        setList("view_to_world_4x4", info.viewToWorld, 16);
        setList("world_to_view_4x4", info.worldToView, 16);
        return dict;
    }

    static PyObject* NativeSetOffscreenCameraProjection(PyObject*, PyObject* args, PyObject* kwargs)
    {
        static const char* kwlist[] = {
            "view_id", "fx", "fy", "cx", "cy", "near", "far", "width", "height", nullptr
        };
        int viewId = 0;
        int width = 0;
        int height = 0;
        float fx = 0.f;
        float fy = 0.f;
        float cx = 0.f;
        float cy = 0.f;
        float nearZ = 0.f;
        float farZ = 0.f;
        if (!PyArg_ParseTupleAndKeywords(
                args, kwargs, "iffffffii:set_offscreen_camera_projection", const_cast<char**>(kwlist),
                &viewId, &fx, &fy, &cx, &cy, &nearZ, &farZ, &width, &height))
        {
            return nullptr;
        }
        IsaacLabBridge::Host::NativeHost::OffscreenCameraProjectionInfo info;
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().SetOffscreenCameraProjection(
                viewId, fx, fy, cx, cy, nearZ, farZ, width, height, info, error))
        {
            return RaiseRuntime(error);
        }
        PyObject* dict = Py_BuildValue(
            "{s:d,s:d,s:d,s:d,s:d,s:d,s:i,s:i,s:N,s:N,s:N,s:N,s:d,s:d,s:d,s:d,s:N,s:N}",
            "fx", static_cast<double>(info.fx),
            "fy", static_cast<double>(info.fy),
            "cx", static_cast<double>(info.cx),
            "cy", static_cast<double>(info.cy),
            "near", static_cast<double>(info.nearZ),
            "far", static_cast<double>(info.farZ),
            "width", info.width,
            "height", info.height,
            "reverse_depth", PyBool_FromLong(info.reverseDepth ? 1 : 0),
            "square_pixels", PyBool_FromLong(info.squarePixels ? 1 : 0),
            "centered_principal", PyBool_FromLong(info.centeredPrincipal ? 1 : 0),
            "used_custom_frustum", PyBool_FromLong(info.usedCustomFrustum ? 1 : 0),
            "left", static_cast<double>(info.left),
            "right", static_cast<double>(info.right),
            "bottom", static_cast<double>(info.bottom),
            "top", static_cast<double>(info.top),
            "view_to_clip_4x4", FloatList(info.viewToClip, 16),
            "world_to_clip_4x4", FloatList(info.worldToClip, 16));
        return dict;
    }


    static PyObject* NativeCreateOffscreenView(PyObject*, PyObject* args, PyObject* kwargs)
    {
        static const char* kwlist[] = { "view_id", "width", "height", "pipeline_template", nullptr };
        int viewId = 0;
        int width = 0;
        int height = 0;
        const char* pipelineTemplate = "MainPipelineRenderToTexture";
        if (!PyArg_ParseTupleAndKeywords(
                args, kwargs, "iii|s:create_offscreen_view", const_cast<char**>(kwlist),
                &viewId, &width, &height, &pipelineTemplate))
        {
            return nullptr;
        }
        IsaacLabBridge::Host::NativeHost::OffscreenDesc desc;
        desc.width = width;
        desc.height = height;
        if (pipelineTemplate && pipelineTemplate[0] != '\0')
        {
            desc.pipelineTemplate = pipelineTemplate;
        }
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().CreateOffscreenView(viewId, desc, error))
        {
            return RaiseRuntime(error);
        }
        Py_RETURN_NONE;
    }

    static PyObject* NativeCreateOffscreenTiledView(PyObject*, PyObject* args, PyObject* kwargs)
    {
        static const char* kwlist[] = {
            "view_id", "tile_width", "tile_height", "tile_count", "cols", "rows", "pipeline_template", nullptr
        };
        int viewId = 0;
        int tileWidth = 0;
        int tileHeight = 0;
        int tileCount = 0;
        int cols = 0;
        int rows = 0;
        const char* pipelineTemplate = "IsaacLabOffscreenRT";
        if (!PyArg_ParseTupleAndKeywords(
                args,
                kwargs,
                "iiii|iis:create_offscreen_tiled_view",
                const_cast<char**>(kwlist),
                &viewId,
                &tileWidth,
                &tileHeight,
                &tileCount,
                &cols,
                &rows,
                &pipelineTemplate))
        {
            return nullptr;
        }
        IsaacLabBridge::Host::NativeHost::OffscreenTiledDesc desc;
        desc.tileWidth = tileWidth;
        desc.tileHeight = tileHeight;
        desc.tileCount = static_cast<std::uint32_t>(tileCount);
        desc.cols = cols > 0 ? static_cast<std::uint32_t>(cols) : 0u;
        desc.rows = rows > 0 ? static_cast<std::uint32_t>(rows) : 0u;
        if (pipelineTemplate && pipelineTemplate[0] != '\0')
        {
            desc.pipelineTemplate = pipelineTemplate;
        }
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().CreateOffscreenTiledView(viewId, desc, error))
        {
            return RaiseRuntime(error);
        }
        Py_RETURN_NONE;
    }

    static PyObject* NativeSetOffscreenTileCameraPose(PyObject*, PyObject* args, PyObject* kwargs)
    {
        static const char* kwlist[] = { "view_id", "tile_index", "pos_xyz", "quat_xyzw", nullptr };
        int viewId = 0;
        int tileIndex = 0;
        PyObject* posObj = nullptr;
        PyObject* quatObj = nullptr;
        if (!PyArg_ParseTupleAndKeywords(
                args,
                kwargs,
                "iiOO:set_offscreen_tile_camera_pose",
                const_cast<char**>(kwlist),
                &viewId,
                &tileIndex,
                &posObj,
                &quatObj))
        {
            return nullptr;
        }
        float pos[3];
        float quat[4];
        if (!ParseFloatVec(posObj, "pos_xyz", pos, 3) || !ParseFloatVec(quatObj, "quat_xyzw", quat, 4))
        {
            return nullptr;
        }
        IsaacLabBridge::Host::NativeHost::OffscreenCameraPoseInfo info;
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().SetOffscreenTileCameraPose(
                viewId, static_cast<std::uint32_t>(tileIndex), pos, quat, info, error))
        {
            return RaiseRuntime(error);
        }
        PyObject* dict = PyDict_New();
        if (dict == nullptr)
        {
            return nullptr;
        }
        auto setStr = [&](const char* key, const char* value) {
            PyObject* s = PyUnicode_FromString(value);
            PyDict_SetItemString(dict, key, s);
            Py_DECREF(s);
        };
        auto setList = [&](const char* key, const float* values, int n) {
            PyObject* list = FloatList(values, n);
            PyDict_SetItemString(dict, key, list);
            Py_DECREF(list);
        };
        setStr("input_convention", "world");
        setStr("input_quat_name", "quat_w_world");
        setStr("change_of_basis", "R_atom = R_world * RotZ(-pi/2); translation unchanged");
        PyDict_SetItemString(dict, "tile_index", PyLong_FromLong(tileIndex));
        setList("input_pos_xyz", info.inputPos, 3);
        setList("input_quat_xyzw", info.inputQuatXyzw, 4);
        setList("basis_quat_xyzw", info.basisQuatXyzw, 4);
        setList("applied_quat_xyzw", info.appliedQuatXyzw, 4);
        return dict;
    }

    static PyObject* NativeSetOffscreenTileCameraProjection(PyObject*, PyObject* args, PyObject* kwargs)
    {
        static const char* kwlist[] = {
            "view_id", "tile_index", "fx", "fy", "cx", "cy", "near", "far", "width", "height", nullptr
        };
        int viewId = 0;
        int tileIndex = 0;
        int width = 0;
        int height = 0;
        float fx = 0.f;
        float fy = 0.f;
        float cx = 0.f;
        float cy = 0.f;
        float nearZ = 0.f;
        float farZ = 0.f;
        if (!PyArg_ParseTupleAndKeywords(
                args,
                kwargs,
                "iiffffffii:set_offscreen_tile_camera_projection",
                const_cast<char**>(kwlist),
                &viewId,
                &tileIndex,
                &fx,
                &fy,
                &cx,
                &cy,
                &nearZ,
                &farZ,
                &width,
                &height))
        {
            return nullptr;
        }
        IsaacLabBridge::Host::NativeHost::OffscreenCameraProjectionInfo info;
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().SetOffscreenTileCameraProjection(
                viewId,
                static_cast<std::uint32_t>(tileIndex),
                fx,
                fy,
                cx,
                cy,
                nearZ,
                farZ,
                width,
                height,
                info,
                error))
        {
            return RaiseRuntime(error);
        }
        PyObject* dict = Py_BuildValue(
            "{s:i,s:d,s:d,s:d,s:d,s:d,s:d,s:i,s:i,s:N,s:N,s:N,s:N,s:d,s:d,s:d,s:d}",
            "tile_index",
            tileIndex,
            "fx",
            static_cast<double>(info.fx),
            "fy",
            static_cast<double>(info.fy),
            "cx",
            static_cast<double>(info.cx),
            "cy",
            static_cast<double>(info.cy),
            "near",
            static_cast<double>(info.nearZ),
            "far",
            static_cast<double>(info.farZ),
            "width",
            info.width,
            "height",
            info.height,
            "reverse_depth",
            PyBool_FromLong(info.reverseDepth ? 1 : 0),
            "square_pixels",
            PyBool_FromLong(info.squarePixels ? 1 : 0),
            "centered_principal",
            PyBool_FromLong(info.centeredPrincipal ? 1 : 0),
            "used_custom_frustum",
            PyBool_FromLong(info.usedCustomFrustum ? 1 : 0),
            "left",
            static_cast<double>(info.left),
            "right",
            static_cast<double>(info.right),
            "bottom",
            static_cast<double>(info.bottom),
            "top",
            static_cast<double>(info.top));
        return dict;
    }

    static PyObject* NativeDestroyOffscreenView(PyObject*, PyObject* args)
    {
        int viewId = 0;
        if (!PyArg_ParseTuple(args, "i:destroy_offscreen_view", &viewId))
        {
            return nullptr;
        }
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().DestroyOffscreenView(viewId, error))
        {
            return RaiseRuntime(error);
        }
        Py_RETURN_NONE;
    }

    static PyObject* NativeSubmitOffscreenReadback(PyObject*, PyObject* args, PyObject* kwargs)
    {
        static const char* kwlist[] = { "view_id", "aovs", "pin", "slot_name", "pass_hierarchy", nullptr };
        int viewId = 0;
        unsigned aovs = 0;
        PyObject* pinObj = Py_None;
        const char* slotName = nullptr;
        PyObject* hierarchyObj = nullptr;
        if (!PyArg_ParseTupleAndKeywords(
                args, kwargs, "iI|OsO:submit_offscreen_readback", const_cast<char**>(kwlist),
                &viewId, &aovs, &pinObj, &slotName, &hierarchyObj))
        {
            return nullptr;
        }
        IsaacLabBridge::Host::NativeHost::FramePin pin;
        if (!ParseFramePin(pinObj, pin))
        {
            return nullptr;
        }
        IsaacLabBridge::Host::NativeHost::OffscreenSubmitOverrides overrides;
        if (slotName != nullptr || (hierarchyObj != nullptr && hierarchyObj != Py_None))
        {
            overrides.hasSlotOverride = true;
            if (slotName)
            {
                overrides.slotName = slotName;
            }
            if (!ParseStringList(hierarchyObj, overrides.passHierarchy))
            {
                return nullptr;
            }
        }
        std::uint64_t captureId = 0;
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().SubmitOffscreenReadback(
                viewId, aovs, pin, captureId, error, overrides.hasSlotOverride ? &overrides : nullptr))
        {
            return RaiseRuntime(error);
        }
        return PyLong_FromUnsignedLongLong(static_cast<unsigned long long>(captureId));
    }

    static PyObject* NativePollOffscreenReadback(PyObject*, PyObject* args)
    {
        unsigned long long captureId = 0;
        if (!PyArg_ParseTuple(args, "K:poll_offscreen_readback", &captureId))
        {
            return nullptr;
        }
        IsaacLabBridge::Host::NativeHost::OffscreenReadbackState state =
            IsaacLabBridge::Host::NativeHost::OffscreenReadbackState::Idle;
        IsaacLabBridge::Host::NativeHost::ReadbackInfo info;
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().PollOffscreenReadback(
                static_cast<std::uint64_t>(captureId), state, info, error))
        {
            return RaiseRuntime(error);
        }
        if (state == IsaacLabBridge::Host::NativeHost::OffscreenReadbackState::Pending)
        {
            Py_RETURN_NONE;
        }
        return ReadbackInfoToDict(info);
    }

    static PyObject* NativeCopyOffscreenReadback(PyObject*, PyObject* args)
    {
        unsigned long long captureId = 0;
        PyObject* dstObj = Py_None;
        if (!PyArg_ParseTuple(args, "K|O:copy_offscreen_readback", &captureId, &dstObj))
        {
            return nullptr;
        }
        IsaacLabBridge::Host::NativeHost::ReadbackInfo info;
        AZStd::string error;
        if (dstObj == nullptr || dstObj == Py_None)
        {
            IsaacLabBridge::Host::NativeHost::OffscreenReadbackState state =
                IsaacLabBridge::Host::NativeHost::OffscreenReadbackState::Idle;
            if (!IsaacLabBridge::Host::NativeHost::Instance().PollOffscreenReadback(
                    static_cast<std::uint64_t>(captureId), state, info, error))
            {
                return RaiseRuntime(error);
            }
            if (state != IsaacLabBridge::Host::NativeHost::OffscreenReadbackState::Success)
            {
                AZStd::string message = "offscreen readback is not Success (state=";
                message += info.readbackStateName;
                message += ")";
                return RaiseRuntime(message);
            }
            PyObject* data = PyBytes_FromStringAndSize(nullptr, static_cast<Py_ssize_t>(info.byteCount));
            if (data == nullptr)
            {
                return nullptr;
            }
            if (info.byteCount > 0)
            {
                if (!IsaacLabBridge::Host::NativeHost::Instance().CopyOffscreenReadback(
                        static_cast<std::uint64_t>(captureId),
                        PyBytes_AS_STRING(data),
                        info.byteCount,
                        info,
                        error))
                {
                    Py_DECREF(data);
                    return RaiseRuntime(error);
                }
            }
            PyObject* dict = ReadbackInfoToDict(info);
            if (dict == nullptr)
            {
                Py_DECREF(data);
                return nullptr;
            }
            if (PyDict_SetItemString(dict, "data", data) != 0)
            {
                Py_DECREF(data);
                Py_DECREF(dict);
                return nullptr;
            }
            Py_DECREF(data);
            return dict;
        }
        Py_buffer view{};
        if (PyObject_GetBuffer(dstObj, &view, PyBUF_SIMPLE | PyBUF_WRITABLE) != 0)
        {
            return nullptr;
        }
        const bool ok = IsaacLabBridge::Host::NativeHost::Instance().CopyOffscreenReadback(
            static_cast<std::uint64_t>(captureId), view.buf, static_cast<size_t>(view.len), info, error);
        PyBuffer_Release(&view);
        if (!ok)
        {
            return RaiseRuntime(error);
        }
        return ReadbackInfoToDict(info);
    }


    static PyObject* NativeSubmitOffscreenSharedExport(PyObject*, PyObject* args, PyObject* kwargs)
    {
        static const char* kwlist[] = { "view_id", "aovs", "pin", "pass_hierarchy", "slot_name", nullptr };
        int viewId = 0;
        unsigned aovs = 0;
        PyObject* pinObj = Py_None;
        PyObject* hierarchyObj = nullptr;
        const char* slotName = nullptr;
        if (!PyArg_ParseTupleAndKeywords(
                args, kwargs, "iI|OOz:submit_offscreen_shared_export", const_cast<char**>(kwlist),
                &viewId, &aovs, &pinObj, &hierarchyObj, &slotName))
        {
            return nullptr;
        }
        IsaacLabBridge::Host::NativeHost::FramePin pin{};
        if (!ParseFramePin(pinObj, pin))
        {
            return nullptr;
        }
        AZStd::string error;
        IsaacLabBridge::Host::NativeHost::OffscreenSubmitOverrides overrides;
        IsaacLabBridge::Host::NativeHost::OffscreenSubmitOverrides* overridePtr = nullptr;
        if (hierarchyObj && hierarchyObj != Py_None && slotName && slotName[0])
        {
            if (!PyList_Check(hierarchyObj))
            {
                return RaiseRuntime("pass_hierarchy must be a list of strings");
            }
            const Py_ssize_t n = PyList_Size(hierarchyObj);
            for (Py_ssize_t i = 0; i < n; ++i)
            {
                PyObject* item = PyList_GetItem(hierarchyObj, i);
                if (!PyUnicode_Check(item))
                {
                    return RaiseRuntime("pass_hierarchy must be a list of strings");
                }
                overrides.passHierarchy.push_back(PyUnicode_AsUTF8(item));
            }
            overrides.slotName = slotName;
            overrides.hasSlotOverride = true;
            overridePtr = &overrides;
        }
        std::uint64_t captureId = 0;
        if (!IsaacLabBridge::Host::NativeHost::Instance().SubmitOffscreenSharedExport(
                static_cast<std::int32_t>(viewId), aovs, pin, captureId, error, overridePtr))
        {
            return RaiseRuntime(error);
        }
        return PyLong_FromUnsignedLongLong(captureId);
    }

    static PyObject* NativePollOffscreenSharedExport(PyObject*, PyObject* args)
    {
        unsigned long long captureId = 0;
        if (!PyArg_ParseTuple(args, "K:poll_offscreen_shared_export", &captureId))
        {
            return nullptr;
        }
        IsaacLabBridge::Host::NativeHost::OffscreenReadbackState state{};
        IsaacLabBridge::Host::NativeHost::SharedExportInfo info{};
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().PollOffscreenSharedExport(
                static_cast<std::uint64_t>(captureId), state, info, error))
        {
            return RaiseRuntime(error);
        }
        return SharedExportInfoToDict(info);
    }

    static PyObject* NativeReleaseOffscreenSharedExport(PyObject*, PyObject* args)
    {
        unsigned long long captureId = 0;
        if (!PyArg_ParseTuple(args, "K:release_offscreen_shared_export", &captureId))
        {
            return nullptr;
        }
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().ReleaseOffscreenSharedExport(
                static_cast<std::uint64_t>(captureId), error))
        {
            return RaiseRuntime(error);
        }
        Py_RETURN_TRUE;
    }

    static PyObject* NativeHostThreadInfo(PyObject*, PyObject*)
    {
        IsaacLabBridge::Host::NativeHost::HostThreadInfo info;
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().GetHostThreadInfo(info, error))
        {
            return RaiseRuntime(error);
        }
        return HostThreadInfoToDict(info);
    }

    static PyObject* NativeDebugInjectOffscreenReadback(PyObject*, PyObject* args, PyObject* kwargs)
    {
        static const char* kwlist[] = { "capture_id", "pin", "state", "data", nullptr };
        unsigned long long captureId = 0;
        PyObject* pinObj = Py_None;
        const char* stateName = "Success";
        PyObject* dataObj = Py_None;
        if (!PyArg_ParseTupleAndKeywords(
                args, kwargs, "K|OsO:debug_inject_offscreen_readback", const_cast<char**>(kwlist),
                &captureId, &pinObj, &stateName, &dataObj))
        {
            return nullptr;
        }
        IsaacLabBridge::Host::NativeHost::FramePin pin;
        if (!ParseFramePin(pinObj, pin))
        {
            return nullptr;
        }
        auto state = IsaacLabBridge::Host::NativeHost::OffscreenReadbackState::Success;
        if (stateName)
        {
            const AZStd::string name(stateName);
            if (name == "Success" || name == "success")
            {
                state = IsaacLabBridge::Host::NativeHost::OffscreenReadbackState::Success;
            }
            else if (name == "Failed" || name == "failed")
            {
                state = IsaacLabBridge::Host::NativeHost::OffscreenReadbackState::Failed;
            }
            else if (name == "Discarded" || name == "discarded")
            {
                state = IsaacLabBridge::Host::NativeHost::OffscreenReadbackState::Discarded;
            }
            else if (name == "Pending" || name == "pending")
            {
                state = IsaacLabBridge::Host::NativeHost::OffscreenReadbackState::Pending;
            }
            else
            {
                return RaiseValue("state must be Success, Failed, Discarded, or Pending");
            }
        }
        const void* data = nullptr;
        Py_ssize_t size = 0;
        if (dataObj != nullptr && dataObj != Py_None)
        {
            if (!PyBytes_Check(dataObj) && !PyByteArray_Check(dataObj))
            {
                PyErr_SetString(PyExc_TypeError, "data must be bytes, bytearray, or None");
                return nullptr;
            }
            if (PyBytes_Check(dataObj))
            {
                data = PyBytes_AS_STRING(dataObj);
                size = PyBytes_GET_SIZE(dataObj);
            }
            else
            {
                data = PyByteArray_AS_STRING(dataObj);
                size = PyByteArray_GET_SIZE(dataObj);
            }
        }
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().DebugInjectOffscreenReadback(
                static_cast<std::uint64_t>(captureId), pin, state, data, static_cast<size_t>(size), error))
        {
            return RaiseRuntime(error);
        }
        Py_RETURN_NONE;
    }


    static PyObject* NativeRemoteConsole(PyObject*, PyObject* args)
    {
        int disable = 0;
        if (!PyArg_ParseTuple(args, "|p:remote_console", &disable)) { return nullptr; }
        AZStd::string result, error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().RemoteConsole(disable != 0, result, error)) { return RaiseRuntime(error); }
        return PyUnicode_FromStringAndSize(result.data(), static_cast<Py_ssize_t>(result.size()));
    }

    static PyObject* NativeUpdateTransforms(PyObject*, PyObject* args, PyObject* kwargs)
    {
        static const char* kwlist[] = { "frame_id", "ids", "positions", "quaternions", nullptr };
        long long frameId = 0;
        PyObject* idsObj = nullptr;
        PyObject* posObj = nullptr;
        PyObject* quatObj = nullptr;
        if (!PyArg_ParseTupleAndKeywords(
                args, kwargs, "LOOO:update_transforms", const_cast<char**>(kwlist), &frameId, &idsObj, &posObj, &quatObj))
        {
            return nullptr;
        }
        BufferView ids;
        BufferView positions;
        BufferView quaternions;
        const Py_ssize_t idsShape[] = { -1 };
        if (!ids.Acquire(idsObj, "ids", "q", 1, idsShape))
        {
            return nullptr;
        }
        const Py_ssize_t n = ids.view.shape[0];
        const Py_ssize_t posShape[] = { n, 3 };
        const Py_ssize_t quatShape[] = { n, 4 };
        if (!positions.Acquire(posObj, "positions", "f", 2, posShape) || !quaternions.Acquire(quatObj, "quaternions", "f", 2, quatShape))
        {
            return nullptr;
        }
        IsaacLabBridge::Host::NativeHost::SubmitReceipt receipt;
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().UpdateTransforms(
                static_cast<std::int64_t>(frameId),
                static_cast<const std::int64_t*>(ids.view.buf),
                static_cast<const float*>(positions.view.buf),
                static_cast<const float*>(quaternions.view.buf),
                static_cast<size_t>(n),
                receipt,
                error))
        {
            if (error.find("not open") != AZStd::string::npos || error.find("pending") != AZStd::string::npos ||
                error.find("load_scene") != AZStd::string::npos || error.find("generation changed") != AZStd::string::npos)
            {
                return RaiseRuntime(error);
            }
            return RaiseValue(error);
        }
        return ReceiptToDict(receipt);
    }

    static PyObject* NativeGetWorldTransforms(PyObject*, PyObject* args, PyObject* kwargs)
    {
        static const char* kwlist[] = { "ids", nullptr };
        PyObject* idsObj = nullptr;
        if (!PyArg_ParseTupleAndKeywords(args, kwargs, "O:get_world_transforms", const_cast<char**>(kwlist), &idsObj))
        {
            return nullptr;
        }
        BufferView ids;
        const Py_ssize_t shape[] = { -1 };
        if (!ids.Acquire(idsObj, "ids", "q", 1, shape))
        {
            return nullptr;
        }
        const Py_ssize_t n = ids.view.shape[0];
        std::vector<float> matrices(static_cast<size_t>(n) * 16, 0.0f);
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().GetWorldTransforms(
                static_cast<const std::int64_t*>(ids.view.buf), static_cast<size_t>(n), matrices.data(), error))
        {
            if (error.find("Unknown") != AZStd::string::npos)
            {
                return RaiseValue(error);
            }
            return RaiseRuntime(error);
        }
        PyObject* mem = PyMemoryView_FromMemory(reinterpret_cast<char*>(matrices.data()), static_cast<Py_ssize_t>(matrices.size() * sizeof(float)), PyBUF_READ);
        if (mem == nullptr)
        {
            return nullptr;
        }
        // Copy into a new bytes object then let numpy wrap on the Python side is awkward
        // without the numpy C API. Return a nested list that numpy can convert, or a
        // contiguous bytes object plus a helper. Prefer a list of lists for zero new deps.
        PyObject* result = PyList_New(n);
        if (result == nullptr)
        {
            Py_DECREF(mem);
            return nullptr;
        }
        Py_DECREF(mem);
        for (Py_ssize_t i = 0; i < n; ++i)
        {
            PyObject* row4 = PyList_New(4);
            if (row4 == nullptr)
            {
                Py_DECREF(result);
                return nullptr;
            }
            for (int r = 0; r < 4; ++r)
            {
                PyObject* row = PyList_New(4);
                if (row == nullptr)
                {
                    Py_DECREF(row4);
                    Py_DECREF(result);
                    return nullptr;
                }
                for (int c = 0; c < 4; ++c)
                {
                    PyObject* value = PyFloat_FromDouble(static_cast<double>(matrices[static_cast<size_t>(i) * 16 + r * 4 + c]));
                    if (value == nullptr)
                    {
                        Py_DECREF(row);
                        Py_DECREF(row4);
                        Py_DECREF(result);
                        return nullptr;
                    }
                    PyList_SET_ITEM(row, c, value);
                }
                PyList_SET_ITEM(row4, r, row);
            }
            PyList_SET_ITEM(result, i, row4);
        }
        return result;
    }

    static PyMethodDef g_methods[] = {
        { "load_mapped_scene", reinterpret_cast<PyCFunction>(NativeLoadMappedScene), METH_VARARGS | METH_KEYWORDS,
          "Load a native-only provider-path/cached-model descriptor; return the bound generation." },
        { "get_mapped_scene", NativeGetMappedScene, METH_NOARGS,
          "Return JSON of actual mapped owner/visual entity IDs and model readiness." },
        { "get_mapped_materials", NativeGetMappedMaterials, METH_NOARGS,
          "Return JSON material property readback for the loaded mapped scene." },
        { "apply_task_lighting", reinterpret_cast<PyCFunction>(NativeApplyTaskLighting),
          METH_VARARGS | METH_KEYWORDS,
          "Apply sky/IBL/Sun product paths and intensities from a JSON descriptor after IsaacLabEmpty is ready." },
        { "get_task_lighting", NativeGetTaskLighting, METH_NOARGS,
          "Return JSON readback of live Global Sky cubemap/IBL paths and Sun color/intensity." },
        { "set_mapped_material_properties", reinterpret_cast<PyCFunction>(NativeSetMappedMaterialProperties),
          METH_VARARGS | METH_KEYWORDS,
          "Write supported numeric properties onto already-loaded mapped Atom material instances. JSON descriptor writes array with path/visual_index/slot/base_color. Fail-closed." },
        { "upload_and_bind_mapped_material_texture", reinterpret_cast<PyCFunction>(NativeUploadAndBindMappedMaterialTexture),
          METH_VARARGS | METH_KEYWORDS,
          "PTC-74: upload uint8 HxWxC pixels and bind to mapped material texture_slot (base_color|roughness). Fail-closed. Not a VisualMaterial channel." },
        { "get_segmentation_id_table", NativeGetSegmentationIdTable, METH_NOARGS,
          "Return JSON joining mapped (path, visual_index) to runtime object_id / written_id. Not LabelsAPI." },
        { "create", reinterpret_cast<PyCFunction>(NativeCreate), METH_VARARGS | METH_KEYWORDS,
          "Create the in-process O3DE host and request IsaacLabEmpty. Default create_window=True keeps the Phase 1 windowed path. create_window=False or headless_probe=True is the R04-only windowless DX12 console-mode probe and does not change the default." },
        { "tick", NativeTick, METH_NOARGS, "Pump the Windows message loop, apply any pending transforms, and tick the engine once." },
        { "load_min_scene", NativeLoadMinScene, METH_NOARGS, "Request LoadLevel isaaclabempty from existing cache (once)." },
        { "load_scene", reinterpret_cast<PyCFunction>(NativeLoadScene), METH_VARARGS | METH_KEYWORDS,
          "Wait for the final root-spawnable generation and create probe entities for the given int64 ids." },
        { "update_transforms", reinterpret_cast<PyCFunction>(NativeUpdateTransforms), METH_VARARGS | METH_KEYWORDS,
          "Validate and copy a CPU-contiguous transform batch into a native-owned pending buffer." },
        { "get_world_transforms", reinterpret_cast<PyCFunction>(NativeGetWorldTransforms), METH_VARARGS | METH_KEYWORDS,
          "Read back current world matrices for the given ids as nested lists [N][4][4]." },
        { "close", NativeClose, METH_NOARGS, "Shut down the host (idempotent)." },
        { "set_application_multisample_samples", (PyCFunction)NativeSetApplicationMultisampleSamples, METH_VARARGS,
          "Set Atom application-level MSAA sample count (1/2/4/8). Rewrites supervariant and all scene pipelines." },
        { "get_application_multisample_samples", (PyCFunction)NativeGetApplicationMultisampleSamples, METH_NOARGS,
          "Return the Host application-level MSAA sample count last applied." },
        { "is_open", NativeIsOpen, METH_NOARGS, "Return True if the host is running." },
        { "pid", NativePid, METH_NOARGS, "Return the current process id." },
        { "window_handle", NativeWindowHandle, METH_NOARGS, "Return the default Atom window handle as an integer (0 if none)." },
        { "can_capture", NativeCanCapture, METH_NOARGS,
          "Return FrameCaptureRequests::CanCapture(). This is only !IsNullRHI() and does not inspect HWND; it cannot close appendix A.6 alone." },
        { "is_null_rhi", NativeIsNullRhi, METH_NOARGS, "Return AZ::RHI::IsNullRHI()." },
        { "default_viewport_available", NativeDefaultViewportAvailable, METH_NOARGS,
          "Return True if the default Atom ViewportContext exists." },
        { "capture_diagnostics", NativeCaptureDiagnostics, METH_NOARGS,
          "Return HWND, CanCapture, NullRHI, viewport, create_window, RHI name, and ApplicationType flags." },
        { "request_frame_capture", NativeRequestFrameCapture, METH_VARARGS, "Request new owned-swapchain PPM/DDS under host log_path; return JSON receipt." },
        { "frame_capture_status", NativeFrameCaptureStatus, METH_NOARGS, "Return asynchronous Atom readback receipt JSON; this is not compositor-present proof." },
        { "runtime_metadata", NativeRuntimeMetadata, METH_NOARGS, "Read current viewport camera, VSync and RHI; never changes settings or enables GPU queries. Returns JSON." },
        { "dump_live_pass_tree", NativeDumpLivePassTree, METH_NOARGS, "R00 read-only dump of the live Atom Pass tree, attachment descriptors, size sources and clear values after at least one Tick. Returns JSON. Does not capture frames." },
        { "set_offscreen_camera_pose", reinterpret_cast<PyCFunction>(NativeSetOffscreenCameraPose), METH_VARARGS | METH_KEYWORDS,
          "Set the offscreen View pose from quat_w_world (convention=world: +X forward / +Z up / +Y left). Applies a fixed RotZ(-pi/2) to Atom SetCameraTransform. Returns a dict of the applied conversion." },
        { "set_offscreen_camera_projection", reinterpret_cast<PyCFunction>(NativeSetOffscreenCameraProjection), METH_VARARGS | METH_KEYWORDS,
          "Set the offscreen View projection from fx,fy,cx,cy,near,far,width,height via SetViewToClipMatrix (reverse-Z MakeFrustumMatrixRH). width/height must match the view." },
        { "set_offscreen_tile_camera_pose", reinterpret_cast<PyCFunction>(NativeSetOffscreenTileCameraPose), METH_VARARGS | METH_KEYWORDS,
          "Set one tiled atlas cell pose (quat_w_world). Requires create_offscreen_tiled_view." },
        { "set_offscreen_tile_camera_projection", reinterpret_cast<PyCFunction>(NativeSetOffscreenTileCameraProjection), METH_VARARGS | METH_KEYWORDS,
          "Set one tiled atlas cell projection. width/height must equal the tile size, not the atlas." },
        { "create_offscreen_view", reinterpret_cast<PyCFunction>(NativeCreateOffscreenView), METH_VARARGS | METH_KEYWORDS,
          "Create an offscreen MainPipelineRenderToTexture view on the existing singleton NativeHost. Does not start a second Host." },
        { "create_offscreen_tiled_view", reinterpret_cast<PyCFunction>(NativeCreateOffscreenTiledView), METH_VARARGS | METH_KEYWORDS,
          "Create one atlas offscreen pipeline with N tile Views (product tiled path)." },
        { "destroy_offscreen_view", NativeDestroyOffscreenView, METH_VARARGS,
          "Destroy an offscreen RTT view created by create_offscreen_view." },
        { "submit_offscreen_shared_export", reinterpret_cast<PyCFunction>(NativeSubmitOffscreenSharedExport), METH_VARARGS | METH_KEYWORDS,
            "submit a DX12 shared-handle export of one offscreen AOV (NVIDIA experimental, not default)" },
        { "poll_offscreen_shared_export", NativePollOffscreenSharedExport, METH_VARARGS,
            "poll a previously submitted DX12 shared-handle export" },
        { "release_offscreen_shared_export", NativeReleaseOffscreenSharedExport, METH_VARARGS,
            "release exported NT handles and the shareable DX12 buffer" },
        { "submit_offscreen_readback", reinterpret_cast<PyCFunction>(NativeSubmitOffscreenReadback), METH_VARARGS | METH_KEYWORDS,
          "Submit CapturePassAttachmentWithCallback for exactly one AOV (Color=1 or DepthLinear=2). Returns capture_id. Does not pump tick(). Optional slot_name/pass_hierarchy override is for fail-closed tests." },
        { "poll_offscreen_readback", NativePollOffscreenReadback, METH_VARARGS,
          "Poll a submitted offscreen readback without pumping tick(). Returns None if pending, or a metadata dict (no staging memoryview) once complete." },
        { "copy_offscreen_readback", NativeCopyOffscreenReadback, METH_VARARGS,
          "Copy a successful offscreen staging buffer. With one argument, returns a descriptor dict plus independent bytes in 'data'. With a writable destination, copies into that buffer. Does not pump tick()." },
        { "host_thread_info", NativeHostThreadInfo, METH_NOARGS,
          "Return Host/Tick thread id/name, last callback thread, monotonic capture ids, and discard counters." },
        { "debug_inject_offscreen_readback", reinterpret_cast<PyCFunction>(NativeDebugInjectOffscreenReadback), METH_VARARGS | METH_KEYWORDS,
          "Test-only: inject a synthetic/late offscreen callback through the capture_id/frame_id validation path." },
        { "remote_console", NativeRemoteConsole, METH_VARARGS, "Inspect actual host RemoteConsole; optional True disables its host-local CVar. Returns JSON." },
        { "tick_count", NativeTickCount, METH_NOARGS, "Return the number of successful tick() calls in this session." },
        { "level_requested", NativeLevelRequested, METH_NOARGS, "Return True if LoadLevel isaaclabempty was issued." },
        { "scene_ready", NativeSceneReady, METH_NOARGS, "Return True after OnRootSpawnableReady for the latest generation." },
        { "scene_generation", NativeSceneGeneration, METH_NOARGS, "Return the latest assigned root spawnable generation." },
        { "last_tick_receipt", NativeLastTickReceipt, METH_NOARGS, "Return the receipt recorded by the last successful tick()." },
        { nullptr, nullptr, 0, nullptr }
    };

    static struct PyModuleDef g_module = {
        PyModuleDef_HEAD_INIT,
        "isaaclab_o3de_native",
        "In-process O3DE Atom host for Isaac Lab (Python 3.12).",
        -1,
        g_methods
    };

    PyMODINIT_FUNC PyInit_isaaclab_o3de_native()
    {
        PyObject* module = PyModule_Create(&g_module);
        if (module == nullptr)
        {
            return nullptr;
        }
        PyModule_AddIntConstant(module, "OFFSCREEN_AOV_COLOR", 1);
        PyModule_AddIntConstant(module, "OFFSCREEN_AOV_DEPTH_LINEAR", 2);
        PyModule_AddIntConstant(module, "OFFSCREEN_AOV_SEGMENTATION_ID", 4);
        return module;
    }
}