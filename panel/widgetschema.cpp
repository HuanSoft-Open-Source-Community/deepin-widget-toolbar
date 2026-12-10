// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "widgetschema.h"

#include <QDebug>
#include <QDir>
#include <QFile>
#include <QHash>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QStringList>

#include <cmath>
#include <limits>

namespace WidgetSchema {

namespace {

// 选项文件与选项条数上限：地区列表当前约 450 条，5000 条足够覆盖
// 后续扩容，同时防止恶意/损坏文件把设置面板拖死。
constexpr int kMaxOptions = 5000;
constexpr qint64 kDefaultMaxOptionsFileBytes = 1024 * 1024;

// keywords 允许两种写法：数组 ["a","b"] 或单个字符串 "a"。
// 统一归一化为去空、去重、保序的 QStringList，供 QML 与搜索共用。
QStringList normalizedKeywords(const QVariant &raw)
{
    QStringList keywords;
    const auto append = [&keywords](const QString &value) {
        const QString trimmed = value.trimmed();
        if (!trimmed.isEmpty() && !keywords.contains(trimmed))
            keywords.append(trimmed);
    };

    if (raw.typeId() == QMetaType::QString) {
        const QString text = raw.toString();
        const QStringList parts = text.split(QRegularExpression(QStringLiteral("[,;]")),
                                            Qt::SkipEmptyParts);
        for (const QString &part : parts)
            append(part);
        return keywords;
    }

    if (raw.typeId() == QMetaType::QStringList) {
        const QStringList list = raw.toStringList();
        for (const QString &value : list)
            append(value);
        return keywords;
    }

    const QVariantList list = raw.toList();
    for (const QVariant &value : list)
        append(value.toString());
    return keywords;
}

// locale 归一化：en-US → en_US；空则取系统 locale。
QString normalizedLocaleName(const QString &localeName)
{
    QString name = localeName.trimmed();
    if (name.isEmpty())
        name = QLocale::system().name();
    name.replace(QLatin1Char('-'), QLatin1Char('_'));
    return name;
}

// 字段键比较用：大小写不敏感，'-' 与 '_' 等价（label[en-US] ≡ label[en_US]）。
QString normalizedLookupKey(const QString &key)
{
    QString normalized = key;
    normalized.replace(QLatin1Char('-'), QLatin1Char('_'));
    return normalized.toLower();
}

// 选项 value 去重键：类型 + 字符串表示，避免数值 1 与字符串 "1" 混用。
QString optionValueKey(const QVariant &value)
{
    return QString::number(value.typeId()) + QLatin1Char(':') + value.toString();
}

// 规范化单个选项：
//  - value 接受 string（含空串，空串是 spectrum 主题色等既有语义）、有限
//    number、bool，并保留原始 QVariant 类型（避免设置面板严格比较失配）；
//    对象/数组/null/NaN/Infinity 拒绝；
//  - label 按 locale 候选解析，缺省回退 String(value)；
//  - keywords 归一化为 QStringList；
//  - latitude/longitude 必须成对、有限且在合法范围内；只有一半或越界的
//    选项无法用于定位，整条跳过，避免下游把坏坐标当真。
// 返回值 false 表示该选项非法。
bool normalizeOption(const QJsonObject &object, const QString &localeName,
                     QVariantMap *out)
{
    if (!out)
        return false;

    const QJsonValue valueValue = object.value(QStringLiteral("value"));
    QVariant value;
    if (valueValue.isString()) {
        value = valueValue.toString();
    } else if (valueValue.isBool()) {
        value = valueValue.toBool();
    } else if (valueValue.isDouble()) {
        const double number = valueValue.toDouble();
        if (!std::isfinite(number))
            return false;
        value = number;
    } else {
        return false;
    }

    QVariantMap option = object.toVariantMap();
    option.insert(QStringLiteral("value"), value);

    QString label = localizedValue(object, QStringLiteral("label"), localeName);
    if (label.isEmpty())
        label = value.toString();
    option.insert(QStringLiteral("label"), label);

    option.insert(QStringLiteral("keywords"), normalizedKeywords(object.value(QStringLiteral("keywords")).toVariant()));

    const bool hasLatitude = object.contains(QStringLiteral("latitude"));
    const bool hasLongitude = object.contains(QStringLiteral("longitude"));
    if (hasLatitude || hasLongitude) {
        if (!hasLatitude || !hasLongitude)
            return false;

        constexpr double nan = std::numeric_limits<double>::quiet_NaN();
        const double latitude = object.value(QStringLiteral("latitude")).toDouble(nan);
        const double longitude = object.value(QStringLiteral("longitude")).toDouble(nan);
        if (!std::isfinite(latitude) || !std::isfinite(longitude)
            || latitude < -90.0 || latitude > 90.0
            || longitude < -180.0 || longitude > 180.0) {
            return false;
        }
        option.insert(QStringLiteral("latitude"), latitude);
        option.insert(QStringLiteral("longitude"), longitude);
    }

    *out = option;
    return true;
}

// optionsFile 的路径安全校验：允许相对 packageDir 的 .json，或内置组件
// 的 ":/widgets/..." 资源路径；拒绝绝对路径、".."、反斜杠与非 JSON 文件。
bool isSafeOptionsFilePath(const QString &relative, bool *isResource)
{
    if (isResource)
        *isResource = false;
    if (relative.isEmpty())
        return false;

    if (relative.startsWith(QLatin1String(":/"))) {
        if (isResource)
            *isResource = true;
        return relative.startsWith(QLatin1String(":/widgets/"))
            && relative.endsWith(QLatin1String(".json"), Qt::CaseInsensitive);
    }

    if (relative.startsWith(QLatin1Char('/')) || relative.contains(QLatin1Char('\\')))
        return false;
    const QStringList segments = relative.split(QLatin1Char('/'));
    for (const QString &segment : segments) {
        if (segment == QLatin1String("..") || segment == QLatin1String("."))
            return false;
    }
    return relative.endsWith(QLatin1String(".json"), Qt::CaseInsensitive);
}

} // namespace

QString localeKey(const QString &base)
{
    const QStringList keys = localeKeys(base);
    return keys.isEmpty() ? base : keys.first();
}

QStringList localeKeys(const QString &base, const QString &localeName)
{
    const QString locale = normalizedLocaleName(localeName);
    QStringList keys;
    const auto append = [&keys, &base](const QString &suffix) {
        if (suffix.isEmpty())
            return;
        const QString key = base + QLatin1Char('[') + suffix + QLatin1Char(']');
        if (!keys.contains(key))
            keys.append(key);
    };

    if (!locale.isEmpty()) {
        append(locale);
        const QString language = locale.section(QLatin1Char('_'), 0, 0);
        if (language.compare(locale, Qt::CaseInsensitive) != 0)
            append(language);
    }
    if (!keys.contains(base))
        keys.append(base);
    return keys;
}

QString localizedValue(const QJsonObject &object, const QString &base,
                       const QString &localeName)
{
    if (object.isEmpty() || base.isEmpty())
        return QString();

    // 对象键一次归一化：manifest 可能写 label[en_US] / label[en-US] /
    // label[EN_us]，都应与候选键等价。
    QHash<QString, QString> keysByNormalized;
    for (auto it = object.constBegin(); it != object.constEnd(); ++it)
        keysByNormalized.insert(normalizedLookupKey(it.key()), it.key());

    const QStringList candidates = localeKeys(base, localeName);
    for (const QString &candidate : candidates) {
        const auto it = keysByNormalized.constFind(normalizedLookupKey(candidate));
        if (it == keysByNormalized.constEnd())
            continue;
        const QJsonValue value = object.value(it.value());
        if (value.isString() && !value.toString().isEmpty())
            return value.toString();
    }
    return QString();
}

QVariantList parseSettingsSchema(const QJsonArray &entries, const QString &packageDir,
                                 const QString &localeName)
{
    QVariantList result;

    for (const QJsonValue &value : entries) {
        if (!value.isObject())
            continue;
        const QJsonObject obj = value.toObject();
        QVariantMap item = obj.toVariantMap();
        const QString label = localizedValue(obj, QStringLiteral("label"), localeName);
        if (!label.isEmpty())
            item.insert(QStringLiteral("label"), label);

        const QString key = item.value(QStringLiteral("key")).toString();
        const QString type = item.value(QStringLiteral("type")).toString();

        // inline options 同样走规范化（keywords / label / 坐标），保证
        // optionsFile 与 manifest 内嵌两种来源的字段形态一致。
        QVariantList options;
        for (const QJsonValue &optionValue : obj.value(QStringLiteral("options")).toArray()) {
            if (!optionValue.isObject())
                continue;
            QVariantMap option;
            if (!normalizeOption(optionValue.toObject(), localeName, &option)) {
                qWarning() << "WidgetSchema::parseSettingsSchema: skip invalid option for setting"
                           << key;
                continue;
            }
            options.append(option);
        }

        // enum 可把大列表放到小组件目录下的 optionsFile：与设置面板展示、
        // WidgetHost.settingOption 共用同一份数据。加载失败安全回退到
        // inline options（例如权限/文件被删），不能让整个设置面板失效。
        const QString optionsFile = item.value(QStringLiteral("optionsFile")).toString();
        if (type == QLatin1String("enum") && !optionsFile.isEmpty()) {
            QVariantList fileOptions;
            if (loadOptionsFile(packageDir, optionsFile, &fileOptions,
                                kDefaultMaxOptionsFileBytes, localeName)) {
                options = fileOptions;
            } else {
                qWarning() << "WidgetSchema::parseSettingsSchema: failed to load optionsFile"
                           << optionsFile << "for setting" << key
                           << "- falling back to inline options";
            }
        }

        if (!options.isEmpty()) {
            // schema 级 matchFields 下发到每个选项，供 SettingsSearch 扩展
            // 可搜索字段（选项自带 matchFields 时以选项为准）。
            const QStringList matchFields = item.value(QStringLiteral("matchFields")).toStringList();
            if (!matchFields.isEmpty()) {
                for (QVariant &optionVar : options) {
                    QVariantMap option = optionVar.toMap();
                    if (!option.contains(QStringLiteral("matchFields")))
                        option.insert(QStringLiteral("matchFields"), matchFields);
                    optionVar = option;
                }
            }
            item.insert(QStringLiteral("options"), options);
        }

        if (!key.isEmpty() && !type.isEmpty())
            result.append(item);
    }
    return result;
}

bool loadOptionsFile(const QString &packageDir, const QString &relative,
                     QVariantList *options, qint64 maxBytes,
                     const QString &localeName)
{
    if (!options)
        return false;
    options->clear();
    if (maxBytes <= 0)
        maxBytes = kDefaultMaxOptionsFileBytes;

    const QString rel = relative.trimmed();
    bool isResource = false;
    if (!isSafeOptionsFilePath(rel, &isResource)) {
        qWarning() << "WidgetSchema::loadOptionsFile: unsafe optionsFile path" << relative;
        return false;
    }

    QString path;
    if (isResource) {
        path = rel;
    } else if (packageDir.isEmpty()) {
        qWarning() << "WidgetSchema::loadOptionsFile: missing widget directory for"
                   << relative;
        return false;
    } else if (packageDir.startsWith(QLatin1String(":/"))) {
        path = packageDir + QLatin1Char('/') + rel;
    } else {
        path = QDir(packageDir).filePath(rel);
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        qWarning() << "WidgetSchema::loadOptionsFile: cannot open" << path
                   << file.errorString();
        return false;
    }
    if (file.size() > maxBytes) {
        qWarning() << "WidgetSchema::loadOptionsFile: file too large" << path
                   << file.size() << ">" << maxBytes;
        return false;
    }
    // 多读 1 字节用于识别“大小在读取期间变化/超出上限”的文件
    const QByteArray data = file.read(maxBytes + 1);
    if (data.size() > maxBytes) {
        qWarning() << "WidgetSchema::loadOptionsFile: file exceeds size limit" << path;
        return false;
    }

    QJsonParseError parseError{};
    const QJsonDocument document = QJsonDocument::fromJson(data, &parseError);
    if (parseError.error != QJsonParseError::NoError) {
        qWarning() << "WidgetSchema::loadOptionsFile: invalid JSON in" << path
                   << parseError.errorString() << "at offset" << parseError.offset;
        return false;
    }

    QJsonArray array;
    if (document.isArray()) {
        array = document.array();
    } else if (document.isObject()) {
        array = document.object().value(QStringLiteral("options")).toArray();
    } else {
        qWarning() << "WidgetSchema::loadOptionsFile: unexpected JSON root in" << path;
        return false;
    }
    if (array.isEmpty()) {
        qWarning() << "WidgetSchema::loadOptionsFile: no options in" << path;
        return false;
    }

    QSet<QString> seenValues;
    for (const QJsonValue &entry : array) {
        if (options->size() >= kMaxOptions) {
            qWarning() << "WidgetSchema::loadOptionsFile: option count exceeds"
                       << kMaxOptions << "in" << path << "- extra entries ignored";
            break;
        }
        if (!entry.isObject())
            continue;

        QVariantMap option;
        if (!normalizeOption(entry.toObject(), localeName, &option)) {
            qWarning() << "WidgetSchema::loadOptionsFile: skip invalid option in" << path;
            continue;
        }
        const QVariant value = option.value(QStringLiteral("value"));
        const QString valueKey = optionValueKey(value);
        if (seenValues.contains(valueKey)) {
            qWarning() << "WidgetSchema::loadOptionsFile: duplicate option value"
                       << value << "in" << path << "- ignored";
            continue;
        }
        seenValues.insert(valueKey);
        options->append(option);
    }

    if (options->isEmpty()) {
        qWarning() << "WidgetSchema::loadOptionsFile: no valid options in" << path;
        return false;
    }
    return true;
}

QVariantMap selectedOption(const QVariantList &options, const QVariant &current)
{
    for (const QVariant &optionVar : options) {
        const QVariantMap option = optionVar.toMap();
        if (!option.contains(QStringLiteral("value")))
            continue;
        const QVariant optionValue = option.value(QStringLiteral("value"));
        if (optionValue == current)
            return option;
        // 兼容旧配置把数值选项存成字符串（JSON 历史数据/手工编辑）。
        if (optionValue.canConvert<QString>() && current.canConvert<QString>()
            && optionValue.toString() == current.toString()) {
            return option;
        }
    }
    return {};
}

QStringList schemaKeys(const QVariantList &schema)
{
    QStringList keys;
    for (const QVariant &item : schema) {
        const QString key = item.toMap().value(QStringLiteral("key")).toString();
        if (!key.isEmpty() && !keys.contains(key))
            keys.append(key);
    }
    return keys;
}

QVariantMap defaultConfig(const QVariantList &schema)
{
    QVariantMap config;
    for (const QVariant &item : schema) {
        const QVariantMap entry = item.toMap();
        const QString key = entry.value(QStringLiteral("key")).toString();
        if (!key.isEmpty() && entry.contains(QStringLiteral("default")))
            config.insert(key, entry.value(QStringLiteral("default")));
    }
    return config;
}

bool isKnownSettingType(const QString &type)
{
    static const QStringList kTypes = {
        QStringLiteral("boolean"), QStringLiteral("enum"),
        QStringLiteral("color"), QStringLiteral("font"),
        QStringLiteral("string"), QStringLiteral("integer"),
        QStringLiteral("timezoneList"), QStringLiteral("player"),
        QStringLiteral("launcherList"), QStringLiteral("image"),
        QStringLiteral("slider")
    };
    return kTypes.contains(type);
}

bool isValidImageValue(const QString &value)
{
    if (value.isEmpty())
        return true;
    // 相对 dataDir 的相对路径：禁绝对路径与 ".." 上跳
    return !value.startsWith(QLatin1Char('/')) && !value.contains(QLatin1String(".."));
}

} // namespace WidgetSchema
