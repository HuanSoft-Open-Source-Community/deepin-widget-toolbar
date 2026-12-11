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

- **📐 侧栏面板**：常驻于屏幕右侧的侧栏，宽度与通知中心一致（380 px）
- **🧩 小组件网格**：4 列网格布局，纵向无限滚动（DDE 样式滚动条，不活跃自动隐藏）；小组件按 `cols × rows` 占格
- **🖱️ 拖放与整理**：长按可把小组件拖到任意格子（含每行非首列）；位置持久保持、不做强制补位；拖拽过程中被占用的小组件会实时双向让位（多个组件联动、带动画），留在被拖卡片原位的半透明虚影会跟随预测落点逐格移动（弹性动画），松手前即可看到确切落点，移开或取消则回弹；上浮预览当帧出现在指针处、不做飞入；左下角"整理"按钮按左上优先压实
- **➕ 添加面板**：底部"添加"按钮弹出面板（透明毛玻璃、系统圆角、圆形叉号关闭、无标题栏），陈列内置与已添加小组件，支持 `.dwpkg`（tar.xz）导入与第三方卸载；首次添加 manifest 声明 `requiresNetwork` 的卡片会先弹出"使用网络服务提示"，同意（全局一次，经 DConfig 持久化、重启保留）后方可添加。同时声明 `requiresLocation` 与 `requiresNetwork` 的卡片先问位置、后问网络：拒绝位置不取消添加（天气因此以北京兜底），拒绝网络提示才取消本次添加。位置授权记录在 DConfig：`locationConsentPrompted` 只在用户明确允许或拒绝后写入（按 `Esc` 或点弹窗外关闭不算），同一次安装不会重复打扰；`locationConsentGranted` 记录授权结果。运行 `uninstall.sh` 只撤销**调用者当前用户**的这两个键（多用户机器请在每个桌面用户下各运行一次）；用 `dpkg`/`apt` 移除软件包时，则由软件包的 `prerm` 在删除任何文件之前，为每个处于图形会话的用户分别重置并复查；找不到会话或 `dde-dconfig` 时只告警并给出手动命令，绝不阻断 dpkg；`upgrade` 则保留已有授权。两种方式都会让重装后首次添加重新询问。`uninstall.sh` 仍是一站式路径，额外询问面板设置与小组件数据。它只影响自动定位——在组件设置里手动选城市不需要授权，也不会调用系统定位。
- **🖱️ 组件右键菜单**：右键任意小组件可切换 manifest 声明的尺寸（`1×1` / `2×2` / `4×1` / `4×2` / `4×4`）、触发 manifest 声明的自定义动作、打开按实例保存的配置面板或取消显示
- **🕐 内置小组件**：时钟（数字/指针）、日历、资源监视仪表（所有尺寸都提供 CPU/内存/磁盘 IO/GPU/NPU 开关；2×2 固定单列，4×2/4×4 默认双列，任何尺寸都可显示全部已启用指标，单列时自动压缩行距与行高；刷新间隔可选 1/2/5 秒且默认 5 秒；后台按需采样；使用轻量静态进度条）、便签（按实例隔离持久化；可选*待办模式*：行首圆点空心/实心点击切换，完成行文字变浅并加删除线，内容无限滚动；新增*自动换行*开关（默认开启），长行在卡片宽度内换行、续行不再出行首圆点；关闭后显示横向滚动条并支持纵横双向滚动；数据以 XML 持久化，首次加载自动迁移旧 `.txt`）、世界时间（五种规格 `1×1`/`2×2`/`4×1`/`4×2`/`4×4`；数字列表或随尺寸变化的指针表盘网格，`4×1` 长条为单行四格，数字模式隐去标题、格内时间与地区名上下排列；时区与地区名跟随控制中心时间设置）、频谱面板（跟随系统播放的音频自由跃动，幅度与颜色可配置，缺省淡绿背景与主题色频谱）、可配置字体与颜色的端闱乐部歌词小组件（Ter-Music 提供逐字时间时，活动句按字符做卡拉OK高亮：已唱字明亮、未唱字变淡；无逐字时间时退化为整句高亮），以及播放控制器（MPRIS 曲目/封面，上一曲/播放暂停/下一曲，进度条（中/大卡显示已播/总时长）、播放器支持时点击 seek，自动或锁定播放器；2×2 小卡也显示紧凑的曲名与艺术家）、应用快捷启动器（方格单元一软件，五种规格小/中/长/宽/大、缺省为新增的 4×1 长条；按容量显示已配置应用（至多 16 个），未放满时末位出现"+"；新实例自动预置浏览器/终端/文本编辑器/邮箱四个默认程序；逐格程序经三级应用列表设定（图标 + 应用名 + 确认/取消，选中高亮）；标签、标签颜色、启动器底色与卡片底色均可配置，沉浸模式同时隐藏标签与启动器底色；应用条目、默认程序与图标渲染与 dde-shell 同源），以及相框（图片来源可选 Bing 每日/随机/往日、自定义 https 网址或本地图片，相框样式/颜色/宽度可配置，且宽度与样式双向联动：宽度拖 0 或改选"无边框"都会让另一项同步归位（样式锁"无边框"、宽度回 0）；宽度回升自动恢复锁定前样式（无可恢复记忆时保底回退缺省“实线”），锁定时改选其它样式则宽度回退调整前值（无记录回退缺省 4）；虚线类图案另有两枚 0–24 滑块："间距" `dashGap`（缺省 4，虚线类线型的基准缝宽，各线型在其上叠加自身固有偏移以保持相对疏密，归零可令点划粘连）与"点划长度" `dashLen`（缺省 0，在段长随边框宽度线性变化的基线之上为每段点划追加的加长量）；取缺省值 4/0 时，任意边框宽度下的图案与纯自动缩放模型逐像素一致，且仅对虚线/点线/点划线/长虚线/密集点线五种 Canvas 线型有意义，实线/双线/无边框不受影响；右键"刷新"动作强制重新取图）。时钟与世界时间支持预加载时间模式（默认开启）：所有可见表盘共享宿主唯一秒级时间源，指针表盘使用缓存静态表盘与 GPU 合成指针，大量表盘可同步运动而不卡顿。天气卡片（默认 2×2 仅显示当前天气；4×2 为左右分栏——左栏当前天气、右栏近 3 日横排（3 列等宽、今日整列高亮）；4×4 为上半部当前摘要加下半部近 7 日横排（7 列等宽、今日整列高亮）；数据来自 Open-Meteo https、无需 API key；自动定位经系统 GeoClue2 服务，首次添加时先征求位置授权，拒绝或不可用时以北京兜底；定位成功时显示“当前位置 <位置>”——优先使用 GeoClue 可选属性 `Location.Description` 中的真实地名；该属性为空、是 WiFi/基站回退 IP 定位时写入的机器标记（形如 `<fallback> fallback (from <source> data)`，如 `ipf fallback (from WiFi data)`，并非地名），或只是普通定位成功时直接写入的纯数据源标签（`WiFi`、`3GPP`、`3GPP + WiFi`、`GeoIP`、`GPS GGA`、`GPS RMC`、`GPS GGA+RMC`）时，都按空描述处理，在 50 km 内用内置地区库做离线最近地区兜底（不联网，也不调用任何需要 key 的反向地理编码服务），再不行显示格式化坐标，不会只剩空泛的“当前位置”，也不会显示标记或标签原文；IP 回退的定位可能较粗（实测 `accuracy` 25000 米），不暗示其精确；也可在设置中从 440 项地区库按正则搜索手动选城，手动选城不需要定位授权、也不会调用系统定位；面板可见时每 15 分钟自动刷新，右键“刷新”可强制取数；天气数据由 Open-Meteo.com 提供，CC BY 4.0，地区数据来自 GeoNames / Open-Meteo Geocoding，CC BY 4.0，以及 Administrative-divisions-of-China，MIT）。天气卡片另有背景色、文字色、强调色三项配色：亮色默认 #E8F3FF 天空蓝底、#13324B 深蓝字、#A04708 暖橙强调，暗色默认 #16243A、#EAF2FF、#F3B45F，随系统明暗主题切换；透明卡片下文字与强调回退主题文字色/高亮色；使用默认配色且卡片自身底色开启时，正文对比度不低于 4.5:1；取色器自选颜色按实例持久化且始终优先，对比度由用户自行选择。所有内置小组件还支持逐元素主题色（默认预设随系统明暗主题切换，自定义取色始终优先）与透明背景开关（默认关闭），颜色输入经校验后才渲染。颜色项还内置隐藏的流光彩虹彩蛋：在取色弹窗内 3 秒内依次按上上下下左右左右BA可预览流光色，确认后写回——该部位沿卡片横向呈现总跨度 0.6 圈色相的空间彩虹并随共享相位缓慢跑马（日历格、频谱柱、监控行、启动器单元等重复元素按各自 x 铺开，歌词行、数字钟时间、曲目名等单块大文字经着色器在字形内部呈现段内渐变）；每张卡同一时刻至多一个颜色部位为流光（含世界时钟每盘 4 个子色位），其余部位连招不响应、提交被拦截保持原色；手改配置造成多处流光时渲染层只认第一个，打开设置面板会自动收敛落盘；透明模式下被隐藏的卡片底色与主题自适应文字不参与流光
- **🔌 开放接口**：manifest（`sizes` + `settings` + `actions` + `requiresNetwork` + `requiresLocation`）+ 实例上下文注入（`dataDir`/`instanceId`/`widgetConfig`）+ 宿主能力代理（`FileIO`/`Network`/`Location`/`SystemInfo`/`Lyrics`/`Timezones`/`ClockTime`/`MediaPlayers`/`MediaPlayer`/`AudioVisualizer`/`DesktopApps`/`WidgetHost`/`SettingsSearch`），规范见 [widget-api.md](widget-api.md)
- **⚙️ 面板设置**："设置"弹窗（右键 → 设置，或经托盘菜单）提供显示面板、置顶、*卡片透明模式*、*卡片名称显示*与*调试模式*五项开关：卡片透明模式开启时所有小组件卡片使用半透明叠层底（默认关闭），与每个小组件自身的透明背景开关相互独立；调试模式（默认关闭）是面板能否向磁盘写日志的唯一闸门
- **🏷️ 卡片名称**：每张卡片下方居中显示该小组件的（本地化）名称，单行、宽度不超过卡片本身、溢出以 `…` 收尾；鼠标悬停在被截断的文字上（弹窗与卡片内的其它省略文字同理）会在鼠标附近浮出全文，未截断则不提示；**只有全局开关**，刻意不提供单卡片显隐；开启时单元格由正方形变为略高的长方形（格高 = 格宽 + 名称条高 − 4）而非横向压缩卡片，故各卡片宽度与关闭时完全一致、左右边缘仍与列对齐（单行卡片仅矮 4 像素，多行卡片随格高变高）（默认开启）
- **📌 置顶/置底**：标题栏的 DTK 图钉按钮在*置顶*（始终在其他窗口之上，`LayerOverlay`）与*置底*（可被普通窗口覆盖，`LayerButtom`）之间切换
- **🫥 多任务视图避让**：唤起多任务视图（kwin 概览）时——无论经任务栏按钮、Meta+S 还是触摸板——面板临时隐藏避让，置顶与置底两种模式皆然；视图一退出面板立即自动回归，无需再次唤起，持久化的显隐状态与托盘按钮高亮全程不受影响
- **🚪 面板避让**：当其他 DDE 面板在几何上*确实与*右侧栏叠合——通知弹出、通知中心、控制中心、电源/注销对话框、剪贴板面板、启动台，或托盘快捷面板与展开小卡（面板自己的 13×13 停驻占位窗不计）——面板同样临时隐藏、待其关闭或移开即时回归（与多任务视图避让同款，共用弹窗收起逻辑）；展开在侧栏之外的小卡不再误隐。仅 X11 生效：依各窗口的 WM_NAME / WM_CLASS 与其在 root 上的绝对矩形识别，而侧栏自身矩形**直接读它自己的 X11 窗口（像素）**，所以面板隐藏期间判定依然精确。避让期间每 2 秒按窗口树真值对账一次、托盘按钮在显示前也会先对账——**任何"没送到的事件"都不会再让面板永久不显示**；目标窗**权威离场**（Unmap/Destroy）即刻解除避让，而可能被一次瞬态误读伪造的"脱靶/不叠合"（空读名、尺寸瞬时跌阈、面板矩形暂不可知）须经两次独立复核确认才释放（复核间隔 500ms）；对账偶尔扫不到的在册避让条目（实测 dde 弹出面会以销毁→重建轮换窗口 id，X11 窗亦被 WM 反复 reparent）改按其自身窗口 id **活性直查**——仍可见即保持避让，唯销毁/不可见（含祖先收起致 UNVIEWABLE）才权威释放，"一时扫不到"不再是离场证据——**避让不再开始几秒后自己悄悄失效**；避让的开始/释放候选/结束与滞留条目清理均以 **warning 级**日志（`panelavoid:` 前缀）记录（dde-shell 默认压掉 info 级），事后一条 journalctl 即可定位
- **🔘 任务栏触发按钮**：dde-dock 托盘插件控制面板显隐——这是显示/隐藏的唯一途径，失焦不会自动关闭
- **💾 状态持久化**：`visible`、`pinned`、卡片透明模式、`showCardNames`、`networkConsentGranted` 与 `debugMode` 经 DConfig 持久化，重启后恢复；小组件实例清单存于 `~/.local/share/org.deepin.ds.widgettoolbar/installed.json`，按实例配置存于对应小组件数据目录
- **🐞 调试日志**：开启*调试模式*后，面板把带时间戳的日志写入 `~/.cache/logs/deepin-widget-toolbar/`，覆盖面板显隐与置顶变更、两条避让路径、多任务视图信号、小组件扫描与增删实例，以及全部错误与降级分支；单个文件满 2500 行即另起一个新时间戳文件。默认关闭，关闭时一条都不写——对账心跳这类高频点刻意不落日志，只记真实跃变与故障
- **🌐 国际化**：QML 全量 `qsTr`（英文源串），23 种语言 `.ts`（简体中文完整；繁体中文、香港繁体已译出天气与授权相关条目，其余语言保留原有覆盖，未译条目回退英文源串）
- **🖥️ 多屏支持**：面板跟随任务栏所在的屏幕

## 🏗️ 架构

两个插件通过会话总线 D-Bus 通信：

```mermaid
flowchart LR
    subgraph Shell["dde-shell 进程"]
        Panel["org.deepin.ds.widgettoolbar<br/>DPanel 侧栏（380 px）<br/>标题栏 + DTK 置顶按钮<br/>LayerOverlay / LayerButtom<br/>DConfig 持久化"]
    end
    subgraph Tray["trayplugin-loader 进程"]
        Button["libwidget-toolbar.so<br/>任务栏托盘触发按钮<br/>点击切换面板显隐<br/>同步高亮状态"]
    end
    Panel <-->|"D-Bus · org.deepin.dde.widgettoolbar"| Button
```

- **面板**（`panel/`）：dde-shell `DPanel` 插件（`org.deepin.ds.widgettoolbar`），注册 D-Bus 服务 `org.deepin.dde.widgettoolbar`，提供 `toggle()` / `show()` / `hide()` 方法与 `visible` / `pinned` 属性。
- **托盘按钮**（`tray/`）：dde-tray-loader 插件（`PluginsItemInterfaceV2`，`Type_Tray`），作为 D-Bus 客户端切换面板并反映其显隐状态。

## 📋 依赖要求

- deepin / UOS v25，dde-shell 2.0.52+（运行时）
- Qt 6.8+ 与 DTK 6 开发包
- `libdde-shell-dev`（2.0.52）
- dde-tray-loader 2.0.38（运行时，托盘插件需要）
- geoclue-2.0（运行时，天气组件的系统定位需要；缺失时天气回退北京）

## 🚀 构建

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

> ⚡ **性能说明**：本地构建请带优化开关 `-DCMAKE_BUILD_TYPE=Release`（官方 Debian 包已是 Release；不带此开关的本地构建按 -O0 编译，性能显著下降）。面板对空闲态做了针对性优化：频谱分析在工作线程执行，无频谱小组件可见时线程休眠在条件变量上（CPU≈0）；分析算法为预计算 twiddle 因子的 128 点基数-2 FFT（替代朴素 DFT）；频谱小组件空闲“呼吸”动画从 30fps 降到约 12fps，音频启动时立即恢复 30fps。面板隐藏时卸载小组件对象树以释放 QML 与纹理内存，显示时异步重建。

## 📦 安装

```bash
./install.sh               # 一键安装：自动构建 + 请求管理员权限部署 + 让新增配置项立即生效（reload，不重启守护进程） + 重启 dde-shell
./uninstall.sh             # 一键卸载（仅当前用户）：先撤销该用户的位置授权，再询问是否清除面板设置与小组件数据（y/N），然后删除插件与缓存残留并重启 dde-shell
```

`./install.sh` 还会让**新增的 DConfig 配置项立即可用**：`dde-dconfig-daemon` 只在启动时解析配置描述文件，所以就地升级后它并不认识新加的键——读还能走插件内置的兜底值（这正是新功能升级后立刻出现的原因），但**写会被拒绝**，用户拨动新开关的选择会在下次重启时被悄悄丢掉。因此当描述文件发生变化、或发现本插件有配置项未被识别时，安装脚本会通过 `org.desktopspec.ConfigManager.reload`（仅 root/deepin-daemon 用户）让守护进程重新解析描述文件，并逐个复查配置项。这里刻意**不**重启 `dde-dconfig-daemon`：重启会让已运行的 DDE 组件（如 dde-appearance、dde-shell）长持的 DConfig Manager 对象路径失效，而这些组件不会自动重连。其中关键是 dde-appearance 服务：它的 DConfig 是长持成员，失效后不再推送 XSETTINGS、也不再发出 `Changed` 信号。在 X11 会话中，DDE 组件靠 XSETTINGS 跟随，这条断链会让自动亮暗色切换不再到达 dde-shell 等 DDE 组件——连之后重启的 dde-shell 也收不到；treeland 会话的持久化值与新客户端初始值同样受损。第三方 GTK 应用仍跟随，是因为 dde-appearance 直接写 GTK 配置文件，不经过那条连接。`uninstall.sh` 同样不重启守护进程：它只删除文件，守护进程会在内存里保留旧描述，直到下次安装（安装脚本会 reload）或下次注销/重启——这没有危害，也不会让运行中的 DDE 组件连接失效。**如果旧版安装脚本已经把当前会话弄坏，重跑修复后的脚本并不能让它自愈**：reload 只复用现有连接，不会重建连接。注销重登（或重启）一次即可恢复；此后新的安装不会再破坏连接。

面板同时提供 GeoClue2 drop-in 配置 `/etc/geoclue/conf.d/50-deepin-widgettoolbar.conf`，把宿主的桌面文件 id `org.deepin.dde-shell` 加入 GeoClue Agent 白名单，并**刻意不写任何 app 段**（该段会显式预授权宿主，宿主刻意不授予）；`install.sh` 会随面板一起安装该文件。需要说明上游行为：GeoClue 只从 `/proc/<pid>/cgroup` 的 flatpak scope 解析调用方的 `xdg_id`，非 flatpak 进程（包括本宿主）一律被当作不受限的 *system app*，其 `AuthorizeApp` 回调根本不会发生——因此进程内 Agent 守的是 GeoClue 真正回调的 flatpak 路径，而不是宿主。宿主对小组件的边界是 DConfig 位置同意：用户未同意前，任何小组件都无法让宿主去查询 GeoClue。缺少 `geoclue-2.0` 或该文件时，Agent 注册/`AddAgent` 被拒、定位干净地失败、天气组件回退北京，添加小组件与面板其余功能不受影响。还有一项上游连带影响：GeoClue 2.7.2 按用户只保留一个 Agent；本宿主注册并占用该槽位后，其他 flatpak 应用的定位授权回调可能被路由到本 Agent 并遭拒绝——这是上游单 Agent 设计的可用性副作用，不是授权绕过，也不能据此声称本组件是应用沙箱。

面板设置（显隐、置顶、卡片透明模式、卡片名称、网络服务同意、调试日志）都是 DConfig 配置项，用户每次改动都会形成持久化的*用户覆盖*——**重装会沿用该覆盖**，这正是"卸载重装后卡片透明模式仍是开启"的来源。因此卸载脚本会**询问**是否清除这些覆盖，且只 reset 本插件自己的键（`visible`/`pinned`/`cardTransparent`/`showCardNames`/`networkConsentGranted`/`debugMode`），绝不触碰 dock 等其它 dde-shell 配置。重置必须在插件的配置描述文件仍存在时执行，故这个问题在最前面问、也在删除任何文件之前执行；小组件持久化数据的询问仍留在原有的清理步骤里。回答 `n` 则两者都保留；也可手动只重置某一项：`dde-dconfig reset -a org.deepin.dde.shell -r org.deepin.ds.widgettoolbar -k cardTransparent`。

位置授权这一对键（`locationConsentGranted` / `locationConsentPrompted`）刻意不并入上述可选项：`uninstall.sh` 只经 `dde-dconfig` 撤销**调用者当前用户**的两者（多用户机器请在每个桌面用户下各运行一次，或用 `dpkg`/`apt` 移除软件包以覆盖所有活跃图形会话）；软件包的 `prerm` 在 `remove`/`purge` 时才会于删除任何文件之前，为每个处于图形会话的用户分别撤销并复查。两者都会读回校验每一步重置，绝不假装授权已清除，因此即使保留面板设置与小组件数据，重装后也会重新询问位置授权；`upgrade` 则刻意保留已有授权。`uninstall.sh` 在无法验证撤销时打印失败步骤与手动重置命令并以非 0 退出；`prerm` 同样告警但仍以 0 退出以便 dpkg 完成卸载。

## 🖱️ 使用

1. 点击任务栏托盘区的小组件工具栏按钮，显示或隐藏面板。
2. 点击面板标题栏的图钉按钮，切换置顶/置底：
   - **置顶**：面板始终位于所有窗口之上，点击面板外空白处不会关闭。
   - **置底**：普通窗口可以覆盖面板。
3. 显隐与置顶状态在重启后保持。
4. 需要排查面板问题时，打开**设置 → 启用调试日志**。日志随即写入
   `~/.cache/logs/deepin-widget-toolbar/`，每次运行一个文件，文件名形如
   `yyyyMMdd_HHmmss.log`，每满 2500 行自动另起一个新的时间戳文件。关掉开关即
   完全停止写入；该目录属普通用户缓存，随时可删。注意 `~/.cache` 是按用户的，
   若面板曾在别的账号下运行，那份日志在对方的缓存目录里，不在这里。

## ⚠️ 已知限制

- **置底模式不再压缩工作区**：置底时面板不再向合成器声明 `exclusionZone`（X11 下对应 `_NET_WM_STRUT_PARTIAL`，Wayland 下影响其他 layer-shell 窗口的可用区域）。此前该声明会收缩工作区，使全屏/最大化窗口在屏幕边缘露出黑边；移除后全屏与最大化窗口恢复正常，置底仅保留"可被普通窗口覆盖"的 `LayerButtom` 语义。
- **桌面图标不会避让面板**：deepin 桌面图标（dde-desktop）的可用区域仅按 `屏幕几何 − dock 的 frontendWindowRect` 计算，不读取工作区/strut。因此置底时面板会盖住屏幕右侧一列图标，且无任何插件侧手段可改变该行为——若需要图标避让，必须修改 dde-file-manager 的 `ScreenQt::availableGeometry()`（本插件明确不包含此改动）。
- **天气的自动定位依赖 GeoClue2**：自动定位经系统 GeoClue2 与安装包提供的 `/etc/geoclue/conf.d/50-deepin-widgettoolbar.conf`；缺少任一者时定位失败、卡片显示北京（“北京（默认）”）。位置授权只用于自动定位——在组件设置里选城市是普通配置，不需要授权、不触碰 GeoClue。自动定位显示“当前位置 <位置>”，但这是尽力而为的标签而非反向地理编码：GeoClue 的 `Location.Description` 是可选属性且经常为空（WiFi/GeoIP 源通常只回坐标），也可能是 WiFi/基站回退 IP 定位时写入的机器标记（形如 `<fallback> fallback (from <source> data)`，如 `ipf fallback (from WiFi data)`，并非地名），或普通定位成功时直接写入的纯数据源标签（`WiFi`、`3GPP`、`3GPP + WiFi`、`GeoIP`、`GPS GGA`、`GPS RMC`、`GPS GGA+RMC`）；这些情况都按空描述处理，用内置地区库在 50 km 内找最近地区（完全离线，不调用任何需要 key 的反向地理编码服务），再不行显示格式化坐标（如“39.90°N, 116.41°E”），不会只剩空泛的“当前位置”，也不会显示标记或标签原文；IP 回退的坐标可能较粗（实测 `accuracy` 25000 米），不要暗示其精确；定位本身失败时仍按上文回退北京。关于安全边界：上游 GeoClue 把任何非 flatpak 进程都当作 *system app*、不对其调用 Agent 授权回调，所以进程内 Agent 并不构成对任意本地应用的沙箱；本宿主给出的保证更窄也更明确——用户未在 DConfig 中同意位置授权前，小组件无法通过 `Location` 拿到坐标，撤销同意会丢弃缓存与在途结果。

## ✅ 验证

- 面板出现在屏幕右侧，宽 380 px，带标题与置顶按钮。
- 任务栏按钮切换面板，其高亮跟随面板状态。
- 面板显示中调整任务栏的位置、尺寸或隐藏模式，面板的边距与高度即时跟随，无需隐藏再显示。
- 置顶时面板不被普通窗口覆盖；置底时可以被覆盖。
- 每张卡片下方居中显示名称，超宽处省略号收尾（悬停任何被截断的文字都会在鼠标附近浮出全文）；开启时各卡片宽度与关闭时完全相同（改由格高变高承担，只有单行卡片矮 4 像素），关闭后布局与之前逐像素一致；该开关没有单卡片版本，且重启后保留。
- 点击面板外空白处不会关闭面板。
- 右键小组件提供其 manifest 声明的尺寸与自定义动作；调整尺寸后位置持久化且与其它组件不重叠；"取消显示"删除该实例。
- 时钟与歌词的实例配置修改后立即生效，重启后保留。
- 系统监视器使用无持续动画的轻量进度条且不超出格子范围；2×2 固定单列，4×2/4×4 支持双列（默认启用），任何尺寸都可显示全部已启用指标，单列时自动压缩行距与行高；采样默认 5 秒，在后台线程执行且面板隐藏时停止；双列开关出现在 4×2/4×4 实例。
- 时钟与世界时间默认使用预加载时间：所有可见时钟实例共享宿主唯一秒级时间源，指针表盘只更新指针旋转而不再整盘重绘；关闭该设置后回退为各实例独立 Timer。
- 频谱面板跟随系统播放的音频（默认 sink 的 monitor 回环）跃动，仅实例可见时采集；跃动幅度（40%–200%）与频谱颜色可配置，缺省淡绿背景与主题色频谱，无音频时平滑呼吸待机；柱体居上三分之二，底部三分之一为渐隐镜像倒影（4×4 大尺寸为二分之一）。
- 世界时间新实例缺省为指针模式并预置四块表盘：当前时区 + 老四样（北京/东京/伦敦/纽约）之三；在设置中清空表盘后不再自动补回。
- 内置小组件首次使用即应用默认主题色；修改任意颜色或开启透明背景立即生效并重启保留，非法颜色值安全回退默认。
- 清空授权状态后添加天气：先弹位置授权、再弹网络提示；选“暂不”或按 Esc 仍会添加（以北京兜底），拒绝网络提示才取消添加；位置弹窗只在明确允许/拒绝后才不再重复（Esc 或点窗外关闭不记作已提示），同一次安装不重复打扰，卸载重装后重新询问。
- 天气三种规格与描述一致（2×2 仅当前天气；4×2 左栏当前天气、右栏近 3 日横排，3 列等宽、今日整列高亮；4×4 上为当前摘要、下为近 7 日横排，7 列等宽、今日整列高亮），面板可见时每 15 分钟自动刷新、右键“刷新”可强制取数，断网/HTTP/超时/解析失败均有分类提示与重试入口；无 GeoClue2 或未授权时显示北京。
- 设置中的“地区”打开 440 项地区库的正则搜索（非法正则就地提示），选中城市后无需任何定位授权即可显示该城市；地区缺失/非法回退北京。
- 重启后状态保持。

## 📁 目录结构

```
deepin-widget-toolbar/
├── CMakeLists.txt          # 顶层构建（panel + tray）
├── install.sh              # 一键安装（构建 + sudo 部署 + reload DConfig 配置项 + 重启 dde-shell）
├── uninstall.sh            # 一键卸载（先问面板设置/小组件数据是否清除，再删除 + 清理 + 重启 dde-shell）
├── build-deb.sh            # Debian 打包脚本（临时副本 dpkg-buildpackage → dist/）
├── LICENSE                 # GNU GPL v3 全文
├── debian/                 # Debian 打包配置（control/rules/postinst/postrm）
├── docs/                   # 文档
│   ├── README.md           # 英文
│   ├── README.zh-Hans.md   # 简体中文
│   ├── README.zh-Pre-Qin.md# 文言文（先秦文风）
│   ├── widget-api.md       # 小组件开放接口规范（v1.13）
│   └── system-monitor.md   # CPU/内存/磁盘/GPU/NPU 指标来源与公式
├── panel/                  # dde-shell DPanel 插件
│   ├── CMakeLists.txt      # 面板构建（Dde::Shell + 翻译 + 安装）
│   ├── widgettoolbarpanel.*# DPanel + D-Bus 服务（显隐/置顶/菜单动作）+ 小组件宿主
│   ├── windowguard.*       # X11 窗口层级/几何守护（无边框恢复 + 边距轮询）
│   ├── widgetmanager.*     # 小组件扫描 / installed.json / 网格槽位 / .dwpkg 导入（编排层）
│   ├── widgettypes.h       # 共享基础类型（WidgetInfo / WidgetInstance）
│   ├── widgetgrid.*        # 4 列网格纯算法（空闲槽 / 双向避让）
│   ├── widgetpackage.*     # .dwpkg 校验 / 安装 / 卸载
│   ├── widgetschema.*      # manifest 配置 schema 工具（QML 转换 / 默认值）
│   ├── widgetmodel.*       # 小组件列表模型（添加面板）
│   ├── location.*          # 宿主能力代理：GeoClue2 定位 + 授权门控（QML 单例）
│   ├── geoclueclient.*     # GeoClue2 D-Bus 客户端（GetClient / Location / Stop，异步单次取点）
│   ├── geoclueagent.*      # 进程内 GeoClue2 Agent（系统总线，flatpak 路径授权门；宿主边界为 DConfig）
│   ├── settingssearch.*    # 可搜索枚举列表的选项正则匹配（QML 单例）
│   ├── fileio.*            # 宿主能力代理：文件读写（QML 单例）
│   ├── network.*           # 宿主能力代理：仅 https 的 JSON 拉取与受限下载（QML 单例）
│   ├── systeminfo.*        # 宿主能力代理：CPU/内存/磁盘 IO/GPU/NPU（QML 单例）
│   ├── systeminfoworker.*  # 后台指标采样器（CPU/内存/磁盘编排）
│   ├── sysfsreader.*       # sysfs 指标读取工具 + 累积计数器
│   ├── nvmlhelper.*        # NVIDIA NVML 运行时加载器（GPU）
│   ├── gpuhelper.*         # GPU 利用率采样器（NVML/sysfs/Xe idle）
│   ├── npuhelper.*         # NPU 利用率采样器（sysfs）
│   ├── timezones.*         # 时区 D-Bus 代理（QML 单例）
│   ├── timezonedb.*        # 时区数据读取 + DST/缓存层
│   ├── mediaplayer.*       # MPRIS 播放器代理（D-Bus 会话 + 控制）
│   ├── mprisparsing.*      # MPRIS 元数据解析 + 封面来源白名单
│   ├── lyricssource.*      # 宿主能力代理：端闱乐部歌词（A/B 双缓冲，QML 单例）
│   ├── clocktime.*         # 宿主预加载时间源：按整秒对齐的唯一秒级广播（QML 单例）
│   ├── widgetresources.qrc # 内置小组件资源注册
│   ├── configs/            # DConfig 元数据 + GeoClue2 drop-in（geoclue/conf.d）
│   ├── translations/       # 面板翻译（23 种语言 .ts）
│   └── package/            # QML 界面
│       ├── metadata.json   # 面板插件元数据（dde-shell）
│       ├── main.qml        # 侧栏：4 列网格 + 拖放 + 滚动 + 右键菜单 + 互斥弹出面板
│       ├── AddWidgetPopup.qml  # 添加小组件弹出面板（PanelPopup 框架）
│       ├── SettingsDialog.qml  # 设置弹出面板（显示面板/置顶/卡片透明模式/调试模式）
│       ├── AboutPopup.qml  # 关于弹出面板（开发团队/仓库/官网链接）
│       ├── WidgetSettingsPopup.qml # schema 驱动的组件实例配置面板
│       ├── PopupHeader.qml  # 弹出面板共用标题栏
│       ├── PinButton.qml   # 置顶按钮
│       ├── icons/          # 置顶/取消置顶图钉图标
│       └── widgets/        # 内置小组件
│           ├── components/ # 共用组件：WidgetCard / ColorUtils / WidgetHostItem /
│           │               #   DockMarginHelper / SettingsRow / ColorPickerDialog /
│           │               #   ControlsBar / CoverArt / AnalogClock（含 dialslogic.js）
│           └── <widget>/   # 各小组件目录（main.qml + manifest.json）；如 weather/
│                           #   含 weatherdata.js / regions.json / icons/*.svg
└── tray/                   # dde-tray-loader 插件
    ├── CMakeLists.txt      # 托盘插件构建（Qt6 + DTK6 + 翻译 + 安装）
    ├── metadata.json       # 插件元数据（api 2.0.0）
    ├── widgettoolbartrayplugin.*  # PluginsItemInterfaceV2 + 右键菜单 + 控制中心插件区域入口
    ├── traybutton.*        # 任务栏按钮 + D-Bus 客户端
    ├── interfaces/         # vendored dde-tray-loader 2.0.38 头文件
    ├── translations/       # 托盘插件翻译（en/zh_CN .ts）
    └── icons/              # 图标资产
        ├── widget-toolbar.svg         # 白色版图标（深色主题）
        ├── widget-toolbar-dark.svg    # 黑色版图标（浅色主题）
        ├── widget-toolbar-icons.qrc   # QRC 注册（前缀 /widget-toolbar，避免与 DTK 符号冲突）
        └── dcc-widget-toolbar.dci     # 控制中心插件区域图标（DCI 容器，明暗双主题）
```

## 📜 许可证

本项目采用 [GNU 通用公共许可证 v3.0](../LICENSE)（或更高版本）。

`tray/interfaces/` 下的接口头文件来自 [dde-tray-loader](https://github.com/linuxdeepin/dde-tray-loader)，采用 LGPL-3.0-or-later 许可（见文件头）。

天气数据来自 [Open-Meteo.com](https://open-meteo.com/)，采用 CC BY 4.0。随包地区库（`panel/package/widgets/weather/regions.json`）的数据来自 GeoNames（CC BY 4.0）、Open-Meteo Geocoding（CC BY 4.0）与 Administrative-divisions-of-China（MIT）；具体来源与许可记录在该文件的 `metadata` 块，并同样记录在组件的 `manifest.json` 描述里。