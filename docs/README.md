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
- **➕ Add Panel**: The "Add" button at the bottom opens a popup (translucent blur, system corner radius, round close button, no title bar) listing built-in and added widgets, with `.dwpkg` (tar.xz) import and third-party uninstall; the first time you add a card whose manifest declares `requiresNetwork`, a network services notice pops up first and the card is only added after you agree (granted once globally, persisted via DConfig across restarts). Widgets declaring both `requiresLocation` and `requiresNetwork` ask for location first: declining location does not cancel adding (the weather widget then keeps Beijing as its default), while declining the network notice does cancel it. Location consent is persisted in DConfig: `locationConsentPrompted` is written only after you explicitly allow or decline (`Esc` or clicking outside the prompt doesn't count), so the prompt doesn't nag within one installation; `locationConsentGranted` records the grant. `uninstall.sh` revokes both keys only for the user who runs it (on a multi-user machine, run it once as each desktop user); removing the package with `dpkg`/`apt` instead lets the package's `prerm` reset them for every active graphical user session before any file is removed and never blocks dpkg (when no session or `dde-dconfig` is available it only warns and prints manual commands); `upgrade` keeps the existing consent. Either way a reinstall asks again. `uninstall.sh` is still the one-stop path that also asks about panel settings and widget data. It only governs automatic positioning — choosing a city manually in the widget settings never needs it.
- **🖱️ Widget Context Menu**: right-click any widget to switch between manifest-declared sizes (`1×1` / `2×2` / `4×1` / `4×2` / `4×4`), trigger its manifest-declared custom actions, open its per-instance settings, or remove it
- **🕐 Built-in Widgets**: Clock (digital/analog), Calendar, System Monitor (CPU/MEM/DISK/GPU/NPU switches on every size; 2×2 stays single-column, while 4×2 and 4×4 default to dual-column; every size can show all enabled CPU/MEM/DISK IO/GPU/NPU rows with compact single-column rows when needed, configurable 1/2/5-second refresh defaulting to 5 seconds, on-demand background sampling, lightweight static progress bars), Sticky Note (per-instance persisted data, with an optional *todo mode*: per-line toggle dots — hollow by default, click to fill; completed lines fade and gain a strikethrough; infinitely scrollable content; an *Auto wrap* switch (default on) that keeps long lines inside the card, and with it off the note gains a horizontal scrollbar and scrolls in both directions; data persisted as XML, auto-migrated from the legacy `.txt` on first load), World Time (five sizes `1×1`/`2×2`/`4×1`/`4×2`/`4×4`; digital list or resizable analog dial grid, the `4×1` long strip holding one row of four dials — the digital mode hides its title and stacks time over name in each cell; timezones and localized names follow the control-center time settings), Spectrum Panel (animated bars dancing with whatever audio the system plays; amplitude and colors configurable, light-green background with theme-colored bars by default), a Ter-Music Lyrics widget with configurable font and color that highlights the active line karaoke-style character by character (sung characters bright, the rest dimmed) when Ter-Music reports per-character timing and falls back to whole-line highlighting otherwise, a Media Player widget (MPRIS metadata/cover, previous/play-pause/next, a progress bar with elapsed/total time on the larger sizes and click-to-seek when the player supports it, auto or locked player selection; the 2×2 card shows a compact title and artist), and an App Launcher widget (square launcher cells holding one app each; five sizes `1×1`/`2×2`/`4×1`/`4×2`/`4×4` defaulting to the new 4×1 long strip; shows as many configured apps as the size fits — up to 16 — with an in-card add cell whenever there is room; a fresh instance auto-seeds the default browser, terminal, text editor and mail app; every cell is assigned in a third-level app list (icons + localized names + confirm/cancel); labels, label color, launcher and card colors are all configurable, and immersive mode hides labels and launcher backgrounds; app entries, defaults and icons come from the same source dde-shell uses), plus a Photo Frame widget (Bing daily, random or history images, a custom https URL, or a local image as its source; frame style/color/width configurable with two-way width–style linkage (a zero width locks the style to "none", and picking "none" zeroes the width back; raising the width restores the pre-lock style, falling back to the default "solid" when nothing is restorable, while choosing another style while locked falls the width back to its value before the zeroing, or to the default 4); two dashed-pattern sliders on a shared 0–24 range — *Dash gap* (`dashGap`, default 4: the base gap width of the dashed line styles, each style adding its own inherent offset so their relative density holds, and at zero the strokes can merge) and *Dot & dash length* (`dashLen`, default 0: extra length added to every dot and dash segment on top of the baseline where segment length scales linearly with the border width) — at their defaults the drawn pattern is pixel-identical to the pure automatic-scaling model at any border width, and they only matter for the five Canvas dashed-family styles (Dashed, Dotted, Dash-dot, Long dash, Dense dots); Solid, Double and None are unaffected; the right-click Refresh action forces a re-fetch)). The built-in Weather widget uses Open-Meteo over https (no API key): 2×2 shows current conditions only, 4×2 splits into a compact current-conditions column on the left and a three-day horizontal strip on the right (three equal-width columns, today's column highlighted), and 4×4 pairs a current-conditions summary on top with a seven-day horizontal strip below (seven equal-width columns, today's column highlighted); automatic positioning runs through the system GeoClue2 service only after a one-time consent and falls back to Beijing when denied or unavailable; a successful fix is labelled “当前位置 <place>”: GeoClue's optional `Location.Description` when it is a real place name, otherwise the nearest built-in region within 50 km (offline, no reverse-geocoding service or API key), otherwise formatted coordinates, never a bare “当前位置”. A WiFi/cell fallback to IP positioning can put a machine marker such as `ipf fallback (from WiFi data)` in that field, and an otherwise successful fix may carry only a source label (`WiFi`, `3GPP`, `3GPP + WiFi`, `GeoIP`, `GPS GGA`, `GPS RMC`, `GPS GGA+RMC`); none is a place name, so all are treated alike and take the same empty-description fallback path instead of being displayed, and an IP-derived fix may be coarse (25,000 m `accuracy` measured) without implying precision. Manual cities come from a regex-searchable 440-entry region library that never needs location consent; it refreshes every 15 minutes while visible and on demand from the context menu (weather data by Open-Meteo.com CC BY 4.0, region data by GeoNames / Open-Meteo Geocoding CC BY 4.0 / Administrative-divisions-of-China MIT). The card's own settings bundle its three weather colors — background, text and accent — with light defaults #E8F3FF / #13324B / #A04708 (sky blue, navy, burnt orange) and dark defaults #16243A / #EAF2FF / #F3B45F, following the system light/dark theme; under a transparent card the text and accent fall back to the theme text/highlight colors; with the default palette and the card's own background on, body copy stays at or above 4.5:1 contrast. Custom colors from the picker are persisted per instance, always win, and their contrast is the user's choice. Clock and World Time can enable preloaded time (default on): all visible dials share one host-side second ticker, and analog faces use cached static dials with GPU-composited hands, so many clocks move together without jank. Every built-in widget also supports per-element theme colors whose default preset follows the light/dark system theme (custom colors always win) and a transparent-background toggle (default off), with all color inputs validated before rendering. Colors also accept a hidden rainbow easter egg: the Konami code (up up down down left right left right BA) typed within 3 seconds in the color picker previews a flow color, and confirming writes it back — the flowing site sweeps a horizontal rainbow across the card (a 0.6-turn hue span over the card width: repeated elements such as calendar cells, spectrum bars, monitor rows and launcher cells spread by their own x, while single large texts like lyric lines, clock digits or track titles gradient inside the glyphs via a shader) as the hue slowly cycles; only one color site per card may flow at a time (each World-Time dial's four sub-colors included), other sites refuse the combo and blocked commits never persist, the renderer honors just the first flow site of a hand-edited dirty config, and opening the settings popup converges it back to disk; hidden card backgrounds and theme-adaptive text under transparent mode stay out of the flow
- **🔌 Open API**: manifest (`sizes` + `settings` + `actions` + `requiresNetwork` + `requiresLocation`) + instance context injection (`dataDir`/`instanceId`/`widgetConfig`) + host capability proxies (`FileIO`/`Network`/`Location`/`SystemInfo`/`Lyrics`/`Timezones`/`ClockTime`/`MediaPlayers`/`MediaPlayer`/`AudioVisualizer`/`DesktopApps`/`WidgetHost`/`SettingsSearch`); spec in [widget-api.md](widget-api.md)
- **⚙️ Panel Settings**: the settings popup (right-click → Settings, or via the tray menu) holds show-panel, pin-to-top, *card transparent mode*, *card names* and *debug mode* switches: transparent mode makes every widget card use a translucent overlay background (default off), independent of each widget's own transparent-background setting; debug mode (default off) is the single gate that lets the panel write debug logs to disk
- **🏷️ Card Names**: every widget card shows its (localized) name centered below the card, single line, never wider than the card itself with the overflow elided as `…`; hovering an elided name (or any other truncated text in popups/cards) shows its full text in a tooltip near the cursor; global switch only — there is deliberately no per-card override — and enabling it makes grid cells slightly taller rectangles (cell height = cell width + name height − 4) instead of squeezing cards sideways, so every card keeps exactly the width it has with names off and keeps its edges aligned to the columns (single-row cards just get 4 px shorter, taller cards grow with the cell) (default on)
- **📌 Pin / Unpin**: A DTK pin button in the header toggles between *pinned* (always above other windows, `LayerOverlay`) and *unpinned* (covered by normal windows, `LayerButtom`)
- **🫥 Multitask View Avoidance**: When the multitask view (kwin overview) opens — via the dock button, Meta+S or the touchpad alike — the panel temporarily hides itself in both pinned and unpinned modes, and reappears automatically the moment the view closes; the persisted visibility state and the tray button highlight are never touched
- **🚪 Panel Avoidance**: When another DDE surface *actually overlaps* the right-edge sidebar — notification pop-ups, the notification center, the control center, the power/shutdown dialog, the clipboard panel, the launcher (dde-launcher), or a tray quick-panel / expanded mini-card (the panel's parked 13×13 placeholder window is ignored) — the panel likewise hides for the duration and returns the instant they close or move clear (mirroring the multitask avoidance, sharing its pop-up cleanup); a mini-card that opens clear of the sidebar no longer hides it. X11-only: detection reads each window's WM_NAME / WM_CLASS plus its root-absolute rectangle, and the sidebar's own rectangle is read straight from its own X11 window in pixels, so the decision stays exact while the panel is hidden. While it is avoiding, the watcher re-checks the window tree against ground truth every 2 s and the tray button re-checks before showing, so a window event that never arrives can no longer leave the panel hidden for good; an authoritative departure (Unmap/Destroy of the target window) still releases the avoidance at once, while any rejection a single transient misread could fake (an empty WM_NAME, a momentary sub-threshold geometry, a temporarily unknown panel rectangle) must be confirmed by two independent passes (500 ms apart) before the panel returns; and a counted entry that a reconcile pass happens to miss (dde pop-ups demonstrably churn their X window ids, and X11 windows get reparented repeatedly) is settled by a direct liveness probe on its own id — kept while viewable, released only when destroyed or no longer viewable (including UNVIEWABLE through an ancestor collapse), so "not seen this round" is never read as "gone" — and so an avoidance can no longer silently lapse a few seconds after it starts; avoid on/off, release candidates and stale-state cleanup are logged at warning level with a `panelavoid:` prefix (dde-shell's default logging rules suppress info)
- **🔘 Dock Trigger Button**: A dde-dock tray plugin toggles the panel visibility — the only way to show or hide it, no auto-hide on focus loss
- **💾 State Persistence**: `visible`, `pinned`, the card-transparent mode, `showCardNames`, `networkConsentGranted` and `debugMode` are persisted via DConfig and restored on restart; widget instances are stored in `~/.local/share/org.deepin.ds.widgettoolbar/installed.json`, and per-instance settings are stored under each widget's data directory
- **🐞 Debug Logging**: with *debug mode* on, the panel writes timestamped log files to `~/.cache/logs/deepin-widget-toolbar/` covering panel visibility and pin changes, both avoidance paths, the multitask-view signal, widget scanning and add/remove-instance operations, and every error or degraded branch; each file is capped at 2500 lines and rolls over to a new timestamped file when full. Off by default, and while off nothing is written at all — the high-frequency reconcile ticks deliberately produce no log lines, so only real state changes and failures are recorded
- **🌐 i18n**: all QML strings use `qsTr` with English source strings, 23-language `.ts` files (Simplified Chinese complete; Traditional Chinese and Hong Kong Chinese carry translations for the weather and authorization strings, and every other catalog keeps its previous coverage and falls back to the English source)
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
- `geoclue-2.0` (runtime, for the weather widget's system location; without it the widget falls back to Beijing)

## 🚀 Building

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j$(nproc)
```

> ⚡ **Performance**: local builds should pass `-DCMAKE_BUILD_TYPE=Release` (the official Debian package already builds Release; without it, local builds compile at -O0). The panel is idle-friendly by design: the audio spectrum analysis runs on a dedicated worker thread that sleeps on a condition variable when no spectrum widget is visible (≈0 CPU), uses a 128-point radix-2 FFT with precomputed twiddle factors instead of a naive DFT, and the spectrum widget drops from 30 fps to ~12 fps for its idle breathing animation (30 fps resumes immediately when audio starts). When the panel is hidden, widget object trees are unloaded to release QML and texture memory and rebuilt asynchronously on show.

## 📦 Installation

```bash
./install.sh               # one-stop: rebuild + sudo deploy + make new config keys live via reload (not a daemon restart) + restart dde-shell
./uninstall.sh             # one-stop for one user: revokes that user's location consent, asks (y/N) about panel settings and widget data, then removes plugins/caches and restarts dde-shell
```

`./install.sh` also makes newly added DConfig keys usable immediately: `dde-dconfig-daemon` only parses config descriptions at startup, so after an in-place upgrade a brand-new key is unknown to it — reads still work through the plugin's built-in fallback (that is why a new feature shows up right away), but writes to it are rejected, and a user toggling it would silently lose the choice at the next restart. When the description file changed, or any of the plugin's keys is not recognised, the installer asks the daemon to reload its configuration descriptions through the `org.desktopspec.ConfigManager.reload` D-Bus method (only root and the deepin-daemon user) and verifies every key afterwards. It deliberately does **not** restart `dde-dconfig-daemon`: a restart invalidates the DConfig manager object paths held by already-running DDE components such as dde-appearance and dde-shell, and they do not reconnect. The dde-appearance service is the critical one: it keeps its DConfig as a long-lived member, and once that connection is stale it no longer pushes XSETTINGS or emits `Changed`. On X11 sessions, where DDE components follow XSETTINGS, this broken link means automatic light/dark switching no longer reaches dde-shell and other DDE components — even ones restarted afterwards, such as dde-shell; treeland sessions also lose the persisted value and the correct initial value for new clients. Third-party GTK apps keep following because dde-appearance applies their GTK theme by writing the GTK config files directly, without that connection. `uninstall.sh` does not restart the daemon either: it only removes the files, so the daemon keeps the old description in memory until the next install (which reloads) or the next logout/reboot — harmless, and it never invalidates the connections of running DDE components. **If a run of the old installer already broke the current session, reinstalling the fixed scripts cannot heal it**: reload reuses existing connections and does not recreate them. Log out and back in (or reboot) once to recover; after that, future installs no longer break the connections.

The panel also ships a GeoClue2 drop-in, `/etc/geoclue/conf.d/50-deepin-widgettoolbar.conf`, which adds the host's desktop-file id `org.deepin.dde-shell` to the GeoClue agent whitelist and deliberately contains **no application section** — such a section would be an explicit pre-authorization of the host, which the host deliberately does not grant. `install.sh` installs it together with the panel. One upstream detail matters for expectations: GeoClue resolves a caller's `xdg_id` only from flatpak cgroup scopes, so every non-flatpak process (this host included) is treated as an unrestricted *system app* and its `AuthorizeApp` callback is never invoked; the in-process agent therefore guards the flatpak path, not the host. The host-side boundary for widgets is the DConfig location consent: no widget can make the host query GeoClue before the user allows it. Without `geoclue-2.0` or with the drop-in missing, agent registration/`AddAgent` is refused, location requests fail cleanly and the weather widget falls back to Beijing — adding widgets and the rest of the panel keep working. One further upstream consequence: GeoClue 2.7.2 keeps a single agent per user, so while this host holds that slot, authorization callbacks for other flatpak applications may be routed to this agent and denied — an upstream single-agent availability side effect, not an authorization bypass, and no basis for calling the agent an application sandbox.

Panel settings (visibility, pin-to-top, card transparent mode, card names, network-services consent, debug logging) are DConfig items, so every user change becomes a stored *override* — one that a plain reinstall would inherit, which is exactly how a removed and reinstalled plugin could still come back with the transparent mode on. The uninstaller therefore asks whether to reset those overrides, and resets only this plugin's own keys (`visible`, `pinned`, `cardTransparent`, `showCardNames`, `networkConsentGranted`, `debugMode`) — never other dde-shell configs such as the dock's. Resetting is only possible while the plugin's config description file is installed, so that question is asked and acted on before any file deletion; the prompt for the persistent widget data stays with the cache-cleanup step as before. Answering `n` keeps everything, and a single key can be reset by hand: `dde-dconfig reset -a org.deepin.dde.shell -r org.deepin.ds.widgettoolbar -k cardTransparent`.

The location-consent pair (`locationConsentGranted` / `locationConsentPrompted`) is deliberately outside that optional question: `uninstall.sh` revokes both through `dde-dconfig` for the invoking user only (on a multi-user machine, run it once as each user, or remove the package to cover every active graphical session), while the package's `prerm` on `remove`/`purge` revokes them for every user with an active graphical session before any file is removed. Either path reads every reset back and verifies it — it never reports success while the consent is still stored — so reinstalling asks for location again even when you keep panel settings and widget data; `upgrade` deliberately keeps the consent. When a reset cannot be verified, `uninstall.sh` prints the failed step and manual reset commands and exits non-zero, whereas `prerm` warns the same way but still exits 0 so dpkg can finish the removal.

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
- **The weather widget needs GeoClue2 for automatic location**: auto-location goes through the system GeoClue2 service and the packaged `/etc/geoclue/conf.d/50-deepin-widgettoolbar.conf` drop-in; without either, location fails cleanly and the card shows Beijing (“北京（默认）”). Location consent only enables automatic positioning — picking a city in the widget settings is a plain setting that needs no consent and never touches GeoClue. Auto mode is labelled “当前位置 <place>”, but that label is best-effort rather than reverse geocoding: GeoClue's `Location.Description` is optional and frequently empty (WiFi/GeoIP sources usually return coordinates only), and it may instead carry a machine marker such as `ipf fallback (from WiFi data)` when WiFi/cell positioning falls back to IP, or only a source label (`WiFi`, `3GPP`, `3GPP + WiFi`, `GeoIP`, `GPS GGA`, `GPS RMC`, `GPS GGA+RMC`) on an otherwise successful fix; the card gives empty descriptions, markers and source labels the same empty-description fallback: the nearest entry of the built-in region library within 50 km — fully offline, no reverse-geocoding service, no API key — and finally to formatted coordinates such as “39.90°N, 116.41°E”. It never collapses to a bare “当前位置” or shows the marker or label itself; an IP-derived fix may be coarse (25,000 m `accuracy` measured), so the label never implies precision. When positioning itself fails, the card still shows Beijing as described above. On the security boundary: because GeoClue classifies every non-flatpak process as a *system app* and does not call the agent for it, the in-process agent is not a sandbox for arbitrary local applications. The guarantee is narrower and explicit: widgets never receive coordinates through `Location` until the user granted consent in DConfig, and revoking it discards cached and in-flight results.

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
- Adding the weather widget with clean consent state asks for location first and the network notice second: “Not Now”/Esc still adds the card (Beijing is used), while declining the network notice cancels the add; once the location prompt has been answered it is not shown again.
- Weather renders the three sizes as described (2×2 current conditions; 4×2 a current-conditions column plus a three-day strip with equal-width columns and today highlighted; 4×4 a current summary above a seven-day strip with equal-width columns and today highlighted), refreshes every 15 minutes while visible and on demand from the context menu, and classifies offline/HTTP/timeout/JSON failures with a retry path; without Geoclue2 or consent it renders Beijing.
- The “Region” setting opens a regex search over the 440-entry city library (invalid patterns show an inline error); selecting a city renders it without any location consent, and a missing/invalid region falls back to Beijing.
- States persist across restarts.

## 📁 Directory Layout

```
deepin-widget-toolbar/
├── CMakeLists.txt          # top-level build (panel + tray)
├── install.sh              # one-stop install (build + sudo deploy + reload DConfig keys + restart dde-shell)
├── uninstall.sh            # one-stop uninstall (asks about panel settings/data, remove + cleanup + restart dde-shell)
├── build-deb.sh            # Debian packaging script (temp copy dpkg-buildpackage → dist/)
├── LICENSE                 # GNU GPL v3 full text
├── debian/                 # Debian packaging config (control/rules/postinst/postrm)
├── docs/                   # documentation
│   ├── README.md           # this file (English)
│   ├── README.zh-Hans.md   # Simplified Chinese
│   ├── README.zh-Pre-Qin.md# Classical Chinese (Pre-Qin style)
│   ├── widget-api.md       # widget open API spec (v1.13)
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
│   ├── location.*          # host capability proxy: GeoClue2 location + consent gating (QML singleton)
│   ├── geoclueclient.*     # GeoClue2 D-Bus client (GetClient / Location / Stop, async single-shot)
│   ├── geoclueagent.*      # in-process GeoClue2 agent on the system bus (flatpak-path authorization gate; host boundary is DConfig)
│   ├── settingssearch.*    # settings option regex matching for searchable enum lists (QML singleton)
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
│   ├── configs/            # DConfig metadata + GeoClue2 drop-in (geoclue/conf.d)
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
│           └── <widget>/   # per-widget dirs (main.qml + manifest.json); e.g. weather/
│                           #   with weatherdata.js / regions.json / icons/*.svg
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

Weather data is provided by [Open-Meteo.com](https://open-meteo.com/) under CC BY 4.0. The bundled region library (`panel/package/widgets/weather/regions.json`) derives from GeoNames (CC BY 4.0), Open-Meteo Geocoding (CC BY 4.0) and Administrative-divisions-of-China (MIT); the exact sources and their licenses are recorded in the file's `metadata` block and repeated in the widget's `manifest.json` description.