# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# 卸载脚本生命周期回归：位置授权必须在卸载时被撤销，否则重装后不再弹授权框。
# 测试完全离线（sudo/systemctl/dde-dconfig 全部用 shim），不触碰真实系统设置。
find_program(BASH_EXECUTABLE NAMES bash)
if(NOT BASH_EXECUTABLE)
    message(WARNING "bash not found, skip uninstall consent regression test")
    return()
endif()

add_test(
    NAME tst_uninstall_consent
    COMMAND "${BASH_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tst_uninstall_consent.sh"
            "${PROJECT_SOURCE_DIR}"
)
set_tests_properties(tst_uninstall_consent PROPERTIES
    TIMEOUT 120
    SKIP_RETURN_CODE 77
)
