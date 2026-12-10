// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "location.h"

#include "geoclueclient.h"

#include <QDateTime>
#include <QDebug>
#include <QTimer>

#include <cmath>

namespace {

QString normalizedErrorCode(const QString &code)
{
    // 对外只暴露契约中的四个错误码；实现内部错误一律归为 failed。
    static const QStringList codes = {
        QStringLiteral("permission-denied"),
        QStringLiteral("unavailable"),
        QStringLiteral("timeout"),
        QStringLiteral("failed"),
    };
    return codes.contains(code) ? code : QStringLiteral("failed");
}

} // namespace

Location::Location(QObject *parent)
    : QObject(parent)
    , m_timeoutTimer(new QTimer(this))
{
    m_timeoutTimer->setSingleShot(true);
    m_timeoutTimer->setTimerType(Qt::CoarseTimer);
    connect(m_timeoutTimer, &QTimer::timeout, this, &Location::onRequestTimeout);
}

Location::Location(GeoClueBackend *backend, QObject *parent)
    : Location(parent)
{
    if (backend)
        attachBackend(backend);
}

Location::~Location() = default;

void Location::attachBackend(GeoClueBackend *backend)
{
    if (m_backend == backend)
        return;
    if (m_backend) {
        m_backend->cancel();
        m_backend->deleteLater();
    }

    m_backend = backend;
    if (m_backend->parent() == nullptr)
        m_backend->setParent(this);

    connect(m_backend, &GeoClueBackend::locationReady, this,
            [this](quint64 requestId, const QVariantMap &location) {
                onBackendLocationReady(requestId, location);
            });
    connect(m_backend, &GeoClueBackend::failed, this,
            [this](quint64 requestId, const QString &errorCode, const QString &message) {
                onBackendFailed(requestId, errorCode, message);
            });

    // 后端可能晚于授权状态创建（惰性 GeoClueClient）：创建/替换时立即同步，
    // 否则 Agent 的 consent 会一直是 false，Start 永远等不到授权。
    m_backend->setConsentGranted(m_allowed);
}

GeoClueBackend *Location::ensureBackend()
{
    // 惰性创建：未授权时绝不触碰系统总线（也不注册 Agent）。
    if (!m_backend)
        attachBackend(new GeoClueClient(this));
    return m_backend;
}

void Location::refresh()
{
    refresh(false);
}

void Location::refresh(bool force)
{
    if (!m_allowed) {
        abortActiveRequest();
        m_hasFetched = false;
        m_fetchedAtMs = 0;
        clearLocation();
        setError(QStringLiteral("permission-denied"));
        return;
    }

    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    // 命中缓存：失败过的旧错误（如网络中断）一并清掉，UI 不再残留 error。
    if (!force && m_hasFetched && now - m_fetchedAtMs < m_cacheTtlMs) {
        setError(QString());
        return;
    }

    // 并发请求合并：已有的在途请求会同时服务后续调用（force 也不例外）。
    if (m_loading)
        return;

    // 失败退避：60s 内不再打扰 GeoClue，避免后台服务不可用时刷请求。
    if (now < m_backoffUntilMs)
        return;

    startRequest();
}

void Location::startRequest()
{
    GeoClueBackend *backend = ensureBackend();
    if (!backend) {
        setError(QStringLiteral("unavailable"));
        return;
    }

    if (m_nextRequestId == 0)
        m_nextRequestId = 1;
    m_activeRequestId = m_nextRequestId++;

    setError(QString());
    setLoading(true);

    // 先启动总超时再发请求：FakeBackend/短路径实现可能同步回包。
    if (m_timeoutTimer)
        m_timeoutTimer->start(m_requestTimeoutMs);

    backend->requestLocation(m_activeRequestId);
}

void Location::abortActiveRequest()
{
    if (m_activeRequestId != 0) {
        m_activeRequestId = 0;
        if (m_timeoutTimer)
            m_timeoutTimer->stop();
        if (m_backend)
            m_backend->cancel();
    }
    if (m_loading)
        setLoading(false);
}

void Location::setAllowed(bool allowed)
{
    if (m_allowed == allowed)
        return;

    m_allowed = allowed;
    if (!allowed) {
        // 撤销授权：先停止在途请求（GeoClueClient 会关闭授权窗口），再清除
        // Agent 侧的同意状态，确保撤销后不会有任何残留的授权窗口。
        abortActiveRequest();
        if (m_backend)
            m_backend->setConsentGranted(false);
        m_hasFetched = false;
        m_fetchedAtMs = 0;
        m_backoffUntilMs = 0;
        clearLocation();
        setError(QStringLiteral("permission-denied"));
    } else {
        if (m_backend)
            m_backend->setConsentGranted(true);
        m_backoffUntilMs = 0;
        if (m_error == QLatin1String("permission-denied"))
            setError(QString());
    }

    Q_EMIT allowedChanged(m_allowed);
}

void Location::setLoading(bool loading)
{
    if (m_loading == loading)
        return;
    m_loading = loading;
    Q_EMIT loadingChanged(m_loading);
}

void Location::setError(const QString &error)
{
    if (m_error == error)
        return;
    m_error = error;
    Q_EMIT errorChanged(m_error);
}

void Location::clearLocation()
{
    if (m_location.isEmpty())
        return;
    m_location.clear();
    Q_EMIT locationChanged();
}

void Location::onBackendLocationReady(quint64 requestId, const QVariantMap &location)
{
    if (requestId == 0 || requestId != m_activeRequestId)
        return; // 已取消请求的迟到结果

    // 先校验再收敛在途状态：坐标非法要走统一的失败路径（错误码 + 退避），
    // 若先清掉 m_activeRequestId，onBackendFailed 会把这次失败当成迟到应答丢弃。
    bool latitudeOk = false;
    bool longitudeOk = false;
    const double latitude = location.value(QStringLiteral("latitude")).toDouble(&latitudeOk);
    const double longitude = location.value(QStringLiteral("longitude")).toDouble(&longitudeOk);
    if (!latitudeOk || !longitudeOk || !std::isfinite(latitude) || !std::isfinite(longitude)
        || latitude < -90.0 || latitude > 90.0 || longitude < -180.0 || longitude > 180.0) {
        onBackendFailed(requestId, QStringLiteral("failed"),
                        QStringLiteral("backend returned an invalid location"));
        return;
    }

    if (m_timeoutTimer)
        m_timeoutTimer->stop();
    m_activeRequestId = 0;
    setLoading(false);

    // 返回结果前复查授权：在途期间用户可能已撤销授权。
    if (!m_allowed) {
        if (m_backend)
            m_backend->cancel();
        m_hasFetched = false;
        clearLocation();
        setError(QStringLiteral("permission-denied"));
        return;
    }

    QVariantMap normalized;
    normalized.insert(QStringLiteral("latitude"), latitude);
    normalized.insert(QStringLiteral("longitude"), longitude);
    normalized.insert(QStringLiteral("accuracy"), location.value(QStringLiteral("accuracy")).toDouble());
    const qint64 timestamp = location.value(QStringLiteral("timestamp")).toLongLong();
    normalized.insert(QStringLiteral("timestamp"),
                      timestamp > 0 ? timestamp : QDateTime::currentMSecsSinceEpoch());
    QString source = location.value(QStringLiteral("source")).toString();
    if (source.isEmpty())
        source = QStringLiteral("geoclue");
    normalized.insert(QStringLiteral("source"), source);
    // GeoClue 的 Description 是可选的人类可读地名：原样透传（折叠空白），
    // 缺失/空值时保留空串，由 QML 用离线地区库兜底；不改变 source/timestamp
    // 的既有归一化语义。
    normalized.insert(QStringLiteral("description"),
                      location.value(QStringLiteral("description")).toString().simplified());

    m_location = normalized;
    m_hasFetched = true;
    m_fetchedAtMs = QDateTime::currentMSecsSinceEpoch();
    m_backoffUntilMs = 0;
    setError(QString());
    Q_EMIT locationChanged();
}

void Location::onBackendFailed(quint64 requestId, const QString &errorCode, const QString &message)
{
    if (requestId == 0 || requestId != m_activeRequestId)
        return; // 已取消/被替换请求的迟到失败

    if (m_timeoutTimer)
        m_timeoutTimer->stop();
    m_activeRequestId = 0;
    setLoading(false);

    const QString code = normalizedErrorCode(errorCode);
    qWarning() << "Location: GeoClue request failed:" << code << message;
    setError(code);
    m_backoffUntilMs = QDateTime::currentMSecsSinceEpoch() + m_failureBackoffMs;
}

void Location::onRequestTimeout()
{
    if (m_activeRequestId == 0)
        return;

    m_activeRequestId = 0;
    if (m_backend)
        m_backend->cancel();
    setLoading(false);
    qWarning() << "Location: GeoClue request timed out after" << m_requestTimeoutMs << "ms";
    setError(QStringLiteral("timeout"));
    m_backoffUntilMs = QDateTime::currentMSecsSinceEpoch() + m_failureBackoffMs;
}

void Location::setRequestTimeoutMsForTest(int ms)
{
    m_requestTimeoutMs = qMax(1, ms);
}

void Location::setFailureBackoffMsForTest(int ms)
{
    m_failureBackoffMs = qMax(0, ms);
}

void Location::setCacheTtlMsForTest(int ms)
{
    m_cacheTtlMs = qMax(0, ms);
}
