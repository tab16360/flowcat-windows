# FlowCat for Windows

A native Windows tray app for per-app network traffic, per-process disk reads and writes, disk write alerts and NVMe health. C++20 / Win32 / Direct2D. Data stays on your PC; no account needed.

[Website](https://tab16360.github.io/flowcat/windows/) · [简体中文](README.zh-CN.md) · [Download installer](https://github.com/tab16360/flowcat-windows/releases/latest/download/FlowCat-Windows-x64-Setup.exe) · [Changelog](CHANGELOG.md) · [macOS version](https://github.com/tab16360/flowcat)

Follow the author on X: [@ai_funs](https://x.com/ai_funs) for FlowCat updates and AI tooling notes.

![FlowCat for Windows network tab with an hourly chart and app ranking, sample data](docs/assets/screens/panel-network-en.png)

## Usage

Supports Windows 10 22H2 / Windows 11 x64. Download the installer and approve the administrator prompt. After installing, left-click the cat in the tray to open the panel; right-click to pause recording, open Settings, or choose Quit Completely to stop collecting. The panel has three tabs — Network, Disk Activity and Disk Health — switchable with Ctrl+1/2/3; Ctrl+, opens Settings and Ctrl+F searches. The header has the write-alert bell, a ⋯ menu (Include LAN in Totals, Write Alerts, Export CSV, updates, Settings, pause) and pause/settings buttons; explanations sit behind ⓘ buttons.

- **Background collector service**: can start at boot. It keeps recording after you quit the tray, and the everyday UI runs without elevation. Quit Completely saves statistics and stops the service; opening the app again restores the service (your pause choice is kept). With launch at startup on, the service starts with Windows.
- **Process rankings**: network apps and proxies are listed separately; disk is sorted by writes by default. The value on the right follows the sort. Hover a row and click ⋯ (or right-click) to open its location, copy the path or open its write alert settings; click a disk row to show its path. Search, sort and daily CSV export are supported.
- **History and trends**: network shows Today, Yesterday, 7 Days and Month; disk shows Today, 7 Days, 30 Days and All Time, and ‹ › plus a date picker step through single days. One day shows hourly bars, longer periods daily bars (at most 60 days); gray means no record. Hourly history starts with 0.3.0. Numbers use three significant digits.
- **Per Wi-Fi view**: filter by real network name; the current connection is pinned at the top of the network menu. When names can't be identified you can still see All networks.
- **Include LAN in totals**: on by default. When off, LAN traffic between a physical adapter's address and a private, link-local or multicast peer is subtracted from totals as an estimate, labelled “LAN excluded · estimate”. Rankings and live speed are unchanged.
- **Disk write alerts**: sustained high writes, hourly and daily budgets per app, with per-app thresholds and On / Pause 1 hour / Mute. Rules run in the collector service, so they keep checking with the panel closed; new alerts appear as Windows notifications and in the alert window with a per-minute write chart for the last hour.
- **Disk health**: reads available NVMe SMART temperature, endurance used, host reads/writes, power-on time and media errors; a disk picker appears when there is more than one disk.
- **Display scaling**: windows, text and controls follow the window's DPI, including DPI changes while running.
- **Language**: follows the Windows display language by default. Choose System default, English or 简体中文 in Settings; it applies immediately.
- **Settings and updates**: launch at startup controls both the tray and the background collector and can be turned off at any time. Wi-Fi identification, LAN in totals, write alerts, daily update checks and language are configurable; when a new version is available you can download, install and relaunch.

## Install, upgrade and uninstall

Installing and upgrading need one UAC approval. The updater only accepts Windows installers from this repository and verifies the release digest, file size and version. The installer stops the old service first, keeps the previous binaries and tries to restore them if the new service fails to install. The statistics database is never replaced with the program files.

Uninstall from Windows "Installed apps". Uninstalling stops and removes the collector service and the login entry, and **keeps your history and its privacy settings**. History lives in `%ProgramData%\FlowCatWindows`, restricted to SYSTEM, administrators and the installing account; the ordinary tray process cannot modify the database. History from the original 0.1 preview is copied on first install; the original files are kept.

The program and installer are not yet signed with a commercial Authenticode certificate.

## How it counts

Network uses ETW TCP/UDP events for IPv4/IPv6 and ignores loopback. Physical adapter totals are sampled independently, so app and proxy rankings do not add up. Totals include both internet and LAN unless you turn LAN off. The LAN-excluded estimate settles each 2-second interval once its late ETW events arrive and clamps download and upload at zero separately; protocol overhead and short connections may remain. The Wi-Fi filter only applies to the Network tab. Periods with no identifiable network name only count toward All networks; no "unclassified" entry is created.

Disk uses physical Disk I/O completion events. Cached reads may produce no physical I/O, and lazy writes may be attributed to System; events that can't be reliably attributed are listed separately instead of being forced onto an app. Different executable paths are counted separately, and helper processes are not yet merged into their parent app. Short-lived processes are resolved to their path when ETW first reports them. Process I/O is not NAND writes, and Windows and macOS count disk activity differently.

Missing disk metrics show as "Not reported". Endurance used can exceed 100% and is not a remaining-life prediction; "No critical warning" only means the SMART critical-warning bits are clear, not that every health metric is fine. SATA/USB SMART is not supported yet.

Write alerts keep settings and the latest 40 alerts in `%ProgramData%\FlowCatWindows\alerts.json`; minute curves stay in the service's memory. Each app gets at most one alert per type per hour, and sampling gaps break the sustained rule instead of being filled in.

Only data observed while the service runs is counted; history from before installation can't be reconstructed. Aggregation happens in memory, is saved every minute and on a normal stop; a sudden power loss can lose the last minute. Multiple adapters/VPN, sleep and long runs still need more real-device testing.

## Development

Install the C++ desktop workload of Visual Studio 2022 Build Tools (with the Windows SDK and CMake), then run:

```powershell
.\build.ps1
```

With Inno Setup 6 installed, build the installer:

```powershell
.\package.ps1 -SkipBuild
```

Output goes to `dist/`. `FlowCat.exe` is the unelevated UI; `FlowCatService.exe` is the separate collector service. They talk over a local named pipe restricted to the installing account and administrators; the client checks the service PID, and IPC accepts no arbitrary file paths or commands.

SQLite is loaded from Windows' `winsqlite3.dll`. JSON uses the bundled nlohmann/json 3.12.0 (MIT); its license is in `vendor/`. Core, persistence, alert and update checks run from the build script; `tests/alerts-integration.ps1` exercises alerts, trends and the LAN estimate against the installed service. `FlowCatPanelPreview.exe` renders every tab and the alert window from `tests/preview-sample.json`; the site screenshots come from it. Real-device records are in [VALIDATION.md](VALIDATION.md).

Licensed under the Apache License 2.0 (0.2.x and earlier were MIT). See [LICENSE](LICENSE) and [NOTICE](NOTICE).
