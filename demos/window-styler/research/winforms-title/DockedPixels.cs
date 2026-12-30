using System;
using System.Drawing;
using System.Linq;
using System.Runtime.InteropServices;
using System.Windows.Forms;

// Active, unobscured desktop only. No adapter reference or attach request.
// Build alongside DockedStartup.cs with /define:CHECK_DWM_PIXELS and pass --pixels.
sealed partial class DockedStartup
{
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll",CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr h,string key);
    [DllImport("user32.dll")] static extern IntPtr SendMessageW(IntPtr h,uint msg,IntPtr w,IntPtr l);
    [DllImport("user32.dll")] static extern IntPtr WindowFromPoint(Point p);
    [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr h,uint flags);
    [DllImport("dwmapi.dll")] static extern int DwmFlush();
    [DllImport("dwmapi.dll")] static extern int DwmGetWindowAttribute(IntPtr h,int attr,out BoundsRect rect,int size);
    [DllImport("dwmapi.dll")] static extern int DwmSetWindowAttribute(IntPtr h,int attr,ref int color,int size);
    [StructLayout(LayoutKind.Sequential)]
    struct BoundsRect { public int Left,Top,Right,Bottom; }

    Color Sample(Point point)
    {
        if (GetAncestor(WindowFromPoint(point),2)!=Handle) throw new Exception("Sample obscured");
        using (var image=new Bitmap(1,1))
        {
            using (var g=Graphics.FromImage(image)) g.CopyFromScreen(point,Point.Empty,image.Size);
            return image.GetPixel(0,0);
        }
    }

    void InspectPixels()
    {
        var h=Handle;
        var first=GetProp(h,"Macdows.WindowStyler.Sample.FirstVisiblePaint");
        var adapter=GetProp(h,"Macdows.WindowStyler.Adapter.v1");
        var border=GetProp(h,"Macdows.WindowStyler.Caption.Border.v1");
        Console.WriteLine("first={0} adapter={1} border={2}",first,adapter,border);
        if (first.ToInt64()!=2 || adapter.ToInt64()!=283 || border==IntPtr.Zero)
            throw new Exception("Expected automatic docked title on first paint");
        var bar=Controls.OfType<ToolStrip>().Single(b=>b.Name=="MacdowsTitleLights");
        var buttons=bar.Items.OfType<ToolStripButton>().Where(b=>b.Visible).ToArray();
        if (buttons.Length!=3 || bar.RectangleToScreen(buttons[0].Bounds).Left!=RectangleToScreen(DisplayRectangle).Left)
            throw new Exception("Unexpected leading slot");
        BoundsRect rect;
        if (DwmGetWindowAttribute(h,9,out rect,16)<0) throw new Exception("No frame");
        var edge=new Point(rect.Left,(rect.Top+rect.Bottom)/2);
        int[] colors={0xff5f57,0xffbd2e,0x28c840};
        int baseline=0;
        foreach (uint msg in new uint[]{0,0x31a,0x320})
        {
            if (msg!=0)
            {
                int marker=0x3311ee;
                if (DwmSetWindowAttribute(h,34,ref marker,4)<0) throw new Exception("No border support");
                SendMessageW(h,msg,IntPtr.Zero,IntPtr.Zero);
            }
            Update();
            for (int n=0;n<3;n++) if (DwmFlush()<0) throw new Exception("No compositor");
            int current=Sample(edge).ToArgb() & 0xffffff;
            Console.WriteLine("message={0:X} edge={1:X6}",msg,current);
            if (msg==0) baseline=current;
            if (current==0xee1133 || current!=baseline) throw new Exception("Border reappeared");
            for (int i=0;i<3;i++)
            {
                var box=bar.RectangleToScreen(buttons[i].Bounds);
                int rgb=Sample(new Point(box.Left+box.Width/2,box.Top+box.Height/2)).ToArgb() & 0xffffff;
                Console.WriteLine("slot={0} rgb={1:X6}",i,rgb);
                if (rgb!=colors[i]) throw new Exception("Incorrect lamp");
            }
        }
    }

    static void VerifyPixels()
    {
        SetProcessDpiAwarenessContext(new IntPtr(-4));
        Application.EnableVisualStyles();
        using (var form=new DockedStartup("--sizable"))
        using (var timer=new Timer { Interval=750 })
        {
            form.StartPosition=FormStartPosition.CenterScreen;
            timer.Tick+=delegate {
                timer.Stop();
                try { form.InspectPixels(); Console.WriteLine("PASS"); }
                catch (Exception e) { Console.WriteLine("FAIL "+e); Environment.ExitCode=1; }
                finally { form.Close(); }
            };
            form.Shown+=delegate { timer.Start(); };
            Application.Run(form);
        }
    }
}
