# 本机窗口架构适配 TODO

- [x] 05 Electron / Vue 2 内联消息框、无标题确认框与全窗关闭槽 -- 迅雷便携版。新增[书签](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/inline1/inline-title.png)、[取消确认](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/inline1/inline-cancel.png)与[资料编辑](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/plain1/fullscreen-close.png)。[内联窗](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/inline1/report.log)和[全窗](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/plain1/report.log)在 Electron 22 隔离样窗通过首显、原目标点击、缩窄、样式重建、重载、撤销及正文位置核对。[26 项反例](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/negative-final.log)排除菜单、业务事件、命令混用及重复结构。按 [6 个页面](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/stage5/captions.json)构建[并排副本](out/release-20261226-inline/Electron%20Vue%20Font%20-%20WindowChanger.lnk)，[764 文件读回](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/copy-inline.log)。未执行账号和下载逻辑，桌面安装版未接入。
- [x] 20 Qt Widgets 公共插件 -- Qt Design Studio 精简套件 6.8.7。[正式包隔离样窗](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/compat/commands/msvc2022_64/result.log)通过主窗三键、关闭拦截、菜单、文档、面板重显、换肤、工具窗与对话框命令及重新绑定。
- [x] 04、05、14 标题所有者探测 -- Edge、ChatGPT、Windows 设置。[18:36 现场](demos/window-styler/out/device-1226/rollout/owner-live.md)分别确认 Views 兄弟节点、文档外叠加、跨进程标题。QQ 仍无法细分。29 窗、22 种签名，11 个候选中 5 个直接绑定（45.45%）。终端处于最小化，结合[此前结构](demos/window-styler/out/device-1226/rollout/vue-font-live.md)及[同一任务管理器窗口专项](demos/window-styler/out/device-1226/rollout/fresh-probe.log)合计 7/11（63.64%）。这三项新识别均未计入适配。
- [x] [更新包](out/release-20261226-inline/WindowChanger.zip)与[本机入口](out/release-20261226-inline/) -- [1,517 项](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/ship-inline.log)和[33 个启动入口](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/inline-links.log)通过。原生宿主和主控不变，未重启。自动接入条件仍为 25/31（80.65%）。
- [ ] 13 Windows Ribbon -- 文件资源管理器。[隔离 SDK 试验](demos/window-styler/out/device-1226/rollout/host-gap/ribbon-dynamic/test.log)在快速访问栏插入未声明命令后集合有变，但属性返回 0x80004005，未生成可用按钮，已撤销。额外菜单行会下移功能区，未采用。

- [x] 05 Electron / Vue 2 字体图标行与单键标题槽 -- 迅雷便携版。按渲染函数和样式匹配主窗、BT、新建任务和预创建任务 [4 页](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/stage2/captions.json)。保留外层链接与内层图标处理器。[隔离测试](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/check1/report.log)首显、四次点击、缩窄、重建、重载、撤销及正文布局通过。[主窗](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/check1/font-strip.png) · [所属窗](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/check1/dialog-slot.png)。[并排副本](out/release-20261226-vue-font/Electron%20Vue%20Font%20-%20WindowChanger.lnk) [764 个文件读回](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/copy.log)，只向样式表追加规则。未执行账号和下载逻辑。桌面安装版资源非标准 ASAR，单列待接入。
- [x] 20 Qt Widgets 公共插件 -- Qt Design Studio 精简套件 6.8.7。仅启动插件复用 6.4.1 MSVC 公共 ABI，私有布局路径不变。[Designer 实机隔离](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/compat/probe.log) 主框首绘通过，6 块面板、1 个文档已有灯组。4 块面板记录到首绘，另 2 块尚未绘制。[同套件 7 个入口](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/compat/scan.log)匹配。
- [x] 02 Tauri 独立拖动区和 Material UI -- Clash Verge。单键须有标题或对话框语义，排除工具栏、带标记和菜单的业务键。[隔离验证](demos/window-styler/out/tauri-title/material-20261226-181303.log)通过。[更新主题](demos/window-styler/out/device-1226/rollout/host-gap/tauri/install-guard.log)其余配置逐字节不变，未重启服务。实际重载时机由宿主决定。
- [x] 18:26 本机部署 -- [发行包](out/release-20261226-vue-font/WindowChanger.zip) · [主控](out/release-20261226-vue-font/WindowChanger/WindowStyler.exe) · [本机入口](out/release-20261226-vue-font/)。[1,517 项](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/ship.log)及 [33 个入口](demos/window-styler/out/device-1226/rollout/host-gap/web-controls/links.log)通过，含 21 个 Qt 入口。[主控及 x86、x64 宿主已启动](demos/window-styler/out/device-1226/rollout/vue-font-activation.log)，规则未变。按架构有条件自动接入仍为 25/31（80.65%）。
- [ ] [18:26 现场](demos/window-styler/out/device-1226/rollout/vue-font-live.md) -- 27 窗 21 种签名。11 个候选中 5 个已绑定、终端结构已确认，同一任务管理器窗口有[位置记录](demos/window-styler/out/device-1226/rollout/fresh-probe.log)和[隔离输入专项](demos/window-styler/out/device-1226/rollout/glass-private.log)，合计 7/11（63.64%）。设置、Edge、QQ、ChatGPT 待接入。[ChatGPT 的 Windows 主框和分离窗口](demos/window-styler/out/device-1226/rollout/host-gap/caption-options.log)均在创建前指定原生叠加。
- [x] 20 Qt Widgets 原生主框、停靠面板和多文档子窗 -- Qt Designer、Qt Creator。修复加载多文档插件后主框被跳过的问题。[Designer](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/designer2/temp%20profile/observer.log) 首绘接入主框、6 个面板、1 个文档，[Creator](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/creator2/temp%20profile/observer.log) 首绘接入主框。两者保留原菜单。[MSVC](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/frame/check1/msvc2022_64/result.log) 和 [MinGW](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/frame/check1/mingw_64/result.log) 验证三键、还原、关闭否决、工具窗、对话框、刷新和撤销重绑。[正式包联测](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/frame/final.log)通过，环境变量已恢复。
- [x] 20 Qt Widgets 启动入口 -- Assistant、Designer、Linguist、PixelTool、QDBusViewer、QDistanceFieldGenerator 的两套 x64 工具链，以及 Qt Creator 和 Qt Design Studio。[静态检查](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/frame/scan.log) 16 项匹配，排除 2 个调试辅助程序后生成 14 个 Qt 入口。[本机共 25 个快捷方式](out/release-20261226-qt-frame/)均[读回一致](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/frame/links.log)。[正式包](out/release-20261226-qt-frame/WindowChanger.zip) 内置 host/QtHost.exe，[1,515 项校验通过](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/frame/publish.log)。独立启动入口不计为自动接入，仍为 25/31（80.65%）。
- [x] 20 Qt Widgets 停靠面板与多文档子窗 -- Qt Designer 两个工具链、Qt Creator、Qt Design Studio。通过标准插件启动，使用 PE 导入表、Qt 版本与插件哈希选择同架构组件。[四个入口兼容，另排除 ARM64 和无 Widgets 的编译工具](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/imports.log)。[MSVC](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/msvc2022_64/result.log) 和 [MinGW](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/mingw_64/result.log) 隔离样窗在首显已有两类标题，关闭并恢复面板、样式刷新后文档仍在。四个安装程序仅核对入口，未将静态结果计作实机全窗口验收。
- [x] 20 Qt 启动工具 -- [本机 15 个入口](out/release-20261226-qt-host/)已[读回核对](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/links.log)。[通用包](out/release-20261226-qt-host/WindowChanger.zip) [1,514 项通过](demos/window-styler/out/device-1226/rollout/host-gap/qt-start/ship.log)，解压后可用 host/Build-QtHost.ps1 编译，当前机器已在包外编译好。原启动方式保留，有条件自动接入仍为 25/31（80.65%）。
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
- [ ] 31 WMS 独立皮肤 -- Windows Media Player Legacy。[/layout 与本机类型库核查](demos/window-styler/out/device-1226/rollout/wms-layout/report.md)显示三个视图均关闭系统标题，皮肤使用位图热区，未找到可保留原有内容的横向自动布局。保留原皮肤，不计入自动接入。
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
- [ ] [12:56 本机样本](demos/window-styler/out/device-1226/rollout/fresh-live.md) -- 5 窗有绑定标记，Windows Terminal 有替代标题结构，任务管理器另经输入和重绘核验，现场覆盖 7/10（70%）。Edge、QQ、ChatGPT 尚未接管。有条件自动接入 25/31（80.65%）。全机功能验收尚未完成。

- [x] 09 Win32 系统对话框 -- 任务管理器、注册表编辑器、管理控制台等 16 个来源。[系统布局清单](demos/window-styler/out/device-1226/rollout/system-results.md) 71/71（100%），其中 67 个原始模板重放、4 个真实子窗。复用 301，不新增按程序名匹配的规则。
- [x] 09 Win32 双微调框 -- 系统配置。[两个微调框](demos/window-styler/out/device-1226/rollout/system-20c408f-1.log)保留输入框关联和数值。
- [x] 09 Win32 树选择窗、扩展组合框与工具栏标签窗 -- 远程桌面连接。[树节点展开与选择](demos/window-styler/out/device-1226/rollout/system-a254c2d-2.log)、[组合框与工具栏状态、最小化还原](demos/window-styler/out/device-1226/rollout/system-8895f5b-1.log)通过。三种模板均检查首绘、标题命中、主题刷新、关闭否决和卸载。
- [x] 09 Win32 HEX 输入窗与 ColumnListBox 单列、五列表和需求列表 -- 注册表编辑器。[真实隔离实例](demos/window-styler/out/device-1226/rollout/resource-verified.log)四窗刷新均保留控件和标题命令。红灯菜单命令关闭四窗，二级子窗退出后父窗可用。三类数据前后相同。未模拟物理指针，未计入日常桌面现场覆盖。

- [x] 09 Win32 带最小化键的所属输入窗 -- Visual Studio 错误查找工具 errlookui.dll。[所属窗重放](demos/window-styler/out/device-1226/rollout/owned-edit-1.log)保留 8 个子控件、两个输入框及其选区。
- [x] 09 Win32 带最小化键的所属报告窗 -- .NET Framework 4.8 SDK 程序集绑定日志查看器 flogvwrc.dll。[所属窗重放](demos/window-styler/out/device-1226/rollout/owned-report-1.log)保留 13 个子控件及报告列表选择状态。
- [x] 两种布局只扩展同线程且非弹出的标准数据窗，保留原所属关系。首绘、刷新取消旧点击、最小化还原、关闭否决和卸载通过。含镜像与自绘反例的 [x64](demos/window-styler/out/device-1226/rollout/owned-fixed-modal-x64.log) 和 [x86](demos/window-styler/out/device-1226/rollout/owned-fixed-modal-Win32.log) 各 228 项通过。复用已有模板，291 的分母不变。
- [x] 11:59:48 部署 -- [此前版本](out/release-20261226-owned/WindowChanger.zip)与[运行目录](out/release-20261226-owned/WindowChanger/WindowStyler.exe)。[清单 1502 项](demos/window-styler/out/device-1226/rollout/owned-package.log)，[含清单 1503 个文件逐字节一致](demos/window-styler/out/device-1226/rollout/owned-archive.log)。[控制器与两个宿主启动](demos/window-styler/out/device-1226/rollout/owned-activation.log)，用户规则不变。
- [ ] [11:59:52 同权限现场核验](demos/window-styler/out/device-1226/rollout/owned-live.md) -- 7/10（70%）。命令提示符两窗、Visual Studio、Universal x86 Tuning Utility、CC Switch 共 5 窗有绑定标记。Windows Terminal 和任务管理器另有 2 窗确认替代结构。样本增加了任务管理器。Edge、QQ、ChatGPT 仍未接管。有条件自动接入 25/31（80.65%），整机未通过。

- [x] 09 Win32 只读列表和双列表多选 -- Office BCSRuntimeRes、Visual Studio TfsProviderUI。保留列表内容、多选状态及原命令。覆盖独立窗和镜像所属窗。[x64](demos/window-styler/out/device-1226/rollout/selection-modal-x64.log) 和 [x86](demos/window-styler/out/device-1226/rollout/selection-modal-Win32.log) 各 186 项通过。缺少焦点的列表不走专用规则，同线程所属模态窗可保留原通用路径。
- [x] 09 Win32 可折叠详情、带分隔符的多行输入、首显后填充的帮助窗 -- Office GrooveIntlResource、Visual Studio TfsProviderUI、VsWizUI。[8 个模板](demos/window-styler/out/device-1226/rollout/locale-owned-final.log)含 7 个所属窗。原有帮助命令全部保留。
- [x] 09 Win32 动画进度窗 -- Office STSUCRES。[原始模板](demos/window-styler/out/device-1226/rollout/locale-main12.log)保留 12 个直属控件，旧按压在刷新后取消，最小化、还原和标题重设通过。
- [x] 09 中英文语言资源对话框 -- Office、Visual Studio 等。扫描 799 个文件，1 个为空。444 条标题资源按内容合并为 383 个，跳过已覆盖结构并去重后，[291/291 个布局通过](demos/window-styler/out/device-1226/rollout/localized-coverage.json)。核对首绘、红灯命中、控件总数、关闭否决与卸载。285 个使用系统控件，[6 个使用私有控件占位](demos/window-styler/out/device-1226/rollout/locale-private6.log)，仅验证标题框架。此前附带组件 94 个单列。均复用 301，无新增应用规则。
- [x] 11:47 双架构部署 -- [上一版压缩包](out/release-20261226-selection/WindowChanger.zip)与[运行目录](out/release-20261226-selection/WindowChanger/WindowStyler.exe)。[校验清单 1502 项](demos/window-styler/out/device-1226/rollout/selection-package.log)，另含清单文件。旧控制器正常退出，[新版控制器及两宿主启动](demos/window-styler/out/device-1226/rollout/selection-activation.log)，用户窗口规则未变，旧发布目录保留。
- [ ] [11:48:59 同权限现场核验](demos/window-styler/out/device-1226/rollout/selection-live.md) -- 6/9（66.67%），5 窗绑定，Windows Terminal 有三个替代键、原键不可见。Edge、QQ、ChatGPT 尚未接管。按既有架构组仍为 25/31（80.65%）有条件自动接入，未达到整机验收。

- [x] 09 AutoIt / Win32 -- Black Glass Enhanced。[低完整性副本](demos/window-styler/out/device-1226/rollout/glass-tray.log)使用空目标列表，启动时观察到无标题文字、无子控件的 AutoIt v3 GUI 工具窗和隐藏脚本宿主，未发现常驻可见主窗。未改原配置。已重放的系统对话框单列，托盘选项页未验证。
- [ ] 09 易语言 WTWindow 分页和图形控件 -- Windows 超级管理器。[隔离启动](demos/window-styler/out/device-1226/rollout/utility-structure.log)记录 CPageControl、_EL_PicBox、_EL_ShapeBox 等 11 种路径，[结构树](demos/window-styler/out/device-1226/rollout/utility-structure/11836-67438378.json)无独立标题候选。[扫描测试 28 项通过](demos/window-styler/out/device-1226/rollout/selection-registration.log)。未将图片控件推断为窗口命令，待宿主提供标题布局和动作。

- [x] 09 Win32 多行标签与底部命令 -- Microsoft 手写输入组件 TipRes.dll。保留当前页和三个原按钮。
- [x] 09 Win32 双列表与双下拉框 -- Git 随附的 Tcl/Tk 8.6。保留两个输入框的选区、定高自绘和标准列表的选择、下拉框条目及数据。
- [x] 09 Win32 带上下文帮助的报告列表 -- Visual Studio 解决方案组件 vssln.dll。保留报告列表选中项、两个下拉框和只读编辑框。换肤时取消待执行的旧命令，新的帮助命令仅触发一次。
- [x] [补扫其他 GUI 目录](demos/window-styler/out/device-1226/software/additional.json)共 3643 个 DLL，8 个缺少 MZ 文件头。36 条标题资源对应 24 个不同内容，跳过结构已覆盖的 21 个。[新增 3/3](demos/window-styler/out/device-1226/rollout/additional-coverage.json)与此前 91 个合计 94/94。[隔离重放](demos/window-styler/out/device-1226/rollout/additional2.log)含两个所属窗，首绘、命中、关闭否决和卸载恢复均通过。复用与运行包哈希相同的 301，未加载来源软件业务代码，未增加应用规则。
- [ ] [11:31 同权限现场复核](demos/window-styler/out/device-1226/rollout/additional-live.md)确认 6/9（66.67%）。5 窗有绑定标记，最小化的 Windows Terminal 另有三个替代键，原键已不可见。Edge、QQ、ChatGPT 仍未接管。按组有条件自动接入 25/31（80.65%），整机未通过。
- [ ] 13 Windows SDK Ribbon -- 文件资源管理器。隔离 SDK 样窗的[菜单试验](demos/window-styler/out/ribbon13/menu-probe/menu2.log)可隐藏原键且三个菜单槽均命中，但[画面](demos/window-styler/out/ribbon13/menu-probe/test.png)显示测试菜单和快速访问标题分成两行。排除此方案，未改实机功能区。

- [x] 09 Win32 带上下文帮助的多输入框 -- 360 急救工具。两个[原始对话框](demos/window-styler/out/device-1226/rollout/edit-help1.log)含一个所属窗。5 个编辑框保留内容、选区、修改标志与只读状态。换肤取消旧的关闭和帮助操作，新帮助命令各触发一次。
- [x] 09 Win32 自绘变高列表工具窗 -- ELAN 触控板收藏工具。[原始列表](demos/window-styler/out/device-1226/rollout/list-tool2.log)保留选中项、条目数据、字符串存储和变高自绘样式。只替换已有关闭键，未加载驱动或执行厂商绘制回调。
- [x] 09 Win32 内嵌 ActiveX 的设置对话框 -- Microsoft Office 原稿纸设置。使用[真实 ColorDropButton](demos/window-styler/out/device-1226/rollout/color1.log)和原始模板，在隔离桌面用 ATL 承载控件。首绘、刷新、关闭否决和卸载后 29 个直属控件及 OLE 实例验证通过。未启动 Word 或打开文档。
- [x] 09 Win32 附带组件的标准对话框 -- Office、Visual Studio、Windows SDK、Windows Performance Toolkit、VMware、VSTO、JDK、Chrome 附带组件、OneDrive、WSL、QQ 音乐、Windows 照片导入、ELAN。按原生命令分为[关闭 59 个](demos/window-styler/out/device-1226/rollout/remaining-close.log)、[关闭和最小化 3 个](demos/window-styler/out/device-1226/rollout/remaining-minimize.log)、[关闭和最大化 1 个](demos/window-styler/out/device-1226/rollout/remaining-maximize.log)，另补齐此前只有探测结果的[关闭 11 个](demos/window-styler/out/device-1226/rollout/supplement-close.log)和[关闭和最小化 1 个](demos/window-styler/out/device-1226/rollout/supplement-minimize.log)。
- [x] 09 附带组件模板累计验收 -- [91/91（100%）](demos/window-styler/out/device-1226/rollout/companion-coverage.json)，本轮 79 个，此前 12 个。扫描 2961 个文件，2 个文件缺少 MZ 文件头，未作为可加载组件。363 条带标题资源按内容合并为 225 个模板，再按窗口与控件结构合并为 91 种。12 份日志均核对首绘、红灯命中、控件数、关闭否决和卸载还原。均沿用 301，未新增应用规则或架构计数。该比例仅表示隔离重放，未核验全部应用的实际绘制。
- [x] 新版独立启动 -- [运行文件](out/release-20261226-tabtool/WindowChanger/WindowStyler.exe)与[压缩包](out/release-20261226-tabtool/WindowChanger.zip)位于同一发布目录。[启动前校验](demos/window-styler/out/device-1226/rollout/companion-launch.log)通过 1502 个文件，窗口规则未变。未替换旧目录或修改开机设置。
- [ ] 新版现场验收 -- [11:24 采样](demos/window-styler/out/device-1226/rollout/companion-live.md)与[运行三分钟后复核](demos/window-styler/out/device-1226/rollout/companion-confirm.md)均确认 5/9（55.56%）。命令提示符两窗、Visual Studio、Universal x86 Tuning Utility、CC Switch 已绑定。Windows Terminal 已登记且最小化。Edge、QQ、ChatGPT 的主窗仍需宿主布局和命令接入。

- [x] 09 Win32 单标签控件属性工具窗 -- Microsoft Office 的 Visio Viewer（VVIEWER.DLL）。[原始模板](demos/window-styler/out/device-1226/software/template-inspection/tabtool-after/sources.json)从[未匹配](demos/window-styler/out/device-1226/software/template-inspection/tabtool-before.json)变为[可接入](demos/window-styler/out/device-1226/software/template-inspection/tabtool-after.json)。301 在首绘前替换原有关闭键，保留标签页选择和关闭否决。仅接受同线程、单个直属、能接受键盘焦点的标准标签控件，排除自绘、按钮式和垂直标签。[原始模板重放](demos/window-styler/out/device-1226/rollout/tabtool-real1.log)通过。[x64](demos/window-styler/out/device-1226/rollout/tabtool-x64.log) 与 [x86](demos/window-styler/out/device-1226/rollout/tabtool-Win32.log) 各 150 项通过，包含镜像所属窗、首显后填充、标题样式重设、灯色和卸载。

- [x] 09 Win32 初始最小化双富文本框 -- Windows MultiPoint Server。[原始模板](demos/window-styler/out/device-1226/software/template-inspection/rich/sources.json)沿用 301，[与原生对话框对照](demos/window-styler/out/device-1226/rollout/rich3.log)通过。首次还原时第一个编辑框按系统行为全选。之后换肤、最大化、最小化、还原和卸载均保留独立选区、内容、修改标志和只读状态。以上两个模板都在隔离桌面重放，未运行来源软件的业务逻辑。

- [x] 双架构发布包 -- [独立新版](out/release-20261226-tabtool/WindowChanger.zip)已[核验全部 1503 项](demos/window-styler/out/device-1226/rollout/tabtool-verified.log)。Windows 拒绝重命名旧目录，[14 个进程仍占用旧包文件](demos/window-styler/out/device-1226/rollout/tabtool-locks.log)。保留旧目录和旧压缩包，未结束其他程序。新版已于 11:23 从独立目录启动。

- [ ] 11:13 现场复核 -- [旧版启动后](demos/window-styler/out/device-1226/rollout/rich-live.md) 5/9 确认绑定（55.56%），Windows Terminal 仅登记，Edge、QQ、ChatGPT 未接管。控制器于 11:10:44 [以代码 0 退出](demos/window-styler/out/device-1226/rollout/rich-launch.log)，原因未确认。[退出后](demos/window-styler/out/device-1226/rollout/tabtool-live.md) 0/9（0%）。桌面软件架构探测 22/22，有条件自动接入 25/31（80.65%）。两项均归 09，不重复计数。

- [x] 09 Win32 复合控件系统对话框 -- Visual Studio Tools for Office 2010 安装组件、Windows 照片导入、WSL 远程桌面组件、Windows Performance Toolkit。按样式和控件组合去重后，[7 个原始模板](demos/window-styler/out/device-1226/software/template-inspection/compound/sources.json)均通过[正式版识别](demos/window-styler/out/device-1226/software/template-inspection/compound-report.json)与[隔离重放](demos/window-styler/out/device-1226/rollout/controls-compound.log)，含 6 个所属窗，其中 1 个使用镜像布局。沿用 [301 同版 DLL](demos/window-styler/out/device-1226/rollout/compound-binaries.json)，保留原窗口可用命令。首绘、红灯左对齐与命中、换肤取消旧命令、标题刷新、关闭否决和卸载恢复均通过。扩展下拉框选择与条数、微调值与关联编辑框、工具栏勾选均保持。未启动来源软件，未增加应用规则或架构计数。

- [ ] 11:03 现场复核 -- 正式控制器已退出，[11:03 样本](demos/window-styler/out/device-1226/rollout/compound-live.md)的 10 个标题窗口均无绑定或替代结构标记，覆盖 0/10（0%）。10:51 的 70% 仅为历史记录。[隔离控制器](demos/window-styler/out/device-1226/rollout/idle1.log)运行 150 秒后仍能响应，随后正常退出。未确定正式版退出原因。

2026-12-25。当前按标题所有者和布局机制分成 31 个工作组。既定支持条件下代码与隔离验收 31/31（100.00%），有控制器自动路径的工作组 25/31（80.65%）。01、02、13、14、30、31 的目标布局需要宿主接入。05 的自绘和原生叠加仍需页面与主进程接入。整机尚未验收，不能从分组比例推算实际窗口接管率。补查便携文件与皮肤资源后，新增 29–31。wxMSW 分页框继续归 09。按同一标题结构合并不同程序、版本、进程位数及子窗，不因不同功能按钮数量单独计数。

每组同时核对主窗和所属窗、仅关闭和双键、三键、业务键、拖动、主题、缩放、重建、状态切换与卸载。先复用历史结果，缺项只测一次代表布局。隔离通过即在交付宿主启用。同一轮处理完一组，不把已验收变体重新列为新任务。

## 12 月 26 日现场验收

- [x] 09:30 13 Windows SDK Ribbon 工具窗 -- 文件资源管理器使用同类功能区，主窗仍需宿主资源与初始化入口。隐藏加载并在首次显示前交还工具窗样式，修复停靠区裁剪、延迟创建和权限收起后残影。[原业务栏](demos/window-styler/out/ribbon13/palette-dock/x64-existing/test.log)、[空栏](demos/window-styler/out/ribbon13/palette-dock/x64-empty/test.log)、[自动生成栏](demos/window-styler/out/ribbon13/palette-dock/Win32-absent/test.log)各三层，首显、收起和重载共 27 项窗口像素检查。验证关闭否决、原命令、尺寸切换、模态归属、主题、设置与卸载。[普通窗回归](demos/window-styler/out/ribbon13/normal-final/x64-existing/test.log)通过。圆点 12 DIP，系统槽宽 32 px（144 DPI）。窗口 DC 样本不含独立标题文字，不据此认定原生文字或逐帧合成已验收。[更新宿主包](demos/window-styler/out/ribbon13/publish-release.log)并[核验](demos/window-styler/out/ribbon13/verify-release.log)，原生控制器未切换。

- [x] 09:03 05 Electron 原生叠加模态标题 -- Electron 37.3.1 在非活动桌面通过[三层模态](demos/window-styler/out/electron05/modal-title.json)、[全屏退出](demos/window-styler/out/electron05/full-screen-title.json)、[首显重载](demos/window-styler/out/electron05/startup-reload.json)、[页面路由](demos/window-styler/out/electron05/routes-file.json)四项。父窗禁用时原位变灰，子窗关闭否决、标题重建和权限变化保留，恢复后拒绝旧命令。单、双、三键均为 12 DIP 圆点和 20 DIP 槽位。已[更新宿主模块](demos/window-styler/out/electron05/publish-modal.log)并[复核 1502 个文件](demos/window-styler/out/electron05/verify-modal.log)，原生控制器和规则未更换。归入现有组，不增加现场计数。
- [x] 08:44 [同权限结构复核](demos/window-styler/out/device-1226/rollout/deployed-roles.md)覆盖 6/10，含 5 个已绑定和 1 个最小化的 296 窗口。仅检查标题角色，未读取正文或改变终端状态。05 原生叠加容器与系统框线索冲突时优先保留原生叠加分类，未据此自动接管；[离线测试](demos/window-styler/out/device-1226/rollout/registration-final.log) 27/27。

- [x] 08:43 15 XAML Islands -- Windows Terminal 同类三列标题。原先无父级通知的拖动子窗偶发晚于首帧恢复，改为缺少子窗时优先在同一 UI 线程接收创建事件，仍在创建结束后交接。验证最小化换肤、内容桥与拖动区不同创建顺序、灯组内部替换、失效点击、焦点和撤销。[正式构建](demos/window-styler/out/device-1226/rollout/bridge-check.log) 3/3，[重建时序](demos/window-styler/out/device-1226/rollout/bridge-race.log) 10/10。已切换 x64 864a81415333，x86 保持 c4d923198dc4，备份 previous-20261226-084307，保留规则。[部署核验](demos/window-styler/out/device-1226/rollout/verified-island.log) 31 组、72 项宿主文件、106 项关键文件，现场 5/10。
- [x] 22 VCL -- MacType Wizard。MacWiz 的 MacTray.exe 和 -wizard 参数与 MacTray 的 TfrmWizard 资源相符。12 BCG -- NTLite 直属功能区独立识别，排除嵌套、表格、状态栏。26 项离线测试通过。

- [x] 08:29 桌面 22/22 框架归类。12 MFC / BCGControlBar Pro Ribbon -- NTLite。[隔离观察](demos/window-styler/out/device-1226/rollout/ntlite.log)确认主框及所属窗，关闭请求后正常退出。其 0x164800CC 对话框无完整系统标题，不能由系统框路径直接接管。
- [x] 08:27 20 Qt Widgets 单行网格标题和复合命令标题。[Qt 6 回归](demos/window-styler/out/device-1226/rollout/qt-check.log) 10/10，[Qt 5 独立宿主](demos/window-styler/out/device-1226/rollout/qt5/test.log)三层通过。复核 [单键](demos/window-styler/out/device-1226/rollout/title-1.png)、[双键](demos/window-styler/out/device-1226/rollout/title-2.png)、[三键](demos/window-styler/out/device-1226/rollout/title-3.png)截图。微信只确认登录窗结构。两种布局保留在原工作组。
- [x] [正式包](out/WindowChanger.zip) [核验 1502 项](demos/window-styler/out/device-1226/rollout/final-stage.log)，[正常切换](demos/window-styler/out/device-1226/rollout/activation.log)至 35226108fb4e，Win32 保留 c4d923198dc4，备份 out/previous-20261226-082708。复核 31 组路由与 72 个宿主文件。[部署后](demos/window-styler/out/device-1226/rollout/latest.md) 29 窗、22 种签名、10 个候选，5 已绑定、1 仅登记、4 未标记，绑定率 50%。

- [x] [首次扫描](demos/window-styler/out/device-1226/owner-report.md) 28 窗、20 种签名，控制器未运行。复用 12 月 24 日安装清单。安装资源中发现原生叠加选项和内嵌对称三列模板，归入 05，不增加架构分母。
- [x] 05 内嵌对称三列标题已完成宿主适配。灯组随物理左栏布局，窄窗借用另一侧余量。创建时移除叠加，提交完成才显示，重建复用同步方法，无新增轮询或实时观察器。[12 组隔离结果](demos/window-styler/out/electron05/balanced-overlay.json)覆盖主窗、所属窗、嵌套工具窗、镜像、反向、缩放、选区、窄窗、重建、重载、禁用、命令和卸载。标准宽度中心偏移不足 0.02 CSS 像素。[标题栏截图](demos/window-styler/out/electron05/balanced-overlay.png)。[正式包](out/WindowChanger.zip)已核验 1501 项。未修改第三方安装文件。
- [x] [07:31 启动后快照](demos/window-styler/out/device-1226/active/owner-report.md) 35 窗、22 种签名，11 个候选中 5 个有绑定标记（45.45%），其中 4 个最小化。控制器沿用原规则。现场绑定与整机视觉验收分开统计。
- [ ] 1 个可见 Ribbon 和 3 个 Chromium 合成标题仍需宿主接入或确认标题所有者。1 个最小化 XAML 岛仅登记，另有 1 个无框 Qt 窗待确认是否有标题。仅核对新增或发生变化的布局。

## 12 月 25 日现场验收

- [x] 23:28 第 09 组命令对话框补齐分类。[7 份已知资源](demos/window-styler/out/device-1225/panels/command-layouts.json)按正文角色区分四按钮和五按钮分页、链接、编辑、组合、滑块、报表。[逐项复核](demos/window-styler/out/device-1225/panels/command-verified.json)命中 7/7，排除业务菜单和额外编辑框。隐藏状态 9 窗均不计入现场。[分类单测](demos/window-styler/out/device-1225/panels/registration-suite.log)通过 24 项。复用既有宿主验收。

- [x] 23:17:34 [新包现场快照](demos/window-styler/out/device-1225/panels/owner-report.md)。23 窗、17 种签名，核对 105 个部署文件。7 窗中 4 个已绑定、1 个独立结构已确认，共 5/7（71.43%）。6 个最小化，未做现场外观检查。仍缺两个 Electron 的宿主入口。
- [x] 23:17 [正式包](out/WindowChanger.zip)已切换，双架构 a3311a9933b7、c4d923198dc4。[1501 文件及构建对照](demos/window-styler/out/device-1225/panels/verify-release.log)和[摘要](demos/window-styler/out/device-1225/panels/verified.json)。[控制器 8836、双宿主 14588 和 19852](demos/window-styler/out/device-1225/panels/activate.log)运行，用户规则不变。[上版备份](out/previous-20261225-231712/)。
- [x] 23:21 增量分类核对。按控件角色与数量区分单双标签、两项与四项复选，[模板扫描](demos/window-styler/out/device-1225/panels/roles-layouts.json)由 83 组细分为 85 组。[隔离捕获](demos/window-styler/out/device-1225/panels/role-fixture.log)及[离线复核](demos/window-styler/out/device-1225/panels/roles-verified.json)命中 8 份模板的 7 种布局，排除业务菜单和编辑框。10 个隐藏实例均排除，不计入现场覆盖率。[原快照离线回放](demos/window-styler/out/device-1225/panels/replay/owner-report.json)与原报告 SHA-256 相同。
- [x] 23:03 [系统控制面板增量](demos/window-styler/out/device-1225/panels/layouts.json)。34 个此前未入可执行文件表的 CPL 模块，216 个模板按内容去重为 190 份。34 个嵌入页、14 个无系统菜单模板、160 个单关闭、8 个三键声明。单关闭按现有 09 模态框和缩放网格处理，不重复验应用。表中仅为资源结构，不计为现场接管。
- [x] 09 重叠式系统选项面板。7 种正文覆盖 8 个三键声明。[x64](demos/window-styler/out/device-1225/panels/test-x64.log) 和 [Win32](demos/window-styler/out/device-1225/panels/test-Win32.log) 隔离各通过 397 项。验证主窗、镜像所属窗、二级所属窗、嵌入页、初显前挂载、主题和样式刷新、正文重建、三种命令与单至三键切换、关闭否决及撤销。仅重放结构，不启动系统设置业务。

- [x] 23:00 第 05 组 Electron 隐藏全屏标题。[原生行为](demos/window-styler/out/device-1225/release/early-api.json)显示退出全屏时即使没有 show 事件也会露窗。已[隔离验证](demos/window-styler/out/electron05/full-screen-title.json)三层窗口单至三键、全屏和自助终端模式、退出再撤回、隐藏重载、回调中取消显示、恢复最大化、关闭否决、过期与撤销。首显各一次。已[发布](demos/window-styler/out/device-1225/release/publish-fullscreen.log)并[核对正式包](demos/window-styler/out/device-1225/release/verified-final.json) 1501 个文件。
- [x] [当前交付包](out/WindowChanger.zip)与现场报告使用同一份清单。部署核对增加其余 29 个宿主文件，共核对 105 项，含全部 71 个宿主文件。只列主要入口，共用依赖见清单。

- [x] 22:53 第 05 组 Electron 片段路由标题。[复现](demos/window-styler/out/device-1225/release/routes-before.json)地址改变后原命令被拒绝。[本地](demos/window-styler/out/electron05/routes-file.json)和[打包协议](demos/window-styler/out/electron05/routes-packaged.json)已通过。主窗和两层子窗、首显前换页、历史返回、禁用和恢复、标题重建、可见/隐藏/最小化重载、关闭否决及卸载。仅由主进程指定固定片段，默认仍核对完整地址。已[同步宿主](demos/window-styler/out/device-1225/release/publish-routes.log)和[核验 ZIP](demos/window-styler/out/device-1225/release/verified-routes.json) 1501 项。未重启控制器，现场比例不变。

- [x] 22:42:35 [正式版现场快照](demos/window-styler/out/device-1225/release/owner-report.md)。23 窗、17 种签名。7 个目标中控制台两窗、WPF 和 Tauri 共 4 窗有绑定标记（57.14%），Terminal 仅有独立结构证据，合计 5/7（71.43%）。6 窗最小化，外观未验。与 22:15 相比少一个已绑定 WPF，多一个最小化 Chromium 外框，样本不同。
- [x] 已核对[两个安装包的扩展声明和九份内置插件清单](demos/window-styler/out/device-1225/panels/extension-roles.json)。公开声明中 QQ 扩展提供资源管理器菜单与 COM 服务，Codex 的两个 AppExtension 都是 Copilot 键提供程序，未声明 AppExtensionHost。插件 interface 仅见展示和能力元数据。未发现能在创建前设置窗口选项并交入页面标题行的接口。未改安装文件。
- [ ] 两个待接入窗口分别为 Electron 原生叠加和仅剩合成子窗的最小化外框。后者只复用历史分类，未确认页面标题所有者。
- [x] 按包入口、路径和摘要区分编译 XAML 与 WebView2 混合宿主。多份历史快照复用 2 种布局，新增待核实 0 种。[离线分类测试](demos/window-styler/out/device-1225/release/registration-suite.log) 22 项通过。
- [x] 22:39 已切换正式目录及 ZIP，原版本在 [备份目录](out/previous-20261225-223937/)。[校验](demos/window-styler/out/device-1225/delta/verify-release.log) 1501 个文件，双架构模块 2bbe416ce20a 和 cbff33413215。保留用户规则，[启动](demos/window-styler/out/device-1225/delta/activate.log)后确认控制器 2900、双宿主 19720 和 21484 在运行。

- [x] 22:36 第 15 组三列内容框架、设置与关闭。两份编译资源共享同一布局。[普通窗](demos/window-styler/out/device-1225/delta/band-main.log) 25 项和[所属窗](demos/window-styler/out/device-1225/delta/band-owned.log) 30 项通过。已修复原 ICommand 误走 StackPanel 分支的空指针。镜像视口和辅助功能读数均在左缘，槽宽 20 DIP，圆点 12 DIP。保留设置菜单、正文选区、提示锚点和页面导航。验证隐藏首显、权限变化、旧命令失效、整根重建和撤销。提示控件使用折叠占位模拟，仅限提供标题交接的宿主。
- [x] 22:30 [增量 XAML 分类](demos/window-styler/out/device-1225/delta/xaml/scope-review.json)。375 个增量目录，35 个资源文件，440 块按摘要去重为 313 份，89 份带标识。复用 35 份，新增 54 份共 292737 个节点、125 个匹配作用域。42 份模板字典，3 份无同作用域命名匹配，2 份同意页，2 份已有浮动拖动标题，2 份三列设置栏，建议工具栏、对话框命令和缩略图各 1 份。仅凭名称未计入现场接管。
- [x] 22:30 第 14 组 [CoreWindow 三列留白文字标题](demos/window-styler/core-presenter-session.h)。[主次视图](demos/window-styler/out/device-1225/delta/inset.log)和[冲突交还](demos/window-styler/out/device-1225/delta/inset-conflict.log)隔离通过。Frame、Page、两至四行正文、隐藏整根替换、首帧、换页、单至三键、镜像、编辑选区、旧按钮失效、空模板和恢复均已验证。红灯距左边最多 0.000062 DIP，槽宽 20 DIP，圆点 12 DIP。外框提供真实命令与原键抑制，未计为跨进程自动接管。
- [x] [22:15 只读快照](demos/window-styler/out/device-1225/delta/owner-report.md)共 24 窗、18 种签名。新增提示窗不具备标题。7 个目标中通用标记 5 个、独立证据 1 个，共 6/7（85.71%）。5 个最小化，未做现场外观检查。新增[模态分类](demos/window-styler/out/device-1225/delta/modal-classification.log)保留客户区边框和冲突扩展样式，已绑定的 301 对话框仍归 09。

- [x] 22:13 第 09 组关联库弹窗。[模板清单](demos/window-styler/out/device-1224/owner-resources.json)按文件摘要合并后共 6 份库，11 个带系统标题的模板归为 7 种布局。3 种普通按钮和文本组合沿用已验结果。[新增检查](demos/window-styler/out/device-1225/delta/library-roles.log)排除重复引用，保留不同扩展样式。进度条、列表框、空模板后挂正文、红黄双键这 4 种布局分别验证独立窗和镜像所属窗。[x64](demos/window-styler/out/device-1225/delta/modal-x64.log)和 [Win32](demos/window-styler/out/device-1225/delta/modal-Win32.log)各 60 项通过，144 DPI 下灯槽 30 像素，实际绘制中心色匹配，正文状态、最小化还原、刷新、关闭否决、撤销正常。两份 301 与发布包一致。关联库静态资源不计为现场窗口。

- [x] 22:09 第 09 组补齐带客户区内边框的单关闭模态框。[控制台入口分类](demos/window-styler/out/device-1225/root/owner-report.md)共 112 条，按摘要去重 96 份，8 条有消息框导入，[资源扫描](demos/window-styler/out/device-1224/console-templates.json)得到 3 个单关闭模态模板，1 个带 WS_EX_CLIENTEDGE。[分类检查](demos/window-styler/out/device-1225/delta/console-roles.log)通过。静态 Qt 6.9.3 向导复用既有 301 记录，归 20。未启动被扫描程序。
- [x] [隔离夹具](demos/window-styler/research/win32-menu/owned-sheet.cpp)复现 5 个编辑框、4 个标签和 1 个按钮。[x64](demos/window-styler/out/device-1225/delta/edge-x64.log)和 [Win32](demos/window-styler/out/device-1225/delta/edge-Win32.log)各 44 项断言通过。独立及所属窗分别覆盖常规与镜像，验证首显、两次标题和主题刷新、原键同步隐藏、关闭否决、内边框、编辑选区及撤销。镜像菜单按反向逻辑序号核对。两份 DLL 与正式目录 SHA-256 一致，沿用现有 301，无需重启。以上为结构和事件检查，未计入现场分母。

- [x] 21:57 已发布 05 可信页面自行刷新。[旧版页面刷新](demos/window-styler/out/electron05/renderer-before.json)和[首次显示前刷新](demos/window-styler/out/electron05/startup-before.json)均曾丢失标题。Electron 37.3.1 非活动桌面的[本地文件](demos/window-styler/out/electron05/renderer-reload.json)与[打包协议](demos/window-styler/out/electron05/renderer-packaged.json)均通过。页面 location.reload() 后可见主窗无额外显隐、隐藏所属窗只显示一次、最小化嵌套窗保持最小化，验证导航否决、关闭否决、不同来源和查询串交还。另有[首显前重载](demos/window-styler/out/electron05/startup-reload.json)三种情况各仅显示一次。[宿主模块发布](demos/window-styler/out/electron05/publish-renderer.log) · [正式包与 ZIP 1501 项](demos/window-styler/out/electron05/verify-renderer.log)。本项要求主进程和可信页已接入，现场计数不变。

- [x] 21:51 发布 15 多岛搜索栏根控件重挂修复。[旧版丢失接管](demos/window-styler/out/island15/root-before.log)时原生桥与正文都还在，替换整个 UserControl 后灯组不再出现。修复后[隔离 35/35](demos/window-styler/out/island15/root-fix.log)通过，覆盖 144 DPI 主窗和三种镜像所属窗、正文布局、先挂空控件再装行、旧命令失效、空档撤销。仅当标题源为空时临时接收 XAML 布局通知，挂载或撤销即解除。[x64 构建](demos/window-styler/out/island15/root-release-x64.log) · [目录与 ZIP 1501 项](demos/window-styler/out/island15/root-verify.log) · [双宿主启动](demos/window-styler/out/island15/root-deploy.log) · [前版备份](out/previous-20261225-215050)。使用 21:24 的桌面数据离线核对正式版 76 个入口，未复测现场窗口。

- [x] 21:42 [软件增量对照](demos/window-styler/out/device-1225/delta/comparison.json)。安装记录、应用包、开始入口和快捷方式共 516 条，逐条对照无增减。1205 个历史路径中原有的 57 个不可用，其余 1148 个修改时间均未晚于基线。这是元数据核对，未重跑应用或重新计算所有文件摘要。

- [x] 21:38 发布 15 多岛搜索栏内容刷新修复。适配器 296 为 x64，沿用上一版 Win32 库。[构建](demos/window-styler/out/island15/content-release-x64.log) · [正式目录与 ZIP 1501 项](demos/window-styler/out/island15/content-verify.log) · [运行中的控制器和两个宿主](demos/window-styler/out/island15/content-deploy.log) · [前版备份](out/previous-20261225-213851)。以下五项隔离结果来自对应修复阶段，已通过的变体不重复运行。现场比例来自 21:24 的快照。

- [x] 15 [窗口命令和方向切换 29/29](demos/window-styler/out/island15/command.log)。实测最小化、最大化及还原，换肤后关闭权限沿用原菜单，恢复权限时旧按钮失效。普通和镜像布局互换仍保留物理左侧灯组，不兼容的内容恢复系统标题并解除接管。
- [x] 15 标题容器保留时更换内容。原先在[清空内容](demos/window-styler/out/island15/content-before.log)后无法保留接管，改为响应原 UserControl 的 Content 变化。主窗、三种镜像所属窗的[内容重挂与空档撤销 29/29](demos/window-styler/out/island15/content-fix.log)通过。原控件移除后取消旧请求，保留正文和原窗口命令，撤销后再次挂载不再接管。
- [x] 15 组合重建。标题岛和三片透明输入层同时撤下，正文保留。修复了[新岛先返回时丢失接管](demos/window-styler/out/island15/joint-before.log)的问题。等待期间原命令可用，最后一片输入层到位后统一切换，支持无父通知创建。[隔离检查 33/33](demos/window-styler/out/island15/joint-fix.log)通过。[x64](demos/window-styler/out/island15/joint-release-x64.log) 和 [Win32](demos/window-styler/out/island15/joint-release-Win32.log) 已构建，296 在 x64 启用。[正式包核验](demos/window-styler/out/island15/joint-verify.log) · [运行实例](demos/window-styler/out/island15/joint-deploy.log) · [前版备份](out/previous-20261225-212957)。
- [x] [21:24 现场报告](demos/window-styler/out/device-1225/root/owner-report.md)。23 窗，17 种签名。7 个标题中通用标记 5 个、独立结构证据 1 个，共 6/7（85.71%）。与 21:09 相比，搜索栏已不在快照中，未发现新增标题结构。5 个最小化窗口未做外观检查。签名 Electron 原生叠加仍缺宿主入口。
- [x] 15 桌面 XAML 多岛搜索栏。覆盖三键主窗和镜像单键、两种双键所属窗。[隔离用例](demos/window-styler/research/xaml-probe/filter-band-check.h)在 144 DPI 核对左侧 20 DIP 灯槽、12 DIP 圆点、三色、样式重写、紧凑切换、正文选区、关闭否决及撤销。[输入层延迟重建](demos/window-styler/out/island15/filter-before.log)曾恢复原按钮，修复后[通过 69/69](demos/window-styler/out/island15/filter-check.log)。[单独销毁标题岛](demos/window-styler/out/island15/filter-source-before.log)曾提前结束接管，修复后[通过 25/25](demos/window-styler/out/island15/filter-source.log)。两套均含一次加载检查，不累加为不同架构。已核验[正式目录与 ZIP](demos/window-styler/out/island15/band-verify.log)并[启动宿主](demos/window-styler/out/island15/band-deploy.log)，[前版备份](out/previous-20261225-212341)。

- [x] [21:09 现场报告](demos/window-styler/out/device-1225/transfer-live/owner-report.md)。24 窗、18 种签名。8 个标题中 5 个有绑定标记，2 个有 296 替代灯组证据，共 7/8（87.50%）。5 个最小化窗口未做现场外观检查，剩余 1 个为签名 Electron 原生叠加。[初次扫描](demos/window-styler/out/device-1225/transfer/owner-report.md)中的无系统标题多桥搜索栏已通过同权限只读查询确认。仅在同一有效租约内由适配器确认原键已隐藏、灯组已布局并可接收输入时计入。拒绝访问或超时保留待判定。[分类测试](demos/window-styler/research/test-device-registration.py) 14/14。
- [x] 08 与 13 交接已在正式包启用。[x64](demos/window-styler/out/shell08/transfer-release-x64.log) 和 [Win32](demos/window-styler/out/shell08/transfer-release-Win32.log) 构建完成。[正式目录与 ZIP 核验](demos/window-styler/out/shell08/transfer-verify.log) 1501 项通过，[控制器及两宿主](demos/window-styler/out/shell08/transfer-deploy.log)已切换，[前版备份](out/previous-20261225-210537)。
- [x] 08 与 13 动态交接。[18 项隔离检查](demos/window-styler/out/shell08/transfer.log)验证原生导航窗在同线程直接 Ribbon 出现时交还，最后一个停靠区隐藏或销毁后核对标题再接回。保留编辑选区与同一租约，支持镜像、换肤、静默显隐、创建和销毁、按压中交接和撤销。新业务菜单、隐藏页和自绘框不强接。样本为 Win32 导航和停靠区结构，不代表已接入第三方 Ribbon 内部。144 DPI 三槽各 30 像素，三色一致。报告分开记录 301 已绑定导航及交还标题。
- [ ] 05 签名原生叠加。根据 [Electron 构造选项](https://www.electronjs.org/docs/latest/api/base-window) 和 [setTitleBarOverlay](https://www.electronjs.org/docs/latest/api/browser-window#winsettitlebaroverlayoptions-windows-linux)，Windows 上创建时选择是否显示原生控件，运行时样式接口只提供背景、符号颜色和高度。现场宿主的[公开设置](https://developers.openai.com/codex/app/settings/)未列出切换系统标题或加载标题组件的入口。仓内唯一 Electron 工程为隔离夹具。现场启用仍需宿主提供主进程创建和可信页面接入。

- [x] [Win32 交还与清理 19/19](demos/window-styler/out/lifecycle/hidden-negative.log)。自绘客户区保留原绘制和换肤，普通与镜像、启动前和运行期间创建均覆盖。辅助窗不占用请求，暂停及退出释放从未显示的窗口，恢复时重新识别。

- [x] [20:53 新版现场核对](demos/window-styler/out/device-1225/hidden/owner-report.md)。26 窗、19 种签名，沿用 7 个标题候选。5 个有通用绑定标记、1 个有桌面岛替代键结构，合计 6/7（85.71%）。6 窗保持最小化，1 个签名 Electron 叠加标题等待宿主接口。未新增布局。
- [x] 03、09 既存隐藏窗与跳过位置变更通知的首显。修复[首帧漏接管](demos/window-styler/out/lifecycle/hidden-before.log)及创建通知与首显请求竞争。[隔离桌面 34/34](demos/window-styler/out/lifecycle/hidden.log)覆盖控制器启动前创建、暂停期间创建、即时创建、镜像、模拟原生 Tao/WRY 主窗及两级所属窗、SWP_NOSENDCHANGING、批量显示、重复显隐和退出还原。按第一轮可见绘制时原框样式、实际灯项数和提交后的租约检查。启用时只对既存合格隐藏框做一次检查，无新增常驻观察器。x64 隔离验证，[x64 构建](demos/window-styler/out/lifecycle/hidden-release-x64.log)与 [Win32 构建](demos/window-styler/out/lifecycle/hidden-release-Win32.log)成功。[正式包 1501 项](demos/window-styler/out/lifecycle/hidden-verify.log)通过，[已更新运行实例](demos/window-styler/out/lifecycle/hidden-deploy.log)，[前版备份](out/previous-20261225-205216)。

- [x] 05 并列业务区。宿主接入已支持全宽拖动行内 2 或 3 个直接业务区，[隔离 24 组](demos/window-styler/out/electron05/parallel-overlay.json)覆盖主窗和两级所属窗、单键至三键、Flex 正反排、Grid 自动与显式列、80% 至 150% 缩放、镜像与工具区同时切换、输入焦点和选区、权限、旧键失效、否决、重建、重载、卸载。左偏移为 0，槽 20 DIP、圆 12 DIP。已[发布](demos/window-styler/out/electron05/publish-parallel.log)并[核验](demos/window-styler/out/electron05/verify-parallel.log)。只读检查可见叠加窗所在包的标题配置，主窗和独立窗均有原生叠加选项与刷新调用，未发现公开的系统标题开关或标题扩展入口。未修改已安装软件，现场分母及接管数保持不变。

- [x] [正式桌面发现](demos/window-styler/out/lifecycle/create-only.log) 19/19。长期发现只接收窗口创建，隐藏创建的目标等待第一次显示。五轮显隐和改名未增加发现、接管次数，租约不变。暂停、恢复、销毁后按需清理通过。
- [x] [最小化接入与还原](demos/window-styler/out/lifecycle/owner2.log) 36/36。09 标准窗、镜像窗与 03 模拟 Tao/WRY 原生主窗、双键所属窗、单键嵌套窗在最小化时接入，保持焦点、位置、子树、租约。标题切到自绘时首次还原立即交还，恢复系统装饰仅请求外框刷新即可重新接入。结构不完整者在首次还原补试。退出还原原键，保持最小化。实际测试为隔离桌面的 x64 Win32 窗口，未对真实应用逐个重测。
- [x] [20:13 正式版启动](demos/window-styler/out/lifecycle/desktop-launch.log)后[观测](demos/window-styler/out/device-1225/active/owner-report.md) 26 个窗口、19 个签名，6 个自动候选都已最小化，另有 1 个需宿主，绑定 0/7。新版[采集器](demos/window-styler/research/collect-window-types.ps1)按签名分别统计最小化数量，保留原分母，未采集的旧快照显示未知。[离线检查](demos/window-styler/research/test-device-registration.py)覆盖混合状态及无效计数。
- [x] [新包核验](demos/window-styler/out/lifecycle/verify-minimized.log) 1501 项通过。[旧控制器正常退出](demos/window-styler/out/lifecycle/desktop-upgrade.log)，旧包保存在 [previous-20261225-202343](out/previous-20261225-202343)，未修改自启或用户规则。

- [x] [19:57 快照](demos/window-styler/out/device-1225/evening.json)和[增量报告](demos/window-styler/out/device-1225/evening/owner-report.md)共 27 窗、20 种签名。7 个自动候选、1 个需宿主、19 个非标题候选，复用 7 种可见布局，新增 0 种。被遮蔽的 ApplicationFrame 不计入可见标题分母。
- [x] 14 已发布 [双列 CoreWindow 会话](out/WindowChanger/host/core-presenter-session.h)。[主窗、所属窗、原命令三项](demos/window-styler/out/frame14/compact.log)覆盖首次渲染、隐藏时同根更新、嵌套单键、双键、三键、左右镜像、主题切换、返回键、编辑内容、失效输入、换页和交还。红灯距物理左侧最大误差 0.000062 DIP，槽宽 20 DIP，圆点直径 12 DIP。[层级测试](demos/window-styler/out/frame14/layers.log)验证遮挡、分隔线与拖动区内业务控件会交还原键。仅测本机自建视图，系统外框仍需标题所有者协作。[双架构发布](demos/window-styler/out/frame14/publish-compact.log)和[归档校验](demos/window-styler/out/frame14/verify-compact.log)通过。

- [x] [11:51 快照](demos/window-styler/out/device-1225/tool.json)和[现场报告](demos/window-styler/out/device-1225/tool/owner-report.md)记录 25 个窗口、19 种签名。7 个自动候选、1 个需宿主、17 个非标题候选。对照[前次报告](demos/window-styler/out/device-1225/registration/owner-report.md)复用 6 种布局。新增第 9 行已归入 17，未另增架构组。
- [x] [登记采集隔离记录](demos/window-styler/out/device-1225/registration-test.log)验证同一签名内 11 个实例分别统计。[9 项离线检查](demos/window-styler/research/test-device-registration.py)通过。布局去重保留嵌套控件路径和 WPF 所属关系，省略易变的实例名。现场报告按签名列出绑定数和计入分母的窗口数。
- [x] 17 已启用无标题文本、无系统菜单、同线程 WPF 所属工具窗。匹配后仍由 258 验证标题行和命令。[托管检查](demos/window-styler/out/wpf17/tool.log)覆盖一至三键、镜像、模板刷新、命令移交、20 DIP 槽与 12 DIP 圆、关闭否决和撤销。[控制器首显](demos/window-styler/out/wpf17/tool-controller.log)同步接管，首次渲染原键折叠、左偏移 0，[命令记录](demos/window-styler/out/wpf17/tool-actions.log)确认帮助、输入、最大化、还原、最小化和取消关闭。[复核脚本](demos/window-styler/research/wpf-ui-title/check-owned-tool.ps1)支持只读日志。两种架构已[发布](demos/window-styler/out/wpf17/publish.log)，本次 Wpf.Ui 2.1 运行样本为 x64。
- [x] 05 已发布独占 [Canvas 标题](demos/window-styler/out/electron05/canvas-overlay.json)及[本地安全标准协议](demos/window-styler/out/electron05/packaged-title.json)入口。真实 Electron 37.3.1 隔离验证三级窗口、布局重建、缩放、重载、来源拒绝和关闭否决。宿主需在创建前配置并提供原命令。
- [x] 新版 [20:29 快照](demos/window-styler/out/device-1225/profiles.json)及[归属报告](demos/window-styler/out/device-1225/profiles/owner-report.md)共 26 窗、19 种签名，19 个非标题候选。2 个控制台、2 个 WPF（258、282）、1 个原生装饰 Tauri 有通用绑定标记，合计 5/7（71.43%）。桌面岛 296 的同一租约内已核对替代键结构，合计 6/7（85.71%）。[隔离采集](demos/window-styler/out/device-1225/profile-test.log)覆盖 12 个混合实例。
- [ ] 以上 6 窗均最小化，保留用户状态，未做现场外观验收。剩余 1 个签名 Electron 原生叠加标题需主进程和页面接入。

## 设备分类

| 数据 | 数量 | 处理 |
| --- | ---: | --- |
| 桌面窗口 / 含子树签名 | 30 / 24 | 任务栏、桌面、辅助和隐藏窗口留在快照 |
| 安装记录 / 开始菜单 / 包 / 快捷方式 | 69 / 190 / 89 / 168 | 解析快捷入口后 281 个可执行路径 |
| 当前入口、深层目录与便携软件合并 | 1205 | 1032 个 GUI 路径，112 个控制台子系统，4 个其他，57 个不可用 |
| GUI 内容去重 | 905 | 401 条路径按文件哈希复用历史角色，二进制相同仍保留各宿主线索 |
| 标题所有者补查 | 97 路径 / 82 份内容 | 34 模块加载、22 进程启动、22 Shell 调用、6 COM、3 消息框、2 托管，其余为皮肤、服务、原生对话框、XAML 各 1 和 4 个不透明入口。以上仅为初筛线索，归属复核见下表链接 |

[归属与部署报告](demos/window-styler/out/device-1224/owner-report.md) · [逐路径依据](demos/window-styler/out/device-1224/owner-report.json) · [桌面签名](demos/window-styler/out/device-1224.json) · [逐路径分类](demos/window-styler/out/device-1224/device-roles.json) · [资源布局](demos/window-styler/out/device-1224/tauri-layout.json) · [扫描程序](demos/window-styler/research/device-classes.py)

### 12 月 25 日增量分类

- [x] 复用 21:24 桌面快照，按 21:38 正式包核对 76 个入口。对主标题尚未确认的 256 份程序映像[按内容补查](demos/window-styler/research/device-secondary-templates.py)，沿用 62 份快照记录和 48 份同摘要历史记录，另查 146 份。[资源清单](demos/window-styler/out/device-1224/secondary-templates.json)中 3 份含 8 个单关闭模态模板，5 种正文组合均归 09，不重复验收。另有 1 个无系统菜单的标题不增加命令。[分类用例](demos/window-styler/research/test-device-registration.py)验证 2 个正例和 12 个排除项。仅归类对话框，不推断主窗。

- [x] 对 3 份入口和 160 份关联库做[按内容补采](demos/window-styler/research/device-owner-resources.py)，[资源结果](demos/window-styler/out/device-1224/owner-resources.json)排除 148 个全零对话框。两份文件的 BCG 样式资源只有名称，静态 BCG 自绘主框仍待可编译的框架入口，旧版按矩形平移的实验不纳入。6 份库包含系统标题对话框，涉及 4 个入口。直接导入与间接线索分别记录，未计入主窗验收。

- [x] [窗口快照](demos/window-styler/out/device-1225/windows.json)共 28 窗、22 种子树签名。复用 1205 条软件路径和[结构补采](demos/window-styler/out/device-1225/owner-roles.jsonl)，[归属报告](demos/window-styler/out/device-1225/owner-report.md)列出 9 个自动候选、2 个需宿主接入、1 个待判定和 16 个非标题候选。候选仅代表识别结果。
- [x] 对比 24 日新增 4 个签名。无标题辅助窗跳过，MDI 双工具栏符合 10 的同线程结构，所属分页框归 09，[Qt 6.11.1 混合运行时](demos/window-styler/out/device-1225/qt-runtime.json)按单窗归 20 或 21。Qt 分类读取发布配置并校验备用版本库。[复查快照](demos/window-styler/out/device-1225/refresh.json)仅增加内容区少滚动条及其父控件的签名，仍归 13。
- [x] [扫描器](demos/window-styler/research/collect-window-types.ps1)在原次枚举中记录固定弹窗条件和菜单有无，按结果分组。[隔离样本](demos/window-styler/out/device-1225/sheet-test.log)中三窗拥有相同的分页子树，只有固定模态框且无菜单的一个符合该分支。
- [x] 09 的无 DS_MODALFRAME 系统分页框已启用。普通窗、所属窗首显、切页、未提交输入、标题样式刷新、关闭否决、非标准角色和业务菜单通过 [x64](demos/window-styler/out/device-1225/owned-sheet-x64.log) 和 [x86](demos/window-styler/out/device-1225/owned-sheet-Win32.log) 隔离检查。[同子树分类](demos/window-styler/out/device-1225/common-tab.log)六例中只有一例符合。旧快照的所属分页框在补采前关闭，缺少 DS_MODALFRAME 和控件 ID，保留为未判定。
- [x] 05 独立页面子窗。[Electron 37.3.1 隔离结果](demos/window-styler/out/electron05/open-child.json)记录 4 扇窗口、5 次页面提交和 1 次拒绝。覆盖并列与嵌套、三种键数、编辑窗还原和最大化、工具窗最小化和还原、关闭否决、标题替换、镜像、隐藏重载和过期回调。[宿主入口](out/WindowChanger/host/dom-title-layout.mjs)保留原打开策略和父窗。

- [x] [08:27 快照](demos/window-styler/out/device-1225/latest.json)与[部署核对](demos/window-styler/out/device-1225/latest/owner-report.md)共 24 窗、18 种签名，7 个自动候选、1 个需宿主、16 个非标题候选。DirectUI 图表精简窗样式 00840000，UI Automation 仅见 NativeHWNDHost 面板，标题栏和按钮各 0 个，保留原无标题布局。旧分页框未再出现。

- [x] [原生标题结构补采](demos/window-styler/out/device-1225/caption/owner-report.md)使用 `-InspectCaptionTree` 一次性读取文档外容器，确认 1 个独立三键叠加层，结合运行时归 05。仅记录键数，不读取页面内容。没有唯一容器时保留原判断。
- [x] 05 的纯 CSS 拖动标题已覆盖 Flex 和两列 Grid，镜像时保留业务栏方向，测试显式第二列和自动列、镜像中重建和窗口命令、拖动撤回与恢复、卸载清理。使用上方同一独立子窗样本。

- [x] [09:10 结构增量](demos/window-styler/out/device-1225/current/owner-report.md)共 25 窗、19 种签名。相对 08:30 少一个 WRY 容器，新增一个被遮蔽的 ThumbnailDeviceHelperWnd 和一个 HwndWrapper 默认域，后者复用 17，具体模板尚未确认。7 个自动候选、1 个需要宿主、17 个非标题候选。没有新增标题架构。
- [x] [10:15 无系统标题位补扫](demos/window-styler/out/device-1225/frameless/owner-report.md)继续检查框架和可见子树。[判定测试](demos/window-styler/out/device-1225/frameless.log)覆盖 18 种签名及 54 个排除条件。25 窗、19 种签名与 09:10 相同，7 个自动候选、1 个需宿主、17 个非标题候选。未重复适配。
- [x] [替代入口增量核查](demos/window-styler/research/read-replacement-roles.py)按摘要复用 3 份结果，75 条路径中其余 72 条已有记录。另在 50 份 CLR 入口中复用 48 份已有角色，只读[两份未判定入口的元数据](demos/window-styler/out/device-1224/extra-managed-roles.json)，二者均有消息框声明和进程启动接口。只将弹窗归入 09。
- [x] [11:11 增量报告](demos/window-styler/out/device-1225/review/owner-report.md)共 25 窗、19 种签名。7 个自动候选、1 个原生叠加 Electron 需宿主、17 个非标题候选。两窗未取得 WPF 提供程序，继续标记模板未确认。
- [x] 01、02、05 页面缩放。[Tauri](demos/window-styler/out/tauri-title/scale-20261225-111635.log)修复 80% 时所属窗正文与视口相差 1 CSS 像素导致灯组撤销，已验换行、串行请求和失败恢复。[Electron 三层窗 12 个组合](demos/window-styler/out/electron05/scale-only.json)与[各窗独立倍率](demos/window-styler/out/electron05/shared-scale.json)均保持 20 DIP 槽及统一灯距。[HTML 原键](demos/window-styler/out/electron05/declared-scale.json)在主窗 125% 和所属窗 80% 下通过真实命令检查。页面缩放仅校正灯，不改业务栏。
- [x] 6 份编译 XAML 入口的映像摘要、Windows.UI.Xaml、App.xbf 文件头与包清单可执行项一致，归 14，标题布局待确认。另对 283 条入口按 256 份内容做[只读导入核查](demos/window-styler/research/device-secondary-imports.py)，[导入表](demos/window-styler/out/device-1224/secondary-imports.json)中 17 份有系统消息框，弹窗归 09，未据此推断主窗。

- [x] [11:24 登记快照](demos/window-styler/out/device-1225/registration/owner-report.md)共 25 窗、19 种签名。7 个自动候选、1 个 Electron 原生叠加、17 个非标题候选。扫描时正式控制器未运行，8 个候选均无绑定标记。登记按窗口统计，签名仍按布局去重。[隔离登记测试](demos/window-styler/out/device-1225/registration-test.log)覆盖同一签名下 11 个窗口。[离线聚合测试](demos/window-styler/research/test-device-registration.py)覆盖旧快照、混合状态、不可见、去标题与非法计数，5 项通过。

### 12 月 25 日宿主接入

- [x] 05 组新增 [Electron 本地独占 Canvas](demos/window-styler/electron-local-overlay.mjs) 的 installLocalCanvasOverlay 接入。Electron 37.3.1 的三层窗口共 12 组缩放与方向组合，覆盖 Flex、Grid、单键至三键、过矮交还、刷新重建、重载、权限变化、关闭否决和恢复，业务共用画布保持原状。[隔离结果](demos/window-styler/out/electron05/canvas-overlay.json) · [运行日志](demos/window-styler/out/electron05/canvas-overlay.log) · [发布日志](demos/window-styler/out/electron05/publish-canvas.log)。清单内 1501 个文件均与 ZIP 及交付目录逐项吻合。

- [x] 05 的[同入口加载](demos/window-styler/out/electron05/same-entry.json)覆盖 Electron 37.3.1 的 BrowserWindow.loadURL、带空格路径的 loadFile、WebContents.loadURL。主窗无额外显示事件，两级隐藏子窗各显示一次。不同查询串和未经登记的返回页均拒绝，缺失文件保持隐藏，显式重试成功。[隔离日志](demos/window-styler/out/electron05/same-entry.log)中的 ERR_FILE_NOT_FOUND 为故意移除临时页面的用例。
- [x] 05 Electron 系统标题由 301 自动接管。[23 个正例及 5 个排除项](demos/window-styler/out/electron05/frame-results.json)在 Electron 37.3.1 x64 中通过。覆盖主窗、单至三键、工具、模态、二级所属、顶置、既有窗口、业务菜单、刷新、重载、多 WebContentsView、关闭否决与禁用。初测发现退出全屏复用了已隐藏的边框位，现已修复。[全屏与撤销](demos/window-styler/out/electron05/frame-fullscreen,release-fullscreen,change-fullscreen.jsonl)通过。[真实控制器](demos/window-styler/out/electron05/frame-controller.log)三层窗口均在首显时同步接管并全部恢复，未做逐帧判定。x64 与 x86 [均已发布](demos/window-styler/out/electron05/publish-frame.log)，实际 Electron 测试使用 x64。[复测入口](demos/window-styler/research/electron-fixture/check-system.ps1)仅用于隔离桌面。原生叠加窗仍需宿主。

- [x] 31 的[多视图恢复](demos/window-styler/out/wms31/restore.log)在本机 32 位 ActiveX 隔离宿主通过。保存为打开的两个视图同时登记，各自的票据独立，按顺序建窗和关闭。覆盖原键与红灯各两次、快速取消、清除后同名重绑、过期回调失效和主窗业务键。384 个映射像素无差异，退出码 0。[宿主对象](out/WindowChanger/host/wms-subview-title.h)与[生成器](out/WindowChanger/host/wms_prepare.py)提供接入，独立播放器未改动。

- [x] 01、02 的[父窗创建入口](demos/window-styler/research/tauri-title/creator.js)在真实 Tauri WebviewWindow 通过[三层 HWND 隔离核对](demos/window-styler/out/tauri-title/creator-20261225-100245.log)。父窗返回代理在首次提交前拒绝显示、最小化、恢复、装饰与全屏请求。验证主窗、所属窗、二级所属窗创建时均隐藏且无原生装饰，取消自动显示、单次放行、标题整行重建、三种键数和关闭销毁。新入口 prepareTauriTitleWindow 依赖宿主确认当前子窗已提交标题，未增加外部自动接管组数。

- [x] 12 共享 MFC 14 新增 x86 功能区。[128 项隔离核对](demos/window-styler/out/mfc12/runtime32/desktop.log)通过，覆盖主框架、合并文档、按压中断、上下停靠、主题变化、替换和退出交还。正式 x86 构建和打包清单均已注册 298，未修改静态 BCG。

- [x] 13 备用布局评估。追加独立系统菜单使原功能区整体下移 41 px，镜像 [SDK 实测](demos/window-styler/out/ribbon13/row/native-rtl.log)快速访问栏在右侧，未引入这两种布局。

- [x] 28 [嵌套换页](demos/window-styler/out/tk28/transaction.log)覆盖纯 pack 和 grid 起始页、清空中间态、变更标题、网格缩减、内层异常、原输入框切换到 pack/place、跨窗销毁及卸载。提交期间标题行保持映射，最外层结束后同步刷新。

- [x] 28 [Tk 模块](out/WindowChanger/host/tk_title.py)接管 [place、混排和固定尺寸](demos/window-styler/out/tk28/place.log)，正文沿用原控件和几何参数。覆盖[预建所属窗、嵌套窗和整批重建](demos/window-styler/out/tk28/rebuild.log)。Tk 8.6.15 在所属窗先建且主窗尚未显示时可能跳过外框，现于主窗可用后在隐藏状态补建。测试正常、最大化、独立窗最小化首显，取消旧按压、关闭否决、保留业务菜单和恢复传播开关。

- [x] 05 [本地页面重载](demos/window-styler/out/electron05/reload.json)覆盖 BrowserWindow.reload、WebContents.reload 和 reloadIgnoringCache。三层窗验证显示次数 0/1/0、隐藏次数 0/0/0、原命令路由、撤销最大化权限后的还原、重载否决和移除临时回调。

- [x] 05 原生叠加标题。[本地模块](out/WindowChanger/host/electron-local-overlay.mjs)与[隔离预加载](out/WindowChanger/host/electron-local-preload.cjs)接通 BrowserWindow 标准命令。[主窗、子窗和嵌套窗](demos/window-styler/out/electron05/local-overlay.json)验证三至一键、动态权限、标题重建、原关闭否决和交还。[同地址重载](demos/window-styler/out/electron05/navigation.json)仅允许紧接着提交的可信主文档就绪，旧页面与错误导航拒绝，撤销后移除临时回调。

- [x] 13 Windows SDK Ribbon。[构建工具](out/WindowChanger/host/windows_ribbon_prepare.py)和[会话入口](out/WindowChanger/host/windows-ribbon-session.h)接管原始资源的命令声明、窗口创建时的加载、标题回调与重载。隔离通过[已有业务项](demos/window-styler/out/ribbon13/session/x64-existing/test.log)、[空工具栏与命令号冲突](demos/window-styler/out/ribbon13/session/Win32-empty/test.log)、[无工具栏和配置剔除](demos/window-styler/out/ribbon13/session/Win32-absent/test.log)。主窗和所属窗权限独立，测试真实业务命令、关闭否决、换肤与框架重建。仍需宿主使用生成资源和 Load。
- [x] 01、02、05。共享标题标识解析，按语义绑定原命令，支持同步换肤、嵌套提交、整槽替换和深拷贝。无常驻 DOM 观察。主窗和所属窗复用同一份[标题样本](demos/window-styler/research/tauri-title/declared.js)。[Tauri](demos/window-styler/out/tauri-title/declared-20261225-084757.log)验证切换原生装饰期间替换标题，[Electron](demos/window-styler/out/electron05/declared.json)验证原命令路由和关闭否决。已有标识可省略手写按钮解析，宿主仍需在页面加载模块。
- [x] 14。[应用端会话](out/WindowChanger/host/core-presenter-session.h)覆盖 [Grid 和 Page](demos/window-styler/out/frame14/session.log)及 [Frame 首次隐藏创建](demos/window-styler/out/frame14/initial-frame.log)，三组隔离通过。含 UserControl 整页替换、Frame 导航、换肤、单至三键、旧命令失效、未知角色交还与再次接入。宿主提供框架预留和命令。
- [x] 14 原生 ICommand。[主窗和所属窗](demos/window-styler/out/frame14/command.log)与[初始禁用及重入卸载](demos/window-styler/out/frame14/disabled.log)共 3 项隔离通过。复用原按钮的命令和参数。覆盖单键、三键、镜像、Frame → Page → 多层 UserControl、首次激活、权限更新、目标重绑、旧灯撤销及混合处理方式退回原布局。宿主仍须交接系统标题所有权。已[构建](demos/window-styler/out/frame14/host-build.log)和[发布](demos/window-styler/out/frame14/publish-command.log)。
- [x] 30。[MiaoUI Lite 创建与换肤入口](demos/window-styler/out/miao30/session.log)在 144 DPI 的主窗、所属窗、嵌套窗首显前完成挂载。已验宿主否决关闭、吞掉主题通知、单次渲染任务换肤、异常恢复、拒绝跨窗绑定和级联销毁。静态程序仍需宿主重建。
- [x] 30。[MiaoUI 声明式入口](out/WindowChanger/host/miaoui-title.h)按行名和原按钮角色接管，覆盖[首绘、换肤、单键所属窗与三键嵌套窗](demos/window-styler/out/miao30/declared.log)。使用前述移除缺失图标样式的 XML 副本，未替换静态程序。
- [x] 31。[私有资源生成器](out/WindowChanger/host/wms_prepare.py)从已审核 WMZ 为三个视图生成独立入口。[资源和命令核对](demos/window-styler/out/wms31/private-views.log)通过，44 个资源未改变，原包哈希未变，未分发本机皮肤。

## 架构清单

01 和 02 共用的[隐式显示检查](demos/window-styler/out/tauri-title/presentation-20261225-073233.log)通过。固定拖动行、独立 Flex 和 Grid 在主窗和所属窗首次渲染前及移除标题后均阻止隐式显示，主窗可最小化和还原。支持 Flex 转 Grid 时保留原对齐关键字。

- [x] 01 Tauri 固定整行拖动 Flex。无拖动操作组、工具混排、主窗和仅关闭子窗。上轮 [记录](demos/window-styler/out/tauri-title/committed-20261224-212615.log)。
- [x] 02 Tauri 独立拖动区。弹性行、两轨 Grid、固定与普通布局、镜像、业务键、单键与可选键、子窗和布局互换。[隔离测试通过](demos/window-styler/out/tauri-title/independent-20261224-214018.log)，启用到 [宿主模块](out/WindowChanger/host/dom-title-layout.mjs)。
- [x] 03 Tauri 原生装饰。WRY 单视图与多视图、原业务菜单、三键及两种双键、所属单键子窗、全屏与最小化交接、并发切换、受拒回滚、键盘关闭否决、撤销。[阶段日志](demos/window-styler/out/tauri-title/system-20261224-215503357/handoff.txt) · [隔离结果](demos/window-styler/out/tauri-title/system-20261224-215503357/handoff.log)。
- [x] 04 Chromium Views（源码接入）。普通框架、标签行、共用外框的内嵌面板、所属弹窗、Web 应用与叠加切换。[宿主补丁生成器](out/WindowChanger/host/chromium_views_prepare.py) · [隔离日志](demos/window-styler/out/views04/check.log) · [测试](demos/window-styler/research/views-probe/test-source-layout.py)。
- [x] 05 Electron DOM（宿主接入）。工作台、独立工具/对话框、双栏、折叠、原生叠加和画布标题。
- [x] 06 CEF Views（宿主横排和系统外框）。面板按钮组、浏览器子视图及工具窗。
- [x] 07 WebView2 原生控制器。多视图、导航、裁剪分页及所属窗。
- [x] 08 Shell DirectUI。系统标题标签、导航、报表、传输和属性页。可见功能区拥有标题的布局归 13，WinUI 自绘归 16。
- [x] 09 Win32 标准非客户区。菜单、文档、浮窗、精简外框、系统对话框和属性表。
- [x] 10 Win32 MDI。文档子窗、合并标题和菜单。
- [x] 11 Console 原生宿主。控制台菜单、状态与辅助窗。
- [x] 12 MFC。功能区、分栏、停靠、浮动与 MDI。295 使用同版本文档库处理 x64、x86 普通文档，298 支持 x64 和 x86 共享 MFC 功能区。
- [x] 13 Windows Ribbon。主框架、工具条及所属设置页。最大化状态失去 WS_MAXIMIZEBOX 时继续保留还原键。已在[主窗](demos/window-styler/out/ribbon13/restore/restore-only.log)和[所属窗](demos/window-styler/out/ribbon13/restore/restore-owned.log)验证三键到双键、双键到单键、重建、权限恢复、关闭否决和命令隔离。
- [x] 14 Windows.UI.Xaml（协作宿主）。[首次提交与换页交还](demos/window-styler/out/frame14/guard.log) 2 项通过，覆盖三键 Grid 和单键 Page，激活前拒绝独立的新根，替换根后刷新交还旧控件。ApplicationFrame、CoreWindow、Presenter 和系统标题子窗。
- [x] 15 桌面 XAML Islands。独立拖动区、筛选栏、内嵌标题与标签。
- [x] 16 WinUI 3。标准标题、自绘标题、导航、标签及紧凑弹窗。
- [x] 17 WPF。原生框架、WindowChrome、PlatformUI、模板、图标、搜索、功能区及对话框。
- [x] 18 Windows Forms。表单、Ribbon、MDI、托盘与嵌入控件。
- [x] 19 Avalonia。托管标题、装饰及对话框。
- [x] 20 Qt Widgets。主窗、工具窗、停靠、MDI、标准及自绘对话框。已补齐可见浮窗 SDK 两级依赖。Qt 6.11.1 MSVC x64 仅使用四个交付头文件的[编译](demos/window-styler/out/qt20/sdk-check/compile.log)和[隔离标题槽接入](demos/window-styler/out/qt20/sdk-check/result.log)通过。发布时校验条件包含和嵌套包含。
- [x] 21 Qt Quick。QML 标题、弹窗、嵌入视图及混合进程内使用系统标题的主窗、对话框、Sheet 和工具窗。
  - [x] 已将控制器前端接入[统一灯组](demos/window-styler/ui/components/WindowLights.qml)，每个按钮占宽 20 DIP，圆点直径 12 DIP。[Qt 6.11.1 测试](demos/window-styler/out/lifecycle/qt-lights/results.log)通过布局、禁用色、最小化、最大化还原、焦点保留和关闭否决检查。[隔离前端 16 项](demos/window-styler/out/lifecycle/qt-lights/frontend.log)通过，覆盖四页、规则增改删、托盘重开及退出恢复。[设置页截图](demos/window-styler/out/lifecycle/qt-lights/settings.png)未见白边、重叠或裁切。静态截图无法证明所有切换都无闪烁。
- [x] 22 VCL。分页表单、玻璃框、自绘与流式对话框。
- [x] 23 DuiLib。共享布局、皮肤、分层绘制及弹窗。
- [x] 24 TXGui。分栏、工具条、标准标题及 GF 对话框。
- [x] 25 NetUI。文档、文件页、浮动工具栏及所属窗。
- [x] 26 JVM。AWT、Swing、自绘根面板与文档窗。
- [x] 27 Flutter。原生框、内嵌 Row、工具组及多视图。
- [x] 28 Tk。系统、pack/grid 标题与 Toplevel 子窗。

- [x] 29 Rust Iced。winit 原生框、自绘 Row、画布标题和所属窗。
- [x] 30 MiaoUI Lite。原生线性横排、主窗和弹窗、显隐和换肤。
- [x] 31 WMS。主视图、映射按钮组、独立子视图和工具条。

## 运行与复用

- [x] 默认桌面模式取消全桌面标题改名订阅。[创建与延迟标题](demos/window-styler/out/lifecycle/desktop-creation.log) 12 项通过，包括首显前完成、非激活显示、连续改名、暂停、恢复和退出交还。仅 WinEvent 路径及指定进程的隔离测试仍可使用改名通知。
- [x] 控制器共用生命周期。[本轮重试限制和生命周期](demos/window-styler/out/lifecycle/limited.log) 48+24+9 项通过。同一窗口连续切换前台最多补试一次，旧消息随暂停失效，不在暂停时抽取和分派消息。正式桌面长期发现只保留创建事件。首次显示、解除遮蔽、最小化接入失败后还原和失败后激活仅对等待目标按线程订阅，前台显示改为生成列表时读取。暂停释放订阅、停止宿主首显通道并保留现有布局，恢复时只补接管漏掉的窗口。自动模式仍保留创建和首显消息处理。[队列及设置 43 项](demos/window-styler/out/lifecycle/contract.log) · [隔离桌面 24 项](demos/window-styler/out/lifecycle/reveal.log) · [暂停与同步首显 9 项](demos/window-styler/out/lifecycle/paused.log)。窗口创建返回前原生菜单灯位已就绪。测试限定自建窗口，未在真实桌面重新接管。

08 补充检查。可见子树相同的导航窗可能只带 WS_CLIPSIBLINGS。补采记录为 14cf0000 / 00000100，无业务菜单，导航、标签和直属 DefView 同线程。301 允许该完整标准外框，继续拒绝不完整的同级裁剪框、自绘非客户区和可见 Ribbon。[13 项隔离检查](demos/window-styler/out/shell08/clip-variant.log)通过，含 144 DPI 镜像、重建、交还和关闭否决。x64 和 x86 已发布，未重复操作宿主窗口。

31 WMS 已发布到 [宿主头文件](out/WindowChanger/host/wms-subview-title.h)。[隔离目录](demos/window-styler/out/wms31/) 的 player、eq、playlist、basic-default、basic-owned、basic-mirror、basic-rebuild、mapped-player 共 8 份日志均退出 0，未超时。覆盖主视图、播放列表、均衡器、紧凑交还与恢复、所属窗、镜像、按压中重建、禁用和双键业务路由。高 DPI 补测发现工具栏列表模式把灯位缩到 26 像素，现改用原生图标模式。[144 DPI 双键](demos/window-styler/out/wms31/mapped-player-dpi.log) 实测 30 × 30 像素、组合宽 60，删除重建后相同。[144 DPI 单键所属窗](demos/window-styler/out/wms31/complete-eq-dpi.log) 边距和间隙均为 0。[96 DPI 无障碍操作](demos/window-styler/out/wms31/basic-access-96.log) 保留按钮名称和默认命令。跨屏切换只做了代码核查。宿主需加载私有副本，未改写系统皮肤。

- 30 MiaoUI Lite。两个路径共用一个标题模板。原模板移除测试环境没有的图标样式后，使用上游 x64 静态库完成 [43 项隔离检查](demos/window-styler/out/miao30/test.log)。覆盖原生椭圆、业务操作、主窗、仅关闭子窗、双键和三键所属窗、最大化还原、样式变化、旧按压与交还。宿主需编入 miaoui-title.h。

- 29 Iced。已核对本机 winit-frame1/installed.json 文件哈希与 Iced 0.10 + winit 0.28.6。原生框走 301，Row 与画布需引入 iced_title.rs。通过 [10 项树检查](demos/window-styler/out/iced29/Tree.log)、[主窗和子窗各四阶段绘制](demos/window-styler/out/iced29/Windows.log)、[实际命令及关闭否决](demos/window-styler/out/iced29/Commands.log)。槽宽 20，圆点直径 12，禁用灰已同步入包。

- 28 Tk。标准标题与菜单复用 301，Tkinter 宿主模块新增 pack 混排及多行 grid。隔离通过 [29 项网格检查](demos/window-styler/out/tk28/grid.log)、[混排与所属工具窗](demos/window-styler/out/tk28/pack.log) 和 [IDLE 模态窗](demos/window-styler/out/tk28/installed.log)。覆盖首显、撤销、换肤、重建、按压取消、命令、主题与栅格恢复。tk_title.py 已随正式包发布。

- 27 Flutter。301 原生框及接入宿主的 Row、工具组、画布标题、多视图和所属窗分开处理。0.5.1 与 0.3.9 的 [矢量](demos/window-styler/out/flutter27/check.log) 和 [PNG](demos/window-styler/out/flutter27-png/check.log) 均通过首帧、20/12 尺寸、三色、换向取消、状态与撤销检查。复用 flutter-kit 的 command-roles1、customrow1、fixed-row1、flex-edge1、press-metrics1、viewfocus1 及独立窗口记录。宿主 Dart 源已入包。

- 26 JVM。AWT 系统框走 301，Swing 自绘标题需 -javaagent。JDK 21 上的 metal-root、skins、metal、roles、metal-modal、metal-state、handoff 均通过非活动桌面验证，覆盖根窗、紧凑与镜像、模态所属窗、内部文档、换肤、关闭否决和撤销，另验三色及 20/12 尺寸。复用 Java 8/17 历史记录。发布包核对 SwingTitle.jar 与 SwingWindowPress64.dll 配对摘要。

- 25 NetUI。已核对 297 在 x64 发行包启用，复用 [36 组非活动桌面通过记录](demos/window-styler/out/netui25/accepted.json)，含文档、阅读、文件页、第二视图、镜像、浮动停靠、所属与嵌套窗、刷新和交还。限 16.0.14334.21116。20 单位原生槽使用 Segoe UI Symbol，18 单位字体的本机矢量字形约 13 单位，记录此差异。浮动命令栏没有可写标题行，保留原布局并由系统菜单承载单红灯。

- 24 TXGui。Win32 300 分栏已发布，GF 分配 20 DIP 槽，12 DIP 圆点。原生画布像素与分栏通过 [隔离检查](demos/window-styler/out/gf24/check.log)。复用 txgui-rows 的标准窗、嵌套操作、工具条、弹窗、禁用、换肤和镜像记录。分栏自动接管限已核对 GF 版本，其他模板由宿主接入 txgui-title.h 和 txgui-window.h。

- 23 DuiLib。经典版 25 组、NIM 3 组与两套模板、外部 XML 28 个文件 33 行通过隔离检查，复用共享库子窗、镜像和分栏记录。旧版副本升级、写入回滚、断点续装、恢复和重装通过。新版已入包，未改第三方安装目录。字体圆点直径依赖字体，共享库单键沿用原槽。

- 22 VCL。系统标题沿用 301，复用玻璃框、分页、所属窗、菜单及 Inno 对话框隔离结果。自绘流式标题需宿主编入 host/WindowChangerDragTitle.pas。Lazarus LCL Win64 兼容夹具通过 8 组隔离场景（out/vcl22/base、cases 六组及 pressed/three），覆盖镜像、拖动、命令、槽位、重建、事件、三键组合、取消按压及关闭否决。未用 Delphi 编译器验证。已同步正式目录和 ZIP。

20–21 Qt Widgets 与 Quick [逐项结果](demos/window-styler/out/qt20/accepted.json)。Widgets 10 项、Qt 5.15.2 补充 4 项、Quick 13 项、QML 协作行 6 项和工具弹窗、原生输入、异步切换等 7 项通过。两项 Widgets 补依赖路径后见 quick.log，三项 Quick 先验证隐藏拒绝再显示操作，结果见 shown.log。统一主窗、停靠、MDI 和 QML 标题灯，弹窗保留原关闭键占位。已同步 x64 适配器、五套匹配 ABI 的宿主插件及 SDK。Qt 5 只接入 Widgets，Quick 需匹配 Qt 6。

19 Avalonia 11.3.12 / FluentAvalonia 2.5 的 [280 适配器](demos/window-styler/research/avalonia-adapter/backend.cs) 已在 x64 启用。新增内置 DefaultTitleBar，保留原图标、标题绑定和正文留白。通过[主窗、镜像编辑器、内置模态窗及模式互换](demos/window-styler/out/avalonia19/main.log)与[首绘、换肤、压缩、面板移除和恢复](demos/window-styler/out/avalonia19/stock.log)。复用 avalonia-swaps2、avalonia-definition-events1 的预建集合与导航资源记录。仅标题路径的结构变化触发更新，布局完成时核对两组定义引用。独立 USER32 外框归第 09 组。

18 Windows Forms 的 [FormsLight](demos/window-styler/winforms-title/FormsLight.cs) 已用于双运行时 [ToolStrip 实绘与重建](demos/window-styler/out/forms18/faces2.log)、[停靠主窗及子窗](demos/window-styler/out/forms18/DockedFixture.log)、[MDI 合并与还原](demos/window-styler/out/forms18/DocumentFixture.log)和[嵌入 UserControl 的托盘通知窗](demos/window-styler/out/forms18/notify/result.log)。[浮动工具条](demos/window-styler/out/ultra-kit/run-20261224-235412055/embedded.log)、[圆角 Ribbon](demos/window-styler/out/ultra-kit/ribbon-20261224-235413356)和[标准 Ribbon](demos/window-styler/out/ultra-kit/ribbon-20261224-235417395)含镜像、帮助和撤销。复用 forms-recreate-20261223-223753-973 的三次重建首绘记录。无独立标题的嵌入视图沿用外窗。283 已在 x86/x64 启用，通知窗显式接入需同时编入两个 CS 文件。

17 WPF 通用标题和 PlatformUI 统一到 [WpfLight](demos/window-styler/wpf-light.cs)。[Ribbon 权限](demos/window-styler/out/wpf17/policy.log)、[主窗](demos/window-styler/out/wpf17/main.log)、[Shell 三键与模态](demos/window-styler/out/wpf17/ShellLifecycle.log)、[单键所属窗](demos/window-styler/out/wpf17/Lifecycle.log)、[主题双键](demos/window-styler/out/wpf17/ThemedLifecycle.log)及[标签交接](demos/window-styler/out/wpf17/ThemedTabsLifecycle.log)通过。复用 wpf-embedded1、wpf-ribbon-visibility1、wpf-event-refresh1、wpf-resize-mode 和 wpf-popup-press1 的子视图、换肤、图标、窗口状态及弹窗输入记录。258 双位数、282 x64 已发布。原控件重复写入相同禁用值时 WPF 可能不发通知，此时输入时复核。

16 WinUI 3 [菜单权限](demos/window-styler/out/winui16/MenuPermissions.log)与[混合命令](demos/window-styler/out/winui16/MixedCommands.log)通过。首帧及命令变化时禁用为灰色，恢复原色，重挂载和撤销后旧命令失效。复用归档 winui3-sparse、winui3-standard-frame、winui-editor-group1、winui-pending-theme1、winui-tab-rebuild1、winui3-caption-recreate1、winui18-geometry1 和 winui-system-20261224-121544595，覆盖所属单键、标签、拖动、主题、子渲染器重建与系统框切换。x64 适配器 266 已启用，混合业务标题需接入[宿主头](out/WindowChanger/host/winui3-mixed-title.h)。按布局和事件验收，未逐帧测量闪烁。

14 [禁用键与紧凑布局](demos/window-styler/out/frame14/permission.log) 两项通过。首次提交同步着色，灰灯 #969696，20 DIP 槽与 12 DIP 圆点不变。红绿到红黄双键和单键所属窗均覆盖镜像换版、重新授权、换肤和撤销。

14 [框架主窗与所属窗](demos/window-styler/out/frame14/test.log)通过，使用 DesktopWindowXamlSource 的 XamlRoot 验证 Presenter 交接、镜像换版、返回键、输入许可、原键拒绝与撤销。Page 所属窗见下方修复记录。补充[真实 CoreWindow 隔离验收](demos/window-styler/out/frame14/core.log) 主 Grid 和单键 Page 两项通过。先由宿主提交未连接的根，激活后检查实际输入许可并按角色派发。覆盖主题、镜像重建、重复提交拒绝、整页替换与旧命令失效。未自动接管跨进程 ApplicationFrameHost。

15 [桌面岛首测](demos/window-styler/out/island15/layout.log) 12 项通过，[修复后复测](demos/window-styler/out/island15/fix-test.log) 7 项及第 14 组 Page 所属窗通过，按用例去重后桌面岛 19/19。自动行高撤销前后均为 43.33 DIP，镜像坐标误差低于 0.001 DIP。适配器 296 和 [共享头文件](out/WindowChanger/host/island-title.h) 已随包启用。

13 Windows SDK Ribbon 顶部快速访问栏（源码宿主）。[普通及合并状态](demos/window-styler/out/ribbon13/diagnose/main.log)、[预留侧栏与移动](demos/window-styler/out/ribbon13/diagnose/placement.log)、[主窗与单键所属窗鼠标路由](demos/window-styler/out/ribbon13/diagnose/capture.log)、[固定所属窗](demos/window-styler/out/ribbon13/border/owned.log)、[关闭权限](demos/window-styler/out/ribbon13/border/policy-owned.log)。原生命令和灯均由 NetUI 排列。移除原主屏贴边条件。SDK 原生间距 32 px，对比目标 30 px 多 2 px（144 DPI）。底部停靠、镜像和折叠时交还原键。上下文帮助在红灯后独立使用系统问号。[x64 有业务项](demos/window-styler/out/ribbon13/help/x64-existing/test.log)和 [x86 新建工具栏](demos/window-styler/out/ribbon13/help/Win32-absent/test.log)隔离通过，主窗、所属窗及二级所属窗均检查了 SC_CONTEXTHELP、权限切换和关闭否决。WM_STYLECHANGED 未见原生标题位回写，未逐帧检查。以顶部支持模式验收，未自动接入已安装的 Shell。X64 隔离通过，宿主头文件和示例已随包启用。


11 经典控制台 [主窗](demos/window-styler/out/console11/desktop.log)、[内容](demos/window-styler/out/console11/client.log)、[查找](demos/window-styler/out/console11/find-desktop.log)、[属性](demos/window-styler/out/console11/properties-desktop.log) 均通过。首显同步，主题、最大化、还原、文本及系统菜单保留，两个辅助窗均仅有红灯。最初同时关闭两窗早于探测快照，分开保持到采样后通过。未更改控制台设置。使用 301。

12 MFC [隔离目录](demos/window-styler/out/mfc12/) 八种布局合计 346 项通过。普通和镜像功能区、原生运行时、合并与普通文档、浮动标签、成组停靠、任务窗和分栏。分栏原脚本在首个业务菜单等待，修正键盘顺序后以 split-keyboard 为准。使用 298、295、301 和面板宿主头文件。面板保留原生点击区。双架构运行包清单 1491 项通过。


09 [菜单与系统外框](demos/window-styler/out/native09/isolated.log) 通过 7 个隔离用例，共 409 项，含第 08 组共用的报表检查 22 项。覆盖原业务菜单、文档、工具窗与普通窗切换、单键、双键、三键、对话框和分页。嵌套属性表复用归档 nested-sheet-20261222-153001339。沿用 301。

10 [MDI 隔离结果](demos/window-styler/out/mdi10/isolated.log) 运行时 167 项，Unicode 与 ANSI 各 229 项。两种合并菜单各 55 次重绘均无原生关闭键重绘，覆盖文档切换、回调重入、主题、DPI、撤销和权限。使用 295。计数含各自测试中的共享行为。


08 [导航隔离测试](demos/window-styler/out/shell08/navigation-size.log) 11 项通过，含首显、直属和嵌套视图、切页、重建、镜像、换肤、关闭否决、撤销与自绘排除。复用归档 shell-attributes1/pages、shell-transfer1/press 等记录。144 DPI 下正反向共六个灯位均宽 30 像素，行高保持 29 像素。圆点 12 DIP，原生与 CEF 黄色已统一为 #FFBD2E。x64 隔离运行，x86 编译，双架构 301 已启用，运行包 1491 项已校验。未做逐帧录像。


[运行包](out/WindowChanger.zip) · [宿主调用](demos/window-styler/universal-runtime.md#tauri-自绘标题的创建与同步刷新)。02 已通过主窗和所属窗真机 WebView2 隔离测试。已分别实测 Rust 和前端 WebviewWindow 创建的隐藏所属子窗。未逐帧拍摄。已通过的宿主代码无须再跑同类应用。03 使用运行包中的 x64 适配器 301 和相同的宿主模块完成隔离验收。原生分支由现有控制器处理，自绘交接要求宿主使用同步入口。装饰请求被拒由测试替身模拟。最小化期间如视口折叠，只在恢复尺寸时临时重查。不含逐帧像素或 x86 实测。

04 按 Chromium 150.0.7871.125 源码接入验收。MSVC 编译提取的 C++ 排序、标题刷新、权限和命中逻辑，512 种状态含叠加 128 种，5120 次命中判断，恢复及重建各 6 组。覆盖左右书写方向、仅关闭、双键、三键、触摸、最大化、全屏和切回系统标题。补丁在隔离源码上应用并撤销后摘要一致。主题与 DPI 刷新走原有回调。未构建完整 Chromium，未做实际浏览器视觉验收，已安装浏览器需接入源码并重新构建。

05 [已最大化的隐藏窗口换页](demos/window-styler/out/electron05/reused-state.json) 16 项通过。主窗与所属窗各验证普通尺寸恢复、后台保持最大化且不抢焦点、取消显示、请求合并和过时回调。

05 已补齐隐式显示。原生 maximize 和 restore 会使隐藏窗显示，后者未产生 show 通知。[首次状态与子窗复用](demos/window-styler/out/electron05/first-state.json) 9 项隔离检查通过。初次显示合并窗口状态，隐藏窗换页可用 deferShow 拒绝旧回调。

05 在 Electron 37.3.1 x64 非活动桌面验证。主窗、所属窗、页面重载共 10 次页面提交，实测原生最大化、还原、最小化和关闭否决。辅助工作台覆盖初始零宽、深拷贝、重复根、命令隔离和释放。同步入口已更新到运行包，未对已安装的第三方应用进行改写。无逐帧合成验收。[页面结果](demos/window-styler/out/electron05/commit-zwzck3/result.json) · [辅助文档](demos/window-styler/out/electron05/owned-gmxzHx/result.json) · [接入说明](demos/window-styler/universal-runtime.md#electron-创建及同步标题提交)。

06 [CEF 85 本机副本](demos/window-styler/out/cef06/run-223616703/desktop.log)通过 76 项，[CEF 3.2785 镜像混排](demos/window-styler/out/cef06/rtl-223858218/desktop.log)通过 16 项。混排切换后在重绘完成时采样确认红黄双键。复用历史 cef85/renamed-auto1/desktop.log 中 28 项系统框及 BrowserView 首显、离线重载记录。横排需自有 CEF 宿主接入 [C++20 头文件](out/WindowChanger/host/cef-views-title.h)，两套 SDK 均为 Win32。

07 运行包 301 已启用。复用归档 webview2-native-x64 中冷启动、异步请求、DirectComposition、树形导航、多视图和工具条结果。新增并排双分页、裁剪、单选报表、位置菜单和离线重载组合。四个 SDK 控制器在两窗中重载，[64 项检查](demos/window-styler/out/webview2-native-x64/ready-split-report-outer-navigation-tabs-nested-positional-reload-20261224-224130570/frame.log)通过，[两窗首显及还原](demos/window-styler/out/webview2-native-x64/ready-split-report-outer-navigation-tabs-nested-positional-reload-20261224-224130570/desktop.log)均成功。使用实际 x64 运行包，未改动已启用的 DLL。

本次扫描在 demos/window-styler 下读取 out/device-1224/frameworks.json 和归档的目录、导入、角色及便携软件记录。下次同一快照可直接读取 device-roles.json。使用新快照时替换目录参数。

```powershell
$source = 'D:/DEV/WindowChanger-archive-20261224/outputs'
python research/device-classes.py out/device-1224 "$source/framework-inventory-20261224" --portable "$source/framework-inventory-20261212/portable-frames-20261219.json" --roles "$source/framework-inventory-20261212/shared-hosts"
```

## 2026-12-25 灯位与刷新补验

- [x] MFC 普通文档修复系统设置刷新后灯位变成 93 像素的问题。保留辅助名称、系统标题高度和原文档视图。[x64](demos/window-styler/out/lifecycle/palette/doc-x64/desktop.log) 和 [x86](demos/window-styler/out/lifecycle/palette/doc-Win32/desktop.log) 各通过 132 项，96 DPI 下每槽 20 像素，红黄绿和禁用灰均有 88 个纯色像素。[功能区](demos/window-styler/out/lifecycle/palette/ribbon/desktop.log)和[面板](demos/window-styler/out/lifecycle/palette/pane/desktop.log)补验通过。
- [x] 原生菜单和 WUI Unibar 工具栏采用 12 DIP 圆点、20 DIP 槽和禁用灰 #969696。[菜单绘制](demos/window-styler/out/lifecycle/palette/menu64.log)及[工具栏](demos/window-styler/out/lifecycle/palette/toolbar.log)覆盖不同 DPI 和状态恢复。[x64](demos/window-styler/out/lifecycle/palette/ctest-x64.log) 和 [x86](demos/window-styler/out/lifecycle/palette/ctest-Win32.log) 各两项通过。
- [x] 统一黄色 #FFBD2E，更新[标题特征](demos/window-styler/out/lifecycle/palette/signature-x64.log)、[Qt Quick](demos/window-styler/out/lifecycle/palette/qt/review.log)、[CEF](demos/window-styler/out/lifecycle/palette/cef/desktop.log)、[Chromium Views 补丁](demos/window-styler/out/lifecycle/palette/views.log)和[Tauri](demos/window-styler/out/lifecycle/palette/tauri-extended.log)检查。沿用原有架构分组。

## 分类边界与部署

- [x] 复核 97 条低置信路径，共 82 份内容。保留逐项入口、关联库、资源和未确认原因。四个不透明入口分别见到 XAML 线索、关机接口、输入面板类型库和无标题资源。未据此假设已接管。7tsp 邻近的 XAML 文件未作为标题证据。安装向导、GLFW 和 ATL/WTL 依实际标题归入已有组。
- [x] 核对 57 个旧路径，56 个有同族替代线索，OneDrive 的 stub.exe 未找到。21 个未解析来源中 17 个图标字段为空、1 个指向 ICO、1 个包无应用、1 个包目录缺失、1 个入口指向缺失包。4 个其他文件均为图标。112 个控制台程序有 5 个导入建窗或注册类接口，未据此推断标题样式。
- [x] 交付包已核验 1501 项，44 个运行库和 7 个可执行文件通过完整构建对照。增量发布会同步两种位数的 WindowCaptionHost、前端和宿主示例，并在替换前检查源码、构建产物和头文件依赖。该批 x64 版本 32b6f53fd684 配置 14 个适配器，x86 版本 cbff33413215 配置 6 个。31 组中 25 组至少一种布局有自动路径（80.65%）。01、02、13、14、30、31 的目标布局依赖宿主接入。04 的自动路径仅适用于独立系统工具窗。
- [x] 桌面 24 种签名共 30 窗，初筛 12 种签名共 13 窗。一次性补采记录 [owner-roles.jsonl](demos/window-styler/out/device-1224/owner-roles.jsonl) 只计结构和标志。两个 WRY 容器具备同线程 Tao 事件窗，六个内容桥与三个输入层符合搜索栏分支。共 9 个自动候选，4 个需宿主配合。快照无实际接管计数。

- [x] 历史交付压缩包 SHA-256 为 `1844E63457D63951CDC50DA6CC3B9FC328C9D5E318F84434FAB9A21C73A50B64`。设备报告核对了 76 个配置、模块与宿主入口。

### React 组件与现场模板核对

- [x] [10:41 桌面快照](demos/window-styler/out/device-1225/surfaces.json)与[归属报告](demos/window-styler/out/device-1225/surfaces/owner-report.md)记录 25 窗、19 个签名，7 个自动候选、1 个需宿主、17 个非标题候选。可选 `-InspectWpfTree` 只向已知标题容器下探，限制 3 层、64 个检查项。两窗未取得 WPF 提供程序，提权采样没有返回文件，现场模板均未确认。
- [x] [三份 Tauri 前端的 React 静态线索](demos/window-styler/out/device-1225/component-layout.json)归入 01、02。React 19.2.3 [Tauri 主窗与所属窗](demos/window-styler/out/tauri-title/react-20261225-104537.log)完成 12 次布局提交，覆盖 StrictMode、挂起、提交间按压、装饰切换、镜像和重挂。
- [x] 05 的 React 标题在 Electron 37.3.1 非活动桌面通过。[原 HTML 按钮](demos/window-styler/out/electron05/react-declared.json)保留业务键、禁用与更新后的命令。[独立原生叠加](demos/window-styler/out/electron05/react-overlay.json)验证三层窗隐藏创建、重建、重复所有者、权限更新、关闭否决、页面代次和卸载。发布入口为 [DOM 标题](out/WindowChanger/host/dom-title-layout.mjs)和[本地叠加桥](out/WindowChanger/host/electron-local-overlay.mjs)。React 由宿主传入，未写入第三方安装目录。

- [x] 01、02 拖动行支持宿主明确指定的 div 和 span 图标命令。[静态结构](demos/window-styler/out/device-1225/component-types.json)仅用于选择样本。[隔离结果](demos/window-styler/out/tauri-title/icons-20261225-110032.log)覆盖固定行、独立 Flex、镜像 Grid、单键所属窗、双键、三键、原业务键、禁用、重建、真实最大化及还原、关闭否决、卸载及五种排除项。
- [x] [替代文件复核](demos/window-styler/out/device-1224/replacement-roles.json)去重 75 个路径，72 个已在原清单，3 个补查映像中有一个控制台服务、两个原生建窗入口。其中一份含系统消息框导入，弹窗归 09，未推断主窗结构。此补查单列，保留原始快照统计。
- [x] [10:58 桌面报告](demos/window-styler/out/device-1225/island/owner-report.md)共 24 窗、18 个签名，7 个自动候选。15 在同线程唯一输入站点的直接子项确认标签和原生三键。[结构补采](demos/window-styler/out/device-1225/surfaces/structure-roles.jsonl)复核两个控制台原生框和一个 VCL 分页框。仅记录结构，不计作已接管。此次未见早前需接入的原生叠加窗，保留原待办。

### 尚未覆盖的现场条件

- [ ] 24 日两个 Chromium 合成标题均有 Electron 线索。25 日现存的一窗已确认原生叠加层。本地标准命令已提供桥接，仍需宿主开放创建、预加载和可信页面标题行。单凭外部结构无法确认 DOM 行。可见 Windows Ribbon 仍需原项目构建资源和加载入口。跨进程 ApplicationFrame 需交入应用标题根。当前包提供接入代码，未替换这些第三方程序。
- [ ] 仅有无标题资源、动态分发、伴随 DLL 或静态 Qt 线索的入口，保留为待确认。新增独立标题结构才扩充分母。新快照只复核发生变化的内容与布局。
- [ ] 保留验证边界。Delphi 自绘为 LCL 兼容夹具，系统仅报告一块显示器，WMS 物理跨屏 DPI 未验证，CoreWindow 使用本机自建视图。DuiLib 和 NetUI 字体圆点的细小差异见对应组。未做全设备逐帧录像。

### Qt Quick 系统标题增量

适配器 257 优先识别 QML 原有行和 Loader，系统标题共用原生菜单灯组。[16 种基本布局及排除项](demos/window-styler/out/device-1225/native-dialog.log)和[6 种补充变体](demos/window-styler/out/device-1225/native-extra.log)在 Qt 6.11.1 x64 非活动桌面通过。覆盖首显前和已显示接入、Quick 与 Widgets 所属关系、二级子窗、模态、置顶、单键、两种双键、三键、帮助、最小化、最大化与还原、关闭否决、权限更新、主题和系统设置刷新、隐藏再显、销毁重建和撤销。只声明标题与关闭时由实际系统菜单确认权限。无标题置顶、无关闭权限、无焦点、透明输入、弹出菜单和提示窗跳过。[隔离测试源码](demos/window-styler/research/qt-quick-popup/native-dialog.cpp)使用真实窗口和菜单消息，未测逐帧视觉效果。

### 复用补查数据

在 demos/window-styler 下对同一快照执行以下命令，复用 owner-evidence.json 和补采记录，无需再次运行应用。

~~~powershell
$source = 'D:/DEV/WindowChanger-archive-20261224/outputs'
python -B research/device-secondary-templates.py out/device-1225/band/owner-report.json "$source/framework-inventory-20261212" out/device-1224/secondary-templates.json
python -B research/device-owner-report.py out/device-1224 out/device-1224.json --supplement out/device-1224/owner-roles.jsonl --archive "$source/framework-inventory-20261212"
~~~

换快照时使用 [导入和关联库采集程序](demos/window-styler/research/device-owner-evidence.py) 与本机 dumpbin，更新导入记录后执行 `python -B research/device-owner-resources.py out/device-1224` 补采对话框资源，再用 [结构补采程序](demos/window-styler/research/device-owner-probe.cpp) 记录同批窗口，或省略 --supplement 以保留未判定状态。结构补采使用 MSVC C++20、UNICODE 和 _UNICODE，链接 user32.lib 与 dwmapi.lib。JSON 和 Markdown 留在本地，不加入分发包。


### 2026-12-26 09:33 现场复核

15 XAML Islands -- 任务管理器、Windows Terminal。任务管理器按运行时标题布局从 16 调整至 15。两窗均由 296 接管，未写通用绑定标记。由 [08:44](demos/window-styler/out/device-1226/rollout/deployed-roles.md) 的 6/10 变为 [09:33](demos/window-styler/out/device-1226/rollout/current-roles.md) 的 7/10，原因是任务管理器进入样本、资源管理器离开。未新增适配组。


### 2026-12-26 09:51 Electron 标题布局

- 05 原生叠加层回退宽度 -- OpenCode 检出相应资源，ChatGPT 检出叠加区环境变量。宿主关闭原生叠加后，使用样式表恢复 header 全宽，不改原有行内声明。解决重建时克隆旧标记导致绑定失败的问题。实机宿主接入仍待完成。
- 05 单行命名网格 -- 沿用原命名区顺序，仅增加物理左侧的灯组列。跨行、缺区、重复占用、优先级冲突时撤销。可读资源尚未确认对应的在用标题。QQ 和 123 云盘此次未取得可检查的页面样式。
- Electron 37.3.1 隔离桌面覆盖三层窗口、3/2/1 键、镜像、缩放、原命令、关闭否决、输入选区、重载、失效点击与撤销。新增 21 + 30 组，原布局回归 24 组。抽查截图正常，未逐帧检查桌面合成。
- [发布包核验](demos/window-styler/out/electron05/verify-named.log)包含 1502 个清单项目和清单本身。ZIP SHA-256 为 cb9f2db806a4ace4cfcb0898eb30a24a247350f4b9038d1eea7d731f835f9919。原生控制器和钩子未变。


### 2026-12-26 10:03 宿主布局与本机对话框重放

- 05 Electron 直接文字标题 -- ChatGPT 的两份 React 资源包含带内边距的拖动标题、弹性截断文字和前后操作。原 DOM 节点与业务操作未替换。React 19.2.3、Electron 37.3.1 隔离桌面分本地文件和本地打包协议，两组各检查三层窗口、七种布局。覆盖 StrictMode、首显前重建、灯组焦点、选区、镜像、主题、缩放、长标题、动态增减操作、权限、关闭否决和撤销。截图前仅测试程序禁用后台节流，等待绘制并核实主题色。部分运行的 Electron 日志出现 GPU 命令缓冲区警告，最终三张图未见错色或重叠。未逐帧检测桌面合成。
- 05 原生叠加层双重宽度约束 -- OpenCode 的标题使用相同的 width 和 max-width 回退声明。对相同的普通优先级声明在接管期间同时恢复全宽，独立上限和高优先级声明仍然受尊重。静态线索见[资源结构](demos/window-styler/out/device-1226/software/overlay-layouts.json)。两款应用的安装文件均未修改。资源中存在相应组件，尚不确定当前窗口是否使用该组件。
- 09 Win32 -- CPU-Z、Rufus、Black Glass Enhanced 的 15 个不同系统标题对话框资源已在非活动桌面用 CreateDialogIndirectParamW 和测试回调重放。对话框首绘均记录适配器 301，验证主题、业务控件、命中、关闭否决、原框恢复。两个带最小化键的主模板还验证了刷新前旧操作丢弃、最小化和还原、宿主重新写入标题及样式刷新。按摘要去重，复用的父模板只计一次。未加载第三方模块，未测试真实宿主的自绘和业务回调。
- [新版](demos/window-styler/out/electron05/verify-react-label.log)的 1502 项清单文件及清单本身均与磁盘一致。ZIP SHA-256 为 3dcf982646d9f8e329445b6f82a9fc5788dbdb56c6a212860a7bea43af5d34cb。上一版备份在 out/previous-sdk-20261226-100254。原生控制器和两个宿主保持运行。

## 2026-12-26 双重预留标题

- [x] 05 Electron 双重预留的三列标题 -- OpenCode。[资源结构](demos/window-styler/out/device-1226/software/double-reservation.json)确认外层宽度与末列空槽使用相同预留值。宿主接入后同步收起两处预留，按页面和内层缩放保持 12 DIP 圆点、20 DIP 槽位。[本地](demos/window-styler/out/electron05/double-overlay.json)和[打包](demos/window-styler/out/electron05/double-packaged.json)各通过 15 组，另有 12 组回归。[主窗](demos/window-styler/out/electron05/double-overlay-3.png) · [子窗](demos/window-styler/out/electron05/double-overlay-2.png) · [工具窗](demos/window-styler/out/electron05/double-overlay-1.png) · [发布核验](demos/window-styler/out/electron05/verify-double.log)。已安装软件尚未接入，现场仍按 7/10 记录。
- 175% 缩放时，CSSOM 长度序列化与 env 回退值精度不同。统一按 CSS 长度序列化后通过测试。隔离桌面个别运行有 GPU 缓冲区告警，三张截图均正常。ZIP SHA-256 为 e98a795d111e65cb8232743b22838f8d931e40b0d57333dd853946245a9304d6。

## 2026-12-26 单行滚动标签标题

- [x] 05 Electron 单行裁切与滚动标签 -- OpenCode 的[标签栏资源](demos/window-styler/out/device-1226/software/clipped-tabs.json)。灯组位于滚动区外，保留菜单、标签、弹性空白和工具区。[本地页](demos/window-styler/out/electron05/clipped-tabs.json)与[打包页](demos/window-styler/out/electron05/clipped-packaged.json)各通过 15 组，另有 15 组回归。已核对[主窗](demos/window-styler/out/electron05/clipped-tabs-3.png)、[子窗](demos/window-styler/out/electron05/clipped-tabs-2.png)、[工具窗](demos/window-styler/out/electron05/clipped-tabs-1.png)和[发布包](demos/window-styler/out/electron05/verify-clipped.log)。宿主模块已发布，未接入已安装的 OpenCode。
- 主窗与两级所属窗从标签行切到三列网格再返回，旧按钮均未触发关闭。80% 至 175% 缩放下验证首尾标签可见、焦点与工具栏命令，超宽工具栏交还原布局。现场沿用同权限 7/10。ZIP SHA-256 为 e3f918ebcc35bfb1411f51d8e4c7183eb521db9459fe60e3bb9931cbaaf3f48c。

## 2026-12-26 无文字操作标题栏

- [x] 05 Electron 无文字操作标题栏 -- ChatGPT 的[两份组件资源](demos/window-styler/out/device-1226/software/optional-label.json)声明标题文字可选。支持单按钮、多组操作和输入框，切换文字时保留灯组与焦点。[本地页](demos/window-styler/out/electron05/react-actions.json)与[打包页](demos/window-styler/out/electron05/actions-packaged.json)各通过 18 组，另有 21 组文字标题回归。[主窗](demos/window-styler/out/electron05/react-actions-3.png) · [子窗](demos/window-styler/out/electron05/react-actions-2.png) · [工具窗](demos/window-styler/out/electron05/react-actions-1.png) · [发布核验](demos/window-styler/out/electron05/verify-actions.log)。已发布宿主模块，ChatGPT 现场仍需主进程与页面接入。
- 标题标记、拖动能力或控件命中条件撤销时交还布局。隔离运行曾有 GPU 缓冲区告警，主窗、子窗与工具窗截图均正常。现场沿用同权限 7/10。ZIP SHA-256 为 160faebe4667fe211667b01762db7de91c94812da53610fcee62d12be9168f59。

## 2026-12-26 双侧测量网格标题栏

- [x] 05 Electron 双侧测量网格标题栏 -- ChatGPT 的[页面组件](demos/window-styler/out/device-1226/software/shell-grid.json)。保留外层鼠标穿透、分隔线、侧栏占位和原工具区。灯组独立接收点击，随宿主同步刷新。[本地](demos/window-styler/out/electron05/shell-grid.json)与[打包协议](demos/window-styler/out/electron05/shell-packaged.json)各通过 15 组，普通并列布局 24 组回归通过。[主窗](demos/window-styler/out/electron05/shell-grid-3.png) · [子窗](demos/window-styler/out/electron05/shell-grid-2.png) · [工具窗](demos/window-styler/out/electron05/shell-grid-1.png) · [发布核验](demos/window-styler/out/electron05/verify-shell.log)。宿主模块已发布，已安装的 ChatGPT 仍缺创建前接入。
- 验证 80% 到 175% 缩放、镜像、换肤、边栏替换、标题重建、重载和关闭否决。相对定位零偏移兼容 auto 和 0px。保持现场 7/10，沿用 05 分组。ZIP SHA-256 为 b604558e21050f0e89554817b6dedaade197fc986186b939e04732be53066565。

## 2026-12-26 原生可调整大小的对话框

- [x] 09 Win32 可调整大小的系统对话框 -- 7-Zip、系统信息、Bandicam、UltraISO 便携启动器、Inspect、CrashSender 和新驱动安装工具。[14 个原始模板](demos/window-styler/out/device-1226/rollout/sizing-verified.json)在隔离桌面复用正式版 301。[三键 7 个](demos/window-styler/out/device-1226/rollout/sizing-max1.log)通过最大化、换肤、还原、最小化和样式重设。[单键 7 个](demos/window-styler/out/device-1226/rollout/sizing-sub1.log)含六个所属窗。均通过首绘、命中、关闭否决和卸载。未运行应用逻辑。
- 从已归类的 437 个本机文件中提取 68 个不同的系统标题模板，选择 14 个验证命令。对照正式包与测试库散列一致。未另加适配器或现场通过数。

## 2026-12-26 首显后动态填充的系统对话框

- [x] 09 Win32 首显后动态填充正文的系统对话框 -- VMware Workstation、Windows 照片导入、Windows SDK 查看器。[三种原始模板](demos/window-styler/out/device-1226/software/template-inspection/empty-evidence.json)分别保留关闭、关闭与最小化、关闭与最大化。适配器 301 通过 [x64](demos/window-styler/out/device-1226/rollout/dynamic-x64.log) 和 [x86](demos/window-styler/out/device-1226/rollout/dynamic-Win32.log) 各 128 项检查。[三个原始模板](demos/window-styler/out/device-1226/rollout/dynamic-resource1.log)和[两个已有导航控件的向导](demos/window-styler/out/device-1226/rollout/dynamic-wizard.log)均通过隔离重放。[双架构包](out/WindowChanger.zip)已[核验](demos/window-styler/out/device-1226/rollout/dynamic-verified.log)，已[升级运行版](demos/window-styler/out/device-1226/rollout/dynamic-activation.log)，用户规则未变。原始模板测试未计入现场通过数。
- 扫描 2961 个组件库，按资源去重得到 225 个模板、91 种布局。KBDTAILE.DLL 和 LicenseManager.dll 读取错误 193，已确认[两个文件全为零](demos/window-styler/out/device-1226/software/companion-warnings.json)，无可解析的窗口资源。新增 80CC00C8、80CA0840、90CD0040 三种样式。四个空模板的识别数由 1 增至 4。
- 首次激活时编辑框全选与系统原生对照一致。激活后手动选择的文字在换肤后保持。所属窗、从右到左布局、命令权限、样式重设、关闭否决和卸载均已检查。测试未执行第三方应用逻辑。
- 10:51 已通过项目自身退出命令切换至新版，保留 WindowRules。旧版目录及压缩包保存在 out/previous-20261226-105107。新版控制器 15980，x86 宿主 828，x64 宿主 4952。[同权限采样](demos/window-styler/out/device-1226/rollout/dynamic-live.md)共 27 窗、20 种签名，标题结构通过 7/10（70%）。
- 10:51 启动的进程在首次采样后退出，未查到对应崩溃记录，原因未确定。10:54 直接从正式目录以原权限[重启](demos/window-styler/out/device-1226/rollout/dynamic-restart.log)，控制器 14984，宿主 7028 和 12612。[普通权限采样](demos/window-styler/out/device-1226/rollout/dynamic-restart.json)分布仍为 5 个绑定、2 个登记、3 个未接管。已逐项比对正式目录、正式 ZIP 与清单，共 1503 个文件。

## 2026-12-26 早期现场快照

- [ ] [11:59:52 同权限现场复核](demos/window-styler/out/device-1226/rollout/owned-live.md) -- 5 窗绑定、1 窗仅核对结构，合计 6/10（60%），不等于功能验收。该版任务管理器存在灯位和输入问题，已由 12:54 版修复。Edge、QQ、ChatGPT 未接管。
- [ ] [10:51 升级后现场核对](demos/window-styler/out/device-1226/rollout/dynamic-live.md) -- 标题结构覆盖 7/10（70%）。命令提示符两窗、Visual Studio、Universal x86 Tuning Utility、CC Switch 共 5 窗有绑定标记（50%）。Windows Terminal 和任务管理器另有 2 窗确认替代灯组。Edge、QQ、ChatGPT 未通过。资源管理器已离开样本，整机验收未完成。
