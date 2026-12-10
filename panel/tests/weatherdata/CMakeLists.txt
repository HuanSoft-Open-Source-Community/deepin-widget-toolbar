# SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# 天气数据层单元测试：QJSEngine 直接执行组件使用的 weatherdata.js，
# 并通过 locationlabel.qml 验证 QML 绑定；fixture 全部离线，不链接面板库、
# 不发起网络请求。
set(WEATHER_PACKAGE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../package/widgets/weather")

find_package(Qt6 REQUIRED COMPONENTS Qml Test)

add_executable(tst_weatherdata tst_weatherdata.cpp)
target_compile_definitions(tst_weatherdata PRIVATE
    WEATHER_DATA_JS="${WEATHER_PACKAGE_DIR}/weatherdata.js"
    LOCATION_LABEL_QML="${CMAKE_CURRENT_SOURCE_DIR}/locationlabel.qml"
    WEATHER_REGIONS_JSON="${WEATHER_PACKAGE_DIR}/regions.json"
    FIXTURES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures"
)
target_link_libraries(tst_weatherdata PRIVATE Qt6::Qml Qt6::Test)

add_test(NAME weatherdata COMMAND tst_weatherdata)
