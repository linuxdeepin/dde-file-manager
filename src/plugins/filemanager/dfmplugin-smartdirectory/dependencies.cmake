# dependencies.cmake - Dependencies configuration for dfmplugin-smartdirectory
# This file defines the specific dependencies and configuration for the smartdirectory plugin

cmake_minimum_required(VERSION 3.10)

# Include DFM plugin configuration module
include(DFMPluginConfig)

# Function to setup smartdirectory plugin dependencies
function(dfm_setup_smartdirectory_dependencies target_name)
    message(STATUS "DFM: Setting up smartdirectory plugin dependencies for: ${target_name}")

    # Find required packages
    find_package(Qt6 REQUIRED COMPONENTS Core Widgets)
    find_package(dfm6-search REQUIRED)

    # Apply default plugin configuration first
    dfm_apply_default_plugin_config(${target_name})

    # Add smartdirectory-specific dependencies
    target_link_libraries(${target_name} PRIVATE
        Qt6::Widgets
        dfm6-search
    )

    target_include_directories(${target_name} PRIVATE
        ${dfm6-search_INCLUDE_DIR}
    )

    # Debug builds read presets/locations from the source tree so the card wall
    # works without installing data into /usr. Release and other build types
    # keep reading only installed data.
    if(CMAKE_BUILD_TYPE STREQUAL "Debug")
        target_compile_definitions(${target_name} PRIVATE
            SMARTDIR_SOURCE_ASSET_DIR="${CMAKE_SOURCE_DIR}/assets/smart-directory"
        )
    endif()

    message(STATUS "DFM: Smartdirectory plugin dependencies configured successfully")
endfunction()

message(STATUS "DFM: Smartdirectory plugin dependencies configuration loaded")
