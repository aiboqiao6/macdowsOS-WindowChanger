using System;
using System.Linq;
using System.Reflection;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Automation.Peers;
using System.Windows.Automation.Provider;
using System.Windows.Controls;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shell;
using Macdows.WpfInline;
using Microsoft.TeamFoundation.Git.HostingProvider.GitHub.Essentials.Dialog;

partial class CompleteDialog {
    // Only local presentation data. No project, account or service calls.
    sealed class TestModel : IGitHubDialogWindowViewModel {
        public string Title { get; set; }
        public event EventHandler Done;
        public void Finish() { if(Done!=null) Done(this,EventArgs.Empty); }
    }
    static void BorderDialog(Window owner,Assembly dll,bool first) {
        if(first) new WindowInteropHelper(owner).EnsureHandle();
        else owner.Show();
        // The IDE normally publishes these style keys at application scope.
        // Use the default WPF controls in this isolated, unthemed process.
        Application.Current.Resources["ThemedDialogLabelStyleKey"]=new Style(typeof(Label));
        Application.Current.Resources["ThemedDialogListViewStyleKey"]=new Style(typeof(ListView));
        var model=new TestModel { Title="Offline review" };
        var type=dll.GetType("Microsoft.TeamFoundation.Git.HostingProvider.GitHub.Essentials.Dialog.GitHubDialogWindow",true);
        var w=(Window)Activator.CreateInstance(type,new object[]{model});
        w.Owner=owner;
        var frame=(Border)w.Content;
        var page=(Grid)frame.Child;
        var row=(DockPanel)page.Children[0];
        var label=(Label)row.Children[0];
        var close=(Button)row.Children[1];
        var info=(ContentControl)page.Children[1];
        var body=(ContentControl)page.Children[2];
        var action=new Button { Content="Local action" };
        var notice=new TextBlock { Text="Offline" };
        info.Content=notice;
        body.Content=action;
        int clicks=0, closes=0, commands=0;
        action.Click+=(s,e)=>commands++;
        close.Click+=(s,e)=>clicks++;
        w.Closing+=(s,e)=>closes++;
        Func<Button> red=()=>{
            var strip=row.Children.OfType<Border>().SingleOrDefault();
            return strip==null?null:((StackPanel)strip.Child).Children.Cast<Button>().SingleOrDefault(b=>b.IsVisible);
        };
        Func<bool> ready=()=>{
            var lamp=red();
            var edge=row.TransformToAncestor(w).TransformBounds(new Rect(row.RenderSize)).Left;
            var left=lamp==null?double.NaN:lamp.TransformToAncestor(w).TransformBounds(new Rect(lamp.RenderSize)).Left;
            Console.WriteLine("row="+edge+" lamp="+left+" height="+row.ActualHeight+" glyph="+close.Visibility+
                " enabled="+close.IsEnabled+" hit="+close.IsHitTestVisible+" title="+label.GetBindingExpression(ContentControl.ContentProperty).Status+
                " name="+w.GetBindingExpression(AutomationProperties.NameProperty).Status+" native="+IsWindowVisible(new WindowInteropHelper(w).Handle));
            return lamp!=null && lamp.IsEnabled && lamp.ActualWidth>0 && Math.Abs(edge-left)<0.1 &&
                !close.IsVisible && !close.IsEnabled && !close.IsHitTestVisible && action.IsVisible && action.IsEnabled &&
                notice.IsVisible && info.Content==notice && body.Content==action;
        };
        if(first) {
            w.Loaded+=delegate {
                Console.WriteLine("loaded title="+label.GetBindingExpression(ContentControl.ContentProperty).Status+
                    " name="+w.GetBindingExpression(AutomationProperties.NameProperty).Status+" border="+w.BorderThickness);
                for(FrameworkElement e=row;e!=null && e!=w;e=VisualTreeHelper.GetParent(e) as FrameworkElement) {
                    var border=e as Border;
                    Console.WriteLine(e.GetType().Name+" margin="+e.Margin+" padding="+(border==null?"-":border.Padding.ToString())+
                        " thickness="+(border==null?"-":border.BorderThickness.ToString())+" origin="+(border==null?"-":
                        DependencyPropertyHelper.GetValueSource(border,Border.BorderThicknessProperty).BaseValueSource.ToString())+
                        " size="+e.RenderSize+" alignment="+e.HorizontalAlignment);
                }
            };
            EventHandler paint=null;
            paint=(s,e)=>{
                if(!w.IsVisible) return;
                CompositionTarget.Rendering-=paint;
                var ok=ready();
                SetProp(new WindowInteropHelper(w).Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(ok?2:3));
            };
            CompositionTarget.Rendering+=paint;
            w.ContentRendered+=delegate {Console.WriteLine("content ready="+ready());};
            w.ShowDialog();
            return;
        }
        Exception error=null;
        bool started=false;
        w.ContentRendered+=delegate {
            if(started) return;
            started=true;
            try {
                var hwnd=new WindowInteropHelper(w).Handle;
                var controller=new WindowInteropHelper(owner).Handle;
                var request=hwnd.ToInt64()+"|"+controller.ToInt64()+"|258";
                double height=row.ActualHeight;
                Console.WriteLine("style="+w.WindowStyle+" root="+frame.GetType()+" align="+row.HorizontalAlignment+" thickness="+frame.BorderThickness+" padding="+frame.Padding);
                Check(WindowChrome.GetWindowChrome(w).CaptionHeight==0 && Equals(label.Content,model.Title) &&
                    AutomationProperties.GetName(w)==model.Title && close.IsVisible && close.IsEnabled,"original window and title bindings");
                Check(Entry.Probe(request)==0 && Entry.Attach(request)==0,"attach");
                Pump();
                Check(ready() && height==row.ActualHeight,"leading light and original height");
                var held=red();
                row.FlowDirection=FlowDirection.RightToLeft;
                SendMessage(hwnd,0x31a,IntPtr.Zero,IntPtr.Zero);
                Pump();
                Check(ready() && held==red() && row.ActualHeight==height,"mirror and refresh");
                ((IInvokeProvider)new ButtonAutomationPeer(action).GetPattern(PatternInterface.Invoke)).Invoke();
                Pump();
                Check(commands==1 && closes==0 && w.IsVisible,"body action stays independent");
                var originalEdge=frame.BorderThickness;
                frame.BorderThickness=new Thickness(6,1,1,1);
                Pump();
                Check(red()==null && close.IsEnabled && close.IsHitTestVisible,"asymmetric border returns title");
                frame.BorderThickness=originalEdge;
                Pump();
                Check(ready(),"restore original frame");
                frame.Padding=new Thickness(8,0,0,0);
                Pump();
                Check(red()==null && close.IsVisible && close.IsEnabled,"inset returns title");
                frame.ClearValue(Border.PaddingProperty);
                Pump();
                Check(ready(),"restore full row");
                Check(SendMessage(hwnd,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),controller,IntPtr.Zero).ToInt32()==0x4D414357,"detach");
                Pump();
                Check(row.Children.Count==2 && row.Children[0]==label && row.Children[1]==close &&
                    close.IsVisible && close.IsEnabled && close.IsHitTestVisible,"original glyph and order restored");
                Check(Entry.Attach(request)==0,"reattach");
                Pump();
                ((IInvokeProvider)new ButtonAutomationPeer(red()).GetPattern(PatternInterface.Invoke)).Invoke();
                Pump();
                Check(!w.IsVisible && owner.IsVisible && clicks==1 && closes==1 && commands==1,"original click closes modal only");
            } catch(Exception ex) {error=ex;if(w.IsVisible)w.Close();}
        };
        var result=w.ShowDialog();
        if(error!=null) throw error;
        Check(started && result==false && owner.IsVisible,"cancel result");

        // Reopen the same template with a new model. Completing through the
        // host's existing Done subscription must never send a title click.
        var second=new TestModel {Title="Second review"};
        var reopened=(Window)Activator.CreateInstance(type,new object[]{second});
        reopened.Owner=owner;
        var nextPage=(Grid)((Border)reopened.Content).Child;
        var nextRow=(DockPanel)nextPage.Children[0];
        var nextClose=nextRow.Children.OfType<Button>().Single();
        nextClose.Click+=(s,e)=>clicks++;
        bool returned=false;
        reopened.ContentRendered+=delegate {
            if(returned) return;
            returned=true;
            try {
                var request=new WindowInteropHelper(reopened).Handle.ToInt64()+"|"+new WindowInteropHelper(owner).Handle.ToInt64()+"|258";
                Check(Entry.Attach(request)==0,"reopened dialog attached");
                Pump();
                Check(nextRow.Children[0] is Border && !nextClose.IsVisible &&
                    AutomationProperties.GetName(reopened)==second.Title,"new model owns the reopened title");
                second.Finish();
                Pump();
                Check(!reopened.IsVisible && clicks==1 && owner.IsVisible,"host completion without a second glyph click");
            } catch(Exception ex) {error=ex;if(reopened.IsVisible) reopened.Close();}
        };
        reopened.ShowDialog();
        if(error!=null) throw error;
        Check(returned && owner.IsVisible,"owner survives both close routes");
    }
}
