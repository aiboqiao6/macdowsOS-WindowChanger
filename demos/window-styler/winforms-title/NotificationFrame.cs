using System;
using System.Reflection;
using System.Windows.Forms;

namespace Macdows.WinFormsInline;

public sealed partial class NotificationTitle
{
    // Controller path. Require the entire notification template plus an explicit
    // close role. A generic last button, dialog result or business action is not
    // sufficient. Route Click on the original object without re-enabling it.
    internal sealed class Frame : FormsTitle
    {
        static readonly Action<Button, EventArgs> Click = (Action<Button, EventArgs>)
            Delegate.CreateDelegate(typeof(Action<Button, EventArgs>),
                typeof(Button).GetMethod("OnClick", BindingFlags.NonPublic | BindingFlags.Instance)!);

        readonly Form form;
        readonly Action endEdit;
        NotificationTitle? binding;
        Control? waiting;
        bool enabled = true, suspended, disposed, changing;
        FormWindowState state;

        static NotificationTitle? Read(Form form)
        {
            if (form.FormBorderStyle != FormBorderStyle.None || form.Controls.Count != 1 ||
                form.Controls[0] is not TableLayoutPanel { Dock: DockStyle.Fill } outer ||
                outer.Controls.Count != 2 || outer.ColumnCount != 1 || outer.RowCount != 2 ||
                outer.GetControlFromPosition(0, 1) is not UserControl { Dock: DockStyle.Fill } panel ||
                panel.Controls.Count != 1 || panel.Controls[0] is not TableLayoutPanel table ||
                table.Controls.Count != 11 || table.ColumnCount != 6 || table.RowCount != 4 ||
                table.GetControlFromPosition(5, 0) is not Button button ||
                button.GetType() != typeof(Button) || button.DialogResult != DialogResult.None ||
                button.DataBindings.Count != 0 || !button.Enabled || (table.Visible && !button.Visible) ||
                (button.Name != "buttonClose" && button.Name != "PART_CloseButton" &&
                 button.Name != "closeButton"))
                return null;
            if (table.GetControlFromPosition(0, 3) is not Button ||
                table.GetControlFromPosition(2, 3) is not Button) return null;
            for (int i = 0; i < 3; ++i)
                if (table.GetControlFromPosition(i, 2) is not Label) return null;
            foreach (int row in new[] { 1, 3 })
                if (table.GetControlFromPosition(3, row) is not Control link ||
                    table.GetColumnSpan(link) != 3 || link is ButtonBase) return null;
            var candidate = new NotificationTitle(form, table, button, () => Click(button, EventArgs.Empty), panel, outer);
            return candidate.Matches() ? candidate : null;
        }

        internal static bool Supports(Form form) => Read(form) != null;

        internal Frame(Form form, Action endEdit)
        {
            this.form = form;
            this.endEdit = endEdit;
            Bind();
        }

        void Bind()
        {
            if (disposed || form.IsDisposed || form.Disposing || changing) return;
            changing = true;
            try
            {
                WaitOn(null);
                binding = Read(form);
                if (binding == null)
                {
                    // Listen only on the incomplete branch during a page rebuild.
                    Control parent = form;
                    if (form.Controls.Count == 1 && form.Controls[0] is TableLayoutPanel outer)
                    {
                        parent = outer;
                        foreach (Control child in outer.Controls)
                            if (child is UserControl pane)
                                parent = pane.Controls.Count == 1 && pane.Controls[0] is TableLayoutPanel t ? t : pane;
                    }
                    WaitOn(parent);
                    return;
                }
                binding.EditCompleted = () => { Update(); if (!Editing) endEdit(); };
                binding.Detached = Bind;
                binding.Refresh();
                binding.Watch(true);
                Update();
            }
            finally { changing = false; endEdit(); }
        }

        void WaitOn(Control? parent)
        {
            if (waiting != null)
            {
                waiting.ControlAdded -= Added;
                waiting.Layout -= Assigned;
                waiting.ParentChanged -= Moved;
            }
            waiting = parent;
            if (parent == null) return;
            parent.ControlAdded += Added;
            // TableLayoutControlCollection.Add raises ControlAdded before assigning
            // the cell. Retry only while a replacement table is incomplete.
            if (parent is TableLayoutPanel) parent.Layout += Assigned;
            parent.ParentChanged += Moved;
        }

        void Moved(object? sender, EventArgs e) => Bind();
        void Assigned(object? sender, LayoutEventArgs e)
        {
            if (sender == waiting && waiting is TableLayoutPanel panel &&
                panel.Controls.Count == (panel.ColumnCount == 1 ? 2 : 11)) Bind();
        }
        void Added(object? sender, ControlEventArgs e) => Bind();

        internal override bool Attached => binding is { disposed: false, light: not null };
        internal override bool Editing => changing || binding is { editing: true } or { executing: true };
        internal override ToolStrip? Bar => null;
        internal override Control? PaintSurface => binding?.table;
        void Update()
        {
            if (binding?.light is Button b) b.Enabled = enabled && !suspended && state != FormWindowState.Minimized;
        }
        internal override void CancelPress()
        {
            if (binding?.light is { IsHandleCreated: true, Capture: true } button) button.Capture = false;
        }
        internal override void WindowEnabled(bool value) { enabled = value; Update(); }
        internal override void WindowSized(FormWindowState value) { state = value; Update(); }
        internal override void SuspendInput() { suspended = true; Update(); }
        internal override bool CanResume() => suspended && !disposed && !Editing && Attached &&
            binding!.table.FindForm() == form && binding.original.Parent == binding.table;
        internal override bool ResumeInput()
        {
            if (!CanResume()) return false;
            suspended = false;
            Update();
            return true;
        }
        internal override int Metric(int key, int index = 0) => binding?.light is { Visible: true } b
            ? key switch { 9 => b.Width, 10 => b.Height, 12 => binding.original.Visible ? 1 : 0,
                           15 => binding.original.Enabled ? 1 : 0, _ => 0 } : 0;
        public override void Dispose()
        {
            disposed = true;
            WaitOn(null);
            binding?.Dispose();
        }
    }
}

