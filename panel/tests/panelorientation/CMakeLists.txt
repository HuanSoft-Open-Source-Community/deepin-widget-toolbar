# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# 面板方向/位置单元测试：纯逻辑（widgettypes.h / widgetgrid / widgettypes.h（含四边几何/弹窗纯函数）），
# 不依赖窗口、DConfig 或 QML 运行环境，全部离线。
set(PANEL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")

find_package(Qt6 REQUIRED COMPONENTS Test)

add_executable(tst_panelorientation
    tst_panelorientation.cpp
    ${PANEL_DIR}/widgetgrid.cpp
)
target_include_directories(tst_panelorientation PRIVATE ${PANEL_DIR})
target_link_libraries(tst_panelorientation PRIVATE Qt6::Test)

add_test(NAME panelorientation COMMAND tst_panelorientation)
