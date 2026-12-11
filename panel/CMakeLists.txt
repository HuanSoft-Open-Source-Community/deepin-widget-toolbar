# SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later

# DSG 元数据安装目录由顶层 CMakeLists.txt 固定为 /usr/share/dsg，
# 与 dde-shell 运行时 DConfig 搜索路径一致；不随 CMAKE_INSTALL_PREFIX 漂移

find_package(Dtk6DConfig REQUIRED)
find_package(Qt6 COMPONENTS LinguistTools Qml DBus Concurrent Network REQUIRED)

add_library(ds-widget-toolbar SHARED
    debuglogger.cpp
    debuglogger.h
    widgettoolbarpanel.cpp
    widgettoolbarpanel.h
    widgetmanager.cpp
    widgetmanager.h
    widgettypes.h
    widgetgrid.cpp
    widgetgrid.h
    widgetpackage.cpp
    widgetpackage.h
    widgetschema.cpp
    widgetschema.h
    settingssearch.cpp
    settingssearch.h
    sysfsreader.cpp
    sysfsreader.h
    nvmlhelper.cpp
    nvmlhelper.h
    gpuhelper.cpp
    gpuhelper.h
    npuhelper.cpp
    npuhelper.h
    timezonedb.cpp
    timezonedb.h
    windowguard.cpp
    windowguard.h
    panelavoidwatcher.cpp
    panelavoidwatcher.h
    mprisparsing.cpp
    mprisparsing.h
    widgetmodel.cpp
    widgetmodel.h
    fileio.cpp
    fileio.h
    network.cpp
    network.h
    geoclueagent.cpp
    geoclueagent.h
    geoclueclient.cpp
    geoclueclient.h
    location.cpp
    location.h
    clocktime.cpp
    clocktime.h
    lyricssource.cpp
    lyricssource.h
    mediaplayer.cpp
    mediaplayer.h
    mediaplayerregistry.cpp
    mediaplayerregistry.h
    systeminfo.cpp
    systeminfo.h
    systeminfoworker.cpp
    systeminfoworker.h
    timezones.cpp
    timezones.h
    widgethost.cpp
    widgethost.h
    desktopapps.cpp
    desktopapps.h
    audiovisualizer.cpp
    audiovisualizer.h
    spectrumcapture.cpp
    spectrumcapture.h
    audiobackend.h
    pulsebackend.cpp
    pulsebackend.h
    pipewirebackend.cpp
    pipewirebackend.h
    alsabackend.cpp
    alsabackend.h
    widgetresources.qrc
)

# xcb：WindowGuard 在 X11 下直接以 xcb_change_property 恢复窗口类型
# （_NET_WM_WINDOW_TYPE），防止 kwin 把面板当普通窗口垂直最大化
find_package(XCB REQUIRED)
# 调试日志（debuglogger.cpp）刻意只用 Qt 自带的 QFile/QTextStream，不链 Dtk6::Log：
# DTK6 的 RollingFileAppender 只按时间频率或字节大小轮转，给不出"单文件 2500 行"
# 这个硬要求；且 Logger::globalInstance() 是进程级单例，本面板跑在 dde-shell 进程内，
# appender 注册/注销稍有疏漏就会悬垂并拖崩整个 shell。
target_link_libraries(ds-widget-toolbar PRIVATE Dde::Shell Qt6::Qml Qt6::DBus Qt6::Concurrent Qt6::Network m XCB::XCB)

# PipeWire 后端的 SPA POD 使用官方 inline builder（仅需头文件，无链接依赖）；
# 头文件缺失时回退手写 POD（pipewirebackend.cpp 内 HAVE_SPA_POD_BUILDER=0）
find_path(SPA_INCLUDE_DIR spa/pod/builder.h HINTS /usr/include/spa-0.2)
if(SPA_INCLUDE_DIR)
    target_include_directories(ds-widget-toolbar PRIVATE ${SPA_INCLUDE_DIR})
    target_compile_definitions(ds-widget-toolbar PRIVATE HAVE_SPA_POD_BUILDER=1)
endif()

dtk_add_config_meta_files(APPID "org.deepin.dde.shell" FILES configs/org.deepin.ds.widgettoolbar.json)

# GeoClue2 drop-in 配置：把 dde-shell 加入 Agent 白名单并允许本宿主读取位置。
# 安装到 /etc 而非改写发行版自带的 /etc/geoclue/geoclue.conf，升级/卸载
# geoclue 包时不会互相覆盖。缺少本文件时 AddAgent 会返回 AccessDenied，
# GeoClueClient 会给出明确告警并按失败退避处理（不会刷请求）。
include(GNUInstallDirs)
install(FILES configs/50-deepin-widgettoolbar.conf
        DESTINATION "${CMAKE_INSTALL_FULL_SYSCONFDIR}/geoclue/conf.d"
        COMPONENT Runtime)

# 应用版本单一来源：把工程的 PROJECT_VERSION 编译进来，关于对话框由
# Panel.appVersion 读取，不再在 QML 里手写常量（此前三处版本号靠人工同步，
# 漏改只能靠 build-deb.sh 的自检事后提醒）。
target_compile_definitions(ds-widget-toolbar PRIVATE WIDGETTOOLBAR_VERSION="${PROJECT_VERSION}")

ds_install_package(PACKAGE org.deepin.ds.widgettoolbar TARGET ds-widget-toolbar)
ds_handle_package_translation(PACKAGE org.deepin.ds.widgettoolbar)

# 单元测试受 BUILD_TESTING 门控（发布构建默认关闭，不编译也不安装测试）。
# 这里显式 enable_testing()，让只打开本目录开关时也能直接
# `ctest --test-dir build/panel` 运行；根目录若也启用了测试（见根
# CMakeLists 的 option），两者叠加是幂等的。
if(BUILD_TESTING)
    enable_testing()
    add_subdirectory(tests/addflow)
    add_subdirectory(tests/location)
    add_subdirectory(tests/weatherdata)
    add_subdirectory(tests/regions)
    add_subdirectory(tests/settingssearch)
    add_subdirectory(tests/widgetschema)
    add_subdirectory(tests/lifecycle)
    add_subdirectory(tests/mediaplayer)
    add_subdirectory(tests/panelorientation)
    add_subdirectory(tests/layout)
endif()
