cmake_minimum_required(VERSION 3.10)

project(dfmplugin-smartdirectory)
set(BIN_NAME dfm-smartdirectory-plugin)

set(CMAKE_INCLUDE_CURRENT_DIR ON)

# Include shared dependencies configuration
include(${CMAKE_CURRENT_SOURCE_DIR}/dependencies.cmake)

FILE(GLOB_RECURSE SMARTDIR_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.json"
)

add_library(${BIN_NAME}
    SHARED
    ${SMARTDIR_FILES}
)

set_target_properties(${BIN_NAME} PROPERTIES
    LIBRARY_OUTPUT_DIRECTORY ${DFM_BUILD_PLUGIN_FILEMANAGER_DIR})

# Apply smartdirectory plugin specific configuration
dfm_setup_smartdirectory_dependencies(${BIN_NAME})

# install library file
install(TARGETS
    ${BIN_NAME}
    LIBRARY
    DESTINATION
    ${DFM_PLUGIN_FILEMANAGER_CORE_DIR}
)

# install dconfig files.
INSTALL_DCONFIG("org.deepin.dde.file-manager.smartdirectory.json")

# bundled read-only preset definitions
install(DIRECTORY ${CMAKE_SOURCE_DIR}/assets/smart-directory/presets/
    DESTINATION share/deepin/dde-file-manager/smart-directory/presets
    FILES_MATCHING PATTERN "*.json"
)

# external-vendor receive directory patterns (admin-overridable data)
install(FILES ${CMAKE_SOURCE_DIR}/assets/smart-directory/locations.json
    DESTINATION share/deepin/dde-file-manager/smart-directory
)
