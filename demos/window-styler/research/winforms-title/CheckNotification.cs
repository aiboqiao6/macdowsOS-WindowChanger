using System;
using System.IO;
using System.Linq;
using System.Windows.Forms;
using Macdows.WinFormsInline;

class CheckNotification
{
    static StreamWriter log;
    static void Check(bool ok, string name)
    {
        if (!ok) throw new Exception(name);
        log.WriteLine("pass " + name);
    }
    static Button First(TableLayoutPanel t)
    {
        var b = t.Controls.OfType<Button>().Single(x => x.Name == "MacdowsTitleLight0");
        Check(t.Controls.Cast<Control>().Where(x => x.Visible).All(x => x.Left >= b.Left),
              "physical left " + t.RightToLeft);
        var diameter=(12*b.DeviceDpi+48)/96;
        Check(b.Width==(20*b.DeviceDpi+48)/96 && b.BackgroundImage.Width==diameter &&
            b.BackgroundImage.Height==diameter && b.BackgroundImageLayout==ImageLayout.Center, "uniform red slot");
        using (var sample=new System.Drawing.Bitmap(b.Width,b.Height))
        {
            b.DrawToBitmap(sample,b.ClientRectangle);
            Check(sample.GetPixel(b.Width/2,b.Height/2).ToArgb()==System.Drawing.Color.FromArgb(255,95,87).ToArgb(),
                "painted red");
        }
        return b;
    }
    [STAThread]
    static int Main(string[] args)
    {
        using (log = new StreamWriter(args[0]))
        try
        {
            Application.EnableVisualStyles();
            using (var owner = new Form())
            using (var f = new Form { FormBorderStyle = FormBorderStyle.None, Width = 580 })
            {
                owner.Show();
                var outer = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 1, RowCount = 2 };
                outer.RowStyles.Add(new RowStyle(SizeType.Absolute, 9));
                outer.RowStyles.Add(new RowStyle(SizeType.Percent, 100));
                var grip = new PictureBox { Dock = DockStyle.Fill };
                var content = new UserControl { Dock = DockStyle.Fill };
                var t = new TableLayoutPanel { Dock = DockStyle.Fill, ColumnCount = 6, RowCount = 4 };
                f.Controls.Add(outer);
                outer.Controls.Add(grip, 0, 0);
                outer.Controls.Add(content, 0, 1);
                content.Controls.Add(t);
                for (int i = 0; i < 6; i++)
                    t.ColumnStyles.Add(new ColumnStyle(i == 3 ? SizeType.Percent : SizeType.AutoSize, 100));
                for (int i = 0; i < 4; i++) t.RowStyles.Add(new RowStyle(SizeType.AutoSize));
                var icon = new PictureBox { Width = 38, Height = 38 };
                t.Controls.Add(icon, 0, 0);
                t.SetColumnSpan(icon, 3);
                t.SetRowSpan(icon, 2);
                t.Controls.Add(new Label { Text = "Summary" }, 3, 0);
                var menu = new Button { Text = "Menu" };
                var original = new Button { Text = "Close" };
                t.Controls.Add(menu, 4, 0);
                t.Controls.Add(original, 5, 0);
                for (int i = 1; i <= 3; i += 2)
                {
                    var link = new LinkLabel { Text = "Link" };
                    t.Controls.Add(link, 3, i);
                    t.SetColumnSpan(link, 3);
                }
                for (int i = 0; i < 3; i++) t.Controls.Add(new Label { AutoSize = true, Text = "0" }, i, 2);
                var prev = new Button { Text = "<" };
                var next = new Button { Text = ">" };
                t.Controls.Add(prev, 0, 3);
                t.Controls.Add(next, 2, 3);
                int actions = 0, calls = 0, closing = 0;
                menu.Click += delegate { actions++; };
                prev.Click += delegate { actions++; };
                next.Click += delegate { actions++; };
                Action close = delegate { calls++; f.Close(); };
                original.Click += delegate { close(); };
                f.FormClosing += delegate(object s, FormClosingEventArgs e) { e.Cancel = ++closing == 1; };
                Check(NotificationTitle.Attach(f, t, menu, close) == null, "reject menu");
                var binding = NotificationTitle.Attach(f, t, original, close);
                Check(binding != null, "before show");
                f.Show(owner);
                Application.DoEvents();
                var old = First(t);
                Check(!original.Visible && !original.Enabled && grip.Visible && grip.Height > 0, "owned form");
                menu.PerformClick(); prev.PerformClick(); next.PerformClick();
                original.Enabled = true; original.Show(); original.PerformClick();
                Check(actions == 3 && calls == 0 && !original.Visible && !original.Enabled, "business and old input");
                old.PerformClick();
                Check(calls == 1 && closing == 1 && f.Visible, "close veto");
                t.BackColor = System.Drawing.Color.DarkSlateGray;
                old.PerformClick();
                Check(old.IsDisposed && calls == 1 && !original.Visible, "skin retired old input");
                old = First(t);
                t.RightToLeft = RightToLeft.Yes;
                Application.DoEvents();
                old.PerformClick();
                var current = First(t);
                Check(calls == 1 && t.GetColumnSpan(icon) == 3 && t.GetRowSpan(icon) == 2 &&
                    t.Controls.OfType<LinkLabel>().All(x => t.GetColumnSpan(x) == 3), "retired and spans");
                f.FormBorderStyle = FormBorderStyle.FixedDialog;
                Check(original.Visible && original.Enabled && t.ColumnCount == 6, "frame return");
                f.FormBorderStyle = FormBorderStyle.None;
                Application.DoEvents();
                First(t);
                content.Controls.Remove(t);
                Check(t.ColumnCount == 6 && original.Enabled && t.GetColumn(menu) == 4, "detach");
                content.Controls.Add(t);
                binding.Dispose();
                using (var again = NotificationTitle.Attach(f, t, original, close))
                {
                    current.PerformClick();
                    Check(again != null && calls == 1, "rebind");
                    First(t).PerformClick();
                    Check(calls == 2 && closing == 2 && f.IsDisposed, "single close");
                }
            }
            return 0;
        }
        catch (Exception e) { log.WriteLine(e); return 1; }
    }
}
