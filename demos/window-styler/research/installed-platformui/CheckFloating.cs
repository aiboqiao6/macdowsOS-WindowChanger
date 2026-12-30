// An isolated, disposable solution and a dedicated test profile. No clicks,
// active-object lookup, global IDE selection or changes to open user projects.
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Runtime.InteropServices.ComTypes;
using System.Text;
using System.Threading;
using System.Windows.Automation;
using Ole = Microsoft.VisualStudio.OLE.Interop;
using Themes = Microsoft.Internal.VisualStudio.Shell.Interop;

// A just-created VS document can temporarily reject automation requests.
// OLE retries only a rejected call, never one already accepted by the IDE.
[ComImport, Guid("00000016-0000-0000-C000-000000000046"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
interface ICallFilter {
    [PreserveSig] int HandleInComingCall(int type, IntPtr caller, int elapsed, IntPtr info);
    [PreserveSig] int RetryRejectedCall(IntPtr callee, int elapsed, int rejection);
    [PreserveSig] int MessagePending(IntPtr callee, int elapsed, int type);
}

[ComVisible(true)]
sealed class DocumentCalls : ICallFilter, IDisposable {
    [DllImport("ole32")] static extern int CoRegisterMessageFilter(ICallFilter current, out ICallFilter previous);
    readonly ICallFilter previous;
    public DocumentCalls() { Marshal.ThrowExceptionForHR(CoRegisterMessageFilter(this,out previous)); }
    public int HandleInComingCall(int type, IntPtr caller, int elapsed, IntPtr info) { return 0; }
    public int RetryRejectedCall(IntPtr callee, int elapsed, int rejection) {
        return (rejection==1 || rejection==2) && elapsed < 5000 ? 150 : -1;
    }
    public int MessagePending(IntPtr callee, int elapsed, int type) { return 2; }
    public void Dispose() { ICallFilter ignored; CoRegisterMessageFilter(previous,out ignored); }
}

static partial class CheckFloating
{
    const string Prop = "Macdows.WindowStyler.";
    static readonly uint Diagnostics = RegisterWindowMessageW(Prop + "Diagnostics.v1");
    static readonly uint Test = RegisterWindowMessageW("Macdows.WindowChanger.Test.v3");
    static readonly IntPtr Zero = IntPtr.Zero;
    static Process ide, controller;
    static IntPtr owner, main;
    static EnvDTE.DTE automation;
    static EnvDTE.Window output;
    static string solution;
    static bool baseline, theme, mirror, tabs, traceTabs, document, documentInput, queuedTool, mainInput;
    static string controllerPath;
    static readonly Guid themeToken = Guid.NewGuid();
    static bool previousVisible, previousFloating, previousAutoHide, changed;
    static readonly Stopwatch elapsed = Stopwatch.StartNew();
    delegate bool Visitor(IntPtr w, IntPtr ctx);
    [DllImport("user32")] static extern bool EnumWindows(Visitor fn, IntPtr ctx);
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr w);
    [DllImport("user32")] static extern int GetWindowLongW(IntPtr w, int index);
    [DllImport("user32")] static extern int GetWindowTextLengthW(IntPtr w);
    [DllImport("user32")] static extern bool IsZoomed(IntPtr w);
    [DllImport("user32")] static extern bool IsIconic(IntPtr w);
    [DllImport("user32")] static extern bool ShowWindowAsync(IntPtr w, int command);
    [DllImport("user32")] static extern IntPtr GetWindow(IntPtr w, int relation);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr w, out int pid);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern IntPtr GetPropW(IntPtr w, string key);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern int GetClassNameW(IntPtr w, StringBuilder text, int max);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern uint RegisterWindowMessageW(string name);
    [DllImport("user32")] static extern IntPtr SendMessageTimeoutW(IntPtr w, uint message, IntPtr arg, IntPtr data,
        uint flags, uint timeout, out IntPtr value);
    [DllImport("user32")] static extern bool PostMessageW(IntPtr w, uint message, IntPtr arg, IntPtr data);
    [DllImport("kernel32")] static extern uint GetCurrentThreadId();
    [DllImport("user32")] static extern IntPtr GetThreadDesktop(uint thread);
    [DllImport("user32", CharSet=CharSet.Unicode)] static extern bool GetUserObjectInformationW(IntPtr h,
        int index, StringBuilder data, int size, out int required);
    [DllImport("ole32")] static extern int CreateBindCtx(int reserved, out IBindCtx context);
    static void Log(string message) {
        Console.WriteLine("{0,6} ms  {1}", elapsed.ElapsedMilliseconds, message);
    }
    static void Require(bool ok, string detail) {
        if (!ok) throw new InvalidOperationException(detail);
        Log("PASS " + detail);
    }
    static bool SameProcess(IntPtr w, Process p) {
        int pid;
        return w != Zero && !p.HasExited && GetWindowThreadProcessId(w, out pid) != 0 && pid == p.Id;
    }
    static List<IntPtr> OwnWindows(Process p) {
        var result = new List<IntPtr>();
        EnumWindows(delegate(IntPtr w, IntPtr context) {
            if (SameProcess(w, p)) result.Add(w);
            return true;
        }, Zero);
        return result;
    }
    static bool Wpf(IntPtr w) {
        var name = new StringBuilder(256);
        return GetClassNameW(w, name, name.Capacity) > 0 && name.ToString().StartsWith("HwndWrapper[");
    }
    static long Query(IntPtr w, int number, long data = 0) {
        IntPtr result;
        bool isController = w == owner;
        if (w == Zero || !SameProcess(w, isController ? controller : ide) ||
            SendMessageTimeoutW(w, isController ? Test : Diagnostics, (IntPtr)number, (IntPtr)data, 2, 2000, out result) == Zero)
            return -1;
        return result.ToInt64();
    }
    static bool Managed(IntPtr w) {
        if (!SameProcess(w,ide) || owner == Zero) return false;
        var host = GetPropW(w, Prop + "Owner.v1");
        return host != Zero && (host == owner || GetPropW(host,Prop+"Host.Parent.v2") == owner) &&
            GetPropW(w, Prop + "Adapter.v1").ToInt64() == 282 && Query(w,9) > 0 && Query(w,10) > 0 &&
            Query(w,12) == 0 && Query(w,15) == 0;
    }
    static void Report(IntPtr w) {
        Log(String.Format("WPF hwnd={0} owner={1} adapter={2} timing={3} dimensions={4}x{5} originalVisible={6} interactive={7}",
            w, GetWindow(w,4), GetPropW(w,Prop+"Adapter.v1"), GetPropW(w,Prop+"AttachTiming.v1"),
            Query(w,9),Query(w,10),Query(w,12),Query(w,15)));
    }
    static void Explain(IntPtr w, long start) {
        int pid;
        Log(String.Format("thread={0} style={1:X8} extended={2:X8} titleLength={3} lease={4} pending={5} request={6} startup={7}",
            GetWindowThreadProcessId(w, out pid),GetWindowLongW(w,-16),GetWindowLongW(w,-20),GetWindowTextLengthW(w),
            GetPropW(w,Prop+"Owner.v1"),GetPropW(w,Prop+"PendingShow.v1"),GetPropW(w,Prop+"Request.v1"),Query(owner,22)));
        long end = Query(owner,11);
        Log("attempts before=" + start + " after=" + end + " waitingTitle=" + Query(owner,21,w.ToInt64()));
        for (long i=Math.Max(start+1,end-31);i<=end;i++) {
            if (Query(owner,40,i)!=w.ToInt64()) continue;
            Log(String.Format("attempt={0} source={1} accepted={2} apply={3} style={4:X8} extended={5:X8}",
                i,Query(owner,42,i),Query(owner,47,i),Query(owner,50,i),Query(owner,48,i),Query(owner,52,i)));
        }
        var buttons = AutomationElement.FromHandle(w).FindAll(TreeScope.Descendants,
            new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.Button));
        foreach (AutomationElement button in buttons.Cast<AutomationElement>().Take(12)) {
            var item = button.Current;
            Log("button type="+item.ClassName+" id="+item.AutomationId+" enabled="+item.IsEnabled+" offscreen="+item.IsOffscreen);
        }
    }
    // All waits are bounded test steps on the new process. Runtime listeners remain event driven.
    static void Await(string what, int seconds, Func<bool> condition) {
        var start = Stopwatch.StartNew();
        Exception last = null;
        do {
            if (ide.HasExited) throw new Exception("IDE exited " + ide.ExitCode);
            try { if (condition()) { Log("PASS " + what); return; } }
            catch (COMException error) { last = error; }
            Thread.Sleep(160);
        } while (start.Elapsed.TotalSeconds < seconds);
        throw new TimeoutException(what, last);
    }
    static EnvDTE.DTE FindInstance() {
        IBindCtx ctx;
        Marshal.ThrowExceptionForHR(CreateBindCtx(0, out ctx));
        IRunningObjectTable table;
        ctx.GetRunningObjectTable(out table);
        IEnumMoniker iter;
        table.EnumRunning(out iter);
        try {
            var item = new IMoniker[1];
            while (iter.Next(1, item, Zero) == 0) {
                try {
                    string name;
                    item[0].GetDisplayName(ctx, null, out name);
                    if (name == null || !name.TrimStart('!').StartsWith("VisualStudio.DTE.", StringComparison.Ordinal) ||
                        !name.EndsWith(":" + ide.Id, StringComparison.Ordinal)) continue;
                    object value;
                    if (table.GetObject(item[0], out value) == 0) return value as EnvDTE.DTE;
                } catch (UnauthorizedAccessException) {} catch (COMException) {}
                finally { Marshal.ReleaseComObject(item[0]); }
            }
            return null;
        } finally {
            Marshal.ReleaseComObject(iter);
            Marshal.ReleaseComObject(table);
            Marshal.ReleaseComObject(ctx);
        }
    }
    static AutomationElement FindAction(IntPtr w, string name) {
        if (!SameProcess(w, ide)) return null;
        var root = AutomationElement.FromHandle(w);
        return root.FindFirst(TreeScope.Descendants, new AndCondition(
            new PropertyCondition(AutomationElement.NameProperty,name),
            new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.Button),
            new PropertyCondition(AutomationElement.IsOffscreenProperty,false)));
    }
    static AutomationElement Original(IntPtr w, string id) {
        if (!SameProcess(w,ide)) return null;
        var element = AutomationElement.FromHandle(w).FindFirst(TreeScope.Descendants, new AndCondition(
            new PropertyCondition(AutomationElement.AutomationIdProperty,id),
            new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.Button),
            new PropertyCondition(AutomationElement.IsOffscreenProperty,false)));
        return element != null && element.Current.ProcessId==ide.Id ? element : null;
    }
    static bool OriginalEnabled(IntPtr w, string id) {
        var element = Original(w,id);
        return element != null && element.Current.IsEnabled;
    }
    static void Menu(IntPtr tool, bool adapted) {
        var before = new HashSet<IntPtr>(OwnWindows(ide).Where(IsWindowVisible));
        Invoke(Original(tool,"DropDownMenuButton"));
        IntPtr popup=Zero;
        Await("original dropdown opens with menu items",4,delegate {
            foreach (var w in OwnWindows(ide).Where(w => !before.Contains(w) && IsWindowVisible(w))) {
                var root=AutomationElement.FromHandle(w);
                if (root==null || root.FindFirst(TreeScope.Descendants,
                    new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.MenuItem))==null) continue;
                popup=w;
                return true;
            }
            return false;
        });
        var items = AutomationElement.FromHandle(popup).FindAll(TreeScope.Descendants,
            new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.MenuItem));
        AutomationElement dock = null;
        foreach (AutomationElement item in items) {
            var fields = item.Current;
            if (fields.ProcessId!=ide.Id || !fields.IsEnabled || fields.IsOffscreen) continue;
            string label=fields.Name.Replace("&","").Replace("_","").Split('(', '\t')[0].Trim();
            if (label=="Dock" || label=="停靠") {
                dock=item;
                break;
            }
        }
        Require(dock!=null,"original menu exposes Dock");
        Invoke(dock);
        Await("original Dock command returned the tool to its main window",6,() =>
            !output.IsFloating && output.Visible && !IsWindowVisible(tool) && (!adapted || Managed(main)));
        output.Activate();
        bool visible = SameProcess(popup,ide) && IsWindowVisible(popup);
        Log("post-Dock popup HWND visible="+visible+" adapted="+adapted);
    }
    static void CheckLeading(IntPtr tool) {
        var hide = FindAction(tool,"Hide view");
        var zoom = FindAction(tool,"Maximize or restore window");
        var bounds = AutomationElement.FromHandle(tool).Current.BoundingRectangle;
        Require(hide != null && zoom != null && !bounds.IsEmpty, "both caption actions in live UI Automation tree");
        var red = hide.Current.BoundingRectangle;
        var green = zoom.Current.BoundingRectangle;
        Log("leading gap=" + (red.Left - bounds.Left) + " button width=" + red.Width);
        Require(red.Width > 0 && red.Left >= bounds.Left && red.Left - bounds.Left < red.Width &&
            red.Right <= green.Left && red.Top < green.Bottom && green.Top < red.Bottom, "physical left edge and order");
    }
    static IntPtr Reopen() {
        IntPtr result = Zero;
        Await("reopened tool managed", 6, delegate {
            result = OwnWindows(ide).FirstOrDefault(w => w != main && Wpf(w) && IsWindowVisible(w) &&
                GetWindow(w,4) == main && Managed(w));
            return output.IsFloating && result != Zero;
        });
        Report(result);
        CheckLeading(result);
        Require(FindAction(result,"Minimize window")==null && GetPropW(result,Prop+"AttachTiming.v1").ToInt64()==1 &&
            OriginalEnabled(result,"DropDownMenuButton"),"reopened tool prepared before show with menu enabled");
        return result;
    }
    static void Invoke(AutomationElement button) {
        Require(button != null && button.Current.IsEnabled && button.Current.ProcessId == ide.Id,
            "isolated IDE command enabled");
        ((InvokePattern)button.GetCurrentPattern(InvokePattern.Pattern)).Invoke();
    }
    static void StartWatch() {
        Await("PID-scoped controller", 10, delegate {
            owner = OwnWindows(controller).FirstOrDefault(w => GetPropW(w, "Macdows.WindowChanger.Primary.v3") != Zero);
            return owner != Zero && Query(owner,14) == ide.Id && Query(owner,6) == 1;
        });
        Require(Query(owner,22)==1, "first-show watch ready for test PID (error="+Query(owner,25)+")");
    }
    static T IdeService<T>(Type marker) where T:class {
        var provider = (Ole.IServiceProvider)automation;
        var sid = marker.GUID;
        var iid = typeof(T).GUID;
        IntPtr ptr;
        Marshal.ThrowExceptionForHR(provider.QueryService(ref sid,ref iid,out ptr));
        if (ptr == Zero) throw new Exception("Missing test IDE service " + marker.Name);
        try { return (T)Marshal.GetObjectForIUnknown(ptr); }
        finally { Marshal.Release(ptr); }
    }
    static int mirrorStyle, mirrorExtended;
    static void CheckRefresh(IntPtr tool, bool detached=false) {
        var message = RegisterWindowMessageW("WindowChanger.Test.Theme." + themeToken);
        Require(message!=0 && File.Exists("theme-frames.log") &&
            File.ReadAllLines("theme-frames.log").Contains("watch " + tool), "test observer on current tool");
        int style = GetWindowLongW(tool,-16), extended = GetWindowLongW(tool,-20);
        var lease = GetPropW(tool,Prop+"Owner.v1");
        Action<int,string> change = delegate(int code, string expected) {
            IntPtr reply;
            Require(SameProcess(tool,ide) && SendMessageTimeoutW(tool,message,(IntPtr)code,
                Zero,2,2500,out reply)!=Zero && reply==(IntPtr)1, "request queued on test UI thread");
            string frame = "frame " + tool + " " + expected + " ";
            Await("render after " + expected, 10, delegate {
                string[] lines;
                try { lines=File.ReadAllLines("theme-frames.log"); }
                catch(IOException) { return false; }
                if (lines.Any(l => l.StartsWith("FAIL"))) throw new Exception("Test driver reported a failure");
                return lines.Any(l => l.StartsWith(frame));
            });
            if (document)
                Require(IsWindowVisible(tool) && GetPropW(tool,Prop+"Owner.v1")==lease &&
                    GetWindow(tool,4)==Zero && automation.Documents.Count==2,
                    "same independent floating document across refresh");
            else Require(output.IsFloating && output.Visible && IsWindowVisible(tool) &&
                GetPropW(tool,Prop+"Owner.v1")==lease && GetWindow(tool,4)==main &&
                OriginalEnabled(tool,"DropDownMenuButton"), "same floating tool with menu across refresh");
            if (!detached) {
                Require(Managed(main) && Managed(tool), "both titles managed and originals suppressed");
                CheckLeading(tool);
            } else Require(lease==Zero && OriginalEnabled(tool,document ? "HideView" : "HideButton") &&
                OriginalEnabled(tool,"MaximizeRestoreButton"),"same title with restored buttons after detach");
            var current = GetWindowLongW(tool,-16);
            var currentEx = GetWindowLongW(tool,-20);
            Log(String.Format("style change {0} regular={1:X8} extended={2:X8}",expected,style^current,extended^currentEx));
            if (code==3) {
                mirrorStyle = style^current;
                mirrorExtended = extended^currentEx;
            } else if (code==5) {
                Require((style^current)==mirrorStyle && (extended^currentEx)==mirrorExtended,
                    "same style transition while attached and detached");
            } else Require(current==style && currentEx==extended,"floating window styles preserved");
            Require(File.ReadAllLines("theme-frames.log").Single(l=>l.StartsWith(frame)).EndsWith("ready=True"),
                detached ? "first render with original controls" : "leading actions, original suppression and menu on first render after refresh");
            if (!detached) Report(tool);
        };
        if (detached) {
            try { change(5,"detached-RightToLeft"); }
            finally { change(6,"detached-LeftToRight"); }
            return;
        }
        if (mirror) {
            bool mainMaximized = IsZoomed(main);
            try {
                change(3,"RightToLeft");
                Invoke(FindAction(tool,"Maximize or restore window"));
                Await("maximize mirrored floating tool only", 5, () => IsZoomed(tool) && IsZoomed(main)==mainMaximized && Managed(tool) && Managed(main));
                Invoke(FindAction(tool,"Maximize or restore window"));
                Await("restore mirrored tool", 5, () => !IsZoomed(tool) && Managed(tool));
            } finally { change(4,"LeftToRight"); }
            Log("PASS floating mirror round trip");
            return;
        }
        var service = IdeService<Themes.IVsColorThemeService>(typeof(Themes.SVsColorThemeService));
        var original = service.CurrentTheme;
        Guid before = original.ThemeId;
        var blue = new Guid("a4d6a176-b948-4b29-8c66-53c97a1ed7d0");
        var dark = new Guid("1ded0138-47ce-435e-84ef-9ec1f439b749");
        Guid next = before == blue ? dark : blue;
        var alternate = service.Themes.GetThemeFromId(next);
        Log("isolated theme=" + before + " alternate=" + next);
        Require((before==dark || before==blue) && original.IsUserVisible && alternate != null &&
            alternate.ThemeId == next && alternate.IsUserVisible, "theme pair available");
        Action<Guid> switchTheme = delegate(Guid expected) {
            change(expected==blue ? 1 : 2,expected.ToString());
            Require(service.CurrentTheme.ThemeId==expected, "IDE theme applied " + expected);
        };
        try { switchTheme(next); }
        finally {
            if (service.CurrentTheme.ThemeId!=before) switchTheme(before);
        }
        Require(service.CurrentTheme.ThemeId==before, "original theme restored");
        Log("PASS floating theme round trip");
    }
    static void TraceTitle(IntPtr tool) {
        if (!traceTabs || !SameProcess(tool,ide)) return;
        var message=RegisterWindowMessageW("WindowChanger.Test.Theme." + themeToken);
        IntPtr reply;
        SendMessageTimeoutW(tool,message,(IntPtr)7,Zero,2,2500,out reply);
    }
    static void CheckTabs(ref IntPtr tool) {
        var second = automation.Windows.Item(EnvDTE.Constants.vsWindowKindTaskList);
        bool visible = second.Visible, floating = second.IsFloating, autoHide = second.AutoHides;
        Log("initial second visible=" + visible + " floating=" + floating + " autoHide=" + autoHide);
        try {
            second.Visible = true;
            if (second.AutoHides) second.AutoHides = false;
            Require(output.Linkable && second.Linkable,"both tools support linked tabs");
            var frame = automation.Windows.CreateLinkedWindowFrame(output,second,EnvDTE.vsLinkedWindowType.vsLinkedWindowTypeTabbed);
            Require(frame!=null,"IDE created linked tools");
            frame.Visible = true;
            // The frame is a ViewSiteWindow. IsFloating belongs to the member tools.
            Log("linked members floating="+output.IsFloating+","+second.IsFloating);
            second.Activate();
            IntPtr grouped=Zero;
            Await("one floating tool group", 6, delegate {
                var list = OwnWindows(ide).Where(w=>w!=main && Wpf(w) && IsWindowVisible(w) &&
                    GetWindow(w,4)==main).ToArray();
                if (list.Length!=1) return false;
                grouped=list[0];
                return true;
            });
            tool=grouped;
            Report(grouped);
            TraceTitle(grouped);
            if (!Managed(grouped)) { Explain(grouped,Query(owner,11)-5); throw new Exception("No title on new group"); }
            var captions=new [] {output.Caption,second.Caption};
            Log("linked tool captions="+String.Join(",",captions));
            Func<AutomationElement[]> items = () => AutomationElement.FromHandle(grouped).FindAll(TreeScope.Descendants,
                new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.TabItem))
                .Cast<AutomationElement>().Where(t=>t.Current.ProcessId==ide.Id && !t.Current.IsOffscreen).ToArray();
            Log("visible tab items="+String.Join(",", items().Select(t=>t.Current.Name)));
            foreach (var selected in new [] {output,second}) {
                selected.Activate();
                Await("selected tab " + selected.Caption, 4, delegate {
                    var current=items();
                    return captions.All(c=>current.Count(t=>t.Current.Name==c)==1) &&
                        ((SelectionItemPattern)current.Single(t=>t.Current.Name==selected.Caption)
                            .GetCurrentPattern(SelectionItemPattern.Pattern)).Current.IsSelected;
                });
                CheckLeading(grouped);
                Require(Managed(grouped) && Managed(main) && OriginalEnabled(grouped,"DropDownMenuButton") &&
                    FindAction(grouped,"Minimize window")==null,"group command suppression and menu");
            }
            Invoke(FindAction(grouped,"Hide view"));
            Await("red hides selected tool only", 5, ()=>!second.Visible && output.Visible &&
                output.IsFloating && Managed(grouped) && Managed(main));
            CheckLeading(grouped);
            Require(OriginalEnabled(grouped,"DropDownMenuButton"),"remaining tool menu enabled");
            Log("PASS installed tab group selection and hide");
        } finally {
            if (second.IsFloating!=floating) second.IsFloating=floating;
            if (!floating && second.AutoHides!=autoHide) second.AutoHides=autoHide;
            if (second.Visible!=visible) second.Visible=visible;
        }
    }
    // Keep the original main window mounted while releasing only its tool.
    // All handles belong to the disposable lab PID and its scoped controller.
    static void CheckQueuedTool(IntPtr tool) {
        const string leaseKey = Prop + "OwnerLease.v1";
        var rootToken = GetPropW(main, leaseKey);
        var token = GetPropW(tool, leaseKey);
        var host = GetPropW(tool, Prop+"Owner.v1");
        uint queued = RegisterWindowMessageW(Prop+"QueuedDetach.v1");
        Require(queued!=0 && token!=Zero && rootToken!=Zero && token!=rootToken &&
            host!=Zero && host==GetPropW(main,Prop+"Owner.v1") && Managed(main) && Managed(tool),
            "main and floating tool have independent registrations");
        IntPtr result;
        // Pause automatic discovery in this lab only, so a mistaken release
        // cannot be hidden by an immediate re-attachment.
        Require(SameProcess(owner,controller) && Query(owner,14)==ide.Id && Query(owner,6)==1 &&
            SendMessageTimeoutW(owner,0x111,(IntPtr)108,Zero,2,3000,out result)!=Zero &&
            Query(owner,6)==0 && Managed(main) && Managed(tool), "paused lab discovery, both titles retained");
        Require(SendMessageTimeoutW(tool,queued,host,rootToken,2,2000,out result)!=Zero &&
            SendMessageTimeoutW(main,queued,host,token,2,2000,out result)!=Zero &&
            Managed(main) && Managed(tool) && GetPropW(main,leaseKey)==rootToken &&
            GetPropW(tool,leaseKey)==token, "cross-window restore requests ignored");
        Invoke(FindAction(tool,"Maximize or restore window"));
        Await("floating maximize retains both registrations",5,() => IsZoomed(tool) &&
            GetPropW(main,leaseKey)==rootToken && GetPropW(tool,leaseKey)==token && Managed(tool));
        Invoke(FindAction(tool,"Maximize or restore window"));
        Await("floating restore retains the current title",5,() => !IsZoomed(tool) &&
            GetPropW(tool,leaseKey)==token && Managed(tool));
        Require(Managed(main) && GetWindow(tool,4)==main && PostMessageW(tool,queued,host,token),
            "queued restore for the current owned tool only");
        Await("native tool commands restored with main title still mounted",5,() =>
            GetPropW(tool,leaseKey)==Zero && GetPropW(tool,Prop+"Owner.v1")==Zero &&
            IsWindowVisible(tool) && GetWindow(tool,4)==main && output.Visible && output.IsFloating &&
            OriginalEnabled(tool,"HideButton") && OriginalEnabled(tool,"MaximizeRestoreButton") &&
            OriginalEnabled(tool,"DropDownMenuButton") && FindAction(tool,"Hide view")==null &&
            GetPropW(main,leaseKey)==rootToken && Managed(main));
        ProxyButtons(tool,"released");
        Require(ProxyButtons(main,"attached")==0, "main proxy remains suppressed after tool release");
    }

    static void StartController() {
        controller = Process.Start(new ProcessStartInfo(controllerPath,"--background --verify-startup --scope-pid " + ide.Id +
            " --test-mode float-" + Guid.NewGuid().ToString("N")) { UseShellExecute=false, WindowStyle=ProcessWindowStyle.Hidden });
    }

    static void OpenText(string path) {
        // OpenFile can return before the shell has made the document active.
        var file = automation.ItemOperations.OpenFile(path, EnvDTE.Constants.vsViewKindPrimary);
        Log("sample opened synchronously="+(file!=null));
        if (file!=null) file.Activate();
        Await("sample editor is active",10,delegate {
            var doc = automation.ActiveDocument;
            return doc!=null && String.Equals(doc.FullName,path,StringComparison.OrdinalIgnoreCase);
        });
    }

    static IntPtr FloatText(string path) {
        OpenText(path);
        var before = new HashSet<IntPtr>(OwnWindows(ide).Where(IsWindowVisible));
        Await("temporary document selected with Float enabled", 8, () =>
            automation.ActiveDocument != null && String.Equals(automation.ActiveDocument.FullName,path,StringComparison.OrdinalIgnoreCase) &&
            automation.Commands.Item("Window.Float",0).IsAvailable);
        long start = documentInput ? 0 : Query(owner,11);
        automation.ExecuteCommand("Window.Float","");
        IntPtr result = Zero;
        Await("floating document window from the test process",8,delegate {
            var candidates = OwnWindows(ide).Where(w=>!before.Contains(w) && Wpf(w) &&
                IsWindowVisible(w) && GetWindowTextLengthW(w)>0).ToArray();
            if (candidates.Length==1) result = candidates[0];
            return result!=Zero && automation.ActiveDocument!=null && automation.ActiveDocument.FullName==path;
        });
        if (documentInput) return result;
        Report(result);
        try {
            Await("document title managed and originals suppressed",4,()=>Managed(result));
        } catch (TimeoutException) { Explain(result,start); throw; }
        Require(GetPropW(result,Prop+"AttachTiming.v1").ToInt64()==1,"document title prepared before show");
        var hide = FindAction(result,"Hide view");
        var minimize = FindAction(result,"Minimize window");
        var zoom = FindAction(result,"Maximize or restore window");
        Log("document actions hide="+(hide!=null)+" minimize="+(minimize!=null)+" zoom="+(zoom!=null));
        var outer = AutomationElement.FromHandle(result).Current.BoundingRectangle;
        Require(hide!=null && !outer.IsEmpty && hide.Current.IsEnabled,"document hide command available");
        var red = hide.Current.BoundingRectangle;
        Log("document leading gap="+(red.Left-outer.Left)+" width="+red.Width);
        Require(red.Width>0 && red.Left>=outer.Left && red.Left-outer.Left<red.Width,
            "document close at physical left");
        if (zoom!=null) {
            CheckLeading(result);
            if (minimize!=null)
                Require(red.Right<=minimize.Current.BoundingRectangle.Left &&
                    minimize.Current.BoundingRectangle.Right<=zoom.Current.BoundingRectangle.Left,
                    "minimize between close and zoom");
        }
        return result;
    }

    // Only this test uses UIA screen bounds to ask the test window about its
    // existing input zones. The adapter never receives any of these points.
    static int Hit(IntPtr w, System.Windows.Rect bounds) {
        RequireTestWindow(w);
        if (bounds.IsEmpty || bounds.Width<=0 || bounds.Height<=0)
            throw new InvalidOperationException("missing test action bounds");
        int x = (int)(bounds.Left+0.5*bounds.Width), y = (int)(bounds.Top+0.5*bounds.Height);
        IntPtr reply;
        if (SendMessageTimeoutW(w,0x0084,Zero,new IntPtr((y<<16)|(x&0xffff)),2,2000,out reply)==Zero)
            throw new Exception("test hit query failed");
        return reply.ToInt32();
    }
    static void RequireTestWindow(IntPtr w) {
        if (!SameProcess(w,ide) || (w==main)!=mainInput || !IsWindowVisible(w) || !Wpf(w))
            throw new InvalidOperationException("test window has gone away");
    }
    static System.Windows.Rect[] OldActions(IntPtr w) {
        RequireTestWindow(w);
        var buttons = AutomationElement.FromHandle(w).FindAll(TreeScope.Descendants, new AndCondition(
            new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.Button),
            new PropertyCondition(AutomationElement.IsOffscreenProperty,false)));
        var targets = new Dictionary<int,System.Windows.Rect>();
        foreach (AutomationElement b in buttons) {
            var item = b.Current;
            if (item.ProcessId!=ide.Id || item.BoundingRectangle.IsEmpty ||
                (mainInput && item.FrameworkId!="WPF")) continue;
            int hit = Hit(w,item.BoundingRectangle);
            if (hit!=20 && hit!=8 && hit!=9) continue;
            Log("original title action id="+item.AutomationId+" hit="+hit+" enabled="+item.IsEnabled);
            if (item.IsEnabled) targets.Add(hit,item.BoundingRectangle);
        }
        Require(targets.Count==3,"three distinct original title actions with native hits");
        return new[] { targets[20],targets[8],targets[9] };
    }
    static EnvDTE.Document TestDocument(string path) {
        var docs=automation.Documents;
        for(int i=1;i<=docs.Count;i++) {
            var doc=docs.Item(i);
            if (doc!=null && String.Equals(doc.FullName,path,StringComparison.OrdinalIgnoreCase)) return doc;
        }
        return null;
    }
    [DllImport("oleacc.dll")] static extern int AccessibleObjectFromWindow(IntPtr hwnd, uint id, ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)] out Accessibility.IAccessible title);
    static int ProxyButtons(IntPtr hwnd,string phase) {
        if (!SameProcess(hwnd,ide) || !Wpf(hwnd)) throw new InvalidOperationException("Test window missing");
        var root=AutomationElement.FromHandle(hwnd);
        int count=0;
        foreach (AutomationElement bar in root.FindAll(TreeScope.Children,
            new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.TitleBar))) {
            foreach (AutomationElement b in bar.FindAll(TreeScope.Descendants,
                new PropertyCondition(AutomationElement.ControlTypeProperty,ControlType.Button))) {
                object invoke;
                if (b.Current.FrameworkId=="Win32" && b.Current.IsEnabled &&
                    b.TryGetCurrentPattern(InvokePattern.Pattern,out invoke)) ++count;
            }
        }
        Guid iid=typeof(Accessibility.IAccessible).GUID;
        Accessibility.IAccessible title;
        int hr=AccessibleObjectFromWindow(hwnd,unchecked((uint)-2),ref iid,out title);
        int children=hr==0 && title!=null ? title.accChildCount : -1;
        Log(String.Format("system caption {0} main={1} style={2:X8} proxy actions={3} MSAA children={4}",
            phase,hwnd==main,GetWindowLongW(hwnd,-16),count,children));
        if (phase=="attached" && (children!=0 || (Convert.ToInt32(title.get_accState(0)) & 0x8001)!=0x8001))
            throw new InvalidOperationException("MSAA system controls still published");
        if (phase!="attached" && children!=5) throw new InvalidOperationException("Missing original MSAA controls");
        return count;
    }
    static bool SameEdges(System.Windows.Rect a, System.Windows.Rect b) {
        return Math.Abs(a.Left-b.Left)<=1 && Math.Abs(a.Top-b.Top)<=1 &&
            Math.Abs(a.Right-b.Right)<=1 && Math.Abs(a.Bottom-b.Bottom)<=1;
    }
    static void MainState(string phase) {
        var bounds=AutomationElement.FromHandle(main).Current.BoundingRectangle;
        Log(phase+" zoom="+IsZoomed(main)+" minimized="+IsIconic(main)+" bounds="+bounds+
            " style="+GetWindowLongW(main,-16).ToString("X8")+" managed="+Managed(main));
    }
    static void CheckMainLights(string[] names, System.Windows.Rect[] baseline, string phase) {
        var current=names.Select(n=>FindAction(main,n).Current.BoundingRectangle).ToArray();
        var hits=current.Select(b=>Hit(main,b)).ToArray();
        Log(phase+" red="+current[0]+" original="+baseline[0]+" hits="+String.Join(",",hits));
        Require(current.Zip(baseline,SameEdges).All(same=>same) && hits.SequenceEqual(new[]{20,8,9}),
            "main lights and hits retained after "+phase);
    }
    static void CheckMainInput() {
        Require(GetPropW(main,Prop+"Owner.v1")==Zero && !IsIconic(main), "untouched test main window");
        MainState("stock");
        int before=ProxyButtons(main,"before");
        bool zoomed=IsZoomed(main);
        var outer=AutomationElement.FromHandle(main).Current.BoundingRectangle;
        var alternate=System.Windows.Rect.Empty;
        // Restoring a maximized window can take a second layout pass. Record
        // the stock behavior of both commands without changing saved settings.
        for (int i=0;i<2;++i) {
            var button=Original(main,"Restore") ?? Original(main,"Maximize");
            Invoke(button);
            bool next=i==0 ? !zoomed : zoomed;
            Await("original main state toggle",8,()=>IsZoomed(main)==next);
            MainState("stock toggle "+i);
            if (i==0) alternate=AutomationElement.FromHandle(main).Current.BoundingRectangle;
        }
        var stockReturn=AutomationElement.FromHandle(main).Current.BoundingRectangle;
        Log("stock before="+outer+" return="+stockReturn);
        var original=OldActions(main);
        int style=GetWindowLongW(main,-16);
        outer=AutomationElement.FromHandle(main).Current.BoundingRectangle;
        StartController();
        StartWatch();
        Await("main title adapted",8,()=>Managed(main));
        Report(main);
        var lease=GetPropW(main,Prop+"OwnerLease.v1");
        Require(lease!=Zero && ProxyButtons(main,"attached")==0, "old main title actions suppressed");
        var names=new[]{"Close window","Minimize window","Maximize or restore window"};
        var lights=names.Select(n=>FindAction(main,n)).ToArray();
        Require(lights.All(b=>b!=null && b.Current.IsEnabled && b.Current.ProcessId==ide.Id),
            "all three main actions enabled");
        var bounds=lights.Select(b=>b.Current.BoundingRectangle).ToArray();
        var hits=bounds.Select(b=>Hit(main,b)).ToArray();
        var previous=original.Select(b=>Hit(main,b)).ToArray();
        double gap=bounds[0].Left-outer.Left;
        Log("main gap="+gap+" red width="+bounds[0].Width+" hits="+String.Join(",",hits)+
            " old="+String.Join(",",previous));
        Require(outer==AutomationElement.FromHandle(main).Current.BoundingRectangle &&
            gap>=0 && gap<bounds[0].Width && bounds[0].Right<=bounds[1].Left && bounds[1].Right<=bounds[2].Left &&
            hits.SequenceEqual(new[]{20,8,9}) && previous.All(h=>h!=20 && h!=8 && h!=9),
            "leading main actions with native hits and old targets retired");
        Invoke(lights[2]);
        Await("green toggles main state",6,()=>IsZoomed(main)!=zoomed && Managed(main));
        MainState("first green");
        Require(AutomationElement.FromHandle(main).Current.BoundingRectangle==alternate,"opposite state matches stock");
        Require(ProxyButtons(main,"attached")==0,"no system action after zoom");
        Invoke(FindAction(main,names[2]));
        try {
            Await("green returns to the original state",8,()=>IsZoomed(main)==zoomed && Managed(main));
        } finally { MainState("second green"); }
        var after=AutomationElement.FromHandle(main).Current.BoundingRectangle;
        Require(SameEdges(outer,after),"main frame geometry after green round trip");
        CheckMainLights(names,bounds,"green");
        Invoke(FindAction(main,names[1]));
        Await("yellow minimizes main window",6,()=>IsIconic(main));
        RequireTestWindow(main);
        ShowWindowAsync(main,9);
        Await("system restore with original lease",6,()=>!IsIconic(main) && IsZoomed(main)==zoomed && Managed(main) &&
            GetPropW(main,Prop+"OwnerLease.v1")==lease);
        MainState("after yellow restore");
        CheckMainLights(names,bounds,"yellow");
        Require(ProxyButtons(main,"attached")==0 && automation.Solution.FullName==solution,
            "main solution and suppression retained");
        long attempts=Query(owner,11);
        controller.Refresh();
        var cpu=controller.TotalProcessorTime;
        var elapsed=Stopwatch.StartNew();
        Thread.Sleep(1800);
        controller.Refresh();
        Log("quiet interval ms="+elapsed.ElapsedMilliseconds+" controller CPU ms="+
            (controller.TotalProcessorTime-cpu).TotalMilliseconds+" discovery attempts="+(Query(owner,11)-attempts));
        Shutdown();
        Await("main lease removed",5,()=>GetPropW(main,Prop+"Owner.v1")==Zero && FindAction(main,names[2])==null);
        var restored=OldActions(main);
        MainState("after detach");
        for (int i=0;i<3;++i) Log("original "+names[i]+" before="+original[i]+" after="+restored[i]);
        Require(ProxyButtons(main,"restored")==before && GetWindowLongW(main,-16)==style,
            "original main frame and system commands restored");
        Require(SameEdges(outer, AutomationElement.FromHandle(main).Current.BoundingRectangle),
            "original main bounds after minimize, restore and detach");
        Require(original.Zip(restored,SameEdges).All(same=>same),"original button bounds after detach");
        Require(automation.Solution.FullName==solution,"installed main title and restored commands");
    }

    static void CheckDocumentInput(IntPtr w, string path, string docked) {
        Require(GetPropW(w,Prop+"Owner.v1")==Zero && !IsIconic(w) && !IsIconic(main),
            "unmanaged reference in the same floating document");
        var normal=AutomationElement.FromHandle(w).Current.BoundingRectangle;
        Invoke(Original(w,"MaximizeRestoreButton"));
        Await("original document maximized",6,()=>IsZoomed(w));
        var zoomFrame=AutomationElement.FromHandle(w).Current.BoundingRectangle;
        var zoomAction=Original(w,"MaximizeRestoreButton").Current.BoundingRectangle;
        Log("original document zoom bounds="+zoomFrame+" action="+zoomAction);
        Invoke(Original(w,"MaximizeRestoreButton"));
        Await("original document restored",6,()=>!IsZoomed(w) &&
            SameEdges(normal,AutomationElement.FromHandle(w).Current.BoundingRectangle));
        var original=OldActions(w);
        int mainBefore=ProxyButtons(main,"before"), docBefore=ProxyButtons(w,"before");
        int mainStyle=GetWindowLongW(main,-16), docStyle=GetWindowLongW(w,-16);
        var outer=AutomationElement.FromHandle(w).Current.BoundingRectangle;
        bool mainZoom=IsZoomed(main);
        var start=Stopwatch.StartNew();
        StartController();
        StartWatch();
        Await("existing document and main window adapted",8,()=>Managed(w) && Managed(main));
        int mainDuring=ProxyButtons(main,"attached"), docDuring=ProxyButtons(w,"attached");
        Require((mainStyle ^ GetWindowLongW(main,-16))==0x00400000 && (docStyle ^ GetWindowLongW(w,-16))==0x00400000,
            "only system caption flag retired on owner and document");
        Report(w);
        var red=FindAction(w,"Hide view");
        var yellow=FindAction(w,"Minimize window");
        var green=FindAction(w,"Maximize or restore window");
        Require(red!=null && yellow!=null && green!=null && outer==AutomationElement.FromHandle(w).Current.BoundingRectangle,
            "same frame bounds before and after attachment");
        var current=new[]{ red, yellow, green }.Select(a=>a.Current.BoundingRectangle).ToArray();
        var newHits=current.Select(bounds=>Hit(w,bounds)).ToArray();
        var oldHits=original.Select(bounds=>Hit(w,bounds)).ToArray();
        Log("document hit test: lights="+String.Join(",",newHits)+" old areas="+String.Join(",",oldHits));
        Require(newHits.SequenceEqual(new[]{20,8,9}) && oldHits.All(value=>value==2),
            "native commands moved to the lights; previous areas now drag the title");
        var lease=GetPropW(w,Prop+"Owner.v1");
        Invoke(green);
        Await("only floating document maximized",6,()=>IsZoomed(w) && IsZoomed(main)==mainZoom && Managed(w));
        var mounted=AutomationElement.FromHandle(w).Current.BoundingRectangle;
        var maximized=new[]{"Hide view","Minimize window","Maximize or restore window"}
            .Select(name=>FindAction(w,name).Current.BoundingRectangle).ToArray();
        Log("managed document zoom bounds="+mounted+" red="+maximized[0]+" green="+maximized[2]);
        Require(SameEdges(zoomFrame,mounted) && Math.Abs(zoomAction.Top-maximized[2].Top)<=1 &&
            maximized[0].Left>=mounted.Left && maximized[0].Left-mounted.Left<maximized[0].Width &&
            maximized.Select(r=>Hit(w,r)).SequenceEqual(new[]{20,8,9}),
            "zoomed document matches original bounds, leading lights retain native hits");
        Require(ProxyButtons(w,"attached")==0,"maximized document retains suppression");
        Invoke(FindAction(w,"Maximize or restore window"));
        Await("original document size and commands after restore",6,()=>!IsZoomed(w) && Managed(w) &&
            outer==AutomationElement.FromHandle(w).Current.BoundingRectangle);
        Invoke(FindAction(w,"Minimize window"));
        Await("yellow minimizes only the floating editor",6,()=>IsIconic(w) && !IsIconic(main) &&
            IsZoomed(main)==mainZoom && automation.Documents.Count==2);
        RequireTestWindow(w);
        ShowWindowAsync(w,9);
        Await("system restore preserves the same document and controller lease",6,()=>!IsIconic(w) && Managed(w) &&
            GetPropW(w,Prop+"Owner.v1")==lease && TestDocument(path)!=null);
        Require(ProxyButtons(w,"attached")==0,"restored document retains suppression");
        long attempts=Query(owner,11);
        controller.Refresh();
        TimeSpan cpu=controller.TotalProcessorTime;
        start.Restart();
        Thread.Sleep(1800);
        controller.Refresh();
        Log("quiet interval ms="+start.ElapsedMilliseconds+" controller CPU ms="+
            (controller.TotalProcessorTime-cpu).TotalMilliseconds+" discovery attempts="+(Query(owner,11)-attempts));
        Shutdown();
        Await("restore original actions without closing documents",5,()=>GetPropW(w,Prop+"Owner.v1")==Zero &&
            FindAction(w,"Hide view")==null && automation.Documents.Count==2);
        var restored=OldActions(w);
        int mainAfter=ProxyButtons(main,"restored"), docAfter=ProxyButtons(w,"restored");
        Require(mainStyle==GetWindowLongW(main,-16) && docStyle==GetWindowLongW(w,-16),
            "original main and document styles restored");
        Require(mainBefore==mainAfter && docBefore==docAfter && mainDuring==0 && docDuring==0,
            "system caption proxy actions follow ownership");
        Require(restored.SequenceEqual(original) && current.All(bounds=>!new[]{20,8,9}.Contains(Hit(w,bounds))),
            "original actions and bounds restored, lights no longer hit");
        TestDocument(path).Close(EnvDTE.vsSaveChanges.vsSaveChangesNo);
        TestDocument(docked).Close(EnvDTE.vsSaveChanges.vsSaveChangesNo);
        Log("PASS installed document native hits and minimize");
    }

    static void CheckDocument() {
        string docked = Path.GetFullPath("MainSample.txt"), path = Path.GetFullPath("FloatingSample.txt");
        File.WriteAllText(docked,"Keep this document docked");
        File.WriteAllText(path,"Select this document");
        OpenText(docked);
        Require(automation.Documents.Count==1 && automation.ActiveDocument.FullName==docked,
            "isolated main editor with only the reference document");
        var mainLease = GetPropW(main,Prop+"Owner.v1");
        var wasZoomed = IsZoomed(main);
        IntPtr floating=FloatText(path);
        if (documentInput) { CheckDocumentInput(floating,path,docked); return; }
        var selected=(EnvDTE.TextSelection)automation.ActiveDocument.Selection;
        selected.SelectAll();
        Require(selected.Text.Trim()=="Select this document","floating editor selection");
        if (mirror) {
            CheckRefresh(floating);
            Require(selected.Text.Trim()=="Select this document","document selection through active direction changes");
            Shutdown();
            CheckRefresh(floating,true);
            Require(selected.Text.Trim()=="Select this document","document selection after rollback and direction changes");
            TestDocument(path).Close(EnvDTE.vsSaveChanges.vsSaveChangesNo);
            TestDocument(docked).Close(EnvDTE.vsSaveChanges.vsSaveChangesNo);
            Log("PASS installed document mirror and original controls");
            return;
        }
        if (FindAction(floating,"Maximize or restore window")!=null) {
            Invoke(FindAction(floating,"Maximize or restore window"));
            Await("maximize document, main unaffected",5,()=>IsZoomed(floating) && IsZoomed(main)==wasZoomed &&
                Managed(main) && Managed(floating));
            Invoke(FindAction(floating,"Maximize or restore window"));
            Await("restore document and preserve selection",5,()=>!IsZoomed(floating) &&
                Managed(floating) && selected.Text.Trim()=="Select this document");
        }
        Invoke(FindAction(floating,"Hide view"));
        Await("close only the floating document",7,()=>!IsWindowVisible(floating) && automation.Documents.Count==1 &&
            automation.Documents.Item(1).FullName==docked && Managed(main) && GetPropW(main,Prop+"Owner.v1")==mainLease);
        floating=FloatText(path);
        Shutdown();
        Require(GetPropW(main,Prop+"Owner.v1")==Zero && GetPropW(floating,Prop+"Owner.v1")==Zero &&
            FindAction(floating,"Hide view")==null && IsWindowVisible(floating) && automation.Documents.Count==2,
            "document and main window remain open after detach");
        Require(automation.ActiveDocument.FullName==path,"reopened file remains active");
        automation.ActiveDocument.Close(EnvDTE.vsSaveChanges.vsSaveChangesNo);
        Await("original document lifetime after detach",6,()=>!IsWindowVisible(floating) &&
            automation.Documents.Count==1 && automation.Documents.Item(1).FullName==docked);
        automation.Documents.Item(1).Close(EnvDTE.vsSaveChanges.vsSaveChangesNo);
        Log("PASS installed document title and detach");
    }

    static void Exercise() {
        if (!baseline && !documentInput && !mainInput) StartWatch();
        Await("new IDE automation registered for test PID", 50, delegate {
            if (automation == null) automation = FindInstance();
            if (automation == null) return false;
            var w = (IntPtr)automation.MainWindow.HWnd;
            if (!SameProcess(w,ide) || !IsWindowVisible(w) || !Wpf(w)) return false;
            if (!String.Equals(automation.Solution.FullName, solution, StringComparison.OrdinalIgnoreCase)) return false;
            main = w;
            return true;
        });
        Report(main);
        if (resourceEditor) { CheckResourceEditor(); return; }
        if (mainInput) { CheckMainInput(); return; }
        if (!baseline && !documentInput) Await("real main title managed", 8, () => Managed(main));
        if (document) { CheckDocument(); return; }
        Await("output tool available", 10, delegate {
            output = automation.Windows.Item(EnvDTE.Constants.vsWindowKindOutput);
            return output != null;
        });
        previousVisible = output.Visible;
        previousFloating = output.IsFloating;
        previousAutoHide = output.AutoHides;
        Log("initial output visible=" + previousVisible + " floating=" + previousFloating + " autoHide=" + previousAutoHide);
        changed = true;
        output.Visible = true;
        if (output.AutoHides) output.AutoHides = false;
        if (output.IsFloating) output.IsFloating = false;
        Await("output docked", 5, () => !output.IsFloating && output.Visible);
        var before = new HashSet<IntPtr>(OwnWindows(ide).Where(IsWindowVisible));
        var start = baseline ? 0 : Query(owner,11);
        output.IsFloating = true;
        output.Activate();
        IntPtr tool = Zero;
        Await("real owned WPF tool window shown", 8, delegate {
            if (!output.IsFloating) return false;
            var windows = OwnWindows(ide).Where(w => !before.Contains(w) && Wpf(w) && IsWindowVisible(w) &&
                GetWindow(w,4) == main).ToArray();
            if (windows.Length != 1) return false;
            tool = windows[0];
            return true;
        });
        Report(tool);
        if (baseline) {
            Require(GetPropW(tool,Prop+"Owner.v1")==Zero && GetPropW(main,Prop+"Owner.v1")==Zero &&
                OriginalEnabled(tool,"MaximizeRestoreButton") && OriginalEnabled(tool,"HideButton"),
                "unmodified main window and tool");
            Menu(tool,false);
            Log("PASS original menu baseline");
            return;
        }
        try { Await("floating title managed with original controls suppressed", 3, () => Managed(tool)); }
        catch (TimeoutException) { TraceTitle(tool); Explain(tool,start); throw; }
        Require(GetPropW(tool,Prop+"AttachTiming.v1").ToInt64()==1, "tool attached before show");
        Require(OriginalEnabled(tool,"DropDownMenuButton"), "original menu button remains available");
        Require(ProxyButtons(tool,"attached")==0 && ProxyButtons(main,"attached")==0,
            "no system proxy actions on tool or owner");
        CheckLeading(tool);
        if (queuedTool) CheckQueuedTool(tool);
        else if (tabs) { TraceTitle(tool); CheckTabs(ref tool); }
        else if (theme || mirror) CheckRefresh(tool);
        else {
            Invoke(FindAction(tool,"Maximize or restore window"));
            Await("maximize floating window only", 5, () => IsZoomed(tool) && Managed(tool) && Managed(main));
            Invoke(FindAction(tool,"Maximize or restore window"));
            Await("restore floating window", 5, () => !IsZoomed(tool) && Managed(tool));
            Require(ProxyButtons(tool,"attached")==0,"tool retains suppression after maximize and restore");
            Invoke(FindAction(tool,"Hide view"));
            Await("hide original tool without closing the IDE", 6, () => !output.Visible && Managed(main));
            output.Visible = true;
            output.Activate();
            tool = Reopen();
            Menu(tool,true);
            output.IsFloating = true;
            output.Activate();
            tool = Reopen();
        }
        Shutdown();
        Require(GetPropW(main,Prop+"Owner.v1")==Zero && GetPropW(tool,Prop+"Owner.v1")==Zero &&
            FindAction(tool, "Hide view")==null && output.Visible, "detach keeps the visible tool and removes lights");
        Require(OriginalEnabled(tool,"MaximizeRestoreButton") && OriginalEnabled(tool,"HideButton") &&
            OriginalEnabled(tool,"DropDownMenuButton"),"original controls enabled after detach");
        if (mirror) CheckRefresh(tool,true);
        output.IsFloating = false;
        Await("redock original tool after detach",5, () => output.Visible && !output.IsFloating);
    }
    static void Shutdown() {
        if (controller == null || controller.HasExited) return;
        if (owner != Zero && SameProcess(owner,controller)) Query(owner,9);
        Require(controller.WaitForExit(6000), "controller graceful exit");
    }
    [STAThread] static int Main(string[] args) {
        Console.OutputEncoding = new UTF8Encoding(false);
        var desktop = new StringBuilder(255); int length;
        theme = args.Length == 3 && args[2]=="--theme" && args[1]!="--original-menu";
        mirror = args.Length == 3 && args[2]=="--mirror" && args[1]!="--original-menu";
        traceTabs = args.Length == 3 && args[2]=="--trace-tabs" && args[1]!="--original-menu";
        tabs = traceTabs || (args.Length == 3 && args[2]=="--tabs" && args[1]!="--original-menu");
        documentInput = args.Length == 3 && args[2]=="--document-input" && args[1]!="--original-menu";
        ribbonHandoff = args.Length == 3 && args[2]=="--ribbon-handoff" && args[1]!="--original-menu";
        ribbonObjects = ribbonHandoff || (args.Length == 3 && (args[2]=="--ribbon-objects" || args[2]=="--ribbon-below-objects") && args[1]!="--original-menu");
        ribbonBelow = args.Length == 3 && (args[2]=="--ribbon-below" || args[2]=="--ribbon-below-objects") && args[1]!="--original-menu";
        ribbonMirror = args.Length == 3 && args[2]=="--ribbon-mirror" && args[1]!="--original-menu";
        ribbonPermissions = args.Length == 3 && args[2]=="--ribbon-permissions" && args[1]!="--original-menu";
        ribbonCollapse = args.Length == 3 && args[2]=="--ribbon-collapse" && args[1]!="--original-menu";
        ribbonAuto = ribbonCollapse || ribbonPermissions || ribbonMirror || (ribbonBelow && !ribbonObjects) || (args.Length == 3 && args[2]=="--ribbon-auto" && args[1]!="--original-menu");
        ribbonPreview = ribbonAuto || ribbonObjects || (args.Length == 3 && args[2]=="--ribbon-preview" && args[1]!="--original-menu");
        resourceEditor = ribbonPreview || (args.Length == 3 && args[2]=="--resource-editor" && args[1]!="--original-menu");
        document = resourceEditor || documentInput || (args.Length == 3 && (args[2]=="--document" || args[2]=="--document-mirror") &&
            args[1]!="--original-menu");
        if (document && args[2]=="--document-mirror") mirror=true;
        mainInput = args.Length == 3 && args[2]=="--main-input" && args[1]!="--original-menu";
        queuedTool = args.Length == 3 && args[2]=="--queued-tool" && args[1]!="--original-menu";
        if ((!theme && !mirror && !tabs && !document && !mainInput && !queuedTool && args.Length != 2) || !GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()),2,
            desktop,510,out length) || !desktop.ToString().StartsWith("WindowChanger-StartupTest-Capture-")) return 2;
        baseline = args[1]=="--original-menu";
        solution = Path.GetFullPath("Empty.sln");
        int code = 0;
        var retry = document ? new DocumentCalls() : null;
        try {
            if (File.Exists(solution)) throw new Exception("Fresh test directory required");
            File.WriteAllText(solution,"Microsoft Visual Studio Solution File, Format Version 12.00\r\n# Visual Studio Version 17\r\nGlobal\r\nEndGlobal\r\n");
            // The test installation does not register the text editor in SafeMode.
            // Use the same dedicated, empty profile and solution for documents.
            var start = new ProcessStartInfo(args[0],"/RootSuffix WindowChangerLayoutLab " +
                (document ? "" : "/SafeMode ") + "/NoSplash /Log \"" +
                Path.GetFullPath("ActivityLog.xml") + "\" \"" + solution + "\"") { UseShellExecute=false };
            start.EnvironmentVariables["MACDOWS_VS_TITLE_RESEARCH_LOG"] = Path.GetFullPath("adapter.log");
            if (ribbonObjects) start.EnvironmentVariables["WINDOWCHANGER_LAB_RIBBON"]=ribbonHandoff ? "2" : "1";
            if (theme || mirror || traceTabs || ribbonObjects) start.EnvironmentVariables["WINDOWCHANGER_LAB_THEME"] = themeToken.ToString();
            if (document && mirror) start.EnvironmentVariables["WINDOWCHANGER_LAB_DOCUMENT"]="1";
            if (traceTabs) start.EnvironmentVariables["WINDOWCHANGER_LAB_TABS"]="1";
            ide = Process.Start(start);
            Log("test IDE pid=" + ide.Id);
            controllerPath = args[1];
            if (!baseline && !documentInput && !mainInput) StartController();
            Exercise();
        } catch (Exception e) {
            Log("FAIL " + e);
            code = 1;
            if (ide != null && !ide.HasExited)
                foreach (var w in OwnWindows(ide).Where(w => Wpf(w) && IsWindowVisible(w))) Report(w);
        } finally {
            try { Shutdown(); } catch (Exception e) { Log("cleanup " + e.Message); code = 1; }
            if (changed) try {
                output.Visible = true;
                output.IsFloating = previousFloating;
                if (!previousFloating) output.AutoHides = previousAutoHide;
                output.Visible = previousVisible;
            } catch (Exception e) { Log("restore settings " + e.Message); code = 1; }
            if (ide != null && !ide.HasExited) {
                try {
                    if (main != Zero && SameProcess(main,ide)) automation.Quit();
                    else ide.CloseMainWindow();
                    if (!ide.WaitForExit(document ? 25000 : 12000)) { Log("IDE shutdown timed out"); code = 1; }
                    else Log("test IDE closed");
                } catch (Exception e) { Log("IDE cleanup " + e.Message); code = 1; }
            }
            if (retry!=null) retry.Dispose();
        }
        return code;
    }
}
