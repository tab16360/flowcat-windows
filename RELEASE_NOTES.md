# FlowCat for Windows 0.3.0

**English first, with Chinese still built in.** The app follows the Windows display language; choose System default, English or 简体中文 in Settings.

- **Disk write alerts:** sustained high writes, hourly and daily budgets, per-app thresholds, and On / Pause 1 hour / Mute for each app. Rules run in the collector, so they keep checking with the panel closed; new alerts show as Windows notifications.
- **Three tabs:** Network, Disk Activity and Disk Health (Ctrl+1/2/3). Ctrl+, opens Settings; Ctrl+F searches.
- **Trends:** hourly bars for a single day, daily bars for longer periods. Network gains 7 Days; disk history steps through single days. Hourly history starts with this version.
- **Include LAN in Totals:** turn it off to see totals without local network traffic, as a labelled estimate.
- **Rankings:** the value on the right follows the sort; hover a row for ⋯ actions; click a disk row to see its path. Explanations moved behind ⓘ buttons, and a banner shows while recording is paused.
- Short-lived processes are now attributed to their executable instead of a PID.
- FlowCat for Windows is now licensed under the Apache License 2.0.

Upgrading keeps your statistics history. Windows 10 22H2 / Windows 11 x64. Installing needs administrator approval; everyday use does not. Not yet signed with a commercial certificate.

---

# 流量喵 Windows 0.3.0

**英文优先，中文保留。** 界面默认跟随 Windows 显示语言，可在设置中选择“跟随系统 / English / 简体中文”。

- **磁盘写入提醒：** 持续高写入、小时预算、每日预算，支持单应用独立阈值，每个应用可设为“正常 / 暂停 1 小时 / 不再提醒”。规则在采集服务中运行，关闭面板也会检查；新提醒以 Windows 通知显示。
- **三个标签：** 网络、磁盘读写、磁盘健康（Ctrl+1／2／3），Ctrl+, 打开设置，Ctrl+F 搜索。
- **趋势：** 单日按小时、多日按天显示柱状图。网络新增“7 天”，磁盘可逐日查看。小时数据从本版起累计。
- **总量包含局域网：** 关闭后查看扣除局域网的总量，并标注为估算。
- **排行：** 右侧数字随排序变化；悬停出现“⋯”操作；点击磁盘行查看路径。说明收进 ⓘ，暂停时顶部显示提示。
- 短时进程现在按可执行文件归属，不再只显示 PID。
- 开源许可改为 Apache License 2.0。

升级保留统计历史。Windows 10 22H2 / Windows 11 x64。安装需要管理员授权，日常操作无需提权。暂未进行商业证书签名。
