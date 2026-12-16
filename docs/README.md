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

- **📐 Side panel**: a permanent panel, 380 px wide on the left/right edges (the same width as the notification center); on the top/bottom edges it becomes a horizontal strip spanning the screen width.
- **🧩 Widget grid**: the orientation follows the panel position. Left/right use a 4-column grid with unlimited vertical scrolling; top/bottom use exactly 4 rows, filled column by column from left to right, with horizontal scrolling. Widgets occupy `cols × rows` cells in both orientations, and card pixels and the name below each card stay unchanged.
- **📍 Position**: one setting — **Auto / Top / Bottom / Left / Right**. Top and bottom switch the panel to the horizontal four-row layout; left and right keep the vertical layout. **Auto** follows the dde-shell dock position (its DConfig first, the dock applet as fallback) and re-resolves when the dock moves or restarts. Invalid or missing values fall back to **right**. The default is **Right** (the classic vertical side panel); **Auto** is opt-in.
- **🖱️ Drag & arrange**: long-press to drag a widget to any cell; positions persist without forced reflow. Other widgets make room while you drag, and a drop preview shows where it will land. The bottom-left **Arrange** button packs everything to the top-left.
- **➕ Add widgets**: the bottom **Add** button opens a popup of built-in and installed widgets, with `.dwpkg` (tar.xz) import and third-party uninstall. The first time you add a widget that needs network or location access, you are asked for consent; the choice is remembered. Location consent only enables automatic positioning — choosing a city manually in the widget settings never needs it.
- **🖱️ Widget menu**: right-click a widget to change its size, run its actions, open its settings, or remove it.
- **🕐 Built-in widgets**: Clock (digital/analog), Calendar, System Monitor (CPU/MEM/DISK/GPU/NPU), Sticky Note (with an optional todo mode), World Time, Spectrum Panel, Ter-Music Lyrics, Media Player and App Launcher, plus Photo Frame and Weather. Available sizes are `1×1` / `2×2` / `4×1` / `4×2` / `4×4` depending on the widget. Weather shows current conditions, a 3-day or 7-day forecast by size, uses Open-Meteo without an API key, refreshes every 15 minutes while visible, and lets you search a built-in region library to pick a city.
- **🎨 Widget styles**: the System Monitor card's **Chart style** setting offers eight styles — **Bar** (default), **Segments**, **Ring gauges**, **Half-ring gauge**, **LED dots**, **Tick ruler**, **Liquid fill** and **Line chart**; the Spectrum Panel's **Spectrum style** offers **Bars** (default), **Wave**, **Dot matrix**, **Mirror**, **Radial**, **Ridge** and **Sparks**. Both are per-card settings (right-click the card → settings); the choice persists with the card, and unknown or missing values fall back to the default (**Bar** / **Bars**). **Line chart** samples each metric every refresh interval only while the card and panel are visible and metrics exist, keeps the last 32 samples, smooths them with EMA (α = 0.35) and draws a PCHIP monotone-resampled trend on a fixed 0..1 axis (track, translucent area and latest-point marker); the other styles start no sampling timer.
- **🔌 Open API**: a manifest declares sizes, settings, actions and capability requirements; widgets receive instance context and call host capability proxies. Spec in [widget-api.md](widget-api.md).
- **⚙️ Panel settings**: show panel, pin-to-top, card transparency, card names, immersion mode and debug mode.
- **🏷️ Card names**: each card shows its localized name below it, elided with `…` when too long (hover for the full text). Global switch, on by default.
- **📌 Pin / unpin**: the header button toggles between always-on-top and "can be covered by normal windows".
- **🪟 Immersion mode**: **Settings → Immersion mode** offers **Off** (default, unchanged), **Auto** and **Always**. When immersed, the panel chrome — the title bar and the Arrange/Add row in the vertical layout, the left and right rails in the horizontal layout — is hidden and cards fill the reclaimed space. In **Auto** it hides 0.8 s after the pointer leaves the hot zones along the panel edges (top/bottom bands in the vertical layout, left/right rails in the horizontal layout); moving back into them restores it immediately, and a translucent **`<`** button in the top-left corner cancels immersion temporarily — chrome returns and stays visible while the pointer remains in the hot zones, hiding again 0.8 s after it leaves them (a 3 s hold keeps it expanded if hover tracking fails). Dragging a card or an open popup/menu freezes switching. **Always** keeps the chrome hidden and shows no button; switch back in Settings to restore it. Auto uses a spring transition; the other modes switch instantly. Invalid or missing values fall back to **Off**.
- **🫥 Avoidance**: the panel hides while the multitask view is open or while another DDE surface (notification center, control center, launcher, etc.) overlaps it, and returns when they close. Overlap detection is X11-only.
- **🔘 Dock button**: a tray button shows or hides the panel — the only way to toggle it; it never auto-hides on focus loss.
- **💾 State persistence**: panel settings are stored in DConfig and restored on restart; widget instances live in `~/.local/share/org.deepin.ds.widgettoolbar/installed.json`. Each instance keeps an independent slot for both orientations (schema v2), so switching direction never drops a widget, and older builds can still read the vertical layout from the legacy top-level coordinates.
- **🐞 Debug logging**: with debug mode on, logs are written to `~/.cache/logs/deepin-widget-toolbar/` (one file per run, rolling over every 2500 lines). Off by default; the directory is plain user cache and can be deleted at any time.
- **🌐 i18n**: 23 translation catalogs; untranslated strings fall back to the English source.
- **🖥️ Multi-screen**: the panel follows the screen where the dock resides.

## 🏗️ Architecture

Two plugins communicate over the session bus D-Bus:

```mermaid
flowchart LR
    subgraph Shell["dde-shell process"]
        Panel["org.deepin.ds.widgettoolbar<br/>DPanel side panel (380 px)<br/>DConfig persistence"]
    end
    subgraph Tray["trayplugin-loader process"]
        Button["libwidget-toolbar.so<br/>dock tray trigger button<br/>click → toggle visibility"]
    end
    Panel <-->|"D-Bus · org.deepin.dde.widgettoolbar"| Button
```

- **Panel** (`panel/`): a dde-shell `DPanel` plugin (`org.deepin.ds.widgettoolbar`) providing the D-Bus service `org.deepin.dde.widgettoolbar` with `toggle()` / `show()` / `hide()` and the `visible` / `pinned` properties.
- **Tray button** (`tray/`): a dde-tray-loader plugin (`PluginsItemInterfaceV2`, `Type_Tray`) that toggles the panel and mirrors its visibility state.

## 📋 Requirements

- deepin / UOS v25 with dde-shell 2.0.52+ (runtime)
- Qt 6.8+ and DTK 6 development packages
- `libdde-shell-dev` (2.0.52)
- dde-tray-loader 2.0.38 (runtime, for the tray plugin)
- `geoclue-2.0` (runtime, for automatic weather location; without it the widget falls back to Beijing)

## 🚀 Building

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

> Use `-DCMAKE_BUILD_TYPE=Release` for local builds; the official Debian package is already built in Release mode.

## 📦 Installation

```bash
./install.sh               # build, deploy as root, reload DConfig descriptions, restart dde-shell
./uninstall.sh             # for one user: revoke location consent, ask about settings/data, remove files, restart dde-shell
```

`install.sh` reloads DConfig descriptions via `org.desktopspec.ConfigManager.reload` so newly added settings are writable immediately. It deliberately does **not** restart `dde-dconfig-daemon`: a restart invalidates config connections held by running DDE components (notably dde-appearance) and breaks automatic light/dark switching. If an older installer already broke the current session, reinstalling cannot repair it — log out and back in once. `uninstall.sh` likewise does not restart the daemon.

The panel installs a GeoClue2 drop-in (`/etc/geoclue/conf.d/50-deepin-widgettoolbar.conf`) whitelisting the host's desktop-file id; it contains no application section, and the host-side boundary is DConfig location consent. Without `geoclue-2.0` or the drop-in, location requests fail cleanly and weather falls back to Beijing.

Panel settings are DConfig overrides, so a plain reinstall inherits them. `uninstall.sh` asks whether to reset this plugin's settings keys; location consent is always revoked for the invoking user (run once per desktop user on a multi-user machine, or remove the package to cover every active graphical session), and reinstalling asks again. A single key can be reset by hand:

```bash
dde-dconfig reset -a org.deepin.dde.shell -r org.deepin.ds.widgettoolbar -k cardTransparent
```

## 🖱️ Usage

1. Click the widget-toolbar button in the dock tray to show or hide the panel.
2. Click the pin button in the header to toggle pinned (always above other windows) / unpinned (can be covered). The state survives a restart.
3. Drag cards to rearrange them; use the **Arrange** button to pack them to the top-left (vertical) or to the leftmost columns (horizontal). In horizontal mode the title and pin button sit vertically on the left edge, and the arrange/add buttons vertically on the right edge, so the grid keeps all four rows.
4. Right-click a card for its menu, or the panel background for panel settings. **Settings → Position** switches between Auto / Top / Bottom / Left / Right.
5. **Settings → Immersion mode** switches Off / Auto / Always; in Auto, move the pointer into the top/bottom bands (vertical) or the left/right rails (horizontal) to bring the chrome back, or click the `<` button in the top-left corner to cancel immersion temporarily. Widget styles live in each card's own settings: **Chart style** for System Monitor and **Spectrum style** for Spectrum Panel.
6. To troubleshoot, enable **Settings → Enable debug mode**. Logs land in `~/.cache/logs/deepin-widget-toolbar/`, one file per run. Turn the switch off to stop writing entirely.

## ⚠️ Known limitations

- **Unpinned mode no longer reserves work area**: the panel does not declare an exclusion zone when unpinned, so fullscreen and maximized windows no longer leave black bars at the screen edges.
- **Desktop icons do not dodge the panel**: dde-desktop computes its area from the screen geometry minus the dock only, so an unpinned panel can cover the rightmost column of icons. Fixing this requires a change in dde-file-manager, outside this plugin.
- **Third-party widgets taller than 4 rows**: in horizontal mode they cannot fit the strict four-row grid, so they are hidden and the settings panel shows how many; switching to Left/Right restores them, and no instance or data is lost.
- **Weather auto-location is best-effort**: the "current location" label is not reverse geocoding. GeoClue may return no place name or only a source label; the card then falls back to the nearest region in its offline library (within 50 km), or to formatted coordinates. An IP-based fix can be coarse. Automatic location needs GeoClue2 and your consent; without them the card shows Beijing. Picking a city manually needs neither.

## ✅ Verification

- The panel appears on the right edge, 380 px wide, with a title and a pin button; the dock button toggles it and follows its state.
- Cards are laid out in 4 columns, drag to any cell persists, and **Arrange** packs them to the top-left.
- Switching **Position** to Top/Bottom turns the panel into a screen-wide horizontal strip with exactly four rows filled left to right; the title/pin rail is on the left, arrange/add on the right; switching back to Left/Right restores the vertical layout without overlap or lost widgets.
- **Immersion mode**: Auto hides the title/button bars (or side rails) after the pointer leaves the edge hot zones for 0.8 s and restores them on re-entry or after the `<` button; Always stays hidden with no button; Off is unchanged.
- System Monitor renders all eight Chart styles (Line chart builds its history over refresh intervals while visible); Spectrum Panel renders all seven styles; both choices survive a restart.
- Right-click offers the sizes and actions declared by each widget; settings apply immediately and survive a restart.
- Pinning keeps the panel above other windows; the panel hides during multitask view and when DDE surfaces overlap it (X11).
- Clicking outside the panel does not close it; card names show below cards with tooltips for elided text.
- Weather renders its three sizes, refreshes while visible, shows Beijing without location, and a manually chosen city works without consent.
- State persists across restarts.

## 📁 Directory layout

```
deepin-widget-toolbar/
├── CMakeLists.txt          # top-level build (panel + tray)
├── install.sh              # one-stop install (build + deploy + reload DConfig + restart dde-shell)
├── uninstall.sh            # one-stop uninstall (settings/data prompt + remove + restart dde-shell)
├── build-deb.sh            # Debian packaging script (temp copy dpkg-buildpackage → dist/)
├── LICENSE                 # GNU GPL v3 full text
├── debian/                 # Debian packaging config
├── docs/                   # documentation
│   ├── README.md           # English
│   ├── README.zh-Hans.md   # Simplified Chinese
│   ├── README.zh-Pre-Qin.md# Classical Chinese (Pre-Qin style)
│   ├── widget-api.md       # widget open API spec
│   └── system-monitor.md   # metric sources and formulas
├── panel/                  # dde-shell DPanel plugin (grid, drag & drop, widget host, capability proxies, QML widgets)
├── tray/                   # dde-tray-loader plugin (dock trigger button, D-Bus client)
└── panel/package/widgets/  # built-in widget QML and manifests
```

## 📜 License

This project is licensed under the [GNU General Public License v3.0](../LICENSE) (or later).

Interface headers under `tray/interfaces/` come from [dde-tray-loader](https://github.com/linuxdeepin/dde-tray-loader), licensed under LGPL-3.0-or-later (see file headers).

Weather data is provided by [Open-Meteo.com](https://open-meteo.com/) under CC BY 4.0. The bundled region library (`panel/package/widgets/weather/regions.json`) derives from GeoNames (CC BY 4.0), Open-Meteo Geocoding (CC BY 4.0) and Administrative-divisions-of-China (MIT); sources and licenses are recorded in the file's `metadata` block and the widget's `manifest.json`.
