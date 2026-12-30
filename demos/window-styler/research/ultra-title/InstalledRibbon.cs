using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Runtime.InteropServices;
using System.Text;
using System.Threading;
using Accessibility;

// This test reads only the blank instance it launches on the runner's private desktop.
// Dialog checks also use the blank frame's own toolbar commands. The printed
// row is an independent check on layout, never the source of an input position.
class InstalledRibbon
{
    [STAThread] static int Main(string[] args) { return CheckRecreation.VerifyRibbon(args); }
}

partial class CheckRecreation
{
    [DllImport("user32")] static extern bool PrintWindow(IntPtr window,IntPtr dc,uint flags);
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr window,out Box box);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr window);
    [DllImport("user32")] static extern bool IsWindowEnabled(IntPtr window);
    [DllImport("user32")] static extern bool IsZoomed(IntPtr window);
    [DllImport("user32")] static extern bool IsIconic(IntPtr window);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr window,int index);
    [DllImport("oleacc.dll")] static extern int AccessibleObjectFromWindow(IntPtr window,uint id,
        ref Guid iid,[MarshalAs(UnmanagedType.Interface)]out IAccessible accessible);
    [StructLayout(LayoutKind.Sequential)] struct Box { public int left,top,right,bottom; }

    static bool Until(Func<bool> condition,int limit)
    {
        var time=Stopwatch.StartNew();
        do { if(condition()) return true; Thread.Sleep(40); } while(time.ElapsedMilliseconds<limit);
        return false;
    }

    // WS_MAXIMIZE can change before the frame moves. Synchronize the snapshot
    // with the completed size transition rather than the style bit alone.
    static bool Transitioned(IntPtr frame,bool zoom,Box original,bool back)
    {
        Box box;
        return !IsIconic(frame) && IsZoomed(frame)==zoom && GetWindowRect(frame,out box) &&
            ((box.right-box.left==original.right-original.left &&
              box.bottom-box.top==original.bottom-original.top)==back);
    }

    static Point[] ReadRow(IntPtr window,string path,bool attached)
    {
        Box box;
        if(!GetWindowRect(window,out box)) throw new InvalidOperationException("missing main frame");
        using(var bmp=new Bitmap(box.right-box.left,Math.Min(box.bottom-box.top,125))) {
            using(var g=Graphics.FromImage(bmp)) {
                var dc=g.GetHdc();
                try { if(!PrintWindow(window,dc,0)) throw new InvalidOperationException("PrintWindow"); }
                finally { g.ReleaseHdc(dc); }
            }
            bmp.Save(path,System.Drawing.Imaging.ImageFormat.Png);
            var targets=new[]{0xff5f57,0xffbd2e,0x28c840};
            var points=new Point[3];
            for(int slot=0;slot<3;slot++) {
                var count=0;
                for(int y=0;y<bmp.Height;y++) for(int x=0;x<Math.Min(260,bmp.Width);x++)
                    if((bmp.GetPixel(x,y).ToArgb()&0xffffff)==targets[slot]) {
                        points[slot].Offset(x,y);
                        count++;
                    }
                Console.WriteLine("slot={0} pixels={1}",slot,count);
                Check(attached ? count>10 : count==0,"printed caption "+slot);
                if(attached) points[slot]=new Point(box.left+points[slot].X/count,box.top+points[slot].Y/count);
            }
            if(attached) {
                Console.WriteLine("row {0} {1} {2}",points[0],points[1],points[2]);
                Check(points[0].X<points[1].X && points[1].X<points[2].X &&
                    points[0].Y==points[1].Y && points[1].Y==points[2].Y,"left RGB command row");
            }
            return points;
        }
    }

    static IAccessible[] Commands(Process app, IntPtr frame, Point[] points)
    {
        int pid;
        if(app.HasExited || GetWindowThreadProcessId(frame,out pid)==0 || pid!=app.Id ||
            GetPropW(frame,"Macdows.WindowStyler.Adapter.v1").ToInt64()!=283)
            throw new InvalidOperationException("lost blank Ribbon frame");
        IAccessible title;
        var iid=typeof(IAccessible).GUID;
        Marshal.ThrowExceptionForHR(AccessibleObjectFromWindow(frame,0xfffffffe,ref iid,out title));
        Console.WriteLine("title role={0} count={1}",title.get_accRole(0),title.accChildCount);
        Check(Convert.ToInt32(title.get_accRole(0))==1 && title.accChildCount==3,"three live title actions");
        var buttons=new IAccessible[3];
        for(int i=0;i<buttons.Length;i++) {
            var button=buttons[i]=title.get_accChild(i+1) as IAccessible;
            if(button==null) throw new InvalidOperationException("missing lamp "+i);
            int left,top,width,height;
            button.accLocation(out left,out top,out width,out height,0);
            Console.WriteLine("slot={0} name={1} role={2} state={3} area={4},{5},{6},{7}",i,
                button.get_accName(0),button.get_accRole(0),button.get_accState(0),left,top,width,height);
            Check(Convert.ToInt32(button.get_accRole(0))==43 &&
                (Convert.ToInt32(button.get_accState(0))&0x8001)==0 &&
                !String.IsNullOrEmpty(button.get_accDefaultAction(0)) &&
                new Rectangle(left,top,width,height).Contains(points[i]),"enabled action matches lamp "+i);
        }
        return buttons;
    }

    static Process Blank(string path)
    {
        return Process.Start(new ProcessStartInfo(path){UseShellExecute=false});
    }

    static Process Watch(string path,string token,Process existing,string folder,out IntPtr original)
    {
        original=IntPtr.Zero;
        if(existing!=null) {
            IntPtr window=IntPtr.Zero;
            Check(Until(delegate {
                existing.Refresh();
                window=existing.MainWindowHandle;
                return window!=IntPtr.Zero && IsWindowVisible(window) && IsWindowEnabled(window) &&
                    (GetWindowLongW(window,-16)&0xcf0000)==0xcf0000 && GetPropW(window,Owner)==IntPtr.Zero;
            },7500),"visible unclaimed Standard main window");
            existing.WaitForInputIdle(3000);
            ReadRow(window,Path.Combine(folder,"before.png"),false);
            original=window;
        }
        return Start(path,"--background --desktop-startup --test-mode "+token);
    }

    public static int VerifyRibbon(string[] args)
    {
        int length;
        var desktop=new StringBuilder(255);
        bool close=Array.IndexOf(args,"--close")>=3;
        bool about=Array.IndexOf(args,"--about")>=3;
        bool protectedInput=Array.IndexOf(args,"--protected")>=3;
        bool progress=protectedInput || Array.IndexOf(args,"--progress")>=3;
        bool picker=Array.IndexOf(args,"--picker-response")>=3;
        bool stockPicker=args.Length==4 && args[3]=="--stock-picker";
        bool mirror=Array.IndexOf(args,"--mirror")>=3;
        bool dialogs=Array.IndexOf(args,"--dialogs")>=3;
        bool late=Array.IndexOf(args,"--existing")>=3;
        if(args.Length!=3+(mirror?1:0)+(picker?1:0)+(stockPicker?1:0)+(about?1:0)+(dialogs?1:0)+(progress?1:0)+(late?1:0)+(close?1:0) || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),2,desktop,510,out length) ||
            !desktop.ToString().StartsWith("WindowChanger-StartupTest-Capture-")) return 2;
        if(stockPicker) {
            try {
                using(var app=Blank(args[1])) {
                    var frame=IntPtr.Zero;
                    Check(Until(delegate {
                        app.Refresh();
                        frame=app.MainWindowHandle;
                        return frame!=IntPtr.Zero && IsWindowEnabled(frame) && IsWindowVisible(frame) &&
                            (GetWindowLongW(frame,-16)&0xcf0000)==0xcf0000;
                    },7500),"original Standard frame");
                    app.WaitForInputIdle(3000);
                    Check(Find(app,Owner)==IntPtr.Zero,"no controller ownership");
                    CheckModal(app,frame,null,"Compare Files",stockPicker:true);
                    Check(Send(app,frame,0x10,0)==0 && app.WaitForExit(4000),"closed blank test instance");
                }
                return 0;
            } catch(Exception e) { Console.WriteLine(e); return 1; }
        }
        var token="ribbon-"+Guid.NewGuid().ToString("N");
        var control=IntPtr.Zero;
        IntPtr previous;
        using(var existing=late ? Blank(args[1]) : null)
        using(var controller=Watch(args[0],token,existing,args[2],out previous))
        try {
            Check(Until(delegate {
                control=Find(controller,"Macdows.WindowChanger.Primary.v3");
                return Send(controller,control,Test,22)==1;
            },4000),"controller ready");
            using(var app=existing ?? Blank(args[1])) {
                var frame=IntPtr.Zero;
                Check(Until(delegate {
                    frame=late ? previous : Find(app,Owner);
                    return frame!=IntPtr.Zero && IsWindowVisible(frame) &&
                        GetPropW(frame,"Macdows.WindowStyler.Adapter.v1").ToInt64()==283;
                },8000),"installation claimed by Forms 283");
                app.WaitForInputIdle(3000);
                Check(Until(()=>IsWindowEnabled(frame) && (GetWindowLongW(frame,-16)&0x80000)!=0,3000),
                    "main frame accepts commands");
                if(late) Check(GetPropW(frame,Owner)!=IntPtr.Zero && frame==previous,"controller claimed same visible HWND");
                else Check(GetPropW(frame,"Macdows.WindowStyler.AttachTiming.v1").ToInt64()==1,"attached before show");
                EnumWindows(delegate(IntPtr w,IntPtr unused) {
                    int pid;
                    if(w!=frame && GetWindowThreadProcessId(w,out pid)!=0 && pid==app.Id && IsWindowVisible(w))
                        Console.WriteLine("other visible style={0:x} system menu={1} owned={2}",GetWindowLongW(w,-16),
                            (GetWindowLongW(w,-16)&0x80000)!=0,GetPropW(w,Owner)!=IntPtr.Zero);
                    return true;
                },IntPtr.Zero);
                string folder=args[2];
                bool zoom=IsZoomed(frame);
                Box original;
                Check(GetWindowRect(frame,out original),"initial frame size");
                var keys=Commands(app,frame,ReadRow(frame,Path.Combine(folder,"attached.png"),true));
                if(mirror || dialogs || progress || about || picker) {
                    if(mirror) {
                        CheckModal(app,frame,keys,"Compare Files",mirror:true);
                        Commands(app,frame,ReadRow(frame,Path.Combine(folder,"after-mirror.png"),true));
                    } else if(picker) {
                        CheckModal(app,frame,keys,"Compare Files",picker:true);
                        Check(GetPropW(frame,Owner)!=IntPtr.Zero,"main frame remains claimed");
                    } else if(about) {
                        CheckModal(app,frame,keys,"About");
                        Commands(app,frame,ReadRow(frame,Path.Combine(folder,"after-about.png"),true));
                    } else if(progress) {
                        CheckModal(app,frame,keys,"Compare Files",folder,protectedInput);
                        Commands(app,frame,ReadRow(frame,Path.Combine(folder,"after-progress.png"),true));
                    } else CheckDialogs(app,frame,keys,folder);
                    Check(Send(app,frame,0x10,0)==0 && app.WaitForExit(4000),"closed blank test instance");
                    return 0;
                }
                if(close) {
                    keys[0].accDoDefaultAction(0);
                    Check(app.WaitForExit(4500) && app.ExitCode==0,"red closes blank application normally");
                    return 0;
                }
                var obsolete=keys[2];
                keys[2].accDoDefaultAction(0);
                Check(Until(()=>Transitioned(frame,!zoom,original,false),2500),"green changes window state");
                keys=Commands(app,frame,ReadRow(frame,Path.Combine(folder,"changed.png"),true));
                Check((Convert.ToInt32(obsolete.get_accState(0))&0x8001)==0x8001,"previous green withdrawn");
                obsolete.accDoDefaultAction(0);
                Check(IsZoomed(frame)!=zoom,"old green inactive after relayout");
                keys[2].accDoDefaultAction(0);
                Check(Until(()=>Transitioned(frame,zoom,original,true),2500),"green returns to original state");
                keys=Commands(app,frame,ReadRow(frame,Path.Combine(folder,"returned.png"),true));
                keys[1].accDoDefaultAction(0);
                Check(Until(()=>IsIconic(frame),2000),"yellow minimizes");
                Send(app,frame,0x112,0xf120);
                Check(Until(()=>Transitioned(frame,zoom,original,true),2500),"restore");
                var held=Commands(app,frame,ReadRow(frame,Path.Combine(folder,"resumed.png"),true))[0];
                Check(Send(controller,control,0x111,105)==0 && GetPropW(frame,Owner)==IntPtr.Zero &&
                    GetPropW(frame,"Macdows.WindowStyler.Adapter.v1")==IntPtr.Zero,"controller handed back original frame");
                ReadRow(frame,Path.Combine(folder,"restored.png"),false);
                Check((Convert.ToInt32(held.get_accState(0))&0x8001)==0x8001,"detached red withdrawn");
                held.accDoDefaultAction(0);
                Check(!app.HasExited && IsWindowVisible(frame),"detached red left window open");
                Check(Send(app,frame,0x10,0)==0 && app.WaitForExit(4000),"closed blank test instance");
            }
            return 0;
        } catch(Exception ex) {Console.Error.WriteLine(ex);return 1;}
        finally {
            if(!controller.HasExited) {
                Send(controller,control,Test,9);
                Check(controller.WaitForExit(4000),"controller exit");
            }
        }
    }
}
