// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

import QtQuick
import QtQuick.Layouts
import org.deepin.dtk 1.0
import org.deepin.ds 1.0
import org.deepin.widgettoolbar 1.0
import "../components" as Components
import "weatherdata.js" as WeatherData

// 内置小组件：天气（默认 2×2，可切 4×2 / 4×4）。
//
// 能力：
//  - 数据来自 Open-Meteo（https、无 key）：current 当前观测 + daily 近 7 日；
//    timezone=auto 让接口按坐标返回本地时区的逐日数据；
//  - 位置：region=auto 时经宿主 Location（GeoClue2）授权定位，成功后显示
//    「当前位置 <位置>」：优先用 GeoClue 的可选 Description；为空或是机器
//    描述（WiFi/基站源回退 IP 定位时的回退标记，如
//    "ipf fallback (from WiFi data)"，或普通定位成功时直接写入的纯数据源
//    标签，如 "WiFi"、"3GPP + WiFi"、"GPS GGA"——都不是地名）时，用宿主
//    下发的内置 regions.json 候选做离线最近地区兜底（50 km 内，无网络/无
//    key），再不行显示格式化坐标，三态都不会只剩空泛的「当前位置」；未授权/
//    超时/失败/取消或宿主无 Location 时回退北京并明确标注「北京（默认）」；
//    region 为手动地区时只读地区项里的经纬度，绝不依赖定位授权、绝不调用
//    Location.refresh()；
//  - 手动地区项来自 WidgetHost.settingOption("region")，最近地区兜底需要的
//    全量候选来自 WidgetHost.settingOptions("region")（两者都由宿主按 settings
//    的 optionsFile 解析 regions.json 后回传，与设置面板同一份数据）；组件
//    不自行读文件，宿主接口不可用时直接退化为坐标显示；
//  - 刷新：Network.getJson(url, 600) 带 TTL 缓存；右键「刷新」强制 ttl=0；
//    面板可见时每 15 分钟自动刷新，隐藏时定时器停摆（宿主同时会卸载本对象，
//    onDestruction 负责取消在途请求，卸载不报错）；
//  - 竞态：pendingRequestId 只认最新一次请求，旧响应/取消响应直接丢弃；
//  - 加载骨架、错误分类（offline/http/json/timeout）文案、旧数据保留并标
//    「数据已过期」；错误态整卡点击或右键刷新即重试。
//
// 尺寸：hostCols/hostRows 由宿主晚注入（Binding），故用 Qt.callLater 同步，
// 首帧前用 width/height 兜底推断；三规格各用一个容器切换 visible，
// 不重建子对象、无每帧布局计算。
//
// 文案：本文件是唯一允许 qsTr 的文件；CurrentWeather / ForecastStrip
// 只渲染传入文案，所有用户可见字符串都在这里组装。
Components.WidgetCard {
    id: root

    // ===== 配色 =====
    // 三个可配置色对应 manifest 的 backgroundColor/textColor/accentColor：
    // 默认预设随明/暗主题切换，用户自定义色恒优先；透明模式下卡片只是桌面
    // 壁纸上的半透明叠层，正文/强调回退到宿主主题色，避免自定义深色字落在
    // 深色壁纸上。底色强制不透明（themedOpaqueSiteColor），防止旧实例保存
    // 的半透明底色在关闭透明背景后露出白边。
    readonly property bool darkTheme: DTK.themeType === ApplicationHelper.DarkType
    // 亮色：天空蓝底 + 深蓝正文 + 暖橙强调；暗色：深蓝夜空 + 米白正文 +
    // 琥珀强调。正文/次级正文/强调均按卡片底色（含今日胶囊）核算 WCAG
    // 对比度：亮色 11.79 / 5.51 / 5.50:1，暗色 13.83 / 7.12 / 8.54:1。
    // 默认值必须是字符串：ColorUtils 以「是否等于亮色默认值」判断用户是否
    // 改过色，若这里声明为 color，字符串与 color 比较恒不相等，暗色变体会失效。
    readonly property string lightBackgroundColor: "#ffe8f3ff"
    readonly property string darkBackgroundColor: "#ff16243a"
    readonly property string lightTextColor: "#13324b"
    readonly property string darkTextColor: "#eaf2ff"
    readonly property string lightAccentColor: "#a04708"
    readonly property string darkAccentColor: "#f3b45f"

    backgroundColor: Components.ColorUtils.themedOpaqueSiteColor(
        widgetConfig, "dials", "backgroundColor",
        widgetConfig && widgetConfig.backgroundColor,
        root.lightBackgroundColor, root.darkBackgroundColor,
        root.width / 2, root.width)
    readonly property color weatherTextColor: root.effectiveTransparent
        ? root.themeTextColor
        : Components.ColorUtils.themedSiteColor(
            widgetConfig, "dials", "textColor",
            widgetConfig && widgetConfig.textColor,
            root.lightTextColor, root.darkTextColor,
            root.width / 2, root.width)
    // 亮色底上的次级正文需要 0.74 才能在今日胶囊里保持 ≥4.5:1（0.62 仅
    // 3.9:1）；暗色底 0.68 已有 7.1:1。透明模式统一用 0.68 交给壁纸。
    readonly property real weatherSecondaryAlpha: root.effectiveTransparent
        ? 0.68 : (root.darkTheme ? 0.68 : 0.74)
    readonly property color weatherSecondaryColor: Qt.rgba(root.weatherTextColor.r,
                                                          root.weatherTextColor.g,
                                                          root.weatherTextColor.b,
                                                          root.weatherSecondaryAlpha)
    // 骨架与分隔线用的弱化色：从正文色派生而不是写死灰度，亮/暗主题和
    // 用户自选文字色下都保持协调，也不会出现生硬的灰线。
    readonly property color weatherSubtleColor: Qt.rgba(root.weatherTextColor.r,
                                                        root.weatherTextColor.g,
                                                        root.weatherTextColor.b,
                                                        0.42)
    readonly property color weatherAccentColor: root.effectiveTransparent
        ? root.highlightColor
        : Components.ColorUtils.themedSiteColor(
            widgetConfig, "dials", "accentColor",
            widgetConfig && widgetConfig.accentColor,
            root.lightAccentColor, root.darkAccentColor,
            root.width / 2, root.width)
    readonly property color weatherWarningColor: root.darkTheme ? "#ffb454" : "#9a4a0f"
    readonly property color weatherPrecipColor: root.darkTheme ? "#7fb8ff" : "#075ba8"

    // ===== 文案（本文件唯一 qsTr 处） =====
    readonly property string textCurrentLocation: qsTr("Current location")
    readonly property string textDefaultLocation: qsTr("Beijing (default)")
    readonly property string textManualRegion: qsTr("Selected region")
    readonly property string textToday: qsTr("Today")
    readonly property string textTomorrow: qsTr("Tmrw")
    readonly property var textWeekdays: [
        qsTr("Sun"), qsTr("Mon"), qsTr("Tue"), qsTr("Wed"),
        qsTr("Thu"), qsTr("Fri"), qsTr("Sat")
    ]
    readonly property string textClear: qsTr("Clear")
    readonly property string textPartlyCloudy: qsTr("Partly cloudy")
    readonly property string textCloudy: qsTr("Overcast")
    readonly property string textFog: qsTr("Fog")
    readonly property string textDrizzle: qsTr("Drizzle")
    readonly property string textRain: qsTr("Rain")
    readonly property string textSnow: qsTr("Snow")
    readonly property string textSleet: qsTr("Sleet")
    readonly property string textThunderstorm: qsTr("Thunderstorm")

    readonly property string textFeelsLike: qsTr("Feels like")
    readonly property string textHumidity: qsTr("Humidity")
    readonly property string textWind: qsTr("Wind")
    readonly property string textSunrise: qsTr("Sunrise")
    readonly property string textSunset: qsTr("Sunset")
    readonly property string textWindUnit: qsTr("km/h")

    readonly property string textUpdatedJustNow: qsTr("Updated just now")
    readonly property string textUpdatedMinutes: qsTr("Updated %1 min ago")
    readonly property string textUpdatedHours: qsTr("Updated %1 hr ago")
    readonly property string textStale: qsTr("Data is stale")
    readonly property string textRefreshing: qsTr("Refreshing…")
    readonly property string textLoading: qsTr("Loading weather…")
    readonly property string textLocating: qsTr("Locating…")
    readonly property string textRetry: qsTr("Click to retry")
    readonly property string textErrorOffline: qsTr("Network unavailable")
    readonly property string textErrorHttp: qsTr("Weather service unavailable")
    readonly property string textErrorHttpStatus: qsTr("Weather service unavailable (HTTP %1)")
    readonly property string textErrorTimeout: qsTr("Request timed out")
    readonly property string textErrorJson: qsTr("Failed to parse weather data")
    readonly property string textErrorUnknown: qsTr("Failed to load weather")

    readonly property string textAccessibleWeather: qsTr("Weather")
    readonly property string textAccessibleCurrent: qsTr("Weather: %1, %2, %3")
    readonly property string textAccessibleError: qsTr("Failed to load weather: %1")
    readonly property string textAccessibleForecast: qsTr("7-day forecast")
    readonly property string textAccessibleForecast3: qsTr("3-day forecast")
    readonly property string textAccessibleDay: qsTr("%1, %2, high %3, low %4")
    readonly property string textNoDataHint: qsTr("No weather data")

    // ===== 布局：宿主动态注入的网格尺寸 =====
    property int effectiveCols: 2
    property int effectiveRows: 2
    readonly property string layoutMode: {
        if (root.effectiveCols >= 4)
            return root.effectiveRows >= 4 ? "large" : "wide"
        return "compact"
    }

    // ===== 数据与请求状态 =====
    property var current: ({})
    property var days: []
    property var forecastModel: []
    // 宽版右栏只取前 3 日；单独派生，避免在 Repeater 里反复 slice。
    readonly property var forecastModel3: root.forecastModel
        ? root.forecastModel.slice(0, 3) : []
    property bool hasData: false
    property double lastUpdated: 0
    property double nowTick: 0
    property int pendingRequestId: -1
    // idle | locating | loading | refreshing | ready | stale | error
    property string status: "idle"
    property string errorKind: ""
    property int errorHttpStatus: 0

    // ===== 位置状态 =====
    property real latitude: WeatherData.BEIJING_LATITUDE
    property real longitude: WeatherData.BEIJING_LONGITUDE
    property string placeKey: "default"
    property string placeName: ""
    property var regionOption: null
    property var regionOptions: []
    property bool regionOptionsLoaded: false
    property bool locationRequested: false
    property string lastRegionValue: ""
    property var locationSnapshot: ({
        available: false,
        allowed: undefined,
        loading: false,
        hasLocation: false,
        location: null,
        error: ""
    })

    readonly property bool panelVisible: (typeof Panel !== "undefined" && Panel !== null
                                          && Panel.visible !== undefined) ? Panel.visible : true

    // 设置项 region 的当前值（宿主把 instanceConfig 注入 widgetConfig；缺省 auto）
    readonly property string regionValue: {
        var config = root.widgetConfig
        if (config && typeof config === "object"
                && typeof config.region === "string" && config.region.length > 0)
            return config.region
        return "auto"
    }

    // ===== 展示派生值 =====
    readonly property var todayData: (root.days && root.days.length > 0) ? root.days[0] : null
    readonly property string temperatureText: WeatherData.formatTemperature(root.currentValue("temperature")) + "°"
    readonly property string feelsLikeText: WeatherData.formatTemperature(root.currentValue("apparentTemperature")) + "°"
    readonly property string humidityText: WeatherData.formatPercent(root.currentValue("humidity")) + "%"
    readonly property string windText: WeatherData.formatWindSpeed(root.currentValue("windSpeed"))
                                      + " " + root.textWindUnit
    readonly property string currentConditionText: root.conditionName(root.currentValue("kind"))
    readonly property string currentIconSource: WeatherData.iconForKind(root.currentValue("kind"))
    readonly property string sunriseText: WeatherData.timeOfDay(root.todayData ? root.todayData.sunrise : "")
    readonly property string sunsetText: WeatherData.timeOfDay(root.todayData ? root.todayData.sunset : "")

    readonly property string placeText: {
        if (root.placeKey === "manual") {
            if (root.placeName.length > 0)
                return root.placeName
            return root.textManualRegion
        }
        if (root.placeKey === "current") {
            var located = root.locationSnapshot.location
            return WeatherData.currentLocationLabel(
                root.textCurrentLocation,
                located ? located.description : "",
                root.latitude, root.longitude,
                root.regionOptions, Qt.locale().name)
        }
        return root.textDefaultLocation
    }

    readonly property bool stale: root.hasData
        && (root.errorKind !== "" || WeatherData.isStale(root.lastUpdated, root.nowTick, 15 * 60 * 1000))

    readonly property string errorText: {
        switch (root.errorKind) {
        case WeatherData.ERROR_OFFLINE:
            return root.textErrorOffline
        case WeatherData.ERROR_HTTP:
            return root.errorHttpStatus >= 400
                ? root.textErrorHttpStatus.arg(root.errorHttpStatus) : root.textErrorHttp
        case WeatherData.ERROR_JSON:
            return root.textErrorJson
        case WeatherData.ERROR_TIMEOUT:
            return root.textErrorTimeout
        }
        return root.textErrorUnknown
    }

    readonly property string noticeText: root.errorKind !== ""
        ? root.errorText + "  ·  " + root.textRetry : ""

    readonly property string updatedText: {
        if (!root.hasData)
            return ""
        if (root.status === "refreshing")
            return root.textRefreshing
        var minutes = WeatherData.minutesAgo(root.lastUpdated, root.nowTick)
        if (minutes < 0)
            return ""
        var text
        if (minutes === 0)
            text = root.textUpdatedJustNow
        else if (minutes < 60)
            text = root.textUpdatedMinutes.arg(minutes)
        else
            text = root.textUpdatedHours.arg(Math.round(minutes / 60))
        if (root.stale)
            text = root.textStale + " · " + text
        return text
    }

    readonly property bool showData: root.hasData
    readonly property bool showError: !root.hasData && root.status === "error"
    readonly property bool showSkeleton: !root.hasData && root.status !== "error"

    Accessible.name: root.hasData
        ? root.textAccessibleCurrent.arg(root.placeText).arg(root.currentConditionText).arg(root.temperatureText)
        : (root.showError
            ? root.textAccessibleError.arg(root.errorText)
            : root.textAccessibleWeather)
    Accessible.description: root.hasData ? root.updatedText : root.textNoDataHint
    Accessible.role: Accessible.StaticText

    // ===== 工具函数 =====

    function currentValue(key) {
        var data = root.current
        if (data && typeof data === "object" && data[key] !== undefined)
            return data[key]
        return null
    }

    function conditionName(kind) {
        switch (kind) {
        case "clear":
        case "clear-night":
            return root.textClear
        case "partly-cloudy":
        case "partly-cloudy-night":
            return root.textPartlyCloudy
        case "fog":
            return root.textFog
        case "drizzle":
            return root.textDrizzle
        case "rain":
            return root.textRain
        case "snow":
            return root.textSnow
        case "sleet":
            return root.textSleet
        case "thunderstorm":
            return root.textThunderstorm
        }
        return root.textCloudy
    }

    // 由宿主尺寸同步三规格；hostCols/hostRows 为 0（预览/首帧）时按像素兜底。
    function syncLayoutSize() {
        var cols = root.hostCols > 0 ? root.hostCols : (root.width >= 340 ? 4 : 2)
        var rows = root.hostRows > 0 ? root.hostRows
                                     : (root.height >= 300 && root.width >= 340 ? 4 : 2)
        // 只有 4 列才允许宽/大；2 列一律按中号渲染，避免非声明尺寸造成错位
        if (cols < 4)
            rows = Math.min(rows, 2)
        if (root.effectiveCols !== cols)
            root.effectiveCols = cols
        if (root.effectiveRows !== rows)
            root.effectiveRows = rows
    }

    // 把 Location 单例快照成纯数据，避免直接跨文件依赖其属性变化时序。
    function syncLocationSnapshot() {
        if (typeof Location === "undefined" || Location === null) {
            root.locationSnapshot = ({
                available: false,
                allowed: undefined,
                loading: false,
                hasLocation: false,
                location: null,
                error: ""
            })
            return
        }
        var raw = Location.location
        var location = null
        if (raw && typeof raw === "object"
                && WeatherData.isValidCoordinate(raw.latitude, raw.longitude))
            location = ({
                latitude: Number(raw.latitude),
                longitude: Number(raw.longitude),
                // GeoClue 的 Description 是可选属性（官方警告不可依赖）：
                // 归一化成字符串透传，空值/机器描述由 placeText 用离线
                // 地区库兜底。
                description: typeof raw.description === "string" ? raw.description : ""
            })
        root.locationSnapshot = ({
            available: true,
            allowed: Location.allowed,
            loading: Location.loading === true,
            hasLocation: Location.hasLocation === true && location !== null,
            location: location,
            error: typeof Location.error === "string" ? Location.error : ""
        })
    }

    function requestLocation() {
        if (typeof Location === "undefined" || Location === null) {
            root.syncLocationSnapshot()
            Qt.callLater(root.applyRegionDecision)
            return
        }
        if (root.locationRequested)
            return
        root.locationRequested = true
        try {
            Location.refresh(false)
        } catch (e) {
            root.locationSnapshot = ({
                available: true,
                allowed: root.locationSnapshot.allowed,
                loading: false,
                hasLocation: false,
                location: null,
                error: "failed"
            })
            Qt.callLater(root.applyRegionDecision)
        }
    }

    // 手动地区项：优先宿主 settingOption（含 keywords/本地化 label 的规范化结果）。
    // 宿主接口缺失或返回不完整时，用已加载的候选表（regionOptions，同样来自宿主
    // settingOptions）按 value 查找；候选表未就绪则返回 null，由 resolveRegion
    // 按 invalid-region 回退北京。组件不自行读取本地文件。
    function resolveRegionOption() {
        var value = root.regionValue
        var option = null
        try {
            if (typeof WidgetHost !== "undefined" && WidgetHost !== null
                    && typeof WidgetHost.settingOption === "function")
                // t2 起的宿主接口带实例 ID：不同实例可各自选择地区。
                option = WidgetHost.settingOption(root.instanceId, "region")
        } catch (e) {
            option = null
        }
        if (option && typeof option === "object" && typeof option.value === "string") {
            if (value === "auto"
                    || WeatherData.isValidCoordinate(option.latitude, option.longitude))
                return option
            var local = WeatherData.findRegion(root.regionOptions, value)
            if (local)
                return local
            return option
        }
        if (root.regionOptionsLoaded)
            return WeatherData.findRegion(root.regionOptions, value)
        return null
    }

    // 一次性取得地区候选列表（与设置面板的 optionsFile 同一份 regions.json）。
    // 只走宿主 WidgetHost.settingOptions：宿主已从包内 optionsFile 解析并本地化，
    // 组件拿到就能直接用；组件不自行读取本地/qrc 文件（该路径已移除，Qt 6.8
    // 也不允许），接口缺失或返回空时 placeText 继续用 description/坐标兜底。
    function ensureRegionOptions() {
        if (root.regionOptionsLoaded)
            return
        root.regionOptionsLoaded = true

        var host = (typeof WidgetHost !== "undefined" && WidgetHost !== null)
            ? WidgetHost : null
        var hosted = WeatherData.regionOptionsFromHost(host, root.instanceId)
        if (hosted.ok)
            root.regionOptions = hosted.options
        root.applyRegionDecision()
    }

    // 裁决「这一帧用哪组坐标」：手动地区 → 定位结果 → 北京兜底（详见
    // weatherdata.js 的 resolveRegion）；只有坐标真正变化才清空旧数据重新请求。
    function applyRegionDecision() {
        var value = root.regionValue
        var option = root.resolveRegionOption()
        root.regionOption = option

        if (value !== "auto" && option === null) {
            if (!root.regionOptionsLoaded) {
                if (!root.hasData)
                    root.status = "locating"
                root.ensureRegionOptions()
                return
            }
            // 地区库已加载但仍查不到：交给 resolveRegion 走 invalid-region 兜底
        }

        var decision = WeatherData.resolveRegion(value, option, root.locationSnapshot)
        if (decision.mode === WeatherData.MODE_PENDING) {
            if (!root.hasData)
                root.status = "locating"
            root.requestLocation()
            return
        }

        root.placeKey = decision.labelKey
        root.placeName = decision.labelKey === "manual" && option
            ? WeatherData.regionLabel(option, Qt.locale().name) : ""

        // 自动定位成功但 GeoClue 没给可读 Description（WiFi/GeoIP 源通常
        // 只回坐标，有时只回机器回退标记或纯数据源标签如 "WiFi"/"GPS GGA"）：
        // 加载地区候选（只走宿主 settingOptions），用离线最近地区补出地名。
        // 地区库就绪后 placeText 绑定会因 regionOptions 变化自动重算；
        // 接口缺失/返回空则保持坐标兜底，不产生任何网络请求。
        var located = root.locationSnapshot.location
        var hasDescription = located
            && WeatherData.hasUsableLocationDescription(located.description)
        if (decision.mode === WeatherData.MODE_LOCATION && !hasDescription
                && !root.regionOptionsLoaded)
            root.ensureRegionOptions()

        var changed = Math.abs(decision.latitude - root.latitude) > 0.0001
                   || Math.abs(decision.longitude - root.longitude) > 0.0001
        root.latitude = decision.latitude
        root.longitude = decision.longitude

        if (changed && root.hasData) {
            root.hasData = false
            root.current = ({})
            root.days = []
            root.forecastModel = []
        }
        if (changed || (!root.hasData && root.pendingRequestId < 0 && root.status !== "error"))
            root.requestForecast(false)
    }

    // 拉取预报：先取消在途请求，只保留最新 requestId（竞态防护）。
    function requestForecast(force) {
        if (typeof Network === "undefined" || Network === null)
            return
        if (root.pendingRequestId >= 0) {
            try {
                Network.cancel(root.pendingRequestId)
            } catch (e) {
            }
            root.pendingRequestId = -1
        }
        root.errorKind = ""
        root.errorHttpStatus = 0
        root.status = root.hasData ? "refreshing" : "loading"
        var url = WeatherData.buildForecastUrl(root.latitude, root.longitude)
        var requestId = -1
        try {
            requestId = Network.getJson(url, force ? 0 : 600)
        } catch (e) {
            requestId = -1
        }
        if (requestId < 0) {
            root.errorKind = WeatherData.ERROR_OFFLINE
            root.status = root.hasData ? "stale" : "error"
            return
        }
        root.pendingRequestId = requestId
    }

    function rebuildForecastModel() {
        var model = []
        var list = root.days ? root.days : []
        for (var i = 0; i < list.length; i++) {
            var day = list[i]
            var weekday = WeatherData.weekdayIndex(day.date)
            var dayText
            if (i === 0)
                dayText = root.textToday
            else if (i === 1)
                dayText = root.textTomorrow
            else if (weekday >= 0 && weekday < root.textWeekdays.length)
                dayText = root.textWeekdays[weekday]
            else
                dayText = WeatherData.shortDate(day.date)
            var highText = WeatherData.formatTemperature(day.tempMax) + "°"
            var lowText = WeatherData.formatTemperature(day.tempMin) + "°"
            var precipText = day.precipProbability === null || day.precipProbability === undefined
                ? "" : WeatherData.formatPercent(day.precipProbability) + "%"
            model.push({
                dayText: dayText,
                dateText: WeatherData.shortDate(day.date),
                iconSource: WeatherData.iconForKind(day.kind),
                conditionText: root.conditionName(day.kind),
                highText: highText,
                lowText: lowText,
                precipText: precipText,
                accessibleText: root.textAccessibleDay.arg(dayText)
                    .arg(root.conditionName(day.kind)).arg(highText).arg(lowText),
                today: i === 0
            })
        }
        root.forecastModel = model
    }

    function handleConfigChange() {
        if (root.regionValue === root.lastRegionValue)
            return
        root.lastRegionValue = root.regionValue
        root.locationRequested = false
        root.applyRegionDecision()
    }

    // 错误/过期态下整卡点击即重试（宿主拖放层会把普通点击转交给组件）。
    function handleHostClick(x, y) {
        if (root.status === "error" || root.status === "stale")
            root.requestForecast(true)
    }

    // 宿主右键菜单的 action：刷新强制绕过 TTL 缓存。
    function actionTriggered(actionId) {
        if (actionId === "refresh")
            root.requestForecast(true)
    }

    // ===== 生命周期 =====
    Component.onCompleted: {
        root.syncLayoutSize()
        Qt.callLater(root.syncLayoutSize)
        root.lastRegionValue = root.regionValue
        root.syncLocationSnapshot()
        root.nowTick = Date.now()
        root.applyRegionDecision()
    }

    Component.onDestruction: {
        if (root.pendingRequestId >= 0) {
            try {
                Network.cancel(root.pendingRequestId)
            } catch (e) {
            }
            root.pendingRequestId = -1
        }
    }

    onHostColsChanged: Qt.callLater(root.syncLayoutSize)
    onHostRowsChanged: Qt.callLater(root.syncLayoutSize)
    onWidthChanged: {
        if (root.hostCols <= 0)
            Qt.callLater(root.syncLayoutSize)
    }
    onHeightChanged: {
        if (root.hostRows <= 0)
            Qt.callLater(root.syncLayoutSize)
    }
    onWidgetConfigChanged: Qt.callLater(root.handleConfigChange)

    // ===== 宿主单例连接 =====
    Connections {
        target: Network

        function onJsonFinished(requestId, success, data, errorCode, httpStatus) {
            if (requestId !== root.pendingRequestId)
                return
            root.pendingRequestId = -1
            if (success) {
                var parsed = WeatherData.parseForecast(data)
                if (!parsed.ok) {
                    root.errorKind = WeatherData.ERROR_JSON
                    root.status = root.hasData ? "stale" : "error"
                    return
                }
                root.current = parsed.data.current
                root.days = parsed.data.days
                root.lastUpdated = Date.now()
                root.nowTick = root.lastUpdated
                root.hasData = true
                root.errorKind = ""
                root.errorHttpStatus = 0
                root.status = "ready"
                root.rebuildForecastModel()
                return
            }
            var kind = WeatherData.classifyNetworkError(errorCode, httpStatus)
            if (kind === "")
                return // 主动取消/被新请求替代的旧响应
            root.errorKind = kind
            // 宿主把 4xx/5xx 映射成 "http-<code>"，此时 httpStatus 可能为 0，
            // 从错误码里补出状态码，错误文案才能显示具体 HTTP 码。
            var status = Number(httpStatus) || 0
            if (status === 0 && kind === WeatherData.ERROR_HTTP) {
                var matched = /^http-(\d+)$/.exec(String(errorCode || ""))
                if (matched)
                    status = Number(matched[1])
            }
            root.errorHttpStatus = status
            root.status = root.hasData ? "stale" : "error"
        }
    }

    Connections {
        target: (typeof Location !== "undefined" && Location !== null) ? Location : null

        function onAllowedChanged() {
            root.locationRequested = false
            root.syncLocationSnapshot()
            root.applyRegionDecision()
        }

        function onLoadingChanged() {
            root.syncLocationSnapshot()
        }

        function onHasLocationChanged() {
            root.syncLocationSnapshot()
            root.applyRegionDecision()
        }

        function onLocationChanged() {
            root.syncLocationSnapshot()
            root.applyRegionDecision()
        }

        function onErrorChanged() {
            root.syncLocationSnapshot()
            root.applyRegionDecision()
        }
    }

    // ===== 定时刷新 / 过期判定（仅面板可见时运行） =====
    Timer {
        id: refreshTimer

        interval: 15 * 60 * 1000
        repeat: true
        running: root.panelVisible && root.hasData
        onTriggered: root.requestForecast(false)
    }

    Timer {
        id: clockTimer

        interval: 60 * 1000
        repeat: true
        running: root.panelVisible && root.hasData
        onTriggered: root.nowTick = Date.now()
    }

    // 定位兜底：Location 迟迟不返回（宿主异常/无响应）时也要落到北京，
    // 不能让卡片永远停在“正在获取位置…”。
    Timer {
        id: locationFallbackTimer

        interval: 15000
        repeat: false
        running: root.panelVisible && root.status === "locating" && !root.hasData
        onTriggered: {
            if (root.status !== "locating")
                return
            root.locationSnapshot = ({
                available: root.locationSnapshot.available,
                allowed: root.locationSnapshot.allowed,
                loading: false,
                hasLocation: false,
                location: null,
                error: "timeout"
            })
            root.applyRegionDecision()
        }
    }

    onPanelVisibleChanged: {
        if (!root.panelVisible)
            return
        root.nowTick = Date.now()
        if (root.hasData && WeatherData.isStale(root.lastUpdated, root.nowTick, 15 * 60 * 1000))
            root.requestForecast(false)
    }

    // ===== 视图：数据态（三规格只切 visible，不重建对象） =====

    // 中号 2×2：仅当前天气
    Item {
        anchors.fill: parent
        visible: root.showData && root.layoutMode === "compact"

        CurrentWeather {
            anchors.fill: parent
            mode: "compact"
            iconSource: root.currentIconSource
            placeText: root.placeText
            tempText: root.temperatureText
            conditionText: root.currentConditionText
            feelsLabel: root.textFeelsLike
            feelsText: root.feelsLikeText
            humidityLabel: root.textHumidity
            humidityText: root.humidityText
            windLabel: root.textWind
            windText: root.windText
            updatedText: root.updatedText
            noticeText: root.noticeText
            textColor: root.weatherTextColor
            secondaryTextColor: root.weatherSecondaryColor
            noticeColor: root.weatherWarningColor
        }
    }

    // 宽 4×2：左右分栏。左栏沿用中号的当前天气，右栏为 3 日横排。
    Item {
        anchors.fill: parent
        visible: root.showData && root.layoutMode === "wide"

        RowLayout {
            anchors.fill: parent
            spacing: 10

            CurrentWeather {
                Layout.fillHeight: true
                Layout.preferredWidth: Math.max(112, Math.round(root.width * 0.4))
                Layout.minimumWidth: 0
                mode: "compact"
                iconSource: root.currentIconSource
                placeText: root.placeText
                tempText: root.temperatureText
                conditionText: root.currentConditionText
                feelsLabel: root.textFeelsLike
                feelsText: root.feelsLikeText
                humidityLabel: root.textHumidity
                humidityText: root.humidityText
                windLabel: root.textWind
                windText: root.windText
                updatedText: root.updatedText
                noticeText: root.noticeText
                textColor: root.weatherTextColor
                secondaryTextColor: root.weatherSecondaryColor
                noticeColor: root.weatherWarningColor
            }

            // 细竖线只做分栏提示，不参与信息层级；窄卡下也保留 1px。
            Rectangle {
                Layout.fillHeight: true
                Layout.topMargin: 6
                Layout.bottomMargin: 6
                Layout.preferredWidth: 1
                color: root.weatherSubtleColor
                opacity: 0.45
                Accessible.ignored: true
            }

            ForecastStrip {
                Layout.fillWidth: true
                Layout.fillHeight: true
                model: root.forecastModel3
                todayIndex: 0
                roomy: true
                textColor: root.weatherTextColor
                secondaryTextColor: root.weatherSecondaryColor
                accentColor: root.weatherAccentColor
                precipColor: root.weatherPrecipColor
                Accessible.name: root.textAccessibleForecast3
            }
        }
    }

    // 大 4×4：上为当前天气摘要，下为近 7 日横排（不再使用纵向详细列表）。
    // 上下严格按 1/2 平分（300→140/140、320→150/150、340→160/160、
    // 380→180/180）：用明确高度而不是 0.52 权重，避免内容把中缝推走。
    // 1px 分隔线画在数学中线之上 8px，不占布局高度；这样线不会贴住下半
    // 今日胶囊（胶囊顶部距中线 1px），线到胶囊仍有约 9px，且上半更新时间
    // 文本到线仍留出约 8px，不牺牲上方信息的可读性。
    Item {
        id: largeView
        anchors.fill: parent
        visible: root.showData && root.layoutMode === "large"

        readonly property real halfHeight: Math.round(height / 2)

        CurrentWeather {
            width: largeView.width
            height: largeView.halfHeight
            mode: "large"
            iconSource: root.currentIconSource
            placeText: root.placeText
            tempText: root.temperatureText
            conditionText: root.currentConditionText
            feelsLabel: root.textFeelsLike
            feelsText: root.feelsLikeText
            humidityLabel: root.textHumidity
            humidityText: root.humidityText
            windLabel: root.textWind
            windText: root.windText
            sunriseLabel: root.textSunrise
            sunriseText: root.sunriseText
            sunsetLabel: root.textSunset
            sunsetText: root.sunsetText
            updatedText: root.updatedText
            noticeText: root.noticeText
            textColor: root.weatherTextColor
            secondaryTextColor: root.weatherSecondaryColor
            noticeColor: root.weatherWarningColor
        }

        ForecastStrip {
            y: largeView.halfHeight
            width: largeView.width
            height: largeView.height - largeView.halfHeight
            model: root.forecastModel
            todayIndex: 0
            textColor: root.weatherTextColor
            secondaryTextColor: root.weatherSecondaryColor
            accentColor: root.weatherAccentColor
            precipColor: root.weatherPrecipColor
            Accessible.name: root.textAccessibleForecast
        }

        Rectangle {
            y: largeView.halfHeight - 8
            width: largeView.width
            height: 1
            z: 1
            color: root.weatherSubtleColor
            opacity: 0.5
            Accessible.ignored: true
        }
    }

    // ===== 视图：加载骨架（无数据时） =====
    Item {
        anchors.fill: parent
        visible: root.showSkeleton

        ColumnLayout {
            anchors.fill: parent
            spacing: 8

            Text {
                Layout.fillWidth: true
                text: root.status === "locating" ? root.textLocating : root.textLoading
                color: root.weatherSecondaryColor
                font: DTK.fontManager.t7
                elide: Text.ElideRight
                maximumLineCount: 1
                textFormat: Text.PlainText
            }

            RowLayout {
                Layout.fillWidth: true
                spacing: 10

                Rectangle {
                    Layout.preferredWidth: 44
                    Layout.preferredHeight: 44
                    radius: 10
                    color: root.weatherSubtleColor
                    opacity: 0.35
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 30
                    radius: 8
                    color: root.weatherSubtleColor
                    opacity: 0.35
                }
            }

            Rectangle {
                Layout.fillWidth: true
                Layout.preferredHeight: 14
                radius: 7
                color: root.weatherSubtleColor
                opacity: 0.28
            }

            Rectangle {
                Layout.preferredWidth: root.width * 0.6
                Layout.preferredHeight: 12
                radius: 6
                color: root.weatherSubtleColor
                opacity: 0.22
            }

            Item {
                Layout.fillHeight: true
            }
        }

        // 骨架呼吸动画：只动透明度，不触发重排；不可见时不运行。
        SequentialAnimation on opacity {
            running: root.showSkeleton
            loops: Animation.Infinite
            NumberAnimation { from: 0.65; to: 1.0; duration: 900; easing.type: Easing.InOutQuad }
            NumberAnimation { from: 1.0; to: 0.65; duration: 900; easing.type: Easing.InOutQuad }
        }
    }

    // ===== 视图：错误态（无数据 + 失败） =====
    Item {
        anchors.fill: parent
        visible: root.showError

        ColumnLayout {
            anchors.fill: parent
            spacing: 6

            Item {
                Layout.fillHeight: true
            }

            Image {
                Layout.alignment: Qt.AlignHCenter
                Layout.preferredWidth: 44
                Layout.preferredHeight: 44
                source: "icons/cloudy.svg"
                sourceSize: Qt.size(44, 44)
                fillMode: Image.PreserveAspectFit
                smooth: true
                opacity: 0.8
                Accessible.ignored: true
            }

            Text {
                Layout.fillWidth: true
                text: root.errorText
                color: root.weatherTextColor
                font: DTK.fontManager.t7
                horizontalAlignment: Text.AlignHCenter
                wrapMode: Text.Wrap
                maximumLineCount: 2
                elide: Text.ElideRight
                textFormat: Text.PlainText
            }

            Text {
                Layout.fillWidth: true
                text: root.textRetry
                color: root.weatherAccentColor
                font.family: DTK.fontManager.t8.family
                font.pixelSize: DTK.fontManager.t8.pixelSize
                font.underline: true
                horizontalAlignment: Text.AlignHCenter
                elide: Text.ElideRight
                maximumLineCount: 1
                textFormat: Text.PlainText
            }

            Item {
                Layout.fillHeight: true
            }
        }
    }

    // 空数据兜底（理论上被骨架/错误态覆盖）：保持卡片不空白
    Text {
        anchors.centerIn: parent
        visible: !root.showData && !root.showSkeleton && !root.showError
        text: root.textNoDataHint
        color: root.weatherSecondaryColor
        font: DTK.fontManager.t7
        textFormat: Text.PlainText
    }
}
