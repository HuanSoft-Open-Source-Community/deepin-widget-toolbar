// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// 面板方向与位置单元测试（纯逻辑，无窗口/无 DConfig）：
//  - WidgetTypes：位置枚举 ↔ 字符串/dock position 映射、JSON v1→v2 迁移与镜像
//  - WidgetGrid：横向四行/列优先、rows>4 隐藏、两个方向 normalize 与幂等
//  - PanelGeometry：四边锚定矩形、弹窗"外侧→内侧→屏幕夹取"与 720/1080 覆盖

#include "widgetgrid.h"
#include "widgettypes.h"

#include <QJsonObject>
#include <QRect>
#include <QSet>
#include <QtTest>

#include <optional>

namespace {

using WidgetTypes::PanelOrientation;
using WidgetTypes::PanelPosition;
using WidgetTypes::WidgetInstance;

WidgetInstance makeInstance(const QString &id, int cols = 2, int rows = 2)
{
    WidgetInstance inst;
    inst.instanceId = id;
    inst.widgetId = QStringLiteral("test.widget");
    inst.cols = cols;
    inst.rows = rows;
    return inst;
}

bool instancesEqual(const WidgetInstance &a, const WidgetInstance &b)
{
    return a.instanceId == b.instanceId && a.widgetId == b.widgetId
        && a.gridX == b.gridX && a.gridY == b.gridY && a.cols == b.cols
        && a.rows == b.rows && a.hasHorizontal == b.hasHorizontal
        && (!a.hasHorizontal
            || (a.hGridX == b.hGridX && a.hGridY == b.hGridY));
}

// 断言：给定方向下所有可见实例两两不重叠且不越界
bool layoutValid(const QList<WidgetInstance> &instances, PanelOrientation orientation)
{
    QList<QRect> rects;
    for (const WidgetInstance &inst : instances) {
        if (orientation == PanelOrientation::Horizontal) {
            if (!inst.hasHorizontal)
                continue; // 横向放不下的实例隐藏，不占位
            if (inst.hGridY < 0 || inst.hGridY + inst.rows > WidgetGrid::kHorizontalRows)
                return false;
            if (inst.hGridX < 0)
                return false;
        } else {
            if (inst.gridX < 0 || inst.gridY < 0)
                return false;
            if (inst.gridX + inst.cols > WidgetGrid::kColumns)
                return false;
        }
        const QRect rect = WidgetGrid::instanceRect(inst, orientation);
        for (const QRect &other : rects) {
            if (rect.intersects(other))
                return false;
        }
        rects.append(rect);
    }
    return true;
}

QString rectToString(const QRect &rect)
{
    return QStringLiteral("(%1,%2 %3x%4)")
        .arg(rect.x())
        .arg(rect.y())
        .arg(rect.width())
        .arg(rect.height());
}

int visibleCount(const QList<WidgetInstance> &instances, PanelOrientation orientation)
{
    int count = 0;
    for (const WidgetInstance &inst : instances) {
        if (orientation != PanelOrientation::Horizontal || inst.hasHorizontal)
            ++count;
    }
    return count;
}

} // namespace

class TestPanelOrientation : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    // ===== 位置映射 =====
    void positionMapping_data();
    void positionMapping();
    void positionStrings();
    void dockPositionMapping_data();
    void dockPositionMapping();
    void orientationFromPosition();

    // ===== JSON 迁移与镜像 =====
    void jsonV1Migration();
    void jsonV2Mirror();
    void jsonRowsTooLargeHasNoHorizontal();
    void jsonRoundTrip_data();
    void jsonRoundTrip();
    void migrationIsIdempotent();

    // ===== 横向网格 =====
    void horizontalFillsFourRowsColumnMajor();
    void horizontalTwoByTwoColumns();
    void horizontalRowsOverFourHidden();
    void horizontalNormalizeRepairsOverlapAndBounds();
    void horizontalNormalizeIdempotent();

    // ===== 双向 normalize（共享尺寸导致另一方向失效）=====
    void resizeThenSwitchBothDirections_data();
    void resizeThenSwitchBothDirections();
    void verticalNormalizeUnchanged();

    // ===== 弹窗放置 =====
    void panelRectFourEdges_data();
    void panelRectFourEdges();
    void panelRectRightMatchesLegacyFormula();
    // ===== 严格锚点与 preferred 内容尺寸（切换任务栏位置的几何回归） =====
    void strictAnchorEdges_data();
    void strictAnchorEdges();
    void preferredContentGeometry_data();
    void preferredContentGeometry();
    void preferredContentIgnoresStretchedWindowSize();
    void popupPreferenceOutside_data();
    void popupPreferenceOutside();
    void popupFallsInsideOrClamps_data();
    void popupFallsInsideOrClamps();
    void popupNeverLeavesScreen_data();
    void popupNeverLeavesScreen();
};

// ===== 位置映射 =====

void TestPanelOrientation::positionMapping_data()
{
    QTest::addColumn<int>("position");
    QTest::newRow("auto") << int(PanelPosition::Auto);
    QTest::newRow("top") << int(PanelPosition::Top);
    QTest::newRow("bottom") << int(PanelPosition::Bottom);
    QTest::newRow("left") << int(PanelPosition::Left);
    QTest::newRow("right") << int(PanelPosition::Right);
}

void TestPanelOrientation::positionMapping()
{
    QFETCH(int, position);
    const PanelPosition pos = static_cast<PanelPosition>(position);
    QCOMPARE(WidgetTypes::positionFromString(WidgetTypes::positionToString(pos)), pos);
    // 大小写/空白无关
    QCOMPARE(WidgetTypes::positionFromString(
                 QStringLiteral("  ") + WidgetTypes::positionToString(pos).toUpper()),
             pos);
    // 非法值回退到默认（right）
    QCOMPARE(WidgetTypes::positionFromString(QStringLiteral("nowhere")),
             WidgetTypes::kDefaultPanelPosition);
    QCOMPARE(WidgetTypes::positionFromString(QString()),
             WidgetTypes::kDefaultPanelPosition);
    // 调用方显式兜底优先
    QCOMPARE(WidgetTypes::positionFromString(QStringLiteral("bad"), PanelPosition::Top),
             PanelPosition::Top);
}

void TestPanelOrientation::positionStrings()
{
    QCOMPARE(WidgetTypes::positionToString(PanelPosition::Auto), QStringLiteral("auto"));
    QCOMPARE(WidgetTypes::positionToString(PanelPosition::Top), QStringLiteral("top"));
    QCOMPARE(WidgetTypes::positionToString(PanelPosition::Bottom), QStringLiteral("bottom"));
    QCOMPARE(WidgetTypes::positionToString(PanelPosition::Left), QStringLiteral("left"));
    QCOMPARE(WidgetTypes::positionToString(PanelPosition::Right), QStringLiteral("right"));
    // 默认值必须是 right（旧版本行为：贴右边缘）
    QCOMPARE(WidgetTypes::kDefaultPanelPosition, PanelPosition::Right);
}

void TestPanelOrientation::dockPositionMapping_data()
{
    QTest::addColumn<int>("dockPosition");
    QTest::addColumn<int>("expected");

    QTest::newRow("0-top") << 0 << int(PanelPosition::Top);
    QTest::newRow("1-right") << 1 << int(PanelPosition::Right);
    QTest::newRow("2-bottom") << 2 << int(PanelPosition::Bottom);
    QTest::newRow("3-left") << 3 << int(PanelPosition::Left);
    QTest::newRow("unknown--1") << WidgetTypes::kDockPositionUnknown << int(PanelPosition::Auto);
    QTest::newRow("unknown-4") << 4 << int(PanelPosition::Auto);
    QTest::newRow("unknown-99") << 99 << int(PanelPosition::Auto);
}

void TestPanelOrientation::dockPositionMapping()
{
    QFETCH(int, dockPosition);
    QFETCH(int, expected);
    QCOMPARE(WidgetTypes::positionFromDockPosition(dockPosition),
             static_cast<PanelPosition>(expected));
}

void TestPanelOrientation::orientationFromPosition()
{
    QCOMPARE(WidgetTypes::orientationForPosition(PanelPosition::Top),
             PanelOrientation::Horizontal);
    QCOMPARE(WidgetTypes::orientationForPosition(PanelPosition::Bottom),
             PanelOrientation::Horizontal);
    QCOMPARE(WidgetTypes::orientationForPosition(PanelPosition::Left),
             PanelOrientation::Vertical);
    QCOMPARE(WidgetTypes::orientationForPosition(PanelPosition::Right),
             PanelOrientation::Vertical);
    QCOMPARE(WidgetTypes::orientationForPosition(PanelPosition::Auto),
             PanelOrientation::Vertical);
    QVERIFY(WidgetTypes::isHorizontalPosition(PanelPosition::Top));
    QVERIFY(WidgetTypes::isHorizontalPosition(PanelPosition::Bottom));
    QVERIFY(!WidgetTypes::isHorizontalPosition(PanelPosition::Left));
    QVERIFY(!WidgetTypes::isHorizontalPosition(PanelPosition::Right));
}

// ===== JSON 迁移与镜像 =====

void TestPanelOrientation::jsonV1Migration()
{
    // v1 旧清单：只有 gridX/gridY，没有 horizontal 字段
    QJsonObject v1;
    v1.insert("instanceId", "w1");
    v1.insert("widgetId", "test.widget");
    v1.insert("gridX", 1);
    v1.insert("gridY", 2);
    v1.insert("cols", 2);
    v1.insert("rows", 2);

    const WidgetInstance inst = WidgetTypes::instanceFromJson(v1);
    QCOMPARE(inst.gridX, 1);
    QCOMPARE(inst.gridY, 2);
    QVERIFY(!inst.hasHorizontal); // 尚未分配横向槽位，由 normalize 首次迁移

    // 迁移后首次写入仍是 v2：顶层 gridX/gridY 是纵向镜像，旧构建可降级读
    QList<WidgetInstance> layout{inst};
    layout = WidgetGrid::normalize(layout, PanelOrientation::Horizontal);
    QCOMPARE(layout.size(), 1);
    QVERIFY(layout.first().hasHorizontal);
    QCOMPARE(layout.first().gridX, 1); // 纵向坐标原样保留
    QCOMPARE(layout.first().gridY, 2);

    const QJsonObject v2 = WidgetTypes::instanceToJson(layout.first());
    QCOMPARE(v2.value("gridX").toInt(), 1);
    QCOMPARE(v2.value("gridY").toInt(), 2);
    QVERIFY(v2.contains("horizontal"));
    QCOMPARE(v2.value("horizontal").toObject().value("gridX").toInt(), 0);
    QCOMPARE(v2.value("horizontal").toObject().value("gridY").toInt(), 0);
}

void TestPanelOrientation::jsonV2Mirror()
{
    WidgetInstance inst = makeInstance("w1", 2, 2);
    inst.gridX = 2;
    inst.gridY = 5;
    inst.hasHorizontal = true;
    inst.hGridX = 7;
    inst.hGridY = 1;

    const QJsonObject obj = WidgetTypes::instanceToJson(inst);
    // 顶层是纵向坐标（旧构建降级读得到纵向布局）
    QCOMPARE(obj.value("gridX").toInt(), 2);
    QCOMPARE(obj.value("gridY").toInt(), 5);
    // 横向坐标单独存放
    QCOMPARE(obj.value("horizontal").toObject().value("gridX").toInt(), 7);
    QCOMPARE(obj.value("horizontal").toObject().value("gridY").toInt(), 1);
    // 同一方向内两套槽位互不串用
    QCOMPARE(inst.gridXFor(PanelOrientation::Vertical), 2);
    QCOMPARE(inst.gridYFor(PanelOrientation::Vertical), 5);
    QCOMPARE(inst.gridXFor(PanelOrientation::Horizontal), 7);
    QCOMPARE(inst.gridYFor(PanelOrientation::Horizontal), 1);
}

void TestPanelOrientation::jsonRowsTooLargeHasNoHorizontal()
{
    // 横向严格四行：rows>4 的实例即使文件里有 horizontal 字段也不建立槽位
    QJsonObject obj;
    obj.insert("instanceId", "w1");
    obj.insert("widgetId", "test.widget");
    obj.insert("gridX", 0);
    obj.insert("gridY", 0);
    obj.insert("cols", 2);
    obj.insert("rows", 5);
    QJsonObject horizontal;
    horizontal.insert("gridX", 0);
    horizontal.insert("gridY", 0);
    obj.insert("horizontal", horizontal);

    const WidgetInstance inst = WidgetTypes::instanceFromJson(obj);
    QVERIFY(!inst.hasHorizontal);
    QCOMPARE(inst.gridYFor(PanelOrientation::Vertical), 0);
}

void TestPanelOrientation::jsonRoundTrip_data()
{
    QTest::addColumn<bool>("hasHorizontal");
    QTest::addColumn<bool>("largeRows");
    QTest::newRow("vertical-only") << false << false;
    QTest::newRow("both-directions") << true << false;
    QTest::newRow("rows-over-four") << false << true;
}

void TestPanelOrientation::jsonRoundTrip()
{
    QFETCH(bool, hasHorizontal);
    QFETCH(bool, largeRows);

    WidgetInstance inst = makeInstance("w-round", 2, largeRows ? 5 : 2);
    inst.gridX = 3;
    inst.gridY = 4;
    inst.hasHorizontal = hasHorizontal;
    if (hasHorizontal) {
        inst.hGridX = 2;
        inst.hGridY = 0;
    }

    const WidgetInstance parsed = WidgetTypes::instanceFromJson(WidgetTypes::instanceToJson(inst));
    QVERIFY(instancesEqual(inst, parsed));
}

void TestPanelOrientation::migrationIsIdempotent()
{
    // 旧 v1 清单：两个 2x2 共用纵向槽位，横向槽位缺省 → 首次 normalize 迁移
    QList<WidgetInstance> layout;
    for (int i = 0; i < 3; ++i) {
        WidgetInstance inst = makeInstance(QStringLiteral("w%1").arg(i), 2, 2);
        inst.gridX = i % WidgetGrid::kColumns;
        inst.gridY = i;
        layout.append(inst);
    }

    const QList<WidgetInstance> once = WidgetGrid::normalize(layout, PanelOrientation::Horizontal);
    QVERIFY(layoutValid(once, PanelOrientation::Horizontal));
    QCOMPARE(visibleCount(once, PanelOrientation::Horizontal), 3);

    // 迁移落盘再读回：第二次 normalize 不应再改动任何槽位
    QList<WidgetInstance> reloaded;
    for (const WidgetInstance &inst : once)
        reloaded.append(WidgetTypes::instanceFromJson(WidgetTypes::instanceToJson(inst)));
    const QList<WidgetInstance> twice = WidgetGrid::normalize(reloaded, PanelOrientation::Horizontal);
    QVERIFY(WidgetGrid::layoutEquals(once, twice, PanelOrientation::Horizontal));
}

// ===== 横向网格 =====

void TestPanelOrientation::horizontalFillsFourRowsColumnMajor()
{
    QList<WidgetInstance> layout;
    for (int i = 0; i < 6; ++i) {
        WidgetInstance inst = makeInstance(QStringLiteral("one%1").arg(i), 1, 1);
        WidgetGrid::placeFirstFree(inst, layout, PanelOrientation::Horizontal);
        layout.append(inst);
    }
    // 先填满第一列四行，再进第二列：列优先、从左向右
    const int expectedX[6] = {0, 0, 0, 0, 1, 1};
    const int expectedY[6] = {0, 1, 2, 3, 0, 1};
    for (int i = 0; i < layout.size(); ++i) {
        QCOMPARE(layout[i].hGridX, expectedX[i]);
        QCOMPARE(layout[i].hGridY, expectedY[i]);
    }
    QVERIFY(layoutValid(layout, PanelOrientation::Horizontal));
}

void TestPanelOrientation::horizontalTwoByTwoColumns()
{
    QList<WidgetInstance> layout;
    for (int i = 0; i < 3; ++i) {
        WidgetInstance inst = makeInstance(QStringLiteral("big%1").arg(i), 2, 2);
        WidgetGrid::placeFirstFree(inst, layout, PanelOrientation::Horizontal);
        layout.append(inst);
    }
    // 2x2 无法塞进列 1（与列 0 的两块横向重叠），因此前两块占列 0，
    // 第三块落到列 2（列从左向右递增，严格四行内放下）
    const int expectedX[3] = {0, 0, 2};
    const int expectedY[3] = {0, 2, 0};
    for (int i = 0; i < layout.size(); ++i) {
        QCOMPARE(layout[i].hGridX, expectedX[i]);
        QCOMPARE(layout[i].hGridY, expectedY[i]);
    }
    QVERIFY(layoutValid(layout, PanelOrientation::Horizontal));

    // 混合尺寸 1x1 填补空隙：列 0/1 被上下两块 2x2 占满，列 2 的 (2,0) 上下
    // 两块 2x2 占 y0-1，因此首个空闲格是 (2,2)
    WidgetInstance small = makeInstance("small", 1, 1);
    WidgetGrid::placeFirstFree(small, layout, PanelOrientation::Horizontal);
    QCOMPARE(small.hGridX, 2);
    QCOMPARE(small.hGridY, 2);
    layout.append(small);
    QVERIFY(layoutValid(layout, PanelOrientation::Horizontal));
}

void TestPanelOrientation::horizontalRowsOverFourHidden()
{
    WidgetInstance tall = makeInstance("tall", 1, 5);
    QList<WidgetInstance> layout;
    WidgetGrid::placeFirstFree(tall, layout, PanelOrientation::Horizontal);
    // 横向四行放不下：不建立横向槽位（切回纵向仍然显示）
    QVERIFY(!tall.hasHorizontal);
    QCOMPARE(tall.gridYFor(PanelOrientation::Vertical), -1);

    // normalize 也不会为它建立槽位，且不影响其它实例
    WidgetInstance normal = makeInstance("normal", 2, 2);
    QList<WidgetInstance> mixed{tall, normal};
    const QList<WidgetInstance> normalized = WidgetGrid::normalize(mixed, PanelOrientation::Horizontal);
    QCOMPARE(visibleCount(normalized, PanelOrientation::Horizontal), 1);
    for (const WidgetInstance &inst : normalized) {
        if (inst.instanceId == "tall")
            QVERIFY(!inst.hasHorizontal);
        else
            QVERIFY(inst.hasHorizontal);
    }
    QVERIFY(layoutValid(normalized, PanelOrientation::Horizontal));

    // 纵向 normalize 后它仍在（不丢实例）
    const QList<WidgetInstance> vertical = WidgetGrid::normalize(normalized, PanelOrientation::Vertical);
    QCOMPARE(vertical.size(), 2);
    QVERIFY(layoutValid(vertical, PanelOrientation::Vertical));
}

void TestPanelOrientation::horizontalNormalizeRepairsOverlapAndBounds()
{
    // 越界（y=3 + rows=2 > 4）与重叠（两个 2x2 都在 col0）
    WidgetInstance out = makeInstance("out", 2, 2);
    out.hasHorizontal = true;
    out.hGridX = 0;
    out.hGridY = 3;
    WidgetInstance overlap = makeInstance("overlap", 2, 2);
    overlap.hasHorizontal = true;
    overlap.hGridX = 0;
    overlap.hGridY = 0;
    WidgetInstance clean = makeInstance("clean", 2, 2);
    clean.hasHorizontal = true;
    clean.hGridX = 2;
    clean.hGridY = 0;

    const QList<WidgetInstance> normalized =
        WidgetGrid::normalize({out, overlap, clean}, PanelOrientation::Horizontal);
    QVERIFY(layoutValid(normalized, PanelOrientation::Horizontal));
    QCOMPARE(visibleCount(normalized, PanelOrientation::Horizontal), 3);
    // 合法实例不被无谓搬动
    for (const WidgetInstance &inst : normalized) {
        if (inst.instanceId == "clean") {
            QCOMPARE(inst.hGridX, 2);
            QCOMPARE(inst.hGridY, 0);
        }
    }
}

void TestPanelOrientation::horizontalNormalizeIdempotent()
{
    QList<WidgetInstance> layout;
    for (int i = 0; i < 4; ++i) {
        WidgetInstance inst = makeInstance(QStringLiteral("w%1").arg(i), 2, 2);
        inst.hasHorizontal = true;
        inst.hGridX = (i % 2) * 2;
        inst.hGridY = (i / 2) * 2;
        layout.append(inst);
    }
    const QList<WidgetInstance> once = WidgetGrid::normalize(layout, PanelOrientation::Horizontal);
    QVERIFY(WidgetGrid::layoutEquals(layout, once, PanelOrientation::Horizontal));
    const QList<WidgetInstance> twice = WidgetGrid::normalize(once, PanelOrientation::Horizontal);
    QVERIFY(WidgetGrid::layoutEquals(once, twice, PanelOrientation::Horizontal));
}

// ===== 双向 normalize =====

void TestPanelOrientation::resizeThenSwitchBothDirections_data()
{
    QTest::addColumn<int>("startOrientation");
    QTest::addColumn<int>("cols");
    QTest::addColumn<int>("rows");
    QTest::newRow("horizontal-4x4-then-vertical") << int(PanelOrientation::Horizontal) << 4 << 4;
    QTest::newRow("horizontal-4x1-then-vertical") << int(PanelOrientation::Horizontal) << 4 << 1;
    QTest::newRow("vertical-4x4-then-horizontal") << int(PanelOrientation::Vertical) << 4 << 4;
    QTest::newRow("vertical-4x1-then-horizontal") << int(PanelOrientation::Vertical) << 4 << 1;
}

void TestPanelOrientation::resizeThenSwitchBothDirections()
{
    QFETCH(int, startOrientation);
    QFETCH(int, cols);
    QFETCH(int, rows);

    // 另一方向先摆一个合法布局（模拟用户的原有布局）
    QList<WidgetInstance> layout;
    for (int i = 0; i < 3; ++i) {
        WidgetInstance inst = makeInstance(QStringLiteral("w%1").arg(i), 2, 2);
        inst.hasHorizontal = true;
        inst.hGridX = i;
        inst.hGridY = 0;
        inst.gridX = 0;
        inst.gridY = i * 2;
        layout.append(inst);
    }

    // 用户在活动方向把某个 2x2 放大到 4x4 / 4x1：共享 cols/rows 会同时影响另一方向
    WidgetInstance &resized = layout[0];
    resized.cols = cols;
    resized.rows = rows;
    const PanelOrientation start = static_cast<PanelOrientation>(startOrientation);
    const PanelOrientation other = start == PanelOrientation::Horizontal
        ? PanelOrientation::Vertical : PanelOrientation::Horizontal;

    // 与 WidgetManager::setInstanceSize 一致：两个方向都必须 normalize
    QList<WidgetInstance> result = WidgetGrid::normalize(layout, PanelOrientation::Horizontal);
    result = WidgetGrid::normalize(result, PanelOrientation::Vertical);

    QVERIFY(layoutValid(result, PanelOrientation::Horizontal));
    QVERIFY(layoutValid(result, PanelOrientation::Vertical));
    QCOMPARE(result.size(), 3);
    // 反向切回后仍然合法、幂等（不丢槽位、不重叠）
    QList<WidgetInstance> back = WidgetGrid::normalize(result, other);
    QVERIFY(layoutValid(back, other));
    const QList<WidgetInstance> again = WidgetGrid::normalize(back, other);
    QVERIFY(WidgetGrid::layoutEquals(back, again, other));
    const QList<WidgetInstance> startAgain = WidgetGrid::normalize(back, start);
    QVERIFY(layoutValid(startAgain, start));
}

void TestPanelOrientation::verticalNormalizeUnchanged()
{
    // 纵向旧行为：4 列、行数不限；越界右移的实例被放回（先 y 后 x 的空闲搜索）
    QList<WidgetInstance> layout;
    WidgetInstance a = makeInstance("a", 4, 1);
    a.gridX = 0;
    a.gridY = 0;
    WidgetInstance b = makeInstance("b", 4, 1);
    b.gridX = 3; // 3+4 > 4：越界
    b.gridY = 1;
    layout << a << b;

    const QList<WidgetInstance> normalized = WidgetGrid::normalize(layout, PanelOrientation::Vertical);
    QVERIFY(layoutValid(normalized, PanelOrientation::Vertical));
    QCOMPARE(normalized.size(), 2);
    // a 保持原位置
    for (const WidgetInstance &inst : normalized) {
        if (inst.instanceId == "a") {
            QCOMPARE(inst.gridX, 0);
            QCOMPARE(inst.gridY, 0);
        }
    }
    // 横向字段不受纵向 normalize 影响（未建立槽位的仍无槽位）
    for (const WidgetInstance &inst : normalized)
        QVERIFY(!inst.hasHorizontal);
}

// ===== 弹窗放置 =====

void TestPanelOrientation::panelRectFourEdges_data()
{
    QTest::addColumn<int>("edge");
    QTest::addColumn<int>("wantWidth");
    QTest::addColumn<int>("wantHeight");
    QTest::newRow("top") << int(PanelGeometry::EdgeTop) << 0 << 414;
    QTest::newRow("bottom") << int(PanelGeometry::EdgeBottom) << 0 << 414;
    QTest::newRow("left") << int(PanelGeometry::EdgeLeft) << 380 << 0;
    QTest::newRow("right") << int(PanelGeometry::EdgeRight) << 380 << 0;
}

void TestPanelOrientation::panelRectFourEdges()
{
    QFETCH(int, edge);
    QFETCH(int, wantWidth);
    QFETCH(int, wantHeight);

    const QRect screen(0, 0, 1280, 720);
    const int topMargin = 12;
    const int rightMargin = 20;
    const int bottomMargin = 16;
    const int leftMargin = 24;
    const QRect rect = PanelGeometry::panelRect(static_cast<PanelGeometry::Edge>(edge), screen,
                                               wantWidth, wantHeight, topMargin, rightMargin,
                                               bottomMargin, leftMargin);
    // 四边都贴住对应边缘，且不越出屏幕
    QVERIFY(screen.contains(rect));
    switch (edge) {
    case PanelGeometry::EdgeTop:
        QCOMPARE(rect.top(), screen.top() + topMargin);
        QCOMPARE(rect.left(), screen.left() + leftMargin);
        QCOMPARE(rect.height(), wantHeight);
        QCOMPARE(rect.width(), screen.width() - leftMargin - rightMargin);
        break;
    case PanelGeometry::EdgeBottom:
        QCOMPARE(rect.bottom(), screen.bottom() - bottomMargin);
        QCOMPARE(rect.height(), wantHeight);
        QCOMPARE(rect.width(), screen.width() - leftMargin - rightMargin);
        break;
    case PanelGeometry::EdgeLeft:
        QCOMPARE(rect.left(), screen.left() + leftMargin);
        QCOMPARE(rect.width(), wantWidth);
        QCOMPARE(rect.top(), screen.top() + topMargin);
        QCOMPARE(rect.bottom(), screen.bottom() - bottomMargin);
        break;
    case PanelGeometry::EdgeRight:
        QCOMPARE(rect.right(), screen.right() - rightMargin);
        QCOMPARE(rect.width(), wantWidth);
        QCOMPARE(rect.top(), screen.top() + topMargin);
        break;
    }
}

void TestPanelOrientation::panelRectRightMatchesLegacyFormula()
{
    // 与改动前右边缘公式逐字符等价：x = screen.right() + 1 - width - rightMargin
    const QRect screen(0, 0, 1920, 1080);
    const QRect rect = PanelGeometry::panelRect(PanelGeometry::EdgeRight, screen, 380, 0,
                                               12, 20, 16, 24);
    QCOMPARE(rect.x(), screen.right() + 1 - 380 - 20);
    QCOMPARE(rect.y(), screen.top() + 12);
    QCOMPARE(rect.height(), screen.height() - 12 - 16);
}

// ===== 严格锚点与 preferred 内容尺寸 =====

void TestPanelOrientation::strictAnchorEdges_data()
{
    QTest::addColumn<int>("anchors");
    QTest::addColumn<bool>("valid");
    QTest::addColumn<int>("expected");
    // 宽容版 edgeFromAnchors 对该掩码的结果（fallback 传 EdgeBottom）：用来锁定
    // "新增严格判定不改变既有调用点行为"。
    QTest::addColumn<int>("legacyExpected");

    const int left = PanelGeometry::kAnchorLeft;
    const int right = PanelGeometry::kAnchorRight;
    const int top = PanelGeometry::kAnchorTop;
    const int bottom = PanelGeometry::kAnchorBottom;
    const int fallback = int(PanelGeometry::EdgeBottom);

    // 8 种合法组合：四条边的满跨组合（拉伸轴两条边同时锚定，面板既有用法）
    // + 四条边的单边组合（仅锚定一条边）。
    QTest::newRow("top-full") << (top | left | right) << true << int(PanelGeometry::EdgeTop)
                              << int(PanelGeometry::EdgeTop);
    QTest::newRow("bottom-full") << (bottom | left | right) << true
                                 << int(PanelGeometry::EdgeBottom)
                                 << int(PanelGeometry::EdgeBottom);
    QTest::newRow("left-full") << (left | top | bottom) << true
                               << int(PanelGeometry::EdgeLeft)
                               << int(PanelGeometry::EdgeLeft);
    QTest::newRow("right-full") << (right | top | bottom) << true
                                << int(PanelGeometry::EdgeRight)
                                << int(PanelGeometry::EdgeRight);
    QTest::newRow("top-single") << top << true << int(PanelGeometry::EdgeTop)
                                << int(PanelGeometry::EdgeTop);
    QTest::newRow("bottom-single") << bottom << true << int(PanelGeometry::EdgeBottom)
                                   << int(PanelGeometry::EdgeBottom);
    QTest::newRow("left-single") << left << true << int(PanelGeometry::EdgeLeft)
                                 << int(PanelGeometry::EdgeLeft);
    QTest::newRow("right-single") << right << true << int(PanelGeometry::EdgeRight)
                                  << int(PanelGeometry::EdgeRight);

    // 过渡/非法组合：无法唯一判定所在边，必须返回失败让调用方跳过本次纠偏。
    // Left|Right、Top|Bottom 是切换任务栏位置瞬间（anchors 已变、方向尚未
    // 定型）会短暂出现的组合。
    QTest::newRow("none") << 0 << false << 0 << fallback;
    QTest::newRow("left-right-transition") << (left | right) << false << 0 << fallback;
    QTest::newRow("top-bottom-transition") << (top | bottom) << false << 0 << fallback;
    QTest::newRow("all-four") << (top | bottom | left | right) << false << 0 << fallback;
    // 相邻两边：宽容版按"先水平后垂直"的顺序猜成 Left/Right（这正是严格版
    // 必须拒绝的模糊输入），严格版判失败。
    QTest::newRow("top-left-adjacent") << (top | left) << false << 0
                                       << int(PanelGeometry::EdgeLeft);
    QTest::newRow("bottom-right-adjacent") << (bottom | right) << false << 0
                                           << int(PanelGeometry::EdgeRight);
}

void TestPanelOrientation::strictAnchorEdges()
{
    QFETCH(int, anchors);
    QFETCH(bool, valid);
    QFETCH(int, expected);
    QFETCH(int, legacyExpected);

    const std::optional<PanelGeometry::Edge> edge =
        PanelGeometry::strictEdgeFromAnchors(anchors);
    QCOMPARE(edge.has_value(), valid);
    if (valid)
        QCOMPARE(int(*edge), expected);

    // 兼容性：宽容版 edgeFromAnchors 的既有行为不变（行为锁定在数据表里）。
    QCOMPARE(int(PanelGeometry::edgeFromAnchors(anchors, PanelGeometry::EdgeBottom)),
             legacyExpected);
}

void TestPanelOrientation::preferredContentGeometry_data()
{
    QTest::addColumn<int>("edge");
    QTest::addColumn<int>("preferredWidth");
    QTest::addColumn<int>("preferredHeight");

    // 与 main.qml 一致：横向条（top/bottom）内容高 422；纵向面板（left/right）
    // 内容宽 380（contentWidth 360 + 2×contentPadding 10）。拉伸轴传 0 =
    // 由屏幕跨度决定（与 WindowGuard 的调用方式相同）。
    QTest::newRow("top") << int(PanelGeometry::EdgeTop) << 0 << 422;
    QTest::newRow("bottom") << int(PanelGeometry::EdgeBottom) << 0 << 422;
    QTest::newRow("left") << int(PanelGeometry::EdgeLeft) << 380 << 0;
    QTest::newRow("right") << int(PanelGeometry::EdgeRight) << 380 << 0;
}

void TestPanelOrientation::preferredContentGeometry()
{
    QFETCH(int, edge);
    QFETCH(int, preferredWidth);
    QFETCH(int, preferredHeight);

    const QRect screen(0, 0, 1920, 1080);
    const int topMargin = 12;
    const int rightMargin = 20;
    const int bottomMargin = 16;
    const int leftMargin = 24;
    const QRect rect = PanelGeometry::panelRect(static_cast<PanelGeometry::Edge>(edge), screen,
                                                preferredWidth, preferredHeight, topMargin,
                                                rightMargin, bottomMargin, leftMargin);

    QVERIFY2(screen.contains(rect), qPrintable(rectToString(rect)));
    switch (edge) {
    case PanelGeometry::EdgeTop:
        QCOMPARE(rect.height(), 422);                       // 内容轴 = preferred 高
        QCOMPARE(rect.width(), screen.width() - leftMargin - rightMargin); // 拉伸轴
        break;
    case PanelGeometry::EdgeBottom:
        QCOMPARE(rect.height(), 422);
        QCOMPARE(rect.width(), screen.width() - leftMargin - rightMargin);
        QCOMPARE(rect.bottom(), screen.bottom() - bottomMargin);
        break;
    case PanelGeometry::EdgeLeft:
        QCOMPARE(rect.width(), 380);                        // 内容轴 = preferred 宽
        QCOMPARE(rect.height(), screen.height() - topMargin - bottomMargin); // 拉伸轴
        break;
    case PanelGeometry::EdgeRight:
        QCOMPARE(rect.width(), 380);
        QCOMPARE(rect.height(), screen.height() - topMargin - bottomMargin);
        QCOMPARE(rect.right(), screen.right() - rightMargin);
        break;
    }
}

void TestPanelOrientation::preferredContentIgnoresStretchedWindowSize()
{
    // 回归：切换任务栏位置时，模拟层可能已把"非拉伸轴"写成全屏公式值
    // （横向 1080−86−10=984 高、纵向 1900 宽）。WindowGuard 传入 preferred*
    // 内容尺寸后，曲线必须按内容尺寸收敛，而不是把污染物当内容尺寸。
    const QRect screen(0, 0, 1920, 1080);

    // 纵向面板（right）：污染宽 1900 不再参与计算
    const QRect rightPanel = PanelGeometry::panelRect(
        PanelGeometry::EdgeRight, screen, 380, 0, 12, 20, 8, 10);
    QCOMPARE(rightPanel.width(), 380);
    QCOMPARE(rightPanel.x(), screen.right() + 1 - 380 - 20);
    QVERIFY(rightPanel.left() >= screen.left()); // 不得出现 x=-66 这类越屏坐标

    // 纵向面板（left）：x 由左边距决定，宽仍为内容宽
    const QRect leftPanel = PanelGeometry::panelRect(
        PanelGeometry::EdgeLeft, screen, 380, 0, 12, 20, 8, 10);
    QCOMPARE(leftPanel.width(), 380);
    QCOMPARE(leftPanel.x(), screen.left() + 10);

    // 横向条（top/bottom）：污染高 984 不再参与计算
    const QRect topPanel = PanelGeometry::panelRect(
        PanelGeometry::EdgeTop, screen, 0, 422, 86, 10, 0, 10);
    QCOMPARE(topPanel.height(), 422);
    QCOMPARE(topPanel.y(), screen.top() + 86);
    QCOMPARE(topPanel.width(), screen.width() - 10 - 10);

    const QRect bottomPanel = PanelGeometry::panelRect(
        PanelGeometry::EdgeBottom, screen, 0, 422, 0, 10, 10, 10);
    QCOMPARE(bottomPanel.height(), 422);
    QCOMPARE(bottomPanel.bottom(), screen.bottom() - 10);
}

void TestPanelOrientation::popupPreferenceOutside_data()
{
    QTest::addColumn<int>("edge");
    QTest::addColumn<int>("popupW");
    QTest::addColumn<int>("popupH");
    QTest::addColumn<int>("expectX");
    QTest::addColumn<int>("expectY");

    const QSize settings(316, 316);
    // 交叉轴居中：纵向面板高=屏幕高 1080 → (1080−316)/2=382；
    // 横向面板宽=屏幕宽 1920 → (1920−316)/2=802
    QTest::newRow("right-settings") << int(PanelGeometry::EdgeRight)
                                    << settings.width() << settings.height()
                                    << -settings.width() - 8 << (1080 - settings.height()) / 2;
    QTest::newRow("left-settings") << int(PanelGeometry::EdgeLeft)
                                   << settings.width() << settings.height()
                                   << 380 + 8 << (1080 - settings.height()) / 2;
    QTest::newRow("top-settings") << int(PanelGeometry::EdgeTop)
                                  << settings.width() << settings.height()
                                  << (1920 - settings.width()) / 2 << 414 + 8;
    QTest::newRow("bottom-settings") << int(PanelGeometry::EdgeBottom)
                                     << settings.width() << settings.height()
                                     << (1920 - settings.width()) / 2
                                     << -settings.height() - 8;
}

void TestPanelOrientation::popupPreferenceOutside()
{
    QFETCH(int, edge);
    QFETCH(int, popupW);
    QFETCH(int, popupH);
    QFETCH(int, expectX);
    QFETCH(int, expectY);

    const QRect screen(0, 0, 1920, 1080);
    QRect panel;
    switch (edge) {
    case PanelGeometry::EdgeRight:
        panel = PanelGeometry::panelRect(PanelGeometry::EdgeRight, screen, 380, 0, 0, 0, 0, 0);
        break;
    case PanelGeometry::EdgeLeft:
        panel = PanelGeometry::panelRect(PanelGeometry::EdgeLeft, screen, 380, 0, 0, 0, 0, 0);
        break;
    case PanelGeometry::EdgeTop:
        panel = PanelGeometry::panelRect(PanelGeometry::EdgeTop, screen, 0, 414, 0, 0, 0, 0);
        break;
    default:
        panel = PanelGeometry::panelRect(PanelGeometry::EdgeBottom, screen, 0, 414, 0, 0, 0, 0);
        break;
    }
    const QPoint rel = PanelGeometry::placePopup(static_cast<PanelGeometry::Edge>(edge), panel,
                                                 QSize(popupW, popupH), screen, QPoint(-1, -1));
    QCOMPARE(rel.x(), expectX);
    QCOMPARE(rel.y(), expectY);
}

void TestPanelOrientation::popupFallsInsideOrClamps_data()
{
    QTest::addColumn<int>("edge");
    QTest::addColumn<int>("screenW");
    QTest::addColumn<int>("screenH");
    QTest::addColumn<int>("popupW");
    QTest::addColumn<int>("popupH");
    QTest::addColumn<bool>("expectInside");

    const QSize settings(316, 316);
    const QSize addWidget(320, 520);
    // 720 高：顶部面板 414 + 设置 316 外侧=422..738 越界 → 内侧（覆盖面板）
    QTest::newRow("top-720-settings-inside") << int(PanelGeometry::EdgeTop) << 1280 << 720
                                             << settings.width() << settings.height() << true;
    // 720 高：底部面板 414 + 设置 316 → 外侧 y=-324 越界 → 内侧
    QTest::newRow("bottom-720-settings-inside") << int(PanelGeometry::EdgeBottom) << 1280 << 720
                                                << settings.width() << settings.height() << true;
    // 1080 高：顶部面板 + 添加小组件 520 外侧完整在屏
    QTest::newRow("top-1080-addwidget-outside") << int(PanelGeometry::EdgeTop) << 1920 << 1080
                                                << addWidget.width() << addWidget.height() << false;
    // 720 高：添加小组件两侧都放不下 → 屏幕夹取（仍允许覆盖面板）
    QTest::newRow("bottom-720-addwidget-clamped") << int(PanelGeometry::EdgeBottom) << 1280 << 720
                                                  << addWidget.width() << addWidget.height() << false;
}

void TestPanelOrientation::popupFallsInsideOrClamps()
{
    QFETCH(int, edge);
    QFETCH(int, screenW);
    QFETCH(int, screenH);
    QFETCH(int, popupW);
    QFETCH(int, popupH);
    QFETCH(bool, expectInside);

    const QRect screen(0, 0, screenW, screenH);
    QRect panel;
    switch (edge) {
    case PanelGeometry::EdgeTop:
        panel = PanelGeometry::panelRect(PanelGeometry::EdgeTop, screen, 0, 414, 0, 0, 0, 0);
        break;
    case PanelGeometry::EdgeBottom:
        panel = PanelGeometry::panelRect(PanelGeometry::EdgeBottom, screen, 0, 414, 0, 0, 0, 0);
        break;
    default:
        panel = PanelGeometry::panelRect(PanelGeometry::EdgeRight, screen, 380, 0, 0, 0, 0, 0);
        break;
    }
    const QPoint rel = PanelGeometry::placePopup(static_cast<PanelGeometry::Edge>(edge), panel,
                                                 QSize(popupW, popupH), screen, QPoint(-1, -1));
    const QRect global(panel.topLeft() + rel, QSize(popupW, popupH));
    QVERIFY2(screen.contains(global), qPrintable(QStringLiteral("popup %1 not inside screen")
                                                     .arg(rectToString(global))));
    if (expectInside) {
        // 内侧候选完整落在面板窗口范围内（覆盖面板而不是越出屏幕）：
        // rel 是窗口相对坐标，因此与窗口尺寸比较
        const QRect windowLocal(QPoint(0, 0), panel.size());
        QVERIFY2(windowLocal.contains(QRect(rel, QSize(popupW, popupH))),
                 qPrintable(QStringLiteral("rel=%1,%2 panel=%3")
                                .arg(rel.x())
                                .arg(rel.y())
                                .arg(rectToString(panel))));
    }
}

void TestPanelOrientation::popupNeverLeavesScreen_data()
{
    QTest::addColumn<int>("edge");
    QTest::addColumn<int>("screenW");
    QTest::addColumn<int>("screenH");
    QTest::addColumn<int>("popupW");
    QTest::addColumn<int>("popupH");
    QTest::addColumn<int>("mouseX");
    QTest::addColumn<int>("mouseY");

    const QSize settings(316, 316);
    const QSize addWidget(320, 520);
    const QSize menu(220, 260);
    const int edges[] = {PanelGeometry::EdgeTop, PanelGeometry::EdgeRight,
                         PanelGeometry::EdgeBottom, PanelGeometry::EdgeLeft};
    const QSize popups[] = {settings, addWidget, menu};
    const QSize screens[] = {QSize(1280, 720), QSize(1920, 1080)};
    for (int e = 0; e < 4; ++e) {
        for (int p = 0; p < 3; ++p) {
            for (int s = 0; s < 2; ++s) {
                for (int mouseMode = 0; mouseMode < 2; ++mouseMode) {
                    QTest::addRow("edge%d-popup%d-screen%s-mouse%d", e, p,
                                  s == 0 ? "720" : "1080", mouseMode)
                        << edges[e] << screens[s].width() << screens[s].height()
                        << popups[p].width() << popups[p].height()
                        << (mouseMode ? 10 : -1) << (mouseMode ? screens[s].height() - 10 : -1);
                }
            }
        }
    }
}

void TestPanelOrientation::popupNeverLeavesScreen()
{
    QFETCH(int, edge);
    QFETCH(int, screenW);
    QFETCH(int, screenH);
    QFETCH(int, popupW);
    QFETCH(int, popupH);
    QFETCH(int, mouseX);
    QFETCH(int, mouseY);

    const QRect screen(0, 0, screenW, screenH);
    // 面板尺寸与 main.qml 一致：横向宽=屏幕宽、高 414；纵向宽 380、高=屏幕高
    QRect panel;
    switch (edge) {
    case PanelGeometry::EdgeTop:
        panel = PanelGeometry::panelRect(PanelGeometry::EdgeTop, screen, 0, 414, 0, 0, 0, 0);
        break;
    case PanelGeometry::EdgeBottom:
        panel = PanelGeometry::panelRect(PanelGeometry::EdgeBottom, screen, 0, 414, 0, 0, 0, 0);
        break;
    case PanelGeometry::EdgeLeft:
        panel = PanelGeometry::panelRect(PanelGeometry::EdgeLeft, screen, 380, 0, 0, 0, 0, 0);
        break;
    default:
        panel = PanelGeometry::panelRect(PanelGeometry::EdgeRight, screen, 380, 0, 0, 0, 0, 0);
        break;
    }
    const QPoint mouse(mouseX, mouseY);
    const QPoint rel = PanelGeometry::placePopup(static_cast<PanelGeometry::Edge>(edge), panel,
                                                 QSize(popupW, popupH), screen, mouse);
    const QRect global(panel.topLeft() + rel, QSize(popupW, popupH));
    QVERIFY2(screen.contains(global),
             qPrintable(QStringLiteral("edge=%1 screen=%2x%3 popup=%4x%5 -> %6")
                            .arg(edge)
                            .arg(screenW)
                            .arg(screenH)
                            .arg(popupW)
                            .arg(popupH)
                            .arg(rectToString(global))));
    // 同样不越出可用区域（这里 screen 即可用区域）
    QVERIFY(global.left() >= 0 && global.top() >= 0);
}

QTEST_MAIN(TestPanelOrientation)
#include "tst_panelorientation.moc"
