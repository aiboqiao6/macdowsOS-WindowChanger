# Electron 原标题栏验证

测试使用独立 Electron 运行时和独立用户目录。宿主在自己的本地页面中导入正式的 DOM 模块，渲染进程保留沙箱和上下文隔离。

## 可选标题文字与纯操作行

用 esbuild 将 react-label.js 打包为 out/electron05/react-actions.mjs，保留外部导入 ./electron-local-overlay.mjs。非活动桌面运行 `local-overlay.cjs --react-actions`，加 `--packaged-title` 验证打包页。三级窗口各六组，覆盖单键、工具组、文字切换、方向、缩放、选区、焦点、标记撤销、命令权限和重载。输出 react-actions.json、actions-packaged.json 和 react-actions-{3,2,1}.png。

## 单行裁切与可滚动标签

在非活动桌面运行 `local-overlay.cjs --clipped-tabs`，再加 `--packaged-title` 验证打包页。两种来源各测三种窗口，覆盖 2 至 30 个标签、焦点、首尾滚动、方向与缩放变化、切换到三列网格并返回、过宽工具拒绝、重载和命令撤销。输出 clipped-tabs.json、clipped-packaged.json 和 clipped-tabs-{3,2,1}.png。测试用位置读数核对可见性，布局由原 Flex 行完成。

## 双重预留的三列标题

在非活动桌面运行 `local-overlay.cjs --double-overlay`，再加 `--packaged-title` 验证打包页。三种窗口各五组，包含 80% 下工具栏独立反向缩放、175% 下循环小数宽度、方向切换、控件焦点、内容填入、宽度变化、重建、重载、原命令和卸载。输出 double-overlay.json、double-packaged.json 和 double-overlay-{3,2,1}.png。实际坐标仅由测试读取。

## 原生模态父子标题

在非活动桌面运行 `local-overlay.cjs --modal-title`。测试主窗、模态所属窗和嵌套工具窗，检查显式禁用与恢复、窗口关闭否决、标题重建、仅更新直属父窗、隐藏和重开、最小化往返、旧命令拒绝和撤销。输出到 out/electron05/modal-title.json。

## 内嵌对称三列标题

用非活动桌面的 Electron 运行 `local-overlay.cjs --balanced-overlay`。主窗、所属窗和嵌套工具窗共 12 组方向、反向排列和缩放组合。检查首次显示、业务控件居中、选区、窄窗让位、工具区替换、无效布局交还、重载、原命令和卸载。结果与预览保存在 out/electron05/balanced-overlay.json 和 balanced-overlay.png。仅测试读取位置。

## 隐藏窗口退出全屏

非活动桌面下运行 `local-overlay.cjs --full-screen-title`，输出到 out/electron05/full-screen-title.json。核对构造时全屏或自助终端模式、主窗和两层子窗、首次显示前退出或撤回、隐藏重载、隐藏否决、最大化恢复、退出回调重入、原关闭命令、过期提交和卸载。检查 isVisible 和 show 事件两项，部分 Windows 原生还原没有 show 事件。

## 可信主文档片段路由

隔离桌面运行 `local-overlay.cjs --route-title`，自有协议另加 `--packaged-title`。检查首次显示前换页、原灯组复用、历史前进与返回、权限、重载、隐藏与最小化、不同查询与未授权片段、默认严格模式、回调释放。记录在 out/electron05/routes-file.json 和 routes-packaged.json。

## 可信主文档自行刷新

非活动桌面运行 `local-overlay.cjs --renderer-reload`。添加 `--packaged-title` 可选本地打包协议。核对三键可见主窗、双键隐藏所属窗、单键最小化嵌套窗、页面发起重载、导航否决、不同查询或打包来源交还、嵌入文档与回调释放。单独使用 `--startup-reload` 核对首次 reveal 前来自页面、主进程的重载和取消，只允许最终页面显示一次。结果位于 out/electron05 的 renderer-reload.json、renderer-packaged.json、startup-reload.json。

## 并列业务区原生叠加标题

在隔离桌面用独立 Electron 启动 `local-overlay.cjs --parallel-overlay`。读取 `out/electron05/parallel-overlay.json`。主窗、所属窗、嵌套窗各覆盖三种横排、镜像、两侧工具区增减与布局反转、缩放、业务选区、命令、重建、无效布局交还、重载与卸载。只在测试中读取边界核验左侧位置和重叠。

## 分栏标题及滑动标题

在 demos/window-styler 目录运行。$archive 指向原 ASAR。只提取本地布局规则，页面保留原层级，品牌图使用同宽高的空图像。滑动页使用铺满窗口的独立外壳，模拟单层提示容器及直接按钮。窗口命令只发送给隔离测试进程。

```powershell
$fixture = (Resolve-Path research/electron-fixture).Path
$electron = (Resolve-Path out/electron-kit/37.3.1/electron.exe).Path
foreach ($kind in 'split','sliding') {
    $options = @()
    if ($kind -eq 'sliding') { $options += '--sliding' }
    $css = "out/electron-kit/installed-$kind.css"
    python -B research/electron-fixture/prepare-split.py $archive $css @options
    if ($LASTEXITCODE) { throw 'CSS extraction failed' }
    & ../../out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe --inactive --timeout-ms 23000 --startup-desktop $electron $fixture "--css=$((Resolve-Path $css).Path)" "--$kind-title"
}
```

## 浮窗原行的链接图标

从插件的 float-window-renderer 目录取 renderer.css 作为 $source。只复制九条布局规则，应用脚本不执行。沿用上文的 $fixture 和 $electron。

```powershell
$css = 'out/electron-kit/installed-floating.css'
python -B research/electron-fixture/prepare-floating.py $source $css
if ($LASTEXITCODE) { throw 'CSS extraction failed' }
& ../../out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe --inactive --timeout-ms 23000 --startup-desktop $electron $fixture "--css=$((Resolve-Path $css).Path)" --floating-title
```

## 安装版工作台

在下面命令的程序路径后加 --siblings 可用空白编辑器验证同时打开两个子窗、关闭其一、重开和三窗共同交还。--branches 单独检查主窗分栏类名往返、同级容器竞争、临时首项和普通样式变化。测试拦截绿灯转发。四种打断应各转发零次，普通样式变化应保留原灯并转发一次。两个选项分别使用新目录。

在下例的程序路径参数后追加 `--roots`，可检查独立编辑窗的同级容器延迟声明 application、角色撤回又恢复、替换根容器后再声明角色以及原容器复位。仅在新建的空白子窗中变更页面，测试监听器会拦下旧绿灯的转发。记录应包含 `late duplicate` 的 `returned=true`、`application role changes` 的 `fired=0` 和 `ownerStable=true`，以及最后的 `passed=true`。此模式与 `--reload` 分开运行。

从 `demos/window-styler` 运行。安装版程序和工作台资源只读使用。测试创建空白配置、独立扩展目录和一条场景快捷键。默认场景包含菜单、搜索选区、镜像、主窗和独立空白编辑窗、命令隔离及交还。需要核对最小化、整页重载和关闭时，在最后一个参数后加 `--reload`，另用新目录。最小化后的恢复由测试脚本在专用桌面按新进程的唯一最小化窗口请求，只用于没有操作员的隔离桌面。

```powershell
$run = New-Item -ItemType Directory -Path "out/electron-kit/installed-$([guid]::NewGuid().ToString('N'))"
$runner = (Resolve-Path ../../out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe).Path
$script = (Resolve-Path research/electron-fixture/installed-workbench.mjs).Path
$node = (Get-Command node.exe).Source
Push-Location $run.FullName
try {
    & $runner --inactive --timeout-ms 30000 --startup-desktop $node $script 'C:\Program Files\Microsoft VS Code\Code.exe' *> desktop.log
    Get-Content events.jsonl
} finally { Pop-Location }
```

检查 events.jsonl 最后一项的 passed 和 desktop.log 中的退出码。测试脚本通过同一启动工具安装正式模块，另加渲染回调和事件记录。测试终端、数据收集和合成输入不随运行包交付。渲染回调不等同于桌面合成画面。

## 本机工作台资源副本

`check-workbench.ps1` 要求独立 Electron 版本与工作台 package.json 的声明一致。它在非活动桌面使用一次性程序副本、空白配置和单独的扩展目录。测试配置使用自绘标题和自绘控制组，关闭第三方扩展、遥测与更新。实际安装文件和用户配置保持原状。每个场景只在需要覆盖对应变化时单独运行。

```powershell
$fixture = @{
    Application = 'C:\Program Files\Microsoft VS Code\resources\app'
    Runtime = (Resolve-Path out/electron-kit/37.3.1/electron.exe).Path
    Runner = (Resolve-Path ../../out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe).Path
}
./research/electron-fixture/check-workbench.ps1 @fixture -Inspect
./research/electron-fixture/check-workbench.ps1 @fixture
./research/electron-fixture/check-workbench.ps1 @fixture -Refresh
./research/electron-fixture/check-workbench.ps1 @fixture -Frames
./research/electron-fixture/check-workbench.ps1 @fixture -Auxiliary
./research/electron-fixture/check-workbench.ps1 @fixture -Auxiliary -Frames
```

- 主窗在本地副本 HTML 入口导入 `installWorkbenchTitleLayout()`。原框架创建工作台、分栏、搜索、菜单和窗口命令。`-Inspect` 只记录原有标题结构。默认场景检查搜索选区、菜单和原生命令。隔离桌面无法由操作员恢复最小化窗口，测试主进程会代为恢复一次。
- `-Refresh` 使用浅色配置，检查首个标题渲染回调、镜像、根分栏先插入再设置类名、竞争根节点出现时的旧点击、恢复唯一匹配、撤销和整页重载。另用临时样式表修改菜单的排列优先级，在正向和镜像下分别加入有独立顺序的行首与行尾装饰。记录首个渲染回调的灯组左缘、原键状态和点击命中。抓图在渲染回调之后完成，包含原始窗口按钮恢复画面。
- `-Frames` 在工作台副本检查初始接管、仅用 CSSOM 更新菜单和两侧装饰、镜像、换回常规排列、分栏拆装、撤销和重新接管。原控制组只改背景色，用撤销阶段校准可见性。空白编辑区的色块标明阶段及序号，不依赖标题是否存在。测试进程通过 `beginFrameSubscription` 检查标记区间内收到的每一帧，记录灯色、面积、中心及原组颜色，保留各阶段首张标题图片。合成器可合并帧或重复交付，核对每阶段至少两个不同序号、顺序、逐帧结果及阶段结束时原组和三处命中。此项覆盖 WebContents 交付的画面，桌面合成与实体输入需另验。交付模块不包含订阅和色块。
- `-Auxiliary` 在临时用户目录为新建空白编辑窗命令配置快捷键。仅在这一场景中，程序副本的子标题工厂增加一处原容器交接，主窗调用 `installAuxiliaryWorkbenchTitleLayout(container)`。测试原紧凑模式按钮往返、子窗最大化与还原、撤销重绑、子窗关闭和主窗命令隔离。核对三键由主窗创建并归入子窗文档，直接点击两窗的六个隐藏控制都不会到达原处理器。仅在子窗中加入和移除主题装饰，验证镜像与恢复期间原灯组、命中、主窗顺序和命令隔离。原脚本和临时脚本各自的摘要均保存在 manifest.json。子窗的脚本策略保持原样。
- `-Auxiliary -Frames` 仅订阅独立子窗。由子窗原紧凑模式按钮进入紧凑标题，改写子窗自己的样式表并切换镜像，然后用原按钮恢复搜索栏。检查撤销、重新接管和子窗关闭。逐帧证据须来自先关闭的子窗，主窗在各阶段保持原灯组，不能收到任何窗口命令。
- 每次记录写入 `out/electron-kit/workbench-时间戳`。用 `./research/electron-fixture/verify-workbench.ps1 -Run $run` 可直接核对已有日志和截图回执。测试通过合成的 DOM 事件调用原处理器。窗口生命周期来自独立 Electron 进程，截图来自 WebContents。未核对实体鼠标拖动、连续桌面合成画面及正式安装版自动加载。

## 独立样式样本

下列样本只读取本机已安装框架的样式表。标题结构和点击命令由测试宿主提供。

在 `demos/window-styler` 目录中运行以下命令，按本机环境指定样式表与运行时。使用非活动隔离桌面，运行期间无需切换输入桌面。

```powershell
$css = 'C:\Program Files\Microsoft VS Code\resources\app\out\vs\workbench\workbench.desktop.main.css'
$electron = (Resolve-Path out/electron-kit/37.3.1/electron.exe).Path
& ../../out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe --inactive --timeout-ms 23000 --startup-desktop $electron (Resolve-Path research/electron-fixture).Path "--css=$css"
```

结果位于 `out/electron-kit/layout-*/layout.json`。记录首次有标题的渲染回调、镜像、样式、按钮能力、原命令次数、主窗和所属子窗、模板重建、页面重新加载、撤销和 500 毫秒静置写入次数。坐标只在测试中断言左缘和命中目标。旧版测试的覆盖层和定时读取命令文件已移除。此处不能证明已安装的程序会自动加载模块，也不覆盖桌面合成帧。

## 标签标题

`prepare-tabs.py` 只从指定的本机 ASAR 读取已知标签标题的六条布局规则，保留尺寸、排版和拖动属性，省略图片、配色、脚本和正文。对应的 HTML、命令引用与事件由测试宿主提供。将 `$archive` 设为带有该模板的本机 ASAR 文件。运行目录与上文相同。

```powershell
python -X utf8 research/electron-fixture/prepare-tabs.py $archive out/electron-kit/installed-tabs.css
$css = (Resolve-Path out/electron-kit/installed-tabs.css).Path
& ../../out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe --inactive --timeout-ms 23000 --startup-desktop $electron (Resolve-Path research/electron-fixture).Path "--css=$css" --tab-title
```

为上述标签场景加上 `--focus-handoff` 时，只检查原键失焦回调中的撤销和重建。等待独立页面获得焦点后，依次验证撤销、回调内主动刷新和直接替换标题。最后一种情况在返回事件循环前核对新标题。这个检查不触发窗口命令。

核对菜单与命令组仍是原首尾项，灯组按 Flex 排序在左缘，标签内的关闭操作不会关闭窗口。另在同一次更新里换掉关闭键或加入嵌套帮助键。前者仍受保护，后者在变更通知前就能执行。鼠标与空格按住期间临时停用整个标题，旧点击失效。仅停用同级菜单时，当前点击仍有效。

在独立渲染进程里通过 Electron 的 `sendInputEvent` 向已显示的测试窗口发送鼠标和空格输入，不移动系统指针。仅用实测按钮边界确定测试输入的命中点。红灯按住期间依次覆盖关闭能力撤回和恢复、同步刷新、镜像、模态框打开关闭、原生最大化和还原。临时拦截原命令，分别记录浏览器交付的点击和收到的窗口命令。旧点击应转发零次，正常鼠标与空格各一次。更改标签文字时保留合法点击。报告包括 DOM 模块的 SHA-256。

页面通过自定义属性切换布局，原命令通过自定义属性暂时拒绝输入。等待初次尺寸通知结束后，单独改变菜单优先级，再为伪元素设置正向和镜像顺序。`press.edge` 记录每次变换的元素顺序和实测左缘，`press.priority` 记录按住红灯期间菜单换序又恢复的旧点击。主窗核对按住红灯期间的反转和恢复，以及同一轮停用和恢复后松开空格。所属窗口核对唯一红灯的左缘和命令身份。外部主题样式表反转布局后，核对加载、移除时的物理左缘、按钮与输入选区。标签文字和文档标题变化无需解析窗口命令，450 毫秒静置时记录解析调用与节点写入。工作台样式产生的不足一个物理像素的偏差保存在 `edgeOffsets` 中。

## Electron 块级对话框标题

`prepare-dialog.py` 从共享和对话框的两份 CSS 提取布局规则。`$shared` 和 `$renderer` 分别指向这两份本机样式文件。测试页面自建原生窗口、标题和关闭命令，仅加载筛选后的布局样式。保留沙箱和上下文隔离。

```powershell
python -B -X utf8 research/electron-fixture/prepare-dialog.py $shared $renderer out/electron-kit/installed-dialog.css
$css = (Resolve-Path out/electron-kit/installed-dialog.css).Path
& ../../out/title-layout-current-x64/Release/IsolatedDesktopRunner.exe --inactive --timeout-ms 23000 --startup-desktop $electron (Resolve-Path research/electron-fixture).Path "--css=$css" --dialog-title
```

检查带居中文字的主窗、无文字的所属窗和重载。记录首个布局回调、物理左缘命中、原链接禁用、焦点、镜像、换肤、窄边栏、回调交接、页脚、静置及恢复。直接点击隐藏链接及图标、换链接与整行克隆后立即点击都不应导航或关闭。撤销后链接恢复。实际安装程序的拖动和连续合成帧需要另行核验。

## 同步提交与首次显示

在 demos/window-styler 下以独立桌面运行 commit-main.cjs 和 commit-owned.cjs。kit 是 Electron 37.3.1 及已提取的 installed-*.css 目录。主测试在创建时禁止 DOM 和尺寸观察器，辅助测试覆盖 opener 跨文档创建、首次零宽视口及根节点深拷贝。结果保存在 out/electron05 下。

```powershell
$kit = (Resolve-Path out/electron-kit).Path
$css = 'C:/Program Files/Microsoft VS Code/resources/app/out/vs/workbench/workbench.desktop.main.css'
foreach ($entry in 'commit-main.cjs','commit-owned.cjs') {
    & ./out/vs-x64/Release/IsolatedDesktopRunner.exe --inactive --timeout-ms 35000 --startup-desktop "$kit/37.3.1/electron.exe" (Resolve-Path "research/electron-fixture/$entry").Path "--kit=$kit" "--workbench=$css"
    if ($LASTEXITCODE) { throw "Failed $entry" }
}
```


### 命名网格与原生叠加层的回退宽度

在非活动桌面运行独立 Electron 和 `local-overlay.cjs --named-overlay` 或 `local-overlay.cjs --reserved-overlay`。前者检查命名区域、中文名称、视觉顺序、样式优先级、过期点击与跨行撤销。后者检查原生键撤销后回退宽度的接管、更新、克隆、样式撤销及与命名网格的组合。结果在 out/electron05 下的同名 JSON，三种键数各有一张 PNG。窗口边界只用于断言。

### React 直接标题与两侧操作

在 React 19.2.3、react-dom 19.2.3、esbuild 0.27.2 环境中从 demos/window-styler 运行以下命令。可用 NODE_PATH 指向独立测试环境的 node_modules。

```powershell
esbuild research/electron-fixture/react-label.js --bundle --format=esm --external:./electron-local-overlay.mjs --outfile=out/electron05/react-label.mjs
```

在非活动测试桌面上用独立 Electron 启动 local-overlay.cjs，传 --react-label。追加 --packaged-title 可测试本地可信协议。报告为 out/electron05/react-label.json 和 react-label-packaged.json。每次测试三层窗口，各有七种布局。检查双重宽度约束、原始缩放、截断、触发业务命令、输入框选区、灯组焦点、主题、镜像、重建、重载、拒绝无效布局、权限与撤销。仅在测试中关闭后台节流，等待两次帧回调后验证截图背景。

### 双侧测量网格与鼠标穿透

对 local-overlay.cjs 传入 --shell-grid，追加 --packaged-title 可使用打包协议。测试用例由 shell-grid.mjs 生成，使用非活动桌面，禁止 DOM 观察器。主窗、子窗、工具窗各验证五种方向、缩放和侧栏组合，核对灯组与原按钮的实际命中、输入选区、标题重载、更换网格和关闭否决。非空悬浮层、横向偏移、错误网格、超宽工具区或脱离布局的中央栏应退出接管，恢复后可再次使用。报告在 out/electron05/shell-grid.json 和 shell-packaged.json。实际坐标仅供测试断言使用。

### 语义标题切换

使用 esbuild 打包 `react-label.js` 至 `out/electron05/react-label.mjs`，保留外部模块 `./electron-local-overlay.mjs`。在非活动桌面运行 `local-overlay.cjs --react-label`。每种窗口验证九种布局，包括普通文本切换至 ARIA heading、四级标题再切回。检查键盘焦点、输入选区、业务命令、灯组身份、方向、缩放和卸载，拒绝没有标题语义的普通 div。
