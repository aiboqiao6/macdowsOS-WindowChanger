# 本机窗口架构 → 对应软件

## 当前运行版本 · 2026-12-30

[本机启动](out/release-20261230-regions/WindowChanger-DWM.lnk) · [完整包](out/release-20261230-regions/WindowChanger-Verified.zip) · [实测报告](out/framework-pass/regions/report.md) · [203 个入口](out/framework-pass/regions/coverage.md) · [待验条件](out/framework-pass/regions/pending.md)

已合并公共绘制与状态逻辑，增加独立圆角标题框。剩余工作按启动条件分组。先确认应用可正常显示，再按结构差异验证新窗口。以下历史记录保留各自的采样时间和版本。

2026-12-27 更新。先按窗口标题的布局机制分组，同一程序的启动器、主窗和工具窗分开判断。探测、隔离验收、现场绑定分开统计。勾选仅代表该行描述的工作完成。

- [x] 用户和公共桌面共 23 个快捷方式，全部解析，合并 Edge 的两个入口后为 22 款软件。
- [x] 核对 58 条安装记录、169 个开始菜单入口、82 个非框架应用包、174 个快捷方式（含桌面）。来源互相重叠，不相加。
- [x] 补查软件目录、便携版与当前窗口。共收录 907 个 GUI 文件，857 个通过哈希复核。详见[逐项探测明细](窗口架构探测明细.md)。
- [x] 桌面 22/22 款软件已识别窗口框架（100%）。同一软件的其他页面、子窗与工具窗仍按实际布局判断。

## 历史记录 · 2026-12-29 的 title-frame-ready 版本

下文保留各次验收时的状态与链接。当前启用的版本请见上方。

[历史启动项](out/release-20261229-title-frame-ready/WindowChanger-DWM.lnk) · [历史包](out/release-20261229-title-frame-ready/WindowChanger-Verified.zip) · [只读诊断](out/release-20261229-title-frame-ready/TitleCellCheck.zip) · [实测报告](out/framework-pass/title-frame-ready/report.md) · [设备核对](out/framework-pass/title-local-proof/report.md) · [原窗体测试](out/framework-pass/title-local-form/report.md)

2026-12-29 已启用 title-frame-ready。[计算器、商店和 Dolby 实测](out/framework-pass/title-frame-ready/report.md)已核对标题位置与命令。共享外框的临时全宽标题在原启动时限内等待布局稳定。共享外框最大化和还原时按当前可见边缘修正位置。[触控板和指点杆实窗](out/framework-pass/title-frame-insets/report.md)已核对位置、颜色、旧键与命令。WPF 图文向导按可见左缘定位，空间不足或失去命中时交还原关闭键。[原生菜单窗口](out/framework-pass/title-native-client/report.md)保留接管前的客户区尺寸与最大化边距。另见 [Electron 反馈](out/framework-pass/title-electron-feedback/report.md)、[MiaoUI 边距](out/framework-pass/title-miao-frame/report.md)、[Java 原生标题](out/framework-pass/title-java-peer/report.md)及 [WPF 动态页头](out/framework-pass/title-page-layout/report.md)。控制器与修改组件通过正常 UAC 提升，应用保留自身权限。

[本轮登记 15 个窗口](out/framework-pass/title-frame-ready/active-check.log)。ChatGPT、QQ 主窗和两个 Visual Studio 窗口位置对齐，资源管理器豁免。其余 10 个最小化窗口中 5 个待处理。本轮快照未见登记外候选，历史附窗另计。另见[实验实例首次向导接管与交还](out/framework-pass/title-template-edge/report.md)（登录后待验）与[历史附窗记录](out/framework-pass/title-live-row/report.md)。

[QQ 入口](out/release-20261229-title-frame-ready/Launch/QQ.lnk)已纳入。主窗三灯可用，登录窗仅关闭可用，独立聊天窗待验。[此前 12 个实窗](out/framework-pass/title-evidence/report.md)在 150% 下灯心距可见左缘 27、57、87 像素。此前另核对 1 个 Tauri 实窗，三灯相对菜单格的偏差均为零，已恢复最小化。

[166 项入口证据](out/framework-pass/title-page-layout/evidence.md) · [待验条件](out/framework-pass/title-frame-ready/pending.md) · [设备对照](out/framework-pass/title-frame-ready/device.md) · [203 个入口逐项记录](out/framework-pass/title-frame-ready/coverage.md) · [原 201 条路径](out/framework-pass/title-frame-ready/managed-check.log) · [两项新增实窗](out/framework-pass/title-frame-insets/report.md)。历史 28 个入口中 6 项已有指定模式的实窗接管与交还证据，[22 项待验](out/framework-pass/title-page-layout/remaining.json)。其中 [BongoCatUI](out/framework-pass/title-page-layout/report.md)通过配套启动实测，托盘手动打开路径与短暂附窗待验。Dism++ 两个入口共用一个主窗，显示通知到达时已接管，无需补查。其他附窗另计。当前模式只在启动时检查已有窗口，并接收已接入宿主的通知。未接入的程序可使用配套入口或托盘“检查未接管窗口”。无持续桌面事件订阅，尚未实现对所有独立进程的全局 DWM 拦截。

## 历史版本

[标题栏首帧与工具窗](out/framework-pass/title-owner/report.md)记录上一阶段的 WPF、WinForms、Qt 和 Electron 适配。[伪控制台启动转交](out/framework-pass/console-owner/report.md) · [Shell 命令入口](out/framework-pass/shell-links/report.md)

[系统工具窗左侧灯组](out/framework-pass/tool-row/report.md)为前版。固定和可调工具窗使用原有小标题空间，可调窗顶部浅色带已修复。150% 下实测两种灯心距左缘 27、57、87 和 26、56、86 像素。3 个现场可见窗口均为 27、57、87 像素。[待验分组](out/framework-pass/tool-row/framework-map.md)含 29 个 GUI 入口和 19 个控制台入口。

[NetUI 原生标题栏左缘校正](out/framework-pass/document-edge/report.md)为前版。文档主窗原有 2 像素偏差已消除。150% 下三组文档的 19 次布局检查及 3 个现场可见窗均为 27、57、87 像素。[待验分组](out/framework-pass/document-edge/framework-map.md)含 29 个 GUI 入口和 19 个控制台入口。

[固定模态弹窗边框](out/framework-pass/modal-rim/report.md)为前版。弹窗恢复 694×251，三灯已在原行最左侧，5 个现场可见窗横坐标为 27、57、87 像素。NetUI 文档主窗还有 2 像素偏差。[待验分组](out/framework-pass/modal-rim/framework-map.md)含 29 个 GUI 入口和 19 个控制台入口。

[原标题栏主题同步](out/framework-pass/palette-batch/report.md)为前版。六组配色与八项回归通过，5 个现场可见窗横坐标为 27、57、87 像素。Git CMD 终端转交已核实。[待验分组](out/framework-pass/palette-batch/framework-map.md)含 30 个 GUI 入口和 19 个控制台入口。

[标题栏边缘与配色](out/framework-pass/print-rim/report.md)为前版。五组配色、VCL 原行与正文检查通过。150% 下五个现场可见窗口的灯心距可见左缘均为 27、57、87 像素。[待验分组](out/framework-pass/print-rim/framework-map.md)含 30 个 GUI 入口和 20 个控制台入口。

[经典窄框和启动模态窗](out/framework-pass/frame-lifetime/report.md)为前版。150% 下五个现场可见窗口的三灯距原标题栏可见左缘均为 27、57、87 像素。VCL 可见边框保持 694×525，启动弹窗保留灰灯和取消操作。[待验分组](out/framework-pass/frame-lifetime/framework-map.md)含 30 个 GUI 入口和 20 个控制台入口。

[XAML 单行标题](out/framework-pass/command-ownership/report.md)为前版。150% 下五个现场可见窗口的三灯距原标题栏可见左缘均为 27、57、87 像素。单行实窗保持 3804×117，保留设置菜单与原关闭权限。[待验分组](out/framework-pass/command-ownership/framework-map.md)含 30 个 GUI 入口和 20 个控制台入口。

[固定窗菜单与从属选择框](out/framework-pass/panel-edges/report.md)为前版。150% 下五个现场可见窗口的三灯距原标题栏可见左缘均为 27、57、87 像素。系统固定窗客户区保持 1098×757，正文和控件不变。[待验分组](out/framework-pass/panel-edges/framework-map.md)含 31 个 GUI 入口和 20 个控制台入口。

[固定 VCL 窗体](out/framework-pass/frame-review/report.md)为前版。原标题栏左端三灯在 150% 下距可见左缘 27、57、87 像素。实窗正文与控件保持一致，经典窄框可见宽高仍分别增加 2、1 像素。[待验分组](out/framework-pass/frame-review/framework-map.md)含 31 个 GUI 入口与 20 个控制台入口。

[图形分页与固定对话框](out/framework-pass/picture-row/report.md)为前版。现有标题栏左端三灯在 150% 缩放时距可见左缘为 27、57、87 像素。四类实窗均保留原外框和客户区尺寸。[待验分组](out/framework-pass/picture-row/framework-map.md)列出 31 个 GUI 入口和 20 个控制台入口。

[winit 与固定报表](out/framework-pass/winit-client/report.md)当时已启用。五个现场窗口的三灯距 DWM 可见左缘 27、57、87 像素。winit 的 15 组尺寸与原生一致。固定报表保留 1100×633 可见框和四个业务菜单。[待验分组](out/framework-pass/winit-client/framework-map.md)区分 32 个 GUI 入口及 20 个控制台入口。

[固定向导与 GLFW](out/framework-pass/fixed-bounds/report.md)当时已启用。保留原标题栏，五个现场窗口在 150% 缩放下的灯心距可见左缘为 27、57、87 像素。向导保持 872×733，GLFW 通过 102 项检查。[52 个待验入口](out/framework-pass/fixed-bounds/framework-map.md)按框架列出证据及缺口。

[SFML 2 原生绘图框](out/framework-pass/sfml-frame/report.md)当时已启用。沿用原标题栏，五个现场窗口在 150% 缩放下的灯心距可见左缘为 27、57、87 像素。SFML x64 隔离测试通过 38 项。[52 个待验入口](out/framework-pass/sfml-frame/framework-map.md)按框架列出证据及缺口。

[系统向导边缘修复](out/framework-pass/page-rim/report.md)当时已启用。保留原标题栏，150% 下五个现场窗口的三灯中心距可见左缘为 27、57、87 像素。向导可见框仍有扩展，两侧 5530 个采样点色差已消除。[52 个待验入口](out/framework-pass/page-rim/framework-map.md)按框架归类。

[固定框与 XAML 岛](out/framework-pass/fixed-owner/report.md)已启用。150% 下五个现场窗口和三个新增实窗的灯心距可见左缘均为 27、57、87 像素。[仍缺实窗记录的 52 个入口](out/framework-pass/fixed-owner/framework-map.md)已按框架分组。系统向导的边缘变化已在后续版本核验。

[最左侧灯位与 DPI 校正](out/framework-pass/managed-edge/report.md)当时已启用。150% 缩放下五个现场窗口和三个新开窗口的灯心距可见左缘均为 27、57、87 像素。[当时尚缺实窗记录](out/framework-pass/managed-edge/remaining.md)共 55 项。

[可见左缘和边框刷新](out/framework-pass/frame-rebind/report.md)当时已启用。五个现场窗口均为 27、57、87 像素，含保持打开的 Visual Studio。隔离实窗复核状态切换和命令恢复。[仅核验目标](out/framework-pass/frame-rebind/remaining.md)共 56 项。

[静态 Qt 向导](out/framework-pass/qt-wizard/report.md)已启用，窄窗红灯保持左侧间距。绘图客户区直接读取一致，离屏打印仍有差异。[仅核验目标](out/framework-pass/qt-wizard/remaining.md)共 57 项。

[绘图窗口正文起点](out/framework-pass/drawing-origin/report.md)已修复，离屏首行仍有色差。[仅核验目标](out/framework-pass/drawing-origin/remaining.md)共 57 项。

[系统选择框与 VCL 固定窗](out/framework-pass/picker-slots/report.md)已启用，复核缩放、灰灯禁用及撤销。[仅核验目标](out/framework-pass/picker-slots/remaining.md)共 58 项。

[自绘对话框与非激活输入面板](out/framework-pass/panel-color/report.md)当时已启用。两类均使用原标题栏最左侧，已核对焦点、帮助、正文上沿和撤销。[仅核验目标](out/framework-pass/panel-color/remaining.md)共 58 项。

[WebView 独立三键标题栏](out/framework-pass/webview-caption/report.md)当时已启用。原标题栏最左侧三灯、搜索区和撤销已核对。[仅核验目标](out/framework-pass/webview-caption/remaining.md)共 60 项。

[WinUI 单桥标题栏](out/framework-pass/single-bridge/report.md)当时已启用。红绿灯位于原行最左侧，图标移至原第一键，搜索框位置不变。[仅核验目标](out/framework-pass/single-bridge/remaining.md)共 61 项。

[系统对话框三灯与共享外框内弧](out/framework-pass/stock-frames/report.md)当时已启用。20 种原始模板隔离回放通过，异色标题实窗已核对。[仅核验目标](out/framework-pass/stock-frames/remaining.md)共 63 项。

[共享外框整宽文字标题](out/framework-pass/shared-label/report.md)当时已启用。异色按钮区和同色标题两种实窗均通过图文、原键和正文上沿检查。[仅核验目标](out/framework-pass/shared-label/remaining.md)共 63 项。

[保留自绘页头圆角](out/framework-pass/page-corners/report.md)当时已启用。原图文移动后内容一致，右侧边框和圆角像素已核对。[仅核验目标](out/framework-pass/page-corners/remaining.md)共 65 项。

[固定选项卡和自绘页头](out/framework-pass/page-insets/report.md)当时已启用。已修复正文偏移和禁用绿灯，页头右上角待收窄。[仅核验目标](out/framework-pass/page-insets/remaining.md)共 65 项。

[合成标题颜色和短标题子窗](out/framework-pass/composition-color/report.md)当时已启用。已核对截图工具的标题同色、商店左侧图文让位和原三键命中。[仅核验目标](out/framework-pass/composition-color/remaining.md)共 67 项。

[系统标题与 XAML 内容桥](out/framework-pass/package-frames/report.md)阶段已完成。该阶段的上沿色差已在后续版本中修复。[仅核验启动目标](out/framework-pass/package-frames/remaining.md)共 70 项。

[双页面固定系统框](out/framework-pass/paired-body/report.md)当时已启用。实窗恢复禁用灰灯和正文边距，顶边细痕待核对。[仅核验启动目标](out/framework-pass/paired-body/remaining.md)共 72 项。

[WPF 原行重绘与系统框](out/framework-pass/client-print/report.md)当时已启用。实窗离屏旧标题和 4 像素正文偏移已修复。双页面固定框仍有第三槽缺失。[仅核验启动目标](out/framework-pass/client-print/remaining.md)共 73 项。

[固定窗口、系统选择框和 WPF 四键组](out/framework-pass/managed-entry/report.md)当时已启用。固定向导的第三灯按原权限禁用，系统选择提示保留默认动作。另有离屏重绘和 4 像素正文偏移待处理。[仅核验启动目标](out/framework-pass/managed-entry/remaining.md)还有 73 项。

[Chromium Views 原标题行](out/framework-pass/client-roles/report.md)当时已启用。本机抽查仅三个新键可调用，旧三点可拖动，灯心距左侧 27、57、87 像素。[待验入口](out/framework-pass/client-roles/remaining.md)仍有 79 项。

[MaterialSkin 自绘状态栏](out/framework-pass/material-row/report.md)当时已启用。复用现有状态栏最左侧，85 项框架检查通过。累计 34 份历史隔离记录，[仅核验目标的入口](out/framework-pass/material-row/remaining.md)有 79 项。

[多组选项窗和固定报表对话框](out/framework-pass/managed-surfaces/report.md)当时已启用。固定报表实窗三灯位于原行最左侧，15 个控件位置不变，4 个菜单命中。累计 34 份隔离记录，[仅核验目标的入口](out/framework-pass/managed-surfaces/remaining.md)有 79 项。

[固定菜单窗、任务对话框与属性页](out/framework-pass/command-surface/report.md)当时已启用。三灯位于原行最左侧，71 个原控件布局保持。累计 33 份隔离记录，[仅核验目标的入口](out/framework-pass/command-surface/remaining.md)有 80 项。

[原生选择框与 DirectUI 向导](out/framework-pass/command-rows/report.md)当时已启用。三灯沿用原行最左侧，65 个控件位置、尺寸保持，WPF 模态框撤销后关闭键高度已恢复。累计 31 份隔离记录，[仅核验目标的入口](out/framework-pass/command-rows/remaining.md)有 82 项。

[WPF 和 WinForms 固定窗](out/framework-pass/frame-body/report.md)当时已启用。最左侧共用原标题行，宽窗保留两颗禁用灯。累计 28 份隔离实窗记录，[仅核验目标的入口](out/framework-pass/frame-body/remaining.md)有 85 项。

[固定窗适配](out/framework-pass/fixed-modal/report.md)当时已启用。三窗左侧灯心 27、57、87 px，正文与 48 个直属控件保持原位，DWM 可见边距有变化。[待验入口](out/framework-pass/fixed-modal/remaining.md)共 88 项。

[Qt 与 NetUI 帮助窗](out/framework-pass/frame-survey/report.md)当时已启用。三灯位于原标题栏最左端，保留独立帮助，窄窗自动收起禁用灯。新增两份帮助窗和一份 MDI 阶段实窗记录。[仅核目标](out/framework-pass/frame-survey/remaining.md)的入口有 91 项。

[PageHeader 原行适配](out/framework-pass/page-header/report.md)当时已启用。灯组排在返回键和图标前。两种架构的 5 组框架测试共通过 119 项检查。发布时[仅核启动目标](out/framework-pass/page-header/remaining.md)的入口有 94 项。

[功能区与浮窗左对齐](out/framework-pass/ribbon-origin/report.md)当时已启用。三灯排在应用图标和快速访问命令之前，最大化撤销恢复原布局。两种架构各通过 727 项阶段检查。[仍缺实窗记录](out/framework-pass/ribbon-origin/remaining.md)的入口为 94 项。

[保留原正文上沿并补齐禁用灯槽](out/framework-pass/native-origin/report.md)当时已启用。原生菜单、固定弹窗、滚动文本和 MDI 复用原标题空间，修正滚动条上方的白边。双架构各通过 17 组测试。[本阶段实窗分级](out/framework-pass/native-origin/route-audit.md)区分本版实窗、阶段样本及仅核入口。

[灯色与命令同步](out/framework-pass/lamp-state/report.md)当时已启用。窗口禁用时三灯变灰，单个命令失效时只改变对应灯色，最大化与还原使用同一灯槽。x64 与 Win32 隔离测试通过。

采色回退已在原灯槽提供三个原生无障碍按钮。144 DPI 实测位置为 27、57、87 像素，旧三键命中标题拖动。[实窗只读核验](out/framework-pass/lamp-state/final.log)仍发现 4 个 Chromium 私有按钮节点报告支持调用，未执行旧命令。

[Qt 5.15.2 系统标题](out/framework-pass/qt-inset/report.md)主窗和固定弹窗已保留原内容上沿。144 DPI 实窗的菜单和弹窗内容均从第 45 像素开始，主窗三灯中心距左缘 27、57、87 像素。撤销后两窗顶部像素与原图一致。

采色回退已按主指针和实际灯槽处理触控消息，移动后的标签支持拖出与释放。双架构隔离消息测试通过。现场 144 DPI 下首灯距原行左缘 27 像素。物理触屏和跨屏仍待验证。

[Qt 6.8.3 实窗](out/framework-pass/qt-683/report.md)已验证原行最左侧三灯。144 DPI 下灯心为 27、57、87 像素，原三键点击无效，绿灯切换最大化、黄灯最小化、红灯关闭主窗。撤销后顶部 120 行像素与原图一致。

采色覆盖和独立拖动区已停用系统标题的旧命令。[同权限实测](out/framework-pass/measured-access/after-admin.log)中 7 窗的标题子项均为零。[终端实窗](out/framework-pass/measured-access/live-drag/result.json)灯心距客户区左端 27、57、87 像素。应用私有自动化与系统标题分开记录。

WPF 紧凑布局已统一 8 DIP 前置留白，复用原标题空间。标准框、缩放手柄、搜索及嵌入视图共通过 [270 项检查](out/framework-pass/wpf-leading/report.md)。[WPF 实窗](out/framework-pass/wpf-leading/live-wpf/result.json)在 144 DPI 下灯心为 27、57、87 像素。见[启动目标及证据分级](out/framework-pass/lamp-state/route-audit.md)。

Win32 MDI 空工作区已验证原菜单、三灯位置、拖动命中和卸载恢复。WPF 标题网格首灯保留 8 DIP 内边距，原菜单与编辑区域仍由框架排版。固定尺寸网页标题的连续两键已按实测边界替换，保留左侧图标和原行拖动。网页主窗新启动时会补查一次迟到的同线程附窗。旧版网页分栏布局的三灯已移到侧栏顶部。图标上方有足够拖动空间时仅裁减按钮透明留白。Windows Forms 顶层直接命令和混合菜单沿用原生菜单行。启动时会复核标准模态弹窗的归属。可移动菜单按 DWM 可见左缘留位，切换 DPI 时暂停旧输入映射。采色回退在窗口移动、隐藏重显、失活及显示变化时取消过期按压。固定模态边框与镜像红灯裁切已修正。301 复用原非客户区，[模态与缩放测试](out/framework-pass/menu-aligned/ctest.log)及 [VCL 双 DPI 测试](out/framework-pass/dialog-edge/aligned.log)通过。[同进程重显](out/framework-pass/reshow/report.md)和 [32 位模态撤销](out/framework-pass/menu-aligned/restore-x86/popups.jsonl)已验证。Git GUI 与 gitk 已核对真实主窗接管及还原。

原生菜单的首灯留白已扣除 DWM 可见边框。144 DPI 下普通、最大化和还原三种状态的[实测中心](out/framework-pass/native-border/help-host.log)均为 27、57、87 像素。已补本地帮助文档、虚拟化套件和 Windows Installer 的启动路径，详见[原快捷方式对照](out/framework-pass/press-reset/shortcuts.md)。

[侧栏验证](out/framework-pass/web-leading/report.md)已通过。lamp-state 控制器已启用，切换快照中验收范围内 8 个窗口已接管。图标行及带侧栏的 Vue 行以窗口最左端为起点。Qt Quick 单灯、双灯、三灯和镜像布局均从左端连续排布。最小化 Chromium 窗口首次后台恢复接管通过。原行适配的灯组排在图标、导航、菜单和标签之前。常规灯直径 12 DIP，中心距 20 DIP，首灯中心距左边缘 18 DIP。[旧皮肤主窗](out/framework-pass/skin-input/report.md)和 Electron 叠加标题在 150% 显示时均实测为 27、57、87 像素。只有关闭命令的浮窗保留单红灯。参见[原生菜单与分栏](out/framework-pass/edge-inset/report.md)、[浮动工具窗与启动画面](out/framework-pass/existing-pane/report.md)和[标签栏](out/framework-pass/first-controls/report.md)。

控制器启动时检查一次，不订阅桌面窗口事件。已接入宿主可转发 DWM 调用，其他新窗口仍需[启动入口](out/release-20261228-native-origin/Launch/)或显式接管。303 覆盖原键并拦截指针输入，内部自动化命令及无障碍坐标可能保留。163 个启动目标和 198 个快捷方式已核对，尚未全机验收。

完整 Flutter 单关闭键面板已在 150% 缩放下核验。红灯中心距可见面板左端 27 像素，原键区域在父窗与子视图均为标题命中。测试设置窗已通过新红灯关闭。

带相邻工具键的 Flutter 面板已验证原行左端红灯。150% 缩放下灯心距可见左缘 27 像素，工具键保留，发布入口重开及红灯关闭通过。参见[桌面入口与实窗证据](out/framework-pass/lamp-state/desktop-evidence.md)。

普通入口已支持由同目录直接子进程承载的原生向导。播放器首次向导已核验原键禁用、原行红灯位置和关闭命令，未提交设置。

WinUI 3 扩展标题已修正原行灯心、上沿色带和缩放命中。Material 独立拖动区已按原总宽更新主题，未重启服务。

Electron 与 Solid 标题槽只在已有顶栏显示红绿灯，已移除额外启动行。并排副本主窗、副窗、重载和无标题槽状态已验证。

Windows.UI.Xaml 搜索行已按实际标题岛测量，任务管理器在 150% 下灯心距岛左缘 27、57、87 px，原键隐藏且禁用。

Qt Widgets 已统一水平标题行的左侧留白，复合行扣除宿主原边距，垂直停靠栏保留原宽。

Avalonia 导航、对话框、镜像编辑器均已按圆点和实际点击中心核对。150% 缩放下三灯中心为 27、57、87 px。

NetUI 文档原行实测已通过。150% 缩放下，红绿灯在快捷命令与图标之前，距内容左缘 27、57、87 px，直径 18 px。镜像文件页、阅读模式交还和原按钮恢复均已验证。

MFC 功能区与文档标题已统一原行 8 DIP 留白。普通、镜像、主框架及文档命令经两种缩放验证，六组共通过 585 项检查。

## 历史采色版本

[采色回退记录](out/framework-pass/contour/report.md) · [独立发布包](out/release-20261227-sampled/WindowChanger.zip)

在 sampled 包中，x64 开启 STYLER_SAMPLED_CAPTIONS。原布局无法隐藏关闭键时，QQ 和微信登录窗可用单红灯和采色覆盖层。旧位置鼠标点击已拦截，应用内部无障碍命令仍可能存在。登录后的主窗未验收。任务管理器圆角和边框、资源管理器按钮尺寸见实机记录。此项单独验收，与 row 版本范围分开。

## reserved 历史运行记录

[reserved 版本](out/framework-pass/reserved/report.md)已启用。301 新增系统三键通用留位，Electron 已接入的渲染器支持混合业务标题。版本切换后设置经手动重新接管。设置的外框 263 和导航栏 262 协同工作，原右侧三键位置均返回拖动命中。三灯沿用原无障碍对象，仍未达到旧对象完全禁用的要求。任务管理器 296 在重开后通过最大化、还原和最小化测试。无桌面事件订阅模式下可从[本机快捷方式](out/release-20261227-reserved/README.md)打开这两个窗口。QQ、微信、Edge、ChatGPT 和 NTLite 仍未接管。

## dispatch 历史版本

[运行包](out/release-20261227-dispatch/WindowChanger.zip) · [五项实测及局限](out/framework-pass/dispatch/report.md) · [桌面窗口核对](out/framework-pass/dispatch/owner-report.md)

XAML 在宿主查询权限后复核标题归属，终端黄灯实测可最小化。Qt 内嵌 MMUI 的自绘标题已与标准弹窗分开识别。五个重点目标中资源管理器已接管，设置、QQ、微信和 Edge 尚未通过。8 个窗口恢复接管登记，未达到全机验收标准。

## 历史合并与实机验收

[fusion 历史包](out/release-20261227-fusion/WindowChanger.zip) · [历史适配器去向](out/framework-pass/fusion/lineage.md) · [实机结果](out/framework-pass/fusion/report.md)

合并直接 Grid 导航标题和 Electron 语义三键，DWM 链接转发覆盖已接入的框架 DLL。原有 8 个窗口恢复接管登记。五项重点窗口中，资源管理器已接管，设置、QQ、微信和 Edge 仍缺少原命令与布局交接。

## 独立导航与多栏标题

[历史运行包](out/release-20261227-rail/WindowChanger.zip) · [核验记录](out/framework-pass/rail/report.md) · [实机窗口](out/framework-pass/rail/desktop.json)

296 已通过独立返回键分支的首显测试，Electron 多栏标题通过隔离测试。资源管理器由 301 接管。设置、Edge、QQ 和微信仍未接管。DWM 转发限于已链接的宿主。

## 2026-12-27 01:34 可见页面与返回键容器（UTC+8）

[历史运行包](out/release-20261227-core-live/WindowChanger.zip) · [核验记录](out/framework-pass/core-live/report.md) · [实机窗口](out/framework-pass/core-live/desktop.json)

296 已通过嵌套返回键容器自动首显。CoreWindow 支持在原页面显示后接入。Chromium Views 源码补丁修正了禁用按钮的系统命中。x64 14 组、Win32 1 组通过。两个资源管理器窗口已接管。设置、Edge、QQ、微信仍未接管。历史 v11 设置记录使用原按钮重绘，本次未复用该路径。

## 2026-12-27 00:53 标题命令与撤销（UTC+8）

[历史运行包](out/release-20261227-title-access/WindowChanger.zip) · [核验记录](out/framework-pass/title-access/report.md) · [实机窗口](out/framework-pass/title-access/desktop.json)

九处原生标题响应已合并。x64 八组、x86 一组测试通过。资源管理器两个窗口已接管。设置、Edge、QQ、微信缺少可用的标题布局控制入口，仍未接管。

## 2026-12-27 00:45 资源管理器原标题命令（UTC+8）

[当时运行包](out/release-20261227-ribbon-access/WindowChanger.zip) · [验收记录](out/framework-pass/ribbon-access/report.md) · [实机窗口](out/framework-pass/ribbon-access/desktop.json)

两个现有资源管理器窗口和一个新窗口均已自动接管。旧标题无可调用命令，新三灯均可调用。设置、Edge、QQ、微信仍未接管。双架构包包含 MSVC 链接期 DWM 接口，仅影响已接入的宿主。

## 2026-12-27 00:08 桌面 XAML 导航标题（UTC+8）

[运行包](out/release-20261227-xaml-back/WindowChanger.zip) · [核验记录](out/framework-pass/xaml-back/report.md) · [实机状态](out/framework-pass/xaml-back/after.json)

双架构已启用。Qt 复合标题和桌面 XAML 导航标题均已通过独立窗口自动首显。五个目标中已接管文件资源管理器。设置的跨进程外壳、Edge 的 Views、QQ 合成标题和微信 MMUI 仍未接管。DWM 转发只覆盖已接入的调用点。

## 23:41 历史部署

- [x] [retired 版](out/release-20261226-retired/WindowChanger.zip)正常替换 five 版，控制器及双架构宿主[已启动](out/framework-pass/retired/retired-switch.log)。原按钮输入与边框颜色分别恢复。[首显和撤销](out/framework-pass/retired/lifecycle.log)93 项通过。
- [x] 文件资源管理器两个工作窗口[原键隐藏并禁用](out/framework-pass/retired/verified.json)，[独立窗口](out/framework-pass/retired/exposed.log)正常、最大化均未在抽样处发现白边。
- [ ] [重点剩余项](out/framework-pass/paired/report.md)为设置旧动作禁用、Edge Views、QQ 合成页面、微信 MMUI。仅在真正让出标题位置且原命令可用时才算接管。

## 22:47 历史部署

- [x] [desktop 版控制器和双宿主](out/framework-pass/vs-peer/runtime.json)已运行。301 紧凑编辑器和 283 的[现场核对](out/framework-pass/README.md)通过。发布包增加 [DWM 目标级转发](demos/window-styler/WindowChangerDwm.cmake)。
- [x] [首显测试](out/framework-pass/vs-peer/caption-contract.log)覆盖有三键、无键和切换边框。旧版[扩展诊断](out/framework-pass/vs-peer/desktop-final.log)仍有 22 项失败，包含隐藏期布局未提前完成。
- [ ] [当前候选](out/framework-pass/vs-peer/owner-report.md)共 12 窗，7 窗有绑定标记，终端有替代键结构，任务管理器有布局证据，3 窗仍需宿主。控制器仍订阅创建事件。01、02、14、30、31 尚无通用自动路径。

## 21:25 历史部署

- [x] WinForms 283 固定窗、工具窗和可缩放窗的自动首绘与恢复通过，已部署 [forms 运行包](out/release-20261226-forms/README.md)。
- [ ] [当时的候选](out/framework-pass/forms/owner-report.md)仍有两个需宿主，一个最小化未确认。已登记或仅有边框标记的窗口不计入直接绑定。

## 21:18 现场复核

- [x] 双架构 titles 版已启用，258 工具窗边框标记已补齐。详见[核验记录](out/framework-pass/README.md)。
- [ ] 解决 01、02、14、30、31 组宿主布局依赖，以及其他组仍未覆盖的自绘标题。对照[现场报告](out/framework-pass/titles/owner-report.md)区分登记、挂载与可操作状态。

## 19:49 自动接管与 DWM

- [x] 两种架构的运行包已启用 14 项 x64 和 6 项 x86 注册。已核对[最终归档](out/release-20261226-dwm/WindowChanger-checks.json)和[本机入口](out/framework-pass/links.json)。
- [x] [首次显示自动接管](out/framework-pass/automatic.log)、[主题刷新与边框恢复](out/framework-pass/theme-composition.log)、[Terminal 原键失效](out/framework-pass/island-admin.json)通过。
- [x] 05 合作 Electron 宿主的[构造与子窗测试](out/framework-pass/electron.json)通过。
- [ ] [20:45 桌面](out/framework-pass/ribbon/owner-report.md)有 6/8 直接绑定。终端最小化仅登记，05 原生叠加仍需宿主布局。DWM 转发只覆盖已接入的调用点。

## 31 组窗口架构 -- 对应本机软件

桌面探测 22/22（100%）。18:36 现场直接绑定 5/11（45.45%），结合终端先前结构与任务管理器专项为 7/11（63.64%）。全机尚未完成验收。

至少一种位数有自动接入路径的架构为 26/31（83.87%），其中 x64 为 25/31，x86 为 20/31。只覆盖符合条件的布局。独立入口、构建模板和探测命中不计作现场绑定。

- 01 Tauri 整行 -- CC Switch 的 Linux 标题模板，本机 Windows 入口归 03（需宿主）
- 02 Tauri 独立区 -- Clash Verge 的自绘模式，已更新主题，未重启服务（需宿主）
- 03 Tauri 系统框 -- CC Switch、Clash Verge 的系统框模式，前者已现场绑定（x64、x86）
- 04 Chromium Views -- Chrome、Microsoft Edge，Chrome 普通和拥挤标签已验证最左侧布局。Chromium 150/160 源码片段和补丁回退通过（x64、x86）
- 05 Electron -- 123云盘、迅雷便携版、OpenCode、Visual Studio Code 有独立入口。ChatGPT 已验证，迅雷桌面安装版副本已验证主窗和附窗，QQ 主窗及登录窗已通过[实窗测量](out/framework-pass/title-compact/report.md)
- 06 CEF Views -- 心情助手维护目录中的 cefwin32，未确认独立主窗（x64、x86）
- 07 WebView2 -- Windows 备份、商店、照片、计算器、Office 等嵌入页面（x64、x86）
- 08 Shell DirectUI -- 文件资源管理器、控制面板、Windows 工具，含可见功能区的窗口另看 13（x64、x86）
- 09 Win32 -- Everything、VMware Workstation Pro、7-Zip、注册表编辑器等。易语言 WTWindow 固定分页主窗已验证，其他自绘布局待核
- 10 Win32 MDI -- Microsoft Query 空工作区已确认，文档合并使用隔离测试（x64、x86）
- 11 控制台 -- 命令提示符、PowerShell、Git CMD 等，Windows 终端另看 15（x64、x86）
- 12 MFC -- Bandicam Portable、经典 MMC 工具，静态 BCG Ribbon 已验证最左侧位置和撤销（x64、x86）
- 13 Windows Ribbon -- 文件资源管理器可见功能区，301 系统图标槽已现场接管，[新窗自动接管和三灯命令](out/framework-pass/five/live.log)通过。
- 14 Windows.UI.Xaml -- Windows 设置、商店版计算器、Dolby Audio Premium 等。设置的匹配版本已接管，计算器已验证原行移位和最大化
- 15 XAML Islands -- 任务管理器、Windows 终端、Photos (Preview) 桌面岛。任务管理器三键专项通过（x64、x86）
- 16 WinUI 3 -- 商店版记事本已验证标签原行让位和最大化，画图、照片、实时字幕、WSL Settings、MicaForEveryone（x64）
- 17 WPF -- Visual Studio 2022、Blend、Universal x86 Tuning Utility 等（x64、x86）
- 18 Windows Forms -- Spreadsheet Compare、IIS 管理器、MultiPoint Log Collector、Optimizer 等（x64、x86）
- 19 Avalonia -- 未发现当前已安装的明确主程序（x64）
- 20 Qt Widgets -- Qt Assistant、Designer、Linguist、Qt Creator、Qt Design Studio、CMake GUI 等。微信 MMUI 待接入，登录窗第二项为网络代理设置，须保留（x64）
- 21 Qt Quick -- AMD Software、Qt Creator、Qt Design Studio 的混合模块，不能据此认定主标题归 Quick（x64）
- 22 VCL -- Dev-C++、UltraISO Portable、Resource Hacker（x64、x86）
- 23 DuiLib -- 华为手机助手 HiSuite（x64）
- 24 TXGui -- QQ音乐（x86）
- 25 NetUI -- Word、Excel、PowerPoint（x64）
- 26 JVM -- JDK 21 和 Android JDK 8 的 JConsole，均有独立入口（x64、x86）
- 27 Flutter -- 微信输入法、AI 录音笔、隔空传送共用入口（x64、x86）
- 28 Tk -- Python IDLE、Git GUI、gitk、wish（x64、x86）
- 29 Iced -- huawei-pc-manager-bootstrap（x64、x86）
- 30 MiaoUI Lite -- DWMBlurGlass 两份并排副本（需宿主）
- 31 WMS -- 旧版 Windows Media Player，三视图控件和首次设置向导通过。独立播放器待首次设置（需宿主）

## 本轮适配

- [x] 05 Electron / Vue 2 内联消息框、无标题确认框与全窗关闭槽 -- 迅雷便携版。新增[书签](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/inline1/inline-title.png)、[取消确认](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/inline1/inline-cancel.png)与[资料编辑](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/plain1/fullscreen-close.png)。[内联窗](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/inline1/report.log)和[全窗](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/plain1/report.log)在 Electron 22 隔离样窗通过首显、原目标点击、缩窄、样式重建、重载、撤销及正文位置核对。[26 项反例](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/negative-final.log)排除菜单、业务事件、命令混用及重复结构。按 [6 个页面](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/stage5/captions.json)构建[并排副本](out/release-20261226-inline/Electron%20Vue%20Font%20-%20WindowChanger.lnk)，[764 文件读回](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/copy-inline.log)。未执行账号和下载逻辑，桌面安装版未接入。
- [x] 20 Qt Widgets 公共插件 -- Qt Design Studio 精简套件 6.8.7。[正式包隔离样窗](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/compat/commands/msvc2022_64/result.log)通过主窗三键、关闭拦截、菜单、文档、面板重显、换肤、工具窗与对话框命令及重新绑定。
- [x] 04、05、14 标题所有者探测 -- Edge、ChatGPT、Windows 设置。[18:36 现场](demos/window-styler/out/device-1226/rollout/owner-live.md)分别确认 Views 兄弟节点、文档外叠加、跨进程标题。QQ 仍无法细分。29 窗、22 种签名，11 个候选中 5 个直接绑定（45.45%）。终端处于最小化，结合[此前结构](demos/window-styler/out/device-1226/rollout/vue-font-live.md)及[同一任务管理器窗口专项](demos/window-styler/out/device-1226/rollout/fresh-probe.log)合计 7/11（63.64%）。这三项新识别均未计入适配。
- [x] [更新包](out/release-20261226-inline/WindowChanger.zip)与[本机入口](out/release-20261226-inline/) -- [1,517 项](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/ship-inline.log)和[33 个启动入口](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/inline-links.log)通过。原生宿主和主控不变，未重启。自动接入条件仍为 25/31（80.65%）。
- [x] 13 Windows Ribbon -- 文件资源管理器。[系统图标槽实测](out/framework-pass/ribbon/validation.log)已通过。先前的[隔离 SDK 试验](demos/window-styler/out/device-1226/rollout/host-gap/ribbon-dynamic/test.log)在快速访问栏插入未声明命令后集合有变，但属性返回 0x80004005，未生成可用按钮，已撤销。[额外菜单行](demos/window-styler/out/ribbon13/menu-probe/test.png)会下移功能区，未采用。

- [x] 05 Electron / Vue 2 字体图标行与单键标题槽 -- 迅雷便携版。按渲染函数和样式匹配主窗、BT、新建任务和预创建任务 [4 页](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/stage2/captions.json)。保留外层链接与内层图标处理器。[隔离测试](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/check1/report.log)首显、四次点击、缩窄、重建、重载、撤销及正文布局通过。[主窗](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/check1/font-strip.png) · [所属窗](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/check1/dialog-slot.png)。[并排副本](out/release-20261226-vue-font/Electron%20Vue%20Font%20-%20WindowChanger.lnk) [764 个文件读回](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/copy.log)，只向样式表追加规则。未执行账号和下载逻辑。桌面安装版资源非标准 ASAR，单列待接入。
- [x] 20 Qt Widgets 公共插件 -- Qt Design Studio 精简套件 6.8.7。仅启动插件复用 6.4.1 MSVC 公共 ABI，私有布局路径不变。[Designer 实机隔离](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/compat/probe.log) 主框首绘通过，6 块面板、1 个文档已有灯组。4 块面板记录到首绘，另 2 块尚未绘制。[同套件 7 个入口](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/compat/scan.log)匹配。
- [x] 02 Tauri 独立拖动区和 Material UI -- Clash Verge。单键须有标题或对话框语义，排除工具栏、带标记和菜单的业务键。[隔离验证](demos/window-styler/out/tauri-title/material-20261226-181303.log)通过。[更新主题](demos/window-styler/out/device-1226/rollout/host-gap/tauri/install-guard.log)其余配置逐字节不变，未重启服务。实际重载时机由宿主决定。
- [x] 18:26 本机部署 -- [发行包](out/release-20261226-vue-font/WindowChanger.zip) · [主控](out/release-20261226-vue-font/WindowChanger/WindowStyler.exe) · [本机入口](out/release-20261226-vue-font/)。[1,517 项](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/ship.log)及 [33 个入口](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/links.log)通过，含 21 个 Qt 入口。[主控及 x86、x64 宿主已启动](demos/window-styler/out/device-1226/rollout/vue-font-activation.log)，规则未变。按架构有条件自动接入仍为 25/31（80.65%）。
- [ ] [18:26 现场](demos/window-styler/out/device-1226/rollout/vue-font-live.md) -- 27 窗 21 种签名。11 个候选中 5 个已绑定、终端结构已确认，同一任务管理器窗口有[位置记录](demos/window-styler/out/device-1226/rollout/fresh-probe.log)和[隔离输入专项](demos/window-styler/out/device-1226/rollout/glass-private.log)，合计 7/11（63.64%）。设置、Edge、QQ、ChatGPT 待接入。[ChatGPT 的 Windows 主框和分离窗口](demos/window-styler/out/device-1226/rollout/host-gap/caption-options.log)均在创建前指定原生叠加。
- [x] 20 Qt Widgets 原生主框、停靠面板和多文档子窗 -- Qt Designer、Qt Creator。修复加载多文档插件后主框被跳过的问题。[Designer](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/designer2/temp%20profile/observer.log) 首绘接入主框、6 个面板、1 个文档，[Creator](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/creator2/temp%20profile/observer.log) 首绘接入主框。两者保留原菜单。[MSVC](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/frame/check1/msvc2022_64/result.log) 和 [MinGW](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/frame/check1/mingw_64/result.log) 验证三键、还原、关闭否决、工具窗、对话框、刷新和撤销重绑。[正式包联测](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/frame/final.log)通过，环境变量已恢复。
- [x] 20 Qt Widgets 启动入口 -- Assistant、Designer、Linguist、PixelTool、QDBusViewer、QDistanceFieldGenerator 的两套 x64 工具链，以及 Qt Creator 和 Qt Design Studio。[静态检查](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/frame/scan.log) 16 项匹配，排除 2 个调试辅助程序后生成 14 个 Qt 入口。[本机共 25 个快捷方式](out/release-20261226-qt-frame/)均[读回一致](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/frame/links.log)。[正式包](out/release-20261226-qt-frame/WindowChanger.zip) 内置 host/QtHost.exe，[1,515 项校验通过](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/frame/publish.log)。独立启动入口不计为自动接入，仍为 25/31（80.65%）。
- [x] 05 Electron 自动识别 SVG 标签行和图像双栏 -- 123云盘 3.3.1。按原样式树和[标题结构](demos/window-styler/out/device-1226/rollout/host-gap/structure.log)匹配，原点击目标保留。主窗红黄绿、登录窗红黄两键。[Electron 22.3.27](demos/window-styler/out/device-1226/rollout/host-gap/rows/chrome108/report.log)及[37.3.1](demos/window-styler/out/device-1226/rollout/host-gap/rows/report.log)隔离测试通过，含首显、缩窄、5 个输入、刷新、节点重建、还原和业务图标排除。[主窗](demos/window-styler/out/device-1226/rollout/host-gap/rows/flex-symbols.png) · [登录所属窗](demos/window-styler/out/device-1226/rollout/host-gap/rows/split-images-owned.png)。使用本机样式和同结构测试页，未执行账户逻辑。
- [ ] 05 Electron 实际程序 -- [123云盘并排入口](out/release-20261226-icon-rows/Electron%20Icon%20Rows%20-%20WindowChanger.lnk)。[3,124 个资源文件逐项核验](demos/window-styler/out/device-1226/rollout/host-gap/rows/build1.log)，仅追加两份 CSS。[本机副本 211 个文件](demos/window-styler/out/device-1226/rollout/host-gap/rows/stage.log)不含原配置数据库及日志。未启动云盘，未验收账号、同步和实际应用回调。安装目录保持原样。
- [x] 26 Swing 内部窗 -- 原生 JConsole 启动器 [JDK 21](demos/window-styler/out/device-1226/rollout/host-gap/rows/jdk-21/result.log)、[Android JDK 8](demos/window-styler/out/device-1226/rollout/host-gap/rows/jdk-8/result.log) 已用发布包和 -J-javaagent 启动，均在首显抑制旧键，未连接目标进程。
- [x] 05 / 26 宿主入口 -- [本机 11 个快捷方式](demos/window-styler/out/device-1226/rollout/host-gap/rows/links.log)及[通用发布包](out/release-20261226-icon-rows/WindowChanger.zip)。[核验 1,512 项](demos/window-styler/out/device-1226/rollout/host-gap/rows/ship.log)。本机资源和快捷方式未打入通用包。单独启动不增加 25/31（80.65%）有条件自动接入率。
- [x] 20 Qt 瞬时弹窗 -- Qt 5/6 无标题、无子项、无控制键的临时菜单已从[现场扫描](demos/window-styler/out/device-1226/rollout/host-gap-live.md)排除，保留独立工具窗。[筛选回归](demos/window-styler/out/device-1226/rollout/host-gap/qt-popup.log)通过。
- [ ] 17:16 现场 -- 30 窗 23 签名，去重后 12 个候选有 5 个直接绑定（41.67%），Windows Terminal、任务管理器因权限仅见登记，沿用同窗专项为 7/12（58.33%）。单列项目 Qt 工具窗后为 7/11（63.64%）。设置、Edge、QQ、ChatGPT 未接管。

- [x] 31 WMS 共享热图与独立伸缩子视图 -- Windows Media Player Legacy 本机皮肤控件。[主窗](demos/window-styler/out/device-1226/rollout/host-gap/skin/inline-player.log)、[均衡器](demos/window-styler/out/device-1226/rollout/host-gap/skin/inline-eq.log)、[播放列表](demos/window-styler/out/device-1226/rollout/host-gap/skin/inline-playlist.log) 3/3 通过。首显前即为原生灯组，关闭、最小化、保存偏好、音量面板、旧热区失效、刷新与列表拉宽还原通过。保留返回媒体中心。已检查[主窗画面](demos/window-styler/out/device-1226/rollout/host-gap/skin/inline/profile/WindowChanger-Skin-20432-58200593/shown.bmp)、[均衡器画面](demos/window-styler/out/device-1226/rollout/host-gap/skin/inline/profile/WindowChanger-Skin-19896-58203031/shown.bmp)和[宽列表画面](demos/window-styler/out/device-1226/rollout/host-gap/skin/inline/profile/WindowChanger-Skin-8028-58205625/wide.bmp)。仅替换原有命令，12/20 使用原皮肤设计单位。[异常与覆盖检查](demos/window-styler/out/device-1226/rollout/host-gap/skin/negative.log) 6/6 通过。
- [ ] 31 独立播放器 -- [WMS Layout](out/release-20261226-wms-inline/WMS%20Layout%20-%20WindowChanger.lnk) 使用系统注册的 /layout 参数。[隔离启动](demos/window-styler/out/device-1226/rollout/host-gap/skin/registered.log)停在首次设置，未更改默认程序或隐私选项。独立进程未验收。
- [x] 05 Electron、28 Tcl/Tk、30 MiaoUI、31 WMS -- VS Code、OpenCode、Git GUI、gitk、IDLE、IDLE Editor、DWMBlurGlass、WMS Layout。[八个入口](demos/window-styler/out/device-1226/rollout/host-gap/skin/entries.log)已核对参数与路径。[新版包](out/release-20261226-wms-inline/WindowChanger.zip) [校验 1,510 项](demos/window-styler/out/device-1226/rollout/host-gap/skin/release.log)，仅本机目录另放布局副本及快捷方式。自动接入 25/31（80.65%），[上次现场](demos/window-styler/out/device-1226/rollout/tk-inset-live.md) 7/11（63.64%）。独立入口不计为自动接管。

- [x] 09 Win32 嵌套属性页、位图和自绘导航键 -- 旧版 Windows Media Player 首次设置向导。[原版向导](demos/window-styler/out/device-1226/rollout/host-gap/skin/wizard.log)由 301 在首显接入单红灯，[页面和导航控件](demos/window-styler/out/device-1226/rollout/host-gap/skin/wizard/tree.json)换肤后保留，红灯关闭成功。未提交首次设置或更改隐私选项。与 31 独立皮肤分开验收。
- [x] 01 / 03 固定拖动栏的平台分支与系统外框 -- CC Switch 3.20.4。[本机安装资源](demos/window-styler/out/device-1226/rollout/host-gap/tauri/layout.json)与[同版本源码](https://github.com/farion1231/cc-switch/blob/43e1d99084ed9b2f5dc252fd35c5adaf29d6876e/src/App.tsx#L205-L207)均确认自绘三键仅供 Linux。Windows 走 03，沿用 301 现场绑定。保留 01 作为通用宿主能力，不重复测试，也不增加自动接入数。
- [x] 28 原生 Tcl/Tk 8.6 整窗主题背景、pack 布局和根窗复用 -- [Git GUI](out/release-20261226-tcl-native/Git%20GUI%20-%20WindowChanger.lnk)、[gitk](out/release-20261226-tcl-native/gitk%20-%20WindowChanger.lnk)。[选择器转工作区](demos/window-styler/out/device-1226/rollout/tcl-native/paint/gui.txt)保留标题句柄，[历史视图](demos/window-styler/out/device-1226/rollout/tcl-native/package/gitk.txt)及两种关于子窗通过。验证首显布局、菜单重建、换肤、最大化与还原、最小化、关闭否决和[正文增高及标题销毁回退](demos/window-styler/out/device-1226/rollout/tcl-native/package/cleanup.txt)。未做肉眼检查。gitk 默认打开本项目，Git GUI 从用户目录启动。
- [x] [Tcl/Tk 发布包](out/release-20261226-tcl-native/WindowChanger.zip) -- [1,508 项校验](demos/window-styler/out/device-1226/rollout/tcl-native/release.log)。新入口使用解释器同一发行版的 MSYS 工具路径，只对当前进程树生效。保留原安装入口。独立启动不新增自动接入组，仍为 25/31（80.65%），沿用[上次现场](demos/window-styler/out/device-1226/rollout/tk-inset-live.md) 7/11（63.64%）。

- [x] 28 Tk 级联菜单与 pack 正文 -- Python 3.13 IDLE [默认 Shell](out/release-20261226-tk-menubar/IDLE%20-%20WindowChanger.lnk)、[编辑器](out/release-20261226-tk-menubar/IDLE%20Editor%20-%20WindowChanger.lnk)。三灯位于首行左侧，次行保留原生弹出菜单和原命令。[验收 2/2](demos/window-styler/out/device-1226/rollout/tk-menubar/report.md)，覆盖首显、三键、键盘、窄窗、重建和子窗。菜单助记键下划线常显。
- [x] [Tk 菜单发布包](out/release-20261226-tk-menubar/WindowChanger.zip) -- [校验 1,506 个文件](demos/window-styler/out/device-1226/rollout/tk-menubar/release.log)。本次只更新两个 Tk 脚本与说明，主控和原生宿主未变。独立入口不新增自动接入组，仍为 25/31（80.65%），沿用 [15:34 现场](demos/window-styler/out/device-1226/rollout/tk-inset-live.md) 7/11（63.64%）。

- [x] 28 Tk 带外框留白的模态窗与嵌套所属窗 -- Python 3.13 IDLE。标题在外框内整行布局，原边距、浮雕样式留给正文。快捷键、关于和文本查看 [3/3 首显、换肤与关闭](demos/window-styler/out/device-1226/rollout/tk-inset/inset.log)通过，另验网格转横排、旧按压失效、关闭否决和卸载还原。[两个编辑器和嵌套帮助窗](demos/window-styler/out/device-1226/rollout/tk-inset/launcher.log)通过。用[独立入口](out/release-20261226-tk-inset/IDLE%20-%20WindowChanger.lnk)启动，不修改原快捷方式或 .idlerc。按模态窗实际功能保留关闭键，不额外开启最小化和最大化。
- [x] 15:34 [新版控制器与x86 和 x64 宿主已启动](demos/window-styler/out/device-1226/rollout/tk-inset-activation.log) -- 原规则不变。[发布包](out/release-20261226-tk-inset/WindowChanger.zip)已[校验 1,506 个文件](demos/window-styler/out/device-1226/rollout/tk-inset/release.log)，包含上一轮 09 的修复。Tk 独立入口不计为新增自动接入，仍为 25/31（80.65%）。
- [ ] [15:34 现场](demos/window-styler/out/device-1226/rollout/tk-inset-live.md) -- 5 窗有绑定标记，Windows Terminal 结构通过，任务管理器沿用[同一窗口专项](demos/window-styler/out/device-1226/rollout/fresh-probe.log)，合计 7/11（63.64%）。设置、Edge、QQ、ChatGPT 待接入。

- [x] 09 Win32 原生对话框正文重建 -- Windows Internet 组件的快捷键和下载进度窗、远程访问双 IPv4 与网络地址输入窗、WDC 日期时间选择窗。正文按钮回调或子控件创建、销毁前取消待执行的旧三灯命令，保留原按钮响应和正常进度更新。最终版新增 4 个不同模板，[正文重建与控件状态](demos/window-styler/out/device-1226/rollout/system-schedule/refresh.log)隔离验证 4/4，通过关闭否决和卸载还原。阶段一的 8 个模板旧版已能识别，均不新增架构计数。
- [x] 09 x86 和 x64 [发布包](out/release-20261226-dialog-actions/WindowChanger.zip) -- [构建校验](demos/window-styler/out/device-1226/rollout/system-schedule/release.log)通过。当时未切换，已随 15:34 版生效。

- [x] 09 分段 IP 地址对话框 -- Windows 高级 TCP/IP 设置、远程访问。4 个单地址和双地址模板，保留各分段输入值、选项与确认取消操作。
- [x] 09 快捷键和下拉选项对话框 -- Windows Shell 快捷方式。原始模板 1/1 通过，主题和标题更新后仍保留快捷键。
- [x] 09 动画进度对话框 -- SetupAPI、Internet 组件缓存、自解压程序。3 个模板保留进度值和取消键，原本支持最小化的窗口已通过还原验证。
- [x] 14:46 中间版部署 -- [阶段一原始模板 8/8](demos/window-styler/out/device-1226/rollout/system-compound/report.md)，[首帧、刷新、否决、卸载](demos/window-styler/out/device-1226/rollout/system-compound/verify.log)通过。已[切换控制器](demos/window-styler/out/device-1226/rollout/compound-activation.log)，原规则不变。[发布包](out/release-20261226-compound/WindowChanger.zip)含前轮 Electron、Tauri、MiaoUI、WMS 的宿主组件。按架构计，有条件自动接入 25/31（80.65%）。
- [ ] [14:46 现场](demos/window-styler/out/device-1226/rollout/compound-live.md) -- 7/11（63.64%）。Windows 设置、Edge、QQ、ChatGPT 待接入。现场已无项目 Qt 临时工具窗，任务管理器沿用同一窗口的按键验证。

- [x] 05 Electron 与 Solid 共用顶部标题和底部菜单 -- OpenCode 1.17.13。已生成[并排启动版](out/OpenCode-WindowChanger/OpenCode-WindowChanger.exe)。[主窗及副窗](demos/window-styler/out/device-1226/rollout/flow-check.log)在首项放置三灯，关闭、取消关闭、最小化、最大化及还原通过，主题刷新未重新显示原键。[先缩放到 125% 再重载](demos/window-styler/out/device-1226/rollout/flow-portable.log)保持 12 DIP 圆点和 20 DIP 槽位。[截图](demos/window-styler/out/device-1226/rollout/portable.png) · [接入示例](demos/window-styler/research/electron-flow-example.patch) · [通用交付包](out/release-20261226-flow/WindowChanger.zip)。并排版保留 DEV 标识，使用独立桌面配置，不注册协议、不接管原安装，不计入控制器自动接入。

- [x] 02 Tauri 独立拖动区与 Material UI 图标横排 -- Clash Verge 2.5.8。[主题样式](demos/window-styler/tauri-material.css)按窗口布局与原始图标生效。[主窗和所属窗](demos/window-styler/out/tauri-title/material-20261226-140238.log)首显、三键、重建、换肤和撤销通过。[已写入原主题接口](demos/window-styler/out/device-1226/rollout/material-installed.log)，原主题为空，保留同目录备份。未重启网络服务，待宿主重载后确认现场。
- [x] 30 MiaoUI Lite 同级标签和右起操作行 -- DWMBlurGlass 2.3.1。两份安装文件哈希相同。用上游主窗源码及本机样式资源[隔离验证](demos/window-styler/out/device-1226/rollout/host30/build/Release/probe.log)，首显前绑定、原始关闭和最小化、恢复、主题刷新、保存键状态通过。[进程正常退出](demos/window-styler/out/device-1226/rollout/host30/desktop.log)。已按本机帧率设置和语言文件匹配上游 2.3.1r，标题构造与原命令相同。两个目录均[部署并排启动版](demos/window-styler/out/device-1226/rollout/host30r/compatibility.log) DWMBlurGlass-WindowChanger.exe。原程序和服务入口保持不变。
- [x] 31 WMS 多视图皮肤标题自动配对 -- Windows Media Player ActiveX 本地宿主（Revert.wmz）。[主窗](demos/window-styler/out/device-1226/rollout/skin-player.log)、[均衡器](demos/window-styler/out/device-1226/rollout/skin-eq.log)、[播放列表](demos/window-styler/out/device-1226/rollout/skin-playlist.log)三个入口通过。自动识别开关，保留关闭回调、重开和偏好恢复。[改名和错配样本](demos/window-styler/out/device-1226/rollout/skin-renamed.log)通过。独立播放器尚未接入。
- [x] 09 月历和复合时间编辑器 -- 日期和时间。[真实子窗](demos/window-styler/out/device-1226/rollout/calendar/panel-2.log)首显由 301 接管，按原能力只显示左侧红灯。主题刷新、关闭和父窗恢复通过。未更改系统时间。扫描器按嵌套控件识别，隐藏列表不重复计数。
- [x] 09 固定模态框 -- 添加硬件向导、Internet 选项、鼠标和键盘属性、声音、笔和触控、电源选项。[12 个去重样本](demos/window-styler/out/device-1226/rollout/panel-delta/report.md)通过。扫描回归 [30/30](demos/window-styler/out/device-1226/rollout/panel-delta/registration.log)。
- [x] 09 三键列表、树、提示及复选框 -- 声音。[7 个原始模板](demos/window-styler/out/device-1226/rollout/media-panel/initial.log)重放通过。与上述两项共 20/20 个样本，其中 1 个真实子窗，19 个模板。沿用已部署的 301，未改变跨架构自动接入率。

- [x] 05 Electron 原生框架工作台 -- Visual Studio Code。新增 `electron-workbench.mjs --native`，在构造窗口前设置独立配置，保留业务菜单。未改用户快捷方式及默认配置。[首显、主题刷新和还原](demos/window-styler/out/device-1226/rollout/workbench-16.log)三次三灯均在标题最左，背景主色同原生标题。绿灯最大化与还原、黄灯最小化与恢复、红灯关闭通过。按菜单消息验证，未模拟物理鼠标。原系统菜单底部分隔线占 1 像素，标题高度比默认少 4 物理像素。[原生](demos/window-styler/out/device-1226/rollout/workbench-11/start.png) · [首显](demos/window-styler/out/device-1226/rollout/workbench-16/start.png) · [刷新](demos/window-styler/out/device-1226/rollout/workbench-16/theme.png) · [恢复](demos/window-styler/out/device-1226/rollout/workbench-16/restore.png)。
- [x] 301 原生菜单标题 -- Electron 原生窗口及同架构子窗。仅调整自建标题菜单的背景和文字，保留应用菜单及高对比度路径。两种位数各通过绘制和工具栏布局测试。[28/28 个场景和三级首显、卸载恢复](demos/window-styler/out/device-1226/rollout/palette-check/report.md)通过。[x64](demos/window-styler/out/device-1226/rollout/paint-x64-tests.log) · [Win32](demos/window-styler/out/device-1226/rollout/paint-Win32-tests.log)。
- [x] 13:22 部署 -- [发布包](out/release-20261226-palette/WindowChanger.zip)及[控制器](out/release-20261226-palette/WindowChanger/WindowStyler.exe)。[1503 个文件一致](demos/window-styler/out/device-1226/rollout/paint-archive.log)，[控制器与两个宿主](demos/window-styler/out/device-1226/rollout/paint-activation.log)已切换，原规则未改。[旧扫描归档说明](demos/window-styler/out/device-1226/rollout/glass-live.md)。
- [ ] [13:23 现场](demos/window-styler/out/device-1226/rollout/palette-live.md) -- 全部样本 7/11（63.64%），单列项目 Qt 回归测试窗后常用软件 7/10（70%），含任务管理器同一窗口此前专项结果。Edge、QQ、ChatGPT 未接管。自动接入条件满足 25/31 组（80.65%）。工作台需专用启动入口，未增加自动接入分子。

- [x] 15 桌面 XAML Islands 多桥搜索标题 -- 任务管理器。标题桥贴合父客户区起点，三灯后保留原图标。父框、透明拖动层和桥均按当前 XAML 按钮处理按下与松开。主题刷新、切换模板和丢失捕获时取消旧操作。仅在接管前已有系统菜单灰显快照且未改变时补偿相反方向的缩放命令。
- [x] 15 桌面 XAML Islands 单桥标签标题 -- Windows Terminal。[隔离副本复核](demos/window-styler/out/device-1226/rollout/terminal-menu.log)打开并取消系统菜单，绿灯最大化再还原、黄灯最小化、还原及卸载通过。普通与最大化状态都从标题左缘开始，原键不可见。未关闭用户终端标签。
- [x] 15 XAML 拖动柄和浮动面板 -- 同架构主窗和所属窗。修复刷新颜色时误把包裹圆点的 Grid 当成 Ellipse 的问题。[标题栏回归 49/49](demos/window-styler/out/device-1226/rollout/glass-run.log)，含搜索、禁用、刷新、撤销、还原和子窗。
- [x] 15 多桥搜索标题实机验收 -- 任务管理器。[新启动窗口](demos/window-styler/out/device-1226/rollout/fresh-probe.log)在 144 DPI 下按实际接收窗口发送 Win32 按下和松开消息，绿灯最大化及还原、黄灯最小化和恢复通过。[隔离实例](demos/window-styler/out/device-1226/rollout/glass-private.log)刷新后红灯关闭，退出码 0。未模拟物理指针。[启动](demos/window-styler/out/device-1226/rollout/fresh-start.png)、[还原](demos/window-styler/out/device-1226/rollout/fresh-restored.png)、[强制重绘](demos/window-styler/out/device-1226/rollout/fresh-repaint.png)三次[背景、灯位及图标检查](demos/window-styler/out/device-1226/rollout/fresh-visual.log)通过。清理系统材质窗口中未被子窗占用的玻璃背景，不改原主题色。诊断期间出现过蓝色块，正常重启任务管理器后未复现。
- [x] 12:54 部署 -- [运行目录](out/release-20261226-glass/WindowChanger/WindowStyler.exe)和[发布包](out/release-20261226-glass/WindowChanger.zip)。[1503 个文件一致](demos/window-styler/out/device-1226/rollout/glass-archive.log)，[控制器和两个宿主](demos/window-styler/out/device-1226/rollout/glass-activation.log)已切换，保留原规则。

- [x] 09 Win32 系统对话框 -- 任务管理器、注册表编辑器、管理控制台等 16 个来源。[系统布局清单](demos/window-styler/out/device-1226/rollout/system-results.md) 71/71（100%），其中 67 个原始模板重放、4 个真实子窗。复用 301，不新增按程序名匹配的规则。
- [x] 09 Win32 双微调框 -- 系统配置。[两个微调框](demos/window-styler/out/device-1226/rollout/system-20c408f-1.log)保留输入框关联和数值。
- [x] 09 Win32 树选择窗、扩展组合框与工具栏标签窗 -- 远程桌面连接。[树节点展开与选择](demos/window-styler/out/device-1226/rollout/system-a254c2d-2.log)、[组合框与工具栏状态、最小化还原](demos/window-styler/out/device-1226/rollout/system-8895f5b-1.log)通过。三种模板均检查首绘、标题命中、主题刷新、关闭否决和卸载。
- [x] 09 Win32 HEX 输入窗与 ColumnListBox 单列、五列表和需求列表 -- 注册表编辑器。[真实隔离实例](demos/window-styler/out/device-1226/rollout/resource-verified.log)四窗刷新均保留控件和标题命令。红灯菜单命令关闭四窗，二级子窗退出后父窗可用。三类数据前后相同。未模拟物理指针，未计入日常桌面现场覆盖。

- [x] 09 Win32 带最小化键的所属输入窗 -- Visual Studio 错误查找工具 errlookui.dll。[所属窗重放](demos/window-styler/out/device-1226/rollout/owned-edit-1.log)保留 8 个子控件、两个输入框及其选区。
- [x] 09 Win32 带最小化键的所属报告窗 -- .NET Framework 4.8 SDK 程序集绑定日志查看器 flogvwrc.dll。[所属窗重放](demos/window-styler/out/device-1226/rollout/owned-report-1.log)保留 13 个子控件及报告列表选择状态。
- [x] 两种布局只扩展同线程且非弹出的标准数据窗，保留原所属关系。首绘、刷新取消旧点击、最小化还原、关闭否决和卸载通过。含镜像与自绘反例的 [x64](demos/window-styler/out/device-1226/rollout/owned-fixed-modal-x64.log) 和 [x86](demos/window-styler/out/device-1226/rollout/owned-fixed-modal-Win32.log) 各 228 项通过。复用已有模板，291 的分母不变。
- [x] 11:59:48 部署 -- [此前版本](out/release-20261226-owned/WindowChanger.zip)与[运行目录](out/release-20261226-owned/WindowChanger/WindowStyler.exe)。[清单 1502 项](demos/window-styler/out/device-1226/rollout/owned-package.log)，[含清单 1503 个文件逐字节一致](demos/window-styler/out/device-1226/rollout/owned-archive.log)。[控制器与两个宿主启动](demos/window-styler/out/device-1226/rollout/owned-activation.log)，用户规则不变。

- [x] 09 Win32 只读列表和双列表多选 -- Office BCSRuntimeRes、Visual Studio TfsProviderUI。保留列表内容、多选状态及原命令。覆盖独立窗和镜像所属窗。[x64](demos/window-styler/out/device-1226/rollout/selection-modal-x64.log) 和 [x86](demos/window-styler/out/device-1226/rollout/selection-modal-Win32.log) 各 186 项通过。缺少焦点的列表不走专用规则，同线程所属模态窗可保留原通用路径。
- [x] 09 Win32 可折叠详情、带分隔符的多行输入、首显后填充的帮助窗 -- Office GrooveIntlResource、Visual Studio TfsProviderUI、VsWizUI。[8 个模板](demos/window-styler/out/device-1226/rollout/locale-owned-final.log)含 7 个所属窗。原有帮助命令全部保留。
- [x] 09 Win32 动画进度窗 -- Office STSUCRES。[原始模板](demos/window-styler/out/device-1226/rollout/locale-main12.log)保留 12 个直属控件，旧按压在刷新后取消，最小化、还原和标题重设通过。
- [x] 09 中英文语言资源对话框 -- Office、Visual Studio 等。扫描 799 个文件，1 个为空。444 条标题资源按内容合并为 383 个，跳过已覆盖结构并去重后，[291/291 个布局通过](demos/window-styler/out/device-1226/rollout/localized-coverage.json)。核对首绘、红灯命中、控件总数、关闭否决与卸载。285 个使用系统控件，[6 个使用私有控件占位](demos/window-styler/out/device-1226/rollout/locale-private6.log)，仅验证标题框架。此前附带组件 94 个单列。均复用 301，无新增应用规则。
- [x] 11:47 双架构部署 -- [上一版压缩包](out/release-20261226-selection/WindowChanger.zip)与[运行目录](out/release-20261226-selection/WindowChanger/WindowStyler.exe)。[校验清单 1502 项](demos/window-styler/out/device-1226/rollout/selection-package.log)，另含清单文件。旧控制器正常退出，[新版控制器及两宿主启动](demos/window-styler/out/device-1226/rollout/selection-activation.log)，用户窗口规则未变，旧发布目录保留。

- [x] 09 Win32 多行标签与底部命令 -- Microsoft 手写输入组件 TipRes.dll。保留当前页和三个原按钮。
- [x] 09 Win32 双列表与双下拉框 -- Git 随附的 Tcl/Tk 8.6。保留两个输入框的选区、定高自绘和标准列表的选择、下拉框条目及数据。
- [x] 09 Win32 带上下文帮助的报告列表 -- Visual Studio 解决方案组件 vssln.dll。保留报告列表选中项、两个下拉框和只读编辑框。换肤时取消待执行的旧命令，新的帮助命令仅触发一次。
- [x] [补扫其他 GUI 目录](demos/window-styler/out/device-1226/software/additional.json)共 3643 个 DLL，8 个缺少 MZ 文件头。36 条标题资源对应 24 个不同内容，跳过结构已覆盖的 21 个。[新增 3/3](demos/window-styler/out/device-1226/rollout/additional-coverage.json)与此前 91 个合计 94/94。[隔离重放](demos/window-styler/out/device-1226/rollout/additional2.log)含两个所属窗，首绘、命中、关闭否决和卸载恢复均通过。复用与运行包哈希相同的 301，未加载来源软件业务代码，未增加应用规则。

- [x] 09 Win32 带上下文帮助的多输入框 -- 360 急救工具。两个[原始对话框](demos/window-styler/out/device-1226/rollout/edit-help1.log)含一个所属窗。5 个编辑框保留内容、选区、修改标志与只读状态。换肤取消旧的关闭和帮助操作，新帮助命令各触发一次。
- [x] 09 Win32 自绘变高列表工具窗 -- ELAN 触控板收藏工具。[原始列表](demos/window-styler/out/device-1226/rollout/list-tool2.log)保留选中项、条目数据、字符串存储和变高自绘样式。只替换已有关闭键，未加载驱动或执行厂商绘制回调。
- [x] 09 Win32 内嵌 ActiveX 的设置对话框 -- Microsoft Office 原稿纸设置。使用[真实 ColorDropButton](demos/window-styler/out/device-1226/rollout/color1.log)和原始模板，在隔离桌面用 ATL 承载控件。首绘、刷新、关闭否决和卸载后 29 个直属控件及 OLE 实例验证通过。未启动 Word 或打开文档。
- [x] 09 Win32 附带组件的标准对话框 -- Office、Visual Studio、Windows SDK、Windows Performance Toolkit、VMware、VSTO、JDK、Chrome 附带组件、OneDrive、WSL、QQ 音乐、Windows 照片导入、ELAN。按原生命令分为[关闭 59 个](demos/window-styler/out/device-1226/rollout/remaining-close.log)、[关闭和最小化 3 个](demos/window-styler/out/device-1226/rollout/remaining-minimize.log)、[关闭和最大化 1 个](demos/window-styler/out/device-1226/rollout/remaining-maximize.log)，另补齐此前只有探测结果的[关闭 11 个](demos/window-styler/out/device-1226/rollout/supplement-close.log)和[关闭和最小化 1 个](demos/window-styler/out/device-1226/rollout/supplement-minimize.log)。
- [x] 09 附带组件模板累计验收 -- [91/91（100%）](demos/window-styler/out/device-1226/rollout/companion-coverage.json)，本轮 79 个，此前 12 个。扫描 2961 个文件，2 个文件缺少 MZ 文件头，未作为可加载组件。363 条带标题资源按内容合并为 225 个模板，再按窗口与控件结构合并为 91 种。12 份日志均核对首绘、红灯命中、控件数、关闭否决和卸载还原。均沿用 301，未新增应用规则或架构计数。该比例仅表示隔离重放，未核验全部应用的实际绘制。
- [x] 新版独立启动 -- [运行文件](out/release-20261226-tabtool/WindowChanger/WindowStyler.exe)与[压缩包](out/release-20261226-tabtool/WindowChanger.zip)位于同一发布目录。[启动前校验](demos/window-styler/out/device-1226/rollout/companion-launch.log)通过 1502 个文件，窗口规则未变。未替换旧目录或修改开机设置。

- [x] 09 Win32 单标签控件属性工具窗 -- Microsoft Office 的 Visio Viewer（VVIEWER.DLL）。[原始模板](demos/window-styler/out/device-1226/software/template-inspection/tabtool-after/sources.json)从[未匹配](demos/window-styler/out/device-1226/software/template-inspection/tabtool-before.json)变为[可接入](demos/window-styler/out/device-1226/software/template-inspection/tabtool-after.json)。301 在首绘前替换原有关闭键，保留标签页选择和关闭否决。仅接受同线程、单个直属、能接受键盘焦点的标准标签控件，排除自绘、按钮式和垂直标签。[原始模板重放](demos/window-styler/out/device-1226/rollout/tabtool-real1.log)通过。[x64](demos/window-styler/out/device-1226/rollout/tabtool-x64.log) 与 [x86](demos/window-styler/out/device-1226/rollout/tabtool-Win32.log) 各 150 项通过，包含镜像所属窗、首显后填充、标题样式重设、灯色和卸载。

- [x] 09 Win32 初始最小化双富文本框 -- Windows MultiPoint Server。[原始模板](demos/window-styler/out/device-1226/software/template-inspection/rich/sources.json)沿用 301，[与原生对话框对照](demos/window-styler/out/device-1226/rollout/rich3.log)通过。首次还原时第一个编辑框按系统行为全选。之后换肤、最大化、最小化、还原和卸载均保留独立选区、内容、修改标志和只读状态。以上两个模板都在隔离桌面重放，未运行来源软件的业务逻辑。

- [x] 双架构发布包 -- [独立新版](out/release-20261226-tabtool/WindowChanger.zip)已[核验全部 1503 项](demos/window-styler/out/device-1226/rollout/tabtool-verified.log)。Windows 拒绝重命名旧目录，[14 个进程仍占用旧包文件](demos/window-styler/out/device-1226/rollout/tabtool-locks.log)。保留旧目录和旧压缩包，未结束其他程序。新版已于 11:23 从独立目录启动。


- [x] 09 Win32 复合控件系统对话框 -- Visual Studio Tools for Office 2010 安装组件、Windows 照片导入、WSL 远程桌面组件、Windows Performance Toolkit。按样式和控件组合去重后，[7 个原始模板](demos/window-styler/out/device-1226/software/template-inspection/compound/sources.json)均通过[正式版识别](demos/window-styler/out/device-1226/software/template-inspection/compound-report.json)与[隔离重放](demos/window-styler/out/device-1226/rollout/controls-compound.log)，含 6 个所属窗，其中 1 个使用镜像布局。沿用 [301 同版 DLL](demos/window-styler/out/device-1226/rollout/compound-binaries.json)，保留原窗口可用命令。首绘、红灯左对齐与命中、换肤取消旧命令、标题刷新、关闭否决和卸载恢复均通过。扩展下拉框选择与条数、微调值与关联编辑框、工具栏勾选均保持。未启动来源软件，未增加应用规则或架构计数。


- [x] 09 Win32 首显后动态填充正文的系统对话框 -- VMware Workstation、Windows 照片导入、Windows SDK 查看器。[三种原始模板](demos/window-styler/out/device-1226/software/template-inspection/empty-evidence.json)分别保留关闭、关闭与最小化、关闭与最大化。适配器 301 通过 [x64](demos/window-styler/out/device-1226/rollout/dynamic-x64.log) 和 [x86](demos/window-styler/out/device-1226/rollout/dynamic-Win32.log) 各 128 项检查。[三个原始模板](demos/window-styler/out/device-1226/rollout/dynamic-resource1.log)和[两个已有导航控件的向导](demos/window-styler/out/device-1226/rollout/dynamic-wizard.log)均通过隔离重放。[双架构包](out/WindowChanger.zip)已[核验](demos/window-styler/out/device-1226/rollout/dynamic-verified.log)，已[升级运行版](demos/window-styler/out/device-1226/rollout/dynamic-activation.log)，用户规则未变。首个进程退出后已[直接重启](demos/window-styler/out/device-1226/rollout/dynamic-restart.log)。原始模板测试未计入现场通过数。

- [x] 09 Win32 可调整大小的系统对话框 -- 7-Zip、系统信息、Bandicam、UltraISO 便携启动器、Inspect、CrashSender 和新驱动安装工具。[14 个原始模板](demos/window-styler/out/device-1226/rollout/sizing-verified.json)在隔离桌面复用正式版 301。[三键 7 个](demos/window-styler/out/device-1226/rollout/sizing-max1.log)通过最大化、换肤、还原、最小化和样式重设。[单键 7 个](demos/window-styler/out/device-1226/rollout/sizing-sub1.log)含六个所属窗。均通过首绘、命中、关闭否决和卸载。未运行应用逻辑。

- [x] 05 Electron 双侧测量网格标题栏 -- ChatGPT 的[页面组件](demos/window-styler/out/device-1226/software/shell-grid.json)。保留外层鼠标穿透、分隔线、侧栏占位和原工具区。灯组独立接收点击，随宿主同步刷新。[本地](demos/window-styler/out/electron05/shell-grid.json)与[打包协议](demos/window-styler/out/electron05/shell-packaged.json)各通过 15 组，普通并列布局 24 组回归通过。[主窗](demos/window-styler/out/electron05/shell-grid-3.png) · [子窗](demos/window-styler/out/electron05/shell-grid-2.png) · [工具窗](demos/window-styler/out/electron05/shell-grid-1.png) · [发布核验](demos/window-styler/out/electron05/verify-shell.log)。宿主模块已发布，已安装的 ChatGPT 仍缺创建前接入。

- [x] 05 Electron 无文字操作标题栏 -- ChatGPT 的[两份组件资源](demos/window-styler/out/device-1226/software/optional-label.json)声明标题文字可选。支持单按钮、多组操作和输入框，切换文字时保留灯组与焦点。[本地页](demos/window-styler/out/electron05/react-actions.json)与[打包页](demos/window-styler/out/electron05/actions-packaged.json)各通过 18 组，另有 21 组文字标题回归。[主窗](demos/window-styler/out/electron05/react-actions-3.png) · [子窗](demos/window-styler/out/electron05/react-actions-2.png) · [工具窗](demos/window-styler/out/electron05/react-actions-1.png) · [发布核验](demos/window-styler/out/electron05/verify-actions.log)。已发布宿主模块，ChatGPT 现场仍需主进程与页面接入。

- [x] 05 Electron 单行裁切与滚动标签 -- OpenCode 的[标签栏资源](demos/window-styler/out/device-1226/software/clipped-tabs.json)。灯组位于滚动区外，保留菜单、标签、弹性空白和工具区。[本地页](demos/window-styler/out/electron05/clipped-tabs.json)与[打包页](demos/window-styler/out/electron05/clipped-packaged.json)各通过 15 组，另有 15 组回归。已核对[主窗](demos/window-styler/out/electron05/clipped-tabs-3.png)、[子窗](demos/window-styler/out/electron05/clipped-tabs-2.png)、[工具窗](demos/window-styler/out/electron05/clipped-tabs-1.png)和[发布包](demos/window-styler/out/electron05/verify-clipped.log)。宿主模块已发布，未接入已安装的 OpenCode。

- [x] 05 Electron 双重预留的三列标题 -- OpenCode。[资源结构](demos/window-styler/out/device-1226/software/double-reservation.json)确认外层宽度与末列空槽使用相同预留值。宿主接入后同步收起两处预留，按页面和内层缩放保持 12 DIP 圆点、20 DIP 槽位。[本地](demos/window-styler/out/electron05/double-overlay.json)和[打包](demos/window-styler/out/electron05/double-packaged.json)各通过 15 组，另有 12 组回归。[主窗](demos/window-styler/out/electron05/double-overlay-3.png) · [子窗](demos/window-styler/out/electron05/double-overlay-2.png) · [工具窗](demos/window-styler/out/electron05/double-overlay-1.png) · [发布核验](demos/window-styler/out/electron05/verify-double.log)。已安装软件尚未接入，现场仍按 7/10 记录。

- [x] 05 Electron 直接排列的弹性文字标题与操作按钮 -- ChatGPT 的[两份页面组件资源](demos/window-styler/out/device-1226/software/overlay-layouts.json)确认此结构。采用原 Flex 行、内边距和截断方式，动态增减操作时保留灯组及焦点。[本地页面](demos/window-styler/out/electron05/react-label.json)与[打包页面](demos/window-styler/out/electron05/react-label-packaged.json)各通过 21 组。[深色主窗](demos/window-styler/out/electron05/react-label-3.png) · [浅色子窗](demos/window-styler/out/electron05/react-label-2.png) · [嵌套工具窗](demos/window-styler/out/electron05/react-label-1.png)。已发布宿主模块，未修改已安装的 ChatGPT。
- [x] 05 Electron 原生叠加层双重宽度约束 -- OpenCode 在同一标题上设置 width 和 max-width。仅在声明相同时同步恢复全宽，独立的宽度限制仍然生效。需要应用在创建前关闭原生叠加并接入标题，实机接入待完成。
- [x] 09 Win32 系统标题对话框 -- CPU-Z 7 个、Rufus 7 个、Black Glass Enhanced 1 个，共 [15 个不同模板](demos/window-styler/out/device-1226/rollout/checked-dialogs.json)。复用 301，通过[两种主模板的最小化与样式刷新](demos/window-styler/out/device-1226/rollout/portable-minimize1.log)、[所属窗](demos/window-styler/out/device-1226/rollout/portable-sub1.log)和[空正文模板](demos/window-styler/out/device-1226/rollout/empty-sub1.log)。仅重放原始模板，未执行应用逻辑。
- [x] [上一版核验](demos/window-styler/out/electron05/verify-react-label.log) -- 新增布局检查 42/42，既有布局回归 42/42。未增加架构分组。09:52 [普通权限快照](demos/window-styler/out/device-1226/rollout/new-sample.json)仍有 5 窗绑定、2 窗登记、3 窗无标记。随后已在 10:51 复核两窗替代键。

- [x] 升级前采样 -- [10:30 普通权限](demos/window-styler/out/device-1226/rollout/grid-sample.json)共 10 个带标题窗口，5 个绑定，2 个已登记，3 个未接管。本次权限无法复核两组替代键，最近同权限完整核验为 7/10（70%）。

## 已完成的前期适配与现场待办

- [x] 05 Electron 原生叠加层回退宽度 -- OpenCode 的资源含此类宽度声明，ChatGPT 也引用叠加区变量。已完成宿主适配，[30 组测试](demos/window-styler/out/electron05/reserved-overlay.json)通过，含标题克隆、子窗、重载、主题更新和原宽度恢复。[主窗预览](demos/window-styler/out/electron05/reserved-overlay-3.png)。两款已安装软件均未确认实际接入。
- [x] 05 Electron 单行命名网格 -- 本机 Electron 类软件见下表，[静态扫描](demos/window-styler/out/device-1226/software/named-title-hints.json)未确认哪款实际使用此标题变体。已完成宿主适配，[21 组测试](demos/window-styler/out/electron05/named-overlay.json)通过。保留原菜单顺序和输入焦点，支持中文区域名、镜像与缩放。[子窗预览](demos/window-styler/out/electron05/named-overlay-2.png)。
- [x] [正式包核验](demos/window-styler/out/electron05/verify-named.log) -- 上述两项沿用 05，不新增架构计数。普通 Grid / Flex 回归 24/24。该版现场结构按 09:33 样本统计，未将隔离宿主计入实机通过。

- [x] 13 Windows SDK Ribbon 工具窗 -- 文件资源管理器使用同类功能区，尚未确认其工具窗采用该变体。已完成宿主接入与[三级测试](demos/window-styler/out/ribbon13/palette-dock/x64-existing/test.log)，[三键](demos/window-styler/out/ribbon13/palette-dock/x64-existing/title-0-show.bmp)、[双键](demos/window-styler/out/ribbon13/palette-dock/x64-existing/title-1-show.bmp)、[单键](demos/window-styler/out/ribbon13/palette-dock/x64-existing/title-2-show.bmp)均能显示。保留系统快速访问栏的间距，144 DPI 下比目标宽 2 像素。未计入现场。

- [x] 05 Electron 原生叠加的模态父子窗 -- ChatGPT 等同类软件需宿主接入。[三级隔离测试](demos/window-styler/out/electron05/modal-title.json)已通过，[父窗禁用](demos/window-styler/out/electron05/modal-blocked.png)与[恢复](demos/window-styler/out/electron05/modal-restored.png)均保留原灯组，已发布到宿主包。未计入现场通过。
- [x] [上一版部署](demos/window-styler/out/device-1226/rollout/activation-island.log) -- x64 864a81415333，x86 c4d923198dc4。已备份，保留原规则。31 组中 25 组有条件自动接入（80.65%），其余 6 组需宿主接入。
- [x] 10:54 正式版重启 -- [普通权限复核](demos/window-styler/out/device-1226/rollout/dynamic-restart.json)仍有 5 窗已绑定、2 窗登记、3 窗未接管。普通权限不能复核两个登记窗口内的按钮，以下 70% 采用同版本重启前的同权限结果。
- [x] 15 XAML Islands 最小化换肤与还原 -- Windows Terminal 同类三键标题。[隔离宿主](demos/window-styler/out/device-1226/rollout/island-check.log)验证还原首帧、原键折叠、过期点击拦截、保留输入和拖动。
- [x] 15 XAML Islands 内容桥与拖动子窗分步重建 -- Windows Terminal 同类窗口。[3 项隔离回归](demos/window-styler/out/device-1226/rollout/bridge-check.log)通过，桥与输入区重建时序[连续 10 次](demos/window-styler/out/device-1226/rollout/bridge-race.log)通过。
- [x] 15 XAML Islands -- Windows Terminal。最小化期间[核对同一窗口标题树](demos/window-styler/out/device-1226/rollout/island-surface-admin.json)，1 个标签控件、3 个替代键、无原键。未还原或点击用户终端，功能验证沿用隔离宿主。
- [ ] 14 CoreWindow 与 ApplicationFrameHost 分属不同进程 -- Windows 设置。当前窗口缺少可接入的标题布局和原生按钮替换接口。Windows SDK 中 DWMWA_CAPTION_BUTTON_BOUNDS 为只读，镜像整个非客户区会改变其他标题元素。
- [ ] 04 Chromium Views -- Edge 主窗。标签栏与窗口键共用布局。[Chrome 150 对应源码](demos/window-styler/out/device-1226/rollout/host-gap/browser_desktop_window_tree_host_win.cc)显示普通主窗即便启用 Mica 也不预留完整系统标题行。未改主题，未将 Chrome 代码当作 Edge 的现场验证。
- [ ] 05 Electron 页面或合成标题 -- QQ。未取得独立原生标题容器。安装包可枚举 277 个 CSS 文件，内容无法直接作为样式表读取，仍缺页面布局和原命令入口。
- [x] 05 Electron 原生叠加 -- ChatGPT 主窗已由 303 接管，[现场状态](out/framework-pass/site/live.log)。遮盖旧按钮并转换命中，未验证应用内部自动化命令。
  - 构建期方案仍需宿主接入。[现场三键容器](demos/window-styler/out/device-1226/rollout/dynamic-live.md)位于文档外，需在窗口构造前切换标题模式并接入页面布局。 安装包的 Windows 主窗及分离窗创建时均指定隐藏式标题与原生叠加，主题和缩放变更会重新设置叠加层。未发现原生标题配置开关。[Electron 的 Windows API](https://www.electronjs.org/docs/latest/api/base-window#winsettitlebaroverlayoptions-windows-linux)只提供颜色、符号颜色和高度，移动与隐藏按钮接口限 macOS。
- [x] 12 MFC / BCGControlBar Pro Ribbon -- NTLite 主框架已通过 [303 普通与最大化测试](out/framework-pass/prism/ribbon-final.log)。
  - 早期记录。已按[直属功能区](demos/window-styler/out/device-1226/rollout/bcg-summary.json)区分主框架和所属窗，[扫描回归](demos/window-styler/out/device-1226/rollout/registration-final.log) 27 项通过。静态 BCG 当时未接入，现使用原始命中与采色回退。

- [x] 20 Qt Widgets 单行网格标题 -- 本机 Qt 软件见下表，尚未确认其中哪款使用此变体。[正式构建回归](demos/window-styler/out/device-1226/rollout/qt-check.log)通过 10/10，包含三层窗口的首绘、重建和撤销。
- [x] 20 Qt Widgets 复合控件标题 -- [Qt 5.15.2](demos/window-styler/out/device-1226/rollout/qt5/test.log) 与 [Qt 6.11.1](demos/window-styler/out/device-1226/rollout/qt-check.log) 宿主测试均通过。原布局承载 1 至 3 键，保留菜单，支持换肤、重建和撤销。未计为微信实机通过。
- [ ] 20 Qt / MMUI 自绘标题 -- 微信登录窗。已确认标题所有者，待接入原布局及按钮命令。

## 桌面软件

| 窗口架构 | 对应软件 | 探测依据与范围 |
|---|---|---|
| 01–03 Tauri / WebView2 | CC Switch、Clash Verge | CC Switch 在 Windows 使用 03 系统外框，01 自绘三键仅适用于 Linux。Clash Verge 有 02 独立拖动区和系统外框切换。 |
| 04 Chromium Views | Google Chrome、Microsoft Edge | 浏览器主框架。个人 - Edge 与 Microsoft Edge 指向同一文件。 |
| 05 Electron / Chromium | 123云盘、迅雷、OpenCode、QQ、ChatGPT | QQ 和 ChatGPT 有 Chromium 现场窗口。ChatGPT 快捷方式指向 OpenAI.Codex 包。各页面标题布局仍按实际结构区分。 |
| 09 Win32 原生窗口与对话框 | Everything、VMware Workstation Pro | VMware 的 vmwarewui.dll 含原生窗口、对话框和标签控件。 |
| 12 MFC | Bandicam Portable | 主程序 bdcam.exe。桌面入口本身是 NSIS 启动器。 |
| 17 WPF / PlatformUI | Visual Studio 2022 | 现场 HwndWrapper 与 PlatformUI。 |
| 22 Delphi VCL | Dev-C++、UltraISO Portable | UltraISO.exe 为 VCL，便携入口为 AutoIt。 |
| 23 DuiLib | 华为手机助手 HiSuite | 入口与皮肤框架。 |
| 24 TXGui / GF | QQ音乐 | GF.dll 和 QQMusic_GFWrapper.dll。 |
| 25 Office NetUI / Ribbon | Word、Excel、PowerPoint | Office 文档标题。内嵌 WebView2 页面单列。 |
| 20 Qt 5.15.14 / MMUI | 微信 | [登录窗结构](demos/window-styler/out/device-1226/rollout/weixin/4168-1247200.json)确认 mmui::TitleBar 有两个 XButton 和一个 XTextView。未发现可独立加载的 Qt5Widgets.dll，未验证会话主窗。 |
| 12 MFC / BCGControlBar Pro Ribbon | NTLite | [现场结构](demos/window-styler/out/device-1226/rollout/ntlite.log)确认 Afx 主框、BCGPRibbonBar、BCGPRibbonStatusBar、BCGPGridCtrl 和 #32770 所属对话框。 |

## 其他安装软件、系统工具及子窗口

| 窗口架构 | 对应软件 |
|---|---|
| 05 Electron 工作台 | Visual Studio Code |
| 07 WebView2 嵌入页面 | Windows 备份、Microsoft Store、照片、计算器、Office、微信输入法、Windows Performance Analyzer / Recorder、WSL Settings。只表示页面技术。 |
| 08 Shell DirectUI | 文件资源管理器、控制面板、Windows 工具、屏幕键盘、讲述人 |
| 09 Win32 标准窗口、对话框 | 7-Zip File Manager、注册表编辑器、磁盘清理、恢复驱动器、字符映射表、资源监视器、远程桌面连接、碎片整理和优化驱动器、iSCSI 发起程序、Windows 内存诊断、ODBC 数据源、虚拟网络编辑器、Application Verifier、GPUView、GDIBench、Git Bash（mintty）、运行 |
| 09 / 12 经典 Win32 与 MFC | 经典记事本、计算器、截图工具、画图、系统配置、系统信息、Spy++。同名商店应用另列。 |
| 08 / 09 / 12 MMC 管理控制台 | 本地安全策略、打印管理、服务、高级安全 Windows Defender 防火墙、计算机管理、任务计划程序、事件查看器、性能监视器、组件服务、Active Directory 站点和服务、ADSI 编辑器、Hyper-V 管理器 |
| 10 Win32 MDI | [Microsoft Query 空工作区](out/framework-pass/title-insets/mdi-dpi/rows.json)有同线程 MDIClient，合并文档见[运行时测试](out/framework-pass/title-insets/mdi-runtime.log)。 |
| 11 控制台或终端宿主 | 命令提示符、Windows PowerShell、Git CMD、Python、Node.js、Go、Rustup、WSL、VM2API、VS 开发者命令行、Qt 环境命令行、Azure 命令行。标题归实际终端宿主。 |
| 13 Windows SDK Ribbon | 文件资源管理器的可见功能区。其余正文归 08。 |
| 14 Windows.UI.Xaml / UWP | 设置、计算器商店版、Dolby Audio Premium、Realtek Audio Console、放大镜、讲述人、ELAN 触控板和指点杆设置、系统打印与捕获对话框 |
| 15 桌面 XAML Islands | 任务管理器（标题由 296 接管，正文含 DirectUI 与 XAML）、Windows 终端、Photos (Preview) 的桌面岛组件。截图工具商店版检出 Windows XAML 与 Composition，具体标题待核。 |
| 16 WinUI 3 / Microsoft.UI.Xaml | 商店版记事本、画图、实时字幕、语音访问、WSL Settings、照片。部分同时含原生外框或 WebView2。 |
| 17 WPF / PlatformUI | Blend for Visual Studio、Visual Studio 实验实例、VSIX Installer、Windows PowerShell ISE、Windows Performance Analyzer / Recorder、Hyper-V 快速创建 |
| 17 / 18 WPF 与 WinForms 混合 | Visual Studio Installer、MultiPoint Dashboard、MultiPoint Manager、Hyper-V 快速创建、Windows PowerShell ISE |
| 18 Windows Forms | Spreadsheet Compare、IIS 管理器、MultiPoint Log Collector、Windows App Cert Kit、Azure Compute Emulator 管理界面、Win 10 L 图标包安装器 |
| 19 Avalonia | 上次记录的 Watt Toolkit 已不在当前注册清单，未发现其他明确主程序。 |
| 20 Qt Widgets | Qt Assistant、Designer、Linguist、Qt Maintenance Tool、Pixel Tool、QDBusViewer、QDistanceFieldGenerator、CMake GUI |
| 20 / 21 Qt Widgets 与 Qt Quick | Qt Creator、Qt Design Studio、AMD Software、macdowsOSDesktop（本机项目）、WindowChanger 设置界面（Qt Quick） |
| 22 Delphi VCL | StartAllBack 配置器、MacTray、MacType Tuner、[MacType Wizard](demos/window-styler/out/device-1226/rollout/extra-dialogs.json)（MacWiz 转给 MacTray 的 TfrmWizard） |
| 24 TXGui / GF 子窗 | QQ音乐的听歌识曲入口 |
| 25 Office NetUI 与伴随工具 | Office LTSC 2021 文档、Microsoft Graph。Office 语言首选项另有 MFC 线索，遥测日志入口含 WebView2。 |
| 26 Java AWT / Swing | JDK 21 的 JConsole、Android JDK 随附 JConsole。javaw 是宿主，具体应用决定界面。 |
| 27 Flutter Windows | 微信输入法、AI 录音笔、隔空传送共用入口。[设置面板单红灯](out/framework-pass/flutter-rounding/report.md)已实测，传送面板已实测，录音笔独立页面待核。 |
| 28 Tcl/Tk | Python IDLE、Git GUI、gitk、wish / wish86 |
| 31 Windows Media Player 皮肤 | Windows Media Player Legacy 的皮肤模式。系统对话框归 09。 |

## 便携软件与附带工具

本机有文件的工具单独列出。安装包、维护目录和开发副本不计成新增安装软件。

| 窗口架构 | 对应软件 |
|---|---|
| 06 CEF | 心情助手维护目录内的 cefwin32 组件，未确认独立主窗 |
| 09 Win32 | Dism++、Winfile、HCU、Windows Update Blocker、360 急救工具、AeroGlassGUI、Rufus（系统对话框）、CPU-Z（MFC 分页对话框） |
| AutoIt / Win32 | Black Glass Enhanced（系统对话框，未确认主窗） |
| 12 MFC | Bandifix、鸿蒙工具箱桌面版、Spy++、系统版本转换工具、Windows 媒体创建工具 |
| 16 WinUI 3 | MicaForEveryone |
| 17 WPF | Universal x86 Tuning Utility、Office Tool Plus、BongoCatUI、BoosterX |
| 18 WinForms | HiSuite Proxy、MPOGPUFIX、Optimizer、PowerSettingsExplorer、Windows 11 轻松设置、ZyperWin++ |
| 20 / 21 Qt | OCAuxiliaryTools、XTtools |
| 22 VCL | Resource Hacker、OldNewExplorer 配置器 |
| 29 Iced / winit | huawei-pc-manager-bootstrap |
| 30 MiaoUI Lite | DWMBlurGlass，两份副本按一套模板处理 |
| SFML | Bongo Cat Mver 带框主窗已验证，无框模式保持原样。 |
| GLFW（窗口创建层） | breeze。设置窗与渲染窗分别归类。 |

## 安装、卸载和其他入口

| 窗口架构 | 对应软件 |
|---|---|
| NSIS / Win32 卸载对话框 | 123云盘、华为手机助手、微信、微信输入法、Dev-C++ |
| Inno Setup / VCL | MacType、NTLite 卸载器 |
| Windows Installer | Go、Node.js 卸载入口 |
| Qt 维护工具 | Qt 安装与卸载入口 |
| HTML Help | 7-Zip Help |
| 控制台及安装入口 | Active Directory 轻型目录服务安装向导、Python Launcher、Debuggable Package Manager、Node.js 附加工具安装脚本 |

## 待核与排除项

- [ ] 20 Qt / MMUI -- 微信会话主窗。核实登录后标题与原键布局。
- [ ] CoreAI -- ClickToDoApp。系统包 API 和 Shell 均返回同一注册路径，但目录不存在，读取清单返回 0x80070002。保留入口，未计入可用主窗。
- [x] MFC / Win32 分页对话框 -- CPU-Z。[两种位数的 15 个模板](demos/window-styler/out/device-1226/software/cpuz-templates.json)结构一致，含带最小化键的系统标题和标签控件。按 09 归并，不另计新样式。
- [x] Win32 系统对话框 -- Rufus。[10 个模板](demos/window-styler/out/device-1226/software/portable-inner.json)中有 1 个带最小化键、6 个带系统菜单且无最小最大化键、3 个无系统菜单。带系统菜单的 7 个模板已重放，另 3 个无原生窗口键，不新增命令。
- [x] 09 AutoIt / Win32 -- Black Glass Enhanced。[低完整性副本](demos/window-styler/out/device-1226/rollout/glass-tray.log)使用空目标列表，启动时观察到无标题文字、无子控件的 AutoIt v3 GUI 工具窗和隐藏脚本宿主，未发现常驻可见主窗。未改原配置。已重放的系统对话框单列，托盘选项页未验证。
- [x] 09 易语言 WTWindow 固定分页图形主窗已有[原行实测](out/framework-pass/pages/report.md)，旧记录如下。
  - 初次探测 -- Windows 超级管理器。[隔离启动](demos/window-styler/out/device-1226/rollout/utility-structure.log)记录 CPageControl、_EL_PicBox、_EL_ShapeBox 等 11 种路径，[结构树](demos/window-styler/out/device-1226/rollout/utility-structure/11836-67438378.json)无独立标题候选。[扫描测试 28 项通过](demos/window-styler/out/device-1226/rollout/selection-registration.log)。当时未将单个图片控件推断为窗口命令。后续通过完整结构、位置、颜色与按钮图形确认。
- [x] 同名经典应用与商店版按不同入口分列。网页、文档、卸载器、驱动、运行库和后台组件详见明细，不参加独立主窗计数。

[历史适配、测试和部署记录](TODO-history.md) · [当前逐项探测明细](窗口架构探测明细.md) · [现场窗口快照](demos/window-styler/out/device-1226/rollout/owner-live.md) · [窗口适配交接](窗口适配交接.md)
