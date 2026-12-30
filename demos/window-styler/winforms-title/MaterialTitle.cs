using System;
using System.Drawing;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using Macdows.WpfInline;

namespace Macdows.WinFormsInline;

// MaterialForm paints the status band itself. ControlBox also controls
// the title, background and double-click, so keep it and its command
// policy intact. Occupy only the two ends of the measured status band.
internal sealed class MaterialTitle : FormsTitle
{
    [DllImport("user32.dll")] static extern nint GetSystemMenu(nint window, bool reset);
    [DllImport("user32.dll")] static extern uint GetMenuState(nint menu, uint command, uint flags);
    [DllImport("user32.dll")] static extern bool IsWindowEnabled(nint window);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(nint window);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern nint GetPropW(nint h, string key);

    internal static Type? WindowType(Form form)
    {
        for (var t = form.GetType(); t != null && t != typeof(Form); t = t.BaseType)
            if (t.FullName == "MaterialSkin.Controls.MaterialForm" && t.BaseType == typeof(Form) &&
                t.Assembly.GetName().Name == "MaterialSkin") return t;
        return null;
    }

    sealed class Surface
    {
        readonly Form owner;
        readonly Func<Rectangle> status, min, max, close;
        readonly object manager;
        readonly PropertyInfo scheme;
        readonly FieldInfo brush;
        internal Surface(Form form, Type type)
        {
            owner = form;
            const BindingFlags flags = BindingFlags.Instance | BindingFlags.NonPublic | BindingFlags.Public;
            Func<Rectangle> Bind(string name) => (Func<Rectangle>)type.GetMethod("get__" + name + "Bounds", flags)!
                .CreateDelegate(typeof(Func<Rectangle>), form);
            status = Bind("statusBar");
            min = Bind("minButton");
            max = Bind("maxButton");
            close = Bind("xButton");
            manager = type.GetProperty("SkinManager", flags)!.GetValue(form)!;
            scheme = manager.GetType().GetProperty("ColorScheme", flags)!;
            brush = scheme.PropertyType.GetField("DarkPrimaryBrush", flags)!;
        }

        internal Color Fill => ((SolidBrush)brush.GetValue(scheme.GetValue(manager))!).Color;
        internal bool Measure(int width, out Rectangle left, out Rectangle right)
        {
            var row = status();
            var a = min();
            var b = max();
            var c = close();
            left = new Rectangle(row.Left, row.Top, width, row.Height);
            right = Rectangle.Union(Rectangle.Union(a, b), c);
            return owner.ControlBox && row.Location == Point.Empty && row.Width == owner.ClientSize.Width &&
                row.Height > 0 && row.Bottom <= owner.ClientSize.Height &&
                a.Width > 0 && a.Size == b.Size && b.Size == c.Size && a.Right == b.Left && b.Right == c.Left &&
                a.Top == b.Top && b.Top == c.Top && right.Right == row.Right && right.Height == row.Height &&
                row.Contains(right) && left.Right < right.Left;
        }
    }

    internal static bool Supports(Form form, Type type)
    {
        if (!form.TopLevel || form.IsMdiChild || form.IsMdiContainer || form.IsMirrored ||
            form.AutoScroll || form.AutoSize || form.HelpButton || form.FormBorderStyle != FormBorderStyle.None ||
            !form.ControlBox || form.WindowState == FormWindowState.Minimized ||
            (!IsWindowVisible(form.Handle) && GetPropW(form.Handle, "Macdows.WindowStyler.PendingShow.v1") == 0)) return false;
        var surface = new Surface(form, type);
        int width = 3 * FormsLight.Slot(form) + (8 * FormsLight.Dpi(form) + 48) / 96;
        if (!surface.Measure(width, out var left, out var right) || surface.Fill.A != 255) return false;
        // Before Show, Visible is inherited from the hidden form. Defer
        // occupancy to VisibleChanged, before its first visible paint.
        return !form.Visible || !Occupied(form, left, right, null, null);
    }

    static bool Occupied(Form owner, Rectangle left, Rectangle right, Control? lamps, Control? mask)
    {
        foreach (Control c in owner.Controls)
            if (c != lamps && c != mask && (!owner.Visible || c.Visible) &&
                (c.Bounds.IntersectsWith(left) || c.Bounds.IntersectsWith(right))) return true;
        return false;
    }

    sealed class Lamps : TitleStrip.LightStrip
    {
        protected override void OnPaintBackground(PaintEventArgs e) => e.Graphics.Clear(BackColor);
    }

    sealed class Blank : Control
    {
        internal Blank()
        {
            TabStop = false;
            AccessibleRole = AccessibleRole.None;
            SetStyle(ControlStyles.Selectable, false);
            SetStyle(ControlStyles.Opaque, true);
        }
        protected override void OnPaint(PaintEventArgs e) => e.Graphics.Clear(BackColor);
        protected override void WndProc(ref Message m)
        {
            if (m.Msg == 0x84) { m.Result = new IntPtr(-1); return; }
            base.WndProc(ref m);
        }
    }

    readonly Form form;
    readonly Surface surface;
    readonly Action endEdit;
    readonly Lamps strip = new() {
        Dock = DockStyle.None, AutoSize = false, CanOverflow = false, TabStop = false,
        GripStyle = ToolStripGripStyle.Hidden, LayoutStyle = ToolStripLayoutStyle.HorizontalStackWithOverflow,
        Margin = Padding.Empty, Padding = Padding.Empty, RightToLeft = RightToLeft.No
    };
    readonly Blank blank = new();
    readonly ToolStripButton[] lights = new ToolStripButton[3];
    readonly NativeCaptionAccess native = new();
    bool disposed, editing, suspended, enabled, mounted, layoutPending, layoutQueued;
    FormWindowState state;
    nint hwnd;

    internal MaterialTitle(Form owner, Type type, Action done)
    {
        form = owner;
        hwnd = form.Handle;
        endEdit = done;
        state = form.WindowState;
        surface = new Surface(form, type);
        try
        {
            enabled = IsWindowEnabled(hwnd);
            Populate();
            strip.WatchLights(form, lights, CancelPress, Populate);
            form.Layout += Layout;
            form.SizeChanged += Changed;
            form.VisibleChanged += Changed;
            strip.DpiChangedAfterParent += Changed;
            Mount();
        }
        catch { Dispose(); throw; }
    }

    void Mount()
    {
        native.Sync(hwnd, true);
        if (!native.WatchFrame(hwnd, false)) return;
        editing = true;
        form.SuspendLayout();
        try
        {
            if (strip.Parent == null) form.Controls.Add(strip);
            if (blank.Parent == null) form.Controls.Add(blank);
            mounted = true;
            Arrange();
        }
        finally
        {
            try { form.ResumeLayout(true); }
            finally { editing = false; endEdit(); }
        }
    }

    void Populate()
    {
        string[] labels = { "Close window", "Minimize window", "Maximize or restore window" };
        Color[] colors = { FormsLight.Red, FormsLight.Yellow, FormsLight.Green };
        for (int i = 0; i < lights.Length; i++)
        {
            int role = i;
            var item = new TitleStrip.LightItem(i == 0) {
                Name = "MacdowsTitleLight" + i, ForeColor = colors[i],
                AccessibleName = labels[i], ToolTipText = labels[i]
            };
            lights[i] = item;
            item.MouseDown += (_, e) => strip.PressedRole =
                e.Button == MouseButtons.Left && Active(role, item) ? role : -1;
            item.Click += (_, _) => {
                if (!Active(role, item) || (strip.Releasing && strip.PressedRole != role)) return;
                if (strip.Releasing && strip.Capture) strip.Capture = false;
                if (!Active(role, item) || (strip.Releasing && strip.PressedRole != role)) return;
                CancelPress();
                if (role == 0) form.Close();
                else form.WindowState = role == 1 ? FormWindowState.Minimized :
                    state == FormWindowState.Maximized ? FormWindowState.Normal : FormWindowState.Maximized;
            };
            strip.Items.Add(item);
        }
        if (mounted) Refresh();
    }

    bool Allowed(int role)
    {
        if (!form.ControlBox || (role == 1 && !form.MinimizeBox) || (role == 2 && !form.MaximizeBox)) return false;
        uint cmd = role == 0 ? 0xf060u : role == 1 ? 0xf020u :
            state == FormWindowState.Maximized ? 0xf120u : 0xf030u;
        uint flags = GetMenuState(GetSystemMenu(hwnd, false), cmd, 0);
        // The borderless form can omit a command from USER32's menu.
        return flags == uint.MaxValue || (flags & 3) == 0;
    }
    bool Active(int role, ToolStripButton item) => Attached && !editing && !strip.RepairPending &&
        lights[role] == item && item.Enabled && item.Visible && enabled && form.Visible &&
        form.IsHandleCreated && form.Handle == hwnd && IsWindowEnabled(hwnd) && Allowed(role);

    void Commands()
    {
        if (!Attached) return;
        for (int i = 0; i < lights.Length; i++)
        {
            bool allow = enabled && Allowed(i);
            if (!allow && strip.PressedRole == i) CancelPress();
            if (lights[i].Enabled != allow) lights[i].Enabled = allow;
        }
    }

    void Layout(object? sender, LayoutEventArgs args)
    {
        if (editing || disposed) return;
        Refresh();
        // Docking and later Layout handlers can occupy or vacate either end
        // after our callback. Coalesce both transitions before the next paint.
        if (!Attached || form.Disposing || !form.IsHandleCreated || form.Handle != hwnd) return;
        layoutPending = true;
        if (layoutQueued) return;
        // A fill-docked child can cover the entire client. In that case the
        // parent need not paint at all. Queue at most one UI-thread callback.
        layoutQueued = true;
        try { form.BeginInvoke(new Action(AfterLayout)); }
        catch (InvalidOperationException) { layoutQueued = false; }
    }
    void AfterLayout()
    {
        layoutQueued = false;
        FlushLayout();
    }
    void FlushLayout()
    {
        if (!layoutPending || editing) return;
        layoutPending = false;
        Refresh();
    }
    void Changed(object? sender, EventArgs args) => Refresh();
    void Refresh()
    {
        if (!mounted || editing || disposed || suspended || form.Disposing || form.IsDisposed ||
            !form.IsHandleCreated || form.Handle != hwnd || state == FormWindowState.Minimized) return;
        editing = true;
        try { Arrange(); }
        finally { editing = false; endEdit(); }
    }

    void Arrange()
    {
        if (strip.IsDisposed || blank.IsDisposed || strip.Parent != form || blank.Parent != form) return;
        int width = 3 * FormsLight.Slot(form) + (8 * FormsLight.Dpi(form) + 48) / 96;
        bool usable = surface.Measure(width, out var left, out var right);
        if (!usable || Occupied(form, left, right, strip, blank))
        {
            CancelPress();
            strip.Visible = blank.Visible = false;
            return;
        }
        strip.ContentHeight = left.Height;
        strip.RefreshFaces();
        if (strip.Bounds != left) { CancelPress(); strip.Bounds = left; }
        if (blank.Bounds != right) blank.Bounds = right;
        Theme();
        strip.Visible = blank.Visible = true;
        Commands();
    }

    void Theme()
    {
        var color = surface.Fill;
        if (strip.BackColor != color) strip.BackColor = color;
        if (blank.BackColor != color) blank.BackColor = color;
    }

    internal bool Before(ref Message m)
    {
        if (!Attached || m.HWnd != hwnd) return false;
        if (m.Msg == 0xf) FlushLayout();
        if (!Attached || !blank.Visible) return false;
        if (m.Msg == 0x3d && unchecked((int)m.LParam.ToInt64()) == -2)
        {
            m.Result = native.Respond(hwnd, m.WParam);
            return m.Result != IntPtr.Zero;
        }
        if (m.Msg == 0x84 || m.Msg is >= 0x200 and <= 0x209)
        {
            int raw = unchecked((int)m.LParam.ToInt64());
            var p = new Point(unchecked((short)raw), (short)(raw >> 16));
            if (m.Msg == 0x84) p = form.PointToClient(p);
            if (blank.Bounds.Contains(p))
            {
                m.Result = m.Msg == 0x84 ? new IntPtr(2) : IntPtr.Zero;
                return true;
            }
        }
        return false;
    }

    internal void After(ref Message m)
    {
        if (!Attached || m.HWnd != hwnd || editing) return;
        if (m.Msg is 0x7d or 0x2e0 or 0x31a) Refresh();
        else if (m.Msg is 0x117 or 0x125) Commands();
        else if (m.Msg == 0xf && blank.Visible) Theme();
        else if (m.Msg == 0x33f && blank.Visible && m.LParam != IntPtr.Zero && Marshal.ReadInt32(m.LParam) == 140)
        {
            // A MaterialForm normally has no WS_CAPTION at all. USER32
            // can still report the menu commands as enabled title roles.
            for (int i = 2; i <= 5; i++)
            {
                if (i == 4) continue;
                Marshal.WriteInt32(m.LParam, 20 + i * 4, 0x8001);
                Marshal.StructureToPtr(Rectangle.Empty, m.LParam + 44 + i * 16, false);
            }
        }
    }

    internal override bool Attached => mounted && !suspended && !disposed && strip.Parent == form && blank.Parent == form;
    internal override bool Editing => editing;
    internal override ToolStrip Bar => strip;
    internal override void CancelPress() => strip.PressedRole = -1;
    internal override void WindowEnabled(bool value) { enabled = value; CancelPress(); Commands(); }
    internal override void WindowSized(FormWindowState value)
    {
        if (state != value) CancelPress();
        state = value;
        if (!editing) Commands();
    }
    void Release()
    {
        if (hwnd == 0) return;
        native.UnwatchFrame(hwnd);
        if (form.IsHandleCreated && form.Handle == hwnd) native.Sync(hwnd, false);
        hwnd = 0;
    }
    internal override void SuspendInput() { suspended = true; layoutPending = false; CancelPress(); Release(); }
    internal override bool CanResume() => suspended && mounted && !disposed && strip.Parent == form && blank.Parent == form;
    internal override bool ResumeInput()
    {
        if (!CanResume()) return false;
        hwnd = form.Handle;
        suspended = mounted = false;
        Mount();
        return Attached;
    }
    internal override int Metric(int key, int index = 0) => !Attached || !strip.Visible ? 0 : key switch {
        9 => strip.Width, 10 => lights[0].Height,
        16 or 17 => strip.Center(lights, index, key == 16),
        _ => 0
    };
    public override void Dispose()
    {
        if (disposed) return;
        disposed = true;
        form.Layout -= Layout;
        form.SizeChanged -= Changed;
        form.VisibleChanged -= Changed;
        strip.DpiChangedAfterParent -= Changed;
        CancelPress();
        try { Release(); }
        finally
        {
            strip.Dispose();
            blank.Dispose();
            if (!form.IsDisposed && !form.Disposing && form.IsHandleCreated) form.Invalidate();
        }
    }
}
