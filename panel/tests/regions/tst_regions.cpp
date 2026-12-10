// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later
//
// regions.json 数据契约测试：数量、唯一性、坐标范围、keywords、许可元数据与体积。
// 只读文件，不联网；任何一条失败都说明生成脚本或数据文件需要重新生成。

#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSet>
#include <QTest>

namespace {

constexpr qint64 kMaxRegionsBytes = 1024 * 1024;

QJsonObject loadRegions(QString *error)
{
    QFile file(QStringLiteral(REGIONS_JSON));
    if (!file.open(QIODevice::ReadOnly)) {
        *error = QStringLiteral("无法打开 regions.json: %1").arg(file.errorString());
        return {};
    }
    QJsonParseError parseError;
    const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        *error = QStringLiteral("JSON 解析失败: %1").arg(parseError.errorString());
        return {};
    }
    if (!doc.isObject()) {
        *error = QStringLiteral("顶层必须是对象");
        return {};
    }
    return doc.object();
}

bool hasAsciiLower(const QString &value)
{
    for (const QChar ch : value) {
        if (ch.unicode() >= 'a' && ch.unicode() <= 'z')
            return true;
    }
    return false;
}

} // namespace

class TestRegions : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase();

    void fileSizeIsBounded();
    void metadataDeclaresSourceAndLicense();
    void countsMeetRequirements();
    void automaticOptionComesFirst();
    void everyOptionIsValid();
    void chineseCoordinatesStayInCountryBounds();
    void labelsAndKeywordsAreSearchable();

private:
    QJsonObject m_root;
};

void TestRegions::initTestCase()
{
    QVERIFY2(QFile::exists(QStringLiteral(REGIONS_JSON)), REGIONS_JSON);

    QString error;
    m_root = loadRegions(&error);
    QVERIFY2(error.isEmpty(), qPrintable(error));

    // 先确认基本结构，后续每个用例都能安全地依赖 options 数组。
    QVERIFY(m_root.value(QStringLiteral("options")).isArray());
}

void TestRegions::fileSizeIsBounded()
{
    const QFileInfo info(QStringLiteral(REGIONS_JSON));
    QVERIFY(info.exists());
    QVERIFY2(info.size() <= kMaxRegionsBytes,
             qPrintable(QStringLiteral("regions.json 体积 %1 字节，超过 1MiB 上限")
                            .arg(info.size())));
    // 空文件/被截断的 JSON 已在 initTestCase 里挡掉，这里只做下限保护。
    QVERIFY(info.size() > 4096);
}

void TestRegions::metadataDeclaresSourceAndLicense()
{
    const QJsonObject metadata = m_root.value(QStringLiteral("metadata")).toObject();
    QVERIFY(!metadata.isEmpty());
    QCOMPARE(metadata.value(QStringLiteral("default")).toString(), QStringLiteral("auto"));
    QVERIFY(!metadata.value(QStringLiteral("generatedBy")).toString().isEmpty());
    QCOMPARE(m_root.value(QStringLiteral("version")).toInt(), 1);

    const QJsonObject attribution = metadata.value(QStringLiteral("attribution")).toObject();
    const QString zh = attribution.value(QStringLiteral("zh_CN")).toString();
    const QString en = attribution.value(QStringLiteral("en")).toString();
    QVERIFY(!zh.isEmpty());
    QVERIFY(!en.isEmpty());
    for (const QString &text : { zh, en }) {
        QVERIFY2(text.contains(QStringLiteral("Open-Meteo")), qPrintable(text));
        QVERIFY2(text.contains(QStringLiteral("GeoNames")), qPrintable(text));
        QVERIFY2(text.contains(QStringLiteral("CC BY 4.0")), qPrintable(text));
        QVERIFY2(text.contains(QStringLiteral("MIT")), qPrintable(text));
    }

    const QJsonArray sources = metadata.value(QStringLiteral("sources")).toArray();
    QVERIFY(sources.size() >= 3);
    QSet<QString> ids;
    for (const QJsonValue &value : sources) {
        const QJsonObject source = value.toObject();
        const QString id = source.value(QStringLiteral("id")).toString();
        QVERIFY2(!id.isEmpty(), "source.id 不能为空");
        QVERIFY2(!ids.contains(id), qPrintable(QStringLiteral("重复 source.id: %1").arg(id)));
        ids.insert(id);
        QVERIFY(!source.value(QStringLiteral("name")).toString().isEmpty());
        QVERIFY(source.value(QStringLiteral("url")).toString().startsWith(QStringLiteral("http")));
        QVERIFY(!source.value(QStringLiteral("license")).toString().isEmpty());
    }

    // counts 必须与实际数据同步，避免手工改数据后忘记更新元信息。
    const QJsonObject counts = metadata.value(QStringLiteral("counts")).toObject();
    const QJsonArray options = m_root.value(QStringLiteral("options")).toArray();
    int chinese = 0;
    int international = 0;
    for (const QJsonValue &value : options) {
        const QJsonObject option = value.toObject();
        if (option.value(QStringLiteral("value")).toString() == QLatin1String("auto"))
            continue;
        if (option.value(QStringLiteral("country")).toString() == QLatin1String("CN"))
            ++chinese;
        else
            ++international;
    }
    QCOMPARE(counts.value(QStringLiteral("chinese")).toInt(), chinese);
    QCOMPARE(counts.value(QStringLiteral("international")).toInt(), international);
    QCOMPARE(counts.value(QStringLiteral("total")).toInt(), options.size());
}

void TestRegions::countsMeetRequirements()
{
    const QJsonArray options = m_root.value(QStringLiteral("options")).toArray();
    int chinese = 0;
    int international = 0;
    int automatic = 0;
    for (const QJsonValue &value : options) {
        const QJsonObject option = value.toObject();
        const QString id = option.value(QStringLiteral("value")).toString();
        if (id == QLatin1String("auto")) {
            ++automatic;
            continue;
        }
        if (option.value(QStringLiteral("country")).toString() == QLatin1String("CN"))
            ++chinese;
        else
            ++international;
    }
    QCOMPARE(automatic, 1);
    QVERIFY2(chinese >= 300, qPrintable(QStringLiteral("中国地级市只有 %1 个").arg(chinese)));
    QVERIFY2(international >= 50,
             qPrintable(QStringLiteral("国际城市只有 %1 个").arg(international)));
}

void TestRegions::automaticOptionComesFirst()
{
    const QJsonArray options = m_root.value(QStringLiteral("options")).toArray();
    QVERIFY(!options.isEmpty());
    const QJsonObject first = options.first().toObject();
    QCOMPARE(first.value(QStringLiteral("value")).toString(), QStringLiteral("auto"));

    // 自动项只带文案/keywords，不携带坐标（坐标由 Location 提供）。
    QVERIFY(!first.contains(QStringLiteral("latitude")));
    QVERIFY(!first.contains(QStringLiteral("longitude")));

    for (int i = 1; i < options.size(); ++i) {
        QVERIFY2(options.at(i).toObject().value(QStringLiteral("value")).toString()
                     != QLatin1String("auto"),
                 "auto 只能出现一次且必须在首位");
    }
}

void TestRegions::everyOptionIsValid()
{
    static const QRegularExpression cnPattern(QStringLiteral("^CN-\\d{6}$"));
    static const QRegularExpression intlPattern(QStringLiteral("^[A-Z]{2}-[A-Z0-9]{2,5}$"));

    const QJsonArray options = m_root.value(QStringLiteral("options")).toArray();
    QSet<QString> values;
    QSet<QString> labels;

    for (int i = 0; i < options.size(); ++i) {
        const QJsonObject option = options.at(i).toObject();
        const QString id = option.value(QStringLiteral("value")).toString();
        const QString label = option.value(QStringLiteral("label")).toString();
        QVERIFY2(!id.isEmpty(), qPrintable(QStringLiteral("第 %1 项缺 value").arg(i)));
        QVERIFY2(!label.isEmpty(), qPrintable(QStringLiteral("%1 缺 label").arg(id)));
        QVERIFY2(!values.contains(id), qPrintable(QStringLiteral("重复 value: %1").arg(id)));
        QVERIFY2(!labels.contains(label), qPrintable(QStringLiteral("重复 label: %1").arg(label)));
        values.insert(id);
        labels.insert(label);

        if (id == QLatin1String("auto"))
            continue;

        const QString country = option.value(QStringLiteral("country")).toString();
        if (country == QLatin1String("CN")) {
            QVERIFY2(cnPattern.match(id).hasMatch(),
                     qPrintable(QStringLiteral("中国地区 ID 形态不符: %1").arg(id)));
        } else {
            QVERIFY2(intlPattern.match(id).hasMatch(),
                     qPrintable(QStringLiteral("国际城市 ID 形态不符: %1").arg(id)));
        }

        const QJsonValue latitude = option.value(QStringLiteral("latitude"));
        const QJsonValue longitude = option.value(QStringLiteral("longitude"));
        QVERIFY2(latitude.isDouble(), qPrintable(QStringLiteral("%1 缺纬度").arg(id)));
        QVERIFY2(longitude.isDouble(), qPrintable(QStringLiteral("%1 缺经度").arg(id)));
        QVERIFY2(latitude.toDouble() >= -90 && latitude.toDouble() <= 90,
                 qPrintable(QStringLiteral("%1 纬度越界").arg(id)));
        QVERIFY2(longitude.toDouble() >= -180 && longitude.toDouble() <= 180,
                 qPrintable(QStringLiteral("%1 经度越界").arg(id)));
        QVERIFY2(!(qFuzzyIsNull(latitude.toDouble()) && qFuzzyIsNull(longitude.toDouble())),
                 qPrintable(QStringLiteral("%1 坐标是 0,0").arg(id)));
    }
}

void TestRegions::chineseCoordinatesStayInCountryBounds()
{
    // 不追求精确边界，只拦截半球/经纬度写反这类灾难性错误。
    const QJsonArray options = m_root.value(QStringLiteral("options")).toArray();
    for (const QJsonValue &value : options) {
        const QJsonObject option = value.toObject();
        if (option.value(QStringLiteral("country")).toString() != QLatin1String("CN"))
            continue;
        const double latitude = option.value(QStringLiteral("latitude")).toDouble();
        const double longitude = option.value(QStringLiteral("longitude")).toDouble();
        const QString id = option.value(QStringLiteral("value")).toString();
        QVERIFY2(latitude > 3.0 && latitude < 54.0,
                 qPrintable(QStringLiteral("%1 纬度 %2 不在中国范围内").arg(id).arg(latitude)));
        QVERIFY2(longitude > 73.0 && longitude < 136.0,
                 qPrintable(QStringLiteral("%1 经度 %2 不在中国范围内").arg(id).arg(longitude)));
    }
}

void TestRegions::labelsAndKeywordsAreSearchable()
{
    const QJsonArray options = m_root.value(QStringLiteral("options")).toArray();
    for (const QJsonValue &value : options) {
        const QJsonObject option = value.toObject();
        const QString id = option.value(QStringLiteral("value")).toString();
        const QString label = option.value(QStringLiteral("label")).toString();
        const QString labelEn = option.value(QStringLiteral("label[en]")).toString();
        QVERIFY2(!labelEn.isEmpty(), qPrintable(QStringLiteral("%1 缺 label[en]").arg(id)));

        const QJsonArray keywords = option.value(QStringLiteral("keywords")).toArray();
        QVERIFY2(!keywords.isEmpty(), qPrintable(QStringLiteral("%1 缺 keywords").arg(id)));

        bool hasChinese = false;
        bool hasAscii = false;
        QStringList seen;
        for (const QJsonValue &keywordValue : keywords) {
            QVERIFY(keywordValue.isString());
            const QString keyword = keywordValue.toString().trimmed();
            QVERIFY2(!keyword.isEmpty(), qPrintable(QStringLiteral("%1 有空 keyword").arg(id)));
            QVERIFY2(!seen.contains(keyword, Qt::CaseInsensitive),
                     qPrintable(QStringLiteral("%1 keyword 重复: %2").arg(id, keyword)));
            seen.append(keyword);
            if (keyword.contains(label) || label.contains(keyword))
                hasChinese = true;
            if (hasAsciiLower(keyword.toLower()) || keyword.contains(labelEn, Qt::CaseInsensitive))
                hasAscii = true;
        }
        QVERIFY2(hasChinese, qPrintable(QStringLiteral("%1 的 keywords 未包含地区名").arg(id)));
        QVERIFY2(hasAscii, qPrintable(QStringLiteral("%1 的 keywords 缺拉丁/英文检索词").arg(id)));
    }
}

QTEST_GUILESS_MAIN(TestRegions)

#include "tst_regions.moc"
