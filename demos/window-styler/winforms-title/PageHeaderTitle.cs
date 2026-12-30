using System;
using System.Drawing;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using Macdows.WpfInline;

namespace Macdows.WinFormsInline;

// PageHeader paints its own commands and reserves its DisplayRectangle for
// application controls. The lights belong in the leading padding, before
// the back button, icon and title, outside that docking rectangle.
internal sealed class PageHeaderTitle : FormsTitle
{
    [DllImport("user32.dll")] static extern nint GetSystemMenu(nint window, bool reset);
    [DllImport("user32.dll")] static extern uint GetMenuState(nint menu, uint command, uint flags);
    [DllImport("user32.dll")] static extern bool IsWindowEnabled(nint window);

    [DllImport("user32.dll")] static extern bool IsWindowVisible(nint window);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern nint GetPropW(nint window, string name);

    internal static Type? WindowType(Form form)
    {
        for (Type? t = form.GetType(); t != null && t != typeof(Form); t = t.BaseType)
            if (t.FullName == "AntdUI.Window" && t.BaseType?.FullName == "AntdUI.BaseForm" &&
                t.Assembly.GetName().Name == "AntdUI") return t;
        return null;
    }

    // A top-docked header can start to the right of a side panel, or below
    // another toolbar. Its own local origin is not the window origin.
    static bool AtWindowEdge(Form owner, Control row) =>
        row.Parent == owner && row.Dock == DockStyle.Top && !row.IsMirrored &&
        !owner.IsMirrored && row.Left == owner.ClientRectangle.Left &&
        row.Top == owner.ClientRectangle.Top && row.Width == owner.DisplayRectangle.Width &&
        (!owner.Visible || row.Visible);

    internal static Control? Find(Form form, Type window)
    {
        // Let BaseForm finish calculating its initial client size before
        // retiring WS_DLGFRAME. The existing show callback precedes paint.
        if (!IsWindowVisible(form.Handle) &&
            GetPropW(form.Handle, "Macdows.WindowStyler.PendingShow.v1") == 0) return null;
        if (!form.TopLevel || form.IsMdiChild || form.IsMdiContainer || !form.ControlBox ||
            form.HelpButton || form.IsMirrored || form.AutoScroll) return null;
        var type = window.Assembly.GetType("AntdUI.PageHeader");
        if (type == null) return null;
        Control? header = null;
        foreach (Control c in form.Controls)
        {
            if (!type.IsInstanceOfType(c) || c.Dock != DockStyle.Top) continue;
            if (header != null || c.IsDisposed || !AtWindowEdge(form, c) ||
                c.Height <= 0 || c.Width <= 3 * FormsLight.Slot(c)) return null;
            header = c;
        }
        if (header == null || type.GetProperty("ShowButton") is not { CanWrite: true } show ||
            show.GetValue(header) is not true || type.GetProperty("ReadRectangle")?.PropertyType != typeof(Rectangle))
            return null;
        // These variants also own a separate action or a different target.
        foreach (var name in new[] { "MDI", "FullBox", "IsFull", "CancelButton" })
            if (type.GetProperty(name)?.GetValue(header) is not false) return null;
        if (header.DataBindings["ShowButton"] != null || header.DataBindings["Padding"] != null) return null;
        return header;
    }

    sealed class PageLights : TitleStrip.LightStrip
    {
        // Use WinForms' transparent child painting for theme fills, gradients
        // and dividers. ToolStrip's default background would add a pale band.
        internal PageLights()
        {
            SetStyle(ControlStyles.SupportsTransparentBackColor, true);
            BackColor = Color.Transparent;
            Dock = DockStyle.None;
            Anchor = AnchorStyles.Top | AnchorStyles.Left;
            AutoSize = CanOverflow = TabStop = false;
            GripStyle = ToolStripGripStyle.Hidden;
            LayoutStyle = ToolStripLayoutStyle.HorizontalStackWithOverflow;
            Margin = Padding = Padding.Empty;
            RightToLeft = RightToLeft.No;
        }

        internal Action? UpdatePolicy;
        protected override void OnPaint(PaintEventArgs e)
        {
            UpdatePolicy?.Invoke();
            base.OnPaint(e);
        }

        protected override void OnMouseEnter(EventArgs e)
        {
            UpdatePolicy?.Invoke();
            base.OnMouseEnter(e);
        }

        protected override void OnMouseDown(MouseEventArgs e)
        {
            UpdatePolicy?.Invoke();
            base.OnMouseDown(e);
        }

        protected override void OnPaintBackground(PaintEventArgs e)
        {
            var owner = Parent;
            if (owner == null || owner.IsDisposed) return;
            var state = e.Graphics.Save();
            try
            {
                e.Graphics.TranslateTransform(-Left, -Top);
                using var parent = new PaintEventArgs(e.Graphics, Bounds);
                InvokePaintBackground(owner, parent);
                InvokePaint(owner, parent);
            }
            finally { e.Graphics.Restore(state); }
        }
    }

    readonly Form form;
    readonly Control header;
    readonly Action endEdit;
    readonly PageLights strip = new();
    readonly ToolStripButton[] lights = new ToolStripButton[3];
    readonly NativeCaptionAccess native = new();
    readonly Func<bool> show, minimize, maximize;
    readonly Action<bool> setShow, setMax;
    readonly Func<Rectangle> read;
    readonly Action min;
    readonly Func<bool> maxRestore;
    Padding original, applied;
    nint hwnd;
    bool installed, disposed, editing, suspended, enabled, layoutQueued;
    FormWindowState state;

    internal PageHeaderTitle(Form owner, Control row, Type window, Action done)
    {
        form = owner;
        header = row;
        hwnd = form.Handle;
        state = form.WindowState;
        endEdit = done;
        original = applied = header.Padding;
        try
        {
            var type = window.Assembly.GetType("AntdUI.PageHeader", true)!;
            T Bind<T>(string name) where T : Delegate =>
                (T)type.GetMethod(name, BindingFlags.Public | BindingFlags.Instance)!.CreateDelegate(typeof(T), row);
            show = Bind<Func<bool>>("get_ShowButton");
            setShow = Bind<Action<bool>>("set_ShowButton");
            minimize = Bind<Func<bool>>("get_MinimizeBox");
            maximize = Bind<Func<bool>>("get_MaximizeBox");
            setMax = Bind<Action<bool>>("set_IsMax");
            read = Bind<Func<Rectangle>>("get_ReadRectangle");
            min = (Action)window.GetMethod("Min", Type.EmptyTypes)!.CreateDelegate(typeof(Action), owner);
            maxRestore = (Func<bool>)window.GetMethod("MaxRestore", Type.EmptyTypes)!.CreateDelegate(typeof(Func<bool>), owner);
            strip.UpdatePolicy = CheckPolicy;
            Populate();
            strip.WatchLights(form, lights, CancelPress, Populate);
            header.Layout += Layout;
            form.Layout += ParentLayout;
            header.DockChanged += Changed;
            header.LocationChanged += Changed;
            header.VisibleChanged += Changed;
            header.SizeChanged += Changed;
            header.PaddingChanged += Changed;
            header.DpiChangedAfterParent += Changed;
            header.ParentChanged += Changed;
            header.Disposed += Removed;
            strip.DpiChangedAfterParent += Changed;
            Refresh();
        }
        catch { Dispose(); throw; }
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
                else if (role == 1) min();
                else
                {
                    bool maximized = maxRestore();
                    if (Attached) setMax(maximized);
                }
            };
            strip.Items.Add(item);
        }
        if (installed) Refresh();
    }

    bool Allowed(int role, nint menu)
    {
        if (role == 1 && (!form.MinimizeBox || !minimize())) return false;
        if (role == 2 && (!form.MaximizeBox || !maximize())) return false;
        uint command = role == 0 ? 0xf060u : role == 1 ? 0xf020u :
            state == FormWindowState.Maximized ? 0xf120u : 0xf030u;
        return menu != 0 && (GetMenuState(menu, command, 0) & 3) == 0;
    }

    bool Active(int role, ToolStripButton item) => Attached && !editing && !strip.RepairPending &&
        lights[role] == item && item.Enabled && item.Visible && enabled && form.Visible &&
        form.IsHandleCreated && form.Handle == hwnd && IsWindowEnabled(hwnd) && !show() && Allowed(role, GetSystemMenu(hwnd, false));

    // Changing a system menu command need not change the window style or
    // the PageHeader properties. Sample the current menu on paint/input.
    void CheckPolicy()
    {
        if (!editing) Commands();
    }

    void Commands()
    {
        if (!Attached || !form.IsHandleCreated || form.Handle != hwnd) return;
        var menu = enabled ? GetSystemMenu(hwnd, false) : 0;
        for (int i = 0; i < lights.Length; i++)
        {
            bool allow = enabled && Allowed(i, menu);
            if (!allow && strip.PressedRole == i) CancelPress();
            if (lights[i].Enabled != allow) lights[i].Enabled = allow;
        }
    }

    void ParentLayout(object? sender, LayoutEventArgs args)
    {
        // Parent layout runs before docking has placed all siblings. A single
        // deferred pass handles the final z-order even if no location changed.
        if (layoutQueued || disposed || editing || suspended || form.Disposing ||
            !form.IsHandleCreated || form.Handle != hwnd) return;
        layoutQueued = true;
        try { form.BeginInvoke(new Action(AfterDock)); }
        catch (InvalidOperationException) { layoutQueued = false; }
    }

    void AfterDock()
    {
        layoutQueued = false;
        Refresh();
    }

    bool Blocked(Rectangle bounds)
    {
        if (!form.Visible) return false;
        foreach (Control child in header.Controls)
            if (child != strip && child.Visible && child.Bounds.IntersectsWith(bounds)) return true;
        var footprint = bounds;
        footprint.Offset(header.Location);
        foreach (Control sibling in form.Controls)
        {
            if (sibling == header) break;
            if (sibling.Visible && sibling.Bounds.IntersectsWith(footprint)) return true;
        }
        return false;
    }

    void Layout(object? sender, LayoutEventArgs args) => Refresh();
    void Changed(object? sender, EventArgs args) => Refresh();
    void Removed(object? sender, EventArgs args) => Dispose();

    void Refresh()
    {
        if (editing || disposed || suspended || header.IsDisposed || header.Disposing ||
            form.Disposing || !form.IsHandleCreated || form.Handle != hwnd) return;
        editing = true;
        header.SuspendLayout();
        try
        {
            if (!AtWindowEdge(form, header))
            {
                ReturnRow();
                return;
            }
            if (!installed)
            {
                if (!show()) return;
                original = applied = header.Padding;
                installed = true;
                if (!Retire()) { ReturnRow(); return; }
                header.Controls.Add(strip);
            }
            if (strip.Parent != header || strip.IsDisposed) { ReturnRow(); return; }
            if (show()) setShow(false);
            var padding = header.Padding;
            if (padding != applied)
                original = new Padding(padding.Left == applied.Left ? original.Left : padding.Left,
                    padding.Top, padding.Right, padding.Bottom);
            strip.RefreshFaces();
            int width = 0;
            foreach (var item in lights) width += item.GetPreferredSize(Size.Empty).Width;
            applied = new Padding(original.Left + width, original.Top, original.Right, original.Bottom);
            if (header.Padding != applied) header.Padding = applied;
            var line = read();
            var client = header.ClientRectangle;
            if (line.Left < client.Left + width || line.Height <= 0 ||
                line.Top < client.Top || line.Bottom > client.Bottom || line.Width <= 0)
            {
                ReturnRow();
                return;
            }
            if (strip.ContentHeight != line.Height)
            {
                CancelPress();
                strip.ContentHeight = line.Height;
                strip.RefreshFaces();
            }
            var bounds = new Rectangle(client.Left, line.Top, width, line.Height);
            if (Blocked(bounds)) { ReturnRow(); return; }
            if (strip.Bounds != bounds) { CancelPress(); strip.Bounds = bounds; }
            Commands();
        }
        finally
        {
            try { header.ResumeLayout(true); }
            finally { editing = false; endEdit(); }
        }
    }

    bool Retire()
    {
        // Like WPF custom chrome, Window subtracts the caption a second
        // time when maximized. Preserve its other three client edges.
        native.Sync(hwnd, true);
        return native.RetiredFrame && native.WatchFrame(hwnd, true);
    }

    void ReleaseFrame()
    {
        if (hwnd == 0) return;
        native.UnwatchFrame(hwnd);
        if (form.IsHandleCreated && form.Handle == hwnd) native.Sync(hwnd, false);
    }

    void ReturnRow()
    {
        if (!installed) return;
        installed = false;
        CancelPress();
        ReleaseFrame();
        if (header.IsDisposed || header.Disposing) return;
        if (strip.Parent == header) header.Controls.Remove(strip);
        if (header.Padding == applied) header.Padding = original;
        if (!show()) setShow(true);
    }

    internal bool Before(ref Message m)
    {
        if (!Attached || m.HWnd != hwnd) return false;
        if (m.Msg != 0x3d || unchecked((int)m.LParam.ToInt64()) != -2) return false;
        m.Result = native.Respond(hwnd, m.WParam);
        return m.Result != IntPtr.Zero;
    }

    internal void After(ref Message m)
    {
        if (!Attached || m.HWnd != hwnd) return;
        if (m.Msg is 0x7d or 0x2e0) Refresh();
        else if (m.Msg is 0x117 or 0x125) Commands();
    }

    internal override bool Attached => installed && !suspended && !disposed && strip.Parent == header && header.Parent == form;
    internal override bool Editing => editing;
    internal override ToolStrip Bar => strip;
    internal override Control PaintSurface => header;
    internal override void CancelPress() => strip.PressedRole = -1;
    internal override void WindowEnabled(bool value) { enabled = value; CancelPress(); Commands(); }
    internal override void WindowSized(FormWindowState value)
    {
        if (state != value) CancelPress();
        state = value;
        if (!editing) Commands();
    }
    internal override void SuspendInput()
    {
        CancelPress();
        suspended = true;
        layoutQueued = false;
        ReleaseFrame();
        hwnd = 0;
    }
    internal override bool CanResume() => suspended && installed && !disposed && !header.IsDisposed &&
        strip.Parent == header && header.Parent == form && !show();
    internal override bool ResumeInput()
    {
        if (!CanResume()) return false;
        hwnd = form.Handle;
        suspended = false;
        if (!Retire()) return false;
        Refresh();
        return Attached;
    }

    internal override int Metric(int key, int index = 0)
    {
        if (!Attached || !strip.Visible) return 0;
        return key switch {
            9 => strip.Width, 10 => lights[0].Height,
            12 or 15 => show() ? 1 + (minimize() ? 1 : 0) + (maximize() ? 1 : 0) : 0,
            16 or 17 => strip.Center(lights, index, key == 16),
            _ => 0
        };
    }

    public override void Dispose()
    {
        if (disposed) return;
        disposed = true;
        header.Layout -= Layout;
        form.Layout -= ParentLayout;
        header.DockChanged -= Changed;
        header.LocationChanged -= Changed;
        header.VisibleChanged -= Changed;
        header.SizeChanged -= Changed;
        header.PaddingChanged -= Changed;
        header.DpiChangedAfterParent -= Changed;
        header.ParentChanged -= Changed;
        header.Disposed -= Removed;
        strip.UpdatePolicy = null;
        strip.DpiChangedAfterParent -= Changed;
        try { ReturnRow(); }
        finally { strip.Dispose(); }
    }
}
