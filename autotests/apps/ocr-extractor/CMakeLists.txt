# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
# SPDX-License-Identifier: GPL-3.0-or-later

# OcrExtractor unit tests (PMS 384803: crash after image text content search)
# The test includes ocrextractor.cpp directly to reach anonymous-namespace
# helpers, so it needs the same dependencies as the plugin itself.
# DFM6::base is an ALIAS target built from the project source tree.

find_package(Qt6 REQUIRED COMPONENTS Core Gui Test)
find_package(PkgConfig REQUIRED)
pkg_check_modules(DtkOcr REQUIRED IMPORTED_TARGET dtk6ocr)
find_package(Dtk6 COMPONENTS Core REQUIRED)

file(GLOB_RECURSE TEST_SOURCES
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
)

dfm_add_test(test-ocr-extractor
    SOURCES ${TEST_SOURCES}
    LINK_LIBRARIES
        DFM6::base
        Qt6::Core
        Qt6::Gui
        Qt6::Test
        Dtk6::Core
        PkgConfig::DtkOcr
    COVERS src/apps/dde-file-manager-extractor/plugins/ocr-extractor
)

# Include paths: ocr-extractor source dir (for ocrextractor.cpp inclusion)
# and the parent plugins dir (for extractor_plugin_global.h).
target_include_directories(test-ocr-extractor PRIVATE
    ${CMAKE_SOURCE_DIR}/src/apps/dde-file-manager-extractor/plugins/ocr-extractor
    ${CMAKE_SOURCE_DIR}/src/apps/dde-file-manager-extractor/plugins
)
