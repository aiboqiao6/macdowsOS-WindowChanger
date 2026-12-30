using System;
using System.Drawing;
using System.Linq;
using System.Windows.Forms;
using System.Windows.Input;
using System.Runtime.InteropServices;
using Macdows.WinFormsInline;

sealed class TitleStripFixture : Form
{
    sealed class ActionCommand : ICommand
    {
        public event EventHandler? CanExecuteChanged;
        public bool Active = true;
        public object? Received;
        public int Runs;
        public bool CanExecute(object? parameter) => Active;
        public void Execute(object? parameter) { Runs++; Received = parameter; }
        public void Change(bool active)
        {
            Active = active;
            CanExecuteChanged?.Invoke(this, EventArgs.Empty);
        }
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool SetProp(nint hwnd, string name, nint value);
    static readonly string[] names = { "PART_CloseButton", "PART_MinimizeButton", "PART_MaximizeRestoreButton" };
    bool first = true;
    bool withChild;
    bool withMenuChild;
    int menuClicks;
    readonly ToolStripTextBox search = new() { Text = "kept" };
    readonly ToolStripButton menu = new("Menu");
    readonly ToolStrip title = new() { Name = "PART_TitleBar", Dock = DockStyle.Top, GripStyle = ToolStripGripStyle.Hidden,
        LayoutStyle = ToolStripLayoutStyle.HorizontalStackWithOverflow };
    readonly ToolStripButton[] originals = names.Select(name => new ToolStripButton(name) { Name = name,
#if !NETFRAMEWORK
        Command = name == names[2] ? new ActionCommand() : null, CommandParameter = name,
#endif
        Alignment = ToolStripItemAlignment.Right }).ToArray();

    TitleStripFixture()
    {
        FormBorderStyle = FormBorderStyle.None;
        Text = "Windows Forms original ToolStrip";
        Size = new Size(840, 420);
        menu.Click += (_, _) => menuClicks++;
        title.Items.Add(menu);
        title.Items.Add(search);
        title.Items.AddRange(originals);
        Controls.Add(title);
        title.Paint += (_, _) =>
        {
            if (!first || !Visible) return;
            first = false;
            SetProp(Handle, "Macdows.WindowStyler.Sample.FirstVisiblePaint", IsLeading() ? 2 : 1);
        };
    }

    ToolStrip Lights => (ToolStrip)((ToolStripControlHost)title.Items[0]).Control;

    bool IsLeading() => title.Items.Count == 6 && title.Items[0].Name == "MacdowsTitleLights" &&
        Lights.Items.Count == 3 && Lights.Items[0].Bounds.Left < Lights.Items[1].Bounds.Left &&
        Lights.Items[1].Bounds.Left < Lights.Items[2].Bounds.Left &&
        Lights.Items[2].Bounds.Right <= Lights.ClientSize.Width &&
        title.Items[0].Bounds.Right <= menu.Bounds.Left && title.Items[0].Bounds.Right <= search.Bounds.Left &&
        title.Items[0].Bounds.Left == 0 && Lights.Items[0].Bounds.Left == 0 &&
        originals.All(b => !b.Available && !b.Enabled);

    void Check(bool valid, string scenario)
    {
        if (!valid) throw new InvalidOperationException(scenario + " " + string.Join(" ", title.Items.Cast<ToolStripItem>()
            .Select(i => (i.Name ?? i.Text) + "=" + i.Bounds.Left + "/" + i.Available + "/" + i.Enabled)));
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern nint GetProp(nint hwnd, string name);

    // Controller-driven test. Only these observations convert to screen space;
    // comparing logical item indices alone misses a mirrored HWND.
    // The private controller driver can request a real restore from inside
    // a title edit, after both mirror recreations. Observe the adapter's
    // replies on the final HWND only. No input is sent to other desktops.
    RestoreObserver? observer;
    sealed class RestoreObserver : NativeWindow
    {
        readonly uint trigger, detach = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),
            queue = RegisterWindowMessage("Macdows.WindowStyler.QueuedDetach.v1");
        readonly nint controller;
        readonly TitleStripFixture form;
        readonly Action<string> write;
        int sync, posted;
        bool busy, held, invoked;

        internal RestoreObserver(TitleStripFixture form, nint controller, string signal, Action<string> write)
        {
            this.form = form;
            this.controller = controller;
            this.write = write;
            trigger = RegisterWindowMessage(signal);
            AssignHandle(form.Handle);
        }

        protected override void WndProc(ref Message m)
        {
            const string leaseKey = "Macdows.WindowStyler.OwnerLease.v1";
            var window = Handle;
            if (m.Msg == trigger && trigger != 0 && !invoked)
            {
                invoked = true;
                var owner = GetProp(window, "Macdows.WindowStyler.Owner.v1");
                var token = GetProp(window, leaseKey);
                if (token == 0 || GetProp(owner, "Macdows.WindowStyler.Host.Parent.v2") != controller) return;
                var original = form.originals[1];
                void DuringEdit(object? sender, EventArgs args)
                {
                    if (original.Enabled || sync != 0) return;
                    SendMessage(controller, 0x111, 105, 0);
                    Application.DoEvents();
                    held = GetProp(window, leaseKey) == token && form.title.Items[0].Name == "MacdowsTitleLights";
                }
                original.EnabledChanged += DuringEdit;
                try { original.Enabled = true; }
                finally { original.EnabledChanged -= DuringEdit; }
                bool restored = GetProp(window, leaseKey) == 0 && form.title.Items[0] == form.menu &&
                    form.originals.All(b => b.Enabled && b.Available);
                write($"controller sync={sync} posted={posted} busy={busy} held={held} restored={restored}");
                m.Result = new IntPtr(sync == 1 && posted == 1 && busy && held && restored ? 1 : 0);
                ReleaseHandle();
                return;
            }
            if (m.Msg == detach || m.Msg == queue)
            {
                bool current = m.WParam == GetProp(window, "Macdows.WindowStyler.Owner.v1") &&
                    m.LParam != IntPtr.Zero && m.LParam == GetProp(window, leaseKey);
                if (current && m.Msg == queue) ++posted;
                if (current && m.Msg == detach) ++sync;
                base.WndProc(ref m);
                if (current && m.Msg == detach) busy = m.Result.ToInt64() == 0x4D414358;
                return;
            }
            base.WndProc(ref m);
        }
    }

    void ObserveRecreation(string log, string? signal, nint controller)
    {
        void Write(string value) => System.IO.File.AppendAllText(log, value + Environment.NewLine);
        RightToLeft = RightToLeft.Yes;
        int generation = 0, visible = 0, enabled = 0, clicks = 0, bad = 0;
        ToolStrip? initial = null;
        nint previous = 0;
        var registrations = new System.Collections.Generic.HashSet<nint>();
        HandleCreated += (_, _) => {
            ++generation;
            first = true;
        };
        originals[0].AvailableChanged += (_, _) => { if (initial != null && originals[0].Available) ++visible; };
        originals[0].EnabledChanged += (_, _) => { if (initial != null && originals[0].Enabled) ++enabled; };
        originals[0].Click += (_, _) => ++clicks;
        int step = 0;
        bool rebuildOnClick = true;
        title.ItemClicked += (_, e) => {
            if (rebuildOnClick && e.ClickedItem == originals[0])
            {
                rebuildOnClick = false;
                RightToLeftLayout = true;
            }
        };
        title.Paint += (_, _) => {
            if (!Visible || previous == Handle || step > 2) return;
            previous = Handle;
            var lights = title.Items[0] is ToolStripControlHost h ? h.Control as ToolStrip : null;
            var root = RectangleToScreen(ClientRectangle);
            var bar = title.RectangleToScreen(title.ClientRectangle);
            var red = lights == null ? Rectangle.Empty : lights.RectangleToScreen(lights.Items[0].Bounds);
            var owned = GetProp(Handle, "Macdows.WindowStyler.Owner.v1") != 0;
            var left = red.Left == bar.Left && bar.Left == root.Left && red.Width > 0;
            if (initial == null) initial = lights;
            var registration = GetProp(Handle, "Macdows.WindowStyler.OwnerLease.v1");
            bool fresh = registration != 0 && registrations.Add(registration);
            bool valid = fresh && owned && left && IsLeading() && initial == lights && visible == 0 && enabled == 0 &&
                GetProp(Handle, "Macdows.WindowStyler.AttachTiming.v1") == 1 &&
                GetProp(Handle, "Macdows.WindowStyler.Startup.Synchronous.v1") != 0;
            Write($"paint step={step} generation={generation} hwnd={Handle} mirror={RightToLeftLayout} " +
                $"owner={owned} fresh={fresh} sameGroup={initial == lights} root={root} title={bar} red={red} " +
                $"visible={visible} enabled={enabled} valid={valid}");
            if (!valid) ++bad;
            int seen = step++;
            BeginInvoke(new Action(() => {
                try
                {
                    if (lights == null) throw new InvalidOperationException("missing control group");
                    if (seen == 0)
                    {
                        lights.Items[0].PerformClick();
                        return;
                    }
                    if (seen == 1)
                    {
                        Mouse(lights, "OnMouseDown");
                        Check(lights.Items[0].Pressed, "pending press");
                        RightToLeftLayout = false;
                        return;
                    }
                    Mouse(lights, "OnMouseUp");
                    int stale = clicks;
                    menu.PerformClick();
                    lights.Items[0].PerformClick();
                    Write($"complete paints={step} bad={bad} stale={stale} clicks={clicks} menu={menuClicks} text={search.Text}");
                    if (signal != null)
                    {
                        if (controller != 0) observer = new RestoreObserver(this, controller, signal, Write);
                        using var done = System.Threading.EventWaitHandle.OpenExisting(signal);
                        done.Set();
                    }
                }
                catch (Exception e) { Write("exception " + e); }
            }));
        };
        FormClosing += (_, _) => Write($"closing restored={originals.All(b => b.Enabled && b.Available)} " +
            $"count={title.Items.Count} visible={visible} enabled={enabled}");
    }

    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern uint RegisterWindowMessage(string name);
    [DllImport("user32.dll")] static extern nint SendMessage(nint hwnd, uint id, nint w, nint l);

    [DllImport("user32.dll")] static extern bool PostMessageW(nint hwnd, uint id, nint w, nint l);

    void VerifyQueuedRestore(string assembly)
    {
        const string ownerKey = "Macdows.WindowStyler.Owner.v1", leaseKey = "Macdows.WindowStyler.OwnerLease.v1";
        var entry = System.Reflection.Assembly.LoadFrom(assembly).GetType("Macdows.WinFormsInline.Entry", true)!;
        using var owner = new Form();
        int Attach() => (int)entry.GetMethod("Attach")!.Invoke(null, new object[] { $"{Handle}|{owner.Handle}|283" })!;
        var release = RegisterWindowMessage("Macdows.WindowStyler.Detach.v1");
        var queue = RegisterWindowMessage("Macdows.WindowStyler.QueuedDetach.v1");
        Show();
        Check(Attach() == 0 && IsLeading(), "initial attach");
        var prior = GetProp(Handle, leaseKey);
        Check(SendMessage(Handle, release, owner.Handle, 0) == 0x4D414357 && Attach() == 0, "reattach same owner");
        var lease = GetProp(Handle, leaseKey);
#if !NETFRAMEWORK
        var firstHandle = Handle;
        var currentLights = Lights;
        RecreateHandle();
        Check(Handle != firstHandle && GetProp(Handle, leaseKey) == 0 && Attach() == 0 &&
              Lights == currentLights, "only reauthorize the replacement HWND");
        var replacement = GetProp(Handle, leaseKey);
        Check(replacement != 0 && replacement != lease && PostMessageW(Handle, queue, owner.Handle, lease),
              "the old HWND cannot release the replacement");
        Application.DoEvents();
        Check(GetProp(Handle, leaseKey) == replacement && Lights == currentLights,
              "ignore actual queued request for previous HWND");
        lease = replacement;
        Console.WriteLine("PASS handle recreated, same lights and independent registration");
#endif
        if (prior != 0) SendMessage(Handle, release, owner.Handle, prior);
        SendMessage(Handle, queue, owner.Handle, prior);
        SendMessage(Handle, queue, Handle, lease);
        SendMessage(Handle, queue, owner.Handle, 0);
        Application.DoEvents();
        Check(GetProp(Handle, ownerKey) == owner.Handle && IsLeading(), "ignore stale, foreign and empty requests");
        int seen = 0;
        bool busy = false, retained = false;
        originals[0].EnabledChanged += (_, _) => {
            if (originals[0].Enabled || seen != 0) return;
            ++seen;
            busy = SendMessage(Handle, release, owner.Handle, lease) == 0x4D414358;
            if (lease != 0 && PostMessageW(Handle, queue, owner.Handle, lease))
            {
                // A nested message loop can consume the request before the
                // ToolStrip has finished editing its collection.
                Application.DoEvents();
                retained = GetProp(Handle, ownerKey) == owner.Handle;
            }
        };
        originals[0].Enabled = true;
        Application.DoEvents();
        menu.PerformClick();
        bool restored = GetProp(Handle, ownerKey) == 0 && GetProp(Handle, leaseKey) == 0 &&
            originals.All(b => b.Enabled && b.Available) && title.Items[0] == menu && title.Items.Count == 5 &&
            menuClicks == 1 && search.Text == "kept";
        Console.WriteLine($"Forms handoffs={seen} busy={busy} registered={lease != 0 && prior != lease} " +
            $"retained={retained} restored={restored}");
        Check(seen == 1 && busy && retained && restored && lease != 0 && prior != lease,
              "restore the active strip after suppression");
    }

    void VerifyExpiredHandle(string assembly)
    {
        const string ownerKey = "Macdows.WindowStyler.Owner.v1";
        var entry = System.Reflection.Assembly.LoadFrom(assembly).GetType("Macdows.WinFormsInline.Entry", true)!;
        int Request(string operation, Form controller) => (int)entry.GetMethod(operation)!.Invoke(null,
            new object[] { $"{Handle}|{controller.Handle}|283" })!;
        using var owner = new Form();
        using var other = new Form();
        Show();
        Check(Request("Attach", owner) == 0 && IsLeading(), "initial attach");
        int clicks = 0, badPaints = 0, paints = 0;
        originals[0].Click += (_, _) => ++clicks;
        bool Original() => title.Items.Count == 5 && originals.All(x => x.Available && x.Enabled) &&
            GetProp(Handle, ownerKey) == 0 && title.Items[0] == menu;
        var group = Lights;
        nint firstHandle = Handle;
        RecreateHandle();
        Check(firstHandle != Handle && GetProp(Handle, ownerKey) == 0 && Lights == group, "new handle unclaimed");
        Check(Request("Probe", other) == 50 && Request("Attach", other) == 50, "foreign handoff refused");
        group.Items[0].PerformClick();
        Check(clicks == 0 && Request("Probe", owner) == 0, "suspended click blocked");
        PaintEventHandler observe = (_, _) => { ++paints; if (!Original()) ++badPaints; };
        title.Paint += observe;
        title.Refresh();
        Application.DoEvents();
        title.Paint -= observe;
        Console.WriteLine($"unclaimed first paint count={paints} stale={badPaints} restored={Original()}");
        Check(Original() && group.IsDisposed && clicks == 0, "one-turn expiry");
        Check(paints > 0 && badPaints == 0, "no unclaimed lights on first paint");
        Check(Request("Attach", other) == 0 && GetProp(Handle, ownerKey) == other.Handle,
            "fresh owner after expiry");
        RecreateHandle();
        title.Name = "ordinary";
        Check(Request("Probe", other) == 50, "changed template rejected");
        Application.DoEvents();
        Check(Original(), "changed template restored");
        originals[0].PerformClick();
        Check(clicks == 1 && search.Text == "kept", "single original action");
        Console.WriteLine("PASS unclaimed replacement, foreign request, fresh owner, changed template and normal input");
    }

    // Route test input through the framework's own item hit testing.
    // No desktop cursor movement or simulated system input.
    static void Mouse(ToolStrip group, string method, int index = 0)
    {
        var point = group.Items[index].Bounds.Location;
        var e = new MouseEventArgs(MouseButtons.Left, 1, point.X, point.Y, 0);
        typeof(ToolStrip).GetMethod(method, System.Reflection.BindingFlags.NonPublic |
            System.Reflection.BindingFlags.Instance)!.Invoke(group, new object[] { e });
    }

    [DllImport("user32.dll")] static extern bool IsWindowEnabled(nint hwnd);

    void VerifyInterruptions(string assembly)
    {
        var entry = System.Reflection.Assembly.LoadFrom(assembly).GetType("Macdows.WinFormsInline.Entry", true)!;
        using var owner = new Form();
        Show();
        Check((int)entry.GetMethod("Attach")!.Invoke(null, new object[] { $"{Handle}|{owner.Handle}|283" })! == 0
            && IsLeading(), "attached to the original strip");
        var group = Lights;
        int notifications = 0, clicks = 0, wrong = 0, exposed = 0;
        Action? duringNotify = null;
        title.ItemClicked += (_, e) => {
            if (e.ClickedItem == menu) return;
            ++notifications;
            duringNotify?.Invoke();
        };
        foreach (var item in originals)
        {
            item.Click += (_, _) => ++clicks;
            item.AvailableChanged += (_, _) => { if (item.Available) ++exposed; };
            item.EnabledChanged += (_, _) => { if (item.Enabled) ++exposed; };
        }
        search.Select(1, 2);
        void Verify(string phase, int expectedNotices, int expectedClicks)
        {
            Console.WriteLine($"{phase} notices={notifications} clicks={clicks} state={WindowState}");
            if (notifications != expectedNotices || clicks != expectedClicks) ++wrong;
            Check(group == Lights && IsLeading() && IsWindowEnabled(Handle), phase + " title");
            notifications = clicks = 0;
        }
        void Held(string phase, int role, Action change, bool live = false)
        {
            Mouse(group, "OnMouseDown", role);
            Check(group.Items[role].Pressed, "press " + phase);
            change();
            Mouse(group, "OnMouseUp", role);
            Verify(phase, live ? 1 : 0, live ? 1 : 0);
        }
        void Modal(bool tryClick)
        {
            using var child = new Form { Text = "Owned dialog", ShowInTaskbar = false };
            bool disabled = false;
            child.Shown += (_, _) => {
                disabled = !IsWindowEnabled(Handle);
                if (tryClick) group.Items[0].PerformClick();
                child.Close();
            };
            child.ShowDialog(this);
            Check(disabled && IsWindowEnabled(Handle), "real owner suspension");
        }
        void Zoom()
        {
            WindowState = FormWindowState.Maximized;
            Check(WindowState == FormWindowState.Maximized, "external maximize");
        }
        Held("zoom", 2, Zoom);
        WindowState = FormWindowState.Normal;
        Held("zoom-return", 2, () => { Zoom(); WindowState = FormWindowState.Normal; });
        Held("resize", 2, () => { Width += 40; menu.PerformClick(); }, live: true);
        Held("minimize-return", 1, () => {
            WindowState = FormWindowState.Minimized;
            Check(WindowState == FormWindowState.Minimized, "external minimize");
            WindowState = FormWindowState.Normal;
        });
        Held("modal", 0, () => Modal(false));
        Modal(true);
        Verify("modal-invoke", 0, 0);
        duringNotify = () => Modal(false);
        group.Items[0].PerformClick();
        duringNotify = null;
        Verify("modal-in-notification", 1, 0);
        duringNotify = Zoom;
        group.Items[2].PerformClick();
        duringNotify = null;
        Verify("zoom-in-notification", 1, 0);
        Held("fresh-restore", 2, () => { }, live: true);
        WindowState = FormWindowState.Normal;
        Held("fresh-close", 0, () => { }, live: true);
#if !NETFRAMEWORK
        var command = (ActionCommand)originals[2].Command!;
        Console.WriteLine($"green commands={command.Runs}");
        if (command.Runs != 2) ++wrong;
#endif
        Console.WriteLine($"unexpected={wrong} exposed={exposed} menu={menuClicks} selection={search.SelectedText}");
        Check(exposed == 0 && menuClicks == 1 && search.SelectedText == "ep", "preserve controls");
        Check(SendMessage(Handle, RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"), owner.Handle, 0)
              == 0x4D414357 && originals.All(b => b.Enabled && b.Available) && title.Items[0] == menu, "restore");
        Check(wrong == 0, "interrupted commands");
        Console.WriteLine("PASS title interrupts, fresh input and restore");
    }

    void VerifyFaces()
    {
        using var state = new TitleStrip(this);
        Show();
        Application.DoEvents();
        var group = Lights;
        int dpi = FormsLight.Dpi(group);
        int slot = (20 * dpi + 48) / 96;
        int diameter = (12 * dpi + 48) / 96;
        void Painted(string phase, bool greenEnabled = true)
        {
            Check(IsLeading(), phase);
            var colors = new[] { Color.FromArgb(255,95,87), Color.FromArgb(255,189,46),
                greenEnabled ? Color.FromArgb(40,200,64) : Color.FromArgb(150,150,150) };
            if (ActiveForm != this)
                for (int i = 0; i < (greenEnabled ? 3 : 2); ++i) colors[i] = Color.FromArgb(181,181,181);
            Check(group.Items[0].Enabled && group.Items[1].Enabled && group.Items[2].Enabled == greenEnabled,
                phase + " activation does not change commands");
            using var capture = new Bitmap(group.Width, group.Height);
            group.DrawToBitmap(capture, group.ClientRectangle);
            for (int i = 0; i < colors.Length; i++)
            {
                var item = group.Items[i];
                var b = item.Bounds;
                int inset = (8 * dpi + 48) / 96;
                int x = inset + slot * i + slot / 2, y = b.Top + b.Height / 2;
                var center = capture.GetPixel(x, y);
                var actual = group.PointToScreen(new Point(x, y));
                Check(state.Metric(16, i) == actual.X && state.Metric(17, i) == actual.Y &&
                    group.GetItemAt(x, y) == item, phase + " measured center and hit");
                var span = Enumerable.Range(b.Left, b.Width).Where(px =>
                    capture.GetPixel(px, y).ToArgb() == colors[i].ToArgb()).ToArray();
                Console.WriteLine($"{phase} role={i} expected={x} span={span.FirstOrDefault()}..{span.LastOrDefault()} bounds={b}");
                Check(span.Length >= diameter - 3 && Math.Abs((span[0] + span[span.Length-1] + 1) / 2.0 - x) <= 1,
                    phase + " painted center");
                Console.WriteLine($"{phase} role={i} bounds={b} image={item.Image?.Size} center={center}");
                Check(b.Width == slot + (i == 0 ? inset : 0) && b.Right == inset + slot*(i+1) && item.Image?.Size == new Size(diameter,diameter)
                    && center.ToArgb() == colors[i].ToArgb(), phase + " size and palette");
                Check(capture.GetPixel(b.Left, b.Top).ToArgb() != center.ToArgb(), phase + " round face");
            }
            Console.WriteLine("PASS " + phase);
        }
        Painted("first paint");
        using var large = new Font(title.Font.FontFamily, 17);
        title.Font = large;
        title.RightToLeft = RightToLeft.Yes;
        Application.DoEvents();
        Painted("large font and mirror");
#if !NETFRAMEWORK
        var command = (ActionCommand)originals[2].Command!;
        command.Change(false);
        Painted("denied", false);
        command.Change(true);
        Painted("permitted");
#endif
        var old = group.Items[0];
        group.Items.Clear();
        group.Refresh();
        Application.DoEvents();
        int stale = 0;
        originals[0].Click += (_, _) => ++stale;
        old.PerformClick();
        Console.WriteLine($"old disposed={old.IsDisposed} owner={old.Owner != null} image={old.Image != null} count={group.Items.Count} same={Lights == group} stale={stale}");
        Check(old.Owner == null && old.Image == null && Lights == group && group.Items.Count == 3 &&
            group.Items[0] != old && stale == 0, "retired items");
        Painted("recreated");
        title.ResetFont();
    }

    void VerifyTransitions()
    {
        int notifications = 0, clicks = 0, stale = 0, exposed = 0, removed = 0;
        Action? duringNotify = null;
        title.ItemClicked += (_, e) => {
            if (e.ClickedItem == menu) return;
            ++notifications;
            duringNotify?.Invoke();
        };
        foreach (var original in originals) original.Click += (_, _) => ++clicks;
        using (var state = new TitleStrip(this))
        {
            Show();
            title.Update();
            Check(IsLeading(), "initial layout");
            var group = Lights;
            var host = title.Items[0];
            title.ItemRemoved += (_, e) => { if (e.Item == host) ++removed; };
            originals[0].AvailableChanged += (_, _) => { if (originals[0].Available) ++exposed; };
            originals[0].EnabledChanged += (_, _) => { if (originals[0].Enabled) ++exposed; };

            var oldRed = group.Items[0];
            Mouse(group, "OnMouseDown");
            group.Items.Clear();
            oldRed.PerformClick();
            group.Refresh();
            Check(group == Lights && IsLeading() && group.Items[0] != oldRed, "cleared lights before paint");
            Mouse(group, "OnMouseUp");
            oldRed.PerformClick();
#if !NETFRAMEWORK
            var bound = (ActionCommand)originals[2].Command!;
            bound.Change(false);
#endif
            group.Items[1].Dispose();
            Application.DoEvents();
#if !NETFRAMEWORK
            Check(!group.Items[2].Enabled, "repair preserves command permission");
            bound.Change(true);
#endif
            Check(group == Lights && IsLeading() && clicks == 0 && notifications == 0 && exposed == 0 &&
                removed == 0, "single lamp repair and stale press");
            Console.WriteLine("PASS inner group clear and lamp disposal");

            void Held(string phase, Action change, int role = 0, bool live = false)
            {
                clicks = notifications = 0;
                Mouse(group, "OnMouseDown", role);
                Check(group.Items[role].Pressed, "pressed " + phase);
                change();
                Mouse(group, "OnMouseUp", role);
                Console.WriteLine($"held {phase} notifications={notifications} clicks={clicks}");
                if (notifications != (live ? 1 : 0) || clicks != (live ? 1 : 0)) ++stale;
                Check(group == Lights && IsLeading(), "layout " + phase);
            }

            void Reentrant(string phase, Action change, int role)
            {
                clicks = notifications = 0;
                duringNotify = change;
                group.Items[role].PerformClick();
                duringNotify = null;
                Console.WriteLine($"in ItemClicked {phase} notifications={notifications} clicks={clicks}");
                if (notifications != 1 || clicks != 0) ++stale;
            }

            void Mirror()
            {
                title.RightToLeft = RightToLeft.Yes;
                title.RightToLeft = RightToLeft.No;
            }
            Held("mirror", Mirror);
            Held("skin", () => {
                var saved = title.Padding;
                title.Padding = new Padding(36, 2, 7, 1);
                title.Padding = saved;
            });
            Held("visibility", () => { title.Hide(); title.Show(); });
            Held("enabled", () => { title.Enabled = false; title.Enabled = true; });
            Reentrant("mirror", Mirror, 0);
#if !NETFRAMEWORK
            var command = (ActionCommand)originals[2].Command!;
            void Availability() { command.Change(false); command.Change(true); }
            Held("CanExecute", Availability, 2);
            Reentrant("CanExecute", Availability, 2);
            Reentrant("parameter", () => {
                var saved = originals[2].CommandParameter;
                originals[2].CommandParameter = "other";
                originals[2].CommandParameter = saved;
            }, 2);
            Held("independent command", Availability, live: true);
            int before = command.Runs;
            Held("next command", () => { }, 2, live: true);
            Check(command.Runs == before + 1, "single execution");
#endif
            Held("editor", () => { search.Text = "working"; menu.PerformClick(); PerformLayout(); }, live: true);
            Console.WriteLine($"unexpected={stale} exposed={exposed} removed={removed} menu={menuClicks} text={search.Text}");
            Check(stale == 0 && exposed == 0 && removed == 0 && menuClicks == 1 && search.Text == "working",
                "transient title or unrelated input");
        }
        Check(originals.All(b => b.Available && b.Enabled), "restore after transitions");
        Console.WriteLine("PASS title transitions and independent input");
    }

    void VerifyHandoff()
    {
        _ = Handle;
        using (var state = new TitleStrip(this))
        {
            title.PerformLayout();
            Check(IsLeading(), "initial buttons");
            var group = Lights;
            int notifications = 0, clicked = 0, exposed = 0;
            bool swapOnNotify = false;
            void Swap()
            {
                (originals[0].Name, originals[1].Name) = (originals[1].Name, originals[0].Name);
            }
            title.ItemClicked += (_, e) => {
                if (e.ClickedItem == menu) return;
                ++notifications;
                if (swapOnNotify) Swap();
            };
            for (int i = 0; i < 2; ++i)
            {
                int id = i + 1;
                var item = originals[i];
                item.Click += (_, _) => clicked = 10 * clicked + id;
                item.AvailableChanged += (_, _) => { if (item.Available) ++exposed; };
                item.EnabledChanged += (_, _) => { if (item.Enabled) ++exposed; };
            }
            Swap();
            group.Items[0].PerformClick();
            group.Items[1].PerformClick();
            Console.WriteLine($"before layout notifications={notifications} clicks={clicked}");
            bool stale = notifications != 0 || clicked != 0;
            notifications = clicked = 0;
            title.PerformLayout();
            group.Items[0].PerformClick();
            group.Items[1].PerformClick();
            Check(notifications == 2 && clicked == 21 && Lights == group && IsLeading(), "new command order");
            swapOnNotify = true;
            group.Items[0].PerformClick();
            swapOnNotify = false;
            Console.WriteLine($"after ItemClicked notifications={notifications} clicks={clicked} exposed={exposed}");
            title.PerformLayout();
            menu.PerformClick();
            Check(!stale && notifications == 3 && clicked == 21 && exposed == 0 && IsLeading() &&
                  menuClicks == 1 && search.Text == "kept", "stale dispatch or temporary exposure");
            notifications = clicked = 0;
            Mouse(group, "OnMouseDown");
            Check(group.Items[0].Pressed, "pressed");
            Swap();
            title.PerformLayout();
            Mouse(group, "OnMouseUp");
            Console.WriteLine($"held exchange notifications={notifications} clicks={clicked}");
            Check(notifications == 0 && clicked == 0, "release reached another command");
            Mouse(group, "OnMouseDown");
            Mouse(group, "OnMouseUp");
            Check(notifications == 1 && clicked == 2, "next press");
#if !NETFRAMEWORK
            var command = (ActionCommand)originals[2].Command!;
            Mouse(group, "OnMouseDown", 2);
            originals[2].CommandParameter = "new";
            Mouse(group, "OnMouseUp", 2);
            Check(notifications == 1 && command.Runs == 0, "held parameter change");
            title.ItemClicked += (_, e) => {
                if (e.ClickedItem == originals[2]) originals[2].CommandParameter = "later";
            };
            group.Items[2].PerformClick();
            Check(notifications == 2 && command.Runs == 0, "parameter changed in ItemClicked");
            group.Items[2].PerformClick();
            Check(command.Runs == 1 && (string?)command.Received == "later", "current parameter");
#endif
        }
        Check(originals.All(b => b.Available && b.Enabled), "restored commands");
        Console.WriteLine("PASS pending role exchange, reentrant notification, menu, editor and detach");
    }

    void Verify()
    {
        _ = Handle;
        title.CreateControl();
        title.PerformLayout();
        title.Name = "Toolbar";
        Check(!TitleStrip.Supports(this), "ordinary toolbar");
        title.Name = "PART_TitleBar";
        using (var rail = new Panel { Dock = DockStyle.Left })
        {
            Controls.Add(rail);
            rail.SendToBack();
            Check(!TitleStrip.Supports(this), "preceding side band");
            Controls.Remove(rail);
        }
        originals[1].Enabled = false;
        Check(!TitleStrip.Supports(this), "preserve explicit disable");
        originals[1].Enabled = true;
        Check(TitleStrip.Supports(this), "title contract " + title.LayoutStyle);
        using (var state = new TitleStrip(this))
        {
            title.PerformLayout();
            Check(state.Attached && IsLeading(), "leading slot");
            menu.PerformClick();
            Check(menuClicks == 1 && search.Text == "kept", "menu and search");
            string events = "";
            title.ItemClicked += (sender, e) => events += sender == title && e.ClickedItem == originals[0] ? "I" : "?";
            originals[0].Click += (sender, _) => events += sender == originals[0] && !originals[0].Enabled &&
                !originals[0].Available ? "C" : "?";
            Lights.Items[0].PerformClick();
            Check(events == "IC", "original ItemClicked and Click " + events);
#if !NETFRAMEWORK
            var command = (ActionCommand)originals[2].Command!;
            command.Change(false);
            Check(!Lights.Items[2].Enabled && !originals[2].Enabled, "can execute");
            command.Change(true);
            int originalClicks = 0;
            originals[2].Click += (sender, _) => { if (sender == originals[2]) originalClicks++; };
            originals[2].CommandParameter = "changed";
            Lights.Items[2].PerformClick();
            Check((string?)command.Received == "changed" && !originals[2].Enabled &&
                command.Runs == 1 && originalClicks == 1, "one click and command with current parameter");
#endif
            title.RightToLeft = RightToLeft.Yes;
            title.PerformLayout();
            Check(IsLeading(), "mirrored");
            originals[1].Available = true;
            originals[1].Enabled = true;
            Check(IsLeading(), "app style");
            title.Items.Remove(originals[1]);
            Check(!state.Attached && originals.All(b => b.Available && b.Enabled), "temporarily incomplete");
            title.Items.Add(originals[1]);
            title.PerformLayout();
            Check(IsLeading(), "rebuilt buttons");
            Controls.Remove(title);
            Check(!state.Attached && originals.All(b => b.Available && b.Enabled), "title removed");
            Controls.Add(title);
            title.PerformLayout();
            Check(IsLeading(), "reattached");
            var items = title.Items.Cast<ToolStripItem>().Where(i => i.Name?.StartsWith("Macdows") != true).ToArray();
            title.Items.Clear();
            Check(!state.Attached && title.Items.Count == 0, "clear title");
            title.Items.AddRange(items);
            title.PerformLayout();
            Check(IsLeading(), "whole strip refresh");
#if !NETFRAMEWORK
            command.Change(false);
            Check(!Lights.Items[2].Enabled, "live command became disabled");
#endif
        }
#if !NETFRAMEWORK
        Check(!originals[2].Enabled, "restored can execute");
#else
        Check(originals.All(b => b.Enabled), "restored plain buttons");
#endif
        Check(originals.All(b => b.Available) && title.Items.Count == 5 &&
            title.Items[0] == menu && search.Text == "kept", "restored current state");
        FormBorderStyle = FormBorderStyle.Sizable;
        Check(!TitleStrip.Supports(this), "native frame");
    }

    protected override void OnShown(EventArgs e)
    {
        base.OnShown(e);
        if (withMenuChild)
            new MenuTitleFixture().Show(this);
        else if (withChild)
            new TitleStripFixture { Text = "Owned ToolStrip" }.Show(this);
    }

    [STAThread]
    static int Main(string[] args)
    {
        if (args.Contains("--mdi-check")) return MdiTitleFixture.RunCheck();
        Application.EnableVisualStyles();
        if (args.Contains("--show-mdi"))
        {
            using var parent = new MdiTitleFixture();
            parent.Load += (_, _) => parent.OpenInitialDocument();
            Application.Run(parent);
            return 0;
        }
        using var form = new TitleStripFixture();
        if (args.Contains("--show"))
        {
            int mirror = Array.IndexOf(args, "--recreate");
            if (mirror >= 0) form.ObserveRecreation(args[mirror + 1], args.ElementAtOrDefault(mirror + 2),
                long.TryParse(args.ElementAtOrDefault(mirror + 3), out var controller) ? (nint)controller : 0);
            form.withMenuChild = args.Contains("--menu-child");
            form.withChild = args.Contains("--owned");
            Application.Run(form);
            return 0;
        }
        try
        {
            if (args.Length == 2 && args[0] == "--queued-restore")
            {
                form.VerifyQueuedRestore(args[1]);
                return 0;
            }
            if (args.Length == 2 && args[0] == "--expired")
            {
                form.VerifyExpiredHandle(args[1]);
                return 0;
            }
            if (args.Length == 2 && args[0] == "--interruptions")
            {
                form.VerifyInterruptions(args[1]);
                return 0;
            }
            if (args.Contains("--faces"))
            {
                form.VerifyFaces();
                return 0;
            }
            if (args.Contains("--transitions"))
            {
                form.VerifyTransitions();
                return 0;
            }
            if (args.Contains("--handoff"))
            {
                form.VerifyHandoff();
                return 0;
            }
            if (args.Contains("--edge"))
            {
                using var sample = new MenuTitleFixture();
                sample.VerifyEdge(form);
                return 0;
            }
            if (args.Contains("--role-change"))
            {
                using var sample = new MenuTitleFixture();
                sample.VerifyRoleChange();
                return 0;
            }
            form.Verify();
            using var child = new MenuTitleFixture();
            child.Verify();
            Console.WriteLine("WinForms title: order, RTL, original event dispatch, rebuild, rollback and native rejection passed.");
            return 0;
        }
        catch (Exception e) { Console.Error.WriteLine(e); return 1; }
    }
}

sealed class MenuTitleFixture : Form
{
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool SetProp(nint hwnd, string name, nint value);
    readonly MenuStrip title = new() { Name = "PART_TitleBar", Dock = DockStyle.Top };
    readonly ToolStripMenuItem file = new("&File");
    readonly ToolStripTextBox search = new() { Text = "kept" };
    readonly ToolStripButton close = new("Close") { Name = "PART_CloseButton", Alignment = ToolStripItemAlignment.Right };
    bool first = true;
    int actions, closes;
    public MenuTitleFixture()
    {
        Text = "Owned menu caption";
        FormBorderStyle = FormBorderStyle.None;
        MinimizeBox = MaximizeBox = false;
        Size = new Size(600, 220);
        var open = new ToolStripMenuItem("&Open") { ShortcutKeys = Keys.Control | Keys.O };
        open.Click += (_, _) => ++actions;
        file.DropDownItems.Add(open);
        title.Items.AddRange(new ToolStripItem[] {file, search, close});
        close.Click += (sender, _) => { if (sender == close) ++closes; };
        MainMenuStrip = title;
        Controls.Add(title);
        title.Paint += (_, _) => {
            if (!first || !Visible) return;
            first = false;
            SetProp(Handle, "Macdows.WindowStyler.Sample.FirstVisiblePaint", Leading(1) ? 2 : 1);
        };
    }
    bool Leading(int count)
    {
        return title.Items[0] is ToolStripControlHost host && host.Control is ToolStrip lights &&
            lights.Items.Cast<ToolStripItem>().Count(i => i.Available) == count &&
            lights.Items[0].Available && lights.Items[0].Width > 0 && !close.Available && !close.Enabled &&
            host.Bounds.Left == 0 && lights.Items[0].Bounds.Left == 0 &&
            host.Bounds.Right <= file.Bounds.Left && host.Bounds.Right <= search.Bounds.Left;
    }
    void Check(bool ok, string name)
    {
        if (!ok) throw new InvalidOperationException(name + " " + title.LayoutStyle + " " +
            string.Join(" ", title.Items.Cast<ToolStripItem>().Select(i => i.Name + "=" + i.Bounds + "/" + i.Available)));
    }
    public void VerifyEdge(Form owner)
    {
        var firstSkin = new Padding(74, 2, 14, 2);
        var nextSkin = new Padding(46, 3, 8, 3);
        title.Padding = firstSkin;
        int exposed = 0;
        close.AvailableChanged += (_, _) => { if (close.Available) ++exposed; };
        using (var binding = new TitleStrip(this))
        {
            Show(owner);
            title.Update();
            var host = (ToolStripControlHost)title.Items[0];
            var group = (ToolStrip)host.Control;
            var red = group.Items[0];
            void Edge(string phase)
            {
                var hit = group.GetItemAt(0, red.Bounds.Top + red.Height / 2);
                Console.WriteLine($"{phase} host={host.Bounds.Left} group={group.Left} red={red.Bounds.Left} " +
                    $"leftHit={hit == red} menu={file.Bounds.Left} exposed={exposed} firstPending={first} leading={Leading(1)}");
                Check(!first && Leading(1) && host == title.Items[0] && group.Left == 0 && hit == red &&
                    title.Left == 0 && file.Enabled && search.Text == "kept", phase);
            }
            Edge("initial");
            var menuLeft = file.Bounds.Left;
            title.Padding = nextSkin;
            Edge("new skin");
            Check(menuLeft - file.Bounds.Left == firstSkin.Left - nextSkin.Left, "menu spacing preserved");
            title.RightToLeft = RightToLeft.Yes;
            Edge("mirrored");
            title.RightToLeft = RightToLeft.No;
            Check(exposed == 0, "no original exposure");
            title.Dock = DockStyle.Bottom;
            Check(!binding.Attached && title.Padding == nextSkin && close.Available && close.Enabled, "leave title");
            title.Dock = DockStyle.Top;
            Edge("redock");
            title.Padding = new Padding(0, 4, 12, 4);
            Edge("skin cleared left");
            title.Padding = nextSkin;
            Edge("updated left");
            red.PerformClick();
            Check(closes == 1, "current close");

            // The menu has no authority to move the whole form's contents.
            // Do not suppress the real buttons on a displaced or clipped bar.
            int errors = 0;
            void Boundary(string phase, Action change, bool eligible)
            {
                change();
                title.Update();
                bool original = close.Enabled && close.Available && title.Padding == nextSkin;
                bool left = title.Left == 0 && title.Top == 0 && title.Width == ClientSize.Width;
                Console.WriteLine($"{phase} left={left} attached={binding.Attached} original={original}");
                if (binding.Attached != eligible || (eligible ? !left || !Leading(1) : !original)) ++errors;
            }
            Boundary("form inset", () => Padding = new Padding(44, 0, 0, 0), false);
            red.PerformClick();
            Boundary("flush again", () => Padding = Padding.Empty, true);
            Boundary("partial width", () => title.MaximumSize = new Size(320, 0), false);
            Boundary("full width", () => { title.MaximumSize = Size.Empty; PerformLayout(); }, true);
            Check(errors == 0 && closes == 1 && file.Enabled && search.Text == "kept", "title boundaries");
        }
        Check(title.Padding == nextSkin && close.Available && close.Enabled && file.Owner == title &&
            search.Text == "kept", "restore latest padding");
        Console.WriteLine("PASS physical first hit, spacing, RTL, skin changes, redock and detach");
    }

    public void VerifyRoleChange()
    {
        using var minimize = new ToolStripButton("Minimize") {
            Name = "PART_MinimizeButton", Alignment = ToolStripItemAlignment.Right
        };
        int minimizes = 0, reappeared = 0, enabled = 0, removed = 0;
        minimize.Click += (_, _) => ++minimizes;
        using (var binding = new TitleStrip(this))
        {
            Show();
            title.PerformLayout();
            Check(binding.Attached && Leading(1), "initial close-only menu");
            var host = (ToolStripControlHost)title.Items[0];
            var lights = (ToolStrip)host.Control;
            close.AvailableChanged += (_, _) => { if (close.Available) ++reappeared; };
            close.EnabledChanged += (_, _) => { if (close.Enabled) ++enabled; };
            title.ItemRemoved += (_, e) => { if (e.Item == host) ++removed; };
            // The host adds the command before advertising the capability.
            // There is a usable close command throughout the transition.
            title.Items.Add(minimize);
            MinimizeBox = true;
            title.PerformLayout();
            Check(Leading(2) && !minimize.Available && !minimize.Enabled, "available minimize role");
            lights.Items[1].PerformClick();
            title.RightToLeft = RightToLeft.Yes;
            MinimizeBox = false;
            title.Items.Remove(minimize);
            title.PerformLayout();
            Console.WriteLine($"retained close available={reappeared} enabled={enabled} host removals={removed}");
            Check(reappeared == 0 && enabled == 0 && removed == 0 && title.Items[0] == host &&
                  Leading(1) && minimize.Available && minimize.Enabled, "reconcile only changed buttons");
            lights.Items[0].PerformClick();
            var key = Message.Create(Handle, 0x100, (IntPtr)Keys.O, IntPtr.Zero);
            Check(minimizes == 1 && closes == 1 && ProcessCmdKey(ref key, Keys.Control | Keys.O) &&
                  actions == 1 && search.Text == "kept", "unique commands, shortcut and editor");
            // A fresh unavailable item must not leave lights in a partial state.
            minimize.Enabled = false;
            title.Items.Add(minimize);
            Check(!binding.Attached && !minimize.Enabled && close.Available && close.Enabled,
                  "unavailable incoming command leaves originals in charge");
            title.Items.Remove(minimize);
            title.PerformLayout();
            Check(binding.Attached && Leading(1), "valid menu recovered");
        }
        Check(close.Available && close.Enabled && !minimize.Enabled && title.Items.Count == 3 &&
              title.Items[0] == file && title.Items[2] == close, "detach restores latest menu");
        Console.WriteLine("PASS retained command never reappeared, menu roles, original events, rollback and detach");
    }
    public void Verify()
    {
        _ = Handle;
        title.CreateControl();
        title.PerformLayout();
        MainMenuStrip = null;
        Check(!TitleStrip.Supports(this), "secondary menu");
        MainMenuStrip = title;
        Check(TitleStrip.Supports(this), "window menu contract");
        using (var binding = new TitleStrip(this))
        {
            title.PerformLayout();
            Check(binding.Attached && Leading(1) && binding.Metric(12) == 0 && binding.Metric(15) == 0, "close only");
            var key = Message.Create(Handle, 0x100, (IntPtr)Keys.O, IntPtr.Zero);
            Check(ProcessCmdKey(ref key, Keys.Control | Keys.O) && actions == 1, "original menu shortcut");
            ((ToolStrip)((ToolStripControlHost)title.Items[0]).Control).Items[0].PerformClick();
            Check(closes == 1 && actions == 1 && search.Text == "kept", "one original close");
            title.RightToLeft = RightToLeft.Yes;
            title.PerformLayout();
            Check(Leading(1), "mirrored menu");
            MinimizeBox = true;
            title.PerformLayout();
            Check(!binding.Attached && close.Available && close.Enabled, "incomplete command set");
            using var minimize = new ToolStripButton("Minimize") {Name = "PART_MinimizeButton", Alignment = ToolStripItemAlignment.Right};
            title.Items.Add(minimize);
            title.PerformLayout();
            Check(Leading(2) && !minimize.Available && !minimize.Enabled, "new capability");
            title.Items.Remove(minimize);
            MinimizeBox = false;
            title.PerformLayout();
            Check(Leading(1) && minimize.Available && minimize.Enabled, "removed capability");
        }
        Check(title.Items.Count == 3 && title.Items[0] == file && title.Items[2] == close &&
            close.Available && close.Enabled && search.Text == "kept", "restore menu");
        Console.WriteLine("PASS MenuStrip close only, shortcut, input, RTL, capability changes and removal");
    }
}

sealed class MdiTitleFixture : Form
{
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern bool SetProp(nint hwnd, string name, nint value);
    readonly MenuStrip title = new() { Name = "PART_TitleBar", Dock = DockStyle.Top };
    readonly ToolStripMenuItem file = new("&File");
    readonly ToolStripMenuItem windows = new("&Window");
    readonly ToolStripTextBox search = new() { Text = "kept" };
    readonly ToolStripButton close = new("Close parent") { Name = "PART_CloseButton", Alignment = ToolStripItemAlignment.Right };
    int parentClicks, childClicks, fileClicks;
    bool first = true;

    public MdiTitleFixture()
    {
        Text = "MDI parent";
        IsMdiContainer = true;
        FormBorderStyle = FormBorderStyle.None;
        MinimizeBox = MaximizeBox = false;
        Size = new Size(860, 420);
        title.Items.AddRange(new ToolStripItem[] { file, search, windows, close });
        title.MdiWindowListItem = windows;
        MainMenuStrip = title;
        Controls.Add(title);
        file.Click += (_, _) => ++fileClicks;
        close.Click += (sender, _) => { if (sender == close) ++parentClicks; };
        title.Paint += (_, _) => {
            if (!first || !Visible) return;
            first = false;
            SetProp(Handle, "Macdows.WindowStyler.Sample.FirstVisiblePaint", Leading() ? 2 : 1);
        };
    }

    Form Document(string name, out ToolStripMenuItem action, bool indexed = false, ToolStripButton? extra = null)
    {
        var child = new Form { Text = name, MdiParent = this };
        var menu = new MenuStrip();
        action = new ToolStripMenuItem(name) { MergeAction = MergeAction.Append };
        if (indexed) { action.MergeAction = MergeAction.Insert; action.MergeIndex = 1; }
        action.Click += (_, _) => ++childClicks;
        menu.Items.Add(action);
        if (extra != null) menu.Items.Add(extra);
        child.MainMenuStrip = menu;
        child.Controls.Add(menu);
        child.Show();
        return child;
    }

    public void OpenInitialDocument()
    {
        var initial = Document("Initial", out var action, true);
        initial.WindowState = FormWindowState.Maximized;
        initialAction = action;
    }
    ToolStripMenuItem? initialAction;

    bool Leading() => (initialAction == null || (initialAction.Owner == title &&
        title.Items.IndexOf(initialAction) == title.Items.IndexOf(file) + 1 &&
        ActiveMdiChild?.WindowState == FormWindowState.Maximized)) &&
        title.Items[0] is ToolStripControlHost host && host.Control is ToolStrip lights &&
        lights.Items[0].Available && lights.Items[0].Width > 0 &&
        !close.Available && !close.Enabled && host.Bounds.Left == 0 && lights.Items[0].Bounds.Left == 0 &&
        title.Items.Cast<ToolStripItem>().Where(i => i != host && i.Available && i.Placement == ToolStripItemPlacement.Main)
            .All(i => host.Bounds.Right <= i.Bounds.Left);

    void Check(bool ok, string phase)
    {
        Console.WriteLine("MDI " + phase + " " + ok);
        if (!ok) throw new InvalidOperationException(phase + " " + string.Join(" ", title.Items.Cast<ToolStripItem>()
            .Select(i => i.GetType().Name + "/" + i.Text + "=" + i.Bounds + "/" + i.Available + "/" + i.Enabled)));
    }
    void Verify()
    {
        _ = Handle;
        Check(TitleStrip.Supports(this), "parent title");
        using (var binding = new TitleStrip(this))
        {
            Show();
            title.Refresh();
            Check(binding.Attached && !first && Leading(), "first paint");
            using var one = Document("One", out var firstAction);
            Check(Leading() && firstAction.Owner == title, "first merge");
            firstAction.PerformClick();
            one.WindowState = FormWindowState.Maximized;
            Check(Leading() && one.WindowState == FormWindowState.Maximized, "maximized child");
            var childControls = title.Items.Cast<ToolStripItem>().Where(i => i.Alignment == ToolStripItemAlignment.Right &&
                i.Available && i != close).ToArray();
            Check(childControls.Length == 3 && childControls.All(i => i.Enabled), "document controls");
            ((ToolStrip)((ToolStripControlHost)title.Items[0]).Control).Items[0].PerformClick();
            Check(parentClicks == 1 && MdiChildren.Length == 1 && ActiveMdiChild == one, "parent close");
            using var two = Document("Two", out var secondAction, true);
            two.Activate();
            Check(Leading() && secondAction.Owner == title && firstAction.Owner == one.MainMenuStrip, "switch child");
            Check(title.Items.IndexOf(secondAction) == title.Items.IndexOf(file) + 1, "insert at original menu index");
            secondAction.PerformClick();
            file.PerformClick();
            Check(childClicks == 2 && fileClicks == 1 && search.Text == "kept", "merged actions");
            title.RightToLeft = RightToLeft.Yes;
            Check(Leading(), "RTL");
            title.RightToLeft = RightToLeft.No;
            two.WindowState = FormWindowState.Normal;
            Check(Leading() && secondAction.Owner == title, "restore document");
            Check(secondAction.MergeIndex == 1 && title.Items.IndexOf(secondAction) == title.Items.IndexOf(file) + 1,
                "restored document menu order");
            two.Close();
            one.Activate();
            Check(Leading() && firstAction.Owner == title, "reactivate");
            one.WindowState = FormWindowState.Maximized;
            var controls = title.Items.Cast<ToolStripItem>().Where(i => i.Alignment == ToolStripItemAlignment.Right &&
                i.Available && i != close).ToArray();
            Check(controls.Length == 3, "second control merge");
            // WinForms places the child's Close item first in its right-aligned group.
            controls[0].PerformClick();
            // ControlBoxMenuItem posts WM_SYSCOMMAND to the document.
            Application.DoEvents();
            Check(one.IsDisposed && MdiChildren.Length == 0 && parentClicks == 1 && Leading(), "close child");
        }
        Check(close.Enabled && close.Available && title.Items.Count == 4 && title.Items[0] == file &&
            title.Items[1] == search && title.Items[2] == windows && title.Items[3] == close, "restore parent");
        using var duplicate = new ToolStripButton("Document command") { Name = close.Name };
        int clicks = 0;
        duplicate.Click += (_, _) => clicks++;
        using var merged = Document("Duplicate", out _, extra: duplicate);
        Check(duplicate.Owner == title && TitleStrip.Supports(this), "premerged namesake");
        title.Items.Remove(close);
        Check(!TitleStrip.Supports(this) && duplicate.Available && duplicate.Enabled, "document alone cannot qualify");
        title.Items.Add(close);
        using (var binding = new TitleStrip(this))
        {
            Check(Leading() && duplicate.Available && duplicate.Enabled, "premerged parent only");
            duplicate.PerformClick();
            using var other = new ToolStripButton("Other command") { Name = close.Name };
            other.Click += (_, _) => clicks++;
            using var next = Document("Other", out _, extra: other);
            Check(Leading() && other.Owner == title && other.Available && other.Enabled, "live namesake");
            other.PerformClick();
            Check(clicks == 2 && parentClicks == 1, "document command identity");
            title.Items.Remove(close);
            Check(!binding.Attached && other.Enabled && other.Available, "missing parent command");
            bool painted = false, overlap = false;
            PaintEventHandler observe = (_, _) => { painted = true; overlap |= !Leading(); };
            title.Paint += observe;
            title.Items.Add(close);
            title.Update();
            title.Paint -= observe;
            Check(painted && !overlap, "no overlap on first rebuilt menu paint");
            Check(binding.Attached && Leading() && other.Enabled && other.Available, "rebuilt parent command");
            next.Close();
        }
        merged.Close();
        Console.WriteLine("PASS MDI first paint, menus, maximize, document actions, RTL, child switch, separate close, detach");
    }

    public static int RunCheck()
    {
        try
        {
            Application.EnableVisualStyles();
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
            using var parent = new MdiTitleFixture();
            parent.Verify();
            return 0;
        }
        catch (Exception e) { Console.Error.WriteLine(e); return 1; }
    }
}
