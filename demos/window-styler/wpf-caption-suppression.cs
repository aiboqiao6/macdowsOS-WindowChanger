using System;
using System.ComponentModel;
using System.Windows;
using System.Windows.Data;

namespace Macdows.WpfInline
{
    internal sealed class CaptionPropertySuppression
    {
        public static readonly DependencyProperty[] Properties = {
            UIElement.VisibilityProperty, UIElement.IsEnabledProperty, UIElement.IsHitTestVisibleProperty
        };
        // Keep the app's enablement separate from the suppressed effective
        // value. The original element retains its data context and namescope.
        public static readonly DependencyProperty RequestedEnabledProperty =
            DependencyProperty.RegisterAttached("RequestedEnabled", typeof(bool),
                typeof(CaptionPropertySuppression), new PropertyMetadata(true));
        public static readonly DependencyProperty RequestedVisibilityProperty =
            DependencyProperty.RegisterAttached("RequestedVisibility", typeof(Visibility),
                typeof(CaptionPropertySuppression), new PropertyMetadata(Visibility.Visible));
        readonly bool trackEnabled, trackVisibility, templateSelectsRole;
        readonly UIElement target;
        readonly DependencyProperty property;
        readonly DependencyPropertyDescriptor descriptor;
        readonly object forced;
        readonly EventHandler changed;
        object originalLocal = DependencyProperty.UnsetValue;
#if STYLER_NULLABLE_ANNOTATIONS
        BindingBase? binding;
        Binding? overrideBinding;
#else
        BindingBase binding;
        Binding overrideBinding;
#endif
        bool bindingIsLocal, applying;

        public CaptionPropertySuppression(UIElement target, DependencyProperty property, bool trackEnabled = false,
            Visibility visibility = Visibility.Collapsed, HorizontalAlignment alignment = HorizontalAlignment.Stretch,
            bool trackVisibility = false, bool templateSelectsRole = false)
        {
            this.trackEnabled = trackEnabled && property == UIElement.IsEnabledProperty;
            this.trackVisibility = trackVisibility && property == UIElement.VisibilityProperty;
            this.templateSelectsRole = templateSelectsRole;
            this.target = target;
            this.property = property;
            descriptor = DependencyPropertyDescriptor.FromProperty(property, target.GetType());
            if (property == FrameworkElement.HorizontalAlignmentProperty)
                forced = alignment;
            else if (property == FrameworkElement.WidthProperty)
                forced = double.NaN;
            else
                forced = property == UIElement.VisibilityProperty ? (object)visibility : false;
            Remember();
            Apply();
            changed = (sender, args) => Reapply();
            descriptor.AddValueChanged(target, changed);
        }

        void Remember()
        {
            originalLocal = target.ReadLocalValue(property);
            binding = BindingOperations.GetBindingBase(target, property);
            var source = DependencyPropertyHelper.GetValueSource(target, property);
            bindingIsLocal = binding != null && source.BaseValueSource == BaseValueSource.Local;
            if (trackVisibility)
            {
                // Evaluate the app's binding in its original namescope, without
                // writing our forced Collapsed value back to a two-way source.
                if (binding != null && ReadsSource(binding))
                    BindingOperations.SetBinding(target, RequestedVisibilityProperty, binding);
                else
                    // Ribbon templates collapse the inactive Maximize/Restore
                    // part. WindowState selects the active role independently.
                    target.SetValue(RequestedVisibilityProperty,
                        templateSelectsRole && originalLocal == DependencyProperty.UnsetValue
                            ? Visibility.Visible : target.Visibility);
            }
            if (!trackEnabled)
                return;

            target.ClearValue(RequestedEnabledProperty);
            if (binding != null && ReadsSource(binding))
                BindingOperations.SetBinding(target, RequestedEnabledProperty, binding);
            else if (originalLocal is bool)
                target.SetValue(RequestedEnabledProperty, originalLocal);
            else if (!source.IsCoerced && !target.IsEnabled)
                target.SetValue(RequestedEnabledProperty, false);
            // A temporary CanExecute or owner restriction must not be frozen
            // into the app's policy. WPF applies it on the new button itself.
        }

        static bool ReadsSource(BindingBase expression)
        {
            // Never install a source-only binding on another target property.
            var single = expression as Binding;
            if (single != null)
                return single.Mode != BindingMode.OneWayToSource;
            var multi = expression as MultiBinding;
            if (multi != null)
            {
                if (multi.Mode == BindingMode.OneWayToSource)
                    return false;
                foreach (var item in multi.Bindings)
                    if (!ReadsSource(item))
                        return false;
                return true;
            }
            var priority = expression as PriorityBinding;
            if (priority == null)
                return false;
            foreach (var item in priority.Bindings)
                if (!ReadsSource(item))
                    return false;
            return true;
        }

        bool OwnsBinding()
        {
            return overrideBinding != null &&
                ReferenceEquals(BindingOperations.GetBindingBase(target, property), overrideBinding);
        }

        void Apply()
        {
            applying = true;
            try
            {
                if (binding == null)
                    target.SetCurrentValue(property, forced);
                else if (OwnsBinding())
                    target.InvalidateProperty(property);
                else
                {
                    // A SetCurrentValue on a two-way binding can write to the
                    // app's source, including one shared by unrelated controls.
                    if (overrideBinding == null)
                        overrideBinding = new Binding { Source = forced, Mode = BindingMode.OneWay };
                    BindingOperations.SetBinding(target, property, overrideBinding);
                }
            }
            finally { applying = false; }
        }

        void Reapply()
        {
            if (applying || Equals(target.GetValue(property), forced))
                return;
            if (!OwnsBinding())
                Remember();
            Apply();
        }

        public void Restore()
        {
            descriptor.RemoveValueChanged(target, changed);
            if (trackVisibility)
                target.ClearValue(RequestedVisibilityProperty);
            if (trackEnabled)
                target.ClearValue(RequestedEnabledProperty);
            if (binding != null)
            {
                if (!OwnsBinding())
                    return;
                // Re-evaluate the app's binding, including updates while hidden.
                if (bindingIsLocal)
                    BindingOperations.SetBinding(target, property, binding);
                else
                    BindingOperations.ClearBinding(target, property);
                return;
            }
            // A local write of the same effective value can replace our
            // current value without raising the property change callback.
            if (!DependencyPropertyHelper.GetValueSource(target, property).IsCurrent)
                return;
            if (originalLocal == DependencyProperty.UnsetValue)
                target.ClearValue(property);
            else
                target.SetValue(property, originalLocal);
        }
    }
}
