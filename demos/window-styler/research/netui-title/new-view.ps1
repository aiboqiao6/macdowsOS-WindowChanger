# The fixture supplies a fresh blank document HWND on its own desktop.
# Bind via its document view, never via the system's running-object table.
param([long]$Frame, [int]$ProcessId, [switch]$GoToSpecial, [switch]$WorkbookReplace, [switch]$WorkbookFull, [switch]$WorkbookEmpty, [switch]$WorkbookSecond, [switch]$RangePicker, [switch]$FormatPages, [switch]$FormatCells, [switch]$NameManager, [switch]$SlidesReading, [switch]$SlidesSecond, [switch]$ShowSettings, [switch]$CheckSingle, [switch]$ReadingView, [switch]$FullScreen, [switch]$FilePicker, [switch]$ObjectDialog, [switch]$FontDialog, [switch]$SymbolDialog, [switch]$HyperlinkDialog, [switch]$ContentsDialog, [switch]$ParagraphDialog, [switch]$OptionsDialog, [switch]$ReplaceDialog, [switch]$TaskPane, [switch]$PanePair, [switch]$RibbonCycle, [switch]$EmptyFrame)
$ErrorActionPreference = 'Stop'
Add-Type @"
using System;
using System.Text;
using System.Runtime.InteropServices;
public static class DocumentView {
    delegate bool Visit(IntPtr h, IntPtr data);
    [DllImport("user32.dll")] static extern bool EnumChildWindows(IntPtr parent, Visit visit, IntPtr data);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder name, int length);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr h, out int pid);
    [DllImport("user32.dll")] static extern IntPtr GetThreadDesktop(int thread);
    [DllImport("kernel32.dll")] static extern int GetCurrentThreadId();
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern bool GetUserObjectInformation(
        IntPtr h, int attr, StringBuilder name, int length, out int bytes);
    [DllImport("oleacc.dll")] static extern int AccessibleObjectFromWindow(IntPtr h, uint id, ref Guid iid,
        [MarshalAs(UnmanagedType.IDispatch)] out object obj);
    [DllImport("oleacc.dll")] static extern int WindowFromAccessibleObject(IntPtr obj, out IntPtr window);
    public static IntPtr WindowFor(object bar) {
        var acc = new Guid("618736e0-3c3d-11cf-810c-00aa00389b71");
        var unk = Marshal.GetIUnknownForObject(bar);
        IntPtr result, h;
        try {
            if (Marshal.QueryInterface(unk,ref acc,out result) != 0) return IntPtr.Zero;
            try { return WindowFromAccessibleObject(result,out h)>=0 ? h : IntPtr.Zero; }
            finally { Marshal.Release(result); }
        } finally { Marshal.Release(unk); }
    }
    public static bool Owned(IntPtr frame, int pid, bool workbook) {
        int found;
        var name = new StringBuilder(128);
        return IsWindowVisible(frame) && GetWindowThreadProcessId(frame, out found) != 0 && found == pid &&
            GetClassName(frame, name, name.Capacity) != 0 && name.ToString() == (workbook ? "XLMAIN" : "OpusApp");
    }
    public static object FromFrame(IntPtr frame, int pid, bool workbook, bool reading) {
        var name = new StringBuilder(128);
        int bytes;
        if (!GetUserObjectInformation(GetThreadDesktop(GetCurrentThreadId()),2,name,256,out bytes) ||
            (!name.ToString().StartsWith("WindowChanger-StartupTest-Capture-", StringComparison.Ordinal) &&
             !(reading && !workbook && name.ToString().StartsWith("WindowChanger-Capture-", StringComparison.Ordinal))) ||
            !Owned(frame, pid, workbook)) throw new InvalidOperationException("Expected private document");
        IntPtr pane = IntPtr.Zero;
        EnumChildWindows(frame, delegate(IntPtr h, IntPtr arg) {
            int found;
            if (IsWindowVisible(h) && GetWindowThreadProcessId(h,out found) != 0 && found == pid &&
                GetClassName(h,name,name.Capacity) != 0 && name.ToString()==(workbook ? "EXCEL7" : "_WwG")) {
                pane = h;
                return false;
            }
            return true;
        },IntPtr.Zero);
        if (pane==IntPtr.Zero) throw new InvalidOperationException("Missing document view");
        object result;
        var id = new Guid("00020400-0000-0000-C000-000000000046");
        Marshal.ThrowExceptionForHR(AccessibleObjectFromWindow(pane,0xfffffff0,ref id,out result));
        return result;
    }
}
"@
if ($ShowSettings -or $SlidesSecond -or $SlidesReading) {
    Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes
    $ui = [System.Windows.Automation.AutomationElement]::FromHandle([IntPtr]$Frame)
    if ($ui.Current.ProcessId -ne $ProcessId -or $ui.Current.ClassName -ne 'PPTFrameClass') { throw 'Wrong presentation' }
    function Get-RibbonElements($kind) {
        $condition = [System.Windows.Automation.PropertyCondition]::new(
            [System.Windows.Automation.AutomationElement]::ClassNameProperty, $kind)
        $ui.FindAll([System.Windows.Automation.TreeScope]::Descendants, $condition) |
            Where-Object { $_.Current.ProcessId -eq $ProcessId -and $_.Current.IsEnabled -and !$_.Current.IsOffscreen }
    }
    $tabs = Get-RibbonElements 'NetUIRibbonTab'
    if ($SlidesSecond -or $SlidesReading) {
        function Get-Frames {
            $condition = [System.Windows.Automation.PropertyCondition]::new(
                [System.Windows.Automation.AutomationElement]::ProcessIdProperty, $ProcessId)
            [System.Windows.Automation.AutomationElement]::RootElement.FindAll(
                [System.Windows.Automation.TreeScope]::Children, $condition) |
                Where-Object { $_.Current.ClassName -eq 'PPTFrameClass' -and !$_.Current.IsOffscreen } |
                ForEach-Object { $_.Current.NativeWindowHandle }
        }
        $frames = @(Get-Frames)
        if ($frames.Count -ne 1 -or $frames[0] -ne $Frame) { throw 'Expected the single private presentation' }
        if ($CheckSingle) { Write-Output $frames.Count; return }
        $view = @($tabs | Where-Object { $_.Current.Name -match '^(View|\u89c6\u56fe)$' })
        if ($view.Count -ne 1) { throw 'Missing View tab' }
        $view[0].GetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern).Select()
        Start-Sleep -Milliseconds 250
        $pattern = if ($SlidesReading) { '^(Reading View|\u9605\u8bfb\u89c6\u56fe)$' }
                   else { '^(New Window|\u65b0\u5efa\u7a97\u53e3)$' }
        $action = @(Get-RibbonElements 'NetUIRibbonButton' | Where-Object { $_.Current.Name -match $pattern })
        if ($action.Count -ne 1) { throw "Missing View command $pattern" }
        $action[0].GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
        if ($SlidesReading) { return }
        $limit = [DateTime]::UtcNow.AddSeconds(3)
        do {
            Start-Sleep -Milliseconds 100
            $peer = @(Get-Frames | Where-Object { $_ -ne $Frame })
        } until ($peer.Count -or [DateTime]::UtcNow -ge $limit)
        if ($peer.Count -ne 1) { throw 'Missing second presentation view' }
        Write-Output $peer[0]
        return
    }
    $show = $tabs | Where-Object { $_.Current.Name -match '^(Slide Show|\u5e7b\u706f\u7247\u653e\u6620)$' }
    if (!$show) { throw 'Missing slide show tab' }
    $show.GetCurrentPattern([System.Windows.Automation.SelectionItemPattern]::Pattern).Select()
    Start-Sleep -Milliseconds 250
    $buttons = Get-RibbonElements 'NetUIRibbonButton'
    $setup = @($buttons | Where-Object { $_.Current.Name -match '^(Set Up Slide Show|\u8bbe\u7f6e\u5e7b\u706f\u7247\u653e\u6620|\u8bbe\u7f6e\u653e\u6620\u65b9\u5f0f)(?:\.\.\.|\u2026)?$' })
    if ($setup.Count -ne 1) { throw "Missing settings command in $($buttons.Count) buttons" }
    $setup[0].GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
    if ([Console]::ReadLine() -ne 'closed' -or !$ui.Current.IsEnabled) { throw 'Presentation still disabled' }
    Write-Output 'returned'
    return
}
$workbookView = $FormatCells -or $FormatPages -or $NameManager -or $RangePicker -or $WorkbookReplace -or $GoToSpecial -or $WorkbookFull -or $WorkbookEmpty -or $WorkbookSecond
$window = [DocumentView]::FromFrame([IntPtr]$Frame, $ProcessId, $workbookView, $ReadingView.IsPresent)
if ($workbookView) {
    $app = $window.Application
    $book = $app.ActiveWorkbook
    if ($app.Hwnd -ne $Frame -or $app.Workbooks.Count -ne 1 -or !$book -or $book.Path -or !$book.Saved -or $book.Windows.Count -ne 1) {
        throw 'Expected one blank workbook in the test process'
    }
    if ($WorkbookSecond) {
        if ($CheckSingle) {
            Write-Output $book.Windows.Count
            return
        }
        $other = $window.NewWindow()
        $child = [long]$other.Hwnd
        if ($child -eq $Frame -or ![DocumentView]::Owned([IntPtr]$child, $ProcessId, $true) -or
            $book.Windows.Count -ne 2 -or $book.Path -or !$book.Saved) { throw 'Unexpected workbook view' }
        Write-Output $child
        return
    }
    if ($WorkbookEmpty) {
        # Only the freshly created, unsaved-path, unmodified workbook above.
        $book.Close($false)
        if ($app.Workbooks.Count -ne 0 -or ![DocumentView]::Owned([IntPtr]$Frame, $ProcessId, $true)) {
            throw 'Original frame did not survive'
        }
        [Console]::WriteLine('empty')
        if ([Console]::ReadLine() -ne 'new') { return }
        $next = $app.Workbooks.Add()
        if (!$next.Saved -or $next.Path -or $app.Workbooks.Count -ne 1 -or
            ![DocumentView]::Owned([IntPtr]$app.Hwnd, $ProcessId, $true)) { throw 'Unexpected new workbook' }
        [Console]::WriteLine($app.Hwnd)
        return
    }
    if ($WorkbookFull) {
        if ($app.DisplayFullScreen) { throw 'Expected a normal workbook' }
        $selection = $app.Selection.Address()
        try {
            $app.DisplayFullScreen = $true
            if (!$app.DisplayFullScreen) { throw 'Full screen unavailable' }
            [Console]::WriteLine('entered')
            $null = [Console]::ReadLine()
        } finally {
            $app.DisplayFullScreen = $false
        }
        if ($app.DisplayFullScreen -or !$book.Saved -or $book.Path -or $app.Selection.Address() -ne $selection) {
            throw 'Workbook state not restored'
        }
        return
    }
    if ($GoToSpecial) {
        $selection = $app.Selection.Address()
        # xlDialogFormulaGoto.Show disables its Special button during a macro.
        $command = $null
        foreach ($id in 'GoTo','GoToDialog') {
            try { if ($app.CommandBars.GetEnabledMso($id)) { $command = $id; break } } catch {}
        }
        if (!$command) { throw 'Go To command unavailable' }
        $app.CommandBars.ExecuteMso($command)
        if (!$book.Saved -or $book.Path -or $app.Selection.Address() -ne $selection) {
            throw 'Expected unchanged selection and blank workbook after cancel'
        }
        Write-Output 'cancelled'
        return
    }
    if ($WorkbookReplace) {
        if (!$app.CommandBars.GetEnabledMso('ReplaceDialog')) { throw 'Replace dialog unavailable' }
        $app.CommandBars.ExecuteMso('ReplaceDialog')
        if (!$book.Saved -or $book.Path) { throw 'Workbook changed' }
        return
    }
    if ($RangePicker) {
        $skip = [Type]::Missing
        $range = $app.InputBox('Select a range in this blank sheet', 'WindowChanger Range', $skip, $skip, $skip, $skip, $skip, 8)
        if ($range -isnot [bool] -or $range -or !$book.Saved -or $book.Path) { throw 'Expected range selection to be cancelled' }
        Write-Output 'cancelled'
        return
    }
    if ($NameManager) {
        $count = $book.Names.Count
        if (!$app.CommandBars.GetEnabledMso('NameManager')) { throw 'Name manager unavailable' }
        $app.CommandBars.ExecuteMso('NameManager')
        if ([Console]::ReadLine() -ne 'closed') { throw 'Missing dialog close' }
        if ($book.Names.Count -ne $count -or !$book.Saved -or $book.Path) { throw 'Workbook changed' }
        Write-Output 'unchanged'
        return
    }
    if ($FormatPages) {
        if (!$app.CommandBars.GetEnabledMso('FormatCellsDialog')) { throw 'Format cells unavailable' }
        $app.CommandBars.ExecuteMso('FormatCellsDialog')
        if (!$book.Saved -or $book.Path) { throw 'Workbook changed' }
        Write-Output 'cancelled'
        return
    }
    $result = $app.Dialogs.Item(42).Show() # xlDialogFormatNumber
    if ($result -ne $false -or !$book.Saved -or $book.Path) { throw 'Expected unchanged workbook after cancel' }
    Write-Output 'cancelled'
    return
}
$doc = $window.Document
if ($window.Hwnd -ne $Frame -or $doc.Path -or !$doc.Saved -or $doc.Windows.Count -ne 1) {
    throw 'Expected a single unmodified, unnamed document'
}
if ($EmptyFrame) {
    $app = $window.Application
    if ($app.Documents.Count -ne 1 -or $doc.Content.Text -ne [string][char]13) { throw 'Expected only a blank document' }
    $doc.Close([Microsoft.Office.Interop.Word.WdSaveOptions]::wdDoNotSaveChanges)
    if ($app.Documents.Count -ne 0) { throw 'Frame still has documents' }
    [Console]::WriteLine('empty')
    if ([Console]::ReadLine() -ne 'new') { return }
    $next = $app.Documents.Add()
    if (!$next.Saved -or $next.Path -or $app.Documents.Count -ne 1 -or
        ![DocumentView]::Owned([IntPtr]$next.ActiveWindow.Hwnd, $ProcessId, $false)) { throw 'Unexpected new document' }
    [Console]::WriteLine($next.ActiveWindow.Hwnd)
    return
}
if ($RibbonCycle) {
    $bars = $window.Application.CommandBars
    $key = 'MinimizeRibbon'
    if (!$bars.GetEnabledMso($key)) { throw 'Ribbon command unavailable' }
    $saved = $bars.GetPressedMso($key)
    try {
        $bars.ExecuteMso($key)
        if ($bars.GetPressedMso($key) -eq $saved) { throw 'Ribbon state unchanged' }
        [Console]::WriteLine(('changed {0}' -f $saved))
        $null = [Console]::ReadLine()
    } finally {
        if ($bars.GetPressedMso($key) -ne $saved) { $bars.ExecuteMso($key) }
    }
    if ($bars.GetPressedMso($key) -ne $saved -or !$doc.Saved -or $doc.Path) { throw 'Ribbon not restored' }
    [Console]::Error.WriteLine(('ribbonRestored=True original={0}' -f $saved))
    return
}
if ($ReadingView) {
    $view = $window.View
    $original = $view.Type
    $reading = [Microsoft.Office.Interop.Word.WdViewType]::wdReadingView
    if ($view.FullScreen -or $original -eq $reading) { throw 'Expected a normal document view' }
    try {
        $view.Type = $reading
        if ($window.View.Type -ne $reading) { throw 'Reading view unavailable' }
        [Console]::WriteLine('entered')
        $null = [Console]::ReadLine()
    } finally {
        $window.View.Type = $original
    }
    if ($window.View.Type -ne $original -or !$doc.Saved -or $doc.Path) { throw 'View not restored' }
    return
}
if ($FullScreen) {
    $view = $window.View
    if ($view.FullScreen) { throw 'Expected a normal document view' }
    try {
        $view.FullScreen = $true
        if (!$view.FullScreen) { throw 'Full screen unavailable' }
        [Console]::WriteLine('entered')
        $null = [Console]::ReadLine()
    } finally {
        $view.FullScreen = $false
    }
    if ($view.FullScreen -or !$doc.Saved -or $doc.Path) { throw 'View not restored' }
    return
}
if ($PanePair) {
    $app = $window.Application
    $first = $app.TaskPanes.Item([Microsoft.Office.Interop.Word.WdTaskPanes]::wdTaskPaneApplyStyles)
    $second = $app.TaskPanes.Item([Microsoft.Office.Interop.Word.WdTaskPanes]::wdTaskPaneFormatting)
    if ($first.Visible -or $second.Visible) { throw 'Expected hidden style panes' }
    $savedPosition = $null
    try {
        $first.Visible = $true
        $initial = @($app.CommandBars | Where-Object { $_.Visible })
        $one = @($initial | Where-Object { [int]$_.Position -eq 4 })
        if ($one.Count -ne 1) { throw 'Expected one floating pane' }
        $one = $one[0]
        $second.Visible = $true
        $added = @($app.CommandBars | Where-Object { $_.Visible -and $_.Name -notin $initial.Name })
        foreach ($b in $added) {
            [Console]::Error.WriteLine(('added={0} position={1} count={2} protection={3}' -f $b.Name,$b.Position,$b.Controls.Count,$b.Protection))
        }
        if ($added.Count -ne 1 -or $added[0].Controls.Count -ne 1 -or
            [int]$added[0].Controls.Item(1).Type -ne 25) { throw 'Unexpected new pane' }
        $two = $added[0]
        $savedPosition = $two.Position
        $two.Position = [Microsoft.Office.Core.MsoBarPosition]::msoBarFloating
        [Console]::WriteLine('shown')
        while ($command = [Console]::ReadLine()) {
            if ($command -eq 'hide') { break }
            if ($command -eq 'new-view') {
                $peer = $window.NewWindow()
                if ($doc.Windows.Count -ne 2 -or $peer.Hwnd -eq $Frame -or
                    ![DocumentView]::Owned([IntPtr]$peer.Hwnd,$ProcessId,$false)) { throw 'Unexpected second view' }
                $peer.Activate()
                [Console]::WriteLine($app.ActiveWindow.Hwnd)
                continue
            }
            if ($command -eq 'return-view') {
                $window.Activate()
                if ($app.ActiveWindow.Hwnd -ne $Frame) { throw 'Original view inactive' }
                # CommandBar references belong to the view that supplied them.
                $one = $app.CommandBars.Item($one.Name)
                $two = $app.CommandBars.Item($two.Name)
            }
            if ($command -eq 'close-view') {
                $peer.Close([Microsoft.Office.Interop.Word.WdSaveOptions]::wdDoNotSaveChanges)
                $window.Activate()
                if ($doc.Windows.Count -ne 1 -or $app.ActiveWindow.Hwnd -ne $Frame) { throw 'View did not close' }
            }
            if ($command -eq 'reset-second') {
                if ([int]$two.Protection -ne 73) { throw 'Unexpected second pane protection' }
                $two.Protection = [Enum]::ToObject([Microsoft.Office.Core.MsoBarProtection], 65)
            }
            if ($command -eq 'dock') { $two.Position = [Microsoft.Office.Core.MsoBarPosition]::msoBarRight }
            if ($command -eq 'float') { $two.Position = [Microsoft.Office.Core.MsoBarPosition]::msoBarFloating }
            if ($command -eq 'reopen') { $second.Visible = $true }
            if (!$doc.Saved -or $doc.Path) { throw 'Document modified' }
            $states = foreach ($b in @($one,$two)) {
                if (!$b.Visible) { 'hidden' }
                else { '{0},{1},{2},{3},{4}' -f [DocumentView]::WindowFor($b),[int]$b.Protection,
                    [int]$b.Position,$b.Controls.Count,$b.Controls.Item(1).Id }
            }
            [Console]::WriteLine(($states -join ' '))
        }
    } finally {
        try {
            if ($null -ne $peer -and $doc.Windows.Count -eq 2) {
                $peer.Close([Microsoft.Office.Interop.Word.WdSaveOptions]::wdDoNotSaveChanges)
                $window.Activate()
            }
            if ($null -ne $savedPosition) {
                if (!$second.Visible) { $second.Visible = $true }
                if ($two.Position -ne $savedPosition) { $two.Position = $savedPosition }
            }
        } finally {
            if ($second.Visible) { $second.Visible = $false }
            if ($first.Visible) { $first.Visible = $false }
            if ($null -ne $peer -and $first.Visible) { $one.Visible = $false }
        }
    }
    [Console]::Error.WriteLine(('saved={0} first={1} second={2}' -f $doc.Saved,$first.Visible,$second.Visible))
    if (!$doc.Saved -or $doc.Path -or $first.Visible -or $second.Visible) { throw 'Unexpected final state' }
    return
}
if ($TaskPane) {
    $pane = $window.Application.TaskPanes.Item([Microsoft.Office.Interop.Word.WdTaskPanes]::wdTaskPaneApplyStyles)
    if ($pane.Visible) { throw 'Expected a hidden task pane' }
    $target = $null
    $restoreFloating = $false
    try {
        $pane.Visible = $true
        if (!$pane.Visible) { throw 'Task pane unavailable' }
        foreach ($bar in $window.Application.CommandBars) {
            if ($bar.Visible -and [int]$bar.Position -eq 4) {
                [Console]::Error.WriteLine(('floating bar={0} type={1} count={2}' -f $bar.Name, $bar.Type, $bar.Controls.Count))
                foreach ($control in $bar.Controls) {
                    [Console]::Error.WriteLine(('control id={0} type={1} visible={2} protection={3}' -f $control.Id, $control.Type, $control.Visible, $bar.Protection))
                }
            }
        }
        [Console]::WriteLine('shown')
        $floating = @($window.Application.CommandBars | Where-Object { $_.Visible -and [int]$_.Position -eq 4 })
        if ($floating.Count -ne 1) { throw 'Unexpected floating bar count' }
        $target = $floating[0]
        while ($command = [Console]::ReadLine()) {
            if ($command -eq 'hide') { break }
            if ($command -eq 'reset-close') {
                if ([int]$target.Protection -ne 73) { throw 'Unexpected protection before refresh' }
                $target.Protection = [Enum]::ToObject([Microsoft.Office.Core.MsoBarProtection], ([int]$target.Protection -band (-bnot 8)))
            }
            if ($command -eq 'dock') {
                $restoreFloating = $true
                $target.Position = [Microsoft.Office.Core.MsoBarPosition]::msoBarRight
            }
            if ($command -eq 'float') {
                $target.Position = [Microsoft.Office.Core.MsoBarPosition]::msoBarFloating
                $restoreFloating = $false
            }
            if ($command -eq 'reopen') { $pane.Visible = $true }
            if (!$doc.Saved -or $doc.Path) { throw 'Document modified' }
            [Console]::WriteLine(('{0} {1} {2} {3} {4} {5} {6}' -f [DocumentView]::WindowFor($target),[int]$target.Protection,
                $target.Visible,$target.Controls.Count,$target.Controls.Item(1).Id,$target.Height,[int]$target.Position))
        }
    } finally {
        if ($restoreFloating -and $target -and [int]$target.Position -ne 4) {
            $target.Position = [Microsoft.Office.Core.MsoBarPosition]::msoBarFloating
        }
        if ($pane.Visible) { $pane.Visible = $false }
    }
    [Console]::Error.WriteLine(('saved={0} paneVisible={1}' -f $doc.Saved, $pane.Visible))
    if (!$doc.Saved -or $pane.Visible) { throw 'Expected original document and hidden task pane' }
    return
}
if ($ReplaceDialog) {
    # Open only the modeless UI. Never supply or apply replacement text.
    $bars = $window.Application.CommandBars
    if (!$bars.GetEnabledMso('ReplaceDialog')) { throw 'Replace dialog unavailable' }
    $bars.ExecuteMso('ReplaceDialog')
    if (!$doc.Saved -or $doc.Path) { throw 'Blank document changed' }
    return
}
if ($ParagraphDialog) {
    # Dialogs.Item(...).Show and Display both disable the original Tabs command.
    $bars = $window.Application.CommandBars
    if (!$bars.GetEnabledMso('ParagraphDialog')) { throw 'Paragraph dialog unavailable' }
    if ($doc.Content.Text -ne [string][char]13) { throw 'Expected empty document' }
    $bars.ExecuteMso('ParagraphDialog')
    # The command can return while Word is still leaving its modal loop.
    # Reacquire only the same private document and never write its Saved flag.
    $limit = [DateTime]::UtcNow.AddSeconds(3)
    do {
        try {
            $current = [DocumentView]::FromFrame([IntPtr]$Frame, $ProcessId, $false)
            $unchanged = $current.Hwnd -eq $Frame -and $current.Document.Saved -and !$current.Document.Path -and
                $current.Document.Windows.Count -eq 1 -and $current.Document.Content.Text -eq [string][char]13
            if ($unchanged) { break }
        } catch [System.Runtime.InteropServices.COMException] {}
        Start-Sleep -Milliseconds 80
    } while ([DateTime]::UtcNow -lt $limit)
    if (!$unchanged) { throw 'Expected unmodified blank document after Tabs' }
    [Console]::Error.WriteLine('empty=True savedFlag=True')
    return
}
if ($FilePicker -or $ObjectDialog -or $SymbolDialog -or $FontDialog -or $OptionsDialog -or $HyperlinkDialog -or $ContentsDialog) {
    # Display the original owned dialog without applying its settings.
    $kind = if ($FilePicker) {
        [Microsoft.Office.Interop.Word.WdWordDialog]::wdDialogFileOpen
    } elseif ($ObjectDialog) {
        [Microsoft.Office.Interop.Word.WdWordDialog]::wdDialogInsertObject
    } elseif ($HyperlinkDialog) {
        [Microsoft.Office.Interop.Word.WdWordDialog]::wdDialogInsertHyperlink
    } elseif ($SymbolDialog) {
        [Microsoft.Office.Interop.Word.WdWordDialog]::wdDialogInsertSymbol
    } elseif ($ContentsDialog) {
        [Microsoft.Office.Interop.Word.WdWordDialog]::wdDialogInsertTableOfContents
    } elseif ($OptionsDialog) {
        [Microsoft.Office.Interop.Word.WdWordDialog]::wdDialogToolsOptions
    } else { [Microsoft.Office.Interop.Word.WdWordDialog]::wdDialogFormatFont }
    $dialog = $window.Application.Dialogs.Item($kind)
    $result = $dialog.Display()
    if ($HyperlinkDialog) {
        if ($doc.Path -or !$doc.Saved -or $doc.Hyperlinks.Count -ne 0 -or $doc.Content.Text -ne [string][char]13) {
            throw 'Expected an untouched blank document with no hyperlinks'
        }
        Write-Output ([int]$result)
    } elseif ($OptionsDialog -or $SymbolDialog) {
        if (!$doc.Saved -or $doc.Path) { throw 'Blank document changed' }
        Write-Output ([int]$result)
    } elseif ($result -ne 0 -or !$doc.Saved -or $doc.Path) { throw 'Expected the dialog to be cancelled' }
    return
}
if ($CheckSingle) {
    Write-Output $doc.Windows.Count
    return
}
$other = $window.NewWindow()
$child = [long]$other.Hwnd
if ($child -eq $Frame -or ![DocumentView]::Owned([IntPtr]$child, $ProcessId, $false) -or $doc.Windows.Count -ne 2) {
    throw 'New view was not in the expected document'
}
Write-Output $child
