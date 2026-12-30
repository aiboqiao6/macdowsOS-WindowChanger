# Qt 标题核对

按窗口框架、标题布局和窗口角色选取代表。已有结果和未验证项见[验收记录](../../../../VERIFICATION.md)。这些观察器不随运行包分发。

## Widgets 主窗与独立 Quick 预览

从 demos/window-styler 目录复用现有记录，无需重开程序。

```powershell
python -B research/qt-title-inventory/check-quick-preview.py out/qt-title-kits/embedded-view1 out/qt-title-kits/quick-preview3
```

需要新样本时使用 Qt 6.11.1 MSVC x64 的 qmleasing.exe，先确认没有同名程序在运行。两次均使用非活动桌面与独立的新配置。第一组在下方普通表单的启动命令中替换程序路径和输出目录。第二组使用 SURVEY_QT6 构建 QuickPreviewSurvey，把 QT_PLUGIN_PATH 指向构建目录内的 quick-preview，把 WC_PREVIEW_CHECK 指向第二组新输出目录。使用相同的启动器，探针参数保留 --sample-profile，改用 --observe-ms 3400 --restoration-snapshots --require-pre-show，程序参数串为 "-plugin WindowChangerTitleSurvey"。测试仅打开并关闭导入对话框，不提交数据。最后将两个输出目录按上述顺序传给脚本。

## 普通 QWidget 的独立分页表单

在 demos/window-styler 下用 PowerShell 7 运行。使用新的临时配置、非活动桌面和安装版空白表单。没有提交导入、转换或导出命令。末尾空参数是测试工具要求的命令行参数串。

```powershell
$bin = (Resolve-Path '../../out/title-layout-current-x64/Release').Path
$exe = 'C:/Qt/6.11.1/msvc2022_64/bin/balsamui.exe'
if (Get-Process balsamui -ErrorAction SilentlyContinue) { throw 'Already running' }
$work = (New-Item -ItemType Directory -Path ('out/qt-title-kits/tab-form-' + [guid]::NewGuid().ToString('N'))).FullName
& "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 24000 --startup-desktop "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --sample-profile "$work/profile" --observe-ms 2100 --restoration-snapshots --layout-buttons "$work/layout" --idle-sample-ms 1100 TabForm $exe "" *> "$work/desktop.log"
if ($LASTEXITCODE) { throw "See $work/desktop.log" }
python -B -X utf8 research/qt-title-inventory/check-tab-form.py $work
```

<a id="saved-dock"></a>
## 原生浮窗随已保存的主窗布局恢复

在 `demos/window-styler` 下执行。使用包含 `ControllerQtTests`、`IsolatedDesktopRunner` 和正式运行包模块的 x64 Release 构建。安装版 Assistant 需未运行，输出目录每次使用新名称。三次启动都使用非活动隔离桌面和新配置。

```powershell
$qt = 'C:/Qt/6.11.1/msvc2022_64'
$src = 'research/qt-title-inventory'
$bin = '../../out/title-layout-current-x64/Release'
$run = 'out/qt-title-kits/saved-dock-local'
cmake -S $src -B "$run/build" -G 'Visual Studio 17 2022' -A x64 -DSURVEY_QT6=ON "-DQt6_DIR=$qt/lib/cmake/Qt6"
cmake --build "$run/build" --config Release --target SavedDockSurvey
$common = @('--application', "$qt/bin/assistant.exe", '--release', $bin, '--build', "$run/build")
python -B "$src/check-saved-dock.py" @common --mode save --out "$run/save"
python -B "$src/check-saved-dock.py" @common --mode stock --out "$run/stock" --saved "$run/save"
python -B "$src/check-saved-dock.py" @common --mode managed --out "$run/managed" --saved "$run/save"
```

MinGW 版本使用同套流程。先把 Qt 根目录切到 `C:/Qt/6.11.1/mingw_64`，用 MinGW 的 g++ 和 Ninja 在独立目录配置 Release 观察器。脚本根据安装目录中的运行库选择注册表内的 `QtMinGWFile`，控制器使用相同版本号的通用钩子。不同工具链的配置和帮助缓存分开生成。

只有保存实例将面板浮出，并正常关闭主窗，由应用写入布局。后两次启动核对文档和缓存摘要，按原目录关系恢复缓存。原版应记录系统标题。控制器实例从首次可见的 Windows 消息起检查标题行，核对红灯和停靠按钮命中、原关闭键隐藏禁用、正文及原视图操作。红灯关闭后由原命令重开，要求窗口句柄更换、灯组沿用且原生标题在接管期间没有可见绘制。最后通过进程退出通知检查还原。每个目录保留 `desktop.log`、`trace.jsonl` 和 `result.json`。事件记录不等同于连续桌面合成画面。

## 先显示原生浮窗，再接入适配器

下列命令仅用于非活动测试桌面和空配置。先将安装版中一个普通面板浮出，确认原生系统标题已显示，再通过测试所有者调用正式 DLL 的自动模式入口。可原位接入时保持浮窗可见，其他情况由原视图菜单负责关闭和重开。观察器记录隐藏次数、接管后的面板绘制、原关闭键绘制、系统菜单及交还后的窗口句柄，最后检查重新停靠的位置、正文和菜单对象。该测试不经过桌面控制器，也不采集桌面图像。

```powershell
python -B research/qt-title-inventory/survey.py --frame-history --visible-tool --application "$qt/bin/linguist.exe" --runner "$bin/IsolatedDesktopRunner.exe" --release $bin --plugin-build $observer
```

要单独验收持续可见时的原位接管，将 `--visible-tool` 改为 `--live-tool`。此模式要求首次接入后原句柄和外框范围未变、原生标题不可见、红灯在原槽最左端且可命中，接入至交还期间不能出现隐藏事件。原面板不主动关闭。检查结果中的 `live`、`paintedInPlace`、`restoredInPlace` 和 `pass` 均须为真。

独立宿主使用 `QtInlineTargets.exe --live-stock <已登记的 Qt 6 Widgets 模块>`。版本工具链使用对应的 `WidgetsFixture.exe`。单行固定高度使用 `--compact-stock`。正文设宽度上限的单行和多行浮窗分别用 `--capped-stock` 和 `--capped-editor`，两者均从原窗最大宽度开始，核对上限变化、换肤、原生边框、撤销和重新停靠。持续固定宽度使用 `--locked-stock` 和 `--locked-editor`，检查换肤、镜像、追加和撤销面板样式表、停靠及交还。显式指定面板样式的回退对照使用 `--visible-stock`。原生命中点和外框只用于测试断言。运行时由 Qt 原布局决定灯的位置。

在上述安装版的空白配置上，`check-panel-startup.py --live-tool --cap-tool` 在已浮动的原面板正常绘制后，临时把正文宽度上限设为其当前宽度。记录原窗上限和外框后才通知驱动启动桌面控制器。要求 `capKept`、`capReturned` 均为真，退出后恢复原上限再停靠。该选项只改变观察器所在的独立测试实例。未传 `--cap-tool` 时不修改正文约束。

安装版持续固定宽度使用 `check-panel-startup.py --live-tool --cap-tool --locked-tool`。隔离实例把原面板正文临时固定到当前宽度，核对 `fixedMounted` 和 `fixedReturned`。接入时标题行须与正文分离，交还时检查正文宽度、上下限和面板样式归属，再恢复原约束。

独立宿主用 `--relaxed-editor` 先固定多行正文宽度，接入后只放开最小宽度，保留相同上限。检查同一标题行、外框和句柄、正文选区、业务操作以及撤销后的最新约束。安装版用 `check-panel-startup.py --live-tool --cap-tool --relax-tool`。等同主窗的另一面板已接管并绘制后，记录 `attachedWhileFixed` 并恢复原最小宽度。观察器保留首次接管绘制的记录。放开限制后若无新绘制，直接核对布局，不强制刷新。检查 `fixedBeforeChange`、`relaxedInPlace` 和 `minimumReturned`。控制器退出后恢复原上限，再由原布局停靠。

## 无打开文档时的安装版面板

用 Qt 6.11.1 MSVC 构建 TitleSurvey 和桌面控制器测试。以下命令仅在非活动隔离桌面启动新实例，适用于无参数启动时有标准停靠面板、没有打开文档的宿主。设置 `$qt` 为 Qt 工具链目录，`$bin` 为主构建的 Release 目录，`$observer` 为单独构建的观察器目录。

```powershell
python -B research/qt-title-inventory/survey.py --frame-history --application "$qt/bin/linguist.exe" --runner "$bin/IsolatedDesktopRunner.exe" --release $bin --plugin-build $observer
python -B research/qt-title-inventory/check-panel-startup.py --application "$qt/bin/linguist.exe" --build ../../out/title-layout-current-x64 --plugin-build $observer --reference $reference --out out/qt-title-kits/installed-panels
```

要验证控制器启动前就已显示的原生浮窗，给第二条命令添加 `--live-tool`，使用新的输出目录。测试驱动先挂起控制器主线程，观察器确认面板已经独立浮动并绘制后，通知驱动启动控制器。观察器不主动加载或调用适配器。确认控制器进程、已加载模块和标题归属后，采样三秒空闲，再请求正常退出并核对原面板和菜单。该模式与 `--reveal-panel` 分开使用。

第一条命令打印的目录作为第二条的 `$reference`。首轮只调用探测入口，记录首显前后的中央控件和菜单类型。frameEvents 的末两列分别为直属且未隐藏的菜单所含操作项数、中央标签页数，-1 表示不符合对应条件。第二轮由桌面控制器自动接管，记录首绘、一次三秒静置和退出恢复。两次使用独立工作目录，并将默认 Qt 设置格式指向测试目录的 INI 文件。只对可见面板核对首绘与交还，不主动显示隐藏的面板或文档，不记录标题文字。

如需单独检查启动时隐藏的面板，复用同一份未改动的启动对照，在第二条命令中加 `--reveal-panel` 并换用新的空输出路径。此模式跳过静置采样。观察器要求恰好一个直属、可关闭、横向、已隐藏且没有首绘记录的停靠面板。只有原视图操作可用、主窗未被模态阻塞且已确认由测试控制器管理时才触发该操作。记录首次绘制和原关闭键状态，控制器退出并交还全部面板后，再用同一个原操作还原最初隐藏状态。没有满足条件的面板时保留未通过记录。

## 停靠面板内的嵌入式多文档预览

使用上面的构建和隔离桌面。以下命令生成一份只含一个标签的临时表单和一个翻译条目。首条命令输出的目录作为 `$previewRef`，其中预览文档已有正文但面板仍隐藏。给首条命令另加 `--show-preview-panel` 可以单独观察宿主打开面板后的原始结构，不能把这一目录当作隐藏状态的对照。

```powershell
python -B research/qt-title-inventory/survey.py --frame-history --translation-preview --application "$qt/bin/linguist.exe" --runner "$bin/IsolatedDesktopRunner.exe" --release $bin --plugin-build $observer
python -B research/qt-title-inventory/check-panel-startup.py --reveal-panel --translation-preview --application "$qt/bin/linguist.exe" --build ../../out/title-layout-current-x64 --plugin-build $observer --reference $previewRef --out out/qt-title-kits/installed-preview
```

脚本复核安装入口、运行库和两份生成文件的摘要，候选适配器可与启动对照不同。测试采用原面板视图操作，核对文档首绘、系统按钮命中、三灯、正文、菜单命令和交还。观察器只在测试窗口内读取控件位置，实际插入由 Qt 自身的布局完成。

### 预览子窗最大化与还原

在上述隐藏状态对照之外，用同一生成表单先记录原始最大化流程。将下面第一条命令输出的目录作为 `$maxRef`。不要用最大化对照替换上面的 `$previewRef`。

```powershell
python -B research/qt-title-inventory/survey.py --frame-history --translation-preview --show-preview-panel --maximize-preview --application "$qt/bin/linguist.exe" --runner "$bin/IsolatedDesktopRunner.exe" --release $bin --plugin-build $observer
python -B research/qt-title-inventory/check-panel-startup.py --reveal-panel --translation-preview --maximize-preview $maxRef --application "$qt/bin/linguist.exe" --build ../../out/title-layout-current-x64 --plugin-build $observer --reference $previewRef --out out/qt-title-kits/installed-preview-max
```

第一条命令使用原文档状态切换，核对原图标和控制组属于哪个菜单。第二条使用绿灯进行最大化、还原和再次最大化。控制器退出时保留最大化文档，以便核对原图标和控制组是否按对象身份归还。最后还原文档、收起面板。检查器要求最大化交还后和还原后的状态分别与原始对照一致。

### 浮动面板中的文档

使用同一份隐藏对照 `$previewRef`，另将下面第一条命令输出的目录赋给 `$floatRef`。原窗通过面板浮动按钮进入浮动状态。第二条命令核对浮动、文档最大化、还原、重新停靠和退出，并对比两次运行的原始文件、菜单归属和文档正文。

```powershell
python -B research/qt-title-inventory/survey.py --frame-history --translation-preview --show-preview-panel --float-preview --application "$qt/bin/linguist.exe" --runner "$bin/IsolatedDesktopRunner.exe" --release $bin --plugin-build $observer
python -B research/qt-title-inventory/check-panel-startup.py --reveal-panel --translation-preview --float-preview $floatRef --application "$qt/bin/linguist.exe" --build ../../out/title-layout-current-x64 --plugin-build $observer --reference $previewRef --out out/qt-title-kits/installed-preview-float
```

同时传入两个原窗对照可以核对另一条路径。先点击文档绿灯最大化，再通过原面板命令浮出和重新停靠，最后点击合并菜单的绿灯还原文档并交还窗口。

```powershell
python -B research/qt-title-inventory/check-panel-startup.py --reveal-panel --translation-preview --float-preview $floatRef --maximize-preview $maxRef --application "$qt/bin/linguist.exe" --build ../../out/title-layout-current-x64 --plugin-build $observer --reference $previewRef --out out/qt-title-kits/installed-preview-transfer
```

独立宿主的 `--embedded-menu <Widgets 模块>` 对照 Qt 原窗与接管窗。嵌入式主窗的菜单带有独立右侧操作。依次检查顶层无菜单、显示菜单和隐藏菜单，核对文档标题是否保持原槽、合并是否只使用顶层菜单、原控制命中是否清空、镜像、关闭拒绝、旧输入取消、原还原命令和退出交还。可在非活动桌面通过 CTest 的 `qt_embedded_menu` 运行。

在非活动隔离桌面用独立宿主的 `--floating-document-session <Widgets 模块>` 检查文档保持最大化时直接浮动和重新停靠。宿主先记录原窗，再按相同步骤记录接管后的窗口。可选环境变量 `WC_FIXTURE_TRANSFER_DIR` 指向已有的空目录，用于保存这两组测试控件画面。它们来自控件自身绘制，无法覆盖连续桌面合成。另用 `--stock-session` 核对浮动时的关闭拒绝、输入取消、正文布局和退出交还。

## 由控制器接管的多文档和停靠面板标题

在 `demos/window-styler` 下，先构建匹配的 `ControllerQtTests`、`QtInlineTargets` 和 Qt 6.11.1 检查器 `TitleSurvey`。以下示例要求安装版 Qt Designer 尚未运行，输出目录此前不存在。

```powershell
python -B research/qt-title-inventory/check-mdi-session.py --application "$qt/bin/designer.exe" --build ../../out/title-layout-current-x64 --plugin-build out/qt-title-kits/survey6111 --out out/qt-title-kits/mdi-session-check
```

加 `--profile` 可在非活动桌面打开首选项的设备配置页，使用添加按钮两次打开二级模态窗。首轮从系统菜单行调用红灯，重开后用原取消按钮，最后取消首选项。检查两个层级的首次绘制、父窗禁用与恢复、换肤前后的输入选区及原文档交还。仅针对自动生成的空白表单，测试不提交配置。

脚本在非活动桌面使用两个临时配置和相同的空白表单。两次都只指定检查器插件。对照组不加载标题适配器，第二组由桌面控制器自动识别。检查器记录首次文档绘制、原键命中、菜单角、控制器退出后的交还，以及三个阶段的正文尺寸、修改状态和系统命令。可加 `--reference <上次输出目录>` 复用相同安装版、运行库、检查器、隔离启动器和表单的对照。首次绘制记录不能代替连续桌面合成捕获。

可加 `--idle` 在首次显示稳定后、执行操作前，用两个时间点记录三秒内的进程、界面线程和测试控制器 CPU 时间增量，以及文档、面板和已接管标题行收到的 Paint 与 LayoutRequest 次数。记录仅代表这段时间，零增量受系统计时精度限制。与 `--reference` 合用时，原生对照也必须含空闲记录。

增加 `--panels` 可在同一轮中核对安装版的六个标准面板。接管组先观察面板首绘，再对一个可见面板执行浮动、标题转向、停靠、关闭与视图菜单重开。控制器退出后，检查六个原标题、原按钮、正文和视图动作，文档仍与未接管的空白表单对照。

独立宿主执行 `QtInlineTargets.exe --stock-session <已登记的 Widgets 模块>` 可单独核对没有文档区的主窗，覆盖原面板移出后重新加入、跨主窗转移和浮动期间退出。另一个未接管的主窗提供原生浮窗对照，检查窗口标志、按钮、隐藏次数和再次停靠。其他工具链使用 `WidgetsFixture.exe`。

独立宿主执行 `QtInlineTargets.exe --mdi-session <已登记的 Widgets 模块>`，其他工具链使用 `WidgetsFixture.exe`。包括在样式回调内新建并同步绘制另一文档、原控件撤销、关闭否决和同名业务命令隔离。运行过程中不传入 `-plugin WindowChangerMdi`。

独立宿主的 `--nested-session <已登记的 Widgets 模块>` 场景在中央布局中使用分隔器、堆栈和标签页。左右两侧分别有自己的文档区，另外嵌入的主窗保留原控制。核对容器移出、原父级下重加、首次同步绘制和最大化菜单交还。

空中央容器的独立检查使用 `--empty-tabs`、`--empty-stack` 或 `--empty-split` 配合已登记的 Widgets 模块。空主窗显示后插入第一份文档区，立即绘制并检查灯组。移除最后一个成员后核对原样式，再放回同一个文档区并立即绘制，随后检查原命令、最大化及撤销。

带菜单的主窗可用 `--late-center` 验证首次显示后才设置中央控件，用 `--home-tab` 验证单个业务标签页旁插入文档区。两者都检查无菜单和空菜单时探测不创建控件、不设置所有者。前者另查普通中央按钮不会单独触发接管，后者在移除文档区前后都检查原业务按钮。主构建对应 CTest 名称为 `qt_late_center` 和 `qt_home_tab`。

中央布局先有业务内容、尚无文档或菜单时，使用同一测试程序的 `--start-grid`、`--start-stack`、`--start-tabs` 或 `--start-split`，其后接对应的 Widgets 模块路径。检查业务操作、第一次加入文档区、移走后归还原控制、再次加入、后建菜单、切换最大化及撤销。分隔器的初始页包含可伸展区域，以便第一份文档可见。CMake 对应测试为 `qt_start_grid`、`qt_start_stack`、`qt_start_tabs`、`qt_start_split`。

要核对桌面控制器的实际发现路径，使用下列命令。令 `$bin` 指向测试构建的 Release 目录，`$fixture` 指向对应运行库使用的 QtInlineTargets.exe 或 WidgetsFixture.exe，`$evidence` 为新建的空目录。运行库须和宿主匹配，5.15.19 检查使用 5.15.2 编译的宿主和本机 5.15.19 的四个运行库文件，具体摘要见 `out/qt-title-kits/runtime51519/modules.json`。

```powershell
& "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 35000 --startup-desktop "$bin/ControllerQtTests.exe" "$bin/ControllerQtTestHost.exe" --desktop-nested $fixture $evidence
```

测试主窗打开时只有标签页中的文档区，随后创建标准停靠面板。将 `--desktop-nested` 换成 `--desktop-empty` 时，主窗打开时没有页面。先加入带可点击按钮的业务页，移除后再加入包含文档区的网格，检查消息队列排空前的第一次绘制。使用 `--desktop-late-center` 时，主窗先显示菜单，随后设置包含标签页、网格、编辑框和文档区的中央控件并同步请求绘制。使用 `--desktop-start-grid` 时，主窗首显已有业务网格和操作菜单，随后在网格中插入已建好文档的标签控件。宿主不直接加载适配器，记录选中的模块编号、首绘、页面切换和原控制交还。控制器退出由事件通知，宿主只操作自己的临时窗口。

## Qt Widgets 标题请求信号

在 `demos/window-styler` 目录运行。只读脚本先核对登记入口的摘要，再解析 Qt 5 x64 的静态元对象声明，不启动软件。独立宿主需使用与适配器匹配的 Qt 运行库和平台插件。下面以 6.11.1 为例，5.15.19 使用 5.15.2 编译的测试程序与适配器，并将 5.15.19 运行库及其 platforms 放在搜索路径首位。

```powershell
$q = 'out/qt-title-kits'
python -B research/qt-title-inventory/read-title-signals.py "$q/qt-title-survey-20261215-033515248885/launch.json" out/framework-inventory-20261212/qt5-title-signals.json
$release = '../../out/title-layout-current-x64/Release'
cmake --build "$q/survey6111" --config Release --target SignalTitleTest
& "$release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 11000 --startup-desktop "$q/survey6111/Release/SignalTitleTest.exe" "$release/MacdowsQtInline64-a78938cd1fbc.dll" 6.11.1
```

宿主使用 PaperTitleBar 和乱序窗口键。安装版仍须确认实际控件类型、原横排及信号连接。静态声明不能证明这些条件。

## Qt 6.11.1 多文档窗口

在下述相同工作目录使用匹配的 MSVC x64 运行库。此处 `$qt` 指向 Qt 6.11.1 的 msvc2022_64 目录。

```powershell
cmake -S research/qt-title-inventory -B out/qt-title-kits/survey6111 -A x64 -DSURVEY_QT6=ON "-DCMAKE_PREFIX_PATH=$qt"
cmake --build out/qt-title-kits/survey6111 --config Release --target TitleSurvey
python research/qt-title-inventory/survey.py --application "$qt/bin/designer.exe" --release "$release" --runner "$bin/IsolatedDesktopRunner.exe" --plugin-build out/qt-title-kits/survey6111 --blank-form --mdi-cycle
```

省略最后两个开关观察新建对话框。仅加 `--blank-form` 在隔离目录生成空白表单并检查普通文档。加 `--mdi-cycle` 还会最大化并还原唯一活动文档。记录两角对象、菜单项数、系统菜单命令的标准图标匹配、快捷键和状态。图标编号为 QStyle::StandardPixmap。观察到控件不表示适配通过。

### 标准 QDockWidget 标题

在上述 Qt 6 命令中保留 `--blank-form`，以 `--dock-check "$release/host/qt-6.11.1"` 替换 `--mdi-cycle`。可同时指定同一候选包的 `--mdi-check`。记录本次绘制的标准停靠面板，选择其中一块面板完成浮动、重新停靠、关闭与通过原显示操作重开。检查原按钮绘制次数和空白文档修改标记。异常退出时，即使窗口记录完整也按失败处理。

`StockDockTest` 是独立宿主，用 `-platform offscreen` 运行。覆盖镜像、输入选区、模态事件、关闭取消、双击、换肤、替换标题、竖向切换、浮动状态撤销及面板先于适配器销毁。静置观察仅在该测试程序内使用一次性计时器。

安装版验证可追加 `--vertical-check`。在上述浮动步骤中切换到竖向，恢复横向后再停靠。检查相同面板、标题、正文及原生命令，分别记录两个方向的绘制、隐藏和失效次数。检查器核对真实加载的通用插件路径和摘要。系统菜单要求包含移动、调整大小和关闭，原生标题须已停用。

用 `--blank-form --dock-check "$release/host/qt-6.11.1" --dock-state-check` 检查标准面板。观察器在隔离空表单上分别对停靠和浮动面板的红灯、浮动键执行两次松开操作。第一次让宿主重新启用并显示原关闭键，或禁用再启用原浮动键。第二次让所属顶层窗口在最大化与普通状态间往返。记录原键、标题绘制、面板隐藏和浮动转换，随后用新点击浮动、停靠、关闭并用原视图菜单重开。独立宿主分别用 `host-check -plugin WindowChangerDock --panel-refresh` 和 `--panel-state`，另核对输入选区。观察器主动触发这些变化，绘制记录仅覆盖 Qt 控件。

用 `--blank-form --dock-check "$release/host/qt-6.11.1" --dock-tabs-check` 检查标签式停靠面板。优先取现有标签组，否则在隔离空白表单中临时合并面板。检查器在红灯和浮动键 released 信号内切出再返回，记录标题绘制、隐藏、原键和文档状态，结束前恢复布局。独立宿主用 `host-check -plugin WindowChangerDock --panel-tabs`。原生对照用 `host-check --panel-tabs-baseline`，不加载插件。

使用 `--blank-form --dock-check "$release/host/qt-6.11.1" --dock-skin-check` 可单独检查自定义标题与标准标题的交替。检查器在第一个合适面板初次 Polish 时临时放入带业务按钮的标题，待首次绘制后撤下。随后在红灯松开回调里放回应用标题，检查面板仍然可见，按钮两次操作独立生效。切至镜像方向再撤下标题，记录两次交接的绘制、旧键、面板隐藏、正文与所属停靠区。该布局变化由检查器触发。独立宿主用 `host-check -plugin WindowChangerDock --panel-skin`，还会核对编辑选区、旧灯销毁和新灯关闭。

使用 `--dock-action-check` 时，观察器在浮窗红灯释放事件里向原布局首项插入一个临时工具按钮。检查旧按压不会关闭面板，红灯回到首项，新操作处于其后且能独立触发。可搭配 `--vertical-check` 检查切换方向、回到原停靠区、关闭和重开后仍使用原来的工具按钮和 QAction。只在新建空白表单的隔离进程使用。

安装版还可在 `--blank-form --dock-check "$release/host/qt-6.11.1"` 后加 `--initial-float-check`。检查器在非活动桌面和空白文档下，选取尚未显示、带原按钮且可浮动的普通面板。它在插件处理 Polish 前设为隐藏浮动，在主窗开始显示子控件时显示该面板。要求其第一次实际绘制为浮动状态，原生标题不可用，系统菜单存在。若主窗随后恢复为停靠，则核对唯一一次隐藏和再次显示、停靠区、原标题与正文的身份及每次绘制。报告分别列出两种状态的显示与绘制次数。该步骤主动准备窗口状态，不能用来证明日常启动已保存为浮动布局。

[StockInitialTest](stock-initial-test.cpp) 仅在非活动独立桌面运行。测试四种首显路径，包括读取主窗保存的停靠布局。观察原生标题、首绘、原关闭命中、辅助功能、原系统菜单往返及撤销关闭权限，窗口和输入均在测试进程内。定时器仅用于该程序收集观察结果和退出菜单。

```powershell
$dir = "out/qt-title-kits/survey6111"
cmake --build $dir --config Release --target StockInitialTest
$env:PATH = "$qt/bin;$env:PATH"
$env:QT_PLUGIN_PATH = (Resolve-Path "$release/host/qt-6.11.1").Path
$env:WC_FLOAT_EVIDENCE = Join-Path (Resolve-Path 'out/qt-title-kits') ("initial-" + (Get-Date -Format 'yyyyMMdd-HHmmssfff') + ".log")
& "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 7000 --startup-desktop (Resolve-Path "$dir/Release/StockInitialTest.exe").Path -plugin WindowChangerDock
```

### 验证多文档标题插件

在上述 Qt 6 命令中以 `--mdi-check "$release/host/qt-6.11.1"` 替换 `--mdi-cycle`，保留 `--blank-form`。检查程序只在新建的非活动桌面上运行。它检查文档最大化首轮绘制、菜单项身份、左右布局和控件命中，还原后再最大化，向原图标发送 Qt 鼠标事件，打开并收起系统菜单，然后触发红灯。若空白文档出现保存提示，只选择取消。安装版检查预期代表模板只提供关闭命令。追加 `--document-check` 检查普通文档首轮绘制、未修改状态、折叠及展开、原自绘命中禁用、还原后的正文和标题。追加 `--mirror-check` 在第二次最大化时检查镜像菜单的物理左缘、原按钮禁用和菜单命中，恢复方向后再执行系统菜单和关闭测试。独立三灯宿主用下列命令检验。

用 `--blank-form --mdi-check "$release/host/qt-6.11.1" --document-check --confirmation-check` 检查已修改的临时空表单。先在原系统菜单弹出时点击红灯，再在松开红灯的回调中调用原关闭动作，最后用一次新点击再次请求关闭。观察器仅对应用自己的保存提示点击取消。第二个提示存在时追加一次红灯点击。检查两次模态阻塞、解除和取消，确认原组无启用、无绘制，原灯组无隐藏。应用级过滤器看到的显示请求单独记录，在重新激活和返回调用者时核对隐藏及禁用状态。使用 `host-check -plugin WindowChangerMdi --modal-return` 单独验证镜像方向、编辑选区、业务菜单和切换目标文档时的过期点击。

```powershell
cmake --build out/qt-title-kits/survey6111 --config Release --target MdiTitleTest MdiDocumentTest
$env:PATH="$qt/bin;$env:PATH"
& out/qt-title-kits/survey6111/Release/MdiTitleTest.exe -platform offscreen
& out/qt-title-kits/survey6111/Release/MdiDocumentTest.exe -platform offscreen
```

### 文档系统菜单扩展和标签切换

在同一安装目录和同一版检查器下，对生成的空白表单先运行一次无标题插件的对照。保留输出首行中的目录，第二次通过 `--menu-extension-check` 指定它。两次都在 Qt 原系统菜单前、中、后插入测试操作和分隔线，将原关闭命令排到还原之前，再进入和退出标签模式。比较程序、Qt 库、检查器和表单摘要，要求四个阶段的正文尺寸、修改标记和窗口状态一致。检查器不会保存表单。

```powershell
$sampleArgs = @('--application', "$qt/bin/designer.exe", '--release', $release, '--runner', "$bin/IsolatedDesktopRunner.exe", '--plugin-build', $survey, '--blank-form')
$base = @(python research/qt-title-inventory/survey.py @sampleArgs --tab-baseline)
if ($LASTEXITCODE) { throw 'No tab reference' }
python research/qt-title-inventory/survey.py @sampleArgs --mdi-check "$release/host/qt-6.11.1" --menu-extension-check $base[0] --document-check --mirror-check
```

使用 `host-check -plugin WindowChangerMdi --early-menu` 先替换尚未显示的普通和最大化文档系统菜单，再对另一文档的原动作清空图标和重排，验证两类标题都只调用原命令。安装版的 `--blank-form --mdi-check "$release/host/qt-6.11.1" --document-check --mirror-check --menu-skin-check` 在首次 Polish 时移除原关闭图标，后续检查仍须使用同一命令。

独立的 `MdiDocumentTest` 检查两种切入标签模式的路径和标签关闭取消。`MdiTitleTest` 还会移除并放回原关闭命令，检查同图标同文字的操作不会接替关闭角色。另四套工具链通过 `host-check` 直接加载交付包内的 DLL，检查菜单扩展、折返和停靠状态。还在首次显示前及红灯释放时重排原菜单项。应用改用外观相同且动作对象全部替换的未声明菜单时，应交还普通标题和最大化控制组，旧按压不能触发任何新命令。模态用例检查应用模态窗口、所属浮动面板、嵌套对话框和独立窗口的局部模态框。

### MDI 自定义系统菜单

`host-check` 只包含宿主命令声明头文件，仍需通过匹配的 Qt 通用插件接管标题。在本机非活动桌面运行 `host-check --custom-menu-baseline` 时不加载插件，直接调用原动作，记录最小化和还原后的选区。加载插件后使用 `host-check -plugin WindowChangerMdi --custom-menu`，按下方工具链说明设置 `EXPECTED_PLUGIN` 和插件路径。

检查同名业务操作、普通和最大化时在松手回调中更换整套菜单、最小化及还原、关闭否决、删除动作、恢复原对象、重排、撤销及镜像菜单角。最小化时编辑器会失去焦点，原窗也会清空选区。还原后重新选中文字，后续换菜单和撤销须保留选区。未声明菜单的同名项隔离仍使用 `--early-menu` 核对。

`host-check -plugin WindowChangerMdi --partial-menu` 覆盖单关闭、关闭加最小化、关闭加最大化三种声明。要求缺少还原时不接管，撤销再声明时取消旧按压，动作销毁后交还。另一个文档不声明动作，先后在普通标题和最大化标题将原动作移到新菜单，检查保留按钮、延后插入原动作、跨文档拒绝和同名业务项。使用 Windows 平台和非活动桌面。

安装版使用下面的空白表单命令。仅检查本次进程在首次 Polish 时生成的新菜单。保留原动作对象、连接和快捷键，在菜单首位放入同名同图标的独立业务项。打开菜单后单独触发业务项，再由红灯触发原关闭请求。遇到保存提示仅取消。

```powershell
python -B research/qt-title-inventory/survey.py --application "$qt/bin/designer.exe" --release $release --runner "$bin/IsolatedDesktopRunner.exe" --plugin-build $survey --blank-form --mdi-check "$release/host/qt-6.11.1" --document-check --mirror-check --custom-menu-check
```

将上述命令的 `--custom-menu-check` 替换为 `--moved-menu-check`，仅把原关闭动作移入新菜单，保留一个同名业务项，不登记动作。要求新菜单恰有两个动作，标题只创建单红灯，普通和最大化标题都能命中，镜像时仍在最左端。原关闭被否决后，业务项和关闭动作各执行一次。

### 单个 MDI 文档换肤

使用相同的 Qt Designer、检查器和临时空表单，分别在不加载插件、加载通用插件的非活动桌面运行。检查器在首次显示前指定 Fusion，然后改用 Windows。第二次运行在红灯释放时换肤，要求旧点击失效、标题行未隐藏、原控制无命中，系统菜单及各项身份不变。两次的正文初始和最终尺寸、窗口尺寸和修改标记都要一致。插件只允许一次直接到最终尺寸的正文调整。

```powershell
$sampleArgs = @('--application', "$qt/bin/designer.exe", '--release', $release, '--runner', "$bin/IsolatedDesktopRunner.exe", '--plugin-build', $survey, '--blank-form')
$stock = @(python -B research/qt-title-inventory/survey.py @sampleArgs --document-style-baseline)
if ($LASTEXITCODE) { throw 'No style reference' }
python -B research/qt-title-inventory/survey.py @sampleArgs --mdi-check "$release/host/qt-6.11.1" --document-check --document-style-check $stock[0]
```

两次调用都在 `$sampleArgs` 加入 `--proxy-style` 时，检查器改为在首次显示前指定包裹 Fusion 的原生 QProxyStyle，然后换成 Windows11。仅在提供此样式的 Qt 6.11.1 运行库下使用。两次须使用同一观察插件。核对原代理仍持有自己的基础样式，独立副本不能占用原对象。独立宿主的 `--proxy-style` 另查代理原地更换基础样式、派生样式交还、恢复和同步重绘。WindowsVista 和 Windows11 按该运行库实际提供的工厂键执行。

嵌套代理场景将两次调用中的 `--proxy-style` 换成 `--nested-style`。空表单在首次显示前套用两层原生代理，换肤时只更换最内层的 Fusion，改为 Windows11，并向文档发送 StyleChange。核对两个代理的归属、各层独立副本、同一标题行、原菜单、旧点击、正文尺寸变化及各次绘制。独立程序用 `host-check -plugin WindowChangerMdi --nested-style` 另查无通知换肤、替换整层、内层派生代理、复用原对象后再次换肤。头文件宿主还验证三层代理和撤销。

在普通文档换肤的两条命令中同时加上 `--local-sheet`，分别用同一观察器和临时空表单检查原窗和交付插件。观察器给 Fusion 文档增加局部文字颜色，插件组在红灯松开回调中应用。要求菜单、正文和灯组保持不变，不允许额外关闭或隐藏。原窗若因临时铺满而留下修改标记，另存该尺寸序列。插件组颜色变化不应改变正文尺寸或修改标记，后续最大化仍须使测试表单进入已修改状态，关闭时只取消保存。测试不会修改真实文档。

`host-check -plugin WindowChangerMdi --document-sheet` 检查带局部配色的首次显示、替换、移除、重新应用、已修改状态、应用标题规则退让和恢复。单独使用 `MdiDocumentTest --sheet-return` 检查带样式表撤销后的对象身份、样式继承和旧副本释放。

将两次安装版调用的 `--local-sheet` 换成 `--ancestor-sheet` 可在所属 QMdiArea 上设置文档文字颜色。观察器核对规则所属对象、文档自身未设置样式表、最终调色板及同一套关闭和正文检查。独立宿主用 `host-check -plugin WindowChangerMdi --ancestor-sheet`，先给主窗设置配色，再依次检查两份文档共享规则、文档区覆盖、单个文档覆盖、销毁相邻文档、标题子控件规则交还和恢复。`MdiDocumentTest --sheet-return` 另查从视口、文档区和主窗继承配色后撤销。

在安装版空表单的原窗和接入组分别使用 `--application-sheet`，可在整个临时应用上设置一条只匹配 QMdiSubWindow 的文字颜色规则。确认应用原先没有全局规则。仅在检查进程中改动，不写入表单。独立宿主 `host-check -plugin WindowChangerMdi --application-sheet` 另查启动时已有全局配色、同级文档共享及逐层覆盖、热换 Fusion、撤回不兼容规则后重新接管。`MdiDocumentTest --application-return` 检查基础样式存在歧义时不接管、移除歧义后接入、插件撤销和宿主清除配色后的对象归属。

独立宿主 `host-check -plugin WindowChangerMdi --view-sheet` 检查树、列表与表格的配色。覆盖文档首显、按压中更换主窗配色、局部覆盖、冲突交还及恢复后的关闭，保留三个控件的选区和原菜单。

`--form-sheet` 另核对下拉框、数值框、勾选框和普通按钮。`--range-sheet` 在同一流程中增加带开关的分组框、滑块、旋钮和进度条，核对换肤期间的原值、禁用状态及恢复后的信号次数。

将上述两次安装版调用的 `--application-sheet` 换为 `--mixed-sheet`，会在临时表单内通过纵向布局加入三种编辑框。用同一份观察插件对比三处原文、三种文字颜色、正文尺寸、菜单项及过期的释放事件。两组的临时表单和应用摘要必须相同。独立宿主 `host-check -plugin WindowChangerMdi --mixed-sheet` 另查纯正文配色、两文档覆盖顺序、输入选区及在合法配色后追加标题规则的交还。

独立宿主 `host-check -platform offscreen -plugin WindowChangerMdi --document-style` 在换肤后立即同步重绘，还检查编辑选区、关闭取消、自定义代理退出和恢复继承样式。`MdiDocumentTest` 另检查原样式对象销毁、跨撤销的命令记录和拒绝相似业务项。只有宿主直接使用头文件并希望在换肤后重新绑定时，才需要先在原样式下调用 `MdiMenuOrigins::rememberExisting`。

### 其他 Qt 工具链

主构建的 `QtHostKits` 目标按注册的工具链分别构建通用插件。MSVC 5.15.2、6.4.1、6.8.3 和 6.10.3 使用相同的[独立程序](plugin-test.cpp)。程序不编入适配器，核对实际加载的插件路径和运行库版本。用对应的版本设置 `$version`，在独立 PowerShell 进程内运行。以下 `$build` 为主构建目录。

```powershell
$kitBuild = "$build/qt-host/msvc-$version"
$kit = (Select-String '^CMAKE_PREFIX_PATH:' "$kitBuild/CMakeCache.txt").Line.Split('=')[1]
cmake --build $kitBuild --config Release --target host-check
$env:PATH = "$kit/bin;$env:PATH"
$env:QT_QPA_PLATFORM_PLUGIN_PATH = "$kit/plugins/platforms"
$env:QT_PLUGIN_PATH = (Resolve-Path "$release/host/qt-$version").Path
$env:EXPECTED_PLUGIN = "$env:QT_PLUGIN_PATH/generic/WindowChangerMdi.dll"
& "$kitBuild/Release/host-check.exe" -platform offscreen -plugin WindowChangerDock -plugin WindowChangerMdi
```

MinGW 6.11.1 使用同一份安装版检查程序，以匹配的 MinGW 工具链构建。单独的 PowerShell 进程中将 `$qt` 设为 MinGW 运行库根目录，并将相应的编译器目录加入该进程 PATH。

```powershell
$survey = 'out/qt-title-kits/survey6111-gnu'
cmake -S research/qt-title-inventory -B $survey -G Ninja -DCMAKE_CXX_COMPILER=g++.exe -DCMAKE_BUILD_TYPE=Release -DSURVEY_QT6=ON "-DCMAKE_PREFIX_PATH=$qt"
cmake --build $survey --config Release --target TitleSurvey
$hostRoot = "$release/host/qt-6.11.1-mingw"
python research/qt-title-inventory/survey.py --application "$qt/bin/designer.exe" --release "$release" --runner "$bin/IsolatedDesktopRunner.exe" --plugin-build $survey --blank-form --mdi-check $hostRoot --dock-check $hostRoot --document-check --mirror-check
```

## Qt 5.15.19 客户区标题与原生窗口命令

查看器的两个安装入口和对应 Qt 运行库按摘要选一个代表。先前的空启动没有打开图片。新的检查使用临时目录下的纯色 PNG，只给刚启动的辅助进程发送本地打开命令。不要传入个人图片、配置或账户。若已有同名进程，检查会退出。检查程序不响应辅助进程请求的其他功能，记录中不保存这些请求。

在 demos/window-styler 下使用前一节所述的构建环境。$bin 指向 x64 Release 构建目录，$release 指向与其模块相同的候选包解压目录，$qt5Config 指向 MSVC 5.15.2 的 lib/cmake/Qt5 目录。按需选择待验证的路径。

~~~powershell
$root = 'out/qt-title-kits/viewer-open1'
$check = 'research/qt-title-inventory'
$observer = "$root/observer"
cmake -S $check -B $observer -A x64 "-DQt5_DIR=$qt5Config"
cmake --build $observer --config Release --target TitleSurvey SignalTitleTest
$opts = @('--reference','out/qt-title-kits/qt-title-survey-20261215-033515248885','--runner',"$bin/IsolatedDesktopRunner.exe",'--release',$release,'--plugin-build',$observer,'--output',$root)
python -B "$check/check-viewer.py" @opts --exercise --header-image
python -B "$check/check-viewer.py" @opts --exercise --join-maximized
python -B "$check/check-viewer.py" @opts --controller
python -B "$check/check-viewer.py" @opts --title-plugin --header-image
~~~

用 `--exercise --interrupt` 在绿灯松手回调中分别触发菜单、移动、原标题显隐和窗口改宽再恢复。四次都应保持普通窗口，随后新点击仍应最大化。

用 `--exercise --join-maximized` 可一并检查最大化状态下接管。先交还原控制，再让原窗口最大化，核对灯组、原三键、客户区和标题布局，最后用绿灯还原、红灯关闭。只需运行这一个扩展用例。

`--title-plugin` 单独检查宿主显式加载。它让 Qt 先加载 `WindowChangerTitle`，再加载观察器，后安装的事件过滤器先记录原布局。观察器不调用适配器，检查首次标题绘制、本窗所有权、原键、三个命令与撤销后再次接管。不能和 `--exercise`、`--controller` 或 `--composition` 合用。

独立主窗和所属对话框使用 qt-host 目标 `host-check`。将 `$kit` 指向候选包内匹配运行库与编译器的目录，例如 `host/qt-6.11.1`。另开独立命令会话，令 `$build` 指向对应的 qt-host 构建目录。运行库和 platforms 路径须与该构建匹配。

~~~powershell
cmake --build $build --config Release --target host-check
$env:QT_PLUGIN_PATH = (Resolve-Path $kit).Path
$env:EXPECTED_PLUGIN = "$env:QT_PLUGIN_PATH\generic\WindowChangerMdi.dll"
& "$bin/IsolatedDesktopRunner.exe" --inactive --timeout-ms 14000 --startup-desktop (Resolve-Path "$build/Release/host-check.exe").Path -plugin WindowChangerTitle --local-title
~~~

该用例只通过 Qt 的启动入口加载插件。覆盖首绘、镜像、业务键、原编辑选区、样式刷新、窗口重复显示、退出时旧按压和排队期间再次点击，以及已被其他所有者接管的窗口。读坐标只用于检查灯组与业务按钮位置。

不带模式时只看原布局和正常、最大化及恢复时的窗口归属。--exercise 由测试宿主调用三灯，核对命令、还原及重新接管。--header-image 只保存测试标题部件。--controller 要求同一构建的 ControllerQtTests 和 ControllerQtTestHost，观察插件不加载适配器。使用隔离设置、非活动桌面、独立的查看器配置。主机若已有相同摘要的启动桥则复用。系统注册失败时仍记录备用事件路径，首绘、控制器归属与退出恢复均须通过。

需要检查系统合成时可另建带 -DSURVEY_VIEWER_STREAM=ON 的观察插件，给 --controller 或 --exercise 加 --composition。只比较自建查看器标题的灯色、左缘和右侧旧图案，不保存整帧。采集在首绘后开始，早于采集的部分不计入。零帧、拒绝采集和有缺失的帧都不能证明无闪烁。

独立 SignalTitleTest 的参数依次为适配器绝对路径、实际运行库版本、--client。该模式使用不同的类名前缀，先检查普通系统框架拒绝接管，再验证客户区首行、业务按钮、镜像、换肤和撤销。省略 --client 检查已有横向布局的无名三键标题。

### 只检查查看器首绘的送达帧

用 `-DSURVEY_VIEWER_STREAM=ON` 编译单独的观察器，沿用上面的 `$opts` 和带正式 Qt 插件的候选包。`python -B "$check/check-viewer.py" @opts --frames-only` 在非活动桌面新建仅含合成样图的独立实例。只使用正式宿主插件接入，观察器不调用最大化、最小化、撤销或触发其他窗口动作。观察器在第一次标题绘制事件内申请 Windows Graphics Capture，检查进程和线程归属，仅读回顶部标题行。帧池由系统按目标窗口尺寸创建。记录中仅保留计数、颜色、范围和时间戳，不保存原始帧。

交互桌面需在单独的构建目录同时指定 `-DSURVEY_VIEWER_STREAM=ON -DSURVEY_SAMPLE_ONLY=ON`，并给脚本同时传入 `--frames-only --interactive-sample`。此构建仅注册 `WindowChangerSampleFrames`，常规观察器仍限隔离桌面。专用入口只接受本机已核对的样图摘要、启动参数、临时环境和输入输出管道。首绘后向标题请求一次普通重绘，分别记录重绘前和生成参考图前的绘制次数、系统送达帧的标题像素摘要。此选项会短暂显示自建样图窗口，不适用于日常后台运行。传图前等待新进程确认本线程的防激活措施。没有确认就不发送样图。若已存在同名进程则跳过，工作目录、环境和设置指向临时目录。只发送一次打开样图的请求。其他命令模式不能与它组合。若窗口被激活、原键绘制、时间戳异常、只有一个可判断的样本或有不符的帧，均不算通过。只有内容出现前的全透明帧单独统计。收到的帧不代表所有桌面刷新周期。

### 原始标题与接管后同一阶段的对照

在上面的专用交互样图模式增加 `--stock-frames`，仅加载观察器。启动参数、样图、临时目录和防激活检查同样适用。此时要求三个原按钮都可见且启用，目标未被接管，未加载标题插件且没有调用窗口命令。保留输出目录，与此前同一版本的接管记录配对，不需要再次启动已有样本。

```powershell
python research/qt-title-inventory/compare-viewer-streams.py $stockRun $attachedRun $release $newReport
```

比较器核对应用、Qt 文件、样图与已交付插件的摘要，要求两边首张半透明画面的标题像素摘要完全相同。随后分别检查每次送达的标题内容、原键和灯组、一次刷新前后是否有变化，以及两边的不透明和非透明像素数量是否相同。单独保留基于 Qt 参考图的原始不透明面积判定。对照只能说明系统送达的画面。

## Qt 5.15 的安装入口

在 `demos/window-styler` 下运行。使用 Qt 5.15.2 MSVC x64 开发包构建检查插件。`$application` 指向已选定的本机入口，`$release` 是候选包解压目录，`$bin` 是项目 x64 Release 构建目录。

```powershell
cmake -S research/qt-title-inventory -B out/qt-title-kits/survey5152 -A x64 "-DQt5_DIR=$qt5Config"
cmake --build out/qt-title-kits/survey5152 --config Release --target TitleSurvey
python research/qt-title-inventory/survey.py --application "$application" --release "$release" --runner "$bin/IsolatedDesktopRunner.exe" --plugin-build out/qt-title-kits/survey5152
```

- 默认在非活动桌面启动新实例。Qt 自行加载检查插件，仅调用候选包的探测入口。先按窗口角色查看 `windows.json`，再用 `launch.json`、`desktop.log` 核对实例、模块和退出状态。隐藏窗口没有实际标题显示证据。
- `--idle-host` 只保持启动进程的输入管道打开，不发送命令。`--framework-tree` 改用 InstalledWindowProbe 的只读模式，在其创建的非活动桌面上核对 UI Automation 层级。后者不依赖应用接纳 Qt 通用插件，也不能证明存在可写的 Qt 布局。
- 对依赖相对路径的入口，`--resource data/icon.resource` 只复制指定的界面资源到临时工作目录。不要向观察器提供密码、配置档案或实际文档。
- 样式中的 WS_CAPTION、可用原生命令、菜单槽、工具栏和标签栏分别记录。探测结果 50 表示当前模板不支持接管。没有可见窗口、没有探测记录或只观察到登录对话框时，均保留未核实的主窗。

## Qt 6.11.1 安装版浮动工具窗

[画面采集程序](../qt-installed-dock/capture-installed.py)使用安装版 Qt Creator 的新空白设置目录。切换视图时测试主窗可能获得前台焦点。此项在交互式桌面手动运行，未加入后台测试。没有启动全桌面控制器，观察器只处理自己所属的 Qt 窗口。

```powershell
cmake -S research/qt-installed-dock -B out/qt-title-kits/installed-check -A x64 "-DQt6_DIR=$qt6Config"
cmake --build out/qt-title-kits/installed-check --config Release --target DockCapture
python research/qt-installed-dock/capture-installed.py --application "$qtCreator" --release "$release" --plugin-build out/qt-title-kits/installed-check
```

核对 `capture.log` 中原行位置、旧键显示请求、适配器处理后的状态、绘制记录和每个系统送达帧。标题区域在内存中与 Qt 已完成的绘制结果比较。位置仅供观察，适配器由原横排布局。测试记录 `stream=0` 时，首次 Qt 绘制早于捕获启动返回。即使后续帧全部匹配，也不能据此确认首次桌面合成无闪烁。

## 派生中央阅读区旁的原生标签面板组

在空配置和非活动桌面用本机 Qt 6.11.1 MSVC 的帮助生成器创建单页集合。两步都指定 `--help-collection`，以免使用默认帮助集。`$reference` 取第一步输出目录，第二步使用全新目录。构建当前的 TitleSurvey 和 ControllerQtTests。

```powershell
python -B research/qt-title-inventory/survey.py --frame-history --help-collection --application "$qt/bin/assistant.exe" --runner "$bin/IsolatedDesktopRunner.exe" --release $bin --plugin-build $observer
python -B research/qt-title-inventory/check-panel-startup.py --help-collection --application "$qt/bin/assistant.exe" --build ../../out/title-layout-current-x64 --plugin-build $observer --reference $reference --out out/qt-title-kits/installed-help
```

`cycle.visit` 按原生停靠关系和实际可见区域记录成员。原本在标签后的成员须在切换后产生新绘制。原选择、原工具栏操作和面板身份在控制器退出前后各检查一次。

### 独立光栅画布

构建 CanvasSurvey 后，在非活动桌面用生成的 PPM 检查首绘、缩放、主题刷新、最大化还原和撤销。每次指定新的输出目录。

```powershell
python -B research/qt-title-inventory/check-canvas.py --release ../../out/title-layout-current-x64/Release --plugin-build $observer --application "$qt/bin/pixeltool.exe" --out out/qt-title-kits/installed-canvas
```

### Qt Quick 系统标题与所属窗

用 Qt 6.11.1 MSVC 构建 QuickFrameSurvey。在隔离桌面启动 InstalledWindowProbe，指定独立配置目录并启用 `--require-pre-show --restoration-snapshots`。测试进程的 QT_PLUGIN_PATH 指向构建树的 quickframe 目录，WC_QUICK_FRAME_CHECK 指向含空文件 quickframe.test 的新输出目录。应用参数添加 `-plugin WindowChangerTitleSurvey`。

安装版 materialeditor.exe 检查首显、换肤、绿灯最大化还原和全屏往返。用 qml.exe 打开同目录 quickframe.qml 检查业务按钮两次打开所属窗、两次红灯关闭和主窗保留。子窗关闭后会销毁原生句柄，desktop.log 应有两条 ready=1 的 dialog-show 记录，quickframe.log 中 panel1、close1、panel2、close2 均为 1。
