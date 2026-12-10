// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// 设置项搜索（SettingsSearch）单元测试：
//  - 正则合法性：空/超长/编译失败/嵌套量词（灾难性回溯形态）；
//  - 过滤：label（含本地化 label[xx]）、value、keywords、matchFields、
//    大小写不敏感、空模式、非法模式、450+ 项规模。
// 全部离线，不依赖 QML 引擎或网络。

#include <QElapsedTimer>
#include <QTest>
#include <QVariantList>
#include <QVariantMap>
#include <QStringList>

#include "settingssearch.h"

namespace {

QVariantMap makeOption(const QString &value, const QString &label,
                       const QVariantList &extraFields = {})
{
    QVariantMap option;
    option.insert(QStringLiteral("value"), value);
    option.insert(QStringLiteral("label"), label);
    for (auto it = extraFields.cbegin(); it != extraFields.cend(); ++it) {
        const QVariantMap field = it->toMap();
        for (auto fit = field.cbegin(); fit != field.cend(); ++fit)
            option.insert(fit.key(), fit.value());
    }
    return option;
}

QVariantMap fields(std::initializer_list<QPair<QString, QVariant>> values)
{
    QVariantMap map;
    for (const auto &pair : values)
        map.insert(pair.first, pair.second);
    return map;
}

QVariantList sampleRegions()
{
    return {
        makeOption(QStringLiteral("auto"), QStringLiteral("自动定位"),
                   {fields({{QStringLiteral("label[en]"), QStringLiteral("Automatic")},
                            {QStringLiteral("keywords"), QStringList{QStringLiteral("auto")}}})}),
        makeOption(QStringLiteral("beijing"), QStringLiteral("北京"),
                   {fields({{QStringLiteral("label[en]"), QStringLiteral("Beijing")},
                            {QStringLiteral("keywords"),
                             QStringList{QStringLiteral("bj"), QStringLiteral("beijing")}},
                            {QStringLiteral("latitude"), 39.9042},
                            {QStringLiteral("longitude"), 116.4074}})}) ,
        makeOption(QStringLiteral("shanghai"), QStringLiteral("上海"),
                   {fields({{QStringLiteral("label[en]"), QStringLiteral("Shanghai")},
                            {QStringLiteral("keywords"), QStringList{QStringLiteral("魔都")}}})}),
        makeOption(QStringLiteral("newyork"), QStringLiteral("纽约"),
                   {fields({{QStringLiteral("label[en]"), QStringLiteral("New York")},
                            {QStringLiteral("keywords"), QStringList{QStringLiteral("nyc")}}})}),
    };
}

QStringList valuesOf(const QVariantList &options)
{
    QStringList values;
    for (const QVariant &option : options)
        values.append(option.toMap().value(QStringLiteral("value")).toString());
    return values;
}

} // namespace

class TestSettingsSearch : public QObject
{
    Q_OBJECT

private slots:
    void validPattern();
    void rejectsInvalidPattern();
    void rejectsNestedQuantifier();
    void emptyPatternReturnsAll();
    void invalidPatternReturnsEmpty();
    void filtersLocalizedAndEnglishLabels();
    void filtersValue();
    void filtersKeywords_data();
    void filtersKeywords();
    void filtersMatchFields();
    void regexAnchorsAlternationAndBoundaries();
    void unicodeCaseInsensitive();
    void patternLengthLimit();
    void largeOptionList();
};

void TestSettingsSearch::validPattern()
{
    const SettingsSearch search;
    QVERIFY(search.isValidPattern(QString()));
    QVERIFY(search.isValidPattern(QStringLiteral("北京")));
    QVERIFY(search.isValidPattern(QStringLiteral("^Bei.*jing$")));
    QVERIFY(search.isValidPattern(QStringLiteral("\\d{2,4}")));
    QVERIFY(search.isValidPattern(QStringLiteral("[0-9]+")));
    QVERIFY(search.isValidPattern(QStringLiteral("a+")));
    QVERIFY(search.isValidPattern(QStringLiteral("(?:ab)+")));
}

void TestSettingsSearch::rejectsInvalidPattern()
{
    const SettingsSearch search;
    QVERIFY(!search.isValidPattern(QStringLiteral("(")));
    QVERIFY(!search.isValidPattern(QStringLiteral("[a-")));
    QVERIFY(!search.isValidPattern(QStringLiteral("*abc")));
}

void TestSettingsSearch::rejectsNestedQuantifier()
{
    const SettingsSearch search;
    // 常见灾难性回溯形态：(a+)+、(\\w*)*、(.{2,})+
    QVERIFY(!search.isValidPattern(QStringLiteral("(a+)+")));
    QVERIFY(!search.isValidPattern(QStringLiteral("(\\w*)*")));
    QVERIFY(!search.isValidPattern(QStringLiteral("(.{2,})+")));
    // 字符类里的 '+' 只是普通字符，不应误判
    QVERIFY(search.isValidPattern(QStringLiteral("[+*?]+")));
}

void TestSettingsSearch::emptyPatternReturnsAll()
{
    const SettingsSearch search;
    const QVariantList options = sampleRegions();
    const QVariantList filtered = search.filter(options, QString());
    QCOMPARE(filtered.size(), options.size());
    QCOMPARE(valuesOf(filtered),
             QStringList({QStringLiteral("auto"), QStringLiteral("beijing"),
                          QStringLiteral("shanghai"), QStringLiteral("newyork")}));
}

void TestSettingsSearch::invalidPatternReturnsEmpty()
{
    const SettingsSearch search;
    QVERIFY(search.filter(sampleRegions(), QStringLiteral("(")).isEmpty());
    QVERIFY(search.filter(sampleRegions(), QString(200, QLatin1Char('a'))).isEmpty());
}

void TestSettingsSearch::filtersLocalizedAndEnglishLabels()
{
    const SettingsSearch search;
    QCOMPARE(valuesOf(search.filter(sampleRegions(), QStringLiteral("京"))),
             QStringList{QStringLiteral("beijing")});
    QCOMPARE(valuesOf(search.filter(sampleRegions(), QStringLiteral("york"))),
             QStringList{QStringLiteral("newyork")});
    QCOMPARE(valuesOf(search.filter(sampleRegions(), QStringLiteral("^Automatic$"))),
             QStringList{QStringLiteral("auto")});
}

void TestSettingsSearch::filtersValue()
{
    const SettingsSearch search;
    // 稳定 ID 也参与匹配；完全锚定可排除 label 的干扰
    QCOMPARE(valuesOf(search.filter(sampleRegions(), QStringLiteral("^newyork$"))),
             QStringList{QStringLiteral("newyork")});
}

void TestSettingsSearch::filtersKeywords_data()
{
    QTest::addColumn<QString>("pattern");
    QTest::addColumn<QString>("expectedValue");

    QTest::newRow("pinyin") << QStringLiteral("bj") << QStringLiteral("beijing");
    QTest::newRow("nickname") << QStringLiteral("魔都") << QStringLiteral("shanghai");
    QTest::newRow("abbreviation") << QStringLiteral("nyc") << QStringLiteral("newyork");
}

void TestSettingsSearch::filtersKeywords()
{
    QFETCH(QString, pattern);
    QFETCH(QString, expectedValue);

    const SettingsSearch search;
    QCOMPARE(valuesOf(search.filter(sampleRegions(), pattern)),
             QStringList{expectedValue});
}

void TestSettingsSearch::filtersMatchFields()
{
    QVariantMap option = makeOption(
        QStringLiteral("paris"), QStringLiteral("巴黎"),
        {fields({{QStringLiteral("matchFields"),
                  QVariantList{QStringLiteral("country")}},
                 {QStringLiteral("country"), QStringLiteral("法国")}})});
    const SettingsSearch search;
    QCOMPARE(valuesOf(search.filter({option}, QStringLiteral("法国"))),
             QStringList{QStringLiteral("paris")});
    QCOMPARE(valuesOf(search.filter({option}, QStringLiteral("巴黎"))),
             QStringList{QStringLiteral("paris")});
}

void TestSettingsSearch::regexAnchorsAlternationAndBoundaries()
{
    const SettingsSearch search;
    QCOMPARE(valuesOf(search.filter(sampleRegions(), QStringLiteral("北京|上海"))),
             QStringList({QStringLiteral("beijing"), QStringLiteral("shanghai")}));
    QCOMPARE(valuesOf(search.filter(sampleRegions(), QStringLiteral("^Bei"))),
             QStringList{QStringLiteral("beijing")});
    QCOMPARE(valuesOf(search.filter(sampleRegions(), QStringLiteral("jing$"))),
             QStringList{QStringLiteral("beijing")});
}

void TestSettingsSearch::unicodeCaseInsensitive()
{
    const SettingsSearch search;
    QCOMPARE(valuesOf(search.filter(sampleRegions(), QStringLiteral("SHANGHAI"))),
             QStringList{QStringLiteral("shanghai")});
    QCOMPARE(valuesOf(search.filter(sampleRegions(), QStringLiteral("beijing"))),
             QStringList{QStringLiteral("beijing")});
}

void TestSettingsSearch::patternLengthLimit()
{
    const SettingsSearch search;
    const QString maximum(128, QLatin1Char('a'));
    const QString tooLong(129, QLatin1Char('a'));
    QVERIFY(search.isValidPattern(maximum));
    QVERIFY(!search.isValidPattern(tooLong));
    QVERIFY(search.filter(sampleRegions(), tooLong).isEmpty());
}

void TestSettingsSearch::largeOptionList()
{
    // 天气地区列表规模（450+）：过滤结果正确且不会把选项当模式重复编译。
    QVariantList options;
    options.reserve(451);
    for (int i = 0; i < 451; ++i) {
        options.append(makeOption(QStringLiteral("region-%1").arg(i),
                                  QStringLiteral("地区 %1").arg(i)));
    }

    const SettingsSearch search;
    QCOMPARE(static_cast<int>(search.filter(options, QStringLiteral("^地区 44[0-9]$")).size()), 10);
    QCOMPARE(static_cast<int>(search.filter(options, QStringLiteral("^region-45$")).size()), 1);
    QCOMPARE(static_cast<int>(search.filter(options, QStringLiteral("不会命中")).size()), 0);

    // 450+ 项实时过滤的预算：连续 20 次过滤须在 1s 内完成（单次均值 < 50ms），
    // 防止引入灾难性回溯或逐项重复编译正则。
    QElapsedTimer timer;
    timer.start();
    for (int i = 0; i < 20; ++i)
        search.filter(options, QStringLiteral("region"));
    const qint64 elapsed = timer.elapsed();
    QVERIFY2(elapsed < 1000,
             qPrintable(QStringLiteral("20 filters took %1 ms").arg(elapsed)));
}

QTEST_GUILESS_MAIN(TestSettingsSearch)
#include "tst_settingssearch.moc"
