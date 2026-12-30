// Shared by the .NET Framework notification host, ToolStrip and UltraToolbars.
using System;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Windows.Forms;

namespace Macdows.WinFormsInline
{
    internal static class FormsLight
    {
        internal static readonly Color Red = Color.FromArgb(255, 95, 87);
        internal static readonly Color Yellow = Color.FromArgb(255, 189, 46);
        internal static readonly Color Green = Color.FromArgb(40, 200, 64);
        internal static readonly Color Disabled = Color.FromArgb(150, 150, 150);

        [System.Runtime.InteropServices.DllImport("user32.dll")]
        static extern int GetDpiForWindow(IntPtr hwnd);

        // Legacy WinForms can report DeviceDpi=96 inside a per-monitor aware
        // 144 DPI window. Ask the owning HWND without creating a child handle.
        internal static int Dpi(Control owner)
        {
            for (var c = owner; c != null; c = c.Parent)
            {
                if (!c.IsHandleCreated || c.IsDisposed) continue;
                int dpi = GetDpiForWindow(c.Handle);
                if (dpi > 0) return dpi;
            }
            return owner.DeviceDpi;
        }

        // Only lengths scale. The containing toolkit owns alignment and hit testing.
        internal static int Slot(Control owner) { return (20 * Dpi(owner) + 48) / 96; }
        internal static int Diameter(Control owner) { return (12 * Dpi(owner) + 48) / 96; }

#if STYLER_ULTRA
        [System.Runtime.InteropServices.StructLayout(System.Runtime.InteropServices.LayoutKind.Sequential)]
        struct FrameBounds { internal int Left, Top, Right, Bottom; }

        [System.Runtime.InteropServices.DllImport("dwmapi.dll")]
        static extern int DwmGetWindowAttribute(IntPtr window, int attribute, out FrameBounds frame, int size);
        [System.Runtime.InteropServices.DllImport("user32.dll")]
        static extern bool LogicalToPhysicalPointForPerMonitorDPI(IntPtr window, ref Point point);

        // The dock or floating frame may have reserved part of the inset.
        // Measure the toolkit's physical left edge, including on mirrored forms.
        static int LeadingSpace(Control owner, Rectangle area, int gap)
        {
            var form = owner.TopLevelControl as Form;
            if (form == null || form.IsDisposed || form.WindowState == FormWindowState.Minimized ||
                !form.IsHandleCreated || !owner.IsHandleCreated || area.Width < 2 * gap) return 0;
            var left = owner.RectangleToScreen(area).Location;
            int inset = left.X - form.RectangleToScreen(form.ClientRectangle).Left;
            var end = new Point(left.X + 2 * gap, left.Y);
            FrameBounds frame;
            if (DwmGetWindowAttribute(form.Handle, 9, out frame, 16) >= 0 && frame.Right > frame.Left &&
                LogicalToPhysicalPointForPerMonitorDPI(form.Handle, ref left) &&
                LogicalToPhysicalPointForPerMonitorDPI(form.Handle, ref end) && end.X > left.X)
            {
                int measured = (int)Math.Round((left.X - frame.Left) * (2.0 * gap) / (end.X - left.X));
                if (measured >= -gap && measured <= gap + 1) inset = measured;
            }
            return Math.Max(0, Math.Min(inset, gap));
        }

        // Feed the existing grid a leading inset. Mirrored controls reverse
        // their local axis, so shrink the opposite end in layout space.
        internal static Rectangle CaptionArea(Control owner, Rectangle area)
        {
            int gap = Math.Min(area.Width, (8 * Dpi(owner) + 48) / 96);
            if (gap > 0) gap -= LeadingSpace(owner, area, gap);
            if (!owner.IsMirrored) area.X += gap;
            area.Width -= gap;
            return area;
        }

        internal static int Center(Control owner, Rectangle slot, int key)
        {
            if (slot.IsEmpty || !owner.IsHandleCreated || !owner.Visible) return 0;
            var bounds = owner.RectangleToScreen(slot);
            return key == 16 ? bounds.Left + bounds.Width / 2 : bounds.Top + bounds.Height / 2;
        }
#endif

        // Subscribe only while the light is hosted. Activation never changes
        // the original command's Enabled property.
        internal sealed class Activation
        {
#if STYLER_NULLABLE_ANNOTATIONS
            Form? form;
            Action? update;
            public void Bind(Control? control, Action? refresh)
#else
            Form form;
            Action update;
            public void Bind(Control control, Action refresh)
#endif
            {
                var next = control == null ? null : control.FindForm();
                if (next != null && next.MdiParent != null) next = next.MdiParent;
                update = refresh;
                if (form == next) return;
                if (form != null) { form.Activated -= Changed; form.Deactivate -= Changed; }
                form = next;
                if (form != null) { form.Activated += Changed; form.Deactivate += Changed; }
            }
#if STYLER_NULLABLE_ANNOTATIONS
            void Changed(object? sender, EventArgs e)
#else
            void Changed(object sender, EventArgs e)
#endif
            { if (update != null) update(); }
        }

#if STYLER_NULLABLE_ANNOTATIONS
        internal static bool Focused(Control? control)
#else
        internal static bool Focused(Control control)
#endif
        {
            var form = control == null ? null : control.FindForm();
            return form == null || (form.MdiParent ?? form) == Form.ActiveForm;
        }

        internal static void Draw(Graphics graphics, Rectangle bounds, Color color,
            bool hot = false, bool pressed = false, bool focused = true)
        {
            var state = graphics.Save();
            try
            {
                graphics.SmoothingMode = SmoothingMode.AntiAlias;
                graphics.PixelOffsetMode = PixelOffsetMode.Half;
                bool active = (hot || pressed) && color != Disabled;
                var tint = focused || color == Disabled ? color : Color.FromArgb(181, 181, 181);
                var fill = active && pressed
                    ? Color.FromArgb(tint.R * 197 / 255, tint.G * 197 / 255, tint.B * 197 / 255) : tint;
                using (var brush = new SolidBrush(fill)) graphics.FillEllipse(brush, bounds);
                if (!active) return;

                float x = bounds.Left + bounds.Width * .5f, y = bounds.Top + bounds.Height * .5f;
                float span = Math.Min(bounds.Width, bounds.Height) * .25f;
                using (var pen = new Pen(Color.FromArgb(76, 63, 49), span * .44f))
                {
                    if (color == Red)
                    {
                        graphics.DrawLine(pen, x - span, y - span, x + span, y + span);
                        graphics.DrawLine(pen, x - span, y + span, x + span, y - span);
                    }
                    else
                    {
                        graphics.DrawLine(pen, x - span, y, x + span, y);
                        if (color == Green) graphics.DrawLine(pen, x, y - span, x, y + span);
                    }
                }
            }
            finally { graphics.Restore(state); }
        }

        internal static Bitmap Face(Control owner, Color color, bool hot = false, bool pressed = false)
        {
            return Face(Diameter(owner), color, hot, pressed, Focused(owner));
        }

        internal static Bitmap Face(int diameter, Color color, bool hot = false, bool pressed = false, bool focused = true)
        {
            var image = new Bitmap(diameter, diameter);
            using (var graphics = Graphics.FromImage(image))
                Draw(graphics, new Rectangle(Point.Empty, image.Size), color, hot, pressed, focused);
            return image;
        }

        internal sealed class CloseButton : Button
        {
            readonly Activation activation = new Activation();
            protected override void OnHandleDestroyed(EventArgs e)
            {
                activation.Bind(null, null);
                base.OnHandleDestroyed(e);
            }
            protected override void OnParentChanged(EventArgs e)
            {
                base.OnParentChanged(e);
                if (IsHandleCreated && !Disposing && !IsDisposed) {
                    activation.Bind(this, ResetFace);
                    ResetFace();
                }
            }
            public CloseButton()
            {
                Name = "MacdowsTitleLight0";
                ForeColor = Red;
                BackgroundImageLayout = ImageLayout.Center;
                FlatStyle = FlatStyle.Flat;
                FlatAppearance.BorderSize = 0;
                FlatAppearance.MouseOverBackColor = Color.Transparent;
                FlatAppearance.MouseDownBackColor = Color.Transparent;
                AutoSizeMode = AutoSizeMode.GrowAndShrink;
                AutoSize = true;
                ResetFace();
            }

            public override Size GetPreferredSize(Size proposedSize)
            {
                int slot = Slot(this);
                return new Size(slot, slot);
            }

            bool over, held;

            void Feedback(bool inside, bool down)
            {
                if (Disposing || IsDisposed || (over == inside && held == down)) return;
                over = inside;
                held = down;
                ResetFace();
            }

            protected override void OnMouseEnter(EventArgs e)
            {
                base.OnMouseEnter(e);
                Feedback(true, held);
            }

            protected override void OnMouseLeave(EventArgs e)
            {
                base.OnMouseLeave(e);
                Feedback(false, held);
            }

            protected override void OnMouseDown(MouseEventArgs e)
            {
                base.OnMouseDown(e);
                if (e.Button == MouseButtons.Left) Feedback(ClientRectangle.Contains(e.Location), true);
            }

            protected override void OnMouseMove(MouseEventArgs e)
            {
                base.OnMouseMove(e);
                if (held) Feedback(ClientRectangle.Contains(e.Location), true);
            }

            protected override void OnMouseUp(MouseEventArgs e)
            {
                if (e.Button == MouseButtons.Left) Feedback(ClientRectangle.Contains(e.Location), false);
                base.OnMouseUp(e);
            }

            protected override void OnMouseCaptureChanged(EventArgs e)
            {
                base.OnMouseCaptureChanged(e);
                if (!Capture && held) Feedback(false, false);
            }

            void ResetFace()
            {
                var old = BackgroundImage;
                BackgroundImage = Face(this, Enabled ? Red : Disabled, over, over && held);
                if (old != null) old.Dispose();
            }

            protected override void OnEnabledChanged(EventArgs e)
            {
                if (!Enabled) over = held = false;
                base.OnEnabledChanged(e);
                if (!Disposing && !IsDisposed) ResetFace();
            }

            protected override void OnHandleCreated(EventArgs e)
            {
                base.OnHandleCreated(e);
                if (!Disposing && !IsDisposed) { activation.Bind(this, ResetFace); ResetFace(); }
            }

            protected override void OnDpiChangedAfterParent(EventArgs e)
            {
                base.OnDpiChangedAfterParent(e);
                if (!Disposing && !IsDisposed) ResetFace();
            }

            protected override void Dispose(bool disposing)
            {
                if (disposing && BackgroundImage != null)
                {
                    var old = BackgroundImage;
                    BackgroundImage = null;
                    old.Dispose();
                }
                base.Dispose(disposing);
            }
        }
    }
}
