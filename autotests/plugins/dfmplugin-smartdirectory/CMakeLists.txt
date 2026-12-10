cmake_minimum_required(VERSION 3.10)

dfm_create_plugin_test_enhanced("dfmplugin-smartdirectory"
    "${DFM_SOURCE_DIR}/plugins/filemanager/dfmplugin-smartdirectory")

# Mirror the Debug source asset path so preset discovery tests can verify that
# the source tree works without installing data into /usr.
if(CMAKE_BUILD_TYPE STREQUAL "Debug")
    target_compile_definitions(ut-dfmplugin-smartdirectory PRIVATE
        SMARTDIR_SOURCE_ASSET_DIR="${CMAKE_SOURCE_DIR}/assets/smart-directory"
    )
endif()
