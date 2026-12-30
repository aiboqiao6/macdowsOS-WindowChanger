"""Measure actual GLFW client and framebuffer sizes on the private desktop."""
import ctypes as c
from ctypes.wintypes import RECT, POINT
from pathlib import Path
import sys
import glfw
from window import api, create, style, send, menu, count, row, red, yellow, green, rect, activate, P, U, I, S

class Context(c.Structure):
    _fields_ = [('size', U), ('abi', U), ('window', P), ('owner', P), ('profile', c.c_size_t)]


get_client = api('GetClientRect', I, P, c.POINTER(RECT))
map_point = api('ClientToScreen', I, P, c.POINTER(POINT))
set_prop = api('SetPropW', I, P, S, P)
message = api('RegisterWindowMessageW', U, S)
state = api('GetMenuState', U, P, U, U)
dpi = api('GetDpiForWindow', U, P)
attr = c.WinDLL('dwmapi').DwmGetWindowAttribute
attr.argtypes = P, U, P, U
gl = c.WinDLL('opengl32')
gl.glClearColor.argtypes = [c.c_float] * 4
gl.glReadPixels.argtypes = [I, I, I, I, U, U, P]
checks, failures = 0, []


def verify(ok, label):
    global checks
    checks += 1
    if not ok:
        failures.append(label)
        print('FAIL', label)


def client(h):
    r, p = RECT(), POINT()
    assert get_client(h, c.byref(r)) and map_point(h, c.byref(p))
    return p.x, p.y, r.right, r.bottom


def render(win):
    glfw.make_context_current(win)
    w, h = glfw.get_framebuffer_size(win)
    gl.glClearColor(.25, .5, .75, 1)
    gl.glClear(0x4000)
    pixel = (c.c_ubyte * 4)()
    for x, y in ((0, 0), (w-1, h-1), (w//2, h//2)):
        gl.glReadPixels(x, y, 1, 1, 0x1908, 0x1401, pixel)
        if any(abs(actual-expected)>1 for actual,expected in zip(pixel, (64,128,191))):
            return False
    glfw.swap_buffers(win)
    return not gl.glGetError()


def sample(label, win, h, original, decorated=True, resize=True):
    glfw.poll_events()
    current = client(h)
    print(label, 'body', current, 'expected', original, 'style', hex(style(h,-16)), 'menu', count(menu(h)))
    verify(current == original, label+' client')
    verify(glfw.get_framebuffer_size(win) == original[2:], label+' framebuffer')
    verify(render(win), label+' OpenGL')
    if not decorated:
        verify(not menu(h) and not style(h,-16)&0xc00000, label+' canvas')
        return
    verify(row(h, [red, yellow, green]), label+' three slots')
    if not menu(h):
        return
    command_state = state(menu(h), green, 0)
    verify(command_state != 0xffffffff and bool(command_state & 3) != resize, label+' maximize permission')
    verify(bool(style(h,-16) & 0x10000) == resize, label+' native maximize permission')
    r = RECT()
    assert attr(h, 9, c.byref(r), 16) == 0
    hit = send(h,0x84,0,(((r.top+r.bottom)//2)<<16) | ((r.left+1)&65535))
    verify((10 <= hit <= 17) == resize, label+' sizing hit '+str(hit))
    centers = [send(h,message('Macdows.WindowStyler.Diagnostics.v1'),16,i)-r.left for i in range(3)]
    print('centers', centers)
    verify(centers == [round(x*dpi(h)/96) for x in (18,38,58)], label+' leading edge')
    box = RECT()
    verify(rect(h,menu(h),3 if count(menu(h))==4 else 2,c.byref(box)) and
           send(h,0x84,0,((box.top+box.bottom)//2<<16)|(((box.left+box.right)//2)&65535))==2,label+' drag')


def run():
    dll = c.WinDLL(str(Path(sys.argv[1]).resolve()))
    attach = dll.MacdowsTitleLayoutAttachV1
    attach.argtypes = [c.POINTER(Context)]
    assert glfw.init(), glfw.get_error()
    print(glfw.get_version_string())
    owner = api('CreateWindowExW',P,U,S,S,U,I,I,I,I,P,P,P,P)(0,'Static','',0,0,0,0,0,None,None,None,None)
    assert owner
    glfw.window_hint(glfw.VISIBLE, False)
    for mode in ('sizing','fixed','late'):
        win, h = create(mode,mode=='sizing',mode!='late')
        start = client(h)
        prior = RECT()
        assert attr(h,9,c.byref(prior),16)==0
        ctx = Context(c.sizeof(Context),0x10000,h,owner,301)
        assert set_prop(h,'Macdows.WindowStyler.Request.v1',owner)
        result = attach(c.byref(ctx))
        verify(not result, mode+' attach '+str(result))
        if result:
            glfw.destroy_window(win)
            continue
        if mode=='late':
            verify(not menu(h), 'initial canvas')
            glfw.set_window_attrib(win,glfw.DECORATED,True)
        sample(mode,win,h,start,resize=mode=='sizing')
        if mode!='late':
            after = RECT()
            assert attr(h,9,c.byref(after),16)==0
            verify(bytes(prior)==bytes(after),mode+' DWM bounds')
        if mode=='sizing':
            glfw.set_window_attrib(win,glfw.RESIZABLE,False)
            sample('to fixed',win,h,start,resize=False)
            glfw.set_window_attrib(win,glfw.DECORATED,False)
            sample('canvas',win,h,start,decorated=False)
            glfw.set_window_attrib(win,glfw.DECORATED,True)
            sample('system',win,h,start,resize=False)
            glfw.set_window_attrib(win,glfw.RESIZABLE,True)
            sample('to sizing',win,h,start)
        glfw.set_window_size(win,720,396)
        target=(*start[:2],720,396)
        sample(mode+' request',win,h,target,resize=mode=='sizing')
        if mode!='sizing':
            activate(h,green)
            verify(not glfw.get_window_attrib(win,glfw.MAXIMIZED) and client(h)==target,mode+' disabled green')
        verify(send(h,message('Macdows.WindowStyler.Detach.v1'),owner,0)==0x4d414357 and not menu(h),mode+' detach')
        verify(client(h)==target and render(win),mode+' handback')
        verify(bool(style(h,-16) & 0x40000)==(mode=='sizing'),mode+' restore sizing style')
        glfw.destroy_window(win)
    api('DestroyWindow',I,P)(owner)
    glfw.terminate()
    print('GLFW checks',checks,'failures',len(failures))
    return bool(failures)


if __name__ == '__main__':
    raise SystemExit(run())
