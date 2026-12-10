# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# optionsFile 设置 schema 单元测试：全部离线，临时目录 + 内嵌 qrc。
set(PANEL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")

find_package(Qt6 REQUIRED COMPONENTS Test)

add_executable(tst_widgetschema
    tst_widgetschema.cpp
    tst_widgetschema.qrc
    ${PANEL_DIR}/widgetschema.cpp
)
target_include_directories(tst_widgetschema PRIVATE ${PANEL_DIR})
set(WEATHER_PACKAGE_DIR "${PANEL_DIR}/package/widgets/weather")
set(WIDGETS_DIR "${PANEL_DIR}/package/widgets")
target_compile_definitions(tst_widgetschema PRIVATE
    WEATHER_MANIFEST="${WEATHER_PACKAGE_DIR}/manifest.json"
    WEATHER_PACKAGE_DIR="${WEATHER_PACKAGE_DIR}"
    WIDGETS_DIR="${WIDGETS_DIR}"
)
target_link_libraries(tst_widgetschema PRIVATE Qt6::Test)

add_test(NAME widgetschema COMMAND tst_widgetschema)
