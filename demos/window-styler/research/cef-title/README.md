# CEF Views 标题宿主验证

本目录在独立进程内创建原生 Views 主窗和单关闭所属窗。默认用例只创建 Panel、BoxLayout 和 Button。CEF 85 的可选 BrowserView 用例使用内置离线内容。首次接管前已经存在窗口标题、菜单、业务按钮、可伸缩文档项及原系统命令组。接入使用 [cef-views-title.h](../../cef-views-title.h)，坐标读取只存在于隔离测试的观察及点击中。参考运行库见 [CEF 构建索引](https://cef-builds.spotifycdn.com/index.html)。不要在用户安装目录运行测试或替换其运行库。

## 构建

在 window-styler 目录使用匹配的 32 位 CEF 3.2785.1486.g8c4ba9f 或 85.3.13+gcd6cbe0。以下命令以 2785 为例。开发包只用 include，运行文件来自相同版本的独立 client 包。版本核对发生在初始化之前。测试仅加载同目录下的 CEF 运行库副本，核对平台和通用接口摘要，两者任一不一致都会停止。该旧版独立测试不提供沙箱启动器，禁止加载外部网页或用户配置。候选包只含头文件及接入说明。

```powershell
$kit = 'out/cef-kit'
$sdk = (Resolve-Path "$kit/cef-headers").Path
$rt = "$kit/cef_binary_3.2785.1486.g8c4ba9f_windows32_client/Release"
cmake -S research/cef-title -B "$kit/build" -G 'Visual Studio 17 2022' -A Win32 "-DCEF_ROOT=$sdk"
cmake --build "$kit/build" --config Release
Copy-Item "$kit/build/Release/CefViewsCaption.exe" "$rt/CefViewsCaption.exe"
$runner = '../../out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe'
$run = "$kit/title-" + (Get-Date -Format 'yyyyMMdd-HHmmssfff')
$env:TEMP = (New-Item -ItemType Directory -Path "$run/profile" -Force).FullName
$env:TMP = $env:TEMP
$env:LOCALAPPDATA = $env:TEMP
$env:APPDATA = $env:TEMP
$options = @('--disable-gpu','--disable-background-networking','--disable-extensions','--disable-component-update')
& $runner --inactive --timeout-ms 13000 --startup-desktop "$rt/CefViewsCaption.exe" @options *> "$run/plain.log"
& $runner --inactive --timeout-ms 13000 --startup-desktop "$rt/CefViewsCaption.exe" --rtl-test --force-ui-direction=rtl --lang=ar @options *> "$run/rtl.log"
```

使用独立的 PowerShell 进程运行以上命令。两轮分别验证物理两端的原生插入顺序。主窗绿灯两次点击应依次最大化、还原，黄灯最小化，原关闭确认保留。主题事件应补回被移除的灯、再次撤下原按钮，并仅取消灯上未结束的按压。松开前按下并放开 Shift，旧点击必须仍然无效。所属窗拒绝第一次关闭、第二次关闭自身。原菜单和帮助都用原生消息点击。控件尺寸、单次离屏颜色统计及首个可见布局只用于观察，不代表连续桌面合成、实体拖动或已安装浏览器的外框。

## CEF 85.3.13

使用构建索引中的 windows32 minimal 包，SHA-1 为 `f9b0f61b38af810c0183c722fe3542246f94ad58`。将上例的 `$kit` 指向独立的输出目录，`$sdk` 指向解压后的 SDK 根目录，`$rt` 指向其 Release 子目录。只在此隔离副本中用 `Copy-Item "$sdk/Resources/*" "$rt/" -Recurse` 放置资源。其余构建和启动步骤不变。宿主按 SDK 的引用计数和标签按钮签名编译，不能混用两个版本的二进制文件。

父级可能在插入按钮时重新应用主题。应先挂到原有横排，再设置字体、颜色和窗口操作，完成输入交接后才停用原按钮。旧版检查在两版普通和镜像各覆盖 40 项。三灯依次切换为单红灯、单黄灯、全部隐藏和恢复三灯。单灯仍在左缘，隐藏的灯不可直接调用，原键始终隐藏禁用。帮助和菜单可用。临时禁用最大化时绿灯拒绝点击，恢复后仍能最大化和还原。单次离屏采样只用于排查绘制问题。运行时自行建立的浏览器窗口是否提供原生标题行，仍需由对应宿主确认。

## 整组显隐及本机 CEF 85 副本

新增九项检查，覆盖按住红灯时禁用再启用原命令面板、隐藏后帮助键输入、按最新权限恢复、整行隐藏再显示、所属窗命令面板在首显前从隐藏恢复。宿主显隐操作后需在同一轮调用 `Refresh`。旧版镜像和本机 85 普通方向各通过 49 项。

先按上面的 85.3.13 步骤编译。以下命令在新的 PowerShell 进程运行，输出目录必须不存在。脚本核对本机记录中的运行库摘要，只复制界面依赖，创建低完整性临时配置。检查进程在加载 CEF 前降低自身完整性。使用非活动桌面，不加载业务应用、插件或外部网页。

```powershell
pwsh -NoProfile -File research/cef-title/check-local.ps1 -Inventory out/cef85/roles.json -Fixture out/cef85/build/Release/CefViewsCaption.exe -Runner ../../out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe -Output out/cef-panel1/runtime85-new
```

此检查覆盖本机库在独立宿主里的原生控件。实际程序仍须确认标题归属、命令和可写横排。

## 分组窗口命令

当最大化和还原按钮共享 controls 下的独立面板时，将 Title.groups[2] 和 Title.groups[3] 指向该面板。其他角色也可单独声明直接父面板。宿主在卸载前持有各组引用，在分组显隐、权限和主题事件中同步调用 Refresh。组不可用时仅对应的灯不可用。窗口原键仍全部隐藏并禁用。重新创建整个面板时先 Detach，按新的父子关系再次 Mount。

## 默认系统标题

在 window-styler 目录下使用上面的 85.3.13 Win32 构建。下例在非活动桌面先启动测试控制器，只有 CEF 宿主重定向到临时用户目录。控制器使用原有的测试作用域与启动桥。每次使用新的输出目录。

```powershell
$build = 'out/title-layout-wpf-Win32'
$release = (Resolve-Path "$build/Release").Path
pwsh -NoProfile -File research/cef-title/check-local.ps1 -Inventory out/cef85/roles.json -Fixture out/cef85/build/Release/CefViewsCaption.exe -Runner ../../out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe -Output out/cef85/native-auto-new -Native -Controller $release
```

仅保留 `-Native` 可查看原窗。验证显式加载与交还时，将 `-Controller $release` 换成 `-Adapter (Join-Path $release (Get-Content "$build/runtime-Release.txt" | Where-Object {$_ -like 'MacdowsMenuInline-*'}))`。自动入口 23 项，显式加载 27 项。还原可重建菜单，验证当前菜单的左端、顺序和功能。测试中的位置读取用于观察布局与点击正文帮助按钮。

## 带浏览器视图的默认外框

在上面的 CEF 85 命令加 `-Browser`，仍需 `-Native`，并使用新输出目录。测试将只包含标题和输入框的固定 data URL 交给原生 BrowserView，仅在低完整性非活动桌面使用单进程模式。无需业务程序或本机浏览器配置。旧版单进程运行库会提示代理解析器不可用。

在 CEF 85 命令中加入 `-Renamed` 可将同一份运行库复制为 `ViewsRuntime.dll`，保留内容摘要。测试验证进程内只有该副本，没有加载默认名称的模块。与 `-Native -Browser -Controller` 配合检查首显与页面重载，使用 `-Adapter` 时另验混合子窗回退和交还。此用例不调用定制发行版的私有接口。

控制器检查 27 项，含首显前同步接管、窗口命令切换、所属窗帮助按钮和页面重载后的浏览器身份。显式加载检查 32 项，另验混入普通控件时拒绝接管、移除后可接管与交还。测试客户端保留至 CEF 退出，关闭时先通知浏览器再释放视图。

## 固定图像与混排行

两套 SDK 都使用 C++20。普通方向 85.3.13 检查 12 DIP 图像、20 DIP 命令宽度、成组按钮替换和旧输入拒绝。旧版镜像方向在上述隔离运行命令中加入 `--rtl-test --mixed-test --force-ui-direction=rtl --lang=ar`。混排行将标题业务操作、关闭、最小化和最大化子组放在同一横排。验证双键变体互换、旧控件释放、子窗所有权、关闭否决和撤销。印刷采样在消息队列处理重绘后进行。
