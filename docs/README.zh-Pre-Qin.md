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

## 能

- **側欄**：常居屏緣；居左右則廣三百八十素，與通知中心同寬；居上下則橫亙全屏
- **網格**：其向隨欄之位。居左右為四列之格，縱向無窮可滾；居上下為四行，自左而右按列而實，可橫向而滾。二向皆以 `cols × rows` 占格，卡片之素與其下之名不易
- **位**：唯一位設——**自動 / 上 / 下 / 左 / 右**。上下則為橫向四行，左右仍為縱向。**自動**隨 dde-shell 任務欄之位（先取任務欄 DConfig，任務欄 applet 為後備），欄移或重啟則復解析；值非法或闕如，則歸於**右**。默為**右**（舊制縱欄），**自動**須自擇之
- **拖放與整理**：長按可移組件至任意格，其位恒存，不強補位；拖時他件實時避讓，並示落點之預覽；左下"整理"之鈕，悉歸於左上
- **加添**：下方"添加"之鈕，列內置與已裝之件，可入 `.dwpkg`（tar.xz）之包，可卸第三方之器；初加需網絡或定位之能者，先請其諾，後不復問。定位之諾，唯關自動之定位；於設中自擇城邑，不需諾也
- **右鍵**：右鍵組件，可改其尺寸、行其動作、開其設、去其顯示
- **內置**：時鐘（數字/指針）、曆、系統之監（CPU/內存/磁盤/GPU/NPU）、便箋（可選待辦之式）、世界之時、頻譜之面、端闈樂部歌詞、播放之控、應用捷啟，並相框與天氣。各件之制，自一乘一至四乘四不等。天氣隨尺寸示當下之候與三日、七日之報，取數於 Open-Meteo，不須符信；僅可見時每十五分自新；可於內置區庫索城而擇之
- **組件之式**：系統之監有「圖表樣式」，其式凡八：**條形進度條**（默）、**分段方塊**、**環形儀表**、**半環儀表**、**LED 點陣**、**刻度標尺**、**液面填充**、**折線趨勢圖**；頻譜面板有「頻譜樣式」：**柱狀**（默）、**波形**、**點陣**、**鏡像**、**環形**、**山脊**、**星火**。皆組件之設，逐件而擇，其擇隨件而存；值未知或闕如，則歸其默（**條形進度條** / **柱狀**）。惟折線趨勢圖，須卡與欄俱現、且有指標，方依刷新之間隔取樣；每指標留最近三十二樣，先以 EMA（α=0.35）平滑，復以 PCHIP 單調重採樣，於固定 0..1 之軸繪趨勢（軌道、半透之面、最新之點）；餘式不啟取樣之計時器
- **開宗**：manifest 載尺寸、設、動與所需之能；組件得例之上下文，可調宿主之能代理；詳見 [widget-api.md](widget-api.md)
- **欄設**：顯欄、置頂、卡片透明、卡名之顯、通透、調試之誌
- **卡名**：每卡之下，居中其名（隨方言），過長則以 `…` 終之，懸之則全文現；唯一全局之闕，默啟
- **置頂/置底**：欄首圖釘之鈕，切「恆居萬窗之上」與「可為凡窗所覆」
- **通透**：**設置 → 通透模式** 有三：**關閉**（默，如舊）、**自動**、**始終**。通透則隱欄之飾——縱為題欄與「整理/添加」之鈕行，橫為左右之軌——卡片因而廣其域。**自動**者，指針離屏緣之帶（縱為上下、橫為左右）八百毫秒則隱；指針重返其帶則立現；左上角半透明 **`<`** 之鈕，暫出通透：飾復現，指針居其帶則持展，離帶八百毫秒而復隱（懸停之察若失，猶持展三秒而後復計其離）。拖拽或二級之窗、菜單既開，則不切換。**始終**者長隱，不示其鈕，欲復須於設中改之。自動以彈性為過渡，餘則瞬切；值非法或闕如，歸**關閉**
- **避讓**：多任務之觀既啟，或他 DDE 之面（通知中心、控制中心、啟臺之屬）與側欄相疊，則欄暫隱，事闔乃復；疊合之辨，唯 X11 行之
- **任務欄鈕**：托盤之鈕司欄顯隱，為唯一之途，失焦不自闔
- **存**：欄之設記於 DConfig，重啟而復；組件之單存於 `~/.local/share/org.deepin.ds.widgettoolbar/installed.json`。每單於二向各存其位（schema v2），易向不失組件；舊版仍可讀頂層縱向之坐標，以得其降格之局
- **調試之誌**：啟調試，則誌寫於 `~/.cache/logs/deepin-widget-toolbar/`（每行一編，滿二千五百篇則更其篇）；默閉，其目尋常緩存，隨時可刪
- **諸文**：廿三種譯文，未譯者仍用英文原辭
- **多屏**：欄隨任務欄所在之屏

## 架

二插件以會話總線 D-Bus 相通信：

```mermaid
flowchart LR
    subgraph Shell["dde-shell 之程"]
        Panel["org.deepin.ds.widgettoolbar<br/>DPanel 側欄（380 px）<br/>DConfig 存之"]
    end
    subgraph Tray["trayplugin-loader 之程"]
        Button["libwidget-toolbar.so<br/>任務欄托盤觸發鈕<br/>按而切顯隱"]
    end
    Panel <-->|"D-Bus · org.deepin.dde.widgettoolbar"| Button
```

- **欄**（`panel/`）：dde-shell `DPanel` 插件（`org.deepin.ds.widgettoolbar`），登 D-Bus 之務 `org.deepin.dde.widgettoolbar`，具 `toggle()` / `show()` / `hide()` 之法及 `visible` / `pinned` 之性
- **托盤鈕**（`tray/`）：dde-tray-loader 插件（`PluginsItemInterfaceV2`，`Type_Tray`），為 D-Bus 之客，切欄顯隱而應其態

## 需

- deepin / UOS v25，dde-shell 2.0.52+（運行時）
- Qt 6.8+ 與 DTK 6 開發之包
- `libdde-shell-dev`（2.0.52）
- dde-tray-loader 2.0.38（運行時，托盤插件所須）
- `geoclue-2.0`（運行時，天氣自動定位所須；無之則退京師）

## 構

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

> 本機構築宜加 `-DCMAKE_BUILD_TYPE=Release`；官製 deb 本已以 Release 為之。

## 裝

```bash
./install.sh               # 一鍵安裝：構築、部署、reload DConfig 之項、重啟 dde-shell
./uninstall.sh             # 一鍵卸載（當戶）：撤位置之諾、問設與數據、刪文、重啟 dde-shell
```

`install.sh` 以 `org.desktopspec.ConfigManager.reload` 重繹 DConfig 之描述，使新加之項立即可寫。其**不**重啟 `dde-dconfig-daemon`者，蓋重啟則已行 DDE 元件（尤 dde-appearance）所持之連屬廢，而自動明暗之易壞。若舊本之安裝文已壞當戶之會，重裝不能救，須銷戶重登一次。`uninstall.sh` 亦不重啟其守。

面板安置 GeoClue2 drop-in（`/etc/geoclue/conf.d/50-deepin-widgettoolbar.conf`），列宿主桌面文件之 id 於白名單，不設 app 段；宿主之界，在 DConfig 位置之諾。無 `geoclue-2.0` 或此文，則定位善敗，天氣退京師。

欄之設為 DConfig 之覆，常裝必襲。`uninstall.sh` 問是否重置本插件之鍵；位置之諾則恒為行者撤之（眾戶共機者，須各戶各行一次，或去其包以覆諸圖形會話），重裝復問。可手重置一項：

```bash
dde-dconfig reset -a org.deepin.dde.shell -r org.deepin.ds.widgettoolbar -k cardTransparent
```

## 用

1. 點任務欄托盤區之鈕，欄或顯或隱
2. 點欄首之圖釘，切置頂（恆居萬窗之上）/置底（可為凡窗所覆），重啟不失
3. 拖卡片以移其位，用"整理"之鈕悉歸左上（縱）或最左之列（橫）。橫向則題與圖釘豎列於左，整理與加添豎列於右，不奪網格四行
4. 右鍵卡片開組件之單，右鍵欄之空處開欄之設；**設置 → 位**可擇自動/上/下/左/右
5. **設置 → 通透模式** 可擇關閉/自動/始終：自動者，指針移至上下（縱）或左右之軌（橫）則飾復，或按左上「<」之鈕暫出通透。組件之式在其自身之設：系統之監有**圖表樣式**，頻譜面板有**頻譜樣式**
6. 欲窮究其弊，則啟 **設置 → 調試之誌**，誌寫於 `~/.cache/logs/deepin-widget-toolbar/`，每行一編；閉闕則書立止

## 限

- **置底不復縮工作區**：置底不稱 exclusion zone，全屏與最大化之窗不復留黑邊於屏緣
- **桌面圖標不避欄**：dde-desktop 唯以屏幾何減 dock 計其域，置底時欄或覆最右一列之標；欲改之，必動 dde-file-manager，非本插件之事
- **逾四行之第三方組件**：橫向難容嚴格四行，故隱之，設中示其數；歸左右則復見，實例與數據俱不失
- **天氣自定位乃勉力之舉**：「當前之位」非反求地名也；GeoClue 或無地名、或唯源標，則退以內置區庫五十里內最近之地，或示坐標；IP 之定位或粗。自定位須 GeoClue2 與其諾，否則示京師；自擇城邑則不需二者

## 驗

- 欄現於屏右，廣三百八十素，有題與圖釘；任務欄之鈕切其顯隱而應其態
- 卡片四列，拖至任意格而位存，"整理"悉歸左上
- 位設為上下，則欄為橫亙全屏之條：嚴格四行、自左而右而實，題與圖釘在左、整理與加添在右；歸左右則復縱向之局，不疊不失
- 通透設「自動」，指針離緣八百毫秒則飾隱，歸帶或按「<」之鈕則復；「始終」長隱而無鈕；「關閉」如舊
- 系統之監八式、頻譜七式皆繪（折線趨勢圖唯可見時取樣，依刷新之間隔漸積其史），所擇存於重啟
- 右鍵現各件所允之尺寸與動作；設立即生效，重啟不失
- 置頂則萬窗不覆；多任務之觀與 DDE 面相疊時（X11）欄隱
- 點欄外不闔；卡名居下，省文懸之則全文現
- 天氣三規如述，可見則自新，無定位則示京師，自擇城邑不需授權
- 重啟而態存

## 目

```
deepin-widget-toolbar/
├── CMakeLists.txt          # 頂層構建（panel 與 tray）
├── install.sh              # 一鍵安裝（構築+部署+reload DConfig+重啟 dde-shell）
├── uninstall.sh            # 一鍵卸載（設/數據之問+刪除+重啟 dde-shell）
├── build-deb.sh            # Debian 打包之文（臨副本 dpkg-buildpackage → dist/）
├── LICENSE                 # GNU GPL v3 全文
├── debian/                 # Debian 打包之設
├── docs/                   # 文檔
│   ├── README.md           # 英文
│   ├── README.zh-Hans.md   # 簡體中文
│   ├── README.zh-Pre-Qin.md# 文言（先秦文風）
│   ├── widget-api.md       # 小組件開放接口之範
│   └── system-monitor.md   # 指標之源與算法
├── panel/                  # dde-shell DPanel 插件（網格、拖放、組件宿主、能代理、QML 件）
├── tray/                   # dde-tray-loader 插件（任務欄鈕、D-Bus 之客）
└── panel/package/widgets/  # 內置組件之 QML 與 manifest
```

## 文

斯文有三：英文為正，簡體為輔，此文以先秦文言述之，三文互為援引，所載並同，覽者擇其宜焉。

## 律

此器行 GNU GPL v3.0 之律，全文見 [LICENSE](../LICENSE)。`tray/interfaces/` 之頭文件出自 [dde-tray-loader](https://github.com/linuxdeepin/dde-tray-loader)，行 LGPL-3.0-or-later 之律，詳見文件之首。

天氣之數出 [Open-Meteo.com](https://open-meteo.com/)，行 CC BY 4.0 之律。隨包之區庫（`panel/package/widgets/weather/regions.json`）出於 GeoNames（CC BY 4.0）、Open-Meteo Geocoding（CC BY 4.0）與 Administrative-divisions-of-China（MIT）；其源與律載於該文之 `metadata`，亦載於組件 `manifest.json` 之述。
