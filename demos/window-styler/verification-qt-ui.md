# Qt Quick 前端验证（2026-11-23）

前端技术与视觉参考用户指定的上级目录 `D:/DEV/macdowsOS tool UI/macdowsOS tool UI/`：Qt 6.11.1、Qt Quick / QML、Quick Controls Basic，浅灰材质侧栏、白色圆角卡片、蓝色选中态、左上角三色窗口按钮。规则页结构继续保留全局规则、应用规则、窗口和设置。

## 实现

- `WindowStyler.exe` 是原生托盘控制器，打开设置时按需启动独立的 `WindowChangerUI.exe`。Qt 界面通过窗口消息接收状态快照并提交命令与规则；界面中没有重新实现注入器。
- 生产控制器不创建旧 Win32 页面控件，不链接或加载 Qt。关闭界面后退出前端进程，接管继续生效；再次从托盘打开会重新启动 Qt 前端。
- 主前端使用 x64 Qt SDK。x86 控制器与辅助进程共用运行包根目录的 x64 界面，无需安装 x86 Qt。
- 仅使用 Basic 样式，不部署其他 Qt Controls 风格；不使用桌面采样、模糊着色器、WebView、.NET UI、持续动画或界面轮询。页面与状态更新由用户操作和后端事件驱动。
- 三色按钮支持关闭、最小化和最大化/还原；标题区支持系统拖动与双击最大化，边缘支持系统缩放。

## 验证结果

- x64 完整 CTest：**12/12 通过**，35.09 秒。
- x86 完整 CTest：**11/11 通过**，29.62 秒。
- 打包后的 x64 后端 + x64 Qt 界面：**14 项生命周期检查通过**，Qt 场景内部 **10 项检查通过**。
- 打包后的 x86 后端 + x64 Qt 界面：**14 项生命周期检查通过**，Qt 场景内部 **10 项检查通过**。
- 运行包测试使用包内 Qt DLL、QML 模块与 qt.conf，验证规则增删、全局主题修改、实际目标进程 DWM 主题、前端关闭、托盘重新打开、正常 Qt 关闭退出整个进程，以及后端退出后的窗口还原。
- 四个页面已直接从生产使用的 QML 场景渲染为 PNG 并目视检查。主预览位于 `out/qt-package-test-x64/global.png`，其余为同目录的 rules/windows/settings.png。
- 测试控制器与生产使用相同源码和 Qt 前端选项，但使用 asInvoker 清单、独立设置命名空间与明确 fixture PID；不接管真实用户软件，也不改动真实用户启动任务。生产管理员入口已编译，但本轮未运行需要管理员权限的自启任务生命周期测试。

## 关闭 Qt 前端后的资源采样

两个本测试创建的窗口保持接管，先正常退出 Qt 界面，再采样后台控制器。CPU 是约 2 秒样本的进程 CPU 时间增量，不表示长期恒为零。下表不包含独立注入守护进程或目标窗口的资源。

| 场景 | 时长 | CPU 增量 | 后台控制器工作集 | 私有字节 | 后台加载 Qt |
| --- | --- | --- | --- | --- | --- |
| x64 后端 + x64 Qt 界面 | 2000 ms | 0 ms | 13.02 MiB | 2.03 MiB | 否 |
| x86 后端 + x64 Qt 界面 | 2000 ms | 0 ms | 11.96 MiB | 1.98 MiB | 否 |

原始数据与截图分别保存在 `out/qt-package-test-x64/` 和 `out/qt-package-test-x86/`。测试已通过进程模块枚举确认后台没有 Qt6Core.dll，并等待 Qt 前端进程真正退出。未测量 Qt 界面打开时的 GPU/内存峰值。

## 构建与运行包

默认需要 MSVC 2022 与 Qt 6.5+ 的 x64 Core/Gui/Qml/Quick/QuickControls2 模块（本次为 6.11.1）。CMake 可通过 CMAKE_PREFIX_PATH 定位，build.ps1 可使用 -QtRoot。当前机器默认位置为 C:/Qt/6.11.1/msvc2022_64。WinUI/Qt ABI 研究适配器仍未默认启用。

运行包：`out/WindowChanger-QtQuick-20261123.zip`。Qt DLL 与 QML 模块增加磁盘体积，但只由可退出的前端进程加载。解压后从根目录 WindowStyler.exe 启动，保留 WindowChangerUI.exe、Qt DLL、qml、platforms 和 x86 等运行目录。

通用注入的自绘标题栏边界、透明分层窗口限制和 DWM 材质限制仍见 universal-runtime.md；此次改动未增加软件专用适配。
