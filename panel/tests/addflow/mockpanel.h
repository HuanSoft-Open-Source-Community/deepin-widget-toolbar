// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#ifndef ADD_FLOW_MOCKPANEL_H
#define ADD_FLOW_MOCKPANEL_H

#include <QObject>
#include <QStringList>
#include <QUrl>
#include <QVariant>

// AddWidgetPopup 授权流程测试替身：只实现被测 QML 实际调用的宿主契约。
// 属性名/签名与宿主 WidgetManager、WidgetToolbarPanel 保持一致，测试因此
// 不需要链接面板库，也不触碰 DConfig/D-Bus。

class MockWidgetManager : public QObject
{
    Q_OBJECT
public:
    explicit MockWidgetManager(QObject *parent = nullptr) : QObject(parent) {}

    Q_INVOKABLE QVariantList instanceIds() const { return {}; }
    Q_INVOKABLE QString displayName(const QString &) const { return {}; }
    Q_INVOKABLE QString instanceWidgetId(const QString &) const { return {}; }
    Q_INVOKABLE bool isBuiltin(const QString &) const { return false; }
    Q_INVOKABLE bool uninstallWidget(const QString &) { return true; }
    Q_INVOKABLE bool removeInstance(const QString &) { return true; }
    Q_INVOKABLE bool installFromFile(const QUrl &) { return true; }
    Q_INVOKABLE bool widgetRequiresLocation(const QString &id) const
    {
        return locationWidgets.contains(id);
    }
    Q_INVOKABLE bool widgetRequiresNetwork(const QString &id) const
    {
        return networkWidgets.contains(id);
    }
    Q_INVOKABLE bool addWidget(const QString &id)
    {
        added.append(id);
        return true;
    }

    void reset()
    {
        locationWidgets.clear();
        networkWidgets.clear();
        added.clear();
    }

    QStringList locationWidgets;
    QStringList networkWidgets;
    // 按调用顺序记录 addWidget()：断言"恰好一次、顺序正确"。
    QStringList added;

signals:
    void instancesChanged();
};

class MockPanel : public QObject
{
    Q_OBJECT
    Q_PROPERTY(QObject *widgetManager READ widgetManager CONSTANT)
    Q_PROPERTY(QVariant widgetListModel READ widgetListModel CONSTANT)
    Q_PROPERTY(QObject *popupWindow READ popupWindow WRITE setPopupWindow)
    Q_PROPERTY(bool networkConsentGranted READ networkConsentGranted WRITE setNetworkConsentGranted NOTIFY networkConsentGrantedChanged)
    Q_PROPERTY(bool locationConsentGranted READ locationConsentGranted WRITE setLocationConsentGranted NOTIFY locationConsentGrantedChanged)
    Q_PROPERTY(bool locationConsentPrompted READ locationConsentPrompted WRITE setLocationConsentPrompted NOTIFY locationConsentPromptedChanged)

public:
    explicit MockPanel(QObject *parent = nullptr) : QObject(parent) {}

    void setWidgetManager(MockWidgetManager *manager) { m_manager = manager; }
    QObject *widgetManager() const { return m_manager; }
    QVariant widgetListModel() const { return QVariantList{}; }

    QObject *popupWindow() const { return m_window; }
    void setPopupWindow(QObject *window) { m_window = window; }

    bool networkConsentGranted() const { return m_network; }
    void setNetworkConsentGranted(bool granted)
    {
        if (m_network == granted)
            return;
        m_network = granted;
        emit networkConsentGrantedChanged();
    }

    bool locationConsentGranted() const { return m_locationGranted; }
    void setLocationConsentGranted(bool granted)
    {
        if (m_locationGranted == granted)
            return;
        m_locationGranted = granted;
        // 与宿主 WidgetToolbarPanel 的 setter 一致：授权即视为已询问。
        if (granted && !m_locationPrompted) {
            m_locationPrompted = true;
            emit locationConsentPromptedChanged();
        }
        emit locationConsentGrantedChanged();
    }

    bool locationConsentPrompted() const { return m_locationPrompted; }
    void setLocationConsentPrompted(bool prompted)
    {
        if (m_locationPrompted == prompted)
            return;
        m_locationPrompted = prompted;
        emit locationConsentPromptedChanged();
    }

signals:
    void networkConsentGrantedChanged();
    void locationConsentGrantedChanged();
    void locationConsentPromptedChanged();

private:
    MockWidgetManager *m_manager = nullptr;
    QObject *m_window = nullptr;
    bool m_network = false;
    bool m_locationGranted = false;
    bool m_locationPrompted = false;
};

#endif // ADD_FLOW_MOCKPANEL_H
