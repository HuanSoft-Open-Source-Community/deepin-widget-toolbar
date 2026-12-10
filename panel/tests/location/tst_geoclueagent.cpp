// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// GeoClueAgent 授权矩阵单元测试（完全离线）：
//  - 四条件（用户同意 + Start 在途窗口 + 同 desktop id + 精度）缺一即拒绝；
//  - 授权成功一次性消费在途窗口，第二次回调必须拒绝；
//  - 被拒绝的请求不得消费在途窗口；
//  - 安装的 GeoClue drop-in 不含 app 段预授权，白名单 id 与代码一致。
//
// 上游现实（GeoClue 2.7 gclue-service-client / gclue-client-info）：
// 非 flatpak 进程的 xdg_id 恒为 NULL，被当作 system_app 直接 complete_start()，
// AuthorizeApp 不会被调用；本 Agent 只在 GeoClue 真正回调时（flatpak 路径）
// 执行上述门控。宿主对小组件的边界是 Location 持有 DConfig 同意。

#include "geoclueagent.h"

#include <QFile>
#include <QTest>

#include <limits>

class TestGeoClueAgent : public QObject
{
    Q_OBJECT

private slots:
    void defaultDesktopIdIsDesktopFileId();
    void deniedWithoutConsent();
    void deniedWithoutPending();
    void deniedForOtherDesktopId();
    void deniedForInvalidAccuracy_data();
    void deniedForInvalidAccuracy();
    void authorizedOnceAndConsumesPending();
    void deniedDoesNotConsumePending();
    void confHasNoPreauthorization();
};

void TestGeoClueAgent::defaultDesktopIdIsDesktopFileId()
{
    GeoClueAgent agent;
    QCOMPARE(agent.ownDesktopId(), QStringLiteral("org.deepin.dde-shell"));
    QVERIFY(!agent.consentGranted());
    QVERIFY(!agent.pendingAuthorization());
}

void TestGeoClueAgent::deniedWithoutConsent()
{
    GeoClueAgent agent;
    agent.setPendingAuthorization(true);
    QVERIFY(!agent.consentGranted());

    QVERIFY(!agent.authorizeRequest(QStringLiteral("org.deepin.dde-shell"), 4));
    // 拒绝不消费在途窗口（窗口由 Start 应答/失败/取消统一关闭）。
    QVERIFY(agent.pendingAuthorization());
}

void TestGeoClueAgent::deniedWithoutPending()
{
    GeoClueAgent agent;
    agent.setConsentGranted(true);
    QVERIFY(!agent.pendingAuthorization());

    QVERIFY(!agent.authorizeRequest(QStringLiteral("org.deepin.dde-shell"), 4));
}

void TestGeoClueAgent::deniedForOtherDesktopId()
{
    GeoClueAgent agent;
    agent.setConsentGranted(true);
    agent.setPendingAuthorization(true);

    QVERIFY(!agent.authorizeRequest(QStringLiteral("com.example.evil"), 4));
    QVERIFY(agent.pendingAuthorization());

    // 空 id 同样拒绝，且不得消费窗口。
    QVERIFY(!agent.authorizeRequest(QString(), 4));
    QVERIFY(agent.pendingAuthorization());
}

void TestGeoClueAgent::deniedForInvalidAccuracy_data()
{
    QTest::addColumn<uint>("requestedLevel");

    QTest::newRow("zero") << 0u;
    QTest::newRow("above-max") << (GeoClueAgent::kMaxAccuracyLevel + 1);
    QTest::newRow("uint-max") << std::numeric_limits<uint>::max();
}

void TestGeoClueAgent::deniedForInvalidAccuracy()
{
    QFETCH(uint, requestedLevel);

    GeoClueAgent agent;
    agent.setOwnDesktopId(QStringLiteral("org.deepin.dde-shell"));
    agent.setConsentGranted(true);
    agent.setPendingAuthorization(true);

    QVERIFY(!agent.authorizeRequest(QStringLiteral("org.deepin.dde-shell"), requestedLevel));
    QVERIFY(agent.pendingAuthorization());
}

void TestGeoClueAgent::authorizedOnceAndConsumesPending()
{
    GeoClueAgent agent;
    agent.setConsentGranted(true);
    agent.setPendingAuthorization(true);

    QVERIFY(agent.authorizeRequest(QStringLiteral("org.deepin.dde-shell"),
                                   GeoClueAgent::kMaxAccuracyLevel));
    QVERIFY(!agent.pendingAuthorization());

    // 同一个 Start 的重复回调（或过期窗口）必须被拒绝。
    QVERIFY(!agent.authorizeRequest(QStringLiteral("org.deepin.dde-shell"),
                                    GeoClueAgent::kMaxAccuracyLevel));
}

void TestGeoClueAgent::deniedDoesNotConsumePending()
{
    GeoClueAgent agent;
    agent.setConsentGranted(true);
    agent.setPendingAuthorization(true);

    QVERIFY(!agent.authorizeRequest(QStringLiteral("com.example.evil"), 4));
    QVERIFY(agent.pendingAuthorization());

    // 宿主自己的合法请求仍可使用同一窗口。
    QVERIFY(agent.authorizeRequest(QStringLiteral("org.deepin.dde-shell"), 4));
    QVERIFY(!agent.pendingAuthorization());
}

void TestGeoClueAgent::confHasNoPreauthorization()
{
    QFile conf(QStringLiteral(WIDGETTOOLBAR_GEOCLUE_CONF));
    QVERIFY2(conf.open(QIODevice::ReadOnly | QIODevice::Text), qPrintable(conf.fileName()));
    const QString text = QString::fromUtf8(conf.readAll());

    // 白名单 id 必须是实际桌面文件 id（连字符），不能是 DConfig APPID。
    QVERIFY(text.contains(QStringLiteral("whitelist=")));
    QVERIFY(text.contains(QStringLiteral("org.deepin.dde-shell")));

    // 不得存在任何 app 段预授权（包括 allowed=false 的半吊子配置）。
    QVERIFY(!text.contains(QStringLiteral("[org.deepin.dde-shell]")));
    QVERIFY(!text.contains(QStringLiteral("[org.deepin.dde.shell]")));
    QVERIFY(!text.contains(QStringLiteral("allowed=")));
    QVERIFY(!text.contains(QStringLiteral("system=")));
    QVERIFY(!text.contains(QStringLiteral("users=")));
}

QTEST_GUILESS_MAIN(TestGeoClueAgent)
#include "tst_geoclueagent.moc"
