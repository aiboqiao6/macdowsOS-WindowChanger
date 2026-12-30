#if STYLER_ULTRA
#nullable disable
#endif
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Windows.Forms;
using Infragistics.Win;
using Infragistics.Win.Layout;
using Infragistics.Win.UltraWinToolbars;

namespace Macdows.WinFormsInline
{
    internal static class UltraLight
    {
        internal static void Draw(ref UIElementDrawParams p, Control owner, Rectangle slot,
            Color color, bool enabled, bool hot, bool pressed)
        {
            int diameter = FormsLight.Diameter(owner);
            var face = new Rectangle(Point.Empty, new Size(diameter, diameter));
            DrawUtility.AdjustHAlign(HAlign.Center, ref face, slot);
            DrawUtility.AdjustVAlign(VAlign.Middle, ref face, slot);
            FormsLight.Draw(p.Graphics, face, enabled ? color : FormsLight.Disabled, hot, pressed, FormsLight.Focused(owner));
        }
    }

    // Install once per manager on its UI thread, before showing floating tools.
    // The floating lease affects only floating captions. UltraRibbonTitle can
    // independently share this manager's single creation filter.
    public sealed class UltraFloatingTitle : IUIElementCreationFilter, IDisposable
    {
        readonly UltraToolbarsManager manager;
        readonly IUIElementCreationFilter prior;
        readonly Dictionary<FloatingToolbarWindowBase, Row> rows =
            new Dictionary<FloatingToolbarWindowBase, Row>();
        readonly HashSet<FloatingToolbarWindowBase> targets;
        readonly Dictionary<UltraToolbar, WindowLease> waiting = new Dictionary<UltraToolbar, WindowLease>();
        bool disposed;
        Observer observer;
        readonly System.Runtime.CompilerServices.ConditionalWeakTable<Form, object> released =
            new System.Runtime.CompilerServices.ConditionalWeakTable<Form, object>();

        // Register only against a manager already attached to this form's
        // own dock area. Several dock areas normally share one manager.
        internal static IDisposable Watch(Form root, Func<Form, bool> accept,
                                          Action<Form, IFloatingLease> created, Action ended)
        {
            foreach (Control control in root.Controls) {
                var area = control as UltraToolbarsDockArea;
                var manager = area == null ? null : area.ToolbarsManager;
                if (manager == null || manager.DockWithinContainer != root) continue;
                var filter = manager.CreationFilter as UltraFloatingTitle ?? new UltraFloatingTitle(manager, true);
                if (filter.disposed || filter.targets == null || filter.observer != null) return null;
                return filter.observer = new Observer(filter, accept, created, ended);
            }
            return null;
        }

        sealed class Observer : IDisposable
        {
            readonly UltraFloatingTitle filter;
            internal readonly Func<Form, bool> accept;
            internal readonly Action<Form, IFloatingLease> created;
            internal readonly Action ended;
            internal Observer(UltraFloatingTitle filter, Func<Form, bool> accept,
                              Action<Form, IFloatingLease> created, Action ended)
            {
                this.filter = filter;
                this.accept = accept;
                this.created = created;
                this.ended = ended;
            }
            public void Dispose()
            {
                if (filter.observer != this) return;
                filter.observer = null;
                filter.ReleaseIfIdle();
            }
        }

        // A manager has only one creation filter. Keep both lifetimes independent.
        UltraRibbonTitle ribbon;
        internal static UltraFloatingTitle BindRibbon(UltraToolbarsManager manager, UltraRibbonTitle title)
        {
            var shared = manager.CreationFilter as UltraFloatingTitle ?? new UltraFloatingTitle(manager, true);
            if (shared.disposed || shared.ribbon != null) throw new InvalidOperationException("Ribbon already attached");
            shared.ribbon = title;
            return shared;
        }
        internal void UnbindRibbon(UltraRibbonTitle title)
        {
            if (ribbon != title) return;
            ribbon = null;
            ReleaseIfIdle();
        }

        void ReleaseIfIdle()
        {
            if (targets != null && ribbon == null && observer == null && targets.Count == 0 && waiting.Count == 0) Dispose();
        }

        // In controller mode one manager can own both selected and unselected
        // windows. Share one filter, authorize each actual form separately.
        sealed class WindowLease : IFloatingLease
        {
            UltraFloatingTitle filter;
            FloatingToolbarWindowBase window;
            readonly UltraToolbar toolbar;
            internal Action<Form> resume;
            internal Action cancel;
            internal WindowLease(UltraFloatingTitle filter, FloatingToolbarWindowBase window)
            {
                this.filter = filter;
                this.window = window;
                toolbar = window.Toolbar;
            }
            public int Metric(int key, int index)
            {
                Row row;
                if (filter == null || window == null || window.IsDisposed || !window.Visible ||
                    !filter.rows.TryGetValue(window, out row) || row.Caption.Disposed) return 0;
                if (key == 12) return row.Caption.ChildElements.Contains(row.Source) ? 1 : 0;
                if (key == 15) return !row.Source.Disposed && row.Source.Enabled ? 1 : 0;
                if (!row.Current() || row.Caption.ChildElementsDirty) return 0;
                if (index == 0 && (key == 16 || key == 17))
                    return FormsLight.Center(window, row.Lamp.Rect, key);
                return key == 9 ? row.Lamp.Rect.Width : key == 10 ? row.Lamp.Rect.Height : 0;
            }
            public bool AwaitReopen(Action<Form> next, Action end)
            {
                if (filter == null || filter.disposed || filter.manager.CreationFilter != filter ||
                    filter.observer != null || filter.waiting.ContainsKey(toolbar)) return false;
                filter.targets.Remove(window);
                filter.Release(window);
                window = null;
                resume = next;
                cancel = end;
                filter.waiting.Add(toolbar, this);
                return true;
            }
            internal void Reopen(FloatingToolbarWindowBase next)
            {
                filter.waiting.Remove(toolbar);
                window = next;
                filter.targets.Add(window);
                var notify = resume;
                resume = null;
                cancel = null;
                notify(next);
            }
            public void Dispose() { ReleaseLease(true); }
            // The first layout may still have zero width. Only a released
            // live lease should suppress the manager's next creation callback.
            internal void ReleaseLease(bool wasAttached)
            {
                var current = filter;
                filter = null;
                if (current == null || current.disposed) return;
                if (window == null) current.waiting.Remove(toolbar);
                else {
                    current.targets.Remove(window);
                    if (wasAttached && current.observer != null) current.released.GetOrCreateValue(window);
                    current.Release(window);
                    if (!window.IsDisposed && !window.Disposing) window.Invalidate();
                }
                current.ReleaseIfIdle();
            }
        }

        internal static bool Supports(Form form)
        {
            var window = form as FloatingToolbarWindowBase;
            if (window == null || window.IsDisposed || window.Disposing || window.ToolbarsManager == null ||
                window.Toolbar == null || window.Toolbar.IsMainMenuBar ||
                window.Toolbar.DockedPosition != DockedPosition.Floating ||
                !window.Toolbar.SettingsResolved.AllowHidingResolved) return false;
            var prior = window.ToolbarsManager.CreationFilter as UltraFloatingTitle;
            return prior == null || (prior.targets != null && !prior.targets.Contains(window));
        }

        internal static IFloatingLease Attach(Form form)
        {
            if (!Supports(form)) return null;
            var window = (FloatingToolbarWindowBase)form;
            var manager = window.ToolbarsManager;
            var current = manager.CreationFilter as UltraFloatingTitle ?? new UltraFloatingTitle(manager, true);
            var lease = new WindowLease(current, window);
            current.targets.Add(window);
            bool attached = false;
            try {
                var root = window.UIElement;
                root.VerifyChildElements();
                foreach (UIElement item in root.ChildElements) {
                    var caption = item as FloatingToolbarCaptionAreaUIElement;
                    if (caption == null) continue;
                    if (!current.rows.ContainsKey(window)) {
                        caption.DirtyChildElements();
                        caption.VerifyChildElements();
                    }
                    Row row;
                    attached = current.rows.TryGetValue(window, out row) && row.Caption == caption && row.Current();
                    break;
                }
                return attached ? lease : null;
            } finally { if (!attached) lease.ReleaseLease(false); }
        }

        public UltraFloatingTitle(UltraToolbarsManager owner) : this(owner, false) {}
        UltraFloatingTitle(UltraToolbarsManager owner, bool selective)
        {
            if (owner == null) throw new ArgumentNullException("owner");
            if (selective) targets = new HashSet<FloatingToolbarWindowBase>();
            manager = owner;
            prior = owner.CreationFilter;
            if (prior is UltraFloatingTitle) throw new InvalidOperationException("Already attached");
            owner.CreationFilter = this;
            owner.Disposed += OnDisposed;
        }

        // Existing frame dimensions are measurements, not placement hints.
        // GridBagLayoutManager owns all distribution, alignment and bounds.
        sealed class Item : ILayoutItem
        {
            internal readonly UIElement Element;
            readonly Size size;
            internal Item(UIElement element, Size preferred) { Element = element; size = preferred; }
            public Size MinimumSize { get { return size; } }
            public Size PreferredSize { get { return size; } }
            public bool IsVisible { get { return true; } }
        }

        sealed class Row : ILayoutContainer
        {
            internal readonly FloatingToolbarCaptionAreaUIElement Caption;
            internal readonly FloatingToolbarWindowBase Window;
            internal readonly FloatingToolbarCloseButtonUIElement Source;
            internal readonly Red Lamp;
            readonly UltraFloatingTitle owner;
            readonly UltraToolbar toolbar;
            readonly TextUIElement text;
            readonly QuickCustomizeToolUIElement menu;
            readonly Rectangle textBefore, menuBefore;
            readonly int sourceIndex;
            bool active, retired, ended;
            int assigned;

            internal Row(UltraFloatingTitle owner, FloatingToolbarWindowBase window,
                         FloatingToolbarCaptionAreaUIElement caption, FloatingToolbarCloseButtonUIElement source,
                         TextUIElement text, QuickCustomizeToolUIElement menu)
            {
                this.owner = owner;
                Window = window;
                toolbar = window.Toolbar;
                Caption = caption;
                Source = source;
                this.text = text;
                this.menu = menu;
                textBefore = text.Rect;
                if (menu != null) menuBefore = menu.Rect;
                sourceIndex = caption.ChildElements.IndexOf(source);
                Lamp = new Red(this);
            }

            Rectangle Bounds { get { return FormsLight.CaptionArea(Window, Caption.RectInsideBorders); } }
            Rectangle ILayoutContainer.GetBounds(object context) { return Bounds; }
            void ILayoutContainer.PositionItem(ILayoutItem item, Rectangle bounds, object context)
            {
                ((Item)item).Element.Rect = bounds;
                ++assigned;
            }

            static void Add(GridBagLayoutManager layout, UIElement element, Size size, bool stretch)
            {
                var cell = new GridBagConstraint(layout.LayoutItems.Count, 0, 1, 1);
                cell.WeightX = stretch ? 1 : 0;
                cell.WeightY = 1;
                cell.Fill = stretch ? FillType.Both : FillType.None;
                cell.Anchor = AnchorType.Center;
                layout.LayoutItems.Add(new Item(element, size), cell);
            }

            bool Owns()
            {
                return !ended && !owner.disposed && owner.manager.CreationFilter == owner &&
                    !Window.IsDisposed && !Window.Disposing && Window.Toolbar == toolbar &&
                    toolbar.DockedPosition == DockedPosition.Floating && !toolbar.IsMainMenuBar &&
                    toolbar.SettingsResolved.AllowHidingResolved && Window.ToolbarsManager == owner.manager &&
                    !Caption.Disposed && !Source.Disposed && Caption.Control == Window &&
                    Caption.Parent == Window.UIElement && Source.Parent == Caption;
            }

            internal bool Apply()
            {
                if (!Owns() || !Source.Enabled || Source.IsMouseDown || Source.Rect.Size.IsEmpty) return false;
                var layout = new GridBagLayoutManager { ExpandToFitWidth = true, ExpandToFitHeight = true };
                var slot = new Size(FormsLight.Slot(Window), Math.Max(FormsLight.Diameter(Window), Source.Rect.Height));
                if (!Window.IsMirrored) Add(layout, Lamp, slot, false);
                else if (menu != null) Add(layout, menu, menuBefore.Size, false);
                Add(layout, text, Size.Empty, true);
                if (Window.IsMirrored) Add(layout, Lamp, slot, false);
                else if (menu != null) Add(layout, menu, menuBefore.Size, false);
                var area = Bounds.Size;
                var minimum = layout.CalculateMinimumSize(this, null);
                if (area.Width < minimum.Width || area.Height < minimum.Height) return false;
                layout.LayoutContainer(this, null);
                if (assigned != layout.LayoutItems.Count || Lamp.Rect.Size != slot ||
                    !Owns() || !Source.Enabled || !Caption.ChildElements.Contains(Source)) return false;
                var children = Caption.ChildElements;
                children.Insert(0, Lamp);
                if (children[0] != Lamp || !Lamp.Enabled || Lamp.Control != Window || !Owns()) return false;
                retired = true;
                Source.Enabled = false;
                children.Remove(Source);
                active = true;
                return Current();
            }
            internal bool Current()
            {
                Row live;
                return active && Owns() && owner.rows.TryGetValue(Window, out live) && live == this &&
                    !Source.Enabled && !Lamp.Disposed && Lamp.Enabled &&
                    Caption.ChildElements.Count == (menu == null ? 2 : 3) &&
                    Caption.ChildElements[0] == Lamp && Caption.ChildElements.Contains(text) &&
                    (menu == null || Caption.ChildElements.Contains(menu)) && !Caption.ChildElements.Contains(Source);
            }
            internal void Close()
            {
                if (!Current() || !Window.Visible || !Window.Enabled || !toolbar.Visible ||
                    Caption.ChildElementsDirty || Window.UIElement.ChildElementsDirty) return;
                // Preserve the framework's own hide, disposal and tearaway
                // notifications. Do not momentarily enable or show the old key.
                Source.FireClickEvent();
            }
            internal void Restore()
            {
                if (ended) return;
                ended = true;
                active = false;
                Lamp.Cancel();
                if (!Caption.Disposed && !Window.IsDisposed && !Window.Disposing) {
                    var children = Caption.ChildElements;
                    if (children.Contains(Lamp)) children.Remove(Lamp);
                    if (!text.Disposed && children.Contains(text)) text.Rect = textBefore;
                    if (menu != null && !menu.Disposed && children.Contains(menu)) menu.Rect = menuBefore;
                    if (retired && !Source.Disposed && Source.Parent == Caption) {
                        Source.Enabled = true;
                        if (!children.Contains(Source)) children.Insert(Math.Min(sourceIndex, children.Count), Source);
                    }
                }
                Lamp.Dispose();
            }
        }

        sealed class Red : ButtonUIElement
        {
            readonly Row row;
            AccessibleObject accessible;
            bool cancelled;
            internal Red(Row row) : base(row.Caption)
            {
                this.row = row;
                ElementClick += Click;
            }
            void Click(object sender, UIElementEventArgs e)
            {
                if (!cancelled) row.Close();
            }
            internal void Cancel() { cancelled = true; }
            protected override bool OnMouseDown(MouseEventArgs args, bool doubleClick, ref UIElement capture)
            {
                cancelled = !row.Current();
                return !cancelled && base.OnMouseDown(args, doubleClick, ref capture);
            }
            protected override void OnCaptureAborted() { Cancel(); base.OnCaptureAborted(); }
            protected override bool DrawTheme(ref UIElementDrawParams p) { return false; }
            protected override void DrawBorders(ref UIElementDrawParams p) { }
            protected override void DrawBackColor(ref UIElementDrawParams p) { }
            protected override void DrawForeground(ref UIElementDrawParams p)
            {
                UltraLight.Draw(ref p, Control, Rect, FormsLight.Red, Enabled, IsMouseOver, IsMouseDownAndOver);
            }
            public override bool IsAccessibleElement { get { return true; } }
            public override AccessibleObject AccessibilityInstance
            {
                get { return accessible ?? (accessible = new Accessible(row)); }
            }
            sealed class Accessible : AccessibleObject
            {
                readonly Row row;
                internal Accessible(Row row) { this.row = row; }
                public override AccessibleRole Role { get { return AccessibleRole.PushButton; } }
                public override string Name { get { return "Close toolbar"; } set { } }
                public override string DefaultAction { get { return "Close"; } }
                public override Rectangle Bounds
                {
                    get { return row.Current() ? row.Window.RectangleToScreen(row.Lamp.Rect) : Rectangle.Empty; }
                }
                public override AccessibleStates State
                {
                    get { return row.Current() && row.Window.Visible && row.Window.Enabled ?
                        AccessibleStates.None : AccessibleStates.Unavailable | AccessibleStates.Invisible; }
                }
                public override void DoDefaultAction() { row.Close(); }
            }
        }

        void Release(FloatingToolbarWindowBase window)
        {
            Row previous;
            if (!rows.TryGetValue(window, out previous)) return;
            rows.Remove(window);
            window.Disposed -= OnWindowDisposed;
            window.VisibleChanged -= OnState;
            window.EnabledChanged -= OnState;
            window.Deactivate -= OnState;
            previous.Restore();
        }
        void OnState(object sender, EventArgs args)
        {
            Row row;
            if (rows.TryGetValue((FloatingToolbarWindowBase)sender, out row)) row.Lamp.Cancel();
        }
        void OnWindowDisposed(object sender, EventArgs args) { Release((FloatingToolbarWindowBase)sender); }

        public bool BeforeCreateChildElements(UIElement parent)
        {
            if (!disposed && ribbon != null) ribbon.Before(parent);
            if (!disposed && (parent is FloatingToolbarCaptionAreaUIElement || parent is FloatingToolbarUIElement)) {
                var window = parent.Control as FloatingToolbarWindowBase;
                if (window != null) {
                    Row row;
                    if (rows.TryGetValue(window, out row) && (row.Caption == parent ||
                        (parent is FloatingToolbarUIElement && row.Caption.Parent == parent))) {
                        Release(window);
                        // A root refresh can reuse the same caption with clean
                        // children. Ensure its current native policy runs again.
                        if (parent is FloatingToolbarUIElement && !row.Caption.Disposed)
                            row.Caption.DirtyChildElements();
                    }
                }
            }
            return prior != null && prior.BeforeCreateChildElements(parent);
        }

        public void AfterCreateChildElements(UIElement parent)
        {
            if (prior != null) prior.AfterCreateChildElements(parent);
            if (!disposed && ribbon != null && parent is RibbonCaptionAreaUIElement)
                ribbon.After((RibbonCaptionAreaUIElement)parent);
            var caption = parent as FloatingToolbarCaptionAreaUIElement;
            if (disposed || caption == null || caption.ToolbarsManager != manager) return;
            var window = caption.Control as FloatingToolbarWindowBase;
            if (window == null || rows.ContainsKey(window)) return;
            WindowLease pending = null;
            Observer first = null;
            if (targets != null && !targets.Contains(window)) {
                if (window.Toolbar == null) return;
                if (!waiting.TryGetValue(window.Toolbar, out pending)) {
                    first = observer;
                    if (first == null || released.TryGetValue(window, out _) ||
                        !Supports(window) || !first.accept(window)) return;
                }
            }
            FloatingToolbarCloseButtonUIElement close = null;
            QuickCustomizeToolUIElement menu = null;
            TextUIElement text = null;
            foreach (UIElement e in caption.ChildElements) {
                if (e is FloatingToolbarCloseButtonUIElement && close == null) close = (FloatingToolbarCloseButtonUIElement)e;
                else if (e is QuickCustomizeToolUIElement && menu == null) menu = (QuickCustomizeToolUIElement)e;
                else if (e is TextUIElement && text == null) text = (TextUIElement)e;
                else return;
            }
            if (close == null || text == null) return;
            var row = new Row(this, window, caption, close, text, menu);
            rows.Add(window, row);
            bool applied = false;
            try {
                applied = row.Apply();
                if (applied) {
                    window.Disposed += OnWindowDisposed;
                    window.VisibleChanged += OnState;
                    window.EnabledChanged += OnState;
                    window.Deactivate += OnState;
                    if (pending != null) pending.Reopen(window);
                    else if (first != null) {
                        if (first != observer || !first.accept(window)) { applied = false; return; }
                        targets.Add(window);
                        var lease = new WindowLease(this, window);
                        try { first.created(window, lease); }
                        catch { lease.Dispose(); }
                    }
                }
            } finally { if (!applied) Release(window); }
        }
        void OnDisposed(object sender, EventArgs args) { Dispose(); }
        public void Dispose()
        {
            if (disposed) return;
            disposed = true;
            manager.Disposed -= OnDisposed;
            if (ribbon != null) ribbon.Dispose();
            if (observer != null) observer.ended();
            foreach (var pending in new List<WindowLease>(waiting.Values)) pending.cancel();
            waiting.Clear();
            if (manager.CreationFilter == this) manager.CreationFilter = prior;
            foreach (var window in new List<FloatingToolbarWindowBase>(rows.Keys)) {
                Release(window);
                if (!window.IsDisposed && !window.Disposing) window.Invalidate();
            }
        }
    }
}
