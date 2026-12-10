# SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later

# 首次添加授权流程（位置 → 网络）QML 行为测试。
#
# 测试真实加载 panel/package/AddWidgetPopup.qml，并以本目录 overlay/ 遮蔽
# 宿主的 org.deepin.ds 模块（Panel 单例 / PanelPopup），因此不需要链接面板
# 库、不需要 DConfig/D-Bus/真实桌面会话。
#
# 所有路径都从本文件位置与 Qt 安装信息推导，构建产物与测试源码都不依赖
# /tmp 或其他构建机绝对路径。

find_package(Qt6 REQUIRED COMPONENTS Gui Qml Quick Test)

get_filename_component(ADD_FLOW_PACKAGE_DIR
    "${CMAKE_CURRENT_SOURCE_DIR}/../../package" ABSOLUTE)
set(ADD_FLOW_OVERLAY_DIR "${CMAKE_CURRENT_SOURCE_DIR}/overlay")

# Qt 6 的安装布局由 Qt6/QtInstallPaths.cmake 依据 CMAKE_PREFIX_PATH 推导：
# QT6_INSTALL_PREFIX 是绝对安装前缀，QT6_INSTALL_QML/QT6_INSTALL_PLUGINS
# 是相对该前缀的路径。这里统一合成绝对路径，可同时适配容器构建
# （/run/host/rootfs/usr）与安装到 /usr 的发行版 Qt。
set(ADD_FLOW_QT_QML_DIR "${QT6_INSTALL_QML}")
if(ADD_FLOW_QT_QML_DIR AND NOT IS_ABSOLUTE "${ADD_FLOW_QT_QML_DIR}" AND QT6_INSTALL_PREFIX)
    set(ADD_FLOW_QT_QML_DIR "${QT6_INSTALL_PREFIX}/${ADD_FLOW_QT_QML_DIR}")
endif()
if(NOT ADD_FLOW_QT_QML_DIR AND QT6_INSTALL_PREFIX)
    set(ADD_FLOW_QT_QML_DIR "${QT6_INSTALL_PREFIX}/lib/qml")
endif()

set(ADD_FLOW_QT_PLUGINS_DIR "${QT6_INSTALL_PLUGINS}")
if(ADD_FLOW_QT_PLUGINS_DIR AND NOT IS_ABSOLUTE "${ADD_FLOW_QT_PLUGINS_DIR}" AND QT6_INSTALL_PREFIX)
    set(ADD_FLOW_QT_PLUGINS_DIR "${QT6_INSTALL_PREFIX}/${ADD_FLOW_QT_PLUGINS_DIR}")
endif()
if(NOT ADD_FLOW_QT_PLUGINS_DIR AND QT6_INSTALL_PREFIX)
    set(ADD_FLOW_QT_PLUGINS_DIR "${QT6_INSTALL_PREFIX}/lib/qt6/plugins")
endif()

# mockpanel.h 含 Q_OBJECT，必须列出以便 AUTOMOC 生成 moc 代码。
add_executable(tst_addflow tst_addflow.cpp mockpanel.h)
target_link_libraries(tst_addflow PRIVATE
    Qt6::Gui
    Qt6::Qml
    Qt6::Quick
    Qt6::Test
)
target_compile_definitions(tst_addflow PRIVATE
    ADD_FLOW_PACKAGE_DIR="${ADD_FLOW_PACKAGE_DIR}"
    ADD_FLOW_OVERLAY_DIR="${ADD_FLOW_OVERLAY_DIR}"
    ADD_FLOW_QT_QML_DIR="${ADD_FLOW_QT_QML_DIR}"
)

# 本测试链接 Qt Gui/Quick，它们自身又依赖 Qt6DBus、libb2 等库。当 Qt 安装
# 前缀不在链接器默认搜索路径（如容器内使用 rootfs Qt）时，为链接器补上 Qt
# 自身库目录；发行版常规安装时该目录就是 /usr/lib/...，无副作用。
if(QT6_INSTALL_PREFIX AND QT6_INSTALL_LIBS)
    set(ADD_FLOW_QT_LIBS_DIR "${QT6_INSTALL_LIBS}")
    if(NOT IS_ABSOLUTE "${ADD_FLOW_QT_LIBS_DIR}")
        set(ADD_FLOW_QT_LIBS_DIR "${QT6_INSTALL_PREFIX}/${ADD_FLOW_QT_LIBS_DIR}")
    endif()
    target_link_options(tst_addflow PRIVATE "LINKER:-rpath-link,${ADD_FLOW_QT_LIBS_DIR}")
endif()

add_test(NAME addflow COMMAND tst_addflow)

# 该测试只验证 QML 状态机，强制离屏；平台/QML 插件路径跟随构建所用 Qt，
# 使容器内 rootfs Qt 与常规发行版 Qt 都能直接 ctest。
set(ADD_FLOW_TEST_ENV "QT_QPA_PLATFORM=offscreen")
if(ADD_FLOW_QT_PLUGINS_DIR)
    list(APPEND ADD_FLOW_TEST_ENV
        "QT_QPA_PLATFORM_PLUGIN_PATH=${ADD_FLOW_QT_PLUGINS_DIR}/platforms"
        "QT_PLUGIN_PATH=${ADD_FLOW_QT_PLUGINS_DIR}"
    )
endif()
if(ADD_FLOW_QT_QML_DIR)
    list(APPEND ADD_FLOW_TEST_ENV "QML2_IMPORT_PATH=${ADD_FLOW_QT_QML_DIR}")
endif()
set_tests_properties(addflow PROPERTIES
    ENVIRONMENT "${ADD_FLOW_TEST_ENV}"
    TIMEOUT 120
    # 该测试覆盖授权弹窗与状态机，授予/撤销都在 mock 内，不触碰真实设置。
    LABELS "qml;addflow"
)
