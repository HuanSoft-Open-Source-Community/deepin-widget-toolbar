// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// manifest 门控解析测试：requiresLocation 与 requiresNetwork 同链路但互相独立，
// 非 JSON bool 一律按 false；API 次版本升级只影响告警，不改变加载语义。

#include "widgetmanager.h"
#include "widgettypes.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

namespace {

QString widgetsRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation)
        + QStringLiteral("/org.deepin.ds.widgettoolbar/widgets");
}

bool writeFile(const QString &path, const QByteArray &content)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(content) == content.size();
}

bool writeWidget(const QString &id, const QString &apiVersion, const QJsonObject &extra)
{
    const QDir dir(widgetsRoot() + QLatin1Char('/') + id);
    if (!QDir().mkpath(dir.absolutePath()))
        return false;

    QJsonObject manifest{
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), id},
        {QStringLiteral("version"), QStringLiteral("1.0.0")},
        {QStringLiteral("apiVersion"), apiVersion},
        {QStringLiteral("entry"), QStringLiteral("main.qml")},
    };
    for (auto it = extra.begin(); it != extra.end(); ++it)
        manifest.insert(it.key(), it.value());

    return writeFile(dir.filePath(QStringLiteral("manifest.json")),
                     QJsonDocument(manifest).toJson(QJsonDocument::Indented))
        && writeFile(dir.filePath(QStringLiteral("main.qml")),
                     QByteArrayLiteral("import QtQuick\nItem {}\n"));
}

} // namespace

class TestWidgetGate : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void requiresLocationBoolValues();
    void requiresNetworkStaysIndependent();
    void apiVersionCompatibility();

private:
    WidgetManager *m_manager = nullptr;
};

void TestWidgetGate::initTestCase()
{
    QVERIFY(writeWidget(QStringLiteral("loc-true"), QStringLiteral("1.13"),
                        QJsonObject{{QStringLiteral("requiresLocation"), true}}));
    QVERIFY(writeWidget(QStringLiteral("loc-false"), QStringLiteral("1.13"),
                        QJsonObject{{QStringLiteral("requiresLocation"), false}}));
    QVERIFY(writeWidget(QStringLiteral("loc-string"), QStringLiteral("1.13"),
                        QJsonObject{{QStringLiteral("requiresLocation"), QStringLiteral("true")}}));
    QVERIFY(writeWidget(QStringLiteral("loc-number"), QStringLiteral("1.13"),
                        QJsonObject{{QStringLiteral("requiresLocation"), 1}}));
    QVERIFY(writeWidget(QStringLiteral("net-true"), QStringLiteral("1.13"),
                        QJsonObject{{QStringLiteral("requiresNetwork"), true}}));
    QVERIFY(writeWidget(QStringLiteral("old-api"), QStringLiteral("1.12"), QJsonObject{}));
    QVERIFY(writeWidget(QStringLiteral("new-api"), QStringLiteral("1.13"), QJsonObject{}));
    QVERIFY(writeWidget(QStringLiteral("future-api"), QStringLiteral("1.14"), QJsonObject{}));
    QVERIFY(writeWidget(QStringLiteral("major2"), QStringLiteral("2.0"), QJsonObject{}));

    m_manager = new WidgetManager;
    m_manager->init();
}

void TestWidgetGate::requiresLocationBoolValues()
{
    QCOMPARE(WidgetTypes::kApiMinorVersion, 13);
    QCOMPARE(m_manager->widgetRequiresLocation(QStringLiteral("loc-true")), true);
    QCOMPARE(m_manager->widgetRequiresLocation(QStringLiteral("loc-false")), false);
    // 非 bool（字符串 "true"、数字 1）一律 false，防止第三方绕过授权门控。
    QCOMPARE(m_manager->widgetRequiresLocation(QStringLiteral("loc-string")), false);
    QCOMPARE(m_manager->widgetRequiresLocation(QStringLiteral("loc-number")), false);
    // 未声明的组件与未知 id 均为 false。
    QCOMPARE(m_manager->widgetRequiresLocation(QStringLiteral("old-api")), false);
    QCOMPARE(m_manager->widgetRequiresLocation(QStringLiteral("missing-widget")), false);
}

void TestWidgetGate::requiresNetworkStaysIndependent()
{
    // 既有 requiresNetwork 行为不变。
    QCOMPARE(m_manager->widgetRequiresNetwork(QStringLiteral("net-true")), true);
    // 两个 map 独立：声明位置需求的组件不能被误判为需要网络，反之亦然。
    QCOMPARE(m_manager->widgetRequiresNetwork(QStringLiteral("loc-true")), false);
    QCOMPARE(m_manager->widgetRequiresLocation(QStringLiteral("net-true")), false);
}

void TestWidgetGate::apiVersionCompatibility()
{
    const QStringList ids = m_manager->widgetIds();
    QVERIFY(ids.contains(QStringLiteral("old-api")));
    QVERIFY(ids.contains(QStringLiteral("new-api")));
    // 次版本高于宿主的组件照常加载（仅告警，组件自行降级）。
    QVERIFY(ids.contains(QStringLiteral("future-api")));
    // 主版本不兼容（非 1.x）必须拒绝加载。
    QVERIFY(!ids.contains(QStringLiteral("major2")));
}

int main(int argc, char *argv[])
{
    // 必须在 QStandardPaths 首次使用前隔离数据目录，避免测试污染用户
    // ~/.local/share/org.deepin.ds.widgettoolbar。
    QTemporaryDir dataHome;
    if (!dataHome.isValid())
        return 1;
    qputenv("XDG_DATA_HOME", dataHome.path().toLocal8Bit());

    QCoreApplication app(argc, argv);
    TestWidgetGate test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_widgetgate.moc"
