// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import org.deepin.dtk 1.0
import org.deepin.ds 1.0
import org.deepin.widgettoolbar 1.0
import "../components" as Components

// 内置小组件：频谱面板（默认 4×2，全图形化、零文字）。
// 数据来自宿主单例 AudioVisualizer：默认 sink monitor 回环的 32 带频谱
// （只读数值，采集在宿主独立线程，绝不触碰麦克风等输入源）。
// 缺省背景色淡绿（#C8E6C9）、频谱内容为主题色（highlightColor 随亮/暗
// 主题自适应，可在设置中改为自定义颜色）；跃动幅度 40%–200% 可调。
// 绘制样式（manifest 设置 style）：bars 柱状（缺省，经典柱体）、
// wave 波形（平滑面积+描边）、dots 点阵（LED 圆点列）、mirror 镜像
// （以水平中线上下对称的柱体）、radial 环形（极坐标放射柱）、ridge
// 山脊（多层错位平滑曲线的回声层叠）、spark 星火（频谱柱顶的上升粒子）。
// 七种样式共用 AudioVisualizer 数据、空闲呼吸与峰值语义，各自适配
// 2×2 / 4×2 / 4×4 尺寸。
// 仅实例可见且面板可见时才注册采集需求（setActive），隐藏即停流。
Components.WidgetCard {
    id: root

    widgetConfig: ({})
    instanceId: ""
    transparentBackground: widgetConfig && widgetConfig.transparentBackground === true
    backgroundColor: Components.ColorUtils.themedOpaqueSiteColor(
        widgetConfig, "dials", "backgroundColor",
        widgetConfig && widgetConfig.backgroundColor, "#C8E6C9", "#24352a",
        root.width / 2, root.width)
    property color barColor: Components.ColorUtils.resolveSiteColor(
        widgetConfig, "dials", "barColor",
        widgetConfig && widgetConfig.barColor, root.highlightColor,
        root.width / 2, root.width)
    // Canvas 绘制专用：流光走低速相位（~7.5fps），避免整块画布随 15fps
    // 主相位刷新；非流光取值与 barColor 完全一致（静态色不依赖相位）。
    // owner 流光时此色仅作低频重绘驱动，逐柱实际取色在 onPaint 内按柱 x 采样
    readonly property color barCanvasColor: Components.ColorUtils.canvasSiteColor(
        widgetConfig, "dials", "barColor",
        widgetConfig && widgetConfig.barColor, root.highlightColor,
        root.width / 2, root.width)
    property int amplitude: {
        var value = widgetConfig ? Number(widgetConfig.amplitude) : NaN
        if (!isFinite(value) || value <= 0)
            value = 100
        return Math.max(40, Math.min(200, Math.round(value)))
    }
    property bool showPeaks: widgetConfig && widgetConfig.showPeaks !== undefined
        ? widgetConfig.showPeaks : true
    // 频谱样式（manifest 设置 style，未知/脏值回退缺省 bars）
    readonly property string style: {
        var v = widgetConfig ? widgetConfig.style : null
        if (v === "wave" || v === "dots" || v === "mirror" || v === "radial"
                || v === "ridge" || v === "spark")
            return v
        return "bars"
    }
    property bool panelVisible: Panel.visible
    // 尺寸命名与右键菜单一致：大=4×4（唯一 4 行档）；其余尺寸（2×2/4×2）倒影占 1/3
    readonly property bool large: root.hostRows >= 4
    readonly property real reflectRatio: root.large ? 0.5 : 1.0 / 3.0

    // 需要采集的条件：实例可见且面板可见
    readonly property bool captureActive: root.visible && root.panelVisible
    // 空闲判定：采集不可用或整体音量极低（与 onPaint 的 idle 判定一致）。
    // 空闲时重绘降到 ~12fps（呼吸动画），仅在有真实电平变化时回到 30fps，
    // 视觉流畅与资源占用取平衡（扁平矩形快路径下开销仍很小）。
    property bool idleState: true
    // 空闲重绘间隔：1000/12 ≈ 83ms（~12fps）
    readonly property int idleIntervalMs: 83

    function computeIdle() {
        if (!AudioVisualizer.available)
            return true
        var levels = AudioVisualizer.levels
        if (!levels)
            return true
        var bandCount = AudioVisualizer.bandCount || 0
        var peak = 0
        for (var k = 0; k < bandCount; k++) {
            if (levels.length > k && levels[k] > peak)
                peak = levels[k]
        }
        return peak < 3
    }
    // 柱数随宽度自适应（8–48 根）
    readonly property int barCount: Math.max(8,
        Math.min(48, Math.floor((root.width - root.margin * 2) / 12)))
    // 每根柱的峰值（QML 侧独立衰减，避免代理接口膨胀）
    property var barPeaks: []
    // 山脊样式渐变缓存（按层 fill/stroke 槽位）：参数不变时跨帧复用同一
    // CanvasGradient，避免流光下每帧每层重复 createLinearGradient/逐 stop 取色。
    property var ridgeGradCache: []

    // 把 32 带线性插值映射到当前柱数（ter-music 同款映射）
    function bandLevel(levels, bandCount, count, index) {
        if (!levels || levels.length < bandCount || count <= 1)
            return 0
        var normalized = (index * (bandCount - 1)) / (count - 1)
        var left = Math.floor(normalized)
        var right = Math.min(bandCount - 1, left + 1)
        var frac = normalized - left
        var lv = levels[left] !== undefined ? levels[left] : 0
        var rv = levels[right] !== undefined ? levels[right] : 0
        return lv * (1 - frac) + rv * frac
    }

    // 圆角柱（Canvas 兼容性优先：手绘圆弧，不依赖 roundRect）
    function roundedBar(ctx, x, y, w, h, r) {
        if (r > h / 2)
            r = h / 2
        ctx.beginPath()
        ctx.moveTo(x, y + h)
        ctx.lineTo(x, y + r)
        ctx.quadraticCurveTo(x, y, x + r, y)
        ctx.lineTo(x + w - r, y)
        ctx.quadraticCurveTo(x + w, y, x + w, y + r)
        ctx.lineTo(x + w, y + h)
        ctx.closePath()
    }

    // 四角同半径的圆角矩形（镜像柱等两端都要圆角的场景）。
    function roundedRectPath(ctx, x, y, w, h, r) {
        if (r > w / 2)
            r = w / 2
        if (r > h / 2)
            r = h / 2
        ctx.beginPath()
        ctx.moveTo(x + r, y)
        ctx.lineTo(x + w - r, y)
        ctx.quadraticCurveTo(x + w, y, x + w, y + r)
        ctx.lineTo(x + w, y + h - r)
        ctx.quadraticCurveTo(x + w, y + h, x + w - r, y + h)
        ctx.lineTo(x + r, y + h)
        ctx.quadraticCurveTo(x, y + h, x, y + h - r)
        ctx.lineTo(x, y + r)
        ctx.quadraticCurveTo(x, y, x + r, y)
        ctx.closePath()
    }

    // 确定性伪随机（0..1）：星火粒子的相位/速度/横向抖动由列号与粒子号
    // 决定，不随帧重置，也不使用 Math.random，保证每帧可重绘、无残留状态。
    function sparkNoise(a, b) {
        var x = Math.sin(a * 12.9898 + b * 78.233) * 43758.5453
        return x - Math.floor(x)
    }

    // 图元中心 x 处的统一取色：流光时按 x 采样空间相位（横向彩虹），
    // 静态色直接用 barCanvasColor（onPaint 内不读相位，不注册绑定）。
    function itemColor(state, x) {
        if (state.flow)
            return Components.ColorUtils.flowColorAt(state.flowBaseColor,
                state.flowPhase, Components.ColorUtils.spaceOffset(x, state.w),
                state.flowDark)
        return state.color
    }

    // 流光横向渐变（波形用）：逐采样点 x 取色，alpha 统一。
    function flowGradient(ctx, state, alpha) {
        var grad = ctx.createLinearGradient(0, 0, state.w, 0)
        for (var i = 0; i < state.n; i++) {
            var x = i * (state.barW + state.gap) + state.barW / 2
            var c = Components.ColorUtils.flowColorAt(state.flowBaseColor,
                state.flowPhase, Components.ColorUtils.spaceOffset(x, state.w),
                state.flowDark)
            var stop = state.w > 0 ? Math.max(0, Math.min(1, x / state.w)) : 0
            grad.addColorStop(stop, Qt.rgba(c.r, c.g, c.b, alpha))
        }
        return grad
    }

    // 波形路径：平滑曲线穿过各采样点并闭合到基线，形成可填充区域。
    // mirror=false 向上（活动区），true 按 reflectScale 镜像到基线下方（倒影）。
    function traceWave(ctx, state, heights, mirror) {
        var n = state.n
        if (n < 2)
            return false
        var scale = mirror ? state.reflectScale : -1
        var px = state.barW / 2
        var py = state.baseY + scale * heights[0]
        ctx.beginPath()
        ctx.moveTo(px, state.baseY)
        ctx.lineTo(px, py)
        for (var i = 1; i < n; i++) {
            var x = i * (state.barW + state.gap) + state.barW / 2
            var y = state.baseY + scale * heights[i]
            ctx.quadraticCurveTo(px, py, (px + x) / 2, (py + y) / 2)
            px = x
            py = y
        }
        ctx.quadraticCurveTo(px, py, px, py)
        ctx.lineTo(px, state.baseY)
        ctx.closePath()
        return true
    }

    // 峰值推进：升立即跟随、降缓慢衰减（与柱状路径同口径），返回 0..100。
    function advancePeak(index, scaled) {
        var prev = root.barPeaks[index] || 0
        if (scaled > prev)
            prev = scaled
        else if (prev > 0)
            prev -= 1.2
        if (prev < 0)
            prev = 0
        root.barPeaks[index] = prev
        return prev
    }

    // 最高柱触顶的 y 钳制：保证峰值/圆点帽留在活动区内不出界。
    function clampActiveY(y, radius, state) {
        if (y < radius)
            y = radius
        if (y > state.baseY - radius)
            y = state.baseY - radius
        return y
    }

    // 波形样式：平滑面积 + 圆角描边 + 镜像倒影 + 可选峰值点。
    // 空闲时画同一套波形的低位呼吸波，不读频谱数据，保持 12fps 重绘。
    function paintWave(state) {
        var ctx = state.ctx
        var n = state.n
        if (n < 2)
            return
        var heights = []
        var scaledArr = []
        for (var i = 0; i < n; i++) {
            var scaled = 0
            if (!state.idle) {
                scaled = root.bandLevel(state.levels, state.bandCount, n, i)
                    * state.amp
                if (scaled > 100)
                    scaled = 100
                if (scaled < 0)
                    scaled = 0
            }
            var bh
            if (state.idle) {
                var wave = 0.5 + 0.5 * Math.sin(state.now * 0.6 + i * 0.45)
                bh = state.maxBarH * (0.04 + 0.10 * wave)
            } else {
                bh = state.maxBarH * scaled / 100.0
            }
            if (bh < 1)
                bh = 1
            heights.push(bh)
            scaledArr.push(scaled)
        }

        // 面积填充：静态色自基线向上淡出；流光用横向彩虹渐变
        if (state.flow) {
            ctx.fillStyle = root.flowGradient(ctx, state, state.idle ? 0.26 : 0.42)
        } else {
            var fillGrad = ctx.createLinearGradient(0, state.baseY - state.maxBarH,
                                                    0, state.baseY)
            fillGrad.addColorStop(0, Qt.rgba(state.color.r, state.color.g,
                state.color.b, state.idle ? 0.12 : 0.16))
            fillGrad.addColorStop(1, Qt.rgba(state.color.r, state.color.g,
                state.color.b, state.idle ? 0.42 : 0.55))
            ctx.fillStyle = fillGrad
        }
        if (root.traceWave(ctx, state, heights, false))
            ctx.fill()

        // 描边：圆角细线，颜色同柱体（流光时横向采样）
        ctx.lineWidth = Math.max(1.5, Math.min(3, state.barW * 0.35))
        ctx.lineJoin = "round"
        ctx.lineCap = "round"
        if (state.flow) {
            ctx.strokeStyle = root.flowGradient(ctx, state, state.idle ? 0.55 : 0.95)
        } else {
            ctx.strokeStyle = Qt.rgba(state.color.r, state.color.g, state.color.b,
                                      state.idle ? 0.55 : 0.95)
        }
        if (root.traceWave(ctx, state, heights, false))
            ctx.stroke()

        // 倒影：镜像波形按压缩比下沉，自基线淡出
        if (state.flow) {
            ctx.fillStyle = root.flowGradient(ctx, state, state.idle ? 0.16 : 0.20)
        } else {
            var refGrad = ctx.createLinearGradient(0, state.baseY, 0,
                state.baseY + state.maxBarH * state.reflectScale)
            refGrad.addColorStop(0, Qt.rgba(state.color.r, state.color.g,
                state.color.b, state.idle ? 0.26 : 0.30))
            refGrad.addColorStop(1, Qt.rgba(state.color.r, state.color.g,
                state.color.b, 0))
            ctx.fillStyle = refGrad
        }
        if (root.traceWave(ctx, state, heights, true))
            ctx.fill()

        // 峰值点：升立即跟随、降缓慢衰减
        if (state.idle || !root.showPeaks) {
            for (var r = 0; r < n; r++)
                root.barPeaks[r] = 0
            return
        }
        for (var p = 0; p < n; p++) {
            var peak = root.advancePeak(p, scaledArr[p])
            if (peak < 1.5 || state.maxBarH < 4)
                continue
            var px = p * (state.barW + state.gap) + state.barW / 2
            var pr = Math.max(1, Math.min(2.2, state.barW * 0.16))
            var py = root.clampActiveY(state.baseY - state.maxBarH * peak / 100.0,
                pr, state)
            var pc = root.itemColor(state, px)
            ctx.fillStyle = Qt.rgba(pc.r, pc.g, pc.b, 0.85)
            ctx.beginPath()
            ctx.arc(px, py, pr, 0, Math.PI * 2)
            ctx.fill()
        }
    }

    // 点阵样式：每柱中心向上堆叠圆点（LED 柱），顶部点亮、底部渐隐；
    // 镜像区画同列淡出的倒影点；可选峰值点。空闲时每列只留一颗随呼吸
    // 波形低幅浮动的圆点（与柱状空闲呼吸同节奏），不读频谱数据。
    function paintDots(state) {
        var ctx = state.ctx
        var n = state.n
        var dotSize = Math.min(6, Math.max(1, state.barW * 0.62), state.maxBarH)
        if (dotSize < 1)
            dotSize = 1
        // 每列最多 10 颗活动点：画布很高时同步放大点距，控制软件渲染开销
        // （旧公式 maxBarH/16 在 4×4 大画布下每列 16 颗，单帧 arc 翻倍）
        var dotStep = Math.max(dotSize * 1.65, state.maxBarH / 10, 2.5)
        var radius = dotSize / 2
        if (state.idle) {
            for (var ii = 0; ii < n; ii++) {
                var iw = 0.5 + 0.5 * Math.sin(state.now * 0.6 + ii * 0.45)
                var bob = Math.max(1, state.maxBarH * (0.04 + 0.10 * iw))
                var ix = ii * (state.barW + state.gap) + state.barW / 2
                var ic = root.itemColor(state, ix)
                var icy = Math.max(radius, state.baseY - radius - bob)
                ctx.fillStyle = Qt.rgba(ic.r, ic.g, ic.b, 0.55)
                ctx.beginPath()
                ctx.arc(ix, icy, radius, 0, Math.PI * 2)
                ctx.fill()
                // 倒影点不越出画布底边（极小高度/缩放过程中兜底）
                var iry = Math.min(state.h - radius,
                    state.baseY + (state.baseY - icy) * state.reflectScale)
                ctx.fillStyle = Qt.rgba(ic.r, ic.g, ic.b, 0.55 * 0.30)
                ctx.beginPath()
                ctx.arc(ix, iry, radius, 0, Math.PI * 2)
                ctx.fill()
                root.barPeaks[ii] = 0
            }
            return
        }
        for (var i = 0; i < n; i++) {
            var scaled = root.bandLevel(state.levels, state.bandCount, n, i)
                * state.amp
            if (scaled > 100)
                scaled = 100
            if (scaled < 0)
                scaled = 0
            var bh = state.maxBarH * scaled / 100.0
            if (bh < 1)
                bh = 1
            var x = i * (state.barW + state.gap) + state.barW / 2
            var c = root.itemColor(state, x)
            var dots = Math.max(1, Math.floor(bh / dotStep))
            for (var k = 0; k < dots; k++) {
                var cy = state.baseY - radius - k * dotStep
                var alpha = 0.40 + 0.55 * (k + 1) / dots
                ctx.fillStyle = Qt.rgba(c.r, c.g, c.b, alpha)
                ctx.beginPath()
                ctx.arc(x, cy, radius, 0, Math.PI * 2)
                ctx.fill()
                // 倒影点：按深度衰减，越远离基线越淡；底边钳制防越界。
                // 隔颗采样（只画偶数序号，每列至多 5 颗），倒影仍在但 arc 减半。
                if ((k % 2) === 0) {
                    var ry = Math.min(state.h - radius,
                        state.baseY + (state.baseY - cy) * state.reflectScale)
                    var rAlpha = alpha * 0.30 * (1 - 0.5 * (k + 1) / dots)
                    if (rAlpha > 0.02) {
                        ctx.fillStyle = Qt.rgba(c.r, c.g, c.b, rAlpha)
                        ctx.beginPath()
                        ctx.arc(x, ry, radius, 0, Math.PI * 2)
                        ctx.fill()
                    }
                }
            }
            if (!root.showPeaks) {
                root.barPeaks[i] = 0
                continue
            }
            var peak = root.advancePeak(i, scaled)
            if (peak < 1.5 || state.maxBarH < 4)
                continue
            var pr = Math.max(1, Math.min(2.2, dotSize * 0.32))
            var py = root.clampActiveY(state.baseY - state.maxBarH * peak / 100.0,
                pr, state)
            ctx.fillStyle = Qt.rgba(c.r, c.g, c.b, 0.9)
            ctx.beginPath()
            ctx.arc(x, py, pr, 0, Math.PI * 2)
            ctx.fill()
        }
    }

    // 镜像样式：以水平中线为中心上下对称的柱体（中线最亮、两端渐隐），
    // 峰值在上下两端对称显示；空闲时柱体随呼吸波形低幅伸缩，不读频谱。
    function paintMirror(state) {
        var ctx = state.ctx
        var n = state.n
        var cy = state.h / 2
        var halfMax = Math.max(1, state.h / 2 - 2)
        var capW = Math.max(1, state.barW - 2)
        for (var i = 0; i < n; i++) {
            var x = i * (state.barW + state.gap)
            var cx = x + state.barW / 2
            var c = root.itemColor(state, cx)
            var scaled = 0
            if (!state.idle) {
                scaled = root.bandLevel(state.levels, state.bandCount, n, i)
                    * state.amp
                if (scaled > 100)
                    scaled = 100
                if (scaled < 0)
                    scaled = 0
            }
            var bh
            if (state.idle) {
                var wave = 0.5 + 0.5 * Math.sin(state.now * 0.6 + i * 0.45)
                bh = Math.max(1, halfMax * (0.04 + 0.10 * wave))
            } else {
                bh = Math.max(1, halfMax * scaled / 100.0)
            }
            if (state.idle) {
                ctx.fillStyle = Qt.rgba(c.r, c.g, c.b, 0.55)
            } else {
                var grad = ctx.createLinearGradient(0, cy - bh, 0, cy + bh)
                grad.addColorStop(0, Qt.rgba(c.r, c.g, c.b, 0.35))
                grad.addColorStop(0.5, Qt.rgba(c.r, c.g, c.b, 0.95))
                grad.addColorStop(1, Qt.rgba(c.r, c.g, c.b, 0.35))
                ctx.fillStyle = grad
            }
            root.roundedRectPath(ctx, x, cy - bh, state.barW, bh * 2,
                Math.min(4, state.barW * 0.4))
            ctx.fill()
            if (state.idle || !root.showPeaks) {
                root.barPeaks[i] = 0
                continue
            }
            var peak = root.advancePeak(i, scaled)
            if (peak < 1.5 || halfMax < 4)
                continue
            var off = halfMax * peak / 100.0
            ctx.fillStyle = Qt.rgba(c.r, c.g, c.b, 0.85)
            ctx.fillRect(x + (state.barW - capW) / 2, cy - off - 2, capW, 2)
            ctx.fillRect(x + (state.barW - capW) / 2, cy + off, capW, 2)
        }
    }

    // 环形样式：以卡片中心为圆心的极坐标放射柱（中心枢纽 + 内环 + 向外
    // 增长的圆角柱 + 外端峰值点）。角度随柱数均分；每根柱按外端 x 采样流光。
    // 画布过小时退化为居中圆点，保证不越界。
    function paintRadial(state) {
        var ctx = state.ctx
        var n = state.n
        var cx = state.w / 2
        var cy = state.h / 2
        var minDim = Math.min(state.w, state.h)
        var inner = Math.max(1, minDim * 0.10)
        var maxLen = minDim / 2 - 2 - 4 - inner
        var hubColor = root.itemColor(state, cx)
        if (maxLen < 2) {
            for (var z = 0; z < n; z++)
                root.barPeaks[z] = 0
            ctx.fillStyle = Qt.rgba(hubColor.r, hubColor.g, hubColor.b, 0.5)
            ctx.beginPath()
            ctx.arc(cx, cy, Math.max(1, minDim / 4), 0, Math.PI * 2)
            ctx.fill()
            return
        }
        // 中心枢纽与内环（空闲/活动都保留，作为环形桶的基座）
        ctx.fillStyle = Qt.rgba(hubColor.r, hubColor.g, hubColor.b,
            state.idle ? 0.10 : 0.16)
        ctx.beginPath()
        ctx.arc(cx, cy, Math.max(1, inner * 0.65), 0, Math.PI * 2)
        ctx.fill()
        ctx.strokeStyle = Qt.rgba(hubColor.r, hubColor.g, hubColor.b, 0.32)
        ctx.lineWidth = 1
        ctx.beginPath()
        ctx.arc(cx, cy, Math.max(1, inner - 1), 0, Math.PI * 2)
        ctx.stroke()
        // 柱宽按中段圆周均分并留约 45% 间隙；小尺寸/多柱时自动变细
        var bw = Math.max(1, Math.min(5,
            (2 * Math.PI * (inner + maxLen * 0.5)) / n * 0.55))
        for (var i = 0; i < n; i++) {
            var angle = i * (Math.PI * 2) / n - Math.PI / 2
            var scaled = 0
            if (!state.idle) {
                scaled = root.bandLevel(state.levels, state.bandCount, n, i)
                    * state.amp
                if (scaled > 100)
                    scaled = 100
                if (scaled < 0)
                    scaled = 0
            }
            var len
            if (state.idle) {
                var wave = 0.5 + 0.5 * Math.sin(state.now * 0.6 + i * 0.45)
                len = Math.max(1, maxLen * (0.04 + 0.10 * wave))
            } else {
                len = Math.max(1, maxLen * scaled / 100.0)
            }
            var cs = Math.cos(angle)
            var tipX = Math.max(0, Math.min(state.w,
                cx + cs * (inner + len)))
            var c = root.itemColor(state, tipX)
            ctx.save()
            ctx.translate(cx, cy)
            ctx.rotate(angle)
            if (state.idle) {
                ctx.fillStyle = Qt.rgba(c.r, c.g, c.b, 0.55)
            } else {
                var grad = ctx.createLinearGradient(inner, 0, inner + len, 0)
                grad.addColorStop(0, Qt.rgba(c.r, c.g, c.b, 0.35))
                grad.addColorStop(1, Qt.rgba(c.r, c.g, c.b, 0.95))
                ctx.fillStyle = grad
            }
            root.roundedBar(ctx, inner, -bw / 2, len, bw,
                Math.min(bw / 2, len / 2))
            ctx.fill()
            if (state.idle || !root.showPeaks) {
                root.barPeaks[i] = 0
            } else {
                var peak = root.advancePeak(i, scaled)
                if (peak >= 1.5 && maxLen >= 4) {
                    var pr = Math.max(1, Math.min(2.2, bw * 0.55))
                    var rDot = inner + maxLen * peak / 100.0 + 2.5
                    rDot = Math.min(minDim / 2 - 2 - pr, rDot)
                    if (rDot > inner + 0.5) {
                        ctx.fillStyle = Qt.rgba(c.r, c.g, c.b, 0.9)
                        ctx.beginPath()
                        ctx.arc(rDot, 0, pr, 0, Math.PI * 2)
                        ctx.fill()
                    }
                }
            }
            ctx.restore()
        }
    }

    // 山脊流光横向渐变（按槽位缓存）：色带/相位/明暗/宽度/柱数/透明度任一
    // 变化，或画布上下文重建时失效重建；否则直接复用上帧渐变。
    function ridgeFlowGradient(ctx, slot, state, alpha) {
        var key = "flow|" + state.w + "|" + state.n + "|" + state.barW + "|"
            + state.gap + "|" + state.flowBaseColor + "|" + state.flowPhase
            + "|" + state.flowDark + "|" + alpha
        var cache = root.ridgeGradCache
        var entry = cache[slot]
        if (!entry || entry.ctx !== ctx || entry.key !== key) {
            entry = { ctx: ctx, key: key,
                grad: root.flowGradient(ctx, state, alpha) }
            cache[slot] = entry
        }
        return entry.grad
    }

    // 山脊静态纵向渐变（按槽位缓存）：颜色/基线/高度/顶部透明度变化时重建。
    function ridgeFillGradient(ctx, slot, state, base, maxH, top) {
        var key = "static|" + state.color + "|" + base + "|" + maxH + "|" + top
        var cache = root.ridgeGradCache
        var entry = cache[slot]
        if (!entry || entry.ctx !== ctx || entry.key !== key) {
            var grad = ctx.createLinearGradient(0, base - maxH, 0, base)
            grad.addColorStop(0, Qt.rgba(state.color.r, state.color.g,
                state.color.b, top))
            grad.addColorStop(1, Qt.rgba(state.color.r, state.color.g,
                state.color.b, 0.015))
            entry = { ctx: ctx, key: key, grad: grad }
            cache[slot] = entry
        }
        return entry.grad
    }

    // 山脊样式：3–4 层平滑曲线自后向前层叠，后层按列号错位并降低幅度形成
    // 回声，基线逐层下移；每层面积填充 + 细描边，仅前层显示峰值点。
    // 空闲时各层画错相呼吸波，不读频谱数据。
    function paintRidge(state) {
        var ctx = state.ctx
        var n = state.n
        if (n < 2)
            return
        var layers = state.h >= 160 ? 4 : 3
        var gap = Math.max(3, (state.h - 4) * 0.16)
        var frontBase = state.h - 2
        for (var l = 0; l < layers; l++) {
            // 基线至少留 2px，极小高度下基线/曲线也不越出画布顶部
            var base = Math.max(2, state.h - 2 - (layers - 1 - l) * gap)
            var maxH = Math.max(1, base - 2)
            if (l === layers - 1)
                frontBase = base
            var factor = 1 - 0.15 * (layers - 1 - l)
            var heights = []
            var scaledArr = []
            for (var i = 0; i < n; i++) {
                var scaled = 0
                var bh
                if (state.idle) {
                    var wave = 0.5 + 0.5 * Math.sin(state.now * 0.6
                        + i * 0.45 + l * 0.9)
                    bh = Math.max(1, maxH * (0.04 + 0.10 * wave))
                } else {
                    var si = (i + l * 2) % n
                    scaled = root.bandLevel(state.levels, state.bandCount, n, si)
                        * state.amp
                    if (scaled > 100)
                        scaled = 100
                    if (scaled < 0)
                        scaled = 0
                    bh = Math.max(1, maxH * scaled * factor / 100.0)
                }
                heights.push(bh)
                scaledArr.push(scaled)
            }
            var layerState = {
                n: n, barW: state.barW, gap: state.gap, baseY: base
            }
            // 面积：静态色自曲线顶部向下淡出；流光为横向彩虹渐变。
            // 渐变按层槽位缓存（fill=2*l、stroke=2*l+1），参数不变跨帧复用。
            if (state.flow) {
                var fillAlpha = state.idle ? 0.08 + 0.03 * l
                    : 0.12 + 0.035 * l
                ctx.fillStyle = root.ridgeFlowGradient(ctx, l * 2, state,
                    fillAlpha)
            } else {
                var top = state.idle ? 0.06 + 0.03 * l : 0.10 + 0.035 * l
                ctx.fillStyle = root.ridgeFillGradient(ctx, l * 2, state,
                    base, maxH, top)
            }
            if (root.traceWave(ctx, layerState, heights, false))
                ctx.fill()
            // 描边：后层淡、前层实
            ctx.lineWidth = Math.max(1.2, Math.min(2.5, state.barW * 0.28))
            ctx.lineJoin = "round"
            ctx.lineCap = "round"
            var strokeAlpha = Math.min(0.95,
                state.idle ? 0.42 + 0.12 * l : 0.58 + 0.16 * l)
            if (state.flow) {
                ctx.strokeStyle = root.ridgeFlowGradient(ctx, l * 2 + 1,
                    state, strokeAlpha)
            } else {
                ctx.strokeStyle = Qt.rgba(state.color.r, state.color.g,
                    state.color.b, strokeAlpha)
            }
            if (root.traceWave(ctx, layerState, heights, false))
                ctx.stroke()
            if (l !== layers - 1)
                continue
            // 仅前层显示峰值点
            if (state.idle || !root.showPeaks) {
                for (var r = 0; r < n; r++)
                    root.barPeaks[r] = 0
                continue
            }
            var frontMax = Math.max(1, frontBase - 2)
            for (var p = 0; p < n; p++) {
                var peak = root.advancePeak(p, scaledArr[p])
                if (peak < 1.5 || frontMax < 4)
                    continue
                var pr = Math.max(1, Math.min(2.2, state.barW * 0.16))
                var px = p * (state.barW + state.gap) + state.barW / 2
                var py = root.clampActiveY(frontBase - frontMax * peak / 100.0,
                    pr, layerState)
                var pc = root.itemColor(state, px)
                ctx.fillStyle = Qt.rgba(pc.r, pc.g, pc.b, 0.85)
                ctx.beginPath()
                ctx.arc(px, py, pr, 0, Math.PI * 2)
                ctx.fill()
            }
        }
    }

    // 星火样式：每列一根细光柱（顶部光点）+ 沿柱顶向上飘升并淡出的星火粒子；
    // 粒子相位/速度/抖动由列号与粒子号确定性生成，空闲时降速且只作低幅漂移，
    // 不读频谱数据。峰值以光柱上方按满量程的圆点显示（适用时）。
    function paintSpark(state) {
        var ctx = state.ctx
        var n = state.n
        var hMax = state.maxBarH
        var stemMax = hMax * 0.72
        var riseSpan = hMax * 0.30
        var count = state.idle ? 2 : (state.h > 160 ? 4 : 3)
        for (var i = 0; i < n; i++) {
            var x = i * (state.barW + state.gap)
            var cx = x + state.barW / 2
            var colC = root.itemColor(state, cx)
            var scaled = 0
            if (!state.idle) {
                scaled = root.bandLevel(state.levels, state.bandCount, n, i)
                    * state.amp
                if (scaled > 100)
                    scaled = 100
                if (scaled < 0)
                    scaled = 0
            }
            var stemH
            if (state.idle) {
                var wave = 0.5 + 0.5 * Math.sin(state.now * 0.6 + i * 0.45)
                stemH = Math.max(1, stemMax * (0.04 + 0.10 * wave))
            } else {
                stemH = Math.max(1, stemMax * scaled / 100.0)
            }
            var sw = Math.max(1, state.barW * 0.42)
            var sx = x + (state.barW - sw) / 2
            ctx.fillStyle = Qt.rgba(colC.r, colC.g, colC.b,
                state.idle ? 0.42 : 0.62)
            root.roundedBar(ctx, sx, state.baseY - stemH, sw, stemH,
                Math.min(2, sw * 0.5))
            ctx.fill()
            // 柱顶光点
            var tipR = Math.max(0.5, Math.min(2.4, sw * 0.55, state.baseY))
            ctx.fillStyle = Qt.rgba(colC.r, colC.g, colC.b,
                state.idle ? 0.60 : 0.95)
            ctx.beginPath()
            ctx.arc(cx, Math.max(tipR, state.baseY - stemH), tipR, 0,
                Math.PI * 2)
            ctx.fill()
            // 星火：确定性伪随机相位，沿柱顶向上飘升并淡出
            for (var p = 0; p < count; p++) {
                var speed = state.idle
                    ? 0.16 + 0.12 * root.sparkNoise(i * 3 + p, 31)
                    : 0.55 + 0.55 * root.sparkNoise(i * 3 + p, 37)
                var life = (state.now * speed
                    + root.sparkNoise(i * 13 + p, 9)) % 1
                var travel = state.idle
                    ? hMax * 0.10
                    : riseSpan * (0.55 + 0.45 * root.sparkNoise(i + p, 17))
                var pr = (0.7 + 0.9 * root.sparkNoise(i * 3 + p, 29))
                    * (state.idle ? 0.8 : 1)
                pr = Math.max(0.6, Math.min(2.2, pr)) * (1 - 0.4 * life)
                pr = Math.min(pr, state.w / 2, state.h / 2)
                var jx = cx + (root.sparkNoise(i * 5 + p, 23) - 0.5)
                    * state.barW * 0.8
                // 横向抖动后按粒子半径钳回画布，极小尺寸下火星也不出界
                jx = Math.max(pr, Math.min(state.w - pr, jx))
                var jy = state.baseY - stemH - life * travel
                if (jy < pr)
                    jy = pr
                var alpha = (1 - life) * (state.idle ? 0.35 : 0.85)
                if (alpha < 0.03)
                    continue
                var pc = root.itemColor(state,
                    Math.max(0, Math.min(state.w, jx)))
                ctx.fillStyle = Qt.rgba(pc.r, pc.g, pc.b, alpha)
                ctx.beginPath()
                ctx.arc(jx, jy, pr, 0, Math.PI * 2)
                ctx.fill()
            }
            if (state.idle || !root.showPeaks) {
                root.barPeaks[i] = 0
                continue
            }
            var peak = root.advancePeak(i, scaled)
            if (peak >= 1.5 && hMax >= 4) {
                var qr = Math.max(1, Math.min(2.2, state.barW * 0.18))
                var qy = root.clampActiveY(state.baseY - hMax * peak / 100.0,
                    qr, state)
                ctx.fillStyle = Qt.rgba(colC.r, colC.g, colC.b, 0.9)
                ctx.beginPath()
                ctx.arc(cx, qy, qr, 0, Math.PI * 2)
                ctx.fill()
            }
        }
    }

    function syncCapture() {
        if (root.instanceId.length > 0)
            AudioVisualizer.setActive(root.instanceId, root.captureActive)
    }

    onVisibleChanged: {
        root.syncCapture()
        spectrumCanvas.requestPaint()
    }
    onPanelVisibleChanged: root.syncCapture()
    onInstanceIdChanged: root.syncCapture()
    onBarColorChanged: spectrumCanvas.requestPaint()
    // onPaint 内读 flowCanvasPhase 不建立绑定依赖，靠 barCanvasColor
    // 的属性变化事件驱动重绘（流光时约 7.5fps）
    onBarCanvasColorChanged: spectrumCanvas.requestPaint()
    onAmplitudeChanged: spectrumCanvas.requestPaint()
    onShowPeaksChanged: spectrumCanvas.requestPaint()
    onStyleChanged: spectrumCanvas.requestPaint()
    onPaletteChanged: spectrumCanvas.requestPaint()
    onHostRowsChanged: spectrumCanvas.requestPaint()
    Component.onCompleted: root.syncCapture()
    Component.onDestruction: {
        if (root.instanceId.length > 0)
            AudioVisualizer.setActive(root.instanceId, false)
    }

    // 空闲呼吸 5fps；levels 变化（播放开始）由 Connections 立即切回 30fps
    Timer {
        interval: root.idleState ? root.idleIntervalMs : 33
        repeat: true
        running: root.captureActive
        onTriggered: spectrumCanvas.requestPaint()
    }

    Connections {
        target: AudioVisualizer
        function onLevelsChanged() {
            var wasIdle = root.idleState
            root.idleState = root.computeIdle()
            if (wasIdle && !root.idleState)
                spectrumCanvas.requestPaint()   // 播放开始：立即重绘
        }
        function onAvailableChanged() {
            root.idleState = root.computeIdle()
            spectrumCanvas.requestPaint()
        }
    }

    Canvas {
        id: spectrumCanvas
        anchors.fill: parent
        onWidthChanged: requestPaint()
        onHeightChanged: requestPaint()

        onPaint: {
            var ctx = getContext("2d")
            var w = width
            var h = height
            if (w <= 2 || h <= 2)
                return
            ctx.clearRect(0, 0, w, h)

            var levels = AudioVisualizer.levels
            if (!levels)
                levels = []
            var bandCount = AudioVisualizer.bandCount || 0
            var available = AudioVisualizer.available
            var amp = root.amplitude / 100.0
            var n = root.barCount
            var gap = Math.max(1, Math.min(3, Math.round(w * 0.006)))
            var barW = (w - gap * (n - 1)) / n
            if (barW < 1)
                return
            var now = Date.now() / 1000.0

            // 空闲判定：采集不可用或整体音量极低 → 呼吸待机
            var peak = 0
            for (var k = 0; k < bandCount; k++) {
                if (levels.length > k && levels[k] > peak)
                    peak = levels[k]
            }
            var idle = !available || peak < 3

            if (root.barPeaks.length !== n) {
                var fresh = []
                for (var f = 0; f < n; f++)
                    fresh.push(0)
                root.barPeaks = fresh
            }

            // 活动区：频谱上移，底部 reflectRatio 留给倒影（大尺寸 1/2，其余 1/3）
            var activeH = h * (1 - root.reflectRatio)
            var baseY = activeH
            var maxBarH = Math.max(1, activeH - 2)
            // 倒影压缩比：倒影区高度 / 活动区高度（1/3 倒影→0.5，1/2 倒影→1.0）
            var reflectScale = root.reflectRatio / (1 - root.reflectRatio)
            var color = root.barCanvasColor
            // 本帧只判一次 owner/相位/明暗：barColor 为整卡唯一流光 owner 时
            // 逐柱按柱中心 x 经 spaceOffset 采样（替换 i * 0.03 手工错峰）；
            // 非 owner/静态色路径不读相位、不注册相位绑定
            var barValue = widgetConfig ? widgetConfig.barColor : null
            var flow = Components.ColorUtils.isFlow(barValue)
                && Components.ColorUtils.flowSiteIsOwner(
                    widgetConfig, "dials", "barColor")
            var flowBaseColor = flow
                ? Components.ColorUtils.flowBase(barValue, "#4d8cff") : ""
            var flowPhase = flow ? Components.ColorUtils.flowCanvasPhase : 0
            var flowDark = Components.ColorUtils.dark
            var col = 0

            // 样式分派：bars（缺省）继续走下方既有柱状路径；wave/dots/mirror/
            // radial/ridge/spark 走各自绘制器。公共状态一次组装传入，避免每帧
            // 重复读取宿主属性与配置。
            var style = root.style
            var state = {
                ctx: ctx, w: w, h: h, n: n, gap: gap, barW: barW,
                baseY: baseY, maxBarH: maxBarH, reflectScale: reflectScale,
                levels: levels, bandCount: bandCount, amp: amp, now: now,
                idle: idle, color: color, flow: flow,
                flowBaseColor: flowBaseColor, flowPhase: flowPhase,
                flowDark: flowDark
            }
            if (style === "wave") {
                root.paintWave(state)
                return
            }
            if (style === "dots") {
                root.paintDots(state)
                return
            }
            if (style === "mirror") {
                root.paintMirror(state)
                return
            }
            if (style === "radial") {
                root.paintRadial(state)
                return
            }
            if (style === "ridge") {
                root.paintRidge(state)
                return
            }
            if (style === "spark") {
                root.paintSpark(state)
                return
            }

            // 倒影渐变：镜像线（活动区底）较强 → 画布底完全淡出（透明近似模糊）
            var refGrad = ctx.createLinearGradient(0, baseY, 0, h)
            refGrad.addColorStop(0, Qt.rgba(color.r, color.g, color.b, 0.35))
            refGrad.addColorStop(1, Qt.rgba(color.r, color.g, color.b, 0))

            // 空闲快路径：扁平矩形 + 低速呼吸，跳过渐变/圆角路径（软件渲染大头）。
            // 空闲柱体仅 4%-14% 高度，实色填充观感与渐变几乎一致。
            // ~12fps 空闲重绘下仍保持低成本（仅 fillRect）。
            if (idle) {
                ctx.fillStyle = Qt.rgba(color.r, color.g, color.b, 0.55)
                for (var bi = 0; bi < n; bi++) {
                    if (flow) {
                        var idleBarColor = Components.ColorUtils.flowColorAt(
                            flowBaseColor, flowPhase,
                            Components.ColorUtils.spaceOffset(
                                bi * (barW + gap) + barW / 2, w), flowDark)
                        ctx.fillStyle = Qt.rgba(idleBarColor.r, idleBarColor.g,
                                                idleBarColor.b, 0.55)
                    }
                    var wave = 0.5 + 0.5 * Math.sin(now * 0.6 + bi * 0.45)
                    var bh = Math.max(1, maxBarH * (0.04 + 0.10 * wave))
                    ctx.fillRect(bi * (barW + gap), baseY - bh, barW, bh)
                    root.barPeaks[bi] = 0
                }
                // 倒影：同款呼吸波形镜像到基线下方，渐变淡出；
                // 流光时逐柱取色（柱体极矮，实色与渐变观感一致，保持快路径）
                ctx.fillStyle = refGrad
                for (var ri = 0; ri < n; ri++) {
                    if (flow) {
                        var idleRefColor = Components.ColorUtils.flowColorAt(
                            flowBaseColor, flowPhase,
                            Components.ColorUtils.spaceOffset(
                                ri * (barW + gap) + barW / 2, w), flowDark)
                        ctx.fillStyle = Qt.rgba(idleRefColor.r, idleRefColor.g,
                                                idleRefColor.b, 0.35)
                    }
                    var rw = 0.5 + 0.5 * Math.sin(now * 0.6 + ri * 0.45)
                    var rbh = Math.max(1, maxBarH * (0.04 + 0.10 * rw)) * reflectScale
                    if (rbh >= 1)
                        ctx.fillRect(ri * (barW + gap), baseY, barW, rbh)
                }
                return
            }

            for (var i = 0; i < n; i++) {
                var level = root.bandLevel(levels, bandCount, n, i)
                var scaled = level * amp
                if (scaled > 100)
                    scaled = 100
                var barH = maxBarH * scaled / 100.0
                if (idle) {
                    var wave = 0.5 + 0.5 * Math.sin(now * 1.8 + i * 0.45)
                    barH = maxBarH * (0.04 + 0.10 * wave)
                }
                if (barH < 1)
                    barH = 1

                var x = col * (barW + gap)
                var y = baseY - barH

                // 流光：本柱按柱中心 x 采样空间相位（横向彩虹），非流光直接用静态色
                var barFillColor = color
                if (flow) {
                    barFillColor = Components.ColorUtils.flowColorAt(
                        flowBaseColor, flowPhase,
                        Components.ColorUtils.spaceOffset(x + barW / 2, w), flowDark)
                }

                // 柱体：底部实色 → 顶部半透明的垂直渐变
                var grad = ctx.createLinearGradient(0, y, 0, baseY)
                grad.addColorStop(0, Qt.rgba(barFillColor.r, barFillColor.g,
                                             barFillColor.b, 0.45))
                grad.addColorStop(1, barFillColor)
                ctx.fillStyle = grad
                root.roundedBar(ctx, x, y, barW, barH, Math.min(4, barW * 0.4))
                ctx.fill()

                // 倒影：活动区底线的镜像，高度按反射区比例压缩，渐变淡出
                var rbh = barH * reflectScale
                if (rbh >= 1) {
                    if (flow) {
                        var flowRefGrad = ctx.createLinearGradient(0, baseY, 0, h)
                        flowRefGrad.addColorStop(0, Qt.rgba(barFillColor.r,
                            barFillColor.g, barFillColor.b, 0.35))
                        flowRefGrad.addColorStop(1, Qt.rgba(barFillColor.r,
                            barFillColor.g, barFillColor.b, 0))
                        ctx.fillStyle = flowRefGrad
                    } else {
                        ctx.fillStyle = refGrad
                    }
                    root.roundedBar(ctx, x, baseY, barW, rbh, Math.min(4, barW * 0.4))
                    ctx.fill()
                }

                // 峰值帽：本柱历史峰值（升立即跟随、降缓慢衰减）
                if (root.showPeaks && !idle) {
                    var prev = root.barPeaks[i]
                    if (scaled > prev)
                        prev = scaled
                    else if (prev > 0)
                        prev -= 1.2
                    if (prev < 0)
                        prev = 0
                    root.barPeaks[i] = prev
                    var capH = maxBarH * prev / 100.0
                    if (capH >= 1) {
                        ctx.fillStyle = Qt.rgba(barFillColor.r, barFillColor.g,
                                                barFillColor.b, 0.85)
                        ctx.fillRect(x + 1, baseY - capH - 2, barW - 2, 2)
                    }
                } else {
                    root.barPeaks[i] = 0
                }
                col++
            }
        }
    }
}