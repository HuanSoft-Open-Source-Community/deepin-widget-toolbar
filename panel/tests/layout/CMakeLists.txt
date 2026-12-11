# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# 横向布局 / 四向位置 / 每方向持久化的独立回归测试。
#
# tst_layout：纯布局与几何（widgettypes.h 的 position 映射与 PanelGeometry，
#             widgetgrid 的 placeFirstFree / normalize / computeAvoidance），
#             不依赖窗口、DConfig、DBus 或 QML，容器内可离线运行。
# tst_layoutstore：WidgetManager 级，用隔离的 XDG_DATA_HOME 写第三方小组件
#             manifest 与 installed.json，验证 v1 迁移、v2 往返、legacy 镜像
#             降级、尺寸共享与每方向槽位独立。
set(PANEL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")

find_package(Qt6 REQUIRED COMPONENTS Test)

add_executable(tst_layout
    tst_layout.cpp
    ${PANEL_DIR}/widgetgrid.cpp
)
target_include_directories(tst_layout PRIVATE ${PANEL_DIR})
target_compile_definitions(tst_layout PRIVATE PANEL_SOURCE_DIR="${PANEL_DIR}")
target_link_libraries(tst_layout PRIVATE Qt6::Test)
add_test(NAME layout COMMAND tst_layout)

add_executable(tst_layoutstore
    tst_layoutstore.cpp
    ${PANEL_DIR}/widgetgrid.cpp
    ${PANEL_DIR}/widgetmanager.cpp
    ${PANEL_DIR}/widgetpackage.cpp
    ${PANEL_DIR}/widgetschema.cpp
    ${PANEL_DIR}/debuglogger.cpp
)
target_include_directories(tst_layoutstore PRIVATE ${PANEL_DIR})
target_link_libraries(tst_layoutstore PRIVATE Qt6::Test)
add_test(NAME layoutstore COMMAND tst_layoutstore)
