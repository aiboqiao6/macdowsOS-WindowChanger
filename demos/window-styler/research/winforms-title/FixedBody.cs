using System;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Reflection;
using System.Security.Cryptography;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Forms;

// Fixed forms with anchored content containers. The test never opens
// a real document, starts a service or sends input to the active desktop.
sealed class FixedBody : Form
{
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr window);
    [DllImport("user32")] static extern uint GetMenuState(IntPtr menu,uint id,uint flags);
    [DllImport("user32")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32")] static extern uint GetMenuItemID(IntPtr menu,int index);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr window,int key);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr w,StringBuilder name,int capacity);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr w,string key,IntPtr v);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr w,uint msg,IntPtr param,IntPtr data);
    [DllImport("user32")] static extern bool PostMessageW(IntPtr w,uint msg,IntPtr param,IntPtr data);
    readonly StreamWriter log;
    readonly Control body;
    readonly Button apply=new Button { Text="Apply" };
    readonly Button cancel=new Button { Text="Cancel" };
    readonly TextBox edit=new TextBox { Text="Keep selection", ReadOnly=true };
    readonly RadioButton choice=new RadioButton { Text="Second" };
    readonly ComboBox combo=new ComboBox { DropDownStyle=ComboBoxStyle.DropDownList };
    readonly CheckedListBox list=new CheckedListBox();
    readonly RichTextBox rich=new RichTextBox { Text="Keep selection", ReadOnly=true, DetectUrls=false };
    readonly PictureBox icon=new PictureBox { Image=SystemIcons.Information.ToBitmap(), SizeMode=PictureBoxSizeMode.AutoSize };
    readonly Button sideAction=new Button { Text="Extra" };
    readonly ComboBox targetChoice=new ComboBox();
    int sideClicks;
    readonly string mode;
    bool painted, veto;
    int checks,failed,applied,cancelled,vetoes,helpRequests;

    FixedBody(string kind,StreamWriter output)
    {
        log=output;
        mode=kind;
        Text="Anchored "+mode;
        ClientSize=new Size(420,240);
        var tabs=kind=="tabs" || kind=="help";
        FormBorderStyle=tabs ? FormBorderStyle.FixedDialog : FormBorderStyle.FixedSingle;
        MaximizeBox=false;
        MinimizeBox=kind=="tabs" || kind=="wizardpage" || kind=="minoptions";
        HelpButton=kind=="help";
        HelpButtonClicked+=delegate(object sender,System.ComponentModel.CancelEventArgs e) {
            ++helpRequests;
            log.WriteLine("HelpButtonClicked {0}",helpRequests);
            e.Cancel=true;
        };
        if(kind=="rich") {
            FormBorderStyle=FormBorderStyle.Sizable;
            body=rich;
            icon.Location=new Point(12,12);
            Controls.Add(icon);
        } else if(tabs) {
            var pages=new TabControl();
            pages.TabPages.Add("General");
            pages.TabPages.Add("Details");
            var fields=new FlowLayoutPanel { Dock=DockStyle.Fill };
            fields.Controls.Add(edit);
            pages.TabPages[0].Controls.Add(fields);
            body=pages;
        } else if(kind=="wizardpage") {
            // The designer creates the ordinary actions first. Load may hide
            // them and insert a UserControl with its own commands.
            body=new UserControl();
            combo.Items.AddRange(new object[]{"First","Second"});
            Controls.Add(combo);
            Load+=delegate {
                apply.Hide();
                cancel.Hide();
                var fields=new FlowLayoutPanel { Dock=DockStyle.Top };
                fields.Controls.AddRange(new Control[]{choice,sideAction});
                sideAction.Click+=delegate { ++sideClicks; };
                body.Controls.AddRange(new Control[]{fields,new Label { Text="Options", Top=100 }});
                Controls.Add(body);
                body.BringToFront();
                log.WriteLine("hidden action handle={0}",apply.IsHandleCreated);
            };
        } else if(kind=="options" || kind=="minoptions") {
            body=new GroupBox { Text="Input" };
            combo.Items.AddRange(new object[]{"First","Second"});
            combo.Location=new Point(10,24);
            choice.Location=new Point(10,66);
            body.Controls.AddRange(new Control[]{combo,choice});
            var other=new GroupBox { Text="Output", Left=218, Top=10, Width=184, Height=168 };
            sideAction.Location=new Point(10,24);
            sideAction.Click+=delegate { ++sideClicks; };
            other.Controls.Add(sideAction);
            Controls.Add(other);
        } else if(kind=="selectors") {
            FormBorderStyle=FormBorderStyle.FixedDialog;
            var side=new FlowLayoutPanel { Dock=DockStyle.Right, Width=90 };
            side.Controls.Add(sideAction);
            side.Controls.Add(new Button { Text="Details", Enabled=false });
            sideAction.Click+=delegate { ++sideClicks; };
            Controls.Add(side);
            var table=new TableLayoutPanel { ColumnCount=2, RowCount=2 };
            combo.DropDownStyle=ComboBoxStyle.DropDown;
            combo.Items.AddRange(new object[]{"First","Second"});
            table.Controls.Add(new Label { Text="Source" },0,0);
            table.Controls.Add(combo,1,0);
            table.Controls.Add(new Label { Text="Target" },0,1);
            table.Controls.Add(targetChoice,1,1);
            body=table;
        } else if(kind=="grouped") {
            var side=new Panel { Dock=DockStyle.Right, Width=90 };
            side.Controls.Add(sideAction);
            sideAction.Click+=delegate { ++sideClicks; };
            for(int i=1;i<6;i++) side.Controls.Add(new Button { Top=i*32, Text="Action "+i });
            Controls.Add(side);
            body=new GroupBox { Text="Settings", TabStop=false };
            var table=new TableLayoutPanel { Dock=DockStyle.Fill, ColumnCount=3, RowCount=3 };
            body.Controls.Add(table);
            for(int i=0;i<9;i++) {
                var cell=new Panel { Size=new Size(95,40) };
                if(i==0) cell.Controls.Add(choice);
                else if(i==1) cell.Controls.Add(new NumericUpDown());
                else cell.Controls.Add(new Label { Text="Option "+i });
                table.Controls.Add(cell,i%3,i/3);
            }
        } else if(kind=="radio") {
            body=new Panel { Dock=DockStyle.Top };
            body.Controls.Add(new Label { Text="Choice" });
            body.Controls.Add(new RadioButton { Text="First", Top=32, Checked=true });
            choice.Top=64;
            body.Controls.Add(choice);
        } else {
            var table=new TableLayoutPanel { ColumnCount=2, RowCount=2 };
            table.Controls.Add(new Label { Text="Selection" },0,0);
            if(kind=="combo") {
                combo.Items.AddRange(new object[]{"First","Second"});
                table.Controls.Add(combo,1,0);
            } else if(kind=="list") {
                list.Items.AddRange(new object[]{"First","Second"});
                table.Controls.Add(list,1,0);
                table.Controls.Add(new Button { Text="Reload" },0,1);
            } else throw new ArgumentException("unknown mode");
            body=table;
        }
        if(kind=="rich") body.SetBounds(55,10,350,168);
        else body.SetBounds(10,10,395,168);
        if(kind=="options" || kind=="minoptions") body.Width=190;
        apply.Location=new Point(230,195);
        cancel.Location=new Point(320,195);
        apply.Click+=delegate { ++applied; };
        cancel.Click+=delegate { ++cancelled; };
        if(kind=="grouped" || kind=="selectors") {
            body.Width=310;
            apply.Left=110;
            cancel.Left=200;
        }
        if(kind!="wizardpage") Controls.Add(body);
        Controls.Add(apply);
        if(!tabs && kind!="rich") {
            Controls.Add(cancel);
            CancelButton=cancel;
        }
        AcceptButton=apply;
    }

    bool Ready()
    {
        var menu=GetMenu(Handle);
        bool full=!MinimizeBox && !HelpButton && FormBorderStyle!=FormBorderStyle.Sizable &&
                  (GetWindowLongW(Handle,-20)&0x40000)!=0 && mode!="help";
        int lights=full || MinimizeBox ? 3 : 1;
        if(MinimizeBox && (GetMenuItemID(menu,2)!=0xefa2 || (GetMenuState(menu,0xefa1,0)&3)!=0 ||
                           (GetMenuState(menu,0xefa2,0)&3)==0)) return false;
        if (full && (GetMenuItemID(menu,2)!=0xefa2 || (GetMenuState(menu,0xefa1,0)&3)==0 ||
                     (GetMenuState(menu,0xefa2,0)&3)==0)) return false;
        return (GetWindowLongW(Handle,-16)&0xc00000)==0x800000 &&
            GetMenuItemCount(menu)==lights+1+(HelpButton?1:0) && GetMenuItemID(menu,0)==0xefa0 &&
            (!HelpButton || GetMenuItemID(menu,lights+1)==0xefa4) &&
            (lights==1 || GetMenuItemID(menu,1)==0xefa1) && GetMenuItemID(menu,lights)==0xefa3;
    }
    void Check(bool ok,string test)
    {
        log.WriteLine((ok?"PASS ":"FAIL ")+test);
        ++checks;
        if(!ok) ++failed;
    }
    void Record(Control item)
    {
        if(!item.IsHandleCreated) return;
        var n=new StringBuilder(256);
        GetClassNameW(item.Handle,n,n.Capacity);
        log.WriteLine("{0} {1} style={2:x} ex={3:x}",item.GetType().Name,n,
            GetWindowLongW(item.Handle,-16),GetWindowLongW(item.Handle,-20));
    }
    protected override void OnPaint(PaintEventArgs e)
    {
        base.OnPaint(e);
        if(painted || !Visible) return;
        painted=true;
        Record(this);
        Record(body);
        foreach(Control c in body.Controls) Record(c);
        if(mode=="grouped") foreach(Control c in Controls) {
            Record(c);
            if(c is Panel) foreach(Control b in c.Controls) Record(b);
        }
        log.WriteLine("menu={0} min={1:X} max={2:X}",GetMenuItemCount(GetMenu(Handle)),
            GetMenuState(GetMenu(Handle),0xefa1,0),GetMenuState(GetMenu(Handle),0xefa2,0));
        var ready=Ready();
        SetProp(Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(ready?2:3));
        Check(ready,"first paint matches original command set");
        if(ready) BeginInvoke(new Action(Exercise));
    }
    bool Saved()
    {
        if(body is TabControl) return ((TabControl)body).SelectedIndex==0 && edit.SelectedText=="selection";
        if(mode=="rich") return rich.SelectedText=="selection" && rich.ReadOnly && icon.Parent==this && icon.Visible;
        if(mode=="wizardpage") return choice.Checked && sideClicks==1 && sideAction.Parent.Parent==body &&
            apply.Visible && !cancel.Visible && combo.SelectedIndex==1;
        if(mode=="grouped") return choice.Checked && sideClicks==1 && sideAction.Parent.Parent==this &&
            choice.Parent.Parent.Parent==body && sideAction.Enabled;
        if(mode=="selectors") return sideClicks==1 && sideAction.Parent.Parent==this &&
            targetChoice.Text=="Local" && targetChoice.Parent==body && combo.SelectedIndex==1;
        if(mode=="options" || mode=="minoptions") return combo.SelectedIndex==1 && choice.Checked &&
            sideClicks==1 && sideAction.Parent.Parent==this && combo.Parent==body && choice.Parent==body &&
            body.Bounds==new Rectangle(10,10,190,168) && ClientSize==new Size(420,240);
        if(mode=="radio") return choice.Checked;
        if(mode=="list") return list.GetItemChecked(1);
        return combo.SelectedIndex==1;
    }
    void Exercise()
    {
        var menu=GetMenu(Handle);
        if(body is TabControl) {
            var tabs=(TabControl)body;
            tabs.SelectedIndex=1;
            tabs.SelectedIndex=0;
            edit.Select(5,9);
        } else if(mode=="rich") rich.Select(5,9);
        else if(mode=="wizardpage") {
            choice.PerformClick();
            sideAction.PerformClick();
            combo.SelectedIndex=1;
            body.Hide();
            apply.Show();
            body.Show();
            choice.Select();
        }
        else if(mode=="grouped") {
            sideAction.PerformClick();
            // Enter targets a focused button before the form's AcceptButton.
            choice.Select();
            choice.PerformClick();
            log.WriteLine("checked={0} side={1} focused={2}",choice.Checked,sideClicks,choice.Focused);
        }
        else if(mode=="selectors") {
            combo.SelectedIndex=1;
            targetChoice.Text="Local";
            sideAction.PerformClick();
            targetChoice.Select(); // Return Enter to the form's AcceptButton.
            log.WriteLine("source={0} target={1} side={2}",combo.SelectedIndex,targetChoice.Text,sideClicks);
        }
        else if(mode=="options" || mode=="minoptions") {
            combo.SelectedIndex=1;
            sideAction.PerformClick();
            choice.Select();
            choice.PerformClick();
            log.WriteLine("client={0} body={1} side={2}",ClientSize,body.Bounds,sideClicks);
        }
        else if(mode=="radio") choice.Checked=true;
        else if(mode=="list") list.SetItemChecked(1,true);
        else combo.SelectedIndex=1;
        Check(ProcessDialogKey(Keys.Enter) && applied==1 && Saved(),"default button and body selection");
        SendMessageW(Handle,0x31a,IntPtr.Zero,IntPtr.Zero);
        Check(Ready() && menu==GetMenu(Handle) && body.Parent==this && Saved(),"theme, body selection and title identity");
        if(mode=="help") {
            SelectTitleKey(2);
            Application.DoEvents();
            Check(helpRequests==1 && applied==1 && Saved(),"original HelpButtonClicked may cancel");
            HelpButton=false;
            Check(Ready() && !HelpButton && Saved(),"drop only help");
            HelpButton=true;
            SelectTitleKey(2);
            Application.DoEvents();
            Check(Ready() && helpRequests==2 && applied==1 && Saved(),"restored help and page selection");
            // Hold a selection across a full withdraw/return in the menu loop.
            SendMessageW(Handle,0x211,IntPtr.Zero,IntPtr.Zero); // WM_ENTERMENULOOP
            SendMessageW(Handle,0x11f,(IntPtr)0xefa4,GetMenu(Handle));
            HelpButton=false;
            HelpButton=true;
            SendMessageW(Handle,0x11f,(IntPtr)(-65536),IntPtr.Zero);
            SendMessageW(Handle,0x212,IntPtr.Zero,IntPtr.Zero);
            SendMessageW(Handle,0x111,(IntPtr)0xefa4,IntPtr.Zero);
            Check(Ready() && helpRequests==2 && Saved(),"withdrawn help rejects stale command");
            using(var business=new MainMenu(new[]{new MenuItem("&File",new[]{new MenuItem("&Preview")})})) {
                Menu=business;
                Check(GetMenu(Handle)==business.Handle && GetMenuItemCount(business.Handle)==1 &&
                    (GetWindowLongW(Handle,-16)&0xc00000)==0xc00000 && Saved(),"late business menu keeps its first item");
                Menu=null;
            }
            Check(Ready() && Saved(),"resume after business menu leaves");
        }
        veto=true;
        SelectTitleKey(0);
    }
    void SelectTitleKey(int index)
    {
        PostMessageW(Handle,0x100,(IntPtr)Keys.Home,IntPtr.Zero);
        for(int i=0;i<index;++i) PostMessageW(Handle,0x100,(IntPtr)Keys.Right,IntPtr.Zero);
        PostMessageW(Handle,0x100,(IntPtr)Keys.Enter,IntPtr.Zero);
        SendMessageW(Handle,0x112,(IntPtr)0xf100,IntPtr.Zero);
    }
    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        if(veto) {
            veto=false;
            e.Cancel=true;
            ++vetoes;
            Check(Ready() && applied==1 && cancelled==0 && Saved(),"red veto independent of body actions");
        } else {
            Check(vetoes==1 && GetMenu(Handle)==IntPtr.Zero && (GetWindowLongW(Handle,-16)&0xc00000)==0xc00000 &&
                (mode!="help" || (helpRequests==2 && (GetWindowLongW(Handle,-20)&0x400)!=0)) &&
                AcceptButton==apply && (body is TabControl || mode=="rich" || CancelButton==cancel) && Saved(),"native restoration and selection");
            log.WriteLine("checks={0} failed={1}",checks,failed);
        }
        base.OnFormClosing(e);
    }
    // Instantiate the installed designer form in this isolated test process.
    // Do not start the editor, execute a script, follow a link or induce a fault.
    static int InstalledTemplate(StreamWriter log)
    {
        var path=Path.Combine(Environment.SystemDirectory,@"WindowsPowerShell\v1.0\PowerShell_ISE.exe");
        var expected=Environment.Is64BitProcess
            ? "6F22833A6EDAE0EFE2EF65FC6F5B95FA43049E33547492E1AF190FDA0CD560A1"
            : "6D17A7424654B7BA1B4F70190CD345635055C785A0583554C816579AA842863E";
        using(var file=File.OpenRead(path))
        using(var hash=SHA256.Create()) {
            if(BitConverter.ToString(hash.ComputeHash(file)).Replace("-","")!=expected) return 3;
        }
        var type=Assembly.LoadFrom(path).GetType("Microsoft.Windows.PowerShell.GuiExe.Internal.WPFError",true);
        using(var form=(Form)Activator.CreateInstance(type,true)) {
            var children=form.Controls.Cast<Control>().ToArray();
            var text=children.OfType<RichTextBox>().Single();
            var ok=children.OfType<Button>().Single();
            var image=children.OfType<PictureBox>().Single();
            bool painted=false,ready=false,restored=false;
            log.WriteLine("sha256={0} type={1} border={2} control={3} min={4} max={5}",expected,type.FullName,
                form.FormBorderStyle,form.ControlBox,form.MinimizeBox,form.MaximizeBox);
            form.Paint+=delegate {
                if(painted || !form.Visible) return;
                painted=true;
                var menu=GetMenu(form.Handle);
                int slots=1+(form.MinimizeBox?1:0)+(form.MaximizeBox?1:0);
                if(slots==1 && (GetWindowLongW(form.Handle,-20)&0x40000)!=0 &&
                   (GetWindowLongW(form.Handle,-16)&0x40000)==0) slots=3;
                ready=(GetWindowLongW(form.Handle,-16)&0xc00000)==0x800000 &&
                    GetMenuItemCount(menu)==slots+1 && GetMenuItemID(menu,0)==0xefa0 &&
                    GetMenuItemID(menu,slots)==0xefa3 && ok.Visible && ok.Enabled && image.Visible && text.Visible;
                SetProp(form.Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(ready?2:3));
                log.WriteLine("first={0} style={1:x} slots={2} button={3} image={4} text={5}",ready,
                    GetWindowLongW(form.Handle,-16),GetMenuItemCount(menu),ok.Enabled,image.Visible,text.Visible);
            };
            form.FormClosing+=delegate {
                restored=GetMenu(form.Handle)==IntPtr.Zero && (GetWindowLongW(form.Handle,-16)&0xc00000)==0xc00000 &&
                    ok.Parent==form && image.Parent==form && text.Parent==form;
                log.WriteLine("restored={0}",restored);
            };
            Application.Run(form);
            log.WriteLine("checks=2 failed={0}",(ready?0:1)+(restored?0:1));
            return ready && restored ? 0 : 1;
        }
    }
    [STAThread] static int Main(string[] args)
    {
        if(args.Length!=2 || args[1]!=Path.GetFileName(args[1]) || !args[1].EndsWith(".log")) return 2;
        Application.EnableVisualStyles();
        var path=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,args[1]);
        using(var log=new StreamWriter(new FileStream(path,FileMode.CreateNew,FileAccess.Write)))
        {
            log.AutoFlush=true;
            if(args[0]=="installed") return InstalledTemplate(log);
            using(var form=new FixedBody(args[0],log)) {
                Application.Run(form);
                return form.checks==(form.mode=="help"?11:5) && form.failed==0 ? 0 : 1;
            }
        }
    }
}
