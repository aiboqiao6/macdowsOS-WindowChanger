using System;
using System.Text;
using System.Runtime.InteropServices;
public static class TitlePath {
 [StructLayout(LayoutKind.Sequential)] public struct Rect {public int l,t,r,b;}
 [StructLayout(LayoutKind.Sequential)] public struct Pt {public int x,y;}
 [DllImport("user32.dll")] public static extern IntPtr SetThreadDpiAwarenessContext(IntPtr c);
 [DllImport("user32.dll")] public static extern uint GetDpiForWindow(IntPtr h);
 [DllImport("user32.dll")] public static extern IntPtr GetWindow(IntPtr h,int key);
 [DllImport("user32.dll")] public static extern IntPtr WindowFromPoint(Pt p);
 [DllImport("user32.dll")] public static extern int GetWindowLong(IntPtr h,int index);
 [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h,out Rect r);
 [DllImport("user32.dll")] public static extern bool ClientToScreen(IntPtr h,ref Pt p);
 [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h,out int pid);
 [DllImport("user32.dll",CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h,StringBuilder s,int n);
 [DllImport("user32.dll")] public static extern IntPtr SendMessageTimeout(IntPtr h,int m,IntPtr w,IntPtr l,int f,int ms,out IntPtr r);
 [DllImport("user32.dll")] static extern IntPtr GetAncestor(IntPtr h,int flags);
 [DllImport("user32.dll")] static extern bool ScreenToClient(IntPtr h,ref Pt p);
 [DllImport("user32.dll")] public static extern bool IsZoomed(IntPtr h);
 [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
 [DllImport("user32.dll")] public static extern IntPtr GetSystemMenu(IntPtr h,bool reset);
 [DllImport("user32.dll")] public static extern uint GetMenuState(IntPtr h,uint id,uint flags);
 public static int Edge(IntPtr h){
    Pt p=new Pt(); if(!ClientToScreen(h,ref p))throw new Exception("no client");
    return p.x;
 }
 static int Send(IntPtr h,int msg,int w,Pt p){
    IntPtr result;
    if(SendMessageTimeout(h,msg,new IntPtr(w),new IntPtr((p.y<<16)|(p.x&65535)),2,3000,out result)==IntPtr.Zero)
        throw new Exception("timeout "+msg);
    return (int)result;
 }
 public static IntPtr Route(IntPtr frame,int process,int x,int y,bool click){
    Pt p=new Pt{x=x,y=y}; int id;
    var h=WindowFromPoint(p);
    if (GetAncestor(h,2)!=frame || GetWindowThreadProcessId(h,out id)==0 || id!=process)
        throw new Exception("test target covered or changed");
    if (Send(frame,0x84,0,p)!=1 || Send(h,0x84,0,p)!=1)
        throw new Exception("not a client hit "+Tree(frame,x,y));
    if (click){
        if(!ScreenToClient(h,ref p))throw new Exception("lost receiver");
        Send(h,0x201,1,p);
        if(GetAncestor(h,2)!=frame || GetWindowThreadProcessId(h,out id)==0 || id!=process)
            throw new Exception("receiver changed");
        Send(h,0x202,0,p);
    }
    return h;
 }
 public static string Name(IntPtr h) {
    var s=new StringBuilder(128); GetClassName(h,s,128);return s.ToString();
 }
 public static string Describe(IntPtr h,int x,int y) {
    int pid; var tid=GetWindowThreadProcessId(h,out pid);
    Rect r; GetWindowRect(h,out r);Pt p=new Pt(); ClientToScreen(h,ref p);
    if(y!=int.MinValue) {
      if(x<r.l||y<r.t||x>=r.r||y>=r.b) return "";
      IntPtr result;
      bool ok=SendMessageTimeout(h,0x84,IntPtr.Zero,new IntPtr((y<<16)|(x&65535)),2,650,out result)!=IntPtr.Zero;
      return String.Format(" {0}={1}",h,ok?result.ToString():"timeout");
    }
    return String.Format("{0} {1} tid={2} {3:X8}/{4:X8} rect={5},{6},{7},{8} client={9},{10}",h,Name(h),tid,GetWindowLong(h,-16),GetWindowLong(h,-20),r.l,r.t,r.r,r.b,p.x,p.y);
 }
 public static string Tree(IntPtr h,int x,int y) {
    var s=new StringBuilder(Describe(h,x,y));
    for(var c=GetWindow(h,5);c!=IntPtr.Zero;c=GetWindow(c,2)){
      if(y==int.MinValue)s.Append("\n ");
      s.Append(Describe(c,x,y));
      if(Name(c).EndsWith("ContentBridge")){
        var q=GetWindow(c,5);if(q==IntPtr.Zero)continue;
        if(y==int.MinValue)s.Append("\n  ");
        s.Append(Describe(q,x,y));
      }
    }
    if(y!=int.MinValue){
       Pt p=new Pt{x=x,y=y};var t=WindowFromPoint(p);
       s.Append(" target=").Append(t).Append(" ").Append(Name(t));
    }
    return s.ToString();
 }
}
