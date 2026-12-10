// SPDX-FileCopyrightText: 2026 UnionTech Software Technology Co., Ltd.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <QObject>
#include <QString>
#include <QVariantList>

// 设置项选项搜索代理（QML 单例 org.deepin.widgettoolbar/SettingsSearch）。
//
// 大列表 enum（如天气的地区列表，含 450+ 项）由设置面板的搜索对话框调用：
// 用户在输入框里输的是正则（团队需求“设置内支持正则搜索地区”），因此这里
// 统一负责模式编译与匹配，避免每个 delegate 各自 QRegularExpression。
class SettingsSearch : public QObject
{
    Q_OBJECT
public:
    // 正则长度上限：限制匹配成本，也避免把整段设置文本误当模式
    static constexpr int kMaxPatternLength = 128;

    explicit SettingsSearch(QObject *parent = nullptr);

    // 模式是否可用：空模式合法（表示不过滤）；超长、编译失败或存在
    // 灾难性回溯风险的嵌套量词（如 (a+)+）一律拒绝。
    Q_INVOKABLE bool isValidPattern(const QString &pattern) const;

    // 按模式过滤选项：大小写不敏感；匹配 label（含所有 label[<locale>]）、
    // value、keywords 与选项 matchFields 指定字段；空模式返回全部；
    // 非法模式返回空列表（由 UI 显示错误提示，绝不崩溃）。
    Q_INVOKABLE QVariantList filter(const QVariantList &options, const QString &pattern) const;
};
