本项目隶属于 [macdowsOS](https://github.com/aiboqiao6/macdowsOS)

[窗口适配标准](窗口适配标准.md)

# macdowsOS WindowChanger

WindowChanger 在支持的 Windows 标题栏左侧显示 macOS 风格的关闭、最小化、最大化按钮。控制器常驻托盘，Qt Quick 界面按需启动。界面布局参考 [MicaForEveryone](https://github.com/MicaForEveryone/MicaForEveryone)。

## 当前运行版本 · 2026-12-30

[本机启动](out/release-20261230-measured/WindowChanger-DWM.lnk) · [完整包](out/release-20261230-measured/WindowChanger-Verified.zip) · [实测报告](out/framework-pass/measured-rows/report.md) · [网页标题](out/framework-pass/regions/web.md) · [203 个入口](out/framework-pass/regions/coverage.md) · [待验条件](out/framework-pass/regions/pending.md)

StartAllBack 切换菜单栏样式后，新开一个文件夹窗口。控制器按真实控件树选择经典菜单行或功能区，分别测量普通和最大化的客户区。Windows 7、10、11 三档在本机均通过新开、最大化、还原、最小化和恢复检查。见[原窗对照和测试范围](out/framework-pass/measured-rows/report.md)。

标题行按实际命令、拖动区、业务占用和可用空间判断。三灯悬停显示 ×、−、+，按下加深，失焦变灰。原行无法接管时，符合条件的窗口使用带名称的圆角外围框。原入口直接启动的其他程序可能仍需托盘检查。已核对 203 个启动入口。历史清单中仍有 22 个独立主窗待验，另有登录后页面等单独场景。

此前的 [MAUI 动态让位](out/framework-pass/regions/maui.md)、[SDL 3、LÖVE 和 JUCE](out/framework-pass/regions/engines.md)及 [GTK 3 和 GTK 4 宿主适配](out/framework-pass/toolkits/gtk.md)保留原始记录。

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

## reserved 历史说明

[通用发布包](out/release-20261227-reserved/WindowChanger.zip) · [本机入口](out/release-20261227-reserved/README.md) · [现场核验](out/framework-pass/README.md) · [通用留位实测](out/framework-pass/reserved/report.md) · [设置和任务管理器实测](out/framework-pass/paired/report.md)

原生组合标题、WinForms 停靠式标题、WPF 和 PlatformUI 复用窗口消息处理 DWM 边框。可编译的宿主程序和框架 DLL 可用 [CMake 接入](demos/window-styler/universal-runtime.md#dwm-与自动接管)统一转发目标内的 DWM 调用。当时桌面从 [reserved 目录](out/release-20261227-reserved/README.md)运行，已启用无桌面事件订阅模式。x86 宿主按需启动。

301 已增加标准三键系统标题的通用匹配，Electron 已接入的单行标题支持为三灯留位并保留业务控件。见[使用条件](demos/window-styler/README.md#通用留位)。

静态 Qt 5/6 标准单关闭弹窗和桌面 XAML 三列标题已更新。文件资源管理器已接管。设置的右侧原位置已变为拖动区，左侧三灯复用原无障碍对象。设置和任务管理器可使用[本机启动入口](out/release-20261227-reserved/README.md)重开。QQ、微信、Edge 等仍未接管，见[剩余清单](未适配窗口清单.md)。详见[本机证据](out/framework-pass/dispatch/report.md)及[历史适配器去向](out/framework-pass/fusion/lineage.md)。

## 历史采色版本

[采色回退记录](out/framework-pass/contour/report.md) · [独立发布包](out/release-20261227-sampled/WindowChanger.zip)

在 sampled 包中，x64 开启 STYLER_SAMPLED_CAPTIONS。原布局无法隐藏关闭键时，QQ 和微信登录窗可用单红灯和采色覆盖层。旧位置鼠标点击已拦截，应用内部无障碍命令仍可能存在。登录后的主窗未验收。任务管理器圆角和边框、资源管理器按钮尺寸见实机记录。此项单独验收，与 row 版本范围分开。

## 使用

Windows SDK Ribbon 的自动路径使用 301。窗口线程确认扩展 NetUI 标题、系统图标槽、拖动命中及快速访问命令间隙后，在客户区左端放入灯组。功能区和业务按钮保持原位。只有停靠区或空间不足时保留原控制键。

当前以 `WindowStyler.exe --background --dwm-only` 运行，启动时核对已有可见窗口，后续仅处理已接入 DWM 转发的宿主通知，无桌面事件订阅。已打开的任务管理器已接管。未链接的窗口重新打开后可使用 Launch 入口，也可手动接管或暂停后恢复自动接管。切换启动参数前先从托盘还原并退出。

默认模式下，启动完整包中的 `WindowChanger\WindowStyler.exe`。开启自动接管后，控制器按规则处理现有窗口，后续窗口由已接入的宿主通知。普通启动不订阅桌面创建事件。启动和恢复自动接管时也检查已有的隐藏标准标题，窗口保持隐藏。已最小化的窗口可在保持最小化的情况下接入，未就绪者等待首次还原。内置适配器直接执行接管，省去单独的布局预检。适配器仍按实际控件、架构和权限判断能否操作。未匹配的窗口保留原按钮。

- **规则**　全局设置可由进程名、窗口类覆盖，窗口类优先。可以在窗口列表选择目标，也可以输入名称。切换标题栏主题、背景材质或圆角时，系统不支持的属性会保留原值。
- **窗口管理**　按标题、进程、窗口类、框架或状态筛选，手动接管或还原单窗。手动还原会暂停自动接管。
- **框架适配器**　显示当前运行包的实际注册项，可按 x64、x86 筛选。相同框架可分别注册两个架构。
- **应用设置**　控制自动接管和登录自启，支持全部还原及退出。关闭设置窗口会保留托盘控制器。

## DWM 接管范围

原生菜单、Windows SDK Ribbon 和桌面 XAML Islands 由自动适配器管理边框，按框架布局放置左侧三灯。可编译的宿主还可在调用处拦截 DWM 边框读写和原三键输入。接入方式及只写属性的恢复限制见[运行说明](demos/window-styler/universal-runtime.md#dwm-与自动接管)。现有第三方程序直接发出的全部 DWM 调用未被统一拦截。各框架的实际覆盖见[交接记录](窗口适配交接.md)。

## Visual Studio 2022

打开 [macdowsOS WindowChanger.sln](macdowsOS%20WindowChanger.sln)。工程通过 VS C++ Makefile 项目调用 MSBuild、PowerShell 和 CMake，支持 Debug、Release 及 x64、x86。构建目录为 `demos/window-styler/out/vs-x64` 和 `out/vs-Win32`。生成的 `MacdowsWindowStyler.sln` 包含各原生库和测试目标。主界面使用 x64，完整包需要构建两种架构。

```powershell
./build.ps1 -Architecture x64 -Configuration Release -WithX86
./demos/window-styler/package-universal.ps1
```

VS 的 x64 工程和命令行 `-Run` 都会构建同配置的 Win32 宿主，并把清单内的运行文件放在主程序旁的 `x86` 目录。已有控制器在启动时读取配置，更新后需从托盘还原并退出，再启动新构建。单独构建 Win32 可用 `./build.ps1 -Architecture Win32`。使用 `-WithX86 -Action Clean` 时只清理清单中内容未改动的副本，独立 Win32 构建目录保留。

默认目录构建完成后，可以运行 [archive-retired-runtime.ps1](demos/window-styler/archive-retired-runtime.ps1) 预览旧产物数量。本次双架构构建使用 `-PeerX64` 选择 `out/peer-x64` 和 `out/vs-Win32`。加 `-Archive` 会把同架构、同配置、同模块的旧版本和对应导入库移到 `demos/window-styler/out/retired-*`，每批保留原路径与 SHA-256 清单。仅构建过一种架构时指定 `-Architecture x64` 或 `-Architecture Win32`。发布目录不受影响。

默认构建启用平台支持的内置适配器，包括 Win32、Qt Widgets、Qt Quick、WPF、PlatformUI、Windows Forms、FluentAvalonia、WinUI 3、XAML Islands、NetUI、DuiLib 和 TXGui。MFC 和 Infragistics 需要对应开发库。x64 Release 自动查找本机匹配的 MinGW 和附加 Qt SDK。可用 `-QtRoot`、`-QtMinGWRoot`、`-QtMsvcKits`、`-MfcSdk`、`-UltraToolbarsDirectory` 指定路径。

需要 VS 2022 C++ 桌面工具、Windows SDK、CMake、.NET SDK、.NET Framework 4.8 目标包、Qt 6.5+ x64（含 Quick 私有头文件及 Quick Controls 2）。WinUI 3 使用 `out/winui3-sdk` 的投影，缺失时由 `prepare-winui3-sdk.ps1` 使用 Windows App Runtime 2 和 WebView2 元数据生成。完整打包需要 x64 JDK 21。额外研究夹具通过 `-FrameworkResearch` 构建。

Swing、Electron 等需要应用配合的宿主集成见[运行包说明](demos/window-styler/universal-runtime.md)。实际文件以包内 `runtime-manifest.json` 为准。历史验收记录见[待办](TODO.md)和[现场报告](demos/window-styler/out/device-1225/panels/owner-report.md)。

有同级 `macdowsOS Files` 源码仓和 Qt Shader Tools 时，WindowChanger 前端会在构建时嵌入 Files 的操作提示和玻璃着色器。通过 CMake 的 `STYLER_FILES_SOURCE` 可指定 Files 源码仓的路径。连接中断或规则保存未获确认时，前端会显示共享提示。独立构建仍可在状态区查看错误。
