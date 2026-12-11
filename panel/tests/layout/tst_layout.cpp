// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// 布局层独立回归测试（与实现者的 panelorientation 测试互补）：
//  - 横向 placeFirstFree 列优先、四行上限、只沿 X 避让
//  - 纵向行为相对 HEAD 的金标准（内置旧实现）不回归
//  - instanceRect / layoutEquals / 每方向槽位独立
//  - installed.json v1 迁移、v2 往返、legacy 纵向镜像降级
//  - rows>4 隐藏/回退、position→orientation 映射
//  - 四边锚定几何与弹窗放置纯函数
//  - 拖拽/归一化数学
//
// 其中带 contractMigration* 前缀的用例按设计契约 §3.3 / T-MIG-2 写成**期望
// 值**；当前实现不满足，用例保持红色，作为生产缺陷证据（见任务报告）。

#include "widgetgrid.h"
#include "widgettypes.h"

#include <climits>

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMap>
#include <QPoint>
#include <QRandomGenerator>
#include <QRect>
#include <QtTest>

namespace {

using WidgetTypes::PanelOrientation;
using WidgetTypes::PanelPosition;
using WidgetTypes::WidgetInstance;

constexpr int kCols = WidgetGrid::kColumns;

WidgetInstance makeInstance(const QString &id, int x, int y, int cols = 1, int rows = 1)
{
    WidgetInstance inst;
    inst.instanceId = id;
    inst.widgetId = QStringLiteral("test.widget");
    inst.gridX = x;
    inst.gridY = y;
    inst.cols = cols;
    inst.rows = rows;
    return inst;
}

WidgetInstance makeHorizontal(const QString &id, int x, int y, int cols = 1, int rows = 1)
{
    WidgetInstance inst = makeInstance(id, -1, -1, cols, rows);
    inst.hasHorizontal = true;
    inst.hGridX = x;
    inst.hGridY = y;
    return inst;
}

QString seatText(const QList<WidgetInstance> &list, PanelOrientation orientation)
{
    QStringList parts;
    for (const WidgetInstance &inst : list) {
        parts << QStringLiteral("%1=(%2,%3)")
                     .arg(inst.instanceId)
                     .arg(inst.gridXFor(orientation))
                     .arg(inst.gridYFor(orientation));
    }
    return parts.join(QLatin1String(", "));
}

QMap<QString, QPoint> seats(const QList<WidgetInstance> &list, PanelOrientation orientation)
{
    QMap<QString, QPoint> map;
    for (const WidgetInstance &inst : list)
        map.insert(inst.instanceId, QPoint(inst.gridXFor(orientation), inst.gridYFor(orientation)));
    return map;
}

bool anyOverlap(const QList<WidgetInstance> &list, PanelOrientation orientation)
{
    for (int i = 0; i < list.size(); ++i) {
        if (orientation == PanelOrientation::Horizontal && !list.at(i).hasHorizontal)
            continue;
        const QRect a = WidgetGrid::instanceRect(list.at(i), orientation);
        for (int j = i + 1; j < list.size(); ++j) {
            if (orientation == PanelOrientation::Horizontal && !list.at(j).hasHorizontal)
                continue;
            if (a.intersects(WidgetGrid::instanceRect(list.at(j), orientation)))
                return true;
        }
    }
    return false;
}

// ---------------------------------------------------------------------------
// HEAD（cef2fd0）的 widgetgrid.cpp 逐字符搬入，作为纵向金标准参考实现。
// 旧实现的纵向算法即新实现的 Vertical 分支；任何偏差都视为纵向回归。
// ---------------------------------------------------------------------------

QRect legacyInstanceRect(const WidgetInstance &inst)
{
    return QRect(inst.gridX, inst.gridY, qBound(1, inst.cols, kCols), qMax(1, inst.rows));
}

bool legacyLayoutEquals(const QList<WidgetInstance> &a, const QList<WidgetInstance> &b)
{
    if (a.size() != b.size())
        return false;
    for (int i = 0; i < a.size(); ++i) {
        const WidgetInstance &x = a.at(i);
        const WidgetInstance &y = b.at(i);
        if (x.instanceId != y.instanceId || x.gridX != y.gridX || x.gridY != y.gridY
            || x.cols != y.cols || x.rows != y.rows)
            return false;
    }
    return true;
}

void legacyPlaceFirstFree(WidgetInstance &inst, const QList<WidgetInstance> &others)
{
    inst.cols = qBound(1, inst.cols, kCols);
    inst.rows = qMax(1, inst.rows);

    int maxBottom = 0;
    for (const WidgetInstance &other : others)
        maxBottom = qMax(maxBottom, other.gridY + qMax(1, other.rows));
    const int scanLimit = maxBottom + inst.rows + 1;

    for (int y = 0; y <= scanLimit; ++y) {
        for (int x = 0; x + inst.cols <= kCols; ++x) {
            const QRect candidate(x, y, inst.cols, inst.rows);
            bool free = true;
            for (const WidgetInstance &other : others) {
                if (legacyInstanceRect(other).intersects(candidate)) {
                    free = false;
                    break;
                }
            }
            if (free) {
                inst.gridX = x;
                inst.gridY = y;
                return;
            }
        }
    }
    inst.gridX = 0;
    inst.gridY = maxBottom;
}

QList<WidgetInstance> legacyComputeAvoidance(const QList<WidgetInstance> &instances,
                                             const QString &fixedId, int targetX, int targetY)
{
    QList<WidgetInstance> result = instances;
    int fixedIndex = -1;
    for (int i = 0; i < result.size(); ++i) {
        if (result.at(i).instanceId == fixedId) {
            fixedIndex = i;
            break;
        }
    }
    if (fixedIndex < 0)
        return instances;

    const WidgetInstance &fixedInst = result.at(fixedIndex);
    const QRect fixedRect(targetX, targetY, qBound(1, fixedInst.cols, kCols),
                          qMax(1, fixedInst.rows));

    int maxBottom = 0;
    for (const WidgetInstance &inst : result)
        maxBottom = qMax(maxBottom, inst.gridY + qMax(1, inst.rows));
    const int scanLimit = qMax(maxBottom, fixedRect.y() + fixedRect.height())
        + result.size() + 2;

    auto hasConflict = [&](int index) {
        const QRect cur = legacyInstanceRect(result.at(index));
        if (cur.intersects(fixedRect))
            return true;
        for (int j = 0; j < result.size(); ++j) {
            if (j == index || j == fixedIndex)
                continue;
            if (cur.intersects(legacyInstanceRect(result.at(j))))
                return true;
        }
        return false;
    };

    auto findFreeY = [&](int selfIndex, bool preferredUp) {
        const WidgetInstance &inst = result.at(selfIndex);
        const int rows = qMax(1, inst.rows);
        const int cols = qBound(1, inst.cols, kCols);
        for (int dy = 1; dy <= scanLimit; ++dy) {
            for (int dir = 0; dir < 2; ++dir) {
                const bool up = dir == 0 ? preferredUp : !preferredUp;
                const int candidateY = up ? inst.gridY - dy : inst.gridY + dy;
                if (candidateY < 0 || candidateY > scanLimit)
                    continue;
                const QRect candidate(inst.gridX, candidateY, cols, rows);
                if (candidate.intersects(fixedRect))
                    continue;
                bool free = true;
                for (int j = 0; j < result.size() && free; ++j) {
                    if (j == selfIndex || j == fixedIndex)
                        continue;
                    free = !candidate.intersects(legacyInstanceRect(result.at(j)));
                }
                if (free)
                    return candidateY;
            }
        }
        return -1;
    };

    const int maxPasses = 2 * result.size() + 1;
    for (int pass = 0; pass < maxPasses; ++pass) {
        bool changed = false;
        for (int i = 0; i < result.size(); ++i) {
            if (i == fixedIndex || !hasConflict(i))
                continue;
            const bool preferredUp =
                legacyInstanceRect(result.at(i)).center().y() < fixedRect.center().y();
            const int newY = findFreeY(i, preferredUp);
            if (newY >= 0 && newY != result.at(i).gridY) {
                result[i].gridY = newY;
                changed = true;
            }
        }
        if (!changed)
            return result;
    }

    int bottom = 0;
    for (const WidgetInstance &inst : result)
        bottom = qMax(bottom, inst.gridY + qMax(1, inst.rows));
    bottom = qMax(bottom, fixedRect.y() + fixedRect.height());
    for (int pass = 0; pass < maxPasses; ++pass) {
        bool changed = false;
        for (int i = 0; i < result.size(); ++i) {
            if (i == fixedIndex || !hasConflict(i))
                continue;
            result[i].gridY = bottom;
            bottom += qMax(1, result.at(i).rows);
            changed = true;
        }
        if (!changed)
            return result;
    }
    return result;
}

// 纵向布局 -> 转置后的横向布局（列/行互换，槽位镜像），用于横纵一致性断言。
QList<WidgetInstance> transposeToHorizontal(const QList<WidgetInstance> &vertical)
{
    QList<WidgetInstance> result;
    result.reserve(vertical.size());
    for (const WidgetInstance &src : vertical) {
        WidgetInstance inst = src;
        inst.gridX = -1;
        inst.gridY = -1;
        inst.hasHorizontal = true;
        inst.hGridX = src.gridY;
        inst.hGridY = src.gridX;
        inst.cols = src.rows;
        inst.rows = src.cols;
        result.append(inst);
    }
    return result;
}

QList<WidgetInstance> transposeToVertical(const QList<WidgetInstance> &horizontal)
{
    QList<WidgetInstance> result;
    result.reserve(horizontal.size());
    for (const WidgetInstance &src : horizontal) {
        WidgetInstance inst = src;
        inst.gridX = src.hGridY;
        inst.gridY = src.hGridX;
        inst.cols = src.rows;
        inst.rows = src.cols;
        inst.hasHorizontal = false;
        inst.hGridX = -1;
        inst.hGridY = -1;
        result.append(inst);
    }
    return result;
}

QJsonObject parseObject(const QByteArray &json)
{
    const QJsonDocument doc = QJsonDocument::fromJson(json);
    return doc.object();
}

} // namespace

class TestLayout : public QObject
{
    Q_OBJECT

private slots:
    // ---- 位置设置 ----
    void positionStringMapping();
    void positionOrientationMapping();
    void positionReadyDefaults();

    // ---- 横向 placeFirstFree ----
    void horizontalPlaceFirstFreeColumnMajor();
    void horizontalPlaceFillsGapBeforeNewColumn();
    void horizontalPlaceFirstFreeSkipsHidden();
    void horizontalPlaceKeepsVerticalSlotsUntouched();
    void horizontalPlaceRowsOverFourHidden();

    // ---- 横向避让 ----
    void horizontalAvoidanceMovesAlongXOnly();
    void horizontalAvoidanceKeepsRowsInBounds();
    void horizontalAvoidanceFromValidLayoutNeverOverlaps();

    // ---- 纵向回归（HEAD 金标准） ----
    void verticalPlaceFirstFreeGolden();
    void verticalPlaceFirstFreePropertyGolden();
    void verticalAvoidanceMovesAlongYOnly();
    void verticalAvoidancePropertyGolden();
    void verticalAvoidanceFromValidLayoutNoOverlap();
    void verticalNormalizeIdentityOnValidLayouts();
    void verticalLayoutEqualsGolden();

    // ---- instanceRect / layoutEquals ----
    void instanceRectBothOrientations();
    void layoutEqualsIgnoresOtherDirection();

    // ---- 归一化 ----
    void horizontalNormalizeIdempotent();
    void verticalNormalizeRepairsOutOfBounds();
    void resizeTallInstanceRestoresHorizontalSlot();
    void horizontalNormalizeKeepsAlreadyValidSlots();

    // ---- 契约迁移（当前实现不满足，保留红色证据） ----
    void contractMigrationUsesVisualOrder();
    void contractMigrationKeepsExistingHorizontalSlot();

    // ---- JSON / 迁移 / 镜像 ----
    void jsonRoundingV2();
    void jsonDefaultsAndPartialHorizontal();
    void jsonRowsOverFourHasNoHorizontal();
    void jsonV1MigrationAssignsHorizontalSlots();
    void jsonLegacyMirrorKeepsVertical();

    // ---- 四边几何与弹窗纯函数 ----
    void edgeFromAnchorsMapping();
    void panelRectFourEdges();
    void placePopupRightEdge();
    void placePopupTopBottomLeftEdges();
    void placePopupFallsBackToClampedPosition();
    void placePopupInvalidInput();

    // ---- 横纵一致性（转置等价） ----
    void horizontalPlaceIsTransposeOfVertical();

    // ---- QML 静态断言（AC-19/T-H-7） ----
    void qmlResolvedPositionHandlerResetsTransientState();
};

// ===========================================================================
// 位置设置
// ===========================================================================

void TestLayout::positionStringMapping()
{
    using namespace WidgetTypes;

    QCOMPARE(positionFromString(QStringLiteral("auto")), PanelPosition::Auto);
    QCOMPARE(positionFromString(QStringLiteral(" Top ")), PanelPosition::Top);
    QCOMPARE(positionFromString(QStringLiteral("BOTTOM")), PanelPosition::Bottom);
    QCOMPARE(positionFromString(QStringLiteral("Left")), PanelPosition::Left);
    QCOMPARE(positionFromString(QStringLiteral("right")), PanelPosition::Right);

    // 非法/缺失回退 right（captain D1：默认与非法值都是旧版右纵向行为）
    QCOMPARE(kDefaultPanelPosition, PanelPosition::Right);
    QCOMPARE(positionFromString(QString()), PanelPosition::Right);
    QCOMPARE(positionFromString(QStringLiteral("")), PanelPosition::Right);
    QCOMPARE(positionFromString(QStringLiteral("   ")), PanelPosition::Right);
    QCOMPARE(positionFromString(QStringLiteral("botom")), PanelPosition::Right);
    QCOMPARE(positionFromString(QStringLiteral("0")), PanelPosition::Right);
    QCOMPARE(positionFromString(QStringLiteral("auto ")), PanelPosition::Auto);

    // 显式 fallback 参数（DConfig 缺失时调用方可保留 lastResolved）
    QCOMPARE(positionFromString(QStringLiteral("garbage"), PanelPosition::Auto),
             PanelPosition::Auto);
    QCOMPARE(positionFromString(QStringLiteral("TOP"), PanelPosition::Left),
             PanelPosition::Top);

    // 五值往返
    const QList<PanelPosition> all{PanelPosition::Auto, PanelPosition::Top,
                                   PanelPosition::Bottom, PanelPosition::Left,
                                   PanelPosition::Right};
    for (PanelPosition p : all)
        QCOMPARE(positionFromString(positionToString(p)), p);
}

void TestLayout::positionOrientationMapping()
{
    using namespace WidgetTypes;

    QVERIFY(isHorizontalPosition(PanelPosition::Top));
    QVERIFY(isHorizontalPosition(PanelPosition::Bottom));
    QVERIFY(!isHorizontalPosition(PanelPosition::Left));
    QVERIFY(!isHorizontalPosition(PanelPosition::Right));
    QVERIFY(!isHorizontalPosition(PanelPosition::Auto));

    QCOMPARE(orientationForPosition(PanelPosition::Top), PanelOrientation::Horizontal);
    QCOMPARE(orientationForPosition(PanelPosition::Bottom), PanelOrientation::Horizontal);
    QCOMPARE(orientationForPosition(PanelPosition::Left), PanelOrientation::Vertical);
    QCOMPARE(orientationForPosition(PanelPosition::Right), PanelOrientation::Vertical);
    // auto 未解析到 dock 前的保守方向：纵向（旧行为）
    QCOMPARE(orientationForPosition(PanelPosition::Auto), PanelOrientation::Vertical);

    // dde-shell dock position: 0=Top 1=Right 2=Bottom 3=Left，其余未知→Auto
    QCOMPARE(positionFromDockPosition(0), PanelPosition::Top);
    QCOMPARE(positionFromDockPosition(1), PanelPosition::Right);
    QCOMPARE(positionFromDockPosition(2), PanelPosition::Bottom);
    QCOMPARE(positionFromDockPosition(3), PanelPosition::Left);
    QCOMPARE(positionFromDockPosition(kDockPositionUnknown), PanelPosition::Auto);
    QCOMPARE(positionFromDockPosition(4), PanelPosition::Auto);
    QCOMPARE(positionFromDockPosition(-42), PanelPosition::Auto);
    QCOMPARE(positionFromDockPosition(INT_MAX), PanelPosition::Auto);

    // 组合：dock 映射 -> 方向
    QCOMPARE(orientationForPosition(positionFromDockPosition(0)),
             PanelOrientation::Horizontal);
    QCOMPARE(orientationForPosition(positionFromDockPosition(1)),
             PanelOrientation::Vertical);
    QCOMPARE(orientationForPosition(positionFromDockPosition(2)),
             PanelOrientation::Horizontal);
    QCOMPARE(orientationForPosition(positionFromDockPosition(3)),
             PanelOrientation::Vertical);
    QCOMPARE(orientationForPosition(positionFromDockPosition(-1)),
             PanelOrientation::Vertical);
}

void TestLayout::positionReadyDefaults()
{
    // 纯逻辑可测的部分：默认值语义。auto 的实时解析依赖 dde-shell/DConfig，
    // 容器内无会话，见 tst_layoutstore.cpp 的 QSKIP 用例。
    using namespace WidgetTypes;
    bool sawAuto = false;
    for (int dock = -1; dock <= 4; ++dock) {
        const PanelPosition p = positionFromDockPosition(dock);
        if (p == PanelPosition::Auto)
            sawAuto = true;
        QVERIFY(positionToString(p) != QStringLiteral(""));
    }
    QVERIFY(sawAuto);
}

// ===========================================================================
// 横向 placeFirstFree
// ===========================================================================

void TestLayout::horizontalPlaceFirstFreeColumnMajor()
{
    const QStringList ids{QStringLiteral("a"), QStringLiteral("b"), QStringLiteral("c"),
                          QStringLiteral("d"), QStringLiteral("e"), QStringLiteral("f")};
    QList<WidgetInstance> placed;
    for (const QString &id : ids) {
        WidgetInstance inst = makeInstance(id, -1, -1, 1, 1);
        WidgetGrid::placeFirstFree(inst, placed, PanelOrientation::Horizontal);
        placed.append(inst);
    }

    // 契约 §3.5/T-GRID-1：横向列优先，先自上而下填满 4 行再进入下一列
    const QMap<QString, QPoint> expected{
        {QStringLiteral("a"), QPoint(0, 0)}, {QStringLiteral("b"), QPoint(0, 1)},
        {QStringLiteral("c"), QPoint(0, 2)}, {QStringLiteral("d"), QPoint(0, 3)},
        {QStringLiteral("e"), QPoint(1, 0)}, {QStringLiteral("f"), QPoint(1, 1)}};
    QVERIFY2(seats(placed, PanelOrientation::Horizontal) == expected,
             qPrintable(QStringLiteral("实际: %1")
                            .arg(seatText(placed, PanelOrientation::Horizontal))));
    QVERIFY2(!anyOverlap(placed, PanelOrientation::Horizontal), "横向列优先填充出现重叠");

    for (const WidgetInstance &inst : placed)
        QVERIFY(inst.hasHorizontal);
    // 横向算法只写横向槽位，不污染纵向坐标（每方向位置独立的前提）
    for (const WidgetInstance &inst : placed) {
        QCOMPARE(inst.gridX, -1);
        QCOMPARE(inst.gridY, -1);
    }
}

void TestLayout::horizontalPlaceFillsGapBeforeNewColumn()
{
    QList<WidgetInstance> others;
    others.append(makeHorizontal(QStringLiteral("a"), 0, 0, 2, 2));
    others.append(makeHorizontal(QStringLiteral("b"), 2, 0, 2, 1));

    WidgetInstance inst = makeInstance(QStringLiteral("c"), -1, -1, 1, 1);
    WidgetGrid::placeFirstFree(inst, others, PanelOrientation::Horizontal);
    // a 覆盖 (0..1,0..1)，b 覆盖 (2..3,0)：最近的空洞是 (0,2)
    QCOMPARE(inst.hGridX, 0);
    QCOMPARE(inst.hGridY, 2);
    QVERIFY(inst.hasHorizontal);
}

void TestLayout::horizontalPlaceFirstFreeSkipsHidden()
{
    QList<WidgetInstance> others;
    // 隐藏实例（rows>4 或未分配）不占横向空间
    WidgetInstance hidden = makeHorizontal(QStringLiteral("hidden"), 0, 0, 1, 5);
    hidden.hasHorizontal = false;
    hidden.hGridX = -1;
    hidden.hGridY = -1;
    others.append(hidden);

    WidgetInstance inst = makeInstance(QStringLiteral("a"), -1, -1, 1, 1);
    WidgetGrid::placeFirstFree(inst, others, PanelOrientation::Horizontal);
    QCOMPARE(inst.hGridX, 0);
    QCOMPARE(inst.hGridY, 0);
}

void TestLayout::horizontalPlaceKeepsVerticalSlotsUntouched()
{
    WidgetInstance inst = makeInstance(QStringLiteral("a"), 2, 1, 2, 2);
    WidgetGrid::placeFirstFree(inst, {}, PanelOrientation::Horizontal);
    QVERIFY(inst.hasHorizontal);
    QCOMPARE(inst.hGridX, 0);
    QCOMPARE(inst.hGridY, 0);
    // 纵向槽位原样保留（切回纵向不丢位置）
    QCOMPARE(inst.gridX, 2);
    QCOMPARE(inst.gridY, 1);
}

void TestLayout::horizontalPlaceRowsOverFourHidden()
{
    WidgetInstance five = makeHorizontal(QStringLiteral("five"), 1, 0, 1, 5);
    WidgetGrid::placeFirstFree(five, {}, PanelOrientation::Horizontal);
    QVERIFY(!five.hasHorizontal);
    QCOMPARE(five.hGridX, -1);
    QCOMPARE(five.hGridY, -1);
    QCOMPARE(five.rows, 5); // 数据保留，切回纵向仍可见

    WidgetInstance four = makeHorizontal(QStringLiteral("four"), 1, 0, 1, 4);
    WidgetGrid::placeFirstFree(four, {}, PanelOrientation::Horizontal);
    QVERIFY(four.hasHorizontal);
    QCOMPARE(four.hGridX, 0);
    QCOMPARE(four.hGridY, 0);
}

// ===========================================================================
// 横向避让
// ===========================================================================

void TestLayout::horizontalAvoidanceMovesAlongXOnly()
{
    QList<WidgetInstance> list;
    list.append(makeHorizontal(QStringLiteral("fixed"), 2, 0, 1, 1));
    list.append(makeHorizontal(QStringLiteral("moved"), 2, 0, 1, 1));
    list.append(makeHorizontal(QStringLiteral("bystander"), 2, 2, 1, 1));

    const QList<WidgetInstance> result =
        WidgetGrid::computeAvoidance(list, QStringLiteral("fixed"), 2, 0,
                                     PanelOrientation::Horizontal);
    const QMap<QString, QPoint> map = seats(result, PanelOrientation::Horizontal);

    QCOMPARE(map.value(QStringLiteral("fixed")), QPoint(2, 0));
    // 只沿 X 让位：行不变
    QCOMPARE(map.value(QStringLiteral("moved")).y(), 0);
    QVERIFY(map.value(QStringLiteral("moved")).x() > 2);
    QCOMPARE(map.value(QStringLiteral("bystander")), QPoint(2, 2));
    QVERIFY(!anyOverlap(result, PanelOrientation::Horizontal));
    // 横向避让不触碰纵向槽位
    for (const WidgetInstance &inst : result) {
        QCOMPARE(inst.gridX, -1);
        QCOMPARE(inst.gridY, -1);
    }
}

void TestLayout::horizontalAvoidanceKeepsRowsInBounds()
{
    QRandomGenerator rng(0x5EED);
    for (int trial = 0; trial < 100; ++trial) {
        QList<WidgetInstance> list;
        const int n = 3 + int(rng.bounded(5));
        for (int i = 0; i < n; ++i) {
            const int cols = 1 + int(rng.bounded(4));
            const int rows = 1 + int(rng.bounded(4));
            // 合法输入：Y 轴严格四行内（真实布局不可能越界）
            WidgetInstance inst = makeHorizontal(QStringLiteral("i%1").arg(i),
                                                int(rng.bounded(6)),
                                                int(rng.bounded(5 - rows)), cols, rows);
            list.append(inst);
        }
        const int fixedIndex = int(rng.bounded(n));
        const WidgetInstance &fixed = list.at(fixedIndex);
        const QString fixedId = fixed.instanceId;
        const int fixedRows = qBound(1, fixed.rows, 4);
        const int targetX = int(rng.bounded(6));
        const int targetY = int(rng.bounded(5 - fixedRows));
        const QList<WidgetInstance> result =
            WidgetGrid::computeAvoidance(list, fixedId, targetX, targetY,
                                         PanelOrientation::Horizontal);
        for (const WidgetInstance &inst : result) {
            if (!inst.hasHorizontal)
                continue;
            QVERIFY2(inst.hGridY >= 0 && inst.hGridY + qBound(1, inst.rows, 4) <= 4,
                     qPrintable(QStringLiteral("trial %1: %2 行越界 y=%3 rows=%4")
                                    .arg(trial)
                                    .arg(inst.instanceId)
                                    .arg(inst.hGridY)
                                    .arg(inst.rows)));
        }

        // computeAvoidance 的约定：固定实例在返回布局里保持原位，落位由调用方
        // 完成。把固定实例放到目标格后，整张布局必须无重叠。
        QList<WidgetInstance> placed = result;
        placed[fixedIndex].setGridFor(PanelOrientation::Horizontal, targetX, targetY);
        QVERIFY2(!anyOverlap(placed, PanelOrientation::Horizontal),
                 qPrintable(QStringLiteral("trial %1 落位 (%2,%3) 后仍重叠: %4\n输入: %5")
                                .arg(trial)
                                .arg(targetX)
                                .arg(targetY)
                                .arg(seatText(placed, PanelOrientation::Horizontal),
                                     seatText(list, PanelOrientation::Horizontal))));
        QCOMPARE(result.at(fixedIndex).hGridX, fixed.hGridX);
        QCOMPARE(result.at(fixedIndex).hGridY, fixed.hGridY);
    }
}

void TestLayout::horizontalAvoidanceFromValidLayoutNeverOverlaps()
{
    // 真实拖拽场景：以合法布局为输入，任意合法目标位置都不应产生重叠。
    QRandomGenerator rng(0xA11CE);
    for (int trial = 0; trial < 120; ++trial) {
        QList<WidgetInstance> list;
        const int n = 2 + int(rng.bounded(6));
        for (int i = 0; i < n; ++i) {
            WidgetInstance inst = makeInstance(QStringLiteral("w%1").arg(i), -1, -1,
                                               1 + int(rng.bounded(4)),
                                               1 + int(rng.bounded(4)));
            WidgetGrid::placeFirstFree(inst, list, PanelOrientation::Horizontal);
            list.append(inst);
        }
        const int fixedIndex = int(rng.bounded(n));
        const WidgetInstance &fixed = list.at(fixedIndex);
        const int fixedRows = qBound(1, fixed.rows, 4);
        const int targetX = int(rng.bounded(8));
        const int targetY = int(rng.bounded(5 - fixedRows));
        const QList<WidgetInstance> result =
            WidgetGrid::computeAvoidance(list, fixed.instanceId, targetX, targetY,
                                         PanelOrientation::Horizontal);

        // 调用方落位后必须无重叠（computeAvoidance 返回时固定实例仍在原位）
        QList<WidgetInstance> placed = result;
        placed[fixedIndex].setGridFor(PanelOrientation::Horizontal, targetX, targetY);
        QVERIFY2(!anyOverlap(placed, PanelOrientation::Horizontal),
                 qPrintable(QStringLiteral("trial %1 落位 (%2,%3) 后冲突未解: %4")
                                .arg(trial)
                                .arg(targetX)
                                .arg(targetY)
                                .arg(seatText(placed, PanelOrientation::Horizontal))));
        QCOMPARE(result.at(fixedIndex).hGridX, fixed.hGridX);
        QCOMPARE(result.at(fixedIndex).hGridY, fixed.hGridY);
    }
}

// ===========================================================================
// 纵向回归（HEAD 金标准）
// ===========================================================================

void TestLayout::verticalPlaceFirstFreeGolden()
{
    // 6 个 1x1：纵向行优先 (0,0)(1,0)(2,0)(3,0)(0,1)(1,1)
    QList<WidgetInstance> actual;
    QList<WidgetInstance> legacy;
    for (int i = 0; i < 6; ++i) {
        const QString id = QStringLiteral("i%1").arg(i);
        WidgetInstance a = makeInstance(id, -1, -1, 1, 1);
        WidgetInstance b = makeInstance(id, -1, -1, 1, 1);
        WidgetGrid::placeFirstFree(a, actual, PanelOrientation::Vertical);
        legacyPlaceFirstFree(b, legacy);
        actual.append(a);
        legacy.append(b);
        QCOMPARE(QPoint(a.gridX, a.gridY), QPoint(b.gridX, b.gridY));
    }
    const QMap<QString, QPoint> expected{
        {QStringLiteral("i0"), QPoint(0, 0)}, {QStringLiteral("i1"), QPoint(1, 0)},
        {QStringLiteral("i2"), QPoint(2, 0)}, {QStringLiteral("i3"), QPoint(3, 0)},
        {QStringLiteral("i4"), QPoint(0, 1)}, {QStringLiteral("i5"), QPoint(1, 1)}};
    QCOMPARE(seats(actual, PanelOrientation::Vertical), expected);

    // 有障碍时与旧实现逐点一致
    QList<WidgetInstance> blockersA;
    QList<WidgetInstance> blockersB;
    blockersA.append(makeInstance(QStringLiteral("a"), 0, 0, 2, 2));
    blockersA.append(makeInstance(QStringLiteral("b"), 2, 0, 2, 1));
    blockersB = blockersA;
    WidgetInstance cA = makeInstance(QStringLiteral("c"), -1, -1, 1, 1);
    WidgetInstance cB = makeInstance(QStringLiteral("c"), -1, -1, 1, 1);
    WidgetGrid::placeFirstFree(cA, blockersA, PanelOrientation::Vertical);
    legacyPlaceFirstFree(cB, blockersB);
    QCOMPARE(QPoint(cA.gridX, cA.gridY), QPoint(cB.gridX, cB.gridY));
}

void TestLayout::verticalPlaceFirstFreePropertyGolden()
{
    QRandomGenerator rng(0xC0FFEE);
    for (int trial = 0; trial < 200; ++trial) {
        QList<WidgetInstance> othersA;
        const int n = int(rng.bounded(8));
        for (int i = 0; i < n; ++i) {
            WidgetInstance other = makeInstance(QStringLiteral("o%1").arg(i),
                                                int(rng.bounded(4)), int(rng.bounded(8)),
                                                1 + int(rng.bounded(4)),
                                                1 + int(rng.bounded(4)));
            othersA.append(other);
        }
        const QList<WidgetInstance> othersB = othersA;
        WidgetInstance a = makeInstance(QStringLiteral("new"), -1, -1,
                                        1 + int(rng.bounded(4)), 1 + int(rng.bounded(4)));
        WidgetInstance b = a;
        WidgetGrid::placeFirstFree(a, othersA, PanelOrientation::Vertical);
        legacyPlaceFirstFree(b, othersB);
        QVERIFY2(QPoint(a.gridX, a.gridY) == QPoint(b.gridX, b.gridY),
                 qPrintable(QStringLiteral("trial %1: 新实现 (%2,%3) != HEAD (%4,%5)")
                                .arg(trial)
                                .arg(a.gridX)
                                .arg(a.gridY)
                                .arg(b.gridX)
                                .arg(b.gridY)));
    }
}

void TestLayout::verticalAvoidanceMovesAlongYOnly()
{
    QList<WidgetInstance> list;
    list.append(makeInstance(QStringLiteral("fixed"), 2, 0, 1, 1));
    list.append(makeInstance(QStringLiteral("moved"), 2, 0, 1, 1));
    list.append(makeInstance(QStringLiteral("bystander"), 0, 2, 1, 1));

    const QList<WidgetInstance> result =
        WidgetGrid::computeAvoidance(list, QStringLiteral("fixed"), 2, 0,
                                     PanelOrientation::Vertical);
    const QMap<QString, QPoint> map = seats(result, PanelOrientation::Vertical);

    QCOMPARE(map.value(QStringLiteral("fixed")), QPoint(2, 0));
    QCOMPARE(map.value(QStringLiteral("moved")).x(), 2); // 只沿 Y 让位
    QVERIFY(map.value(QStringLiteral("moved")).y() > 0);
    QCOMPARE(map.value(QStringLiteral("bystander")), QPoint(0, 2));
    QVERIFY(!anyOverlap(result, PanelOrientation::Vertical));
}

void TestLayout::verticalAvoidancePropertyGolden()
{
    QRandomGenerator rng(0xDEADBEEF);
    for (int trial = 0; trial < 200; ++trial) {
        QList<WidgetInstance> list;
        const int n = 2 + int(rng.bounded(7));
        for (int i = 0; i < n; ++i) {
            WidgetInstance inst = makeInstance(QStringLiteral("i%1").arg(i),
                                               int(rng.bounded(4)), int(rng.bounded(8)),
                                               1 + int(rng.bounded(4)),
                                               1 + int(rng.bounded(4)));
            list.append(inst);
        }
        const int fixedIndex = int(rng.bounded(n));
        const QString fixedId = list.at(fixedIndex).instanceId;
        const int targetX = int(rng.bounded(4));
        const int targetY = int(rng.bounded(10));

        const QList<WidgetInstance> actual =
            WidgetGrid::computeAvoidance(list, fixedId, targetX, targetY,
                                         PanelOrientation::Vertical);
        const QList<WidgetInstance> legacy =
            legacyComputeAvoidance(list, fixedId, targetX, targetY);

        QVERIFY2(seats(actual, PanelOrientation::Vertical)
                     == seats(legacy, PanelOrientation::Vertical),
                 qPrintable(QStringLiteral("trial %1 fixed=%2 target=(%3,%4)\n"
                                           "actual: %5\nlegacy: %6")
                                .arg(trial)
                                .arg(fixedId)
                                .arg(targetX)
                                .arg(targetY)
                                .arg(seatText(actual, PanelOrientation::Vertical),
                                     seatText(legacy, PanelOrientation::Vertical))));
        // 输入可能是非法布局（越界/重叠），旧实现同样可能留下残余重叠：这里
        // 只要求与 HEAD 行为一致；合法布局的无重叠由
        // verticalAvoidanceFromValidLayoutNoOverlap 覆盖。
        QCOMPARE(anyOverlap(actual, PanelOrientation::Vertical),
                 anyOverlap(legacy, PanelOrientation::Vertical));
    }
}

void TestLayout::verticalAvoidanceFromValidLayoutNoOverlap()
{
    QRandomGenerator rng(0x5EEDBEEF);
    for (int trial = 0; trial < 120; ++trial) {
        QList<WidgetInstance> list;
        const int n = 2 + int(rng.bounded(6));
        for (int i = 0; i < n; ++i) {
            WidgetInstance inst = makeInstance(QStringLiteral("v%1").arg(i), -1, -1,
                                               1 + int(rng.bounded(4)),
                                               1 + int(rng.bounded(4)));
            WidgetGrid::placeFirstFree(inst, list, PanelOrientation::Vertical);
            list.append(inst);
        }
        const int fixedIndex = int(rng.bounded(n));
        const WidgetInstance &fixed = list.at(fixedIndex);
        const int fixedCols = qBound(1, fixed.cols, kCols);
        const int targetX = int(rng.bounded(5 - fixedCols));
        const int targetY = int(rng.bounded(10));
        const QList<WidgetInstance> result =
            WidgetGrid::computeAvoidance(list, fixed.instanceId, targetX, targetY,
                                         PanelOrientation::Vertical);

        QList<WidgetInstance> placed = result;
        placed[fixedIndex].setGridFor(PanelOrientation::Vertical, targetX, targetY);
        QVERIFY2(!anyOverlap(placed, PanelOrientation::Vertical),
                 qPrintable(QStringLiteral("trial %1 纵向落位 (%2,%3) 后重叠: %4")
                                .arg(trial)
                                .arg(targetX)
                                .arg(targetY)
                                .arg(seatText(placed, PanelOrientation::Vertical))));
        QCOMPARE(result.at(fixedIndex).gridX, fixed.gridX);
        QCOMPARE(result.at(fixedIndex).gridY, fixed.gridY);
    }
}

void TestLayout::verticalNormalizeIdentityOnValidLayouts()
{
    QRandomGenerator rng(0x1CE);
    for (int trial = 0; trial < 120; ++trial) {
        QList<WidgetInstance> list;
        const int n = 1 + int(rng.bounded(8));
        for (int i = 0; i < n; ++i) {
            WidgetInstance inst = makeInstance(QStringLiteral("v%1").arg(i), -1, -1,
                                               1 + int(rng.bounded(4)),
                                               1 + int(rng.bounded(5)));
            WidgetGrid::placeFirstFree(inst, list, PanelOrientation::Vertical);
            list.append(inst);
        }
        const QList<WidgetInstance> normalized =
            WidgetGrid::normalize(list, PanelOrientation::Vertical);
        QVERIFY2(seats(normalized, PanelOrientation::Vertical)
                     == seats(list, PanelOrientation::Vertical),
                 qPrintable(QStringLiteral("trial %1: 合法纵向布局被 normalize 改动: %2 -> %3")
                                .arg(trial)
                                .arg(seatText(list, PanelOrientation::Vertical),
                                     seatText(normalized, PanelOrientation::Vertical))));
        QVERIFY2(WidgetGrid::layoutEquals(list, normalized, PanelOrientation::Vertical),
                 "合法纵向布局 normalize 后 layoutEquals 应保持不变");
    }
}

void TestLayout::verticalLayoutEqualsGolden()
{
    QList<WidgetInstance> a;
    QList<WidgetInstance> b;
    a.append(makeInstance(QStringLiteral("x"), 1, 2, 2, 2));
    b.append(makeInstance(QStringLiteral("x"), 1, 2, 2, 2));
    // 横向槽位不同不影响纵向相等
    b[0].hasHorizontal = true;
    b[0].hGridX = 3;
    b[0].hGridY = 0;

    QVERIFY(WidgetGrid::layoutEquals(a, b, PanelOrientation::Vertical));
    QVERIFY(legacyLayoutEquals(a, b));
    QVERIFY(!WidgetGrid::layoutEquals(a, b, PanelOrientation::Horizontal));

    b[0].gridY = 3;
    QVERIFY(!WidgetGrid::layoutEquals(a, b, PanelOrientation::Vertical));
    QVERIFY(!legacyLayoutEquals(a, b));
}

// ===========================================================================
// instanceRect / layoutEquals
// ===========================================================================

void TestLayout::instanceRectBothOrientations()
{
    WidgetInstance inst = makeInstance(QStringLiteral("a"), 1, 1, 2, 2);
    inst.hasHorizontal = true;
    inst.hGridX = 3;
    inst.hGridY = 2;
    inst.cols = 2;
    inst.rows = 1;

    QCOMPARE(WidgetGrid::instanceRect(inst, PanelOrientation::Vertical),
             QRect(1, 1, 2, 1));
    QCOMPARE(WidgetGrid::instanceRect(inst, PanelOrientation::Horizontal),
             QRect(3, 2, 2, 1));

    // 非法尺寸夹取：cols∈[1,4]；纵向 rows>=1，横向 rows∈[1,4]
    WidgetInstance bad = makeInstance(QStringLiteral("bad"), 0, 0, 0, 0);
    QCOMPARE(WidgetGrid::instanceRect(bad, PanelOrientation::Vertical), QRect(0, 0, 1, 1));
    bad.cols = 9;
    bad.rows = 9;
    QCOMPARE(WidgetGrid::instanceRect(bad, PanelOrientation::Vertical), QRect(0, 0, 4, 9));
    // instanceRect 只负责夹取，不判隐藏：横向坐标取 h 槽位
    bad.hasHorizontal = true;
    bad.hGridX = 0;
    bad.hGridY = 0;
    QCOMPARE(WidgetGrid::instanceRect(bad, PanelOrientation::Horizontal), QRect(0, 0, 4, 4));

    // 隐藏实例（无横向槽位）没有有效矩形语义：instanceRect 只做夹取不判隐藏，
    // 调用方（placeFirstFree/computeAvoidance/normalize）负责跳过。
    WidgetInstance hidden = makeInstance(QStringLiteral("hidden"), 0, 0, 1, 5);
    QCOMPARE(WidgetGrid::instanceRect(hidden, PanelOrientation::Horizontal).height(), 4);
}

void TestLayout::layoutEqualsIgnoresOtherDirection()
{
    QList<WidgetInstance> a{makeInstance(QStringLiteral("x"), 0, 0, 2, 2)};
    QList<WidgetInstance> b{makeInstance(QStringLiteral("x"), 0, 0, 2, 2)};
    a[0] = makeHorizontal(QStringLiteral("x"), 1, 1, 2, 2);
    b[0] = makeHorizontal(QStringLiteral("x"), 3, 0, 2, 2);

    QVERIFY(WidgetGrid::layoutEquals(a, b, PanelOrientation::Vertical));
    QVERIFY(!WidgetGrid::layoutEquals(a, b, PanelOrientation::Horizontal));

    b[0].hGridX = 1;
    b[0].hGridY = 1;
    QVERIFY(WidgetGrid::layoutEquals(a, b, PanelOrientation::Horizontal));

    // 隐藏态也参与横向比较
    b[0].hasHorizontal = false;
    QVERIFY(!WidgetGrid::layoutEquals(a, b, PanelOrientation::Horizontal));
    QVERIFY(WidgetGrid::layoutEquals(a, b, PanelOrientation::Vertical));
}

// ===========================================================================
// 归一化
// ===========================================================================

void TestLayout::horizontalNormalizeIdempotent()
{
    QList<WidgetInstance> list;
    list.append(makeHorizontal(QStringLiteral("a"), 2, 0, 2, 2));
    list.append(makeInstance(QStringLiteral("b"), 0, 0, 1, 1)); // 缺横向槽位
    list.append(makeHorizontal(QStringLiteral("tall"), 0, 0, 1, 5)); // 隐藏

    QList<WidgetInstance> first = WidgetGrid::normalize(list, PanelOrientation::Horizontal);
    QList<WidgetInstance> second = WidgetGrid::normalize(first, PanelOrientation::Horizontal);

    QVERIFY(WidgetGrid::layoutEquals(first, second, PanelOrientation::Horizontal));
    QVERIFY(!anyOverlap(first, PanelOrientation::Horizontal));
    const QMap<QString, QPoint> map = seats(first, PanelOrientation::Horizontal);
    QCOMPARE(map.value(QStringLiteral("a")), QPoint(2, 0)); // 已有着保持
    QVERIFY(map.value(QStringLiteral("b")).x() >= 0);
    QVERIFY(!first.at(2).hasHorizontal);
}

void TestLayout::verticalNormalizeRepairsOutOfBounds()
{
    QList<WidgetInstance> list;
    list.append(makeInstance(QStringLiteral("b"), 0, 0, 2, 2));
    list.append(makeInstance(QStringLiteral("a"), 3, 0, 2, 2)); // 3+2>4 越界

    const QList<WidgetInstance> result = WidgetGrid::normalize(list, PanelOrientation::Vertical);
    const QMap<QString, QPoint> map = seats(result, PanelOrientation::Vertical);
    QCOMPARE(map.value(QStringLiteral("b")), QPoint(0, 0));
    QCOMPARE(map.value(QStringLiteral("a")), QPoint(2, 0));
    QVERIFY(!anyOverlap(result, PanelOrientation::Vertical));
}

void TestLayout::resizeTallInstanceRestoresHorizontalSlot()
{
    QList<WidgetInstance> list;
    list.append(makeInstance(QStringLiteral("tall"), 0, 2, 1, 5));
    list.append(makeHorizontal(QStringLiteral("small"), 0, 0, 1, 1));

    QList<WidgetInstance> hidden = WidgetGrid::normalize(list, PanelOrientation::Horizontal);
    QVERIFY(!hidden.at(0).hasHorizontal);

    // 用户把 rows=5 的组件改成 1x3（纵向），切到横向时应恢复可见
    hidden[0].rows = 3;
    QList<WidgetInstance> visible = WidgetGrid::normalize(hidden, PanelOrientation::Horizontal);
    QVERIFY(visible.at(0).hasHorizontal);
    QVERIFY(!anyOverlap(visible, PanelOrientation::Horizontal));
    QVERIFY(visible.at(0).hGridY + 3 <= WidgetGrid::kHorizontalRows);
}

void TestLayout::horizontalNormalizeKeepsAlreadyValidSlots()
{
    QList<WidgetInstance> list;
    list.append(makeHorizontal(QStringLiteral("a"), 2, 0, 2, 2));
    list.append(makeHorizontal(QStringLiteral("b"), 0, 0, 2, 2));

    const QList<WidgetInstance> result = WidgetGrid::normalize(list, PanelOrientation::Horizontal);
    QCOMPARE(seats(result, PanelOrientation::Horizontal),
             (QMap<QString, QPoint>{{QStringLiteral("a"), QPoint(2, 0)},
                                     {QStringLiteral("b"), QPoint(0, 0)}}));
}

// ===========================================================================
// 契约迁移（期望红：当前实现不满足）
// ===========================================================================

void TestLayout::contractMigrationUsesVisualOrder()
{
    // 契约 §3.3：v1 迁移必须按 (gridY, gridX, instanceId) 视觉序依次 placeFirstFree。
    // 文件里的顺序（写入顺序）没有视觉含义，不能作为分配顺序。
    QList<WidgetInstance> legacy;
    legacy.append(makeInstance(QStringLiteral("c"), 0, 0, 1, 1));
    legacy.append(makeInstance(QStringLiteral("a"), 2, 1, 1, 1));
    legacy.append(makeInstance(QStringLiteral("b"), 0, 1, 1, 1));
    legacy.append(makeInstance(QStringLiteral("d"), 3, 0, 1, 1));
    for (WidgetInstance &inst : legacy)
        QVERIFY(!inst.hasHorizontal);

    const QList<WidgetInstance> migrated =
        WidgetGrid::normalize(legacy, PanelOrientation::Horizontal);

    const QMap<QString, QPoint> expected{
        {QStringLiteral("c"), QPoint(0, 0)}, {QStringLiteral("d"), QPoint(0, 1)},
        {QStringLiteral("b"), QPoint(0, 2)}, {QStringLiteral("a"), QPoint(0, 3)}};
    const QMap<QString, QPoint> actual = seats(migrated, PanelOrientation::Horizontal);
    QVERIFY2(actual == expected,
             qPrintable(QStringLiteral("契约 §3.3 要求按视觉序迁移；实际=%1；期望=%2")
                            .arg(seatText(migrated, PanelOrientation::Horizontal))
                            .arg(QStringLiteral("c=(0,0), d=(0,1), b=(0,2), a=(0,3)"))));
}

void TestLayout::contractMigrationKeepsExistingHorizontalSlot()
{
    // 契约 T-MIG-2：部分 v2（有的实例缺 horizontal）只补缺失，已有着保持。
    // 缺失实例在文件里靠前时，不能抢占后者的已有槽位。
    QList<WidgetInstance> partial;
    partial.append(makeInstance(QStringLiteral("missing"), 0, 0, 2, 2)); // 先缺槽位
    partial.append(makeHorizontal(QStringLiteral("existing"), 0, 0, 2, 2));

    const QList<WidgetInstance> migrated =
        WidgetGrid::normalize(partial, PanelOrientation::Horizontal);
    const QMap<QString, QPoint> actual = seats(migrated, PanelOrientation::Horizontal);

    QVERIFY2(actual.value(QStringLiteral("existing")) == QPoint(0, 0)
                 && actual.value(QStringLiteral("missing")) == QPoint(0, 2),
             qPrintable(QStringLiteral(
                            "契约 T-MIG-2 不满足：已有横向槽位被缺槽位实例挤走；实际=%1；"
                            "期望 existing=(0,0), missing=(0,2)")
                            .arg(seatText(migrated, PanelOrientation::Horizontal))));
    QVERIFY2(!anyOverlap(migrated, PanelOrientation::Horizontal),
             "部分 v2 迁移后重叠");
}

// ===========================================================================
// JSON / 迁移 / 镜像
// ===========================================================================

void TestLayout::jsonRoundingV2()
{
    WidgetInstance inst = makeHorizontal(QStringLiteral("a"), 3, 2, 2, 1);
    inst.gridX = 1;
    inst.gridY = 0;

    const QJsonObject obj = WidgetTypes::instanceToJson(inst);
    QCOMPARE(obj.value(QStringLiteral("gridX")).toInt(), 1); // 顶层恒为纵向
    QCOMPARE(obj.value(QStringLiteral("gridY")).toInt(), 0);
    const QJsonObject horizontal = obj.value(QStringLiteral("horizontal")).toObject();
    QCOMPARE(horizontal.value(QStringLiteral("gridX")).toInt(), 3);
    QCOMPARE(horizontal.value(QStringLiteral("gridY")).toInt(), 2);

    const WidgetInstance back = WidgetTypes::instanceFromJson(obj);
    QVERIFY(back.hasHorizontal);
    QCOMPARE(back.hGridX, 3);
    QCOMPARE(back.hGridY, 2);
    QCOMPARE(back.gridX, 1);
    QCOMPARE(back.gridY, 0);
    QCOMPARE(back.cols, 2);
    QCOMPARE(back.rows, 1);
    QCOMPARE(back.instanceId, QStringLiteral("a"));

    // 完整 JSON 文档往返（installed.json 场景）
    QJsonObject root;
    root.insert(QStringLiteral("version"), 2);
    root.insert(QStringLiteral("instances"), QJsonArray{obj});
    const QJsonDocument doc(root);
    const QJsonObject reparsed =
        QJsonDocument::fromJson(doc.toJson(QJsonDocument::Compact)).object();
    QCOMPARE(reparsed.value(QStringLiteral("version")).toInt(), 2);
    const WidgetInstance again = WidgetTypes::instanceFromJson(
        reparsed.value(QStringLiteral("instances")).toArray().first().toObject());
    QVERIFY(again.hasHorizontal);
    QCOMPARE(again.hGridX, 3);
}

void TestLayout::jsonDefaultsAndPartialHorizontal()
{
    // 缺失字段默认值（v1 兼容）
    const WidgetInstance defaults = WidgetTypes::instanceFromJson(parseObject(
        R"({"instanceId":"a","widgetId":"w"})"));
    QCOMPARE(defaults.gridX, -1);
    QCOMPARE(defaults.gridY, -1);
    QCOMPARE(defaults.cols, 2);
    QCOMPARE(defaults.rows, 2);
    QVERIFY(!defaults.hasHorizontal);

    // horizontal 缺一半字段：忽略，交给 normalize 重新分配
    const WidgetInstance partial = WidgetTypes::instanceFromJson(parseObject(
        R"({"instanceId":"a","widgetId":"w","gridX":0,"gridY":0,
            "horizontal":{"gridX":1}})"));
    QVERIFY(!partial.hasHorizontal);
    QCOMPARE(partial.hGridX, -1);
    QCOMPARE(partial.hGridY, -1);

    // 非对象 horizontal：忽略
    const WidgetInstance wrongType = WidgetTypes::instanceFromJson(parseObject(
        R"({"instanceId":"a","widgetId":"w","horizontal":3})"));
    QVERIFY(!wrongType.hasHorizontal);
}

void TestLayout::jsonRowsOverFourHasNoHorizontal()
{
    // rows>4：即使旧数据带着 horizontal 也不建立横向槽位（横向隐藏）
    const WidgetInstance tall = WidgetTypes::instanceFromJson(parseObject(
        R"({"instanceId":"t","widgetId":"w","gridX":0,"gridY":0,"cols":1,"rows":5,
            "horizontal":{"gridX":1,"gridY":1}})"));
    QVERIFY(!tall.hasHorizontal);
    QCOMPARE(tall.rows, 5);

    WidgetInstance inst = makeInstance(QStringLiteral("t"), 0, 0, 1, 5);
    inst.rows = 5;
    QVERIFY(!WidgetTypes::instanceToJson(inst).contains(QStringLiteral("horizontal")));

    // rows=4 是允许的上限
    const WidgetInstance four = WidgetTypes::instanceFromJson(parseObject(
        R"({"instanceId":"f","widgetId":"w","rows":4,
            "horizontal":{"gridX":2,"gridY":0}})"));
    QVERIFY(four.hasHorizontal);
    QCOMPARE(four.hGridX, 2);
}

void TestLayout::jsonV1MigrationAssignsHorizontalSlots()
{
    // 视觉序与文件顺序一致时，迁移结果应等于契约分配，并写回 v2
    const QJsonObject root = parseObject(
        R"({"version":1,"instances":[
            {"instanceId":"a","widgetId":"w","gridX":0,"gridY":0,"cols":2,"rows":2},
            {"instanceId":"b","widgetId":"w2","gridX":2,"gridY":0,"cols":2,"rows":2},
            {"instanceId":"c","widgetId":"w3","gridX":0,"gridY":1,"cols":1,"rows":1},
            {"instanceId":"d","widgetId":"w4","gridX":3,"gridY":2,"cols":1,"rows":5}
        ]})");
    QCOMPARE(root.value(QStringLiteral("version")).toInt(), 1);
    QList<WidgetInstance> list;
    for (const QJsonValue &value : root.value(QStringLiteral("instances")).toArray())
        list.append(WidgetTypes::instanceFromJson(value.toObject()));

    const QList<WidgetInstance> migrated =
        WidgetGrid::normalize(list, PanelOrientation::Horizontal);
    const QMap<QString, QPoint> map = seats(migrated, PanelOrientation::Horizontal);

    QCOMPARE(map.value(QStringLiteral("a")), QPoint(0, 0));
    QCOMPARE(map.value(QStringLiteral("b")), QPoint(0, 2));
    QCOMPARE(map.value(QStringLiteral("c")), QPoint(2, 0));
    QVERIFY(!migrated.at(3).hasHorizontal); // rows=5 隐藏
    QVERIFY(!anyOverlap(migrated, PanelOrientation::Horizontal));

    // 迁移后序列化为 v2：顶层仍为纵向，horizontal 存在
    const QJsonObject a = WidgetTypes::instanceToJson(migrated.at(0));
    QCOMPARE(a.value(QStringLiteral("gridX")).toInt(), 0);
    QCOMPARE(a.value(QStringLiteral("gridY")).toInt(), 0);
    QVERIFY(a.contains(QStringLiteral("horizontal")));
    QVERIFY(!WidgetTypes::instanceToJson(migrated.at(3))
                 .contains(QStringLiteral("horizontal")));

    // 幂等：再 normalize 一次结果不变
    const QList<WidgetInstance> again =
        WidgetGrid::normalize(migrated, PanelOrientation::Horizontal);
    QVERIFY(WidgetGrid::layoutEquals(migrated, again, PanelOrientation::Horizontal));
}

void TestLayout::jsonLegacyMirrorKeepsVertical()
{
    // 模拟旧构建：只读顶层 gridX/gridY、忽略 version/horizontal
    const QJsonObject v2 = parseObject(
        R"({"instanceId":"a","widgetId":"w","gridX":1,"gridY":2,"cols":2,"rows":2,
            "horizontal":{"gridX":3,"gridY":0}})");
    QJsonObject downgraded = v2;
    downgraded.remove(QStringLiteral("horizontal"));

    const WidgetInstance oldBuild = WidgetTypes::instanceFromJson(downgraded);
    const WidgetInstance newBuild = WidgetTypes::instanceFromJson(v2);
    QCOMPARE(oldBuild.gridX, newBuild.gridX);
    QCOMPARE(oldBuild.gridY, newBuild.gridY);
    QCOMPARE(oldBuild.gridX, 1);
    QCOMPARE(oldBuild.gridY, 2);
    QVERIFY(!oldBuild.hasHorizontal);

    // 降级后的纵向布局经 normalize（纵向）不变
    const QList<WidgetInstance> normalized =
        WidgetGrid::normalize({oldBuild}, PanelOrientation::Vertical);
    QCOMPARE(normalized.first().gridX, 1);
    QCOMPARE(normalized.first().gridY, 2);
}

// ===========================================================================
// 四边几何 / 弹窗纯函数
// ===========================================================================

void TestLayout::edgeFromAnchorsMapping()
{
    using namespace PanelGeometry;
    QCOMPARE(edgeFromAnchors(kAnchorRight | kAnchorTop | kAnchorBottom), EdgeRight);
    QCOMPARE(edgeFromAnchors(kAnchorLeft | kAnchorTop | kAnchorBottom), EdgeLeft);
    QCOMPARE(edgeFromAnchors(kAnchorTop | kAnchorLeft | kAnchorRight), EdgeTop);
    QCOMPARE(edgeFromAnchors(kAnchorBottom | kAnchorLeft | kAnchorRight), EdgeBottom);

    // 左右都出现 / 都没有：按 fallback（默认 Right），与单一 position 设置一致
    QCOMPARE(edgeFromAnchors(kAnchorLeft | kAnchorRight), EdgeRight);
    QCOMPARE(edgeFromAnchors(kAnchorLeft | kAnchorRight, EdgeLeft), EdgeLeft);
    // 上下都出现时没有水平边：按 fallback（默认 Right）；fallback 可显式指定
    QCOMPARE(edgeFromAnchors(kAnchorTop | kAnchorBottom), EdgeRight);
    QCOMPARE(edgeFromAnchors(kAnchorTop | kAnchorBottom, EdgeTop), EdgeTop);
    QCOMPARE(edgeFromAnchors(0), EdgeRight);
    QCOMPARE(edgeFromAnchors(0, EdgeTop), EdgeTop);
    // 三边锚定（Right+Top+Bottom）判 Right；四边全给也按 Right
    QCOMPARE(edgeFromAnchors(kAnchorLeft | kAnchorRight | kAnchorTop | kAnchorBottom),
             EdgeRight);

    QVERIFY(isHorizontalEdge(EdgeTop));
    QVERIFY(isHorizontalEdge(EdgeBottom));
    QVERIFY(!isHorizontalEdge(EdgeLeft));
    QVERIFY(!isHorizontalEdge(EdgeRight));
}

void TestLayout::panelRectFourEdges()
{
    using namespace PanelGeometry;
    const QRect screen(0, 0, 1920, 1080);
    const int top = 30;
    const int right = 8;
    const int bottom = 40;
    const int left = 12;

    QCOMPARE(panelRect(EdgeRight, screen, 380, 0, top, right, bottom, left),
             QRect(1920 - 8 - 380, 30, 380, 1080 - 30 - 40));
    QCOMPARE(panelRect(EdgeLeft, screen, 380, 0, top, right, bottom, left),
             QRect(12, 30, 380, 1080 - 30 - 40));
    QCOMPARE(panelRect(EdgeTop, screen, 0, 414, top, right, bottom, left),
             QRect(12, 30, 1920 - 12 - 8, 414));
    QCOMPARE(panelRect(EdgeBottom, screen, 0, 414, top, right, bottom, left),
             QRect(12, 1080 - 40 - 414, 1920 - 12 - 8, 414));

    // 显式尺寸覆盖屏幕跨度
    QCOMPARE(panelRect(EdgeRight, screen, 380, 500, top, right, bottom, left),
             QRect(1532, 30, 380, 500));
    QCOMPARE(panelRect(EdgeTop, screen, 900, 380, top, right, bottom, left),
             QRect(12, 30, 900, 380));

    // 非原点屏幕（多屏场景）：公式使用 screen 的绝对坐标
    const QRect second(1920, 0, 1280, 1024);
    QCOMPARE(panelRect(EdgeRight, second, 380, 0, top, right, bottom, left),
             QRect(1920 + 1280 - 8 - 380, 30, 380, 1024 - 70));
    QCOMPARE(panelRect(EdgeBottom, second, 0, 414, top, right, bottom, left),
             QRect(1920 + 12, 1024 - 40 - 414, 1280 - 20, 414));
}

void TestLayout::placePopupRightEdge()
{
    using namespace PanelGeometry;
    const QRect screen(0, 0, 1920, 1080);
    const QRect panel = panelRect(EdgeRight, screen, 380, 0, 30, 8, 40, 12);

    // 设置弹窗 316x500：外侧（面板左边）能完整放下 → 优先外侧
    QCOMPARE(placePopup(EdgeRight, panel, QSize(316, 500), screen, QPoint(1600, 300)),
             QPoint(-316 - kPopupGap, 300 - 500 / 2));
    // 添加小组件 520x600
    QCOMPARE(placePopup(EdgeRight, panel, QSize(520, 600), screen, QPoint(1700, 700)),
             QPoint(-520 - kPopupGap, 700 - 600 / 2));
    // 无鼠标来源：交叉轴在面板内居中
    QCOMPARE(placePopup(EdgeRight, panel, QSize(316, 500), screen, QPoint(-1, -1)),
             QPoint(-324, (panel.height() - 500) / 2));
    // 右侧弹窗若外侧越出屏幕（屏幕很窄），回退内侧（覆盖面板）
    const QRect narrow(0, 0, 480, 800);
    const QRect narrowPanel = panelRect(EdgeRight, narrow, 380, 0, 0, 8, 0, 0);
    const QPoint inside = placePopup(EdgeRight, narrowPanel, QSize(316, 400), narrow,
                                     QPoint(300, 200));
    QCOMPARE(inside, QPoint(380 - 316 - kPopupGap, 200 - 200));
}

void TestLayout::placePopupTopBottomLeftEdges()
{
    using namespace PanelGeometry;
    const QRect screen(0, 0, 1920, 1080);

    // Top：弹窗外侧 = 面板下方
    const QRect topPanel = panelRect(EdgeTop, screen, 0, 414, 30, 8, 40, 12);
    QCOMPARE(placePopup(EdgeTop, topPanel, QSize(316, 500), screen, QPoint(960, 100)),
             QPoint(960 - 158, 414 + kPopupGap));

    // Bottom：弹窗外侧 = 面板上方
    const QRect bottomPanel = panelRect(EdgeBottom, screen, 0, 414, 30, 8, 40, 12);
    QCOMPARE(placePopup(EdgeBottom, bottomPanel, QSize(316, 500), screen,
                        QPoint(960, 700)),
             QPoint(960 - 158, -500 - kPopupGap));

    // Left：弹窗外侧 = 面板右边
    const QRect leftPanel = panelRect(EdgeLeft, screen, 380, 0, 30, 8, 40, 12);
    QCOMPARE(placePopup(EdgeLeft, leftPanel, QSize(520, 600), screen, QPoint(200, 700)),
             QPoint(380 + kPopupGap, 700 - 300));
}

void TestLayout::placePopupFallsBackToClampedPosition()
{
    using namespace PanelGeometry;
    const QRect screen(0, 0, 1920, 1080);
    const QRect panel = panelRect(EdgeRight, screen, 380, 0, 30, 8, 40, 12);

    // 鼠标贴近屏幕上边缘：外侧/内侧都放不下 → 双轴夹取（允许覆盖面板，不能出屏）
    QCOMPARE(placePopup(EdgeRight, panel, QSize(316, 500), screen, QPoint(1600, 20)),
             QPoint(-324, -30));

    // 弹窗比屏幕还大：钳到屏幕左上角
    QCOMPARE(placePopup(EdgeRight, panel, QSize(2000, 1200), screen,
                        QPoint(1600, 300)),
             QPoint(0 - panel.left(), 0 - panel.top()));

    // 结果始终在屏幕内（相对坐标 + 面板原点换算后校验）
    const QPoint rel = placePopup(EdgeRight, panel, QSize(520, 600), screen,
                                  QPoint(1800, 100));
    const QPoint global = rel + panel.topLeft();
    QVERIFY(global.x() >= screen.left());
    QVERIFY(global.y() >= screen.top());
    QVERIFY(global.x() + 520 <= screen.right() + 1);
    QVERIFY(global.y() + 600 <= screen.bottom() + 1);
}

void TestLayout::placePopupInvalidInput()
{
    using namespace PanelGeometry;
    const QRect screen(0, 0, 1920, 1080);
    const QRect panel = panelRect(EdgeRight, screen, 380, 0, 0, 8, 0, 0);

    QCOMPARE(placePopup(EdgeRight, panel, QSize(0, 100), screen, QPoint(0, 0)),
             QPoint(0, 0));
    QCOMPARE(placePopup(EdgeRight, panel, QSize(100, 0), screen, QPoint(0, 0)),
             QPoint(0, 0));
    QCOMPARE(placePopup(EdgeRight, QRect(), QSize(100, 100), screen, QPoint(0, 0)),
             QPoint(0, 0));
    QCOMPARE(placePopup(EdgeRight, panel, QSize(100, 100), QRect(), QPoint(0, 0)),
             QPoint(0, 0));
}

// ===========================================================================
// 横纵一致性：横向 placeFirstFree == 纵向 placeFirstFree 的转置
// ===========================================================================

void TestLayout::horizontalPlaceIsTransposeOfVertical()
{
    QRandomGenerator rng(0xBEEF);
    for (int trial = 0; trial < 200; ++trial) {
        QList<WidgetInstance> vertical;
        const int n = int(rng.bounded(6));
        for (int i = 0; i < n; ++i) {
            WidgetInstance inst = makeInstance(QStringLiteral("o%1").arg(i), -1, -1,
                                               1 + int(rng.bounded(4)),
                                               1 + int(rng.bounded(4)));
            WidgetGrid::placeFirstFree(inst, vertical, PanelOrientation::Vertical);
            vertical.append(inst);
        }

        const int newCols = 1 + int(rng.bounded(4));
        const int newRows = 1 + int(rng.bounded(4));

        WidgetInstance vNew = makeInstance(QStringLiteral("new"), -1, -1, newCols, newRows);
        WidgetGrid::placeFirstFree(vNew, vertical, PanelOrientation::Vertical);

        QList<WidgetInstance> horizontal = transposeToHorizontal(vertical);
        WidgetInstance hNew = transposeToHorizontal({vNew}).first();
        WidgetGrid::placeFirstFree(hNew, horizontal, PanelOrientation::Horizontal);

        const WidgetInstance back = transposeToVertical({hNew}).first();
        QVERIFY2(QPoint(back.gridX, back.gridY) == QPoint(vNew.gridX, vNew.gridY),
                 qPrintable(QStringLiteral("trial %1: 纵向=(%2,%3) 横向转置=(%4,%5)")
                                .arg(trial)
                                .arg(vNew.gridX)
                                .arg(vNew.gridY)
                                .arg(back.gridX)
                                .arg(back.gridY)));
    }
}

// ===========================================================================
// QML 静态断言：AC-19 / T-H-7
// ===========================================================================

void TestLayout::qmlResolvedPositionHandlerResetsTransientState()
{
#ifdef PANEL_SOURCE_DIR
    const QString path =
        QStringLiteral(PANEL_SOURCE_DIR) + QStringLiteral("/package/main.qml");
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        QSKIP("QML 源码不可用（独立构建目录），跳过静态断言");
    const QString content = QString::fromUtf8(file.readAll());
    const int start = content.indexOf(QStringLiteral("function onResolvedPositionChanged"));
    QVERIFY2(start >= 0, "main.qml 缺少 onResolvedPositionChanged 处理器");

    const int end = content.indexOf(QStringLiteral("\n        }"), start + 1);
    const QString handler =
        content.mid(start, (end < 0 ? qMin(content.size(), start + 2000) : end) - start);

    // 契约 AC-19 / T-H-7：auto 跟随任务栏位置变化时，若二级弹窗开着或正在拖拽，
    // 必须关闭弹窗并复位拖拽状态，否则弹窗停在旧屏幕位置、跨方向残留拖拽。
    const bool closesPopups = handler.contains(QStringLiteral("closeAllPopups"));
    const bool resetsDrag = handler.contains(QStringLiteral("topRowFrozen"));
    QVERIFY2(closesPopups && resetsDrag,
             qPrintable(QStringLiteral("AC-19/T-H-7 不满足：onResolvedPositionChanged 需关闭"
                                       "弹窗并复位拖拽状态（closeAllPopups=%1, "
                                       "topRowFrozen=%2）；处理器内容:\n%3")
                            .arg(closesPopups ? QStringLiteral("true") : QStringLiteral("false"))
                            .arg(resetsDrag ? QStringLiteral("true") : QStringLiteral("false"))
                            .arg(handler)));
#else
    QSKIP("未定义 PANEL_SOURCE_DIR，跳过 QML 静态断言");
#endif
}

QTEST_GUILESS_MAIN(TestLayout)
#include "tst_layout.moc"
