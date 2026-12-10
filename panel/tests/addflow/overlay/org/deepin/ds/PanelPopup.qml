// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick

// 测试用 PanelPopup：只复刻 AddWidgetPopup.qml 实际依赖的宿主契约子集——
// 默认内容属性、popupVisible 可读写、popupWindow 指向宿主面板窗口、
// open()/close() 切换可见性。授权流程测试不经过宿主 DPanel 的开窗动画，
// 因此这里直接把内容 Item 挂到宿主窗口 contentItem 上；子 Popup 依赖真实
// Window 才能离屏打开，故必须由 C++ 侧注入 popupWindow。
Item {
    id: control

    visible: false
    default property alias popupContent: popup.children
    property alias popupVisible: popup.visible
    property var popupWindow: Panel.popupWindow
    property int popupX: 0
    property int popupY: 0
    property string windowTitle: ""
    width: popup.childrenRect.width
    height: popup.childrenRect.height

    function open() {
        popup.visible = true
    }

    function close() {
        popup.visible = false
    }

    Item {
        id: popup
        visible: false
        width: control.width
        height: control.height
        // 与宿主一致：内容挂在面板窗口的 contentItem 下，子 Popup 才能
        // 在离屏平台创建自己的窗口/浮层并接收键盘事件。
        parent: control.popupWindow ? control.popupWindow.contentItem : control
    }
}
