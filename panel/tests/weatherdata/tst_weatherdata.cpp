// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// 天气数据层（weatherdata.js）单元测试。
//
// 直接把这个 .pragma library 脚本喂给 QJSEngine：加载前去掉 pragma 行
// （该指令只在 QML 导入时生效，QJSEngine::evaluate 不认识），其余代码原样，
// 因此测的就是组件真正使用的那份文件。所有 fixture 都是离线 JSON，
// 测试不发起任何网络请求。

#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QStringList>
#include <QTest>
#include <QVariantList>
#include <QVariantMap>

#include <QJSEngine>
#include <QJSValue>
#include <QQmlComponent>
#include <QQmlEngine>
#include <QScopedPointer>

namespace {

QString readTextFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return QString();
    return QString::fromUtf8(file.readAll());
}

QString stripLibraryPragma(QString script)
{
    static const QRegularExpression pragma(QStringLiteral("^\\s*\\.pragma\\s+library\\s*$"),
                                           QRegularExpression::MultilineOption);
    script.remove(pragma);
    return script;
}

QVariantMap mapOf(const QJSValue &value)
{
    return value.toVariant().toMap();
}

} // namespace

class TestWeatherData : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void wmoCodeMapping();
    void wmoDayNightMapping();

    void forecastUrlIsHttpsWithoutKey();
    void forecastUrlSanitizesCoordinates();

    void parseForecastFixture();
    void parseForecastToleratesMissingOptionalFields();
    void parseForecastRejectsBrokenJson();
    void parseForecastRejectsMissingRequiredFields();
    void parseForecastAcceptsVariantPayload();

    void formattingHelpers();
    void dateAndTimeHelpers();
    void freshnessHelpers();
    void networkErrorClassification();

    void coordinateValidation();
    void coordinateSanitization();

    void parseRegionsFixture();
    void parseRegionOptionsAcceptsHostList();
    void regionOptionsFromHostContract();
    void parseRegionsRejectsBadDocuments();
    void regionLookupAndLabels();
    void resolveRegionManual();
    void resolveRegionAutomatic();
    void resolveRegionFallback();

    void nearestRegionPicksClosestAndRespectsThreshold();
    void coordinateLabelFormatting();
    void currentLocationLabelComposition();
    void locationDescriptionHelpers();
    void currentLocationLabelFiltersFallbackMarkers();
    void locationSourceLabelsAreFiltered_data();
    void locationSourceLabelsAreFiltered();
    void qmlLocationLabelBinding();
    void qmlLocationLabelFallbackBinding();
    void currentLocationUsesProductionRegions();

private:
    QJSValue call(const char *name, const QJSValueList &args = QJSValueList());
    QVariantMap callMap(const char *name, const QJSValueList &args = QJSValueList());
    QJSValue stringArg(const QString &value) const { return QJSValue(value); }

    QJSEngine m_engine;
    QString m_fixturesDir;
};

void TestWeatherData::initTestCase()
{
    const QString scriptPath = QStringLiteral(WEATHER_DATA_JS);
    QVERIFY2(QFile::exists(scriptPath), qPrintable(scriptPath));

    QJSValue result = m_engine.evaluate(stripLibraryPragma(readTextFile(scriptPath)),
                                        QStringLiteral("weatherdata.js"));
    QVERIFY2(!result.isError(), qPrintable(result.toString()));

    m_fixturesDir = QStringLiteral(FIXTURES_DIR);
    QVERIFY(QFile::exists(m_fixturesDir));
}

QJSValue TestWeatherData::call(const char *name, const QJSValueList &args)
{
    QJSValue fn = m_engine.globalObject().property(QString::fromLatin1(name));
    if (!fn.isCallable())
        return QJSValue(QJSValue::UndefinedValue);
    return fn.call(args);
}

QVariantMap TestWeatherData::callMap(const char *name, const QJSValueList &args)
{
    return mapOf(call(name, args));
}

void TestWeatherData::wmoCodeMapping()
{
    const auto kind = [this](int code, bool day) {
        return call("weatherKind", { QJSValue(code), QJSValue(day) }).toString();
    };

    QCOMPARE(kind(0, true), QStringLiteral("clear"));
    QCOMPARE(kind(1, true), QStringLiteral("partly-cloudy"));
    QCOMPARE(kind(2, true), QStringLiteral("partly-cloudy"));
    QCOMPARE(kind(3, true), QStringLiteral("cloudy"));
    QCOMPARE(kind(45, true), QStringLiteral("fog"));
    QCOMPARE(kind(48, true), QStringLiteral("fog"));
    QCOMPARE(kind(51, true), QStringLiteral("drizzle"));
    QCOMPARE(kind(53, true), QStringLiteral("drizzle"));
    QCOMPARE(kind(55, true), QStringLiteral("drizzle"));
    QCOMPARE(kind(56, true), QStringLiteral("sleet"));
    QCOMPARE(kind(57, true), QStringLiteral("sleet"));
    QCOMPARE(kind(61, true), QStringLiteral("rain"));
    QCOMPARE(kind(63, true), QStringLiteral("rain"));
    QCOMPARE(kind(65, true), QStringLiteral("rain"));
    QCOMPARE(kind(66, true), QStringLiteral("sleet"));
    QCOMPARE(kind(67, true), QStringLiteral("sleet"));
    QCOMPARE(kind(71, true), QStringLiteral("snow"));
    QCOMPARE(kind(73, true), QStringLiteral("snow"));
    QCOMPARE(kind(75, true), QStringLiteral("snow"));
    QCOMPARE(kind(77, true), QStringLiteral("snow"));
    QCOMPARE(kind(80, true), QStringLiteral("rain"));
    QCOMPARE(kind(81, true), QStringLiteral("rain"));
    QCOMPARE(kind(82, true), QStringLiteral("rain"));
    QCOMPARE(kind(85, true), QStringLiteral("snow"));
    QCOMPARE(kind(86, true), QStringLiteral("snow"));
    QCOMPARE(kind(95, true), QStringLiteral("thunderstorm"));
    QCOMPARE(kind(96, true), QStringLiteral("thunderstorm"));
    QCOMPARE(kind(99, true), QStringLiteral("thunderstorm"));

    // 未知/缺失天气码按“阴”处理，界面永远有图标可用。
    QCOMPARE(kind(-1, true), QStringLiteral("cloudy"));
    QCOMPARE(kind(42, true), QStringLiteral("cloudy"));
    QCOMPARE(call("weatherKind", { QJSValue(QJSValue::NullValue), QJSValue(true) }).toString(),
             QStringLiteral("cloudy"));
    QCOMPARE(call("weatherKind", { stringArg(QStringLiteral("rain")), QJSValue(true) }).toString(),
             QStringLiteral("cloudy"));
}

void TestWeatherData::wmoDayNightMapping()
{
    QCOMPARE(call("weatherKind", { QJSValue(0), QJSValue(false) }).toString(),
             QStringLiteral("clear-night"));
    QCOMPARE(call("weatherKind", { QJSValue(1), QJSValue(false) }).toString(),
             QStringLiteral("partly-cloudy-night"));
    // 2/3 码没有单独夜景，全天复用多云/阴图标。
    QCOMPARE(call("weatherKind", { QJSValue(2), QJSValue(false) }).toString(),
             QStringLiteral("partly-cloudy"));
    QCOMPARE(call("weatherKind", { QJSValue(3), QJSValue(false) }).toString(),
             QStringLiteral("cloudy"));
    // isDay 缺省视为白天（与 parseForecast 的默认行为一致）。
    QCOMPARE(call("weatherKind", { QJSValue(0) }).toString(), QStringLiteral("clear"));
}

void TestWeatherData::forecastUrlIsHttpsWithoutKey()
{
    const QString url = call("buildForecastUrl", { QJSValue(39.9042), QJSValue(116.4074) })
                            .toString();
    QVERIFY2(url.startsWith(QStringLiteral("https://api.open-meteo.com/v1/forecast?")),
             qPrintable(url));
    QVERIFY(url.contains(QStringLiteral("latitude=39.9042")));
    QVERIFY(url.contains(QStringLiteral("longitude=116.4074")));
    QVERIFY(url.contains(QStringLiteral("timezone=auto")));
    QVERIFY(url.contains(QStringLiteral("forecast_days=7")));
    QVERIFY(url.contains(QStringLiteral("current=temperature_2m,relative_humidity_2m,"
                                        "apparent_temperature,is_day,weather_code,"
                                        "wind_speed_10m,precipitation")));
    QVERIFY(url.contains(QStringLiteral("daily=weather_code,temperature_2m_max,"
                                        "temperature_2m_min,precipitation_probability_max,"
                                        "sunrise,sunset")));
    // 开放接口无 key：任何 api_key / apikey / token 参数都视为回归。
    QVERIFY(!url.contains(QStringLiteral("api_key"), Qt::CaseInsensitive));
    QVERIFY(!url.contains(QStringLiteral("apikey"), Qt::CaseInsensitive));
    QVERIFY(!url.contains(QStringLiteral("token"), Qt::CaseInsensitive));
    QVERIFY(!url.contains(QStringLiteral("http://"), Qt::CaseInsensitive));
}

void TestWeatherData::forecastUrlSanitizesCoordinates()
{
    // 越界坐标必须回退北京，而不是把 999 发给服务端。
    QString url = call("buildForecastUrl", { QJSValue(999.0), QJSValue(999.0) }).toString();
    QVERIFY(url.contains(QStringLiteral("latitude=39.9042")));
    QVERIFY(url.contains(QStringLiteral("longitude=116.4074")));

    url = call("buildForecastUrl", { QJSValue(-91.0), QJSValue(0) }).toString();
    QVERIFY(url.contains(QStringLiteral("latitude=39.9042")));

    url = call("buildForecastUrl", { QJSValue(0), QJSValue(181.0) }).toString();
    QVERIFY(url.contains(QStringLiteral("longitude=116.4074")));
}

void TestWeatherData::parseForecastFixture()
{
    const QString json = readTextFile(m_fixturesDir + QStringLiteral("/forecast-ok.json"));
    QVERIFY(!json.isEmpty());

    const QVariantMap result = callMap("parseForecast", { stringArg(json) });
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), true);

    const QVariantMap data = result.value(QStringLiteral("data")).toMap();
    QCOMPARE(data.value(QStringLiteral("timezone")).toString(), QStringLiteral("Asia/Shanghai"));

    const QVariantMap units = data.value(QStringLiteral("units")).toMap();
    QCOMPARE(units.value(QStringLiteral("temperature")).toString(), QStringLiteral("°C"));
    QCOMPARE(units.value(QStringLiteral("wind")).toString(), QStringLiteral("km/h"));

    const QVariantMap current = data.value(QStringLiteral("current")).toMap();
    QCOMPARE(current.value(QStringLiteral("temperature")).toDouble(), 21.4);
    QCOMPARE(current.value(QStringLiteral("apparentTemperature")).toDouble(), 20.9);
    QCOMPARE(current.value(QStringLiteral("humidity")).toDouble(), 45.0);
    QCOMPARE(current.value(QStringLiteral("weatherCode")).toInt(), 0);
    QCOMPARE(current.value(QStringLiteral("kind")).toString(), QStringLiteral("clear"));
    QCOMPARE(current.value(QStringLiteral("isDay")).toBool(), true);
    QCOMPARE(current.value(QStringLiteral("windSpeed")).toDouble(), 12.3);
    QCOMPARE(current.value(QStringLiteral("time")).toString(), QStringLiteral("2025-01-01T13:30"));

    const QVariantList days = data.value(QStringLiteral("days")).toList();
    QCOMPARE(days.size(), 7);
    const QVariantMap first = days.first().toMap();
    QCOMPARE(first.value(QStringLiteral("date")).toString(), QStringLiteral("2025-01-01"));
    QCOMPARE(first.value(QStringLiteral("weatherCode")).toInt(), 0);
    QCOMPARE(first.value(QStringLiteral("kind")).toString(), QStringLiteral("clear"));
    QCOMPARE(first.value(QStringLiteral("tempMax")).toDouble(), 8.2);
    QCOMPARE(first.value(QStringLiteral("tempMin")).toDouble(), -3.4);
    QCOMPARE(first.value(QStringLiteral("precipProbability")).toInt(), 0);
    QCOMPARE(first.value(QStringLiteral("sunrise")).toString(), QStringLiteral("2025-01-01T07:35"));
    QCOMPARE(first.value(QStringLiteral("sunset")).toString(), QStringLiteral("2025-01-01T16:59"));

    const QVariantMap last = days.last().toMap();
    QCOMPARE(last.value(QStringLiteral("date")).toString(), QStringLiteral("2025-01-07"));
    QCOMPARE(last.value(QStringLiteral("weatherCode")).toInt(), 95);
    QCOMPARE(last.value(QStringLiteral("kind")).toString(), QStringLiteral("thunderstorm"));
}

void TestWeatherData::parseForecastToleratesMissingOptionalFields()
{
    const QString json = readTextFile(m_fixturesDir + QStringLiteral("/forecast-missing-fields.json"));
    QVERIFY(!json.isEmpty());

    const QVariantMap result = callMap("parseForecast", { stringArg(json) });
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), true);
    const QVariantMap data = result.value(QStringLiteral("data")).toMap();
    const QVariantMap current = data.value(QStringLiteral("current")).toMap();

    // 夜间 + 基本晴：即使缺湿度/风速/体感，也必须仍可渲染。
    QCOMPARE(current.value(QStringLiteral("kind")).toString(),
             QStringLiteral("partly-cloudy-night"));
    QCOMPARE(current.value(QStringLiteral("isDay")).toBool(), false);
    QVERIFY(current.value(QStringLiteral("humidity")).isNull());
    QVERIFY(current.value(QStringLiteral("windSpeed")).isNull());
    QVERIFY(current.value(QStringLiteral("apparentTemperature")).isNull());
    QCOMPARE(data.value(QStringLiteral("timezone")).toString(), QStringLiteral("Europe/Berlin"));

    const QVariantList days = data.value(QStringLiteral("days")).toList();
    QCOMPARE(days.size(), 2);
    const QVariantMap first = days.first().toMap();
    QCOMPARE(first.value(QStringLiteral("weatherCode")).toInt(), -1);
    QCOMPARE(first.value(QStringLiteral("kind")).toString(), QStringLiteral("cloudy"));
    QVERIFY(first.value(QStringLiteral("precipProbability")).isNull());
    QCOMPARE(first.value(QStringLiteral("sunrise")).toString(), QString());
    QCOMPARE(days.last().toMap().value(QStringLiteral("sunset")).toString(), QString());
}

void TestWeatherData::parseForecastRejectsBrokenJson()
{
    QVariantMap result = callMap("parseForecast", { stringArg(QStringLiteral("{broken")) });
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(result.value(QStringLiteral("error")).toString(), QStringLiteral("json"));

    const QString broken = readTextFile(m_fixturesDir + QStringLiteral("/forecast-broken.json"));
    result = callMap("parseForecast", { stringArg(broken) });
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(result.value(QStringLiteral("error")).toString(), QStringLiteral("json"));

    // 顶层是数组/字符串同样视为坏数据。
    result = callMap("parseForecast", { stringArg(QStringLiteral("[]")) });
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), false);
}

void TestWeatherData::parseForecastRejectsMissingRequiredFields()
{
    QVariantMap result = callMap("parseForecast", { stringArg(QStringLiteral("{}")) });
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), false);

    result = callMap("parseForecast",
                     { stringArg(QStringLiteral("{\"daily\":{\"time\":[\"2025-01-01\"]}}")) });
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), false);

    result = callMap(
        "parseForecast",
        { stringArg(QStringLiteral("{\"current\":{\"temperature_2m\":12},"
                                  "\"daily\":{\"time\":[]}}")) });
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), false);

    const QString noDays = readTextFile(m_fixturesDir + QStringLiteral("/forecast-no-days.json"));
    result = callMap("parseForecast", { stringArg(noDays) });
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(result.value(QStringLiteral("error")).toString(), QStringLiteral("json"));
}

void TestWeatherData::parseForecastAcceptsVariantPayload()
{
    // 宿主 Network.getJson 交来的是已解析的 QVariant 对象，不是字符串。
    const QByteArray raw = readTextFile(m_fixturesDir + QStringLiteral("/forecast-ok.json"))
                               .toUtf8();
    const QVariantMap payload = QJsonDocument::fromJson(raw).object().toVariantMap();
    const QVariantMap result = callMap("parseForecast", { m_engine.toScriptValue(payload) });
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), true);
    const QVariantMap data = result.value(QStringLiteral("data")).toMap();
    QCOMPARE(data.value(QStringLiteral("days")).toList().size(), 7);
    QCOMPARE(data.value(QStringLiteral("current")).toMap()
                 .value(QStringLiteral("temperature")).toDouble(),
             21.4);
}

void TestWeatherData::formattingHelpers()
{
    QCOMPARE(call("formatTemperature", { QJSValue(21.4) }).toString(), QStringLiteral("21"));
    QCOMPARE(call("formatTemperature", { QJSValue(21.5) }).toString(), QStringLiteral("22"));
    QCOMPARE(call("formatTemperature", { QJSValue(-3.4) }).toString(), QStringLiteral("-3"));
    QCOMPARE(call("formatTemperature", { QJSValue(QJSValue::NullValue) }).toString(),
             QStringLiteral("--"));
    QCOMPARE(call("formatTemperature", { stringArg(QStringLiteral("x")) }).toString(),
             QStringLiteral("--"));

    // <10 km/h 保留一位小数，>=10 取整，避免数字宽度抖动。
    QCOMPARE(call("formatWindSpeed", { QJSValue(3.24) }).toString(), QStringLiteral("3.2"));
    QCOMPARE(call("formatWindSpeed", { QJSValue(9.96) }).toString(), QStringLiteral("10"));
    QCOMPARE(call("formatWindSpeed", { QJSValue(12.6) }).toString(), QStringLiteral("13"));
    QCOMPARE(call("formatWindSpeed", { QJSValue(QJSValue::NullValue) }).toString(),
             QStringLiteral("--"));

    QCOMPARE(call("formatPercent", { QJSValue(-5) }).toString(), QStringLiteral("0"));
    QCOMPARE(call("formatPercent", { QJSValue(42.4) }).toString(), QStringLiteral("42"));
    QCOMPARE(call("formatPercent", { QJSValue(150) }).toString(), QStringLiteral("100"));
    QCOMPARE(call("formatPercent", { QJSValue(QJSValue::NullValue) }).toString(),
             QStringLiteral("--"));
}

void TestWeatherData::dateAndTimeHelpers()
{
    // 2025-01-01 是周三，getUTCDay 语义 0=周日。
    QCOMPARE(call("weekdayIndex", { stringArg(QStringLiteral("2025-01-01")) }).toInt(), 3);
    QCOMPARE(call("weekdayIndex", { stringArg(QStringLiteral("2025-01-05")) }).toInt(), 0);
    QCOMPARE(call("weekdayIndex", { stringArg(QStringLiteral("2025-01-07T12:00")) }).toInt(), 2);
    QCOMPARE(call("weekdayIndex", { stringArg(QStringLiteral("bad")) }).toInt(), -1);
    QCOMPARE(call("weekdayIndex", { QJSValue(QJSValue::NullValue) }).toInt(), -1);

    QCOMPARE(call("shortDate", { stringArg(QStringLiteral("2025-12-31")) }).toString(),
             QStringLiteral("12/31"));
    QCOMPARE(call("shortDate", { stringArg(QStringLiteral("2025-01-01")) }).toString(),
             QStringLiteral("1/1"));
    QCOMPARE(call("shortDate", { stringArg(QStringLiteral("")) }).toString(), QString());

    QCOMPARE(call("timeOfDay", { stringArg(QStringLiteral("2025-01-01T05:07")) }).toString(),
             QStringLiteral("05:07"));
    QCOMPARE(call("timeOfDay", { stringArg(QStringLiteral("05:07")) }).toString(),
             QStringLiteral("05:07"));
    QCOMPARE(call("timeOfDay", { stringArg(QStringLiteral("2025-01-01")) }).toString(), QString());
}

void TestWeatherData::freshnessHelpers()
{
    const double fetched = 1735689600000.0; // 2025-01-01T00:00:00Z
    const double now = fetched + 15 * 60 * 1000;

    QCOMPARE(call("minutesAgo", { QJSValue(fetched), QJSValue(now) }).toInt(), 15);
    // 时钟回拨时显示 0 分钟前而不是负数。
    QCOMPARE(call("minutesAgo", { QJSValue(now), QJSValue(fetched) }).toInt(), 0);
    QCOMPARE(call("minutesAgo", { QJSValue(0), QJSValue(now) }).toInt(), -1);
    QCOMPARE(call("minutesAgo", { QJSValue(QJSValue::NullValue), QJSValue(now) }).toInt(), -1);

    // 无数据不算过期，由“无数据”状态单独表达。
    QCOMPARE(call("isStale", { QJSValue(0), QJSValue(now), QJSValue(900000) }).toBool(), false);
    QCOMPARE(call("isStale", { QJSValue(fetched), QJSValue(now), QJSValue(900000) }).toBool(),
             false);
    QCOMPARE(call("isStale", { QJSValue(fetched), QJSValue(now), QJSValue(840000) }).toBool(),
             true);
}

void TestWeatherData::networkErrorClassification()
{
    QCOMPARE(call("classifyNetworkError", { stringArg(QStringLiteral("timeout")), QJSValue(0) })
                 .toString(),
             QStringLiteral("timeout"));
    QCOMPARE(call("classifyNetworkError", { stringArg(QStringLiteral("http-503")), QJSValue(0) })
                 .toString(),
             QStringLiteral("http"));
    QCOMPARE(call("classifyNetworkError", { stringArg(QStringLiteral("")), QJSValue(404) })
                 .toString(),
             QStringLiteral("http"));
    QCOMPARE(call("classifyNetworkError",
                  { stringArg(QStringLiteral("json-parse")), QJSValue(200) })
                 .toString(),
             QStringLiteral("json"));
    QCOMPARE(call("classifyNetworkError",
                  { stringArg(QStringLiteral("too-large")), QJSValue(200) })
                 .toString(),
             QStringLiteral("json"));
    QCOMPARE(call("classifyNetworkError",
                  { stringArg(QStringLiteral("invalid-json")), QJSValue(200) })
                 .toString(),
             QStringLiteral("json"));
    QCOMPARE(call("classifyNetworkError", { stringArg(QStringLiteral("network")), QJSValue(0) })
                 .toString(),
             QStringLiteral("offline"));
    QCOMPARE(call("classifyNetworkError", { stringArg(QStringLiteral("unknown")), QJSValue(0) })
                 .toString(),
             QStringLiteral("offline"));

    // 被竞态取消/主动 abort 的旧请求不需要展示错误。
    QCOMPARE(call("classifyNetworkError", { stringArg(QStringLiteral("aborted")), QJSValue(0) })
                 .toString(),
             QString());
    QCOMPARE(call("classifyNetworkError", { stringArg(QStringLiteral("canceled")), QJSValue(0) })
                 .toString(),
             QString());
}

void TestWeatherData::coordinateValidation()
{
    QCOMPARE(call("isValidCoordinate", { QJSValue(39.9042), QJSValue(116.4074) }).toBool(), true);
    QCOMPARE(call("isValidCoordinate", { QJSValue(90.0), QJSValue(180.0) }).toBool(), true);
    QCOMPARE(call("isValidCoordinate", { QJSValue(-90.0), QJSValue(-180.0) }).toBool(), true);
    QCOMPARE(call("isValidCoordinate", { QJSValue(90.1), QJSValue(0) }).toBool(), false);
    QCOMPARE(call("isValidCoordinate", { QJSValue(0), QJSValue(180.1) }).toBool(), false);
    QCOMPARE(call("isValidCoordinate", { QJSValue(QJSValue::NullValue), QJSValue(0) }).toBool(),
             false);
    QCOMPARE(call("isValidCoordinate", { stringArg(QStringLiteral("")), QJSValue(0) }).toBool(),
             false);
    QCOMPARE(call("isValidCoordinate", { stringArg(QStringLiteral("39.9")),
                                         stringArg(QStringLiteral("116.4")) })
                 .toBool(),
             true);

    const QVariantMap sanitized = callMap("sanitizeCoordinates", { QJSValue(999.0), QJSValue(999.0) });
    QCOMPARE(sanitized.value(QStringLiteral("valid")).toBool(), false);
    QCOMPARE(sanitized.value(QStringLiteral("latitude")).toDouble(), 39.9042);
    QCOMPARE(sanitized.value(QStringLiteral("longitude")).toDouble(), 116.4074);

    const QVariantMap kept = callMap("sanitizeCoordinates", { QJSValue(31.23), QJSValue(121.47) });
    QCOMPARE(kept.value(QStringLiteral("valid")).toBool(), true);
    QCOMPARE(kept.value(QStringLiteral("latitude")).toDouble(), 31.23);
}

void TestWeatherData::coordinateSanitization()
{
    // 与上一条互补：这里只验证合法值原样保留（-0 不变），避免重复断言。
    const QVariantMap kept = callMap("sanitizeCoordinates", { QJSValue(-33.8688), QJSValue(151.2093) });
    QCOMPARE(kept.value(QStringLiteral("valid")).toBool(), true);
    QCOMPARE(kept.value(QStringLiteral("longitude")).toDouble(), 151.2093);
}

void TestWeatherData::parseRegionsFixture()
{
    const QString json = readTextFile(m_fixturesDir + QStringLiteral("/regions-sample.json"));
    QVERIFY(!json.isEmpty());

    const QVariantMap result = callMap("parseRegions", { stringArg(json) });
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), true);

    const QVariantList options = result.value(QStringLiteral("options")).toList();
    // 7 项里 4 项非法（越界坐标、空 ID、缺 label、缺坐标），应只保留 3 项。
    QCOMPARE(options.size(), 3);
    QCOMPARE(options.at(0).toMap().value(QStringLiteral("value")).toString(),
             QStringLiteral("auto"));
    QCOMPARE(options.at(1).toMap().value(QStringLiteral("value")).toString(),
             QStringLiteral("CN-110000"));
    QCOMPARE(options.at(2).toMap().value(QStringLiteral("value")).toString(),
             QStringLiteral("US-NYC"));
    QCOMPARE(options.at(1).toMap().value(QStringLiteral("label[en]")).toString(),
             QStringLiteral("Beijing"));
}

void TestWeatherData::parseRegionOptionsAcceptsHostList()
{
    // 宿主 WidgetHost.settingOptions 直接返回规范化后的数组（不是 JSON 文本）：
    // 天气必须能校验/过滤它，并保留 label[en]、keywords 等展示字段。
    QVariantList hostOptions;
    hostOptions << QVariantMap{{QStringLiteral("value"), QStringLiteral("auto")},
                               {QStringLiteral("label"), QStringLiteral("自动定位")}};
    hostOptions << QVariantMap{{QStringLiteral("value"), QStringLiteral("CN-110000")},
                               {QStringLiteral("label"), QStringLiteral("北京")},
                               {QStringLiteral("label[en]"), QStringLiteral("Beijing")},
                               {QStringLiteral("latitude"), 39.9042},
                               {QStringLiteral("longitude"), 116.4074},
                               {QStringLiteral("keywords"),
                                QStringList{QStringLiteral("beijing"), QStringLiteral("北京")}}};
    // 缺坐标（非 auto）与坐标越界的项必须被丢弃。
    hostOptions << QVariantMap{{QStringLiteral("value"), QStringLiteral("BAD-NO-COORD")},
                               {QStringLiteral("label"), QStringLiteral("缺坐标")}};
    hostOptions << QVariantMap{{QStringLiteral("value"), QStringLiteral("BAD-RANGE")},
                               {QStringLiteral("label"), QStringLiteral("越界")},
                               {QStringLiteral("latitude"), 200.0},
                               {QStringLiteral("longitude"), 0.0}};

    const QVariantMap result =
        callMap("parseRegionOptions", {m_engine.toScriptValue(hostOptions)});
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), true);
    const QVariantList options = result.value(QStringLiteral("options")).toList();
    QCOMPARE(options.size(), 2);
    QCOMPARE(options.at(0).toMap().value(QStringLiteral("value")).toString(),
             QStringLiteral("auto"));
    const QVariantMap beijing = options.at(1).toMap();
    QCOMPARE(beijing.value(QStringLiteral("label[en]")).toString(), QStringLiteral("Beijing"));
    QCOMPARE(beijing.value(QStringLiteral("keywords")).toStringList().size(), 2);
    QCOMPARE(beijing.value(QStringLiteral("latitude")).toDouble(), 39.9042);

    // 宿主选项直接喂给天气的拼装函数：无 Description 时应在 50 km 内取北京。
    const QJSValue optionList = m_engine.toScriptValue(options);
    QCOMPARE(call("currentLocationLabel",
                  {stringArg(QStringLiteral("当前位置")), stringArg(QString()),
                   QJSValue(39.9042), QJSValue(116.4074), optionList,
                   stringArg(QStringLiteral("zh_CN.UTF-8"))})
                 .toString(),
             QStringLiteral("当前位置 北京"));

    // 非数组输入（宿主接口缺失时 QML 拿到 null/undefined）必须安全拒绝。
    const QVariantMap invalid =
        callMap("parseRegionOptions", {QJSValue(QJSValue::NullValue)});
    QCOMPARE(invalid.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(invalid.value(QStringLiteral("error")).toString(), QStringLiteral("schema"));
    QVERIFY(invalid.value(QStringLiteral("options")).toList().isEmpty());
}

void TestWeatherData::regionOptionsFromHostContract()
{
    // QML 只负责把 WidgetHost 与实例 ID 传进来；宿主契约（参数、返回形态、
    // 异常/缺接口时的降级）由本函数兜住并由本测试固定。
    const QJSValue host = m_engine.evaluate(QStringLiteral(R"JS(
        ({
            settingOptions: function(instanceId, key) {
                if (instanceId !== "inst-1" || key !== "region")
                    return null;
                return [
                    { value: "auto", label: "自动定位" },
                    { value: "CN-110000", label: "北京", "label[en]": "Beijing",
                      latitude: 39.9042, longitude: 116.4074 }
                ];
            }
        })
    )JS"));
    QVERIFY2(!host.isError(), qPrintable(host.toString()));

    const QVariantMap hosted =
        callMap("regionOptionsFromHost", {host, stringArg(QStringLiteral("inst-1"))});
    QCOMPARE(hosted.value(QStringLiteral("ok")).toBool(), true);
    QCOMPARE(hosted.value(QStringLiteral("options")).toList().size(), 2);
    QCOMPARE(hosted.value(QStringLiteral("options")).toList().at(0).toMap()
                 .value(QStringLiteral("value")).toString(),
             QStringLiteral("auto"));

    // 实例 ID 不匹配（宿主返回 null）→ 调用方必须能识别失败并回退。
    const QVariantMap wrongInstance =
        callMap("regionOptionsFromHost", {host, stringArg(QStringLiteral("inst-2"))});
    QCOMPARE(wrongInstance.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(wrongInstance.value(QStringLiteral("error")).toString(),
             QStringLiteral("schema"));

    // 旧宿主无 settingOptions / host 为空 / 接口抛异常：一律 ok=false，不崩溃。
    const QVariantMap withoutMethod = callMap(
        "regionOptionsFromHost", {m_engine.evaluate(QStringLiteral("({})")),
                                  stringArg(QStringLiteral("inst-1"))});
    QCOMPARE(withoutMethod.value(QStringLiteral("ok")).toBool(), false);
    const QVariantMap nullHost =
        callMap("regionOptionsFromHost",
                {QJSValue(QJSValue::NullValue), stringArg(QStringLiteral("inst-1"))});
    QCOMPARE(nullHost.value(QStringLiteral("ok")).toBool(), false);
    const QJSValue throwingHost = m_engine.evaluate(QStringLiteral(
        "({ settingOptions: function() { throw new Error('boom') } })"));
    const QVariantMap thrown =
        callMap("regionOptionsFromHost", {throwingHost, stringArg(QStringLiteral("inst-1"))});
    QCOMPARE(thrown.value(QStringLiteral("ok")).toBool(), false);

    // 宿主返回空列表（schema 未加载/非 enum）→ ok=false + empty。
    const QJSValue emptyHost = m_engine.evaluate(QStringLiteral(
        "({ settingOptions: function() { return [] } })"));
    const QVariantMap empty =
        callMap("regionOptionsFromHost", {emptyHost, stringArg(QStringLiteral("inst-1"))});
    QCOMPARE(empty.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(empty.value(QStringLiteral("error")).toString(), QStringLiteral("empty"));
}

void TestWeatherData::parseRegionsRejectsBadDocuments()
{
    QVariantMap result = callMap("parseRegions", { stringArg(QStringLiteral("{")) });
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(result.value(QStringLiteral("error")).toString(), QStringLiteral("json"));
    QVERIFY(result.value(QStringLiteral("options")).toList().isEmpty());

    result = callMap("parseRegions", { stringArg(QStringLiteral("[]")) });
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), false);

    result = callMap("parseRegions", { stringArg(QStringLiteral("{\"options\":[]}")) });
    QCOMPARE(result.value(QStringLiteral("ok")).toBool(), false);
    QCOMPARE(result.value(QStringLiteral("error")).toString(), QStringLiteral("empty"));
}

void TestWeatherData::regionLookupAndLabels()
{
    const QString json = readTextFile(m_fixturesDir + QStringLiteral("/regions-sample.json"));
    const QVariantMap parsed = callMap("parseRegions", { stringArg(json) });
    const QJSValue options = m_engine.toScriptValue(parsed.value(QStringLiteral("options")));

    const QVariantMap beijing =
        call("findRegion", { options, stringArg(QStringLiteral("CN-110000")) }).toVariant().toMap();
    QCOMPARE(beijing.value(QStringLiteral("latitude")).toDouble(), 39.9042);

    QVERIFY(call("findRegion", { options, stringArg(QStringLiteral("NOPE")) }).isNull());
    QVERIFY(call("findRegion", { QJSValue(QJSValue::NullValue),
                                 stringArg(QStringLiteral("CN-110000")) })
                .isNull());
    QVERIFY(call("findRegion", { options, QJSValue(QJSValue::NullValue) }).isNull());

    const QJSValue beijingJs = m_engine.toScriptValue(beijing);
    QCOMPARE(call("regionLabel", { beijingJs, stringArg(QStringLiteral("zh_CN.UTF-8")) })
                 .toString(),
             QStringLiteral("北京"));
    QCOMPARE(call("regionLabel", { beijingJs, stringArg(QStringLiteral("en_US")) }).toString(),
             QStringLiteral("Beijing"));
    // 没有英文名时回退中文。
    const QJSValue noEnglish =
        m_engine.toScriptValue(QVariantMap{ { QStringLiteral("label"), QStringLiteral("某地") } });
    QCOMPARE(call("regionLabel", { noEnglish, stringArg(QStringLiteral("en_US")) }).toString(),
             QStringLiteral("某地"));

    const QVariantList keywords =
        call("regionKeywords", { beijingJs }).toVariant().toList();
    QVERIFY(keywords.contains(QStringLiteral("beijing")));
    QVERIFY(keywords.contains(QStringLiteral("北京")));
    QVERIFY(call("regionKeywords", { QJSValue(QJSValue::NullValue) }).toVariant().toList().isEmpty());
}

void TestWeatherData::resolveRegionManual()
{
    const QVariantMap beijing = QVariantMap{
        { QStringLiteral("value"), QStringLiteral("CN-110000") },
        { QStringLiteral("label"), QStringLiteral("北京") },
        { QStringLiteral("label[en]"), QStringLiteral("Beijing") },
        { QStringLiteral("latitude"), 39.9042 },
        { QStringLiteral("longitude"), 116.4074 }
    };
    const QJSValue option = m_engine.toScriptValue(beijing);

    // 手动地区完全不依赖定位：即使授权被拒/定位失败也照常使用坐标。
    const QVariantMap locationDenied = QVariantMap{
        { QStringLiteral("available"), true },
        { QStringLiteral("allowed"), false },
        { QStringLiteral("error"), QStringLiteral("permission-denied") }
    };
    const QVariantMap result = callMap("resolveRegion",
                                       { stringArg(QStringLiteral("CN-110000")), option,
                                         m_engine.toScriptValue(locationDenied) });
    QCOMPARE(result.value(QStringLiteral("mode")).toString(), QStringLiteral("manual"));
    QCOMPARE(result.value(QStringLiteral("useLocation")).toBool(), false);
    QCOMPARE(result.value(QStringLiteral("needsLocationRequest")).toBool(), false);
    QCOMPARE(result.value(QStringLiteral("fallback")).toBool(), false);
    QCOMPARE(result.value(QStringLiteral("latitude")).toDouble(), 39.9042);
    QCOMPARE(result.value(QStringLiteral("longitude")).toDouble(), 116.4074);
    QCOMPARE(result.value(QStringLiteral("label")).toString(), QStringLiteral("北京"));

    // 手动手册里坐标非法/null → 北京兜底，reason 明确指出是地区项问题。
    const QJSValue badOption = m_engine.toScriptValue(
        QVariantMap{ { QStringLiteral("value"), QStringLiteral("BAD") },
                     { QStringLiteral("label"), QStringLiteral("坏地区") },
                     { QStringLiteral("latitude"), 999.0 },
                     { QStringLiteral("longitude"), 999.0 } });
    const QVariantMap bad = callMap("resolveRegion",
                                    { stringArg(QStringLiteral("BAD")), badOption,
                                      m_engine.toScriptValue(locationDenied) });
    QCOMPARE(bad.value(QStringLiteral("mode")).toString(), QStringLiteral("default"));
    QCOMPARE(bad.value(QStringLiteral("fallback")).toBool(), true);
    QCOMPARE(bad.value(QStringLiteral("reason")).toString(),
             QStringLiteral("invalid-region"));
    QCOMPARE(bad.value(QStringLiteral("latitude")).toDouble(), 39.9042);
}

void TestWeatherData::resolveRegionAutomatic()
{
    const QVariantMap location = QVariantMap{
        { QStringLiteral("available"), true },
        { QStringLiteral("allowed"), true },
        { QStringLiteral("hasLocation"), true },
        { QStringLiteral("loading"), false },
        { QStringLiteral("location"), QVariantMap{ { QStringLiteral("latitude"), 31.2304 },
                                                   { QStringLiteral("longitude"), 121.4737 } } }
    };

    QVariantMap result = callMap("resolveRegion",
                                 { stringArg(QStringLiteral("auto")), QJSValue(QJSValue::NullValue),
                                   m_engine.toScriptValue(location) });
    QCOMPARE(result.value(QStringLiteral("mode")).toString(), QStringLiteral("location"));
    QCOMPARE(result.value(QStringLiteral("useLocation")).toBool(), true);
    QCOMPARE(result.value(QStringLiteral("needsLocationRequest")).toBool(), false);
    QCOMPARE(result.value(QStringLiteral("labelKey")).toString(), QStringLiteral("current"));
    QCOMPARE(result.value(QStringLiteral("latitude")).toDouble(), 31.2304);

    // 自动定位请求中：pending，需要调用方发起 Location.refresh()。
    const QVariantMap pendingState = QVariantMap{
        { QStringLiteral("available"), true },
        { QStringLiteral("allowed"), true },
        { QStringLiteral("loading"), true },
        { QStringLiteral("hasLocation"), false }
    };
    result = callMap("resolveRegion",
                     { stringArg(QStringLiteral("auto")), QJSValue(QJSValue::NullValue),
                       m_engine.toScriptValue(pendingState) });
    QCOMPARE(result.value(QStringLiteral("mode")).toString(), QStringLiteral("pending"));
    QCOMPARE(result.value(QStringLiteral("needsLocationRequest")).toBool(), true);
    QCOMPARE(result.value(QStringLiteral("latitude")).toDouble(), 39.9042);
}

void TestWeatherData::nearestRegionPicksClosestAndRespectsThreshold()
{
    const QString json = readTextFile(m_fixturesDir + QStringLiteral("/regions-sample.json"));
    const QVariantMap parsed = callMap("parseRegions", { stringArg(json) });
    const QJSValue options = m_engine.toScriptValue(parsed.value(QStringLiteral("options")));

    const QJSValue nearest = call("nearestRegion",
                                  { options, QJSValue(39.9042), QJSValue(116.4074) });
    QCOMPARE(nearest.toVariant().toMap().value(QStringLiteral("value")).toString(),
             QStringLiteral("CN-110000"));
    QCOMPARE(nearest.toVariant().toMap().value(QStringLiteral("label")).toString(),
             QStringLiteral("北京"));

    // 北京城郊（约 70 km）超出默认 50 km 阈值：宁可显示坐标，也不硬安城市名。
    QVERIFY(call("nearestRegion", { options, QJSValue(40.55), QJSValue(116.5) }).isNull());
    // 放开阈值后同一坐标能命中北京，证明限制来自阈值而非坐标校验。
    QCOMPARE(call("nearestRegion", { options, QJSValue(40.55), QJSValue(116.5),
                                     QJSValue(100.0) })
                 .toVariant().toMap().value(QStringLiteral("value")).toString(),
             QStringLiteral("CN-110000"));
    // 上海离 fixture 里的北京/纽约都超过 50 km。
    QVERIFY(call("nearestRegion", { options, QJSValue(31.2304), QJSValue(121.4737) }).isNull());
    // 缺坐标/非法坐标/空地区库都必须安全返回 null。
    QVERIFY(call("nearestRegion", { options, QJSValue(999.0), QJSValue(999.0) }).isNull());
    QVERIFY(call("nearestRegion", { QJSValue(QJSValue::NullValue),
                                    QJSValue(39.9042), QJSValue(116.4074) })
                .isNull());
    QVERIFY(call("nearestRegion", { options, QJSValue(39.9042), QJSValue(116.4074),
                                    QJSValue(-1.0) })
                .isNull());
}

void TestWeatherData::coordinateLabelFormatting()
{
    const auto format = [this](double latitude, double longitude) {
        return call("formatCoordinateLabel",
                    { QJSValue(latitude), QJSValue(longitude) }).toString();
    };
    QCOMPARE(format(39.9042, 116.4074), QStringLiteral("39.90°N, 116.41°E"));
    QCOMPARE(format(-33.8688, 151.2093), QStringLiteral("33.87°S, 151.21°E"));
    QCOMPARE(format(40.7143, -74.006), QStringLiteral("40.71°N, 74.01°W"));
    QCOMPARE(format(0.0, 0.0), QStringLiteral("0.00°N, 0.00°E"));
    QCOMPARE(format(91.0, 0.0), QString());
    QCOMPARE(format(0.0, 181.0), QString());
}

void TestWeatherData::currentLocationLabelComposition()
{
    const auto compose = [this](const QString &prefix, const QString &description,
                                double latitude, double longitude,
                                const QVariantList &regionOptions,
                                const QString &localeName) {
        return call("currentLocationLabel",
                    { stringArg(prefix), stringArg(description),
                      QJSValue(latitude), QJSValue(longitude),
                      m_engine.toScriptValue(regionOptions), stringArg(localeName) })
            .toString();
    };

    const QVariantMap beijing = QVariantMap{
        { QStringLiteral("value"), QStringLiteral("CN-110000") },
        { QStringLiteral("label"), QStringLiteral("北京") },
        { QStringLiteral("label[en]"), QStringLiteral("Beijing") },
        { QStringLiteral("latitude"), 39.9042 },
        { QStringLiteral("longitude"), 116.4074 }
    };
    const QVariantMap newYork = QVariantMap{
        { QStringLiteral("value"), QStringLiteral("US-NYC") },
        { QStringLiteral("label"), QStringLiteral("纽约") },
        { QStringLiteral("label[en]"), QStringLiteral("New York") },
        { QStringLiteral("latitude"), 40.7143 },
        { QStringLiteral("longitude"), -74.006 }
    };
    const QVariantList options = { beijing, newYork };

    // 1) 有 Description：原样优先（即使离线地区库也命中），空白折叠。
    QCOMPARE(compose(QStringLiteral("当前位置"), QStringLiteral("  Beijing,   China "),
                     39.9042, 116.4074, options, QStringLiteral("zh_CN")),
             QStringLiteral("当前位置 Beijing, China"));
    // 2) 无 Description：离线最近地区（本地化 label）。
    QCOMPARE(compose(QStringLiteral("当前位置"), QString(), 39.9042, 116.4074,
                     options, QStringLiteral("zh_CN")),
             QStringLiteral("当前位置 北京"));
    QCOMPARE(compose(QStringLiteral("当前位置"), QStringLiteral("   "), 39.9042, 116.4074,
                     options, QStringLiteral("en_US")),
             QStringLiteral("当前位置 Beijing"));
    // 3) 无 Description 且超出最近地区阈值：退化到格式化坐标。
    QCOMPARE(compose(QStringLiteral("当前位置"), QString(), 31.2304, 121.4737,
                     options, QStringLiteral("zh_CN")),
             QStringLiteral("当前位置 31.23°N, 121.47°E"));
    // 4) 坐标也非法（理论上不应发生）：仍返回非空前缀，绝不空白。
    QCOMPARE(compose(QStringLiteral("当前位置"), QString(), 999.0, 999.0,
                     QVariantList{}, QStringLiteral("zh_CN")),
             QStringLiteral("当前位置"));
    // 5) 前缀为空时只返回地名/坐标，不产生前导空格。
    QCOMPARE(compose(QString(), QString(), 39.9042, 116.4074, options,
                     QStringLiteral("zh_CN")),
             QStringLiteral("北京"));
}

void TestWeatherData::locationDescriptionHelpers()
{
    // 归一化只折叠空白、不改写内容（真实地名里的括号/逗号必须保持原样）。
    QCOMPARE(call("normalizedLocationDescription",
                  { stringArg(QStringLiteral("  Beijing,\n\t China  ")) }).toString(),
             QStringLiteral("Beijing, China"));
    QCOMPARE(call("normalizedLocationDescription",
                  { stringArg(QStringLiteral("  A  (B)  C  ")) }).toString(),
             QStringLiteral("A (B) C"));
    QCOMPARE(call("normalizedLocationDescription", { stringArg(QStringLiteral("   ")) }).toString(),
             QString());
    QCOMPARE(call("normalizedLocationDescription",
                  { QJSValue(QJSValue::NullValue) }).toString(), QString());
    QCOMPARE(call("normalizedLocationDescription",
                  { QJSValue(QJSValue::UndefinedValue) }).toString(), QString());
    QCOMPARE(call("normalizedLocationDescription", { QJSValue(42) }).toString(), QString());

    // GeoClue 实测标记及大小写/来源串/多余空白变体。
    QVERIFY(call("isLocationFallbackDescription",
                 { stringArg(QStringLiteral("ipf fallback (from WiFi data)")) }).toBool());
    QVERIFY(call("isLocationFallbackDescription",
                 { stringArg(QStringLiteral("IPF fallback (from 3GPP + WiFi data)")) }).toBool());
    QVERIFY(call("isLocationFallbackDescription",
                 { stringArg(QStringLiteral("  ipf   Fallback  (from   WiFi   data)  ")) })
                .toBool());
    QVERIFY(!call("isLocationFallbackDescription", { stringArg(QString()) }).toBool());
    QVERIFY(!call("isLocationFallbackDescription",
                  { QJSValue(QJSValue::NullValue) }).toBool());
    // 普通地名（含 Fallback 单词但没有机器标记结构）不能误杀。
    QVERIFY(!call("isLocationFallbackDescription",
                  { stringArg(QStringLiteral("Fallback City")) }).toBool());
    QVERIFY(!call("isLocationFallbackDescription",
                  { stringArg(QStringLiteral("Fallback City, USA")) }).toBool());

    QVERIFY(call("hasUsableLocationDescription",
                 { stringArg(QStringLiteral("Beijing, China")) }).toBool());
    QVERIFY(call("hasUsableLocationDescription",
                 { stringArg(QStringLiteral("Fallback City")) }).toBool());
    QVERIFY(!call("hasUsableLocationDescription",
                  { stringArg(QStringLiteral("  ipf fallback (from WiFi data) ")) }).toBool());
    QVERIFY(!call("hasUsableLocationDescription", { stringArg(QStringLiteral("   ")) }).toBool());
    QVERIFY(!call("hasUsableLocationDescription",
                  { QJSValue(QJSValue::NullValue) }).toBool());

    // GeoClue 普通定位成功时直接写入的纯数据源标签（gclue-mozilla.c 的
    // WiFi/3GPP/3GPP + WiFi/GeoIP 与 gclue-location.c 的 GPS 采样标签）：
    // 都不是地名，必须与回退标记同路径按空描述处理。
    const QStringList sourceLabels = {
        QStringLiteral("WiFi"),
        QStringLiteral("3GPP"),
        QStringLiteral("3GPP + WiFi"),
        QStringLiteral("GeoIP"),
        QStringLiteral("GPS GGA"),
        QStringLiteral("GPS RMC"),
        QStringLiteral("GPS GGA+RMC")
    };
    for (const QString &label : sourceLabels) {
        QVERIFY2(call("isLocationSourceLabel", { stringArg(label) }).toBool(),
                 qPrintable(label));
        QVERIFY2(call("isMachineLocationDescription", { stringArg(label) }).toBool(),
                 qPrintable(label));
        QVERIFY2(!call("hasUsableLocationDescription", { stringArg(label) }).toBool(),
                 qPrintable(label));
    }

    // 首尾空白、连续空白与大小写变体都由归一化 + 大小写不敏感匹配覆盖。
    const QStringList sourceLabelVariants = {
        QStringLiteral("  wifi  "),
        QStringLiteral("3gpp"),
        QStringLiteral("3GPP   +   WiFi"),
        QStringLiteral("geoip"),
        QStringLiteral("  GPS   GGA  "),
        QStringLiteral("gps rmc"),
        QStringLiteral(" GPS GGA+RMC ")
    };
    for (const QString &label : sourceLabelVariants) {
        QVERIFY2(call("isLocationSourceLabel", { stringArg(label) }).toBool(),
                 qPrintable(label));
        QVERIFY2(!call("hasUsableLocationDescription", { stringArg(label) }).toBool(),
                 qPrintable(label));
    }

    // 含数据源词根的真实地名不能被纯源标签规则误杀。
    const QStringList realDescriptions = {
        QStringLiteral("Beijing"),
        QStringLiteral("Fallback City"),
        QStringLiteral("Honolulu, HI"),
        QStringLiteral("Wi-Fi Cafe"),
        QStringLiteral("GPS City"),
        QStringLiteral("GeoIP City")
    };
    for (const QString &description : realDescriptions) {
        QVERIFY2(!call("isLocationSourceLabel", { stringArg(description) }).toBool(),
                 qPrintable(description));
        QVERIFY2(!call("isMachineLocationDescription", { stringArg(description) }).toBool(),
                 qPrintable(description));
        QVERIFY2(call("hasUsableLocationDescription", { stringArg(description) }).toBool(),
                 qPrintable(description));
    }
    QVERIFY(!call("isLocationSourceLabel", { stringArg(QString()) }).toBool());
    QVERIFY(!call("isMachineLocationDescription", { stringArg(QString()) }).toBool());
    QVERIFY(call("isMachineLocationDescription",
                 { stringArg(QStringLiteral("ipf fallback (from WiFi data)")) }).toBool());
}

void TestWeatherData::currentLocationLabelFiltersFallbackMarkers()
{
    const QVariantMap beijing = QVariantMap{
        { QStringLiteral("value"), QStringLiteral("CN-110000") },
        { QStringLiteral("label"), QStringLiteral("北京") },
        { QStringLiteral("label[en]"), QStringLiteral("Beijing") },
        { QStringLiteral("latitude"), 39.9042 },
        { QStringLiteral("longitude"), 116.4074 }
    };
    const QVariantList options = { beijing };
    const auto compose = [this](const QString &prefix, const QString &description,
                                double latitude, double longitude,
                                const QVariantList &regionOptions,
                                const QString &localeName) {
        return call("currentLocationLabel",
                    { stringArg(prefix), stringArg(description),
                      QJSValue(latitude), QJSValue(longitude),
                      m_engine.toScriptValue(regionOptions), stringArg(localeName) })
            .toString();
    };

    // 实测机器标记：有 50 km 内地区时输出地区名，绝不原样显示标记。
    QCOMPARE(compose(QStringLiteral("当前位置"), QStringLiteral("ipf fallback (from WiFi data)"),
                     39.9042, 116.4074, options, QStringLiteral("zh_CN")),
             QStringLiteral("当前位置 北京"));
    // 大小写 + 来源串 + 多余空白变体同样按空描述处理。
    QCOMPARE(compose(QStringLiteral("当前位置"),
                     QStringLiteral("  IPF   fallback  (from   3GPP + WiFi   data)  "),
                     39.9042, 116.4074, options, QStringLiteral("zh_CN")),
             QStringLiteral("当前位置 北京"));
    // 英文 locale 取英文地区名。
    QCOMPARE(compose(QStringLiteral("当前位置"), QStringLiteral("ipf fallback (from WiFi data)"),
                     39.9042, 116.4074, options, QStringLiteral("en_US")),
             QStringLiteral("当前位置 Beijing"));
    // 50 km 内无地区（太平洋）：退化到格式化坐标，仍不输出标记原文。
    QCOMPARE(compose(QStringLiteral("当前位置"), QStringLiteral("ipf fallback (from WiFi data)"),
                     0.0, -160.0, options, QStringLiteral("zh_CN")),
             QStringLiteral("当前位置 0.00°N, 160.00°W"));
    // 地区库未加载/为空：同一标记 → 坐标兜底。
    QCOMPARE(compose(QStringLiteral("当前位置"), QStringLiteral("ipf fallback (from WiFi data)"),
                     39.9042, 116.4074, QVariantList{}, QStringLiteral("zh_CN")),
             QStringLiteral("当前位置 39.90°N, 116.41°E"));
    // 含 Fallback 单词的真实地名仍原样优先（只折叠空白）。
    QCOMPARE(compose(QStringLiteral("当前位置"), QStringLiteral("Fallback City"),
                     39.9042, 116.4074, options, QStringLiteral("zh_CN")),
             QStringLiteral("当前位置 Fallback City"));
    QCOMPARE(compose(QStringLiteral("当前位置"),
                     QStringLiteral("  Fallback   City,   USA  "),
                     39.9042, 116.4074, options, QStringLiteral("zh_CN")),
             QStringLiteral("当前位置 Fallback City, USA"));
    // 前缀为空时同样不产生前导空格。
    QCOMPARE(compose(QString(), QStringLiteral("ipf fallback (from WiFi data)"),
                     39.9042, 116.4074, options, QStringLiteral("zh_CN")),
             QStringLiteral("北京"));
}

void TestWeatherData::locationSourceLabelsAreFiltered_data()
{
    QTest::addColumn<QString>("description");
    QTest::addColumn<QString>("localeName");
    QTest::addColumn<double>("latitude");
    QTest::addColumn<double>("longitude");
    QTest::addColumn<bool>("withRegions");
    QTest::addColumn<QString>("expectedLabel");
    QTest::addColumn<bool>("expectedUsable");
    QTest::addColumn<bool>("expectedMachine");

    const auto addMachineRow = [](const char *name, const QString &description,
                                  const QString &localeName, double latitude,
                                  double longitude, bool withRegions,
                                  const QString &expectedLabel) {
        QTest::newRow(name) << description << localeName << latitude << longitude
                            << withRegions << expectedLabel << false << true;
    };
    const auto addRealRow = [](const char *name, const QString &description,
                               const QString &expectedLabel) {
        QTest::newRow(name) << description << QStringLiteral("zh_CN")
                            << 39.9042 << 116.4074 << true << expectedLabel
                            << true << false;
    };

    // 七种纯数据源标签：有 50 km 内地区（北京）时显示地区名，绝不显示标签。
    addMachineRow("wifi", QStringLiteral("WiFi"), QStringLiteral("zh_CN"),
                  39.9042, 116.4074, true, QStringLiteral("当前位置 北京"));
    addMachineRow("3gpp", QStringLiteral("3GPP"), QStringLiteral("zh_CN"),
                  39.9042, 116.4074, true, QStringLiteral("当前位置 北京"));
    addMachineRow("3gpp-wifi", QStringLiteral("3GPP + WiFi"), QStringLiteral("zh_CN"),
                  39.9042, 116.4074, true, QStringLiteral("当前位置 北京"));
    addMachineRow("geoip", QStringLiteral("GeoIP"), QStringLiteral("zh_CN"),
                  39.9042, 116.4074, true, QStringLiteral("当前位置 北京"));
    addMachineRow("gps-gga", QStringLiteral("GPS GGA"), QStringLiteral("zh_CN"),
                  39.9042, 116.4074, true, QStringLiteral("当前位置 北京"));
    addMachineRow("gps-rmc", QStringLiteral("GPS RMC"), QStringLiteral("zh_CN"),
                  39.9042, 116.4074, true, QStringLiteral("当前位置 北京"));
    addMachineRow("gps-gga-rmc", QStringLiteral("GPS GGA+RMC"), QStringLiteral("zh_CN"),
                  39.9042, 116.4074, true, QStringLiteral("当前位置 北京"));

    // 空白与大小写变体：归一化 + 大小写不敏感，同样不泄露标签原文。
    addMachineRow("wifi-trimmed", QStringLiteral("  wifi  "), QStringLiteral("zh_CN"),
                  39.9042, 116.4074, true, QStringLiteral("当前位置 北京"));
    addMachineRow("3gpp-wifi-spaced", QStringLiteral("3GPP   +   WiFi"),
                  QStringLiteral("zh_CN"), 39.9042, 116.4074, true,
                  QStringLiteral("当前位置 北京"));
    addMachineRow("gps-gga-spaced", QStringLiteral("  GPS   GGA  "),
                  QStringLiteral("zh_CN"), 39.9042, 116.4074, true,
                  QStringLiteral("当前位置 北京"));
    // 英文 locale 下走英文地区名，仍不显示标签。
    addMachineRow("wifi-en", QStringLiteral("WiFi"), QStringLiteral("en_US"),
                  39.9042, 116.4074, true, QStringLiteral("当前位置 Beijing"));

    // 地区库未加载或 50 km 内无地区：纯源标签退到格式化坐标，不显示标签，
    // 也不只剩空泛的「当前位置」。
    addMachineRow("wifi-no-regions", QStringLiteral("WiFi"), QStringLiteral("zh_CN"),
                  39.9042, 116.4074, false,
                  QStringLiteral("当前位置 39.90°N, 116.41°E"));
    addMachineRow("gps-gga-rmc-offshore", QStringLiteral("GPS GGA+RMC"),
                  QStringLiteral("zh_CN"), 0.0, -160.0, true,
                  QStringLiteral("当前位置 0.00°N, 160.00°W"));

    // 真实描述（包括含数据源词根的地名）不误杀，仍原样优先。
    addRealRow("real-beijing", QStringLiteral("Beijing"),
               QStringLiteral("当前位置 Beijing"));
    addRealRow("real-fallback-city", QStringLiteral("Fallback City"),
               QStringLiteral("当前位置 Fallback City"));
    addRealRow("real-honolulu", QStringLiteral("Honolulu, HI"),
               QStringLiteral("当前位置 Honolulu, HI"));
    addRealRow("real-wifi-cafe", QStringLiteral("Wi-Fi Cafe"),
               QStringLiteral("当前位置 Wi-Fi Cafe"));
    addRealRow("real-gps-city", QStringLiteral("GPS City"),
               QStringLiteral("当前位置 GPS City"));
}

void TestWeatherData::locationSourceLabelsAreFiltered()
{
    QFETCH(QString, description);
    QFETCH(QString, localeName);
    QFETCH(double, latitude);
    QFETCH(double, longitude);
    QFETCH(bool, withRegions);
    QFETCH(QString, expectedLabel);
    QFETCH(bool, expectedUsable);
    QFETCH(bool, expectedMachine);

    // 谓词与展示层共用同一口径：纯源标签 usable=false / machine=true。
    QCOMPARE(call("hasUsableLocationDescription", { stringArg(description) }).toBool(),
             expectedUsable);
    QCOMPARE(call("isMachineLocationDescription", { stringArg(description) }).toBool(),
             expectedMachine);

    QVariantList options;
    if (withRegions) {
        options.append(QVariantMap{
            { QStringLiteral("value"), QStringLiteral("CN-110000") },
            { QStringLiteral("label"), QStringLiteral("北京") },
            { QStringLiteral("label[en]"), QStringLiteral("Beijing") },
            { QStringLiteral("latitude"), 39.9042 },
            { QStringLiteral("longitude"), 116.4074 }
        });
    }

    QCOMPARE(call("currentLocationLabel",
                  { stringArg(QStringLiteral("当前位置")), stringArg(description),
                    QJSValue(latitude), QJSValue(longitude),
                    m_engine.toScriptValue(options), stringArg(localeName) }).toString(),
             expectedLabel);
}

void TestWeatherData::qmlLocationLabelBinding()
{
    // 真实 QML 绑定：weatherdata.js 通过 import 加载，placeText 依赖 description/
    // regionOptions/locale/坐标；任一属性变化都必须重新求值，且引号、逗号、度分
    // 符号在 QML 字符串里不被二次转义。
    QQmlEngine engine;
    QQmlComponent component(&engine,
                           QUrl::fromLocalFile(QStringLiteral(LOCATION_LABEL_QML)));
    QVERIFY2(!component.isError(), qPrintable(component.errorString()));
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));

    // 与 main.qml 一致：前缀是已翻译的“当前位置”，坐标来自定位结果。
    object->setProperty("prefix", QStringLiteral("当前位置"));
    object->setProperty("latitude", 39.9042);
    object->setProperty("longitude", 116.4074);

    // 初始：无描述、无地区库 → 坐标兜底。
    QCOMPARE(object->property("placeText").toString(),
             QStringLiteral("当前位置 39.90°N, 116.41°E"));

    // Description 到达（GeoClue LocationUpdated）→ 绑定重新求值。
    object->setProperty("description", QStringLiteral("Beijing, China"));
    QCOMPARE(object->property("placeText").toString(),
             QStringLiteral("当前位置 Beijing, China"));

    // 描述为空、地区库加载完成 → 最近地区；切到英文 locale → 英文 label。
    object->setProperty("description", QString());
    QVariantList options;
    options.append(QVariantMap{
        { QStringLiteral("value"), QStringLiteral("CN-110000") },
        { QStringLiteral("label"), QStringLiteral("北京") },
        { QStringLiteral("label[en]"), QStringLiteral("Beijing") },
        { QStringLiteral("latitude"), 39.9042 },
        { QStringLiteral("longitude"), 116.4074 }
    });
    object->setProperty("regionOptions", options);
    QCOMPARE(object->property("placeText").toString(), QStringLiteral("当前位置 北京"));
    object->setProperty("localeName", QStringLiteral("en_US"));
    QCOMPARE(object->property("placeText").toString(), QStringLiteral("当前位置 Beijing"));

    // 地区库为空且坐标合法 → 坐标；坐标非法 → 仍只有前缀（不空白）。
    object->setProperty("regionOptions", QVariantList{});
    QCOMPARE(object->property("placeText").toString(),
             QStringLiteral("当前位置 39.90°N, 116.41°E"));
    object->setProperty("latitude", 999.0);
    QCOMPARE(object->property("placeText").toString(), QStringLiteral("当前位置"));
}

void TestWeatherData::qmlLocationLabelFallbackBinding()
{
    // 机器标记链路同样走真实 QML 绑定：description 变化必须触发 placeText
    // 重算；usableDescription 对应 main.qml 的 hasDescription，机器标记为
    // false 时 main.qml 会加载地区库（本夹具固定该判定）。
    QQmlEngine engine;
    QQmlComponent component(&engine,
                           QUrl::fromLocalFile(QStringLiteral(LOCATION_LABEL_QML)));
    QVERIFY2(!component.isError(), qPrintable(component.errorString()));
    QScopedPointer<QObject> object(component.create());
    QVERIFY2(object, qPrintable(component.errorString()));

    object->setProperty("prefix", QStringLiteral("当前位置"));
    object->setProperty("latitude", 39.9042);
    object->setProperty("longitude", 116.4074);
    QVariantList options;
    options.append(QVariantMap{
        { QStringLiteral("value"), QStringLiteral("CN-110000") },
        { QStringLiteral("label"), QStringLiteral("北京") },
        { QStringLiteral("label[en]"), QStringLiteral("Beijing") },
        { QStringLiteral("latitude"), 39.9042 },
        { QStringLiteral("longitude"), 116.4074 }
    });
    object->setProperty("regionOptions", options);

    // 无描述：地区库兜底，不需要“加载地区库”标记。
    QCOMPARE(object->property("placeText").toString(), QStringLiteral("当前位置 北京"));
    QCOMPARE(object->property("usableDescription").toBool(), false);
    QCOMPARE(object->property("machineDescription").toBool(), false);

    // 实测机器标记 → 绑定重算为地区名；usableDescription=false 正是 main.qml
    // 触发 ensureRegionOptions 的条件。
    object->setProperty("description", QStringLiteral("ipf fallback (from WiFi data)"));
    QCOMPARE(object->property("placeText").toString(), QStringLiteral("当前位置 北京"));
    QCOMPARE(object->property("usableDescription").toBool(), false);
    QCOMPARE(object->property("machineDescription").toBool(), true);

    // 大小写/空白变体同样过滤（绑定随 description 更新重新求值）。
    object->setProperty("description",
                        QStringLiteral("  IPF   fallback (from  3GPP + WiFi  data) "));
    QCOMPARE(object->property("placeText").toString(), QStringLiteral("当前位置 北京"));
    QCOMPARE(object->property("usableDescription").toBool(), false);
    QCOMPARE(object->property("machineDescription").toBool(), true);

    // 普通定位成功的纯数据源标签：与回退标记同路径，usable=false 会让
    // main.qml 加载地区库；绑定逐项更新并重算。
    const QStringList sourceLabels = {
        QStringLiteral("WiFi"),
        QStringLiteral("3GPP"),
        QStringLiteral("3GPP + WiFi"),
        QStringLiteral("GeoIP"),
        QStringLiteral("GPS GGA"),
        QStringLiteral("GPS RMC"),
        QStringLiteral("GPS GGA+RMC"),
        QStringLiteral("  gps   gga  ")
    };
    for (const QString &sourceLabel : sourceLabels) {
        object->setProperty("description", sourceLabel);
        QVERIFY2(object->property("placeText").toString()
                     == QStringLiteral("当前位置 北京"),
                 qPrintable(sourceLabel));
        QCOMPARE(object->property("usableDescription").toBool(), false);
        QCOMPARE(object->property("machineDescription").toBool(), true);
    }

    // 地区库缺失时同一标记退到格式化坐标，而不是显示标记原文。
    object->setProperty("regionOptions", QVariantList{});
    QCOMPARE(object->property("placeText").toString(),
             QStringLiteral("当前位置 39.90°N, 116.41°E"));

    // 真实地名（含 Fallback 单词）→ 原样优先，usableDescription=true
    // （main.qml 因此不会额外加载地区库）。
    object->setProperty("description", QStringLiteral("  Fallback   City  "));
    QCOMPARE(object->property("placeText").toString(),
             QStringLiteral("当前位置 Fallback City"));
    QCOMPARE(object->property("usableDescription").toBool(), true);
    QCOMPARE(object->property("machineDescription").toBool(), false);

    // 含数据源词根的真实地名同样不被误判为机器描述。
    object->setProperty("description", QStringLiteral("Wi-Fi Cafe"));
    QCOMPARE(object->property("placeText").toString(),
             QStringLiteral("当前位置 Wi-Fi Cafe"));
    QCOMPARE(object->property("usableDescription").toBool(), true);
    QCOMPARE(object->property("machineDescription").toBool(), false);

    // 描述清空（LocationUpdated 回退为无描述）→ 绑定再次走坐标兜底。
    object->setProperty("description", QString());
    QCOMPARE(object->property("placeText").toString(),
             QStringLiteral("当前位置 39.90°N, 116.41°E"));
    QCOMPARE(object->property("usableDescription").toBool(), false);
    QCOMPARE(object->property("machineDescription").toBool(), false);
}

void TestWeatherData::currentLocationUsesProductionRegions()
{
    // 用随包发布的真实 regions.json 验证离线兜底链路（不联网、不读系统位置）：
    // 北京/深圳坐标应落到对应地区，远海坐标应退到格式化坐标。
    QFile file(QStringLiteral(WEATHER_REGIONS_JSON));
    QVERIFY2(file.open(QIODevice::ReadOnly), qPrintable(file.fileName()));
    const QJSValue parsed = call("parseRegions", { stringArg(QString::fromUtf8(file.readAll())) });
    QVERIFY(parsed.isObject());
    QCOMPARE(parsed.property(QStringLiteral("ok")).toBool(), true);
    const QJSValue options = parsed.property(QStringLiteral("options"));
    QVERIFY(options.isArray());

    const auto label = [this, options](const char *description, double latitude,
                                       double longitude) {
        return call("currentLocationLabel",
                    { stringArg(QStringLiteral("当前位置")), stringArg(QString::fromUtf8(description)),
                      QJSValue(latitude), QJSValue(longitude), options,
                      stringArg(QStringLiteral("zh_CN")) }).toString();
    };

    QCOMPARE(label("", 39.9042, 116.4074), QStringLiteral("当前位置 北京"));
    QCOMPARE(label("", 22.5431, 114.0579), QStringLiteral("当前位置 深圳"));
    // GeoClue 机器回退标记按空描述处理：区县库兜底而不是显示标记原文。
    QCOMPARE(label("ipf fallback (from WiFi data)", 39.9042, 116.4074),
             QStringLiteral("当前位置 北京"));
    QCOMPARE(label("IPF fallback (from 3GPP + WiFi data)", 22.5431, 114.0579),
             QStringLiteral("当前位置 深圳"));
    // 普通定位成功时 GeoClue 直接写入的纯数据源标签，同样按空描述兜底：
    // 有 50 km 内地区时给地区名，否则给格式化坐标，绝不显示标签原文。
    QCOMPARE(label("WiFi", 39.9042, 116.4074), QStringLiteral("当前位置 北京"));
    QCOMPARE(label("GPS GGA", 22.5431, 114.0579), QStringLiteral("当前位置 深圳"));
    QCOMPARE(label("GeoIP", 0.0, -160.0), QStringLiteral("当前位置 0.00°N, 160.00°W"));
    // 含数据源词根的真实描述不被纯源标签规则误杀。
    QCOMPARE(label("Wi-Fi Cafe", 39.9042, 116.4074),
             QStringLiteral("当前位置 Wi-Fi Cafe"));
    QCOMPARE(label("GPS City", 0.0, -160.0), QStringLiteral("当前位置 GPS City"));
    // 太平洋深处：50 km 内无地区 → 坐标，而不是空白。
    const QString offshore = label("", 0.0, -160.0);
    QVERIFY2(offshore.startsWith(QStringLiteral("当前位置 0.00°N")),
             qPrintable(offshore));
    // 机器标记 + 海上坐标：格式化坐标兜底，仍不泄露内部标记。
    QCOMPARE(label("ipf fallback (from WiFi data)", 0.0, -160.0),
             QStringLiteral("当前位置 0.00°N, 160.00°W"));
    // 有描述时永远优先，不被地区库覆盖。
    QCOMPARE(label("Honolulu, HI", 0.0, -160.0), QStringLiteral("当前位置 Honolulu, HI"));
}

void TestWeatherData::resolveRegionFallback()
{
    const auto resolve = [this](const QVariantMap &state) {
        return callMap("resolveRegion",
                       { stringArg(QStringLiteral("auto")), QJSValue(QJSValue::NullValue),
                         m_engine.toScriptValue(state) });
    };

    // 未授权 / 用户取消 / 超时 / 明确失败 → 北京兜底，并给出可展示的 reason。
    QVariantMap result = resolve(QVariantMap{
        { QStringLiteral("available"), true },
        { QStringLiteral("allowed"), false },
        { QStringLiteral("error"), QStringLiteral("permission-denied") }
    });
    QCOMPARE(result.value(QStringLiteral("mode")).toString(), QStringLiteral("default"));
    QCOMPARE(result.value(QStringLiteral("fallback")).toBool(), true);
    QCOMPARE(result.value(QStringLiteral("reason")).toString(), QStringLiteral("denied"));
    QCOMPARE(result.value(QStringLiteral("latitude")).toDouble(), 39.9042);
    QCOMPARE(result.value(QStringLiteral("longitude")).toDouble(), 116.4074);

    result = resolve(QVariantMap{ { QStringLiteral("available"), true },
                                  { QStringLiteral("allowed"), false },
                                  { QStringLiteral("error"), QStringLiteral("cancelled") } });
    QCOMPARE(result.value(QStringLiteral("reason")).toString(), QStringLiteral("denied"));

    result = resolve(QVariantMap{ { QStringLiteral("available"), true },
                                  { QStringLiteral("allowed"), true },
                                  { QStringLiteral("error"), QStringLiteral("timeout") } });
    QCOMPARE(result.value(QStringLiteral("mode")).toString(), QStringLiteral("default"));
    QCOMPARE(result.value(QStringLiteral("reason")).toString(), QStringLiteral("timeout"));
    QCOMPARE(result.value(QStringLiteral("useLocation")).toBool(), false);
    QCOMPARE(result.value(QStringLiteral("latitude")).toDouble(), 39.9042);
    QCOMPARE(result.value(QStringLiteral("longitude")).toDouble(), 116.4074);

    result = resolve(QVariantMap{ { QStringLiteral("available"), true },
                                  { QStringLiteral("allowed"), true },
                                  { QStringLiteral("error"), QStringLiteral("failed") } });
    QCOMPARE(result.value(QStringLiteral("mode")).toString(), QStringLiteral("default"));
    QCOMPARE(result.value(QStringLiteral("reason")).toString(), QStringLiteral("failed"));
    QCOMPARE(result.value(QStringLiteral("useLocation")).toBool(), false);

    // 宿主没有 Location 单例（老版本/裁剪构建）：同样兜底而不是卡在加载态。
    result = resolve(QVariantMap{ { QStringLiteral("available"), false } });
    QCOMPARE(result.value(QStringLiteral("mode")).toString(), QStringLiteral("default"));
    QCOMPARE(result.value(QStringLiteral("reason")).toString(), QStringLiteral("unavailable"));

    // 空 regionValue 等价于 auto，避免脏配置把卡片打成无数据。
    result = callMap("resolveRegion",
                     { stringArg(QString()), QJSValue(QJSValue::NullValue),
                       m_engine.toScriptValue(QVariantMap{ { QStringLiteral("available"), false } }) });
    QCOMPARE(result.value(QStringLiteral("mode")).toString(), QStringLiteral("default"));
}

QTEST_GUILESS_MAIN(TestWeatherData)

#include "tst_weatherdata.moc"
