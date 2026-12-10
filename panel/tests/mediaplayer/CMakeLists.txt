# SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later

# MediaPlayer（MPRIS 代理）隔离回归测试：
# 在 dbus-run-session 提供的私有会话总线上伪造 org.mpris.MediaPlayer2.fake，
# 复刻 Ter-Music 的属性行为（GetAll 不含 Position、换曲只发 Metadata），
# 覆盖换曲归零、异步 Position 重查与过期回复丢弃。
set(PANEL_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../..")

find_package(Qt6 REQUIRED COMPONENTS Test)

add_executable(tst_mediaplayer
    tst_mediaplayer.cpp
    ${PANEL_DIR}/mediaplayer.cpp
    ${PANEL_DIR}/mprisparsing.cpp
    ${PANEL_DIR}/mediaplayerregistry.cpp
)
target_include_directories(tst_mediaplayer PRIVATE ${PANEL_DIR})
target_link_libraries(tst_mediaplayer PRIVATE Qt6::DBus Qt6::Test)

# 必须使用系统自带的 dbus-run-session：它只依赖系统 libdbus。
# 优先 /usr/bin、/bin，避免从 CMAKE_PREFIX_PATH 的交叉/宿主前缀里
# 找到依赖另一套 libdbus 的版本（在容器/宿主混用时会导致测试直接失败）。
# 先清缓存，保证重复 configure 时不会被旧的宿主路径粘住。
unset(DBUS_RUN_SESSION_EXECUTABLE CACHE)
find_program(DBUS_RUN_SESSION_EXECUTABLE dbus-run-session
    PATHS /usr/bin /bin NO_DEFAULT_PATH)
if(NOT DBUS_RUN_SESSION_EXECUTABLE)
    find_program(DBUS_RUN_SESSION_EXECUTABLE dbus-run-session)
endif()
if(DBUS_RUN_SESSION_EXECUTABLE)
    add_test(NAME mediaplayer
             COMMAND ${DBUS_RUN_SESSION_EXECUTABLE} -- $<TARGET_FILE:tst_mediaplayer>)
else()
    # 没有 dbus-run-session 时无法提供隔离总线：让测试以 77 退出，
    # 由 SKIP_RETURN_CODE 标记为跳过，而不是让质量门失败。
    add_test(NAME mediaplayer
             COMMAND ${CMAKE_COMMAND} -E env MEDIAPLAYER_TEST_SKIP=1
                     $<TARGET_FILE:tst_mediaplayer>)
endif()
set_tests_properties(mediaplayer PROPERTIES SKIP_RETURN_CODE 77)
