# macdowsOS WindowChanger · 原标题栏接管

构建入口、依赖和双架构打包步骤见[主项目说明](../../README.md)。全局、进程和窗口类规则由控制器统一调度。所有内置适配器按架构和可用依赖默认启用，外部 SDK 适配器继续遵循各自的接口约定。

- [运行包说明](universal-runtime.md) 包含构建、操作和手动验证方法。
- [待办](../../TODO.md) 记录验收条件、当前进度和证据。
- [现场报告](out/device-1225/panels/owner-report.md) 分开统计绑定标记和替代按钮结构。

## 通用留位

- 可见的普通三键系统标题可由 301 自动匹配。带原生菜单时须先核验菜单结构和命令编号。接管时借用业务菜单，解除时恢复。控制器先核验 USER32 实际标题、按钮命中及非客户区，预排左侧三灯和标题，停用旧键后提交整行。无订阅模式下可从窗口列表显式接管后开的窗口。
- Electron 由可信顶层渲染器提供稳定槽位，首子项为全宽、无左内边距、单行 Flex 的 `header` 或 `[role=banner]`。正常流中需有独立的 Flex 命令组，标题声明 `app-region:drag`，命令组及业务按钮声明 `app-region:no-drag`。关闭、最小化、最大化或还原各一个按钮，使用中英文可访问名称、title 或 data-action。允许另有标题、导航与工具。原生覆盖层应由宿主关闭。

```js
import {installElectronTitle} from './dom-title-layout.mjs';
const title = installElectronTitle(renderer, () => document.querySelector('main'), {
  kind: 'reserved', methods: ['render', 'layout']
});
// 在宿主销毁时调用 title.dispose()。
```

普通 header 可使用默认识别。显式 reserved 还接受 `[data-window-titlebar]`。填写宿主真正提交标题的同步方法名，布局改变时由这些方法同步更新。原节点保留在原树，空间不足、布局重叠或角色冲突时恢复。示例见 [reserved.html](research/electron-fixture/reserved.html)。

## 布局适配流程

1. 控制器用窗口事件发现候选，按目标位数和已加载的框架选择适配器。
2. 自动模式直接调用内置适配器，由适配器在目标 GUI 线程定位原控件并接管。首次显示后仍可接管已就绪的窗口。
3. 标题布局、控件生命周期和窗口状态事件触发适配器更新。应用继续管理原标题内的其他控件。
4. 显式还原或接管进程退出时，适配器撤销标题布局修改与实例回调，恢复原控制组。

新增适配器的接口和注册格式见 [SDK](sdk/README.md)。[FluentAvalonia 适配器](research/avalonia-adapter/README.md) 与 WinUI 3 自绘 Grid 在 x64 默认构建中启用。正式包支持范围由包内 `runtime-manifest.json` 和两个架构目录中的 `adapters.ini` 给出。
