// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

// 卡拉OK歌词文本：在 FlowText（继承 Text）之上把活动句拆成「已唱 / 未唱」两段，
// 已唱段用原色、未唱段用同 RGB + 低 alpha 呈现逐字高亮；非卡拉OK态回退为整句
// 单色，渲染路径与普通 FlowText 完全一致。
//
// 流光兼容（关键约束）：
// FlowText 开启流光时由 ShaderEffect 只采样字形纹理的 alpha，再用统一色相渐变
// 重新上色；因此两段文字只允许 alpha 不同，绝不给未唱段单独换 RGB——静态色
// 下会串色，流光态下也会让两段色相不连续。已唱段 alpha = color.a（通常 1.0），
// 未唱段 alpha = color.a * unsungOpacity。
//
// 富文本用 <font color> 而不是 <span style="color">：Qt 6 的 StyledText 对
// span 内联 style 的颜色解析不可靠（实测会被忽略），而 font color 的
// #AARRGGBB 能稳定保留 alpha，正好满足「仅 alpha 不同」的流光约束。
//
// 用法（歌词卡的活动槽）：
//
//     Components.KaraokeText {
//         plainText: Lyrics.lineAText
//         karaokeActive: Lyrics.activeLineA && Lyrics.karaokeActive
//         sungText: Lyrics.sungText
//         unsungText: Lyrics.unsungText
//         // 其余字号/对齐/颜色/流光/截断属性与 FlowText 相同
//     }
FlowText {
    id: root

    // 整句纯文本（含占位符）。悬停气泡也用它，避免把 HTML 标记展示给用户；
    // 卡拉OK分片缺失时同样用它兜底，防止活动态短暂清空歌词。
    property string plainText: ""
    // 已唱 / 未唱分片；宿主保证二者拼接恒等于活动句纯文本
    property string sungText: ""
    property string unsungText: ""
    // 是否处于逐字高亮状态（由宿主 Lyrics.karaokeActive 与槽位激活态共同决定）
    property bool karaokeActive: false
    // 未唱段相对已唱段的透明度系数（0~1），缺省 0.38
    property real unsungOpacity: 0.38

    // 富文本下 & < > 必须转义，否则歌词里的符号会被当作 HTML 标签解析；
    // 裸换行会被富文本折叠，转成 <br/> 才能保持与纯文本 FlowText 一致的换行语义。
    function htmlEscape(value) {
        var text = String(value)
        text = text.replace(/&/g, "&amp;")
        text = text.replace(/</g, "&lt;")
        text = text.replace(/>/g, "&gt;")
        text = text.replace(/\r\n|\r|\n/g, "<br/>")
        return text
    }

    function hexByte(value) {
        var v = Math.max(0, Math.min(255, Math.round(value)))
        var h = v.toString(16)
        return h.length < 2 ? "0" + h : h
    }

    // QML color → #AARRGGBB（Qt 富文本颜色串按 ARGB 解析，alpha 在前）
    function argbColor(colorValue, alpha) {
        var a = isFinite(alpha) ? Math.max(0, Math.min(1, alpha)) : 1
        return "#" + hexByte(a * 255)
            + hexByte(colorValue.r * 255)
            + hexByte(colorValue.g * 255)
            + hexByte(colorValue.b * 255)
    }

    textFormat: Text.StyledText
    text: {
        // 非卡拉OK态 / 分片缺失：整句单色，与 FlowText 的渲染等价
        if (!root.karaokeActive
                || (root.sungText.length === 0 && root.unsungText.length === 0))
            return root.htmlEscape(root.plainText)
        // 两段共用同一 RGB（color 原色），仅 alpha 不同
        var sungColor = root.argbColor(root.color, root.color.a)
        var unsungColor = root.argbColor(root.color,
                                         root.color.a * root.unsungOpacity)
        return "<font color=\"" + sungColor + "\">"
            + root.htmlEscape(root.sungText) + "</font>"
            + "<font color=\"" + unsungColor + "\">"
            + root.htmlEscape(root.unsungText) + "</font>"
    }
}
