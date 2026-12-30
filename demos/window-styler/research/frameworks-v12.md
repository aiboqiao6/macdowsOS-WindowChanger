# Chromium Views 原生外框

[当前观察工具](test-views-live.ps1)只读安装版的原生窗口命令容器。它使用隔离桌面、新配置目录和本地空白页面，不接管日常窗口。目标版本和结果见[验证记录](../../../VERIFICATION.md)。

在 demos/window-styler 中构建 InstalledWindowProbe 和 ControllerTestHost 后运行。输出目录必须尚未创建。默认观察标签窗，-App 切换为独立页面窗，-Maximized 请求最大化。

```powershell
./research/test-views-live.ps1 -BuildDirectory ../../out/title-layout-current-x64 -Browser $browser -OutputDirectory $newDirectory -App -Maximized
```

报告目录含 desktop.log、caps 下的 UIA 记录、summary.json 和独立的 profile。保留配置便于排查，不要将它发布进运行包。完整遍历仅表示在预算内读完了允许的分支。无法识别的角色记为 unknown，不能用位置补齐。按钮是否有面积、可聚焦、已启用和提供 Invoke 分别记录。脚本不会实际执行这些操作。

加 `-StatePair` 只在隔离桌面新建的唯一浏览器窗口上切换一次最大化并回到初始状态。每次都沿同一个窗口的标题分支读取按钮角色、UIA 运行时标识和可用能力。使用 `-App` 选择独立页面窗，`-Maximized` 指定从最大化开始。单独运行 `./research/read-views-pair.ps1 -Directory $newDirectory -Browser $browser` 可复核已有记录，传入与首次采集一致的窗口选项即可。面积与当前角色的差异单列，不推断能否调用命令。

[探针](views-probe/probe.cpp)只沿 BrowserRootView、NonClientView、BrowserFrameViewWin 和 BrowserCaptionButtonContainer 检查 WindowsCaptionButton。不会进入页面或将标签关闭键纳入窗口命令。标题图标和文字只做同级计数。UIA 数据不能证明宿主开放可写布局，不能用来给灯组定位。

## 历史实验

[旧版记录](../compatibility-v12-2026-11-01.md)中的位置改写和绘制替换已移除。过去曾出现最大化后标签消失、撤销保留错误位置和重复挂钩的问题。旧实验截图和线程注册记录只保留作问题线索。当前研究构建只生成 ViewsCaptionProbe，不再构建旧挂钩 DLL。
