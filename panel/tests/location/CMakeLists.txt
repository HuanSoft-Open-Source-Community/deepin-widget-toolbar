# SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# 位置服务单元测试（由 panel/CMakeLists.txt 的 BUILD_TESTING 门控引入）。
# 各可执行文件都直接编译被测源文件，不链接整个面板库：既避免把
# Dtk6::Dde/DdeXcb 等 GUI 依赖带进纯逻辑测试，也让测试可离线运行。
set(PANEL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")

# 面板主目标走 Dtk6 的传递依赖，测试目标必须自己声明所需组件。
find_package(Qt6 REQUIRED COMPONENTS DBus Test)

# Location 状态机：授权门控、缓存、并发合并、超时、退避、撤销。
# 真实 GeoClue 后端被 FakeBackend 替换，测试不触碰系统总线。
add_executable(tst_location
    tst_location.cpp
    ${PANEL_DIR}/location.cpp
    ${PANEL_DIR}/location.h
    ${PANEL_DIR}/geoclueclient.cpp
    ${PANEL_DIR}/geoclueclient.h
    ${PANEL_DIR}/geoclueagent.cpp
    ${PANEL_DIR}/geoclueagent.h
)
target_include_directories(tst_location PRIVATE ${PANEL_DIR})
target_link_libraries(tst_location PRIVATE Qt6::DBus Qt6::Test)
add_test(NAME location COMMAND tst_location)

# manifest requiresLocation 门控与 API 版本兼容性（与 requiresNetwork 同链路）。
add_executable(tst_widgetgate
    tst_widgetgate.cpp
    ${PANEL_DIR}/widgetmanager.cpp
    ${PANEL_DIR}/widgetmanager.h
    ${PANEL_DIR}/widgetschema.cpp
    ${PANEL_DIR}/widgetschema.h
    ${PANEL_DIR}/widgetpackage.cpp
    ${PANEL_DIR}/widgetpackage.h
    ${PANEL_DIR}/widgetgrid.cpp
    ${PANEL_DIR}/widgetgrid.h
    ${PANEL_DIR}/debuglogger.cpp
    ${PANEL_DIR}/debuglogger.h
)
target_include_directories(tst_widgetgate PRIVATE ${PANEL_DIR})
target_link_libraries(tst_widgetgate PRIVATE Qt6::Test)
add_test(NAME widgetgate COMMAND tst_widgetgate)

# GeoClueClient 异步流程与并发竞态（离线）：测试子类接管 call()/registerAgent，
# 手动回放 D-Bus 应答，不触碰系统总线。
add_executable(tst_geoclueclient
    tst_geoclueclient.cpp
    ${PANEL_DIR}/geoclueclient.cpp
    ${PANEL_DIR}/geoclueclient.h
    ${PANEL_DIR}/geoclueagent.cpp
    ${PANEL_DIR}/geoclueagent.h
)
target_include_directories(tst_geoclueclient PRIVATE ${PANEL_DIR})
target_link_libraries(tst_geoclueclient PRIVATE Qt6::DBus Qt6::Test)
add_test(NAME geoclueclient COMMAND tst_geoclueclient)

# GeoClueAgent 授权矩阵 + drop-in 静态断言（完全离线，不触碰系统总线）。
add_executable(tst_geoclueagent
    tst_geoclueagent.cpp
    ${PANEL_DIR}/geoclueagent.cpp
    ${PANEL_DIR}/geoclueagent.h
)
target_include_directories(tst_geoclueagent PRIVATE ${PANEL_DIR})
target_link_libraries(tst_geoclueagent PRIVATE Qt6::DBus Qt6::Test)
target_compile_definitions(tst_geoclueagent PRIVATE
    WIDGETTOOLBAR_GEOCLUE_CONF="${PANEL_DIR}/configs/50-deepin-widgettoolbar.conf")
add_test(NAME geoclueagent COMMAND tst_geoclueagent)
