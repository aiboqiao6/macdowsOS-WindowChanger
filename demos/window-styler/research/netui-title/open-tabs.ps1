# Exercise only the requested original action on a disposable dialog.
param([long]$Dialog, [int]$ProcessId, [ValidateSet('Effects','Colors')][string]$Fill, [switch]$Special, [switch]$ContentsOptions, [switch]$NewName, [switch]$ScreenTip, [switch]$FormatPages, [switch]$ColorPages, [switch]$WorkbookReplace, [ValidateRange(-1,5)][int]$Page = -1)
$ErrorActionPreference = 'Stop'
Add-Type -ReferencedAssemblies Accessibility -TypeDefinition @"
using System;
using System.Runtime.InteropServices;
using System.Text.RegularExpressions;
using Accessibility;
public static class ParagraphActions {
    [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr hwnd, out int pid);
    [DllImport("oleacc.dll")] static extern int AccessibleObjectFromWindow(IntPtr hwnd, uint obj, ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)] out IAccessible acc);
    [DllImport("oleacc.dll")] static extern int AccessibleChildren(IAccessible parent, int start, int count,
        [Out, MarshalAs(UnmanagedType.LPArray,SizeParamIndex=2)] object[] children, out int obtained);
    static IAccessible match;
    static int index;
    static string action;
    static bool privateList;
    static int requestedPage, pages, expectedPages;
    static int selectedPage = -1;
    static void Walk(IAccessible node, int id, int depth) {
        if(depth>7 || (requestedPage >= 0 && pages == expectedPages)) return;
        int role = Convert.ToInt32(node.get_accRole(id));
        if(requestedPage >= 0 && role == 37) {
            if (expectedPages != 3 && (Convert.ToInt32(node.get_accState(id)) & 2)!=0) selectedPage = pages;
            if(pages++ == requestedPage) {
                match=node;
                index=id;
            }
            return;
        }
        if(requestedPage < 0 && role==43) {
            var name = node.get_accName(id) ?? "";
            int state = Convert.ToInt32(node.get_accState(id));
            if (!privateList) Console.WriteLine("Button {0} {1:X}", name, state);
            if(Regex.IsMatch(name, action + @"(\(&?[A-Z]\))?[. …]*$") && (state & 0x18001)==0) {
                if(match!=null) throw new InvalidOperationException("Duplicate action");
                match=node;
                index=id;
            }
        }
        if(id!=0 || role==43) return;
        int count=Math.Min(128,node.accChildCount), n;
        var children=new object[count];
        if(count > 0 && AccessibleChildren(node,0,count,children,out n)>=0)
            for(int i=0;i<n;i++) {
                var child = children[i] as IAccessible;
                if(child!=null) Walk(child,0,depth+1);
                else if(children[i] is int && (int)children[i]>0) Walk(node,(int)children[i],depth+1);
            }
    }
    public static void Open(IntPtr hwnd, int expected, bool special, bool options, bool newName, bool screenTip, int page, bool format, bool replace, string fill) {
        expectedPages = format ? 6 : replace ? 2 : 3;
        requestedPage = page;
        privateList = screenTip;
        action = special ? @"^(\u5b9a\u4f4d\u6761\u4ef6|Special)" : screenTip ? @"^(屏幕提示|ScreenTip)" : newName ? @"^(新建|New)" : options ? @"^(选项|Options)" : @"^(制表位|Tabs)";
        if(fill=="Effects") action=@"^(填充效果|Fill Effects)";
        if(fill=="Colors") action=@"^(其他颜色|其它颜色|More Colors)";
        int pid;
        if(GetWindowThreadProcessId(hwnd,out pid)==0 || pid!=expected) throw new InvalidOperationException();
        Guid iid=typeof(IAccessible).GUID;
        IAccessible root;
        Marshal.ThrowExceptionForHR(AccessibleObjectFromWindow(hwnd,0xfffffffc,ref iid,out root));
        Walk(root,0,0);
        if(format || replace) {
            Console.WriteLine("tabs={0} before={1} target={2}",pages,selectedPage,page);
            if(selectedPage == page || selectedPage < 0) throw new InvalidOperationException("No page transition");
        }
        if((page >= 0 && pages != expectedPages) || match==null || GetWindowThreadProcessId(hwnd,out pid)==0 || pid!=expected)
            throw new InvalidOperationException("Missing action");
        match.accDoDefaultAction(index);
        if(format || replace) {
            System.Threading.Thread.Sleep(140);
            pages = 0;
            selectedPage = -1;
            Walk(root,0,0);
            Console.WriteLine("after={0}",selectedPage);
            if(selectedPage != page) throw new InvalidOperationException("Page not selected");
        }
    }
}
"@
[Console]::OutputEncoding = [System.Text.Encoding]::UTF8
[ParagraphActions]::Open([IntPtr]$Dialog,$ProcessId,$Special.IsPresent,$ContentsOptions.IsPresent,$NewName.IsPresent,$ScreenTip.IsPresent,$Page,$FormatPages.IsPresent,($WorkbookReplace -or $ColorPages),$Fill)
