// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// AddWidgetPopup 首次添加授权流程（位置 → 网络）的入库自动化测试。
//
// 策略：不复制被测 QML，而是由 QML 引擎真实加载仓库 panel/package/
// AddWidgetPopup.qml；用本目录 overlay/ 遮蔽宿主模块 org.deepin.ds，
// 以测试替身 Panel/PanelPopup 注入 mock widgetManager 与授权状态。
// 被测文件里的 QT_TR/qsTr 源串按英文原文匹配，授权状态断言直接读 mock
// 属性，因此测试不依赖 DConfig、D-Bus 或真实桌面会话。
//
// 运行：ctest -R addflow（CMake 为测试进程设置 QT_QPA_PLATFORM=offscreen 与
// 所用 Qt 的插件/QML 路径）。直接执行二进制时需自行提供同样的环境变量。

#include "mockpanel.h"

#include <QElapsedTimer>
#include <QFileInfo>
#include <QGuiApplication>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QQuickWindow>
#include <QScopedPointer>
#include <QtTest/QtTest>

#include <functional>

namespace {

constexpr int kPopupTimeoutMs = 3000;
constexpr int kActionSettleMs = 80;

// 遍历根对象的 QObject 子树，找出任意已打开的 Popup（QQuickPopup）。
QObject *openedPopup(QObject *root, const QString &textToMatch = QString())
{
    if (!root)
        return nullptr;
    const auto all = root->findChildren<QObject *>();
    for (QObject *object : all) {
        if (object->metaObject()->indexOfProperty("opened") < 0
                || !object->property("opened").toBool()) {
            continue;
        }
        if (textToMatch.isEmpty() || object->findChildren<QObject *>().isEmpty()) {
            return object;
        }
        bool matched = false;
        const auto descendants = object->findChildren<QObject *>();
        for (QObject *child : descendants) {
            const QVariant text = child->property("text");
            if (text.isValid() && text.toString() == textToMatch) {
                matched = true;
                break;
            }
        }
        if (matched)
            return object;
    }
    return nullptr;
}

int openedPopupCount(QObject *root)
{
    if (!root)
        return 0;
    int count = 0;
    const auto all = root->findChildren<QObject *>();
    for (QObject *object : all) {
        if (object->metaObject()->indexOfProperty("opened") >= 0
                && object->property("opened").toBool()) {
            ++count;
        }
    }
    return count;
}

bool popupHasText(QObject *popup, const QString &needle)
{
    if (!popup)
        return false;
    const auto all = popup->findChildren<QObject *>();
    for (QObject *object : all) {
        const QVariant text = object->property("text");
        if (text.isValid() && text.toString() == needle)
            return true;
    }
    return false;
}

QStringList visibleTexts(QObject *root)
{
    QStringList texts;
    if (!root)
        return texts;
    const auto all = root->findChildren<QObject *>();
    for (QObject *object : all) {
        const QVariant text = object->property("text");
        if (text.isValid() && !text.toString().trimmed().isEmpty())
            texts.append(text.toString());
    }
    return texts;
}

QObject *findButtonWithText(QObject *root, const QString &text)
{
    if (!root)
        return nullptr;
    const auto all = root->findChildren<QObject *>();
    for (QObject *object : all) {
        const QVariant value = object->property("text");
        if (!value.isValid() || value.toString() != text)
            continue;
        if (object->metaObject()->indexOfMethod("click()") >= 0)
            return object;
    }
    return nullptr;
}

QStringList openPopupTexts(QObject *root)
{
    QStringList texts;
    if (!root)
        return texts;
    const auto all = root->findChildren<QObject *>();
    for (QObject *object : all) {
        if (object->metaObject()->indexOfProperty("opened") >= 0
                && object->property("opened").toBool()) {
            const auto descendants = object->findChildren<QObject *>();
            for (QObject *child : descendants) {
                const QVariant text = child->property("text");
                if (text.isValid() && !text.toString().trimmed().isEmpty())
                    texts.append(text.toString());
            }
        }
    }
    return texts;
}

} // namespace

class AddFlowTest : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();
    void cleanupTestCase();
    void cleanup();

    // 顺序与弹窗内容
    void locationPromptPrecedesNetworkPrompt();
    void atMostOneConsentPopupDuringFlow();

    // 位置步骤五个出口：Allow / Not Now / Esc / close / 已授权 / 已询问
    void allowLocationThenAllowNetworkAddsOnce();
    void notNowStillContinuesToNetworkAndAdds();
    void escapeOnLocationContinuesToNetworkAndAdds();
    void closeOnLocationContinuesToNetworkAndAdds();
    void alreadyGrantedSkipsLocationPrompt();
    void alreadyPromptedSkipsLocationPrompt();
    void keyboardEnterActivatesAllow();

    // 组件能力分支与取消
    void locationOnlyWidgetAddsWithoutNetworkPrompt();
    void networkOnlyWidgetSkipsLocationPrompt();
    void networkDeclineCancelsWithoutGhostCard();

    // 卸载/重装生命周期（uninstall.sh 会 reset 两个位置键）
    void uninstallResetRestoresLocationPrompt();

    // 状态复位 / 防重复
    void hidingPanelClearsPendingState();
    void repeatedRequestDoesNotStackPopupsOrAddTwice();
    void pendingIdsResetAfterEveryPath();

private:
    bool prepare(const QString &widgetId, bool requiresLocation, bool requiresNetwork,
                 bool locationGranted = false, bool locationPrompted = false,
                 bool networkGranted = false);
    void destroyRoot();
    void resetPanelConsents();

    bool requestAdd(const QString &widgetId);
    bool clickButton(const QString &text);
    bool pressKey(int key);
    QObject *waitForPopup(const QString &text, int timeoutMs = kPopupTimeoutMs);
    bool waitUntil(const std::function<bool()> &predicate, int timeoutMs = kPopupTimeoutMs);

    QObject *findPopupWithText(const QString &text) const;
    QString prop(const char *name) const;
    bool panelBool(const char *name) const;
    QString stateDescription() const;

    QQmlEngine *m_engine = nullptr;
    QQmlComponent *m_component = nullptr;
    QScopedPointer<QObject> m_panelHolder;
    QScopedPointer<QObject> m_root;
    QQuickWindow *m_hostWindow = nullptr;
    QObject *m_panel = nullptr;
    MockWidgetManager *m_manager = nullptr;
};

void AddFlowTest::initTestCase()
{
    QVERIFY2(QFileInfo::exists(QStringLiteral(ADD_FLOW_PACKAGE_DIR "/AddWidgetPopup.qml")),
             "被测 AddWidgetPopup.qml 不存在；检查 CMake 传入的 ADD_FLOW_PACKAGE_DIR");
    QVERIFY2(QFileInfo::exists(QStringLiteral(ADD_FLOW_OVERLAY_DIR "/org/deepin/ds/qmldir")),
             "overlay 模块缺失；检查 ADD_FLOW_OVERLAY_DIR");

    m_engine = new QQmlEngine(this);

    // addImportPath 追加到搜索列表尾部，后加入者优先：overlay 必须最后加入，
    // 否则会先命中宿主安装的 org.deepin.ds（dde-shell 插件模块）。
    m_engine->addImportPath(QStringLiteral(ADD_FLOW_QT_QML_DIR));
    m_engine->addImportPath(QStringLiteral(ADD_FLOW_PACKAGE_DIR));
    m_engine->addImportPath(QStringLiteral(ADD_FLOW_OVERLAY_DIR));

    QQmlComponent panelHolderComponent(m_engine);
    panelHolderComponent.setData(
            "import QtQuick\n"
            "import org.deepin.ds 1.0\n"
            "QtObject { readonly property var panel: Panel }\n",
            QUrl(QStringLiteral("qrc:/addflow-panel-holder.qml")));
    QVERIFY2(!panelHolderComponent.isError(),
             qPrintable(panelHolderComponent.errorString()));
    m_panelHolder.reset(panelHolderComponent.create());
    QVERIFY2(m_panelHolder, qPrintable(panelHolderComponent.errorString()));
    m_panel = m_panelHolder->property("panel").value<QObject *>();
    QVERIFY2(m_panel, "无法从 overlay 取得 Panel 单例");

    m_manager = new MockWidgetManager(this);
    m_panel->setProperty("widgetManager", QVariant::fromValue<QObject *>(m_manager));
    m_panel->setProperty("widgetListModel", QVariantList{});

    // 宿主面板窗口：PanelPopup 的内容与子 Popup 需要真实 Window 才能离屏打开，
    // 键盘事件也发给这个窗口。
    QQmlComponent hostComponent(m_engine);
    hostComponent.setData(
            "import QtQuick\n"
            "Window { width: 900; height: 900; visible: true; color: \"#202020\" }\n",
            QUrl(QStringLiteral("qrc:/addflow-host-window.qml")));
    QVERIFY2(!hostComponent.isError(), qPrintable(hostComponent.errorString()));
    m_hostWindow = qobject_cast<QQuickWindow *>(hostComponent.create());
    QVERIFY2(m_hostWindow, "无法创建离屏宿主窗口");
    m_hostWindow->show();
    m_panel->setProperty("popupWindow", QVariant::fromValue<QObject *>(m_hostWindow));

    m_component = new QQmlComponent(
            m_engine,
            QUrl::fromLocalFile(QStringLiteral(ADD_FLOW_PACKAGE_DIR "/AddWidgetPopup.qml")),
            QQmlComponent::PreferSynchronous, this);
    QVERIFY2(!m_component->isError(),
             qPrintable(QStringLiteral("AddWidgetPopup.qml 加载失败：")
                                + m_component->errorString()));
}

void AddFlowTest::cleanupTestCase()
{
    destroyRoot();
    if (m_panel) {
        m_panel->setProperty("popupWindow", QVariant());
        m_panel->setProperty("widgetManager", QVariant());
    }
    m_panelHolder.reset();
    m_panel = nullptr;

    if (m_hostWindow) {
        m_hostWindow->close();
        delete m_hostWindow;
        m_hostWindow = nullptr;
    }
    delete m_component;
    m_component = nullptr;
    delete m_engine;
    m_engine = nullptr;
}

// 每个用例后复位：销毁被测对象（同时关闭未关弹窗）、清空 mock 记录与授权状态，
// 避免用例间串扰。
void AddFlowTest::cleanup()
{
    destroyRoot();
    if (m_manager)
        m_manager->reset();
    resetPanelConsents();
}

void AddFlowTest::destroyRoot()
{
    if (!m_root)
        return;
    m_root->setProperty("popupVisible", false);
    QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
    QTest::qWait(20);
    m_root.reset();
    QTest::qWait(20);
}

void AddFlowTest::resetPanelConsents()
{
    if (!m_panel)
        return;
    m_panel->setProperty("locationConsentGranted", false);
    m_panel->setProperty("locationConsentPrompted", false);
    m_panel->setProperty("networkConsentGranted", false);
}

bool AddFlowTest::prepare(const QString &widgetId, bool requiresLocation,
                          bool requiresNetwork, bool locationGranted,
                          bool locationPrompted, bool networkGranted)
{
    destroyRoot();
    m_manager->reset();
    resetPanelConsents();

    if (requiresLocation)
        m_manager->locationWidgets.append(widgetId);
    if (requiresNetwork)
        m_manager->networkWidgets.append(widgetId);

    if (locationGranted)
        m_panel->setProperty("locationConsentGranted", true);
    if (locationPrompted && !m_panel->property("locationConsentPrompted").toBool())
        m_panel->setProperty("locationConsentPrompted", true);
    if (networkGranted)
        m_panel->setProperty("networkConsentGranted", true);

    QObject *root = m_component->create();
    if (!root)
        return false;
    m_root.reset(root);

    // 宿主由 PanelPopup.open() 驱动可见性；测试直接置可见以进入 requestAdd
    // 的入口分支，随后等待属性别名生效。
    root->setProperty("popupVisible", true);
    return waitUntil([this] {
        return m_root && m_root->property("popupVisible").toBool();
    }, 1000);
}

bool AddFlowTest::requestAdd(const QString &widgetId)
{
    if (!m_root)
        return false;
    const bool invoked = QMetaObject::invokeMethod(
            m_root.data(), "requestAdd", Q_ARG(QVariant, QVariant(widgetId)));
    QTest::qWait(kActionSettleMs);
    return invoked;
}

bool AddFlowTest::clickButton(const QString &text)
{
    QObject *button = findButtonWithText(m_root.data(), text);
    if (!button) {
        qWarning().noquote() << "找不到按钮" << text << "，当前可见文本："
                             << visibleTexts(m_root.data());
        return false;
    }
    const bool invoked = QMetaObject::invokeMethod(button, "click");
    QTest::qWait(kActionSettleMs);
    return invoked;
}

bool AddFlowTest::pressKey(int key)
{
    if (!m_hostWindow)
        return false;
    m_hostWindow->requestActivate();
    QTest::qWait(60);
    QTest::keyClick(m_hostWindow, static_cast<Qt::Key>(key));
    QTest::qWait(150);
    return true;
}

bool AddFlowTest::waitUntil(const std::function<bool()> &predicate, int timeoutMs)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < timeoutMs) {
        if (predicate())
            return true;
        QTest::qWait(5);
    }
    return predicate();
}

QObject *AddFlowTest::waitForPopup(const QString &text, int timeoutMs)
{
    QObject *popup = nullptr;
    const bool found = waitUntil([this, &text, &popup] {
        popup = openedPopup(m_root.data());
        return popup && popupHasText(popup, text);
    }, timeoutMs);
    return found ? popup : nullptr;
}

QObject *AddFlowTest::findPopupWithText(const QString &text) const
{
    return openedPopup(m_root.data(), text);
}

QString AddFlowTest::prop(const char *name) const
{
    return m_root ? m_root->property(name).toString() : QString();
}

bool AddFlowTest::panelBool(const char *name) const
{
    return m_panel && m_panel->property(name).toBool();
}

QString AddFlowTest::stateDescription() const
{
    return QStringLiteral("opened popups=%1, texts=[%2], pendingWidgetId=\"%3\","
                          " pendingNetworkWidgetId=\"%4\", added=[%5]")
            .arg(openedPopupCount(m_root.data()))
            .arg(openPopupTexts(m_root.data()).join(QStringLiteral(" | ")))
            .arg(prop("pendingWidgetId"), prop("pendingNetworkWidgetId"),
                 m_manager->added.join(QStringLiteral(",")));
}

void AddFlowTest::locationPromptPrecedesNetworkPrompt()
{
    QVERIFY(prepare(QStringLiteral("weather"), true, true));
    QVERIFY(requestAdd(QStringLiteral("weather")));

    QObject *locationPopup = waitForPopup(QStringLiteral("Location Services Notice"));
    QVERIFY2(locationPopup, qPrintable(stateDescription()));
    QCOMPARE(openedPopupCount(m_root.data()), 1);
    QVERIFY2(!findPopupWithText(QStringLiteral("Network Services Notice")),
             "网络授权不得先于位置授权出现");

    QVERIFY(popupHasText(locationPopup, QStringLiteral("Allow")));
    QVERIFY(popupHasText(locationPopup, QStringLiteral("Not Now")));
    QVERIFY2(popupHasText(locationPopup, QStringLiteral(
                     "Location permission only affects automatic location. You can still search for and select a city in this card's settings.")),
             "位置弹窗必须说明不影响设置中搜索/手选城市");
    QVERIFY2(popupHasText(locationPopup, QStringLiteral(
                     "If you decline, the card is still added and uses Beijing as the default city.")),
             "位置弹窗必须说明拒绝后使用北京");
    QVERIFY2(!panelBool("locationConsentPrompted"),
             "仅展示弹窗不得写已询问标记：prompted 只能在明确允许/拒绝后落盘");
    QVERIFY2(!panelBool("locationConsentGranted"), "仅展示弹窗不得写授权");
    QVERIFY(m_manager->added.isEmpty());
    QCOMPARE(prop("pendingWidgetId"), QStringLiteral("weather"));

    // 弹窗已打开时重复请求：不得叠窗、不得改 pending、不得添加
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QCOMPARE(openedPopupCount(m_root.data()), 1);
    QCOMPARE(prop("pendingWidgetId"), QStringLiteral("weather"));
    QVERIFY(m_manager->added.isEmpty());
}

void AddFlowTest::allowLocationThenAllowNetworkAddsOnce()
{
    QVERIFY(prepare(QStringLiteral("weather"), true, true));
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY2(waitForPopup(QStringLiteral("Location Services Notice")),
             qPrintable(stateDescription()));

    QVERIFY(clickButton(QStringLiteral("Allow")));
    QObject *networkPopup = waitForPopup(QStringLiteral("Network Services Notice"));
    QVERIFY2(networkPopup, qPrintable(stateDescription()));
    QVERIFY(!findPopupWithText(QStringLiteral("Location Services Notice")));
    QVERIFY(panelBool("locationConsentGranted"));
    QVERIFY(panelBool("locationConsentPrompted"));
    QVERIFY(m_manager->added.isEmpty());

    QVERIFY(clickButton(QStringLiteral("Agree & Add")));
    QCOMPARE(m_manager->added, QStringList{QStringLiteral("weather")});
    QVERIFY(panelBool("networkConsentGranted"));
    QCOMPARE(prop("pendingWidgetId"), QString());
    QCOMPARE(prop("pendingNetworkWidgetId"), QString());
}

void AddFlowTest::notNowStillContinuesToNetworkAndAdds()
{
    QVERIFY(prepare(QStringLiteral("weather"), true, true));
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY2(waitForPopup(QStringLiteral("Location Services Notice")),
             qPrintable(stateDescription()));

    QVERIFY(clickButton(QStringLiteral("Not Now")));
    QVERIFY2(waitForPopup(QStringLiteral("Network Services Notice")),
             qPrintable(stateDescription()));
    QVERIFY2(!panelBool("locationConsentGranted"), "暂不得不写授权");
    QVERIFY(panelBool("locationConsentPrompted"));
    QVERIFY(m_manager->added.isEmpty());

    QVERIFY(clickButton(QStringLiteral("Agree & Add")));
    QCOMPARE(m_manager->added, QStringList{QStringLiteral("weather")});

    // "同安装只提示一次"：用户已明确拒绝位置，再次添加不得再弹位置窗；
    // 网络已授权，因此第二次添加整条流程无弹窗。
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY2(!findPopupWithText(QStringLiteral("Location Services Notice")),
             "明确拒绝位置后，同一安装内不得重复询问");
    QVERIFY(waitUntil([this] { return m_manager->added.size() == 2; }));
    QCOMPARE(m_manager->added,
             (QStringList{QStringLiteral("weather"), QStringLiteral("weather")}));
}

void AddFlowTest::escapeOnLocationContinuesToNetworkAndAdds()
{
    QVERIFY(prepare(QStringLiteral("weather"), true, true));
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY2(waitForPopup(QStringLiteral("Location Services Notice")),
             qPrintable(stateDescription()));

    QVERIFY(pressKey(Qt::Key_Escape));
    QVERIFY2(waitForPopup(QStringLiteral("Network Services Notice")),
             qPrintable("Esc 后未继续网络步骤：" + stateDescription()));
    QVERIFY2(!panelBool("locationConsentGranted"), "Esc 不得视为允许");
    QVERIFY2(!panelBool("locationConsentPrompted"),
             "Esc 只是关闭弹窗、用户没有作答，不得记为已询问");
    QVERIFY(m_manager->added.isEmpty());

    QVERIFY(clickButton(QStringLiteral("Agree & Add")));
    QCOMPARE(m_manager->added, QStringList{QStringLiteral("weather")});

    // 未作答的弹窗不产生"已询问"记忆：再次添加必须重新询问位置。
    // （网络已授权，位置窗关闭后直接添加。）
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY2(waitForPopup(QStringLiteral("Location Services Notice")),
             qPrintable("Esc 后再次添加应重新询问位置：" + stateDescription()));
    QVERIFY(!panelBool("locationConsentPrompted"));
    QVERIFY(pressKey(Qt::Key_Escape));
    QVERIFY(waitUntil([this] { return m_manager->added.size() == 2; }));
}

void AddFlowTest::closeOnLocationContinuesToNetworkAndAdds()
{
    QVERIFY(prepare(QStringLiteral("weather"), true, true));
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QObject *locationPopup = waitForPopup(QStringLiteral("Location Services Notice"));
    QVERIFY2(locationPopup, qPrintable(stateDescription()));

    QVERIFY(QMetaObject::invokeMethod(locationPopup, "close"));
    QVERIFY2(waitForPopup(QStringLiteral("Network Services Notice")),
             qPrintable("关闭位置弹窗后未继续：" + stateDescription()));
    QVERIFY(!panelBool("locationConsentGranted"));
    QVERIFY2(!panelBool("locationConsentPrompted"),
             "程序关闭弹窗（点外部/面板关闭）不得记为已询问");

    QVERIFY(clickButton(QStringLiteral("Agree & Add")));
    QCOMPARE(m_manager->added, QStringList{QStringLiteral("weather")});
}

void AddFlowTest::alreadyGrantedSkipsLocationPrompt()
{
    QVERIFY(prepare(QStringLiteral("weather"), true, true,
                    /*locationGranted=*/true));
    QVERIFY(panelBool("locationConsentGranted"));
    QVERIFY(requestAdd(QStringLiteral("weather")));

    QVERIFY2(waitForPopup(QStringLiteral("Network Services Notice")),
             qPrintable(stateDescription()));
    QVERIFY2(!findPopupWithText(QStringLiteral("Location Services Notice")),
             "已授权时不得再次弹位置授权");
    QVERIFY(clickButton(QStringLiteral("Agree & Add")));
    QCOMPARE(m_manager->added, QStringList{QStringLiteral("weather")});
    QVERIFY(panelBool("locationConsentGranted"));
}

void AddFlowTest::alreadyPromptedSkipsLocationPrompt()
{
    QVERIFY(prepare(QStringLiteral("weather"), true, true,
                    /*locationGranted=*/false, /*locationPrompted=*/true));
    QVERIFY(requestAdd(QStringLiteral("weather")));

    QVERIFY2(waitForPopup(QStringLiteral("Network Services Notice")),
             qPrintable(stateDescription()));
    QVERIFY2(!findPopupWithText(QStringLiteral("Location Services Notice")),
             "已询问过（拒绝过）不得重复弹位置授权");
    QVERIFY(!panelBool("locationConsentGranted"));
    QVERIFY(clickButton(QStringLiteral("Agree & Add")));
    QCOMPARE(m_manager->added, QStringList{QStringLiteral("weather")});
    QVERIFY(!panelBool("locationConsentGranted"));
}

// 卸载脚本 reset 两个位置键后，重装首次添加必须重新询问位置。
// 本用例直接验证 QML 门控对"两键回默认值"的反应；uninstall.sh 是否真的
// 执行两条 reset 由 tests/lifecycle/tst_uninstall_consent.sh 覆盖。
void AddFlowTest::uninstallResetRestoresLocationPrompt()
{
    QVERIFY(prepare(QStringLiteral("weather"), true, true,
                    /*locationGranted=*/true, /*locationPrompted=*/true));
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY2(waitForPopup(QStringLiteral("Network Services Notice")),
             qPrintable(stateDescription()));
    QVERIFY2(!findPopupWithText(QStringLiteral("Location Services Notice")),
             "已授权状态不应弹位置窗");
    QVERIFY(clickButton(QStringLiteral("Agree & Add")));
    QCOMPARE(m_manager->added, QStringList{QStringLiteral("weather")});

    // 模拟 uninstall.sh 的强制撤销：
    // dde-dconfig reset -k locationConsentGranted / -k locationConsentPrompted
    m_panel->setProperty("locationConsentGranted", false);
    m_panel->setProperty("locationConsentPrompted", false);
    QVERIFY(!panelBool("locationConsentGranted"));
    QVERIFY(!panelBool("locationConsentPrompted"));

    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY2(waitForPopup(QStringLiteral("Location Services Notice")),
             qPrintable("两键 reset 后首次添加必须重新询问位置：" + stateDescription()));
    QVERIFY(clickButton(QStringLiteral("Allow")));
    QVERIFY(panelBool("locationConsentGranted"));
    QVERIFY(panelBool("locationConsentPrompted"));
    QVERIFY(waitUntil([this] { return m_manager->added.size() == 2; }));
    QCOMPARE(m_manager->added,
             (QStringList{QStringLiteral("weather"), QStringLiteral("weather")}));
}

void AddFlowTest::keyboardEnterActivatesAllow()
{
    QVERIFY(prepare(QStringLiteral("weather"), true, true));
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY2(waitForPopup(QStringLiteral("Location Services Notice")),
             qPrintable(stateDescription()));

    QVERIFY(pressKey(Qt::Key_Return));
    QVERIFY2(waitForPopup(QStringLiteral("Network Services Notice")),
             qPrintable("Enter 未触发默认按钮：“" + stateDescription()));
    QVERIFY(panelBool("locationConsentGranted"));

    QVERIFY(clickButton(QStringLiteral("Agree & Add")));
    QCOMPARE(m_manager->added, QStringList{QStringLiteral("weather")});
}

void AddFlowTest::locationOnlyWidgetAddsWithoutNetworkPrompt()
{
    QVERIFY(prepare(QStringLiteral("loconly"), /*requiresLocation=*/true,
                    /*requiresNetwork=*/false));
    QVERIFY(requestAdd(QStringLiteral("loconly")));
    QVERIFY2(waitForPopup(QStringLiteral("Location Services Notice")),
             qPrintable(stateDescription()));

    QVERIFY(clickButton(QStringLiteral("Not Now")));
    QVERIFY2(waitUntil([this] { return !m_manager->added.isEmpty(); }),
             qPrintable("仅位置组件在位置步骤后应直接添加：" + stateDescription()));
    QCOMPARE(m_manager->added, QStringList{QStringLiteral("loconly")});
    QVERIFY2(!findPopupWithText(QStringLiteral("Network Services Notice")),
             "仅位置组件不得弹网络授权");
    QVERIFY(panelBool("locationConsentPrompted"));
    QCOMPARE(prop("pendingWidgetId"), QString());
}

void AddFlowTest::networkOnlyWidgetSkipsLocationPrompt()
{
    QVERIFY(prepare(QStringLiteral("netonly"), /*requiresLocation=*/false,
                    /*requiresNetwork=*/true));
    QVERIFY(requestAdd(QStringLiteral("netonly")));

    QVERIFY2(waitForPopup(QStringLiteral("Network Services Notice")),
             qPrintable(stateDescription()));
    QVERIFY2(!findPopupWithText(QStringLiteral("Location Services Notice")),
             "仅网络组件不得弹位置授权");
    QVERIFY2(!panelBool("locationConsentPrompted"), "仅网络组件不得写位置询问标记");

    QVERIFY(clickButton(QStringLiteral("Agree & Add")));
    QCOMPARE(m_manager->added, QStringList{QStringLiteral("netonly")});
    QVERIFY(!panelBool("locationConsentPrompted"));
}

void AddFlowTest::networkDeclineCancelsWithoutGhostCard()
{
    QVERIFY(prepare(QStringLiteral("weather"), true, true));
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY2(waitForPopup(QStringLiteral("Location Services Notice")),
             qPrintable(stateDescription()));

    QVERIFY(clickButton(QStringLiteral("Not Now")));
    QVERIFY2(waitForPopup(QStringLiteral("Network Services Notice")),
             qPrintable(stateDescription()));
    QVERIFY(clickButton(QStringLiteral("Decline")));
    QVERIFY(waitUntil([this] { return openedPopupCount(m_root.data()) == 0; }));

    QVERIFY2(m_manager->added.isEmpty(), "拒绝网络授权不得添加卡片");
    QVERIFY(!panelBool("networkConsentGranted"));
    QCOMPARE(prop("pendingWidgetId"), QString());
    QCOMPARE(prop("pendingNetworkWidgetId"), QString());
}

void AddFlowTest::hidingPanelClearsPendingState()
{
    QVERIFY(prepare(QStringLiteral("weather"), true, true));
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY2(waitForPopup(QStringLiteral("Location Services Notice")),
             qPrintable(stateDescription()));
    QCOMPARE(prop("pendingWidgetId"), QStringLiteral("weather"));

    m_root->setProperty("popupVisible", false);
    QVERIFY(waitUntil([this] { return openedPopupCount(m_root.data()) == 0; }));
    QVERIFY2(prop("pendingWidgetId").isEmpty(), "面板隐藏后 pendingWidgetId 必须清空");
    QVERIFY2(prop("pendingNetworkWidgetId").isEmpty(),
             "面板隐藏后 pendingNetworkWidgetId 必须清空");
    QVERIFY2(m_manager->added.isEmpty(), "面板隐藏不得产生幽灵卡片");
    // 弹窗展示过但用户没作答（随面板关闭），不得记为已询问
    QVERIFY2(!panelBool("locationConsentPrompted"),
             "随面板关闭的位置弹窗不得写 prompted");

    // 重新打开添加面板后再次添加：必须重新询问位置
    m_root->setProperty("popupVisible", true);
    QVERIFY(waitUntil([this] { return m_root->property("popupVisible").toBool(); }));
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY2(waitForPopup(QStringLiteral("Location Services Notice")),
             qPrintable("面板关闭不应吞掉位置询问：" + stateDescription()));
}

void AddFlowTest::repeatedRequestDoesNotStackPopupsOrAddTwice()
{
    QVERIFY(prepare(QStringLiteral("weather"), true, true));

    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY2(waitForPopup(QStringLiteral("Location Services Notice")),
             qPrintable(stateDescription()));
    // 快速重复点击：第二次请求必须被"已有授权窗"拦截
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QCOMPARE(openedPopupCount(m_root.data()), 1);
    QVERIFY(m_manager->added.isEmpty());

    QVERIFY(clickButton(QStringLiteral("Not Now")));
    QVERIFY2(waitForPopup(QStringLiteral("Network Services Notice")),
             qPrintable(stateDescription()));
    // 网络窗打开期间重复请求同样被拦截，不得叠加或提前添加
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QCOMPARE(openedPopupCount(m_root.data()), 1);
    QVERIFY(m_manager->added.isEmpty());

    QVERIFY(clickButton(QStringLiteral("Agree & Add")));
    QCOMPARE(m_manager->added, QStringList{QStringLiteral("weather")});
}

void AddFlowTest::pendingIdsResetAfterEveryPath()
{
    // 取消路径（网络拒绝）
    QVERIFY(prepare(QStringLiteral("weather"), true, true));
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY2(waitForPopup(QStringLiteral("Location Services Notice")),
             qPrintable(stateDescription()));
    QVERIFY(clickButton(QStringLiteral("Not Now")));
    QVERIFY2(waitForPopup(QStringLiteral("Network Services Notice")),
             qPrintable(stateDescription()));
    QVERIFY(clickButton(QStringLiteral("Decline")));
    QCOMPARE(prop("pendingWidgetId"), QString());
    QCOMPARE(prop("pendingNetworkWidgetId"), QString());

    // 成功路径
    QVERIFY(prepare(QStringLiteral("weather"), true, true));
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY2(waitForPopup(QStringLiteral("Location Services Notice")),
             qPrintable(stateDescription()));
    QVERIFY(clickButton(QStringLiteral("Allow")));
    QVERIFY2(waitForPopup(QStringLiteral("Network Services Notice")),
             qPrintable(stateDescription()));
    QVERIFY(clickButton(QStringLiteral("Agree & Add")));
    QCOMPARE(m_manager->added, QStringList{QStringLiteral("weather")});
    QCOMPARE(prop("pendingWidgetId"), QString());
    QCOMPARE(prop("pendingNetworkWidgetId"), QString());
}

void AddFlowTest::atMostOneConsentPopupDuringFlow()
{
    QVERIFY(prepare(QStringLiteral("weather"), true, true));
    QVERIFY(requestAdd(QStringLiteral("weather")));
    QVERIFY2(waitForPopup(QStringLiteral("Location Services Notice")),
             qPrintable(stateDescription()));
    QCOMPARE(openedPopupCount(m_root.data()), 1);

    QVERIFY(clickButton(QStringLiteral("Allow")));
    QVERIFY2(waitForPopup(QStringLiteral("Network Services Notice")),
             qPrintable(stateDescription()));
    QCOMPARE(openedPopupCount(m_root.data()), 1);
    QVERIFY2(!findPopupWithText(QStringLiteral("Location Services Notice")),
             "位置窗与网络窗不得同时可见");

    QVERIFY(clickButton(QStringLiteral("Agree & Add")));
    QVERIFY(waitUntil([this] { return openedPopupCount(m_root.data()) == 0; }));
}

int main(int argc, char *argv[])
{
    // 该测试只验证 QML 交互状态机，不依赖真实显示服务器；未显式指定平台时
    // 强制 offscreen，保证 CI/headless 可直接执行。
    if (qEnvironmentVariableIsEmpty("QT_QPA_PLATFORM"))
        qputenv("QT_QPA_PLATFORM", "offscreen");

    QGuiApplication app(argc, argv);
    AddFlowTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "tst_addflow.moc"
