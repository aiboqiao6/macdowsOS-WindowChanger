# Finder 与 AppKit 面板静态分析

## 采集命令

Windows 上使用 LANUSE 的普通用户命令接口。密钥由本地文件或 `LANUSE_TOKEN` 环境变量提供。生成报告需要 Mac 已安装 Xcode 或 Command Line Tools。

```powershell
python .\scripts\collect-finder.py --lanuse-url http://192.168.0.180:8765 --token-file '.\private.key' --output .\finder.txt
python .\scripts\collect-finder.py --lanuse-url http://192.168.0.180:8765 --token-file '.\private.key' --target open-save-panel --output .\open-save-panel.txt
python .\scripts\collect-finder.py --lanuse-url http://192.168.0.180:8765 --token-file '.\private.key' --target appkit-glass --output .\appkit-glass.txt
python .\scripts\collect-finder.py --lanuse-url http://192.168.0.180:8765 --token-file '.\private.key' --index-only --target open-save-panel --output .\open-save-panel-index.txt
python .\scripts\collect-finder.py --lanuse-url http://192.168.0.180:8765 --token-file '.\private.key' --index-only --output .\finder-index.txt
```

脚本也接受已配置的 SSH 别名，例如 `python .\scripts\collect-finder.py mac-analysis --output .\finder.txt`。默认采集包清单、签名、授权项、Mach-O 头与加载命令、直接依赖、符号、Objective-C 元数据和所有切片的 `__TEXT,__text` 反汇编。`--inventory-only` 跳过 Xcode 工具，`--index-only` 输出 dyld 函数起点、导入导出和所选资源索引。LANUSE 方式在 Mac 的临时目录生成压缩报告，分块传输并校验 SHA-256，正常完成后清理临时文件。

## 实机证据

2026 年 12 月 3 日，实体机报告 macOS `27.2.1 (26B131)`。Finder 包版本 `27.2`，构建 `1865.1.20`，执行文件 26,274,368 字节。分析未启动 Finder 调试器、打开或操作 UI、使用管理员命令、截图或录屏。

| 报告 | 覆盖范围 | 校验 |
| --- | --- | --- |
| [Finder 主程序](../out/finder-static/26B131/finder.txt) | `arm64e`、`arm64e.x1`，共 4,212,676 行带地址的反汇编，125 项直接动态库依赖 | 14 节退出码均为 0，传输哈希通过 |
| [Finder 索引](../out/finder-static/26B131/finder-index.txt) | dyld 导入、导出、初始化器、函数起点，以及选定 NIB 和中文资源 | 20 节退出码均为 0，传输哈希通过 |
| [AppKit 打开／存储面板服务](../out/finder-static/26B131/open-save-panel.txt) | `x86_64`、`arm64e`、`arm64e.x1`，共 34,135 行带地址的反汇编 | 14 节退出码均为 0，传输哈希通过 |
| [AppKit 面板资源和 dyld 索引](../out/finder-static/26B131/appkit-panels/panel-index.txt) | 服务入口 NIB、两个面板归档、三张本地化表、中文动作及动态加载索引 | 13 节退出码均为 0，六项资源与 [独立采集清单](../out/finder-static/26B131/appkit-panels/resources.json) 中的 SHA-256 一致 |
| [NIB 对象和属性](../out/finder-static/26B131/nib-layouts.json) | `GotoWindow`、`FinderView`、`ColumnView`、`GalleryCollectionView`、`ProgressErrorView` | 五个源 NIB 均以 Mac 端 SHA-256 核对，用 nibarchive 1.1.0 离线解析 |
| [AppKit 警告归档](../out/finder-static/26B131/appkit-alerts/alert-layouts.json) | 通用警告、文档非模态提示及异常提示的对象、几何与连接 | [四项原始资源](../out/finder-static/26B131/appkit-alerts/resources.json) 均通过 SHA-256 校验 |
| [列内预览 NIB](../out/finder-static/26B131/column-preview-layout.json) | 选取 `ColumnPreview` 的视图层级、布局、控制器和连接信息 | 1,154 个对象，47,095 字节，Mac 端 SHA-256 与解析输入一致 |

Finder 可执行文件 SHA-256 为 `e7449ccdb76778275fefba432a893f7cfd3257b13ce723d2f3a987a84e7ba85a`。`arm64e` 切片 UUID 为 `2CD2F9EB-F17E-30FC-9EF7-CD4A8C1A1770`，`arm64e.x1` 切片 UUID 为 `204C7D7A-5D31-3B63-9A7D-E0D7E665FB59`。AppKit 面板服务可执行文件的 SHA-256 为 `57f6493243e008dce40139015140a227a7a4ad7b919e14008d99ebc4e6e9083b`。

## 窗口、面板与提示

| 功能 | 实机静态证据 | Windows 当前状态 |
| --- | --- | --- |
| Finder 前往文件夹 | `GotoWindow.nib` 含 264 个对象，归档窗口尺寸为 460 × 50 pt，结果滚动区归档高度为 0 pt，表格默认行高为 17 pt。窗口内容类声明为 `NSVisualEffectView`，路径字段为 `TPathTextField`。Mach-O 含 `TGoToWindowController`、`TGoToAutoCompletionController` 和 `TGoToItemsViewController`。中文资源声明“前往文件夹”“输入路径”“输入补全路径”。 | Files 提供目录浏览、行内路径补全、候选切换和 Tab 填入。候选完整排序规则与玻璃效果仍需对照。 |
| Finder 浏览窗口 | `FinderView` 及列视图、画廊视图各有独立 NIB。直接依赖包括 AppKit、QuartzCore、SwiftUI、CoreUI、QuickLookUI、FileProvider 和 DesktopServicesPriv。 | Files 提供图标、列表、列和画廊。列视图可按选择连续展开多级目录，并支持跨列键盘导航。画廊提供图像大图与缩略项，能读取 Windows Shell 缩略图并回退到关联图标。独立快速预览支持图像、纯文本、音频、视频和 PDF，可解锁 Windows 渲染器支持的受密码保护 PDF。快速预览、列内和侧栏共用的预览组件也可显示 Shell 缩略图。列宽可拖动，双击分隔线可按名称适配宽度。选中文件时在浏览列右侧显示内容和文件信息。系统预览扩展仍待映射。 |
| 文件操作提示 | Finder 从 AppKit 导入 `NSAlert`，也包含自定义 `ProgressErrorView.nib`。后者以 `TSkipKeepBothReplaceConflictViewController` 为所有者，归档三个动作按钮和“应用于全部”选项。 | Files 统一了错误通知、重命名和普通文件复制冲突。互补的同名目录可以在 Files 中合并。普通文件的单项和批量移动冲突也会打开应用内面板。目录、重解析点及无法验证身份的项目由 Windows Shell 处理。 |
| 通用打开／存储面板 | Finder 从 AppKit 导入 `NSOpenPanel`。实机 `com.apple.appkit.xpc.openAndSavePanelService.xpc` 另有 `NSOpenPanelService`、`NSOpenPanelServicePanel`、`NSSavePanelService` 类和 XPC 调用。 | 应用可调用 Files 文件夹选择器，传入所有者 HWND、标题和确认文案。Qt 调用方适配器可管理模态输入。Windows 原生通用项对话框仍由调用应用配置 `IFileDialog`，目录关联只影响 Shell 打开目录的动作。 |

归档尺寸是应用布局前的初始值。展开后的窗口几何、玻璃合成参数、动画时序和无障碍设置下的呈现仍需实机对照。两个主程序的切片反汇编已采集。其间接共享缓存依赖、私有框架、全部函数语义和其他系统提示宿主仍需单独分析。Windows 的 UAC 提示默认由安全桌面显示。

参考 [NIBArchive 解析器](https://github.com/MatrixEditor/nibarchive)、[Apple 的 NSOpenPanel 文档](https://developer.apple.com/documentation/AppKit/NSOpenPanel)、[Microsoft 通用项对话框文档](https://learn.microsoft.com/windows/win32/shell/common-file-dialog)和 [Microsoft UAC 文档](https://learn.microsoft.com/windows/security/application-security/application-control/user-account-control/how-it-works)。

## AppKit 打开与存储面板

本次通过实体 Mac 的普通用户 CLI 采集的 arm64e [呈现符号索引](../out/finder-static/26B131/appkit-panels/presentation-index.txt) 包含四个成功区段，压缩传输哈希已验证。AppKit 导出 `NSAnimationContext`、`_NSWindowTransformAnimation` 和窗口入场、退场完成通知，并从 QuartzCore 导入过渡、弹簧和时间曲线相关符号。面板服务的 Objective-C 元数据还列出了远程窗口呈现顺序、入场前配置、文档附着面板位置及附件区展开动画的选择器。库级导入与选择器能定位继续分析的入口，尚未确定独立面板实际选择的曲线与时长。[面板服务反汇编与元数据](../out/finder-static/26B131/open-save-panel.txt)

服务的 `main.nib` 只有 15 个对象，归档了 `NSApplication`。面板视图来自 AppKit 的 `NSLocalSavePanel.nib` 与 `NSRemoteSavePanel.nib`，分别有 854 和 722 个对象。两个归档都包含 `NSOpenAndSavePanelContentView`，初始归档尺寸为 855 × 1031 pt。内容视图中的浏览区、名称字段、附件区和进度指示器各有独立对象。取消和确认按钮分别连接到 `_cancelButton` 和 `_okButton`，默认几何均为 66 × 24 pt。新建文件夹按钮为 93 × 24 pt，连接到 `newFolder:`。中文本地化表含“打开”“取消”“保存”。窗口随调用参数与运行时布局调整，归档几何只作为布局基准。[归档对象与连接](../out/finder-static/26B131/appkit-panels/panel-layouts.json)

Windows 的 `IFileDialog` 由调用方创建，文件夹模式由调用方设置 `FOS_PICKFOLDERS`。公开接口提供配置、扩展控件和结果读取。UAC 等安全桌面提示使用单独的系统显示路径。[Microsoft 通用项对话框](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/legacy/bb776913%28v%3Dvs.85%29) [Microsoft 文件夹选择标志](https://learn.microsoft.com/windows/win32/api/shobjidl_core/ne-shobjidl_core-_fileopendialogoptions)

Windows 的 `macdowsOS Files.exe --pick-folder [起始目录]` 复用四种浏览视图并过滤文件，包括深层子列。“新建文件夹”“取消”“打开”采用归档的按钮尺寸。选择器以归档的 855 × 1031 作为初始逻辑像素尺寸，在指针所在显示器的工作区居中，空间不足时逐轴缩小。定向回归在 2560 × 1400 逻辑像素工作区实测面板与三个按钮的尺寸，并以 1280 × 680 和位于负坐标的 680 × 400 工作区验证限幅几何。工作区坐标用例覆盖几何计算。另在运行中把选择器缩到 480 × 360 逻辑像素，检查搜索、路径输入、浏览区和三个底部按钮的实际布局，并用鼠标操作窄布局中的图标／列表菜单、新建文件夹和确认。面板采用 Windows 版的窄布局规则。定向测试和含 WAV、H.264、PDF 的 Windows Release 全量冒烟回归均通过。目标目录通过重定向的标准输出返回一行 UTF-8 JSON。选择、取消和启动失败分别使用退出码 0、1、2。Windows 版选择器按系统动画设置淡入和淡出。淡入为 150 ms，淡出为 100 ms，均为 Windows 版参数。退场时保留所有者模态约束并锁定已确认目录，动画结束后返回结果。定向和全量 Release 回归通过了动画开合、确认、取消、拒绝在退场期间重新提交，以及禁用动画后的立即关闭。原生阴影与侧栏材质随窗口透明度同步，当前用例尚未对这两块原生表面单独取样。调用进程需要主动采用这个入口。第三方通用对话框及安全桌面提示仍由各自的宿主显示。

定向测试覆盖了含中文、空格、井号和字面 `%23` 的路径、子列过滤、进入目录、新建文件夹、拒绝跨目录名称，以及真实 EXE 的选择、取消和无效起始目录。检查窗口焦点后通过按键驱动目录进入和取消，也验证了窗口启动后的键盘确认。

### 文件夹选择器的调用窗口

Files 的 `--owner-hwnd` 使用调用方的顶层 HWND 设置原生所有权，在其所在显示器的工作区内放置 855 × 1031 逻辑像素面板。CLI 支持自定义标题和确认按钮文案，仍通过 UTF-8 JSON 和退出码区分选择、取消和失败。Qt 调用方适配器在等待子进程期间禁用所有者输入，返回后恢复。所有者被销毁时，面板退出并返回取消。调用方需要主动接入。其他进程的标准 `IFileDialog` 及安全桌面提示的自动接管尚未实现。[Qt 的外部窗口接口](https://doc.qt.io/qt-6/qwindow.html#fromWinId) [Win32 对话框所有者语义](https://learn.microsoft.com/windows/win32/dlgbox/about-dialog-boxes#dialog-box-owner-window)

Release 的 `-FolderPickerOnly` 用真实 Files 子进程验证了 HWND 所有权、与父窗口处于同一显示器、模态期间禁用父窗口、成功选取与启动失败后的恢复、父窗口关闭时取消，以及无效 HWND 返回错误。包含新用例的 Windows Release 全量冒烟通过，混合 DPI 的多显示器环境仍待验证。

### 文件夹选择器多选

Finder 的导入表引用 AppKit 的 `NSOpenPanel`，选择器表包含 `setCanChooseDirectories:` 和 `setAllowsMultipleSelection:`。AppKit 面板服务的远程协议声明 `delegateValidateURLs:withReply:`，服务实现包含通过 URL 列表向宿主请求确认的路径。Apple 公开的多选接口由调用方启用，通过 `urls` 返回选中的项目。[Finder 导入索引](../out/finder-static/26B131/finder-index.txt) [Finder 选择器表](../out/finder-static/26B131/finder.txt) [AppKit 面板服务反汇编](../out/finder-static/26B131/open-save-panel.txt) [Apple 的多选接口](https://developer.apple.com/documentation/appkit/nsopenpanel/allowsmultipleselection)

Files 的 `--pick-folder --picker-multiple` 复用四种视图的项目选择。列视图的多选限于活动列。确认时检查每一个目录，全部有效才记录结果并开始退场。多选模式的结果为 UTF-8 JSON 的 `paths` 数组，原单选模式仍返回 `path`。Qt 调用方可使用 `MacdowsFiles::pickFolders` 获得路径列表和原有的选择、取消、失败状态。

Windows x64 Release 全量冒烟通过。进程内用例通过 Shift+方向键、Ctrl+A、Ctrl+单击及 Enter 选取两个目录并检查完整路径，覆盖混入普通文件时拒绝整组选取及退场期间阻止二次提交。Qt 调用方另以真实 EXE 验证多选模式下单目录也通过数组返回，以及模态期间禁用和结束后恢复所有者窗口输入。多目录在同一次跨进程返回的场景尚未单独驱动。

## Finder 移到废纸篓与放回

实体 Mac 的 Finder `arm64e` 切片公开 `TBaseBrowserViewController::cmdMoveToTrash:`（`0x1000E9A90`）和 `handleMoveToTrashCommand:immediately:`（`0x1006D1A08`）。列视图有同名入口（`0x10053AF84`）。本轮通过实体 Mac 的普通用户 CLI 读取了 macOS 27.2.1（26B131）的三个简体中文字符串表。命令菜单、通用失败提示和锁定项目确认分别对应 `300787.title`、`Could not move the items to the Trash.` 和 `MT15`。Apple 的手册说明普通操作将项目移到废纸篓，锁定项目需确认。 [实机字符串证据](../out/finder-static/26B131/trash-localization.txt) [实机方法索引](../out/finder-static/26B131/finder-objc-dyld.txt) [Apple 的废纸篓说明](https://support.apple.com/en-euro/guide/mac-help/mchlp1093/27/mac/27)

Files 的 Ctrl+Delete、Delete、普通右键删除和「更多选项」共用 Windows 回收站操作。Windows 只读文件映射到 Finder 的锁定确认，确认和失败复用应用内的玻璃弹窗。后台操作开始前核对所选项目的文件标识，确认期间原路径被替换时会提示重新选择。在 Qt 的 Windows 回收站实现中，Shell 表明本次只能执行永久删除时，进度回调拒绝操作。Release 专项测试从键盘、应用菜单和右键菜单触发回收，验证只读文件取消和确认、项目被替换时保护两个文件、占用中的项目保持原位，以及从 Windows 回收站恢复测试文件和目录。[Qt 文件回收接口](https://doc.qt.io/qt-6/qfile.html#moveToTrash) [本项目所用 Qt 版本的 Windows 实现](https://github.com/qt/qtbase/blob/v6.11.1/src/corelib/io/qfilesystemengine_win.cpp)

Finder 的两个切片将「移到废纸篓」与「放回」汇入 `TBaseBrowserViewController::handleMoveToTrashOrPutBackCommand:`，实现地址在 `arm64e` 为 `0x1000E9AF8`，在 `arm64e.x1` 为 `0x1000E65A8`。这个方法的静态证据定位了共享入口。Files 从「更多选项」打开应用内废纸篓，通过 Windows Shell 读取项目原位置和删除时间，以 Shell 项目标识执行放回。原位置已有同名项目时，提示用户先移走或重命名。Release 全量冒烟从实际 Windows 回收站放回文件，覆盖同名项目来自不同目录、原位置冲突和过期标识。[arm64e 方法索引](../out/finder-static/26B131/function-map/arm64e.tsv) [arm64e.x1 方法索引](../out/finder-static/26B131/function-map/arm64e.x1.tsv)

Finder 将单项「立即删除」和整个废纸篓的「清倒」分到不同命令。`arm64e` 的 `cmdDeleteImmediately:` 位于 `0x1006D0358`，`cmdEmptyTrash:` 与 `cmdEmptyTrashSilently:` 分别位于 `0x1000EA08C` 和 `0x10040D660`。两个清倒入口加载同一全局指针，分别将 0 和 1 传给 `0x1002810CC`。该函数在成功分支调用 `0x1003DBC3C`。简体中文资源 `300770.title` 和 `N153.2` 给出「立即删除…」，`MT18_V1` 说明操作不可撤销，`A15` 和 `A16` 是清倒确认文案，`ET2` 和 `ET4` 分别对应进行中和停止。 [实机反汇编](../out/finder-static/26B131/finder.txt) [实机简体中文字符串](../out/finder-static/26B131/permanent-delete-localization.txt)

Files 的普通目录和废纸篓都提供「立即删除…」及 Shift+Delete。普通目录在确认后复核文件标识，再调用 Windows Shell 永久删除。废纸篓以 Shell 项目标识指定对象。定向测试验证普通文件和包含子项的文件夹从原目录移除且未进入回收站，以及 Esc 取消、路径被同名文件替换时保留两份数据。废纸篓用例也验证单项放回、删除、不同目录同名区分和清倒确认。 [Windows Shell 删除接口](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-ifileoperation-deleteitem)

Files 的「清倒废纸篓…」显示确认，默认选择「取消」。确认后在后台调用 `SHEmptyRecycleBinW` 清倒当前账户在各驱动器上的 Windows 回收站，随后刷新列表。实测已覆盖对话框、默认焦点、回车取消及测试项目保留。全盘清倒的执行未在当前账户实测，仍需独立回收站验证。Windows Shell 无进度窗口模式下的清倒过程目前以应用内状态显示，Finder 的停止动作与静默清倒路径仍待匹配。 [Windows 清倒接口](https://learn.microsoft.com/en-us/windows/desktop/api/shellapi/nf-shellapi-shemptyrecyclebinw)

## AppKit 通用警告与异常提示

`NSAlertPanel.nib` 有 189 个对象。它的窗口模板为 260 × 328 pt，标题和说明字段的归档宽度均为 220 pt，64 × 64 pt 的图标槽默认引用 `NSApplicationIcon`。三处纵向排列的动作槽均为 240 × 40 pt，通过 `buttonPressed:` 分派操作。归档还有独立的帮助及抑制按钮。尺寸来自 AppKit 归档，应用可在运行时调整内容。Files 的文件操作错误和只读回收确认采用 260 逻辑像素宽的居中布局、项目自身的文件夹图标、可滚动文本及纵向操作按钮，继续使用共用玻璃背景。

另两种归档具有独立布局。文档非模态提示含 57 个对象，归档内容视图为 200 × 90 pt。异常提示有 251 个对象，窗口模板为 479 × 331 pt，包含 367 × 161 pt 的可滚动详情区域，按钮连接到 `btnShowDetailsClicked:` 和 `btnClicked:`。其本地化表包含 `zh_CN`、`zh_TW` 和 `zh_HK`。Windows 的文档非模态提示仍待实现。[AppKit 警告归档对象与连接](../out/finder-static/26B131/appkit-alerts/alert-layouts.json)

Windows 调用方现在可以启动 Files 的 `--show-alert`，把自身的文件操作提示交给共享弹窗。支持标题、确认和取消文案，以及所有者窗口。Qt 调用方可使用随 Files 提供的适配器，在子进程运行期间暂停所有者窗口的输入。Windows Release 全量回归用真实子进程验证了确认、带取消按钮时回车取消、拒绝空消息、所有者关闭后退出，以及正常退出和参数失败后恢复所有者输入。这条路径覆盖主动接入的应用。独立提示窗口采样后方的 Windows 窗口，使用同一玻璃着色器。启动时读取 Windows 动画设置，并在弹窗出现时为默认按钮设置键盘焦点。系统安全桌面和其他程序自己创建的提示仍由各自的宿主处理。

### 展开的异常详情

`NSExceptionAlert.nib` 对象 71 是 `heightCollapseConstraint`，约束摘要字段与底部动作之间的距离，常量为 20 pt、优先级为 499。对象 12 的详情内容绑定到 `self.exceptionMessage`。简体中文资源 `67.title` 为「显示详细信息」。展开的归档将详情区放在距左 92 pt 的位置，宽 367 pt、高 161 pt。归档能确认布局与展开控制的入口，运行时动画参数仍待定位。[归档对象](../out/finder-static/26B131/appkit-alerts/alert-layouts.json) [24 项布局约束及源哈希](../out/finder-static/26B131/appkit-alerts/exception-layout-constraints.json) [简体中文提示资源](../out/finder-static/26B131/appkit-alerts/NSExceptionAlert.loctable)

Files 的复制队列和目录合并失败使用带展开区的提示，显示失败数量和可选中的逐项 Windows 错误。详情区采用归档尺寸和间距，弹窗复用 Files 玻璃材质，按 Windows 动画偏好展开和收起。Windows 版的展开为 160 ms，复用组件的淡入和退场。提示确认关闭后保留已成功完成的文件操作。

Windows x64 Release 全量冒烟通过。合并测试在等待确认时修改目标文件，验证中止后保留原内容、Tab 与回车展开和收起、Esc 关闭，以及 479 像素面板宽度、按钮和详情区尺寸。批量测试在等待冲突决定时移除 16 个源文件，核对逐项错误、详情滚动和队列继续复制后续可用文件。软件渲染下的剪贴板与目录合并专项也通过。实际应用崩溃后的 AppKit 报告流程仍待单独对照。

## AppKit 液态玻璃静态证据

实体 Mac 的 arm64e 共享缓存中，AppKit 导出 `NSGlassEffectView` 的圆角、着色、内容透镜、自适应外观、默认动画和后备图层入口。它还导出具有间距、布局和后备图层入口的 `NSGlassEffectContainerView` 和材质上下文类。AppKit 的导入表引用 QuartzCore 的 `CABackdropLayer`。QuartzCore 同一切片导出高斯模糊、位移映射、玻璃前景和玻璃背景等滤镜键，以及背景感知输入键。[AppKit 导出](../out/finder-static/26B131/appkit-glass/appkit-exports.txt) [AppKit 与 QuartzCore 引用](../out/finder-static/26B131/appkit-glass/framework-references.txt)

`dyld_info -objc` 会报告无法从共享缓存打印该库的 Objective-C 元数据。Finder 各表面实际采用的滤镜、参数、合成顺序和动画曲线仍待定位。新版采集脚本以普通用户身份重现了该索引。五个区段均返回 0，警告保留在索引中。 索引的本地 SHA-256 为 `9b2991e96ea329ce7b97274c16fa289fea01d1c965317c6d590bc81655e7873e`。[采集结果](../out/finder-static/26B131/appkit-glass/glass-index.txt)

### Finder 的材质选择与采样范围

从实体 Mac 的 SDK 26.5 NSVisualEffectView.h 提取枚举，再与 26B131 两个 Finder 切片的 Objective-C 桩调用和紧邻调用的 ARM64 mov 实参交叉核对。两个切片各有 17 个相同语义的调用，包括 12 个材质设置和 5 个同函数内的混合模式设置。索引记录每个架构的实际地址。对于未命名函数，保留函数起点供追溯。[SDK 枚举](../out/finder-static/26B131/appkit-glass/visual-effect-sdk-enums.txt) · [双切片调用索引](../out/finder-static/26B131/appkit-glass/finder-visual-effect-calls.tsv)

| Finder 表面 | 该调用点的静态证据 |
| --- | --- |
| 前往文件夹 | 窗口加载和切换加载状态时传入 ContentBackground（18）。 |
| 路径栏与侧栏 | 配置方法传入 WindowBackground（12）和 WithinWindow（1）。 |
| 浏览窗口动画覆盖层 | 准备方法分别传入 Sidebar（7）和 Selection（4）。 |
| 标签菜单的选择背景 | 布局方法传入 Selection（4）和 BehindWindow（0）。 |
| 返回原位置提示 | 背景配置传入 Popover（6）和 WithinWindow（1）。 |
| 桌面图标遮罩 | 调用传入 28。此 SDK 的公开枚举没有该值。 |

本次证据定位的是 Finder 传给 AppKit 的语义材质及采样模式。具体滤镜系数、层叠合成及 AppKit 运行时回退仍待定位。通过普通用户 CLI 读取 SDK 和二进制证据。索引可以用 python scripts/index-finder-materials.py 从已有 Finder 报告重新生成，两切片枚举结果已自动比对。

## Windows 弹窗玻璃验证

Files 按弹窗当前位置和缩放截取应用内背景，保留模糊所需的周边像素。片元着色器直接从捕获纹理采样，在一遍渲染中完成折射、模糊、着色和方向性反光。路径输入栏从浏览区自己的窗口内背景取样。侧栏仍使用 Windows Acrylic。独立提示通过 Windows Graphics Capture 取得其后方背景，复用同一着色器。Windows 透明效果关闭、背景不可取得或使用软件渲染时，使用实色圆角样式。模糊权重、着色和反光是 Windows 实现参数。AppKit 的实际合成参数和动画曲线尚未确认。

Windows x64 Release 全量冒烟通过，包含音频、H.264 视频和 PDF 预览。玻璃专项以实际 Files 弹窗验证背景透色、接缝模糊、边缘折射、圆角裁切和实色回退，覆盖路径输入栏的窗口内取样与实色切换。独立提示和文件夹选择器的用例验证窗口后的色块、独立提示移动后的采样区域、透明效果关闭后的回退。软件渲染专项通过。WindowChangerUI x64 Release 成功重新编译共享弹窗与着色器资源。全量用例在产生 F1 输入前等待独立提示取得活动窗口焦点。

## 两个切片的 Objective-C 入口

补充的 [带选择器名的 Objective-C 元数据](../out/finder-static/26B131/finder-objc-dyld.txt) 由实体 Mac 的 `dyld_info -objc` 生成。两个切片各有 883 个 `@interface` 名称和 14,672 个带实现地址的命名方法。按名称比较，两边的方法集合相同，地址各自独立。`dyld_info` 将第二个切片显示为 `unknown`，原始文件识别和 Mach-O 头记录其为 `arm64e.x1`。这些计数只覆盖 Objective-C 元数据。

| 功能 | `arm64e` 方法与归档证据 |
| --- | --- |
| 路径输入和补全 | `TGoToWindowController::userDidTypeTab` 位于 `0x10044E834`，`autoCompleteNow` 位于 `0x100450B18`，结果更新方法 `updateSuggestedItems:` 位于 `0x1004514D4`。NIB 的 `_pathTextField` 和 `_pathCompletionTextField` 是两个字段。 |
| 最近目录和候选选择 | `TGoToAutoCompletionControllerFinderDelegate::recentItems` 位于 `0x1002DEC90`，`globalSuggestedItems` 位于 `0x1002DEFDC`。`TGoToItemsViewController` 有独立的前一行、后一行以及精确匹配条目方法。 |
| 点击和关闭 | `TGoToWindowController` 的单击、双击和关闭动作分别位于 `0x10045015C`、`0x10045036C` 和 `0x1004504D8`。NIB 把右侧按钮连接为 `_closeButton`。 |
| 浏览视图 | `TBrowserViewController` 是公共浏览控制器。列视图使用 `TColumnViewController`。其中 `syncPathWithColumns:delayOpening:forwardKeydownsToNextColumn:`、`setFocusToColumn:` 与 `selectionChanged:inColumn:` 分别是路径同步、列焦点和选中项更新的静态入口。`browser:shouldSizeColumn:forUserResize:toWidth:` 位于 `0x100088394`，`browser:sizeToFitWidthOfColumn:` 位于 `0x100541F10`。列表由 `TListViewController` 实现并提供 `NSOutlineViewDataSource`，图标和画廊都继承 `TIconOrGalleryCollectionViewController`。 |
| 进度与冲突 | `TSkipKeepBothReplaceConflictViewController` 继承 `TTaskErrorOrConflictViewController`。后者有独立的左、中、右动作，前者还声明 `optionKeyDown` 和 `showKeepBothByDefault`。这些方法和 `ProgressErrorView.nib` 对应，静态证据未确定每类冲突的响应组合。 |

Windows 的“前往文件夹”已采用 460 × 50 逻辑像素的收起布局，候选默认收起，展开时输入栏保持原位。清空输入显示最近成功前往的目录。候选按当前路径组件匹配，前缀匹配优先并保留组内排序。可补全的后缀以浅色显示，按 Tab 填入。原版的完整候选排序规则和实时玻璃合成仍待对照。

归档的 `_pathCompletionTextField` 是禁用编辑的 `NSTextField`，初始矩形为 `{{0, 8}, {412, 20}}`，文本色为 `tertiaryLabelColor`。`_pathTextField` 则连接到可编辑的 `TPathTextField`。在 Finder 的 `arm64e` 切片中，`updatePlaceholderWithSelectedItem` 位于 `0x1004516E4`，`userDidTypeTab` 位于 `0x10044E834`，`pathViewInsertionCaretAtEnd` 位于 `0x10044FADC`，`updateSuggestedItems:` 位于 `0x1004514D4`。Windows 冒烟测试覆盖前缀优先、光标移动时隐藏后缀、上下键切换、在候选加载中按 Tab，以及包含空格、井号和百分号的文件 URL。

Windows 的列视图支持拖动分隔线与双击适配名称，宽度按目录记忆至当前窗口关闭。Release 冒烟测试验证了鼠标调整、相邻列和选择不受影响、双击适配长名称，以及后退时恢复同一目录的宽度。[Apple 的列宽操作说明](https://support.apple.com/en-mt/guide/mac-help/-mchlp1745/mac)

## Finder 标签页

Finder 的 arm64e 切片在 `TGlobalWindowController` 的 `0x10039BF00` 暴露 `cmdNewTab:`，在 `TBrowserWindowController` 的 `0x1000FC3D4` 暴露 `cmdToggleTabView:`，在 `TBaseBrowserViewController` 的 `0x1006D3958` 暴露 `cmdOpenInNewTab:`。`NSTabBarDelegate` 的 `tabBar:didMoveTabBarViewItem:fromIndex:toIndex:isChangingPinnedness:` 提供同窗重排入口。协议表还列出 `tabBar:canDetachTabBarViewItem:`、`tabBar:destinationWindowForDetachedTabBarViewItem:`、`tabBar:acceptTabDrop:index:` 和 `tabBar:didFinishTransitionAnimationForWindow:`。Apple 的手册记录了通过菜单或拖动分离标签，以及合并同类窗口的操作。[实体 Mac 的方法索引](../out/finder-static/26B131/finder-objc-dyld.txt) [Apple 的 Finder 标签页说明](https://support.apple.com/en-my/guide/mac-help/mchlp1032/27/mac/27) [Apple 的窗口标签页说明](https://support.apple.com/en-ie/guide/mac-help/mchla4695cce/27/mac/27)

Windows 版支持创建、切换、关闭和拖动重排标签，标签栏溢出时随拖动在边缘滚动。在源窗口内将标签释放到内容区会取消重排。拖出窗口可分离标签，拖到另一个文件管理窗口的标签栏位置会插入该窗口。标签右键菜单可将该页移到新窗口，「更多选项」可将其他文件管理窗口的标签合并到当前窗口。合并前检查浏览窗口中的模态面板和进行中的文件队列。

标签跨窗口移动时重新挂接原页面及模型，保留目录、前后历史、搜索、所选文件及列视图的多级选择。Windows Release 标签专项测试与全量冒烟均通过。测试覆盖拖动分离、拖入标签栏隐藏的窗口、通过右键菜单再次分离，以及合并后销毁源窗口仍能导航。全量冒烟也验证了其他窗口中有模态面板时会暂停合并并保留全部标签。原版标签拖离时的窗口预览、过渡时序和标签栏材质仍待对照。

## 列内预览

实体 Mac 的 `ColumnPreview.nib` 归档包含 1,154 个对象。外层内容与纵向堆栈的初始尺寸都是 312 × 615 pt。预览包装视图 `TQLPreviewViewWrapper` 的初始框架为 `{10, 0, 292, 293}`，名称与种类下方分别有创建、修改、最近打开、标签和 Spotlight 元数据控制器。Finder 的 `arm64e` 切片中，选择叶项目的预览入口 `browser:previewViewControllerForLeafItem:` 位于 `0x1000950F8`，`showDelayedPreview` 位于 `0x1005417A8`，`TColumnPreviewViewController::targetNodesChanged` 位于 `0x1000980E8`。[Mac 端归档清单](../out/finder-static/26B131/column-preview-static.txt) [解析布局](../out/finder-static/26B131/column-preview-layout.json)

Windows 版在选中文件时把预览附在最后一列，选中文件夹时继续展开目录。采用归档宽度、预览区边距及尺寸作为布局基准，随窗口高度调整预览区。列内和侧栏预览复用快速预览的图像、文本、媒体及 PDF 渲染，同时展示种类、大小、创建与修改日期和 Windows 文件系统访问时间。快捷键可切换当前视图的预览，非列视图允许拖动侧栏分隔线。归档给出初始布局。运行时布局、系统标签、Spotlight 属性及快捷操作扩展仍待对照。[Apple 的 Finder 预览面板说明](https://support.apple.com/en-hk/guide/mac-help/mchl1e4644c2/27/mac/27)

Windows Release 冒烟测试通过。新增断言验证了多级目录中选中文件后显示预览与元数据、侧栏分隔线调整与收起、切回文件夹时关闭列内预览，以及加密 PDF 的提示出现时方向键仍控制文件选择。原有普通和加密 PDF 像素、WAV 音频及 H.264 视频用例一同通过。

## 快速预览

Finder 主程序从 QuickLookUI 导入 `QLPreviewPanel`，并链接 QuickLook 和 QuickLookThumbnailing。实机 `TQLPreviewWindowController` 遵循 `QLPreviewPanelDataSource` 与 `QLPreviewPanelDelegate`。在 `arm64e` 切片中，`previewPanel:previewItemAtIndex:` 位于 `0x10009E134`，`previewPanel:sourceFrameOnScreenForPreviewItem:` 位于 `0x10009E578`，`previewPanel:transitionImageForPreviewItem:contentRect:` 位于 `0x10009E6AC`，`previewPanel:handleEvent:` 位于 `0x10009E7A0`。这些入口区分了项目取数、预览起始几何、过渡图像与输入转发。起始几何方法有返回 `NSZeroRect` 的分支，过渡图像方法在控制器或输出矩形指针缺失时返回空值。`TSeamlessOpenerDelegate` 另有两个对应入口，位于 `0x1000670FC` 和 `0x1000676DC`。这些入口与分支给出过渡的数据来源和可缺省条件。动画时长、缓动和材质参数仍未从这些入口确定。

Windows 版从当前浏览选择打开快速预览，方向键切换选中项，支持图像、纯文本以及 Qt Multimedia 能解码的媒体。冒烟测试验证图像和文本切换、文本截断、WAV 播放与暂停、H.264/MP4 的视频输出，以及切换或关闭媒体预览后释放播放器。窗口内部的透明模糊沿用 Files 弹窗组件。四种浏览视图提供可见项目图标的矩形。快速预览从该矩形展开，关闭时取当前选中图标的位置。滚出视口或没有可用的图标时，在窗口中心淡入淡出。Files 弹窗读取 Windows 动画效果设置。冒烟测试通过真实按键打开、切换和关闭预览，验证了四种来源、开合中途的场景坐标、离屏回退、关闭动画后的焦点恢复，以及禁用动画时的居中呈现。Windows 版也从实际显示的项目图标采样过渡图像，按视口裁切，用同一轨迹随弹窗移动，并与内容淡入淡出衔接。实测覆盖四种视图的来源绑定，以及过渡中途的中心坐标、透明度和有效像素。原版生成的具体纹理、动画时序、液态玻璃运行效果和系统预览扩展仍待对照。[Microsoft 的动画设置接口](https://learn.microsoft.com/en-us/windows/win32/winauto/client-area-animation)

## 快速预览的 PDF 插件

在 macOS 27.2.1 (26B131) 上，QuickLookUI 的系统包内各有一个 PDF 显示插件，包标识为 `com.apple.qldisplay.PDF` 和 `com.apple.qldisplay.PDFKit`。两者的动态库依赖都包含 PDFKit。arm64e 的 Objective-C 元数据显示，两个插件都公开当前页的访问方法并包含文档解锁入口。PDFKit 版本另有按页生成缩略图的回调。Finder 主程序导入 Quick Look 面板类型，插件存在和链接关系支持由 Quick Look 插件实现 PDF 的判断。静态证据未确定系统在每个上下文选择哪个插件。

Windows 版使用 `Windows.Data.Pdf` 的密码重载。冒烟测试使用两页 AES-128 加密的 PDF，覆盖首次提示、错误密码后重试、解锁并渲染两页、关闭后重新要求密码。普通 PDF 和损坏文件通过同一次回归。密码通过标准输入管道传给渲染进程，切换文件或关闭预览会结束本次解锁会话。密码面板复用 Files 的快速预览外观，尚未对照 macOS 的布局和动画。[Microsoft 的 PDF 加载接口文档](https://learn.microsoft.com/en-us/uwp/api/windows.data.pdf.pdfdocument.loadfromfileasync)

证据见 [插件清单与依赖](../out/finder-static/26B131/quick-look-pdf.txt) 和 [插件方法索引](../out/finder-static/26B131/quick-look-pdf-objc.txt)。

Windows 端用独立进程调用 Windows.Data.Pdf，按页异步渲染。Release 冒烟测试验证了含特殊字符的文件路径、两页像素、按键翻页、坏文件回退和切换时丢弃旧结果。页缩略图与查找仍待实现。

## 普通文件复制冲突

Finder 的 `ProgressErrorView.nib` 将三个动作和“应用于全部”交给 `TSkipKeepBothReplaceConflictViewController`。实机 `arm64e` 切片的父类左、中、右动作分别位于 `0x1002C2744`、`0x1002C2758`、`0x1002C27F4`，子类另有修饰键和默认“保留两者”属性。 归档内容区为 399 × 79 pt，消息左侧有 32 × 32 pt 图标槽。底部的“应用于全部”在动作组左侧，动作组间距为 8 pt，三个按钮的归档外框均为 98 × 27 pt。Files 保留自身的标题和独立取消入口，使用同样的图标尺寸和底部排列。Windows 按钮使用 90 × 27 逻辑像素以容纳当前边距。默认焦点在“跳过”，回车跳过当前项，Esc 终止剩余项目。

Files 的普通文件复制先暂存文件，再发布到目标名。替换前会核对已确认目标的文件标识和修改信息。冒烟测试用临时目录验证直接复制、批量保留两者、外部修改后的二次确认、同一文件禁用替换、取消和暂存清理。测试通过 Files 窗口持有的队列驱动冲突面板。Windows 剪贴板和 Explorer 菜单的端到端互操作仍未验证。

参考 [CopyFileExW](https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-copyfileexw)、[MoveFileExW](https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-movefileexw)和 [Shell 剪贴板格式](https://learn.microsoft.com/windows/win32/shell/clipboard)。

## Windows 剪贴板剪切和目录粘贴

当前实现从同一份 Windows 剪贴板快照读取路径和动作。剪切或“移到此处”遇到单个同名普通文件时，应用内面板提供跳过、保留两者和系统选项。保留两者请求 Windows Shell 分配无冲突名称、保留扩展名并写入撤销记录。系统选项交回 Windows 的原生确认流程。确认前若剪贴板、源文件标识或目标目录标识变化，操作停止并显示应用内错误。定向回归验证了键盘跳过、剪贴板变化、原目标内容保留、源文件移除、改名后内容和剪贴板清理。系统选项中的替换、Explorer 撤销和跨卷移动未实测。[Windows 文件操作标志](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-ifileoperation-setoperationflags)

Files 的 Ctrl+X 使用 Windows Shell 的剪切命令设置系统剪贴板。Ctrl+V 对普通文件复制沿用 Files 的冲突队列，剪切及 Windows Shell 处理的目录复制使用 `IFileOperation`，并请求加入系统撤销记录。成功移动全部源项目后清除同一份剪切剪贴板；操作期间剪贴板被更换或有源项目保留时继续保留数据。[Shell 剪贴板格式](https://learn.microsoft.com/windows/win32/shell/clipboard) [文件操作标志](https://learn.microsoft.com/windows/win32/api/shobjidl_core/nf-shobjidl_core-ifileoperation-setoperationflags)

剪贴板被其他进程暂时占用时短暂重试，检测到剪贴板内容已更换则取消待处理粘贴。使用 `tests/run.ps1 -NoScreenshots -ClipboardOnly` 运行定向用例，该用例使用系统剪贴板。定向用例通过真实快捷键验证含中文、井号和字面 `%23` 的路径。测试读取剪贴板中的移动标记，确认粘贴后源文件消失且目标内容正确，并验证目录复制保留源目录。跨卷、重名时的交互、Explorer 窗口间互操作和实际撤销仍待验证。

### 合并同名目录

Apple 的手册描述了按住 Option 拖复制时的同名目录合并规则。只有内容互补才提供合并，出现同名文件的不同版本时提供停止和替换。现有 Finder 两个切片的符号与冲突面板归档还没有确定该专用提示的布局及分支实现。[Apple 的目录合并说明](https://support.apple.com/en-me/guide/mac-help/mh26885/mac)

Files 在 Ctrl+V 或背景菜单粘贴单个同名目录时检查子目录、项目类型和同名文件内容。确认后重新检查，将新增内容写入目标并保留原项目。期间新出现的同名文件不会被覆盖。涉及不同版本、重解析点或多目录粘贴时沿用 Windows Shell。应用内合并目前没有系统撤销记录，写入途中发生 I/O 错误时会报告失败并保留已成功复制的新增项目。

Release 的 `-ClipboardOnly` 定向回归验证了嵌套合并、空文件夹、Esc 停止、保留两边文件、确认期间出现不同版本时终止，以及冲突分流到原生处理的回调。Windows Release 全量冒烟也已通过，覆盖原有复制弹窗、文件夹选择器及快速预览。真实 Windows Shell 冲突窗口的点击、Finder 的专用提示布局及动效仍待验证。

### 将项目移到此处

Finder 的 `TBaseBrowserViewController` 将 `validateMoveItemsHere:` 和 `cmdMoveItemsHere:` 分为两个入口。在 arm64e 切片，两者位于 `0x10008EF4C` 和 `0x1006CFFA8`，在 arm64e.x1 切片位于 `0x10008CDC4` 和 `0x1006B14E0`。Apple 将 Option+Command+V 定义为把剪贴板中的文件从原位置移到当前目录。[Objective-C 入口](../out/finder-static/26B131/finder-objc-dyld.txt) [Apple 的 Finder 快捷键](https://support.apple.com/en-gb/102650)

Files 使用 Ctrl+Shift+V，并在“更多选项”中提供同一命令。菜单随系统剪贴板的文件格式状态启用或禁用。命令复用 `IFileOperation` 的移动路径，原生重名和权限交互继续由 Shell 处理。定向用例验证了复制后通过快捷键移动文件、通过菜单命令移动目录、内容保持完好，以及移动完成后菜单变为不可用。普通粘贴复制目录的回归同时通过。同目录移动通过 Windows Shell 项目比较识别，对已在目标目录的项目保留原文件和剪贴板。定向回归验证了同目录执行后没有副本或错误弹窗，并能使用同一份剪贴板移往另一目录。[Shell 项目比较接口](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-ishellitem-compare)

## 新建文件夹

Finder 26B131 的 arm64e 切片在 `TBaseBrowserViewController` 的 `cmdNewFolder:`（`0x1000A8CF8`）接收命令。`newFolderCompletedCallback:createdBurnableFolder:newFolderOp:`（`0x1000AAB84`）刷新节点事件并安排选择和编辑。应用处于活动状态时，回调调用 `reconfigureToRenameNodes:`，并根据对齐到网格的结果走 `startEditingNodeNowOrLater:runNewFolderAnimation:renameOp:`。列表和列视图将编辑请求转给 `startEditingWithNode:renameOp:`。图标视图在 `0x100654AC0` 中定位并滚动到项目，在动画条件满足时调用 `startFolderAnimation:assetGetter:completion:`。画廊根据 `showTitles` 走继承的编辑路径或预览区域。AppKit 的文件面板有独立入口 `FI_NewFolderController::showAsSheetOnSavePanel:completionHandler:`（`0x100393C98`），调用 `beginSheet:completionHandler:`。[arm64e 方法索引](../out/finder-static/26B131/function-map/arm64e.tsv) [调用索引](../out/finder-static/26B131/function-map/arm64e-objc-stub-calls.tsv) [Apple 的文件夹操作说明](https://support.apple.com/en-me/guide/mac-help/mh26885/mac)

Windows 浏览窗口通过「更多选项」或 Ctrl+Shift+N 创建「未命名文件夹」，重名时递增编号并保留现有项目，再在原浏览位置选中新目录并就地编辑。列视图使用发出命令时的活动列。按 Esc 时保留已创建的文件夹。图标视图使用 150 ms 的缩放入场并遵循 Windows 动画设置。这个时长和曲线是 Qt 实现参数，Finder 的动画图层与时间曲线仍待解析。文件夹选择器先弹窗收集名称，创建成功后进入新目录。

Windows x64 Release 的新建文件夹专项和同一构建的全量冒烟均通过。专项覆盖四种视图，核对深层列的真实落盘位置、现有同名文件保留、默认名称递增、就地编辑选区、确认改名、Esc 保留目录，以及图标动画是否服从系统设置。全量冒烟也运行了文件夹选择器的命名弹窗和独立进程、共享提示、预览和文件操作。制作副本用例核对剪贴板所有权、文本和格式。实体 Mac 的验证范围为静态读取。新建文件夹的统一撤销与重做尚未接入。

## 重命名时更改扩展名

Finder 的 arm64e 切片在 `TRenameOperationDelegate` 上公开 `setForceKeepExtension:`（`0x1005EA31C`）和 `validateNewName:forNode:isDisplayName:allowInteraction:`（`0x1000B0110`）。这些入口表明扩展名保留与命名验证属于重命名流程，归档尚未确定提示的完整布局和默认动作。[Objective-C 入口](../out/finder-static/26B131/finder-objc-dyld.txt)

Files 中已有扩展名的普通文件在扩展名被更改或移除时，使用共享玻璃弹窗确认。默认动作保留原扩展名，也可以使用输入的新名称或按 Esc 取消。实际重命名继续调用 Windows Shell，以保留既有撤销流程。Windows Release 全量冒烟测试覆盖了取消、键盘保留、采用新扩展名，以及改名后的文件内容。后续回归也验证了保留原名时不触发额外提示，非法字符通过应用内错误弹窗报告。在目录候选刷新期间按 Tab 时，补全会等到候选列表可用。

### 单项就地重命名

Finder 26B131 的 arm64e 切片在 `cmdRename:`（`0x1006D6AE0`）区分单项和多项。单项进入 `startEditingWithNode:runNewFolderAnimation:renameOp:`，多项进入 `showWithSelection:browserViewController:`。`TShrinkToFitController`（`0x1000ABA78`）在启动编辑前设置名称的屏幕范围、基线、字体、对齐方式及初始选区。`TShrinkToFitTextView`（`0x1000AC4D0`）把输入窗口附到浏览窗口并激活。列视图入口（`0x10053D2D0`）先定位项目对应的列，画廊入口（`0x1005C9114`）可转到预览面板编辑名称。[arm64e 调用索引](../out/finder-static/26B131/function-map/arm64e-objc-stub-calls.tsv)

Files 从 F2、浏览器菜单或右键菜单打开单个可见项目的名称编辑框。图标、列表和列视图使用文件名标签的位置，画廊使用预览标题。文件选中扩展名前的名称，目录选中整名。回车沿用既有 Windows Shell 操作和扩展名确认。当前 Qt 实现遇到视图切换、选区变化、滚动或失焦时结束编辑，无法定位名称标签时使用原有命名弹窗。浏览窗口创建文件夹后也复用该编辑框。文件夹选择器和分组维持各自的命名步骤。Finder 输入窗口的逐帧变化及失焦提交规则仍待对照。

Windows x64 Release 全量冒烟已通过。就地重命名用例覆盖四种视图的入口、输入框与原标签的范围及焦点、文件名主体与带点目录名的选区、切换视图和 Esc 取消、列视图提交后保留文件内容，以及从画廊进入扩展名确认后取消。全量运行也覆盖文件夹与提示 CLI、分组、批量重命名、WAV、H.264 和 PDF 预览。

### 函数起点与反汇编索引

离线运行以下命令，把 dyld 起点、Objective-C 方法和反汇编的行号按切片及地址关联。生成物包含 [覆盖统计](../out/finder-static/26B131/function-map/coverage.json)、[arm64e 索引](../out/finder-static/26B131/function-map/arm64e.tsv)和 [arm64e.x1 索引](../out/finder-static/26B131/function-map/arm64e.x1.tsv)。

```powershell
python ./scripts/index-finder-functions.py ./out/finder-static/26B131 --output ./out/finder-static/26B131/function-map
```

| 切片 | dyld 函数起点 | 在反汇编定位的起点 | 有 Objective-C 方法名的起点 | 反汇编指令行 |
| --- | ---: | ---: | ---: | ---: |
| arm64e | 49,476 | 49,476 | 14,672 | 2,126,866 |
| arm64e.x1 | 49,476 | 49,476 | 14,672 | 2,085,810 |

两个切片各有 34,804 个起点未关联 Objective-C 方法名，其中可包含 C++、Swift 或编译器生成的代码。索引验证的是输入报告之间的地址覆盖。函数语义、控制流、间接调用与共享缓存框架仍须通过独立证据分析。

### 直接与间接调用指令

在函数索引命令末尾附加 `--calls`，生成两个切片的逐条调用指令索引。[arm64e 调用索引](../out/finder-static/26B131/function-map/arm64e-calls.tsv) [arm64e.x1 调用索引](../out/finder-static/26B131/function-map/arm64e.x1-calls.tsv)

每个切片均有 354,907 条 `bl` 或寄存器间接调用指令。每个切片中，121,046 条指向已索引函数起点，175,648 条指向 otool 标注的符号桩，48,416 条指向 Mach-O 的 `__objc_stubs`，2,048 条具有 otool 的 Objective-C 派发注释，7,749 条通过寄存器调用。独立扫描原始反汇编核对了 709,814 条总数，并对照两个切片的函数地址和 Objective-C 桩区间验证索引。

索引中的前序函数起点用于查找上下文。它没有推断函数实际边界或可达性，也没有解出 Objective-C 消息接收者、寄存器目标或不写入链接寄存器的尾调用。

### Objective-C 消息选择器

在函数索引命令中加入 `--objc-selectors`，生成每个切片的引用表和派发表。引用表按 Mach-O 中 `__objc_selrefs` 的起点和 8 字节槽位重建地址，并检查指针是否落在 `__objc_methname`。派发表追踪直接分支到 Objective-C 运行时之前写入 `x1` 的选择器值，保留引用行号及构造该值的反汇编行号。遇到函数起点、分支目标或寄存器值无法确认时停止传播。[Apple 的选择器引用打印实现](https://github.com/apple-oss-distributions/cctools/blob/main/otool/print_objc2_64bit.c#L1831) [Arm 的 PC 相对寻址定义](https://support.arm.com/documentation/dui0801/l/A64-General-Instructions/ADRP--A64-?lang=en)

| 切片 | 选择器引用 | 已解析的直接消息调用 | 未解析的直接消息调用 |
| --- | ---: | ---: | ---: |
| arm64e | 11,166 | 2,035 | 13 |
| arm64e.x1 | 11,166 | 2,035 | 13 |

两个切片的引用名称序列和直接派发结果一致。独立验证从原始反汇编打印的页地址及加载偏移重新计算了全部 4,070 个已解析调用的槽位，并复查了原始引用列表。每个切片内，未解析的调用包含 11 个 `objc_msgSendSuper2` 和 2 个 `objc_msgSend`。选择器桩的补充采集和解析见下节。选择器名称仍不足以确定运行时接收者及实际方法实现。[arm64e 派发表](../out/finder-static/26B131/function-map/arm64e-objc-dispatch.tsv) [arm64e.x1 派发表](../out/finder-static/26B131/function-map/arm64e.x1-objc-dispatch.tsv)

此分析确认列表和列视图把 `cmdNewFolderCommon:createBurnFolder:createAtMouseLoc:` 发送给父类。arm64e 中的调用点分别为 `0x1000A8D94` 和 `0x10053CF2C`。复制冲突控制器也分别在 `0x1002C2E18` 和 `0x1002C2F90` 把 `setTask:` 和 `leftButtonPressed:` 发送给父类。两处对应的 arm64e.x1 调用均匹配。[选择器引用表](../out/finder-static/26B131/function-map/arm64e-selector-references.tsv)

### Objective-C 选择器桩解析

通过实体 Mac 的普通用户 CLI 获取 `__TEXT,__objc_stubs` 的原始指令和 `libobjc/_objc_msgSend` 的认证绑定槽。Finder 可执行文件的 SHA-256 与原始反汇编报告一致。采集只读取系统文件，LLDB 仅载入文件并反汇编指定地址。[桩和绑定报告](../out/finder-static/26B131/finder-objc-stubs.txt) · [LLDB 抽查](../out/finder-static/26B131/finder-objc-stubs-lldb-probe.txt)

```powershell
python ./scripts/collect-finder.py --lanuse-url http://192.168.0.180:8765 --objc-stubs-only -o ./out/finder-static/26B131/finder-objc-stubs.txt
python ./scripts/index-finder-functions.py ./out/finder-static/26B131 --output ./out/finder-static/26B131/function-map --objc-stubs
```

索引核对了每个 32 字节认证桩的指令格式，将 `ADRP/LDR` 求出的选择器槽与 `__objc_selrefs` 对应，并核对 `BRAA` 的目标槽确实绑定至 `libobjc/_objc_msgSend`。两个切片各解析 9,026 个桩，其中 8,767 个由 `__text` 中已索引的直接调用引用。每个切片的 48,416 条直接调用均解析到选择器，两个切片的选择器顺序和调用频次一致。[Apple ld64 的桩指令布局](https://github.com/apple-oss-distributions/ld64/blob/main/src/ld/passes/objc_stubs.cpp#L1673) · [arm64e 调用表](../out/finder-static/26B131/function-map/arm64e-objc-stub-calls.tsv) · [arm64e.x1 调用表](../out/finder-static/26B131/function-map/arm64e.x1-objc-stub-calls.tsv)

验证逐条对应原始调用表的地址、行号及命令，另用 LLDB 核对了 `commandTarget:`、`handleDuplicateCommand:exactly:` 和 `writeObjects:` 的桩指令。解析器拒绝可执行文件哈希不符、认证分支被更改、目标槽缺少绑定和地址不连续的报告。本阶段覆盖选择器识别。运行时接收者、间接调用和全部方法语义仍待分析。


## 2026-12-03 Windows Release 回归

使用 Qt 6.11.1 和 Visual Studio 2022 构建 Files Release x64。运行 `tests/run.ps1 -NoScreenshots`，并用 `MACDOWS_TEST_PREVIEW_VIDEO` 指向本地 H.264 测试夹具。测试进程退出码为 0，未报告 QML 运行时警告。

- 四种浏览视图、路径补全、列宽调整及列内和侧栏预览通过。
- 快速预览通过选中图标过渡坐标、关闭动画、焦点恢复、离屏回退和关闭动画设置用例。图像、文本、WAV、H.264、普通 PDF 页像素及加密 PDF 的解锁和重试通过。
- 普通文件复制冲突、应用内错误提示、玻璃像素及提示窗和文件夹选择器的真实 EXE 测试通过。补跑的软件渲染定向用例覆盖独立提示的实色回退。注册表测试在临时分支验证了默认目录关联的恢复和部分失败回滚。
- 待覆盖项包括原生剪切冲突、交互式 Shell 预览处理程序，以及第三方对话框的调用方集成。实体 Mac 证据仅来自普通用户 CLI 的静态采集。原版折射与实时动效尚无运行对照。

## 2026-12-04 Windows Release 回归

完整冒烟测试退出码为 0，包含 H.264、WAV、普通和加密 PDF。Windows Shell 在工作线程为包含中文、井号与字面百分号的路径返回 JFIF 缩略图。用例通过真实快捷键在快速预览和画廊打开同一夹具，验证快速预览的实际像素、画廊的显示状态、无缩略图文件的图标回退，以及关闭预览或离开画廊时清除缩略图来源。列内和侧栏复用同一预览组件，本轮未分别对 Shell 缩略图取样。缩略图是静态图像，交互式 Windows Shell 预览处理程序仍未接入。

普通文件复制冲突回归验证了图标和消息的相对位置、默认聚焦“跳过”、回车保留已有目标内容并继续处理下一项，以及 Esc 取消。批量保留两者、替换前再次确认已变化的文件和临时目录清理也通过。单文件剪切冲突的应用内处理见上文。

### 批量普通文件移动

移动前列出冲突，可逐项选择，也可将动作应用于剩余冲突。所有冲突决定完毕前不写盘。实测覆盖头一项跳过后取消整批、混合处理跳过与保留两者、无冲突项目正常移动，以及批量保留两者遇到二次重名。内容校验确认原目标完整，成功移动的文件出现在目标且内容一致。部分移动保留原剪切剪贴板，全部完成后清除仍匹配的剪贴板快照。

Files 按所需的 Shell 标志将请求分为常规移动和碰撞改名两组，两组各自请求写入系统撤销记录。混合移动可能产生两条撤销记录。每组提交前检查剪贴板，第二组还重新检查源文件及目标文件夹身份。Explorer 撤销、系统选项内的替换确认、混合包含目录的批量冲突和跨卷移动未覆盖。

### 文件夹选择器玻璃

Windows 文件夹选择器复用独立提示的桌面捕获和折射着色器。为了减少大面板的采样开销，捕获尺寸按设备像素的 0.5 倍计算。工具栏、侧栏和底部操作区共享材质，文件浏览区保持不透明。重建背景时跳过选择器自己的纯阴影辅助窗口。由置顶窗口打开的对话框继承置顶层级，呈现在调用窗口上方。

定向像素测试在 150% 缩放下，使用红蓝调用窗口验证顶部和底部操作区的实际透色与浏览区实色。测试用局部偏好覆盖打开透明效果，无需更改 Windows 系统设置。关闭透明效果与 Qt 软件渲染均通过实色回退。侧栏使用同一玻璃源，本轮未单独做侧栏像素断言。AppKit 面板的具体折射参数和运行时材质仍待对照。

### WindowChanger 前端共享提示

WindowChanger 在构建时复用 Files 的 `OperationAlert.qml`、`FilesDialog.qml`、图标和玻璃着色器。规则保存未获确认或后台控制器连接中断时，前端在自己的窗口内显示该提示，采样当前页面作为背景，并读取 Windows 动画设置。构建时缺少共享组件的独立版本通过状态区报告这些错误。控制器本身无需加载 Qt 或启动 Files 进程来展示前端提示。

Release 的 `qt_frontend_lifecycle` 和 `qt_frontend_desktop_startup` 均通过。生命周期测试在隔离控制器上故意使用未链接的发送窗口提交规则，验证了拒绝、共享提示的消息和模态状态、背景绑定、着色器资源以及关闭流程。自检记录为 19 项检查、0 项失败。部署预检确认 Qt Quick Effects 插件进入打包清单，本轮未生成完整发布包。这项测试覆盖前端运行期间的提示。第三方和安全桌面提示接管仍待处理。

### WindowChanger 前端启动失败提示

控制器在前端无法创建进程或前端未连接即退出时，优先使用部署目录内的 `Files\macdowsOS Files.exe --show-alert`。它把自己的 HWND 作为所有者，等待过程中仍处理窗口消息，重复打开不会叠加提示。辅助进程复用前端的 PID 排除，关闭提示后恢复控制器输入。Files 不存在、无法启动或异常退出时回退到原生错误提示。Windows 子进程继承控制器的安全上下文，因此辅助程序路径固定在部署目录内。[Win32 进程创建语义](https://learn.microsoft.com/en-us/windows/win32/api/processthreadsapi/nf-processthreadsapi-createprocessw)

Windows x64 Release 在隔离桌面和临时部署目录验证四种情况。前端缺失与提前退出均令真实 Files 进程显示提示。Files 缺失与提前退出均令控制器显示原生提示。验证还覆盖所有者句柄、重复打开、关闭后恢复输入和控制器正常退出。测试控制器为 asInvoker 构建。提升权限的实际发布包和 Windows 加载器自身的错误界面未在这组用例验证。

### 独立提示的第三个动作

AppKit 的普通提示归档在窗口底部定义三个 240 × 40 pt 的纵向槽。Files 的独立提示现在支持三个纵向动作，采用 240 × 40 逻辑像素。可选的第三动作放在主动作和取消之间。CLI 通过 `--alert-alternate` 显示并返回退出码 3，Qt 适配器返回 `AlertStatus::Alternate`。原有的确认、取消和失败返回值保持兼容，带取消按钮时仍以取消作为安全默认动作。

Windows Release 全量回归核对了按钮尺寸、排列和默认焦点，通过真实子进程发送 Tab、回车选择第三动作并验证所有者输入恢复，也验证了拒绝空白动作文案。各调用场景的默认快捷键仍待继续对照。

WindowChanger 的构建规则也修复了 Visual Studio 中带空格的着色器依赖路径。重新构建和前端生命周期回归通过，随后无源文件变更的增量构建未重编着色器。

### 提示的帮助与抑制控件

`NSAlertPanel.nib` 的 `_helpButton` 归档为 21 × 23 pt，距右边缘 15 pt、距顶部 19 pt。 `_suppressionButton` 为 218 × 18 pt，位于说明和动作区域之间。AppKit 允许应用通过帮助委托或帮助锚点显示说明，抑制偏好由调用方按复选状态保存。[AppKit 警告归档对象与连接](../out/finder-static/26B131/appkit-alerts/alert-layouts.json) [Apple 帮助按钮](https://developer.apple.com/documentation/appkit/nsalert/showshelp) [Apple 抑制复选框](https://developer.apple.com/documentation/appkit/nsalert/showssuppressionbutton)

Files 的共享警告组件使用归档控件尺寸，长复选文案可换行。可选的帮助按钮打开带玻璃材质的说明面板，关闭说明后恢复原警告的默认焦点和已选状态。F1 是 Windows 版的快捷入口。CLI 的 `--alert-suppression` 为原退出码增加一行 `suppressionChecked` JSON，Qt 适配器将复选状态和动作一并返回。提示是否被记住由各调用方控制。

Files 的 Windows x64 Release 全量冒烟通过。提示专项用鼠标和 F1 打开帮助，用 Esc 回到原提示，检查帮助文本和控件尺寸，以及关闭帮助后默认按键焦点和复选状态恢复。真实 Files 子进程通过 Tab 和空格勾选后返回 `suppressionChecked=true`，并恢复所有者输入。WindowChanger 重新捆绑相同 SHA-256 的共享组件，前端生命周期和桌面启动测试均通过。新控件的运行时材质与 AppKit 帮助管理器的呈现尚未逐项对照。

### 浏览视图多选与批量剪贴板

Finder 的 arm64e 元数据包含 `TBrowserViewController::allowsMultipleSelection`（`0x1005087BC`）、`TColumnViewController::selectAll:`（`0x10053A1A4`）及 `TListViewController::selectAll:`（`0x100113230`）。这些是选择能力的静态入口。Windows 浏览视图用 Ctrl+单击切换项目、Shift+单击或 Shift+方向键选择连续范围、Ctrl+A 全选。列视图只在活动列内选择。文件夹选择器默认单选，可由调用方启用多选。[Finder Objective-C 元数据](../out/finder-static/26B131/finder-objc-dyld.txt)

剪贴板专项使用列表鼠标选择、Shift+方向键、四种视图的 Ctrl+A 和真实 Ctrl+C／Ctrl+X，核对多文件路径，再以同一剪切数据验证批量取消、混合移动和全部保留两者。快速预览和简介使用当前焦点项目。多项目打开、菜单和删除见下文。

### 多选上下文菜单

Finder arm64e 的 `TContextMenu::configureFromMenuNeedsUpdate:clickedView:container:rightMouseEvent:selectedNodes:`（`0x100420280`）和 `TBaseBrowserViewController::selectContextMenuTargetNodesForCommand:`（`0x1006BB6AC`）明确带有多项目上下文。Windows 版右键已选项目时保留当前选择，右键未选项目时改为单选。Windows 版将同一个 Shell 父目录下的全部子项 PIDL 交给 `IShellFolder::GetUIObjectOf`。排序、标签、图标与可用状态仍由 Windows Shell 提供，多选时不会展示应用的单项目简介入口。标准复制和批量剪切经 Files 的文件剪贴板发布，菜单关闭后再提交。其他命令仍转发给同一个 Shell 菜单对象。[Finder 方法索引](../out/finder-static/26B131/finder-objc-dyld.txt) [Microsoft GetUIObjectOf](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-ishellfolder-getuiobjectof)

剪贴板专项通过真实鼠标在列表右键已选和未选项目，分别选中 Shell 产生的复制命令，校验系统剪贴板得到整个选择和单个条目。多选删除后来接入下文的废纸篓流程。第三方菜单命令的实际执行仍未验证。

### 批量移到废纸篓和立即删除

Finder 的 arm64e 列视图和基础浏览控制器分别在 `0x10053AF84` 和 `0x1006D1A08` 实现 `handleMoveToTrashCommand:immediately:`。中文资源 `MT18_V2` 为多项目立即删除提供计数文案。Windows 端从 Delete、Ctrl+Delete、Shift+Delete 和应用菜单接收整个多选集合，普通 Shell 菜单的删除也进入同一回收流程。只读项目或立即删除需要一次整批确认。确认后先复核全部文件标识，再逐项操作并检查身份。处理过程中若遇到文件占用等错误，会列出失败条目，已完成的操作可能保留。[Finder 方法索引](../out/finder-static/26B131/finder-objc-dyld.txt) [中文资源](../out/finder-static/26B131/permanent-delete-localization.txt)

测试限定在临时目录。专项验证了普通文件与只读文件一起选中时取消、实际进入 Windows 回收站并恢复后内容一致、确认期间替换一个文件时整批中止，以及重新确认后立即删除选中项。

### 废纸篓面板多选

放回和立即删除以回收站项目 ID 接受多选，在后台 STA 中逐项调用 Windows Shell。放回前检查各自的原路径。若部分操作失败，面板按原位置列出失败项目，刷新后仍选中失败项。立即删除的确认中显示项目数量。Release 全量冒烟使用两个原目录不同的同名文件验证混合成功与冲突、原文件内容保留、重试、取消删除以及确认后从实际回收站移除。清倒整个回收站仍只验证确认和取消。

### 多选打开

Finder arm64e 的 `TBaseBrowserViewController::openSelection`（`0x1000639C4`）读取当前事件的修饰键。其 `openSelectionWithModifiers:allowTabs:`（`0x100063A0C`）和 `openSelectedNodes:modifiers:allowTabs:`（`0x1006BA598`）包含所选节点集合及标签页参数。Apple 将 Command+O 文档化为打开所选项目，并提供独立的文件夹标签页偏好。静态证据可定位调用链，混合选择的确切焦点顺序仍待运行时对照。[Finder 方法索引](../out/finder-static/26B131/function-map/arm64e.tsv) [Apple 键盘快捷键](https://support.apple.com/en-lb/102650) [Apple 文件夹打开偏好](https://support.apple.com/en-my/guide/mac-help/mchlp1032/27/mac/27)

Files 在四种视图通过 Enter、Ctrl+O 或菜单打开所选项目。多选文件夹在原窗口分别开标签，激活第一张新标签，来源标签保留。多选文档将各自的本地文件 URL 提交给 Windows 默认关联应用，请求失败时列出对应路径。双击和快速预览打开焦点项目。

Release 全量冒烟用真实按键覆盖图标、列表、列和画廊里的 Ctrl+A、Enter、小键盘 Enter 和 Ctrl+O。测试验证两个文件夹分别打开、第一张新标签获得焦点、关闭后回到原标签，并通过 Qt URL 处理器检查两个文档的路径。实际第三方默认应用启动与菜单点击未在这一案例中验证。

### 制作副本

Finder arm64e 的普通制作副本入口是 `TBaseBrowserViewController::cmdDuplicate:`（`0x1000E5DE8`）。`TBrowserContainerController::canDuplicateItems`（`0x1006AB068`）提供命令可用性检查。普通入口和 `cmdDuplicateExactly:`（`0x1006CFF3C`）都取得 `commandTarget:`，再调用 `handleDuplicateCommand:exactly:`，在 `w3` 中分别传入 0 和 1。共同实现还会调用 `addOffsetSpatialDataFromNodes:toPropertyList:`。[Finder 方法索引](../out/finder-static/26B131/function-map/arm64e.tsv) · [Apple 键盘快捷键](https://support.apple.com/en-lb/102650)

Files 通过 Ctrl+D、选中项目的右键菜单和「更多选项」提交选中项目。普通文件先暂存再写入未占用的副本名，保留最后一段扩展名。目录和重解析点通过后台 STA 上的 Windows Shell 文件操作处理，同名时请求 Shell 改名，失败条目进入复制详情。Windows 版使用「副本」「副本 2」等后缀。目录名含点号时按完整名称处理。[Microsoft 文件操作标志](https://learn.microsoft.com/en-us/windows/win32/api/shobjidl_core/nf-shobjidl_core-ifileoperation-setoperationflags)

Windows x64 Release 全量冒烟验证了 Ctrl+D 的已有同名文件、多段扩展名、右键混合多选、中文及 URL 特殊字符、带点号的目录、子目录内内容和空目录。测试检查了原件、既有副本和剪贴板。重解析点、并发目录冲突、Windows Shell 撤销和 Finder 的 `cmdDuplicateExactly:` 权限语义待验证。

### 复制为路径名

Finder arm64e 的 `validateCopyAsPathname:`（`0x1006CE6A4`）和 `cmdCopyAsPathname:`（`0x1006CE8C4`）分别是可用性检查和命令入口。桩索引确认命令取得 `NSPasteboard` 的 `generalPasteboard`，调用 `clearContents` 后，通过 `writeObjects:` 提交路径数据。对象构建辅助函数在 `boolForRegID:` 检查后选择两条路径，其中一条将结果包装为单元素 `NSArray`。多项目的实际粘贴格式仍待核对。Apple 的 Terminal 指南记录了按住 Option 后从 Finder 右键菜单选择该命令的入口。[Finder 方法索引](../out/finder-static/26B131/function-map/arm64e.tsv) · [Apple 路径名说明](https://support.apple.com/en-sa/guide/terminal/apd3cf6fe02-3ec8-48f1-951f-866e52955fc8/mac)

Files 从 Ctrl+Alt+C、右键菜单和「更多选项」复制 Windows 本机绝对路径。多选时按选择顺序逐行写入纯文本。普通 Ctrl+C 继续发布可粘贴的文件项。

Windows x64 Release 剪贴板专项通过。测试以快捷键和右键菜单复制两个含中文、井号和百分号的本机路径，检查逐行纯文本，再用 Ctrl+C 验证文件剪贴板格式。菜单关闭后才提交 `CF_UNICODETEXT`，剪贴板短时被占用时重试，跨重试发现剪贴板序号变化时取消本次写入。

### 用所选项目新建文件夹

Finder arm64e 的 `handleValidateGroupAsFolder:`（`0x10008B940`）调用 `canGroupNodesAsFolder:minimumItemCount:maxNodesToCheck:`。`handleCmdGroupAsFolder:`（`0x1000DBED4`）先取得命令目标，列表在 `groupAsFolderCompleted:withFolder:status:completionBlock:`（`0x10055B590`）开始处理分组呈现。中文资源 `GF2_V1`、`GF2_V2` 给出单选和多选菜单文字，`GF9` 提供默认文件夹名。[Finder 桩调用索引](../out/finder-static/26B131/function-map/arm64e-objc-stub-calls.tsv) · [中文资源](../out/finder-static/26B131/group-folder-localization.txt) · [Apple 的文件夹操作说明](https://support.apple.com/en-euro/guide/mac-help/mh26885/mac)

Windows 版使用 Ctrl+Alt+N、右键菜单或「更多选项」。后台先打开同一目录中全体选中项的移动句柄，再创建未占用的文件夹。文件和目录按句柄移入新目录，现有路径受到防覆盖保护。失败时尝试把已移动项目放回原目录，放回冲突时报告项目所在的新目录。本机探针显示 `FileRenameInfo` 的相对目录参数返回错误 87，完整目标路径可用，因此实现使用完整路径。成功后显示共用玻璃重命名窗，Esc 保留默认文件夹名。[Microsoft 文件重命名结构](https://learn.microsoft.com/en-us/windows/win32/api/winbase/ns-winbase-file_rename_info)

Windows x64 Release 全量冒烟通过。测试覆盖混合多选、同名保留、手动重命名、从右键菜单分组单个项目、Esc 保留新目录、剪贴板序号保持，以及存在禁止删除共享的文件句柄时整批保持原状。另用临时目录的继承 ACL 拒绝移入子目录，验证先移入的文件成功放回，创建的空目录被清理。网络共享、重解析点和回退期间发生新的同名写入仍未单独验证。

#### 列表分组动画

Finder arm64e 的 `groupingAnimationDuration`（`0x1000DEEA8`）将 0.75 秒和倍率 4 传给 `0x100028790`。条件函数 `0x1000287D0` 先读布尔注册项 `0x1c`，关闭时直接返回。开启时，`NSEvent.modifierFlags` 经掩码 `0x1e0000` 后等于 `0x20000`，即 Shift 而无 Control、Option 或 Command，就启用倍率。其他按键状态下再读取布尔注册项 `0x1d`。结合 `0x100006C70` 至 `0x100006CC8` 的注册表初始化和实机 CFString，`0x1c` 对应 `FXEnableSlowAnimation`，默认真。`0x1d` 使用空键路径，默认假。后续相邻项 `0x1e` 才对应 `DisableAllAnimations`。普通用户 CLI 在 26B131 核对了字符串和空键路径的零长度 CFString。

通过 LANUSE 以普通用户读取实机 Finder 的 arm64e Mach-O 数据。复核通用二进制 SHA-256 为 `e7449ccdb76778275fefba432a893f7cfd3257b13ce723d2f3a987a84e7ba85a`。从 CFString 解析到 `0x100B750A0` 为 `opacity`、`0x100B750E0` 为 `position`、`0x100B7C300` 和 `0x100B7C340` 为 `transform.scale.x` 和 `transform.scale.y`。`0x1008D1128` 的双精度值为 150，`0x100B85450` 的浮点载荷为 0.1，透明度使用数值 0 和 1。

`animateGroupingList`（`0x1000E4308`）设置事务的缓入缓出曲线。选中项从原位置向右移动 150 点，用时总时长的一半。第二段把位置线性插值到新文件夹，缩放值从 1 变到 0.1，并在该项第二段的后半程淡出。对于分组项数 n，第二段的错峰系数为 `min(n−1, 4) / 20`，每项的第二段时长为总时长乘 `0.5 − 错峰系数`，第 i 项在半程后延迟 `总时长 × 错峰系数 × i / n`。新文件夹在全局后半程淡入。分组方法在 `0x1000E4454` 遍历 `nonGroupingNodes`，以两个行框的坐标差设置 `position`，坐标相同则跳过该行。起点是当前媒体时间，时长是总时长的一半（`0x1000E4588`、`0x1000E4594`）。撤销在 `0x1000E5468` 使用相同节点集合，以相反的行框差计算位置，同样从全局起点播放半程（`0x1000E55A0`、`0x1000E55AC`）。这两段继承事务的缓入缓出曲线。[Finder 反汇编](../out/finder-static/26B131/finder.txt) · [Finder 桩调用索引](../out/finder-static/26B131/function-map/arm64e-objc-stub-calls.tsv)

Windows Files 捕获可见的选中图标并使用目标文件夹图标定位。列表采用 750 ms、按可见快照从上到下错峰、按 Qt 逻辑像素应用 150 的位移，并按上述分段设置位置、缩放和透明度。图标、列和画廊采用现有缓入缓出归拢。找不到可见起点或目标、或 Windows 关闭动画效果时直接重命名。Windows 列表按项目路径匹配分组前后已创建的未选中行委托，对实际行在前 375 ms 应用缓入缓出位移。撤销使用同样的时序把行移回原位置，行在后半程保持到达位置。窗口外未创建的行直接由模型放在最终位置。Windows 版在各视图动画启动时读取修饰键。只按住 Shift 时将时长从 750 ms 调整为 3 秒。`animation/slowWithShift` 默认开启，关闭 Windows 动画效果时直接跳过动画。Windows 采用注册项的默认分支行为。Finder 的列表动画图层包含哪些行元素，以及全部视图的运行时效果，仍待核对。

Windows x64 Release 全量冒烟通过，包含实际文件操作、真实文件夹选择器和提示窗子进程、玻璃回退、音视频和 PDF 预览。分组用例在四种视图与深层列视图中检查动画和重命名时序，在列表的两个阶段分别检查位置、缩放和透明度，并验证关闭动画、重名保护和失败回滚。测试使用带中文、井号和百分号的路径，修复了 Qt 模型与文件操作返回值仅盘符大小写不同导致的目标匹配失败。实体 Mac 验证限于静态 CLI 读取。

Finder 还提供独立的分组撤销。列表方法 `groupAsFolderUndoCompleted:forGroupFolder:nodes:status:completionBlock:`（`0x10055C058`）创建子窗口和动画图层，并刷新节点事件。后续闭包 `0x10056E0B0` 通过 `selectRowIndexes:byExtendingSelection:` 更新选中行，为节点设置展开后的行框，然后调用 `animateUngroupingList`（`0x1000E5314`）。该动画重用时长方法。第一段从文件夹位置错峰向各项目原行右侧 150 点的位置线性移动，缩放从 0.1 到 1，图层在该项目第一段的前半程淡入。第二段统一从全局半程开始，以缓入缓出曲线把图层水平移回原行位置。分组文件夹图层在全局前半程淡出。

Windows 的分组撤销历史在同一 Files 进程的窗口间共享，并按目录保留每次成功分组。可以在任何打开原目录的 Files 窗口中按新到旧连续撤销。「更多选项」的「撤销上次分组」和浏览区的 Ctrl+Alt+Z 在原目录可用，跟踪通过 Files 执行的分组文件夹改名。撤销在后台用同一批次的文件标识核对原目录、分组目录和每个项目，预检原位置的占用，再按句柄移动。中途失败尝试回滚，发生回滚冲突时列出已回到原位置的项目。分组目录为空时才由系统删除，新加入的无关内容保留。关闭发起分组的窗口后，历史仍保留至 Files 进程退出。Windows 的 Ctrl+Z 仍留给通用编辑撤销。共享历史按路径识别目录，指向同一目录的不同路径别名和进程重启后的持久化未接入。

撤销成功后，Windows 浏览器等待目录模型呈现还原项目，再选中当前视图可显示的条目。列表展开使用 750 ms、按可见行错峰、150 个 Qt 逻辑像素位移，以及上述位置、缩放和透明度时序。图标、列和画廊使用现有归拢轨迹的逆向形式。若原文件夹留有其他内容，则保留其图标。关闭动画或缺少可见图标时，仍会选中当前模型中的还原项目。撤销期间切换目录或视图时，磁盘操作继续完成。若完成时已离开原视图，则不在新视图中应用原选择。

Windows x64 Release 分组撤销专项验证了混合选择和改名后的恢复、重名保护、同路径替换的文件与目录、新增文件保留、ACL 拒绝第二项移动后的回滚，以及解除 ACL 后重试。该专项从快捷键和应用菜单触发撤销，检查真实文件内容和原位置。补充用例验证四种视图及深层列视图的展开和重新选中，分别检查列表两个阶段的图标位置、缩放、透明度，以及动画结束后的真实图标显示。关闭动画时也验证了重新选中。该扩展通过同一 Windows x64 Release 构建的全量冒烟，覆盖浏览、音视频及 PDF 预览、文件操作、提示窗玻璃和真实的文件夹选择及提示子进程。提示窗仍在出现时聚焦默认动作，并在打开完成时补回被前一个弹窗恢复流程移走的焦点。帮助与抑制选项专项验证了早期键盘输入、取消默认动作、备用动作和调用窗口焦点恢复。网络共享及外部改名后的文件夹重新定位尚未验证。


未选中行动画与四倍时长分支通过 Windows x64 Release 分组专项和同一构建的全量冒烟。专项比较分组和撤销时同一未选中行的起点、中间位置和半程后的落点。慢速用例分别测试修饰键规则和注入 3 秒时长后的实际轨迹。实体 Mac 验证限于静态读取，Windows 实体键盘长按 Shift 没有单独验证。

跨窗口专项创建两个窗口，分组两次后关闭发起窗口，再从另一窗口按顺序撤销。用例核对较早记录改名后的定位、过期历史版本被拒绝、每次恢复的原始内容及当前窗口的选中项。Windows x64 Release 分组专项和全量冒烟均通过。

### 批量重新命名

在实体 Mac 26B131 上通过普通用户 CLI 读取 `BulkRenameWindow.nib`、简体中文字符串和 arm64e 指令。解码后的 NIB 为 32,061 字节，SHA-256 为 `a331eeb0685181273316fd40a53b47691df613f137f5ca1d7d41eab72a715a81`。NIB 的本地化字段确认了查找、替换、名称前后位置、索引、计数、日期、自定义格式、起始数字、示例、确认和取消等控件。[实机资源采集](../out/finder-static/26B131/bulk-rename/collector.txt)

使用 nibarchive 离线解析出 730 个对象。窗口模板内容为 489 × 174 pt。顶部和底部子视图分别高 25 和 40 pt，添加、替换、格式化表单的初始高度分别为 38、67 和 96 pt。替换表单的查找及替换字段各宽 155 pt，在同一行。添加表单的模式、输入框和位置下拉框同排。格式化表单使用两列字段，前一行放名称格式和位置，后一行放自定义格式及起始编号。示例在底栏左侧，取消和确认各为 73 × 24 pt。Files 采用这些子视图的尺寸、相对位置及随模式变化的高度。玻璃、控件绘制及进入和退出动效沿用 Windows Files 的共用弹窗组件。[NIB 完整对象表](../out/finder-static/26B131/bulk-rename/layout.json)

`TBulkRenameController` 的 `exampleName`（`0x1002F001C`）从格式化的列表中取第一项的最后一个路径分量，提交入口为 `rename:`（`0x1002F064C`）。替换格式器在 `0x1005E8134` 传入比较选项 1，然后调用 `stringByReplacingOccurrencesOfString:withString:options:range:`。添加和格式化分支按控件标签决定位置。计数分支在 `0x1005E68C0` 传入 5，经 `0x1005E66E4` 设置 `minimumIntegerDigits`。日期分支获取当前时间，交给 `TDateFormatter.fileNameDateTime:`，使用 `DATE_FORMATTER1`。实体机简体中文版字符串为 `yyyy-MM-dd ah.mm.ss`，英文版为 `yyyy-MM-dd 'at' h.mm.ss a`。控制器另检查已用的目标路径，对冲突候选采用递增编号或生成新名称。[Finder 指令](../out/finder-static/26B131/finder.txt) · [日期常量及本地化](../out/finder-static/26B131/bulk-rename/formatter-constants.txt) · [Apple Finder 用户指南](https://support.apple.com/en-gb/guide/mac-help/mchlp1144/27/mac/27)

普通 Finder 窗口通过 `beginSheet:completionHandler:`（`0x1002EFA58`）显示重命名表单。桌面浏览器分支先调用 `center` 再调用 `makeKeyAndOrderFront:`。`awakeFromNib` 读取保存的格式器（`0x1002EF6C8`），并选定首个文本框作为第一响应者。`formatterChangedFrom:to:` 换入新表单后聚焦新表单的文本框（`0x1002F0C04`、`0x1002F0C18`），然后写入格式器选择（`0x1002F0C3C`）。Windows 表单在浏览窗口内水平居中，附着于工具栏下沿，从用户首选项恢复替换、添加或格式模式，打开或切换时聚焦查找、添加文本或自定义名称字段。Windows 使用工具栏位置和共用玻璃弹窗的动效，AppKit 的运行时附着坐标及开合动效仍待对照。[arm64e 选择器调用索引](../out/finder-static/26B131/function-map/arm64e-objc-stub-calls.tsv)

Files 从 F2、右键和「更多选项」打开共用玻璃弹窗，按当前视图行序生成示例。替换作用于整个名称，添加和格式化保留文件扩展名，目录名中的点作为普通字符处理。日期预览固定使用打开时的本地时间及简体中文时间格式，对批次内重复的日期名称追加数字。提交会校验同一目录及项目身份，拒绝 Windows 保留名称和已被外部项目占用的目标名称。Windows 使用无覆盖的文件句柄重命名，先移到临时名称再提交目标名，以支持连锁和只改变大小写的操作。提交失败后尝试恢复原名。如恢复失败，弹窗列出项目的当前位置。

Windows x64 Release 的批量重命名专项与全量冒烟均通过。用例从 F2 和实际右键菜单进入，验证了 Esc 取消、表单在工具栏下沿附着、三种模式的控件位置及高度、键盘切换时的输入焦点、重开后恢复模式及无效首选项回退。同时验证了按行序显示示例、忽略大小写的替换、连锁改名、仅大小写变动、保留文件扩展名、带点的目录名、五位计数及日期重名后缀。目标被占用、源被替换、源句柄禁止删除共享及 Windows 保留名称也有覆盖。全量运行包含 WAV、H.264 和 PDF 预览。既有列视图返回用例补充了等待和失败诊断，既有路径补全用例显式聚焦输入框。批量重命名的中途恢复失败、网络共享、独立撤销以及 Finder 弹窗的运行时玻璃与动画仍待验证。

### Windows 对话框接入范围

Files 内部提示和 WindowChanger 自有前端错误使用共用提示组件。WindowChanger 的控制器启动失败路径使用同一部署中的 Files 进程，并在辅助进程失败时显示原生提示。文件夹选择器和独立提示可由调用方指定所有者窗口。两者的已验证运行范围见上文。

WinUI 3 演示启动器的应用启动失败和适配失败也使用同一 Files 提示。控制器与启动器共用部署路径、命令参数转义和退出码判断。Windows x64 Release 验证使用实际演示启动器，在隔离目录故意省略其测试应用。分别验证部署 Files 时出现共享提示并可关闭，以及缺少 Files 时出现原生提示，两个分支均保留启动失败退出码 2。带所有者与不带所有者的引号、反斜线和以选项开头的正文通过参数往返测试。运行中的 WinUI 3 适配失败分支未做端到端触发。

控制器的 x64 Release 专项在隔离桌面中验证三个部署场景。实际 Files 提示属于控制器窗口，关闭前停用所有者输入，重复打开沿用同一对话框，关闭后恢复输入。未部署辅助程序或辅助进程返回 2 时，显示控制器自己拥有的原生提示，关闭后也恢复输入。控制器检查退出等待注册的结果，注册失败时终止自己启动的子进程、释放状态，并回退。测试未注入 Windows 等待注册失败。

默认文件夹与磁盘打开使用 Windows Shell 文件关联。第三方应用调用 `IFileDialog` 的 `FOS_PICKFOLDERS` 模式时，选择由该调用方发起并返回给它。应用自己的提示也由各自的窗口和线程管理。Windows UAC 同意及凭据提示默认由安全桌面承载。第三方通用对话框和安全桌面未接入。Mac 面板玻璃合成与动画参数仍只有静态证据，尚无法确认与 Windows 运行效果逐帧一致。[Microsoft 文件夹选择 API](https://learn.microsoft.com/en-us/windows/win32/shell/folder-id) · [Microsoft 消息框 API](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-messageboxw) · [Microsoft UAC 安全桌面](https://learn.microsoft.com/en-us/windows/security/application-security/application-control/user-account-control/how-it-works)

Files 新增 Windows Forms 调用适配器，复用文件夹选择器 CLI 的所有者句柄和 UTF-8 JSON 返回协议。Windows .NET 9 Release 测试使用实际 Files 进程，验证单选、启用多选后选择一个目录、取消、关闭所有者以及辅助程序缺失。选中路径含中文、井号和百分号。用例还检查对话框所属 HWND 以及关闭后恢复所有者输入。适配器目前覆盖主动接入的 Windows Forms 应用。

Windows Forms 现可调用同一玻璃操作提示。选择器与提示共享子进程、所有者窗口和输入恢复逻辑。Windows .NET 9 Release 使用 Files 实际子进程验证确认、取消默认动作、备用动作、未勾选的抑制状态、关闭所有者和辅助程序缺失，同时通过文件夹选择器回归。帮助按钮和抑制复选框由 Files 自行呈现，本轮未测试点击帮助或勾选抑制。

补充的 .NET 9 Release 端到端测试通过 Windows Forms 适配器使用 Ctrl+A 一次选中两个目录，核对返回路径和顺序，覆盖中文、井号和百分号。独立的抑制测试通过键盘勾选后确认，校验适配器返回真值且恢复所有者输入。帮助与抑制同时开启时，关闭帮助会恢复原先控件的焦点。Windows x64 Release 提示专项验证了帮助按钮和 F1 入口、Esc 恢复焦点，以及恢复后用空格切换抑制状态。Windows Forms 端到端通过 UI Automation 打开帮助、确认说明文本已出现、关闭帮助、勾选抑制再确认，验证实际子进程返回真值及所有者恢复输入。同一 x64 Release 构建通过 Files 全量冒烟。
