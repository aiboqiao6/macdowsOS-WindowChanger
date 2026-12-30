using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Threading;
using Microsoft.VisualStudio.PlatformUI.Shell;

// Test-only. Add temporary, non-persistent views to the new trace's floating tool.
public sealed class TemporaryTool : View
{
    protected override bool IsExcludedFromSerialization() => true;
}
static class MultiViewCheck
{
    static bool started;
    static void Log(string line) => File.AppendAllText(Path.Combine(Path.GetDirectoryName(typeof(MultiViewCheck).Assembly.Location),
        "multi.log"), line + Environment.NewLine);
    public static void Observe(Window w)
    {
        if (started || !(w.DataContext is FloatSite site) ||
            site.Child?.GetType().FullName != "Microsoft.Performance.Shell.Graphing.GraphExplorerView") return;
        started = true;
        File.WriteAllText(Path.Combine(Path.GetDirectoryName(typeof(MultiViewCheck).Assembly.Location),"multi.log"), "");
        w.Dispatcher.BeginInvoke(DispatcherPriority.ContextIdle, new Action(() => Run(w, site)));
    }
    static IEnumerable<FrameworkElement> Parts(DependencyObject root)
    {
        for (int i=0; i<VisualTreeHelper.GetChildrenCount(root); ++i)
        {
            var c = VisualTreeHelper.GetChild(root,i) as FrameworkElement;
            if (c == null || !c.IsVisible) continue;
            yield return c;
            foreach (var item in Parts(c)) yield return item;
        }
    }
    static void Require(bool value,string step)
    {
        if (!value) throw new InvalidOperationException(step);
    }
    // Observe just the first WPF rendering after each layout transition.
    // Run the next test action only after the render callback has returned.
    static Task<Button> FirstFrame(Window w,object target,string step)
    {
        var done = new TaskCompletionSource<Button>(TaskCreationOptions.RunContinuationsAsynchronously);
        void Render(object sender,EventArgs args)
        {
            CompositionTarget.Rendering -= Render;
            try { done.SetResult(Read(w,target,step)); }
            catch(Exception e) { done.SetException(e); }
        }
        CompositionTarget.Rendering += Render;
        return done.Task;
    }
    static double? inset;
    static Button Read(Window w, object target, string step)
    {
        var parts = Parts(w).ToList();
        var strip = parts.OfType<Border>().SingleOrDefault(x => x.Name=="MacdowsTitleLights");
        var band = strip?.Parent as Panel;
        var buttons = (strip?.Child as Panel)?.Children.OfType<Button>().ToArray();
        var menu = parts.Count(x => x.Name=="MenuButton");
        var original = parts.Count(x => x.Name=="CloseButton" || x.Name=="MaximizeRestoreButton");
        var left = strip?.TranslatePoint(new Point(),w).X;
        Log($"{step} target={target?.GetType().Name} row={band?.GetType().Name} left={left} lamps={buttons?.Length} menu={menu} originalViews={original} command={buttons?[0].CommandParameter?.GetType().Name}");
        var split = target is DockGroup;
        if (step=="initial") inset=left;
        Require(left.HasValue && inset.HasValue && Math.Abs(left.Value - (split ? 0 : inset.Value))<1, step+" left edge");
        Require(menu==(split ? 2 : 1) && original==(split ? 2 : 0), step+" menus and local controls");
        Require(band != null && band.Children[0]==strip && buttons?.Length==2 && strip.ActualWidth>0 &&
            buttons.All(b => b.IsVisible && b.IsEnabled && b.IsHitTestVisible && ReferenceEquals(b.CommandParameter,target) &&
                b.CommandTarget is Button source && source.Visibility==Visibility.Collapsed &&
                !source.IsEnabled && !source.IsHitTestVisible),
            step + " layout/target");
        return buttons[0];
    }
    static View NewTool(string name)
    {
        var view = ViewElementFactory.Current.CreateView(typeof(TemporaryTool));
        view.Title = name;
        view.Content = new TextBlock { Text=name };
        return view;
    }
    static async void Run(Window w, FloatSite site)
    {
        View test = null;
        try
        {
            var original=site.Child as View;
            Log("Start "+site.Child?.GetType().FullName);
            Require(original != null && original.IsVisible && w.IsVisible, "single view");
            Read(w,original,"initial");
            test=NewTool("Temporary tab");
            original.Dock(test,DockDirection.Fill);
            test.ShowInFront();
            int vetoes=0;
            System.ComponentModel.CancelEventHandler veto = (_, e) => { ++vetoes; e.Cancel=true; };
            original.Hiding+=veto;
            try
            {
                var red=await FirstFrame(w,test,"tab");
                ((IInvokeProvider)new ButtonAutomationPeer(red).GetPattern(PatternInterface.Invoke)).Invoke();
                original.ShowInFront();
                await FirstFrame(w,original,"original");
                Require(vetoes==0 && test.IsVisible && original.IsVisible && !red.IsEnabled && red.Command==null, "stale command");
                test.ShowInFront();
                red=await FirstFrame(w,test,"return");
                ((IInvokeProvider)new ButtonAutomationPeer(red).GetPattern(PatternInterface.Invoke)).Invoke();
                await Dispatcher.Yield(DispatcherPriority.ContextIdle);
                Log($"hide originalVisible={original.IsVisible} temporaryVisible={test.IsVisible} originalVetoes={vetoes}");
                Require(vetoes==1 && !test.IsVisible && original.IsVisible,"original floating group hide and view veto");
            }
            finally { original.Hiding-=veto; }
            test.Detach();
            await FirstFrame(w,original,"single");
            test=NewTool("Temporary split");
            original.Dock(test,DockDirection.Bottom);
            test.ShowInFront();
            Require(site.Child is DockGroup,"split group");
            await FirstFrame(w,site.Child,"split");
            test.Detach();
            await FirstFrame(w,original,"restored");
            Require(site.Child==original && original.IsVisible,"original returned");
            Log("PASS");
        }
        catch(Exception e) { Log("FAIL "+e); }
        finally { if(test?.Parent!=null) test.Detach(); }
    }
}
