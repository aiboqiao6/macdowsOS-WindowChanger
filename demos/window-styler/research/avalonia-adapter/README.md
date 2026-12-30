# FluentAvalonia AppWindow title layout

Enable adapter 280 with `build.ps1 -AvaloniaTitleLayout` on x64. The runtime registry and the package include the native adapter, CoreCLR bridge, runtime configuration and managed layout code. The adapter matches the FluentAvalonia 2.5 AppWindow template on Avalonia 11.3.12 and checks the existing two-row shell, title host, Grid and caption roles. It does not check application class names. The owned fixture deliberately uses independent view types.

For titles with editors, a DockPanel shares the existing outer Auto cell with its original occupant. An empty Auto cell hosts the lights directly. Use `-Vacant` to exercise removal and return of a tool in this cell. The editor stays in its original tree, and the application keeps its column collection and indices. Ambiguous edge cells retain the original caption. Other titles use a DockPanel around the existing Grid. A NavigationView covering both rows is recognized by its framework type and inset resource. Original buttons are suppressed only after insertion. The fixture supplies click positions separately from the adapter.

The built-in AppWindow title uses the original DefaultTitleBar panel as the fill child of a top-aligned DockPanel. The template retains its icon, text binding and content inset. Moving between this panel and a custom title keeps the same buttons and caption suppression. Each 20 DIP slot contains a 12 DIP ellipse. Disabled commands and disabled parent controls use #969696.

The adapter listens to structural events on the title path. Avalonia 11.3.12 invalidates measure when a Grid receives a prebuilt collection, even when it raises no property, size or resource notification. On layout completion, the adapter compares the row and column collection references of the shell and title grids. Unchanged references need no traversal, dispatch or extra layout. Each window releases its handler on detach. There are no application-wide definition observers or idle checks.

Compatible replacements transfer subscriptions and keep the live title and editor. An incompatible replacement gives control back in the same layout callback. Input that arrives before layout checks the live collections before executing a command. Use [review.ps1](../avalonia-fixture/review.ps1) with `-Pending` for equal-width replacements, skin changes, mirror transitions and cleanup. Use `-Pending -Controller` for first render after a silent switch in either direction and native caption handoff. Use `-Edges` to check caption continuity, shell insets, transforms and recovery.

Use `-Controller` for desktop discovery, native loading, main and owned window rendering, input and shutdown.

Use `-Interrupt` with the managed fixture to check Space and pointer releases across state changes and a modal dialog. The adapter watches for owned dialogs only during a press. It checks the native enable state before dispatch because a modal owner can still report that its Avalonia controls are enabled. With `-Interrupt -Controller`, the search window opens its own modal AppWindow. Check first render, cancellation of the first close, a successful second close and separate command counts for all three windows.

Use `-NavSkin` to change the existing NavigationView title allowance, swap and reuse resource dictionaries, remove the key and restore the latest host value. Compatible changes preserve the current title and editor. The temporary zero uses object identity so an explicit zero from the host survives detach. A missing or incompatible resource requests one layout review. Combine `-NavSkin` with `-Controller` for the first rendered title after a theme update and two-window restoration on shutdown.

The native adapter tracks the managed title through a synchronous notification on the same window. The layout publishes its active state only after inserting the lights and disabling the original buttons. Returning to a framework title or losing the row releases both the MSAA caption and the system frame flag. A compatible template exchange keeps the native caption suppressed. The managed-only review does not own the native frame.

The controller review with `-Pending` covers an owned window giving up and reacquiring its row, full-screen entry and exit, and moving the lights between the framework title and the application title. It checks GetTitleBarInfo, the MSAA child count, the original editor and restoration of both windows.

## Historical experiments

In Watt Toolkit 3.1.0, the app settings switched Dark → Light → Dark on research build `5f6ad9157799`. DXGI Desktop Duplication reported eight and six updates, each with one desktop update and no coalesced update rectangles. Every captured title crop retained all three lights and showed no original caption glyphs. The window style bits and lease remained stable, detach succeeded, and the saved theme was restored. See the [capture analysis](../../out/watt-installed-theme-composed/analysis.json) and [test result](../../out/watt-installed-theme-composed/result.json).

Watt Toolkit 3.1.0 enables the original title search in GameList's `AchievementWindow.axaml`. It uses the direct title and content Grid. The verified 3.1.0 Windows x64 portable archive contains GameList. The local installation omits the module, and the achievement entry point needs a working Steam client connection. See the [official release](https://github.com/BeyondDimension/SteamTools/releases/tag/3.1.0).

The owned window in the matching fixture uses the direct Grid. On build `026d8d986b67`, the original search editor accepted mouse focus and a Unicode keyboard event during attachment. The entered text survived detach, the HWND owner stayed the same, and the parent kept its lights. See the [29 fixture checks](../../out/avalonia-direct-title-unicode-result/done.json).

Build 0bc23ae13494 restores focus to the original title control if reparenting clears it and no other control acquired focus. The owned search fixture focuses the editor before attach, types without a second click, and verifies that focus and text survive detach. See the [focus regression result](../../out/avalonia-search-focus-after/done.json).

An earlier adapter build also passed the isolated navigation and owned-window fixture. The owned direct title layout kept its original AutoCompleteBox focused during attachment, accepted Unicode keyboard input, and restored only its own title on detach. The fixture covered toolbar and navigation input, maximize and restore, minimize, cancelable close, title Grid replacement, RTL physical-left placement, and owner exit.

The published GameList achievement window uses the original title Grid directly. The earlier implementation added an auto-sized column to hold the lights and keep the existing search editor under its original ancestors. The layout mirrors the caption inset when the app changes to right-to-left flow and restores its original column and inset settings on detach.

In the offline test of the released Watt Toolkit 3.1.0 AchievementWindow, build e1d4210b33b7 preserved the original search editor, its text and keyboard focus through attach, right-to-left flow and detach. Keyboard input updated the original search text. The lights remained at the physical left edge and detach restored all original caption controls. The test starts the actual release view with its parameterless constructor, so it covers the title bindings without loading Steam data or invoking Steam commands. See the [release view result](../../out/watt-achievement-release-view/result.json).

The controller review also compares the same maximized AppWindow with the adapter attached and after release. Run the following from the repository root with the local .NET 10 SDK. The fixture records committed window bounds, DWM visible bounds, the title row, the first action and a body control. The first action must stay at the physical left of the row. The adapter uses no test measurements to lay out its controls.

```powershell
$demo = './demos/window-styler'
& "$demo/research/avalonia-fixture/review.ps1" -Build ./out/title-layout-current-x64 -DotNet (Resolve-Path "$demo/out/dotnet-sdk10/dotnet.exe").Path -Controller -Pending
```

The lights follow the individual original caption buttons’ visibility and enabled state alongside the window capabilities. On build 85c1f515b789, the FluentAvalonia dialog fixture kept its single close action. Toggling the original close button updated the red light and detaching restored the dialog’s original caption. See the [32 fixture checks](../../out/avalonia-dialog-after/done.json).
