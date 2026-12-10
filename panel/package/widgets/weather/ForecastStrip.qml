// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import org.deepin.dtk 1.0

// 天气小组件「逐日横条」。
//
// 两种用法：
//   - 大号 4×4 下半部：7 列等宽铺满，今天用强调色底/描边胶囊高亮；
//   - 宽版 4×2 右栏：只传前 3 日，roomy=true 放大图标与温度字号，
//     让 3 列在较窄的右栏里仍显得舒展、不拥挤。
//
// 每列自上而下为「星期 / 日期 / 图标 / 最高温 / 最低温 / 降水概率」，
// 列间距与内边距随可用宽度与 roomy 分档。纯展示组件：逐日文案/图标都由
// main.qml 预处理成 model 数组传入（含翻译后的文字），本文件不做翻译、
// 不读宿主单例。
Item {
    id: root

    // 每项：{ dayText, dateText, iconSource, highText, lowText, precipText,
    //         accessibleText, today }
    property var model: []
    property int todayIndex: -1

    property color textColor: "#1a1a1a"
    property color secondaryTextColor: "#5a5a5a"
    property color accentColor: "#0081ff"
    property color precipColor: "#3d9bff"
    // 宽版右栏的 3 日横排：列少、可用高度充足，放大图标与温度字号。
    property bool roomy: false

    readonly property int dayCount: root.model
        ? Math.min(root.model.length, root.roomy ? 3 : 7) : 0

    // 面板内容宽固定 360（4×2 卡片内宽 340），这里再按实际宽度分档：
    // 窄于 320 时收紧图标与字号，避免 7 列在异常窄卡里互相挤压。
    readonly property bool narrow: !root.roomy && root.width < 320
    // 宽版右栏只有约 140px 高，3 列放大后放不下降水行；roomy 档到 152px
    // 才显示降水，否则整行隐藏（而不是被卡底裁掉）。大号下半部最小 140px，
    // 降水行可以保住，132px 以下才隐藏。
    readonly property bool showPrecip: root.roomy ? root.height >= 152
                                                  : root.height >= 132
    readonly property font dayFont: root.narrow || (root.roomy && root.width < 150)
                                    ? DTK.fontManager.t8 : DTK.fontManager.t7
    readonly property font tempFont: root.roomy ? DTK.fontManager.t6 : root.dayFont
    readonly property font subFont: root.roomy ? root.dayFont : DTK.fontManager.t8
    readonly property int iconSize: root.roomy ? (root.width < 150 ? 28 : 30)
                                               : (root.narrow ? 22 : 26)
    // 大号 7 列要放得下英文 "Today"（13px 宽 38.6px）：300-340 的列距收到 0，
    // 让每列拿到 40-46px，文字不再被省略成 "Tod…"，今日胶囊也不贴字。
    readonly property int columnSpacing: root.roomy ? (root.width < 150 ? 6 : 10) : 0
    readonly property int lineSpacing: root.roomy ? 4 : (root.narrow ? 3 : 4)
    readonly property int sidePadding: root.roomy ? (root.width < 150 ? 1 : 2) : 1
    // 上下不设额外内边距：ColumnLayout 首尾各有一个 fillHeight 留白，
    // 只有内容总高小于可用高度时它们才会把内容真正推到垂直居中。
    readonly property int verticalPadding: 0

    // 今日胶囊底色控制到 0.10：既保留强调色的暖调，又让胶囊内的次级
    // 正文/降水概率维持 ≥4.5:1 对比度（0.13 会把亮色次级正文压到 4.3:1）。
    readonly property color todayBackground: Qt.rgba(root.accentColor.r,
                                                     root.accentColor.g,
                                                     root.accentColor.b, 0.10)
    readonly property color todayBorder: Qt.rgba(root.accentColor.r,
                                                 root.accentColor.g,
                                                 root.accentColor.b, 0.45)

    RowLayout {
        anchors.fill: parent
        spacing: root.columnSpacing

        Repeater {
            model: root.dayCount

            Item {
                id: dayColumn

                required property int index
                readonly property var dayData: root.model[index]
                readonly property bool isToday: dayColumn.index === root.todayIndex

                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumWidth: 0
                Layout.preferredWidth: 1

                // 今日列：铺满整列高度的圆角胶囊，底/描边都用强调色，
                // 只做视觉强调，不改变其它列的等分宽度。
                Rectangle {
                    anchors.fill: parent
                    // 大号 7 列很窄：横向不在胶囊内再收 1px，把这点宽度留给文字，
                    // 避免 "Today" 紧贴描边；纵向保留 1px 与分隔线错开。
                    anchors.topMargin: 1
                    anchors.bottomMargin: 1
                    anchors.leftMargin: root.roomy ? 1 : 0
                    anchors.rightMargin: root.roomy ? 1 : 0
                    visible: dayColumn.isToday
                    radius: 10
                    color: root.todayBackground
                    border.width: 1
                    border.color: root.todayBorder
                    Accessible.ignored: true
                }

                ColumnLayout {
                    anchors.fill: parent
                    anchors.topMargin: root.verticalPadding
                    anchors.bottomMargin: root.verticalPadding
                    anchors.leftMargin: root.sidePadding
                    anchors.rightMargin: root.sidePadding
                    spacing: root.lineSpacing

                    Item {
                        Layout.fillHeight: true
                    }

                    Text {
                        Layout.fillWidth: true
                        text: dayColumn.dayData ? dayColumn.dayData.dayText : ""
                        color: dayColumn.isToday ? root.accentColor : root.textColor
                        font.family: root.dayFont.family
                        font.pixelSize: root.dayFont.pixelSize
                        font.weight: dayColumn.isToday ? Font.DemiBold : Font.Medium
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        maximumLineCount: 1
                        textFormat: Text.PlainText
                    }

                    Text {
                        Layout.fillWidth: true
                        text: dayColumn.dayData ? dayColumn.dayData.dateText : ""
                        color: root.secondaryTextColor
                        font.family: root.subFont.family
                        font.pixelSize: root.subFont.pixelSize
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        maximumLineCount: 1
                        textFormat: Text.PlainText
                    }

                    Image {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: 1
                        Layout.bottomMargin: 1
                        Layout.preferredWidth: root.iconSize
                        Layout.preferredHeight: root.iconSize
                        Layout.minimumWidth: 0
                        Layout.maximumWidth: root.iconSize
                        source: dayColumn.dayData ? dayColumn.dayData.iconSource : ""
                        sourceSize: Qt.size(root.iconSize, root.iconSize)
                        fillMode: Image.PreserveAspectFit
                        smooth: true
                        Accessible.ignored: true
                    }

                    Text {
                        Layout.fillWidth: true
                        text: dayColumn.dayData ? dayColumn.dayData.highText : ""
                        color: dayColumn.isToday ? root.accentColor : root.textColor
                        font.family: root.tempFont.family
                        font.pixelSize: root.tempFont.pixelSize
                        font.weight: dayColumn.isToday ? Font.DemiBold : Font.Medium
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        maximumLineCount: 1
                        textFormat: Text.PlainText
                    }

                    Text {
                        Layout.fillWidth: true
                        text: dayColumn.dayData ? dayColumn.dayData.lowText : ""
                        color: root.secondaryTextColor
                        font.family: root.subFont.family
                        font.pixelSize: root.subFont.pixelSize
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        maximumLineCount: 1
                        textFormat: Text.PlainText
                    }

                    Text {
                        Layout.fillWidth: true
                        visible: root.showPrecip && text.length > 0
                        text: dayColumn.dayData ? dayColumn.dayData.precipText : ""
                        color: root.precipColor
                        font.family: root.subFont.family
                        font.pixelSize: root.subFont.pixelSize
                        horizontalAlignment: Text.AlignHCenter
                        elide: Text.ElideRight
                        maximumLineCount: 1
                        textFormat: Text.PlainText
                    }

                    Item {
                        Layout.fillHeight: true
                    }
                }
            }
        }
    }
}
