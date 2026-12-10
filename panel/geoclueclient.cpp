// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "geoclueclient.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDBusPendingCallWatcher>
#include <QDBusVariant>
#include <QDateTime>
#include <QDebug>
#include <QLoggingCategory>

#include <cmath>
#include <memory>

Q_LOGGING_CATEGORY(geoClueLog, "ds.widgettoolbar.geoclue", QtInfoMsg)

namespace {

// 把 GeoClue / D-Bus 失败映射为 QML 侧统一的错误码：
// permission-denied / unavailable / timeout / failed。
QString errorCodeFor(const QDBusError &error)
{
    switch (error.type()) {
    case QDBusError::AccessDenied:
        return QStringLiteral("permission-denied");
    case QDBusError::ServiceUnknown:
    case QDBusError::NoServer:
    case QDBusError::NoNetwork:
    case QDBusError::Disconnected:
    case QDBusError::InvalidService:
    case QDBusError::UnknownObject:
    case QDBusError::UnknownInterface:
        return QStringLiteral("unavailable");
    case QDBusError::NoReply:
    case QDBusError::Timeout:
    case QDBusError::TimedOut:
        return QStringLiteral("timeout");
    default:
        return QStringLiteral("failed");
    }
}

bool hasValidCoordinates(double latitude, double longitude)
{
    return std::isfinite(latitude) && std::isfinite(longitude)
        && latitude >= -90.0 && latitude <= 90.0
        && longitude >= -180.0 && longitude <= 180.0;
}

// 属性值在 D-Bus 上是 variant：GetAll 的 a{sv} 与部分 Qt 版本/测试注入会留下
// QDBusVariant 包装，这里统一解一层；解完可能是 QDBusArgument（Timestamp 等
// 结构体），交给调用方继续处理。
QVariant unwrapPropertyValue(const QVariant &value)
{
    if (value.userType() == qMetaTypeId<QDBusVariant>())
        return value.value<QDBusVariant>().variant();
    return value;
}

QVariant propertyValueFromGetReply(const QDBusMessage &reply)
{
    // org.freedesktop.DBus.Properties.Get 的返回签名是单个 v：真机回包只有
    // 一个参数（Qt 6 里是 QDBusVariant），不能按下标 1 取。单测 fake 也必须
    // 按线上格式只回一个参数，否则会掩盖这个错误。
    const QVariantList arguments = reply.arguments();
    if (arguments.isEmpty())
        return QVariant();
    return unwrapPropertyValue(arguments.constLast());
}

// GeoClue 的 Timestamp 属性在线上是 (tt)：秒 + 微秒（gclue-service-location.c
// 用 g_variant_new("(tt)", …) 写入）。旧代码对 GetAll 的该值直接 toLongLong，
// 对结构体永远得到 0；这里按结构体解析，同时兼容测试/旧服务直接给整数秒。
qint64 timestampSecondsFromValue(const QVariant &value)
{
    if (value.userType() == qMetaTypeId<QDBusArgument>()) {
        const QDBusArgument argument = value.value<QDBusArgument>();
        const QString signature = argument.currentSignature();
        if (signature.startsWith(QLatin1Char('('))) {
            quint64 seconds = 0;
            quint64 microseconds = 0;
            argument.beginStructure();
            argument >> seconds >> microseconds;
            argument.endStructure();
            return qint64(seconds);
        }
        if (!signature.isEmpty()) {
            quint64 seconds = 0;
            argument >> seconds;
            return qint64(seconds);
        }
        return 0;
    }
    if (value.userType() == qMetaTypeId<QVariantList>()) {
        const QVariantList parts = value.toList();
        return parts.isEmpty() ? 0 : parts.first().toLongLong();
    }
    return value.toLongLong();
}

// 逐属性 Get 的共享状态。Latitude/Longitude 是必需属性，两个都回包就
// 可以结束读取；Accuracy/Timestamp 晚到或失败都不阻塞定位。
struct LocationPropertyRead
{
    bool finished = false;
    bool latitudeResolved = false;
    bool longitudeResolved = false;
    bool latitudeOk = false;
    bool longitudeOk = false;
    double latitude = 0.0;
    double longitude = 0.0;
    double accuracy = 0.0;
    qint64 timestampSeconds = 0;
    // Location.Description 是可选属性（官方警告：并非所有定位源都提供），
    // 因此只做尽力读取：缺失、空串或读取失败都退化为空描述，绝不影响成功路径。
    QString description;
    QString failureCode;
    QString failureMessage;
};

} // namespace

GeoClueClient::GeoClueClient(QObject *parent)
    : GeoClueBackend(parent)
{
    // 单一事实来源：AddAgent 参数、Client.DesktopId 与 Agent 期望的 id 必须
    // 完全一致，否则 AuthorizeApp 的同 desktop id 校验会拒绝自己的请求。
    m_agent.setOwnDesktopId(QString::fromLatin1(kDesktopId));
}

GeoClueClient::~GeoClueClient()
{
    cancel();
    m_agent.unregisterAgent();
}

bool GeoClueClient::registerAgent(QString *error)
{
    return m_agent.registerAgent(error);
}

void GeoClueClient::setConsentGranted(bool granted)
{
    m_agent.setConsentGranted(granted);
    if (!granted) {
        // 撤销同意时立刻关闭授权窗口，避免残留的 Start 在此期间被放行。
        m_agent.setPendingAuthorization(false);
    }
}

void GeoClueClient::requestLocation(quint64 requestId)
{
    if (requestId == 0)
        return;
    if (m_requestId != 0)
        cancel();

    m_requestId = requestId;
    m_readingPath.clear();

    // AddAgent 与 GetClient 是两步：GeoClue 在 Agent 就绪前不会完成 GetClient。
    // 本地对象注册失败（总线断开/路径被占）直接归类 unavailable/failed，
    // 不进入无意义的重试。
    QString agentError;
    if (!registerAgent(&agentError)) {
        fail(requestId, QStringLiteral("unavailable"),
             QStringLiteral("failed to register GeoClue agent: %1").arg(agentError));
        return;
    }

    call(QLatin1String(kManagerPath), QLatin1String(kManagerInterface), QStringLiteral("AddAgent"),
         {QString(QLatin1String(kDesktopId))}, [this](const QDBusMessage &reply) {
             if (reply.type() == QDBusMessage::ErrorMessage) {
                 const QDBusError error(reply);
                 if (error.type() == QDBusError::AccessDenied) {
                     // 系统配置缺 conf.d 时最常见的失败：明确指向安装路径，
                     // 由上层 60s 退避避免刷日志。
                     qWarning() << "GeoClueClient: AddAgent denied for" << kDesktopId
                                << "- ensure panel/configs/50-deepin-widgettoolbar.conf is installed"
                                   " into /etc/geoclue/conf.d and geoclue restarted:"
                                << error.message();
                     fail(m_requestId, QStringLiteral("permission-denied"), error.message());
                 } else {
                     fail(m_requestId, errorCodeFor(error), error.message());
                 }
                 return;
             }
             getClient();
         });
}

void GeoClueClient::getClient()
{
    call(QLatin1String(kManagerPath), QLatin1String(kManagerInterface), QStringLiteral("GetClient"), {},
         [this](const QDBusMessage &reply) {
             if (reply.type() == QDBusMessage::ErrorMessage) {
                 const QDBusError error(reply);
                 fail(m_requestId, errorCodeFor(error), error.message());
                 return;
             }

             const QString clientPath = reply.arguments().value(0).value<QDBusObjectPath>().path();
             if (clientPath.isEmpty() || clientPath == QLatin1String("/")) {
                 fail(m_requestId, QStringLiteral("failed"),
                      QStringLiteral("GeoClue manager returned an empty client path"));
                 return;
             }
             m_clientPath = clientPath;

             // DesktopId 与 Agent 的 ownDesktopId 保持一致，供 GeoClue 在真正
             // 走 Agent 授权（flatpak 调用方）时匹配；非 flatpak 进程在上游被
             // 当作 system_app 直接放行，Agent 不参与其授权。设置失败只告警，
             // 不影响 Start（宿主侧边界始终是 Location 的 DConfig 同意）。
             setClientProperty(QStringLiteral("DesktopId"), QString(QLatin1String(kDesktopId)),
                               [this](bool ok, const QString &message) {
                                   if (m_requestId == 0)
                                       return;
                                   if (!ok) {
                                       qWarning() << "GeoClueClient: failed to set DesktopId,"
                                                  << "relying on the caller desktop id:" << message;
                                   }
                                   setClientProperty(QStringLiteral("RequestedAccuracyLevel"),
                                                     QVariant::fromValue(kRequestedAccuracyLevel),
                                                     [this](bool accuracyOk, const QString &accuracyMessage) {
                                                         if (m_requestId == 0)
                                                             return;
                                                         if (!accuracyOk) {
                                                             fail(m_requestId, QStringLiteral("failed"),
                                                                  QStringLiteral("failed to set RequestedAccuracyLevel: %1")
                                                                      .arg(accuracyMessage));
                                                             return;
                                                         }
                                                         startClient();
                                                     });
                               });
         });
}

void GeoClueClient::setClientProperty(const QString &name, const QVariant &value,
                                      std::function<void(bool, const QString &)> done)
{
    call(m_clientPath, QLatin1String(kPropertiesInterface), QStringLiteral("Set"),
         {QString(QLatin1String(kClientInterface)), name, QVariant::fromValue(QDBusVariant(value))},
         [this, done = std::move(done)](const QDBusMessage &reply) {
             if (reply.type() == QDBusMessage::ErrorMessage) {
                 const QDBusError error(reply);
                 done(false, error.message());
                 return;
             }
             done(true, QString());
         });
}

void GeoClueClient::startClient()
{
    if (!m_locationUpdatedConnected) {
        // LocationUpdated 是 GeoClue 推送位置的标准信号；先订阅再 Start，
        // 避免 Start 完成到读取属性之间漏掉第一次更新。
        //
        // 订阅时把 requestId + clientPath 固定下来（QDBusConnection 的
        // connect/disconnect 只接受 SLOT，因此在成员里保存连接代次）：
        // 旧客户端已取消/被新请求替换后，即使匹配规则移除前仍有排队信号
        // 送达，onLocationUpdated 也会因代次或路径不匹配而丢弃，绝不把旧
        // location 串进新请求。
        m_signalRequestId = m_requestId;
        m_signalClientPath = m_clientPath;
        m_locationUpdatedConnected = QDBusConnection::systemBus().connect(
            QLatin1String(kService), m_clientPath, QLatin1String(kClientInterface),
            QStringLiteral("LocationUpdated"), this,
            SLOT(onLocationUpdated(QDBusObjectPath,QDBusObjectPath)));
    }

    // 打开 Agent 的一次性授权窗口：GeoClue 只会在 Start 的应答到达前回调
    // AuthorizeApp；窗口在下面的应答处理里立即关闭，取消/失败由 stopClient()
    // 兜底关闭。撤销同意时 GeoClueClient::setConsentGranted(false) 也会关闭。
    m_agent.setPendingAuthorization(true);

    call(m_clientPath, QLatin1String(kClientInterface), QStringLiteral("Start"), {},
         [this](const QDBusMessage &reply) {
             // Start 应答（成功或失败）到达即关闭授权窗口：授权一次性有效。
             m_agent.setPendingAuthorization(false);
             if (reply.type() == QDBusMessage::ErrorMessage) {
                 const QDBusError error(reply);
                 fail(m_requestId, errorCodeFor(error), error.message());
                 return;
             }

             // Start 成功后 Location 属性通常已可用；若仍是空路径，等
             // LocationUpdated 补推（由 Location 的 8s 总超时兜底）。
             call(m_clientPath, QLatin1String(kPropertiesInterface), QStringLiteral("Get"),
                  {QString(QLatin1String(kClientInterface)), QStringLiteral("Location")},
                  [this](const QDBusMessage &getReply) {
                      if (getReply.type() == QDBusMessage::ErrorMessage) {
                          qCDebug(geoClueLog) << "GeoClueClient: failed to read Client.Location,"
                                   << "waiting for LocationUpdated:"
                                   << QDBusError(getReply).message();
                          return;
                      }
                      const QVariant locationValue =
                          unwrapPropertyValue(getReply.arguments().value(0));
                      const QString locationPath =
                          locationValue.value<QDBusObjectPath>().path();
                      maybeReadLocation(locationPath.isEmpty()
                                            ? locationValue.toString()
                                            : locationPath);
                  });
         });
}

void GeoClueClient::onLocationUpdated(const QDBusObjectPath &oldLocation, const QDBusObjectPath &newLocation)
{
    Q_UNUSED(oldLocation)
    // 迟到信号防护：订阅代次必须仍是当前请求，且信号来自当前 client。
    // 任一不符都说明这是旧请求的残留推送，直接丢弃。
    if (m_requestId == 0 || m_signalRequestId != m_requestId
        || m_signalClientPath != m_clientPath) {
        return;
    }
    maybeReadLocation(newLocation.path());
}

void GeoClueClient::maybeReadLocation(const QString &locationPath)
{
    if (m_requestId == 0)
        return;
    if (locationPath.isEmpty() || locationPath == QLatin1String("/"))
        return;
    if (locationPath == m_readingPath)
        return; // 同一个 Location 对象只读一次（属性读取与信号可能同时到达）

    m_readingPath = locationPath;
    readLocationProperties(locationPath);
}

void GeoClueClient::readLocationProperties(const QString &locationPath)
{
    // 宿主 geoclue 2.7.2 的 GClueServiceLocation 只覆写了 Get/Set 的调用方
    // 鉴权（gclue_client_info_check_bus_name），没有覆写 GetAll；GetAll 仍走
    // GDBus 默认实现，可能成功返回空 map（而不是 AccessDenied）。旧实现只读
    // GetAll，于是把合法的 Location 误判成 “GeoClue returned an invalid
    // location”（2026-12-09 13:11:43 宿主生产日志）。修复：GetAll 只当快速
    // 路径，失败、缺 Latitude/Longitude 或坐标越界都回退逐属性 Get。
    call(locationPath, QLatin1String(kPropertiesInterface), QStringLiteral("GetAll"),
         {QString(QLatin1String(kLocationInterface))},
         [this, locationPath](const QDBusMessage &reply) {
             if (m_requestId == 0 || m_readingPath != locationPath)
                 return; // 旧请求/旧 Location 的迟到应答

             if (reply.type() == QDBusMessage::ErrorMessage) {
                 const QDBusError error(reply);
                 qCDebug(geoClueLog) << "GeoClueClient: Location.GetAll failed, falling back to"
                          << "per-property Get:" << error.name() << error.message();
                 readLocationPropertiesByGet(locationPath);
                 return;
             }

             const QVariantMap properties = reply.arguments().value(0).toMap();
             bool latitudeOk = false;
             bool longitudeOk = false;
             const double latitude = unwrapPropertyValue(
                 properties.value(QStringLiteral("Latitude"))).toDouble(&latitudeOk);
             const double longitude = unwrapPropertyValue(
                 properties.value(QStringLiteral("Longitude"))).toDouble(&longitudeOk);
             if (latitudeOk && longitudeOk && hasValidCoordinates(latitude, longitude)) {
                 // Description 是可选的人类可读地名（如 "Beijing, China"），
                 // 宿主源可能返回空串甚至缺失；这里统一收敛成去首尾空白、
                 // 折叠内部换行的字符串，QML 侧再决定是否用离线地区兜底。
                 const QString description = unwrapPropertyValue(
                     properties.value(QStringLiteral("Description"))).toString().simplified();
                 finishLocation(
                     latitude, longitude,
                     unwrapPropertyValue(properties.value(QStringLiteral("Accuracy"))).toDouble(),
                     timestampSecondsFromValue(properties.value(QStringLiteral("Timestamp"))),
                     description);
                 return;
             }

             qCDebug(geoClueLog) << "GeoClueClient: Location.GetAll returned no usable coordinates"
                      << "(properties:" << properties.size()
                      << "), falling back to per-property Get";
             readLocationPropertiesByGet(locationPath);
         });
}

void GeoClueClient::readLocationPropertiesByGet(const QString &locationPath)
{
    const auto state = std::make_shared<LocationPropertyRead>();

    const auto finishIfReady = [this, locationPath, state]() {
        if (state->finished || m_requestId == 0 || m_readingPath != locationPath)
            return;
        if (!state->latitudeResolved || !state->longitudeResolved)
            return;

        state->finished = true;
        if (!state->latitudeOk || !state->longitudeOk
            || !hasValidCoordinates(state->latitude, state->longitude)) {
            // 必需属性失败用 D-Bus 错误映射（保持错误码语义不回归）；
            // 回包成功但坐标非法时仍是原来的 "invalid location"。
            fail(m_requestId,
                 state->failureCode.isEmpty() ? QStringLiteral("failed")
                                              : state->failureCode,
                 state->failureMessage.isEmpty()
                     ? QStringLiteral("GeoClue returned an invalid location")
                     : state->failureMessage);
            return;
        }

        finishLocation(state->latitude, state->longitude, state->accuracy,
                       state->timestampSeconds, state->description);
    };

    const auto readProperty = [this, locationPath, state, finishIfReady](const QString &name) {
        call(locationPath, QLatin1String(kPropertiesInterface), QStringLiteral("Get"),
             {QString(QLatin1String(kLocationInterface)), name},
             [this, locationPath, state, finishIfReady, name](const QDBusMessage &reply) {
                 // 请求代次由 call() 校验；这里再确认仍在读取同一个 Location，
                 // 防止 LocationUpdated 换路径后旧对象的属性串入。
                 if (state->finished || m_requestId == 0 || m_readingPath != locationPath)
                     return;

                 const bool required = name == QLatin1String("Latitude")
                     || name == QLatin1String("Longitude");
                 if (reply.type() == QDBusMessage::ErrorMessage) {
                     const QDBusError error(reply);
                     if (required && state->failureCode.isEmpty()) {
                         state->failureCode = errorCodeFor(error);
                         state->failureMessage =
                             QStringLiteral("failed to read GeoClue location %1: %2")
                                 .arg(name, error.message());
                     }
                     if (name == QLatin1String("Latitude"))
                         state->latitudeResolved = true;
                     else if (name == QLatin1String("Longitude"))
                         state->longitudeResolved = true;
                 } else {
                     const QVariant value = propertyValueFromGetReply(reply);
                     if (name == QLatin1String("Latitude")) {
                         state->latitudeResolved = true;
                         state->latitude = value.toDouble(&state->latitudeOk);
                     } else if (name == QLatin1String("Longitude")) {
                         state->longitudeResolved = true;
                         state->longitude = value.toDouble(&state->longitudeOk);
                     } else if (name == QLatin1String("Accuracy")) {
                         bool accuracyOk = false;
                         const double accuracy = value.toDouble(&accuracyOk);
                         state->accuracy = accuracyOk ? accuracy : 0.0;
                     } else if (name == QLatin1String("Timestamp")) {
                         state->timestampSeconds = timestampSecondsFromValue(value);
                     } else if (name == QLatin1String("Description")) {
                         // 可选属性：任何类型/空值都安全退化为空描述。
                         state->description = value.toString().simplified();
                     }
                 }
                 finishIfReady();
             });
    };

    // 五个属性一起发，避免串行等待；必需属性一到齐就完成，可选属性不阻塞。
    // 先发可选属性（Description/Accuracy/Timestamp）、后发 Latitude/Longitude：
    // D-Bus 对同一连接保证按序处理与应答，这样必需属性回包时可选属性通常已经
    // 到达，完成请求时能带上真实描述/精度/时间，而不是退化成空描述或本机时间。
    // Description 读取失败只记 debug（不设置 failureCode），保持请求成功语义。
    readProperty(QStringLiteral("Description"));
    readProperty(QStringLiteral("Accuracy"));
    readProperty(QStringLiteral("Timestamp"));
    readProperty(QStringLiteral("Latitude"));
    readProperty(QStringLiteral("Longitude"));
}

void GeoClueClient::finishLocation(double latitude, double longitude, double accuracy,
                                   qint64 timestampSeconds, const QString &description)
{
    // GeoClue 的 Timestamp 是 Unix 秒，统一换算成毫秒 epoch，
    // QML 侧可直接 new Date(timestamp)；缺失时用本机接收时间。
    const qint64 timestampMs = timestampSeconds > 0
        ? timestampSeconds * 1000
        : QDateTime::currentMSecsSinceEpoch();

    QVariantMap location;
    location.insert(QStringLiteral("latitude"), latitude);
    location.insert(QStringLiteral("longitude"), longitude);
    location.insert(QStringLiteral("accuracy"), accuracy);
    location.insert(QStringLiteral("timestamp"), timestampMs);
    location.insert(QStringLiteral("source"), QStringLiteral("geoclue"));
    // 始终带 description 键（可为空串），让 QML 侧无需区分“键缺失/空值”，
    // 归一化契约稳定；Location 层会原样透传，不改变既有 source/timestamp。
    location.insert(QStringLiteral("description"), description);
    finishSuccess(location);
}

void GeoClueClient::finishSuccess(const QVariantMap &location)
{
    const quint64 requestId = m_requestId;
    if (requestId == 0)
        return;

    stopClient();
    resetRequest();
    Q_EMIT locationReady(requestId, location);
}

void GeoClueClient::cancel()
{
    if (m_requestId == 0)
        return;

    stopClient();
    resetRequest();
}

void GeoClueClient::stopClient()
{
    // 取消/失败/成功路径都会经过这里：确保不会遗留打开的授权窗口。
    m_agent.setPendingAuthorization(false);

    if (m_locationUpdatedConnected) {
        QDBusConnection::systemBus().disconnect(
            QLatin1String(kService), m_clientPath, QLatin1String(kClientInterface),
            QStringLiteral("LocationUpdated"), this,
            SLOT(onLocationUpdated(QDBusObjectPath,QDBusObjectPath)));
        m_locationUpdatedConnected = false;
    }
    m_signalRequestId = 0;
    m_signalClientPath.clear();

    if (!m_clientPath.isEmpty()) {
        // 尽力停止客户端，避免 GeoClue 在我们不再需要时继续定位耗电。
        // 用 send() 不等应答，不阻塞退出/授权撤销路径。
        QDBusMessage stop = QDBusMessage::createMethodCall(
            QLatin1String(kService), m_clientPath, QLatin1String(kClientInterface), QStringLiteral("Stop"));
        QDBusConnection::systemBus().send(stop);
        m_clientPath.clear();
    }
}

void GeoClueClient::resetRequest()
{
    m_requestId = 0;
    m_readingPath.clear();
}

void GeoClueClient::fail(quint64 requestId, const QString &errorCode, const QString &message)
{
    if (requestId == 0 || requestId != m_requestId)
        return; // 迟到/已取消的应答：丢弃

    stopClient();
    resetRequest();
    qWarning() << "GeoClueClient: location request failed:" << errorCode << message;
    Q_EMIT failed(requestId, errorCode, message);
}

void GeoClueClient::call(const QString &path, const QString &interface, const QString &method,
                         const QVariantList &args, ReplyHandler handler)
{
    if (m_requestId == 0)
        return;

    QDBusMessage message = QDBusMessage::createMethodCall(QLatin1String(kService), path, interface, method);
    message.setArguments(args);

    // 捕获发起调用时的请求代次：取消后新请求开始时 requestId 已变，
    // 旧应答若只检查 m_requestId == 0 会通过检查并继续执行旧 handler，
    // 把旧 client/location 串进新请求（t1 审阅发现的并发竞态）。校验
    // 放在 call() 而不是传输层，单元测试替换 dispatchCall() 也无法绕过。
    const quint64 callRequestId = m_requestId;
    dispatchCall(message, m_callTimeoutMs,
                 [this, handler = std::move(handler), callRequestId](const QDBusMessage &reply) {
                     if (m_requestId == 0 || m_requestId != callRequestId)
                         return;
                     if (handler)
                         handler(reply);
                 });
}

bool GeoClueClient::dispatchCall(const QDBusMessage &message, int timeoutMs, ReplyHandler handler)
{
    const QDBusPendingCall pending = QDBusConnection::systemBus().asyncCall(message, timeoutMs);
    auto *watcher = new QDBusPendingCallWatcher(pending, this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [watcher, handler = std::move(handler)](QDBusPendingCallWatcher *) {
                watcher->deleteLater();
                if (handler)
                    handler(watcher->reply());
            });
    return true;
}
