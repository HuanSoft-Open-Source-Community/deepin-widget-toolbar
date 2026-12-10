# SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# regions.json 数据契约测试：数量、唯一性、坐标范围、keywords、许可元数据与体积。
# 只读随包数据文件，不联网，也不依赖 Qt Qml。
set(WEATHER_PACKAGE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../../package/widgets/weather")

find_package(Qt6 REQUIRED COMPONENTS Test)

add_executable(tst_regions tst_regions.cpp)
target_compile_definitions(tst_regions PRIVATE
    REGIONS_JSON="${WEATHER_PACKAGE_DIR}/regions.json"
)
target_link_libraries(tst_regions PRIVATE Qt6::Test)

add_test(NAME regions COMMAND tst_regions)
