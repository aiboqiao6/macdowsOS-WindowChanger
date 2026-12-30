"""Test the installed multi-island filter title only on a private inactive desktop.
Arguments are the Release directory and a fresh output directory. The optional
third argument is a stock snapshot of the same window for old hit testing. Append
--close to check private red dispatch in place of the detach assertion.
"""
import sys;sys.path.insert(0,str(__import__("pathlib").Path(__file__).resolve().parents[2]/"research/win32-menu"))
import importlib, sys, ctypes as ct, os, json, time, subprocess
from pathlib import Path
sheet=importlib.import_module("check-certificate-pages")
capture=importlib.import_module("installed-system-roles")
api=sheet.api
name=ct.create_unicode_buffer(256)
desktop=api.bind("GetThreadDesktop",api.P,api.U)(api.bind("GetCurrentThreadId",api.U,dll=api.kernel)())
api.check(api.bind("GetUserObjectInformationW",api.I,api.P,api.I,api.W,api.U,api.P)(
    desktop,2,name,ct.sizeof(name),None) and name.value.startswith("WindowChanger-StartupTest-Capture-"),"isolated desktop required")
close_test=sys.argv[-1]=="--close"
if close_test: sys.argv.pop()
root=Path(sys.argv[2])
session=sheet.Startup(api,root,Path(sys.argv[1]))
wait=api.bind("WaitForInputIdle",api.U,api.P,api.U)
api.bind("SetProcessDpiAwarenessContext",api.I,api.P)(-4)
def read(p):
    frames=[]
    for h in capture.windows(p.pid):
        if (api.style(h,-16)&0x80000)==0: continue
        item=capture.describe(h)
        print("hwnd",h,"time",api.bind("GetTickCount",api.U,dll=api.kernel)(),flush=True)
        class TB(ct.Structure):
            _fields_=[('cbSize',api.U),('title',sheet.wt.RECT),('state',api.U*6),('boxes',sheet.wt.RECT*6)]
        tb=TB()
        tb.cbSize=ct.sizeof(tb)
        def rect(r):return [r.left,r.top,r.right,r.bottom]
        def describe_area(w):
            r=sheet.wt.RECT()
            q=sheet.wt.POINT()
            v=api.bind("GetWindowRect",api.I,api.P,api.P)(w,ct.byref(r))
            sheet.to_screen(w,ct.byref(q))
            return dict(rect=rect(r),client=[q.x,q.y],tid=capture.u.GetWindowThreadProcessId(w,None))
        item.update(describe_area(h))
        if api.send(h,0x33f,0,ct.addressof(tb),2,2300,ct.byref(api.P())):
            item['title']=rect(tb.title)
            item['state']=list(tb.state)
            item['buttons']=[rect(v) for v in tb.boxes]
        c=capture.u.GetWindow(h,5)
        for node in item.get('children',[]):
            node.update(describe_area(c))
            c=capture.u.GetWindow(c,2)
        frames.append(item)
    return frames
try:
    session.start()
    for exe in ["taskmgr"]:
        args=[Path(os.environ["WINDIR"])/"System32"/"taskmgr.exe"]
        try: p=subprocess.Popen(args,cwd=root)
        except OSError as e:
            print(exe,'launch',e.winerror,flush=True)
            raise
        try:
            print(exe,'pid',p.pid,flush=True)
            wait(int(p._handle),5000)
            time.sleep(1.7)
            state=read(p)
            (root/(exe+'.json')).write_text(json.dumps(state,indent=2),encoding='utf8')
            print(exe,[(i['cls'],i['style'],i['adapter']) for i in state],flush=True)
            api.check(len(state)==1 and state[0]['adapter']==296 and state[0]['timing']==1,"first show")
            if state:
                h,=[w for w in capture.windows(p.pid) if api.style(w,-16)&0x80000]
                assert capture.pid(h)==p.pid
                api.check(api.send(h,0x31a,0,0,2,3000,ct.byref(api.P())),"theme timed out")
                time.sleep(.4)
                refreshed=read(p)
                (root/'theme.json').write_text(json.dumps(refreshed,indent=2))
                assert refreshed[0]['adapter']==296 and int(refreshed[0]['style'],16)&0xc00000==0x800000
                print("title",refreshed[0]["state"],"old hit results",flush=True)
                stock=json.loads(Path(sys.argv[3]).read_text())[0] if len(sys.argv)>3 else None
                if stock and refreshed[0]['rect']==stock['rect']:
                    assert refreshed[0]['client']==stock['client']
                    for j in (2,3,5):
                        x,y,r,b=stock['buttons'][j]
                        hit=api.P()
                        api.check(api.send(h,0x84,0,(((y+b)//2)<<16)|(((x+r)//2)&65535),2,3000,ct.byref(hit)),"old caption")
                        assert api.I(hit.value or 0).value not in (8,9,20)
                subprocess.run(['powershell.exe','-NoProfile','-NonInteractive','-MTA','-File',
                                Path(__file__).with_name('filter-actions.ps1'),str(h),str(p.pid),root,"-NoSearch"],check=True,timeout=30)
                if (root/'buttons.json').exists():
                    # After docking, some lights are outside the drag panes.
                    # filter-actions checks each native receiver independently.
                    buttons=json.loads((root/'buttons.json').read_text(encoding='utf-8-sig'))
                    assert [b["Name"] for b in buttons]==["Close","Minimize","Maximize or restore"]
                    assert all(b["Enabled"] for b in buttons)
                else:
                    raise RuntimeError("missing live buttons")
                live=read(p)
                (root/'roundtrip.json').write_text(json.dumps(live,indent=2))
                assert live[0]['adapter']==296 and all(s & 32769 == 32769 for s in live[0]['state'])
                if close_test:
                    # Only the private child, after all three receivers have
                    # been verified and the frame has returned to normal.
                    api.check(p.poll() is None and capture.pid(h)==p.pid,"private frame changed")
                    result=api.P()
                    for msg in (0x201,0x202):
                        b=buttons[0]
                        pt=sheet.wt.POINT(b["X"],b["Y"])
                        receiver=api.bind("WindowFromPoint",api.P,sheet.wt.POINT)(pt)
                        api.check(receiver and capture.pid(receiver)==p.pid and
                                  api.bind("GetAncestor",api.P,api.P,api.U)(receiver,2)==h,"red receiver changed")
                        api.check(api.bind("ScreenToClient",api.I,api.P,api.P)(receiver,ct.byref(pt)),"red client")
                        api.check(api.send(receiver,msg,int(msg==0x201),((pt.y&65535)<<16)|(pt.x&65535),
                                           2,3000,ct.byref(result)),"red dispatch")
                    api.check(p.wait(timeout=5)==0,"private close")
                    print("PASS private red close",flush=True)
                    continue
                session.stop()
                time.sleep(.4)
                original=read(p)
                (root/'restored.json').write_text(json.dumps(original,indent=2))
                assert not original[0]['adapter'] and int(original[0]['style'],16)&0xc00000==0xc00000
        finally:
            for h in capture.windows(p.pid):
                if capture.pid(h)==p.pid and api.style(h,-16)&0x80000:
                    api.post(h,0x112,0xf060,0)
            try: p.wait(timeout=2)
            except subprocess.TimeoutExpired:
                remaining=read(p)
                print(exe,"remaining frames",len(remaining),flush=True)
                if remaining:
                    (root/(exe+'-close.json')).write_text(json.dumps(remaining,indent=2),encoding='utf8')
                try: p.wait(timeout=3)
                except subprocess.TimeoutExpired:
                    print(exe,'remaining after grace',len(read(p)),flush=True)
            print(exe,'exit',p.returncode,flush=True)
finally:
    session.stop()
