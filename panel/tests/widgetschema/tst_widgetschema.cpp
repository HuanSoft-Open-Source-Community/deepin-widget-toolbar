// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// manifest 设置 schema 的 optionsFile 能力单元测试：
//  - 正常 JSON 数组 / { "options": [...] } 两种根形态；
//  - 相对 widget 目录与 qrc ":/widgets/..."；
//  - 绝对路径、".."、反斜杠、非 .json、缺失、坏 JSON、超限一律失败；
//  - value 去重、坐标越界/半对跳过、keywords 归一化、label 本地化；
//  - 加载失败回退 inline options（设置面板不失效）；
//  - 5000 条选项上限。
// 全部使用临时目录与内嵌 qrc，不联网、不依赖面板其他模块。

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPair>
#include <QTemporaryDir>
#include <QTest>

#include <initializer_list>

#include "widgetschema.h"

namespace {

bool writeFile(const QTemporaryDir &dir, const QString &name, const QByteArray &content)
{
    QFile file(dir.filePath(name));
    if (!file.open(QIODevice::WriteOnly))
        return false;
    return file.write(content) == content.size();
}

QVariantMap firstEntry(const QVariantList &schema)
{
    return schema.isEmpty() ? QVariantMap() : schema.first().toMap();
}

QVariantMap optionByValue(const QVariantList &options, const QString &value)
{
    for (const QVariant &optionVar : options) {
        const QVariantMap option = optionVar.toMap();
        if (option.value(QStringLiteral("value")).toString() == value)
            return option;
    }
    return {};
}

QStringList g_capturedWarnings;

void captureWarnings(QtMsgType type, const QMessageLogContext &, const QString &message)
{
    if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)
        g_capturedWarnings.append(message);
}

QJsonObject schemaWithOptionsFile(const QString &optionsFile,
                                  const QJsonArray &inlineOptions = {})
{
    QJsonObject schema;
    schema.insert(QStringLiteral("key"), QStringLiteral("region"));
    schema.insert(QStringLiteral("type"), QStringLiteral("enum"));
    schema.insert(QStringLiteral("default"), QStringLiteral("auto"));
    schema.insert(QStringLiteral("searchable"), true);
    schema.insert(QStringLiteral("optionsFile"), optionsFile);
    if (!inlineOptions.isEmpty())
        schema.insert(QStringLiteral("options"), inlineOptions);
    return schema;
}

} // namespace

class TestWidgetSchema : public QObject
{
    Q_OBJECT

private slots:
    void inlineOptionsAreNormalized();
    void loadsOptionsFileArray();
    void loadsOptionsFileObjectForm();
    void localizedLabelOverridesLabel();
    void fallbackToInlineOnFailure_data();
    void fallbackToInlineOnFailure();
    void loadOptionsFileRejectsUnsafePaths_data();
    void loadOptionsFileRejectsUnsafePaths();
    void loadOptionsFileSizeLimit();
    void loadOptionsFileInvalidJson();
    void loadOptionsFileDeduplicatesAndSkipsInvalid_data();
    void loadOptionsFileDeduplicatesAndSkipsInvalid();
    void coordinateBounds_data();
    void coordinateBounds();
    void optionCountIsCapped();
    void loadsResourcePath();
    void schemaLevelMatchFieldsAreInherited();
    void loadsWeatherRegionPackage();
    void localeCandidateOrder();
    void settingsLabelFollowsLocale();
    void optionValuesKeepType();
    void selectedOptionMatchesValues();
    void builtinManifestsParseWithoutWarnings();
    void weatherRegionLocaleProbe();
};

void TestWidgetSchema::inlineOptionsAreNormalized()
{
    const QJsonArray schema = QJsonArray{
        QJsonObject{
            {QStringLiteral("key"), QStringLiteral("quality")},
            {QStringLiteral("type"), QStringLiteral("enum")},
            {QStringLiteral("default"), QStringLiteral("auto")},
            {QStringLiteral("searchable"), true},
            {QStringLiteral("matchFields"), QJsonArray{QStringLiteral("alias")}},
            {QStringLiteral("extra"), QStringLiteral("kept")},
            {QStringLiteral("options"), QJsonArray{
                QJsonObject{{QStringLiteral("value"), QStringLiteral("auto")},
                            {QStringLiteral("label"), QStringLiteral("自动")}},
                QJsonObject{{QStringLiteral("value"), QStringLiteral("high")},
                            {QStringLiteral("label"), QStringLiteral("高")},
                            {QStringLiteral("label[en]"), QStringLiteral("High")},
                            {QStringLiteral("keywords"), QStringLiteral("fast;faster")},
                            {QStringLiteral("alias"), QStringLiteral("hq")}},
                // value 缺失/为空：跳过
                QJsonObject{{QStringLiteral("label"), QStringLiteral("无效")}},
                QJsonObject{{QStringLiteral("value"), QString()}},
                // 只有一半坐标：跳过
                QJsonObject{{QStringLiteral("value"), QStringLiteral("half")},
                            {QStringLiteral("latitude"), 39.9}},
                // 越界坐标：跳过
                QJsonObject{{QStringLiteral("value"), QStringLiteral("bad")},
                            {QStringLiteral("latitude"), 91.0},
                            {QStringLiteral("longitude"), 0.0}},
            }},
        },
    };

    const QVariantList parsed = WidgetSchema::parseSettingsSchema(schema);
    QCOMPARE(static_cast<int>(parsed.size()), 1);
    const QVariantMap entry = firstEntry(parsed);
    QCOMPARE(entry.value(QStringLiteral("searchable")).toBool(), true);
    QCOMPARE(entry.value(QStringLiteral("extra")).toString(), QStringLiteral("kept"));

    const QVariantList options = entry.value(QStringLiteral("options")).toList();
    // value 为空串合法（spectrum 主题色等既有语义），不再被丢弃。
    QCOMPARE(static_cast<int>(options.size()), 3);
    QCOMPARE(options.first().toMap().value(QStringLiteral("label")).toString(),
             QStringLiteral("自动"));

    const QVariantMap high = optionByValue(options, QStringLiteral("high"));
    QCOMPARE(high.value(QStringLiteral("label[en]")).toString(), QStringLiteral("High"));
    QCOMPARE(high.value(QStringLiteral("keywords")).toStringList(),
             QStringList({QStringLiteral("fast"), QStringLiteral("faster")}));
    // schema 级 matchFields 下发到未声明的选项
    QCOMPARE(high.value(QStringLiteral("matchFields")).toStringList(),
             QStringList{QStringLiteral("alias")});
}

void TestWidgetSchema::loadsOptionsFileArray()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeFile(dir, QStringLiteral("regions.json"),
                      R"([{"value":"auto","label":"自动"},
                          {"value":"beijing","label":"北京","label[en]":"Beijing",
                           "keywords":["bj","beijing"],"latitude":39.9042,"longitude":116.4074}])"));

    // inline 选项只是回退值；文件加载成功时以文件为准
    const QJsonArray inlineOptions = QJsonArray{
        QJsonObject{{QStringLiteral("value"), QStringLiteral("inline")},
                    {QStringLiteral("label"), QStringLiteral("内嵌")}}};
    const QJsonArray schema = QJsonArray{
        schemaWithOptionsFile(QStringLiteral("regions.json"), inlineOptions)};

    const QVariantMap entry = firstEntry(WidgetSchema::parseSettingsSchema(schema, dir.path()));
    const QVariantList options = entry.value(QStringLiteral("options")).toList();
    QCOMPARE(static_cast<int>(options.size()), 2);
    QCOMPARE(options.first().toMap().value(QStringLiteral("value")).toString(),
             QStringLiteral("auto"));
    QVERIFY(optionByValue(options, QStringLiteral("inline")).isEmpty());

    const QVariantMap beijing = optionByValue(options, QStringLiteral("beijing"));
    QCOMPARE(beijing.value(QStringLiteral("latitude")).toDouble(), 39.9042);
    QCOMPARE(beijing.value(QStringLiteral("longitude")).toDouble(), 116.4074);
    QCOMPARE(beijing.value(QStringLiteral("label[en]")).toString(), QStringLiteral("Beijing"));
    QCOMPARE(beijing.value(QStringLiteral("keywords")).toStringList(),
             QStringList({QStringLiteral("bj"), QStringLiteral("beijing")}));
    QCOMPARE(entry.value(QStringLiteral("optionsFile")).toString(),
             QStringLiteral("regions.json"));
}

void TestWidgetSchema::loadsOptionsFileObjectForm()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeFile(dir, QStringLiteral("regions.json"),
                      R"({"version":1,"options":[{"value":"paris","label":"巴黎"}]})"));

    const QJsonArray schema = QJsonArray{
        schemaWithOptionsFile(QStringLiteral("regions.json"))};
    const QVariantList options = firstEntry(WidgetSchema::parseSettingsSchema(schema, dir.path()))
                                     .value(QStringLiteral("options")).toList();
    QCOMPARE(static_cast<int>(options.size()), 1);
    QCOMPARE(options.first().toMap().value(QStringLiteral("value")).toString(),
             QStringLiteral("paris"));
}

void TestWidgetSchema::localizedLabelOverridesLabel()
{
    // 固定 zh_CN：完整 locale 精确命中优先于 label[en]，不随宿主 locale 漂移。
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QJsonObject raw{
        {QStringLiteral("value"), QStringLiteral("shanghai")},
        {QStringLiteral("label"), QStringLiteral("Fallback")},
        {QStringLiteral("label[zh_CN]"), QStringLiteral("上海")},
        {QStringLiteral("label[en]"), QStringLiteral("Shanghai")},
    };
    const QByteArray content = QJsonDocument(QJsonArray{raw}).toJson();
    QVERIFY(writeFile(dir, QStringLiteral("regions.json"), content));

    const QJsonArray schema = QJsonArray{
        schemaWithOptionsFile(QStringLiteral("regions.json"))};
    const QVariantList options = firstEntry(WidgetSchema::parseSettingsSchema(schema, dir.path(), QStringLiteral("zh_CN")))
                                     .value(QStringLiteral("options")).toList();
    QCOMPARE(static_cast<int>(options.size()), 1);
    QCOMPARE(options.first().toMap().value(QStringLiteral("label")).toString(),
             QStringLiteral("上海"));
    QCOMPARE(options.first().toMap().value(QStringLiteral("label[en]")).toString(),
             QStringLiteral("Shanghai"));
}

void TestWidgetSchema::fallbackToInlineOnFailure_data()
{
    QTest::addColumn<QString>("optionsFile");
    QTest::newRow("missing") << QStringLiteral("missing.json");
    QTest::newRow("parent") << QStringLiteral("../regions.json");
    QTest::newRow("dot") << QStringLiteral("./regions.json");
    QTest::newRow("absolute") << QStringLiteral("/etc/regions.json");
    QTest::newRow("backslash") << QStringLiteral("a\\b.json");
    QTest::newRow("not-json") << QStringLiteral("regions.txt");
    QTest::newRow("resource-outside") << QStringLiteral(":/etc/regions.json");
}

void TestWidgetSchema::fallbackToInlineOnFailure()
{
    QFETCH(QString, optionsFile);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    // 目录里确实放一份合法文件：不安全路径也必须拒绝读取，而不是“碰巧
    // 读不到所以回退”。
    QVERIFY(writeFile(dir, QStringLiteral("regions.json"),
                      R"([{"value":"file","label":"文件"}])"));

    const QJsonArray inlineOptions = QJsonArray{
        QJsonObject{{QStringLiteral("value"), QStringLiteral("inline")},
                    {QStringLiteral("label"), QStringLiteral("内嵌")}}};
    const QJsonArray schema = QJsonArray{
        schemaWithOptionsFile(optionsFile, inlineOptions)};

    const QVariantList options = firstEntry(WidgetSchema::parseSettingsSchema(schema, dir.path()))
                                     .value(QStringLiteral("options")).toList();
    QCOMPARE(static_cast<int>(options.size()), 1);
    QCOMPARE(options.first().toMap().value(QStringLiteral("value")).toString(),
             QStringLiteral("inline"));
    QVERIFY(optionByValue(options, QStringLiteral("file")).isEmpty());
}

void TestWidgetSchema::loadOptionsFileRejectsUnsafePaths_data()
{
    QTest::addColumn<QString>("relative");
    QTest::newRow("empty") << QString();
    QTest::newRow("parent") << QStringLiteral("../regions.json");
    QTest::newRow("dot") << QStringLiteral("./regions.json");
    QTest::newRow("absolute") << QStringLiteral("/etc/regions.json");
    QTest::newRow("backslash") << QStringLiteral("a\\b.json");
    QTest::newRow("not-json") << QStringLiteral("regions.txt");
    QTest::newRow("resource-outside") << QStringLiteral(":/etc/regions.json");
}

void TestWidgetSchema::loadOptionsFileRejectsUnsafePaths()
{
    QFETCH(QString, relative);

    QVariantList options;
    QVERIFY(!WidgetSchema::loadOptionsFile(QStringLiteral("/tmp"), relative, &options));
    QVERIFY(options.isEmpty());
    QVERIFY(!WidgetSchema::loadOptionsFile(QStringLiteral("/tmp"), relative, nullptr));
}

void TestWidgetSchema::loadOptionsFileSizeLimit()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeFile(dir, QStringLiteral("regions.json"),
                      R"([{"value":"aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"}])"));

    QVariantList options;
    QVERIFY(!WidgetSchema::loadOptionsFile(dir.path(), QStringLiteral("regions.json"),
                                           &options, 32));
    QVERIFY(options.isEmpty());
    QVERIFY(WidgetSchema::loadOptionsFile(dir.path(), QStringLiteral("regions.json"),
                                          &options, 1024));
    QCOMPARE(static_cast<int>(options.size()), 1);
}

void TestWidgetSchema::loadOptionsFileInvalidJson()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeFile(dir, QStringLiteral("regions.json"), R"([{"value":])"));

    QVariantList options;
    QVERIFY(!WidgetSchema::loadOptionsFile(dir.path(), QStringLiteral("regions.json"), &options));
    QVERIFY(options.isEmpty());

    QVERIFY(writeFile(dir, QStringLiteral("empty.json"), "[]"));
    QVERIFY(!WidgetSchema::loadOptionsFile(dir.path(), QStringLiteral("empty.json"), &options));
}

void TestWidgetSchema::loadOptionsFileDeduplicatesAndSkipsInvalid_data()
{
    QTest::addColumn<QByteArray>("content");
    QTest::addColumn<int>("expectedCount");
    QTest::addColumn<QString>("expectedValue");

    QTest::newRow("duplicate")
        << QByteArray(R"([{"value":"a","label":"A"},{"value":"a","label":"Duplicate"}])")
        << 1 << QStringLiteral("a");
    QTest::newRow("invalid-entries")
        << QByteArray(R"([{"value":"a"},{"label":"no value"},{"value":"b","latitude":1}])")
        << 1 << QStringLiteral("a");
    QTest::newRow("mixed")
        << QByteArray(R"([{"value":"a"},{"value":"b"},{"value":"a"}])")
        << 2 << QStringLiteral("b");
}

void TestWidgetSchema::loadOptionsFileDeduplicatesAndSkipsInvalid()
{
    QFETCH(QByteArray, content);
    QFETCH(int, expectedCount);
    QFETCH(QString, expectedValue);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeFile(dir, QStringLiteral("regions.json"), content));

    QVariantList options;
    QVERIFY(WidgetSchema::loadOptionsFile(dir.path(), QStringLiteral("regions.json"), &options));
    QCOMPARE(static_cast<int>(options.size()), expectedCount);
    QVERIFY(!optionByValue(options, expectedValue).isEmpty());
}

void TestWidgetSchema::coordinateBounds_data()
{
    QTest::addColumn<QByteArray>("optionJson");
    QTest::addColumn<bool>("accepted");

    QTest::newRow("valid") << QByteArray(R"({"value":"v","latitude":39.9,"longitude":116.4})")
                           << true;
    QTest::newRow("edge") << QByteArray(R"({"value":"v","latitude":90,"longitude":180})")
                          << true;
    QTest::newRow("south-west") << QByteArray(R"({"value":"v","latitude":-90,"longitude":-180})")
                                << true;
    QTest::newRow("latitude-out") << QByteArray(R"({"value":"v","latitude":90.1,"longitude":0})")
                                  << false;
    QTest::newRow("longitude-out") << QByteArray(R"({"value":"v","latitude":0,"longitude":-180.1})")
                                   << false;
    QTest::newRow("non-numeric") << QByteArray(R"({"value":"v","latitude":"abc","longitude":0})")
                                 << false;
    QTest::newRow("half-pair") << QByteArray(R"({"value":"v","longitude":116.4})") << false;
    QTest::newRow("no-coordinate") << QByteArray(R"({"value":"v"})") << true;
}

void TestWidgetSchema::coordinateBounds()
{
    QFETCH(QByteArray, optionJson);
    QFETCH(bool, accepted);

    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeFile(dir, QStringLiteral("regions.json"),
                      QByteArray("[") + optionJson + "]"));

    QVariantList options;
    const bool loaded = WidgetSchema::loadOptionsFile(dir.path(),
                                                      QStringLiteral("regions.json"),
                                                      &options);
    QCOMPARE(loaded, accepted);
    QCOMPARE(static_cast<int>(options.size()), accepted ? 1 : 0);
}

void TestWidgetSchema::optionCountIsCapped()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());

    QJsonArray array;
    for (int i = 0; i < 5005; ++i) {
        array.append(QJsonObject{{QStringLiteral("value"), QStringLiteral("v%1").arg(i)}});
    }
    QVERIFY(writeFile(dir, QStringLiteral("regions.json"),
                      QJsonDocument(array).toJson()));

    QVariantList options;
    QVERIFY(WidgetSchema::loadOptionsFile(dir.path(), QStringLiteral("regions.json"), &options));
    QCOMPARE(static_cast<int>(options.size()), 5000);
}

void TestWidgetSchema::loadsResourcePath()
{
    QVariantList options;
    QVERIFY(WidgetSchema::loadOptionsFile(QStringLiteral(":/widgets"),
                                          QStringLiteral("tst_widgetschema_regions.json"),
                                          &options));
    QCOMPARE(static_cast<int>(options.size()), 1);
    QCOMPARE(options.first().toMap().value(QStringLiteral("value")).toString(),
             QStringLiteral("qrc-city"));
    QCOMPARE(options.first().toMap().value(QStringLiteral("latitude")).toDouble(), 1.5);
}

void TestWidgetSchema::schemaLevelMatchFieldsAreInherited()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    QVERIFY(writeFile(dir, QStringLiteral("regions.json"),
                      R"([{"value":"paris","country":"France"},
                          {"value":"tokyo","country":"Japan","matchFields":["note"],
                           "note":"east"}])"));

    QJsonObject schema = schemaWithOptionsFile(QStringLiteral("regions.json"));
    schema.insert(QStringLiteral("matchFields"), QJsonArray{QStringLiteral("country")});
    const QVariantList options = firstEntry(WidgetSchema::parseSettingsSchema(
                                                QJsonArray{schema}, dir.path()))
                                     .value(QStringLiteral("options")).toList();
    QCOMPARE(static_cast<int>(options.size()), 2);
    QCOMPARE(optionByValue(options, QStringLiteral("paris"))
                 .value(QStringLiteral("matchFields")).toStringList(),
             QStringList{QStringLiteral("country")});
    // 选项自带 matchFields 时以选项为准，schema 级不覆盖
    QCOMPARE(optionByValue(options, QStringLiteral("tokyo"))
                 .value(QStringLiteral("matchFields")).toStringList(),
             QStringList{QStringLiteral("note")});
}

void TestWidgetSchema::loadsWeatherRegionPackage()
{
    // 真实随包数据：天气 manifest 的 region 设置声明 searchable + optionsFile，
    // 设置面板与 WidgetHost.settingOption 都经 parseSettingsSchema 得到同一
    // 份规范化选项（440 项、首个为 auto、城市带坐标）。
    QFile manifest(QStringLiteral(WEATHER_MANIFEST));
    QVERIFY(manifest.open(QIODevice::ReadOnly));
    const QJsonDocument document = QJsonDocument::fromJson(manifest.readAll());
    QVERIFY(document.isObject());

    const QJsonArray settings = document.object().value(QStringLiteral("settings")).toArray();
    QVERIFY(!settings.isEmpty());
    const QVariantList parsed = WidgetSchema::parseSettingsSchema(
        settings, QStringLiteral(WEATHER_PACKAGE_DIR));
    // region 仍排第一，其后是背景/文字/强调三个配色设置。
    QCOMPARE(static_cast<int>(parsed.size()), 4);
    QCOMPARE(WidgetSchema::schemaKeys(settings.toVariantList()).mid(1),
             (QStringList{QStringLiteral("backgroundColor"),
                          QStringLiteral("textColor"),
                          QStringLiteral("accentColor")}));

    const QVariantMap region = parsed.first().toMap();
    QCOMPARE(region.value(QStringLiteral("key")).toString(), QStringLiteral("region"));
    QCOMPARE(region.value(QStringLiteral("searchable")).toBool(), true);

    // 颜色设置必须被规范化成 color 类型并带默认色，否则设置面板拿不到色板。
    for (int i = 1; i < parsed.size(); ++i) {
        const QVariantMap colorSetting = parsed.at(i).toMap();
        QCOMPARE(colorSetting.value(QStringLiteral("type")).toString(),
                 QStringLiteral("color"));
        QVERIFY(colorSetting.value(QStringLiteral("default")).toString().startsWith(
            QLatin1Char('#')));
    }

    const QVariantList options = region.value(QStringLiteral("options")).toList();
    QVERIFY(options.size() >= 400);
    QCOMPARE(options.first().toMap().value(QStringLiteral("value")).toString(),
             QStringLiteral("auto"));

    const QVariantMap beijing = optionByValue(options, QStringLiteral("CN-110000"));
    QVERIFY(!beijing.isEmpty());
    QCOMPARE(beijing.value(QStringLiteral("label[en]")).toString(), QStringLiteral("Beijing"));
    QCOMPARE(beijing.value(QStringLiteral("latitude")).toDouble(), 39.9042);
    QCOMPARE(beijing.value(QStringLiteral("longitude")).toDouble(), 116.4074);
    QVERIFY(beijing.value(QStringLiteral("keywords")).toStringList().contains(
        QStringLiteral("Beijing")));

    // 地区列表没有半对/越界坐标
    for (const QVariant &optionVar : options) {
        const QVariantMap option = optionVar.toMap();
        const bool hasLatitude = option.contains(QStringLiteral("latitude"));
        const bool hasLongitude = option.contains(QStringLiteral("longitude"));
        QCOMPARE(hasLatitude, hasLongitude);
    }
}

void TestWidgetSchema::localeCandidateOrder()
{
    const QJsonObject full{
        {QStringLiteral("label"), QStringLiteral("Base")},
        {QStringLiteral("label[en]"), QStringLiteral("English")},
        {QStringLiteral("label[en_US]"), QStringLiteral("US English")},
        {QStringLiteral("label[zh_CN]"), QStringLiteral("简体")},
        {QStringLiteral("label[zh]"), QStringLiteral("中文")},
    };
    // 完整 locale 精确优先；输入连字符形式（en-US）与下划线键等价。
    QCOMPARE(WidgetSchema::localizedValue(full, QStringLiteral("label"),
                                          QStringLiteral("en-US")),
             QStringLiteral("US English"));
    // 只有语言级翻译时，地区变体回退到语言键。
    QCOMPARE(WidgetSchema::localizedValue(full, QStringLiteral("label"),
                                          QStringLiteral("en_GB")),
             QStringLiteral("English"));
    QCOMPARE(WidgetSchema::localizedValue(full, QStringLiteral("label"),
                                          QStringLiteral("zh_CN")),
             QStringLiteral("简体"));

    const QJsonObject languageOnly{
        {QStringLiteral("label"), QStringLiteral("Base")},
        {QStringLiteral("label[zh]"), QStringLiteral("中文")},
    };
    QCOMPARE(WidgetSchema::localizedValue(languageOnly, QStringLiteral("label"),
                                          QStringLiteral("zh_TW")),
             QStringLiteral("中文"));
    // 无本地化命中回退 base label。
    QCOMPARE(WidgetSchema::localizedValue(languageOnly, QStringLiteral("label"),
                                          QStringLiteral("fr_FR")),
             QStringLiteral("Base"));

    // 键大小写与 '-'/'_' 归一化：label[EN-us] 命中 en_US 候选。
    const QJsonObject mixedCase{
        {QStringLiteral("label"), QStringLiteral("Base")},
        {QStringLiteral("label[EN-us]"), QStringLiteral("Mixed")},
    };
    QCOMPARE(WidgetSchema::localizedValue(mixedCase, QStringLiteral("label"),
                                          QStringLiteral("en_US")),
             QStringLiteral("Mixed"));
    // 空翻译值不被采用，继续回退。
    const QJsonObject emptyValue{
        {QStringLiteral("label"), QStringLiteral("Base")},
        {QStringLiteral("label[en]"), QString()},
    };
    QCOMPARE(WidgetSchema::localizedValue(emptyValue, QStringLiteral("label"),
                                          QStringLiteral("en_US")),
             QStringLiteral("Base"));

    // 候选顺序契约：完整 locale → 语言 → base。
    QCOMPARE(WidgetSchema::localeKeys(QStringLiteral("label"), QStringLiteral("zh_CN")),
             QStringList({QStringLiteral("label[zh_CN]"), QStringLiteral("label[zh]"),
                          QStringLiteral("label")}));
}

void TestWidgetSchema::settingsLabelFollowsLocale()
{
    const QJsonArray schema = QJsonArray{
        QJsonObject{
            {QStringLiteral("key"), QStringLiteral("region")},
            {QStringLiteral("type"), QStringLiteral("enum")},
            {QStringLiteral("label"), QStringLiteral("地区")},
            {QStringLiteral("label[en]"), QStringLiteral("Region")},
            {QStringLiteral("label[zh_CN]"), QStringLiteral("地区（简）")},
            {QStringLiteral("options"), QJsonArray{
                QJsonObject{{QStringLiteral("value"), QStringLiteral("auto")},
                            {QStringLiteral("label"), QStringLiteral("自动")},
                            {QStringLiteral("label[en]"), QStringLiteral("Automatic")}},
            }},
        },
    };

    const QVariantMap en = firstEntry(WidgetSchema::parseSettingsSchema(
        schema, QString(), QStringLiteral("en_US")));
    QCOMPARE(en.value(QStringLiteral("label")).toString(), QStringLiteral("Region"));
    QCOMPARE(en.value(QStringLiteral("options")).toList().first().toMap()
                 .value(QStringLiteral("label")).toString(),
             QStringLiteral("Automatic"));

    const QVariantMap zh = firstEntry(WidgetSchema::parseSettingsSchema(
        schema, QString(), QStringLiteral("zh_CN")));
    QCOMPARE(zh.value(QStringLiteral("label")).toString(), QStringLiteral("地区（简）"));

    const QVariantMap fr = firstEntry(WidgetSchema::parseSettingsSchema(
        schema, QString(), QStringLiteral("fr_FR")));
    QCOMPARE(fr.value(QStringLiteral("label")).toString(), QStringLiteral("地区"));
}

void TestWidgetSchema::optionValuesKeepType()
{
    const QJsonArray schema = QJsonArray{
        QJsonObject{
            {QStringLiteral("key"), QStringLiteral("mixed")},
            {QStringLiteral("type"), QStringLiteral("enum")},
            {QStringLiteral("options"), QJsonArray{
                QJsonObject{{QStringLiteral("value"), 1000},
                            {QStringLiteral("label"), QStringLiteral("1 s")}},
                QJsonObject{{QStringLiteral("value"), QString()},
                            {QStringLiteral("label"), QStringLiteral("Theme")}},
                QJsonObject{{QStringLiteral("value"), true},
                            {QStringLiteral("label"), QStringLiteral("On")}},
                // 对象/数组/null 仍属非法值
                QJsonObject{{QStringLiteral("value"), QJsonObject{}},
                            {QStringLiteral("label"), QStringLiteral("obj")}},
                QJsonObject{{QStringLiteral("value"), QJsonArray{}},
                            {QStringLiteral("label"), QStringLiteral("arr")}},
                QJsonObject{{QStringLiteral("value"), QJsonValue::Null},
                            {QStringLiteral("label"), QStringLiteral("null")}},
            }},
        },
    };

    const QVariantList options = firstEntry(WidgetSchema::parseSettingsSchema(schema))
                                     .value(QStringLiteral("options")).toList();
    QCOMPARE(static_cast<int>(options.size()), 3);

    // 数值保持 double，不转字符串：SettingsRow 的严格比较与既有配置一致。
    const QVariantMap numeric = options.at(0).toMap();
    QCOMPARE(numeric.value(QStringLiteral("value")).typeId(),
             static_cast<int>(QMetaType::Double));
    QCOMPARE(numeric.value(QStringLiteral("value")).toDouble(), 1000.0);
    QCOMPARE(numeric.value(QStringLiteral("label")).toString(), QStringLiteral("1 s"));

    // 空串保留空串语义，label 显式给出。
    const QVariantMap empty = options.at(1).toMap();
    QCOMPARE(empty.value(QStringLiteral("value")).typeId(),
             static_cast<int>(QMetaType::QString));
    QVERIFY(empty.value(QStringLiteral("value")).toString().isEmpty());
    QCOMPARE(empty.value(QStringLiteral("label")).toString(), QStringLiteral("Theme"));

    // bool 值保留 bool，label 缺省时回退 String(value)。
    const QVariantMap boolean = options.at(2).toMap();
    QCOMPARE(boolean.value(QStringLiteral("value")).typeId(),
             static_cast<int>(QMetaType::Bool));
    QCOMPARE(boolean.value(QStringLiteral("value")).toBool(), true);
    QCOMPARE(boolean.value(QStringLiteral("label")).toString(), QStringLiteral("On"));

    // 缺省 label 回退 String(value)：空串选项 label 为空，而不是被丢弃。
    const QJsonArray noLabel = QJsonArray{
        QJsonObject{{QStringLiteral("key"), QStringLiteral("v")},
                    {QStringLiteral("type"), QStringLiteral("enum")},
                    {QStringLiteral("options"), QJsonArray{
                        QJsonObject{{QStringLiteral("value"), QString()}},
                    }}},
    };
    const QVariantList noLabelOptions = firstEntry(WidgetSchema::parseSettingsSchema(noLabel))
                                            .value(QStringLiteral("options")).toList();
    QCOMPARE(static_cast<int>(noLabelOptions.size()), 1);
    QVERIFY(noLabelOptions.first().toMap().value(QStringLiteral("label")).toString().isEmpty());
}

void TestWidgetSchema::selectedOptionMatchesValues()
{
    const QJsonArray schema = QJsonArray{
        QJsonObject{
            {QStringLiteral("key"), QStringLiteral("interval")},
            {QStringLiteral("type"), QStringLiteral("enum")},
            {QStringLiteral("options"), QJsonArray{
                QJsonObject{{QStringLiteral("value"), 1000},
                            {QStringLiteral("label"), QStringLiteral("1 s")}},
                QJsonObject{{QStringLiteral("value"), 5000},
                            {QStringLiteral("label"), QStringLiteral("5 s")}},
                QJsonObject{{QStringLiteral("value"), QString()},
                            {QStringLiteral("label"), QStringLiteral("Theme")}},
            }},
        },
    };
    const QVariantList options = firstEntry(WidgetSchema::parseSettingsSchema(schema))
                                     .value(QStringLiteral("options")).toList();

    // 类型 + 值精确匹配；旧配置把数字写成字符串也能命中。
    QCOMPARE(WidgetSchema::selectedOption(options, QVariant(1000.0))
                 .value(QStringLiteral("label")).toString(),
             QStringLiteral("1 s"));
    QCOMPARE(WidgetSchema::selectedOption(options, QVariant(QStringLiteral("5000")))
                 .value(QStringLiteral("label")).toString(),
             QStringLiteral("5 s"));
    // 空串选项可被选中（spectrum 主题色）。
    QCOMPARE(WidgetSchema::selectedOption(options, QVariant(QString()))
                 .value(QStringLiteral("label")).toString(),
             QStringLiteral("Theme"));
    // 非法/未知值返回空 map。
    QVERIFY(WidgetSchema::selectedOption(options, QVariant(QStringLiteral("nope"))).isEmpty());
}

void TestWidgetSchema::builtinManifestsParseWithoutWarnings()
{
    // 内置 manifests 的数值 options（systemmonitor refreshInterval、
    // todo autoSaveInterval）与空串（spectrum barColor）必须正常保留，
    // 解析过程不得产生任何 WidgetSchema warning。
    QDirIterator it(QStringLiteral(WIDGETS_DIR),
                    QStringList{QStringLiteral("manifest.json")},
                    QDir::Files, QDirIterator::Subdirectories);
    QHash<QString, QVariantList> schemas;
    g_capturedWarnings.clear();
    const QtMessageHandler previous = qInstallMessageHandler(captureWarnings);
    while (it.hasNext()) {
        const QString path = it.next();
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly))
            continue;
        const QJsonObject manifest = QJsonDocument::fromJson(file.readAll()).object();
        const QString id = manifest.value(QStringLiteral("id")).toString();
        schemas.insert(id, WidgetSchema::parseSettingsSchema(
                               manifest.value(QStringLiteral("settings")).toArray(),
                               QFileInfo(path).absolutePath()));
    }
    qInstallMessageHandler(previous);

    QVERIFY2(g_capturedWarnings.isEmpty(),
             qPrintable(g_capturedWarnings.join(QLatin1Char('\n'))));
    QVERIFY(schemas.size() >= 5);

    const auto optionsFor = [&schemas](const QString &widgetId, const QString &key) {
        const QVariantList schema = schemas.value(widgetId);
        for (const QVariant &entryVar : schema) {
            const QVariantMap entry = entryVar.toMap();
            if (entry.value(QStringLiteral("key")).toString() == key)
                return entry.value(QStringLiteral("options")).toList();
        }
        return QVariantList();
    };

    const QVariantList refresh = optionsFor(QStringLiteral("systemmonitor"),
                                            QStringLiteral("refreshInterval"));
    QCOMPARE(static_cast<int>(refresh.size()), 3);
    QCOMPARE(refresh.at(0).toMap().value(QStringLiteral("value")).toDouble(), 1000.0);
    QCOMPARE(refresh.at(1).toMap().value(QStringLiteral("value")).toDouble(), 2000.0);
    QCOMPARE(refresh.at(2).toMap().value(QStringLiteral("value")).toDouble(), 5000.0);

    const QVariantList autoSave = optionsFor(QStringLiteral("todo"),
                                             QStringLiteral("autoSaveInterval"));
    QCOMPARE(static_cast<int>(autoSave.size()), 3);
    QCOMPARE(autoSave.at(2).toMap().value(QStringLiteral("value")).toDouble(), 10000.0);

    const QVariantList barColors = optionsFor(QStringLiteral("spectrum"),
                                              QStringLiteral("barColor"));
    QCOMPARE(static_cast<int>(barColors.size()), 1);
    const QVariant colorValue = barColors.first().toMap().value(QStringLiteral("value"));
    QCOMPARE(colorValue.typeId(), static_cast<int>(QMetaType::QString));
    QVERIFY(colorValue.toString().isEmpty());
}

void TestWidgetSchema::weatherRegionLocaleProbe()
{
    // en_US 探针：region 设置与 Beijing 选项必须回退 label[en]；
    // zh_CN 仍取中文。settingOption 返回的 label/value/坐标即来自这里。
    QFile manifest(QStringLiteral(WEATHER_MANIFEST));
    QVERIFY(manifest.open(QIODevice::ReadOnly));
    const QJsonArray settings = QJsonDocument::fromJson(manifest.readAll())
                                    .object().value(QStringLiteral("settings")).toArray();

    const auto regionOptions = [&settings](const QString &locale) {
        const QVariantMap region = firstEntry(WidgetSchema::parseSettingsSchema(
            settings, QStringLiteral(WEATHER_PACKAGE_DIR), locale));
        return region.value(QStringLiteral("options")).toList();
    };

    const QVariantList enOptions = regionOptions(QStringLiteral("en_US"));
    const QVariantMap enBeijing = WidgetSchema::selectedOption(
        enOptions, QVariant(QStringLiteral("CN-110000")));
    QCOMPARE(enBeijing.value(QStringLiteral("label")).toString(), QStringLiteral("Beijing"));
    QCOMPARE(enBeijing.value(QStringLiteral("value")).toString(), QStringLiteral("CN-110000"));
    QCOMPARE(enBeijing.value(QStringLiteral("latitude")).toDouble(), 39.9042);
    QCOMPARE(enBeijing.value(QStringLiteral("longitude")).toDouble(), 116.4074);

    const QVariantList zhOptions = regionOptions(QStringLiteral("zh_CN"));
    const QVariantMap zhBeijing = WidgetSchema::selectedOption(
        zhOptions, QVariant(QStringLiteral("CN-110000")));
    QCOMPARE(zhBeijing.value(QStringLiteral("label")).toString(), QStringLiteral("北京"));
}

QTEST_GUILESS_MAIN(TestWidgetSchema)
#include "tst_widgetschema.moc"
