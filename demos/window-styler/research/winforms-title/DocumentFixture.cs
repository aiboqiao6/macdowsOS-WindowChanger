using System;
using System.Drawing;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using Macdows.WinFormsInline;

internal static class DocumentFixture
{
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr h,int index);
    static void Check(bool ok, string label)
    {
        Console.WriteLine((ok ? "PASS " : "FAIL ") + label);
        if (!ok) Environment.Exit(1);
    }
    static void Flush()
    {
        Application.DoEvents();
        Application.DoEvents();
    }
    static void Describe(MenuStrip menu)
    {
        Console.WriteLine("menu={0} dock={1} layout={2} padding={3} grip={4} merge={5}",
            menu.Bounds,menu.Dock,menu.LayoutStyle,menu.Padding,menu.GripStyle,menu.AllowMerge);
        foreach (ToolStripItem item in menu.Items)
            Console.WriteLine("{0} {1} {2} {3} {4} {5}",item.GetType().Name,item.Name,item.Alignment,
                item.Bounds,item.Available,item.Enabled);
    }
    static ToolStripMenuItem[] Controls(MenuStrip menu) => menu.Items.OfType<ToolStripMenuItem>()
        .Where(item=>item.GetType().Name=="ControlBoxMenuItem").ToArray();
    static void Mouse(ToolStrip group,int index,bool down)
    {
        var b=group.Items[index].Bounds;
        var args=new MouseEventArgs(MouseButtons.Left,1,b.Left+b.Width/2,b.Top+b.Height/2,0);
        group.GetType().GetMethod(down?"OnMouseDown":"OnMouseUp",
            BindingFlags.NonPublic|BindingFlags.Instance)!.Invoke(group,new object[]{args});
    }
    sealed class Sheet : Form
    {
        protected override void WndProc(ref Message m)
        {
            if (m.Msg==0x112) Console.WriteLine("sheet={0} command={1:X}",Text,m.WParam.ToInt64());
            base.WndProc(ref m);
        }
    }
    [STAThread]
    public static int Main()
    {
        Application.EnableVisualStyles();
        var args=Environment.GetCommandLineArgs();
        if (args.Length==4 && args[1] is "--no-menu" or "--main-menu") return NativeDocument.Run(args[2],args[3],args[1]=="--main-menu");
        using var frame=new Form { IsMdiContainer=true, Text="Main", Size=new Size(830,480) };
        var menu=new MenuStrip();
        var business=new ToolStripMenuItem("Close") { Name="PART_CloseButton" };
        var file=new ToolStripMenuItem("File");
        int clicks=0, frameCloses=0, originalEvents=0;
        business.Click+=(_,_)=>++clicks;
        frame.FormClosing+=(_,e)=>{ ++frameCloses; e.Cancel=true; };
        menu.ItemClicked+=(_,e)=>{ if(e.ClickedItem?.GetType().Name=="ControlBoxMenuItem") ++originalEvents; };
        menu.Items.AddRange(new ToolStripItem[]{file,business});
        frame.MainMenuStrip=menu;
        frame.Controls.Add(menu);
        frame.Show();
        Flush();
        Check(DocumentTitle.Supports(frame),"system frame has a mergeable main MenuStrip");
        int caption=GetWindowLongW(frame.Handle,-16)&0xc00000;
        using var layout=new DocumentTitle(frame,()=>{});
        Flush();
        var outer=layout.Frame?.Bar;
        bool FrameActive() => layout.Frame?.Attached==true && outer!=null && outer.Parent==frame &&
            outer.Left==0 && outer.Top==0 && outer.Width==frame.ClientSize.Width && outer.Items[0].Bounds.Left==0 &&
            outer.Bottom==menu.Top && frame.Controls.OfType<MdiClient>().Single().Top>=menu.Bottom &&
            (GetWindowLongW(frame.Handle,-16)&0xc00000)==0x800000;
        Check(caption==0xc00000 && FrameActive() && !layout.Attached && menu.Items.Count==2,
            "empty frame replaces only the outer caption above the original menu");
        outer!.Items[0].PerformClick();
        Flush();
        Check(frameCloses==1 && FrameActive(),"outer close follows the frame veto exactly once");
        frameCloses=0;
        Form Open(string name)
        {
            var child=new Sheet { MdiParent=frame, Text=name };
            child.Controls.Add(new TextBox { Dock=DockStyle.Fill, Multiline=true, Text="Document body" });
            child.Show();
            child.WindowState=FormWindowState.Maximized;
            child.Focus();
            Flush();
            return child;
        }
        ToolStrip? CaptionOf(Form child) => child.Controls.OfType<ToolStrip>().SingleOrDefault(c=>c.Name=="MacdowsTitleLights");
        using (var sheet=new Sheet { MdiParent=frame, Text="normal" })
        {
            var field=new TextBox { Dock=DockStyle.Fill, Multiline=true, Text="kept" };
            sheet.Controls.Add(field);
            sheet.Show();
            Flush();
            var local=CaptionOf(sheet);
            Check(local!=null && field.Top==local.Bottom && menu.Items.Count==2,"first show in the normal state mounts a local caption");
            Mouse(local!,2,true);
            Check(local!.Items[2].Pressed,"ordinary child pressed");
            layout.CancelPress();
            Mouse(local,2,false);
            Flush();
            Check(sheet.WindowState==FormWindowState.Normal && CaptionOf(sheet)==local,
                "frame interruption cancels ordinary child zoom");
            local.Items[1].PerformClick();
            Flush();
            Check(sheet.WindowState==FormWindowState.Minimized && CaptionOf(sheet)==null &&
                (GetWindowLongW(sheet.Handle,-16)&0xc00000)==0xc00000,"minimized document keeps its system icon");
            sheet.WindowState=FormWindowState.Normal;
            Flush();
            int attempts=0;
            sheet.FormClosing+=(_,e)=>e.Cancel=++attempts==1;
            CaptionOf(sheet)!.Items[0].PerformClick();
            Flush();
            Check(!sheet.IsDisposed && attempts==1 && field.Text=="kept" && FrameActive(),
                "restored child close respects the veto and keeps the editor content");
            CaptionOf(sheet)!.Items[0].PerformClick();
            Flush();
            Check(sheet.IsDisposed && attempts==2 && frameCloses==0,"restored child closes without closing its frame");
        }
        var first=Open("one");
        Describe(menu);
        bool Active() => layout.Attached && layout.Metric(9,0)>0 && layout.Metric(7,0)==0 &&
            Controls(menu).Length==3 && Controls(menu).All(item=>!item.Available && !item.Enabled) &&
            menu.Items[0].Name=="MacdowsDocumentLights";
        Check(Active(),"framework merge inserts a left group and retires exactly three controls");
        outer.Items[2].PerformClick();
        Flush();
        Check(frame.WindowState==FormWindowState.Maximized && first.WindowState==FormWindowState.Maximized &&
            FrameActive() && Active(),"outer maximize leaves merged document commands intact");
        outer.Items[2].PerformClick();
        Flush();
        Check(frame.WindowState==FormWindowState.Normal && first.WindowState==FormWindowState.Maximized &&
            FrameActive() && Active(),"outer restore leaves the document maximized");
        var host=(ToolStripControlHost)menu.Items[0];
        var group=(ToolStrip)host.Control;
        foreach (var strip in new[] {outer, group})
        {
            int slot=(20*strip.DeviceDpi+48)/96, dot=(12*strip.DeviceDpi+48)/96;
            Check(strip.Items.OfType<ToolStripButton>().Count(b => b.Width==slot &&
                b.Image?.Size==new Size(dot,dot))==3, "same slots in frame and merged child");
        }
        void Click(int index)
        {
            group.Items[index].PerformClick();
            Flush();
        }
        business.PerformClick();
        Check(clicks==1 && business.Enabled && business.Available && file.Owner==menu,"same-name business item kept its handler");
        Mouse(group,2,true);
        Check(group.Items[2].Pressed,"merged child pressed");
        layout.CancelPress();
        Mouse(group,2,false);
        Flush();
        Check(Active() && first.WindowState==FormWindowState.Maximized && originalEvents==0,
            "frame interruption cancels merged child restore");
        Mouse(group,0,true);
        var second=Open("two");
        Mouse(group,0,false);
        Flush();
        Check(Active() && !group.Capture && !first.IsDisposed && !second.IsDisposed && originalEvents==0,
            "changing active document cancels the old press");
        Click(2);
        Check(second.WindowState==FormWindowState.Normal && !layout.Attached && menu.Items.Count==2,
            "green restores just the active document");
        var inner=CaptionOf(second);
        Check(inner!=null && inner.Left==0 && inner.Top==0 && inner.Width==second.ClientSize.Width &&
            inner.Items[0].Bounds.Left==0 && second.Controls[0].Top==inner.Bottom && FrameActive() &&
            (GetWindowLongW(second.Handle,-16)&0xc00000)==0x800000,"restored child owns its docked caption and body");
        Mouse(inner!,0,true);
        layout.WindowEnabled(false);
        inner!.Items[2].PerformClick();
        layout.WindowEnabled(true);
        Mouse(inner,0,false);
        Flush();
        Check(!second.IsDisposed && second.WindowState==FormWindowState.Normal && CaptionOf(second)==inner,
            "parent disable blocks child commands and cancels the previous child press");
        inner.Items[2].PerformClick();
        Flush();
        Check(Active() && CaptionOf(second)==null && (GetWindowLongW(second.Handle,-16)&0xc00000)==0xc00000,
            "child green returns commands to the merged menu without a duplicate group");
        var area=frame.Controls.OfType<MdiClient>().Single();
        Console.WriteLine("client={0} document={1}",area.RectangleToScreen(area.ClientRectangle),
            second.RectangleToScreen(second.ClientRectangle));
        Check(area.RectangleToScreen(area.ClientRectangle)==second.RectangleToScreen(second.ClientRectangle),
            "maximized document fills the MDI client with no caption gap");
        Click(1);
        Check(second.WindowState==FormWindowState.Minimized && !first.IsDisposed,"yellow minimizes only the active document");
        first.Activate();
        first.WindowState=FormWindowState.Maximized;
        Flush();
        Check(Active(),"active document replaced");
        bool veto=true;
        first.FormClosing+=(_,e)=>e.Cancel=veto;
        Click(0);
        Check(!first.IsDisposed && Active() && originalEvents==3,"red follows the native close veto and notifies once");
        veto=false;
        Click(0);
        Check(first.IsDisposed && !second.IsDisposed && originalEvents==4 && frameCloses==0,"red closes the document only");
        second.WindowState=FormWindowState.Maximized;
        second.Activate();
        Flush();
        Check(Active(),"surviving document takes ownership");
        menu.RightToLeft=RightToLeft.Yes;
        Flush();
        Check(Active() && group.Items[0].Bounds.Left<group.Items[2].Bounds.Left,"mirrored menu keeps physical left and light order");
        menu.RightToLeft=RightToLeft.No;
        menu.Padding=new Padding(13,2,4,2);
        Flush();
        Check(Active() && host.Margin.Right==13,"new skin inset moves behind group");
        var oldRed=group.Items[0];
        Mouse(group,0,true);
        group.Items.Clear();
        oldRed.PerformClick();
        group.Refresh();
        Check(group.Items.Count==3 && menu.Items[0]==host && group.Items[0]!=oldRed && Active(),
            "cleared merged group rebuilt before paint");
        Mouse(group,0,false);
        oldRed.PerformClick();
        group.Items[1].Dispose();
        Flush();
        Check(group.Items.Count==3 && Active() && group.Items[0].Bounds.Left==0 &&
            !second.IsDisposed && frameCloses==0 && originalEvents==4 && file.Owner==menu,
            "single disposed document lamp repaired without stale commands");
        int repairedRequests=0;
        FormClosingEventHandler reject=(_,e)=>{ ++repairedRequests; e.Cancel=true; };
        second.FormClosing+=reject;
        Click(0);
        second.FormClosing-=reject;
        Check(repairedRequests==1 && originalEvents==5 && Active() && !second.IsDisposed,
            "repaired document close follows original veto once");
        // Skin engines can replace the entire top menu before the next paint.
        Mouse(group,0,true);
        var previous=menu;
        menu=new MenuStrip { Padding=new Padding(9,2,0,2) };
        var help=new ToolStripMenuItem("Help");
        help.Click+=(_,_)=>++clicks;
        menu.Items.Add(help);
        frame.SuspendLayout();
        frame.MainMenuStrip=null;
        frame.Controls.Remove(previous);
        previous.Dispose();
        frame.MainMenuStrip=menu;
        frame.Controls.Add(menu);
        frame.ResumeLayout(true);
        second.WindowState=FormWindowState.Normal;
        second.WindowState=FormWindowState.Maximized;
        Flush();
        Describe(menu);
        Check(FrameActive() && Active() && !second.IsDisposed && (group.IsDisposed || !group.Capture) && frameCloses==0,
            "disposing the entire old menu releases capture and attaches the replacement");
        if (!group.IsDisposed) Mouse(group,0,false);
        help.PerformClick();
        Flush();
        Check(clicks==2 && !second.IsDisposed && frameCloses==0,"replacement menu retains its business command");
        host=(ToolStripControlHost)menu.Items[0];
        group=(ToolStrip)host.Control;
        var original=Controls(menu);
        layout.Dispose();
        Flush();
        Check(outer.IsDisposed && menu.Top==0 && (GetWindowLongW(frame.Handle,-16)&0xc00000)==caption,
            "detach restores the outer caption and menu docking");
        Check(original.Length==3 && original.All(i=>i.Available && i.Enabled && i.Owner==menu) &&
            menu.Padding.Left==9 && !menu.Items.Contains(host) && help.Owner==menu,"detach restores latest menu, inset and native controls");
        original[0].PerformClick();
        Flush();
        Check(second.IsDisposed && frameCloses==0,"native close works after release");
        return 0;
    }
}
