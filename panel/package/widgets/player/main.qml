// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import Qt5Compat.GraphicalEffects
import org.deepin.dtk 1.0
import org.deepin.widgettoolbar 1.0
import "../components" as Components

// 内置小组件：MPRIS 播放控制器（默认 4×2）
// 曲目/封面/播放控制全部来自宿主 MediaPlayer 代理；
// 无媒体时始终显示占位卡片（N/A 封面 + “无歌曲”提示）。
Components.WidgetCard {
    id: root

    widgetConfig: ({})
    property string playerMode: widgetConfig && widgetConfig.playerMode
        ? widgetConfig.playerMode : "auto"
    property string lockedPlayer: widgetConfig && widgetConfig.lockedPlayer
        ? widgetConfig.lockedPlayer : ""
    property bool showCover: widgetConfig && widgetConfig.showCover !== undefined
        ? widgetConfig.showCover : true
    property bool showControls: widgetConfig && widgetConfig.showControls !== undefined
        ? widgetConfig.showControls : true
    transparentBackground: widgetConfig && widgetConfig.transparentBackground === true
    // 取色统一走 ColorUtils Site 入口：整卡唯一 owner 互斥兜底 + 横向空间渐变
    // 采样（背景与居中文字为整卡级元素，x 传卡片中心 width/2；
    // 宽布局右侧文字列由各 Text 按自身 x 采样）
    backgroundColor: Components.ColorUtils.themedOpaqueSiteColor(
        widgetConfig, "dials", "backgroundColor",
        widgetConfig && widgetConfig.backgroundColor, "#00bcd4", "#10535c",
        root.width / 2, root.width)
    textColor: Components.ColorUtils.themedSiteColor(
        widgetConfig, "dials", "textColor",
        widgetConfig && widgetConfig.textColor, "#1a1a1a", "#e8e8e8",
        root.width / 2, root.width)
    // textColor 为整卡唯一流光 owner：居中单块曲名/歌手启用 FlowText 段内彩虹
    readonly property bool textColorIsFlow: Components.ColorUtils.flowSiteIsOwner(
        widgetConfig, "dials", "textColor")
        && Components.ColorUtils.isFlow(widgetConfig && widgetConfig.textColor)

    MediaPlayer {
        id: player
        mode: root.playerMode
        service: root.lockedPlayer
    }

    readonly property bool hasMedia: player.connected
        && player.hasTrack && player.playbackStatus !== "Stopped"
    // 尺寸命名与右键菜单一致：中=2×2，宽=4×2，大=4×4
    readonly property bool large: hostRows >= 4
    readonly property bool wide: hostCols >= 4
    readonly property bool medium: !root.large && !root.wide
    readonly property bool wideCard: root.wide && !root.large
    // 宽布局封面约占内容宽度 2/5，收窄右侧文字列，避免留白过多；
    // 大卡封面 140 给两行曲名/进度/时间留出高度，中卡保持 64 并新增曲目信息
    readonly property int coverSize: root.large ? 140
        : (root.wideCard ? Math.round((root.width - root.margin * 2) * 0.4) : 64)
    readonly property int titlePixelSize: root.large ? 20 : (root.wideCard ? 17 : 13)
    readonly property int artistPixelSize: root.large ? 14 : (root.wideCard ? 13 : 10)
    readonly property int controlSize: root.large ? 40 : (root.wideCard ? 28 : 24)
    readonly property int controlSpacing: root.large ? 24 : (root.wideCard ? 16 : 10)
    readonly property int mediumSpacing: 3
    readonly property int wideSpacing: 6
    readonly property int largeSpacing: 6
    readonly property color hoverFill: DTK.themeType === ApplicationHelper.DarkType
        ? Qt.rgba(1, 1, 1, 0.10) : Qt.rgba(0, 0, 0, 0.08)
    readonly property color pressFill: DTK.themeType === ApplicationHelper.DarkType
        ? Qt.rgba(1, 1, 1, 0.18) : Qt.rgba(0, 0, 0, 0.14)
    // 进度条悬停/按下状态（宿主转发坐标；-1 表示不在进度条上）
    property real progressHoverRatio: -1
    property real progressPressedRatio: -1

    function icon(name) {
        var variant = DTK.themeType === ApplicationHelper.DarkType ? "dark" : "light"
        return "qrc:/widgets/player/icons/" + name + "-" + variant + ".svg"
    }

    // 当前 hover/按下的控制按钮索引（0=上一曲，1=播放/暂停，2=下一曲）；-1 表示不在按钮上。
    // 面板拖放层会拦截小组件内部鼠标事件，按钮交互状态由宿主回调驱动。
    property int hoveredControl: -1
    property int pressedControl: -1

    // 当前可见的控制条（中/宽/大三选一）
    function currentControlsRow() {
        if (root.medium && mediumControls.visible)
            return mediumControls
        if (root.wideCard && wideControls.visible)
            return wideControls
        if (root.large && largeControls.visible)
            return largeControls
        return null
    }

    // 把宿主传入的组件内坐标换算成按钮索引；落在按钮间距外返回 -1
    function controlIndexAt(x, y) {
        var row = root.currentControlsRow()
        if (!row)
            return -1
        var local = row.mapFromItem(root, x, y)
        var cell = root.controlSize + root.controlSpacing
        if (local.x < 0 || local.y < 0
            || local.x >= row.width || local.y >= row.height)
            return -1
        var index = Math.floor(local.x / cell)
        if (index < 0 || index > 2 || local.x % cell >= root.controlSize)
            return -1
        return index
    }

    // 宽布局标题/艺术家/进度按各自元素 x 采样；中/大布局元素居中，直接
    // 用卡片中心解析色 root.textColor
    function textColorAt(cardX) {
        return Components.ColorUtils.themedSiteColor(
            root.widgetConfig, "dials", "textColor",
            root.widgetConfig && root.widgetConfig.textColor,
            "#1a1a1a", "#e8e8e8", cardX, root.width)
    }

    // 当前尺寸下可见的进度组件
    function activeProgress() {
        if (!root.hasMedia)
            return null
        if (root.medium)
            return mediumProgress
        if (root.wideCard)
            return wideProgress
        if (root.large)
            return largeProgress
        return null
    }

    // 宿主坐标 → 进度比例；落在轨道有效命中区外返回 -1
    function progressRatioAt(x, y) {
        var progress = root.activeProgress()
        if (!progress || !progress.visible || progress.lengthMs <= 0)
            return -1
        var track = progress.trackItem
        if (!track || track.width <= 0)
            return -1
        var local = track.mapFromItem(root, x, y)
        if (local.x < 0 || local.x > track.width)
            return -1
        if (local.y < -6 || local.y > track.height + 6)
            return -1
        return Math.max(0, Math.min(1, local.x / track.width))
    }

    // 尺寸切换后旧坐标失效，避免悬停圆点停在上一个布局的位置
    onMediumChanged: root.progressHoverRatio = -1
    onWideCardChanged: root.progressHoverRatio = -1
    onLargeChanged: root.progressHoverRatio = -1

    // 宿主回调：拖放层把按下/悬停/松开/点击转发给交互型小组件
    function handleHostPressed(x, y) {
        var index = root.controlIndexAt(x, y)
        root.pressedControl = index
        // 按钮优先：进度命中区与按钮上缘有少量重叠时，按在按钮上不启动 seek
        root.progressPressedRatio = index >= 0 ? -1 : root.progressRatioAt(x, y)
    }
    function handleHostHover(x, y) {
        var index = root.controlIndexAt(x, y)
        root.hoveredControl = index
        // 控制按钮优先；指针在按钮上时不同时预览进度
        root.progressHoverRatio = index >= 0 ? -1 : root.progressRatioAt(x, y)
        if (root.pressedControl >= 0 && root.hoveredControl < 0)
            root.pressedControl = -1
    }
    function handleHostReleased(x, y) {
        root.pressedControl = -1
        // 宿主取消（坐标为负）时清掉按下进度，避免残留到下一次点击
        if (x < 0 || y < 0)
            root.progressPressedRatio = -1
    }
    function handleHostClick(x, y) {
        // 按下与松开都落在进度条上才 seek；按下控制、松开进度不会误 seek，
        // 按下进度、松开控制也不会误触控制键
        if (root.progressPressedRatio >= 0) {
            var ratio = root.progressRatioAt(x, y)
            if (ratio >= 0 && player.canControl && player.canSeek
                    && player.lengthMs > 0)
                player.seek(Math.round(ratio * player.lengthMs))
            root.progressPressedRatio = -1
            return
        }

        var index = root.controlIndexAt(x, y)
        if (index < 0)
            return
        switch (index) {
        case 0:
            if (player.canGoPrevious)
                player.previous()
            break
        case 1:
            if (player.canControl && (player.canPlay || player.canPause))
                player.playPause()
            break
        case 2:
            if (player.canGoNext)
                player.next()
            break
        }
    }

    // 封面与控制条已拆分为 Components.CoverArt / Components.ControlsBar

    // 无媒体占位：没有播放曲目时始终显示（圆角底块 + N/A 图标）
    Column {
        anchors.centerIn: parent
        spacing: 10
        visible: !root.hasMedia

        Item {
            anchors.horizontalCenter: parent.horizontalCenter
            width: root.large ? 84 : 64
            height: width

            Rectangle {
                anchors.fill: parent
                radius: Math.min(18, width * 0.2)
                color: root.hoverFill
            }

            Image {
                anchors.centerIn: parent
                width: parent.width * 0.66
                height: width
                source: root.icon("na")
                sourceSize.width: width
                sourceSize.height: width
                opacity: 0.75
            }
        }

        Text {
            anchors.horizontalCenter: parent.horizontalCenter
            text: qsTr("No song playing")
            font: DTK.fontManager.t6
            color: root.textColor
            opacity: 0.7
        }
    }

    // 2×2 中：封面 + 紧凑曲名/艺术家 + 进度 + 完整控制三件套
    Column {
        anchors.centerIn: parent
        spacing: root.mediumSpacing
        visible: root.hasMedia && root.medium

        Components.CoverArt {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: root.showCover
            width: root.coverSize
            height: root.coverSize
            artUrl: player.artUrl
            showCover: root.showCover
            iconSource: root.icon("na")
            coverSize: root.coverSize
            placeholderColor: root.hoverFill
        }

        Text {
            width: root.width - root.margin * 2
            text: player.title.length > 0 ? player.title : qsTr("Unknown title")
            font.pixelSize: root.titlePixelSize
            font.weight: Font.DemiBold
            color: root.textColor
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            maximumLineCount: 1
            Components.ElideTip { anchors.fill: parent }
        }

        Text {
            width: root.width - root.margin * 2
            text: player.artist.length > 0 ? player.artist : qsTr("Unknown artist")
            font.pixelSize: root.artistPixelSize
            color: root.textColor
            opacity: 0.65
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            maximumLineCount: 1
            Components.ElideTip { anchors.fill: parent }
        }

        Components.PlaybackProgress {
            id: mediumProgress
            width: root.width - root.margin * 2
            positionMs: player.positionMs
            lengthMs: player.lengthMs
            canSeek: player.canControl && player.canSeek
            hoverRatio: root.progressHoverRatio
            barColor: root.textColor
            barHeight: 3
            fontSize: 10
            showTime: false
        }

        Components.ControlsBar {
            id: mediumControls
            anchors.horizontalCenter: parent.horizontalCenter
            visible: root.showControls
            controlSize: root.controlSize
            controlSpacing: root.controlSpacing
            hoveredControl: root.hoveredControl
            pressedControl: root.pressedControl
            hoverFill: root.hoverFill
            pressFill: root.pressFill
            canGoPrevious: player.canGoPrevious
            canControl: player.canControl
            canPlay: player.canPlay
            canPause: player.canPause
            canGoNext: player.canGoNext
            playing: player.playbackStatus === "Playing"
            prevIcon: root.icon("prev")
            playIcon: root.icon("play")
            pauseIcon: root.icon("pause")
            nextIcon: root.icon("next")
        }
    }

    // 4×2 宽：保持左右布局（封面左，标题/艺术家/控件右上中下）
    RowLayout {
        anchors.fill: parent
        spacing: 12
        visible: root.hasMedia && root.wideCard

        Components.CoverArt {
            visible: root.showCover
            Layout.preferredWidth: root.coverSize
            Layout.preferredHeight: root.coverSize
            Layout.alignment: Qt.AlignVCenter
            artUrl: player.artUrl
            showCover: root.showCover
            iconSource: root.icon("na")
            coverSize: root.coverSize
            placeholderColor: root.hoverFill
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            spacing: root.wideSpacing

            Text {
                Layout.fillWidth: true
                Layout.topMargin: 6
                text: player.title.length > 0 ? player.title : qsTr("Unknown title")
                font.pixelSize: root.titlePixelSize
                font.weight: Font.DemiBold
                // 非居中单块文字：按自身 x（封面列右缘起的文字列中心）采样，
                // 与全卡横向彩虹口径连续（封面隐藏时 parent.x 自动前移）
                color: root.textColorAt(
                    root.margin + parent.x + x + width / 2)
                elide: Text.ElideRight
                maximumLineCount: 1
                wrapMode: Text.Wrap
                lineHeight: 1.15
                // 曲名截断时悬停显示全文
                Components.ElideTip { anchors.fill: parent }
            }

            Text {
                Layout.fillWidth: true
                text: player.artist.length > 0 ? player.artist : qsTr("Unknown artist")
                font.pixelSize: root.artistPixelSize
                color: root.textColorAt(
                    root.margin + parent.x + x + width / 2)
                opacity: 0.65
                elide: Text.ElideRight
                maximumLineCount: 1
                // 艺术家截断时悬停显示全文
                Components.ElideTip { anchors.fill: parent }
            }

            // 弹性空隙：把进度/控件推到卡片底部（信息靠上、控件靠下）
            Item {
                Layout.fillWidth: true
                Layout.fillHeight: true
                Layout.minimumHeight: 0
            }

            Components.PlaybackProgress {
                id: wideProgress
                Layout.fillWidth: true
                positionMs: player.positionMs
                lengthMs: player.lengthMs
                canSeek: player.canControl && player.canSeek
                hoverRatio: root.progressHoverRatio
                barColor: root.textColorAt(
                    root.margin + parent.x + x + width / 2)
                barHeight: 3
                fontSize: 10
                showTime: true
            }

            Components.ControlsBar {
                id: wideControls
                visible: root.showControls
                width: root.controlSize * 3 + root.controlSpacing * 2
                height: root.controlSize
                controlSize: root.controlSize
                controlSpacing: root.controlSpacing
                hoveredControl: root.hoveredControl
                pressedControl: root.pressedControl
                hoverFill: root.hoverFill
                pressFill: root.pressFill
                canGoPrevious: player.canGoPrevious
                canControl: player.canControl
                canPlay: player.canPlay
                canPause: player.canPause
                canGoNext: player.canGoNext
                playing: player.playbackStatus === "Playing"
                prevIcon: root.icon("prev")
                playIcon: root.icon("play")
                pauseIcon: root.icon("pause")
                nextIcon: root.icon("next")
            }
        }
    }

    // 4×4 大：居中上下布局，封面/文字/进度/控件全部水平居中
    Column {
        anchors.centerIn: parent
        spacing: root.largeSpacing
        visible: root.hasMedia && root.large

        Components.CoverArt {
            anchors.horizontalCenter: parent.horizontalCenter
            visible: root.showCover
            width: root.coverSize
            height: root.coverSize
            artUrl: player.artUrl
            showCover: root.showCover
            iconSource: root.icon("na")
            coverSize: root.coverSize
            placeholderColor: root.hoverFill
        }

        // 居中单块主文字：textColor site 为整卡唯一流光 owner 时启用 FlowText
        // 段内彩虹；非 owner 降级为普通 Text（color 走中心 x 的 Site 采样）
        Components.FlowText {
            anchors.horizontalCenter: parent.horizontalCenter
            width: root.width - root.margin * 2
            text: player.title.length > 0 ? player.title : qsTr("Unknown title")
            font.pixelSize: root.titlePixelSize
            font.weight: Font.DemiBold
            color: root.textColor
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            maximumLineCount: 2
            wrapMode: Text.Wrap
            lineHeight: 1.15
            flowGradient: root.textColorIsFlow
            flowBaseColor: Components.ColorUtils.flowBase(
                root.widgetConfig && root.widgetConfig.textColor,
                Components.ColorUtils.dark ? "#e8e8e8" : "#1a1a1a")
            // 相位读取按 owner 门控：非流光路径不注册 flowPhase 依赖（性能红线）
            flowPhaseValue: flowGradient ? Components.ColorUtils.flowPhase : 0
            flowDark: Components.ColorUtils.dark
            // 元素左缘/宽度换算空间相位（内容容器距卡片 margin，元素铺满容器宽），
            // 与全卡 0.6 span 口径连续
            flowOffset: Components.ColorUtils.spaceOffset(root.margin + x, root.width)
            flowSpan: Components.ColorUtils.spaceOffset(width, root.width)
            // 曲名截断时悬停显示全文
            Components.ElideTip { anchors.fill: parent }
        }

        Components.FlowText {
            anchors.horizontalCenter: parent.horizontalCenter
            width: root.width - root.margin * 2
            text: player.artist.length > 0 ? player.artist : qsTr("Unknown artist")
            font.pixelSize: root.artistPixelSize
            color: root.textColor
            opacity: 0.65
            horizontalAlignment: Text.AlignHCenter
            elide: Text.ElideRight
            maximumLineCount: 1
            flowGradient: root.textColorIsFlow
            flowBaseColor: Components.ColorUtils.flowBase(
                root.widgetConfig && root.widgetConfig.textColor,
                Components.ColorUtils.dark ? "#e8e8e8" : "#1a1a1a")
            flowPhaseValue: flowGradient ? Components.ColorUtils.flowPhase : 0
            flowDark: Components.ColorUtils.dark
            flowOffset: Components.ColorUtils.spaceOffset(root.margin + x, root.width)
            flowSpan: Components.ColorUtils.spaceOffset(width, root.width)
            // 艺术家截断时悬停显示全文
            Components.ElideTip { anchors.fill: parent }
        }

        Components.PlaybackProgress {
            id: largeProgress
            width: root.width - root.margin * 2
            positionMs: player.positionMs
            lengthMs: player.lengthMs
            canSeek: player.canControl && player.canSeek
            hoverRatio: root.progressHoverRatio
            barColor: root.textColor
            barHeight: 4
            fontSize: 11
            showTime: true
        }

        Components.ControlsBar {
            id: largeControls
            anchors.horizontalCenter: parent.horizontalCenter
            visible: root.showControls
            width: root.controlSize * 3 + root.controlSpacing * 2
            height: root.controlSize
            controlSize: root.controlSize
            controlSpacing: root.controlSpacing
            hoveredControl: root.hoveredControl
            pressedControl: root.pressedControl
            hoverFill: root.hoverFill
            pressFill: root.pressFill
            canGoPrevious: player.canGoPrevious
            canControl: player.canControl
            canPlay: player.canPlay
            canPause: player.canPause
            canGoNext: player.canGoNext
            playing: player.playbackStatus === "Playing"
            prevIcon: root.icon("prev")
            playIcon: root.icon("play")
            pauseIcon: root.icon("pause")
            nextIcon: root.icon("next")
        }
    }
}
