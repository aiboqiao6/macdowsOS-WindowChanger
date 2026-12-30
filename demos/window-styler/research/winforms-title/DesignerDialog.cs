using System;
using System.Linq;
using System.Reflection;
using System.Runtime.Remoting.Messaging;
using System.Runtime.Remoting.Proxies;
using System.Windows.Forms;

static partial class OwnedTemplates
{
    // Keep the installed form, its original editor control, and all click
    // handlers. Never create a data connection or execute a design action.
    sealed class EmptyBuilder : RealProxy
    {
        internal int attached, initialized;
        internal EmptyBuilder(Type contract) : base(contract) {}
        public override IMessage Invoke(IMessage message) {
            var call=(IMethodCallMessage)message;
            object result=null;
            switch(call.MethodName) {
                case "Attach":
                    if((IntPtr)call.Args[0]==IntPtr.Zero) throw new InvalidOperationException();
                    ++attached;
                    result=new object();
                    break;
                case "Initialize": ++initialized; break;
                default: throw new InvalidOperationException(call.MethodName);
            }
            return new ReturnMessage(result,null,0,call.LogicalCallContext,call);
        }
    }
    sealed class EmptyServices : IServiceProvider {
        public int help;
        public object GetService(Type t) {
            log.WriteLine("service="+t.Name);
            if(t.Name=="IVsHelp") ++help;
            return null;
        }
    }
    static void Structure(Control c,string indent) {
        log.WriteLine("{0}{1} style={2:x} ex={3:x} dock={4} visible={5}",indent,c.GetType().Name,
            GetWindowLongW(c.Handle,-16),GetWindowLongW(c.Handle,-20),c.Dock,c.Visible);
        foreach(Control child in c.Controls) if(child.IsHandleCreated) Structure(child,indent+" ");
    }
    static bool HelpFrame(Form f) {
        IntPtr bar=GetMenu(f.Handle);
        Box r,t;
        return Metric(f,"Adapter")==301 && Metric(f,"AttachTiming")==1 &&
            (GetWindowLongW(f.Handle,-16)&0xc00000)==0x800000 && GetMenuItemCount(bar)==3 &&
            GetMenuItemID(bar,0)==0xefa0 && GetMenuItemID(bar,1)==0xefa3 && GetMenuItemID(bar,2)==0xefa4 &&
            GetMenuItemRect(f.Handle,bar,0,out r) && GetMenuItemRect(f.Handle,bar,1,out t) &&
            r.left<r.right && r.right==t.left;
    }
    [System.Runtime.InteropServices.DllImport("user32",EntryPoint="SendMessageW")]
    static extern IntPtr MenuMessage(IntPtr h,int msg,int w,IntPtr l);
    static void RunDesigner(Form owner,Assembly module) {
        var type=module.GetType("Microsoft.VisualStudio.Web.WebForms.QueryGeneratorAxHost",true);
        var ctor=type.GetConstructors().Single(c=>c.GetParameters().Length==3);
        var service=new EmptyServices();
        var builder=new EmptyBuilder(ctor.GetParameters()[1].ParameterType);
        using(var f=(Form)ctor.Invoke(new object[]{service,builder.GetTransparentProxy(),false})) {
            bool painted=false;
            int help=0, closes=0;
            var actions=f.Controls.OfType<TableLayoutPanel>().Single();
            var cancel=(Button)f.CancelButton;
            var accept=f.AcceptButton;
            var children=actions.Controls.Cast<Control>().ToArray();
            f.HelpButtonClicked+=delegate(object sender,System.ComponentModel.CancelEventArgs e) {
                log.WriteLine("help callback cancelled="+e.Cancel);
                if(e.Cancel) ++help;
            };
            f.FormClosing+=delegate(object sender,FormClosingEventArgs e) {
                if(++closes!=1) return;
                e.Cancel=true;
                f.BeginInvoke(new Action(delegate {
                    Check(f.Visible && f.DialogResult==DialogResult.None && HelpFrame(f) &&
                          !IsWindowEnabled(owner.Handle), "veto preserves dialog and modal owner");
                    cancel.PerformClick();
                }));
            };
            f.Paint+=delegate {
                if(!f.Visible || painted) return;
                painted=true;
                log.WriteLine("adapter={0} timing={1} help={2}",Metric(f,"Adapter"),Metric(f,"AttachTiming"),f.HelpButton);
                Structure(f,"");
                Check(HelpFrame(f) && f.Modal && !IsWindowEnabled(owner.Handle),"first paint red, title and help");
                f.BeginInvoke(new Action(delegate {
                    if(!HelpFrame(f)) { closes=1; cancel.PerformClick(); return; }
                    SendMessageW(f.Handle,0x31a,0,0);
                    f.Width+=60;
                    f.Refresh();
                    Check(HelpFrame(f) && actions.Parent==f && children.SequenceEqual(actions.Controls.Cast<Control>()) &&
                        builder.attached==1 && builder.initialized==1 && f.CancelButton==cancel &&
                        f.AcceptButton==accept && cancel.Enabled, "resize and theme preserve form, editor and actions");
                    foreach(var key in new[]{Keys.Home,Keys.Right,Keys.Right,Keys.Enter})
                        PostMessageW(f.Handle,0x100,(int)key,0);
                    SendMessageW(f.Handle,0x112,0xf100,0);
                    Application.DoEvents();
                    Check(help==1 && f.Visible && HelpFrame(f),"original help callback without dismissing dialog");
                    if(!f.Visible || closes!=0) return;
                    // An in-place help handler may consume SC_CONTEXTHELP
                    // without ever entering the native WM_HELP loop.
                    IntPtr h=f.Handle;
                    SendMessageW(h,0x211,0,0);
                    MenuMessage(h,0x11f,unchecked((int)0x8000efa0),GetMenu(h));
                    SendMessageW(h,0x11f,unchecked((int)0xffff0000),0);
                    SendMessageW(h,0x212,0,0);
                    SendMessageW(h,0x112,0xf180,0);
                    SendMessageW(h,0x111,0xefa0,0);
                    Application.DoEvents();
                    Check(help==2 && closes==0 && f.Visible && HelpFrame(f) && !IsWindowEnabled(owner.Handle),
                          "designer consumes context help and retires queued red");
                    if(!f.Visible || closes!=0) return;
                    PostMessageW(f.Handle,0x100,(int)Keys.Home,0);
                    PostMessageW(f.Handle,0x100,(int)Keys.Enter,0);
                    SendMessageW(f.Handle,0x112,0xf100,0);
                }));
            };
            var result=f.ShowDialog(owner);
            Check(painted && closes==2 && result==DialogResult.Cancel && IsWindowEnabled(owner.Handle) &&
                  Metric(owner,"Adapter")==283,"original Cancel returns to owner");
        }
    }
}
