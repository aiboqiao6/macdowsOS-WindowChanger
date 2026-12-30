# One-shot MSAA probe. Never log application text or invoke a control.
param([Parameter(Mandatory)][long[]]$Windows, [long[]]$Clients=@())
$ErrorActionPreference='Stop'
Add-Type -CompilerOptions "/nowarn:1701" -ReferencedAssemblies Accessibility -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
using Accessibility;
public sealed class CaptionRoles {
    [DllImport("oleacc.dll")] static extern int AccessibleObjectFromWindow(IntPtr h, uint obj, ref Guid iid,
        [MarshalAs(UnmanagedType.Interface)] out IAccessible acc);
    [DllImport("oleacc.dll")] static extern int AccessibleChildren(IAccessible parent, int start, int count,
        [Out, MarshalAs(UnmanagedType.LPArray, SizeParamIndex=2)] object[] children, out int obtained);
    [DllImport("user32.dll")] static extern int GetWindowThreadProcessId(IntPtr h, out int pid);
    public int HResult, RootRole, RootState, ChildCount=-1, Visited, Unreadable, ButtonCount;
    public int Close, Minimize, Maximize, Restore, EnabledNamedCommands, InvokableNamedCommands;
    public bool Limited;
    public long Hwnd;
    public int ProcessId;
    public string Source;
    private void Walk(IAccessible node, int child, int depth) {
        if(depth>12 || Visited>=192) { Limited=true; return; }
        ++Visited;
        try {
            object raw = node.get_accRole(child);
            int role = raw is int ? (int)raw : -1;
            if(depth==0) {
                RootRole=role;
                RootState=Convert.ToInt32(node.get_accState(child));
                ChildCount=node.accChildCount;
            }
            if(role==43) {
                ++ButtonCount;
                switch((node.get_accName(child) ?? "").Trim().ToLowerInvariant()) {
                    case "关闭": case "close": ++Close; break;
                    case "最小化": case "minimize": ++Minimize; break;
                    case "最大化": case "最大化或还原": case "maximize": case "maximize or restore": ++Maximize; break;
                    case "还原": case "restore": ++Restore; break;
                    default: return;
                }
                if((Convert.ToInt32(node.get_accState(child)) & 1)==0) ++EnabledNamedCommands;
                if(!String.IsNullOrEmpty(node.get_accDefaultAction(child))) ++InvokableNamedCommands;
                return;
            }
            // Skip document bodies, edits, menus, tables, tabs, trees and lists.
            if(child!=0 || role==15 || role==42 || role==2 || role==11 || role==24 ||
               role==37 || role==35 || role==33 || role==60) return;
            int total=depth==0 ? ChildCount : node.accChildCount;
            int count=Math.Min(64,total);
            if(total>count) Limited=true;
            if(count<=0) return;
            int got;
            object[] children=new object[count];
            if(AccessibleChildren(node,0,count,children,out got)<0) {++Unreadable;return;}
            for(int i=0;i<got;i++) {
                if(Visited>=192) { Limited=true;break; }
                var sub=children[i] as IAccessible;
                if(sub!=null) Walk(sub,0,depth+1);
                else if(children[i] is int && (int)children[i]>0) Walk(node,(int)children[i],depth+1);
            }
        } catch(COMException) { ++Unreadable; }
          catch(ArgumentException) { ++Unreadable; }
    }
    public static CaptionRoles Read(IntPtr h, bool client) {
        var row=new CaptionRoles { Hwnd=h.ToInt64(), Source=client?"client":"title" };
        int thread=GetWindowThreadProcessId(h,out row.ProcessId);
        if(thread==0) throw new ArgumentException("Window unavailable: "+h);
        var iid=typeof(IAccessible).GUID;
        IAccessible obj;
        row.HResult=AccessibleObjectFromWindow(h,client?0xfffffffcu:0xfffffffeu,ref iid,out obj);
        if(row.HResult==0 && obj!=null) row.Walk(obj,0,0);
        int current;
        if(GetWindowThreadProcessId(h,out current)!=thread || current!=row.ProcessId)
            throw new InvalidOperationException("Window changed: "+h);
        return row;
    }
}
'@
$rows=@(
    foreach($h in $Windows){[CaptionRoles]::Read([IntPtr]$h,$false)}
    foreach($h in $Clients){[CaptionRoles]::Read([IntPtr]$h,$true)}
)
ConvertTo-Json -InputObject $rows -Depth 3


