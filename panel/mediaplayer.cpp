// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "mediaplayer.h"

#include "mprisparsing.h"
#include "mediaplayerregistry.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDBusVariant>
#include <QDateTime>
#include <QDebug>
#include <QUrl>

#include <cmath>

namespace {
constexpr auto kObjectPath = "/org/mpris/MediaPlayer2";
constexpr auto kRootInterface = "org.mpris.MediaPlayer2";
constexpr auto kPlayerInterface = "org.mpris.MediaPlayer2.Player";
constexpr auto kPropertiesInterface = "org.freedesktop.DBus.Properties";
constexpr double kMaxPlaybackRate = 16.0;
// Position 是异步补充查询：播放器无响应时不能一直挂着，2s 内拿不到就
// 降级到本地插值（换曲后即归零 + 播放速率推进）。
constexpr int kPositionQueryTimeoutMs = 2000;

// artUrl 白名单与 Metadata 解析已拆分到 MprisParsing

// 曲目身份键：优先 mpris:trackid；缺失时用 title+artist 兜底。
// 用前缀区分两种来源，避免空 trackid 与真实曲目撞键；
// title/artist 都为空表示清空曲目（无身份）。
QString trackIdentity(const MprisParsing::TrackMetadata &metadata)
{
    if (!metadata.trackId.isEmpty())
        return QStringLiteral("trackid:") + metadata.trackId;
    if (metadata.title.isEmpty() && metadata.artist.isEmpty())
        return QString();
    return QStringLiteral("meta:") + metadata.title
        + QChar(0x1f) + metadata.artist;
}
}

MediaPlayer::MediaPlayer(QObject *parent)
    : QObject(parent)
{
    m_positionTimer.setInterval(500);
    m_positionTimer.setSingleShot(false);
    connect(&m_positionTimer, &QTimer::timeout, this, &MediaPlayer::updatePosition);

    if (MediaPlayers::instance()) {
        connect(MediaPlayers::instance(), &MediaPlayers::playersChanged,
                this, &MediaPlayer::onPlayersChanged);
        connect(MediaPlayers::instance(), &MediaPlayers::activeServiceChanged,
                this, &MediaPlayer::onPlayersChanged);
    }
    selectTarget();
}

QString MediaPlayer::mode() const
{
    return m_mode;
}

void MediaPlayer::setMode(const QString &mode)
{
    const QString normalized = mode == QLatin1String("locked")
        ? QStringLiteral("locked") : QStringLiteral("auto");
    if (m_mode == normalized)
        return;
    m_mode = normalized;
    Q_EMIT modeChanged();
    selectTarget();
}

QString MediaPlayer::service() const
{
    return m_service;
}

void MediaPlayer::setService(const QString &service)
{
    if (m_service == service)
        return;
    m_service = service;
    Q_EMIT serviceChanged();
    selectTarget();
}

QString MediaPlayer::activeService() const
{
    return m_activeService;
}

QString MediaPlayer::playerName() const
{
    if (MediaPlayers::instance())
        return MediaPlayers::instance()->playerName(m_activeService);
    return m_activeService;
}

bool MediaPlayer::connected() const
{
    return m_connected;
}

bool MediaPlayer::hasTrack() const
{
    return m_hasTrack;
}

QString MediaPlayer::playbackStatus() const
{
    return m_playbackStatus;
}

QString MediaPlayer::title() const
{
    return m_title;
}

QString MediaPlayer::artist() const
{
    return m_artist;
}

QString MediaPlayer::artUrl() const
{
    return m_artUrl;
}

qint64 MediaPlayer::positionMs() const
{
    return m_positionMs;
}

qint64 MediaPlayer::lengthMs() const
{
    return m_lengthMs;
}

bool MediaPlayer::canSeek() const
{
    return m_canSeek;
}

bool MediaPlayer::canControl() const
{
    return m_canControl;
}

bool MediaPlayer::canGoNext() const
{
    return m_canGoNext;
}

bool MediaPlayer::canGoPrevious() const
{
    return m_canGoPrevious;
}

bool MediaPlayer::canPlay() const
{
    return m_canPlay;
}

bool MediaPlayer::canPause() const
{
    return m_canPause;
}

void MediaPlayer::playPause()
{
    if (!m_connected || !m_canControl)
        return;
    if (m_playbackStatus == QLatin1String("Playing")) {
        if (!m_canPause)
            return;
    } else if (!m_canPlay) {
        return;
    }
    QDBusMessage call = QDBusMessage::createMethodCall(
        m_activeService, QLatin1String(kObjectPath),
        QLatin1String(kPlayerInterface), QStringLiteral("PlayPause"));
    QDBusConnection::sessionBus().asyncCall(call);
}

void MediaPlayer::next()
{
    if (!m_connected || !m_canControl || !m_canGoNext)
        return;
    QDBusMessage call = QDBusMessage::createMethodCall(
        m_activeService, QLatin1String(kObjectPath),
        QLatin1String(kPlayerInterface), QStringLiteral("Next"));
    QDBusConnection::sessionBus().asyncCall(call);
}

void MediaPlayer::previous()
{
    if (!m_connected || !m_canControl || !m_canGoPrevious)
        return;
    QDBusMessage call = QDBusMessage::createMethodCall(
        m_activeService, QLatin1String(kObjectPath),
        QLatin1String(kPlayerInterface), QStringLiteral("Previous"));
    QDBusConnection::sessionBus().asyncCall(call);
}

void MediaPlayer::seek(qint64 ms)
{
    if (!m_connected || !m_canControl || !m_canSeek)
        return;
    if (ms < 0)
        ms = 0;
    if (m_lengthMs > 0 && ms > m_lengthMs)
        ms = m_lengthMs;

    QDBusMessage call;
    if (!m_trackId.isEmpty()) {
        call = QDBusMessage::createMethodCall(
            m_activeService, QLatin1String(kObjectPath),
            QLatin1String(kPlayerInterface), QStringLiteral("SetPosition"));
        call << QVariant::fromValue(QDBusObjectPath(m_trackId))
             << QVariant::fromValue<qlonglong>(ms * 1000);
    } else {
        call = QDBusMessage::createMethodCall(
            m_activeService, QLatin1String(kObjectPath),
            QLatin1String(kPlayerInterface), QStringLiteral("Seek"));
        call << QVariant::fromValue<qlonglong>((ms - m_positionMs) * 1000);
    }
    QDBusConnection::sessionBus().asyncCall(call);

    // 乐观更新本地位置，并让在途 Position 查询失效，避免旧回复覆盖。
    invalidatePositionRequest();
    m_positionMs = ms;
    m_positionBaseMs = ms;
    m_positionBaseEpochMs = QDateTime::currentMSecsSinceEpoch();
    Q_EMIT stateChanged();
}

void MediaPlayer::refresh()
{
    fetchState();
}

void MediaPlayer::selectTarget()
{
    if (!MediaPlayers::instance())
        return;

    QString target;
    if (m_mode == QLatin1String("locked")) {
        if (MediaPlayers::instance()->isRunning(m_service))
            target = m_service;
    } else {
        target = MediaPlayers::instance()->activeService();
        if (target.isEmpty()) {
            const QStringList names = MediaPlayers::instance()->serviceNames();
            if (!names.isEmpty())
                target = names.first();
        }
    }

    if (target == m_activeService) {
        if (!target.isEmpty() && !m_connected && !m_fetchFailed)
            fetchState();
        return;
    }
    connectToService(target);
}

void MediaPlayer::connectToService(const QString &service)
{
    if (!m_activeService.isEmpty() && m_activeService != service) {
        QDBusConnection bus = QDBusConnection::sessionBus();
        bus.disconnect(m_activeService, QLatin1String(kObjectPath),
                       QLatin1String(kPropertiesInterface),
                       QStringLiteral("PropertiesChanged"),
                       this, SLOT(onPropertiesChanged(QDBusMessage)));
        bus.disconnect(m_activeService, QLatin1String(kObjectPath),
                       QLatin1String(kPlayerInterface),
                       QStringLiteral("Seeked"),
                       this, SLOT(onSeeked(QDBusMessage)));
    }

    if (m_watcher) {
        m_watcher->deleteLater();
        m_watcher = nullptr;
    }

    resetState();
    // 切服务后旧服务的在途 GetAll/Position 回复全部作废（resetState 已推进
    // 两个序号，这里再显式推进一次，确保即使 resetState 语义变化也不会漏防）。
    ++m_stateFetchSerial;
    m_activeService = service;
    if (service.isEmpty()) {
        Q_EMIT stateChanged();
        return;
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    m_watcher = new QDBusServiceWatcher(service, bus,
                                        QDBusServiceWatcher::WatchForOwnerChange,
                                        this);
    connect(m_watcher, &QDBusServiceWatcher::serviceRegistered,
            this, &MediaPlayer::onServiceRegistered);
    connect(m_watcher, &QDBusServiceWatcher::serviceUnregistered,
            this, &MediaPlayer::onServiceUnregistered);

    bus.connect(service, QLatin1String(kObjectPath),
                QLatin1String(kPropertiesInterface),
                QStringLiteral("PropertiesChanged"),
                this, SLOT(onPropertiesChanged(QDBusMessage)));
    bus.connect(service, QLatin1String(kObjectPath),
                QLatin1String(kPlayerInterface),
                QStringLiteral("Seeked"),
                this, SLOT(onSeeked(QDBusMessage)));

    m_connected = true;
    m_fetchFailed = false;
    fetchState();
    Q_EMIT stateChanged();
}

void MediaPlayer::fetchState()
{
    if (m_activeService.isEmpty() || !m_connected)
        return;
    // 快照请求序号与服务名：切换服务/重新 fetch/resetState 后，迟到的
    // GetAll 回复必须被丢弃，不能覆盖新播放器的状态。
    const quint64 stateSeq = ++m_stateFetchSerial;
    const QString service = m_activeService;
    QDBusMessage call = QDBusMessage::createMethodCall(
        m_activeService, QLatin1String(kObjectPath),
        QLatin1String(kPropertiesInterface), QStringLiteral("GetAll"));
    call << QLatin1String(kPlayerInterface);
    QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(call), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, watcher, stateSeq, service]() {
        onStateFetched(watcher, stateSeq, service);
    });
}

void MediaPlayer::onStateFetched(QDBusPendingCallWatcher *watcher, quint64 stateSeq,
                                 const QString &service)
{
    watcher->deleteLater();
    // 跨服务迟到的 GetAll：期间已切换播放器/重新请求/resetState，直接丢弃。
    if (stateSeq != m_stateFetchSerial || service != m_activeService)
        return;
    QDBusPendingReply<QVariantMap> reply = *watcher;
    if (reply.isError()) {
        qWarning() << "MediaPlayer: GetAll failed:" << reply.error().message();
        if (m_activeService.isEmpty() || m_fetchFailed)
            return;
        resetState();
        m_fetchFailed = true;
        Q_EMIT stateChanged();
        return;
    }
    m_fetchFailed = false;
    const QVariantMap props = reply.value();
    applyProperties(props, /*fromStateFetch=*/true);
    // GetAll 不包含 Position（MPRIS 规范如此），显式补一次真实进度，
    // 修复首次连接时进度恒为 0 的问题。失败时保留本地插值。
    requestPosition();
}

void MediaPlayer::onPropertiesChanged(const QDBusMessage &message)
{
    if (message.type() != QDBusMessage::SignalMessage
        || message.arguments().size() < 2) {
        return;
    }
    const QString interfaceName = message.arguments().at(0).toString();
    if (interfaceName != QLatin1String(kPlayerInterface)
        && interfaceName != QLatin1String(kRootInterface)) {
        return;
    }
    const QVariantMap changed = qdbus_cast<QVariantMap>(message.arguments().at(1));
    if (interfaceName == QLatin1String(kPlayerInterface))
        applyProperties(changed);
}

void MediaPlayer::onSeeked(const QDBusMessage &message)
{
    if (message.type() != QDBusMessage::SignalMessage
        || message.arguments().isEmpty()) {
        return;
    }
    const qlonglong positionUs = message.arguments().at(0).toLongLong();
    // Seeked 是播放器的权威进度，作废所有在途 Position 查询。
    invalidatePositionRequest();
    m_positionMs = positionUs / 1000;
    m_positionBaseMs = m_positionMs;
    m_positionBaseEpochMs = QDateTime::currentMSecsSinceEpoch();
    Q_EMIT stateChanged();
}

void MediaPlayer::onServiceRegistered(const QString &service)
{
    if (service == m_activeService) {
        m_connected = true;
        m_fetchFailed = false;
        // 服务重新上线视为播放器状态重建，旧的在途进度查询失效。
        invalidatePositionRequest();
        fetchState();
        Q_EMIT stateChanged();
    }
}

void MediaPlayer::onServiceUnregistered(const QString &service)
{
    if (service != m_activeService)
        return;
    resetState();
    m_activeService.clear();
    Q_EMIT stateChanged();
    selectTarget();
}

void MediaPlayer::onPlayersChanged()
{
    selectTarget();
}

void MediaPlayer::applyProperties(const QVariantMap &props, bool fromStateFetch)
{
    bool changed = false;
    bool trackChanged = false;
    if (!props.isEmpty())
        m_fetchFailed = false;

    if (props.contains(QStringLiteral("PlaybackStatus"))) {
        const QString status = props.value(QStringLiteral("PlaybackStatus")).toString();
        if (m_playbackStatus != status) {
            m_playbackStatus = status;
            changed = true;
            if (status == QLatin1String("Playing")) {
                // 恢复播放时以当前位置为基准重新插值
                m_positionBaseMs = m_positionMs;
                m_positionBaseEpochMs = QDateTime::currentMSecsSinceEpoch();
            }
            startPositionTimerIfNeeded();
        }
    }

    // 先解析 Metadata 再处理 Position：同一批属性同时携带两者时，
    // 播放器上报的 Position 必须胜出，换曲归零不能覆盖它。
    if (props.contains(QStringLiteral("Metadata"))) {
        trackChanged = parseMetadata(props.value(QStringLiteral("Metadata")));
        changed = true;
    }

    const bool hasPosition = props.contains(QStringLiteral("Position"));
    if (hasPosition) {
        const qlonglong positionUs = props.value(QStringLiteral("Position")).toLongLong();
        // 权威进度到达，作废在途查询（含换曲触发的那一次）。
        invalidatePositionRequest();
        m_positionMs = clampPositionToLength(positionUs / 1000);
        m_positionBaseMs = m_positionMs;
        m_positionBaseEpochMs = QDateTime::currentMSecsSinceEpoch();
        changed = true;
    }

    if (props.contains(QStringLiteral("Rate"))) {
        const double rate = props.value(QStringLiteral("Rate")).toDouble();
        // 播放器上报的 Rate 是不可信输入：非有限或非正值回退 1.0，
        // 超出合理播放速度的值钳制到上限，避免浮点转整数时溢出。
        double normalizedRate = 1.0;
        if (std::isfinite(rate) && rate > 0.0)
            normalizedRate = qMin(rate, kMaxPlaybackRate);
        if (normalizedRate != m_rate) {
            m_rate = normalizedRate;
            // 变速后以当前位置为基准重新插值，避免按旧基准放大/缩小偏差
            m_positionBaseMs = m_positionMs;
            m_positionBaseEpochMs = QDateTime::currentMSecsSinceEpoch();
        }
    }

    const struct { const char *key; bool *target; } boolProps[] = {
        { "CanSeek", &m_canSeek },
        { "CanControl", &m_canControl },
        { "CanGoNext", &m_canGoNext },
        { "CanGoPrevious", &m_canGoPrevious },
        { "CanPlay", &m_canPlay },
        { "CanPause", &m_canPause }
    };
    for (const auto &prop : boolProps) {
        if (props.contains(QLatin1String(prop.key))) {
            const bool value = props.value(QLatin1String(prop.key)).toBool();
            if (*prop.target != value) {
                *prop.target = value;
                changed = true;
            }
        }
    }

    if (changed) {
        Q_EMIT stateChanged();
        startPositionTimerIfNeeded();
    }

    // 仅 Metadata 的换曲事件需要异步重查真实 Position；GetAll 路径由
    // onStateFetched 统一补查，同批内联 Position 已是最新值，无需再查。
    if (trackChanged && !hasPosition && !fromStateFetch)
        requestPosition();
}

bool MediaPlayer::parseMetadata(const QVariant &metadata)
{
    const MprisParsing::TrackMetadata parsed = MprisParsing::parseMetadata(metadata);
    const QString identity = trackIdentity(parsed);
    // 空身份（title/artist 均空且无 trackid）表示没有曲目，也按换曲处理：
    // 清空进度与曲目状态，并由 requestPosition() 的 m_hasTrack 前置阻止查询。
    const bool trackChanged = !m_trackIdentityKnown || identity.isEmpty()
        || identity != m_trackIdentity;

    m_title = parsed.title;
    m_artist = parsed.artist;
    m_artUrl = parsed.artUrl;
    m_lengthMs = parsed.lengthMs;
    m_trackId = parsed.trackId;
    m_hasTrack = parsed.hasTrack;
    m_trackIdentity = identity;
    m_trackIdentityKnown = true;

    if (trackChanged) {
        // 换曲立即归零，不等待任何异步回复，QML 同步读到的 positionMs 即为 0。
        m_positionMs = 0;
        m_positionBaseMs = 0;
        m_positionBaseEpochMs = QDateTime::currentMSecsSinceEpoch();
        // 上一曲的在途 Position 查询作废，不能覆盖新曲进度。
        invalidatePositionRequest();
    } else if (m_lengthMs > 0 && m_positionMs > m_lengthMs) {
        // 同一曲目时长修正变短：进度夹到新长度并重锚，但不推进查询序号
        // （在途查询仍属于当前曲目，可以继续生效）。
        m_positionMs = clampPositionToLength(m_positionMs);
        m_positionBaseMs = m_positionMs;
        m_positionBaseEpochMs = QDateTime::currentMSecsSinceEpoch();
    }
    return trackChanged;
}

qint64 MediaPlayer::clampPositionToLength(qint64 positionMs) const
{
    if (positionMs < 0)
        positionMs = 0;
    if (m_lengthMs > 0 && positionMs > m_lengthMs)
        positionMs = m_lengthMs;
    return positionMs;
}

void MediaPlayer::requestPosition()
{
    if (!m_connected || m_activeService.isEmpty() || !m_hasTrack)
        return;

    const quint64 seq = ++m_positionRequestSeq;
    const QString service = m_activeService;
    const QString trackId = m_trackId;
    const QString identity = m_trackIdentity;
    const bool identityKnown = m_trackIdentityKnown;

    QDBusMessage call = QDBusMessage::createMethodCall(
        m_activeService, QLatin1String(kObjectPath),
        QLatin1String(kPropertiesInterface), QStringLiteral("Get"));
    call << QLatin1String(kPlayerInterface) << QStringLiteral("Position");
    QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(call, kPositionQueryTimeoutMs), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, watcher, seq, service, trackId, identity, identityKnown]() {
        watcher->deleteLater();
        QDBusPendingReply<QDBusVariant> reply = *watcher;
        // 回复必须匹配当前服务、曲目身份与请求序号；换曲/换服务/seek/
        // Seeked/resetState 都会推进序号，过期回复一律丢弃。
        if (seq != m_positionRequestSeq
            || service != m_activeService
            || trackId != m_trackId
            || identity != m_trackIdentity
            || identityKnown != m_trackIdentityKnown) {
            return;
        }
        if (reply.isError()) {
            // 查询失败/超时（2s）时保留换曲后的归零状态与本地插值，
            // 等待下一次真实进度，不影响后续交互。
            qWarning() << "MediaPlayer: Get Position failed:" << reply.error().message();
            return;
        }
        // Position 必须是整数微秒（v 内为 x）；畸形 variant 直接丢弃，
        // 不能把非数字误当成 0 或垃圾值写进进度。
        bool ok = false;
        const qlonglong positionUs = reply.value().variant().toLongLong(&ok);
        if (!ok) {
            qWarning() << "MediaPlayer: Get Position returned non-integer variant:" << reply.value().variant();
            return;
        }
        m_positionMs = clampPositionToLength(positionUs / 1000);
        m_positionBaseMs = m_positionMs;
        m_positionBaseEpochMs = QDateTime::currentMSecsSinceEpoch();
        Q_EMIT stateChanged();
        startPositionTimerIfNeeded();
    });
}

void MediaPlayer::invalidatePositionRequest()
{
    ++m_positionRequestSeq;
}

void MediaPlayer::resetState()
{
    m_positionTimer.stop();
    m_fetchFailed = false;
    m_connected = false;
    m_hasTrack = false;
    m_playbackStatus.clear();
    m_title.clear();
    m_artist.clear();
    m_artUrl.clear();
    m_trackId.clear();
    m_trackIdentity.clear();
    m_trackIdentityKnown = false;
    // 清理在途回复：旧播放器/旧曲目的 GetAll 与 Position 不得写回新状态。
    ++m_stateFetchSerial;
    invalidatePositionRequest();
    m_positionMs = 0;
    m_lengthMs = 0;
    m_positionBaseMs = 0;
    // 锚点时间与其他重锚点保持一致：置为“现在”而不是 0，避免 reset 后
    // 若已有逻辑直接按 epoch 插值时把 1970 年至今的毫秒数算进进度。
    m_positionBaseEpochMs = QDateTime::currentMSecsSinceEpoch();
    m_rate = 1.0;
    m_canSeek = false;
    m_canControl = false;
    m_canGoNext = false;
    m_canGoPrevious = false;
    m_canPlay = false;
    m_canPause = false;
}

void MediaPlayer::updatePosition()
{
    if (m_playbackStatus != QLatin1String("Playing"))
        return;
    const qint64 elapsed = QDateTime::currentMSecsSinceEpoch() - m_positionBaseEpochMs;
    const qint64 position = clampPositionToLength(m_positionBaseMs + qint64(elapsed * m_rate));
    if (position != m_positionMs) {
        m_positionMs = position;
        Q_EMIT stateChanged();
    }
}

void MediaPlayer::startPositionTimerIfNeeded()
{
    if (m_playbackStatus == QLatin1String("Playing"))
        m_positionTimer.start();
    else
        m_positionTimer.stop();
}
