using System;
using System.IO;
using System.Linq;
using System.Threading;
using System.Collections;
using System.Drawing;
using System.Windows.Forms;
using System.Runtime.InteropServices;
using System.Runtime.Remoting.Messaging;
using System.Runtime.Remoting.Proxies;
using Microsoft.Web.Management.Client.Win32;
using ManagementVersion=Microsoft.Web.Management.Server.ManagementFrameworkVersion;

// Local visual services only. No connection, configuration or server proxies.
sealed class VisualServices : RealProxy, IServiceProvider
{
    public VisualServices() : base(typeof(IManagementUIService)) {}
    object samplePath;
    public void UseLocalPath() {
        // The checked-list page reads only ConfigurationPath.PathType.
        // Never construct a live Connection or provide a module proxy.
        var type=typeof(Microsoft.Web.Management.Client.Connection);
        samplePath=System.Runtime.Serialization.FormatterServices.GetUninitializedObject(type);
        type.GetField("_configurationPath",System.Reflection.BindingFlags.NonPublic |
            System.Reflection.BindingFlags.Instance).SetValue(samplePath,
            Microsoft.Web.Management.Server.ManagementConfigurationPath.CreateSiteConfigurationPath("Sample"));
    }
    public void UseSampleVersions() {
        UseLocalPath();
        const System.Reflection.BindingFlags flags=System.Reflection.BindingFlags.Instance |
            System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Public;
        var versions=new[]{2,4}.Select(n=>(ManagementVersion)Activator.CreateInstance(
            typeof(ManagementVersion),flags,null,new object[]{new Version(n,0),"Sample "+n},null)).ToArray();
        samplePath.GetType().GetField("_frameworkVersions",flags).SetValue(samplePath,Array.AsReadOnly(versions));
        samplePath.GetType().GetField("_currentFrameworkVersion",flags).SetValue(samplePath,versions[0]);
    }
    public object GetService(Type t) {
        if(t==typeof(Microsoft.Web.Management.Client.Connection)) return samplePath;
        return t==typeof(IManagementUIService) ? GetTransparentProxy() : null;
    }
    public override IMessage Invoke(IMessage message) {
        var call=(IMethodCallMessage)message;
        object value;
        switch(call.MethodName) {
        case "get_RightToLeftLayout": value=false; break;
        case "get_Styles": value=new Hashtable {{"DialogFont",SystemFonts.MessageBoxFont},{"HeadingFont",SystemFonts.CaptionFont}}; break;
        case "get_Colors":
            value=Activator.CreateInstance(typeof(WizardForm).Assembly.GetType(
                "Microsoft.Web.Management.Host.UserInterface.ColorTableFactory+AeroColorTable",true),true);
            break;
        default: throw new NotSupportedException(call.MethodName);
        }
        return new ReturnMessage(value,null,0,call.LogicalCallContext,call);
    }
}

sealed class SampleWizard : WizardForm
{
    sealed class Page : WizardPage {
        protected override bool CanNavigateNext { get { return true; } }
        protected override bool CanShowHelp { get { return true; } }
        protected override void ShowHelp() { ++HelpCalls; }
    }
    public static int HelpCalls;
    public SampleWizard(IServiceProvider services) : base(services) { Text="Test wizard"; }
    protected override WizardPage[] GetWizardPages() {
        return new WizardPage[]{new Page{Caption="First"},new Page{Caption="Second"}};
    }
    protected override void CompleteWizard() { throw new InvalidOperationException(); }
}

static class TaskDialogs
{
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr window);
    [DllImport("user32")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32")] static extern uint GetMenuItemID(IntPtr menu,int index);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr window,int key);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr w,string key,IntPtr value);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr w,uint msg,int param,IntPtr data);
    [DllImport("user32")] static extern bool PostMessageW(IntPtr w,uint msg,int param,IntPtr data);
    static StreamWriter log;
    sealed class SampleSettings {
        public string Label { get; set; }
        public int Count { get; set; }
    }
    static int propertyHelp;
    static Form PropertyEditor(IServiceProvider services, bool label) {
        var type=typeof(TaskForm).Assembly.GetType(
            "Microsoft.Web.Management.Host.UserInterface.PropertyEditingService+PropertyEditingDialog",true);
        var form=(Form)Activator.CreateInstance(type,services,null,new SampleSettings { Label="Kept",Count=7 },
            label ? "Test settings" : null,new EventHandler(delegate { ++propertyHelp; }));
        form.Load+=delegate { log.WriteLine("before show"); Dump(form,""); };
        form.Text="Property editor";
        form.Size=new Size(450,550);
        return form;
    }
    static bool CheckProperties(Form form,bool first) {
        var grid=(PropertyGrid)form.Controls.Find("_propertyGrid",true)[0];
        var cancel=form.CancelButton;
        var selected=grid.SelectedGridItem;
        int width=grid.Width;
        form.Width+=100;
        SendMessageW(form.Handle,0x31a,0,IntPtr.Zero);
        if(first) {
            foreach(var key in new[]{Keys.Home,Keys.Right,Keys.Right,Keys.Enter})
                PostMessageW(form.Handle,0x100,(int)key,IntPtr.Zero);
            SendMessageW(form.Handle,0x112,0xf100,IntPtr.Zero);
            Application.DoEvents();
        }
        log.WriteLine("property help={0} selected={1} resized={2}",propertyHelp,
            selected!=null && grid.SelectedGridItem==selected,grid.Width>width);
        return propertyHelp==1 && grid.SelectedGridItem==selected && selected!=null && grid.Width>width &&
            ((SampleSettings)grid.SelectedObject).Label=="Kept" && cancel==form.CancelButton;
    }
    static void Dump(Control c,string indent) {
        log.WriteLine("{0}{1} {2} {3:x} {4:x}",indent,c.GetType().Name,c.Name,GetWindowLongW(c.Handle,-16),GetWindowLongW(c.Handle,-20));
        foreach(Control child in c.Controls) if(child.IsHandleCreated) Dump(child,indent+" ");
    }
    [StructLayout(LayoutKind.Sequential)] struct Box { internal int left,top,right,bottom; }
    [DllImport("user32")] static extern bool GetMenuItemRect(IntPtr w,IntPtr menu,int index,out Box box);
    [DllImport("user32")] static extern bool GetClientRect(IntPtr w,out Box box);
    [DllImport("user32")] static extern int MapWindowPoints(IntPtr w,IntPtr target,ref Box box,int count);
    // Only the original dialog types are instantiated. No connection, real
    // certificate, verification process, external links or affirmative action.
    const string NoticeType="Microsoft.Web.Management.Host.UserInterface.CertificateVerificationBuilder+CertificateVerificationDialog";
    [DllImport("user32")] static extern bool IsWindowEnabled(IntPtr h);
    static Form Notice(IServiceProvider services) {
        return (Form)Activator.CreateInstance(typeof(TaskForm).Assembly.GetType(NoticeType,true),
            services,null,null,System.Net.Security.SslPolicyErrors.RemoteCertificateNameMismatch);
    }
    static bool Details(Form owner,IServiceProvider services) {
        const string sample="Local test details";
        var buttons=owner.Controls.OfType<Button>().ToArray();
        var cancel=owner.CancelButton;
        var link=owner.Controls.OfType<LinkLabel>().Single();
        bool first=false,ok=false;
        using(var child=(Form)Activator.CreateInstance(typeof(TaskForm).Assembly.GetType(
            NoticeType+"+CertificateErrorDetailsDialog",true),services,sample)) {
            var field=child.Controls.OfType<TextBox>().Single();
            var dismiss=child.CancelButton;
            bool painted=false;
            child.Paint+=delegate {
                if(painted || !child.Visible) return;
                painted=true;
                Dump(child,"");
                var menu=GetMenu(child.Handle);
                log.WriteLine("details help={0} modal={1} owner enabled={2} menu={3}",child.HelpButton,child.Modal,
                    IsWindowEnabled(owner.Handle),string.Join(",",Enumerable.Range(0,Math.Max(0,GetMenuItemCount(menu)))
                    .Select(i=>GetMenuItemID(menu,i).ToString("x"))));
                first=Ready(child) && child.Modal && !IsWindowEnabled(owner.Handle);
                SetProp(child.Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",(IntPtr)(first?2:3));
                child.BeginInvoke(new Action(delegate {
                    field.Select(0,5);
                    SendMessageW(child.Handle,0x31a,0,IntPtr.Zero);
                    ok=first && Ready(child) && field.ReadOnly && field.SelectedText=="Local" &&
                        field.Text==sample && dismiss!=null && child.CancelButton==dismiss;
                    log.WriteLine("details first={0} theme and selection={1}",first,ok);
                    if(!ok) { child.Close(); return; }
                    foreach(var key in new[]{Keys.Home,Keys.Enter})
                        PostMessageW(child.Handle,0x100,(int)key,IntPtr.Zero);
                    SendMessageW(child.Handle,0x112,0xf100,IntPtr.Zero);
                }));
            };
            var result=child.ShowDialog(owner);
            log.WriteLine("details result={0} owner restored={1}",result,IsWindowEnabled(owner.Handle));
            ok &= result==DialogResult.Cancel;
        }
        SendMessageW(owner.Handle,0x31a,0,IntPtr.Zero);
        return ok && IsWindowEnabled(owner.Handle) && cancel!=null && cancel==owner.CancelButton &&
            buttons.Length==3 && buttons.All(b=>b.Parent==owner && b.Enabled) && link.Parent==owner && link.Enabled;
    }
    static Form VersionList(VisualServices services) {
        services.UseSampleVersions();
        var type=typeof(TaskForm).Assembly.GetType("Microsoft.Web.Management.Features.ChangeDotNetVersionForm",true);
        return (Form)Activator.CreateInstance(type,System.Reflection.BindingFlags.Instance |
            System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.NonPublic,null,new object[]{services},null);
    }
    static bool CheckVersions(Form form) {
        var combo=(ComboBox)form.Controls.Find("_dotNetVersionComboBox",true).Single();
        var cancel=form.CancelButton;
        var accept=form.AcceptButton;
        log.WriteLine("sample options={0} selected={1} help={2}",combo.Items.Count,combo.SelectedIndex,form.HelpButton);
        if(combo.Items.Count!=2 || combo.SelectedIndex!=0) return false;
        combo.SelectedIndex=1;
        SendMessageW(form.Handle,0x31a,0,IntPtr.Zero);
        bool kept=combo.Enabled && combo.SelectedIndex==1 && cancel==form.CancelButton && accept==form.AcceptButton;
        if(!form.HelpButton) {
            foreach(bool help in new[]{true,false}) {
                form.HelpButton=help;
                Application.DoEvents();
                bool ready=Ready(form);
                log.WriteLine("help changed={0} ready={1} selected={2}",help,ready,combo.SelectedIndex);
                kept &= ready && combo.Enabled && combo.SelectedIndex==1 &&
                    cancel==form.CancelButton && accept==form.AcceptButton;
            }
        }
        combo.SelectedIndex=0;
        return kept && combo.SelectedIndex==0;
    }
    static Form Selection(VisualServices services,bool list) {
        if(list) services.UseLocalPath();
        var type=typeof(TaskForm).Assembly.GetType("Microsoft.Web.Management.Features."+
            (list?"Delegation.CopyDelegationForm":"Administrators.AddAuthorizedUserForm"),true);
        var ctor=type.GetConstructors(System.Reflection.BindingFlags.Instance |
            System.Reflection.BindingFlags.Public | System.Reflection.BindingFlags.NonPublic).Single();
        return (Form)ctor.Invoke(list?
            new object[]{services,null,"Sample",new[]{"Sample","Left","Right"}}:
            new object[]{services,null,false,true});
    }
    static bool CheckSelection(Form form,bool list) {
        var cancel=form.CancelButton;
        var accept=form.AcceptButton;
        bool ok;
        if(list) {
            var choices=(CheckedListBox)form.Controls.Find("_targetPathsCheckedListBox",true).Single();
            if(choices.Items.Count!=2) return false;
            choices.SelectedIndex=1;
            choices.SetItemChecked(0,true);
            SendMessageW(form.Handle,0x31a,0,IntPtr.Zero);
            ok=choices.SelectedIndex==1 && choices.GetItemChecked(0) && !choices.GetItemChecked(1);
            choices.SetItemChecked(0,false);
            ok &= choices.CheckedItems.Count==0;
        } else {
            var options=new[]{"_windowsRadioButton","_iisMgrRadioButton"}.Select(
                name=>(RadioButton)form.Controls.Find(name,true).Single()).ToArray();
            var original=options.Single(b=>b.Checked);
            var other=options.Single(b=>!b.Checked);
            other.PerformClick();
            SendMessageW(form.Handle,0x31a,0,IntPtr.Zero);
            ok=other.Checked && !original.Checked;
            original.PerformClick();
            ok &= original.Checked && !other.Checked;
        }
        return ok && cancel!=null && form.CancelButton==cancel && form.AcceptButton==accept;
    }
    static bool Ready(Form f) {
        var m=GetMenu(f.Handle);
        int red=f.RightToLeftLayout ? 2 : 0;
        Box lamp,title,help,client;
        if(!GetClientRect(f.Handle,out client) || !GetMenuItemRect(f.Handle,m,red,out lamp) ||
            !GetMenuItemRect(f.Handle,m,1,out title)) return false;
        MapWindowPoints(f.Handle,IntPtr.Zero,ref client,2);
        if(!f.HelpButton && !f.RightToLeftLayout) {
            log.WriteLine("client={0} red={1}-{2} title={3} no help",client.left,lamp.left,lamp.right,title.left);
            return (GetWindowLongW(f.Handle,-16)&0xc00000)==0x800000 && GetMenuItemCount(m)==2 &&
                GetMenuItemID(m,0)==0xefa0 && GetMenuItemID(m,1)==0xefa3 &&
                Math.Abs(lamp.left-client.left)<=1 && lamp.left<lamp.right && lamp.right<=title.left &&
                lamp.top==title.top;
        }
        if(!GetMenuItemRect(f.Handle,m,2-red,out help)) return false;
        log.WriteLine("client={0} red={1}-{2} title={3} help={4}",client.left,lamp.left,lamp.right,title.left,help.left);
        return (GetWindowLongW(f.Handle,-16)&0xc00000)==0x800000 && GetMenuItemCount(m)==3 &&
            GetMenuItemID(m,red)==0xefa0 && GetMenuItemID(m,1)==0xefa3 && GetMenuItemID(m,2-red)==0xefa4 &&
            Math.Abs(lamp.left-client.left)<=1 && lamp.left<lamp.right && lamp.right<=title.left &&
            title.right<=help.left && lamp.top==title.top && title.top==help.top;
    }
    static void CheckShell(Form form) {
        var body=form.Controls.Cast<Control>().Single(c=>c.Dock==DockStyle.Fill);
        var menu=body.Controls.OfType<MenuStrip>().Single();
        var status=body.Controls.OfType<StatusStrip>().Single();
        var tree=form.Controls.Find("_treeView",true).Single();
        var original=menu.Items.Cast<ToolStripItem>().ToArray();
        Func<bool> intact=()=>body.Parent==form && menu.Parent==body && status.Parent==body &&
            tree.Visible && menu.Visible && status.Visible && original.Length>0 &&
            menu.Items.Cast<ToolStripItem>().SequenceEqual(original);
        Func<ToolStrip> title=()=>form.Controls.OfType<ToolStrip>().SingleOrDefault(t=>t.Name=="MacdowsTitleLights");
        Func<bool> ready=delegate {
            var bar=title();
            return bar!=null && bar.Visible && bar.Top==form.DisplayRectangle.Top && bar.Bottom==body.Top &&
                bar.Items[0].Name=="MacdowsTitleLight0" && bar.Items.OfType<ToolStripButton>().Count(b=>b.Visible && b.Enabled)==3 &&
                bar.RectangleToScreen(bar.Items[0].Bounds).Left==form.RectangleToScreen(form.DisplayRectangle).Left &&
                (GetWindowLongW(form.Handle,-16)&0xc00000)==0x800000 && intact();
        };
        bool painted=false;
        PaintEventHandler check=delegate {
            if(painted || !form.Visible) return;
            painted=true;
            bool first=ready();
            SetProp(form.Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",(IntPtr)(first?2:3));
            log.WriteLine("first={0} menu={1} tree={2} status={3}",first,original.Length,tree.Visible,status.Visible);
            form.BeginInvoke(new Action(delegate {
                var bar=title();
                if(bar==null) return;
                var state=form.WindowState;
                bool ok=first;
                foreach(int enter in new[]{0x211,0x231,0x1c}) {
                    var r=bar.Items[2].Bounds;
                    var pt=(IntPtr)(((r.Top+r.Height/2)<<16)|(r.Left+r.Width/2));
                    SendMessageW(bar.Handle,0x201,1,pt);
                    bool held=bar.Items[2].Pressed;
                    SendMessageW(form.Handle,(uint)enter,0,IntPtr.Zero);
                    SendMessageW(form.Handle,(uint)(enter==0x1c?enter:enter+1),enter==0x1c?1:0,IntPtr.Zero);
                    SendMessageW(bar.Handle,0x202,0,pt);
                    log.WriteLine("interrupt={0:x} pressed={1} unchanged={2}",enter,held,state==form.WindowState);
                    ok &= held && state==form.WindowState && ready();
                    if(state!=form.WindowState) form.WindowState=state;
                }
                SendMessageW(form.Handle,0x31a,0,IntPtr.Zero);
                bar.Items[2].PerformClick();
                ok &= form.WindowState!=state && ready();
                bar.Items[2].PerformClick();
                ok &= form.WindowState==state && title()==bar;
                log.WriteLine("actions={0} ready={1}",ok,ready());
            }));
        };
        foreach(var c in new Control[]{form,body,menu,status,tree}) c.Paint+=check;
        form.FormClosing+=delegate {
            log.WriteLine("restored="+(title()==null && (GetWindowLongW(form.Handle,-16)&0xc00000)==0xc00000 &&
                body.Top==form.DisplayRectangle.Top && intact()));
        };
        Application.Run(form);
    }
    [STAThread] static int Main(string[] args) {
        Application.EnableVisualStyles();
        Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
        bool notice=args.Length==3 && Path.GetFileName(args[0])=="notice.log";
        using(log=new StreamWriter(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,notice?args[0]:args[0]+".log")))
        try {
            log.AutoFlush=true;
            var services=new VisualServices();
            bool editor=args[0]=="property" || args[0]=="property-label";
            if(args[0]=="shell") {
                using(var container=new ShellServices.Container())
                using(var shell=ShellServices.Create(container)) {
                    CheckShell(shell);
                }
                return 0;
            }
            bool selection=args[0]=="list" || args[0]=="radio";
            bool versions=args[0]=="versions" || args[0]=="versions-nohelp";
            var form=versions ? VersionList(services) : selection ? Selection(services,args[0]=="list") :
                notice ? Notice(services) : editor ? PropertyEditor(services,args[0]=="property-label") :
                args[0]=="wizard" ? (Form)new SampleWizard(services) :
                (Form)Activator.CreateInstance(typeof(TaskForm).Assembly.GetType(
                    "Microsoft.Web.Management.Features.Service.ConnectionRestrictionForm",true),services,true,new ArrayList());
            if(args[0]=="versions-nohelp") form.HelpButton=false;
            if(args[0]=="mirror") {
                form.RightToLeft=RightToLeft.Yes;
                form.RightToLeftLayout=true;
            }
            bool painted=false;
            PaintEventHandler check=delegate {
                if(painted || !form.Visible) return;
                painted=true;
                Dump(form,"");
                bool first=Ready(form);
                log.WriteLine("first="+first);
                SetProp(form.Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",(IntPtr)(first?2:3));
                form.BeginInvoke(new Action(delegate {
                    var wizard=form as SampleWizard;
                    bool ok;
                    if(versions) ok=CheckVersions(form);
                    else if(selection) ok=CheckSelection(form,args[0]=="list");
                    else if(notice) ok=Details(form,services);
                    else if(editor) ok=CheckProperties(form,first);
                    else if(wizard!=null) {
                        ((Button)form.Controls.Find("_nextButton",true)[0]).PerformClick();
                        ok=wizard.TaskCaption=="Second";
                        SendMessageW(form.Handle,0x31a,0,IntPtr.Zero);
                        ((Button)form.Controls.Find("_prevButton",true)[0]).PerformClick();
                        ok &= wizard.TaskCaption=="First";
                        if(first) {
                            foreach(var key in new[]{Keys.Home,Keys.Right,Keys.Right,Keys.Enter})
                                PostMessageW(form.Handle,0x100,(int)key,IntPtr.Zero);
                            SendMessageW(form.Handle,0x112,0xf100,IntPtr.Zero);
                            Application.DoEvents();
                            ok &= SampleWizard.HelpCalls==1;
                        }
                    } else {
                        var radio=(RadioButton)form.Controls.Find("_ipRangeRadioButton",true)[0];
                        radio.PerformClick();
                        SendMessageW(form.Handle,0x31a,0,IntPtr.Zero);
                        ok=radio.Checked && form.Controls.Find("_ipRangeTextBox",true)[0].Enabled;
                    }
                    log.WriteLine("actions={0} ready={1} help={2}",ok,Ready(form),editor?propertyHelp:SampleWizard.HelpCalls);
                    if(notice) {
                        if(!first || !ok || !Ready(form)) { form.Close(); return; }
                        using(var ready=EventWaitHandle.OpenExisting(args[1])) ready.Set();
                        var resume=EventWaitHandle.OpenExisting(args[1]+"-resume");
                        ThreadPool.QueueUserWorkItem(delegate {
                            using(resume) if(resume.WaitOne(4500)) form.BeginInvoke(new Action(delegate {
                                if(GetMenu(form.Handle)!=IntPtr.Zero || (GetWindowLongW(form.Handle,-16)&0xc00000)!=0xc00000)
                                    throw new InvalidOperationException("Owner caption not restored");
                                form.Close();
                            }));
                        });
                    }
                }));
            };
            form.Paint+=check;
            // A fully docked page may cover every pixel of the form itself.
            foreach(Control panel in form.Controls) panel.Paint+=check;
            form.ShowDialog();
            log.WriteLine("closed");
            return 0;
        } catch(Exception ex) { log.WriteLine(ex); return 1; }
    }
}
