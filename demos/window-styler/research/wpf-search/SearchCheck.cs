using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using System.Windows.Media;
using System.Windows.Threading;
using Microsoft.Performance.Shell;
using Microsoft.Performance.Shell.Graphing;
using Microsoft.Performance.Shell.Tables;
using Microsoft.Performance.UI.Graphing;

// Test copy only. Run in the job-owned viewer with the synthetic title.etl.
// Use its existing analysis commands. Close only the newly created view.
static class SearchCheck
{
    static bool started;
    static readonly string folder = Path.GetDirectoryName(typeof(SearchCheck).Assembly.Location);
    static void Log(string s) => File.AppendAllText(Path.Combine(folder, "search.log"),s+Environment.NewLine);
    static void Require(bool ok, string reason) { if (!ok) throw new InvalidOperationException(reason); }
    public static void Observe(Window main)
    {
        if (started || main?.GetType().Name != "WpaMainWindow") return;
        var sample = Path.GetFullPath(Path.Combine(folder,"..","..","wpf-taskbar1","title.etl"));
        if (!Environment.GetCommandLineArgs().Any(a => string.Equals(a,sample,StringComparison.OrdinalIgnoreCase))) return;
        started = true;
        Log("document=title.etl");
        main.Dispatcher.BeginInvoke(DispatcherPriority.ApplicationIdle, new Action(() => Run(main)));
    }
    static IEnumerable<GraphTreeItem> Walk(IEnumerable<GraphTreeItem> items)
    {
        if (items == null) yield break;
        foreach (var i in items) {
            yield return i;
            foreach (var x in Walk(i.ChildrenItems)) yield return x;
        }
    }
    static Window Search(Window main) => Application.Current.Windows.OfType<Window>().SingleOrDefault(w =>
        w.Owner == main && w.IsVisible && w.GetType().Name == "QuickSearchWindow");
    static Button Lamp(Window w)
    {
        var grid = (Grid)w.Content;
        var strip = grid.Children.OfType<Border>().SingleOrDefault(b => b.Name == "MacdowsTitleLights");
        var close = grid.Children.OfType<Button>().Single(x => x.Name == "closeButton");
        var advanced = grid.Children.OfType<Button>().Single(x => x.Name == "openAdvancedButton");
        var tools = grid.Children.OfType<StackPanel>().Single();
        var red = (strip?.Child as StackPanel)?.Children.OfType<Button>().SingleOrDefault(b => b.IsVisible);
        Log($"search mounted={strip!=null} old={close.Visibility}/{close.IsEnabled}/{close.IsHitTestVisible} menu={tools.Children.OfType<Menu>().Single().IsVisible} advanced={advanced.IsVisible}");
        Require(red != null && red.IsEnabled && red.ActualWidth>0 && red.Command == close.Command && red.CommandParameter == w &&
            Grid.GetColumn(strip)==0 && close.Visibility == Visibility.Collapsed && !close.IsEnabled && !close.IsHitTestVisible &&
            advanced.IsVisible && advanced.CommandParameter==w && tools.Children.OfType<Menu>().Single().IsVisible, "search title");
        return red;
    }
    static void Invoke(Button b)
    {
        var peer=UIElementAutomationPeer.CreatePeerForElement(b) ?? new ButtonAutomationPeer(b);
        ((IInvokeProvider)peer.GetPattern(PatternInterface.Invoke)).Invoke();
    }
    static async void Run(Window main)
    {
        WpaView page=null, other=null;
        Window popup=null;
        try {
            await Task.Delay(1450);
            var explorers = GraphExplorerView.Enumerate().ToArray();
            var all=explorers.SelectMany(e => Walk(e.GraphTreeModel?.Items)).ToArray();
            var graphs=all.OfType<WpaGraphTreeItem>().Where(x=>x.CanCopy).ToArray();
            Log($"explorers={explorers.Length} items={all.Length} graphs={graphs.Length}");
            var source=graphs.FirstOrDefault(g => (g.Name??"").Contains("Generic",StringComparison.OrdinalIgnoreCase)) ?? graphs.OfType<DataTableGraphTreeItem>().FirstOrDefault();
            Require(source!=null && main.IsVisible && Search(main)==null,"sample graph");
            page=source.AddToNewAnalysisView(out var added);
            Require(page!=null && added!=null,"new analysis");
            Log($"analysis {page.GetType().Name} item={added.GetType().Name}");
            await Task.Delay(950);
            var table=added as DataTableGraphTreeItem;
            Require(table?.HdvViewModel!=null,"loaded data table");
            for (int pass=1;pass<=2;pass++) {
                table.OpenQuickSearchKeyBoard(table.HdvViewModel,table);
                await Task.Delay(380);
                popup=Search(main);
                Require(popup!=null,"original search window");
                var light=Lamp(popup);
                var root=(Grid)popup.Content;
                var editor=root.Children.OfType<TextBox>().Single();
                if(pass==1) {
                    editor.SetCurrentValue(TextBox.TextProperty,"WindowChanger");
                    editor.GetBindingExpression(TextBox.TextProperty)?.UpdateSource();
                    var vm=popup.DataContext;
                    await Task.Delay(125);
                    var find=root.Children.OfType<StackPanel>().Single().Children.OfType<Button>().Single();
                    Require(find.IsEnabled && find.IsVisible && editor.Text=="WindowChanger","editor and search");
                    int clicks=0;
                    find.Click+=(_,_)=>clicks++;
                    Invoke(find);
                    await Task.Delay(350);
                    Log($"search clicks={clicks} text={editor.Text} searching={vm.GetType().GetProperty("IsSearching").GetValue(vm)} rows={vm.GetType().GetProperty("RowsFound").GetValue(vm)}");
                    Require(clicks==1 && Lamp(popup)==light && vm.GetType().GetProperty("RowsFound").GetValue(vm) is int matches && matches>0,"search command");
                    other=source.AddToNewAnalysisView(out var temporary);
                    Require(other!=null && other!=page && temporary!=null,"second analysis");
                    await Task.Delay(470);
                    bool hidden=!popup.IsVisible;
                    Log($"other analysis hidden={hidden}");
                    page.Activate();
                    await Task.Delay(530);
                    Require(hidden && popup==Search(main) && Lamp(popup)==light && editor.Text=="WindowChanger","return to first page");
                    Log("PASS return with same lamp and query");
                    other.Close();
                    other=null;
                }
                Invoke(light);
                await Task.Delay(240);
                Require(!popup.IsVisible && Search(main)==null && main.IsVisible,"owned close");
                Log($"PASS close pass={pass}");
                popup=null;
            }
        } catch(Exception ex) { Log("FAIL "+ex); }
        finally {
            try {
                if(popup!=null && popup.IsVisible) popup.Close();
                if(other!=null && other!=page) other.Close();
                if(page!=null) { page.Close(); Log("temporary view closed"); }
            } catch(Exception ex) { Log("cleanup "+ex); }
        }
    }
}

