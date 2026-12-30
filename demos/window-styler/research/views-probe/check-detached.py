"""Run on an isolated startup desktop with a fresh output directory and profile."""
import ctypes as c
import importlib, subprocess, time, json, sys
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parents[1]/'win32-mdi'))
api=importlib.import_module('observe-document')
P,U,I,W,bind,check=api.P,api.U,api.I,api.W,api.bind,api.check
name=c.create_unicode_buffer(256)
desk=bind("GetThreadDesktop",P,U)(bind("GetCurrentThreadId",U,dll=api.kernel)())
check(bind("GetUserObjectInformationW",I,P,I,W,U,P)(desk,2,name,c.sizeof(name),None) and name.value.startswith("WindowChanger-StartupTest-Capture-"),"private desktop required")
r,d,exe=map(Path,sys.argv[1:4])
profile=d/'profile'
default=profile/'Default'
default.mkdir(parents=True)
(default/'Preferences').write_text(json.dumps(dict(devtools=dict(preferences={'currentDockState':'"undocked"','current-dock-state':'"undocked"'}))))
visible=bind("IsWindowVisible",I,P)
def tops():
    h=None
    while h:=api.find(None,h,None,None):
        pid=U()
        api.owner(h,c.byref(pid))
        if pid.value == app.pid and visible(h):
            bind('GetClassNameW',I,P,W,I)(h,name,256)
            if name.value == 'Chrome_WidgetWin_1':
                yield h

def inspect(h, index):
    api.validate(h,app.pid)
    target=d/f'caption-{index}.json'
    subprocess.run([r/'ViewsCaptionProbe.exe',str(h),str(app.pid),target,'--framework-tree'],check=True,timeout=8)
    record=json.loads(target.read_text())
    print(index,'groups',record['groups'],'icons',record['icons'],'labels',record['labels'],
          'roles',[v['role'] for v in record['buttons']],flush=True)
    return record

with (d/'app.log').open('wb') as log:
    app=subprocess.Popen([exe,'--user-data-dir='+str(profile),'--no-first-run','--no-default-browser-check','--disable-background-networking','--disable-default-apps','--disable-sync','--disable-extensions','--disable-background-mode','--auto-open-devtools-for-tabs','--new-window','about:blank'],stdout=log,stderr=subprocess.STDOUT)
try:
    deadline=time.monotonic()+7
    while len(list(tops()))<2 and time.monotonic()<deadline:
        time.sleep(.15)
    time.sleep(.8)
    windows=list(tops())
    check(len(windows)==2, 'expected tab window and detached tools')
    rows=[inspect(h,i) for i,h in enumerate(windows)]
    for row in rows:
        check(row['complete'] and row['groups'] == 1, 'caption branch missing')
        check(sorted(button['role'] for button in row['buttons']) ==
              ['close', 'maximize', 'minimize', 'restore'], 'caption roles changed')
    check(sorted((row['icons'], row['labels']) for row in rows) == [(0, 0), (1, 1)],
          'expected tab and standalone caption variants')
finally:
    for h in list(tops()):
        api.validate(h,app.pid)
        api.post(h,0x10,0,0)
    print('exited',app.wait(timeout=7))
