#if STYLER_NULLABLE_ANNOTATIONS
// This source is shared with hosts using the .NET Framework C# 5 compiler.
#pragma warning disable 8601, 8602, 8603, 8618, 8622, 8625
#endif
using System;
using System.Drawing;
using System.Windows.Forms;

namespace Macdows.WinFormsInline
{
    // Host supplies the existing window-close action, never a guessed button
    // name. Install on the UI thread after InitializeComponent, before Show.
    public sealed partial class NotificationTitle : IDisposable
    {
        readonly Form window;
        readonly TableLayoutPanel table, outer;
        readonly UserControl content;
        readonly Button original;
        readonly Action close;
        readonly ColumnStyle slot = new ColumnStyle(SizeType.AutoSize);
        Button light;
        internal Action EditCompleted { get; set; }
        internal Action Detached { get; set; }
        bool leading, editing, disposed, executing;

        NotificationTitle(Form form, TableLayoutPanel row, Button button, Action command, UserControl parent, TableLayoutPanel container)
        {
            window = form;
            table = row;
            original = button;
            close = command;
            content = parent;
            outer = container;
        }

        public static NotificationTitle Attach(Form form, TableLayoutPanel row, Button button, Action command)
        {
            if (form == null || row == null || button == null || command == null ||
                form.IsDisposed || form.InvokeRequired || !button.Enabled ||
                (row.Visible && !button.Visible)) return null;
            var parent = row.Parent as UserControl;
            if (parent == null) return null;
            var container = parent.Parent as TableLayoutPanel;
            if (container == null) return null;
            var binding = new NotificationTitle(form, row, button, command, parent, container);
            if (!binding.Matches()) return null;
            binding.Refresh();
            binding.Watch(true);
            return binding;
        }

        bool Matches()
        {
            if (window.FormBorderStyle != FormBorderStyle.None || outer.Parent != window ||
                content.Parent != outer || table.Parent != content || original.Parent != table ||
                outer.ColumnCount != 1 || outer.RowCount != 2 || outer.GetRow(content) != 1 ||
                !(outer.GetControlFromPosition(0, 0) is PictureBox) ||
                table.ColumnCount != 6 || table.ColumnStyles.Count != 6 || table.RowCount != 4 ||
                table.GetColumn(original) != 5 || table.GetRow(original) != 0 ||
                !(table.GetControlFromPosition(4, 0) is Button) ||
                !(table.GetControlFromPosition(3, 0) is Label)) return false;
            var icon = table.GetControlFromPosition(0, 0);
            if (!(icon is PictureBox) || table.GetColumnSpan(icon) != 3 ||
                table.GetRowSpan(icon) != 2) return false;
            for (int i = 0; i < 6; i++)
                if (table.ColumnStyles[i].SizeType != (i == 3 ? SizeType.Percent : SizeType.AutoSize))
                    return false;
            foreach (Control c in table.Controls)
                if (table.GetRow(c) < 0 || table.GetColumn(c) < 0 ||
                    table.GetColumn(c) + table.GetColumnSpan(c) > 6) return false;
            return true;
        }

        void Watch(bool add)
        {
            foreach (Control c in new Control[] { outer, content, table, original })
            {
                if (add) c.ParentChanged += Removed;
                else c.ParentChanged -= Removed;
            }
            if (add)
            {
                window.Disposed += Removed;
                window.StyleChanged += Changed;
                table.RightToLeftChanged += Changed;
                table.BackColorChanged += SkinChanged;
                table.FontChanged += SkinChanged;
                table.SystemColorsChanged += SkinChanged;
                original.VisibleChanged += Suppress;
                original.EnabledChanged += Suppress;
            }
            else
            {
                window.Disposed -= Removed;
                window.StyleChanged -= Changed;
                table.RightToLeftChanged -= Changed;
                table.BackColorChanged -= SkinChanged;
                table.FontChanged -= SkinChanged;
                table.SystemColorsChanged -= SkinChanged;
                original.VisibleChanged -= Suppress;
                original.EnabledChanged -= Suppress;
            }
        }

        void Removed(object sender, EventArgs args)
        {
            Dispose();
            if (Detached != null) Detached();
        }
        void Changed(object sender, EventArgs args) { Refresh(); }
        void Suppress(object sender, EventArgs args)
        {
            if (light == null || editing || disposed) return;
            if (original.Visible) original.Hide();
            if (original.Enabled) original.Enabled = false;
        }

        // A release from the old skin must never activate the new command.
        void SkinChanged(object sender, EventArgs args)
        {
            if (editing || disposed || light == null) return;
            editing = true;
            table.SuspendLayout();
            try
            {
                var previous = light;
                previous.Click -= Invoke;
                previous.Dispose();
                AddLight();
            }
            finally
            {
                try { table.ResumeLayout(true); }
                finally { editing = false; if (EditCompleted != null) EditCompleted(); }
            }
        }

        void Invoke(object sender, EventArgs args)
        {
            if (disposed || editing || executing || sender != light || !light.Visible ||
                !light.Enabled || light.Parent != table || original.Parent != table ||
                window.FormBorderStyle != FormBorderStyle.None ||
                window.WindowState == FormWindowState.Minimized || table.FindForm() != window) return;
            executing = true;
            try { close(); }
            finally { executing = false; if (EditCompleted != null) EditCompleted(); }
        }

        void Install()
        {
            leading = table.RightToLeft != RightToLeft.Yes;
            table.ColumnCount = 7;
            table.ColumnStyles.Insert(leading ? 0 : 6, slot);
            if (leading)
                foreach (Control c in table.Controls) table.SetColumn(c, table.GetColumn(c) + 1);
            AddLight();
            original.Enabled = false;
            original.Hide();
        }

        void AddLight()
        {
            light = new FormsLight.CloseButton {
                AccessibleName = original.AccessibleName ?? "Close",
                Margin = original.Margin, TabIndex = original.TabIndex, TabStop = original.TabStop,
                Anchor = AnchorStyles.None
            };
            light.Click += Invoke;
            table.Controls.Add(light, leading ? 0 : 6, 0);
        }

        void Restore(bool returnButton)
        {
            var old = light;
            light = null;
            old.Click -= Invoke;
            old.Dispose();
            if (table.ColumnStyles.Contains(slot))
            {
                if (leading)
                    foreach (Control c in table.Controls)
                        if (table.GetColumn(c) > 0) table.SetColumn(c, table.GetColumn(c) - 1);
                table.ColumnStyles.Remove(slot);
                table.ColumnCount--;
            }
            if (returnButton && !original.IsDisposed && !original.Disposing)
            {
                original.Enabled = true;
                original.Show();
            }
        }

        public void Refresh()
        {
            if (disposed || editing || table.IsDisposed) return;
            bool plain = window.FormBorderStyle == FormBorderStyle.None;
            if (light != null && plain && leading == (table.RightToLeft != RightToLeft.Yes)) return;
            editing = true;
            table.SuspendLayout();
            try
            {
                bool swapping = light != null;
                if (swapping) Restore(!plain);
                if (Matches() && (swapping || (original.Enabled && (!table.Visible || original.Visible))))
                    Install();
                else if (swapping && plain) { original.Enabled = true; original.Show(); }
            }
            finally
            {
                try { table.ResumeLayout(true); }
                finally { editing = false; if (EditCompleted != null) EditCompleted(); }
            }
        }

        public void Dispose()
        {
            if (disposed) return;
            disposed = true;
            Watch(false);
            if (light == null || table.IsDisposed || table.Disposing) return;
            table.SuspendLayout();
            try { Restore(true); }
            finally { table.ResumeLayout(true); }
        }
    }
}
