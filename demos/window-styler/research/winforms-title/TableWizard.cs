using System;
using System.Drawing;
using System.IO;
using System.Text;
using System.Windows.Forms;
using System.Runtime.InteropServices;

sealed class TableWizard : Form
{
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr h, int index);
    [DllImport("user32.dll")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32")] static extern uint GetMenuState(IntPtr menu,uint id,uint flags);
    [DllImport("user32.dll")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll")] static extern uint GetMenuItemID(IntPtr menu, int item);
    [DllImport("user32.dll")] static extern IntPtr SendMessageW(IntPtr h, int message, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] static extern bool PostMessageW(IntPtr h, int message, IntPtr w, IntPtr l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr h,string key,IntPtr value);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr h,StringBuilder name,int size);

    sealed class ActionControl : Control {
        public void InvokeClick() { OnClick(EventArgs.Empty); }
    }
    readonly ActionControl next=new ActionControl(), back=new ActionControl(), cancel=new ActionControl();
    readonly Label version=new Label {Text="Version"}, progress=new Label {Text="Progress"};
    readonly Panel pages=new Panel();
    readonly TableLayoutPanel top=new TableLayoutPanel(), middle=new TableLayoutPanel(), bottom=new TableLayoutPanel();
    readonly StreamWriter log;
    int checks, failed, forward, backward, cancelled, links, vetoes;
    bool painted, veto;
    TableWizard(StreamWriter output)
    {
        log=output;
        Text="Table wizard";
        FormBorderStyle=FormBorderStyle.FixedSingle;
        MinimizeBox=MaximizeBox=false;
        ClientSize=new Size(570,360);
        top.SetBounds(12,12,520,42);
        middle.SetBounds(12,60,520,205);
        bottom.SetBounds(275,290,260,46);
        version.Location=new Point(12,290);
        progress.Location=new Point(12,320);
        foreach(var panel in new[]{top,middle,bottom}) panel.ColumnCount=2;
        top.Controls.Add(back,0,0);
        top.Controls.Add(new Label {Text="Heading"},1,0);
        middle.Controls.Add(new PictureBox(),0,0);
        middle.Controls.Add(pages,1,0);
        bottom.Controls.Add(next,0,0);
        bottom.Controls.Add(cancel,1,0);
        Controls.AddRange(new Control[]{progress,new PictureBox {Location=new Point(150,285)},middle,bottom,version,top});
        next.Click+=delegate {++forward;pages.Controls.Add(new TextBox {Text="Entry"});};
        back.Click+=delegate {++backward;pages.Controls.Clear();};
        cancel.Click+=delegate {++cancelled;};
        version.Click+=delegate {++links;};
    }
    void Check(bool ok,string label)
    {
        ++checks;
        if(!ok) ++failed;
        log.WriteLine((ok?"PASS ":"FAIL ")+label);
    }
    bool Ready()
    {
        var menu=GetMenu(Handle);
        bool panel=(GetWindowLongW(Handle,-20)&0x40000)!=0;
        return (GetWindowLongW(Handle,-16)&0xc00000)==0x800000 && GetMenuItemCount(menu)==(panel?4:2) &&
            GetMenuItemID(menu,0)==0xefa0 && GetMenuItemID(menu,panel?3:1)==0xefa3 &&
            (!panel || (GetMenuItemID(menu,1)==0xefa1 && GetMenuItemID(menu,2)==0xefa2 &&
                        (GetMenuState(menu,0xefa1,0)&3)!=0 && (GetMenuState(menu,0xefa2,0)&3)!=0));
    }
    void Record(Control c,int depth)
    {
        if (!c.IsHandleCreated) return;
        var name=new StringBuilder(256);
        GetClassNameW(c.Handle,name,name.Capacity);
        log.WriteLine("{0} {1} {2} style={3:x} ex={4:x}",depth,c.GetType().Name,name,
            GetWindowLongW(c.Handle,-16),GetWindowLongW(c.Handle,-20));
        foreach(Control child in c.Controls) Record(child,depth+1);
    }
    protected override void OnPaint(PaintEventArgs e)
    {
        base.OnPaint(e);
        if(painted || !Visible) return;
        painted=true;
        Record(this,0);
        bool ready=Ready();
        SetProp(Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(ready?2:3));
        Check(ready && Controls.Count==6,"first paint with only Close enabled");
        if(ready) BeginInvoke(new Action(Exercise));
    }
    void Exercise()
    {
        var menu=GetMenu(Handle);
        next.InvokeClick();
        var field=(TextBox)pages.Controls[0];
        field.Select(1,3);
        SendMessageW(Handle,0x31a,IntPtr.Zero,IntPtr.Zero);
        Check(Ready() && forward==1 && field.SelectedText=="ntr" && next.Parent==bottom && back.Parent==top,
            "page, theme, editing and action groups");
        back.InvokeClick();
        cancel.InvokeClick();
        InvokeOnClick(version,EventArgs.Empty);
        Check(Ready() && GetMenu(Handle)==menu && pages.Controls.Count==0 && backward==1 && cancelled==1 && links==1,
            "navigation, cancel, link and title identity");
        // Enter the native menu loop only once first-show layout and
        // pending activation have drained on the private desktop.
        Application.Idle+=SelectClose;
    }
    void SelectClose(object sender,EventArgs args)
    {
        Application.Idle-=SelectClose;
        veto=true;
        PostMessageW(Handle,0x100,(IntPtr)Keys.Home,IntPtr.Zero);
        PostMessageW(Handle,0x100,(IntPtr)Keys.Enter,IntPtr.Zero);
        SendMessageW(Handle,0x112,(IntPtr)0xf100,IntPtr.Zero);
    }
    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        if(veto) {
            veto=false;
            ++vetoes;
            e.Cancel=true;
            Check(Ready() && cancelled==1 && forward==1 && backward==1,"veto red without invoking page buttons");
        } else {
            Check(vetoes==1 && GetMenu(Handle)==IntPtr.Zero && (GetWindowLongW(Handle,-16)&0xc00000)==0xc00000 &&
                  Controls.Count==6 && next.Parent==bottom && cancel.Parent==bottom,"restored system caption and body");
            log.WriteLine("checks="+checks+" failed="+failed);
        }
        base.OnFormClosing(e);
    }
    [STAThread] static int Main(string[] args)
    {
        Application.EnableVisualStyles();
        if(args.Length!=1 || args[0]!=Path.GetFileName(args[0]) || !args[0].EndsWith(".log")) return 2;
        var path=Path.Combine(AppDomain.CurrentDomain.BaseDirectory,args[0]);
        using(var output=new StreamWriter(new FileStream(path,FileMode.CreateNew,FileAccess.Write)))
        using(var form=new TableWizard(output)) {
            output.AutoFlush=true;
            Application.Run(form);
            return form.failed==0 && form.checks==5 ? 0 : 1;
        }
    }
}
