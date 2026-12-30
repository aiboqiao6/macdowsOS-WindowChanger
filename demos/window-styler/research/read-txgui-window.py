"""Run one GF inspection or an explicit, scoped split-title test in a private desktop job."""
import argparse
import ctypes as c
from ctypes import wintypes as w
from pathlib import Path
import json
import shutil
import subprocess
import time

u = c.WinDLL('user32', use_last_error=True)
k = c.WinDLL('kernel32', use_last_error=True)
u.GetThreadDesktop.restype = w.HANDLE
u.GetUserObjectInformationW.argtypes = [w.HANDLE, c.c_int, w.LPVOID, w.DWORD, c.POINTER(w.DWORD)]
callback = c.WINFUNCTYPE(w.BOOL, w.HWND, w.LPARAM)
u.EnumWindows.argtypes = [callback, w.LPARAM]
u.GetWindowThreadProcessId.argtypes = [w.HWND, c.POINTER(w.DWORD)]
u.GetClassNameW.argtypes = [w.HWND, w.LPWSTR, c.c_int]
u.IsWindowVisible.argtypes = [w.HWND]
u.GetWindowLongW.argtypes = [w.HWND, c.c_int]
k.OpenProcess.restype = w.HANDLE
k.QueryFullProcessImageNameW.argtypes = [w.HANDLE, w.DWORD, w.LPWSTR, c.POINTER(w.DWORD)]
k.CloseHandle.argtypes = [w.HANDLE]


def process_path(pid):
    p = k.OpenProcess(0x1000, False, pid)
    if not p:
        return None
    try:
        image = c.create_unicode_buffer(32768)
        size = w.DWORD(len(image))
        if k.QueryFullProcessImageNameW(p, 0, image, c.byref(size)):
            return Path(image.value)
    finally:
        k.CloseHandle(p)


def original_close(report):
    # Only test a declared window command that GF itself hit, never a page
    # button, decoration or the first child of the four-button strip.
    found = []
    def walk(parent):
        children = parent.get('children', [])
        if len(children) == 4 and parent.get('frameworkType') == 'IGFStackPanel':
            roles = {x.get('declaredCaptionIntent'): x for x in children[1:]}
            if set(roles) == {'close-intent', 'minimize-intent', 'maximize-or-restore-intent'}:
                if all(x['visible'] and x['enabled'] and x.get('captionHitIdentity') == x['identity']
                       for x in roles.values()):
                    found.append(roles['close-intent'])
        for child in children:
            walk(child)

    if report.get('treeComplete') and report.get('captionHitProfileVerified') and not report['layoutModified']:
        walk(report['tree'])
    if len(found) != 1:
        raise RuntimeError('no unique, exposed GF close command')
    left, top, right, bottom = found[0]['screenRect']
    return w.POINT((left + right) // 2, (top + bottom) // 2)


def check_close(target, point, folder, adapted):
    # Test input only. This is a new instance in the runner's private job.
    h, pid = target['hwnd'], target['pid']
    u.ScreenToClient.argtypes = [w.HWND, c.POINTER(w.POINT)]
    u.SendMessageTimeoutW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM, w.UINT, w.UINT, w.LPVOID]
    u.SendMessageTimeoutW.restype = w.LPARAM
    u.GetWindow.argtypes = [w.HWND, w.UINT]
    u.GetWindow.restype = w.HWND
    u.IsWindowEnabled.argtypes = [w.HWND]
    u.IsIconic.argtypes = [w.HWND]
    u.ShowWindowAsync.argtypes = [w.HWND, c.c_int]
    current = w.DWORD()
    u.GetWindowThreadProcessId(h, c.byref(current))
    if (current.value != pid or not u.IsWindowEnabled(h) or not u.IsWindowVisible(h) or
            not u.ScreenToClient(h, c.byref(point))):
        raise RuntimeError('expected a live title in the started process')

    def snapshot():
        visible = {}
        @callback
        def append(hwnd, data):
            proc = w.DWORD()
            u.GetWindowThreadProcessId(hwnd, c.byref(proc))
            if proc.value == pid and hwnd != h and u.IsWindowVisible(hwnd):
                name = c.create_unicode_buffer(128)
                u.GetClassNameW(hwnd, name, len(name))
                visible[hwnd] = dict(cls=name.value, owned=u.GetWindow(hwnd, 4) == h)
            return True
        u.EnumWindows(append, 0)
        proc = w.DWORD()
        u.GetWindowThreadProcessId(h, c.byref(proc))
        return dict(alive=bool(process_path(pid)), exists=proc.value == pid,
                    visible=bool(u.IsWindowVisible(h)), enabled=bool(u.IsWindowEnabled(h)),
                    iconic=bool(u.IsIconic(h)), other=visible)

    record = dict(pid=pid, hwnd=h, adapted=adapted, before=snapshot())
    packed = (point.x & 65535) | ((point.y & 65535) << 16)
    for message, buttons in [(0x200, 0), (0x201, 1), (0x202, 0)]:
        if not u.SendMessageTimeoutW(h, message, buttons, packed, 2, 2800, None):
            if message != 0x202:
                raise RuntimeError('could not press verified title button')
            record['releaseTimedOut'] = True
    time.sleep(1.5)
    after = record['after'] = snapshot()
    new = [v for handle, v in after['other'].items() if handle not in record['before']['other']]
    record['appeared'] = new
    if not after['alive']:
        outcome = 'process-exit'
    elif not after['exists']:
        outcome = 'destroyed'
    elif not after['visible']:
        outcome = 'hidden'
    elif after['iconic']:
        outcome = 'minimized'
    elif not after['enabled'] or new:
        outcome = 'other-window'
    else:
        outcome = 'unchanged'
    record['outcome'] = outcome
    if outcome == 'hidden' and after['enabled'] and not new:
        # Restore only this test instance, without activating it or changing
        # the user's tray settings. This is not a notification-area click.
        u.ShowWindowAsync(h, 4)
        time.sleep(.55)
        record['reshown'] = snapshot()
    print('close result', json.dumps(record), flush=True)
    (folder / 'close.json').write_text(json.dumps(record, indent=2)+'\n', encoding='utf-8')
    return record


def controller_check(controller, target, folder, capabilities, close_check, frame_return, mirror, interrupt_check):
    u.GetPropW.argtypes = [w.HWND, w.LPCWSTR]
    u.GetPropW.restype = w.HANDLE
    u.SendMessageW.argtypes = [w.HWND, w.UINT, w.WPARAM, w.LPARAM]
    u.SendMessageW.restype = w.LPARAM
    u.ScreenToClient.argtypes = [w.HWND, c.POINTER(w.POINT)]
    primary = []
    h = target['hwnd']
    test = u.RegisterWindowMessageW('Macdows.WindowChanger.Test.v3')
    diagnostic = u.RegisterWindowMessageW('Macdows.WindowStyler.Diagnostics.v1')

    @callback
    def find(hwnd, data):
        pid = w.DWORD()
        u.GetWindowThreadProcessId(hwnd, c.byref(pid))
        if pid.value == controller.pid and u.GetPropW(hwnd, 'Macdows.WindowChanger.Primary.v3'):
            primary.append(hwnd)
        return True

    u.EnumWindows(find, 0)
    if len(primary) != 1 or u.SendMessageW(primary[0], test, 14, 0) != target['pid']:
        print('missing scoped controller', controller.poll(), primary)
        return 5

    def prop(name):
        return u.GetPropW(h, 'Macdows.WindowStyler.' + name + '.v1') or 0

    def metric(key, button=0):
        return u.SendMessageW(h, diagnostic, key, button)

    def press(role):
        pt = w.POINT(metric(16, role), metric(17, role))
        if not pt.x or not pt.y or not u.ScreenToClient(h, c.byref(pt)):
            return False
        packed = (pt.x & 65535) | ((pt.y & 65535) << 16)
        u.SendMessageW(h, 0x201, 1, packed)
        return packed

    def click(role):
        packed = press(role)
        if not packed:
            return False
        u.SendMessageW(h, 0x202, 0, packed)
        return True

    def interrupted_press():
        class ThreadInfo(c.Structure):
            _fields_ = [('cbSize', w.DWORD), ('flags', w.DWORD), ('active', w.HWND),
                        ('focus', w.HWND), ('capture', w.HWND), ('menu', w.HWND),
                        ('move', w.HWND), ('caret', w.HWND), ('rect', w.RECT)]

        thread = u.GetWindowThreadProcessId(h, None)
        def holds_pointer():
            info = ThreadInfo(c.sizeof(ThreadInfo))
            if not u.GetGUIThreadInfo(thread, c.byref(info)):
                raise c.WinError(c.get_last_error())
            return info.capture == h

        initial = prop('OwnerLease')
        result = {}
        if interrupt_check == 'appearance':
            # Replay the current desktop values only to this new window. Do
            # not change the display or the user's personalization settings.
            color, opaque = w.DWORD(), w.BOOL()
            c.OleDLL('dwmapi').DwmGetColorizationColor(c.byref(color), c.byref(opaque))
            u.GetDC.argtypes = [w.HWND]
            u.GetDC.restype = w.HDC
            dc = u.GetDC(None)
            if not dc:
                raise c.WinError(c.get_last_error())
            try:
                caps = c.WinDLL('gdi32').GetDeviceCaps
                caps.argtypes = [w.HDC, c.c_int]
                bits = caps(dc, 12) * caps(dc, 14)
            finally:
                u.ReleaseDC.argtypes = [w.HWND, w.HDC]
                u.ReleaseDC(None, dc)
            desktop = u.GetSystemMetrics(0) | (u.GetSystemMetrics(1) << 16)
            for name, msg, wp, lp in (('display', 0x007e, bits, desktop),
                                       ('accent', 0x0320, color.value, opaque.value),
                                       ('composition', 0x031e, 0, 0)):
                old = press(2)
                if not old or not holds_pointer() or u.IsZoomed(h) or u.IsIconic(h):
                    raise RuntimeError('normal green capture required')
                u.SendMessageW(h, msg, wp, lp)
                result[name + 'Released'] = not holds_pointer()
                u.SendMessageW(h, 0x202, 0, old)
                result[name + 'Cancelled'] = not u.IsZoomed(h)
                if u.IsZoomed(h):
                    u.SendMessageW(h, 0x112, 0xf120, 0)
                result[name + 'Retained'] = (initial == prop('OwnerLease') and metric(6) == 300 and
                    metric(9) > 0 and metric(7) == metric(12) == metric(15) == 0)
            print('appearance', result, flush=True)
            return result

        if interrupt_check == 'relocate':
            # Move the disposable top-level frame, never the GF controls.
            u.GetWindowRect.argtypes = [w.HWND, c.POINTER(w.RECT)]
            u.SetWindowPos.argtypes = [w.HWND, w.HWND, c.c_int, c.c_int, c.c_int, c.c_int, w.UINT]
            def bounds():
                rect = w.RECT()
                if not u.GetWindowRect(h, c.byref(rect)):
                    raise c.WinError(c.get_last_error())
                return rect.left, rect.top, rect.right - rect.left, rect.bottom - rect.top

            def relocate(x, y):
                if not u.SetWindowPos(h, None, x, y, 0, 0, 0x15):  # no sizing, activation or Z change
                    raise c.WinError(c.get_last_error())
                return bounds()

            x, y, width, height = bounds()
            old = press(2)
            if not old or not holds_pointer() or u.IsZoomed(h) or u.IsIconic(h):
                raise RuntimeError('normal green capture required')
            stationary = bool(u.SetWindowPos(h, None, 0, 0, 0, 0, 0x13) and holds_pointer())
            try:
                moved = relocate(x + 36, y)
                released = not holds_pointer()
            finally:
                restored = relocate(x, y)
            u.SendMessageW(h, 0x202, 0, old)
            zoomed = bool(u.IsZoomed(h))
            result = dict(stationary=stationary, moved=moved == (x + 36, y, width, height),
                          restored=restored == (x, y, width, height), released=released,
                          cancelled=not zoomed, retained=initial == prop('OwnerLease') and
                          metric(6) == 300 and metric(7) == metric(12) == metric(15) == 0)
            print('relocate', result, flush=True)
            if zoomed:
                u.SendMessageW(h, 0x112, 0xf120, 0)
            return result

        for name, begin, end in (
                ('app', (0x1c, 0, k.GetCurrentThreadId()), (0x1c, 1, k.GetCurrentThreadId())),
                ('menu', (0x211, 1, 0), (0x212, 1, 0)),
                ('move', (0x231, 0, 0), (0x232, 0, 0))):
            if u.IsZoomed(h) or u.IsIconic(h) or metric(6) != 300:
                raise RuntimeError('expected the monitored normal window')
            old = press(2)
            if not old or not holds_pointer():
                raise RuntimeError('green did not capture')
            u.SendMessageW(h, *begin)
            released = not holds_pointer()
            u.SendMessageW(h, *end)
            u.SendMessageW(h, 0x202, 0, old)
            zoomed = bool(u.IsZoomed(h))
            print('interrupt', name, 'released', released, 'staleZoom', zoomed, flush=True)
            if zoomed:
                u.SendMessageW(h, 0x112, 0xf120, 0)
            result[name] = (released and not zoomed and initial == prop('OwnerLease') and
                            metric(6) == 300 and metric(7) == metric(12) == metric(15) == 0)
        return result

    def mirror_check():
        u.SetWindowLongW.argtypes = [w.HWND, c.c_int, w.LONG]
        rtl = 0x400000
        initial = prop('OwnerLease')
        def turn(value):
            style = u.GetWindowLongW(h, -20)
            u.SetWindowLongW(h, -20, style | rtl if value else style & ~rtl)
            return bool(u.GetWindowLongW(h, -20) & rtl) == value

        def row():
            slots = [(metric(7, i), metric(9, i)) for i in range(3)]
            return (metric(6) == 300 and prop('OwnerLease') == initial and metric(12) == metric(15) == 0
                    and slots[0][0] == 0 and all(width > 0 for left, width in slots)
                    and all(a + width <= b for (a, width), (b, _) in zip(slots, slots[1:])))

        if u.GetWindowLongW(h, -20) & rtl:
            raise RuntimeError('test requires initial LTR')
        result = {}
        try:
            old = press(2)
            result['turn'] = turn(True) and row()
            result['offsets'] = [metric(7, i) for i in range(3)]
            if old:
                u.SendMessageW(h, 0x202, 0, old)
            result['oldGreenCancelled'] = bool(old and not u.IsZoomed(h))
            u.SendMessageW(h, 0x31a, 0, 0)
            result['theme'] = row()
            result['green'] = (result['theme'] and click(2) and bool(u.IsZoomed(h)) and row()
                               and click(2) and not u.IsZoomed(h) and row())
            if result['green']:
                result['rebuild'] = all(frame_check().values()) and row()
        finally:
            result['originalDirection'] = turn(False) and row()
        return result

    def frame_check():
        class GuiInfo(c.Structure):
            _fields_ = [('size', w.DWORD), ('flags', w.DWORD), ('active', w.HWND), ('focus', w.HWND),
                        ('capture', w.HWND), ('menu', w.HWND), ('move', w.HWND), ('caret', w.HWND),
                        ('rect', w.RECT)]

        def capture():
            info = GuiInfo(c.sizeof(GuiInfo))
            if not u.GetGUIThreadInfo(u.GetWindowThreadProcessId(h, None), c.byref(info)):
                raise c.WinError(c.get_last_error())
            return info.capture

        def identity():
            return tuple(prop(n) for n in ('Owner', 'OwnerLease', 'Adapter', 'AttachTiming'))

        u.SetWindowLongW.argtypes = [w.HWND, c.c_int, w.LONG]
        menu = 0x80000
        initial = identity()
        old = press(2)
        result = {'pressed': bool(old and capture() == h)}
        try:
            u.SetWindowLongW(h, -16, u.GetWindowLongW(h, -16) & ~menu)
            result['suspended'] = not (u.GetWindowLongW(h, -16) & menu) and metric(6) == 0
            result['captureReleased'] = capture() != h
            result['sameRegistration'] = identity() == initial
        finally:
            u.SetWindowLongW(h, -16, u.GetWindowLongW(h, -16) | menu)
        result['returned'] = identity() == initial and metric(6) == 300
        if old:
            u.SendMessageW(h, 0x202, 0, old)
        result['oldGreenCancelled'] = not u.IsZoomed(h)
        result['inline'] = (result['returned'] and metric(7) == metric(12) == metric(15) == 0
                            and metric(9) > 0)
        return result

    def style_check():
        u.SetWindowLongW.argtypes = [w.HWND, c.c_int, w.LONG]
        minimize, maximize = 0x20000, 0x10000
        both = minimize | maximize
        previous = u.GetWindowLongW(h, -16) & both
        initial_owner = prop('Owner')
        slots = [(metric(7, i), metric(9, i)) for i in range(3)]
        def allow(mask):
            style = u.GetWindowLongW(h, -16)
            u.SetWindowLongW(h, -16, (style & ~both) | mask)
            return (u.GetWindowLongW(h, -16) & both == mask and
                    initial_owner == prop('Owner') and metric(6) == 300 and
                    metric(12) == metric(15) == 0 and slots == [(metric(7, i), metric(9, i)) for i in range(3)])
        result = {}
        try:
            point = press(2)
            result['styleRoundTrip'] = bool(point and allow(minimize) and allow(both))
            if point:
                u.SendMessageW(h, 0x202, 0, point)
            result['oldGreenCancelled'] = not u.IsZoomed(h)
            result['yellowBlocked'] = allow(maximize) and click(1) and not u.IsIconic(h)
            result['greenIndependent'] = (result['yellowBlocked'] and click(2) and bool(u.IsZoomed(h)) and
                                          click(2) and not u.IsZoomed(h))
            result['greenBlocked'] = allow(minimize) and click(2) and not u.IsZoomed(h)
            result['yellowIndependent'] = result['greenBlocked'] and click(1) and bool(u.IsIconic(h))
        finally:
            if u.IsIconic(h) or u.IsZoomed(h):
                u.SendMessageW(h, 0x112, 0xf120, 0)
            result['originalStyle'] = allow(previous)
        return result

    record = dict(pid=target['pid'], adapter=prop('Adapter'), timing=prop('AttachTiming'),
                  synchronous=bool(prop('Startup.Synchronous')), owner=bool(prop('Owner')), lease=bool(prop('OwnerLease')))
    record['watch'] = {str(key): u.SendMessageW(primary[0], test, key, 0)
                       for key in (6, 8, 11, 13, 22, 23, 24, 25)}
    print('registration', record, flush=True)
    active = record['adapter'] == 300 and record['owner'] and record['lease'] and metric(6) == 300
    if active:
        record.update(left=metric(7), width=metric(9), paints=metric(1), visibleOriginals=metric(12),
                      enabledOriginals=metric(15))
        if close_check:
            return controller_close(controller, primary[0], test, target, record, folder, metric, prop)
        if interrupt_check:
            record['interrupt'] = interrupted_press()
            active = all(record['interrupt'].values())
        if capabilities:
            record['capabilities'] = style_check()
            active = all(record['capabilities'].values())
        if mirror:
            record['mirror'] = mirror_check()
            active = all(record['mirror'].values())
        if frame_return:
            record['frameReturn'] = frame_check()
            active = all(record['frameReturn'].values())
        record['maximize'] = active and click(2) and bool(u.IsZoomed(h))
        record['restore'] = record['maximize'] and click(2) and not u.IsZoomed(h)
        record['minimize'] = record['restore'] and click(1) and bool(u.IsIconic(h))
        if u.IsIconic(h) or u.IsZoomed(h):
            u.SendMessageW(h, 0x112, 0xf120, 0)
        record['resumed'] = not u.IsZoomed(h) and not u.IsIconic(h) and metric(6) == 300 and metric(9) > 0
        active = (active and record['left'] == record['visibleOriginals'] == record['enabledOriginals'] == 0
                  and record['width'] > 0 and record['paints'] >= 3 and record['minimize'] and record['resumed'])
    u.PostMessageW(primary[0], test, 9, 0)
    record['controllerExit'] = controller.wait(timeout=8)
    record['released'] = bool(u.IsWindow(h)) and not any(prop(n) for n in ('Owner', 'OwnerLease', 'Adapter'))
    record['passed'] = bool(active and record['released'] and record['controllerExit'] == 0)
    print(json.dumps(record), flush=True)
    (folder / 'controller.json').write_text(json.dumps(record, indent=2)+'\n', encoding='utf-8')
    return 0 if record['passed'] else 6


def controller_close(controller, primary, test, target, record, folder, metric, prop):
    if (not record['width'] or not record['paints'] or record['left'] or
            record['visibleOriginals'] or record['enabledOriginals']):
        raise RuntimeError('title is not ready')
    result = check_close(target, w.POINT(metric(16), metric(17)), folder, True)
    active = result['outcome'] != 'unchanged'
    if 'reshown' in result:
        record['resumed'] = (result['reshown']['visible'] and result['reshown']['enabled'] and
                             metric(6) == 300 and metric(7) == metric(12) == metric(15) == 0 and metric(9) > 0)
        active &= record['resumed']
    if controller.poll() is None:
        u.PostMessageW(primary, test, 9, 0)
    record['controllerExit'] = controller.wait(timeout=8)
    record['released'] = not any(prop(n) for n in ('Owner', 'OwnerLease', 'Adapter'))
    record['passed'] = bool(active and record['released'] and record['controllerExit'] == 0)
    print(json.dumps(record), flush=True)
    (folder / 'controller.json').write_text(json.dumps(record, indent=2)+'\n', encoding='utf-8')
    return 0 if record['passed'] else 6


def launch_watched(app, reader):
    # Start the test controller first, with exactly one newly allocated PID.
    # The runner owns both processes and the primary thread handle stays local.
    import _winapi
    from types import SimpleNamespace
    launch = subprocess.STARTUPINFO()
    process, thread, pid, _ = _winapi.CreateProcess(str(app), subprocess.list2cmdline([str(app)]),
        None, None, False, 0x4, None, str(app.parent), launch)  # CREATE_SUSPENDED
    try:
        controller = subprocess.Popen([str(reader), '--background', '--verify-startup', '--scope-pid',
                                       str(pid), '--test-mode', 'gf-split-' + str(pid)])
        test = u.RegisterWindowMessageW('Macdows.WindowChanger.Test.v3')
        ready = []
        u.GetPropW.argtypes = [w.HWND, w.LPCWSTR]
        u.GetPropW.restype = w.HANDLE

        @callback
        def find(hwnd, data):
            parent = w.DWORD()
            u.GetWindowThreadProcessId(hwnd, c.byref(parent))
            if (parent.value == controller.pid and u.GetPropW(hwnd, 'Macdows.WindowChanger.Primary.v3')
                    and u.SendMessageW(hwnd, test, 14, 0) == pid and u.SendMessageW(hwnd, test, 22, 0)):
                ready.append(hwnd)
            return True

        until = time.monotonic() + 6
        while not ready and controller.poll() is None and time.monotonic() < until:
            u.EnumWindows(find, 0)
            if not ready:
                time.sleep(0.05)
        if not ready:
            raise RuntimeError('startup controller not ready')
        k.ResumeThread.argtypes = [w.HANDLE]
        k.ResumeThread.restype = w.DWORD
        print('watch ready before first thread', pid, flush=True)
        if k.ResumeThread(thread) != 1:
            raise RuntimeError('primary thread resume failed')
    finally:
        _winapi.CloseHandle(thread)
        _winapi.CloseHandle(process)
    return SimpleNamespace(pid=pid, poll=lambda: None if process_path(pid) else 'exited'), controller


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for arg in ('program', 'reader', 'output'):
        parser.add_argument(arg, type=Path)
    parser.add_argument('--startup-seconds', type=int, default=8, choices=range(1, 21))
    parser.add_argument('--split-transaction', action='store_true',
                        help='Use TxGuiSplitHost for one native layout handoff and rollback')
    parser.add_argument('--controller', action='store_true',
                        help='Run ControllerTestHost scoped to the newly started process')
    parser.add_argument('--existing', action='store_true', help='Start controller after window creation')
    parser.add_argument('--capabilities', action='store_true', help='Check temporary native style changes')
    parser.add_argument('--mirror', action='store_true', help='Check a live GF header across layout direction changes')
    parser.add_argument('--frame-return', action='store_true', help='Withdraw and restore WS_SYSMENU during a press')
    parser.add_argument('--interrupt-check', nargs='?', const='events', choices=('events', 'relocate', 'appearance'),
                        help='Interrupt a green press with host events, a window move or display and accent messages')
    parser.add_argument('--close-check', action='store_true', help='Compare original or adapted close in a new instance')
    args = parser.parse_args()
    if args.interrupt_check and (not args.controller or args.existing or args.frame_return or
                                 args.mirror or args.capabilities or args.close_check):
        parser.error('--interrupt-check requires a dedicated --controller startup run')
    if (args.frame_return or args.mirror) and (not args.controller or args.existing or args.close_check
                                             or args.capabilities or (args.frame_return and args.mirror)):
        parser.error('--frame-return and --mirror each require a dedicated --controller startup run')
    if args.close_check and (args.split_transaction or args.capabilities or args.existing):
        parser.error('close comparison requires a new instance and its own run')
    if args.capabilities and not args.controller:
        parser.error('--capabilities needs --controller')
    if args.existing and not args.controller:
        parser.error('--existing needs --controller')
    u.SetProcessDpiAwarenessContext(c.c_void_p(-4))
    desktop = u.GetThreadDesktop(k.GetCurrentThreadId())
    name = c.create_unicode_buffer(160)
    length = w.DWORD()
    if not (u.GetUserObjectInformationW(desktop, 2, name, c.sizeof(name), c.byref(length)) and
            name.value.startswith('WindowChanger-StartupTest-Capture-')):
        raise RuntimeError('run on a private startup desktop')
    folder = args.output.resolve()
    folder.mkdir(parents=True, exist_ok=False)
    app = args.program.resolve(strict=True)
    reader = args.reader.resolve(strict=True)
    if args.split_transaction != (reader.name.lower() == 'txguisplithost.exe'):
        parser.error('the split host requires --split-transaction and vice versa')
    if args.controller != (reader.name.lower() == 'controllertesthost.exe'):
        parser.error('the scoped controller requires --controller and vice versa')
    if args.controller and not args.existing:
        started, controller = launch_watched(app, reader)
    else:
        started = subprocess.Popen([str(app)], cwd=app.parent, stdin=subprocess.DEVNULL,
                                   stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    print('created', started.pid, 'private desktop', name.value, flush=True)
    if args.existing:
        time.sleep(args.startup_seconds)
        controller = subprocess.Popen([str(reader), '--background', '--verify-startup', '--scope-pid',
                                       str(started.pid), '--test-mode', 'gf-split-' + str(started.pid)])
    # One bounded startup observation. No watcher in the installed application.
    time.sleep(3 if args.existing else args.startup_seconds)
    windows = []

    @callback
    def record(hwnd, data):
        pid = w.DWORD()
        u.GetWindowThreadProcessId(hwnd, c.byref(pid))
        if not u.IsWindowVisible(hwnd) or process_path(pid.value) != app:
            return True
        cls = c.create_unicode_buffer(128)
        u.GetClassNameW(hwnd, cls, len(cls))
        style = u.GetWindowLongW(hwnd, -16) & 0xffffffff
        windows.append(dict(pid=pid.value, hwnd=hwnd, windowClass=cls.value, style=hex(style)))
        return True

    if not u.EnumWindows(record, 0):
        raise c.WinError(c.get_last_error())
    print('launcher exit', started.poll(), 'visible windows', windows, flush=True)
    (folder / 'windows.json').write_text(json.dumps(windows, indent=2)+'\n', encoding='utf-8')
    candidates = [x for x in windows if x['windowClass'] == 'TXGuiFoundation'
                  and int(x['style'], 16) & 0xb0000 == 0xb0000]
    if len(candidates) != 1:
        return 2
    target = candidates[0]
    if (args.interrupt_check or args.close_check or args.frame_return or args.mirror) and target['pid'] != started.pid:
        raise RuntimeError('test requires the newly started PID')
    if args.controller:
        return controller_check(controller, target, folder, args.capabilities, args.close_check,
                                args.frame_return, args.mirror, args.interrupt_check)
    stamp = time.time_ns()
    run = subprocess.run([str(reader), str(target['hwnd'])], timeout=15)
    if args.split_transaction:
        report = reader.parent / ('txgui-split-%s.json' % target['pid'])
        if not report.exists() or report.stat().st_mtime_ns < stamp:
            print('No new transaction report, child status', started.poll(), 'host status', run.returncode)
            return run.returncode or 3
        shutil.copyfile(report, folder / 'transaction.json')
        outcome = json.loads(report.read_text(encoding='utf-8-sig'))
        return run.returncode or (0 if outcome['passed'] and started.poll() is None else 4)
    tree = reader.parent / ('txgui-readonly-%s.json' % target['pid'])
    if tree.exists() and tree.stat().st_mtime_ns >= stamp:
        shutil.copyfile(tree, folder / 'tree.json')
        report = json.loads(tree.read_text(encoding='utf-8-sig'))
        print('nodes', report.get('nodes'), 'complete', report.get('treeComplete'), 'result', report.get('hresult'))
        if args.close_check and not run.returncode and report.get('pid') == started.pid:
            result = check_close(target, original_close(report), folder, False)
            return 0 if result['outcome'] != 'unchanged' else 6
    return run.returncode or (7 if args.close_check else 0)


if __name__ == '__main__':
    raise SystemExit(main())
