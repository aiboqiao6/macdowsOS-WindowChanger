"""Use a real release on an inactive desktop. No automatic discovery or global hooks."""
from ctypes import WinDLL, byref, create_unicode_buffer, c_void_p
from ctypes import wintypes as w
from pathlib import Path
import os, subprocess, sys, time
from geometry import verify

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
    prior=None
    if (case/'reuse.flag').exists():
        prior=subprocess.Popen([str(case/'LaunchFrames.exe'),'--prior'],cwd=case)
        u.WaitForInputIdle(w.HANDLE(int(prior._handle)),5000)
        deadline=time.monotonic()+4
        while prior.poll() is None and time.monotonic()<deadline:
            if log.exists() and 'cell=0' in log.read_text():
                break
            time.sleep(.05)
        else:
            raise RuntimeError('No pre-existing main frame')
    start=time.monotonic()
    child=subprocess.run([str(root/'TitleLaunch.exe'),str(case/'LaunchFrames.exe')],cwd=root,timeout=19)
    print('launcher',child.returncode,'seconds',round(time.monotonic()-start,2),flush=True)
    while time.monotonic()-start < 14 and (not log.exists() or 'finished' not in log.read_text()):
        time.sleep(.12)
    data=log.read_text() if log.is_file() else ''
    print(data,flush=True)
    if child.returncode or 'finished' not in data:
        raise RuntimeError('Failed replacement window launch')
    if (case/'modal.flag').exists():
        for check in ('valid=True pid=True modeless=True inactive=True ambiguous=True',
                      'main=301 modal=301 disabledOwner=True modalLease=True','dismiss=Cancel restored=True retained=301'):
            if check not in data:
                raise RuntimeError(check)
        if (case/'form.flag').exists():
            if 'modal gray=True' not in data or 'modal stable=True retired=True leading=True cancel=True' not in data:
                raise RuntimeError('Managed dialog geometry or command mismatch')
        if (case/'direct.flag').exists():
            for check in ('source=True','clicks=1 leading=True body=True'):
                if check not in data:
                    raise RuntimeError(check)
            print('PASS preserved direct command, one click, left alignment and body size')
        print('PASS launch modal, ownership guards, cancel and restored owner')
    else:
        print('verified rectangles',verify(data))
        if prior:
            old=next(line for line in data.splitlines() if ' previous hwnd=' in line)
            if 'adapter=0 lease=False' not in old or prior.wait(timeout=3)!=0:
                raise RuntimeError('Original window changed')
            print('PASS same-process non-activating second frame, old frame untouched')
        else:
            print('PASS application splash and replacement frame')
finally:
    ctrl=u.FindWindowW(cls,None)
    if ctrl and owner(ctrl)==host.pid:
        u.PostMessageW(ctrl,273,123,0)
    print('controller exit',host.wait(timeout=10))

