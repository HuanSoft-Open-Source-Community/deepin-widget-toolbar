#version 440

// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// FlowText 的 Qt6 ShaderEffect 顶点阶段。
// QML ShaderEffect 以 std140、binding=0 的 uniform 块传入内建矩阵/透明度与
// 自定义属性；块内成员顺序必须与 FlowText.frag 及 QML 属性声明完全一致。
layout(std140, binding = 0) uniform buf {
    mat4 qt_Matrix;
    float qt_Opacity;
    vec4 glow;
    float phase;
    float span;
    float offset;
    float darkF;
};

layout(location = 0) in vec4 qt_Vertex;
layout(location = 1) in vec2 qt_MultiTexCoord0;

layout(location = 0) out vec2 qt_TexCoord0;

void main()
{
    qt_TexCoord0 = qt_MultiTexCoord0;
    gl_Position = qt_Matrix * qt_Vertex;
}
