// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.deepin.dtk 1.0
import org.deepin.ds 1.0

// 设置弹出面板（与添加小组件面板同框架）：
//  - 基于 PanelPopup（DPanel 辅助窗口）：无 Qt 窗口标题、失焦自动关闭、跟随主窗口定位
//  - 位置、面板显示、置顶、卡片透明模式、卡片名称显示、通透模式、调试模式，直接写回
//    Panel 属性（经 DConfig 持久化）
PanelPopup {
    id: control

    // 弹在侧栏面板左侧，顶部对齐
    popupX: 0 - width - 8
    popupY: 0
    windowTitle: "dde-shell/widgettoolbar-settings"

    width: 320
    // 七行设置（位置、面板显示、置顶、卡片透明模式、卡片名称显示、通透模式、调试模式）：
    // 12 上下边距 + 标题行 + 7×(行高≈30 + 间距 12)，位置/通透模式的下拉框比其他行高一点，
    // 多留少量余量；横向隐藏提示出现时再加高。
    height: 358 + (hiddenHint.visible ? 44 : 0)

    // 布局修订号：实例增删/尺寸共享变化（manager.instancesChanged）后自增，
    // 驱动下方隐藏计数重新求值——Q_INVOKABLE 的返回值不会被 QML 绑定跟踪。
    property int layoutRevision: 0

    // 横向 rows>4 的实例被 C++ 标记隐藏（无法放进四行）：设置里显式提示，
    // 切回 left/right 即恢复，不丢失任何实例。依赖方向（Panel.horizontal 随
    // resolvedPosition 变化）与 layoutRevision，避免横纵切换/缩放后提示不刷新。
    readonly property int hiddenInstanceCount: {
        if (!Panel.widgetManager)
            return 0
        if (!Panel.horizontal)
            return 0
        let ids = Panel.widgetManager.instanceIds()
        let n = 0
        // 条件里的 layoutRevision 只用于建立绑定依赖，不参与计数
        for (let i = 0; i < ids.length && control.layoutRevision >= 0; ++i) {
            if (Panel.widgetManager.instanceHidden(ids[i]))
                ++n
        }
        return n
    }

    // 位置下拉框不设 QML 绑定：ComboBox 内部 setCurrentIndex 会打断普通绑定，
    // 用户手动选过一次后，外部（DConfig/自动跟随逻辑）再改 panelPosition 就
    // 同步不上。改为显式同步：对话框每次打开、panelPosition 变化、以及用户
    // 选择后各同步一次，ComboBox 的 currentIndex 始终反映面板实际配置。
    function syncPositionSelection() {
        let index = positionCombo.positionValues.indexOf(Panel.panelPosition)
        positionCombo.currentIndex = index >= 0 ? index : 0
    }
    // 通透模式下拉框同样不设普通绑定（理由同上）：每次打开、模式变化（含外部
    // DConfig 改动）与用户选择后显式同步。
    function syncImmersionSelection() {
        let index = immersionCombo.immersionValues.indexOf(Panel.immersionMode)
        immersionCombo.currentIndex = index >= 0 ? index : 0
    }
    onVisibleChanged: {
        if (visible) {
            control.syncPositionSelection()
            control.syncImmersionSelection()
        }
    }
    Component.onCompleted: {
        control.syncPositionSelection()
        control.syncImmersionSelection()
    }

    // 右上角圆形叉号关闭按钮
    Rectangle {
        id: contentCard
        anchors.fill: parent
        radius: DTK.platformTheme.windowRadius
        color: "transparent"
        // 非可视对象必须挂在内容卡片内部：PanelPopup 的 default property 只接受
        // 可视 Item，直接挂根下会让整个 SettingsDialog 类型不可用（真机已验证）。
        Connections {
            target: Panel.widgetManager
            function onInstancesChanged() {
                control.layoutRevision++
            }
        }
        Connections {
            target: Panel
            function onPanelPositionChanged() {
                control.syncPositionSelection()
            }
            function onImmersionModeChanged() {
                control.syncImmersionSelection()
            }
        }


        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 12

            // ===== 标题栏：标题 + 圆形叉号 =====
            PopupHeader {
                title: qsTr("Settings")
                onCloseRequested: control.close()
            }

            // ===== 设置项 =====
            // 位置（唯一的位置选项）：自动跟随任务栏；显式 top/bottom 为横向
            // 四行面板，left/right 为纵向面板。方向由位置推导，不单独设置。
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Position")
                    font: DTK.fontManager.t6
                    color: palette.windowText
                }

                ComboBox {
                    id: positionCombo
                    Layout.preferredWidth: 160
                    readonly property var positionValues: ["auto", "top", "bottom", "left", "right"]
                    // 自动项显示当前解析到的边，让用户知道"跟随任务栏"此刻落在哪。
                    readonly property var edgeLabels: [qsTr("Top"), qsTr("Bottom"), qsTr("Left"), qsTr("Right")]
                    readonly property int resolvedEdgeIndex: Math.max(
                        0, positionValues.indexOf(Panel.resolvedPosition) - 1)
                    model: [qsTr("Auto"), edgeLabels[0], edgeLabels[1], edgeLabels[2], edgeLabels[3]]
                    onActivated: function (index) {
                        Panel.panelPosition = positionValues[index]
                        control.syncPositionSelection()
                    }
                    ToolTip.visible: hovered && currentIndex === 0
                    ToolTip.text: qsTr("Follows the dock: %1").arg(edgeLabels[resolvedEdgeIndex])
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Show panel")
                    font: DTK.fontManager.t6
                    color: palette.windowText
                }

                Switch {
                    // 与小组件配置页保持一致：为 DTK Switch 预留 indicator 完整高度
                    // 并追加安全余量，避免底部在行高不足时被裁切或叠进间距。
                    Layout.preferredHeight: Math.max(
                        implicitHeight,
                        (indicator ? indicator.implicitHeight : 0) + 6)
                    checked: Panel.visible
                    onToggled: Panel.visible = checked
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Pin to top")
                    font: DTK.fontManager.t6
                    color: palette.windowText
                }

                Switch {
                    Layout.preferredHeight: Math.max(
                        implicitHeight,
                        (indicator ? indicator.implicitHeight : 0) + 6)
                    checked: Panel.pinned
                    onToggled: Panel.pinned = checked
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Card transparent mode")
                    font: DTK.fontManager.t6
                    color: palette.windowText
                }

                Switch {
                    Layout.preferredHeight: Math.max(
                        implicitHeight,
                        (indicator ? indicator.implicitHeight : 0) + 6)
                    // 面板级全局卡片透明：与小组件自身的透明背景开关相互独立，
                    // 只作用于卡片背景叠层，经 Panel 属性持久化到 DConfig
                    checked: Panel.cardTransparent
                    onToggled: Panel.cardTransparent = checked
                }
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Show card names")
                    font: DTK.fontManager.t6
                    color: palette.windowText
                }

                Switch {
                    Layout.preferredHeight: Math.max(
                        implicitHeight,
                        (indicator ? indicator.implicitHeight : 0) + 6)
                    // 卡片名称显示：只有这一个全局开关，刻意不做单卡片显隐；
                    // 开启后格高变高承载名称条、卡片仍保持满列宽（宽度不变），
                    // 关闭时布局逐像素回到旧行为
                    checked: Panel.showCardNames
                    onToggled: Panel.showCardNames = checked
                }
            }

            // 通透模式三档：关闭（默认，行为与旧版一致）/ 自动 / 始终。模式值经
            // Panel.immersionMode 写入 DConfig；auto 的动画与热区逻辑在 main.qml。
            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Immersion mode")
                    font: DTK.fontManager.t6
                    color: palette.windowText
                }

                ComboBox {
                    id: immersionCombo
                    Layout.preferredWidth: 160
                    readonly property var immersionValues: ["off", "auto", "always"]
                    model: [qsTr("Off"), qsTr("Auto"), qsTr("Always")]
                    onActivated: function (index) {
                        Panel.immersionMode = immersionValues[index]
                        control.syncImmersionSelection()
                    }
                    ToolTip.visible: hovered
                    ToolTip.text: qsTr("Auto: after the pointer stays outside the hot zones (the top title bar and bottom button bar in vertical layout, or the left and right rails in horizontal layout) for 0.8s, hide the chrome bars and let cards fill the panel; move back into the hot zones or click \"<\" to show them again. Always: hide the chrome bars permanently and do not show the \"<\" button (switch back here to exit).")
                }
            }

            Text {
                id: hiddenHint
                Layout.fillWidth: true
                visible: control.hiddenInstanceCount > 0
                text: qsTr("%1 widget(s) need more than 4 rows and are hidden in horizontal mode; switch to Left/Right to show them.")
                    .arg(control.hiddenInstanceCount)
                wrapMode: Text.WordWrap
                font: DTK.fontManager.t8
                color: palette.windowText
                opacity: 0.7
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 8

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Enable debug mode")
                    font: DTK.fontManager.t6
                    color: palette.windowText
                }

                Switch {
                    Layout.preferredHeight: Math.max(
                        implicitHeight,
                        (indicator ? indicator.implicitHeight : 0) + 6)
                    // 调试模式：全局启用/禁用面板的调试日志，缺省关闭。只有开启时
                    // 才写盘，日志落 ~/.cache/logs/deepin-widget-toolbar/，文件名带
                    // 时间戳、单文件满 2500 行自动另起一个（见 panel/debuglogger.cpp）
                    checked: Panel.debugMode
                    onToggled: Panel.debugMode = checked
                }
            }
        }
    }
}
