// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "settingssearch.h"

#include <QRegularExpression>
#include <QStringList>
#include <QVariantMap>
#include <QVector>

namespace {

// 常见灾难性回溯形态的保守拦截：被量词修饰的分组内部又出现量词
//（如 (a+)+、(\w*)*、(.{2,})*）。地区列表这种小字典本身不会触发，
// 但搜索框的输入完全来自用户，不能用一次手滑把设置面板卡死。
bool hasNestedQuantifier(const QString &pattern)
{
    QVector<bool> groupHasQuantifier;
    bool inCharacterClass = false;

    for (qsizetype i = 0; i < pattern.size(); ++i) {
        const QChar ch = pattern.at(i);
        if (ch == QLatin1Char('\\')) {
            ++i; // 跳过转义目标（\| \( 等不参与分组/量词判断）
            continue;
        }
        if (inCharacterClass) {
            if (ch == QLatin1Char(']'))
                inCharacterClass = false;
            continue;
        }
        if (ch == QLatin1Char('[')) {
            inCharacterClass = true;
            continue;
        }
        if (ch == QLatin1Char('(')) {
            groupHasQuantifier.append(false);
            continue;
        }
        if (ch == QLatin1Char(')')) {
            const bool innerHasQuantifier = groupHasQuantifier.isEmpty()
                ? false
                : groupHasQuantifier.takeLast();

            bool quantified = false;
            if (i + 1 < pattern.size()) {
                const QChar next = pattern.at(i + 1);
                quantified = next == QLatin1Char('+') || next == QLatin1Char('*')
                    || next == QLatin1Char('?') || next == QLatin1Char('{');
            }
            if (quantified && innerHasQuantifier)
                return true;
            if (!groupHasQuantifier.isEmpty() && (innerHasQuantifier || quantified))
                groupHasQuantifier.last() = true;
            continue;
        }
        if (ch == QLatin1Char('?')) {
            const bool previousIsGroupOpen = i > 0 && pattern.at(i - 1) == QLatin1Char('(');
            if (previousIsGroupOpen)
                continue; // (?:...)、(?=...)、(?<name>...) 的 '?' 不是量词
            if (!groupHasQuantifier.isEmpty())
                groupHasQuantifier.last() = true;
            continue;
        }
        if (ch == QLatin1Char('+') || ch == QLatin1Char('*') || ch == QLatin1Char('{')) {
            if (!groupHasQuantifier.isEmpty())
                groupHasQuantifier.last() = true;
        }
    }
    return false;
}

bool matchesText(const QRegularExpression &regex, const QString &text)
{
    return !text.isEmpty() && regex.match(text).hasMatch();
}

bool optionMatches(const QVariantMap &option, const QRegularExpression &regex)
{
    if (matchesText(regex, option.value(QStringLiteral("value")).toString()))
        return true;
    if (matchesText(regex, option.value(QStringLiteral("label")).toString()))
        return true;

    // 本地化标签之外保留全部 label[xx]：用英文关键字搜中文地区时，
    // label[en] 是唯一命中的字段。
    for (auto it = option.constBegin(); it != option.constEnd(); ++it) {
        if (it.key().startsWith(QLatin1String("label["))
            && matchesText(regex, it.value().toString())) {
            return true;
        }
    }

    const QVariant keywordsVar = option.value(QStringLiteral("keywords"));
    if (keywordsVar.typeId() == QMetaType::QStringList) {
        const QStringList keywords = keywordsVar.toStringList();
        for (const QString &keyword : keywords) {
            if (matchesText(regex, keyword))
                return true;
        }
    } else {
        const QVariantList keywords = keywordsVar.toList();
        for (const QVariant &keyword : keywords) {
            if (matchesText(regex, keyword.toString()))
                return true;
        }
    }

    // schema 级/选项级 matchFields：额外参与匹配的字段名（如 country）
    const QVariantList fieldsVar = option.value(QStringLiteral("matchFields")).toList();
    for (const QVariant &field : fieldsVar) {
        const QString fieldName = field.toString();
        if (!fieldName.isEmpty() && matchesText(regex, option.value(fieldName).toString()))
            return true;
    }

    return false;
}

} // namespace

SettingsSearch::SettingsSearch(QObject *parent)
    : QObject(parent)
{
}

bool SettingsSearch::isValidPattern(const QString &pattern) const
{
    if (pattern.size() > kMaxPatternLength)
        return false;
    if (pattern.isEmpty())
        return true;
    if (hasNestedQuantifier(pattern))
        return false;

    const QRegularExpression regex(pattern,
                                   QRegularExpression::CaseInsensitiveOption
                                       | QRegularExpression::DontCaptureOption
                                       | QRegularExpression::UseUnicodePropertiesOption);
    return regex.isValid();
}

QVariantList SettingsSearch::filter(const QVariantList &options, const QString &pattern) const
{
    if (pattern.isEmpty())
        return options;
    if (!isValidPattern(pattern))
        return {};

    const QRegularExpression regex(pattern,
                                   QRegularExpression::CaseInsensitiveOption
                                       | QRegularExpression::DontCaptureOption
                                       | QRegularExpression::UseUnicodePropertiesOption);
    if (!regex.isValid())
        return {};

    QVariantList result;
    result.reserve(options.size());
    for (const QVariant &optionVar : options) {
        if (!optionVar.canConvert<QVariantMap>())
            continue;
        const QVariantMap option = optionVar.toMap();
        if (optionMatches(option, regex))
            result.append(option);
    }
    return result;
}
