// Loaded only as a preview assembly by the SDK's own isolated control container.
using System;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows.Forms;

public sealed class PreviewOne : UserControl
{
    protected override void OnLoad(EventArgs e) { base.OnLoad(e); PreviewChecks.Start(this); }
}
public sealed class PreviewTwo : UserControl
{
    protected override void OnLoad(EventArgs e) { base.OnLoad(e); PreviewChecks.Start(this); }
}
static class PreviewChecks
{
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32")] static extern uint GetMenuItemID(IntPtr menu, int index);
    [DllImport("user32")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr h, int index);
    static bool started;
    static readonly string log = Path.Combine(Path.GetTempPath(),"preview.log");
    static void Check(bool ok,string test)
    {
        File.AppendAllText(log,(ok?"PASS ":"FAIL ")+test+Environment.NewLine);
        if (!ok) throw new InvalidOperationException(test);
    }
    static bool Ready(Form f,IntPtr menu)
    {
        return menu!=IntPtr.Zero && GetMenu(f.Handle)==menu && GetMenuItemCount(menu)==4 &&
            Enumerable.Range(0,4).All(i=>GetMenuItemID(menu,i)==0xefa0+i) &&
            (GetWindowLongW(f.Handle,-16)&0xc00000)==0x800000;
    }
    public static void Start(UserControl first)
    {
        if (started) return;
        var f=first.FindForm();
        if (f==null) return;
        started=true;
        f.BeginInvoke(new Action(delegate {
            try {
                var choices=f.Controls.OfType<ComboBox>().Single();
                var split=f.Controls.OfType<SplitContainer>().Single();
                var buttons=f.Controls.OfType<Button>().ToArray();
                var grid=split.Panel1.Controls.ConcatControls().Concat(split.Panel2.Controls.ConcatControls())
                    .OfType<PropertyGrid>().Single();
                var menu=GetMenu(f.Handle);
                Check(Ready(f,menu),"three lights followed by title");
                Check(choices.Items.Count==2 && choices.SelectedIndex==0 && grid.SelectedObject==first,"initial preview binding");
                choices.SelectedIndex=1;
                var next=grid.SelectedObject as UserControl;
                Check(first.IsDisposed && next!=null && next.GetType()!=first.GetType() && next.Visible,"new preview and property grid");
                Check(Ready(f,menu) && buttons.Length==2 && buttons.All(b=>b.Parent==f && b.Visible && b.Enabled),"original actions and same title");
                choices.SelectedIndex=0;
                Check(next.IsDisposed && grid.SelectedObject.GetType()==first.GetType() && Ready(f,menu),"return to first type");
                f.FormClosing+=delegate {
                    Check(GetMenu(f.Handle)==IntPtr.Zero && (GetWindowLongW(f.Handle,-16)&0xc00000)==0xc00000 &&
                        choices.SelectedIndex==0 && !split.IsDisposed && grid.SelectedObject is UserControl,
                        "native title and original selection restored");
                };
            } catch(Exception ex) { File.AppendAllText(log,ex.ToString()); }
        }));
    }
    static System.Collections.Generic.IEnumerable<Control> ConcatControls(this Control.ControlCollection controls)
    {
        foreach(Control c in controls) {
            yield return c;
            if (!(c is PropertyGrid)) foreach(var child in c.Controls.ConcatControls()) yield return child;
        }
    }
}
