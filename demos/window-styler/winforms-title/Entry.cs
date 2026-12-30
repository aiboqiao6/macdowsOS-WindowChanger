using System;
using System.Runtime.InteropServices;
using System.Runtime.CompilerServices;
using System.Threading;
using System.Windows.Forms;
using Microsoft.Win32.SafeHandles;

namespace Macdows.WinFormsInline;

#if STYLER_ULTRA
internal interface IToolbarTitle : IDisposable
{
    int Metric(int key, int index);
}
internal interface IRibbonLease : IToolbarTitle
{
    bool Integrated { get; }
    nint TitleObject(nint request);
}
internal interface IFloatingLease : IToolbarTitle
{
    bool AwaitReopen(Action<Form> resume, Action cancel);
}
#endif

public sealed class Entry : NativeWindow, IDisposable
{
    const string Owner = "Macdows.WindowStyler.Owner.v1";
    const string Inline = "Macdows.WindowStyler.Inline.v4";
    const string Adapter = "Macdows.WindowStyler.Adapter.v1";
    const int Unsupported = 50, Ack = 0x4D414357, Kind = 22;
    static readonly uint Query = RegisterWindowMessage("Macdows.WindowStyler.Query.v1");
    static readonly uint Detach = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
    static readonly uint Diagnostics = RegisterWindowMessage("Macdows.WindowStyler.Diagnostics.v1");
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool SetProp(nint hwnd, string name, nint value);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern nint GetProp(nint hwnd, string name);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern nint RemoveProp(nint hwnd, string name);
    [DllImport("user32.dll")] static extern bool IsWindowEnabled(nint hwnd);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(nint hwnd, out uint pid);
    [DllImport("kernel32.dll")] static extern nint OpenProcess(uint access, bool inherit, uint pid);

    sealed class OwnerWait : WaitHandle
    {
        internal OwnerWait(nint handle) => SafeWaitHandle = new SafeWaitHandle(handle, true);
    }

    Form form;
    readonly ManagedRestore restore;
    readonly nint owner;
    readonly OwnerWait process;
    RegisteredWaitHandle? wait;
    FormsTitle? title;
    const string FramePending = "Macdows.WindowStyler.OriginalTitle.v1";
#if STYLER_ULTRA
    IFloatingLease? floating;
    IRibbonLease? ribbon;
    Macdows.WpfInline.NativeCaptionAccess? ribbonFrame;
    nint ribbonWindow;

    [DllImport("user32.dll")]
    static extern nint SendMessageW(nint hwnd, uint message, nint w, nint l);

    // A rounded Ribbon installs its own NativeWindow during Show. It can
    // bypass the pre-show comctl32 chain even though the layout is live.
    // Join the completed toolkit chain only when our own query went missing.
    void CheckRibbonRoute(object? sender, EventArgs e)
    {
        form.Shown -= CheckRibbonRoute;
        var previous = mdiMessages;
        if (disposed || previous == null || !form.IsHandleCreated || form.Disposing) return;
        var hwnd = previous.Handle;
        if (hwnd == 0 || form.Handle != hwnd || GetProp(hwnd, Owner) != owner ||
            SendMessageW(hwnd, Diagnostics, 13, 0) == Kind) return;

        // The toolkit can run application callbacks inside the query.
        if (disposed || mdiMessages != previous || form.Disposing || !form.IsHandleCreated ||
            form.Handle != hwnd || GetProp(hwnd, Owner) != owner) return;
        try { AssignHandle(hwnd); }
        catch (Exception ex) when (ex is InvalidOperationException or ArgumentException or System.ComponentModel.Win32Exception)
        {
            Dispose();
            return;
        }
        mdiMessages = null;
        previous.Dispose();
    }

    Form? dockOwner;
    IDisposable? observer;
    nint observingController;
    const string Tools = "Macdows.WindowStyler.Forms.Tools.v1";
    const string Request = "Macdows.WindowStyler.Request.v1";
    static readonly uint StopTools = RegisterWindowMessage("Macdows.WindowStyler.Forms.StopTools.v1");

    // A dock host is never published as a managed title. Its only role is to
    // receive the manager's synchronous caption creation notification.
    public static int WatchTools(string argument)
    {
        Entry? watch = null;
        try
        {
            var fields = argument.Split('|');
            if (fields.Length != 3 || fields[2] != "283" || StopTools == 0) return Unsupported;
            var hwnd = ParseHandle(fields[0]);
            var host = ParseHandle(fields[1]);
            if (Control.FromHandle(hwnd) is not Form root || root.InvokeRequired || !root.IsHandleCreated ||
                root.IsDisposed || root.Disposing || GetProp(hwnd, Request) != host || GetProp(hwnd, Owner) != 0 ||
                GetProp(hwnd, Tools) != 0 || !HasDockArea(root)) return Unsupported;
            var controller = GetProp(host, "Macdows.WindowStyler.Host.Parent.v2");
            if (controller == 0 || GetWindowThreadProcessId(host, out var pid) == 0) return Unsupported;
            var process = OpenProcess(0x100000, false, pid);
            if (process == 0) return Unsupported;
            watch = new Entry(root, host, process) { dockOwner = root, observingController = controller };
            if (watch.BeginWatch()) return 0;
        }
        catch { }
        try { watch?.Dispose(); } catch { }
        return Unsupported;
    }

    static bool HasDockArea(Form root)
    {
        if (!root.HasChildren) return false;
        foreach (Control area in root.Controls)
            for (var type = area.GetType(); type != null && type != typeof(Control); type = type.BaseType)
                if (type.FullName == "Infragistics.Win.UltraWinToolbars.UltraToolbarsDockArea" &&
                    type.Assembly.GetName().Name == "Infragistics2.Win.UltraWinToolbars.v11.1") return true;
        return false;
    }

    [MethodImpl(MethodImplOptions.NoInlining)]
    bool BeginWatch()
    {
        if (!AutomaticTools()) return false;
        observer = UltraFloatingTitle.Watch(form, CanOpen, OpenTool, Dispose);
        if (observer == null) return false;
        // The form may later acquire a title lease on the same HWND.
        // Removing a NativeWindow below that subclass loses its detach message.
        mdiMessages = new MdiMessages(form.Handle, WndProc);
        if (WindowHandle == 0 || !SetProp(WindowHandle, Tools, observingController)) return false;
        form.HandleDestroyed += Abandon;
        WatchHost();
        return true;
    }

    bool CanOpen(Form next) => AutomaticTools() && !next.InvokeRequired && next.IsHandleCreated &&
        GetWindow(next.Handle, 4) == dockOwner!.Handle && GetProp(next.Handle, Owner) == 0 &&
        GetProp(next.Handle, Request) == 0;

    void OpenTool(Form next, IFloatingLease lease)
    {
        if (!CanOpen(next) || GetWindowThreadProcessId(owner, out var pid) == 0) { lease.Dispose(); return; }
        var handle = OpenProcess(0x100000, false, pid);
        if (handle == 0) { lease.Dispose(); return; }
        var child = new Entry(next, owner, handle) { dockOwner = form, floating = lease };
        try
        {
            child.WatchHost();
            child.Reopen(next);
        }
        catch { child.Dispose(); }
    }
    [DllImport("user32.dll")] static extern nint GetWindow(nint hwnd, uint command);
    [DllImport("user32.dll")] static extern nint SendMessageTimeoutW(nint hwnd, uint msg, nint wp,
        nint lp, uint flags, uint timeout, out nint reply);

    bool AutomaticTools()
    {
        if (disposed || process.WaitOne(0) || dockOwner == null || dockOwner.IsDisposed ||
            dockOwner.Disposing || !dockOwner.IsHandleCreated) return false;
        var parent = GetProp(owner, "Macdows.WindowStyler.Host.Parent.v2");
        return parent != 0 && GetProp(parent, "Macdows.WindowStyler.Wpf.AutomaticDialogs.v1") == parent;
    }

    // A native toolbar close destroys the form. Its manager may build a
    // fresh caption for that very toolbar during the next show.
    void Reopen(Form next)
    {
        bool accepted = false;
        try
        {
            if (!CanOpen(next)) return;
            dockOwner!.HandleDestroyed -= Abandon;
            form = next;
            if (!Publish()) return;
            form.HandleDestroyed += Stop;
            var adopt = RegisterWindowMessage("Macdows.WindowStyler.Startup.Adopt.v1");
            accepted = adopt != 0 && SendMessageTimeoutW(owner, adopt, 283, WindowHandle, 3, 150, out var reply) != 0 && reply == 1;
        }
        catch (Exception) { }
        finally { if (!accepted) Dispose(); }
    }

    nint dockController;
    [MethodImpl(MethodImplOptions.NoInlining)]
    void RegisterDockManager()
    {
        dockOwner = form;
        if (!AutomaticTools() || GetProp(WindowHandle, Tools) != 0) return;
        var controller = GetProp(owner, "Macdows.WindowStyler.Host.Parent.v2");
        if (controller == 0) return;
        observer = UltraFloatingTitle.Watch(form, CanOpen, OpenTool, ReleaseDockManager);
        if (observer == null) return;
        if (SetProp(WindowHandle, Tools, controller)) dockController = controller;
        else ReleaseDockManager();
    }

    void ReleaseDockManager()
    {
        if (dockController != 0 && WindowHandle != 0 && GetProp(WindowHandle, Tools) == dockController)
            RemoveProp(WindowHandle, Tools);
        dockController = 0;
        observer?.Dispose();
        observer = null;
    }

    // Keep the optional Infragistics type references out of the ordinary
    // Forms path. Only a loaded vendor frame can request the typed bridge.
    static bool IsFloating(Form form)
    {
        for (var type = form.GetType(); type != null && type != typeof(Form); type = type.BaseType)
            if (type.FullName == "Infragistics.Win.UltraWinToolbars.FloatingToolbarWindowBase" &&
                type.Assembly.GetName().Name == "Infragistics2.Win.UltraWinToolbars.v11.1") return true;
        return false;
    }
    [MethodImpl(MethodImplOptions.NoInlining)]
    static bool SupportsFloating(Form form) => UltraFloatingTitle.Supports(form);
    [MethodImpl(MethodImplOptions.NoInlining)]
    static IFloatingLease? AttachFloating(Form form) => UltraFloatingTitle.Attach(form);
    [MethodImpl(MethodImplOptions.NoInlining)]
    static bool HasRibbon(Form form) => UltraRibbonTitle.Find(form) != null;

    [MethodImpl(MethodImplOptions.NoInlining)]
    bool StartRibbon()
    {
        ribbon = UltraRibbonTitle.Attach(form);
        if (ribbon == null) return false;
        // StandardWithRibbon replaces the visible controls but USER32
        // still exposes the original WS_CAPTION through its own provider.
        if (ribbon.Integrated && !form.HelpButton && form.IsHandleCreated)
        {
            ribbonWindow = form.Handle;
            ribbonFrame = new Macdows.WpfInline.NativeCaptionAccess();
            ribbonFrame.Sync(ribbonWindow, true);
            if (!ribbonFrame.RetiredFrame || !form.IsHandleCreated || form.Handle != ribbonWindow) return false;
            ribbonFrame.SyncBorder(ribbonWindow);
        }
        return true;
    }
#endif
    // Hold only the managed layout between HWNDs. A fresh request through
    // the normal controller path must authorize the replacement window.
    static readonly ConditionalWeakTable<Form, Entry> pending = new();
    bool disposed, awaiting;
    int recreation;
    FirstPaint? firstPaint;

    // During recreation a synchronous Refresh can precede a queued callback.
    // Restore the real buttons before the strip paints an unclaimed title.
    sealed class FirstPaint : NativeWindow, IDisposable
    {
        readonly Control bar;
        readonly Entry entry;
        bool painting;

        internal FirstPaint(Entry entry, Control bar)
        {
            this.entry = entry;
            this.bar = bar;
            if (bar.IsHandleCreated) AssignHandle(bar.Handle);
            bar.HandleCreated += Created;
        }

        void Created(object? sender, EventArgs e)
        {
            if (Handle == IntPtr.Zero) AssignHandle(bar.Handle);
        }

        protected override void WndProc(ref Message message)
        {
            const int Paint = 0x000F, Print = 0x0317, PrintClient = 0x0318;
            if (!entry.awaiting || message.Msg is not (Paint or Print or PrintClient))
            {
                base.WndProc(ref message);
                return;
            }
            painting = true;
            try
            {
                entry.Dispose();
                if (Handle == message.HWnd) base.WndProc(ref message);
            }
            finally
            {
                painting = false;
                Dispose();
            }
        }

        public void Dispose()
        {
            bar.HandleCreated -= Created;
            if (!painting && Handle != IntPtr.Zero) ReleaseHandle();
        }
    }

    Entry(Form form, nint owner, nint process)
    {
        this.form = form;
        restore = new ManagedRestore(Dispose);
        this.owner = owner;
        this.process = new OwnerWait(process);
    }

    static Form? Resolve(string[] fields)
    {
        if (fields.Length != 3 || fields[2] != "283" ||
            Control.FromHandle(ParseHandle(fields[0])) is not Form form || form.InvokeRequired ||
            !form.IsHandleCreated || form.IsDisposed || form.Disposing)
            return null;
        if (pending.TryGetValue(form, out var prior))
            return prior.awaiting && prior.owner == ParseHandle(fields[1]) &&
                !prior.process.WaitOne(0) && prior.title?.CanResume() == true ? form : null;
#if STYLER_ULTRA
        if (IsFloating(form)) return SupportsFloating(form) ? form : null;
        if (HasDockArea(form) && HasRibbon(form)) return form;
#endif
        if (PageHeaderTitle.WindowType(form) is { } window)
            return PageHeaderTitle.Find(form, window) != null ? form : null;
        if (MaterialTitle.WindowType(form) is { } material)
            return MaterialTitle.Supports(form, material) ? form : null;
        return NotificationTitle.Frame.Supports(form) || TitleStrip.Supports(form) || DocumentTitle.Supports(form) || DockedFrame.Supports(form) ? form : null;
    }

    static nint ParseHandle(string text) => IntPtr.Size == 4
        ? new IntPtr(unchecked((int)uint.Parse(text))) : new IntPtr(long.Parse(text));

#if !NETFRAMEWORK
    [UnmanagedCallersOnly]
    public static int CoreProbe(nint data, int length) => Probe(Marshal.PtrToStringUni(data, length)!);

    [UnmanagedCallersOnly]
    public static int CoreAttach(nint data, int length) => Attach(Marshal.PtrToStringUni(data, length)!);
#endif
    static bool AnchoredEditor(Form form)
    {
        // A four-edge data view and bottom commands share the entire client
        // area. Keep their anchors intact and delegate only the USER32 frame.
        if (form.IsMdiContainer || form.MainMenuStrip != null || form.Controls.Count < 3 ||
            form.AcceptButton is not Button accept || form.CancelButton is not Button cancel ||
            accept == cancel || accept.Parent != form || cancel.Parent != form) return false;
#if NETFRAMEWORK
        if (form.Menu != null) return false;
#endif
        bool view = false;
        foreach (Control c in form.Controls)
        {
            if (c.IsDisposed || c.Dock != DockStyle.None) return false;
            if (c is Button && (c.Anchor & (AnchorStyles.Bottom | AnchorStyles.Top)) == AnchorStyles.Bottom)
                continue;
            if (view || c.Anchor != (AnchorStyles.Top | AnchorStyles.Bottom | AnchorStyles.Left | AnchorStyles.Right))
                return false;
            view = c is DataGridView or ListBox;
#if NETFRAMEWORK
            view |= c is DataGrid;
#endif
            if (!view) return false;
        }
        return view;
    }

    // A non-docked panel of ordinary controls cannot participate in the
    // caption dock pass. Keep its entire client layout in the original Form
    // and change only the system frame. Never infer roles from button text.
    static bool ActionPanel(Form f)
    {
        if (f.IsMdiContainer || f.Controls.Count != 1 || f.Controls[0] is not Panel panel ||
            panel.GetType() != typeof(Panel) || panel.Dock != DockStyle.None || panel.IsDisposed ||
            panel.Disposing || !panel.Visible || panel.AutoScroll || panel.AutoSize ||
            !f.ClientRectangle.Contains(panel.Bounds)) return false;
#if NETFRAMEWORK
        if (f.Menu != null) return false;
#endif
        bool command = false;
        foreach (Control item in panel.Controls)
        {
            if (item.IsDisposed || item.Disposing || item.HasChildren || item.Dock != DockStyle.None) return false;
            var kind = item.GetType();
            if (kind == typeof(Button)) command |= item.Visible;
            else if (kind != typeof(Label) && kind != typeof(TextBox) && kind != typeof(CheckBox) &&
                     kind != typeof(RadioButton)) return false;
        }
        return command;
    }

    static bool NativeClientFrame(string argument)
    {
        try
        {
            var fields = argument.Split('|');
            if (fields.Length != 3 || fields[2] != "283" ||
                Control.FromHandle(ParseHandle(fields[0])) is not Form f || f.InvokeRequired ||
                !f.IsHandleCreated || f.IsDisposed || f.Disposing || !f.TopLevel || f.IsMdiChild ||
                f.FormBorderStyle != FormBorderStyle.Sizable || !f.ControlBox || f.HelpButton ||
                f.Region != null || f.AutoScroll || f.AutoSize || pending.TryGetValue(f, out _)) return false;
            if (PageHeaderTitle.WindowType(f) != null || MaterialTitle.WindowType(f) != null) return false;
            if (f.MainMenuStrip == null) return AnchoredEditor(f) || ActionPanel(f);
            // An empty MDI client can become an anchored split pane when
            // the first page opens. Both retain the same MenuStrip.
            if (f.MainMenuStrip is not { Dock: DockStyle.Top, GripStyle: ToolStripGripStyle.Hidden } menu ||
                menu.Parent != f || menu.IsDisposed || menu.Name == "PART_TitleBar" ||
                f.Controls.Count != (f.IsMdiContainer ? 3 : 2)) return false;
            SplitContainer? body = null;
            foreach (Control c in f.Controls)
            {
                if (c == menu || (c is MdiClient area && area.Controls.Count == 0)) continue;
                if (body != null || c is not SplitContainer split || split.Dock != DockStyle.None ||
                    split.Anchor != (AnchorStyles.Left | AnchorStyles.Top | AnchorStyles.Right | AnchorStyles.Bottom))
                    return false;
                body = split;
            }
            return body != null && !body.IsDisposed;
        }
        catch { return false; }
    }
    const int UseNativeFrame = 0x4d464d31;
    public static int ProbeWithFrame(string argument) => NativeClientFrame(argument) ? UseNativeFrame : Probe(argument);
    public static int AttachWithFrame(string argument) => NativeClientFrame(argument) ? UseNativeFrame : Attach(argument);
#if !NETFRAMEWORK
    [UnmanagedCallersOnly]
    public static int CoreProbeWithFrame(nint data, int length) => ProbeWithFrame(Marshal.PtrToStringUni(data, length)!);
    [UnmanagedCallersOnly]
    public static int CoreAttachWithFrame(nint data, int length) => AttachWithFrame(Marshal.PtrToStringUni(data, length)!);
#endif
    public static int Probe(string argument)
    {
        try { return Resolve(argument.Split('|')) == null ? Unsupported : 0; }
        catch { return Unsupported; }
    }

    public static int Attach(string argument)
    {
        Entry? entry = null;
        try
        {
            var fields = argument.Split('|');
            var form = Resolve(fields);
            if (form == null) return Unsupported;
            if (GetProp(form.Handle, Owner) != 0) return 183;
            var owner = ParseHandle(fields[1]);
            if (GetWindowThreadProcessId(owner, out var pid) == 0) return 5;
            if (pending.TryGetValue(form, out var prior))
            {
                entry = prior;
                entry.EndHandoff();
                if (entry.Publish() && entry.title?.ResumeInput() == true) return 0;
            }
            else
            {
                var process = OpenProcess(0x100000, false, pid);
                if (process == 0) return 5;
                entry = new Entry(form, owner, process);
                if (entry.Start()) return 0;
            }
        }
        catch { }
        try { entry?.Dispose(); } catch { }
        return Unsupported;
    }

    DockedFrame? Frame => title as DockedFrame ?? (title as DocumentTitle)?.Frame;

    MdiMessages? mdiMessages;
    nint WindowHandle => mdiMessages?.Handle ?? Handle;

    bool PublishTitle()
    {
        if (title is DocumentTitle documents)
        {
            if (Frame?.Attached != true && !documents.NativeFrame)
            {
                if (GetProp(WindowHandle, FramePending) == 2) return true;
                RemoveProp(WindowHandle, Inline);
                return SetProp(WindowHandle, FramePending, 2);
            }
            if (GetProp(WindowHandle, Inline) == Kind) return true;
            RemoveProp(WindowHandle, FramePending);
        }
        return SetProp(WindowHandle, Inline, Kind);
    }

    void EndMdiEdit()
    {
        if (title == null || title.Editing) return;
        if (!disposed && WindowHandle != IntPtr.Zero && GetProp(WindowHandle, Owner) == owner) PublishTitle();
        restore.EndEdit();
    }

    bool Publish()
    {
        // Startup adds a comctl32 observer for uncaptioned modal editors.
        // Share its subclass chain so release cannot reinstall a stale
        // NativeWindow delegate or bypass the observer on WM_ENABLE.
        if (title is PageHeaderTitle or MaterialTitle || title is DocumentTitle { NativeFrame: true } ||
            GetProp(owner, "Macdows.WindowStyler.StartupHook.v1") != 0)
        {
            mdiMessages = new MdiMessages(form.Handle, WndProc);
            if (mdiMessages.Handle == 0) return false;
        }
        else AssignHandle(form.Handle);
        title?.WindowEnabled(IsWindowEnabled(WindowHandle));
        title?.WindowSized(form.WindowState);
        if (!SetProp(WindowHandle, Owner, owner) || !PublishTitle() ||
            !SetProp(WindowHandle, Adapter, 283) || !restore.Publish(WindowHandle, owner)) return false;
#if STYLER_ULTRA
        if (floating == null && HasDockArea(form)) RegisterDockManager();
        if (ribbon is { Integrated: false } && mdiMessages != null && !form.Visible)
            form.Shown += CheckRibbonRoute;
#endif
        return true;
    }

    bool Start()
    {
#if STYLER_ULTRA
        if (IsFloating(form))
        {
            floating = AttachFloating(form);
            if (floating == null) return false;
            dockOwner = Control.FromHandle(GetWindow(form.Handle, 4)) as Form;
        }
        else if (HasDockArea(form) && HasRibbon(form))
        {
            if (!StartRibbon()) return false;
        }
        else
#endif
        if (PageHeaderTitle.WindowType(form) is { } window)
        {
            var row = PageHeaderTitle.Find(form, window);
            if (row == null) return false;
            title = new PageHeaderTitle(form, row, window, restore.EndEdit);
            if (!title.Attached) return false;
        }
        else if (MaterialTitle.WindowType(form) is { } material)
        {
            if (!MaterialTitle.Supports(form, material)) return false;
            title = new MaterialTitle(form, material, restore.EndEdit);
            if (!title.Attached) return false;
        }
        else if (DocumentTitle.Supports(form))
            title = new DocumentTitle(form, EndMdiEdit);
        else
        {
            title = NotificationTitle.Frame.Supports(form)
                ? new NotificationTitle.Frame(form, restore.EndEdit)
                : DockedFrame.Supports(form)
                ? new DockedFrame(form, restore.EndEdit)
                : new TitleStrip(form, restore.EndEdit);
            if (!title.Attached) return false;
        }
        if (!Publish()) return false;
        form.HandleDestroyed += Stop;
        WatchHost();
        return true;
    }

    void WatchHost()
    {
        wait = ThreadPool.RegisterWaitForSingleObject(process, (_, _) =>
        {
            try { form.BeginInvoke(new Action(() => restore.Request(title?.Editing == true))); }
            catch (InvalidOperationException) { /* The HWND was destroyed. */ }
        }, null, Timeout.Infinite, true);
    }

    void Stop(object? sender, EventArgs args)
    {
#if STYLER_ULTRA
        if (floating != null && AutomaticTools())
        {
            form.HandleDestroyed -= Stop;
            Unpublish();
            form = dockOwner!;
            form.HandleDestroyed += Abandon;
            if (floating.AwaitReopen(Reopen, Dispose)) return;
            Dispose();
            return;
        }
#endif
        // USER32 destroys the implicit MDI menu with its HWND. A recreated
        // frame gets a fresh native session on its own before-show callback.
        if (!form.RecreatingHandle || form.Disposing || form.IsDisposed || title == null || title.Editing ||
            title is DocumentTitle { NativeFrame: true })
        {
            Dispose();
            return;
        }
        ++recreation;
        if (awaiting)
        {
            firstPaint?.Dispose();
            firstPaint = null;
            return;
        }
        title.SuspendInput();
        Unpublish();
        awaiting = true;
        pending.Add(form, this);
        form.HandleCreated += ReplacementCreated;
        form.Disposed += Abandon;
    }

    void ReplacementCreated(object? sender, EventArgs args)
    {
        // The normal before-show callback may follow HandleCreated. If the
        // new HWND is excluded or the controller stopped, restore once.
        if (!awaiting || title?.PaintSurface is not { IsDisposed: false } bar) { Dispose(); return; }
        int current = recreation;
        try
        {
            firstPaint = new FirstPaint(this, bar);
            form.BeginInvoke(new Action(() => {
                if (awaiting && recreation == current) Dispose();
            }));
        }
        catch (InvalidOperationException) { Dispose(); }
    }

    void Abandon(object? sender, EventArgs args) => Dispose();

    void EndHandoff()
    {
        if (!awaiting) return;
        awaiting = false;
        firstPaint?.Dispose();
        firstPaint = null;
        pending.Remove(form);
        form.HandleCreated -= ReplacementCreated;
        form.Disposed -= Abandon;
    }

    protected override void WndProc(ref Message message)
    {
#if STYLER_ULTRA
        if (!disposed && ribbonFrame != null && ribbonWindow == message.HWnd &&
            ribbonFrame.RetiredInput((uint)message.Msg, message.WParam, out var ignored))
        {
            message.Result = ignored;
            return;
        }
        // Only the integrated Ribbon owns OBJID_TITLEBAR. The existing client,
        // menu, help and window providers keep handling their own requests.
        if (message.Msg == 0x003D && ribbon != null && unchecked((int)message.LParam.ToInt64()) == -2 && !disposed)
        {
            var result = ribbon.TitleObject(message.WParam);
            if (result != IntPtr.Zero) { message.Result = result; return; }
        }
        if (dockController != 0 && message.Msg == StopTools && message.WParam == dockController && !AutomaticTools())
        {
            ReleaseDockManager();
            message.Result = IntPtr.Zero;
            return;
        }
        if (observingController != 0)
        {
            if (message.Msg == StopTools && message.WParam == observingController && !AutomaticTools())
            {
                Dispose();
                message.Result = IntPtr.Zero;
                return;
            }
            MdiMessages.Next(ref message);
            return;
        }
#endif
        if (!disposed && message.Msg == 6 && (message.WParam.ToInt64() & 0xffff) == 0)
        {
            var child = message.LParam;
            var lease = restore.DialogLease(child);
            if (lease != IntPtr.Zero && Control.FromHandle(child) is Form dialog && dialog.TopLevel && !dialog.IsMdiChild)
            {
                try
                {
                    form.BeginInvoke(new Action(() => {
                        if (!disposed && !dialog.IsDisposed && !dialog.Disposing && dialog.IsHandleCreated &&
                            dialog.Handle == child && dialog.ControlBox && dialog.Visible)
                            restore.PresentDialog(child, lease);
                    }));
                }
                catch (InvalidOperationException) { } // The owner closed during activation.
            }
        }
        if (!disposed && FormsTitle.InterruptsPress(message)) title?.CancelPress();
        if (!disposed && title is PageHeaderTitle page && page.Before(ref message)) return;
        if (!disposed && title is MaterialTitle material && material.Before(ref message)) return;
        if (!disposed && Frame is { } frame && frame.Before(ref message)) return;
        // ShowDialog can disable the native owner without changing the
        // managed ToolStrip. Invalidate before any application callback runs.
        const int Size = 0x0005, Enable = 0x000A;
        if (message.Msg == Enable) title?.WindowEnabled(message.WParam != IntPtr.Zero);
        // SIZE_RESTORED, SIZE_MINIMIZED and SIZE_MAXIMIZED match FormWindowState.
        // SIZE_MAXSHOW and SIZE_MAXHIDE describe changes to another window.
        if (message.Msg == Size && message.WParam.ToInt64() is >= 0 and <= 2)
            title?.WindowSized((FormWindowState)(int)message.WParam);
        if (message.Msg == Query) { message.Result = new IntPtr(Ack); return; }
        if (message.Msg == Detach || message.Msg == ManagedRestore.Queued)
        {
            message.Result = restore.Receive(message.Msg == ManagedRestore.Queued,
                message.WParam, message.LParam, title?.Editing == true);
            return;
        }
        if (message.Msg == Diagnostics)
        {
            int key = unchecked((int)message.WParam);
            int value = key == 13 ? Kind : title?.Metric(key, unchecked((int)message.LParam)) ?? 0;
#if STYLER_ULTRA
            if (key is 9 or 10 or 12 or 15 or 16 or 17 && (ribbon ?? (IToolbarTitle?)floating) is { } toolbar)
                value = toolbar.Metric(key, unchecked((int)message.LParam));
#endif
            message.Result = new IntPtr(value);
            return;
        }
        if (mdiMessages != null) MdiMessages.Next(ref message);
        else base.WndProc(ref message);
        if (!disposed && Frame is { } docked) docked.After(ref message);
        if (!disposed && title is PageHeaderTitle row) row.After(ref message);
        if (!disposed && title is MaterialTitle status) status.After(ref message);
#if STYLER_ULTRA
        if (!disposed && ribbonFrame != null && ribbonWindow == message.HWnd)
        {
            message.Result = ribbonFrame.AfterCaption(ribbonWindow, (uint)message.Msg,
                message.WParam, message.LParam, message.Result);
            if (message.Msg == 0x7c) ribbonFrame.GuardRefresh(message.WParam, message.LParam);
            else if (message.Msg == 0x24) ribbonFrame.PreserveWorkArea(message.LParam);
        }
#endif
    }

    public void Dispose()
    {
        if (disposed) return;
        disposed = true;
        form.HandleDestroyed -= Stop;
        EndHandoff();
        wait?.Unregister(null);
        process.Dispose();
        try
        {
#if STYLER_ULTRA
            form.Shown -= CheckRibbonRoute;
            if (dockOwner != null) dockOwner.HandleDestroyed -= Abandon;
            ReleaseDockManager();
            floating?.Dispose();
            try
            {
                if (ribbonFrame != null && !form.IsDisposed && !form.Disposing &&
                    form.IsHandleCreated && form.Handle == ribbonWindow)
                    ribbonFrame.Sync(ribbonWindow, false);
            }
            finally { ribbon?.Dispose(); }
#endif
            title?.Dispose();
        }
        finally { Unpublish(); }
    }

    void Unpublish()
    {
#if STYLER_ULTRA
        if (dockController != 0) ReleaseDockManager();
        if (observingController != 0)
        {
            if (WindowHandle != 0 && GetProp(WindowHandle, Tools) == observingController)
                RemoveProp(WindowHandle, Tools);
            mdiMessages?.Dispose();
            mdiMessages = null;
            return;
        }
#endif
        restore.Unpublish();
        var hwnd = WindowHandle;
        if (hwnd != IntPtr.Zero && GetProp(hwnd, Owner) == owner)
        {
            RemoveProp(hwnd, Owner);
            if (title is DocumentTitle) RemoveProp(hwnd, FramePending);
            RemoveProp(hwnd, Inline);
            RemoveProp(hwnd, Adapter);
            RemoveProp(hwnd, "Macdows.WindowStyler.AttachTiming.v1");
            RemoveProp(hwnd, "Macdows.WindowStyler.Startup.Synchronous.v1");
        }
        mdiMessages?.Dispose();
        mdiMessages = null;
        if (Handle != IntPtr.Zero) ReleaseHandle();
    }
}
