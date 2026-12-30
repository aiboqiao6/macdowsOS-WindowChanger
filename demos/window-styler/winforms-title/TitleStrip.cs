using System;
using System.Drawing;
using System.Reflection;
using System.Runtime.CompilerServices;
using System.Windows.Forms;

namespace Macdows.WinFormsInline;

internal abstract class FormsTitle : IDisposable
{
    internal abstract bool Attached { get; }
    internal abstract bool Editing { get; }
    internal abstract ToolStrip? Bar { get; }
    internal virtual Control? PaintSurface => Bar;
    // These transitions can complete while the strip still holds the mouse.
    internal static bool InterruptsPress(Message m) =>
        m.Msg is 0x15 or 0x7e or 0x2e0 or 0x31a or 0x31e or 0x320 || // palette, display, DPI, theme, DWM
        (m.Msg == 0x1a && m.WParam.ToInt64() is 0x2a or 0x43) || // nonclient metrics or high contrast
        m.Msg is 0x1f or 0x211 or 0x231 || // cancel mode, menu loop, move/size loop
        (m.Msg == 0x06 && (m.WParam.ToInt64() & 0xffff) == 0) ||
        (m.Msg is 0x1c or 0x18 && m.WParam == IntPtr.Zero);
    internal abstract void CancelPress();
    internal abstract void WindowEnabled(bool enabled);
    internal abstract void WindowSized(FormWindowState state);
    internal abstract void SuspendInput();
    internal abstract bool CanResume();
    internal abstract bool ResumeInput();
    internal abstract int Metric(int key, int index = 0);
    public abstract void Dispose();
}

// Only an existing, full-width title strip qualifies. A normal
// toolbar, menu without window commands, or native caption stays untouched.
internal sealed class TitleStrip : FormsTitle
{
    static readonly (string Name, string Label, Color Color)[] Roles = {
        ("PART_CloseButton", "Close window", FormsLight.Red),
        ("PART_MinimizeButton", "Minimize window", FormsLight.Yellow),
        ("PART_MaximizeRestoreButton", "Maximize or restore window", FormsLight.Green)
    };

    // Host the three lights together. Otherwise an ordinary ToolStripButton
    // would send ItemClicked for the replacement before the original, causing
    // two notifications and a different sender for application handlers.
    internal sealed class LightItem : ToolStripButton
    {
        readonly bool leading;
        public LightItem(bool leading)
        {
            this.leading = leading;
            AutoSize = true;
            DisplayStyle = ToolStripItemDisplayStyle.Image;
            ImageScaling = ToolStripItemImageScaling.None;
            ImageAlign = ContentAlignment.MiddleCenter;
            Margin = Padding.Empty;
            Overflow = ToolStripItemOverflow.Never;
        }

        int FaceSize(ToolStrip owner) => owner is LightStrip strip ?
            strip.FaceDiameter : FormsLight.Diameter(owner);

        public override Size GetPreferredSize(Size constrainingSize)
        {
            if (Owner == null) return base.GetPreferredSize(constrainingSize);
            return new Size(FormsLight.Slot(Owner) + Padding.Horizontal, FaceSize(Owner));
        }

        internal void RefreshImage()
        {
            if (Owner == null || IsDisposed) return;
            // Keep the whole leading slot clickable, even inside its inset.
            int left = leading ? (8 * FormsLight.Dpi(Owner) + 48) / 96 : 0;
            if (leading && Owner is LightStrip strip) left = strip.FrameInset(left);
            if (Padding.Left != left) Padding = new Padding(left, 0, 0, 0);
            int diameter = FaceSize(Owner);
            if (Image?.Width == diameter) return;
            var old = Image;
            Image = FormsLight.Face(diameter, ForeColor);
            old?.Dispose();
        }

        protected override void OnOwnerChanged(EventArgs e)
        {
            base.OnOwnerChanged(e);
            RefreshImage();
        }

        protected override void Dispose(bool disposing)
        {
            if (disposing)
            {
                var old = Image;
                Image = null;
                old?.Dispose();
            }
            base.Dispose(disposing);
        }
    }

    // ToolStrip owns each slot and supplies the image size and vertical position.
    // Leave icons, labels and any application-added buttons to its renderer.
    sealed class LightRenderer : ToolStripSystemRenderer
    {
        protected override void OnRenderButtonBackground(ToolStripItemRenderEventArgs e)
        {
            if (e.Item is not LightItem) base.OnRenderButtonBackground(e);
        }

        protected override void OnRenderItemImage(ToolStripItemImageRenderEventArgs e)
        {
            if (e.Item is not LightItem item) { base.OnRenderItemImage(e); return; }
            var color = item.Enabled ? item.ForeColor : FormsLight.Disabled;
            var face = e.ImageRectangle;
            // ToolStrip can center an image over the entire padded button.
            // Keep it within the content portion without shrinking its hit area.
            face.X = item.Padding.Left + (item.Width - item.Padding.Horizontal - face.Width) / 2;
            var strip = item.Owner as LightStrip;
            bool hot = strip != null && strip.HotItem == item &&
                (strip.PressedRole < 0 || strip.Items.IndexOf(item) == strip.PressedRole);
            FormsLight.Draw(e.Graphics, face, color, hot, hot && strip!.PressedRole >= 0, FormsLight.Focused(strip));
        }

        protected override void OnRenderToolStripBorder(ToolStripRenderEventArgs e) { }
    }

    internal class LightStrip : ToolStrip
    {
        readonly FormsLight.Activation activation = new();
        protected override void OnHandleDestroyed(EventArgs e)
        {
            activation.Bind(null!, null!);
            base.OnHandleDestroyed(e);
        }
        protected override void OnParentChanged(EventArgs e)
        {
            base.OnParentChanged(e);
            if (IsHandleCreated) activation.Bind(this, Invalidate);
        }
        internal LightStrip() { Renderer = new LightRenderer(); }
        internal virtual int FrameInset(int gap) => gap;
        // Preserve command slots and shrink only the face to the actual
        // content band. Tiny bands share their free space between edges.
        internal int ContentHeight { get; set; }
        internal int FaceDiameter
        {
            get
            {
                var usual = FormsLight.Diameter(this);
                if (ContentHeight <= 0) return usual;
                int padding = Math.Min(2, ContentHeight / 4);
                return Math.Min(usual, ContentHeight - 2 * padding);
            }
        }

        internal int Center(ToolStripButton[] buttons, int index, bool horizontal)
        {
            if (index < 0 || index >= buttons.Length || !IsHandleCreated || !Visible) return 0;
            var lamp = buttons[index];
            if (lamp == null || lamp.Owner != this || !lamp.Available || !lamp.Visible) return 0;
            var b = lamp.Bounds;
            var center = PointToScreen(new Point(b.Left + (b.Width + lamp.Padding.Left) / 2, b.Top + b.Height / 2));
            return horizontal ? center.X : center.Y;
        }

        protected override void OnHandleCreated(EventArgs e)
        {
            base.OnHandleCreated(e);
            activation.Bind(this, Invalidate);
            RefreshFaces();
        }

        protected override void OnDpiChangedAfterParent(EventArgs e)
        {
            base.OnDpiChangedAfterParent(e);
            RefreshFaces();
        }

        internal void RefreshFaces()
        {
            foreach (ToolStripItem item in Items)
                if (item is LightItem light) light.RefreshImage();
        }

        // ToolStrip.Selected can stick to the old item outside the strip.
        // Keep the current pointer target separate from keyboard selection.
        internal LightItem? HotItem { get; private set; }

        void UpdateHot(LightItem? next)
        {
            if (HotItem == next) return;
            var old = HotItem;
            HotItem = next;
            if (old != null && !old.IsDisposed && old.Owner == this) old.Invalidate();
            next?.Invalidate();
        }

        protected override void OnMouseMove(MouseEventArgs e)
        {
            UpdateHot(GetItemAt(e.Location) as LightItem);
            base.OnMouseMove(e);
        }

        protected override void OnMouseDown(MouseEventArgs e)
        {
            UpdateHot(GetItemAt(e.Location) as LightItem);
            base.OnMouseDown(e);
        }

        protected override void OnMouseLeave(EventArgs e)
        {
            UpdateHot(null);
            base.OnMouseLeave(e);
        }

        protected override void OnItemRemoved(ToolStripItemEventArgs e)
        {
            if (HotItem == e.Item) HotItem = null;
            base.OnItemRemoved(e);
        }

        int pressedRole = -1;
        public int PressedRole
        {
            get => pressedRole;
            set
            {
                if (pressedRole == value) return;
                pressedRole = value;
                HotItem?.Invalidate();
            }
        }
        public bool Releasing { get; private set; }

        Action? pendingRepair;
        bool repairing;
        internal bool RepairPending => pendingRepair != null;

        // A theme can clear the inner strip without replacing its host.
        // Never insert items from inside the collection's removal loop.
        internal void WatchLights(Form owner, ToolStripButton[] buttons, Action cancel, Action populate)
        {
            void Repair()
            {
                if (!RepairPending || repairing || Disposing || IsDisposed || owner.Disposing || owner.IsDisposed) return;
                repairing = true;
                SuspendLayout();
                try
                {
                    foreach (var button in buttons) button.Dispose();
                    populate();
                }
                finally
                {
                    repairing = false;
                    pendingRepair = null;
                    ResumeLayout(true);
                }
            }
            ItemRemoved += (_, e) => {
                if (RepairPending || Disposing || IsDisposed || owner.Disposing || owner.IsDisposed ||
                    e.Item is not ToolStripButton item || Array.IndexOf(buttons, item) < 0) return;
                pendingRepair = Repair;
                cancel();
                if (owner.IsHandleCreated && !owner.Disposing) owner.BeginInvoke(pendingRepair);
            };
        }

        protected override void WndProc(ref Message m)
        {
            if (m.Msg == 0x1f || (m.Msg == 0x215 && !Releasing))
            {
                PressedRole = -1;
                UpdateHot(null);
            }
            if (m.Msg is 0xf or 0x317 or 0x318) pendingRepair?.Invoke();
            base.WndProc(ref m);
        }

        protected override void OnMouseUp(MouseEventArgs e)
        {
            // ToolStrip dispatches Click within MouseUp. A new binding must
            // receive its own press. Keyboard and automation remain independent.
            Releasing = true;
            try { base.OnMouseUp(e); }
            finally { Releasing = false; PressedRole = -1; }
        }
    }

    readonly LightStrip group = new() {
        Dock = DockStyle.None, AutoSize = true, CanOverflow = false, TabStop = false,
        GripStyle = ToolStripGripStyle.Hidden, LayoutStyle = ToolStripLayoutStyle.HorizontalStackWithOverflow,
        Margin = Padding.Empty, Padding = Padding.Empty, RightToLeft = RightToLeft.No
    };
    readonly ToolStripControlHost host;
    readonly Form form;
    readonly ToolStripButton[] lights = new ToolStripButton[3];
    readonly ToolStripButton?[] candidates = new ToolStripButton?[3];
    readonly ToolStripButton?[] originals = new ToolStripButton?[3];
    ToolStrip? strip;
    bool editing, disposed, scheduled, layoutPending;
    // Keep the application's leading inset between the lights and the
    // original items. The ToolStrip layout engine handles both directions.
    Padding? skinPadding;
    static Padding Flush(Padding value) => new(0, value.Top, value.Right, value.Bottom);

    bool EdgeChanged(ToolStrip bar) => skinPadding is Padding saved
        ? bar.Padding != Flush(saved) || host.Margin != new Padding(0, 0, saved.Left, 0)
        : bar.Padding.Left != 0 || host.Margin != Padding.Empty;

    void MoveInset(ToolStrip bar)
    {
        var current = bar.Padding;
        if (skinPadding is not Padding saved || current != Flush(saved))
            skinPadding = current.Left == 0 ? null : current;
        host.Margin = new Padding(0, 0, skinPadding?.Left ?? 0, 0);
        if (current.Left != 0) bar.Padding = Flush(current);
    }

    void RestoreInset()
    {
        var saved = skinPadding;
        skinPadding = null;
        if (saved is Padding value && strip != null && !strip.IsDisposed && !strip.Disposing &&
            strip.Padding == Flush(value)) strip.Padding = value;
        if (!host.IsDisposed) host.Margin = Padding.Empty;
    }

    internal override bool Attached => originals[0] != null;
    internal override bool Editing => editing;
    internal override ToolStrip? Bar => strip;
    bool suspended;
    // ItemClicked may synchronously change a command or the title and then
    // change it back. Remember transitions, not just the final object identity.
    readonly uint[] versions = new uint[Roles.Length];

    void InvalidateRole(int role)
    {
        ++versions[role];
        if (group.PressedRole == role) group.PressedRole = -1;
    }

    void InvalidateTitle()
    {
        for (int i = 0; i < versions.Length; ++i) InvalidateRole(i);
    }

    void TitleStateChanged(object? sender, EventArgs e) => InvalidateTitle();

    bool windowEnabled = true;
    FormWindowState windowState;

    internal override void CancelPress()
    {
        InvalidateTitle();
        if (group.IsHandleCreated && group.Capture) group.Capture = false;
    }

    internal override void WindowEnabled(bool enabled)
    {
        if (windowEnabled == enabled) return;
        windowEnabled = enabled;
        InvalidateTitle();
    }

    internal override void WindowSized(FormWindowState state)
    {
        if (windowState == state) return;
        windowState = state;
        InvalidateTitle();
    }

    internal override void SuspendInput()
    {
        suspended = true;
        InvalidateTitle();
    }

    internal override bool CanResume()
    {
        if (!suspended || disposed || editing || !Attached || strip == null ||
            FindStrip(form) != strip || host.Owner != strip || host.IsDisposed ||
            !Read(form, strip, candidates, documents)) return false;
        for (int i = 0; i < originals.Length; ++i)
            if (candidates[i] != originals[i]) return false;
        return true;
    }

    internal override bool ResumeInput()
    {
        if (!CanResume()) return false;
        Refresh();
        if (!CanResume()) return false;
        suspended = false;
        return true;
    }

    static ToolStrip? FindStrip(Form form)
    {
        if (!form.TopLevel || form.FormBorderStyle != FormBorderStyle.None || form.IsMdiChild)
            return null;
        ToolStrip? found = null;
        foreach (Control control in form.Controls)
        {
            if (control is not ToolStrip bar || bar is StatusStrip or ToolStripDropDown ||
                bar.Name != "PART_TitleBar")
                continue;
            // An MDI child's system menu and control box belong to the
            // document. Only the parent window's named buttons qualify.
            if (bar is MenuStrip && form.MainMenuStrip != bar) return null;
            if (found != null) return null;
            found = bar;
        }
        if (found == null) return null;
        // WinForms docks siblings in reverse z-order. A preceding top or
        // side band would place this strip below or beside the window edge.
        for (int i = form.Controls.Count - 1; i >= 0 && form.Controls[i] != found; i--)
            if (form.Controls[i].Dock is DockStyle.Top or DockStyle.Left or DockStyle.Right)
                return null;
        return found;
    }

    // After a merge, Owner points at the parent even for document buttons.
    // Read existing undo records once, then track transfers by source events.
    // Never unmerge a live menu to discover the original owner.
    sealed class DocumentItems
    {
        readonly ConditionalWeakTable<ToolStripItem, object> items = new();
        public void Remember(ToolStripItem item) => items.GetOrCreateValue(item);
        public bool Contains(ToolStripItem item) => items.TryGetValue(item, out _);
        public bool Known { get; }

        static object? Property(object value, string name) =>
            value.GetType().GetProperty(name, Events | BindingFlags.Public)?.GetValue(value);

        public DocumentItems(MenuStrip target)
        {
            if (Property(target, "MergeHistoryStack") is not System.Collections.IEnumerable history) return;
            foreach (object entry in history)
            {
                if (Property(entry, "MergeHistoryItemsStack") is not System.Collections.IEnumerable changes) return;
                foreach (object change in changes)
                {
                    if (Property(change, "MergeAction") is not MergeAction undo) return;
                    if (undo != MergeAction.Remove) continue;
                    if (Property(change, "TargetItem") is not ToolStripItem item) return;
                    if (item is ToolStripButton && item.Owner == target) Remember(item);
                }
            }
            Known = true;
        }
    }
    DocumentItems? documents;

    static bool Read(Form form, ToolStrip bar, ToolStripButton?[] slots, DocumentItems? merged)
    {
        // Never clear the form's own padding or resize a constrained title:
        // either would affect controls outside the original caption layout.
        if (form.Padding.Left != 0 || form.Padding.Right != 0 || form.Padding.Top != 0 ||
            (bar.MaximumSize.Width > 0 && bar.MaximumSize.Width < form.ClientSize.Width) ||
            bar.MinimumSize.Width > form.ClientSize.Width)
            return false;
        if (merged?.Known == false || bar.IsDisposed || bar.Disposing || bar.Dock != DockStyle.Top ||
            bar.GripStyle != ToolStripGripStyle.Hidden || bar.Orientation != Orientation.Horizontal ||
            bar.Padding.Left < 0 || bar.DataBindings[nameof(Control.Padding)] != null ||
            bar.LayoutStyle != ToolStripLayoutStyle.HorizontalStackWithOverflow)
            return false;
        Array.Clear(slots, 0, slots.Length);
        foreach (ToolStripItem item in bar.Items)
        {
            if (item is ToolStripButton && merged?.Contains(item) == true) continue;
            for (int i = 0; i < Roles.Length; i++)
            {
                if (item.Name != Roles[i].Name) continue;
                if (slots[i] != null || item is not ToolStripButton button || button.IsDisposed ||
                    button.CheckOnClick || button.GetType() != typeof(ToolStripButton)
#if !NETFRAMEWORK
                    || button.DataBindings.Count != 0
#endif
                    )
                    return false;
                slots[i] = button;
            }
        }
        // Do not mistake an incomplete rebuild for a close-only dialog.
        // A missing action is safe only if the form also omits that capability.
        return slots[0] != null && (slots[1] != null || !form.MinimizeBox) &&
            (slots[2] != null || !form.MaximizeBox);
    }

    static bool CanRun(ToolStripButton item)
    {
#if !NETFRAMEWORK
        if (item.Command != null) return item.Command.CanExecute(item.CommandParameter);
#endif
        return true;
    }
    static bool Ready(ToolStripButton? item) => item == null ||
        (item.Available && (item.Enabled || !CanRun(item)));

    // Use the framework's protected event hooks, with the actual strip and
    // original item as senders. Neither needs to be shown or re-enabled.
    const BindingFlags Events = BindingFlags.Instance | BindingFlags.NonPublic;
    internal static readonly Action<ToolStrip, ToolStripItemClickedEventArgs> NotifyStrip =
        (Action<ToolStrip, ToolStripItemClickedEventArgs>)Delegate.CreateDelegate(
            typeof(Action<ToolStrip, ToolStripItemClickedEventArgs>), typeof(ToolStrip).GetMethod("OnItemClicked", Events)!);
    static readonly Action<ToolStripButton, EventArgs> NotifyButton =
        (Action<ToolStripButton, EventArgs>)Delegate.CreateDelegate(
            typeof(Action<ToolStripButton, EventArgs>), typeof(ToolStripButton).GetMethod("OnClick", Events)!);

    bool Current(int role, ToolStripButton item)
    {
        // Name changes have no dedicated notification. Validate the same strip
        // and exact role at input, including during a suspended host layout.
        var bar = strip;
        return windowEnabled && windowState != FormWindowState.Minimized &&
            !suspended && !form.RecreatingHandle && !editing && !layoutPending && !disposed && !form.IsDisposed && !form.Disposing &&
            bar != null && !bar.IsDisposed && !bar.Disposing && bar.Enabled && (!form.Visible || bar.Visible) &&
            originals[role] == item && !item.IsDisposed && item.Owner == bar &&
            !item.Available && !item.Enabled && host.Owner == bar && host.Available &&
            bar.Items.Count != 0 && bar.Items[0] == host && !EdgeChanged(bar) &&
            host.Alignment == (bar.RightToLeft == RightToLeft.Yes ? ToolStripItemAlignment.Right : ToolStripItemAlignment.Left) &&
            !group.RepairPending && lights[role].Owner == group && lights[role].Available && lights[role].Enabled &&
            FindStrip(form) == bar && Read(form, bar, candidates, documents) && candidates[role] == item;
    }

    void Activate(int role)
    {
        if (group.Releasing && group.PressedRole != role) return;
        var started = versions[role];
        var item = originals[role];
        if (item == null || !Current(role, item)) return;
#if !NETFRAMEWORK
        var command = item.Command;
        var parameter = item.CommandParameter;
        bool CanDispatch() => CanRun(item) && versions[role] == started && Current(role, item) && item.Command == command &&
            ReferenceEquals(item.CommandParameter, parameter);
        if (!CanDispatch()) return;
#endif
        NotifyStrip(strip!, new ToolStripItemClickedEventArgs(item));
        // ItemClicked can rebuild the strip or change the command synchronously.
        if (versions[role] != started || !Current(role, item)) return;
#if !NETFRAMEWORK
        if (!CanDispatch()) return;
#endif
        NotifyButton(item, EventArgs.Empty);
    }

#if !NETFRAMEWORK
    // The original OnClick raises both Click and the bound ICommand. Only
    // mirror CanExecute on the lights to avoid firing the command twice.
    readonly System.Windows.Input.ICommand?[] commands = new System.Windows.Input.ICommand?[3];
    readonly object?[] parameters = new object?[3];

    void ObserveCommand(int index, ToolStripButton? item)
    {
        if (commands[index] != item?.Command || !ReferenceEquals(parameters[index], item?.CommandParameter))
            InvalidateRole(index);
        if (commands[index] != item?.Command)
        {
            if (commands[index] is { } old) old.CanExecuteChanged -= CommandChanged;
            commands[index] = item?.Command;
            if (commands[index] is { } next) next.CanExecuteChanged += CommandChanged;
        }
        parameters[index] = item?.CommandParameter;
        if (item != null) SyncEnabled(index, item);
    }

    void SyncEnabled(int index, ToolStripButton item)
    {
        var enabled = CanRun(item);
        if (!enabled && lights[index].Enabled) InvalidateRole(index);
        lights[index].Enabled = enabled;
    }

    void CommandChanged(object? sender, EventArgs e)
    {
        if (disposed || editing) return;
        for (int i = 0; i < originals.Length; ++i)
            if (originals[i] is { } item && !item.IsDisposed)
                SyncEnabled(i, item);
    }
#endif

    internal static bool Supports(Form form)
    {
        var bar = FindStrip(form);
        var slots = new ToolStripButton?[3];
        return bar != null && Read(form, bar, slots,
            form.IsMdiContainer && bar is MenuStrip menu ? new DocumentItems(menu) : null) &&
            Array.TrueForAll(slots, Ready);
    }

    readonly Action? editCompleted;

    void PopulateLights()
    {
        for (int i = 0; i < lights.Length; i++)
        {
            var role = Roles[i];
            var light = new LightItem(i == 0) {
                Name = "MacdowsTitleLight" + i, AccessibleName = role.Label, ToolTipText = role.Label,
                ForeColor = role.Color
            };
            lights[i] = light;
            int roleIndex = i;
            light.MouseDown += (_, e) => {
                if (lights[roleIndex] == light)
                    group.PressedRole = e.Button == MouseButtons.Left &&
                        originals[roleIndex] is { } item && Current(roleIndex, item) ? roleIndex : -1;
            };
            light.Click += (_, _) => { if (lights[roleIndex] == light) Activate(roleIndex); };
            light.Available = originals[i] != null;
#if !NETFRAMEWORK
            if (originals[i] is { } original) SyncEnabled(i, original);
#endif
            group.Items.Insert(i, light);
        }
    }

    internal TitleStrip(Form form, Action? editCompleted = null)
    {
        this.form = form;
        this.editCompleted = editCompleted;
        PopulateLights();
        group.WatchLights(form, lights, CancelPress, PopulateLights);
        host = new ToolStripControlHost(group) {
            Name = "MacdowsTitleLights", AutoSize = true, Margin = Padding.Empty,
            Padding = Padding.Empty, Overflow = ToolStripItemOverflow.Never
        };
        form.ControlAdded += Changed;
        form.ControlRemoved += Changed;
        form.StyleChanged += Changed;
        form.ControlAdded += ContainerAdded;
        form.ControlRemoved += ContainerRemoved;
        foreach (Control control in form.Controls)
            if (control is MdiClient client) ObserveClient(client, true);
        form.RightToLeftLayoutChanged += Changed;
        form.Layout += Changed;
        try { Refresh(); }
        catch { Dispose(); throw; }
    }

    void ContainerAdded(object? sender, ControlEventArgs e)
    {
        if (e.Control is MdiClient client) ObserveClient(client, true);
        if (e.Control is Form child && sender is MdiClient) ObserveDocument(child, true);
        if (e.Control is MenuStrip menu && sender is Form document && document != form)
            menu.ItemRemoved += DocumentItemLeaving;
    }

    void ContainerRemoved(object? sender, ControlEventArgs e)
    {
        if (e.Control is MdiClient client) ObserveClient(client, false);
        if (e.Control is Form child && sender is MdiClient) ObserveDocument(child, false);
        if (e.Control is MenuStrip menu && sender is Form document && document != form)
            menu.ItemRemoved -= DocumentItemLeaving;
    }

    void ObserveClient(MdiClient client, bool watch)
    {
        if (watch) { client.ControlAdded += ContainerAdded; client.ControlRemoved += ContainerRemoved; }
        else { client.ControlAdded -= ContainerAdded; client.ControlRemoved -= ContainerRemoved; }
        foreach (Control control in client.Controls)
            if (control is Form document) ObserveDocument(document, watch);
    }

    void ObserveDocument(Form document, bool watch)
    {
        if (watch) { document.ControlAdded += ContainerAdded; document.ControlRemoved += ContainerRemoved; }
        else { document.ControlAdded -= ContainerAdded; document.ControlRemoved -= ContainerRemoved; }
        foreach (Control control in document.Controls)
        {
            if (control is not MenuStrip menu) continue;
            if (watch) menu.ItemRemoved += DocumentItemLeaving;
            else menu.ItemRemoved -= DocumentItemLeaving;
        }
    }

    // WinForms removes the source item before inserting it at MergeIndex.
    // Keep the original menu indices available during that layout transaction.
    // Only move our host, never a document's command or its MergeIndex.
    void DocumentItemLeaving(object? sender, ToolStripItemEventArgs e)
    {
        if (e.Item is ToolStripButton button) documents?.Remember(button);
        if (disposed || editing || strip is not MenuStrip menu || !Attached ||
            e.Item is not { MergeAction: MergeAction.Insert, MergeIndex: > 0 } ||
            sender is not MenuStrip source || source.IsDisposed || source.Disposing ||
            !source.AllowMerge || !menu.AllowMerge || source.FindForm()?.MdiParent != form ||
            host.Owner != menu || menu.Items[0] != host) return;
        editing = true;
        try
        {
            menu.SuspendLayout();
            try
            {
                InvalidateTitle();
                menu.Items.Remove(host);
                if (!disposed && !menu.IsDisposed && host.Owner == null) menu.Items.Add(host);
            }
            finally { menu.ResumeLayout(false); }
            // A source-only removal may not trigger the target's LayoutCompleted.
            if (!disposed) ScheduleRefresh();
        }
        catch { Dispose(); }
        finally { editing = false; editCompleted?.Invoke(); }
    }

    void ScheduleRefresh()
    {
        if (scheduled || !form.IsHandleCreated || form.IsDisposed || form.Disposing) return;
        scheduled = true;
        form.BeginInvoke(new Action(() => { scheduled = false; Changed(form, EventArgs.Empty); }));
    }

    void Observe(ToolStrip? next)
    {
        if (strip == next) return;
        if (strip != null)
        {
            strip.ItemAdded -= Changed;
            strip.ItemRemoved -= Changed;
            strip.LayoutCompleted -= LayoutCompleted;
            strip.VisibleChanged -= TitleStateChanged;
            strip.EnabledChanged -= TitleStateChanged;
            strip.DockChanged -= Changed;
            strip.PaddingChanged -= Changed;
            strip.RightToLeftChanged -= Changed;
            strip.LayoutStyleChanged -= Changed;
            Restore();
        }
        documents = null;
        strip = next;
        if (strip == null) return;
        strip.ItemAdded += Changed;
        strip.ItemRemoved += Changed;
        strip.LayoutCompleted += LayoutCompleted;
        strip.VisibleChanged += TitleStateChanged;
        strip.EnabledChanged += TitleStateChanged;
        strip.DockChanged += Changed;
        strip.PaddingChanged += Changed;
        strip.RightToLeftChanged += Changed;
        strip.LayoutStyleChanged += Changed;
    }

    void LayoutCompleted(object? sender, EventArgs e)
    {
        if (sender != strip) return;
        layoutPending = false;
        if (editing || disposed || form.IsDisposed || form.Disposing) return;
        try { Refresh(duringLayout: true); }
        catch { Dispose(); }
    }

    void Changed(object? sender, EventArgs e)
    {
        if (editing || disposed || form.IsDisposed || form.Disposing) return;
        // ItemRemoved can be raised in the middle of Items.Clear(). Never
        // reinsert a light into a collection that the app is still emptying.
        if (e is ToolStripItemEventArgs item && item.Item == host && host.Owner == null)
        {
            InvalidateTitle();
            ScheduleRefresh();
            return;
        }
        // A maximized document contributes three right-aligned commands
        // before its left system menu. They do not compete for the left edge.
        if (form.IsMdiContainer && strip is MenuStrip && Attached &&
            e is ToolStripItemEventArgs { Item: ToolStripMenuItem { Alignment: ToolStripItemAlignment.Right } })
            return;
        try
        {
            Refresh();
            // ToolStrip can finish its layout before raising ItemAdded.
            // ResumeLayout inside that layout cannot arrange a new host.
            // Finish the pending pass here, before the first paint.
            if (layoutPending && strip != null) strip.PerformLayout();
        }
        catch { Dispose(); }
    }

    void Refresh(bool duringLayout = false)
    {
        editing = true;
        try
        {
            Observe(FindStrip(form));
            if (strip == null) return;
            if (form.IsMdiContainer && strip is MenuStrip menu) documents ??= new DocumentItems(menu);
            else documents = null;
            if (!Read(form, strip, candidates, documents))
            {
                if (Attached) Restore();
                return;
            }
            var alignment = strip.RightToLeft == RightToLeft.Yes
                ? ToolStripItemAlignment.Right : ToolStripItemAlignment.Left;
            bool replace = false, update = false;
            bool move = strip.Items[0] != host || host.Alignment != alignment || !host.Available || EdgeChanged(strip);
            for (int i = 0; i < lights.Length; i++)
            {
                var original = candidates[i];
                replace |= originals[i] != original;
                if (original == null) continue;
                update |= original.Available || original.Enabled;
#if !NETFRAMEWORK
                update |= commands[i] != original.Command ||
                          !ReferenceEquals(parameters[i], original.CommandParameter);
#endif
            }
            if (!replace && !move && !update) return;
            if (move) InvalidateTitle();
            strip.SuspendLayout();
            try
            {
                if (replace)
                {
                    // SuspendLayout does not suppress AvailableChanged, EnabledChanged
                    // or ItemRemoved. Leave retained commands and the host in place.
                    for (int i = 0; i < candidates.Length; ++i)
                        if (Array.IndexOf(originals, candidates[i]) < 0 && !Ready(candidates[i]))
                        {
                            Restore();
                            return;
                        }
                    for (int i = 0; i < lights.Length; ++i)
                        lights[i].Available = candidates[i] != null;
                }
                host.Alignment = alignment;
                host.Available = true;
                if (strip.Items[0] != host)
                {
                    if (host.Owner == strip) strip.Items.Remove(host);
                    strip.Items.Insert(0, host);
                }
                MoveInset(strip);
                // Complete insertion before suppressing any original.
                if (strip.Items[0] != host || host.IsDisposed || EdgeChanged(strip) || group.Items.Count != lights.Length ||
                    !Array.TrueForAll(candidates, b => b == null || b.Owner == strip))
                    throw new InvalidOperationException("Title changed during insertion.");
                // Transfer a retained button without exposing it between roles.
                if (replace)
                    for (int i = 0; i < originals.Length; ++i)
                        if (originals[i] != candidates[i])
                            RestoreRole(i, keepHidden: Array.IndexOf(candidates, originals[i]) >= 0);
                for (int i = 0; i < lights.Length; i++)
                {
                    var button = candidates[i];
                    if (button == null) continue;
                    if (originals[i] != button)
                    {
                        originals[i] = button;
                        button.AvailableChanged += Changed;
                        button.EnabledChanged += Changed;
#if !NETFRAMEWORK
                        button.CommandChanged += Changed;
                        button.CommandParameterChanged += Changed;
#endif
                    }
#if !NETFRAMEWORK
                    ObserveCommand(i, button);
#endif
                    if (button.Available || button.Enabled) InvalidateRole(i);
                    button.Available = false;
                    button.Enabled = false;
                }
            }
            finally { strip.ResumeLayout(true); }
            if (duringLayout && Attached)
            {
                layoutPending = true;
                // Some layout-only changes have no follow-up item event.
                ScheduleRefresh();
            }
        }
        finally { editing = false; editCompleted?.Invoke(); }
    }

    void Restore()
    {
        layoutPending = false;
        if (!host.IsDisposed && host.Owner == strip) strip?.Items.Remove(host);
        RestoreInset();
        for (int i = 0; i < originals.Length; ++i) RestoreRole(i);
    }

    void RestoreRole(int i, bool keepHidden = false)
    {
        var button = originals[i];
        if (button == null) return;
        InvalidateRole(i);
        originals[i] = null;
#if !NETFRAMEWORK
        ObserveCommand(i, null);
#endif
        button.AvailableChanged -= Changed;
        button.EnabledChanged -= Changed;
#if !NETFRAMEWORK
        button.CommandChanged -= Changed;
        button.CommandParameterChanged -= Changed;
#endif
        if (keepHidden || button.IsDisposed) return;
        button.Enabled = CanRun(button);
        button.Available = true;
    }

    internal override int Metric(int key, int index = 0)
    {
        if (!Attached || strip == null || !strip.Visible) return 0;
        return key switch {
            16 or 17 => group.Center(lights, index, key == 16),
            9 => lights[0].Width + (lights[1].Available ? lights[1].Width : 0) +
                (lights[2].Available ? lights[2].Width : 0),
            10 => lights[0].Height,
            12 => Array.FindAll(originals, b => b?.Available == true).Length,
            15 => Array.FindAll(originals, b => b?.Enabled == true).Length,
            _ => 0
        };
    }

    public override void Dispose()
    {
        if (disposed) return;
        disposed = true;
        form.ControlAdded -= Changed;
        form.ControlRemoved -= Changed;
        form.StyleChanged -= Changed;
        form.ControlAdded -= ContainerAdded;
        form.ControlRemoved -= ContainerRemoved;
        foreach (Control control in form.Controls)
            if (control is MdiClient client) ObserveClient(client, false);
        form.RightToLeftLayoutChanged -= Changed;
        form.Layout -= Changed;
        Observe(null);
        host.Dispose();
    }
}
