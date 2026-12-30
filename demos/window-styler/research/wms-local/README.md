# WMS 单关闭子视图验证

## 同步宿主激活状态

原生窗口失活不一定触发 WMS 元素的 onBlur。生成私有视图时，用 wms_prepare.py 的 activation_callback(view) 取得该视图的激活回调表达式。在 onLoad 注册时将函数对象交给宿主，参照 inline-resources.py。由创建该窗口的 UI 线程持有一个 macdows::WmsViewActivation 对象。传入当前框架 HWND 和函数的 IDispatch 指针调用 attach，检查返回值。卸载皮肤或换视图前在该线程调用 detach，随后释放脚本。主视图和每个独立子视图分别绑定，不能跨线程共享。

inline-check.h 检查彩色、失活灰色、重新激活和原命令。单独加载静态布局时不能把元素焦点当成播放器焦点。

在本机 Windows Media Player 的 32 位 ActiveX 运行库上创建一个本地 C++/ATL 宿主。默认只加载程序自行生成的 WMS、函数及纯色测试位图。没有媒体 URL、已安装的第三方脚本、远程播放器会话或外部文件参数。只在项目的启动测试桌面运行。使用临时配置和进程内的 HKCU 重定向，结束时清理临时注册项。请将临时目录设在本地固定盘。

在 `demos/window-styler` 目录用安装了 ATL 和 Windows SDK 的 Visual Studio 2022 构建。以下示例使用已有的 x64 隔离桌面运行器。

```powershell
$run = Join-Path $PWD ("out/wms-" + [guid]::NewGuid().ToString("N"))
cmake -S research/wms-local -B "$run/build" -G "Visual Studio 17 2022" -A Win32
cmake --build "$run/build" --config Release --target SkinLayoutProbe
$env:TEMP = (New-Item -ItemType Directory "$run/profile").FullName
$env:TMP = $env:TEMP
& "../../out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 13000 --startup-desktop "$run/build/Release/SkinLayoutProbe.exe" *> "$run/record.log"
Get-Content "$run/record.log"
```

紧凑窗口先保留原视图和输入，扩大后必须自动出现两个带，不重复调用 attach。使用 `--rebuild` 时另检查主窗、ReBar 和标题工具栏在按压期间分别隐藏再显示，三次均须 `stale=0 released=1`。默认模式通过条件包括 `startup-ready=1`、`compact-binding-deferred=1`、`cached-closes=0`、`refresh=1 stale-closes=0`、`lamp-access-closes=1`，结束时保存、关闭、业务动作各 4 次且顺序错误为 0，清理和子进程退出码均为 0。首次显示前后用 IViewObject 检查原图案的消失，显示时记录正文和标题各自的 WM_PAINT。静置使用两次线程时间读数，包含宿主和控件。测试用颜色中心和控件报告的矩形发送合成输入，产品插入不使用这些读数。此处的绘制检查无法证明连续桌面合成无闪烁。

控件接入参考微软的[本地自定义皮肤](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/wmp/using-skins-with-the-windows-media-player-control)、[本地路径格式](https://learn.microsoft.com/en-us/previous-versions/aa391128%28v%3Dvs.85%29)、[组内元素数量](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/wmp/buttongroup-buttoncount)及[组点击](https://learn.microsoft.com/en-us/previous-versions/windows/desktop/wmp/buttongroup-click)文档。本机测得的加载能力仅适用于本次运行库。

## 所属窗与尺寸切换

--owned 还覆盖用 RB_SHOWBAND 或 RBBS_HIDDEN 隐藏标题。两种写法都要求 parked=1、resumed=1、same-toolbar=1 及 stale-close=0。正文单独隐藏后，等待原生重排完成再检查 body-index=1。共享映射的 --player 在隐藏和重显后立即调 refresh，检查 band-hidden 和 band-return 两次 wrong=0，原键及旧黄灯按压不得误触发。

在上面的默认构建中给 SkinLayoutProbe.exe 加 `--owned`。测试宿主建立普通父窗和纯自绘所属窗，原保存和关闭函数共用同一窗口关闭请求。首次高度只够显示正文，原操作应可用。扩大后在第一行接管。按住红灯时缩到不足一键宽，先恢复宽度再恢复高度，旧命令不能落到新灯。按住红灯后删除标题与正文条带，延迟重插正文须交还再接回原控制（band-removed、deferred-body、rebound 均为 1）。仅重建正文须保留同一工具栏（body-only、same-toolbar 均为 1）。两次 stale-close 均须为 0。移动标题带和清除正文换行后，reordered 与 restyled 均应为 first=0、rows=2、released=1、stale-close=0。改写条带编号后命令仍为 17，收缩时只移除标题带，正文保持原句柄。在工具栏释放捕获的回调内短暂禁用所属窗并恢复，旧红灯不能发出保存或关闭请求。按住红灯激活父窗后切回，要求 activation-return=1、released=1、saves=0。直接给现有工具栏写入镜像和文字方向，要求 live-mirror-left=1、text-style=1、same-toolbar=1、stale-saves=0。另在释放捕获的回调里模拟应用失活和重新激活，release-activation=1 且 stale-close=0。首次正常关闭由宿主否决，第二次隐藏所属窗，重开后业务按钮仍然有效。在空间不足时撤销并扩大，原按钮单独关闭所属窗。这里用的是本地 ActiveX 和测试皮肤，父窗和子窗都在非活动桌面。

共享映射构建的 `--player` 另外检查仅够一键宽时同时交还原关闭和最小化，恢复宽度后旧黄灯不执行。宽度由测试读取工具栏实际按钮布局确定。

## 镜像与皮肤重建

在上例运行器命令的程序路径后分别追加 `--mirror` 或 `--rebuild`，使用独立日志。镜像用例在创建正文后切换原条带方向，正文保持初始布局。检查首显及方向往返的 `edge=0 hit=0`，原操作和辅助入口沿用上面的通过条件。

重建用例先核对普通标题，重新加载后再核对镜像标题。探针从工具栏取得按钮与空白处的测试位置。它在私有界面线程临时设置按键状态，按实际命中结果发送非客户区按下消息。原顶层窗用 DefWindowProc 处理移动命令，进入系统移动循环时只向本窗投递松开消息。两次均要求 `key=1 empty=2`，系统移动命令、进入和退出各一次，传入的消息位置不变，捕获已释放。镜像检查在取消红灯按压且尚未收到旧松开时执行。测试不移动真实鼠标，不验证位移或连续画面。

按住红灯时恢复系统标题，要求原外挂行销毁、捕获释放、原皮肤关闭键交还。缩小后撤回系统标题时仍须保留皮肤原键，再放大时自动重挂。检查 `native-frame=1 old-alive=0`、`caption-return=1 short-suspended=1 stale=0`。接着在按住红灯时先将外框高度改为仍能容纳标题的 200，再缩至只有正文的 160。保持高度充足时取消按压，空间不足时交还原图案与操作。恢复到 220 后要求红灯自动回到左缘、旧句柄无效和业务图案不变。再次缩小时撤销，确认恢复高度不会自行重挂。随后切换播放器的 none、custom 模式，重新从 onLoad 获取原对象和函数。要求 `resize-return=1 stale=0`、`roomy-press-cancelled=1 short-detach=1`、同步加载两次、两套皮肤之间正文绘制为零、鼠标捕获释放、旧命令不触发。主窗禁用、方向切换、条带禁用三个用例都要释放捕获且无误关。撤销时仅在测试宿主调用一次 UpdateWindow 交付待处理的正文绘制，然后从实际图案读取测试输入位置。最终保存、关闭、业务操作各两次，顺序错误和退出码均为零。

## 播放列表独立关闭组

`WMS_PLAYLIST_FIXTURE` 是单独的测试构建，只接受 `--rebuild`。构建时由 `playlist-part.py` 校验本机 32 位播放器安装目录下已核对的 WMZ 摘要，只提取一个关闭子视图和它的四张位图。两种架构的资源内容相同。测试构建目录和程序包含本机素材，均不进入交付包。脚本不加载整套主题、播放器的脚本或媒体库。

```powershell
$run = Join-Path $PWD ("out/wms-playlist-" + [guid]::NewGuid().ToString("N"))
cmake -S research/wms-local -B "$run/build" -G "Visual Studio 17 2022" -A Win32 -DWMS_PLAYLIST_FIXTURE=ON
cmake --build "$run/build" --config Release --target SkinLayoutProbe
$env:TEMP = (New-Item -ItemType Directory "$run/profile").FullName
$env:TMP = $env:TEMP
& "../../out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 13000 --startup-desktop "$run/build/Release/SkinLayoutProbe.exe" --rebuild *> "$run/record.log"
Get-Content "$run/record.log"
```

保留原锚定、映射、辅助名称及绘制资源。给子视图、映射组和原按钮补测试 ID，把原行内动作拆进宿主共享函数。每次先在进程独立的 HKCU 测试项中设为开启并读回，随后执行原来的保存关闭设置、读取验证和调用 `view.close()`。默认易失根下无法创建普通子项，这个构建使用新建的独立普通测试项，退出清理。要求 `private-child=0`、`registry-cleanup=0`，且测试项消失。

原图案占 180 个像素，接管和重载后为 0，撤销后为 180。三次方向核对均要求 `edge=0 hit=0`。接管前、接管中、撤销后原辅助对象可用数依次为 1、0、1，灯组按钮为 1。缓存对象执行返回码单独记录，要求 `cached-calls=0`、`hidden-map-calls=0`。红灯与撤销后的原按钮各一次，均应按 1 到 6 顺序记录调用开始、准备写入、准备读回、保存关闭设置、读回关闭设置、关闭调用返回。独立业务按钮共两次。本地控件仍由测试宿主管理，函数返回不代表独立播放器已销毁播放列表窗口。

## 主视图与均衡器共用的按钮组

在上述本地隔离宿主中使用 `-DWMS_MAPPED_FIXTURE=ON`，与播放列表构建分开。构建时只读取已核对摘要的 WMZ，复用主视图和均衡器的背景、映射、按钮类型及各状态位图。生成测试视图时不载入安装脚本或其余页面。关闭和最小化由原键与新灯共用同一函数，均衡器关闭时先保存关闭设置并读回。业务按钮只统计调用。该模式使用独立的普通 HKCU 测试项，退出时清理。

```powershell
$run = Join-Path $PWD ("out/wms-mapped-" + [guid]::NewGuid().ToString("N"))
cmake -S research/wms-local -B "$run/build" -G "Visual Studio 17 2022" -A Win32 -DWMS_MAPPED_FIXTURE=ON
cmake --build "$run/build" --config Release --target SkinLayoutProbe
$env:TEMP = (New-Item -ItemType Directory "$run/profile").FullName
$env:TMP = $env:TEMP
foreach ($view in 'player','eq') {
    & "../../out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 14000 --startup-desktop "$run/build/Release/SkinLayoutProbe.exe" "--$view" *> "$run/$view.log"
    if ($LASTEXITCODE) { throw "Check $run/$view.log" }
}
```

`before-show`、`shown` 及 `restored` 检查原窗口命令区域和实际控件绘制，撤销后与原图逐像素核对。业务项收到点击后允许该项本身保持高亮，其余区域不得改变。还核对旧鼠标与辅助入口、角色错配、按下换肤、恢复原键及主视图镜像时恢复系统边框。

## 完整本机皮肤

使用上面的独立 Win32 构建命令，在新目录将选项换成 `-DWMS_COMPLETE_FIXTURE=ON`，分别运行 `--player`、`--eq` 和 `--playlist`。生成器限定本机已核对摘要的 Revert.wmz，在私有构建目录生成资源，禁止分发该目录。三个视图均经 wms_prepare.py 注册。原 netgen.js 不改，测试副本额外观察按钮回调、音量面板及子视图偏好。discover_views 从主视图的原始按钮与脚本配对两个子视图，再通过 bind_toggle 登记。check-discovery.py 单独检查改名、子窗在前和关闭目标错配。测试副本在原加载脚本前写入两个打开偏好，使用 restore_owned 和独立的 WmsOwnedRequest 验证 restored-pair=1、撤销旧回调和 stale-after-rebind=0。脚本返回后，若没有原生视图打开，由宿主为该请求创建所属窗口和控件。每个视图先用红灯关闭，再重开、撤销并使用原关闭键。检查四次 owned-cycle、快速反向操作 pending-open-cancelled=1 以及主窗音量面板。运行包只包含桥接工具和宿主头文件。

后两个选项以完整主题在所属窗内分别首载均衡器和播放列表。生成时只给当前首视图添加关闭通知。先检查红灯接管、按压中刷新和原脚本写入的关闭偏好，再重建窗口和控件，撤销后通过原按钮关闭。每份日志应有两次 `stale=0 close=1 restored=1 owner=1`，各有一次关闭请求。外层窗口由测试宿主创建，独立播放器内的开窗仍需另验。

### 高 DPI 检查

在隔离运行器的 SkinLayoutProbe.exe 路径后加上 --per-monitor，再传原有视图参数。该开关仅在测试进程内启用 Per Monitor V2。用映射夹具的 --per-monitor --player 检查双键实际宽度、禁用列表、紧凑交还与删除重建。完整皮肤的 --per-monitor --eq 检查单键所属窗。以实际窗口 DPI 为准。144 DPI 时每键应为 30 像素，图像边长为 18 像素。TB_GETMAXSIZE 只表示总宽，必须同时检查 TB_GETITEMRECT。原生图标模式应保留 MSAA 名称和默认操作，使用基础夹具核对。
