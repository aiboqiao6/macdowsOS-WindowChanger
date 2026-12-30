using System;
using System.Drawing;
using System.Linq;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Forms;

// Test the packaged native bridge and its matching managed assembly together.
internal static class NativeDocument
{
    [DllImport("kernel32.dll", CharSet=CharSet.Unicode)] static extern nint LoadLibraryW(string path);
    [DllImport("user32.dll")] static extern int GetWindowLongW(nint h,int index);
    [DllImport("user32.dll")] static extern nint GetMenu(nint h);
    [DllImport("user32.dll")] static extern nint GetSubMenu(nint h,int i);
    [DllImport("user32.dll")] static extern nint GetSystemMenu(nint h,bool reset);
    [DllImport("user32.dll")] static extern uint GetMenuState(nint h,int id,uint flags);
    [DllImport("user32.dll")] static extern int GetMenuItemCount(nint h);
    [DllImport("user32.dll")] static extern uint GetMenuItemID(nint h,int index);
    [DllImport("user32.dll")] static extern nint SendMessageW(nint h,uint msg,nint w,nint l);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string s);
    [StructLayout(LayoutKind.Sequential)] struct Rect { internal int left,top,right,bottom; }
    [DllImport("user32.dll")] static extern bool GetMenuItemRect(nint h,nint menu,uint item,out Rect rect);
    static void Check(bool ok, string label)
    {
        Console.WriteLine((ok ? "PASS " : "FAIL ") + label);
        if (!ok) Environment.Exit(1);
    }
    static void Flush() { Application.DoEvents(); Application.DoEvents(); }
    static ToolStrip? Caption(Form f) => f.Controls.OfType<ToolStrip>().SingleOrDefault(t=>t.Name=="MacdowsTitleLights");
    internal static int Run(string bridge,string managed,bool main)
    {
        Check(LoadLibraryW(bridge)!=0,"load "+bridge);
        var entry=Assembly.LoadFrom(managed).GetType("Macdows.WinFormsInline.Entry")!;
        using var owner=new Form();
        using var frame=new Form { IsMdiContainer=true, Text="Main", Size=new Size(830,480) };
        var tools=new ToolStrip();
        var business=tools.Items.Add("Business");
        int clicked=0,closed=0;
        business.Click+=(_,_)=>++clicked;
        frame.Controls.Add(tools);
        int extra=main?2:0;
#if NETFRAMEWORK
        int action=0,opened=0;
        if (main)
        {
            var file=new MenuItem("&File",new[]{new MenuItem("&Action",(_,_)=>++action)});
            file.Popup+=(_,_)=>++opened;
            frame.Menu=new MainMenu(new[]{file,new MenuItem("&Help",new[]{new MenuItem("&Info")})});
        }
#endif
        frame.Show();
        Flush();
        var bar=GetMenu(frame.Handle);
        var area=frame.Controls.OfType<MdiClient>().Single();
        Check((main?GetMenuItemCount(bar)==extra:bar==0) && frame.MainMenuStrip==null,"initial application menu");
        var fileMenu=GetSubMenu(bar,0);
        var helpMenu=GetSubMenu(bar,1);
        int Call(string method) => (int)entry.GetMethod(method)!.Invoke(null,
            new object[]{frame.Handle.ToInt64()+"|"+owner.Handle.ToInt64()+"|283"})!;
        void Attach()
        {
            var previous=GetMenu(frame.Handle);
            Check(Call("Probe")==0 && GetMenu(frame.Handle)==previous,"read-only managed probe");
            Check(Call("Attach")==0,"managed attach");
        }
        void Detach() => Check(SendMessageW(frame.Handle,RegisterWindowMessage("Macdows.WindowStyler.Detach.v1"),
            owner.Handle,0)==0x4d414357,"controller detach");
        bool Rows(Form? doc)
        {
            int n=GetMenuItemCount(bar);
            var diag=RegisterWindowMessage("Macdows.WindowStyler.Diagnostics.v1");
            if (SendMessageW(frame.Handle,diag,9,0)<=0 || SendMessageW(frame.Handle,diag,10,0)<=0) return false;
            Console.WriteLine($"items={n} style={GetWindowLongW(frame.Handle,-16):X} ids="+
                string.Join(",",Enumerable.Range(0,n).Select(i=>GetMenuItemID(bar,i).ToString("X"))));
            if (GetMenu(frame.Handle)!=bar || n!=extra+(doc==null?4:8) || (GetWindowLongW(frame.Handle,-16)&0xc00000)!=0x800000 ||
                !GetMenuItemRect(frame.Handle,bar,0,out var first) || first.left!=frame.PointToScreen(Point.Empty).X) return false;
            for(int i=0;i<3;++i)
                if(GetMenuItemID(bar,i)!=0xefa0+i || (doc!=null && GetMenuItemID(bar,i+4)!=0xefe0+i)) return false;
            int start=doc==null?4:8;
            if(main && (GetSubMenu(bar,start)!=fileMenu || GetSubMenu(bar,start+1)!=helpMenu)) return false;
            return doc==null || (GetSubMenu(bar,7)==GetSystemMenu(doc.Handle,false) &&
                GetMenuItemRect(frame.Handle,bar,4,out var second) && second.left==first.left && second.top>=first.bottom);
        }
        void Select(int id)
        {
            SendMessageW(frame.Handle,0x211,0,0);
            SendMessageW(frame.Handle,0x116,bar,0);
            SendMessageW(frame.Handle,0x11f,id,bar);
            SendMessageW(frame.Handle,0x212,0,0);
            SendMessageW(frame.Handle,0x111,id,0);
            Flush();
        }
        Attach();
        Flush();
        bar=GetMenu(frame.Handle);
        Check(Rows(null) && tools.Top==0 && tools.Bottom==area.Top,"outer row above original toolbar");
        using var sheet=new Form { MdiParent=frame, Text="document" };
        var field=new TextBox { Dock=DockStyle.Fill, Multiline=true, Text="kept" };
        sheet.Controls.Add(field);
        sheet.FormClosing+=(_,e)=>{++closed; e.Cancel=closed==1;};
        sheet.Show();
        Flush();
        var local=Caption(sheet);
        Check(local!=null && local.Items[0].Bounds.Left==0 && local.Bottom==field.Top && Rows(null),"restored document owns its left caption");
        field.Select(1,2);
        local!.Items[2].PerformClick();
        Flush();
        Check(Rows(sheet) && Caption(sheet)==null && sheet.WindowState==FormWindowState.Maximized &&
            sheet.RectangleToScreen(sheet.ClientRectangle)==area.RectangleToScreen(area.ClientRectangle),"maximize into native document row without a gap");
        SendMessageW(frame.Handle,0x31a,0,0);
        business.PerformClick();
        Check(clicked==1 && field.SelectedText=="ep" && Rows(sheet),"theme preserves toolbar and document selection");
#if NETFRAMEWORK
        if(main)
        {
            SendMessageW(frame.Handle,0x117,fileMenu,8);
            SendMessageW(frame.Handle,0x111,(int)GetMenuItemID(fileMenu,0),0);
            Flush();
            Check(opened==1 && action==1 && Rows(sheet),"original popup and menu command");
            frame.Menu.MenuItems[0].Enabled=false;
            Flush();
            Check(Rows(sheet) && (GetMenuState(bar,8,0x400)&3)!=0 && (GetMenuState(bar,0,0x400)&3)==0,
                "business popup disabled independently");
            frame.Menu.MenuItems[0].Enabled=true;
            Flush();
            Check(Rows(sheet) && (GetMenuState(bar,8,0x400)&3)==0,"business popup re-enabled");
            var previous=frame.Menu;
            frame.Menu=new MainMenu(new[]{
                new MenuItem("&View",new[]{new MenuItem("&Action",(_,_)=>++action)}),
                new MenuItem("&Help",new[]{new MenuItem("&About")})});
            Flush();
            Check(GetMenuItemCount(bar)==2 && GetSubMenu(bar,0)==fileMenu && GetSubMenu(bar,1)==helpMenu,
                "old popup bar returned on replacement");
            previous.Dispose();
            bar=GetMenu(frame.Handle);
            fileMenu=frame.Menu.MenuItems[0].Handle;
            helpMenu=frame.Menu.MenuItems[1].Handle;
            Check(Rows(sheet),"rebuilt main menu keeps both captions");
            SendMessageW(frame.Handle,0x111,(int)GetMenuItemID(fileMenu,0),0);
            Check(action==2,"replacement command");
        }
#endif
        Select(0xefa2);
        Check(frame.WindowState==FormWindowState.Maximized && sheet.WindowState==FormWindowState.Maximized && Rows(sheet),"outer green leaves document maximized");
        Select(0xefe2);
        Check(sheet.WindowState==FormWindowState.Normal && Caption(sheet)!=null && Rows(null),"document green restores its own caption");
        sheet.WindowState=FormWindowState.Maximized;
        Flush();
        Detach();
        Flush();
        Check(GetMenu(frame.Handle)==bar && GetMenuItemCount(bar)==extra+4 && GetSubMenu(bar,0)==GetSystemMenu(sheet.Handle,false) &&
            GetMenuItemID(bar,extra+1)==0xf020 && GetMenuItemID(bar,extra+2)==0xf120 && GetMenuItemID(bar,extra+3)==0xf060 &&
            (GetWindowLongW(frame.Handle,-16)&0xc00000)==0xc00000,"restore original native row and outer caption");
        Attach();
        Flush();
        Check(Rows(sheet),"attach with an existing maximized document");
        Select(0xefe0);
        Console.WriteLine($"document close events={closed} disposed={sheet.IsDisposed}");
        Check(closed==1 && !sheet.IsDisposed && Rows(sheet),"document veto");
        Select(0xefe1);
        Check(sheet.WindowState==FormWindowState.Minimized && Rows(null),"document yellow minimizes only its document");
        sheet.WindowState=FormWindowState.Maximized;
        Flush();
        Select(0xefe0);
        Check(closed==2 && sheet.IsDisposed && !frame.IsDisposed && Rows(null),"document red returns to the outer row");
        Detach();
        Check(GetMenu(frame.Handle)==bar && GetMenuItemCount(bar)==extra && (!main || (GetSubMenu(bar,0)==fileMenu && GetSubMenu(bar,1)==helpMenu)),"return unchanged HMENU");
        Attach();
        Select(0xefa0);
        Check(frame.IsDisposed,"close while native callbacks are still nested");
        return 0;
    }
}
