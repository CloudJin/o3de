# Copyright (c) Contributors to the Open 3D Engine Project.
#
# Build-time gate only. Does not copy, attrib, or overwrite any DLL/pyd.
# Attached to Gem::IsaacLabBridge.NativeHost via PRE_BUILD so ClCompile/Link
# cannot run when Configuration does not match the OutDir runtime DLLs.
#
# On this project, bin/host_profile is a dedicated pyd output folder (so the
# module is never placed next to engine python3.dll in bin/profile). The
# folder name does not mean the frozen runtime is profile: those DLLs match
# bin/release. Linking Configuration=profile into that directory has crashed
# Create. Use /p:Configuration=release.

cmake_minimum_required(VERSION 3.24)

if(NOT DEFINED NH_CONFIGURATION OR NH_CONFIGURATION STREQUAL "")
    message(FATAL_ERROR "NativeHost cfg gate: NH_CONFIGURATION is missing.")
endif()
if(NOT DEFINED NH_OUTDIR OR NH_OUTDIR STREQUAL "")
    message(FATAL_ERROR "NativeHost cfg gate: NH_OUTDIR is missing.")
endif()
if(NOT DEFINED NH_BUILD_ROOT OR NH_BUILD_ROOT STREQUAL "")
    message(FATAL_ERROR "NativeHost cfg gate: NH_BUILD_ROOT is missing.")
endif()

file(TO_CMAKE_PATH "${NH_OUTDIR}" _outdir)
file(TO_CMAKE_PATH "${NH_BUILD_ROOT}" _root)
string(REGEX REPLACE "/+$" "" _outdir "${_outdir}")
string(REGEX REPLACE "/+$" "" _root "${_root}")
string(TOLOWER "${NH_CONFIGURATION}" _cfg)

# Rule 1 (must hard-fail): bin/host_profile requires Configuration=release.
string(TOLOWER "${_outdir}" _outdir_lc)
if(_outdir_lc MATCHES "/bin/host_profile$")
    if(NOT _cfg STREQUAL "release")
        message(FATAL_ERROR
            "IsaacLabBridge NativeHost configuration gate FAILED.\n"
            "OutDir is bin/host_profile, which holds frozen RELEASE runtime DLLs (not profile/debug).\n"
            "Building with Configuration=${NH_CONFIGURATION} links ${NH_CONFIGURATION} libs into that folder and can crash Create.\n"
            "Use: MSBuild IsaacLabBridge.NativeHost.vcxproj /t:Build /p:Configuration=release /p:Platform=x64 /p:BuildProjectReferences=false\n"
            "Hard gate failed: OutDir is bin/host_profile (frozen runtime is release), which is inconsistent with Configuration=${NH_CONFIGURATION}. Use /p:Configuration=release, not profile or debug.\n"
            "硬闸失败：OutDir 为 bin/host_profile，其中冻结运行库实为 release，与 ${NH_CONFIGURATION} 不一致。请使用 /p:Configuration=release，不要用 profile 或 debug。"
        )
    endif()
endif()

# Rule 2: OutDir AzFramework.dll / AzCore.dll must match bin/<Configuration>.
function(nh_sha256 path outvar)
    if(NOT EXISTS "${path}")
        set(${outvar} "" PARENT_SCOPE)
        return()
    endif()
    file(SHA256 "${path}" _h)
    set(${outvar} "${_h}" PARENT_SCOPE)
endfunction()

set(_azf_out "${_outdir}/AzFramework.dll")
set(_azc_out "${_outdir}/AzCore.dll")
set(_azf_rel "${_root}/bin/release/AzFramework.dll")
set(_azf_pro "${_root}/bin/profile/AzFramework.dll")
set(_azc_rel "${_root}/bin/release/AzCore.dll")
set(_azc_pro "${_root}/bin/profile/AzCore.dll")

nh_sha256("${_azf_out}" _h_azf_out)
nh_sha256("${_azc_out}" _h_azc_out)
nh_sha256("${_azf_rel}" _h_azf_rel)
nh_sha256("${_azf_pro}" _h_azf_pro)
nh_sha256("${_azc_rel}" _h_azc_rel)
nh_sha256("${_azc_pro}" _h_azc_pro)

if(_h_azf_out STREQUAL "")
    message(FATAL_ERROR "NativeHost cfg gate: missing OutDir AzFramework.dll: ${_azf_out}")
endif()
if(_h_azc_out STREQUAL "")
    message(FATAL_ERROR "NativeHost cfg gate: missing OutDir AzCore.dll: ${_azc_out}")
endif()

if(_cfg STREQUAL "release")
    set(_expect_azf "${_h_azf_rel}")
    set(_expect_azc "${_h_azc_rel}")
    set(_expect_dir "bin/release")
elseif(_cfg STREQUAL "profile")
    set(_expect_azf "${_h_azf_pro}")
    set(_expect_azc "${_h_azc_pro}")
    set(_expect_dir "bin/profile")
elseif(_cfg STREQUAL "debug")
    set(_expect_azf "")
    set(_expect_azc "")
    set(_expect_dir "bin/debug")
else()
    message(FATAL_ERROR "NativeHost cfg gate: unknown Configuration='${NH_CONFIGURATION}'")
endif()

if(_expect_azf STREQUAL "" OR _expect_azc STREQUAL "")
    message(FATAL_ERROR
        "NativeHost cfg gate: cannot hash ${_expect_dir} AzFramework.dll/AzCore.dll for Configuration=${NH_CONFIGURATION}.\n"
        "OutDir AzFramework=${_h_azf_out}\n"
        "OutDir AzCore=${_h_azc_out}"
    )
endif()

if((NOT _h_azf_out STREQUAL _expect_azf) OR (NOT _h_azc_out STREQUAL _expect_azc))
    message(FATAL_ERROR
        "IsaacLabBridge NativeHost configuration gate FAILED (DLL hash mismatch).\n"
        "Configuration=${NH_CONFIGURATION} requires OutDir DLLs to match ${_expect_dir}.\n"
        "OutDir AzFramework.dll sha256=${_h_azf_out}\n"
        "bin/release AzFramework.dll sha256=${_h_azf_rel}\n"
        "bin/profile AzFramework.dll sha256=${_h_azf_pro}\n"
        "OutDir AzCore.dll sha256=${_h_azc_out}\n"
        "bin/release AzCore.dll sha256=${_h_azc_rel}\n"
        "bin/profile AzCore.dll sha256=${_h_azc_pro}\n"
        "Hard gate failed: OutDir AzFramework/AzCore do not match bin/${_cfg}. Frozen DLLs in host_profile must match release. Use /p:Configuration=release.\n"
        "硬闸失败：OutDir 中的 AzFramework/AzCore 与 ${_expect_dir} 不一致。host_profile 中的冻结 DLL 应与 release 相同。请使用 /p:Configuration=release。"
    )
endif()

message(STATUS "NativeHost cfg gate OK: Configuration=${NH_CONFIGURATION} matches OutDir runtime DLLs (${_expect_dir}). AzFramework=${_h_azf_out}")
