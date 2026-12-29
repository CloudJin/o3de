# Copyright (c) Contributors to the Open 3D Engine Project.
# For complete copyright and license terms please see the LICENSE at the root of this distribution.
#
# SPDX-License-Identifier: Apache-2.0 OR MIT
#

# Currently we are in the Code folder: ${CMAKE_CURRENT_LIST_DIR}
# Get the platform specific folder ${pal_dir} for the current folder: ${CMAKE_CURRENT_LIST_DIR}/Platform/${PAL_PLATFORM_NAME}
# Note: o3de_pal_dir will take care of the details for us, as this may be a restricted platform
#       in which case it will see if that platform is present here or in the restricted folder.
#       i.e. It could here in our gem : Gems/IsaacLabBridge/Code/Platform/<platorm_name>  or
#            <restricted_folder>/<platform_name>/Gems/IsaacLabBridge/Code
o3de_pal_dir(pal_dir ${CMAKE_CURRENT_LIST_DIR}/Platform/${PAL_PLATFORM_NAME} "${gem_restricted_path}" "${gem_path}" "${gem_parent_relative_path}")

# Now that we have the platform abstraction layer (PAL) folder for this folder, thats where we will find the
# traits for this platform. Traits for a platform are defines for things like whether or not something in this gem
# is supported by this platform.
include(${pal_dir}/PAL_${PAL_PLATFORM_NAME_LOWERCASE}.cmake)

# Check to see if building the Gem Modules are supported for the current platform
if(NOT PAL_TRAIT_ISAACLABBRIDGE_SUPPORTED)
    return()
endif()

# The ${gem_name}.API target declares the common interface that users of this gem should depend on in their targets
ly_add_target(
    NAME ${gem_name}.API INTERFACE
    NAMESPACE Gem
    FILES_CMAKE
        isaaclabbridge_api_files.cmake
        ${pal_dir}/isaaclabbridge_api_files.cmake
    INCLUDE_DIRECTORIES
        INTERFACE
            Include
    BUILD_DEPENDENCIES
        INTERFACE
           AZ::AzCore
)

# The ${gem_name}.Private.Object target is an internal target
# It should not be used outside of this Gems CMakeLists.txt
ly_add_target(
    NAME ${gem_name}.Private.Object STATIC
    NAMESPACE Gem
    FILES_CMAKE
        isaaclabbridge_private_files.cmake
        ${pal_dir}/isaaclabbridge_private_files.cmake
    TARGET_PROPERTIES
        O3DE_PRIVATE_TARGET TRUE
    INCLUDE_DIRECTORIES
        PRIVATE
            Include
            Source
    BUILD_DEPENDENCIES
        PUBLIC
            AZ::AzCore
            AZ::AzFramework
            # MeshComponent / ModelAsset integration for the spawned scene entities
            # (transitively provides the Atom header directories).
            Gem::CommonFeaturesAtom.Public
)

# Here add ${gem_name} target, it depends on the Private Object library and Public API interface
ly_add_target(
    NAME ${gem_name} ${PAL_TRAIT_MONOLITHIC_DRIVEN_MODULE_TYPE}
    NAMESPACE Gem
    FILES_CMAKE
        isaaclabbridge_shared_files.cmake
        ${pal_dir}/isaaclabbridge_shared_files.cmake
    INCLUDE_DIRECTORIES
        PUBLIC
            Include
        PRIVATE
            Source
    BUILD_DEPENDENCIES
        PUBLIC
            Gem::${gem_name}.API
        PRIVATE
            Gem::${gem_name}.Private.Object
)

# Include the gem name into the Client Module source file
# for use with the AZ_DECLARE_MODULE_CLASS macro
# This is to allow renaming of the gem to also cause
# the CreateModuleClass_Gem_<gem-name> function which
# is used to bootstrap the gem in monolithic builds to link to the new gem name
ly_add_source_properties(
SOURCES
    Source/Clients/IsaacLabBridgeModule.cpp
PROPERTY COMPILE_DEFINITIONS
    VALUES
        O3DE_GEM_NAME=${gem_name}
        O3DE_GEM_VERSION=${gem_version})

# By default, we will specify that the above target ${gem_name} would be used by
# Client and Server type targets when this gem is enabled.  If you don't want it
# active in Clients or Servers by default, delete one of both of the following lines:
ly_create_alias(NAME ${gem_name}.Clients NAMESPACE Gem TARGETS Gem::${gem_name})
ly_create_alias(NAME ${gem_name}.Servers NAMESPACE Gem TARGETS Gem::${gem_name})
ly_create_alias(NAME ${gem_name}.Unified NAMESPACE Gem TARGETS Gem::${gem_name})

# For the Client and Server variants of ${gem_name} Gem, an alias to the ${gem_name}.API target will be made
ly_create_alias(NAME ${gem_name}.Clients.API NAMESPACE Gem TARGETS Gem::${gem_name}.API)
ly_create_alias(NAME ${gem_name}.Servers.API NAMESPACE Gem TARGETS Gem::${gem_name}.API)
ly_create_alias(NAME ${gem_name}.Unified.API NAMESPACE Gem TARGETS Gem::${gem_name}.API)

# Add in CMake dependencies for each gem dependency listed in this gem's gem.json file
# for the Clients, Servers, Unified gem variants
o3de_add_variant_dependencies_for_gem_dependencies(GEM_NAME ${gem_name} VARIANTS Clients Servers Unified)

# If we are on a host platform, we want to add the host tools targets like the ${gem_name}.Editor MODULE target
if(PAL_TRAIT_BUILD_HOST_TOOLS)
    # The ${gem_name}.Editor.API target can be used by other gems that want to interact with the ${gem_name}.Editor module
    ly_add_target(
        NAME ${gem_name}.Editor.API INTERFACE
        NAMESPACE Gem
        FILES_CMAKE
            isaaclabbridge_editor_api_files.cmake
            ${pal_dir}/isaaclabbridge_editor_api_files.cmake
        INCLUDE_DIRECTORIES
            INTERFACE
                Include
        BUILD_DEPENDENCIES
            INTERFACE
                AZ::AzToolsFramework
    )

    # The ${gem_name}.Editor.Private.Object target is an internal target
    # which is only to be used by this gems CMakeLists.txt and any subdirectories
    # Other gems should not use this target
    ly_add_target(
        NAME ${gem_name}.Editor.Private.Object STATIC
        NAMESPACE Gem
        FILES_CMAKE
            isaaclabbridge_editor_private_files.cmake
        TARGET_PROPERTIES
            O3DE_PRIVATE_TARGET TRUE
        INCLUDE_DIRECTORIES
            PRIVATE
                Include
                Source
        BUILD_DEPENDENCIES
            PUBLIC
                AZ::AzToolsFramework
                ${gem_name}.Private.Object
    )

    ly_add_target(
        NAME ${gem_name}.Editor GEM_MODULE
        NAMESPACE Gem
        AUTOMOC
        FILES_CMAKE
            isaaclabbridge_editor_shared_files.cmake
        INCLUDE_DIRECTORIES
            PRIVATE
                Source
            PUBLIC
                Include
        BUILD_DEPENDENCIES
            PUBLIC
                Gem::${gem_name}.Editor.API
            PRIVATE
                Gem::${gem_name}.Editor.Private.Object
    )

    # Include the gem name into the Editor Module source file
    # for use with the AZ_DECLARE_MODULE_CLASS macro
    # This is to allow renaming of the gem to also cause
    # the CreateModuleClass_Gem_<gem-name> function which
    # is used to bootstrap the gem in monolithic builds to link to the new gem name
    ly_add_source_properties(
    SOURCES
        Source/Tools/IsaacLabBridgeEditorModule.cpp
    PROPERTY COMPILE_DEFINITIONS
        VALUES
            O3DE_GEM_NAME=${gem_name}
            O3DE_GEM_VERSION=${gem_version})

    # By default, we will specify that the above target ${gem_name} would be used by
    # Tool and Builder type targets when this gem is enabled.  If you don't want it
    # active in Tools or Builders by default, delete one of both of the following lines:
    ly_create_alias(NAME ${gem_name}.Tools    NAMESPACE Gem TARGETS Gem::${gem_name}.Editor)
    ly_create_alias(NAME ${gem_name}.Builders NAMESPACE Gem TARGETS Gem::${gem_name}.Editor)

    # For the Tools and Builders variants of ${gem_name} Gem, an alias to the ${gem_name}.Editor API target will be made
    ly_create_alias(NAME ${gem_name}.Tools.API NAMESPACE Gem TARGETS Gem::${gem_name}.Editor.API)
    ly_create_alias(NAME ${gem_name}.Builders.API NAMESPACE Gem TARGETS Gem::${gem_name}.Editor.API)

    # Add in CMake dependencies for each gem dependency listed in this gem's gem.json file
    # for the Tools and Builders gem variants
    o3de_add_variant_dependencies_for_gem_dependencies(GEM_NAME ${gem_name} VARIANTS Tools Builders)
endif()

################################################################################
# Tests
################################################################################
# See if globally, tests are supported
if(PAL_TRAIT_BUILD_TESTS_SUPPORTED)
    # We globally support tests, see if we support tests on this platform for ${gem_name}.Tests
    if(PAL_TRAIT_ISAACLABBRIDGE_TEST_SUPPORTED)
        # We support ${gem_name}.Tests on this platform, add dependency on the Private Object target
        ly_add_target(
            NAME ${gem_name}.Tests ${PAL_TRAIT_TEST_TARGET_TYPE}
            NAMESPACE Gem
            FILES_CMAKE
                isaaclabbridge_tests_files.cmake
            INCLUDE_DIRECTORIES
                PRIVATE
                    Tests
                    Source
                    Include
            BUILD_DEPENDENCIES
                PRIVATE
                    AZ::AzTest
                    AZ::AzFramework
                    Gem::${gem_name}.Private.Object
        )

        # Add ${gem_name}.Tests to googletest
        ly_add_googletest(
            NAME Gem::${gem_name}.Tests
        )
    endif()

    # If we are a host platform we want to add tools test like editor tests here
    if(PAL_TRAIT_BUILD_HOST_TOOLS)
        # We are a host platform, see if Editor tests are supported on this platform
        if(PAL_TRAIT_ISAACLABBRIDGE_EDITOR_TEST_SUPPORTED)
            # We support ${gem_name}.Editor.Tests on this platform, add ${gem_name}.Editor.Tests target which depends on
            # private ${gem_name}.Editor.Private.Object target
            ly_add_target(
                NAME ${gem_name}.Editor.Tests ${PAL_TRAIT_TEST_TARGET_TYPE}
                NAMESPACE Gem
                FILES_CMAKE
                    isaaclabbridge_editor_tests_files.cmake
                INCLUDE_DIRECTORIES
                    PRIVATE
                        Tests
                        Source
                        Include
                BUILD_DEPENDENCIES
                    PRIVATE
                        AZ::AzTest
                        Gem::${gem_name}.Editor.Private.Object
            )

            # Add ${gem_name}.Editor.Tests to googletest
            ly_add_googletest(
                NAME Gem::${gem_name}.Editor.Tests
            )
        endif()
    endif()
endif()

################################################################################
# N01 in-process Python 3.12 host (Windows only). New target; does not replace
# the existing IsaacLabBridge game module / IsaacLabBridge.dll.
################################################################################
if(WIN32)
    if(NOT ISAACLAB_PYTHON_ROOT)
        message(FATAL_ERROR "ISAACLAB_PYTHON_ROOT must be set to the Lab Python 3.12 root (the uv cpython-3.12 directory containing include/ and libs/python312.lib).")
    endif()
    set(_isaaclab_python_include "${ISAACLAB_PYTHON_ROOT}/include")
    set(_isaaclab_python_lib "${ISAACLAB_PYTHON_ROOT}/libs/python312.lib")
    if(NOT EXISTS "${_isaaclab_python_include}/Python.h")
        message(FATAL_ERROR "ISAACLAB_PYTHON_ROOT is missing include/Python.h: ${ISAACLAB_PYTHON_ROOT}")
    endif()
    if(NOT EXISTS "${_isaaclab_python_lib}")
        message(FATAL_ERROR "ISAACLAB_PYTHON_ROOT is missing libs/python312.lib: ${ISAACLAB_PYTHON_ROOT}")
    endif()

    ly_add_target(
        NAME ${gem_name}.NativeHost MODULE
        NAMESPACE Gem
        OUTPUT_NAME isaaclab_o3de_native
        FILES_CMAKE
            isaaclabbridge_host_files.cmake
        INCLUDE_DIRECTORIES
            PRIVATE
                Source
                Include
                ${_isaaclab_python_include}
        BUILD_DEPENDENCIES
            PRIVATE
                Gem::${gem_name}.Private.Object
                AZ::AzCore
                AZ::AzFramework
                AZ::AzFramework.NativeUI
                AZ::AzGameFramework
                Gem::Atom_Bootstrap.Headers
                Gem::Atom_RPI.Public
                Legacy::CryCommon
    )

    # Dedicated output folders: RELEASE stays in bin/host_profile (frozen release
    # runtime DLLs). PROFILE/DEBUG use bin/host_profile_forensic so their generated
    # runtime-dependency copy scripts cannot overwrite live product DLLs
    # (ptc76 forensic 2026-12-07 contamination of host_profile).
    set(_host_out_release "${CMAKE_BINARY_DIR}/bin/host_profile")
    set(_host_out_forensic "${CMAKE_BINARY_DIR}/bin/host_profile_forensic")
    set(_host_target "${gem_name}.NativeHost")
    set_target_properties(${_host_target} PROPERTIES
        RUNTIME_OUTPUT_DIRECTORY "${_host_out_release}"
        LIBRARY_OUTPUT_DIRECTORY "${_host_out_release}"
        ARCHIVE_OUTPUT_DIRECTORY "${_host_out_release}"
        PDB_OUTPUT_DIRECTORY "${_host_out_release}"
        PREFIX ""
        SUFFIX ".pyd"
        OUTPUT_NAME "isaaclab_o3de_native"
    )
    foreach(_cfg RELEASE RELWITHDEBINFO MINSIZEREL release RelWithDebInfo MinSizeRel)
        set_target_properties(${_host_target} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY_${_cfg} "${_host_out_release}"
            LIBRARY_OUTPUT_DIRECTORY_${_cfg} "${_host_out_release}"
            ARCHIVE_OUTPUT_DIRECTORY_${_cfg} "${_host_out_release}"
            PDB_OUTPUT_DIRECTORY_${_cfg} "${_host_out_release}"
        )
    endforeach()
    foreach(_cfg DEBUG PROFILE debug profile)
        set_target_properties(${_host_target} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY_${_cfg} "${_host_out_forensic}"
            LIBRARY_OUTPUT_DIRECTORY_${_cfg} "${_host_out_forensic}"
            ARCHIVE_OUTPUT_DIRECTORY_${_cfg} "${_host_out_forensic}"
            PDB_OUTPUT_DIRECTORY_${_cfg} "${_host_out_forensic}"
        )
    endforeach()

    # Build-time gate: bin/host_profile holds frozen release runtime DLLs.
    # Do not link Configuration=profile/debug into that folder. This command
    # does not copy or modify DLLs. It fails before compile/link if mismatched.
    set(_nh_gate "${CMAKE_CURRENT_SOURCE_DIR}/nativehost_outdir_cfg_gate.cmake")
    add_custom_command(TARGET ${_host_target} PRE_BUILD
        COMMAND ${CMAKE_COMMAND}
            -DNH_CONFIGURATION=$<CONFIG>
            -DNH_OUTDIR=$<TARGET_FILE_DIR:${_host_target}>
            -DNH_BUILD_ROOT=${CMAKE_BINARY_DIR}
            -P "${_nh_gate}"
        COMMENT "NativeHost: verify Configuration matches OutDir runtime DLLs (host_profile requires release)"
        VERBATIM
    )
    target_link_libraries(${_host_target} PRIVATE "${_isaaclab_python_lib}" d3d12.lib dxgi.lib 3rdParty::d3dx12 Gem::Amd_DX12MA)
    target_include_directories(${_host_target} PRIVATE
        "${_isaaclab_python_include}"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../Atom/RHI/DX12/Code/Source"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../Atom/RHI/DX12/Code/Source/Platform/Windows"
        "${CMAKE_CURRENT_SOURCE_DIR}/../../Atom/RHI/DX12/Code/Include"
    )
    # Vulkan private headers must not be on the whole-target include path:
    # NativeHostDx12SharedExport.cpp includes <RHI/Device.h> and that must stay
    # the DX12 header. NativeHostVulkanSharedExport.cpp is compiled outside the
    # unity TU with file-level Vulkan include directories in the vcxproj.
    set_property(SOURCE Source/Host/NativeHostVulkanSharedExport.cpp PROPERTY SKIP_UNITY_BUILD_INCLUSION ON)
    # The extension must import python312.dll (Lab 3.12), never the engine python310.dll.
    target_compile_definitions(${_host_target} PRIVATE ISAACLAB_O3DE_NATIVE_HOST=1)
endif()