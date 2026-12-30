using System;
using System.Drawing;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Windows.Forms;

// Modal WinForms dialog with actions beside a single options group. No file
// access or real settings. The driver pauses the controller and then closes it.
sealed class GroupedOptions : Form
{
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr w);
    [DllImport("user32")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32")] static extern uint GetMenuItemID(IntPtr menu,int index);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr w,int index);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr w,[Out] StringBuilder name,int length);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr w,int msg,IntPtr arg,IntPtr data);
    [DllImport("user32")] static extern bool PostMessageW(IntPtr w,int msg,IntPtr arg,IntPtr data);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr w,string name,IntPtr value);
    readonly StreamWriter log;
    readonly GroupBox group = new GroupBox { Text="Options", AutoSize=true };
    readonly CheckBox choice = new CheckBox { Text="Keep selection", AutoSize=true };
    readonly Button apply = new Button { Text="Apply" };
    readonly Button extra = new Button { Text="More" };
    readonly Button cancel = new Button { Text="Cancel" };
    int changed, applied, opened, cancelled, vetoes, checks, failed;
    bool painted, veto;
    GroupedOptions(StreamWriter output)
    {
        log=output;
        Text="Grouped controls";
        FormBorderStyle=FormBorderStyle.FixedDialog;
        MinimizeBox=MaximizeBox=false;
        ShowInTaskbar=false;
        StartPosition=FormStartPosition.CenterParent;
        ClientSize=new Size(370,204);
        group.SetBounds(12,8,346,130);
        choice.Location=new Point(12,23);
        group.Controls.Add(choice);
        group.Controls.Add(new CheckBox { Text="Second", Location=new Point(12,52) });
        group.Controls.Add(new CheckBox { Text="Third", Location=new Point(12,81) });
        extra.Location=new Point(12,161);
        apply.Location=new Point(188,161);
        cancel.Location=new Point(283,161);
        Controls.AddRange(new Control[]{group,extra,apply,cancel});
        AcceptButton=apply;
        CancelButton=cancel;
        choice.CheckedChanged+=delegate{++changed;};
        extra.Click+=delegate{++opened;};
        apply.Click+=delegate{++applied;};
        cancel.Click+=delegate{++cancelled;};
    }
    void Check(bool ok,string what)
    {
        ++checks;
        if(!ok) ++failed;
        log.WriteLine((ok ? "PASS " : "FAIL ")+what);
    }
    bool Ready()
    {
        var menu=GetMenu(Handle);
        return (GetWindowLongW(Handle,-16)&0xc00000)==0x800000 && GetMenuItemCount(menu)==2 &&
            GetMenuItemID(menu,0)==0xefa0 && GetMenuItemID(menu,1)==0xefa3;
    }
    protected override void OnPaint(PaintEventArgs e)
    {
        base.OnPaint(e);
        if(painted || !Visible) return;
        painted=true;
        foreach(Control c in new Control[]{this,group,choice,apply}) {
            var name=new StringBuilder(256);
            GetClassNameW(c.Handle,name,name.Capacity);
            log.WriteLine("{0} {1} style={2:x} ex={3:x}",c.GetType().Name,name,
                GetWindowLongW(c.Handle,-16),GetWindowLongW(c.Handle,-20));
        }
        bool ready=Ready();
        SetProp(Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(ready?2:3));
        Check(ready && Modal && Owner!=null,"owned dialog first paint with one close action");
        if(ready) BeginInvoke(new Action(Exercise));
    }
    void Exercise()
    {
        choice.Checked=true;
        extra.PerformClick();
        Check(ProcessDialogKey(Keys.Enter) && applied==1 && opened==1 && cancelled==0,"default and secondary actions");
        SendMessageW(Handle,0x31a,IntPtr.Zero,IntPtr.Zero);
        Check(Ready() && changed==1 && choice.Checked && choice.Parent==group && group.Parent==this &&
            Controls.Count==4 && group.Controls.Count==3,"theme preserves group, check and handlers");
        veto=true;
        // Escape would separately invoke the modal dialog's CancelButton.
        foreach(var k in new[]{Keys.Home,Keys.Enter})
            PostMessageW(Handle,0x100,(IntPtr)k,IntPtr.Zero);
        SendMessageW(Handle,0x112,(IntPtr)0xf100,IntPtr.Zero);
    }
    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        log.WriteLine("closing reason={0} ready={1} cancelled={2} result={3}",e.CloseReason,Ready(),cancelled,DialogResult);
        if(veto) {
            veto=false;
            e.Cancel=true;
            ++vetoes;
            Check(Ready() && cancelled==0 && choice.Checked,"red command can be vetoed");
        } else {
            Check(vetoes==1 && GetMenu(Handle)==IntPtr.Zero && (GetWindowLongW(Handle,-16)&0xc00000)==0xc00000 &&
                choice.Checked && AcceptButton==apply && CancelButton==cancel,"handoff preserves selection and dialog actions");
            log.WriteLine("checks={0} failed={1}",checks,failed);
        }
        base.OnFormClosing(e);
    }
    [STAThread] static int Main(string[] args)
    {
        Application.EnableVisualStyles();
        using(var output=new StreamWriter(args[0])) using(var owner=new Form { Text="Options owner" })
        using(var dialog=new GroupedOptions(output)) {
            output.AutoFlush=true;
            owner.Shown+=delegate { owner.BeginInvoke(new Action(delegate { dialog.ShowDialog(owner); owner.Close(); })); };
            Application.Run(owner);
            return dialog.checks==5 && dialog.failed==0 ? 0 : 1;
        }
    }
}
