# Qt 标题首次显示检查

从 `demos/window-styler` 运行。两个检查需要 Windows Graphics Capture 所在的交互桌面，均只针对本次启动的测试窗口。不要在已有 Qt Creator 实例中加载测试插件。脚本会在已有实例运行时退出。

```powershell
$release = '../../out/title-layout-current-x64/Release'
./research/composition-check/check-qt.ps1 -Build out/composition-check -Release $release -QtBin C:/Qt/6.11.1/msvc2022_64/bin -FirstExpose
python -B research/qt-installed-dock/capture-installed.py --application C:/Qt/Tools/QtCreator/bin/qtcreator.exe --release $release --plugin-build out/qt-title-kits/installed-check --first-expose
```

分别使用本目录的 QtTitleCapture 和相邻 qt-installed-dock 的 DockCapture 构建目标。安装版使用临时空配置，插件目录仅对新进程有效。检查结束后关闭该实例。测试插件只在自身 UI 线程拦截激活，未在其他进程安装钩子。

- 自建窗省略 `-FirstExpose` 仅检查已显示的窗口。`-OwnedOnly` 可单独选所属窗。`-BeforeOwned` 是主窗先开始采集的独立对照，不能与 `-FirstExpose` 混用。
- 安装版使用 `--first-expose` 要求采集在浮动标题首次绘制前启动。`--settled` 只检查稳定后的画面。程序在内存中短暂保留空白测试主窗的绘制缓冲区，浮窗位置确定后只比较同一标题区域。只有与主窗不透明底图逐像素相等的初始画面可单列为宿主帧。不能从后续样本补推先前未分类的帧。
- 两种检查都按送达顺序验证。原生位图和边界数据仅用于核对画面，布局由 Qt 管理。检查未保存用户画面，不随运行包分发。结论限于采集到的帧，不能排除未送达画面的异常。
