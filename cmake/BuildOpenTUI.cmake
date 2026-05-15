# BuildOpenTUI.cmake
# ----------------------------------------------------------------------------
# Builds anomalyco/opentui (the Zig-based native core) and exposes it to the
# rest of the CMake project as the imported target `OpenTUI::opentui`.
#
# This module is fully self-contained:
#   1. If a Zig toolchain of the supported version isn't already on PATH, a
#      portable build is downloaded into third_party/zig/.
#   2. The OpenTUI submodule's `zig build` is invoked once to produce
#      libopentui.so (or .dylib / .dll) under build/opentui-install/lib/.
#   3. A SHARED IMPORTED target wraps the produced library so executables
#      can simply do `target_link_libraries(my_exe PRIVATE OpenTUI::opentui)`.
#
# The OpenTUI build is driven by a custom target (`opentui_build`) so that
# Ninja/Make track changes to the submodule's source files. CMake-level
# rebuilds are *not* triggered automatically: if you bump the submodule,
# re-run cmake -B build to refresh.

set(OPENTUI_ROOT "${CMAKE_SOURCE_DIR}/third_party/opentui" CACHE PATH
    "Path to the OpenTUI submodule")
set(OPENTUI_CORE_SRC "${OPENTUI_ROOT}/packages/core/src/zig")
set(OPENTUI_INSTALL_ROOT "${CMAKE_BINARY_DIR}/opentui-install" CACHE PATH
    "Root directory under which OpenTUI artifacts are installed")
# OpenTUI's build.zig sets `dest_dir = "../lib/<arch-os>"` relative to the
# Zig install prefix's `lib/` subdirectory. Effectively that means
# libopentui.so lands at <prefix>/../lib/<arch-os>/libopentui.so. To get
# everything inside OPENTUI_INSTALL_ROOT we pass <ROOT>/_zig_prefix as the
# Zig prefix, so the library ends up at <ROOT>/lib/<arch-os>/libopentui.so.
set(OPENTUI_ZIG_PREFIX "${OPENTUI_INSTALL_ROOT}/_zig_prefix")
set(OPENTUI_ZIG_VERSION "0.15.2" CACHE STRING
    "Required Zig toolchain version (must match third_party/opentui/.zig-version)")

if(NOT EXISTS "${OPENTUI_CORE_SRC}/build.zig")
    message(FATAL_ERROR
        "OpenTUI submodule not found at ${OPENTUI_ROOT}. "
        "Run: git submodule update --init --recursive")
endif()

# ----------------------------------------------------------------------------
# 1. Locate a Zig toolchain, downloading a portable build if necessary.
# ----------------------------------------------------------------------------

set(_zig_required "${OPENTUI_ZIG_VERSION}")
set(_zig_exe "")

# Try whatever is on PATH first.
find_program(_zig_on_path zig)
if(_zig_on_path)
    execute_process(
        COMMAND "${_zig_on_path}" version
        OUTPUT_VARIABLE _zig_version_out
        OUTPUT_STRIP_TRAILING_WHITESPACE
        RESULT_VARIABLE _zig_version_rc)
    if(_zig_version_rc EQUAL 0 AND _zig_version_out STREQUAL _zig_required)
        message(STATUS "Using system Zig ${_zig_version_out} at ${_zig_on_path}")
        set(_zig_exe "${_zig_on_path}")
    else()
        message(STATUS "System Zig is ${_zig_version_out}, need ${_zig_required}; "
                       "will download a portable build")
    endif()
endif()

if(NOT _zig_exe)
    # Map the CMake host to a Zig portable archive name.
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
        set(_zig_os "linux")
        set(_zig_archive_ext "tar.xz")
    elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
        set(_zig_os "macos")
        set(_zig_archive_ext "tar.xz")
    elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
        set(_zig_os "windows")
        set(_zig_archive_ext "zip")
    else()
        message(FATAL_ERROR "Unsupported host OS for portable Zig download: "
                            "${CMAKE_HOST_SYSTEM_NAME}")
    endif()

    if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$")
        set(_zig_arch "x86_64")
    elseif(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
        set(_zig_arch "aarch64")
    else()
        message(FATAL_ERROR "Unsupported host CPU for portable Zig download: "
                            "${CMAKE_HOST_SYSTEM_PROCESSOR}")
    endif()

    set(_zig_dirname "zig-${_zig_arch}-${_zig_os}-${_zig_required}")
    set(_zig_archive_name "${_zig_dirname}.${_zig_archive_ext}")
    set(_zig_url "https://ziglang.org/download/${_zig_required}/${_zig_archive_name}")
    set(_zig_dest_root "${CMAKE_SOURCE_DIR}/third_party/zig")
    set(_zig_extracted "${_zig_dest_root}/${_zig_dirname}")

    if(_zig_os STREQUAL "windows")
        set(_zig_exe "${_zig_extracted}/zig.exe")
    else()
        set(_zig_exe "${_zig_extracted}/zig")
    endif()

    if(NOT EXISTS "${_zig_exe}")
        file(MAKE_DIRECTORY "${_zig_dest_root}")
        set(_zig_archive "${_zig_dest_root}/${_zig_archive_name}")

        message(STATUS "Downloading Zig ${_zig_required} from ${_zig_url}")
        file(DOWNLOAD "${_zig_url}" "${_zig_archive}"
             SHOW_PROGRESS
             STATUS _zig_dl_status)
        list(GET _zig_dl_status 0 _zig_dl_code)
        if(NOT _zig_dl_code EQUAL 0)
            file(REMOVE "${_zig_archive}")
            list(GET _zig_dl_status 1 _zig_dl_msg)
            message(FATAL_ERROR "Failed to download Zig: ${_zig_dl_msg}")
        endif()

        message(STATUS "Extracting Zig into ${_zig_dest_root}")
        execute_process(
            COMMAND "${CMAKE_COMMAND}" -E tar xJf "${_zig_archive}"
            WORKING_DIRECTORY "${_zig_dest_root}"
            RESULT_VARIABLE _zig_extract_rc)
        if(NOT _zig_extract_rc EQUAL 0)
            message(FATAL_ERROR "Failed to extract ${_zig_archive}")
        endif()

        file(REMOVE "${_zig_archive}")
    endif()

    if(NOT EXISTS "${_zig_exe}")
        message(FATAL_ERROR "Zig binary not found at ${_zig_exe} after extraction")
    endif()

    message(STATUS "Using portable Zig at ${_zig_exe}")
endif()

# ----------------------------------------------------------------------------
# 2. Compute the produced library filename for the host triple.
# ----------------------------------------------------------------------------
#
# OpenTUI's build.zig installs libraries under <prefix>/lib/<output_name>/
# where output_name is e.g. "x86_64-linux". We replicate the mapping in
# SUPPORTED_TARGETS here so CMake can predict the output path.

if(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$")
    set(_opentui_arch "x86_64")
elseif(CMAKE_HOST_SYSTEM_PROCESSOR MATCHES "^(aarch64|arm64)$")
    set(_opentui_arch "aarch64")
else()
    message(FATAL_ERROR "Unsupported CPU for OpenTUI: ${CMAKE_HOST_SYSTEM_PROCESSOR}")
endif()

if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    set(_opentui_os "linux")
    set(_opentui_libname "libopentui.so")
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    set(_opentui_os "macos")
    set(_opentui_libname "libopentui.dylib")
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
    set(_opentui_os "windows")
    set(_opentui_libname "opentui.dll")
else()
    message(FATAL_ERROR "Unsupported host OS for OpenTUI: ${CMAKE_HOST_SYSTEM_NAME}")
endif()

set(OPENTUI_OUTPUT_NAME "${_opentui_arch}-${_opentui_os}")
set(OPENTUI_LIB_DIR "${OPENTUI_INSTALL_ROOT}/lib/${OPENTUI_OUTPUT_NAME}")
set(OPENTUI_LIB_PATH "${OPENTUI_LIB_DIR}/${_opentui_libname}")

# ----------------------------------------------------------------------------
# 3. Drive `zig build` from CMake.
# ----------------------------------------------------------------------------
#
# The Zig build system maintains its own incremental cache, so re-invoking
# it is cheap when nothing changed. We list a representative source file as
# the OUTPUT-dependency so Ninja knows the rule is touched whenever the
# library timestamp changes.

file(MAKE_DIRECTORY "${OPENTUI_ZIG_PREFIX}")

add_custom_command(
    OUTPUT  "${OPENTUI_LIB_PATH}"
    COMMAND "${_zig_exe}" build
            --prefix "${OPENTUI_ZIG_PREFIX}"
            -Doptimize=ReleaseFast
    WORKING_DIRECTORY "${OPENTUI_CORE_SRC}"
    COMMENT "Building OpenTUI (zig build)"
    VERBATIM)

add_custom_target(opentui_build DEPENDS "${OPENTUI_LIB_PATH}")

# ----------------------------------------------------------------------------
# 4. Imported target consumers can link against.
# ----------------------------------------------------------------------------

add_library(OpenTUI::opentui SHARED IMPORTED GLOBAL)
set_target_properties(OpenTUI::opentui PROPERTIES
    IMPORTED_LOCATION "${OPENTUI_LIB_PATH}"
    INTERFACE_INCLUDE_DIRECTORIES "${CMAKE_SOURCE_DIR}/include")
add_dependencies(OpenTUI::opentui opentui_build)

# On Linux, executables linking a shared lib outside the standard search
# paths need an rpath so they can find libopentui.so at runtime.
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Linux")
    set_property(TARGET OpenTUI::opentui APPEND PROPERTY
        INTERFACE_LINK_OPTIONS "-Wl,-rpath,${OPENTUI_LIB_DIR}")
endif()

message(STATUS "OpenTUI library will be built at: ${OPENTUI_LIB_PATH}")
