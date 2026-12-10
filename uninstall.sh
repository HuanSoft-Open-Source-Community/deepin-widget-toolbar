#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# deepin-widget-toolbar 一键卸载脚本：强制撤销位置授权 -> 确认清理范围（可选面板设置）
# -> 删除系统与用户残留 -> 清理缓存（可选用户数据）-> 重启 dde-shell。
#
# 位置授权（locationConsentGranted / locationConsentPrompted）是隐私敏感的权限：
# 无论是否保留其它面板设置、是否删除用户数据，卸载都必须撤销，否则重装后首次
# 添加天气/位置组件不会再弹位置授权框。
#
# 用法：./uninstall.sh   （无需参数；删除系统文件时自动请求 sudo 密码）
# 请以普通用户运行本脚本（内部自动请求管理员权限），勿加 sudo。
# 退出码：0 = 全部完成；1 = 有步骤失败（包括位置授权未能可靠撤销，会给出原因与处理办法）。
set -euo pipefail

PLUGIN_ID="org.deepin.ds.widgettoolbar"
TRAY_PLUGIN="libwidget-toolbar.so"
# DConfig 应用 Id 与配置项，与面板代码里 DConfig::create("org.deepin.dde.shell", PLUGIN_ID)
# 一致（新增配置项时务必同步此清单，否则"清除面板设置"会漏掉该键的用户覆盖）。
# 只 reset 本插件这几个键，绝不触碰 dde-shell 的其它配置（如 dock）。
DCONFIG_APPID="org.deepin.dde.shell"
DCONFIG_KEYS=(visible pinned cardTransparent showCardNames networkConsentGranted debugMode
              locationConsentGranted locationConsentPrompted)
# 位置授权键：卸载时无条件撤销（与"是否清除面板设置"无关），且必须先于 [1/4] 的
# 删除动作执行（reset 依赖插件的配置描述文件仍在）。
LOCATION_CONSENT_KEYS=(locationConsentGranted locationConsentPrompted)

if [ "$(id -u)" = "0" ]; then
    echo "错误：请以普通用户运行 ./uninstall.sh（脚本内部会自动请求 sudo 密码，勿加 sudo）" >&2
    exit 1
fi

# 位置授权撤销失败标记：任何一处理失败都在最终汇总里以非 0 退出码呈现，
# 绝不静默吞掉（否则用户会以为卸载已清干净、重装却不再弹授权框）。
consent_revoke_failed=0

dconfig_get_value() {
    # 读取单个配置键的当前值；失败时返回非 0（stdout 为空）。
    dde-dconfig get -a "${DCONFIG_APPID}" -r "${PLUGIN_ID}" -k "$1" 2>/dev/null
}

is_location_consent_key() {
    local key="$1" candidate
    for candidate in "${LOCATION_CONSENT_KEYS[@]}"; do
        [ "${candidate}" = "${key}" ] && return 0
    done
    return 1
}

# 撤销单个位置授权键：
# - reset 成功且复查为 false → 成功；
# - reset 失败但当前值已是 false（例如本来就没有用户覆盖）→ 视为无需撤销；
# - 其余情况（配置项不存在、daemon 不可用、复查不可用、复查仍非 false）→ 明确报错
#   并置失败标记，最终以非零码退出。
revoke_location_consent_key() {
    local key="$1" output="" rc=0 current=""
    if output=$(dde-dconfig reset -a "${DCONFIG_APPID}" -r "${PLUGIN_ID}" -k "${key}" 2>&1); then
        if current=$(dconfig_get_value "${key}"); then
            if [ "${current}" = "false" ]; then
                echo "  已撤销 ${key}（复查：false）"
                return 0
            fi
            echo "  错误：${key} 的 reset 返回成功，但复查值仍为 '${current}'（期望 false）" >&2
            consent_revoke_failed=1
            return 0
        fi
        # reset 成功但 get 不可用：撤销结果无法验证，按失败处理——README 契约是
        # "无法验证即非零退出"，绝不能把"读不回来"当成"已经撤销"。
        consent_revoke_failed=1
        echo "  错误：${key} 的 reset 返回成功，但 dde-dconfig get 复查失败，无法确认已撤销" >&2
        echo "  请手动执行并确认：dde-dconfig reset -a ${DCONFIG_APPID} -r ${PLUGIN_ID} -k ${key}" >&2
        return 0
    else
        rc=$?
    fi

    if current=$(dconfig_get_value "${key}") && [ "${current}" = "false" ]; then
        echo "  ${key} 已是默认值 false（无需撤销）"
        return 0
    fi

    consent_revoke_failed=1
    echo "  错误：撤销 ${key} 失败（dde-dconfig reset 退出码 ${rc}）" >&2
    if [ -n "${output}" ]; then
        printf '    dde-dconfig: %s\n' "${output}" >&2
    fi
    if [ -n "${current}" ]; then
        echo "    当前值：'${current}'" >&2
    else
        echo "    当前值不可读（daemon 不可用或配置描述文件已删除）" >&2
    fi
    return 0
}

# 位置授权撤销：独立于"是否清除面板设置"，也不询问用户——隐私权限随卸载失效。
# 必须排在删除 DConfig 描述文件之前，否则 dde-dconfig reset 找不到配置项。
echo "==> 撤销位置授权（强制；与是否保留其它设置无关）"
if command -v dde-dconfig >/dev/null 2>&1; then
    for key in "${LOCATION_CONSENT_KEYS[@]}"; do
        revoke_location_consent_key "${key}"
    done
    if [ "${consent_revoke_failed}" -eq 0 ]; then
        echo "  位置授权已撤销：重装后首次添加位置组件会重新询问"
    fi
else
    consent_revoke_failed=1
    echo "  错误：未找到 dde-dconfig，无法撤销位置授权（不能假装卸载已清理干净）" >&2
    echo "  位置授权仍保留在 dde-dconfig 守护进程库中，重装后可能不再弹授权框。" >&2
    echo "  请先安装 dde-dconfig（或修复 PATH）后重新运行本脚本；也可手动执行：" >&2
    for key in "${LOCATION_CONSENT_KEYS[@]}"; do
        echo "    dde-dconfig reset -a ${DCONFIG_APPID} -r ${PLUGIN_ID} -k ${key}" >&2
    done
fi

# 其它面板设置的清理：显隐/置顶/卡片透明/卡片名称/网络同意/调试日志都是 DConfig 配置项，
# 用户改动会形成"用户覆盖"，由 dde-dconfig 守护进程按 uid 持久化（存放于
# /var/lib/dde-dconfig-daemon，root 私有，删 ~/.config 下的文件清不掉），所以重装会沿用
# 上次的选择——例如卡片透明模式仍是开启，看起来像"缺省值不对"。只能经官方 CLI reset
# 回到配置描述文件里声明的默认值。位置授权两键已在上面无条件撤销，这里跳过以免重复。
purge_settings=""
if [ -t 0 ]; then
    read -r -p "是否清除本插件的其它面板设置（显隐/置顶/卡片透明/卡片名称/网络同意/调试日志）？[y/N]（位置授权始终单独撤销，不受此项影响） " ans || ans=""
    case "${ans}" in y|Y|yes|YES) purge_settings=1 ;; esac
fi
if [ -n "${purge_settings}" ]; then
    if command -v dde-dconfig >/dev/null 2>&1; then
        echo "==> 清除其它面板设置（DConfig 用户覆盖）"
        for key in "${DCONFIG_KEYS[@]}"; do
            is_location_consent_key "${key}" && continue
            # 旧版本的配置描述文件可能没有该键、资源也可能缺失：失败只提示，不中断卸载。
            # 注意 reset 需要插件的配置描述文件仍在（本步骤因此排在删除文件之前）；
            # 若包已被 dpkg -r 清掉描述文件，重置必然失败、用户覆盖会留在守护进程库里，
            # 此时明确告知，别让用户以为已经清干净。
            if dde-dconfig reset -a "${DCONFIG_APPID}" -r "${PLUGIN_ID}" -k "${key}" >/dev/null 2>&1; then
                echo "  已重置 ${key}"
            elif [ ! -f "/usr/share/dsg/configs/org.deepin.dde.shell/${PLUGIN_ID}.json" ]; then
                echo "  跳过 ${key}（配置描述文件已不存在，用户覆盖仍留在 dde-dconfig 库中；重装后可在面板设置里手动改回默认）"
            else
                echo "  跳过 ${key}（配置项不存在或已是默认值）"
            fi
        done
        if [ "$(dde-dconfig get -a "${DCONFIG_APPID}" -r "${PLUGIN_ID}" -k cardTransparent -m isDefaultValue 2>/dev/null)" = "true" ]; then
            echo "  复查：cardTransparent 已回到默认值（关闭）"
        fi
    else
        echo "警告：未找到 dde-dconfig，跳过其它面板设置清理（可手动执行 dde-dconfig reset -a ${DCONFIG_APPID} -r ${PLUGIN_ID} -k <键名>）" >&2
    fi
else
    echo "保留其它面板设置（位置授权已在上方单独撤销；如需重置其它键：dde-dconfig reset -a ${DCONFIG_APPID} -r ${PLUGIN_ID} -k cardTransparent）"
fi

echo "==> [1/4] 删除系统插件文件（请求管理员权限）"
sudo -v || { echo "错误：需要 sudo 权限删除系统插件文件" >&2; exit 1; }
sudo rm -f "/usr/lib/x86_64-linux-gnu/dde-shell/${PLUGIN_ID}.so"
sudo rm -rf "/usr/share/dde-shell/${PLUGIN_ID}"
sudo rm -f "/usr/share/dsg/configs/org.deepin.dde.shell/${PLUGIN_ID}.json"
sudo rm -f "/usr/lib/dde-dock/plugins/${TRAY_PLUGIN}"
sudo rm -rf "/usr/share/widget-toolbar"
sudo rm -f "/usr/share/dde-dock/icons/dcc-setting/dcc-widget-toolbar.dci"

echo "==> [2/4] 清理旧路径与用户目录残留"
# 旧部署路径（/usr/local 及 /var/usrlocal 映射）残留，存在才删
for base in /usr/local /var/usrlocal; do
    [ -e "${base}/lib/x86_64-linux-gnu/dde-shell/${PLUGIN_ID}.so" ] && sudo rm -f "${base}/lib/x86_64-linux-gnu/dde-shell/${PLUGIN_ID}.so"
    [ -e "${base}/share/dde-shell/${PLUGIN_ID}" ] && sudo rm -rf "${base}/share/dde-shell/${PLUGIN_ID}"
    [ -e "${base}/share/dsg/configs/org.deepin.dde.shell/${PLUGIN_ID}.json" ] && sudo rm -f "${base}/share/dsg/configs/org.deepin.dde.shell/${PLUGIN_ID}.json"
    [ -e "${base}/lib/dde-dock/plugins/${TRAY_PLUGIN}" ] && sudo rm -f "${base}/lib/dde-dock/plugins/${TRAY_PLUGIN}"
    [ -e "${base}/share/widget-toolbar" ] && sudo rm -rf "${base}/share/widget-toolbar"
    [ -e "${base}/share/dde-dock/icons/dcc-setting/dcc-widget-toolbar.dci" ] && sudo rm -f "${base}/share/dde-dock/icons/dcc-setting/dcc-widget-toolbar.dci"
done
# 用户目录部署/残留
rm -f "${HOME}/.local/lib/dde-shell/${PLUGIN_ID}.so"
rm -rf "${HOME}/.local/share/dde-shell/${PLUGIN_ID}"

echo "==> [3/4] 清理缓存与用户数据"
rm -rf "${HOME}/.cache/${PLUGIN_ID}" \
       "${HOME}/.cache/dde-shell/${PLUGIN_ID}"
# 用户小组件数据（已添加实例清单 installed.json + 内置/第三方小组件数据目录）
if [ -e "${HOME}/.local/share/${PLUGIN_ID}" ]; then
    if [ -t 0 ]; then
        read -r -p "是否同时删除用户小组件数据 ${HOME}/.local/share/${PLUGIN_ID} ？[y/N] " ans || ans=""
    else
        ans=""
    fi
    case "${ans}" in
        y|Y|yes|YES)
            rm -rf "${HOME}/.local/share/${PLUGIN_ID}"
            echo "  已删除用户小组件数据"
            ;;
        *)
            echo "  保留用户小组件数据（如需删除：rm -rf ~/.local/share/${PLUGIN_ID}）"
            ;;
    esac
fi
# 注：面板设置（DConfig 用户覆盖）已在上方单独确认并清理，且必须先于删除配置描述文件执行；
#     它的真实存储是 dde-dconfig 守护进程的按 uid 库，不在本步按路径删除。
#     位置授权两键不随"保留其它设置"保留，已在上方无条件撤销。

echo "==> [4/4] 重启 dde-shell（卸载生效，托盘图标随之移除）"
systemctl --user restart dde-shell@DDE.service \
    || { echo "警告：dde-shell 重启失败，请手动执行：systemctl --user restart dde-shell@DDE" >&2; exit 1; }

echo
echo "插件文件、旧路径与缓存残留已清理，任务栏托盘图标已移除。"
if [ "${consent_revoke_failed}" -ne 0 ]; then
    echo "错误：位置授权未能可靠撤销（见上方告警），重装后可能不再弹出位置授权框。" >&2
    echo "请修复 dde-dconfig 后重新运行本脚本，或先重装本插件再运行一次卸载脚本以完成撤销。" >&2
    for key in "${LOCATION_CONSENT_KEYS[@]}"; do
        echo "  手动撤销：dde-dconfig reset -a ${DCONFIG_APPID} -r ${PLUGIN_ID} -k ${key}" >&2
    done
    echo "提示：若通过 .deb 安装过，请另行执行：sudo dpkg -r deepin-widget-toolbar" >&2
    exit 1
fi
echo "位置授权已撤销：重装后首次添加需要定位的组件会重新询问。"
echo "提示：若通过 .deb 安装过，请另行执行：sudo dpkg -r deepin-widget-toolbar"
