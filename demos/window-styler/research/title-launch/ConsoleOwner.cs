using System;
using System.Diagnostics;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading;

// Run as a fresh console program through the packaged launcher. Inspect
// only this client's own system proxy and its actual owner.
internal static class ConsoleOwner {
    [DllImport("kernel32")] static extern IntPtr GetConsoleWindow();
    [DllImport("user32")] static extern IntPtr GetWindow(IntPtr h,uint flag);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern IntPtr GetProp(IntPtr h,string key);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr h,out int p);
    [DllImport("user32",CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessage(string key);
    [DllImport("user32")] static extern IntPtr SendMessageTimeout(IntPtr h,uint key,IntPtr w,IntPtr l,uint mode,uint timeout,out IntPtr result);
    [DllImport("dwmapi")] static extern int DwmGetWindowAttribute(IntPtr h,uint attr,out Rect rect,int size);
    [StructLayout(LayoutKind.Sequential)] struct Rect {public int L,T,R,B;}
    [DllImport("user32")] static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
    static int Main() {
        SetProcessDpiAwarenessContext((IntPtr)(-4));
        var path=System.Reflection.Assembly.GetExecutingAssembly().Location;
        using(var log=new StreamWriter(Path.ChangeExtension(path,"log")))
        using(var client=Process.GetCurrentProcess()) {
            log.AutoFlush=true;
            var born=client.StartTime.ToUniversalTime().ToFileTimeUtc();
            IntPtr proxy, owner=IntPtr.Zero, raw=GetConsoleWindow();
            for(int i=0;i<32;i++){
                owner=GetWindow(raw,4);
                if(owner!=IntPtr.Zero && IsWindowVisible(owner) && GetProp(owner,"Macdows.WindowStyler.OwnerLease.v1")!=IntPtr.Zero) break;
                Thread.Sleep(250);
            }
            int pid;
            if(owner==IntPtr.Zero || GetWindowThreadProcessId(owner,out pid)==0 || pid==client.Id) return 1;
            log.WriteLine("client={0} proxy={1} host={2} pid={3}",client.Id,raw,owner,pid);
            if(TitleLaunch.ConsoleFrame(client,path,born-1,out proxy)!=owner || proxy!=raw) return 2;
            if(TitleLaunch.ConsoleFrame(client,path,born+1,out proxy)!=IntPtr.Zero ||
               TitleLaunch.ConsoleFrame(client,path+".other",born-1,out proxy)!=IntPtr.Zero ||
               TitleLaunch.ConsoleFrame(null,path,born-1,out proxy)!=IntPtr.Zero ||
               TitleLaunch.ConsoleFrame(client,path,0,out proxy)!=IntPtr.Zero) return 3;
            log.WriteLine("PASS fresh client, wrong image, stale client, missing process, missing timestamp");
            var adapter=GetProp(owner,"Macdows.WindowStyler.Adapter.v1");
            if(adapter==IntPtr.Zero || GetProp(owner,"Macdows.WindowStyler.OwnerLease.v1")==IntPtr.Zero) return 4;
            log.WriteLine("PASS adapter={0} lease=true",adapter);
            Rect rect;
            if(DwmGetWindowAttribute(owner,9,out rect,16)==0){
                uint key=RegisterWindowMessage("Macdows.WindowStyler.Diagnostics.v1");
                for(int i=0;i<3;i++){
                    IntPtr x,y;
                    if(SendMessageTimeout(owner,key,(IntPtr)16,(IntPtr)i,34,400,out x)!=IntPtr.Zero &&
                       SendMessageTimeout(owner,key,(IntPtr)17,(IntPtr)i,34,400,out y)!=IntPtr.Zero &&
                       x.ToInt64()>=rect.L && x.ToInt64()<rect.R && y.ToInt64()>=rect.T && y.ToInt64()<rect.B)
                        log.WriteLine("center={0},{1}",x.ToInt64()-rect.L,y.ToInt64()-rect.T);
                }
            }
            if (TitleLaunch.PreparingDocument(client.Id)) return 5;
            using (var doc=new System.Windows.Forms.Form()) {
                doc.FormBorderStyle=System.Windows.Forms.FormBorderStyle.SizableToolWindow;
                var tool=doc.Handle;
                if (TitleLaunch.PreparingDocument(client.Id)) return 6;
                doc.FormBorderStyle=System.Windows.Forms.FormBorderStyle.Sizable;
                var frame=doc.Handle;
                if (!TitleLaunch.PreparingDocument(client.Id) || TitleLaunch.PreparingDocument(0)) return 7;
            }
            if (TitleLaunch.PreparingDocument(client.Id)) return 8;
            log.WriteLine("PASS pending native document, hidden tool and disposal");
            log.WriteLine("PASS owner verified");
            return 0;
        }
    }
}
