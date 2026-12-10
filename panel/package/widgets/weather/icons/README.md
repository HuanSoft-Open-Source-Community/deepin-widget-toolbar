# 天气图标资源

本目录是「天气」内置小组件的随包图标，全部为 **本项目原创手写 SVG**：
不含任何第三方图标集的路径、字体、位图或描摹产物，因此不存在额外的
归属/许可义务。与工程其余源码一致，按
[GPL-3.0-or-later](../../../../../LICENSE) 授权使用与再分发
（`SPDX-License-Identifier: GPL-3.0-or-later`）。

## 文件

| 文件 | 语义 | 备注 |
| --- | --- | --- |
| `weather.svg` | 小组件本身图标（晴 + 云） | manifest / 组件选择器使用 |
| `clear-day.svg` | 晴（白天） | WMO 0、1（白天） |
| `clear-night.svg` | 晴（夜间） | WMO 0、1（夜间） |
| `partly-cloudy.svg` | 多云（白天） | WMO 1、2 |
| `partly-cloudy-night.svg` | 多云（夜间） | WMO 1、2（夜间） |
| `cloudy.svg` | 阴 | WMO 3，以及天气码缺失时的兜底 |
| `fog.svg` | 雾 | WMO 45、48 |
| `drizzle.svg` | 毛毛雨 | WMO 51、53、55 |
| `rain.svg` | 雨 | WMO 61–65、80–82 |
| `snow.svg` | 雪 | WMO 71–77、85、86 |
| `sleet.svg` | 雨夹雪 / 冻雨 | WMO 56、57、66、67 |
| `thunderstorm.svg` | 雷暴 | WMO 95–99 |

## 设计约束

- 画布统一 `24×24`、`viewBox="0 0 24 24"`，只使用路径、直线、圆与圆角矩形，
  无滤镜、无渐变、无外链、无嵌入字体，便于任意缩放与高分屏渲染。
- 描边宽度 1.6–1.8，端点为圆角；主体颜色取中间明度（太阳 `#F0A81E`、
  云 `#A9B7C6`、雨 `#5B9BD5`、雪 `#E8F1FA` 等），在深色与浅色主题下都
  保持足够对比度，不随主题切换换色。
- 图标由 `WeatherData.iconForKind(kind)` 返回相对路径 `icons/<kind>.svg`；
  资源经 `panel/widgetresources.qrc` 以 `weather/icons/<name>.svg` 别名编入
  二进制，运行时按 QML 相对 URL 解析，构建与安装过程不访问网络。
- 天气码到图标的映射与缺失码兜底规则见上一级 `weatherdata.js` 的
  `weatherKind()` / `KIND_ICONS`；新增图标时必须同步该映射、本表与 qrc。

## 绘制/修改约定

- 保持 24×24 网格整数/半整数对齐；新增文件必须在 `panel/widgetresources.qrc`
  增加对应 `<file alias="weather/icons/...">` 条目。
- 如需新增第三方素材，必须同时更新本文件：写明源项目、版本、许可证与链接，
  并确认与 GPL-3.0-or-later 兼容；来源不明或许可不清晰的素材一律不得加入。
