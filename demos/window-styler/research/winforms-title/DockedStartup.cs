using System;
using System.Drawing;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows.Forms;

// No reference to the adapter. Observe the first body paint even if the form
// never paints its own background while completely covered by docked controls.
sealed partial class DockedStartup : Form
{
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern bool SetProp(IntPtr h,string key,IntPtr value);
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr h,int index);
    [DllImport("user32.dll")] static extern IntPtr GetMenu(IntPtr h);
    [DllImport("user32.dll")] static extern uint GetMenuItemID(IntPtr bar,int index);
    [DllImport("user32.dll")] static extern int GetMenuItemCount(IntPtr menu);
    [DllImport("user32.dll")] static extern IntPtr GetSubMenu(IntPtr menu,int i);
    [DllImport("user32.dll")] static extern IntPtr GetSystemMenu(IntPtr h,bool reset);
    readonly Panel body = new Panel { Dock=DockStyle.Fill };
    readonly MenuStrip menu = new MenuStrip();
    readonly Button action = new Button { Text="Bottom action", Dock=DockStyle.Bottom };

    readonly int expected;
    readonly int inset;

    DockedStartup(string kind)
    {
        expected=3;
        if (kind=="--native-mdi" || kind=="--main-mdi")
        {
            Width=740; Height=450;
            IsMdiContainer=true;
            Text="MDI host";
            int extra=kind=="--main-mdi"?1:0;
            if (extra!=0) Menu=new MainMenu(new[]{new MenuItem("&File",new[]{new MenuItem("&Edit")})});
            Load+=delegate {
                var doc=new Form { MdiParent=this, Text="Document", WindowState=FormWindowState.Maximized };
                doc.Controls.Add(body);
                body.Paint+=delegate {
                    if (!Visible || !body.Visible || body.Tag!=null) return;
                    body.Tag=true;
                    var bar=GetMenu(Handle);
                    bool ready=GetMenuItemCount(bar)==8+extra && (extra==0 || GetSubMenu(bar,8)==Menu.MenuItems[0].Handle) && GetMenuItemID(bar,0)==0xefa0 && GetMenuItemID(bar,4)==0xefe0 &&
                        (GetWindowLongW(Handle,-16)&0xc00000)==0x800000 &&
                        doc.WindowState==FormWindowState.Maximized && body.Dock==DockStyle.Fill && body.Top==0;
                    SetProp(Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(ready?2:3));
                };
                FormClosing+=delegate {
                    var bar=GetMenu(Handle);
                    bool restored=GetMenuItemCount(bar)==4+extra && (extra==0 || GetSubMenu(bar,1)==Menu.MenuItems[0].Handle) && doc.IsHandleCreated &&
                        GetSubMenu(bar,0)==GetSystemMenu(doc.Handle,false) && GetMenuItemID(bar,extra+1)==0xf020 &&
                        GetMenuItemID(bar,extra+2)==0xf120 && GetMenuItemID(bar,extra+3)==0xf060 &&
                        (GetWindowLongW(Handle,-16)&0xc00000)==0xc00000;
                    System.IO.File.WriteAllText(Application.ExecutablePath+".restored",restored?"PASS":"FAIL");
                };
                doc.Show();
            };
            return;
        }
        if (kind=="--fixed" || kind=="--tool")
        {
            expected=1;
            FormBorderStyle=kind=="--fixed" ? FormBorderStyle.FixedDialog : FormBorderStyle.FixedToolWindow;
            if (kind=="--fixed") MinimizeBox=MaximizeBox=ShowIcon=false;
            inset=9;
            Padding=new Padding(inset);
        }
        Width=740; Height=450;
        Text="Docked frame";
        menu.Items.Add("File");
        MainMenuStrip=menu;
        Controls.Add(body);
        Controls.Add(action);
        Controls.Add(menu);
        body.Paint += First;
    }

    void First(object sender, PaintEventArgs e)
    {
        if (!Visible) return;
        body.Paint -= First;
        var bar=Controls.OfType<ToolStrip>().SingleOrDefault(b=>b.Name=="MacdowsTitleLights");
        bool ready=bar!=null && bar.Visible && bar.Top==DisplayRectangle.Top && bar.Bottom+inset==menu.Top &&
            bar.Left==0 && menu.Left==Padding.Bottom && menu.Bottom==body.Top &&
            body.Bottom==action.Top && action.Enabled && menu.Items.Count==1 && bar.Items[0].Name=="MacdowsTitleLight0" &&
            bar.RectangleToScreen(bar.Items[0].Bounds).Left==RectangleToScreen(DisplayRectangle).Left &&
            bar.Items.OfType<ToolStripButton>().Count(b=>b.Visible)==3 &&
            bar.Items.OfType<ToolStripButton>().Count(b=>b.Visible && b.Enabled)==expected &&
            (GetWindowLongW(Handle,-16)&0xc00000)==0x800000;
        SetProp(Handle,"Macdows.WindowStyler.Sample.FirstVisiblePaint",new IntPtr(ready?2:3));
    }

    [STAThread] static void Main(string[] args)
    {
#if CHECK_DWM_PIXELS
        if (args.Contains("--pixels"))
        {
            VerifyPixels();
            return;
        }
#endif
        Application.EnableVisualStyles();
        Application.Run(new DockedStartup(args.FirstOrDefault()));
    }
}
