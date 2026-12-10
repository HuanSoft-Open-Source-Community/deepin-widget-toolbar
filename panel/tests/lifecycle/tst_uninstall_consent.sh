#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# uninstall.sh 位置授权撤销回归测试（可离线、无副作用）。
#
# 背景：曾经的卸载脚本只把位置授权两键放在"是否清除面板设置"分支里，默认
# 保留设置时不会 reset；于是重装后 locationConsentPrompted 仍是 true，添加
# 天气时不再弹位置授权框。本测试用 dde-dconfig shim 验证：
#   1. 非交互/unattended 卸载也会 reset locationConsentGranted 与
#      locationConsentPrompted（且发生在删除 DConfig 描述文件之前）；
#   2. 交互式选择"清除其它面板设置"时位置两键只 reset 一次，其它键照常清理；
#   3. dde-dconfig 缺失、reset 失败、复查不一致时脚本以非 0 退出并打印可见
#      告警与人工补救命令，绝不假装成功；
#   4. reset 因"没有用户覆盖"而失败、但当前值已是 false 时不算失败；
#   5. debian/prerm 在 dpkg remove/purge 时按真实图形用户会话逐用户撤销
#      （多用户去重、runuser 降权、各自的 XDG_RUNTIME_DIR/DBUS 地址），
#      upgrade 不撤销；没有用户/没有 dde-dconfig/失败都只告警且 exit 0。
#
# 全程用 sudo/systemctl/dde-dconfig/loginctl/runuser shim，不触碰真实系统设置、
# 不删除真实文件。
#
# 用法：bash tst_uninstall_consent.sh [仓库根目录]
set -uo pipefail

REPO_ROOT="${1:-$(cd "$(dirname "${BASH_SOURCE[0]}")/../../.." && pwd)}"
UNINSTALL="${REPO_ROOT}/uninstall.sh"
PLUGIN_ID="org.deepin.ds.widgettoolbar"
BASH_BIN="$(command -v bash)"

if [ "$(id -u)" = "0" ]; then
    echo "SKIP：本测试要求以普通用户运行（uninstall.sh 拒绝 root）" >&2
    exit 77
fi
if [ ! -f "${UNINSTALL}" ]; then
    echo "FAIL：找不到 ${UNINSTALL}" >&2
    exit 1
fi

WORK="$(mktemp -d "${TMPDIR:-/tmp}/widgettoolbar-uninstall-test.XXXXXX")"
trap '[ -n "${KEEP:-}" ] && echo "kept: ${WORK}" >&2 || rm -rf "${WORK}"' EXIT

PASS_COUNT=0
FAIL_COUNT=0

pass() {
    PASS_COUNT=$((PASS_COUNT + 1))
    echo "ok $((PASS_COUNT + FAIL_COUNT)) - $*"
}

fail() {
    FAIL_COUNT=$((FAIL_COUNT + 1))
    echo "not ok $((PASS_COUNT + FAIL_COUNT)) - $*" >&2
    if [ -n "${CASE_DIR:-}" ] && [ -d "${CASE_DIR}" ]; then
        echo "--- stdout ---" >&2
        sed -n '1,200p' "${CASE_DIR}/stdout" >&2 || true
        echo "--- stderr ---" >&2
        sed -n '1,200p' "${CASE_DIR}/stderr" >&2 || true
        echo "--- shim log ---" >&2
        sed -n '1,200p' "${CASE_DIR}/shim.log" >&2 || true
    fi
}

assert_rc() {
    local expected="$1" actual="$2" what="$3"
    if [ "${actual}" -eq "${expected}" ]; then
        pass "${what}：退出码 ${actual}"
    else
        fail "${what}：期望退出码 ${expected}，实际 ${actual}"
    fi
}

assert_contains() {
    local file="$1" needle="$2" what="$3"
    if grep -qF -- "${needle}" "${file}"; then
        pass "${what}"
    else
        fail "${what}：${file} 中找不到「${needle}」"
    fi
}

assert_not_contains() {
    local file="$1" needle="$2" what="$3"
    if grep -qF -- "${needle}" "${file}"; then
        fail "${what}：${file} 不应包含「${needle}」"
    else
        pass "${what}"
    fi
}

assert_value() {
    local key="$1" expected="$2" what="$3" actual
    actual="$(cat "${CASE_DIR}/store/${key}" 2>/dev/null || echo "<missing>")"
    if [ "${actual}" = "${expected}" ]; then
        pass "${what}：${key}=${actual}"
    else
        fail "${what}：${key} 期望 ${expected}，实际 ${actual}"
    fi
}

# 建一套每用例独立的 shim / HOME / DConfig 存储。
new_case() {
    CASE_DIR="${WORK}/$1"
    mkdir -p "${CASE_DIR}/shim" "${CASE_DIR}/home" "${CASE_DIR}/store" "${CASE_DIR}/sysbin"
    : > "${CASE_DIR}/shim.log"

    # 子进程 PATH 里的"系统目录"只放 uninstall.sh 真正需要的非内建命令，
    # 保证 dde-dconfig 是否存在完全由本测试控制（宿主上即便装了也不影响）。
    local tool real
    for tool in id rm cat; do
        real="$(command -v "${tool}")" || {
            echo "FAIL：测试环境缺少 ${tool}" >&2
            exit 1
        }
        ln -s "${real}" "${CASE_DIR}/sysbin/${tool}"
    done
    # shim 自身的 #!/usr/bin/env bash 也要能在收敛后的 PATH 里找到 bash。
    ln -s "${BASH_BIN}" "${CASE_DIR}/sysbin/bash"

    # sudo：只记录，不执行真正的删除（脚本删除的都是系统绝对路径）。
    cat > "${CASE_DIR}/shim/sudo" <<'SHIM'
#!/usr/bin/env bash
printf 'sudo %s\n' "$*" >> "${SHIM_LOG}"
exit 0
SHIM

    # systemctl：记录并成功。
    cat > "${CASE_DIR}/shim/systemctl" <<'SHIM'
#!/usr/bin/env bash
printf 'systemctl %s\n' "$*" >> "${SHIM_LOG}"
exit 0
SHIM

    # dde-dconfig shim：用文件模拟按用户持久化的 DConfig 值。
    #   DDE_DCONFIG_MODE=missing-reset  reset 失败（模拟"没有用户覆盖"）但 get 可用
    #   DDE_DCONFIG_MODE=unknown        配置项不存在：get/reset 都失败
    #   DDE_DCONFIG_MODE=stale-read     reset 返回成功但不改值（复查值必然不符）
    #   DDE_DCONFIG_MODE=get-failed     reset 成功但 get 退出 3（复查不可用）
    #   DDE_DCONFIG_FAIL_KEY=<key>      指定键 reset 失败
    cat > "${CASE_DIR}/shim/dde-dconfig" <<'SHIM'
#!/usr/bin/env bash
set -u
printf 'dde-dconfig %s\n' "$*" >> "${SHIM_LOG}"
action="${1:-}"
shift || true
key=""
meta=""
while [ $# -gt 0 ]; do
    case "$1" in
        -a|-r) shift 2 || shift ;;
        -k) key="${2:-}"; shift 2 || shift ;;
        -m) meta="${2:-}"; shift 2 || shift ;;
        *) shift ;;
    esac
done

value_file="${STORE}/${key}"
current="false"
[ -f "${value_file}" ] && current="$(cat "${value_file}")"

case "${DDE_DCONFIG_MODE:-ok}" in
    unknown)
        echo "Non-existent configure item" >&2
        exit 2
        ;;
esac

case "${action}" in
    get)
        if [ "${DDE_DCONFIG_MODE:-ok}" = "get-failed" ]; then
            echo "get error: dde-dconfig daemon unavailable" >&2
            exit 3
        fi
        if [ "${meta}" = "isDefaultValue" ]; then
            if [ "${current}" = "false" ]; then echo true; else echo false; fi
        else
            echo "${current}"
        fi
        ;;
    reset)
        if [ "${DDE_DCONFIG_MODE:-ok}" = "missing-reset" ]; then
            echo "reset error key: ${key} (no user value)" >&2
            exit 3
        fi
        if [ "${DDE_DCONFIG_FAIL_KEY:-}" = "${key}" ]; then
            echo "reset error key: ${key}" >&2
            exit 4
        fi
        if [ "${DDE_DCONFIG_MODE:-ok}" != "stale-read" ]; then
            echo "false" > "${value_file}"
        fi
        ;;
    *)
        exit 0
        ;;
esac
SHIM

    chmod +x "${CASE_DIR}/shim/sudo" "${CASE_DIR}/shim/systemctl" \
             "${CASE_DIR}/shim/dde-dconfig"

    # 模拟"上一次安装中用户已允许位置"的持久化状态。
    echo "true" > "${CASE_DIR}/store/locationConsentGranted"
    echo "true" > "${CASE_DIR}/store/locationConsentPrompted"
    echo "true" > "${CASE_DIR}/store/networkConsentGranted"
    echo "true" > "${CASE_DIR}/store/cardTransparent"
}

# 非交互运行（stdin=/dev/null，脚本因此不会进入任何 read 分支）。
run_unattended() {
    local with_dde_config="$1"
    if [ "${with_dde_config}" = "no" ]; then
        rm -f "${CASE_DIR}/shim/dde-dconfig"
    fi
    local path="${CASE_DIR}/shim:${CASE_DIR}/sysbin"
    # 环境收敛：只暴露测试用 HOME/PATH/存储，避免宿主真实 dde-dconfig 或
    # 真实 DConfig 库参与测试。
    env -i HOME="${CASE_DIR}/home" PATH="${path}" \
        SHIM_LOG="${CASE_DIR}/shim.log" STORE="${CASE_DIR}/store" \
        LC_ALL=C LANG=C \
        "${BASH_BIN}" "${UNINSTALL}" < /dev/null > "${CASE_DIR}/stdout" 2> "${CASE_DIR}/stderr"
}

# 交互式运行：script(1) 提供 pty，让 uninstall.sh 的 [ -t 0 ] 成立。
# script/timeout/bash 用绝对路径，子进程 PATH 只保留 shim + sysbin，
# 避免宿主真实 dde-dconfig 混进测试。
run_interactive() {
    local answers="$1"
    local output="${CASE_DIR}/stdout"
    printf '%b' "${answers}" | env -i HOME="${CASE_DIR}/home" \
        PATH="${CASE_DIR}/shim:${CASE_DIR}/sysbin" \
        SHIM_LOG="${CASE_DIR}/shim.log" STORE="${CASE_DIR}/store" \
        LC_ALL=C LANG=C \
        /usr/bin/timeout 30 /usr/bin/script -qec "${BASH_BIN} '${UNINSTALL}'" /dev/null \
        > "${output}.raw" 2> "${CASE_DIR}/stderr"
    local rc=$?
    tr -d '\r' < "${output}.raw" > "${output}"
    return "${rc}"
}

# 位置授权 reset 必须排在删除配置描述文件（第一个 sudo rm）之前。
assert_reset_before_delete() {
    local first_reset first_delete
    first_reset="$(grep -n 'dde-dconfig reset .*locationConsent' "${CASE_DIR}/shim.log" | head -1 | cut -d: -f1)"
    first_delete="$(grep -n '^sudo rm ' "${CASE_DIR}/shim.log" | head -1 | cut -d: -f1)"
    if [ -n "${first_reset}" ] && [ -n "${first_delete}" ] && [ "${first_reset}" -lt "${first_delete}" ]; then
        pass "位置授权 reset 先于删除 DConfig 描述文件（第 ${first_reset} 行 < 第 ${first_delete} 行）"
    else
        fail "位置授权 reset 未先于删除（reset=${first_reset:-无} delete=${first_delete:-无}）"
    fi
}

#
# 用例 1：非交互卸载（默认"保留其它面板设置"）仍强制撤销位置授权。
#
new_case unattended
run_unattended yes
assert_rc 0 $? "非交互卸载"
assert_contains "${CASE_DIR}/stdout" "撤销位置授权（强制" "输出说明位置授权为强制撤销"
assert_contains "${CASE_DIR}/stdout" "已撤销 locationConsentGranted" "撤销 granted"
assert_contains "${CASE_DIR}/stdout" "已撤销 locationConsentPrompted" "撤销 prompted"
assert_contains "${CASE_DIR}/stdout" "位置授权已撤销：重装后首次添加需要定位的组件会重新询问" \
    "成功摘要明确说明重装后会重新询问"
assert_value locationConsentGranted false "位置授权值"
assert_value locationConsentPrompted false "位置询问值"
assert_value networkConsentGranted true "未选择清除设置时网络同意按原样保留"
# 没有 tty 时不应清理其它面板设置（位置两键除外）
if grep -q 'dde-dconfig reset .* -k visible' "${CASE_DIR}/shim.log"; then
    fail "非交互卸载不应清理其它面板设置"
else
    pass "非交互卸载未越权清理其它面板设置"
fi
if [ "$(grep -c 'dde-dconfig reset .* -k locationConsent' "${CASE_DIR}/shim.log")" = "2" ]; then
    pass "位置两键各 reset 恰好一次"
else
    fail "位置两键 reset 次数不是 2"
fi
assert_reset_before_delete
assert_contains "${CASE_DIR}/shim.log" "sudo rm -f /usr/lib/x86_64-linux-gnu/dde-shell/${PLUGIN_ID}.so" \
    "卸载仍执行插件文件删除"
assert_contains "${CASE_DIR}/shim.log" "systemctl --user restart dde-shell@DDE.service" \
    "卸载仍重启 dde-shell"

#
# 用例 2：交互式卸载，选择清除"其它面板设置"。
# 位置两键必须只 reset 一次（不能既在强制段又在可选段重复），其它键照常清理。
#
new_case interactive
mkdir -p "${CASE_DIR}/home/.local/share/${PLUGIN_ID}"
run_interactive 'y\nn\n'
INT_RC=$?
assert_rc 0 "${INT_RC}" "交互式卸载（清除其它设置）"
assert_contains "${CASE_DIR}/stdout" "位置授权始终单独撤销，不受此项影响" \
    "设置清理提示文案明确位置授权独立处理"
assert_contains "${CASE_DIR}/stdout" "已重置 visible" "清除其它设置时重置 visible"
assert_contains "${CASE_DIR}/stdout" "已重置 cardTransparent" "清除其它设置时重置 cardTransparent"
if [ "$(grep -c 'dde-dconfig reset .* -k locationConsent' "${CASE_DIR}/shim.log")" = "2" ]; then
    pass "交互式清理时位置两键仍只 reset 各一次"
else
    fail "位置两键被重复 reset（可选段未跳过位置键）"
fi
assert_value locationConsentGranted false "交互式卸载后 granted"
assert_value locationConsentPrompted false "交互式卸载后 prompted"
assert_value cardTransparent false "其它设置也被重置"
if [ -d "${CASE_DIR}/home/.local/share/${PLUGIN_ID}" ]; then
    pass "回答 n 时保留用户小组件数据"
else
    fail "回答 n 却删除了用户小组件数据"
fi

#
# 用例 3：dde-dconfig 缺失 → 明确失败（非 0 + 可见告警 + 人工命令），但仍继续清理文件。
#
new_case no-dconfig
run_unattended no
assert_rc 1 $? "缺少 dde-dconfig 时卸载失败"
assert_contains "${CASE_DIR}/stderr" "未找到 dde-dconfig，无法撤销位置授权" \
    "明确报告 dde-dconfig 缺失"
assert_contains "${CASE_DIR}/stderr" "dde-dconfig reset -a org.deepin.dde.shell -r ${PLUGIN_ID} -k locationConsentGranted" \
    "给出手动撤销 granted 的命令"
assert_contains "${CASE_DIR}/stderr" "dde-dconfig reset -a org.deepin.dde.shell -r ${PLUGIN_ID} -k locationConsentPrompted" \
    "给出手动撤销 prompted 的命令"
assert_contains "${CASE_DIR}/stderr" "位置授权未能可靠撤销" "最终汇总明确失败"
assert_value locationConsentGranted true "缺少 dde-dconfig 时不会伪造撤销"
assert_contains "${CASE_DIR}/shim.log" "sudo rm -f /usr/lib/x86_64-linux-gnu/dde-shell/${PLUGIN_ID}.so" \
    "失败不阻断文件清理"
assert_contains "${CASE_DIR}/stdout" "插件文件、旧路径与缓存残留已清理" \
    "文件清理结果如实报告"

#
# 用例 4：单个位置键 reset 失败 → 非 0，保留另一键的成功结果，不静默。
#
new_case reset-failure
env -i HOME="${CASE_DIR}/home" PATH="${CASE_DIR}/shim:${CASE_DIR}/sysbin" \
    SHIM_LOG="${CASE_DIR}/shim.log" STORE="${CASE_DIR}/store" \
    DDE_DCONFIG_FAIL_KEY=locationConsentGranted LC_ALL=C LANG=C \
    "${BASH_BIN}" "${UNINSTALL}" < /dev/null > "${CASE_DIR}/stdout" 2> "${CASE_DIR}/stderr"
RC=$?
assert_rc 1 "${RC}" "位置键 reset 失败时卸载失败"
assert_contains "${CASE_DIR}/stderr" "撤销 locationConsentGranted 失败（dde-dconfig reset 退出码 4）" \
    "报告失败键与退出码"
assert_contains "${CASE_DIR}/stderr" "reset error key: locationConsentGranted" \
    "透传 dde-dconfig 错误输出"
assert_contains "${CASE_DIR}/stdout" "已撤销 locationConsentPrompted" \
    "另一个位置键仍成功撤销"
assert_value locationConsentGranted true "失败键保持 true"
assert_value locationConsentPrompted false "成功键已撤销"
assert_contains "${CASE_DIR}/stderr" "位置授权未能可靠撤销" "最终汇总明确失败"

#
# 用例 5：reset 因"没有用户覆盖"失败，但当前值已是 false → 不算失败（避免误报）。
#
new_case reset-noop
echo "false" > "${CASE_DIR}/store/locationConsentGranted"
echo "false" > "${CASE_DIR}/store/locationConsentPrompted"
env -i HOME="${CASE_DIR}/home" PATH="${CASE_DIR}/shim:${CASE_DIR}/sysbin" \
    SHIM_LOG="${CASE_DIR}/shim.log" STORE="${CASE_DIR}/store" \
    DDE_DCONFIG_MODE=missing-reset LC_ALL=C LANG=C \
    "${BASH_BIN}" "${UNINSTALL}" < /dev/null > "${CASE_DIR}/stdout" 2> "${CASE_DIR}/stderr"
RC=$?
assert_rc 0 "${RC}" "值已为 false 时 reset 报错不视为失败"
assert_contains "${CASE_DIR}/stdout" "已是默认值 false（无需撤销）" \
    "说明无需撤销而不是假装成功"
assert_value locationConsentGranted false "值仍为 false"

#
# 用例 6：reset 返回成功但复查仍为 true → 不假装成功。
#
new_case stale-read
env -i HOME="${CASE_DIR}/home" PATH="${CASE_DIR}/shim:${CASE_DIR}/sysbin" \
    SHIM_LOG="${CASE_DIR}/shim.log" STORE="${CASE_DIR}/store" \
    DDE_DCONFIG_MODE=stale-read LC_ALL=C LANG=C \
    "${BASH_BIN}" "${UNINSTALL}" < /dev/null > "${CASE_DIR}/stdout" 2> "${CASE_DIR}/stderr"
RC=$?
assert_rc 1 "${RC}" "reset 成功但复查不一致时卸载失败"
assert_contains "${CASE_DIR}/stderr" "复查值仍为 'true'（期望 false）" \
    "复查不一致明确报告"
assert_contains "${CASE_DIR}/stderr" "位置授权未能可靠撤销" "最终汇总明确失败"

#
# 用例 7：reset 返回成功、但 get 复查不可用（退出 3）→ 不能把"读不回来"当成功，
# 必须置失败标记、非零退出，给出可执行的人工重置命令，且不得声称已撤销。
#
new_case get-unavailable
env -i HOME="${CASE_DIR}/home" PATH="${CASE_DIR}/shim:${CASE_DIR}/sysbin" \
    SHIM_LOG="${CASE_DIR}/shim.log" STORE="${CASE_DIR}/store" \
    DDE_DCONFIG_MODE=get-failed LC_ALL=C LANG=C \
    "${BASH_BIN}" "${UNINSTALL}" < /dev/null > "${CASE_DIR}/stdout" 2> "${CASE_DIR}/stderr"
RC=$?
assert_rc 1 "${RC}" "reset 成功但复查不可用时卸载失败"
assert_contains "${CASE_DIR}/stderr" "reset 返回成功，但 dde-dconfig get 复查失败，无法确认已撤销" \
    "明确报告复查不可用而非已撤销"
assert_contains "${CASE_DIR}/stderr" \
    "请手动执行并确认：dde-dconfig reset -a org.deepin.dde.shell -r ${PLUGIN_ID} -k locationConsentGranted" \
    "给出 granted 的人工重置命令"
assert_contains "${CASE_DIR}/stderr" \
    "手动撤销：dde-dconfig reset -a org.deepin.dde.shell -r ${PLUGIN_ID} -k locationConsentPrompted" \
    "失败汇总给出 prompted 的人工重置命令"
assert_not_contains "${CASE_DIR}/stdout" "位置授权已撤销" \
    "复查不可用时输出不得声称位置授权已撤销"
assert_not_contains "${CASE_DIR}/stdout" "已撤销 locationConsent" \
    "复查不可用时输出不得声称单键已撤销"
assert_not_contains "${CASE_DIR}/stderr" "位置授权已撤销" \
    "复查不可用时 stderr 也不得声称位置授权已撤销"
assert_contains "${CASE_DIR}/stderr" "位置授权未能可靠撤销" "最终汇总明确失败"
if [ "$(grep -c 'dde-dconfig reset .* -k locationConsent' "${CASE_DIR}/shim.log")" = "2" ]; then
    pass "复查失败后仍继续尝试撤销另一键"
else
    fail "复查失败后未继续撤销另一键"
fi
assert_value locationConsentGranted false "reset 本身已执行（store 为 false），但无法读回验证"

#
# 用例 8：配置项不存在（旧版本/描述文件已被删除）→ 明确失败并说明当前值不可读。
#
new_case unknown-item
env -i HOME="${CASE_DIR}/home" PATH="${CASE_DIR}/shim:${CASE_DIR}/sysbin" \
    SHIM_LOG="${CASE_DIR}/shim.log" STORE="${CASE_DIR}/store" \
    DDE_DCONFIG_MODE=unknown LC_ALL=C LANG=C \
    "${BASH_BIN}" "${UNINSTALL}" < /dev/null > "${CASE_DIR}/stdout" 2> "${CASE_DIR}/stderr"
RC=$?
assert_rc 1 "${RC}" "配置项不存在时卸载失败"
assert_contains "${CASE_DIR}/stderr" "Non-existent configure item" \
    "透传配置项不存在的错误"
assert_contains "${CASE_DIR}/stderr" "当前值不可读" "说明无法确认当前值"

#
# ---- debian/prerm：dpkg remove/purge 时按用户撤销位置授权 ----
#
# prerm 与 uninstall.sh 的约束不同：它以 root 运行、通常没有 SUDO_USER，
# 且一个多用户桌面有多个 DConfig 库。这里用 shim 模拟 loginctl 会话、
# runuser 降权与 dde-dconfig，验证：
#   1. remove/purge 会遍历所有 active 图形用户（按 uid 去重），每个人都在
#      自己的 XDG_RUNTIME_DIR/DBUS 会话里 reset 两键并复查；
#   2. 某个用户失败只告警、继续下一个，最终 exit 0，不阻断 dpkg；
#   3. upgrade 不撤销；
#   4. 找不到用户 / 只有 root / 没有 dde-dconfig / reset 失败 / 复查失败时
#      都 exit 0，并给出“未撤销 + 人工命令”，不假称成功；
#   5. 单个用户时也不会对 root 的 DConfig 下手（必须 runuser 降权）。
#
DEB_PRERM="${REPO_ROOT}/debian/prerm"
DEB_POSTRM="${REPO_ROOT}/debian/postrm"
DEB_APPID="org.deepin.dde.shell"
DEB_RESOURCE="org.deepin.ds.widgettoolbar"
REAL_ID="$(command -v id)"
REAL_PYTHON="$(command -v python3 || true)"

if [ ! -f "${DEB_PRERM}" ] || [ ! -f "${DEB_POSTRM}" ]; then
    echo "FAIL：找不到 debian/prerm 或 debian/postrm" >&2
    exit 1
fi

# 建一套 debian 用例的 shim / 多用户映射 / 假会话运行时目录。
new_deb_case() {
    CASE_DIR="${WORK}/$1"
    # 每个用例重置场景开关，避免上一个用例的 DEB_* 泄漏。
    DEB_SESSIONS=""
    DEB_EMPTY_SESSIONS=0
    DEB_LOGINCTL_FAIL=0
    DEB_LOGINCTL_SHOW_FAIL=0
    DEB_LOGINCTL_SHOW_UID=0
    DEB_LOGINCTL_OMIT_USER=0
    DEB_SESSION_USER_OVERRIDE=""
    DEB_FAKE_EUID=0
    DEB_DCONFIG_MODE=ok
    DEB_DCONFIG_FAIL_UID=""
    mkdir -p "${CASE_DIR}/shim" "${CASE_DIR}/sysbin" "${CASE_DIR}/store" \
        "${CASE_DIR}/home/tester" "${CASE_DIR}/home/alice" "${CASE_DIR}/run"
    : > "${CASE_DIR}/shim.log"
    : > "${CASE_DIR}/users"

    local tool real
    for tool in cat env; do
        real="$(command -v "${tool}")" || {
            echo "FAIL：测试环境缺少 ${tool}" >&2
            exit 1
        }
        ln -s "${real}" "${CASE_DIR}/sysbin/${tool}"
    done

    # id：-u（无参=fake euid）/-un 走 users 映射，其余交给真实 id。
    cat > "${CASE_DIR}/shim/id" <<'SHIM'
#!/bin/sh
users_file="${DEB_USERS_FILE:?}"
lookup_uid() {
    while IFS=: read -r u n; do
        [ "${n}" = "$1" ] && { printf '%s\n' "${u}"; return 0; }
    done < "${users_file}"
    return 1
}
lookup_name() {
    while IFS=: read -r u n; do
        [ "${u}" = "$1" ] && { printf '%s\n' "${n}"; return 0; }
    done < "${users_file}"
    return 1
}
case "${1:-}" in
    -u)
        if [ $# -ge 2 ]; then
            lookup_uid "$2"
        else
            printf '%s\n' "${DEB_FAKE_EUID:-$("${REAL_ID:-/usr/bin/id}" -u)}"
        fi
        ;;
    -un)
        lookup_name "${DEB_FAKE_EUID:-$("${REAL_ID:-/usr/bin/id}" -u)}"
        ;;
    *)
        exec "${REAL_ID:-/usr/bin/id}" "$@"
        ;;
esac
SHIM

    # getent：只解析 users 映射，模拟目标用户的 passwd 记录。
    cat > "${CASE_DIR}/shim/getent" <<'SHIM'
#!/bin/sh
[ "${1:-}" = "passwd" ] || exit 2
[ $# -ge 2 ] || exit 2
while IFS=: read -r u n; do
    if [ "${n}" = "$2" ] || [ "${u}" = "$2" ]; then
        printf '%s:x:%s:%s::%s/%s:/bin/sh\n' "${n}" "${u}" "${u}" "${DEB_CASE_DIR}" "${n}"
        exit 0
    fi
done < "${DEB_USERS_FILE:?}"
exit 2
SHIM

    # loginctl：由 DEB_SESSIONS 控制多会话；DEB_EMPTY_SESSIONS=1 模拟
    # “loginctl 正常但没有图形会话”，DEB_LOGINCTL_FAIL=1 模拟无 systemd。
    cat > "${CASE_DIR}/shim/loginctl" <<'SHIM'
#!/bin/sh
case "${1:-}" in
    list-sessions)
        [ "${DEB_LOGINCTL_FAIL:-0}" = "1" ] && exit 1
        [ "${DEB_EMPTY_SESSIONS:-0}" = "1" ] && exit 0
        for entry in ${DEB_SESSIONS:-}; do
            IFS=, read -r sid uid user type active remote <<EOF
${entry}
EOF
            # DEB_LOGINCTL_OMIT_USER=1 模拟 list-sessions 只给 SESSION/UID
            # （用户名只能从 show-session 的 User 属性解析）。
            if [ "${DEB_LOGINCTL_OMIT_USER:-0}" = "1" ]; then
                printf '%s %s\n' "${sid}" "${uid}"
            else
                printf '%s %s %s\n' "${sid}" "${uid}" "${user}"
            fi
        done
        ;;
    show-session)
        [ "${DEB_LOGINCTL_SHOW_FAIL:-0}" = "1" ] && exit 1
        sid="${2:-}"
        for entry in ${DEB_SESSIONS:-}; do
            IFS=, read -r esid euid euser etype eactive eremote <<EOF
${entry}
EOF
            [ "${esid}" = "${sid}" ] || continue
            # 真实 systemd 的 Session.User 是数字 UID（User=1000），不是
            # 用户名；另允许 override 模拟无法解析的 UID。
            user_value="${euser}"
            [ "${DEB_LOGINCTL_SHOW_UID:-0}" = "1" ] && user_value="${euid}"
            [ -n "${DEB_SESSION_USER_OVERRIDE:-}" ] && user_value="${DEB_SESSION_USER_OVERRIDE}"
            printf 'Active=%s\nType=%s\nRemote=%s\nUser=%s\n' \
                "${eactive}" "${etype}" "${eremote}" "${user_value}"
            exit 0
        done
        exit 1
        ;;
    *)
        exit 0
        ;;
esac
SHIM

    # runuser：记录完整的降权命令，然后按 root 的语义执行其后命令。
    cat > "${CASE_DIR}/shim/runuser" <<'SHIM'
#!/bin/sh
printf 'runuser %s\n' "$*" >> "${SHIM_LOG:?}"
[ "${1:-}" = "-u" ] || exit 1
shift
[ $# -ge 1 ] || exit 1
ru_user="${1:-}"
case "${ru_user}" in
    ''|*[!0-9]*) ;;
    *)
        # 真实 runuser 不接受纯数字用户名，复现给 prerm 的 numeric User 回归。
        echo "runuser: user ${ru_user} does not exist" >&2
        exit 1
        ;;
esac
shift
[ "${1:-}" = "--" ] && shift
exec "$@"
SHIM

    # dde-dconfig：按 XDG_RUNTIME_DIR 的 uid 分库，模拟每个用户独立的
    # DConfig 值；同时记录会话环境，便于断言 DBUS 地址按用户设置。
    cat > "${CASE_DIR}/shim/dde-dconfig" <<'SHIM'
#!/bin/sh
set -u
store="${STORE:?}"
runtime="${XDG_RUNTIME_DIR:-}"
uid=""
if [ -n "${runtime}" ]; then
    uid="${runtime##*/}"
    store="${store}/uid-${uid}"
fi
printf 'dde-dconfig %s\n' "$*" >> "${SHIM_LOG:?}"
printf 'session XDG_RUNTIME_DIR=%s DBUS_SESSION_BUS_ADDRESS=%s\n' \
    "${XDG_RUNTIME_DIR:-}" "${DBUS_SESSION_BUS_ADDRESS:-}" >> "${SHIM_LOG}"
action="${1:-}"
shift || true
key=""
while [ $# -gt 0 ]; do
    case "$1" in
        -a|-r) shift 2 || shift ;;
        -k) key="${2:-}"; shift 2 || shift ;;
        *) shift ;;
    esac
done
value_file="${store}/${key}"
current="false"
[ -f "${value_file}" ] && current="$(cat "${value_file}")"
mode="${DEB_DCONFIG_MODE:-ok}"
if [ "${mode}" = "unknown" ]; then
    echo "Non-existent configure item" >&2
    exit 2
fi
case "${action}" in
    get)
        if [ "${mode}" = "get-failed" ]; then
            echo "get error: dde-dconfig daemon unavailable" >&2
            exit 3
        fi
        echo "${current}"
        ;;
    reset)
        if [ -n "${DEB_DCONFIG_FAIL_UID:-}" ] && [ "${uid}" = "${DEB_DCONFIG_FAIL_UID}" ]; then
            echo "reset error for uid ${uid}" >&2
            exit 4
        fi
        if [ "${mode}" = "missing-reset" ]; then
            echo "reset error: no user value" >&2
            exit 3
        fi
        if [ "${mode}" != "stale-read" ]; then
            echo "false" > "${value_file}"
        fi
        ;;
    *)
        ;;
esac
SHIM

    chmod +x "${CASE_DIR}/shim/id" "${CASE_DIR}/shim/getent" \
             "${CASE_DIR}/shim/loginctl" "${CASE_DIR}/shim/runuser" \
             "${CASE_DIR}/shim/dde-dconfig"
}

# 在假会话运行时目录里造一个真实的 unix socket，让 prerm 的 -S 检查成立。
make_session_bus() {
    local uid="$1"
    mkdir -p "${CASE_DIR}/run/${uid}"
    if [ -z "${REAL_PYTHON}" ]; then
        echo "FAIL：测试环境缺少 python3（用于创建假 session bus socket）" >&2
        exit 1
    fi
    "${REAL_PYTHON}" - "${CASE_DIR}/run/${uid}/bus" <<'PY'
import socket
import sys
sock = socket.socket(socket.AF_UNIX)
sock.bind(sys.argv[1])
PY
}

seed_consent() {
    local uid="$1"
    mkdir -p "${CASE_DIR}/store/uid-${uid}"
    echo "true" > "${CASE_DIR}/store/uid-${uid}/locationConsentGranted"
    echo "true" > "${CASE_DIR}/store/uid-${uid}/locationConsentPrompted"
}

assert_value_uid() {
    local uid="$1" key="$2" expected="$3" what="$4" actual
    actual="$(cat "${CASE_DIR}/store/uid-${uid}/${key}" 2>/dev/null || echo "<missing>")"
    if [ "${actual}" = "${expected}" ]; then
        pass "${what}：uid ${uid} ${key}=${actual}"
    else
        fail "${what}：uid ${uid} ${key} 期望 ${expected}，实际 ${actual}"
    fi
}

# 运行 debian/prerm 或 debian/postrm；环境收敛到 shim，使用假 /run/user 根。
run_deb_script() {
    local script="$1" arg="$2"
    env -i HOME="${CASE_DIR}/home/tester" \
        PATH="${CASE_DIR}/shim:${CASE_DIR}/sysbin" \
        SHIM_LOG="${CASE_DIR}/shim.log" STORE="${CASE_DIR}/store" \
        DEB_CASE_DIR="${CASE_DIR}" DEB_USERS_FILE="${CASE_DIR}/users" \
        DEB_SESSIONS="${DEB_SESSIONS:-}" \
        DEB_EMPTY_SESSIONS="${DEB_EMPTY_SESSIONS:-0}" \
        DEB_LOGINCTL_FAIL="${DEB_LOGINCTL_FAIL:-0}" \
        DEB_LOGINCTL_SHOW_FAIL="${DEB_LOGINCTL_SHOW_FAIL:-0}" \
        DEB_LOGINCTL_SHOW_UID="${DEB_LOGINCTL_SHOW_UID:-0}" \
        DEB_LOGINCTL_OMIT_USER="${DEB_LOGINCTL_OMIT_USER:-0}" \
        DEB_SESSION_USER_OVERRIDE="${DEB_SESSION_USER_OVERRIDE:-}" \
        DEB_FAKE_EUID="${DEB_FAKE_EUID:-0}" \
        DEB_DCONFIG_MODE="${DEB_DCONFIG_MODE:-ok}" \
        DEB_DCONFIG_FAIL_UID="${DEB_DCONFIG_FAIL_UID:-}" \
        WIDGETTOOLBAR_SESSION_RUNTIME_BASE="${CASE_DIR}/run" \
        REAL_ID="${REAL_ID}" \
        LC_ALL=C LANG=C \
        /bin/sh "${script}" "${arg}" \
        > "${CASE_DIR}/stdout" 2> "${CASE_DIR}/stderr"
}

# 两个图形用户的典型多用户桌面。
setup_two_users() {
    printf '1000:tester\n1001:alice\n' > "${CASE_DIR}/users"
    make_session_bus 1000
    make_session_bus 1001
    seed_consent 1000
    seed_consent 1001
    DEB_SESSIONS="1,1000,tester,wayland,yes,no 2,1001,alice,x11,yes,no"
}

setup_one_user() {
    printf '1000:tester\n' > "${CASE_DIR}/users"
    make_session_bus 1000
    seed_consent 1000
    DEB_SESSIONS="1,1000,tester,wayland,yes,no"
}

#
# deb 用例 1：remove 遍历两个图形用户，各自在自己的会话里撤销两键。
#
new_deb_case deb-multiuser
setup_two_users
run_deb_script "${DEB_PRERM}" remove
assert_rc 0 $? "prerm remove（多用户）"
assert_value_uid 1000 locationConsentGranted false "第一个用户 granted"
assert_value_uid 1000 locationConsentPrompted false "第一个用户 prompted"
assert_value_uid 1001 locationConsentGranted false "第二个用户 granted"
assert_value_uid 1001 locationConsentPrompted false "第二个用户 prompted"
assert_contains "${CASE_DIR}/shim.log" \
    "runuser -u tester -- env XDG_RUNTIME_DIR=${CASE_DIR}/run/1000 DBUS_SESSION_BUS_ADDRESS=unix:path=${CASE_DIR}/run/1000/bus dde-dconfig reset -a ${DEB_APPID} -r ${DEB_RESOURCE} -k locationConsentGranted" \
    "tester 通过 runuser 在 uid 1000 会话内撤销 granted"
assert_contains "${CASE_DIR}/shim.log" \
    "runuser -u alice -- env XDG_RUNTIME_DIR=${CASE_DIR}/run/1001 DBUS_SESSION_BUS_ADDRESS=unix:path=${CASE_DIR}/run/1001/bus dde-dconfig reset -a ${DEB_APPID} -r ${DEB_RESOURCE} -k locationConsentPrompted" \
    "alice 通过 runuser 在 uid 1001 会话内撤销 prompted"
assert_contains "${CASE_DIR}/shim.log" \
    "session XDG_RUNTIME_DIR=${CASE_DIR}/run/1001 DBUS_SESSION_BUS_ADDRESS=unix:path=${CASE_DIR}/run/1001/bus" \
    "dde-dconfig 收到 alice 的 DBUS 会话地址"
assert_contains "${CASE_DIR}/stdout" "revoked locationConsentGranted for 'tester'" \
    "报告 tester 已撤销 granted"
assert_contains "${CASE_DIR}/stdout" "revoked locationConsentGranted for 'alice'" \
    "报告 alice 已撤销 granted"
assert_contains "${CASE_DIR}/stdout" "location consent revoked for tester, alice" \
    "成功摘要列出所有被撤销用户"
assert_not_contains "${CASE_DIR}/stderr" "NOT reliably revoked" \
    "全部成功时没有失败告警"

#
# deb 用例 1b：list-sessions 可用但 show-session 不可用（旧 systemd / 精简
# shim）→ 仍按 list 里的 uid/user 撤销，不能因为属性查不到就放弃。
#
new_deb_case deb-list-only
setup_two_users
DEB_LOGINCTL_SHOW_FAIL=1
run_deb_script "${DEB_PRERM}" remove
assert_rc 0 $? "show-session 不可用时仍不阻断 dpkg"
assert_value_uid 1000 locationConsentGranted false "仅凭 list-sessions 也能撤销 tester"
assert_value_uid 1000 locationConsentPrompted false "仅凭 list-sessions 也能撤销 tester prompted"
assert_value_uid 1001 locationConsentGranted false "仅凭 list-sessions 也能撤销 alice"
assert_contains "${CASE_DIR}/stdout" "location consent revoked for tester, alice" \
    "属性不可用时的成功摘要完整"

#
# deb 用例 1c：真实 systemd 形态——show-session 的 User 属性是数字 UID
# （User=1000），list-sessions 第三列仍是用户名 tester；必须以用户名为准，
# 不能把 1000 交给 runuser。
#
new_deb_case deb-loginctl-numeric-user
setup_one_user
DEB_LOGINCTL_SHOW_UID=1
run_deb_script "${DEB_PRERM}" remove
assert_rc 0 $? "numeric User 时仍不阻断 dpkg"
assert_value_uid 1000 locationConsentGranted false "numeric User 仍撤销 granted"
assert_value_uid 1000 locationConsentPrompted false "numeric User 仍撤销 prompted"
assert_contains "${CASE_DIR}/shim.log"     "runuser -u tester -- env XDG_RUNTIME_DIR=${CASE_DIR}/run/1000"     "numeric User 时用 list-sessions 第三列用户名 tester 降权"
assert_contains "${CASE_DIR}/shim.log" "-k locationConsentGranted"     "numeric User 时 reset 了 granted"
assert_contains "${CASE_DIR}/shim.log" "-k locationConsentPrompted"     "numeric User 时 reset 了 prompted"
assert_contains "${CASE_DIR}/shim.log" "dde-dconfig get"     "numeric User 时执行了 get 复查"
assert_not_contains "${CASE_DIR}/stderr" "does not exist"     "没有把数字 UID 交给 runuser"

#
# deb 用例 1d：list-sessions 只给 SESSION/UID，用户名只能从 show-session
# 的 User=1000 解析——getent passwd 1000 必须解析为 tester 后再降权。
#
new_deb_case deb-loginctl-uid-only
setup_one_user
DEB_LOGINCTL_SHOW_UID=1
DEB_LOGINCTL_OMIT_USER=1
run_deb_script "${DEB_PRERM}" remove
assert_rc 0 $? "仅数字 UID 时仍不阻断 dpkg"
assert_value_uid 1000 locationConsentGranted false "getent 解析后撤销 granted"
assert_value_uid 1000 locationConsentPrompted false "getent 解析后撤销 prompted"
assert_contains "${CASE_DIR}/shim.log" "runuser -u tester -- env" \
    "数字 UID 经 getent 解析为 tester"

#
# deb 用例 1e：数字 UID 无法解析为用户 → 明确告警、列入失败汇总，
# 不静默跳过，仍然 exit 0。
#
new_deb_case deb-loginctl-unresolvable
setup_one_user
DEB_LOGINCTL_SHOW_UID=1
DEB_LOGINCTL_OMIT_USER=1
DEB_SESSION_USER_OVERRIDE=4242
run_deb_script "${DEB_PRERM}" remove
assert_rc 0 $? "无法解析用户名时仍不阻断 dpkg"
assert_contains "${CASE_DIR}/stderr" "cannot resolve a user name for session 1 (User=4242)" \
    "明确告警无法解析数字 UID"
assert_contains "${CASE_DIR}/stderr" "location consent was NOT reliably revoked for: uid 4242" \
    "无法解析的用户列入失败汇总"
assert_value_uid 1000 locationConsentGranted true "无法解析时不误撤销其他用户"
assert_not_contains "${CASE_DIR}/shim.log" "dde-dconfig reset" \
    "无法解析时不执行 reset"

#
# deb 用例 2：多用户里 alice 的 reset 失败 → 只告警 alice、tester 照常成功，
# 最终仍 exit 0，并给出 alice 的人工命令。
#
new_deb_case deb-multiuser-fail
setup_two_users
DEB_DCONFIG_FAIL_UID=1001
run_deb_script "${DEB_PRERM}" remove
assert_rc 0 $? "prerm remove（一个用户失败仍不阻断 dpkg）"
assert_value_uid 1000 locationConsentGranted false "失败用户的同侪仍被撤销"
assert_value_uid 1001 locationConsentGranted true "失败用户的值保持 true"
assert_contains "${CASE_DIR}/stderr" "could not reset locationConsentGranted for 'alice'" \
    "按用户报告 reset 失败"
assert_contains "${CASE_DIR}/stderr" "location consent was NOT reliably revoked for: alice" \
    "失败汇总只点名 alice"
assert_contains "${CASE_DIR}/stderr" "runuser -u alice -- env XDG_RUNTIME_DIR=${CASE_DIR}/run/1001" \
    "给出 alice 的人工撤销命令"
assert_contains "${CASE_DIR}/stdout" "revoked locationConsentGranted for 'tester'" \
    "另一个用户仍正常撤销"
assert_not_contains "${CASE_DIR}/stdout" "revoked locationConsentGranted for 'alice'" \
    "不把失败用户报告成已撤销"

#
# deb 用例 3：没有任何图形用户会话 → 明确“未撤销”，exit 0，提示 uninstall.sh。
#
new_deb_case deb-nouser
DEB_EMPTY_SESSIONS=1
run_deb_script "${DEB_PRERM}" remove
assert_rc 0 $? "找不到用户会话时仍不阻断 dpkg"
assert_contains "${CASE_DIR}/stderr" "cannot locate any active graphical user session" \
    "明确报告找不到图形会话"
assert_contains "${CASE_DIR}/stderr" "location consent was NOT revoked" \
    "明确说明未撤销"
assert_contains "${CASE_DIR}/stderr" "run uninstall.sh" \
    "提示可运行 uninstall.sh"
assert_not_contains "${CASE_DIR}/shim.log" "dde-dconfig reset" \
    "没有用户会话时不执行 reset"

#
# deb 用例 4：只有 root 会话 → 不对 root 的 DConfig 下手，按“找不到用户”告警。
#
new_deb_case deb-root-only
DEB_SESSIONS="1,0,root,wayland,yes,no"
run_deb_script "${DEB_PRERM}" remove
assert_rc 0 $? "只有 root 会话时 exit 0"
assert_contains "${CASE_DIR}/stderr" "cannot locate any active graphical user session" \
    "拒绝把 root 当目标用户"
assert_not_contains "${CASE_DIR}/shim.log" "dde-dconfig reset" \
    "只有 root 会话时未写 root 的 DConfig"
assert_not_contains "${CASE_DIR}/shim.log" "runuser -u root" \
    "没有以 root 身份 runuser"

#
# deb 用例 5：dde-dconfig 缺失 → 明确告警，exit 0，不假装成功。
#
new_deb_case deb-no-dconfig
setup_one_user
rm -f "${CASE_DIR}/shim/dde-dconfig"
run_deb_script "${DEB_PRERM}" remove
assert_rc 0 $? "缺少 dde-dconfig 时仍不阻断 dpkg"
assert_contains "${CASE_DIR}/stderr" "dde-dconfig was not found in PATH" \
    "明确报告 dde-dconfig 缺失"
assert_contains "${CASE_DIR}/stderr" "location consent was NOT revoked for any user" \
    "明确说明未撤销"
assert_contains "${CASE_DIR}/stderr" "run uninstall.sh" "提示可运行 uninstall.sh"
assert_value_uid 1000 locationConsentGranted true "缺失工具时不伪造撤销"

#
# deb 用例 6：reset 失败 → 告警 + 人工命令，exit 0。
#
new_deb_case deb-reset-fail
setup_one_user
DEB_DCONFIG_FAIL_UID=1000
run_deb_script "${DEB_PRERM}" remove
assert_rc 0 $? "reset 失败时仍不阻断 dpkg"
assert_contains "${CASE_DIR}/stderr" "could not reset locationConsentGranted for 'tester'" \
    "报告失败的键与用户"
assert_contains "${CASE_DIR}/stderr" "location consent was NOT reliably revoked for: tester" \
    "最终汇总明确失败"
assert_contains "${CASE_DIR}/stderr" \
    "dde-dconfig reset -a ${DEB_APPID} -r ${DEB_RESOURCE} -k locationConsentGranted" \
    "给出人工 reset 命令"
assert_value_uid 1000 locationConsentGranted true "reset 失败时值保持 true"

#
# deb 用例 7：reset 返回成功但复查不可用 → 不能当成功，exit 0 + 告警。
#
new_deb_case deb-get-failed
setup_one_user
DEB_DCONFIG_MODE=get-failed
run_deb_script "${DEB_PRERM}" remove
assert_rc 0 $? "复查不可用时仍不阻断 dpkg"
assert_contains "${CASE_DIR}/stderr" "cannot confirm revocation" \
    "明确报告无法确认撤销"
assert_contains "${CASE_DIR}/stderr" "NOT reliably revoked for: tester" \
    "最终汇总明确失败"
assert_value_uid 1000 locationConsentGranted false "reset 已执行，但未声称已确认"

#
# deb 用例 8：upgrade 不撤销，用户的选择跨版本保留。
#
new_deb_case deb-upgrade
setup_one_user
run_deb_script "${DEB_PRERM}" upgrade
assert_rc 0 $? "prerm upgrade"
assert_value_uid 1000 locationConsentGranted true "升级保留 granted"
assert_value_uid 1000 locationConsentPrompted true "升级保留 prompted"
assert_not_contains "${CASE_DIR}/shim.log" "dde-dconfig reset" \
    "升级不执行任何 reset"
assert_not_contains "${CASE_DIR}/stderr" "revoking location consent" \
    "升级不进入撤销流程"

#
# deb 用例 9：purge 参数同样撤销（dpkg 直接 purge 时会先走 prerm）。
#
new_deb_case deb-purge
setup_one_user
run_deb_script "${DEB_PRERM}" purge
assert_rc 0 $? "prerm purge"
assert_value_uid 1000 locationConsentGranted false "purge 撤销 granted"
assert_value_uid 1000 locationConsentPrompted false "purge 撤销 prompted"

#
# deb 用例 10：prerm remove 之后再执行 postrm purge（dpkg 的实际顺序）仍成功，
# 且 postrm 不会在描述文件已删除后假装撤销。
#
new_deb_case deb-postrm-purge
setup_one_user
run_deb_script "${DEB_PRERM}" remove
assert_rc 0 $? "postrm 前置 prerm remove"
run_deb_script "${DEB_POSTRM}" purge
assert_rc 0 $? "postrm purge 不阻断 dpkg"
assert_value_uid 1000 locationConsentGranted false "postrm purge 后授权仍为 false"

#
# 静态契约：prerm/postrm 语法、可执行、remove/purge 撤销而 upgrade 不撤销。
#
if dash -n "${DEB_PRERM}" 2>/dev/null || sh -n "${DEB_PRERM}"; then
    pass "debian/prerm 语法检查"
else
    fail "debian/prerm 语法检查"
fi
if sh -n "${DEB_POSTRM}"; then
    pass "debian/postrm 语法检查"
else
    fail "debian/postrm 语法检查"
fi
if [ -x "${DEB_PRERM}" ]; then
    pass "debian/prerm 可执行"
else
    fail "debian/prerm 不可执行"
fi
PRERM_CASE_LINE="$(sed -n '/^case /,/esac/p' "${DEB_PRERM}")"
if [[ "${PRERM_CASE_LINE}" == *"remove|purge"* ]]; then
    pass "prerm 的 remove|purge 分支存在"
else
    fail "prerm 缺少 remove|purge 分支"
fi
if [[ "${PRERM_CASE_LINE}" == *"upgrade|"* ]]; then
    pass "prerm 显式跳过 upgrade"
else
    fail "prerm 未显式处理 upgrade"
fi

#
# 静态契约：两键必须仍在 DCONFIG_KEYS，且脚本语法合法。
#
if bash -n "${UNINSTALL}"; then
    pass "uninstall.sh 语法检查"
else
    fail "uninstall.sh 语法检查"
fi
DCONFIG_LINE="$(sed -n '/^DCONFIG_KEYS=(/,/)/p' "${UNINSTALL}" | tr '\n' ' ')"
for key in locationConsentGranted locationConsentPrompted; do
    if [[ "${DCONFIG_LINE}" == *"${key}"* ]]; then
        pass "DCONFIG_KEYS 包含 ${key}"
    else
        fail "DCONFIG_KEYS 缺少 ${key}"
    fi
done

echo
if [ "${FAIL_COUNT}" -ne 0 ]; then
    echo "FAILED：${FAIL_COUNT} 项失败，${PASS_COUNT} 项通过" >&2
    exit 1
fi
echo "PASSED：${PASS_COUNT} 项断言全部通过"
