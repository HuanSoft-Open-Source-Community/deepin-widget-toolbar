<div align="center">

# 🧩 深之度小组件欄（deepin-widget-toolbar）

![License: GPLv3](https://img.shields.io/badge/License-GPLv3-blue.svg)
![Platform: Linux](https://img.shields.io/badge/Platform-Linux-green.svg)
![Qt 6](https://img.shields.io/badge/Qt-6.8+-green.svg)
![DTK 6](https://img.shields.io/badge/DTK-6.0+-orange.svg)
![dde-shell](https://img.shields.io/badge/dde--shell-2.0+-blue.svg)
[![deepin Skills](https://img.shields.io/badge/deepin--Skills-Open--Source-blue.svg)](https://github.com/linuxdeepin/deepin-skills)

deepin 桌面之側欄也，仿 Vista 之制，依 dde-shell 插件之體。

</div>

🌐 **諸文**: [English](README.md) | [簡體中文](README.zh-Hans.md) | [文言](README.zh-Pre-Qin.md)

## 序

此器者，小组件欄也。居屏之右，廣三百八十素，與通知中心同寬。欄首有題，其右有圖釘之鈕，可按而置頂置底：置頂則恆居萬窗之上，置底則凡窗皆可覆之。任務欄復有鈕焉，按之則欄顯，再按之則欄隱，此外無他途可闔。故雖點欄外之空處，欄終不閉。顯隱之態與置頂之態，皆記之於 DConfig，重啟而復焉。屏之多者，欄隨任務欄所居之屏而徙。

## 能

- **側欄**：常居屏右，廣三百八十素，與通知中心同寬
- **網格**：四列之格，縱向無窮可滾（DDE 樣式滾條，閒則自隱）；組件以 `cols × rows` 占格
- **拖放與整理**：長按可移組件至任意格（含非首列）；位既存，不強行補位；拖曳時所占者實時避讓，或上或下、數件聯動而動畫，所曳之卡留虛影於其故處，隨所擬落處逐格而移，以彈性之動隨之，未釋手而落處已明，移開或止則復位；上浮之影當即現於指下，無飛入之狀；左下"整理"之鈕，按左上優先壓實
- **加添**：下方"添加"之鈕，彈出面板（毛玻璃、系統圓角、圓叉而闔、無題無欄），列內置與已加者，可入 `.dwpkg`（tar.xz）之包，可卸第三方之件；凡卡自陳 `requiresNetwork`（需網絡之能）者，初加必先出"網絡服務之用"之告，諾而後加；諾則記於 DConfig，一諾而已，重啟不改
- **右鍵**：組件之上右鍵，可改尺寸（`1×1` / `2×2` / `4×1` / `4×2` / `4×4`）、行其 manifest 所自設之動、開其例之設、去其顯示
- **內置**：時鐘（數字/指針）、曆、系統之監（凡尺寸皆可擇 CPU/內存/磁盤/GPU/NPU 之顯，可示所啟之全部；二乘二單列，四乘二與四乘四默雙列；刷新可擇一秒、二秒、五秒而默五秒；後台按需采樣；進度條輕而無動畫）、便箋（每例各存其文；有待辦之式：行首置圓點，點之則空心實心相易，既成之行色淡而加劃；文多可滾，頁長隨行數而增；別有自換行之闕（默啟），長行者於卡之寬內自轉，續行不復出點；闕之則現橫滾之條，縱橫皆可滾；數據以 XML 存之，舊 .txt 首啟自遷，留為備份）、世界之時（尺寸有五：一乘一、二乘二、四乘一、四乘二、四乘四；數字或隨尺寸而變之指針表盤網格，四乘一之長條一行四盤，數字之式隱題而列四格，時居上、名居下；時區與地區之名隨控制中心時間之設）、頻譜之面（隨系統所播之音而躍，幅與色可設，默淡綠之底、主題之色；柱居上三分之二，下三分之一為淡影之鏡，四乘四則半）、可擇字體顏色之端闈樂部歌詞（有逐字之數，則活性之句逐字而明——已唱者色盛，未唱者色微；無之則通句一色），及播放之控（MPRIS 之曲、封，前曲/播停/後曲，進度之條（中/大之卡具已/總之時），播放器允之則可點其條而 seek，可自動或鎖定播放器；二乘二之小卡亦具曲名、樂者），又添應用捷啟之卡：方寸一格各載一軟，尺寸有小中長寬大五等，長者四乘一，新制也，默以置之；所載隨格之容，多至十六，未盈則末加號以續；新卡首啟，默載瀏覽、終端、文本、郵四軟，悉依 XDG 與控制中心之默；逐格之軟，於三級之冊擇之，冊列圖與名，點選而高亮，下置確認、取消；標籤之隱顯、字色、格底、卡色皆可設，更有沉浸之式，啟之則標籤與格底俱隱，唯存卡色之設；其目錄、默軟、圖標之源，皆與 dde-shell 同），復添相框之卡：取圖之途有五——Bing 每日、Bing 隨機、Bing 往日、自設之網址（https）、本地之圖；框之式、色、廣皆可設，廣與式相制：廣減至零則式鎖為無框，式改為無框亦廣俱歸零；廣升則式復如舊，無可復者歸實線之默；鎖而改式，廣反其前值，無記則反於四；更有間隔、點畫之長二滑桿（`dashGap` 默四，`dashLen` 默零，皆自零至二十四），疏密長短皆得自適：間隔者，虛線諸式之基縫也，各式復加其固有之差，故疏密之序不失，歸零則點畫相連；點畫之長者，乃於段長隨廣伸縮之基線之上，為每一點、每一畫更益之長也；循其默（四、零），則無問廣之大小，其畫與純以廣自動縮放者逐像素而無異；唯虛線、點線、點畫相間、長虛線、密點五式與焉，實線、雙線、無框不預也；右鍵"刷新"，則強制復取其圖。時鐘與世界之時並預載時刻（默啟）：諸表共享宿主一己之秒鐘，表盤靜者先繪，指針以 GPU 旋之，多盤並動而不滯。凡內置組件皆可逐色而設（其默色隨明暗之主題，自選者恆先），並有透明背景之闕（默閉），色不合法則退默
- **開宗**：manifest（`sizes` + `settings` + `actions` + `requiresNetwork`）+ 例之上下文（`dataDir`/`instanceId`/`widgetConfig`）+ 宿主之能（`FileIO`/`Network`/`SystemInfo`/`Lyrics`/`ClockTime`/`MediaPlayers`/`MediaPlayer`/`AudioVisualizer`/`DesktopApps`），詳見 [widget-api.md](widget-api.md)
- **欄設**：右鍵"設置"或托盤之單，彈出設置之面，有顯欄、置頂、卡片透明之式、卡片名稱之顯、調試之誌五闕：卡片透明之式啟，則凡卡片皆為半透之底（默閉），與各組件自設之透明闕不相涉；調試一闕（默閉），乃欄得寫誌於盤之唯一門閈也
- **卡名**：凡卡片之下，居中其名（亦隨方言），單行，廣不逾卡，溢出者以 `…` 終之；滑鼠止於見截之文（彈窗、卡片中諸省文皆然），則全文現於指側之泡，未截者不顯；**唯全局一闕**，故意不設一卡一隱顯也；啟則易格為略高之長方（格高 = 格廣 + 名條之高 − 四），不以橫向蹙卡，故凡卡之廣與未啟時全同、左右仍齊於列（單行者唯低四素，多行者隨格高而高）（默啟）
- **置頂/置底**：欄首 DTK 圖釘之鈕，置頂則恆居萬窗上（`LayerOverlay`），置底則凡窗可覆（`LayerButtom`）
- **避多任務之觀**：多任務視圖既啟（kwin 概覽也）——或由任務欄之鈕，或 Meta+S 之捷，或觸板之勢——欄暫隱以避，置頂置底皆然；視圖既闔，欄自歸，不勞再喚。顯隱之存與托盤之明，悉如故不改
- **避諸面板**：他面板之實與右欄相疊者既出——通知之浮、通知之中心、控制中心、電源注销之框、剪貼板之面、啟臺之屏，及托盤快捷之卡與舒展之小卡（欄自有之十三乘十三停駐之窗不與焉）——欄亦暫隱以避，俾其闔而移開即歸；與避多任務之觀同其術，并斂其浮窗。小卡之舒展不與欄相犯者，不復誤隱。唯 X11 行之：辨諸窗口 WM_NAME、WM_CLASS 之名，又校其坐位方圓之形；至若右欄之位，則**直讀其自有之 X 窗（以像素計）**，故欄雖隱而其斷猶精。避之時，每二息必以窗樹之實復校之，托盤之鈕於顯之前亦先校——**凡令之未達者，終不復使欄永隱**；窗之實去（拆像、毀窗），避即解之；若夫名之偶空、形之暫細、欄位之偶不可知，此一見之惑也，必兩察相符而後解欄；至若案卷之窗偶遺於巡樹（实测 dde 弹出者毁而復興、易號輪換，X11 之窗又為窗管屢遷），則按其窗之活性直察之——尚可見則避猶故，唯既毁與不可見（先祖既隱者在焉）方解之，**終不以一時未見為既亡之據**——**欄既避矣，不復數息自撤**。啟閉、候解、滯案之清，皆誌之以警（`panelavoid:` 之前綴）——info 之級，dde-shell 例不顯故也
- **任務欄鈕**：dde-dock 托盤插件，按之顯隱——此為顯隱唯一之途，失焦不自閉
- **存**：`visible`、`pinned`、卡片透明之式、`showCardNames` 與 `debugMode` 皆記於 DConfig，重啟而復；組件之單存於 `~/.local/share/org.deepin.ds.widgettoolbar/installed.json`，每例之設另存於其數據之目
- **調試之誌**：啟調試一闕，則欄以時戳之篇寫誌於 `~/.cache/logs/deepin-widget-toolbar/`，凡欄之顯隱置頂、兩道避讓、多任務之訊、組件之掃與增刪、及諸誤諸降之路，無不畢載；一篇滿二千五百行，輒別起新時戳之篇。默閉，閉則一字不書——對賬之心跳，其發甚數，故意不誌，唯真躍變與故障乃得焉
- **諸文**：QML 皆用 `qsTr`，廿三種語言之 `.ts`（簡體已譯）
- **多屏**：欄隨任務欄所在之屏

## 架

二插件以會話總線 D-Bus 相通信：

```mermaid
flowchart LR
    subgraph Shell["dde-shell 之程"]
        Panel["org.deepin.ds.widgettoolbar<br/>DPanel 側欄（380 px）<br/>題首 + DTK 圖釘<br/>LayerOverlay / LayerButtom<br/>DConfig 存之"]
    end
    subgraph Tray["trayplugin-loader 之程"]
        Button["libwidget-toolbar.so<br/>任務欄托盤觸發鈕<br/>按而切顯隱<br/>同步高亮之態"]
    end
    Panel <-->|"D-Bus · org.deepin.dde.widgettoolbar"| Button
```

- **欄**（`panel/`）：dde-shell `DPanel` 插件（`org.deepin.ds.widgettoolbar`），登 D-Bus 之務 `org.deepin.dde.widgettoolbar`，具 `toggle()` / `show()` / `hide()` 之法及 `visible` / `pinned` 之性。
- **托盤鈕**（`tray/`）：dde-tray-loader 插件（`PluginsItemInterfaceV2`，`Type_Tray`），為 D-Bus 之客，切欄顯隱而應其態。

## 需

- deepin / UOS v25，dde-shell 2.0.52+（運行時）
- Qt 6.8+ 與 DTK 6 開發之包
- `libdde-shell-dev`（2.0.52）
- dde-tray-loader 2.0.38（運行時，托盤插件所須）

## 構

先備上之所須，然後：

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

> ⚡ **省**：構於本機者，宜加開關 `-DCMAKE_BUILD_TYPE=Release`（官製 deb 本已 Release；不加之，則以 -O0 編譯，力遂大減）。欄於無事之際，力極省：頻譜之析，在別一工役；無頻譜之具可見，則役休眠於條件變量，CPU 幾於零。析法以一百二十八點基二 FFT，twiddle 預算，代樸素 DFT。頻譜之具，無聲時呼吸之動，自三十幀降至十二幀；聲起立復三十幀。欄隱，則具之樹盡卸，以還 QML 與紋理之憶；欄現，則異時重建。

## 裝

```bash
./install.sh               # 一鍵安裝：自動構築、請權而部署、令新設之項即效、重啟 dde-shell
./uninstall.sh             # 一鍵卸載：先問欄之設與組件之數據當清否（y/N），乃刪插件與殘穢、重啟 dde-shell
```

`./install.sh` 又令**新加之 DConfig 項即效**：`dde-dconfig-daemon` 唯於啟時解析配置描述之文，故就地升之之後，新加之鍵於彼為"未有"——讀尚可賴插件內之兜底（此正新能升級即見之由），然**寫則見拒**，用戶撥新闕之擇將於下次重啟悄然失之。是以描述之文有變、或察本插件有項未識，安裝之文即重啟其守（亞秒之事），並逐項復查。

欄之設（顯隱、置頂、卡片透明之式、卡名之顯、調試之誌）皆 DConfig 之項，人之所改則為*用戶之覆*而存焉，**重裝必襲其覆**——此正"卸而復裝，透明之式猶啟"之所由也。故卸載之文**問**汝是否清除此覆，且唯重置本插件之鍵（`visible`/`pinned`/`cardTransparent`/`showCardNames`/`debugMode`），必不犯 dock 等 dde-shell 之他設。重置必在插件之配置描述猶存之時，故此問居首、其行亦先於諸刪；組件持久數據之問仍留於舊步。答 `n` 則二者皆存；亦可獨重置一項：`dde-dconfig reset -a org.deepin.dde.shell -r org.deepin.ds.widgettoolbar -k cardTransparent`。

## 用

1. 點任務欄托盤區之鈕，欄或顯或隱。
2. 點欄首之圖釘，欄或置頂或置底：
   - **置頂**：恆居萬窗之上，點欄外之空處亦不閉。
   - **置底**：凡窗皆可覆之。
3. 顯隱與置頂之態，重啟不失。
4. 欄有故障欲窮究之，則啟**設置 → 調試之誌**。誌卽寫於
   `~/.cache/logs/deepin-widget-toolbar/`，一行一篇，名若
   `yyyyMMdd_HHmmss.log`，滿二千五百行輒別起新篇。閉此闕則書之立止；其目乃用戶
   之棄蓄，隨時可刪。然 `~/.cache` 各用戶自為，若欄嘗行於他帳，其誌在他帳之蓄目，不在此也。

## 限

- **置底不復縮工作區**：置底時欄不再向合成器稱 `exclusionZone`（X11 則為 `_NET_WM_STRUT_PARTIAL`，Wayland 則狹他人 layer-shell 窗之域）。昔者工作區為縮，全屏/最大化之窗緣露黑邊；今去之，則復其常，置底唯存"可為凡窗所覆"之義。
- **桌面圖標不避欄**：dde-desktop 之可用域唯以「屏幾何 − dock 之 frontendWindowRect」計，不讀工作區/strut。故置底時欄覆屏右一列之圖標，插件側無術可改——欲使避讓，必改 dde-file-manager 之 `ScreenQt::availableGeometry()`（本插件明言不為此變）。

## 驗

- 欄現於屏右，廣三百八十素，有題與圖釘。
- 任務欄之鈕切欄顯隱，其高亮隨欄之態。
- 欄既見，調任務欄之位、之廣、隱顯之式，欄之邊距高下即時從之，不勞再隱再顯。
- 置頂則凡窗不覆；置底則可覆。
- 凡卡之下居中見名，逾廣則省略（滑鼠止於見截之文，全文現於指側之泡）；啟之則凡卡之廣與未啟時全同（改以格高增之，唯單行者低四素），閉之則布局與舊一一像素無異；此闕無一卡之別，重啟不失。
- 點欄外之空處不閉。
- 時鐘與歌詞之例設，改之即效，重啟不失。
- 重啟而態存。
- 右鍵組件，現其 manifest 所允之尺寸與自設之動；改之則存而不失，他件避讓不疊；"取消顯示"則去其例。
- 系統之監，進度條輕而無動畫，不溢其格；二乘二單列，四乘二與四乘四默雙列，凡尺寸皆可示所啟之全部，單列者自動斂其行距行高；采樣默五秒，行於後台，欄隱則止；雙列之設見於四乘二與四乘四。
- 時鐘與世界之時默用預載時刻：凡可見之時鐘共宿主一己之秒鐘，指針唯轉不重繪；關其設則退為各例自定時。
- 頻譜之面隨系統所播之音而躍（默 sink 之監聽回環），唯例見時方采；幅（四成至二倍）與色可設，默淡綠之底、主題之色；無聲則徐呼吸以待。
- 世界之時，新例默指針之式而預置四盤：本時區一，老四樣（北京/東京/倫敦/紐約）之三；設中盡去其盤，則不復補。
- 內置組件初用即施默色，而默色隨明暗之主題；改色或啟透明背景，立效而重啟不失，非法之色退默無害。
- 色項另藏流光虹彩之戲：於取色之窗三秒內按上上下下左右左右BA，先觀預覽，諾而後書——其部沿卡橫陳虹彩，廣約五分之三圈，隨相徐流；日曆之格、頻譜之柱、監控之行、啟動之元，各依其位鋪陳，歌詞鐘字曲目之屬，則字內自呈段虹；一卡同時唯許一處流光（世界時鐘每盤四子色亦同），他處連招不應、提交見拒而存本色；配置手改而多處者，渲染唯認其先，啟設置面板則自動斂而落盤；透明之下，隱底與主題自適之色不與流光焉。

## 目

```
deepin-widget-toolbar/
├── CMakeLists.txt          # 頂層構建（panel 與 tray）
├── install.sh              # 一鍵安裝之文（構築+部署+刷新 DConfig 之項+重啟）
├── uninstall.sh            # 一鍵卸載之文（先問欄之設與組件之數據當清否，乃刪除、清理、重啟）
├── build-deb.sh            # Debian 打包之文（臨副本 dpkg-buildpackage → dist/）
├── LICENSE                 # GNU GPL v3 全文
├── debian/                 # Debian 打包之設（control/rules/postinst/postrm）
├── docs/                   # 文檔
│   ├── README.md           # 英文
│   ├── README.zh-Hans.md   # 簡體中文
│   ├── README.zh-Pre-Qin.md# 文言（先秦文風）
│   ├── widget-api.md       # 小組件開放接口之範（v1.12）
│   └── system-monitor.md   # CPU/內存/磁盤/GPU/NPU 之源與算法
├── panel/                  # dde-shell DPanel 插件
│   ├── CMakeLists.txt      # 欄之構建（Dde::Shell + 翻譯 + 安裝）
│   ├── widgettoolbarpanel.*# DPanel + D-Bus 之務（顯隱/置頂/菜單之動）+ 組件之宿主
│   ├── windowguard.*       # X11 窗之層級/幾何之護（無框之復 + 邊距輪詢）
│   ├── widgetmanager.*     # 組件之掃 / installed.json / 網格槽 / .dwpkg 之入（編排之層）
│   ├── widgettypes.h       # 共基之型（WidgetInfo / WidgetInstance）
│   ├── widgetgrid.*        # 四列網格之純算（空槽 / 雙向避讓）
│   ├── widgetpackage.*     # .dwpkg 之驗 / 裝 / 卸
│   ├── widgetschema.*      # manifest 配置 schema 之具（QML 之轉 / 默值）
│   ├── widgetmodel.*       # 組件清單之模（添加面板）
│   ├── fileio.*            # 宿主之能：文之讀寫（QML 單例）
│   ├── network.*           # 宿主之能：唯 https 之 JSON 取與受限之下載（QML 單例）
│   ├── systeminfo.*        # 宿主之能：CPU/內存/磁盤 IO/GPU/NPU（QML 單例）
│   ├── systeminfoworker.*  # 後台指標之采（CPU/內存/磁盤編排）
│   ├── sysfsreader.*       # sysfs 指標讀取之具 + 累積計數
│   ├── nvmlhelper.*        # NVIDIA NVML 運行時載入（GPU）
│   ├── gpuhelper.*         # GPU 用率之采（NVML/sysfs/Xe idle）
│   ├── npuhelper.*         # NPU 用率之采（sysfs）
│   ├── timezones.*         # 時區 D-Bus 之代（QML 單例）
│   ├── timezonedb.*        # 時區數據之讀 + DST/緩存之層
│   ├── mediaplayer.*       # MPRIS 播放之代（D-Bus 會話 + 控制）
│   ├── mprisparsing.*      # MPRIS 元數據之析 + 封面來源白名單
│   ├── lyricssource.*      # 宿主之能：端闈樂部歌詞（A/B 雙緩，QML 單例）
│   ├── clocktime.*         # 宿主預載時源：按整秒而齊之唯一秒鐘（QML 單例）
│   ├── widgetresources.qrc # 內置組件資源之註
│   ├── configs/            # DConfig 元數據
│   ├── translations/       # 欄之翻譯（廿三語 .ts）
│   └── package/            # QML 之面
│       ├── metadata.json   # 欄插件元數據（dde-shell）
│       ├── main.qml        # 側欄：四列網格 + 拖放 + 滾動 + 右鍵菜單 + 互斥彈出
│       ├── AddWidgetPopup.qml  # 添加組件彈出之面（PanelPopup 之體）
│       ├── SettingsDialog.qml  # 設置彈出之面（顯欄/置頂/卡片透明之式/調試之闕）
│       ├── AboutPopup.qml  # 關於彈出之面（團隊/倉庫/官網之鏈）
│       ├── WidgetSettingsPopup.qml # 依 manifest schema 而生成之例設面板
│       ├── PopupHeader.qml  # 面板共用之題欄
│       ├── PinButton.qml   # 置頂之鈕
│       ├── icons/          # 置頂/置底圖釘之圖
│       └── widgets/        # 內置組件
│           ├── components/ # 共用之件：WidgetCard / ColorUtils / WidgetHostItem /
│           │               #   DockMarginHelper / SettingsRow / ColorPickerDialog /
│           │               #   ControlsBar / CoverArt / AnalogClock（含 dialslogic.js）
│           └── <widget>/   # 各組件之目（main.qml + manifest.json）
└── tray/                   # dde-tray-loader 插件
    ├── CMakeLists.txt      # 托盤插件構建（Qt6 + DTK6 + 翻譯 + 安裝）
    ├── metadata.json       # 插件元數據（api 2.0.0）
    ├── widgettoolbartrayplugin.*  # PluginsItemInterfaceV2 + 右鍵菜單 + 控制中心插件區之門
    ├── traybutton.*        # 任務欄鈕 + D-Bus 之客
    ├── interfaces/         # vendored dde-tray-loader 2.0.38 頭文件
    ├── translations/       # 托盤插件翻譯（en/zh_CN .ts）
    └── icons/              # 圖之資產
        ├── widget-toolbar.svg         # 白圖（暗主題）
        ├── widget-toolbar-dark.svg    # 黑圖（明主題）
        ├── widget-toolbar-icons.qrc   # QRC 之註（前綴 /widget-toolbar，避 DTK 符號之爭）
        └── dcc-widget-toolbar.dci     # 控制中心插件區之圖（DCI 之器，明暗雙題）
```

## 文

斯文有三：英文為正，簡體為輔，此文以先秦文言述之，三文互為援引，所載並同，覽者擇其宜焉。

## 律

此器行 GNU GPL v3.0 之律，全文見 [LICENSE](../LICENSE)。`tray/interfaces/` 之頭文件出自 [dde-tray-loader](https://github.com/linuxdeepin/dde-tray-loader)，行 LGPL-3.0-or-later 之律，詳見文件之首。