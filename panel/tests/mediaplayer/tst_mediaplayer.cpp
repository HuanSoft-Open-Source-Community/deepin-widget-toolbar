// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// MediaPlayer（MPRIS 代理）隔离回归测试。
//
// 在 dbus-run-session 的私有会话总线上注册一个 org.mpris.MediaPlayer2.fake
// 虚拟对象，刻意复刻 Ter-Music 的属性行为：
//   * Properties.GetAll 返回的播放器属性里没有 Position；
//   * 换曲时只发 Metadata（PropertiesChanged），不发 Seeked，也不发 Position。
// 以此验证代理在换曲时立即归零、异步 Properties.Get("Position") 重查，
// 以及过期回复丢弃等竞态防护。

#include "mediaplayer.h"
#include "mediaplayerregistry.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusVariant>
#include <QDBusVirtualObject>
#include <QDebug>
#include <QSignalSpy>
#include <QTest>
#include <QVariantMap>

namespace {

constexpr auto kService = "org.mpris.MediaPlayer2.fake";
constexpr auto kService2 = "org.mpris.MediaPlayer2.fake2";
constexpr auto kService3 = "org.mpris.MediaPlayer2.fake3";
constexpr auto kObjectPath = "/org/mpris/MediaPlayer2";
constexpr auto kRootInterface = "org.mpris.MediaPlayer2";
constexpr auto kPlayerInterface = "org.mpris.MediaPlayer2.Player";
constexpr auto kPropertiesInterface = "org.freedesktop.DBus.Properties";

// org.freedesktop.DBus.RequestName 的标志位（D-Bus 规范）。
// Qt 6 的 QDBusConnection::registerService 没有替换语义，测试同名服务
// 无缝交接时必须直接向总线守护进程申请名字。
constexpr quint32 kAllowReplacement = 0x1;
constexpr quint32 kReplaceExisting = 0x2;
// DO_NOT_QUEUE：被替换/释放后名字直接变空，避免旧进程排在队列里自动夺回，
// 这样“同名服务重启”在总线上表现为可预测的 owner 交接或服务消失。
constexpr quint32 kDoNotQueue = 0x4;
constexpr quint32 kRequestFlags = kAllowReplacement | kDoNotQueue;
constexpr quint32 kReplaceFlags = kReplaceExisting | kAllowReplacement | kDoNotQueue;

// 注意：moc 解析源码时不支持 C++11 原始字符串字面量（会把后续类定义
// 吞进字符串而报 "No relevant classes found"），因此这里用普通字符串拼接。
constexpr const char kIntrospectionXml[] =
    "<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\"\n"
    " \"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">\n"
    "<node>\n"
    "  <interface name=\"org.freedesktop.DBus.Properties\">\n"
    "    <method name=\"Get\">\n"
    "      <arg direction=\"in\" type=\"s\"/>\n"
    "      <arg direction=\"in\" type=\"s\"/>\n"
    "      <arg direction=\"out\" type=\"v\"/>\n"
    "    </method>\n"
    "    <method name=\"GetAll\">\n"
    "      <arg direction=\"in\" type=\"s\"/>\n"
    "      <arg direction=\"out\" type=\"a{sv}\"/>\n"
    "    </method>\n"
    "    <signal name=\"PropertiesChanged\">\n"
    "      <arg type=\"s\"/>\n"
    "      <arg type=\"a{sv}\"/>\n"
    "      <arg type=\"as\"/>\n"
    "    </signal>\n"
    "  </interface>\n"
    "  <interface name=\"org.mpris.MediaPlayer2\">\n"
    "    <property name=\"Identity\" type=\"s\" access=\"read\"/>\n"
    "  </interface>\n"
    "  <interface name=\"org.mpris.MediaPlayer2.Player\">\n"
    "    <method name=\"SetPosition\">\n"
    "      <arg direction=\"in\" type=\"o\"/>\n"
    "      <arg direction=\"in\" type=\"x\"/>\n"
    "    </method>\n"
    "    <method name=\"Seek\">\n"
    "      <arg direction=\"in\" type=\"x\"/>\n"
    "    </method>\n"
    "    <method name=\"PlayPause\"/>\n"
    "    <method name=\"Next\"/>\n"
    "    <method name=\"Previous\"/>\n"
    "    <signal name=\"Seeked\">\n"
    "      <arg type=\"x\"/>\n"
    "    </signal>\n"
    "  </interface>\n"
    "</node>\n";

// 伪造播放器。使用 QDBusVirtualObject 统一承载 Properties.Get/GetAll、
// Player 方法与 Introspect，这样不会漏答 registry/代理实际调用到的接口
// （registry 还会异步读取 org.mpris.MediaPlayer2.Identity）。
class FakeMprisPlayer : public QDBusVirtualObject
{
public:
    explicit FakeMprisPlayer(const QString &service, const QString &connectionName,
                             QObject *parent = nullptr)
        : QDBusVirtualObject(parent)
        , m_service(service)
        // 使用独立于 MediaPlayer 代理的 D-Bus 连接，避免 Qt 把同进程调用
        // 优化成 local-loop（local-loop 不支持延迟回复，无法模拟迟到回复）。
        , m_bus(QDBusConnection::connectToBus(
              QDBusConnection::SessionBus, connectionName))
    {
    }

    QDBusConnection bus() const { return m_bus; }
    QString service() const { return m_service; }

    QString introspect(const QString &path) const override
    {
        Q_UNUSED(path)
        return QString::fromLatin1(kIntrospectionXml);
    }

    bool handleMessage(const QDBusMessage &message,
                       const QDBusConnection &connection) override
    {
        if (message.type() != QDBusMessage::MethodCallMessage)
            return false;

        if (message.interface() == QLatin1String(kPropertiesInterface)) {
            if (message.member() == QLatin1String("Get"))
                return handlePropertyGet(message, connection);
            if (message.member() == QLatin1String("GetAll"))
                return handlePropertyGetAll(message, connection);
            return false;
        }

        if (message.interface() == QLatin1String(kPlayerInterface))
            return handlePlayerMethod(message, connection);

        if (message.interface() == QLatin1String("org.freedesktop.DBus.Introspectable")
            && message.member() == QLatin1String("Introspect")) {
            connection.send(message.createReply(QString::fromLatin1(kIntrospectionXml)));
            return true;
        }

        if (message.interface() == QLatin1String("org.freedesktop.DBus.Peer")) {
            if (message.member() == QLatin1String("Ping"))
                connection.send(message.createReply());
            else
                connection.send(message.createReply(QStringLiteral("0123456789abcdef0123456789abcdef")));
            return true;
        }

        connection.send(message.createErrorReply(
            QDBusError::UnknownMethod, QStringLiteral("unsupported method")));
        return true;
    }

    void setTrack(const QString &title, const QString &trackId, qint64 lengthMs)
    {
        m_title = title;
        m_trackId = trackId;
        m_lengthMs = lengthMs;
    }

    void setPlaybackStatus(const QString &status) { m_playbackStatus = status; }
    void setPositionMs(qint64 positionMs) { m_positionMs = positionMs; }
    void setCanSeek(bool canSeek) { m_canSeek = canSeek; }
    void setCanControl(bool canControl) { m_canControl = canControl; }
    void setHoldPositionReplies(bool hold) { m_holdPositionReplies = hold; }
    void setHoldGetAllReplies(bool hold) { m_holdGetAllReplies = hold; }
    void setFailPositionGet(bool fail) { m_failPositionGet = fail; }
    void setMalformedPosition(bool malformed) { m_malformedPosition = malformed; }
    // 前 count 次 Properties.GetAll 返回错误（用于失败锁存/退避重试回归）。
    // 失败优先于 hold：先消费失败次数，再决定是否扣留回复。
    void setFailNextGetAllCount(int count,
                                QDBusError::ErrorType type = QDBusError::Failed)
    {
        m_failNextGetAllCount = count;
        m_getAllErrorType = type;
    }
    void setIdentity(const QString &identity) { m_identity = identity; }
    void setIdentityError(bool fail) { m_identityError = fail; }
    // 直接向总线守护进程申请/释放 well-known 名。Qt 6 的
    // QDBusConnection::registerService 没有 REPLACE_EXISTING 语义，
    // 模拟“同名服务重启/无缝交接”必须走原始 RequestName。
    // flags: kRequestFlags（首次注册）/ kReplaceFlags（同名接管）。
    bool requestName(quint32 flags)
    {
        QDBusMessage call = QDBusMessage::createMethodCall(
            QStringLiteral("org.freedesktop.DBus"),
            QStringLiteral("/org/freedesktop/DBus"),
            QStringLiteral("org.freedesktop.DBus"),
            QStringLiteral("RequestName"));
        call << m_service << flags;
        const QDBusMessage reply = m_bus.call(call, QDBus::Block, 5000);
        if (reply.type() != QDBusMessage::ReplyMessage || reply.arguments().isEmpty())
            return false;
        const uint result = reply.arguments().at(0).toUInt();
        return result == 1 || result == 4; // PRIMARY_OWNER / ALREADY_OWNER
    }
    bool releaseName()
    {
        QDBusMessage call = QDBusMessage::createMethodCall(
            QStringLiteral("org.freedesktop.DBus"),
            QStringLiteral("/org/freedesktop/DBus"),
            QStringLiteral("org.freedesktop.DBus"),
            QStringLiteral("ReleaseName"));
        call << m_service;
        const QDBusMessage reply = m_bus.call(call, QDBus::Block, 5000);
        return reply.type() == QDBusMessage::ReplyMessage;
    }
    void clearMethodLog() { m_methodLog.clear(); }
    void clearHeldPositionCalls() { m_heldPositionCalls.clear(); }
    void clearHeldGetAllCalls() { m_heldGetAllCalls.clear(); }
    void resetCounters()
    {
        m_getAllCount = 0;
        m_getPositionCount = 0;
    }

    int getAllCount() const { return m_getAllCount; }
    int getPositionCount() const { return m_getPositionCount; }
    int heldPositionCalls() const { return m_heldPositionCalls.size(); }
    int heldGetAllCalls() const { return m_heldGetAllCalls.size(); }
    QStringList methodLog() const { return m_methodLog; }

    void emitPropertiesChanged(const QVariantMap &changed)
    {
        QDBusMessage signal = QDBusMessage::createSignal(
            QLatin1String(kObjectPath), QLatin1String(kPropertiesInterface),
            QStringLiteral("PropertiesChanged"));
        QVariantList arguments;
        arguments << QString::fromLatin1(kPlayerInterface)
                  << QVariant::fromValue(changed)
                  << QStringList();
        signal.setArguments(arguments);
        m_bus.send(signal);
    }

    // 换曲：只更新 Metadata 并发 PropertiesChanged，与 Ter-Music 一致。
    void emitMetadataOnly(const QString &title, const QString &trackId, qint64 lengthMs)
    {
        setTrack(title, trackId, lengthMs);
        QVariantMap changed;
        changed.insert(QStringLiteral("Metadata"), metadataMap());
        emitPropertiesChanged(changed);
    }

    // 同批携带 Metadata 与 Position（部分播放器会这样补发）。
    void emitMetadataAndPosition(const QString &title, const QString &trackId,
                                 qint64 lengthMs, qint64 positionMs)
    {
        setTrack(title, trackId, lengthMs);
        m_positionMs = positionMs;
        QVariantMap changed;
        changed.insert(QStringLiteral("Metadata"), metadataMap());
        changed.insert(QStringLiteral("Position"),
                       QVariant::fromValue<qlonglong>(positionMs * 1000));
        emitPropertiesChanged(changed);
    }

    // 清空曲目：Metadata 里没有 trackid，title/artist 均为空。
    void emitEmptyMetadata()
    {
        m_title.clear();
        m_artist.clear();
        m_trackId.clear();
        m_lengthMs = 0;
        m_positionMs = 0;
        QVariantMap metadata;
        metadata.insert(QStringLiteral("xesam:title"), QString());
        metadata.insert(QStringLiteral("xesam:artist"), QStringList());
        QVariantMap changed;
        changed.insert(QStringLiteral("Metadata"), metadata);
        emitPropertiesChanged(changed);
    }

    void emitSeeked(qint64 positionMs)
    {
        m_positionMs = positionMs;
        QDBusMessage signal = QDBusMessage::createSignal(
            QLatin1String(kObjectPath), QLatin1String(kPlayerInterface),
            QStringLiteral("Seeked"));
        signal << QVariant::fromValue<qlonglong>(positionMs * 1000);
        m_bus.send(signal);
    }

    // 释放被扣留的 Position 回复，positionMs 由测试指定，模拟迟到/过期回复。
    // 若 fake 处于 malformed 模式，则释放一个 v<string> 的畸形回复，
    // 便于确定性地验证代理的 !ok 丢弃分支（成功、无 emit、不改进度）。
    bool releaseHeldPositionReply(int index, qint64 positionMs)
    {
        if (index < 0 || index >= m_heldPositionCalls.size())
            return false;
        const QDBusMessage call = m_heldPositionCalls.at(index);
        const QVariant value = m_malformedPosition
            ? QVariant(QStringLiteral("not-a-position"))
            : QVariant::fromValue<qlonglong>(positionMs * 1000);
        m_bus.send(call.createReply(QVariant::fromValue(QDBusVariant(value))));
        return true;
    }

    // 释放被扣留的 GetAll 成功回复（携带当前 fake 的状态，用于跨服务迟到场景）。
    bool releaseHeldGetAllReply(int index)
    {
        if (index < 0 || index >= m_heldGetAllCalls.size())
            return false;
        const QDBusMessage call = m_heldGetAllCalls.at(index);
        m_bus.send(call.createReply(QVariant::fromValue(playerProperties())));
        return true;
    }

    // 释放被扣留的 GetAll 错误回复：旧服务的失败不能把新服务状态 reset 掉。
    bool releaseHeldGetAllError(int index)
    {
        if (index < 0 || index >= m_heldGetAllCalls.size())
            return false;
        const QDBusMessage call = m_heldGetAllCalls.at(index);
        m_bus.send(call.createErrorReply(QDBusError::Failed,
                                         QStringLiteral("GetAll delayed failure")));
        return true;
    }

private:
    QVariantMap metadataMap() const
    {
        QVariantMap metadata;
        metadata.insert(QStringLiteral("mpris:trackid"),
                        QVariant::fromValue(QDBusObjectPath(m_trackId)));
        metadata.insert(QStringLiteral("mpris:length"),
                        QVariant::fromValue<qlonglong>(m_lengthMs * 1000));
        metadata.insert(QStringLiteral("xesam:title"), m_title);
        metadata.insert(QStringLiteral("xesam:artist"), QStringList{m_artist});
        return metadata;
    }

    QVariantMap playerProperties() const
    {
        // 与 Ter-Music 的 append_player_properties() 一致：不包含 Position。
        QVariantMap properties;
        properties.insert(QStringLiteral("PlaybackStatus"), m_playbackStatus);
        properties.insert(QStringLiteral("Metadata"), metadataMap());
        properties.insert(QStringLiteral("Rate"), 1.0);
        properties.insert(QStringLiteral("CanSeek"), m_canSeek);
        properties.insert(QStringLiteral("CanControl"), m_canControl);
        properties.insert(QStringLiteral("CanGoNext"), false);
        properties.insert(QStringLiteral("CanGoPrevious"), false);
        properties.insert(QStringLiteral("CanPlay"), true);
        properties.insert(QStringLiteral("CanPause"), true);
        return properties;
    }

    QVariant playerProperty(const QString &name) const
    {
        if (name == QLatin1String("PlaybackStatus"))
            return m_playbackStatus;
        if (name == QLatin1String("Metadata"))
            return metadataMap();
        if (name == QLatin1String("Rate"))
            return 1.0;
        if (name == QLatin1String("CanSeek"))
            return m_canSeek;
        if (name == QLatin1String("CanControl"))
            return m_canControl;
        if (name == QLatin1String("CanGoNext"))
            return false;
        if (name == QLatin1String("CanGoPrevious"))
            return false;
        if (name == QLatin1String("CanPlay"))
            return true;
        if (name == QLatin1String("CanPause"))
            return true;
        return QVariant();
    }

    bool handlePropertyGet(const QDBusMessage &message, const QDBusConnection &connection)
    {
        if (message.arguments().size() < 2) {
            connection.send(message.createErrorReply(
                QDBusError::InvalidArgs, QStringLiteral("missing arguments")));
            return true;
        }
        const QString interfaceName = message.arguments().at(0).toString();
        const QString propertyName = message.arguments().at(1).toString();

        QVariant value;
        if (interfaceName == QLatin1String(kPlayerInterface)) {
            if (propertyName == QLatin1String("Position")) {
                ++m_getPositionCount;
                if (m_failPositionGet) {
                    connection.send(message.createErrorReply(
                        QDBusError::Failed, QStringLiteral("Position unavailable")));
                    return true;
                }
                if (m_holdPositionReplies) {
                    m_heldPositionCalls.append(QDBusMessage(message));
                    return true;
                }
                if (m_malformedPosition) {
                    // v<string>：类型合法但不是整数微秒，代理必须丢弃。
                    value = QStringLiteral("not-a-position");
                } else {
                    value = QVariant::fromValue<qlonglong>(m_positionMs * 1000);
                }
            } else {
                value = playerProperty(propertyName);
            }
        } else if (interfaceName == QLatin1String(kRootInterface)) {
            if (propertyName == QLatin1String("Identity")) {
                if (m_identityError) {
                    connection.send(message.createErrorReply(
                        QDBusError::ServiceUnknown,
                        QStringLiteral("Identity temporarily unavailable")));
                    return true;
                }
                value = m_identity;
            }
        } else {
            connection.send(message.createErrorReply(
                QDBusError::UnknownInterface, QStringLiteral("unknown interface")));
            return true;
        }

        if (!value.isValid()) {
            connection.send(message.createErrorReply(
                QDBusError::UnknownProperty, QStringLiteral("unknown property")));
            return true;
        }
        connection.send(message.createReply(
            QVariant::fromValue(QDBusVariant(value))));
        return true;
    }

    bool handlePropertyGetAll(const QDBusMessage &message, const QDBusConnection &connection)
    {
        QVariantMap properties;
        const QString interfaceName = message.arguments().value(0).toString();
        if (interfaceName == QLatin1String(kPlayerInterface)) {
            ++m_getAllCount;
            if (m_failNextGetAllCount > 0) {
                --m_failNextGetAllCount;
                connection.send(message.createErrorReply(
                    m_getAllErrorType, QStringLiteral("forced GetAll failure")));
                return true;
            }
            if (m_holdGetAllReplies) {
                m_heldGetAllCalls.append(QDBusMessage(message));
                return true;
            }
            properties = playerProperties();
        } else if (interfaceName == QLatin1String(kRootInterface)) {
            if (m_identityError) {
                connection.send(message.createErrorReply(
                    QDBusError::ServiceUnknown,
                    QStringLiteral("Identity temporarily unavailable")));
                return true;
            }
            properties.insert(QStringLiteral("Identity"), m_identity);
        }
        connection.send(message.createReply(QVariant::fromValue(properties)));
        return true;
    }

    bool handlePlayerMethod(const QDBusMessage &message, const QDBusConnection &connection)
    {
        if (message.member() == QLatin1String("SetPosition")
            && message.arguments().size() >= 2) {
            const QDBusObjectPath path = message.arguments().at(0).value<QDBusObjectPath>();
            m_methodLog.append(QStringLiteral("SetPosition:%1:%2")
                                   .arg(path.path())
                                   .arg(message.arguments().at(1).toLongLong()));
        } else if (message.member() == QLatin1String("Seek")
                   && message.arguments().size() >= 1) {
            m_methodLog.append(QStringLiteral("Seek:%1")
                                   .arg(message.arguments().at(0).toLongLong()));
        } else if (message.member() == QLatin1String("PlayPause")) {
            m_methodLog.append(QStringLiteral("PlayPause"));
        } else if (message.member() == QLatin1String("Next")) {
            m_methodLog.append(QStringLiteral("Next"));
        } else if (message.member() == QLatin1String("Previous")) {
            m_methodLog.append(QStringLiteral("Previous"));
        } else {
            connection.send(message.createErrorReply(
                QDBusError::UnknownMethod, QStringLiteral("unsupported player method")));
            return true;
        }
        connection.send(message.createReply());
        return true;
    }

    QString m_service;
    QDBusConnection m_bus;
    QString m_title = QStringLiteral("Track A");
    QString m_artist = QStringLiteral("Artist");
    QString m_trackId = QStringLiteral("/org/example/track/1");
    qint64 m_lengthMs = 180000;
    qint64 m_positionMs = 120000;
    QString m_playbackStatus = QStringLiteral("Paused");
    bool m_canSeek = true;
    bool m_canControl = true;
    bool m_holdPositionReplies = false;
    bool m_holdGetAllReplies = false;
    bool m_failPositionGet = false;
    bool m_malformedPosition = false;
    int m_failNextGetAllCount = 0;
    QDBusError::ErrorType m_getAllErrorType = QDBusError::Failed;
    bool m_identityError = false;
    QString m_identity = QStringLiteral("Fake MPRIS Player");
    int m_getAllCount = 0;
    int m_getPositionCount = 0;
    QStringList m_methodLog;
    QList<QDBusMessage> m_heldPositionCalls;
    QList<QDBusMessage> m_heldGetAllCalls;
};

} // namespace

class TestMediaPlayer : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    void initialPositionIsFetched();
    void pausedTrackChangeResetsToZero();
    void playingTrackChangeAdvancesFromNewPosition();
    void rapidTrackChangeDropsStaleReply();
    void seekedUpdatesPositionAndInvalidatesQuery();
    void seekUpdatesPositionOptimistically();
    void positionGetFailureKeepsZero();
    void inlinePositionWinsOverMetadataReset();
    void crossServiceLateGetAllSuccessIsIgnored();
    void crossServiceLateGetAllErrorIsIgnored();
    void positionGetTimeoutDegradesToZero();
    void malformedPositionVariantIsIgnored();
    void emptyMetadataClearsTrackWithoutQuery();
    void sameTrackShorterLengthClampsAndKeepsQuery();
    void statusOnlyAfterResetDoesNotJump();

    // 以下为「GetAll 失败/服务重启后与 D-Bus 失联」的回归用例。
    void getAllFailureRetriesWithBackoff();
    void signalRecoveryAfterGetAllFailure();
    void getAllTimeoutFailsOver();
    void sameNameOwnerChangeRefetches();
    void refreshRecoversFromFailureLock();
    void refreshFailureKeepsTrack();
    void serviceUnknownDoesNotRetryStorm();
    void registryIdentityRefreshOnOwnerChange();

private:
    FakeMprisPlayer *m_fake = nullptr;
    FakeMprisPlayer *m_fake2 = nullptr;
    // 与 m_fake 同名的“重启后进程”：初始只注册对象路径，不持有总线名，
    // 由用例用 REPLACE_EXISTING 无缝接管 kService。
    FakeMprisPlayer *m_fakeRestart = nullptr;
    // 注册表用例专用的第三个播放器（两次交接复用两条独立连接）。
    FakeMprisPlayer *m_fake3 = nullptr;
    FakeMprisPlayer *m_fake3b = nullptr;
    // 当前持有 kService 的 fake，便于 init() 把状态复原。
    FakeMprisPlayer *m_serviceOwner = nullptr;
    MediaPlayers *m_registry = nullptr;
};

void TestMediaPlayer::initTestCase()
{
    QVERIFY2(QDBusConnection::sessionBus().isConnected(),
             "需要 dbus-run-session 提供的隔离会话总线");

    QVERIFY(QDBusConnection::sessionBus().isConnected());
    m_fake = new FakeMprisPlayer(QString::fromLatin1(kService),
                                 QStringLiteral("mediaplayer-test-fake"), this);
    QVERIFY(m_fake->bus().isConnected());
    QVERIFY(m_fake->bus().registerVirtualObject(
        QLatin1String(kObjectPath), m_fake, QDBusConnection::SubPath));
    // 用 RequestName(ALLOW_REPLACEMENT) 而不是 registerService：后者不允许
    // 同名服务被无缝替换，无法覆盖“服务重启”场景。
    QVERIFY(m_fake->requestName(kRequestFlags));
    m_serviceOwner = m_fake;

    m_fake2 = new FakeMprisPlayer(QString::fromLatin1(kService2),
                                  QStringLiteral("mediaplayer-test-fake2"), this);
    QVERIFY(m_fake2->bus().isConnected());
    QVERIFY(m_fake2->bus().registerVirtualObject(
        QLatin1String(kObjectPath), m_fake2, QDBusConnection::SubPath));
    QVERIFY(m_fake2->requestName(kRequestFlags));

    // 同名重启进程：对象路径先注册好，等用例里接管总线名。
    m_fakeRestart = new FakeMprisPlayer(QString::fromLatin1(kService),
                                        QStringLiteral("mediaplayer-test-fake-restart"), this);
    QVERIFY(m_fakeRestart->bus().isConnected());
    QVERIFY(m_fakeRestart->bus().registerVirtualObject(
        QLatin1String(kObjectPath), m_fakeRestart, QDBusConnection::SubPath));

    // 注册表 owner 变化用例：两条独立连接争夺同一个 kService3。
    m_fake3 = new FakeMprisPlayer(QString::fromLatin1(kService3),
                                  QStringLiteral("mediaplayer-test-fake3"), this);
    QVERIFY(m_fake3->bus().isConnected());
    QVERIFY(m_fake3->bus().registerVirtualObject(
        QLatin1String(kObjectPath), m_fake3, QDBusConnection::SubPath));
    m_fake3b = new FakeMprisPlayer(QString::fromLatin1(kService3),
                                   QStringLiteral("mediaplayer-test-fake3b"), this);
    QVERIFY(m_fake3b->bus().isConnected());
    QVERIFY(m_fake3b->bus().registerVirtualObject(
        QLatin1String(kObjectPath), m_fake3b, QDBusConnection::SubPath));

    m_registry = new MediaPlayers(this);
    QTRY_VERIFY_WITH_TIMEOUT(m_registry->serviceNames().contains(QLatin1String(kService)), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(m_registry->serviceNames().contains(QLatin1String(kService2)), 5000);
    // 保证 A 是活跃播放器（ListNames 顺序不保证）。
    m_fake->emitPropertiesChanged(QVariantMap());
    QTRY_COMPARE_WITH_TIMEOUT(m_registry->activeService(), QString::fromLatin1(kService), 5000);
}

void TestMediaPlayer::cleanupTestCase()
{
    delete m_registry;
    m_registry = nullptr;
    // QDBusConnection 没有 unregisterVirtualObject API，虚拟对象随连接销毁；
    // 这里释放 well-known 名，便于同一总线上重复运行（非 owner 的释放会
    // 返回 NOT_OWNER，忽略即可）。
    (void)m_fake->releaseName();
    (void)m_fake2->releaseName();
    (void)m_fakeRestart->releaseName();
    (void)m_fake3->releaseName();
    (void)m_fake3b->releaseName();
    QDBusConnection::disconnectFromBus(QStringLiteral("mediaplayer-test-fake"));
    QDBusConnection::disconnectFromBus(QStringLiteral("mediaplayer-test-fake2"));
    QDBusConnection::disconnectFromBus(QStringLiteral("mediaplayer-test-fake-restart"));
    QDBusConnection::disconnectFromBus(QStringLiteral("mediaplayer-test-fake3"));
    QDBusConnection::disconnectFromBus(QStringLiteral("mediaplayer-test-fake3b"));
}

void TestMediaPlayer::init()
{
    m_fake->resetCounters();
    m_fake2->resetCounters();
    m_fake->clearMethodLog();
    m_fake2->clearMethodLog();
    m_fake->clearHeldPositionCalls();
    m_fake2->clearHeldPositionCalls();
    m_fake->clearHeldGetAllCalls();
    m_fake2->clearHeldGetAllCalls();
    m_fake->setHoldPositionReplies(false);
    m_fake->setHoldGetAllReplies(false);
    m_fake2->setHoldPositionReplies(false);
    m_fake2->setHoldGetAllReplies(false);
    m_fake->setFailPositionGet(false);
    m_fake->setMalformedPosition(false);
    m_fake->setPlaybackStatus(QStringLiteral("Paused"));
    m_fake->setCanSeek(true);
    m_fake->setCanControl(true);
    m_fake->setTrack(QStringLiteral("Track A"), QStringLiteral("/org/example/track/1"), 180000);
    m_fake->setPositionMs(120000);

    m_fake2->setPlaybackStatus(QStringLiteral("Paused"));
    m_fake2->setCanSeek(true);
    m_fake2->setCanControl(true);
    m_fake2->setTrack(QStringLiteral("Track B"), QStringLiteral("/org/example/track/2b"), 240000);
    m_fake2->setPositionMs(5000);

    // 复原故障注入与名字所有权，保证用例之间互不污染。
    m_fakeRestart->resetCounters();
    m_fake3->resetCounters();
    m_fake3b->resetCounters();
    m_fakeRestart->clearHeldGetAllCalls();
    m_fake3->clearHeldGetAllCalls();
    m_fake3b->clearHeldGetAllCalls();
    const QList<FakeMprisPlayer *> fakes{m_fake, m_fake2, m_fakeRestart, m_fake3, m_fake3b};
    for (FakeMprisPlayer *fake : fakes) {
        fake->setFailNextGetAllCount(0);
        fake->setIdentityError(false);
        fake->setHoldGetAllReplies(false);
        fake->setHoldPositionReplies(false);
    }
    m_fake->setIdentity(QStringLiteral("Fake MPRIS Player"));
    m_fakeRestart->setPlaybackStatus(QStringLiteral("Paused"));
    m_fakeRestart->setCanSeek(true);
    m_fakeRestart->setCanControl(true);
    m_fakeRestart->setTrack(QStringLiteral("Track R"),
                            QStringLiteral("/org/example/track/restart"), 300000);
    m_fakeRestart->setPositionMs(45000);
    // 无论上个用例停在交接的哪一步，都把 kService 收回到 m_fake；
    // 已是 owner 时 RequestName 返回 ALREADY_OWNER，不会产生额外信号。
    QVERIFY(m_fake->requestName(kReplaceFlags));
    m_serviceOwner = m_fake;
    // kService3 只属于注册表用例，逐例清场（非 owner 释放会报 NOT_OWNER）。
    (void)m_fake3->releaseName();
    (void)m_fake3b->releaseName();

    // 每个用例从“A 为活跃播放器”开始。
    m_fake->emitPropertiesChanged(QVariantMap());
}

void TestMediaPlayer::cleanup()
{
}

void TestMediaPlayer::initialPositionIsFetched()
{
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(player.hasTrack(), 5000);

    // GetAll 不含 Position（见 FakeMprisPlayer::playerProperties），
    // 非零进度只能来自代理显式发起的 Properties.Get("Position")。
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);
    QVERIFY(m_fake->getAllCount() >= 1);
    QVERIFY(m_fake->getPositionCount() >= 1);
    QCOMPARE(player.lengthMs(), qint64(180000));
}

void TestMediaPlayer::pausedTrackChangeResetsToZero()
{
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);
    QCOMPARE(player.playbackStatus(), QStringLiteral("Paused"));

    QSignalSpy spy(&player, &MediaPlayer::stateChanged);
    // 扣住 Position 回复，证明归零来自 Metadata 处理而不是异步回复。
    const int baseline = m_fake->getPositionCount();
    m_fake->setHoldPositionReplies(true);
    // 换到一首尚未开始播放的曲目：播放器侧 Position 为 0。
    m_fake->setPositionMs(0);
    m_fake->emitMetadataOnly(QStringLiteral("Track B"),
                             QStringLiteral("/org/example/track/2"), 200000);

    // Metadata 一到就归零，不等待异步 Position 回复。
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track B"), 5000);
    QVERIFY(spy.count() >= 1);
    QCOMPARE(player.positionMs(), qint64(0));
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->heldPositionCalls(), 1, 5000);
    QCOMPARE(m_fake->getPositionCount(), baseline + 1);

    m_fake->setHoldPositionReplies(false);
    QVERIFY(m_fake->releaseHeldPositionReply(0, 0));

    // 暂停状态下即使 1 秒后也不能被旧进度或插值带偏。
    QTest::qWait(1000);
    QCOMPARE(player.positionMs(), qint64(0));
}

void TestMediaPlayer::playingTrackChangeAdvancesFromNewPosition()
{
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);

    QVariantMap statusChanged;
    statusChanged.insert(QStringLiteral("PlaybackStatus"), QStringLiteral("Playing"));
    m_fake->setPlaybackStatus(QStringLiteral("Playing"));
    m_fake->emitPropertiesChanged(statusChanged);
    QTRY_COMPARE_WITH_TIMEOUT(player.playbackStatus(), QStringLiteral("Playing"), 5000);

    // 播放中换到 B：B 已播 5 秒，长度 200 秒。
    // 扣住 Position 回复，先证明 Metadata 到达即同步归零，再释放回复验证
    // 进度会跳到新曲真实位置并继续插值。
    const int baseline = m_fake->getPositionCount();
    m_fake->setHoldPositionReplies(true);
    m_fake->setPositionMs(5000);
    m_fake->emitMetadataOnly(QStringLiteral("Track B"),
                             QStringLiteral("/org/example/track/2"), 200000);
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track B"), 5000);
    QCOMPARE(player.positionMs(), qint64(0));
    QTRY_VERIFY_WITH_TIMEOUT(m_fake->heldPositionCalls() >= 1, 5000);
    QCOMPARE(m_fake->getPositionCount(), baseline + 1);

    m_fake->setHoldPositionReplies(false);
    QVERIFY(m_fake->releaseHeldPositionReply(0, 5000));

    // 允许释放后出现一次 500ms tick，因此上限放到 6000。
    QTRY_VERIFY_WITH_TIMEOUT(player.positionMs() >= 5000 && player.positionMs() <= 6000,
                             5000);
    const qint64 first = player.positionMs();
    QTest::qWait(700);
    const qint64 second = player.positionMs();
    QVERIFY2(second > first, "播放中换曲后进度应继续推进");
    QVERIFY(second < 200000);
}

void TestMediaPlayer::rapidTrackChangeDropsStaleReply()
{
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);

    // 扣留 Position 回复，连续切两首，模拟播放器回复慢于换曲。
    m_fake->setHoldPositionReplies(true);
    m_fake->emitMetadataOnly(QStringLiteral("Track B"),
                             QStringLiteral("/org/example/track/2"), 200000);
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->heldPositionCalls(), 1, 5000);
    m_fake->emitMetadataOnly(QStringLiteral("Track C"),
                             QStringLiteral("/org/example/track/3"), 210000);
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->heldPositionCalls(), 2, 5000);
    QCOMPARE(player.positionMs(), qint64(0));

    // B 的迟到回复必须被丢弃，不能覆盖 C 的归零状态。
    m_fake->setHoldPositionReplies(false);
    QVERIFY(m_fake->releaseHeldPositionReply(0, 999000));
    QTest::qWait(200);
    QCOMPARE(player.positionMs(), qint64(0));

    // C 自己的回复仍然生效。
    QVERIFY(m_fake->releaseHeldPositionReply(1, 7000));
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(7000), 5000);
}

void TestMediaPlayer::seekedUpdatesPositionAndInvalidatesQuery()
{
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);

    m_fake->emitSeeked(30000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(30000), 5000);

    // 换曲触发的在途 Position 查询，遇到 Seeked 后必须失效。
    m_fake->setHoldPositionReplies(true);
    m_fake->emitMetadataOnly(QStringLiteral("Track B"),
                             QStringLiteral("/org/example/track/2"), 200000);
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->heldPositionCalls(), 1, 5000);

    m_fake->emitSeeked(42000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(42000), 5000);

    m_fake->setHoldPositionReplies(false);
    QVERIFY(m_fake->releaseHeldPositionReply(0, 1000));
    QTest::qWait(200);
    QCOMPARE(player.positionMs(), qint64(42000));
}

void TestMediaPlayer::seekUpdatesPositionOptimistically()
{
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(player.canControl(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(player.canSeek(), 5000);

    m_fake->setHoldPositionReplies(true);
    m_fake->emitMetadataOnly(QStringLiteral("Track B"),
                             QStringLiteral("/org/example/track/2"), 200000);
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->heldPositionCalls(), 1, 5000);

    player.seek(5000);
    QCOMPARE(player.positionMs(), qint64(5000));
    QTRY_VERIFY_WITH_TIMEOUT(
        m_fake->methodLog().contains(QStringLiteral("SetPosition:/org/example/track/2:5000000")),
        5000);

    m_fake->setHoldPositionReplies(false);
    QVERIFY(m_fake->releaseHeldPositionReply(0, 1000));
    QTest::qWait(200);
    QCOMPARE(player.positionMs(), qint64(5000));
}

void TestMediaPlayer::positionGetFailureKeepsZero()
{
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);

    // Get(Position) 报错时降级为“归零 + 本地插值”，不得崩溃或留异常。
    m_fake->setFailPositionGet(true);
    m_fake->emitMetadataOnly(QStringLiteral("Track B"),
                             QStringLiteral("/org/example/track/2"), 200000);
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track B"), 5000);
    QCOMPARE(player.positionMs(), qint64(0));

    QTest::qWait(1000);
    QCOMPARE(player.positionMs(), qint64(0));
    QVERIFY(player.connected());
}

void TestMediaPlayer::inlinePositionWinsOverMetadataReset()
{
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);

    m_fake->setHoldPositionReplies(true);
    m_fake->emitMetadataOnly(QStringLiteral("Track B"),
                             QStringLiteral("/org/example/track/2"), 200000);
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->heldPositionCalls(), 1, 5000);

    // 同批 PropertiesChanged 同时携带 Metadata 与 Position：Position 胜出。
    m_fake->emitMetadataAndPosition(QStringLiteral("Track C"),
                                    QStringLiteral("/org/example/track/3"),
                                    210000, 9000);
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track C"), 5000);
    QCOMPARE(player.positionMs(), qint64(9000));

    // 同批内联 Position 还应作废此前换曲触发的在途查询。
    m_fake->setHoldPositionReplies(false);
    QVERIFY(m_fake->releaseHeldPositionReply(0, 150000));
    QTest::qWait(200);
    QCOMPARE(player.positionMs(), qint64(9000));
}

// 切到 B 之后，A 的成功 GetAll 才姗姗来迟：不得覆盖 B 的
// title/length/trackId，也不得基于 A 的曲目身份发起 Position 查询。
void TestMediaPlayer::crossServiceLateGetAllSuccessIsIgnored()
{
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.activeService(), QString::fromLatin1(kService), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track A"), 5000);

    // 扣留 A 的 GetAll。
    m_fake->setHoldGetAllReplies(true);
    player.refresh();
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->heldGetAllCalls(), 1, 5000);

    // 切到 B（B 发出属性信号后成为活跃播放器）。
    m_fake2->emitPropertiesChanged(QVariantMap());
    QTRY_COMPARE_WITH_TIMEOUT(player.activeService(), QString::fromLatin1(kService2), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track B"), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(5000), 5000);
    QCOMPARE(player.lengthMs(), qint64(240000));

    const int baseline = m_fake2->getPositionCount();
    QVERIFY(m_fake->releaseHeldGetAllReply(0));
    QTest::qWait(300);

    QCOMPARE(player.title(), QStringLiteral("Track B"));
    QCOMPARE(player.lengthMs(), qint64(240000));
    // A 的迟到 GetAll 若被误用，会在 B 的服务上按 A 的 trackId 再查一次进度。
    QCOMPARE(m_fake2->getPositionCount(), baseline);

    // trackId 仍是 B：seek 走 SetPosition，对象路径必须是 B 的 trackid。
    player.seek(3000);
    QTRY_VERIFY_WITH_TIMEOUT(
        m_fake2->methodLog().contains(
            QStringLiteral("SetPosition:/org/example/track/2b:3000000")),
        5000);
}

// A 的 GetAll 以失败收尾：迟到错误不得把已经切过去的 B resetState/卡死。
void TestMediaPlayer::crossServiceLateGetAllErrorIsIgnored()
{
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.activeService(), QString::fromLatin1(kService), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track A"), 5000);

    m_fake->setHoldGetAllReplies(true);
    player.refresh();
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->heldGetAllCalls(), 1, 5000);

    m_fake2->emitPropertiesChanged(QVariantMap());
    QTRY_COMPARE_WITH_TIMEOUT(player.activeService(), QString::fromLatin1(kService2), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track B"), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(5000), 5000);

    QVERIFY(m_fake->releaseHeldGetAllError(0));
    QTest::qWait(300);

    QCOMPARE(player.activeService(), QString::fromLatin1(kService2));
    QVERIFY(player.connected());
    QCOMPARE(player.title(), QStringLiteral("Track B"));
    QCOMPARE(player.lengthMs(), qint64(240000));
    QCOMPARE(player.positionMs(), qint64(5000));

    // B 仍然可正常接收更新，证明没有被迟到的错误回复 reset 掉。
    m_fake2->setPositionMs(6500);
    m_fake2->emitMetadataOnly(QStringLiteral("Track B2"),
                              QStringLiteral("/org/example/track/2c"), 250000);
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track B2"), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(6500), 5000);
}

// Position 查询超时（2s）时降级：保留归零后的本地插值，不崩溃、不阻塞。
void TestMediaPlayer::positionGetTimeoutDegradesToZero()
{
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);

    m_fake->setHoldPositionReplies(true);
    m_fake->setPositionMs(5000);
    m_fake->emitMetadataOnly(QStringLiteral("Track B"),
                             QStringLiteral("/org/example/track/2"), 200000);
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track B"), 5000);
    QCOMPARE(player.positionMs(), qint64(0));
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->heldPositionCalls(), 1, 5000);

    // 超过 kPositionQueryTimeoutMs=2000 后查询被取消，进度保持归零。
    QTest::qWait(2600);
    QCOMPARE(player.positionMs(), qint64(0));
    QVERIFY(player.connected());

    m_fake->setHoldPositionReplies(false);
    QVERIFY(m_fake->releaseHeldPositionReply(0, 5000));
    QTest::qWait(200);
    QCOMPARE(player.positionMs(), qint64(0));
}

// Get(Position) 返回 v<string> 这类畸形 variant：必须丢弃，不能写入垃圾进度。
void TestMediaPlayer::malformedPositionVariantIsIgnored()
{
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    // 先取到当前曲目的非零进度：畸形回复若被误当成 0 写入，下面的断言
    // 才会失败，从而真正约束 requestPosition() 里的 !ok 丢弃分支。
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);

    // 扣住一次 Position 查询，再手动释放 v<string> 畸形回复：既能确认
    // 回复已到达，又能把“到达前/后”的 stateChanged 数量分开统计。
    m_fake->setMalformedPosition(true);
    m_fake->setHoldPositionReplies(true);
    QSignalSpy spy(&player, &MediaPlayer::stateChanged);
    player.refresh();
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->heldPositionCalls(), 1, 5000);
    // GetAll 应用 Metadata 可能产生一次 emit；畸形回复不得再增加。
    const int emitsBeforeMalformed = spy.count();
    QVERIFY(m_fake->releaseHeldPositionReply(0, 120000));
    QTest::qWait(300);

    // 丢弃路径：不 emit、不改进度（仍为 120s，而不是垃圾值 0），也不崩溃。
    QCOMPARE(player.positionMs(), qint64(120000));
    QCOMPARE(spy.count(), emitsBeforeMalformed);
    QVERIFY(player.connected());

    // 换曲触发的查询收到畸形回复时同样保持归零 + 本地插值，不写垃圾值。
    m_fake->setHoldPositionReplies(false);
    m_fake->setPositionMs(5000);
    m_fake->emitMetadataOnly(QStringLiteral("Track B"),
                             QStringLiteral("/org/example/track/2"), 200000);
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track B"), 5000);
    QTest::qWait(300);
    QCOMPARE(player.positionMs(), qint64(0));

    // 恢复正常回复后，下一次换曲仍能取到真实进度。
    m_fake->setMalformedPosition(false);
    m_fake->setPositionMs(7000);
    m_fake->emitMetadataOnly(QStringLiteral("Track C"),
                             QStringLiteral("/org/example/track/3"), 210000);
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track C"), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(7000), 5000);
}

// 空 Metadata（title/artist 均空、无 trackid）按清空曲目处理：
// 归零、hasTrack=false、不发 Position 查询，并丢弃在途查询。
void TestMediaPlayer::emptyMetadataClearsTrackWithoutQuery()
{
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_VERIFY_WITH_TIMEOUT(player.hasTrack(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);

    const int baseline = m_fake->getPositionCount();
    m_fake->emitEmptyMetadata();
    QTRY_VERIFY_WITH_TIMEOUT(!player.hasTrack(), 5000);
    QCOMPARE(player.title(), QString());
    QCOMPARE(player.lengthMs(), qint64(0));
    QCOMPARE(player.positionMs(), qint64(0));

    QTest::qWait(300);
    // 没有曲目身份就不该发起 Position 查询。
    QCOMPARE(m_fake->getPositionCount(), baseline);
    QVERIFY(player.connected());

    // 清空曲目同样作废在途 Position 查询，迟到回复不得写回。
    m_fake->setHoldPositionReplies(true);
    m_fake->setPositionMs(8000);
    m_fake->emitMetadataOnly(QStringLiteral("Track B"),
                             QStringLiteral("/org/example/track/2"), 200000);
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track B"), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->heldPositionCalls(), 1, 5000);

    m_fake->emitEmptyMetadata();
    QTRY_VERIFY_WITH_TIMEOUT(!player.hasTrack(), 5000);
    QCOMPARE(player.positionMs(), qint64(0));

    m_fake->setHoldPositionReplies(false);
    QVERIFY(m_fake->releaseHeldPositionReply(0, 8000));
    QTest::qWait(200);
    QCOMPARE(player.positionMs(), qint64(0));
}

// 同一曲目时长修正变短：进度夹到新长度并重锚，但不作废在途 Position 查询。
void TestMediaPlayer::sameTrackShorterLengthClampsAndKeepsQuery()
{
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);
    QCOMPARE(player.lengthMs(), qint64(180000));

    // 制造一个在途 Position 查询（refresh 的 GetAll 之后会显式 Get Position）。
    m_fake->setHoldPositionReplies(true);
    player.refresh();
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->heldPositionCalls(), 1, 5000);

    // 同 trackid 的 Metadata 把时长改短：当前 120s 夹到 100s。
    m_fake->setPositionMs(40000);
    m_fake->emitMetadataOnly(QStringLiteral("Track A"),
                             QStringLiteral("/org/example/track/1"), 100000);
    QTRY_COMPARE_WITH_TIMEOUT(player.lengthMs(), qint64(100000), 5000);
    QCOMPARE(player.positionMs(), qint64(100000));

    // 时长修正不推进请求序号：在途查询的 40s 回复仍然生效。
    m_fake->setHoldPositionReplies(false);
    QVERIFY(m_fake->releaseHeldPositionReply(0, 40000));
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(40000), 5000);
}

// resetState 后若只收到 PlaybackStatus=Playing（无 Metadata/Position），
// 必须基于当前位置重新锚定，不能因为 baseEpoch=0 计算出巨大进度。
void TestMediaPlayer::statusOnlyAfterResetDoesNotJump()
{
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track A"), 5000);

    m_fake->setHoldGetAllReplies(true);

    // 本用例验证 resetState 后仅收到 PlaybackStatus=Playing 时不会按旧
    // base/epoch 产生 length 级跳变；resetState() 里 m_positionBaseEpochMs
    // 的字面赋值本身无法从外部观察（PlaybackStatus 等重锚路径都会覆盖它），
    // 因此不由本用例直接覆盖，由 resetState 的实现注释保证一致性。
    // 切到不存在的锁定服务触发 resetState（断开并清空所有状态）。
    player.setMode(QStringLiteral("locked"));
    player.setService(QStringLiteral("org.mpris.MediaPlayer2.absent"));
    QTRY_VERIFY_WITH_TIMEOUT(!player.connected(), 5000);
    QCOMPARE(player.positionMs(), qint64(0));

    // 回到 auto，重新连接 A，但 GetAll 被扣留。
    player.setMode(QStringLiteral("auto"));
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->heldGetAllCalls(), 1, 5000);

    // 此时只收到一个 PlaybackStatus=Playing 批次。
    m_fake->setPlaybackStatus(QStringLiteral("Playing"));
    QVariantMap statusOnly;
    statusOnly.insert(QStringLiteral("PlaybackStatus"), QStringLiteral("Playing"));
    m_fake->emitPropertiesChanged(statusOnly);
    QTRY_COMPARE_WITH_TIMEOUT(player.playbackStatus(), QStringLiteral("Playing"), 5000);
    QVERIFY2(player.positionMs() < 5000, qPrintable(QStringLiteral("positionMs=%1")
                                                       .arg(player.positionMs())));
    QTest::qWait(300);
    QVERIFY(player.positionMs() < 5000);

    m_fake->setHoldGetAllReplies(false);
    QVERIFY(m_fake->releaseHeldGetAllReply(0));
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track A"), 5000);
}

// ① GetAll 连续失败但目标服务仍持有总线名：失败不能锁存成永久断连，
//    必须按有界退避自动重试，成功即恢复（无需任何信号或 refresh）。
void TestMediaPlayer::getAllFailureRetriesWithBackoff()
{
    m_fake->setFailNextGetAllCount(2);
    MediaPlayer player;

    QTRY_COMPARE_WITH_TIMEOUT(m_fake->getAllCount(), 1, 5000);
    // 首次失败回占位：connected=false，且不能误显示空曲目。
    QTRY_VERIFY_WITH_TIMEOUT(!player.connected(), 3000);
    QVERIFY(!player.hasTrack());
    QCOMPARE(player.title(), QString());
    QCOMPARE(player.activeService(), QString::fromLatin1(kService));

    // 第二次仍然失败：说明退避重试确实发生，而不是一次性失败锁死。
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->getAllCount(), 2, 5000);
    QVERIFY(!player.connected());

    // 第三次（1s + 2s 退避）成功：全程没有任何信号、没有 refresh。
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->getAllCount(), 3, 10000);
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track A"), 5000);
    QVERIFY(player.hasTrack());
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);
}

// ② GetAll 失败进入退避后，目标服务的 PropertiesChanged 一到就必须
//    立即恢复连接并补拉一次完整状态（迟到/失败回复仍按 serial 丢弃）。
void TestMediaPlayer::signalRecoveryAfterGetAllFailure()
{
    m_fake->setFailNextGetAllCount(1);
    m_fake->setHoldGetAllReplies(true);
    MediaPlayer player;

    QTRY_COMPARE_WITH_TIMEOUT(m_fake->getAllCount(), 1, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!player.connected(), 3000);
    QVERIFY(!player.hasTrack());

    // 失败锁存后收到一条普通属性信号：connected 立刻恢复，并补拉状态。
    QVariantMap changed;
    changed.insert(QStringLiteral("PlaybackStatus"), QStringLiteral("Paused"));
    m_fake->emitPropertiesChanged(changed);
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 3000);
    QTRY_VERIFY_WITH_TIMEOUT(m_fake->heldGetAllCalls() >= 1, 5000);
    QVERIFY(m_fake->getAllCount() >= 2);

    // 释放补拉的成功回复（信号与退避并发时以最后一次请求为准）。
    m_fake->setHoldGetAllReplies(false);
    const int last = m_fake->heldGetAllCalls() - 1;
    QVERIFY(last >= 0);
    QVERIFY(m_fake->releaseHeldGetAllReply(last));
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track A"), 5000);
    QVERIFY(player.hasTrack());
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);
}

// ③ GetAll 悬挂时不能等 D-Bus 默认的 25s：自有超时按失败处理并进入退避。
void TestMediaPlayer::getAllTimeoutFailsOver()
{
    m_fake->setHoldGetAllReplies(true);
    MediaPlayer player;
    QVERIFY(player.connected());
    QCOMPARE(player.activeService(), QString::fromLatin1(kService));

    QTRY_VERIFY_WITH_TIMEOUT(!player.connected(), 9000);
    QVERIFY(!player.hasTrack());
    // 超时后由退避重试再次发起 GetAll，证明状态机仍在推进。
    QTRY_VERIFY_WITH_TIMEOUT(m_fake->heldGetAllCalls() >= 2, 4000);
}

// ④ 同名服务被新进程无缝接管（单条 NameOwnerChanged）：不切卡、不调
//    refresh，代理必须重置并重取新 owner 的曲目，绝不串服务。
void TestMediaPlayer::sameNameOwnerChangeRefetches()
{
    MediaPlayer player;
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track A"), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);
    const QString service = QString::fromLatin1(kService);
    QCOMPARE(player.activeService(), service);

    m_fakeRestart->setTrack(QStringLiteral("Track R"),
                            QStringLiteral("/org/example/track/restart"), 300000);
    m_fakeRestart->setPositionMs(45000);
    QVERIFY(m_fakeRestart->requestName(kReplaceFlags));
    m_serviceOwner = m_fakeRestart;

    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track R"), 5000);
    QCOMPARE(player.activeService(), service);
    QVERIFY(player.connected());
    QCOMPARE(player.lengthMs(), qint64(300000));
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(45000), 5000);
    QVERIFY(m_fakeRestart->getAllCount() >= 1);

    // 交还所有权：第二次交接同样自动生效，并让后续用例回到 A 的播放器。
    QVERIFY(m_fake->requestName(kReplaceFlags));
    m_serviceOwner = m_fake;
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track A"), 5000);
    QCOMPARE(player.activeService(), service);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);
}

// ⑤ 失败锁存状态下 refresh() 必须强制立刻重连并重取（旧实现直接 return）。
void TestMediaPlayer::refreshRecoversFromFailureLock()
{
    m_fake->setFailNextGetAllCount(1);
    MediaPlayer player;
    QTRY_VERIFY_WITH_TIMEOUT(!player.connected(), 3000);
    QVERIFY(!player.hasTrack());

    player.refresh();
    QTRY_VERIFY_WITH_TIMEOUT(player.connected(), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track A"), 5000);
    QVERIFY(player.hasTrack());
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);
}

// ⑥ 曾成功取到曲目后仅刷新失败：不得清空已显示曲目与 connected 状态；
//    退避重试成功后继续使用同一份状态。
void TestMediaPlayer::refreshFailureKeepsTrack()
{
    MediaPlayer player;
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track A"), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(player.positionMs(), qint64(120000), 5000);
    QVERIFY(player.connected());

    // 扣住 refresh 触发的 GetAll，再释放一个错误回复，模拟刷新失败。
    m_fake->setHoldGetAllReplies(true);
    player.refresh();
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->heldGetAllCalls(), 1, 5000);
    QCOMPARE(m_fake->getAllCount(), 2);
    QVERIFY(m_fake->releaseHeldGetAllError(0));
    QTest::qWait(100);

    QVERIFY(player.connected());
    QVERIFY(player.hasTrack());
    QCOMPARE(player.title(), QStringLiteral("Track A"));
    QCOMPARE(player.lengthMs(), qint64(180000));
    QCOMPARE(player.positionMs(), qint64(120000));
    QCOMPARE(player.activeService(), QString::fromLatin1(kService));

    // 失败后仍进入退避重试；释放成功回复后状态保持并可继续更新。
    QTRY_COMPARE_WITH_TIMEOUT(m_fake->heldGetAllCalls(), 2, 5000);
    m_fake->setHoldGetAllReplies(false);
    QVERIFY(m_fake->releaseHeldGetAllReply(1));
    QTRY_COMPARE_WITH_TIMEOUT(player.title(), QStringLiteral("Track A"), 5000);
    QVERIFY(player.connected());
    QVERIFY(player.hasTrack());
}

// ⑦ ServiceUnknown（服务已从总线消失）不能触发重试风暴：交给 watcher/registry。
void TestMediaPlayer::serviceUnknownDoesNotRetryStorm()
{
    m_fake->setFailNextGetAllCount(1000000, QDBusError::ServiceUnknown);
    MediaPlayer player;

    QTRY_COMPARE_WITH_TIMEOUT(m_fake->getAllCount(), 1, 5000);
    QTRY_VERIFY_WITH_TIMEOUT(!player.connected(), 3000);
    QVERIFY(!player.hasTrack());

    // 超过初始退避（1s）后也没有第二次 GetAll。
    QTest::qWait(1500);
    QCOMPARE(m_fake->getAllCount(), 1);
    QVERIFY(!player.connected());
}

// ⑧ registry：Identity 失败不能永久缓存；同名服务 owner 变化要清缓存重查，
//    activeService 语义（最近产生信号者）不受影响。
void TestMediaPlayer::registryIdentityRefreshOnOwnerChange()
{
    const QString service = QString::fromLatin1(kService3);

    // 首次上线时 Identity 查询失败：用服务名后缀兜底，且不缓存失败。
    m_fake3->setIdentityError(true);
    QVERIFY(m_fake3->requestName(kRequestFlags));
    QTRY_VERIFY_WITH_TIMEOUT(m_registry->serviceNames().contains(service), 5000);
    QTRY_COMPARE_WITH_TIMEOUT(m_registry->playerName(service), QStringLiteral("fake3"), 5000);

    // 同名服务换 owner：清掉旧缓存并重新查询（此时 Identity 已可用）。
    m_fake3->setIdentityError(false);
    m_fake3->setIdentity(QStringLiteral("Player Three"));
    m_fake3b->setIdentity(QStringLiteral("Player Four"));
    QVERIFY(m_fake3b->requestName(kReplaceFlags));
    QTRY_COMPARE_WITH_TIMEOUT(m_registry->playerName(service), QStringLiteral("Player Four"), 5000);

    // 再换回原进程：不能继续显示上一个 owner 的 Identity 缓存。
    QVERIFY(m_fake3->requestName(kReplaceFlags));
    QTRY_COMPARE_WITH_TIMEOUT(m_registry->playerName(service),
                              QStringLiteral("Player Three"), 5000);
    QVERIFY(m_registry->isRunning(service));

    // 下线后从注册表移除；activeService 仍是最近产生信号的 A。
    QVERIFY(m_fake3->releaseName());
    QTRY_VERIFY_WITH_TIMEOUT(!m_registry->serviceNames().contains(service), 5000);
    QCOMPARE(m_registry->activeService(), QString::fromLatin1(kService));
}

int main(int argc, char *argv[])
{
    if (qEnvironmentVariableIsSet("MEDIAPLAYER_TEST_SKIP"))
        return 77;

    QCoreApplication app(argc, argv);
    if (!QDBusConnection::sessionBus().isConnected()) {
        qWarning("mediaplayer test: no session bus, skipping");
        return 77;
    }

    TestMediaPlayer testObject;
    return QTest::qExec(&testObject, argc, argv);
}

#include "tst_mediaplayer.moc"
