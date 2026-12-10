// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import org.deepin.dtk 1.0

// 天气小组件「当前天气」区块。
//
// 中/宽/大三种规格共用本组件，按 mode 切换排布：
//   compact（中号 2×2，以及宽版 4×2 左栏）：地区、图标+温度、天气、
//           体感/湿度、更新时间；
//   large  （大 4×4 上半部，高度=卡片内容区的一半）：图标+温度+天气、
//           地区、体感/湿度/风速、日出/日落（仅高度充足时）、更新时间。
//           内容块在上下两个自动伸缩的留白之间垂直居中，底部再留 6px，
//           保证更新文字不会贴到上下半区的分隔线上。
//
// 组件只负责渲染，不读宿主单例、不做翻译：所有文案（含单位、标签）由
// main.qml 通过属性传入（main.qml 是唯一允许 qsTr 的文件），颜色/主题同样
// 由外部注入，保证深浅色主题下对比度可读。
Item {
    id: root

    property string mode: "compact"

    property string iconSource: ""
    property string placeText: ""
    property string tempText: ""
    property string conditionText: ""

    property string feelsLabel: ""
    property string feelsText: ""
    property string humidityLabel: ""
    property string humidityText: ""
    property string windLabel: ""
    property string windText: ""
    property string sunriseLabel: ""
    property string sunriseText: ""
    property string sunsetLabel: ""
    property string sunsetText: ""

    property string updatedText: ""
    // 更新失败/过期时的提示（含错误分类与重试提示），空串表示不展示
    property string noticeText: ""

    property color textColor: "#1a1a1a"
    property color secondaryTextColor: "#5a5a5a"
    property color noticeColor: "#b45309"

    readonly property bool compact: mode === "compact"
    readonly property bool large: mode === "large"
    // 大号上下对半后上半部只剩 140-180px。窄于此的实例（300/320/340，
    // 高度 140/150/160）收紧图标、温度与行距；380（180）仍保留舒展排布。
    readonly property bool largeCompact: large && height < 176
    // 三规格“稍展”：中号图标/温度 52px、行距 5；大号紧凑档图标 40px、
    // 温度 36px、行距 3，舒展档图标 48px、温度 44px、行距 4。
    // WidgetCard 自带 10px 内边距，这里只调内容排布，不改卡片边距。
    readonly property int iconSize: compact ? 52 : (largeCompact ? 40 : 48)
    readonly property int temperaturePixelSize: compact ? 52 : (largeCompact ? 36 : 44)
    readonly property int contentSpacing: compact ? 5 : (largeCompact ? 3 : 4)

    // —— 中号 / 宽版左栏：仅当前天气 ——
    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 2
        visible: root.compact
        spacing: 4

        Text {
            Layout.fillWidth: true
            text: root.placeText
            color: root.secondaryTextColor
            font: DTK.fontManager.t7
            elide: Text.ElideRight
            maximumLineCount: 1
            textFormat: Text.PlainText
        }

        RowLayout {
            Layout.fillWidth: true
            Layout.fillHeight: false
            spacing: 10

            Image {
                source: root.iconSource
                Layout.preferredWidth: root.iconSize
                Layout.preferredHeight: root.iconSize
                sourceSize: Qt.size(root.iconSize, root.iconSize)
                fillMode: Image.PreserveAspectFit
                smooth: true
                Accessible.ignored: true
            }

            Text {
                Layout.fillWidth: true
                Layout.preferredHeight: root.temperaturePixelSize + 6
                text: root.tempText
                color: root.textColor
                font.pixelSize: root.temperaturePixelSize
                font.weight: Font.Light
                fontSizeMode: Text.Fit
                minimumPixelSize: 22
                horizontalAlignment: Text.AlignLeft
                verticalAlignment: Text.AlignVCenter
                elide: Text.ElideRight
                maximumLineCount: 1
                textFormat: Text.PlainText
            }
        }

        Text {
            Layout.fillWidth: true
            text: root.conditionText
            color: root.textColor
            font: DTK.fontManager.t6
            elide: Text.ElideRight
            maximumLineCount: 1
            textFormat: Text.PlainText
        }

        // 紧凑排布里「体感 + 湿度」整行在 13px 下（英文）约 169px，而宽版左栏
        // 内宽只有 116-136px，折成 2 行会把湿度行挤出卡片底部。拆成两个 Text：
        // 体感恒显示，湿度仅在两段隐式宽度之和放得下时显示，任何语言都不会
        // 出现被裁掉的半行文字。判断放在 humidity.visible 上而非 Text.text 上，
        // 避免 Text.text 依赖 TextMetrics（字体解析期间 advanceWidth 会变化，
        // 曾触发 "Binding loop detected for property text"）。
        RowLayout {
            Layout.fillWidth: true
            spacing: 0

            Text {
                id: compactFeelsText
                // 湿度可见时按隐式宽度紧排（两段文本首尾相接），只有湿度被
                // 隐藏时才占满整行以便省略号截断体感本身。
                Layout.fillWidth: !compactHumidityText.visible
                text: root.feelsLabel + "\u00a0" + root.feelsText
                color: root.secondaryTextColor
                font: DTK.fontManager.t7
                elide: Text.ElideRight
                maximumLineCount: 1
                textFormat: Text.PlainText
            }

            Text {
                id: compactHumidityText
                // 两个前导空格保持与原单行文本一致的「体感  湿度」间距。
                visible: compactFeelsText.implicitWidth + implicitWidth <= root.width - 4
                text: "  " + root.humidityLabel + "\u00a0" + root.humidityText
                color: root.secondaryTextColor
                font: DTK.fontManager.t7
                elide: Text.ElideRight
                maximumLineCount: 1
                textFormat: Text.PlainText
            }
        }

        Item {
            Layout.fillHeight: true
        }

        Text {
            Layout.fillWidth: true
            // 中号 160px 高时内容区仅 140px，放不下“更新时间”这行；宁可不显示，
            // 也不要让半行文字被裁在卡片底边。更高的实例仍会显示。
            visible: text.length > 0 && (!root.compact || root.height >= 148)
            text: root.noticeText.length > 0 ? root.noticeText : root.updatedText
            color: root.noticeText.length > 0 ? root.noticeColor : root.secondaryTextColor
            font: DTK.fontManager.t8
            elide: Text.ElideRight
            maximumLineCount: 1
            textFormat: Text.PlainText
        }
    }

    // —— 大号上半部：当前天气摘要 ——
    ColumnLayout {
        anchors.fill: parent
        // 上下对半后更新文字必须离分隔线 ≥6px；下半区从分隔线开始。
        anchors.bottomMargin: root.large ? 6 : 0
        visible: !root.compact
        spacing: root.contentSpacing

        Item {
            Layout.fillHeight: true
        }

        RowLayout {
            Layout.fillWidth: true
            spacing: 12

            Image {
                source: root.iconSource
                Layout.preferredWidth: root.iconSize
                Layout.preferredHeight: root.iconSize
                sourceSize: Qt.size(root.iconSize, root.iconSize)
                fillMode: Image.PreserveAspectFit
                smooth: true
                Accessible.ignored: true
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 0

                Text {
                    Layout.fillWidth: true
                    // 行高只比字号大 4px，让大号上半部在 140px 内也排得下；
                    // 温度是数字短文本，用 FixedSize 保持设计字号，不因高度收缩。
                    Layout.preferredHeight: root.temperaturePixelSize + 4
                    text: root.tempText
                    color: root.textColor
                    font.pixelSize: root.temperaturePixelSize
                    font.weight: Font.Light
                    fontSizeMode: Text.FixedSize
                    horizontalAlignment: Text.AlignLeft
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    textFormat: Text.PlainText
                }

                Text {
                    Layout.fillWidth: true
                    text: root.conditionText
                    color: root.textColor
                    font: DTK.fontManager.t6
                    elide: Text.ElideRight
                    maximumLineCount: 1
                    textFormat: Text.PlainText
                }
            }
        }

        Text {
            Layout.fillWidth: true
            text: root.placeText
            color: root.secondaryTextColor
            font: DTK.fontManager.t7
            elide: Text.ElideRight
            maximumLineCount: 1
            textFormat: Text.PlainText
        }

        Text {
            Layout.fillWidth: true
            // 英文整行（体感 · 湿度 · 风速）13px 下约 284px；300 号卡内宽
            // 只有 280px，此档退到 12px，避免行尾省略号或溢出。
            text: root.feelsLabel + " " + root.feelsText + " · "
                  + root.humidityLabel + " " + root.humidityText
                  + " · " + root.windLabel + " " + root.windText
            color: root.secondaryTextColor
            font: root.width < 300 ? DTK.fontManager.t8 : DTK.fontManager.t7
            elide: Text.ElideRight
            maximumLineCount: 1
            textFormat: Text.PlainText
        }

        Text {
            Layout.fillWidth: true
            // 日出日落多占一行 19px：只有 380（上半部 180px）放得下；
            // 300/320/340 隐藏整行，而不是让更新时间压到分隔线上。
            visible: root.large && !root.largeCompact
                     && (root.sunriseText.length > 0 || root.sunsetText.length > 0)
            text: root.sunriseLabel + " " + root.sunriseText + "  ·  "
                  + root.sunsetLabel + " " + root.sunsetText
            color: root.secondaryTextColor
            font: DTK.fontManager.t7
            elide: Text.ElideRight
            maximumLineCount: 1
            textFormat: Text.PlainText
        }

        Text {
            Layout.fillWidth: true
            visible: text.length > 0
            text: root.noticeText.length > 0 ? root.noticeText : root.updatedText
            color: root.noticeText.length > 0 ? root.noticeColor : root.secondaryTextColor
            font: DTK.fontManager.t8
            elide: Text.ElideRight
            maximumLineCount: 1
            textFormat: Text.PlainText
        }

        Item {
            Layout.fillHeight: true
        }
    }
}
