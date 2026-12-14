// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QJsonObject>
#include <QList>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QString>
#include <QVariantList>

#include <optional>

// 小组件宿主共享的基础数据类型：
// WidgetInfo（manifest 静态元数据）与 WidgetInstance（已添加实例）。
// 作为依赖最底层，WidgetManager / WidgetGrid / WidgetPackage 等模块复用，
// 避免各模块互相包含形成循环依赖。
namespace WidgetTypes {

// 宿主实现的小组件接口次版本（主版本恒为 1）：与 docs/widget-api.md 里
// "当前宿主接口版本" 保持一致。声明次版本高于本值的组件仍会加载（缺的是宿主
// 尚未提供的能力，组件应自行降级），但 readManifest 会打一条明确告警。
inline constexpr int kApiMinorVersion = 13;

// 面板方向：上/下为横向四行（列从左向右），左/右为纵向四列（行从上向下）。
// 方向**不是**用户设置，而是由单一位置设置（PanelPosition）推导出来，
// 见 widgettoolbarpanel.cpp 的 resolvePosition()。
enum class PanelOrientation {
    Vertical = 0,
    Horizontal = 1,
};

// 面板位置设置（唯一的位置选项）：auto 表示自动跟随 dde-shell 任务栏。
// top/bottom 推导为横向，left/right 推导为纵向。
enum class PanelPosition {
    Auto = 0,
    Top,
    Bottom,
    Left,
    Right,
};

// 非法/缺失值回退到 right（保持旧版"右侧纵向面板"的既有行为）。
inline constexpr PanelPosition kDefaultPanelPosition = PanelPosition::Right;

// dock applet 的 position 枚举与 dde-shell dock 一致：0=Top 1=Right 2=Bottom
// 3=Left；-1 表示未知（dock 未就绪/属性缺失）。
inline constexpr int kDockPositionUnknown = -1;

inline PanelPosition positionFromDockPosition(int dockPosition)
{
    switch (dockPosition) {
    case 0:
        return PanelPosition::Top;
    case 1:
        return PanelPosition::Right;
    case 2:
        return PanelPosition::Bottom;
    case 3:
        return PanelPosition::Left;
    default:
        return PanelPosition::Auto; // 未知：调用方继续走后备解析
    }
}

inline bool isHorizontalPosition(PanelPosition position)
{
    return position == PanelPosition::Top || position == PanelPosition::Bottom;
}

inline PanelOrientation orientationForPosition(PanelPosition position)
{
    return isHorizontalPosition(position) ? PanelOrientation::Horizontal
                                          : PanelOrientation::Vertical;
}

inline QString positionToString(PanelPosition position)
{
    switch (position) {
    case PanelPosition::Auto:
        return QStringLiteral("auto");
    case PanelPosition::Top:
        return QStringLiteral("top");
    case PanelPosition::Bottom:
        return QStringLiteral("bottom");
    case PanelPosition::Left:
        return QStringLiteral("left");
    case PanelPosition::Right:
        return QStringLiteral("right");
    }
    return QStringLiteral("right");
}

// 解析 DConfig/外部写入的字符串：大小写不敏感、去空白；非法/缺失回退 right。
inline PanelPosition positionFromString(const QString &value,
                                        PanelPosition fallback = kDefaultPanelPosition)
{
    const QString normalized = value.trimmed().toLower();
    if (normalized == QLatin1String("auto"))
        return PanelPosition::Auto;
    if (normalized == QLatin1String("top"))
        return PanelPosition::Top;
    if (normalized == QLatin1String("bottom"))
        return PanelPosition::Bottom;
    if (normalized == QLatin1String("left"))
        return PanelPosition::Left;
    if (normalized == QLatin1String("right"))
        return PanelPosition::Right;
    return fallback;
}

// 小组件静态元数据（来自 manifest.json）
struct WidgetInfo {
    QString id;
    QString name;
    QString icon;
    QString description;
    QString version;
    QString apiVersion;
    QString author;
    QString runtime;   // "qml"
    QString entry;     // 相对 widget 目录的入口，如 "main.qml"
    QSize defaultSize;            // 格数 {cols, rows}
    QList<QSize> supportedSizes;  // manifest 允许的占位尺寸（至少含 defaultSize）
    QVariantList settingsSchema;  // manifest 声明的配置项 schema（供配置面板渲染）
    bool builtin = false;
    QString dir;       // 绝对路径或 qrc 前缀（如 ":/widgets/clock"）

    bool isValid() const { return !id.isEmpty() && !entry.isEmpty(); }
};

// 已添加实例（installed.json 中的一条）。
// gridX/gridY 始终是**纵向**槽位（schema v2 起同时是旧版构建的降级镜像），
// 横向槽位另存于 hGridX/hGridY；cols/rows 两方向共享（见 WidgetManager 注释）。
struct WidgetInstance {
    QString instanceId;
    QString widgetId;
    int gridX = -1;
    int gridY = -1;
    int cols = 2;
    int rows = 2;
    // 横向槽位：hasHorizontal=false 表示该实例在横向不参与布局（rows>4 的
    // 第三方组件，横向隐藏但数据保留；切回纵向照常显示）。
    bool hasHorizontal = false;
    int hGridX = -1;
    int hGridY = -1;

    int gridXFor(PanelOrientation orientation) const
    {
        return orientation == PanelOrientation::Horizontal && hasHorizontal ? hGridX
                                                                           : gridX;
    }
    int gridYFor(PanelOrientation orientation) const
    {
        return orientation == PanelOrientation::Horizontal && hasHorizontal ? hGridY
                                                                           : gridY;
    }
    void setGridFor(PanelOrientation orientation, int x, int y)
    {
        if (orientation == PanelOrientation::Horizontal) {
            hGridX = x;
            hGridY = y;
            return;
        }
        gridX = x;
        gridY = y;
    }
    bool hasSlotFor(PanelOrientation orientation) const
    {
        if (orientation == PanelOrientation::Horizontal)
            return hasHorizontal;
        return gridX >= 0 && gridY >= 0;
    }
};

// installed.json 的实例序列化（schema v2）。放在本文件是为了让迁移/镜像逻辑
// 可被纯单元测试覆盖，不依赖 DConfig 与文件系统：
//  - 顶层 gridX/gridY 恒为**纵向**槽位，旧构建（schema v1）只读这两个字段，
//    任何时刻都能降级到纵向布局，不会丢 widget；
//  - 横向槽位保存在可选的 horizontal{gridX,gridY} 对象里；rows>4 的实例不写
//    横向槽位（横向隐藏，切回纵向照常显示）。
inline QJsonObject instanceToJson(const WidgetInstance &inst)
{
    QJsonObject obj;
    obj.insert("instanceId", inst.instanceId);
    obj.insert("widgetId", inst.widgetId);
    obj.insert("gridX", inst.gridX);
    obj.insert("gridY", inst.gridY);
    obj.insert("cols", inst.cols);
    obj.insert("rows", inst.rows);
    if (inst.hasHorizontal) {
        QJsonObject horizontal;
        horizontal.insert("gridX", inst.hGridX);
        horizontal.insert("gridY", inst.hGridY);
        obj.insert("horizontal", horizontal);
    }
    return obj;
}

inline WidgetInstance instanceFromJson(const QJsonObject &obj)
{
    WidgetInstance inst;
    inst.instanceId = obj.value("instanceId").toString();
    inst.widgetId = obj.value("widgetId").toString();
    inst.gridX = obj.value("gridX").toInt(-1);
    inst.gridY = obj.value("gridY").toInt(-1);
    inst.cols = obj.value("cols").toInt(2);
    inst.rows = obj.value("rows").toInt(2);

    // v1 旧清单没有 horizontal 字段：留待 normalize 首次分配（迁移幂等，
    // 分配结果随即以 v2 写回）。横向严格四行，放不下的尺寸不建立横向槽位。
    if (inst.rows <= 4 && obj.contains("horizontal")) {
        const QJsonObject horizontal = obj.value("horizontal").toObject();
        if (horizontal.contains("gridX") && horizontal.contains("gridY")) {
            inst.hasHorizontal = true;
            inst.hGridX = horizontal.value("gridX").toInt(-1);
            inst.hGridY = horizontal.value("gridY").toInt(-1);
        }
    }
    return inst;
}

} // namespace WidgetTypes

// 面板四边几何与弹窗放置的**纯函数**集合（无 Qt GUI 依赖，便于单元测试）。
//
// 面板位置只有四个落点（top/bottom/left/right）：本文件把"边 → 锚定几何"、
// "边 → 弹窗候选位"统一成一份公式，QML 与 C++（WindowGuard / PanelAvoidWatcher）
// 都从这里取数，避免两边各写一套导致边缘不一致。
namespace PanelGeometry {

// 与 DLayerShellWindow::Anchor 位值一致（Left=4, Right=8, Top=1, Bottom=2）
inline constexpr int kAnchorLeft = 4;
inline constexpr int kAnchorRight = 8;
inline constexpr int kAnchorTop = 1;
inline constexpr int kAnchorBottom = 2;

// 弹窗与面板/屏幕边缘的间隙（与 main.qml 历史行为一致：8）
inline constexpr int kPopupGap = 8;

enum Edge {
    EdgeTop = 0,
    EdgeRight = 1,
    EdgeBottom = 2,
    EdgeLeft = 3,
};

// 由 layer-shell anchors 位掩码反推面板所在边。一个方向（Left/Right 或
// Top/Bottom）必然单选；两者都出现或都没有时按 fallback（默认 Right）处理，
// 与 main.qml 的单一 position 设置保持一致。
inline Edge edgeFromAnchors(int anchors, Edge fallback = EdgeRight)
{
    const bool left = anchors & kAnchorLeft;
    const bool right = anchors & kAnchorRight;
    const bool top = anchors & kAnchorTop;
    const bool bottom = anchors & kAnchorBottom;
    if (right && !left)
        return EdgeRight;
    if (left && !right)
        return EdgeLeft;
    if (bottom && !top)
        return EdgeBottom;
    if (top && !bottom)
        return EdgeTop;
    return fallback;
}

// **严格**锚点判定（X11 几何纠偏用）：把 anchors 位掩码解析成面板所在边，
// 无法唯一确定时返回 std::nullopt——调用方必须跳过本次几何纠偏，交给
// dde-shell 模拟层的下一次 pass 收敛，绝不能按 fallback 边强改窗口几何。
//
// 合法组合共 8 种，分两类（layer-shell 下放置都无歧义）：
//  1) 满跨组合（面板既有用法）：横向条 top=Top|Left|Right、bottom=Bottom|Left|Right；
//     纵向面板 left=Left|Top|Bottom、right=Right|Top|Bottom——拉伸轴两条边同时
//     锚定（由屏幕跨度决定尺寸），内容轴由 DLayerShellWindow.preferred* 声明；
//  2) 单边组合：Top / Bottom / Left / Right 单独锚定（另一轴完全未约束）。
//
// 失败的组合包括：Left|Right、Top|Bottom（另一轴两条边同时锚定，既可能是满跨
// 横向条也可能是满跨纵向面板，切换任务栏位置的瞬间会短暂出现——这正是必须
// 跳过纠偏的过渡态）、四条边同时锚定，以及 Top|Left 这类"相邻两边"组合。
// 注意与 edgeFromAnchors 的区别：后者是宽容的"单选方向 + fallback"，供弹窗
// 定位等允许猜测的场景使用，行为保持不变。
inline std::optional<Edge> strictEdgeFromAnchors(int anchors)
{
    const bool left = anchors & kAnchorLeft;
    const bool right = anchors & kAnchorRight;
    const bool top = anchors & kAnchorTop;
    const bool bottom = anchors & kAnchorBottom;

    // 满跨组合：拉伸轴两条边同时锚定，另一轴只锚定一条边
    if (left && right && top != bottom)
        return top ? EdgeTop : EdgeBottom;
    if (top && bottom && left != right)
        return left ? EdgeLeft : EdgeRight;

    // 单边组合：只锚定一条边，其余三条均未锚定
    if (left && !right && !top && !bottom)
        return EdgeLeft;
    if (right && !left && !top && !bottom)
        return EdgeRight;
    if (top && !bottom && !left && !right)
        return EdgeTop;
    if (bottom && !top && !left && !right)
        return EdgeBottom;

    return std::nullopt;
}

inline bool isHorizontalEdge(Edge edge)
{
    return edge == EdgeTop || edge == EdgeBottom;
}

// 面板 DIP 矩形（屏幕绝对坐标）：screen 为该屏几何，width/height 为面板
// 内容尺寸；wantWidth/wantHeight 传 0 表示该轴由屏幕跨度决定（Top/Bottom 的
// 宽度、Left/Right 的高度）。四条 margin 与 DLayerShellWindow 边距同义。
//
// 公式与改动前 X11 右边缘逐字符等价（Right 分支）：
//   x = screen.right() + 1 - width - rightMargin
//   y = screen.top() + topMargin
//   h = screen.height() - topMargin - bottomMargin
inline QRect panelRect(Edge edge, const QRect &screen, int wantWidth, int wantHeight,
                       int topMargin, int rightMargin, int bottomMargin,
                       int leftMargin)
{
    switch (edge) {
    case EdgeTop: {
        const int w = wantWidth > 0 ? wantWidth
                                    : screen.width() - leftMargin - rightMargin;
        return QRect(screen.left() + leftMargin, screen.top() + topMargin, w,
                     wantHeight);
    }
    case EdgeBottom: {
        const int w = wantWidth > 0 ? wantWidth
                                    : screen.width() - leftMargin - rightMargin;
        return QRect(screen.left() + leftMargin,
                     screen.bottom() + 1 - wantHeight - bottomMargin, w,
                     wantHeight);
    }
    case EdgeLeft: {
        const int h = wantHeight > 0
                          ? wantHeight
                          : screen.height() - topMargin - bottomMargin;
        return QRect(screen.left() + leftMargin, screen.top() + topMargin,
                     wantWidth, h);
    }
    case EdgeRight:
    default: {
        const int h = wantHeight > 0
                          ? wantHeight
                          : screen.height() - topMargin - bottomMargin;
        return QRect(screen.right() + 1 - wantWidth - rightMargin,
                     screen.top() + topMargin, wantWidth, h);
    }
    }
}

// 弹窗放置结果：坐标**相对面板窗口内容区**（PanelPopup.popupX/popupY 的语义）。
// 规则（captain 追加要求）：
//  1) 优先放在面板**外侧**且完整落在屏幕内（不遮挡面板）；
//  2) 外侧放不下时，退到面板内侧（允许覆盖面板）；
//  3) 仍放不下（弹窗比可用空间还大）时按屏幕可用几何**双轴夹取**——
//     允许覆盖面板，但绝不越出屏幕。
// mouse 为面板内容区坐标（-1 表示无鼠标来源），只参与轴向居中。
inline QPoint placePopup(Edge edge, const QRect &windowRect, const QSize &popup,
                         const QRect &screenRect, const QPoint &mouse)
{
    if (popup.width() <= 0 || popup.height() <= 0 || windowRect.isEmpty()
        || screenRect.isEmpty())
        return QPoint(0, 0);

    const int panelW = windowRect.width();
    const int panelH = windowRect.height();

    // 交叉轴：跟随鼠标中心，无鼠标来源时在面板中居中；结果先算成窗口相对坐标
    auto crossAxis = [](int mousePos, int panelSpan, int popupSpan) {
        const int pos = mousePos >= 0 ? mousePos - popupSpan / 2
                                      : (panelSpan - popupSpan) / 2;
        return qRound(static_cast<qreal>(pos));
    };

    int outsideX = 0;
    int outsideY = 0;
    int insideX = 0;
    int insideY = 0;
    switch (edge) {
    case EdgeRight:
        outsideX = -popup.width() - kPopupGap;
        insideX = panelW - popup.width() - kPopupGap;
        outsideY = insideY = crossAxis(mouse.y(), panelH, popup.height());
        break;
    case EdgeLeft:
        outsideX = panelW + kPopupGap;
        insideX = kPopupGap;
        outsideY = insideY = crossAxis(mouse.y(), panelH, popup.height());
        break;
    case EdgeTop:
        outsideY = panelH + kPopupGap;
        insideY = kPopupGap;
        outsideX = insideX = crossAxis(mouse.x(), panelW, popup.width());
        break;
    case EdgeBottom:
    default:
        outsideY = -popup.height() - kPopupGap;
        insideY = panelH - popup.height() - kPopupGap;
        outsideX = insideX = crossAxis(mouse.x(), panelW, popup.width());
        break;
    }

    // 屏幕绝对坐标下是否完整可见
    auto globalFits = [&](int wx, int wy) {
        const int gx = windowRect.left() + wx;
        const int gy = windowRect.top() + wy;
        return gx >= screenRect.left() && gy >= screenRect.top()
            && gx + popup.width() <= screenRect.right() + 1
            && gy + popup.height() <= screenRect.bottom() + 1;
    };

    if (globalFits(outsideX, outsideY))
        return QPoint(outsideX, outsideY);
    if (globalFits(insideX, insideY))
        return QPoint(insideX, insideY);

    // 双轴夹取到屏幕可用几何：先换算成屏幕绝对坐标，再夹取，最后转回窗口相对
    int gx = windowRect.left() + outsideX;
    int gy = windowRect.top() + outsideY;
    const int maxGlobalX = qMax(screenRect.left(), screenRect.right() + 1 - popup.width());
    const int maxGlobalY = qMax(screenRect.top(), screenRect.bottom() + 1 - popup.height());
    gx = qBound(screenRect.left(), gx, maxGlobalX);
    gy = qBound(screenRect.top(), gy, maxGlobalY);
    // 用完整矩形再校验一次：极端情况下 popup 比屏幕还大，钳到左上角保证可见
    return QPoint(gx - windowRect.left(), gy - windowRect.top());
}

} // namespace PanelGeometry
