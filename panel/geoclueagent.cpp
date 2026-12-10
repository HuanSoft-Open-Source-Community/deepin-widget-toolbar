// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "geoclueagent.h"

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusVariant>
#include <QDebug>
#include <QVariantMap>

namespace {
constexpr const char *kAgentInterface = "org.freedesktop.GeoClue2.Agent";
constexpr const char *kPropertiesInterface = "org.freedesktop.DBus.Properties";
constexpr const char *kMaxAccuracyProperty = "MaxAccuracyLevel";
} // namespace

GeoClueAgent::GeoClueAgent(QObject *parent)
    : QDBusVirtualObject(parent)
    , m_desktopId(QStringLiteral("org.deepin.dde-shell"))
{
}

GeoClueAgent::~GeoClueAgent()
{
    unregisterAgent();
}

void GeoClueAgent::setOwnDesktopId(const QString &desktopId)
{
    if (!desktopId.isEmpty())
        m_desktopId = desktopId;
}

void GeoClueAgent::setConsentGranted(bool granted)
{
    m_consentGranted = granted;
}

void GeoClueAgent::setPendingAuthorization(bool pending)
{
    m_pendingAuthorization = pending;
}

bool GeoClueAgent::authorizeRequest(const QString &desktopId, uint requestedLevel)
{
    const bool sameDesktop = !desktopId.isEmpty() && desktopId == m_desktopId;
    const bool levelAllowed = requestedLevel > 0 && requestedLevel <= kMaxAccuracyLevel;
    const bool authorized = m_consentGranted && m_pendingAuthorization
        && sameDesktop && levelAllowed;

    if (!authorized) {
        qInfo() << "GeoClueAgent: denied location authorization for" << desktopId
                << "requested accuracy" << requestedLevel
                << "consent" << m_consentGranted
                << "pending" << m_pendingAuthorization
                << "sameDesktop" << sameDesktop;
        return false;
    }

    // 一次性消费：同一次 Start 只授权一次，后续回调必须重新打开窗口。
    m_pendingAuthorization = false;
    qInfo() << "GeoClueAgent: authorized own in-flight request" << desktopId
            << "accuracy" << requestedLevel;
    return true;
}

bool GeoClueAgent::isRegistered() const
{
    return m_registered;
}

bool GeoClueAgent::registerAgent(QString *errorMessage)
{
    if (m_registered)
        return true;

    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected()) {
        if (errorMessage)
            *errorMessage = QStringLiteral("system bus is not connected");
        return false;
    }

    // 单节点注册：只导出 Agent 这一个对象路径，不整棵树注册。
    if (!bus.registerVirtualObject(QLatin1String(kAgentPath), this, QDBusConnection::SingleNode)) {
        if (errorMessage) {
            const QDBusError error = bus.lastError();
            *errorMessage = error.isValid() ? error.message()
                                            : QStringLiteral("registerVirtualObject failed");
        }
        return false;
    }

    m_registered = true;
    return true;
}

void GeoClueAgent::unregisterAgent()
{
    // QDBusConnection 没有 unregisterVirtualObject：虚拟对象随连接销毁，
    // 或由同一路径的再次注册替换。Agent 的生命周期与宿主进程一致
    // （Location 单例），因此这里只复位状态位，不再对总线做解绑。
    m_registered = false;
}

QString GeoClueAgent::introspect(const QString &path) const
{
    if (path != QLatin1String(kAgentPath))
        return QString();

    return QStringLiteral(
        "<!DOCTYPE node PUBLIC \"-//freedesktop//DTD D-BUS Object Introspection 1.0//EN\"\n"
        " \"http://www.freedesktop.org/standards/dbus/1.0/introspect.dtd\">\n"
        "<node>\n"
        "  <interface name=\"org.freedesktop.GeoClue2.Agent\">\n"
        "    <method name=\"AuthorizeApp\">\n"
        "      <arg name=\"desktop_id\" type=\"s\" direction=\"in\"/>\n"
        "      <arg name=\"req_accuracy_level\" type=\"u\" direction=\"in\"/>\n"
        "      <arg name=\"authorized\" type=\"b\" direction=\"out\"/>\n"
        "      <arg name=\"allowed_accuracy_level\" type=\"u\" direction=\"out\"/>\n"
        "    </method>\n"
        "    <property name=\"MaxAccuracyLevel\" type=\"u\" access=\"read\"/>\n"
        "  </interface>\n"
        "  <interface name=\"org.freedesktop.DBus.Properties\">\n"
        "    <method name=\"Get\">\n"
        "      <arg name=\"interface_name\" type=\"s\" direction=\"in\"/>\n"
        "      <arg name=\"property_name\" type=\"s\" direction=\"in\"/>\n"
        "      <arg name=\"value\" type=\"v\" direction=\"out\"/>\n"
        "    </method>\n"
        "    <method name=\"GetAll\">\n"
        "      <arg name=\"interface_name\" type=\"s\" direction=\"in\"/>\n"
        "      <arg name=\"properties\" type=\"a{sv}\" direction=\"out\"/>\n"
        "    </method>\n"
        "    <method name=\"Set\">\n"
        "      <arg name=\"interface_name\" type=\"s\" direction=\"in\"/>\n"
        "      <arg name=\"property_name\" type=\"s\" direction=\"in\"/>\n"
        "      <arg name=\"value\" type=\"v\" direction=\"in\"/>\n"
        "    </method>\n"
        "  </interface>\n"
        "</node>\n");
}

bool GeoClueAgent::handleMessage(const QDBusMessage &message, const QDBusConnection &connection)
{
    if (message.path() != QLatin1String(kAgentPath))
        return false;

    const QString interface = message.interface();
    if (interface == QLatin1String(kPropertiesInterface))
        return handleProperties(message, connection);

    if (!interface.isEmpty() && interface != QLatin1String(kAgentInterface))
        return false;

    if (message.member() == QLatin1String("AuthorizeApp"))
        return handleAuthorizeApp(message, connection);

    if (message.member() == QLatin1String("Introspect")) {
        connection.send(message.createReply(introspect(message.path())));
        return true;
    }

    // 其他接口交给 QDBusVirtualObject 基类；Agent 接口上的未知方法直接回错误，
    // 避免调用方一直等 reply。
    if (interface == QLatin1String(kAgentInterface)) {
        connection.send(message.createErrorReply(QDBusError::UnknownMethod,
                                                 QStringLiteral("unknown method %1")
                                                     .arg(message.member())));
        return true;
    }
    return false;
}

bool GeoClueAgent::handleProperties(const QDBusMessage &message, const QDBusConnection &connection)
{
    if (message.member() == QLatin1String("Get")) {
        const QVariantList args = message.arguments();
        if (args.size() < 2) {
            connection.send(message.createErrorReply(QDBusError::InvalidArgs,
                                                     QStringLiteral("Get expects interface_name and property_name")));
            return true;
        }
        if (args.at(1).toString() != QLatin1String(kMaxAccuracyProperty)) {
            connection.send(message.createErrorReply(QDBusError::UnknownProperty,
                                                     QStringLiteral("unknown property %1").arg(args.at(1).toString())));
            return true;
        }
        connection.send(message.createReply(QVariantList{QVariant::fromValue(QDBusVariant(QVariant::fromValue(kMaxAccuracyLevel)))}));
        return true;
    }

    if (message.member() == QLatin1String("GetAll")) {
        QVariantMap properties;
        properties.insert(QLatin1String(kMaxAccuracyProperty), QVariant::fromValue(kMaxAccuracyLevel));
        connection.send(message.createReply(QVariantList{properties}));
        return true;
    }

    if (message.member() == QLatin1String("Set")) {
        connection.send(message.createErrorReply(QDBusError::PropertyReadOnly,
                                                 QStringLiteral("%1 is read-only").arg(QLatin1String(kMaxAccuracyProperty))));
        return true;
    }

    connection.send(message.createErrorReply(QDBusError::UnknownMethod,
                                             QStringLiteral("unknown method %1").arg(message.member())));
    return true;
}

bool GeoClueAgent::handleAuthorizeApp(const QDBusMessage &message, const QDBusConnection &connection)
{
    const QVariantList args = message.arguments();
    const QString desktopId = args.value(0).toString();
    const uint requestedLevel = args.value(1).toUInt();

    // 四条件门控集中在 authorizeRequest()（consent + 在途窗口 + 同 desktop id
    // + 精度），授权成功即消费在途窗口；其它应用或过期窗口一律拒绝。
    const bool authorized = authorizeRequest(desktopId, requestedLevel);

    connection.send(message.createReply(QVariantList{authorized, static_cast<unsigned int>(authorized ? kMaxAccuracyLevel : 0)}));
    return true;
}
