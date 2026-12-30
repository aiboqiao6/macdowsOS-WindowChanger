"""Run the query frame on a private desktop with a separate instance, settings and empty EFU."""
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
api.check(not (root/"Everything.exe").exists() and not (root/"empty.efu").exists(),"fresh output required")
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
    session.start()
    for exe in ["Everything"]:
        if exe=='Everything':
            import shutil
            app=Path(os.environ["ProgramFiles"])/"Everything/Everything.exe"
            shutil.copyfile(app,root/app.name)
            efu=root/'empty.efu'
            efu.write_text("Filename,Size,Date Modified,Date Created,Attributes\n")
            inst='private'+str(os.getpid())
            config=root/('Everything-'+inst+'.ini')
            config.write_text("[Everything]\napp_data=0\nrun_in_background=0\nshow_tray_icon=0\nauto_include_fixed_volumes=0\nauto_include_removable_volumes=0\nauto_include_fixed_refs_volumes=0\ncheck_for_updates_on_startup=0\n")
            if '--filter' in sys.argv:
                with config.open('a') as out: out.write('filters_visible=1\n')
            if '--panes' in sys.argv:
                with config.open('a') as out: out.write('preview_visible=1\nstatus_bar_visible=0\n')
            args=[root/app.name,"-instance",inst,"-config",config,"-filelist",efu]
        else: raise ValueError(exe)
        try: p=subprocess.Popen(args,cwd=root)
        except OSError as e:
            print(exe,'launch',e.winerror,flush=True)
            raise
        try:
            print(exe,'pid',p.pid,flush=True)
            wait(int(p._handle),5000)
            time.sleep(1.5)
            state=read(p)
            (root/(exe+'.json')).write_text(json.dumps(state,indent=2),encoding='utf8')
            print("query",[(i["style"],i["adapter"],i.get("left"),i.get("ids")) for i in state],flush=True)
            api.check(len(state)==1 and state[0]['adapter']==301 and state[0]['timing']==1,'query first show')
            h,=[w for w in capture.windows(p.pid) if api.style(w,-16)&0x80000]
            bar=getmenu(h)
            actual=state[0]['ids']
            api.check(state[0]['left']==0 and actual[:4]==[0xefa0,0xefa1,0xefa2,0xefa3],'expected three lights and title')
            submenu=api.bind("GetSubMenu",api.P,api.P,api.I)
            business=[submenu(bar,i) for i in range(4,len(actual))]
            api.check(len(business)==7 and all(business),'original submenus')
            if "--editors" in sys.argv or "--panes" in sys.argv:
                menu_text=api.bind("GetMenuStringW",api.I,api.P,api.U,api.W,api.I,api.U)
                count=api.bind("GetMenuItemCount",api.I,api.P)
                items={}
                api.send(h,0x116,bar,0,2,1500,ct.byref(api.P()))
                for index,sub in enumerate(business):
                    api.send(h,0x117,sub,4+index,2,1500,ct.byref(api.P()))
                    print("items",index,count(sub),flush=True)
                    for n in range(count(sub)):
                        buf=ct.create_unicode_buffer(200)
                        if menu_text(sub,n,buf,200,0x400):
                            items[buf.value]=sheet.menu_id(sub,n)
                    api.send(h,0x125,sub,0,2,1500,ct.byref(api.P()))
                (root/"menu.json").write_text(json.dumps(items,indent=1,ensure_ascii=False),encoding="utf8")
                commands={key.replace("&","").split("\t")[0].rstrip(".").lower():value for key,value in items.items()}
                if "--panes" in sys.argv:
                    # Exercise all four combinations, starting and ending with preview alone.
                    for i,(label,status,preview) in enumerate([("preview",False,False),("status bar",True,False),
                                                              ("preview",True,True),("status bar",False,True)]):
                        command=commands[label]
                        api.check(0<command<0xffff and api.post(h,0x111,command,0),"toggle pane")
                        time.sleep(.35)
                        frame,=read(p)
                        (root/f"pane-{i}.json").write_text(json.dumps(frame,indent=2))
                        classes=[child["cls"] for child in frame["children"]]
                        api.check(("msctls_statusbar32" in classes)==status and len(classes)==2+status+preview,"pane change")
                        api.check(frame["adapter"]==301 and frame["left"]==0 and frame["ids"]==actual and getmenu(h)==bar,
                                  "lights or menu changed")
                        print("status",status,"preview",preview,"left",frame["left"],flush=True)
                    api.check([x["cls"] for x in frame["children"]]==[x["cls"] for x in state[0]["children"]],"roundtrip")
                    state=[frame]
                else:
                    def dialog(command, label):
                        api.check(command and command!=4294967295,"command")
                        api.check(api.post(h,0x111,command,0),"open")
                        time.sleep(.9)
                        owned=[w for w in capture.windows(p.pid) if w!=h and api.style(w,-16)&0x80000 and capture.pid(w)==p.pid]
                        print("child count",len(owned),flush=True)
                        try:
                            result=read(p)
                            (root/(str(command)+".json")).write_text(json.dumps(result,indent=1),encoding="utf8")
                            for i in result:
                                print(i["cls"],i["adapter"],i["timing"],i.get("left"),[x["cls"] for x in i["children"]][:22],flush=True)
                            api.check(len(owned)==1, "expected one secondary frame")
                            if owned:
                                child=owned[0]
                                def send(m,w=0,l=0):
                                    api.check(capture.pid(child)==p.pid and api.send(child,m,w,l,2,2000,ct.byref(api.P())),"child message")
                                def control(lamp):
                                    send(0x211)
                                    send(0x116,getmenu(child))
                                    send(0x11f,0x80000000|lamp,getmenu(child))
                                    send(0x11f,0xffff0000)
                                    api.check(api.post(child,0x212,0,0) and api.post(child,0x111,lamp,0),"menu command")
                                    time.sleep(.35)
                                def layout():
                                    return next(item for item in read(p) if item["cls"]!=state[0]["cls"])
                                current=layout()
                                api.check(current["adapter"]==301 and current["timing"]==1 and current["left"]==0,"secondary first show")
                                report=label=="file list editor"
                                expected_ids=([0xefa0,0xefa1,0xefa2,0xefa3]+[0xffffffff]*3 if report else
                                              [0xefa0,0xefa3] if label.startswith("add to ") else [0xefa0,0xefa2,0xefa3])
                                api.check(current["ids"]==expected_ids,"secondary menu")
                                if current["adapter"]==301:
                                    ids=current["ids"]
                                    print("layout",current["timing"],current["left"],ids,flush=True)
                                    send(0x31a)
                                    time.sleep(.12)
                                    api.check(layout()==current,"secondary theme")
                                    if 0xefa2 in ids:
                                        for expected in (True,False):
                                            control(0xefa2)
                                            zoomed=layout()
                                            api.check(bool(api.style(child,-16)&0x1000000)==expected and zoomed.get("left")==0 and zoomed.get("ids")==ids,"zoom")
                                            print("zoom",expected,bool(api.style(child,-16)&0x1000000),"left",zoomed.get("left"),"keys",zoomed.get("ids")==ids,flush=True)
                                    if report:
                                        session.stop()
                                        time.sleep(.25)
                                        restored=layout()
                                        api.check(restored["adapter"]==0 and restored["menu"]==3 and restored["children"]==current["children"],"restore report")
                                        print("released",restored["adapter"],restored["menu"],"body",restored["children"]==current["children"],flush=True)
                                    elif 0xefa0 in ids:
                                        control(0xefa0)
                                        api.check(child not in capture.windows(p.pid) and api.bind("IsWindowEnabled",api.I,api.P)(h),"close secondary")
                                        print("red closed",child not in capture.windows(p.pid),"owner enabled",api.bind("IsWindowEnabled",api.I,api.P)(h),flush=True)
                        finally:
                            for child in owned:
                                if capture.pid(child)==p.pid:api.post(child,0x112,0xf060,0)
                            time.sleep(.25)

                    for label in ("advanced search","organize bookmarks","organize filters","add to bookmarks","add to filters","file list editor"):
                        print("open",label,flush=True)
                        dialog(commands[label],label)
                    continue
            api.check(api.send(h,0x31a,0,0,2,2500,ct.byref(api.P())), 'theme timeout')
            time.sleep(.2)
            refreshed=read(p)
            (root/'theme.json').write_text(json.dumps(refreshed,indent=2))
            api.check(getmenu(h)==bar and refreshed==state,'theme changed frame')
            print('theme retained query layout and menu',flush=True)
            session.stop()
            time.sleep(.4)
            stock=read(p)
            (root/'restored.json').write_text(json.dumps(stock,indent=2))
            api.check(stock[0]['adapter']==0 and stock[0]['menu']==len(business) and
                      stock[0]['children']==state[0]['children'] and
                      business==[submenu(getmenu(h),i) for i in range(len(business))],'detach')
            print('restored original menu handles and body',flush=True)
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
            if p.poll() is not None: (root/app.name).unlink()
finally:
    session.stop()
