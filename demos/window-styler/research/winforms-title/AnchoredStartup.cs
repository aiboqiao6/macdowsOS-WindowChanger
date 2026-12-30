using System;
using System.Drawing;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows.Forms;

// An ordinary managed form with no Fill container. Only USER32 owns its title.
sealed class AnchoredStartup : Form
{
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr h, int index);
    [DllImport("user32.dll")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32.dll")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll")] static extern uint GetMenuItemID(IntPtr menu, int item);
    [DllImport("user32.dll")] static extern IntPtr SendMessageW(IntPtr h, int message, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] static extern bool PostMessageW(IntPtr h, int message, IntPtr w, IntPtr l);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr h,string key,IntPtr value);

    readonly TextBox field = new TextBox { Text="Keep this text", Anchor=AnchorStyles.Left|AnchorStyles.Right|AnchorStyles.Top };
    readonly Button apply = new Button { Text="Apply", Anchor=AnchorStyles.Right|AnchorStyles.Bottom };
    readonly StreamWriter log;
    int checks, failed, actions, vetoes;
    bool painted, veto;
    AnchoredStartup(StreamWriter output)
    {
        log=output;
        Text="Anchored controls";
        ClientSize = new Size(450,200);
        field.SetBounds(15,30,420,24);
        apply.SetBounds(350,150,85,30);
        Controls.Add(field);
        Controls.Add(apply);
        AcceptButton=apply;
        apply.Click+=(s,e)=>++actions;
        field.Select(5,4);
    }
    bool Ready(int count, bool greenOnly=false)
    {
        var menu=GetMenu(Handle);
        if (Controls.Count!=2 || GetMenuItemCount(menu)!=count+1 ||
            (GetWindowLongW(Handle,-16)&0xc00000)!=0x800000) return false;
        for (int i=0;i<count;i++) if (GetMenuItemID(menu,i)!=(greenOnly && i==1 ? 0xefa2 : 0xefa0+i)) return false;
        return GetMenuItemID(menu,count)==0xefa3;
    }
    void Check(bool ok,string label)
    {
        if (!ok) ++failed;
        ++checks;
        log.WriteLine((ok?"PASS ":"FAIL ")+label);
    }
    protected override void OnPaint(PaintEventArgs e)
    {
        base.OnPaint(e);
        if (painted || !Visible) return;
        painted=true;
        bool ready=Ready(3);
        SetProp(Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(ready?2:3));
        Check(ready,"first paint");
        if (ready) BeginInvoke(new Action(Exercise));
    }
    void Exercise()
    {
        int gap=ClientSize.Width-apply.Right, bottom=ClientSize.Height-apply.Bottom, width=field.Width;
        Size=new Size(Width+68,Height+25);
        Check(Ready(3) && field.Width==width+68 && gap==ClientSize.Width-apply.Right &&
              bottom==ClientSize.Height-apply.Bottom,"anchored resize");
        field.Select(5,4);
        Check(ProcessDialogKey(Keys.Enter) && actions==1,"original default button");
        MaximizeBox=false;
        Check(Ready(2),"drop maximize command");
        MinimizeBox=false;
        Check(Ready(1),"drop minimize command");
        MaximizeBox=true;
        Check(Ready(2,true),"maximize without minimize");
        MinimizeBox=true;
        SendMessageW(Handle,0x31a,IntPtr.Zero,IntPtr.Zero);
        Check(Ready(3) && field.SelectedText=="this" && field.Parent==this && apply.Parent==this,
              "theme, selection and command refresh");
        veto=true;
        PostMessageW(Handle,0x100,(IntPtr)Keys.Home,IntPtr.Zero);
        PostMessageW(Handle,0x100,(IntPtr)Keys.Enter,IntPtr.Zero);
        PostMessageW(Handle,0x100,(IntPtr)Keys.Escape,IntPtr.Zero);
        SendMessageW(Handle,0x112,(IntPtr)0xf100,IntPtr.Zero);
        // USER32 posts WM_COMMAND when the loop exits. The current
        // WinForms callback queue may drain before that message arrives.
    }
    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        if (veto) {
            veto=false;
            ++vetoes;
            e.Cancel=true;
            Check(vetoes==1 && Ready(3),"veto title close");
        }
        else {
            Check(GetMenu(Handle)==IntPtr.Zero && (GetWindowLongW(Handle,-16)&0xc00000)==0xc00000 &&
                  Controls.Count==2 && AcceptButton==apply && field.Text=="Keep this text", "restored");
            log.WriteLine("checks="+checks+" failed="+failed);
        }
        base.OnFormClosing(e);
    }
    [STAThread] static void Main(string[] args)
    {
        Application.EnableVisualStyles();
        using(var output=new StreamWriter(args[0])) {
            output.AutoFlush=true;
            Application.Run(new AnchoredStartup(output));
        }
    }
}
