using System;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using Macdows.WpfInline;

namespace Macdows.WinFormsInline;

// A Form's default layout engine allocates the caption and the fill control
// in one dock pass. No coordinates, reparenting or changes to the body.
internal sealed class DockedFrame : FormsTitle
{
    const int DialogFrame = 0x400000, Caption = 0xc00000, Border = 0x800000, Frame = 0x40000, Menu = 0x80000;
    const int DialogEdge = 1, ToolWindow = 0x80, ClientEdge = 0x200, ContextHelp = 0x400;
    [StructLayout(LayoutKind.Sequential)]
    struct Rect { internal int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] static extern bool AdjustWindowRectExForDpi(ref Rect r,int style,bool menu,int ex,uint dpi);
    const int MinBox = 0x20000, MaxBox = 0x10000;
    const int Child = 0x40000000, MdiChildStyle = 0x40, Minimized = 0x20000000, Maximized = 0x1000000;
    const int WmSize = 5;
    [DllImport("user32.dll")] static extern int GetWindowLongW(nint h, int index);
    [DllImport("user32.dll")] static extern nint GetMenu(nint h);
    [DllImport("user32.dll")] static extern nint GetSystemMenu(nint h, bool reset);
    [DllImport("user32.dll")] static extern uint GetMenuState(nint menu, uint command, uint flags);
    [DllImport("user32.dll")] static extern bool IsWindowEnabled(nint h);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(nint h);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern nint GetPropW(nint h, string key);
    [DllImport("user32.dll")] static extern nint SendMessageW(nint h, uint message, nint w, nint l);
    [DllImport("user32.dll")] static extern uint GetDpiForWindow(nint h);
    [DllImport("user32.dll")] static extern int GetSystemMetricsForDpi(int index, uint dpi);
    [DllImport("user32.dll")] static extern bool SetWindowPos(nint h, nint after, int x, int y, int cx, int cy, uint flags);

    // Route blank space and the icon back to the native move/system-menu path.
    sealed class CaptionStrip : TitleStrip.LightStrip
    {
        [DllImport("dwmapi.dll")]
        static extern int DwmGetWindowAttribute(IntPtr hwnd, int key, out Rect value, int size);
        [DllImport("user32.dll")]
        static extern bool LogicalToPhysicalPointForPerMonitorDPI(IntPtr hwnd, ref Point point);

        // Use two points from this very strip. Legacy 96-DPI forms may be
        // virtualized while DWM always gives us physical monitor pixels.
        internal override int FrameInset(int gap)
        {
            if (!IsHandleCreated || Parent is not Form owner || !owner.IsHandleCreated || !Visible ||
                owner.IsMdiChild || owner.WindowState == FormWindowState.Minimized || ClientSize.Width < 2 * gap ||
                DwmGetWindowAttribute(owner.Handle, 9, out var frame, 16) < 0 || frame.Right <= frame.Left)
                return gap;
            var area = RectangleToScreen(ClientRectangle);
            var start = area.Location;
            // SetBounds can shrink the HWND before the strip is arranged.
            // Keep both conversion points inside the leading slot.
            int span = Math.Min(area.Width - 1, 2 * gap);
            var end = new Point(area.Left + span, area.Top);
            if (!LogicalToPhysicalPointForPerMonitorDPI(owner.Handle, ref start) ||
                !LogicalToPhysicalPointForPerMonitorDPI(owner.Handle, ref end) || end.X <= start.X) return gap;
            double scale = (double)(end.X - start.X) / span;
            // DWM can still report the previous right edge inside WM_SIZE.
            // Only the leading edge participates in this alignment.
            int trim = (int)Math.Round((start.X - frame.Left) / scale, MidpointRounding.AwayFromZero);
            return trim >= -gap && trim <= gap / 2 ? gap - trim : gap;
        }

        protected override void OnVisibleChanged(EventArgs e)
        {
            base.OnVisibleChanged(e);
            if (Visible && IsHandleCreated) RefreshFaces();
        }

        internal Action? RepairItems;

        protected override void OnParentChanged(EventArgs e)
        {
            PressedRole = -1;
            if (IsHandleCreated && Capture) Capture = false;
            base.OnParentChanged(e);
        }

        protected override void WndProc(ref Message m)
        {
            if (m.Msg is 0xf or 0x317 or 0x318) RepairItems?.Invoke();
            if (m.Msg == 0x1f || (m.Msg == 0x215 && !Releasing)) PressedRole = -1;
            if (m.Msg == 0x84 && GetItemAt(PointToClient(new Point(unchecked((int)m.LParam.ToInt64())))) is not ToolStripButton)
            {
                m.Result = new IntPtr(-1); // HTTRANSPARENT
                return;
            }
            base.WndProc(ref m);
        }
    }

    readonly Form form;
    internal enum Role { Window, MdiParent, MdiChild }
    readonly Role role;
    readonly Action endEdit;
    readonly NativeCaptionAccess native = new();
    static CaptionStrip NewStrip() => new() {
        Name = "MacdowsTitleLights", GripStyle = ToolStripGripStyle.Hidden,
        AutoSize = false, CanOverflow = false, TabStop = false, Dock = DockStyle.Top,
        Padding = Padding.Empty, Margin = Padding.Empty, RightToLeft = RightToLeft.No,
        LayoutStyle = ToolStripLayoutStyle.HorizontalStackWithOverflow
    };
    CaptionStrip strip = NewStrip();
    readonly ToolStripButton[] lights = new ToolStripButton[3];
    ToolStripLabel icon = null!, text = null!;
    Icon? originalIcon;
    bool editing, disposed, suspended, enabled = true, parentEnabled = true;
    FormWindowState windowState;
    nint hwnd;

    static bool Tool(Form f) => f.FormBorderStyle is FormBorderStyle.FixedToolWindow or FormBorderStyle.SizableToolWindow;
    static bool Sizing(Form f) => f.FormBorderStyle is FormBorderStyle.Sizable or FormBorderStyle.SizableToolWindow;
    static bool HasDialogEdge(Form f) => f.FormBorderStyle == FormBorderStyle.FixedDialog || (!Tool(f) && !f.ShowIcon);

    // Keep the original Form padding around the body only. The standard
    // dock engine ignores child margins, so reserve nonzero edges after
    // the caption. The bottom inset can stay on the form itself.
    sealed class BodyInset : Control
    {
        internal BodyInset(DockStyle edge)
        {
            SetStyle(ControlStyles.Selectable, false);
            TabStop = false;
            Dock = edge;
            AccessibleRole = AccessibleRole.None;
        }

        protected override void WndProc(ref Message m)
        {
            if (m.Msg == 0x84) { m.Result = new IntPtr(-1); return; }
            base.WndProc(ref m);
        }
    }

    // With WS_DLGFRAME retired, a fixed Form can lose the invisible
    // DWM rim on three sides. Keep the same USER32 edge where it measures
    // within the original client margins. Never resize the window to hide the loss.
    [DllImport("user32.dll")] static extern int SetWindowLongW(nint h, int index, int value);
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(nint h, int key, out int value, int bytes);
    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(nint h, int key, ref int value, int bytes);
    const int NcEnabled = 1, NcPolicy = 2;
    bool initialRendering, fixedRim, addedEdge, forcedRendering, wideRim;

    bool RetainRim()
    {
        if (!fixedRim) return true;
        if (wideRim)
        {
            int style = GetWindowLongW(hwnd, -16);
            if ((style & Frame) == 0) SetWindowLongW(hwnd, -16, style | Frame);
            return (style & Frame) != 0 || (GetWindowLongW(hwnd, -16) & Frame) != 0;
        }
        int ex = GetWindowLongW(hwnd, -20);
        if ((ex & DialogEdge) != 0 && forcedRendering) return true;
        if ((ex & DialogEdge) == 0)
        {
            SetWindowLongW(hwnd, -20, ex | DialogEdge);
            if ((GetWindowLongW(hwnd, -20) & DialogEdge) == 0) return false;
            addedEdge = true;
        }
        // A transition from enabled to disabled on caption retirement
        // identifies the use-window-style policy. Preserve explicit policies.
        if (DwmGetWindowAttribute(hwnd, NcEnabled, out int on, 4) < 0) return false;
        if (on != 0 || forcedRendering) return true;
        int policy = 2; // DWMNCRP_ENABLED
        if (DwmSetWindowAttribute(hwnd, NcPolicy, ref policy, 4) < 0) return false;
        forcedRendering = true;
        return true;
    }

    void ReleaseRim()
    {
        fixedRim = false;
        if (wideRim)
        {
            wideRim = false;
            int style = GetWindowLongW(hwnd, -16);
            if (!Sizing(form) && (style & Frame) != 0)
                SetWindowLongW(hwnd, -16, style & ~Frame);
        }
        if (forcedRendering)
        {
            forcedRendering = false;
            int policy = 0; // DWMNCRP_USEWINDOWSTYLE
            if (DwmGetWindowAttribute(hwnd, NcEnabled, out int on, 4) >= 0 && on != 0)
                DwmSetWindowAttribute(hwnd, NcPolicy, ref policy, 4);
        }
        if (addedEdge)
        {
            addedEdge = false;
            int ex = GetWindowLongW(hwnd, -20);
            if (!HasDialogEdge(form) && (ex & DialogEdge) != 0)
                SetWindowLongW(hwnd, -20, ex & ~DialogEdge);
        }
    }

    Padding bodyPadding;
    Padding? framePadding;
    BodyInset? left, top, right;

    void Inset(ref BodyInset? slot, DockStyle edge, int size)
    {
        if (size == 0)
        {
            slot?.Dispose();
            slot = null;
            return;
        }
        if (slot == null || slot.IsDisposed) slot = new BodyInset(edge);
        if (edge == DockStyle.Top) slot.Height = size;
        else slot.Width = size;
        if (slot.Parent != form) form.Controls.Add(slot);
    }

    // The caption is docked first, then any body insets. Keep the original
    // ordering of every business control and avoid Z changes on theme refresh.
    bool Ordered()
    {
        var children = form.Controls;
        int i = children.Count - 1;
        // DefaultLayout reserves the remaining area for the MDI client
        // after laying out all edge-docked controls, even when it is last.
        if (role == Role.MdiParent && i >= 0 && children[i] is MdiClient) --i;
        bool Next(Control? slot) => slot == null || (i >= 0 && children[i--] == slot);
        return Next(strip) && Next(top) && Next(right) && Next(left);
    }

    // USER32 supplies the themed frame widths at the current DPI. Only
    // restore lost border thickness. The dock engine places every item.
    bool ApplyFramePadding()
    {
        int thickness = 0;
        if (!native.RetiredFrame)
            initialRendering = role == Role.Window && DwmGetWindowAttribute(hwnd, NcEnabled, out int enabled, 4) >= 0 && enabled != 0;
        if (fixedRim && Sizing(form)) ReleaseRim();
        if (!Sizing(form))
        {
            int style = GetWindowLongW(hwnd, -16) & ~Frame, ex = GetWindowLongW(hwnd, -20);
            uint dpi = GetDpiForWindow(hwnd);
            Rect original = default, retired = default;
            if (!AdjustWindowRectExForDpi(ref original, style | Caption, false, ex, dpi) ||
                !AdjustWindowRectExForDpi(ref retired, style & ~DialogFrame, false, ex, dpi)) return false;
            fixedRim = initialRendering;
            // Some themes allocate a wider rim to maximizable fixed forms.
            // Keep the original client inset minus the actual dialog edge.
            if (fixedRim)
            {
                Rect edge = default;
                if (!AdjustWindowRectExForDpi(ref edge, style & ~DialogFrame, false, ex | DialogEdge, dpi) ||
                    edge.Left != -edge.Right || edge.Right != edge.Bottom || edge.Right < retired.Right)
                    return false;
                if (original.Right > edge.Right)
                {
                    Rect wide = default;
                    if (!AdjustWindowRectExForDpi(ref wide, (style & ~DialogFrame) | Frame, false, ex, dpi) ||
                        wide.Left != original.Left || wide.Right != original.Right || wide.Bottom != original.Bottom)
                        return false;
                    wideRim = true;
                    edge = wide;
                }
                retired = edge;
            }
            thickness = original.Right - retired.Right;
            if (thickness < 0 || thickness != original.Bottom - retired.Bottom) return false;
        }
        if (form.Padding != framePadding) bodyPadding = form.Padding;
        if (bodyPadding.Left < 0 || bodyPadding.Right < 0 || bodyPadding.Top < 0 || bodyPadding.Bottom < 0) return false;
        // Restore lost margins around the body only. Let the caption
        // consume the old top frame and reach both client edges.
        var layout = new Padding(0, 0, 0, thickness + bodyPadding.Bottom);
        strip.Height = GetSystemMetricsForDpi(Tool(form) ? 51 : 4, GetDpiForWindow(hwnd)) + thickness;
        framePadding = layout;
        if (form.Padding != layout) form.Padding = layout;
        Inset(ref left, DockStyle.Left, thickness + bodyPadding.Left);
        Inset(ref right, DockStyle.Right, thickness + bodyPadding.Right);
        Inset(ref top, DockStyle.Top, bodyPadding.Top);
        return form.Padding == layout;
    }

    void ClearPadding()
    {
        left?.Dispose();
        right?.Dispose();
        top?.Dispose();
        left = right = top = null;
        if (form.Padding == framePadding && form.Padding != bodyPadding) form.Padding = bodyPadding;
        framePadding = null;
    }

    static bool Compatible(Form f, ToolStrip? bar, bool retired, Role role, bool wide = false)
    {
        bool child = role == Role.MdiChild;
        if (!f.IsHandleCreated || f.IsDisposed || f.Disposing || f.IsMdiChild != child || f.TopLevel == child ||
            f.IsMdiContainer != (role == Role.MdiParent) ||
            (role != Role.Window && (f.FormBorderStyle != FormBorderStyle.Sizable || f.Padding.Horizontal != 0 || f.Padding.Top != 0)) ||
            f.FormBorderStyle == FormBorderStyle.None || !f.ControlBox || f.HelpButton || f.AutoScroll ||
            f.AutoSize || f.Region != null ||
            f.LayoutEngine.GetType().FullName != "System.Windows.Forms.Layout.DefaultLayout" ||
            (!child && GetMenu(f.Handle) != 0)) return false;
        // A child uses the menu slot for its control ID. Only its restored
        // state has a caption in the MDI client itself.
        if (child && (f.Parent is not MdiClient || (GetWindowLongW(f.Handle, -20) & MdiChildStyle) == 0 ||
            (GetWindowLongW(f.Handle, -16) & (Minimized | Maximized)) != 0)) return false;
#if NETFRAMEWORK
        // The native menu may not have an HMENU yet during handle creation.
        // It would sit above every docked control, including the caption.
        if (f.Menu != null) return false;
#endif
        bool fill = false;
        foreach (Control control in f.Controls)
        {
            if (control == bar || (bar != null && control is BodyInset)) continue;
            if (control is ToolStrip && control.Name == "PART_TitleBar") return false;
            if (role == Role.MdiParent && control is MdiClient)
            {
                if (fill || control.Dock != DockStyle.Fill) return false;
                fill = true;
                continue;
            }
            if (control.Dock is DockStyle.Top or DockStyle.Bottom or DockStyle.Left or DockStyle.Right) continue;
            if (role == Role.MdiParent || control.Dock != DockStyle.Fill || fill || control is ToolStrip || f.Controls[0] != control) return false;
            fill = true;
        }
        // A plain Form can be a modal owner with no fill control, or use
        // only edge-docked controls. Wait until construction has finished.
        // Do not cover a derived form's potentially owner-drawn client.
        if (!fill && (role == Role.MdiParent || f.GetType() != typeof(Form) ||
            (bar == null && !IsWindowVisible(f.Handle) &&
             GetPropW(f.Handle, "Macdows.WindowStyler.PendingShow.v1") == 0))) return false;
        int ext = GetWindowLongW(f.Handle, -20);
        int edges = (Tool(f) ? ToolWindow : 0) | (f.FormBorderStyle == FormBorderStyle.Fixed3D ? ClientEdge : 0);
        if ((ext & (ToolWindow | ClientEdge | ContextHelp)) != edges ||
            (!retired && ((ext & DialogEdge) != 0) != HasDialogEdge(f))) return false;
        int expected = (child ? Child : 0) | (retired ? Border : Caption) | Menu | (Sizing(f) ? Frame : 0) |
            (f.MinimizeBox ? MinBox : 0) | (f.MaximizeBox ? MaxBox : 0);
        int actual = GetWindowLongW(f.Handle, -16);
        if (wide && !Sizing(f)) actual &= ~Frame;
        return (actual & (Caption | Frame | Menu | MinBox | MaxBox | Child)) == expected &&
            GetSystemMenu(f.Handle, false) != 0;
    }

    internal static bool Supports(Form form, Role role = Role.Window) => Compatible(form, null, false, role);
    internal override bool Attached => !disposed && !suspended && native.RetiredFrame && strip.Parent == form;
    internal override bool Editing => editing;
    internal override ToolStrip Bar => strip;

    internal DockedFrame(Form window, Action done, Role kind = Role.Window)
    {
        form = window;
        windowState = form.WindowState;
        role = kind;
        native.MdiChild = role == Role.MdiChild;
        endEdit = done;
        hwnd = form.Handle;
        try
        {
            PopulateStrip();
            form.TextChanged += Rename;
            form.PaddingChanged += Changed;
            form.StyleChanged += Changed;
            form.Layout += LayoutChanged;
            form.RightToLeftChanged += Changed;
            form.RightToLeftLayoutChanged += Changed;
            Refresh();
        }
        catch { Dispose(); throw; }
    }

    // Items.Clear raises ItemRemoved inside its removal loop. Invalidate the
    // binding immediately, but wait for the next paint or UI dispatch to edit.
    void ItemRemoved(object? sender, ToolStripItemEventArgs e)
    {
        if (disposed || sender != strip || strip.Disposing || strip.IsDisposed || strip.RepairItems != null ||
            (e.Item != icon && e.Item != text && !(e.Item is ToolStripButton b && Array.IndexOf(lights, b) >= 0))) return;
        strip.RepairItems = RepairItems;
        CancelPress();
        if (form.IsHandleCreated && !form.Disposing) form.BeginInvoke(new Action(RepairItems));
    }

    void RepairItems()
    {
        if (disposed || editing || suspended || strip.RepairItems == null || strip.IsDisposed ||
            strip.Disposing || form.Disposing || form.IsDisposed || !Attached) return;
        editing = true;
        strip.SuspendLayout();
        try
        {
            foreach (var item in lights) item.Dispose();
            icon.Image?.Dispose();
            icon.Dispose();
            text.Dispose();
            PopulateStrip();
            CaptionItems();
        }
        finally
        {
            try { strip.ResumeLayout(true); }
            finally { editing = false; endEdit(); }
        }
    }

    void PopulateStrip()
    {
        strip.RepairItems = null;
        strip.ItemRemoved -= ItemRemoved;
        strip.ItemRemoved += ItemRemoved;
        icon = new ToolStripLabel { Overflow = ToolStripItemOverflow.Never, DisplayStyle = ToolStripItemDisplayStyle.Image };
        text = new ToolStripLabel { Overflow = ToolStripItemOverflow.Never, AutoToolTip = false };
        originalIcon = null;
        string[] names = role == Role.MdiChild
            ? new[] { "Close document", "Minimize document", "Maximize document" }
            : new[] { "Close window", "Minimize window", "Maximize or restore window" };
        Color[] colors = { FormsLight.Red, FormsLight.Yellow, FormsLight.Green };
        for (int i = 0; i < lights.Length; ++i)
        {
            int role = i;
            var item = new TitleStrip.LightItem(i == 0) {
                AccessibleName = names[i], ToolTipText = names[i], Name = "MacdowsTitleLight" + i,
                ForeColor = colors[i]
            };
            lights[i] = item;
            item.MouseDown += (_, e) => {
                if (lights[role] == item)
                    strip.PressedRole = e.Button == MouseButtons.Left && Active(role) ? role : -1;
            };
            item.Click += (_, _) => {
                // ToolStrip raises Click inside MouseUp while it still
                // owns capture. USER32 can ignore SC_CLOSE in that state.
                if (lights[role] != item || (strip.Releasing && strip.PressedRole != role)) return;
                if (strip.Releasing && strip.Capture) strip.Capture = false;
                if (lights[role] == item && (!strip.Releasing || strip.PressedRole == role) && Active(role))
                    SendMessageW(hwnd, 0x112, Command(role), 0);
            };
            strip.Items.Insert(i, item);
        }
        strip.Items.Insert(lights.Length, icon);
        strip.Items.Insert(lights.Length + 1, text);
    }

    int Command(int i) => i == 0 ? 0xf060 : i == 1 ? 0xf020 :
        form.WindowState == FormWindowState.Maximized ? 0xf120 : 0xf030;

    bool Allowed(int i) => (GetMenuState(GetSystemMenu(hwnd, false), (uint)Command(i), 0) & 3) == 0;
    bool Active(int i) => Attached && strip.RepairItems == null && !editing && enabled && parentEnabled && form.Visible && form.Handle == hwnd &&
        IsWindowEnabled(hwnd) && lights[i].Available && lights[i].Enabled && Compatible(form, strip, true, role, wideRim) && Allowed(i);

    bool ReservePair => role == Role.Window && (Tool(form) ||
        (!Sizing(form) && !form.MaximizeBox));
    bool RoomForPair
    {
        get
        {
            int width = strip.Padding.Horizontal + SystemInformation.DragSize.Width;
            foreach (var light in lights)
                width += light.GetPreferredSize(Size.Empty).Width + light.Margin.Horizontal;
            if (icon.Available) width += icon.GetPreferredSize(Size.Empty).Width + icon.Margin.Horizontal;
            width += text.GetPreferredSize(Size.Empty).Width + text.Margin.Horizontal;
            return form.DisplayRectangle.Width >= width;
        }
    }

    void Commands()
    {
        bool reserve = ReservePair && RoomForPair;
        for (int i = 0; i < lights.Length; i++)
        {
            var item = lights[i];
            bool present = i == 0 || (!Tool(form) && (i == 1 ? form.MinimizeBox : form.MaximizeBox));
            item.Available = present || reserve;
            bool allowed = present && Allowed(i);
            if (!allowed && strip.PressedRole == i) strip.PressedRole = -1;
            item.Enabled = allowed;
        }
    }

    void Rename(object? sender, EventArgs args)
    {
        if (!Attached || editing) return;
        text.Text = form.Text.Replace("&", "&&");
        if (ReservePair && lights[2].Available != RoomForPair) Refresh();
    }

    void CaptionItems()
    {
        text.Text = form.Text.Replace("&", "&&");
        text.RightToLeft = form.RightToLeft;
        var current = form.ShowIcon && !Tool(form) ? form.Icon : null;
        if (current != originalIcon)
        {
            var previous = icon.Image;
            icon.Image = current?.ToBitmap();
            originalIcon = current;
            previous?.Dispose();
        }
        icon.Available = current != null;
        Commands();
    }

    void Changed(object? sender, EventArgs args) => Refresh();
    void LayoutChanged(object? sender, LayoutEventArgs args)
    {
        if (editing || suspended || disposed) return;
        if (!Attached)
        {
            // Controls.Clear can remove our strip in the same layout batch
            // that installs the new page. The HWND still has the retired
            // caption style. Refresh must match that style or give it back.
            if (native.RetiredFrame || strip.Parent == form || Compatible(form, strip, false, role)) Refresh();
            return;
        }
        // SetBoundsCore can suspend layout until after WM_SIZE. Reconcile
        // only when the final display area crosses the compact threshold.
        if (form.Padding != framePadding || !Ordered() || strip.Dock != DockStyle.Top ||
            !Compatible(form, strip, true, role, wideRim) ||
            (ReservePair && lights[2].Available != RoomForPair)) Refresh();
    }

    void Refresh()
    {
        if (disposed || editing || suspended || form.Disposing || !form.IsHandleCreated || form.Handle != hwnd) return;
        editing = true;
        strip.PressedRole = -1;
        form.SuspendLayout();
        try
        {
            bool retired = native.RetiredFrame;
            if (!Compatible(form, strip, retired, role, wideRim))
            {
                ReturnFrame();
                return;
            }
            // A page owner may dispose every previous child after Clear.
            // Recreate only our own items, retaining the form subscriptions.
            if (strip.IsDisposed || strip.Disposing)
            {
                icon.Image?.Dispose();
                strip = NewStrip();
                PopulateStrip();
            }
            CaptionItems();
            if (!ApplyFramePadding()) { ReturnFrame(); return; }
            strip.Dock = DockStyle.Top;
            if (strip.Parent != form) form.Controls.Add(strip);
            if (!Ordered())
            {
                left?.SendToBack();
                right?.SendToBack();
                top?.SendToBack();
                var children = form.Controls;
                if (role == Role.MdiParent && children[children.Count - 1] is MdiClient)
                    children.SetChildIndex(strip, children.Count - 2);
                else strip.SendToBack();
            }
            strip.Visible = true;
            strip.Enabled = true;
            if (strip.Parent != form || !Ordered() || form.Padding != framePadding ||
                !Compatible(form, strip, retired, role, wideRim))
            {
                ReturnFrame();
                return;
            }
            native.Sync(hwnd, true);
            if (!native.RetiredFrame || !RetainRim()) { ReturnFrame(); return; }
            native.SyncBorder(hwnd);
            if (!retired && !SetWindowPos(hwnd, 0, 0, 0, 0, 0, 0x37)) ReturnFrame();
        }
        finally
        {
            try
            {
                form.ResumeLayout(true);
                if (Attached && !strip.IsDisposed) strip.RefreshFaces();
            }
            finally { editing = false; endEdit(); }
        }
    }

    void ReturnFrame()
    {
        strip.PressedRole = -1;
        if (!strip.IsDisposed && !strip.Disposing)
        {
            strip.Enabled = false;
            strip.Visible = false;
            if (strip.Parent == form) form.Controls.Remove(strip);
        }
        ClearPadding();
        bool retired = native.RetiredFrame;
        if (hwnd == 0 || !form.IsHandleCreated || form.Handle != hwnd) return;
        ReleaseRim();
        native.Sync(hwnd, false);
        if (retired)
        {
            SetWindowPos(hwnd, 0, 0, 0, 0, 0, 0x37);
            if (role == Role.MdiChild && form.Parent is MdiClient { IsHandleCreated: true } client &&
                (GetWindowLongW(hwnd, -16) & Maximized) != 0)
            {
                // MDI initially maximized with the retired caption style.
                // Replay the current client size once so the MDI layout
                // accounts for the restored border before painting the body.
                var size = client.ClientSize;
                SendMessageW(client.Handle, WmSize, 0, (size.Width & 0xffff) | (size.Height << 16));
            }
        }
    }

    internal bool Before(ref Message m)
    {
        if (!Attached || editing) return false;
        // A measured wide fixed rim reserves the original DWM margin.
        // The extra style must not give the user a resize command.
        if (wideRim && m.Msg == 0x112 && (m.WParam.ToInt64() & 0xfff0) == 0xf000)
        {
            m.Result = IntPtr.Zero;
            return true;
        }
        if (native.RetiredInput((uint)m.Msg, m.WParam, out var reply))
        {
            m.Result = reply;
            return true;
        }
        if (m.Msg == 0x3d && unchecked((int)m.LParam.ToInt64()) == -2)
        {
            m.Result = native.Respond(hwnd, m.WParam);
            return m.Result != IntPtr.Zero;
        }
        if (m.Msg == 0x84)
        {
            var point = new Point(unchecked((int)m.LParam.ToInt64()));
            if (form.GetChildAtPoint(form.PointToClient(point)) != strip) return false;
            var item = strip.GetItemAt(strip.PointToClient(point));
            if (item is ToolStripButton) return false;
            m.Result = new IntPtr(item == icon ? 3 : 2);
            return true;
        }
        return false;
    }

    internal void After(ref Message m)
    {
        if (editing || suspended || disposed || m.HWnd != hwnd) return;
        // WinForms may save the enlarged client area on maximize/minimize
        // and add the system caption again on restore. While non-normal,
        // assigning Height records an outer extent without resizing the HWND.
        const int stateChanged = 0x8000, noSize = 1;
        if (m.Msg == 0x47 && m.LParam != IntPtr.Zero && role == Role.Window && Attached &&
            Sizing(form) && form.WindowState != FormWindowState.Normal &&
            (Marshal.ReadInt32(m.LParam, 2 * IntPtr.Size + 16) & (stateChanged | noSize)) == stateChanged &&
            form.RestoreBounds.Height > 0)
            form.Height = form.RestoreBounds.Height;
        m.Result = native.AfterCaption(hwnd, (uint)m.Msg, m.WParam, m.LParam, m.Result);
        if (wideRim && m.Msg == 0x84 && m.Result.ToInt64() is >= 10 and <= 17)
            m.Result = new IntPtr(18); // HTBORDER
        if (m.Msg == 0x7c) native.GuardRefresh(m.WParam, m.LParam);
        else if (m.Msg == 0x24) native.PreserveWorkArea(m.LParam);
        else if (m.Msg == WmSize && role == Role.MdiChild && Attached != (m.WParam == IntPtr.Zero)) Refresh();
        else if (m.Msg is 0x7d or 0x31a or 0x2e0 or 0x1a or 0x80) Refresh();
        else if (m.Msg is 0x117 or 0x125 && Attached) Commands();
    }

    internal override void CancelPress()
    {
        if (strip.PressedRole < 0) return;
        strip.PressedRole = -1;
        if (strip.IsHandleCreated && strip.Capture) strip.Capture = false;
    }

    internal void ParentEnabled(bool value)
    {
        parentEnabled = value;
        strip.PressedRole = -1;
        if (!value && strip.IsHandleCreated && strip.Capture) strip.Capture = false;
    }

    internal override void WindowEnabled(bool value) { enabled = value; strip.PressedRole = -1; }
    internal override void WindowSized(FormWindowState state)
    {
        if (windowState != state)
        {
            strip.PressedRole = -1;
            if (state != FormWindowState.Minimized && Attached && !editing) strip.RefreshFaces();
        }
        windowState = state;
        if (Attached && !editing) Commands();
    }
    internal override void SuspendInput()
    {
        suspended = true;
        strip.PressedRole = -1;
        ReleaseRim();
        native.Sync(hwnd, false);
        hwnd = 0;
    }
    internal override bool CanResume() => suspended && !disposed && Compatible(form, strip, false, role);
    internal override bool ResumeInput()
    {
        if (!CanResume()) return false;
        hwnd = form.Handle;
        suspended = false;
        Refresh();
        return Attached;
    }

    internal override int Metric(int key, int index = 0)
    {
        if (!Attached || !strip.Visible) return 0;
        if (key is 16 or 17) return strip.Center(lights, index, key == 16);
        if (key == 10) return lights[0].Height;
        if (key != 9) return 0;
        int width = 0;
        foreach (var light in lights) if (light.Available) width += light.Width;
        return width;
    }

    public override void Dispose()
    {
        if (disposed) return;
        disposed = true;
        form.TextChanged -= Rename;
        form.PaddingChanged -= Changed;
        form.StyleChanged -= Changed;
        form.Layout -= LayoutChanged;
        form.RightToLeftChanged -= Changed;
        form.RightToLeftLayoutChanged -= Changed;
        if (!form.IsDisposed && !form.Disposing)
        {
            form.SuspendLayout();
            try { ReturnFrame(); }
            finally { form.ResumeLayout(true); }
        }
        icon.Image?.Dispose();
        strip.Dispose();
    }
}
