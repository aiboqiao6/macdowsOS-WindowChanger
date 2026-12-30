using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows.Automation;
using Accessibility;

partial class CheckRecreation
{
    [DllImport("user32")] static extern IntPtr GetWindow(IntPtr window, uint command);
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr window);
    [DllImport("user32")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32")] static extern uint GetMenuItemID(IntPtr menu, int index);
    [DllImport("user32")] static extern bool GetMenuItemRect(IntPtr window, IntPtr menu, uint index, out Box box);

    [DllImport("user32")] static extern bool ClientToScreen(IntPtr window,ref System.Drawing.Point point);

    static IntPtr Modal(Process app, IntPtr frame)
    {
        int ownerPid;
        var thread=GetWindowThreadProcessId(frame,out ownerPid);
        if(app.HasExited || ownerPid!=app.Id || IsWindowEnabled(frame)) return IntPtr.Zero;
        IntPtr target=IntPtr.Zero;
        int matches=0;
        EnumWindows(delegate(IntPtr h,IntPtr ignored) {
            int pid;
            if(GetWindow(h,4)==frame && GetWindowThreadProcessId(h,out pid)==thread && pid==app.Id &&
                IsWindowVisible(h) && IsWindowEnabled(h)) { target=h; ++matches; }
            return true;
        },IntPtr.Zero);
        return matches==1 ? target : IntPtr.Zero;
    }

    static System.Collections.Generic.IEnumerable<IntPtr> Children(IntPtr root)
    {
        for(var h=GetWindow(root,5);h!=IntPtr.Zero;h=GetWindow(h,2)) yield return h;
    }
    [DllImport("oleacc.dll")] static extern int AccessibleChildren(IAccessible parent,int start,int count,
        [Out,MarshalAs(UnmanagedType.LPArray,SizeParamIndex=2)] object[] children,out int obtained);

    static void Visit(IAccessible item,int depth,bool toolbar,string command,ref IAccessible action)
    {
        int role=Convert.ToInt32(item.get_accRole(0));
        if(depth>5) return;
        if(role==43 && toolbar) {
            string name=item.get_accName(0);
            if(command=="About" && name==command) {
                int x,y,w,h;
                item.accLocation(out x,out y,out w,out h,0);
                Console.WriteLine("about state={0:X} area={1},{2},{3},{4}",Convert.ToInt32(item.get_accState(0)),x,y,w,h);
            }
            // This fixture exposes an invisible About command. Only the
            // explicit About probe can exercise its original MSAA action.
            if(name==command &&
                (Convert.ToInt32(item.get_accState(0))&(command=="About"?0x10001:0x18001))==0) {
                if(action!=null) throw new InvalidOperationException("duplicate command");
                action=item;
            }
            return;
        }
        if(depth==0 ? role!=20 : (role!=38 && role!=22 && role!=20)) return;
        int count=item.accChildCount;
        var children=new object[Math.Min(count,32)];
        int obtained;
        if(count==0 || AccessibleChildren(item,0,children.Length,children,out obtained)<0) return;
        for(int i=0;i<obtained;i++) {
            var child=children[i] as IAccessible;
            if(child!=null) Visit(child,depth+1,role==22,command,ref action);
        }
    }
    static void CheckDialogs(Process app,IntPtr frame,IAccessible[] keys,string folder)
    {
        foreach (var command in new[]{"Compare Files","Options"}) {
            CheckModal(app,frame,keys,command);
            keys=Commands(app,frame,ReadRow(frame,Path.Combine(folder,"after-"+command+".png"),true));
        }
    }

    [DllImport("user32")] static extern bool PostMessageW(IntPtr h,uint message,int param,int data);
    [DllImport("user32")] static extern uint GetMenuState(IntPtr menu,uint item,uint flags);
    static void CheckModal(Process app,IntPtr frame,IAccessible[] keys,string command,string progressFolder=null,bool protectedInput=false,bool stockPicker=false,bool picker=false,bool mirror=false)
    {
        var zoom=IsZoomed(frame);
        IAccessible action=null;
        int threadPid;
        var thread=GetWindowThreadProcessId(frame,out threadPid);
        Check(threadPid==app.Id,"Ribbon process");
        foreach(var h in Children(frame)) {
            int pid;
            if(GetWindowThreadProcessId(h,out pid)!=thread || pid!=app.Id || !IsWindowVisible(h)) continue;
            IAccessible client;
            var iid=typeof(IAccessible).GUID;
            if(AccessibleObjectFromWindow(h,0xfffffffc,ref iid,out client)!=0 || client==null) continue;
            Visit(client,0,false,command,ref action);
        }
        Check(action!=null,"unique toolbar command "+command);
        var captured=action;
        Exception failure=null;
        var invoke=new System.Threading.Thread(delegate() {
            try { captured.accDoDefaultAction(0); }
            catch (Exception e) { failure=e; }
        });
        invoke.IsBackground=true;
        invoke.Start();
        IntPtr dialog=IntPtr.Zero;
        Check(Until(()=> (dialog=Modal(app,frame))!=IntPtr.Zero,4000),"owned modal appeared");
        var menu=GetMenu(dialog);
        var adapter=GetPropW(dialog,"Macdows.WindowStyler.Adapter.v1").ToInt64();
        var timing=GetPropW(dialog,"Macdows.WindowStyler.AttachTiming.v1").ToInt64();
        Console.WriteLine("modal={0} adapter={1} timing={2} style={3:X} menu={4} buttons={5} edits={6}",
            dialog,adapter,timing,GetWindowLongW(dialog,-16),GetMenuItemCount(menu),
            Count(dialog,ControlType.Button),Count(dialog,ControlType.Edit));
        if(stockPicker)
            Check(Count(dialog,ControlType.Edit)==2 && (GetWindowLongW(dialog,-16)&0xc80000)==0xc80000,
                "two file fields with system caption");
        else if(command=="Compare Files")
            Check(Count(dialog,ControlType.Edit)==2 && Count(dialog,ControlType.Button)==5,"two file fields and five business buttons");
        else if(command=="Options")
            Check(Count(dialog,ControlType.CheckBox)==3 && Count(dialog,ControlType.Button)==3,"grouped options and three business buttons");
        if(stockPicker) {
            Check(adapter==0 && GetPropW(dialog,Owner)==IntPtr.Zero,"unmodified comparison form");
        } else if(command=="About") {
            Check(adapter==283 && timing==1 && menu==IntPtr.Zero && (GetWindowLongW(dialog,-16)&0xc00000)==0x800000,
                "docked caption replaced native frame before show");
        } else {
            Box red,title;
            Check(adapter==301 && timing==1 && GetMenuItemCount(menu)==2 &&
                GetMenuItemID(menu,0)==0xefa0 && GetMenuItemID(menu,1)==0xefa3 &&
                (GetWindowLongW(dialog,-16)&0x400000)==0 &&
                GetMenuItemRect(dialog,menu,0,out red) && GetMenuItemRect(dialog,menu,1,out title) &&
                red.left<red.right && red.right==title.left,"single leading red and native caption retired");
        }
        if(stockPicker || picker) {
            CheckPickerResponse(app,dialog,stockPicker);
            ClickControl(AutomationElement.FromHandle(dialog),"btnCancel");
            Check(Until(()=>IsWindowEnabled(frame) && !IsWindowVisible(dialog),4000),
                "comparison dismissed without selecting files");
            Check(invoke.Join(3000) && failure==null,"original toolbar action returned");
            return;
        }
        foreach(var key in keys) Check((Convert.ToInt32(key.get_accState(0))&1)!=0,"main command unavailable");
        keys[2].accDoDefaultAction(0);
        Check(IsZoomed(frame)==zoom && Modal(app,frame)==dialog,"disabled green leaves modal alone");
        if(command=="About") {
            Check(Send(app,dialog,0x31a,0)==0,"theme change delivered");
            var root=AutomationElement.FromHandle(dialog);
            var buttons=root.FindAll(TreeScope.Descendants,new PropertyCondition(
                AutomationElement.ControlTypeProperty,ControlType.Button));
            AutomationElement red=null,ok=null;
            foreach(AutomationElement button in buttons) {
                // The read-only description also exposes two scrollbar arrows.
                if(button.Current.AutomationId=="SmallDecrement" || button.Current.AutomationId=="SmallIncrement") continue;
                Console.WriteLine("about command={0} id={1} bounds={2}",button.Current.Name,
                    button.Current.AutomationId,button.Current.BoundingRectangle);
                Check((button.Current.AutomationId=="okButton" && ok==null) ||
                    (button.Current.Name=="Close window" && red==null),"unique expected command");
                if(button.Current.AutomationId=="okButton") ok=button;
                if(button.Current.Name=="Close window") red=button;
            }
            var edge=System.Drawing.Point.Empty;
            Check(ClientToScreen(dialog,ref edge),"query form client edge");
            Console.WriteLine("physical left={0}",edge.X);
            Check(red!=null && red.Current.BoundingRectangle.Left==edge.X && ok!=null && ok.Current.IsEnabled && !ok.Current.IsOffscreen &&
                red.Current.IsEnabled && !red.Current.IsOffscreen && red.Current.ProcessId==app.Id &&
                red.Current.BoundingRectangle.Bottom<=ok.Current.BoundingRectangle.Top &&
                Modal(app,frame)==dialog,"one red above original enabled OK");
            ((InvokePattern)red.GetCurrentPattern(InvokePattern.Pattern)).Invoke();
            Check(Until(()=>IsWindowEnabled(frame) && !IsWindowVisible(dialog),2500),"red returned to main frame");
        } else if(progressFolder!=null) {
            CheckProgress(app,frame,dialog,progressFolder,protectedInput);
        } else {
            if(mirror) menu=MirrorModal(app,frame,dialog);
            InvokeModalRed(app,frame,dialog,menu);
        }
        Check(invoke.Join(2000) && failure==null && !app.HasExited && IsZoomed(frame)==zoom,"toolbar returned to original frame");
    }

    // Exercise Browse without accepting a file in either mode.
    static void CheckPickerResponse(Process app,IntPtr dialog,bool stock)
    {
        ClickControl(AutomationElement.FromHandle(dialog),"btnBrowse1");
        var popup=IntPtr.Zero;
        Check(Until(()=> (popup=Modal(app,dialog))!=IntPtr.Zero,4500),"owned response to Browse");
        var form=AutomationElement.FromHandle(popup);
        if(stock) Check(Find(app,Owner)==IntPtr.Zero && GetPropW(popup,"Macdows.WindowStyler.Adapter.v1")==IntPtr.Zero,
            "response has no adapter");
        Console.WriteLine("response class={0} framework-error={1}",ClassName(popup),
            form.Current.Name=="Microsoft .NET Framework");
        if(form.Current.Name!="Microsoft .NET Framework") {
            Check(PostMessageW(popup,0x10,0,0) && Until(()=>IsWindowEnabled(dialog),2500),"cancelled response");
            return;
        }
        Action<string> press=delegate(string name) {
            var commands=form.FindAll(TreeScope.Children,new AndCondition(
                new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.Button),
                new PropertyCondition(AutomationElement.NameProperty,name)));
            Check(commands.Count==1 && commands[0].Current.IsEnabled &&
                commands[0].Current.ProcessId==app.Id,"unique error action "+name);
            ((InvokePattern)commands[0].GetCurrentPattern(InvokePattern.Pattern)).Invoke();
        };
        if(!stock) {
            Check(!IsWindowEnabled(dialog) && GetPropW(dialog,Owner)!=IntPtr.Zero,"modal owner still claimed");
            CheckPromptRow(popup);
        }
        press("Details");
        var match=false;
        Check(Until(delegate {
            var doc=form.FindFirst(TreeScope.Children,new PropertyCondition(
                AutomationElement.ControlTypeProperty,ControlType.Document));
            if(doc==null || doc.Current.IsOffscreen) return false;
            var lines=((TextPattern)doc.GetCurrentPattern(TextPattern.Pattern)).DocumentRange.GetText(2400);
            match=lines.Contains("System.InvalidOperationException") &&
                lines.Contains("DCF.Common.MSOInterop.MsoMethods.InitializeMsoIfNecessary") &&
                lines.Contains("DCF.Common.MSOInterop.MsoMethods.OfficeFileOpen") &&
                lines.Contains("ProdianceExcelCompare.CompareFiles.ShowOfficeFileDialog");
            if(match) foreach(var line in lines.Split('\n')) {
                if(line.Contains("System.InvalidOperationException") || line.Contains("DCF.Common.MSOInterop.") ||
                    line.Contains("CompareFiles.ShowOfficeFileDialog")) Console.WriteLine(line.Trim());
            }
            return match;
        },2000),stock ? "same Office initialization exception without controller" : "same Office initialization exception");
        if(!stock) {
            Check(Send(app,popup,0x31a,0)!=-1,"theme change delivered to expanded error");
            CheckPromptRow(popup);
        }
        press("Continue");
        Check(Until(()=>IsWindowEnabled(dialog) && !IsWindowVisible(popup),2500),"back to comparison form");
    }

    [DllImport("user32")] static extern int SetWindowLongW(IntPtr window,int index,int value);
    [DllImport("user32")] static extern bool GetClientRect(IntPtr window,out Box box);
    [DllImport("user32")] static extern bool SetWindowPos(IntPtr window,IntPtr after,int x,int y,int w,int h,uint flags);

    // Only change the native frame of the test-created modal. Read the physical
    // edge for comparison after Windows has laid out its own mirrored menu.
    static IntPtr MirrorModal(Process app,IntPtr frame,IntPtr dialog)
    {
        const int rtl=0x400000;
        int initial=GetWindowLongW(dialog,-20);
        Check((initial&rtl)==0,"initial left-to-right frame");
        var controls=new System.Collections.Generic.HashSet<IntPtr>(Children(dialog));
        foreach(bool reverse in new[]{true,false}) {
            Check(Modal(app,frame)==dialog,"only the owned comparison window");
            int style=GetWindowLongW(dialog,-20);
            SetWindowLongW(dialog,-20,reverse ? style|rtl : style&~rtl);
            Check(SetWindowPos(dialog,IntPtr.Zero,0,0,0,0,0x37) &&
                ((GetWindowLongW(dialog,-20)&rtl)!=0)==reverse,"frame direction changed");
            Check(Send(app,dialog,0x31a,0)==0,"theme refresh");
            var bar=GetMenu(dialog);
            uint slot=reverse ? 1u : 0u;
            Box red,title,client;
            Check(GetClientRect(dialog,out client),"client size");
            var edge=new System.Drawing.Point(reverse?client.right:0,0);
            Check(ClientToScreen(dialog,ref edge),"client edge");
            Check(GetMenuItemRect(dialog,bar,slot,out red),
                "red bounds");
            Check(GetMenuItemRect(dialog,bar,1-slot,out title),"title bounds");
            Console.WriteLine("rtl={0} redIndex={1} redLeft={2} edge={3} redRight={4} titleLeft={5}",
                reverse,slot,red.left,edge.X,red.right,title.left);
            Check(GetMenuItemCount(bar)==2 && GetMenuItemID(bar,(int)slot)==0xefa0 &&
                GetMenuItemID(bar,1-(int)slot)==0xefa3 && (GetMenuState(bar,slot,0x400)&3)==0 &&
                // USER32 right-justifies the mirrored command separately from the title.
                Math.Abs(red.left-edge.X)<=1 && red.right<=title.left && red.top==title.top &&
                red.right>red.left && title.right>title.left &&
                (GetWindowLongW(dialog,-16)&0xc00000)==0x800000 && GetPropW(dialog,Owner)!=IntPtr.Zero,
                "single enabled red at physical left, system caption retired");
            Check(controls.SetEquals(Children(dialog)) && Count(dialog,ControlType.Edit)==2 &&
                Count(dialog,ControlType.Button)==5 && Modal(app,frame)==dialog,"business controls and modal owner retained");
        }
        return GetMenu(dialog);
    }

    static void InvokeModalRed(Process app,IntPtr frame,IntPtr dialog,IntPtr menu)
    {
        Check(PostMessageW(dialog,0x112,0xf100,0),"enter native menu");
        Check(Until(()=>Modal(app,frame)==dialog && GetMenu(dialog)==menu &&
            GetMenuItemID(menu,0)==0xefa0 && (GetMenuState(menu,0,0x400)&0x83)==0x80,1500),
            "enabled red highlighted");
        Check(PostMessageW(dialog,0x100,13,1),"invoke selected red by keyboard");
        Check(Until(()=>IsWindowEnabled(frame) && !IsWindowVisible(dialog),2500),"main frame reenabled");
    }

    [DllImport("user32",CharSet=CharSet.Unicode)]
    static extern int GetClassNameW(IntPtr window,System.Text.StringBuilder name,int length);
    static string ClassName(IntPtr h)
    {
        var name=new System.Text.StringBuilder(256);
        GetClassNameW(h,name,name.Capacity);
        return name.ToString();
    }

    static void ClickControl(AutomationElement form,string id)
    {
        var controls=form.FindAll(TreeScope.Descendants,new AndCondition(
            new PropertyCondition(AutomationElement.AutomationIdProperty,id),
            new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.Button)));
        Check(controls.Count==1 && controls[0].Current.IsEnabled && !controls[0].Current.IsOffscreen &&
            controls[0].Current.ProcessId==form.Current.ProcessId,"visible command "+id);
        var h=new IntPtr(controls[0].Current.NativeWindowHandle);
        int pid;
        Check(GetWindowThreadProcessId(h,out pid)!=0 && pid==form.Current.ProcessId &&
            PostMessageW(h,0xf5,0,0),"post button click "+id);
    }

    [DllImport("user32",EntryPoint="SendMessageTimeoutW",CharSet=CharSet.Unicode)]
    static extern IntPtr SetTestText(IntPtr h,uint msg,IntPtr w,string text,uint flags,uint timeout,out IntPtr result);

    static void CheckProgress(Process app,IntPtr frame,IntPtr dialog,string folder,bool protectedInput)
    {
        var root=AutomationElement.FromHandle(dialog);
        for(int i=1;i<=2;i++) {
            var path=Path.Combine(folder,i==1?"left.xlsx":"right.xlsx");
            Check(File.Exists(path) && Modal(app,frame)==dialog,"temporary workbook available");
            // The private desktop cannot initialize the Office picker. Set
            // only the two path displays in the newly launched test instance.
            var entry=root.FindFirst(TreeScope.Children,
                new PropertyCondition(AutomationElement.AutomationIdProperty,"textFile"+i));
            var hwnd=new IntPtr(entry.Current.NativeWindowHandle);
            int pid;
            IntPtr result;
            Check(entry.Current.ControlType==ControlType.Edit && entry.Current.ProcessId==app.Id &&
                GetWindowThreadProcessId(hwnd,out pid)!=0 && pid==app.Id &&
                SetTestText(hwnd,0xc,IntPtr.Zero,path,2,1500,out result)!=IntPtr.Zero && result!=IntPtr.Zero,
                "set isolated path display");
            var entryValue=(ValuePattern)entry.GetCurrentPattern(ValuePattern.Pattern);
            Check(entryValue.Current.Value==path,"selected only temporary workbook");
        }
        Check(Modal(app,frame)==dialog,"comparison ready");
        ClickControl(root,"btnCompare");
        // This edition shows its owner-managed Status form. It has no
        // ControlBox. Observe its child roles without reading their values.
        IntPtr status=IntPtr.Zero;
        var frameOwner=GetPropW(frame,Owner);
        Check(Until(delegate {
            EnumWindows(delegate(IntPtr h,IntPtr unused) {
                int pid;
                if(h==dialog || GetWindow(h,4)!=frame || GetWindowThreadProcessId(h,out pid)==0 ||
                    pid!=app.Id || !IsWindowVisible(h) || !ClassName(h).StartsWith("WindowsForms10.Window.")) return true;
                bool edit=false,picture=false;
                foreach(var child in Children(h)) {
                    var name=ClassName(child);
                    if(name.StartsWith("WindowsForms10.EDIT.")) edit=true;
                    if(name.StartsWith("WindowsForms10.Window.") || name.StartsWith("WindowsForms10.STATIC.")) picture=true;
                }
                if(edit && picture) status=h;
                return status==IntPtr.Zero;
            },IntPtr.Zero);
            return status!=IntPtr.Zero;
        },4000),"status window with text and image");
        Console.WriteLine("frame={0} status={1} owner={2} style={3:X} adapter={4} menu={5}",frame,status,
            GetWindow(status,4),GetWindowLongW(status,-16),GetPropW(status,"Macdows.WindowStyler.Adapter.v1"),GetMenu(status));
        foreach(var child in Children(status)) Console.WriteLine("status child={0}",ClassName(child));
        Check((GetWindowLongW(status,-16)&0xcb0000)==0xc00000 && GetMenu(status)==IntPtr.Zero &&
            GetPropW(status,Owner)==IntPtr.Zero && GetPropW(status,"Macdows.WindowStyler.Adapter.v1")==IntPtr.Zero,
            "no control box or injected commands on status");
        if(protectedInput) CheckComparisonPrompts(app,frame,status);
        Check(Until(()=>!IsWindowVisible(status) && IsWindowEnabled(frame),9500),"status finished and frame restored");
        Check(frameOwner!=IntPtr.Zero && GetPropW(frame,Owner)==frameOwner,"main session survived comparison");
    }

    [DllImport("user32")] static extern int GetDlgCtrlID(IntPtr h);

    static void CheckComparisonPrompts(Process app,IntPtr frame,IntPtr status)
    {
        // Office can display an error notice before the managed form.
        // Follow the owner's modal chain until the original frame returns.
        bool password=false;
        for(int step=0;step<4;step++) {
            IntPtr prompt=IntPtr.Zero;
            Check(Until(delegate {
                EnumWindows(delegate(IntPtr h,IntPtr unused) {
                    int pid;
                    if(h==frame || h==status || !IsWindowVisible(h) || !IsWindowEnabled(h) ||
                        GetWindowThreadProcessId(h,out pid)==0 || pid!=app.Id) return true;
                    if(GetWindow(h,4)!=frame && GetWindow(h,4)!=status) return true;
                    if(ClassName(h)!="#32770" && !ClassName(h).StartsWith("WindowsForms10.Window.")) return true;
                    prompt=h;
                    return false;
                },IntPtr.Zero);
                return prompt!=IntPtr.Zero || (!IsWindowVisible(status) && IsWindowEnabled(frame));
            },6800),"comparison advanced");
            if(prompt==IntPtr.Zero) break;
            bool managed=ClassName(prompt)!="#32770";
            CheckComparisonPrompt(app,prompt);
            if(managed) password=true;
        }
        Check(password,"original managed password form verified");
    }

    static IntPtr CheckPromptRow(IntPtr prompt)
    {
        var bar=GetMenu(prompt);
        Box red,title;
        var edge=System.Drawing.Point.Empty;
        Check(GetPropW(prompt,"Macdows.WindowStyler.Adapter.v1").ToInt64()==301 &&
            GetPropW(prompt,"Macdows.WindowStyler.AttachTiming.v1").ToInt64()==1 &&
            GetMenuItemCount(bar)==2 && GetMenuItemID(bar,0)==0xefa0 && GetMenuItemID(bar,1)==0xefa3 &&
            (GetWindowLongW(prompt,-16)&0xc00000)==0x800000 && ClientToScreen(prompt,ref edge) &&
            GetMenuItemRect(prompt,bar,0,out red) && GetMenuItemRect(prompt,bar,1,out title) &&
            red.left==edge.X && red.right==title.left,"prompt single red at physical left from first show");
        return bar;
    }

    static void CheckComparisonPrompt(Process app,IntPtr prompt)
    {
        Console.WriteLine("prompt={0} class={1} owner={2} style={3:X} adapter={4} timing={5}",
            prompt,ClassName(prompt),GetWindow(prompt,4),GetWindowLongW(prompt,-16),
            GetPropW(prompt,"Macdows.WindowStyler.Adapter.v1"),GetPropW(prompt,"Macdows.WindowStyler.AttachTiming.v1"));
        var form=AutomationElement.FromHandle(prompt);
        if(ClassName(prompt)=="#32770") {
            Check(Count(prompt,ControlType.Edit)==0,"native notice has no edit field");
            foreach(AutomationElement label in form.FindAll(TreeScope.Children,
                new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.Text)))
                Console.WriteLine("notice={0}",label.Current.Name);
            int buttons=0;
            foreach(var h in Children(prompt)) {
                if(ClassName(h)!="Button" || !IsWindowVisible(h)) continue;
                Console.WriteLine("notice button={0} enabled={1}",GetDlgCtrlID(h),IsWindowEnabled(h));
                if(GetDlgCtrlID(h)==2 && IsWindowEnabled(h)) ++buttons;
            }
            Check(buttons==1,"native notice retains its dismiss button");
        } else {
            // Only check control roles. Never request edit text or enter anything.
            foreach(var id in new[]{"btnOK","btnCancel","txtPassword"}) {
                var original=form.FindFirst(TreeScope.Children,new PropertyCondition(AutomationElement.AutomationIdProperty,id));
                Check(original!=null && !original.Current.IsOffscreen && original.Current.ProcessId==app.Id &&
                    (id=="txtPassword" ? original.Current.IsPassword : original.Current.ControlType==ControlType.Button),
                    "original control "+id);
            }
        }
        Check(!IsWindowEnabled(GetWindow(prompt,4)),"modal owner unavailable");
        Check(Send(app,prompt,0x31a,0)!=-1,"theme change delivered to prompt");
        var bar=CheckPromptRow(prompt);
        Console.WriteLine("red state={0:X}",GetMenuState(bar,0,0x400));
        Check(PostMessageW(prompt,0x112,0xf100,0),"enter prompt system row");
        Check(Until(()=>IsWindowVisible(prompt) && GetMenu(prompt)==bar && GetMenuItemID(bar,0)==0xefa0 &&
            (GetMenuState(bar,0,0x400)&0x83)==0x80,1500),"prompt close highlighted");
        Check(PostMessageW(prompt,0x100,13,1) && Until(()=>!IsWindowVisible(prompt),2500),"prompt dismissed via red");
    }

    static int Count(IntPtr window,ControlType type)
    {
        return AutomationElement.FromHandle(window).FindAll(TreeScope.Descendants,
            new PropertyCondition(AutomationElement.ControlTypeProperty,type)).Count;
    }
}
