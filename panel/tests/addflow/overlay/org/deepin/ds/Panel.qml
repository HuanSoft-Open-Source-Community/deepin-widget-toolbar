// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

pragma Singleton
import QtQuick

// 测试用 Panel 单例：由 tst_addflow.cpp 注入 mock widgetManager/widgetListModel，
// 属性契约与宿主 WidgetToolbarPanel 保持一致（授权布尔值语义相同）。
QtObject {
    property var widgetManager: null
    property var widgetListModel: []
    property var popupWindow: null
    property bool locationConsentGranted: false
    property bool locationConsentPrompted: false
    property bool networkConsentGranted: false
}
