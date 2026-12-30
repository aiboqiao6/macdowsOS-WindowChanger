using System;
using System.IO;
using System.Linq;
using System.Drawing;
using System.Threading;
using System.Windows.Forms;
using System.Runtime.InteropServices;

// Replay the observed form roles without running installers or system utilities.
static class CaptionlessForms
{
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr h,string name);
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr h,int index);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h,int msg,int w,int l);
    static StreamWriter log;
    static void Check(bool ok,string name) {
        log.WriteLine((ok?"PASS ":"FAIL ")+name);
        if(!ok) throw new InvalidOperationException(name);
    }
    static long Adapter(Form f) { return GetPropW(f.Handle,"Macdows.WindowStyler.Adapter.v1").ToInt64(); }
    static bool Untouched(Form f,int count) {
        return Adapter(f)==0 && GetMenu(f.Handle)==IntPtr.Zero && f.Controls.Count==count &&
            (GetWindowLongW(f.Handle,-16)&0x80000)==0;
    }
    static void Splash(Form owner,bool tool) {
        using(var f=new Form {FormBorderStyle=FormBorderStyle.None,ControlBox=!tool,
            MaximizeBox=false,MinimizeBox=false,ShowInTaskbar=!tool}) {
            if(tool) f.Paint+=delegate(object s,PaintEventArgs e) { e.Graphics.Clear(Color.SteelBlue); };
            else {
                f.Controls.Add(new PictureBox{Dock=DockStyle.Fill});
                f.Controls.Add(new Label{Dock=DockStyle.Bottom,Text="Loading"});
            }
            f.Show(owner);
            f.Refresh();
            Check(Untouched(f,tool?0:2),"splash remains captionless, painted="+tool);
            if(tool) {
                f.FormBorderStyle=FormBorderStyle.FixedToolWindow;
                SendMessageW(f.Handle,0x31a,0,0);
                f.Refresh();
                Check(!f.ControlBox && Untouched(f,0),"tool style change without window commands");
            }
            f.Close();
        }
    }
    // Some hosts run a splash on its own message loop before showing the wizard.
    static void StartSplash(Form owner) {
        using(var shown=new ManualResetEvent(false)) {
            Form splash=null;
            Exception failure=null;
            var thread=new Thread(new ThreadStart(delegate {
                try {
                    using(splash=new Form {FormBorderStyle=FormBorderStyle.None,MinimizeBox=false,MaximizeBox=false}) {
                        splash.Controls.Add(new PictureBox{Dock=DockStyle.Fill});
                        splash.Controls.Add(new Label{Dock=DockStyle.Bottom,Text="Loading"});
                        splash.Shown+=delegate {
                            splash.Refresh();
                            Check(Untouched(splash,2),"separate STA splash before wizard");
                            shown.Set();
                        };
                        Application.Run(splash);
                    }
                } catch(Exception ex) { failure=ex; shown.Set(); }
            }));
            thread.SetApartmentState(ApartmentState.STA);
            thread.Start();
            if(!shown.WaitOne(3000)) throw new TimeoutException();
            if(failure!=null) throw failure;
            owner.Shown+=delegate {
                splash.BeginInvoke(new Action(splash.Close));
                if(!thread.Join(3000)) throw new TimeoutException();
                if(failure!=null) throw failure;
            };
            Application.Run(owner);
        }
    }
    sealed class ModalTip : Form {
        public bool Dismiss() { return ProcessDialogKey(Keys.Escape); }
    }
    static void Tip(Form owner) {
        using(var f=new ModalTip {FormBorderStyle=FormBorderStyle.None,ControlBox=false,
            MinimizeBox=false,MaximizeBox=false,ShowInTaskbar=false}) {
            var panel=new Panel{Dock=DockStyle.Fill};
            var accept=new Button{Text="OK",Dock=DockStyle.Bottom};
            var text=new RichTextBox{ReadOnly=true,Text="Tip",Dock=DockStyle.Fill};
            panel.Controls.Add(text);
            panel.Controls.Add(accept);
            f.Controls.Add(panel);
            int clicks=0;
            accept.Click+=delegate { ++clicks; f.Close(); };
            f.AcceptButton=f.CancelButton=accept;
            f.Shown+=delegate {
                f.BeginInvoke(new Action(delegate {
                    SendMessageW(f.Handle,0x31a,0,0);
                    Check(Untouched(f,1) && text.Visible && accept.Visible && accept.Enabled &&
                        f.AcceptButton==accept && f.CancelButton==accept,"modal tip retains original action");
                    if(Environment.Is64BitProcess) accept.PerformClick();
                    else Check(f.Dismiss(),"Escape invokes original cancel button");
                }));
            };
            f.ShowDialog(owner);
            Check(clicks==1 && Adapter(owner)==283,"tip dismissed once, wizard retained");
        }
    }
#if GRID_EDITOR
    // Only construct the reviewed editor, with an in-memory empty model.
    // No main window, platform query, setting enumeration or OK handler.
    static void GridEditor(Form owner) {
        var assembly=System.Reflection.Assembly.LoadFrom(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,"editor.dll"));
        var type=assembly.GetType("PowerSettings.PwrSetting",true);
        var model=Activator.CreateInstance(type,Guid.Empty,Guid.Empty);
        var values=type.GetProperty("PossibleValues",System.Reflection.BindingFlags.Instance|
            System.Reflection.BindingFlags.Public|System.Reflection.BindingFlags.NonPublic);
        values.SetValue(model,Activator.CreateInstance(values.PropertyType),null);
        using(var form=(Form)Activator.CreateInstance(assembly.GetType(
            "PowerSettings.HeteroCpuThresholdAddPossibleValueForm",true),model)) {
            var tools=form.Controls.OfType<ToolStrip>().Single();
            var grid=form.Controls.OfType<DataGridView>().Single();
            var cancel=tools.Items["btnCancel"];
            var actions=tools.Items.Cast<ToolStripItem>().ToArray();
            form.Shown+=delegate {
                form.BeginInvoke(new Action(delegate {
                    form.Refresh();
                    Check(!form.ControlBox && Untouched(form,2) && tools.Dock==DockStyle.Bottom &&
                        grid.Dock==DockStyle.Fill && grid.Columns.Count==5 && cancel.Enabled,
                        "no window controls on the original grid editor");
                    SendMessageW(form.Handle,0x31a,0,0);
                    form.Width+=60;
                    Check(Untouched(form,2) && grid.Visible && tools.Visible && grid.Bottom<=tools.Top,
                        "skin and resize keep the bottom actions");
                    form.ControlBox=true;
                    Check(Adapter(form)==283 && (GetWindowLongW(form.Handle,-16)&0xc00000)==0x800000,
                        "first control box intercepted before refresh");
                    form.Refresh();
                    form.BeginInvoke(new Action(delegate {
                        var bar=form.Controls.OfType<ToolStrip>().SingleOrDefault(b=>b.Name=="MacdowsTitleLights");
                        Check(bar!=null && bar.Visible && bar.Left==0 && bar.Top==0 && bar.Bottom<=grid.Top &&
                            bar.Items[0].Name=="MacdowsTitleLight0" && (GetWindowLongW(form.Handle,-16)&0xc00000)==0x800000,
                            "window commands added above the original grid");
                        var old=bar.Items[0];
                        form.ControlBox=false;
                        form.Refresh();
                        old.PerformClick();
                        Check(form.Visible && !bar.Visible && grid.Top==0 && grid.Bottom<=tools.Top &&
                            actions.SequenceEqual(tools.Items.Cast<ToolStripItem>()) && cancel.Enabled,
                            "removed control box retires lights and retains original actions");
                        form.ControlBox=true;
                        Check(bar.Visible && bar.Parent==form && bar.Bottom<=grid.Top && Adapter(form)==283,
                            "re-enable restores a single title before refresh");
                        cancel.PerformClick();
                    }));
                }));
            };
            Check(form.ShowDialog(owner)==DialogResult.Cancel && Adapter(owner)==283,
                "original cancel exits only the editor");
        }
    }
#endif
#if TOGGLE_EDITORS
    static object Create(string type, params object[] args) {
        return Activator.CreateInstance(client.GetType("Microsoft.Tools.TestClient."+type,true),
            System.Reflection.BindingFlags.Instance|System.Reflection.BindingFlags.NonPublic|
            System.Reflection.BindingFlags.Public,null,args,null);
    }
    static System.Reflection.Assembly client;
    static System.Reflection.Assembly Reviewed(string path,string expected) {
        var bytes=File.ReadAllBytes(path);
        using(var sha=System.Security.Cryptography.SHA256.Create())
            Check(BitConverter.ToString(sha.ComputeHash(bytes)).Replace("-","")==expected,"reviewed "+Path.GetFileName(path));
        return System.Reflection.Assembly.Load(bytes);
    }
    static void Editors(Form owner) {
        var mage=Reviewed(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86),
            "Microsoft SDKs/Windows/v10.0A/bin/NETFX 4.8 Tools/mageui.exe"),
            "0259A17EFCC59513FF9D3A45A78AAD511CE547B5C3B544C4A713CDF331D93FE5");
        using(var dialog=(Form)Activator.CreateInstance(mage.GetType("Mage.Pages.RenameForm",true),
            System.Reflection.BindingFlags.Instance|System.Reflection.BindingFlags.NonPublic|
            System.Reflection.BindingFlags.Public,null,new object[]{"Sample"},null)) Toggle(owner,dialog);
        client=Reviewed(Path.Combine(Environment.GetEnvironmentVariable("ProgramW6432"),
            "Microsoft Visual Studio/2022/Community/Common7/IDE/WcfTestClient.exe"),
            "9C099F9F7767D4C43C552D06C05984E432815A2E4FE47EBBA59768C8AEBA1146");
        using(var data=new System.Data.DataSet("Sample")) {
            var table=data.Tables.Add("Items");
            table.Columns.Add("Label");
            table.Rows.Add("Local");
            var member=Create("TypeMemberInfo","Sample",Create("SerializableType",typeof(System.Data.DataSet)));
            var model=Create("Variables.DataSetVariable",member,data);
            using(var editor=(Form)Create("UI.DataSetEditorForm",model,true)) Toggle(owner,editor);
        }
        foreach(Control view in new Control[]{new DataGridView(),new ListBox()}) {
            using(var form=new Form{ControlBox=false,MinimizeBox=false,MaximizeBox=false,
                ShowInTaskbar=false,ShowIcon=false,ClientSize=new Size(360,220)}) {
                view.Anchor=AnchorStyles.Left|AnchorStyles.Top|AnchorStyles.Right|AnchorStyles.Bottom;
                view.Size=new Size(360,165);
                var ok=new Button{Text="OK",Anchor=AnchorStyles.Bottom|AnchorStyles.Right,Left=180,Top=180};
                var cancel=new Button{Text="Cancel",Anchor=ok.Anchor,Left=265,Top=180,DialogResult=DialogResult.Cancel};
                form.Controls.AddRange(new Control[]{view,ok,cancel});
                form.AcceptButton=ok;
                form.CancelButton=cancel;
                Toggle(owner,form);
            }
        }
    }
    [DllImport("user32")] static extern uint GetMenuItemID(IntPtr menu,int index);
    static void Toggle(Form owner,Form f) {
        var original=f.Controls.Cast<Control>().ToArray();
        var dismiss=f.CancelButton;
        var grid=original.OfType<DataGrid>().SingleOrDefault();
        var source=grid==null?null:grid.DataSource;
        var anchors=original.Select(c=>c.Anchor).ToArray();
        f.Shown+=delegate {
            f.BeginInvoke(new Action(delegate {
                f.Refresh();
                log.WriteLine("{0} style={1:x} ex={2:x}",f.GetType().Name,GetWindowLongW(f.Handle,-16),GetWindowLongW(f.Handle,-20));
                Check(!f.ControlBox && Untouched(f,original.Length),"no invented commands");
                SendMessageW(f.Handle,0x31a,0,0);
                Check(Untouched(f,original.Length),"theme keeps original body");
                f.ControlBox=true;
                log.WriteLine("adapter={0} style={1:x} accept={2} cancel={3} owner={4}",Adapter(f),GetWindowLongW(f.Handle,-16),
                    f.AcceptButton!=null,dismiss!=null,f.Owner==owner);
                foreach(var c in original) log.WriteLine("{0} visible={1} dock={2} anchor={5} style={3:x} ex={4:x}",c.GetType().Name,c.Visible,c.Dock,
                    c.IsHandleCreated?GetWindowLongW(c.Handle,-16):0,c.IsHandleCreated?GetWindowLongW(c.Handle,-20):0,c.Anchor);
                var expected=new System.Collections.Generic.List<uint>{0xefa0};
                if(f.MinimizeBox) expected.Add(0xefa1);
                if(f.MaximizeBox) expected.Add(0xefa2);
                expected.Add(0xefa3);
                Check(Adapter(f)==(original.Any(c=>c is DataGrid || c is DataGridView || c is ListBox)?283:301) && expected.Select((id,i)=>GetMenuItemID(GetMenu(f.Handle),i)==id).All(b=>b),
                    "requested commands before paint");
                f.Width+=60;
                SendMessageW(f.Handle,0x31a,0,0);
                Check(expected.Select((id,i)=>GetMenuItemID(GetMenu(f.Handle),i)==id).All(b=>b) &&
                    original.SequenceEqual(f.Controls.Cast<Control>()) && (GetWindowLongW(f.Handle,-16)&0xc00000)==0x800000,
                    "theme and resize retain original controls and retire native buttons");
                Check(anchors.SequenceEqual(original.Select(c=>c.Anchor)) &&
                    (grid==null || (grid.ReadOnly && source!=null && grid.DataSource==source &&
                    !f.Controls["pasteButton"].Visible)), "anchoring and read-only data binding unchanged");
                f.ControlBox=false;
                f.Refresh();
                Check(GetMenu(f.Handle)==IntPtr.Zero && original.SequenceEqual(f.Controls.Cast<Control>()),"withdrawn without body changes");
                f.ControlBox=true;
                SendMessageW(f.Handle,0x31a,0,0);
                Check(GetMenuItemID(GetMenu(f.Handle),0)==0xefa0 && f.CancelButton==dismiss,"re-enabled with original cancel");
                (dismiss ?? (Button)f.Controls["btnCancel"]).PerformClick();
            }));
        };
        Check(f.ShowDialog(owner)==(dismiss==null?DialogResult.No:DialogResult.Cancel) && Adapter(owner)==283,"cancel returns to owner");
    }
#endif
    [STAThread] static int Main(string[] args) {
        if(args.Length!=3 || !args[1].StartsWith("recreate-") || args[2]!="first") return 2;
        Application.EnableVisualStyles();
        Application.SetUnhandledExceptionMode(UnhandledExceptionMode.ThrowException);
        using(log=new StreamWriter(File.Open(args[0],FileMode.CreateNew)))
        using(var owner=new Form{Text="Workflow",ClientSize=new Size(650,450)})
        try {
            log.AutoFlush=true;
            var grid=new TableLayoutPanel{Dock=DockStyle.Fill,ColumnCount=3,RowCount=5};
            var nav=new TableLayoutPanel{Dock=DockStyle.Fill,ColumnCount=2};
            var next=new Button{Text="Next"};
            var cancel=new Button{Text="Cancel"};
            nav.Controls.Add(next,0,0);
            nav.Controls.Add(cancel,1,0);
            grid.Controls.Add(nav,1,4);
            var page=new UserControl{Dock=DockStyle.Fill};
            grid.Controls.Add(page,1,2);
            owner.Controls.Add(grid);
            next.Click+=delegate {
                page.Dispose();
                page=new UserControl{Dock=DockStyle.Fill};
                grid.Controls.Add(page,1,2);
            };
            owner.Shown+=delegate {
                owner.BeginInvoke(new Action(delegate {
                    Check(Adapter(owner)==283,"single fill wizard");
                    var bar=owner.Controls.OfType<ToolStrip>().Single(b=>b.Name=="MacdowsTitleLights");
#if TOGGLE_EDITORS
                    Editors(owner);
#elif GRID_EDITOR
                    GridEditor(owner);
                    using(var hidden=new Form{Text="Details",ControlBox=false}) {
                        var body=new Panel{Dock=DockStyle.Fill};
                        hidden.Controls.Add(body);
                        hidden.Show(owner);
                        hidden.Hide();
                        hidden.ControlBox=true;
                        hidden.Show(owner);
                        var title=hidden.Controls.OfType<ToolStrip>().Single(b=>b.Name=="MacdowsTitleLights");
                        Check(Adapter(hidden)==283 && title.Visible && title.Left==0 && title.Bottom<=body.Top &&
                            (GetWindowLongW(hidden.Handle,-16)&0xc00000)==0x800000,
                            "control box enabled while hidden is ready on reshow");
                        hidden.Close();
                    }
#else
                    if(Environment.Is64BitProcess) Splash(owner,false);
                    Splash(owner,true);
                    Tip(owner);
#endif
                    var old=page;
                    next.PerformClick();
                    SendMessageW(owner.Handle,0x31a,0,0);
                    Check(old.IsDisposed && page.Visible && next.Enabled && cancel.Enabled &&
                        bar.Visible && bar.Parent==owner && Adapter(owner)==283,"workflow replacement retains navigation and lights");
                    using(var ready=EventWaitHandle.OpenExisting(args[1])) ready.Set();
                    var resume=EventWaitHandle.OpenExisting(args[1]+"-resume");
                    ThreadPool.QueueUserWorkItem(delegate {
                        using(resume) if(resume.WaitOne(4500)) {
                            log.WriteLine("controller resumed");
                            owner.BeginInvoke(new Action(delegate {
                                log.WriteLine("closing restored owner");
                                owner.Close();
                            }));
                        }
                    });
                }));
            };
            if(Environment.Is64BitProcess) Application.Run(owner);
            else StartSplash(owner);
            log.WriteLine("complete");
            return 0;
        } catch(Exception ex) { log.WriteLine(ex); return 1; }
    }
}
