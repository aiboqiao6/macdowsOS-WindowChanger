# Visual Studio original WPF title layout research

The prototype reserves the leading column in the title host's existing shared-size Grid. It leaves the five original layers under the same Grid. The caption lights use the installed Visual Studio button type and retain the original buttons' routed commands, parameters, and targets. The lease suppresses the existing group after placing the lights and restores it on detach.

The layout fixture runs without Visual Studio. The refresh-policy check uses installed Visual Studio controls without opening an IDE or moving the pointer. It verifies that ordinary local values survive detach and reattach, and that hidden or disabled caption groups stay untouched. The refresh-layers check replaces a menu grid and restyles the original title without replacing its children. It checks the first render after each change and the layout after detach. The native-input fixture loads the installed Visual Studio WPF types into a dedicated window and sends real pointer events on an isolated desktop. Its command bindings record delivery and parameters. The fixture owns the sole window it opens and modifies.

Use the existing Release build of IsolatedDesktopRunner and an installed Visual Studio 2022 IDE directory. From the repository root, build and run the fixtures as follows.

```powershell
$project = './demos/window-styler/research/visual-studio-title/LayoutFixture.csproj'
$out = './demos/window-styler/out/vs-title-original-layout-inspection/layout-build'
dotnet build $project -c Release --artifacts-path $out
$fixture = "$out/bin/LayoutFixture/release/LayoutFixture.exe"
& $fixture
& $fixture --refresh-policy '<absolute Visual Studio Common7/IDE directory>'
& $fixture --refresh-layers '<absolute Visual Studio Common7/IDE directory>'
& ./demos/window-styler/out/vs-x64/Release/IsolatedDesktopRunner.exe --active --timeout-ms 30000 $fixture '<absolute Visual Studio Common7/IDE directory>'
```

Use `check-floating.ps1 -Release <Release directory> -Ide <Common7/IDE directory> -Case QueuedLifecycle` to request restoration while the original floating button is being suppressed after a template change. The fixture checks the registration during the edit and verifies that the restored frame, original input and editor survive the handoff.

## Main window commands and maximized bounds

Use the packaged .NET 8 bridge to check pending UI Automation requests against the installed PlatformUI controls. The fixture supplies a five-layer title template and a local command counter. It checks changes to the command, target, parameter, hit role and button identity, including a command with the same name as the framework command. It also checks restoration while an update is pending. A native disable and re-enable within a single dispatcher turn must discard a queued invocation and leave the replacement usable.

```powershell
$release = (Resolve-Path './out/title-layout-current-x64/Release').Path
$match = Select-String -LiteralPath "$release/adapters.ini" -Pattern '^File=MacdowsVisualStudioTitle-([0-9a-f]{12})-release\.dll$'
$revision = $match.Matches[0].Groups[1].Value
$bridge = "$release/MacdowsVsTitleCore-$revision.dll"
$ide = 'C:/Program Files/Microsoft Visual Studio/2022/Community/Common7/IDE'
& "$release/IsolatedDesktopRunner.exe" --inactive --timeout-ms 11500 --startup-desktop (Resolve-Path $fixture).Path --refresh-commands $ide $bridge
& ./demos/window-styler/research/installed-platformui/check.ps1 -Release $release -Ide $ide -MainInput
```

The second check starts a separate IDE with an empty solution on an inactive desktop. It compares the same window before attachment, after each state transition and after removal. The test reads native hits using the positions reported by UI Automation. The runtime leaves button placement to the original Grid. The controller is scoped to the test PID. The report includes a quiet interval and hashes of the .NET Framework bridge, native adapter and test controller.

## Research runtime

The standalone CMake target builds a native adapter and .NET Framework 4.8 and .NET 8 bridges. It uses the existing WPF native shim. The managed entry matches PlatformUI title templates, updates through WPF layout events, and restores its changes on detach or owner exit.

Build with the Visual Studio generator and x64 architecture. In a scratch WindowChanger runtime, copy the three DLLs from the research build's Release output and register the native DLL as adapter 282 with ExistingTitle=1, ClassPrefix=HwndWrapper[, and RequiredModules=clr.dll. The managed probe checks the Visual Studio WPF assemblies because installed builds can load NGen images. The x64 build with WpfTitleLayout packages this adapter as ID 282. Its registry checks for the ViewManager or Shell.UI.Internal module, including NGen images. The managed probe then checks the actual title structure. Installed IDE acceptance includes title updates, theme and frame changes, native button input, and detach.

Build 678f0ffa7e34 attached to an isolated Visual Studio 2022 experimental instance. The native green button maximized and restored the IDE. Owner exit restored all three original controls. See the [installed IDE result](../../out/vs-title-original-layout-inspection/installed-ide-adapter-diagnostics/result.json).

The same build opened the original File menu by pointer and dismissed it with Escape. The IDE full-screen shortcut hid the title lights, and the same lease restored the leading lights after exiting full screen. Both the attach worker and architecture host recorded 0 ms CPU time over a six-second idle sample. The earlier IDE sample included startup work. See the [menu, full-screen and idle result](../../out/vs-title-original-layout-inspection/installed-ide-menu-fullscreen-idle/result.json).

The IDE also changed its own title during the lease from “Empty - Microsoft Visual Studio” to “Microsoft Visual Studio”. The title style bits changed with the IDE update, while the adapter kept the leading lights at 126 pixels and the original controls suppressed.

A DTE attempt reached the isolated IDE automation object, but PowerShell COM parameterized-property invocation failed before changing Environment/General/ColorTheme. It is retained as a diagnostic result rather than theme evidence.

The IDE's original Tools → Theme menu changed Dark → Blue → Dark by pointer. The menu checkmarks and title screenshots confirmed each theme. The same lease retained the 126-pixel leading group, the original buttons stayed hidden and disabled, and the window style bits held. The restored leading crop matches the starting crop pixel for pixel. The captures cover the settled title after each change. See the [theme result](../../out/vs-title-original-layout-inspection/installed-ide-theme-menu/result.json).

Build 0f06a2e652cc also listens for the original caption buttons unloading. An app can replace a button in the collapsed group without triggering a window layout update. The native-input fixture replaced the original maximize button in that group and checked that the same light delivered the replacement's command parameter by mouse. The original group stayed suppressed until detach. See the [targeted fixture result](../../out/vs-title-original-layout-inspection/layout-refresh-build/native-refresh-final.txt).

The x64 Release candidate with adapter 282 attached to a separate installed Visual Studio 2022 instance through the packaged WindowInjector. Native green clicks completed maximize and restore. The packaged detach command restored all three original buttons. This check started with the IDE already visible. See the [packaged runtime result](../../out/vs-title-original-layout-inspection/official-package-apply-admin/result.json).

The packaged candidate was checked with the system minimize/maximize animations enabled. Desktop Duplication captured 16 title strips in each direction. The lights moved, scaled, and blended with the title in the samples. No separate flash of the original controls was visible. Two samples in each direction accumulated multiple desktop updates. The packaged injector and host each recorded 0 ms of CPU time in the separate eight-second idle sample on the same restored IDE window. See the [animation and idle results](../../out/vs-title-original-layout-inspection/official-package-animation-crops/verification-summary.json).

The packaged b7a350227d6c adapter retained the same leading lights after the IDE closed the test solution. Desktop Duplication captured 13 title strips, including two samples with accumulated updates. The original Tools → Theme menu switched from Dark to Blue in a separate run with the test solution still open. All nine sampled title strips had the three lights and each represented one desktop update. The menu restored Dark and the packaged detach command restored the three original buttons. See the [title analysis](../../out/vs-title-original-layout-inspection/official-package-application-refresh/title-updates-analysis.json) and [theme analysis](../../out/vs-title-original-layout-inspection/official-package-theme-refresh/theme-updates-analysis.json).

Two process-scoped startup observations used the packaged controller on a new IDE process. In both runs it attempted to attach on the hidden main HWND's creation event. The adapter diagnostic declined because it could not identify the expected WPF root at that point. The first show kept the original controls. The production desktop-wide startup path remains unverified. See the [scoped startup result](../../out/vs-title-original-layout-inspection/official-package-natural-start-trace/scope-summary.json).

The next packaged candidate registers a one-shot check at WM_WINDOWPOSCHANGING with SWP_SHOWWINDOW when creation occurred before the IDE has its WPF root. The target thread checks the original layout while the window is still hidden. The process-scoped installed IDE run had the adapter and before-show marker at its first SHOW event. The first captured complete title strip had all three lights, and both the unmodified IDE and the adapted IDE presented white background samples before the title. The first complete adapted strip accumulated two updates. The normal owner shutdown restored the lease. See the [startup result](../../out/vs-title-original-layout-inspection/official-package-before-show/result.json) and [unmodified baseline](../../out/vs-title-original-layout-inspection/official-package-before-show-baseline/ide-baseline-analysis.json).

In a desktop-wide isolated test, the packaged controller started before the IDE and had no PID filter. Synchronous hook registration returned 126. The event-driven fallback still completed before the first SHOW event. The first complete sampled title strip contained all three lights and represented one update. In a separate cancellation check, controller exit cleared a pending request while the same main HWND was still hidden. Its first show retained all three working original buttons. See the [desktop-wide test](../../out/vs-title-original-layout-inspection/official-package-desktop-start/result.json) and [cancellation test](../../out/vs-title-original-layout-inspection/official-package-pending-cancel-winevent/result.json).

## Floating views

Run `./check-floating.ps1 -Release $release -Ide $ide -Case Lifecycle` with the x64 Release directory and the local Common7/IDE directory. This loads the selected managed bridge and the installed ViewManager controls on an inactive desktop. The host supplies the view and command handlers. It changes from a group title to a single ViewFrame and back. Use `Group` or `View` for independent controller startup checks. The fixture never loads the adapter itself in those modes.

`Themed` tests controller startup and `ThemedLifecycle` checks the layout implementation in the fixture. Both require the reviewed local XAML export of `styles/viewheaderstyle.baml` from the installed Shell.Styles assembly via `-HeaderDictionary`. The fixture checks its SHA-256 before parsing. The original ViewFrame dictionary is loaded from the installed assembly. The header fixture uses resource names in place of IDE service strings and omits the private corner clip converter. For the interaction test the host supplies a menu command and its transparent brush. HideView and ToggleMaximizeRestoreWindow retain the framework commands. These checks do not cover a running IDE or its services.

The floating tab-group checks use the installed TabGroup, TabGroupControl and View types with two visible views. `Tabs` and `ThemedTabs` check startup. `TabsLifecycle` and `ThemedTabsLifecycle` select the second view, mirror the window, invoke the red action and check that only the first view remains visible. The framework switches its command parameter back to that first view. Both themed cases use the same reviewed header dictionary as the single-view checks.

Add `-PendingTab` to either tab lifecycle case to queue a UI Automation invocation on the first view immediately before selecting the second. The old red button loses its command synchronously. The dispatcher coalesces changes to the original command, parameter and target and replaces only the red button in its existing parent before layout. The test checks that neither view receives the queued action, the original button stays suppressed, and a fresh invocation reaches the new view exactly once. The themed row retains its green button and the basic row retains its pin.

## Installed shell on an inactive desktop

From the window-styler directory run `./research/installed-platformui/check.ps1 -Release $release -Ide $ide` with the x64 Release and installed Common7/IDE directories. Add `-OriginalMenu` for a separate unmodified menu baseline. The check uses the dedicated WindowChangerLayoutLab profile, an empty disposable solution and the IDE instance registered for the new process ID. It verifies the solution and main HWND before modifying the test Output view. An existing instance using the same test profile prevents startup.

The installed Shell.Styles template adds a TitleBarContainer, ContentBorder and a content wrapper. The visible outer row has a system menu, text and three window actions. On transition to a single view, the whole container collapses and the active title moves to a ViewHeader. Its nested borders contain the drag texture and text in one cell. The adapter inserts an Auto column at the physical left and preserves the existing column objects and command parameters. A hidden minimize action remains hidden.

The [installed check](../../out/vs-title-original-layout-inspection/floating/Installed-20261213-030538/desktop.log) covered floating, maximize/restore, hiding and reopening the view, Dock through the original dropdown, refloating and detach. [One rendering callback per HWND](../../out/vs-title-original-layout-inspection/floating/Installed-20261213-030538/adapter.log) sampled the active title with suppressed originals. Only the diagnostic environment enables this sample. The [unmodified menu check](../../out/vs-title-original-layout-inspection/floating/Installed-20261213-030507/desktop.log) also observed a visible popup HWND immediately after the automation command returned the tool to its dock. These tests do not establish visual popup dismissal or every desktop compositor frame.

Run [the installed check](../installed-platformui/check.ps1) with -Release, -Ide and -Tabs to exercise the release assembly in the dedicated WindowChangerLayoutLab profile. The [two-tool case](../../out/vs-title-original-layout-inspection/floating/Installed-20261213-042807/desktop.log) switches between the two selected views, hides one and checks the remaining menu and restored controls. The layout accepts one additional full-width Content slot and a bottom tab strip sharing its row with the shell border texture.

Use -TraceTabs, -Theme or -Mirror separately to collect the first WPF render after title, theme or direction changes. These modes link a test observer into a private copy of the runtime. The release assembly does not include the observer.

Run the installed check with `-QueuedTool` to keep the main title attached while restoring only the floating Output tool. The check pauses discovery in the lab process, exchanges the two registrations to reject stale requests, exercises maximize and restore, and checks the UI Automation and MSAA controls of each window separately.

An installed document opened with Window.Float uses a separate, unowned ShellTitle with all three actions. The lab uses two temporary text documents and the dedicated WindowChangerLayoutLab profile. Document checks run with the installed editor services enabled. Run one mode at a time.

- `-Document` checks the [first render and reopen](../../out/vs-title-original-layout-inspection/floating/Installed-20261213-214811/adapter.log), selection, maximize, restore, close isolation and detach.
- `-DocumentInput` records the original commands in a visible document before starting the PID-scoped controller. It compares the maximized bounds of the same floating document before and after attachment, records the tested assemblies in inputs.json, and checks [native hit tests, minimize, restore, idle time and release](../../out/vs-title-original-layout-inspection/floating/Installed-20261213-215032/desktop.log).
- `-DocumentMirror` uses the private observer to check the original Grid, system menu and [first render after each direction change](../../out/vs-title-original-layout-inspection/floating/Installed-20261213-215206/theme-frames.log) with and without the lights.

Use `check-floating.ps1 -Release <Release> -Ide <IDE> -Case ThemedLifecycle -PendingZoom` to queue a UI Automation invocation on the green light while changing its command parameter, target or command. The test loads the release .NET 8 adapter with the installed controls and an extracted theme. It checks that a replacement business action remains available only through its original button and that restoring the window command allows attachment again.

Use `-Case ShellLifecycle` with the same script to queue both minimize and maximize on an independent document template built from the installed controls. The test changes the bindings, toggles minimize visibility, changes a hit-test role and detaches with an invocation pending. Both modes run on an inactive desktop. Only the separate `-DocumentInput` check exercises an actual installed floating document. ShellLifecycle also checks pending invocations across native modal disablement and window state changes while preserving the title layout.
