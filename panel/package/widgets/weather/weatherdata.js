// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

// 天气小组件的纯数据层：WMO 天气码映射、Open-Meteo 请求 URL 与响应解析、
// 数值/时间格式化、地区库解析与定位方案裁决。
//
// 本文件刻意不依赖任何 QML 对象（无 Qt、无宿主单例），只做数据变换，
// 便于在 QJSEngine 里以 fixture 直接单测（见 panel/tests/weatherdata）。
// 所有坐标都会经过 isValidCoordinate() 范围校验，非法值回退北京。

.pragma library

// 北京：定位不可用（未授权/超时/失败/取消）时的兜底位置。
var BEIJING_LATITUDE = 39.9042
var BEIJING_LONGITUDE = 116.4074

// 定位方案（resolveRegion 的 mode）。
var MODE_MANUAL = "manual"     // 手动地区：完全不依赖定位授权
var MODE_LOCATION = "location" // 自动定位且已有坐标
var MODE_PENDING = "pending"   // 自动定位，请求中/尚未返回
var MODE_DEFAULT = "default"   // 自动定位不可用，回退北京

// 请求失败分类（宿主 Network 错误码 → 上层四类）
var ERROR_OFFLINE = "offline"
var ERROR_HTTP = "http"
var ERROR_JSON = "json"
var ERROR_TIMEOUT = "timeout"

// WMO 天气码 → 内部天气种类（kind）。完整映射表：
//   0 晴；1 基本晴；2 多云；3 阴；45/48 雾；
//   51/53/55 毛毛雨；56/57 冻毛毛雨；
//   61/63/65 雨；66/67 冻雨（雨夹雪）；71/73/75 雪；77 雪粒；
//   80/81/82 阵雨；85/86 阵雪；95 雷暴；96/99 雷暴伴冰雹。
// 未识别/缺失的码一律按"阴"处理，保证界面永远有图标可显示。
function weatherKind(code, isDay) {
    // JS 的 Number(null) === 0，若不先挡住 null/undefined/空串，
    // 缺失天气码会被误判成“晴”。缺失一律按“阴”展示。
    if (code === null || code === undefined || code === "")
        return "cloudy"
    var c = Number(code)
    if (!isFinite(c) || isNaN(c))
        return "cloudy"
    var day = isDay !== false
    if (c === 0)
        return day ? "clear" : "clear-night"
    if (c === 1)
        return day ? "partly-cloudy" : "partly-cloudy-night"
    if (c === 2)
        return "partly-cloudy"
    if (c === 3)
        return "cloudy"
    if (c === 45 || c === 48)
        return "fog"
    if (c === 56 || c === 57 || c === 66 || c === 67)
        return "sleet"
    if (c >= 51 && c <= 55)
        return "drizzle"
    if ((c >= 61 && c <= 65) || (c >= 80 && c <= 82))
        return "rain"
    if ((c >= 71 && c <= 77) || c === 85 || c === 86)
        return "snow"
    if (c >= 95 && c <= 99)
        return "thunderstorm"
    return "cloudy"
}

// 天气种类 → 图标资源（相对本目录；Image.source 相对 QML 文件解析）。
// 共 11 个天气图标 + 1 个组件图标 weather.svg，均为 24×24 手写 SVG，
// 颜色取中间明度，深/浅色主题下都能辨认（宿主也用它做主题图标回退）。
var KIND_ICONS = {
    "clear": "icons/clear-day.svg",
    "clear-night": "icons/clear-night.svg",
    "partly-cloudy": "icons/partly-cloudy.svg",
    "partly-cloudy-night": "icons/partly-cloudy-night.svg",
    "cloudy": "icons/cloudy.svg",
    "fog": "icons/fog.svg",
    "drizzle": "icons/drizzle.svg",
    "rain": "icons/rain.svg",
    "snow": "icons/snow.svg",
    "sleet": "icons/sleet.svg",
    "thunderstorm": "icons/thunderstorm.svg"
}

function iconForKind(kind) {
    return KIND_ICONS[kind] ? KIND_ICONS[kind] : KIND_ICONS["cloudy"]
}

function isFiniteNumber(value) {
    if (value === null || value === undefined || value === "")
        return false
    var n = Number(value)
    return isFinite(n) && !isNaN(n)
}

function round1(value) {
    return Math.round(Number(value) * 10) / 10
}

// 经纬度合法性：数值、有限、纬度 [-90,90]、经度 [-180,180]。
// 0,0 在数学上合法（几内亚湾），此处不特殊处理；只有越界/空/非数才判非法。
function isValidCoordinate(latitude, longitude) {
    if (!isFiniteNumber(latitude) || !isFiniteNumber(longitude))
        return false
    var lat = Number(latitude)
    var lon = Number(longitude)
    return lat >= -90 && lat <= 90 && lon >= -180 && lon <= 180
}

// 非法坐标回退北京，valid 标记是否发生过回退，供调用方决定是否提示。
function sanitizeCoordinates(latitude, longitude) {
    if (isValidCoordinate(latitude, longitude))
        return { latitude: Number(latitude), longitude: Number(longitude), valid: true }
    return {
        latitude: BEIJING_LATITUDE,
        longitude: BEIJING_LONGITUDE,
        valid: false
    }
}

// 宿主 Network.getJson 交来的是 QJsonDocument::toVariant() 的 QVariantMap/QVariantList。
// 在 QJSEngine 里 QVariantList 不是真正的 JS Array（Array.isArray 为 false），但支持
// 下标与 length；直接按数组判定会把真实响应全部拒掉。这里先统一还原成原生 JS 结构：
// 字符串入口 JSON.parse，对象入口 JSON.stringify→JSON.parse（失败视为坏 JSON）。
function normalizeDocument(payload) {
    if (typeof payload === "string") {
        try {
            return { ok: true, value: JSON.parse(payload) }
        } catch (e) {
            return { ok: false, value: null }
        }
    }
    if (!payload || typeof payload !== "object")
        return { ok: false, value: null }
    try {
        return { ok: true, value: JSON.parse(JSON.stringify(payload)) }
    } catch (e) {
        return { ok: false, value: null }
    }
}

// 数组或类数组（QVariantList）都按列表处理；字符串不是列表。
function isArrayLike(value) {
    return !!value && typeof value === "object" && typeof value.length === "number"
}

// Open-Meteo 预报接口（https、无 key、公制）。
// timezone=auto：让接口按坐标返回带本地时区的逐日数据；
// forecast_days=7：宽版取前 3 日横排，大号取完整 7 日横排；
// current/daily 字段与 parseForecast 一一对应，改动需同步两处与 fixture。
function buildForecastUrl(latitude, longitude) {
    var coords = sanitizeCoordinates(latitude, longitude)
    return "https://api.open-meteo.com/v1/forecast"
        + "?latitude=" + coords.latitude.toFixed(4)
        + "&longitude=" + coords.longitude.toFixed(4)
        + "&current=temperature_2m,relative_humidity_2m,apparent_temperature,is_day,weather_code,wind_speed_10m,precipitation"
        + "&daily=weather_code,temperature_2m_max,temperature_2m_min,precipitation_probability_max,sunrise,sunset"
        + "&timezone=auto&forecast_days=7"
}

function arrayValue(list, index) {
    if (!isArrayLike(list) || index < 0 || index >= list.length)
        return undefined
    return list[index]
}

function numberAt(list, index) {
    var value = arrayValue(list, index)
    return isFiniteNumber(value) ? Number(value) : null
}

// 解析 Open-Meteo 响应。payload 可以是宿主 Network 交来的对象
// （QJsonDocument::toVariant 的 QVariantMap），也可以是 JSON 字符串（测试/其它来源）。
// 返回 {ok:true, data:{...}} 或 {ok:false, error:"json"}。
// 容忍缺失的可选字段（湿度/风速/降水概率等 → null），但当前温度与
// 至少一天的有效逐日数据是硬性要求，缺失即视为坏数据。
function parseForecast(payload) {
    var normalized = normalizeDocument(payload)
    if (!normalized.ok)
        return { ok: false, error: ERROR_JSON }
    var data = normalized.value
    if (!data || typeof data !== "object" || Array.isArray(data))
        return { ok: false, error: ERROR_JSON }

    var current = data.current
    if (!current || typeof current !== "object" || Array.isArray(current))
        return { ok: false, error: ERROR_JSON }
    if (!isFiniteNumber(current.temperature_2m))
        return { ok: false, error: ERROR_JSON }

    var daily = data.daily
    if (!daily || typeof daily !== "object" || !isArrayLike(daily.time))
        return { ok: false, error: ERROR_JSON }

    var days = []
    for (var i = 0; i < daily.time.length; i++) {
        var date = daily.time[i]
        if (typeof date !== "string" || date.length < 10)
            continue
        var code = numberAt(daily.weather_code, i)
        days.push({
            date: date.substring(0, 10),
            weatherCode: code === null ? -1 : code,
            kind: code === null ? "cloudy" : weatherKind(code, true),
            tempMax: numberAt(daily.temperature_2m_max, i),
            tempMin: numberAt(daily.temperature_2m_min, i),
            precipProbability: numberAt(daily.precipitation_probability_max, i),
            sunrise: stringAt(daily.sunrise, i),
            sunset: stringAt(daily.sunset, i)
        })
    }
    if (days.length === 0)
        return { ok: false, error: ERROR_JSON }

    var currentUnits = data.current_units || {}
    var currentCode = isFiniteNumber(current.weather_code) ? Number(current.weather_code) : -1
    var isDay = current.is_day === 1 || current.is_day === true
    return {
        ok: true,
        error: "",
        data: {
            timezone: typeof data.timezone === "string" ? data.timezone : "",
            units: {
                temperature: typeof currentUnits.temperature_2m === "string"
                    ? currentUnits.temperature_2m : "°C",
                wind: typeof currentUnits.wind_speed_10m === "string"
                    ? currentUnits.wind_speed_10m : "km/h"
            },
            current: {
                temperature: Number(current.temperature_2m),
                apparentTemperature: isFiniteNumber(current.apparent_temperature)
                    ? Number(current.apparent_temperature) : null,
                humidity: isFiniteNumber(current.relative_humidity_2m)
                    ? Number(current.relative_humidity_2m) : null,
                weatherCode: currentCode,
                kind: currentCode === -1 ? "cloudy" : weatherKind(currentCode, isDay),
                isDay: isDay,
                windSpeed: isFiniteNumber(current.wind_speed_10m)
                    ? Number(current.wind_speed_10m) : null,
                precipitation: isFiniteNumber(current.precipitation)
                    ? Number(current.precipitation) : null,
                time: typeof current.time === "string" ? current.time : ""
            },
            days: days
        }
    }
}

function stringAt(list, index) {
    var value = arrayValue(list, index)
    return typeof value === "string" ? value : ""
}

// —— 展示格式化（不做翻译；单位文案由 main.qml 的 qsTr 提供）——

function formatTemperature(value) {
    if (!isFiniteNumber(value))
        return "--"
    return String(Math.round(Number(value)))
}

function formatWindSpeed(value) {
    if (!isFiniteNumber(value))
        return "--"
    var n = Number(value)
    // 风速保留 1 位小数只在 <10 时有意义，之后取整避免视觉抖动
    return n >= 10 ? String(Math.round(n)) : String(round1(n))
}

function formatPercent(value) {
    if (!isFiniteNumber(value))
        return "--"
    var n = Math.round(Number(value))
    if (n < 0)
        n = 0
    if (n > 100)
        n = 100
    return String(n)
}

// "YYYY-MM-DD" → 0..6（0=周日，与 Qt Date.getDay 一致）；非法返回 -1。
// 用 Date.UTC 构造，避免宿主本地时区把日期前/后移一天。
function weekdayIndex(dateString) {
    if (typeof dateString !== "string")
        return -1
    var m = /^(\d{4})-(\d{2})-(\d{2})/.exec(dateString)
    if (!m)
        return -1
    var stamp = Date.UTC(Number(m[1]), Number(m[2]) - 1, Number(m[3]))
    var date = new Date(stamp)
    if (isNaN(date.getTime()))
        return -1
    return date.getUTCDay()
}

// "YYYY-MM-DD" → "M/D"；非法返回空串。
function shortDate(dateString) {
    if (typeof dateString !== "string")
        return ""
    var m = /^(\d{4})-(\d{2})-(\d{2})/.exec(dateString)
    if (!m)
        return ""
    return String(Number(m[2])) + "/" + String(Number(m[3]))
}

// ISO 时间（含 "YYYY-MM-DDTHH:mm" 或 "HH:mm"）→ "HH:mm"；非法返回空串。
function timeOfDay(isoString) {
    if (typeof isoString !== "string")
        return ""
    var m = /T(\d{2}):(\d{2})/.exec(isoString)
    if (!m)
        m = /^(\d{2}):(\d{2})/.exec(isoString)
    return m ? m[1] + ":" + m[2] : ""
}

// 距上次成功更新的分钟数；无数据（0/非法）返回 -1。
function minutesAgo(fetchedAt, nowMs) {
    if (!isFiniteNumber(fetchedAt) || !isFiniteNumber(nowMs))
        return -1
    var stamp = Number(fetchedAt)
    if (stamp <= 0)
        return -1
    var diff = Number(nowMs) - stamp
    if (diff < 0)
        diff = 0
    return Math.floor(diff / 60000)
}

// 数据是否已过期（超过 ttlMs）。无数据不算过期（由"无数据"状态单独表达）。
function isStale(fetchedAt, nowMs, ttlMs) {
    var minutes = minutesAgo(fetchedAt, nowMs)
    if (minutes < 0)
        return false
    return minutes * 60000 > Number(ttlMs)
}

// 宿主的 Network 错误码 → 四类展示分类。
// 返回空串表示"取消/无需展示"（被竞态取消的旧请求、主动 abort）。
function classifyNetworkError(errorCode, httpStatus) {
    var code = typeof errorCode === "string" ? errorCode : ""
    if (code === "aborted" || code === "canceled")
        return ""
    if (code === "timeout")
        return ERROR_TIMEOUT
    if (code.indexOf("http-") === 0 || code === "http")
        return ERROR_HTTP
    if (Number(httpStatus) >= 400)
        return ERROR_HTTP
    if (code === "json-parse" || code === "too-large" || code === "invalid-json")
        return ERROR_JSON
    return ERROR_OFFLINE
}

// —— 地区库（regions.json）——

// regions.json 结构：{ "version": 1, "metadata": {...}, "options": [...] }。
// 每项 {value, label, "label[en]", keywords:[...], latitude, longitude}；
// 自动项只有 {value:"auto", label, "label[en]"}。
// 解析时逐项校验：value/label 必填，非 auto 项必须有合法坐标；
// 非法项直接丢弃而不是让整个文件失败，保证单条脏数据不会清空地区库。
// 校验并归一化一组地区候选（宿主 settingOptions 直接给的数组，或
// regions.json 的 options）：丢掉缺 value/label 的项，非 auto 必须有合法坐标；
// auto 允许没有坐标。合法项原样保留（keywords、label[en] 等字段不丢）。
function parseRegionOptions(list) {
    if (!isArrayLike(list))
        return { ok: false, options: [], error: "schema" }

    var options = []
    for (var i = 0; i < list.length; i++) {
        var option = list[i]
        if (!option || typeof option !== "object")
            continue
        if (typeof option.value !== "string" || option.value.length === 0)
            continue
        if (typeof option.label !== "string" || option.label.length === 0)
            continue
        if (option.value !== "auto" && !isValidCoordinate(option.latitude, option.longitude))
            continue
        options.push(option)
    }
    return { ok: options.length > 0, options: options, error: options.length > 0 ? "" : "empty" }
}

// 宿主 WidgetHost.settingOptions 契约：可用时返回解析后的地区候选；接口缺失、
// 抛异常或返回非法列表时一律 ok=false，由 QML 安全退化为坐标显示（无本地文件
// 兜底）。独立成函数便于单测宿主参数与返回形态，避免 QML 里散落 try/catch。
function regionOptionsFromHost(host, instanceId) {
    var list = null
    try {
        if (host && typeof host.settingOptions === "function")
            list = host.settingOptions(instanceId, "region")
    } catch (e) {
        list = null
    }
    return parseRegionOptions(list)
}

function parseRegions(text) {
    var normalized = normalizeDocument(text)
    if (!normalized.ok)
        return { ok: false, options: [], error: "json" }
    var doc = normalized.value
    if (!doc || typeof doc !== "object" || !isArrayLike(doc.options))
        return { ok: false, options: [], error: "schema" }
    return parseRegionOptions(doc.options)
}

// 按稳定的地区 ID 查表；找不到返回 null。
function findRegion(options, value) {
    if (!isArrayLike(options) || typeof value !== "string")
        return null
    for (var i = 0; i < options.length; i++) {
        if (options[i] && options[i].value === value)
            return options[i]
    }
    return null
}

// 地区显示名：中文 label 为主；英文环境优先取 label[en]
// （宿主可能把本地化后 label 直接展开成 label 字段，也要兼容对象形式）。
function regionLabel(option, localeName) {
    if (!option)
        return ""
    var locale = typeof localeName === "string" ? localeName.toLowerCase() : ""
    var label = option.label
    var zh = ""
    var en = ""
    if (typeof label === "string")
        zh = label
    else if (label && typeof label === "object") {
        zh = typeof label["zh"] === "string" ? label["zh"] : ""
        en = typeof label["en"] === "string" ? label["en"] : ""
    }
    if (!en && typeof option["label[en]"] === "string")
        en = option["label[en]"]
    if (locale.indexOf("en") === 0)
        return en || zh
    return zh || en
}

function regionKeywords(option) {
    if (!option || !isArrayLike(option.keywords))
        return []
    var out = []
    for (var i = 0; i < option.keywords.length; i++) {
        if (typeof option.keywords[i] === "string" && option.keywords[i].length)
            out.push(option.keywords[i])
    }
    return out
}

// —— “当前位置”文案：描述 → 离线最近地区 → 坐标 ——
//
// GeoClue2 的 Location.Description 是可选属性（官方明确警告不可依赖：
// 并非所有定位源都会填写）。因此“当前位置 <位置>”必须自己兜底，保证
// 有描述、无描述、定位失败三态都不会只剩一个空泛的“当前位置”：
//   1. 定位服务给出的可读地名（如 "Beijing, China"）原样优先；GeoClue
//      写入的机器描述（WiFi/基站回退 IP 定位时的标记，或普通定位成功时
//      的纯数据源标签，见下）不算地名，按无描述处理；
//   2. 无描述时在内置 regions.json 中找最近地区，且距离不超过阈值——
//      完全离线、不需要 key、不引入任何反向地理编码网络服务；
//   3. 最近地区也超出阈值/地区库未就绪时，退化为格式化坐标。
// 定位失败（北京兜底）根本不会走到这里，仍显示“北京（默认）”。
var CURRENT_LOCATION_MAX_REGION_DISTANCE_KM = 50

function joinLocationLabel(prefix, value) {
    var base = typeof prefix === "string" ? prefix : ""
    var text = typeof value === "string" ? value : ""
    if (base.length === 0)
        return text
    if (text.length === 0)
        return base
    return base + " " + text
}

// —— GeoClue 机器描述过滤 ——
//
// GeoClue 会把非地名的机器信息写进 Location.Description，常见两类：
//   1. WiFi/基站源回退到 IP 定位时的溯源标记，形如
//      "<fallback> fallback (from <source> data)"：实测
//      "ipf fallback (from WiFi data)"，来源串也可能是 "3GPP + WiFi"；
//   2. 普通定位成功时的纯数据源标签，如 "WiFi"、"3GPP + WiFi"、"GeoIP"、
//      "GPS GGA"、"GPS RMC"、"GPS GGA+RMC"（GeoClue 的 Mozilla 源与
//      GPS 源直接写入）。
// 两者都不是地名，也不能靠地区库解析；展示层必须按空描述处理，让下面的
// 离线最近地区/坐标兜底接管。C++ 边界（Location.description）保持原样
// 透传，过滤只发生在展示层。
function normalizedLocationDescription(description) {
    if (typeof description !== "string")
        return ""
    return description.trim().replace(/\s+/g, " ")
}

function isLocationFallbackDescription(description) {
    var text = normalizedLocationDescription(description)
    if (text.length === 0)
        return false
    return /^[^\s()]+\s+fallback\s+\(from\s+[^()]+\s+data\)$/i.test(text)
}

// GeoClue 的纯数据源标签（大小写不敏感；空白已由归一化折叠）。
// 只枚举已知标签的完整匹配，避免把 "Wi-Fi Cafe"、"GPS City" 这类真实
// 地名误判为机器描述。
var LOCATION_SOURCE_LABELS = [
    "WiFi",
    "3GPP",
    "3GPP + WiFi",
    "GeoIP",
    "GPS GGA",
    "GPS RMC",
    "GPS GGA+RMC"
]

function isLocationSourceLabel(description) {
    var text = normalizedLocationDescription(description)
    if (text.length === 0)
        return false
    var lowered = text.toLowerCase()
    for (var i = 0; i < LOCATION_SOURCE_LABELS.length; ++i) {
        if (lowered === LOCATION_SOURCE_LABELS[i].toLowerCase())
            return true
    }
    return false
}

// 展示层唯一谓词：回退标记与纯数据源标签都表示 Description 不是地名。
// hasUsableLocationDescription 与 currentLocationLabel 共用它，避免两处
// 过滤口径漂移。
function isMachineLocationDescription(description) {
    return isLocationFallbackDescription(description)
        || isLocationSourceLabel(description)
}

function hasUsableLocationDescription(description) {
    var text = normalizedLocationDescription(description)
    return text.length > 0 && !isMachineLocationDescription(text)
}

// 两点大圆距离（km），haversine；用于离线最近地区判定。
function distanceKm(latitude1, longitude1, latitude2, longitude2) {
    var rad = Math.PI / 180
    var halfLat = (Number(latitude2) - Number(latitude1)) * rad / 2
    var halfLon = (Number(longitude2) - Number(longitude1)) * rad / 2
    var a = Math.sin(halfLat) * Math.sin(halfLat)
        + Math.cos(Number(latitude1) * rad) * Math.cos(Number(latitude2) * rad)
          * Math.sin(halfLon) * Math.sin(halfLon)
    return 2 * 6371 * Math.asin(Math.min(1, Math.sqrt(a)))
}

// nearestRegion(options, latitude, longitude[, maxDistanceKm])
// 返回地区库中离当前位置最近、且距离不超过阈值的地区项，否则 null。
// 跳过 auto 项（它没有坐标）与坐标非法的项；阈值限制是为了避免把
// 几百公里外的城市名硬安到用户头上——那种情况下坐标比错误地名诚实。
function nearestRegion(options, latitude, longitude, maxDistanceKm) {
    if (!isValidCoordinate(latitude, longitude) || !isArrayLike(options))
        return null
    var limit = isFiniteNumber(maxDistanceKm)
        ? Number(maxDistanceKm) : CURRENT_LOCATION_MAX_REGION_DISTANCE_KM
    if (limit < 0)
        return null

    var best = null
    var bestDistance = Infinity
    for (var i = 0; i < options.length; i++) {
        var option = options[i]
        if (!option || typeof option !== "object" || option.value === "auto")
            continue
        if (!isValidCoordinate(option.latitude, option.longitude))
            continue
        var distance = distanceKm(latitude, longitude, option.latitude, option.longitude)
        if (distance < bestDistance) {
            bestDistance = distance
            best = option
        }
    }
    if (!best || bestDistance > limit)
        return null
    return best
}

// 坐标兜底：十进制度 + 半球，保留两位小数（约 1 km，既不泄露过细位置
// 也足以辨认）。纬度 0 归 N、经度 0 归 E，避免出现空方向。
function formatCoordinateLabel(latitude, longitude) {
    if (!isValidCoordinate(latitude, longitude))
        return ""
    var lat = Number(latitude)
    var lon = Number(longitude)
    return Math.abs(lat).toFixed(2) + "°" + (lat < 0 ? "S" : "N") + ", "
        + Math.abs(lon).toFixed(2) + "°" + (lon < 0 ? "W" : "E")
}

// currentLocationLabel(prefix, description, latitude, longitude, options, localeName)
// 组装“当前位置 <位置>”。prefix 由 QML 传入已翻译的“当前位置”；description
// 可能为空/含多余空白/是 GeoClue 的机器回退标记或纯数据源标签；options 是
// parseRegions 的结果（可能尚未加载）。机器描述按空描述处理，继续走地区/
// 坐标兜底。
function currentLocationLabel(prefix, description, latitude, longitude, options, localeName) {
    var text = normalizedLocationDescription(description)
    if (text.length > 0 && !isMachineLocationDescription(text))
        return joinLocationLabel(prefix, text)

    var region = nearestRegion(options, latitude, longitude,
                               CURRENT_LOCATION_MAX_REGION_DISTANCE_KM)
    if (region) {
        var label = regionLabel(region, localeName)
        if (label.length > 0)
            return joinLocationLabel(prefix, label)
    }

    var coordinates = formatCoordinateLabel(latitude, longitude)
    return joinLocationLabel(prefix, coordinates)
}

// —— 定位方案裁决（纯函数，单测覆盖）——
//
// resolveRegion(regionValue, option, locationState) 统一决定"这一帧该拿哪组坐标"：
//   regionValue   设置项 region 的当前值，如 "auto" / "CN-110000"；
//   option        该值对应的地区项（含 latitude/longitude）；缺失传 null；
//   locationState Location 单例快照：
//       { available, allowed, loading, hasLocation,
//         location:{latitude,longitude}, error }
//
// 语义要点（产品要求）：
//   1. 手动地区绝不依赖定位：permission-denied/timeout/failed/allowed=false
//      都不影响手动地区渲染，也绝不向 Location 发请求；
//   2. 自动定位无授权/失败/超时/取消 → 北京兜底（fallback=true）；
//   3. 自动定位请求中 → pending，由调用方显示加载态并触发 refresh；
//   4. 非 auto 但地区项缺失/坐标非法 → 北京兜底（reason=invalid-region），
//      由调用方在地区库加载完成后再裁决，避免首次启动闪一下北京。
function resolveRegion(regionValue, option, locationState) {
    var value = typeof regionValue === "string" && regionValue.length
        ? regionValue : "auto"
    var state = locationState && typeof locationState === "object" ? locationState : {}

    var isManual = value !== "auto"
    if (isManual) {
        var label = option ? regionLabel(option, "") : ""
        if (option && isValidCoordinate(option.latitude, option.longitude)) {
            return {
                mode: MODE_MANUAL,
                value: value,
                useLocation: false,
                needsLocationRequest: false,
                latitude: Number(option.latitude),
                longitude: Number(option.longitude),
                label: label,
                labelKey: "manual",
                fallback: false,
                reason: "manual-region"
            }
        }
        return {
            mode: MODE_DEFAULT,
            value: value,
            useLocation: false,
            needsLocationRequest: false,
            latitude: BEIJING_LATITUDE,
            longitude: BEIJING_LONGITUDE,
            label: "",
            labelKey: "default",
            fallback: true,
            reason: "invalid-region"
        }
    }

    var available = state.available !== false
    var allowed = state.allowed
    var error = typeof state.error === "string" ? state.error : ""
    var denied = allowed === false || error === "permission-denied" || error === "cancelled"
    var hasLocation = state.hasLocation === true
        && state.location
        && isValidCoordinate(state.location.latitude, state.location.longitude)

    if (hasLocation && allowed !== false) {
        return {
            mode: MODE_LOCATION,
            value: value,
            useLocation: true,
            needsLocationRequest: false,
            latitude: Number(state.location.latitude),
            longitude: Number(state.location.longitude),
            label: "",
            labelKey: "current",
            fallback: false,
            reason: "location"
        }
    }

    // 没有坐标且判定为"不可用"：授权拒绝/取消/明确失败/宿主没有 Location 单例
    if (!available || denied || error === "timeout" || error === "failed" || error === "unavailable") {
        return {
            mode: MODE_DEFAULT,
            value: value,
            useLocation: false,
            needsLocationRequest: false,
            latitude: BEIJING_LATITUDE,
            longitude: BEIJING_LONGITUDE,
            label: "",
            labelKey: "default",
            fallback: true,
            reason: denied ? "denied" : (error || (available ? "missing" : "unavailable"))
        }
    }

    // 其余情况：等待 Location 返回（首次添加、重试中）
    return {
        mode: MODE_PENDING,
        value: value,
        useLocation: true,
        needsLocationRequest: true,
        latitude: BEIJING_LATITUDE,
        longitude: BEIJING_LONGITUDE,
        label: "",
        labelKey: "default",
        fallback: true,
        reason: "locating"
    }
}
