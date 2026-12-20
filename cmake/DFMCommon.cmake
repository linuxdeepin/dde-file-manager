# DFMCommon.cmake - Common build configuration for DDE File Manager
# This module provides shared functionality for both main project and autotests

cmake_minimum_required(VERSION 3.10)

# Standard C++ settings
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_INCLUDE_CURRENT_DIR ON)

# Qt settings
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_AUTOUIC ON)

# Common compiler flags
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -g -Wall -Wl,--as-needed")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fstack-protector-strong -Werror=return-type")
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Wl,-z,relro -Wl,-z,now")

# Common definitions
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
add_definitions(-DQT_MESSAGELOGCONTEXT)
add_definitions(-DENABLE_TESTING)

# Architecture-specific settings
if (${CMAKE_SYSTEM_PROCESSOR} MATCHES "mips")
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -z noexecstack -z relro")
    add_definitions(-DARCH_MIPSEL)
endif()

# Build type configuration
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE "Release" CACHE STRING
        "Choose the type of build, options are: Debug Release RelWithDebInfo MinSizeRel."
        FORCE)
endif()

if (${CMAKE_BUILD_TYPE} STREQUAL "Debug")
    set(BUILD_TESTING ON)
    set(CMAKE_VERBOSE_MAKEFILE ON)
endif()
# The optimization level comes from the build type (Release: -O3) or from the
# distribution flags (dpkg-buildflags: -O2). -Ofast is not forced any more: it
# enables -ffast-math, which breaks NaN/Inf checks and IEEE semantics for
# little benefit in a GUI application.

# Optional link-time optimization (off by default).
option(OPT_ENABLE_LTO "Enable link-time optimization (IPO)" OFF)
if (OPT_ENABLE_LTO)
    include(CheckIPOSupported)
    check_ipo_supported(RESULT DFM_IPO_SUPPORTED OUTPUT DFM_IPO_ERROR LANGUAGES CXX)
    if (DFM_IPO_SUPPORTED)
        set(CMAKE_INTERPROCEDURAL_OPTIMIZATION ON)
        message(STATUS "DFM: link-time optimization enabled")
    else()
        message(WARNING "DFM: LTO requested but not supported: ${DFM_IPO_ERROR}")
    endif()
endif()

# Function to setup project paths (integrated build only)
function(dfm_setup_paths)
    set(DFM_PROJECT_ROOT "${CMAKE_SOURCE_DIR}" CACHE PATH "Project root directory")
    set(DFM_SOURCE_DIR "${CMAKE_SOURCE_DIR}/src" CACHE PATH "Source directory")
    set(DFM_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/include" CACHE PATH "Include directory")
    set(DFM_ASSETS_DIR "${CMAKE_SOURCE_DIR}/assets" CACHE PATH "Assets directory")
    set(DFM_3RDPARTY_DIR "${CMAKE_SOURCE_DIR}/3rdparty" CACHE PATH "3rdparty directory")
    set(DFM_APP_SOURCE_DIR "${CMAKE_SOURCE_DIR}/src/apps" CACHE PATH "App source directory")

    message(STATUS "DFM: Build paths configured")
endfunction()

# Function to setup common Qt and system dependencies
function(dfm_setup_common_dependencies)
    # Qt6 dependencies
    find_package(Qt6 COMPONENTS Core Widgets Gui Concurrent DBus Sql Network Test REQUIRED)

    # DTK dependencies
    find_package(Dtk6 COMPONENTS Core Widget Gui REQUIRED)

    # System dependencies
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(gio REQUIRED gio-unix-2.0 IMPORTED_TARGET)
    pkg_check_modules(mount REQUIRED mount IMPORTED_TARGET)
    pkg_check_modules(LIBHEIF REQUIRED libheif)

    # X11 dependency
    pkg_search_module(X11 REQUIRED x11 IMPORTED_TARGET)

    # DFM IO dependencies
    find_package(dfm6-io REQUIRED)
    find_package(dfm6-mount REQUIRED)
    find_package(dfm6-burn REQUIRED)

    message(STATUS "DFM: Common dependencies configured")
endfunction()

# Function to setup DFM-specific paths and definitions
function(dfm_setup_definitions)
    set(DFM_DBUS_XML_DIR "${DFM_ASSETS_DIR}/dbus" CACHE PATH "DBUS XML directory")
    set(DFM_DBUS_XML_DIR ${DFM_DBUS_XML_DIR} PARENT_SCOPE)

    add_definitions(-DAPPSHAREDIR="${CMAKE_INSTALL_PREFIX}/share/dde-file-manager")

    message(STATUS "DFM: Definitions configured")
    message(STATUS "  - DBUS XML dir: ${DFM_DBUS_XML_DIR}")
endfunction()

# Main function to initialize DFM common environment
function(dfm_init_common)
    message(STATUS "DFM: Initializing common environment...")

    dfm_setup_paths()
    dfm_setup_common_dependencies()
    dfm_setup_definitions()

    message(STATUS "DFM: Common environment initialized successfully")
endfunction()

# Convenience function to get test utils path
function(dfm_get_test_utils_path result_var)
    set(${result_var} "${DFM_3RDPARTY_DIR}/testutils" PARENT_SCOPE)
endfunction()

# Include library configuration module
include(DFMLibraryConfig)

message(STATUS "DFM: Common CMake module loaded")
