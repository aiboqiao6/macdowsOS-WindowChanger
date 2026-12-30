# 通用进程内后端 SDK v1

`../adapter-api.h` 定义固定大小的 C ABI。控制器只负责架构/权限、GUI 线程注入、生命周期和回滚；后端负责对应渲染能力的原控件树。默认分派不读取程序名、路径或产品版本，不以报告中的 Framework 名称决定选择。

```ini
[Adapters]
Ids=300,301
[Adapter300]
Name=Semantic command tree
ExistingTitle=1
AnyWindow=1
ModuleExports=ToolkitGetRoot,ToolkitGetVersion
File=ToolkitBackend.dll
[Adapter301]
Name=Child HWND tree
ExistingTitle=1
ChildClass=ToolkitContentBridge
RequiredModules=ToolkitRuntime.dll
File=ToolkitTreeBackend.dll
```

ID 为 256–65535，255 是 Automatic。可用 Class、ClassPrefix、ChildClass、RequiredProperty 约束结构；AnyWindow=1 必须同时带运行时能力约束。RequiredModules 为 AND，ModulesAny 为 OR，ModuleExports 要求同一个已加载模块导出所列全部符号。File 只能是同目录 DLL。QtVersion 在加载 Qt 插件前检查已加载 qVersion，不能为探测加载缺失的框架运行时。

Automatic 在目标 GUI 线程依注册顺序检查结构和运行时，再调用只读 `MacdowsTitleLayoutProbeV1`。Probe 拒绝后尝试下一个；返回 ERROR_RETRY 时由控制器限时重试，不能阻塞目标消息循环。首个成功 Probe 决定后端。Attach 失败必须回滚并终止本次选择；禁止在部分修改的树上继续尝试其他后端。所有后端拒绝时保持窗口原样，不退回覆盖层或额外标题行。Framework 字段保留作描述，不参与路由。

导出 `MacdowsTitleLayoutProbeV1` 和 `MacdowsTitleLayoutAttachV1`，支持 x86 stdcall 装饰名。后端必须与目标位数、已验证的运行时 ABI 相符。版本约束针对框架 ABI；不能用应用名称、私有业务控件名或某个宿主的对象偏移代替通用布局发现。

定位原按钮的系统命令和共同容器。在原标题布局插入新的最左侧布局项，再隐藏并禁用原按钮。保存原属性值、绑定和可见性供撤销使用。禁止按坐标放置三灯。

成功设置 OwnerProperty=owner、AdapterProperty=实际 adapterId，InlineProperty 标记内嵌类型。异步布局完成后 QueryMessage 才返回 Acknowledged；DLL 已加载或 Probe 成功不能代替绘制确认。DetachMessage 只接受同一 owner，恢复后返回 Acknowledged；嵌套命令或尚未完成还原返回 TransitionBusy。DiagnosticMessage 只返回标量，不跨进程传递 C++ 指针。

需要支持排队还原的适配器可参考 [AdapterOwnerWatch](../adapter-owner-watch.h)。每次接管向 OwnerLeaseProperty 发布新的非零标识，结束时只移除自己的标识。同步 DetachMessage 若带有非零标识，必须匹配本次接管。同步调用返回 TransitionBusy 或没有及时应答时，控制器可投递一次 QueuedDetachMessage。窗口线程核对 wParam 为当前 owner、lParam 为本次非零标识，再在安全时机还原。嵌套操作中只记录请求，最外层操作返回时继续，不启动重试循环。未登记标识的适配器没有延后投递能力。托管适配器参考 [ManagedRestore](../managed-restore.cs)，在 UI 线程发布标识并在重排结束时调用 EndEdit。更换句柄前调用 Unpublish，新句柄重新取得授权后再调用 Publish。

在正确 GUI 线程安装和移除回调。监测 owner HWND/进程和原树销毁，所有者退出时恢复；生命周期计时器不用于窗口定位。操作尊重原窗口的禁用状态。恢复后 DLL 可能仍被系统固定映射，不能覆盖已加载版本，构建使用内容哈希文件名。

`reject-probe-adapter.cpp` 是只读拒绝夹具。布局实现见 `qt-inline.cpp` 和 `wpf-inline.cs`。

```powershell
cmake -S sdk -B sdk-build -A x64
cmake --build sdk-build --config Release
```

每个后端仍须按实际 HWND 验证首次画面、稳定画面、最大化/还原、按钮输入和撤销，并检查客户区右侧/底部。通用协议并不意味着所有未知渲染树都已覆盖。
