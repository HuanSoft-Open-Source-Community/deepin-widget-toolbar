// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "mediaplayer.h"

#include "mprisparsing.h"
#include "mediaplayerregistry.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusError>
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
// GetAll 自有超时：D-Bus 默认 25s 才超时，期间代理无法感知失败、也无法
// 进入退避重试；4s 未回复按一次失败处理，由退避定时器接管。
constexpr int kStateFetchTimeoutMs = 4000;
// 失败退避：1s 起步、每次翻倍、30s 封顶，成功后停止并复位。
constexpr int kStateRetryInitialMs = 1000;
constexpr int kStateRetryMaxMs = 30000;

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

    // 失败退避与 GetAll 超时都是单次定时器：正常状态下不会运行。
    m_stateRetryTimer.setSingleShot(true);
    connect(&m_stateRetryTimer, &QTimer::timeout,
            this, &MediaPlayer::onStateRetryTimeout);
    m_stateFetchTimeout.setSingleShot(true);
    connect(&m_stateFetchTimeout, &QTimer::timeout,
            this, &MediaPlayer::onStateFetchTimeout);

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
    // 手动兜底：不受失败退避限制，立即重连并重取。退避计时器与间隔先复位，
    // 避免手动恢复成功后还残留一次迟到的重试。
    m_stateRetryTimer.stop();
    m_retryDelayMs = kStateRetryInitialMs;
    if (m_activeService.isEmpty()) {
        selectTarget();
        return;
    }

    // 失败期间 registry 可能已经重新发现该服务：同步一次在线状态，
    // 但即使仍标记离线也照样发一次请求（失败会走 ServiceUnknown 分支）。
    if (!m_serviceOnline && MediaPlayers::instance()
        && MediaPlayers::instance()->isRunning(m_activeService)) {
        m_serviceOnline = true;
    }
    // 属性信号是失败后的恢复通道，refresh 前确认订阅没有丢。
    ensureSubscribed();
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
        // 同一目标的恢复由失败退避/信号/owner 变化/refresh 负责；这里再发
        // 请求只会在 evict 循环里制造无界 GetAll，且会打乱退避节奏。
        return;
    }
    connectToService(target);
}

void MediaPlayer::connectToService(const QString &service)
{
    // 切换目标：停掉旧目标的退避/超时，作废旧的在途回复与订阅。
    stopStateRecovery();
    cancelStateFetch();
    unsubscribeFromService();
    if (m_watcher) {
        // 旧 watcher 已断开连接（onServiceOwnerChanged 会校验服务名），
        // 延迟销毁避免在它自己的信号回调里 delete this。
        m_watcher->deleteLater();
        m_watcher = nullptr;
    }

    resetState();
    m_activeService = service;
    m_serviceOnline = false;
    if (service.isEmpty()) {
        Q_EMIT stateChanged();
        return;
    }

    QDBusConnection bus = QDBusConnection::sessionBus();
    // WatchForOwnerChange 同时覆盖注册/注销/owner 替换；同名服务无缝交接
    // （oldOwner 非空 -> newOwner 非空）只会发 serviceOwnerChanged，必须
    // 监听它才能在服务重启后自动恢复，而不是等用户切卡或手动 refresh。
    m_watcher = new QDBusServiceWatcher(service, bus,
                                        QDBusServiceWatcher::WatchForOwnerChange,
                                        this);
    connect(m_watcher, &QDBusServiceWatcher::serviceOwnerChanged,
            this, &MediaPlayer::onServiceOwnerChanged);

    subscribeToService(service);

    // 目标来自 registry 的在线服务列表：先视为在线并立即取状态；若首次
    // GetAll 失败会打回占位态，但保留订阅等待信号/退避来恢复。
    m_serviceOnline = true;
    m_connected = true;
    fetchState();
    Q_EMIT stateChanged();
}

void MediaPlayer::subscribeToService(const QString &service)
{
    if (m_subscribed && m_subscribedService == service)
        return;
    unsubscribeFromService();
    if (service.isEmpty())
        return;

    QDBusConnection bus = QDBusConnection::sessionBus();
    // 重复 connect 会让同一信号被投递多次，因此显式记录订阅目标，
    // 只在目标变化时重新订阅。
    bus.connect(service, QLatin1String(kObjectPath),
                QLatin1String(kPropertiesInterface),
                QStringLiteral("PropertiesChanged"),
                this, SLOT(onPropertiesChanged(QDBusMessage)));
    bus.connect(service, QLatin1String(kObjectPath),
                QLatin1String(kPlayerInterface),
                QStringLiteral("Seeked"),
                this, SLOT(onSeeked(QDBusMessage)));
    m_subscribedService = service;
    m_subscribed = true;
}

void MediaPlayer::unsubscribeFromService()
{
    if (!m_subscribed)
        return;
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.disconnect(m_subscribedService, QLatin1String(kObjectPath),
                   QLatin1String(kPropertiesInterface),
                   QStringLiteral("PropertiesChanged"),
                   this, SLOT(onPropertiesChanged(QDBusMessage)));
    bus.disconnect(m_subscribedService, QLatin1String(kObjectPath),
                   QLatin1String(kPlayerInterface),
                   QStringLiteral("Seeked"),
                   this, SLOT(onSeeked(QDBusMessage)));
    m_subscribedService.clear();
    m_subscribed = false;
}

void MediaPlayer::ensureSubscribed()
{
    if (m_activeService.isEmpty())
        return;
    if (!m_subscribed || m_subscribedService != m_activeService)
        subscribeToService(m_activeService);
}

void MediaPlayer::fetchState()
{
    if (m_activeService.isEmpty())
        return;

    // 一次只保留一个在途 GetAll：新请求让旧请求的迟到回复失效。
    cancelStateFetch();
    m_stateRetryTimer.stop();

    const quint64 stateSeq = m_stateFetchSerial;
    const QString service = m_activeService;
    QDBusMessage call = QDBusMessage::createMethodCall(
        m_activeService, QLatin1String(kObjectPath),
        QLatin1String(kPropertiesInterface), QStringLiteral("GetAll"));
    call << QLatin1String(kPlayerInterface);
    QDBusPendingCallWatcher *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(call), this);
    m_stateFetchWatcher = watcher;
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this, watcher, stateSeq, service]() {
        onStateFetched(watcher, stateSeq, service);
    });
    // D-Bus 默认 25s 才超时，期间失败不可感知；自有超时把它转成一次
    // 可退避的失败，保证恢复节奏在秒级而不是分钟级。
    m_stateFetchTimeout.start(kStateFetchTimeoutMs);
}

void MediaPlayer::cancelStateFetch()
{
    m_stateFetchTimeout.stop();
    if (m_stateFetchWatcher) {
        // 断开回调后延迟销毁：已发出的请求即使回复也不会再进入我们的
        // 处理函数；再推进序号作为双保险。
        disconnect(m_stateFetchWatcher, nullptr, this, nullptr);
        m_stateFetchWatcher->deleteLater();
        m_stateFetchWatcher = nullptr;
    }
    ++m_stateFetchSerial;
}

void MediaPlayer::onStateFetched(QDBusPendingCallWatcher *watcher, quint64 stateSeq,
                                 const QString &service)
{
    if (watcher == m_stateFetchWatcher) {
        m_stateFetchWatcher = nullptr;
        m_stateFetchTimeout.stop();
    }
    QDBusPendingReply<QVariantMap> reply = *watcher;
    watcher->deleteLater();
    // 跨服务迟到的 GetAll：期间已切换播放器/重新请求/resetState，直接丢弃。
    if (stateSeq != m_stateFetchSerial || service != m_activeService)
        return;

    if (reply.isError()) {
        qWarning() << "MediaPlayer: GetAll failed:" << reply.error().name()
                   << reply.error().message();
        handleStateFetchFailure(reply.error().name());
        return;
    }

    // 成功：目标在线、已有可信状态（后续刷新失败不再清空已显示曲目），
    // 并停止退避、复位间隔。
    m_serviceOnline = true;
    m_connected = true;
    m_haveState = true;
    stopStateRecovery();
    applyProperties(reply.value(), /*fromStateFetch=*/true);
    // GetAll 不包含 Position（MPRIS 规范如此），显式补一次真实进度，
    // 修复首次连接时进度恒为 0 的问题。失败时保留本地插值。
    requestPosition();
}

void MediaPlayer::handleStateFetchFailure(const QString &errorName)
{
    const bool serviceGone =
        errorName == QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown")
        || errorName == QLatin1String("org.freedesktop.DBus.Error.NameHasNoOwner");
    if (serviceGone)
        m_serviceOnline = false;

    if (!m_haveState) {
        // 从未取到可信状态：卡片回到占位（connected=false、hasTrack=false），
        // 但订阅仍保留——目标服务一旦发信号即可立即恢复。
        // 曾成功后的刷新失败不会走到这里，已显示的曲目与连接状态保持不变。
        resetState();
        Q_EMIT stateChanged();
    }

    if (m_activeService.isEmpty() || !m_serviceOnline) {
        // 服务已不在总线上：不要无意义退避重试，交给 watcher/registry 在
        // 服务重新出现时恢复。
        stopStateRecovery();
        return;
    }
    scheduleStateRetry();
}

void MediaPlayer::scheduleStateRetry()
{
    if (m_activeService.isEmpty() || !m_serviceOnline)
        return;
    // 指数退避：1s 起步、30s 封顶。定时器只在失败后运行，成功后停止，
    // 因此正常状态下没有任何常驻轮询。
    m_stateRetryTimer.start(m_retryDelayMs);
    m_retryDelayMs = qMin(m_retryDelayMs * 2, kStateRetryMaxMs);
}

void MediaPlayer::stopStateRecovery()
{
    m_stateRetryTimer.stop();
    m_retryDelayMs = kStateRetryInitialMs;
}

void MediaPlayer::onStateRetryTimeout()
{
    fetchState();
}

void MediaPlayer::onStateFetchTimeout()
{
    // 自有超时：主动放弃在途请求（迟到回复按序号作废），按一次失败处理。
    qWarning() << "MediaPlayer: GetAll timed out after" << kStateFetchTimeoutMs << "ms";
    cancelStateFetch();
    handleStateFetchFailure(QString());
}

void MediaPlayer::recoverFromSignal()
{
    if (m_activeService.isEmpty())
        return;

    // 目标服务的任何属性/Seeked 信号都证明它仍然存活：被“首次 GetAll
    // 失败”打回占位态的代理立即恢复可见连接，并补一次完整状态。
    m_serviceOnline = true;
    if (!m_connected) {
        m_connected = true;
        stopStateRecovery();
        fetchState();
        Q_EMIT stateChanged();
        return;
    }
    if (m_stateRetryTimer.isActive()) {
        // 后台退避期间信号先到：不必等满退避，立即重取。
        fetchState();
    }
}

void MediaPlayer::onPropertiesChanged(const QDBusMessage &message)
{
    if (message.type() != QDBusMessage::SignalMessage
        || message.arguments().size() < 2) {
        return;
    }
    // 信号即恢复：即使此前 GetAll 失败把连接打回占位，只要目标服务还能
    // 发属性信号，就先恢复连接并补拉一次完整状态。
    recoverFromSignal();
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
    // Seeked 同样证明目标服务存活：未连接时先恢复连接并补拉状态。
    recoverFromSignal();
    const qlonglong positionUs = message.arguments().at(0).toLongLong();
    // Seeked 是播放器的权威进度，作废所有在途 Position 查询。
    invalidatePositionRequest();
    m_positionMs = positionUs / 1000;
    m_positionBaseMs = m_positionMs;
    m_positionBaseEpochMs = QDateTime::currentMSecsSinceEpoch();
    Q_EMIT stateChanged();
}

void MediaPlayer::onServiceOwnerChanged(const QString &service, const QString &oldOwner,
                                        const QString &newOwner)
{
    Q_UNUSED(oldOwner)
    if (service != m_activeService)
        return;

    if (newOwner.isEmpty()) {
        // 服务下线：作废在途请求与订阅，清空可见状态，交给 registry 重新
        // 选择目标（切换其他播放器或回到占位）。
        const QString lostService = m_activeService;
        stopStateRecovery();
        cancelStateFetch();
        unsubscribeFromService();
        if (m_watcher) {
            m_watcher->deleteLater();
            m_watcher = nullptr;
        }
        resetState();
        m_serviceOnline = false;
        m_activeService.clear();
        Q_EMIT stateChanged();
        // registry 与本地 watcher 各有一条 NameOwnerChanged 投递路径，先后
        // 顺序不确定：若 registry 尚未移除该服务，它随后发出的 playersChanged
        // 会再选目标；此时立即 selectTarget 可能把刚下线的服务又连上。
        if (!MediaPlayers::instance()
            || !MediaPlayers::instance()->isRunning(lostService)) {
            selectTarget();
        }
        return;
    }

    // 同名服务重新注册或 owner 无缝交接（oldOwner 非空 -> newOwner 非空）：
    // 新进程的状态与旧进程无关，必须重置并重取，不能沿用旧曲目；同样
    // 不需要用户切卡或手动 refresh。
    stopStateRecovery();
    cancelStateFetch();
    resetState();
    m_serviceOnline = true;
    m_connected = true;
    fetchState();
    Q_EMIT stateChanged();
}

void MediaPlayer::onPlayersChanged()
{
    selectTarget();
}

void MediaPlayer::applyProperties(const QVariantMap &props, bool fromStateFetch)
{
    bool changed = false;
    bool trackChanged = false;
    if (!props.isEmpty()) {
        // 收到可信属性即视为“已有状态”：之后刷新失败不再清空已显示内容。
        m_haveState = true;
    }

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
    m_connected = false;
    // 本次目标生命周期内已没有可信状态；之后的首次失败会显示占位。
    m_haveState = false;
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
