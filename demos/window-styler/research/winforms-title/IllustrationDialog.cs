using System;
using System.Drawing;
using System.IO;
using System.Windows.Forms;
using System.Text;
using System.Runtime.InteropServices;

// Anchored information and choice dialogs. Only in-process callbacks are used.
sealed class IllustrationDialog : Form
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
    readonly bool options;
    readonly Label label=new Label { AutoSize=true, Left=70, Top=10 };
    readonly LinkLabel link=new LinkLabel { AutoSize=true, Left=70, Top=50 };
    readonly RadioButton first=new RadioButton { Text="First", Left=70, Top=12, Checked=true };
    readonly RadioButton second=new RadioButton { Text="Second", Left=70, Top=64 };
    readonly Button accept=new Button { Text="Done", Left=70, Top=120, FlatStyle=FlatStyle.Flat };
    bool painted,veto;
    int actions,checks,failed;
    IllustrationDialog(StreamWriter output,bool choices) {
        log=output;
        options=choices;
        Text=choices ? "Choose" : "About";
        ClientSize=new Size(310,180);
        MinimizeBox=MaximizeBox=false;
        FormBorderStyle=choices ? FormBorderStyle.FixedDialog : FormBorderStyle.FixedSingle;
        ShowIcon=ShowInTaskbar=choices;
        Controls.Add(Picture(10));
        if(choices) {
            Controls.AddRange(new Control[]{first,Picture(62),second,accept});
            AcceptButton=CancelButton=accept;
            accept.Click+=delegate { ++actions; };
        } else {
            Controls.AddRange(new Control[]{label,link});
            link.LinkClicked+=delegate { ++actions; };
        }
    }
    static PictureBox Picture(int top) {
        return new PictureBox { Image=SystemIcons.Information.ToBitmap(), Top=top, Left=12,
            TabStop=false, SizeMode=PictureBoxSizeMode.AutoSize };
    }
    void Check(bool ok,string item) {
        log.WriteLine((ok?"PASS ":"FAIL ")+item);
        ++checks;
        if(!ok) ++failed;
    }
    bool Ready() {
        var menu=GetMenu(Handle);
        bool panel=(GetWindowLongW(Handle,-20)&0x40000)!=0;
        return (GetWindowLongW(Handle,-16)&0xc00000)==0x800000 && GetMenuItemCount(menu)==(panel?4:2) &&
            GetMenuItemID(menu,0)==0xefa0 && GetMenuItemID(menu,panel?3:1)==0xefa3 &&
            (!panel || (GetMenuItemID(menu,1)==0xefa1 && GetMenuItemID(menu,2)==0xefa2 &&
                        (GetMenuState(menu,0xefa1,0)&3)!=0 && (GetMenuState(menu,0xefa2,0)&3)!=0));
    }
    bool Saved() {
        return options ? second.Checked && !first.Checked && AcceptButton==accept && CancelButton==accept :
            link.Parent==this && link.Text=="More" && label.Text=="Information";
    }
    protected override void OnPaint(PaintEventArgs e) {
        base.OnPaint(e);
        if(painted || !Visible) return;
        painted=true;
        foreach(Control c in Controls) {
            var n=new StringBuilder(256);
            GetClassNameW(c.Handle,n,n.Capacity);
            log.WriteLine("{0} {1} style={2:x} ex={3:x}",c.GetType().Name,n,
                GetWindowLongW(c.Handle,-16),GetWindowLongW(c.Handle,-20));
        }
        bool ready=Ready();
        SetProp(Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(ready?2:3));
        Check(ready,"first paint, single close");
        if(ready) BeginInvoke(new Action(delegate {
            var menu=GetMenu(Handle);
            if(options) {
                second.PerformClick();
                ProcessDialogKey(Keys.Enter);
            } else {
                label.Text="Information";
                link.Text="More";
                ((IButtonControl)link).PerformClick();
            }
            Check(Saved() && actions==1,"original body action");
            SendMessageW(Handle,0x31a,IntPtr.Zero,IntPtr.Zero);
            Check(Saved() && Ready() && GetMenu(Handle)==menu,"theme and original state");
            veto=true;
            foreach(var key in new[]{Keys.Home,Keys.Enter}) PostMessageW(Handle,0x100,(IntPtr)key,IntPtr.Zero);
            SendMessageW(Handle,0x112,(IntPtr)0xf100,IntPtr.Zero);
        }));
    }
    protected override void OnFormClosing(FormClosingEventArgs e) {
        if(veto) {
            e.Cancel=true;
            veto=false;
            Check(Ready() && Saved() && actions==1,"red veto without body callback");
        } else Check(GetMenu(Handle)==IntPtr.Zero && (GetWindowLongW(Handle,-16)&0xc00000)==0xc00000 &&
                      actions==1 && Saved(),"restored original caption and body");
        base.OnFormClosing(e);
    }
    [STAThread] static int Main(string[] args) {
        Application.EnableVisualStyles();
        if(args.Length!=2 || args[1]!=args[0]+".log" || (args[0]!="about" && args[0]!="choices")) return 2;
        using(var output=new StreamWriter(Path.Combine(AppDomain.CurrentDomain.BaseDirectory,args[1])))
        using(var form=new IllustrationDialog(output,args[0]=="choices")) {
            output.AutoFlush=true;
            Application.Run(form);
            output.WriteLine("checks={0} failed={1}",form.checks,form.failed);
            return form.checks==5 && form.failed==0 ? 0 : 1;
        }
    }
}
