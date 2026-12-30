using System;
using System.Windows.Automation;
using System.Runtime.InteropServices;
class Walk {
 [DllImport("user32.dll")] static extern bool SetProcessDpiAwarenessContext(IntPtr ctx);
 [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr hwnd,out uint pid);
 static System.Diagnostics.Stopwatch timer=System.Diagnostics.Stopwatch.StartNew(); static int count; static AutomationElement action;
 static void Visit(AutomationElement e,int d,bool fixture) {
  if(d>15||++count>120)return;
  var info=e.Current;
  var type=info.ControlType;
  var name=fixture?info.Name:"";
  Console.Write("at="+timer.ElapsedMilliseconds+" ");Console.WriteLine("{0}{1} {2} {3} {4} {5} {6} {7}",new string(' ',d),info.FrameworkId,info.ClassName,type.ProgrammaticName,info.BoundingRectangle,info.IsEnabled,e.GetCurrentPropertyValue(AutomationElement.IsInvokePatternAvailableProperty),name);
  if(fixture && name=="Allowed button" && type==ControlType.Button){
   if(action==null)action=e;
  }
  if((!fixture && type==ControlType.Document)||type==ControlType.Button)return;
  var w=TreeWalker.RawViewWalker;
  for(var c=w.GetFirstChild(e);c!=null&&count<120;c=w.GetNextSibling(c)) Visit(c,d+1,fixture);
 }
 [MTAThread] static int Main(string[] a) {
  SetProcessDpiAwarenessContext((IntPtr)(-4));
  IntPtr w=new IntPtr(long.Parse(a[0]));
  uint p;GetWindowThreadProcessId(w,out p);
  if(p==0||p!=uint.Parse(a[1]))return 2;
  var e=AutomationElement.FromHandle(w);
  Console.WriteLine("start="+timer.ElapsedMilliseconds);Visit(e,0,a.Length==3&&a[2]=="fixture");
  Console.WriteLine("done="+timer.ElapsedMilliseconds);if(action!=null && a[2]=="fixture"){((InvokePattern)action.GetCurrentPattern(InvokePattern.Pattern)).Invoke(); Console.WriteLine("invoked="+timer.ElapsedMilliseconds);} return 0;
 }
}

