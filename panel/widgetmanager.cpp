// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "widgetmanager.h"

#include "debuglogger.h"
#include "widgetgrid.h"
#include "widgetpackage.h"
#include "widgetschema.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QJsonValue>
#include <QRect>
#include <QStandardPaths>
#include <QUuid>
#include <QUrl>
#include <QVariantMap>

#include <algorithm>

// 网格列数统一取自 WidgetGrid::kColumns
static const char kManifestFile[] = "manifest.json";
static const char kInstancesFile[] = "installed.json";
// installed.json schema 版本：v2 增加 horizontal 槽位，顶层 gridX/gridY 恒为纵向镜像
static constexpr int kInstancesSchemaVersion = 2;
static const char kWidgetsDirName[] = "widgets";
static const char kBuiltinPrefix[] = ":/widgets";

static bool writeJsonAtomically(const QString &path, const QJsonObject &object)
{
    const QFileInfo info(path);
    if (!info.dir().exists() && !QDir().mkpath(info.absolutePath()))
        return false;

    const QString tmpFile = path + QStringLiteral(".tmp");
    QFile f(tmpFile);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    f.write(QJsonDocument(object).toJson(QJsonDocument::Indented));
    f.close();

    if (QFile::exists(path) && !QFile::remove(path))
        return false;
    return QFile::rename(tmpFile, path);
}

WidgetManager::WidgetManager(QObject *parent)
    : QObject(parent)
{
}

void WidgetManager::init()
{
    if (DebugLogger::instance()->isEnabled())
    DebugLogger::instance()->log(DebugLogger::Level::Trace, QStringLiteral("widgetmanager"), "init() called");

    const QString base = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
    m_dataDir = base + "/org.deepin.ds.widgettoolbar";
    m_widgetsDir = m_dataDir + "/" + kWidgetsDirName;
    m_instancesFile = m_dataDir + "/" + kInstancesFile;

    QDir().mkpath(m_widgetsDir);

    scanWidgets();
    loadInstances();
    // 一次性规范化旧数据：越界/重叠位置修复，不做持续补位
    normalizeLayout();

    if (DebugLogger::instance()->isEnabled())
    DebugLogger::instance()->log(DebugLogger::Level::Debug, QStringLiteral("widgetmanager"), QString("初始化完成：%1 个内置组件，%2 个已安装实例")
                 .arg(m_widgets.size())
                 .arg(m_instances.count()));
}

QList<WidgetManager::WidgetInfo> WidgetManager::availableWidgets() const
{
    return m_widgets;
}

QList<WidgetManager::Instance> WidgetManager::instances() const
{
    return m_instances;
}

QStringList WidgetManager::widgetIds() const
{
    QStringList ids;
    for (const WidgetInfo &w : m_widgets)
        ids << w.id;
    return ids;
}

QStringList WidgetManager::instanceIds() const
{
    QStringList ids;
    for (const Instance &inst : m_instances)
        ids << inst.instanceId;
    return ids;
}

QString WidgetManager::displayName(const QString &widgetId) const
{
    const WidgetInfo *w = findWidget(widgetId);
    return w ? w->name : widgetId;
}

QString WidgetManager::iconName(const QString &widgetId) const
{
    const WidgetInfo *w = findWidget(widgetId);
    return w ? w->icon : QString();
}

int WidgetManager::defaultCols(const QString &widgetId) const
{
    const WidgetInfo *w = findWidget(widgetId);
    return w ? w->defaultSize.width() : 2;
}

int WidgetManager::defaultRows(const QString &widgetId) const
{
    const WidgetInfo *w = findWidget(widgetId);
    return w ? w->defaultSize.height() : 2;
}

bool WidgetManager::isBuiltin(const QString &widgetId) const
{
    const WidgetInfo *w = findWidget(widgetId);
    return w ? w->builtin : false;
}

bool WidgetManager::isInstalled(const QString &widgetId) const
{
    for (const Instance &inst : m_instances) {
        if (inst.widgetId == widgetId)
            return true;
    }
    return false;
}

QString WidgetManager::entryUrl(const QString &widgetId) const
{
    const WidgetInfo *w = findWidget(widgetId);
    if (!w)
        return QString();

    if (w->builtin)
        return QLatin1String("qrc:/widgets/") + w->id + "/" + w->entry;
    return QUrl::fromLocalFile(w->dir + "/" + w->entry).toString();
}

QString WidgetManager::instanceWidgetId(const QString &instanceId) const
{
    const Instance *inst = findInstance(instanceId);
    return inst ? inst->widgetId : QString();
}

int WidgetManager::instanceCols(const QString &instanceId) const
{
    const Instance *inst = findInstance(instanceId);
    return inst ? inst->cols : 2;
}

int WidgetManager::instanceRows(const QString &instanceId) const
{
    const Instance *inst = findInstance(instanceId);
    return inst ? inst->rows : 2;
}

int WidgetManager::instanceGridX(const QString &instanceId) const
{
    const Instance *inst = findInstance(instanceId);
    return inst ? inst->gridXFor(m_orientation) : -1;
}

int WidgetManager::instanceGridY(const QString &instanceId) const
{
    const Instance *inst = findInstance(instanceId);
    return inst ? inst->gridYFor(m_orientation) : -1;
}

bool WidgetManager::instanceHidden(const QString &instanceId) const
{
    const Instance *inst = findInstance(instanceId);
    if (!inst)
        return true;
    return m_orientation == WidgetTypes::PanelOrientation::Horizontal
        && !inst->hasHorizontal;
}

bool WidgetManager::canDrop(const QString &instanceId, int gridX, int gridY) const
{
    const Instance *inst = findInstance(instanceId);
    if (!inst)
        return false;

    if (gridX < 0 || gridY < 0)
        return false;

    // 横向严格四行、列数不限；纵向 4 列、行数不限
    if (m_orientation == WidgetTypes::PanelOrientation::Horizontal) {
        if (!inst->hasHorizontal)
            return false;
        return gridY + qBound(1, inst->rows, WidgetGrid::kHorizontalRows)
            <= WidgetGrid::kHorizontalRows;
    }
    return gridX + qBound(1, inst->cols, WidgetGrid::kColumns) <= WidgetGrid::kColumns;
}

bool WidgetManager::moveInstance(const QString &instanceId, int gridX, int gridY)
{
    Instance *inst = findInstance(instanceId);
    if (!inst || !canDrop(instanceId, gridX, gridY))
        return false;

    const QList<Instance> backup = m_instances;
    // 双向联动避让：计算避让布局后把拖拽实例落位到目标格
    QList<Instance> newLayout = WidgetGrid::computeAvoidance(
        m_instances, instanceId, gridX, gridY, m_orientation);
    for (Instance &entry : newLayout) {
        if (entry.instanceId == instanceId) {
            entry.setGridFor(m_orientation, gridX, gridY);
            break;
        }
    }
    m_instances = newLayout;
    if (!saveInstances()) {
        m_instances = backup;
        qWarning() << "moveInstance: failed to save, rolled back";
        return false;
    }

    Q_EMIT layoutChanged();
    return true;
}

QVariantList WidgetManager::previewMove(const QString &instanceId, int gridX, int gridY)
{
    if (!canDrop(instanceId, gridX, gridY))
        return QVariantList();

    // 纯计算：不改动 m_instances，返回避让后的完整布局供 QML 实时预览。
    // 坐标为当前方向的槽位，隐藏实例（横向 rows>4）原样返回、由 QML 跳过。
    const QList<Instance> layout = WidgetGrid::computeAvoidance(
        m_instances, instanceId, gridX, gridY, m_orientation);
    QVariantList result;
    result.reserve(layout.size());
    for (const Instance &inst : layout) {
        result.append(QVariantMap{
            {"instanceId", inst.instanceId},
            {"gridX", inst.gridXFor(m_orientation)},
            {"gridY", inst.gridYFor(m_orientation)},
            {"hidden", m_orientation == WidgetTypes::PanelOrientation::Horizontal
                           && !inst.hasHorizontal},
        });
    }
    return result;
}

void WidgetManager::autoArrangeAll()
{
    const QList<Instance> backup = m_instances;

    const bool horizontal = m_orientation == WidgetTypes::PanelOrientation::Horizontal;
    // 按当前视觉顺序（纵向先 y 后 x；横向先 x 后 y）压实，而不是按实例清单
    // 顺序：用户已手动摆整齐时，不会因为清单顺序与视觉顺序不一致而被无谓重排。
    QList<Instance> ordered = m_instances;
    std::stable_sort(ordered.begin(), ordered.end(), [horizontal](const Instance &a,
                                                                 const Instance &b) {
        if (horizontal) {
            if (a.hGridX != b.hGridX)
                return a.hGridX < b.hGridX;
            return a.hGridY < b.hGridY;
        }
        if (a.gridY != b.gridY)
            return a.gridY < b.gridY;
        return a.gridX < b.gridX;
    });

    QList<Instance> placed;
    QList<Instance> packed = m_instances;
    for (const Instance &inst : ordered) {
        // 横向隐藏实例（rows>4）不参与横向压实，保持隐藏
        if (horizontal && !inst.hasHorizontal)
            continue;
        Instance copy = inst;
        WidgetGrid::placeFirstFree(copy, placed, m_orientation);
        placed.append(copy);
        for (Instance &target : packed) {
            if (target.instanceId == copy.instanceId) {
                target.setGridFor(m_orientation, copy.gridXFor(m_orientation),
                                  copy.gridYFor(m_orientation));
                break;
            }
        }
    }

    // 已经按同样规则压实：不重写文件、不发布局信号，避免“明明整齐还重排”。
    if (WidgetGrid::layoutEquals(m_instances, packed, m_orientation))
        return;

    m_instances = packed;
    if (!saveInstances()) {
        m_instances = backup;
        qWarning() << "autoArrangeAll: failed to save, rolled back";
        return;
    }

    Q_EMIT layoutChanged();
}

QVariantList WidgetManager::supportedSizes(const QString &widgetId) const
{
    const WidgetInfo *w = findWidget(widgetId);
    if (!w)
        return QVariantList();

    QVariantList result;
    result.reserve(w->supportedSizes.size());
    for (const QSize &size : w->supportedSizes) {
        result.append(QVariantMap{
            {QStringLiteral("cols"), size.width()},
            {QStringLiteral("rows"), size.height()},
        });
    }
    return result;
}

bool WidgetManager::isSizeSupported(const QString &widgetId, int cols, int rows) const
{
    const WidgetInfo *w = findWidget(widgetId);
    if (!w)
        return false;
    return w->supportedSizes.contains(QSize(qBound(1, cols, WidgetGrid::kColumns), qMax(1, rows)));
}

bool WidgetManager::setInstanceSize(const QString &instanceId, int cols, int rows)
{
    Instance *inst = findInstance(instanceId);
    if (!inst || !findWidget(inst->widgetId))
        return false;
    if (!isSizeSupported(inst->widgetId, cols, rows))
        return false;

    cols = qBound(1, cols, WidgetGrid::kColumns);
    rows = qMax(1, rows);
    // 横向严格四行：横向模式下拒绝把实例改成放不下的尺寸（数据与提示由
    // 设置面板给出；此处守住状态机，避免产生"活动方向不可见"的实例）
    if (m_orientation == WidgetTypes::PanelOrientation::Horizontal
        && rows > WidgetGrid::kHorizontalRows) {
        return false;
    }
    if (inst->cols == cols && inst->rows == rows)
        return true;

    const QList<Instance> backup = m_instances;
    QList<Instance> newLayout = m_instances;

    int targetX = 0;
    int targetY = 0;
    if (m_orientation == WidgetTypes::PanelOrientation::Horizontal) {
        targetX = inst->hGridX < 0 ? 0 : qMax(0, inst->hGridX);
        targetY = inst->hGridY < 0
                      ? 0
                      : qMin(inst->hGridY, WidgetGrid::kHorizontalRows - rows);
    } else {
        targetX = inst->gridX < 0 ? 0 : qMin(inst->gridX, WidgetGrid::kColumns - cols);
        targetY = qMax(0, inst->gridY);
    }

    for (Instance &entry : newLayout) {
        if (entry.instanceId == instanceId) {
            entry.cols = cols;
            entry.rows = rows;
            break;
        }
    }

    // 以新的目标矩形做双向联动避让，保证扩大尺寸时不与其它实例重叠。
    newLayout = WidgetGrid::computeAvoidance(newLayout, instanceId, targetX, targetY,
                                             m_orientation);
    for (Instance &entry : newLayout) {
        if (entry.instanceId == instanceId) {
            entry.setGridFor(m_orientation, targetX, targetY);
            break;
        }
    }
    m_instances = newLayout;

    // 尺寸为横纵共享：另一个方向也要规范化，否则切回旧方向会越界/重叠。
    // 固定被改尺寸的实例，其余实例按该方向重新避让；不能只处理活动方向。
    {
        const WidgetTypes::PanelOrientation other =
            m_orientation == WidgetTypes::PanelOrientation::Horizontal
                ? WidgetTypes::PanelOrientation::Vertical
                : WidgetTypes::PanelOrientation::Horizontal;
        normalizeOrientation(other, false);
    }

    // 两个方向的布局都只在内存里改完后单次落盘；失败整体回滚，避免
    // “另一方向已落盘、活动方向回滚”的半新半旧状态。
    if (!saveInstances()) {
        m_instances = backup;
        qWarning() << "setInstanceSize: failed to save, rolled back";
        return false;
    }

    Q_EMIT instancesChanged();
    return true;
}

QVariantList WidgetManager::widgetSettingsSchema(const QString &widgetId) const
{
    const WidgetInfo *w = findWidget(widgetId);
    return w ? w->settingsSchema : QVariantList();
}

QVariantList WidgetManager::widgetActions(const QString &widgetId) const
{
    return m_widgetActions.value(widgetId);
}

bool WidgetManager::widgetRequiresNetwork(const QString &widgetId) const
{
    return m_widgetRequiresNetwork.value(widgetId, false);
}

bool WidgetManager::widgetRequiresLocation(const QString &widgetId) const
{
    return m_widgetRequiresLocation.value(widgetId, false);
}

QString WidgetManager::instanceConfigPath(const QString &instanceId) const
{
    const Instance *inst = findInstance(instanceId);
    if (!inst)
        return QString();
    return widgetDataDir(inst->widgetId) + QLatin1Char('/') + instanceId + QStringLiteral(".config.json");
}

QVariantMap WidgetManager::instanceConfig(const QString &instanceId) const
{
    const Instance *inst = findInstance(instanceId);
    if (!inst)
        return QVariantMap();
    const WidgetInfo *w = findWidget(inst->widgetId);
    if (!w)
        return QVariantMap();

    QVariantMap config = WidgetSchema::defaultConfig(w->settingsSchema);
    const QStringList allowedKeys = WidgetSchema::schemaKeys(w->settingsSchema);
    const QString path = instanceConfigPath(instanceId);
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return config;

    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return config;
    const QJsonObject stored = doc.object();
    for (auto it = stored.constBegin(); it != stored.constEnd(); ++it) {
        if (allowedKeys.contains(it.key()))
            config.insert(it.key(), it.value().toVariant());
    }
    return config;
}

bool WidgetManager::saveInstanceConfig(const QString &instanceId, const QVariantMap &values)
{
    const Instance *inst = findInstance(instanceId);
    if (!inst)
        return false;
    const WidgetInfo *w = findWidget(inst->widgetId);
    if (!w)
        return false;

    const QStringList allowedKeys = WidgetSchema::schemaKeys(w->settingsSchema);
    QVariantMap config = instanceConfig(instanceId);
    for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
        if (allowedKeys.contains(it.key()))
            config.insert(it.key(), it.value());
    }

    QJsonObject object;
    for (auto it = config.constBegin(); it != config.constEnd(); ++it)
        object.insert(it.key(), QJsonValue::fromVariant(it.value()));

    const QString path = instanceConfigPath(instanceId);
    if (!writeJsonAtomically(path, object)) {
        qWarning() << "saveInstanceConfig: failed to save" << path;
        return false;
    }

    Q_EMIT instanceConfigChanged(instanceId);
    return true;
}

QStringList WidgetManager::usedZones(const QString &excludingInstanceId) const
{
    QStringList zones;
    for (const Instance &inst : m_instances) {
        if (inst.instanceId == excludingInstanceId)
            continue;

        // 仅统计声明了 dials 配置的组件（当前为世界时间）
        const QVariantList schema = widgetSettingsSchema(inst.widgetId);
        bool hasDials = false;
        for (const QVariant &entry : schema) {
            if (entry.toMap().value(QStringLiteral("key")).toString()
                == QLatin1String("dials")) {
                hasDials = true;
                break;
            }
        }
        if (!hasDials)
            continue;

        const QVariantList dials =
            instanceConfig(inst.instanceId).value(QStringLiteral("dials")).toList();
        for (const QVariant &dial : dials) {
            const QString zone = dial.toMap().value(QStringLiteral("zone")).toString();
            if (!zone.isEmpty() && !zones.contains(zone))
                zones.append(zone);
        }
    }
    return zones;
}

bool WidgetManager::addWidget(const QString &widgetId)
{
    if (DebugLogger::instance()->isEnabled())
    DebugLogger::instance()->log(DebugLogger::Level::Debug, QStringLiteral("widgetmanager"), QString("addWidget(%1)").arg(widgetId));

    if (findWidget(widgetId) == nullptr) {
        DEBUG_WARNING(widgetmanager,  QString("unknown widget: %1").arg(widgetId));
        qWarning() << "addWidget: unknown widget" << widgetId;
        return false;
    }
    if (isInstalled(widgetId)) {
        DEBUG_WARNING(widgetmanager,  QString("already installed: %1").arg(widgetId));
        qWarning() << "addWidget: already installed" << widgetId;
        return false;
    }

    const WidgetInfo *w = findWidget(widgetId);
    Instance inst;
    inst.instanceId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    inst.widgetId = widgetId;
    inst.cols = w->defaultSize.width();
    inst.rows = w->defaultSize.height();

    // 横向严格四行：默认尺寸放不下的第三方组件拒绝添加（提示由 QML 给出），
    // 避免添加后立即在活动方向不可见。
    if (m_orientation == WidgetTypes::PanelOrientation::Horizontal
        && w->defaultSize.height() > WidgetGrid::kHorizontalRows) {
        DEBUG_WARNING(widgetmanager,  QString("widget too tall for horizontal mode: %1").arg(widgetId));
        qWarning() << "addWidget: widget too tall for horizontal mode" << widgetId;
        return false;
    }

    // 放入首个空闲格，不移动现有实例。两个方向分别分配槽位：位置可能随时
    // 切换（自动跟随任务栏），添加时就把两个方向的落点定好，切换零意外。
    WidgetGrid::placeFirstFree(inst, m_instances, WidgetTypes::PanelOrientation::Vertical);
    WidgetGrid::placeFirstFree(inst, m_instances, WidgetTypes::PanelOrientation::Horizontal);
    m_instances.append(inst);
    if (!saveInstances()) {
        m_instances.removeLast();
        DEBUG_WARNING(widgetmanager,  "failed to save instances after add");
        return false;
    }

    // 预创建实例数据目录（FileIO 沙箱内）
    QDir().mkpath(widgetDataDir(widgetId));

    if (DebugLogger::instance()->isEnabled())
    DebugLogger::instance()->log(DebugLogger::Level::Info, QStringLiteral("widgetmanager"), QString("added instance: %1 -> %2").arg(widgetId).arg(inst.instanceId));

    Q_EMIT instancesChanged();
    return true;
}

bool WidgetManager::removeInstance(const QString &instanceId)
{
    if (DebugLogger::instance()->isEnabled())
    DebugLogger::instance()->log(DebugLogger::Level::Debug, QStringLiteral("widgetmanager"), QString("removeInstance(%1)").arg(instanceId));

    for (int i = 0; i < m_instances.size(); ++i) {
        if (m_instances.at(i).instanceId == instanceId) {
            const Instance removed = m_instances.at(i);
            m_instances.removeAt(i);
            if (!saveInstances()) {
                // 保存失败：回滚内存状态
                m_instances.insert(i, removed);
                DEBUG_WARNING(widgetmanager,  "failed to save after removal, rolled back");
                qWarning() << "removeInstance: failed to save, rolled back";
                return false;
            }
            if (DebugLogger::instance()->isEnabled())
            DebugLogger::instance()->log(DebugLogger::Level::Info, QStringLiteral("widgetmanager"), QString("removed instance: %1").arg(removed.instanceId));
            Q_EMIT instancesChanged();
            return true;
        }
    }
    DEBUG_WARNING(widgetmanager,  QString("unknown instance: %1").arg(instanceId));
    qWarning() << "removeInstance: unknown instance" << instanceId;
    return false;
}

bool WidgetManager::uninstallWidget(const QString &widgetId)
{
    const WidgetInfo *w = findWidget(widgetId);
    if (!w)
        return false;
    if (w->builtin) {
        qWarning() << "uninstallWidget: builtin widget cannot be uninstalled" << widgetId;
        return false;
    }

    // 先移除该小组件的所有实例并保存；失败则回滚
    const QList<Instance> backup = m_instances;
    bool removed = false;
    for (int i = m_instances.size() - 1; i >= 0; --i) {
        if (m_instances.at(i).widgetId == widgetId) {
            m_instances.removeAt(i);
            removed = true;
        }
    }
    if (!saveInstances()) {
        m_instances = backup;
        qWarning() << "uninstallWidget: failed to save instances, rolled back";
        return false;
    }

    // 删除小组件目录；失败则恢复实例清单
    if (!WidgetPackage::removeWidgetDir(w->dir)) {
        m_instances = backup;
        saveInstances();
        return false;
    }

    scanWidgets();
    Q_EMIT widgetsChanged();
    if (removed)
        Q_EMIT instancesChanged();
    return true;
}

bool WidgetManager::installFromFile(const QString &packagePath)
{
    const WidgetPackage::InstallResult result = WidgetPackage::install(
        packagePath, m_widgetsDir,
        [this](const QString &widgetId) { return findWidget(widgetId) != nullptr; });
    if (!result.ok)
        return false;

    scanWidgets();
    Q_EMIT widgetsChanged();
    return true;
}

QString WidgetManager::widgetDataDir(const QString &widgetId) const
{
    return m_widgetsDir + "/" + widgetId + "/data";
}

QString WidgetManager::widgetsDataRoot() const
{
    return m_widgetsDir;
}

QString WidgetManager::widgetDir(const QString &widgetId) const
{
    const WidgetInfo *w = findWidget(widgetId);
    return w ? w->dir : QString();
}

void WidgetManager::scanWidgets()
{
    if (DebugLogger::instance()->isEnabled())
    DebugLogger::instance()->log(DebugLogger::Level::Debug, QStringLiteral("widgetmanager"), "scanWidgets() started");

    m_widgets.clear();
    m_widgetActions.clear();
    m_widgetRequiresNetwork.clear();
    m_widgetRequiresLocation.clear();
    int builtinCount = 0;
    int thirdPartyCount = 0;

    // 内置：qrc:/widgets/<id>/
    const QDir builtinRoot{QLatin1String(kBuiltinPrefix)};
    if (builtinRoot.exists()) {
        const QStringList builtinIds = builtinRoot.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &id : builtinIds) {
            const WidgetInfo info = readManifest(QLatin1String(kBuiltinPrefix) + "/" + id, true);
            if (info.isValid()) {
                m_widgets.append(info);
                builtinCount++;
            }
        }
    }

    // 第三方：~/.local/share/org.deepin.ds.widgettoolbar/widgets/<id>/
    const QDir thirdRoot(m_widgetsDir);
    if (thirdRoot.exists()) {
        const QStringList thirdIds = thirdRoot.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
        for (const QString &id : thirdIds) {
            const WidgetInfo info = readManifest(m_widgetsDir + "/" + id, false);
            if (info.isValid()) {
                m_widgets.append(info);
                thirdPartyCount++;
            }
        }
    }

    std::sort(m_widgets.begin(), m_widgets.end(), [](const WidgetInfo &a, const WidgetInfo &b) {
        if (a.builtin != b.builtin)
            return a.builtin;   // 内置在前
        return a.name < b.name;
    });

    if (DebugLogger::instance()->isEnabled())
    DebugLogger::instance()->log(DebugLogger::Level::Info, QStringLiteral("widgetmanager"), QString("scanWidgets() complete: %1 个内置，%2 个第三方").arg(builtinCount).arg(thirdPartyCount));
    // 逐项记 id@version：manifest 的 version 字段此前没有任何读取方，
    // 排障时"装的是哪个版本的组件"只能去翻文件，这里顺手带上。
    if (DebugLogger::instance()->isEnabled()) {
        QStringList summary;
        for (int i = 0; i < m_widgets.size(); ++i) {
            const WidgetInfo &w = m_widgets.at(i);
            summary.append(w.id + QLatin1Char('@')
                           + (w.version.isEmpty() ? QStringLiteral("-") : w.version));
        }
        if (DebugLogger::instance()->isEnabled()) {
            DebugLogger::instance()->log(DebugLogger::Level::Debug, QStringLiteral("widgetmanager"),
                                         QStringLiteral("installed widgets: ") + summary.join(QStringLiteral(", ")));
        }
    }
}

WidgetManager::WidgetInfo WidgetManager::readManifest(const QString &dir, bool builtin)
{
    WidgetInfo info;
    QFile f(dir + "/" + kManifestFile);
    if (!f.open(QIODevice::ReadOnly))
        return info;

    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    if (!doc.isObject())
        return info;
    const QJsonObject obj = doc.object();

    info.id = obj.value("id").toString();
    info.name = obj.value("name").toString();
    info.icon = obj.value("icon").toString();
    info.description = obj.value("description").toString();
    info.version = obj.value("version").toString();
    info.apiVersion = obj.value("apiVersion").toString();
    info.author = obj.value("author").toString();
    info.runtime = obj.value("runtime").toString("qml");
    info.entry = obj.value("entry").toString();
    info.builtin = builtin;
    info.dir = dir;

    // 校验：apiVersion 兼容。宿主实现 1.0~kWidgetApiMinor，主版本必须为 1；
    // 声明次版本高于宿主时照常加载（同 Qt 插件惯例：缺的是宿主尚不提供的能力，
    // 组件自身应有降级分支），但给出明确告警，便于定位"某组件功能不全"。
    if (!info.apiVersion.startsWith(QLatin1String("1."))) {
        qWarning() << "readManifest: unsupported apiVersion" << info.apiVersion << "for" << info.id;
        return WidgetInfo();
    }
    bool minorOk = false;
    const int declaredMinor = QStringView(info.apiVersion).mid(2).toInt(&minorOk);
    if (minorOk && declaredMinor > WidgetTypes::kApiMinorVersion) {
        qWarning() << "readManifest: widget" << info.id << "declares apiVersion"
                   << info.apiVersion << "newer than the host implements (1."
                   << QString::number(WidgetTypes::kApiMinorVersion)
                   << "); loading anyway, features may be missing";
    }
    // 校验：entry 不能是绝对路径或含 .. 逃逸
    if (info.entry.isEmpty() || info.entry.startsWith('/') || info.entry.contains("..")) {
        qWarning() << "readManifest: unsafe entry" << info.entry << "for" << info.id;
        return WidgetInfo();
    }
    // 校验：entry 文件存在
    if (!QFile::exists(dir + "/" + info.entry)) {
        qWarning() << "readManifest: entry not found" << dir << info.entry;
        return WidgetInfo();
    }

    const QJsonObject sizeObj = obj.value("defaultSize").toObject();
    // 钳制尺寸范围：cols ∈ [1,4]，rows ≥ 1
    info.defaultSize = QSize(qBound(1, sizeObj.value("cols").toInt(2), WidgetGrid::kColumns),
                             qMax(1, sizeObj.value("rows").toInt(2)));

    // 可选尺寸列表：旧 manifest 未声明时只允许默认尺寸。
    const QJsonArray sizes = obj.value("sizes").toArray();
    for (const QJsonValue &value : sizes) {
        if (!value.isObject())
            continue;
        const QJsonObject entry = value.toObject();
        const int cols = entry.value("cols").toInt(0);
        const int rows = entry.value("rows").toInt(0);
        if (cols < 1 || cols > WidgetGrid::kColumns || rows < 1)
            continue;
        const QSize candidate(cols, rows);
        if (!info.supportedSizes.contains(candidate)) {
            info.supportedSizes.append(candidate);
        }
    }
    if (!info.supportedSizes.contains(info.defaultSize))
        info.supportedSizes.prepend(info.defaultSize);

    // 传入小组件目录：enum 设置项的 optionsFile（如天气地区列表）相对它加载，
    // 与 WidgetHost.settingOption 共用同一份解析结果。
    info.settingsSchema = WidgetSchema::parseSettingsSchema(obj.value("settings").toArray(),
                                                          info.dir);

    // 声明式右键动作：[{ "id": "...", "label": "...", "label[zh_CN]": "..." }]。
    // 与 settings 的 label 走同一套本地化候选（label[完整 locale] →
    // label[语言] → label）；id 或 label 缺失的非法项直接丢弃。
    QVariantList actions;
    const QJsonArray actionEntries = obj.value("actions").toArray();
    for (const QJsonValue &value : actionEntries) {
        if (!value.isObject())
            continue;
        const QJsonObject actionObj = value.toObject();
        const QString actionId = actionObj.value("id").toString();
        const QString label = WidgetSchema::localizedValue(actionObj, QStringLiteral("label"));
        if (actionId.isEmpty() || label.isEmpty())
            continue;
        actions.append(QVariantMap{
            {QStringLiteral("id"), actionId},
            {QStringLiteral("label"), label},
        });
    }
    m_widgetActions.insert(info.id, actions);

    // 网络同意门控声明：requiresNetwork 仅接受 JSON bool（spec 约定非 bool 值
    // 如字符串 "true"、数字 1 一律按 false 处理，防止第三方随手写值绕过门控）
    const QJsonValue networkFlag = obj.value("requiresNetwork");
    m_widgetRequiresNetwork.insert(info.id, networkFlag.isBool() && networkFlag.toBool());

    // 位置授权门控声明：与 requiresNetwork 同一套"非 bool 视作 false"规则，
    // 避免第三方用字符串 "true" 之类绕过用户尚未同意的位置授权。
    const QJsonValue locationFlag = obj.value("requiresLocation");
    m_widgetRequiresLocation.insert(info.id, locationFlag.isBool() && locationFlag.toBool());

    // 多语言名称：name[zh_CN] / name[en] 等；无本地化命中时回退 name。
    const QString localizedName = WidgetSchema::localizedValue(obj, QStringLiteral("name"));
    if (!localizedName.isEmpty())
        info.name = localizedName;

    if (info.name.isEmpty())
        info.name = info.id;

    return info;
}

bool WidgetManager::loadInstances()
{
    m_instances.clear();
    m_loadedSchemaVersion = kInstancesSchemaVersion;   // 首次运行按最新版处理
    QFile f(m_instancesFile);
    if (!f.exists())
        return true;   // 首次运行，无清单
    if (!f.open(QIODevice::ReadOnly))
        return false;

    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
    const QJsonObject root = doc.object();
    // 缺省 version 视为 v1（旧构建从未写过 version 之外的字段，但保守处理）
    m_loadedSchemaVersion = root.contains("version") ? root.value("version").toInt(1) : 1;
    const QJsonArray arr = root.value("instances").toArray();
    for (const QJsonValue &v : arr) {
        if (v.isObject()) {
            const Instance inst = instanceFromJson(v.toObject());
            if (!inst.instanceId.isEmpty() && findWidget(inst.widgetId))
                m_instances.append(inst);
        }
    }
    return true;
}

bool WidgetManager::saveInstances() const
{
    QJsonArray arr;
    for (const Instance &inst : m_instances)
        arr.append(instanceToJson(inst));

    QJsonObject root;
    // schema v2：顶层 gridX/gridY 恒为纵向槽位（旧构建的降级镜像），
    // 横向槽位另存 horizontal 对象；旧构建忽略未知字段、仍读纵向布局。
    root.insert("version", kInstancesSchemaVersion);
    root.insert("instances", arr);

    // 原子写：先写临时文件再 rename，避免崩溃损坏清单
    const QString tmpFile = m_instancesFile + ".tmp";
    QFile f(tmpFile);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    f.close();

    if (QFile::exists(m_instancesFile) && !QFile::remove(m_instancesFile))
        return false;
    return QFile::rename(tmpFile, m_instancesFile);
}

void WidgetManager::setOrientation(WidgetTypes::PanelOrientation orientation)
{
    if (m_orientation == orientation)
        return;
    m_orientation = orientation;
    // 切换方向时对目标方向完整规范化：尺寸是横纵共享的，另一方向可能因
    // 尺寸变化而越界/重叠；这里修完再发信号，QML 拿到的一定是合法布局。
    normalizeOrientation(orientation);
    Q_EMIT layoutChanged();
}

void WidgetManager::normalizeLayout()
{
    const QList<Instance> before = m_instances;
    normalizeVertical();
    normalizeHorizontal();

    // 启动迁移/修复落盘：布局被修正，或旧 schema（version<2）需要升级时写回。
    // 只读兼容旧清单不够 —— 旧构建写回时会丢掉横向槽位，必须尽早升级到 v2。
    // 写入失败仅告警、不阻断启动（内存布局仍可用，下次启动会重试）。
    const bool layoutChanged
        = !WidgetGrid::layoutEquals(before, m_instances, WidgetTypes::PanelOrientation::Vertical)
        || !WidgetGrid::layoutEquals(before, m_instances, WidgetTypes::PanelOrientation::Horizontal);
    if ((layoutChanged || m_loadedSchemaVersion < kInstancesSchemaVersion)
        && !saveInstances()) {
        qWarning() << "normalizeLayout: failed to persist migrated/repared layout";
    } else {
        m_loadedSchemaVersion = kInstancesSchemaVersion;
    }
}

void WidgetManager::normalizeOrientation(WidgetTypes::PanelOrientation orientation, bool persist)
{
    const QList<Instance> before = m_instances;
    if (orientation == WidgetTypes::PanelOrientation::Horizontal)
        normalizeHorizontal();
    else
        normalizeVertical();
    if (persist && !WidgetGrid::layoutEquals(before, m_instances, orientation)
        && !saveInstances()) {
        qWarning() << "normalizeOrientation: failed to save normalized layout";
    }
}

void WidgetManager::normalizeVertical()
{
    // 兼容旧清单或 manifest 变更：不支持的尺寸回退到组件默认尺寸（两方向共享）。
    for (Instance &inst : m_instances) {
        if (const WidgetInfo *w = findWidget(inst.widgetId)) {
            if (!w->supportedSizes.contains(QSize(qBound(1, inst.cols, WidgetGrid::kColumns),
                                                 qMax(1, inst.rows)))) {
                inst.cols = w->defaultSize.width();
                inst.rows = w->defaultSize.height();
            }
        }
    }
    m_instances = WidgetGrid::normalize(m_instances,
                                        WidgetTypes::PanelOrientation::Vertical);
}

void WidgetManager::normalizeHorizontal()
{
    // 尺寸兜底与纵向共用同一份 cols/rows；横向 rows>4 的实例由 normalize 隐藏。
    for (Instance &inst : m_instances) {
        if (const WidgetInfo *w = findWidget(inst.widgetId)) {
            if (!w->supportedSizes.contains(QSize(qBound(1, inst.cols, WidgetGrid::kColumns),
                                                 qMax(1, inst.rows)))) {
                inst.cols = w->defaultSize.width();
                inst.rows = w->defaultSize.height();
            }
        }
    }
    m_instances = WidgetGrid::normalize(m_instances,
                                        WidgetTypes::PanelOrientation::Horizontal);
}

WidgetManager::Instance WidgetManager::instanceFromJson(const QJsonObject &obj)
{
    return WidgetTypes::instanceFromJson(obj);
}

QJsonObject WidgetManager::instanceToJson(const Instance &inst)
{
    return WidgetTypes::instanceToJson(inst);
}

const WidgetManager::WidgetInfo *WidgetManager::findWidget(const QString &widgetId) const
{
    for (const WidgetInfo &w : m_widgets) {
        if (w.id == widgetId)
            return &w;
    }
    return nullptr;
}

WidgetManager::WidgetInfo *WidgetManager::findWidget(const QString &widgetId)
{
    for (WidgetInfo &w : m_widgets) {
        if (w.id == widgetId)
            return &w;
    }
    return nullptr;
}

const WidgetManager::Instance *WidgetManager::findInstance(const QString &instanceId) const
{
    for (const Instance &inst : m_instances) {
        if (inst.instanceId == instanceId)
            return &inst;
    }
    return nullptr;
}

WidgetManager::Instance *WidgetManager::findInstance(const QString &instanceId)
{
    for (Instance &inst : m_instances) {
        if (inst.instanceId == instanceId)
            return &inst;
    }
    return nullptr;
}
