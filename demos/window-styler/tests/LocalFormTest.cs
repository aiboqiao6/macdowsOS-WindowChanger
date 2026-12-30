using System;
using System.Drawing;
using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using WindowChanger;

// Build with LocalFormCaption.cs and carry the same-bitness host alongside this test.
sealed class LocalFormTest : Form
{
    [StructLayout(LayoutKind.Sequential)]
    struct Box { public int left, top, right, bottom; }

    [DllImport("user32")] static extern bool SetProcessDpiAwarenessContext(IntPtr dpi);
    [DllImport("user32")] static extern int GetDpiForWindow(IntPtr hwnd);
    [DllImport("user32")] static extern IntPtr GetMenu(IntPtr hwnd);
    [DllImport("user32")] static extern IntPtr GetWindowDC(IntPtr hwnd);
    [DllImport("user32")] static extern int ReleaseDC(IntPtr hwnd, IntPtr dc);
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr hwnd, out Box r);
    [DllImport("user32")] static extern IntPtr WindowFromPoint(Point pt);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h, int m, IntPtr w, IntPtr l);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int RegisterWindowMessage(string message);
    [DllImport("dwmapi")] static extern int DwmGetWindowAttribute(IntPtr h, int key, out Box r, int bytes);
    [DllImport("dwmapi")] static extern int DwmFlush();
    [DllImport("gdi32")] static extern uint GetPixel(IntPtr dc, int x, int y);

    static void Require(bool ok, string test)
    {
        if (!ok) throw new Exception(test);
        Console.WriteLine("PASS " + test);
    }

    static void Settle()
    {
        var watch = Stopwatch.StartNew();
        do { Application.DoEvents(); System.Threading.Thread.Sleep(12); } while (watch.ElapsedMilliseconds < 330);
        DwmFlush();
    }

    int Metric(int code, int index)
    {
        int msg = RegisterWindowMessage("Macdows.WindowStyler.Diagnostics.v1");
        return (int)SendMessageW(Handle, msg, (IntPtr)code, (IntPtr)index);
    }

    void Zoom()
    {
        const int green = 0xefa2;
        SendMessageW(Handle, 0x211, IntPtr.Zero, IntPtr.Zero);
        SendMessageW(Handle, 0x11f, (IntPtr)(green | (0x8000 << 16)), GetMenu(Handle));
        SendMessageW(Handle, 0x11f, (IntPtr)(0xffff << 16), IntPtr.Zero);
        SendMessageW(Handle, 0x212, IntPtr.Zero, IntPtr.Zero);
        SendMessageW(Handle, 0x111, (IntPtr)green, IntPtr.Zero);
        Settle();
    }

    void VerifyRow()
    {
        Box bounds, outer;
        Require(DwmGetWindowAttribute(Handle, 9, out bounds, 16) == 0, "visible bounds");
        Require(GetWindowRect(Handle, out outer), "window bounds");
        int dpi = GetDpiForWindow(Handle);
        uint[] colors = { 0x575fff, 0x2ebdff, 0x40c828 };
        var dc = GetWindowDC(Handle);
        Require(dc != IntPtr.Zero, "window DC");
        try
        {
            int row = Metric(17, 0);
            for (int i = 0; i < 3; ++i)
            {
                int x = Metric(16, i), y = Metric(17, i);
                Require(y == row && y > bounds.top && y < PointToScreen(Point.Empty).Y &&
                        Math.Abs(x - bounds.left - (18 + 20 * i) * dpi / 96.0) <= 1, "left slot " + i);
                Require(WindowFromPoint(new Point(x,y)) == Handle, "unobstructed slot " + i);
                uint rgb = GetPixel(dc, x - outer.left, y - outer.top);
                Console.WriteLine("DPI {0} x={1} y={2} COLORREF={3:x6}", dpi, x - bounds.left, y - bounds.top, rgb);
                Require(rgb == colors[i], "painted face " + i);
            }
            uint previous = 0xffffffff;
            foreach (int dip in new int[]{5, 28, 48, 67})
            {
                int x = bounds.left + (dip * dpi + 48) / 96;
                Require(WindowFromPoint(new Point(x,row)) == Handle, "unobstructed spacing " + dip);
                uint pixel = GetPixel(dc, x - outer.left, row - outer.top);
                Require(pixel != 0xffffffff && (previous == 0xffffffff || previous == pixel), "same row fill " + dip);
                previous = pixel;
            }
        }
        finally { ReleaseDC(Handle, dc); }
    }

    void Test()
    {
        var outer = Bounds;
        var client = RectangleToScreen(ClientRectangle);
        IntPtr original = Handle;
        Require(LocalFormCaption.TryApply(this), "attach");
        Settle();
        VerifyRow();
        Require(Bounds == outer && RectangleToScreen(ClientRectangle) == client, "body unchanged");
        Zoom();
        Require(WindowState == FormWindowState.Maximized, "zoom");
        VerifyRow();
        Zoom();
        Require(WindowState == FormWindowState.Normal && Bounds == outer, "restore");
        Require(LocalFormCaption.TryRestore(this) && GetMenu(Handle) == IntPtr.Zero &&
                Handle == original && Bounds == outer && RectangleToScreen(ClientRectangle) == client, "handback");
    }

    protected override void OnShown(EventArgs e)
    {
        base.OnShown(e);
        try { Test(); }
        catch (Exception ex) { Console.Error.WriteLine(ex); Environment.ExitCode = 1; }
        finally { BeginInvoke(new Action(Close)); }
    }

    [STAThread] static void Main()
    {
        SetProcessDpiAwarenessContext((IntPtr)(-4));
        Application.EnableVisualStyles();
        using (var form = new LocalFormTest())
        {
            form.StartPosition = FormStartPosition.CenterScreen;
            form.Text = "WindowChanger";
            form.ClientSize = new Size(740, 350);
            form.Controls.Add(new Button { Text = "OK", Location = new Point(32, 45) });
            form.Controls.Add(new Label { Text = "Title layout", Location = new Point(32, 16) });
            Application.Run(form);
        }
    }
}
