// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts

// 播放进度条（播放器卡片专用）：轨道 + 已播填充 + 悬停预览 + 已播/总时长。
// 组件本身不创建 MouseArea：宿主拖放层统一转发 hover/click，调用方（player）
// 负责把卡片坐标换算成轨道 x 比例并 seek，避免与拖拽/右键事件抢焦点。
ColumnLayout {
    id: root

    property real positionMs: 0
    property real lengthMs: 0
    property bool canSeek: false
    // 调用方注入的悬停比例（0..1），-1 表示指针不在进度条上
    property real hoverRatio: -1
    property color barColor: "#1a1a1a"
    property int barHeight: 4
    property int fontSize: 11
    property bool showTime: true

    // 供调用方做宿主坐标 → 比例的换算
    readonly property Item trackItem: track

    readonly property real playbackRatio: root.lengthMs > 0
        ? Math.max(0, Math.min(1, root.positionMs / root.lengthMs)) : 0
    // 播放位置每 500ms 跳一次；补间到新值让细条连续爬行。
    // 悬停/点击预览直接使用原始比例，不做补间。
    property real displayRatio: root.playbackRatio
    Behavior on displayRatio {
        NumberAnimation {
            duration: 450
            easing.type: Easing.Linear
        }
    }
    readonly property real ratio: root.hoverRatio >= 0
        ? root.hoverRatio : root.displayRatio
    readonly property real elapsedMs: root.hoverRatio >= 0
        ? root.hoverRatio * root.lengthMs : root.positionMs

    // 直播/未知时长不显示，也不占布局高度
    visible: root.lengthMs > 0
    spacing: 4

    function pad2(value) {
        return value < 10 ? "0" + value : "" + value
    }

    function formatMs(ms) {
        if (!isFinite(ms) || ms < 0)
            ms = 0
        var total = Math.floor(ms / 1000)
        var hours = Math.floor(total / 3600)
        var minutes = Math.floor((total % 3600) / 60)
        var seconds = total % 60
        return hours > 0
            ? hours + ":" + pad2(minutes) + ":" + pad2(seconds)
            : minutes + ":" + pad2(seconds)
    }

    Item {
        Layout.fillWidth: true
        Layout.preferredHeight: root.barHeight + 2

        Rectangle {
            id: track
            anchors.verticalCenter: parent.verticalCenter
            width: parent.width
            height: root.barHeight
            radius: height / 2
            color: Qt.rgba(root.barColor.r, root.barColor.g,
                           root.barColor.b, 0.22)
        }

        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.max(0, track.width * root.ratio)
            height: root.barHeight
            radius: height / 2
            color: root.barColor
        }

        Rectangle {
            visible: root.canSeek && root.hoverRatio >= 0
            width: Math.max(6, root.barHeight + 4)
            height: width
            radius: width / 2
            x: Math.max(0, Math.min(track.width - width,
                                    track.width * root.hoverRatio - width / 2))
            anchors.verticalCenter: parent.verticalCenter
            color: root.barColor
        }
    }

    RowLayout {
        visible: root.showTime
        Layout.fillWidth: true
        spacing: 4

        Text {
            text: root.formatMs(root.elapsedMs)
            font.pixelSize: root.fontSize
            color: root.barColor
            opacity: 0.65
        }

        Item {
            Layout.fillWidth: true
        }

        Text {
            text: root.formatMs(root.lengthMs)
            font.pixelSize: root.fontSize
            color: root.barColor
            opacity: 0.65
        }
    }
}
