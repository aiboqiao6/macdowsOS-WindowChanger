// Inspect only the empty layout-lab solution and its synthetic Ribbon resource.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Automation;

static partial class CheckFloating {
    static bool resourceEditor;
    [DllImport("user32")] static extern bool EnumChildWindows(IntPtr parent, Visitor visit, IntPtr data);
    [DllImport("user32")] static extern IntPtr GetParent(IntPtr hwnd);

    static string WindowClass(IntPtr w) {
        var name = new StringBuilder(256);
        GetClassNameW(w, name, name.Capacity);
        return name.ToString();
    }

    static List<IntPtr> ResourceChildren(IntPtr parent) {
        var children = new List<IntPtr>();
        EnumChildWindows(parent, delegate(IntPtr w, IntPtr unused) {
            if (SameProcess(w,ide) && IsWindowVisible(w)) children.Add(w);
            return true;
        },Zero);
        return children;
    }

    static void ResourceWindows(string phase, IEnumerable<IntPtr> windows) {
        foreach(var w in windows) {
            string cls=WindowClass(w);
            Log(String.Format("{0} window={1} class={2} parent={3} style={4:X8} ex={5:X8}",
                phase,w,cls,GetParent(w),GetWindowLongW(w,-16),GetWindowLongW(w,-20)));
        }
    }

    static int ListCall(IntPtr list, uint id, int code=0) {
        IntPtr result;
        if (!SameProcess(list,ide) || WindowClass(list)!="ListBox" ||
            SendMessageTimeoutW(list, id, (IntPtr)code, Zero, 2, 2000, out result)==Zero)
            throw new Exception("Resource list unavailable");
        return result.ToInt32();
    }

    static void OpenRibbon(IntPtr list) {
        // The standalone .rc editor is an owner-drawn outline list. This
        // fixture contains one branch with a single Ribbon at its leaf.
        const uint count=0x18b, current=0x188;
        for (int depth=0;depth<4 && IsWindowVisible(list);depth++) {
            int n=ListCall(list,count);
            Require(n>0 && n<=4,"single resource outline");
            Log("resource rows="+n+" selected="+ListCall(list,current));
            // LBS_EXTENDEDSEL uses a caret and independent selection set.
            ListCall(list,0x100,0x23);
            ListCall(list,0x101,0x23);
            Log("caret="+ListCall(list,0x19f)+" selection count="+ListCall(list,0x190));
            Require(ListCall(list,0x19f)==n-1 && ListCall(list,0x187,n-1)>0,"selected sample row");
            ListCall(list,0x100,13);
            if(IsWindowVisible(list)) ListCall(list,0x101,13);
            Await("outline expanded or resource opened",3,()=>
                !IsWindowVisible(list) || ListCall(list,count)>n ||
                ResourceChildren(main).Any(w=>WindowClass(w).StartsWith("Afx:RibbonBar:")));
        }
    }

    static bool ribbonPreview, ribbonObjects, ribbonHandoff, ribbonAuto, ribbonBelow, ribbonMirror, ribbonPermissions, ribbonCollapse;
    [StructLayout(LayoutKind.Sequential)]
    struct NativeTitle {
        public uint size;
        public int left, top, right, bottom;
        [MarshalAs(UnmanagedType.ByValArray,SizeConst=6)] public uint[] state;
    }
    [DllImport("user32")] static extern bool GetTitleBarInfo(IntPtr hwnd,ref NativeTitle title);
    [DllImport("user32")] static extern bool IsWindowEnabled(IntPtr hwnd);

    [StructLayout(LayoutKind.Sequential)]
    struct WindowBounds { public int left, top, right, bottom; }
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr hwnd,out WindowBounds bounds);

    static AutomationElement PreviewButton() {
        var tools=AutomationElement.FromHandle(main).FindAll(TreeScope.Descendants,
            new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.ToolBar));
        foreach(AutomationElement tool in tools) {
            if (tool.Current.ProcessId!=ide.Id || tool.Current.IsOffscreen ||
                (tool.Current.Name!="Ribbon Editor" && tool.Current.Name!="Ribbon 编辑器")) continue;
            var buttons=tool.FindAll(TreeScope.Descendants,new OrCondition(
                new PropertyCondition(AutomationElement.NameProperty,"测试 Ribbon"),
                new PropertyCondition(AutomationElement.NameProperty,"Test Ribbon")));
            if (buttons.Count==1 && buttons[0].Current.IsEnabled && !buttons[0].Current.IsOffscreen)
                return buttons[0];
        }
        return null;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct RibbonPoint { public int x,y; }
    [DllImport("user32")] static extern bool ScreenToClient(IntPtr hwnd,ref RibbonPoint point);
    [DllImport("user32")] static extern int SetWindowLongW(IntPtr w,int index,int value);
    [DllImport("user32")] static extern bool SetWindowPos(IntPtr w,IntPtr after,int x,int y,int width,int height,uint flags);
    [DllImport("user32")] static extern int MapWindowPoints(IntPtr from,IntPtr to,ref RibbonPoint p,uint count);

    static RibbonPoint RefreshRibbon(IntPtr preview,IntPtr ribbon,bool rtl) {
        const int layoutRtl=0x00400000;
        Require(SameProcess(preview,ide) && SameProcess(ribbon,ide) && GetParent(ribbon)==preview &&
            GetWindow(preview,4)==main && !IsWindowEnabled(main),"refresh only the test preview");
        foreach (var w in rtl ? new[]{preview,ribbon} : new[]{ribbon,preview}) {
            int style=GetWindowLongW(w,-20);
            SetWindowLongW(w,-20,rtl ? style|layoutRtl : style&~layoutRtl);
            Require(((GetWindowLongW(w,-20)&layoutRtl)!=0)==rtl &&
                SetWindowPos(w,Zero,0,0,0,0,0x37),"apply preview direction without moving or resizing");
        }
        foreach (var w in new[]{preview,ribbon}) {
            IntPtr result;
            Require(SendMessageTimeoutW(w,0x31a,Zero,Zero,2,3000,out result)!=Zero,"preview theme notification");
        }
        Await("active MFC title after direction and theme change",4,()=>Query(preview,9)>0);
        WindowBounds bounds;
        Require(GetWindowRect(ribbon,out bounds),"refreshed Ribbon bounds");
        var point=new RibbonPoint {x=(int)Query(preview,16),y=(int)Query(preview,17)};
        var width=Query(preview,9);
        var items=AutomationElement.FromHandle(ribbon).FindAll(TreeScope.Descendants,Condition.TrueCondition)
            .Cast<AutomationElement>().Where(b=>b.Current.IsEnabled && !b.Current.IsOffscreen).ToArray();
        var menu=items.Single(b=>b.Current.Name=="Application menu").Current.BoundingRectangle;
        Log(String.Format("MFC refresh rtl={0} row={1}..{2} width={3} red={4},{5} menu={6}",
            rtl,bounds.left,bounds.right,width,point.x,point.y,menu));
        var info=new NativeTitle { size=(uint)Marshal.SizeOf(typeof(NativeTitle)), state=new uint[6] };
        Require(GetTitleBarInfo(preview,ref info) && (info.state[0]&0x8000)!=0 &&
            (GetWindowLongW(preview,-16)&0x00400000)==0 &&
            point.x>=bounds.left && point.x<bounds.left+width && menu.Left>=bounds.left+width &&
            items.Any(b=>b.Current.ControlType==ControlType.SplitButton) &&
            items.Any(b=>b.Current.ControlType==ControlType.TabItem && b.Current.Name=="LayoutLab"),
            "MFC refreshed red at physical left, native caption retired, original commands enabled");
        return point;
    }
    static void SendRibbonClick(IntPtr preview,IntPtr ribbon,RibbonPoint point) {
        IntPtr result;
        var screen=new IntPtr((point.y<<16)|(point.x&0xffff));
        foreach (var w in new[]{preview,ribbon})
            Require(SendMessageTimeoutW(w,0x84,Zero,screen,2,2000,out result)!=Zero && result.ToInt64()==1,
                "MFC automatic client hit");
        if (ribbonMirror) MapWindowPoints(Zero,ribbon,ref point,1);
        else Require(ScreenToClient(ribbon,ref point),"test input translated to Ribbon");
        var local=new IntPtr((point.y<<16)|(point.x&0xffff));
        foreach (uint message in new uint[]{0x200,0x201,0x202}) {
            if (!SameProcess(ribbon,ide) || GetParent(ribbon)!=preview ||
                SendMessageTimeoutW(ribbon,message,message==0x201?(IntPtr)1:Zero,local,2,2000,out result)==Zero)
                throw new InvalidOperationException("MFC trial click not delivered");
        }
    }

    static RibbonPoint SetPreviewCommands(IntPtr preview,IntPtr ribbon,int permissions) {
        const int minimize=0x20000, maximize=0x10000;
        Require(SameProcess(preview,ide) && GetWindow(preview,4)==main && GetParent(ribbon)==preview &&
            !IsWindowEnabled(main),"only change commands on the independent preview");
        var style=GetWindowLongW(preview,-16);
        SetWindowLongW(preview,-16,(style&~(minimize|maximize))|permissions);
        Require(SetWindowPos(preview,Zero,0,0,0,0,0x37) &&
            (GetWindowLongW(preview,-16)&(minimize|maximize|0x400000))==permissions,
            "refresh preview styles without restoring the original caption");
        var red=new RibbonPoint {x=(int)Query(preview,16),y=(int)Query(preview,17)};
        long yellow=Query(preview,16,1),green=Query(preview,16,2),width=Query(preview,9);
        WindowBounds bounds;
        Require(GetWindowRect(ribbon,out bounds),"preview command row bounds");
        var menu=AutomationElement.FromHandle(ribbon).FindAll(TreeScope.Descendants,Condition.TrueCondition)
            .Cast<AutomationElement>().Single(b=>b.Current.Name=="Application menu" && b.Current.IsEnabled);
        Log(String.Format("MFC permissions={0:X} row={1} width={2} centers={3},{4},{5} menu={6}",
            permissions,bounds.left,width,red.x,yellow,green,menu.Current.BoundingRectangle.Left));
        Require(Query(preview,7)==0 && red.x>=bounds.left && red.x<bounds.left+width &&
            ((permissions&minimize)!=0 ? yellow>red.x : yellow==0) &&
            ((permissions&maximize)!=0 ? green>Math.Max(red.x,yellow) : green==0) &&
            menu.Current.BoundingRectangle.Left>=bounds.left+width,
            "MFC lights follow current permissions before the application menu");
        return red;
    }

    static void ExercisePreviewCommands(IntPtr preview,IntPtr ribbon) {
        bool mainZoom=IsZoomed(main);
        SetPreviewCommands(preview,ribbon,0x30000);
        foreach(bool zoom in new[]{true,false}) {
            var green=new RibbonPoint {x=(int)Query(preview,16,2),y=(int)Query(preview,17,2)};
            SendRibbonClick(preview,ribbon,green);
            Await(zoom?"MFC preview maximized":"MFC preview restored",4,
                ()=>IsZoomed(preview)==zoom && IsZoomed(main)==mainZoom && Query(preview,9)>0);
        }
        SetPreviewCommands(preview,ribbon,0x20000);
        var yellow=new RibbonPoint {x=(int)Query(preview,16,1),y=(int)Query(preview,17,1)};
        SendRibbonClick(preview,ribbon,yellow);
        Await("MFC preview minimized",4,()=>IsIconic(preview) && !IsIconic(main));
        ShowWindowAsync(preview,9);
        Await("MFC preview returned without maximizing",4,()=>!IsIconic(preview) && !IsZoomed(preview) &&
            Query(preview,9)>0 && !IsWindowEnabled(main));
    }

    [DllImport("user32")] static extern uint GetDoubleClickTime();

    // Test input uses the tab exposed by the real preview. The adapter
    // receives no placement data from the inspection process.
    static RibbonPoint ExerciseCollapse(IntPtr preview,IntPtr ribbon,bool leaveCollapsed) {
        var lease=GetPropW(preview,Prop+"OwnerLease.v1");
        Func<AutomationElement[]> tools=()=>AutomationElement.FromHandle(ribbon)
            .FindAll(TreeScope.Descendants,Condition.TrueCondition).Cast<AutomationElement>()
            .Where(b=>b.Current.IsEnabled && !b.Current.IsOffscreen).ToArray();
        Func<int> height=()=>{
            WindowBounds r;
            Require(GetWindowRect(ribbon,out r),"preview Ribbon bounds");
            return r.bottom-r.top;
        };
        Action<bool> tap=twice=>{
            if (twice) System.Threading.Thread.Sleep((int)GetDoubleClickTime()+60);
            var tab=tools().Single(b=>b.Current.ControlType==ControlType.TabItem && b.Current.Name=="LayoutLab");
            var r=tab.Current.BoundingRectangle;
            var p=new RibbonPoint {x=(int)(r.Left+r.Width/2),y=(int)(r.Top+r.Height/2)};
            Require(!r.IsEmpty && SameProcess(ribbon,ide) && GetParent(ribbon)==preview &&
                ScreenToClient(ribbon,ref p),"original preview category");
            var point=new IntPtr((p.y<<16)|(p.x&0xffff));
            foreach (uint msg in new uint[]{0x200,twice?0x203u:0x201u,0x202}) {
                IntPtr result;
                Require(SendMessageTimeoutW(ribbon,msg,msg==0x200 || msg==0x202?Zero:(IntPtr)1,
                    point,2,2500,out result)!=Zero,"category input delivered");
            }
        };
        Func<string,RibbonPoint> verify=stage=>{
            var point=new RibbonPoint {x=(int)Query(preview,16),y=(int)Query(preview,17)};
            WindowBounds bounds;
            var commands=tools();
            var menu=commands.Single(b=>b.Current.Name=="Application menu").Current.BoundingRectangle;
            var width=Query(preview,9);
            var info=new NativeTitle {size=(uint)Marshal.SizeOf(typeof(NativeTitle)),state=new uint[6]};
            Require(GetWindowRect(ribbon,out bounds) && GetTitleBarInfo(preview,ref info) &&
                (info.state[0]&0x8000)!=0 && (GetWindowLongW(preview,-16)&0x00400000)==0 &&
                GetPropW(preview,Prop+"OwnerLease.v1")==lease && !IsWindowEnabled(main) &&
                Query(preview,7)==0 && width>0 && point.x>=bounds.left && point.x<bounds.left+width &&
                menu.Left>=bounds.left+width && commands.Any(b=>b.Current.ControlType==ControlType.SplitButton) &&
                commands.Any(b=>b.Current.ControlType==ControlType.TabItem && b.Current.Name=="LayoutLab"),
                "preview title retained after "+stage);
            Log("MFC category "+stage+" height="+height()+" left="+bounds.left+" red="+point.x+" menu="+menu.Left);
            return point;
        };
        int expanded=height();
        tap(true);
        Await("original Ribbon collapsed",4,()=>height()<expanded);
        var red=verify("collapsed");
        if (leaveCollapsed) return red;
        var before=new HashSet<IntPtr>(OwnWindows(ide).Where(IsWindowVisible));
        tap(false);
        IntPtr popup=Zero;
        Await("floating category opened",3,()=>{
            popup=OwnWindows(ide).FirstOrDefault(w=>IsWindowVisible(w) && !before.Contains(w) &&
                WindowClass(w).StartsWith("Afx:",StringComparison.OrdinalIgnoreCase) &&
                (GetWindow(w,4)==preview || GetWindow(w,4)==ribbon));
            return popup!=Zero;
        });
        Log("MFC floating category="+WindowClass(popup));
        Require(SameProcess(popup,ide) && GetPropW(popup,Prop+"Adapter.v1")==Zero &&
            PostMessageW(popup,0x10,Zero,Zero),"close only the original category popup");
        Await("popup returned",3,()=>!IsWindowVisible(popup) && IsWindowEnabled(preview));
        verify("popup-return");
        tap(true);
        Await("original Ribbon expanded",4,()=>height()==expanded);
        return verify("expanded");
    }

    static void AutomaticRibbon(IntPtr preview,IntPtr ribbon,IntPtr lease,long start,bool stop) {
        try {
            Await("MFC automatic owner and slot",5,()=>GetPropW(preview,Prop+"Adapter.v1").ToInt64()==298 &&
                GetPropW(preview,Prop+"OwnerLease.v1")!=Zero && Query(preview,9)>0);
        } catch (TimeoutException) {
            Explain(preview,start);
            throw;
        }
        var host=GetPropW(preview,Prop+"Owner.v1");
        var timing=GetPropW(preview,Prop+"AttachTiming.v1").ToInt64();
        var sync=GetPropW(preview,Prop+"Startup.Synchronous.v1").ToInt64();
        Require(timing==1 && sync!=0,"MFC automatic synchronous startup");
        var left=Query(preview,7);
        var width=Query(preview,9);
        var height=Query(preview,10);
        var point=new RibbonPoint {x=(int)Query(preview,16),y=(int)Query(preview,17)};
        WindowBounds bounds;
        Require(GetWindowRect(ribbon,out bounds) && SameProcess(preview,ide) && GetWindow(preview,4)==main &&
            !IsWindowEnabled(main) && IsWindowEnabled(preview) && GetParent(ribbon)==preview &&
            host!=Zero && (host==owner || GetPropW(host,Prop+"Host.Parent.v2")==owner) &&
            GetPropW(main,Prop+"Owner.v1")==lease,"MFC automatic independent preview and main leases");
        var info=new NativeTitle { size=(uint)Marshal.SizeOf(typeof(NativeTitle)), state=new uint[6] };
        Require(GetTitleBarInfo(preview,ref info) && (info.state[0]&0x8000)!=0 &&
            (GetWindowLongW(preview,-16)&0x00400000)==0,"MFC automatic native caption retired");
        var commands=AutomationElement.FromHandle(ribbon).FindAll(TreeScope.Descendants,Condition.TrueCondition)
            .Cast<AutomationElement>().Where(b=>b.Current.IsEnabled && !b.Current.IsOffscreen).ToArray();
        var menu=commands.Single(b=>b.Current.Name=="Application menu").Current.BoundingRectangle;
        Log(String.Format("MFC automatic adapter={0} timing={1} synchronous={2} rowLeft={3} slot={4}+{5}x{6} menu={7} red={8},{9}",
            Query(preview,6),timing,sync,bounds.left,left,width,height,menu,point.x,point.y));
        if (ribbonBelow) {
            var lower=commands.Single(b=>b.Current.ControlType==ControlType.SplitButton).Current.BoundingRectangle;
            Log("MFC lower Quick Access command="+lower);
            Require(!lower.IsEmpty && lower.Top>=menu.Bottom,"Quick Access below application menu");
        }
        Require(left==0 && width>0 && height>0 && menu.Left>=bounds.left+width &&
            point.x>=bounds.left && point.x<bounds.left+width &&
            commands.Any(b=>b.Current.ControlType==ControlType.SplitButton) &&
            commands.Any(b=>b.Current.ControlType==ControlType.TabItem && b.Current.Name=="LayoutLab"),
            "MFC automatic red precedes menu, original toolbar and category available");
        if (ribbonCollapse) point=ExerciseCollapse(preview,ribbon,stop);
        if (ribbonPermissions) {
            if (!stop) ExercisePreviewCommands(preview,ribbon);
            point=SetPreviewCommands(preview,ribbon,stop?0x10000:0);
        }
        if (ribbonMirror) {
            point=RefreshRibbon(preview,ribbon,true);
            if (stop) point=RefreshRibbon(preview,ribbon,false);
        }
        if (stop) {
            Shutdown();
            Await("MFC automatic active preview restored on controller shutdown",4,()=>
                GetPropW(preview,Prop+"Owner.v1")==Zero && GetPropW(preview,Prop+"Adapter.v1")==Zero &&
                GetPropW(preview,Prop+"OwnerLease.v1")==Zero && GetTitleBarInfo(preview,ref info) &&
                (info.state[0]&0x8000)==0 && (info.state[5]&0x8001)==0);
            var original=AutomationElement.FromHandle(ribbon).FindAll(TreeScope.Descendants,Condition.TrueCondition)
                .Cast<AutomationElement>().Single(b=>b.Current.Name=="Application menu");
            Require(original.Current.BoundingRectangle.Left==bounds.left,"MFC automatic release restores application menu");
            if (ribbonPermissions) Require((GetWindowLongW(preview,-16)&0x30000)==0x10000,
                "restored MFC title keeps the latest maximize-only permission");
            Require(PostMessageW(preview,0x10,Zero,Zero),"close restored test preview");
        } else {
            SendRibbonClick(preview,ribbon,point);
        }
        Await(stop?"released preview closed":"MFC automatic red returned to original designer",5,
            ()=>!IsWindowVisible(preview) && IsWindowEnabled(main));
    }

    static void PreviewRibbon(bool stop=false) {
        AutomationElement command=null;
        Await("enabled Test Ribbon command in the editor toolbar",6,()=>(command=PreviewButton())!=null);
        var before=new HashSet<IntPtr>(OwnWindows(ide).Where(IsWindowVisible));
        var preview=Zero;
        var start=Query(owner,11);
        var lease=GetPropW(main,Prop+"Owner.v1");
        try {
            Invoke(command);
            Await("distinct MFC preview frame",8,delegate {
                preview=OwnWindows(ide).SingleOrDefault(w=>!before.Contains(w) && IsWindowVisible(w) &&
                    ResourceChildren(w).Any(c=>WindowClass(c).StartsWith("Afx:RibbonBar:")));
                return preview!=Zero;
            });
            var children=ResourceChildren(preview);
            ResourceWindows("preview",new[]{preview});
            ResourceWindows("preview child",children);
            var info=new NativeTitle { size=(uint)Marshal.SizeOf(typeof(NativeTitle)), state=new uint[6] };
            bool hasTitle=GetTitleBarInfo(preview,ref info);
            Log(String.Format("preview owner={0} main={1} mainEnabled={2} frameEnabled={3} title={4} roles={5} adapter={6}",
                GetWindow(preview,4),main,IsWindowEnabled(main),IsWindowEnabled(preview),hasTitle,
                String.Join(",",info.state.Select(n=>n.ToString("X"))),GetPropW(preview,Prop+"Adapter.v1")));
            var ribbon=children.Single(c=>WindowClass(c).StartsWith("Afx:RibbonBar:"));
            if (ribbonAuto) {
                AutomaticRibbon(preview,ribbon,lease,start,stop);
                return;
            }
            WindowBounds ribbonBounds;
            Require(GetWindowRect(ribbon,out ribbonBounds) && hasTitle && info.bottom>info.top,"native title and Ribbon extents");
            Require(GetWindow(preview,4)==main && !IsWindowEnabled(main) && IsWindowEnabled(preview) &&
                GetParent(ribbon)==preview && GetPropW(preview,Prop+"Adapter.v1")==Zero &&
                GetPropW(main,Prop+"Owner.v1")==lease,"separate owned preview keeps the parent title lease");
            Log(String.Format("native title y={0}..{1} Ribbon y={2}..{3} verticalOverlap={4}",
                info.top,info.bottom,ribbonBounds.top,ribbonBounds.bottom,
                info.top<ribbonBounds.bottom && ribbonBounds.top<info.bottom));
            var root=AutomationElement.FromHandle(preview);
            var title=root.FindFirst(TreeScope.Children,new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.TitleBar));
            var controls=title==null ? new AutomationElement[0] : title.FindAll(TreeScope.Descendants,
                new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.Button)).Cast<AutomationElement>()
                .Where(b=>b.Current.IsEnabled && !b.Current.IsOffscreen).ToArray();
            Require(controls.Length==1 && (controls[0].Current.Name=="关闭" || controls[0].Current.Name=="Close") &&
                (info.state[5]&0x8001)==0 && (info.state[2]&0x8000)!=0 && (info.state[3]&0x8000)!=0,
                "single original close on the system title");
            var content=root.FindAll(TreeScope.Descendants,Condition.TrueCondition);
            foreach(AutomationElement item in content.Cast<AutomationElement>().Take(48)) {
                if (item.Current.ProcessId!=ide.Id) continue;
                Log("preview UIA "+item.Current.ControlType.ProgrammaticName+" name="+item.Current.Name+
                    " class="+item.Current.ClassName+" enabled="+item.Current.IsEnabled+" hidden="+item.Current.IsOffscreen+
                    " rect="+item.Current.BoundingRectangle);
            }
            var actions=AutomationElement.FromHandle(ribbon).FindAll(TreeScope.Descendants,Condition.TrueCondition)
                .Cast<AutomationElement>().Where(b=>b.Current.IsEnabled && !b.Current.IsOffscreen).ToArray();
            Require(actions.Any(b=>b.Current.ControlType==ControlType.SplitButton) &&
                actions.Any(b=>b.Current.ControlType==ControlType.TabItem && b.Current.Name=="LayoutLab"),
                "original Quick Access command and sample category belong to Ribbon");
            if (ribbonObjects) {
                var query=RegisterWindowMessageW("WindowChanger.Test.Ribbon." + themeToken);
                IntPtr reply;
                Require(query!=0 && SendMessageTimeoutW(main,query,ribbon,Zero,2,4000,out reply)!=Zero &&
                    (reply==(IntPtr)1 || reply==(IntPtr)2),"MFC objects queried on the preview UI thread");
            }
            if (ribbonHandoff) {
                uint query=RegisterWindowMessageW("WindowChanger.Test.Ribbon." + themeToken);
                Action<int> apply=delegate(int action) {
                    IntPtr reply;
                    Require(SameProcess(preview,ide) && GetParent(ribbon)==preview && GetWindow(preview,4)==main &&
                        SendMessageTimeoutW(main,query,ribbon,(IntPtr)action,2,5000,out reply)!=Zero &&
                        reply==(IntPtr)(10+action),"MFC live phase " + action);
                };
                apply(1);
                Require(GetTitleBarInfo(preview,ref info) && (info.state[0]&0x8000)!=0,
                    "MFC live old title invisible");
                var kept=AutomationElement.FromHandle(ribbon).FindAll(TreeScope.Descendants,Condition.TrueCondition)
                    .Cast<AutomationElement>().Where(b=>b.Current.IsEnabled && !b.Current.IsOffscreen).ToArray();
                Require(kept.Any(b=>b.Current.ControlType==ControlType.SplitButton) &&
                    kept.Any(b=>b.Current.ControlType==ControlType.TabItem && b.Current.Name=="LayoutLab") &&
                    kept.Any(b=>b.Current.Name=="Application menu"),"MFC live original commands still exposed");
                apply(2);
                Require(GetTitleBarInfo(preview,ref info) && (info.state[0]&0x8000)==0 && (info.state[5]&0x8001)==0,
                    "MFC live original close restored");
                apply(1);
                apply(3);
            } else Invoke(controls[0]);
            Await((ribbonHandoff?"MFC live red":"original preview close")+" returns control to parent",5,
                ()=>!IsWindowVisible(preview) && IsWindowEnabled(main));
        } finally {
            if (preview!=Zero && SameProcess(preview,ide) && IsWindowVisible(preview)) {
                Require(PostMessageW(preview,0x10,Zero,Zero),"close only the test preview");
                Await("preview dismissed",5,()=>!IsWindowVisible(preview) && IsWindowEnabled(main));
            }
        }
    }

    static void CheckResourceEditor() {
        Await("IDE owns its title",8,()=>Managed(main));
        var lease=GetPropW(main,Prop+"Owner.v1");
        var path=Path.GetFullPath("LayoutLab.rc");
        var ribbon=Path.GetFullPath("LayoutLab.mfcribbon-ms");
        File.WriteAllText(ribbon,"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\r\n"+
            "<AFX_RIBBON><HEADER><VERSION>1</VERSION></HEADER><RIBBON_BAR>"+
            "<ELEMENT_NAME>RibbonBar</ELEMENT_NAME>"+
            (ribbonBelow ? "<QAT_ELEMENTS><ELEMENT_NAME>QAT</ELEMENT_NAME><QAT_TOP>FALSE</QAT_TOP></QAT_ELEMENTS>" : "")+
            "<CATEGORIES><CATEGORY>"+
            "<ELEMENT_NAME>Category</ELEMENT_NAME><NAME>LayoutLab</NAME>"+
            "</CATEGORY></CATEGORIES></RIBBON_BAR></AFX_RIBBON>\r\n");
        File.WriteAllText(path,"#define RT_RIBBON_XML 28\r\n#define IDR_LAYOUTLAB 173\r\n"+
            "LANGUAGE 9, 1\r\nIDR_LAYOUTLAB RT_RIBBON_XML \"LayoutLab.mfcribbon-ms\"\r\n");
        var before=new HashSet<IntPtr>(ResourceChildren(main));
        try {
            var doc=automation.ItemOperations.OpenFile(path,EnvDTE.Constants.vsViewKindPrimary);
            if(doc!=null) doc.Activate();
            Await("resource module loaded",12, delegate {
                ide.Refresh();
                return ide.Modules.Cast<ProcessModule>().Any(m=>m.ModuleName.Equals("resedit.dll",StringComparison.OrdinalIgnoreCase));
            });
            var tree=Zero;
            Await("new resource outline",8,delegate {
                tree=ResourceChildren(main).SingleOrDefault(w=>!before.Contains(w) && WindowClass(w)=="ListBox" && WindowClass(GetParent(w)).StartsWith("Afx:"));
                return tree!=Zero;
            });
            ResourceWindows("resource",ResourceChildren(main).Where(w=>!before.Contains(w)));
            OpenRibbon(tree);
            var bar=Zero;
            Await("resource editor child visible",8,delegate {
                if (IsWindowVisible(tree)) return false;
                bar=ResourceChildren(main).SingleOrDefault(w=>!before.Contains(w) && IsWindowVisible(w) &&
                    WindowClass(w).StartsWith("Afx:RibbonBar:",StringComparison.OrdinalIgnoreCase));
                return bar!=Zero;
            });
            ResourceWindows("designer",ResourceChildren(main).Where(w=>!before.Contains(w)));
            int levels=0;
            for (var w=bar; w!=main; w=GetParent(w)) {
                Require(++levels<=10 && SameProcess(w,ide) && (GetWindowLongW(w,-16) & 0x40C00000)==0x40000000
                    && GetPropW(w,Prop+"Owner.v1")==Zero && GetPropW(w,Prop+"Adapter.v1")==Zero,
                    "child without caption or title lease at level "+levels);
            }
            if (ribbonPreview) {
                if (!ribbonAuto) {
                    IntPtr paused;
                    Require(Query(owner,6)==1 && SendMessageTimeoutW(owner,0x111,(IntPtr)108,Zero,2,3000,out paused)!=Zero &&
                        Query(owner,6)==0 && Managed(main),"pause automatic discovery for baseline or explicit host tests");
                }
                PreviewRibbon();
            }
            else foreach(EnvDTE.Command command in automation.Commands) {
                try {
                    string name=command.Name;
                    if (!String.IsNullOrEmpty(name) && (name.IndexOf("Ribbon",StringComparison.OrdinalIgnoreCase)>=0 ||
                            name.EndsWith(".TestDialog") || name.EndsWith(".TestResource")))
                        Log("command="+name+" available="+command.IsAvailable);
                } catch(COMException) {}
            }
            Report(main);
            Require(Managed(main) && GetPropW(main,Prop+"Owner.v1")==lease,"designer keeps IDE title");
            int style=GetWindowLongW(bar,-16);
            var parent=GetParent(bar);
            if (ribbonAuto) PreviewRibbon(true);
            Shutdown();
            Require(GetPropW(main,Prop+"Owner.v1")==Zero && SameProcess(bar,ide) && IsWindowVisible(bar)
                && GetWindowLongW(bar,-16)==style && GetParent(bar)==parent,"detach keeps original designer");
            Require(SameProcess(main,ide) && Wpf(main),"installed resource editor");
        } finally {
            if (!ide.HasExited && SameProcess(main,ide)) {
                ResourceWindows("final",OwnWindows(ide).Where(IsWindowVisible));
                ResourceWindows("children",ResourceChildren(main).Where(w=>!before.Contains(w)));
                for(int i=automation.Documents.Count;i>0;i--) {
                    var d=automation.Documents.Item(i);
                    if(String.Equals(d.FullName,path,StringComparison.OrdinalIgnoreCase) ||
                        String.Equals(d.FullName,ribbon,StringComparison.OrdinalIgnoreCase))
                        d.Close(EnvDTE.vsSaveChanges.vsSaveChangesNo);
                }
            }
        }
    }
}
