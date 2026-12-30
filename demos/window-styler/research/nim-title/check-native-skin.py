"""Exercise an offline test copy. Pixel locations are used only to test the rendered buttons."""
import ctypes as ct
import importlib
import os
from pathlib import Path
import subprocess
import sys
import time
from PIL import Image

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'win32-menu'))
ui = importlib.import_module('check-xui-view')
api = ui.api
P, I, U = api.P, api.I, api.U


def exercise(app, dest, stock=None):
    desktop = api.bind('GetThreadDesktop', P, U)(api.bind('GetCurrentThreadId', U, dll=api.kernel)())
    buf = ct.create_unicode_buffer(160)
    api.check(api.bind('GetUserObjectInformationW', I, P, I, api.W, U, P)(desktop, 2, buf, ct.sizeof(buf), None)
              and buf.value.startswith('WindowChanger-StartupTest-Capture-'), 'private desktop required')
    api.bind('SetProcessDpiAwarenessContext', I, P)(-4)
    dest.mkdir()
    env = dict(os.environ)
    for key in ['USERPROFILE', 'HOME', 'APPDATA', 'LOCALAPPDATA', 'TMP', 'TEMP']:
        env[key] = str(dest)
    child = subprocess.Popen([app], env=env, cwd=app.parent)
    api.bind('WaitForInputIdle', U, P, U)(int(child._handle), 4500)
    time.sleep(1.2)
    h = None
    while h := api.find(None, h, None, None):
        pid = U()
        if api.owner(h, ct.byref(pid)) and pid.value == child.pid and ui.visible(h):
            ui.get_class(h, buf, len(buf))
            if not buf.value.startswith('UAC') and api.style(h,-20) & 0x80000:
                break
    api.check(h, 'missing layered host')

    def capture(stage):
        api.validate(h, child.pid)
        path = dest / (stage + '.png')
        ui.capture_view(h, path)
        with Image.open(path) as view:
            image = view.crop((0, 0, view.width, min(100, view.height)))
        image.save(path)
        pixels = image.get_flattened_data() if hasattr(image, "get_flattened_data") else tuple(image.getdata())
        points = []
        for rgb in [(255,95,87), (255,189,46), (40,200,64)]:
            matches = [(i % image.width, i // image.width) for i, value in enumerate(pixels) if value == rgb]
            api.check(len(matches) >= 20, 'missing lamp ' + str(rgb))
            x, y = zip(*matches)
            points.append(((min(x)+max(x))//2, (min(y)+max(y))//2))
        print(stage, image.width, points, flush=True)
        api.check(points[0][0] < points[1][0] < points[2][0] < image.width//4 and
                  len({y for x,y in points}) == 1, 'leading row')
        return points

    def click(point):
        x, y = point
        api.validate(h, child.pid)
        for msg, flags in ((0x200,0), (0x201,1), (0x202,0)):
            api.check(api.post(h, msg, flags, x | (y << 16)), 'post to fixture')
        time.sleep(.45)

    initial = capture('top')
    if stock:
        # Compare the original glyphs with live nonclient hit testing on the
        # same-size test window. Do not click the old sites or start a drag.
        with Image.open(stock) as old, Image.open(dest/'top.png') as new:
            api.check(old.width == new.width, 'reference size')
            y = initial[0][1]
            bg = old.getpixel((old.width//2, y))
            band = [(x, j) for x in range(3*old.width//4, old.width) for j in range(y-10, y+11)
                    if old.getpixel((x,j)) != bg and new.getpixel((x,j)) == bg]
            groups = []
            for x, j in band:
                if not groups or x > groups[-1][-1][0]+2:
                    groups.append([])
                groups[-1].append((x,j))
            api.check(len(groups)==3, 'three old command glyphs')
        from ctypes import wintypes as wt
        origin = wt.POINT()
        api.check(api.bind('ClientToScreen', I, P, P)(h, ct.byref(origin)), 'client bounds')
        def hit(x, y):
            pt = ((x+origin.x)&0xffff) | (((y+origin.y)&0xffff)<<16)
            result = P()
            api.check(api.send(h, 0x84, 0, pt, 2, 1500, ct.byref(result)), 'hit test')
            return result.value or 0
        original = [hit(*g[len(g)//2]) for g in groups]
        active = [hit(*point) for point in initial]
        print('original sites', original, 'lamps', active, flush=True)
        api.check(original == [2]*3 and active == [1]*3, 'drag vs button handoff')
        api.post(h, 16, 0, 0)
        api.check(child.wait(timeout=5) == 0, 'exit')
        return
    api.post(h, 0x31a, 0, 0)
    time.sleep(.15)
    api.check(capture('theme') == initial, 'theme layout')
    click(initial[2])
    api.check(api.zoomed(h), 'maximize')
    click(capture('maximized')[2])
    api.check(not api.zoomed(h), 'restore')
    click(capture('normal')[1])
    api.check(api.bind('IsIconic', I, P)(h), 'minimize')
    api.post(h, 0x112, 0xf120, 0)
    time.sleep(.4)
    click(capture('returned')[0])
    api.check(child.wait(timeout=5) == 0, 'close')
    print('PASS theme, maximize, restore, minimize, return, close')


if __name__ == '__main__':
    exercise(*(Path(arg).resolve() for arg in sys.argv[1:]))
