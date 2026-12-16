// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import org.deepin.dtk 1.0
import org.deepin.ds 1.0
import org.deepin.widgettoolbar 1.0
import "../components" as Components

// 内置小组件：系统资源监视（默认 2×2）
// CPU / 内存 / 磁盘 IO / GPU / NPU 数据来自宿主单例 SystemInfo。
// 中号（2×2）固定单列；宽（4×2）与大（4×4）支持双列（默认启用）。
// 所有尺寸都可展示全部已启用指标，单列时压缩行距/行高避免超出格子。
// 图表样式由 manifest 设置项 chartStyle 切换：bar（默认横向进度条，轻量
// Rectangle 渲染）/ blocks（分段方块）/ ring（环形仪表，Canvas 绘制）/
// gauge（半环仪表，Canvas）/ dots（圆形 LED 点阵）/ ticks（刻度标尺，Canvas）/
// liquid（圆角胶囊静态双层波浪液面，Canvas，无动画）/ line（折线趋势图，
// Canvas，仅该样式运行历史采样 Timer）；避免 DTK ProgressBar 的动画和图层开销。
Components.WidgetCard {
    id: root

    instanceId: ""
    hostCols: 2
    hostRows: 2
    widgetConfig: ({})
    property bool showCpu: widgetConfig && widgetConfig.showCpu !== undefined
        ? widgetConfig.showCpu : true
    property bool showMem: widgetConfig && widgetConfig.showMem !== undefined
        ? widgetConfig.showMem : true
    property bool showDisk: widgetConfig && widgetConfig.showDisk !== undefined
        ? widgetConfig.showDisk : true
    property bool showGpu: widgetConfig && widgetConfig.showGpu !== undefined
        ? widgetConfig.showGpu : true
    property bool showNpu: widgetConfig && widgetConfig.showNpu !== undefined
        ? widgetConfig.showNpu : true
    property int refreshInterval: widgetConfig && widgetConfig.refreshInterval
        ? Math.max(1000, Number(widgetConfig.refreshInterval)) : 5000
    transparentBackground: widgetConfig && widgetConfig.transparentBackground === true
    // 取色统一走 ColorUtils Site 入口：整卡唯一 owner 互斥兜底 + 横向空间
    // 渐变采样（背景/标题/空态提示为整卡级元素，x 传卡片中心 width/2）
    backgroundColor: Components.ColorUtils.themedOpaqueSiteColor(
        widgetConfig, "dials", "backgroundColor",
        widgetConfig && widgetConfig.backgroundColor, "#ff8b5cf6", "#ff3a2f56",
        root.width / 2, root.width)
    // 透明模式（实例透明开关或面板级卡片透明模式）下文字切主题自适应色，
    // 与 clock/calendar/todo/worldtime 保持一致；该分支不接入流光采样。
    // 指标行内标签/数值/进度条色不在此处取值，由 MetricBar 按各行自身 x 采样。
    textColor: root.effectiveTransparent
        ? root.themeTextColor
        : Components.ColorUtils.resolveSiteColor(
            widgetConfig, "dials", "textColor",
            widgetConfig && widgetConfig.textColor, "#ffffff",
            root.width / 2, root.width)
    property color titleTextColor: root.effectiveTransparent
        ? root.themeTextColor
        : Components.ColorUtils.resolveSiteColor(
            widgetConfig, "dials", "titleTextColor",
            widgetConfig && widgetConfig.titleTextColor, "#ffffff",
            root.width / 2, root.width)

    // 双列对宽（4×2）与大（4×4）生效；中号（2×2）固定单列。
    property bool dualColumn: hostCols >= 4
        && (widgetConfig && widgetConfig.dualColumn !== undefined
            ? widgetConfig.dualColumn : true)
    // 图表样式（manifest 设置项 chartStyle）：
    // 缺失/未知值一律回退 bar，保证旧配置与损坏配置的显示稳定。
    readonly property string chartStyle: {
        var style = widgetConfig && widgetConfig.chartStyle !== undefined
            ? String(widgetConfig.chartStyle) : "bar"
        switch (style) {
        case "blocks":
        case "ring":
        case "gauge":
        case "dots":
        case "ticks":
        case "liquid":
        case "line":
            return style
        }
        return "bar"
    }
    property bool panelVisible: Panel.visible
    property bool monitoringPending: false
    property var metrics: []

    property int metricLabelWidth: 44
    property int metricValueWidth: 42
    property int metricSpacing: dualColumn ? 6 : (root.metrics.length > 4 ? 4 : 8)
    property int barHeight: 6

    // ── line 样式：按指标维护的历史缓冲与采样 Timer ──────────────────────
    // 每个指标一条容量 32 的环形历史（keyBy metricId，oldest→newest），仅在
    // 卡片可见、面板可见、样式为 line 且存在指标时由唯一的 widget 级 Timer
    // 按 refreshInterval 采样追加；切离 line、指标列表变化或刷新间隔变化时
    // 清空历史并停止/重建定时器。其余样式不启动该 Timer、无周期重绘。
    readonly property int lineHistoryCapacity: 32
    readonly property real lineEmaAlpha: 0.35
    property var lineHistory: ({})
    property string lineMetricSignature: ""
    property bool lineTimerReady: false
    readonly property bool lineSamplingActive: root.visible && root.panelVisible
        && root.chartStyle === "line" && root.metrics.length > 0

    // 安全截断到 0..1：NaN/负数/-Infinity 归 0，Infinity/>1 归 1
    function clampUnit(value) {
        var v = Number(value)
        if (isNaN(v) || v <= 0)
            return 0
        return v >= 1 ? 1 : v
    }

    function clearLineHistory() {
        var history = root.lineHistory
        if (!history || typeof history !== "object") {
            root.lineHistory = ({})
            return
        }
        var hasSamples = false
        for (var key in history) {
            hasSamples = true
            break
        }
        if (hasSamples)
            root.lineHistory = ({})
    }

    function metricIdsSignature() {
        return root.monitoredMetricIds().join(",")
    }

    function applyLineTimer(rebuild) {
        if (!root.lineTimerReady)
            return
        // 直接按当前属性判定：change 信号处理器执行时只读绑定 lineSamplingActive
        // 可能尚未重算，不能依赖它决定启停，否则可能漏启动/漏停止。
        var active = root.visible && root.panelVisible
            && root.chartStyle === "line" && root.metrics.length > 0
        if (!active) {
            if (lineSampleTimer.running)
                lineSampleTimer.stop()
            return
        }
        if (rebuild) {
            lineSampleTimer.stop()
            lineSampleTimer.interval = root.refreshInterval
            lineSampleTimer.start()
        } else if (!lineSampleTimer.running) {
            lineSampleTimer.interval = root.refreshInterval
            lineSampleTimer.start()
        }
    }

    function handleLineMetricsChanged() {
        var signature = root.metricIdsSignature()
        if (signature === root.lineMetricSignature)
            return
        root.lineMetricSignature = signature
        root.clearLineHistory()
        root.applyLineTimer(true)
    }

    // 采样：对每个当前指标取 clampedUsage，先做 EMA 平滑（首样本保持原值，
    // α=0.35，输出 clamp 0..1）再追加到容量 32 的环形历史（最旧样本移出）。
    function sampleLineMetrics() {
        if (!root.visible || !root.panelVisible
                || root.chartStyle !== "line" || root.metrics.length === 0)
            return
        var history = root.lineHistory && typeof root.lineHistory === "object"
            ? root.lineHistory : ({})
        var next = {}
        for (var i = 0; i < root.metrics.length; ++i) {
            var metricId = root.metrics[i].id
            var previous = history[metricId]
            var samples = []
            if (previous && previous.length > 0) {
                var keep = Math.max(0, root.lineHistoryCapacity - 1)
                var start = Math.max(0, previous.length - keep)
                for (var j = start; j < previous.length; ++j)
                    samples.push(previous[j])
            }
            var raw = root.clampUnit(root.metricUsage(metricId))
            var smoothed = raw
            if (samples.length > 0) {
                var last = samples[samples.length - 1]
                smoothed = last + (raw - last) * root.lineEmaAlpha
            }
            samples.push(root.clampUnit(smoothed))
            next[metricId] = samples
        }
        root.lineHistory = next
    }

    // 唯一的折线采样 Timer：running 默认 false，仅 line 样式且卡片/面板可见、
    // 存在指标时由 applyLineTimer 启动；不做即时采样，首个数据点等待一个刷新间隔。
    Timer {
        id: lineSampleTimer
        interval: root.refreshInterval
        repeat: true
        running: false
        onTriggered: root.sampleLineMetrics()
    }

    onChartStyleChanged: {
        root.clearLineHistory()
        root.applyLineTimer(true)
    }
    // lineSamplingActive 的任一条件变化最终都落到这里兜底启停；重建类变化
    // （样式/指标列表/刷新间隔）由各自的变更处理器负责清历史并重建。
    onLineSamplingActiveChanged: root.applyLineTimer(false)
    onMetricsChanged: root.handleLineMetricsChanged()
    onRefreshIntervalChanged: {
        root.clearLineHistory()
        root.applyLineTimer(true)
    }

    function metricDescriptors() {
        return [
            { "id": "cpu", "label": qsTr("CPU") },
            { "id": "mem", "label": qsTr("MEM") },
            { "id": "disk", "label": qsTr("DISK") },
            { "id": "gpu", "label": qsTr("GPU") },
            { "id": "npu", "label": qsTr("NPU") }
        ]
    }

    function metricEnabled(metricId) {
        switch (metricId) {
            case "cpu": return root.showCpu
            case "mem": return root.showMem
            case "disk": return root.showDisk
            case "gpu": return root.showGpu
            case "npu": return root.showNpu
        }
        return false
    }

    function metricAvailable(metricId) {
        if (metricId === "gpu")
            return SystemInfo.gpuAvailable
        if (metricId === "npu")
            return SystemInfo.npuAvailable
        return true
    }

    function metricUsage(metricId) {
        switch (metricId) {
            case "cpu": return SystemInfo.cpuUsage
            case "mem": return SystemInfo.memUsedPercent
            case "disk": return SystemInfo.diskBusyPercent
            case "gpu": return SystemInfo.gpuAvailable ? SystemInfo.gpuUsage : 0
            case "npu": return SystemInfo.npuAvailable ? SystemInfo.npuUsage : 0
        }
        return 0
    }

    function metricText(metricId) {
        if (metricId === "gpu" && !SystemInfo.gpuAvailable)
            return qsTr("N/A")
        if (metricId === "npu" && !SystemInfo.npuAvailable)
            return qsTr("N/A")
        return Math.round(root.metricUsage(metricId) * 100) + "%"
    }

    function visibleMetrics() {
        var descriptors = root.metricDescriptors()
        var result = []
        // 全部指标最多 5 项；中号单列时由布局压缩行距/行高，保证不超出格子。
        for (var i = 0; i < descriptors.length; ++i) {
            if (root.metricEnabled(descriptors[i].id))
                result.push(descriptors[i])
        }
        return result
    }

    function monitoredMetricIds() {
        var ids = []
        for (var i = 0; i < root.metrics.length; ++i)
            ids.push(root.metrics[i].id)
        return ids
    }

    function applyMonitoringState() {
        root.monitoringPending = false
        root.metrics = root.visibleMetrics()

        if (root.instanceId.length === 0)
            return

        var ids = root.monitoredMetricIds()
        var active = root.visible && root.panelVisible && ids.length > 0
        SystemInfo.updateMonitor(root.instanceId, active, ids, root.refreshInterval)
    }

    function scheduleMonitoringUpdate() {
        if (root.monitoringPending)
            return
        root.monitoringPending = true
        Qt.callLater(function () { root.applyMonitoringState() })
    }

    onWidgetConfigChanged: root.scheduleMonitoringUpdate()
    onVisibleChanged: {
        root.scheduleMonitoringUpdate()
        root.applyLineTimer(false)
    }
    onPanelVisibleChanged: {
        root.scheduleMonitoringUpdate()
        root.applyLineTimer(false)
    }
    onHostColsChanged: root.scheduleMonitoringUpdate()
    onHostRowsChanged: root.scheduleMonitoringUpdate()
    onInstanceIdChanged: root.scheduleMonitoringUpdate()
    Component.onCompleted: {
        root.scheduleMonitoringUpdate()
        root.lineMetricSignature = root.metricIdsSignature()
        root.lineTimerReady = true
        root.applyLineTimer(false)
    }
    Component.onDestruction: {
        if (root.instanceId.length > 0)
            SystemInfo.releaseMonitor(root.instanceId)
    }

    component MetricBar: Item {
        id: metricBar
        required property string metricId
        required property string label

        // 本行相对卡片左缘的几何（内容容器距卡片 margin，网格内 x 为容器坐标）：
        // 行左缘/行宽与轨道区左缘/宽度，供流光逐行按自身 x 采样（横向彩虹）
        readonly property real rowCardX: root.margin + x
        readonly property real rowWidth: width
        readonly property real trackCardX: rowCardX + root.metricLabelWidth
            + root.metricSpacing
        readonly property real trackWidth: Math.max(0,
            rowWidth - root.metricLabelWidth - root.metricValueWidth
                - 2 * root.metricSpacing)
        // 新样式（blocks/ring/gauge/dots/ticks/liquid/line）使用的截断用量与
        // 可用性；默认 bar 样式仍走 metricUsage 原值，保持原有数值与刷新语义不变。
        // clampUnit 对 NaN/负数归 0，Infinity/>1 归 1，保证边界安全。
        readonly property real clampedUsage: root.clampUnit(root.metricUsage(metricId))
        readonly property bool available: root.metricAvailable(metricId)
        // 环形仪表直径：受轨道宽度与行高双重约束，小卡片自动收缩，不溢出
        readonly property real ringDiameter: Math.max(0,
            Math.min(44, barTrack.width, height - 2))
        // 其余 Canvas 样式在轨道区内的绘制高度：垂直居中、不超过行高，
        // 宽度沿用轨道宽（60~240px），适配 20/24px 行高且不覆盖文字。
        readonly property real gaugeHeight: Math.max(0,
            Math.min(24, height - 2))
        readonly property real ticksHeight: Math.max(0,
            Math.min(16, height - 4))
        readonly property real liquidHeight: Math.max(0,
            Math.min(16, height - 4))
        readonly property real lineHeight: Math.max(0,
            Math.min(28, height - 2))
        // dots：圆形 LED 点阵，6~12 颗随轨道宽度自适应，直径受轨道宽/行高约束
        readonly property int dotsCount: Math.max(6,
            Math.min(12, Math.floor(barTrack.width / 10)))
        readonly property real dotsGap: barTrack.width >= 48 ? 2 : 1
        readonly property real dotsDiameter: Math.max(1,
            Math.min(Math.max(1, Math.min(10, height - 6, height)),
                (barTrack.width - dotsGap * (dotsCount - 1)) / dotsCount))
        readonly property real dotsRowWidth: dotsCount * dotsDiameter
            + dotsGap * (dotsCount - 1)
        // line 样式的本指标历史（root.lineHistory 每次采样整体替换以触发绑定）
        readonly property var lineSamples: root.lineHistory
            && root.lineHistory[metricId] ? root.lineHistory[metricId] : []

        // 圆角矩形路径（供 liquid 胶囊与 line 轨道复用）；半径自动钳制
        function traceRoundedRect(ctx, x, y, w, h, r) {
            var radius = Math.max(0, Math.min(r, w / 2, h / 2))
            ctx.beginPath()
            if (radius <= 0) {
                ctx.rect(x, y, w, h)
                return
            }
            ctx.moveTo(x + radius, y)
            ctx.lineTo(x + w - radius, y)
            ctx.arcTo(x + w, y, x + w, y + radius, radius)
            ctx.lineTo(x + w, y + h - radius)
            ctx.arcTo(x + w, y + h, x + w - radius, y + h, radius)
            ctx.lineTo(x + radius, y + h)
            ctx.arcTo(x, y + h, x, y + h - radius, radius)
            ctx.lineTo(x, y + radius)
            ctx.arcTo(x, y, x + radius, y, radius)
            ctx.closePath()
        }

        function signOf(value) {
            return value > 0 ? 1 : (value < 0 ? -1 : 0)
        }

        // 单调三次 Hermite（Fritsch–Carlson / PCHIP）重采样：
        // 输入 samples（oldest→newest，值域 0..1）按等距节点映射到 x∈[0,1]，
        // 输出 targetPoints 个重采样值；单调段保值、不过冲（区间端点钳制兜底）。
        function resampleMonotone(samples, targetPoints) {
            var n = samples ? samples.length : 0
            if (n <= 0)
                return []
            if (n === 1)
                return [root.clampUnit(samples[0])]
            var count = Math.max(2, Math.min(64, Math.floor(targetPoints)))
            var x = []
            var y = []
            var i
            for (i = 0; i < n; ++i) {
                x.push(i / (n - 1))
                y.push(root.clampUnit(samples[i]))
            }
            var delta = []
            for (i = 0; i < n - 1; ++i)
                delta.push((y[i + 1] - y[i]) / (x[i + 1] - x[i]))
            var d = []
            if (n === 2) {
                d[0] = delta[0]
                d[1] = delta[0]
            } else {
                // PCHIP 端点斜率：单侧三点公式 + 保形钳制
                var h0 = x[1] - x[0]
                var h1 = x[2] - x[1]
                d[0] = ((2 * h0 + h1) * delta[0] - h0 * delta[1]) / (h0 + h1)
                if (signOf(d[0]) !== signOf(delta[0])) {
                    d[0] = 0
                } else if (signOf(delta[0]) !== signOf(delta[1])
                        && Math.abs(d[0]) > 3 * Math.abs(delta[0])) {
                    d[0] = 3 * delta[0]
                }
                var hm = x[n - 1] - x[n - 2]
                var hn = x[n - 2] - x[n - 3]
                d[n - 1] = ((2 * hm + hn) * delta[n - 2]
                    - hm * delta[n - 3]) / (hm + hn)
                if (signOf(d[n - 1]) !== signOf(delta[n - 2])) {
                    d[n - 1] = 0
                } else if (signOf(delta[n - 2]) !== signOf(delta[n - 3])
                        && Math.abs(d[n - 1]) > 3 * Math.abs(delta[n - 2])) {
                    d[n - 1] = 3 * delta[n - 2]
                }
                // 内部节点：加权调和平均（相邻割线异号或为零时取 0）
                for (i = 1; i < n - 1; ++i) {
                    var dPrev = delta[i - 1]
                    var dNext = delta[i]
                    if (dPrev === 0 || dNext === 0
                            || signOf(dPrev) !== signOf(dNext)) {
                        d[i] = 0
                    } else {
                        var hPrev = x[i] - x[i - 1]
                        var hNext = x[i + 1] - x[i]
                        var w1 = 2 * hNext + hPrev
                        var w2 = hNext + 2 * hPrev
                        d[i] = (w1 + w2) / (w1 / dPrev + w2 / dNext)
                    }
                }
            }
            // Fritsch–Carlson 单调性约束：α²+β² ≤ 9，避免相邻段过冲
            for (i = 0; i < n - 1; ++i) {
                var seg = delta[i]
                if (seg === 0) {
                    d[i] = 0
                    d[i + 1] = 0
                    continue
                }
                var alpha = d[i] / seg
                var beta = d[i + 1] / seg
                if (alpha < 0) {
                    d[i] = 0
                    alpha = 0
                }
                if (beta < 0) {
                    d[i + 1] = 0
                    beta = 0
                }
                var norm = alpha * alpha + beta * beta
                if (norm > 9) {
                    var tau = 3 / Math.sqrt(norm)
                    d[i] = tau * alpha * seg
                    d[i + 1] = tau * beta * seg
                }
            }
            var result = []
            for (var k = 0; k < count; ++k) {
                var t = k / (count - 1)
                var idx = 0
                while (idx < n - 2 && t > x[idx + 1])
                    ++idx
                var h = x[idx + 1] - x[idx]
                var u = (t - x[idx]) / h
                u = Math.max(0, Math.min(1, u))
                var u2 = u * u
                var u3 = u2 * u
                var value = (2 * u3 - 3 * u2 + 1) * y[idx]
                    + (u3 - 2 * u2 + u) * h * d[idx]
                    + (-2 * u3 + 3 * u2) * y[idx + 1]
                    + (u3 - u2) * h * d[idx + 1]
                // 兜底钳制到所在单调段的值域，杜绝浮点误差导致的过冲
                var lo = Math.min(y[idx], y[idx + 1])
                var hi = Math.max(y[idx], y[idx + 1])
                result.push(Math.max(lo, Math.min(hi, value)))
            }
            return result
        }

        // 当前用量变化时重绘依赖实时用量的 Canvas；line 只由采样历史
        // （onLineSamplesChanged）或尺寸/颜色/可见性变化触发，避免同一次采样
        // 因 clampedUsage 与 lineSamples 先后变化重复重绘。
        function repaintVisibleCharts() {
            if (ringCanvas.visible) ringCanvas.requestPaint()
            if (gaugeCanvas.visible) gaugeCanvas.requestPaint()
            if (ticksCanvas.visible) ticksCanvas.requestPaint()
            if (liquidCanvas.visible) liquidCanvas.requestPaint()
        }

        // Canvas 样式取色走 canvasSiteColor（流光用低频相位），颜色/用量变化时
        // 显式触发重绘（Canvas 的 onPaint 不建立绑定依赖）。均仅在各自样式下
        // 条件求值：三元短路后不读取 canvasSiteColor 内部的流光相位，避免 @flow
        // 时其他样式每帧重算颜色。
        readonly property color ringFillColor: root.chartStyle === "ring"
            ? Components.ColorUtils.canvasSiteColor(
                root.widgetConfig, "dials", "barColor",
                root.widgetConfig && root.widgetConfig.barColor, "#4d8cff",
                trackCardX + trackWidth / 2, root.width)
            : Qt.transparent
        readonly property color ringTrackColor: root.chartStyle === "ring"
            ? Components.ColorUtils.canvasSiteColor(
                root.widgetConfig, "dials", "barTrackColor",
                root.widgetConfig && root.widgetConfig.barTrackColor, "#ffffff",
                trackCardX + trackWidth / 2, root.width)
            : Qt.transparent
        readonly property color gaugeFillColor: root.chartStyle === "gauge"
            ? Components.ColorUtils.canvasSiteColor(
                root.widgetConfig, "dials", "barColor",
                root.widgetConfig && root.widgetConfig.barColor, "#4d8cff",
                trackCardX + trackWidth / 2, root.width)
            : Qt.transparent
        readonly property color gaugeTrackColor: root.chartStyle === "gauge"
            ? Components.ColorUtils.canvasSiteColor(
                root.widgetConfig, "dials", "barTrackColor",
                root.widgetConfig && root.widgetConfig.barTrackColor, "#ffffff",
                trackCardX + trackWidth / 2, root.width)
            : Qt.transparent
        readonly property color ticksFillColor: root.chartStyle === "ticks"
            ? Components.ColorUtils.canvasSiteColor(
                root.widgetConfig, "dials", "barColor",
                root.widgetConfig && root.widgetConfig.barColor, "#4d8cff",
                trackCardX + trackWidth / 2, root.width)
            : Qt.transparent
        readonly property color ticksTrackColor: root.chartStyle === "ticks"
            ? Components.ColorUtils.canvasSiteColor(
                root.widgetConfig, "dials", "barTrackColor",
                root.widgetConfig && root.widgetConfig.barTrackColor, "#ffffff",
                trackCardX + trackWidth / 2, root.width)
            : Qt.transparent
        readonly property color liquidFillColor: root.chartStyle === "liquid"
            ? Components.ColorUtils.canvasSiteColor(
                root.widgetConfig, "dials", "barColor",
                root.widgetConfig && root.widgetConfig.barColor, "#4d8cff",
                trackCardX + trackWidth / 2, root.width)
            : Qt.transparent
        readonly property color liquidTrackColor: root.chartStyle === "liquid"
            ? Components.ColorUtils.canvasSiteColor(
                root.widgetConfig, "dials", "barTrackColor",
                root.widgetConfig && root.widgetConfig.barTrackColor, "#ffffff",
                trackCardX + trackWidth / 2, root.width)
            : Qt.transparent
        readonly property color lineFillColor: root.chartStyle === "line"
            ? Components.ColorUtils.canvasSiteColor(
                root.widgetConfig, "dials", "barColor",
                root.widgetConfig && root.widgetConfig.barColor, "#4d8cff",
                trackCardX + trackWidth / 2, root.width)
            : Qt.transparent
        readonly property color lineTrackColor: root.chartStyle === "line"
            ? Components.ColorUtils.canvasSiteColor(
                root.widgetConfig, "dials", "barTrackColor",
                root.widgetConfig && root.widgetConfig.barTrackColor, "#ffffff",
                trackCardX + trackWidth / 2, root.width)
            : Qt.transparent

        onClampedUsageChanged: repaintVisibleCharts()
        onRingFillColorChanged: if (ringCanvas.visible) ringCanvas.requestPaint()
        onRingTrackColorChanged: if (ringCanvas.visible) ringCanvas.requestPaint()
        onGaugeFillColorChanged: if (gaugeCanvas.visible) gaugeCanvas.requestPaint()
        onGaugeTrackColorChanged: if (gaugeCanvas.visible) gaugeCanvas.requestPaint()
        onTicksFillColorChanged: if (ticksCanvas.visible) ticksCanvas.requestPaint()
        onTicksTrackColorChanged: if (ticksCanvas.visible) ticksCanvas.requestPaint()
        onLiquidFillColorChanged: if (liquidCanvas.visible) liquidCanvas.requestPaint()
        onLiquidTrackColorChanged: if (liquidCanvas.visible) liquidCanvas.requestPaint()
        onLineFillColorChanged: if (lineCanvas.visible) lineCanvas.requestPaint()
        onLineTrackColorChanged: if (lineCanvas.visible) lineCanvas.requestPaint()
        onLineSamplesChanged: if (lineCanvas.visible) lineCanvas.requestPaint()

        Text {
            id: labelText
            anchors.left: parent.left
            anchors.verticalCenter: parent.verticalCenter
            width: root.metricLabelWidth
            text: label
            font: DTK.fontManager.t7
            // 透明模式分支不接入流光采样（消费端接线规则 5）
            color: root.effectiveTransparent
                ? root.themeTextColor
                : Components.ColorUtils.resolveSiteColor(
                    root.widgetConfig, "dials", "labelTextColor",
                    root.widgetConfig && root.widgetConfig.labelTextColor,
                    "#ffffff", rowCardX + root.metricLabelWidth / 2, root.width)
            opacity: 0.7
            elide: Text.ElideRight
            // 指标名截断时悬停显示全文
            Components.ElideTip { anchors.fill: parent }
        }

        Text {
            id: valueText
            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            width: root.metricValueWidth
            horizontalAlignment: Text.AlignRight
            text: root.metricText(metricId)
            font: DTK.fontManager.t7
            color: root.effectiveTransparent
                ? root.themeTextColor
                : Components.ColorUtils.resolveSiteColor(
                    root.widgetConfig, "dials", "valueTextColor",
                    root.widgetConfig && root.widgetConfig.valueTextColor,
                    "#ffffff",
                    rowCardX + rowWidth - root.metricValueWidth / 2, root.width)
            opacity: root.metricAvailable(metricId) ? 1.0 : 0.5
        }

        Item {
            id: barTrack
            anchors.left: labelText.right
            anchors.right: valueText.left
            anchors.leftMargin: root.metricSpacing
            anchors.rightMargin: root.metricSpacing
            anchors.verticalCenter: parent.verticalCenter
            height: root.barHeight
            clip: true
            // bar/blocks 使用条状轨道；其余样式改由各自图形绘制（仍复用本项几何），
            // 轨道本身隐藏，避免无谓绘制
            visible: root.chartStyle === "bar" || root.chartStyle === "blocks"

            // ── bar（默认）：横向进度条，保持既有渲染路径不变 ──
            Rectangle {
                visible: root.chartStyle === "bar"
                anchors.fill: parent
                radius: root.barHeight / 2
                color: Components.ColorUtils.resolveSiteColor(
                    root.widgetConfig, "dials", "barTrackColor",
                    root.widgetConfig && root.widgetConfig.barTrackColor,
                    "#ffffff", trackCardX + trackWidth / 2, root.width)
                opacity: 0.15
            }

            Rectangle {
                id: barFill
                visible: root.chartStyle === "bar"
                anchors.left: parent.left
                anchors.top: parent.top
                anchors.bottom: parent.bottom
                width: Math.max(0, parent.width * root.metricUsage(metricId))
                radius: root.barHeight / 2
                // 按进度条自身 x（填充段中心）采样：进度变化时色彩沿轨道横向流动
                color: Components.ColorUtils.resolveSiteColor(
                    root.widgetConfig, "dials", "barColor",
                    root.widgetConfig && root.widgetConfig.barColor, "#4d8cff",
                    trackCardX + Math.max(0, trackWidth * root.metricUsage(metricId)) / 2,
                    root.width)
            }

            // ── blocks：分段方块进度条 ──
            // 段数随轨道宽度自适应（4~20 段），非 blocks 样式时 model 为 0，
            // 不创建任何委托，默认样式无额外开销。
            readonly property int segmentCount: Math.max(4, Math.min(20,
                Math.floor(width / 8)))
            readonly property real segmentGap: width >= 28 ? 2 : 1
            readonly property real segmentWidth: Math.max(1,
                (width - segmentGap * (segmentCount - 1)) / segmentCount)

            Row {
                id: blocksBar
                anchors.fill: parent
                visible: root.chartStyle === "blocks"
                // 不可用指标与数值文字一致半透明
                opacity: metricBar.available ? 1.0 : 0.5
                spacing: barTrack.segmentGap

                Repeater {
                    model: root.chartStyle === "blocks" ? barTrack.segmentCount : 0

                    Rectangle {
                        required property int index
                        readonly property real blockX: index * (barTrack.segmentWidth
                            + barTrack.segmentGap)
                        // 向上取整：任意非零用量至少点亮一段，满用量点亮全部，
                        // 用量 0（含不可用/NaN）不点亮任何段
                        readonly property bool filled: metricBar.clampedUsage > 0
                            && index < Math.ceil(metricBar.clampedUsage
                                * barTrack.segmentCount)
                        width: barTrack.segmentWidth
                        height: blocksBar.height
                        radius: Math.min(height / 2, 2)
                        // 逐段按自身 x 采样，流光沿轨道呈分段彩虹
                        color: Components.ColorUtils.resolveSiteColor(
                            root.widgetConfig, "dials",
                            filled ? "barColor" : "barTrackColor",
                            root.widgetConfig && (filled
                                ? root.widgetConfig.barColor
                                : root.widgetConfig.barTrackColor),
                            filled ? "#4d8cff" : "#ffffff",
                            trackCardX + blockX + width / 2, root.width)
                        opacity: filled ? 1.0 : 0.15
                    }
                }
            }
        }

        // ── ring：环形仪表（替换轨道区域，直径 8~44px 自适应） ──
        Canvas {
            id: ringCanvas
            visible: root.chartStyle === "ring"
            anchors.horizontalCenter: barTrack.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            width: metricBar.ringDiameter
            height: metricBar.ringDiameter
            // 不可用指标（如无 GPU/NPU）与数值文字一致半透明
            opacity: metricBar.available ? 1.0 : 0.5
            // 隐藏（非 ring 样式）时尺寸变化不做无谓重绘；
            // 可见时尺寸变化仍必须重绘，样式切换由 onVisibleChanged 触发。
            onVisibleChanged: if (visible) requestPaint()
            onWidthChanged: if (visible) requestPaint()
            onHeightChanged: if (visible) requestPaint()

            onPaint: {
                if (!visible)
                    return
                var ctx = getContext("2d")
                ctx.reset()
                var d = Math.min(width, height)
                if (d < 8)
                    return
                var lineWidth = Math.max(2, Math.round(d * 0.16))
                var radius = (d - lineWidth) / 2
                var cx = width / 2
                var cy = height / 2
                var start = -Math.PI / 2
                ctx.lineWidth = lineWidth
                ctx.lineCap = "round"
                // 轨道整圈（与条形轨道一致的 15% 不透明度）
                ctx.globalAlpha = 0.15
                ctx.strokeStyle = metricBar.ringTrackColor
                ctx.beginPath()
                ctx.arc(cx, cy, radius, 0, Math.PI * 2)
                ctx.stroke()
                // 用量圆弧：自 12 点方向顺时针；0 不绘制，避免圆头端点残留
                if (metricBar.clampedUsage > 0) {
                    ctx.globalAlpha = 1
                    ctx.strokeStyle = metricBar.ringFillColor
                    ctx.beginPath()
                    ctx.arc(cx, cy, radius, start,
                        start + Math.PI * 2 * metricBar.clampedUsage)
                    ctx.stroke()
                }
                ctx.globalAlpha = 1
            }
        }

        // ── dots：圆形 LED 点阵（6~12 颗，ceil(usage*count) 点亮） ──
        // 非 dots 样式时 Repeater model 为 0，不创建任何委托；裁剪容器保证
        // 极窄轨道下点阵也不会越出轨道区。
        Item {
            id: dotsClip
            anchors.horizontalCenter: barTrack.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            width: barTrack.width
            height: metricBar.dotsDiameter
            clip: true
            visible: root.chartStyle === "dots"
            opacity: metricBar.available ? 1.0 : 0.5

            Row {
                id: dotsRow
                anchors.horizontalCenter: parent.horizontalCenter
                anchors.verticalCenter: parent.verticalCenter
                width: metricBar.dotsRowWidth
                height: metricBar.dotsDiameter
                spacing: metricBar.dotsGap

                Repeater {
                    model: root.chartStyle === "dots" ? metricBar.dotsCount : 0

                    Rectangle {
                        required property int index
                        readonly property bool lit: metricBar.clampedUsage > 0
                            && index < Math.ceil(metricBar.clampedUsage
                                * metricBar.dotsCount)
                        width: metricBar.dotsDiameter
                        height: metricBar.dotsDiameter
                        radius: width / 2
                        // 逐点按自身 x 采样，流光沿点阵呈横向彩虹
                        color: Components.ColorUtils.resolveSiteColor(
                            root.widgetConfig, "dials",
                            lit ? "barColor" : "barTrackColor",
                            root.widgetConfig && (lit
                                ? root.widgetConfig.barColor
                                : root.widgetConfig.barTrackColor),
                            lit ? "#4d8cff" : "#ffffff",
                            trackCardX + (barTrack.width - metricBar.dotsRowWidth) / 2
                                + index * (metricBar.dotsDiameter + metricBar.dotsGap)
                                + metricBar.dotsDiameter / 2,
                            root.width)
                        opacity: lit ? 1.0 : 0.15
                    }
                }
            }
        }

        // ── gauge：半环仪表（180° 轨道弧 + 用量弧 + 指针与端点标记） ──
        Canvas {
            id: gaugeCanvas
            visible: root.chartStyle === "gauge"
            anchors.horizontalCenter: barTrack.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            width: barTrack.width
            height: metricBar.gaugeHeight
            clip: true
            // 不可用指标（如无 GPU/NPU）与数值文字一致半透明
            opacity: metricBar.available ? 1.0 : 0.5
            // 隐藏时尺寸变化不做无谓重绘；可见时尺寸/可见性变化必须重绘
            onVisibleChanged: if (visible) requestPaint()
            onWidthChanged: if (visible) requestPaint()
            onHeightChanged: if (visible) requestPaint()

            onPaint: {
                if (!visible)
                    return
                var w = width
                var h = height
                if (w < 8 || h < 8)
                    return
                var ctx = getContext("2d")
                ctx.reset()
                var lineWidth = Math.max(2, Math.min(4, Math.round(h * 0.16)))
                var cy = h - lineWidth / 2 - 1
                var radius = Math.min((w - lineWidth) / 2 - 1,
                    cy - lineWidth / 2 - 1)
                if (radius < 2)
                    return
                var cx = w / 2
                var usage = metricBar.clampedUsage
                ctx.lineWidth = lineWidth
                ctx.lineCap = "round"
                // 轨道半环（15% 不透明度）
                ctx.globalAlpha = 0.15
                ctx.strokeStyle = metricBar.gaugeTrackColor
                ctx.beginPath()
                ctx.arc(cx, cy, radius, Math.PI, Math.PI * 2)
                ctx.stroke()
                // 用量弧：0 不绘制，避免圆头端点残留
                if (usage > 0) {
                    ctx.globalAlpha = 1
                    ctx.strokeStyle = metricBar.gaugeFillColor
                    ctx.beginPath()
                    ctx.arc(cx, cy, radius, Math.PI,
                        Math.PI + Math.PI * usage)
                    ctx.stroke()
                }
                // 指针 + 端点标记：随用量自左向右在半环上扫过
                var angle = Math.PI + Math.PI * usage
                var tipX = cx + Math.cos(angle) * radius * 0.78
                var tipY = cy + Math.sin(angle) * radius * 0.78
                ctx.globalAlpha = 1
                ctx.strokeStyle = metricBar.gaugeFillColor
                ctx.fillStyle = metricBar.gaugeFillColor
                ctx.lineWidth = Math.max(1, Math.min(2, lineWidth * 0.5))
                ctx.beginPath()
                ctx.moveTo(cx, cy)
                ctx.lineTo(tipX, tipY)
                ctx.stroke()
                ctx.beginPath()
                ctx.arc(tipX, tipY,
                    Math.max(1.2, Math.min(2.2, radius * 0.18)),
                    0, Math.PI * 2)
                ctx.fill()
                ctx.globalAlpha = 1
            }
        }

        // ── ticks：刻度标尺（主/次刻度 + 三角指示标记） ──
        Canvas {
            id: ticksCanvas
            visible: root.chartStyle === "ticks"
            anchors.horizontalCenter: barTrack.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            width: barTrack.width
            height: metricBar.ticksHeight
            clip: true
            opacity: metricBar.available ? 1.0 : 0.5
            onVisibleChanged: if (visible) requestPaint()
            onWidthChanged: if (visible) requestPaint()
            onHeightChanged: if (visible) requestPaint()

            onPaint: {
                if (!visible)
                    return
                var w = width
                var h = height
                if (w < 8 || h < 6)
                    return
                var ctx = getContext("2d")
                ctx.reset()
                var usage = metricBar.clampedUsage
                var left = 1
                var right = w - 1
                var baselineY = h - 2
                var majorHeight = Math.max(3, Math.min(8, h * 0.45))
                var segments = Math.max(4,
                    Math.min(10, Math.floor((w - 2) / 16)))
                // 标尺基线（轨道色）
                ctx.lineWidth = 1
                ctx.lineCap = "butt"
                ctx.globalAlpha = 0.35
                ctx.strokeStyle = metricBar.ticksTrackColor
                ctx.beginPath()
                ctx.moveTo(left, baselineY)
                ctx.lineTo(right, baselineY)
                ctx.stroke()
                // 主刻度：已到达（<= usage）的刻度用填充色点亮，其余保持轨道色
                var i
                for (i = 0; i <= segments; ++i) {
                    var fraction = i / segments
                    var tx = left + (right - left) * fraction
                    var lit = usage > 0 && fraction <= usage
                    ctx.globalAlpha = lit ? 1 : 0.35
                    ctx.strokeStyle = lit ? metricBar.ticksFillColor
                        : metricBar.ticksTrackColor
                    ctx.beginPath()
                    ctx.moveTo(tx, baselineY)
                    ctx.lineTo(tx, Math.max(1, baselineY - majorHeight))
                    ctx.stroke()
                }
                // 次刻度：相邻主刻度中点，短刻度
                ctx.globalAlpha = 0.22
                ctx.strokeStyle = metricBar.ticksTrackColor
                for (i = 0; i < segments; ++i) {
                    var mx = left + (right - left) * (i + 0.5) / segments
                    ctx.beginPath()
                    ctx.moveTo(mx, baselineY)
                    ctx.lineTo(mx,
                        Math.max(1, baselineY - majorHeight * 0.5))
                    ctx.stroke()
                }
                // 指示标记：向下三角 + 竖向游标线指向当前用量位置
                var markerHalf = Math.min(2.5, w * 0.08)
                var markerX = Math.max(markerHalf, Math.min(w - markerHalf,
                    left + (right - left) * usage))
                var markerTop = 1
                var markerTip = Math.min(baselineY - 1,
                    markerTop + Math.max(4, h * 0.32))
                ctx.globalAlpha = 1
                ctx.fillStyle = metricBar.ticksFillColor
                ctx.strokeStyle = metricBar.ticksFillColor
                ctx.lineWidth = 1.2
                ctx.beginPath()
                ctx.moveTo(markerX, markerTip)
                ctx.lineTo(markerX - markerHalf, markerTop)
                ctx.lineTo(markerX + markerHalf, markerTop)
                ctx.closePath()
                ctx.fill()
                ctx.beginPath()
                ctx.moveTo(markerX, markerTip)
                ctx.lineTo(markerX, baselineY)
                ctx.stroke()
                ctx.globalAlpha = 1
            }
        }

        // ── liquid：圆角胶囊内的静态双层波浪液面（无动画） ──
        Canvas {
            id: liquidCanvas
            visible: root.chartStyle === "liquid"
            anchors.horizontalCenter: barTrack.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            width: barTrack.width
            height: metricBar.liquidHeight
            clip: true
            opacity: metricBar.available ? 1.0 : 0.5
            onVisibleChanged: if (visible) requestPaint()
            onWidthChanged: if (visible) requestPaint()
            onHeightChanged: if (visible) requestPaint()

            onPaint: {
                if (!visible)
                    return
                var w = width
                var h = height
                if (w < 4 || h < 4)
                    return
                var ctx = getContext("2d")
                ctx.reset()
                // 胶囊轨道（15% 不透明度）
                metricBar.traceRoundedRect(ctx, 0.5, 0.5, w - 1, h - 1,
                    Math.min(w, h) / 2 - 0.5)
                ctx.globalAlpha = 0.15
                ctx.fillStyle = metricBar.liquidTrackColor
                ctx.fill()
                var usage = metricBar.clampedUsage
                if (usage <= 0) {
                    ctx.globalAlpha = 1
                    return
                }
                // 裁剪到胶囊内部（内缩 1px），波浪不会越出轨道边缘
                ctx.save()
                ctx.beginPath()
                metricBar.traceRoundedRect(ctx, 1, 1, w - 2, h - 2,
                    Math.max(0, Math.min(w, h) / 2 - 1))
                ctx.clip()
                var fillTop = h - h * usage
                var wavelength = Math.max(10, w * 0.42)
                var amplitude = Math.max(0.6, Math.min(1.8, h * 0.13))
                var steps = Math.max(2, Math.min(48, Math.ceil(w / 4)))
                // 双层波浪：相位与透明度不同，均为静态（不随时间变化）
                var layers = [
                    { phase: 2.3, amp: amplitude * 1.15, alpha: 0.55 },
                    { phase: 0.6, amp: amplitude, alpha: 0.95 }
                ]
                for (var layer = 0; layer < layers.length; ++layer) {
                    var item = layers[layer]
                    ctx.globalAlpha = item.alpha
                    ctx.fillStyle = metricBar.liquidFillColor
                    ctx.beginPath()
                    for (var stepIndex = 0; stepIndex <= steps; ++stepIndex) {
                        var px = w * stepIndex / steps
                        var wave = Math.sin((px / wavelength) * Math.PI * 2
                            + item.phase) * item.amp
                        var py = Math.max(0, Math.min(h, fillTop + wave))
                        if (stepIndex === 0)
                            ctx.moveTo(px, py)
                        else
                            ctx.lineTo(px, py)
                    }
                    ctx.lineTo(w, h)
                    ctx.lineTo(0, h)
                    ctx.closePath()
                    ctx.fill()
                }
                ctx.restore()
                ctx.globalAlpha = 1
            }
        }

        // ── line：折线趋势图（历史缓冲 → EMA → PCHIP 重采样 → 折线/面积/标记）──
        // 仅 line 样式由 root 的采样 Timer 追加本指标历史；y 轴固定 0..1。
        Canvas {
            id: lineCanvas
            visible: root.chartStyle === "line"
            anchors.horizontalCenter: barTrack.horizontalCenter
            anchors.verticalCenter: parent.verticalCenter
            width: barTrack.width
            height: metricBar.lineHeight
            clip: true
            opacity: metricBar.available ? 1.0 : 0.5
            onVisibleChanged: if (visible) requestPaint()
            onWidthChanged: if (visible) requestPaint()
            onHeightChanged: if (visible) requestPaint()

            onPaint: {
                if (!visible)
                    return
                var w = width
                var h = height
                if (w < 4 || h < 4)
                    return
                var ctx = getContext("2d")
                ctx.reset()
                // 轨道先画：样本不足（n=0）时只显示轨道
                var trackPad = Math.min(0.5, w / 4, h / 4)
                metricBar.traceRoundedRect(ctx, trackPad, trackPad,
                    w - 2 * trackPad, h - 2 * trackPad, Math.min(3, h / 2))
                ctx.globalAlpha = 0.15
                ctx.fillStyle = metricBar.lineTrackColor
                ctx.fill()
                ctx.globalAlpha = 1
                var samples = metricBar.lineSamples
                var n = samples ? samples.length : 0
                if (n <= 0)
                    return
                var padX = Math.min(3, w * 0.12)
                var padY = Math.min(3, h * 0.16)
                var plotLeft = padX
                var plotTop = padY
                var plotW = Math.max(1, w - 2 * padX)
                var plotH = Math.max(1, h - 2 * padY)
                var plotBottom = plotTop + plotH
                var markerR = Math.min(Math.max(1.5, h * 0.09),
                    padX, padY, w / 2, h / 2)
                // y 轴固定 0..1（不自动缩放）；所有坐标限制在轨道区
                var valueToY = function (value) {
                    return plotTop + (1 - root.clampUnit(value)) * plotH
                }
                var drawMarker = function (x, y) {
                    ctx.globalAlpha = 1
                    ctx.fillStyle = metricBar.lineFillColor
                    ctx.beginPath()
                    ctx.arc(x, y, markerR, 0, Math.PI * 2)
                    ctx.fill()
                }
                if (n === 1) {
                    // 单样本：只在右端画当前点
                    drawMarker(plotLeft + plotW, valueToY(samples[0]))
                    return
                }
                // 目标点数：clamp(floor(plotWidth/2), 2, 64)
                var targetPoints = Math.max(2,
                    Math.min(64, Math.floor(plotW / 2)))
                var values = metricBar.resampleMonotone(samples, targetPoints)
                var count = values.length
                if (count < 2) {
                    if (count === 1)
                        drawMarker(plotLeft + plotW, valueToY(values[0]))
                    return
                }
                var xs = []
                var ys = []
                var i
                for (i = 0; i < count; ++i) {
                    xs.push(plotLeft + plotW * i / (count - 1))
                    ys.push(valueToY(values[i]))
                }
                // 半透明面积填充（alpha 0.20，处于 0.18~0.25）
                ctx.globalAlpha = 0.2
                ctx.fillStyle = metricBar.lineFillColor
                ctx.beginPath()
                ctx.moveTo(xs[0], ys[0])
                for (i = 1; i < count; ++i)
                    ctx.lineTo(xs[i], ys[i])
                ctx.lineTo(xs[count - 1], plotBottom)
                ctx.lineTo(xs[0], plotBottom)
                ctx.closePath()
                ctx.fill()
                // 平滑折线
                ctx.globalAlpha = 1
                ctx.strokeStyle = metricBar.lineFillColor
                ctx.lineWidth = Math.max(1.2, Math.min(2, h * 0.09))
                ctx.lineJoin = "round"
                ctx.lineCap = "round"
                ctx.beginPath()
                ctx.moveTo(xs[0], ys[0])
                for (i = 1; i < count; ++i)
                    ctx.lineTo(xs[i], ys[i])
                ctx.stroke()
                // 最新点标记
                drawMarker(xs[count - 1], ys[count - 1])
                ctx.globalAlpha = 1
            }
        }
    }

    Column {
        id: content
        anchors.fill: parent
        spacing: 6
        clip: true

        Text {
            id: titleText
            width: parent.width
            text: qsTr("System Monitor")
            font: root.hostRows >= 4 ? DTK.fontManager.t5 : DTK.fontManager.t6
            color: root.titleTextColor
            elide: Text.ElideRight
            // 标题截断时悬停显示全文
            Components.ElideTip { anchors.fill: parent }
        }

        Grid {
            id: metricsGrid
            width: parent.width
            height: Math.max(0, content.height - titleText.height - content.spacing)
            columns: root.dualColumn ? 2 : 1
            spacing: root.metricSpacing
            visible: root.metrics.length > 0

            Repeater {
                model: root.metrics
                delegate: MetricBar {
                    required property var modelData

                    metricId: modelData.id
                    label: modelData.label
                    width: metricsGrid.columns > 1
                        ? (metricsGrid.width - metricsGrid.spacing) / 2
                        : metricsGrid.width
                    height: {
                        var rows = Math.max(1,
                            Math.ceil(root.metrics.length / metricsGrid.columns))
                        var compactRows = !root.dualColumn && root.metrics.length > 4
                        var minHeight = compactRows ? 20 : 24
                        return Math.max(minHeight,
                            (metricsGrid.height - metricsGrid.spacing * (rows - 1)) / rows)
                    }
                }
            }
        }

        Text {
            width: parent.width
            height: metricsGrid.height
            visible: root.metrics.length === 0
            verticalAlignment: Text.AlignVCenter
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("No metrics enabled")
            font: root.hostRows >= 4 ? DTK.fontManager.t5 : DTK.fontManager.t6
            color: root.textColor
            opacity: 0.6
        }
    }
}