// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// Location 状态机单元测试：注入 FakeBackend，全程离线，不触碰 GeoClue 系统总线。

#include "geoclueclient.h"
#include "location.h"

#include <QDateTime>
#include <QSignalSpy>
#include <QTest>
#include <QVariantMap>

namespace {

// 记录请求并允许测试手动回包的后端；不注册 Agent、不连 D-Bus。
class FakeBackend : public GeoClueBackend
{
public:
    explicit FakeBackend(QObject *parent = nullptr)
        : GeoClueBackend(parent)
    {
    }

    void requestLocation(quint64 requestId) override
    {
        requests.append(requestId);
    }

    void cancel() override
    {
        ++cancels;
    }

    quint64 currentId() const
    {
        return requests.isEmpty() ? 0 : requests.last();
    }

    void deliverReady(const QVariantMap &location)
    {
        emit locationReady(currentId(), location);
    }

    void deliverFailed(const QString &errorCode)
    {
        emit failed(currentId(), errorCode, QStringLiteral("test failure"));
    }

    QList<quint64> requests;
    int cancels = 0;
};

// 只记录同意状态传递；验证 Location 把 DConfig 同意同步给真实后端。
class ConsentRecordingBackend : public FakeBackend
{
public:
    using FakeBackend::FakeBackend;

    void setConsentGranted(bool granted) override
    {
        consents.append(granted);
    }

    QList<bool> consents;
};

QVariantMap sampleLocation()
{
    return QVariantMap{
        {QStringLiteral("latitude"), 39.9042},
        {QStringLiteral("longitude"), 116.4074},
        {QStringLiteral("accuracy"), 35.0},
        {QStringLiteral("timestamp"), 1700000000000LL},
        {QStringLiteral("source"), QStringLiteral("geoclue")},
    };
}

} // namespace

class TestLocation : public QObject
{
    Q_OBJECT

private slots:
    void contractConstants();
    void unauthorizedNeverRequests();
    void successIsCachedForFifteenMinutes();
    void forceBypassesCache();
    void concurrentRefreshesAreMerged();
    void timeoutCancelsAndBacksOff();
    void failureBacksOff();
    void failureErrorCodeIsNormalized();
    void revokingConsentDiscardsResult();
    void invalidCoordinatesFail();
    void cacheExpires();
    void readyPayloadIsNormalized();
    void descriptionIsPassedThrough();
    void missingDescriptionBecomesEmptyString();
    void allowedChangesEmitSignals();
    void consentPropagatesToBackend();
};

void TestLocation::contractConstants()
{
    QCOMPARE(Location::kDefaultRequestTimeoutMs, 8000);
    QCOMPARE(Location::kDefaultCacheTtlMs, 15 * 60 * 1000);
    QCOMPARE(Location::kDefaultFailureBackoffMs, 60 * 1000);
}

void TestLocation::unauthorizedNeverRequests()
{
    FakeBackend *fake = new FakeBackend;
    Location loc(fake);
    QVERIFY(!loc.allowed());

    QSignalSpy errorSpy(&loc, &Location::errorChanged);
    loc.refresh();
    QCOMPARE(fake->requests.size(), 0);
    QCOMPARE(loc.error(), QStringLiteral("permission-denied"));
    QVERIFY(!loc.loading());
    QVERIFY(errorSpy.count() >= 1);

    // force 也不能绕过授权：未授权时绝不产生 D-Bus 调用。
    loc.refresh(true);
    QCOMPARE(fake->requests.size(), 0);
    QCOMPARE(fake->cancels, 0);
    QVERIFY(!loc.hasLocation());
}

void TestLocation::successIsCachedForFifteenMinutes()
{
    FakeBackend *fake = new FakeBackend;
    Location loc(fake);
    loc.setAllowed(true);

    QSignalSpy locationSpy(&loc, &Location::locationChanged);
    QSignalSpy loadingSpy(&loc, &Location::loadingChanged);

    loc.refresh();
    QCOMPARE(fake->requests.size(), 1);
    QVERIFY(loc.loading());
    QCOMPARE(loadingSpy.count(), 1);

    fake->deliverReady(sampleLocation());
    QVERIFY(!loc.loading());
    QCOMPARE(loadingSpy.count(), 2);
    QVERIFY(loc.hasLocation());
    QCOMPARE(loc.error(), QString());
    QCOMPARE(loc.location().value(QStringLiteral("latitude")).toDouble(), 39.9042);
    QCOMPARE(loc.location().value(QStringLiteral("longitude")).toDouble(), 116.4074);
    QCOMPARE(loc.location().value(QStringLiteral("source")).toString(),
             QStringLiteral("geoclue"));
    QCOMPARE(locationSpy.count(), 1);

    // 15 分钟缓存内：再 refresh 直接命中缓存，不发新请求、不重复通知。
    loc.refresh();
    QCOMPARE(fake->requests.size(), 1);
    QCOMPARE(locationSpy.count(), 1);
    QVERIFY(!loc.loading());
}

void TestLocation::forceBypassesCache()
{
    FakeBackend *fake = new FakeBackend;
    Location loc(fake);
    loc.setAllowed(true);

    loc.refresh();
    fake->deliverReady(sampleLocation());
    loc.refresh();
    QCOMPARE(fake->requests.size(), 1);

    loc.refresh(true);
    QCOMPARE(fake->requests.size(), 2);
    QVERIFY(loc.hasLocation()); // 刷新期间保留旧值，UI 不闪空

    fake->deliverReady(sampleLocation());
    QCOMPARE(fake->requests.size(), 2);
}

void TestLocation::concurrentRefreshesAreMerged()
{
    FakeBackend *fake = new FakeBackend;
    Location loc(fake);
    loc.setAllowed(true);

    loc.refresh();
    loc.refresh();
    loc.refresh(true);
    QCOMPARE(fake->requests.size(), 1);

    fake->deliverReady(sampleLocation());
    QCOMPARE(fake->requests.size(), 1);
    QVERIFY(loc.hasLocation());
}

void TestLocation::timeoutCancelsAndBacksOff()
{
    FakeBackend *fake = new FakeBackend;
    Location loc(fake);
    loc.setAllowed(true);
    loc.setRequestTimeoutMsForTest(30);
    loc.setFailureBackoffMsForTest(60 * 1000);

    loc.refresh();
    QVERIFY(loc.loading());
    QTRY_COMPARE(loc.error(), QStringLiteral("timeout"));
    QVERIFY(!loc.loading());
    QCOMPARE(fake->cancels, 1);

    // 超时后进入退避：短时间内再 refresh 不应重新打 GeoClue。
    loc.refresh();
    QCOMPARE(fake->requests.size(), 1);
    // 迟到的回包必须被丢弃，不能覆盖超时错误。
    fake->deliverReady(sampleLocation());
    QCOMPARE(loc.error(), QStringLiteral("timeout"));
    QVERIFY(!loc.hasLocation());
}

void TestLocation::failureBacksOff()
{
    FakeBackend *fake = new FakeBackend;
    Location loc(fake);
    loc.setAllowed(true);
    loc.setFailureBackoffMsForTest(60);
    loc.setRequestTimeoutMsForTest(8000);

    loc.refresh();
    fake->deliverFailed(QStringLiteral("unavailable"));
    QCOMPARE(loc.error(), QStringLiteral("unavailable"));
    QCOMPARE(fake->requests.size(), 1);

    // 退避窗口内不重复请求。
    loc.refresh();
    QCOMPARE(fake->requests.size(), 1);

    QTest::qWait(90);
    loc.refresh();
    QCOMPARE(fake->requests.size(), 2);
    fake->deliverReady(sampleLocation());
    QCOMPARE(loc.error(), QString());
}

void TestLocation::failureErrorCodeIsNormalized()
{
    {
        FakeBackend *fake = new FakeBackend;
        Location loc(fake);
        loc.setAllowed(true);
        loc.refresh();
        fake->deliverFailed(QStringLiteral("something-else"));
        QCOMPARE(loc.error(), QStringLiteral("failed"));
    }
    {
        FakeBackend *fake = new FakeBackend;
        Location loc(fake);
        loc.setAllowed(true);
        loc.refresh();
        fake->deliverFailed(QStringLiteral("permission-denied"));
        QCOMPARE(loc.error(), QStringLiteral("permission-denied"));
    }
}

void TestLocation::revokingConsentDiscardsResult()
{
    FakeBackend *fake = new FakeBackend;
    Location loc(fake);
    loc.setAllowed(true);
    loc.refresh();
    QVERIFY(loc.loading());
    const quint64 inFlightId = fake->currentId();

    QSignalSpy allowedSpy(&loc, &Location::allowedChanged);
    loc.setAllowed(false);
    QCOMPARE(allowedSpy.count(), 1);
    QVERIFY(!loc.loading());
    QCOMPARE(fake->cancels, 1);
    QVERIFY(!loc.hasLocation());
    QCOMPARE(loc.error(), QStringLiteral("permission-denied"));

    // 撤销授权后在途请求的迟到成功结果必须被丢弃。
    emit fake->locationReady(inFlightId, sampleLocation());
    QVERIFY(!loc.hasLocation());
    QCOMPARE(loc.error(), QStringLiteral("permission-denied"));
}

void TestLocation::invalidCoordinatesFail()
{
    FakeBackend *fake = new FakeBackend;
    Location loc(fake);
    loc.setAllowed(true);
    loc.setFailureBackoffMsForTest(0);
    QSignalSpy locationSpy(&loc, &Location::locationChanged);

    loc.refresh();
    QVariantMap bad = sampleLocation();
    bad.insert(QStringLiteral("latitude"), 999.0);
    fake->deliverReady(bad);

    QCOMPARE(loc.error(), QStringLiteral("failed"));
    QVERIFY(!loc.hasLocation());
    QVERIFY(!loc.loading());
    QCOMPARE(locationSpy.count(), 0);
}

void TestLocation::cacheExpires()
{
    FakeBackend *fake = new FakeBackend;
    Location loc(fake);
    loc.setAllowed(true);
    loc.setCacheTtlMsForTest(20);

    loc.refresh();
    fake->deliverReady(sampleLocation());
    QCOMPARE(fake->requests.size(), 1);

    QTest::qWait(40);
    loc.refresh();
    QCOMPARE(fake->requests.size(), 2);
    fake->deliverReady(sampleLocation());
}

void TestLocation::readyPayloadIsNormalized()
{
    FakeBackend *fake = new FakeBackend;
    Location loc(fake);
    loc.setAllowed(true);

    loc.refresh();
    QVariantMap payload = sampleLocation();
    payload.insert(QStringLiteral("timestamp"), 0LL);
    payload.remove(QStringLiteral("source"));
    fake->deliverReady(payload);

    QVERIFY(loc.hasLocation());
    const QVariantMap location = loc.location();
    QVERIFY(location.contains(QStringLiteral("accuracy")));
    QVERIFY(location.value(QStringLiteral("timestamp")).toLongLong() > 0);
    QCOMPARE(location.value(QStringLiteral("source")).toString(),
             QStringLiteral("geoclue"));
    // 后端未提供描述时仍保留稳定键，QML 不用区分“键缺失/空值”。
    QVERIFY(location.contains(QStringLiteral("description")));
    QCOMPARE(location.value(QStringLiteral("description")).toString(), QString());
}

void TestLocation::descriptionIsPassedThrough()
{
    FakeBackend *fake = new FakeBackend;
    Location loc(fake);
    loc.setAllowed(true);

    loc.refresh();
    QVariantMap payload = sampleLocation();
    payload.insert(QStringLiteral("description"),
                   QStringLiteral("  Beijing,   China  "));
    fake->deliverReady(payload);

    QVERIFY(loc.hasLocation());
    const QVariantMap location = loc.location();
    // 坐标/精度/时间和 source 的既有归一化不受影响。
    QCOMPARE(location.value(QStringLiteral("latitude")).toDouble(), 39.9042);
    QCOMPARE(location.value(QStringLiteral("longitude")).toDouble(), 116.4074);
    QCOMPARE(location.value(QStringLiteral("accuracy")).toDouble(), 35.0);
    QCOMPARE(location.value(QStringLiteral("timestamp")).toLongLong(),
             qint64(1700000000000));
    QCOMPARE(location.value(QStringLiteral("source")).toString(),
             QStringLiteral("geoclue"));
    QCOMPARE(location.value(QStringLiteral("description")).toString(),
             QStringLiteral("Beijing, China"));
}

void TestLocation::missingDescriptionBecomesEmptyString()
{
    FakeBackend *fake = new FakeBackend;
    Location loc(fake);
    loc.setAllowed(true);

    loc.refresh();
    fake->deliverReady(sampleLocation());

    QVERIFY(loc.hasLocation());
    const QVariantMap location = loc.location();
    QVERIFY(location.contains(QStringLiteral("description")));
    QCOMPARE(location.value(QStringLiteral("description")).toString(), QString());

    // 非字符串/无效值同样不能破坏归一化，也不能把描述变成 "0" 之类噪声。
    loc.refresh(true);
    QVariantMap invalid = sampleLocation();
    invalid.insert(QStringLiteral("description"), QVariant());
    fake->deliverReady(invalid);
    QCOMPARE(loc.location().value(QStringLiteral("description")).toString(), QString());
}

void TestLocation::allowedChangesEmitSignals()
{
    FakeBackend *fake = new FakeBackend;
    Location loc(fake);
    QSignalSpy allowedSpy(&loc, &Location::allowedChanged);

    loc.setAllowed(true);
    QCOMPARE(allowedSpy.count(), 1);
    loc.setAllowed(true); // 幂等：不重复通知
    QCOMPARE(allowedSpy.count(), 1);

    loc.setAllowed(false);
    QCOMPARE(allowedSpy.count(), 2);
    QCOMPARE(loc.error(), QStringLiteral("permission-denied"));
}

void TestLocation::consentPropagatesToBackend()
{
    auto *fake = new ConsentRecordingBackend;
    Location loc(fake);

    // 注入后端时立即同步当前（未授权）状态；未授权时 refresh 仍不发请求。
    QCOMPARE(fake->consents, QList<bool>{false});
    loc.refresh();
    QCOMPARE(fake->requests.size(), 0);

    loc.setAllowed(true);
    QCOMPARE(fake->consents.last(), true);
    QCOMPARE(fake->consents.size(), 2);

    // 授权后请求会到达后端；撤销时再次同步 false（GeoClueClient 会同时
    // 关闭 Agent 的授权窗口，见 tst_geoclueclient）。
    loc.refresh();
    QCOMPARE(fake->requests.size(), 1);
    loc.setAllowed(false);
    QCOMPARE(fake->consents.last(), false);
    QCOMPARE(fake->consents.size(), 3);
    QVERIFY(!loc.allowed());
}

QTEST_GUILESS_MAIN(TestLocation)
#include "tst_location.moc"
