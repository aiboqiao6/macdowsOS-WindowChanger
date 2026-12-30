# UltraWinToolbars 11.1 标题接入

## 浮动工具栏

独立 WinForms 宿主使用本机安装的 Infragistics2.Shared、Infragistics2.Win 和 Infragistics2.Win.UltraWinToolbars 11.1。只在构建和隔离检查目录中使用这三项引用。应用和安装目录不受修改。

在 window-styler 目录中，对启用 Windows Forms 的构建设置 `-DSTYLER_ULTRA_TOOLBARS_DIR=<引用目录>`，生成 Release 的 ControllerTestHost、WindowStyleHost、MacdowsStyleHook 和 IsolatedDesktopRunner。也可将 `-UltraToolbarsDirectory` 传给 build.ps1。运行下面的命令，按需要替换构建目录。

```powershell
./research/ultra-title/check.ps1 -Build out/title-layout-wpf-Win32
```

默认使用仅含四边停靠区的派生表单，检查仅浮窗受管。加 `-WithOwner` 使用标准 Form，同时核对主窗与重开浮窗两份接管、暂停和交还，跳过独立嵌入检查。

默认先在非活动桌面启动控制器，再启动只引用厂商程序集的应用。它在主窗 Show 返回后立即将工具栏浮动，不等待消息循环。框架绘制过滤器记录每个新浮窗第一次绘制标题时的左灯、原关闭键和控制器标记。暂停后再次打开应显示原关闭键。启动桥的注册结果和窗口实际首绘分别记录。加上 `-Existing` 可以单独核对先开浮窗再启控制器的场景。

默认脚本还在另一个非活动桌面上启动独立接入的程序。它引用构建产出的 MacdowsFormsManaged 程序集，在显示窗口前创建 `new Macdows.WinFormsInline.UltraFloatingTitle(manager)`，并在管理器所属的 UI 线程上释放它。两个入口选其一。

检查按下后切换皮肤、关闭权限变化、快速自定义入口、原关闭回调、重开产生的新浮窗及撤销。点击点只在测试里从已经排好的元素读取，运行时由框架 GridBagLayoutManager 排列控件。测试只修改私有 UI 线程的按键状态并在发送消息后恢复，不占用桌面鼠标。日志在 out/ultra-kit 下的独立运行目录里。

浮窗分支只处理带原关闭动作的标准浮动工具栏。主菜单、无关闭命令的工具栏及不同标题子树保持原状。Ribbon 主窗由下方的独立分支处理。

## Ribbon 圆角主窗

[主窗示例](Ribbon.cs)使用相同构建目录。快速访问按钮真正执行时还需要本机的 Infragistics2.Win.Misc.v11.1.dll。测试脚本只把该文件复制到独立运行目录，发布包不含厂商运行库。

```powershell
./research/ultra-title/check-ribbon.ps1 -Build out/title-layout-wpf-Win32 -Existing
```

默认运行控制器与宿主直接接入两条路径。`-Existing` 指定先显示 Ribbon 再启动控制器。去掉它可单独调查新进程启动时机。加 `-ControllerOnly` 或 `-EmbeddedOnly` 可限制范围。所有测试均在非活动桌面运行。系统同步注册失败时，打开已有窗口的结果不能证明新进程首帧。

独立宿主在 Form.Show 前创建 UltraRibbonTitle，普通与镜像窗均核对物理左缘、首绘、原键、原快速访问命令、换布局时取消旧按压、最小化、最大化、还原、帮助、关闭否决和撤销。样本还来回切换 Standard 和 RoundedFixed，接入代码不设置样式。控制器样本只引用原厂程序集，检查标题登记与暂停恢复。新进程模式还记录同步接管标记与时机，并要求第一次绘制时红灯在最左且原键已停用并移出标题。已有窗口在控制器启动前已绘制，只检查接管后的行为。

## Standard 外框的 Ribbon 主窗

Office2010 的普通可缩放顶层窗使用 Standard、可见 Ribbon 和 FileMenuStyle.None 时，控制器可以在首次显示前或窗口已经打开时将标题交给已有 Ribbon。先绑定创建回调，随后关玻璃，再切换到 StandardWithRibbon，以保留原窗口句柄。撤销按相反顺序恢复。适配器不依赖样本应用名。

```powershell
./research/ultra-title/check-ribbon.ps1 -Build out/title-layout-wpf-Win32 -Standard
./research/ultra-title/check-installed.ps1 -Build out/title-layout-wpf-Win32 -Application "$env:ProgramFiles/Microsoft Office/root/vfs/ProgramFilesX86/Microsoft Office/Office16/DCF/SPREADSHEETCOMPARE.EXE"
```

两条命令都支持 `-Existing`，使控制器接管已经显示的主窗。第一条加 `-Existing -ControllerOnly` 检查可见窗交接期间的首次标题绘制、句柄、可见性和业务命令。第二条加 `-Existing` 时，先打印未接管的安装版主窗，再用同一窗口句柄核对接管与交还。

第一条在独立宿主验证首绘、物理左缘、命令、重建和撤销。可以加 `-ControllerOnly` 或 `-EmbeddedOnly` 分开运行，后者包括镜像窗。第二条只在专用非活动桌面打开本机已记录版本的空白实例。测试通过 OBJID_TITLEBAR 取得当前按钮，用各灯自己的默认动作执行还原、最大化和最小化，系统命令仅用于从最小化恢复。换布局或撤销后再次调用旧按钮，检查它们已失效。加上 `-Close` 时只核对当前灯组，并用红灯关闭新的空白实例。打印结果仅用于核对灯的顺序和位置，测试不移动桌面鼠标。安装版通过辅助功能调用命令和独立宿主按下、松开的结果分别记录。日志与截图保存在 out/ultra-kit/frame-check1 目录。

[调用方清单脚本](read-roles.ps1)使用 PowerShell 7.5 和原有 installed-toolbars.json，按已记录的文件摘要检查窗体、管理器、停靠区字段与直接调用，不加载目标程序集。未出现的运行时扩展不能由静态结果推断。

```powershell
./research/ultra-title/read-roles.ps1 -Inventory out/ultra-kit/installed-toolbars.json -OutputFile out/ultra-kit/roles.json
```

安装版检查加 `-Dialogs` 时，使用空白实例的 Compare Files 和 Options 两个工具栏命令。检查独立的固定表单与分组选项表单、主窗三灯停用、键盘菜单选中红灯关闭和主窗恢复。只核对控件类型和数量，不选文件或写入选项。此模式不能与 `-Close` 同用。

单独使用 `-Progress` 时，脚本要求没有现存 Excel 实例，并核对项目既有空白工作簿的摘要。在隔离目录创建两个副本，由原比较窗的两个路径框接收并读回文件名，随后执行原比较按钮。核对无控制框的所属状态窗、主窗会话及三灯恢复。该模式不使用 Office 浏览器，不判断比较内容。调用清单中的 formCalls 只列直接构造及显示调用。

单独使用 `-Protected` 时，沿用 `-Progress` 的空白输入和隔离桌面。左边的临时工作簿使用随机生成的一次性打开密码。脚本需要 Python 和 msoffcrypto-tool，可在 demos/window-styler 目录用 `python -m pip install --only-binary=:all: --target out/ultra-kit/protected-fixture1/lib msoffcrypto-tool==6.1.2` 安装到测试目录。驱动按顺序处理状态窗所属的系统提示与密码表单，检查原按钮、受保护输入框和主题刷新后的单红灯，通过红灯逐窗取消。不会读取输入框的值或提交密码。只有系统提示时不计为通过。

单独使用 `-About` 时只在隔离空白实例中调用原工具栏保留的 About 辅助操作。该项在此版本中隐藏，未启用或显示它。核对单关闭子窗的换肤、灯组左缘、原确定按钮和主窗恢复。使用 Win32 构建目录。
