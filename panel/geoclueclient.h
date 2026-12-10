// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include "geoclueagent.h"

#include <QDBusObjectPath>
#include <QObject>
#include <QString>
#include <QVariantMap>

#include <QVariantList>

#include <functional>

class QDBusMessage;

// 定位后端抽象：Location 只依赖本接口，真实实现走 GeoClue2 系统总线，
// 单元测试注入 FakeBackend 即可完全离线验证缓存/超时/退避/授权撤销等逻辑。
class GeoClueBackend : public QObject
{
    Q_OBJECT
public:
    explicit GeoClueBackend(QObject *parent = nullptr)
        : QObject(parent)
    {
    }
    ~GeoClueBackend() override = default;

    // 发起一次定位请求。允许异步：实现必须在完成后发出 locationReady 或
    // failed，且回传同一个 requestId。同一时刻只应存在一个在途请求。
    virtual void requestLocation(quint64 requestId) = 0;
    // 取消在途请求（不再回传结果；实现应停止 GeoClue 客户端，避免耗电）。
    virtual void cancel() = 0;
    // 用户位置同意状态变化：真实 GeoClue 后端据此把同意传给进程内 Agent，
    // 撤销时同时关闭授权窗口。纯逻辑/测试后端可保持默认 no-op。
    virtual void setConsentGranted(bool granted) { Q_UNUSED(granted) }

Q_SIGNALS:
    void locationReady(quint64 requestId, const QVariantMap &location);
    void failed(quint64 requestId, const QString &errorCode, const QString &message);
};

// 基于 GeoClue2 系统总线（org.freedesktop.GeoClue2）的位置后端。
//
// 完整流程：进程内 Agent 注册 → Manager.AddAgent → Manager.GetClient →
// Client.DesktopId/RequestedAccuracyLevel → 订阅 LocationUpdated → Start →
// 读取 Location 属性 → Stop。全部使用异步 D-Bus 调用，每个调用带 8s 超时，
// 绝不阻塞 UI；任一步失败映射为 QML 侧统一错误码。
class GeoClueClient : public GeoClueBackend
{
    Q_OBJECT
public:
    // GeoClue2 GClueAccuracyLevel：4 = STREET（街区级）。
    static constexpr uint kRequestedAccuracyLevel = 4;
    static constexpr int kDefaultCallTimeoutMs = 8000;
    static constexpr const char *kDesktopId = "org.deepin.dde-shell";
    static constexpr const char *kService = "org.freedesktop.GeoClue2";
    static constexpr const char *kManagerPath = "/org/freedesktop/GeoClue2/Manager";
    static constexpr const char *kManagerInterface = "org.freedesktop.GeoClue2.Manager";
    static constexpr const char *kClientInterface = "org.freedesktop.GeoClue2.Client";
    static constexpr const char *kLocationInterface = "org.freedesktop.GeoClue2.Location";
    static constexpr const char *kPropertiesInterface = "org.freedesktop.DBus.Properties";

    explicit GeoClueClient(QObject *parent = nullptr);
    ~GeoClueClient() override;

    void requestLocation(quint64 requestId) override;
    void cancel() override;
    void setConsentGranted(bool granted) override;

protected:
    using ReplyHandler = std::function<void(const QDBusMessage &reply)>;

    // 底层 D-Bus 调用（含 8s 超时）。应答代次校验在 call() 内完成，
    // 测试子类不能绕过；离线测试通过 dispatchCall() 注入传输层。
    void call(const QString &path, const QString &interface, const QString &method,
              const QVariantList &args, ReplyHandler handler);
    // 真正的 D-Bus 发送与应答等待；默认走系统总线。测试子类记录调用并
    // 手动回放应答，验证并发/迟到应答。返回 false 表示发送失败。
    virtual bool dispatchCall(const QDBusMessage &message, int timeoutMs, ReplyHandler handler);
    // 进程内 Agent 注册；测试子类可跳过真实系统总线。
    virtual bool registerAgent(QString *error);

    // 测试可见：进程内 Agent 的授权窗口状态（生产代码不依赖）。
    const GeoClueAgent &geoClueAgent() const { return m_agent; }

private:
    void getClient();
    void setClientProperty(const QString &name, const QVariant &value,
                           std::function<void(bool ok, const QString &message)> done);
    void startClient();
    void maybeReadLocation(const QString &locationPath);
    // 先试 Properties.GetAll（快速路径）；失败或缺坐标时回退逐属性 Get。
    void readLocationProperties(const QString &locationPath);
    void readLocationPropertiesByGet(const QString &locationPath);
    void finishLocation(double latitude, double longitude, double accuracy,
                        qint64 timestampSeconds, const QString &description);
    void finishSuccess(const QVariantMap &location);
    void fail(quint64 requestId, const QString &errorCode, const QString &message);
    void stopClient();
    void resetRequest();

private Q_SLOTS:
    void onLocationUpdated(const QDBusObjectPath &oldLocation, const QDBusObjectPath &newLocation);

private:
    GeoClueAgent m_agent;
    quint64 m_requestId = 0;
    QString m_clientPath;
    QString m_readingPath;
    int m_callTimeoutMs = kDefaultCallTimeoutMs;
    bool m_locationUpdatedConnected = false;
    // LocationUpdated 订阅时捕获的请求上下文：迟到信号必须同时匹配当前
    // requestId 与 clientPath，否则丢弃（防止旧信号污染新请求）。
    quint64 m_signalRequestId = 0;
    QString m_signalClientPath;
};
