"""One-shot caption inventory. Only test fresh system utility processes on our isolated desktop."""
import importlib, sys, ctypes as ct, os, json, time, subprocess
from pathlib import Path
sheet=importlib.import_module("check-certificate-pages")
capture=importlib.import_module("installed-system-roles")
api=sheet.api
name=ct.create_unicode_buffer(256)
desktop=api.bind("GetThreadDesktop",api.P,api.U)(api.bind("GetCurrentThreadId",api.U,dll=api.kernel)())
api.check(api.bind("GetUserObjectInformationW",api.I,api.P,api.I,api.W,api.U,api.P)(
    desktop,2,name,ct.sizeof(name),None) and name.value.startswith("WindowChanger-StartupTest-Capture-"),"isolated desktop required")
root=Path(sys.argv[2])
session=sheet.Startup(api,root,Path(sys.argv[1]))
wait=api.bind("WaitForInputIdle",api.U,api.P,api.U)
getmenu=api.bind("GetMenu",api.P,api.P)
api.bind("SetProcessDpiAwarenessContext",api.I,api.P)(-4)
def read(p):
    frames=[]
    for h in capture.windows(p.pid):
        if (api.style(h,-16)&0x80000)==0: continue
        item=capture.describe(h)
        bar=getmenu(h)
        if bar and item['adapter']==301:
            origin,cell=sheet.wt.POINT(),sheet.wt.RECT()
            if sheet.to_screen(h,ct.byref(origin)) and sheet.menu_rect(h,bar,0,ct.byref(cell)):
                item['left']=cell.left-origin.x
            item['ids']=[sheet.menu_id(bar,i) for i in range(item['menu'])]
        frames.append(item)
    return frames
try:
    if '--stock' not in sys.argv: session.start()
    for exe in (v for v in sys.argv[3:] if v!="--stock"):
        api.check(exe in ('eudcedit','SystemPropertiesPerformance','msconfig','dfrgui','PrintBrmUi',
                          'shrpubw','rekeywiz','optionalfeatures','rasphone','mblctr',
                          'regedit','appverif','appverif32','cleanmgr','taskmgr','dccw'),'unknown sample')
        folder = Path(os.environ['WINDIR'])
        if exe != 'regedit': folder /= 'SysWOW64' if exe=='appverif32' else 'System32'
        image = 'appverif' if exe=='appverif32' else exe
        p=subprocess.Popen([folder/(image+'.exe')],cwd=root)
        try:
            print(exe,'pid',p.pid,flush=True)
            wait(int(p._handle),5000)
            time.sleep(1.2)
            # With no saved connections the phonebook opens an informational
            # message before showing its owned connection wizard. Only dismiss
            # that single-button notice. Never advance the connection wizard.
            if exe == 'rasphone':
                entries = read(p)
                if len(entries)==1 and entries[0]['cls']=='#32770' and [
                    child['cls'] for child in entries[0].get('children',[])] == ['Button','Static','Static']:
                    top, = [w for w in capture.windows(p.pid) if api.style(w,-16)&0x80000]
                    api.check(api.post(top,0x112,0xf060,0),'dismiss notice')
                    time.sleep(1.2)
            state=read(p)
            (root/(exe+'.json')).write_text(json.dumps(state,indent=2),encoding='utf8')
            if exe in ('optionalfeatures','rasphone','mblctr','appverif','appverif32','dccw') and len(state)==1 and state[0]['adapter']==301:
                h,=[w for w in capture.windows(p.pid) if api.style(w,-16)&0x80000]
                bar=getmenu(h)
                expected = [0xefa0,0xefa1,0xefa2] if exe in ('optionalfeatures','dccw') else [0xefa0,0xefa1]
                actual=state[0]['ids']
                if exe.startswith('appverif'):
                    api.check(len(actual)==7 and actual[2]==0xefa3, 'expected title and four original menu entries')
                    api.check(all(api.bind("GetSubMenu",api.P,api.P,api.I)(bar,i) for i in range(3,7)),
                              'original menu popup missing')
                    tabs=api.find(h,None,'SysTabControl32',None)
                    def send(target,msg,w=0,l=0):
                        value=api.P()
                        api.check(api.send(target,msg,w,l,2,2500,ct.byref(value)), 'tab test timeout')
                        return ct.c_int(value.value or 0).value
                    api.check(tabs,'tab control missing')
                    old=send(tabs,0x130b)
                    print("tabs",send(tabs,0x1304),"selected",old,flush=True)
                    if old>=0:
                        send(h,0x211)
                        send(h,0x11f,0x8000efa0,bar)
                        send(tabs,0x130c,0xffffffff)
                        send(tabs,0x130c,old)
                        send(h,0x11f,0xffff0000)
                        send(h,0x212)
                        send(h,0x111,0xefa0)
                        api.check(send(tabs,0x130b)==old and getmenu(h)==bar, 'stale red crossed selection')
                        print('old press cancelled, selection restored',flush=True)
                api.check(state[0]['left']==0 and actual[:len(expected)]==expected,
                          'expected leading title buttons')
                api.check(api.send(h,0x31a,0,0,2,2500,ct.byref(api.P())), 'theme timeout')
                refreshed=read(p)
                (root/(exe+'-theme.json')).write_text(json.dumps(refreshed,indent=2),encoding='utf8')
                api.check(getmenu(h)==bar and refreshed==state,'theme changed system form')
                print('form theme retained native menu, title order and client controls',flush=True)
            print(exe,[(i['cls'],i['style'],i['adapter'],i.get('left'),[c['cls'] for c in i.get('children',[])]) for i in state],flush=True)
        finally:
            for h in capture.windows(p.pid):
                if capture.pid(h)==p.pid and api.style(h,-16)&0x80000:
                    # Exercise the native command, not an application-specific
                    # WM_CLOSE handler. No settings buttons are invoked.
                    if exe in ('dfrgui','optionalfeatures','mblctr','rasphone','appverif','appverif32','dccw') and session.prop(h,'Macdows.WindowStyler.Adapter.v1')==301:
                        bar=getmenu(h)
                        api.check(bar and sheet.menu_id(bar,0)==0xefa0,'missing red')
                        for m,w,l in ((0x211,0,0),(0x11f,0x8000efa0,bar),(0x11f,0xffff0000,0),
                                      (0x212,0,0),(0x111,0xefa0,0)):
                            api.check(api.post(h,m,w,l),'queue red')
                    else:
                        api.post(h,0x112,0xf060,0)
            try: p.wait(timeout=2)
            except subprocess.TimeoutExpired:
                remaining=read(p)
                print(exe,"remaining frames",len(remaining),flush=True)
                if remaining:
                    (root/(exe+'-close.json')).write_text(json.dumps(remaining,indent=2),encoding='utf8')
                try: p.wait(timeout=18)
                except subprocess.TimeoutExpired:
                    print(exe,'remaining after grace',len(read(p)),flush=True)
            print(exe,'exit',p.returncode,flush=True)
finally:
    session.stop()
