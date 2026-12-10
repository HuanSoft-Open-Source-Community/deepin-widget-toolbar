// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include "widgethost.h"

#include "widgetmanager.h"
#include "widgetschema.h"
#include "widgettoolbarpanel.h"
#include "windowguard.h"

#include <QDebug>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QQuickWindow>
#include <QUrl>
#include <QVariantList>

#include <cmath>

WidgetHost::WidgetHost(WidgetManager *manager, QObject *parent)
    : QObject(parent)
    , m_manager(manager)
{
}

bool WidgetHost::saveConfig(const QString &instanceId, const QVariantMap &values)
{
    if (!m_manager)
        return false;

    // image 类型的值落盘前校验（空串 = 未设置；非空必须是相对 dataDir 的
    // 相对路径）：小组件自身也能经本入口回写配置，无效值（如 ".." 上跳）
    // 会让图片读取逃出实例目录。无效键剔除后保存其余键（配置面板每次全量
    // 保存，直接拒绝会导致该实例所有配置改不动）
    QVariantMap sanitized = values;
    const QString widgetId = m_manager->instanceWidgetId(instanceId);
    if (!widgetId.isEmpty()) {
        const QVariantList schema = m_manager->widgetSettingsSchema(widgetId);
        for (const QVariant &entryVar : schema) {
            const QVariantMap entry = entryVar.toMap();
            if (entry.value(QStringLiteral("type")).toString() != QLatin1String("image"))
                continue;
            const QString key = entry.value(QStringLiteral("key")).toString();
            if (!sanitized.contains(key))
                continue;
            const QString value = sanitized.value(key).toString();
            if (!WidgetSchema::isValidImageValue(value)) {
                qWarning() << "WidgetHost::saveConfig: reject invalid image value"
                           << "for key" << key << "of instance" << instanceId;
                sanitized.remove(key);
            }
        }
    }

    return m_manager->saveInstanceConfig(instanceId, sanitized);
}

// 与设置面板同源：都走 manager 的 widgetSettingsSchema（其 enum 选项
// 已在 parseSettingsSchema 阶段从 optionsFile 加载并本地化）。settingOption
// 与 settingOptions 共用本函数，避免两处对 key 的解析出现分歧。
namespace {
QVariantMap settingsEntry(const WidgetManager *manager,
                          const QString &instanceId,
                          const QString &key)
{
    if (!manager || instanceId.isEmpty() || key.isEmpty())
        return {};

    const QString widgetId = manager->instanceWidgetId(instanceId);
    if (widgetId.isEmpty())
        return {};

    const QVariantList schema = manager->widgetSettingsSchema(widgetId);
    for (const QVariant &entryVar : schema) {
        const QVariantMap candidate = entryVar.toMap();
        if (candidate.value(QStringLiteral("key")).toString() == key)
            return candidate;
    }
    return {};
}
} // namespace

QVariantList WidgetHost::settingOptions(const QString &instanceId, const QString &key) const
{
    const QVariantMap entry = settingsEntry(m_manager, instanceId, key);
    if (entry.isEmpty() || entry.value(QStringLiteral("type")).toString() != QLatin1String("enum"))
        return {};
    return entry.value(QStringLiteral("options")).toList();
}

QVariantMap WidgetHost::settingOption(const QString &instanceId, const QString &key) const
{
    QVariantMap result;
    const QVariantMap entry = settingsEntry(m_manager, instanceId, key);
    if (entry.isEmpty() || entry.value(QStringLiteral("type")).toString() != QLatin1String("enum"))
        return result;

    const QVariantList options = entry.value(QStringLiteral("options")).toList();
    if (options.isEmpty())
        return result;

    const QVariantMap values = m_manager->instanceConfig(instanceId);
    const QVariant current = values.contains(key)
        ? values.value(key)
        : entry.value(QStringLiteral("default"));

    // 当前值找不到对应选项（非法/旧版本残留）返回空 map，由调用方回退默认值。
    // 匹配规则与设置面板共用 WidgetSchema::selectedOption（类型优先、字符串
    // 表示兜底），避免两处对数值/空串选项的判断不一致。
    const QVariantMap selected = WidgetSchema::selectedOption(options, current);
    if (selected.isEmpty())
        return result;

    const QVariant value = selected.value(QStringLiteral("value"));
    result.insert(QStringLiteral("value"), value);

    QString label = selected.value(QStringLiteral("label")).toString();
    if (label.isEmpty())
        label = value.toString();
    result.insert(QStringLiteral("label"), label);

    // 英文标签：天气地区列表用它做跨语言展示/搜索；没有 label[en] 时
    // 回退当前本地化标签，保证字段始终存在。
    QString englishLabel = selected.value(QStringLiteral("label[en]")).toString();
    if (englishLabel.isEmpty())
        englishLabel = label;
    result.insert(QStringLiteral("label[en]"), englishLabel);

    const QVariant keywordsVar = selected.value(QStringLiteral("keywords"));
    if (keywordsVar.typeId() == QMetaType::QStringList) {
        result.insert(QStringLiteral("keywords"), keywordsVar.toStringList());
    } else {
        QStringList keywords;
        const QVariantList keywordList = keywordsVar.toList();
        for (const QVariant &keyword : keywordList) {
            const QString text = keyword.toString();
            if (!text.isEmpty())
                keywords.append(text);
        }
        result.insert(QStringLiteral("keywords"), keywords);
    }

    // 坐标字段始终存在：有合法坐标时给 double，否则给无效 QVariant
    //（QML 侧为 undefined），避免调用方把缺失坐标当成 0,0。
    for (const char *coordinate : {"latitude", "longitude"}) {
        const QString name = QLatin1String(coordinate);
        bool ok = false;
        const double number = selected.value(name).toDouble(&ok);
        if (ok && std::isfinite(number))
            result.insert(name, number);
        else
            result.insert(name, QVariant());
    }

    return result;
}

QStringList WidgetHost::usedZones(const QString &excludingInstanceId)
{
    if (!m_manager)
        return QStringList();
    return m_manager->usedZones(excludingInstanceId);
}

void WidgetHost::activateWindow()
{
    // 契约：宿主单例必须以面板为 parent（widgettoolbarpanel.cpp 注册时如此传入），
    // 面板窗口由它取出交给 WindowGuard 直设 X 输入焦点。若将来改挂到别的 parent，
    // 这里会取不到面板——静默返回会让"便签点了却打不进字"变得无从下手，故告警。
    auto *panel = qobject_cast<WidgetToolbarPanel *>(parent());
    if (!panel) {
        qWarning() << "WidgetHost::activateWindow: parent is not WidgetToolbarPanel;"
                   << "keyboard focus request dropped (check the singleton registration)";
        return;
    }
    WindowGuard::ensureKeyboardFocus(panel->rootWindow());
}

void WidgetHost::requestOpenAppPicker(const QString &instanceId, int index)
{
    Q_EMIT openAppPickerRequested(instanceId, index);
}

// 实例数据目录（image 等实例文件统一放在 <dataDir>/<instanceId>/ 子目录）。
// instanceId 来自实例表（UUID），这里仍防御性拒绝含路径分隔符/".." 的值，
// 保证目标目录固定在实例子目录内
static QString instanceDataDir(WidgetManager *manager, const QString &instanceId)
{
    if (!manager || instanceId.isEmpty())
        return QString();
    if (instanceId.contains(QLatin1Char('/')) || instanceId.contains(QLatin1String("..")))
        return QString();
    const QString widgetId = manager->instanceWidgetId(instanceId);
    if (widgetId.isEmpty())
        return QString();
    const QString dataDir = manager->widgetDataDir(widgetId);
    return dataDir.isEmpty() ? QString() : dataDir;
}

QString WidgetHost::importInstanceImage(const QString &instanceId, const QString &sourceFilePath)
{
    const QString dataDir = instanceDataDir(m_manager, instanceId);
    if (dataDir.isEmpty())
        return QString();

    // 文件对话框可能回传 file:// URL，统一归一化为本地路径
    const QUrl sourceUrl(sourceFilePath);
    const QString source = sourceUrl.isLocalFile() ? sourceUrl.toLocalFile() : sourceFilePath;
    const QFileInfo sourceInfo(source);
    if (!sourceInfo.isFile())
        return QString();

    static const QStringList kImageSuffixes = {
        QStringLiteral("png"), QStringLiteral("jpg"), QStringLiteral("jpeg"),
        QStringLiteral("bmp"), QStringLiteral("webp")
    };
    const QString suffix = sourceInfo.suffix().toLower();
    if (!kImageSuffixes.contains(suffix))
        return QString();

    const QDir instanceDir(dataDir + QLatin1Char('/') + instanceId);
    if (!instanceDir.exists() && !QDir().mkpath(instanceDir.absolutePath()))
        return QString();

    // 目标名 img-<毫秒时间戳>.<后缀>，撞名时追加序号
    const QString base = QStringLiteral("img-")
        + QString::number(QDateTime::currentMSecsSinceEpoch());
    QString fileName = base + QLatin1Char('.') + suffix;
    for (int attempt = 1; QFile::exists(instanceDir.filePath(fileName)); ++attempt) {
        if (attempt >= 100)
            return QString();
        fileName = base + QLatin1Char('-') + QString::number(attempt)
            + QLatin1Char('.') + suffix;
    }

    const QString target = instanceDir.filePath(fileName);
    if (!QFile::copy(source, target)) {
        qWarning() << "WidgetHost::importInstanceImage: copy failed"
                   << source << "->" << target;
        return QString();
    }
    return instanceId + QLatin1Char('/') + fileName;
}

bool WidgetHost::removeInstanceImage(const QString &instanceId, const QString &relativePath)
{
    const QString dataDir = instanceDataDir(m_manager, instanceId);
    if (dataDir.isEmpty())
        return false;

    // 只允许删除实例子目录内的文件：拒绝绝对路径与 ".."，再做规范化与
    // 符号链接解析双重校验（防符号链接把删除目标指到实例目录外）
    if (relativePath.isEmpty() || relativePath.startsWith(QLatin1Char('/'))
        || relativePath.contains(QLatin1String("..")))
        return false;

    const QString instanceDirPath = QDir::cleanPath(dataDir + QLatin1Char('/') + instanceId);
    const QString instanceDirCanonical = QFileInfo(instanceDirPath).canonicalFilePath();
    if (instanceDirCanonical.isEmpty())
        return false;

    const QString absolute = QDir::cleanPath(instanceDirPath + QLatin1Char('/') + relativePath);
    if (!absolute.startsWith(instanceDirCanonical + QLatin1Char('/')))
        return false;

    const QString canonicalFile = QFileInfo(absolute).canonicalFilePath();
    if (canonicalFile.isEmpty()
        || !canonicalFile.startsWith(instanceDirCanonical + QLatin1Char('/')))
        return false;

    return QFile::remove(absolute);
}
