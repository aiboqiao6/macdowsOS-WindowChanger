using System;
using System.Diagnostics;
using System.IO;
using System.Threading;
using System.Windows.Automation;
using System.Xml;
using System.Runtime.InteropServices;

static partial class SdkAbout
{
    static void PrepareTrace(ProcessStartInfo start,bool range)
    {
        var path=Path.Combine(start.WorkingDirectory,"sample.svclog");
        using(var stream=new FileStream(path,FileMode.CreateNew,FileAccess.Write))
        using(var writer=new XmlWriterTraceListener(stream)) {
            var doc=new XmlDocument();
            doc.LoadXml("<TraceRecord Severity='Information' xmlns='http://schemas.microsoft.com/2004/10/E2ETraceEvent/TraceRecord'><TraceIdentifier>urn:example</TraceIdentifier><Description>Local sample</Description><ExtendedData xmlns='urn:sample'><Operation>Example</Operation></ExtendedData></TraceRecord>");
            Trace.CorrelationManager.ActivityId=Guid.NewGuid();
            writer.TraceData(new TraceEventCache(),"Sample",TraceEventType.Information,1,doc.CreateNavigator());
            writer.Flush();
        }
        if(range) {
            // Partial loading is offered only above 40,000,000 bytes.
            var sample=File.ReadAllText(path).Replace("Local sample",new string('x',8192));
            var xml=new XmlDocument();
            xml.LoadXml(sample);
            string stamp=xml.GetElementsByTagName("TimeCreated")[0].Attributes["SystemTime"].Value;
            var date=new DateTime(2026,1,1,0,0,0,DateTimeKind.Utc);
            using(var output=new StreamWriter(path,false,new System.Text.UTF8Encoding(false)))
                for(int i=0;i<4500;i++) output.Write(sample.Replace(stamp,date.AddSeconds(i).ToString("o")));
        }
        start.Arguments="\""+path+"\"";
    }
    [DllImport("user32.dll")] static extern bool IsChild(IntPtr main,IntPtr child);
    [StructLayout(LayoutKind.Sequential)] struct Bounds {public int left,top,right,bottom;}
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr hwnd,out Bounds rect);
    [DllImport("user32.dll")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr mode);
    [DllImport("user32.dll")] static extern IntPtr GetWindowDpiAwarenessContext(IntPtr hwnd);
    // Test input only. The legacy MSAA provider advertises Invoke but rejects
    // the action on the inactive desktop. Use the original toolbar's own bounds.
    static bool ClickTool(Process app,IntPtr main,AutomationElement action,StreamWriter log,string expected="groupByStripMenu")
    {
        var item=action.Current.BoundingRectangle;
        for(var host=TreeWalker.RawViewWalker.GetParent(action); host!=null; host=TreeWalker.RawViewWalker.GetParent(host)) {
            var hwnd=(IntPtr)host.Current.NativeWindowHandle;
            if(hwnd==IntPtr.Zero) continue;
            int pid;
            // WinForms legacy buttons and this SDK viewer use logical units.
            Bounds r;
            if(host.Current.AutomationId!=expected) return false;
            var previous=SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(hwnd));
            try { if(!GetWindowRect(hwnd,out r)) return false; }
            finally {SetThreadDpiAwarenessContext(previous);}
            var bounds=new System.Windows.Rect(r.left,r.top,r.right-r.left,r.bottom-r.top);
            log.WriteLine("host={0} item={1} bounds={2}",host.Current.AutomationId,item,bounds);
            if(!IsChild(main,hwnd) || !IsWindowVisible(hwnd) || !IsWindowEnabled(hwnd) ||
               GetWindowThreadProcessId(hwnd,out pid)==0 || pid!=app.Id || item.IsEmpty ||
               !bounds.Contains(item)) return false;
            if(expected=="MacdowsTitleLights" && item.Left!=bounds.Left) return false;
            var x=(int)(item.Left-bounds.Left+item.Width/2);
            var y=(int)(item.Top-bounds.Top+item.Height/2);
            foreach(uint msg in new uint[]{0x200,0x201,0x202})
                if(!PostMessageW(hwnd,msg,(IntPtr)(msg==0x201?1:0),(IntPtr)(x|(y<<16)))) return false;
            return true;
        }
        return false;
    }
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr h,string name);
    static AutomationElement Named(AutomationElement root,string name)
    {
        return root.FindFirst(TreeScope.Descendants,new PropertyCondition(AutomationElement.AutomationIdProperty,name));
    }
    static int CheckRange(Process app)
    {
        using(var log=new StreamWriter(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"template.log"))) {
            log.AutoFlush=true;
            IntPtr range=IntPtr.Zero;
            var timer=Stopwatch.StartNew();
            while(range==IntPtr.Zero && timer.ElapsedMilliseconds<7000 && !app.HasExited) {
                EnumWindows((h,arg)=>{
                    int pid;
                    if(!IsWindowVisible(h) || !IsWindowEnabled(h) ||
                        GetWindowThreadProcessId(h,out pid)==0 || pid!=app.Id) return true;
                    if(Named(AutomationElement.FromHandle(h),"timeRangeControl")==null) return true;
                    range=h;
                    return false;
                },IntPtr.Zero);
                if(range==IntPtr.Zero) Thread.Sleep(150);
            }
            if(range==IntPtr.Zero) return 22;
            // The range dialog precedes the main form and uses a hidden WinForms owner.
            var owner=GetWindow(range,4);
            int ownerPid;
            log.WriteLine("range={0} owner={1} ownerVisible={2} adapter={3}",range,owner,
                IsWindowVisible(owner),GetPropW(range,"Macdows.WindowStyler.Adapter.v1"));
            if(owner==IntPtr.Zero || IsWindowVisible(owner) ||
                GetWindowThreadProcessId(owner,out ownerPid)==0 || ownerPid!=app.Id) return 22;
            var dialog=AutomationElement.FromHandle(range);
            var ids=new[]{"timeRangeControl","reportPanel","btnOk","btnCancel"};
            var controls=Array.ConvertAll(ids,id=>Named(dialog,id));
            if(!PostMessageW(range,0x31a,IntPtr.Zero,IntPtr.Zero)) return 23;
            Thread.Sleep(200);
            for(int i=0;i<ids.Length;i++) {
                var node=Named(dialog,ids[i]);
                log.WriteLine("{0} present={1}",ids[i],node!=null);
                if(node==null || controls[i]==null || !Automation.Compare(controls[i],node) || !node.Current.IsEnabled) return 24;
            }
            log.WriteLine("PASS range theme and controls");
        }
        app.WaitForExit();
        return app.ExitCode;
    }
    static int OpenTemplate(Process app,IntPtr main,bool close)
    {
        var root=AutomationElement.FromHandle(main);
        using(var log=new StreamWriter(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"template.log"))) {
            log.AutoFlush=true;
            foreach(var id in new[]{"listActivities","listTracesDetail"}) {
                var list=root.FindFirst(TreeScope.Descendants,new PropertyCondition(AutomationElement.AutomationIdProperty,id));
                if(list==null) {log.WriteLine("missing "+id); return 10;}
                AutomationElement row=null;
                for(int n=0;n<24 && row==null;n++) {
                    Thread.Sleep(60);
                    row=list.FindFirst(TreeScope.Children,new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.DataItem));
                }
                if(row==null) {log.WriteLine("no data "+id); return 11;}
                object select;
                if(!row.TryGetCurrentPattern(SelectionItemPattern.Pattern,out select)) {
                    log.WriteLine("no selection "+id); return 12;
                }
                ((SelectionItemPattern)select).Select();
                log.WriteLine("selected "+id);
            }
            Thread.Sleep(250);
            var action=root.FindFirst(TreeScope.Descendants,new AndCondition(
                new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.Button),
                new OrCondition(new PropertyCondition(AutomationElement.NameProperty,"创建自定义筛选器(U)"),
                                new PropertyCondition(AutomationElement.NameProperty,"Create Custom Filter"))));
            if(action==null || !action.Current.IsEnabled) {log.WriteLine("no template command");return 13;}
            if(!ClickTool(app,main,action,log)) return 14;
            log.WriteLine("invoked");
            Thread.Sleep(520);
            IntPtr editor=IntPtr.Zero,manager=IntPtr.Zero;
            EnumWindows((h,arg)=>{
                int pid;
                if (h==main || !IsWindowVisible(h) || GetWindowThreadProcessId(h,out pid)==0 || pid!=app.Id) return true;
                var cls=new System.Text.StringBuilder(160);
                if(GetClassNameW(h,cls,cls.Capacity)==0 || !cls.ToString().StartsWith("WindowsForms10.Window.")) return true;
                log.WriteLine("form={0} owner={1} adapter={2} timing={3} enabled={4}",h,GetWindow(h,4),
                    GetPropW(h,"Macdows.WindowStyler.Adapter.v1"),GetPropW(h,"Macdows.WindowStyler.AttachTiming.v1"),IsWindowEnabled(h));
                if(GetWindow(h,4)!=main || (int)GetPropW(h,"Macdows.WindowStyler.AttachTiming.v1")!=1) return true;
                int adapter=(int)GetPropW(h,"Macdows.WindowStyler.Adapter.v1");
                if(adapter==283 && IsWindowEnabled(h)) editor=h;
                else if(adapter==301 && !IsWindowEnabled(h)) manager=h;
                var form=AutomationElement.FromHandle(h);
                foreach(AutomationElement node in form.FindAll(TreeScope.Descendants,Condition.TrueCondition)) {
                    var c=node.Current;
                    if(c.NativeWindowHandle!=0 && c.AutomationId.Length>0)
                        log.WriteLine("control={0} role={1} enabled={2}",c.AutomationId,c.ControlType.ProgrammaticName,c.IsEnabled);
                }
                return true;
            },IntPtr.Zero);
            if(editor==IntPtr.Zero || manager==IntPtr.Zero || IsWindowEnabled(main)) return 15;
            var dialog=AutomationElement.FromHandle(editor);
            var tree=Named(dialog,"treeView");
            var tools=Named(dialog,"toolStrip1");
            var grid=Named(dialog,"logicGrid");
            var lights=Named(dialog,"MacdowsTitleLights");
            if(tree==null || tools==null || grid==null || lights==null || !tools.Current.IsEnabled ||
                !tree.Current.IsEnabled || !grid.Current.IsEnabled) return 16;
            if(!PostMessageW(editor,0x31a,IntPtr.Zero,IntPtr.Zero)) return 17;
            Thread.Sleep(180);
            if(!Automation.Compare(lights,Named(dialog,"MacdowsTitleLights")) ||
               !Automation.Compare(tools,Named(dialog,"toolStrip1")) || !Automation.Compare(tree,Named(dialog,"treeView")) ||
               !Automation.Compare(grid,Named(dialog,"logicGrid"))) return 18;
            var buttons=lights.FindAll(TreeScope.Children,new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.Button));
            if(buttons.Count!=1 || buttons[0].Current.Name!="Close window" || !buttons[0].Current.IsEnabled) return 19;
            log.WriteLine("PASS template theme, tree, grid, separate toolbar and single red");
            if(close) {
                if(!ClickTool(app,editor,buttons[0],log,"MacdowsTitleLights")) return 20;
                Thread.Sleep(380);
                log.WriteLine("after red editorVisible={0} managerEnabled={1} mainEnabled={2}",
                    IsWindowVisible(editor),IsWindowEnabled(manager),IsWindowEnabled(main));
                if(IsWindowVisible(editor) || !IsWindowEnabled(manager) || IsWindowEnabled(main)) return 21;
                log.WriteLine("PASS red returned to manager");
            }
        }
        app.WaitForExit();
        return app.ExitCode;
    }
}
