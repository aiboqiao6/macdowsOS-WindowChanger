# 通用入口验证记录

## 标题按钮配色随窗口可用状态更新

修订 ee94f585ab2d 在原窗口处理启用或禁用消息之后立即绘制当前已确认的标题布局。窗口禁用时清除按钮悬停状态。布局尚待重新核对时沿用现有布局更新队列。

x64 活动隔离桌面中的自绘标题夹具通过 9 项检查。状态切换后直接读取屏幕像素和命中，未先处理排队的重绘消息。禁用时三灯为灰色且不响应相应命令，重新启用后恢复配色和命中。右侧旧关闭位置仍被拦截，撤销后恢复。基线的红灯在两次切换后均保留上一次状态的颜色，基线黄色期望值另有偏差，已按生产配色纠正。两次均恢复原输入桌面。此次用 EnableWindow 触发状态变化，未测试实际应用的模态循环或全部过渡帧。[基线日志](out/startup-coverage/caption-enabled-colors/baseline-x64.log) · [修复后日志](out/startup-coverage/caption-enabled-colors/updated-x64.log)

## 窗口禁用时的标题按钮输入

修订 f496510346fa 在独立标题表面准备转发鼠标消息时检查所属窗口是否启用。禁用时停止转发按钮按下、释放、双击、移动和离开消息，保留当前遮罩布局。重新启用后由同一表面继续转发。

活动隔离桌面的 x64 基线在禁用时仍转发了四条受测消息。修复后的 Win32 夹具在启用、禁用和重新启用状态下分别转发 4、0、4 条，两次均恢复原输入桌面。这项检查验证消息转发，未采集实际模态对话框或禁用配色。[基线日志](out/startup-coverage/disabled-caption-input/baseline-x64.log) · [修复后日志](out/startup-coverage/disabled-caption-input/updated-Win32.log)

## 已注入标题表面随窗口解除遮蔽

修订 a3a4d1e261b7 在重绘时先核对按钮表面的所属窗口和 DWM 遮蔽状态。表面随窗口遮蔽时保留有效提交，普通标题重绘直接复用这些像素。无法确认表面也处于遮蔽状态时保持隐藏。

x64 活动隔离桌面的定向夹具验证了实际屏幕像素。旧版在遮蔽时提交新像素会主动隐藏表面，解除遮蔽时仍无法显示。修复后 4 项检查通过，遮蔽期间没有泄露新像素，解除后可在没有额外提交的情况下读取最新像素。两次均恢复原输入桌面。夹具验证独立标题表面，实际应用虚拟桌面切换和逐帧连续性仍待验证。[基线日志](out/startup-coverage/runtime-cloak-repaint/baseline-x64.log) · [修复后日志](out/startup-coverage/runtime-cloak-repaint/updated-x64.log)

## 解除 DWM 遮蔽后的窗口接管

控制器订阅 `EVENT_OBJECT_UNCLOAKED`。目标顶层窗口可以始终带有 `WS_VISIBLE`，解除遮蔽时也能触发接管。此事件复用原有发现队列，已接管窗口保留现有租约。两种架构的控制器均已构建，钩子修订仍为 1ae7b4515e34。[Windows 事件说明](https://learn.microsoft.com/en-us/windows/win32/winauto/event-constants)

在 x64 活动隔离桌面中，基线窗口解除遮蔽时只收到一次解除遮蔽事件，未收到显示、前台或结束最小化事件，4.5 秒观察期内未接管。修改后定向夹具通过 13 项检查，从请求解除遮蔽到观察到样式提交共 219 毫秒，覆盖原标题行物理最左侧的三枚按钮命中、原右侧关闭位置拦截、再次解除遮蔽后沿用原租约、另一扇遮蔽窗口保持原状态，以及撤销后的客户区尺寸和原关闭位置。两轮均恢复原输入桌面。夹具使用应用设置的 DWM 遮蔽，尚未验证虚拟桌面切换和解除遮蔽的合成首帧。[基线日志](out/startup-coverage/dwm-uncloak-discovery/baseline-x64.log) · [修复后日志](out/startup-coverage/dwm-uncloak-discovery/updated-x64.log)

可在独立输入桌面用 `ControllerLifecycleTests --uncloak <ControllerTestHost.exe>` 单独运行该路径。

## 原生竖向滚动条切换时固定左缘

修订 1ae7b4515e34 从原生标题行边距中扣除仅在客户区旁占位的竖向滚动条，并以物理坐标更新镜像窗口的区域。在 x64 活动隔离桌面中，普通与镜像标题分别在左侧和右侧切换滚动条，共通过 28 项定向检查。三枚按钮命中始终位于同一物理左侧起点，滚动条命中和客户区保持，撤销后回到原布局。用例正常退出并恢复原输入桌面。x64 与 Win32 运行包均已构建。

前一修订的整组几何测试在镜像窗口切换滚动条时停止，也记录了一项历史上已出现的隐藏首显失败。本次只验证滚动条路径，保留原失败记录。[定向验证](out/startup-coverage/native-scrollbar-caption/x64-frame-geometry.log) · [初次几何测试](out/vs-universal-x64/native-scrollbar-left-caption.log)

## 启动接管通知尚未送达时的全部还原

修订 f1c7a3fd4738 停止启动接管时先撤下本会话的策略和钩子，沿用原监视范围收录已接管、尚未收到登记通知的顶层窗口，再清空监视范围。x64 私有输入桌面的真实接管夹具通过 6 项检查，覆盖尚未登记的租约、无关会话停止时的隔离、全部还原后移除租约以及原客户区尺寸。现有会话策略隔离用例另通过 9 项检查。夹具正常退出并恢复原输入桌面。x64 与 Win32 Release 均已构建，本轮定向运行验证使用 x64。[恢复日志](out/startup-coverage/restore-pending-adoption/x64-first-run.log) · [会话隔离日志](out/startup-coverage/restore-pending-adoption/session-isolation-x64.log)

## 最左侧标题按钮与探测开销

修订 9c71f43f19c0 复用同一次原生标题检查中已核验的采样点，仍逐像素核验其余位置。左侧保留 DPI 缩放边距，既有单像素控件与按钮冲突时保留原标题。x64 与 Win32 最终 Release 夹具各通过 211 项断言，覆盖原生与自绘标题、原按钮拦截、现有客户区、移动、缩放及撤销。144 DPI 原生夹具的首次显示探测从 20,632 次降至 20,332 次。首绘新增控件用例保持 3,950 次。x64 的 CTest 一轮超过 30 秒上限，随后同一二进制在独立运行中完成全部断言。[x64 最终结果](out/vs-universal-x64/native-sampled-points-final-9c71f43f19c0-direct.log) · [Win32 最终结果](out/vs-universal-Win32/native-sampled-points-check.log) · [x64 超时记录](out/vs-universal-x64/native-sampled-points-final-9c71f43f19c0.log)

已显示的 144 DPI 原生窗口在私有桌面接管后，三灯中心位于原窗口左缘向内 38、68、98 像素。旧关闭区改为边框命中，最大化、还原、最小化与撤销均通过。含三轮标题扫描共记录 60,996 次宿主标题探测，另有一次诊断命中。第二轮在框架提交后，第三轮由 DWM 非客户区渲染状态通知触发的实际布局回调发起。保留该回调的校验以识别应用重新排版；连续 40 次客户区重绘及同位置悬停均未增加标题探测。此结果覆盖原生夹具，常规桌面的实机首帧与整体占用仍待验收。[可见窗口和消息诊断](out/startup-coverage/visible-native-dirty-diagnostic/source-flags.log)

## IExpress 与系统信息实机验证

修订 9c71f43f19c0 用 x64 在私有桌面分别启动一次 IExpress 和系统信息。两个程序的主对话框均在首次显示通知时已由正确载荷接管，随后达到标题渲染就绪，两扇窗口均通过解除接管检查。系统信息在 144 DPI 下，距窗口顶部 18 像素的水平采样记录到左边缘向内 18、36、63 像素分别命中关闭、最小化和最大化，右侧同一行保留标题拖动命中。2 秒空闲观测期间，应用进程树和控制器的 CPU 计时增量及标题重绘均为 0，DWM 计数增量为 31.25 毫秒。系统信息正常退出，IExpress 未在关闭观察期内正常退出。两次均为消息和元数据观测，合成首帧仍待验证。[IExpress 日志](out/startup-coverage/iexpress-native-9c71f43f19c0/probe.log) · [系统信息日志](out/startup-coverage/msinfo32-native-9c71f43f19c0/probe.log)

系统信息的独立合成采集保留 3 幅可归属到主窗口的标题图像，第一幅已显示左侧红黄绿三灯。以窗口左上角为原点，三幅图的填充色像素范围完全一致，分别为 x=30–45、60–75、90–105，y=20–35。两个采集批次各合并了一个合成更新，严格 startup 判据未通过。未观察到任何归属明确且缺少三灯的帧，无法判断未捕获的更新。窗口正常关闭，原输入桌面已恢复。[采集日志](out/startup-coverage/msinfo32-caption-9c71f43f19c0/capture.log) · [逐帧账本](out/startup-coverage/msinfo32-caption-9c71f43f19c0/frames/caption-frames.jsonl) · [配色像素范围](out/startup-coverage/msinfo32-caption-9c71f43f19c0/button-pixel-extents.json)

### IExpress 单关闭标题的合成采集

实机窗口声明关闭命令，无最小化和最大化样式位。保存的七帧全部在原标题左侧 x=32–45、y=22–34 检出相同的 118 个红灯填充色像素，未检出黄、绿填充色。现有合成验收要求三个按钮，七帧均未通过该判定。新增的采集记录指出，一批合并更新的脏区与主窗口标题裁片相交，仍保留严格启动失败。验证期间预分配有界采样容器，合并批次记录采集和裁片读回的 QPC 计时。该变更仅在验证工具中，生产载荷仍为 9c71f43f19c0。IExpress 完成解除接管，未在正常关闭期限内退出，运行器清理了受控进程并恢复原输入桌面。[采集日志](out/startup-coverage/iexpress-caption-gap-9c71f43f19c0/capture.log) · [逐帧账本](out/startup-coverage/iexpress-caption-gap-9c71f43f19c0/frames/caption-frames.jsonl) · [配色像素范围](out/startup-coverage/iexpress-caption-gap-9c71f43f19c0/button-pixel-extents.json)

### IExpress 的 DPI 虚拟化像素验收

复核上一轮七张裁片，原生后端在红色关闭按钮之后绘制了两个灰色禁用按钮，三个填充区域像素数均为 118。失败发生在跨进程 DPI 坐标核对。验证器现在可以从匹配的物理窗口尺寸和应用逻辑窗口尺寸估算按钮绘制直径，在同一旧载荷 9c71f43f19c0 的定向试验中，96 逻辑 DPI 的 IExpress 按 18 物理像素验证，三张可归属合成标题帧均通过，合并、无效几何、遮挡均为 0。此次通过仅涉及实际标题像素，应用客户区内容和完整启动验收尚未完成。窗口成功解除接管，关闭观察仍未正常退出，运行器清理后恢复原输入桌面。[定向合成采集](out/startup-coverage/iexpress-caption-dpi-extent-9c71f43f19c0/capture.log) · [标题像素验收](out/startup-coverage/iexpress-caption-dpi-extent-9c71f43f19c0/frames/caption-pixels.json)

## 标题按钮新旧区域共用坐标

修订 27a22c5cf0b1 的命中检测与悬停复用同次读取的窗口原点判断左侧按钮和原按钮遮罩，省去有效布局下第二次 GetWindowRect。x64 自绘标题用例 51 项通过，覆盖固定左侧位置、右侧原按钮拦截、原应用控件、遮罩移动、窗口命令与撤销。x64 和 Win32 Release 均完成构建。这一轮沿用此前实机证据，未在新载荷上重新采集合成画面或 CPU 数据。[x64 定向验证](out/startup-coverage/caption-mask-origin/application-caption-x64.log)

### Java Swing 实机标题首显

本机 JDK 21.0.11 的 JConsole 在私有输入桌面的 SunAwtFrame 主窗口于首次显示通知前接管，核验 x64 载荷为 27a22c5cf0b1。首次可归属帧及后续共 11 帧均通过原标题行物理最左侧的按钮像素核验，缺失样式、合并更新、遮挡和无效几何均为 0。撤销、正常关闭和原输入桌面恢复通过。本次只核对标题，未检查客户区内容或应用启动完成。Paint 的已有首显示证据见 b064a488adee 记录，本轮未重复启动 Paint。[JConsole 采集](out/startup-coverage/jconsole-caption-27a22c5cf0b1/capture.log) · [标题像素账本](out/startup-coverage/jconsole-caption-27a22c5cf0b1/frames/caption-pixels.json)

### 自绘标题的精简按钮合成验收

修订 d05be29a902c 在局部绘制表面发布实际提交的按钮角色。合成验证核对每个角色的颜色、形状与紧凑位置，采集前后按钮角色必须一致。仅关闭、关闭加最大化两类布局通过了定向检查，要求存在的最大化按钮缺失时继续判失败。x64 窗口命中与元数据 53 项、像素形状 55 项通过，x64 与 Win32 Release 已构建。本轮证据来自窗口和像素夹具，尚未验证新的实机应用或完整启动。[定向日志](out/startup-coverage/compact-caption-role-proof/tests-x64.log)

### 精简标题的跨进程启动与合成画面

修订 d05be29a902c 在独立进程的关闭加最大化夹具上通过显示前接管和载荷身份核验。左侧采样找到关闭与最大化命中，右侧原命令区为边框，撤销后正常退出。1.5 秒静置期间窗口标题无新增绘制，应用作业和控制器的 CPU 计时增量为 0，DWM 计数增量为 109.375 毫秒。独立输入桌面的画面对照 57 项通过，覆盖仅关闭和关闭加最大化的实绘像素、遮盖旧按钮及撤销。启动合成采集的前台授权门槛两次失败，目标线程未恢复运行。以上分别证明独立进程启动的接管路径和已呈现按钮的合成画面，精简标题的完整启动逐帧仍待取证。所有输入桌面试验均恢复原桌面。[跨进程探针](out/startup-coverage/compact-caption-composition-d05be29a902c/transport.log) · [合成画面对照](out/startup-coverage/compact-caption-composition-d05be29a902c/active-composition-correct-desktop.log) · [启动采集限制](out/startup-coverage/compact-caption-composition-d05be29a902c/capture-started.log)

### 精简标题的首次合成帧

启动探针将背景放在隔离桌面最底层并禁止背景激活，应用按自身逻辑首次显示。探针在应用线程恢复前核对整个输出的背景，并保留全部合成更新的归属和像素判据。使用修订 d05be29a902c 的独立进程夹具在 144 DPI 下通过 3/3 个标题更新。三幅图相对窗口左上角的红灯填充范围均为 x=19–34、y=19–34，绿灯为 x=49–64、y=19–34。窗口没有最小化命令。未样式化、合并、遮挡和未归属均为 0。应用显示前已接管，撤销后正常退出并恢复原输入桌面。x64 测试载荷与发布包内容的 SHA-256 一致。此次覆盖精简标题首显，没有检查完整客户区、自然桌面启动或系统整体占用。[启动日志](out/startup-coverage/compact-caption-passive-backdrop-20261203-125634/capture.log) · [逐帧判定](out/startup-coverage/compact-caption-passive-backdrop-20261203-125634/frames/caption-pixels.json) · [左缘像素范围](out/startup-coverage/compact-caption-passive-backdrop-20261203-125634/frames/button-pixel-extents.json)

### Win32 原生主窗口与无标题对话框的首次合成帧

GDIBench 在 150% 缩放的隔离桌面启动，应用逻辑 DPI 为 96。主窗口和无标题原生对话框均在首次显示通知前接管，核对到与发布包 SHA-256 一致的 Win32 载荷 d05be29a902c。6 次合成更新包含 8 个标题样本，主窗口 6 个、对话框 2 个，全部通过像素判定。没有未样式化、合并或遮挡记录。另对保存的裁片核对窗口相对物理坐标，主窗口的红、黄、绿灯填充范围分别为 x=32–45、62–75、92–105，对话框的红灯为 x=25–37。两窗均撤销接管，程序正常退出，原输入桌面已恢复。此次覆盖标题合成像素，完整客户区与常规桌面启动不在取样范围内。[启动日志](out/startup-coverage/gdibench-passive-backdrop-d05be29a902c-20261203-130116/capture.log) · [标题像素判定](out/startup-coverage/gdibench-passive-backdrop-d05be29a902c-20261203-130116/frames/caption-pixels.json) · [左缘像素范围](out/startup-coverage/gdibench-passive-backdrop-d05be29a902c-20261203-130116/frames/button-pixel-extents.json)

### 原生工具窗的手动接管入口

设置页及原生列表现在纳入已通过接管检查、带原生标题样式和系统菜单的工具窗。已持有租约的工具窗继续显示还原入口。普通辅助弹窗仍不进入列表。x64 新增定向夹具通过 8 项检查，覆盖工具窗列入、辅助弹窗过滤、手动接管、物理左缘关闭命中、旧右侧命中停用及撤销。初次以通用静态控件创建的夹具没有原生关闭命中；最终夹具使用标准窗口过程并先验证原命令。测试后恢复了原输入桌面。x64 和 Win32 控制器均已构建，本轮未重复采集首帧。[定向验证](out/startup-coverage/native-tool-window-list-20261203/native-class.log)

### 16 个原生及自绘窗口的空闲开销

在同一独立输入桌面上，用 x64 控制器对 8 个原生和 8 个自绘窗口先取关闭接管的 10 秒基线，再接管同一批已显示窗口并取 10 秒稳态样本。16 个窗口均显示替换按钮且关闭命中位于原标题行物理左侧。接管用时 4.453 秒。稳态无新增标题提交，应用、控制器和还原宿主的 CPU 计时增量在两段均为 0。接管后应用私有内存增加 1,773,568 字节，控制器减少 57,344 字节，宿主增加 114,688 字节。还原全部租约、控制器退出及原桌面恢复均通过。

整机 CPU 忙碌比例分别为 29.0% 和 64.9%；未取得可归属的 DWM 计数，整机差值无法归因给注入。此次测量覆盖单一应用进程中的 16 个窗口，其他进程组合、GPU 开销和交互时资源消耗仍待验证。[运行日志](out/startup-coverage/mixed-visible-idle-scale-20261203/comparison.log) · [采样数据](out/startup-coverage/mixed-visible-idle-scale-20261203/comparison.json)

### 窗口叠放顺序与标题表面定位

修订 409325bb53fd 在宿主仅改变叠放顺序时复用标题表面和左缘补边的位置。窗口实际移动时，替换按钮和覆盖旧按钮的遮罩一起移动；窗口缩放时，左侧按钮继续固定在原来的左缘边距，右侧遮罩按新边界更新。Win32 自绘标题用例 55/55，新增检查确认连续 16 次叠放顺序更新触发 0 次标题表面主动定位，一次真实移动触发 1 次定位、0 次新增标题绘制。x64 和 Win32 Release 均已构建。本轮只核对定位消息、命中和绘制计数，未重做合成逐帧或整机占用采样。[定向验证](out/startup-coverage/surface-z-order-409325bb53fd/win32.log) · [双架构运行包](out/WindowChanger-left-caption-409325bb53fd)

### 关闭命令的禁用状态与标题缓存

修订 5dd8676b6792 在原位标题收到非客户区重绘时，核对最近一次成功绘制的关闭按钮状态。应用通过系统菜单禁用或启用关闭时，左侧按钮随下一次边框重绘变灰或恢复红色。禁用时关闭命中消失，右侧旧按钮仍被遮盖和停用。连续 8 次状态未变的边框重绘没有新增标题提交。x64 隔离输入桌面的自绘标题合成夹具通过 62 项，包含红灰两色的实际像素以及输入命中，并恢复了原输入桌面。x64 和 Win32 Release 均已构建，本轮合成验证使用 x64 夹具。[定向验证](out/startup-coverage/close-command-colors-5dd8676b6792/x64-composition.log) · [双架构运行包](out/WindowChanger-left-caption-5dd8676b6792)

### GraphEdit 原生主窗口的首次合成帧

本机 Windows SDK 的 x64 GraphEdit 使用修订 5dd8676b6792，在隔离桌面首次显示通知前接管主窗口。两个可归属的标题合成更新均显示三灯，未样式化、合并、遮挡和未归属均为 0。150% 缩放下，三种填充色相对窗口物理左缘的范围分别为 x=32–45、62–75、92–105，两帧一致。撤销、正常退出和原输入桌面恢复通过。观察期间有一个未显示的 FilterGraphWindow，缺少可见样本。此次也尝试启动 x64 Spy++，系统返回错误 740，要求提升权限，未产生可测窗口。[GraphEdit 日志](out/startup-coverage/graphedt-native-left-5dd8676b6792/capture.log) · [左缘像素范围](out/startup-coverage/graphedt-native-left-5dd8676b6792/frames/button-pixel-extents.json) · [Spy++ 启动日志](out/startup-coverage/spyxx-native-left-5dd8676b6792/capture.log)

### 根窗口旧按钮区的扩展鼠标输入

修订 92cf0b959e30 在根窗口的旧按钮遮罩内接收并拦截扩展鼠标键的按下、释放和双击。遮罩外的标题区继续收到原消息。Win32 自绘标题测试通过 59 项，包括左侧替换位置、旧按钮输入拦截及撤销。此轮采用消息和命中检查，沿用先前的合成证据。[定向验证](out/startup-coverage/root-caption-extra-buttons-92cf0b959e30/win32.log)

### 无标题窗口的盘点与列表刷新

修订 c96d767c8ef6 让窗口盘点与控制器采用同一标题身份判据。带原生系统菜单的无标题窗口及显式应用窗口进入盘点。控制器刷新使用当前标题，已接管窗口即使改变原标题样式仍保留还原入口。x64 隔离桌面验证通过，覆盖两种无标题应用窗、普通无标题辅助窗，以及已显示窗口设置和清空标题时的列表变化。两次验证均恢复原输入桌面。[盘点验证](out/startup-coverage/untitled-audit-c96d767c8ef6/run.log) · [控制器验证](out/startup-coverage/untitled-audit-c96d767c8ef6/controller.log)

### 恢复自动接管时重新核对窗口能力

恢复自动接管时，控制器将已发现而尚未接管的窗口加入现有发现队列，并重新检查其当前能力。x64 隔离桌面夹具先在暂停状态登记不支持接管的逐像素透明窗口，再移除其分层样式。开启自动接管后，窗口通过当前资格检查并获得接管租约。测试结束后恢复原输入桌面。x64 与 Win32 控制器已构建，样式载荷沿用 c96d767c8ef6。[定向验证](out/startup-coverage/eligibility-resume-c96d767c8ef6/run.log)

### 字符映射表与 PowerShell ISE 的实机首显

Win32 字符映射表使用 c96d767c8ef6，在首次显示通知前接管。两个标题合成样本均通过，150% 缩放下，相对物理左缘的填充范围为红灯 x=30–45、黄灯 x=60–75、灰色禁用最大化按钮 x=90–105，两帧一致。右侧标题区域的命中检查未出现旧按钮命中。另有两次合成更新归属到已验证的输入辅助窗。撤销、退出和桌面恢复均通过。[采集日志](out/startup-coverage/charmap-win32-caption-c96d767c8ef6/capture.log) · [颜色像素范围](out/startup-coverage/charmap-win32-caption-c96d767c8ef6/frames/button-extents.json)

x64 PowerShell ISE 在无配置文件模式下启动。主窗在首次显示通知前已接管，10 个标题样本通过。整个启动区间还有 9 个被遮挡且无法归属的样本以及 2 次合并更新，严格首显判定未通过。撤销、退出和原桌面恢复均成功。首次遮挡窗口在试验结束前已销毁，日志中的事后身份查询没有返回类名或 PID。诊断现于首次发现遮挡时记录身份，x64 探针已构建。本轮保留原始失败结果，并沿用现有运行包。[采集日志](out/startup-coverage/ise-x64-caption-c96d767c8ef6/capture.log)

### PowerShell ISE 启动遮挡窗口的身份

改进后的探针在遮挡窗口仍存在时捕获了 HWND、进程和类名。首个遮挡窗口与 ISE 主窗同 PID，是标题文本为空的 WinForms 临时窗口，普通样式 0x16830000，扩展样式 0x00010000，范围为 630×324 物理像素。样式位未声明原生标题栏、系统菜单或可调整大小的边框，首次显示通知也将其判为不符合接管条件。其后出现的 WPF 主窗在显示通知前接管，8 个标题样本通过；启动区间仍有 10 个遮挡且无法归属的样本、4 次更新合并，完整首显判定继续失败。撤销、退出和原输入桌面恢复通过。此次确定了首个遮挡窗口，尚无证据将全部未归属更新归到同一个窗口。[采集日志](out/startup-coverage/ise-x64-blocker-c96d767c8ef6/capture.log) · [逐帧账本](out/startup-coverage/ise-x64-blocker-c96d767c8ef6/frames/caption-frames.jsonl)

## 已显示窗口的命中开销与自绘标题留位

修订 c871f55c09d9 在每次 WM_NCHITTEST 中共享同一份窗口布局，按钮、标题和边缘判定使用同一坐标原点。144 DPI 私有桌面的原生窗口对照中，旧关闭位置、拖动区和客户区各发送 5,000 次命中消息，布局读取各从 10,000 次降至 5,000 次。新关闭位置保持 5,000 次读取。两组命中均无差异，撤销后右侧恢复原关闭命中。读取次数为探针计数。可见后接管一次仍有三轮独立的标题布局扫描，尚待合并。[接管与交互诊断](out/startup-coverage/visible-native-interaction-diagnostic/trace.log) · [优化前计数](out/startup-coverage/caption-hit-geometry-comparison/before.log) · [优化后计数](out/startup-coverage/caption-hit-geometry-comparison/after.log)

自绘窗口的左缘留位现会核对平移后的渲染子窗右边界。若子窗越过新客户区右缘，撤销留位并恢复原标题命令和客户区几何。变更前的 x64 对照复现了左侧被占用后仍保留遮罩的失败。最终 x64 和 Win32 各通过 70 项，覆盖被占用时撤销、可重新布局时保留最左侧按钮、原按钮遮蔽与窗口命令。[变更前对照](out/startup-coverage/caption-hit-geometry-comparison/title-baseline-test.log) · [x64 定向回归](out/vs-universal-x64/caption-renderer-fit-check.log) · [Win32 定向回归](out/vs-universal-Win32/caption-renderer-fit-check.log) · [双架构运行包](out/WindowChanger-left-caption-c871f55c09d9)

### Everything 主窗口消息权限

用上一运行包 415dc7a1ab30 的载荷在私有桌面启动 Everything。主窗口在启动器的另一个子进程里创建，出现首次显示通知时尚未接管，观察结束时仍未接管。补充了探针的命中消息错误码后，在延长的诊断中，第一个 WM_NCHITTEST 发出后立即收到错误 5，探针总时间预算仍有余量。该诊断确认消息访问受限，尚未测得两个进程的完整令牌对照。实机正常退出和标题像素均未验收，输入桌面保持 Default。[首次观察](out/startup-coverage/everything-native-415dc7a1ab30/probe.log) · [消息权限诊断](out/startup-coverage/everything-transport-415dc7a1ab30/probe.log) · [桌面状态](out/startup-coverage/everything-transport-415dc7a1ab30/desktop.txt)

## 原生首显合并 DWM 布局通知

x64 私有桌面的 144 DPI 诊断记录到两次完整探测。第一次在启动遮蔽内，第二次由切换 DWM 原生非客户区绘制后排队的 WM_DWMNCRENDERINGCHANGED 触发。只增加一次队列投递的对照仍探测 41,264 次。修订 415dc7a1ab30 在第一次原生框架准备结束后，于启动遮蔽期间刷新 DWM 并排队处理最终布局，让通知先落地。仍在首个客户区绘制之后核对原标题控件，并在提交按钮后解除遮蔽。[原始顺序](out/startup-coverage/native-scan-stack-diagnostic/dispatch.log) · [刷新诊断](out/startup-coverage/native-scan-flush-diagnostic/trace.log)

x64 和 Win32 的标题控件检查各 211/211，线程启动检查各 225/225。两种架构的标准原生首显与首绘更名夹具均从 41,264 次降到 20,632 次。首绘插入应用控件的夹具从 6,006 次降到 4,004 次，仍保留原控件。以上计数来自隔离桌面消息夹具。可见后附加的诊断仍记录 82,528 次探测，实际软件的合成首帧及整机资源开销仍待验证。[x64 检查](out/vs-universal-x64/native-startup-flushed-check.log) · [Win32 检查](out/vs-universal-Win32/native-startup-flushed-check.log) · [双架构运行包](out/WindowChanger-left-caption-415dc7a1ab30)

## 2026-12-03 高 DPI 原生混合标题左缘

150% 缩放的独立诊断确认，系统菜单图标矩形可覆盖左边缘的普通 HTBORDER 像素。修订 8aed50ecd2d3 仅放宽该点对图标遮罩的阻挡判据，继续校验按钮点击区和应用控件。此前无法接管的原生混合标题在两种架构均从无可用区域恢复到窗口内 x=11 至 111 的左缘候选区，成功接管。夹具核对了标题行与客户区几何、关闭输入、重排和撤销。x64 补充核对了三个按钮的实际中心坐标，原生混合标题定向检查 7/7，包括原按钮命中拦截。较广的 x64 标题控件检查 209/211，仍有两项原生首显探测次数超出既有预算。[144 DPI 拒绝点诊断](out/startup-coverage/native-left-dpi-diagnostic/trace.log) · [x64 检查](out/vs-universal-x64/native-leading-border-final-check.log) · [Win32 初次检查](out/vs-universal-Win32/native-leading-border-check.log) · [双架构运行包](out/WindowChanger-left-caption-8aed50ecd2d3)

## 2026-12-03 固定自绘标题行的物理左缘

样式载荷 57c5e381415c 将客户区自绘标题栏的备用放置路径固定到原标题行的物理左缘，使用与原生路径相同的 DPI 缩放边距。可用拖动区的起点变化时，按钮仍用这一锚点。左侧边距中的缩放命中仍交给应用。缩放命中进入按钮点击区时，框架暂缓替换以保留该命中。已经识别到自绘或 DWM 原按钮的替换路径继续沿用各自的左缘锚点。

x64 和 Win32 各通过这次新增的 6 项检查，覆盖原位接管、与原生一致的红灯位置、边距内的缩放条改变后红灯位置和关闭命中保持、冲突时的缩放输入及撤销。两种架构的原控件和几何套件分别通过 202/211 和 109/110。相同环境下用改动前的布局代码做一次 x64 对照，复现了候选中的同 10 项失败。另外 3 项与固定左缘有关的断言只有候选版通过。复现的失败涉及原生混合标题放置、首次显示时的命中探测次数，以及被占用的标题行最终状态。[x64 定向回归](out/vs-universal-x64/fixed-left-inset-check.log) · [Win32 定向回归](out/vs-universal-Win32/fixed-left-inset-check.log) · [改动前原控件对照](out/startup-coverage/fixed-left-inset-baseline-57c5e381415c/original-title-tests.log) · [改动前几何对照](out/startup-coverage/fixed-left-inset-baseline-57c5e381415c/caption-final-geometry-tests.log) · [双架构运行包](out/WindowChanger-left-caption-57c5e381415c)

## 2026-12-03 无标题原生对话框

样式载荷 01172a0439df 与启动桥接 07e267b2a1f1 以窗口样式和实际非客户区几何识别没有标题文本的原生系统菜单窗口，无需应用名单。替换按钮沿用现有标题行，关闭按钮位于物理左缘并保留边框内边距。x64 与 Win32 的启动夹具各通过 225 项，覆盖 USER32 无标题对话框首显前接管、左侧关闭命令、原右侧关闭命中停用、撤销后几何恢复，以及完全由客户区自绘的无标题窗口。x64 的桥接路由与分发各通过 18 项。[x64 定向检查](out/vs-universal-x64/untitled-native-caption-check.log) · [Win32 定向检查](out/vs-universal-Win32/untitled-native-caption-check.log)

Win32 实机 GDIBench 在私有桌面一次启动。主窗口和无标题原生对话框均在首次显示通知前接管，标题渲染就绪。96 DPI 的对话框在窗口左缘第 12 至 29 像素返回关闭命中，原右侧只返回标题拖动或窗口边框命中。撤销后两窗的外框和客户区几何保持，DWM 原生绘制恢复，进程正常退出，输入桌面保持 Default。1.5 秒空闲样本中两窗新增标题绘制、应用作业和控制器的 CPU 计时增量均为 0。该次采样覆盖消息、几何和命中，尚缺合成像素证据。[实机探针](out/startup-coverage/untitled-native-dialog-gdibench-01172a0439df/probe.log) · [桌面状态](out/startup-coverage/untitled-native-dialog-gdibench-01172a0439df/desktop.txt) · [双架构运行包](out/WindowChanger-left-caption-01172a0439df)

## 2026-12-03 不激活窗口的左缘按钮和原生还原

修订 5db99ea5656f 按窗口能力把带标题栏、系统菜单、尺寸边框或显式应用角色的不激活窗口纳入隐藏阶段接管。普通不激活辅助弹窗继续跳过。针对原生标题的定向夹具在首次显示时确认原焦点和客户区矩形保持一致。红、黄、绿以统一边距位于原标题行的物理最左侧，旧按钮在实测标题行上的命中全部停用。四个替换动作均到达原有功能，激活变化与该系统上的原生命令对照一致。筛选与绘制切换沿用已有创建和呈现事件。

故障诊断显示，隐藏阶段提前关闭 DWM 非客户区绘制会使首次显示时的区域快照保留额外裁剪。撤销随后恢复了这份裁剪，导致 DWM 原生绘制未恢复。现在先捕获应用首次显示完成时的裁剪区域，再切换 DWM 绘制。x64 和 Win32 定向检查各通过 33 项，包含最小化返回、撤销后的 DWM 状态，以及三个旧按钮命中区域与对照逐点一致。x64 隐藏准备回归另通过 69 项，包含应用自设裁剪区域。此轮在隔离桌面验证消息、几何和命中，实际软件的逐帧首显和整机资源占用仍待验收。[x64 定向和区域回归](out/vs-universal-x64/nonactivating-caption-deferred-policy.log) · [Win32 定向](out/vs-universal-Win32/nonactivating-caption-deferred-policy.log) · [修复前区域诊断](out/vs-universal-x64/nonactivating-caption-region-source.log)

## 2026-12-03 Qt Designer 多窗口首显

使用 x64 修订 e0396cc55e2e 和本机 Qt Designer 6.11.1（MSVC），在隔离桌面启动一次。两个原生顶层窗口均在显示通知前接管，最终有可见的替换渲染与已核对的载荷。合成账本为两个实际 HWND 分别记录了 5 和 6 个通过左侧三灯像素检查的更新。另有两个开始更新被输入指示器遮挡且无可归属的 HWND，探针记录 5 次多根窗口观察，严格首显判定失败。两个窗口均解除接管，应用没有响应正常关闭流程，输入桌面已经恢复。[原始日志](out/startup-coverage/qt-designer-caption-e0396cc55e2e/probe.log) · [合成账本](out/startup-coverage/qt-designer-caption-e0396cc55e2e/capture/caption-frames.jsonl)

### 同一合成更新的双窗口取样与退出

首显探针现在从同一次 DXGI 合成更新读取最多 8 个同一作业的顶层窗口裁片。每个裁片独立校验遮挡、窗口标识、DPI 和位置。采集前后都核对窗口集合。合并或漏采的更新仍计入缺口。清理阶段先向可见对话框发送关闭请求，随后处理它的所有者，直到进程退出或到达原有的 4 秒截止时间。

Qt Designer 一次定向退出检查正常退出，两个窗口均解除接管。新采集路径另启动一次，29 个合成更新产生 35 条记录。6 个合成更新各取得两个独立窗口的左侧三灯匹配，两个 HWND 共 33 个匹配裁片。采集前后窗口集合变化为 0。一次早期更新仍被输入指示器遮挡，3 个更新因 DXGI 合并而缺失，严格首显仍未通过。撤销、正常退出和桌面恢复均已确认。改动只涉及验证探针，运行包修订保持 e0396cc55e2e。[定向退出日志](out/startup-coverage/qt-designer-close-order-e0396cc55e2e/probe.log) · [双窗口合成日志](out/startup-coverage/qt-designer-concurrent-caption-e0396cc55e2e/probe.log) · [逐窗口帧记录](out/startup-coverage/qt-designer-concurrent-caption-e0396cc55e2e/capture/caption-frames.jsonl)

## 2026-12-03 记事本标题栏首显

本机 Microsoft.WindowsNotepad 11.2607.14.0 以独立空白文件启动，x64 载荷 e0396cc55e2e 已在显示通知前接管。150% 缩放的隔离输入桌面捕获 42 个可归属合成更新，全部在原标题行物理最左侧显示三色圆形按钮。未样式化、合并、遮挡和未归属计数均为 0。应用完成撤销、正常退出，输入桌面恢复。该次验收只验证标题像素，正文像素与普通桌面自然启动未纳入。[运行日志](out/startup-coverage/notepad-caption-e0396cc55e2e/isolated-probe.log) · [帧记录](out/startup-coverage/notepad-caption-e0396cc55e2e/capture/caption-frames.jsonl)

### 同一记事本窗口的内容留位与撤销对照

同一窗口在注入和撤销后的外框坐标一致。使用两阶段各自最后一个 200×160 的可归属裁片，将窗口裁片内 y=48 至 159、x=12 至 92 的区域按向右 107 像素对齐后，9,072 个像素全部一致，其中包含菜单与编辑器上缘。对照仅覆盖该区域与最后一对裁片，两阶段各自末两张整片存在变化。原固定坐标正文探针未取得客户区样本，43 个匹配标题帧中有 1 次合并，严格首显检查未通过。撤销命令、正常退出和输入桌面恢复均已确认。[对照运行日志](out/startup-coverage/notepad-client-restoration-e0396cc55e2e/probe.log) · [注入时裁片账本](out/startup-coverage/notepad-client-restoration-e0396cc55e2e/capture/styled-crop-frames.jsonl) · [撤销后裁片账本](out/startup-coverage/notepad-client-restoration-e0396cc55e2e/capture/restored-crop-frames.jsonl)

### 随客户区取样的实机核验

更新后的探针用同样的文本内容启动一次新的隔离记事本实例。本轮 42 个标题合成更新全部匹配，合并为 0。实际客户区相对坐标 [12,88,76,144] 的 42 个正文样本均成功归属。用上一实例还原后的最终裁片对照，42 个样本中有 7 个逐像素匹配全部 3,584 个像素，最后一个样本有差异。两次输入文件内容、窗口边界和 DPI 相同；此次比对跨实例，未达到正文稳定一致验收。撤销、正常退出及桌面恢复均通过。[运行日志](out/startup-coverage/notepad-dynamic-client-sample/probe.log) · [像素比对](out/startup-coverage/notepad-dynamic-client-sample/client-patch-proof.json)

离线复核同一批正文样本。客户区 y=112 至 135 的中间条带在 42 个样本中全部与撤销对照一致，每个样本 1,536 个像素。其余差异集中在上方 24 行和底部 8 行。上方区域有 32 个样本整条带变化，底部每次最多变化 40 个像素。整块与任一撤销对照匹配的共有 10 个样本。裁片不足以确定差异来源。[分区域像素差异](out/startup-coverage/notepad-dynamic-client-sample/client-patch-difference-bands.json)

## 2026-12-03 托管标题子窗的鼠标拦截

修订 e0396cc55e2e 在旧按钮遮罩范围内拦截送达原标题子窗的右键、中键和扩展鼠标键消息。x64 隔离桌面夹具 21/21，覆盖客户区右键、非客户区中键和扩展键。x64 和 Win32 Release 已构建。[定向日志](out/vs-universal-x64/hosted-secondary-input.log)

## 2026-12-03 托管标题栏的输入几何

修订 346713b4e4c5 在过渡期间核对已提交的客户区、标题子窗及遮罩位置。标题子窗命令元数据使用相同的就绪判定。x64 定向夹具 20/20，x64 和 Win32 Release 已构建。该轮验证覆盖夹具的旧按钮拦截与状态切换。[定向日志](out/vs-universal-x64/hosted-geometry-input.log)

## 2026-12-03 标题按钮悬停绘制

修订 6de3a2a202ea 在替换按钮之间移动指针时复用已绘制的共享图标。一次定向检查连续向三个按钮发送悬停，进入和离开各新增一次标题提交，按钮之间为零。x64 托管标题夹具 20/20，x64 和 Win32 Release 已构建。[定向日志](out/vs-universal-x64/hosted-hover-state.log)

## 2026-12-03 托管窗口最左侧按钮与最小化恢复

修订 57023861549f 在最大化时允许跨线程正文子窗保留一个系统边框宽度以内的底部间距。原命令匹配限定在已识别的标题子窗。正文几何仍在变化时，通过该窗口所属 GUI 线程的位置事件唤醒复核，并设 450 毫秒的截止补查。原留位仍无法提交时，恢复原客户区并在同一组子窗就绪后尝试重新留位一次。每段等待结束即撤销事件监听。[WinEvent 接口](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-setwineventhook) · [位置事件](https://learn.microsoft.com/windows/win32/winauto/event-constants)

x64 隔离桌面定向夹具 19/19，通过最左侧像素、旧按钮遮挡和输入拦截、关闭、最大化与还原、最小化、正文位置事件唤醒、恢复原客户区后重新留位，以及撤销。运行后恢复原输入桌面。中间修订 904b5436680d 的位置事件用例通过，但实机恢复最小化后仍丢失替换按钮。最终修订增加了在原客户区恢复后对同一组 HWND 的一次重新接管。[中间修订实机结果](out/startup-coverage/hosted-transition-904b5436680d/hosted-caption.json) · [最终定向夹具](out/startup-coverage/hosted-transition-57023861549f/fixture.log)

在本机常规桌面的 Calculator 11.2607.0.0 上，150% 缩放下普通、最大化、绿灯还原和从最小化返回四种状态均通过原标题行最左侧位置和命中校验。普通位置 x=346、376、406，最大化后 x=27、57、87。四种状态下原外框和标题子窗的三个旧按钮命中均变为边框，撤销后恢复原命中。普通、最大化和从最小化返回的三个实测颜色均匹配，绿灯还原后的红灯取样没有读到预期色。测试是状态快照，逐帧连续性、全量应用覆盖及整机负载仍待验收。[实机结果](out/startup-coverage/hosted-transition-57023861549f/hosted-caption.json)

x64 和 Win32 Release 已构建为同一源码修订。[双架构运行包](out/WindowChanger-left-caption-57023861549f)

## 托管窗口最大化过渡诊断

x64 开发修订 d7ed03d594b6 将已验证托管窗口的状态切换复核移出标题子窗的位置回调。诊断保留最近一次留位拒绝的阶段、命令角色和渲染子窗相对客户区的偏差。Calculator 点击绿灯后，首次最大化几何保留 107 像素留位，随后客户区左缘回到 x=0。最大化时同步诊断超时，系统还原后读到拒绝阶段 14、发现阶段 8，且未确认完整的命令角色。恢复最小化窗口时曾读到空渲染矩形，留位随即撤销，最近一次拒绝阶段为 29。测试窗口正常关闭。[首次过渡记录](out/startup-coverage/hosted-queued-state-rejection/hosted-caption.json) · [实际拒绝与子窗几何](out/startup-coverage/hosted-committed-geometry/hosted-caption.json)

## 托管标题行的左缘布局

修订 14eb47c489a1 支持外框转报原标题按钮、同线程标题子窗实际接收输入的窗口。当左缘需要留位时，按有效命中和客户区边界接管，处理只占右段和占满整行的标题子窗。标题行和外框保持原高度。已经验证过的托管窗口会在最大化状态改变或从最小化返回时重新验证布局。没有对应提交消息的临时位置通知通过一次合并的绘制消息重新核对。[双架构运行包](out/WindowChanger-left-caption-14eb47c489a1)

修订 1441a3097392 的隔离桌面定向夹具通过 16 项。检查覆盖物理左缘位置、旧按钮像素与输入、临时位置通知、满宽标题子窗、关闭、最小化、最大化、还原和撤销。测试后恢复了输入桌面。[夹具日志](out/startup-coverage/hosted-caption-full-row-1441a3097392/hosted-title-command-fixture.log)

Calculator 在 150% 缩放的常规桌面上，外框与原标题子窗的位置保持不变，客户区留出 107 像素。普通状态的三灯中心为 x=346、376、406，三种像素颜色与绘制参数一致，原外框和标题子窗的三个旧命中均变为边框。1.409 秒静置期间新增标题提交为 0，外框宿主和辅助进程的 CPU 计时增量均为 0。实际点击绿灯后进入最大化，过渡期的窗口诊断超时。该次试验中的额外同步框架提交已移除。随后构建的 14eb47c489a1 尚未重新进行 Calculator 全交互或启动逐帧验收。之前的定向夹具和实机样本分别归于各自的修订。[实机普通态与过渡记录](out/startup-coverage/hosted-caption-state-fb5ed98281e6/hosted-caption.json) · [此前的几何与撤销记录](out/startup-coverage/hosted-caption-full-row-1441a3097392/hosted-caption.json)

## 独立标题子窗的通用替换

修订 0483c99541b9 在根窗口没有返回命令时，检查宿主 GUI 线程中的标题子窗，用实际命中确认关闭、最小化和最大化的边界。对覆盖标题与正文的其他线程内容窗口，调整根窗口客户区后核对内容窗口是否贴合新边界。原外框位置、尺寸和标题行高度保持。替代按钮表面就绪后，原命令区域同时接受遮罩、输入拦截和标题栏状态清理。撤销接管时恢复原客户区和旧命令。

Win32 隔离输入桌面定向夹具 14/14，通过跨线程内容区几何、物理左侧三灯、旧按钮像素和输入拦截、原命令状态、最小化、最大化、还原、关闭映射及撤销。首轮夹具未把命令子窗置于内容窗前方，调整层叠顺序后验证通过。x64 和 Win32 Release 均构建成功。[定向夹具](out/vs-universal-Win32/hosted-title-command-order-0483c99541b9.log) · [双架构运行包](out/WindowChanger-left-caption-0483c99541b9)

计算器的公开命中查询确认标题子窗返回三种命令，但其 `WM_GETTITLEBARINFOEX` 给出的部分矩形中心与命中角色不同。新载荷在本机常规桌面只接管该测试外框，仍未完成原标题行替换，测试窗口随后正常关闭。启动全程与自然交互期间的合成稳定性仍待采样。[原始命令报告](out/startup-coverage/hosted-caption-command-metadata-53f6ee03d2f8/caption-commands.json) · [新版实机结果](out/startup-coverage/hosted-caption-calculator-0483c99541b9/hosted-caption.json)

## 系统托管窗口的独立标题子窗

使用 Windows 常规包入口启动计算器。150% 缩放下，应用进程拥有跨标题和正文的内容窗口，另一个进程拥有顶层外框和标题子窗。DWM 报告的原按钮矩形宽度为零。UI Automation 在同一标题子窗中读取到三个相邻的按钮矩形，在标题行最左侧读取到应用图标和标题。用运行包内的同权限宿主仅接管该外框，修订 53f6ee03d2f8 返回布局未就绪，窗口保留原控制。窗口随后正常关闭。前两次启动分别因正式注入器要求管理员权限、采样脚本的坐标表达式出错而在接管前结束。[接管记录](out/startup-coverage/hosted-caption-scoped-53f6ee03d2f8/hosted-caption.json) · [标题元素](out/startup-coverage/hosted-caption-scoped-53f6ee03d2f8/title-elements.json)

只读诊断新增 `--caption-commands`，核对显式指定的窗口及其同进程标题子窗的 `WM_GETTITLEBARINFOEX` 矩形、状态和实际命中。隔离输入桌面夹具中，根窗口响应了查询，但报告的按钮中心均未返回相应命中。标题子窗的关闭、最小化和最大化矩形分别通过中心与三行采样。测试后恢复原桌面。该夹具验证了诊断能力，计算器的标题子窗尚待取得相同的公开命令证据。[接口文档](https://learn.microsoft.com/windows/win32/api/winuser/ns-winuser-titlebarinfoex) · [夹具报告](out/startup-coverage/hosted-caption-public-metadata-fixture/public-caption-metadata.json)

## 经典控制台归属与撤销

修订 53f6ee03d2f8 统一按实际宿主登记、计数和还原经典控制台窗口。复核已登记的窗口时只枚举目标 GUI 线程的窗口，无需常规系统快照。x64 与 Win32 Release 均已构建。在 x64 隔离桌面的单次实测中，探针核验了控制台宿主中的当前载荷，确认显示通知前接管、撤销接管、进程正常退出以及输入桌面恢复。

150% 缩放下共保留 12 帧，每帧都在原生标题栏的物理最左侧显示红、黄、绿按钮。旧按钮行返回标题或边框命中。采集有 1 次合并更新，严格首显判定未通过。1.515 秒静置期间，标题重绘、应用作业和控制器的 CPU 计时增量均为 0，DWM 的 31.25 毫秒增量覆盖整个会话。获得 6 张已样式化的稳定裁片，撤销后没有符合客户区取样条件的裁片。[实机日志](out/vs-universal-x64/classic-console-53f6ee03d2f8-capture.log) · [逐帧记录](out/vs-universal-x64/classic-console-53f6ee03d2f8-capture/caption-frames.jsonl) · [x64 与 Win32 运行包](out/WindowChanger-left-caption-53f6ee03d2f8)

## 打包应用混合标题栏的左缘留位

修订 a92160a2a27a 支持带 DWM 系统按钮的自绘根窗口。启动阶段沿用 DWM 报告的按钮边界，左侧客户区边缘与原控件命中一起平移后才发布三灯。x64 和 Win32 定向夹具各通过 10 项，覆盖标题高度和外框保留、三项命令映射、拦截旧关闭命中以及撤销后恢复客户区。[x64 夹具](out/vs-universal-x64/composed-root-leading-fixture.log) · [Win32 夹具](out/vs-universal-Win32/composed-root-leading-fixture.log)

在 150% 缩放的隔离桌面，打包版记事本在解除遮蔽前已提交原标题行最左侧的三灯，原右侧按钮区返回边框命中。49 个可判定的启动样本全部显示三灯，采集有 1 次合并更新，严格首显验收未通过。补偿 107 像素左缘平移后，稳定裁片中的 2,736 个标题区像素、1,672 个标题与正文之间的像素及 6,460 个正文像素逐点一致。较早一张裁片的正文抽检有 22 个像素不同。[记事本实机记录](out/vs-universal-x64/composed-root-leading-notepad-a92160a2a27a.log) · [裁片逐点对照](out/vs-universal-x64/composed-root-leading-notepad-a92160a2a27a/settled-client-comparison.json)

记事本静置 2 秒期间没有新增标题重绘，应用作业和控制器的累计 CPU 时间增量均为 0。DWM 的 93.75 毫秒增量覆盖整个会话。撤销接管、关闭退出及输入桌面恢复通过。[x64 与 Win32 运行包](out/WindowChanger-left-caption-a92160a2a27a)

## 2026-12-03 首显遮蔽可在标题未就绪时结束

修订 4a26d80bef0a 使用一次性线程池定时器向窗口 GUI 线程投递重新探测消息，避免因应用的消息循环过滤 WM_TIMER 或迟迟处理不到该消息而滞留遮蔽。x64 和 Win32 各通过 10 项，验证迟到的标题命中可在解除遮蔽前绘制，缺少命中图时窗口仍能显示。定时器在处理后或撤销接管时关闭。[x64 定向用例](out/vs-universal-x64/startup-retry-fixture.log) · [Win32 定向用例](out/vs-universal-Win32/startup-retry-fixture.log)

打包版记事本确认加载了新版，主窗口从此前持续的应用遮蔽恢复为可见。首显识别到系统按钮组，显示后旧按钮组有完整命中边界，但原标题行的左侧位置仍被占用，标题绘制数为 0。探针记录 89 个未样式化样本和 3 次合并更新，未通过替换验收。2 秒静置样本记录 0 次标题重绘，应用作业和控制器累计 CPU 增量均为 0，DWM 的 31.25 毫秒为会话总量。撤销、正常退出及输入桌面恢复通过。[记事本实机记录](out/vs-universal-x64/startup-retry-notepad-4a26d80bef0a.log) · [运行包](out/WindowChanger-left-caption-4a26d80bef0a)

## 2026-12-03 自绘根窗口的左侧控件平移验证

修订 f868509c28e8 在提交客户区留位前，沿原标题行最多采样四行，记录左侧控件与相邻区域的命中变化。提交后，同一段命中变化必须出现在平移后的位置，窗口外框、高度和 DPI 保持一致，旧按钮组仍可确认。x64 和 Win32 定向夹具各通过 15 项，覆盖物理左侧三灯、旧按钮拦截、撤销、固定控件回退和均匀客户区不触发布局改动。[x64 夹具](out/vs-universal-x64/root-leading-boundary-fixture.log) · [Win32 夹具](out/vs-universal-Win32/root-leading-boundary-fixture.log)

本版 Edge 在 150% 缩放隔离桌面采得 20 个主窗口画面，均显示左侧三灯。采集有 1 次合并更新，整次严格首显判定未通过。补偿 107 像素平移后，稳定画面抽检的 3,800 个标题像素和 6,460 个正文像素逐点一致。撤销、正常退出和输入桌面恢复通过。[Edge 实测](out/vs-universal-x64/root-leading-boundary-edge.log) · [裁片逐点对照](out/vs-universal-x64/root-leading-boundary-edge/settled-client-comparison.json)

打包版记事本的主窗口已于首次显示通知前接管，并核验了当前载荷。7 秒观察后仍为应用遮蔽状态，已结束延后框架准备，标题布局阶段和绘制计数为 0。撤销后出现了 13 个可保存的裁片，应用正常退出，输入桌面恢复。记事本的首显与原标题替换仍未通过。[记事本实测](out/vs-universal-x64/root-leading-boundary-notepad.log)

[x64 与 Win32 运行包](out/WindowChanger-left-caption-f868509c28e8)

## 2026-12-03 自绘根窗口左缘留位

修订 5ace9912d209 允许已经验证原按钮组的自绘根窗口尝试重新布局。提交后检查原左侧控件在平移后仍返回相同命中，再重新确认旧按钮区域。Edge 在隔离桌面的 16 个主窗口合成帧全部通过三灯检查，撤销和正常退出通过。稳定画面在校正 107 像素位移后，抽检的 3,800 个标题区像素及 6,460 个正文像素逐点一致。x64 定向夹具通过 19 项。[Edge 实测](out/vs-universal-x64/root-caption-edge.log) · [x64 定向夹具](out/vs-universal-x64/root-caption-fixture.log)

## 2026-12-03 Edge 自绘标题栏的左侧占用

修订 b064a488adee 在隔离桌面启动 Edge 并于显示前接管主窗口。原命令组得到完整命中边界，但左侧在三灯所需的区域内报告客户区命中。当前留位路径未能验证可随客户区移动的渲染子窗口，启动和稳定阶段均停在布局阶段 11，标题提交为 0。严格采集记录 17 个未样式化帧和 1 次合并。原窗口完成撤销和正常退出，输入桌面已恢复。该结果对应需要验证根窗口自绘客户区重排的窗口类型。[Edge 日志](out/vs-universal-x64/left-caption-edge-b064a488adee.log)

## 2026-12-03 原标题行物理左缘与客户区留位

修订 b064a488adee 扩展原行留位路径。确认同线程渲染子窗口随客户区移动、重新定位后仍能验证原标题按钮，再发布左缘三灯。标题下方的留位区域用可复用的同色窄条填充，鼠标输入继续到原窗口。x64 与 Win32 各通过 19 项定向检查，覆盖关闭、最小化、最大化和还原、移动窗口、撤销还原及布局拒绝后的回退。两种架构的启动帧归属夹具各通过 24 项。原生混合标题的菜单像素在注入和重绘前后 1,095/1,095 一致。[x64 交互](out/vs-universal-x64/left-caption-final-functions.log) · [Win32 交互](out/vs-universal-Win32/left-caption-final-functions.log) · [帧归属](out/vs-universal-x64/left-caption-final-attribution.log) · [原生菜单](out/vs-universal-x64/left-caption-final-native-menu.log)

在 150% 缩放的隔离桌面中，VS Code 与 Paint 的首个主窗口合成帧均出现物理左侧三灯。VS Code 的 49 帧及 Paint 的 2 帧全部通过标题像素检查，合并、未归属和未样式化帧均为 0。启动前的输入指示器更新按完整输出像素变化和窗口边界归属。两款应用均完成撤销、正常退出并恢复输入桌面。稳定后的 VS Code 左侧内容在校正 107 像素位移后，包含应用图标、File 菜单及活动栏的 11,928 个比对像素全部一致。Win32 字符映射表另确认加载了对应 32 位载荷并完成显示前接管和撤销。[VS Code 日志](out/vs-universal-x64/left-caption-code-settled-b064a488adee.log) · [平移比对](out/vs-universal-x64/left-caption-code-settled-b064a488adee/client-layout-pixel-check.txt) · [Paint 日志](out/vs-universal-x64/left-caption-paint-b064a488adee.log) · [Win32 字符映射表](out/vs-universal-Win32/left-caption-charmap-b064a488adee.log)

VS Code 就绪后静置 1.812 秒，标题表面新增提交为 0，控制器累计 CPU 增量为 0，应用进程树累计 156.25 毫秒，同一会话的 DWM 累计 62.5 毫秒。DWM 数据是会话总量，交互期和其他应用的开销仍待验证。x64 与 Win32 Release 同版发布。[运行包](out/WindowChanger-left-caption-b064a488adee)

## 2026-12-02 Chrome 首显的输入指示层归属

首显探针只在尚未观察到主窗口、隔离作业内没有合格可见根窗口且整个输出的像素差异都落在同一稳定辅助窗口的精确边界内时，记录该辅助层。合并更新、窗口归属或位置不确定均继续记为待验证。x64、Win32 的区域归属用例各通过 23 项。探针增补逐帧拒绝原因后，两种架构的 Release 均构建成功。[x64 构建](out/vs-universal-x64/startup-aux-attribution-build.log) [Win32 构建](out/vs-universal-Win32/startup-aux-attribution-build.log)

样式版本 08b4b0d77738 在隔离桌面启动 Chrome 一次。主窗口显示前已接管，7 帧匹配原位红黄绿按钮。探针定位到主窗口前，另有 2 次更新被输入指示层遮挡，仍无法归属。合并更新为 0，标题栏逐帧验收未通过。撤销注入和正常退出均成功，输入桌面已恢复为 Default。[实机日志](out/vs-universal-x64/startup-aux-proof-chrome.log) [逐帧记录](out/vs-universal-x64/startup-aux-proof-chrome-capture/caption-frames.jsonl) [当前验收记录](out/startup-coverage/current-acceptance.json)

## 2026-12-02 按钮释放与 Edge 空闲取样

版本 08b4b0d77738 的 x64 和 Win32 Release 均构建成功。x64 合成与输入夹具通过 38 项；Win32 的混合与自绘标题用例通过 2/2，自绘用例含 36 项检查。覆盖层和父窗口均可完成鼠标释放，拖出、取消和按钮移位都不会执行旧按压的命令。[x64 输入](out/vs-universal-x64/caption-release-compositor.log) [Win32 定向](out/vs-universal-Win32/caption-release-check.log)

在隔离桌面分别启动一份 Edge 空白窗口样本。关闭注入时的 9.500 秒区间，应用进程树累计 CPU 时间为 15.625 毫秒。开启注入时的 9.516 秒区间，应用进程树累计 CPU 时间为 31.250 毫秒，已接管窗口的标题覆盖层绘制计数未增加。两组控制器在计时器精度内均记为 0 毫秒，两个实例都正常退出。仅采样应用进程树和当前控制器的 CPU 时间，独立辅助进程、GPU、内存和其他软件的稳态开销待测。[关闭注入](out/vs-universal-x64/idle-caption-baseline.log) [开启注入](out/vs-universal-x64/idle-caption-injected.log)

## 2026-12-02 同线程子窗口与 VS Code 原位按钮

版本 38545c624e30 在隔离桌面观察到 Edge 显示前接管、原位绘制 3 次、撤销注入和正常退出。同期 VS Code 已接管但因覆盖客户区的子窗口未绘制。独立比较确认该子窗口与父窗口同线程，并返回原最大化命令。[Edge 与 VS Code 对照](out/vs-universal-x64/caption-type-breadth.log) [子窗口输入](out/vs-universal-x64/title-child-anchor-code.log)

版本 6e9aa39635b7 逐像素核对同线程透明样式子窗口与父窗口的已验证命令区域。应用按钮表面的可见像素接收鼠标并转交现有按钮处理，透明边缘保留原窗口输入。x64 和 Win32 Release 均构建成功。x64 隔离合成与输入夹具通过 35 项，Win32 通过 33 项。[x64 合成与输入](out/vs-universal-x64/mirrored-caption-compositor.log) [Win32 定向](out/vs-universal-Win32/mirrored-caption-final-check.log)

本机 VS Code 的 45 幅可归属合成帧都匹配原位红黄绿按钮。另有一个无法归属的更新和一次帧合并，完整首显仍未通过验收。撤销、正常退出和输入桌面恢复均通过。[VS Code 实机日志](out/vs-universal-x64/mirrored-code.log) [逐帧记录](out/vs-universal-x64/mirrored-code-capture/caption-frames.jsonl)

## 2026-12-02 Chrome 原位按钮的合成证据

进程内阶段记录显示，初版在读取 DWM 相交范围后即停止，外部对同类 Edge 窗口的应用命中复核却通过。现在只在按钮中心获得对应的 DWM 命中时交由系统按钮路径。对已经连通的自绘按钮组，允许在 60 逻辑像素上限内验证延伸的底缘。合成探针按已归属按钮表面的中心选择裁片，并在捕获前后核对窗口、裁片和按钮位置。[初始阶段](out/vs-universal-x64/caption-stage-edge.log) [底缘证据](out/vs-universal-x64/caption-hit-owner-chrome.log)

版本 38545c624e30 的 x64 和 Win32 Release 构建成功，Win32 混合及自绘标题定向用例 2/2 通过。Chrome 的同一观察中，目标窗口在显示通知前已接管。六幅可归属 Chrome 标题区的合成帧均通过三枚按钮的空间及颜色检查。另有一幅更新受输入指示层干扰，无法归属给 Chrome，完整启动判定仍失败。退出、撤销及输入桌面恢复均通过。[Win32 定向](out/vs-universal-Win32/caption-position-proof-check.log) [Chrome 日志](out/vs-universal-x64/caption-position-proof-chrome.log) [逐帧记录](out/vs-universal-x64/caption-position-proof-chrome-capture/caption-frames.jsonl)

## 2026-12-02 自绘按钮的参差边缘、渲染层和首显布局

样式版本 c5fa30d08470 的 x64 与 Win32 Release 构建通过。x64 隔离合成检查通过 30 项，Win32 定向用例通过 2/2（自绘用例 28 项检查）。覆盖逐行不规则边缘的透明像素和拖动、穿透渲染子窗口及其样式与启用状态变化、保留相邻控件、撤销、三个窗口命令与一次延后的遮蔽内重验。[x64 合成检查](out/vs-universal-x64/late-caption-compositor.log) [Win32 定向](out/vs-universal-Win32/late-caption-functional.log)

Chrome 和 Edge 的原始命中图都报告三种命令，DWM 返回的按钮坐标超出当次窗口宽度。旧几何检查在 Edge 的底缘遇到拖动命中。Chrome 的后续诊断验证了命令外缘从 x=1121 到 1259、y=1 到 40，并观察到与命令重叠的禁用鼠标穿透分层渲染子窗口。版本 63e7fac1f3cf 在 Edge 已显示窗口的外部复核通过了几何检查，但运行时仍未发布位置。最终版本中的 Chrome 仍是显示前接管、位置待定、绘制次数为 0。合成记录为 0 幅已样式化、8 幅未样式化及 2 次遮挡，首显验收未通过。撤销注入、应用退出和原输入桌面恢复均已确认。[原始命中图](out/vs-universal-x64/title-hit-sample-chrome-stock.log) [Chrome 子窗口](out/vs-universal-x64/title-child-sample-chrome.log) [Edge 已显示窗口](out/vs-universal-x64/passive-caption-edge.log) [最终 Chrome 捕获](out/vs-universal-x64/late-caption-chrome.log)

## 2026-12-02 完全自绘标题栏的原按钮组

版本 1367cf305a3a 的 x64 和 Win32 Release 控制器、注入器与样式 DLL 均构建成功。x64 在隔离输入桌面通过 23 项检查，包括实际合成像素中的原按钮覆盖、相邻导航颜色、撤销后原色、命中拦截和三个窗口命令。Win32 通过 21 项命中与生命周期检查。两种架构都核对了客户区、样式、缩放后的原位矩形，以及不相关客户区重绘未触发重复探测或提交。x64 的三个相关回归用例均通过。[x64 合成检查](out/vs-universal-x64/application-caption-compositor.log) [Win32 检查](out/vs-universal-Win32/application-caption-functional.log) [x64 回归](out/vs-universal-x64/application-caption-regression.log)

已安装的 Chrome 150.0.7871.125 使用新隔离配置观察一次。窗口在显示通知前已同步接管，仍未取得可用标题位置或按钮绘制。探针确认撤销注入并正常退出。当前实机证据尚不能确定是缺少按钮命中语义，还是布局或 DWM 归属判据拒绝。合成检查验证的是自建窗口的实际像素，完整启动逐帧和全量软件仍待验收。[Chrome 日志](out/vs-universal-x64/application-caption-chrome.log)

## 2026-12-02 混合标题栏的系统按钮组

载荷 1148ed5c5c87 的 x64、Win32 注入 DLL 构建成功。两种架构的混合标题夹具均通过，覆盖对已显示窗口的替换、启动遮蔽期间的替换、客户区几何保持、撤销恢复以及关闭、最小化、最大化和还原命令。[x64](out/vs-universal-x64/hybrid-system-caption-final.log) [Win32](out/vs-universal-Win32/hybrid-system-caption-final.log)

首个候选在两种架构的启动测试失败。x64 诊断在遮蔽期间读到了真实 DWM 按钮范围，同一位置的 DWM 命中测试不返回控制按钮。最终版本依据 DWM 渲染状态和按钮范围在解除遮蔽前识别系统按钮。夹具验证的是窗口状态及命令，无逐帧合成像素结论。非 DWM 绘制的私有按钮及实机全量范围待验收。[首轮诊断](out/vs-universal-x64/hybrid-cloak-boundary.log)

## 2026-12-02 同行备用按钮位置与独立对话框

Release 样式载荷为 8b7c564ff9ef，启动桥接载荷为 80c6dc2bdc11。x64 和 Win32 各执行一次五项定向回归，均通过。检查覆盖同一标题行的备用位置、原位置保持与单像素冲突、排队按钮命令的租约归属、最终子类几何、镜像标题容器、按钮绘制表面与隐藏启动的所有者关系。此次未执行完整矩阵。[x64 定向](out/vs-universal-x64/current-title-focused.log) [Win32 定向](out/vs-universal-Win32/current-title-focused.log)

x64 OLE/COM Object Viewer 用真实默认启动入口在私有桌面观察一次。登记成功，唯一合格窗口在 SHOW 通知时已同步接管，观察结束时拥有现场绘制且 DWM 遮蔽值为 0。从此前持续遮蔽的状态恢复到可呈现。探针确认撤销该窗口的注入，应用正常退出未确认。合成首帧未取证，全部软件覆盖和稳态性能仍待验收。[逐窗口记录](out/vs-universal-x64/current-owned-dialog-oleview.log)

历史运行记录如下。 当前验收条件见 [验收账本](out/startup-coverage/current-acceptance.json)。

## 2026-11-27：注册 126 的非交互窗口站对照

生产样式 / 桥接仍为 3c4c79af7e5f / 0e92d2f4294f。初次匿名 CreateOnly 返回 183、命名创建返回 5 的结果保留。当前登录会话生成的非交互站可按现有授权打开；归属 SID 读取返回 5，因此没有声称拥有该窗口站，也没有改变其所有者、ACL、属性或已有桌面。最终诊断只改变诊断进程 / 线程的关联，在不同且不可见的站内创建唯一的诊断桌面，并在进入后才加载 / 首次注册当前桥接模块。该过程遵循公共 [SetProcessWindowStation](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setprocesswindowstation) 和 [SetThreadDesktop](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setthreaddesktop) 接口，没有切换输入桌面、访问已有窗口或请求提权。

两架构独立桌面的 10 项注册尝试均记录：同步模块 WinEvent、同线程模块消息钩子及新桌面全局消息钩子仍报 126；同线程无模块消息钩子和异步 WinEvent 可注册。NULL 模块的同步 WinEvent 返回 1428，属于无效对照参数。返回 WinSta0 后同步结果仍为 126；全部成功创建的钩子已撤销，诊断桌面和站句柄关闭，进程 / 线程关联恢复。

因此失败可以在非交互窗口站复现，尚不能据此确认内核 / 会话根因，也未加入生产恢复分支。结构化证据：[station-scope-evidence-3c4c79af7e5f.json](out/startup-coverage/station-scope-evidence-3c4c79af7e5f.json)。下文“独立窗口站未进入”仅为早期受限尝试的历史记录。

## 2026-11-27：原标题控件消息合约（3c4c79af7e5f）

在 bbb46cafae71 上，真实原控件和独立子类链的 73 项消息合约中复现 8 项失败：预留前后处理会将调用方或应用返回的 LastError 改为 0。original-title-children.h 现将栈上错误边界置于共享预留引用之前，进入下游子类 / WndProc 前恢复调用值，并在布局处理和最后引用析构后恢复原返回错误；消息返回值保持原样。没有新增轮询或动态分配。

扩展回调内释放最后引用后，两架构均 **97/97**。完整串行回归为 x64 **46/53**（118.43 秒）、Win32 **46/51**（109.58 秒）；原标题 180、镜像 48、观察钩子 34、透明表面 23 项均通过。两架构完整背景证明均有 2 项失败；x64 直接子控件像素用例有一次合并更新。颜色 / 旧 DPI 前台条件与默认注册 126 / Qt 监听失败均未豁免。

当前真实系统像素矩阵为 x64 **18/21**、Win32 **21/21**。x64 三个镜像用例拒绝：首个记录 Qt6111QWindowToolSaveBits 遮挡，另两个有消失区间和合并帧；不将原因归给消息错误值修复，也不以此前版本成功覆盖。本轮实际软件观察为 **5/7**，新增 Qt Designer（仅该可执行文件及所观察窗口，不代表整个 Qt 工具包）。Chrome、VS Code 仍无安全原行位置；全部实际软件仍未取得完整首显像素验收。

窗口站隔离诊断未实际进入新窗口站：匿名 CreateOnly 返回 183，唯一名称创建返回 5。未请求提权、改变安全配置或切换输入桌面；已有对照仍显示同步模块注册 126，而同线程无模块消息钩子和异步 WinEvent 可注册。NULL 模块的同步 WinEvent 返回 1428，不能当有效正对照。因独立窗口站对照未完成，不能据此确认错误的窗口站 / 会话作用范围或根因。

当前证据：[title-child-evidence-3c4c79af7e5f.json](out/startup-coverage/title-child-evidence-3c4c79af7e5f.json)，账本：[installed-coverage-ledger-3c4c79af7e5f.json](out/startup-coverage/installed-coverage-ledger-3c4c79af7e5f.json)。来源原哈希和诊断进程原窗口站 / 桌面均恢复，项目自有测试进程扫描为 0；候选发布包未更新，全部交付条件继续 false。此前 bbb46cafae71 的成功记录仍保留，不能直接记为新修订验收。

## 2026-11-27：嵌套镜像标题容器（bbb46cafae71）

original-title-children.h 已增加按直接父容器方向转换的局部偏移：原标题控件始终向物理右侧平移，镜像父坐标使用相反方向，卸载恢复应用最新局部请求。布局方向变化会使原坐标租约失效，避免用过期方向恢复。没有按软件名分支，也没有新增标题带、窗口高度或后台轮询。顶层 RTL 根、混合 DPI 及纯像素标题树不在此次通过范围内。坐标映射依据公共 [MapWindowPoints 文档](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-mapwindowpoints)，并由真实镜像 HWND 的物理位置回归验证。

修复前 Win32 18 项中 8 项失败，修复后基础用例通过。扩展 48 项包含两种嵌套方向、20 次重复布局、原行透明按钮、碰撞回退、裁剪拒绝、方向变化及精确卸载恢复。早期集成断言把 84 / 36 个逻辑像素误作物理像素，保留 4 项失败日志；改成 DPI 单位后 x64 集成检查通过，Win32 三项严格合成首显 / 异步 Show / 异步 Position 均通过。本轮完整回归为 x64 **47/52**（113.14 秒）、Win32 **46/50**（103.88 秒）。原标题控件、镜像布局和跨进程附加均通过；颜色 / 旧 DPI 的前台条件、默认启动注册 126 及 x64 Qt 监听未就绪仍失败，历史间歇附加失败没有被本轮成功覆盖。

两架构在显式验证来源上的真实 Session 严格像素矩阵均 **21/21**，包含镜像标题控件的即时与两种异步显示；各有 2 个未样式化负对照和 3 个撤销 / 后建线程 / 跨线程合约通过。x64 首轮三个新参数未在手动工具白名单内，以退出码 2 在启动前拒绝；更新类型校验和原控件像素开关后仅重跑三项，记录分开保留。没有放宽原控件像素、客户区、归属、遮挡或合并帧判定。

新修订实际软件私有桌面观察仍为 4/6：7-Zip、字符映射表、版本对话框、jconsole 有可用原行；Chrome、VS Code 无安全位置且绘制数为 0。全部仍是元数据观察，未达到真实软件完整首显像素验收。默认来源 126、纯客户端标题、顶层 RTL / 混合 DPI、广泛性能与全软件启动覆盖继续未完成。

证据：[mirrored-title-evidence-bbb46cafae71.json](out/startup-coverage/mirrored-title-evidence-bbb46cafae71.json)，账本：[installed-coverage-ledger-bbb46cafae71.json](out/startup-coverage/installed-coverage-ledger-bbb46cafae71.json)。所有本轮实验来源已恢复原哈希，测试进程扫描为 0，候选发布包未更新。旧版本的软件观察与像素成功不自动记到新修订。

## 2026-11-27：实际标题首帧观察工具与空间负例

生产样式 / 桥接字节仍为 5958ce4d0e89 / 0e92d2f4294f；手动工具修订为 821990078b10。本轮增加三个圆形按钮的空间轮廓判定，避免以总灰色像素数认定注入成功；两架构各 43 项合约通过。窗口出现前另检查完整自有背景，区域外的变化也必须拒绝，两架构各 7 项真实合成输出合约通过。完整桌面像素仅作内存比较，不导出；存图仍限于本次拥有窗口的 200×160 区域。

实际软件试验均未通过首帧验收：初次 7-Zip 基线未就绪；初次字符映射表 / 版本对话框取得圆形按钮帧，但归属区间或合并更新不满足要求。补齐完整背景后，出现遮挡或无有效目标帧；最后的前台授权检查失败，两次 7-Zip 尚未 ResumeThread 即终止本次自有试验，不能称为有效的未注入负对照。工具仅允许本次创建 PID 的策略，不对实际桌面发布全软件策略；不使用调试器或 API 拦截器。它只验证原标题区，不能代替客户端内容、全部窗口和默认自然启动验收。

共享采样器默认分类逻辑未变。修改后重跑已有 10 个呈现用例：x64 **10/10**，Win32 **9/10**；Win32 嵌套控件异步 Position 的一次合并更新为 styled=77 / unstyled=0 / coalesced=1，失败保留。两项新空间测试是完整回归之后新增的定向验证，没有将此前 46 / 44 项完整回归分母改写。

主动桌面全局消息钩子的实验来源在撤销后仍被映射，直接恢复写入失败。已将经哈希验证的项目映像改名保留，在原路径以 CreateNew 重建原始精确字节；后续脚本添加有界重试和同样的受保护恢复方式。三轮来源均已恢复原哈希，无测试夹具进程残留，未结束任何用户进程。首轮原时间戳恢复未验证，不声称完全恢复时间元数据。

最新证据：[actual-caption-evidence-5958ce4d0e89.json](out/startup-coverage/actual-caption-evidence-5958ce4d0e89.json)。实际首帧负对照、可用前台条件、纯客户端标题的安全插入以及默认注册 126 继续列为未完成项。

## 2026-11-27：原标题布局观察钩子合约修复与当前回归

修复 title-layout-observer.h 对调用线程 LastError 的干扰：观察前后处理、异常和回调内卸载均恢复传入值，再交给后续钩子；后续钩子的返回值和错误值保持原样。新增真实消息链合约，修复前 Win32 34 项中 9 项失败，修复后两架构均 34/34。原标题控件布局 180/180、透明按钮表面 23/23 均通过。没有增加标题带、窗口高度、轮询或热路径分配。

当前完整串行回归为 x64 **39/46**、Win32 **40/44**。默认启动注册仍报 126；颜色和旧 DPI 的前台条件失败保留。x64 隐藏标题窗口接管、同线程第二窗口附加出现间歇失败；增加仅在失败时输出的诊断后，两项定向复测通过，尚未确认根因，不能覆盖完整回归失败。

当前字节在显式、逐字节验证来源上的真实 Session 严格像素夹具：x64 **17/18**、Win32 **18/18**；x64 原行直接子控件用例有一次合并更新，仍不通过。两架构未样式化负对照均拒绝，三个消息路由合约均通过。该来源不是默认缓存的注册修复。

真实软件私有桌面观察新增字符映射表、系统版本对话框、Java Swing，连同 7-Zip 共 4 项通过隐藏接管和可用原行绘制检查；Chrome、VS Code 两项仍没有安全原行插入位置、绘制数为 0。六项均未取得实际软件的完整首显合成帧，不能记为启动无闪变验收。Java 仅观察 jconsole 窗口，不代表整个 JDK 软件覆盖。

证据：[title-observer-evidence-5958ce4d0e89.json](out/startup-coverage/title-observer-evidence-5958ce4d0e89.json)，当前状态：[current-acceptance.json](out/startup-coverage/current-acceptance.json)，安装记录账本：[installed-coverage-ledger-5958ce4d0e89.json](out/startup-coverage/installed-coverage-ledger-5958ce4d0e89.json)。两处实验来源原哈希已恢复，测试夹具进程扫描为 0。以下章节保留历史修订，历史通过项不自动提升为当前版本验收。

> 最新实现：样式 cbd90929ca0f、稳定桥接 0e92d2f4294f。本轮生产字节未变；新增 Win32 真实系统入口、双架构同时运行及无入口调试器的实际软件观察。全软件、默认自然启动全程无闪变及全部原标题控件覆盖仍未通过，completionAllowed=false。

## 2026-11-27：双架构真实系统入口与实际软件续测

当前结构化证据为 [synchronous-origin-evidence-cbd90929ca0f.json](out/startup-coverage/synchronous-origin-evidence-cbd90929ca0f.json)，入口见 [current-acceptance.json](out/startup-coverage/current-acceptance.json)。本轮只修改手动观察测试及辅助头；生产样式、桥接、Session 和已有 CTest 字节 / 源码未变。下方历史阶段中的“Win32 尚未真实注册”等表述保留当时状态，以本节的新证据为当前结论。

### 两个独立来源同时运行

当前 Win32 桥接字节写入此前已可注册的 x64 来源位置后，CREATE / NAMECHANGE 的进程及桌面范围四项注册均成功，真实 Session 目标检查也通过。因此此前按旧文件架构限定可复用来源的推断不成立。Win32 严格系统路径像素矩阵为 **15/18**：原生立即显示、创建中自显示、嵌套标题控件分别合并 2、1、1 次合成更新，仍判失败。取得帧的未样式化计数均为 0；两个关闭早期消息路径的负对照 styled=0、unstyled=63 / 87，均正确拒绝。原始日志没有用后续重试覆盖。

为验证两个架构同时就绪，791 个先前未试的 x64 来源候选中检查到第 268 个时找到第二个可注册位置；前 267 个失败，其余 523 个未继续扫描。两处来源分别使用当前 x64 / Win32 桥接的全部字节，独占写入前校验备份和原哈希，测试后恢复原字节及时间。生产代码没有扫描、替换旧来源的回退。

StartupOriginSessionTests 的两种并发模式使用同一个新建私有桌面。双方完整策略及消息钩子就绪后才分别释放目标的首个 HWND 创建；两目标均完成后才允许任一 Session 撤销。当前构建四项运行全部通过：后建 GUI 线程各目标 **78/78**，跨线程各目标 **92/92**（含撤销后新 HWND 保持未修改）；各控制端 **17/17**。当前桥接映像归属、实验 API 拦截器缺席、正常退出和原文件恢复均检查。它证明这两处显式来源的并行能力，不证明默认缓存注册或真实桌面的逐帧首显。

### 126 的有界对照

新增 --origin-local-registration 在私有桌面比较同一模块内同一回调、同一当前线程，只改变 hMod；WH_CALLWNDPROC / WH_CALLWNDPROCRET 在双架构均得到：空 hMod 成功，当前包的新来源 hMod 失败 126，当前字节位于已注册来源时成功。所有临时钩子均移除。另保留同字节副本与硬链接在不同路径注册失败的记录。

这一模式与 [JUCE #1793 的会话级钩子模块表耗尽报告及后续修复](https://github.com/juce-framework/JUCE/issues/1793)相符，仍是推断：本机未读取内核模块表或测定其容量，不能宣布最终根因。当前项目的进程内线程钩子已使用空 hMod。跨进程 / 全桌面路径继续遵循 [Microsoft 的模块与双架构要求](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwindowshookexw)，不能把局部空模块成功代替全局注入。未重启、注销、停止其他软件或修改系统安全设置。

### 正常进程创建的实际软件观察

新增 --application-session 通用观察入口：CreateProcess 以初始挂起方式创建自有进程，先发布真实系统策略和消息钩子，再恢复首条应用指令；没有入口断点、本地 API 拦截或软件专用注入适配。私有桌面与 Job 限定影响范围，Chrome / Code 的资料和扩展参数仅用于隔离本轮测试数据。窗口自身的所有权、隐藏接管来源、可用按钮行和实际绘制分别记录。

| 当前实际软件观察 | 检查 | 隐藏期接管 | 原行按钮可用且有绘制 |
| --- | --- | --- | --- |
| 7-Zip | 14/14 | 是 | 是，CaptionPaints=2 |
| Chrome | 13/14 | 是 | 否，OriginalTitle=2 / CaptionPaints=0 |
| VS Code | 13/14 | 是 | 否，OriginalTitle=2 / CaptionPaints=0 |

Chrome / VS Code 继续失败，不能因 Owner 存在就算样式覆盖。它们的纯客户端绘制标题仍没有通用安全预留；没有增加标题栏、覆盖原控件或引入按软件分支。当前输出的 hiddenAttachedWindows 明确只表示接管，usableOriginalRowWindows 才记录可用位置与绘制；首轮旧字段 hiddenStyledWindows 的命名已更正，首轮原始记录仍保留。

这三项均未执行活动桌面合成器首帧采样，不是自然双击启动或全程零闪变验收。新的包内显式来源负对照在注册返回 126 时保持目标初始挂起并清理；它不走默认缓存分支。所有实际目标都先恢复样式，再只关闭或清理本轮 Job 内进程；注册 / 作业分配失败也有自建根进程兜底清理。两个原来源最终哈希恢复，未发现自建测试进程残留。

- 当前双架构手动构建：origin-observation-final-build-{x64,Win32}.log。
- 并行运行和还原：dual-registered-origin-final-session-evidence.json；前一轮双架构记录也保留。
- Win32 像素与契约：same-known-origin-Win32-bridge-Win32.json。
- 模块参数及别名：origin-local-module-comparison.json、origin-alias-evidence-x64.json。
- 实际软件：system-application-final-trials-x64.json、system-application-final-trial-inputs.json；首轮 system-application-trials-x64.json 保留。

既有生产完整回归仍为 x64 **42/45**、Win32 **40/43**；本轮未因手动测试变更重跑未修改的完整套件。默认来源 126、纯绘制标题重排、缺失 / 合并采样区间、其余安装软件和性能负载仍待完成。运行包没有更新，目标继续进行中。

## 会话隔离与缓存并发发布（cbd90929ca0f）

真实系统钩子回归复现了普通 Session 清理会撤销同一控制窗口上另一实例策略的问题（修复前 parent-checks=8 / failures=1）。StopStartup 现在只移除值与本实例钩子完全相等的发布属性；消息过滤器的允许状态由实例记录，若另一监听仍有策略，旧实例不能重置其采用通知过滤器。真实来源实验同时验证未监听的普通实例销毁及旧实例被替换后停止，都保留当前监听。新增跨架构 startup_session_policy_isolation 直接 Windows 属性合约，每架构 9 项；它不安装系统钩子，不能替代 Win32 的真实同步注册。

缓存原八线程竞争在未改变线程时序的诊断中复现，五个发布者返回 ERROR_SHARING_VIOLATION（32）。完整校验读租约与竞争重命名的临时删除访问存在冲突窗口。CacheFile 现在在冷发布或共享冲突时，以物理目录的卷 / 文件编号建立有界互斥；取得互斥后重新打开和逐字节比较，再决定是否发布。已有且验证成功的缓存仍直接返回，不为快路径增加互斥或轮询。拷贝、刷新、原子重命名、版本冲突拒绝和不可变读租约均保留。

用户缓存目录可以被同一用户的多个登录会话访问，互斥使用 Global 命名空间；没有更改系统安全设置或请求提权。命名空间选择依据 [Windows 内核对象命名空间说明](https://learn.microsoft.com/en-us/windows/win32/termserv/kernel-object-namespaces)。混合 x64 / Win32 的 8 进程用例覆盖两个包目录、路径别名、相同与冲突字节；成功版本必须与最终文件完全一致，冲突版本返回 1306，最终文件完整且无残留临时文件。没有据此声称真实跨登录会话已运行验收。

会话隔离修复后，x64 指定可注册来源的受控系统消息像素试验为 16/18；两个失败分别合并了 1 和 3 次更新，均保留为失败，未丢弃缺口或重试后覆盖记录。所有取得的可见帧 unstyled=0，但这不能证明缺失区间无闪变。负对照 styled=0 / unstyled>0 继续失败。此前 ba201b3e2f19 的 18 个有效通过记录属于历史修订，不作为当前 18/18。缓存修复只改变普通缓存发布路径；这些指定来源试验走逐字节验证的显式来源分支，样式 / 桥接 DLL 字节未因此改变。

以下保留之前的完整验证与失败记录。当前完整回归及缓存压力结果以 current-acceptance.json / 最新缓存证据为准，未将旧修订的成功提升为当前交付完成。



最终串行完整回归：x64 **42/45**（110.12 秒），Win32 **40/43**（101.49 秒）。x64 剩低完整性启动、同步启动和 Qt 桌面启动未就绪；Win32 剩前两项默认注册失败，以及嵌套标题控件异步 Show 的一次合并更新。后者 styled=68 / unstyled=0 / coalesced=1，其正文、控件像素和几何检查通过，但缺失区间仍不验收。当前颜色、旧 DPI、跨进程样式、SDK ABI、会话隔离及桥接直接合约均通过；之前的失败日志保留。

最终 Global 互斥实现的缓存合约在两架构各 **1,000/1,000** 轮通过，每轮 19 项，含 8 个并发发布者；总计 16,000 次线程发布尝试。混合进程相同内容为 8 个成功；冲突内容为 4 个成功、4 个版本不匹配，最终完整文件未被另一版覆盖，没有临时文件残留。真实 x64 Session 的普通 / 被替换实例隔离在缓存最终构建后复核，parent-checks=15 / failures=0。测试进程清理扫描为 0，复用来源的原 SHA-256 已恢复。

当前证据：[session-cache-evidence-cbd90929ca0f.json](out/startup-coverage/session-cache-evidence-cbd90929ca0f.json)，状态：[current-acceptance.json](out/startup-coverage/current-acceptance.json)。缓存头文件散列单独记录，控制器可执行文件也记录完整散列，避免仅凭未变的样式 DLL 名称混用缓存修复前后的控制器。所有交付条件继续为 false；69 条非系统安装记录的当前修订覆盖账本没有把自有夹具算作实际软件通过。


## 正式 Session 的首显前消息路径（ba201b3e2f19）

Session 在两份原有策略全部发布后，事务式注册 WH_CALLWNDPROC / WH_CALLWNDPROCRET。任一入口或钩子失败都会撤销整组策略、钩子、映射和文件租约，不能以仅 WinEvent 的状态返回默认路径就绪。停止时先撤销所有策略属性，再撤销两个消息钩子和 WinEvent 钩子，最后关闭映射与租约。

消息入口只处理创建完成、标题更改和实际显示消息，仍调用同一版本化通用 HWND 策略入口。它按隐藏顶层窗口、真实所属线程 / PID、已接管状态、策略发布及原窗口类型判定；跨架构在控制器线程投递的回调会提前拒绝。无软件名、框架私有布局或启动空闲轮询。WM_CREATE 内自显示以及 API 返回后才投递的异步显示不再只依赖稍后的 CREATE WinEvent。

手动来源实验把**当前桥接字节**短暂放到一个已验证可注册的旧绝对来源，并使用完整逐字节校验和只读租约调用真正的 Session。原文件先备份，只有独占读写及预期 SHA-256 一致才写入，退出后逐字节恢复；这条实验不加载旧样式实现，不进入默认发布路径，也不能代表新 canonical 来源已注册成功。x64 有可用实验来源；Win32 尚无对应可用来源。

x64 正式 Session 的像素用例覆盖两种标题类型的三种显示时机、新 GUI 线程自显示，以及绘制 / 子 HWND / 嵌套标题控件与异步 ShowWindowAsync / SWP_ASYNCWINDOWPOS。逐帧条件仍拒绝未样式化、正文空白、采样合并、不可用、消失、遮挡、错位、多根窗口和原控件像素被覆盖。初次正式回归有两项因自有首显元数据竞争被严格拒绝：LocalThreadStartupTests 的呈现夹具缺少已存在的 SampleProperty 标记。仅为该自有夹具补齐标记后，原有最多一次、精确拥有窗口 / 位置 / z-order 重查可用；采样器和归属算法未放宽，两份旧失败日志保留。相同修正后的未样式化负对照仍失败。

系统钩子消息用例另验证不加载 LocalStartupExperiment.dll；撤销正式 Session 后再创建 HWND，要求其无注入所有权和请求属性。原标题控件用例同时核对原行内位置、窗口 / 客户区 / 嵌套容器尺寸和卸载后精确恢复。完整结果和源文件散列见 out/startup-coverage 的 message-session 证据；以下章节保留此前修订及失败记录，不作为当前二进制的重新验收。



本轮完整串行回归：x64 **32/44**（117.99 秒）、Win32 **26/42**（129.95 秒）。其中 x64 5 个、Win32 10 个旧 API 路径的组合像素试验失败，包含采样合并、消失、遮挡或未样式化观测；颜色 / 旧 DPI / 跨进程等前台条件失败与默认注册 126 均未豁免。Win32 的最小样式检查也失败。x64 SDK ABI 合约完整回归和首次定位复测均失败，改为不依赖控制台宽字符编码的数字诊断后通过；没有修改运行时行为，根因仍未确认，复测通过不覆盖旧失败。

正式 Session 在指定可注册来源下共有 **18 个受控像素用例的有效通过记录**：首轮 16 个通过，两个首显归属失败按上述夹具标记修正后单独通过；10 个合成 / 原控件类型均在首轮通过。负对照仍是 styled=0 / unstyled>0，包括修正标记后 styled=0 / unstyled=82。后建线程 / 跨线程消息检查分别 78 / 92 项通过，包含撤销后新 HWND 不再接管。普通消息检查为 35 项通过，未额外启用该组的撤销后建窗仪表。证据：[message-session-evidence-ba201b3e2f19.json](out/startup-coverage/message-session-evidence-ba201b3e2f19.json)，当前状态：[current-acceptance.json](out/startup-coverage/current-acceptance.json)。这些结果限定为 x64、指定测试来源和自有夹具，不能替代两架构默认自然启动与实际已安装软件验收。


另完成 413 个此前未测试的既有 Win32 DLL 绝对来源探测，全部在私有桌面注册失败，错误集合为 126；逐个校验源字节未变，没有调用旧样式实现或加入自动来源替换回退。完整数据见 [existing-origin-scan-Win32-summary.json](out/startup-coverage/existing-origin-scan-Win32-summary.json)。这扩充了已验证的失败来源集合，仍不能直接确认系统内部表的根因。

## 嵌套 HWND 标题行与首显归属时序（8433ed1922d6）

[original-title-children.h](original-title-children.h) 现在可穿过保持不动的客户区容器，选取完整位于原标题行中的 HWND 控件组。每个组的请求 / 实际位置按直属父窗口坐标保存，只平移最上层合格标题组，不会把其内部叶控件再移一次。根窗口、客户区、祖先容器及正文 HWND 保持原几何；按钮仍在原控件左侧、原标题行内，不新增标题栏。动态布局按最新应用请求还原，并校验最终根坐标，避免应用重入修改祖先位置后沿用旧预检结果。

这项变化按窗口层级、DPI、裁剪和公开命中结果判断，没有软件名、窗口类名或框架私有布局适配。祖先的有效客户区必须容纳平移后的控件；按钮区域和它左侧仍需通过祖先的公开命中验证。未知交互区域、裁剪、RTL / 不兼容 DPI 的祖先路径、身份或根坐标变化、预算不足均保留原控件并报告不可用。位图 / GPU 纯绘制控件没有因此获得通用重排能力。

回归最初为 163 项、3 失败：嵌套控件未能留出按钮空间、重布局和最新局部坐标跟踪失败。当前双架构各 180 项通过，新增检查覆盖两级客户区、标题组叶控件不重复平移、20 次宿主布局不累积偏移、40 次正文重绘不重跑根 / 祖先前缀探测、原命令路由、最新局部尺寸还原、祖先裁剪 / 缩小、交互前缀、同根换父、探测时销毁及重入祖先移动。工作界限仍为 512 次子树访问、64 个控件组、64 层、262144 个目标占用像素；目标与祖先前缀命中探测共享 65536 次上限，未增加空闲轮询或鼠标移动路径的层级扫描。

新增真实 DirectComposition 嵌套客户区夹具，标题控件保留独立 HWND / 合成内容。普通显示、ShowWindowAsync、SWP_ASYNCWINDOWPOS 各一项，每架构三项；捕获继续检查按钮颜色、正文蓝色、原控件青色、祖先 / 根窗口 / 客户区几何以及卸载还原。

| 当前完整 Release 回归 | x64 | Win32 |
| --- | --- | --- |
| 完整 CTest | 38/43，105.32 秒 | 37/41，96.09 秒 |
| 原标题 / 表面检查 | 180/180，23/23 | 180/180，23/23 |
| API 入口 / 跨线程异步检查 | 50/50，89/89 | 50/50，89/89 |
| 首显归属反例检查 | 13/13 | 13/13 |
| 严格合成首显像素夹具 | 10/10 | 10/10 |

这 20 个受控像素用例的未样式化、空白、合并更新、不可用、消失、遮挡、错位和多根窗口计数均为 0，只代表对应自建窗口类型和显示路径。默认注册 126 在两架构仍使低完整性 / 同步启动失败；x64 Qt 桌面监听仍未就绪。两架构的颜色与旧 DPI 用例被“自有样本丢失前台”的观察门槛拒绝，其中颜色用例在注入前基线即失败；仍记为失败 / 未验证，没有据此断定运行时根因，也没有放宽前台要求。

### 遮挡诊断与有界归属重查

新增首次失败快照，在观察发生时保存目标 / 阻挡窗口的 HWND、PID、所有者、根所有者、Job 归属、可见 / cloak、样本标记、位置、类及采样帧类别，避免在窗口退出或 HWND 复用之后再查询 PID。固定的 12 轮 Win32 诊断全部失败并完整保留；其中 6 轮首次遮挡均来自本测试 Job 外的 widget_regression.exe（PID 23960，Qt 窗口），另有采样合并 / 消失等无效区间。只读确认它属于另一个项目的回归进程，没有关闭它或按软件名 / 类名将其排除。

另一条记录明确捕获到首显元数据竞争：初次拥有窗口枚举为空、目标仍选为背景，随后自有 CaptionSurface 出现，根窗口已是同一 Job 内的唯一带样本标记窗口，而已取得帧仍为 Background。这不是外部窗口遮挡，但原判据仍记 occluded=1。修正仅在此类“空快照被新出现的精确自有根 / 注册标题表面挡住”时，最多追加一次拥有窗口查询，要求唯一的新根、样本身份、原点 / 覆盖范围与新的 z-order 验证全部成立。其他遮挡不重试掉，不按同 PID 或同类名豁免；多个候选根、错位、仅有标记但不在新归属列表、未知 owned 弹窗、重查期间出现外部窗口均被真实窗口反例拒绝。

像素采集 / 分类器 startup-presentation-tests.h 的字节与前一验收快照相同，所有取得帧继续分类，未忽略过渡帧，也未改变采样合并、正文、控件像素或样式检查。额外关闭注入的负对照得到 x64 styled=0 / unstyled=83、Win32 styled=0 / unstyled=97，两者都按预期被严格像素条件拒绝，证明元数据重查不能把未样式化原画面算作成功。此前失败记录没有被本轮通过结果抹去，亦未据此把旧漏采 / 遮挡区间重新标为有效。

当前样式又在私有桌面与 Job 中复核实际软件：7-Zip 18/18；Chrome / VS Code 各 17/18，后两者仍失败于原标题安全位置 / 按钮绘制。三者的隐藏接管来源、还原和正常退出通过；全部实际软件的 startupPixelAccepted 仍为 false。软件覆盖台账已更新到本修订，未测项没有自动借用同类夹具通过。

证据：

- [当前源码、二进制与所有结果](out/startup-coverage/nested-title-and-attribution-evidence-8433ed1922d6.json)、[当前验收状态](out/startup-coverage/current-acceptance.json)。
- [x64 完整回归](out/startup-coverage/nested-final-ctest-x64.log)、[Win32 完整回归](out/startup-coverage/nested-final-ctest-Win32.log)，逐项日志为 nested-final-details-{x64,Win32}.log。
- [嵌套标题修正前](out/startup-coverage/nested-title-before-Win32.log)、[新增嵌套像素 / 归属检查](out/startup-coverage/nested-attribution-Win32.log)。
- [原首显元数据竞争](out/startup-coverage/nested-composition-pixels-Win32.log)、[12 轮全部诊断结果](out/startup-coverage/occlusion-identity-Win32-trials.json)。
- [x64 未注入负对照](out/startup-coverage/nested-unstyled-control-x64.log)、[Win32 未注入负对照](out/startup-coverage/nested-unstyled-control-Win32.log)。
- [软件覆盖缺口台账](out/startup-coverage/installed-coverage-ledger-8433ed1922d6.json)、[7-Zip](out/startup-coverage/nested-actual-7zip.log)、[Chrome](out/startup-coverage/nested-actual-chrome.log)、[VS Code](out/startup-coverage/nested-actual-code.log)。

完整交付目标保持不变，未标记完成。

以下为历史阶段记录。

> 历史阶段状态：样式 4151dc61ba98、稳定桥接 5c40dc658da7、实验与夹具 789aa78ef531。完整串行回归 x64 36/39、Win32 34/37。受控像素用例为 x64 7/7、Win32 6/7 严格通过；Win32 一个异步原子 HWND 控件场景有一次遮挡，仍记失败。默认同步注册仍报 126，Chrome / VS Code 仍无原标题安全空位。全软件自然启动全程无闪变尚未验收，completionAllowed=false。

## 线程退出清理、完整回归与注册作用域对照（4151dc61ba98）

修复 [title-layout-observer.h](title-layout-observer.h) 中 Storage 的 TLS 析构：删除析构时调用 Stop / UnhookWindowsHookEx 的路径，避免在 TLS / 加载器锁环境执行 USER32。该观察器总在所属 GUI 线程安装钩子；线程退出时由 Windows 处理其线程钩子，正常最后一个窗口释放仍显式卸载。没有增加软件、窗口类名或框架私有布局适配；原标题控件左侧、原行内注入规则未变。

| 当前完整 Release 回归 | x64 | Win32 |
| --- | --- | --- |
| 完整 CTest | 36/39，100.45 秒 | 34/37，90.03 秒 |
| 原标题 / 表面检查 | 154/154，23/23 | 154/154，23/23 |
| API 入口 / 跨线程与异步检查 | 50/50，89/89 | 50/50，89/89 |
| 严格合成像素夹具 | 7/7 | 6/7 |

两个架构的完整套件先后执行，覆盖已加入的四个异步标题控件夹具。x64 的失败仍为低完整性 / 同步启动注册 126，以及 Qt 桌面监听未就绪。Win32 的失败为低完整性 / 同步启动注册 126，以及 original_title_child-controls_async_position_pixels 中 occluded=1；该场景已采到 89 个样式化帧，未样式化、空白、合并更新、不可用、消失、错位和多根计数为 0，但遮挡区间未验证，仍不得算作全程通过。此前各阶段的采样合并、遮挡或首次所有权失败均保留，未靠复跑改写。

手动启动入口探针新增窗口站对照，仍不进入默认构建、运行包或 CTest。最初使用命名窗口站，两架构 CreateWindowStation 均被以 5 拒绝；[微软文档](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-createwindowstationw)说明指定名称需要管理员身份。随后改用系统生成名称，两个架构均成功创建此前不存在的非交互窗口站、切换自有探针进程、创建私有桌面及自有子进程。DLL 加载和子进程正常退出通过，WinEvent / CBT 注册仍均为 126，未投递回调。该失败因此不局限于原交互窗口站，但尚未确认全局资源表耗尽或其他根因。没有提权、修改 DACL、安全设置、注销、重启、切换输入桌面或关闭用户程序。失败的命名步骤明确记录 registrationAttempted=false，不计作已测试注册。

原窗口消息新增返回耗时记录，只用于自有夹具。在 Win32 私有桌面的后建 GUI 线程中，原 WM_ACTIVATE (0x6) 回调分别耗时 2016 / 2015ms，后续才出现 IME_SETCONTEXT。仅说明阻塞位置和时序，不能由此认定输入服务根因。尝试跳过隐藏创建期间的提前帧重算后仍为 2015 / 2016ms，没有改善，chrome.cpp 已完整还原该实验前内容；该候选不保留在实现中。新增计时不证明广泛软件性能，也不解除原偶发 WM_CREATE 自显示问题的追查要求。

当前样式 DLL 又在自有私有桌面与 Job 中复核三款实际软件：7-Zip 18/18；Chrome、VS Code 各 17/18，仍失败于可用原标题按钮位置 / 实际绘制检查。三个程序的隐藏接管来源、还原及正常退出通过，没有实际软件逐帧结论。

只读刷新整机软件盘点得到原始卸载项 370、Appx 116；按之前口径排除 SystemComponent / Framework 后仍是 69 / 89，开始菜单记录 189、快捷方式 168，未发现读取错误。这些记录互相重叠，包含驱动和运行库，不是已验证 GUI 程序数。新增覆盖台账逐项列出 69 个非系统卸载记录，当前仅三个有此修订的受控软件观察，全部 startupPixelAccepted=false；未测项没有按“框架相同”自动计作覆盖。

当前精确证据与日志：

- [源码 / 二进制、对照和范围](out/startup-coverage/observer-tls-and-station-evidence-4151dc61ba98.json)、[当前验收状态](out/startup-coverage/current-acceptance.json)。
- [x64 完整套件](out/startup-coverage/observer-tls-final-ctest-x64.log)、[Win32 完整套件](out/startup-coverage/observer-tls-final-ctest-Win32.log)，逐项输出保存在 observer-tls-final-details-{x64,Win32}.log。
- [新窗口站 x64](out/startup-coverage/station-auto-x64.log)、[新窗口站 Win32](out/startup-coverage/station-auto-Win32.log)。
- [原消息耗时](out/startup-coverage/original-message-duration-Win32.log)、[无改善且已撤回的帧重算对照](out/startup-coverage/hidden-frame-deferral-Win32.log)。
- [当前软件盘点](out/startup-coverage/installed-inventory-refresh-20261127.json)、[逐项覆盖缺口](out/startup-coverage/installed-coverage-ledger-4151dc61ba98.json)。
- [7-Zip](out/startup-coverage/observer-tls-actual-7zip.log)、[Chrome](out/startup-coverage/observer-tls-actual-chrome.log)、[VS Code](out/startup-coverage/observer-tls-actual-code.log)。

仍需推进默认同步入口、纯绘制标题的通用预留、自然启动及其他窗口路径、实际软件逐帧覆盖、采样遮挡归因和广泛负载性能。未标记完成。

以下为历史阶段记录。

> 历史阶段状态：样式 dc6316c4cc31、稳定桥接 5c40dc658da7、实验启动与夹具修订 88d3b8cf6449。两架构各 50 项 API 契约、89 项跨线程与异步窗口检查、154 项原标题检查及 23 项表面检查通过；新增八个异步合成像素夹具通过。实际 7-Zip 18/18，Chrome / VS Code 各 17/18，仍缺原标题安全空位。默认同步注册仍报 126。最终全软件、自然启动全程零闪变未通过，completionAllowed=false。

## 跨线程和排队显示中的原标题行注入（88d3b8cf6449）

本轮没有新增软件专用分支。通用 USER32 入口按 HWND 所属 GUI 线程共享消息钩子；配置不同的并发请求不能替换存活路由，回调持有租约直到 CallNextHookEx 返回。ShowWindowAsync 与跨线程 SetWindowPos / ShowWindow 的排队显示在 API 返回后保留临时路由，显示投递、明确失败、窗口销毁、GUI 线程退出或策略撤销时释放。ShowWindow 的 FALSE 表示原可见性，不能当失败取消。原参数、返回值、调用次数及 LastError 合约保持。

仅保留 shared_ptr 的第一版仍失败：安装钩子的短命调用线程退出后，Windows 会撤掉它安装的钩子。诊断中保留调用线程直到显示时通过，恢复“调用线程退出后 GUI 才处理显示”后，改由已有常驻安装线程安装跨线程请求才通过。当前 GUI 线程可自行安装并在其生命期内使用钩子，省去常见创建路径的一次跨线程安装往返；未据此宣称整机性能提升。线程退出等待回调只 SetEvent，由安装线程收回租约，没有空闲轮询，也没有在等待回调、TLS 或 DllMain 中执行 USER32 清理。

异步回归最初 89 项中 12 项失败，原始日志保留为 async-before-Win32.log。当前双架构各六个相关 CTest 用例全部通过：API 契约 50/50，跨线程/异步真实窗口 89/89，原标题 154/154，表面生命周期 23/23，并覆盖窗口销毁、失败请求、线程退出、撤销、并发调用、安装器取消与两个端点生命期。当前外部夹具还验证全部窗口完成后，安装器仍就绪而活动路由数为零。

新增合成夹具在原有隐藏窗口中通过 WM_SETTEXT 提供标题，再由另一线程排队显示；该线程退出之后，GUI 才开始处理显示。客户区绘制控件和直接子 HWND 控件各覆盖 ShowWindowAsync 与 SWP_ASYNCWINDOWPOS。按钮仍在原控件左侧、原标题行内，原控件像素保留，原窗口和客户区尺寸不变，退出前还原。

| 严格异步像素夹具 | x64 样式化样本 | Win32 样式化样本 |
| --- | --- | --- |
| 原绘制控件 / ShowWindowAsync | 66 | 69 |
| 原绘制控件 / 异步 SetWindowPos | 87 | 81 |
| 原子 HWND 控件 / ShowWindowAsync | 66 | 67 |
| 原子 HWND 控件 / 异步 SetWindowPos | 80 | 87 |

这八个用例的无样式、空白、合并更新、不可用、消失、遮挡、错位和多根窗口计数均为 0。它们仅证明本轮受控窗口类型和显示路径，不是实际软件或自然启动的全程像素验收。

本轮较早的完整套件（实验 7521f63f7557，尚未加入上述四个新夹具）为 x64 32/35、93.13 秒；Win32 30/33、82.19 秒。两架构同步/低完整性启动注册仍报 126，x64 Qt 桌面监听未就绪；Win32 原绘制标题像素用例有一次遮挡，仍记失败。更早的 Win32 完整轮次有 3 / 11 次合并更新，日志也保留。新增异步夹具通过没有抹去这些失败。加入夹具后当前登记 x64 39、Win32 37 个测试；最终源码只复跑了每架构六个相关契约/生命周期用例和四个新增像素用例，不把之前完整套件冒充当前 39 / 37 项全跑结果。

实际软件用当前 DLL 在自有私有桌面和 Job 中复核：7-Zip 18/18；Chrome 与 VS Code 各 17/18，失败仍是没有可用原标题按钮位置。三个程序的隐藏接管来源、还原及正常退出检查通过，没有实际软件逐帧通过结论。实验仍依赖显式入口门控，未接入默认 Session 或运行包。短暂重叠的非像素诊断日志单独保存，最终相关契约与软件观察已串行复核；没有关闭用户软件或改变系统安全设置。

当前证据：

- [精确源码/二进制散列及范围](out/startup-coverage/startup-async-original-title-evidence-88d3b8cf6449.json)、[当前验收状态](out/startup-coverage/current-acceptance.json)。
- [x64 八项类型组合中的四项像素记录](out/startup-coverage/async-title-pixels-x64.log)、[Win32 四项像素记录](out/startup-coverage/async-title-pixels-Win32.log)。
- [x64 相关契约](out/startup-coverage/async-title-contracts-x64.log)、[Win32 相关契约](out/startup-coverage/async-title-contracts-Win32.log)。
- [较早完整 x64 套件](out/startup-coverage/async-verified-ctest-x64.log)、[较早完整 Win32 套件](out/startup-coverage/async-verified-ctest-Win32.log)，对应详细日志以 async-verified-details 开头。
- [7-Zip](out/startup-coverage/async-title-actual-7zip.log)、[Chrome](out/startup-coverage/async-title-actual-chrome.log)、[VS Code](out/startup-coverage/async-title-actual-code.log)。

下一步仍需解决默认同步入口 126、纯客户区绘制标题的通用安全预留、自然启动与其他窗口路径、全部已安装软件逐帧覆盖及广泛负载性能。当前没有标记完成。

以下为历史阶段记录。

> 历史阶段状态：样式修订 dc6316c4cc31、稳定桥接 5c40dc658da7、实验启动路径 ddf83ac41ac0。两架构各 154 项原标题检查、23 项显示 API 准备契约和六个受控像素用例通过。完整回归 x64 31/34、Win32 30/32；默认同步注册仍报 126，x64 Qt 桌面监听未就绪。实际 7-Zip 为 18/18，Chrome / VS Code 各 17/18，后两者仍无安全空位。实验路径未接入默认启动或运行包，整体交付仍未通过，completionAllowed=false。



## 公开显示 API 前置准备（实验 ddf83ac41ac0）

[api-route.h](startup-bridge/api-route.h) 在进入原 ShowWindow 或带 SWP_SHOWWINDOW 的 SetWindowPos 之前，直接向原通用桥接尝试隐藏准备。后续消息仍原样交给系统，已有所有权或准备请求使重复转发快速返回。参数、原函数调用次数、返回值和 LastError 保持；隐藏请求及无效 ShowWindow 命令不触发新的准备。没有软件名称、框架 ABI 或额外标题行分支。当前线程安装局部路由时直接使用自身 PID，省去 OpenThread / GetProcessIdOfThread / CloseHandle；异线程的所属进程校验仍保留，没有据此宣称整机性能提升。

新增 [startup-api-entry-tests.cpp](startup-api-entry-tests.cpp)：测试拥有的原 API 函数在发送任何显示消息之前检查准备标记。修改前，原生/客户区自绘 × Show/Position 四个组合均失败；修正后，两架构各 23 项通过。该契约使用测试回调和替代的原函数，不实际应用样式，也不证明合成首帧。真实外部进程的普通、延迟 USER32 两种入口随后各通过目标侧 75 项及父进程检查；保留首次显示、首次绘制、撤销和几何还原要求。

补充诊断给出三轮 Win32 基线，每轮目标侧 75 项通过；有标题窗口在首显回调里均已有非空标题和有效几何。此前失败的 type=1, mode=1 实际是 WM_CREATE 内自显，mode=0 才是 WS_VISIBLE 创建，现已更正解释。加入标题长度诊断本身会增加消息与时序，三次通过不能证明偶发问题已消失；前置准备契约关闭的是“不投递显示消息时，进入原公开 API 前仍未准备”的独立缺口，未证明原偶发失败根因。

| 本轮串行回归 | x64 | Win32 |
| --- | --- | --- |
| 显示 API 前置准备契约 | 23/23 | 23/23 |
| 原标题控件、恢复和扫描边界 | 154/154 | 154/154 |
| 普通 / 延迟 USER32 入口目标侧 | 各 75/75 | 各 75/75 |
| 完整 CTest | 31/34，93.29 秒 | 30/32，80.28 秒 |
| 合成标题样式化样本 | 66 | 68 |
| 原绘制标题控件样式化样本 | 79 | 84 |
| 原标题子 HWND 控件样式化样本 | 73 | 72 |

六个严格像素用例的未样式化、空白、合并更新、不可用、消失、遮挡、错位和多根窗口计数均为 0。两架构颜色与旧 DPI 检查本轮通过，前一轮前台条件丢失的失败保留在历史日志，不归因于本次 API 修改。剩余完整套件失败为两架构的低完整性/同步启动注册 126，以及 x64 的 Qt 桌面监听。只读进程盘点没有发现指定测试辅助进程残留；这不能证明 Windows 内部钩子资源表的原因。

当前实验 DLL 又在自有私有桌面和 Job 中启动实际 7-Zip、Chrome 和 VS Code：结果仍为 18/18、17/18、17/18。三者隐藏接管标记、恢复与正常退出通过，后两者仍没有安全按钮空位；没有实际软件逐帧通过结论。当前样式 DLL 仍是 dc6316c4cc31，实验 DLL 另以源码修订及二进制散列记录，避免混用证据。该路径仍需要显式入口门控，没有接入默认 Session 或交付包。

跨线程的延后标题与显示调用仍需验证、扩展；当前直接转发要求所属 GUI 线程。自然启动、默认同步注册、纯绘制标题预留、约两秒的后建 GUI 线程等待、广泛软件和负载继续待验收。

证据：

- [有效修正前契约](out/startup-coverage/api-entry-contract-before2-Win32.log)、[x64 完整回归](out/startup-coverage/api-entry-final-ctest-x64.log)、[Win32 完整回归](out/startup-coverage/api-entry-final-ctest-Win32.log)。
- [x64 构建](out/startup-coverage/api-entry-final-build-x64.log)、[Win32 构建](out/startup-coverage/api-entry-final-build-Win32.log)。
- [实际 7-Zip](out/startup-coverage/api-entry-actual-7zip.log)、[Chrome](out/startup-coverage/api-entry-actual-chrome.log)、[VS Code](out/startup-coverage/api-entry-actual-code.log)。
- [实验路径证据](out/startup-coverage/startup-api-entry-evidence-ddf83ac41ac0.json)、[当前精确散列与缺口](out/startup-coverage/current-acceptance.json)。前一快照保存在 before-api-entry-preparation-acceptance.json。

以下均为各阶段历史记录。

## 原标题控件保护与隐藏原生窗口扫描合并（dc6316c4cc31）

原生标题选择整条非客户区替换前，现在检查采样点之间的细小控件；客户区、对象、菜单、帮助和透明命中都按原控件处理。精确扫描最多 262144 次回调，候选按钮区域及其左侧验证最多 65536 次，后代 HWND 最多访问 512 个。命中测试返回错误、几何无效或扫描未完成时，不能按“没有控件”授权整条标题覆盖；改为保留原行、等待安全空位。短工具标题在原行内检查，不把行外客户区误判成标题控件。仅使用 HWND 几何和公开消息，没有软件名称或私有框架分支。

隐藏原生窗口保持合成遮蔽，应用完成首次显示及嵌套位置回调之后，在最终呈现消息中统一做一次精确扫描。原先显示与位置回调中的重复扫描已移除。命中检测在所属 GUI 线程通过 [CallWindowProcW](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-callwindowprocw) 调用当前窗口过程，保留 ANSI 转换和当前子类链；不会跨应用回调缓存过程指针。栈上探测租约在重入撤销或销毁前失效，减少逐像素的子类查询。回归覆盖原命中回调中撤销、销毁，以及 ANSI 子类链和负坐标。

共享线程布局观察器还验证了 WS_EX_NOPARENTNOTIFY、SWP_NOSENDCHANGING、独立子控件重布局、正文移动缓存和重入销毁。原标题控件移入按钮区域时，先撤下按钮表面，再让原子控件处理已提交位置；未变的标题控件和正文移动复用布局。没有新增标题行、增高窗口或恢复旧扩展带回退。

| 本轮串行检查 | x64 | Win32 |
| --- | --- | --- |
| 原标题区、交互、恢复与扫描边界 | 154/154 | 154/154 |
| 按钮表面生命周期与资源 | 23/23 | 23/23 |
| 普通 / 延迟 USER32 入口目标侧 | 75/75，各一轮 | 75/75，各一轮 |
| 完整 CTest | 28/33，88.35 秒 | 27/31，78.86 秒 |
| 合成标题样式化样本 | 67 | 67 |
| 原绘制标题控件样式化样本 | 101 | 84 |
| 原标题子 HWND 控件样式化样本 | 65 | 65 |

六个像素用例的未样式化、空白、合并更新、不可用、消失、遮挡、错位和多根窗口计数均为 0，严格用例通过。这只证明本轮受控窗口的观察区间，不代表任意软件启动或系统自然启动已经通过。先前修订 78ef95d32df4 的 Win32 普通入口曾在无边框窗口在 WM_CREATE 内主动调用 ShowWindow 时观察到首次显示无所有权、首次绘制有所有权；该失败保留于 native-controls-focused-Win32.log，后续通过不能证明已找出时序原因。

原生 620×360 夹具的隐藏启动命中回调由 78040 次减至 19510 次，减少 75%；本轮 x64 接管加首显测得 123994 微秒，旧修订 0e47c4b0aeac 为 695595 微秒，下降约 82%。Win32 本轮为 154681 微秒。它们是单个夹具的实测，包含应用命中处理和显示开销，不能作为整机性能或实际合成首帧的结论。可见接管路径仍有完整扫描成本，广泛负载性能继续待验收。

当前修订又显式入口启动了三个已安装软件，使用测试私有桌面、独立配置和自有 Job：7-Zip 18/18，Chrome / VS Code 各 18 项中 1 项失败。三者隐藏接管标记、恢复与正常退出通过；后两者仍失败于安全空位及实际按钮绘制检查，没有安装软件逐帧验收。仅此生命周期所有权不计为覆盖。

两个架构的颜色与旧 DPI 测试均报告 owned caption lost foreground，失败保留；同步启动和低完整性启动仍报 126，x64 Qt 桌面监听未就绪。纯绘制标题预留、自然启动、全部安装软件、控制台/打包/逐像素分层/提权及受保护窗口、广泛性能仍待完成。候选包没有更新，交付状态保持未完成。

证据：

- [x64 完整回归](out/startup-coverage/native-complete-ctest-x64.log)、[Win32 完整回归](out/startup-coverage/native-complete-ctest-Win32.log)。
- [x64 构建](out/startup-coverage/native-complete-final-build-x64.log)、[Win32 构建](out/startup-coverage/native-complete-final-build-Win32.log)。
- [7-Zip](out/startup-coverage/native-complete-actual-7zip.log)、[Chrome](out/startup-coverage/native-complete-actual-chrome.log)、[VS Code](out/startup-coverage/native-complete-actual-code.log)。
- [本轮标题证据](out/startup-coverage/original-title-evidence-dc6316c4cc31.json)、[精确二进制/源码散列和交付缺口](out/startup-coverage/current-acceptance.json)。上一快照保存在 before-native-control-scan-acceptance.json。

以下条目均为各自修订的历史证据。

## 空预留性能修正与公开控件能力实测（2d1a3a1bb00b）

[original-title-children.h](original-title-children.h) 的空预留或拒绝预留退出原先仍使整个客户区及子控件失效。新增用例先复现 94 项中 1 项失败；现在仅在实际请求恢复控件几何后触发重绘，两个架构各 94 项通过。没有新增标题行、改变客户区或引入软件适配分支。

新增独立的只读 [title-capability-probe.cpp](title-capability-probe.cpp)，只检查显式传入并核对 PID 的试验窗口。外部启动试验把探针放入自有 Job，四秒超时；最多遍历 512 个元素，不读取控件文本、不执行 Move。它没有进入注入模块、默认接管逻辑或交付包。公开 Transform 模式只适用于提供移动能力的元素，不能假设任意标题控件都有这一能力。[Microsoft 接口说明](https://learn.microsoft.com/en-us/windows/win32/api/uiautomationcore/nn-uiautomationcore-itransformprovider)。

Chrome 本次遍历 205 个 UIA 元素，标题区候选 2 个；VS Code 遍历 14 个，候选 4 个。已观察候选均没有 Transform 接口，movable=0，导航失败与耗尽计数均为 0。这只描述本次暴露的元素树，不证明标题内全部元素都被暴露。两者均继续失败于安全空位和绘制检查，不能由 UIA 查询成功推断按钮或启动覆盖。首次探针返回不完整报告，补上成功 HRESULT 下仍可能为空的模式指针检查后，两轮检查正常退出；初次失败保留。

| 串行检查 | x64 | Win32 |
| --- | --- | --- |
| 原标题区域、交互与恢复 | 94/94 | 94/94 |
| 完整 CTest | 25/33，83.29 秒 | 25/31，81.25 秒 |
| 独立补测：合成窗口样式化样本 | 67 | 64 |
| 独立补测：原绘制标题样式化样本 | 74 | 84 |
| 独立补测：原标题子控件样式化样本 | 78 | 64 |

完整套件中，x64 三类像素试验均失败：至少两个试验记录到外部窗口遮挡，其中 PID 20176 被确认属于另一项目的 widget_regression.exe；另一个试验没有同时记录到遮挡，却有未分类、合并更新和消失，不能排除产品或画面归属问题。Win32 两个像素试验因合并更新失败。两架构颜色测试报告前台条件丢失，默认同步注册仍报 126；x64 Qt 桌面监听未就绪。

只读确认外部回归进程退出之后，各架构仅补测一轮三类像素用例，全部通过，所有未样式化、空白、合并、不可用、消失、遮挡和位置异常计数均为 0。原完整套件仍保留上述失败，补测不改写完整套件结果，也不代表所有实际软件已无闪变。

当前修订的 7-Zip 私有桌面接管检查为 18/18；Chrome / VS Code 的接管与只读能力检查各为 21 项中 1 项失败。三者恢复与正常退出通过，均没有新的实际软件逐帧验收。WS_EX_NOPARENTNOTIFY 子控件和不经父窗口通知的独立子控件重布局还需要明确测试。自然启动、纯绘制标题预留、权限/控制台/打包/逐像素分层窗口以及广泛负载性能继续待验收。

证据：

- [空预留修正前](out/startup-coverage/title-noop-before-x64.log)、[修正后](out/startup-coverage/title-noop-after-x64.log)。
- [x64 完整套件](out/startup-coverage/title-capability-final-ctest-x64.log)、[Win32 完整套件](out/startup-coverage/title-capability-final-ctest-Win32.log)。
- [外部进程退出后的 x64 像素批次](out/startup-coverage/title-capability-quiet-pixels-x64.log)、[Win32 批次](out/startup-coverage/title-capability-quiet-pixels-Win32.log)。
- [Chrome 能力](out/startup-coverage/title-capabilities-chrome-fixed/23984-375452781-137496448-title-capabilities.json)、[VS Code 能力](out/startup-coverage/title-capabilities-code/6120-375481328-6883502-title-capabilities.json)。
- [精确散列和当前失败清单](out/startup-coverage/current-acceptance.json)，上一快照为 before-title-capabilities-acceptance.json。

以下 a2d9c7e859dc 等条目是对应版本的历史证据。


## 当前标题控件同行注入与证据（a2d9c7e859dc）

新增 [original-title-children.h](original-title-children.h) 通用预留规则，按原始命中区域和子 HWND 几何处理标题控件，不读取软件名称、窗口类名单或框架私有 ABI。仅在隐藏或合成遮蔽期间把整组独立标题控件平移到按钮右侧；保持控件尺寸、客户区和窗口外框。后续应用布局不累加偏移，退出恢复最新请求坐标。测试覆盖碰撞、缩窄、晚建控件、重入销毁及恢复过程中再次布局。

标题空位先做有界发现，再逐像素验证候选区及其左侧，避免漏掉采样行列之间的一像素控件。新增三个用例修改前均失败，修正后两架构各 93 项通过。后代 HWND 访问最多 512 个，候选区域验证最多 65536 次原始命中回调；独立控件预留另有限额。普通重绘、鼠标移动与仅移动窗口均复用现有布局。纯绘制控件占满左侧、整客户区容器或空间不足时仍待处理；这些窗口不计为成功覆盖。

| 当前串行回归 | x64 | Win32 |
| --- | --- | --- |
| 原标题区、控件交互和退出恢复 | 93/93 | 93/93 |
| 局部绘制表面生命周期 | 23/23 | 23/23 |
| 外部 API 启动前接管场景 | 75/75 | 75/75 |
| 完整 CTest | 28/33，78.64 秒 | 27/31，74.66 秒 |
| 无重定向合成：样式化样本 | 96 | 67 |
| 原标题绘制控件：样式化样本 | 101 | 83 |
| 原标题独立子控件：样式化样本 | 95 | 62 |

上述六个受控像素试验各执行一轮，未样式化、空白客户区、合并更新、不可用捕获、消失、遮挡、位置不符和多根窗口计数均为 0。首个可见样本约 148–183 ms，属于受控启动观测时间，不能作为普遍启动性能保证。新捕获诊断保留所有取得的帧，另记录目标归属和遮挡；每轮异常图使用独立文件前缀。它们不代表其他窗口类型或实际软件已全程无闪变。

完整回归的颜色及传统 DPI 用例两架构均报告测试标题失去前台，实际屏幕颜色断言保留为失败。两架构默认同步注册仍报 126，x64 Qt 桌面监听未就绪。逐窗口 DWM 审计本轮通过。实验 API 路径增加公开标题 API 返回后的实际标题复查，并保持原返回值和 LastError；此前一次间歇性接管遗漏的根因尚未确认。

当前修订对实际软件分别做隔离私有桌面、入口暂停后的通用接管检查：7-Zip 为 18 项通过；Chrome、VS Code 均为 18 项中 1 项失败，失败项是安全标题空位及绘制计数检查，恢复并正常退出均通过。该检查没有 compositor 逐帧证据。另一次 7-Zip 主动桌面像素试验在确认启动前自有背景时失败，应用主线程尚未释放，不计启动覆盖。软件名称只用于测试启动与报告，不参与运行时适配。

历史失败未删除：修订 13f5e0e458a1 的完整试验中，Win32 曾记录无重定向用例 7 个未分类/空白样本、子控件用例 2 个未分类/空白样本及合并更新；部分异常裁剪呈现非夹具界面，但缺少逐帧 HWND 归属，不能据此排除产品问题。旧 a93061fddb03 还有一次启动前接管失败。新修订通过受控试验不撤销这些记录，不提升为整机验收。

当前证据：

- [x64 完整回归](out/startup-coverage/title-hit-final-ctest-x64.log)、[Win32 完整回归](out/startup-coverage/title-hit-final-ctest-Win32.log)。
- [新增用例修改前](out/startup-coverage/title-hit-bound-before-x64.log)、[修正后](out/startup-coverage/title-hit-bound-after-x64.log)。
- [7-Zip](out/startup-coverage/title-hit-layout-7zip.log)、[Chrome](out/startup-coverage/title-hit-layout-chrome.log)、[VS Code](out/startup-coverage/title-hit-layout-code.log)、[主动桌面背景失败](out/startup-coverage/title-hit-actual-7zip.log)。
- [当前精确文件散列与失败清单](out/startup-coverage/current-acceptance.json)，新增 original-title-children.h 与 API 路径源码散列。较早快照保存在 before-title-children-acceptance.json。

默认运行包仍未更新；全软件窗口类型、自然启动来源、提升权限/控制台/打包/逐像素分层窗口以及广泛负载性能均未完成验收。以下内容为历史证据，不能直接归于当前产物。


## 变更

- 默认以窗口样式、实时 HWND 几何及目标 DPI 上下文选择 Native / Extended 通用注入，不读取软件名单、已测试记录或私有 ABI profile。旧原树后端保留在显式研究选项下，精简运行包不包含它们。
- UI 提供全局规则、应用规则、窗口、设置四页；规则按进程文件名与窗口类精确匹配并保存到当前用户设置，类规则优先。支持标题栏主题、DWM 背景属性与实际窗口形状圆角。
- 窗口事件合并、按到期窗口重试、30 秒轻量核对、已知窗口探测复用；进程退出通知替代空闲存活轮询。注入成功后移除引导 Hook，不继续截获目标线程的全部消息；销毁窗口的附加记录及时释放；字体按 DPI 缓存。
- 外观设置在目标模块中捕获、应用和恢复；退出恢复和控制器崩溃恢复均覆盖 DWM 主题。

## 早期基线构建与验证（历史结果）

Windows / MSVC 19.44 / Release，原生通用后端，未启用框架研究选项。

- x64：最终完整 CTest **11/11 通过**，约 29.1 秒。
- Win32：最终完整 CTest **11/11 通过**，约 30.2 秒。
- x64 控制器 + x86 目标 + x86 辅助进程：隔离 UI 测试 **21/21 检查通过**。
- 覆盖：跨进程注入、线程引导、五种原生/自绘窗口模型、无 ABI profile 的框架识别、输入与最大化/还原、实际圆角区域切换、配色、传统 DPI、规则持久化与优先级、窗口事件发现、托盘驻留、控制器异常终止后的窗口及 DWM 主题恢复。
- 四页 UI 通过 PrintWindow 输出到测试目录，已目视检查布局。
- git diff --check 通过。

测试 UI 使用与生产入口相同的 controller.cpp，但带 asInvoker 清单，并仅作用于 --test-mode 下明确的 fixture PID。生产 WindowStyler.exe 的管理员清单、计划任务自启路径已编译；本轮未执行需要提权的完整自启生命周期测试。未修改真实用户的启动任务或自动接管偏好。

中间版本的一次 x64 cross_process_style 运行曾出现侧/底边几何断言失败；立即单独复跑通过，最终改动后的完整双架构运行也通过。未放宽断言。该现象尚未确定根因，保留为时序方面的观察项。

## 空闲采样

普通权限测试入口、后台驻留、两个本测试创建的原生窗口，约 2.2 秒的单次 CPU 时间增量采样。没有后台反复注入。以下结果不代表所有软件或长期负载：

| 架构 | 采样时长 | 控制器 CPU 增量 | 辅助进程 CPU 增量 | 控制器工作集 | 辅助进程工作集 | 控制器私有字节 | 辅助进程私有字节 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| x64 | 2203 ms | 0 ms | 0 ms | 14.22 MiB | 7.34 MiB | 2.09 MiB | 1.30 MiB |
| x86 | 2203 ms | 0 ms | 0 ms | 12.78 MiB | 7.69 MiB | 2.06 MiB | 1.44 MiB |

原始结果：`out/vs-universal-x64/universal-ui-Release/idle.json`、`out/vs-universal-Win32/universal-ui-Release/idle.json`。跨架构结果在 `out/universal-crossarch-results/`；截图与最终测试日志分别在对应构建目录的 `universal-ui-Release/` 与 `Testing/Temporary/`。

## 运行包

`out/WindowChanger-universal-e0158e65d292.zip`，约 1.71 MiB；解压内容约 4.06 MiB，包含双架构入口/辅助进程/通用 Hook 与 app-local VC++ CRT，不含研究适配器、测试程序或 .NET/Qt/WinUI SDK。

## 行为边界

当前自绘/无边框窗口只在原标题行的可验证空位注入，已移除新增标题带和增高 HWND 的回退。空间未知或不足时保留原布局并显示等待空位，不计为样式完成。DWM 背景属性设置成功也不意味着目标的不透明客户区会显示材质。权限、架构和透明分层窗口约束仍会导致注入失败并退避重试。这些限制没有转化为软件适配名单。


## 2026-11-26：普通入口同步启动与跨权限续测

本节对应通用 Hook 修订 ea6e7e9620ea。普通入口默认启用桌面范围的 x64 / x86 同步创建和名称变化监听。所有后端仍按 HWND 类型及客户区几何选择；没有新增按软件判断的注入分支或 ABI 适配器。

### 最新验证

| 验证 | x64 | Win32 / x86 |
| --- | --- | --- |
| Release 完整 CTest | 15/15，50.59 秒 | 13/13，41.58 秒 |
| 严格 DWM 呈现验证 | 117 项，0 失败 | 117 项，0 失败 |
| 跨架构桌面同步启动 | x64 控制器 → x86 目标：97 项，0 失败 | x86 控制器 → x64 目标：97 项，0 失败 |
| 低完整性目标的登记与显式还原 | 2/2 登记、2/2 还原 | 2/2 登记、2/2 还原 |

严格 DWM 测试各覆盖 6 个标准标题栏/无边框、直接显示/WS_VISIBLE/立即设置标题后显示组合。每组未样式化可见帧为 0，合并更新为 0；测试触发到首次样式呈现实测约 36.0–54.9 ms。结果仅对应受控窗口和被观察的区间。该测试不代表所有已安装软件已经完成首帧验收。

跨架构低完整性补测同样记录 2/2 登记和 2/2 显式还原。用于模拟不同完整性级别的测试仅降低临时子进程令牌及临时桌面的标签，不提升权限、不修改真实桌面标签。

本次修复了两类问题：

- 同步创建/名称变化回调与异步隐藏窗口附加竞争。仅当匹配架构的辅助进程仍存活、同步监听覆盖该普通桌面进程时，跳过重复隐藏附加；控制台、打包应用及不可确认覆盖的进程保留回退。初版性能断言先抓到名称变化竞争，修复后断言保持为 0 次重复隐藏附加。同步路径的标题用例同时验证共享名称钩子就绪、没有额外异步标题等待，以及首显和首绘已经接管。
- 目标窗口向更高完整性辅助进程发送接管通知受到 UIPI 筛选。低完整性回归复现了“窗口已接管 2 个，辅助进程登记 0 个”。现仅为无指针负载的接管通知开放窗口级消息筛选，接收端仍核对所有权；停止监听时重置筛选。修复后登记和显式还原各为 2/2。[微软的窗口消息筛选说明](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-changewindowmessagefilterex)。

较早的跨架构暂存目录漏拷了新修订 Hook，造成监听就绪检查失败，已停止该批测试并保留 cross-stage-missing-hook.log。随后在仅包含当前修订文件的新目录 validated-watch-ea6e7e9620ea 中完成上表复测。打包脚本现在拒绝非空目标目录、拒绝启用框架研究后端的构建，并为实际交付文件生成 SHA256 清单。

### 真实应用探测

通用 InstalledWindowProbe 仅执行调用者提供的命令，在私有桌面及作业对象中追踪整个新建进程树，不包含内置应用名单。下面的软件名只用于测试记录。

| 启动程序 | 观察到的窗口类 | 运行后端 |
| --- | --- | --- |
| 7-Zip | 7-Zip::FM | Native |
| Chrome、VS Code | Chrome_WidgetWin_1 | Extended |
| 字符映射表、关于 Windows | #32770 | Native |
| Java JConsole | SunAwtFrame | Native |
| Word | OpusApp | Native |
| Excel | MsoSplash、XLMAIN、#32770 | Extended / Native |
| PowerPoint | MsoSplash、PPTFrameClass | Extended / Native |

较早一轮对上述 9 个程序共观察到 12 个顶层窗口（含启动画面、对话框），均记录到隐藏阶段的同步接管来源。前五项对照测试的异步附加尝试总数由 6 次降至 0 次。这是事件通知到达时读取的目标线程接管来源，不能代替这些应用的实际 DWM 帧；没有将它们标记为“全程无闪变通过”。

Dev-C++ 与 VMware 启动返回错误 740（需要提升权限），保留为未验证。未触碰已打开的用户文档或真实启动任务，也没有通过修改程序清单来绕开权限要求。

最后完整回归的 2203 ms 空闲样本中，两种架构的控制器和本架构辅助进程 CPU 时间增量均为 0 ms。这是两个受控窗口的短时样本，不代表长期或所有软件负载。

当前软件盘点为 69 条卸载记录、189 个开始入口、89 个 AppX 包、168 个快捷方式，彼此存在重叠。全量安装软件、商店应用/控制台、逐像素分层和系统保护进程尚未完成逐项首帧验收。WinEvent 对部分类型会转为进程外通知，不能把监听注册成功当成所有进程同步注入已生效。[微软的 WinEvent 约束](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwineventhook)。

### 补充对照与窗口类型

当前修订的 9 程序复测观察到 10 个窗口，均通过接管来源、登记和还原检查，但该轮 Excel 只出现对话框，没有据此判定其主窗口通过。随后对 Excel 单独进行注入/不注入对照：注入的一轮出现 MsoSplash、XLMAIN 及恢复提示并成功还原；不注入的一轮同样出现“以安全模式启动失败”的对话框。反向顺序的对照也记录到启动窗口集变化。当前证据无法把该不稳定现象归因于注入；保留为未稳定复现的应用启动状态，没有关闭恢复功能、删除恢复文件或点击修复。

探测器已增加 observe-only 对照和可选标准对话框文本诊断，修复非英文文本输出；还原和关闭窗口后，给应用最多 4 秒正常退出时间，再回收本测试作业，避免立即终止进程影响下次启动。修改后两种架构的低完整性登记/还原用例再次单独通过。

另在独立测试构建中使用 Qt 6.11.1 Widgets（标准/无边框）、Qt Quick GPU 窗口和 .NET 9 WPF 的两个窗口，共 5 个。所有窗口都由当前同一通用 Hook 在隐藏阶段接管，异步附加尝试为 0，登记/显式还原为 5/5，正常退出为 2/2 进程。Qt 分别按实时几何选择 Native、Extended、Extended，WPF 两个 HWND 选择 Native。该独立构建仅链接真实 UI 组件以创建测试窗口，没有启用主工程的框架研究/私有 ABI 注入后端。此结果仍是接管与还原验证，不是这些组件的 DWM 全帧证明。

### 可追溯结果

均位于 out/startup-coverage：

- final-ctest-x64.log、final-ctest-Win32.log：完整回归。
- presentation-validated-x64.log、presentation-validated-Win32.log：严格采样结果；同名目录保留帧图像。
- cross-validated-x64-x86.log、cross-validated-x86-x64.log、cross-low-validated.log：交叉架构与完整性级别。
- installed-provenance-baseline.log、installed-provenance-dedup.log、installed-provenance-expanded.log：真实程序对照与权限失败记录。
- installed-validated.log：当前修订的真实程序启动、辅助进程登记与显式还原复测。
- excel-observe-only-utf8.log、excel-injected-utf8.log：Excel 对照与恢复提示。
- window-types-validated.log：真实 Qt Widgets / Quick、WPF 的窗口类型接管及还原。
- probe-final-test-x64.log、probe-final-test-Win32.log：探测器收尾改动后的跨完整性级别回归。
- software-production：机器软件及窗口盘点。

当前版本为候选构建；“全软件覆盖、启动全程无闪变”尚未完成验收。


## 2026-11-26 晚间续验：窗口类型变化、客户区首帧和入口资源

本节对应主实现修订 **453d306cf7d8**；候选包 r4 仍是此前的 ea6e7e9620ea，没有把本轮实验当作最终交付打包。总目标仍未完成。

### 通用修正

- 每次 WM_NCCALCSIZE 在应用原有计算完成后，按实际非客户区几何重新选择 Native / Extended，并同步诊断属性。修复“CREATE 时暂为原生边框、显示前改为无边框”后仍保留错误后端的问题。没有按软件名称、WPF 类名或 Qt 版本分支。
- 解除启动隐藏改为先投递呈现消息，在当前应用显示、布局回调结束后重绘、刷新并解除 DWM 隐藏；避免在同步显示/绘制回调里过早暴露客户区。
- 同步挂钩失败保留 Win32 错误码；辅助进程标题记录具体错误。StopStartup 清除目标 PID，失败路径撤销已建立的资源和消息筛选。
- 控制夹具增加显示前双向切换边框类型；Qt Widgets、Quick、WPF 另增创建门控及固定蓝色客户区夹具。WindowTypePresentationTests 从 HWND 创建前同时采样目标标题和客户区，不用接管标记代替像素。

### 已观察结果与范围

| 检查 | 当前结果 | 范围 |
| --- | --- | --- |
| x64 完整 CTest | 15/15，通过，44.95 秒 | validated-deferred-ctest-x64.log |
| Win32 完整 CTest | 7/13，通过；6 项失败 | 包括同步注册失败、首显断言、像素及前台检查失败，未记作通过 |
| 8 个 Win32 受控启动组合的严格 x64 采样复测 | 133 项，0 失败；所有组合未样式化帧 0、合并更新 0 | 包括两种显示前边框切换方向；首个样式帧约 42.6–58.7 ms |
| Qt 原生、Qt 无边框、Qt Quick、WPF 原生、WPF 无边框 | 最终一轮各 14 项，0 失败 | 五个独立受控窗口；全部可见采样帧有目标标题和蓝色客户区；合并更新 0 |
| 稳定入口原型的直接协议测试 | x64、Win32 各 16 项，0 失败 | 仅直接转发验证，不是实际系统注册及跨进程注入验收 |

五类最终一轮首次可见采样分别为 166.733、131.878、265.916、309.587、315.360 ms，从释放窗口创建门控计时，包含应用自身创建/渲染开销，不是纯注入耗时。较早重复轮存在合并更新，相关失败日志原样保留；一次无合并通过不代表任意软件、任意负载都已证明无闪变。

修复前 WPF 原生样本可见蓝色客户区缺失 2 帧，无边框样本还始终没有目标标题；无注入 WPF 对照亦有客户区空白，因此未把原有空白全部归因于注入。通用修正后，15 次重复测试的已采到帧均有标题和客户区，但部分存在首帧前的采样合并，不能证明被合并的帧。最终五类各取得一次无合并记录。

x64 受控空闲样本仍为 2203 ms 内控制器、辅助进程 CPU 各 0 ms，工作集约 15.4 / 7.9 MB；仅说明该双窗口样本，没有完成整机性能极限优化。

### 注册资源问题仍未解决

先发现过测试暂存目录漏拷匹配 DLL 的错误，随后改用实际 runtime 清单复制；之后确认即使文件可正常加载，新路径/新名称仍能在 SetWinEventHook 返回 126。直接探测中，部分先前注册过的原始路径成功，部分新路径失败。当前现象与会话级挂钩模块资源耗尽相符，尚未测量内部容量，也未确认所有失败都由此导致。[相关原始调查](https://github.com/juce-framework/JUCE/issues/1793)。没有注销、重启、停止用户应用或修改 Windows 来清理这一状态。

该阶段的独立 startup-bridge 目录只实现稳定入口原型，入口与样式实现分离；后续默认集成状态见文末最新续测。它需要固定来源、会话资源回归及真实系统注册验收后才能用于交付，详见 startup-bridge/README.md。

本轮真实软件覆盖范围未扩张；此前 9 个软件的来源标记结果、Excel 启动不稳定、提权程序和控制台/打包应用的缺口仍然存在。[微软文档](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-setwineventhook)明确说明部分事件即使要求 INCONTEXT 也会转为异步。

### 本轮证据文件

均位于 out/startup-coverage：

- validated-deferred-ctest-x64.log、validated-deferred-ctest-Win32.log：完整回归，包括失败。
- final-deferred-presentation-x64.log：首次严格运行因一次合并更新失败；final-deferred-presentation-x64-repeat.log：复测 133 项通过。
- final-client-qt-native.log、final-client-qt-frameless.log、final-client-qt-quick.log、final-client-wpf-native.log、final-client-wpf-frameless.log：最终五类客户区及标题首帧。
- client-presentation-wpf-native.log、client-presentation-wpf-frameless.log、client-presentation-control-wpf-native.log、client-presentation-control-wpf-frameless.log：修复前和无注入对照。
- deferred-ready-*-repeat*.log：15 次重复运行，包含采样合并导致的失败。
- stage-diagnostic.log、watch-diagnostic-*.log：注册错误 126 的阶段诊断。
- bridge-final-tests-x64.log、bridge-final-tests-Win32.log：稳定入口各 16 项直接协议检查。

未达到“全软件覆盖和启动全程无闪变”最终验收，持续目标保持进行中。

## 2026-11-26：稳定入口默认集成、隐藏线程回退与性能续测

状态：进行中，未验收。当前样式 DLL 修订为 d34f85f040ef，稳定入口为 5c40dc658da7，双架构 Release 已构建。候选包 r4 未更新，仍是早期 ea6e7e9620ea，不能替代本节结果。

### 实现变化

- Session 默认注册稳定入口，样式实现路径通过独立映射发布；主策略和桥接策略均在对应钩子属性发布之前写完，停止时撤销并清理。入口按用户及完整性、目标 PID、事件线程、根窗口和策略版本检查，再调用真实样式实现。
- 固定来源位于 LocalAppData/macdowsOS/WindowChanger/StartupBridge/v1。同一入口修订来自不同安装目录时复用相同路径；内容逐字节验证、临时文件原子发布、持有读租约，拒绝损坏或同名异内容，禁止覆盖正在使用的入口。运行包脚本会包含双架构桥接 DLL，但本轮没有发布新包。
- 已接管或已有挂接请求的 HWND 在入口快路径直接返回，避免重复名称变化事件反复打开和映射策略。没有增加软件名单或框架专用分支。
- 外部线程钩子报 126 时，隐藏窗口现在也能使用已有的进程内线程引导。主机和目标共用同一绝对截止时间，隐藏请求的预算为 250ms；超时撤销后，晚到工作线程不能继续挂接。该回退不设置同步来源标记，不能当作同步首帧保证。

### 当前证据

| 检查 | 结果 | 验证范围 |
| --- | --- | --- |
| 完整 x64 CTest | 15/18 通过，49.36s | 低完整性启动、同步启动、Qt 桌面同步监听失败，未豁免 |
| 完整 Win32 CTest | 14/16 通过，30.83s | 低完整性启动、同步启动失败，未豁免 |
| 实际样式桥接 / 协议 / 不可变缓存 | 每架构 20 / 18 / 14 项检查，0 失败 | 隐藏 Native 与自绘窗口、撤销、几何恢复、加载错误、并发发布等；直接调用不证明跨进程系统注册 |
| 固定缓存来源加载真实样式 | 每架构 20 项，0 失败 | 使用 Session 发布的实际缓存 DLL；未向系统注册新来源 |
| 线程引导隐藏回退 | 双架构通过 | 原生与自绘窗口隐藏接管、精确恢复、暂停自建 GUI 线程后超时撤销和重试；首轮耗时约 16–31ms，暂停样本超时约 250–266ms |
| x64 控制器 / x86 辅助进程及目标 | 83 项，0 失败 | 隐藏窗口准备、显示后接管、设置与崩溃恢复；立即显示样本首显时未接管，不能据此宣称首帧通过 |

隐藏回退修正前的 x64 完整运行是 14/18，controller_universal_ui 在隐藏准备处有 16 项失败；修正后此项通过。失败日志保留，不覆盖为通过记录。

重复事件直接分发基准，同机每种状态各 20,000 次：已接管从 13.9749µs/次降至 0.7396µs/次；正在接管从 14.9769µs/次降至 1.22785µs/次。约减少 94.7% / 91.8%。这是隐藏窗口桥接快路径微基准，不是软件启动总延迟，也没有证明最大化性能优化已完成。

双窗口 2203ms 空闲样本的控制器及辅助进程 CPU 增量仍各 0ms；x64 工作集约 15.38 / 8.63MB，Win32 约 13.88 / 8.85MB；跨架构约 15.67 / 8.86MB。仅代表本次受控样本。

### 同步注册与覆盖缺口

当前真实 SetWinEventHook 仍报 126，桥接已能普通加载及直接转发。只读用户原子表快照为 1036/16384，不能把失败简单归因为用户原子表耗尽，也没有测得内核挂钩模块表容量。空 hmod 的本进程同步 WinEvent 替代实验被系统以 1428 拒绝，未采用该路径。稳定入口减少后续样式更新、安装目录复制带来的注册来源变化，尚不能证明它解决了当前会话的注册失败。没有注销、重启、关闭用户软件或修改系统来清除状态。

已安装软件清单仍是 69 条卸载记录、189 条开始菜单条目、89 条 AppX 记录、168 个快捷方式，存在重叠。此前九种软件的观察来自旧修订；本轮已对 7-Zip、Winver、字符映射表、Chrome、VS Code、JConsole 做当前修订的隔离回退诊断，未取得真实软件首帧通过证据，也不移用旧结果证明当前集成。控制台、打包窗口、逐像素透明窗口、提权目标以及全部已安装软件的可见帧仍有缺口。测试不因这些缺口而降低最终验收要求。

### 本节原始日志

均在 out/startup-coverage：

- hidden-bootstrap-build-x64.log / hidden-bootstrap-build-Win32.log：当前完整构建。
- hidden-bootstrap-full-x64.log / hidden-bootstrap-full-Win32.log：当前完整回归，保留所有失败。
- hidden-bootstrap-tests-x64.log / hidden-bootstrap-tests-Win32.log：真实桥接、超时撤销及重试。
- canonical-bridge-style-x64.log / canonical-bridge-style-Win32.log：固定缓存来源实际加载。
- bridge-integrated-full-x64.log：隐藏回退修正前完整失败记录。
- crossarch-bridge-test.log、crossarch-bridge-results/idle.json：当前跨架构运行。
- bridge-benchmark-before.log / bridge-benchmark-after.log：入口快路径前后对照。
- bridge-dependencies-x64.log / bridge-dependencies-Win32.log：入口依赖 USER32、ADVAPI32、KERNEL32，静态 CRT。
- user-atom-snapshot.log、local-null-module-test.log：只读原子统计与被拒绝的替代注册实验。

全软件覆盖和启动全程无闪变尚未通过，目标保持进行中。

### 当前修订的六种实际软件回退诊断

InstalledWindowProbe 新增显式 --diagnose-fallback 选项：注册失败仍计为失败，仅允许继续收集回退行为。默认注册门槛不变，没有改变 CTest 的同步首显要求。每个样本仅在自建桌面和 Job 内启动；Chrome、VS Code、Java 使用专用测试目录；全部样本正常关闭，均确认还原所有权。没有重复启动 Office、提权目标或用户已有文档。

| 实际软件 | 窗口类 / 通用后端 | SHOW 通知时接管 | 隐藏接管来源 | 最终接管 / 还原 | 首显验收 |
| --- | --- | --- | --- | --- | --- |
| 7-Zip | 7-Zip::FM / Native | 否 | 无 | 通过 | 未通过 |
| Winver | #32770 / Native | 是 | 异步隐藏回退 | 通过 | 未通过 |
| 字符映射表 | #32770 / Native | 否 | 无 | 通过 | 未通过 |
| Chrome | Chrome_WidgetWin_1 / Extended | 否 | 无 | 通过 | 未通过 |
| VS Code | Chrome_WidgetWin_1 / Extended | 否 | 无 | 通过 | 未通过 |
| JConsole | SunAwtFrame / Native | 是 | 异步隐藏回退 | 通过 | 未通过 |

全部同步来源标记均为 0；即使 SHOW 通知时已经接管也不证明真正首帧。三组诊断均明确失败，未用于宣称无闪变；隔离桌面未做合成器可见帧采样。这些名称只属于测试输入和证据，不参与注入策略。日志：current-software-fallback-native.log、current-software-fallback-client.log、current-software-fallback-awt.log；新增诊断选项的双架构构建见 software-fallback-build.log、software-fallback-build-Win32.log。

### 超时引导参数回收与本轮最终回归

引导超时后不再默认把参数分配留到目标退出：新增 remote-call-lifetime.h，以一次线程池等待持有独立进程句柄，直到远程工作线程结束才释放其参数和线程句柄。等待不轮询、不终止目标线程；回收设置失败时仍保留活参数，避免提前释放。控制器异常退出的场景仍不能承诺执行其回收回调。实现遵循 [CloseThreadpoolWait 的回调生命周期](https://learn.microsoft.com/en-us/windows/win32/api/threadpoolapiset/nf-threadpoolapiset-closethreadpoolwait)。

RemoteCallLifetimeTests 每架构 64 个时序用例、288 项检查，均 0 失败：失败设置保留调用方所有权；未结束线程的参数继续可读；线程已结束时也可注册回收；结束后无需等待进程退出即可释放。原有隐藏引导、超时取消及新请求恢复测试亦通过。

当前 runtime 清单的实现修订为 726790823e52，入口仍为 5c40dc658da7。最后完整 CTest：x64 **16/19**（49.16s），Win32 **15/17**（31.09s）。剩余失败为 controller_lower_integrity_startup、controller_synchronous_startup，以及仅 x64 构建具备的 qt_frontend_desktop_startup。没有跳过、禁用或放宽这些失败检查。git diff --check 通过。

本节日志：remote-cleanup-build-x64.log、remote-cleanup-build-Win32.log、remote-cleanup-tests-x64.log、remote-cleanup-tests-Win32.log、current-final-full-x64.log、current-final-full-Win32.log。六种真实软件样本及跨架构 83 项记录发生在回收改动前的 d34f85f040ef 修订，作为阶段证据保留；回收改动后没有重新取得这些软件的首帧证据。

最新只读来源对照 current-origin-comparison.log：旧原始 453d306cf7d8 DLL 和稳定入口均能正常 LoadLibraryEx；同一调用方、事件、PID 条件下，旧来源注册成功，稳定入口注册失败 126。对照排除本进程事件，不向其他程序注入。此差异支持继续调查会话挂钩模块资源，但没有直接测量该表、也不证明干净会话必然解决。

## 2026-11-27：外部本地消息引导、受控入口点与未来 GUI 线程

本轮保持同一最终验收目标，未更新候选运行包，未标记完成。Session 的默认路径与 DLL 修订仍为 726790823e52 / 5c40dc658da7，真实同步注册复查仍报 126（startup-registration-20261127.log）。下述是单独 LocalStartupExperiment 的实验进展，不替代默认路径。

### 本轮已实现

- 本地 Windows 消息钩子在创建返回、首次标题设置和首次显示前转发到真实样式 DLL；合格窗口仍按实际非客户区几何选择 Native / Extended。没有加入软件名称、框架版本或私有 ABI 分支。
- 安装线程持续消息循环；控制器或既有 GUI 线程退出自动清理。精确停止核对控制器、策略和线程，支持重新初始化；控制器崩溃同时还原真实窗口。
- 对显式启动的自建进程实验入口点前初始化，恢复临时指令和线程上下文后再继续。该路径没有要求应用代码等待本工具事件，但不覆盖 DLL / TLS 更早阶段；不自动覆盖通常由系统或其他软件启动的进程。修正了调试事件线程句柄过早关闭的问题，之前错误 5 及采样失败日志保留。依据 [微软调试事件文档](https://learn.microsoft.com/en-us/windows/win32/api/debugapi/nf-debugapi-waitfordebugevent)，进程/线程调试句柄由系统按退出事件处理，镜像及 DLL 文件句柄由调试器关闭。
- 另增可选进程级 USER32 API 路由：拦截公开创建、标题、显示、位置及模型对话框 API，在原调用线程临时安装消息钩子，参数原样进入原 API，并保留返回值及 LastError。该实验覆盖后来创建的 GUI 线程；进程级模式等待控制器与进程生命周期，不能在初始 GUI 线程结束时提前撤销。跳板保留到进程退出，防止未结束的原调用引用被释放。

### 分阶段证据

| 阶段 | 结果 | 严格范围 |
| --- | --- | --- |
| 本地消息钩子 | 双架构各 119 项，0 失败 | 原生/自绘、创建即显示、创建回调内显示、标题稍后设置、模型对话框、两 GUI 线程、外部安装及撤销；未采样合成器 |
| 实际外部加载与本地消息钩子 | 双架构各目标侧 30 项、主机侧 14 项通过 | 首次窗口创建前初始化；早期短命安装线程导致 18 项失败，修复后通过 |
| 门控受控像素采样 | 12 组合均通过 | x64/x86 × 原生/自绘 × 三种显示时序，所有已采可见帧含标题与蓝色客户区，无合并；只代表该阶段夹具 |
| Qt Widgets 原生/自绘、Qt Quick、WPF 原生/自绘 | 五类各 20 项通过 | 外部消息钩子路径，像素标题/蓝色客户区、还原和正常退出；应用有测试创建门控 |
| 入口点引导（修正调试句柄后） | 双架构各连续 8 次通过 | 每次目标侧 30 项；无需依赖应用等待门控，不代表任意软件 |
| 入口点严格像素复测 | 12 组合中 10 通过、2 失败 | 两个 x64 原生组合有 3 / 1 次合并更新；所有采到帧均有标题和蓝色客户区，但无法证明被合并的更新 |
| 公开 USER32 API 路由 | 双架构各目标侧 61 项通过 | 首线程与后来创建的 GUI 线程各创建六类窗口；原返回和样式还原；尚未完成该模式的逐帧首显验证 |
| 既有线程/进程级两模式生命周期 | 双架构各 27 / 28 项，另各监督进程 4 项通过 | 错误请求、原错误码、重复启停、GUI 退出、控制器崩溃、重新接管与私有桌面最终释放 |

生命周期测试一度因进程内部系统后台线程仍绑定私有桌面而 CloseDesktop 返回 170；现在由独立监督进程持有桌面，负载进程结束后再验证成功释放。没有跳过桌面清理断言。进程级路由的状态检查区分常驻安装与正常的调用期间临时路由，24 次启停句柄数在采样中保持相同。Win32 双线程夹具早期 5 秒工具等待超时导致提前撤销，改为允许新增样本在既有 CTest 30 秒限额内完成，并保留每窗创建耗时及失败日志；首显及样式断言未放宽。

### 实际软件入口点诊断

在私有桌面、独立 Job、独立测试配置中显式启动，未操作用户已有窗口或文档。软件名称仅为测试输入，未进入注入策略。

| 软件 | 既有 GUI 线程消息入口 | 可选 USER32 API 入口 | 首帧结论 |
| --- | --- | --- | --- |
| 7-Zip | 隐藏接管、还原和退出通过，17 项 | 本轮未复测 | 未做实际软件像素首帧验收 |
| Winver | 隐藏接管、还原和退出通过，17 项 | 本轮未复测 | 同上 |
| 字符映射表 | 隐藏接管、还原和退出通过，17 项 | 本轮未复测 | 同上 |
| Java JConsole | 失败：GUI 线程不是初始线程 | 隐藏接管、还原和退出通过，17 项 | 同上 |
| Chrome | 失败，未接管 | 失败，未接管 | 未通过 |
| VS Code | 失败，未接管 | 失败，未接管 | 未通过 |

Chrome 最新诊断远程查询调用成功，但状态为空、停止返回 1168，退出和唤醒记录仍为 997，尚不能归因为某个具体机制。没有以软件专用延迟、绕过防护或特殊补丁解决。新 GUI 线程受控样本的首次创建有约 2063 / 2109ms，明显不符合最大化性能目标，仍需定位；不能仅凭覆盖改善将该模式交付。

### 证据索引与限制

全部日志位于 out/startup-coverage：local-worker-fixed-tests-*.log、external-persistent-tests-*.log、local-presentation-*.log 与 local-presentation-summary.json、local-framework-*.log、entry-handles-repeat-*.log、entry-fixed-presentation-*.log 与 entry-fixed-presentation-summary.json、api-future-sequence-tests-Win32.log、api-future-tests-x64.log、api-lifecycle-state-tests-*.log、entry-installed-{7zip,winver,charmap,chrome,vscode,jconsole}.log、api-installed-{jconsole,chrome,vscode}.log、api-installed-chrome-wake.log。早期 entry-presentation-* 和 external-local / external-desktop 失败日志均保留。

当前实验二进制与源文件 SHA256 见 local-experiment-build-evidence-20261127.json。实验文件不会由 package-universal.ps1 复制进入运行包。当前只改善显式受控启动的通用窗口路径，整机软件自动启动、新进程/新线程全路径、控制台/打包/逐像素透明/提权窗口，以及整体负载性能仍未通过；最终目标没有缩小。

### 本轮最终完整回归

双架构 Release 完整构建已通过。最终 CTest：x64 **22/25**（58.32 秒），Win32 **21/23**（42.14 秒）。新消息入口、外部入口点、后建 GUI 线程 API 路径和两模式生命周期检查均通过；剩余失败仍为默认 controller_lower_integrity_startup、controller_synchronous_startup，以及 x64 的 qt_frontend_desktop_startup。没有禁用失败测试或把实验路径替换成默认结果。详细日志为 continuation-final-ctest-x64-20261127.log、continuation-final-ctest-Win32-20261127.log；完整构建见 final-experiment-build-*-20261127.log，之后的最终诊断增量见 api-wake-build-*.log，生命周期测试增量见 api-lifecycle-state-build-*.log。git diff --check 通过。

继续推进所需的直接证据是：定位模式 1 首次后建线程创建约 2 秒的具体耗时阶段；核对 Chrome / VS Code 在入口点安装后与主程序启动后的模块/安装状态差异；把公开 API 路径补齐像素、调用语义及负载检查；再决定是否接入默认框架。受控工具启动不能替代整机所有来源的软件自动启动，TLS / DLL 早期窗口、系统权限与其余窗口类型仍需独立验证。

## 2026-11-27：耗时分解、输入服务等待链与初始化成功握手

本轮继续保持完整目标，未发布新包。默认样式/桥接二进制仍为 726790823e52 / 5c40dc658da7。实际修改位于实验入口及测试工具：增加每 GUI 线程的入口安装、原创建、桥接分发、撤销耗时；增加自建进程等待链及窗口结构诊断；模式 1 安装线程移除不需要的 GUI 消息循环；本地引导协议升级为版本 2，以非零应答确认初始化和停止确实执行。

### 约两秒耗时的已测证据

- 普通及后建 GUI 线程使用相同窗口过程和相同参数，完全不加载注入 DLL 的创建耗时样本为 0–16ms。此控制进程最后 CloseDesktop 因系统后台线程仍绑定而失败，日志原样保留，不能把控制运行整体标为通过；其窗口创建时间仍作为观察数据。
- API 路由启用但全局注入规则关闭时，样本创建耗时 0–16ms，控制侧 49 项、主机侧 14 项通过。这说明本地 API / 消息入口本身未在这些样本产生两秒等待。
- 使用实际样式实现时，后建 GUI 线程的创建即显示样本约 2047–2109ms；其中桥接分发约 31–79ms，安装及撤销在 GetTickCount64 计时中为 0。该计时通常只有约 10–16ms 分辨率，0 不能解读为零开销或小于 1ms。
- 原窗口消息记录显示等待发生在 WM_ACTIVATE 进入与后续 IME 上下文/位置完成消息之间；仅对自建目标 PID 的等待链采样看到 MSCTF.Asm.Mutex<私有桌面名称>，由同进程文本输入服务线程持有。枚举到的输入辅助窗口均无本框架所有者，没有为这些类名加入任何适配或排除分支。
- out/startup-coverage/cloak-diagnostic 中构建了独立诊断 DLL：分别禁用启动 cloak、导入虚拟化、早期标题绘制、DWM 非客户区渲染策略、窗口区域更新，以及只保留子类/所有权。它们都仍出现约 2 秒的后建线程等待。最小子类诊断只剩部分样本出现；关闭渲染策略还造成六项几何恢复失败。这些构建改变或缺少正式样式行为，只用于归因，绝不作为视觉通过或候选交付。

模式 1 不再创建安装线程的 GUI 队列，但此调整并未消除两秒等待。不能将其说成已修复性能问题，也不能将等待链相关性当作已证实的最终根因。未停止输入法、修改系统设置、禁用其他软件、变更目标 API 参数或加入特定软件补丁。

### 纠正 Chrome 初始化诊断与新增严格握手

新增入口前状态查询显示 Chrome 在可执行文件入口仍暂停时安装状态已经为 0，且实验 DLL 映像仍是同一份。先前“安装成功后被启动过程清除/线程结束”的解释缺少证据，不能保留为结论。返回 0 不能独自证明远程入口实际运行并完成安装。

LocalBootstrapRequest 现在使用协议版本 2：初始化成功须返回 LocalInitialized=0x4d575301，停止成功须返回 LocalStopped=0x4d575302，所有工具及生命周期测试按此验证。Chrome 复测仍返回 0，因此现在在恢复应用入口前直接判为失败，不再虚报“钩子已就绪”；具体为何未获得有效应答仍需进一步验证。没有尝试绕过目标防护。

Java JConsole 对照返回有效非零初始化应答，入口前、窗口创建后两次状态均为 1；后建 GUI 线程的 SunAwtFrame 有隐藏接管来源，17 项诊断通过，随后正常还原退出。这仍不是合成器首帧验收。

### 当前验证与原始资料

- profile-continuation-build-x64.log / profile-continuation-build-Win32.log：耗时分解阶段完整构建。
- profile-final-ctest-x64.log：22/25（56.63 秒）；profile-final-ctest-Win32.log：21/23（42.63 秒）。该全量运行发生在非零握手改动之前，失败仍为默认同步启动相关检查。
- bootstrap-ack-build-x64.log / bootstrap-ack-build-Win32.log：协议 2 的完整构建。
- bootstrap-ack-tests-x64.log / bootstrap-ack-tests-Win32.log：改动后的本地消息、外部加载、入口点、未来 GUI 线程和两种生命周期相关六项 CTest，双架构各 6/6 通过。
- bootstrap-ack-chrome.log：非零握手未获得，立即失败；bootstrap-ack-jconsole.log：实际非零应答和隐藏接管对照。
- api-timing-tests-Win32.log、api-message-timing-tests-Win32.log、api-slow-message-tests-Win32.log：分阶段时间、原消息序列，含出现过的首标题接管失败，不覆盖为通过。
- no-injection-control-Win32.log、api-disabled-control-Win32.log：无注入和禁用规则两种对照，前者桌面回收失败保留。
- api-waitchain-Win32.log、api-wait-owner-Win32.log、api-wait-types-Win32.log：仅自建目标进程的线程、窗口结构和输入服务互斥量证据。
- no-cloak-diagnostic-Win32.log、no-imports-diagnostic-Win32.log、deferred-paint-diagnostic-Win32.log、NoRenderingDiagnostic-Win32.log、NoRegionDiagnostic-Win32.log、minimal-subclass-Win32.log：只用于归因的独立构建，均不是验收构建。

尚未完成的项包括两秒等待的实际修复、Chrome/VS Code 有效初始化与窗口覆盖、模式 1 首帧像素、非受控软件启动来源、控制台/打包/分层透明/提权窗口，以及整机软件与负载覆盖。首标题接管还出现过时序失败，需继续定位。最终目标保持进行中，不允许标记完成。

## 2026-11-27：按窗口类型减少临时钩子与默认回退覆盖修正

本轮有一项进入默认控制器/宿主客户端路径的修正：CoversStartup 不再把进程监听注册成功当成该 HWND 已被准备。仅匹配仍存活宿主的同步所有权标记，或该宿主对这个窗口的实际在途请求，才允许跳过重复准备；桥接错误、无证据、其他控制器的请求、已停止的监听都保留隐藏回退。无证据时先快速返回，避免先打开目标进程查询架构和包身份；最后仍重新读取窗口级准备证据，不使用先前属性快照冒充当前状态。

### 默认路径的回归证据

StartupCoverageContractTests 用一个明确不投递事件的自建宿主，仅确认注册请求。修正前 registration acknowledgement、无真实所有权、普通所有权及其他控制器请求四项断言失败（10 项中 4 项失败）；修正后十项契约检查通过。模拟标记只用于检查这个控制判据，绝不作为视觉或真实注入验收。

另以独立 StartupNoDeliveryHost 测试夹具只应答注册、不调用 SetWinEventHook，其他 Apply/Restore 全部使用真实通用 Session。真实 controller.cpp 测试入口在自己的测试命名空间运行，确认监听应答为真，并为四个保持隐藏的原生/自绘、初始无标题组合实际执行回退接管；还原和控制器异常退出恢复也参与原有检查。Win32 首个修正后的整体现有结果为 85 项、0 失败。该场景证明“未投递时不丢失隐藏回退”，不证明立即显示软件的零闪变；即时启动样本仍按原测试范围记录。

初版新夹具在控制器 WM_CREATE 期间误要求尚未发布的 Primary 属性，造成宿主未启动和测试超时。已改为在该阶段验证既有控制器窗口类，并增加夹具未就绪时的快速失败/自建资源清理；失败日志保留。尝试删除超时测试注册表命名空间 universal-25592 的 PowerShell 命令曾被自动审批以 blocked by policy 拒绝；随后只读 Test-Path 返回 False，无该键需要删除，也无残留测试进程。未采用其他方法执行被拒绝的删除。

### 实验入口的窗口类型快路径

api-route.h 对尚未创建的窗口用样式位、扩展样式和所有者参数复用现有隐藏窗口资格规则：子窗口、WS_EX_NOACTIVATE、无标题栏的弹出工具窗口不会创建临时消息钩子；现有 HWND 的标题/显示/位置调用同样按现有类型规则判断。带标题栏的交互工具窗口仍走统一路径，未加入软件名或窗口类名单。资格检查还保留了调用方 LastError。两类非交互工具窗口在原 WM_CREATE 中直接测得临时钩子数为零，交互式工具窗口仍能挂接并还原。原 61 项检查增加为目标侧 65 项，Win32 0 失败；约两秒输入服务等待仍未消除。该优化不代表所有工具/覆盖类型已经通过最终验收。

### 本节证据

- api-type-filter-build-Win32.log、api-type-filter-tests-Win32.log：窗口类型快路径、实际临时钩子数和保持交互工具窗口覆盖。
- coverage-contract-before-build-Win32.log、coverage-contract-before-Win32.log：默认覆盖判据修正前，四项失败。
- coverage-contract-after-build-Win32.log、coverage-contract-after-Win32.log：修正后十项契约和原有控制器 83 项通过。
- undelivered-integration-tests-Win32.log：初版夹具生命周期验证错误的超时记录。
- undelivered-fixture-fixed-build-Win32.log、undelivered-fixture-fixed-tests-Win32.log：修正测试夹具后，实际控制器与样式回退 85 项通过。
- fallback-contract-final-build-x64.log、fallback-contract-final-build-Win32.log：本轮完整双架构构建。
- fallback-contract-final-ctest-x64.log、fallback-contract-final-ctest-Win32.log：本轮最终完整回归，包括仍未通过的默认启动检查。

运行包尚未更新。默认入口的真实同步注册、全软件逐帧覆盖、未受控的新进程启动来源、权限/系统窗口边界，以及实验模式的输入服务延迟仍未验收，目标保持进行中。

## 2026-11-27：标题返回值反例修正及模式 1 显示采样

本节以当前产物及 title-state-evidence-20261127.json 为准。上节完整回归在修正标题状态之前为 x64 23/27、Win32 23/25；x64 其中一项失败发生在无边框窗口首次设置标题之后。没有把后来 Show 阶段接管当成首次标题设置已成功。

### 原因、修正与反例

本地 WH_CALLWNDPROCRET 路由此前只在 WM_SETTEXT 的窗口过程返回值非零时转发名称事件。新增受控窗口过程先调用 DefWindowProc 更新实际 HWND 标题，再返回 0。实际日志中 SetWindowTextW 公共 API 返回 1，窗口过程明确返回 0，实际标题长度为 25；旧条件漏掉隐藏期接管。Win32 修正前目标侧 67 项中 2 项准备断言失败，分别来自初始与后续 GUI 线程，失败日志保留。

修正后，不再用窗口过程的返回值过滤名称事件；真实桥接仍检查当前 HWND 的非空标题、根窗口、隐藏状态、线程和发布策略。增加空字符串更新与拒绝更新标题的对照，两者都保持未接管。双架构外部 API 引导目标侧各 75 项、0 失败，父进程各 14 项、0 失败；直接线程路由各 119 项、0 失败。没有软件名称、窗口类或框架私有接口分支。

### 实际显示采样

显式采样命令在原有模式 1 初始化之后使用 Desktop Duplication；先确认自建背景，再恢复目标创建。--entry-api-presentation 验证可执行文件入口处安装后的初始 GUI 线程；--entry-api-thread-presentation 验证安装后才建立的 GUI 线程；--api-framework 验证受控 Qt/WPF 创建门之后的窗口。前两个矩阵都包含 x64/Win32、原生/自绘、立即显示/创建期间显示/先命名后显示。

| 批次 | 严格通过 | 失败情况 |
| --- | --- | --- |
| 初始 GUI 线程 | 11/12 | x64 自绘立即显示有一次合成更新合并 |
| 后续 GUI 线程 | 11/12 | Win32 原生立即显示有一次合成更新合并 |
| Qt 原生/无边框/Quick 与 WPF 原生/无边框 | 1/5 | 四类各有一次合成更新合并；WPF 无边框通过 |

29 个批次已采到的帧中，未发现原始标题栏、空白蓝色客户区、不可用捕获或可见后消失。六个批次存在未观察到的中间更新，严格判为失败，未重复运行直到通过。另有单独的 x64 自绘零返回标题场景通过。初始及后续线程批次的首个可见样本约 59–120ms，框架批次约 167–376ms；它们是受控主动桌面的观察，不是整机性能保证，也没有消除私有桌面约两秒输入服务等待。

### 当前完整回归和未完成项

当前 CTest x64 24/27，61.12 秒；Win32 23/25，45.51 秒。标题时序、真实未投递时的隐藏回退、覆盖契约和生命周期回归通过。默认 lower-integrity / synchronous startup 均失败并报告 126，x64 Qt 桌面启动监听也未就绪。两轮完整套件的进程有约一秒重叠，不能称为完全串行；涉及末尾最小外观与下一架构隔离本地启动的检查另作串行复测。逐帧采样矩阵始终串行运行。全部测试结束后未发现本轮自建目标、控制器、宿主或框架夹具残留。

本轮没有重新测试已安装的实际软件，既有软件观察不能升级为新产物的逐帧验收。Console、打包进程、逐像素分层透明、提升权限及未受控自然启动来源仍未覆盖；Chrome/VS Code 尚无有效接管证明。候选运行包 r4 保持原状，实验未纳入默认路径。目标为进行中，completionAllowed=false。

日志与当前快照：

- title-state-before-Win32.log：67 项、2 项实际接管失败。
- title-state-after-x64.log、title-state-after-Win32.log、title-state-direct-Win32.log：标题状态修正后检查及边界对照。
- api-entry-title-pixel-x64.log：单独零返回标题像素场景。
- api-entry-pixel-summary-20261127.json、api-thread-pixel-summary-20261127.json、api-framework-pixel-summary-20261127.json：全部批次和保留的六次漏采失败，关联对应原始日志。
- title-state-final-ctest-x64.log、title-state-final-ctest-Win32.log：当前完整回归及真实启动失败。
- title-state-evidence-20261127.json：源文件、当前运行宿主/控制器/实验工具的 SHA256；current-acceptance.json 同步更新。采样期间运行/代理字节保持相同；工具快照包含随后新增的后续线程采样选项，未把旧工具二进制重标为该快照。

补充串行复测：title-state-serial-visual-x64.log 中 minimal_visual_style 1/1；title-state-serial-local-Win32.log 中 stable_bridge_real_style / local_thread_startup_messages 2/2。该补测用于消除完整套件约一秒重叠带来的相关疑虑，未抹去原套件记录。


## 2026-11-27：原标题控件左侧注入，取消新增标题带

本节对应通用样式 642834aa925b。处理依据仅为 HWND 样式、目标 DPI、原始命中测试及子窗口几何，不包含软件名称、框架 ABI 或版本分派。Adapter::Extended 保留为兼容枚举名，不再表示增加标题区域。

### 实现与未覆盖边界

- 删除额外客户区顶部偏移、附加高度跟踪和增高窗口的代码；框架重算只使用 SWP_NOSIZE。原标题控件、菜单和客户区坐标归应用所有。
- 标准非客户区没有附加控件时继续使用 Native。存在标题控件或客户区绘制标题时，探测最左原控件之前的连续可用区域，按钮表面只在该区域绘制，按钮之外全透明；不重绘原标题背景和文字。原控件命中测试、系统菜单、输入和还原保留。
- 隐藏 CREATE 可能早于应用 WM_CREATE 初始化，因此先安装不改布局的接管，在最终显示/布局事件中发现控件。没有空位时保持原窗口；OriginalTitle.v1=2 只表示接管尚在等待标题位置，不能算按钮显示成功。控制器和 Qt 列表已分别显示等待空位。
- 原生系统菜单图标周围的 HTCLIENT 留白按 GetMenuBarInfo 的系统菜单区域排除。补充标题中央探测，避免漏掉上、下边缘之间的矮控件；隐藏期客户区绘制窗口改回原生标题时也重新选择渲染后端。
- 修复辅助进程 DPI 感知模式与目标不一致时的误分类：Inspect 临时进入目标 HWND 的 DPI 上下文，完成测量后恢复调用方。修复前未启用 DPI 感知的无投递测试宿主在 150% 缩放下将无菜单原生窗口判为自绘；修复后真实回退 85 项均通过。额外验证三种调用方 DPI 模式在五个窗口上的分类及上下文恢复，每架构 15 项。
- 探测使用固定存储、最多 512 个水平位置和三条采样线，布局在标题、尺寸、DPI、子控件创建/销毁等事件后更新；普通重绘和鼠标移动复用结果，DIB/DC 按尺寸复用，没有新增定位轮询。尚无全软件负载性能验收。

按钮表面新增有效性缓存：普通客户区重绘复用已呈现的像素，布局、颜色、激活和悬停变化仍刷新；被隐藏/遮蔽、准备阶段或提交未完成时不复用。三类窗口分别连续执行 40 次客户区重绘，按钮提交增量均为 0。此项消除了客户区动画引起的重复 GDI 绘制和 UpdateLayeredWindow 调用，不是全软件帧率或 CPU 性能保证。

应用自行绘制的标题若没有暴露可验证的左侧空位，当前框架不会重排其控件。所有权标记、初始化成功、稳定但未修改的画面都不能替代按钮呈现证据。

### 当前验证

| 项目 | x64 | Win32 |
| --- | --- | --- |
| 原标题区、控件输入、无空间拒绝、后创建控件、类型切换、还原和重入销毁 | 58/58 | 58/58 |
| 绘制表面透明背景、生命周期和重复资源复用 | 23/23 | 23/23 |
| 三种调用方 DPI 上下文分类和恢复 | 15/15 | 15/15 |
| 同步监听登记但不投递时的真实回退 | 85/85 | 85/85 |
| 通用无重定向合成标题逐帧样本 | 68 样式帧 | 87 样式帧 |
| 原标题控件合成逐帧样本 | 89 样式帧 | 86 样式帧 |
| 完整 CTest | 29/32，72.17 秒 | 28/30，60.90 秒 |

上述四个最终像素批次均无已采样未样式化帧、空白客户区、合并更新、不可用捕获或可见后消失。原标题控件批次同时检查了原控件颜色和位置，以及窗口/客户区的创建时尺寸。它们是自有夹具的受控启动观察，不代表实际软件或自然启动全覆盖。正向自绘夹具现在明确拥有自己的标题命中行；另有未知布局、空间不足和矮控件的拒绝对照，不能把旧新增标题带行为继续当作正向验收。

完整套件剩余失败：两架构 controller_lower_integrity_startup、controller_synchronous_startup 的监听登记报 126；x64 qt_frontend_desktop_startup 的桌面监听同样未就绪。原 DPI 回退失败保存在 original-title-before-dpi-ctest-x64.log / original-title-fallback-diagnostic.log 等文件，修正后 original-title-dpi-fixed.log 中 85/85。最终完整套件严格串行执行；原始失败和中间软件观察未删除，也未靠重复像素运行改写结果。

### 真实软件与替代入口实验

使用独立测试配置、受作业对象约束的真实 Chrome / VS Code，并在正常入口安装实验通用路由后观察窗口：

| 软件 | 原标题位置状态 | 客户区顶部偏移 | 已采样目标按钮 | 原样式/未分类样本 | 结论 |
| --- | --- | --- | --- | --- | --- |
| Chrome | 等待空位 | 0 | 0 | 25，合并更新 1 | 未覆盖 |
| VS Code | 等待空位 | 0 | 0 | 48，合并更新 2 | 未覆盖 |

两者已不再新增标题带，但左侧空间识别/保留未解决；均显式还原并正常退出。此前 VS Code 53 个样式样本来自仍有新增标题带的中间路径，属于不符合最新布局要求的历史观察，不能计为当前通过。当前真实软件判定额外要求可用标题位置及成功的按钮绘制，不能只依赖接管标记。

另增加仅手动构建的私有桌面入口探针：比较 SetWinEventHook 与更早的全局 CBT 创建事件，均只用于本实验新建的子进程。x64 / Win32 的普通 DLL、仅导入 USER32.dll 的无 CRT DLL、独立 LocalAppData 缓存 DLL 三类来源都能显式加载，但两种注册 API 都返回 126，未投递回调。进程扩展点禁用策略只读检查结果为关闭；未改安全设置、未重启或注销系统。试验没有确认 126 根因，也没有进入默认路径、默认构建、CTest 或运行包。

缓存优化前的修订 838c558ddc27、完整套件与软件观察另存于 before-render-cache-acceptance-20261127.json 及 original-title-before-render-cache-* 日志；旧裁剪目录可能复用，不将旧诊断图当作新产物逐帧证据。

当前没有工作区测试可执行进程残留。所有 GUI/像素试验串行，只有两架构构建并行。当前候选包保持原状，completionAllowed=false。

证据位于 out/startup-coverage：

- original-title-final-build-x64.log / original-title-final-build-Win32.log。
- original-title-final-ctest-x64.log / original-title-final-ctest-Win32.log。
- original-title-final-chrome.log / original-title-final-code.log。
- startup-route-probe-*.log 及对应 summary.json；imports 日志确认最小 DLL 仅导入 USER32.dll。
- original-title-evidence-20261127.json / current-acceptance.json：当前文件 SHA256、逐项结果和剩余缺口；before-original-title-acceptance-20261127.json 保留此前快照。

## 2026-11-28：原标题控件覆盖区优化与默认入口复测

当前样式修订 `661070d91749`，桥接 `0e92d2f4294f`。整体进行中，`completionAllowed=false`，没有更新运行包。本轮未采用软件专用适配、旧来源替换、调试器或实验 API 拦截器。默认入口的 16 次软件探针登记成功，但没有确认此前 126 的根因，不能宣称修复跨会话登记问题。

原标题控件预留先以 64 位面积核对完整移动足迹，超出 262144 像素时在应用命中回调前拒绝；每行最多 64 个已有控件矩形合并为区间，完全覆盖的像素不再逐像素查询 HWND 关系。新增空位仍逐像素进行原有命中测试、65536 次上限和回调后的生命周期检查，失败仍撤回布局。固定数组不增加堆分配或轮询。

| 检查 | x64 | Win32 |
| --- | --- | --- |
| 原标题控件、重入销毁与还原 | 180/180 | 180/180 |
| 镜像子容器与还原 | 48/48 | 48/48 |
| 精确覆盖区及性能对照 | 9/9 | 9/9 |
| 已观察 HWND 渲染证据反例 | 10/10 | 10/10 |
| 合成覆盖判定微基准，原算法 → 区间算法 | 56.318ms → 0.028ms | 74.331ms → 0.051ms |

微基准为 64 个完全重叠矩形覆盖 262144 像素，旧算法执行 16777216 次矩形成员测试，新路径按 64 行合并，不含 GUI API 耗时。1024 组矩形排列、983040 个像素与旧算法逐项一致，覆盖负坐标、重叠、一像素缝隙、取消和溢出。这不是实际软件整体性能保证。

原生标题仍需精确扫描：本轮隐藏准备的 19510 次命中约为 x64 283.667ms、Win32 158.723ms；可见附加/显示的 117060 次命中分别约为 1217.105ms、522.436ms。原生启动耗时仍待优化。

软件探针要求当前 HWND 存活、所有权、确认响应、有效标题范围、非零绘制，以及自绘/复用标题的可用位置；仅所有权、待处理位置或未绘制不能通过。同步回归修正了过时的登记假设：未收到目标投递的无标题 HWND 保留回退发现，另以已准备 HWND 的名称变化检查不会重复注入；首次显示/绘制断言保留，同步回归仍有失败。

双架构构建通过。冻结源码后的完整 CTest 严格串行执行：x64 43/55，260.06 秒；Win32 43/53，244.67 秒。失败包括合成更新缺口、颜色还原、启动/Qt/回退和跨进程超时/恢复检查，完整清单保存于快照。未重复运行逐帧批次挑选成功结果。最初 continuation-baseline 日志的末尾与后续构建有重叠，仅作诊断，不用作受控前后对比。

本机清单刷新为 69 条非系统卸载记录、189 个开始菜单入口，其中包含驱动、运行库和重复/组件入口，不等同于 GUI 软件数量。默认控制器在私有桌面逐项复测 14 项软件/工具，另测两个 x86 系统工具；清单只作为启动输入，不决定后端。版本和二进制摘要已保存。

| 本轮观察 | 软件/工具 |
| --- | --- |
| 已观察窗口有渲染元数据 | 7-Zip、字符映射表、JConsole |
| 仅有启动屏元数据，未确认主窗口 | PowerPoint（MsoSplash） |
| 已有同步所有权，原标题待处理、无绘制 | Chrome、VS Code、Edge、记事本 |
| 存在已接管原生窗口，未确认绘制 | Qt Linguist、Word、Excel、x86 字符映射表 |
| 未观察到合格顶层窗口 | winver、Qt Designer、Qt Creator、x86 winver |

x64 的 4/14 和 x86 的 0/2 仅是已观察窗口元数据判据，不是软件启动覆盖通过率。所有记录均为 `applicationStartupAccepted=false`、`startupCompletionVerified=false`、`startupPixelAccepted=false`。私有桌面 SHOW/绘制计数不能证明主窗口启动或实际合成首帧与全程客户区内容。

Excel 等记录未在时限内确认还原或正常退出；作业对象终止自建进程树不计作成功还原。真实软件全程像素、纯客户区标题安全空位、原生性能、权限/打包/控制台/透明分层/混合 DPI 等边界继续待验收。

证据位于 `out/startup-coverage`：`title-footprint-evidence-661070d91749-20261128.json`、`current-acceptance.json`、`before-title-footprint-acceptance-20261128.json`，以及 `footprint-final-build-*`、`footprint-final-ctest-*`、`footprint-benchmark-*`、`footprint-installed-{x64,Win32}/summary.json` 和逐项原始日志。`footprint-installed-inventory.json` 与两份 `footprint-application-inputs*.json` 保留清单，可用 `verify-installed-windows.ps1` 复测调用方选择的软件。

最终报告脚本通过 PowerShell 语法检查及单独的 7-Zip 报告流程烟雾检查；原 14+2 软件记录未因烟雾检查改判。最终工作区测试进程扫描为 0；该扫描和源码摘要核对保存在本轮快照与 footprint-post-smoke-cleanup.json，不能替代失败的软件还原检查。

## 2026-11-28：持续目标，首显推进与菜单几何分类候选修正

目标保持 active，不设预算；未通过验收，不标记完成。当前样式修订 `e30e4e7b92dd`，桥接仍为 `0e92d2f4294f`。没有软件专用适配，没有更新候选运行包。

新增通用只读准备状态和有界隐藏作业窗口诊断，将观察时限作为显式参数。发现 Qt Linguist 先前可见且线程响应，但 `preparation=14`、cloaked=1、绘制=0：首显推进依赖被合成遮蔽抑制的绘制/后续位置消息。通用反例在修复前同样失败；现在于 WM_SHOWWINDOW 回调完成时直接排队原有最终呈现流程，允许排队时 WS_VISIBLE 尚未提交。反例修复后为 preparation=0、cloaked=0、绘制=3。

另以真实 HWND 验证：WS_CAPTION 和 HMENU 可同时存在，但原生 NCCALCSIZE 已由应用改为完整客户区。旧菜单快捷条件造成两项错误授权。共享分类器不再单凭菜单资源认定原生标题；实际原生菜单/滚动条、DPI 不同调用方及客户区标题的正向场景保留。局部断言通过不代表早期创建时的临时分类已无回归风险，仍须排查下述真实软件现象。

| 当前修订验证 | x64 | Win32 |
| --- | --- | --- |
| 原标题/首显等待/菜单反例与还原 | 188/188 | 188/188 |
| 完整串行 CTest | 46/55，205.96 秒 | 44/53，279.51 秒 |

两套完整回归各有九项失败，完整清单保存在机器可读快照。包括背景归属、颜色还原、低权限/同步启动、回退、跨进程、视觉及部分生命周期检查。初次元数据查询与后来成功的诊断查询不构成原子快照，必须先区分初次 busy/timeout，不能将所有 rendererReady=0 都归因于无绘制。

较早修订 `83f72c78c2f3` 的独立逐帧批次是 x64 7/13、Win32 13/13；x64 六项有合并更新缺口，失败保留。当前修订完整回归中的逐帧批次另有结果，不能据此改判旧批次，也没有修改采集器或宣称解决合并更新。

手动活动桌面诊断只对一个在作业对象中挂起创建的根 PID 发布策略；先启动测试控制器再正常 ResumeThread。控制器 HWND 必须匹配本次控制器 PID，接管所有权必须属于该控制器或其宿主；不接管用户已有进程，不声称覆盖全部子进程或不受控自然启动。观察窗口为 15 秒。

| 当前修订活动根进程观察 | 结果 |
| --- | --- |
| Qt Linguist | 可见、无合成遮蔽、准备状态 0、绘制 3 次、显式还原及退出；仅元数据通过 |
| 7-Zip | 本轮仍隐藏，未收到 SHOW；未计为软件覆盖，正常退出未确认 |
| Word | 主窗口仍报告 Native，但标题 top=11、bottom=2，绘制 0；未覆盖 |

较早修订中 7-Zip/Qt Linguist 的成功根进程元数据记录仍保留，但不升级为当前修订或全程像素通过。最初新活动模式错误地启动了第二个根进程而不是恢复原挂起进程，产生的 0xC0000142 日志标为无效比较；已修复恢复执行及桌面句柄归属流程，未将那两项当作生产实现比较。

当前报告脚本语法通过且生成了新结构报告，但当前 7-Zip 报告流程没有观测到可见顶层窗口，因此该软件元数据试验仍失败，不称为成功烟雾验收。所有真实软件 `startupPixelAccepted=false`，全部软件/整个启动过程/可靠还原仍未验收。

下一步重点是最终客户区边界是否在应用外层子类过程返回后改变，以及 NCCREATE 阶段的强制 FRAMECHANGED/临时后端选择是否影响应用初始化；同时记录根进程的显示意图与实际加载实现版本。需先建立受控反例/A-B 证据，再决定是否推迟框架修改，不能用软件名称分支补洞。采集端随后按获取、回读和归属判断分别测时，继续严格拒绝不可用/合并更新，不放宽判据。

证据：`out/startup-coverage/exposure-menu-evidence-e30e4e7b92dd-20261128.json`、`current-acceptance.json`、`before-exposure-menu-acceptance-20261128.json`、`menu-geometry-final-ctest-{x64,Win32}.log`、`exposure-before-x64.log`、`menu-geometry-before-x64.log`、`menu-geometry-active-*-x64.log` 及 `menu-geometry-script-smoke-x64/summary.json`。

## 2026-11-28：最终子类几何与双架构区域还原反例

目标仍为 active、不设预算，completionAllowed=false；当前修订 cd6f746284f4，桥接 0e92d2f4294f，没有更新候选运行包。原生／客户区标题类型在完整应用子类消息链返回后，以已提交客户区边界重新校正。区域原始快照保留至租约结束；还原 API 返回成功但实际区域不符时，报告 ERROR_RETRY，避免只凭 API 返回值宣称还原。没有进程名、应用名或专用窗口类分支。

新增 caption_final_subclass_geometry 在私有桌面覆盖外层子类改写 NCCALCSIZE、吞掉 WINDOWPOSCHANGED、有／无标题安全位置、两次往返和撤销。Win32 90/90；x64 70/90，20 项失败集中于客户区模式区域释放和最终 DWM／区域还原，类型与范围校正通过。独立区域测试同时证明：禁用原生 DWM 渲染时，SetWindowRgn(NULL) 可返回成功但仍留下区域，现有 Restore 返回 ERROR_RETRY；恢复策略并重新提交后可利用保留的快照再还原。前期带 IAT 追踪的诊断源码和日志保留；最终判定使用去掉 IAT 追踪的回归。

双架构构建通过，源码摘要已冻结核对。完整 CTest 串行执行：Win32 45/54，296.94 秒；x64 32/56，322.47 秒。所有失败和超时保留。x64 的 13 个逐帧批次失败，部分首个遮挡窗口明确属于外部 widget_regression.exe（PID 11516，矩形 0,0–3840,2100、置顶、非测试作业）。另有无此遮挡但更新合并的失败，故不能把整批归因于注入回归，也不能升级为通过。没有修改采集判据或重复挑选成功帧；没有停止或改动该外部项目窗口。x64 私有桌面的区域反例独立于这些遮挡。

当前修订以 15 秒窗口复测三个自建、挂起创建后正常恢复的活动桌面根进程：

| 软件观察 | 本轮结果 | 验收限制 |
| --- | --- | --- |
| Word 主窗口 | Extended，top=2/bottom=56，标题位置 1，绘制 3 次，所有权移除与退出 | 修正了先前 Native、top=11/bottom=2、绘制 0 的元数据反例；未验证全程合成像素 |
| Qt Linguist | Native，top=11/bottom=45，绘制 4 次，所有权移除与退出 | 仅渲染元数据 |
| 7-Zip | 收到 SHOW，但仍 cloaked=1，查询未返回、绘制 0、所有权还原失败，随后退出 | 不能算真实可见窗口；查询中的范围 0 非有效测量 |

三项均 startupPixelAccepted=false、applicationStartupAccepted=false。当前探针尚未查询 NativeFrameRestoreError 或证明目标实际加载模块身份；所有权移除不等于原始 DWM／区域／像素还原。该缺口明确列入下一轮，Word 元数据改善不是整个软件启动验收。

刷新清单仍为 69 条非系统卸载记录、189 个开始菜单入口，不等于已测 GUI 软件数量。此前其它软件结果保留，没有据本轮三个根进程观察升级为当前修订全覆盖。结束时工作区或本轮观察根 PID 的残留进程为 0，新探针脚本语法和 git diff --check 通过。

证据：out/startup-coverage/final-geometry-evidence-cd6f746284f4-20261128.json、current-acceptance.json、final-geometry-source-cd6f746284f4.json、final-geometry-full-{build,ctest}-{x64,Win32}.log、final-geometry-lasttest-{x64,Win32}.log、final-geometry-active-*-x64.log、final-geometry-active-results-x64.json、final-geometry-installed-inventory.json、final-geometry-cleanup-20261128.json。

## 2026-11-28：通用 API 错误码修复、隔离像素验证和软件矩阵

目标仍 active、不设预算，completionAllowed=false。当前样式 DLL ca9e33728b6a，桥接 0e92d2f4294f，未更新候选运行包。新增验证和修正均按公共窗口／API 能力工作，没有应用专用适配；生产构建的框架研究及专用后端选项保持 OFF。

受控诊断在窗口仍附加时逐项撤销转发，确认 GetWindowLongPtrW 转发导致 x64 区域恢复失败。样式读取函数额外 GetPropW 覆盖了原生 GetLastError；现保留原 API 的错误码，非 GWL_STYLE 查询直接返回原值、避免多余属性查询。新增 154 项合同测试，两架构修复前均失败 100 项，修复后 154/154。最终子类几何测试两架构均 90/90，先前 x64 20 项区域释放／恢复失败消失。软件探针新增每项响应有效性、未完成事务、窗口可见／遮蔽标志、客户区模式转换错误、实际加载 DLL 的文件身份校验，判据反例 15/15。该转换错误字段仍不能替代撤销后的 DWM／区域／像素采样。

手动 IsolatedDesktopRunner 创建自己的桌面和 KILL_ON_JOB_CLOSE 作业，只有显式 --active 才切换输入桌面；独立守护在父进程退出或超时后恢复原桌面。正常、超时和主动终止父进程三种验证均恢复 Default、无进程残留。超时验证最初误把返回值当作 WAIT_TIMEOUT=258，已按运行器实际返回的 ERROR_TIMEOUT=1460 修正断言并复测；最初失败报告保留。普通 CTest 不自动切换桌面。此次双架构测试均使用 x64 运行器，不宣称测试了 x86 运行器的守护路径。

冻结核心实现后，x64 分为不重叠的 13 项逐帧批次和 44 项其余回归：13/13（28.70 秒）、43/44（92.27 秒），合计 56/57，剩余 qt_frontend_lifecycle。Win32 完整 54/55（112.32 秒），包括全部 13 项逐帧通过；剩余 external_local_startup_messages：客户区标题窗口在 WM_CREATE 内自行显示时，首显无所有权、首个绘制已有所有权。所有原始失败保留，没有放宽更新连续性、遮挡归属、标题及客户区像素断言。新隔离环境排除了先前外部置顶窗口的遮挡，旧批次不改判；批次时长不能用作同环境的性能 A/B 结论。

之后的控制器修订使显式 --background 在托盘不可用时也保持无界面，避免额外 Qt 前端与手动连接前端的进程句柄脱节。无托盘的修复前断言记录到额外前端；修复后的两个 Qt 生命周期检查通过。该控制器修订后的定向回归 x64 4/5、Win32 2/3，controller_synchronous_startup 均在空闲期尝试计数断言失败。尚未区分实际重复注入和迟到的新窗口发现，未删断言或把计数变化视作允许。控制器和测试源码晚于核心完整批次，因此仍保留 sourceChangedSinceLastFullRegression=true，不将旧完整批次冒充当前控制器的完整通过结果。

使用新的独立测试数据目录，通过默认控制器路径在私有桌面重测 14 项软件与两个 x86 工具；强化判据后的当前窗口元数据为 9/14、2/2。这不是软件覆盖通过率，所有 applicationStartupAccepted、startupPixelAccepted、startupCompletionVerified 仍为 false。

| 当前软件观察 | 判定 |
| --- | --- |
| 7-Zip、字符映射表、winver、JConsole、Qt Designer、Qt Linguist、Qt Creator、Word、Excel | 当前观察窗口有绘制、有效查询及加载实现身份等元数据；不等于完整软件启动 |
| Chrome、VS Code、Edge、记事本 | 已接管且查询有效，但原标题安全位置待处理、绘制 0；未覆盖 |
| PowerPoint | 主窗口 PPTFrameClass 已有绘制 6 次和原位置元数据；MsoSplash 在最终观察前销毁，没有其全程像素证据，整项仍失败 |
| x86 字符映射表、x86 winver | 当前观察窗口元数据通过；未验证全程像素 |

Word、Excel、Qt Designer 未确认正常退出；所有权移除不代表可靠恢复，作业终止也不算成功退出。15 秒活动根进程诊断的 Word、Qt Linguist、7-Zip 均记录到当前 DLL 身份、有效状态和绘制，但只覆盖所建根进程及观察区间，不能替代默认路径／所有子进程／不受控自然启动验证。

刷新清单为 69 条非系统卸载记录、189 个开始菜单 AppID，并只读解析 168 个快捷入口；它们不是 GUI 应用数量或已测覆盖数。未执行这些新发现入口的命令，卸载／删除入口须排除执行。结束时工作区进程 0、输入桌面 Default，相关脚本语法与 git diff --check 通过。下一步保留首显接管、空闲尝试、自绘标题安全位置、软件瞬态窗口全程像素和退出／还原缺口，目标不标记完成。

证据：out/startup-coverage/policy-error-evidence-ca9e33728b6a-20261128.json、current-acceptance.json、policy-error-isolated-{pixels,remaining}-x64.log、policy-error-isolated-full-Win32.log、policy-error-isolated-final-lasttest-*.log、qt-background-{before,after}-x64.log、qt-background-after-Win32.log、policy-error-installed-{x64,Win32}/summary.json、policy-error-active-*-x64.log、policy-desktop-preflight*.json、policy-error-installed-inventory.json、policy-error-start-menu-endpoints.json、policy-error-cleanup-20261128.json。

## 2026-11-28：CREATE 首显顺序、辅助表面过滤与真实软件扩展

目标 active、不设预算，completionAllowed=false。实现 16379552c989，桥接 c24705a12a89。两种进程内桥接路线在应用 WM_CREATE 回调前准备 HWND，覆盖 CREATE 内自行 ShowWindow 的通用反例。新增 local_thread_message_order；原始失败日志保留，修复后两架构各 5/5，外部本地启动消息测试各连续 8 次通过。

空闲尝试计数增量来自新建透明、不激活的辅助表面。仅按 WS_EX_LAYERED、WS_EX_TRANSPARENT、WS_EX_NOACTIVATE 且无 APPWINDOW/标题/系统菜单/尺寸框判断无窗口管理控件；不使用软件或窗口类名称。新增 generic_window_eligibility 覆盖该反例及三类仍应接管的正例，11/11 双架构通过，保留全局空闲尝试断言。

隔离活动桌面完整回归 x64 59/59（112.44 秒）、Win32 57/57（118.02 秒），结束恢复原桌面。9 个冻结源文件哈希仍一致。2.203 秒空闲夹具中控制器/宿主 CPU 增量均 0；此样本不构成实际软件性能验收。

真实入口扩展至 x64 21 个、x86 3 个，元数据分别通过 12/21、2/3。首次 PowerShell 5.1 运行因原生命令参数序列化错误作废并保留；脚本明确要求 PowerShell 7.3+ Standard，正确重跑仍保留所有失败。Chrome、Code、Edge、Notepad 原标题安全位置未解决；Paint 遮蔽未释放且查询超时；Excel、PowerPoint 瞬态窗口未验收；Qt Designer/Excel/Paint 正常退出未确认；ODBC 两架构和 Steps Recorder 启动错误 740。所有软件 startupPixelAccepted=false、applicationStartupAccepted=false，不能以主窗口元数据、属性撤销或作业清理代替完整像素/还原/正常退出验收。

证据：out/startup-coverage/utility-create-evidence-16379552c989-20261128.json、current-acceptance.json、utility-create-full-{x64,Win32}.log、utility-create-full-lasttest-{x64,Win32}.log、utility-create-installed-ps7-{x64,Win32}/summary.json。历史失败快照不覆盖。下一步首先定位 Paint 的通用启动挂起，再处理客户区自绘标题和全启动合成像素，未通过不标记完成。

## 2026-11-28：首显探测合并与已占用前缀拒绝

目标保持 active、无预算，completionAllowed=false；当前样式 46970d256875，桥接 c24705a12a89。没有按软件名、窗口类或版本选择新增适配，两个架构的七个实验／框架专用后端开关均为 OFF，候选包仍未更新。

带 PDB 的独立 RelWithDebInfo 诊断确认：Paint 在同步显示、子窗口布局以及最终呈现路径内执行 RefreshOriginalTitle／FindOriginalTitle，原始命中经应用、主题和 DWM 处理。初次同名 Release 诊断字节被规范缓存以 1306 拒绝；保留失败记录，改用不同配置后缀复测，没有覆盖生产缓存或绕过校验。

第一步在已有首显遮蔽期间合并同步布局失效，只在最终呈现阶段验证已完成的布局；首次完整重绘改变标题时再校验。反例修复前同步命中 66435／480762 次，修复后均为 0，最终仍拒绝已占用位置。该阶段样式 17af5cf40903 的两架构完整回归为 59/59、57/57，证据单独冻结保留。

第二步仅在发现原标题候选子 HWND 时进入移动预留；没有可移动标题 HWND、且原始命中已否决最小按钮前缀时提前拒绝，停止与成功位置无关的后续发现查询。该分支不提前接受任何位置，成功候选的逐像素校验、移动足迹、可见碰撞撤回和还原机制均保留。新增反例先失败，命中从 9 次降为 3 次；扩展完整前缀占用反例后，最终几何夹具两架构各 104 项通过。原控件定向诊断 188 项通过。

最新生产版本的隔离活动桌面完整回归 x64 59/59（110.52 秒）、Win32 57/57（113.53 秒），结束均确认恢复输入桌面。13 项冻结源文件摘要一致，不能将较早版本的回归混记为本版本。

真实 Paint 三轮交替对照中，最新注入实例的 SHOW 通知为 234／265／297ms，无注入为 172／203／203ms；这些是异步通知，不能代表实际解除遮蔽、首帧或启动完成。约 4.5 秒时，注入根进程累计 CPU 为 906.25–1296.875ms，无注入为 359.375–562.5ms，仍有明显性能缺口。上一修订注入根进程累计 CPU 为 1343.75–1718.75ms；不同轮次的硬件负载存在变化，不能将这几个样本当作总体性能验收。根进程 CPU／内存样本不包含整个进程树和控制器。

Paint 当前在 5.5 秒时已解除遮蔽、响应查询，撤销属性与正常退出检查恢复；原标题槽仍 pending，captionPaints=0，整项仍失败。撤销属性和正常退出不代表 DWM／区域／几何的真实还原及像素检查通过。

最新私有桌面真实入口矩阵为 x64 21 项、Win32 3 项；仅观察 HWND 元数据通过 12/21、2/3，不是软件覆盖通过率。Chrome、Code、Edge、Notepad、Paint 仍无按钮呈现；Excel、PowerPoint 启动页在最终观察前销毁，缺少完整生命周期像素；Excel 主窗口和对话框虽有呈现元数据，正常退出仍未确认；Qt Designer 正常退出未确认；ODBC 两架构和 Steps Recorder 启动错误 740。所有 applicationStartupAccepted、startupPixelAccepted、startupCompletionVerified 仍为 false，完整软件启动像素验收数为 0。

保留此前无效参数、字节校验拒绝、反例失败及旧 Win32 测试宿主占用导致的链接失败。核验该孤立实例的路径、参数、启动时间后清理了本任务旧控制器，宿主随之退出，重建成功；未操作其他项目的窗口。下一步先量化实际解除遮蔽时延、定位最终发现与失败预留后的重复查询，再继续通用客户区标题覆盖、默认入口完整逐帧归属／负对照及真实客户区与还原像素，未达到验收不标记完成。

证据：out/startup-coverage/occupied-prefix-evidence-46970d256875-20261128.json、current-acceptance.json、occupied-prefix-full-{x64,Win32}.log、occupied-prefix-full-lasttest-{x64,Win32}.log、occupied-prefix-installed-{x64,Win32}/summary.json、occupied-prefix-paint-comparison.json、occupied-prefix-backend-configuration.json；上一阶段冻结证据为 title-coalesce-evidence-17af5cf40903-20261128.json。所有历史证据继续保留。

## 2026-11-28：失败预留扫描、加载器快照与新增软件失败

目标保持 active、无预算，completionAllowed=false；当前样式 5a0b30119452、桥接 c24705a12a89。未加入按软件／窗口类／版本分派的新增适配，候选运行包未更新。

失败控件预留原先执行一次随后必然丢弃的标题扫描。新增通用超宽标题控件反例先失败：基础扫描 63 次、预留前置查询 0 次，整个刷新 189 次；现在仅预留成功时验证该候选，失败后先清理，再验证还原布局，刷新为 126 次。成功预留、清理后的校验、碰撞和重入销毁检查保留；原标题夹具当前 192 项通过。

中间修订 02a01ffe0021 的完整回归为 x64 58/59、Win32 56/57，隐藏窗口引导测试均首次原生附加失败。首次报告的 126 实际来自把所有模块枚举失败都当成“模块不存在”。补充 UTF-8 诊断并保留原始枚举错误后，反复实验确认真实错误为 24（ERROR_BAD_LENGTH）。[微软文档](https://learn.microsoft.com/en-us/windows/win32/api/tlhelp32/nf-tlhelp32-createtoolhelp32snapshot) 说明加载器模块列表变化时快照可能返回该错误。

新增 module-snapshot.h 仅对该错误按 1ms 请求等待重试，源映像核验的快照重试期限为 50ms，Bootstrap 内所有模块查找共享原来的 250／2000ms 绝对截止时间；访问拒绝、部分复制／架构错误和参数错误立即返回，不把重试变成无期限等待。10 项策略测试修复前 5 项失败，修复后两架构均 10/10。隐藏窗口线程引导两架构各连续 25 次通过，原有挂起 GUI 线程超时取消、迟到请求撤销和精确还原断言未放宽。

最终完整回归 x64 60/60（111.43 秒）、Win32 58/58（114.64 秒），输入桌面均恢复。17 项冻结源文件摘要一致。中间完整失败、原始 126 和精确 24 诊断、策略反例失败及重复测试均保留，不以最终通过覆盖旧证据。

新增只读 OwnedWindowTiming 手动工具：核验探针完整映像路径、直接应用子进程路径、父 PID 和创建时间，只在该探针唯一命名桌面记录候选根 HWND 的可见／DWMWA_CLOAKED 状态，结束恢复观察线程自己的桌面关联，不切换输入桌面。非探针负对照在创建日志前以 3 拒绝。三个交替对照中 Paint 注入根进程约 4.5 秒累计 CPU 为 781.25／828.125／843.75ms，基线为 359.375／406.25／421.875ms；可见后额外遮蔽约 672／687／688ms，基线为 0。SHOW 通知为应用启动后的计时，DWM 状态为探针创建后的计时，不能直接混用。10ms 是配置的轮询睡眠，状态不是合成帧，私有非活动桌面的时延不能代表前台完整启动性能验收。

Paint 原标题仍 pending、绘制 0；CPU 与解除遮蔽延迟继续未通过验收。拓扑首次记录未使用目标 DPI 上下文，原日志保留为暂定几何；修正观察工具后使用 WindowGeometryScope，在 144 DPI 中记录原标题候选带为 54px、多处客户区子窗口高于该带。该快照仅用于下一轮通用能力分析，不是已证明可平移控件或按钮像素证据。

实际入口扩展到 x64 25 项、Win32 4 项：新增 MinGW Qt Designer／Assistant、Python IDLE 和双架构 PowerShell ISE。ISE 使用 [NoProfile 参数](https://learn.microsoft.com/en-us/powershell/module/microsoft.powershell.core/about/about_powershell_ise_exe?view=powershell-5.1)，不打开或执行用户脚本；IDLE 使用 -I -m idlelib -n，不传用户脚本、不使用请求启动脚本的 -s。这些只是手动测试输入，运行时没有加入相应名称分支。

当前观察窗口元数据为 15/25、2/4；完整软件启动像素通过仍为 0。Qt Designer 的两种编译版本正常退出仍未确认；Excel／PowerPoint 瞬态窗口缺口、Chrome／Code／Edge／Notepad／Paint 原标题覆盖、ODBC 两架构及 Steps Recorder 错误 740 均保留。

新增的 IDLE 是优先处理的失败：无注入时约 453ms 显示并正常退出；当前注入在 5.5 秒和 30 秒内均未观察到主窗口 SHOW，多处已管理 HWND 仍隐藏、cloaked，正常退出未确认。自有诊断进程原生栈显示 Tcl 事件循环，确切生命周期原因尚未定位，不能据此声称是无限死锁，也未写任何 Tk／IDLE 专用绕过。

ISE 两架构在基线与注入观察中均未通过 SHOW 时组合资格判定，稍后注入实例具有所有权和绘制记录，仍不能证明显示前准备。早先将其解释为无标题只是推断：现有日志没有保存 SHOW 时每项标题、样式、分层状态的原始操作数，确切原因待补充。修正说明前的证据快照另存，原始日志未改动，不把资格失败或迟到附加改成通过。

新增入口账本关联历史 168 条快捷记录与当前 29 个测试输入：24 个快捷入口有同可执行文件的测试观察，144 个仍无对应测试；所有快捷入口／默认激活路径仍未验收。这不是 24 项软件覆盖或快捷入口执行成功，也不能把 69 条卸载项、189 个开始标识等库存数当作 GUI 覆盖数。29 项实际输入中仅 17 项有元数据通过，启动像素验收数 0。

下一步优先解决隐藏辅助表面与真实应用窗口的通用生命周期、补充初始无标题／分层等资格操作数，并使用目标 DPI 上下文分析原行空间；同时继续实际默认启动的全程合成帧、按钮／客户区像素、真实 DWM／区域／几何还原与正常退出验证。所有交付条件继续为 false，目标不标记完成。

证据：out/startup-coverage/module-snapshot-evidence-5a0b30119452-20261128.json、current-acceptance.json、module-snapshot-installed-endpoint-ledger.json、module-snapshot-full-{x64,Win32}.log、module-snapshot-bootstrap-repeat-{x64,Win32}.log、module-snapshot-installed-{x64,Win32}/summary.json、module-snapshot-paint-comparison.json、module-snapshot-topology-dpi-styled-1-timing.jsonl、module-snapshot-idle-long.log、module-snapshot-idle-stack-*.log、module-snapshot-baseline-*.log。观察工具源码和全部修复前反例日志位于同一证据目录。

### 2026-11-28：隐藏初始化提交与 DWM API 语义（e9cf0c9c08f9）

隐藏 Attach 保留首显前的原生 NC 策略和外观设置，将显式 FRAMECHANGED 与管理区域提交移到宿主 Show 调用栈结束后的带生命周期标识消息。准备阶段不执行管理几何重排；真正提交前重新捕获应用最终区域，未提交过的隐藏窗口解除管理时保留应用后续设置的区域，重复捕获释放旧 GDI 快照。修复后的通用同步初始化反例为 25/25，两架构各重复 12 次通过。原始失败 15 项中 5 项失败的日志保留。曾试验的更宽“异步隐藏 WINDOWPOS 一律禁止”断言在未注入客户区标题窗口也失败，已撤回该不成立的假设；不据此声称异步生命周期已经全面验收。

DWM getter/setter 转发后保留底层 LastError，避免属性查询和跟踪消息污染原 API 结果；负对照先有 178 项中 18 项失败，修复后 190/190。原标题精确扫描/碰撞 192/192、最终几何 104/104 保持通过。生产完整回归 x64 61/61（112.16 秒）、Win32 59/59（111.93 秒），输入桌面均恢复，21 项冻结源文件核验通过。

真实入口复测为 x64 15/25、Win32 2/4 元数据通过。Python IDLE 恢复显示、绘制和正常退出，仍不等于完整启动像素验收。Chromium、Notepad 和 Paint 标题槽、Office 瞬态窗口、ISE SHOW 资格、部分应用正常退出与错误 740 入口继续未通过。29 项输入链接到 24 个历史快捷入口，144 个未链接；快捷或默认激活路径均未验收。

三组交替 Paint 基线 CPU 为 406.25/453.125/468.75ms，注入为 765.625/687.5/937.5ms；显示后额外遮蔽为 750/750/828ms，基线为 0。这是约 4.5 秒自有私有桌面进程观察，不能代表合成首帧时延，性能继续未验收。真实软件完整启动像素通过数仍为 0，所有交付条件保持 false，目标 active。

证据：out/startup-coverage/neutral-preparation-evidence-e9cf0c9c08f9-20261128.json、neutral-preparation-installed-endpoint-ledger.json、neutral-preparation-full-{x64,Win32}.log、neutral-preparation-repeat-{x64,Win32}.log、neutral-preparation-installed-{x64,Win32}/summary.json、neutral-preparation-paint-comparison.json；中间失败及负对照日志均保留。

### 2026-11-28：通用辅助表面与默认桌面标题帧观察（c5cca03ed27d）

完整回归曾在 unchanged 的“空闲不得重复注入”断言失败：新增尝试来自无窗口管理控件、不激活且非分层的辅助表面，扩展样式 0x08200000 / 0x08000008。未按类名或软件名绕过。资格规则按能力排除这些表面，保留不透明分层 UI、显式 APPWINDOW 与带管理样式的窗口。原四类正负例不变，新增反例先有 19 项中 2 项失败，修复后两架构 19/19；原失败日志保留。原空闲断言各连续 6 次通过。最终完整回归 x64 61/61（114.45 秒）、Win32 59/59（113.44 秒），全部恢复输入桌面，30 项冻结源文件摘要核验通过。

加入仅用于手动验证的 --caption-pixels，使用隔离活动桌面的默认 desktop-startup 策略，未使用目标 PID 选择策略。启动前证明完整稳定的自有背景；应用执行后的每次合成图像更新最多保存 512 份自有 200×160 区域，结束采集后再查询按钮几何，防止同步诊断扰动启动。逐帧账本记录 QPC、累积帧、窗口/进程、区域和 DPI。未证实的几何、遮挡、积压、缓冲区超限、缺失或错误形状按钮均拒绝。完整背景之外改动、异地裁剪改动等负对照通过，背景检查 11/11、按钮空间检查 43/43。早期纯色背景误判、坐标查询扰动、输入辅助表面遮挡、编译失败及参数传递失败均保留；关于 alpha 的解释未获单独证实，RGB 比较不能被表述为已定位该底层原因。

c5cca03ed27d 真实入口元数据为 x64 16/25、Win32 2/4。增加的一项为 Excel 本轮只观察到一个主窗口，不能证明此前 3 个根窗口中的瞬态缺口已修复；本轮 Excel 正常退出也未确认。历史 168 条快捷入口仍只有 24 条链接到测试可执行文件，144 条未链接，全部快捷/默认激活路径未验收。

实际默认策略的单次 4 秒标题观察中，IDLE 15 幅标题图像全部匹配、无积压/遮挡，关闭注入的负对照 22 幅不匹配；x64 和 Win32 通用夹具分别 3 幅匹配并有有效负对照。该结果仅是本次标题区域像素检查通过，客户区内容、启动完成、所有瞬态/辅助表面和真实还原未证明，完整软件启动像素验收仍为 0。7-Zip 本轮 4 幅标题均匹配但有 2 次早期遮挡，仍拒绝；Paint 标题缺失，仍拒绝。Win32 初始手动调用因参数传递返回 2，未计入验证；PS7 Standard + 参数数组重测的独立日志保留。

ISE 两架构日志现在保留 SHOW 原始操作数：主窗口首次显示时标题长度 0、可准备能力 true、无所有权；稍后才有所有权及绘制。因此属于迟到附加，不可算显示前准备。下一步优先验证“初始无标题但显式声明 APPWINDOW 的窗口”通用生命周期，不写 ISE 专用逻辑。

Paint 三轮私有桌面对照 CPU 为基线 328.125/421.875/421.875ms，注入 828.125/859.375/734.375ms；额外可见后遮蔽 766/766/844ms，基线 0。这些是约 4.5 秒 CPU/可见状态观察，不能代表首个合成帧，实际性能仍未验收。

另有自有 GUI 生命周期诊断：去掉补救 deiconify，基线与注入实例在 500/1400/2800ms 均保持 normal、mapped=1，并在约 4.6 秒正常离开。此项只核对该夹具初始映射意图，采集程序整体返回失败，不能算标题或真实软件启动验收。

所有交付条件继续为 false，目标 active、无预算，候选包未更新。证据：out/startup-coverage/noactivate-auxiliary-evidence-c5cca03ed27d-20261128.json、current-acceptance.json、noactivate-auxiliary-installed-endpoint-ledger.json、noactivate-auxiliary-full-{x64,Win32}.log、noactivate-auxiliary-idle-repeat-{x64,Win32}.log、noactivate-auxiliary-installed-{x64,Win32}/summary.json、noactivate-auxiliary-caption-applications.json、noactivate-auxiliary-paint-comparison.json、noactivate-auxiliary-active-hidden-map-*-ps7.jsonl。修复前反例 noactivate-auxiliary-before-tests.log、desktop-caption-full-x64.log 和全部早期采集日志均未覆盖。

### 2026-11-28 隐藏窗口类型变化与真实入口复测

桥接和控制器按通用的显式 WS_EX_APPWINDOW 角色准备未命名窗口。管理窗口在隐藏阶段观察应用已提交的窗口几何，据此协调后端，避免保存陈旧的窗口类型。此时仍保留首显前的准备顺序。两架构窗口角色检查均为 215/215，隐藏准备检查均为 35/35。样式 04b824cd2ca0 与桥接 80c6dc2bdc11 的完整回归为 x64 61/61、Win32 56/59。Win32 的三个失败涉及背景证明及两组捕获的帧合并。两种架构的 PowerShell ISE 首次显示元数据确认空标题、已持有管理状态和同步准备。

本批共验证 38 个自有进程树入口，23 个通过窗口元数据检查，7 个被 ERROR_ELEVATION_REQUIRED 阻止。168 条已解析快捷记录中，33 条有关联的可执行文件观察、135 条无关联证据。可执行文件关联、直接创建自有进程树和快捷方式默认激活分别记录。完整启动验收通过数为 0。详见 [入口账本](out/startup-coverage/hidden-type-change-installed-endpoint-ledger.json) 和 [当前验收状态](out/startup-coverage/current-acceptance.json)。

四轮初始 ISE 试验因全屏背景未稳定而在启动前停止。后续两架构的带注入试验及无注入对照均通过背景基线并确实启动目标。全部仍未通过标题像素验收，观察到的缺口包括遮挡、过期窗口几何和合并帧。这些试验均保留了帧账本和输入桌面恢复结果。详见 [初始试验](out/startup-coverage/hidden-type-change-ise-caption-results.json)、[x64 带注入帧账本](out/startup-coverage/backdrop-diagnostic-x64-styled/caption-pixels.json) 和 [Win32 带注入帧账本](out/startup-coverage/backdrop-diagnostic-Win32-styled/caption-pixels.json)。

### 全屏基线与真实标题帧复测

全屏背景已验证时，采集器直接采用严格匹配的 RGB 基线，省去额外的 GPU 背景副本。尚未定位应用窗口时只执行全屏检查，避免读取或保存示例标题区域。新增反例在修复前复现一次失败；修复后两种架构各连续三轮通过全部 12 项检查，合成像素专项各 7/7。早期 Win32 全量回归的三项失败另行保留。详见 [采集修复证据](out/startup-coverage/backdrop-no-crop-evidence-04b824cd2ca0.json)。

x64 Python IDLE 带注入试验取得 19 幅经空间识别的三按钮标题帧，记录期无合并、遮挡、未归属或未着色帧，应用正常退出。无注入对照取得 22 幅未着色标题帧，并有一帧合并。Paint 带注入试验取得 3 幅未着色标题帧，两幅更新因遮挡无归属，Paint 对照和 ISE 两架构试验均未通过标题帧验收。IDLE 客户区像素、完整启动与真实还原仍待验证。所有试验均恢复输入桌面，完整应用验收仍为 0。详见 [真实应用试验](out/startup-coverage/backdrop-no-crop-actual-caption-results.json)。

本修订另做三组私有桌面 Paint 对照。进程在约 4.5 秒时累计 CPU 为基线 421.875–515.625 ms、注入 968.75–1015.625 ms。首次采样到可见属性后的额外遮蔽为基线 0 ms，注入 985–1266 ms。三轮注入均首显前接管，标题槽继续等待，按钮绘制次数为 0。六轮均正常退出。数值来自自有进程状态与 CPU 采样，合成首帧时延仍待核实。详见 [Paint 对照原始数据](out/startup-coverage/hidden-type-change-paint-comparison.json)。

采集修复后的完整回归为 x64 61/61（124.73 秒）和 Win32 59/59（141.41 秒），隔离桌面均恢复。早期失败仍留在原始日志。真实软件的客户区像素、完整启动、可靠还原和运行性能仍未验收。详见 [本轮完整回归与帧证据](out/startup-coverage/backdrop-no-crop-evidence-04b824cd2ca0.json)。

三次独立的 Paint 诊断启动使用带符号的样式副本和字节核验一致的生产桥接。两次在首显提交中采中标题槽逐像素命中验证，应用原始窗口过程正在 DwmDefWindowProc 中等待 ALPC；第三次采样未落到同一路径。两次返回地址均映射至 original-title-layout.h 第 154 行和 chrome.cpp 第 1164 行。该证据定位到一个耗时路径，尚未量化它占整个启动的比例。详见 [诊断试验](out/startup-coverage/hidden-type-change-symbol-paint-results.json) 和 [符号与源码映射](out/startup-coverage/hidden-type-change-symbol-source-lines.txt)。

### 2026-11-29 标题带左缘冲突与 Paint 启动性能

优先扫描按钮区域的候选版本 21d524d92a3a 在 Paint 三次启动中仍没有标题按钮绘制，遮蔽间隔为 1515–3735 毫秒。完整回归 x64 为 60/61，Win32 为 59/59。已撤回该顺序并保留失败日志、候选源码和回退构建身份。随后在独立诊断构建中启动三次 Paint。三次都在原行逐像素扫描的第 14,041 次命中找到同一个阻塞像素，位于标题带左缘，窗口相对坐标 (11, 45)，结果为 HTCLIENT。诊断构建的计时与生产对照分别保留。[被撤回的候选](out/startup-coverage/button-area-first-isolated-verification.json) [三次原始命中诊断](out/startup-coverage/title-prefix-trace-paint-results.json)

bdd0a9b39633 优先逐像素检查标题带左缘，再检查候选前缀的其余像素。碰撞条件和总预算保持一致。反例将左缘控件设在三条发现行之外，旧顺序用了 6,553 次命中调用并触发次数断言。新顺序为 365 次，两种架构各 194 项标题断言全部通过，现有的采样间一像素冲突检查通过。两种生产架构使用相同版本的样式载荷和空适配器注册表。34 项源文件哈希与 16 项构建文件哈希核验一致。[修复前反例](out/startup-coverage/title-leading-edge-before-x64.log) [构建身份](out/startup-coverage/title-leading-edge-build-identity.json)

左缘优化前后各交替启动三对自有 Paint 进程。注入组从可见到解除遮蔽由 1203／1156／1532 毫秒缩短至 313／375／328 毫秒，约 4.5 秒时的累计 CPU 由 921.88／1312.50／1234.38 毫秒降至 562.50／625.00／640.62 毫秒。无注入组均未观察到遮蔽间隔。轮询仅记录窗口状态，合成首帧时序仍未验证。注入组均已在显示通知前接管并正常退出，标题位置仍待处理，按钮绘制计数为零。活动隔离桌面的注入样本有 4 幅未匹配帧和 2 次遮挡。关闭注入的对照有 14 幅未匹配帧并出现合并更新。两组标题像素检查均未通过，输入桌面均已恢复。[前后时序与 CPU](out/startup-coverage/title-leading-edge-paint-phase-summary.json) [注入帧记录](out/startup-coverage/title-leading-edge-paint-caption-styled/caption-pixels.json) [关闭注入的帧记录](out/startup-coverage/title-leading-edge-paint-caption-negative/caption-pixels.json)

Win32 首轮完整回归 59/59。x64 首轮 56/61，涉及四项外部启动路径和通用窗口策略中的圆角断言。五项在相同二进制的独立复测中全部通过。原始失败日志保留，复测结果未用来推定首轮失败原因。[x64 首轮](out/startup-coverage/title-leading-edge-full-x64.log) [x64 定向复测](out/startup-coverage/title-leading-edge-x64-recheck-targeted.log) [Win32 完整回归](out/startup-coverage/title-leading-edge-full-Win32.log)

x64 完整重测通过 61/61，耗时 127.90 秒。Win32 完整回归耗时 137.17 秒，两轮都确认恢复输入桌面。实际默认策略复测选取 11 个已安装软件入口，元数据通过 x64 5/8 和 Win32 3/3，11 个进程均正常退出。Chrome、VS Code、Notepad 的标题渲染仍未通过。浏览器和编辑器使用独立配置和空工作区。此前更广的 38 个输入单独保留在旧版本账本。[x64 完整重测](out/startup-coverage/title-leading-edge-x64-recheck-full.log) [x64 实际入口](out/startup-coverage/title-leading-edge-installed-x64/summary.json) [Win32 实际入口](out/startup-coverage/title-leading-edge-installed-Win32/summary.json)

IDLE 单次 4 秒标题观察中，注入组 16 幅均匹配，未观察到合并、遮挡或不明归属。关闭注入的对照有 22 幅未匹配帧并出现一次合并更新。两组均恢复输入桌面。IDLE 的客户区像素、启动完成和真实还原未通过验收。所有软件完整启动验收通过数仍为零，目标保持 active，候选交付包未更新。[IDLE 像素对照](out/startup-coverage/title-leading-edge-idle-caption-results.json) [当前验收记录](out/startup-coverage/current-acceptance.json)

### 2026-11-29 真实窗口还原对照与应用后续 DWM 设置

使用 PowerShell 7.3+ 运行 verify-installed-restoration.ps1，传入构建目录、与 verify-installed-windows.ps1 相同格式的应用清单，以及新的证据目录。脚本按关闭注入、启用注入、关闭注入的顺序启动同一个入口，使用默认桌面启动策略和各自的私有桌面及作业。每次在还原前后各采样两次。样本记录窗口与线程身份、窗口样式、实际窗口矩形、相对客户区、区域矩形和 DWM 属性的原始返回。比较要求同一次启动内身份和样本稳定，跨启动有一一对应的已观察窗口。区域 API 返回无显式区域或查询错误时保留原始返回；DWM 读不到的字段单独列为未验证。[还原核对脚本](verify-installed-restoration.ps1) [窗口区域 API](https://learn.microsoft.com/en-us/windows/win32/api/winuser/nf-winuser-getwindowrgn)

bdd0a9b39633 在 8 个入口中有 5 个的可比较状态吻合。Qt Linguist 两次无注入基线的圆角偏好均为 2，注入时也是 2，解除接管后却变成 0。该窗口的实际矩形、区域和非客户区渲染读数恢复至基线。IDLE 的无注入基线位置本身变化，32 位 ISE 的根窗口类标识在每次启动中变化，均保留为未验证。对照检查使用 7-Zip 的真实样本，单独留下区域、圆角或非客户区渲染变更时均拒绝，同时拒绝其中一份样本被换成另一个 HWND。[修复前 x64](out/startup-coverage/actual-restoration-x64/summary.json) [修复前 Win32](out/startup-coverage/actual-restoration-Win32/summary.json) [负对照](out/startup-coverage/actual-restoration-audit-negative-controls.json)

通用修复沿用已有的 DWM 设置转发。成功的应用设置会保留该窗口最近请求的圆角偏好、背景材质和深色模式，清除规则与解除接管均使用它恢复。即便应用设置的值恰好等于当前规则，也会保存该次应用请求。已有测试可通过公开转发路径复现三个属性，旧版本 44 项断言中 6 项失败，候选 fe703420cf83 两种架构均通过 44/44。两架构的原生 API 语义各通过 190/190。[修复前反例](out/startup-coverage/actual-restoration-appearance-before-x64.log) [x64 复测](out/startup-coverage/actual-restoration-appearance-after-hidden-x64.log) [Win32 复测](out/startup-coverage/actual-restoration-appearance-after-hidden-Win32.log)

fe703420cf83 完整回归为 x64 61/61（121.12 秒）、Win32 59/59（130.72 秒），输入桌面均恢复。核验 36 项冻结源文件和 18 项构建文件。修复后实际还原对照仍为 5/8。Qt Linguist 两次无注入时序均从隐藏状态的圆角 0 变为首个可见样本的 2。启用注入时，首个隐藏且遮蔽的样本已是 2，解除接管后变成 0。字符映射表的无注入时序保持 0，解除接管也回到 0。轮询定位了 Qt Linguist 值发生变化的阶段，仍未确定实际写入者。该实机问题继续未验收。[完整回归与构建身份](out/startup-coverage/application-dwm-restore-evidence-fe703420cf83-20261129.json) [实际还原复测](out/startup-coverage/actual-restoration-appearance-installed-x64/summary.json) [原始圆角时序](out/startup-coverage/actual-restoration-qt-corner-timeline.json)

8 个入口均保留了 DWM 标题和文字颜色查询不支持的结果。客户区合成像素、可靠还原、全部已安装入口及全程无闪变验收仍未完成，目标保持 active，候选交付包未更新。[当前验收记录](out/startup-coverage/current-acceptance.json)

### 2026-11-29 首次布局完成后保留原始圆角

62a5d1715d3f 在确认由引擎建立合成遮蔽时，把圆角应用到已排队的首次呈现。此时应用已完成首次显示回调，先读取原本的偏好，再在解除遮蔽前应用最新规则。规则与此时的原始值相同时保留现有属性。隐藏期间收到规则更新时，以最后一项请求为准。仍保留不能建立该遮蔽时的既有即时应用路径。

反例通过直接 DWM 调用在原始 WM_SHOWWINDOW 回调中指定另一种圆角。旧版在 51 项断言中有 7 项失败，涉及初始化属性被提前覆盖、首次呈现的规则和值还原。修复后两种架构各通过 51/51，原生 API 语义各 190/190。[修复前反例](out/startup-coverage/show-corner-before-x64.log) [x64 复测](out/startup-coverage/show-corner-after-hidden-x64.log) [Win32 复测](out/startup-coverage/show-corner-after-hidden-Win32.log)

Qt Linguist 的两次关闭注入基线圆角均为 2。注入对照在还原前后各采样两次，四次圆角读数均为 2，解除接管后客户区与窗口矩形、非客户区渲染和区域状态也与基线一致。x64 的 6 个入口中 5 个可读还原状态匹配，Win32 的 2 个入口中 1 个匹配。IDLE 的基线绝对位置仍会变化，32 位 ISE 的跨启动窗口身份仍未匹配。[x64 实际还原](out/startup-coverage/show-corner-installed-x64/summary.json) [Win32 实际还原](out/startup-coverage/show-corner-installed-Win32/summary.json)

### 2026-11-29 客户区合成像素的开关对照

62a5d1715d3f 的生产回归为 x64 61/61、Win32 59/59，样式载荷和桥接在本轮采样工具改动中保持同一二进制身份。Paint 的三次启用注入观测中，显示至解除遮蔽分别为 312、328 和 329 毫秒。关闭注入三次均未观察到可见窗口保持遮蔽。三个注入实例仍无可用标题位置，暂未通过实际启动或运行性能验收。[生产回归与 Paint 测量](out/startup-coverage/show-corner-evidence-62a5d1715d3f-20261129.json)

使用 PowerShell 7.3+ 运行 [实机对照脚本](verify-installed-client-pixels.ps1)，传入 Release 目录、包含 Name、Path 和 Args 的入口清单、新的证据目录。脚本依次运行关闭注入、开启注入、关闭注入三个自有实例。采集器在同一次 DXGI 帧读回中保留按钮区域和 128×56 物理像素的客户区子区域。客户区需要在读回前后均位于同一窗口、同一 DPI 和同一客户区坐标，排除覆盖该区域的 HWND、窗口裁剪及分层窗口。原始 BGR24 字节和逐帧偏移索引留在隔离采集目录，程序运行包无需启用此采样。

四个 x64 入口的三组最后样本各自得到相同的客户区坐标和 SHA-256。IDLE 的每次启动另外获得连续两个字节一致的末尾样本，通过了这个局部判据。IDLE 的注入组 16 帧识别到预期按钮且未记录采集合并或遮挡，两次关闭注入对照均未识别到按钮，各记录 1 和 2 次合并更新。7-Zip、字符映射表和 Qt Linguist 的关闭注入组各只有一个帧样本达到对应的最终像素值，前一帧内容不同。三个注入组各记录两次遮挡，局部判据均保留未通过。将 IDLE 实际证据的最后一个客户区样本改动一个颜色字节后，判据拒绝该样本。[四个实机入口的核对记录](out/startup-coverage/client-patch-installed-x64-retry/summary.json) [颜色字节反例](out/startup-coverage/client-patch-negative-control.json)

首轮脚本把隔离运行器参数顺序写反，运行器返回 2，未启动目标。保留首轮记录并使用新目录复测，12 次已启动实例均观察到正常退出和输入桌面恢复。局部客户区样本只涵盖采样区域，启动首帧、其余客户区、多窗口时序和还原后的合成像素仍需实机证明。完整启动通过数保持为 0。[首轮脚本失败记录](out/startup-coverage/client-patch-installed-x64/summary.json)


Win32 再测字符映射表和 PowerShell ISE。注入组分别有 3 帧和 6 帧匹配按钮，分别有 2 次和 10 次遮挡，两个入口均未通过局部客户区判据。6 个入口共 18 次已启动实例，全部观察到正常退出和输入桌面恢复，最后输入桌面为 Default。当前卸载登记 69 条、开始菜单标识 189 个，逐项保留未验收状态。旧账本记录了 38 个入口输入，其中 7 次启动失败，归档继续保留。[Win32 实机记录](out/startup-coverage/client-patch-installed-Win32/summary.json) [本轮软件清单](out/startup-coverage/client-patch-installed-inventory.json) [历史逐入口账本](out/startup-coverage/hidden-type-change-installed-endpoint-ledger.json)

客户区归属检查两种架构各通过 18 项。最新完整回归 x64 60/61、Win32 58/59。x64 外部本地 API 启动用例等待超时，清理前两个无边框测试窗口未接管；观察到两次约 2 秒的 WM_ACTIVATE 回调。Win32 隐藏原生窗首显执行了 39,020 次标题命中调用，超过单次扫描上限。失败用例在相同二进制上分别独立复测三次均通过。x64 的附加等待链观测捕获了文本服务互斥锁相关等待，但该轮用例通过，尚未确认首轮失败原因。保留两种架构的完整失败日志，目标保持 active。[本轮汇总与复测](out/startup-coverage/client-patch-evidence-62a5d1715d3f-20261129.json) [当前验收记录](out/startup-coverage/current-acceptance.json)


### 2026-11-29 原生标题在遮蔽期间的首次绘制后检查

4f10eca18042 调整了具备原生标题、且已建立合成遮蔽的首显路径。先完成宿主客户区绘制和该绘制引发的标题布局变化，再执行精确命中检查。检查确认原有标题控件需要保留时，恢复对应标题绘制策略并重绘。本轮保持无安全按钮位置时的保护和原有精确碰撞检查。实测运行包的专用适配配置仍为关闭。

受控反例在首个遮蔽绘制中修改标题，并在独立分支添加一个原有的单像素标题控件。无新增控件时，Win32 修订前先检查 19,510 次，再在绘制后检查一次，共 39,020 次。修订后首次绘制前为 0 次，最终为 19,510 次。新增控件分支最终使用 1,760 次命中调用并保持按钮位置待定，未使用整条标题替换。x64 和 Win32 定向各 199/199，修订前的 3 项反例失败完整保留。[修订前 Win32 反例](out/startup-coverage/first-paint-title-before-Win32.log) [x64 定向](out/startup-coverage/first-paint-title-fixture-x64.log) [Win32 定向](out/startup-coverage/first-paint-title-fixture-Win32.log)

初轮完整回归 x64 61/61，Win32 58/59。Win32 首绘和标题用例通过，跨进程样式用例报告接管、最大化和退出失败。此前其它构建也记录过其中的接管或最大化断言失败，当前失败的原因仍待确认。[x64 完整回归](out/startup-coverage/first-paint-title-full-x64.log) [Win32 初轮完整回归](out/startup-coverage/first-paint-title-full-Win32.log)

Paint 开关交替三轮均正常退出。开启注入时，从可见到解除遮蔽为 375、328、422 毫秒，窗口仍未找到安全标题位置。关闭注入的三轮均未观察到可见后持续遮蔽。该样本以窗口属性轮询测量，实际性能和合成首帧继续未验收。[窗口状态与 CPU 原始记录](out/startup-coverage/first-paint-title-paint-comparison.json)

实机直启共 43 个入口，其中 x64 22/37、Win32 3/6 通过窗口元数据，29 个实例观察到正常退出。MMC 的三个入口返回错误 740。Paint、Notepad、Chrome、Edge 和 VS Code 缺少就绪渲染器，Visual Studio 观察到显示前接管但没有按钮且未正常退出，PowerPoint 的启动画面仍未覆盖。卸载登记 69 条、开始菜单标识 189 个、快捷方式 168 个。快捷方式仍需要验证默认激活。[x64 逐入口结果](out/startup-coverage/first-paint-title-installed-x64/summary.json) [Win32 逐入口结果](out/startup-coverage/first-paint-title-installed-Win32/summary.json)

实机还原的可读字段匹配 6/8，IDLE 和 x86 PowerShell ISE 未匹配。六个入口的开关像素对照中，x86 PowerShell ISE 通过稳定的 128×56 客户区局部像素对照，启用组有 8 帧识别到按钮，同时记录 10 次遮挡。字符映射表与 Qt Linguist 的关闭注入末尾样本有差异，Paint 缺少按钮，IDLE 启用组未取得同一窗口连续两帧的末尾客户区归属。整个启动的连续合成像素和还原后的像素仍未验收。[x64 局部像素](out/startup-coverage/first-paint-title-client-x64/summary.json) [Win32 局部像素](out/startup-coverage/first-paint-title-client-Win32/summary.json) [还原 x64](out/startup-coverage/first-paint-title-restoration-x64/summary.json) [还原 Win32](out/startup-coverage/first-paint-title-restoration-Win32/summary.json)

Win32 的跨进程样式定向复测两次均通过。完整复测为 57/59，跨进程用例通过，两个外部启动 API 用例未通过。两个失败用例均收到外部初始化确认，随后部分窗口在首次显示时尚无接管；当前未确认消息阻塞原因。桌面已恢复到 Default，取证探针已退出。保留两次完整回归及逐入口账本。4f10eca18042 暂未通过本轮完整回归，候选交付包未更新。[Win32 完整复测](out/startup-coverage/first-paint-title-Win32-full-recheck.log) [逐入口账本](out/startup-coverage/first-paint-title-installed-endpoint-ledger.json) [构建和验收证据](out/startup-coverage/first-paint-title-evidence-4f10eca18042-20261129.json)

### 2026-11-29 客户区自绘标题左缘提前排除

d6503a292526 对没有标题子 HWND 的客户区自绘标题，先完成左缘一列的命中检查。左缘存在原交互区时，直接保留原布局并报告按钮待处理。原生标题和可平移子控件走原有路径。发现可用位置后仍逐像素复查，覆盖发现过程中由宿主回调改变布局的情况。

两种架构的 199 项标题测试全部通过。左缘最下部的一像素控件反例由 365 次宿主命中查询降至 53 次，同时验证未查询更右的列。x64 完整回归 61/61（123.57 秒），Win32 59/59（125.30 秒），各轮退出后恢复输入桌面。两种构建的专用适配注册表均为空。[构建、完整回归和探测次数](out/startup-coverage/early-edge-core-evidence-d6503a292526-20261129.json)

在同一隔离输入桌面交替运行 Paint 的旧载荷、新载荷和不注入基线，每种 4 次。两种载荷的各次模块身份均核验，12 个实例均正常退出。可见后保持遮蔽的区间从旧载荷的 407、328、360、421 毫秒缩短到 282、266、219、344 毫秒。四轮无注入基线均未观察到该区间。新版仍没有安全标题槽，末次 CPU 样本也未显示改善。此证据为窗口属性轮询，完整合成首帧和运行性能仍未验收。[原始窗口属性、CPU 及日志索引](out/startup-coverage/early-edge-paint-comparison.json)

取证脚本增加可选的还原后像素对照。采样窗口需为本次作业唯一未遮蔽的可见窗口，接管属性已清除。每帧在读回前后核对窗口身份、DPI、裁剪和覆盖关系，记录还原完成后的显示时钟和 200×160 BGR24 局部像素，其中包含已确认归属的 128×56 客户区子区域。两次无注入与一次注入各要求时间递增、同一窗口的末尾两帧完全一致，并与无注入基线核对像素、窗口和客户区位置。判据通过一个一致样本，拒绝单字节差异、还原前时间戳、偏移错误及窗口句柄变化四个反例。证据仅覆盖左上角局部区域。[采样脚本](verify-installed-client-pixels.ps1) [判据反例](out/startup-coverage/restored-crop-verdict-selftest.json)

本修订的直启矩阵扩展为 49 个入口，24 个通过窗口元数据，32 个观察到正常退出。12 个返回启动错误，4 个未观察到合格窗口，9 个观察到合格窗口但元数据检查失败。新加入的 Windows Performance Recorder 和 Windows App Certification Kit 返回 740。四个控制台入口在此轮未观察到合格窗口。PowerPoint 仍有未覆盖的启动窗口。[逐入口及默认激活状态](out/startup-coverage/early-edge-installed-endpoint-ledger.json)

本轮 6 个启动局部像素对照中，x64 IDLE 和 x86 字符映射表匹配 128×56 客户区样本。独立的 x86 还原实测中，PowerShell ISE 两次无注入基线各保留 2 帧，注入后还原保留 8 帧，三次末尾 200×160 局部样本字节完全一致。字符映射表注入后还原录得 3 帧，两次无注入基线均无还原后自然更新，保留未验证。两组六个实例均正常退出。所有完整启动通过数仍为 0，持续合成首帧、其他客户区像素、还原全窗和默认入口均待验收，候选交付包未更新。[本轮综合证据](out/startup-coverage/early-edge-evidence-d6503a292526-20261129.json) [Win32 还原像素](out/startup-coverage/restored-crop-live-Win32/summary.json)

控制台复测在探针中显式请求独立控制台。两种架构的命令提示符均退出但未出现可归属于作业的合格窗口，两个 PowerShell 控制台也未观察到合格窗口，关闭期限内仍运行，由隔离作业清理。四个入口保持未验证。本次只更新取证工具，核验两种架构的样式、桥接及控制器二进制与上述完整回归相同。新探针的低完整性启动用例两种架构均通过。输入桌面已恢复至 Default，无遗留取证进程。[x64 控制台](out/startup-coverage/new-console-installed-x64/summary.json) [Win32 控制台](out/startup-coverage/new-console-installed-Win32/summary.json) [x64 探针回归](out/startup-coverage/restored-probe-regression-x64.log) [Win32 探针回归](out/startup-coverage/restored-probe-regression-Win32.log)

### 2026-11-29 静态窗口还原后的合成像素

还原后自然帧不足时，探针只在隔离桌面的自有背景上刷新一块 8×8 像素区域。刷新位置须在目标窗口外且没有被其他窗口挡住。采集仍要求 GPU 呈现时间晚于还原命令，并在读回前后核对目标身份、DPI 和区域归属。启动阶段不触发背景刷新，原像素判据不变。

24 次隔离实机启动覆盖 8 个入口。x64 的 7-Zip、字符映射表、Qt Linguist，以及 Win32 的字符映射表通过 200×160 左上角还原像素对照。两个架构的字符映射表基线各保留分属两次背景刷新的两帧，注入后还原帧来自自然更新。Win32 字符映射表在上轮两次无注入基线均无还原后帧。两种架构的取证探针低完整性启动回归均通过。[构建身份和实机汇总](out/startup-coverage/restored-backdrop-evidence-d6503a292526-20261129.json) [x64 裁片和失败](out/startup-coverage/restored-backdrop-live-x64/summary.json) [Win32 裁片和失败](out/startup-coverage/restored-backdrop-live-Win32/summary.json)

x86 PowerShell ISE 的本轮无注入组 A 与注入组末尾样本均有 4 个像素变化，集中于裁片内同一 2×2 区域。注入组最早两帧另有 25×25 区域与对照存在色差，后续帧有多个样本与基线逐字节一致。变化原因仍未确认，保留本轮失败和上轮局部匹配。[逐帧差异范围](out/startup-coverage/restored-backdrop-ise-pixel-difference.json) [上一轮对照](out/startup-coverage/restored-crop-live-Win32/summary.json)

IDLE 三组启动的还原裁片和窗口相对客户区坐标一致，首次启动的窗口位置在独立实例之间不同，本轮仍未通过还原判据。Notepad 和 Paint 的还原裁片也与基线相同，但注入组没有可区别的按钮像素，两者均未通过对照。[x64 像素与窗口坐标](out/startup-coverage/restored-backdrop-live-x64/summary.json)

### 2026-11-29 自绘标题找到足够前缀后停止稀疏发现

686a512d2c6d 针对没有标题子 HWND 的客户区自绘标题。连续拖动区已覆盖首个可用按钮位置和两侧边距时，停止向后查询，并执行原有精确的左侧前缀检查。原生整标题替换和需要移动子 HWND 的路径保留各自的发现逻辑。

2400 像素宽的受控窗口在旧版能找到标题槽，但仍探测到距左缘 2394 像素处。新版探测范围止于 126 像素，宿主命中查询由 7731 次降为 6597 次。两种架构各通过 201 项定向断言，修订前单项性能反例失败原始日志保留。[修订前反例](out/startup-coverage/free-run-before-x64.log) [x64 定向](out/startup-coverage/free-run-fixture-x64.log) [Win32 定向](out/startup-coverage/free-run-fixture-Win32.log)

首次完整回归 x64 61/61，Win32 57/59。Win32 镜像标题异步显示和异步定位两项分别记录 5 次和 8 次 DXGI 合并更新。已取得的帧通过按钮、客户区与原有标题控件颜色检查；两项完整合成时序仍按失败记录。[x64 回归](out/startup-coverage/free-run-regression-x64.log) [Win32 回归及失败](out/startup-coverage/free-run-regression-Win32.log)

Word 四组交替运行共 12 次，8 次注入的样式载荷身份均核验。旧版首次可见轮询为 756、653、460、428 毫秒，新版为 496、477、421、446 毫秒。前三组时间缩短，第四组增加，末次 CPU 样本三组增加、一组下降。一次无注入基线未观察到正常退出。轮询数据不用于证明合成首帧或通过运行性能验收。[Word 配对原始数据](out/startup-coverage/free-run-word-comparison.json)

### 2026-11-29 Office 启动裁片的可见坐标

686a512d2c6d 的首轮 Office 实测中，Word、Excel 和 PowerPoint 均未通过启动客户区或还原裁片对照。Word 的注入组有 13 帧识别到按钮，同时保留 4 帧未识别及 7 次遮挡。Excel 的注入组与 PowerPoint 三组均在遇到外框为 `[-11,-11,3851,2111]` 的最大化窗口时中止捕获，最后一帧记录为不可用。[Office 实机原始报告](out/startup-coverage/free-run-office-pixels-x64/summary.json)

新版探针按复制输出与窗口边界的可见交集选取完整裁片，并在逐帧账本记录其物理起点。按钮中心按实际裁片起点换算，客户区保持窗口相对坐标。窗口或输出无法容纳完整裁片时，保留失败帧并继续观察其他阶段。该路径不改变产品载荷，也不改变合并更新、遮挡和启动完整性的验收门槛。Win32 镜像用例新增合并事件的采样前后时间记录，诊断数据在采样结束后输出。

同一产品载荷复跑 49 个直启入口，22 个通过所观察窗口的元数据检查，12 个返回启动错误，6 个未见合格窗，9 个有合格窗但元数据失败，29 个实例观察到正常退出。Qt Designer 的本轮诊断应答不完整，Qt Creator 和 Git GUI 在本轮观察窗口内没有合格窗。PowerPoint 的元数据通过只涉及仍存活的启动画面，未观察到主窗口，整应用仍未验证。[本轮逐入口账本](out/startup-coverage/free-run-installed-endpoint-ledger.json) [PowerPoint 原始窗口事件](out/startup-coverage/free-run-installed-x64/application-13.log)

Win32 的两个镜像标题异步用例在同一载荷上定向重测两轮均通过，原先两项合并更新失败保留。[第一轮](out/startup-coverage/free-run-Win32-mirror-targeted-1.log) [第二轮](out/startup-coverage/free-run-Win32-mirror-targeted-2.log)

修正裁片坐标后，x64 的按钮空间判据、背景空间判据和低完整性启动用例共 3/3 通过。Excel 注入组的最大化主窗保留 3 帧，PowerPoint 注入组保留 7 帧，均识别到三枚按钮并同时保留客户区字节。PowerPoint 两次基线也保留了最大化主窗帧。新运行的 9 个组未再出现复制不可用，仍有遮挡、合并更新及部分实例未正常退出。Office 三个入口的启动客户区和还原对照通过数仍为 0。[修正后逐帧证据](out/startup-coverage/geometry-ledger-evidence-686a512d2c6d-20261129.json) [原始报告](out/startup-coverage/geometry-ledger-office-x64/summary.json)

Win32 完整复测为 59/59，x64 首次完整回归为 61/61。新增采集时序记录的 Win32 镜像用例又完成四轮定向诊断，8 次运行均无合并更新，未复现原失败。首次完整回归的两项失败继续保留，采集合并的原因未确认。样式载荷和桥接哈希与实机账本一致。全启动、全窗画面还原及总体验收仍未达标。[Win32 完整复测](out/startup-coverage/free-run-Win32-full-recheck.log) [时序诊断轮次](out/startup-coverage/free-run-coalescing-diagnostic-exits.json)

Win32 的新裁片探针通过同样的 3 项定向回归。实机重复验证中，字符映射表再次通过局部还原对照，PowerShell ISE 仍未通过，保留各次差异。对上一轮元数据波动的 Qt Designer、Qt Creator、Git GUI、PowerPoint 开始两轮 10 秒隔离直启对照，结果单独归档。[Win32 定向](out/startup-coverage/geometry-ledger-regression-Win32.log) [Win32 实机取证](out/startup-coverage/geometry-ledger-restoration-Win32/summary.json)

### 2026-11-29 在采样时保留短暂标题层的几何

延长到 10 秒的两轮直启中，Qt Designer 均通过所观察窗口的元数据检查，两次均未观察到正常退出。Qt Creator 一次通过，另一次已在显示前接管，但窗口持续处于遮蔽状态，诊断消息超时。PowerPoint 两次均观察到主窗口与启动画面，主窗口渲染器就绪，启动画面的临时句柄已销毁。Git GUI 两轮都未观察到合格窗口。保留原有 5.5 秒观察和这两轮结果。[第一轮](out/startup-coverage/free-run-long-start-x64-1/summary.json) [第二轮](out/startup-coverage/free-run-long-start-x64-2/summary.json)

实机取证在读回前后检查当前窗口与标题层的句柄、同线程同进程关联、可见性、遮蔽及物理边界。只有检查一致，才按当时的标题层坐标对合成字节做原有三枚圆形按钮判据。取证不向目标线程同步请求这类几何，窗口退出后仍可根据已保留的帧核对。没有可靠标题层快照的窗口保持原有诊断路径。探针另增可选线程等待链读取，只在已接管窗口的诊断消息失败后触发。

实机合成对照中，Word 的两个根窗口共 14 帧、PowerPoint 的两个根窗口共 13 帧通过采样时标题层几何与三枚按钮的像素检查。两次无注入对照均未记录这种匹配。PowerPoint 较早的 600×372 窗口有 6 帧，后续最大化窗口有 7 帧。Excel 的 4 帧仍由采样结束后的原路径识别。Office 三个入口的完整启动和还原对照通过数均为 0，Word 和 PowerPoint 分别保留 10 次及 1 次遮挡，Excel 保留合并更新和未正常退出。两种架构的按钮空间判据及低完整性启动用例均通过。[逐窗口帧数和原始账本索引](out/startup-coverage/live-surface-evidence-686a512d2c6d-20261129.json)

Qt Creator 启用等待链诊断后复跑四次，接管后的查询均正常应答，四次均正常退出，因此未捕获先前超时的等待链，原因仍未确认。[四次复跑](out/startup-coverage/profile-waits-exits.json)

受控等待窗口复现诊断超时，探针成功记录目标 GUI 线程的等待链，窗口在测试等待结束后正常退出。超时组在还原检查时仍保有接管，尚未证明一次还原命令可在目标恢复响应后自动完成，记录保留为失败。[受控超时窗口](out/startup-coverage/profile-waits-fixture-live.log)

同一受控窗口延后到恢复响应后再执行还原，诊断应答正常，唯一接管窗口清除了接管属性，并正常退出。两种架构的区域归属、低完整性启动定向用例均通过。延迟对照说明了测试中等待与还原检查的时序，还原命令在阻塞期间发出时的可靠恢复仍待验证。[可响应对照](out/startup-coverage/profile-waits-fixture-responsive.log) [x64 定向](out/startup-coverage/profile-waits-regression-x64.log) [Win32 定向](out/startup-coverage/profile-waits-regression-Win32.log)

### 2026-11-29 界面线程恢复响应后完成还原

通用接管发布非零的接管标识。还原请求先走同步消息，超时或窗口仍在处理几何提交时，向同一个 HWND 排队带原标识的还原消息。目标可以恢复响应后自行还原，控制器在还原尚未确认时返回待处理。重新接管会取得新的标识，旧的同步和排队消息均不能移除新接管。正常空闲时不会为排队还原启动定时器。

跨进程回归让目标 GUI 线程阻塞 4.5 秒。x64 的还原调用在 2,016 毫秒返回待处理，Win32 在 2,015 毫秒返回。原命令随后在控制器仍运行时清除了接管，恢复了窗口边界、客户区、样式、区域和 DWM 渲染状态。两个架构的还原和跨进程样式定向回归各 2/2，受控超时旧版反例继续保留。[x64 定向](out/startup-coverage/deferred-restore-targeted-x64.log) [Win32 定向](out/startup-coverage/deferred-restore-targeted-Win32.log) [旧版反例](out/startup-coverage/profile-waits-fixture-live.log)

通用修订 e2e2e4be6df4 的 x64 完整回归为 62/62，Win32 为 59/60，两个回归均恢复输入桌面。Win32 的外部本地启动合成用例记录了两次合并更新和一帧已显示蓝色客户区、无标题按钮的画面。两个架构的排队还原用例在完整回归中均通过。当前完整启动通过数保持 0，候选交付包未更新。[构建身份](out/startup-coverage/deferred-restore-build-identity.json) [x64 完整回归](out/startup-coverage/deferred-restore-full-x64.log) [Win32 完整回归](out/startup-coverage/deferred-restore-full-Win32.log) [无按钮原始位图](out/startup-coverage/deferred-restore-Win32-missing-caption.bmp)

在 e2e2e4be6df4 的 8 个实机入口对照中，x64 5/6、Win32 1/2 匹配已观测的还原状态。x64 IDLE 的三次启动位置不同，x86 PowerShell ISE 的跨启动窗口类标识各不相同，两者保留未匹配。24 次合成取证均正常退出且恢复输入桌面。5 个入口的注入按钮像素与两次对照有区别，IDLE 通过 128×56 局部客户区对照。还原后 200×160 裁片匹配 4 个入口，对应 x64 7-Zip、字符映射表、Qt Linguist，以及 x86 字符映射表。未覆盖的区域与启动时段仍待验证。[双架构还原与像素对照](out/startup-coverage/deferred-restore-evidence-e2e2e4be6df4-20261129.json)

旧版 Win32 组合窗口缺标题帧在裁片中有 31,253 个已知客户区色值的像素，三种按钮色值各为 0。相同二进制之后三次定向重测均通过，各捕获 1 个匹配帧。首轮失败继续保留。[颜色计数](out/startup-coverage/deferred-restore-Win32-missing-caption-colors.json) [定向复测](out/startup-coverage/deferred-restore-Win32-recheck-exits.json)

### 2026-11-29 主窗口与标题层共同解除遮蔽

隔离诊断确认，新建标题层可在显示前继承主窗口的遮蔽。此环境下，两者在诊断中均报告遮蔽值 1。仅解除主窗口遮蔽后，两者均变为 0。主动给标题层设置独立遮蔽时，主窗口仍遮蔽期间提前解除标题层返回 0x80070057，保留此分支的失败记录。[仅由主窗口遮蔽](out/startup-coverage/deferred-restore-owned-cloak-before-show.log) [单独解除标题层的反例](out/startup-coverage/deferred-restore-owned-cloak-active-trace.log)

通用标题层提交像素时核对所有者关系和 DWM 遮蔽。确认由所有者遮蔽后，由主窗口的解除动作一起显示标题层。无法确认时继续使用独立遮蔽。新增生命周期断言检查独立遮蔽的已有路径，以及只解除主窗口遮蔽后标题层的状态。

修订 1a7f039ebd3a 的两种 Release 构建成功，标题层与主窗口同时成为可呈现状态的断言均通过。定向回归 Win32 为 6/6，x64 为 5/6。x64 合成夹具的首次可见匹配帧出现在 141.111 毫秒，观察到一次 9.827 毫秒处的合并更新，样本未见缺失标题或空客户区。仍按连续性判据记为失败。[Win32 定向](out/startup-coverage/shared-owner-cloak-targeted-Win32.log) [x64 定向](out/startup-coverage/shared-owner-cloak-targeted-x64.log)

首次完整回归 Win32 为 60/60，x64 为 56/62，两次均恢复输入桌面。x64 五项因合并更新失败，已捕获的这些样本仍有合格标题和客户区。原生标题用例另重现一项重复扫描，首绘前为 0，首绘后总计 39,020 次命中检查。两个架构的延迟还原回归继续通过。捕获未覆盖的更新和重复扫描都保留为失败。[Win32 完整回归](out/startup-coverage/shared-owner-cloak-full-Win32.log) [x64 完整回归](out/startup-coverage/shared-owner-cloak-full-x64.log)

x64 Office 实机对照中，注入组捕获的合成按钮匹配帧为 Word 15 帧、Excel 10 帧、PowerPoint 13 帧。两次关闭注入的对照都没有匹配帧。Excel 有 13 帧未分类，集中在同一窗口句柄，且记录 15 次多窗事件。Word 有 1 次合并更新和 8 次遮挡，PowerPoint 有 1 次遮挡且注入实例未正常退出。9 次启动均恢复输入桌面。三个入口的局部客户区与还原像素对照均未通过，完整启动通过数仍为 0。[Office 实机与原始证据索引](out/startup-coverage/shared-owner-cloak-office-x64/summary.json)

两种架构的 7 项定向复测全部通过。x64 完整复测为 62/62，Win32 首轮完整回归为 60/60。复测与初次失败基于同一生产二进制，初次 x64 的六项失败继续保留。当前账本将 1a7f039ebd3a 记录为具有两种架构完整通过记录的实现修订，目标保持进行中。输入桌面为 Default。[完整复测及构建核验](out/startup-coverage/shared-owner-cloak-recheck-evidence-1a7f039ebd3a-20261129.json) [初次失败与实机证据](out/startup-coverage/shared-owner-cloak-evidence-1a7f039ebd3a-20261129.json) [验收账本](out/startup-coverage/current-acceptance.json)

合成测试探针新增 DXGI 合并更新区域和时延诊断。在原固定裁片上读取 dirty/move rectangles，并分别记录取帧和 GPU 映射耗时。两个架构各三轮，每轮两项，12 项全部通过。六轮均未重现合并更新，区域诊断仍缺实际正例。本轮探针更新后的样式和桥接载荷哈希均与完整回归对应；继续保留原合并更新失败。[探针证据与构建哈希](out/startup-coverage/shared-owner-cloak-followup-diagnostics-1a7f039ebd3a-20261129.json) [DXGI 更新区域接口](https://learn.microsoft.com/en-us/windows/win32/direct3ddxgi/desktop-dup-api)

Excel 的原始裁片可见圆形按钮压在标题内容上，继续记录为失败。独立只读 UIA 诊断分别在 Excel 两个窗口观察到 1 和 5 个标题区域元素，在 Paint 观察到 11 个元素，这些元素均未报告可移动。Paint 仍无可用标题槽。这里的 UIA 结果来自另一次隔离启动，可用于定位窗口能力，尚未完成与原始合成帧的同窗同时刻核对。[Excel 裁片一](out/startup-coverage/shared-owner-cloak-office-x64/application-02-styled/owned-actual-caption-0.bmp) [Excel 裁片二](out/startup-coverage/shared-owner-cloak-office-x64/application-02-styled/owned-actual-caption-7.bmp) [两项能力诊断](out/startup-coverage/shared-owner-cloak-title-capability-exits.json)

标题能力探针进一步在遍历前后复核窗口边界和三枚按钮的物理中心。最终版 x64、Win32 构建成功。x64 实机诊断中，Excel 一个窗口的标题栏边界包住三枚按钮中心，另一个窗口的已枚举元素未命中中心。7-Zip 的标题栏和系统菜单边界也报告中心重合，说明 UIA 边界重合还需和真实合成像素一起核对。Paint 尚无按钮中心，Excel 本轮未正常退出。Win32 PowerShell ISE 此次诊断在外部启动入口门控失败，未取得新能力数据。所有结果继续保留。[x64 逐窗口结果](out/startup-coverage/title-center-final-evidence-1a7f039ebd3a-20261129.json) [Win32 失败](out/startup-coverage/title-center-final-powershell-ise-x86.log)

### 2026-11-29 可见窗调色读取与标题底图

可见原生窗接管读取调色板时，直接遍历已刷新 32 位 DIB 的 BGRX 像素。每个裁片执行 25 轮直方图对照，五个实机裁片均逐项相等。统计阶段的中位耗时由 123.742–135.363 毫秒降至 0.259–0.630 毫秒，计时不含窗口读回和接管。样式修订 68040d6aa4a1 的首次完整回归 x64 62/62、Win32 60/60，两个输入桌面均恢复。[直方图与计时](out/startup-coverage/direct-dib-benchmark-x64.log) [回归和构建身份](out/startup-coverage/direct-dib-implementation-evidence-68040d6aa4a1-20261129.json)

对可见的自有实机窗口用 PrintWindow 保存局部位图。Word 和 Paint 的原始标题可见，Excel 模态原生窗的打印位图仍包含同窗绘制的注入按钮。在实机上尝试跨进程设置控制遮蔽，五个候选全部被拒绝，保留失败记录。另用同进程夹具在首显遮蔽和解除遮蔽后取样，普通 GDI 与 DirectComposition 两类型的四组位图均完整包含 19,200 个目标色像素。[实际打印采样](out/startup-coverage/original-title-raster-x64-exits.json) [跨进程失败](out/startup-coverage/original-title-raster-paired-x64-exits.json) [同进程夹具](out/startup-coverage/title-source-cloak-fixture-active.log)

Paint 的可见窗口在左侧工具栏后找到候选区域 (313, 13, 427, 42)。外部探针逐点收到 3,306 次 HTCAPTION，整段探针耗时 483 毫秒，探针对比仍待用生产同线程路径验证。Word 的有限裁片未发现候选区，Excel 本轮只观察到模态窗口。完整启动验收通过数保持 0。[实机候选检查](out/startup-coverage/visible-raster-slot-x64-exits.json)

### 2026-11-29 标题底图候选回退与 SDK 实机入口

底图标题槽候选 04cad7ac0123 未让 Paint 取得可用按钮位置，x64 和 Win32 定向测试均失败。后续候选 409435fb1881 的原始标题夹具在两个架构均为 205/206。带标题图案的窗口收到 34 次命中测试和 3 次绘制，WM_PRINT／WM_PRINTCLIENT 计数为 0，未发布备用标题位置。两版结果和后续候选源码均保留。[首版实机结果](out/startup-coverage/raster-slot-live-x64-exits.json) [x64 夹具反例](out/startup-coverage/raster-slot-final-pass-targeted-x64.log) [Win32 夹具反例](out/startup-coverage/raster-slot-final-pass-targeted-Win32.log) [候选源码](out/startup-coverage/raster-slot-rejected-409435fb1881/chrome.cpp)

首次回退漏恢复标题控件跟踪成员，导致两种架构编译失败。补回成员后，Release 构建成功。重建源码的字节摘要与 68040d6aa4a1 的冻结记录有差异，以新修订 923783732be1 为准。x64 完整回归 62/62（128.72 秒），Win32 60/60（133.26 秒），均恢复输入桌面。两个适配注册表为空。[两次编译失败、构建核验及完整回归](out/startup-coverage/raster-slot-rollback-evidence-923783732be1-20261129.json)

实机新增 Windows SDK 八个直启输入。GraphEdit 和 DirectX Caps Viewer 的 x64、x86 版本均通过窗口元数据且正常退出。两个 Package Editor 实例正常退出，观察期间无合格窗口。两个 OLE/COM Object Viewer 实例均有已在显示前接管的对话框，观察期间渲染器未就绪，也未确认正常退出。新旧修订累计记录 57 个直启输入，新增四个通过窗口元数据和六个正常退出；新增默认激活和完整启动验收均为 0。[八个逐入口结果](out/startup-coverage/rollback-sdk-evidence-923783732be1-20261129.json) [当前验收账本](out/startup-coverage/current-acceptance.json)

### 2026-11-29 高 DPI 窗口的按钮合成取证

GraphEdit 旧版探针在合成帧里保留了三枚实际按钮，但使用窗口报告的 96 DPI 推算直径，导致已绘制帧被判为无样式。探针沿用目标报告的物理中心，以窗口的逻辑与物理坐标变换计算直径。DWM 缩放后，边缘发生插值，判据核对三个圆的内部精确色值和外侧角落。两种架构的形状夹具各 51/51，覆盖混合边缘、矩形、按钮缺失及裁切反例。原有等比例像素判据继续用于无需缩放的窗口。[旧版 GraphEdit 原始帧](out/startup-coverage/whole-background-revised-x64/application-01-styled/owned-actual-caption-2.bmp) [Win32 坐标变换](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-logicaltophysicalpointforpermonitordpi)

首窗出现前，若窗口列表报告背景被遮挡，探针比较同一合成帧的完整输出。实际像素未变时才归为纯背景。改变像素的重叠表面仍计入失败，并保留逐帧记录。全输出比较仅输出判定，原始像素只保留能够归属的裁片。受控全透明与不透明对照各架构 22/22，四项定向回归各架构均通过。实机的输入指示表面有可见像素，继续记为遮挡或未归属。[x64 定向与反例](out/startup-coverage/whole-background-overlay-targeted-x64.log) [Win32 定向与反例](out/startup-coverage/whole-background-overlay-targeted-Win32.log)

GraphEdit x64、x86 实机分别取得 4 和 3 帧按钮证据，两轮无注入对照均无匹配。两边报告 96 DPI，已验证按钮实际直径均为 18 个物理像素。DirectX Caps Viewer 两种架构各取得 3 帧按钮证据和 1 帧未归属画面，Qt Linguist 取得 5 帧按钮证据和 2 帧未归属画面。五个入口均未通过客户区或还原裁片判据。GraphEdit x64 的两次无注入裁片相同，与注入对照之间分别有 4,017 个客户区像素和 8,900 个还原裁片像素不同，差异来源仍待定位。完整启动验收通过数为 0，候选交付包未更新。[实机逐项与阴性记录](out/startup-coverage/physical-caption-evidence-923783732be1-20261129.json) [原始 BGR 差异统计](out/startup-coverage/physical-caption-observed-crop-differences.json)

### 2026-11-29 隐藏所有者的模态遮蔽与实际开销

OLE/COM Object Viewer 的两种架构各有一个已经完成帧准备并绘制的对话框，读回 DWM 遮蔽值仍为 1。两个架构的通用 HWND 夹具重现此现象。仅接管对话框时，首次呈现后遮蔽值为 0。同时接管尚未显示的所有者后，对话框在自身完成呈现后仍为 1，清除隐藏所有者的遮蔽才变为 0。强制给对话框再设一次遮蔽虽返回成功，所有者释放时仍一起解除，两种架构均保留此反例。需要能保护多个各自处于启动阶段的所有者链窗口的方案。[双架构夹具和实机日志](out/startup-coverage/owned-dialog-cloak-evidence-923783732be1-20261129.json) [DWM 遮蔽状态](https://learn.microsoft.com/windows/win32/api/dwmapi/ne-dwmapi-dwmwindowattribute)

GraphEdit x64 连续三组交替开关对照均正常退出。可见到解除遮蔽的轮询间隔，关闭注入为 0，开启注入为 125／110／109 毫秒。约 4.5 秒时自有进程累计 CPU，关闭注入为 125–171.875 毫秒，开启注入为 203.125–328.125 毫秒。计时来自窗口状态和进程采样，合成首帧及稳态性能仍待验证。[六次启动原始时序](out/startup-coverage/physical-caption-graphedt-comparison.json)

可读还原状态另做了五个入口的重复对照，DirectX Caps Viewer 两种架构和 Qt Linguist 匹配 3/5。GraphEdit 两种架构的跨启动窗口类标识未匹配，保留未验证。五个入口的客户区和还原像素对照结果仍按前一节记录。[x64 可读状态](out/startup-coverage/physical-caption-restoration-state-x64/summary.json) [Win32 可读状态](out/startup-coverage/physical-caption-restoration-state-Win32/summary.json)

### 2026-11-29 所有者遮蔽反例与首次重绘

在独立桌面用实色窗口验证转移遮蔽方案。两种架构中，释放隐藏所有者后，模态对话框可以显示。所有者随后走普通显示路径并重新遮蔽时，对话框像素消失，解除时重新出现。使用 `SWP_NOSENDCHANGING` 时，所有者首次可见绘制前没有收到候选方案所依赖的通知，未准备好的所有者像素已经出现。生产实现保留原有遮蔽管理。两种架构的失败夹具、成功重现反例的原始桌面像素日志和试验源码均保留。[x64 实测](out/startup-coverage/owned-dialog-transfer-control/boundary-live-x64.log) [Win32 实测](out/startup-coverage/owned-dialog-transfer-control/boundary-live-Win32.log) [反例源码](out/startup-coverage/owned-dialog-cloak-fixture/transfer-boundary.cpp) [失败夹具](out/startup-coverage/owned-dialog-transfer-control/hidden-preparation-known-failing.cpp)

修订 923783732be1 新增八个本机直启输入。GDIBench 通过窗口元数据检查并正常退出。Everything 与 MultiPoint Dashboard 各有一扇合格窗口，观察期内渲染器未就绪，仅后者正常退出。IIS Manager、System Configuration、Task Manager、Advanced System Properties 和 MultiPoint Manager 均返回启动错误 740。跨修订累计 65 个直启输入，本轮新增默认激活和完整启动验收均为 0。[入口清单](out/startup-coverage/owned-dialog-transfer-control/additional-inputs.json) [x64 实测](out/startup-coverage/owned-dialog-transfer-control/installed-x64/summary.json) [Win32 实测](out/startup-coverage/owned-dialog-transfer-control/installed-Win32/summary.json)

重新比对 GraphEdit 原始裁片，两种架构各自的两轮未注入基线完全一致。客户区和还原裁片分别存在 4,017 和 8,900 个差异像素，在各轴 ±12 物理像素的范围内，零位移得到最小差异。DirectX Caps Viewer 的差异在移动后仍然存在。Qt Linguist 的尾部样本相同，完整试验判定保持原记录。[逐裁片差异](out/startup-coverage/owned-dialog-transfer-control/crop-difference-diagnostics.json)

对已成功遮蔽、仍在等待首次呈现且尚未准备窗口框架的窗口，首次显示通知跳过同步重绘，由已排队的首次呈现消息在遮蔽下完成框架准备和重绘。两个原生标题测试场景的框架准备前重绘数从 1 降为 0，命中探测总数仍为 19,510 和 1,760。[x64 修复前](out/startup-coverage/deferred-client-redraw/control-x64.log) [Win32 修复前](out/startup-coverage/deferred-client-redraw/control-Win32.log) [双架构构建](out/startup-coverage/deferred-client-redraw/build-exits.json)


修订 adf064f70325 的双架构原生标题夹具均通过 203/203。完整回归 x64 62/62（129.87 秒），Win32 60/60（133.22 秒），均恢复输入桌面。适配注册表为空。[双架构回归、构建身份和验收账本](out/startup-coverage/deferred-client-redraw-evidence-adf064f70325-20261129.json)

在相同电脑上交替运行未注入、修复前重建和修复后三个版本，每个入口三轮。由可见到解除遮蔽的轮询间隔，GraphEdit 从 110／110／109 毫秒降至 94／109／94 毫秒，Paint 从 266／234／266 毫秒降至 219／171／234 毫秒。未注入组的该间隔为 0。轮询间隔设为 10 毫秒，GraphEdit 第二轮的 1 毫秒差异小于它。修复前用保留的源码另行重建，文件哈希与历史二进制不同，运行时模块身份均经探针核对。Paint 的修复前后试验均未取得可用渲染器。进程 CPU 样本有波动，合成首帧时间与运行性能仍待验收。控制构建最初漏复制版本哈希所需的研究源码，补齐后构建成功，失败记录仍保留。[18 次原始时序](out/startup-coverage/deferred-client-redraw/comparison-results.jsonl) [首次控制构建日志](out/startup-coverage/deferred-client-redraw/comparison-configure.log)

实机合成对照四个入口，十二次均正常退出并恢复桌面。带注入的 GraphEdit x64、GraphEdit x86 和 GDIBench 分别取得 4、4 和 21 帧按钮证据，Paint 为 0。四个入口的客户区及还原裁片判据均未通过。GDIBench 的三组末次客户区裁片均为 7,168 个纯白像素，无法证明内容。两个还原基线一致，注入后还原裁片有 300 个差异像素，集中于原生客户区左上边缘。完整启动验收仍为 0。[x64 合成对照](out/startup-coverage/deferred-client-redraw/pixels-x64/summary.json) [Win32 合成对照](out/startup-coverage/deferred-client-redraw/pixels-Win32/summary.json) [GDIBench 差异](out/startup-coverage/deferred-client-redraw/gdibench-crop-diagnostics.json)

独立夹具试验用空窗口区域保护尚未准备好的所有者。双架构实测均保持模态窗像素，在无应用区域写入的场景也能阻止所有者首帧暴露，但保护期间没有收到非空客户区绘制。应用在首次显示回调写入窗口区域时，所有者像素在保护释放前已经出现，普通和 `SWP_NOSENDCHANGING` 两种显示路径均复现。空区域方案未进入生产实现。[双架构结果](out/startup-coverage/owned-dialog-empty-region/live-exits.json) [x64 实测](out/startup-coverage/owned-dialog-empty-region/live-x64.log) [Win32 实测](out/startup-coverage/owned-dialog-empty-region/live-Win32.log)


还原重绘补用 `RDW_ERASE` 的独立 Win32 构建 a69765ac7788 未消除差异。GDIBench 和 GraphEdit x86 的两个未注入基线仍分别一致，注入组还原差异仍为 300 和 8,900 个像素。六次启动均正常退出、恢复桌面，两个注入组均核验模块身份。该试验改动保留在诊断源码中，生产修订仍为 adf064f70325。[构建与退出记录](out/startup-coverage/restoration-erase-control/exits.json) [像素对照](out/startup-coverage/restoration-erase-control/crop-comparison.json)

### 2026-11-29 真实开始菜单快捷方式与还原顺序对照

在独立桌面上执行三个已安装的原始快捷方式，并核对目标映像和进程归属。7-Zip File Manager 和 Qt Linguist 通过窗口元数据检查，GDIBench 未通过。Start ID 激活仍待验证。[逐项证据](out/startup-coverage/installed-shortcut-activation/activation-evidence.json)

控制台启动器的首批九次采集均在前台授权检查处终止。诊断记录错误 87，并保留失败标记。相同源码改为 Windows GUI 子系统后，九次均获授权并启动正确目标，输入桌面全部恢复。7-Zip 和 Qt Linguist 的注入组分别取得 4 帧和 5 帧可归属按钮像素，早期各有 2 个更新未归属。两个入口的六次运行均正常退出。GDIBench 的注入组按钮帧为 0，三次退出均未确认。三个入口的客户区与还原裁片均未通过。[首批](out/startup-coverage/installed-shortcut-activation/exits.json) [诊断](out/startup-coverage/installed-shortcut-activation/foreground-diagnostic-exit.json) [复测](out/startup-coverage/installed-shortcut-activation/gui-exits.json)

GDIBench 的两轮直启对照使用相同映像和空参数。项目目录两次均渲染就绪并正常退出，快捷方式指定目录两次均已接管但仍遮蔽、渲染未就绪、退出未确认。指定目录另跑一次无注入与一次注入，均未确认正常退出。注入组等待链未报告循环，阻塞原因未确认。[四次工作目录对照](out/startup-coverage/installed-shortcut-activation/direct-cwd-comparison.json) [同目录注入开关](out/startup-coverage/installed-shortcut-activation/direct-shortcut-cwd-dialog-exits.json)


将框架提交移到恢复区域之后，以及将首次 DWM 非客户区策略变更推迟到框架准备，两项 Win32 独立试验均复现 GDIBench 的 300 个、GraphEdit x86 的 8,900 个还原差异像素。双架构 GDI 夹具的 128×96 左上客户区在仅切换非客户区策略、首显前接管和可见后接管三种场景中均与还原基线一致。夹具首轮在公共控件初始化处提前结束，原始日志仍保留。生产修订为 adf064f70325，完整启动验收为 0。[实机还原顺序对照](out/startup-coverage/restoration-frame-order/crop-comparison.json) [x64 夹具](out/startup-coverage/native-restoration-raster/live-recheck-x64.log) [Win32 夹具](out/startup-coverage/native-restoration-raster/live-recheck-Win32.log)


### 2026-11-29 六个新增真实快捷方式入口

本轮新增实际启动 6 个开始菜单快捷方式，累计 9 个。Qt Designer、Qt Assistant 和字符映射表通过元数据检查，累计 5 个。ODBC 32 位和两种架构的 PowerShell ISE 仍未通过短时观察。字符映射表首次与 ODBC、两种 ISE 共四份快捷方式的原始目标路径核验失败。通用启动器展开目标中的环境变量后，再核对实际启动进程的映像和作业归属，四个入口均已确认激活。首批拒绝日志仍保留。[逐入口记录](out/startup-coverage/installed-shortcut-second-pass/evidence.json)


Qt Designer、Qt Assistant 和字符映射表的注入组分别取得 11、38 和 3 帧可归属按钮像素，各有 1 次未归属更新。Qt Assistant 和字符映射表在两次无注入与一次注入中的最后一份客户区、还原裁片均逐字节一致。三组最终样本的对照单独保留，完整试验仍按原判据记为未通过。六个入口均恢复输入桌面。[像素与归属](out/startup-coverage/installed-shortcut-second-pass/evidence.json) [末次裁片差异](out/startup-coverage/installed-shortcut-second-pass/raw-local-pixel-diagnostics.json)


延长至 14.5 秒的快捷方式对照中，两种架构的 PowerShell ISE 均在显示前接管，最终渲染就绪并正常退出。累计 9 个已激活快捷方式，7 个至少有一轮元数据检查通过，短时通过为 5 个。ODBC 32 位两扇合格窗口仍未接管，开关注入两组均未确认正常退出。x64 ISE 同进程还有一个隐藏的 1×1 普通弹窗已被接管并保持遮蔽，具体影响待验证。[延长试验](out/startup-coverage/installed-shortcut-long-observation/exits.json) [x64 ISE 窗口记录](out/startup-coverage/installed-shortcut-long-observation/Windows-PowerShell-ISE-styled.log)

独立探针记录了早期更新相对整屏基线的差异数量和范围。Qt Linguist 的 925 个差异像素都落在同进程的重叠窗口内，保留未归属判定。7-Zip 本轮通过局部客户区与还原裁片对照，有 4 帧匹配按钮，仍有 1 次合并更新。首轮失败记录、原有验收判据和生产构建均保留。[诊断和判定](out/startup-coverage/shortcut-background-attribution/findings.json)


### 2026-11-29 延后启动区域快照

命名的 1×1 无框弹窗在单次位置操作中增长并首次显示。普通路径和跳过位置变更前通知的路径均确认首次可见绘制仍被遮蔽，随后完成按钮绘制及撤销。隐藏接管现在只读取窗口轮廓供回退，应用完成首次布局后才保存其窗口区域。此前的隐藏区域快照会在这一阶段被覆盖。保留隐藏遮蔽和可见窗口接管路径。[夹具初测](out/startup-coverage/deferred-region-snapshot/before-exits.json) [窗口轮廓与区域快照](nonclient-frame.h)


修订 b2d8db46438b 的运行文件与稳定桥接 80c6dc2bdc11 已分别构建。初轮 x64 61/62，失败为已最大化窗口的跨进程接管断言。Win32 60/60。两轮均恢复输入桌面，1×1 弹窗的两条首显路径均通过。候选修订进入实机试验，原验收记录与首轮失败保留。[初轮回归](out/startup-coverage/deferred-region-snapshot/full-exits.json)


x64 夹具按交替顺序各测七轮，每轮 1,024 次。轮廓加区域快照的中位耗时为 19.36 微秒，仅轮廓为 11.40 微秒。此数据测量单次快照操作，实机启动和运行分开记录。重新枚举当前电脑得到 189 个开始标识和 168 份开始菜单快捷方式，快捷方式路径与既有清单一致。[快照基准](out/startup-coverage/deferred-region-snapshot/benchmark.log) [当前入口清单](out/startup-coverage/deferred-region-snapshot/start-menu-inventory.json)


18 次实机交替直启中，ISE 的可见至解除遮蔽间隔为旧版 1500／1266／未采到毫秒，新版 1469／1297／1484 毫秒。Paint 从 219／453／437 毫秒变为 312／469／375 毫秒，六个注入组的渲染器均未就绪。各轮均正常退出，带注入的组均核验了载荷身份。旧版实测使用原生产载荷与独立诊断探针，计时路径未开启像素诊断。结果未显示一致的整段启动改善，合成首帧和稳态性能仍待验证。[逐轮时序和 CPU 样本](out/startup-coverage/deferred-region-snapshot/timing-summary.json)


新版另核验了七个真实快捷方式。新增的 MinGW Qt Designer、Assistant、Linguist 均通过元数据，Designer 正常退出未确认。新增的 64 位 ODBC 确认 Shell 启动，但两扇合格窗口均未渲染就绪，32 位 ODBC 复测同样如此。两种架构的 ISE 均完成渲染并正常退出。跨修订累计 13 个已验证激活的快捷方式，10 个至少有一轮通过元数据检查。[x64 入口结果](out/startup-coverage/deferred-region-snapshot/metadata-x64/summary.json) [Win32 入口结果](out/startup-coverage/deferred-region-snapshot/metadata-Win32/summary.json)

### 2026-12-02 自绘标题栏的单键与双键布局

通用路径根据窗口样式核对原标题命中的关闭、最小化和最大化角色。仅关闭、关闭加最大化两种夹具均在原标题像素范围内完成覆盖，原按钮点击被拦截，红色按钮关闭原窗口。x64 与 Win32 Release 构建成功。x64 只运行一轮隔离桌面合成像素检查，48 项通过，测试后恢复原桌面。结果覆盖夹具，完整实机首帧及稳态占用仍待验收。[单轮验证日志](out/vs-universal-x64/compact-caption-8228cb957ee2.log)

### 2026-12-02 原标题行最左侧按钮

载荷 e916e7c8e8e5 的 x64 和 Win32 Release 均已构建。隔离桌面像素夹具通过 53 项检查，验证左侧红黄绿像素、原按钮遮蔽与点击拦截、标题拖动穿透、缩放锚点、关闭、最小化、最大化及还原。原生与子控件标题、DWM 混合标题、镜像子容器及绘制表面的定向回归通过，首轮仅修正原标题夹具的左边框模拟和探测计数，再单独复核该用例。[像素与交互检查](out/vs-universal-x64/left-caption-pixels.log) [定向检查](out/vs-universal-x64/left-caption-focused-tests.log) [修正后复核](out/vs-universal-x64/left-caption-fixture-correction.log)

Paint 实机通过原按钮组探测，左侧命中校验返回 11，最终保持原有按钮，渲染器未就绪。观察期获得 0 幅通过验收的替换按钮帧，测试正常关闭 Paint 并恢复原桌面。全量覆盖、真实启动呈现及稳态占用仍待验收。[实机记录](out/vs-universal-x64/left-caption-paint.log)


### 2026-12-02 原生标题控件与系统按钮共存

新增原生混合标题路径。标题行保留应用控件时，在 DWM 报告的系统按钮范围内逐像素校验命中，允许原按钮之间存在空隙，并将旧按钮遮罩和左侧替代按钮一并提交。局部表面覆盖时拦截旧按钮输入并清除旧标题栏命中元数据。原生混合标题的专用用例 6 项通过，覆盖原关闭命中拦截、左侧按钮命中、客户区几何、应用控件和撤销恢复。本轮没有采集该类型的真实合成像素。[定向用例日志](out/vs-universal-x64/native-mixed-spans-check.log)

补充真实桌面合成像素验证。原生混合标题夹具的 9 项检查全部通过，覆盖注入前的关闭图标、注入后的旧关闭区域遮罩与左侧三色按钮中心、撤销后的原关闭图标，以及交互命中和客户区几何。逐点读取在撤销阶段超时两次，改为一次区域复制后完成，原桌面已恢复。此证据限于该夹具。[合成像素日志](out/vs-universal-x64/native-mixed-pixels-crop.log)

原生混合标题的普通非客户区重绘复用已提交的独立标题表面。夹具连续发送 16 次 WM_NCPAINT，提交次数和宿主命中探测次数均无增长，表面保持可见。定向用例共 7 项通过。该计数覆盖重复重绘产生的工作量，实机 CPU 与全量应用覆盖仍待验收。[重绘计数日志](out/vs-universal-x64/caption-reuse-check.log)

### 2026-12-02 7-Zip 实机窗口空闲对照

x64 载荷 9080c20387a9 在私有桌面使用已安装的 7-Zip 文件管理器测量一组空闲对照。关闭注入与开启注入各采样 10,016 毫秒。两组的应用进程树和控制器均记录到 0 CPU 计时增量。开启注入组核验了载荷身份和渲染就绪，测量期间同一窗口的标题提交次数增量为 0。两组均正常退出。这是单一应用在本机计时粒度下的空闲样本，计入范围为应用进程树和控制器。[关闭注入](out/vs-universal-x64/caption-reuse-idle-7zip-baseline.log) [开启注入](out/vs-universal-x64/caption-reuse-idle-7zip-injected.log)

### 2026-12-02 Paint 原标题左缘定位

在私有桌面仅启动一次未注入的 Paint。新增诊断同时采样标题行两侧的原始命中。Paint 左缘报告系统菜单、拖动、边框和客户端命中，跨越候选按钮区域。此前实机还记录了横跨标题与正文的子 HWND。现有整行子 HWND 平移仅适用于能独立移动的标题控件，这个结果支持保留原布局和命令。Paint 的最左侧替换仍待解决。[左缘命中记录](out/vs-universal-x64/paint-left-hit-stock.log)

左侧候选区命中明确的窗口控件时，启动直接呈现原标题，跳过用于等待迟到命中图的 100 毫秒定时器。原按钮仍可用，窗口呈现后仍可重新校验。占位启动夹具 6 项通过，迟到命中图的既有定向用例 49 项通过。Paint 的实际启动耗时本轮未重新采样。[占位启动夹具](out/vs-universal-x64/occupied-left-startup.log) [迟到命中图回归](out/vs-universal-x64/occupied-left-check.log)

原生混合标题的局部表面由已校验的遮罩决定覆盖范围，菜单裁剪只用于直接绘制窗口 DC 的全框架路径。带标准菜单的隔离桌面夹具通过 12/13 项。旧关闭图标遮蔽、左侧颜色、撤销恢复、菜单句柄及菜单矩形和命中均通过。菜单的 1,095 个屏幕采样点未通过逐点相等，显式菜单重绘与中性外观配置均已尝试，差异原因待查。[菜单像素记录](out/vs-universal-x64/native-mixed-menu-neutral-pixels.log)

### 2026-12-02 最左侧按钮、分离式原按钮与原生菜单

原按钮的命中区域可按命令分隔。若多个旧按钮之间存在应用控件，遮罩精确覆盖各命令的连续区域，保留夹在中间的应用控件像素和输入。单个命令内部被应用控件打断时仍保留原标题。x64 隔离桌面 54 项通过，涵盖物理左侧锚点、跨分隔区输入与颜色、移动和调整大小、原按钮拦截、四项窗口操作及撤销。[自绘标题合成验证](out/vs-universal-x64/application-caption-pixels-1c4f18d87802.log)

局部标题表面接管不再请求原生框架重排。等隔离桌面切换后的菜单像素稳定，再按原检查逐点比对。中性外观下 1,095 个菜单采样点完全相等，未增加目标的 WM_NCCALCSIZE，x64 原生混合标题共 14 项通过。Win32 通过混合 DWM 系统按钮与左侧有冲突的启动用例。[原生菜单合成验证](out/vs-universal-x64/native-mixed-menu-pixels-1c4f18d87802.log) [Win32 混合系统按钮](out/vs-universal-Win32/hybrid-system-buttons-1c4f18d87802.log) [Win32 占位启动](out/vs-universal-Win32/occupied-left-startup-1c4f18d87802.log)

x64 与 Win32 Release 载荷修订 1c4f18d87802 已打包，包内两架构 DLL 的 SHA-256 分别与构建输出一致。现有 Paint 截图显示左缘包含应用图标、保存和撤销等控件，继续保留原按钮。全量实机覆盖、完整首帧与实时开销仍待验收。本轮没有重跑全量测试。[运行包](out/WindowChanger-left-caption-1c4f18d87802)


### 2026-12-02 左侧空间较窄的仅关闭原生混合标题

对仅有关闭命令的普通系统标题栏，左侧布局按红灯的实际绘制与点击宽度预留空间，并继续校验应用控件与旧 DWM 关闭按钮。x64 定向夹具 7/7，覆盖左侧红灯、旧命中屏蔽、宿主控件、客户区与撤销。x64 和 Win32 Release 已构建并打包，包内两架构 DLL 与构建输出的 SHA-256 一致。[定向用例](out/vs-universal-x64/native-close-only.log) [运行包](out/WindowChanger-left-caption-67b8ed78aa8b)


### 2026-12-02 仅支持最小化或仅支持最大化的原生混合标题

系统在只启用一项窗口命令时仍绘制两个按钮位置。原生路径用系统标题栏元数据和 DWM 范围交叉确认两个原按钮，逐像素核对拖动及命中结果，遮住其中的灰色按钮。左侧按两颗灯的实际点击宽度预留空间，只提供关闭与窗口支持的另一项命令。在隔离桌面，最小化和最大化两种夹具各通过 12 项，核验左侧颜色、旧关闭命中、灰色图标遮蔽、宿主控件和客户区几何，以及撤销后关闭图标恢复。两次运行均恢复原输入桌面。x64 和 Win32 Release 载荷 6db6c17422a9 已构建和打包，包内 DLL 与对应构建输出的 SHA-256 一致。验证范围为两种原生命令组合，Paint 与全量窗口仍待验收。[仅最小化](out/vs-universal-x64/native-mixed-single-box-6db6c17422a9.log) [仅最大化](out/vs-universal-x64/native-mixed-maximize-only-6db6c17422a9.log) [运行包](out/WindowChanger-left-caption-6db6c17422a9)


### 2026-12-02 混合标题栏切换与回滚

混合标题栏在发布左侧按钮前，先验证原系统按钮已停用且客户区和窗口几何一致。提交被宿主改变布局打断时，隐藏替换表面并恢复原系统按钮，普通重绘不重试，实际布局变更后可重新提交。x64 定向用例 8/8，包括宿主在提交期间观察到零次替换表面可见、禁止未发布按钮的操作、下一次布局变更后的接管及撤销。x64 和 Win32 Release 载荷 c9553633b9e5 已构建和打包，包内 DLL 的 SHA-256 与构建输出一致。该用例验证切换顺序与恢复，未采集可见接管期间的逐帧合成结果。[定向用例](out/vs-universal-x64/hybrid-layout-conflict-recovery.log) [运行包](out/WindowChanger-left-caption-c9553633b9e5)


### 2026-12-02 已显示窗口预留原标题行空间

已显示的窗口可使用已有的子 HWND 标题控件预留路径。当原始命中表明左侧下方是可拖动区域时，逐像素核对右移目标，移动阶段抑制中途重绘，随后刷新原标题行。标题行、窗口、客户区和正文 HWND 保持原有几何。x64 定向用例 11/11，验证左侧呈现、老控件命令、撤销恢复，以及拥挤布局拒绝接管。x64 和 Win32 Release 载荷 05d8ed24ecfe 已构建打包，包内对应 DLL 的 SHA-256 与构建输出一致。该次验证未采集逐帧合成，也未覆盖无法单独平移标题控件的实机窗口。[定向用例](out/vs-universal-x64/visible-title-reservation.log) [运行包](out/WindowChanger-left-caption-05d8ed24ecfe)


### 2026-12-02 镜像顶层窗口的物理左侧预留

标题行预留使用相对客户区物理左缘的坐标，子控件仍按各自父窗口的逻辑坐标移动和恢复。对已显示镜像窗口，将原标题行映射回宿主坐标后局部刷新。x64 镜像顶层用例 13/13，覆盖物理左侧、原控件命令、原几何、拥挤布局与撤销。嵌套容器用例 48/48。x64 和 Win32 Release 载荷 409ad8475ab5 已构建打包，包内 DLL 与构建输出的 SHA-256 一致。未测旧控件无法独立移动的实机窗口，也未采集逐帧像素。[镜像顶层用例](out/vs-universal-x64/mirrored-root-title-reservation.log) [嵌套容器用例](out/vs-universal-x64/mirrored-root-nested-regression.log)


### 2026-12-02 原标题滚动消息的绘制开销

原标题由独立表面显示时，宿主负责处理原滚动条和自定义消息。普通滚动不请求标题表面重绘，已标记的布局变化仍会处理。x64 原生混合标题用例 7/7，连续发送 48 条滚动与宿主私有消息后，命中探测次数与标题提交次数均无增长。切换和撤销的命中检查同时通过。最终版本补上了宿主回调之后的状态复核，再构建 x64 与 Win32 Release 载荷 4816ddbdceb6。包内两架构 DLL 与构建输出的 SHA-256 一致。计数结果覆盖单一夹具，未采集系统级 CPU 或实机合成帧。[定向用例](out/vs-universal-x64/caption-scroll-reuse.log) [运行包](out/WindowChanger-left-caption-4816ddbdceb6)


### 2026-12-02 标题栏按钮的系统位置查询

WM_GETTITLEBARINFOEX 现在发布替换按钮的屏幕命中矩形与启用、按下状态。原标题布局尚未提交时沿用宿主返回值。x64 原生混合标题用例 10/10，验证物理左侧位置、按系统查询位置最大化与还原、禁用关闭，以及撤销；原生完整框架用例在私有输入桌面 47/47，覆盖替换区域、旧命中拦截及原色和恢复，执行后恢复原桌面。x64 和 Win32 Release 载荷 5691fbbdea29 已构建打包，包内 DLL 的 SHA-256 与构建输出一致。本轮未验证实际读屏器或键盘操作。[混合标题](out/vs-universal-x64/caption-metadata.log) [完整框架](out/vs-universal-x64/caption-metadata-policy.log) [运行包](out/WindowChanger-left-caption-5691fbbdea29)


### 2026-12-02 缩放屏幕上的 DPI 不感知标题栏

在 150% 缩放下按窗口边框坐标读取 DWM 标题按钮范围，原生和混合标题栏共用该读取路径。x64 私有输入桌面用例 8/8，覆盖物理左侧位置、旧按钮停用、原有标题控件与客户区、普通重绘复用以及撤销。用例结束后恢复原输入桌面。x64 和 Win32 Release 载荷修订为 724d488fd241。运行检查使用 x64 夹具。[定向用例](out/vs-universal-x64/native-mixed-dpi-virtualized.log) [运行包](out/WindowChanger-left-caption-724d488fd241)


### 2026-12-02 原生混合标题栏的物理左缘

原生混合标题栏与标准标题栏采用同一个物理左侧起点。验证窗口原有系统图标和命中后，用局部表面覆盖该图标，并停用原标题按钮命中。系统菜单和它的移动命令保留，应用菜单行保持原位。x64 定向夹具 19/19，确认三灯位置及颜色、原按钮遮罩、客户区几何、撤销恢复和 1,095 个应用菜单像素逐点一致。测试未触发额外原生布局。x64 与 Win32 Release 载荷修订为 3a582e7cfaec，运行验证使用 x64 夹具。[合成与输入验证](out/vs-universal-x64/native-leading-and-paint-dock.log) [运行包](out/WindowChanger-left-caption-3a582e7cfaec)


### 2026-12-02 客户端自绘标题工具栏的公开布局能力

本机自带 Paint 在未注入的私有桌面中就绪后，原生 UI Automation 探针遍历 108 个元素，定位标题带内 11 个元素，其中快速访问工具栏没有独立 HWND，且未返回 Dock 或 Transform 模式。Paint 正常退出并恢复输入桌面。此次观察只读取窗口树，Paint 的原位左侧按钮尚未实现。[原生探针日志](out/vs-universal-x64/paint-stock-title-dock.log) [逐项结果](out/vs-universal-x64/paint-stock-title-dock-capabilities.json)


### 2026-12-02 客户区标题的左侧留位

对已确认由 DWM 绘制旧按钮、左侧由跨标题和正文的子窗口占用的布局，试验在原标题行左缘留位。按窗口几何和命中选择该路径。Paint 试验版 d42f8316a623 在 150% 缩放下将客户区左缘从窗口内的 11 像素移至 118 像素，标题行高度和窗口外框保持。左侧返回关闭、最小化和最大化，右侧旧按钮区返回边框命中。合成记录中先有 40 个未通过样式检查的样本，随后有 13 个连续识别出三灯的样本，启动全程判定仍失败。窗口正常退出并恢复输入桌面。[实机日志](out/vs-universal-x64/leading-client-paint-d42f8316a623-frames.log) [逐帧记录](out/vs-universal-x64/leading-client-paint-d42f8316a623-frames/caption-frames.jsonl)


当前修订 39f9733bdf26 的 x64 定向夹具 11/11，验证左侧位置、旧关闭命中拦截、非客户区重绘复用、最大化与还原、最小化、从最小化恢复后关闭和撤销。相同修订在独立输入桌面以 PID 限定启动 Paint，确认标题行已启用替换，2 秒静置采样中标题新增提交 0，应用作业进程 CPU 为 62.5 毫秒，控制器的计数增量为 0。该采样不含系统 DWM。最新修订的逐帧采集在启动前背景校验停止，目标未启动，首帧仍待验证。x64 与 Win32 构建并打包。[定向控制用例](out/vs-universal-x64/leading-client-current-geometry.log) [Paint 实机运行与静置采样](out/vs-universal-x64/leading-client-paint-39f9733bdf26-steady.log) [逐帧采集启动门控](out/vs-universal-x64/leading-client-paint-39f9733bdf26.log) [运行包](out/WindowChanger-left-caption-39f9733bdf26)


### 2026-12-02 客户区标题在首次显示前留位

修订 5b1d63a85af6 在启动遮蔽期间识别同一标题行内连续的三个系统按钮，允许按钮边界与 DWM 范围存在小幅舍入偏差，遮罩仍以 DWM 范围为界。x64 客户区标题启动夹具通过 9 项检查，覆盖解除遮蔽前的替换、左侧布局及撤销时还原客户区。实机 Paint 在 150% 缩放下首个可归属的合成帧已经在原标题行最左侧显示三灯，后续 3 帧一致，采样无合并。此前出现 1 次无法归属到 Paint 主窗口的输入指示器更新，整次严格采集仍未通过。Paint 正常退出，原输入桌面已恢复。此修订的 x64 与 Win32 Release 均已构建。[实机日志](out/vs-universal-x64/paint-startup-left-5b1d63a85af6.log) [逐帧记录](out/vs-universal-x64/paint-startup-left-5b1d63a85af6/caption-frames.jsonl) [运行包](out/WindowChanger-left-caption-5b1d63a85af6)

### 2026-12-07 正式入口的动态标题覆盖

| 实机入口 | 本轮验收 | 继续跟踪 |
| --- | --- | --- |
| 记事本 11.2607.14.0 x64，293 | 7375af6718c7 正向换页在新标题命令发布前实际关闭原窗。归属的关闭前单帧保留三灯，旧字形为零。 | 标签内容层撤销宽度和滚动仍偏离原生，候选 1fb071a3a966 已撤回。换页最早区间、完整命令矩阵与跨 DPI 待验。[命令](out/device-coverage-20261205/notepad-packaged-settings-forward-red/verification.json) · [撤销](out/device-coverage-20261205/notepad-tab-restore-measure-candidate/verification.json) |
| 记事本 11.2607.14.0 x64，293，144 DPI | 7375af6718c7 的正向绿灯在页命令发布前实点，窗口最大化。同载荷复验在系统还原后通过同子窗、同租约、原几何和显式撤销。 | 首次系统还原后有三灯实色帧，命中和租约联合判据超时。完整动画和间歇性仍待验。[双次对照](out/device-coverage-20261205/notepad-packaged-settings-forward-green/verification.json) |
| 记事本 11.2607.14.0 x64，293，144 DPI | 4b5aac84fc95 的编辑与设置页随 WS_MAXIMIZEBOX 更新绿灯。禁用时实点无窗口命令。正向绿灯在新页发布前实点并最大化，系统还原确认同租约、同三灯子窗和原几何，正式撤销通过。 | 还原动画全程、完整标签滚动撤销和跨 DPI 待验。[发布包样式与交接](out/device-coverage-20261205/notepad-style-capabilities/verification.json) |
| 记事本 11.2607.14.0 x64，293，144 DPI | WindowStyleHost 4b5aac84fc95 实点两轮设置与 Back。53 张归属帧三灯均完整，旧键字形及历史蓝底均未检出，零合并和零拒收。四次稳定采样中租约、三灯子窗及原几何保持。显式撤销清除租约，稳定编辑标题与原生 RGB 零差。 | 每段最早采得 35–43 ms，观察器在撤销前结束。两次 Back 后诊断均记录原始同级顺序不一致。多标签滚动另验。[双轮采集](out/device-coverage-20261205/notepad-current-page-roundtrip/verification.json) |
| 记事本 11.2607.14.0 x64，293，144 DPI | 15dbebbd1201 从 x64 Release 构建目录走 WindowStyleHost，Ctrl+W 后实测与原生对照选中项一致。显式撤销恢复了 1568.33 DIP 视口，保持选中索引 128 和 131 个标签。 | 9286.9 DIP 内容长度在撤销前已存在，恢复视口后仍未回到原生 10488 DIP。标题裁片差 25,277 像素。[撤销前后诊断](out/device-coverage-20261205/notepad-tab-scroll-detach-trace/verification.json) |
| 记事本 11.2607.14.0 x64，293，144 DPI | 7548c26abc21 的 x64 Release 构建目录验证了恢复视口后单独重测 ItemsStackPanel。显式撤销清除租约，应用、宿主和隔离桌面均正常结束。 | 内容长度 9286.9 DIP、偏移 7718.57 DIP 和 25,277 个标题差异像素均未改变，候选已撤回。[面板重测对照](out/device-coverage-20261205/notepad-tab-scroll-panel-invalidate/verification.json) |
| 记事本 11.2607.14.0 x64，293，144 DPI | 18ea290de249 的事件诊断定位内容缩短发生在 Ctrl+T 与 Ctrl+W 之间。原生窄视口控制保持 10488 DIP 内容宽度。 | 两个提前准备视口候选均未触发写入，已撤回。原生窄视口恢复原窗宽后同选中项的偏移也与全程原窗宽对照不同。[事件轴](out/device-coverage-20261205/notepad-tab-mutation-extent/verification.json) · [候选](out/device-coverage-20261205/notepad-tab-ready-scroll-viewport/verification.json) |
| 记事本 11.2607.14.0 x64，293，144 DPI | abb88c443f8d 定位初装候选门槛，头部预留使模板网格增加 162 DIP，项目列和滚动视口仍为原值。 | 此轮为诊断，开关签后内容漂移仍在。[判据日志](out/device-coverage-20261205/notepad-tab-viewport-preparation-gate/verification.json) |
| 记事本 11.2607.14.0 x64，293，144 DPI | 2101ceee7df2 从 x64 Release 构建目录验证同标签撤销，内容 10488 DIP、偏移 8837.67 DIP，原标题 RGB 零差。点击原滚动按钮后的偏移亦保持。 | 手动样本最终裁片被拒收。从设置页撤销仍留下窄视口。[宽度和偏移](out/device-coverage-20261205/notepad-tab-viewport-tail-restore/verification.json) · [设置页负例](out/device-coverage-20261205/notepad-tab-viewport-tail-settings-undo/verification.json) |
| 记事本 11.2607.14.0 x64，293，144 DPI | 记事本 11.2607.14.0 x64、293、144 DPI，通用 Release 包 8baba71e18a2。两轮设置与原 Back 保持同租约和根几何，第三次从设置页显式撤销后，原 Back 实点可用。隐藏编辑页恢复 162 DIP 原生列宽及 1568.33 DIP 视口，设置和编辑标题 RGB 零差。同标签 Ctrl+T/Ctrl+W 后显式撤销，选中项、10488 DIP 内容、8837.67 DIP 最终偏移与原生一致，编辑标题 RGB 零差。 | 点击至首个合成样本、手动滚动撤销裁片和跨输出 DPI 仍有取证缺口。[设置页撤销](out/device-coverage-20261205/notepad-tab-viewport-parked-restore/verification.json) [同标签滚动撤销](out/device-coverage-20261205/notepad-tab-viewport-tail-restore-package/verification.json) |
| 记事本手动滚动撤销，293，144 DPI | 记事本 11.2607.14.0 x64、293、144 DPI，正式通用包 e997526e5e0c。实点原左滚动按钮后三次以上独立试次均在撤销前后保持同一滚动偏移、选中索引 128 和 10488 DIP 内容宽，原视口由 1406.33 恢复到 1568.33 DIP。原生窗口宽度对照将偏移匹配至 0.01 DIP，撤销即时的 2862×68 标题裁片 RGB 零差。保持租约对照等待 2.5 秒未现遮挡。撤销后的稳定帧出现原根窗直接拥有的文件路径提示，Esc 未关闭，真实指针重新进入并离开标签行后消失。对照裁片在提示消失后仍有标签和滚动按钮状态差，实点原次行后差异收窄至左滚动按钮。原生指针操作补采的滚动位置另有 0.67 DIP 偏差。撤销后延迟提示的触发链及稳定像素待验。宿主、应用和输入桌面清理通过。 | [正式包及原生对照](out/device-coverage-20261205/notepad-packaged-manual-scroll-popup-hover-reset/verification.json) |
| 记事本撤销后提示事件，293，144 DPI | 正式包 3496658be843 在记事本 11.2607.14.0 x64、适配器 293、144 DPI 下，两次实点原左滚动按钮三次后将指针停在正文。原窗及选中索引 128 保持一致，两次撤销分别保留 8851.25、8851.61 DIP 偏移，视口均由 1406.33 恢复到 1568.33 DIP。撤销即时裁片均无遮挡，首次撤销后 XAML 读取延至 2.5 秒，读取前已出现原窗拥有的提示。第二次用修正后的事件订阅捕获同一弹窗的创建及显示，回调分别在撤销返回后 490.08、496.24 ms，原 WinEvent 时间戳差为 484、500 ms。第三次在滚动后先移到同一原标题输入子窗内的远侧，再进入正文。撤销前后偏移均为 8851.69 DIP，在撤销返回 448.93 ms 后仍收到同一位置的提示窗显示事件。触发提示的 XAML 指针状态及稳定像素仍待验。三次均正常退出并恢复输入桌面。 | [延迟读取](out/device-coverage-20261205/notepad-scroll-undo-without-layout-reader/verification.json) · [弹窗事件](out/device-coverage-20261205/notepad-scroll-undo-popup-events/verification.json) · [原标题行内移经对照](out/device-coverage-20261205/notepad-scroll-undo-pointer-transit/verification.json) |
| 记事本同偏移撤销的输入对照，293，144 DPI | 同正式包 3496658be843、记事本 11.2607.14.0 x64、适配器 293、144 DPI。原滚动键未暴露可调用的 UIA 按钮，改用原 TabListView 的 ScrollPattern，指针保持在正文。三次小步滚动保留 3716 DIP，等位对照保留 8851.63 DIP，与实点对照 8851.61 DIP 相差 0.02。两轮选中索引 128，视口由 1406.33 恢复到 1568.33 DIP。撤销后到首次布局读取前超过 2.5 秒，两轮都未见标题遮挡，也未采到新弹窗显示事件。滚动期间有 PopupWindowSiteBridge 事件，内容未识别。等位对照的即时合成图仍显示旧的右移标签行，在首次读取前已回原位置，两张裁片相差 21,253 像素。读取前后稳定裁片 RGB 零差。结果将差异收窄到输入路径，实点后延迟提示的具体触发状态及撤销首帧仍待验。两轮宿主、应用与桌面均恢复。 | [小步滚动](out/device-coverage-20261205/notepad-scroll-undo-scrollpattern-control/verification.json) · [等位对照](out/device-coverage-20261205/notepad-scroll-undo-matched-automation-control/verification.json) |
| 记事本撤销时的 XAML 指针事件，293，144 DPI | 记事本 11.2607.14.0 x64、293、144 DPI。诊断包 13de3e57266e 三次实点原滚动键，三次松开和捕获释放均进入 XAML。物理指针停在正文 520,340，滚动键撤销前后仍记录为悬停，按下状态为 0。撤销返回 498.21 ms 后，XAML 收到旧滚动位 188,18 DIP 的移动事件，物理指针仍在正文。48.09 ms 后同根窗提示显示。等偏移程序化滚动后只在原滚动键上停留约 247 ms 的正式包对照，撤销后 2.5 秒取样无遮挡，也无新的提示窗显示事件。保留同一标签和偏移，宿主、应用和输入桌面正常收尾。 | [XAML 指针事件](out/device-coverage-20261205/notepad-tab-pointer-trace/verification.json) · [仅悬停对照](out/device-coverage-20261205/notepad-scroll-undo-hover-only-control/verification.json) |
| 记事本撤销离开通知试验，293，144 DPI | 记事本 11.2607.14.0 x64、293、144 DPI。正式包 3496658be843 实点后逐步越过标题输入子窗边缘，撤销 153.32 ms 后仍看到同根窗提示。另用 64 ms 按住再松开的实点对照，撤销 330.68 ms 后复现。诊断包 e6fc717f8d4d 在原滚动键松开后向原输入桥请求 TrackMouseEvent 离开通知。三次 Win32 WM_MOUSELEAVE 均送达，XAML 未观察到 PointerExited，撤销前后左滚动键仍报告悬停。随后仍收到旧位置的 XAML 移动事件，撤销 481.32 ms 后提示窗显示。三轮滚动偏移各自保持，均正常退出并恢复输入桌面。诊断改动已撤回。 | [原生离开通知](out/device-coverage-20261205/notepad-tab-native-leave-trial/verification.json) · [逐步移出](out/device-coverage-20261205/notepad-scroll-undo-cross-title-edge/verification.json) · [按住再释放](out/device-coverage-20261205/notepad-scroll-undo-held-press/verification.json) |
| 记事本滚动后指针输入对照，293，144 DPI | 记事本 11.2607.14.0 x64、144 DPI。同一诊断载荷 13de3e57266e、选中索引 128、撤销偏移 8851.65 DIP 下，直接设置光标沿原标题桥移动八点没有形成 XAML 移动或离开，撤销 227.322 ms 后提示遮住标题。逐点提交系统鼠标移动后，XAML 收到八次移动和离开，撤销前原滚动键悬停已清除，2.5 秒内没有新提示。系统鼠标输入一步从原滚动键进正文仍复现，悬停留到撤销后，447.535 ms 出现提示。原生窗相同的 1406.33 DIP 窄视口手动滚动再恢复到 1568.33 DIP，未见提示。原生对照的滚动位置不同。各轮保留末选标签与最终几何，输入桌面恢复。 | [直接移动](out/device-coverage-20261205/notepad-tab-pointer-mouse-input-direct/verification.json) · [同标题桥逐步移动](out/device-coverage-20261205/notepad-tab-pointer-mouse-input-transit/verification.json) · [光标位置控制对照](out/device-coverage-20261205/notepad-tab-pointer-interactive-transit/verification.json) · [原生窄窗](out/device-coverage-20261205/notepad-native-physical-scroll-width-restore/verification.json) |
| 记事本同步撤销命中重置试验，293，144 DPI | 记事本 11.2607.14.0 x64、293、144 DPI。候选 938486395801 在指针已处于正文、原滚动键仍报告悬停且没有捕获时，仅在同步撤销布局事务内暂停 TabView 命中，返回前恢复原属性。取证确认试验已执行，标题完成布局后原滚动键仍报告悬停。物理指针留在正文，撤销 561.486 ms 后 XAML 仍重放 188,18 DIP，约 59.928 ms 后原窗提示出现。同标签、滚动偏移、视口恢复与宿主清理通过。候选已撤回。 | [同步事务与提示事件](out/device-coverage-20261205/notepad-tab-hit-test-restore-trial/verification.json) |
| 重编记事本正式包，293，144 DPI | 重编共享源码的 Notepad 与 Hosted 两个 WinUI 载荷，重新发布 WindowChanger-universal-notepad-clean-runtime。沿用运行时编号 2489073581dc / 20e8ce1fd8e0。前包的记事本 DLL 含已从源码撤回的可选指针诊断。重编后的 Notepad 与 Hosted DLL 均无两轮临时诊断标记。1,414 项清单大小和 SHA256 核对通过，Win32 19 项逐项一致，Chrome Views 和宿主的本机代码段一致。x64 定向 CTest 3 项通过，winui3_fixture_contract 在 plain 的通用注入阶段仍返回 50，与已有失败证据一致。 144 DPI 实机设置往返与从设置页撤销通过。设置、Back、再开设置的 41 张归属合成帧均有三灯，无旧键字形或经典蓝底，首段合并一次。撤销首个采样为 17.680 ms 的单更新，原三键复位，原 Back 可实点。稳定设置和编辑裁片与原生 RGB 零差。 清洁包 293 在滚动后直接进正文仍于撤销 522.357 ms 后出现原窗提示。同窗与标签、8771.69 DIP 偏移和 10488 DIP 内容宽保持，视口从 1406.33 恢复到 1568.33 DIP。系统鼠标事件沿原标题桥逐步移动再进正文的对照保持 8851.65 DIP 偏移，撤销后 2.5 秒未见新提示。即时和稳定无遮挡标题裁片仍差 21,131 像素。 | [清洁包核验](out/device-coverage-20261205/notepad-tab-hit-test-restore-trial/clean-baseline-verification.json) · [设置、Back 和撤销帧](out/device-coverage-20261205/notepad-clean-settings-detach-compositor/verification.json) · [直接进正文](out/device-coverage-20261205/notepad-clean-mouse-input-direct/verification.json) · [同桥逐步移动](out/device-coverage-20261205/notepad-clean-mouse-input-transit/verification.json) |
| 记事本撤销布局候选 | 记事本 293、144 DPI 的 x64 Release 候选 321406c356e7 把标题槽和原列宽恢复合并到同一次布局计算。视口由 1406.33 恢复 1568.33 DIP，选中索引 128 和偏移 8851.61 DIP 不变，宿主与桌面正常清理。2.5 秒租约对照及撤销即时画面无遮挡，撤销稳定帧仍出现文件路径提示。候选已撤回。 | [实机证据](out/device-coverage-20261205/notepad-tab-layout-atomic-undo-manual-scroll/verification.json) |
| 记事本 11.2607.14.0 x64，293，144 DPI | 记事本 11.2607.14.0 x64、293、144 DPI，通用 Release 包 e048964be5d3。设置、Back、再次设置的 42 张归属更新均有三灯，未检出旧键核心和经典蓝底，零合并和拒收。三段包含 8 张发布前样本，首样本距实点 36.511–39.957 ms。设置页显式撤销的首个独立合成更新在 16.238 ms，三灯均无，原 Back 与原三键完整。两侧裁片与原生分别差 360、142 像素，集中在边缘和抗锯齿，稳定设置及编辑标题 RGB 均零差。原 Back 可实点。原始同级顺序差异仅涉及一个零面积输入子窗与两个隐藏子窗，三窗几何和可见性一致，标题同级布局保持。 | 实点至首采期间无更早画面，撤销至原 Back 取得一张合成更新，原 Back 以后另有一次合并。 [帧与同级诊断](out/device-coverage-20261205/notepad-settings-detach-compositor/verification.json) |
| 照片 2026.11090.22001.0 x64，291，144 DPI | WindowStyleHost 4b5aac84fc95 通过原全屏、退出并实点绿灯及显式撤销。 | Back 后租约仍为 2，旧键恢复命中 8、9、20，三灯在归属画面消失，移动 1 px 才重新接管。整段有 4 次合并与 13 张拒收。[新版正式包负例](out/device-coverage-20261205/photos-current-back-adapter-trace/verification.json) |
| 照片 2026.11090.22001.0 x64，291，144 DPI | f3b59aa7c9a0 在 x64 Release 构建目录验证标题交接诊断。两次 Back 均记录到标题尺寸通知后的换绑，复核计数 10→12，保留原生标题命令绑定。 | 两轮稳定命中保持，归属画面仍检出部分旧字形，正式包的整个标题帧丢失未在诊断轮重现。[诊断对照](out/device-coverage-20261205/photos-back-lease-decline-diagnostic/verification.json) · [延时对照](out/device-coverage-20261205/photos-back-lease-decline-diagnostic-267ms/verification.json) |
| 照片 2026.11090.22001.0 x64，291，144 DPI | 95557e531787 在 x64 Release 构建目录验证正常 Back、稳定命中与显式撤销。候选在失败回滚后监听原标题输入区域重发。 | 该轮仍见部分旧键核心，新增事件复核分支尚无命中证据。[事件恢复候选](out/device-coverage-20261205/photos-back-region-recovery-owner-thread/verification.json) |
| 照片 2026.11090.22001.0 x64，291，144 DPI | 照片 2026.11090.22001.0 x64、291、144 DPI。通用 Release 包 8baba71e18a2 实测全屏退出后新绘制子窗、三灯和绿灯最大化。原 Back 后查看器崩溃，事件 1000 指向正式托管 DLL，0xc0000005、RVA 0x12857。字节一致的重链 .text 与反汇编定位至回滚后订阅 RegionsChanged 时读取未取得的 IWeakReferenceSource。源码改为在同一租约内保存事件源和注册令牌，并在重新接管、撤销或销毁时注销。真实输入子窗替换和 Back 连续性仍待实测。 | 旧键停用和显式撤销未能在此次 Back 后采集。[故障证据](out/device-coverage-20261205/photos-viewer-back-current-package/verification.json) [应用事件](out/device-coverage-20261205/photos-viewer-back-current-package/application-error.xml) |
| 照片 2026.11090.22001.0 x64，291，144 DPI | 照片 2026.11090.22001.0 x64 在 291、144 DPI 通过通用 Release 包 85c92fb4529b 的一轮实点 Edit/Back、返回后旧命中 18、18、18、同一租约及显式撤销。撤销后旧命中 8、9、20。Back 前后布局复核 8→12，空闲 1261 ms 内复核保持 7。常规轮 20 张、诊断轮 25 张可归属 Back 帧均保留三灯。两轮各有 4 张命中部分亮像素模板，裁片确认是原标题中的「打开方式」。常规轮观察到同一绘制子窗显示后重新隐藏，4 次合并、17 张拒收，四个稳定裁片因同进程窗口遮挡拒收。诊断轮验证了同原生绑定交接，5 次合并、20 张拒收。输入 HWND 14026874 在各阶段相同，真实输入子窗替换继续待验。 | [正式包定向回归](out/device-coverage-20261205/photos-viewer-back-region-token/verification.json) |
| 照片 2026.11090.22001.0 x64，291，144 DPI | 照片 2026.11090.22001.0 x64、291、144 DPI。诊断包 fa24f5614135 在两轮 Edit/Back 均报告原生绑定保留，Back 的布局复核由原标题卸载通知触发。定向轮在 Back 后 76.668 ms 实点仍有实色像素的绿灯，早于下一次标题复核 132.050 ms。原标题上的按钮收到按下和释放，守卫拒绝命令，等待 562 ms 仍未最大化。随后读到原旧键三处均为 18，同租约稳定接管，显式撤销恢复 8、9、20。 | [命令负例](out/device-coverage-20261205/photos-back-early-green/verification.json) |
| 照片 2026.11090.22001.0 x64，291，144 DPI | 照片 2026.11090.22001.0 x64、291、144 DPI，通用 Release 包 e048964be5d3。绿、红、黄分别在 Back 后 75.718、78.327、87.424 ms 实点，均早于下一次原标题复核。旧标题收到的命令随同一原生绑定交接，新标题确认接管后各派发一次。实测绿灯最大化并系统还原，黄灯最小化并系统还原，红灯关闭独立查看器并留下原图库。绿、黄同租约，显式撤销恢复旧命中 8、9、20。绿灯轮空闲 1266 ms，布局复核保持 7，应用 CPU 增量 93.75 ms。命令等待由标题事件消费，只在焦点、几何和绑定均有效时派发，超过 500 ms 丢弃。 | 三轮合成分别有 15、5、8 次合并及 2、8、1 张拒收。绿、黄的最终原生裁片有同进程遮挡拒收。严格全程及真实输入子窗替换待验。[绿灯](out/device-coverage-20261205/photos-back-deferred-green/verification.json) · [红灯](out/device-coverage-20261205/photos-back-deferred-red/verification.json) · [黄灯](out/device-coverage-20261205/photos-back-deferred-yellow/verification.json) |
| 照片原控件与媒体切换，291，144 DPI | 照片 2026.11090.22001.0 x64、291、144 DPI，通用包 e048964be5d3。实点原「更多选项」和「调整图像大小」，验证同根窗内原取消控件及 Esc。拍到真实归属菜单子窗创建、显示和隐藏。输入与绘制 HWND 固定，返回后每灯 212 实色像素，撤销恢复旧命中。稳定原标题差异局限于 Edit 与 More 的焦点轮廓。 [原控件实点](out/device-coverage-20261205/photos-viewer-resize-dialog-owned/verification.json) | 同版照片用原方向键从合成 PNG 切到 MP4，原根窗、原输入子窗、原绘制子窗及租约保持。视频页原绘制子窗显示，旧三点重新命中 8、9、20，切回图片后三灯重新接管。诊断包 40bd6f238a07 确认新视频命令栏已经缩窄，第二个区域为 (271,0,210,72)，较同窗原生视频的 (133,0,210,72) 仍多出 138 px 的适配平移，触发几何拒绝。 [区域对照](out/device-coverage-20261205/photos-viewer-video-handoff-regions/verification.json) |
| 照片视频命令栏重排，291，144 DPI | 通用 Release 包 1b8ce25dd511 在照片 2026.11090.22001.0 x64、291、144 DPI 实测图片→视频→图片→视频。三次标题发布均保留绑定、租约 2 和三个原标题子窗的 HWND 与位置，旧命中保持 18、18、18。视频裁片每灯 212 实色像素，实点移动后的原 More 打开同根窗拥有的菜单。另轮从视频显式撤销，旧命中回到 8、9、20，读回全部标题输入区域与原生视频对照一致，含恢复到 x=133 的 210 px 宽直通区。撤销后原方向键能切回图片，两份素材哈希保持。菜单轮的 Esc 后 Left 未切回图片，独立的往返和撤销轮通过。视频撤销裁片被同进程弹窗遮挡，媒体过渡未采连续帧。 [媒体复验](out/device-coverage-20261205/photos-viewer-video-reflow-undo/verification.json) | 同包从全屏退出后验证新建绘制 HWND 及绿灯最大化、还原。Back 后 77.234 ms 实点绿灯，早于新工具栏检查 55.491 ms，保留原绑定并只投递一次，同根窗完成最大化和系统还原。1256 ms 空闲内布局检查保持 7 次，应用 CPU 增量 62.5 ms。46 个保留更新含 9 次合并。实际输入子窗替换及严格连续帧仍待验。 [命令实点](out/device-coverage-20261205/photos-video-reflow-back-green/verification.json) |
| Qt 6.11.1，144 DPI | 85c92fb4529b 通用 Release 包的 Qt 6.11.1 x64 界面在 144 DPI 活动隔离桌面通过 22 项自测，同源码 asInvoker 测试控制器通过 16 项生命周期检查。两扇夹具窗在关闭并重开界面时保持接管，退出控制器后恢复。约 2 秒后台采样 CPU 增量 0 ms，工作集 11.26 MiB，私有字节 2.03 MiB，未映射 Qt6Core。正式 x64 和 Win32 WindowStyler 的嵌入清单要求管理员，中完整性直接 CreateProcess 均返回 740。 | 管理员启动后的交互、日常桌面、跨输出 DPI 待验。[当前包入口与生命周期](out/device-coverage-20261205/current-qt-package-frontend/verification.json) |
| Chrome 150.0.7871.125 x64，265，144 DPI | Chrome 150.0.7871.125 x64，265、144 DPI，通用 Release 包 85c92fb4529b。半分辨率全桌面采集覆盖 DWM 移动缩放范围。最小态仍有 7 张动画缩放帧保留三灯。还原 45.293、66.332 ms 两帧只有移动窗口剪影，84.092 ms 首个可认出浏览器标题的独立帧同时有原导航和三灯。20 条记录无采样拒收，3 次合并。F11 退出 48.535 ms 样本只有空白窗口，95.276 ms 合并帧和 151.721 ms 首个独立样本均有原导航和三灯，另有 3 次合并。两轮均保持租约、恢复几何、通过显式撤销。严格全程及跨输出 DPI 仍待验。 | [默认动画移动窗口](out/device-coverage-20261205/chrome-desktop-animation-footprint/verification.json) · [F11 标题取证](out/device-coverage-20261205/chrome-desktop-f11-footprint/verification.json) |
| Chrome 150.0.7871.125 x64，265，144 DPI | Chrome 150.0.7871.125 x64、265、144 DPI，通用 Release 包 1b8ce25dd511，与原生保持相同窗口和客户区尺寸、位置及系统动画设置。原生补采在还原 78.404、118.150 ms 显示只有窗口轮廓的合并帧，137.762 ms 的独立帧显示原导航和旧键。正式包全桌面采集在 39.416 ms 出现轮廓，56.450 ms 起十张独立帧都有原导航和三灯，未见旧键。原分辨率左侧补采的八张可识别标题帧也都有原导航和三灯。黄灯、系统还原、同租约同几何及显式撤销通过。仍有合并更新与跨输出 DPI 缺口。 | [配对采集](out/device-coverage-20261205/chrome-default-animation-native-comparison/verification.json) |
| Chrome 默认最大化与还原动画 | Chrome 150.0.7871.125 x64、265、144 DPI，通用 Release 包 38b67e33a5b5。同位置、同系统动画设置下，实点原生右侧最大化或还原键及适配后的绿灯均命中 9，窗口状态切换通过。半分辨率全桌面原生留存 24 帧、正式包 28 帧，各有 11 次更新合并。正式包 18 帧测到三色实心，另 10 帧可见随标题缩放或混合的三色，右侧裁片未见旧按钮。原生的标签和导航也出现动画叠影。正式包保持租约，普通状态恢复原几何，显式撤销通过。跨进程比较曾在最大化初期读到客户区高 2098 px。同 HWND 定向复查时，原生和适配后刚最大化、稳定及撤销均为 3840×2100 px。合并更新内的逐帧连续性和跨输出 DPI 仍待验。 | [全桌面原生对照与同窗几何](out/device-coverage-20261205/chrome-zoom-animation-desktop-comparison/verification.json) |
| Chrome 应用模式，2，144 DPI | Chrome 150.0.7871.125 x64、144 DPI，以独立配置打开本地静态页面的应用模式窗口。正式包 4ef3710b7e47 由 WindowStyleHost 接管并选中通用 2。旧字形隐藏，三灯命中 20、8、9，另一独立试次实点绿灯最大化还原通过。稳定三灯遮挡原图标和部分原标题。同 HWND 原生 F11 退出后的标题裁片与原生初始 RGB 零差，适配后约 400 ms 的裁片则没有标题和三灯，约 2 秒时恢复原位三灯及命中，租约和采样几何保持。480×180 正文取样在接管、全屏还原稳定及撤销后均 RGB 零差。显式撤销恢复原标题裁片 RGB 零差，应用、宿主正常退出，输入桌面恢复。Views 日志显示找到同父窗控组而缺少可识别的传统宽标题区。429 节点只读取证确认同一标题行有独立的系统菜单图标与标题文字。 | [同窗 F11 对照](out/device-coverage-20261205/chrome-local-app-f11-paired/verification.json) · [Views 选路](out/device-coverage-20261205/chrome-local-app-views-selection/views-probe.log) · [只读布局](out/device-coverage-20261205/chrome-local-app-views-tree/app-views-tree.json) |
| Chrome 应用模式，265，144 DPI | Chrome 150.0.7871.125 x64、144 DPI，本地静态页应用模式走通用发布包 2489073581dc / 20e8ce1fd8e0 的 WindowStyleHost，选中 265。复用原标题 Views，向右移原图标和文字，为左侧原位三灯留位。原图标实点及 Alt+Space 均能打开系统菜单，旧三键位置实点均不执行窗控命令，绿灯最大化及还原通过。F11 同租约回到原几何，400 ms 后标题裁片与接管后 RGB 零差。接管、全屏还原稳定和撤销的 480×180 正文裁片及撤销后的原标题与原生 RGB 零差。空闲 1582 ms 内浏览器主进程 CPU 增量为 0，绘制 6→6、刷新 1→1。两架构 Release 构建、各 4 项定向 CTest 和 1,414 项 SHA256 及大小核对通过。 匹配原生与正式 F11 边缘合成各取 4 张同几何归属帧，各有 1 次合并。两轮早期各 3 张标题边缘尚不可见。原生第 86.571 ms 单更新出现原标题与旧三键，正式第 129.103 ms 单更新出现原图标、标题及三灯。正式 4 张帧旧窗控亮核心均为零。普通 Chrome 同包仍走 265，4 张归属帧无旧核心，三灯与导航在 106.144 ms 合并更新同时出现，117.894 ms 单更新复核。完整首帧、图标双击、默认动画全程和跨 DPI 继续待验。各轮应用退出，输入桌面恢复。 | [应用模式正式包](out/device-coverage-20261205/chrome-app-views-title-popup-menu/verification.json) · [匹配原生合成](out/device-coverage-20261205/chrome-app-native-caption-f11-matched/verification.json) · [普通 Chrome 回归](out/device-coverage-20261205/chrome-normal-views-title-popup-menu/verification.json) |
| Chrome 应用模式主动刷新和菜单实点，265，144 DPI | Chrome 150.0.7871.125 x64、144 DPI，通用包 2489073581dc（265）。同窗缩到 960×900 后，正文实点触发网页延时更新标题，原标题文字裁片变化 71 像素，三灯各 216 个实色像素，租约保持。实点原图标菜单里的最大化项目通过，绿灯可还原。原生同菜单项实点通过。恢复到 1740×1230 后的即时裁片未见三灯，间隔 350 ms 的稳定裁片三灯齐全，原图标和文字 108 px 平移裁片与撤销后的原位裁片 RGB 零差。稳定正文裁片和撤销后 RGB 零差，租约移除、窗口几何和输入桌面恢复。即时裁片仍缺连续过渡证据。 | [窄窗、刷新与撤销](out/device-coverage-20261205/chrome-app-views-title-refreshed-width-restore/verification.json) |
| Blend for Visual Studio 2022 17.14.37502.11 x64，144 DPI | Blend for Visual Studio 2022 17.14.37502.11 x64，144 DPI，85c92fb4529b。活动隔离桌面启动监听失败于 SetWinEventHook 的 WINEVENT_INCONTEXT 注册，错误 126。包内和缓存启动桥 4504719ccaaa 的 SHA256 一致且均能加载，两个事件注册均失败。首显像素试次未启动应用。定向回退匹配 HwndWrapper，适配器 1 无原标题落位和渲染证据，清理时报告残留 Adapter 属性。只读试次确认三个标题按钮矩形，未取到可验证的左侧留位。两次实际启动的实例正常关闭，均恢复输入桌面。 | [启动阻塞与原结构](out/device-coverage-20261205/blend-visual-studio-startup/verification.json) |
| x64 启动监听 | 当前包 e048964be5d3 的 x64 启动桥 4504719ccaaa 在日常 Default 桌面和活动隔离桌面均可加载。对同一用户创建的隔离测试进程，两个进程内 WinEvent 注册均返回 126，进程外注册和注销均通过。只含空回调的独立模块在 Default 桌面得到同样结果。错误范围覆盖当前环境的进程内注册。首显仍缺正式接管证据。 | [API 对照](out/device-coverage-20261205/startup-bridge-desktop-control/verification.json) |
| 记事本 11.2607.14.0 x64，293，144 DPI | 4b5aac84fc95 在同一编辑根窗接管前、接管后和撤销后三段约 3 秒的空闲采样中，应用 CPU 增量均为 0 ms，GDI 对象保持 78。接管段末工作集比原生高 1,052,672 字节。 | 单窗短时样本，多窗和持续资源未验。[空闲实机](out/device-coverage-20261205/notepad-style-capabilities-idle/verification.json) |
| 照片 2026.11090.22001.0 x64，291 | 7375af6718c7 在真实绘制子窗销毁、重建后，退出全屏的首个实测三色样本可点击绿灯最大化。同版 Back 失败样本中旧三键重现，1 px 移动才恢复。 | 真实输入子窗替换、自动重新接管、持续合成、跨 DPI 和日常桌面待验。两次失败追踪的稳定命中均保持禁用旧键，仍保留间歇失败。[负例与资源](out/device-coverage-20261205/photos-viewer-packaged-back-handoff/verification.json) · [诊断对照](out/device-coverage-20261205/photos-viewer-packaged-back-decline-241ms/verification.json) |
| Chrome 150.0.7871.125 x64，265 | 两组相同普通态窗口边界的早期留帧均先于导航出现。0f2391464774 首张归属导航帧已有三个替换按钮，所采样本右边核心均无旧字形。 | 正式包采集的额外合并更新、严格首显和跨 DPI 保留。[同几何原生与正式包取样](out/device-coverage-20261205/chrome-views-packaged-fullscreen/native-normal-edge-comparison.json) |
| Chrome 150.0.7871.125 x64，265，144 DPI | 4b5aac84fc95 的 F11 返回在首次采得导航的已合并更新里同时显示三灯。默认动画开启时实点黄灯最小化，系统还原后原几何、租约和黄灯命中保持。十张归属还原帧均无旧字形。 | 两场均有合并更新，最小化态裁片拒收，严格首帧与移动表面全程待验。[F11](out/device-coverage-20261205/chrome-views-packaged-fullscreen-batched/verification.json) · [默认动画](out/device-coverage-20261205/chrome-views-packaged-default-animation-input/verification.json) |
| Chrome 150.0.7871.125 x64，265，144 DPI | 1f7e89d2f884 通用包的 F11 退出在 101.545 ms 的单更新帧同时测到导航与三灯，4 张普通边界帧均无旧键命令字形。 | 更早的两张帧仍有共 3 次合并，首帧与默认窗口动画全程待验。[固定裁片](out/device-coverage-20261205/chrome-current-package-fixed-caption-f11/verification.json) |
| Chrome 150.0.7871.125 x64，265，144 DPI | 1f7e89d2f884 通用包在默认动画下实点黄灯最小化和系统还原，同租约、同几何、显式撤销通过。普通边界 8 张归属帧均无旧键核心。 | 4 张早期缺灯，整段 5 次合并及 6 张最小化态拒收，无法判定动画全程。[当前包默认动画](out/device-coverage-20261205/chrome-current-package-fixed-caption-animation/verification.json) |
| Office 16.0.14334.21048 x64，273 | 收录 Word 与 Excel 主屏最大化工作区一致、原命令停用与恢复，PowerPoint Backstage 原控件和稳定命令。各证据保持自己的载荷版本。 | 动画间隙、跨屏 DPI、日常桌面和其他 ABI 待验。[覆盖台账](out/device-coverage-20261205/coverage.md) · [安装入口矩阵](out/device-coverage-20261205/installed-coverage-matrix.json) |
| Word 16.0.14334.21048 x64，273，144 DPI | 366dafc9a0c1 实点黄灯最小化后系统还原，原标题、租约和几何保持，原三键在稳定点停用。同窗原生控制同样清除 WS_EX_LAYERED，按该基线撤销恢复原样式和标题可访问性。 | 默认动画的归属还原帧证实三色，合并与拒收仍在账，其他 Office 角色、跨 DPI 与日常桌面待验。[原生对照及正式包](out/device-coverage-20261205/word-packaged-default-minimize-native-control/verification.json) |
| Word 16.0.14334.21048 x64，273，144 DPI | 366dafc9a0c1 的打印页主动撤销清除租约并保留打印页。原生 Ctrl+P/Esc 解释扩展样式变化，撤销及返回后同状态几何与样式恢复。 | 两次打印页的完整标题裁片均与原生零差且无三灯。编辑页返回后恢复三灯。[同窗负例与撤销](out/device-coverage-20261205/word-packaged-print-backstage-native-control/verification.json) |
| Word 16.0.14334.21048 x64，273，144 DPI | ab3323d55bef 从 x64 Release 构建目录通过打印后台页重绑、旧命令停用、绿灯最大化还原、同窗显式撤销。普通进出页 81 张归属帧均保留三灯。 | 独立窗口命令序列存在缺色样本，打包入口与完整动画待验。[合成与裁片](out/device-coverage-20261205/word-print-backstage-binding/verification.json) · [实点与撤销](out/device-coverage-20261205/word-print-backstage-binding-commands/run.log) |
| Word 16.0.14334.21048 x64，273，144 DPI | 通用包的 WindowStyleHost 以 ab3323d55bef 验证打印后台页换绑、旧键停用、绿灯最大化还原和显式撤销。复测原生 Alt+F4 正常退出。 | 完整动画待验。首次 WM_CLOSE 的正常退出未确认，隔离桌面已恢复。[打包复测](out/device-coverage-20261205/word-print-backstage-package-native-close/verification.json) |
| Excel 16.0.14334.21048 x64，273，144 DPI | ab3323d55bef 的打印页显式撤销、原生返回、窗口几何样式和工作簿 SHA-256 对照通过。 | 原生打印页由 FullpageUIHost 和直属 NetUIHWND 组成，正式包两次稳定打印状态均无三灯。[正式包负例](out/device-coverage-20261205/excel-packaged-print-backstage-settled/verification.json) |
| Excel 16.0.14334.21048 x64，273，144 DPI | cd34702b8c2e 从 x64 Release 构建目录通过打印页重新绑定、绿灯最大化还原、旧键停用、显式撤销和原生 Alt+F4。 | 窗口命令动画有早期缺灯，整段 6 次合并、2 张拒收。[候选实机](out/device-coverage-20261205/excel-print-backstage-binding/verification.json) |
| Excel 16.0.14334.21048 x64，273，144 DPI | Excel 16.0.14334.21048 x64、273、144 DPI。通用 Release 包 8baba71e18a2 中的 Office 载荷 cd34702b8c2e 通过两次打印页重新绑定、旧键停用、绿灯最大化还原和显式撤销。恢复后标题 RGB 零差，工作簿 SHA256 一致。首轮含最大化还原，37 张原位置归属帧中 7 张无灯，整段合并 10 次、拒收 2 张，完整命令动画待验。 | [打印页正式包](out/device-coverage-20261205/excel-print-backstage-package/verification.json) [工作簿校验](out/device-coverage-20261205/excel-print-backstage-package/workbook-integrity.json) |
| Excel 16.0.14334.21048 x64，273，144 DPI | Excel 16.0.14334.21048 x64 的打印后台页，273、144 DPI，通用 Release 包 e048964be5d3 内 Office 载荷 cd34702b8c2e。半分辨率全桌面跟随窗口缩放轨迹，最大化 21 张及还原 17 张可归属样本均保留三灯。通用包采集合并 6 次。两次对照中的动画都在同一帧出现两份不同尺寸的工作簿标题及原控件，原生试次合并 4 次。同窗绿灯往返保持打印页、几何与租约，显式撤销恢复旧命中 8、9、20，稳定原标题 RGB 零差。两轮工作簿初始和最终 SHA-256 一致。 | 合并区间与跨输出 DPI 继续待验。[移动范围帧](out/device-coverage-20261205/excel-print-dwm-footprint/verification.json) · [原生动画对照](out/device-coverage-20261205/excel-print-dwm-footprint/native-comparison.json) |
| PowerPoint 16.0.14334.21048 x64，273，144 DPI | PowerPoint 16.0.14334.21048 x64、273、144 DPI，通用 Release 包 1b8ce25dd511 内 Office 载荷 cd34702b8c2e。两次真实 Ctrl+P 各接管新建原标题子窗，根窗与客户区几何及租约不变。实点绿灯最大化和还原后保持打印页，旧命中 8、9、20 收敛为 1、1、2。显式撤销恢复原命中，稳定原标题 RGB 零差，原生 Esc 与 Alt+F4 正常。包含最大化与还原的首轮有 10 张无灯边缘样本，第二次打印页 20 张归属边缘样本全部保留三色。整段合并 4 次、拒收 2 张，完整命令动画待验。 | [PowerPoint 打印页](out/device-coverage-20261205/powerpoint-print-current-package/verification.json) |
| PowerPoint 打印页黄灯及红灯，273，144 DPI | PowerPoint 16.0.14334.21048 x64、273、144 DPI，通用 Release 包 e997526e5e0c 内 Office 载荷 cd34702b8c2e。打印页实点黄灯后 27 ms 观察到最小化，系统还原保持打印页、租约、窗口和客户区几何及样式。旧命中保持 1、1、2，实点红灯关闭隔离实例，宿主正常退出，输入桌面恢复。进入打印页的 19 张普通边界归属帧均有三灯。系统还原的 12 张普通边界归属帧中 8 张无三色实色、1 张三色完整。全段 46 次更新、无合并、12 张拒收。完整命令动画仍待验。同 Office 载荷的绿灯和显式撤销沿用已有实机证据。 | [正式包实点](out/device-coverage-20261205/powerpoint-print-yellow-red-current-package/verification.json) |
| 磁盘清理 10.0.28000.1，1，144 DPI | Windows 磁盘清理 10.0.28000.1 的驱动器选择对话框，#32770、1、144 DPI，正式通用包 1b8ce25dd511。原标题行左侧显示红灰灰，DWM 仍绘制原标题文字，旧关闭按钮消失且命中 20→2。实点旧关闭位置和两个灰灯均无动作，红灯结束隔离进程。实点原驱动器下拉框并用 Esc 收起，驱动器选择保持。接管期间整块客户区 RGB 零差，窗口与客户区几何保持。显式撤销恢复原样式、客户区几何和旧关闭命中。撤销裁片的标题差异为文字范围内 814 像素，原因待核对。稳定态和命令通过，启动与切换连续帧未采。 | [驱动器选择窗](out/device-coverage-20261205/windows-disk-cleanup-drive-dialog/verification.json) |
| 截图工具 11.2608.41.0 x64，144 DPI | 截图工具 11.2608.41.0 x64 的注册全信任入口在 144 DPI 活动隔离桌面创建 XamlWindow 主窗，加载 WinUI 2.8.2511.26001。正式通用包 1b8ce25dd511 的两次可见接管都返回 50，未留下适配器或租约。原关闭命中 20 和前后几何保持，诊断轮整窗 RGB 零差。原 UIA 树读取 39 个节点，顶行候选数为 0。两次应用、宿主和桌面清理均完成。适配拒绝的具体阶段、其他角色及首显待验。 | [正式包拒绝](out/device-coverage-20261205/windows-snipping-tool-main-isolated/verification.json) |
| 截图工具分流候选，1，144 DPI | 截图工具主窗错误 50 来自原 XAML 路由 259。c103c7dc42b4 只读阶段记录确认拒绝发生于原生接管前，诊断目录单独移除 259 后原生 1 接管并可撤销。fb99d3462559 通用候选保留 259 注册，按 XAML 子窗完全位于客户区分流，实机三灯、旧三键命中 8、9、20→2、2、2、绿灯往返、黄灯最小化与系统还原通过。显式撤销恢复原命中和原标题 RGB 零差。接管时原系统菜单图标消失，图标位置命中 3→20。客户区稳定裁片有底边 28 像素差，命令后有焦点区域差。候选另使 x64 原有 XAML 拒绝回退测试失败。已撤回候选源码。两架构复建回到原正式载荷，x64 三项 XAML 测试全部通过。正式包截图工具主窗仍待适配。 | [候选与回归](out/device-coverage-20261205/windows-snipping-tool-main-isolated/packaged-native-caption/verification.json) |
| 截图工具正式可见主窗，1，144 DPI | 截图工具 11.2608.41.0 x64 在 144 DPI 活动隔离桌面通过正式通用包 d69ac8826753 / 7988f3ebb2ed 的可见主窗接管（原生适配器 1）。包清单 1,414 项 SHA-256 一致。三灯位于原标题行原图标之后，旧三键命中 8、9、20 → 2、2、2 → 8、9、20。原图标实点左右键均打开同一原系统菜单，Esc 可关闭。绿灯最大化与还原、黄灯最小化与系统还原、原工具栏「更多」通过，几何与租约保持。显式撤销后原标题 RGB 零差，原关闭与应用、宿主、桌面清理通过。普通态图标墨迹由 [22,10,46,34] 移至 [15,15,39,39]。稳定客户区下缘圆角差 28 像素，操作后与初始帧相比客户区差 5,200 像素，位于工具栏所在条带。约 1.6 秒空闲样本应用和宿主 CPU 增量均为 0 ms，应用 GDI 77→77。相关 CTest x64 7/7、Win32 4/4，两架构物理点击与间隙命中夹具通过。同包另一个隔离实例实点旧三键位置后保持普通态、几何和租约。实点红灯位置 RGB (255,95,87)，应用退出码 0。 两轮裁片确认 DWM 的原生标题文字因非客户区镜像从左侧移动到右侧，下一轮正式包已验证左侧标题顺序。 启动首帧、严格过渡帧、其他角色和跨输出 DPI 待验。 | [正式包实点](out/device-coverage-20261205/windows-snipping-tool-main-isolated/packaged-native-icon-input/verification.json) · [红灯与旧位置实点](out/device-coverage-20261205/windows-snipping-tool-main-isolated/packaged-native-red-command/verification.json) |
| 截图工具原标题保留左侧顺序，1，144 DPI | 截图工具 11.2608.41.0 x64，144 DPI，正式通用包 e997526e5e0c / 0e869874c899，原生适配器 1。移除 WS_SYSMENU 后复用原生标题像素，在原图标及三灯之后平移 102 px，507 个字形像素逐点一致。图标仅在已验证的原文字擦除区域允许 Alpha 合成。图标墨迹仍在原槽位内，普通态由 [22,10,46,34] 移至 [15,15,39,39]。原系统菜单左右键、Esc、原工具栏「更多」通过。旧三处裁片的非背景像素由 15、104、83 降为 0、0、0，旧点实点无动作。绿灯最大化还原、黄灯最小化与系统还原、红灯关闭均通过。窗口和客户区几何保持，稳定客户区 RGB 零差。显式撤销恢复旧命中 8、9、20，原标题 RGB 零差。操作后客户区工具栏所在条带与初始帧差 5,200 像素。1.6 秒空闲样本应用和宿主 CPU 增量均为 0 ms，应用 GDI 77→77。正式包清单 1,414 项 SHA-256 一致，相关 CTest x64 7/7、Win32 4/4，两架构间隙输入与图标合成夹具通过。应用、宿主和输入桌面清理通过。启动首帧、严格过渡帧、其他角色和跨输出 DPI 待验。 | [正式包实点及像素](out/device-coverage-20261205/windows-snipping-tool-main-isolated/packaged-native-icon-unmirrored-title/verification.json) · [红灯与旧位置实点](out/device-coverage-20261205/windows-snipping-tool-main-isolated/packaged-unmirrored-title-red-command/verification.json) · [原生样式对照与拒绝候选](out/device-coverage-20261205/windows-snipping-tool-main-isolated/unmirrored-native-style-control/verification.json) |
| 照片窄窗口原标题冲突 | 照片 2026.11090.22001.0 x64、291、144 DPI，正式通用包 e997526e5e0c 两次缩窗对照。宽度 2880→1500 px 保留三灯及旧键拦截，900 px 和应用最小宽度 774 px 回到原命中 8、9、20，回到 1500 px 仍无三灯，恢复 2880 px 后三灯和旧关闭/最大化拦截恢复。同根窗、同租约、相同输入和绘制 HWND，事件采集无丢失。诊断载荷 b687ae6e2d61 与原生标题树证实，138 px 平移后的工具栏直通区与原文件名控件 TitleBarTitleContainer 在 1500、900、774 px 宽度分别重叠 16、83、13 px。正式路径在重叠时恢复原控件及旧键。原生对照以只读区域和树确认同一布局，活动租约下外部只读探针返回 183。显式撤销、辅助进程与桌面清理通过。标题行留位、连续帧及真实输入子窗替换保持待验。诊断构建的托管命令和注册表测试通过。WinUI 3 普通夹具经通用注入返回 50，夹具测试仍待定位。 | [实机证据](out/device-coverage-20261205/photos-viewer-width-input-region-proof/verification.json) |
| 照片窄窗口原容器留位试验 | 照片 2026.11090.22001.0 x64、144 DPI，用研究探针 6e227af91381 对同根窗的原生 Lightbox.CenterCenteredPanel 定向试验。84 DIP 容器左边距在 1500 和 900 px 下为三灯留位，未改变窗口和客户区几何。900 px 下原‘旋转’进入 Photos 的原溢出菜单，四项命令仍启用。窗口最小宽度 774 px 时，单独设置左边距仍与右侧重叠 18 DIP。结合文件名最小宽度和视觉平移后，三个区域可分开，最小宽度仍保留 54 DIP 的原生文件名框宽度，但该控件未通过 XAML 命中，原生透传也仍指向旧位置。移除全部试验属性后，原标题几何和启用状态立即恢复。400 ms 后，1500 和 900 px 的原输入区域恢复，774 px 仍留有试验输入区。各阶段保持同一输入 HWND，应用及桌面清理通过。研究代码已从工作树撤回并随证据保存。正式路径仍需统一验证布局、命中和事件驱动的原输入撤销。 | [尺寸和输入对照](out/device-coverage-20261205/photos-viewer-row-fitted-center-restore/verification.json) · [原命令集合与溢出](out/device-coverage-20261205/photos-viewer-row-center-margin-trial/verification.json) |
| 照片窄窗口原生排列和实点 | 照片 2026.11090.22001.0 x64、144 DPI，同根窗原生排列研究载荷 f6fb0eaa171e。标题容器左侧留 84 DIP，通过文件名右边距和最小宽度校验避免视觉平移。1500、900、774 px 可通过 XAML 命中与原生透传矩形双核对的右边距分别为 88、56、56 DIP，原 CommandBar 启用的命令集合保持。三个宽度的试验撤销均读回原输入区。载荷 3a7d8b801fe5 在最小宽度实点重新排列后的文件名，原 TitleBarTitleEditBox 获得焦点，Esc 退出编辑。原生对照的单次实点当时仅保留 InputSiteWindowClass 焦点。显式恢复试验拥有的透传区后，同一输入 HWND 的六类原生区域读回一致，根窗和客户区几何保持。撤销稳定裁片在文件名原框内差 3,812 像素。正式三灯、连续过渡与撤销视觉仍待验。应用与桌面清理通过，研究源码及实点载荷已归档。 | [实点及原输入恢复](out/device-coverage-20261205/photos-viewer-row-layout-live-input-native-control/verification.json) · [原生排列扫描](out/device-coverage-20261205/photos-viewer-row-layout-owned-input/verification.json) |
| 照片窄窗口租约接入候选 | 照片 2026.11090.22001.0 x64、291、144 DPI。正式入口试验包 6546d6da1dc1 / 0e869874c899，双架构 Release 构建通过，1,414 项清单 SHA-256 一致，x64 定向 CTest 4/4。WindowStyleHost 从 774 和 2880 px 两种初态接管，多次经过 900、1500、2880 和最小宽度，稳定采样三灯留存且旧键无原命中。同根窗、相同输入 HWND 和租约。最小态绿灯实点最大化及系统还原通过，显式撤销恢复 8、9、20 和六类原输入区域。确认回滚时需以当前宽度的确切原控件归属校正旧透传区域，修复了前一候选 1c5169aecabd 的 1500 px 回程掉挂。最小态原文件名字形亮像素 163→9，左侧原溢出图标 52→0，右侧图标 52→52。两次文件名实点均未进入原编辑框。试验包和源码已归档，候选源码已撤回，原控件视觉和输入、连续帧仍待验。撤销后的整条裁片受同进程弹窗遮挡，宿主、应用、桌面清理通过。 | [正式入口试验包实机证据](out/device-coverage-20261205/photos-viewer-row-formal-candidate/verification.json) |
| 照片窄窗口保留原控件 | 照片 2026.11090.22001.0 x64、291、144 DPI，通用验收包 6369462f9237 / 0e869874c899。原标题容器尺寸保持，平移原工具栏和文件名控件，必要时使用 Photos 原 CommandBar 的溢出行为。774 px 标题裁片中，文件名字形及左右原溢出按钮的亮像素数与原生均为 163、52、52。实点原左侧溢出按钮弹出同根窗菜单，文件名文字左段实点聚焦原 TitleBarTitleEditBox，Esc 后正常撤销。两轮 774–2880 px 缩放的稳定采样保留三灯、旧键拦截及同输入 HWND，最小态绿灯最大化还原通过，最小态显式撤销读回六类原生区域。全屏退出绿灯及 Edit→Back 后 80.077 ms 的绿灯实点通过，同租约及撤销保持。最小态 1.5 秒空闲没有新增布局复核，应用 CPU 增量 15.625 ms。缩放合成采集 47 个归属帧，2 次合并，无拒收。45 帧三灯完整，旧键区域无亮字形，扩至 2880 px 后 65.242 ms、缩至 774 px 后 62.066 ms 各有一张原工具栏已出现的缺灯帧。双架构构建、包清单 1,414 项 SHA-256 及 x64 定向 CTest 4/4 通过。运行时代码保留，连续帧、真实输入 HWND 替换及跨输出 DPI 仍待验。 | [正式入口、实点及合成帧](out/device-coverage-20261205/photos-viewer-row-translated-controls/verification.json) |
| 照片同一原标题行缩放 | 照片 2026.11090.22001.0 x64、291、144 DPI，通用 Release 包 38b67e33a5b5 / 0e869874c899。同一原标题行在宽度变化时重排原工具栏和文件名透传区域，保持三灯及对右侧原窗控键的拦截。2880→900→1500→2880→1500→774→2880 px 的 41 张归属合成帧全部保留三灯，旧键区域亮字形 0 帧，6 次更新合并，0 张拒收。追踪记录 6 次几何复核和 3 次标题复核均保留原挂载。774 px 实点原 More、原文件名编辑器和绿灯最大化还原均通过，显式撤销读回全部六类原生区域。退出全屏及 Edit→Back 后 83.686 ms 实点绿灯均通过，保留租约。1.5 秒空闲布局复核保持 0，照片 CPU 增量 31.25 ms。包清单 1,414 项 SHA-256、x64 CTest 4/4、Win32 3/3 通过。合并更新内的逐帧连续性、真实输入 HWND 替换和跨输出 DPI 仍待验。 | [正式入口、实点及合成帧](out/device-coverage-20261205/photos-viewer-reflow-retained-slot/verification.json) |
| Word 16.0.14334.21048 x64，273，144 DPI | Word 16.0.14334.21048 x64 的打印后台页，273、144 DPI。通用 Release 包 85c92fb4529b 内 Office 载荷 cd34702b8c2e，实点黄灯后 20 ms 轮询观察进入最小态，系统还原后打印页、租约、采样几何及样式保持。旧命中仍为 1、1、2，实点红灯正常关闭隔离实例。采集无合并，13 张拒收。原日志的几何比较受脚本运算符优先级影响，已校正脚本，并用已存的前后实测元组逐字段核对。 | [黄灯与红灯证据](out/device-coverage-20261205/word-print-backstage-yellow-red/verification.json) |


### 2026-12-08 Office 打开页命令与同载荷复验

PowerPoint 16.0.14334.21048 x64、适配器 273、144 DPI，通用 Release 包 aaa0b4a8807c / 39ebaa9c4b48 内 Office f64585dd67e8。处理最大化、最小化、还原前，先把三灯同步绘回原标题树，再释放绘制子窗。Ctrl+O 中实点绿灯、黄灯、系统还原和原 Back 通过。再次打开确认新 NetUI 子 HWND 继续使用同一租约。六处稳定读回的旧命令均禁用，撤销恢复 8、9、20、页面和原窗口／客户区几何样式。72 张合成样本中 67 张有窗口轮廓，全部保留三灯。最大化 17/17，前包在 51.125 ms 的缺灯未复现。11 次合并仍限制严格连续验收。回编辑器第 69 帧（267.160 ms）在旧关闭位置仍出现单个方形符号，下一帧消失，来源待定位。双架构 Release 构建、1,414 项大小与 SHA-256、两架构定向 CTest 各 3/3 通过。 [实机证据](out/device-coverage-20261205/powerpoint-open-full-desktop-commands/verification.json)
| PowerPoint 打开页返回方框，273，144 DPI | PowerPoint 16.0.14334.21048 x64、273、144 DPI，通用包 2489073581dc 内 Office f64585dd67e8。Ctrl+O 已显示页 Back 回编辑器时，右侧方框在 218.228 ms 的独立更新帧再次出现。启用已有进程内事件诊断后，第 266.175 ms 的合并帧复现，方框裁片与此前两次 RGB 零差。同一时间轴上 FullpageUIHost 隐藏通知已返回 8.479 ms，旧 NetUI 子窗 9.454 ms 后才进入 WM_NCDESTROY。匹配原生对照未检出同样方框。事件确定了出现窗口，尚未定位绘制来源。实点、重开同租约换绑、撤销和输入桌面恢复均通过。 | [事件、合成帧和像素比对](out/device-coverage-20261205/powerpoint-open-return-glyph-events/verification.json) |

同包 Word、Excel 的 Ctrl+P 均通过绿灯往返、原命令拦截与显式撤销，撤销原标题 RGB 零差。Word 首轮的 51 张普通几何样本中有 4 张未检出三色中的任何实色，整轮含 11 次合并、3 张拒收。Excel 全桌面最大化 17/17、还原 5/5 帧有三灯，含 11 次合并，原只读夹具与测试副本 SHA-256 一致。测试脚本第一次复用时路径未正确重定向，采集启动前覆盖了历史目录中 Word 的 native-print.png 及 Excel 的 native-print.png、print-first.png。旧合成记录与结论保留，本轮图片以各自复验目录为准。 [Word](out/device-coverage-20261205/powerpoint-open-full-desktop-commands/word-regression/verification.json) · [Excel](out/device-coverage-20261205/powerpoint-open-full-desktop-commands/excel-regression/verification.json)

### 2026-12-08 照片标题保留与命令交接

照片 2026.11090.22001.0 x64、适配器 291、144 DPI，通用 Release 包 e3466e65fea2 / 39ebaa9c4b48。1500 px 旧包 aaa0b4a8807c 全屏退出后两次实点均未最大化，追踪记录延迟点击但无派发。当前源码让延迟点击触发单次复核，在保留标题或完成同原生绑定的交接后消费一次。同宽度两轮退出全屏均通过，首次有色帧实点后 26.396、31.591 ms 观察到最大化，均由保留分支各投递一次。两轮约 1.25 秒空闲无新增复核，照片 CPU 分别增加 62.5、109.375 ms。各轮撤销恢复旧命中 8、9、20，测试素材与输入桌面恢复。双架构 Release、1,414 项清单及定向 CTest 各 4/4 通过。 [旧包不足](out/device-coverage-20261205/photos-back-after-editor-resize/verification.json) · [正式包与 90 ms 负例](out/device-coverage-20261205/photos-retained-title-command-dispatch/verification.json) · [157 ms 命中及实点](out/device-coverage-20261205/photos-back-after-resize-hit/verification.json) · [774 px](out/device-coverage-20261205/photos-back-current-deferred-command/verification.json)

同包在编辑页从 1500 缩到 900 px 后实点 Back。90.168 ms 的绿灯实点未触发 XAML 点击或最大化，返回后 27 张可归属帧均有三灯，稳定旧命中 18、18、18。另一轮加命中采样，157.315 ms 的绿灯实点命中 DesktopChildSiteBridge，由同绑定交接在下一次标题复核投递一次并最大化。该轮缩放时观察到旧绘制子窗短暂显示并立即隐藏，样本右边缘未检出亮旧字形。两轮合成分别有 1、10 次合并及 41、3 张拒收，绿灯动画也经过未获三色实色的边缘样本。774 px 单独补采的 Back 绿灯也经换绑分支投递一次，原 Edit 的可访问检查未通过，该轮撤销裁片被同进程窗遮挡。全屏轮继续确认真实绘制子 HWND 销毁及新建，三轮输入 HWND 保持，真实输入替换与早于 150 ms 的 Back 输入连续性待验。 [旧包不足](out/device-coverage-20261205/photos-back-after-editor-resize/verification.json) · [正式包与 90 ms 负例](out/device-coverage-20261205/photos-retained-title-command-dispatch/verification.json) · [157 ms 命中及实点](out/device-coverage-20261205/photos-back-after-resize-hit/verification.json) · [774 px](out/device-coverage-20261205/photos-back-current-deferred-command/verification.json)

在 900 px 的同包独立试次，Back 后 74.869 ms 时绿灯有像素，实点由 InputNonClientPointerSource 接收，未触发 XAML 按钮。25 张留存 Back 裁片均有三灯，整轮 1 次合并、30 张拒收。诊断载荷 e34b930a4fc1 在 79.433 ms 再现相同收件窗及命令失败，已确认全屏退出时同一位置可以缺失直通槽。本轮诊断仅挂查看页工具栏，尚未读到失败 Back 事件送达时原编辑页的直通槽。 [实点收件窗](out/device-coverage-20261205/photos-back-early-pointer-recipient/verification.json) · [诊断对照](out/device-coverage-20261205/photos-back-input-slot-diagnostic/verification.json)

Chrome 150.0.7871.125 x64、265、144 DPI，正式包 e3466e65fea2。F11 退出改用原分辨率 3840×440 顶部条带，GPU 只复制标题可能出现的区域。5 帧中，13.078 与 99.143 ms 的两张单更新均无可识别导航或三灯，154.529 与 167.194 ms 的单更新均有原导航和三灯。与同位置原生核心模板对比，全部五帧的右侧旧三键核心命中为零。89.552 ms 的样本仍合并 2 次更新，严格连续性保持待验。同根窗、同租约、窗口及客户区几何、显式撤销和正常退出通过。 [原分辨率取证](out/device-coverage-20261205/chrome-f11-native-resolution-top-band/verification.json)

- [ ] **照片 Back 直通槽时序。** 诊断载荷 da7c9b5e277f 同时采集编辑页和查看页。Back 后 22.340 ms 的根窗布局通知里，原编辑标题仍是当前标题，三灯可命中，原绑定仍有效。原应用仅发布 1 个直通区，三灯槽缺失且没有其他直通区与其相交。86.648 ms 实点仍落到原输入子窗，未最大化。146.254 ms 的标题卸载通知里，查看页已发布 4 个直通区，其中 2 个与旧三灯槽相交。显式撤销恢复原命中，诊断源码已撤回。 [两页命中实机诊断](out/device-coverage-20261205/photos-back-editor-input-slot/verification.json)

- [ ] **照片 Back 恢复直通槽后复验。** 照片 2026.11090.22001.0 x64、291、144 DPI，正式包 f707146c53f1。在无布局变化的原生布局通知中复用已有校验，仅恢复当前原标题丢失的三灯直通槽。1500→900 px 后两轮 Back 的 84.263、83.330 ms 实点均改由 DesktopChildSiteBridge 接收并送到 XAML 绿灯。第一轮经同原生绑定换绑投递一次并最大化，第二轮的新工具栏先以 toolbar-input-geometry 拒绝，约 15 ms 后才发布匹配区域，原帧的待发命令随之丢失。第二轮 66 张 Back 裁片三灯完整，右侧无亮旧字形，零合并、零拒收，显式撤销恢复旧命中。两轮均保留实际输入 HWND，更换全屏绘制 HWND。1,414 项包清单及 x64 CTest 4/4 通过。 [84 ms 成功](out/device-coverage-20261205/photos-back-restore-input-slot/verification.json) · [83 ms 换绑拒绝](out/device-coverage-20261205/photos-back-restore-input-slot-repeat/verification.json)

- [x] **照片 Back 命令跨标题发布。** 照片 2026.11090.22001.0 x64、291、144 DPI，通用 Release 包 3496658be843 / 39ebaa9c4b48。编辑页从 1500 缩到 900 px 后，两轮 Back 的 87.252、92.610 ms 绿灯实点均命中原 XAML 子窗，保持租约、各投递一次并成功最大化。第一轮复现新工具栏因输入区域尚未发布而拒绝首次挂载，命令由该租约保留，下一次原生绑定匹配后投递。第二轮首次挂载即接住命令。保留既有时效、前台、命令能力、几何与同原生子窗校验，无新增轮询。两轮窗口命令之后分别有 10、8 张动画裁片未读到实色三灯，所有已验的点击前裁片有三灯，右侧亮旧字形 0 帧。两轮各有 9 次合并，分别拒收 3、2 张。全屏退出的实点均通过，绘制子窗确实换绑，原输入子 HWND 保持。撤销恢复 8、9、20，输入桌面恢复。两轮撤销后的稳定裁片均可用，真实输入子 HWND 替换、完整连续动画及跨输出 DPI 待验。约 1.25 秒空闲无新增布局复核，两轮实测应用 CPU 增量为 0、62.5 ms。x64 Release、1,414 项清单和定向 CTest 4/4 通过，沿用 Win32 39ebaa9c4b48 构建。 [首次挂载拒绝后成功](out/device-coverage-20261205/photos-back-command-across-publication/verification.json) · [独立复验](out/device-coverage-20261205/photos-back-command-across-publication-repeat/verification.json)
| 照片窗口化幻灯片，291，144 DPI | 照片 2026.11090.22001.0 x64、291、144 DPI，正式包 3496658be843。实点原幻灯片按钮，在同根窗进入全屏。Esc 后两次均回到原几何和租约，仍处于窗口化幻灯片。采样显示旧按钮可见，原命中 8、9、20，适配器因原标题行无法唯一确认而退出绘制。两次均观察到旧绘制子窗销毁及新子窗创建，输入子窗保持原句柄。补采实点原退出幻灯片按钮后恢复查看工具栏、三灯和旧键抑制，绿灯通过真实点击最大化。显式撤销恢复原命中，宿主正常退出，输入桌面恢复。窗口化幻灯片的布局探针返回 183，未取得树报告，一项辅助进程在退出超时后由夹具终止。该模式的原标题适配及真实输入子窗替换仍待验。 | [窗口化负例](out/device-coverage-20261205/photos-slideshow-window-lifecycle/verification.json) · [退出后恢复](out/device-coverage-20261205/photos-windowed-slideshow-exit/verification.json) |
| 照片窗口化幻灯片原生原标题行，144 DPI | 未接管的同版照片窗口取得两种只读报告。树报告确认原标题占位高度为 0 DIP，正文从 48 DIP 开始，幻灯片返回与播放工具条从 65.3333 DIP 开始。区域报告确认原标题 72 px、左内边距为 0，四个物理左侧点稳定返回 HTCAPTION。两块原交互区域从 y=98 px 开始，三类旧窗控区域都在右侧。网格探针确认现有第 0 行高 48 DIP，第 1 行承载正文，原标题控件占位高度为 0 DIP。已取得复用空白原标题行的几何与输入证据，放置三灯后的命令及切换连续性待验。两次输入桌面均恢复，每次各有一个辅助进程在退出超时后由夹具终止。 | [只读树](out/device-coverage-20261205/photos-native-windowed-slideshow-layout/verification.json) · [输入区域与命中](out/device-coverage-20261205/photos-native-windowed-slideshow-regions/verification.json) · [原网格行高](out/device-coverage-20261205/photos-native-slideshow-grid-probe/verification.json) |
| 照片窗口化幻灯片原位接管，291，144 DPI | 空白网格候选 6c468d516a33 在窗口化幻灯片中隐藏旧键，绿灯实点通过，离开幻灯片后首次绿灯被旧布局校验拒绝。候选 4ec8272c62ae / 39ebaa9c4b48 监听零高原标题占位的尺寸和卸载事件，复用同一原生绑定的事件交接。正式包实测在窗口化幻灯片及回查看页后原位置绿灯均最大化，保留同一租约，实点原退出按钮通过。窗口化幻灯片的非窗控按钮几何和启用状态与原生相同，旧命中 18、18、18。显式撤销恢复 8、9、20。从全屏退出的 31 张同边界帧中 19 张有三灯，第 270.98 ms 的单更新确认旧三键回现。原退出按钮返回的 11 张同边界帧都有三灯，第 130.59 ms 的单更新同时显示旧三键，其余亮样本为原更多按钮。全段 25 次合并、4 张拒收。播放中 1275 ms 的布局检查保持 9，应用 CPU 增量 671.875 ms。两架构构建及 1,414 项清单校验通过，定向 CTest x64 4/4、Win32 3/3。输入桌面恢复，一个辅助进程超时后由夹具终止。完整动画、真实输入子窗替换、其它灯命令和跨输出 DPI 待验。 | [首版交接负例](out/device-coverage-20261205/photos-empty-title-grid-candidate/verification.json) · [正式包与回闪帧](out/device-coverage-20261205/photos-empty-title-grid-handoff/verification.json) |
| 照片幻灯片交接复验，291，144 DPI | 照片 2026.11090.22001.0 x64、291、144 DPI。通用包 4ef3710b7e47 / 39ebaa9c4b48 在同几何和已验证绑定下，继续抑制全屏退出及查看页输入区域发布之间的旧命令。区域变化事件接续绑定，一次性超时用于撤回，未加入窗口状态轮询。全屏退出的 24 张归属边缘帧及原退出按钮返回的 12 张帧都未见旧窗控字形，基线两次回闪本次均未复现。返回查看页 12 张均有三灯，右侧亮簇经裁片核对是原更多按钮。全屏退出早期 11 张标题边缘为空，389.679 ms 首次采到三灯，另有 29 次合并及 6 张拒收，严格全程及首个完整标题帧仍待验。窗口化及回查看页实点绿灯均最大化，查看页旧三键位置真实点击均无窗口命令。显式撤销恢复原命中 8、9、20，输入桌面恢复。全屏的绘制子窗换绑，输入子窗保持原句柄。900 px 编辑页到 Back 后 80.008 ms 的绿灯实点经交接触发最大化，保持租约，撤销稳定裁片因同进程窗口遮挡拒收。播放期间 1272 ms 布局计数保持 10，应用 CPU 增量 562.5 ms。单独原生播放样本 1286 ms、1437.5 ms CPU，采于构建期间，无法用于量化接管开销。x64 Release、4 项定向 CTest、1,414 项清单核对通过，Win32 19 项载荷与上轮逐项一致。初次复验的全屏 UIA 读取使采集达到 400 条上限，随后去掉该读取完成复验。各轮隔离输入桌面已恢复，照片辅助进程由夹具在超时后终止。 | [定向复验](out/device-coverage-20261205/photos-caption-publication-final-complete/verification.json) · [900 px Back](out/device-coverage-20261205/photos-caption-publication-back-regression/verification.json) · [首个候选](out/device-coverage-20261205/photos-caption-publication-handoff/verification.json) · [采集上限](out/device-coverage-20261205/photos-caption-publication-final/verification.json) · [原生资源](out/device-coverage-20261205/photos-native-slideshow-playing-resources/verification.json) |
| 照片真实输入子窗替换归属 | 补核 96 个照片用例的 192 份现有事件日志。69 个用例有同根窗旧绘制子窗销毁和新绘制子窗建立。没有归属到 InputNonClientPointerSource 的事件。473 条未分类销毁均未匹配同用例同 PID 已见的输入 HWND。已报丢失计数为零，跨进程回调仍可能来不及读取短命子窗的类名。真实输入子窗替换继续缺少可触发的同根窗用例。 | [事件复核](out/device-coverage-20261205/photos-input-replacement-event-audit.json) |

- [ ] **命令提示符的经典控制台。** cmd.exe、conhost.exe 10.0.28000.2113 x64、144 DPI，正式包 3496658be843。默认 CREATE_NEW_CONSOLE 未在活动隔离桌面取得可归属的可见根窗，测试进程由夹具清理。显式启动 conhost 后，WindowStyleHost 接管 ConsoleWindowClass，绘制进程加载包内载荷，适配器 1。原标题行左侧三灯有色，右侧旧键亮像素 15、78、33→0、0、0，实点旧位置无动作。实点绿灯最大化还原、黄灯最小化及系统还原通过。显式撤销恢复原标题裁片 RGB 零差、窗口与客户区几何、样式和原命中 2、2、20。含文字的 400×96 客户区裁片在接管及撤销后均零差。应用和宿主正常退出，输入桌面恢复。接管时原左侧系统菜单图标消失，角色仍待修。默认宿主、红灯实点、严格首帧和跨 DPI 待验。 [默认启动](out/device-coverage-20261205/command-prompt-default-console-owner/verification.json) · [经典宿主实点与像素](out/device-coverage-20261205/command-prompt-classic-caption-restore/verification.json)
| 经典控制台系统菜单候选，144 DPI | 经典控制台 conhost 10.0.28000.2113 x64、144 DPI。候选包 074373d14291 / 88e7445f5e7b 复用现有合成标题与系统菜单路径。接管时原位置命中 3，真实点击打开该窗口的系统菜单，图标像素向左偏移 7 px，右侧旧命令实点被拦截，绿灯真实最大化及还原通过。还原后第 47 阶段未能确认 DWM 旧命令仍被隐藏，回退恢复整组原控件，三灯中心为空，黄灯无法继续验收。显式撤销恢复窗口与客户区几何、样式、原命中和原标题 RGB 零差，接管的 400×96 正文裁片 RGB 零差，撤销后同一裁片有 72 个差异像素。两架构 Release 构建和 1,414 项 SHA-256 核对通过，应用与宿主正常退出，输入桌面恢复。该候选已撤回，正式路径仍缺系统菜单图标。 | [失败候选与实点](out/device-coverage-20261205/command-prompt-classic-preserve-system-menu/verification.json) |
