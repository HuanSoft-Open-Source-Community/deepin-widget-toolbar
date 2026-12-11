#!/usr/bin/env bash
# SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
#
# SPDX-License-Identifier: GPL-3.0-or-later
#
# deepin-widget-toolbar 一键安装脚本：自动构建 -> 请求管理员权限部署 -> 让新增配置项生效（reload，不重启守护进程）-> 重启 dde-shell。
#
# 用法：./install.sh   （无需参数；部署到系统目录时自动请求 sudo 密码）
#   - 面板：/usr/lib/x86_64-linux-gnu/dde-shell/org.deepin.ds.widgettoolbar.so
#           /usr/share/dde-shell/org.deepin.ds.widgettoolbar/（package + 翻译）
#           /usr/share/dsg/configs/org.deepin.dde.shell/org.deepin.ds.widgettoolbar.json
#   - 托盘：/usr/lib/dde-dock/plugins/libwidget-toolbar.so
#           /usr/share/dde-dock/icons/dcc-setting/dcc-widget-toolbar.dci
#           /usr/share/widget-toolbar/translations/*.qm
# 说明：运行中的 dde-shell 只搜索 /usr/lib/x86_64-linux-gnu/dde-shell 下的插件库，
#       因此 .so 必须装到系统目录（需要 sudo），QML 包与 DConfig 元数据同理。
#       请以普通用户运行本脚本（内部自动请求管理员权限），勿加 sudo。
set -euo pipefail

PLUGIN_ID="org.deepin.ds.widgettoolbar"
TRAY_PLUGIN="libwidget-toolbar.so"
META_PATH="/usr/share/dsg/configs/org.deepin.dde.shell/${PLUGIN_ID}.json"
# DConfig 应用 Id（面板代码里 DConfig::create 的第一个参数）
DCONFIG_APPID="org.deepin.dde.shell"

# 读取配置描述文件里的顶层配置项名（该文件由本项目维护，顶层键固定 8 空格缩进）
meta_keys() {
    sed -n 's/^        "\([^"]*\)": {.*/\1/p' "${META_PATH}" 2>/dev/null
}

if [ "$(id -u)" = "0" ]; then
    echo "错误：请以普通用户运行 ./install.sh（脚本内部会自动请求 sudo 密码，勿加 sudo）" >&2
    exit 1
fi

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
REPO_ROOT="${SCRIPT_DIR}"
cd "${REPO_ROOT}"

echo "==> [1/6] 检查构建环境"
for cmd in cmake sudo systemctl; do
    command -v "${cmd}" >/dev/null 2>&1 || { echo "错误：缺少命令 ${cmd}" >&2; exit 1; }
done

echo "==> [2/6] 构建插件（增量）"
# 幂等配置：无缓存则生成；已有缓存则校正安装前缀为 /usr
# （/usr/local 前缀的部署不被运行中的 dde-shell 搜索，会导致插件不生效）。
cmake -B build -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_BUILD_TYPE=Release
cmake --build build -j"$(nproc)"
[ -f "build/plugins/${PLUGIN_ID}.so" ] || { echo "错误：构建产物缺失 build/plugins/${PLUGIN_ID}.so" >&2; exit 1; }
[ -f "build/tray/${TRAY_PLUGIN}" ] || { echo "错误：构建产物缺失 build/tray/${TRAY_PLUGIN}" >&2; exit 1; }

echo "==> [3/6] 部署到系统目录（请求管理员权限）"
sudo -v || { echo "错误：需要 sudo 权限安装到系统目录" >&2; exit 1; }
# 记录部署前的配置描述文件指纹，用于判断本次是否新增/变更了配置项
meta_before="$(sudo sha256sum "${META_PATH}" 2>/dev/null | awk '{print $1}' || true)"
sudo cmake --install build
meta_after="$(sha256sum "${META_PATH}" 2>/dev/null | awk '{print $1}' || true)"

echo "==> [4/6] 让新增/变更的配置项立即生效（dde-dconfig 守护进程）"
# 背景：dde-dconfig-daemon 只在启动时解析配置描述文件（实测 meta 更新后数小时仍未重解析），
# 所以升级后新增的配置项对 DConfig 是"不存在"的：读会走程序内兜底值（面板功能照常），
# 但**写会被拒绝** —— 用户在新开关上的改动当场生效、重启面板后却又回到默认，
# 看起来像"设置没保存"。这里在描述文件变化、或发现本插件有配置项尚未被守护进程识别时，
# 让该服务重新解析描述文件。
#
# 不能用 `systemctl restart`：重启守护进程会让已经运行的 DDE 组件（dde-appearance、
# dde-shell 等）长持的 DConfig Manager D-Bus 对象路径失效，而这些组件不会自动重连。
# 其中 dde-appearance 的 DConfig 是长持成员，失效后它不再推送 XSETTINGS、也不再发
# Changed 信号，在 X11 会话中表现为系统自动亮暗色切换后 dde-shell 与一众 DDE 组件不再
# 跟随（treeland 会话的持久化值和新客户端初始值同样受损）；第三方 GTK 应用却照常跟随
# （dde-appearance 直接写 GTK 配置文件，不经过它长持的 DConfig 连接）。官方
# org.desktopspec.ConfigManager.reload 只重新扫描描述文件，复用既有连接，因此改用
# reload；D-Bus 策略只允许 root/deepin-daemon 调用它，所以下面经 sudo 执行。
#
# 判定"键是否被守护进程识别"不能只看 stdout 是否为空：对**不存在的键**，
# `dde-dconfig get` 会往 stdout 打两字节的 ""（引号）并以退出码 0 结束，真正的
# 错误信息只出现在 stderr（实测 "Requires Non-existent configure item ..."），
# 因此 `[ -z "$(…)" ]` 恒为假、这个分支永远不会触发。改为同时看 stderr 关键字
# 与 stdout 是否为空（后者防御其它版本的空输出行为）。
dconfig_key_known() {
    local key="$1" out err rc
    err="$(mktemp)"
    out="$(dde-dconfig get -a "${DCONFIG_APPID}" -r "${PLUGIN_ID}" -k "${key}" 2>"${err}")"
    rc=$?
    if [ "${rc}" -ne 0 ] || grep -qi "Non-existent configure item" "${err}"; then
        rm -f "${err}"
        return 1
    fi
    rm -f "${err}"
    [ -n "${out}" ]
}

# 通知 dde-dconfig-daemon 重新扫描配置描述文件（不重启进程）。
# 返回 0 表示守护进程已接受 reload；返回 1 表示两种 D-Bus 工具都失败。
reload_dconfig_daemon() {
    if command -v busctl >/dev/null 2>&1; then
        if sudo busctl --system call org.desktopspec.ConfigManager / \
            org.desktopspec.ConfigManager reload >/dev/null 2>&1; then
            echo "  已通知 dde-dconfig-daemon 重载配置描述文件（进程未重启）"
            return 0
        fi
        echo "  提示：busctl 调用 reload 失败，尝试 dbus-send" >&2
    fi
    if command -v dbus-send >/dev/null 2>&1; then
        if sudo dbus-send --system --print-reply \
            --dest=org.desktopspec.ConfigManager / \
            org.desktopspec.ConfigManager.reload >/dev/null 2>&1; then
            echo "  已通知 dde-dconfig-daemon 重载配置描述文件（进程未重启）"
            return 0
        fi
    fi
    echo "  警告：无法通知 dde-dconfig-daemon 重载配置；新增配置项可能要重新登录后才生效" >&2
    return 1
}

if [ -z "${meta_after}" ]; then
    echo "  警告：读不到 ${META_PATH}，跳过（请确认部署是否成功）" >&2
else
    need_reload=""
    if [ "${meta_before}" != "${meta_after}" ]; then
        need_reload="配置描述文件有变化"
        [ -n "${meta_before}" ] || need_reload="首次安装本插件的配置描述文件"
    elif command -v dde-dconfig >/dev/null 2>&1; then
        for key in $(meta_keys); do
            if ! dconfig_key_known "${key}"; then
                need_reload="配置项 ${key} 尚未被 dde-dconfig 识别（守护进程视图过期）"
                break
            fi
        done
    else
        echo "  未找到 dde-dconfig，无法校验配置项是否已被守护进程识别（跳过）"
    fi
    if [ -z "${need_reload}" ]; then
        echo "  配置项与守护进程视图一致，无需处理"
    else
        echo "  ${need_reload} → 让 dde-dconfig-daemon 重载配置（不重启进程）"
        sudo -v || true
        if reload_dconfig_daemon; then
            if command -v dde-dconfig >/dev/null 2>&1; then
                for key in $(meta_keys); do
                    if dconfig_key_known "${key}"; then
                        echo "  已识别 ${key}"
                    else
                        echo "  警告：配置项 ${key} 仍未被识别，请在重新登录后确认" >&2
                    fi
                done
            fi
        fi
    fi
fi

echo "==> [5/6] 清理不会生效的旧副本"
# 用户目录部署不被运行中的 dde-shell/dde-dock 搜索，且旧副本会遮蔽系统包，一并清除
rm -f "${HOME}/.local/lib/dde-shell/${PLUGIN_ID}.so"
rm -rf "${HOME}/.local/share/dde-shell/${PLUGIN_ID}"
for base in /usr/local /var/usrlocal; do
    [ -e "${base}/lib/x86_64-linux-gnu/dde-shell/${PLUGIN_ID}.so" ] && sudo rm -f "${base}/lib/x86_64-linux-gnu/dde-shell/${PLUGIN_ID}.so"
    [ -e "${base}/share/dde-shell/${PLUGIN_ID}" ] && sudo rm -rf "${base}/share/dde-shell/${PLUGIN_ID}"
    [ -e "${base}/share/dsg/configs/org.deepin.dde.shell/${PLUGIN_ID}.json" ] && sudo rm -f "${base}/share/dsg/configs/org.deepin.dde.shell/${PLUGIN_ID}.json"
    [ -e "${base}/lib/dde-dock/plugins/${TRAY_PLUGIN}" ] && sudo rm -f "${base}/lib/dde-dock/plugins/${TRAY_PLUGIN}"
    [ -e "${base}/share/widget-toolbar" ] && sudo rm -rf "${base}/share/widget-toolbar"
    [ -e "${base}/share/dde-dock/icons/dcc-setting/dcc-widget-toolbar.dci" ] && sudo rm -f "${base}/share/dde-dock/icons/dcc-setting/dcc-widget-toolbar.dci"
done

echo "==> [6/6] 重启 dde-shell（面板与托盘随其一并重载）"
# 托盘插件由 dde-shell 的 dock fork 出的 trayplugin-loader 进程加载，重启 dde-shell 即全部生效
systemctl --user restart dde-shell@DDE.service \
    || { echo "警告：dde-shell 重启失败，请手动执行：systemctl --user restart dde-shell@DDE" >&2; exit 1; }

echo
echo "安装完成："
echo "  面板 .so  → /usr/lib/x86_64-linux-gnu/dde-shell/${PLUGIN_ID}.so"
echo "  面板 QML  → /usr/share/dde-shell/${PLUGIN_ID}/"
echo "  托盘 .so  → /usr/lib/dde-dock/plugins/${TRAY_PLUGIN}"
echo "请在任务栏托盘区点击图标验证：左键显隐、右键菜单（添加/整理/设置/关于）。"
