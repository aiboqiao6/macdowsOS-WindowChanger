param(
    [Parameter(Mandatory = $true)][string]$OutputPath,
    [string[]]$IncludeHiddenForImage,
    [switch]$InspectCaptionTree,
    [switch]$InspectIslandTree,
    [switch]$InspectWpfTree
)
$ErrorActionPreference = 'Stop'

if (-not ('DeviceWindowTypes' -as [type])) {
    Add-Type -TypeDefinition @"
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using System.Text;

public static class DeviceWindowTypes
{
    private delegate bool Visit(IntPtr window, IntPtr data);
    [DllImport("user32.dll")] private static extern bool EnumWindows(Visit callback, IntPtr data);
    [DllImport("user32.dll")] private static extern bool EnumChildWindows(IntPtr window, Visit callback, IntPtr data);
    [DllImport("user32.dll")] private static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32.dll")] private static extern IntPtr GetParent(IntPtr window);
    [DllImport("user32.dll")] private static extern IntPtr GetWindow(IntPtr window, uint command);
    [DllImport("user32.dll")] private static extern IntPtr GetDlgItem(IntPtr window, int id);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern IntPtr FindWindowEx(IntPtr window, IntPtr after, string name, string text);
    [DllImport("user32.dll")] private static extern IntPtr GetMenu(IntPtr window);
    [DllImport("user32.dll")] private static extern uint GetWindowThreadProcessId(IntPtr window, out int pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)]
    private static extern int GetClassName(IntPtr window, StringBuilder name, int capacity);
    [DllImport("dwmapi.dll")] private static extern int DwmGetWindowAttribute(IntPtr window, uint attribute, out uint value, uint size);
    [DllImport("user32.dll", EntryPoint = "GetWindowLongW")]
    private static extern uint GetWindowLong(IntPtr window, int index);

    [DllImport("user32.dll", EntryPoint="GetPropW", CharSet=CharSet.Unicode, ExactSpelling=true, SetLastError=true)]
    private static extern IntPtr GetProp(IntPtr window, string property);

    // Only emit a protocol state. Never export HWNDs or the opaque lease.
    private static string TitleState(IntPtr window, int pid, uint thread, out int profile, out IntPtr token)
    {
        profile = 0;
        token = IntPtr.Zero;
        const string prefix = "Macdows.WindowStyler.";
        bool denied = false;
        IntPtr Read(IntPtr target, string key) {
            var value = GetProp(target, prefix + key);
            if (value == IntPtr.Zero && Marshal.GetLastWin32Error() == 5) denied = true;
            return value;
        }
        var owner = Read(window, "Owner.v1");
        var lease = Read(window, "OwnerLease.v1");
        var adapter = Read(window, "Adapter.v1").ToInt64();
        var title = Read(window, "OriginalTitle.v1").ToInt64();
        var inline = Read(window, "Inline.v4");
        var host = owner != IntPtr.Zero && ClassName(owner) == prefix + "VisualHost.v2";
        var controller = host ? Read(owner, "Host.Parent.v2") : owner;
        bool valid = controller != IntPtr.Zero && ClassName(controller) == prefix + "Controller.v1";
        // A concurrent detach, host exit or handle reuse invalidates this sample.
        bool stable = (!host || controller == Read(owner, "Host.Parent.v2")) &&
            owner == Read(window, "Owner.v1") && lease == Read(window, "OwnerLease.v1") &&
            adapter == Read(window, "Adapter.v1").ToInt64() &&
            title == Read(window, "OriginalTitle.v1").ToInt64() && inline == Read(window, "Inline.v4") &&
            thread != 0 && thread == GetWindowThreadProcessId(window, out int current) && current == pid;
        if (denied) return "denied";
        if (!stable) return "unconfirmed";
        if (owner == IntPtr.Zero)
            return adapter == 0 && title == 0 && inline == IntPtr.Zero && lease == IntPtr.Zero
                ? "unmarked" : "unconfirmed";
        if (!valid || title < 0 || title > 2) return "unconfirmed";
        if (adapter >= 256 && adapter <= 65535 && lease != IntPtr.Zero) {
            profile = (int)adapter;
            token = lease;
        }
        if (title == 2) return "original";
        // 255 is the automatic selector. Only a resolved framework adapter
        // with a live lease and a placement marker counts as a binding.
        if (adapter >= 256 && lease != IntPtr.Zero && (title == 1 || inline != IntPtr.Zero)) return "bound";
        return "registered";
    }

    public sealed class WindowType
    {
        public IntPtr Handle { get; set; }
        public int Pid { get; set; }
        public bool Visible { get; set; }
        public bool Minimized { get; set; }
        public string ClassName { get; set; }
        public string OwnerClass { get; set; }
        public string TitleState { get; set; }
        public bool DwmBorderHeld { get; set; }
        public int Profile { get; set; }
        internal IntPtr Token;
        public string FrameStyle { get; set; }
        public bool? WpfOwnedTool { get; set; }
        public bool? CommonTabSheet { get; set; }
        public string CommandSheet { get; set; }
        public string OptionPanel { get; set; }
        public bool? FixedPopupDialog { get; set; }
        public string[] ChildPaths { get; set; }
        public uint? CloakFlags { get; set; }
    }

    private static string ClassName(IntPtr window)
    {
        var name = new StringBuilder(256);
        GetClassName(window, name, name.Capacity);
        var value = name.ToString();
        // WPF appends a per-window GUID to otherwise stable class names.
        var separator = value.LastIndexOf(';');
        Guid id;
        if (value.StartsWith("HwndWrapper[", StringComparison.Ordinal) && separator >= 0 && value.EndsWith("]") &&
            Guid.TryParse(value.Substring(separator + 1, value.Length - separator - 2), out id))
            return value.Substring(0, separator) + "]";
        return value;
    }

    private static string ChildPath(IntPtr child, IntPtr root)
    {
        var classes = new Stack<string>();
        for (var at = child; at != IntPtr.Zero && at != root; at = GetParent(at))
            classes.Push(ClassName(at));
        return string.Join("/", classes);
    }

    // Structural candidate only. The owning thread checks DWLP_DLGPROC in adapter 301.
    private static bool CommonTabSheet(IntPtr root, uint style, uint ex)
    {
        const uint required = 0x80C80000u; // popup, caption, system menu
        const uint excluded = 0x40070480u; // child, thick, min/max, DS_CONTROL, DS_MODALFRAME
        if ((style & (required | excluded)) != required || (ex & 0x080900A0u) != 0x10000u ||
            GetMenu(root) != IntPtr.Zero) return false;
        int pid;
        uint thread = GetWindowThreadProcessId(root, out pid);
        var tabs = GetDlgItem(root, 0x3020);
        var page = FindWindowEx(root, IntPtr.Zero, "#32770", null);
        if (thread == 0 || tabs == IntPtr.Zero || page == IntPtr.Zero ||
            FindWindowEx(root, IntPtr.Zero, "SysTabControl32", null) != tabs ||
            FindWindowEx(root, tabs, "SysTabControl32", null) != IntPtr.Zero ||
            GetWindowThreadProcessId(tabs, out pid) != thread || GetWindowThreadProcessId(page, out pid) != thread ||
            (GetWindowLong(tabs, -16) & 0x40002000u) != 0x40000000u ||
            (GetWindowLong(page, -16) & 0xC0C80400u) != 0x40000400u) return false;
        for (int id = 1; id <= 2; ++id)
        {
            var button = GetDlgItem(root, id);
            if (button == IntPtr.Zero || GetWindowThreadProcessId(button, out pid) != thread ||
                ClassName(button) != "Button" || (GetWindowLong(button, -16) & 15u) > 1u) return false;
        }
        return true;
    }

    // The class path set loses repeated siblings. Only report the roles of
    // native controls on an independent system frame, never text or IDs.
    // Keep only the immediate control roles needed by CommandSheetBody.
    // No control messages, application identity, command IDs or window text.
    private static string SheetRoles(IntPtr root, IntPtr owner, uint thread, uint style, uint ex)
    {
        uint frame = style & ~0x3D000004u;
        switch (frame) {
            case 0x00CA0841: case 0x80CA0A40: case 0x00CD0A41:
            case 0x00CF0840: case 0x80CF0040: case 0x80CF00C8: break;
            default: return null;
        }
        if ((ex & 0x080900A0u) != 0x10000u || thread == 0 || GetMenu(root) != IntPtr.Zero ||
            (owner != IntPtr.Zero && GetWindowThreadProcessId(owner, out _) != thread)) return null;
        var roles = new List<string>();
        for (var child = GetWindow(root, 5); child != IntPtr.Zero; child = GetWindow(child, 2))
        {
            if (roles.Count == 10 || GetWindowThreadProcessId(child, out _) != thread) return null;
            uint flags = GetWindowLong(child, -16);
            if ((flags & 0xC0400000u) != 0x40000000u) return null;
            string name = ClassName(child).ToLowerInvariant();
            if (name == "static" && (flags & 31u) == 0) roles.Add("label");
            else if (name == "button" && (flags & 15u) == 7) roles.Add("group");
            else if (name == "button" && (flags & 15u) == 11) roles.Add("custom");
            else if ((flags & 0x10000u) == 0) return null;
            else if (name == "button" && (flags & 15u) == 0) roles.Add("push");
            else if (name == "button" && (flags & 15u) == 1) roles.Add("default");
            else if (name == "button" && (flags & 15u) == 3) roles.Add("check");
            else if (name == "systabcontrol32" && (flags & 0x2000u) == 0) roles.Add("tabs");
            else if (name == "edit" && (flags & 4u) != 0) roles.Add("editor");
            else if (name == "syslink") roles.Add("link");
            else if (name == "msctls_trackbar32") roles.Add("slider");
            else if (name == "combobox" && (flags & 0x33u) == 2) roles.Add("combo");
            else if (name == "syslistview32" && (flags & 0x1407u) == 5) roles.Add("report");
            else return null;
        }
        roles.Sort(StringComparer.Ordinal);
        return roles.Count > 0 ? frame.ToString("X8") + " " + string.Join(" ", roles) : null;
    }

    private static string PanelRoles(IntPtr root, IntPtr owner, uint thread, uint style, uint ex)
    {
        uint frame = style & ~0x3D000004u; // visibility, disabled, clipping, min/max, DS_3DLOOK
        if ((frame != 0x00CF0048u && frame != 0x00CB0048u) ||
            (ex & 0x080904A1u) != 0x10000u || thread == 0 || GetMenu(root) != IntPtr.Zero ||
            (owner != IntPtr.Zero && GetWindowThreadProcessId(owner, out _) != thread)) return null;
        var roles = new List<string>();
        for (var child = GetWindow(root, 5); child != IntPtr.Zero; child = GetWindow(child, 2))
        {
            if (roles.Count == 13 || GetWindowThreadProcessId(child, out _) != thread) return null;
            uint flags = GetWindowLong(child, -16);
            if ((flags & 0xC0400000u) != 0x40000000u) return null;
            string name = ClassName(child).ToLowerInvariant();
            if (name == "static" && (flags & 0x11Fu) <= 1 && GetWindow(child, 5) == IntPtr.Zero)
                roles.Add("label");
            else if ((flags & 0x10000u) == 0) return null;
            else if (name == "button" && GetWindow(child, 5) == IntPtr.Zero)
            {
                switch (flags & 15u) {
                    case 0: roles.Add("push"); break;
                    case 3: roles.Add("check"); break;
                    case 12: roles.Add("split"); break;
                    default: return null;
                }
            }
            else if (name == "combobox" && (flags & 0x33u) == 3) roles.Add("combo");
            else if (name == "systreeview32" && (flags & 1u) != 0) roles.Add("tree");
            else if (name == "listbox" && (flags & 0x31u) == 1) roles.Add("list");
            else if (name == "syslistview32" && (flags & 0x1407u) == 4) roles.Add("icons");
            else return null;
        }
        roles.Sort(StringComparer.Ordinal);
        return roles.Count > 0 ? string.Join(" ", roles) : null;
    }

    public static IntPtr IslandSite(IntPtr root) {
        var bridge = FindWindowEx(root, IntPtr.Zero, "Windows.UI.Composition.DesktopWindowContentBridge", null);
        var drag = FindWindowEx(root, IntPtr.Zero, "DRAG_BAR_WINDOW_CLASS", null);
        if (bridge == IntPtr.Zero || drag == IntPtr.Zero ||
            FindWindowEx(root, bridge, "Windows.UI.Composition.DesktopWindowContentBridge", null) != IntPtr.Zero ||
            FindWindowEx(root, drag, "DRAG_BAR_WINDOW_CLASS", null) != IntPtr.Zero) return IntPtr.Zero;
        var site = FindWindowEx(bridge, IntPtr.Zero, "Windows.UI.Input.InputSite.WindowClass", null);
        if (site == IntPtr.Zero || FindWindowEx(bridge, site, "Windows.UI.Input.InputSite.WindowClass", null) != IntPtr.Zero)
            return IntPtr.Zero;
        int pid;
        uint thread = GetWindowThreadProcessId(root, out pid);
        foreach (var item in new[] {bridge,drag,site})
            if (!IsWindowVisible(item) || !thread.Equals(GetWindowThreadProcessId(item, out pid))) return IntPtr.Zero;
        return thread == 0 ? IntPtr.Zero : site;
    }

    // Adapter 296 registers even when its presenter is still loading. Pair
    // the UIA snapshot with the same live registration on either side.
    private static bool SameRegistration(WindowType item) {
        if (item.Profile != 296 || item.TitleState != "registered" || item.Token == IntPtr.Zero) return false;
        uint thread = GetWindowThreadProcessId(item.Handle, out int pid);
        return pid == item.Pid && TitleState(item.Handle, pid, thread, out int profile, out IntPtr token) ==
            "registered" && profile == 296 && token == item.Token;
    }

    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    private static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)]
    private static extern IntPtr SendMessageTimeout(IntPtr hwnd, uint msg, UIntPtr w, IntPtr l,
        uint flags, uint timeout, out UIntPtr value);

    // protocol.h, Metric::InlineKind. Adapter 296 returns its ID only for a
    // live measured replacement group with a suppressed original presenter.
    public static bool ActiveIsland(WindowType item) {
        if (!item.Visible || item.Minimized || item.CloakFlags != 0 || !SameRegistration(item)) return false;
        uint diagnostic = RegisterWindowMessage("Macdows.WindowStyler.Diagnostics.v1");
        return diagnostic != 0 &&
            SendMessageTimeout(item.Handle, diagnostic, new UIntPtr(13u), IntPtr.Zero,
                0x23, 250, out UIntPtr kind) != IntPtr.Zero && kind.ToUInt64() == 296 &&
            IsWindowVisible(item.Handle) && (GetWindowLong(item.Handle, -16) & 0x20000000u) == 0 &&
            SameRegistration(item);
    }

    public static bool SameIsland(WindowType item, IntPtr site) {
        return site != IntPtr.Zero && IslandSite(item.Handle) == site && SameRegistration(item);
    }

    public static List<WindowType> Capture(int[] selected)
    {
        var windows = new List<WindowType>();
        EnumWindows(delegate(IntPtr window, IntPtr unused) {
            bool visible = IsWindowVisible(window);
            if (selected == null && !visible) return true;
            int pid;
            uint thread = GetWindowThreadProcessId(window, out pid);
            if (pid == 0 || (selected != null && Array.IndexOf(selected, pid) < 0)) return true;
            var children = new SortedSet<string>(StringComparer.Ordinal);
            EnumChildWindows(window, delegate(IntPtr child, IntPtr childData) {
                if (selected != null || IsWindowVisible(child))
                    children.Add(ChildPath(child, window));
                return true;
            }, IntPtr.Zero);
            var owner = GetWindow(window, 4); // GW_OWNER
            var rootClass = ClassName(window);
            uint style = GetWindowLong(window, -16), ex = GetWindowLong(window, -20);
            string ownerClass = owner == IntPtr.Zero ? "" : ClassName(owner);
            // Same structural role as IsWpfOwnedTitleTool. Never infer a XAML template here.
            bool? wpfTool = null;
            if (rootClass.StartsWith("HwndWrapper[", StringComparison.Ordinal) && (ex & 0x80u) != 0)
                wpfTool = (style & 0xC0CC0000u) == 0x00C40000u && (ex & 0x080C0020u) == 0 &&
                    ownerClass.StartsWith("HwndWrapper[", StringComparison.Ordinal) && thread != 0 &&
                    thread == GetWindowThreadProcessId(owner, out int ownerPid) && ownerPid == pid;
            // Keep the dialog-only flags in this snapshot. A second pass
            // may run after the property sheet has already closed.
            const uint required = 0x80080080u; // WS_POPUP | WS_SYSMENU | DS_MODALFRAME
            const uint excluded = 0x40050400u; // child, thick frame, maximize, DS_CONTROL
            uint cloak;
            uint? cloakFlags = DwmGetWindowAttribute(window, 14, out cloak, sizeof(uint)) >= 0 ? cloak : (uint?)null;
            const string borderKey = "Macdows.WindowStyler.Caption.Border.v1";
            var border = GetProp(window, borderKey).ToInt64();
            var state = TitleState(window, pid, thread, out int profile, out IntPtr token);
            windows.Add(new WindowType {
                Handle = window, Pid = pid, Visible = visible, Minimized = (style & 0x20000000u) != 0,
                ClassName = rootClass, TitleState = state, Profile = profile, Token = token,
                DwmBorderHeld = (state == "registered" || state == "bound") && border > 0 &&
                    border <= 0x1000002 && border == GetProp(window, borderKey).ToInt64(),
                CommandSheet = rootClass == "#32770" ? SheetRoles(window, owner, thread, style, ex) : null,
                OptionPanel = rootClass == "#32770" ? PanelRoles(window, owner, thread, style, ex) : null,
                CommonTabSheet = rootClass == "#32770" ? (bool?)CommonTabSheet(window, style, ex) : null,
                FixedPopupDialog = rootClass == "#32770" ?
                    (bool?)((style & (required | excluded)) == required && GetMenu(window) == IntPtr.Zero) : null,
                OwnerClass = ownerClass, WpfOwnedTool = wpfTool,
                FrameStyle = string.Format("{0:X8}:{1:X8}",
                    style & 0xC0CF0000u,
                    // Dialog-only flags distinguish a recessed client, help,
                    // transparent paint order and the original modal edge.
                    ex & (rootClass == "#32770" ? 0x080D06F9u : 0x080D00D8u)),
                ChildPaths = new List<string>(children).ToArray(),
                CloakFlags = cloakFlags
            });
            return true;
        }, IntPtr.Zero);
        return windows;
    }
}
"@
}

# Optional snapshot only. Stay outside the web document and never read
# labels, command IDs or geometry. An inaccessible tree is inconclusive.
if ($InspectCaptionTree -or $InspectWpfTree -or $InspectIslandTree) {
    Add-Type -AssemblyName UIAutomationClient,UIAutomationTypes
}
function Get-NativeCaptionSurface($window) {
    if (!$InspectCaptionTree -or !$window.Visible -or $window.CloakFlags -or
        ($window.ClassName -notlike 'Chrome_WidgetWin_*' -and $window.ClassName -ne 'ApplicationFrameWindow')) { return }
    try {
        $root = [System.Windows.Automation.AutomationElement]::FromHandle($window.Handle)
        if ($root.Current.ProcessId -ne $window.Pid -or $root.Current.ClassName -ne $window.ClassName) { return }
        $scope = [System.Windows.Automation.TreeScope]::Children
        $all = [System.Windows.Automation.Condition]::TrueCondition
        $views = $root.FindAll($scope,$all)
        if ($window.ClassName -eq 'ApplicationFrameWindow') {
            $titles = @($views | Where-Object { $_.Current.ClassName -eq 'ApplicationFrameTitleBarWindow' })
            $cores = @($views | Where-Object { $_.Current.ClassName -eq 'Windows.UI.Core.CoreWindow' })
            if ($titles.Count -ne 1 -or $cores.Count -ne 1 -or $titles[0].Current.ProcessId -ne $window.Pid -or
                $cores[0].Current.ProcessId -le 0 -or $cores[0].Current.ProcessId -eq $window.Pid) { return }
            $keys = 0
            foreach ($node in $titles[0].FindAll($scope,$all)) {
                if ($node.Current.ProcessId -ne $window.Pid) { return }
                if ($node.Current.ControlType -eq [System.Windows.Automation.ControlType]::MenuBar) { continue }
                if ($node.Current.ControlType -ne [System.Windows.Automation.ControlType]::Button -or
                    !$node.GetCurrentPropertyValue([System.Windows.Automation.AutomationElement]::IsInvokePatternAvailableProperty)) { return }
                $keys++
            }
            if ($keys -ge 1 -and $keys -le 3) { return [pscustomobject]@{Role='application-frame-split'; Buttons=$null} }
            return
        }
        $containers = @()
        $browser = 0
        foreach ($view in $views) {
            if ($view.Current.ProcessId -ne $window.Pid -or $view.Current.ClassName -notin 'RootView','BrowserRootView') { continue }
            foreach ($layer in $view.FindAll($scope,$all)) {
                if ($layer.Current.ProcessId -ne $window.Pid) { continue }
                if ($view.Current.ClassName -eq 'BrowserRootView' -and $layer.Current.ClassName -eq 'NonClientView') {
                    foreach ($frame in $layer.FindAll($scope,$all)) {
                        if ($frame.Current.ProcessId -ne $window.Pid -or $frame.Current.ClassName -notlike '*FrameView*') { continue }
                        $classes = @($frame.FindAll($scope,$all) | Where-Object { $_.Current.ProcessId -eq $window.Pid } |
                            ForEach-Object { $_.Current.ClassName })
                        if (@($classes -eq 'BrowserCaptionButtonContainer').Count -eq 1 -and
                            @($classes -eq 'BrowserView').Count -eq 1) { $browser++ }
                    }
                } elseif ($view.Current.ClassName -eq 'RootView' -and $layer.Current.ClassName -eq 'RootView') {
                    foreach ($group in $layer.FindAll($scope,$all)) {
                        if ($group.Current.ProcessId -eq $window.Pid -and $group.Current.ClassName -eq 'ChromeNodeCaptionButtonContainer') { $containers += $group }
                    }
                }
            }
        }
        if ($containers.Count + $browser -ne 1) { return }
        if ($browser) { return [pscustomobject]@{Role='browser-views'; Buttons=$null} }
        $buttons = $containers[0].FindAll($scope,$all)
        if ($buttons.Count -lt 1 -or $buttons.Count -gt 3) { return }
        foreach ($button in $buttons) {
            if ($button.Current.ProcessId -ne $window.Pid -or $button.Current.ControlType -ne [System.Windows.Automation.ControlType]::Button -or
                $button.Current.ClassName -ne 'ChromeNodeCaptionButton') { return }
        }
        return [pscustomobject]@{Role='chrome-overlay'; Buttons=$buttons.Count}
    } catch { Write-Verbose $_.Exception.Message }
}

# Only look at the window surface. Never enter the editor, a document,
# a tree/list of application data, or an embedded browser. Report only a
# predefined role token. No title, automation ID, process ID or handle is saved.
function Get-IslandTitleRole($window) {
    if (!$InspectIslandTree -or !$window.Visible -or $window.CloakFlags -or
        $window.ChildPaths -cnotcontains 'Windows.UI.Composition.DesktopWindowContentBridge') { return }
    # A minimized presenter may retain stale automation children. Query the
    # live layout first, including hosts with a separate drag surface.
    if ($window.Minimized) { return }
    if ([DeviceWindowTypes]::ActiveIsland($window)) { return 'active-island-group' }
    if ($window.ChildPaths -cnotcontains 'DRAG_BAR_WINDOW_CLASS') { return }
    try {
        $hwnd = [DeviceWindowTypes]::IslandSite($window.Handle)
        if ($hwnd -eq [IntPtr]::Zero) { return 'unconfirmed' }
        $site = [System.Windows.Automation.AutomationElement]::FromHandle($hwnd)
        if ($site.Current.ProcessId -ne $window.Pid) { return 'unconfirmed' }
        $walk = [System.Windows.Automation.TreeWalker]::RawViewWalker
        $item = $walk.GetFirstChild($site)
        $roles = @{}
        $tabs = $seen = $buttons = $anonymous = 0
        while ($item) {
            if (++$seen -gt 32) { return 'unconfirmed' }
            $current = $item.Current
            if ($current.ProcessId -ne $window.Pid) { return 'unconfirmed' }
            if ($current.ControlType -eq [System.Windows.Automation.ControlType]::Tab) { $tabs++ }
            if ($current.ControlType -eq [System.Windows.Automation.ControlType]::Button -and !$current.IsOffscreen) {
                $buttons++
                if (!$current.AutomationId) { $anonymous++ }
                if ($current.AutomationId -cin 'MinimizeButton','MaximizeButton','CloseButton') {
                    $roles[$current.AutomationId] = $true
                }
            }
            $item = $walk.GetNextSibling($item)
        }
        if ($tabs -eq 1 -and $buttons -eq 3 -and $roles.Count -eq 3) { return 'tab-caption-triple' }
        if ($tabs -eq 1 -and $buttons -eq 3 -and $anonymous -eq 3 -and
            [DeviceWindowTypes]::SameIsland($window, $hwnd)) { return 'tab-caption-replacements' }
        return 'sibling-drag-only'
    } catch { return 'unconfirmed' }
}

function Get-WpfTitleRole($window) {
    if (!$InspectWpfTree -or !$window.Visible -or $window.CloakFlags -or
        !$window.ClassName.StartsWith('HwndWrapper[')) { return }
    try {
        $root = [System.Windows.Automation.AutomationElement]::FromHandle($window.Handle)
        if ($root.Current.ProcessId -ne $window.Pid) { return 'unconfirmed' }
        if ($root.Current.FrameworkId -ne 'WPF') { return 'no-wpf-provider' }
        $scope = [System.Windows.Automation.TreeScope]::Children
        $all = [System.Windows.Automation.Condition]::TrueCondition
        $pending = @($root)
        $seen = 0
        $shell = 0
        $stock = 0
        $parts = @{}
        for ($depth=0; $depth -lt 3 -and $pending.Count -and $seen -lt 64; ++$depth) {
            $next = @()
            foreach ($parent in $pending) {
                foreach ($item in $parent.FindAll($scope,$all)) {
                    if (++$seen -gt 64) { break }
                    $current = $item.Current
                    if ($current.ProcessId -ne $window.Pid) { continue }
                    if ($current.ControlType -eq [System.Windows.Automation.ControlType]::TitleBar) {
                        if (!$current.IsOffscreen) { $stock++ }
                        continue
                    }
                    if ($current.ControlType -eq [System.Windows.Automation.ControlType]::Button) {
                        if ($current.ClassName -eq 'WindowTitleBarButton') { $shell++ }
                        if ($current.AutomationId -cin 'PART_CloseButton','ButtonMinimize','PART_MaximizeButton','PART_RestoreButton') {
                            $parts[$current.AutomationId] = $true
                        }
                    } elseif ($current.ClassName -cin 'TitleBar','MainWindowTitleBar','WindowTitleBarButtons') {
                        $next += $item
                    }
                }
            }
            $pending = $next
        }
        if ($shell -ge 2 -and !$parts.Count) { return 'platformui-buttons' }
        if (!$shell -and $parts.ContainsKey('PART_CloseButton') -and $parts.Count -ge 2) { return 'wpf-ui-buttons' }
        if (!$shell -and !$parts.Count -and $stock -eq 1) { return 'visible-title-provider' }
        return 'wpf-unconfirmed'
    } catch { return 'unconfirmed' }
}

$processes = @{}
[int[]]$selected = $null
if ($IncludeHiddenForImage) {
    $selected = @(Get-Process | Where-Object { $_.Path -and $_.Path -in $IncludeHiddenForImage } |
        Select-Object -ExpandProperty Id)
}
$rows = @(foreach ($window in [DeviceWindowTypes]::Capture($selected)) {
    if (!$processes.ContainsKey($window.Pid)) {
        $process = Get-Process -Id $window.Pid -ErrorAction SilentlyContinue
        $imagePath = try { $process.Path } catch { $null }
        $processes[$window.Pid] = [pscustomobject]@{ ImagePath = $imagePath; Name = $process.ProcessName }
    }
    $process = $processes[$window.Pid]
    if ($IncludeHiddenForImage -and $process.ImagePath -notin $IncludeHiddenForImage) { continue }
    $surface = Get-NativeCaptionSurface $window
    $captionCount = $surface.Buttons
    $captionRole = $surface.Role
    $wpfRole = Get-WpfTitleRole $window
    $islandRole = Get-IslandTitleRole $window
    $signature = ConvertTo-Json -Compress -InputObject @($window.ClassName, $window.OwnerClass,
        $window.FrameStyle, $captionRole, $captionCount, $wpfRole, $window.WpfOwnedTool, $islandRole, $window.FixedPopupDialog, $window.CommonTabSheet, $window.OptionPanel, $window.CommandSheet, $window.CloakFlags, $window.Visible, @($window.ChildPaths))
    [pscustomobject]@{
        Visible = $window.Visible
        Minimized = $window.Minimized
        TitleState = $window.TitleState
        DwmBorderHeld = $window.DwmBorderHeld
        Profile = $window.Profile
        Process = $process.Name
        ImagePath = $process.ImagePath
        ClassName = $window.ClassName
        OwnerClass = $window.OwnerClass
        CloakFlags = $window.CloakFlags
        FrameStyle = $window.FrameStyle
        NativeCaptionRole = $captionRole
        NativeCaptionButtons = $captionCount
        IslandTitleRole = $islandRole
        WpfOwnedTool = $window.WpfOwnedTool
        WpfTitleRole = $wpfRole
        FixedPopupDialog = $window.FixedPopupDialog
        OptionPanel = $window.OptionPanel
        CommandSheet = $window.CommandSheet
        CommonTabSheet = $window.CommonTabSheet
        ChildPaths = $window.ChildPaths
        Signature = $signature
    }
})
$groups = @(foreach ($group in ($rows | Group-Object -Property Signature -CaseSensitive)) {
    $first = $group.Group[0]
    [pscustomobject]@{
        Visible = $first.Visible
        ClassName = $first.ClassName
        OwnerClass = $first.OwnerClass
        CloakFlags = $first.CloakFlags
        FrameStyle = $first.FrameStyle
        NativeCaptionRole = $first.NativeCaptionRole
        NativeCaptionButtons = $first.NativeCaptionButtons
        IslandTitleRole = $first.IslandTitleRole
        WpfOwnedTool = $first.WpfOwnedTool
        WpfTitleRole = $first.WpfTitleRole
        FixedPopupDialog = $first.FixedPopupDialog
        OptionPanel = $first.OptionPanel
        CommandSheet = $first.CommandSheet
        CommonTabSheet = $first.CommonTabSheet
        ChildPaths = $first.ChildPaths
        Observations = $group.Count
        DwmBorderObservations = @($group.Group | Where-Object DwmBorderHeld).Count
        MinimizedObservations = @($group.Group | Where-Object Minimized).Count
        Profiles = @(foreach ($profileGroup in ($group.Group | Where-Object Profile | Group-Object Profile)) {
            [pscustomobject]@{ Id = [int]$profileGroup.Name; Count = $profileGroup.Count }
        })
        TitleStates = @(foreach ($state in ($group.Group | Group-Object TitleState)) {
            [pscustomobject]@{ State = $state.Name; Count = $state.Count }
        })
        Applications = @($group.Group | Select-Object Process, ImagePath -Unique)
        Status = 'ObservedOnly'
    }
})
$report = [ordered]@{
    CapturedAt = (Get-Date).ToString('o')
    Scope = 'Top-level HWNDs and descendants with visible style on the current desktop, with DWM cloak state recorded separately'
    VisibleWindows = $rows.Count
    DistinctSignatures = $groups.Count
    Types = $groups
}
if ($IncludeHiddenForImage) {
    $report.Scope = 'Selected running images only. Includes hidden roots and all descendant classes. No title text or input.'
    $report.VisibleWindows = @($rows | Where-Object Visible).Count
    $report.HiddenWindows = $rows.Count - $report.VisibleWindows
}
$report | ConvertTo-Json -Depth 8 | Set-Content -LiteralPath $OutputPath -Encoding utf8
[pscustomobject]@{ VisibleWindows = $report.VisibleWindows; DistinctSignatures = $groups.Count; Output = $OutputPath }

