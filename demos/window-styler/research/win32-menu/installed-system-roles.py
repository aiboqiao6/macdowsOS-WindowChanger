"""One-shot role capture for local elevated system windows. Never starts recording or a session."""
import ctypes as c
import ctypes.wintypes as w
import sys, json
from pathlib import Path
u=c.WinDLL("user32",use_last_error=True)
u.GetWindow.restype=u.GetMenu.restype=u.GetParent.restype=w.HWND
u.GetPropW.restype=w.HANDLE
u.GetPropW.argtypes=[w.HWND,w.LPCWSTR]
u.GetMenuItemCount.argtypes=[w.HMENU]
u.GetMenu.argtypes=u.IsWindowVisible.argtypes=[w.HWND]
u.GetWindow.argtypes=[w.HWND,w.UINT]
u.GetWindowLongW.argtypes=u.GetClassLongW.argtypes=[w.HWND,c.c_int]
u.GetClassNameW.argtypes=[w.HWND,w.LPWSTR,c.c_int]
u.GetWindowThreadProcessId.argtypes=[w.HWND,c.POINTER(w.DWORD)]
def pid(h):
    p=w.DWORD()
    u.GetWindowThreadProcessId(h,c.byref(p))
    return p.value
def windows(process):
    handles=[]
    @c.WINFUNCTYPE(w.BOOL,w.HWND,w.LPARAM)
    def visit(h,_):
        if pid(h)==process and u.IsWindowVisible(h):
            handles.append(h)
        return True
    u.EnumWindows(visit,0)
    return handles
def describe(h,level=0):
    name=c.create_unicode_buffer(128)
    u.GetClassNameW(h,name,128)
    item=dict(cls=name.value,style=f'{u.GetWindowLongW(h,-16)&0xffffffff:08x}',ex=f'{u.GetWindowLongW(h,-20)&0xffffffff:08x}')
    if not level:
        item.update(menu=u.GetMenuItemCount(u.GetMenu(h) or 0),owner=bool(u.GetWindow(h,4)),
                    adapter=u.GetPropW(h,"Macdows.WindowStyler.Adapter.v1") or 0,
                    timing=u.GetPropW(h,"Macdows.WindowStyler.AttachTiming.v1") or 0,
                    clsStyle=u.GetClassLongW(h,-26),extra=u.GetClassLongW(h,-18))
    if level<6:
        child=u.GetWindow(h,5)
        while child:
            item.setdefault("children",[]).append(describe(child,level+1))
            child=u.GetWindow(child,2)
    return item
if __name__=='__main__':
    process=int(sys.argv[1])
    result=[describe(h) for h in windows(process)]
    Path(sys.argv[2]).write_text(json.dumps(dict(pid=process,windows=result),indent=2),encoding='utf8')
