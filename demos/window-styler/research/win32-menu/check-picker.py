"""Isolated system picker. No file is selected."""
import ctypes as c,sys,importlib,time,subprocess,json
from pathlib import Path
from ctypes import wintypes as w
src=Path(__file__).resolve().parents[1]
sys.path.insert(0,str(src/'win32-mdi'))
from startup_menu import Startup
api=importlib.import_module('observe-document')
bind,P,U,I=api.bind,api.P,api.U,api.I
def run(binary,out,kind):
 bind('SetThreadDpiAwarenessContext',P,P)(-4)
 desk=c.create_unicode_buffer(256)
 d=bind('GetThreadDesktop',P,U)(bind('GetCurrentThreadId',U,dll=api.kernel)())
 assert bind('GetUserObjectInformationW',I,P,I,api.W,U,P)(d,2,desk,c.sizeof(desk),None)
 assert desk.value.startswith('WindowChanger-StartupTest-Capture-')
 assert kind in ('modern-folder','legacy-open','browse')
 directory=out/'empty'
 directory.mkdir()
 session=Startup(api,out,binary)
 log=out/'picker.log'
 child=None
 try:
  session.start()
  with log.open('xb') as f:
   child=subprocess.Popen([binary/'Win32CommonDialogProbe.exe',kind,'restore',directory],stdout=f,stderr=subprocess.STDOUT,cwd=binary)
  deadline=time.monotonic()+12
  while 'phase=resized' not in log.read_text(errors='replace'):
   assert child.poll()==None and time.monotonic()<deadline,log.read_text(errors='replace')[-500:]
   time.sleep(.08)
  h=None
  while True:
   h=api.find(None,h,'#32770',None)
   assert h
   pid=U()
   api.owner(h,c.byref(pid))
   if pid.value==child.pid and api.menu(h):break
  api.validate(h,child.pid)
  menu=api.menu(h)
  assert session.prop(h,'Macdows.WindowStyler.Adapter.v1')==301 and api.count(menu)==4
  attr=bind('DwmGetWindowAttribute',I,P,U,P,U,dll=c.WinDLL('dwmapi'))
  bounds=w.RECT()
  assert not attr(h,9,c.byref(bounds),16)
  msg=bind('RegisterWindowMessageW',U,api.W)('Macdows.WindowStyler.Diagnostics.v1')
  def send(message,a,b):
   result=P()
   assert api.send(h,message,a,b,2,3000,c.byref(result))
   return result.value or 0
  def client():
   rect=w.RECT()
   assert bind('GetClientRect',I,P,P)(h,c.byref(rect))
   bind('MapWindowPoints',I,P,P,P,U)(h,None,c.byref(rect),2)
   return [rect.left,rect.top,rect.right,rect.bottom]
  def row():
   rect=bind('GetWindowRect',I,P,P)
   ctx=bind('SetThreadDpiAwarenessContext',P,P)
   physical=w.RECT()
   logical=w.RECT()
   assert rect(h,c.byref(physical))
   prev=ctx(bind('GetWindowDpiAwarenessContext',P,P)(h))
   assert prev
   try:
    assert rect(h,c.byref(logical))
    raw=[[c.c_int(send(msg,16,j)).value-logical.left,c.c_int(send(msg,17,j)).value-logical.top] for j in range(3)]
   finally:ctx(prev)
   sx=(physical.right-physical.left)/(logical.right-logical.left)
   sy=(physical.bottom-physical.top)/(logical.bottom-logical.top)
   return [[round(x*sx)+physical.left-bounds.left,round(y*sy)+physical.top-bounds.top] for x,y in raw]
  def state():return [bind('GetMenuState',U,P,U,U)(menu,0xefa0+j,0) for j in range(3)]
  points=row()
  print('picker',kind,points,state(),client(),flush=True)
  assert not (state()[0]&3) and all(x&3 for x in state()[1:])
  dpi=bind('GetDpiForSystem',U)()
  assert all(abs(x-round(v*dpi/96))<=1 for (x,y),v in zip(points,[18,38,58])) and len(set(y for x,y in points))==1
  before=client()
  for item in (0xefa1,0xefa2):send(0x111,item,0)
  assert not api.zoomed(h) and not bind('IsIconic',I,P)(h) and client()==before
  session.stop()
  api.validate(h,child.pid)
  print('restored',client(),flush=True)
  assert not api.menu(h) and api.style(h,-16)&0xc00000==0xc00000 and not session.prop(h,'Macdows.WindowStyler.Owner.v1')
  assert before==client()
  assert api.post(h,0x10,0,0) and child.wait(timeout=5)==0
  assert 'visited=1 cancelled=1 failures=0' in log.read_text(errors='replace')
  print('PASS system picker',kind)
 finally:
  session.stop()
  if child and child.poll()==None:
   child.terminate()
   child.wait(timeout=4)
if __name__=='__main__':run(Path(sys.argv[1]).resolve(strict=True),Path(sys.argv[2]).resolve(strict=True),sys.argv[3])
