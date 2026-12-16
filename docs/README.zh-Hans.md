<div align="center">

# 🧩 deepin-widget-toolbar（小组件工具栏）

![License: GPLv3](https://img.shields.io/badge/License-GPLv3-blue.svg)
![Platform: Linux](https://img.shields.io/badge/Platform-Linux-green.svg)
![Qt 6](https://img.shields.io/badge/Qt-6.8+-green.svg)
![DTK 6](https://img.shields.io/badge/DTK-6.0+-orange.svg)
![dde-shell](https://img.shields.io/badge/dde--shell-2.0+-blue.svg)
[![deepin Skills](https://img.shields.io/badge/deepin--Skills-Open--Source-blue.svg)](https://github.com/linuxdeepin/deepin-skills)

面向 deepin 桌面、基于 dde-shell 插件体系的 Vista 风格小组件工具栏。

</div>

🌐 **语言**: [English](README.md) | [简体中文](README.zh-Hans.md) | [文言文](README.zh-Pre-Qin.md)

## ✨ 特性

- **📐 侧栏面板**：常驻屏幕边缘；左/右时为 380 px 宽（与通知中心一致），上/下时变为横跨屏幕宽度的横向条
- **🧩 小组件网格**：方向由面板位置推导。左/右为 4 列网格、纵向无限滚动；上/下为严格 4 行、从左向右按列填充、可横向滚动。两种方向下组件都按 `cols × rows` 占格，卡片像素尺寸与卡片下方名称不变
- **📍 位置**：唯一的位置设置——**自动 / 上 / 下 / 左 / 右**。上/下切换为横向四行布局，左/右保持纵向布局。**自动**跟随 dde-shell 任务栏位置（优先任务栏 DConfig，任务栏 applet 后备），任务栏移动或重启后自动重解析；值非法或缺失时回退到 **右**。默认为 **右**（经典纵向侧栏），**自动**需手动选择
- **🖱️ 拖放与整理**：长按可将组件拖到任意格子，位置持久保存、不强制补位；拖动时其他组件实时让位，并显示落点预览；左下角"整理"按钮把组件压实到左上角
- **➕ 添加组件**：底部"添加"按钮弹出内置与已安装组件列表，支持 `.dwpkg`（tar.xz）导入与第三方组件卸载；首次添加需要网络或定位权限的组件时会请求授权，此后记住选择。定位授权仅用于自动定位，在组件设置里手动选城市不需要授权
- **🖱️ 右键菜单**：右键组件可切换尺寸、执行动作、打开设置或移除
- **🕐 内置组件**：时钟（数字/指针）、日历、系统监视器（CPU/内存/磁盘/GPU/NPU）、便签（可选待办模式）、世界时间、频谱面板、端闱乐部歌词、播放控制器、应用快捷启动器，以及相框与天气。各组件支持的尺寸为 `1×1` / `2×2` / `4×1` / `4×2` / `4×4`。天气按尺寸显示当前天气与 3 日或 7 日预报，使用 Open-Meteo 无需 API key，可见时每 15 分钟刷新，可从内置地区库搜索选城
- **🎨 组件样式**：系统监视器卡片的 **图表样式** 提供八种样式：**条形进度条**（默认）、**分段方块**、**环形仪表**、**半环仪表**、**LED 点阵**、**刻度标尺**、**液面填充**、**折线趋势图**；频谱面板的 **频谱样式** 提供 **柱状**（默认）、**波形**、**点阵**、**镜像**、**环形**、**山脊**、**星火**。二者都是组件级设置（右键卡片 → 设置），选择随卡片持久保存；未知或缺失值回退默认样式（**条形进度条** / **柱状**）。**折线趋势图** 仅在卡片与面板可见且存在指标时按刷新间隔采样，每个指标保留最近 32 个样本，经 EMA（α = 0.35）平滑后以 PCHIP 单调重采样，绘制固定 0..1 纵轴的折线趋势（轨道、半透明面积与最新点标记）；其余样式不启动采样定时器
- **🔌 开放接口**：manifest 声明尺寸、设置、动作与能力需求，组件获得实例上下文并可调用宿主能力代理；规范见 [widget-api.md](widget-api.md)
- **⚙️ 面板设置**：显示面板、置顶、卡片透明模式、卡片名称、通透模式与调试模式
- **🏷️ 卡片名称**：每张卡片下方显示本地化名称，过长以 `…` 省略（悬停显示全文）；全局开关，默认开启
- **📌 置顶/置底**：标题栏图钉按钮在"始终置顶"与"可被普通窗口覆盖"之间切换
- **🪟 通透模式**：**设置 → 通透模式** 提供 **关闭**（默认，行为不变）、**自动**、**始终** 三档。通透时隐藏面板外框（chrome）——纵向为标题栏与「整理/添加」按钮行，横向为左右轨道——卡片铺满释放出的空间。**自动**档下，指针离开面板边缘热区（纵向为顶部/底部带，横向为左/右轨道带）0.8 秒后隐藏；移回热区立即恢复；左上角半透明 **`<`** 按钮可临时取消通透：chrome 重新显示，指针停留在热区内时保持展开，离开热区 0.8 秒后再次隐藏（悬停追踪失效时仍会保持展开 3 秒再重新计时）。拖动卡片或任一弹窗/菜单打开时冻结切换。**始终**档长期隐藏且不显示按钮，需回到设置改回其他档位。自动档使用弹性过渡，其余档位瞬切；非法或缺失值回退到 **关闭**
- **🫥 避让**：多任务视图打开、或其他 DDE 面板（通知中心、控制中心、启动台等）与侧栏叠合时，面板自动隐藏，关闭后恢复；叠合检测仅 X11 生效
- **🔘 任务栏按钮**：托盘按钮控制面板显隐，是唯一开关，失焦不会自动隐藏
- **💾 状态持久化**：面板设置存于 DConfig，重启后恢复；组件实例存于 `~/.local/share/org.deepin.ds.widgettoolbar/installed.json`。每个实例为两个方向各存独立槽位（schema v2），切换方向不丢组件；旧版本仍可从顶层纵向坐标读取降级布局
- **🐞 调试日志**：开启调试模式后日志写入 `~/.cache/logs/deepin-widget-toolbar/`（每次运行一个文件，满 2500 行滚动）；默认关闭，该目录属普通缓存、随时可删
- **🌐 国际化**：23 种语言翻译，未翻译条目回退英文源串
- **🖥️ 多屏支持**：面板跟随任务栏所在屏幕

## 🏗️ 架构

两个插件通过会话总线 D-Bus 通信：

```mermaid
flowchart LR
    subgraph Shell["dde-shell 进程"]
        Panel["org.deepin.ds.widgettoolbar<br/>DPanel 侧栏（380 px）<br/>DConfig 持久化"]
    end
    subgraph Tray["trayplugin-loader 进程"]
        Button["libwidget-toolbar.so<br/>任务栏托盘触发按钮<br/>点击切换显隐"]
    end
    Panel <-->|"D-Bus · org.deepin.dde.widgettoolbar"| Button
```

- **面板**（`panel/`）：dde-shell `DPanel` 插件（`org.deepin.ds.widgettoolbar`），提供 D-Bus 服务 `org.deepin.dde.widgettoolbar`，含 `toggle()` / `show()` / `hide()` 方法与 `visible` / `pinned` 属性
- **托盘按钮**（`tray/`）：dde-tray-loader 插件（`PluginsItemInterfaceV2`，`Type_Tray`），作为 D-Bus 客户端切换面板并同步显隐状态

## 📋 依赖要求

- deepin / UOS v25，dde-shell 2.0.52+（运行时）
- Qt 6.8+ 与 DTK 6 开发包
- `libdde-shell-dev`（2.0.52）
- dde-tray-loader 2.0.38（运行时，托盘插件需要）
- `geoclue-2.0`（运行时，天气自动定位需要；缺失时回退北京）

## 🚀 构建

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

> 本地构建请带 `-DCMAKE_BUILD_TYPE=Release`；官方 Debian 包已是 Release 构建。

## 📦 安装

```bash
./install.sh               # 一键安装：构建 + 部署 + reload DConfig 配置项 + 重启 dde-shell
./uninstall.sh             # 一键卸载（当前用户）：撤销位置授权、询问设置/数据、删除文件、重启 dde-shell
```

`install.sh` 通过 `org.desktopspec.ConfigManager.reload` 重新加载 DConfig 描述，使新增配置项立即可写。它刻意**不**重启 `dde-dconfig-daemon`：重启会让已运行的 DDE 组件（尤其是 dde-appearance）持有的配置连接失效，破坏自动亮暗色切换。如果旧版安装脚本已经弄坏当前会话，重装无法修复，需注销重登一次。`uninstall.sh` 同样不重启守护进程。

面板会安装 GeoClue2 drop-in（`/etc/geoclue/conf.d/50-deepin-widgettoolbar.conf`），把宿主的桌面文件 id 加入白名单，不含 app 段；宿主侧边界是 DConfig 位置授权。缺少 `geoclue-2.0` 或该配置时，定位会干净地失败，天气回退北京。

面板设置是 DConfig 覆盖项，普通重装会沿用。`uninstall.sh` 询问是否重置本插件的设置键；位置授权则始终为调用者撤销（多用户机器请在每个桌面用户下各运行一次，或移除软件包以覆盖所有图形会话），重装后重新询问。可手动重置单项：

```bash
dde-dconfig reset -a org.deepin.dde.shell -r org.deepin.ds.widgettoolbar -k cardTransparent
```

## 🖱️ 使用

1. 点击任务栏托盘区的小组件工具栏按钮显示或隐藏面板
2. 点击标题栏图钉按钮切换置顶（始终在其他窗口之上）/置底（可被覆盖），状态重启后保持
3. 拖动卡片重新排列，用"整理"按钮压实到左上角（纵向）或最左列（横向）。横向下标题与图钉竖排在左侧、整理与添加竖排在右侧，不挤占网格四行
4. 右键卡片打开组件菜单，右键面板空白处打开面板设置；**设置 → 位置**可在自动/上/下/左/右之间切换
5. **设置 → 通透模式** 在关闭/自动/始终之间切换：自动档下把指针移到顶部/底部（纵向）或左/右轨道（横向）即可唤回面板外框（chrome），或点击左上角 `<` 按钮临时取消通透。组件样式在组件自己的设置里：系统监视器的 **图表样式**、频谱面板的 **频谱样式**
6. 排查问题时打开 **设置 → 启用调试日志**，日志写入 `~/.cache/logs/deepin-widget-toolbar/`，每次运行一个文件；关闭开关即完全停止写入

## ⚠️ 已知限制

- **置底模式不再压缩工作区**：置底时不声明 exclusion zone，全屏与最大化窗口不会再在屏幕边缘留下黑边
- **桌面图标不避让面板**：dde-desktop 只按屏幕几何减去 dock 计算可用区域，置底时面板可能盖住最右侧一列图标；修复需改 dde-file-manager，不在本插件范围内
- **行数超过 4 的第三方组件**：横向模式放不进严格四行，因而被隐藏，设置面板会提示数量；切回左/右即恢复，实例与数据都不会丢失
- **天气自动定位是尽力而为**："当前位置"标签不是反向地理编码；GeoClue 可能不返回地名或只返回来源标签，此时卡片回退到离线地区库中 50 km 内最近地区，或格式化坐标；IP 定位可能较粗。自动定位需要 GeoClue2 与授权，否则显示北京；手动选城不需要二者

## ✅ 验证

- 面板出现在屏幕右侧，宽 380 px，带标题与图钉按钮；任务栏按钮可切换显隐并同步状态
- 卡片按 4 列排布，拖到任意格子后位置持久，"整理"按钮压实到左上角
- **位置**切到上/下后，面板变为横跨屏幕的横向条：严格四行、从左向右填充，标题/图钉在左、整理/添加在右；切回左/右恢复纵向布局，不重叠、不丢组件
- **通透模式**：自动档在指针离开边缘热区 0.8 秒后隐藏标题栏/按钮行（横向为左右轨道），移回或按 `<` 按钮后恢复；始终档持续隐藏且无按钮；关闭档行为不变
- 系统监视器渲染全部八种图表样式（折线趋势图仅在可见时按刷新间隔逐步累积历史），频谱面板渲染七种样式，选择在重启后保留
- 右键菜单提供各组件声明的尺寸与动作；设置立即生效且重启后保留
- 置顶时面板不被覆盖；多任务视图与 DDE 面板叠合时（X11）面板隐藏
- 点击面板外不会关闭；卡片名称显示在下方，省略文字悬停显示全文
- 天气三种尺寸渲染正常、可见时刷新、无定位时显示北京、手动选城无需授权
- 状态在重启后保持

## 📁 目录结构

```
deepin-widget-toolbar/
├── CMakeLists.txt          # 顶层构建（panel + tray）
├── install.sh              # 一键安装（构建 + 部署 + reload DConfig + 重启 dde-shell）
├── uninstall.sh            # 一键卸载（设置/数据询问 + 删除 + 重启 dde-shell）
├── build-deb.sh            # Debian 打包脚本（临时副本 dpkg-buildpackage → dist/）
├── LICENSE                 # GNU GPL v3 全文
├── debian/                 # Debian 打包配置
├── docs/                   # 文档
│   ├── README.md           # 英文
│   ├── README.zh-Hans.md   # 简体中文
│   ├── README.zh-Pre-Qin.md# 文言文（先秦文风）
│   ├── widget-api.md       # 小组件开放接口规范
│   └── system-monitor.md   # 指标来源与公式
├── panel/                  # dde-shell DPanel 插件（网格、拖放、组件宿主、能力代理、QML 组件）
├── tray/                   # dde-tray-loader 插件（任务栏按钮、D-Bus 客户端）
└── panel/package/widgets/  # 内置组件的 QML 与 manifest
```

## 📜 许可证

本项目采用 [GNU 通用公共许可证 v3.0](../LICENSE)（或更高版本）。

`tray/interfaces/` 下的接口头文件来自 [dde-tray-loader](https://github.com/linuxdeepin/dde-tray-loader)，采用 LGPL-3.0-or-later 许可（见文件头）。

天气数据来自 [Open-Meteo.com](https://open-meteo.com/)，采用 CC BY 4.0。随包地区库（`panel/package/widgets/weather/regions.json`）的数据来自 GeoNames（CC BY 4.0）、Open-Meteo Geocoding（CC BY 4.0）与 Administrative-divisions-of-China（MIT）；来源与许可记录在该文件的 `metadata` 块及组件的 `manifest.json`。
