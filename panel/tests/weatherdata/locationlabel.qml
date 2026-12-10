// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// QML 绑定夹具：只复制 main.qml 中 placeText 对“当前位置”的取值逻辑，以及
// “是否需要加载地区库”的可读描述判定（GeoClue 机器回退标记与纯数据源标签
// 都按空描述处理），用真实 weatherdata.js 验证描述/机器描述/地区库/坐标
// 三态与绑定重算，不加载整个天气卡片（避免依赖 DTK 与宿主注入的单例）。

import QtQml
import "../../package/widgets/weather/weatherdata.js" as WeatherData

QtObject {
    id: label

    property string prefix: ""
    property string description: ""
    property real latitude: Number.NaN
    property real longitude: Number.NaN
    property var regionOptions: []
    property string localeName: "zh_CN"

    // 与 main.qml 的 hasDescription 一致：空描述与 GeoClue 机器描述（回退
    // 标记或 WiFi/GPS 等纯数据源标签）都视为不可用，此时 main.qml 会加载
    // 地区库走最近地区兜底。
    readonly property bool usableDescription:
        WeatherData.hasUsableLocationDescription(description)

    // 与 usableDescription 共用同一谓词，暴露给测试核对机器描述判定。
    readonly property bool machineDescription:
        WeatherData.isMachineLocationDescription(description)

    readonly property string placeText: WeatherData.currentLocationLabel(
        prefix, description, latitude, longitude, regionOptions, localeName)
}
