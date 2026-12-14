# 小组件接口规范（v1.13）

> 本文档定义 deepin-widget-toolbar 面板（宿主）与小组件之间的开放接口契约。
> 当前宿主接口版本：1.13；兼容 1.0~1.13 小组件（声明更高次版本的组件仍会加载，但宿主会告警）。

## 1. 架构

- **宿主（Panel）**：`org.deepin.ds.widgettoolbar` 侧栏，负责网格布局、生命周期、实例清单持久化、能力代理。
- **小组件（Widget）**：携带 `manifest.json` 的独立 QML 单元，通过本文档接口与宿主交互。
- **布局模型**：网格制。面板在**左/右**为纵向布局：固定 4 列、行数不限、可纵向滚动；面板在**上/下**为横向布局：固定 4 行、列数不限、列从左向右填充、可横向滚动（详见 §4）。最小占位 1 格（1 col × 1 row）。

## 2. 小组件包结构

一个小组件 = 一个目录，包含：

```
<widget-id>/
├── manifest.json     # 必填：清单与元数据
└── main.qml          # 入口（由 manifest.entry 指定）
```

- **内置小组件**：编译进宿主的 qrc 资源（`qrc:/widgets/<id>/`），不可卸载。
- **第三方小组件**：位于 `~/.local/share/org.deepin.ds.widgettoolbar/widgets/<id>/`，
  可通过"添加面板 → 从 .dwpkg 文件安装"导入，可卸载。

## 3. manifest.json 字段

| 字段 | 类型 | 必填 | 说明 |
|---|---|---|---|
| `id` | string | 是 | 全局唯一标识，`^[A-Za-z0-9._-]+$`（反向域名风格，如 `com.example.weather`） |
| `name` | string | 是 | 显示名称（默认语言） |
| `name[zh_CN]` | string | 否 | 指定语言的显示名称（`name[<locale>]` 通用） |
| `description` | string | 否 | 一句话描述 |
| `icon` | string | 否 | 主题图标名（如 `appointment-new`），面板列表中显示。解析顺序：当前图标主题 → hicolor 兜底（均按 XDG 目录结构查找）→ 小组件自带 `icons/<图标名>.svg`（内置组件在 qrc `:/widgets/<id>/icons/`，第三方组件在其安装目录）→ 宿主通用占位图标 |
| `version` | string | 是 | 组件自身版本，语义化版本号，如 `1.0.0`；宿主目前仅用于诊断（调试日志里记 `id@version`），不参与加载判定 |
| `apiVersion` | string | 是 | 所需接口版本，当前为 `1.13`。宿主实现 `1.0`~`1.13`：主版本必须为 `1`（否则拒绝加载并告警），次版本高于宿主时**照常加载**但会打告警（缺的只是宿主尚未提供的能力，组件应自行降级） |
| `author` | string | 否 | 作者 |
| `runtime` | string | 否 | 渲染运行时，当前仅支持 `qml`（默认值） |
| `entry` | string | 是 | 入口文件（相对小组件目录），如 `main.qml` |
| `defaultSize` | object | 是 | 默认占位 `{ "cols": 2, "rows": 2 }`；`cols ∈ [1,4]`，`rows ≥ 1` |
| `sizes` | array | 否 | 可选尺寸数组，元素为 `{ "cols": 1, "rows": 1 }`；缺失时只允许 `defaultSize`，且 `defaultSize` 必须包含在其中 |
| `actions` | array | 否 | 右键自定义动作（1.8 新增），元素为 `{ "id": "...", "label": "...", "label[<locale>]" }`；`id` 与 `label` 必填且非空（非法项直接丢弃，未声明时保持空列表）。宿主按声明顺序把动作渲染在右键菜单尺寸项之后、配置/移除之前，点击时回调小组件根对象的 `actionTriggered(actionId)`（根对象未实现该函数则安全忽略） |
| `requiresNetwork` | bool | 否 | 声明组件需要访问网络（1.9 新增）；宿主在用户首次添加此类组件时弹出"使用网络服务提示"协议弹窗，同意（DConfig `networkConsentGranted`，全局一次、重启保留）后方可添加；仅接受 JSON bool，非 bool 值按 `false` 处理 |
| `requiresLocation` | bool | 否 | 声明组件需要读取系统位置（1.13 新增）；宿主在添加此类组件时先弹出位置授权弹窗，同意（DConfig `locationConsentGranted`，全局一次、重启保留）后 `Location` 代理才允许请求，拒绝后同样写入 `locationConsentPrompted`；该键只在用户明确允许或拒绝后写入（按 Esc 或点弹窗外关闭不写），同一次安装内不反复打扰；运行 `uninstall.sh` 卸载会撤销调用者当前用户的这两个键（多用户机器请每个用户各运行一次）；dpkg/apt 执行 `debian/prerm` 的 remove/purge 会按活跃图形会话逐用户 best-effort 撤销（失败只告警、不阻断 dpkg，upgrade 保留）；重装后重新询问；仅接受 JSON bool，非 bool 值按 `false` 处理（避免字符串 `"true"` 绕过授权门控）。位置授权只影响**自动定位**：组件若通过普通设置项（如天气的“地区”）让用户手动选择位置，该设置不需要位置授权，也不得调用 `Location` |
| `settings` | array | 否 | 配置项声明，供宿主生成右键“配置…”面板；元素字段见下文 |
| `builtin` | bool | 内置专用 | 内置小组件标记（第三方包的 manifest 中应省略或为 false） |

#### 首次添加的授权顺序（1.13）

`requiresLocation` 与 `requiresNetwork` 的授权弹窗都由宿主在添加流程中统一处理，组件不能自行弹窗或
绕过。两者同时声明时**先位置、后网络**：

1. 位置步骤：用户选择只决定是否允许自动定位，**不决定是否添加**。“暂不”/Esc/点击弹窗外均关闭弹窗并
   继续添加；拒绝后组件按自身降级策略处理（天气回退北京）。
2. 位置步骤结束后才进入网络协议弹窗；**拒绝网络提示才取消本次添加**。
3. 只声明 `requiresLocation` 时，位置步骤后直接添加；只声明 `requiresNetwork` 时只弹网络提示。
4. 已授权（`locationConsentGranted=true`）或已明确选择过（`locationConsentPrompted=true`，仅由允许/拒绝写入，Esc 或点窗外关闭不写）时不再弹位置窗，直接走后续步骤；面板不可见或已有授权弹窗时不会重复发起添加。

组件不应假定用户一定同意：无论用户是否授权定位，`addWidget` 都只发生一次，组件必须能在无位置数据时
正常运行并选择合理的默认位置。

配置 schema 元素字段：

| 字段 | 类型 | 说明 |
|---|---|---|
| `key` | string | 配置键，不能为空 |
| `type` | string | `boolean` / `enum` / `color` / `font` / `string` / `integer` / `timezoneList` / `player` / `launcherList` / `image` / `slider` |
| `label` / `label[locale]` | string | 显示名称及本地化名称。查找顺序：`label[<完整 locale>]`（如 `en_US`；键名大小写不敏感，`-` 与 `_` 等价）→ `label[<语言>]`（如 `en`）→ `label`；空字符串视为未提供并继续回退。选项没有可用 `label` 时回退为 `String(value)` |
| `default` | 任意 | 默认值 |
| `options` | array | `enum`/`color` 的候选项，元素含 `value`、`label`、`label[locale]`；选项 `value` 支持字符串（含空串）、数字与布尔：数值保留数字类型、不转成字符串，空串是合法值；对象、数组、`null`、`NaN`、`Infinity` 的选项直接丢弃。`label` 缺省回退 `String(value)`。`font` 的候选由宿主从 `Qt.fontFamilies()` 生成；`timezoneList` 的候选由宿主从 `Timezones` 生成；`player` 的候选由宿主从 `MediaPlayers.players` 生成 |
| `searchable` | bool | 仅 `enum`（1.13 新增）：为 `true` 时设置面板把该行改为“当前值 + 搜索按钮”，点击打开**正则搜索弹窗**（实时过滤、非法正则就地提示、点击条目立即写回）。`false`/缺省保持下拉框；非 `enum` 类型忽略此字段 |
| `optionsFile` | string | 仅 `enum`（1.13 新增）：把大列表放到小组件目录下的 JSON 文件（如天气的 `regions.json`）。只接受相对小组件目录的 `.json` 路径或内置组件的 qrc 路径（`:/widgets/<id>/...json`），拒绝绝对路径、`..`、反斜杠与非 `.json`；文件上限 1 MiB、候选上限 5000 项；根可为数组或 `{ "options": [...] }`。加载失败只告警并**回退到 manifest 内联 `options`**，不影响设置面板其它行 |
| `keywords` | array&lt;string&gt;（选项字段） | 选项的附加搜索词（1.13 新增；也接受单个字符串，去空白、去重）。只参与搜索匹配，不改变展示值 |
| `matchFields` | array&lt;string&gt;（选项/schema 字段） | 追加参与搜索的选项字段名（1.13 新增），如 `["country"]`。搜索始终匹配 `label`、各语言 `label[locale]`、`value` 与 `keywords`；schema 级 `matchFields` 会下发给未自带该项的选项（选项自带者以选项为准） |
| `latitude` / `longitude` | number（选项字段） | 选项携带的 WGS84 坐标（1.13 新增），如地区列表供天气直接取用。必须成对且为有限数：纬度 ±90、经度 ±180，缺一项或越界的**整条选项被跳过**。当前值对应的坐标可经 `WidgetHost.settingOption()` 取得，全部候选可经 `WidgetHost.settingOptions()` 取得 |
| `min` / `max` / `step` | number | `slider`（1.10 新增）的取值范围与步长；缺省时宿主按 `min=0`、`max=100`、`step=1` 处理 |
| `lockWhen` | object | 值联动声明（1.11 新增）：`{ "key": 源键, "is": 触发值, "as": 锁定值 }`，声明"源项值等于触发值时，本项（须为 `enum`）被强制为 `as`"。详见下方联动说明 |

搜索由宿主统一实现：大小写不敏感，匹配 `label`、各语言 `label[locale]`、`value`、`keywords` 与选项
`matchFields` 指定的字段；写回的是稳定 `value`（不是显示名），因此切换语言后配置不失效。搜索过程不触发
网络或定位请求、不改写配置，只有点击条目才写回。

配置键以 `_` 开头者为**内部键**（如应用快捷启动器的首启预置标记）：宿主设置面板自动跳过这类行，小组件可经 `WidgetHost.saveConfig` 或设置弹窗回写；其余规则与普通键一致。

颜色类配置值统一为 `#RRGGBB` 或 `#AARRGGBB`（`AARRGGBB` 用于带透明度的默认色）。宿主/小组件在渲染前必须校验：
非法值回退到 manifest 默认色，避免脏配置导致渲染异常。内置小组件统一提供
`transparentBackground`（boolean，默认 `false`）开关：开启时卡片底显示半透明叠层
（暗色 `rgba(1,1,1,0.08)`、亮色 `rgba(0,0,0,0.05)`，与面板毛玻璃叠加透出背景）而非不透明底色，
内部区域底色（日历/便签等含区域底色的组件）一并透明，文字与内容仍保留。
宿主面板另提供全局"卡片透明模式"开关（面板设置，默认关闭）：开启时所有卡片底一律显示半透明叠层，
与小组件自身的 `transparentBackground` 相互独立——小组件无需感知，卡片底与内部区域透明度由
`transparentBackground || hostCardTransparent`（`effectiveTransparent`）共同决定；任一开关开启时，
日历/便签等含区域底色的组件按配色模式改造前的无底色样式渲染（主题自适应文字、无内部色块），
时钟/世界时间表盘不再绘制表盘底色。宿主设置面板据此隐藏透明下不再生效的颜色设置行
（卡片底/区域底色及被主题自适应文字接管的文字色），文字与指针等内容色设置行保留；
全局卡片透明模式开启时，内置小组件的设置面板同时隐藏其 `transparentBackground`
开关本身（任一开关生效即透明，单卡开关无视觉效果；第三方组件未必响应全局
模式，其开关保留）。

在上述格式前加 `@flow:` 前缀即为**流光色**（`@flow:#RRGGBB` / `@flow:#AARRGGBB`）：
色相随时间循环流动（"彩色慢跑马"式缓慢变色，约 4 秒一轮），内嵌原色只用于
①关闭流光/退出彩蛋时还原、②继承 alpha、③作为色相基准，其余通道分量不参与取色。
该值只由内置组件的颜色选色三级弹窗产生（3 秒内依次按 上 上 下 下 左 右 左 右 B A
进入预览，点"确定"才把 `@flow:<原色>` 写回配置，取消或关闭不改动；再次输入同一
连招退出预览并恢复内嵌原色），适用于全部内置颜色项（含世界时钟每个表盘的 4 个子色）；
宿主只按字符串原样存取，不解析、不回写、不校验该前缀以外的语义。第三方组件消费颜色
配置时必须先校验：不识别 `@flow:` 时按上文"非法值回退默认色"处理，或降级为内嵌原色
（`@flow:` 之后的部分）以静态色显示——**不得把整串直接赋给 `color` 类型属性**，否则
会渲染失败或回退。内置组件统一经 `ColorUtils` 单例解析，流光值才启用共享时钟、面板
隐藏时挂起，Canvas 走低频相位；卡片背景的流光叠加由 `WidgetCard` 完成（默认读
`backgroundColor`，组件也可声明自己的底色键，如便签的 `contentBackgroundColor`），
透明背景模式下不显示。

流光的渲染为**空间横向彩虹**：owner 部位沿卡片横向按元素位置铺开总跨度 0.6 圈色相
（`ColorUtils.spaceOffset(x, width, 0.6)`，x 为元素相对卡片的水平中心），并随共享相位
缓慢跑马——重复元素（日历格、频谱柱、监控行、启动器单元、世界时钟表盘面与刻度等）
逐元素按各自 x 取色，照片框边框（实线/虚线/双线）与便签行底线、划掉线等横向线条用
水平线性渐变描边；
单块大文字（歌词行、数字钟时间、曲目名、日历标题等）由 `FlowText` 着色器在字形内部
呈现段内渐变，段内渐变与全卡 0.6 span 口径连续（offset = 元素左缘 `spaceOffset`、
span = 元素宽度占比）。
每张卡同一时刻**至多一个部位**为流光（含世界时钟 `dials.<i>.<field>` 每盘 4 个子色位）：
整卡确定性枚举（普通键按字母序，dials 按下标升序 × 固定字段序展开）中第一个流光部位
为 owner。某部位已被占用后，其他部位的连招不响应、不进预览，`commit` /
`commitDialColor` 最终拦截流光提交并保持原色；渲染层兜底只承认 owner 以彩虹渲染，
手改配置造成的一卡多 `@flow:` 中其余部位回退该键浅色缺省静态色；打开宿主设置面板时
`convergeFlowConfig()` 将脏配置收敛落盘，与渲染层裁决一致。透明模式下已被隐藏的
卡片背景色键与切换为主题自适应色的文字分支不参与流光。实现约束：无逐元素 Timer；
场景图元不做逐元素大面积渐变（渐变仅限 owner 的卡片底 `FlowFill`、文字 `FlowText`
层与 Canvas 描边内）；Canvas 重绘由既有 `on*Changed` 与低频相位（≤10fps）驱动；
非流光路径不读相位、不注册相位绑定。

`timezoneList` 的值形如 `[{ "zone": "Asia/Shanghai", "auto": false }]`：
`zone` 为控制中心时区 id，`auto` 标记是否为缩放补位生成。宿主配置面板渲染为
“时区下拉 + 删除”行列表及“添加”按钮；改过任一行会把 `auto` 置为 false。

`launcherList` 类型的值是**桌面应用 desktop id 数组**（值形如 `["org.deepin.browser", "deepin-terminal"]`，不带 `.desktop` 后缀；同 id 不重复，长度上限 16）。宿主设置面板按行渲染每个启动器单元：行内显示应用图标与本地化显示名（来自 `DesktopApps`），点击行打开**三级"选择程序"面板**（图标 + 应用名列表，点选高亮，底部确认/取消）以替换该单元，行尾 ✕ 删除，末尾按钮追加新单元（超限自动禁用）。卡片按当前规格容量显示前 N 个单元，未放满时末位出现"+"（同样打开选择面板）。程序不在库中时（如对应软件已卸载）行内回退显示原始 id，卡片该单元不显示。

`player` 类型的值是一个 MPRIS 会话总线服务名（如 `org.mpris.MediaPlayer2.vlc`），
由宿主动态枚举；当前无播放器时下拉为空且禁用。配置面板应在 `playerMode` 为
`locked` 时才显示该行。

`image` 类型的值（1.8 新增）是**相对 `dataDir` 的相对路径**（如 `<instanceId>/img-1730000000000.jpg`），
空串表示未设置，禁绝对路径与 `..` 上跳。用户在设置面板选择文件后，由宿主把文件复制到
`dataDir/<instanceId>/`（重命名为 `img-<毫秒时间戳>.<后缀>`）并回写相对路径——小组件沙箱不能读外部
文件，复制必须由宿主完成；清除则由宿主删除该文件。设置面板该行渲染 48px 缩略图与
"选择图片…/清除"按钮。选图成功后，宿主还会做一次防呆联动：在本组件 schema 中若存在
`options` 含 `"local"` 值的 `enum` 设置项（如相框的 `sourceMode`），且当前值不是 `"local"`，
则先把它提交为 `"local"` 再回写图片路径——保证用户选择本地图片后组件立即进入本地模式，
不会仍按网络模式取图而报错；复制失败时两项配置均保持不变。

`slider` 类型的值（1.10 新增）是数值，取值范围与步长由 `min`/`max`/`step` 声明。
宿主设置面板将该行渲染为 DTK 滑块（Slider）与数值框（SpinBox）双向联动：拖动滑块或
修改数值框都会回写同一配置键。

`lockWhen` 声明式值联动（1.11 新增）：设置项可声明 `{ "key": 源键, "is": 触发值, "as": 锁定值 }`，
宿主设置面板的通用引擎按不变式"源值等于触发值 ⇒ 本项值等于 `as`"联动，规则为：源值**进入**触发值
时把本项强制为 `as`（记忆此前值）；源值**离开**触发值时把本项恢复为记忆值——记忆缺失或非法（不在候选
内/恰为锁定值）一律保底回退：本项 `default`，`default` 也退化则 `options` 首个非锁定值（宽度已有值，
边框必须有可见样式）；锁定期间
用户把本项手动改为其它值时，源回退其进入触发值前的记忆值（无记忆回退源的 `default`）；用户手动把本项
设为 `as` 时，源同步置为触发值，并双向记忆两键的调整前值（升源恢复本项样式、改本项回退源值）。联动记忆以 `_lk_<键>` 内部键持久化于实例配置（面板不展示，重启后恢复/回退语义仍
成立）。声明仅由宿主面板解释，纯 schema 驱动不含键名；非法声明（`as` 不在 `options`、`is` 与源类型不
符等）被跳过并告警。联动记忆键 `_lk_<目标键>` 与 `_lk_<源键>` **必须在 settings 中声明为内部键**
（`saveInstanceConfig`/`instanceConfig` 按 schema 键白名单读写；`_` 前缀使面板不渲染该行，与
`_launchersSeeded` 同机制），未声明则记忆仅在面板会话内有效、重启后丢失。内置相框以此实现"边框宽度
归零锁定样式为无边框、宽度回升恢复、改样式回退宽度"。

内置组件示例：clock 允许 `1×1 / 2×2 / 4×2 / 4×4` 并声明 `clockMode` 配置；lyrics 声明 `lyricsFont` 与 `lyricsColor`；applauncher（应用快捷启动器）允许 `1×1 / 2×2 / 4×1 / 4×2 / 4×4`（`4×1` 为横向长条规格）并声明 `launchers`（launcherList，默认空，新实例由组件自行预置浏览器/终端/文本编辑器/邮箱四个默认程序）、`immersiveMode`、`showLabels`/`labelColor`/`unitBackgroundColor`/`backgroundColor`/`transparentBackground` 等配置；worldtime（世界时间）允许 `1×1 / 2×2 / 4×1 / 4×2 / 4×4`（`4×1` 为横向长条规格：指针模式为单行四块方形表盘，数字模式为单行四列、隐去标题、格内时间与地区名上下排列）；photoframe（相框）默认 `2×2`，允许 `2×2 / 4×2 / 4×4`，声明图片来源（Bing 每日/随机/往日、自定义 https 网址、本地图片）与相框样式/颜色/宽度、间距 `dashGap`（默认 4）与点划长度 `dashLen`（默认 0）两个虚线图案滑块等配置（两滑块范围均为 0–24：`dashGap` 是虚线类线型的基准缝宽，各线型在其上叠加自身固有偏移以保持相对疏密，归零可令点划粘连；`dashLen` 是在段长随边框宽度线性变化的基线之上为每段点划追加的加长量；取默认值 4/0 时，任意边框宽度下的图案与纯自动缩放模型逐像素一致；仅对虚线/点线/点划线/长虚线/密集点线五种 Canvas 线型有意义，实线/双线/无边框不受影响），并带 `refresh`（刷新）右键动作。

## 4. 布局模型

- 面板位置决定网格方向：**左/右**（以及自动跟随到左/右）为纵向布局，网格 4 列、格子为正方形，宽 = 面板可用宽 / 4，行数不限、纵向滚动；**上/下**为横向布局，网格严格 4 行、列数不限，列从左向右填充，可横向滚动。两种方向的卡片像素尺寸一致：列宽 = floor((360 − 3×列距) / 4)（contentWidth=360、列距 12 时为 81）；行高 = 列宽 + (显示名称 ? round(t7.pixelSize + 9) − 4 : 0)（t7=13、显示名称时为 99，关闭名称时等于列宽）。横向面板高 = 4×行高 + 3×行距 + 2×上下内边距（行距名称开=2、关=12；t7=13、内边距 10 时显示名称为 422、关闭名称为 380），数值随主题字号变化，文档不把它当固定常量。卡片名称仍显示在卡片下方。
- 小组件占 `cols × rows` 个格子，`cols × rows` 语义与方向无关，组件无需感知面板方向；每个实例在两个方向各有一份独立槽位，切换位置不会丢失或重叠（宿主完成规范化与避让）。
- 行数超过 4 的第三方尺寸无法放进严格四行：横向模式下该实例被隐藏，面板设置会提示隐藏数量，切回左/右即恢复，不删除实例与数据。
- 位置默认持久保持，宿主不强制自动补位。
- 新增实例时放入首个空闲矩形，不移动现有实例；移除实例时其余实例保持原位（留洞），仅点击"整理"按钮时按当前方向的视觉顺序（纵向先上后下、横向先左后右）优先压实。
- 拖放：长按拖拽到任意可容纳格子（含每行非首列）；拖拽过程中目标格被占用时，占用者实时让位（纵向保持列号、只调行号；横向保持行号、只调列号，可上可下/可左可右、多组件联动），移开目标或取消则回弹，松手后位置持久化；所有位置变化由宿主以动画呈现。
- 尺寸切换：宿主以约 220ms 缓动平滑缩放卡片渲染框，小组件内容随框逐帧重排；小组件只需跟随传入的 width/height 布局。
- 实例位置与尺寸由宿主管理，小组件**不要**自设外部几何（`anchors.fill` 自身容器即可）。

## 5. 实例上下文（宿主注入）

小组件 QML 根对象可声明以下属性，宿主在加载后注入：

| 属性 | 类型 | 说明 |
|---|---|---|
| `instanceId` | string | 实例唯一标识（UUID），同一小组件可添加多个实例 |
| `dataDir` | string | 宿主隔离的实例数据目录：`~/.local/share/org.deepin.ds.widgettoolbar/widgets/<id>/data/`。持久化数据写入 `dataDir/<instanceId>.xml`（或自建子目录），按实例隔离；内置便签已由旧版 `.txt` 迁移至 XML——首次加载时自动转换，`.txt` 保留作备份，此后以 `.xml` 为唯一事实源 |
| `widgetConfig` | object | 该实例的配置对象（由 `settings` schema 默认值与已保存配置合并），配置面板保存后宿主刷新该属性 |

## 6. 宿主能力代理（QML 模块 `org.deepin.widgettoolbar 1.0`）

小组件 `import org.deepin.widgettoolbar 1.0` 后可使用宿主提供的单例：

### FileIO（文件读写，沙箱约束）

> **沙箱**：仅允许访问小组件数据根目录（`~/.local/share/org.deepin.ds.widgettoolbar/widgets/`）内的路径，
> 其他路径一律拒绝（返回空/失败）。请配合 `dataDir` 使用。

| 方法 | 签名 | 说明 |
|---|---|---|
| `readTextFile` | `string readTextFile(string path)` | 读取文本文件，失败返回空串 |
| `writeTextFile` | `bool writeTextFile(string path, string content)` | 写入文本（自动创建父目录） |
| `exists` | `bool exists(string path)` | 判断文件是否存在 |

### Network（https 网络访问代理，1.8 新增）

> **网络能力由宿主代理**：小组件不允许自行发起网络请求。宿主统一代理 https 访问：
> 仅放行 `https`（明文 `http` 一律拒绝），JSON 拉取带 TTL 内存缓存，下载落盘与
> `FileIO` 完全同沙箱根，防止第三方小组件触达任意本机路径或明文信道。

| 方法 | 签名 | 说明 |
|---|---|---|
| `getJson` | `int getJson(string url, int ttlSeconds = 600)` | 拉取 JSON，返回 `requestId`（原子递增）；完成（含缓存命中）后发 `jsonFinished`，`data` 为 JSON 解析后的值；`ttlSeconds ≤ 0` 表示完全绕过缓存 |
| `download` | `int download(string url, string destPath)` | 二进制下载落盘（自动创建父目录，原子提交），完成后发 `downloadFinished` |
| `cancel` | `void cancel(int requestId)` | 显式取消在途请求（按 `requestId` 查找并中止）；被取消请求的完成回调返回 `aborted` 错误码；未知 `requestId` 安全忽略 |

| 信号 | 说明 |
|---|---|
| `jsonFinished(int requestId, bool success, var data, string errorCode, int httpStatus)` | `getJson` 完成回调；失败时 `data` 为空、`errorCode` 见下表；`httpStatus` 为 HTTP 状态码（缓存命中按 200 报告） |
| `downloadFinished(int requestId, bool success, string destPath, string errorCode, int httpStatus)` | `download` 完成回调；`destPath` 回传落盘目标路径 |

错误码（`errorCode`，失败时非空）：

| 错误码 | 含义 |
|---|---|
| `invalid-url` | URL 非法或为空 |
| `scheme-not-https` | 非 `https`（明文信道被拒） |
| `path-denied` | `destPath` 越出沙箱（仅 `download`） |
| `timeout` | 传输超时（15 秒） |
| `aborted` | 被 `cancel()` 显式中止（与 `timeout` 区分，便于调用方静默丢弃） |
| `network` | 网络层错误；`download` 时的建目录/写盘/提交等本地失败也归入此码 |
| `http-<code>` | HTTP 状态非 2xx（如 `http-404`），语义优先于网络层错误 |
| `json-parse` | 响应不是合法 JSON（仅 `getJson`） |
| `too-large` | 超响应大小上限（见下），主动中止 |

约束与说明：

- **落盘沙箱**：`download` 的 `destPath` 仅允许小组件数据根目录（`~/.local/share/org.deepin.ds.widgettoolbar/widgets/`，
  与 `FileIO` 同根），请配合 `dataDir` 使用；`getJson` 无落盘。
- **大小上限**：`getJson` 响应上限 1 MB，`download` 上限 32 MB，超限即中止并报 `too-large`。
- **缓存**：`getJson` 带 TTL 内存缓存（默认 600 秒，`ttlSeconds` 可调）；之外宿主还挂了
  64 MB 磁盘缓存（`CacheLocation/org.deepin.ds.widgettoolbar/http-cache`，以插件 id
  命名空间隔离，不与宿主进程其它缓存混居），对小组件透明。
- **安全**：请求 User-Agent 为 `deepin-widget-toolbar/1.8`；重定向仅允许同等或更安全协议
  （https→https，禁降级明文）；传输超时 15 秒。

### Location（系统定位代理，1.13 新增）

> **定位能力由宿主代理**：小组件不能直接访问系统 D-Bus 或 GeoClue2。宿主在用户已授予位置授权的前提下，
> 经系统总线上的 GeoClue2（`org.freedesktop.GeoClue2`）取一次当前位置并缓存；未授权时 `refresh()`
> 立即以 `permission-denied` 失败，**不产生任何 D-Bus 调用**。

授权门控：manifest 声明 `requiresLocation: true` 的组件，添加时由添加面板先弹位置授权。用户同意写入
DConfig `locationConsentGranted`（全局一次、重启保留），同时把 `locationConsentPrompted` 置位；用户明确拒绝
也把 `locationConsentPrompted` 置位，但按 Esc 或点击弹窗外关闭既不记录 prompted，也不影响下次再次触发。
同一次安装内不再重复打扰；运行 `uninstall.sh` 卸载会撤销调用者当前用户的 `locationConsentGranted` 与 `locationConsentPrompted`（即使保留面板设置
和小组件数据；多用户机器请每个用户各运行一次）；任何一步无法验证撤销时，脚本会打印失败步骤与手动 reset 命令并以非零码退出。通过 dpkg/apt 移除或 purge 时，`debian/prerm` 会按活跃图形会话逐用户 best-effort 撤销这两个键：单个用户失败只告警、
不阻断 dpkg，`upgrade` 不撤销（升级后按保留值决定是否重新询问），重装后首次添加重新询问。宿主启动时读取这两个标记并同步给 `Location`：仅 `allowed == true`
时允许请求；运行中撤销授权会立即丢弃缓存与在途请求。

| 属性 | 类型 | 说明 |
|---|---|---|
| `allowed` | bool | 当前是否已获用户授权；由宿主按 DConfig 同步，组件只读 |
| `loading` | bool | 是否有在途定位请求 |
| `hasLocation` | bool | 是否已有可用位置（等价于 `location` 非空） |
| `error` | string | 最近一次失败的错误码（成功或尚未请求时为空串） |
| `location` | object | 位置对象，字段见下表；未取到或已失效时为空对象 |

`location` 对象字段：

| 字段 | 类型 | 说明 |
|---|---|---|
| `latitude` / `longitude` | real | WGS84 十进制度；缺失或越界（纬度 ±90、经度 ±180 之外）按失败处理，不会带病下发 |
| `accuracy` | real | 水平精度（米），来自 GeoClue `Accuracy` 属性；未知时为 0 |
| `timestamp` | int | 取到位置的时间，Unix 毫秒；GeoClue 未提供时用宿主收到结果的时刻 |
| `source` | string | 固定为 `geoclue`，便于组件区分未来可能新增的数据源 |
| `description` | string | GeoClue 可选属性 `Location.Description`；宿主折叠空白后原样透传，属性缺失或定位源不提供时为空串（字段仍存在，便于组件不用区分“缺失/空值”）。内容不保证是地名：WiFi/基站源回退 IP 定位时，GeoClue 会写入形如 `<fallback> fallback (from <source> data)` 的机器标记（如 `ipf fallback (from WiFi data)`，来源也可能是 `3GPP + WiFi`）；普通定位成功时也可能直接写入纯数据源标签（`WiFi`、`3GPP`、`3GPP + WiFi`、`GeoIP`、`GPS GGA`、`GPS RMC`、`GPS GGA+RMC`）。两类内容都不是地名，组件不得原样展示，须按空描述兜底。上游明确该属性不可依赖 |

| 方法 | 签名 | 说明 |
|---|---|---|
| `refresh` | `void refresh(bool force = false)` | 请求位置。`force=true` 绕过 15 分钟缓存；并发调用合并为同一在途请求；未授权时立即失败且不发 D-Bus |

| 信号 | 说明 |
|---|---|
| `locationChanged()` | `location` / `hasLocation` 变化 |
| `loadingChanged(bool)` | 在途状态变化 |
| `errorChanged(string)` | 错误码变化 |
| `allowedChanged(bool)` | 授权状态变化 |

错误码：

| 错误码 | 含义 |
|---|---|
| `permission-denied` | 未授权位置；授权在请求期间被撤销（宿主不向 GeoClue 发起调用，撤销时在途请求被丢弃、缓存清空）；或 GeoClue 拒绝 `AddAgent`——通常因 `org.deepin.dde-shell` 不在 conf.d 白名单（drop-in 未安装时同样如此），日志会指明所需安装路径 |
| `unavailable` | 系统定位服务不可用：系统总线未连接、GeoClue 服务缺失/未注册、进程内本地 Agent 对象注册失败 |
| `timeout` | 8 秒内未完成定位；在途请求会被取消 |
| `failed` | 其他失败（`GetClient`/`Start`/属性读取失败、返回坐标非法等） |

约束与说明：

- 成功结果缓存 15 分钟；失败后 60 秒内不重复请求 GeoClue（避免服务异常时的重试风暴），
  退避期内 `refresh()` 直接返回上次错误码。全异步，绝不阻塞 UI 线程。
- 宿主进程内注册 GeoClue Agent（`/org/freedesktop/GeoClue2/Agent`，属性 `MaxAccuracyLevel=4`），
  `AddAgent` 时以 `DesktopId="org.deepin.dde-shell"` 匹配安装包提供的 drop-in 白名单
  （`/etc/geoclue/conf.d/50-deepin-widgettoolbar.conf`），之后 `GetClient` → 订阅 `LocationUpdated` →
  `Start` → 读取 `Location` 属性 → `Stop`。任一步失败按上表映射错误码并给出 qWarning 诊断，
  且不重试风暴。该 drop-in **不含任何 app 段**：没有预授权条目，白名单只用于 Agent 注册。
- 上游授权现实：GeoClue 只从 flatpak cgroup scope 解析调用方的 `xdg_id`，非 flatpak 进程（包括宿主）
  的 `xdg_id` 恒为 `NULL`，会被当作 *system app* 直接 `complete_start()`，**不会**回调 Agent 的
  `AuthorizeApp`——有没有 app 段或 `.desktop` 文件都不改变这一点。因此 Agent 的四条件授权
  （用户同意 + `Start` 在途 + 匹配 desktop id + 合法精度）只在 GeoClue 真正回调时生效（flatpak 路径）；
  宿主对小组件的边界是 DConfig 位置同意：未同意前 `Location` 绝不发起 D-Bus 请求。
- 上游单 Agent 槽位：GeoClue 2.7.2 按用户仅保留一个 Agent，宿主注册后占用该槽位，其他 flatpak 应用的定位授权回调可能被路由到宿主 Agent 并遭拒绝；这是上游可用性副作用，不是授权绕过，也不能据此声称应用沙箱。
- 仅单次取点，不做持续跟踪；组件不应把精确坐标写入日志或上报。取不到位置时的降级策略
  （如回退到默认城市）由组件自行决定，宿主不代选。
- 定位失败的常见原因：系统未安装 `geoclue-2.0`（`unavailable`），或 `org.deepin.dde-shell` 不在
  GeoClue Agent 白名单导致 `AddAgent` 被拒（`permission-denied`，日志指明安装路径）。白名单由安装包内的
  `/etc/geoclue/conf.d/50-deepin-widgettoolbar.conf` 提供（升级/卸载 geoclue 包不会互相覆盖）；缺少时
  按上表失败并告警，不影响组件添加与运行。Agent 的 `AuthorizeApp` 对其他应用一律返回 `(false, 0)`，
  且只对同时满足四条件的宿主 `Start` 授权一次，不会把位置权限扩散给别的进程。
- 代理不做反向地理编码，地名只来自 GeoClue 的可选 `description`，**不可依赖**（WiFi/GeoIP 源通常只回坐标）。
  该字段还可能是机器标记或纯数据源标签：WiFi/基站源回退 IP 定位时，GeoClue 写入
  `<fallback> fallback (from <source> data)`（如 `ipf fallback (from WiFi data)`）；普通定位成功时也可能直接写入 `WiFi`、`3GPP`、`3GPP + WiFi`、`GeoIP`、`GPS GGA`、`GPS RMC`、`GPS GGA+RMC`；两者都不是地名。
  展示层须把机器标记与纯源标签视同空描述；空描述、标记、纯源标签走同一兜底路径。天气组件复用设置面板的包内地区表（`regions.json`）：经
  `WidgetHost.settingOptions` 取全量候选，描述为空、是上述机器标记或纯源标签时在 50 km 内取最近地区拼成
  “当前位置 <位置>”，再不行显示“当前位置 39.90°N, 116.41°E”这类格式化坐标，三态都不空白；
  地区表完全离线，不联网、不需要 key，也不是反查系统。注意 IP 回退的坐标可能很粗（实测
  `accuracy` 25000 米），不要据此暗示精确位置。Qt 6.8 起 QML 默认禁止 `XMLHttpRequest` 读本地/qrc
  文件，组件不要自行拉 `regions.json`，应走宿主接口。其它需要城市名的组件应同样复用自己声明的地区表。
- 位置授权只覆盖自动定位：手动地区设置是普通配置，不读取本代理、不需要授权，也不会读取系统位置
  （见 `WidgetHost.settingOption`）。拒绝授权后天气回退北京，用户可随时在“设置 → 地区”中改选。

### SystemInfo（系统监视数据）

| 属性 | 类型 | 说明 |
|---|---|---|
| `cpuUsage` | real | CPU 使用率 0~1（读 `/proc/stat` 差值） |
| `memUsedPercent` | real | 内存使用率 0~1（读 `/proc/meminfo`） |
| `diskUsedPercent` | real | 兼容旧接口：根分区空间占用率 0~1（`QStorageInfo`），新组件请使用 `diskBusyPercent` |
| `diskBusyPercent` | real | 磁盘 IO 忙时利用率 0~1（iostat `%util`，聚合非 loop/非分区物理设备） |
| `gpuUsage` / `gpuAvailable` | real / bool | 当前 GPU 占用与可读状态；不可用时 `gpuAvailable=false` 且 `gpuUsage=0` |
| `npuUsage` / `npuAvailable` | real / bool | 当前 NPU 占用与可读状态；不可用时 `npuAvailable=false` 且 `npuUsage=0` |

指标口径、sysfs/NVML 数据源与降级策略详见 [system-monitor.md](system-monitor.md)。

采样在宿主后台线程执行，不阻塞 dde-shell 主线程。系统监视小组件使用
`updateMonitor(clientId, active, metrics, intervalMs)` 声明自身实例的指标需求，
并在销毁时调用 `releaseMonitor(clientId)`。SystemInfo 会合并所有活动客户端的指标并集，
按其中最小刷新间隔采样；任一客户端释放不会影响其他客户端。
指标 id 为 `cpu` / `mem` / `disk` / `gpu` / `npu`（兼容项 `diskUsed`）。
旧接口 `setMonitoringActive(bool)`、`setMonitoredMetrics(metrics)`、`setRefreshInterval(ms)`
继续兼容第三方小组件；刷新间隔下限为 1000ms，默认 5000ms。

信号：各属性都有独立变化信号（如 `cpuUsageChanged`）；`refreshed()` 作为任一指标
变化的兼容信号，仅在采样值变化达到展示阈值或可用状态变化时发出。

### Lyrics（端闱乐部歌词数据）

> **系统 D-Bus 能力代理**：小组件不允许直接访问系统 D-Bus，歌词数据统一由宿主
> 代理 `org.mpris.MediaPlayer2.ter_music` 会话总线名上的
> `cn.org.huansoft.ter_music.Lyrics` 接口（`GetLyrics` / `LyricsChanged`；
> Ter-Music 歌词 API v7 起的接口名，v7 完成命名空间迁移，旧接口名已废弃，
> 宿主不提供兼容兜底），解析 A/B 双缓冲歌词快照后暴露。播放器未运行时自动
> 降级为未连接状态；接口契约详见 Ter-Music 的 `docs/API_LYRICS_en_US.md`。

| 属性 | 类型 | 说明 |
|---|---|---|
| `connected` | bool | 端闱乐部是否持有 MPRIS 总线名（进程正在运行） |
| `hasTrack` | bool | 是否有曲目在播放（`track_id` 非空） |
| `hasLyrics` | bool | 当前曲目是否加载了歌词 |
| `hasTimestamps` | bool | 歌词是否带 LRC 时间戳 |
| `activeText` | string | 当前句文本（`active_line` 指向的槽位） |
| `nextText` | string | 下一句文本（另一槽位） |
| `lineAText` | string | A/B 双缓冲中槽 A 的歌词文本（空槽为空串） |
| `lineBText` | string | A/B 双缓冲中槽 B 的歌词文本（空槽为空串） |
| `activeLineA` | bool | 当前活动槽是否为 A（`active_line == "A"`；`null` 按 A 处理） |
| `trackId` | string | 当前曲目的 `mpris:trackid` |
| `karaokeActive` | bool | 当前活动句是否可做逐字卡拉OK高亮：`hasLyrics` 为 `true`、`active_line` 非空、`char_total > 0` 且 `activeText` 非空（1.12 新增） |
| `charSung` | int | 活动句已唱字符数，钳制到 `[0, charTotal]`；无逐字信息时为 `0`（1.12 新增） |
| `charTotal` | int | 活动句总字符数；无逐字信息时为 `0`（1.12 新增） |
| `sungText` | string | `activeText` 的已唱前缀（按码点切分）；无逐字信息（`charTotal == 0`）时为空串（1.12 新增） |
| `unsungText` | string | `activeText` 的未唱后缀；与 `sungText` 拼接恒等于 `activeText`（无逐字信息时即整个 `activeText`）（1.12 新增） |

信号：`connectedChanged()`（总线上线/下线）、`lyricsChanged()`（文本/曲目等快照
内容变化，重复/过期快照已按 payload 去重）、`karaokeChanged()`（逐字卡拉OK属性
`karaokeActive` / `charSung` / `charTotal` / `sungText` / `unsungText` 变化）。
方法：`refresh()` 主动拉取一次快照。

逐字语义（1.12 新增）：`charSung` / `charTotal` 按 **Unicode 码点**计数（即 UTF-8
解码后的字符数：emoji 等代理对算一个字符，不是字节数、也不是 UTF-16 码元数）；
`sungText` / `unsungText` 由 `activeText` 按码点切分，不会切出半个代理对，二者
拼接恒等于完整的 `activeText`。活动句无逐字时间时（`char_total == 0`，如纯嵌入
歌词或 Ter-Music 旧版内核缺该字段）降级为整句高亮：`karaokeActive == false`、
`charSung == 0`、`sungText == ""`、`unsungText == activeText`。`active_line`
为空（无活动句）时即使载荷仍带 `char_total > 0`，`karaokeActive` 也为 `false`，
但 `charSung` / `charTotal` 照常透传载荷值，`sungText` / `unsungText` 也仍按该
值切分——因此 `karaokeActive == false` 并不保证 `sungText` 为空，QML 侧应以
`karaokeActive` 决定是否启用逐字效果，不要用 `sungText` 是否为空来反推。

逐字进度由 Ter-Music 的 `LyricsChanged` 推送驱动：播放时随活动句字符推进不断
推送，频率受其核心 tick 限制（约 20–50 Hz）；宿主不轮询、不额外节流，仅在逐字
属性实际变化时发 `karaokeChanged`。逐字 tick **只发** `karaokeChanged`，不触发
`lyricsChanged`；文本/曲目等快照内容变化仍发 `lyricsChanged`（若同时引起逐字
属性变化，则两信号都发）。

### MediaPlayers / MediaPlayer（MPRIS 播放器）

> **系统 D-Bus 能力代理**：小组件不允许直接访问系统 D-Bus。宿主提供
> `MediaPlayers` 单例枚举/监控 MPRIS 播放器，并提供可创建类型 `MediaPlayer`
> 作为每个播放控制器实例的播放器代理（自动或锁定选择、订阅属性、转发控制与 seek）。
>
> **信任边界**：该代理对所有小组件开放。MPRIS 属于同一用户会话的信任边界，
> 任何持有会话总线权限的进程都可以注册 MPRIS 服务名、扮演播放器或控制播放器；
> `http(s)` 封面 URL 会由面板发起网络请求，属已接受风险。

`MediaPlayers`（单例）：

| 属性/方法 | 类型 | 说明 |
|---|---|---|
| `players` | var | `[{service, name}]`，按服务名排序；`playersChanged()` 在列表增删或已有服务的 owner/Identity 更新时发出 |
| `activeService` | string | 最近产生播放器信号的服务（auto 模式首选） |
| `playerName(service)` | string | 播放器显示名（Identity，未取到时用服务名后缀） |
| `serviceNames()` | string[] | 当前 MPRIS 服务名列表 |
| `isRunning(service)` | bool | 指定服务当前是否持有总线名 |

`MediaPlayer`（每实例一个）：

| 属性 | 类型 | 说明 |
|---|---|---|
| `mode` | string | `auto` 或 `locked`（锁定到 `service`） |
| `service` | string | locked 模式下的目标 MPRIS 服务名 |
| `connected` / `hasTrack` | bool | 是否已连接 / 是否有曲目元数据 |
| `playbackStatus` | string | `Playing` / `Paused` / `Stopped` / 空 |
| `title` / `artist` / `artUrl` | string | 当前曲目元数据（artist 为数组时以逗号连接） |
| `positionMs` / `lengthMs` | int | 进度（播放中按 Rate 插值）与曲目时长 |
| `canSeek` / `canControl` | bool | 是否允许 seek / 控制（`CanSeek`/`CanControl`） |
| `canGoNext` / `canGoPrevious` / `canPlay` / `canPause` | bool | 控制能力门控 |

`Rate` 来自播放器元数据，宿主只接受有限且 `(0, 16]` 范围内的值；非有限、
`<= 0` 的值回退为 `1.0`，超过 `16.0` 的值钳制为 `16.0`。插值结果始终
限制在 `[0, lengthMs]` 内。

| 方法 | 签名 | 说明 |
|---|---|---|
| `playPause()` | void | 播放/暂停（受 `CanControl`/`CanPlay`/`CanPause` 门控） |
| `next()` / `previous()` | void | 下一曲/上一曲（受对应能力门控） |
| `seek(ms)` | void | 绝对 seek（受 `CanSeek` 门控，内部优先 `SetPosition`，无 trackid 时回退 `Seek` 偏移） |
| `refresh()` | void | 强制重连并重新拉取播放器属性（失败退避中也可用于立即恢复） |

信号：`stateChanged()` 在任一状态/元数据/进度/能力变化时发出。`mpris:artUrl`
由小组件直接作为 `Image.source` 使用；宿主只接受 `file://`、`http://`、
`https://` 三种 scheme，其余 URL 会清空并触发小组件回退内置占位图标。
封面 URL 只来自播放器元数据，不来自小组件配置。

### Timezones（控制中心时区数据）

> **系统 D-Bus 能力代理**：小组件不允许直接访问系统 D-Bus。世界时间等组件经本代理
> 读取 DDE 控制中心“时间设置”使用的时区数据，数据源为会话总线
> `org.deepin.dde.Timedate1`（与控制中心 datetime 插件一致）。

| 属性 | 类型 | 说明 |
|---|---|---|
| `available` | bool | 会话总线上的 Timedate1 服务是否可用 |
| `systemTimezone` | string | 系统时区 id（如 `Asia/Shanghai`） |
| `userTimezones` | string[] | 控制中心“时间设置”维护的用户时区 id 列表，首个为系统时区 |

| 方法 | 签名 | 说明 |
|---|---|---|
| `displayName` | `string displayName(string zoneId)` | 时区的本地化地区名（daemon 按当前语言返回，未写入组件 ts）；失败回退为时区 id 末段 |
| `offsetSeconds` | `int offsetSeconds(string zoneId)` | 当前 UTC 偏移秒（与控制中心口径一致，DST 生效期间为 DST 偏移） |
| `zoneIds` | `string[] zoneIds()` | 控制中心时区选择器使用的完整时区列表（`GetZoneList` 顺序） |
| `firstZoneForOffset` | `string firstZoneForOffset(int offsetHours, string[] excludeZones)` | 当前偏移等于给定小时数的时区中，按 `GetZoneList` 顺序、跳过 `excludeZones` 后取第一个 id；无则空串 |
| `zoneOptions` | `var zoneOptions()` | 时区下拉选项 `[{value, label}]`（本地化地区名）；首次调用返回当前缓存并触发后台加载，加载完成后发出 `zoneOptionsChanged()` |

信号：`availableChanged()`、`systemTimezoneChanged()`、`userTimezonesChanged()`、
`zoneOptionsChanged()`（后台时区选项加载完成）。
地区名与时差直接来自控制中心的本地化数据，因此无需在小组件 ts 中维护时区名。

### ClockTime（预加载时间源）

> **性能优化**：时钟、世界时钟等需要秒级刷新的小组件应优先订阅本单例，
> 而不是各自创建 `Timer`。宿主只维护一个按系统整秒对齐的定时器，同一秒只
> 广播一次，所有订阅者拿到同一个时间快照，避免大量表盘重复读系统时间、
> 各自建 Timer 以及在同秒集中重绘造成的卡顿。

| 属性/方法 | 类型 | 说明 |
|---|---|---|
| `epochMs` | real | 当前 Unix 毫秒时间戳（整秒广播的快照，同一秒内所有订阅者一致） |
| `refresh()` | void | 立即补发一次当前整秒时间并重新对齐下一次广播 |

信号：`epochMsChanged()`（整秒变化时发出；同一秒内只发一次）。

### WidgetHost（实例配置回写 / 枚举候选读取 / 键盘焦点请求）

| 方法 | 签名 | 说明 |
|---|---|---|
| `saveConfig` | `bool saveConfig(string instanceId, object values)` | 保存该实例的配置；仅允许 manifest `settings` 中声明的 key，供小组件在运行期（如缩放补位）持久化设置 |
| `settingOption` | `object settingOption(string instanceId, string key)` | 查询某个 `enum` 配置**当前选中项**的规范化结果（1.13 新增），与设置面板同源（同一 schema/`optionsFile`、同一本地化规则）。返回 `{ value, label, label[en], keywords: string[], latitude, longitude }`；`label` 按与设置面板相同的 locale 规则展开（`label[<完整 locale>]` → `label[<语言>]` → `label`，空值跳过）；`label[en]` 恒为英文标签，缺 `label[en]` 时回退 `label`；`keywords` 恒为数组（无则空数组）；无合法坐标时 `latitude`/`longitude` 为 `undefined`（字段仍在）。未知实例/键、非 `enum`、候选为空或当前值不在候选中时返回空对象 |
| `settingOptions` | `array settingOptions(string instanceId, string key)` | 查询某个 `enum` 配置的**全部候选项**（1.13 新增），与 `settingOption` 同源（同一 schema/`optionsFile`、同一本地化规则），用于需要按坐标/关键字自行筛选的组件（如天气按当前位置找最近地区）。每项含 `{ value, label, label[en], keywords: string[], latitude, longitude }`，`auto` 项可无坐标；未知实例/键、非 `enum` 或候选为空时返回空数组 |
| `usedZones` | `string[] usedZones(string excludingInstanceId)` | 其它实例 `dials` 配置中已使用的时区 id（世界时间跨实例地区唯一性用） |
| `activateWindow` | `void activateWindow()` | 小组件点击进入文本编辑（如便签）时请求 OS 键盘焦点。X11 下面板是 Dock/Notification 类窗口，kwin 不因点击授予键盘焦点，仅 QML 取焦时光标会闪但按键无法送达；本调用随用户手势请求窗口激活（未被 kwin 接受时宿主再直设 X 输入焦点兜底）。Wayland 下为无副作用请求。仅应在确实需要键盘输入的用户手势中调用，避免普通点击（如媒体控制）抢走其它应用的键盘焦点 |

### SettingsSearch（设置选项正则搜索，1.13 新增）

> 设置面板的 `searchable` 枚举弹窗与 `WidgetHost.settingOption` 共用同一份解析结果；搜索本身不建网络
> 连接、不读位置，只做字符串匹配。组件不直接调用它，声明 `searchable`/`optionsFile`/`keywords`/`matchFields`
> 即可获得该交互。

| 方法 | 签名 | 说明 |
|---|---|---|
| `isValidPattern` | `bool isValidPattern(string pattern)` | 空模式合法（表示不过滤）；长度上限 128；正则编译失败或含灾难性回溯形态（如 `(a+)+` 的嵌套量词）返回 `false`，由弹窗就地提示 |
| `filter` | `array filter(array options, string pattern)` | 大小写不敏感地匹配 `value`、`label`、各语言 `label[locale]`、`keywords` 与 `matchFields` 字段；空模式返回全部选项，非法模式返回空数组（不抛异常） |

### AudioVisualizer（系统音频频谱）

> **音频服务能力代理**：小组件不允许直接访问音频服务（PulseAudio/PipeWire/ALSA）。
> 宿主在独立线程以 `dlopen` 方式按优先级动态选择后端，记录**系统正在播放的
> 音频回环**，对 PCM 做 FFT 后输出 32 带 0..100 频谱快照。频谱面板小组件经
> 本代理实现随系统音频自由跃动的可视化。
>
> **后端动态选择**（纯自动，故障降级 / 恢复）：
> - `PulseAudio`：`dlopen libpulse.so.0`，记录默认 sink 的 monitor 源，覆盖
>   纯 PulseAudio 与 PipeWire+pipewire-pulse 系统（deepin/UOS 均为此类）；
> - `PipeWire`：`dlopen libpipewire-0.3.so.0`，注册表枚举真实 Audio/Sink 节点，
>   以 sink 节点为 target 创建 input 流（路由到其 monitor 端口），用于无
>   pipewire-pulse 的系统；
> - `ALSA`：`dlopen libasound.so.2`，**仅**在检测到 `snd-aloop` 的 Loopback
>   卡时启用并采集回环设备，用于纯 ALSA 回环环境。
>
> **安全边界**：
> - 采集目标只能是输出回环：Pulse 侧只接受以 `.monitor` 结尾的源，PipeWire
>   侧只枚举 `Audio/Sink` 节点，ALSA 侧只接受 Loopback 卡；**任何情况下绝不
>   回退到麦克风等输入源**（不触碰 `alsa_input.*` / `Audio/Source`）。
> - 仅暴露只读数值接口，小组件拿不到原始 PCM，也没有任何写入口；
> - 采集仅在有实例可见且面板可见时进行（`setActive` 引用计数），全部实例
>   释放后立即停流停分析；分析节流约 30Hz，FFT 固定 128 点，开销极小；
> - 数据仅内存计算，不落盘、不联网、不触发任何系统 D-Bus 调用。

| 属性/方法 | 类型 | 说明 |
|---|---|---|
| `available` | bool | 采集流是否就绪（可捕获系统音频）；音频服务缺失/无默认 sink monitor 时为 false |
| `bandCount` | int | 频谱带数（固定 32） |
| `levels` | var | 最近一帧频谱快照（32 个 0..100 整数，约 30Hz 更新，`levelsChanged()` 通知） |
| `active` | bool | 是否有实例正在采集（任一侧栏实例可见且面板可见） |
| `setActive(clientId, active)` | void | 实例注册/注销采集需求；clientId 通常为实例 UUID，按引用计数，重复调用幂等 |

信号：`availableChanged()`（采集就绪状态翻转）、`levelsChanged()`（新一帧频谱）、
`activeChanged()`（采集开/停）。小组件应在可见时 `setActive(instanceId, true)`、
隐藏/销毁时 `setActive(instanceId, false)`，避免无谓采集。

### DesktopApps（桌面程序条目 / 默认程序 / 启动）

> **系统能力代理**：小组件不允许自行扫描系统目录或解析 `.desktop`；桌面条目、默认程序与应用启动统一经本代理提供。条目聚合与 dde-launchpad/dde-shell 应用列表同源同规则：合并 XDG 启动器目录（用户 `~/.local/share/applications`、系统 `/usr/share/applications` 等）、flatpak exports（`/var/lib/flatpak/...` 与 `~/.local/share/flatpak/...`）、如意玲珑 entries（`/var/lib/linglong/entries/apps/...` 与 `~/.linglong/...`）、deepin 应用商店 `/opt/apps/<id>/entries/applications`，按目录优先级去重（同一 desktop id 以优先级最高的目录为准，与 XDG 语义一致），过滤 `Hidden`/非 `Application`/`OnlyShowIn` 不含 X-Deepin 等不应显示的条目；`NoDisplay` 条目（如控制中心"默认程序"创建的自定义启动器）保留为可解析、可启动并参与默认程序匹配，但不进 `entries` 应用列表——注意按上述去重规则，用户在 `~/.local/share/applications` 放一份 `NoDisplay=true` 的同 id 覆盖文件会让该应用从列表消失（这正是"隐藏某个应用"的标准做法）。宿主监听各条目目录**及其可能长出子目录的根**（`/opt/apps`、各 XDG 数据目录）并在每次重扫时同步监听集合，因此软件装/卸（包括商店 deb 新建 `/opt/apps/<id>/entries/applications`）后会自动刷新，无需手动调用。启动则经 dde 应用管理器（会话总线 `org.desktopspec.ApplicationManager1`，dde-application-manager 提供，负责 linglong/flatpak 容器化包装），服务不可用或调用失败时降级为直接执行解析后的 Exec（已含 `ll-cli`/`flatpak run` 包装前缀）。

| 属性/方法 | 类型/签名 | 说明 |
|---|---|---|
| `available` | bool | 应用管理器（启动通道）是否在线；条目列表不受其影响，始终来自目录聚合 |
| `entries` | var | `[{id, name, icon}]`（id 为不带 `.desktop` 的规范化 desktop id；name 为本地化显示名；icon 为主题图标名或绝对路径），按本地化名排序；目录内容变化自动刷新并发出 `entriesChanged()` |
| `nameOf` | `string nameOf(string desktopId)` | 本地化显示名；未知返回空串 |
| `iconNameOf` | `string iconNameOf(string desktopId)` | 主题图标名（或绝对路径）；未知返回空串 |
| `iconSource` | `string iconSource(string iconName, int px)` | 可直接用作 `Image.source` 的图标 URL（`image://dwtappicon/…@像素`）。图标解析与 dde-shell 相同（v25 bloom 主题含 .dci，由 dde-qt6integration 的 icon engine 支持）；名称空/无效时回退通用可执行图标。通常传 `iconNameOf(id)`，为空时传 `id` 本身 |
| `launch` | `bool launch(string desktopId)` | 启动应用：应用管理器在线时经其 `Application.Launch`（负责容器化包装与运行环境），失败自动回退直接执行；离线时直接执行解析后的 Exec（含字段码展开）。仅限已注册条目 |
| `defaultAppIds` | `string[] defaultAppIds()` | 默认程序四元组 `[浏览器, 终端, 文本编辑器, 邮箱]`（均不带 `.desktop`）。浏览器/邮箱/文本编辑器按 XDG mimeapps（`x-scheme-handler/http(s)`、`mailto`、`text/plain` 等），终端读 `com.deepin.desktop.default-applications.terminal`（控制中心"默认程序"终端项同源）；每类均有常见应用兜底，解析不到的位置为空串 |
| `refresh` | `void refresh()` | 强制重建（目录变化时宿主自动调度，一般无需手动触发） |

信号：`availableChanged()`（应用管理器上线/下线）、`entriesChanged()`。
依赖说明：条目聚合无需额外服务；`org.desktopspec.ApplicationManager1` 由 dde-application-manager（dde-app-services）提供（deepin/UOS v25 桌面必需服务），缺失时启动降级为直接 Exec，功能不受影响。小组件展示"应用快捷启动器"默认四应用时应以 `defaultAppIds()` 解析而不是硬编码 id。

## 7. 面板 API（预留）

以下接口为本规范预留，尚未实现，未来版本按此契约提供：

| 接口 | 说明 |
|---|---|
| `requestRemoveSelf()` | 小组件请求从面板移除自身实例 |
| `requestResize(cols, rows)` | 小组件请求变更占位尺寸 |
| `showToast(message)` | 在面板层显示轻量提示 |
| `openUrl(url)` | 用系统默认浏览器/应用打开链接 |
| `getSettingsSchema()` / `onSettingsChanged(key, value)` | 兼容旧规范名称；1.2 起配置已通过 manifest `settings` 与 `widgetConfig` 提供 |

## 8. .dwpkg 包格式（第三方分发）

- 本质：`tar.xz` 压缩包（压缩率高）。
- 内容：小组件目录（含 `manifest.json` 与入口文件），包根或第一层子目录均可。
- 导入流程（宿主侧）：列出包内容校验路径安全（拒绝 `..` 与绝对路径）→ 解压到临时目录 →
  查找并解析 `manifest.json` → 校验 `id` 合法且未安装 → 移动到
  `~/.local/share/org.deepin.ds.widgettoolbar/widgets/<id>/`。
- 卸载：删除该目录（内置小组件拒绝卸载）。

## 9. 与 dde-shell 的关系（面板插件边界）

本工具条是 dde-shell 2.x 的 **Panel 插件** `org.deepin.ds.widgettoolbar`，不是独立应用，也不是一组
DApplet。内置小组件（含天气）是宿主 qrc 里的 QML 资源卡片，由本插件统一加载、布局与渲染：

| 项目 | 值 | 说明 |
|---|---|---|
| 插件 Id | `org.deepin.ds.widgettoolbar` | 与历史版本一致，升级不改 |
| `metadata.json` | `ContainmentType: Panel`、`Url: main.qml`、`Category: DDE` | 安装于 `/usr/share/dde-shell/org.deepin.ds.widgettoolbar/` |
| 插件库 | `/usr/lib/<triplet>/dde-shell/org.deepin.ds.widgettoolbar.so` | 继承 `DPanel` 并由 `D_APPLET_CLASS(WidgetToolbarPanel)` 注册，由 dde-shell 加载 |
| 小组件资源 | `/usr/share/dde-shell/org.deepin.ds.widgettoolbar/widgets/<id>/` | 内置卡片随插件安装，不能单独安装或卸载 |
| 翻译 | `/usr/share/dde-shell/org.deepin.ds.widgettoolbar/translations/*.qm` | 由 dde-shell 翻译机制加载 |

边界约定：

- 天气卡片**不新增 dde-shell 插件**：不注册新的 `Plugin.Id`、不新增 `D_APPLET_CLASS` 工厂或
  `dde-shell/plugins/*.so`，也不改变本插件的安装路径与 `ContainmentType`。
- 不使用 dde-shell 私有接口，也不经 `dde-tray-loader` 的托盘插件接口（托盘按钮是同一安装包的
  独立部件，与内置卡片互不依赖）；面板与卡片只使用 dde-shell 公开的 QML 能力（`DPanel` 的附加
  属性如 `Panel.widgetManager`、公开主题组件）和本文档列出的宿主代理。
- 主题、字体、图标与国际化遵循 DTK/dde-shell：颜色与字体取自 DTK 主题（不硬编码）、图标按
  XDG 主题查找、文案经 `.ts`/`.qm` 翻译；不引入独立设置守护进程或常驻服务。
- 安装本工具条即获得全部内置卡片，**不需要也不应提示用户安装独立的天气 applet**；卸载同一包即
  全部移除。

## 10. 版本兼容策略

- 小组件声明 `apiVersion`；宿主加载时先校验主版本：非 `1` 则拒绝加载并告警（不静默失败）；次版本高于宿主实现（当前 `1.13`）时照常加载，但会打一条明确告警，便于定位"组件功能不全"。宿主版本常量见 `panel/widgettypes.h` 的 `WidgetTypes::kApiMinorVersion`，须与本文档保持一致。
- 宿主新增接口走次版本递增，不破坏既有小组件（1.0 小组件仍可加载）。
- 当前宿主实现：`apiVersion = "1.13"`（1.1 新增 `Lyrics`；1.2 新增 `sizes`、`settings`、`widgetConfig` 及 GPU/NPU/磁盘 IO 监控；1.3 新增 `SystemInfo.updateMonitor` / `releaseMonitor` 多客户端监控；1.4 新增 `MediaPlayers` / `MediaPlayer` 与 `player` 设置类型；1.5 新增 `AudioVisualizer` 系统音频频谱代理；1.6 新增 `WidgetHost.activateWindow` 键盘焦点请求；1.7 新增 `DesktopApps` 桌面程序代理与 `launcherList` 设置类型（三级应用选择面板、`_` 前缀内部键，及内置应用快捷启动器与 `4×1` 长条规格）；1.8 新增 `Network` 网络能力代理、`image` 设置类型与 manifest `actions` 右键动作；1.9 新增 manifest `requiresNetwork` 声明与添加面板首次网络服务同意门控；1.10 新增 settings `slider` 类型（`min`/`max`/`step`，设置行渲染为滑块+数值框）；1.11 新增 settings `lockWhen` 声明式值联动（源触发值锁定目标 enum 值、恢复记忆、反向回退，经 `_lk_*` 内部键持久化）；1.12 新增 `Lyrics` 逐字卡拉OK属性（`karaokeActive` / `charSung` / `charTotal` / `sungText` / `unsungText` 与 `karaokeChanged` 信号），歌词 D-Bus 接口随 Ter-Music 歌词 API v7 迁移至 `cn.org.huansoft.ter_music.Lyrics`）；1.13 新增 `Location` 系统定位代理（授权门控、15 分钟缓存、并发合并、8 秒超时、失败退避；位置对象附带 GeoClue 可选 `description`）与 manifest `requiresLocation` 声明、首次添加“先位置后网络”的授权顺序（DConfig `locationConsentGranted` / `locationConsentPrompted`），以及可搜索枚举配置（settings `searchable` / `optionsFile` / `keywords` / `matchFields`、`WidgetHost.settingOption` / `settingOptions` 与 `SettingsSearch`、枚举选项的 `latitude`/`longitude` 坐标，支撑天气的 440 项地区正则搜索与最近地区兜底）。

## 11. 生命周期（当前范围）

已实现：加载（添加 → 注入上下文 → 渲染）、移除实例、卸载（第三方）、数据持久化。

规划中（后续版本）：`onActivate/onDeactivate`（滚入/滚出可视区）、`onResize`、
`onSuspend/onResume`、`onThemeChanged` 主题令牌下发、DBus 权限模型、事件总线。

## 12. 已知限制

- 网格支持长按拖放调整位置；右键菜单可切换 `sizes` 声明的占位尺寸，切换时冲突实例联动避让并持久化。
- 小组件设置页由 manifest `settings` schema 自动生成，支持列出的基础类型及 `timezoneList`。
- 明文网络与任意路径访问不可达：网络访问已以受控代理形式开放（`Network`，仅 https、限大小、
  下载落盘与 `FileIO` 同沙箱），小组件仍不允许直接发起网络请求；也不允许直接访问系统 D-Bus
  与音频服务，只能使用宿主能力代理
  （`FileIO` / `Network` / `Location` / `SystemInfo` / `Lyrics` / `Timezones` / `ClockTime` / `WidgetHost` / `MediaPlayers` / `MediaPlayer` / `AudioVisualizer` / `DesktopApps`）。
- 联网组件的添加受同意门控（1.9）：未同意"使用网络服务提示"前不能添加声明 `requiresNetwork` 的组件——不同意/Esc/关闭弹窗均不添加、不写配置；同意一次（DConfig `networkConsentGranted`，全局生效、重启保留）后不再询问。门控仅作用于新增实例流程，不影响已添加实例的运行；同时声明 `requiresLocation` 时先位置后网络（见 §3）。
- 位置服务的添加与读取受授权门控（1.13）：未同意位置授权前 `Location.allowed` 为 `false`，`refresh()` 立即返回 `permission-denied` 且不发 D-Bus；授权全局一次、重启保留；`locationConsentPrompted` 只在明确允许/拒绝后写入，拒绝后同一次安装不反复弹窗；运行 `uninstall.sh` 卸载（即使保留用户数据）会撤销调用者当前用户的这两个键（多用户请各用户分别运行），dpkg/apt 移除/purge 时 `debian/prerm` 按活跃图形会话逐用户 best-effort 撤销、失败只告警、upgrade 保留，重装后重新询问。定位依赖系统 GeoClue2 与安装包提供的 `/etc/geoclue/conf.d/50-deepin-widgettoolbar.conf` 白名单；未安装 GeoClue 时报 `unavailable`，白名单缺失导致 `AddAgent` 被拒时报 `permission-denied`，均非静默失败。
- 位置授权只覆盖自动定位，手动地区选择与它相互独立（1.13）：手动城市走普通设置项，不读系统位置、不需要授权；拒绝授权或定位失败后天气回退北京并显示“北京（默认）”，用户可随时在“设置 → 地区”改选。`Location` 不做反向地理编码；自动定位成功时显示“当前位置 <位置>”：优先 GeoClue 的可选属性 `Location.Description`（经常为空），但它也可能是 WiFi/基站源回退 IP 定位时写入的机器标记（形如 `<fallback> fallback (from <source> data)`，如 `ipf fallback (from WiFi data)`），或普通定位成功时直接写入的纯数据源标签（`WiFi`、`3GPP`、`3GPP + WiFi`、`GeoIP`、`GPS GGA`、`GPS RMC`、`GPS GGA+RMC`），都不是地名；`Location` 仍原样透传该属性，天气组件把这些情况一并按空描述处理，在 50 km 内用内置地区库做离线最近地区兜底，再不行显示格式化坐标，绝不只剩空泛的“当前位置”，也绝不显示标记或标签原文。IP 回退的坐标可能很粗（实测 `accuracy` 25000 米），不应据此暗示精确位置。
- 小组件间事件总线（`bus.emit/on`）未实现。
