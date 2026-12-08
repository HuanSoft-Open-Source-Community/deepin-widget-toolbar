// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import Qt5Compat.GraphicalEffects

// 圆角封面容器（播放器小组件拆分）：真实封面与 N/A 回退共用。
// 由调用方注入 artUrl/showCover/iconSource/coverSize/placeholderColor。
Item {
    id: root

    property string artUrl: ""
    property bool showCover: true
    // 无封面占位图标源
    property string iconSource: ""
    property int coverSize: 64
    // 无封面/加载中/失败时的圆角底块颜色（由卡片注入主题相关的轻叠层）
    property color placeholderColor: "transparent"

    property bool coverFailed: false
    readonly property real coverRadius: Math.max(6, Math.min(12, root.coverSize * 0.08))
    readonly property bool loading: coverImage.status === Image.Loading
        || coverImage.status === Image.Null

    // 占位底块：无封面/加载中/失败时给 N/A 一个可读的底；封面淡入期间
    // 继续垫在下面，避免"图标已隐藏、封面还没亮"的空白帧
    Rectangle {
        anchors.fill: parent
        radius: root.coverRadius
        visible: root.showCover
            && (fallbackCover.visible || coverImage.opacity < 0.99)
        color: root.placeholderColor
    }

    Image {
        id: coverImage
        anchors.fill: parent
        // source 只跟随 artUrl；coverFailed 只控制占位图标显示，
        // 避免 source 依赖 coverFailed 又在其变化时复位造成绑定循环。
        source: root.showCover ? root.artUrl : ""
        fillMode: Image.PreserveAspectCrop
        smooth: true
        visible: root.showCover && !root.coverFailed
        // 仅 Ready 时淡入；加载中保持透明，由占位块/N/A 覆盖
        opacity: (root.artUrl.length > 0 && !root.coverFailed
                  && coverImage.status === Image.Ready) ? 1 : 0
        Behavior on opacity {
            NumberAnimation { duration: 200; easing.type: Easing.OutCubic }
        }
        // 仅在有真实封面且未失败时启用圆角遮罩图层，避免无谓离屏 FBO
        layer.enabled: root.showCover && root.artUrl.length > 0 && !root.coverFailed
        layer.smooth: true
        layer.effect: OpacityMask {
            maskSource: Rectangle {
                width: coverImage.width
                height: coverImage.height
                radius: Math.max(6, Math.min(12, width * 0.08))
            }
        }
        onStatusChanged: {
            if (status === Image.Error)
                root.coverFailed = true
        }
        onSourceChanged: root.coverFailed = false
    }

    Image {
        id: fallbackCover
        anchors.centerIn: parent
        width: root.coverSize * 0.56
        height: root.coverSize * 0.56
        source: root.iconSource
        sourceSize.width: root.coverSize * 0.56
        sourceSize.height: root.coverSize * 0.56
        visible: !root.showCover || root.artUrl.length === 0
                 || root.coverFailed || root.loading
        opacity: 0.55
    }
}
