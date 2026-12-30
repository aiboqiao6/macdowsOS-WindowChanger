using System;
using System.IO;
using System.Linq;
using System.Threading;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Security.Cryptography;
using System.Windows.Forms;

// Only original designer dialogs run on a private test desktop.
// Never start a comparison or submit or inspect any password.
#if LISTS
using System.Collections.Generic;
using Microsoft.WindowsServerSolutions.MultipointServer.AdminUI.Library;
sealed class LocalQueue : IThreadManager {
    public int Requests;
    public void AddTaskToQueue(string computer, Action<IList<object>> task, IList<object> args) {
        if(!string.IsNullOrEmpty(computer)) throw new InvalidOperationException();
        ++Requests; // Never run the session worker.
    }
}
#endif
static partial class OwnedTemplates
{
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32")] static extern uint GetMenuItemID(IntPtr menu,int index);
    [StructLayout(LayoutKind.Sequential)] struct Box { internal int left,top,right,bottom; }
    [DllImport("user32")] static extern bool GetMenuItemRect(IntPtr window,IntPtr menu,uint item,out Box rect);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr h,int index);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr h,System.Text.StringBuilder name,int length);
    [DllImport("user32")] static extern bool IsWindowEnabled(IntPtr h);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr h,string name);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h,int msg,int w,int l);
    [DllImport("user32")] static extern bool PostMessageW(IntPtr h,int msg,int w,int l);
    static StreamWriter log;
    static bool failed;
    static int Metric(Form f,string key) { return GetPropW(f.Handle,"Macdows.WindowStyler."+key+".v1").ToInt32(); }
    static void Check(bool ok,string action) {
        log.WriteLine((ok?"PASS ":"FAIL ")+action);
        if(!ok) failed=true;
    }
    static ToolStripButton Red(Form form) {
        var bar=form.Controls.OfType<ToolStrip>().SingleOrDefault(b=>b.Name=="MacdowsTitleLights");
        if(bar==null) return null;
        var keys=bar.Items.OfType<ToolStripButton>().Where(b=>b.Available).ToArray();
        if(keys.Length!=1 || keys[0].Name!="MacdowsTitleLight0" || !keys[0].Enabled ||
            bar.RectangleToScreen(keys[0].Bounds).Left!=form.RectangleToScreen(form.DisplayRectangle).Left) return null;
        return keys[0];
    }
    static bool Ready(Form form) {
        if((GetWindowLongW(form.Handle,-16)&0xc00000)!=0x800000 || Metric(form,"AttachTiming")!=1) return false;
        var menu=GetMenu(form.Handle);
        Box red,title;
        return Metric(form,"Adapter")==301 ? GetMenuItemCount(menu)==2 &&
            GetMenuItemID(menu,0)==0xefa0 && GetMenuItemID(menu,1)==0xefa3 &&
            GetMenuItemRect(form.Handle,menu,0,out red) && GetMenuItemRect(form.Handle,menu,1,out title) &&
            red.right>red.left && red.right==title.left :
            Metric(form,"Adapter")==283 && Red(form)!=null;
    }
    static void Run(Form owner,Form f,Button dismiss=null) {
        bool painted=false;
        var accept=f.AcceptButton;
        var cancel=f.CancelButton;
        var body=f.Controls.Cast<Control>().ToArray();
        int closing=0;
        f.FormClosing+=delegate(object sender,FormClosingEventArgs e) {
            log.WriteLine("closing={0} reason={1} result={2}",closing+1,e.CloseReason,f.DialogResult);
            if(++closing==1) {
                e.Cancel=true;
                f.BeginInvoke(new Action(delegate {
                    Check(closing==1 && Ready(f) && f.Visible && f.DialogResult==DialogResult.None,"red close veto");
                    if(dismiss!=null) dismiss.PerformClick();
                    else f.Close();
                }));
            }
        };
        f.Paint+=delegate {
            if(!f.Visible || painted) return;
            painted=true;
            log.WriteLine("form={0} adapter={1} timing={2} style={3:x} dock={4} padding={5} controls={6}",
                f.GetType().Name,Metric(f,"Adapter"),Metric(f,"AttachTiming"),GetWindowLongW(f.Handle,-16),
                body[0].Dock,f.Padding,body.Length);
#if CHOICES
            log.WriteLine("extended={0:x}",GetWindowLongW(f.Handle,-20));
            foreach(var c in body) log.WriteLine("{0} style={1:x}",c.GetType().Name,GetWindowLongW(c.Handle,-16));
            var boxes=body.OfType<CheckBox>().ToArray();
            Check(boxes.Length==3 && accept!=null && cancel!=null,"original options and commands");
            boxes[0].Checked=true;
#endif
            Check(Ready(f) && f.Modal && !IsWindowEnabled(owner.Handle),"first paint, owner unavailable, leading red");
            f.BeginInvoke(new Action(delegate {
                SendMessageW(f.Handle,0x31a,0,0);
                Check(Ready(f) && body.All(c=>c.Parent==f) && f.AcceptButton==accept && f.CancelButton==cancel,
                    "theme refresh retains original controls and actions");
#if CHOICES
                Check(boxes[0].Checked && boxes.All(b=>b.Enabled && b.Visible),"selection survives refresh");
                boxes[0].Checked=false;
#elif TREE_PICKER
                var group=body.OfType<GroupBox>().Single();
                var tree=group.Controls.OfType<TreeView>().Single();
                var actions=group.Controls.OfType<Button>().ToArray();
                Check(tree.SelectedNode!=null && tree.SelectedNode.Text=="Sample" && actions.Length==2 &&
                    actions.Contains(dismiss) && dismiss.Enabled && tree.Visible,"nested selection and actions");
#elif GROUP_FIELDS
                Check(GroupIntact(f),"grouped controls and data survive theme");
#elif LISTS
                ExerciseList(f);
#endif
                if(Ready(f)) {
                    if(Metric(f,"Adapter")==283) {
                        var red=Red(f);
                        var bounds=red.Bounds;
                        int point=((bounds.Top+bounds.Height/2)<<16)|(bounds.Left+bounds.Width/2);
                        var target=red.Owner.Handle;
                        SendMessageW(target,0x201,1,point);
                        SendMessageW(target,0x202,0,point);
                    }
                    else {
                        PostMessageW(f.Handle,0x100,(int)Keys.Home,0);
                        PostMessageW(f.Handle,0x100,(int)Keys.Enter,0);
                        SendMessageW(f.Handle,0x112,0xf100,0);
                    }
                }
                else { closing=1; f.Close(); }
            }));
        };
        var result=f.ShowDialog(owner);
        #if CHOICES || TREE_PICKER
        Check(dismiss!=null && result==DialogResult.Cancel,"original Cancel command");
#else
        if(dismiss!=null) Check(result==DialogResult.No,"original No command");
#endif
        Check(painted && closing==2 && IsWindowEnabled(owner.Handle) && Metric(owner,"Adapter")==283,
            "dialog dismissed and owner session intact");
    }

#if LISTS
    static readonly LocalQueue queue = new LocalQueue();
    static void ExerciseList(Form f) {
        if(f.GetType().Name=="CloseApplicationsOnSessionDialog") {
            var list=(CheckedListBox)f.Controls.Find("lbApplications",true).Single();
            var close=(Button)f.Controls.Find("btnCloseApplication",true).Single();
            var refresh=(Button)f.AcceptButton;
            list.Items.Add("Local test");
            list.SetItemChecked(0,true);
            Check(close.Enabled && queue.Requests==1,"selection enables original body action");
            list.SetItemChecked(0,false);
            refresh.PerformClick();
            Check(!close.Enabled && queue.Requests==2 && Ready(f),"clear and refresh without session work");
        } else {
            var entry=(ComboBox)f.Controls.Find("cbApplication",true).Single();
            entry.Focus();
            entry.Text="Local test";
            Check(((Button)f.AcceptButton).Enabled && Ready(f),"entry enables original OK");
            entry.Text="";
            Check(!((Button)f.AcceptButton).Enabled && Ready(f),"empty entry disables original OK");
        }
    }
#endif
    static Form Create(Assembly module,string name,bool options) {
        var type=module.GetType((options?"Microsoft.WindowsServerSolutions.MultipointServer.MPDashboard.":
            "ProdianceExcelCompare.")+name,true);
        var ctor=type.GetConstructors(BindingFlags.Public|BindingFlags.NonPublic|BindingFlags.Instance).Single();
        object[] values=new object[0];
        if(name=="Password") values=new object[]{"blank.xlsx"};
        if(name=="ChangeThumbnailSizeDialog") values=new[]{Enum.GetValues(ctor.GetParameters().Single().ParameterType).GetValue(0)};
        if(name=="MessageForBlockedSessionsDlg") values=new object[]{(uint)0};
#if LISTS
        // Do not enter the busy state for a refresh that will never run.
        if(name=="CloseApplicationsOnSessionDialog")
            values=new object[]{new WmsStatus(),new Action<Action>(delegate(Action ignored){}),queue};
#endif
        return (Form)ctor.Invoke(values);
    }

    [STAThread] static int Main(string[] args) {
        if(args.Length!=3 || args[2]!="first" || !args[1].StartsWith("recreate-")) return 2;
#if CHOICES || TREE_PICKER || GROUP_FIELDS
        var path=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86),
            "Microsoft SDKs/Windows/v10.0A/bin/NETFX 4.8 Tools/SvcConfigEditor.exe");
        var expected="8ECCB68A97C0A8A0D13627C965012F6EF3F976BCCF41062A10EFD0BC8AECAA00";
#elif DESIGNER
        var path=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"Microsoft.VisualStudio.Web.dll");
        var expected="488C0DC93D0327C9D50B27139D1F3F9859D1F60B89D4489BBCE20CBEADE24B21";
#elif TOOL
        var path=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),@"IIS Express\iisexpresstray.dll");
        var expected=Environment.Is64BitProcess?"04F1337DD1884FBC13CD0CFE52BD6DDD36CC64B1C15E40ABA1E30F3C2789C370":
            "731304EBB461EF5BAE6401821B706DB6D7F1D07C2B546A16E3B9DBC0F9E945EF";
#else
        bool options=Environment.Is64BitProcess;
        var path=Path.Combine(Environment.GetEnvironmentVariable(options?"ProgramFiles":"ProgramW6432"),
            options?@"Windows MultiPoint Server\WmsDashboard.exe":@"Microsoft Office\root\vfs\ProgramFilesX86\Microsoft Office\Office16\DCF\SPREADSHEETCOMPARE.EXE");
        var expected=options?"36057B11FFCBF0EBA7CD0737014BB139C40279EE900841AECC7B02AD1EF56311":
            "CEB59F3528A5431D599A8A5BB9E41F97DCBC49E4D1CDB08EB71BF7739069F53E";
#endif
        using(var stream=File.OpenRead(path))
        using(var sha=SHA256.Create())
            if(BitConverter.ToString(sha.ComputeHash(stream)).Replace("-","")!=expected) return 3;
        Application.EnableVisualStyles();
        Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
        using(log=new StreamWriter(File.Open(args[0],FileMode.CreateNew)))
        try {
            log.AutoFlush=true;
            var module=Assembly.LoadFrom(path);
            using(var owner=new Form { Text="Owned forms" }) {
                owner.Controls.Add(new Panel { Dock=DockStyle.Fill });
                bool first=true;
                owner.Paint+=delegate {
                    if(!first || !owner.Visible) return;
                    first=false;
                    Check(Metric(owner,"Adapter")==283 && Metric(owner,"AttachTiming")==1,"owner first paint");
                    owner.BeginInvoke(new Action(delegate {
#if GROUP_FIELDS
                        RunGroupFields(owner,module);
#elif TREE_PICKER
                        var type=module.GetType("Microsoft.Tools.ServiceModel.ConfigurationEditor.UI.ComPlusConfigurationSelectionForm",true);
                        using(var picker=(Form)Activator.CreateInstance(type,true)) {
                            // Keep the real controls and cancel event, without querying COM+ or reading configurations.
                            var load=type.GetMethod("COMPlusConfigurationSelectionForm_Load",BindingFlags.Instance|BindingFlags.NonPublic);
                            picker.Load-=(EventHandler)Delegate.CreateDelegate(typeof(EventHandler),picker,load);
                            var group=picker.Controls.OfType<GroupBox>().Single();
                            var tree=group.Controls.OfType<TreeView>().Single();
                            tree.SelectedNode=tree.Nodes.Add("Sample");
                            picker.Shown+=delegate {
                                foreach(Control c in picker.Controls.Cast<Control>().Concat(group.Controls.Cast<Control>())) {
                                    var name=new System.Text.StringBuilder(256);
                                    GetClassNameW(c.Handle,name,256);
                                    log.WriteLine("{0} {1} {2:x}/{3:x}",c.GetType().Name,name,GetWindowLongW(c.Handle,-16),GetWindowLongW(c.Handle,-20));
                                }
                            };
                            Run(owner,picker,group.Controls.OfType<Button>().Single(b=>b.Name=="buttonCancel"));
                        }
#elif CHOICES
                        var type=module.GetType("Microsoft.Tools.ServiceModel.ConfigurationEditor.UI.MessageLoggingSettingForm",true);
                        using(var choices=(Form)Activator.CreateInstance(type,true)) {
                            Run(owner,choices,(Button)choices.CancelButton);
                        }
#elif DESIGNER
                        RunDesigner(owner,module);
#elif TOOL
                        var type=module.GetType("Microsoft.IisExpress.SysTray.SysTrayMessageDlg",true);
                        using(var tool=(Form)Activator.CreateInstance(type,"Sample","Local test")) {
                            log.WriteLine("border={0} control={1} min={2} max={3}",tool.FormBorderStyle,tool.ControlBox,
                                tool.MinimizeBox,tool.MaximizeBox);
                            var no=(Button)tool.Controls.Find("buttonNo",true).Single();
                            Run(owner,tool,no);
                        }
#else
#if LISTS
                        var names=new[]{"CloseApplicationsOnSessionDialog","LaunchApplicationOnSessionsDialog"};
#elif PROGRESS_ONLY
                        var names=new[]{"CompareProgress"};
#else
                        var names=options?new[]{"ChangeThumbnailSizeDialog","MessageForBlockedSessionsDlg"}:
                            new[]{"AboutBox1","Password"};
#endif
                        foreach(var name in names) {
                            log.WriteLine("creating="+name);
                            try {
                                using(var dialog=Create(module,name,options)) {
                                    log.WriteLine("created={0} count={1}",name,dialog.Controls.Count);
                                    Run(owner,dialog);
                                }
                            } catch(Exception e) {
                                log.WriteLine(e);
                                failed=true;
                                break;
                            }
                        }
#endif
                        using(var ready=EventWaitHandle.OpenExisting(args[1])) ready.Set();
                        var resume=EventWaitHandle.OpenExisting(args[1]+"-resume");
                        ThreadPool.QueueUserWorkItem(delegate {
                            using(resume) if(resume.WaitOne(4500)) owner.BeginInvoke(new Action(owner.Close));
                        });
                    }));
                };
                owner.FormClosing+=delegate {
                    Check(Metric(owner,"Adapter")==0 && (GetWindowLongW(owner.Handle,-16)&0xc00000)==0xc00000,
                        "owner restored");
                };
                Application.Run(owner);
            }
            log.WriteLine(failed?"failed":"complete");
            return failed?1:0;
        } catch(Exception error) { log.WriteLine(error); return 1; }
    }
}
