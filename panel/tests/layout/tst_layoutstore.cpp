// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// WidgetManager 级独立回归测试：在隔离的 XDG_DATA_HOME 下写第三方小组件
// manifest 与 installed.json，验证 v1 迁移、v2 往返、legacy 镜像降级、
// 横向添加/尺寸共享/每方向槽位独立与启动持久化。
//
// 容器内没有 dde-shell / DConfig 会话：auto 跟随任务的实机用例用 QSKIP
// 明确说明，纯映射由 tst_layout 覆盖。
//
// 带 contractStartup*/contractMigration* 前缀的用例按设计契约 §3.3 / T-MIG-1/2
// 写成期望值；当前实现不满足（启动规范化不落盘、迁移顺序非视觉序、部分 v2
// 抢占已有横向槽位），保持红色作为生产缺陷证据。

#include "widgetgrid.h"
#include "widgetmanager.h"
#include "widgettypes.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMap>
#include <QPoint>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QtTest>

namespace {

using WidgetTypes::PanelOrientation;

QJsonObject instanceJson(const QString &instanceId, const QString &widgetId, int gridX,
                         int gridY, int cols, int rows, int hGridX = -1, int hGridY = -1)
{
    QJsonObject obj;
    obj.insert(QStringLiteral("instanceId"), instanceId);
    obj.insert(QStringLiteral("widgetId"), widgetId);
    obj.insert(QStringLiteral("gridX"), gridX);
    obj.insert(QStringLiteral("gridY"), gridY);
    obj.insert(QStringLiteral("cols"), cols);
    obj.insert(QStringLiteral("rows"), rows);
    if (hGridX >= 0 && hGridY >= 0) {
        QJsonObject horizontal;
        horizontal.insert(QStringLiteral("gridX"), hGridX);
        horizontal.insert(QStringLiteral("gridY"), hGridY);
        obj.insert(QStringLiteral("horizontal"), horizontal);
    }
    return obj;
}

QMap<QString, QPoint> seatMap(const QList<WidgetManager::Instance> &instances,
                              PanelOrientation orientation)
{
    QMap<QString, QPoint> map;
    for (const WidgetManager::Instance &inst : instances)
        map.insert(inst.instanceId,
                   QPoint(inst.gridXFor(orientation), inst.gridYFor(orientation)));
    return map;
}

QString seatText(const QList<WidgetManager::Instance> &instances,
                 PanelOrientation orientation)
{
    QStringList parts;
    for (const WidgetManager::Instance &inst : instances) {
        parts << QStringLiteral("%1=(%2,%3)")
                     .arg(inst.instanceId)
                     .arg(inst.gridXFor(orientation))
                     .arg(inst.gridYFor(orientation));
    }
    return parts.join(QLatin1String(", "));
}

bool anyOverlap(const QList<WidgetManager::Instance> &instances,
                PanelOrientation orientation)
{
    for (int i = 0; i < instances.size(); ++i) {
        if (orientation == PanelOrientation::Horizontal && !instances.at(i).hasHorizontal)
            continue;
        const QRect a = WidgetGrid::instanceRect(instances.at(i), orientation);
        for (int j = i + 1; j < instances.size(); ++j) {
            if (orientation == PanelOrientation::Horizontal
                && !instances.at(j).hasHorizontal)
                continue;
            if (a.intersects(WidgetGrid::instanceRect(instances.at(j), orientation)))
                return true;
        }
    }
    return false;
}

const WidgetManager::Instance *findInstance(const QList<WidgetManager::Instance> &instances,
                                            const QString &id)
{
    for (const WidgetManager::Instance &inst : instances) {
        if (inst.instanceId == id)
            return &inst;
    }
    return nullptr;
}

QString idForWidget(const WidgetManager &manager, const QString &widgetId)
{
    for (const WidgetManager::Instance &inst : manager.instances()) {
        if (inst.widgetId == widgetId)
            return inst.instanceId;
    }
    return {};
}

QJsonObject objectById(const QJsonArray &array, const QString &id)
{
    for (const QJsonValue &value : array) {
        const QJsonObject obj = value.toObject();
        if (obj.value(QStringLiteral("instanceId")).toString() == id)
            return obj;
    }
    return {};
}

} // namespace

class TestLayoutStore : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void init();
    void cleanup();

    // ---- 启动迁移/修复持久化（契约 T-MIG-1；当前实现不落盘 → 红） ----
    void contractStartupMigrationIsPersisted();
    void contractStartupRepairIsPersisted();

    // ---- 迁移顺序与部分 v2（契约 §3.3 / T-MIG-2；当前实现不满足 → 红） ----
    void contractMigrationUsesVisualOrder();
    void contractMigrationKeepsExistingHorizontalSlot();

    // ---- v2 往返 / 镜像 / 每方向独立（应全绿） ----
    void v2RoundTripAndLegacyMirror();
    void perDirectionSlotsIndependent();
    void legacyDowngradeKeepsVertical();
    void horizontalAddColumnMajor();
    void horizontalAddRejectsRowsOverFour();
    void sharedSizeResizeAcrossDirections();
    void canDropBoundaries();

    // ---- 实机依赖：容器内跳过 ----
    void liveAutoFollowRequiresDdeShellSession();

private:
    bool writeWidget(const QString &id, int defaultCols, int defaultRows,
                     const QList<QSize> &sizes = {});
    bool writeInstalled(int version, const QJsonArray &instances);
    QJsonObject readInstalled() const;

    QTemporaryDir m_tmp;
    QString m_base;
    QString m_dataDir;
    QString m_widgetsDir;
    QString m_installedFile;
};

void TestLayoutStore::initTestCase()
{
    QVERIFY2(m_tmp.isValid(), "无法创建临时目录");
    m_base = m_tmp.path();
    qputenv("XDG_DATA_HOME", QFile::encodeName(m_base + QStringLiteral("/data")));
    qputenv("XDG_CACHE_HOME", QFile::encodeName(m_base + QStringLiteral("/cache")));
    qputenv("XDG_CONFIG_HOME", QFile::encodeName(m_base + QStringLiteral("/config")));
    qputenv("HOME", QFile::encodeName(m_base + QStringLiteral("/home")));
    QVERIFY(QDir().mkpath(m_base + QStringLiteral("/data")));
    QVERIFY(QDir().mkpath(m_base + QStringLiteral("/cache")));
    QVERIFY(QDir().mkpath(m_base + QStringLiteral("/config")));
    QVERIFY(QDir().mkpath(m_base + QStringLiteral("/home")));

    // 与 WidgetManager::init() 的路径推导保持一致：
    // QStandardPaths::GenericDataLocation + "/org.deepin.ds.widgettoolbar"
    m_dataDir = m_base + QStringLiteral("/data/org.deepin.ds.widgettoolbar");
    m_widgetsDir = m_dataDir + QStringLiteral("/widgets");
    m_installedFile = m_dataDir + QStringLiteral("/installed.json");
}

void TestLayoutStore::init()
{
    // 每个用例从空数据目录开始；路径固定在临时目录内，先自检再删除。
    QVERIFY2(m_dataDir.startsWith(m_base + QStringLiteral("/data/")),
             "数据目录必须位于临时目录内");
    if (QDir(m_dataDir).exists())
        QVERIFY2(QDir(m_dataDir).removeRecursively(), "清理测试数据目录失败");
    QVERIFY(QDir().mkpath(m_widgetsDir));
}

void TestLayoutStore::cleanup()
{
    // 临时目录由 QTemporaryDir 统一回收；此处只确认没有写入临时目录之外。
}

bool TestLayoutStore::writeWidget(const QString &id, int defaultCols, int defaultRows,
                                  const QList<QSize> &sizes)
{
    const QString dir = m_widgetsDir + QLatin1Char('/') + id;
    if (!QDir().mkpath(dir))
        return false;

    QJsonObject defaultSize;
    defaultSize.insert(QStringLiteral("cols"), defaultCols);
    defaultSize.insert(QStringLiteral("rows"), defaultRows);

    QJsonArray sizeArray;
    for (const QSize &size : sizes) {
        QJsonObject obj;
        obj.insert(QStringLiteral("cols"), size.width());
        obj.insert(QStringLiteral("rows"), size.height());
        sizeArray.append(obj);
    }

    QJsonObject manifest;
    manifest.insert(QStringLiteral("id"), id);
    manifest.insert(QStringLiteral("name"), id);
    manifest.insert(QStringLiteral("version"), QStringLiteral("1.0.0"));
    manifest.insert(QStringLiteral("apiVersion"), QStringLiteral("1.13"));
    manifest.insert(QStringLiteral("runtime"), QStringLiteral("qml"));
    manifest.insert(QStringLiteral("entry"), QStringLiteral("main.qml"));
    manifest.insert(QStringLiteral("defaultSize"), defaultSize);
    manifest.insert(QStringLiteral("sizes"), sizeArray);

    QFile manifestFile(dir + QStringLiteral("/manifest.json"));
    if (!manifestFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    manifestFile.write(QJsonDocument(manifest).toJson(QJsonDocument::Compact));
    manifestFile.close();

    QFile entryFile(dir + QStringLiteral("/main.qml"));
    if (!entryFile.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    entryFile.write("import QtQuick\nItem {}\n");
    return true;
}

bool TestLayoutStore::writeInstalled(int version, const QJsonArray &instances)
{
    QJsonObject root;
    root.insert(QStringLiteral("version"), version);
    root.insert(QStringLiteral("instances"), instances);

    QFile file(m_installedFile);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    file.write(QJsonDocument(root).toJson(QJsonDocument::Compact));
    return true;
}

QJsonObject TestLayoutStore::readInstalled() const
{
    QFile file(m_installedFile);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

// ===========================================================================
// 启动迁移/修复持久化（契约 T-MIG-1）
// ===========================================================================

void TestLayoutStore::contractStartupMigrationIsPersisted()
{
    QVERIFY(writeWidget(QStringLiteral("test.a"), 2, 2,
                        {QSize(1, 1), QSize(2, 2)}));
    QVERIFY(writeInstalled(1, QJsonArray{instanceJson(QStringLiteral("a"),
                                                      QStringLiteral("test.a"), 0, 0, 2,
                                                      2)}));

    WidgetManager manager;
    manager.init();

    // 内存里的迁移已发生（normalizeLayout 分配了横向槽位）
    QCOMPARE(manager.instances().size(), 1);
    QVERIFY(manager.instances().first().hasHorizontal);
    QCOMPARE(manager.instances().first().hGridX, 0);
    QCOMPARE(manager.instances().first().hGridY, 0);

    // 契约 T-MIG-1：迁移应"一次保存、version=2"；当前实现 init 只改内存。
    const QJsonObject root = readInstalled();
    const int version = root.value(QStringLiteral("version")).toInt();
    const QJsonArray instances = root.value(QStringLiteral("instances")).toArray();
    const bool horizontalWritten =
        instances.size() == 1 && instances.first().toObject().contains(
                                     QStringLiteral("horizontal"));
    QVERIFY2(version == 2 && horizontalWritten,
             qPrintable(QStringLiteral(
                            "契约 T-MIG-1 不满足：init() 迁移后 installed.json 仍是 "
                            "version=%1，首实例含 horizontal=%2（内存中 hasHorizontal=%3）。"
                            "旧实现 normalizeLayout 会在 layoutEquals 变化后 saveInstances。")
                            .arg(version)
                            .arg(horizontalWritten ? QStringLiteral("true")
                                                   : QStringLiteral("false"))
                            .arg(manager.instances().first().hasHorizontal ? QStringLiteral("true")
                                                                          : QStringLiteral("false"))));
}

void TestLayoutStore::contractStartupRepairIsPersisted()
{
    QVERIFY(writeWidget(QStringLiteral("test.a"), 2, 2,
                        {QSize(1, 1), QSize(2, 2)}));
    // 越界旧数据：gridX=3 + cols=2 超过 4 列，启动时必须修复
    QVERIFY(writeInstalled(1, QJsonArray{instanceJson(QStringLiteral("a"),
                                                      QStringLiteral("test.a"), 3, 0, 2,
                                                      2)}));

    WidgetManager manager;
    manager.init();

    // 内存中的越界修复已发生
    QCOMPARE(manager.instances().size(), 1);
    QCOMPARE(manager.instances().first().gridX, 0);
    QCOMPARE(manager.instances().first().gridY, 0);

    // 修复结果应持久化（否则下次启动重复修复，且旧版仍读坏数据）
    const QJsonObject root = readInstalled();
    const QJsonArray instances = root.value(QStringLiteral("instances")).toArray();
    const QJsonObject fileInst = instances.isEmpty() ? QJsonObject()
                                                     : instances.first().toObject();
    const int fileGridX = fileInst.value(QStringLiteral("gridX")).toInt(-1);
    const int version = root.value(QStringLiteral("version")).toInt();
    QVERIFY2(fileGridX == 0 && version == 2,
             qPrintable(QStringLiteral(
                            "启动修复未落盘：内存 gridX=0，但文件 gridX=%1、version=%2")
                            .arg(fileGridX)
                            .arg(version)));
}

// ===========================================================================
// 迁移顺序 / 部分 v2（契约 §3.3 / T-MIG-2）
// ===========================================================================

void TestLayoutStore::contractMigrationUsesVisualOrder()
{
    const QStringList ids{QStringLiteral("test.c"), QStringLiteral("test.a"),
                          QStringLiteral("test.b"), QStringLiteral("test.d")};
    for (const QString &id : ids)
        QVERIFY(writeWidget(id, 1, 1, {QSize(1, 1)}));

    // 文件写入顺序与视觉序不同：c(0,0) a(2,1) b(0,1) d(3,0)
    QVERIFY(writeInstalled(1, QJsonArray{
        instanceJson(QStringLiteral("c"), QStringLiteral("test.c"), 0, 0, 1, 1),
        instanceJson(QStringLiteral("a"), QStringLiteral("test.a"), 2, 1, 1, 1),
        instanceJson(QStringLiteral("b"), QStringLiteral("test.b"), 0, 1, 1, 1),
        instanceJson(QStringLiteral("d"), QStringLiteral("test.d"), 3, 0, 1, 1)}));

    WidgetManager manager;
    manager.init();
    const QMap<QString, QPoint> actual =
        seatMap(manager.instances(), PanelOrientation::Horizontal);

    // 契约 §3.3：按 (gridY, gridX, instanceId) 视觉序依次放置
    const QMap<QString, QPoint> expected{
        {QStringLiteral("c"), QPoint(0, 0)}, {QStringLiteral("d"), QPoint(0, 1)},
        {QStringLiteral("b"), QPoint(0, 2)}, {QStringLiteral("a"), QPoint(0, 3)}};
    QVERIFY2(actual == expected,
             qPrintable(QStringLiteral("契约 §3.3 视觉序迁移不满足；实际=%1；期望="
                                       "c=(0,0), d=(0,1), b=(0,2), a=(0,3)")
                            .arg(seatText(manager.instances(),
                                          PanelOrientation::Horizontal))));
}

void TestLayoutStore::contractMigrationKeepsExistingHorizontalSlot()
{
    QVERIFY(writeWidget(QStringLiteral("test.a"), 2, 2,
                        {QSize(1, 1), QSize(2, 2)}));
    // 部分 v2：b 缺 horizontal 且在文件里靠前；a 已有横向槽位 (0,0)
    QVERIFY(writeInstalled(2, QJsonArray{
        instanceJson(QStringLiteral("b"), QStringLiteral("test.a"), 0, 0, 2, 2),
        instanceJson(QStringLiteral("a"), QStringLiteral("test.a"), 2, 0, 2, 2, 0, 0)}));

    WidgetManager manager;
    manager.init();
    const QMap<QString, QPoint> actual =
        seatMap(manager.instances(), PanelOrientation::Horizontal);

    // 契约 T-MIG-2：只补缺失、已有着保持；b 应放到 a 之后 (0,2)
    QVERIFY2(actual.value(QStringLiteral("a")) == QPoint(0, 0)
                 && actual.value(QStringLiteral("b")) == QPoint(0, 2),
             qPrintable(QStringLiteral("契约 T-MIG-2 不满足：已有槽位被挤走；实际=%1；"
                                       "期望 a=(0,0), b=(0,2)")
                            .arg(seatText(manager.instances(),
                                          PanelOrientation::Horizontal))));
}

// ===========================================================================
// v2 往返 / 镜像 / 每方向独立
// ===========================================================================

void TestLayoutStore::v2RoundTripAndLegacyMirror()
{
    QVERIFY(writeWidget(QStringLiteral("test.a"), 2, 2,
                        {QSize(1, 1), QSize(2, 2)}));
    QVERIFY(writeWidget(QStringLiteral("test.w"), 4, 1, {QSize(4, 1)}));
    QVERIFY(writeInstalled(2, QJsonArray{
        instanceJson(QStringLiteral("a"), QStringLiteral("test.a"), 0, 0, 2, 2, 1, 0),
        instanceJson(QStringLiteral("w"), QStringLiteral("test.w"), 0, 2, 4, 1, 0, 2)}));

    WidgetManager manager;
    manager.init();
    QCOMPARE(manager.orientation(), PanelOrientation::Vertical);
    QCOMPARE(manager.instanceGridX(QStringLiteral("a")), 0);
    QCOMPARE(manager.instanceGridY(QStringLiteral("w")), 2);

    manager.setOrientation(PanelOrientation::Horizontal);
    QCOMPARE(manager.instanceGridX(QStringLiteral("a")), 1);
    QCOMPARE(manager.instanceGridY(QStringLiteral("a")), 0);
    QCOMPARE(manager.instanceGridX(QStringLiteral("w")), 0);
    QCOMPARE(manager.instanceGridY(QStringLiteral("w")), 2);

    // 横向拖动只改 horizontal，顶层纵向镜像不变（M2）
    QVERIFY(manager.moveInstance(QStringLiteral("a"), 3, 0));
    QJsonObject root = readInstalled();
    QCOMPARE(root.value(QStringLiteral("version")).toInt(), 2);
    QJsonArray instances = root.value(QStringLiteral("instances")).toArray();
    QJsonObject fileA = objectById(instances, QStringLiteral("a"));
    QJsonObject fileW = objectById(instances, QStringLiteral("w"));
    QCOMPARE(fileA.value(QStringLiteral("gridX")).toInt(), 0); // 纵向镜像
    QCOMPARE(fileA.value(QStringLiteral("gridY")).toInt(), 0);
    QCOMPARE(fileA.value(QStringLiteral("horizontal")).toObject()
                 .value(QStringLiteral("gridX")).toInt(), 3);
    QCOMPARE(fileW.value(QStringLiteral("gridX")).toInt(), 0);
    QCOMPARE(fileW.value(QStringLiteral("gridY")).toInt(), 2);

    // 纵向拖动：横向槽位保持不变
    manager.setOrientation(PanelOrientation::Vertical);
    QVERIFY(manager.moveInstance(QStringLiteral("a"), 2, 2));
    root = readInstalled();
    instances = root.value(QStringLiteral("instances")).toArray();
    fileA = objectById(instances, QStringLiteral("a"));
    fileW = objectById(instances, QStringLiteral("w"));
    QCOMPARE(fileA.value(QStringLiteral("gridX")).toInt(), 2);
    QCOMPARE(fileA.value(QStringLiteral("gridY")).toInt(), 2);
    QCOMPARE(fileA.value(QStringLiteral("horizontal")).toObject()
                 .value(QStringLiteral("gridX")).toInt(), 3);
    QCOMPARE(fileA.value(QStringLiteral("horizontal")).toObject()
                 .value(QStringLiteral("gridY")).toInt(), 0);
    // 纵向落位触发头等避让：w 被推到上一行
    QCOMPARE(fileW.value(QStringLiteral("gridX")).toInt(), 0);
    QCOMPARE(fileW.value(QStringLiteral("gridY")).toInt(), 1);
    QCOMPARE(fileW.value(QStringLiteral("horizontal")).toObject()
                 .value(QStringLiteral("gridY")).toInt(), 2);

    // 重新加载：两个方向都保持且无重叠
    WidgetManager reloaded;
    reloaded.init();
    QCOMPARE(seatMap(reloaded.instances(), PanelOrientation::Vertical),
             (QMap<QString, QPoint>{{QStringLiteral("a"), QPoint(2, 2)},
                                     {QStringLiteral("w"), QPoint(0, 1)}}));
    QCOMPARE(seatMap(reloaded.instances(), PanelOrientation::Horizontal),
             (QMap<QString, QPoint>{{QStringLiteral("a"), QPoint(3, 0)},
                                     {QStringLiteral("w"), QPoint(0, 2)}}));
    QVERIFY(!anyOverlap(reloaded.instances(), PanelOrientation::Vertical));
    QVERIFY(!anyOverlap(reloaded.instances(), PanelOrientation::Horizontal));
}

void TestLayoutStore::perDirectionSlotsIndependent()
{
    QVERIFY(writeWidget(QStringLiteral("test.a"), 2, 2,
                        {QSize(1, 1), QSize(2, 2), QSize(4, 1)}));
    QVERIFY(writeWidget(QStringLiteral("test.w"), 4, 1, {QSize(4, 1)}));
    QVERIFY(writeInstalled(2, QJsonArray{
        instanceJson(QStringLiteral("a"), QStringLiteral("test.a"), 0, 0, 2, 2, 2, 0),
        instanceJson(QStringLiteral("w"), QStringLiteral("test.w"), 0, 2, 4, 1, 0, 2)}));

    WidgetManager manager;
    manager.init();
    manager.setOrientation(PanelOrientation::Horizontal);

    // 横向把 w 拖到 (1,0)：a 沿 X 让位到 (5,0)
    QVERIFY(manager.moveInstance(QStringLiteral("w"), 1, 0));
    QCOMPARE(manager.instanceGridX(QStringLiteral("w")), 1);
    QCOMPARE(manager.instanceGridY(QStringLiteral("w")), 0);
    QCOMPARE(manager.instanceGridX(QStringLiteral("a")), 5);
    QCOMPARE(manager.instanceGridY(QStringLiteral("a")), 0);

    // 顶层纵向镜像不受横向拖动影响
    QJsonObject root = readInstalled();
    QJsonArray instances = root.value(QStringLiteral("instances")).toArray();
    QCOMPARE(objectById(instances, QStringLiteral("a"))
                 .value(QStringLiteral("gridX")).toInt(), 0);
    QCOMPARE(objectById(instances, QStringLiteral("w"))
                 .value(QStringLiteral("gridY")).toInt(), 2);

    // 切回纵向仍是各自独立的位置
    manager.setOrientation(PanelOrientation::Vertical);
    QCOMPARE(manager.instanceGridX(QStringLiteral("a")), 0);
    QCOMPARE(manager.instanceGridY(QStringLiteral("a")), 0);
    QCOMPARE(manager.instanceGridX(QStringLiteral("w")), 0);
    QCOMPARE(manager.instanceGridY(QStringLiteral("w")), 2);

    // 纵向拖动不影响横向槽位
    QVERIFY(manager.moveInstance(QStringLiteral("a"), 2, 3));
    root = readInstalled();
    instances = root.value(QStringLiteral("instances")).toArray();
    const QJsonObject fileA = objectById(instances, QStringLiteral("a"));
    const QJsonObject fileW = objectById(instances, QStringLiteral("w"));
    QCOMPARE(fileA.value(QStringLiteral("gridX")).toInt(), 2);
    QCOMPARE(fileA.value(QStringLiteral("gridY")).toInt(), 3);
    QCOMPARE(fileA.value(QStringLiteral("horizontal")).toObject()
                 .value(QStringLiteral("gridX")).toInt(), 5);
    QCOMPARE(fileW.value(QStringLiteral("gridX")).toInt(), 0);
    QCOMPARE(fileW.value(QStringLiteral("gridY")).toInt(), 2);
    QCOMPARE(fileW.value(QStringLiteral("horizontal")).toObject()
                 .value(QStringLiteral("gridX")).toInt(), 1);

    WidgetManager reloaded;
    reloaded.init();
    QCOMPARE(seatMap(reloaded.instances(), PanelOrientation::Vertical),
             (QMap<QString, QPoint>{{QStringLiteral("a"), QPoint(2, 3)},
                                     {QStringLiteral("w"), QPoint(0, 2)}}));
    QCOMPARE(seatMap(reloaded.instances(), PanelOrientation::Horizontal),
             (QMap<QString, QPoint>{{QStringLiteral("a"), QPoint(5, 0)},
                                     {QStringLiteral("w"), QPoint(1, 0)}}));
}

void TestLayoutStore::legacyDowngradeKeepsVertical()
{
    QVERIFY(writeWidget(QStringLiteral("test.a"), 2, 2,
                        {QSize(1, 1), QSize(2, 2)}));
    QVERIFY(writeWidget(QStringLiteral("test.w"), 4, 1, {QSize(4, 1)}));
    QVERIFY(writeInstalled(2, QJsonArray{
        instanceJson(QStringLiteral("a"), QStringLiteral("test.a"), 0, 0, 2, 2, 1, 0),
        instanceJson(QStringLiteral("w"), QStringLiteral("test.w"), 0, 2, 4, 1, 0, 2)}));

    WidgetManager manager;
    manager.init();
    manager.setOrientation(PanelOrientation::Horizontal);
    QVERIFY(manager.moveInstance(QStringLiteral("a"), 2, 0));

    const QJsonObject root = readInstalled();
    QCOMPARE(root.value(QStringLiteral("version")).toInt(), 2);
    const QJsonArray instances = root.value(QStringLiteral("instances")).toArray();

    // 模拟旧构建（schema v1）：忽略 version 与 horizontal，只读顶层 gridX/gridY
    QList<WidgetTypes::WidgetInstance> downgraded;
    for (const QJsonValue &value : instances) {
        QJsonObject obj = value.toObject();
        obj.remove(QStringLiteral("horizontal"));
        downgraded.append(WidgetTypes::instanceFromJson(obj));
    }
    const QList<WidgetTypes::WidgetInstance> normalized =
        WidgetGrid::normalize(downgraded, PanelOrientation::Vertical);
    QCOMPARE(seatMap(normalized, PanelOrientation::Vertical),
             (QMap<QString, QPoint>{{QStringLiteral("a"), QPoint(0, 0)},
                                     {QStringLiteral("w"), QPoint(0, 2)}}));
    QVERIFY(!anyOverlap(normalized, PanelOrientation::Vertical));

    // 新构建重新加载：横向槽位仍是拖动后的 (2,0)
    WidgetManager reloaded;
    reloaded.init();
    QCOMPARE(seatMap(reloaded.instances(), PanelOrientation::Horizontal),
             (QMap<QString, QPoint>{{QStringLiteral("a"), QPoint(2, 0)},
                                     {QStringLiteral("w"), QPoint(0, 2)}}));
}

// ===========================================================================
// 横向添加
// ===========================================================================

void TestLayoutStore::horizontalAddColumnMajor()
{
    QStringList ids;
    for (int i = 1; i <= 6; ++i) {
        const QString id = QStringLiteral("test.col%1").arg(i);
        ids.append(id);
        QVERIFY(writeWidget(id, 1, 1, {QSize(1, 1)}));
    }

    WidgetManager manager;
    manager.init();
    manager.setOrientation(PanelOrientation::Horizontal);
    for (const QString &id : ids)
        QVERIFY2(manager.addWidget(id), qPrintable(QStringLiteral("添加失败: %1").arg(id)));

    const QList<WidgetManager::Instance> instances = manager.instances();
    QCOMPARE(instances.size(), 6);
    // addWidget 的实例 id 是 UUID（不是 widgetId），按添加顺序建期望表。
    const QStringList instanceIds = manager.instanceIds();
    QCOMPARE(instanceIds.size(), 6);
    QMap<QString, QPoint> expectedHorizontal;
    QMap<QString, QPoint> expectedVertical;
    for (int i = 0; i < instanceIds.size(); ++i) {
        // 横向列优先：先填满 4 行再进入下一列
        expectedHorizontal.insert(instanceIds.at(i), QPoint(i / 4, i % 4));
        // 纵向槽位同时按行优先生成（每方向独立持久化）
        expectedVertical.insert(instanceIds.at(i), QPoint(i % 4, i / 4));
    }
    QCOMPARE(seatMap(instances, PanelOrientation::Horizontal), expectedHorizontal);
    QCOMPARE(seatMap(instances, PanelOrientation::Vertical), expectedVertical);

    const QJsonObject root = readInstalled();
    QCOMPARE(root.value(QStringLiteral("version")).toInt(), 2);
    for (const QJsonValue &value : root.value(QStringLiteral("instances")).toArray())
        QVERIFY(value.toObject().contains(QStringLiteral("horizontal")));
}

void TestLayoutStore::horizontalAddRejectsRowsOverFour()
{
    QVERIFY(writeWidget(QStringLiteral("test.tall"), 1, 5, {QSize(1, 5), QSize(1, 3)}));

    WidgetManager manager;
    manager.init();
    manager.setOrientation(PanelOrientation::Horizontal);
    QVERIFY(!manager.addWidget(QStringLiteral("test.tall")));
    QVERIFY(manager.instances().isEmpty());
}

// ===========================================================================
// 尺寸横纵共享
// ===========================================================================

void TestLayoutStore::sharedSizeResizeAcrossDirections()
{
    QVERIFY(writeWidget(QStringLiteral("test.a"), 2, 2,
                        {QSize(1, 1), QSize(2, 2), QSize(4, 1), QSize(4, 2)}));
    QVERIFY(writeWidget(QStringLiteral("test.t"), 1, 5,
                        {QSize(1, 5), QSize(1, 3), QSize(1, 1)}));
    QVERIFY(writeInstalled(1, QJsonArray{
        instanceJson(QStringLiteral("a"), QStringLiteral("test.a"), 0, 0, 2, 2),
        instanceJson(QStringLiteral("t"), QStringLiteral("test.t"), 0, 2, 1, 5)}));

    WidgetManager manager;
    manager.init();
    QCOMPARE(manager.orientation(), PanelOrientation::Vertical);

    // 纵向把 rows=5 改成 1x3：横向槽位应同时建立（尺寸共享）
    QVERIFY(manager.setInstanceSize(QStringLiteral("t"), 1, 3));
    QCOMPARE(manager.instanceRows(QStringLiteral("t")), 3);
    const WidgetManager::Instance *tInst = findInstance(manager.instances(), QStringLiteral("t"));
    QVERIFY(tInst != nullptr);
    QVERIFY(tInst->hasHorizontal);
    QCOMPARE(tInst->hGridX, 2);
    QCOMPARE(tInst->hGridY, 0);

    manager.setOrientation(PanelOrientation::Horizontal);
    QVERIFY(!manager.instanceHidden(QStringLiteral("t")));
    QCOMPARE(manager.instanceGridX(QStringLiteral("t")), 2);
    QCOMPARE(manager.instanceGridY(QStringLiteral("t")), 0);

    // 横向拒绝 rows>4；不支持的尺寸也拒绝
    QVERIFY(!manager.setInstanceSize(QStringLiteral("t"), 1, 5));
    QVERIFY(!manager.setInstanceSize(QStringLiteral("t"), 2, 2));
    QCOMPARE(manager.instanceRows(QStringLiteral("t")), 3);

    // 横向把 a 放大到 4x2：t 沿 X 让位，同时纵向布局规范化
    QVERIFY(manager.setInstanceSize(QStringLiteral("a"), 4, 2));
    QCOMPARE(manager.instanceCols(QStringLiteral("a")), 4);
    QCOMPARE(manager.instanceRows(QStringLiteral("a")), 2);
    QCOMPARE(manager.instanceGridX(QStringLiteral("a")), 0);
    QCOMPARE(manager.instanceGridY(QStringLiteral("a")), 0);
    QCOMPARE(manager.instanceGridX(QStringLiteral("t")), 4);
    QCOMPARE(manager.instanceGridY(QStringLiteral("t")), 0);

    // 切回纵向：a 在 (0,0) 4x2，t 在 (0,2) 1x3，无重叠
    manager.setOrientation(PanelOrientation::Vertical);
    QVERIFY(!manager.instanceHidden(QStringLiteral("t")));
    QCOMPARE(manager.instanceGridX(QStringLiteral("a")), 0);
    QCOMPARE(manager.instanceGridY(QStringLiteral("a")), 0);
    QCOMPARE(manager.instanceGridX(QStringLiteral("t")), 0);
    QCOMPARE(manager.instanceGridY(QStringLiteral("t")), 2);
    QVERIFY(!anyOverlap(manager.instances(), PanelOrientation::Vertical));
    QVERIFY(!anyOverlap(manager.instances(), PanelOrientation::Horizontal));

    // 两个方向都写回 v2
    const QJsonObject root = readInstalled();
    QCOMPARE(root.value(QStringLiteral("version")).toInt(), 2);
    const QJsonArray instances = root.value(QStringLiteral("instances")).toArray();
    const QJsonObject fileT = objectById(instances, QStringLiteral("t"));
    QCOMPARE(fileT.value(QStringLiteral("rows")).toInt(), 3);
    QVERIFY(fileT.contains(QStringLiteral("horizontal")));
    QCOMPARE(fileT.value(QStringLiteral("horizontal")).toObject()
                 .value(QStringLiteral("gridX")).toInt(), 4);
}

// ===========================================================================
// canDrop 边界
// ===========================================================================

void TestLayoutStore::canDropBoundaries()
{
    QVERIFY(writeWidget(QStringLiteral("test.dot"), 1, 1, {QSize(1, 1)}));
    QVERIFY(writeWidget(QStringLiteral("test.big"), 2, 2, {QSize(2, 2)}));

    WidgetManager manager;
    manager.init();
    QVERIFY(manager.addWidget(QStringLiteral("test.dot")));
    QVERIFY(manager.addWidget(QStringLiteral("test.big")));
    QCOMPARE(manager.instanceIds().size(), 2);

    manager.setOrientation(PanelOrientation::Horizontal);
    // addWidget 生成 UUID 实例 id（不是 widgetId），按 widgetId 反查
    const QString dotId = idForWidget(manager, QStringLiteral("test.dot"));
    const QString bigId = idForWidget(manager, QStringLiteral("test.big"));
    QVERIFY(!dotId.isEmpty());
    QVERIFY(!bigId.isEmpty());

    // 横向只限制 Y（严格四行），X 不限
    QVERIFY(manager.canDrop(dotId, 0, 3));
    QVERIFY(!manager.canDrop(dotId, 0, 4));
    QVERIFY(!manager.canDrop(dotId, -1, 0));
    QVERIFY(!manager.canDrop(dotId, 0, -1));
    QVERIFY(manager.canDrop(dotId, 2, 0));
    QVERIFY(manager.canDrop(bigId, 0, 2));
    QVERIFY(!manager.canDrop(bigId, 0, 3));

    manager.setOrientation(PanelOrientation::Vertical);
    // 纵向只限制 X（四列），Y 不限
    QVERIFY(manager.canDrop(dotId, 3, 0));
    QVERIFY(!manager.canDrop(dotId, 4, 0));
    QVERIFY(!manager.canDrop(dotId, 0, -1));
    QVERIFY(manager.canDrop(dotId, 0, 5));
    QVERIFY(manager.canDrop(bigId, 2, 0));
    QVERIFY(!manager.canDrop(bigId, 3, 0));
}

// ===========================================================================
// 实机依赖：容器内跳过
// ===========================================================================

void TestLayoutStore::liveAutoFollowRequiresDdeShellSession()
{
    // auto 跟随 dde-shell 需要：Wayland compositor + dde-shell dock 的 DConfig
    // (org.deepin.dde.shell / org.deepin.ds.dock Position) 或 QML 注入的
    // DS.applet("org.deepin.ds.dock").position。容器内两者都不存在。
    if (qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY")
        && qEnvironmentVariableIsEmpty("DBUS_SESSION_BUS_ADDRESS")) {
        QSKIP("容器内无 Wayland/dde-shell 会话，DConfig/DBus 不可用；auto→dock "
              "位置解析无法离线验证。纯映射（positionFromDockPosition / "
              "orientationForPosition / 非法值回退）已在 tst_layout 覆盖，"
              "实机跟随保留在手工验收 T-AUTO-1..5。");
    }
    QSKIP("检测到图形会话环境变量，但本测试不保证 dde-shell dock 存在且可重启；"
          "为避免依赖真实会话，auto 跟随的实机用例保留在手工验收 T-AUTO-1..5。");
}

QTEST_GUILESS_MAIN(TestLayoutStore)
#include "tst_layoutstore.moc"
