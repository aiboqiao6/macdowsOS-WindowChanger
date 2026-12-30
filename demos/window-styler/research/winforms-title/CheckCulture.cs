using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows.Automation;
partial class CheckDocument
{
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32")] static extern bool IsWindowEnabled(IntPtr h);
    [DllImport("user32")] static extern uint GetMenuItemID(IntPtr menu,int index);
    [DllImport("user32")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32")] static extern bool PostMessageW(IntPtr h,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h,System.Text.StringBuilder text,int max);
    static string Label(IntPtr h){
        var b=new System.Text.StringBuilder(64);
        GetWindowTextW(h,b,b.Capacity);
        return b.ToString();
    }
    static AutomationElement Command(AutomationElement parent,string cn,string en){
        return parent.FindFirst(TreeScope.Descendants,new AndCondition(
            new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.MenuItem),
            new OrCondition(new PropertyCondition(AutomationElement.NameProperty,cn),
                            new PropertyCondition(AutomationElement.NameProperty,en))));
    }
    static void TestCulture(Process p,IntPtr root,IntPtr child,Process controller,IntPtr control,string path){
        var blank=File.ReadAllBytes(path);
        var lease=GetPropW(root,Prop+"OwnerLease.v1");
        Check(lease!=Zero && GetPropW(root,Prop+"Adapter.v1").ToInt64()==283 && Send(p,root,Diag,9,0)>0,"MDI owner is attached");
        for(int cycle=0;cycle<2;cycle++){
            var ui=AutomationElement.FromHandle(root);
            var file=Command(ui,"文件(F)","File");
            if(file==null) foreach(AutomationElement item in ui.FindAll(TreeScope.Descendants,
                new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.MenuItem))) Console.WriteLine("menu "+item.Current.Name);
            Check(file!=null && file.Current.IsEnabled,"original File menu");
            object pattern;
            if(file.TryGetCurrentPattern(ExpandCollapsePattern.Pattern,out pattern))
                ((ExpandCollapsePattern)pattern).Expand();
            else ((InvokePattern)file.GetCurrentPattern(InvokePattern.Pattern)).Invoke();
            var select=Command(ui,"另存为(A)...","Save As...");
            Check(select!=null && select.Current.IsEnabled,"original culture selection command");
            var invoke=(InvokePattern)select.GetCurrentPattern(InvokePattern.Pattern);
            var opened=Task.Factory.StartNew(()=>invoke.Invoke());
            IntPtr dialog=Zero;
            Check(Until(()=> (dialog=Find(p,Zero,h=>h!=root && IsWindowVisible(h) &&
                TypeOf(h).StartsWith("WindowsForms10.Window.") && (GetWindowLongW(h,-16)&0x800000)!=0))!=Zero),
                "culture modal shown");
            Print(dialog);
            Find(p,dialog,h=>{ if(GetParent(h)==dialog) Print(h); return false; });
            Func<string,IntPtr> field=type=>Find(p,dialog,h=>GetParent(h)==dialog && TypeOf(h).StartsWith("WindowsForms10."+type+"."));
            var list=field("LISTBOX");
            var mode=field("COMBOBOX");
            var cancel=Find(p,dialog,h=>GetParent(h)==dialog && TypeOf(h).StartsWith("WindowsForms10.BUTTON.")
                && (Label(h)=="取消" || Label(h)=="Cancel"));
            var bar=GetMenu(dialog);
            var count=Send(p,list,0x18b,0,0);
            var choice=Send(p,mode,0x147,0,0);
            Console.WriteLine("adapter={0} timing={1} sync={2} items={3} list={4} mode={5} visible={6} enabled={7}",
                GetPropW(dialog,Prop+"Adapter.v1"),GetPropW(dialog,Prop+"AttachTiming.v1"),GetPropW(dialog,Prop+"Startup.Synchronous.v1"),
                GetMenuItemCount(bar),count,choice,Send(p,dialog,Diag,12,0),Send(p,dialog,Diag,15,0));
            Check(!IsWindowEnabled(root) && IsZoomed(child) && count>1 && mode!=Zero && cancel!=Zero &&
                IsWindowEnabled(cancel),"list, mode, Cancel and disabled MDI owner");
            Func<bool> mounted=()=>bar!=Zero && bar==GetMenu(dialog) && GetMenuItemCount(bar)==2 &&
                GetMenuItemID(bar,0)==0xefa0 && GetMenuItemID(bar,1)==0xefa3 && Send(p,dialog,Diag,9,0)>0 &&
                Send(p,dialog,Diag,12,0)==0 && Send(p,dialog,Diag,15,0)==0 && (GetWindowLongW(dialog,-16)&0xc00000)==0x800000;
            Check(mounted() && GetPropW(dialog,Prop+"AttachTiming.v1").ToInt64()==1 &&
                GetPropW(dialog,Prop+"Startup.Synchronous.v1")!=Zero,"single leading red on first show");
            Send(p,dialog,0x31a,0,0);
            Check(mounted() && Send(p,list,0x18b,0,0)==count && Send(p,mode,0x147,0,0)==choice && IsWindowEnabled(cancel),
                "theme retains row, languages, mode and Cancel");
            if(cycle==0){
                // Queue one menu transaction so the normal lamp expiry follows WM_COMMAND.
                Check(PostMessageW(dialog,0x211,Zero,Zero) && PostMessageW(dialog,0x11f,(IntPtr)0xefa0,bar) &&
                    PostMessageW(dialog,0x212,Zero,Zero) && PostMessageW(dialog,0x111,(IntPtr)0xefa0,Zero),"red menu command queued");
            }else{
                Check(Send(controller,control,0x111,105,0)==0 && Until(()=>GetMenu(dialog)==Zero &&
                    GetPropW(dialog,Prop+"Owner.v1")==Zero && GetPropW(root,Prop+"Owner.v1")==Zero &&
                    (GetWindowLongW(dialog,-16)&0xc00000)==0xc00000 && (GetWindowLongW(root,-16)&0xc00000)==0xc00000) &&
                    !IsWindowEnabled(root) && IsWindowEnabled(cancel) && Send(p,list,0x18b,0,0)==count,
                    "restore both frames while modal remains open");
                Check(PostMessageW(cancel,0xf5,Zero,Zero),"original Cancel submitted");
            }
            Check(Until(()=>!IsWindowVisible(dialog) && IsWindowEnabled(root)) && opened.Wait(2500) &&
                Own(p,child) && IsZoomed(child) && (cycle==1 || (Send(p,root,Diag,9,0)>0 && lease==GetPropW(root,Prop+"OwnerLease.v1"))),
                "command returned to the original maximized document");
        }
        Check(File.ReadAllBytes(path).SequenceEqual(blank) &&
            Directory.GetFiles(Path.GetDirectoryName(path),"*.resx").Length==1,"blank resource unchanged and no localized output");
    }
}
