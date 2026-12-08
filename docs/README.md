<div align="center">

# 🧩 deepin-widget-toolbar

![License: GPLv3](https://img.shields.io/badge/License-GPLv3-blue.svg)
![Platform: Linux](https://img.shields.io/badge/Platform-Linux-green.svg)
![Qt 6](https://img.shields.io/badge/Qt-6.8+-green.svg)
![DTK 6](https://img.shields.io/badge/DTK-6.0+-orange.svg)
![dde-shell](https://img.shields.io/badge/dde--shell-2.0+-blue.svg)
[![deepin Skills](https://img.shields.io/badge/deepin--Skills-Open--Source-blue.svg)](https://github.com/linuxdeepin/deepin-skills)

A Vista-style widget toolbar for the deepin desktop, built on the dde-shell plugin system.

</div>

🌐 **Languages**: [English](README.md) | [简体中文](README.zh-Hans.md) | [文言文](README.zh-Pre-Qin.md)

## ✨ Features

- **📐 Side Panel**: A persistent sidebar anchored to the right edge of the screen, same width as the notification center (380 px)
- **🧩 Widget Grid**: 4-column grid layout with unlimited vertical scrolling (DDE-styled scrollbar, auto-hidden when idle); widgets occupy `cols × rows` cells
- **🖱️ Drag & Arrange**: long-press to drag a widget to any cell (including off the first column); positions persist with no forced reflow; while dragging, occupied widgets move aside live in both directions (multiple widgets coordinated, animated) and the dimmed ghost left at the dragged card's origin follows the predicted cell (spring-animated), so the landing spot is visible before you release, snapping back on cancel; the floating preview appears right under the pointer with no fly-in; the bottom-left Arrange button packs widgets to the top-left
- **➕ Add Panel**: The "Add" button at the bottom opens a popup (translucent blur, system corner radius, round close button, no title bar) listing built-in and added widgets, with `.dwpkg` (tar.xz) import and third-party uninstall; the first time you add a card whose manifest declares `requiresNetwork`, a network services notice pops up first and the card is only added after you agree (granted once globally, persisted via DConfig across restarts)
- **🖱️ Widget Context Menu**: right-click any widget to switch between manifest-declared sizes (`1×1` / `2×2` / `4×1` / `4×2` / `4×4`), trigger its manifest-declared custom actions, open its per-instance settings, or remove it
- **🕐 Built-in Widgets**: Clock (digital/analog), Calendar, System Monitor (CPU/MEM/DISK/GPU/NPU switches on every size; 2×2 stays single-column, while 4×2 and 4×4 default to dual-column; every size can show all enabled CPU/MEM/DISK IO/GPU/NPU rows with compact single-column rows when needed, configurable 1/2/5-second refresh defaulting to 5 seconds, on-demand background sampling, lightweight static progress bars), Sticky Note (per-instance persisted data, with an optional *todo mode*: per-line toggle dots — hollow by default, click to fill; completed lines fade and gain a strikethrough; infinitely scrollable content; an *Auto wrap* switch (default on) that keeps long lines inside the card, and with it off the note gains a horizontal scrollbar and scrolls in both directions; data persisted as XML, auto-migrated from the legacy `.txt` on first load), World Time (five sizes `1×1`/`2×2`/`4×1`/`4×2`/`4×4`; digital list or resizable analog dial grid, the `4×1` long strip holding one row of four dials — the digital mode hides its title and stacks time over name in each cell; timezones and localized names follow the control-center time settings), Spectrum Panel (animated bars dancing with whatever audio the system plays; amplitude and colors configurable, light-green background with theme-colored bars by default), a Ter-Music Lyrics widget with configurable font and color that highlights the active line karaoke-style character by character (sung characters bright, the rest dimmed) when Ter-Music reports per-character timing and falls back to whole-line highlighting otherwise, a Media Player widget (MPRIS metadata/cover, previous/play-pause/next, a progress bar with elapsed/total time on the larger sizes and click-to-seek when the player supports it, auto or locked player selection; the 2×2 card shows a compact title and artist), and an App Launcher widget (square launcher cells holding one app each; five sizes `1×1`/`2×2`/`4×1`/`4×2`/`4×4` defaulting to the new 4×1 long strip; shows as many configured apps as the size fits — up to 16 — with an in-card add cell whenever there is room; a fresh instance auto-seeds the default browser, terminal, text editor and mail app; every cell is assigned in a third-level app list (icons + localized names + confirm/cancel); labels, label color, launcher and card colors are all configurable, and immersive mode hides labels and launcher backgrounds; app entries, defaults and icons come from the same source dde-shell uses), plus a Photo Frame widget (Bing daily, random or history images, a custom https URL, or a local image as its source; frame style/color/width configurable with two-way width–style linkage (a zero width locks the style to "none", and picking "none" zeroes the width back; raising the width restores the pre-lock style, falling back to the default "solid" when nothing is restorable, while choosing another style while locked falls the width back to its value before the zeroing, or to the default 4); two dashed-pattern sliders on a shared 0–24 range — *Dash gap* (`dashGap`, default 4: the base gap width of the dashed line styles, each style adding its own inherent offset so their relative density holds, and at zero the strokes can merge) and *Dot & dash length* (`dashLen`, default 0: extra length added to every dot and dash segment on top of the baseline where segment length scales linearly with the border width) — at their defaults the drawn pattern is pixel-identical to the pure automatic-scaling model at any border width, and they only matter for the five Canvas dashed-family styles (Dashed, Dotted, Dash-dot, Long dash, Dense dots); Solid, Double and None are unaffected; the right-click Refresh action forces a re-fetch)). Clock and World Time can enable preloaded time (default on): all visible dials share one host-side second ticker, and analog faces use cached static dials with GPU-composited hands, so many clocks move together without jank. Every built-in widget also supports per-element theme colors whose default preset follows the light/dark system theme (custom colors always win) and a transparent-background toggle (default off), with all color inputs validated before rendering. Colors also accept a hidden rainbow easter egg: the Konami code (up up down down left right left right BA) typed within 3 seconds in the color picker previews a flow color, and confirming writes it back — the flowing site sweeps a horizontal rainbow across the card (a 0.6-turn hue span over the card width: repeated elements such as calendar cells, spectrum bars, monitor rows and launcher cells spread by their own x, while single large texts like lyric lines, clock digits or track titles gradient inside the glyphs via a shader) as the hue slowly cycles; only one color site per card may flow at a time (each World-Time dial's four sub-colors included), other sites refuse the combo and blocked commits never persist, the renderer honors just the first flow site of a hand-edited dirty config, and opening the settings popup converges it back to disk; hidden card backgrounds and theme-adaptive text under transparent mode stay out of the flow
- **🔌 Open API**: manifest (`sizes` + `settings` + `actions` + `requiresNetwork`) + instance context injection (`dataDir`/`instanceId`/`widgetConfig`) + host capability proxies (`FileIO`/`Network`/`SystemInfo`/`Lyrics`/`ClockTime`/`MediaPlayers`/`MediaPlayer`/`AudioVisualizer`/`DesktopApps`); spec in [widget-api.md](widget-api.md)
- **⚙️ Panel Settings**: the settings popup (right-click → Settings, or via the tray menu) holds show-panel, pin-to-top, *card transparent mode*, *card names* and *debug mode* switches: transparent mode makes every widget card use a translucent overlay background (default off), independent of each widget's own transparent-background setting; debug mode (default off) is the single gate that lets the panel write debug logs to disk
- **🏷️ Card Names**: every widget card shows its (localized) name centered below the card, single line, never wider than the card itself with the overflow elided as `…`; hovering an elided name (or any other truncated text in popups/cards) shows its full text in a tooltip near the cursor; global switch only — there is deliberately no per-card override — and enabling it makes grid cells slightly taller rectangles (cell height = cell width + name height − 4) instead of squeezing cards sideways, so every card keeps exactly the width it has with names off and keeps its edges aligned to the columns (single-row cards just get 4 px shorter, taller cards grow with the cell) (default on)
- **📌 Pin / Unpin**: A DTK pin button in the header toggles between *pinned* (always above other windows, `LayerOverlay`) and *unpinned* (covered by normal windows, `LayerButtom`)
- **🫥 Multitask View Avoidance**: When the multitask view (kwin overview) opens — via the dock button, Meta+S or the touchpad alike — the panel temporarily hides itself in both pinned and unpinned modes, and reappears automatically the moment the view closes; the persisted visibility state and the tray button highlight are never touched
- **🚪 Panel Avoidance**: When another DDE surface *actually overlaps* the right-edge sidebar — notification pop-ups, the notification center, the control center, the power/shutdown dialog, the clipboard panel, the launcher (dde-launcher), or a tray quick-panel / expanded mini-card (the panel's parked 13×13 placeholder window is ignored) — the panel likewise hides for the duration and returns the instant they close or move clear (mirroring the multitask avoidance, sharing its pop-up cleanup); a mini-card that opens clear of the sidebar no longer hides it. X11-only: detection reads each window's WM_NAME / WM_CLASS plus its root-absolute rectangle, and the sidebar's own rectangle is read straight from its own X11 window in pixels, so the decision stays exact while the panel is hidden. While it is avoiding, the watcher re-checks the window tree against ground truth every 2 s and the tray button re-checks before showing, so a window event that never arrives can no longer leave the panel hidden for good; an authoritative departure (Unmap/Destroy of the target window) still releases the avoidance at once, while any rejection a single transient misread could fake (an empty WM_NAME, a momentary sub-threshold geometry, a temporarily unknown panel rectangle) must be confirmed by two independent passes (500 ms apart) before the panel returns; and a counted entry that a reconcile pass happens to miss (dde pop-ups demonstrably churn their X window ids, and X11 windows get reparented repeatedly) is settled by a direct liveness probe on its own id — kept while viewable, released only when destroyed or no longer viewable (including UNVIEWABLE through an ancestor collapse), so "not seen this round" is never read as "gone" — and so an avoidance can no longer silently lapse a few seconds after it starts; avoid on/off, release candidates and stale-state cleanup are logged at warning level with a `panelavoid:` prefix (dde-shell's default logging rules suppress info)
- **🔘 Dock Trigger Button**: A dde-dock tray plugin toggles the panel visibility — the only way to show or hide it, no auto-hide on focus loss
- **💾 State Persistence**: `visible`, `pinned`, the card-transparent mode, `showCardNames` and `debugMode` are persisted via DConfig and restored on restart; widget instances are stored in `~/.local/share/org.deepin.ds.widgettoolbar/installed.json`, and per-instance settings are stored under each widget's data directory
- **🐞 Debug Logging**: with *debug mode* on, the panel writes timestamped log files to `~/.cache/logs/deepin-widget-toolbar/` covering panel visibility and pin changes, both avoidance paths, the multitask-view signal, widget scanning and add/remove-instance operations, and every error or degraded branch; each file is capped at 2500 lines and rolls over to a new timestamped file when full. Off by default, and while off nothing is written at all — the high-frequency reconcile ticks deliberately produce no log lines, so only real state changes and failures are recorded
- **🌐 i18n**: all QML strings use `qsTr`, 23-language `.ts` files (Simplified Chinese translated)
- **🖥️ Multi-screen**: The panel follows the screen where the dock resides

## 🏗️ Architecture

Two plugins communicate over the session bus D-Bus:

```mermaid
flowchart LR
    subgraph Shell["dde-shell process"]
        Panel["org.deepin.ds.widgettoolbar<br/>DPanel side panel (380 px)<br/>header + DTK pin button<br/>LayerOverlay / LayerButtom<br/>DConfig persistence"]
    end
    subgraph Tray["trayplugin-loader process"]
        Button["libwidget-toolbar.so<br/>dock tray trigger button<br/>click → toggle visibility<br/>sync highlight state"]
    end
    Panel <-->|"D-Bus · org.deepin.dde.widgettoolbar"| Button
```

- **Panel** (`panel/`): a dde-shell `DPanel` plugin (`org.deepin.ds.widgettoolbar`) that registers the D-Bus service `org.deepin.dde.widgettoolbar` with `toggle()` / `show()` / `hide()` methods and `visible` / `pinned` properties.
- **Tray button** (`tray/`): a dde-tray-loader plugin (`PluginsItemInterfaceV2`, `Type_Tray`) that acts as a D-Bus client, toggling the panel and reflecting its visibility state.

## 📋 Requirements

- deepin / UOS v25 with dde-shell 2.0.52+ (runtime)
- Qt 6.8+ and DTK 6 development packages
- `libdde-shell-dev` (2.0.52)
- dde-tray-loader 2.0.38 (runtime, for the tray plugin)

## 🚀 Building

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

> ⚡ **Performance**: local builds should pass `-DCMAKE_BUILD_TYPE=Release` (the official Debian package already builds Release; without it, local builds compile at -O0). The panel is idle-friendly by design: the audio spectrum analysis runs on a dedicated worker thread that sleeps on a condition variable when no spectrum widget is visible (≈0 CPU), uses a 128-point radix-2 FFT with precomputed twiddle factors instead of a naive DFT, and the spectrum widget drops from 30 fps to ~12 fps for its idle breathing animation (30 fps resumes immediately when audio starts). When the panel is hidden, widget object trees are unloaded to release QML and texture memory and rebuilt asynchronously on show.

## 📦 Installation

```bash
./install.sh               # one-stop: rebuild + sudo deploy + make new config keys live + restart dde-shell
./uninstall.sh             # one-stop: asks (y/N) about panel settings and widget data, then removes plugins/caches and restarts dde-shell
```

`./install.sh` also makes newly added DConfig keys usable immediately: `dde-dconfig-daemon` only parses config descriptions at startup, so after an in-place upgrade a brand-new key is unknown to it — reads still work through the plugin's built-in fallback (that is why a new feature shows up right away), but writes to it are rejected, and a user toggling it would silently lose the choice at the next restart. When the description file changed, or any of the plugin's keys is not recognised, the installer restarts that service (a sub-second operation) and verifies every key afterwards.

Panel settings (visibility, pin-to-top, card transparent mode, card names, debug logging) are DConfig items, so every user change becomes a stored *override* — one that a plain reinstall would inherit, which is exactly how a removed and reinstalled plugin could still come back with the transparent mode on. The uninstaller therefore asks whether to reset those overrides, and resets only this plugin's own keys (`visible`, `pinned`, `cardTransparent`, `showCardNames`, `debugMode`) — never other dde-shell configs such as the dock's. Resetting is only possible while the plugin's config description file is installed, so that question is asked and acted on before any file deletion; the prompt for the persistent widget data stays with the cache-cleanup step as before. Answering `n` keeps everything, and a single key can be reset by hand: `dde-dconfig reset -a org.deepin.dde.shell -r org.deepin.ds.widgettoolbar -k cardTransparent`.

## 🖱️ Usage

1. Click the widget-toolbar button in the dock tray area to show or hide the panel.
2. Click the pin button in the panel header to toggle pinned / unpinned:
   - **Pinned**: the panel stays above all windows and is never hidden by clicking elsewhere.
   - **Unpinned**: normal windows can cover the panel.
3. The visibility and pin states survive a restart.
4. To troubleshoot the panel, turn on **Settings → Enable debug mode**. Logs then land in
   `~/.cache/logs/deepin-widget-toolbar/`, one file per run named `yyyyMMdd_HHmmss.log`,
   rolling over to a fresh timestamped file every 2500 lines. Turn the switch off to stop
   writing entirely; the log directory is plain user cache and can be deleted at any time.
   Note that `~/.cache` is per-user, so if the panel is ever run under another account its
   logs go to that account's cache directory, not this one.

## ⚠️ Known limitations

- **Unpinned mode no longer reserves work area**: the panel no longer declares an `exclusionZone` when unpinned (which maps to `_NET_WM_STRUT_PARTIAL` on X11, and shrinks the usable area of other layer-shell windows on Wayland). That declaration used to shrink the work area, leaving black bars on the screen edges for fullscreen/maximized windows; with it removed, fullscreen and maximized windows behave normally again, and unpinned mode keeps only its `LayerButtom` "can be covered by normal windows" semantics.
- **Desktop icons do not dodge the panel**: the deepin desktop icons (dde-desktop) compute their usable area solely as `screen geometry − dock's frontendWindowRect` and never read the work area / strut. So when unpinned, the panel covers the rightmost column of desktop icons, and no plugin-side mechanism can change that. Making the icons dodge the panel requires patching `ScreenQt::availableGeometry()` in dde-file-manager (explicitly out of scope for this plugin).

## ✅ Verification

- Panel appears on the right edge, 380 px wide, with a title and a pin button.
- The dock tray button toggles the panel; its highlight follows the panel state.
- While the panel is shown, changing the dock's position, size or hide mode updates its margins and height immediately; no hide-and-show cycle is needed for the panel to follow.
- Pinned panels are not covered by normal windows; unpinned panels can be.
- Each card shows its name centered below it, clipped to the card width with an ellipsis (hovering any truncated text shows the full text in a tooltip near the cursor); turning it on leaves every card's width exactly as it was with names off (the cells get taller instead, so only single-row cards lose 4 px of height), and turning it off restores the previous layout pixel for pixel. The setting has no per-card counterpart and survives a restart.
- Clicking outside the panel never closes it.
- Right-clicking a widget offers the sizes declared by its manifest plus any custom actions it declares; resizing persists and avoids other widgets; Remove deletes the instance.
- Per-instance clock and lyrics settings apply immediately and survive a restart.
- The system monitor uses lightweight progress bars without continuous animations; 2×2 stays single-column, while 4×2 and 4×4 support dual-column (enabled by default), and every size can display all enabled CPU/MEM/DISK IO/GPU/NPU rows with compact single-column rows when needed; sampling defaults to 5 seconds, runs on a background thread only while visible, and stops when the panel is hidden; the dual-column switch appears on 4×2 and 4×4 instances.
- Clock and World Time use preloaded time by default: every visible clock instance shares the host's single second ticker, and analog dials only update hand rotations instead of repainting whole canvases; disabling the setting falls back to per-instance timers.
- The Spectrum Panel dances with whatever audio the system plays (the default sink's monitor loopback); it captures only while an instance is visible, offers configurable amplitude (40–200%) and spectrum color, defaults to a light-green background with theme-colored bars, and shows a smooth breathing idle when there is no audio; the bars sit in the upper two thirds with a fading mirror reflection in the bottom third (half in the 4×4 large size).
- A new World Time instance defaults to analog mode with four dials: the current timezone plus three of the classic four (Beijing/Tokyo/London/New York); clearing all dials in settings is respected and not re-seeded.
- Built-in widgets apply their default theme colors on first use; changing any color or enabling transparent background takes effect immediately and survives a restart, and invalid color values fall back to defaults safely.
- States persist across restarts.

## 📁 Directory Layout

```
deepin-widget-toolbar/
├── CMakeLists.txt          # top-level build (panel + tray)
├── install.sh              # one-stop install (build + sudo deploy + refresh DConfig keys + restart)
├── uninstall.sh            # one-stop uninstall (asks about panel settings/data, remove + cleanup + restart)
├── build-deb.sh            # Debian packaging script (temp copy dpkg-buildpackage → dist/)
├── LICENSE                 # GNU GPL v3 full text
├── debian/                 # Debian packaging config (control/rules/postinst/postrm)
├── docs/                   # documentation
│   ├── README.md           # this file (English)
│   ├── README.zh-Hans.md   # Simplified Chinese
│   ├── README.zh-Pre-Qin.md# Classical Chinese (Pre-Qin style)
│   ├── widget-api.md       # widget open API spec (v1.12)
│   └── system-monitor.md   # CPU/memory/disk/GPU/NPU metric sources and formulas
├── panel/                  # dde-shell DPanel plugin
│   ├── CMakeLists.txt      # panel build (Dde::Shell + translations + install)
│   ├── widgettoolbarpanel.*# DPanel + D-Bus service (visibility/pin/menu actions) + widget host
│   ├── windowguard.*       # X11 window layer/geometry guard (frameless + margin polling)
│   ├── widgetmanager.*     # widget scanning / installed.json / grid slot / .dwpkg import (orchestration)
│   ├── widgettypes.h       # shared WidgetInfo / WidgetInstance types
│   ├── widgetgrid.*        # 4-column grid pure algorithm (free slot / avoidance)
│   ├── widgetpackage.*     # .dwpkg validation / install / uninstall
│   ├── widgetschema.*      # manifest settings schema helpers (QML conversion / defaults)
│   ├── widgetmodel.*       # widget list model (add panel)
│   ├── fileio.*            # host capability proxy: file I/O (QML singleton)
│   ├── network.*           # host capability proxy: https-only JSON fetch & sandboxed downloads (QML singleton)
│   ├── systeminfo.*        # host capability proxy: CPU/mem/disk IO/GPU/NPU (QML singleton)
│   ├── systeminfoworker.*  # background metric sampler (CPU/MEM/DISK orchestration)
│   ├── sysfsreader.*       # sysfs metric readers + cumulative counters
│   ├── nvmlhelper.*        # NVIDIA NVML runtime loader (GPU)
│   ├── gpuhelper.*         # GPU usage sampler (NVML/sysfs/Xe idle)
│   ├── npuhelper.*         # NPU usage sampler (sysfs)
│   ├── timezones.*         # timezone D-Bus proxy (QML singleton)
│   ├── timezonedb.*        # timezone data reading + DST/cache layer
│   ├── mediaplayer.*       # MPRIS player proxy (D-Bus session + controls)
│   ├── mprisparsing.*      # MPRIS metadata parsing + art URL whitelist
│   ├── lyricssource.*      # host capability proxy: Ter-Music lyrics A/B buffer (QML singleton)
│   ├── clocktime.*         # host preloaded time source: one aligned second ticker (QML singleton)
│   ├── widgetresources.qrc # built-in widget resource registration
│   ├── configs/            # DConfig metadata
│   ├── translations/       # panel translations (23 languages .ts)
│   └── package/            # QML UI
│       ├── metadata.json   # panel plugin metadata (dde-shell)
│       ├── main.qml        # sidebar: 4-column grid + drag & drop + scroll + context menu + exclusive popups
│       ├── AddWidgetPopup.qml  # add-widget popup panel (PanelPopup framework)
│       ├── SettingsDialog.qml  # settings popup (show panel / pin to top / card transparent mode / debug mode)
│       ├── AboutPopup.qml  # about popup (team / repository / website links)
│       ├── WidgetSettingsPopup.qml # schema-driven per-instance widget settings
│       ├── PopupHeader.qml  # shared popup title bar
│       ├── PinButton.qml   # pin button
│       ├── icons/          # pin/unpin icon assets
│       └── widgets/        # built-in widgets
│           ├── components/ # shared components: WidgetCard / ColorUtils / WidgetHostItem /
│           │               #   DockMarginHelper / SettingsRow / ColorPickerDialog /
│           │               #   ControlsBar / CoverArt / AnalogClock (+ dialslogic.js)
│           └── <widget>/   # per-widget dirs (main.qml + manifest.json)
└── tray/                   # dde-tray-loader plugin
    ├── CMakeLists.txt      # tray plugin build (Qt6 + DTK6 + translations + install)
    ├── metadata.json       # plugin metadata (api 2.0.0)
    ├── widgettoolbartrayplugin.*  # PluginsItemInterfaceV2 + context menu + control-center plugin area entry
    ├── traybutton.*        # dock button + D-Bus client
    ├── interfaces/         # vendored dde-tray-loader 2.0.38 headers
    ├── translations/       # tray plugin translations (en/zh_CN .ts)
    └── icons/              # icon assets
        ├── widget-toolbar.svg         # white glyph (dark theme)
        ├── widget-toolbar-dark.svg    # black glyph (light theme)
        ├── widget-toolbar-icons.qrc   # QRC registration (prefix /widget-toolbar, avoids DTK symbol clash)
        └── dcc-widget-toolbar.dci     # control-center plugin area icon (DCI container, light/dark)
```

## 📜 License

This project is licensed under the [GNU General Public License v3.0](../LICENSE) (or later).

The interface headers under `tray/interfaces/` are from [dde-tray-loader](https://github.com/linuxdeepin/dde-tray-loader), licensed under LGPL-3.0-or-later (see the file headers).