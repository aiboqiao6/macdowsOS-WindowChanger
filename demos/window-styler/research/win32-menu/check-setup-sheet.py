"""Verify a nested system setup sheet on an inactive desktop without advancing setup."""
import ctypes as ct
import ctypes.wintypes as wt
import importlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time

sheet = importlib.import_module("check-certificate-pages")
capture = importlib.import_module("installed-system-roles")
api = sheet.api
P, U, I, W = api.P, api.U, api.I, api.W
bind, check = api.bind, api.check
desk = bind("GetThreadDesktop", P, U)(bind("GetCurrentThreadId", U, dll=api.kernel)())
name = ct.create_unicode_buffer(256)
check(bind("GetUserObjectInformationW", I, P, I, W, U, P)(desk, 2, name, ct.sizeof(name), None)
      and name.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
bind("SetProcessDpiAwarenessContext", I, P)(-4)
out = Path(sys.argv[2])
out.mkdir()
session = sheet.Startup(api, out, Path(sys.argv[1]))
program = Path(os.environ["ProgramFiles(x86)"])/"Windows Media Player"
def wizard():
    h = None
    while h := api.find(None, h, "#32770", None):
        if not sheet.visible(h):
            continue
        handle = bind("OpenProcess", P, U, I, U, dll=api.kernel)(0x1000, False, capture.pid(h))
        if not handle:
            continue
        try:
            path = ct.create_unicode_buffer(512)
            if bind("QueryFullProcessImageNameW", I, P, U, W, P, dll=api.kernel)(handle, 0, path, ct.byref(U(len(path)))) and Path(path.value)==program/"setup_wm.exe":
                return h
        finally:
            bind("CloseHandle", I, P, dll=api.kernel)(handle)
def verify(h):
    info = capture.describe(h)
    ids = [sheet.menu_id(api.menu(h),i) for i in range(info["menu"])]
    print('title', info['style'], info['adapter'], info['timing'], ids, flush=True)
    check(info['adapter']==301 and info['timing']==1 and ids==[0xefa0,0xefa3], 'single close at first show')
    pt, cell = wt.POINT(),wt.RECT()
    check(sheet.to_screen(h,ct.byref(pt)) and sheet.menu_rect(h,api.menu(h),0,ct.byref(cell)) and pt.x==cell.left, 'leading action')
    return info['children']
h=None
try:
    session.start()
    sample=out/'sample.wms'
    sample.write_text('<THEME id="FrameTest"><VIEW id="sample" title="Title test" width="320" height="140" titleBar="true" resizable="false"><TEXT value="Title test" /></VIEW></THEME>',encoding='utf-16')
    launch=subprocess.Popen([program/'wmplayer.exe','/layout',str(sample)])
    time.sleep(4)
    h=wizard()
    check(h, 'initial setup not active')
    pid=capture.pid(h)
    (out/'tree.json').write_text(json.dumps(capture.describe(h),indent=2))
    before=verify(h)
    for msg in [0x31a,0xf]:
        api.validate(h,pid)
        check(api.send(h,msg,0,0,2,2000,ct.byref(P())), 'refresh')
    check(before==verify(h), 'navigation changed')
    for msg,w,l in [(0x211,0,0),(0x11f,0x8000efa0,api.menu(h)),(0x11f,0xffff0000,0),(0x212,0,0),(0x111,0xefa0,0)]:
        api.validate(h,pid)
        check(api.post(h,msg,w,l), 'close request')
    time.sleep(1)
    check(h not in capture.windows(pid), 'red close')
    print('PASS setup sheet first show, page preserved, theme, red close')
finally:
    if h and h in capture.windows(pid):
        api.post(h,0x10,0,0)
        time.sleep(.25)
    session.stop()
