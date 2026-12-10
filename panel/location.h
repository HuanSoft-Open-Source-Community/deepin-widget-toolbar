// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QVariantMap>

class QTimer;
class GeoClueBackend;

// 位置服务代理（QML 模块 org.deepin.widgettoolbar 1.0 的 Location 单例）。
//
// 小组件不允许直接访问 GeoClue：由宿主在用户已授予位置授权的前提下，经系统
// GeoClue2 取一次当前位置并缓存。未授权时 refresh() 立即返回 permission-denied
// 且不产生任何 D-Bus 调用；已授权时全异步请求、8s 超时、失败后 60s 内不重试，
// 成功结果缓存 15 分钟。并发 refresh 会合并为同一在途请求，force 可绕过缓存。
class Location : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool allowed READ allowed NOTIFY allowedChanged FINAL)
    Q_PROPERTY(bool loading READ loading NOTIFY loadingChanged FINAL)
    Q_PROPERTY(bool hasLocation READ hasLocation NOTIFY locationChanged FINAL)
    Q_PROPERTY(QString error READ error NOTIFY errorChanged FINAL)
    Q_PROPERTY(QVariantMap location READ location NOTIFY locationChanged FINAL)

public:
    static constexpr int kDefaultRequestTimeoutMs = 8000;
    static constexpr int kDefaultCacheTtlMs = 15 * 60 * 1000;
    static constexpr int kDefaultFailureBackoffMs = 60 * 1000;

    explicit Location(QObject *parent = nullptr);
    // 测试/替换后端用：backend 的所有权移交给 Location。
    explicit Location(GeoClueBackend *backend, QObject *parent = nullptr);
    ~Location() override;

    bool allowed() const { return m_allowed; }
    bool loading() const { return m_loading; }
    bool hasLocation() const { return !m_location.isEmpty(); }
    QString error() const { return m_error; }
    QVariantMap location() const { return m_location; }

    // 授权状态由面板按 DConfig 中的用户同意标记设置；撤销时立即丢弃缓存与在途请求。
    void setAllowed(bool allowed);

    // QML 契约：refresh(bool force = false)。QML 不支持默认参数，提供两个重载。
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void refresh(bool force);

    // 仅有测试会调整这些时限；运行期使用上面的默认值。
    void setRequestTimeoutMsForTest(int ms);
    void setFailureBackoffMsForTest(int ms);
    void setCacheTtlMsForTest(int ms);

Q_SIGNALS:
    void allowedChanged(bool allowed);
    void loadingChanged(bool loading);
    void locationChanged();
    void errorChanged(const QString &error);

private:
    void attachBackend(GeoClueBackend *backend);
    GeoClueBackend *ensureBackend();
    void startRequest();
    void abortActiveRequest();
    void setLoading(bool loading);
    void setError(const QString &error);
    void clearLocation();
    void onBackendLocationReady(quint64 requestId, const QVariantMap &location);
    void onBackendFailed(quint64 requestId, const QString &errorCode, const QString &message);
    void onRequestTimeout();

    GeoClueBackend *m_backend = nullptr;
    QTimer *m_timeoutTimer = nullptr;
    bool m_allowed = false;
    bool m_loading = false;
    QString m_error;
    QVariantMap m_location;
    bool m_hasFetched = false;
    qint64 m_fetchedAtMs = 0;
    qint64 m_backoffUntilMs = 0;
    quint64 m_activeRequestId = 0;
    quint64 m_nextRequestId = 1;
    int m_requestTimeoutMs = kDefaultRequestTimeoutMs;
    int m_cacheTtlMs = kDefaultCacheTtlMs;
    int m_failureBackoffMs = kDefaultFailureBackoffMs;
};
