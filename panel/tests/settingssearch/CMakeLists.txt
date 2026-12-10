# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# 设置项搜索（SettingsSearch）单元测试：正则合法性与过滤匹配完全离线，
# 不依赖 QML 引擎，也不读天气数据文件。
set(PANEL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")

find_package(Qt6 REQUIRED COMPONENTS Test)

add_executable(tst_settingssearch
    tst_settingssearch.cpp
    ${PANEL_DIR}/settingssearch.cpp
)
target_include_directories(tst_settingssearch PRIVATE ${PANEL_DIR})
target_link_libraries(tst_settingssearch PRIVATE Qt6::Test)

add_test(NAME settingssearch COMMAND tst_settingssearch)
