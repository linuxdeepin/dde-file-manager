# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later

# Apps 层公共配置：把 safemode 的源文件/头文件/独有依赖直接注入调用方 target，
# 不创建独立库（只为被 app 使用的崩溃计数/插件拉黑逻辑）。
#
# 用法（在 add_executable 之后调用）：
#   include(${CMAKE_SOURCE_DIR}/src/apps/DFMAppCommon.cmake)
#   dfm_apply_app_safemode_to_target(${PROJECT_NAME})
function(dfm_apply_app_safemode_to_target target_name)
    message(STATUS "DFM: Applying safemode to target: ${target_name}")

    find_package(Qt6 COMPONENTS DBus REQUIRED)

    target_sources(${target_name} PRIVATE
        ${CMAKE_SOURCE_DIR}/src/apps/common/safemode/safemode.cpp
        ${CMAKE_SOURCE_DIR}/src/apps/common/safemode/pluginblacklist.cpp
    )
    target_include_directories(${target_name} PRIVATE
        ${CMAKE_SOURCE_DIR}/src/apps/common/safemode
    )
    # pluginblacklist.cpp 的 resolvePluginPath() 通过 #ifdef EXTENSIONS_PATH 搜索
    # 第三方扩展目录以做哈希比对自动恢复；app 层 config.h 不含该宏（仅
    # dfmplugin-utils 定义），此处显式注入，与 dfmplugin-utils 取值保持一致。
    target_compile_definitions(${target_name} PRIVATE
        EXTENSIONS_PATH="${DFM_PLUGIN_DIR}/extensions"
    )
    # DBus: pluginblacklist.cpp 的 showNotification 用 QDBusMessage。
    # dl: pluginblacklist.cpp 的 dladdr/backtrace 归因。
    # 注意：各 app 的 CMakeLists 使用无关键字的 target_link_libraries，
    # 这里必须保持同样风格，否则 CMake 会因混用签名而报错。
    target_link_libraries(${target_name}
        Qt6::DBus
        ${CMAKE_DL_LIBS}
    )

    message(STATUS "DFM: Safemode applied successfully")
endfunction()
