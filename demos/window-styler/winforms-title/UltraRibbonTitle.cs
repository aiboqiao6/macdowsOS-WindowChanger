#if STYLER_ULTRA
#nullable disable
#endif
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using Infragistics.Win;
using Infragistics.Win.Layout;
using Infragistics.Win.UltraWinToolbars;

namespace Macdows.WinFormsInline
{
    // The Ribbon owns the caption, system menu and command dispatch. A Standard
    // frame delegates to the existing Ribbon row on the same UI thread.
    public sealed class UltraRibbonTitle : IRibbonLease
    {
        readonly UltraToolbarsManager manager;
        readonly Form form;
        UltraFloatingTitle filter;
        Row row;
        bool disposed, awaitingArea, integrated, restoreGlass;

        [DllImport("oleacc.dll")]
        static extern IntPtr LresultFromObject(ref Guid iid, IntPtr request,
            [MarshalAs(UnmanagedType.Interface)] Accessibility.IAccessible accessible);

        bool IRibbonLease.Integrated { get { return integrated; } }
        int IToolbarTitle.Metric(int key, int index) { return row == null ? 0 : row.Metric(key, index); }

        IntPtr IRibbonLease.TitleObject(IntPtr request)
        {
            if (!integrated || !Active || form.HelpButton) return IntPtr.Zero;
            var iid = typeof(Accessibility.IAccessible).GUID;
            return LresultFromObject(ref iid, request, row.Access);
        }

        static bool CanIntegrate(Form owner, UltraToolbarsManager manager)
        {
            return manager.FormDisplayStyle == FormDisplayStyle.Standard &&
                manager.Style == ToolbarStyle.Office2010 && manager.Ribbon.Visible &&
                manager.Ribbon.FileMenuStyle == FileMenuStyle.None && owner.TopLevel &&
                !owner.IsMdiChild && !owner.IsMdiContainer && owner.ControlBox &&
                owner.FormBorderStyle == FormBorderStyle.Sizable && owner.IsHandleCreated;
        }

        internal static UltraToolbarsManager Find(Form owner)
        {
            foreach (Control control in owner.Controls) {
                var area = control as UltraToolbarsDockArea;
                if (area == null || area.IsDisposed || area.Disposing || area.DockedPosition != DockedPosition.Top ||
                    (!area.IsHandleCreated && owner.Visible) || area.ClientSize.IsEmpty) continue;
                var candidate = area.ToolbarsManager;
                if (candidate != null && candidate.DockWithinContainer == owner &&
                    (Eligible(candidate) || CanIntegrate(owner, candidate)))
                    return candidate;
            }
            return null;
        }

        static bool Eligible(UltraToolbarsManager manager)
        {
            return manager.Ribbon.Visible &&
                (manager.FormDisplayStyle == FormDisplayStyle.RoundedFixed ||
                 (manager.FormDisplayStyle == FormDisplayStyle.RoundedSizable ||
                  manager.FormDisplayStyle == FormDisplayStyle.StandardWithRibbon) && !manager.IsGlassSupported) &&
                (manager.Style == ToolbarStyle.Office2010 || manager.Style == ToolbarStyle.ScenicRibbon) &&
                manager.Ribbon.FileMenuStyle != FileMenuStyle.ApplicationMenu;
        }

        internal static IRibbonLease Attach(Form form)
        {
            var manager = Find(form);
            if (manager == null) return null;
            bool integrate = CanIntegrate(form, manager);
            bool glass = integrate && manager.IsGlassSupported;
            UltraRibbonTitle title = null;
            try {
                // Bind before the transition. A visible dock can build and draw
                // the caption synchronously inside the display style setter.
                title = new UltraRibbonTitle(manager);
                if (integrate) {
                    // Switching with glass enabled can recreate the host HWND.
                    if (glass) manager.IsGlassSupported = false;
                    manager.FormDisplayStyle = FormDisplayStyle.StandardWithRibbon;
                    title.VerifyArea();
                }
                if (!title.awaitingArea && !title.Active) return null;
                title.integrated = integrate;
                title.restoreGlass = glass;
                var result = title;
                title = null;
                integrate = false;
                return result;
            } finally {
                if (title != null) title.Dispose();
                if (integrate) RestoreFrame(form, manager, glass);
            }
        }

        [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr hwnd, out Rectangle area);
        [DllImport("user32.dll")] static extern bool SetWindowPos(IntPtr hwnd, IntPtr after,
            int x, int y, int width, int height, uint flags);

        static void RestoreFrame(Form owner, UltraToolbarsManager manager, bool glass)
        {
            if (owner.Disposing || owner.IsDisposed || !owner.IsHandleCreated ||
                manager.DockWithinContainer != owner || manager.IsGlassSupported) return;
            if (manager.FormDisplayStyle == FormDisplayStyle.StandardWithRibbon)
                manager.FormDisplayStyle = FormDisplayStyle.Standard;
            if (glass && manager.FormDisplayStyle == FormDisplayStyle.Standard)
                manager.IsGlassSupported = true;
            // The manager can restore the native client without notifying
            // WinForms of its final size, especially on maximized windows.
            if (manager.FormDisplayStyle != FormDisplayStyle.Standard || owner.Disposing ||
                owner.IsDisposed || !owner.IsHandleCreated) return;
            Rectangle client;
            const uint frameOnly = 0x20 | 0x10 | 0x04 | 0x02 | 0x01; // FRAMECHANGED, no activate/z-order/move/size
            if (GetClientRect(owner.Handle, out client) && client.Size != owner.ClientSize)
                SetWindowPos(owner.Handle, IntPtr.Zero, 0, 0, 0, 0, frameOnly);
        }

        public UltraRibbonTitle(UltraToolbarsManager manager)
        {
            this.manager = manager ?? throw new ArgumentNullException(nameof(manager));
            form = manager.DockWithinContainer as Form;
            if (form == null || form.IsDisposed || form.InvokeRequired || !form.TopLevel || form.IsMdiChild)
                throw new ArgumentException("Expected a top-level Ribbon form on its UI thread.");
            filter = UltraFloatingTitle.BindRibbon(manager, this);
            try {
                form.EnabledChanged += Cancel;
                form.VisibleChanged += Cancel;
                form.Deactivate += Cancel;
                form.StyleChanged += Cancel;
                form.Resize += Cancel;
                form.Disposed += End;
                VerifyArea();
            } catch { Dispose(); throw; }
        }

        void VerifyArea()
        {
            if (!form.IsHandleCreated || !Eligible(manager)) return;
            foreach (Control control in form.Controls) {
                var area = control as UltraToolbarsDockArea;
                if (area == null || area.ToolbarsManager != manager || area.DockedPosition != DockedPosition.Top)
                    continue;
                // A hidden Form can own the configured Ribbon before its dock HWND
                // exists. Let the creation filter receive the first real row without
                // forcing a child handle or rebuilding a partially initialized form.
                if (!area.IsHandleCreated) {
                    awaitingArea = !form.Visible;
                    return;
                }
                var root = ((IUltraControlElement)area).MainUIElement;
                root.VerifyChildElements();
                var caption = root.GetDescendant(typeof(RibbonCaptionAreaUIElement)) as RibbonCaptionAreaUIElement;
                if (caption != null && !Active) {
                    caption.DirtyChildElements();
                    caption.VerifyChildElements();
                    area.Invalidate();
                }
                break;
            }
        }

        public bool Active { get { return row != null && row.Current(); } }
        bool Owns(RibbonCaptionAreaUIElement caption)
        {
            if (disposed || manager.CreationFilter != filter || form.IsDisposed || form.Disposing ||
                caption.Disposed || !Eligible(manager)) return false;
            var area = caption.Control as UltraToolbarsDockArea;
            return area != null && !area.IsDisposed && area.Parent == form && area.ToolbarsManager == manager &&
                area.DockedPosition == DockedPosition.Top && manager.DockWithinContainer == form;
        }

        internal void Before(UIElement parent)
        {
            var old = row;
            if (old == null || parent != old.Caption && parent != old.Caption.Parent) return;
            Release();
            if (parent != old.Caption && !old.Caption.Disposed) old.Caption.DirtyChildElements();
        }
        internal void After(RibbonCaptionAreaUIElement caption)
        {
            if (!Owns(caption)) {
                if (row != null && !Owns(row.Caption)) Release();
                return;
            }
            awaitingArea = false;
            // Installing a creation filter can invalidate the whole Ribbon area.
            // Its replacement has a different parent and no Before callback for
            // the old caption. Never let that detached object own the new row.
            if (row != null) {
                if (row.Caption == caption) return;
                Release();
            }
            var next = new Row(this, caption);
            row = next;
            bool applied = false;
            try { applied = next.Apply(); }
            finally { if (!applied && row == next) Release(); }
        }
        void Cancel(object sender, EventArgs e) { if (row != null) row.Cancel(); }
        void End(object sender, EventArgs e) { Dispose(); }
        void Release()
        {
            var old = row;
            row = null;
            if (old != null) old.Restore();
        }
        public void Dispose()
        {
            if (disposed) return;
            disposed = true;
            form.EnabledChanged -= Cancel;
            form.VisibleChanged -= Cancel;
            form.Deactivate -= Cancel;
            form.StyleChanged -= Cancel;
            form.Resize -= Cancel;
            form.Disposed -= End;
            var area = row == null || row.Caption.Disposed ? null : row.Caption.Control;
            Release();
            filter.UnbindRibbon(this);
            if (integrated) RestoreFrame(form, manager, restoreGlass);
            if (area != null && !area.IsDisposed) area.Invalidate();
        }

        sealed class Cell : ILayoutItem
        {
            internal readonly UIElement Element;
            internal readonly Rectangle Original;
            internal Rectangle Assigned;
            public Size MinimumSize { get; private set; }
            public Size PreferredSize { get { return MinimumSize; } }
            public bool IsVisible { get { return true; } }
            internal Cell(UIElement element, Size size)
            {
                Element = element;
                Original = element.Rect;
                MinimumSize = size;
            }
        }

        sealed class Key
        {
            internal RibbonCaptionButtonUIElement Source;
            internal bool Enabled, Retired;
            internal int Index, Slot;
            internal string Name;
            internal Func<bool> Command;
            // FireClickEvent only notifies ElementClick. The protected override
            // owns popup dismissal and dispatch to the current form.
            internal static readonly System.Reflection.MethodInfo Click = typeof(RibbonCaptionButtonUIElement)
                .GetMethod("ButtonClick", System.Reflection.BindingFlags.Instance |
                    System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.DeclaredOnly,
                    null, Type.EmptyTypes, null);
            internal Lamp Light;
        }

        sealed class Row : ILayoutContainer
        {
            internal readonly RibbonCaptionAreaUIElement Caption;
            internal readonly UltraRibbonTitle Owner;
            readonly List<Cell> cells = new List<Cell>();
            readonly List<Key> keys = new List<Key>();
            RibbonAccess access;
            internal RibbonAccess Access { get { return access ?? (access = new RibbonAccess(this)); } }
            internal int Count { get { return keys.Count; } }
            internal Lamp Button(int index)
            {
                if (index < 0 || index >= keys.Count) return null;
                return Caption.ChildElements[index] as Lamp;
            }
            bool live, ended;
            int assigned;
            internal Row(UltraRibbonTitle owner, RibbonCaptionAreaUIElement caption)
            {
                Owner = owner;
                Caption = caption;
            }
            Rectangle Bounds { get { return FormsLight.CaptionArea(Caption.Control, Caption.RectInsideBorders); } }
            Rectangle ILayoutContainer.GetBounds(object context) { return Bounds; }
            void ILayoutContainer.PositionItem(ILayoutItem item, Rectangle bounds, object context)
            {
                ((Cell)item).Assigned = bounds;
                ++assigned;
            }
            internal bool Apply()
            {
                var children = Caption.ChildElements;
                var ordered = new Key[3];
                UIElement title = null, system = null, help = null;
                var quick = new List<UIElement>();
                for (int i = 0; i < children.Count; i++) {
                    var item = children[i];
                    if (item.Disposed || item.Rect.Width <= 0 || item.Rect.Height <= 0) return false;
                    if (item is RibbonCaptionUIElement && title == null) title = item;
                    else if (item is PopupToolUIElement && system == null) system = item;
                    else if (item is ImageUIElement || item is QatTopAreaUIElement ||
                             item is QatQuickCustomizeToolUIElement) quick.Add(item);
                    else if (item is RibbonCaptionButtonUIElement button) {
                        var id = button.GetContext(typeof(Enum)) as Enum;
                        if (id == null || button.IsMouseDown) return false;
                        var name = id.ToString();
                        if (name == "ContextHelp" && help == null) { help = button; continue; }
                        int slot = name == "Close" ? 0 : name == "Minimize" ? 1 :
                            name == "Maximize" || name == "Restore" ? 2 : -1;
                        if (slot < 0 || ordered[slot] != null) return false;
                        var key = new Key { Source = button, Index = i, Slot = slot, Enabled = button.Enabled, Name = button.AccessibilityInstance?.Name ?? name };
                        if (Key.Click == null || !Key.Click.IsFamily || Key.Click.ReturnType != typeof(bool)) return false;
                        key.Command = (Func<bool>)Delegate.CreateDelegate(typeof(Func<bool>), button, Key.Click, false);
                        if (key.Command == null) return false;
                        keys.Add(key);
                        ordered[slot] = key;
                    } else return false;
                }
                if (ordered[0] == null || title == null) return false;
                for (int slot = 0; slot < ordered.Length; ++slot) {
                    var key = ordered[slot];
                    if (key == null) continue;
                    key.Light = new Lamp(this, key, slot);
                    int height = Math.Max(FormsLight.Diameter(Caption.Control), key.Source.Rect.Height);
                    cells.Add(new Cell(key.Light, new Size(FormsLight.Slot(Caption.Control), height)));
                }
                if (system != null) cells.Add(new Cell(system, system.Rect.Size));
                foreach (var item in quick) cells.Add(new Cell(item, item.Rect.Size));
                cells.Add(new Cell(title, Size.Empty));
                if (help != null) cells.Add(new Cell(help, help.Rect.Size));
                if (Caption.Control.IsMirrored) cells.Reverse();
                var layout = new GridBagLayoutManager { ExpandToFitWidth = true, ExpandToFitHeight = true };
                foreach (var cell in cells) {
                    bool stretch = cell.Element == title;
                    var spec = new GridBagConstraint(layout.LayoutItems.Count, 0, 1, 1) {
                        WeightX = stretch ? 1 : 0, WeightY = 1, Anchor = AnchorType.Center,
                        Fill = stretch ? FillType.Both : FillType.None
                    };
                    layout.LayoutItems.Add(cell, spec);
                }
                var available = Bounds.Size;
                var minimum = layout.CalculateMinimumSize(this, null);
                if (available.Width <= minimum.Width || available.Height < minimum.Height) return false;
                layout.LayoutContainer(this, null);
                if (assigned != cells.Count || !Owner.Owns(Caption)) return false;
                foreach (var cell in cells) cell.Element.Rect = cell.Assigned;
                int index = 0;
                foreach (var key in ordered) {
                    if (key == null) continue;
                    children.Insert(index++, key.Light);
                    if (key.Light.Control != Caption.Control || !children.Contains(key.Light) ||
                        !children.Contains(key.Source) || key.Source.Enabled != key.Enabled) return false;
                }
                foreach (var key in keys) {
                    key.Retired = true;
                    key.Source.Enabled = false;
                    if (key.Source.Enabled) return false;
                    children.Remove(key.Source);
                }
                live = true;
                return Current();
            }
            internal bool Current()
            {
                if (!live || Owner.row != this || !Owner.Owns(Caption)) return false;
                foreach (var key in keys)
                    if (key.Light.Disposed || key.Source.Disposed || key.Source.Enabled ||
                        !Caption.ChildElements.Contains(key.Light) || Caption.ChildElements.Contains(key.Source)) return false;
                return true;
            }
            internal int Metric(int metric, int index)
            {
                if (!live || !Owner.Owns(Caption) || !Caption.Control.Visible) return 0;
                if ((metric == 9 || metric == 10 || metric == 16 || metric == 17) && (!Current() || Caption.ChildElementsDirty)) return 0;
                int value = 0;
                foreach (var key in keys) {
                    switch (metric) {
                        case 16:
                        case 17:
                            if (key.Slot == index) return FormsLight.Center(Caption.Control, key.Light.Rect, metric);
                            break;
                        case 9: value += key.Light.Rect.Width; break;
                        case 10: value = Math.Max(value, key.Light.Rect.Height); break;
                        case 12: if (Caption.ChildElements.Contains(key.Source)) ++value; break;
                        case 15: if (!key.Source.Disposed && key.Source.Enabled) ++value; break;
                    }
                }
                return value;
            }
            internal bool Ready(Key key)
            {
                return Current() && key.Enabled && key.Light.Enabled && Owner.form.Enabled &&
                    Owner.form.Visible && Owner.form.IsHandleCreated && Caption.Control.Visible &&
                    !Caption.ChildElementsDirty && Caption.Parent != null && !Caption.Parent.ChildElementsDirty;
            }
            internal void Run(Key key)
            {
                if (Ready(key)) key.Command();
            }
            internal void Cancel()
            {
                foreach (var key in keys) if (key.Light != null) key.Light.Cancel();
            }
            internal void Restore()
            {
                if (ended) return;
                live = false;
                ended = true;
                Cancel();
                if (!Caption.Disposed && !Owner.form.IsDisposed && !Owner.form.Disposing) {
                    var children = Caption.ChildElements;
                    foreach (var key in keys)
                        if (key.Light != null && children.Contains(key.Light)) children.Remove(key.Light);
                    foreach (var cell in cells)
                        if (!cell.Element.Disposed && children.Contains(cell.Element)) cell.Element.Rect = cell.Original;
                    foreach (var key in keys) {
                        if (!key.Retired || key.Source.Disposed || key.Source.Parent != Caption) continue;
                        key.Source.Enabled = key.Enabled;
                        if (!children.Contains(key.Source)) children.Insert(Math.Min(key.Index, children.Count), key.Source);
                    }
                }
                foreach (var key in keys) if (key.Light != null) key.Light.Dispose();
            }
        }

        // MSAA clients may cache a title across a style change or after detach.
        // Keep only this generation weakly, and resolve all live state on its UI thread.
        [ComVisible(true), ClassInterface(ClassInterfaceType.None)]
        class RibbonAccess : AccessibleObject
        {
            readonly WeakReference<Row> source;
            protected const AccessibleStates Gone = AccessibleStates.Invisible | AccessibleStates.Unavailable;
            internal RibbonAccess(Row row) { source = new WeakReference<Row>(row); }
            protected T Read<T>(Func<Row, T> query, T unavailable)
            {
                Row row;
                if (!source.TryGetTarget(out row)) return unavailable;
                var window = row.Owner.form;
                if (window.IsDisposed || !window.IsHandleCreated) return unavailable;
                if (!window.InvokeRequired) return row.Current() ? query(row) : unavailable;
                try {
                    return (T)window.Invoke(new Func<T>(() => row.Current() ? query(row) : unavailable));
                } catch (InvalidOperationException) { return unavailable; }
            }
            public override AccessibleRole Role { get { return AccessibleRole.TitleBar; } }
            public override string Name { get { return Read(r => r.Owner.form.Text, null); } set { } }
            public override AccessibleStates State { get { return Read(r => r.Owner.form.Enabled ?
                AccessibleStates.None : AccessibleStates.Unavailable, Gone); } }
            public override Rectangle Bounds { get { return Read(r =>
                r.Caption.Control.RectangleToScreen(r.Caption.Rect), Rectangle.Empty); } }
            public override int GetChildCount() { return Read(r => r.Count, 0); }
            public override AccessibleObject GetChild(int index)
            {
                return Read(r => r.Button(index)?.AccessibilityInstance, null);
            }
            public override AccessibleObject HitTest(int x, int y)
            {
                return Read<AccessibleObject>(r => {
                    var caption = r.Caption;
                    var point = caption.Control.PointToClient(new Point(x, y));
                    if (!caption.Rect.Contains(point)) return null;
                    var lamp = caption.ElementFromPoint(point) as Lamp;
                    return lamp == null ? this : lamp.AccessibilityInstance;
                }, null);
            }
        }

        sealed class Lamp : ButtonUIElement
        {
            readonly Row row;
            readonly Key key;
            readonly Color color;
            bool cancelled;
            AccessibleObject accessible;
            internal Lamp(Row row, Key key, int slot) : base(row.Caption)
            {
                this.row = row;
                this.key = key;
                color = slot == 0 ? FormsLight.Red : slot == 1 ?
                    FormsLight.Yellow : FormsLight.Green;
                Enabled = key.Enabled;
                ElementClick += delegate { if (!cancelled) row.Run(key); };
            }
            public override int GetNonClientHitTestCode(Point pt) { return key.Source.GetNonClientHitTestCode(pt); }
            internal void Cancel() { cancelled = true; }
            protected override bool OnMouseDown(MouseEventArgs args, bool twice, ref UIElement capture)
            {
                cancelled = !row.Current() || !Enabled;
                return !cancelled && base.OnMouseDown(args, twice, ref capture);
            }
            protected override void OnCaptureAborted() { Cancel(); base.OnCaptureAborted(); }
            protected override bool DrawTheme(ref UIElementDrawParams p) { return false; }
            protected override void DrawBorders(ref UIElementDrawParams p) { }
            protected override void DrawBackColor(ref UIElementDrawParams p) { }
            protected override void DrawForeground(ref UIElementDrawParams p)
            {
                UltraLight.Draw(ref p, Control, Rect, color, Enabled, IsMouseOver, IsMouseDownAndOver);
            }
            public override bool IsAccessibleElement { get { return true; } }
            public override AccessibleObject AccessibilityInstance
            {
                get { return accessible ?? (accessible = new Accessible(this)); }
            }
            [ComVisible(true), ClassInterface(ClassInterfaceType.None)]
            sealed class Accessible : RibbonAccess
            {
                readonly WeakReference<Lamp> source;
                readonly string name;
                internal Accessible(Lamp light) : base(light.row)
                {
                    source = new WeakReference<Lamp>(light);
                    name = light.key.Name;
                }
                public override AccessibleRole Role { get { return AccessibleRole.PushButton; } }
                public override string Name { get { return name; } set { } }
                public override string DefaultAction { get { return name; } }
                public override AccessibleObject Parent { get { return Read(r => r.Access, null); } }
                public override int GetChildCount() { return 0; }
                public override AccessibleObject GetChild(int index) { return null; }
                public override AccessibleObject HitTest(int x, int y) { return Bounds.Contains(x, y) ? this : null; }
                public override Rectangle Bounds { get { return Read(r => source.TryGetTarget(out var light) ?
                    light.Control.RectangleToScreen(light.Rect) : Rectangle.Empty, Rectangle.Empty); } }
                public override AccessibleStates State { get { return Read(r => source.TryGetTarget(out var light) &&
                    r.Ready(light.key) ? AccessibleStates.None : AccessibleStates.Unavailable, Gone); } }
                public override void DoDefaultAction()
                {
                    Read(r => {
                        if (source.TryGetTarget(out var light)) r.Run(light.key);
                        return true;
                    }, false);
                }
            }
        }
    }
}
