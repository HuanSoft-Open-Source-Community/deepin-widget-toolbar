// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "widgetgrid.h"

#include <QDebug>
#include <QRect>
#include <QVector>

#include <algorithm>

namespace WidgetGrid {

namespace {

// 横向实例的有效矩形（隐藏实例不占位，调用方需先判 hasHorizontal）
QRect horizontalRect(const WidgetTypes::WidgetInstance &inst)
{
    return QRect(inst.hGridX, inst.hGridY,
                 qBound(1, inst.cols, kColumns),
                 qBound(1, inst.rows, kHorizontalRows));
}

} // namespace

QRect instanceRect(const WidgetTypes::WidgetInstance &inst,
                   WidgetTypes::PanelOrientation orientation)
{
    if (orientation == WidgetTypes::PanelOrientation::Horizontal)
        return horizontalRect(inst);
    return QRect(inst.gridX, inst.gridY,
                 qBound(1, inst.cols, kColumns),
                 qMax(1, inst.rows));
}

bool layoutEquals(const QList<WidgetTypes::WidgetInstance> &a,
                  const QList<WidgetTypes::WidgetInstance> &b,
                  WidgetTypes::PanelOrientation orientation)
{
    if (a.size() != b.size())
        return false;
    const bool horizontal = orientation == WidgetTypes::PanelOrientation::Horizontal;
    for (int i = 0; i < a.size(); ++i) {
        const WidgetTypes::WidgetInstance &x = a.at(i);
        const WidgetTypes::WidgetInstance &y = b.at(i);
        if (x.instanceId != y.instanceId || x.cols != y.cols || x.rows != y.rows)
            return false;
        if (horizontal) {
            if (x.hasHorizontal != y.hasHorizontal || x.hGridX != y.hGridX
                || x.hGridY != y.hGridY)
                return false;
        } else if (x.gridX != y.gridX || x.gridY != y.gridY) {
            return false;
        }
    }
    return true;
}

void placeFirstFree(WidgetTypes::WidgetInstance &inst,
                    const QList<WidgetTypes::WidgetInstance> &others,
                    WidgetTypes::PanelOrientation orientation)
{
    inst.cols = qBound(1, inst.cols, kColumns);
    inst.rows = qMax(1, inst.rows);

    if (orientation == WidgetTypes::PanelOrientation::Horizontal) {
        // 横向严格四行：放不下的尺寸不分配槽位（隐藏），切回纵向照常显示。
        if (inst.rows > kHorizontalRows) {
            inst.hasHorizontal = false;
            inst.hGridX = -1;
            inst.hGridY = -1;
            return;
        }

        // 列数不限：扫描上界 = 现有内容最右列 + 待放置列数 + 1，保证一定能放下
        int maxRight = 0;
        for (const WidgetTypes::WidgetInstance &other : others) {
            if (!other.hasHorizontal)
                continue;
            maxRight = qMax(maxRight, other.hGridX + qBound(1, other.cols, kColumns));
        }

        const int maxY = kHorizontalRows - inst.rows;
        for (int x = 0; x <= maxRight + 1; ++x) {
            for (int y = 0; y <= maxY; ++y) {
                const QRect candidate(x, y, inst.cols, inst.rows);
                bool free = true;
                for (const WidgetTypes::WidgetInstance &other : others) {
                    if (!other.hasHorizontal)
                        continue;
                    if (horizontalRect(other).intersects(candidate)) {
                        free = false;
                        break;
                    }
                }
                if (free) {
                    inst.hasHorizontal = true;
                    inst.hGridX = x;
                    inst.hGridY = y;
                    return;
                }
            }
        }

        // 兜底：追加到现有内容右侧第一列（同 y=0）
        inst.hasHorizontal = true;
        inst.hGridX = maxRight;
        inst.hGridY = 0;
        return;
    }

    // 纵向不限行：扫描上界 = 现有内容最底行 + 待放置行数 + 1，保证一定能放下
    int maxBottom = 0;
    for (const WidgetTypes::WidgetInstance &other : others)
        maxBottom = qMax(maxBottom, other.gridY + qMax(1, other.rows));
    const int scanLimit = maxBottom + inst.rows + 1;

    for (int y = 0; y <= scanLimit; ++y) {
        for (int x = 0; x + inst.cols <= kColumns; ++x) {
            const QRect candidate(x, y, inst.cols, inst.rows);
            bool free = true;
            for (const WidgetTypes::WidgetInstance &other : others) {
                if (instanceRect(other).intersects(candidate)) {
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

    // 兜底：追加到现有内容最底行下方
    inst.gridX = 0;
    inst.gridY = maxBottom;
}

QList<WidgetTypes::WidgetInstance> normalize(
    const QList<WidgetTypes::WidgetInstance> &instances,
    WidgetTypes::PanelOrientation orientation)
{
    const bool horizontal = orientation == WidgetTypes::PanelOrientation::Horizontal;
    QList<WidgetTypes::WidgetInstance> result;
    result.reserve(instances.size());

    // 尺寸夹取（两个方向一致）：列宽不超过网格列数，行高至少为 1。
    // 横向严格四行：rows>4 的实例隐藏但保留数据（切回纵向照常显示）。
    QVector<bool> needsPlacement(instances.size(), false);
    for (int i = 0; i < instances.size(); ++i) {
        WidgetTypes::WidgetInstance inst = instances.at(i);
        inst.cols = qBound(1, inst.cols, kColumns);
        inst.rows = qMax(1, inst.rows);
        if (horizontal) {
            if (inst.rows > kHorizontalRows) {
                inst.hasHorizontal = false;
                inst.hGridX = -1;
                inst.hGridY = -1;
            } else if (!inst.hasHorizontal || inst.hGridX < 0 || inst.hGridY < 0
                       || inst.hGridY + inst.rows > kHorizontalRows) {
                // 缺失或越界的横向槽位：先标记，稍后按视觉序统一放置
                inst.hasHorizontal = false;
                inst.hGridX = -1;
                inst.hGridY = -1;
                needsPlacement[i] = true;
            }
        } else if (inst.gridX < 0 || inst.gridY < 0
                   || inst.gridX + inst.cols > kColumns) {
            needsPlacement[i] = true;
        }
        result.append(inst);
    }

    if (horizontal) {
        // 横向归一化（契约 §3.3 / T-MIG-1 / T-MIG-2）：
        // 1) 已有合法槽位按视觉序（行→列→id）稳定排序后**先全部预留**；相互重叠时
        //    保留先出现者，后者降级为缺槽。已有且不冲突的槽位不得无谓移动。
        // 2) 其余缺槽实例按纵向视觉序（行→列→id）排序后列优先放入首个空闲矩形，
        //    保证迁移后"从上到下、从左到右"的阅读顺序与纵向一致。
        QList<int> visualOrder;
        visualOrder.reserve(result.size());
        for (int i = 0; i < result.size(); ++i) {
            if (result.at(i).hasHorizontal)
                visualOrder.append(i);
        }
        std::stable_sort(visualOrder.begin(), visualOrder.end(), [&result](int lhs, int rhs) {
            const WidgetTypes::WidgetInstance &a = result.at(lhs);
            const WidgetTypes::WidgetInstance &b = result.at(rhs);
            if (a.hGridY != b.hGridY)
                return a.hGridY < b.hGridY;
            if (a.hGridX != b.hGridX)
                return a.hGridX < b.hGridX;
            return a.instanceId < b.instanceId;
        });

        QList<WidgetTypes::WidgetInstance> reserved;
        reserved.reserve(visualOrder.size());
        for (int index : visualOrder) {
            const QRect candidate = instanceRect(result.at(index), orientation);
            bool conflict = false;
            for (const WidgetTypes::WidgetInstance &other : reserved) {
                if (instanceRect(other, orientation).intersects(candidate)) {
                    conflict = true;
                    break;
                }
            }
            if (!conflict) {
                reserved.append(result.at(index));
                continue;
            }
            WidgetTypes::WidgetInstance inst = result.at(index);
            inst.hasHorizontal = false;
            inst.hGridX = -1;
            inst.hGridY = -1;
            result[index] = inst;
            needsPlacement[index] = true;
        }

        QList<int> pending;
        for (int i = 0; i < result.size(); ++i) {
            if (needsPlacement.at(i))
                pending.append(i);
        }
        std::stable_sort(pending.begin(), pending.end(), [&result](int lhs, int rhs) {
            const WidgetTypes::WidgetInstance &a = result.at(lhs);
            const WidgetTypes::WidgetInstance &b = result.at(rhs);
            if (a.gridY != b.gridY)
                return a.gridY < b.gridY;
            if (a.gridX != b.gridX)
                return a.gridX < b.gridX;
            return a.instanceId < b.instanceId;
        });
        for (int index : pending) {
            WidgetTypes::WidgetInstance inst = result.at(index);
            placeFirstFree(inst, reserved, orientation);
            result[index] = inst;
            if (inst.hasHorizontal)
                reserved.append(inst);
        }
        return result;
    }

    // 1) 纵向：越界槽位重新放入首个空闲格（不移动其它实例）
    for (int i = 0; i < result.size(); ++i) {
        if (needsPlacement.at(i))
            placeFirstFree(result[i], result.mid(0, i), orientation);
    }

    // 2) 残留重叠：按列表顺序固定靠前者，其余实例沿另一轴联动避让
    const int maxPasses = result.size() + 1;
    for (int pass = 0; pass < maxPasses; ++pass) {
        bool overlap = false;
        QString anchorId;
        int anchorX = 0;
        int anchorY = 0;
        for (int i = 0; i < result.size() && !overlap; ++i) {
            const QRect a = instanceRect(result.at(i), orientation);
            for (int j = i + 1; j < result.size(); ++j) {
                if (a.intersects(instanceRect(result.at(j), orientation))) {
                    const WidgetTypes::WidgetInstance &anchor = result.at(i);
                    anchorId = anchor.instanceId;
                    anchorX = anchor.gridX;
                    anchorY = anchor.gridY;
                    overlap = true;
                    break;
                }
            }
        }
        if (!overlap)
            return result;
        result = computeAvoidance(result, anchorId, anchorX, anchorY, orientation);
    }
    return result;
}

QList<WidgetTypes::WidgetInstance> computeAvoidance(
    const QList<WidgetTypes::WidgetInstance> &instances,
    const QString &fixedId, int targetX, int targetY,
    WidgetTypes::PanelOrientation orientation)
{
    QList<WidgetTypes::WidgetInstance> result = instances;
    int fixedIndex = -1;
    for (int i = 0; i < result.size(); ++i) {
        if (result.at(i).instanceId == fixedId) {
            fixedIndex = i;
            break;
        }
    }
    if (fixedIndex < 0)
        return instances;

    // 固定实例（拖拽源）在返回布局中保持原位置，落位前不移动自身；
    // 避让冲突按目标矩形计算，其原占位视为可让出的空间（预览时表现为被让开的洞）。
    const WidgetTypes::WidgetInstance &fixedInst = result.at(fixedIndex);

    if (orientation == WidgetTypes::PanelOrientation::Horizontal) {
        // 横向隐藏实例（rows>4）不参与横向布局，也不能被拖拽：原样返回
        if (!fixedInst.hasHorizontal)
            return instances;

        const int fixedRows = qBound(1, fixedInst.rows, kHorizontalRows);
        const int targetRow = qBound(0, targetY, kHorizontalRows - fixedRows);
        const QRect fixedRect(targetX, targetRow,
                              qBound(1, fixedInst.cols, kColumns), fixedRows);

        int maxRight = 0;
        for (const WidgetTypes::WidgetInstance &inst : result) {
            if (!inst.hasHorizontal)
                continue;
            maxRight = qMax(maxRight, inst.hGridX + qBound(1, inst.cols, kColumns));
        }
        // 扫描上限覆盖现有内容与固定目标矩形：保证任何冲突实例都能在界内找到候选
        const int scanLimit = qMax(maxRight, fixedRect.x() + fixedRect.width())
            + result.size() + 2;

        auto hasConflict = [&](int index) {
            const QRect cur = horizontalRect(result.at(index));
            if (cur.intersects(fixedRect))
                return true;
            for (int j = 0; j < result.size(); ++j) {
                if (j == index || j == fixedIndex || !result.at(j).hasHorizontal)
                    continue;
                if (cur.intersects(horizontalRect(result.at(j))))
                    return true;
            }
            return false;
        };

        // 最近空闲列：保持本实例的行不动，同距离优先偏好方向（中心在目标左侧→左）
        auto findFreeX = [&](int selfIndex, bool preferredLeft) {
            const WidgetTypes::WidgetInstance &inst = result.at(selfIndex);
            const int cols = qBound(1, inst.cols, kColumns);
            const int rows = qBound(1, inst.rows, kHorizontalRows);
            const int y = inst.hGridY;
            for (int dx = 1; dx <= scanLimit; ++dx) {
                for (int dir = 0; dir < 2; ++dir) {
                    const bool left = dir == 0 ? preferredLeft : !preferredLeft;
                    const int candidateX = left ? inst.hGridX - dx : inst.hGridX + dx;
                    if (candidateX < 0)
                        continue;
                    const QRect candidate(candidateX, y, cols, rows);
                    if (candidate.intersects(fixedRect))
                        continue;
                    bool free = true;
                    for (int j = 0; j < result.size() && free; ++j) {
                        if (j == selfIndex || j == fixedIndex
                            || !result.at(j).hasHorizontal)
                            continue;
                        free = !candidate.intersects(horizontalRect(result.at(j)));
                    }
                    if (free)
                        return candidateX;
                }
            }
            return -1;
        };

        // 迭代松弛：所有冲突实例在同一轮同步找最近空闲列，直到无冲突
        const int maxPasses = 2 * result.size() + 1;
        for (int pass = 0; pass < maxPasses; ++pass) {
            bool changed = false;
            for (int i = 0; i < result.size(); ++i) {
                if (i == fixedIndex || !result.at(i).hasHorizontal
                    || !hasConflict(i))
                    continue;
                const bool preferredLeft =
                    horizontalRect(result.at(i)).center().x()
                        < fixedRect.center().x();
                const int newX = findFreeX(i, preferredLeft);
                if (newX >= 0 && newX != result.at(i).hGridX) {
                    result[i].hGridX = newX;
                    changed = true;
                }
            }
            if (!changed)
                return result;
        }

        // 兜底：仍冲突的实例依次排到当前最右列右侧（同一行放不下则回落到 0 行），
        // 保证无冲突、无越界
        int right = qMax(maxRight, fixedRect.x() + fixedRect.width());
        for (int pass = 0; pass < maxPasses; ++pass) {
            bool changed = false;
            for (int i = 0; i < result.size(); ++i) {
                if (i == fixedIndex || !result.at(i).hasHorizontal
                    || !hasConflict(i))
                    continue;
                result[i].hGridX = right;
                right += qBound(1, result.at(i).cols, kColumns);
                if (result.at(i).hGridY < 0
                    || result.at(i).hGridY
                        > kHorizontalRows
                            - qBound(1, result.at(i).rows, kHorizontalRows))
                    result[i].hGridY = 0;
                changed = true;
            }
            if (!changed)
                return result;
        }
        return result;
    }

    const QRect fixedRect(targetX, targetY,
                          qBound(1, fixedInst.cols, kColumns),
                          qMax(1, fixedInst.rows));

    int maxBottom = 0;
    for (const WidgetTypes::WidgetInstance &inst : result)
        maxBottom = qMax(maxBottom, inst.gridY + qMax(1, inst.rows));
    // 扫描上限覆盖现有内容与固定目标矩形：保证任何冲突实例都能在界内找到向下候选
    const int scanLimit = qMax(maxBottom, fixedRect.y() + fixedRect.height())
        + result.size() + 2;

    // 是否与固定目标或其它实例（不含固定实例自身）冲突
    auto hasConflict = [&](int index) {
        const QRect cur = instanceRect(result.at(index));
        if (cur.intersects(fixedRect))
            return true;
        for (int j = 0; j < result.size(); ++j) {
            if (j == index || j == fixedIndex)
                continue;
            if (cur.intersects(instanceRect(result.at(j))))
                return true;
        }
        return false;
    };

    // 最近空闲行：同距离优先偏好方向（中心在目标中心上方→上，否则→下）
    auto findFreeY = [&](int selfIndex, bool preferredUp) {
        const WidgetTypes::WidgetInstance &inst = result.at(selfIndex);
        const int rows = qMax(1, inst.rows);
        const int cols = qBound(1, inst.cols, kColumns);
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
                    free = !candidate.intersects(instanceRect(result.at(j)));
                }
                if (free)
                    return candidateY;
            }
        }
        return -1;
    };

    // 迭代松弛：所有冲突实例在同一轮同步找最近空闲行，直到无冲突
    const int maxPasses = 2 * result.size() + 1;
    for (int pass = 0; pass < maxPasses; ++pass) {
        bool changed = false;
        for (int i = 0; i < result.size(); ++i) {
            if (i == fixedIndex || !hasConflict(i))
                continue;
            const bool preferredUp =
                instanceRect(result.at(i)).center().y() < fixedRect.center().y();
            const int newY = findFreeY(i, preferredUp);
            if (newY >= 0 && newY != result.at(i).gridY) {
                result[i].gridY = newY;
                changed = true;
            }
        }
        if (!changed)
            return result;
    }

    // 兜底：仍冲突的实例依次堆到当前最底行下方（保证无冲突）
    int bottom = 0;
    for (const WidgetTypes::WidgetInstance &inst : result)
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

} // namespace WidgetGrid
