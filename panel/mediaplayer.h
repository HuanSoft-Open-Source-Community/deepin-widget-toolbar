// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QTimer>
#include <QVariantMap>

class QDBusMessage;
class QDBusPendingCallWatcher;
class QDBusServiceWatcher;

// MPRIS 播放器代理（QML 可创建类型 org.deepin.widgettoolbar/MediaPlayer）：
// 每个播放控制器小组件实例创建一个，按 mode/service 绑定目标播放器，
// 订阅播放器属性变化，向 QML 暴露曲目/封面/进度/能力，并转发控制与 seek。
class MediaPlayer : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY modeChanged)
    Q_PROPERTY(QString service READ service WRITE setService NOTIFY serviceChanged)
    Q_PROPERTY(QString activeService READ activeService NOTIFY stateChanged)
    Q_PROPERTY(QString playerName READ playerName NOTIFY stateChanged)
    Q_PROPERTY(bool connected READ connected NOTIFY stateChanged)
    Q_PROPERTY(bool hasTrack READ hasTrack NOTIFY stateChanged)
    Q_PROPERTY(QString playbackStatus READ playbackStatus NOTIFY stateChanged)
    Q_PROPERTY(QString title READ title NOTIFY stateChanged)
    Q_PROPERTY(QString artist READ artist NOTIFY stateChanged)
    Q_PROPERTY(QString artUrl READ artUrl NOTIFY stateChanged)
    Q_PROPERTY(qint64 positionMs READ positionMs NOTIFY stateChanged)
    Q_PROPERTY(qint64 lengthMs READ lengthMs NOTIFY stateChanged)
    Q_PROPERTY(bool canSeek READ canSeek NOTIFY stateChanged)
    Q_PROPERTY(bool canControl READ canControl NOTIFY stateChanged)
    Q_PROPERTY(bool canGoNext READ canGoNext NOTIFY stateChanged)
    Q_PROPERTY(bool canGoPrevious READ canGoPrevious NOTIFY stateChanged)
    Q_PROPERTY(bool canPlay READ canPlay NOTIFY stateChanged)
    Q_PROPERTY(bool canPause READ canPause NOTIFY stateChanged)

public:
    explicit MediaPlayer(QObject *parent = nullptr);

    QString mode() const;
    void setMode(const QString &mode);

    QString service() const;
    void setService(const QString &service);

    QString activeService() const;
    QString playerName() const;
    bool connected() const;
    bool hasTrack() const;
    QString playbackStatus() const;
    QString title() const;
    QString artist() const;
    QString artUrl() const;
    qint64 positionMs() const;
    qint64 lengthMs() const;
    bool canSeek() const;
    bool canControl() const;
    bool canGoNext() const;
    bool canGoPrevious() const;
    bool canPlay() const;
    bool canPause() const;

    Q_INVOKABLE void playPause();
    Q_INVOKABLE void next();
    Q_INVOKABLE void previous();
    Q_INVOKABLE void seek(qint64 ms);
    Q_INVOKABLE void refresh();

Q_SIGNALS:
    void modeChanged();
    void serviceChanged();
    void stateChanged();

private Q_SLOTS:
    void onPropertiesChanged(const QDBusMessage &message);
    void onSeeked(const QDBusMessage &message);
    void onServiceOwnerChanged(const QString &service, const QString &oldOwner,
                               const QString &newOwner);
    void onPlayersChanged();
    void onStateFetched(QDBusPendingCallWatcher *watcher, quint64 stateSeq,
                        const QString &service);
    void onStateFetchTimeout();
    void onStateRetryTimeout();

private:
    void selectTarget();
    void connectToService(const QString &service);
    void subscribeToService(const QString &service);
    void unsubscribeFromService();
    void ensureSubscribed();
    void fetchState();
    void cancelStateFetch();
    void handleStateFetchFailure(const QString &errorName);
    void scheduleStateRetry();
    void stopStateRecovery();
    void recoverFromSignal();
    void applyProperties(const QVariantMap &props, bool fromStateFetch = false);
    bool parseMetadata(const QVariant &metadata);
    void requestPosition();
    void invalidatePositionRequest();
    qint64 clampPositionToLength(qint64 positionMs) const;
    void resetState();
    void updatePosition();
    void startPositionTimerIfNeeded();

    QString m_mode = QStringLiteral("auto");
    QString m_service;
    QString m_activeService;
    QDBusServiceWatcher *m_watcher = nullptr;

    // ---- 连接状态机不变量 ----
    // m_activeService 为空表示没有目标服务。
    // m_serviceOnline 表示目标总线名当前有 owner（由 watcher 维护）。
    // m_subscribed 表示已对 m_subscribedService 订阅 PropertiesChanged/Seeked。
    // m_connected 表示对外可见的“已绑定在线目标”；首次 GetAll 失败会打回
    //   false 显示占位，成功或收到目标信号后恢复。
    // m_haveState 表示本次目标生命周期内是否拿到过可信状态：用于区分
    //   “首次失败清空占位”与“刷新失败保留已显示曲目”。
    bool m_connected = false;
    bool m_serviceOnline = false;
    bool m_subscribed = false;
    QString m_subscribedService;
    bool m_haveState = false;
    bool m_hasTrack = false;
    QString m_playbackStatus;
    QString m_title;
    QString m_artist;
    QString m_artUrl;
    QString m_trackId;
    // 曲目身份：mpris:trackid 优先，缺失时用 title+artist 兜底；
    // 首次加载视为换曲（m_trackIdentityKnown == false）。
    QString m_trackIdentity;
    bool m_trackIdentityKnown = false;
    // 在途 GetAll 序号：切服务/重发/resetState 递增，迟到的 GetAll 回复必须丢弃。
    quint64 m_stateFetchSerial = 0;
    // 在途 GetAll 的 watcher 与自有超时：默认 D-Bus 25s 悬挂会把恢复拖死，
    // 这里用 4s 超时把它转成一次可退避的失败。
    QDBusPendingCallWatcher *m_stateFetchWatcher = nullptr;
    // 失败退避：仅在失败后启动的单次定时器，成功后停止；1s 起、30s 封顶。
    // 注意：这不是常驻轮询定时器，无失败时永远处于停止状态。
    QTimer m_stateRetryTimer;
    int m_retryDelayMs = 1000;
    QTimer m_stateFetchTimeout;
    // 在途 Position 查询序号，换曲/换服务/seek/Seeked/resetState 递增使其失效。
    quint64 m_positionRequestSeq = 0;
    qint64 m_positionMs = 0;
    qint64 m_lengthMs = 0;
    qint64 m_positionBaseMs = 0;
    qint64 m_positionBaseEpochMs = 0;
    double m_rate = 1.0;

    bool m_canSeek = false;
    bool m_canControl = false;
    bool m_canGoNext = false;
    bool m_canGoPrevious = false;
    bool m_canPlay = false;
    bool m_canPause = false;

    QTimer m_positionTimer;
};
