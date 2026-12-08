// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "lyricssource.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDBusServiceWatcher>
#include <QDebug>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>

namespace {
constexpr auto kService = "org.mpris.MediaPlayer2.ter_music";
constexpr auto kObjectPath = "/org/mpris/MediaPlayer2";
// Ter-Music 歌词 API v7 的接口名（v7 完成命名空间迁移）；
// 按用户要求只认新名，不回退 v7 之前的旧接口（不做兼容/兜底）
constexpr auto kInterface = "cn.org.huansoft.ter_music.Lyrics";
constexpr auto kGetLyrics = "GetLyrics";
constexpr auto kLyricsChanged = "LyricsChanged";

// char_sung/char_total 按 Unicode 码点计数，而 QString 以 UTF-16 存储：
// 逐字切分必须按码点前进，避免把代理对（如 emoji）切成半个字符。
QString leftByCodePoints(const QString &text, int count)
{
    if (count <= 0)
        return QString();

    int units = 0;
    int seen = 0;
    while (units < text.size() && seen < count) {
        if (text.at(units).isHighSurrogate() && units + 1 < text.size()
                && text.at(units + 1).isLowSurrogate())
            units += 2;
        else
            ++units;
        ++seen;
    }
    return text.left(units);
}
}

LyricsSource::LyricsSource(QObject *parent)
    : QObject(parent)
{
    QDBusConnection bus = QDBusConnection::sessionBus();

    // 监听播放器总线上线/下线（WatchForOwnerChange 只通知变化，不含当前状态）
    auto *watcher = new QDBusServiceWatcher(QString::fromLatin1(kService),
                                            bus,
                                            QDBusServiceWatcher::WatchForOwnerChange,
                                            this);
    connect(watcher, &QDBusServiceWatcher::serviceRegistered, this, &LyricsSource::onServiceRegistered);
    connect(watcher, &QDBusServiceWatcher::serviceUnregistered, this, &LyricsSource::onServiceUnregistered);

    // 订阅歌词快照变化：服务未运行期间不会收到消息，上线后信号自然送达
    bus.connect(QString::fromLatin1(kService),
                QString::fromLatin1(kObjectPath),
                QString::fromLatin1(kInterface),
                QString::fromLatin1(kLyricsChanged),
                this,
                SLOT(onLyricsChanged(QString)));

    // 面板启动时播放器可能已在运行：同步一次连接状态并拉取快照
    if (bus.interface() && bus.interface()->isServiceRegistered(QString::fromLatin1(kService)))
        onServiceRegistered(QString::fromLatin1(kService));
}

bool LyricsSource::connected() const
{
    return m_connected;
}

bool LyricsSource::hasTrack() const
{
    return m_hasTrack;
}

bool LyricsSource::hasLyrics() const
{
    return m_hasLyrics;
}

bool LyricsSource::hasTimestamps() const
{
    return m_hasTimestamps;
}

QString LyricsSource::activeText() const
{
    return m_activeText;
}

QString LyricsSource::nextText() const
{
    return m_nextText;
}

QString LyricsSource::lineAText() const
{
    return m_lineAText;
}

QString LyricsSource::lineBText() const
{
    return m_lineBText;
}

bool LyricsSource::activeLineA() const
{
    return m_activeLineA;
}

QString LyricsSource::trackId() const
{
    return m_trackId;
}

bool LyricsSource::karaokeActive() const
{
    return m_karaokeActive;
}

int LyricsSource::charSung() const
{
    return m_charSung;
}

int LyricsSource::charTotal() const
{
    return m_charTotal;
}

QString LyricsSource::sungText() const
{
    return m_sungText;
}

QString LyricsSource::unsungText() const
{
    return m_unsungText;
}

void LyricsSource::refresh()
{
    const QDBusMessage call = QDBusMessage::createMethodCall(
        QString::fromLatin1(kService),
        QString::fromLatin1(kObjectPath),
        QString::fromLatin1(kInterface),
        QString::fromLatin1(kGetLyrics));

    auto *callWatcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(call), this);
    connect(callWatcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *watcher) {
        watcher->deleteLater();
        QDBusPendingReply<QString> reply = *watcher;
        if (reply.isError()) {
            qWarning() << "LyricsSource: GetLyrics failed:" << reply.error().message();
            return;
        }
        applySnapshot(reply.value());
    });
}

void LyricsSource::onServiceRegistered(const QString &service)
{
    Q_UNUSED(service)
    if (m_connected)
        return;
    m_connected = true;
    Q_EMIT connectedChanged();
    refresh();
}

void LyricsSource::onServiceUnregistered(const QString &service)
{
    Q_UNUSED(service)
    if (!m_connected)
        return;
    m_connected = false;
    Q_EMIT connectedChanged();
    const bool karaokeDiff = resetSnapshot();
    Q_EMIT lyricsChanged();
    if (karaokeDiff)
        Q_EMIT karaokeChanged();
}

void LyricsSource::onLyricsChanged(const QString &payload)
{
    applySnapshot(payload);
}

void LyricsSource::applySnapshot(const QString &payload)
{
    if (payload.isEmpty() || payload == m_lastPayload)
        return;

    const QJsonDocument doc = QJsonDocument::fromJson(payload.toUtf8());
    if (!doc.isObject())
        return;
    const QJsonObject obj = doc.object();

    // A/B 双缓冲：active_line 指向当前槽位，另一槽位为下一句
    const QString activeLine = obj.value("active_line").toString();
    const QJsonObject lineA = obj.value("line_a").toObject();
    const QJsonObject lineB = obj.value("line_b").toObject();
    const QString textA = lineA.value("text").toString();
    const QString textB = lineB.value("text").toString();

    const bool hasLyrics = obj.value("has_lyrics").toBool();
    const bool hasTimestamps = obj.value("has_timestamps").toBool();
    const QString trackId = obj.value("track_id").toString();

    // 槽位固定映射：line A / line B 始终对应快照的 line_a / line_b，
    // 活动槽由 active_line 决定（null 按 A 处理，与 activeText 语义一致）
    QString activeText;
    QString nextText;
    if (activeLine == QLatin1String("B")) {
        activeText = textB;
        nextText = textA;
    } else {
        activeText = textA;
        nextText = textB;
    }

    // 逐字信息：char_sung/char_total 是活动句的 Unicode 码点计数，
    // 缺字段（v4 核）或脏数据按 0 处理，char_sung 钳制到 [0, charTotal]
    const int charTotal = qMax(0, obj.value("char_total").toInt(0));
    const int charSung = qBound(0, obj.value("char_sung").toInt(0), charTotal);

    // 按码点切分 activeText；无逐字信息时降级为整句未唱
    QString sungText;
    QString unsungText;
    if (charTotal > 0) {
        sungText = leftByCodePoints(activeText, charSung);
        unsungText = activeText.mid(sungText.size());
    } else {
        unsungText = activeText;
    }

    const bool karaokeActive = hasLyrics && !activeLine.isEmpty()
            && charTotal > 0 && !activeText.isEmpty();
    const bool activeLineA = activeLine != QLatin1String("B");
    const bool hasTrack = !trackId.isEmpty();

    // 文本/曲目内容变化走 lyricsChanged；逐字 tick 只走 karaokeChanged
    const bool textChanged = m_hasTrack != hasTrack
            || m_hasLyrics != hasLyrics
            || m_hasTimestamps != hasTimestamps
            || m_activeText != activeText
            || m_nextText != nextText
            || m_lineAText != textA
            || m_lineBText != textB
            || m_activeLineA != activeLineA
            || m_trackId != trackId;
    const bool karaokePropertyChanged = m_karaokeActive != karaokeActive
            || m_charSung != charSung
            || m_charTotal != charTotal
            || m_sungText != sungText
            || m_unsungText != unsungText;

    m_hasLyrics = hasLyrics;
    m_hasTimestamps = hasTimestamps;
    m_trackId = trackId;
    m_hasTrack = hasTrack;
    m_lineAText = textA;
    m_lineBText = textB;
    m_activeLineA = activeLineA;
    m_activeText = activeText;
    m_nextText = nextText;
    m_karaokeActive = karaokeActive;
    m_charSung = charSung;
    m_charTotal = charTotal;
    m_sungText = sungText;
    m_unsungText = unsungText;

    m_lastPayload = payload;
    if (textChanged)
        Q_EMIT lyricsChanged();
    if (karaokePropertyChanged)
        Q_EMIT karaokeChanged();
}

bool LyricsSource::resetSnapshot()
{
    const bool karaokeDiff = m_karaokeActive || m_charSung != 0 || m_charTotal != 0
            || !m_sungText.isEmpty() || !m_unsungText.isEmpty();

    m_hasTrack = false;
    m_hasLyrics = false;
    m_hasTimestamps = false;
    m_activeText.clear();
    m_nextText.clear();
    m_lineAText.clear();
    m_lineBText.clear();
    m_activeLineA = true;
    m_trackId.clear();
    m_karaokeActive = false;
    m_charSung = 0;
    m_charTotal = 0;
    m_sungText.clear();
    m_unsungText.clear();
    m_lastPayload.clear();
    return karaokeDiff;
}
