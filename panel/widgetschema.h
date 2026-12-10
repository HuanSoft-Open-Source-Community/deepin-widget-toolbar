// SPDX-FileCopyrightText: 2025 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

// manifest 配置 schema 的纯函数工具：
// 本地化字段展开、QML 消费转换、默认配置与合法 key 提取。
namespace WidgetSchema {

// manifest 多语言字段键：base[<locale>] 形式。返回当前系统 locale 的完整键
//（如 label[en_US]）；仅为兼容旧调用保留，新代码应使用 localizedValue()。
QString localeKey(const QString &base);

// 本地化字段候选键（按优先级，见 localizedValue）：
//   base[<full locale>]、base[<language>]、base
// localeName 为空表示系统 locale；测试可显式传 "en_US" / "zh-CN"。
// 键匹配大小写不敏感，且 '-' 与 '_' 等价（label[en-US] 命中 label[en_US]）。
QStringList localeKeys(const QString &base, const QString &localeName = QString());

// 按 localeKeys() 候选顺序取第一个非空字符串；无本地化命中时回退 base
// 字段本身；仍为空返回空字符串。settings 的 label、enum option 的 label
// 与 WidgetHost.settingOption 共用本函数，避免各写一套 locale 规则。
QString localizedValue(const QJsonObject &object, const QString &base,
                       const QString &localeName = QString());

// 将 manifest 配置项 schema 转为 QML 可消费的 QVariantList，
// 并把 label[zh_CN] 等本地化字段展开为 label（候选顺序同 localizedValue）。
// packageDir 为小组件目录（文件系统路径或 ":/..." 资源路径）：enum 项声明
// optionsFile 时从该目录加载选项；为空则只处理 inline options。
// localeName 供测试显式指定 locale；为空表示系统 locale。
QVariantList parseSettingsSchema(const QJsonArray &entries,
                                 const QString &packageDir = QString(),
                                 const QString &localeName = QString());

// 从小组件目录加载 enum 的 optionsFile（如天气的 regions.json）。
// relative 必须是相对 packageDir 的 .json 路径，或 ":/widgets/..." 资源路径；
// 拒绝绝对路径、".."、反斜杠与非 .json 文件。文件内容可为选项数组或
// { "options": [...] }。返回 false 表示文件级失败（调用方必须回退 inline
// options 并记录 warning），单条选项非法只跳过该条。
// value 接受 string（含空串）、有限 number、bool，保留原始类型；
// label 按 localizedValue() 解析；坐标必须成对且有限、在合法范围内。
// maxBytes 为读取上限（默认 1 MiB），超限视为失败。
bool loadOptionsFile(const QString &packageDir, const QString &relative,
                     QVariantList *options, qint64 maxBytes = 1024 * 1024,
                     const QString &localeName = QString());

// 在 enum options 中定位当前值对应的选项：优先 QVariant 类型与值完全相等，
// 其次字符串表示相同（兼容旧配置把数字写成字符串）。无匹配返回空 map。
QVariantMap selectedOption(const QVariantList &options, const QVariant &current);

QStringList schemaKeys(const QVariantList &schema);
QVariantMap defaultConfig(const QVariantList &schema);

// manifest settings 已知类型集合（含宿主内置扩展，1.10 新增 slider；
// 1.11 起设置项可选声明 lockWhen 联动字段，类型集合本身不变）
bool isKnownSettingType(const QString &type);

// image 类型值合法性：空串 = 未设置；非空必须是相对 dataDir 的相对路径
//（不以 "/" 开头、不含 ".."），防止配置把图片指到实例目录之外
bool isValidImageValue(const QString &value);

} // namespace WidgetSchema
