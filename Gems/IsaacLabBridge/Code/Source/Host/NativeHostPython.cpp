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
            "engine_path", "project_path", "profile_bin_path", "project_build_path", "log_path", nullptr
        };
        const char* enginePath = nullptr;
        const char* projectPath = nullptr;
        const char* profileBinPath = nullptr;
        const char* projectBuildPath = "build/windows";
        const char* logPath = "";
        if (!PyArg_ParseTupleAndKeywords(
                args,
                kwargs,
                "sss|ss:create",
                const_cast<char**>(kwlist),
                &enginePath,
                &projectPath,
                &profileBinPath,
                &projectBuildPath,
                &logPath))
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
        { "create", reinterpret_cast<PyCFunction>(NativeCreate), METH_VARARGS | METH_KEYWORDS,
          "Create the in-process O3DE host, open a window, and request IsaacLabEmpty." },
        { "tick", NativeTick, METH_NOARGS, "Pump the Windows message loop, apply any pending transforms, and tick the engine once." },
        { "load_min_scene", NativeLoadMinScene, METH_NOARGS, "Request LoadLevel isaaclabempty from existing cache (once)." },
        { "load_scene", reinterpret_cast<PyCFunction>(NativeLoadScene), METH_VARARGS | METH_KEYWORDS,
          "Wait for the final root-spawnable generation and create probe entities for the given int64 ids." },
        { "update_transforms", reinterpret_cast<PyCFunction>(NativeUpdateTransforms), METH_VARARGS | METH_KEYWORDS,
          "Validate and copy a CPU-contiguous transform batch into a native-owned pending buffer." },
        { "get_world_transforms", reinterpret_cast<PyCFunction>(NativeGetWorldTransforms), METH_VARARGS | METH_KEYWORDS,
          "Read back current world matrices for the given ids as nested lists [N][4][4]." },
        { "close", NativeClose, METH_NOARGS, "Shut down the host (idempotent)." },
        { "is_open", NativeIsOpen, METH_NOARGS, "Return True if the host is running." },
        { "pid", NativePid, METH_NOARGS, "Return the current process id." },
        { "window_handle", NativeWindowHandle, METH_NOARGS, "Return the default Atom window handle as an integer." },
        { "request_frame_capture", NativeRequestFrameCapture, METH_VARARGS, "Request new owned-swapchain PPM/DDS under host log_path; return JSON receipt." },
        { "frame_capture_status", NativeFrameCaptureStatus, METH_NOARGS, "Return asynchronous Atom readback receipt JSON; this is not compositor-present proof." },
        { "runtime_metadata", NativeRuntimeMetadata, METH_NOARGS, "Read current viewport camera, VSync and RHI; never changes settings or enables GPU queries. Returns JSON." },
        { "dump_live_pass_tree", NativeDumpLivePassTree, METH_NOARGS, "R00 read-only dump of the live Atom Pass tree, attachment descriptors, size sources and clear values after at least one Tick. Returns JSON. Does not capture frames." },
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
        return PyModule_Create(&g_module);
    }
}