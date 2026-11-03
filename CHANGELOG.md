# 更新记录

## 0.3.0

Synced with FlowCat for Mac 1.6–1.7. English is now the base language; Simplified Chinese stays built in and can be chosen in Settings (System default / English / 简体中文), applying immediately, including dates, CSV headers, notifications and the installer. Licensed under the Apache License 2.0 (previously MIT).

- Disk write alerts: sustained high writes, hourly and daily budgets, per-app thresholds and On / Pause 1 hour / Mute. Rules run in the collector service; new alerts become Windows notifications. A separate window shows rules, per-app settings, a per-minute write chart for the last hour and the latest 40 alerts. Open it from the header bell, the ⋯ menu, a row's ⋯ menu, Settings or the tray.
- Panel: Network, Disk Activity and Disk Health tabs (Ctrl+1/2/3, Ctrl+, for Settings, Ctrl+F to search); hourly bars for one day and daily bars for longer periods; network gains 7 Days; disk can step through single days with ‹ › and a date picker; the current Wi-Fi is pinned in the network menu; the disk picker only appears with more than one disk.
- Include LAN in Totals (⋯ menu, tray menu and Settings): when off, LAN traffic on physical adapter addresses is subtracted as an estimate, aligned to each 2-second interval by ETW timestamp.
- Rankings show the sorted value, highlight the hovered row with a ⋯ menu (Show in File Explorer, Copy Path, Write Alert Settings) and expand disk rows to their path. Explanations moved behind ⓘ buttons; a banner shows while recording is paused; numbers use three significant digits.
- Short-lived processes are resolved to their executable path when ETW first reports them instead of being counted by PID.
- Installer and Start menu names follow the setup language (FlowCat for Windows / 流量喵 Windows); the service is now named FlowCat Collector.
- Hourly buckets and the LAN estimate use new additive tables; existing history and settings stay compatible.

## 0.3.0（中文）

与 macOS 版 1.6–1.7 对齐。英文成为基础语言，简体中文保留，可在设置中选择“跟随系统 / English / 简体中文”并立即生效，日期、CSV 表头、通知与安装器同步切换。开源许可由 MIT 改为 Apache License 2.0。

- 磁盘写入提醒：持续高写入、小时预算、每日预算，支持单应用独立阈值与“正常 / 暂停 1 小时 / 不再提醒”。规则在采集服务中运行，新提醒以 Windows 通知显示。独立窗口展示规则、单应用设置、最近一小时每分钟写入曲线与最近 40 条提醒，可从顶部铃铛、“⋯”菜单、排行行菜单、设置或托盘进入。
- 面板：网络、磁盘读写、磁盘健康三个标签（Ctrl+1／2／3，Ctrl+, 打开设置，Ctrl+F 搜索）；单日按小时、多日按天显示柱状图；网络新增“7 天”；磁盘可用 ‹ › 和日期选择逐日查看；当前 Wi-Fi 并入网络菜单置顶；只有一块磁盘时不显示切换。
- 总量包含局域网（“⋯”菜单、托盘菜单与设置）：关闭后按 ETW 时间戳对齐每 2 秒区间，扣除物理网卡地址上的局域网流量（估算）。
- 排行右侧数字随排序变化；悬停高亮并出现“⋯”菜单（打开位置、复制路径、写入提醒设置），磁盘行点击展开路径。说明收进 ⓘ；暂停时顶部显示横幅；数字统一为三位有效数字。
- 短时进程在 ETW 首次报告时即解析可执行路径，不再按 PID 单列。
- 安装器与开始菜单名称随安装语言显示（FlowCat for Windows / 流量喵 Windows）；服务名改为 FlowCat Collector。
- 小时数据与局域网估算使用新增数据表；原有历史与设置保持兼容。

## 0.2.3

修复重启或显示缩放改变后，标题、卡片与原生控件错位和遮挡。绘制使用窗口实际 DPI，控件、字体、行高、图标和窗口尺寸统一缩放；补齐 WM_DPICHANGED 重排与资源重建。统计历史和服务设置保持兼容。

## 0.2.2

- 设置与暂停改为线稿图标，暂停后切换为播放图标；保留悬浮说明及键盘可访问名称。
- 网络选择器移到“网络 / 磁盘”导航同行右侧，当前连接与时间筛选同行。
- 开机自启动同时控制登录托盘与后台采集，关闭后本次记录继续；升级和重装保留选择。
- 修复首次连接服务前读取空状态导致的异常，并避免图标重绘时重复获取采集锁。

## 0.2.1

- 修复托盘单击重复触发、隐藏状态下右键“设置”没有打开面板的问题；再次启动应用会唤起已有窗口。
- 新增“完全退出”：等待后台保存并停止服务后退出；下次打开恢复服务。
- 采集服务只向安装账户开放启停和查询权限；启动按钮显示真实状态和错误反馈。
- 移除只影响悬浮提示的两个速度开关；将含糊的授权按钮改为明确的系统位置设置入口。
- 对齐 Mac 的网络 / 磁盘导航、磁盘子页、时间分段、进程排行与用量条；分别记住网络和磁盘时间范围。
- 增加托盘入口、隐藏设置页、普通权限启停服务和完全退出的实机回归检查。

## 0.2.0

- Windows 版迁入独立仓库，保留早期 Windows 提交历史。
- 采集拆成 Windows 服务，托盘界面改为普通权限；关闭界面后继续记录。
- 后台服务自动启动，新增登录托盘、每日更新检查和速度提示设置。
- 按真实 Wi-Fi 名称筛选网络；点击当前连接切换，缺少权限时可从设置申请，拒绝后继续查看全部网络。
- 新增 Inno Setup 安装/卸载与首版历史迁移；升级保留数据库，卸载保留历史。
- 更新器校验独立仓库、发布摘要、大小和包内版本，交由安装器替换并重启。

## 0.1.0 开发预览

原始版本位于 macOS 仓库，使用单个管理员进程完成采集与托盘界面。
