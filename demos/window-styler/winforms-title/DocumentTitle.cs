using System;
using System.Collections.Generic;
using System.Drawing;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Forms;

namespace Macdows.WinFormsInline;

// WinForms chains NativeWindow instances through its own handle table. A
// NativeWindow added above a comctl32 subclass can skip that subclass, or
// leave its old delegate installed on detach. Use one chain on these HWNDs.
internal sealed class MdiMessages : IDisposable
{
    internal delegate void Handler(ref Message message);
    delegate nint Callback(nint h, uint msg, nint w, nint l, nuint id, nuint data);
    [DllImport("comctl32.dll")] static extern bool SetWindowSubclass(nint h, Callback proc, nuint id, nuint data);
    [DllImport("comctl32.dll")] static extern bool RemoveWindowSubclass(nint h, Callback proc, nuint id);
    [DllImport("comctl32.dll")] static extern nint DefSubclassProc(nint h, uint msg, nint w, nint l);
    readonly Callback proc;
    readonly Handler handler;
    internal nint Handle { get; private set; }
    internal MdiMessages(nint hwnd, Handler handler)
    {
        this.handler = handler;
        proc = Dispatch;
        if (SetWindowSubclass(hwnd, proc, 1, 0)) Handle = hwnd;
    }
    nint Dispatch(nint h, uint msg, nint w, nint l, nuint id, nuint data)
    {
        var m = Message.Create(h, (int)msg, w, l);
        handler(ref m);
        if (msg == 0x82) Dispose();
        return m.Result;
    }
    internal static void Next(ref Message m) => m.Result = DefSubclassProc(m.HWnd, (uint)m.Msg, m.WParam, m.LParam);
    public void Dispose()
    {
        if (Handle != 0) RemoveWindowSubclass(Handle, proc, 1);
        Handle = 0;
    }
}

// A maximized MDI child contributes a system menu and three native commands
// to MainMenuStrip. Keep its commands independent of the outer Form caption.
internal sealed class DocumentTitle : FormsTitle
{
    const BindingFlags Members = BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public;
    static readonly PropertyInfo? Source = typeof(Form).GetProperty("MdiControlStrip", Members);
    static readonly Type? SourceType = typeof(Form).Assembly.GetType("System.Windows.Forms.MdiControlStrip");
    static readonly PropertyInfo? Merged = SourceType?.GetProperty("MergedMenu", Members);
    static FieldInfo? Field(string name) => SourceType?.GetField("_" + name, Members) ?? SourceType?.GetField(name, Members);
    static readonly FieldInfo? Target = Field("target"), Icon = Field("system");
    static readonly FieldInfo?[] Roles = { Field("close"), Field("minimize"), Field("restore") };
    static readonly uint[] Commands = { 0xf060, 0xf020, 0xf120 };
    static readonly string[] Labels = { "Close document", "Minimize document", "Restore document" };
    static readonly Color[] Colors = { FormsLight.Red, FormsLight.Yellow, FormsLight.Green };
    static readonly Action<ToolStripMenuItem, EventArgs> NotifyItem =
        (Action<ToolStripMenuItem, EventArgs>)Delegate.CreateDelegate(typeof(Action<ToolStripMenuItem, EventArgs>),
            typeof(ToolStripMenuItem).GetMethod("OnClick", Members)!);

    [DllImport("user32.dll")] static extern nint GetSystemMenu(nint hwnd, bool revert);
    [DllImport("user32.dll")] static extern uint GetMenuState(nint menu, uint id, uint flags);
    [DllImport("user32.dll")] static extern bool IsWindowEnabled(nint hwnd);

    static MenuStrip? Find(Form parent, ToolStrip? caption)
    {
        if (parent.IsDisposed || parent.Disposing || !parent.TopLevel || !parent.IsMdiContainer ||
            parent.FormBorderStyle == FormBorderStyle.None || parent.IsMdiChild ||
            parent.MainMenuStrip is not { IsDisposed: false, Disposing: false } menu ||
            menu.Parent != parent || !menu.AllowMerge || menu.Dock != DockStyle.Top ||
            menu.GripStyle != ToolStripGripStyle.Hidden || menu.Orientation != Orientation.Horizontal ||
            menu.LayoutStyle != ToolStripLayoutStyle.HorizontalStackWithOverflow ||
            menu.DataBindings[nameof(Control.Padding)] != null || parent.Padding.Horizontal != 0 ||
            parent.Padding.Top != 0 || menu.Padding.Left < 0) return null;
        for (int i = parent.Controls.Count - 1; i >= 0 && parent.Controls[i] != menu; --i)
            if (parent.Controls[i] != caption &&
                parent.Controls[i].Dock is DockStyle.Top or DockStyle.Left or DockStyle.Right) return null;
        return menu;
    }

    // Without MainMenuStrip, Forms gives USER32 an initially empty HMENU.
    // A maximized document contributes its own system popup and three items
    // there. Never replace that menu or add a MenuStrip to force a merge.
    [UnmanagedFunctionPointer(CallingConvention.StdCall)]
    delegate int MenuOperation(nint frame, nint client, uint operation);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] static extern nint GetModuleHandleW(string module);
    [DllImport("kernel32.dll", ExactSpelling = true)] static extern nint GetProcAddress(nint module, string name);
    [DllImport("user32.dll")] static extern nint GetMenu(nint h);
    [DllImport("user32.dll")] static extern int GetMenuItemCount(nint menu);
    static readonly MethodInfo? UpdateMenu = typeof(Form).GetMethod("UpdateMenuHandles", Members, null, Type.EmptyTypes, null)
        ?? typeof(Form).GetMethod("UpdateMenuHandles", Members, null, new[] { typeof(bool) }, null);
    static MenuOperation? NativeMenu(Form parent)
    {
        if (!parent.IsMdiContainer || parent.MainMenuStrip != null || parent.IsDisposed || parent.Disposing ||
            !parent.IsHandleCreated || !parent.TopLevel || !parent.ControlBox || parent.HelpButton ||
            parent.FormBorderStyle != FormBorderStyle.Sizable) return null;
        int popups = 0;
#if NETFRAMEWORK
        // MainMenu uses the same native merge as the implicit bar. Only
        // admit an already materialized menu of ordinary business popups.
        if (parent.Menu is { } main)
        {
            if (GetMenu(parent.Handle) == 0 || main.MenuItems.Count == 0) return null;
            foreach (MenuItem item in main.MenuItems)
            {
                if (!item.Visible) continue;
                if (!item.IsParent || item.OwnerDraw) return null;
                ++popups;
            }
        }
#endif
        MdiClient? area = null;
        foreach (Control c in parent.Controls)
            if (c is MdiClient mdi) area = mdi;
        if (area == null || !area.IsHandleCreated || area.IsDisposed || area.Disposing) return null;
        // Resolve the exact already-loaded bridge that owns this managed
        // assembly. No directory search or second native module load.
        var name = typeof(DocumentTitle).Assembly.GetName().Name!;
        int split = name.LastIndexOf('-');
        if (split < 0) return null;
        var module = GetModuleHandleW("MacdowsFormsInline-" + IntPtr.Size + name.Substring(split) + ".dll");
        if (module == 0) return null;
        var proc = GetProcAddress(module, IntPtr.Size == 4 ? "_MacdowsFormsMdiV1@12" : "MacdowsFormsMdiV1");
        if (proc == 0) return null;
        var run = Marshal.GetDelegateForFunctionPointer<MenuOperation>(proc);
        // Before the first child is assigned, even the implicit menu can
        // still be lazy. The probe must leave it that way.
        if (GetMenu(parent.Handle) == 0) return UpdateMenu != null ? run : null;
        // A maximized child contributes exactly four additional entries.
        int count = GetMenuItemCount(GetMenu(parent.Handle));
        if (count != popups && count != popups + 4) return null;
        return run(parent.Handle, area.Handle, 0) != 0 ? run : null;
    }

    internal static bool Supports(Form parent, ToolStrip? caption = null) => NativeMenu(parent) != null ||
        Find(parent, caption) != null && SourceType != null &&
        Source?.PropertyType == SourceType && Merged != null && Target != null && Icon != null &&
        Array.TrueForAll(Roles, field => field != null);

    readonly Form parent;
    readonly Action endEdit;
    TitleStrip.LightStrip group = null!;
    ToolStripControlHost host = null!;
    readonly ToolStripButton[] lights = new ToolStripButton[3];
    readonly ToolStripMenuItem?[] native = new ToolStripMenuItem?[3];
    readonly bool[] disabled = new bool[3];
    readonly BeforePaint paint;
    MenuStrip? menu;
    ToolStripMenuItem? icon;
    Form? document;
    object? source;
    Padding? inset;
    bool editing, disposed, suspended, scheduled, dirty, windowEnabled = true;
    FormWindowState state;
    int generation;

    // WinForms completes the transfer and sets MergedMenu *after* ItemAdded.
    // Never mutate its merge stack from inside a collection notification.
    sealed class BeforePaint : NativeWindow
    {
        readonly DocumentTitle title;
        internal BeforePaint(DocumentTitle title) => this.title = title;
        internal void Observe(MenuStrip? bar)
        {
            var next = bar?.IsHandleCreated == true ? bar.Handle : IntPtr.Zero;
            if (Handle == next) return;
            if (Handle != IntPtr.Zero) ReleaseHandle();
            if (next != IntPtr.Zero) AssignHandle(next);
        }
        protected override void WndProc(ref Message m)
        {
            if (m.Msg is 0xf or 0x317 or 0x318 && title.dirty) title.Refresh();
            if (Handle == m.HWnd) base.WndProc(ref m);
        }
    }

    readonly MenuOperation? nativeMenu;
    nint nativeWindow;
    internal bool NativeFrame => nativeWindow != 0;
    internal DockedFrame? Frame { get; }
    internal override ToolStrip? Bar => Frame?.Bar ?? menu;
    internal override bool Editing
    {
        get
        {
            if (editing || Frame?.Editing == true) return true;
            foreach (var item in windows.Values) if (item.Editing) return true;
            return false;
        }
    }
    internal override bool Attached => source != null;

    internal DocumentTitle(Form form, Action endEdit)
    {
        parent = form;
        this.endEdit = endEdit;
        paint = new BeforePaint(this);
        try
        {
            nativeMenu = NativeMenu(parent);
            if (nativeMenu == null) CreateLights();
            if (nativeMenu == null && DockedFrame.Supports(parent, DockedFrame.Role.MdiParent))
                Frame = new DockedFrame(parent, endEdit, DockedFrame.Role.MdiParent);
            if (nativeMenu != null)
            {
                // Ask Forms for its own implicit menu just as it would on
                // first child assignment. .NET 8 takes recreateMenu=false.
                var hwnd = parent.Handle;
                if (GetMenu(hwnd) == 0)
                    UpdateMenu!.Invoke(parent, UpdateMenu.GetParameters().Length == 0 ? null : new object[] { false });
                foreach (Control c in parent.Controls)
                    if (c is MdiClient area && area.IsHandleCreated && nativeMenu(hwnd, area.Handle, 1) != 0)
                    {
                        nativeWindow = hwnd;
                        break;
                    }
                if (!NativeFrame) throw new InvalidOperationException();
            }
            foreach (Control c in parent.Controls)
                if (c is MdiClient client) Watch(client);
            parent.MdiChildActivate += Changed;
            parent.Layout += Changed;
            parent.StyleChanged += Changed;
            parent.ControlAdded += Changed;
            parent.ControlRemoved += Changed;
            parent.RightToLeftLayoutChanged += Changed;
            parent.Deactivate += Cancel;
            parent.VisibleChanged += Cancel;
            parent.EnabledChanged += Cancel;
            Refresh();
        }
        catch { Dispose(); throw; }
    }

    // A restored document owns a separate system caption. Follow the forms
    // in this MdiClient, including inactive ones and recreated child handles.
    readonly Dictionary<Form, DocumentWindow> windows = new();
    MdiClient? client;
    void Watch(MdiClient? next)
    {
        if (client == next) return;
        if (client != null)
        {
            client.ControlAdded -= ChildAdded;
            client.ControlRemoved -= ChildRemoved;
            var old = new List<DocumentWindow>(windows.Values);
            windows.Clear();
            foreach (var window in old) window.Dispose();
        }
        client = next;
        if (client == null) return;
        client.ControlAdded += ChildAdded;
        client.ControlRemoved += ChildRemoved;
        foreach (Control child in client.Controls) Track(child);
    }

    void ChildAdded(object? sender, ControlEventArgs args) => Track(args.Control);
    void Track(Control? control)
    {
        if (control is not Form child || windows.ContainsKey(child)) return;
        var window = new DocumentWindow(child, this);
        windows.Add(child, window);
        window.Connect();
    }
    void ChildRemoved(object? sender, ControlEventArgs args)
    {
        if (args.Control is not Form child || !windows.TryGetValue(child, out var window)) return;
        windows.Remove(child);
        window.Dispose();
    }

    sealed class DocumentWindow : NativeWindow, IDisposable
    {
        readonly Form child;
        readonly DocumentTitle owner;
        DockedFrame? caption;
        MdiMessages? messages;
        nint Target => messages?.Handle ?? Handle;
        bool mounting;
        internal bool Editing => mounting || caption?.Editing == true;
        internal void CancelPress() => caption?.CancelPress();
        internal void ParentChanged() => caption?.ParentEnabled(owner.windowEnabled && owner.state != FormWindowState.Minimized);
        internal DocumentWindow(Form child, DocumentTitle owner)
        {
            this.child = child;
            this.owner = owner;
        }
        internal void Connect()
        {
            child.HandleCreated += Created;
            child.HandleDestroyed += Destroyed;
            child.VisibleChanged += TryMount;
            child.Layout += TryMount;
            if (child.IsHandleCreated) Created(null, EventArgs.Empty);
        }
        void Created(object? sender, EventArgs args)
        {
            if (owner.NativeFrame) messages = new MdiMessages(child.Handle, WndProc);
            else AssignHandle(child.Handle);
            TryMount(sender, args);
        }
        void Destroyed(object? sender, EventArgs args)
        {
            messages?.Dispose();
            messages = null;
            if (Handle != IntPtr.Zero) ReleaseHandle();
            caption?.Dispose();
            caption = null;
        }
        void TryMount(object? sender, EventArgs args)
        {
            if (caption != null || mounting || Target == IntPtr.Zero || owner.disposed || owner.suspended ||
                child.MdiParent != owner.parent || !DockedFrame.Supports(child, DockedFrame.Role.MdiChild)) return;
            mounting = true;
            try
            {
                caption = new DockedFrame(child, owner.endEdit, DockedFrame.Role.MdiChild);
                ParentChanged();
            }
            finally { mounting = false; owner.endEdit(); }
        }
        protected override void WndProc(ref Message m)
        {
            if (InterruptsPress(m)) CancelPress();
            if (caption?.Before(ref m) == true) return;
            if (m.Msg == 0x0a) caption?.WindowEnabled(m.WParam != IntPtr.Zero);
            if (m.Msg == 5 && m.WParam.ToInt64() is >= 0 and <= 2)
                caption?.WindowSized((FormWindowState)(int)m.WParam);
            if (messages != null) MdiMessages.Next(ref m);
            else base.WndProc(ref m);
            if (Target != m.HWnd) return;
            if (caption != null) caption.After(ref m);
            else if (m.Msg is 5 or 0x7d) TryMount(null, EventArgs.Empty);
        }
        public void Dispose()
        {
            child.HandleCreated -= Created;
            child.HandleDestroyed -= Destroyed;
            child.VisibleChanged -= TryMount;
            child.Layout -= TryMount;
            Destroyed(null, EventArgs.Empty);
        }
    }

    // A skin can dispose the menu, its ToolStripControlHost and all children
    // in one call. Recreate the group only when a new merge actually needs it.
    void CreateLights()
    {
        group = new TitleStrip.LightStrip {
            AutoSize = true, Dock = DockStyle.None, GripStyle = ToolStripGripStyle.Hidden, CanOverflow = false,
            LayoutStyle = ToolStripLayoutStyle.HorizontalStackWithOverflow, Margin = Padding.Empty,
            Padding = Padding.Empty, RightToLeft = RightToLeft.No, TabStop = false
        };
        PopulateLights();
        group.WatchLights(parent, lights, () => Cancel(), PopulateLights);
        host = new ToolStripControlHost(group) {
            Name = "MacdowsDocumentLights", AutoSize = true, Margin = Padding.Empty,
            Padding = Padding.Empty, Overflow = ToolStripItemOverflow.Never
        };
    }

    void PopulateLights()
    {
        for (int i = 0; i < lights.Length; ++i)
        {
            int role = i;
            var light = lights[i] = new TitleStrip.LightItem(i == 0) {
                Name = "MacdowsDocumentLight" + i, AccessibleName = Labels[i], ToolTipText = Labels[i],
                ForeColor = Colors[i]
            };
            light.MouseDown += (_, e) => {
                if (lights[role] == light)
                    group.PressedRole = e.Button == MouseButtons.Left && Current(role) ? role : -1;
            };
            light.Click += (_, _) => { if (lights[role] == light) Activate(role); };
            group.Items.Insert(i, light);
        }
        if (document != null) SyncCommands();
    }

    void Observe(MenuStrip? next)
    {
        if (next == menu) return;
        if (menu != null)
        {
            menu.ItemAdded -= Changed;
            menu.ItemRemoved -= Changed;
            menu.LayoutCompleted -= Changed;
            menu.EnabledChanged -= Changed;
            menu.VisibleChanged -= Changed;
            menu.RightToLeftChanged -= Changed;
            menu.PaddingChanged -= Changed;
            menu.DockChanged -= Changed;
            menu.HandleCreated -= Created;
            menu.Disposed -= Changed;
            Restore();
        }
        menu = next;
        paint.Observe(menu);
        if (menu == null) return;
        menu.ItemAdded += Changed;
        menu.ItemRemoved += Changed;
        menu.LayoutCompleted += Changed;
        menu.EnabledChanged += Changed;
        menu.VisibleChanged += Changed;
        menu.RightToLeftChanged += Changed;
        menu.PaddingChanged += Changed;
        menu.DockChanged += Changed;
        menu.HandleCreated += Created;
        menu.Disposed += Changed;
    }

    void Created(object? sender, EventArgs args)
    {
        paint.Observe(menu);
        Changed(sender, args);
    }
    void Cancel(object? sender = null, EventArgs? args = null)
    {
        if (group == null) return;
        group.PressedRole = -1;
        ++generation;
        if (!group.IsDisposed && group.IsHandleCreated && group.Capture) group.Capture = false;
    }
    void Changed(object? sender, EventArgs args)
    {
        if (disposed || editing) return;
        if (sender == parent && args is ControlEventArgs { Control: MdiClient area })
            Watch(area.Parent == parent ? area : null);
        if (NativeFrame && parent.MainMenuStrip == null && menu == null) return;
        Cancel();
        dirty = true;
        if (!suspended && parent.MainMenuStrip is { IsDisposed: false, Disposing: false } next && next != menu)
            paint.Observe(next);
        if (scheduled || suspended || parent.IsDisposed || parent.Disposing || !parent.IsHandleCreated) return;
        scheduled = true;
        try { parent.BeginInvoke(new Action(() => { scheduled = false; if (dirty) Refresh(); })); }
        catch (InvalidOperationException) { scheduled = false; }
    }

    bool Owned(object? strip, Form? child)
    {
        if (strip == null || strip.GetType() != SourceType || menu == null || child == null ||
            child.IsDisposed || child.Disposing || !child.IsHandleCreated || !child.ControlBox ||
            child.MdiParent != parent || child.WindowState != FormWindowState.Maximized ||
            !ReferenceEquals(Target!.GetValue(strip), child) || Merged!.GetValue(strip) != menu ||
            Icon!.GetValue(strip) is not ToolStripMenuItem system || system.Owner != menu ||
            !system.Available || system.IsDisposed) return false;
        foreach (var field in Roles)
            if (field!.GetValue(strip) is not ToolStripMenuItem item || item.Owner != menu ||
                item.IsDisposed || item.Alignment != ToolStripItemAlignment.Right ||
                item.GetType().DeclaringType != SourceType) return false;
        return true;
    }

    bool Allowed(int role)
    {
        if (document == null || !document.IsHandleCreated || !document.ControlBox ||
            (role == 1 && !document.MinimizeBox)) return false;
        var handle = GetSystemMenu(document.Handle, false);
        return handle != 0 && (GetMenuState(handle, Commands[role], 0) & 3) == 0;
    }

    ToolStripItemAlignment Edge => menu?.RightToLeft == RightToLeft.Yes
        ? ToolStripItemAlignment.Right : ToolStripItemAlignment.Left;
    bool Leading => menu != null && menu.Items.Count != 0 && menu.Items[0] == host &&
        host.Owner == menu && host.Alignment == Edge && host.Available && menu.Padding.Left == 0;
    bool Current(int role)
    {
        return !disposed && !editing && !suspended && windowEnabled && state != FormWindowState.Minimized &&
            parent.IsHandleCreated && !parent.RecreatingHandle && parent.Visible && IsWindowEnabled(parent.Handle) &&
            menu != null && menu.Visible && menu.Enabled && Leading && Find(parent, Frame?.Bar) == menu &&
            document != null && parent.ActiveMdiChild == document && Source!.GetValue(parent) == source &&
            Owned(source, document) && document.Enabled && IsWindowEnabled(document.Handle) && Allowed(role) &&
            native[role] is { Available: false, Enabled: false } item && Roles[role]!.GetValue(source) == item &&
            !group.RepairPending && lights[role].Owner == group && lights[role].Available && lights[role].Enabled;
    }
    void Activate(int role)
    {
        if (group.Releasing && group.PressedRole != role || !Current(role)) return;
        var item = native[role]!;
        int token = generation;
        TitleStrip.NotifyStrip(menu!, new ToolStripItemClickedEventArgs(item));
        if (generation == token && Current(role)) NotifyItem(item, EventArgs.Empty);
    }
    void DoubleClick(object? sender, EventArgs args)
    {
        // MdiControlStrip's icon delegates a double click to Close.PerformClick.
        // PerformClick ignores an unavailable item. Keep this shortcut alive.
        if (sender == icon) Activate(0);
    }

    static Padding Flush(Padding p) => new(0, p.Top, p.Right, p.Bottom);
    void Refresh()
    {
        if (disposed || editing || suspended) return;
        dirty = false;
        editing = true;
        try
        {
            Observe(parent.MainMenuStrip is { IsDisposed: false, Disposing: false } bar ? bar : null);
            if (menu == null) return;
            var child = parent.ActiveMdiChild;
            var strip = Source!.GetValue(parent);
            bool usable = Find(parent, Frame?.Bar) == menu && Owned(strip, child);
            if (source != null && (!usable || source != strip || document != child)) Restore();
            if (!usable) return;
            if (source != null && Leading && Array.TrueForAll(native, item => item is { Available: false, Enabled: false }))
            {
                SyncCommands();
                return;
            }
            if (source == null)
                foreach (var field in Roles)
                    if (field!.GetValue(strip) is not ToolStripMenuItem { Available: true }) return;
            if (host == null || host.IsDisposed || group.IsDisposed)
            {
                if (host is { IsDisposed: false }) host.Dispose();
                CreateLights();
            }
            // A temporary height change would resize MdiClient and make
            // WinForms replace the very commands we are about to transfer.
            parent.SuspendLayout();
            menu.SuspendLayout();
            try
            {
                if (source == null)
                {
                    document = child!;
                    source = strip;
                    icon = (ToolStripMenuItem)Icon!.GetValue(source)!;
                    icon.DoubleClick += DoubleClick;
                    document.Resize += Changed;
                    document.StyleChanged += Changed;
                    document.EnabledChanged += Changed;
                    document.HandleDestroyed += Changed;
                    for (int i = 0; i < native.Length; ++i)
                    {
                        var item = native[i] = (ToolStripMenuItem)Roles[i]!.GetValue(strip)!;
                        item.AvailableChanged += Changed;
                        item.EnabledChanged += Changed;
                    }
                }
                group.MaximumSize = new Size(0, native[0]!.Height);
                SyncCommands();
                host!.Alignment = Edge;
                host.Available = true;
                if (menu.Items[0] != host)
                {
                    if (host.Owner == menu) menu.Items.Remove(host);
                    menu.Items.Insert(0, host);
                }
                if (menu.Padding.Left != 0)
                {
                    inset = menu.Padding;
                    menu.Padding = Flush(menu.Padding);
                }
                host.Margin = new Padding(0, 0, inset?.Left ?? 0, 0);
                if (!Leading || !Owned(source, document) || host.IsDisposed || group.Items.Count != 3)
                {
                    Restore();
                    return;
                }
                for (int i = 0; i < native.Length; ++i)
                {
                    var item = native[i]!;
                    if (item.Enabled) { disabled[i] = true; item.Enabled = false; }
                    item.Available = false;
                }
            }
            finally
            {
                try { menu.ResumeLayout(true); }
                finally { parent.ResumeLayout(true); }
            }
        }
        catch { Restore(); }
        finally { editing = false; endEdit(); }
    }

    void SyncCommands()
    {
        for (int i = 0; i < lights.Length; ++i)
            lights[i].Enabled = document!.Enabled && Allowed(i);
    }

    void Restore()
    {
        Cancel();
        if (document != null)
        {
            document.Resize -= Changed;
            document.StyleChanged -= Changed;
            document.EnabledChanged -= Changed;
            document.HandleDestroyed -= Changed;
        }
        if (icon != null) icon.DoubleClick -= DoubleClick;
        source = document = null;
        icon = null;
        var bar = menu is { IsDisposed: false, Disposing: false } ? menu : null;
        var prior = inset;
        inset = null;
        bar?.SuspendLayout();
        try
        {
            if (bar != null)
            {
                if (host is { IsDisposed: false } && host.Owner == bar) bar.Items.Remove(host);
                if (prior is Padding p && bar.Padding == Flush(p)) bar.Padding = p;
            }
            for (int i = 0; i < native.Length; ++i)
            {
                var item = native[i];
                native[i] = null;
                if (item != null)
                {
                    item.AvailableChanged -= Changed;
                    item.EnabledChanged -= Changed;
                    if (!item.IsDisposed)
                    {
                        if (disabled[i]) item.Enabled = true;
                        item.Available = true;
                    }
                }
                disabled[i] = false;
            }
        }
        finally { bar?.ResumeLayout(true); }
    }

    internal override void CancelPress()
    {
        Cancel();
        Frame?.CancelPress();
        // ReleaseCapture can synchronously close or replace an MDI child.
        if (windows.Count != 0)
            foreach (var item in new List<DocumentWindow>(windows.Values)) item.CancelPress();
    }

    internal override void WindowEnabled(bool enabled)
    {
        windowEnabled = enabled;
        Cancel();
        Frame?.WindowEnabled(enabled);
        foreach (var item in windows.Values) item.ParentChanged();
    }
    internal override void WindowSized(FormWindowState next)
    {
        bool changed = state != next;
        state = next;
        Cancel();
        Frame?.WindowSized(next);
        if (changed)
            foreach (var item in windows.Values) item.ParentChanged();
    }
    internal override void SuspendInput() { suspended = true; scheduled = false; Cancel(); Watch(null); Frame?.SuspendInput(); }
    internal override bool CanResume() => suspended && !disposed && !Editing &&
        Supports(parent, Frame?.Bar) && Frame?.CanResume() != false;
    internal override bool ResumeInput()
    {
        if (!CanResume() || Frame?.ResumeInput() == false) return false;
        suspended = false;
        foreach (Control c in parent.Controls)
            if (c is MdiClient client) Watch(client);
        paint.Observe(menu);
        Refresh();
        return !disposed;
    }

    internal override int Metric(int key, int index)
    {
        if (NativeFrame && key is 9 or 10) return nativeMenu!(nativeWindow, 0, (uint)key);
        if (!Attached || menu == null || !Leading || !group.Visible || group.IsDisposed)
            return Frame?.Metric(key, index) ?? 0;
        if (key is 16 or 17) return group.Center(lights, index, key == 16);
        return key switch {
            7 => host.Bounds.Left, 8 => host.Bounds.Top,
            9 => host.Width, 10 => host.Height,
            12 => Array.FindAll(native, b => b?.Available == true).Length,
            15 => Array.FindAll(native, b => b?.Enabled == true).Length,
            _ => 0
        };
    }

    public override void Dispose()
    {
        if (disposed) return;
        disposed = true;
        parent.MdiChildActivate -= Changed;
        parent.Layout -= Changed;
        parent.StyleChanged -= Changed;
        parent.ControlAdded -= Changed;
        parent.ControlRemoved -= Changed;
        parent.RightToLeftLayoutChanged -= Changed;
        parent.Deactivate -= Cancel;
        parent.VisibleChanged -= Cancel;
        parent.EnabledChanged -= Cancel;
        try
        {
            Watch(null);
            Observe(null);
            host?.Dispose();
        }
        finally
        {
            if (nativeWindow != 0) nativeMenu!(nativeWindow, 0, 2);
            nativeWindow = 0;
            Frame?.Dispose();
        }
    }
}
