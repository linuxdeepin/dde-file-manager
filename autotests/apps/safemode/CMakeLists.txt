# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later

# Unit tests for src/apps/common/safemode app-layer sources.
# Recompiles the safemode sources into the test binary so stub-ext can
# intercept DConfig / framework dependencies (see autotests/README.md).

set(_safemode_dir "${DFM_SOURCE_DIR}/apps/common/safemode")

# pluginblacklist.cpp includes "config.h" for DFM_PLUGIN_*_DIR macros.
configure_file(
    "${DFM_APP_SOURCE_DIR}/config.h.in"
    "${CMAKE_CURRENT_BINARY_DIR}/config.h"
)

file(GLOB_RECURSE _ut_files
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.h")

find_package(Qt6 COMPONENTS Core DBus REQUIRED)

dfm_add_test(ut-safemode
    SOURCES ${_ut_files}
            "${_safemode_dir}/safemode.cpp"
            "${_safemode_dir}/pluginblacklist.cpp"
    LINK_LIBRARIES DFM6::base DFM6::framework Qt6::Core Qt6::DBus ${CMAKE_DL_LIBS}
)

target_include_directories(ut-safemode PRIVATE
    ${_safemode_dir}
    ${CMAKE_CURRENT_BINARY_DIR}
)

# Keep the extension search root inside the test build dir so tests can create
# resolvable plugin .so files without writing to system plugin directories.
target_compile_definitions(ut-safemode PRIVATE
    EXTENSIONS_PATH="${CMAKE_CURRENT_BINARY_DIR}/ut-extensions"
    UT_EXTENSIONS_PATH="${CMAKE_CURRENT_BINARY_DIR}/ut-extensions"
)
