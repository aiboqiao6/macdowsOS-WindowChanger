"""Observe the native MDI controls of a fresh blank or single-view console on an inactive desktop."""
import ctypes as ct
import json
import os
from pathlib import Path
import runpy
import subprocess
import sys
import time
from types import SimpleNamespace
from startup_menu import Startup

api = SimpleNamespace(**runpy.run_path(str(Path(__file__).with_name('observe-document.py'))))
P, U, I = api.P, api.U, api.I
prop = api.bind('GetPropW', P, P, api.W)
visible = api.bind('IsWindowVisible', I, P)
wait = api.bind('WaitForInputIdle', U, P, U)


def inspect_single(root, pid, frame, startup):
    client = api.find(frame,None,'MDIClient',None)
    doc = api.find(client,None,'MMCChildFrm',None)
    host = api.find(frame,None,'SizeableRebar',None)
    bar = api.find(host,None,'ReBarWindow32',None)
    group = api.find(bar,None,'AfxWnd42u',None)
    thread = api.validate(frame,pid)
    def sample(phase):
        tree = api.document_tree(frame, pid)
        api.check(all(api.validate(h,pid)==thread for h in (client,doc,host,bar,group)), 'changed owners')
        tools, tool = [], None
        while tool := api.find(bar,tool,'ToolbarWindow32',None):
            count=P()
            api.check(visible(tool) and api.bind('IsWindowEnabled',I,P)(tool) and
                      api.send(tool,0x418,0,None,2,1200,ct.byref(count)) and count.value, 'business toolbar')
            tools.append([tool,count.value])
        api.check(len(tools)==2 and api.zoomed(doc) and not visible(group), 'unexpected document controls')
        menu = api.menu(frame)
        ids = [api.bind('GetMenuItemID', U, P, I)(menu, i) for i in range(api.count(menu))]
        status = dict(style=hex(api.style(frame,-16)), nodes=tree, ids=ids, tools=tools,
                      frameZoom=bool(api.zoomed(frame)), docZoom=bool(api.zoomed(doc)),
                      system=(prop(frame,'Test.Mdi.SystemState') or 1)-1,
                      before=prop(frame,'Test.Mdi.NativeBand'), paint=prop(frame,'Test.Mdi.PaintBand'),
                      count=(prop(frame,'Test.Mdi.PaintCount') or 0)-1,
                      adapter=prop(frame,'Macdows.WindowStyler.Adapter.v1'),
                      timing=prop(frame,'Macdows.WindowStyler.AttachTiming.v1'),
                      sync=prop(frame,'Macdows.WindowStyler.Startup.Synchronous.v1'))
        (root/(phase+'.json')).write_text(json.dumps(status,indent=2),encoding='utf8')
        print(phase, status['style'], status['adapter'], status['timing'], ids,
              [hex(status[key] or 0) for key in ('before','paint')], status['count'], flush=True)
        return status
    initial=sample('single')
    if not startup: return
    def checked(state):
        api.check(state['adapter']==295 and state['ids']==list(range(0xefa0,0xefa4)) and
                  int(state['style'],16)&0xc00000==0x800000 and state['tools']==initial['tools'],
                  'single view must have only the frame caption and the original business tools')
    checked(initial)
    api.check(initial['timing']==1 and initial['sync'], 'late attachment')
    if initial['before']:
        api.check(initial['count']==4 and initial['before']&0x800 and initial['system']&0x3000000,
                  'unexpected first paint or unlocked document')
    for h in (frame,doc):
        api.check(api.post(h,0x31a,None,None), 'theme')
    time.sleep(.25)
    checked(sample('theme'))
    for name,expected in [('zoom',not initial['frameZoom']),('back',initial['frameZoom'])]:
        for msg,w,l in [(0x211,0,None),(0x11f,0xefa2,api.menu(frame)),(0x212,0,None),(0x111,0xefa2,None)]:
            api.check(api.post(frame,msg,w,l),'post frame green')
        time.sleep(.4)
        state=sample(name)
        checked(state)
        api.check(state['frameZoom']==expected, 'wrong zoom target')
    startup.stop()
    returned=sample('returned')
    api.check(not returned['adapter'] and not api.menu(frame) and returned['tools']==initial['tools'] and
              api.style(frame,-16)&0xc00000==0xc00000, 'frame handback')
    print('PASS single view, theme, frame-only zoom, original toolbars and handback',flush=True)


def main(root):
    name = ct.create_unicode_buffer(256)
    tid = api.bind('GetCurrentThreadId', U, dll=api.kernel)()
    desk = api.bind('GetThreadDesktop', P, U)(tid)
    api.check(api.bind('GetUserObjectInformationW', I, P, I, api.W, U, P)(
        desk, 2, name, ct.sizeof(name), None) and
        name.value.startswith('WindowChanger-StartupTest-Capture-'), 'isolated desktop required')
    profile = root / 'profile'
    profile.mkdir()
    env = dict(os.environ, __COMPAT_LAYER='RunAsInvoker')
    for key in ('USERPROFILE', 'HOME', 'LOCALAPPDATA', 'APPDATA', 'TEMP', 'TMP'):
        env[key] = str(profile)
    frame = None
    image = Path(os.environ['SystemRoot']) / 'System32/mmc.exe'
    runtime = root/'private'
    startup = Startup(api,root,runtime) if runtime.is_dir() else None
    single = sys.argv[2:3] == ['SingleView']
    multi = sys.argv[2:3] == ['MultiView']
    command = [image]
    if single or multi:
        # Open only the matching built-in console. Never invoke snap-in commands.
        from hashlib import sha256
        view = image.with_name('services.msc' if single else 'comexp.msc')
        digest = ('eb34e1de291616f983be230fe759324aca5466c79cc393d0b3e80de80914ccef' if single else
                  '2df587429bfe2cd5596eff6e10b3d23bb15a9fd96c7df96e8d3c767eda516ec2')
        api.check(sha256(view.read_bytes()).hexdigest() == digest, 'console changed')
        command.append(view)
    if startup:
        startup.start()
    child = subprocess.Popen(command, env=env, cwd=profile)
    try:
        api.check(wait(int(child._handle), 5000)==0, 'console not ready')
        time.sleep(1)
        frame = api.find(None, None, 'MMCMainFrame', None)
        thread = api.validate(frame, child.pid)
        client = api.find(frame, None, 'MDIClient', None)
        doc = api.find(client, None, 'MMCChildFrm', None)
        if prop(frame,'Test.Mdi.Dropdowns'):
            print('native toolbar roles',hex(prop(frame,'Test.Mdi.Dropdowns')),
                  'first menu count',(prop(frame,'Test.Mdi.PaintCount') or 0)-1,
                  'permissions',hex((prop(frame,'Test.Mdi.SystemState') or 1)-1),flush=True)
        if single:
            inspect_single(root, child.pid, frame, startup)
            return
        api.check(api.validate(client, child.pid)==api.validate(doc, child.pid)==thread, 'unexpected thread')
        api.check(api.style(doc,-20)&0x40, 'not a document')

        def request(message):
            api.check(api.validate(client, child.pid)==api.validate(doc, child.pid)==thread, 'owner changed')
            value=P()
            api.check(api.send(client,message,doc,None,2,1800,ct.byref(value)), 'MDI timeout')
            time.sleep(.6)

        def sample(phase):
            tree=api.document_tree(frame,child.pid)
            state=dict(phase=phase, zoom=bool(api.zoomed(doc)), document=hex(api.style(doc,-16)),
                       menu=api.count(api.menu(frame)), adapter=prop(frame,'Macdows.WindowStyler.Adapter.v1'), nodes=tree)
            parent = api.find(frame,None,'SizeableRebar',None)
            bar = api.find(parent,None,'ReBarWindow32',None)
            controls = api.find(bar,None,'AfxWnd42u',None)
            api.check(api.validate(bar,child.pid)==thread and api.validate(controls,child.pid)==thread,'toolbar owner')
            def value(msg, key=0):
                v=P()
                api.check(api.send(bar,msg,key,None,2,1200,ct.byref(v)),'rebar timeout')
                return ct.c_int(v.value or 0).value
            state['bands'] = dict(count=value(0x40c), rows=value(0x40d),
                                  indexes=[value(0x410,n) for n in (4097,4098,8193)])
            state['controlRoles'] = subprocess.check_output([root/'BandRoles.exe',str(controls),str(child.pid)],
                                                            timeout=3).decode('utf8','replace').splitlines()
            state['shown']=bool(visible(controls))
            state['enabled']=bool(api.bind('IsWindowEnabled',I,P)(controls))
            state['frameZoom']=bool(api.zoomed(frame))
            state['menuIds']=[api.bind('GetMenuItemID',U,P,I)(api.menu(frame),i) for i in range(state['menu'])]
            state['items']=[]
            for pos in range(state['menu']):
                item=api.Item(ct.sizeof(api.Item),0x1a7)
                api.check(api.read(api.menu(frame),pos,True,ct.byref(item)), 'read')
                state['items'].append([item.id,item.type,item.state,item.submenu,item.bitmap,item.data])
            state['tools']=[]
            toolbar=None
            while True:
                toolbar=api.find(bar,toolbar,'ToolbarWindow32',None)
                if not toolbar: break
                api.check(api.validate(toolbar,child.pid)==thread,'foreign toolbar')
                count=P()
                api.check(api.send(toolbar,0x418,0,None,2,1200,ct.byref(count)), 'button count')
                state['tools'].append([toolbar,count.value,bool(visible(toolbar)),
                                       bool(api.bind('IsWindowEnabled',I,P)(toolbar))])
            print(phase,state['shown'],state['menuIds'],state['bands'],state['controlRoles'][:1])
            (root/(phase+'.json')).write_text(json.dumps(state,indent=2),encoding='utf8')
            print(phase,state['zoom'],state['document'],state['menu'],state['adapter'],
                  [(i['role'],i['id'],i['style']) for i in tree if i['role'] in
                   ('ReBarWindow32','AfxWnd42u','ToolbarWindow32')],flush=True)

            api.check(len(state['tools'])==2 and all(n and shown and enabled for _,n,shown,enabled
                      in state['tools']), 'missing business controls')
            if startup and phase!='detached':
                api.check(state['adapter']==295 and state['menuIds'][:4]==list(range(0xefa0,0xefa4)), 'frame')
                if state['zoom']:
                    api.check(state['menuIds'][4:]==[0xefe0,0xefe1,0xefe2,0xffffffff] and
                              state['items'][4][1]&0x40 and state['items'][7][5]==doc and
                              not state['shown'] and not state['enabled'], 'duplicate or missing controls')
                else:
                    api.check(state['menu']==4 and not state['shown'], 'document unmerge')
            if phase=='detached':
                api.check(state['menu']==-1 and not state['adapter'] and state['shown'] and state['enabled'],
                          'native controls not restored')
            return state

        initial=bool(api.zoomed(doc))
        first=sample('initial')
        api.check(initial,'expected maximized document')
        if startup: api.check(prop(frame,'Macdows.WindowStyler.Adapter.v1')==295,'need rebar adapter')
        def lamp(command):
            api.check(api.validate(frame,child.pid)==api.validate(doc,child.pid)==thread,'lamp owner')
            for msg,key,param in [(0x211,0,None),(0x11f,command,api.menu(frame)),(0x212,0,None),(0x111,command,None)]:
                api.check(api.post(frame,msg,key,param),'post lamp')
            time.sleep(.6)

        action=sys.argv[2] if len(sys.argv)>2 else 'Switch'
        if action=='MultiView':
            if startup:
                if prop(frame,'Test.Mdi.NativeBand'):
                    items=(prop(frame,'Test.Mdi.PaintCount') or 0)-1
                    api.check(items==8 and prop(frame,'Macdows.WindowStyler.AttachTiming.v1')==1 and
                              prop(frame,'Macdows.WindowStyler.Startup.Synchronous.v1'), 'late document merge')
                for h in (frame,doc):
                    api.check(api.post(h,0x31a,None,None),'theme')
                time.sleep(.25)
                api.check(sample('theme')['tools']==first['tools'],'toolbars changed on theme')
                startup.stop()
                restored=sample('detached')
                api.check(restored['tools']==first['tools'], 'business tools changed')
            return
        if action=='First':
            print('band flags', hex(prop(frame,'Test.Mdi.NativeBand') or 0), hex(prop(frame,'Test.Mdi.PaintBand') or 0))
            bits=prop(frame,'Test.Mdi.FirstNc') or 0
            timing=prop(frame,'Macdows.WindowStyler.AttachTiming.v1')
            names=['paint','maximized','retired','hidden','disabled','lamps','redEnabled']
            print('first visible WM_NCPAINT',dict((name,bool(bits&(1<<i))) for i,name in enumerate(names)),
                  'timing',timing,flush=True)
            api.check(bits==127 and timing==1,'first paint incomplete')
            return
        if action=='Close':
            if startup:
                api.check(not first['items'][4][2]&3,'red unavailable')
                system=first['items'][7][3]
                api.check(system and system==api.bind('GetSystemMenu',P,P,I)(doc,False),'document system menu')
                enable=api.bind('EnableMenuItem',U,P,U,U)
                def refresh():
                    for target in (frame,doc):
                        api.check(api.send(target,0x31a,None,None,2,1200,ct.byref(P())),'theme refresh')
                    item=api.Item(ct.sizeof(api.Item),0x1a7)
                    api.check(api.read(api.menu(frame),4,True,ct.byref(item)) and item.id==0xefe0,'red after theme')
                    return item.state&3
                api.check(enable(system,0xf060,3)==0,'disable test document close')
                try:
                    api.check(refresh(),'disabled close shown enabled')
                    lamp(0xefe0)
                    api.check(api.validate(doc,child.pid)==thread and api.zoomed(doc),'disabled red dispatched')
                finally:
                    enable(system,0xf060,0)
                api.check(not refresh(),'red not restored')
                print('close restriction and theme handoff passed',flush=True)
                lamp(0xefe0)
            else:
                bar=api.find(api.find(frame,None,'SizeableRebar',None),None,'ReBarWindow32',None)
                group=api.find(bar,None,'AfxWnd42u',None)
                api.check(api.validate(group,child.pid)==thread and visible(group),'original controls')
                subprocess.run([root/'BandRoles.exe',str(group),str(child.pid),'--blank-close'],check=True,timeout=3)
                time.sleep(.6)
            print('after close',doc,api.find(client,None,'MMCChildFrm',None),visible(frame),api.zoomed(frame),
                  api.bind('IsWindowEnabled',I,P)(frame),flush=True)
            api.check(api.validate(frame,child.pid)==thread and not api.find(client,None,'MMCChildFrm',None)
                      and visible(frame) and bool(api.zoomed(frame))==first['frameZoom'],'document close target')
            current=api.find(frame,None,'MDIClient',None)
            print('closed document only, frame menu count',api.count(api.menu(frame)), 'clients',client,current,
                  'style',hex(api.style(frame,-16)),'adapter',prop(frame,'Macdows.WindowStyler.Adapter.v1'),flush=True)
            (root/'empty.json').write_text(json.dumps(api.document_tree(frame,child.pid),indent=2),encoding='utf8')
            if startup:
                api.check(api.count(api.menu(frame))==4 and prop(frame,'Macdows.WindowStyler.Adapter.v1')==295,
                          'missing empty frame caption')
                api.check([api.bind('GetMenuItemID',U,P,I)(api.menu(frame),i) for i in range(4)]==
                          list(range(0xefa0,0xefa4)), 'empty frame controls')
                startup.stop()
                api.check(not api.menu(frame) and api.style(frame,-16)&0xc00000==0xc00000 and
                          not prop(frame,'Macdows.WindowStyler.Adapter.v1'),'empty handback')
                print('empty frame restored',flush=True)
            return
        if action=='Minimize':
            api.check(startup and not first['items'][5][2]&3,'yellow unavailable')
            lamp(0xefe1)
            iconic=api.bind('IsIconic',I,P)
            api.check(iconic(doc) and not iconic(frame),'minimize target')
            print('minimized document only',flush=True)
            sample('minimized')
            return
        if startup and initial and api.count(api.menu(frame))==8:
            zoom=api.zoomed(frame)
            lamp(0xefe2)
            api.check(api.zoomed(frame)==zoom and not api.zoomed(doc),'green target')
        else:
            request(0x223 if initial else 0x225)
        sample('switched')
        if action=='Layout':
            title=api.find(doc,None,'ToolbarWindow32',None)
            api.check(startup and api.validate(title,child.pid)==thread,'document title')
            def check_view(phase,attached=True):
                tree=api.document_tree(doc,child.pid)
                parts={n['id']:n['rect'] for n in tree if n['parent']==0}
                (root/(phase+'.json')).write_text(json.dumps(tree,indent=2),encoding='utf8')
                view,status=parts[0xe900],parts[4099]
                api.check(view[3]==status[1] and view[3]>view[1] and status[3]>status[1], 'status layout')
                if attached:
                    b=parts[0xe818]
                    count=P()
                    api.check(api.send(title,0x418,0,None,2,1200,ct.byref(count)) and count.value==4 and
                              b[0]==view[0] and b[2]==view[2] and b[3]==view[1] and b[3]>b[1] and
                              visible(title) and api.style(doc,-16)&0xc00000==0x800000,'inline document layout')
                else:
                    api.check(0xe818 not in parts and api.style(doc,-16)&0xc00000==0xc00000 and
                              not api.menu(frame),'ordinary document handback')
                print(phase,parts,flush=True)
            check_view('normal')
            api.check(api.send(doc,0x31a,None,None,2,1200,ct.byref(P())),'document theme')
            check_view('refreshed')
            status=api.find(doc,None,'msctls_statusbar32',None)
            api.check(api.validate(status,child.pid)==thread and visible(status),'status owner')
            show=api.bind('ShowWindowAsync',I,P,I)
            api.check(show(status,0),'hide status')
            time.sleep(.15)
            hidden=api.document_tree(doc,child.pid)
            parts={n['id']:n['rect'] for n in hidden if n['parent']==0}
            api.check(not visible(status) and parts[0xe900][3]==parts[4099][3] and
                      parts[0xe900][1]==parts[0xe818][3],'view fills released status band')
            print('status hidden',parts,flush=True)
            api.check(show(status,8),'show status')
            time.sleep(.15)
            api.check(visible(status),'status did not return')
            check_view('status-returned')
            api.check(api.post(doc,0x111,0xefa2,title),'document green')
            time.sleep(.4)
            api.check(api.zoomed(doc) and not visible(title) and api.zoomed(frame)==zoom,'green target')
            merged=sample('merged')
            api.check(merged['tools']==first['tools'],'business tools changed')
            lamp(0xefe2)
            check_view('back')
            startup.stop()
            check_view('handback',False)
            return
        api.check(bool(api.zoomed(doc))!=initial,'document did not switch')
        request(0x225 if initial else 0x223)
        returned=sample('returned')
        api.check(first['bands']==returned['bands'] and first['tools']==returned['tools'], 'tools changed')
        api.check(bool(api.zoomed(doc))==initial,'document did not return')
        if startup:
            for target in (frame,doc):
                api.check(api.post(target,0x31a,None,None),'theme refresh')
            time.sleep(.3)
            themed=sample('theme')
            api.check(themed['tools']==first['tools'] and themed['bands']==first['bands'],'theme changed tools')
            startup.stop()
            sample('detached')
    finally:
        if frame and child.poll() is None:
            api.validate(frame,child.pid)
            api.post(frame,0x10,None,None)
        if startup: startup.stop()
        api.check(child.wait(timeout=5)==0,'console exit')


if __name__=='__main__':
    main(Path(sys.argv[1]).resolve(strict=True))
