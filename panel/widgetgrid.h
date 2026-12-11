// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "widgettypes.h"

#include <QRect>

// 网格纯算法引擎（无状态、无持久化）：
// 空闲槽搜索、双向联动避让、布局比较等，供 WidgetManager 编排使用。
//
// 两个方向共用同一套 API，由 PanelOrientation 选择坐标来源：
//  - 纵向（Vertical）：4 列、行数不限，槽位在 WidgetInstance::gridX/gridY；
//  - 横向（Horizontal）：4 行、列数不限，槽位在 WidgetInstance::hGridX/hGridY。
// 纵向分支保持改动前的逐行等价逻辑（槽位搜索先 y 后 x、避让只调 gridY），
// 横向分支见各函数注释。
namespace WidgetGrid {

inline constexpr int kColumns = 4;
// 横向严格四行（"四行从左向右"）；rows>4 的实例在横向隐藏，不参与布局。
inline constexpr int kHorizontalRows = 4;

QRect instanceRect(const WidgetTypes::WidgetInstance &inst,
                   WidgetTypes::PanelOrientation orientation =
                       WidgetTypes::PanelOrientation::Vertical);
bool layoutEquals(const QList<WidgetTypes::WidgetInstance> &a,
                  const QList<WidgetTypes::WidgetInstance> &b,
                  WidgetTypes::PanelOrientation orientation =
                      WidgetTypes::PanelOrientation::Vertical);
// 把 inst 放入首个空闲矩形（不移动其它实例）。
// 纵向放不下时追加到最底行下方；横向严格四行，放不下（rows>4）时清除该
// 实例的横向槽位（hasHorizontal=false，切回纵向仍显示），否则追加到最右列。
void placeFirstFree(WidgetTypes::WidgetInstance &inst,
                    const QList<WidgetTypes::WidgetInstance> &others,
                    WidgetTypes::PanelOrientation orientation =
                        WidgetTypes::PanelOrientation::Vertical);
// 双向联动避让：返回避让后的实例列表；fixedId 实例保持原位置（预览用），
// 其它实例保持一个轴不动、只调另一个轴，向最近空闲位置移动。
//  - 纵向：保持 gridX，只调 gridY（中心在上→优先向上，否则向下）；
//  - 横向：保持 hGridY，只调 hGridX（中心在左→优先向左，否则向右）。
// 归一化：尺寸夹取、越界/缺失槽位重新放入首个空闲格、残留重叠沿另一轴
// 避让；横向 rows>4 的实例被隐藏（hasHorizontal=false）。幂等：对已经合法且
// 无重叠的布局返回逐项相等的列表，调用方据此决定是否落盘。
QList<WidgetTypes::WidgetInstance> normalize(
    const QList<WidgetTypes::WidgetInstance> &instances,
    WidgetTypes::PanelOrientation orientation);

QList<WidgetTypes::WidgetInstance> computeAvoidance(
    const QList<WidgetTypes::WidgetInstance> &instances,
    const QString &fixedId, int targetX, int targetY,
    WidgetTypes::PanelOrientation orientation =
        WidgetTypes::PanelOrientation::Vertical);

} // namespace WidgetGrid
