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

namespace
{
    PyObject* RaiseError(const AZStd::string& message)
    {
        PyErr_SetString(PyExc_RuntimeError, message.c_str());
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
            return RaiseError(error);
        }
        Py_RETURN_NONE;
    }

    static PyObject* NativeTick(PyObject*, PyObject*)
    {
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().Tick(error))
        {
            return RaiseError(error);
        }
        Py_RETURN_NONE;
    }

    static PyObject* NativeLoadMinScene(PyObject*, PyObject*)
    {
        AZStd::string error;
        if (!IsaacLabBridge::Host::NativeHost::Instance().LoadMinScene(error))
        {
            return RaiseError(error);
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

    static PyMethodDef g_methods[] = {
        { "create", reinterpret_cast<PyCFunction>(NativeCreate), METH_VARARGS | METH_KEYWORDS,
            "Create the in-process O3DE host, open a window, and request IsaacLabEmpty." },
        { "tick", NativeTick, METH_NOARGS, "Pump the Windows message loop and tick the engine once." },
        { "load_min_scene", NativeLoadMinScene, METH_NOARGS, "Request LoadLevel isaaclabempty from existing cache." },
        { "close", NativeClose, METH_NOARGS, "Shut down the host (idempotent)." },
        { "is_open", NativeIsOpen, METH_NOARGS, "Return True if the host is running." },
        { "pid", NativePid, METH_NOARGS, "Return the current process id." },
        { "window_handle", NativeWindowHandle, METH_NOARGS, "Return the default Atom window handle as an integer." },
        { "tick_count", NativeTickCount, METH_NOARGS, "Return the number of successful tick() calls in this session." },
        { "level_requested", NativeLevelRequested, METH_NOARGS, "Return True if LoadLevel isaaclabempty was issued." },
        { nullptr, nullptr, 0, nullptr }
    };

    static struct PyModuleDef g_module = {
        PyModuleDef_HEAD_INIT,
        "isaaclab_o3de_native",
        "In-process O3DE Atom host for Isaac Lab (N01). Does not start GameLauncher, TCP 7432, or pose shm.",
        -1,
        g_methods
    };
}

PyMODINIT_FUNC PyInit_isaaclab_o3de_native()
{
    return PyModule_Create(&g_module);
}