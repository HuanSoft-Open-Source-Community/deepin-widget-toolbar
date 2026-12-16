// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "widgettoolbarpanel.h"

#include "debuglogger.h"
#include "panelavoidwatcher.h"
#include "widgettypes.h"
#include "windowguard.h"

#include "audiovisualizer.h"
#include "clocktime.h"
#include "fileio.h"
#include "location.h"
#include "lyricssource.h"
#include "mediaplayer.h"
#include "mediaplayerregistry.h"
#include "network.h"
#include "settingssearch.h"
#include "systeminfo.h"
#include "timezones.h"
#include "widgethost.h"
#include "widgetmanager.h"
#include "widgetmodel.h"

#include "desktopapps.h"

#include <pluginfactory.h>

#include <QDBusConnection>
#include <QDBusError>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDebug>
#include <QScreen>
#include <QTimer>
#include <QQuickImageProvider>
#include <QQuickWindow>
#include <QQmlEngine>
#include <QtQml/qqml.h>

namespace {

// dde-shell dock 的 DConfig 把 Position 存成 "top/right/bottom/left"。
// 读不到/非法时返回 Auto，让调用方继续走 applet 后备与上次解析结果。
WidgetTypes::PanelPosition dockPositionFromConfig(DConfig *dockConfig)
{
    if (!dockConfig || !dockConfig->isValid())
        return WidgetTypes::PanelPosition::Auto;
    const QString value = dockConfig->value(QStringLiteral("Position")).toString();
    return WidgetTypes::positionFromString(value, WidgetTypes::PanelPosition::Auto);
}

// 通透模式配置归一化：DConfig 存字符串 "off"/"auto"/"always"（忽略首尾空白与
// 大小写）；其余任何值都回退 "off"，保证默认（不启用）与旧行为一致。
QString normalizeImmersionMode(const QString &raw)
{
    const QString normalized = raw.trimmed().toLower();
    if (normalized == QLatin1String("auto") || normalized == QLatin1String("always"))
        return normalized;
    return QStringLiteral("off");
}

PanelGeometry::Edge edgeForPosition(WidgetTypes::PanelPosition position)
{
    switch (position) {
    case WidgetTypes::PanelPosition::Top:
        return PanelGeometry::EdgeTop;
    case WidgetTypes::PanelPosition::Bottom:
        return PanelGeometry::EdgeBottom;
    case WidgetTypes::PanelPosition::Left:
        return PanelGeometry::EdgeLeft;
    case WidgetTypes::PanelPosition::Right:
    case WidgetTypes::PanelPosition::Auto:
    default:
        return PanelGeometry::EdgeRight;
    }
}

} // namespace

// D-Bus 服务：面板显隐与置顶状态通过 session bus 暴露给 dde-dock 托盘触发按钮
// （托盘插件运行在 trayplugin-loader fork 的独立进程中，跨进程唯一可靠通道）
static const char kDBusService[] = "org.deepin.dde.widgettoolbar";
static const char kDBusPath[] = "/org/deepin/dde/widgettoolbar";

WidgetToolbarPanel::WidgetToolbarPanel(QObject *parent)
    : DPanel(parent)
{
}

WidgetToolbarPanel::~WidgetToolbarPanel()
{
    // 注销 MMV 避让订阅（插件 stop/update 时不留残余匹配）
    QDBusConnection::sessionBus().disconnect(
        QString(), QStringLiteral("/KWin"), QStringLiteral("org.kde.KWin"),
        QStringLiteral("MultitaskStateChanged"), this,
        SLOT(onMultitaskStateChanged(bool)));
    delete m_dockConfig;
    delete m_config;
}

bool WidgetToolbarPanel::load()
{
    return DPanel::load();
}

bool WidgetToolbarPanel::init()
{
    DPanel::init();

    // 小组件宿主：扫描内置/第三方小组件、加载已添加实例清单
    m_widgetManager = new WidgetManager(this);
    m_widgetManager->init();
    m_widgetListModel = new WidgetListModel(m_widgetManager, this);
    m_widgetListModel->refresh();

    // 宿主能力代理（开放接口的一部分）：注册 QML 单例，小组件通过
    // import org.deepin.widgettoolbar 1.0 使用 FileIO / Network / SystemInfo /
    // Lyrics / Timezones / ClockTime / WidgetHost
    auto *fileIO = new FileIO(this);
    fileIO->setAllowedRoot(m_widgetManager->widgetsDataRoot());
    qmlRegisterSingletonInstance("org.deepin.widgettoolbar", 1, 0, "FileIO", fileIO);
    // 网络访问代理：仅 https 的 JSON 拉取（TTL 缓存）与受限下载，落盘与
    // FileIO 同一沙箱根（widgets 数据目录）
    auto *network = new Network(this);
    network->setAllowedRoot(m_widgetManager->widgetsDataRoot());
    qmlRegisterSingletonInstance("org.deepin.widgettoolbar", 1, 0, "Network", network);
    qmlRegisterSingletonInstance("org.deepin.widgettoolbar", 1, 0, "SystemInfo", new SystemInfo(this));
    // 端闱乐部歌词代理：小组件通过它读取歌词
    qmlRegisterSingletonInstance("org.deepin.widgettoolbar", 1, 0, "Lyrics", new LyricsSource(this));
    // MPRIS 播放器注册表与代理：播放控制器小组件通过它们枚举、订阅与控制播放器
    qmlRegisterSingletonInstance("org.deepin.widgettoolbar", 1, 0, "MediaPlayers",
                                 new MediaPlayers(this));
    qmlRegisterType<MediaPlayer>("org.deepin.widgettoolbar", 1, 0, "MediaPlayer");
    // 时区数据代理：小组件通过它读取控制中心“时间设置”的时区列表与地区名
    qmlRegisterSingletonInstance("org.deepin.widgettoolbar", 1, 0, "Timezones", new Timezones(this));
    // 预加载时间源：时钟/世界时钟共享同一整秒广播，避免大量表盘各自建 Timer 卡顿
    qmlRegisterSingletonInstance("org.deepin.widgettoolbar", 1, 0, "ClockTime", new ClockTime(this));
    // 配置回写代理：小组件经它持久化自身实例配置（如世界时间的缩放补位）
    qmlRegisterSingletonInstance("org.deepin.widgettoolbar", 1, 0, "WidgetHost",
                                 new WidgetHost(m_widgetManager, this));
    // 系统音频频谱代理：频谱面板经它读取默认 sink monitor 回环的 32 带频谱，
    // 内部在独立线程采集（dlopen libpulse），仅输出只读数值，绝不触麦克风
    qmlRegisterSingletonInstance("org.deepin.widgettoolbar", 1, 0, "AudioVisualizer",
                                 new AudioVisualizer(this));
    // 桌面程序条目代理：应用快捷启动器经它取条目、解析默认程序与启动应用。
    // 注意条目枚举**始终**来自目录扫描（见 desktopapps.cpp 的 fallbackApplicationsDirs），
    // ApplicationManager1 只影响 launch() 的启动通道（不可用时降级直执行 Exec）；
    // 图标经 image provider（dwtappicon）与 dde-shell 同源渲染。
    qmlRegisterSingletonInstance("org.deepin.widgettoolbar", 1, 0, "DesktopApps",
                                 new DesktopApps(this));
    // 位置服务代理：小组件经 Location 单例取当前位置。默认未授权时 refresh()
    // 直接返回 permission-denied，不会触碰系统总线；授权标记由下方 DConfig 同步。
    m_location = new Location(this);
    qmlRegisterSingletonInstance("org.deepin.widgettoolbar", 1, 0, "Location", m_location);
    // 设置项搜索代理：大列表 enum（如天气地区）的搜索对话框用它校验正则并
    // 过滤选项；与 WidgetHost.settingOption 返回的同一份选项数据配合。
    qmlRegisterSingletonInstance("org.deepin.widgettoolbar", 1, 0, "SettingsSearch",
                                 new SettingsSearch(this));

    // 读取持久化状态（默认显示 + 默认置顶，Vista 侧栏风格）
    m_config = DConfig::create("org.deepin.dde.shell", "org.deepin.ds.widgettoolbar");
    if (m_config && m_config->isValid()) {
        m_visible = m_config->value("visible", true).toBool();
        m_pinned = m_config->value("pinned", true).toBool();
        m_cardTransparent = m_config->value("cardTransparent", false).toBool();
        m_showCardNames = m_config->value("showCardNames", true).toBool();
        m_networkConsentGranted = m_config->value("networkConsentGranted", false).toBool();
        m_locationConsentGranted = m_config->value("locationConsentGranted", false).toBool();
        m_locationConsentPrompted = m_config->value("locationConsentPrompted", false).toBool();
        // 通透模式：三档字符串，非法值回退 off；只告警一次（启动时读到的持久化值）
        const QString rawImmersion =
            m_config->value(QStringLiteral("immersionMode"), QStringLiteral("off")).toString();
        m_immersionMode = normalizeImmersionMode(rawImmersion);
        const QString normalizedImmersion = rawImmersion.trimmed().toLower();
        if (!normalizedImmersion.isEmpty()
            && normalizedImmersion != m_immersionMode) {
            qWarning() << "invalid widget toolbar immersion mode" << rawImmersion
                       << "in DConfig, falling back to off";
        }
    } else {
        qWarning() << "DConfig invalid, use defaults (visible=true, pinned=true,"
                      " cardTransparent=false, showCardNames=true,"
                      " networkConsentGranted=false, locationConsentGranted=false,"
                      " locationConsentPrompted=false, immersionMode=off)";
    }

    // 位置授权归一化：granted 一旦为真即视为授权弹窗已展示过（兼容只写 granted
    // 的旧配置或外部工具写入），并同步给 Location 单例——Location 仅在用户授权后
    // 才允许发起 GeoClue 请求。
    if (m_locationConsentGranted && !m_locationConsentPrompted) {
        m_locationConsentPrompted = true;
        if (m_config && m_config->isValid()) {
            m_config->setValue("locationConsentPrompted", true);
        }
    }
    if (m_location) {
        m_location->setAllowed(m_locationConsentGranted);
    }

    // 位置设置：单一选项 auto/top/bottom/left/right，方向由它推导。默认 right
    // 保持旧版右侧纵向面板的既有行为；非法/缺失同样回退 right。
    const QString rawPosition =
        m_config && m_config->isValid()
            ? m_config->value(QStringLiteral("position"), QStringLiteral("right")).toString()
            : QStringLiteral("right");
    m_positionSetting = WidgetTypes::positionFromString(rawPosition);
    // 非法值只告警一次（启动时读到的持久化值），随后按 right 处理。
    const QString normalizedRaw = rawPosition.trimmed().toLower();
    if (!normalizedRaw.isEmpty()
        && normalizedRaw != WidgetTypes::positionToString(m_positionSetting)) {
        qWarning() << "invalid widget toolbar position" << rawPosition
                   << "in DConfig, falling back to right";
    }
    m_lastResolvedPosition = WidgetTypes::positionFromString(
        m_config && m_config->isValid()
            ? m_config->value(QStringLiteral("resolvedPosition"),
                              QStringLiteral("right")).toString()
            : QStringLiteral("right"));
    if (m_lastResolvedPosition == WidgetTypes::PanelPosition::Auto)
        m_lastResolvedPosition = WidgetTypes::kDefaultPanelPosition;

    // auto 模式的首选源：dde-shell dock 的 DConfig（dock 位置变化即时可见）；
    // 不可用时用 QML 注入的 DS.applet dock position 后备。
    m_dockConfig = DConfig::create("org.deepin.dde.shell", "org.deepin.ds.dock");
    if (m_dockConfig && m_dockConfig->isValid()) {
        connect(m_dockConfig, &DConfig::valueChanged, this, [this](const QString &key) {
            if (key == QLatin1String("Position")
                && m_positionSetting == WidgetTypes::PanelPosition::Auto) {
                resolvePosition();
            }
        });
    } else {
        qWarning() << "dock DConfig unavailable, auto position falls back to applet position";
    }
    m_autoReadyTimer = new QTimer(this);
    m_autoReadyTimer->setSingleShot(true);
    m_autoReadyTimer->setInterval(3000);
    connect(m_autoReadyTimer, &QTimer::timeout, this, [this]() {
        // 就绪门超时：允许面板按当前（上次解析）位置显示；dock 数据随后到达
        // 仍会触发解析并纠正。见 positionReady。
        markPositionReady();
        if (m_positionSetting == WidgetTypes::PanelPosition::Auto)
            resolvePosition();
    });
    // 显式位置恒就绪；auto 需要等 dock 源（或 3 秒超时）。resolvePosition()
    // 已能从 DConfig/后备取到具体边时会立即打开就绪门。
    m_positionReady = m_positionSetting != WidgetTypes::PanelPosition::Auto;
    if (m_positionSetting == WidgetTypes::PanelPosition::Auto)
        m_autoReadyTimer->start();
    resolvePosition();


    // 调试模式：缺省关闭，只有开启时 DebugLogger 才向磁盘写日志（见 debuglogger.cpp）。
    // 与上面同一份 m_config 取值，故放在其之后、D-Bus 注册之前，不打乱原有语句次序。
    m_debugMode = m_config && m_config->isValid()
                      ? m_config->value("debugMode", false).toBool()
                      : false;
    DebugLogger::instance()->setEnabled(m_debugMode);
    if (m_config) {
        // 开关经 QML/外部工具改动后即时生效，无需重启面板
        connect(m_config, &DConfig::valueChanged, this, [this](const QString &key) {
            // 位置设置：外部（控制中心/命令行/设置对话框）改动后即时生效。
            // 自身 setPosition 的写入会因值相等在此被忽略，不产生回环。
            if (key == QLatin1String("position")) {
                const WidgetTypes::PanelPosition parsed = WidgetTypes::positionFromString(
                    m_config->value(key, QStringLiteral("right")).toString());
                if (parsed != m_positionSetting) {
                    m_positionSetting = parsed;
                    if (parsed == WidgetTypes::PanelPosition::Auto) {
                        // 切到 auto 时重新过就绪门，避免先按旧值闪一下再跳位置。
                        if (m_positionReady) {
                            m_positionReady = false;
                            Q_EMIT positionReadyChanged(false);
                        }
                        if (m_autoReadyTimer)
                            m_autoReadyTimer->start();
                    } else {
                        if (m_autoReadyTimer)
                            m_autoReadyTimer->stop();
                        markPositionReady();
                    }
                    resolvePosition();
                    Q_EMIT panelPositionChanged(WidgetTypes::positionToString(parsed));
                }
                return;
            }
            // 位置授权：外部（控制中心/命令行）改动配置时同步属性与 Location，
            // 与 QML setter 走同一条归一化规则（granted 蕴含 prompted）。
            if (key == QLatin1String("locationConsentGranted")) {
                const bool granted = m_config->value(key, false).toBool();
                if (m_locationConsentGranted == granted)
                    return;
                m_locationConsentGranted = granted;
                if (granted && !m_locationConsentPrompted) {
                    m_locationConsentPrompted = true;
                    m_config->setValue("locationConsentPrompted", true);
                    Q_EMIT locationConsentPromptedChanged(true);
                }
                if (m_location)
                    m_location->setAllowed(granted);
                Q_EMIT locationConsentGrantedChanged(granted);
                return;
            }
            if (key == QLatin1String("locationConsentPrompted")) {
                const bool prompted = m_config->value(key, false).toBool();
                if (m_locationConsentPrompted != prompted) {
                    m_locationConsentPrompted = prompted;
                    Q_EMIT locationConsentPromptedChanged(prompted);
                }
                return;
            }
            // 通透模式：外部（控制中心/命令行/设置对话框）改动后即时生效。
            // 自身 setImmersionMode 的写入会因值相等在此被忽略，不产生回环。
            if (key == QLatin1String("immersionMode")) {
                const QString normalized = normalizeImmersionMode(
                    m_config->value(key, QStringLiteral("off")).toString());
                if (m_immersionMode != normalized) {
                    m_immersionMode = normalized;
                    DEBUG_LOG(panel, QStringLiteral("immersionMode -> %1").arg(m_immersionMode));
                    Q_EMIT immersionModeChanged(m_immersionMode);
                }
                return;
            }
            if (key != QLatin1String("debugMode"))
                return;
            const bool enabled = m_config->value(key, false).toBool();
            if (m_debugMode == enabled)
                return;
            m_debugMode = enabled;
            // 顺序：开启时先启用再写日志；关闭时必须先写日志再关（DEBUG_LOG 会被
            // isEnabled() 拦掉，否则"切到关闭"这条永远不会落盘）。
            if (m_debugMode) {
                DebugLogger::instance()->setEnabled(true);
                DEBUG_LOG(panel, QStringLiteral("debug mode switched on"));
            } else {
                DebugLogger::instance()->log(DebugLogger::Level::Info,
                                             QStringLiteral("panel"),
                                             QStringLiteral("debug mode switched off"));
                DebugLogger::instance()->setEnabled(false);
            }
            Q_EMIT debugModeChanged(m_debugMode);
        });
    }
    DEBUG_LOG(panel, QString("panel init: debugMode=%1, visible=%2, pinned=%3, "
                             "cardTransparent=%4, showCardNames=%5, immersionMode=%6")
                         .arg(m_debugMode)
                         .arg(m_visible)
                         .arg(m_pinned)
                         .arg(m_cardTransparent)
                         .arg(m_showCardNames)
                         .arg(m_immersionMode));

    // 注册 D-Bus 服务，供托盘触发按钮控制显隐
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerService(kDBusService)) {
        qWarning() << "D-Bus registerService failed:" << bus.lastError().message();
    } else {
        bus.registerObject(kDBusPath, this,
                           QDBusConnection::ExportAllSlots
                               | QDBusConnection::ExportAllSignals
                               | QDBusConnection::ExportAllProperties);
    }

    // 外部面板避让（X11）：通知/通知中心/控制中心/电源/剪贴板/托盘快捷面板
    // 与展开小卡等**几何与本侧栏叠合**时临时隐藏侧栏，关闭/移开自动恢复。
    // panelAvoided 直接转发 watcher 的 avoided（信号对信号连接，无本地副本），
    // QML 端与 MMV 避让并列使用；Wayland 下 watcher start 即静默，属性恒 false。
    // 需在 rootObjectChanged 之前创建：下面的 lambda 要把面板自身窗口交给
    // watcher 做叠合判定（hide/show 重建窗口后重新 attach）。
    m_panelAvoidWatcher = new PanelAvoidWatcher(this);
    connect(m_panelAvoidWatcher, &PanelAvoidWatcher::avoidedChanged,
            this, &WidgetToolbarPanel::panelAvoidedChanged);
    m_panelAvoidWatcher->start();

    // X11 窗口层级/几何守护：QML Window 根创建后绑定（hide/show 重建后
    // rootObjectChanged 再次触发重新 attach），详见 WindowGuard 注释
    m_windowGuard = new WindowGuard(this);
    m_windowGuard->setPinned(m_pinned);
    connect(this, &DApplet::rootObjectChanged, this, [this]() {
        auto *window = qobject_cast<QQuickWindow *>(rootObject());
        if (window) {
            // 应用图标 image provider（小组件 Image source 形如
            // "image://dwtappicon/<图标名或路径>@<像素>"）：QML 引擎就绪后注册一次。
            // 每个小组件根对象由该引擎创建，注册必须先于任何图标请求。
            if (QQmlEngine *engine = qmlEngine(window); engine && engine != m_iconEngine) {
                engine->addImageProvider(QStringLiteral("dwtappicon"),
                                         DesktopApps::createIconProvider());
                m_iconEngine = engine;
            }
        }
        m_windowGuard->attach(window);
        // 避让叠合判定需要侧栏自身矩形；rootObject 非 QQuickWindow 时为
        // nullptr，attachPanel 据此解除绑定
        m_panelAvoidWatcher->attachPanel(window);
    });

    // 多任务视图避让（kwin multitaskview 特效对 Dock/Notification 类型窗口不经缩略图
    // 收录、也不隐藏，直接绘制在概览之上——面板置顶=Notification/置底=Dock 恰命中，
    // 两种模式都不避让。与任务栏 DockHelper 同源，监听特效 setActive 发出的
    // MultitaskStateChanged，进入 MMV 临时隐藏窗口、退出自动恢复）
    watchMultitaskView();

    return true;
}

void WidgetToolbarPanel::onMultitaskStateChanged(bool active)
{
    // 记下"信号已到"：watchMultitaskView() 的异步初始态应答据此让位（见该函数）
    m_multitaskSignalSeen = true;
    setMultitaskAvoided(active);
}

void WidgetToolbarPanel::watchMultitaskView()
{
    // 信号由特效 setActive 无条件发出，覆盖 dock 按钮（com.deepin.wm ShowWorkspace）、
    // Meta+S 全局快捷键、触摸板手势等全部唤起路径，且 X11 / Wayland 行为一致。
    // service 传空串匹配任意发送者（与 dde-shell DockHelper 用法一致）。
    QDBusConnection::sessionBus().connect(
        QString(), QStringLiteral("/KWin"), QStringLiteral("org.kde.KWin"),
        QStringLiteral("MultitaskStateChanged"), this,
        SLOT(onMultitaskStateChanged(bool)));

    // 初始态对账：宿主可能在 MMV 开启期间重启（错过 true 事件）。dde-fakewm
    // 经同一信号缓存了该状态，异步查询一次；服务缺失/失败则静默保持 false。
    QDBusMessage query = QDBusMessage::createMethodCall(
        QStringLiteral("com.deepin.wm"), QStringLiteral("/com/deepin/wm"),
        QStringLiteral("com.deepin.wm"), QStringLiteral("GetMultiTaskingStatus"));
    auto *watcher = new QDBusPendingCallWatcher(
        QDBusConnection::sessionBus().asyncCall(query), this);
    connect(watcher, &QDBusPendingCallWatcher::finished, this,
            [this](QDBusPendingCallWatcher *w) {
                // 应答只用于补齐"错过的 true 事件"：若查询往返期间已经收到过
                // MultitaskStateChanged（用户恰好此时开关视图），迟到的旧应答
                // 会覆盖更新的信号值，故有信号在先就丢弃这次应答。
                if (!w->isError() && !m_multitaskSignalSeen) {
                    const QList<QVariant> args = w->reply().arguments();
                    if (!args.isEmpty())
                        setMultitaskAvoided(args.first().toBool());
                }
                w->deleteLater();
            });
}

bool WidgetToolbarPanel::visible() const
{
    return m_visible;
}

WidgetManager *WidgetToolbarPanel::widgetManager() const
{
    return m_widgetManager;
}

WidgetListModel *WidgetToolbarPanel::widgetListModel() const
{
    return m_widgetListModel;
}

QQuickWindow *WidgetToolbarPanel::rootWindow() const
{
    return qobject_cast<QQuickWindow *>(rootObject());
}

QString WidgetToolbarPanel::panelPosition() const
{
    return WidgetTypes::positionToString(m_positionSetting);
}

void WidgetToolbarPanel::setPanelPosition(const QString &panelPosition)
{
    const WidgetTypes::PanelPosition parsed =
        WidgetTypes::positionFromString(panelPosition, WidgetTypes::kDefaultPanelPosition);
    if (parsed == m_positionSetting)
        return;
    m_positionSetting = parsed;
    if (m_config && m_config->isValid())
        m_config->setValue(QStringLiteral("position"),
                           WidgetTypes::positionToString(parsed));
    if (parsed == WidgetTypes::PanelPosition::Auto) {
        // 与外部改动同一套就绪门（见 init 注释）。
        if (m_positionReady) {
            m_positionReady = false;
            Q_EMIT positionReadyChanged(false);
        }
        if (m_autoReadyTimer)
            m_autoReadyTimer->start();
    } else {
        if (m_autoReadyTimer)
            m_autoReadyTimer->stop();
        markPositionReady();
    }
    resolvePosition();
    Q_EMIT panelPositionChanged(WidgetTypes::positionToString(parsed));
}

QString WidgetToolbarPanel::resolvedPosition() const
{
    return WidgetTypes::positionToString(m_resolvedPosition);
}

bool WidgetToolbarPanel::horizontal() const
{
    return WidgetTypes::isHorizontalPosition(m_resolvedPosition);
}

bool WidgetToolbarPanel::positionReady() const
{
    return m_positionReady;
}

void WidgetToolbarPanel::markPositionReady()
{
    if (m_positionReady)
        return;
    m_positionReady = true;
    Q_EMIT positionReadyChanged(true);
}

int WidgetToolbarPanel::dockPositionFallback() const
{
    return m_dockPositionFallback;
}

void WidgetToolbarPanel::setDockPositionFallback(int dockPosition)
{
    const int normalized = (dockPosition >= 0 && dockPosition <= 3)
                               ? dockPosition
                               : WidgetTypes::kDockPositionUnknown;
    if (normalized == m_dockPositionFallback)
        return;
    m_dockPositionFallback = normalized;
    Q_EMIT dockPositionFallbackChanged(normalized);
    if (m_positionSetting == WidgetTypes::PanelPosition::Auto)
        resolvePosition();
}

void WidgetToolbarPanel::resolvePosition()
{
    WidgetTypes::PanelPosition resolved = m_positionSetting;
    bool sourceKnown = false;
    if (resolved == WidgetTypes::PanelPosition::Auto) {
        // 优先级：dock DConfig（权威）> DS.applet dock position（后备）>
        // 上次解析结果（启动早期不闪动）> right（最终兜底）。
        WidgetTypes::PanelPosition dock = dockPositionFromConfig(m_dockConfig);
        sourceKnown = dock != WidgetTypes::PanelPosition::Auto;
        if (!sourceKnown) {
            dock = WidgetTypes::positionFromDockPosition(m_dockPositionFallback);
            sourceKnown = dock != WidgetTypes::PanelPosition::Auto;
        }
        resolved = sourceKnown ? dock : m_lastResolvedPosition;
        if (resolved == WidgetTypes::PanelPosition::Auto)
            resolved = WidgetTypes::kDefaultPanelPosition;
        if (resolved != m_lastResolvedPosition) {
            m_lastResolvedPosition = resolved;
            if (m_config && m_config->isValid()) {
                m_config->setValue(QStringLiteral("resolvedPosition"),
                                   WidgetTypes::positionToString(resolved));
            }
        }
    }
    applyResolvedPosition(resolved);
    // 拿到任一权威/后备源即可结束就绪等待，不必等满 3 秒。放在应用解析结果
    // 之后，保证 QML 看到 positionReady=true 时 resolvedPosition 已是新值，
    // 不会先按旧边画一帧。
    if (m_positionSetting == WidgetTypes::PanelPosition::Auto && sourceKnown)
        markPositionReady();
}

void WidgetToolbarPanel::applyResolvedPosition(WidgetTypes::PanelPosition position)
{
    if (position == WidgetTypes::PanelPosition::Auto)
        position = WidgetTypes::kDefaultPanelPosition;
    if (m_resolvedPosition == position)
        return;
    m_resolvedPosition = position;
    // 方向由位置推导：上/下 → 横向四行，左/右 → 纵向四列。管理器切换方向时
    // 会对目标方向完整规范化（横纵尺寸共享，另一方向可能已越界）。
    if (m_widgetManager)
        m_widgetManager->setOrientation(WidgetTypes::orientationForPosition(position));
    DEBUG_LOG(panel, QStringLiteral("resolvedPosition -> %1 (horizontal=%2)")
                         .arg(resolvedPosition())
                         .arg(horizontal()));
    Q_EMIT resolvedPositionChanged(resolvedPosition());
}

QRect WidgetToolbarPanel::popupGeometry(int width, int height, int mouseX,
                                       int mouseY, int panelLeft, int panelTop) const
{
    const int desiredWidth = qMax(1, width);
    const int desiredHeight = qMax(1, height);
    QQuickWindow *window = rootWindow();
    if (!window)
        return QRect(panelLeft, panelTop, desiredWidth, desiredHeight);

    // 面板窗口在屏幕上的位置由 QML 按锚点/边距推算后传入：Wayland 下
    // QWindow::position() 恒为 (0,0)，不能作为全局坐标来源。
    const QRect windowRect(QPoint(panelLeft, panelTop), window->size());
    QScreen *screen = window->screen();
    // 用屏幕**可用区域**（X11 下已扣除 dock/边距；Wayland 由合成器给出），
    // 而非整屏几何：这是"绝不出屏"的最终判据。
    const QRect screenRect = screen ? screen->availableGeometry()
                                    : QRect(windowRect.topLeft(), QSize(1920, 1080));
    // 尺寸先夹到屏幕内：弹窗比屏幕还大时也只能按屏幕尺寸显示（内容自行滚动）
    const int popupWidth = qMin(desiredWidth, qMax(1, screenRect.width()));
    const int popupHeight = qMin(desiredHeight, qMax(1, screenRect.height()));
    const QPoint relative = PanelGeometry::placePopup(
        edgeForPosition(m_resolvedPosition), windowRect, QSize(popupWidth, popupHeight),
        screenRect, QPoint(mouseX, mouseY));
    return QRect(windowRect.topLeft() + relative, QSize(popupWidth, popupHeight));
}

QRect WidgetToolbarPanel::screenAvailableGeometry() const
{
    QQuickWindow *window = rootWindow();
    QScreen *screen = window ? window->screen() : QGuiApplication::primaryScreen();
    if (!screen)
        return QRect(0, 0, 1920, 1080);
    return screen->availableGeometry();
}

void WidgetToolbarPanel::setVisible(bool visible)
{
    if (m_visible == visible) {
        return;
    }
    m_visible = visible;
    if (m_config && m_config->isValid()) {
        m_config->setValue("visible", visible);
    }
    // 用户要求显示面板时，先按窗口树真值对账一次：避让状态若因漏事件而滞留，
    // 面板会一直不显示且用户无法自救；此刻立即纠正，保证显示按钮永远有效。
    const bool rechecked = visible && m_panelAvoidWatcher;
    if (rechecked) {
        m_panelAvoidWatcher->recheck();
    }
    // 显隐是排查"面板不见了"的第一现场：记下用户意图、是否已对账、以及此刻
    // 两个避让量的实际值——三者合起来才能判定窗口为何最终没露出来。
    DEBUG_LOG(panel, QStringLiteral("visible -> %1 (recheck=%2, multitaskAvoided=%3, "
                                    "panelAvoided=%4, watcher=%5)")
                         .arg(visible)
                         .arg(rechecked)
                         .arg(m_multitaskAvoided)
                         .arg(panelAvoided())
                         .arg(m_panelAvoidWatcher ? "alive" : "null"));
    Q_EMIT visibleChanged(visible);
}

bool WidgetToolbarPanel::pinned() const
{
    return m_pinned;
}

void WidgetToolbarPanel::setPinned(bool pinned)
{
    if (m_pinned == pinned) {
        return;
    }
    m_pinned = pinned;
    if (m_config && m_config->isValid()) {
        m_config->setValue("pinned", pinned);
    }
    if (m_windowGuard)
        m_windowGuard->setPinned(pinned);
    // 置顶改变窗口类型（Notification/Dock），会连带影响 kwin 与避让判定，值得留痕
    DEBUG_LOG(panel, QStringLiteral("pinned -> %1 (windowGuard=%2)")
                         .arg(pinned)
                         .arg(m_windowGuard ? "alive" : "null"));
    Q_EMIT pinnedChanged(pinned);
}

bool WidgetToolbarPanel::multitaskAvoided() const
{
    return m_multitaskAvoided;
}

bool WidgetToolbarPanel::panelAvoided() const
{
    return m_panelAvoidWatcher && m_panelAvoidWatcher->avoided();
}

QString WidgetToolbarPanel::appVersion() const
{
    // WIDGETTOOLBAR_VERSION 由 panel/CMakeLists.txt 从工程 PROJECT_VERSION 注入；
    // 万一构建系统没定义（例如被别的工程直接编译本文件），退回 "unknown" 而不是
    // 编译失败，也不在 QML 侧再维护一份会过期的常量。
#ifdef WIDGETTOOLBAR_VERSION
    return QStringLiteral(WIDGETTOOLBAR_VERSION);
#else
    return QStringLiteral("unknown");
#endif
}

void WidgetToolbarPanel::setMultitaskAvoided(bool avoided)
{
    if (m_multitaskAvoided == avoided)
        return;
    m_multitaskAvoided = avoided;
    // 刻意不触碰 m_visible/DConfig/托盘高亮：避让是临时视觉态，
    // 用户显隐语义（含重启恢复）保持不变，退出 MMV 后自动回来
    // 跃变日志：面板"自己不见了"的另一大来源，且此路径不经 setVisible，无它即无痕迹
    DEBUG_LOG(panel, QStringLiteral("multitaskAvoided -> %1 (kwin MultitaskStateChanged)").arg(avoided));
    Q_EMIT multitaskAvoidedChanged(avoided);
}

bool WidgetToolbarPanel::cardTransparent() const
{
    return m_cardTransparent;
}

void WidgetToolbarPanel::setCardTransparent(bool cardTransparent)
{
    if (m_cardTransparent == cardTransparent) {
        return;
    }
    m_cardTransparent = cardTransparent;
    if (m_config && m_config->isValid()) {
        m_config->setValue("cardTransparent", cardTransparent);
    }
    DEBUG_LOG(panel, QStringLiteral("cardTransparent -> %1").arg(cardTransparent));
    Q_EMIT cardTransparentChanged(cardTransparent);
}

// 卡片名称显示：全局唯一开关，刻意没有按实例的读写接口（避免面板出现每卡各自
// 的显隐状态）。开启时由**格高变高**让出名称空间、卡片宽度保持不变（见 main.qml
// 的 cardLabelHeight/cardLabelShrink/cardSpacingY），多行卡片随之相应变高。
bool WidgetToolbarPanel::showCardNames() const
{
    return m_showCardNames;
}

void WidgetToolbarPanel::setShowCardNames(bool showCardNames)
{
    if (m_showCardNames == showCardNames) {
        return;
    }
    m_showCardNames = showCardNames;
    if (m_config && m_config->isValid()) {
        m_config->setValue("showCardNames", showCardNames);
    }
    DEBUG_LOG(panel, QStringLiteral("showCardNames -> %1").arg(showCardNames));
    Q_EMIT showCardNamesChanged(showCardNames);
}

// 网络服务同意标记：与其余面板级开关同范式——先持久化、后发信号。全局一次同意，
// 由添加面板在网络协议弹窗"同意并添加"时写入，此后联网组件不再询问。
bool WidgetToolbarPanel::networkConsentGranted() const
{
    return m_networkConsentGranted;
}

void WidgetToolbarPanel::setNetworkConsentGranted(bool granted)
{
    if (m_networkConsentGranted == granted) {
        return;
    }
    m_networkConsentGranted = granted;
    if (m_config && m_config->isValid()) {
        m_config->setValue("networkConsentGranted", granted);
    }
    DEBUG_LOG(panel, QStringLiteral("networkConsentGranted -> %1").arg(granted));
    Q_EMIT networkConsentGrantedChanged(granted);
}

bool WidgetToolbarPanel::locationConsentGranted() const
{
    return m_locationConsentGranted;
}

void WidgetToolbarPanel::setLocationConsentGranted(bool granted)
{
    if (m_locationConsentGranted == granted) {
        return;
    }
    m_locationConsentGranted = granted;
    if (m_config && m_config->isValid()) {
        m_config->setValue("locationConsentGranted", granted);
    }
    // 授权即代表授权弹窗已经展示过：拒绝/同意都算"问过了"，避免每次添加
    // 声明 requiresLocation 的组件都重复打扰。
    if (granted && !m_locationConsentPrompted) {
        setLocationConsentPrompted(true);
    }
    if (m_location) {
        m_location->setAllowed(granted);
    }
    DEBUG_LOG(panel, QStringLiteral("locationConsentGranted -> %1").arg(granted));
    Q_EMIT locationConsentGrantedChanged(granted);
}

bool WidgetToolbarPanel::locationConsentPrompted() const
{
    return m_locationConsentPrompted;
}

void WidgetToolbarPanel::setLocationConsentPrompted(bool prompted)
{
    if (m_locationConsentPrompted == prompted) {
        return;
    }
    m_locationConsentPrompted = prompted;
    if (m_config && m_config->isValid()) {
        m_config->setValue("locationConsentPrompted", prompted);
    }
    DEBUG_LOG(panel, QStringLiteral("locationConsentPrompted -> %1").arg(prompted));
    Q_EMIT locationConsentPromptedChanged(prompted);
}

void WidgetToolbarPanel::toggle()
{
    // 按"面板此刻是否真实显示在屏幕上"翻转，而不能盲翻持久化的 m_visible：
    // 面板被任一避让态（MMV/外部面板，含漏事件造成的滞留）临时隐藏时 m_visible
    // 仍为 true（避让设计上刻意不触碰它），盲翻会把这一次点击写成用户"隐藏"意图，
    // 遮挡解除、避让量归零后绑定因 visible=false 不再显示——面板唤不回来，必须再点
    // 一次。有效可见态必须在任何 recheck 之前捕获：recheck 会同步改写避让量。
    const bool panelAvoidedNow = panelAvoided();
    const bool effectivelyVisible =
        m_visible && !m_multitaskAvoided && !panelAvoidedNow;
    DEBUG_LOG(panel, QStringLiteral("toggle() from tray/D-Bus (visible=%1, multitaskAvoided=%2, "
                                    "panelAvoided=%3, effectivelyVisible=%4)")
                         .arg(m_visible)
                         .arg(m_multitaskAvoided)
                         .arg(panelAvoidedNow)
                         .arg(effectivelyVisible));
    if (effectivelyVisible) {
        setVisible(false);
        return;
    }
    // 有效不可见 → 这一次点击表达"要求显示"。先对账滞留避让：m_visible 已为 true 时
    // setVisible(true) 会因相等早退、不会触发其内的 recheck，故在此显式调用；
    // 再 setVisible(true)——m_visible 已为 true 时虽早退，但 recheck 释放避让后绑定
    // 已自动显示；若为真实遮挡（recheck 不释放），m_visible 保持 true，遮挡关闭后
    // 面板自动回来。
    if (m_panelAvoidWatcher) {
        m_panelAvoidWatcher->recheck();
    }
    setVisible(true);
}

void WidgetToolbarPanel::show()
{
    setVisible(true);
}

void WidgetToolbarPanel::hide()
{
    setVisible(false);
}

void WidgetToolbarPanel::openSettings()
{
    DEBUG_LOG(panel, "openSettings() via D-Bus");
    Q_EMIT settingsRequested();
}

void WidgetToolbarPanel::showAbout()
{
    DEBUG_LOG(panel, "showAbout() via D-Bus");
    Q_EMIT aboutRequested();
}

void WidgetToolbarPanel::openAddWidget()
{
    DEBUG_LOG(panel, "openAddWidget() via D-Bus");
    Q_EMIT addWidgetRequested();
}

void WidgetToolbarPanel::autoArrange()
{
    DEBUG_LOG(panel, QStringLiteral("autoArrange() via D-Bus (manager=%1)")
                         .arg(m_widgetManager ? "alive" : "null"));
    if (m_widgetManager)
        m_widgetManager->autoArrangeAll();
    Q_EMIT autoArrangeRequested();
}

bool WidgetToolbarPanel::debugMode() const
{
    return m_debugMode;
}

QString WidgetToolbarPanel::immersionMode() const
{
    return m_immersionMode;
}

// 通透模式三档（off/auto/always）：与其余面板级开关同范式——先归一化、判等早退，
// 再持久化 DConfig、发信号；QML 侧只读写 Panel.immersionMode，动画与热区逻辑在 QML。
void WidgetToolbarPanel::setImmersionMode(const QString &immersionMode)
{
    const QString normalized = normalizeImmersionMode(immersionMode);
    if (normalized != immersionMode.trimmed().toLower()) {
        qWarning() << "invalid widget toolbar immersion mode" << immersionMode
                   << "falling back to off";
    }
    if (m_immersionMode == normalized)
        return;
    m_immersionMode = normalized;
    if (m_config && m_config->isValid())
        m_config->setValue(QStringLiteral("immersionMode"), normalized);
    DEBUG_LOG(panel, QStringLiteral("immersionMode -> %1").arg(normalized));
    Q_EMIT immersionModeChanged(normalized);
}

// 调试模式开关：与其余面板级开关同范式——先持久化、后发信号，QML 侧只读写
// Panel.debugMode，实际是否落盘由 DebugLogger 内部的 enabled 门决定。
void WidgetToolbarPanel::setDebugMode(bool debugMode)
{
    if (m_debugMode == debugMode) {
        return;
    }
    m_debugMode = debugMode;
    if (m_config && m_config->isValid()) {
        m_config->setValue("debugMode", debugMode);
    }
    // 顺序：开启时先启用再写日志；关闭时必须先写日志再关——DEBUG_LOG 会先判
    // isEnabled()，关闭时该值已为假，那条记录会永远不落盘。
    if (debugMode) {
        DebugLogger::instance()->setEnabled(true);
        DEBUG_LOG(panel, QStringLiteral("debugMode -> 1"));
    } else {
        DebugLogger::instance()->log(DebugLogger::Level::Info,
                                     QStringLiteral("panel"),
                                     QStringLiteral("debugMode -> 0"));
        DebugLogger::instance()->setEnabled(false);
    }
    Q_EMIT debugModeChanged(debugMode);
}

D_APPLET_CLASS(WidgetToolbarPanel)
#include "widgettoolbarpanel.moc"
