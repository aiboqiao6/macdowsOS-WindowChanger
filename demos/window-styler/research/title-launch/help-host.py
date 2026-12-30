"""Use a real release on an inactive desktop. No automatic discovery or global hooks."""
from ctypes import WinDLL, byref, create_unicode_buffer, c_void_p
from ctypes import wintypes as w
from pathlib import Path
import os, subprocess, sys, time
import ctypes as c

u=WinDLL('user32',use_last_error=True)
k=WinDLL('kernel32',use_last_error=True)
u.GetThreadDesktop.restype=w.HANDLE
u.GetUserObjectInformationW.argtypes=[w.HANDLE,w.INT,c_void_p,w.DWORD,w.LPDWORD]
name=create_unicode_buffer(256)
if not u.GetUserObjectInformationW(u.GetThreadDesktop(k.GetCurrentThreadId()),2,name,512,byref(w.DWORD())) or not name.value.startswith('WindowChanger-StartupTest-'):
    raise RuntimeError('Use the inactive test desktop')
root=Path(sys.argv[1]).resolve()
case=Path(sys.argv[2]).resolve()
controller=root/'WindowChanger'/'WindowStyler.exe'
log=case/'frames.log'
if log.exists():
    raise RuntimeError('Use a fresh output directory')
cls='Macdows.WindowStyler.Controller.v1'
u.FindWindowW.restype=w.HWND
u.FindWindowW.argtypes=[w.LPCWSTR,w.LPCWSTR]
u.GetWindowThreadProcessId.argtypes=[w.HWND,w.LPDWORD]
u.PostMessageW.argtypes=[w.HWND,w.UINT,w.WPARAM,w.LPARAM]
def owner(hwnd):
    pid=w.DWORD()
    u.GetWindowThreadProcessId(hwnd,byref(pid))
    return pid.value
if u.FindWindowW(cls,None):
    raise RuntimeError('Desktop already has a controller')
host=subprocess.Popen([str(controller),'--background','--test-mode','frames-'+str(os.getpid()),'--paused'],cwd=controller.parent)
try:
    u.WaitForInputIdle(w.HANDLE(int(host._handle)),6000)
    h=u.FindWindowW(cls,None)
    if not h or owner(h)!=host.pid:
        raise RuntimeError(('controller',host.poll()))
    u.GetPropW.argtypes=[w.HWND,w.LPCWSTR]
    u.GetPropW.restype=w.HANDLE
    u.GetMenu.restype=w.HMENU
    u.GetMenu.argtypes=[w.HWND]
    u.GetMenuItemRect.argtypes=[w.HWND,w.HMENU,w.UINT,c.POINTER(w.RECT)]
    u.GetMenuItemID.argtypes=[w.HMENU,c.c_int]
    proto=c.WINFUNCTYPE(w.BOOL,w.HWND,w.LPARAM)
    k.OpenProcess.restype=w.HANDLE
    k.QueryFullProcessImageNameW.argtypes=[w.HANDLE,w.DWORD,w.LPWSTR,w.LPDWORD]
    k.CloseHandle.argtypes=[w.HANDLE]
    u.SetProcessDpiAwarenessContext(c.c_void_p(-4))
    def frames():
        result=[]
        @proto
        def add(x,_):
            if u.IsWindowVisible(x):
                f=k.OpenProcess(4096,False,owner(x))
                if f:
                    buf=create_unicode_buffer(4096)
                    if k.QueryFullProcessImageNameW(f,0,buf,byref(w.DWORD(4096))) and Path(buf.value)==Path(os.environ['WINDIR'])/'hh.exe':
                        clsbuf=create_unicode_buffer(128)
                        u.GetClassNameW(x,clsbuf,128)
                        rect=w.RECT()
                        u.GetWindowRect(x,byref(rect))
                        print(x,clsbuf.value,owner(x),hex(u.GetWindowLongW(x,-16)&0xffffffff),hex(u.GetWindowLongW(x,-20)&0xffffffff),rect.right-rect.left,rect.bottom-rect.top,flush=True)
                        if adapter(x) or (u.GetWindowLongW(x,-16)&0xc00000==0xc00000 and not (u.GetWindowLongW(x,-20)&0x08000080)):
                            result.append(x)
                    k.CloseHandle(f)
            return True
        u.EnumWindows(add,0)
        return result
    def adapter(x):
        return u.GetPropW(x,'Macdows.WindowStyler.Adapter.v1')
    assert not frames()
    try:
        other=subprocess.Popen([os.environ['WINDIR']+'/hh.exe',sys.argv[3]])
        u.WaitForInputIdle(w.HANDLE(int(other._handle)),4500)
        time.sleep(.45)
        previous=frames()
        print('old',previous,flush=True)
        assert len(previous)==1 and owner(previous[0])==other.pid and not adapter(previous[0])
        check=subprocess.run([str(root/'TitleLaunch.exe'),sys.argv[4]],cwd=root,timeout=18)
        current=frames()
        print('result',check.returncode,'frames',[(x,owner(x),adapter(x)) for x in current],flush=True)
        assert previous[0] in current and not adapter(previous[0])
        new=[x for x in current if x not in previous]
        assert check.returncode==0 and len(new)==1 and adapter(new[0])
        x=new[0]
        assert u.GetPropW(x,'Macdows.WindowStyler.OwnerLease.v1')
        u.GetDpiForWindow.argtypes=[w.HWND]
        dpi=u.GetDpiForWindow(x)
        def center(stage):
            menu=u.GetMenu(x)
            assert menu and adapter(x)==301
            area=w.RECT()
            assert c.WinDLL('dwmapi').DwmGetWindowAttribute(x,9,byref(area),16)==0
            pitch=round(dpi*20/96)
            centers=[]
            for i in range(3):
                rc=w.RECT()
                assert u.GetMenuItemRect(x,menu,i,byref(rc))
                assert u.GetMenuItemID(menu,i)==61344+i
                centers.append(rc.right-area.left-pitch/2)
            print(stage,'dpi',dpi,'centers',centers,'left',area.left,'zoom',u.IsZoomed(x),flush=True)
            return centers
        initial=center("restored")
        u.PostMessageW(x,0x112,0xf030,0)
        time.sleep(.65)
        assert u.IsZoomed(x)
        maximized=center("maximized")
        u.PostMessageW(x,0x112,0xf120,0)
        time.sleep(.65)
        assert not u.IsZoomed(x)
        final=center("after restore")
        assert initial==final and not adapter(previous[0])
        for positions in (initial,maximized,final):
            assert all(abs(c-(18+20*i)*dpi/96)<=1 for i,c in enumerate(positions)),positions
        print('PASS original retained, new help window managed')
    finally:
        for x in frames():u.PostMessageW(x,16,0,0)
        time.sleep(.3)

finally:
    ctrl=u.FindWindowW(cls,None)
    if ctrl and owner(ctrl)==host.pid:
        u.PostMessageW(ctrl,273,123,0)
    print('controller exit',host.wait(timeout=10))

