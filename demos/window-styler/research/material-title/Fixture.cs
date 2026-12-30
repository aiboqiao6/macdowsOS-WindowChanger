using System;
using System.Drawing;
using System.IO;
using System.Linq;
using System.Diagnostics;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows.Forms;
using System.Threading;
using MaterialSkin;
using MaterialSkin.Controls;

class TestForm : MaterialForm
{
    public int draws;
    public bool first;
    protected override void OnPaint(PaintEventArgs e)
    {
        if(draws++==0) first=Controls.OfType<ToolStrip>().Any(t=>t.Left==0 && t.Items.Count==3);
        base.OnPaint(e);
    }
    public Rectangle Role(string name)
    {
        return (Rectangle)typeof(MaterialForm).GetProperty("_"+name+"Bounds",BindingFlags.NonPublic|BindingFlags.Instance).GetValue(this,null);
    }
}

class StatusTest
{
    [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr context);
    [DllImport("user32.dll")] static extern int GetDpiForWindow(IntPtr h);
    [DllImport("user32.dll")] static extern int GetWindowLongW(IntPtr h, int index);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr h, string key);
    [DllImport("user32.dll", CharSet=CharSet.Unicode)] static extern int RegisterWindowMessageW(string key);
    [DllImport("user32.dll")] static extern IntPtr SendMessageW(IntPtr h,int code,IntPtr w,IntPtr l);
    [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr h, out Rectangle rect);
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out Rectangle rect);
    static int checks;
    static void Check(bool ok, string claim)
    {
        Console.WriteLine((ok?"PASS ":"FAIL ")+claim);
        if(!ok) throw new InvalidOperationException(claim);
        checks++;
    }
    static Point Center(Rectangle r) {return new Point(r.Left+r.Width/2,r.Top+r.Height/2);}
    static void Pump(Form form) {form.Refresh(); Application.DoEvents();}
    static void Click(ToolStrip strip,int role)
    {
        var p = Center(strip.Items[role].Bounds);
        var pt = new IntPtr(p.X | (p.Y << 16));
        SendMessageW(strip.Handle,0x200,IntPtr.Zero,pt);
        SendMessageW(strip.Handle,0x201,new IntPtr(1),pt);
        SendMessageW(strip.Handle,0x202,IntPtr.Zero,pt);
        Application.DoEvents();
    }
    static IntPtr Packed(Point p){return new IntPtr((p.X&65535)|(p.Y<<16));}
    static void Run(string[] args)
    {
        bool existing=args.Length==2;
        var folder=Path.GetDirectoryName(args[0]);
        using(var form=new TestForm())
        {
            form.Size=new Size(820,410);
            form.Text="Framework preview";
            form.StartPosition=FormStartPosition.CenterScreen;
            var skin=MaterialSkinManager.Instance;
            skin.AddFormToManage(form);
            var body=new TextBox {Dock=DockStyle.Fill,Multiline=true,Text="preserve document"};
            form.Controls.Add(body);
            var tucked = new Button { Visible=false, Bounds=new Rectangle(15,0,48,20) };
            form.Controls.Add(tucked);
            int closing=0;
            form.FormClosing+=delegate(object sender,FormClosingEventArgs e){closing++;e.Cancel=true;};
#if LIMITED
            form.MaximizeBox=false;
#endif
            var handle=form.Handle;
            var diagnostic=RegisterWindowMessageW("Macdows.WindowStyler.Diagnostics.v1");
            Func<int,int,int> metric=(k,i)=>SendMessageW(handle,diagnostic,new IntPtr(k),new IntPtr(i)).ToInt32();
            form.Show(); Pump(form);
            var initialBody=body.Bounds;
            var initialRow=form.Role("statusBar");
            var initialSize=form.ClientSize;
            var style=GetWindowLongW(handle,-16);
            Console.WriteLine("initial {0:x8} {1} {2} {3} {4}",style,form.FormBorderStyle,initialSize,initialRow,initialBody);
            if(existing)
            {
                Check(form.Controls.Count==2 && !tucked.Visible && GetPropW(handle,"Macdows.WindowStyler.Owner.v1")==IntPtr.Zero,"original framework row");
                using(var created=EventWaitHandle.OpenExisting(args[1]+"-created"))created.Set();
            }
            var elapsed=Stopwatch.StartNew();
            while(elapsed.ElapsedMilliseconds<4000 && GetPropW(handle,"Macdows.WindowStyler.Owner.v1")==IntPtr.Zero)
            {Application.DoEvents();Thread.Sleep(10);}
            Pump(form);
            Console.WriteLine("adapter={0} style={1:x8} first={2} assembly={3}",GetPropW(handle,"Macdows.WindowStyler.Adapter.v1"),GetWindowLongW(handle,-16),form.first,
                AppDomain.CurrentDomain.GetAssemblies().Any(x=>x.GetName().Name.StartsWith("MacdowsFormsManaged")));
            Check(GetPropW(handle,"Macdows.WindowStyler.Adapter.v1").ToInt64()==283,"managed adapter selected");
            var strip=form.Controls.OfType<ToolStrip>().Single();
            Check(form.ClientSize==initialSize && initialBody==body.Bounds && initialRow==form.Role("statusBar") && body.Top>=initialRow.Bottom,"original body and status geometry");
            if(!existing)Check(form.first,"first draw already has the lights");
            Action<string> geometry=delegate(string phase){
                var row=form.Role("statusBar");
                var origin=form.PointToScreen(Point.Empty);
                var x=Enumerable.Range(0,3).Select(i=>metric(16,i)-origin.X).ToArray();
                int dpi=GetDpiForWindow(handle),slot=(20*dpi+48)/96,gap=(8*dpi+48)/96;
                Console.WriteLine("{0} dpi={1} x={2} strip={3} row={4} roles={5} body={6}",phase,dpi,string.Join(",",x),strip.Bounds,row,string.Join(",",strip.Items.Cast<ToolStripItem>().Select(i=>i.Enabled)),body.Bounds);
                Check(strip.Left==row.Left && strip.Top==row.Top && strip.Height==row.Height && strip.Width==gap+slot*3 &&
                    x.SequenceEqual(new[]{gap+slot/2,gap+slot+slot/2,gap+slot*2+slot/2}) &&
                    strip.Items.Cast<ToolStripItem>().All(i=>i.Image.Width==Math.Min((12*dpi+48)/96,row.Height-4)),phase+" physical edge and measured row");
                var old=new[]{"minButton","maxButton","xButton"}.Select(k=>Center(form.Role(k))).ToArray();
                Check(old.All(p=>SendMessageW(handle,0x84,IntPtr.Zero,Packed(form.PointToScreen(p))).ToInt32()==2),phase+" old places drag");
                using(var image=new Bitmap(form.Width,form.Height))
                {
                    form.DrawToBitmap(image,new Rectangle(Point.Empty,form.Size));
                    using(var crop=image.Clone(row,image.PixelFormat))crop.Save(Path.Combine(folder,phase+".png"));
                    var fill=image.GetPixel(row.Width/2,row.Height/2).ToArgb();
                    Check(old.All(p=>image.GetPixel(p.X,p.Y).ToArgb()==fill) && image.GetPixel(1,row.Height/2).ToArgb()==fill &&
                        fill==skin.ColorScheme.DarkPrimaryColor.ToArgb(),phase+" same theme at both ends");
                    var colors=new[]{Color.FromArgb(255,95,87),Color.FromArgb(255,189,46),Color.FromArgb(40,200,64)};
                    for(int i=0;i<3;i++)
                    {
                        var p=new Point(metric(16,i)-origin.X,metric(17,i)-origin.Y);
                        if(!strip.Items[i].Enabled)colors[i]=Color.FromArgb(150,150,150);
                        if(strip.Items[i].Enabled && form!=System.Windows.Forms.Form.ActiveForm) colors[i]=Color.FromArgb(181,181,181);
                        Console.WriteLine("pixel {0} {1}",p,image.GetPixel(p.X,p.Y));
                        Check(image.GetPixel(p.X,p.Y).ToArgb()==colors[i].ToArgb(),phase+" lamp "+i);
                    }
                }
            };
            geometry("initial");
            // Exercise the real toolkit geometry without changing system DPI.
            var heightField=typeof(MaterialForm).GetField("STATUS_BAR_HEIGHT",
                BindingFlags.NonPublic|BindingFlags.Public|BindingFlags.Instance|BindingFlags.Static);
            var savedHeight=heightField.GetValue(form);
            try {
                heightField.SetValue(form,16);
                form.PerformLayout();
                Pump(form);
                geometry("compact");
                heightField.SetValue(form,10);
                form.PerformLayout();
                Pump(form);
                geometry("narrow");
            } finally {
                heightField.SetValue(form,savedHeight);
                form.PerformLayout();
                Pump(form);
            }
            Check(strip.Visible && strip.Bounds.Height==initialRow.Height && initialBody==body.Bounds &&
                strip.Items.Cast<ToolStripItem>().All(i=>i.Image.Width==(12*GetDpiForWindow(handle)+48)/96),
                "standard diameter restored after compact row");
            Check(!tucked.Visible && tucked.Bounds.IntersectsWith(strip.Bounds) && strip.Visible &&
                metric(9,0)>0,"hidden control does not reserve the original row");
            tucked.Visible=true;
            Pump(form);
            Check(tucked.Visible && !strip.Visible && metric(9,0)==0 &&
                form.Controls.Cast<Control>().All(c=>c==body || c==tucked || !c.Visible),
                "showing an existing control yields both ends");
            tucked.Visible=false;
            Pump(form);
            Check(!tucked.Visible && strip.Visible && metric(9,0)>0 && initialBody==body.Bounds,
                "hiding an existing control returns both ends");
            var info=Marshal.AllocHGlobal(140);
            try{
                Marshal.WriteInt32(info,140);
                SendMessageW(handle,0x33f,IntPtr.Zero,info);
                Check(new[]{2,3,5}.All(i=>Marshal.ReadInt32(info,20+i*4)==0x8001 &&
                    Enumerable.Range(0,4).All(j=>Marshal.ReadInt32(info,44+i*16+j*4)==0)),"native roles hidden and disabled");
            }finally{Marshal.FreeHGlobal(info);}
            foreach(var name in new[]{"minButton","maxButton","xButton"}){
                var old=Packed(Center(form.Role(name)));
                SendMessageW(handle,0x200,IntPtr.Zero,old);SendMessageW(handle,0x201,new IntPtr(1),old);SendMessageW(handle,0x202,IntPtr.Zero,old);
            }
            Pump(form);
            Check(closing==0 && form.WindowState==FormWindowState.Normal,"old framework mouse targets inert");
            var originalStyle=form.FormStyle;
            form.FormStyle=MaterialForm.FormStyles.StatusAndActionBar_None;
            Pump(form);
            Check(form.Role("statusBar").Height==0 && !strip.Visible && metric(9,0)==0 &&
                form.Controls.Cast<Control>().All(c=>c==body || !c.Visible),"no synthetic row when framework hides chrome");
            form.FormStyle=originalStyle;
            Pump(form);
            Check(strip.Visible && strip.Bounds.Top==0 && body.Bounds==initialBody &&
                form.Role("statusBar")==initialRow,"return to original row");
            using(var occupied=new Button { Bounds=new Rectangle(0,0,42,20) }) {
                form.Controls.Add(occupied); Pump(form);
                Check(occupied.Visible && !strip.Visible && metric(9,0)==0,"yield to real caption control");
                form.Controls.Remove(occupied); Pump(form);
                Check(strip.Visible && body.Bounds==initialBody,"recover after control removed");
            }
            // Layout runs before DockStyle.Fill receives the new client bounds.
            var padding=form.Padding;
            form.Padding=Padding.Empty;
            Pump(form);
            Console.WriteLine("docked body={0}, visible={1}, padding={2}",body.Bounds,strip.Visible,form.Padding);
            Check(body.Top==0 && !strip.Visible && metric(9,0)==0 &&
                form.Controls.Cast<Control>().All(c=>c==body || !c.Visible),"full client takes priority over lamps");
            form.Padding=padding;
            Pump(form);
            Check(body.Bounds==initialBody && strip.Visible && metric(9,0)>0,"left cluster recovers after docked body moves back");
            using(var occupant=new Button { Bounds=new Rectangle(150,0,50,20) }) {
                form.Controls.Add(occupant); Pump(form);
                bool cover=true;
                LayoutEventHandler adjust=delegate {
                    occupant.Left=cover ? 15 : 150;
                };
                form.Layout+=adjust;
                form.PerformLayout();
                Pump(form);
                Console.WriteLine("late control={0}, visible={1}",occupant.Bounds,strip.Visible);
                Check(!strip.Visible && metric(9,0)==0 && occupant.Visible,"later layout handler owns occupied slot");
                cover=false;
                form.PerformLayout();
                Pump(form);
                Check(strip.Visible && body.Bounds==initialBody,"return after later layout handler");
                form.Layout-=adjust;
                occupant.Left=form.Role("xButton").Left;
                Pump(form);
                Check(!strip.Visible && metric(9,0)==0 && occupant.Visible,"yield both ends to right-side content");
                form.Controls.Remove(occupant);
                Pump(form);
                Check(strip.Visible && body.Bounds==initialBody,"return after right-side content removed");
            }
            skin.ColorScheme=new ColorScheme(Primary.Green500,Primary.Green700,Primary.Green200,Accent.Red100,TextShade.WHITE);
            form.Width+=120;
            Pump(form);geometry("retheme");
            Check(strip.Items[0].Enabled && strip.Items[1].Enabled && strip.Items[2].Enabled==form.MaximizeBox,"inherits framework command policy");
            Click(strip,2);Pump(form);
#if LIMITED
            Check(form.WindowState==FormWindowState.Normal,"disabled maximize inert");
#else
            Check(form.WindowState==FormWindowState.Maximized,"maximize");geometry("maximized");
            Click(strip,2);Pump(form);
            Check(form.WindowState==FormWindowState.Normal,"restore");
#endif
            Click(strip,1);Pump(form);
            Check(form.WindowState==FormWindowState.Minimized,"minimize");
            form.WindowState=FormWindowState.Normal;Pump(form);
            Click(strip,0);Pump(form);
            Check(closing==1 && form.Visible && form.Handle==handle,"single close and veto");
            initialBody=body.Bounds; initialSize=form.ClientSize;
            using(var ready=EventWaitHandle.OpenExisting(args[1]))
            using(var resume=EventWaitHandle.OpenExisting(args[1]+"-resume"))
            {
                ready.Set();elapsed.Restart();
                while(!resume.WaitOne(10) && elapsed.ElapsedMilliseconds<7000)Application.DoEvents();
            }
            Pump(form);
            Check(form.Handle==handle && form.ControlBox && strip.IsDisposed && form.Controls.Count==2 &&
                tucked.Parent==form && !tucked.Visible && !tucked.IsDisposed &&
                body.Bounds==initialBody && form.ClientSize==initialSize && body.Text=="preserve document" &&
                form.Role("statusBar").Height==initialRow.Height && (!existing || style==GetWindowLongW(handle,-16)),"original frame and body restored");
            Console.WriteLine("completed checks="+checks);
        }
    }

    [STAThread] static int Main(string[] args)
    {
        Console.SetOut(new StreamWriter(args[0]){AutoFlush=true});
        try
        {
            Application.SetUnhandledExceptionMode(UnhandledExceptionMode.CatchException);
            Application.ThreadException+=delegate(object sender,ThreadExceptionEventArgs e){Console.WriteLine(e.Exception);Environment.Exit(3);};
#if !UNAWARE
            SetProcessDpiAwarenessContext(new IntPtr(-4));
#endif
            Application.EnableVisualStyles();
            Run(args);
            return 0;
        }
        catch(Exception e){Console.WriteLine(e);return 1;}
    }
}
