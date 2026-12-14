// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "windowguard.h"

#include "widgettypes.h"

#include <dlayershellwindow.h>
#include <dsglobal.h>

DS_USE_NAMESPACE

// 与 main.qml 的 contentPadding 保持一致：三条 layer-shell 边距的下限。
// 边距任何时刻都不应为 0（0 会让面板在首次映射时被拉满全高）。
static constexpr int kDefaultMargin = 10;

#include <QDebug>
#include <QGuiApplication>
#include <QPlatformSurfaceEvent>
#include <QQuickWindow>
#include <QScreen>

#include <cstring>
#include <optional>

WindowGuard::WindowGuard(QObject *parent)
    : QObject(parent)
{
    // X11 下短轮询校准窗口几何：边距/屏幕数据就绪时机不稳定，事件钩子可能错过，
    // 按当前边距重算期望几何，与实际不符即修正（约 5s 后自动停止）。
    m_geometryTimer.setInterval(250);
    m_geometryTimer.setSingleShot(false);
    connect(&m_geometryTimer, &QTimer::timeout, this, [this]() {
        if (QGuiApplication::platformName() != "xcb") {
            m_geometryTimer.stop();
            return;
        }
        enforceFrameless();
        // 窗口首次映射后若边距/屏幕数据尚未定型，kwin 的 manage 可能按映射时
        // 几何做过 placement，此处持续校准直到稳定（修复后窗口不会被最大化，
        // 纠正均被 kwin 接受，一两个 tick 即收敛）。
        if (++m_geometryTicks > 40)
            m_geometryTimer.stop();
    });
}

void WindowGuard::attach(QQuickWindow *window)
{
    if (!window || window == m_window)
        return;
    if (m_window)
        m_window->removeEventFilter(this);
    m_window = window;
    m_window->installEventFilter(this);
    if (auto *shell = DLayerShellWindow::get(m_window)) {
        connect(shell, &DLayerShellWindow::layerChanged, this, &WindowGuard::enforceFrameless);
        // X11 下边距由 0 变为正确值后，模拟层可能不按最新边距重放窗口几何，
        // 这里监听边距变化直接重算锚定几何（enforceFrameless 内部仅 xcb 生效）。
        connect(shell, &DLayerShellWindow::marginsChanged, this, &WindowGuard::enforceFrameless);
        // 契约 R4：方向切换会整体替换 anchors（左右 ↔ 上下），模拟层不保证在
        // anchors 变化后立即重放窗口几何；这里同样直接重算一次（仅 xcb 生效）。
        connect(shell, &DLayerShellWindow::anchorsChanged, this, &WindowGuard::enforceFrameless);
        // QML 的 preferredWidth/preferredHeight（内容尺寸声明）变化时也重算一次：
        // 切换任务栏位置时 anchors/margins/preferred* 的求值顺序不保证，几何纠偏
        // 必须读到最后定型的 preferred* 才能给出正确目标（见 enforceFrameless 内
        // "内容尺寸优先取 preferred*" 的说明）。
        connect(shell, &DLayerShellWindow::geometryHintsChanged,
                this, &WindowGuard::enforceFrameless);
        // QML 端的边距绑定在组件完成阶段才求值，而本 attach()（rootObjectChanged 时触发）
        // 早于该阶段：窗口首次映射前若边距仍为 0，模拟层/几何守护会以 0 边距计算几何，
        // 面板被拉满全高（首次打开时上下边距为 0）。这里先按 contentPadding（main.qml 中
        // 的常量，现为 10，如修改需同步）下限补齐，任何求值顺序下都不会出现 0 边距。
        // 四边通用：面板可能锚定在任意一边（上/下/左/右），四条边距都不能是 0
        // （当前未使用的边距无副作用，锚定公式只读对应方向的两条）。
        if (shell->topMargin() == 0)
            shell->setTopMargin(kDefaultMargin);
        if (shell->rightMargin() == 0)
            shell->setRightMargin(kDefaultMargin);
        if (shell->bottomMargin() == 0)
            shell->setBottomMargin(kDefaultMargin);
        if (shell->leftMargin() == 0)
            shell->setLeftMargin(kDefaultMargin);
    }
    enforceFrameless();
    m_geometryTicks = 0;
    m_geometryTimer.start();
}

void WindowGuard::setPinned(bool pinned)
{
    if (m_pinned == pinned)
        return;
    m_pinned = pinned;
    enforceFrameless();
}

// 小组件点击进入文本编辑时的键盘焦点请求（见头文件注释）。
void WindowGuard::ensureKeyboardFocus(QQuickWindow *window)
{
    if (!window)
        return;
    // 常规激活请求：置顶（Notification）等 kwin 愿意放行的场景直接生效；
    // Dock 类面板窗会被 kwin 拒绝，真正生效的是下方按 X 真实焦点直设。
    window->requestActivate();
    if (QGuiApplication::platformName() != "xcb")
        return; // Wayland：layer-shell OnDemand 表面由合成器在点击时授予键盘
    // X11：不能以 QWindow::isActive() 判断成败——kwin 对 Dock 类面板窗只做
    // "逻辑激活"（Qt 收到激活状态、isActive() 为 true），却不会把 X 输入焦点
    // 移过来，击键仍进前层窗口。因此以 X 服务器真实输入焦点（xcb_get_input_focus）
    // 为准做有界轮询：焦点不在本窗口就 xcb_set_input_focus 直设（与 xdotool
    // windowfocus 同路径，kwin 接受），直到成功或有界结束。仅由用户在本窗口
    // 内的点击手势触发，最多 ~1.2s，不会凭空抢焦点。
    ensureXInputFocus(window, 0);
}

// 有界重试直设 X 输入焦点：attempt 为已尝试次数，上限 8 拍（约 1.2s）。
// 计时器以 window 为上下文：窗口销毁即自动中止。
void WindowGuard::ensureXInputFocus(QQuickWindow *window, int attempt)
{
    constexpr int kMaxAttempts = 8;
    if (attempt >= kMaxAttempts || !window->handle())
        return;
    auto *x11App = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
    if (!x11App || !x11App->connection())
        return;
    xcb_connection_t *conn = x11App->connection();
    const xcb_window_t target = window->winId();
    // 用户在这段有界重试期间点了别的窗口（Qt 侧焦点窗口已换人）时立即收手：
    // 否则每一拍都会把 X 输入焦点抢回面板，表现为"约 1 秒内点谁都点不住"。
    // 只对"已换成别的窗口"成立：focusWindow() 为空（无主状态）不中止，
    // 因为那正是需要直设焦点的情形。
    if (QWindow *focused = QGuiApplication::focusWindow(); focused && focused != window)
        return;
    auto cookie = xcb_get_input_focus(conn);
    xcb_get_input_focus_reply_t *reply = xcb_get_input_focus_reply(conn, cookie, nullptr);
    if (reply) {
        if (reply->focus == target) {
            free(reply);
            return; // 真实焦点已在本窗口，成功收工
        }
        free(reply);
        // 焦点在其它窗口（含 NONE/POINTER_ROOT 无主状态）：直设到本窗口。
        // 立即直设 + 延迟复查：覆盖 kwin 处理先前激活请求后可能回卷的竞态。
        xcb_set_input_focus(conn, XCB_INPUT_FOCUS_PARENT, target, XCB_CURRENT_TIME);
    }
    QTimer::singleShot(150, window, [window, attempt]() {
        ensureXInputFocus(window, attempt + 1);
    });
}

// 期望 flags 与 QML 端 applyLayerFlags 保持一致：置顶时 WindowStaysOnTopHint，
// 置底时 WindowStaysOnBottomHint。仅在 xcb 平台需要（Wayland 下 layer-shell
// 窗口由合成器管理；X11 下 LayerShellEmulation 的 layer 映射在窗口 hide/show
// 重建原生窗口后不会重新应用，故层级完全由这里恢复的 flags 保证）。
// 注意 flags 刻意不含 Qt::FramelessWindowHint：Qt 对带 Frameless 的窗口写
// _MOTIF_WM_HINTS 时（setMotifWmHints）不置 MWM_HINTS_FUNCTIONS 位、functions
// 恒为 MWM_FUNC_ALL，kwin 的 MotifHints::testFunction() 对无 Functions 位的属性
// 返回"全部功能允许"，isMaximizable()=true——首次映射高度达到工作区时被 kwin
// 垂直最大化（y=0、上下边距为 0）并被钉住（configureRequest 拒绝、合成
// ConfigureNotify 回拉）。Min/Close 按钮 hint（无 Maximize）让 Qt 写出
// functions=MOVE|RESIZE|MINIMIZE|CLOSE 且带 Functions 位，kwin 判定不可最大化。
void WindowGuard::enforceFrameless()
{
    if (!m_window || QGuiApplication::platformName() != "xcb") {
        return;
    }
    // 手动窗口类型（Qt 私有扩展点）：QXcbWindow::setWindowFlags → setWmWindowType
    // 读取该动态属性（qxcbwindow.cpp setWindowFlags 内 dynamicPropertyNames 检查），
    // 在每次平台窗口创建（含 hide/show 重建）与每次 setFlags 时、映射之前写入
    // _NET_WM_WINDOW_TYPE=[类型, UTILITY, NORMAL]；值域为 QXcbWindow::WindowType
    // 位掩码（私有头文件，值取自 Qt 6.8 源码）：Notification=0x800、Dock=0x4。
    // 这使重建窗口的映射前类型恒定正确（kwin 对 Notification 走 placeOnScreenDisplay
    // 仅移动、对 Dock 直接跳过 placement），且不被 flags 派生的类型覆盖；
    // 置底时还需覆盖 LayerShellEmulation 在 LayerButtom 分支写入的 Normal 手动类型。
    m_window->setProperty("_q_xcb_wm_window_type",
                          static_cast<int>(m_pinned ? 0x800 : 0x4));
    Qt::WindowFlags desired = Qt::Tool
        | Qt::WindowMinimizeButtonHint | Qt::WindowCloseButtonHint;
    desired |= m_pinned ? Qt::WindowStaysOnTopHint : Qt::WindowStaysOnBottomHint;
    if (m_window->flags() != desired) {
        m_window->setFlags(desired);
    }
    // QWindow::setFlags() 会触发 QXcbWindow 按 flags 重算 _NET_WM_WINDOW_TYPE
    // （Qt.Tool → UTILITY + NORMAL），覆盖 LayerShellEmulation 按 layer 设置的
    // 类型；QML 端 applyLayerFlags 也可能在任何时机 setFlags，因此这里无条件
    // 恢复面板类型（仅 xcb）。
    enforceWindowType();
    // kwin 在窗口首次管理（映射）时若窗口尺寸达到工作区大小会自动垂直最大化
    // （与窗口类型无关，实测 [NOTIFICATION, NORMAL] 类型同样被拉满全高）；显式
    // motif 白名单（不含 Maximize）让 kwin 判定不可最大化，从根源阻止。
    // 注意：这里的写发生在映射之后（SurfaceCreated 为异步事件），kwin 的 manage
    // 判定不可见；真正在映射前生效的是 Qt 侧写入（本函数开头 setFlags 触发的
    // setMotifWmHints，由 main.qml/本函数的 flags 组合保证），此处仅作双保险。
    enforceMotifHints();
    // 兜底：X11 LayerShellEmulation 的 onPositionChanged 依赖 QWindow::screen()
    // 与 marginsChanged 时序，窗口 hide/show 重建后可能不按最新边距放置窗口
    // （实测 margins 正确但窗口几何停留在旧值）。这里按 DLayerShellWindow 当前
    // anchors + preferred* 内容尺寸 + 边距用统一的四边公式（widgettypes.h 的
    // PanelGeometry）直接计算并设置；Right 分支与改动前的 x/y/h 公式逐字符等价。
    // 只在窗口事件（显示/曝光/重建）与 anchors/margins/preferred* 变化时执行，
    // 目标几何与当前相等即不再 setGeometry，无循环风险。
    // 锚点必须严格落在某一条边才纠偏；过渡/非法组合直接跳过（见下方说明）。
    if (auto *shell = DLayerShellWindow::get(m_window)) {
        if (QScreen *screen = m_window->screen()) {
            const QRect sg = screen->geometry();
            // 严格锚点判定：只有 anchors 明确落在某一条边（四边的满跨组合或
            // 单边组合）时才纠偏。切换任务栏位置时 anchors/margins/preferred*
            // 分批生效，中间会出现 Left|Right、Top|Bottom 这类无法判定方向的
            // 过渡组合——此时按 fallback 边强算几何只会把"旧边距 + 新方向"的
            // 全屏公式值写进窗口、反而制造要修的污染，故直接跳过，交给
            // dde-shell 模拟层在后续 pass（anchors 定型后）自行收敛。
            const std::optional<PanelGeometry::Edge> strictEdge =
                PanelGeometry::strictEdgeFromAnchors(shell->anchors().toInt());
            if (!strictEdge) {
                qWarning().noquote() << "widgettoolbar: skip geometry correction,"
                    << "anchors in transition/ambiguous:" << shell->anchors().toInt()
                    << "geometry:" << m_window->geometry();
                return;
            }
            const PanelGeometry::Edge edge = *strictEdge;
            // 纵向边（Left/Right）由屏幕高度决定高度，横向边（Top/Bottom）由
            // 屏幕宽度决定宽度；另一轴（内容轴）优先取 QML 声明的 preferred*——
            // X11 模拟层会把拉伸轴写成屏幕跨度，window size 在切换方向的过渡
            // pass 后可能残留全屏公式值（实测 1070/984 高、1900 宽），它**不再
            // 是**内容尺寸。preferred* 未声明（-1）时才回退 window 当前 size，
            // 兼容 Wayland/旧 QML 行为。
            const int contentWidth = shell->preferredWidth() > 0
                ? shell->preferredWidth() : m_window->width();
            const int contentHeight = shell->preferredHeight() > 0
                ? shell->preferredHeight() : m_window->height();
            const bool horizontal = PanelGeometry::isHorizontalEdge(edge);
            // 首帧（QML 尺寸绑定尚未求值、窗口刚重建）内容尺寸可能为 0：横向边
            // 以 0 高、纵向边以 0 宽算出的目标几何是错误几何（Top/Bottom 会被压成
            // 零高），不是待校准的中间态。直接跳过几何校正（窗口类型/flags 已在上方
            // 恢复），交给 250ms 校准轮询与尺寸确定后的 Resize 事件重算。
            if (horizontal ? contentHeight <= 0 : contentWidth <= 0) {
                qWarning().noquote() << "widgettoolbar: skip geometry correction,"
                    << "window content size not ready:"
                    << QSize(contentWidth, contentHeight) << "edge:" << int(edge);
                return;
            }
            const QRect target = PanelGeometry::panelRect(
                edge, sg, horizontal ? 0 : contentWidth,
                horizontal ? contentHeight : 0, shell->topMargin(),
                shell->rightMargin(), shell->bottomMargin(), shell->leftMargin());
            if (m_window->geometry() != target) {
                qWarning().noquote() << "widgettoolbar: correcting X11 geometry"
                    << m_window->geometry() << "->" << target
                    << "edge:" << int(edge) << "margins(top/right/bottom/left):"
                    << shell->topMargin() << shell->rightMargin()
                    << shell->bottomMargin() << shell->leftMargin()
                    << "anchors:" << shell->anchors().toInt()
                    << "screen:" << sg;
                m_window->setGeometry(target);
            }
        }
    }
}

// 恢复 X11 窗口类型（_NET_WM_WINDOW_TYPE）：
// LayerShellEmulation 按 layer 设置的类型（Overlay→Notification/Buttom→Normal/
// Top→Dock）会被 QWindow::setFlags() 重算的类型（UTILITY+NORMAL）覆盖，kwin
// 对含 NORMAL 的窗口执行 placement（本机为垂直最大化），面板首次打开时上下
// 边距为 0（y=0、高度=工作区高度）。这里按 pinned 状态直接以 xcb_change_property
// 整体替换类型列表（置顶=Notification、置底=Dock），kwin 将面板识别为面板窗口
// 而非普通窗口，不再最大化。仅在 xcb 平台生效，Wayland 下为无操作。
void WindowGuard::enforceWindowType()
{
    if (!m_window || !m_window->handle()
        || QGuiApplication::platformName() != "xcb") {
        return;
    }
    auto *x11App = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
    if (!x11App || !x11App->connection()) {
        return;
    }
    xcb_connection_t *conn = x11App->connection();

    // 惰性缓存原子：窗口类型属性与两个面板类型值（首次使用时 intern）
    auto ensureAtom = [conn](xcb_atom_t *slot, const char *name) {
        if (*slot != 0)
            return;
        xcb_intern_atom_cookie_t cookie = xcb_intern_atom(conn, 0, std::strlen(name), name);
        xcb_intern_atom_reply_t *reply = xcb_intern_atom_reply(conn, cookie, nullptr);
        if (reply) {
            *slot = reply->atom;
            free(reply);
        }
    };
    ensureAtom(&m_wmTypeAtom, "_NET_WM_WINDOW_TYPE");
    ensureAtom(&m_notificationAtom, "_NET_WM_WINDOW_TYPE_NOTIFICATION");
    ensureAtom(&m_dockAtom, "_NET_WM_WINDOW_TYPE_DOCK");
    ensureAtom(&m_normalAtom, "_NET_WM_WINDOW_TYPE_NORMAL");
    if (m_wmTypeAtom == 0) {
        return;
    }

    // 与 LayerShellEmulation 的 setWindowType 输出一致：主类型 + NORMAL 双元素
    // （通知中心窗口即 [NOTIFICATION, NORMAL]，实测 kwin 不做特殊放置）。
    const xcb_atom_t types[2] = {
        m_pinned ? m_notificationAtom : m_dockAtom,
        m_normalAtom
    };
    xcb_change_property(conn, XCB_PROP_MODE_REPLACE, m_window->winId(), m_wmTypeAtom,
                        XCB_ATOM_ATOM, 32, 2, types);
    xcb_flush(conn);
}

// 显式声明 _MOTIF_WM_HINTS：kwin 在 X11Window::manage 里按
// isMaximizable()（内部检查 Motif hints 的 maximize 功能）决定是否把
// "尺寸达到工作区"的新窗口自动最大化；Qt 对无边框窗口不写 functions
// 标志，kwin 视为"未限制"（允许最大化）。这里写入 functions 白名单
// （MWM_FUNC_MOVE | MWM_FUNC_RESIZE，不含 MWM_FUNC_MAXIMIZE），
// kwin 判定不可最大化，面板首次映射时不会被拉满工作区高度。
// 仅在 xcb 平台生效，Wayland 下为无操作。
void WindowGuard::enforceMotifHints()
{
    if (!m_window || !m_window->handle()
        || QGuiApplication::platformName() != "xcb") {
        return;
    }
    auto *x11App = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
    if (!x11App || !x11App->connection()) {
        return;
    }
    xcb_connection_t *conn = x11App->connection();

    auto ensureAtom = [conn](xcb_atom_t *slot, const char *name) {
        if (*slot != 0)
            return;
        xcb_intern_atom_cookie_t cookie = xcb_intern_atom(conn, 0, std::strlen(name), name);
        xcb_intern_atom_reply_t *reply = xcb_intern_atom_reply(conn, cookie, nullptr);
        if (reply) {
            *slot = reply->atom;
            free(reply);
        }
    };
    ensureAtom(&m_motifHintsAtom, "_MOTIF_WM_HINTS");
    if (m_motifHintsAtom == 0) {
        return;
    }

    // MwmHints：flags=MWM_HINTS_FUNCTIONS(2)，functions=MWM_FUNC_MOVE(1)|MWM_FUNC_RESIZE(2)=3，
    // decorations=0。属性类型即自身 atom，格式 32，长度 3。
    const uint32_t hints[3] = { 2 /*MWM_HINTS_FUNCTIONS*/, 3 /*MOVE|RESIZE*/, 0 };
    xcb_change_property(conn, XCB_PROP_MODE_REPLACE, m_window->winId(), m_motifHintsAtom,
                        m_motifHintsAtom, 32, 3, hints);
    xcb_flush(conn);
}

// 置底面板映射后主动降级（见头文件注释）：kwin 对面板 unmap 执行 releaseWindow
// 完全解除管理，恢复 map 即新建窗口 append 到 NormalLayer 顶部，而 dock+keepBelow
// 只决定层归属、层内不自动降低。这里由面板向 root 发 _NET_RESTACK_WINDOW client
// message（detail=Below）请求降级，面板落到 NormalLayer 底部、低于焦点窗。
// 注意 source 必须为 FromTool：kwin Workspace::lowerWindowRequest（layers.cpp）
// 对 FromApplication 且带 _NET_WM_USER_TIME 的窗口只走 lowerWindowWithinApplication，
// 仅降到同应用最低窗口之下——dde-shell 单进程托管的 dock/桌面与面板同
// WM_CLIENT_LEADER（X11Window::belongToSameApplication），dock 位于 DockLayer
// （在普通窗之上），面板会被插在 dock 之下、仍高于焦点窗；FromTool 才走
// lowerWindow 无条件降到栈底。dde-shell 属桌面 shell 组件，FromTool 语义正当。
// 仅 xcb 平台且 pinned=false 时生效，Wayland 下为无操作。
void WindowGuard::enforceBelowStacking()
{
    if (!m_window || !m_window->handle()
        || QGuiApplication::platformName() != "xcb" || m_pinned) {
        return;
    }
    auto *x11App = qGuiApp->nativeInterface<QNativeInterface::QX11Application>();
    if (!x11App || !x11App->connection()) {
        return;
    }
    xcb_connection_t *conn = x11App->connection();

    // 惰性缓存 _NET_RESTACK_WINDOW 原子（首次使用时 intern）
    if (m_restackAtom == 0) {
        const char *name = "_NET_RESTACK_WINDOW";
        xcb_intern_atom_reply_t *reply = xcb_intern_atom_reply(conn,
            xcb_intern_atom(conn, 0, std::strlen(name), name), nullptr);
        if (reply) {
            m_restackAtom = reply->atom;
            free(reply);
        }
    }
    if (m_restackAtom == 0) {
        return;
    }

    const xcb_window_t root = xcb_setup_roots_iterator(xcb_get_setup(conn)).data->root;
    // 线格式与 kwindowsystem NETRootInfo::restackRequest（netwm.cpp）一致：
    // data32 = [source, above_sibling, detail, timestamp, 0]。
    xcb_client_message_event_t ev;
    std::memset(&ev, 0, sizeof(ev));
    ev.response_type = XCB_CLIENT_MESSAGE;
    ev.format = 32;
    ev.window = m_window->winId();
    ev.type = m_restackAtom;
    ev.data.data32[0] = 2; // NET::FromTool：见函数注释，FromApplication 会被 kwin 降格为应用内降序
    ev.data.data32[1] = 0; // above sibling：无，配合 Below 即降到层底
    ev.data.data32[2] = XCB_STACK_MODE_BELOW;
    ev.data.data32[3] = XCB_CURRENT_TIME;
    xcb_send_event(conn, 0, root,
                   XCB_EVENT_MASK_SUBSTRUCTURE_REDIRECT | XCB_EVENT_MASK_SUBSTRUCTURE_NOTIFY,
                   reinterpret_cast<const char *>(&ev));
    xcb_flush(conn);
}

// 置底面板映射完成后安排降级（见头文件注释）：即时一次 + 150ms/500ms 两次复查。
// 调用方须已确认 !m_pinned（Show/SurfaceCreated 分支），置顶时完全不调度。
void WindowGuard::scheduleBelowStacking()
{
    QTimer::singleShot(0, this, &WindowGuard::enforceBelowStacking);
    for (int delay : {150, 500}) {
        QTimer::singleShot(delay, this, [this]() {
            if (!m_pinned && m_window && m_window->isVisible()) {
                enforceBelowStacking();
            }
        });
    }
}

bool WindowGuard::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_window) {
        switch (event->type()) {
        // 窗口显示/曝光与原生窗口重建（hide/show、屏幕变更导致的 dismiss 后重建）
        // 都是 LayerShellEmulation 可能替换 flags 或丢失窗口类型属性的时机，
        // 延迟到事件处理完成后统一恢复，避免在事件派发中递归修改窗口状态。
        case QEvent::Show:
            if (auto *shell = DLayerShellWindow::get(m_window)) {
                qWarning().noquote() << "widgettoolbar: window shown, margins(top/right/bottom/left):"
                    << shell->topMargin() << shell->rightMargin()
                    << shell->bottomMargin() << shell->leftMargin()
                    << "anchors:" << shell->anchors().toInt()
                    << "geometry:" << m_window->geometry();
            }
            m_geometryTicks = 0;
            m_geometryTimer.start();
            QTimer::singleShot(0, this, &WindowGuard::enforceFrameless);
            // 置底面板：映射完成后请求降序（排队于 enforceFrameless 之后）；
            // 置顶时完全不调度。
            if (!m_pinned) {
                scheduleBelowStacking();
            }
            break;
        case QEvent::Expose:
            QTimer::singleShot(0, this, &WindowGuard::enforceFrameless);
            break;
        // 尺寸从"未就绪"变为有效（首帧内容尺寸为 0 时 enforceFrameless 会跳过几何
        // 校正）或方向切换改变面板高/宽后，立即补一次校正，无需等下一个轮询 tick。
        // setGeometry 同一目标不会再次触发 Resize（几何相等即不再设置），无循环。
        case QEvent::Resize:
            enforceFrameless();
            break;
        case QEvent::PlatformSurface: {
            auto *surfaceEvent = static_cast<QPlatformSurfaceEvent *>(event);
            if (surfaceEvent->surfaceEventType() == QPlatformSurfaceEvent::SurfaceCreated) {
                // 原生窗口（重建）创建完成。注意该事件是 Qt postEvent 异步派发的，
                // 送达时映射请求往往已经发出，kwin 的 manage 判定已不可更改——
                // 映射前的正确属性由 Qt 自身在窗口创建时写入保证（手动类型属性
                // _q_xcb_wm_window_type + 本类/applyLayerFlags 的 flags 组合），
                // 这里的执行只是事件后的恢复与双保险。
                enforceFrameless();
                // 屏幕变更等场景重建原生窗口后重新映射，kwin 同样 append 到层顶；
                // 置底面板在此也请求降级（与 Show 分支保持一致）。
                if (!m_pinned) {
                    scheduleBelowStacking();
                }
            }
            break;
        }
        default:
            break;
        }
    }
    return QObject::eventFilter(watched, event);
}
