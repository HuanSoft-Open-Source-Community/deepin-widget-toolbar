// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import Qt5Compat.GraphicalEffects
import org.deepin.dtk 1.0
import org.deepin.dtk.style 1.0 as DStyle
import org.deepin.ds 1.0
import org.deepin.widgettoolbar 1.0
import "widgets/components" as Components

Window {
    id: root

    // 获取 dock 所在的屏幕，侧栏跟随该屏幕显示。
    // 对象取自 DockMarginHelper 缓存的 dockApplet，而非现场调 DS.applet()：
    // 后者是函数调用、返回值不可被 QML 跟踪，读缓存对象的 screenName 属性才会让
    // 本绑定在 dock 换屏时自动重算（缓存未就绪时回退首屏，与旧行为一致）。
    function getDockScreen() {
        let dockApplet = dockMargin.dockApplet
        if (!dockApplet) {
            return Qt.application.screens[0]
        }

        let dockScreenName = dockApplet.screenName

        for (let i = 0; i < Qt.application.screens.length; i++) {
            if (Qt.application.screens[i].name === dockScreenName) {
                return Qt.application.screens[i]
            }
        }

        return Qt.application.screens[0]
    }

    // 与任务栏之间的间距计算已迁移到 components/DockMarginHelper.qml
    function blendColorAlpha(fallback) {
        var appearance = DS.applet("org.deepin.ds.dde-appearance")
        if (!appearance || appearance.opacity < 0)
            return fallback
        // 与任务栏（dock）一致：直接使用 dde-appearance 的透明度，不做下限钳制，
        // 保证面板透明度随任务栏透明度同步变化
        return appearance.opacity
    }

    // ===== 小组件网格 =====

    // 实例 ID 列表（由 C++ WidgetManager 维护，变化时刷新）
    property var instanceIds: Panel.widgetManager ? Panel.widgetManager.instanceIds() : []
    // 位置映射（instanceId → Qt.point）：仅位置变化时刷新，避免重建 Repeater 以保留动画
    property var gridPositions: ({})
    // 布局版本：位置变化时递增，驱动内容高度等绑定重新求值
    property int layoutVersion: 0
    property bool widgetsLoaded: false
    // 占用区顶行（最上卡片的最顶行）：滚动内容与卡片渲染的归一化基准。
    // 最上卡片上方的空洞格不计入滚动高度（新增实例会自动填充首个空闲
    // 矩形，空洞本就不可见）；空网格为 0。
    property int liveGridTopRow: {
        let minY = Infinity
        for (let id in gridPositions)
            minY = Math.min(minY, gridPositions[id].y)
        return minY === Infinity ? 0 : minY
    }
    // 拖拽期间冻结的顶行（gridTopRow 的取值来源）：虚影（被拖实例）在拖拽中也留在
    // gridPositions 里并随目标格移动，若归一化基准跟着它走，拖着最上卡片下移会在
    // 拖拽中途改变基准——整块网格重排，同时位移视口补偿与"指针→网格"换算
    // （目标格会跳格）。冻结只压住"顶行抬升"：虚影下移、原位让出空洞都不许抬升
    // 基准；但避让把某张卡临时挪到基准之上时仍跟随下降（取两者较小），否则那张卡
    // 会渲染在画布上边界之外、拖拽全程不可见。startDrag 捕获、endDrag 末尾释放；
    // 释放时布局已定型，故只在落位处产生一次顶行变化（与改动前同一时机）。
    property bool topRowFrozen: false
    property int frozenGridTopRow: 0
    property int gridTopRow: root.topRowFrozen
        ? Math.min(root.frozenGridTopRow, root.liveGridTopRow)
        : root.liveGridTopRow
    property int lastGridTopRow: 0
    onGridTopRowChanged: {
        // 顶行变化（删除最上卡片/避让预览移动顶卡）时同步平移视口，保持卡片视觉
        // 位置稳定：卡片画布坐标 = (gy - gridTopRow) * pitch，顶行每增大 1 行，
        // 同一张卡在画布上就上移一个 pitch；要让它在屏幕上不动，视口在内容坐标里
        // 必须同样上移一个 pitch，即 contentY 减去同一个增量（方向与 cellY 相反）。
        // 钳制用 animatedGridContentHeight（真正驱动 contentHeight/canvas 高度的
        // 动画值），而非即时的 gridContentHeight，否则动画期间两者不等、钳制会失真。
        // 程序化写入的 contentY 不会被 Flickable 自动钳制（Qt 6.8 实测越界值会残留），
        // 故必须显式钳到 [0, maxContentY]。
        gridFlickable.contentY -= (gridTopRow - lastGridTopRow)
            * (cellHeight + cellSpacingY)
        let maxContentY = Math.max(animatedGridContentHeight, gridFlickable.height)
            - gridFlickable.height
        gridFlickable.contentY = Math.max(0,
            Math.min(gridFlickable.contentY, maxContentY))
        lastGridTopRow = gridTopRow
    }
    // 网格内容高度的动画代理：尺寸切换时滚动范围平滑过渡。钳制到网格
    // 可视区高度（而非整窗高度）：内容不足一屏时完全不可滚动。
    property int animatedGridContentHeight: Math.max(gridContentHeight(),
                                                     gridFlickable.height)
    Behavior on animatedGridContentHeight {
        NumberAnimation { duration: 220; easing.type: Easing.OutCubic }
    }

    // 横向 rows>4 的实例由 C++ 标记为隐藏（尺寸夹取不合法、无法安全放进四行）：
    // Repeater 只渲染可见实例，切回纵向后自动恢复显示。
    property var visibleInstanceIds: {
        let version = root.layoutVersion
        let out = []
        let ids = root.instanceIds
        for (let i = 0; i < ids.length; ++i) {
            if (!Panel.widgetManager.instanceHidden(ids[i]))
                out.push(ids[i])
        }
        return out
    }

    // 刷新实例 ID 列表：只有增删实例时才重建模型并重置滚动；
    // 尺寸切换只更新位置/尺寸映射，避免 Repeater 重建导致动画丢失。
    function refreshInstanceIds() {
        let ids = Panel.widgetManager.instanceIds()
        let changed = ids.length !== root.instanceIds.length
        if (!changed) {
            for (let i = 0; i < ids.length; ++i) {
                if (ids[i] !== root.instanceIds[i]) {
                    changed = true
                    break
                }
            }
        }
        if (changed) {
            root.instanceIds = ids
            gridFlickable.contentY = 0
            gridFlickable.contentX = 0
        }
        root.updateGridPositions()
    }

    // 从 C++ 读取全部实例位置并刷新映射
    function updateGridPositions() {
        let positions = {}
        for (let i = 0; i < root.instanceIds.length; i++) {
            let id = root.instanceIds[i]
            positions[id] = Qt.point(
                Panel.widgetManager.instanceGridX(id),
                Panel.widgetManager.instanceGridY(id))
        }
        root.gridPositions = positions
        root.layoutVersion++
    }

    // 实例左上角像素坐标；位置映射未就绪时回退到 C++ 直接读取。
    // Y 以占用区顶行为基准归一化（整块占用区贴住画布顶部）
    function cellX(instanceId) {
        let p = root.gridPositions[instanceId]
        return (p ? p.x : Panel.widgetManager.instanceGridX(instanceId)) * (cellWidth + cellSpacing)
    }
    function cellY(instanceId) {
        let p = root.gridPositions[instanceId]
        let gy = p ? p.y : Panel.widgetManager.instanceGridY(instanceId)
        // 横向不做顶行归一化：网格视口就是四行，行 0 贴住视口顶部
        if (root.horizontal)
            return gy * (cellHeight + cellSpacingY)
        return (gy - root.gridTopRow) * (cellHeight + cellSpacingY)
    }

    Connections {
        target: Panel.widgetManager
        function onInstancesChanged() {
            root.refreshInstanceIds()
        }
        function onLayoutChanged() {
            updateGridPositions()
        }
    }

    // 网格参数：纵向固定 4 列、行数不限（纵向滚动）；横向固定 4 行、列数不限
    // （列从左向右排、横向滚动）。方向由 Panel.resolvedPosition 推导（C++ 单一来源）。
    readonly property bool horizontal: Panel.horizontal
    readonly property int horizontalRows: 4
    property int gridColumns: 4
    // 卡片间距：8 → 12，不再紧凑但也不显空旷
    property int cellSpacing: 12
    // 名称条与卡片之间的间隙（上侧）：纵向格距在显示名称时取同一数值，于是
    // "文字到上方卡片"与"文字到下方卡片"的距离严格相等——名称盒上缘距本卡
    // cardLabelGap、下缘距下一行卡片也是 cardLabelGap，文字在盒内垂直居中，
    // 两侧余量相同，故与字号无关地保持对称（不需要测量文字高度）。
    readonly property int cardLabelGap: 2
    // 纵向格距（行距里的空隙）：横向恒用 cellSpacing（列宽与横向对齐不变）；
    // 纵向在**显示名称时**取 cardLabelGap（2，而不是关闭时的 cellSpacing 12），
    // 即把"文字下间距"砍到与上间距相同。关闭名称时等于 cellSpacing，几何与
    // 没有本功能时逐像素一致。
    // 注：纵向格距同时也是多行卡片内部的格距（12→2，每处内距少 10），而格高每行
    // 增加 (cardLabelHeight − 4)，两相抵消后按**卡片高度**算：
    //   差值 = cardLabelHeight × (rows − 1) − 14 × rows + 10
    // 单行卡片恒为 −4（即 cardLabelShrink，与字号无关）；多行卡片在
    // cardLabelHeight = t7.pixelSize + 9 > 14 时为正，即**变高**（如 t7=14 ⇒
    // L=23：2 行 +5px、4 行 +23px）。
    readonly property int cellSpacingY: Panel.showCardNames ? cardLabelGap : cellSpacing
    // 横向列宽必须用常量网格视口（contentWidth=360）推算：横向实际视口宽
    // W−164=216，若按视口算列宽会得到 51，破坏卡片像素尺寸与四行高度公式。
    readonly property int horizontalCellWidth: Math.floor(
        (contentWidth - (gridColumns - 1) * cellSpacing) / gridColumns)
    property int cellWidth: root.horizontal
        ? horizontalCellWidth
        : Math.floor((gridArea.width - (gridColumns - 1) * cellSpacing) / gridColumns)
    // 卡片下方名称条的高度（按主题 t7 字号推导，字体放大时同步增高，不会挤压）；
    // 关闭名称时为 0，格高与卡片几何逐像素等于没有本功能时。
    readonly property int cardLabelHeight: Panel.showCardNames
        ? Math.round(DTK.fontManager.t7.pixelSize + 9) : 0
    // 名称条里由卡片让出的高度上限：其余增量由格高承担（"卡片最多缩小 4 像素"）。
    // 只影响高度，**卡片宽度任何时候都不缩**，故各卡宽度与关闭时完全一致。
    readonly property int cardLabelShrink: 4
    // 关闭名称：格子为正方形，2×2 小组件占 (2*cellWidth + spacing) 见方（旧行为）。
    // 启用名称：格子变为略高的长方形（高 = 宽 + 名称条高 − 4），名称占用格底一条，
    // 卡片因此保持满列宽——宽度视觉谐调、横向对齐不破；名称条每卡只有一条而格高
    // 每行都增，多行卡片随格高相应变高（1×1/4×1 只矮 4px）。
    // 行距/坐标/滚动范围都读 cellHeight，故格高一变即自动跟随，无需改动那些公式。
    property int cellHeight: cellWidth + (Panel.showCardNames
        ? cardLabelHeight - cardLabelShrink : 0)

    // 网格内容总高度：占用区跨度 = 渲染基准顶行 → 最下卡片底行（含），
    // 上/下方的空白格不再计入滚动范围。拖拽中末尾多留一行，保证能把
    // 卡片拖到当前最底行之下落位（canDrop 对行数无上限）。空网格为 0
    // （由 animatedGridContentHeight 钳到可视区高度）。
    function gridContentHeight() {
        let ids = root.instanceIds
        if (ids.length === 0)
            return 0
        let version = root.layoutVersion
        let minY = Infinity
        let maxY = 0
        for (let i = 0; i < ids.length; i++) {
            let p = root.gridPositions[ids[i]]
            let y = p ? p.y : Panel.widgetManager.instanceGridY(ids[i])
            let rows = Panel.widgetManager.instanceRows(ids[i])
            minY = Math.min(minY, y)
            maxY = Math.max(maxY, y + rows)
        }
        // 画布从渲染基准（gridTopRow）起算，而不是从"当前最上卡片"起算：拖拽中
        // 虚影离开顶行后两者会差出一段空洞，按最上卡片算会让渲染位置落到内容
        // 高度之外（底部被裁、预览钳制失真）。非拖拽时两者恒等，行为不变。
        minY = Math.min(minY, root.gridTopRow)
        let bottomRow = maxY + (root.dragging ? 1 : 0)
        return (bottomRow - minY) * (cellHeight + cellSpacingY) - cellSpacingY
    }

    // 横向内容宽度：按占用区最右列（列优先，从 0 起）计算；拖拽中末尾多留
    // 一列，保证能把卡片拖到当前最右列之外落位（与纵向末尾多留一行对称）。
    function gridContentWidth() {
        let ids = root.visibleInstanceIds
        let version = root.layoutVersion
        if (ids.length === 0)
            return 0
        let maxX = 0
        for (let i = 0; i < ids.length; ++i) {
            let p = root.gridPositions[ids[i]]
            let x = p ? p.x : Panel.widgetManager.instanceGridX(ids[i])
            let cols = Panel.widgetManager.instanceCols(ids[i])
            maxX = Math.max(maxX, x + cols)
        }
        return maxX * (cellWidth + cellSpacing) - cellSpacing
            + (root.dragging ? cellWidth + cellSpacing : 0)
    }

    // ===== 拖放状态 =====
    property bool dragging: false
    property string dragInstanceId: ""
    property int dragCols: 1
    property int dragRows: 1
    property int dragTargetX: -1
    property int dragTargetY: -1
    property bool dragTargetValid: false
    // 上一次参与避让计算的格子：只有跨格时才重算布局，
    // 避免鼠标逐像素移动时反复重启多张卡片的位移动画造成卡顿。
    property int lastDragTargetX: -1
    property int lastDragTargetY: -1
    // 拖拽开始时的已提交布局快照：取消/失败时回弹用
    property var committedPositions: ({})
    // 长按时指针相对组件左上角的像素偏移：目标格 = 指针格 − 该偏移，
    // 保证宽/高较大的组件无论抓取哪个位置都能把左上角对准目标格
    property int dragGrabOffsetX: 0
    property int dragGrabOffsetY: 0
    // 拖拽期间指针的网格画布坐标：边缘自动滚动改变 contentX 后，指针的物理
    // 位置不变，但画布坐标要跟着平移，用它重算吸附格与预览位置。
    property real dragPointerX: 0
    property real dragPointerY: 0
    // 横向拖拽边缘自动滚动方向（+1 向右、−1 向左、0 停止）。由定时器以帧为
    // 节拍驱动，指针停在边缘不动也能持续滚动；只依赖鼠标移动事件时，指针一
    // 静止滚动就停，216px 视口外的列永远拖不到。
    property int dragAutoScrollDirection: 0
    readonly property int dragAutoScrollMargin: 40
    readonly property int dragAutoScrollStep: 8
    Timer {
        id: dragAutoScrollTimer
        interval: 16
        repeat: true
        running: false
        onTriggered: root.autoScrollTick()
    }
    onDraggingChanged: {
        // 任何路径结束拖拽（endDrag、方向切换、面板收起）都必须停住滚动
        if (!root.dragging) {
            dragAutoScrollTimer.stop()
            root.dragAutoScrollDirection = 0
        }
    }

    // 把 C++ previewMove 返回的避让布局写入位置映射
    function applyPreviewLayout(layout) {
        if (!layout || layout.length === 0)
            return
        let positions = {}
        for (let i = 0; i < layout.length; i++) {
            let item = layout[i]
            positions[item.instanceId] = Qt.point(item.gridX, item.gridY)
        }
        // 虚影落点：previewMove 的 computeAvoidance 把拖拽源固定在原位（fixedId），
        // 这里把它覆写为吸附后的目标格——原位的半透明虚影跟着目标格逐格移动，
        // 松手前即可看到"会落在哪"。覆写值与 moveInstance 提交后的坐标逐格一致
        // （两侧都基于同一次 computeAvoidance + 目标格），故落位无二次位移；
        // 目标无效时 updateDrag 整体回退到 committedPositions，虚影随之弹回原位。
        if (root.dragging && root.dragTargetValid)
            positions[root.dragInstanceId] = Qt.point(root.dragTargetX, root.dragTargetY)
        root.gridPositions = positions
        root.layoutVersion++
    }

    // 长按组件开始拖拽：host 为网格实例容器，指针坐标已换算到 gridCanvas
    function startDrag(host, pointerX, pointerY) {
        if (root.dragging)
            return
        // 顶行基准在拖拽全程冻结（此时 gridPositions 仍是已提交布局）
        root.frozenGridTopRow = root.gridTopRow
        root.topRowFrozen = true
        root.dragging = true
        root.dragInstanceId = host.instanceId
        root.dragCols = Panel.widgetManager.instanceCols(host.instanceId)
        root.dragRows = Panel.widgetManager.instanceRows(host.instanceId)
        root.dragGrabOffsetX = pointerX - host.x
        root.dragGrabOffsetY = pointerY - host.y
        // 快照拖拽前的已提交布局，供取消/失败时动画回弹
        root.committedPositions = {}
        for (let key in root.gridPositions)
            root.committedPositions[key] = root.gridPositions[key]
        gridFlickable.interactive = false
        dragPreviewImage.source = ""
        // 先按指针瞬移到位、再显示、再恢复平滑跟随：Behavior 若在本次拖拽的
        // 首个位置赋值时生效，预览会从上一次拖拽的停留点（面板首次拖拽为 0,0）
        // 补间飞向指针，方向随历史变化——即"莫名从四个方向飞入"。
        dragPreview.snapToPointer = true
        root.updateDrag(pointerX, pointerY)
        dragPreview.visible = true
        dragPreview.snapToPointer = false
        // 抓取组件快照作为拖放预览（失败则仅显示占位框）
        host.grabToImage(function(result) {
            if (result && result.url.toString().length > 0)
                dragPreviewImage.source = result.url
        }, Qt.size(host.width, host.height))
    }

    // 按指针吸附到网格并更新预览
    function updateDrag(pointerX, pointerY) {
        if (!root.dragging)
            return
        root.dragPointerX = pointerX
        root.dragPointerY = pointerY
        // 目标格 = 组件左上角格：指针格扣除抓取偏移后钳制到网格可容纳范围。
        // 钳制保证宽 4 高 2 等大组件抓取任意位置都能自由放置（含最顶行）。
        // 指针坐标是画布空间：画布行 + 占用区顶行 = 网格行（画布顶部即
        // 最上卡片顶行，见 gridTopRow）。
        let targetX
        let targetY
        if (root.horizontal) {
            // 横向：列无限（横向滚动），行固定四行
            targetX = Math.max(0, Math.floor(
                (pointerX - root.dragGrabOffsetX) / (cellWidth + cellSpacing)))
            targetY = Math.max(0, Math.min(
                Math.floor((pointerY - root.dragGrabOffsetY) / (cellHeight + cellSpacingY)),
                root.horizontalRows - root.dragRows))
        } else {
            targetX = Math.floor((pointerX - root.dragGrabOffsetX) / (cellWidth + cellSpacing))
            targetY = Math.max(0, Math.floor((pointerY - root.dragGrabOffsetY)
                / (cellHeight + cellSpacingY))) + root.gridTopRow
            targetX = Math.max(0, Math.min(targetX, gridColumns - root.dragCols))
        }
        root.dragTargetX = targetX
        root.dragTargetY = targetY
        root.dragTargetValid = Panel.widgetManager.canDrop(root.dragInstanceId, targetX, targetY)
        let targetChanged = root.dragTargetX !== root.lastDragTargetX
            || root.dragTargetY !== root.lastDragTargetY
        root.lastDragTargetX = root.dragTargetX
        root.lastDragTargetY = root.dragTargetY
        // 预览跟随原始指针连续移动（仅做网格边界钳制），
        // 最终停放仍由 dragTargetX/Y 吸附格决定。
        let previewWidth = root.dragCols * cellWidth
            + (root.dragCols - 1) * cellSpacing
        let previewHeight = root.dragRows * cellHeight
            + (root.dragRows - 1) * cellSpacingY
        dragPreview.x = Math.max(0,
            Math.min(pointerX - root.dragGrabOffsetX,
                     Math.max(0, gridCanvas.width - previewWidth)))
        // 纵向可达范围用「目标内容高度」而非 gridCanvas.height：后者绑的是
        // 220ms 动画中的 animatedGridContentHeight，虚影下移时上限会滞后一个动画周期。
        if (root.horizontal) {
            // 横向预览只在四行条内活动：上限与 canDrop 的 (horizontalRows - dragRows)
            // 对齐，避免用纵向 gridContentHeight 算出界外位置。
            dragPreview.y = Math.max(0,
                Math.min(pointerY - root.dragGrabOffsetY,
                         (root.horizontalRows - root.dragRows) * (cellHeight + cellSpacingY)))
        } else {
            dragPreview.y = Math.max(0,
                Math.min(pointerY - root.dragGrabOffsetY,
                         Math.max(0, Math.max(root.gridContentHeight(), gridFlickable.height)
                                  - previewHeight)))
        }
        root.updateDragAutoScroll(pointerX)
        if (root.dragTargetValid && targetChanged) {
            // 实时避让：目标格被占用时，被占组件立即动画让位（双向联动）
            let layout = Panel.widgetManager.previewMove(
                root.dragInstanceId, root.dragTargetX, root.dragTargetY)
            if (layout && layout.length > 0) {
                root.applyPreviewLayout(layout)
            } else {
                root.gridPositions = root.committedPositions
                root.layoutVersion++
            }
        } else if (!root.dragTargetValid && targetChanged) {
            // 越界：回弹到拖拽前布局
            root.gridPositions = root.committedPositions
            root.layoutVersion++
        }
    }

    // 横向拖拽到视口左右边缘时自动横向滚动：与纵向的滚轮/拖动滚动体验一致，
    // 否则 216px 视口外的列无法拖达。指针坐标为网格画布坐标。
    // 真正的滚动由 dragAutoScrollTimer 以帧为节拍执行（指针静止也持续滚），
    // 本函数只决定方向并启动/停止定时器。
    function updateDragAutoScroll(pointerX) {
        if (!root.horizontal) {
            dragAutoScrollTimer.stop()
            root.dragAutoScrollDirection = 0
            return
        }
        const maxContentX = Math.max(0, gridCanvas.width - gridFlickable.width)
        let viewLeft = gridFlickable.contentX
        let viewRight = viewLeft + gridFlickable.width
        let direction = 0
        if (pointerX > viewRight - dragAutoScrollMargin && viewLeft < maxContentX)
            direction = 1
        else if (pointerX < viewLeft + dragAutoScrollMargin && viewLeft > 0)
            direction = -1
        root.dragAutoScrollDirection = direction
        if (direction !== 0)
            dragAutoScrollTimer.restart()
        else
            dragAutoScrollTimer.stop()
    }

    // 定时器节拍：滚动一帧的量，并把指针画布坐标按滚动增量平移，
    // 使吸附目标/预览仍与物理指针一致（否则滚过之后目标格会滞后）。
    function autoScrollTick() {
        if (!root.dragging || !root.horizontal || root.dragAutoScrollDirection === 0) {
            dragAutoScrollTimer.stop()
            return
        }
        const maxContentX = Math.max(0, gridCanvas.width - gridFlickable.width)
        const before = gridFlickable.contentX
        const next = Math.max(0,
            Math.min(before + root.dragAutoScrollDirection * root.dragAutoScrollStep,
                     maxContentX))
        if (next === before) {
            dragAutoScrollTimer.stop()
            return
        }
        gridFlickable.contentX = next
        root.updateDrag(root.dragPointerX + (next - before), root.dragPointerY)
    }

    // 结束拖拽：目标合法则提交 moveInstance；失败/取消则恢复拖拽前布局（动画回弹）
    function endDrag() {
        if (!root.dragging)
            return
        root.dragging = false
        gridFlickable.interactive = true
        dragPreview.visible = false
        dragPreviewImage.source = ""
        let committed = root.dragTargetValid
            && Panel.widgetManager.moveInstance(root.dragInstanceId, root.dragTargetX, root.dragTargetY)
        if (!committed) {
            root.gridPositions = root.committedPositions
            root.layoutVersion++
        }
        root.dragInstanceId = ""
        root.dragTargetX = -1
        root.dragTargetY = -1
        root.dragTargetValid = false
        root.lastDragTargetX = -1
        root.lastDragTargetY = -1
        root.dragGrabOffsetX = 0
        root.dragGrabOffsetY = 0
        dragPreview.snapToPointer = false
        // 顶行冻结最后释放：此刻 gridPositions 已是提交或回滚后的最终布局
        // （moveInstance 的 layoutChanged 同步写回），只产生一次顶行变化，
        // 与改动前的落位时机一致；取消/回滚时冻结值就是已提交布局的顶行，
        // 释放不触发视口补偿。
        root.topRowFrozen = false
    }

    // 自动整理：压实布局并回到顶部（整理按钮与右键菜单共用）
    function autoArrangeNow() {
        Panel.widgetManager.autoArrangeAll()
        gridFlickable.contentX = 0
        gridFlickable.contentY = 0
    }

    // 最近一次鼠标右键在主窗口坐标系中的 X/Y；-1 表示没有鼠标来源（如托盘 D-Bus）。
    property int lastPopupMouseX: -1
    property int lastPopupMouseY: -1

    // 面板在屏幕上的预期几何：按锚点与边距推算（Wayland 下 QWindow::position()
    // 恒为 (0,0)，不能作为全局坐标来源）。与 DLayerShellWindow 的 anchors/
    // margins 用同一套数值，故与合成器实际摆放一致。
    readonly property int panelScreenLeft: {
        if (!root.screen)
            return 0
        if (root.anchorRight)
            return Math.round(root.screen.virtualX + root.screen.width - root.width
                              - DLayerShellWindow.rightMargin)
        return Math.round(root.screen.virtualX + DLayerShellWindow.leftMargin)
    }
    readonly property int panelScreenTop: {
        if (!root.screen)
            return 0
        if (root.anchorBottom)
            return Math.round(root.screen.virtualY + root.screen.height - root.height
                              - DLayerShellWindow.bottomMargin)
        return Math.round(root.screen.virtualY + DLayerShellWindow.topMargin)
    }

    // 打开前统一摆放弹窗：C++ 纯函数 PanelGeometry::placePopup 负责
    // 优先面板外侧 → 面板内侧 → 按屏幕可用几何双轴夹取（允许覆盖面板，
    // 绝不越出屏幕；720p 下 520 高的添加面板在上下边缘也能完整显示）。
    function positionPopup(target, mouseY, mouseX) {
        const rect = Panel.popupGeometry(target.width, target.height,
                                         mouseX === undefined ? -1 : mouseX,
                                         mouseY === undefined ? -1 : mouseY,
                                         root.panelScreenLeft, root.panelScreenTop)
        target.popupX = Math.round(rect.x - root.panelScreenLeft)
        target.popupY = Math.round(rect.y - root.panelScreenTop)
    }

    // 菜单（Qt Quick Menu）打开后按屏幕可用几何夹取：菜单尺寸只有打开后
    // 才可知，故 popup() 之后再校正。坐标相对面板内容区，换算成屏幕坐标判断。
    function clampMenu(menu) {
        if (!menu.visible || !root.screen)
            return
        const avail = Panel.screenAvailableGeometry()
        const gx = root.panelScreenLeft + menu.x
        const gy = root.panelScreenTop + menu.y
        const maxX = Math.max(avail.x, avail.x + avail.width - menu.width)
        const maxY = Math.max(avail.y, avail.y + avail.height - menu.height)
        const cx = Math.max(avail.x, Math.min(gx, maxX))
        const cy = Math.max(avail.y, Math.min(gy, maxY))
        menu.x += cx - gx
        menu.y += cy - gy
    }

    // 右键入口统一映射：把来源区域（纵向标题栏/底栏/网格空白、横向左右轨空白）
    // 内的 (mouseX, mouseY) 换算到面板内容坐标系，记录点击位置后打开面板菜单。
    // 5 个右键区域共用本函数，坐标口径只需要在这里维护。
    function openContextMenuAt(item, mouseX, mouseY) {
        const p = item.mapToItem(root.contentItem, mouseX, mouseY)
        root.lastPopupMouseX = p.x
        root.lastPopupMouseY = p.y
        root.openContextMenu()
    }

    // 面板空白/标题/底栏右键菜单：打开后统一夹取，任何方向都不出屏
    function openContextMenu() {
        contextMenu.popup()
        Qt.callLater(function () { root.clampMenu(contextMenu) })
    }

    // 收起本面板全部二级弹窗与菜单：任一避让（MMV / 外部面板）开始时调用。
    // 四类 PanelPopup 挂在独立的辅助顶层窗口（Panel.popupWindow）上，不随主
    // 窗口隐藏，留着会被 MMV 当普通窗口收录成缩略图、或与外部面板叠合；
    // 窗口内 Menu 一并 close 防止恢复后残开。
    function closeAllPopups() {
        addPopup.close()
        settingsDialog.close()
        aboutDialog.close()
        widgetSettingsDialog.close()
        appPickerDialog.close()
        contextMenu.close()
        widgetContextMenu.close()
    }

    // 弹出面板互斥：添加/设置/关于同时只允许打开一个。
    // 打开目标前先关闭另外两个；目标已打开则关闭（切换语义）
    function openPanelPopup(target, mouseY, mouseX) {
        if (target === addPopup) {
            settingsDialog.close()
            aboutDialog.close()
            widgetSettingsDialog.close()
        } else if (target === settingsDialog) {
            addPopup.close()
            aboutDialog.close()
            widgetSettingsDialog.close()
        } else if (target === aboutDialog) {
            addPopup.close()
            settingsDialog.close()
            widgetSettingsDialog.close()
        } else if (target === widgetSettingsDialog) {
            addPopup.close()
            settingsDialog.close()
            aboutDialog.close()
        }
        if (target.visible)
            target.close()
        else {
            root.positionPopup(target, mouseY === undefined ? -1 : mouseY,
                               mouseX === undefined ? -1 : mouseX)
            target.open()
        }
    }

    function openWidgetSettings(instanceId) {
        addPopup.close()
        settingsDialog.close()
        aboutDialog.close()
        root.positionPopup(widgetSettingsDialog, root.lastPopupMouseY)
        widgetSettingsDialog.openFor(instanceId)
    }

    function openWidgetMenu(instanceId, mouseY, mouseX) {
        root.lastPopupMouseX = mouseX === undefined ? -1 : mouseX
        root.lastPopupMouseY = mouseY === undefined ? -1 : mouseY
        widgetContextMenu.rebuild(instanceId)
        widgetContextMenu.popup()
        Qt.callLater(function () { root.clampMenu(widgetContextMenu) })
    }

    // 组件 manifest 自定义动作回调：按 instanceId 定位网格委托，取其加载的
    // 组件根对象；根对象未实现 actionTriggered(actionId) 时安全忽略
    function triggerWidgetAction(instanceId, actionId) {
        var idx = root.visibleInstanceIds.indexOf(instanceId)
        if (idx < 0)
            return
        var host = gridRepeater.itemAt(idx)
        var widget = host ? host.widgetItem : null
        if (widget && typeof widget.actionTriggered === "function")
            widget.actionTriggered(actionId)
    }

    // C++ QVariantList 可能以"类数组对象"到达 QML（Array.isArray 不成立），
    // 回写前统一容错提取（与 applauncher/SettingsRow 同一规则）
    function asAppList(value) {
        if (value === undefined || value === null)
            return []
        if (Array.isArray(value))
            return value
        if (typeof value === "object") {
            var out = []
            if (typeof value.length === "number") {
                for (var i = 0; i < value.length; ++i)
                    out.push(value[i])
                return out
            }
            for (var k in value)
                out.push(value[k])
            return out
        }
        return []
    }

    // 打开"选择程序"三级面板（卡片内"+"或启动器行触发，index=-1 表示追加）
    function openAppPickerFor(instanceId, index) {
        addPopup.close()
        settingsDialog.close()
        aboutDialog.close()
        widgetSettingsDialog.close()

        var cfg = Panel.widgetManager.instanceConfig(instanceId)
        var list = root.asAppList(cfg ? cfg.launchers : undefined)
        var current = (index >= 0 && index < list.length) ? [String(list[index])] : []
        var maxSelect = 1
        if (index < 0) {
            // 追加空位（卡片内"+"）：多选上限 = 剩余空位（容量 - 已配置，≤ 16 上限）
            var cols = Panel.widgetManager.instanceCols(instanceId)
            var rows = Panel.widgetManager.instanceRows(instanceId)
            var capacity = Math.max(1, cols * rows)
            maxSelect = Math.max(1, Math.min(capacity - list.length,
                                             16 - list.length))
        }
        root.positionPopup(appPickerDialog, -1)
        appPickerDialog.openFor(instanceId, index, current, maxSelect, list.slice())
    }

    // 二级面板确认后的回写：替换槽位取首项；追加模式逐项加入（防重复、上限 16）
    function applyAppPick(instanceId, index, desktopIdList) {
        if (Panel.widgetManager.instanceIds().indexOf(instanceId) < 0)
            return
        if (!Array.isArray(desktopIdList) || desktopIdList.length === 0)
            return
        var cfg = Panel.widgetManager.instanceConfig(instanceId)
        var list = root.asAppList(cfg ? cfg.launchers : undefined).slice()
        if (index >= 0 && index < list.length) {
            list[index] = String(desktopIdList[0])
        } else {
            var capCols = Panel.widgetManager.instanceCols(instanceId)
            var capRows = Panel.widgetManager.instanceRows(instanceId)
            var listCap = Math.max(1, capCols * capRows)   // 继承当前卡片容量
            for (var j = 0; j < desktopIdList.length; ++j) {
                var id = String(desktopIdList[j])
                if (id.length === 0 || list.indexOf(id) >= 0)
                    continue
                if (list.length >= listCap)
                    break
                list.push(id)
            }
        }
        Panel.widgetManager.saveInstanceConfig(instanceId, { "launchers": list })
    }

    // ===== 窗口基础配置（与通知中心一致的尺寸与样式） =====

    // 与通知中心一致的尺寸：内容宽 360 + 左右各 10 padding
    property int contentPadding: 10
    property int contentWidth: 360

    // ===== 通透模式 =====
    // 三档（Panel.immersionMode，DConfig 持久化）："off" 不启用（默认，行为与旧版一致）、
    // "auto" 自动、"always" 始终。通透激活时隐藏 chrome 区（纵向为标题栏与底部按钮行，
    // 横向为左右两侧轨道），卡片内容区扩展占用释放出的空间。
    // 以下尺寸常量与下方对应 chrome 元素的实际尺寸一致（header/leftRail/rightRail/
    // arrangeButton/addButton 直接引用它们），改尺寸只需改这里；它们同时用于热区判定
    // 与 gridArea 边距插值。
    readonly property int immersionHeaderHeight: 40
    readonly property int immersionFooterHeight: 32
    readonly property int immersionLeftRailWidth: 40
    readonly property int immersionRightRailWidth: 88
    readonly property int immersionGap: 8
    // 自动模式：指针离开热区后进入通透的延时（ms）；点击「<」兜底按钮后临时展开的
    // 保持时间（ms，悬停事件失效时也能手动展开一段时间）
    readonly property int immersionLeaveDelay: 800
    readonly property int immersionManualHoldDuration: 3000
    // 当前模式与自动模式的运行时状态（不持久化，模式切换/面板隐藏时复位）
    readonly property string immersionMode: Panel.immersionMode
    property bool autoImmersed: false
    property bool immersionManualHold: false
    // 指针当前是否位于约定热区内（由 updateHotZoneHeld 主动写入）
    property bool hotZoneHeld: false
    // resetImmersionState 已调度热区延迟重算（用于合并同一轮事件内的多次 reset）
    property bool immersionResetPending: false
    readonly property bool immersionActive: root.immersionMode === "always"
        || (root.immersionMode === "auto" && root.autoImmersed)
    // 任一二级弹窗/菜单打开：期间不切换通透，避免弹窗定位与面板几何中途变化
    readonly property bool panelPopupOpen: settingsDialog.visible || addPopup.visible
        || aboutDialog.visible || widgetSettingsDialog.visible || appPickerDialog.visible
        || contextMenu.visible || widgetContextMenu.visible
    // 拖拽或弹窗期间冻结自动切换（不改状态，仅停止定时器）
    readonly property bool immersionSuspended: root.dragging || root.panelPopupOpen
    // 过渡进度：0=完整 chrome，1=完全通透。仅自动模式用弹簧动画（弹簧 3.0、阻尼 2.4、
    // 质量 1.0，实测单调阻尼趋近、无回弹，约 1s 达 95%）；off/always 不做补间、直接瞬切。
    property real immersionProgress: root.immersionActive ? 1 : 0
    Behavior on immersionProgress {
        enabled: root.immersionMode === "auto"
        SpringAnimation {
            spring: 3.0
            damping: 2.4
            mass: 1.0
            epsilon: 0.001
        }
    }
    // 供几何/透明度使用的钳制值（弹簧过冲不越界，避免边距为负或控件反向溢出）
    readonly property real immersionAmount: Math.max(0, Math.min(1, root.immersionProgress))

    // 热区判定：指针在面板内且位于约定 chrome 区（纵向：顶部标题栏带或底部按钮带；
    // 横向：左侧轨道带或右侧轨道带）时为真。兜底「<」按钮自身不算热区——否则在
    // 按钮上悬停/点击会立即恢复 chrome，按钮形同虚设。
    function updateHotZoneHeld() {
        if (!panelHover.hovered) {
            root.hotZoneHeld = false
            return
        }
        const p = panelHover.point.position
        if (backupButton.visible
                && p.x >= backupButton.x - 2
                && p.x <= backupButton.x + backupButton.width + 2
                && p.y >= backupButton.y - 2
                && p.y <= backupButton.y + backupButton.height + 2) {
            root.hotZoneHeld = false
            return
        }
        if (root.horizontal) {
            root.hotZoneHeld = p.x <= root.immersionLeftRailWidth + root.immersionGap
                || p.x >= view.width - (root.immersionRightRailWidth + root.immersionGap)
        } else {
            root.hotZoneHeld = p.y <= root.immersionHeaderHeight + root.immersionGap
                || p.y >= view.height - (root.immersionFooterHeight + root.immersionGap)
        }
    }

    // 按当前状态重排自动模式：不在自动模式/面板隐藏 → 停止计时；已通透 → 停止计时；
    // 热区内/手动保持/被拖拽弹窗冻结 → 停止计时；否则开始/继续"离开热区"倒计时。
    function refreshAutoImmersion() {
        if (root.immersionMode !== "auto" || !root.visible) {
            immersionLeaveTimer.stop()
            return
        }
        if (root.autoImmersed) {
            immersionLeaveTimer.stop()
            return
        }
        if (root.hotZoneHeld || root.immersionManualHold || root.immersionSuspended) {
            immersionLeaveTimer.stop()
            return
        }
        immersionLeaveTimer.restart()
    }

    // 指针位于热区时的即时处理：退出通透、消耗手动保持并停止计时。仅在未冻结
    // （!immersionSuspended）时调用；冻结期间只记录 hotZoneHeld，解冻后再统一评估。
    function consumeHotZoneHeld() {
        if (!root.hotZoneHeld)
            return
        root.autoImmersed = false
        root.immersionManualHold = false
        immersionLeaveTimer.stop()
        immersionManualHoldTimer.stop()
    }

    // 模式切换/面板隐藏/方向切换时只清理运行时自动状态，避免残留（如隐藏后再显示
    // 仍停在通透态、或旧方向的热区结果影响新方向）。热区不在此处同步评估：方向切换
    // 时 root.horizontal 已更新，但 view 的 width/height 绑定及布局可能要到本轮事件
    // 处理结束才生效，同步判定会用到旧方向几何。改为 Qt.callLater 延迟到布局稳定后
    // 按当前指针重算热区并 refresh——指针仍在热区内则保持展开，不在热区才启动离开
    // 倒计时；同一轮事件内的多次 reset 只调度一次。
    function resetImmersionState() {
        immersionLeaveTimer.stop()
        immersionManualHoldTimer.stop()
        root.autoImmersed = false
        root.immersionManualHold = false
        // 先置 pending 再清 hotZoneHeld，使 onHotZoneHeldChanged 忽略这次清空
        // （不按旧几何提前启动离开计时），待延迟重算得到新方向下的真实热区结果
        if (root.immersionResetPending) {
            root.hotZoneHeld = false
            return
        }
        root.immersionResetPending = true
        root.hotZoneHeld = false
        Qt.callLater(function () {
            root.immersionResetPending = false
            root.updateHotZoneHeld()
            root.refreshAutoImmersion()
        })
    }

    // 点击「<」兜底按钮：仅在自动模式已通透且未冻结时临时取消通透。热区悬停正常时，
    // 按钮隐藏后指针落入顶部/左侧热区，chrome 保持展开；若悬停事件失效，manualHold
    // 让面板保持展开 immersionManualHoldDuration 后再按离开热区重新计时。
    function cancelImmersionTemporarily() {
        if (root.immersionMode !== "auto" || !root.autoImmersed || root.immersionSuspended)
            return
        root.autoImmersed = false
        root.immersionManualHold = true
        immersionManualHoldTimer.restart()
        // autoImmersed 变化后 backupButton 才隐藏：立即重算一次热区，并延后到
        // visible 绑定更新后再算一次，避免仍把原按钮矩形当作热区外
        root.updateHotZoneHeld()
        root.refreshAutoImmersion()
        Qt.callLater(function () {
            root.updateHotZoneHeld()
            root.refreshAutoImmersion()
        })
    }

    onImmersionModeChanged: root.resetImmersionState()
    onImmersionSuspendedChanged: {
        if (root.immersionSuspended) {
            // 冻结期间只停计时，不改 autoImmersed/manualHold
            immersionLeaveTimer.stop()
            immersionManualHoldTimer.stop()
            root.refreshAutoImmersion()
            return
        }
        // 解冻：先按当前指针重算热区；指针在热区则此时退出通透并消耗手动保持，
        // 再按剩余状态恢复计时（未被消耗的手动保持重新计时）
        root.updateHotZoneHeld()
        root.consumeHotZoneHeld()
        if (root.immersionManualHold)
            immersionManualHoldTimer.restart()
        root.refreshAutoImmersion()
    }
    onHorizontalChanged: root.resetImmersionState()
    onHotZoneHeldChanged: {
        // 冻结期间只记录 hotZoneHeld（指针位置变化不改运行时状态），解冻时在
        // onImmersionSuspendedChanged 中按最新热区统一处理；reset 等待布局稳定后
        // 统一重算期间同样不响应（reset 主动清空 hotZoneHeld 不代表指针已离开热区）
        if (root.immersionSuspended || root.immersionResetPending)
            return
        // 指针在热区：立即退出通透并消耗手动保持；不在热区则刷新离开计时
        root.consumeHotZoneHeld()
        root.refreshAutoImmersion()
    }

    // 离开热区倒计时：到期仍满足条件（自动模式、可见、不在热区、无手动保持、未冻结）
    // 才进入通透
    Timer {
        id: immersionLeaveTimer
        interval: root.immersionLeaveDelay
        repeat: false
        onTriggered: {
            if (root.immersionMode !== "auto" || !root.visible)
                return
            if (root.hotZoneHeld || root.immersionManualHold || root.immersionSuspended)
                return
            root.autoImmersed = true
        }
    }
    // 「<」按钮点击后的临时展开保持计时（冻结时停止；解冻时若仍保持则重新计时）
    Timer {
        id: immersionManualHoldTimer
        interval: root.immersionManualHoldDuration
        repeat: false
        onTriggered: {
            root.immersionManualHold = false
            // 保持结束：按当前指针重算热区（指针可能仍停在原按钮位置的热区内），
            // 仅当确实不在热区时 refresh 才启动离开计时
            root.updateHotZoneHeld()
            root.refreshAutoImmersion()
        }
    }

    // 边距绑定必须声明在 visible 之前：组件完成阶段按声明顺序求值绑定，
    // 先求值边距（初值即 contentPadding，见 DockMarginHelper）再求值 visible，
    // 保证窗口首次映射时 DLayerShellWindow 边距已非 0——否则 X11 模拟层以 0 边距
    // 计算几何、Wayland 首帧提交 0 边距状态，面板首次打开被拉满全高（上下边距为 0）。
    // 四边边距：只在**被锚定的边**上取对应的 dock 间距（未锚定的边为 0）。
    // 纵向左右面板沿用旧行为（上下两边都锚定、取 dock 顶/底间距）；
    // 横向上下条只锚定一条水平边，另一条不参与几何，避免面板被拉满全高。
    DLayerShellWindow.topMargin: root.horizontal
        ? (root.anchorTop ? dockMargin.topMargin : 0) : dockMargin.topMargin
    DLayerShellWindow.rightMargin: root.horizontal
        ? dockMargin.rightMargin
        : (root.anchorRight ? dockMargin.rightMargin : 0)
    DLayerShellWindow.bottomMargin: root.horizontal
        ? (root.anchorBottom ? dockMargin.bottomMargin : 0) : dockMargin.bottomMargin
    DLayerShellWindow.leftMargin: root.horizontal
        ? dockMargin.leftMargin
        : (root.anchorLeft ? dockMargin.leftMargin : 0)

    // 显示 = 用户显隐状态 且 位置已就绪 且 未处于任何避让态。位置就绪门只对
    // auto 生效（显式位置恒真）：拿到 dock 位置或 3 秒超时前不显示，避免启动
    // 早期按上次解析结果先画一帧再跳到真实边。MMV/外部面板避让期间 Panel.visible
    // 不变（DConfig/托盘高亮不动），退出信号置对应 avoided=false 后自动回归。
    visible: Panel.visible && Panel.positionReady && !Panel.multitaskAvoided && !Panel.panelAvoided
    // flags 刻意不含 Qt.FramelessWindowHint：Qt 对带 Frameless 的窗口写 _MOTIF_WM_HINTS 时
    // 不设置 MWM_HINTS_FUNCTIONS 位（functions 恒为 MWM_FUNC_ALL），kwin 据此判定窗口
    // 可最大化（isMaximizable()=true），首次映射高度达到工作区时被垂直最大化（y=0、
    // 上下边距为 0）并被钉住。改加 Min/Close 按钮 hint（不含 Maximize）后 Qt 会写出
    // functions=MOVE|RESIZE|MINIMIZE|CLOSE（含 FUNCTIONS 位、无 MAXIMIZE），kwin 判定
    // 不可最大化，从根源杜绝拉伸。无边框外观由 DWindow（_DEEPIN_SCISSOR_WINDOW）与
    // kwin 对 Notification/Dock 类型窗口不装饰保证，与通知中心（flags: Qt.Tool）一致。
    flags: Qt.Tool | Qt.WindowMinimizeButtonHint | Qt.WindowCloseButtonHint
    // X11 下 dde-shell 的 LayerShellEmulation 在 LayerButtom 分支会用 setFlags() 整体替换窗口 flags
    // （清掉 Qt.Tool/Qt.FramelessWindowHint），且窗口重建后窗口类型属性丢失，都会让面板回落为
    // 普通窗口被 kwin 装饰出标题栏与窗口按钮。主兜底在 C++ 端（WidgetToolbarPanel 的事件过滤器
    // 与 layerChanged 监听，覆盖窗口重建/显示/曝光时机），这里再按 layer/visible 变化与初始化
    // 时恢复一次作为辅助，置底时保留 WindowStaysOnBottomHint，收起/展开后同样兜底。
    // 注：QWindow::flags 无 NOTIFY 信号，onFlagsChanged 不会被调用，
    // 因此用 layer 变化、visible 变化与 Component.onCompleted 三个触发点恢复 flags。
    property bool layerIsBottom: DLayerShellWindow.layer === DLayerShellWindow.LayerButtom
    onLayerIsBottomChanged: {
        if (Qt.platform.pluginName === "xcb") {
            applyLayerFlags()
        }
    }
    onVisibleChanged: {
        if (visible) {
            applyLayerFlags()
            // 每次显示都重新取得 dock 对象并重启**有界**取对象轮询：dock 代理
            // 异步就绪可能晚于窗口创建，DS.applet() 返回值又不可跟踪。边距数值
            // 本身已由 DockMarginHelper 里的绑定跟踪，无需靠轮询维持。
            dockMargin.restart()
            // 通透：重新显示时按当前指针位置与模式重建自动状态（隐藏期间已复位）
            root.updateHotZoneHeld()
            root.refreshAutoImmersion()
        } else {
            // 隐藏时复位自动通透状态，避免下次打开还停在通透态
            root.resetImmersionState()
        }
    }
    Component.onCompleted: {
        if (Qt.platform.pluginName === "xcb") {
            applyLayerFlags()
        }
        updateGridPositions()
        dockMargin.restart()
        root.updateHotZoneHeld()
        root.refreshAutoImmersion()
    }
    function applyLayerFlags() {
        // X11 下用 flags 直接表达层级：置顶 = WindowStaysOnTopHint（_NET_WM_STATE_ABOVE，
        // kwin 置顶），置底 = WindowStaysOnBottomHint（可被普通窗口覆盖）。
        // 不依赖 X11 LayerShellEmulation 的 layer→窗口类型映射：该映射只在 layerChanged
        // 信号时应用，窗口 hide/show 重建原生窗口后不会重新执行（QWindow 对象不变时
        // DLayerShellWindow 与模拟器都不会重建），导致窗口类型/层级丢失。
        // 注意：setFlags 会触发 QXcbWindow 按 flags 重算 _NET_WM_WINDOW_TYPE
        // （Qt.Tool → UTILITY + NORMAL），覆盖模拟层设置的 Notification/Dock 类型，
        // kwin 会把面板当普通窗口垂直最大化（首次打开上下边距为 0）——窗口类型由
        // C++ WindowGuard::enforceWindowType() 在每次 setFlags 后恢复（置顶
        // =Notification、置底=Dock），本函数只负责 flags。
        // Wayland 下本函数不调用（合成器按 layer 管理），flags 无副作用。
        root.flags = layerIsBottom
            ? Qt.WindowStaysOnBottomHint | Qt.Tool
              | Qt.WindowMinimizeButtonHint | Qt.WindowCloseButtonHint
            : Qt.WindowStaysOnTopHint | Qt.Tool
              | Qt.WindowMinimizeButtonHint | Qt.WindowCloseButtonHint
    }

    // 与任务栏间距：边距是读 dock 属性的绑定（dock 一变即重算），
    // DockMarginHelper 只用有界轮询取得 dock applet 对象；输出属性供本窗口绑定消费
    Components.DockMarginHelper {
        id: dockMargin
        screenRef: root.screen
        contentPadding: root.contentPadding
    }
    // 自动位置的后备来源：dock applet 的 position（DConfig 读不到时使用）。
    // dockPosition 是读 applet Q_PROPERTY 的绑定，任务栏移动即触发 C++ 重解析。
    Binding {
        target: Panel
        property: "dockPositionFallback"
        value: dockMargin.dockPosition
    }
    // 四边锚定关系由 resolvedPosition 推导：top/bottom 为横向四行条
    // （左右两条竖边都锚定、宽度=屏幕宽−左右边距），left/right 为纵向面板
    // （上下两条横边都锚定、宽度固定 380）。纵向高度交给锚点/边距（0=不指定）。
    readonly property bool anchorLeft: root.horizontal || Panel.resolvedPosition === "left"
    readonly property bool anchorRight: root.horizontal || Panel.resolvedPosition === "right"
    readonly property bool anchorTop: root.horizontal
        ? Panel.resolvedPosition === "top" : true
    readonly property bool anchorBottom: root.horizontal
        ? Panel.resolvedPosition === "bottom" : true
    // 横向面板高按公式推导，数值随主题字号（t7）漂移，勿当常量：
    //   行高 = 列宽 + (显示名称 ? round(t7.pixelSize + 9) − 4 : 0)
    //   面板高 = 4×行高 + 3×行距 + 2×contentPadding，行距名称开=2、关=12
    // 以列宽 81、t7=13 为例：名称开 4×99+3×2+20 = 422；名称关 4×81+3×12+20 = 380。
    readonly property int horizontalPanelHeight: horizontalRows * cellHeight
        + (horizontalRows - 1) * cellSpacingY + contentPadding * 2
    width: root.horizontal && root.screen
        ? root.screen.width - DLayerShellWindow.leftMargin - DLayerShellWindow.rightMargin
        : contentWidth + contentPadding * 2
    // 契约 §4.1：纵向不指定 height（由上下锚点/边距决定），只有横向四行条
    // 才显式给高度。用只在 horizontal 生效的 Binding，避免纵向被写成 0 后
    // 覆盖锚点派生高度；RestoreNone 让切回纵向时不再回写旧值。
    Binding {
        target: root
        property: "height"
        when: root.horizontal
        value: root.horizontalPanelHeight
        restoreMode: Binding.RestoreNone
    }
    // 非拉伸轴（横向条的高、纵向面板的宽）必须用 preferred* 显式声明内容尺寸，
    // 不能只靠上面的 width/height 绑定：
    //  - X11 下 dde-shell 的 LayerShellEmulation::onPositionChanged() 在
    //    anchors/margins/geometryHints 任一变化时重算几何并直接 setGeometry；
    //    非拉伸轴取 "preferred* > 0 ? preferred* : window 当前 size"。
    //  - 切换任务栏位置时 anchors 先变、margins/preferred 后变（QML 绑定求值
    //    顺序不保证），过渡 pass 会把非拉伸轴写成全屏公式值（如 1080−86−10=984）；
    //    而 C++ setGeometry 是对 window size 的命令式赋值，QML width/height 绑定
    //    只在依赖属性变化时重新求值、不会因目标被外部写入而重放——于是后续 pass
    //    又把 984 当作"内容尺寸"读回，永久停在错误尺寸（hide/show 也不恢复）。
    //  - 声明 preferred* 后，每次 pass 的非拉伸轴都来自这里声明的内容尺寸，与
    //    window 当前 size 彻底解耦：过渡 pass 写下的中间值会在下一次（anchors/
    //    margins 定型后的）pass 被覆盖为正确值，不需要等 QML 绑定重放。
    // 拉伸轴（横向的宽 = 屏幕宽−左右边距、纵向的高 = 屏幕高−上下边距）由锚点/
    // 边距决定，故传 -1（= 不指定，仍走锚点公式）。Wayland 下 dde-shell 的
    // layer surface 没有 preferred* 消费者，置 -1/正值均无副作用。
    DLayerShellWindow.preferredWidth: root.horizontal
        ? -1 : root.contentWidth + root.contentPadding * 2
    DLayerShellWindow.preferredHeight: root.horizontal
        ? root.horizontalPanelHeight : -1

    // 置顶：Overlay 层（在所有窗口之上）；置底：Buttom 层（可被普通窗口覆盖）
    DLayerShellWindow.layer: Panel.pinned
        ? DLayerShellWindow.LayerOverlay : DLayerShellWindow.LayerButtom
    // 不向合成器声明排除区域：X11 下 exclusionZone 会被 LayerShellEmulation 转成
    // _NET_WM_STRUT_PARTIAL（默认 0 也会生成 0 宽 strut），实测带 strut 的窗口会被
    // kwin 当作工作区保留窗口特殊放置（首次映射被拉伸到全高、上下边距为 0）；
    // Wayland 下 exclusionZone 也会影响其他 layer-shell 窗口；而 dde-desktop 的
    // 桌面图标区域只按 dock 的 frontendWindowRect 计算、不读工作区，故 exclusionZone
    // 对图标避让无效。置底时仅保留 LayerButtom 层语义，不声明排除区域。
    DLayerShellWindow.exclusionZone: Qt.platform.pluginName === "wayland" ? 0 : -1
    DLayerShellWindow.anchors: (root.anchorLeft ? DLayerShellWindow.AnchorLeft : 0)
        | (root.anchorRight ? DLayerShellWindow.AnchorRight : 0)
        | (root.anchorTop ? DLayerShellWindow.AnchorTop : 0)
        | (root.anchorBottom ? DLayerShellWindow.AnchorBottom : 0)
    DLayerShellWindow.keyboardInteractivity: DLayerShellWindow.KeyboardInteractivityOnDemand

    palette: DTK.palette
    ColorSelector.family: Palette.CrystalColor

    DWindow.windowRadius: DTK.platformTheme.windowRadius
    DWindow.enableSystemResize: false
    DWindow.enableSystemMove: false
    DWindow.enabled: true
    color: "transparent"
    DWindow.enableBlurWindow: true
    DWindow.borderColor: DTK.themeType === ApplicationHelper.DarkType
        ? Qt.rgba(0, 0, 0, 0.8) : Qt.rgba(0, 0, 0, 0.06)

    screen: getDockScreen()
    onScreenChanged: {
        root.screen = Qt.binding(function () { return getDockScreen() })
    }

    // 面板不可见时挂起流光共享时钟（引用计数仍保留，重新显示即恢复）。
    // 不加 when：杜绝隐藏期间绑定失效导致值回滚。
    Binding {
        target: Components.ColorUtils
        property: "flowSuspended"
        value: !root.visible
    }

    StyledBehindWindowBlur {
        InsideBoxBorder {
            anchors.fill: parent
            radius: DTK.platformTheme.windowRadius
            color: DTK.themeType === ApplicationHelper.DarkType ?
                Qt.rgba(1, 1, 1, 0.1) :
                Qt.rgba(0, 0, 0, 0.1)
        }
        control: parent
        anchors.fill: parent
        cornerRadius: 0
        blendColor: {
            if (valid) {
                return DStyle.Style.control.selectColor(undefined,
                                                    Qt.rgba(238 / 255.0, 238 / 255.0, 238 / 255.0, blendColorAlpha(0.8)),
                                                    Qt.rgba(20 / 255, 20 / 255, 20 / 255, blendColorAlpha(0.8)))
            }
            return DStyle.Style.control.selectColor(undefined,
                                                DStyle.Style.behindWindowBlur.lightNoBlurColor,
                                                DStyle.Style.behindWindowBlur.darkNoBlurColor)
        }
    }

    Item {
        id: view
        anchors {
            top: parent.top
            topMargin: contentPadding
            left: parent.left
            leftMargin: contentPadding
            right: parent.right
            rightMargin: contentPadding
            bottom: parent.bottom
            bottomMargin: contentPadding
        }

        // 指针悬停追踪（通透模式热区判定）：非侵入式 HoverHandler，不拦截点击/拖拽，
        // blocking 默认 false，与其他 MouseArea/Handler 并存；祖先 Item=view，故
        // point.position 即 view 内坐标。
        HoverHandler {
            id: panelHover
            acceptedDevices: PointerDevice.Mouse
            onHoveredChanged: root.updateHotZoneHeld()
            onPointChanged: root.updateHotZoneHeld()
        }

        // 标题栏空白处右键菜单：只接受右键，z:0 让上方 header RowLayout 正常拦截左键
        // 与 header 是兄弟 Item，独立锚定到同一标题栏区域，避免破坏 gridArea 对 header.bottom 的 anchor
        MouseArea {
            id: headerContextArea
            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
            }
            height: root.immersionHeaderHeight
            z: 0
            // 通透：淡出并在完全通透时隐藏/不可交互（关闭模式 amount 恒 0，行为与旧版一致）
            visible: !root.horizontal && root.immersionAmount < 1
            opacity: 1 - root.immersionAmount
            enabled: !root.immersionActive
            acceptedButtons: Qt.RightButton
            onClicked: function(mouse) {
                root.openContextMenuAt(headerContextArea, mouse.x, mouse.y)
            }
        }

        // 标题栏：标题 + 右上角置顶按钮（与通知中心标题栏同尺寸规范）
        RowLayout {
            id: header
            anchors {
                top: parent.top
                left: parent.left
                right: parent.right
            }
            height: root.immersionHeaderHeight
            z: 1
            visible: !root.horizontal && root.immersionAmount < 1
            opacity: 1 - root.immersionAmount
            enabled: !root.immersionActive
            spacing: 8

            Item {
                Layout.alignment: Qt.AlignLeft
                Layout.leftMargin: 18
                Layout.fillWidth: true
                implicitHeight: titleText.implicitHeight

                Text {
                    id: titleText
                    text: qsTr("Widget Toolbar")
                    font: DTK.fontManager.t4
                    elide: Text.ElideRight
                    color: palette.windowText

                    // 标题截断时悬停显示全文
                    Components.ElideTip { anchors.fill: parent }
                }
            }

            PinButton {
                Layout.alignment: Qt.AlignRight
                pinned: Panel.pinned
                onPinnedChanged: Panel.pinned = pinned
            }
        }

        // ===== 横向（top/bottom）专用 chrome =====
        // 左轨（x=10 宽 40）：Pin 36×36 置顶、标题旋转 -90° 在 Pin 下方；
        // 右轨（x=W−98 宽 88）：整理在上、添加在下，两枚按钮均为竖向形态
        // （height > width）且文字水平不旋转。两者都不挤压网格视口
        // （视口 x=58、宽 W−164），纵向时整体隐藏，header/footer 布局不变。
        Item {
            id: leftRail
            // 通透：横向布局下淡出并在完全通透时隐藏/不可交互
            visible: root.horizontal && root.immersionAmount < 1
            opacity: 1 - root.immersionAmount
            enabled: !root.immersionActive
            anchors {
                left: parent.left
                top: parent.top
                bottom: parent.bottom
            }
            width: root.immersionLeftRailWidth

            // 横向左轨空白处右键菜单（纵向标题栏/底栏的右键区域在横向下整体隐藏，
            // 这里补上同语义入口）：只接受右键，声明在 PinButton/标题之前使栈序
            // 更低，左键、悬停、拖拽、滚轮仍归上方子项；标题 Text 没有鼠标
            // handler，右键会自然落到这里。坐标换算与纵向共用 openContextMenuAt()。
            MouseArea {
                anchors.fill: parent
                z: 0
                acceptedButtons: Qt.RightButton
                onClicked: function(mouse) {
                    root.openContextMenuAt(leftRail, mouse.x, mouse.y)
                }
            }

            PinButton {
                id: horizontalPinButton
                anchors.top: parent.top
                anchors.horizontalCenter: parent.horizontalCenter
                pinned: Panel.pinned
                onPinnedChanged: Panel.pinned = pinned
            }

            Item {
                id: horizontalTitleHolder
                anchors {
                    top: horizontalPinButton.bottom
                    topMargin: 8
                    left: parent.left
                    right: parent.right
                    bottom: parent.bottom
                    bottomMargin: 8
                }

                Text {
                    width: parent.height
                    text: qsTr("Widget Toolbar")
                    font: DTK.fontManager.t4
                    elide: Text.ElideRight
                    color: palette.windowText
                    // 标题旋转决策：保留 -90°。左轨仅 40px 宽，t4 字号的
                    // "Widget Toolbar" 水平排布约需 180px，40px 无法容纳；
                    // 若只删掉 rotation 又不给替代方案，标题会被 elide 截断成
                    // 几个字符反而更不可读。旋转 90° 后可借用整条 rail 的高度
                    // （约 300px+）完整显示，是窄轨下保持可读性的必要手段。
                    rotation: -90
                    anchors.centerIn: parent
                }
            }
        }

        Item {
            id: rightRail
            // 通透：横向布局下淡出并在完全通透时隐藏/不可交互
            visible: root.horizontal && root.immersionAmount < 1
            opacity: 1 - root.immersionAmount
            enabled: !root.immersionActive
            anchors {
                right: parent.right
                top: parent.top
                bottom: parent.bottom
            }
            width: root.immersionRightRailWidth

            // 横向右轨空白处右键菜单：只接受右键，声明在两枚 Button 之前使栈序
            // 更低，按钮的左键点击与悬停不受影响，未被按钮消费的右键（两按钮
            // 之间、按钮外侧留白）落到这里；与纵向共用 openContextMenuAt()。
            MouseArea {
                anchors.fill: parent
                z: 0
                acceptedButtons: Qt.RightButton
                onClicked: function(mouse) {
                    root.openContextMenuAt(rightRail, mouse.x, mouse.y)
                }
            }

            // 横向按钮：32px 高横条，80px 宽在 88px 右轨内水平居中。文字保持水平
            // （不对文字施加 rotation），80px 宽足以完整显示 "Arrange"/"整理"
            // 与 "Add"/"添加"+图标，不会被截断成单字符。
            Button {
                id: horizontalArrangeButton
                anchors {
                    top: parent.top
                    horizontalCenter: parent.horizontalCenter
                }
                width: 80
                height: 32
                text: qsTr("Arrange")
                onClicked: autoArrangeNow()
            }

            Button {
                id: horizontalAddButton
                anchors {
                    bottom: parent.bottom
                    horizontalCenter: parent.horizontalCenter
                }
                width: 80
                height: 32
                icon.name: "add"
                text: qsTr("Add")
                onClicked: {
                    // 与纵向"添加"按钮一致：按按钮中心重定位弹窗
                    var c = horizontalAddButton.mapToItem(root.contentItem,
                                horizontalAddButton.width / 2,
                                horizontalAddButton.height / 2)
                    root.openPanelPopup(addPopup, c.y, c.x)
                }
            }
        }

        // ===== 内容区：纵向 4 列 + 纵向滚动；横向 4 行 + 横向滚动 =====
        Item {
            id: gridArea
            // 通透：内容区始终锚定 parent 四边，边距随 immersionAmount 在"chrome 占位"
            // 与 0 之间插值（amount=0 时与旧几何逐像素一致：纵向顶部 40+8、底部 32+8；
            // 横向左侧 40+8、右侧 88+8）。chrome 隐藏后卡片内容区自然扩展占用其空间，
            // 不再依赖 header/addButton 的可见性；纵向仅高度增长（列宽不变），横向仅
            // 宽度增长（列宽由 horizontalCellWidth 常量决定，卡片尺寸不变）。
            anchors {
                top: parent.top
                topMargin: root.horizontal
                    ? 0
                    : (root.immersionHeaderHeight + root.immersionGap) * (1 - root.immersionAmount)
                left: parent.left
                leftMargin: root.horizontal
                    ? (root.immersionLeftRailWidth + root.immersionGap) * (1 - root.immersionAmount)
                    : 0
                right: parent.right
                rightMargin: root.horizontal
                    ? (root.immersionRightRailWidth + root.immersionGap) * (1 - root.immersionAmount)
                    : 0
                bottom: parent.bottom
                bottomMargin: root.horizontal
                    ? 0
                    : (root.immersionFooterHeight + root.immersionGap) * (1 - root.immersionAmount)
            }

            // 空白处右键菜单：只接受右键，不影响组件左键长按拖拽
            MouseArea {
                id: blankContextArea
                anchors.fill: parent
                z: 0
                acceptedButtons: Qt.RightButton
                onClicked: function(mouse) {
                    root.openContextMenuAt(blankContextArea, mouse.x, mouse.y)
                }
            }

            Flickable {
                id: gridFlickable
                anchors.fill: parent
                clip: true
                contentWidth: root.horizontal ? root.gridContentWidth() : width
                contentHeight: root.horizontal ? height : root.animatedGridContentHeight

                // 系统圆角遮罩：滚动内容按窗口圆角裁剪，滚动条一并入层
                layer.enabled: true
                layer.smooth: true
                layer.effect: OpacityMask {
                    maskSource: Rectangle {
                        width: gridFlickable.width
                        height: gridFlickable.height
                        radius: DTK.platformTheme.windowRadius
                    }
                }

                // DDE 样式滚动条：不活跃时自动隐藏（org.deepin.dtk ScrollBar）
                ScrollBar.vertical: ScrollBar {
                    anchors.right: parent.right
                    visible: !root.horizontal
                }
                ScrollBar.horizontal: ScrollBar {
                    anchors.bottom: parent.bottom
                    visible: root.horizontal
                }

                // 网格容器：按实例的 gridX/gridY/cols/rows 绝对定位
                Item {
                    id: gridCanvas
                    width: root.horizontal
                        ? Math.max(gridFlickable.width, gridFlickable.contentWidth)
                        : gridFlickable.width
                    height: root.horizontal
                        ? gridFlickable.height
                        : gridFlickable.contentHeight

                    Repeater {
                        id: gridRepeater
                        model: root.visibleInstanceIds
                        delegate: Components.WidgetHostItem {
                            instanceId: modelData
                            gridX: root.cellX(modelData)
                            gridY: root.cellY(modelData)
                            cols: {
                                let version = root.layoutVersion
                                return Panel.widgetManager.instanceCols(modelData)
                            }
                            rows: {
                                let version = root.layoutVersion
                                return Panel.widgetManager.instanceRows(modelData)
                            }
                            cellWidth: root.cellWidth
                            cellSpacing: root.cellSpacing
                            cellSpacingY: root.cellSpacingY
                            cellHeight: root.cellHeight
                            cardLabelHeight: root.cardLabelHeight
                            cardLabelGap: root.cardLabelGap
                            dimmed: root.dragging && modelData === root.dragInstanceId
                            panelDragging: root.dragging
                            dragSurface: gridCanvas
                            menuSurface: root.contentItem

                            // 拖拽事件：坐标已在网格画布空间
                            onDragStartRequested: function(host, x, y) {
                                root.startDrag(host, x, y)
                            }
                            onDragMoveRequested: function(host, x, y) {
                                root.updateDrag(x, y)
                            }
                            onDragEndRequested: function(host) {
                                root.endDrag()
                            }
                            // 右键菜单：坐标已在窗口内容区空间
                            onContextMenuRequested: function(x, y) {
                                root.openWidgetMenu(instanceId, y, x)
                            }
                        }
                    }

                    // 拖放预览：跟随指针的组件快照 + 有效/无效边框
                    Item {
                        id: dragPreview
                        visible: false
                        z: 10
                        width: root.dragCols * cellWidth + (root.dragCols - 1) * cellSpacing
                        height: root.dragRows * cellHeight + (root.dragRows - 1) * cellSpacingY
                        // 本次拖拽的首个位置赋值必须瞬移：Behavior 若在此刻生效，
                        // 预览会从上一次拖拽的停留点（面板首次拖拽为 0,0）补间飞向
                        // 指针，方向随历史变化——即"莫名从四个方向飞入"。
                        // snapToPointer 期间关闭跟随动画，由 startDrag 一次性写入
                        // 抓取位置后立即恢复平滑跟随。
                        property bool snapToPointer: false
                        // 拖拽预览平滑跟随指针，避免逐格硬跳
                        Behavior on x {
                            enabled: !dragPreview.snapToPointer
                            SmoothedAnimation {
                                velocity: 1000
                                reversingMode: SmoothedAnimation.Immediate
                            }
                        }
                        Behavior on y {
                            enabled: !dragPreview.snapToPointer
                            SmoothedAnimation {
                                velocity: 1000
                                reversingMode: SmoothedAnimation.Immediate
                            }
                        }

                        Image {
                            id: dragPreviewImage
                            anchors.fill: parent
                            anchors.margins: 3
                            fillMode: Image.PreserveAspectFit
                            smooth: true
                        }

                        Rectangle {
                            anchors.fill: parent
                            radius: DTK.platformTheme.windowRadius
                            color: Qt.rgba(0.35, 0.6, 1.0, 0.12)
                            border.width: 2
                            border.color: root.dragTargetValid
                                ? Qt.rgba(0.35, 0.78, 0.42, 1)
                                : Qt.rgba(0.95, 0.35, 0.35, 1)
                        }
                    }

                    // 空态占位
                    Text {
                        anchors.centerIn: parent
                        visible: root.visibleInstanceIds.length === 0
                        text: qsTr("No widgets yet")
                        font: DTK.fontManager.t5
                        color: palette.windowText
                        opacity: 0.6
                    }
                }
            }
        }

        // ===== 底部按钮行右键菜单：只接受右键，z:0 让下方 Arrange/Add 按钮正常拦截左键 =====
        Item {
            id: bottomContextArea
            anchors {
                left: parent.left
                right: parent.right
                bottom: parent.bottom
                top: addButton.top
            }
            z: 0
            // 通透：纵向底部按钮带，同样淡出并在完全通透时隐藏/不可交互
            visible: !root.horizontal && root.immersionAmount < 1
            opacity: 1 - root.immersionAmount
            enabled: !root.immersionActive
            MouseArea {
                anchors.fill: parent
                acceptedButtons: Qt.RightButton
                onClicked: function(mouse) {
                    root.openContextMenuAt(bottomContextArea, mouse.x, mouse.y)
                }
            }
        }

        // ===== 底部左下角"整理"按钮 =====
        Button {
            id: arrangeButton
            anchors {
                left: parent.left
                bottom: parent.bottom
            }
            width: 88
            height: root.immersionFooterHeight
            visible: !root.horizontal && root.immersionAmount < 1
            opacity: 1 - root.immersionAmount
            enabled: !root.immersionActive
            text: qsTr("Arrange")
            z: 1
            onClicked: autoArrangeNow()
        }

        // ===== 底部右下角"添加"按钮 =====
        Button {
            id: addButton
            anchors {
                right: parent.right
                bottom: parent.bottom
            }
            width: 88
            height: root.immersionFooterHeight
            visible: !root.horizontal && root.immersionAmount < 1
            opacity: 1 - root.immersionAmount
            enabled: !root.immersionActive
            icon.name: "add"
            text: qsTr("Add")
            z: 1
            onClicked: {
                // 与右键菜单/托盘入口一致：先按触发位置（按钮中心）重定位弹窗，
                // 让二级面板趋向鼠标指针所在高度，而非默认贴面板顶部。
                var c = addButton.mapToItem(root.contentItem,
                                            addButton.width / 2, addButton.height / 2)
                root.openPanelPopup(addPopup, c.y)
            }
        }

        // ===== 通透模式兜底按钮「<」 =====
        // 仅自动模式进入通透后显示，位于卡片内容区上层（z 高于卡片与拖拽预览），
        // 半透明小圆钮；鼠标悬停事件失效时用户仍可点击它临时取消通透。
        // 不在热区判定内（见 updateHotZoneHeld），悬停/点击不会抢占；off 与 always
        // 不显示（always 需到设置页改回其他档位）。
        Rectangle {
            id: backupButton
            anchors {
                top: parent.top
                left: parent.left
                topMargin: 4
                leftMargin: 4
            }
            width: 28
            height: 28
            radius: width / 2
            z: 20
            visible: root.immersionMode === "auto" && root.autoImmersed
            color: palette.window
            opacity: backupMouseArea.containsMouse ? 0.9 : 0.6
            border.width: 1
            border.color: palette.mid

            Text {
                anchors.centerIn: parent
                text: "<"
                font: DTK.fontManager.t6
                color: palette.windowText
            }

            MouseArea {
                id: backupMouseArea
                anchors.fill: parent
                hoverEnabled: true
                cursorShape: Qt.PointingHandCursor
                onClicked: root.cancelImmersionTemporarily()
            }

            Behavior on opacity {
                NumberAnimation { duration: 120 }
            }
        }
    }

    // ===== 右键菜单（面板空白处） =====
    Menu {
        id: contextMenu
        // 显式注入 DTK 主题调色板：菜单文字/底色不依赖窗口继承，暗色下同样适配
        palette: DTK.palette

        MenuItem {
            text: qsTr("Add widget")
            onTriggered: openPanelPopup(addPopup, root.lastPopupMouseY)
        }
        MenuItem {
            text: qsTr("Arrange")
            onTriggered: autoArrangeNow()
        }
        MenuSeparator { }
        MenuItem {
            text: qsTr("Settings")
            onTriggered: openPanelPopup(settingsDialog, root.lastPopupMouseY)
        }
        MenuItem {
            text: qsTr("About")
            onTriggered: openPanelPopup(aboutDialog, root.lastPopupMouseY)
        }
    }

    // ===== 小组件右键菜单项组件（按当前实例可见项动态重建） =====
    Component {
        id: sizeMenuEntry

        MenuItem {
            property string instanceId: ""
            property int cols: 1
            property int rows: 1

            // 菜单项已按方向过滤，这里仍校验返回值：并发/落盘失败时不能静默，
            // 横向下给出可见提示（复用设置页的隐藏实例文案），纵向仅日志告警。
            onTriggered: {
                if (Panel.widgetManager.setInstanceSize(instanceId, cols, rows))
                    return
                console.warn("setInstanceSize failed:", instanceId, cols, rows)
                if (root.horizontal)
                    root.showSizeLimitHint()
            }
        }
    }

    Component {
        id: settingsMenuEntry

        MenuItem {
            property string instanceId: ""

            onTriggered: root.openWidgetSettings(instanceId)
        }
    }

    Component {
        id: removeMenuEntry

        MenuItem {
            property string instanceId: ""

            onTriggered: Panel.widgetManager.removeInstance(instanceId)
        }
    }

    // 组件 manifest 声明的自定义动作项（label 已由宿主按 locale 解析）
    Component {
        id: actionMenuEntry

        MenuItem {
            property string instanceId: ""
            property string actionId: ""

            onTriggered: root.triggerWidgetAction(instanceId, actionId)
        }
    }

    Component {
        id: menuSeparatorEntry

        MenuSeparator { }
    }

    // ===== 单个小组件的右键菜单（每次打开按可见项重建，高度随内容收缩） =====
    Menu {
        id: widgetContextMenu
        // 显式注入 DTK 主题调色板：菜单文字/底色不依赖窗口继承，暗色下同样适配
        palette: DTK.palette

        property string currentInstanceId: ""
        property string currentWidgetId: ""
        property var builtItems: []

        function addEntry(component, props) {
            var item = component.createObject(view, props)
            widgetContextMenu.addItem(item)
            widgetContextMenu.builtItems.push(item)
            return item
        }

        function rebuild(instanceId) {
            widgetContextMenu.currentInstanceId = instanceId
            widgetContextMenu.currentWidgetId =
                Panel.widgetManager.instanceWidgetId(instanceId)

            // 先移除上一次打开的菜单项，避免隐藏项继续占位撑高菜单
            for (var i = widgetContextMenu.builtItems.length - 1; i >= 0; --i) {
                var oldItem = widgetContextMenu.builtItems[i]
                widgetContextMenu.removeItem(oldItem)
                oldItem.destroy()
            }
            widgetContextMenu.builtItems = []

            var sizeOptions = [
                { "cols": 1, "rows": 1, "label": qsTr("Small") + " 1×1" },
                { "cols": 2, "rows": 2, "label": qsTr("Medium") + " 2×2" },
                { "cols": 4, "rows": 1, "label": qsTr("Long") + " 4×1" },
                { "cols": 4, "rows": 2, "label": qsTr("Wide") + " 4×2" },
                { "cols": 4, "rows": 4, "label": qsTr("Large") + " 4×4" }
            ]
            var hasSize = false
            for (var s = 0; s < sizeOptions.length; ++s) {
                var option = sizeOptions[s]
                // 横向下高 4 行的尺寸放不进四行网格，C++ 会拒绝保存；菜单里
                // 直接不提供该尺寸（否则点击无反应），纵向仍完整提供 4×4。
                if (root.horizontal && option.rows > 4)
                    continue
                if (!Panel.widgetManager.isSizeSupported(
                        widgetContextMenu.currentWidgetId, option.cols, option.rows)) {
                    continue
                }
                widgetContextMenu.addEntry(sizeMenuEntry, {
                    "instanceId": instanceId,
                    "cols": option.cols,
                    "rows": option.rows,
                    "text": option.label
                })
                hasSize = true
            }

            if (hasSize)
                widgetContextMenu.addEntry(menuSeparatorEntry, {})

            // 组件 manifest 声明的自定义动作：按声明顺序渲染在尺寸项之后、
            // 配置/移除之前；未声明时此处不产生任何菜单项
            var widgetActions = root.asAppList(Panel.widgetManager.widgetActions(
                widgetContextMenu.currentWidgetId))
            for (var a = 0; a < widgetActions.length; ++a) {
                var action = widgetActions[a]
                if (!action || !action.id || !action.label)
                    continue
                widgetContextMenu.addEntry(actionMenuEntry, {
                    "instanceId": instanceId,
                    "actionId": String(action.id),
                    "text": String(action.label)
                })
            }

            if (Panel.widgetManager.widgetSettingsSchema(
                    widgetContextMenu.currentWidgetId).length > 0) {
                widgetContextMenu.addEntry(settingsMenuEntry, {
                    "instanceId": instanceId,
                    "text": qsTr("Settings…")
                })
            }

            widgetContextMenu.addEntry(removeMenuEntry, {
                "instanceId": instanceId,
                "text": qsTr("Remove")
            })
        }
    }

    // ===== 设置与关于对话框 =====
    SettingsDialog {
        id: settingsDialog
    }
    AboutPopup {
        id: aboutDialog
    }

    WidgetSettingsPopup {
        id: widgetSettingsDialog
    }

    // "选择程序"三级面板（卡片内"+"触发时使用；确认后按当前编辑目标回写实例配置）
    Components.AppPickerDialog {
        id: appPickerDialog

        onAppPicked: function(desktopIdList) {
            root.applyAppPick(appPickerDialog.instanceId,
                              appPickerDialog.editIndex, desktopIdList)
        }
    }

    // 小组件经 WidgetHost 请求打开三级面板（应用快捷启动器卡片内"+"）
    Connections {
        target: WidgetHost
        function onOpenAppPickerRequested(instanceId, index) {
            root.openAppPickerFor(instanceId, index)
        }
    }

    // 托盘右键菜单经 D-Bus 触发的动作统一在这里执行
    Connections {
        target: Panel
        function onSettingsRequested() {
            openPanelPopup(settingsDialog)
        }
        function onAboutRequested() {
            openPanelPopup(aboutDialog)
        }
        function onAddWidgetRequested() {
            openPanelPopup(addPopup)
        }
        function onAutoArrangeRequested() {
            autoArrangeNow()
        }
        // 位置/方向切换：C++ 已在 setOrientation 内对两个方向做 normalize，
        // 这里只需重读布局并把滚动位置归零（旧方向的滚动偏移对新方向无意义）。
        function onResolvedPositionChanged() {
            // 方向切换（含 auto 跟随任务栏移动）：二级弹窗按旧方向几何定位，
            // 拖拽预览也还在旧方向的坐标空间里，必须先全部收起/复位，否则弹窗
            // 留在旧屏幕边缘、虚影悬空甚至越界（AC-19 / T-H-7）。
            root.closeAllPopups()
            if (root.dragging) {
                root.dragging = false
                gridFlickable.interactive = true
                dragPreview.visible = false
                dragPreview.snapToPointer = false
                dragPreviewImage.source = ""
                root.dragTargetValid = false
            }
            root.topRowFrozen = false
            root.updateGridPositions()
            gridFlickable.contentX = 0
            gridFlickable.contentY = 0
            root.lastGridTopRow = root.gridTopRow
            dockMargin.restart()
            // 通透：方向切换后热区判定与自动状态全部按新方向重建，避免旧方向的
            // 热区/倒计时残留导致新布局错位（resetImmersionState 延迟到布局稳定后重算热区）
            root.resetImmersionState()
        }
        // 任一避让开始（MMV / 外部面板）：收起全部二级弹窗。判断用聚合避让态，
        // 退出某一避让而另一仍在时不误开（closeAllPopups 只关不开）。
        function onMultitaskAvoidedChanged() {
            if (Panel.multitaskAvoided || Panel.panelAvoided)
                root.closeAllPopups()
        }
        function onPanelAvoidedChanged() {
            if (Panel.multitaskAvoided || Panel.panelAvoided)
                root.closeAllPopups()
        }
    }

    // ===== 面板内可见异常提示 =====
    // 尺寸保存失败/横向放不下时的可见提示：不新增 UI 串，直接复用设置页
    // 隐藏实例的说明文案。临时浮在底栏上方，4s 后自动收起。
    Rectangle {
        id: sizeLimitHint
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 8
        height: sizeLimitHintText.implicitHeight + 12
        radius: DTK.platformTheme.windowRadius
        color: palette.window
        border.width: 1
        border.color: palette.mid
        visible: false
        z: 1000

        Text {
            id: sizeLimitHintText
            anchors.fill: parent
            anchors.margins: 6
            text: qsTr("%1 widget(s) need more than 4 rows and are hidden in horizontal mode; switch to Left/Right to show them.").arg(1)
            wrapMode: Text.Wrap
            font: DTK.fontManager.t7
            color: palette.windowText
        }

        Timer {
            id: sizeLimitHintTimer
            interval: 4000
            repeat: false
            onTriggered: sizeLimitHint.visible = false
        }
    }

    function showSizeLimitHint() {
        sizeLimitHint.visible = true
        sizeLimitHintTimer.restart()
    }

    // ===== 添加小组件弹出面板 =====
    AddWidgetPopup {
        id: addPopup
    }
}
