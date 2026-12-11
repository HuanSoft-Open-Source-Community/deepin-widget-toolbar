// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs
import QtQuick.Layouts
import Qt5Compat.GraphicalEffects
import org.deepin.dtk 1.0
import org.deepin.dtk.style 1.0 as DStyle
import org.deepin.ds 1.0
import "widgets/components" as Components

// 添加小组件弹出面板：
//  - 基于 PanelPopup（DPanel 辅助窗口）：无 Qt 窗口标题、失焦自动关闭、跟随主窗口定位
//  - 与侧栏一致的透明毛玻璃风格（PopupWindow 自带 StyledBehindWindowBlur + 系统圆角）
//  - 右上角圆形叉号关闭
//  - 内置小组件可添加；已添加实例可移除；第三方小组件可卸载（内置不可卸载）
PanelPopup {
    id: control

    // 弹在侧栏面板左侧；popupY 默认 0（顶部对齐），打开前宿主按触发位置
    // 重定位（main.qml positionPopup），弹窗垂直趋向鼠标指针所在高度
    popupX: 0 - width - 8
    popupY: 0
    windowTitle: "dde-shell/widgettoolbar-add"

    width: 320
    height: 520

    // 已添加实例列表（随 WidgetManager 信号刷新）
    property var instanceIds: Panel.widgetManager ? Panel.widgetManager.instanceIds() : []
    // 安装/卸载操作结果提示（临时显示）
    property string statusText: ""
    property bool statusError: false
    // 首次添加流程中的待添加组件：位置步骤结束后继续网络步骤或直接添加。
    // 任意完成/取消路径都会清空，避免残留状态造成重复添加。
    property string pendingWidgetId: ""
    // 添加流程代号：每次发起添加 +1；位置弹窗关闭后的延迟续接据此丢弃过期
    // 流程，防止"旧回调 + 新点击"造成重复添加
    property int addFlowToken: 0
    // 网络协议弹窗记录的待添加组件：同意后立即添加；不同意/Esc/关闭则清空不添加
    property string pendingNetworkWidgetId: ""
    function showStatus(text, isError) {
        control.statusText = text
        control.statusError = isError
        statusTimer.restart()
    }

    // 横向四行限制的可见提示：复用设置页同一条隐藏实例文案（不新增 UI 串）。
    // 只在横向使用；纵向的保存失败按约定仅日志告警。
    function showHorizontalRowsHint() {
        control.showStatus(qsTr("%1 widget(s) need more than 4 rows and are hidden in horizontal mode; switch to Left/Right to show them.").arg(1),
                           true)
    }

    // 添加流程入口：位置授权（首次）→ 网络授权（首次）→ 添加。
    // 位置授权只影响自动定位，不影响设置中的正则搜索/手动选择城市；
    // 位置步骤被暂不或关闭时仍以北京兜底继续添加。
    function requestAdd(widgetId) {
        // 添加面板不可见、管理器不可用或已有授权弹窗打开时忽略：
        // 保证不会同时弹两个窗口或重复添加
        if (!control.popupVisible || !Panel.widgetManager
                || locationConsentDialog.opened || networkConsentDialog.opened)
            return
        control.addFlowToken += 1
        control.pendingWidgetId = widgetId
        control.pendingNetworkWidgetId = ""
        if (Panel.widgetManager.widgetRequiresLocation(widgetId)
                && !Panel.locationConsentGranted
                && !Panel.locationConsentPrompted) {
            locationConsentDialog.open()
        } else {
            control.continueAdd(widgetId)
        }
    }

    // 位置步骤结束（允许/暂不/Esc/点外部）后进入下一步：需要网络且未授权
    // 则弹网络弹窗，否则直接添加。用 Qt.callLater 让位置弹窗先完成关闭，
    // 保证两个授权弹窗不会同时出现。
    function continueAdd(widgetId) {
        // 面板已关闭、管理器不可用或没有待添加目标时不得继续，杜绝幽灵卡片
        if (widgetId.length === 0 || !control.popupVisible || !Panel.widgetManager)
            return
        control.pendingWidgetId = ""
        if (Panel.widgetManager.widgetRequiresNetwork(widgetId)
                && !Panel.networkConsentGranted) {
            control.pendingNetworkWidgetId = widgetId
            networkConsentDialog.open()
        } else if (!Panel.widgetManager.addWidget(widgetId)) {
            // 添加失败（并发/已安装/横向放不下/落盘失败）不得静默：
            // 横向下给出可见原因，纵向按约定仅日志告警。
            console.warn("addWidget failed:", widgetId)
            if (Panel.horizontal)
                control.showHorizontalRowsHint()
        }
    }

    // 结束整个添加流程并收起授权弹窗（面板关闭、添加完成或取消时调用）。
    function resetAddFlow() {
        control.addFlowToken += 1
        control.pendingWidgetId = ""
        control.pendingNetworkWidgetId = ""
        if (locationConsentDialog.opened)
            locationConsentDialog.close()
        if (networkConsentDialog.opened)
            networkConsentDialog.close()
    }

    // 添加面板隐藏（失焦/叉号/切换侧栏）时结束流程：清空待添加组件并
    // 关闭授权弹窗，不留"面板已关仍继续添加"的幽灵卡片。
    onPopupVisibleChanged: {
        if (!popupVisible)
            control.resetAddFlow()
    }

    // 右上角圆形叉号关闭按钮
    Rectangle {
        id: contentCard
        anchors.fill: parent
        radius: DTK.platformTheme.windowRadius
        color: "transparent"

        // 非可视辅助对象必须放在内容卡片内部：
        // PanelPopup 的 default property 只接受可视 Item，直接挂根下会报
        // "Cannot assign object to list property popupContent"
        Timer {
            id: statusTimer
            interval: 3000
            repeat: false
            onTriggered: control.statusText = ""
        }
        Connections {
            target: Panel.widgetManager
            function onInstancesChanged() {
                instanceIds = Panel.widgetManager.instanceIds()
            }
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 8

            // ===== 标题栏：标题 + 圆形叉号 =====
            PopupHeader {
                title: qsTr("Add widgets")
                onCloseRequested: control.close()
            }

            // ===== 分区：可用小组件（内置 + 已安装第三方，可添加） =====
            Text {
                Layout.fillWidth: true
                Layout.topMargin: 4
                text: qsTr("Available widgets")
                font: DTK.fontManager.t6
                color: palette.windowText
                opacity: 0.7
            }

            ListView {
                id: builtinList
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 200
                clip: true
                spacing: 4
                model: Panel.widgetListModel

                // 系统圆角遮罩：滚动内容按弹窗圆角裁剪
                layer.enabled: true
                layer.smooth: true
                layer.effect: OpacityMask {
                    maskSource: Rectangle {
                        width: builtinList.width
                        height: builtinList.height
                        radius: DTK.platformTheme.windowRadius
                    }
                }

                ScrollBar.vertical: ScrollBar {
                    id: builtinVScrollBar
                    policy: ScrollBar.AsNeeded
                    anchors.right: parent.right
                }

                delegate: Rectangle {
                    required property string widgetId
                    required property string name
                    required property string icon
                    required property int cols
                    required property int rows
                    required property bool builtin
                    required property bool installed

                    // 横向下高 4 行的组件放不进四行网格（添加必然失败）：按钮置灰，
                    // 点击复用设置页的隐藏说明提示用户换方向，避免静默无响应。
                    readonly property bool tooTallHorizontal: Panel.horizontal && rows > 4

                    // 叠加式滚动条出现时为其让出宽度，避免遮盖行右缘
                    //（无循环：滚动条可见性只取决于内容高与视口高）
                    width: builtinList.width
                        - (builtinVScrollBar.visible ? builtinVScrollBar.width + 4 : 0)
                    height: 44
                    radius: DTK.platformTheme.windowRadius
                    color: addHover.containsMouse
                        ? (DTK.themeType === ApplicationHelper.DarkType
                            ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08))
                        : "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 8

                        Image {
                            Layout.preferredWidth: 24
                            Layout.preferredHeight: 24
                            source: icon
                            sourceSize.width: 24
                            sourceSize.height: 24
                            fillMode: Image.PreserveAspectFit
                            mipmap: true
                        }

                        Text {
                            Layout.fillWidth: true
                            text: name
                            font: DTK.fontManager.t6
                            elide: Text.ElideRight
                            color: palette.windowText
                            // 组件名截断时悬停显示全文
                            Components.ElideTip { anchors.fill: parent }
                        }

                        Text {
                            text: cols + "×" + rows
                            font: DTK.fontManager.t7
                            color: palette.windowText
                            opacity: 0.6
                        }

                        // 添加 / 已添加 按钮
                        Rectangle {
                            id: addBtnArea
                            Layout.preferredWidth: 56
                            Layout.preferredHeight: 26
                            radius: DTK.platformTheme.windowRadius
                            // 横向放不下的候选按钮置灰（仍可点击以显示原因）
                            opacity: tooTallHorizontal ? 0.45 : 1.0
                            color: installed
                                ? "transparent"
                                : (DTK.themeType === ApplicationHelper.DarkType
                                    ? (addHover.containsMouse
                                        ? Qt.rgba(1, 1, 1, 0.18)
                                        : Qt.rgba(1, 1, 1, 0.10))
                                    : (addHover.containsMouse
                                        ? Qt.rgba(0, 0, 0, 0.12)
                                        : Qt.rgba(0, 0, 0, 0.06)))

                            Text {
                                anchors.centerIn: parent
                                text: installed ? qsTr("Added") : qsTr("Add")
                                font: DTK.fontManager.t7
                                color: installed ? palette.windowText : palette.highlight
                            }

                            MouseArea {
                                id: addHover
                                anchors.fill: parent
                                hoverEnabled: true
                                enabled: !installed
                                onClicked: {
                                    // 横向下高 4 行：按钮置灰但保留点击，给出可见原因
                                    if (tooTallHorizontal) {
                                        control.showHorizontalRowsHint()
                                        return
                                    }
                                    // 授权门控顺序由 requestAdd 统一处理：
                                    // 首次添加需要位置的组件先弹位置授权，再按需
                                    // 弹网络授权；都未声明或都已同意则直接添加
                                    control.requestAdd(widgetId)
                                }
                            }
                        }
                    }
                }
            }

            // ===== 分区：已添加小组件 =====
            Text {
                Layout.fillWidth: true
                Layout.topMargin: 4
                text: qsTr("Added widgets")
                font: DTK.fontManager.t6
                color: palette.windowText
                opacity: 0.7
            }

            ListView {
                id: addedList
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.preferredHeight: 120
                clip: true
                spacing: 4
                model: control.instanceIds

                // 系统圆角遮罩：滚动内容按弹窗圆角裁剪
                layer.enabled: true
                layer.smooth: true
                layer.effect: OpacityMask {
                    maskSource: Rectangle {
                        width: addedList.width
                        height: addedList.height
                        radius: DTK.platformTheme.windowRadius
                    }
                }

                ScrollBar.vertical: ScrollBar {
                    id: addedVScrollBar
                    policy: ScrollBar.AsNeeded
                    anchors.right: parent.right
                }

                delegate: Rectangle {
                    required property string modelData

                    // 叠加式滚动条出现时为其让出宽度，避免遮盖行右缘
                    //（无循环：滚动条可见性只取决于内容高与视口高）
                    width: addedList.width
                        - (addedVScrollBar.visible ? addedVScrollBar.width + 4 : 0)
                    height: 40
                    radius: DTK.platformTheme.windowRadius
                    color: "transparent"

                    RowLayout {
                        anchors.fill: parent
                        anchors.leftMargin: 8
                        anchors.rightMargin: 8
                        spacing: 8

                        Text {
                            Layout.fillWidth: true
                            text: Panel.widgetManager.displayName(
                                Panel.widgetManager.instanceWidgetId(modelData))
                            font: DTK.fontManager.t6
                            elide: Text.ElideRight
                            color: palette.windowText
                            // 实例名截断时悬停显示全文
                            Components.ElideTip { anchors.fill: parent }
                        }

                        // 第三方小组件：卸载（删除包）；内置不显示
                        Button {
                            visible: !Panel.widgetManager.isBuiltin(
                                Panel.widgetManager.instanceWidgetId(modelData))
                            text: qsTr("Uninstall")
                            font: DTK.fontManager.t7
                            implicitHeight: 24
                            onClicked: Panel.widgetManager.uninstallWidget(
                                Panel.widgetManager.instanceWidgetId(modelData))
                        }

                        // 移除实例（内置/第三方均可从面板移除）
                        Button {
                            text: qsTr("Remove")
                            font: DTK.fontManager.t7
                            implicitHeight: 24
                            onClicked: Panel.widgetManager.removeInstance(modelData)
                        }
                    }
                }
            }

            // ===== 底部：操作状态 + 从 .dwpkg 文件安装 =====
            Text {
                Layout.fillWidth: true
                visible: control.statusText.length > 0
                text: control.statusText
                font: DTK.fontManager.t7
                // 注：QQuickPalette 无 negativeText 角色，错误色用显式颜色
                color: control.statusError
                    ? (DTK.themeType === ApplicationHelper.DarkType
                        ? Qt.rgba(1, 0.45, 0.45, 1) : Qt.rgba(0.8, 0.2, 0.2, 1))
                    : palette.windowText
                wrapMode: Text.WrapAnywhere
                elide: Text.ElideRight
                // 状态文案截断时悬停显示全文
                Components.ElideTip { anchors.fill: parent }
            }

            Button {
                Layout.fillWidth: true
                Layout.topMargin: 4
                text: qsTr("Install from .dwpkg file…")
                icon.name: "document-open"
                onClicked: fileDialog.open()
            }
        }

        FileDialog {
            id: fileDialog
            title: qsTr("Select a widget package")
            nameFilters: [qsTr("Widget packages") + " (*.dwpkg *.tar.xz)"]
            onAccepted: {
                if (Panel.widgetManager.installFromFile(selectedFile)) {
                    control.showStatus(qsTr("Widget installed"), false)
                } else {
                    control.showStatus(qsTr("Install failed: invalid or unsafe package"), true)
                }
            }
        }

        // 位置服务提示确认框：首次添加声明 requiresLocation 的组件时，
        // 先于网络协议弹窗出现。只有用户做出明确选择才落盘：
        //   允许 → locationConsentGranted=true（宿主 setter 同步 prompted）；
        //   暂不 → locationConsentPrompted=true，本次安装不再重复询问；
        //   Esc/点外部 → 不写任何标记（未作出选择），下次添加仍会询问。
        // 卡片在三条路径上都照常添加并以北京兜底；位置授权只影响自动定位，
        // 不影响设置中搜索/手选城市。卸载脚本会撤销这两个键，重装后重新询问。
        Popup {
            id: locationConsentDialog
            parent: contentCard
            anchors.centerIn: parent
            width: parent.width - 24
            modal: true
            dim: true
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
            padding: 16
            // Popup 默认不抢焦点，显式获取焦点后 Esc 才能命中 closePolicy
            focus: true

            // 刻意不在 onOpened/onClosed 写 locationConsentPrompted：
            // 弹窗只要展示过就算"已询问"会把 Esc/点外部/面板被关闭等
            // "用户并未选择"的路径也永久标记，导致此后不再询问。只有下面
            // 两个按钮的 onClicked 才记录明确选择。

            // 允许/暂不/Esc/点外部都走这里：先记下待添加组件与流程代号，
            // 再于下一事件循环进入网络步骤（或直接添加），确保两个弹窗
            // 不同时出现；期间若发起了新流程或面板已关闭则放弃本次续接。
            onClosed: {
                var widgetId = control.pendingWidgetId
                var token = control.addFlowToken
                if (control.popupVisible && widgetId.length > 0) {
                    Qt.callLater(function() {
                        if (control.addFlowToken !== token
                                || control.pendingWidgetId !== widgetId)
                            return
                        control.continueAdd(widgetId)
                    })
                }
            }

            background: Rectangle {
                radius: DTK.platformTheme.windowRadius
                color: palette.window
                border.width: 1
                border.color: Qt.rgba(0, 0, 0, 0.15)
            }

            contentItem: ColumnLayout {
                width: parent.width
                spacing: 12

                // 默认按钮：Enter 触发"允许"（Esc/点外部仍走 closePolicy）
                Shortcut {
                    sequences: ["Return", "Enter"]
                    enabled: locationConsentDialog.opened
                    onActivated: locationAllowButton.clicked()
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Location Services Notice")
                    font: DTK.fontManager.t5
                    color: palette.windowText
                    wrapMode: Text.Wrap
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("This card can use the Linux system location service (GeoClue) to get your current location and show local weather.")
                    font: DTK.fontManager.t6
                    color: palette.windowText
                    opacity: 0.8
                    wrapMode: Text.Wrap
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("If you decline, the card is still added and uses Beijing as the default city.")
                    font: DTK.fontManager.t6
                    color: palette.windowText
                    opacity: 0.8
                    wrapMode: Text.Wrap
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("Location permission only affects automatic location. You can still search for and select a city in this card's settings.")
                    font: DTK.fontManager.t6
                    color: palette.windowText
                    opacity: 0.8
                    wrapMode: Text.Wrap
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    Layout.bottomMargin: 10

                    Button {
                        // DTK 按钮默认 140 宽，两个会撑出 content 264 的可视区
                        Layout.maximumWidth: 120
                        Layout.preferredWidth: 120
                        text: qsTr("Not Now")
                        onClicked: {
                            // 明确拒绝：记录已询问，本次安装不再反复弹窗。
                            // 卸载脚本会撤销该标记，重装后重新询问。
                            Panel.locationConsentPrompted = true
                            locationConsentDialog.close()
                        }
                    }

                    Item { Layout.fillWidth: true }

                    RecommandButton {
                        id: locationAllowButton
                        Layout.maximumWidth: 120
                        Layout.preferredWidth: 120
                        text: qsTr("Allow")
                        onClicked: {
                            // 明确允许：先记录"已询问"，再记录授权（宿主
                            // setter 也会同步 prompted，显式写入避免依赖实现
                            // 顺序）；实际添加由 onClosed 统一继续，避免重复添加
                            Panel.locationConsentPrompted = true
                            Panel.locationConsentGranted = true
                            locationConsentDialog.close()
                        }
                    }
                }
            }
        }

        // 网络服务提示确认框：首次添加声明 requiresNetwork 的组件时弹出。
        // 同意 → 写 DConfig（全局一次，重启保留）并立即执行本次添加；
        // 不同意/Esc/点击外部 = 不添加、不写配置，可随时再次发起并同意。
        // 使用面板内嵌 Popup 而非独立顶层窗口：Popup 属于添加面板的视觉
        // 层级，盖在添加面板之上；同时避免独立窗口抢焦点导致面板自关闭。
        Popup {
            id: networkConsentDialog
            parent: contentCard
            anchors.centerIn: parent
            width: parent.width - 24
            modal: true
            dim: true
            closePolicy: Popup.CloseOnEscape | Popup.CloseOnPressOutside
            padding: 16
            // Popup 默认不抢焦点，显式获取焦点后 Esc 才能命中 closePolicy
            focus: true

            // Esc/点外部/Decline 等任意关闭路径后清理待添加组件，不残留误添加
            onClosed: control.pendingNetworkWidgetId = ""

            background: Rectangle {
                radius: DTK.platformTheme.windowRadius
                color: palette.window
                border.width: 1
                border.color: Qt.rgba(0, 0, 0, 0.15)
            }

            contentItem: ColumnLayout {
                width: parent.width
                spacing: 12

                // 复用既有标题文案，不新增 qsTr；旧的内嵌实现同样以正文呈现
                Text {
                    Layout.fillWidth: true
                    text: qsTr("Network Services Notice")
                    font: DTK.fontManager.t5
                    color: palette.windowText
                    wrapMode: Text.Wrap
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("This type of card accesses third-party network services through the panel's network proxy to fetch online content. All requests go through the proxy only (https only, no direct connection).")
                    font: DTK.fontManager.t6
                    color: palette.windowText
                    opacity: 0.8
                    wrapMode: Text.Wrap
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("The service is used only to fetch online content. No personal data is uploaded.")
                    font: DTK.fontManager.t6
                    color: palette.windowText
                    opacity: 0.8
                    wrapMode: Text.Wrap
                }

                Text {
                    Layout.fillWidth: true
                    text: qsTr("You can decline: cards that need the network will not be added then. Declining does not change any setting, so you can agree later at any time.")
                    font: DTK.fontManager.t6
                    color: palette.windowText
                    opacity: 0.8
                    wrapMode: Text.Wrap
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.topMargin: 4
                    Layout.bottomMargin: 10

                    Button {
                        // DTK 按钮默认 140 宽，两个会撑出 content 264 的可视区
                        Layout.maximumWidth: 120
                        Layout.preferredWidth: 120
                        text: qsTr("Decline")
                        onClicked: networkConsentDialog.close()
                    }

                    Item { Layout.fillWidth: true }

                    RecommandButton {
                        Layout.maximumWidth: 120
                        Layout.preferredWidth: 120
                        text: qsTr("Agree & Add")
                        onClicked: {
                            // 全局同意一次（DConfig 落盘，重启保留），随后立即添加本次组件
                            Panel.networkConsentGranted = true
                            let pendingId = control.pendingNetworkWidgetId
                            if (pendingId.length > 0
                                    && !Panel.widgetManager.addWidget(pendingId)) {
                                // 与 continueAdd 相同：失败不得静默
                                console.warn("addWidget failed:", pendingId)
                                if (Panel.horizontal)
                                    control.showHorizontalRowsHint()
                            }
                            networkConsentDialog.close()
                        }
                    }
                }
            }
        }
    }
}
