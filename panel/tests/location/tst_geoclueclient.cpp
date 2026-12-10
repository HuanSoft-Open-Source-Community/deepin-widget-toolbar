// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// GeoClueClient 异步流程与并发竞态单元测试（完全离线）：
//  - 正常流程：AddAgent → GetClient → Set×2 → Start → Get Location →
//    GetAll → locationReady(requestId, …)，属性映射正确；
//  - geoclue 2.7.2 兼容：GetAll 成功但返回空 map / 缺坐标 / 时报错时，
//    回退到逐属性 Properties.Get（Latitude/Longitude 必需，
//    Accuracy/Timestamp 可选），坐标与元数据不丢失；
//  - 请求被取消/替换后，旧请求的迟到应答（AddAgent/GetClient/Start/
//    读取 Location/逐属性 Get）不得推进新请求，也不得把旧 client/location
//    串进新请求；
//  - 旧请求的迟到 LocationUpdated 信号被丢弃；
//  - GeoClue 错误映射为统一错误码。
// 测试子类接管受保护的 call()/registerAgent()，手动回放 QDBusMessage，
// 不连接系统总线、不依赖 geoclue 服务。

#include <QDBusError>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QSignalSpy>
#include <QTest>
#include <QVariantMap>

#include "geoclueclient.h"

namespace {

QDBusMessage okReply(const QVariantList &arguments = {})
{
    // 生产代码以“非 ErrorMessage”判定成功，这里构造普通应答消息即可。
    QDBusMessage reply = QDBusMessage::createMethodCall(
        QStringLiteral("org.freedesktop.GeoClue2"),
        QStringLiteral("/org/freedesktop/GeoClue2/Manager"),
        QStringLiteral("org.deepin.Test"), QStringLiteral("Reply"));
    reply.setArguments(arguments);
    return reply;
}

QDBusMessage errorReply(QDBusError::ErrorType type, const QString &message)
{
    return QDBusMessage::createError(type, message);
}

QVariantMap locationProperties(double latitude, double longitude,
                               double accuracy, qint64 timestampSeconds,
                               const QString &description = QString())
{
    QVariantMap properties = {
        {QStringLiteral("Latitude"), latitude},
        {QStringLiteral("Longitude"), longitude},
        {QStringLiteral("Accuracy"), accuracy},
        {QStringLiteral("Timestamp"), timestampSeconds},
    };
    // 真实 GeoClue 的 Location 总有 Description 属性（可能为空串）；这里只在
    // 显式传描述时插入，便于同时覆盖“属性缺失”和“属性存在但为空”两种线况。
    if (!description.isEmpty())
        properties.insert(QStringLiteral("Description"), description);
    return properties;
}

} // namespace

class FakeGeoClueClient : public GeoClueClient
{
public:
    using ReplyHandler = GeoClueClient::ReplyHandler;

    struct RecordedCall
    {
        QString path;
        QString interface;
        QString method;
        QVariantList arguments;
        ReplyHandler handler;
    };

    QVector<RecordedCall> calls;
    int registerAgentCount = 0;
    bool registerAgentResult = true;

    bool pendingAuthorization() const { return geoClueAgent().pendingAuthorization(); }
    bool agentConsentGranted() const { return geoClueAgent().consentGranted(); }

    int pendingCount(const QString &method) const
    {
        int count = 0;
        for (const RecordedCall &call : calls) {
            if (call.method == method)
                ++count;
        }
        return count;
    }

    QString pendingPath(const QString &method) const
    {
        for (const RecordedCall &call : calls) {
            if (call.method == method)
                return call.path;
        }
        return {};
    }

    // 回放最早一个指定方法的成功应答
    bool reply(const QString &method, const QVariantList &arguments = {})
    {
        for (int i = 0; i < calls.size(); ++i) {
            if (calls.at(i).method != method)
                continue;
            const ReplyHandler handler = calls.takeAt(i).handler;
            if (handler)
                handler(okReply(arguments));
            return true;
        }
        return false;
    }

    bool replyError(const QString &method, QDBusError::ErrorType type, const QString &message)
    {
        for (int i = 0; i < calls.size(); ++i) {
            if (calls.at(i).method != method)
                continue;
            const ReplyHandler handler = calls.takeAt(i).handler;
            if (handler)
                handler(errorReply(type, message));
            return true;
        }
        return false;
    }

    // 推进到 Start 应答完成（此后 Client.Get(Location) 在途）
    bool completeToStart(const QString &clientPath)
    {
        return reply(QStringLiteral("AddAgent"))
            && reply(QStringLiteral("GetClient"),
                     {QVariant::fromValue(QDBusObjectPath(clientPath))})
            && reply(QStringLiteral("Set"))   // DesktopId
            && reply(QStringLiteral("Set"))   // RequestedAccuracyLevel
            && reply(QStringLiteral("Start"));
    }

    bool completeFromLocation(const QString &locationPath, const QVariantMap &properties)
    {
        return reply(QStringLiteral("Get"),
                     {QVariant::fromValue(QDBusObjectPath(locationPath))})
            && reply(QStringLiteral("GetAll"), {properties});
    }

    // ---- GetAll 回退路径：按属性名回放 Properties.Get ----

    int pendingPropertyGetCount() const
    {
        int count = 0;
        for (const RecordedCall &call : calls) {
            if (call.method == QStringLiteral("Get") && call.arguments.size() >= 2
                && call.arguments.at(0).toString()
                    == QLatin1String(GeoClueClient::kLocationInterface)) {
                ++count;
            }
        }
        return count;
    }

    bool replyProperty(const QString &name, const QVariant &value)
    {
        return takePropertyCall(name, [&value](const ReplyHandler &handler) {
            // 线上 Properties.Get 的返回签名是单个 v：只回一个 QDBusVariant，
            // 不能像 GetAll 那样再塞一个 interface 字符串当参数。
            handler(okReply({QVariant::fromValue(QDBusVariant(value))}));
        });
    }

    bool replyPropertyError(const QString &name, QDBusError::ErrorType type,
                            const QString &message)
    {
        return takePropertyCall(name, [&type, &message](const ReplyHandler &handler) {
            handler(errorReply(type, message));
        });
    }

protected:
    // 取出指定属性名的 Properties.Get 在途调用并回放应答。
    template <typename Replay>
    bool takePropertyCall(const QString &name, Replay replay)
    {
        for (int i = 0; i < calls.size(); ++i) {
            const RecordedCall &call = calls.at(i);
            if (call.method != QStringLiteral("Get") || call.arguments.size() < 2)
                continue;
            if (call.arguments.at(0).toString()
                    != QLatin1String(GeoClueClient::kLocationInterface)
                || call.arguments.at(1).toString() != name) {
                continue;
            }
            const ReplyHandler handler = calls.takeAt(i).handler;
            if (handler)
                replay(handler);
            return true;
        }
        return false;
    }
    bool dispatchCall(const QDBusMessage &message, int timeoutMs,
                      ReplyHandler handler) override
    {
        Q_UNUSED(timeoutMs)
        calls.append(RecordedCall{message.path(), message.interface(), message.member(),
                                  message.arguments(), handler});
        return true;
    }

    bool registerAgent(QString *error) override
    {
        ++registerAgentCount;
        if (!registerAgentResult) {
            if (error)
                *error = QStringLiteral("test agent registration failure");
            return false;
        }
        if (error)
            error->clear();
        return true;
    }
};

class TestGeoClueClient : public QObject
{
    Q_OBJECT

private slots:
    void successfulRequestEmitsLocation();
    void errorFromAddAgentIsMapped();
    void lateReplyAfterCancelIsIgnored();
    void staleClientReplyDoesNotLeakIntoNewRequest();
    void staleStartReplyDoesNotReachNewClient();
    void staleLocationUpdatedIsDropped();
    void startAuthorizationWindowIsOneShot();
    void cancelDuringStartClosesAuthorizationWindow();
    void startErrorClosesAuthorizationWindow();
    void consentIsForwardedAndRevokeClosesWindow();
    void agentRegistrationFailureFailsFast();
    void descriptionFromGetAllIsPreserved();
    void emptyDescriptionFromGetAllIsSafe();
    void descriptionFromPropertyGetIsPreserved();
    void getAllEmptyFallsBackToPropertyGet();
    void getAllErrorFallsBackToPropertyGet();
    void getAllMissingCoordinatesFallsBackToPropertyGet();
    void propertyGetCoordinatesOutOfRangeFail();
    void requiredPropertyGetErrorIsMapped();
    void optionalPropertyGetErrorsAreNonFatal();
    void stalePropertyReplyDoesNotLeakIntoNewRequest();
    void clientLocationGetWrappedVariantIsUnderstood();
};

void TestGeoClueClient::successfulRequestEmitsLocation()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    client.requestLocation(7);
    QCOMPARE(client.registerAgentCount, 1);
    QCOMPARE(client.pendingCount(QStringLiteral("AddAgent")), 1);

    QVERIFY(client.completeToStart(QStringLiteral("/org/freedesktop/GeoClue2/Client/1")));
    // Start 成功后读取客户端 Location 属性
    QCOMPARE(client.pendingCount(QStringLiteral("Get")), 1);
    QCOMPARE(client.pendingPath(QStringLiteral("Get")),
             QStringLiteral("/org/freedesktop/GeoClue2/Client/1"));

    QVERIFY(client.completeFromLocation(
        QStringLiteral("/org/freedesktop/GeoClue2/Location/1"),
        locationProperties(39.9042, 116.4074, 25.5, 1700000000)));

    QCOMPARE(failed.count(), 0);
    QCOMPARE(ready.count(), 1);
    const QList<QVariant> arguments = ready.takeFirst();
    QCOMPARE(arguments.at(0).toULongLong(), quint64(7));
    const QVariantMap location = arguments.at(1).toMap();
    QCOMPARE(location.value(QStringLiteral("latitude")).toDouble(), 39.9042);
    QCOMPARE(location.value(QStringLiteral("longitude")).toDouble(), 116.4074);
    QCOMPARE(location.value(QStringLiteral("accuracy")).toDouble(), 25.5);
    QCOMPARE(location.value(QStringLiteral("timestamp")).toLongLong(), qint64(1700000000000));
    QCOMPARE(location.value(QStringLiteral("source")).toString(), QStringLiteral("geoclue"));

    // 成功后请求归零：后续迟到调用不再发出
    QCOMPARE(client.pendingCount(QStringLiteral("GetAll")), 0);
}

void TestGeoClueClient::errorFromAddAgentIsMapped()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    client.requestLocation(1);
    QVERIFY(client.replyError(QStringLiteral("AddAgent"), QDBusError::AccessDenied,
                              QStringLiteral("not allowed")));

    QCOMPARE(ready.count(), 0);
    QCOMPARE(failed.count(), 1);
    const QList<QVariant> arguments = failed.takeFirst();
    QCOMPARE(arguments.at(0).toULongLong(), quint64(1));
    QCOMPARE(arguments.at(1).toString(), QStringLiteral("permission-denied"));
    QCOMPARE(arguments.at(2).toString(), QStringLiteral("not allowed"));
    QVERIFY(client.calls.isEmpty());
}

void TestGeoClueClient::lateReplyAfterCancelIsIgnored()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    // 请求 A：AddAgent 在途
    client.requestLocation(1);
    QCOMPARE(client.pendingCount(QStringLiteral("AddAgent")), 1);

    // 取消 A 后马上发起 B：两个 AddAgent 同时在途（慢应答）
    client.cancel();
    client.requestLocation(2);
    QCOMPARE(client.registerAgentCount, 2);
    QCOMPARE(client.pendingCount(QStringLiteral("AddAgent")), 2);

    // A 的迟到应答到达：不得为 B 触发 GetClient
    QVERIFY(client.reply(QStringLiteral("AddAgent")));
    QCOMPARE(client.pendingCount(QStringLiteral("GetClient")), 0);

    // B 的应答正常推进
    QVERIFY(client.reply(QStringLiteral("AddAgent")));
    QCOMPARE(client.pendingCount(QStringLiteral("GetClient")), 1);

    QVERIFY(client.reply(QStringLiteral("GetClient"),
                         {QVariant::fromValue(QDBusObjectPath(
                             QStringLiteral("/org/freedesktop/GeoClue2/Client/B")))}));
    QVERIFY(client.reply(QStringLiteral("Set")));
    QVERIFY(client.reply(QStringLiteral("Set")));
    QVERIFY(client.reply(QStringLiteral("Start")));

    // 后续读取必须落在 B 的 client 上
    QCOMPARE(client.pendingPath(QStringLiteral("Get")),
             QStringLiteral("/org/freedesktop/GeoClue2/Client/B"));

    QVERIFY(client.completeFromLocation(
        QStringLiteral("/org/freedesktop/GeoClue2/Location/B"),
        locationProperties(31.2304, 121.4737, 10.0, 1700000100)));
    QCOMPARE(failed.count(), 0);
    QCOMPARE(ready.count(), 1);
    QCOMPARE(ready.takeFirst().at(0).toULongLong(), quint64(2));
}

void TestGeoClueClient::staleClientReplyDoesNotLeakIntoNewRequest()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    // 请求 A 走到 GetClient 在途
    client.requestLocation(1);
    QVERIFY(client.reply(QStringLiteral("AddAgent")));
    QCOMPARE(client.pendingCount(QStringLiteral("GetClient")), 1);

    // A 取消，B 重新开始（此时 A 的 GetClient 应答仍在途）
    client.cancel();
    client.requestLocation(2);
    QVERIFY(client.reply(QStringLiteral("AddAgent")));
    QCOMPARE(client.pendingCount(QStringLiteral("GetClient")), 2);

    // A 的迟到 GetClient 应答：不得设置 clientPath、不得发 Set
    QVERIFY(client.reply(QStringLiteral("GetClient"),
                         {QVariant::fromValue(QDBusObjectPath(
                             QStringLiteral("/org/freedesktop/GeoClue2/Client/OLD")))}));
    QCOMPARE(client.pendingCount(QStringLiteral("Set")), 0);
    QCOMPARE(client.pendingPath(QStringLiteral("GetClient")),
             QStringLiteral("/org/freedesktop/GeoClue2/Manager"));

    // B 的应答正常推进，Set/Start 都落在 B 的 client 上
    QVERIFY(client.reply(QStringLiteral("GetClient"),
                         {QVariant::fromValue(QDBusObjectPath(
                             QStringLiteral("/org/freedesktop/GeoClue2/Client/NEW")))}));
    QCOMPARE(client.pendingPath(QStringLiteral("Set")),
             QStringLiteral("/org/freedesktop/GeoClue2/Client/NEW"));
    QVERIFY(client.reply(QStringLiteral("Set")));
    QVERIFY(client.reply(QStringLiteral("Set")));
    QVERIFY(client.reply(QStringLiteral("Start")));
    QCOMPARE(client.pendingPath(QStringLiteral("Get")),
             QStringLiteral("/org/freedesktop/GeoClue2/Client/NEW"));

    QVERIFY(client.completeFromLocation(
        QStringLiteral("/org/freedesktop/GeoClue2/Location/NEW"),
        locationProperties(22.3193, 114.1694, 12.0, 1700000200)));
    QCOMPARE(failed.count(), 0);
    QCOMPARE(ready.count(), 1);
    const QVariantMap location = ready.takeFirst().at(1).toMap();
    QCOMPARE(location.value(QStringLiteral("latitude")).toDouble(), 22.3193);
}

void TestGeoClueClient::staleStartReplyDoesNotReachNewClient()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    // A 走到 Start 在途
    client.requestLocation(1);
    QVERIFY(client.reply(QStringLiteral("AddAgent")));
    QVERIFY(client.reply(QStringLiteral("GetClient"),
                         {QVariant::fromValue(QDBusObjectPath(
                             QStringLiteral("/org/freedesktop/GeoClue2/Client/A")))}));
    QVERIFY(client.reply(QStringLiteral("Set")));
    QVERIFY(client.reply(QStringLiteral("Set")));
    QCOMPARE(client.pendingCount(QStringLiteral("Start")), 1);

    // A 取消，B 重新开始并推进到自己的 Start 在途
    client.cancel();
    client.requestLocation(2);
    QVERIFY(client.reply(QStringLiteral("AddAgent")));
    QVERIFY(client.reply(QStringLiteral("GetClient"),
                         {QVariant::fromValue(QDBusObjectPath(
                             QStringLiteral("/org/freedesktop/GeoClue2/Client/B")))}));
    QVERIFY(client.reply(QStringLiteral("Set")));
    QVERIFY(client.reply(QStringLiteral("Set")));
    QCOMPARE(client.pendingCount(QStringLiteral("Start")), 2);

    // A 的迟到 Start 成功应答：不得触发对 A 的 Location 读取
    QVERIFY(client.reply(QStringLiteral("Start")));
    QCOMPARE(client.pendingCount(QStringLiteral("Get")), 0);

    // B 的 Start 应答正常触发 B 的 Location 读取
    QVERIFY(client.reply(QStringLiteral("Start")));
    QCOMPARE(client.pendingCount(QStringLiteral("Get")), 1);
    QCOMPARE(client.pendingPath(QStringLiteral("Get")),
             QStringLiteral("/org/freedesktop/GeoClue2/Client/B"));

    QVERIFY(client.completeFromLocation(
        QStringLiteral("/org/freedesktop/GeoClue2/Location/B"),
        locationProperties(1.3521, 103.8198, 30.0, 1700000300)));
    QCOMPARE(failed.count(), 0);
    QCOMPARE(ready.count(), 1);
    QCOMPARE(ready.takeFirst().at(0).toULongLong(), quint64(2));
}

void TestGeoClueClient::staleLocationUpdatedIsDropped()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    // A 完成 Start（订阅代次 = A），随后取消
    client.requestLocation(1);
    QVERIFY(client.completeToStart(QStringLiteral("/org/freedesktop/GeoClue2/Client/A")));
    client.cancel();
    QCOMPARE(client.pendingCount(QStringLiteral("GetAll")), 0);

    // 取消后到达的旧信号：没有活动请求，直接丢弃
    QVERIFY(QMetaObject::invokeMethod(
        &client, "onLocationUpdated", Qt::DirectConnection,
        Q_ARG(QDBusObjectPath, QDBusObjectPath(QStringLiteral("/old"))),
        Q_ARG(QDBusObjectPath, QDBusObjectPath(
            QStringLiteral("/org/freedesktop/GeoClue2/Location/A")))));
    QCOMPARE(client.pendingCount(QStringLiteral("GetAll")), 0);

    // B 已开始但尚未 Start：旧信号仍必须被代次检查拦下
    client.requestLocation(2);
    QVERIFY(QMetaObject::invokeMethod(
        &client, "onLocationUpdated", Qt::DirectConnection,
        Q_ARG(QDBusObjectPath, QDBusObjectPath(QStringLiteral("/old"))),
        Q_ARG(QDBusObjectPath, QDBusObjectPath(
            QStringLiteral("/org/freedesktop/GeoClue2/Location/A")))));
    QCOMPARE(client.pendingCount(QStringLiteral("GetAll")), 0);
    QCOMPARE(ready.count(), 0);
    QCOMPARE(failed.count(), 0);
}

void TestGeoClueClient::startAuthorizationWindowIsOneShot()
{
    FakeGeoClueClient client;
    client.setConsentGranted(true);
    QVERIFY(!client.pendingAuthorization());

    client.requestLocation(1);
    QVERIFY(client.reply(QStringLiteral("AddAgent")));
    QVERIFY(client.reply(QStringLiteral("GetClient"),
                         {QVariant::fromValue(QDBusObjectPath(
                             QStringLiteral("/org/freedesktop/GeoClue2/Client/1")))}));
    QVERIFY(client.reply(QStringLiteral("Set")));
    QVERIFY(client.reply(QStringLiteral("Set")));

    // Start 已发出但应答未到：Agent 的一次性授权窗口必须处于打开状态。
    QCOMPARE(client.pendingCount(QStringLiteral("Start")), 1);
    QVERIFY(client.pendingAuthorization());

    // Start 应答到达即关闭窗口；后续回调不能再授权。
    QVERIFY(client.reply(QStringLiteral("Start")));
    QVERIFY(!client.pendingAuthorization());
}

void TestGeoClueClient::cancelDuringStartClosesAuthorizationWindow()
{
    FakeGeoClueClient client;
    client.setConsentGranted(true);

    client.requestLocation(1);
    QVERIFY(client.reply(QStringLiteral("AddAgent")));
    QVERIFY(client.reply(QStringLiteral("GetClient"),
                         {QVariant::fromValue(QDBusObjectPath(
                             QStringLiteral("/org/freedesktop/GeoClue2/Client/1")))}));
    QVERIFY(client.reply(QStringLiteral("Set")));
    QVERIFY(client.reply(QStringLiteral("Set")));
    QVERIFY(client.pendingAuthorization());

    client.cancel();
    QVERIFY(!client.pendingAuthorization());
    // 迟到的 Start 应答不得重新打开窗口，也不得推进请求。
    QVERIFY(client.reply(QStringLiteral("Start")));
    QVERIFY(!client.pendingAuthorization());
    QCOMPARE(client.pendingCount(QStringLiteral("Get")), 0);
}

void TestGeoClueClient::startErrorClosesAuthorizationWindow()
{
    FakeGeoClueClient client;
    QSignalSpy failed(&client, &GeoClueClient::failed);
    client.setConsentGranted(true);

    client.requestLocation(1);
    QVERIFY(client.reply(QStringLiteral("AddAgent")));
    QVERIFY(client.reply(QStringLiteral("GetClient"),
                         {QVariant::fromValue(QDBusObjectPath(
                             QStringLiteral("/org/freedesktop/GeoClue2/Client/1")))}));
    QVERIFY(client.reply(QStringLiteral("Set")));
    QVERIFY(client.reply(QStringLiteral("Set")));
    QVERIFY(client.pendingAuthorization());

    QVERIFY(client.replyError(QStringLiteral("Start"), QDBusError::AccessDenied,
                              QStringLiteral("denied")));
    QVERIFY(!client.pendingAuthorization());
    QCOMPARE(failed.count(), 1);
    QCOMPARE(failed.takeFirst().at(1).toString(), QStringLiteral("permission-denied"));
}

void TestGeoClueClient::consentIsForwardedAndRevokeClosesWindow()
{
    FakeGeoClueClient client;
    QVERIFY(!client.agentConsentGranted());

    client.setConsentGranted(true);
    QVERIFY(client.agentConsentGranted());

    client.requestLocation(1);
    QVERIFY(client.reply(QStringLiteral("AddAgent")));
    QVERIFY(client.reply(QStringLiteral("GetClient"),
                         {QVariant::fromValue(QDBusObjectPath(
                             QStringLiteral("/org/freedesktop/GeoClue2/Client/1")))}));
    QVERIFY(client.reply(QStringLiteral("Set")));
    QVERIFY(client.reply(QStringLiteral("Set")));
    QVERIFY(client.pendingAuthorization());

    // 撤销同意：Agent consent 清空，且正在打开的授权窗口立即关闭。
    client.setConsentGranted(false);
    QVERIFY(!client.agentConsentGranted());
    QVERIFY(!client.pendingAuthorization());
}

void TestGeoClueClient::agentRegistrationFailureFailsFast()
{
    FakeGeoClueClient client;
    QSignalSpy failed(&client, &GeoClueClient::failed);
    client.setConsentGranted(true);
    client.registerAgentResult = false;

    client.requestLocation(1);

    // Agent 注册失败必须立即失败，不能继续 AddAgent/GetClient/Start 挂起。
    QCOMPARE(failed.count(), 1);
    QCOMPARE(failed.takeFirst().at(1).toString(), QStringLiteral("unavailable"));
    QCOMPARE(client.pendingCount(QStringLiteral("AddAgent")), 0);
    QCOMPARE(client.pendingCount(QStringLiteral("GetClient")), 0);
    QVERIFY(!client.pendingAuthorization());
}

void TestGeoClueClient::descriptionFromGetAllIsPreserved()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    client.requestLocation(31);
    QVERIFY(client.completeToStart(QStringLiteral("/org/freedesktop/GeoClue2/Client/31")));
    QVariantMap properties = locationProperties(39.9042, 116.4074, 25.5, 1700000000,
                                                QStringLiteral("  Beijing,   China  "));
    // GetAll 的 a{sv} 值可能被 QDBusVariant 包一层，Description 必须能解包。
    properties.insert(QStringLiteral("Description"),
                      QVariant::fromValue(QDBusVariant(QStringLiteral("  Beijing,   China  "))));
    QVERIFY(client.completeFromLocation(
        QStringLiteral("/org/freedesktop/GeoClue2/Location/31"), properties));

    QCOMPARE(failed.count(), 0);
    QCOMPARE(ready.count(), 1);
    const QVariantMap location = ready.takeFirst().at(1).toMap();
    QCOMPARE(location.value(QStringLiteral("latitude")).toDouble(), 39.9042);
    QCOMPARE(location.value(QStringLiteral("longitude")).toDouble(), 116.4074);
    QCOMPARE(location.value(QStringLiteral("accuracy")).toDouble(), 25.5);
    QCOMPARE(location.value(QStringLiteral("timestamp")).toLongLong(),
             qint64(1700000000000));
    QCOMPARE(location.value(QStringLiteral("source")).toString(), QStringLiteral("geoclue"));
    // 首尾空白去掉、内部连续空白折叠，但地名本身保持不变。
    QCOMPARE(location.value(QStringLiteral("description")).toString(),
             QStringLiteral("Beijing, China"));
}

void TestGeoClueClient::emptyDescriptionFromGetAllIsSafe()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    client.requestLocation(32);
    QVERIFY(client.completeToStart(QStringLiteral("/org/freedesktop/GeoClue2/Client/32")));
    // GeoClue 官方警告：并非所有定位源都提供 Description，属性存在但为空串。
    QVERIFY(client.completeFromLocation(
        QStringLiteral("/org/freedesktop/GeoClue2/Location/32"),
        {{QStringLiteral("Latitude"), 31.2304},
         {QStringLiteral("Longitude"), 121.4737},
         {QStringLiteral("Accuracy"), 30.0},
         {QStringLiteral("Timestamp"), 1700000100},
         {QStringLiteral("Description"), QString()}}));

    QCOMPARE(failed.count(), 0);
    QCOMPARE(ready.count(), 1);
    const QVariantMap location = ready.takeFirst().at(1).toMap();
    QCOMPARE(location.value(QStringLiteral("latitude")).toDouble(), 31.2304);
    QCOMPARE(location.value(QStringLiteral("longitude")).toDouble(), 121.4737);
    QVERIFY(location.contains(QStringLiteral("description")));
    QCOMPARE(location.value(QStringLiteral("description")).toString(), QString());
}

void TestGeoClueClient::descriptionFromPropertyGetIsPreserved()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    client.requestLocation(33);
    QVERIFY(client.completeToStart(QStringLiteral("/org/freedesktop/GeoClue2/Client/33")));
    QVERIFY(client.completeFromLocation(
        QStringLiteral("/org/freedesktop/GeoClue2/Location/33"), {}));

    QCOMPARE(client.pendingPropertyGetCount(), 5);
    QVERIFY(client.replyProperty(QStringLiteral("Description"),
                                 QStringLiteral("  Shanghai,  China ")));
    QVERIFY(client.replyProperty(QStringLiteral("Accuracy"), 12.0));
    QVERIFY(client.replyProperty(QStringLiteral("Timestamp"), qint64(1700000200)));
    QVERIFY(client.replyProperty(QStringLiteral("Latitude"), 31.2304));
    QCOMPARE(ready.count(), 0);
    QVERIFY(client.replyProperty(QStringLiteral("Longitude"), 121.4737));

    QCOMPARE(failed.count(), 0);
    QCOMPARE(ready.count(), 1);
    const QVariantMap location = ready.takeFirst().at(1).toMap();
    QCOMPARE(location.value(QStringLiteral("latitude")).toDouble(), 31.2304);
    QCOMPARE(location.value(QStringLiteral("longitude")).toDouble(), 121.4737);
    QCOMPARE(location.value(QStringLiteral("accuracy")).toDouble(), 12.0);
    QCOMPARE(location.value(QStringLiteral("timestamp")).toLongLong(),
             qint64(1700000200000));
    QCOMPARE(location.value(QStringLiteral("description")).toString(),
             QStringLiteral("Shanghai, China"));
}

void TestGeoClueClient::getAllEmptyFallsBackToPropertyGet()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    client.requestLocation(3);
    QVERIFY(client.completeToStart(QStringLiteral("/org/freedesktop/GeoClue2/Client/3")));
    // 宿主 geoclue 2.7.2：Properties.GetAll 成功但返回空 map（不是 AccessDenied）。
    QVERIFY(client.completeFromLocation(
        QStringLiteral("/org/freedesktop/GeoClue2/Location/3"), {}));

    QCOMPARE(client.pendingPropertyGetCount(), 5);
    QVERIFY(client.replyProperty(QStringLiteral("Latitude"), 39.9042));
    // 属性 Get 的应答可能乱序：已到达的可选值（含空的 Description）先记录，
    // 但不能阻塞必需坐标。
    QVERIFY(client.replyProperty(QStringLiteral("Description"), QString()));
    QVERIFY(client.replyProperty(QStringLiteral("Timestamp"),
                                 QVariantList{1700000000, 250000}));
    QVERIFY(client.replyProperty(QStringLiteral("Accuracy"), 25.5));
    QCOMPARE(ready.count(), 0);
    QVERIFY(client.replyProperty(QStringLiteral("Longitude"), 116.4074));

    QCOMPARE(failed.count(), 0);
    QCOMPARE(ready.count(), 1);
    const QList<QVariant> arguments = ready.takeFirst();
    QCOMPARE(arguments.at(0).toULongLong(), quint64(3));
    const QVariantMap location = arguments.at(1).toMap();
    QCOMPARE(location.value(QStringLiteral("latitude")).toDouble(), 39.9042);
    QCOMPARE(location.value(QStringLiteral("longitude")).toDouble(), 116.4074);
    QCOMPARE(location.value(QStringLiteral("accuracy")).toDouble(), 25.5);
    // Timestamp 在线上是 (tt) 秒+微秒；回退路径同样换算成毫秒。
    QCOMPARE(location.value(QStringLiteral("timestamp")).toLongLong(),
             qint64(1700000000000));
    QCOMPARE(location.value(QStringLiteral("source")).toString(), QStringLiteral("geoclue"));
    QCOMPARE(client.pendingPropertyGetCount(), 0);
}

void TestGeoClueClient::getAllErrorFallsBackToPropertyGet()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    client.requestLocation(4);
    QVERIFY(client.completeToStart(QStringLiteral("/org/freedesktop/GeoClue2/Client/4")));
    QVERIFY(client.reply(QStringLiteral("Get"),
                         {QVariant::fromValue(QDBusObjectPath(
                             QStringLiteral("/org/freedesktop/GeoClue2/Location/4")))}));
    QVERIFY(client.replyError(QStringLiteral("GetAll"), QDBusError::UnknownMethod,
                              QStringLiteral("No such method GetAll")));

    QCOMPARE(client.pendingPropertyGetCount(), 5);
    QVERIFY(client.replyProperty(QStringLiteral("Latitude"), 1.3521));
    QVERIFY(client.replyProperty(QStringLiteral("Longitude"), 103.8198));

    QCOMPARE(failed.count(), 0);
    QCOMPARE(ready.count(), 1);
    const QVariantMap location = ready.takeFirst().at(1).toMap();
    QCOMPARE(location.value(QStringLiteral("latitude")).toDouble(), 1.3521);
    QCOMPARE(location.value(QStringLiteral("longitude")).toDouble(), 103.8198);
    // 可选属性没有回包：accuracy 归零，timestamp 用本机接收时间。
    QCOMPARE(location.value(QStringLiteral("accuracy")).toDouble(), 0.0);
    QVERIFY(location.value(QStringLiteral("timestamp")).toLongLong() > 0);
    // 可选 Description 读取失败：键仍在，但为空串，供 QML 走离线地区兜底。
    QVERIFY(location.contains(QStringLiteral("description")));
    QCOMPARE(location.value(QStringLiteral("description")).toString(), QString());
}

void TestGeoClueClient::getAllMissingCoordinatesFallsBackToPropertyGet()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    client.requestLocation(5);
    QVERIFY(client.completeToStart(QStringLiteral("/org/freedesktop/GeoClue2/Client/5")));
    // GetAll 只回了部分属性（有 Latitude 没有 Longitude），不能当成功。
    QVERIFY(client.completeFromLocation(
        QStringLiteral("/org/freedesktop/GeoClue2/Location/5"),
        {{QStringLiteral("Latitude"), 0.0}, {QStringLiteral("Accuracy"), 5.0}}));

    QCOMPARE(client.pendingPropertyGetCount(), 5);
    QVERIFY(client.replyProperty(QStringLiteral("Latitude"), 22.3193));
    QVERIFY(client.replyProperty(QStringLiteral("Longitude"), 114.1694));

    QCOMPARE(failed.count(), 0);
    QCOMPARE(ready.count(), 1);
    const QVariantMap location = ready.takeFirst().at(1).toMap();
    QCOMPARE(location.value(QStringLiteral("latitude")).toDouble(), 22.3193);
    QCOMPARE(location.value(QStringLiteral("longitude")).toDouble(), 114.1694);
}

void TestGeoClueClient::propertyGetCoordinatesOutOfRangeFail()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    client.requestLocation(6);
    QVERIFY(client.completeToStart(QStringLiteral("/org/freedesktop/GeoClue2/Client/6")));
    QVERIFY(client.completeFromLocation(
        QStringLiteral("/org/freedesktop/GeoClue2/Location/6"), {}));

    QVERIFY(client.replyProperty(QStringLiteral("Latitude"), 91.0));
    QVERIFY(client.replyProperty(QStringLiteral("Longitude"), 10.0));

    QCOMPARE(ready.count(), 0);
    QCOMPARE(failed.count(), 1);
    const QList<QVariant> arguments = failed.takeFirst();
    QCOMPARE(arguments.at(1).toString(), QStringLiteral("failed"));
    QCOMPARE(arguments.at(2).toString(),
             QStringLiteral("GeoClue returned an invalid location"));
}

void TestGeoClueClient::requiredPropertyGetErrorIsMapped()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    client.requestLocation(7);
    QVERIFY(client.completeToStart(QStringLiteral("/org/freedesktop/GeoClue2/Client/7")));
    QVERIFY(client.completeFromLocation(
        QStringLiteral("/org/freedesktop/GeoClue2/Location/7"), {}));

    // 必需属性 Latitude 被拒绝：错误码仍走统一映射（permission-denied），
    // 不能退化成 "failed" 或继续读取可选属性。
    QVERIFY(client.replyPropertyError(QStringLiteral("Latitude"),
                                      QDBusError::AccessDenied,
                                      QStringLiteral("Access denied")));
    QVERIFY(client.replyProperty(QStringLiteral("Longitude"), 116.4074));

    QCOMPARE(ready.count(), 0);
    QCOMPARE(failed.count(), 1);
    const QList<QVariant> arguments = failed.takeFirst();
    QCOMPARE(arguments.at(1).toString(), QStringLiteral("permission-denied"));
    const QString message = arguments.at(2).toString();
    QVERIFY(message.contains(QStringLiteral("Latitude")));
    QVERIFY(message.contains(QStringLiteral("Access denied")));
}

void TestGeoClueClient::optionalPropertyGetErrorsAreNonFatal()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    client.requestLocation(8);
    QVERIFY(client.completeToStart(QStringLiteral("/org/freedesktop/GeoClue2/Client/8")));
    QVERIFY(client.completeFromLocation(
        QStringLiteral("/org/freedesktop/GeoClue2/Location/8"), {}));

    // Description/Accuracy/Timestamp 只是增强信息：缺失/被拒绝不能让定位失败。
    QVERIFY(client.replyPropertyError(QStringLiteral("Description"),
                                      QDBusError::AccessDenied,
                                      QStringLiteral("Access denied")));
    QVERIFY(client.replyPropertyError(QStringLiteral("Accuracy"),
                                      QDBusError::AccessDenied,
                                      QStringLiteral("Access denied")));
    QVERIFY(client.replyPropertyError(QStringLiteral("Timestamp"),
                                      QDBusError::NoReply,
                                      QStringLiteral("No reply")));
    QVERIFY(client.replyProperty(QStringLiteral("Latitude"), 31.2304));
    QVERIFY(client.replyProperty(QStringLiteral("Longitude"), 121.4737));

    QCOMPARE(failed.count(), 0);
    QCOMPARE(ready.count(), 1);
    const QVariantMap location = ready.takeFirst().at(1).toMap();
    QCOMPARE(location.value(QStringLiteral("latitude")).toDouble(), 31.2304);
    QCOMPARE(location.value(QStringLiteral("longitude")).toDouble(), 121.4737);
    QCOMPARE(location.value(QStringLiteral("accuracy")).toDouble(), 0.0);
    QVERIFY(location.value(QStringLiteral("timestamp")).toLongLong() > 0);
    // 可选 Description 读取失败：键仍在，但为空串，供 QML 走离线地区兜底。
    QVERIFY(location.contains(QStringLiteral("description")));
    QCOMPARE(location.value(QStringLiteral("description")).toString(), QString());
}

void TestGeoClueClient::stalePropertyReplyDoesNotLeakIntoNewRequest()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    // 请求 A 已进入逐属性 Get（GetAll 空 map）
    client.requestLocation(1);
    QVERIFY(client.completeToStart(QStringLiteral("/org/freedesktop/GeoClue2/Client/A")));
    QVERIFY(client.completeFromLocation(
        QStringLiteral("/org/freedesktop/GeoClue2/Location/A"), {}));
    QCOMPARE(client.pendingPropertyGetCount(), 5);

    // 取消 A、开始 B：A 的 5 个属性应答仍在途
    client.cancel();
    client.requestLocation(2);
    QCOMPARE(client.registerAgentCount, 2);

    // A 的迟到属性应答：requestId 已变，必须全部丢弃
    QVERIFY(client.replyProperty(QStringLiteral("Latitude"), 1.0));
    QVERIFY(client.replyProperty(QStringLiteral("Longitude"), 2.0));
    QVERIFY(client.replyProperty(QStringLiteral("Accuracy"), 3.0));
    QVERIFY(client.replyProperty(QStringLiteral("Timestamp"), qint64(1700000400)));
    QVERIFY(client.replyProperty(QStringLiteral("Description"),
                                 QStringLiteral("Shanghai, China")));
    QCOMPARE(ready.count(), 0);
    QCOMPARE(failed.count(), 0);
    // B 仍停在 AddAgent，未被 A 的旧应答推进
    QCOMPARE(client.pendingCount(QStringLiteral("GetClient")), 0);

    // B 正常完成：新坐标不受 A 的旧值影响
    QVERIFY(client.completeToStart(QStringLiteral("/org/freedesktop/GeoClue2/Client/B")));
    QVERIFY(client.completeFromLocation(
        QStringLiteral("/org/freedesktop/GeoClue2/Location/B"),
        locationProperties(48.8566, 2.3522, 18.0, 1700000500)));

    QCOMPARE(failed.count(), 0);
    QCOMPARE(ready.count(), 1);
    const QVariantMap location = ready.takeFirst().at(1).toMap();
    QCOMPARE(location.value(QStringLiteral("latitude")).toDouble(), 48.8566);
    QCOMPARE(location.value(QStringLiteral("longitude")).toDouble(), 2.3522);
}

void TestGeoClueClient::clientLocationGetWrappedVariantIsUnderstood()
{
    FakeGeoClueClient client;
    QSignalSpy ready(&client, &GeoClueClient::locationReady);
    QSignalSpy failed(&client, &GeoClueClient::failed);

    client.requestLocation(21);
    QVERIFY(client.reply(QStringLiteral("AddAgent")));
    QVERIFY(client.reply(QStringLiteral("GetClient"),
                         {QVariant::fromValue(QDBusObjectPath(
                             QStringLiteral("/org/freedesktop/GeoClue2/Client/21")))}));
    QVERIFY(client.reply(QStringLiteral("Set"))); // DesktopId
    QVERIFY(client.reply(QStringLiteral("Set"))); // RequestedAccuracyLevel
    QVERIFY(client.reply(QStringLiteral("Start")));

    // 线上 Properties.Get 的返回是 v：对象路径会被 QDBusVariant 包一层，
    // 不能假设类型已经被摊平。
    QVERIFY(client.reply(
        QStringLiteral("Get"),
        {QVariant::fromValue(QDBusVariant(QVariant::fromValue(QDBusObjectPath(
            QStringLiteral("/org/freedesktop/GeoClue2/Location/21")))))}));
    QVERIFY(client.reply(QStringLiteral("GetAll"),
                         {locationProperties(39.9042, 116.4074, 12.0, 1700000600)}));

    QCOMPARE(failed.count(), 0);
    QCOMPARE(ready.count(), 1);
    const QVariantMap location = ready.takeFirst().at(1).toMap();
    QCOMPARE(location.value(QStringLiteral("latitude")).toDouble(), 39.9042);
    QCOMPARE(location.value(QStringLiteral("longitude")).toDouble(), 116.4074);
    QCOMPARE(location.value(QStringLiteral("timestamp")).toLongLong(),
             qint64(1700000600000));
}

QTEST_GUILESS_MAIN(TestGeoClueClient)
#include "tst_geoclueclient.moc"
