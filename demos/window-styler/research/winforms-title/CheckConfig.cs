using System;
using System.Diagnostics;
using System.Windows.Automation;
using System.Runtime.InteropServices;
partial class CheckDocument
{
    [DllImport("user32")] static extern bool PostMessageW(IntPtr h,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32")] static extern uint GetMenuItemID(IntPtr menu,int index);
    [DllImport("user32")] static extern bool IsWindowEnabled(IntPtr h);
#if SERVICE_OPTIONS
    [DllImport("user32")] static extern IntPtr GetWindow(IntPtr h,uint how);
#endif
    static bool FrameReady(Process p,IntPtr h,int buttons){
        var menu=GetMenu(h);
        Console.WriteLine("adapter={0} timing={1} width={2} first={3:X} style={4:X}",GetPropW(h,Prop+"Adapter.v1"),
            GetPropW(h,Prop+"AttachTiming.v1"),Send(p,h,Diag,9,0),GetMenuItemID(menu,0),GetWindowLongW(h,-16));
        if(menu==Zero || Send(p,h,Diag,9,0)<=0 || Send(p,h,Diag,12,0)!=0 || Send(p,h,Diag,15,0)!=0 ||
            (GetWindowLongW(h,-16)&0xc00000)!=0x800000) return false;
        for(int i=0;i<buttons;i++) if(GetMenuItemID(menu,i)!=0xefa0+i)return false;
        return GetMenuItemID(menu,buttons)==0xefa3;
    }
    static AutomationElement ById(AutomationElement parent,string id){
        return parent.FindFirst(TreeScope.Descendants,new PropertyCondition(AutomationElement.AutomationIdProperty,id));
    }
#if MANIFEST_PREFERENCES || SERVICE_OPTIONS
    [DllImport("user32")] static extern IntPtr GetWindowDpiAwarenessContext(IntPtr h);
    [DllImport("user32")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr context);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h,System.Text.StringBuilder text,int max);
#endif
    static void TestConfig(Process p,ref IntPtr main,Process controller,IntPtr control){
        var root=Zero;
        Check(Until(()=> (root=Find(p,Zero,h=>IsWindowVisible(h) && TypeOf(h).StartsWith("WindowsForms10.Window.")))!=Zero),"editor visible");
        main=root;
        Console.OutputEncoding=System.Text.Encoding.UTF8;
        var ui=AutomationElement.FromHandle(root);
#if SERVICE_OPTIONS
        var menu=ById(ui,"menuStrip");
        var split=ById(ui,"splitContainer");
        var tree=ById(ui,"serviceTreeView");
        var tabs=ById(ui,"serviceTabControl");
        Check(menu!=null && split!=null && tabs!=null && tree!=null,"split view with service tree and tab page");
        var tabWindow=(IntPtr)tabs.Current.NativeWindowHandle;
        var treeWindow=(IntPtr)tree.Current.NativeWindowHandle;
        Check(Send(p,tabWindow,0x1304,0,0)==1 && Send(p,treeWindow,0x1105,0,0)==1,"blank start page and empty service root");
        Func<bool> ready=()=>GetPropW(root,Prop+"Adapter.v1").ToInt64()==283 &&
            Send(p,root,Diag,9,0)>0 && GetPropW(root,Prop+"AttachTiming.v1").ToInt64()==1 &&
            (GetWindowLongW(root,-16)&0xc00000)==0x800000;
        bool attached=ready();
        Console.WriteLine("frame adapter={0} timing={1} width={2}",GetPropW(root,Prop+"Adapter.v1"),
            GetPropW(root,Prop+"AttachTiming.v1"),Send(p,root,Diag,9,0));
        if(!attached) {
            Print(root);
            Find(p,root,h=>{if(GetParent(h)==root) Print(h);return false;});
        }
#if SERVICE_PROMPT
        const string menuName="文件(F)", optionName="添加服务(A)...";
        const char mnemonic='a';
#else
        const string menuName="工具(T)", optionName="选项(O)...";
        const char mnemonic='o';
#endif
        var tools=menu.FindFirst(TreeScope.Children,new PropertyCondition(AutomationElement.NameProperty,menuName));
        Check(tools!=null,"application menu available");
        object pattern;
        if(tools.TryGetCurrentPattern(ExpandCollapsePattern.Pattern,out pattern))
            ((ExpandCollapsePattern)pattern).Expand();
        else ((InvokePattern)tools.GetCurrentPattern(InvokePattern.Pattern)).Invoke();
        var options=menu.FindFirst(TreeScope.Descendants,new PropertyCondition(AutomationElement.NameProperty,optionName));
        Check(options!=null,"original menu command");
        // Invoke on this legacy provider can block while the dropdown is open.
        // Deliver the original mnemonic only to the verified popup in this process.
        var popup=Find(p,Zero,h=>IsWindowVisible(h) && GetWindow(h,4)==root &&
            TypeOf(h).StartsWith("WindowsForms10.Window.808.") && (GetWindowLongW(h,-16)&0x800000)==0);
        Check(popup!=Zero && options.Current.IsEnabled && PostMessageW(popup,0x102,(IntPtr)mnemonic,(IntPtr)1),
            "menu mnemonic submitted");
        IntPtr dlg=Zero;
        bool visible=Until(()=> (dlg=Find(p,Zero,h=>h!=root && IsWindowVisible(h) && GetWindow(h,4)==root &&
            (GetWindowLongW(h,-16)&0x800000)!=0 && TypeOf(h).StartsWith("WindowsForms10.Window.")))!=Zero);
        if(!visible) {
            Find(p,Zero,h=>{if(IsWindowVisible(h)) Print(h);return false;});
        }
        Check(visible,"owned service dialog");
        var caption=GetMenu(dlg);
        bool modal=FrameReady(p,dlg,1) && GetPropW(dlg,Prop+"AttachTiming.v1").ToInt64()==1;
        if(!modal) {
            Print(dlg);
            Find(p,dlg,h=>{Print(h);return false;});
        }
        var form=AutomationElement.FromHandle(dlg);
#if SERVICE_PROMPT
        var input=ById(form,"inputBox");
        var cancel=ById(form,"cancelButton");
        var ok=ById(form,"okButton");
        Check(!IsWindowEnabled(root) && input!=null && cancel!=null && ok!=null &&
              cancel.Current.IsEnabled && attached && modal,"prompt first show, controls and owner");
        var combo=(IntPtr)input.Current.NativeWindowHandle;
        Check(Own(p,combo) && GetParent(combo)==dlg && TypeOf(combo).StartsWith("WindowsForms10.COMBOBOX."),
              "native editable dropdown");
        var initial=ok.Current.IsEnabled;
        Action select=()=>{
            Send(p,dlg,0x211,0,0);
            Send(p,dlg,0x11f,unchecked((int)0x8000efa0),caption.ToInt32());
        };
        Action release=()=>{
            Check(Own(p,dlg) && GetMenu(dlg)==caption &&
                PostMessageW(dlg,0x11f,(IntPtr)unchecked((int)0x8000efa0),caption) &&
                PostMessageW(dlg,0x11f,(IntPtr)unchecked((int)0xffff0000),Zero) &&
                PostMessageW(dlg,0x212,Zero,Zero) && PostMessageW(dlg,0x111,(IntPtr)0xefa0,Zero),
                "dispatch selected red");
        };
        select();
        Send(p,combo,0x14f,1,0);
        Check(Send(p,combo,0x157,0,0)==1,"original list opened");
        Send(p,combo,0x14f,0,0);
        Check(Send(p,combo,0x157,0,0)==0,"original list dismissed");
        release();
        System.Threading.Thread.Sleep(240);
        Check(IsWindowVisible(dlg) && !IsWindowEnabled(root),"old close cancelled after dropdown");
        Send(p,dlg,0x31a,0,0);
        Check(FrameReady(p,dlg,1) && GetMenu(dlg)==caption && IsWindowEnabled(combo) &&
              ok.Current.IsEnabled==initial && cancel.Current.IsEnabled,"theme preserves prompt and commands");
        select();
        release();
        Check(Until(()=>!IsWindowVisible(dlg) && IsWindowEnabled(root)) && ready() &&
            Send(p,treeWindow,0x1105,0,0)==1 && Send(p,tabWindow,0x1304,0,0)==1,
            "new red cancels prompt without adding a service");
#else
        var checkbox=ById(form,"regenerateConfigCheckBox");
        var cancel=ById(form,"cancelButton");
        Check(!IsWindowEnabled(root) && checkbox!=null && cancel!=null && cancel.Current.Name=="取消","modal controls");
        var toggle=(TogglePattern)checkbox.GetCurrentPattern(TogglePattern.Pattern);
        var original=toggle.Current.ToggleState;
        Send(p,dlg,0x31a,0,0);
        Check(toggle.Current.ToggleState==original && cancel.Current.IsEnabled,"unchanged checkbox and enabled Cancel");
        bool refresh=caption==GetMenu(dlg) && FrameReady(p,dlg,1);
        ((InvokePattern)cancel.GetCurrentPattern(InvokePattern.Pattern)).Invoke();
        Check(Until(()=>!IsWindowVisible(dlg) && IsWindowEnabled(root)),"Cancel returns to owner");
        Check(attached && modal && refresh,"first-show frame, single red and theme");
        Check(Send(p,root,0x31a,0,0)==0 && ready(),"main theme refresh");
        var previous=SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(root));
        try {
            ClickDocked(p,root,2);
            Check(Until(()=>IsZoomed(root) && ready()),"green maximizes split view");
            ClickDocked(p,root,2);
            Check(Until(()=>!IsZoomed(root) && ready()) && Send(p,tabWindow,0x1304,0,0)==1 &&
                Send(p,treeWindow,0x1105,0,0)==1,"green restores original page and tree");
        } finally { SetThreadDpiAwarenessContext(previous); }
#endif
        Check(Send(controller,control,0x111,105,0)==0 && Until(()=>GetPropW(root,Prop+"Owner.v1")==Zero &&
            (GetWindowLongW(root,-16)&0xc00000)==0xc00000) && GetMenu(root)==Zero && ById(ui,"menuStrip")!=null &&
            Send(p,tabWindow,0x1304,0,0)==1 && Send(p,treeWindow,0x1105,0,0)==1,"restore keeps menu and original split view");
#elif MANIFEST_PREFERENCES
        var menu=ById(ui,"menuMain");
        Check(menu!=null,"original application menu");
        Check(GetPropW(root,Prop+"Adapter.v1").ToInt64()==283 && Send(p,root,Diag,9,0)>0 && GetPropW(root,Prop+"AttachTiming.v1").ToInt64()==1,"tabbed frame first show");
        var file=menu.FindFirst(TreeScope.Children,new PropertyCondition(AutomationElement.NameProperty,"文件(F)"));
        ((ExpandCollapsePattern)file.GetCurrentPattern(ExpandCollapsePattern.Pattern)).Expand();
        var prefs=menu.FindFirst(TreeScope.Descendants,new PropertyCondition(AutomationElement.NameProperty,"首选项(P)..."));
        Check(prefs!=null,"preferences command");
        // The native menu handler waits for ShowDialog to return.
        var invoke=(InvokePattern)prefs.GetCurrentPattern(InvokePattern.Pattern);
        var opened=System.Threading.Tasks.Task.Factory.StartNew(()=>invoke.Invoke());
        IntPtr dlg=Zero;
        Check(Until(()=> (dlg=Find(p,Zero,h=>h!=root && IsWindowVisible(h) && (GetWindowLongW(h,-16)&0x800000)!=0 && TypeOf(h).StartsWith("WindowsForms10.Window.")))!=Zero),"preferences visible");
        var caption=GetMenu(dlg);
        Check(FrameReady(p,dlg,1) && GetPropW(dlg,Prop+"AttachTiming.v1").ToInt64()==1,"preferences single red on first show");
        var button=Find(p,dlg,h=>{
            if(GetParent(h)!=dlg || !TypeOf(h).StartsWith("WindowsForms10.BUTTON."))return false;
            var label=new System.Text.StringBuilder(64);
            GetWindowTextW(h,label,label.Capacity);
            return label.ToString()=="取消";
        });
        Check(!IsWindowEnabled(root) && Find(p,dlg,h=>TypeOf(h).StartsWith("WindowsForms10.COMBOBOX."))!=Zero,"modal controls");
        Send(p,dlg,0x31a,0,0);
        Check(caption==GetMenu(dlg) && FrameReady(p,dlg,1),"theme preserves modal caption");
        Check(Own(p,button) && PostMessageW(button,0xf5,Zero,Zero) &&
            Until(()=>!IsWindowVisible(dlg) && IsWindowEnabled(root)),"Cancel returns to tabbed frame");
        Check(opened.Wait(2500),"menu command returned");
        var tabs=Find(p,root,h=>GetParent(h)==root && TypeOf(h).StartsWith("WindowsForms10.SysTabControl32."));
        Check(tabs!=Zero && Send(p,tabs,0x1304,0,0)==0,"empty tab control");
        Action<AutomationElement> expand=item=>((ExpandCollapsePattern)item.GetCurrentPattern(ExpandCollapsePattern.Pattern)).Expand();
        Func<string,AutomationElement> command=name=>menu.FindFirst(TreeScope.Descendants,new PropertyCondition(AutomationElement.NameProperty,name));
        expand(file);
        expand(command("新建(N)"));
        ((InvokePattern)command("应用程序清单(A)").GetCurrentPattern(InvokePattern.Pattern)).Invoke();
        Check(Until(()=>Send(p,tabs,0x1304,0,0)==1) && Send(p,root,Diag,9,0)>0,"new blank page retains title");
        Send(p,root,0x31a,0,0);
        var previous=SetThreadDpiAwarenessContext(GetWindowDpiAwarenessContext(root));
        try {
            ClickDocked(p,root,2);
            Check(Until(()=>IsZoomed(root)),"green maximizes tabbed frame");
            ClickDocked(p,root,2);
            Check(Until(()=>!IsZoomed(root)) && Send(p,tabs,0x1304,0,0)==1,"green restores with page intact");
        } finally { SetThreadDpiAwarenessContext(previous); }
        expand(file);
        ((InvokePattern)command("关闭(C)").GetCurrentPattern(InvokePattern.Pattern)).Invoke();
        Check(Until(()=>Send(p,tabs,0x1304,0,0)==0) && Send(p,root,Diag,9,0)>0,"close page keeps frame");
        Check(Send(controller,control,0x111,105,0)==0 && Until(()=>GetPropW(root,Prop+"Owner.v1")==Zero && (GetWindowLongW(root,-16)&0xc00000)==0xc00000) &&
            ById(ui,"menuMain")!=null,"restore preserves application menu");
#else
        AutomationElement create=null;
        Check(Until(()=> (create=ui.FindFirst(TreeScope.Descendants,new PropertyCondition(AutomationElement.NameProperty,"新建配置(N)")))!=null),"new configuration menu");
        var menu=GetMenu(root);
        bool initial=FrameReady(p,root,3);
        ((InvokePattern)create.GetCurrentPattern(InvokePattern.Pattern)).Invoke();
#if CONFIG_TYPE_BROWSER
        const string category="服务", action="新建服务...";
#elif CONFIG_WIZARD
        const string category="客户端", action="新建客户端...";
#else
        const string category="绑定", action="新建绑定配置...";
#endif
        AutomationElement binding=null;
        Check(Until(()=> (binding=ui.FindFirst(TreeScope.Descendants,new AndCondition(new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.TreeItem),new PropertyCondition(AutomationElement.NameProperty,category))))!=null),category+" tree");
        ((SelectionItemPattern)binding.GetCurrentPattern(SelectionItemPattern.Pattern)).Select();
        AutomationElement link=null;
        Check(Until(()=> (link=ById(ui,"linkToAction"))!=null && link.Current.Name==action),action+" link");
        bool loaded=FrameReady(p,root,3) && GetMenu(root)==menu;
        // Test input only, relative to the original link's own client.
        var target=new IntPtr(link.Current.NativeWindowHandle);
        Bounds area=new Bounds();
        Check(Own(p,target) && GetClientRect(target,out area),"real link window");
        var point=(IntPtr)(4|((area.bottom/2)<<16));
        foreach(uint msg in new uint[]{0x200,0x201,0x202}) PostMessageW(target,msg,(IntPtr)(msg==0x201?1:0),point);
        IntPtr dlg=Zero;
        Check(Until(()=> (dlg=Find(p,Zero,h=>h!=root && IsWindowVisible(h) && TypeOf(h).StartsWith("WindowsForms10.Window.")))!=Zero),category+" dialog");
        var dialog=AutomationElement.FromHandle(dlg);
#if CONFIG_WIZARD || CONFIG_TYPE_BROWSER
        var wizardMenu=GetMenu(dlg);
        Check(FrameReady(p,dlg,1) && !IsWindowEnabled(root) && ById(dialog,"buttonFinish")!=null &&
            GetPropW(dlg,Prop+"AttachTiming.v1").ToInt64()==1,"wizard first show, one red, original commands retired");
        Action<AutomationElement> click=element=>{
            var handle=new IntPtr(element.Current.NativeWindowHandle);
            Check(Own(p,handle) && IsWindowEnabled(handle) && IsWindowVisible(handle) &&
                PostMessageW(handle,0xf5,Zero,Zero),"original "+element.Current.AutomationId);
        };
#if CONFIG_TYPE_BROWSER
        var browse=ById(dialog,"buttonBrowseServiceType");
        Check(browse!=null && browse.Current.IsEnabled && ById(dialog,"textBoxServiceType")!=null,
            "service type page with original browse command");
        click(browse);
        IntPtr picker=Zero;
        Check(Until(()=> (picker=Find(p,Zero,h=>h!=root && h!=dlg && IsWindowVisible(h) &&
            TypeOf(h).StartsWith("WindowsForms10.Window.") && (GetWindowLongW(h,-16)&0x800000)!=0))!=Zero),
            "type browser shown");
        var browser=AutomationElement.FromHandle(picker);
        var pickerMenu=GetMenu(picker);
        Print(picker);
        var ids=new[]{"listViewQuick","listView","comboBoxCurrentPath","toolStripToolBar",
            "comboBoxTypeFilter","textBoxTypeName","buttonOpen","buttonCancel"};
        var handles=Array.ConvertAll(ids,id=>ById(browser,id));
        Check(Array.TrueForAll(handles,e=>e!=null) && !IsWindowEnabled(root) && !IsWindowEnabled(dlg) &&
            IsWindowEnabled(picker),"two lists, path, toolbar, filter, type and commands in active modal");
        bool first=FrameReady(p,picker,1) && GetPropW(picker,Prop+"AttachTiming.v1").ToInt64()==1;
        var enabled=Array.ConvertAll(handles,e=>e.Current.IsEnabled);
        foreach(var h in new[]{root,dlg,picker}) Send(p,h,0x31a,0,0);
        for(int i=0;i<ids.Length;i++){
            var current=ById(browser,ids[i]);
            Check(current!=null && Automation.Compare(current,handles[i]) && current.Current.IsEnabled==enabled[i],
                "preserved "+ids[i]);
        }
        Check(first && GetMenu(picker)==pickerMenu && FrameReady(p,picker,1),"first show and theme retain browser caption");
        click(handles[7]);
        Check(Until(()=>!IsWindowVisible(picker) && IsWindowEnabled(dlg)) && !IsWindowEnabled(root) &&
            browse.Current.IsEnabled && GetMenu(dlg)==wizardMenu && FrameReady(p,dlg,1),
            "browser cancel restores only wizard");
#else
        var next=ById(dialog,"buttonNext");
        var back=ById(dialog,"buttonPrevious");
        var manual=ById(dialog,"radioButtonManually");
        Check(!back.Current.IsEnabled && manual!=null,"initial page");
        click(manual);
        Check(Until(()=>next.Current.IsEnabled),"manual selection enables next");
        click(next);
        Check(Until(()=>back.Current.IsEnabled) && GetMenu(dlg)==wizardMenu && FrameReady(p,dlg,1),
            "next page retains original title row");
        Send(p,dlg,0x31a,0,0);
        click(back);
        Check(Until(()=>!back.Current.IsEnabled && ById(dialog,"radioButtonManually")!=null) &&
            GetMenu(dlg)==wizardMenu && FrameReady(p,dlg,1),"theme and back preserve title and navigation");
#endif
        var cancel=ById(dialog,"buttonCancel");
#else
        var list=ById(dialog,"lstBoxBindingTypes");
        var cancel=ById(dialog,"btnCancel");
        Check(list!=null && list.Current.IsEnabled && cancel!=null && cancel.Current.IsEnabled &&
            ById(dialog,"btnOK")!=null && !IsWindowEnabled(root),"modal list and original actions");
        var entries=list.FindAll(TreeScope.Children,new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.ListItem));
        Console.WriteLine("binding choices="+entries.Count);
        Check(entries.Count>1 && FrameReady(p,dlg,1),"list dialog single red and original keys retired");
#endif
        var cancelWindow=new IntPtr(cancel.Current.NativeWindowHandle);
        Check(Own(p,cancelWindow) && PostMessageW(cancelWindow,0xf5,Zero,Zero) &&
            Until(()=>!IsWindowVisible(dlg) && IsWindowEnabled(root)),"original Cancel returns to editor");
        Check(initial && loaded && FrameReady(p,root,3) && GetMenu(root)==menu,"same native frame across both layouts and modal return");
        Check(Send(controller,control,0x111,105,0)==0 && Until(()=>GetMenu(root)==Zero &&
            GetPropW(root,Prop+"Owner.v1")==Zero && (GetWindowLongW(root,-16)&0xc00000)==0xc00000) &&
            ById(ui,"theTree")!=null && ById(ui,"mainMenu")!=null,"restore preserves menu and editor");
        Check(Send(controller,control,0x111,108,0)==0 && Until(()=>GetPropW(root,Prop+"Owner.v1")!=Zero) &&
            FrameReady(p,root,3),"live reattach to populated anchored editor");
        var fileMenu=ById(ui,"mainMenu");
        var closePage=fileMenu.FindFirst(TreeScope.Descendants,new PropertyCondition(AutomationElement.NameProperty,"关闭(C)"));
        Check(closePage!=null && closePage.Current.IsEnabled,"original close document command available");
        ((InvokePattern)closePage.GetCurrentPattern(InvokePattern.Pattern)).Invoke();
        Check(Until(()=>Find(p,root,h=>GetParent(h)==root && IsWindowVisible(h) &&
            TypeOf(h).StartsWith("WindowsForms10.MDICLIENT."))!=Zero),"empty MDI workspace recreated");
        Check(FrameReady(p,root,3) && ById(ui,"mainMenu")!=null,"frame survives MDI client recreation");
        Check(Send(controller,control,0x111,105,0)==0 && Until(()=>GetMenu(root)==Zero &&
            GetPropW(root,Prop+"Owner.v1")==Zero && (GetWindowLongW(root,-16)&0xc00000)==0xc00000),
            "empty workspace restored");
#endif
    }
}
