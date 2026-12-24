# dependencies.cmake - Dependencies configuration for dfmplugin-search
# This file defines the specific dependencies and configuration for the search plugin

cmake_minimum_required(VERSION 3.10)

# Function to setup search plugin dependencies
function(dfm_setup_search_dependencies target_name)
    message(STATUS "DFM: Setting up search plugin dependencies for: ${target_name}")
    
    # Find required packages
    find_package(Qt6 REQUIRED COMPONENTS DBus)
    find_package(dfm6-search REQUIRED)
    find_package(PkgConfig REQUIRED)
    
    # Find system dependencies using pkg-config
    pkg_check_modules(Lucene REQUIRED IMPORTED_TARGET liblucene++ liblucene++-contrib)
    pkg_check_modules(GLIB REQUIRED glib-2.0)
    
    # Apply default plugin configuration first
    dfm_apply_default_plugin_config(${target_name})
    
    # Add search-specific dependencies
    target_link_libraries(${target_name} PRIVATE
        Qt6::DBus
        ${GLIB_LIBRARIES}
        PkgConfig::Lucene
        dfm6-search
    )
    
    # Add search-specific include directories
    target_include_directories(${target_name} PRIVATE
        ${CMAKE_SOURCE_DIR}/3rdparty
        ${GLIB_INCLUDE_DIRS}
        ${dfm6-search_INCLUDE_DIR}
    )
    
    # Handle platform-specific definitions
    if (${CMAKE_SYSTEM_PROCESSOR} MATCHES "aarch64")
        target_compile_definitions(${target_name} PRIVATE ARM_PROCESSOR)
        message(STATUS "DFM: Added ARM_PROCESSOR definition for aarch64")
    endif()
    
    message(STATUS "DFM: Search plugin dependencies configured successfully")
endfunction()

message(STATUS "DFM: Search plugin dependencies configuration loaded") 
