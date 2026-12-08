#version 440

// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// FlowText 的 Qt6 ShaderEffect 片元阶段。色相数学与 FlowText.qml 原内联实现
// 一致：基准色相 + 共享相位 + 左缘空间偏移 + 段内横向渐变；alpha 只取字形
// 纹理，保证卡拉OK 双段仅 alpha 不同的上色方式仍然成立。最终颜色按 Qt Quick
// layer 的预乘约定输出（见 main 末段），否则低 alpha 段会被合成成高亮白雾。
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 glow;
    float phase;
    float span;
    float offset;
    float darkF;
};

// layer 内容自动注入到名为 source 的 sampler；binding=1 与 Qt Quick
// ShaderEffect 的纹理单元约定一致。
layout(binding = 1) uniform sampler2D source;

layout(location = 0) in vec2 qt_TexCoord0;
layout(location = 0) out vec4 fragColor;

float hueFromRgb(vec3 c)
{
    float maxc = max(c.r, max(c.g, c.b));
    float minc = min(c.r, min(c.g, c.b));
    float d = maxc - minc;
    if (d < 0.0001)
        return 0.0;
    float h;
    if (maxc == c.r)
        h = mod((c.g - c.b) / d, 6.0);
    else if (maxc == c.g)
        h = (c.b - c.r) / d + 2.0;
    else
        h = (c.r - c.g) / d + 4.0;
    h /= 6.0;
    return h < 0.0 ? h + 1.0 : h;
}

vec3 hsl2rgb(float h, float s, float l)
{
    vec3 k = clamp(abs(mod(h * 6.0 + vec3(0.0, 4.0, 2.0), 6.0) - 3.0) - 1.0,
                   0.0, 1.0);
    return l + s * (k - 0.5) * (1.0 - abs(2.0 * l - 1.0));
}

void main()
{
    vec4 tex = texture(source, qt_TexCoord0);
    if (tex.a < 0.02) {
        fragColor = vec4(0.0, 0.0, 0.0, 0.0);
        return;
    }
    // 上色 = 基准色相 + 共享相位 + 左缘空间偏移 + 段内横向渐变
    float h = hueFromRgb(glow.rgb) + phase + offset
            + qt_TexCoord0.x * span;
    h -= floor(h);
    vec3 col = hsl2rgb(h, 0.78, darkF > 0.5 ? 0.62 : 0.50);
    // 输出预乘 alpha，与 Qt Quick layer 的合成约定一致：卡拉OK 未唱段
    // alpha 较低时必须同时压暗 RGB，否则会合成成高亮白雾而非淡化。
    fragColor = vec4(col * tex.a, tex.a) * qt_Opacity;
}
