// Standalone rendering checks. Load the built adapters on a private test desktop.
using System;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using F = System.Windows.Forms;
using D = System.Drawing;

static class Feedback
{
    static readonly int[] Palette = { 0xff5f57, 0xffbd2e, 0x28c840 };
    const int Gray = 0x969696;
    static int checks;

    static void Require(bool ok, string message)
    {
        if (!ok) throw new Exception(message);
        checks++;
    }

    static int Shade(int rgb) => ((rgb >> 16) * 197 / 255 << 16)
        | (((rgb >> 8) & 255) * 197 / 255 << 8) | (rgb & 255) * 197 / 255;

    static void ReadFace(Func<int,int,int> pixel, int x, int y, int diameter, int role, bool active, int expected, string step)
    {
        int ink = 0, fill = 0;
        int half = diameter / 2;
        for (int j = -half; j < half; ++j)
        for (int i = -half; i < half; ++i)
        {
            if (Math.Pow(i + .5, 2) + Math.Pow(j + .5, 2) > Math.Pow(half - 1, 2)) continue;
            var value = pixel(x + i, y + j) & 0xffffff;
            if (value == expected) fill++;
            if ((value >> 16) < 120 && ((value >> 8) & 255) < 100 && (value & 255) < 90) ink++;
        }
        Console.WriteLine("{0} role={1} diameter={2} ink={3} fill={4}", step, role, diameter, ink, fill);
        Require(fill >= diameter, step + " fill");
        Require(active ? ink >= 4 : ink == 0, step + " mark");
    }

    sealed class TestButton : Button
    {
        internal void Hold(bool value) { IsPressed = value; }
    }

    static void Wpf(Assembly assembly)
    {
        var type = assembly.GetType("Macdows.WpfInline.WpfLight", true);
        var make = type.GetMethod("Template", BindingFlags.NonPublic | BindingFlags.Static);
        for (int role = 0; role < 3; ++role)
        {
            var rgb = Palette[role];
            var color = Color.FromRgb((byte)(rgb >> 16), (byte)(rgb >> 8), (byte)rgb);
            var template = (ControlTemplate)make.Invoke(null, new object[]{color});
            var lamp = new TestButton { Width = 20, Height = 24, Template = template };
            lamp.Measure(new Size(20,24));
            lamp.Arrange(new Rect(0,0,20,24));
            lamp.UpdateLayout();
            var mark = (System.Windows.Shapes.Path)template.FindName("Mark", lamp);
            Require(!mark.IsHitTestVisible && mark.Data.IsFrozen, "immutable decoration");
            var geometry = mark.Data.GetFlattenedPathGeometry();
            Require(geometry.Figures.Count == (role == 1 ? 1 : 2), "role strokes");
            var start = geometry.Figures[0].StartPoint;
            Require(start.X == 3 && start.Y == (role == 0 ? 3 : 6), "role direction");
            void Sample(string step, bool active, int expected)
            {
                lamp.UpdateLayout();
                Require(lamp.ActualWidth == 20 && lamp.ActualHeight == 24 && lamp.IsMeasureValid, "fixed slot");
                Require((mark.Visibility == Visibility.Visible) == active, step);
                foreach (int dpi in new[]{96,120,144,168,192,216,240})
                {
                    int w = 20 * dpi / 96, h = 24 * dpi / 96;
                    var image = new RenderTargetBitmap(w, h, dpi, dpi, PixelFormats.Pbgra32);
                    image.Render(lamp);
                    var values = new int[w*h];
                    image.CopyPixels(values,w*4,0);
                    ReadFace((x,y) => values[y*w+x], w/2,h/2,12*dpi/96,role,active,expected,"WPF "+step);
                }
            }
            Sample("idle",false,rgb);
            lamp.Hold(true);
            Sample("down",true,Shade(rgb));
            lamp.IsEnabled = false;
            Sample("disabled",false,Gray);

            lamp.Hold(false);
            lamp.IsEnabled = true;
            Sample("restored",false,rgb);
        }
        Console.WriteLine("PASS WPF three roles across seven scales");
    }

    [DllImport("user32.dll")] static extern IntPtr SendMessageW(IntPtr hwnd, int msg, IntPtr key, IntPtr pos);
    static void Mouse(F.Control c,int msg,int key,int x,int y)
    {
        SendMessageW(c.Handle,msg,(IntPtr)key,(IntPtr)((y<<16)|(x & 65535)));
        c.Update();
    }

    static void Forms(Assembly assembly)
    {
        Type Kind(string name) => assembly.GetType("Macdows.WinFormsInline."+name,true);
        using var host = new F.Form { ClientSize = new D.Size(360,100) };
        var bar = (F.ToolStrip)Activator.CreateInstance(Kind("TitleStrip+LightStrip"), true);
        bar.GripStyle = F.ToolStripGripStyle.Hidden;
        bar.Padding = F.Padding.Empty;
        bar.CanOverflow = false;
        host.Controls.Add(bar);
        for (int i=0; i<3; i++)
        {
            var item = (F.ToolStripButton)Activator.CreateInstance(Kind("TitleStrip+LightItem"), new object[]{i==0});
            item.ForeColor = D.Color.FromArgb(Palette[i] | unchecked((int)0xff000000));
            var slot = i;
            item.MouseDown += (_,e) => bar.GetType().GetProperty("PressedRole").SetValue(bar,
                e.Button == F.MouseButtons.Left ? slot : -1);
            bar.Items.Add(item);
        }
        var close = (F.Button)Activator.CreateInstance(Kind("FormsLight+CloseButton"), true);
        close.Location = new D.Point(0,60);
        host.Controls.Add(close);
        host.Show();
        F.Application.DoEvents();
        for (int role=0;role<4;role++)
        {
            var item = role<3 ? bar.Items[role] : null;
            F.Control target = item==null ? close : bar;
            var bounds = item==null ? close.ClientRectangle : item.Bounds;
            int x = bounds.Left+(bounds.Width+(item?.Padding.Left ?? 0))/2, y = bounds.Top+bounds.Height/2;
            int diameter = (item?.Image ?? close.BackgroundImage).Width;
            int rgb = Palette[role%3];
            void Sample(string step,bool active,int expected)
            {
                Require(bounds==(item==null?close.ClientRectangle:item.Bounds),"unchanged position");
                using var bitmap = new D.Bitmap(target.Width,target.Height);
                target.DrawToBitmap(bitmap,target.ClientRectangle);
                ReadFace((a,b)=>bitmap.GetPixel(a,b).ToArgb(),x,y,diameter,role,active,expected,"Forms "+step);
            }
            Sample("idle", false,rgb);
            Mouse(target,0x200,0,x,y);
            Sample("hover",true,rgb);
            Mouse(target,0x201,1,x,y);
            Sample("down",true,Shade(rgb));
            Mouse(target,0x200,1,-10,-10);
            Sample("drag out",false,rgb);
            if (item!=null)
            {
                int next = (role+1)%3;
                var peer = bar.Items[next];
                int left = peer.Bounds.Left + (peer.Width+peer.Padding.Left)/2;
                Mouse(target,0x200,1,left,y);
                using var sample = new D.Bitmap(target.Width,target.Height);
                bar.DrawToBitmap(sample,bar.ClientRectangle);
                ReadFace((a,b)=>sample.GetPixel(a,b).ToArgb(),left,y,diameter,next,false,Palette[next],"Forms adjacent");
            }
            Mouse(target,0x200,1,x,y);
            Sample("return",true,Shade(rgb));
            Mouse(target,0x202,0,x,y);
            Mouse(target,0x2a3,0,0,0);
            Sample("leave",false,rgb);
            if (item!=null)
            {
                Mouse(target,0x200,0,x,y);
                Mouse(target,0x201,1,x,y);
                Mouse(target,role==0?0x1f:0x215,0,0,0);
                Sample("cancel",false,rgb);
                Require((int)bar.GetType().GetProperty("PressedRole").GetValue(bar)==-1,"stale press");
                Mouse(target,0x202,0,x,y);
            }
            if (item==null) close.Enabled=false; else item.Enabled=false;
            Mouse(target,0x200,0,x,y);
            Sample("disabled",false,Gray);
            if (item!=null) item.Enabled=true;
            Mouse(target,0x2a3,0,0,0);
        }
        Console.WriteLine("PASS Forms hover press drag-out reentry leave disabled");
    }

    [STAThread] static int Main(string[] args)
    {
        try
        {
            Wpf(Assembly.LoadFrom(args[0]));
            Forms(Assembly.LoadFrom(args[1]));
            Console.WriteLine("PASS checks="+checks);
            return 0;
        }
        catch(Exception ex) { Console.WriteLine(ex); return 1; }
    }
}

