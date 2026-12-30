# WPF 四键组安装版检查

独立宿主使用 `wpf_group_title`。运行 `check.ps1 -Component` 时提供控件的程序集限定类型名和宿主路径，附加 `-Inspect` 可以单独查看原控件的辅助功能标识。已安装的 Windows Performance Analyzer 在没有任务栏服务的桌面上会在初始化阶段退出，因此实窗检查只在有正常任务栏时使用。

以下示例在 x64 Visual Studio 开发者 PowerShell 7 中从 `demos/window-styler` 执行。测试窗口会短暂显示。使用由作业对象管理的新进程，控制器仅对该 PID 生效。样本使用进程内私有日志，只写入三个自建标记，文件名可能出现在查看器的最近文件中。运行前确保当前构建已生成 `InstalledWindowProbe` 和 `ControllerTestHost`。

```powershell
$bin = (Resolve-Path ../../out/title-layout-current-x64/Release).Path
$app = (Resolve-Path "${env:ProgramFiles(x86)}/Windows Kits/10/Windows Performance Toolkit/wpa.exe").Path
if (Get-Process wpa,WindowStyler,WindowChangerUI,ControllerTestHost -ErrorAction SilentlyContinue) { throw '已有程序正在运行' }
$run = (New-Item -ItemType Directory -Path ("out/wpf-title-" + [guid]::NewGuid().ToString("N"))).FullName
& cl.exe /nologo /O2 /EHsc /std:c++17 "/Fo$run/sample.obj" "/Fe$run/sample.exe" research/wpf-group-title/sample.cpp advapi32.lib
if ($LASTEXITCODE) { throw '构建样本程序失败' }
& "$run/sample.exe" "$run/title.etl"
if ($LASTEXITCODE) { throw '写入样本失败' }
& "$bin/InstalledWindowProbe.exe" "$bin/ControllerTestHost.exe" --active-root --require-pre-show --exercise-wpf-group-menu --observe-ms 9000 WpfDocument $app ('"' + $run + '\title.etl"') *> "$run/document.log"
if ($LASTEXITCODE) { throw "查看 $run/document.log" }
```

只验证启动窗时，使用 `--exercise-wpf-group` 并将最后一个参数设为空字符串。三列主窗检查要求额外的菜单按钮仍能命中并支持调用，检查器不会按位置调用它。窗口加载期间已经销毁的启动窗须在显示时收到有效的布局读数。仍存活的主窗须通过三灯命中、原键退场、最大化、还原与撤销。应用必须正常退出。显示事件不代表每一帧的合成结果。

## 内嵌 PlatformUI 单视图

将上述命令中的 `--exercise-wpf-group-menu` 换成 `--exercise-wpf-view`。使用带任务栏的活动桌面，先确认没有已有实例。检查器要求新进程主窗只有一个可操作的窗口位置菜单。通过该菜单浮动视图，在所属浮窗核对首显布局、两灯和原菜单命中，调用绿灯最大化及还原，再通过原菜单停靠。查到浮窗后，即使布局检查失败也会尝试停靠。最终日志须含 `readyAtShow=1 roundTrip=1 docked=1 mainUnchanged=1` 与 `failures=0`。测试文档路径可能出现在应用最近文件中。
