"""Run a native workbench with a new profile on IsolatedDesktopRunner only."""
from pathlib import Path
import ctypes as c,sys,os,time,subprocess,runpy,json,re
from ctypes import wintypes as w
root=Path(__file__).resolve().parents[2]
sys.path.insert(0,str(root/'research/netui-title'))
from session import bind, check, find, iconic, idle, pid, post, prop, send, test, visible, maximized
x=runpy.run_path(str(root/'research/read-caption-ownership.py'))
desktop=bind('GetThreadDesktop',w.HANDLE,w.DWORD)(c.windll.kernel32.GetCurrentThreadId())
name=c.create_unicode_buffer(256)
check(bind('GetUserObjectInformationW',w.BOOL,w.HANDLE,w.INT,c.c_void_p,w.DWORD,c.c_void_p)(desktop,2,name,c.sizeof(name),None) and name.value.startswith('WindowChanger-StartupTest-Capture-'),'inactive desktop required')
check(not c.windll.shell32.IsUserAnAdmin(),'ordinary user only')
program,out=map(lambda s:Path(s).resolve(),sys.argv[1:3])
assert Path(os.environ['LOCALAPPDATA']).parent==out and not (out/'LOCALAPPDATA/WindowChanger').exists()
command=sys.argv[3:]
log=subprocess.check_output(command,cwd=out,text=True,timeout=8)
owner=int(re.fullmatch(r'Native workbench PID (\d+)',log.strip())[1])
print('new owner',owner,flush=True)
msg=bind('RegisterWindowMessageW',w.UINT,w.LPCWSTR)('Macdows.WindowStyler.Diagnostics.v1')
client=bind('GetClientRect',w.BOOL,w.HWND,c.c_void_p)
child=bind('FindWindowExW',w.HWND,w.HWND,w.HWND,w.LPCWSTR,w.LPCWSTR)
show=bind('ShowWindowAsync',w.BOOL,w.HWND,c.c_int)
def wait(fn,limit=6):
 end=time.monotonic()+limit
 while time.monotonic()<end:
  val=fn()
  if val:return val
  time.sleep(.06)
 raise RuntimeError('timeout '+str(fn))
def locate():
 hwnd=0
 while True:
  hwnd=child(None,hwnd,'Chrome_WidgetWin_1',None)
  if not hwnd:return
  r=w.RECT()
  if pid(hwnd)==owner and visible(hwnd) and client(hwnd,c.byref(r)) and r.right>400 and r.bottom>200:return hwnd
def attr(k):return prop(frame,'Macdows.WindowStyler.'+k+'.v1')
def snapshot(tag):
 assert pid(frame)==owner
 r=w.RECT();s=w.RECT()
 assert client(frame,c.byref(s)) and x['get_attr'](frame,9,c.byref(r),16)==0
 dpi=bind('GetDpiForWindow',w.UINT,w.HWND)(frame)
 data=dict(stage=tag,hwnd=frame,pid=owner,dpi=dpi,frame=[r.left,r.top,r.right,r.bottom],client=[s.right,s.bottom],lease=attr('OwnerLease'),adapter=attr('Adapter'))
 if data['lease']:data['centers']=[[send(frame,msg,16,i)-r.left,send(frame,msg,17,i)-r.top] for i in range(3)]
 x['read_roles'](frame,data)
 origin=w.POINT()
 assert bind('ClientToScreen',w.BOOL,w.HWND,c.c_void_p)(frame,c.byref(origin))
 data['origin']=[origin.x-r.left,origin.y-r.top]
 def hit(u,v):
  return c.c_int32(send(frame,132,0,(u&65535)|((v&65535)<<16))).value
 if not data['lease']:
  title=x['TitleInfo']()
  title.size=c.sizeof(title)
  send(frame,0x33f,0,c.addressof(title))
  data['original']=[[(v.left+v.right)//2,(v.top+v.bottom)//2] for v in [title.rect[k] for k in (2,3,5)]]
  old=data['original']
 else:
  old=(zoom if tag=='toggle' else initial)['original']
  data['lampHits']=[hit(u+r.left,v+r.top) for u,v in data['centers']]
 data['oldHits']=[hit(u,v) for u,v in old]
 print(data,flush=True)
 (out/(tag+'.json')).write_text(json.dumps(data,indent=2))
 return data
frame=host=controller=None
try:
 frame=wait(locate,12);time.sleep(1.5)
 settings,=(out/'LOCALAPPDATA/WindowChanger/Workbenches').glob('*-native/profile/User/settings.json')
 assert json.loads(settings.read_bytes())['window.titleBarStyle']=='native'
 initial=snapshot('before')
 original_zoom=bool(maximized(frame))
 assert show(frame,9 if original_zoom else 3)
 wait(lambda:bool(maximized(frame))!=original_zoom);time.sleep(.45)
 zoom=snapshot('stock-toggle')
 assert show(frame,3 if original_zoom else 9)
 wait(lambda:bool(maximized(frame))==original_zoom);time.sleep(.45)
 assert snapshot('stock-return')==dict(initial,stage='stock-return')
 with (out/'controller.log').open('w') as output:
  host=subprocess.Popen([program,'--background','--scope-pid',str(owner),'--test-mode',f'snapshot-{owner}-{int(time.monotonic()*1000)}'],cwd=program.parent,stdout=output,stderr=subprocess.STDOUT)
 assert idle(int(host._handle),5000)==0
 controller=find('Macdows.WindowStyler.Controller.v1',None)
 assert controller and pid(controller)==host.pid and send(controller,test,14)==owner
 wait(lambda:attr('OwnerLease'));time.sleep(.45)
 data=[snapshot('first')]
 orig=bool(maximized(frame))
 for mode,tag in [(9 if orig else 3,'toggle'),(3 if orig else 9,'back'),(7,'min'),(9,'return')]:
  assert show(frame,mode)
  if mode==7:wait(lambda:iconic(frame));continue
  wait(lambda:not iconic(frame) and bool(maximized(frame))==(not orig if tag=='toggle' else orig));time.sleep(.5)
  data.append(snapshot(tag))
 assert post(controller,test,9,0) and host.wait(timeout=6)==0
 time.sleep(.4)
 final=snapshot('after')
 assert not final['lease'] and not final['adapter']
 assert all(initial[k]==final[k] for k in ('client','frame','nativeRoles'))
 for r in data:
  assert all(abs(pt[0]-dip*r['dpi']/96)<=1 for pt,dip in zip(r['centers'],(18,38,58)))
  assert all(i['size']==(0,0) or list(i['size'])==[0,0] for i in r['nativeRoles'])
  expected=zoom if r['stage']=='toggle' else initial
  assert all(r[key]==expected[key] for key in ('origin','client','frame')),r
  # DWM can report HTCAPTION even at a visible native button on
  # an inactive desktop. Require real enabled roles before takeover.
  assert all(min(i['size'])>0 and i['state']=='0x0' for i in expected['nativeRoles'])
  assert r['oldHits']==[2,2,2]
  assert r['lampHits']==[5,5,5] and all(i['state']=='0x8001' for i in r['nativeRoles'])
 assert all(initial[key]==final[key] for key in ('origin','oldHits','original'))
 print('PASS workbench original frame, startup, resize, restore and handback')
finally:
 if host and host.poll() is None and controller and pid(controller)==host.pid:
  post(controller,test,9,0);host.wait(timeout=6)
 if frame and pid(frame)==owner:post(frame,16,0,0);time.sleep(1)
