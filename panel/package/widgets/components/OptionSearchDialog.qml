// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import org.deepin.dtk 1.0
import org.deepin.ds 1.0
import org.deepin.widgettoolbar 1.0

// 可搜索的 enum 选项弹窗（设置面板内使用）：
// 选项来自 manifest 的 optionsFile（如天气地区列表，450+ 项），输入即过滤；
// 点击立即回写并关闭。以设置面板为基准向左展开（三级形态，与颜色/应用
// 选择弹窗一致），不覆盖设置面板本身。
PanelPopup {
    id: root

    // 父弹窗窗口（transientParent），由宿主注入
    property var hostPopupWindow: null
    // 父弹窗高度（popupY 垂直居中的基准），由宿主注入
    property int hostHeight: 520
    // 待过滤的完整选项列表（与 WidgetHost.settingOption 同源）
    property var options: []
    // 当前设置的稳定 value，用于高亮
    property string currentValue: ""

    signal optionSelected(string value)

    width: 380
    height: 480
    popupWindow: optionSearchWindow
    popupX: -root.width - 8
    popupY: Math.max(0, (root.hostHeight - root.height) / 2)
    windowTitle: "dde-shell/widgettoolbar-option-search"

    property PanelPopupWindow optionSearchWindow: PanelPopupWindow {
        id: optionSearchWindow
        transientParent: root.hostPopupWindow
    }

    readonly property string pattern: searchField.text
    readonly property bool patternValid: SettingsSearch.isValidPattern(root.pattern)
    // 非法正则返回空列表（同时显示错误提示），绝不把异常模式交给每个
    // delegate 反复编译。
    readonly property var filtered: root.patternValid
        ? SettingsSearch.filter(root.options, root.pattern) : []

    function openFor(value) {
        root.currentValue = value === undefined ? "" : String(value)
        searchField.text = ""
        var target = -1
        for (var i = 0; i < root.filtered.length; i++) {
            if (String(root.filtered[i].value) === root.currentValue) {
                target = i
                break
            }
        }
        listView.currentIndex = target
        root.open()
        if (target >= 0)
            listView.positionViewAtIndex(target, ListView.Center)
    }

    function currentItem() {
        var index = listView.currentIndex
        if (index < 0 || index >= root.filtered.length)
            index = 0
        return index < root.filtered.length ? root.filtered[index] : null
    }

    onPopupVisibleChanged: {
        if (popupVisible) {
            searchField.forceActiveFocus()
        } else {
            searchField.text = ""
        }
    }

    Item {
        anchors.fill: parent

        // PanelPopup 的默认属性只接受可见 Item；快捷键放在包裹 Item 内，
        // 保证 Esc 与 Enter 在任何焦点位置都按预期工作。
        Shortcut {
            sequence: "Escape"
            onActivated: root.close()
        }

        ColumnLayout {
            anchors.fill: parent
            anchors.margins: 12
            spacing: 8

            Text {
                Layout.fillWidth: true
                text: qsTr("Search options")
                font: DTK.fontManager.t5
                color: palette.windowText
                elide: Text.ElideRight
            }

            TextField {
                id: searchField
                Layout.fillWidth: true
                placeholderText: qsTr("Type to search")
                selectByMouse: true
                // 输入即过滤（filtered 绑定本字段）；回车选中当前/首项，
                // 键盘用户不必摸鼠标。
                onAccepted: {
                    var item = root.currentItem()
                    if (item) {
                        root.optionSelected(String(item.value))
                        root.close()
                    }
                }
            }

            Text {
                Layout.fillWidth: true
                visible: root.pattern.length > 0 && !root.patternValid
                text: qsTr("Invalid search pattern")
                color: "#e64545"
                elide: Text.ElideRight
            }

            ListView {
                id: listView
                Layout.fillWidth: true
                Layout.fillHeight: true
                clip: true
                spacing: 2
                model: root.filtered
                ScrollBar.vertical: ScrollBar {}

                delegate: ItemDelegate {
                    id: optionDelegate
                    required property var modelData
                    required property int index

                    width: ListView.view.width
                    text: modelData.label ? String(modelData.label) : String(modelData.value)
                    highlighted: String(modelData.value) === root.currentValue
                    onClicked: {
                        root.optionSelected(String(modelData.value))
                        root.close()
                    }

                    ToolTip.visible: hovered
                    ToolTip.text: text
                }
            }

            Text {
                Layout.fillWidth: true
                Layout.topMargin: 4
                horizontalAlignment: Text.AlignHCenter
                visible: listView.count === 0
                text: root.patternValid ? qsTr("No matching options")
                                        : qsTr("Fix the search pattern to see options")
                color: palette.placeholderText
                elide: Text.ElideRight
            }
        }
    }
}
