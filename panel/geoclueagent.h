// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QDBusVirtualObject>
#include <QString>

class QDBusConnection;

// 进程内 GeoClue2 Agent（org.freedesktop.GeoClue2.Agent）：
// GeoClue2 要求每个用户注册一个 Agent，应用在 Start() 前必须先 AddAgent()，
// 否则 GetClient() 会一直等待 Agent 而不返回。面板没有独立的 agent 进程，
// 因此直接在 dde-shell 进程内用 QDBusVirtualObject 导出固定的 Agent 对象路径，
// 不做对象树注册（只有单节点，避免误暴露其它路径）。
//
// 授权门控：drop-in 不为宿主注册 app 段（不写 allowed=true 预授权）。
// 需要说明上游现实：GeoClue 只从 /proc/<pid>/cgroup 的 flatpak scope 解析
// xdg_id，非 flatpak 进程（包括本宿主）xdg_id 恒为 NULL，被 GeoClue 当作
// system_app 直接 complete_start()，AuthorizeApp 根本不会被调用。因此本
// Agent 不是宿主的授权闸门；宿主对小组件的边界是 Location 单例持有的
// DConfig 用户同意（未同意绝不发起请求）。
//
// 对于 GeoClue 真正回调 AuthorizeApp 的调用方（flatpak 路径），本 Agent
// 只在以下条件同时成立时授权并返回 MaxAccuracyLevel，否则一律 (false, 0)：
//   1. Location 单例已把用户位置同意同步进来（consentGranted）；
//   2. GeoClueClient 正处于一次 Start() 的在途窗口（pendingAuthorization，
//      Start 应答/失败/取消后立即关闭，成功授权一次性消费）；
//   3. 请求的 desktop id 与本进程自报的 desktop id 完全相同；
//   4. 请求精度 0 < requested <= kMaxAccuracyLevel。
// 这是尽力而为的同 id + 同意 + 在途窗口门控，不声称能替任意本地应用做
// 沙箱，也不声称能对抗恶意同 uid 进程。
class GeoClueAgent : public QDBusVirtualObject
{
    Q_OBJECT
public:
    // GeoClue2 GClueAccuracyLevel：4 = STREET（街区级）。与服务端
    // RequestedAccuracyLevel 保持一致，避免 Agent 允许的精度低于请求值。
    static constexpr uint kMaxAccuracyLevel = 4;
    static constexpr const char *kAgentPath = "/org/freedesktop/GeoClue2/Agent";

    explicit GeoClueAgent(QObject *parent = nullptr);
    ~GeoClueAgent() override;

    // 在系统总线上注册 Agent 对象路径（幂等）。失败时通过 errorMessage 返回
    // 可直接写入日志的原因，调用方应给出明确告警而不是静默重试。
    bool registerAgent(QString *errorMessage = nullptr);
    void unregisterAgent();
    bool isRegistered() const;

    // 本进程自报的桌面文件 id（与 AddAgent 参数、Client.DesktopId 一致）。
    void setOwnDesktopId(const QString &desktopId);
    QString ownDesktopId() const { return m_desktopId; }

    // 用户位置同意状态，由 Location 经 GeoClueClient 同步。
    void setConsentGranted(bool granted);
    bool consentGranted() const { return m_consentGranted; }

    // Start() 在途窗口：由 GeoClueClient 在发出 Start 前置位，Start 应答/
    // 失败/取消时清除；授权成功后一次性消费。
    void setPendingAuthorization(bool pending);
    bool pendingAuthorization() const { return m_pendingAuthorization; }

    // 授权判定 + 成功时消费在途窗口。公开以便离线单测直接验证四条件矩阵；
    // 生产路径只由 AuthorizeApp 调用。
    bool authorizeRequest(const QString &desktopId, uint requestedLevel);

    QString introspect(const QString &path) const override;
    bool handleMessage(const QDBusMessage &message, const QDBusConnection &connection) override;

private:
    bool handleProperties(const QDBusMessage &message, const QDBusConnection &connection);
    bool handleAuthorizeApp(const QDBusMessage &message, const QDBusConnection &connection);

    QString m_desktopId;
    bool m_registered = false;
    bool m_consentGranted = false;
    bool m_pendingAuthorization = false;
};
