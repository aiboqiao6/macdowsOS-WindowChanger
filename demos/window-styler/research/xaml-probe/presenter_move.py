"""Private desktop only. Read native bounds for test input, never for title layout."""
import ctypes as ct
from ctypes.wintypes import POINT, RECT
import json
import time

P, U, I = ct.c_void_p, ct.c_uint, ct.c_int


class ThreadInfo(ct.Structure):
    _fields_ = [('size', U), ('flags', U), ('active', P), ('focus', P), ('capture', P),
                ('menu', P), ('moving', P), ('caret', P), ('rect', RECT)]


def exercise(frame, tid, api, check, run, stage):
    get = api('GetWindow', P, P, U)
    style = api('GetWindowLongW', I, P, I)
    query = api('GetGUIThreadInfo', I, U, P)
    rect = api('GetWindowRect', I, P, P)
    post = api('PostMessageW', I, P, U, P, P)
    send = api('SendMessageTimeoutW', P, P, U, P, P, U, U, ct.POINTER(P))
    zoom = api('IsZoomed', I, P)

    def bounds(h):
        r = RECT()
        check(rect(h, ct.byref(r)), 'missing window')
        return r.left, r.top, r.right, r.bottom

    def info():
        state = ThreadInfo()
        state.size = ct.sizeof(state)
        check(query(tid, ct.byref(state)), 'thread info')
        return state

    def wait(test, reason):
        deadline = time.monotonic() + 1.5
        while time.monotonic() < deadline:
            if test():
                return
            time.sleep(.015)
        raise RuntimeError(reason)

    def pack(x, y):
        return (x & 65535) | ((y & 65535) << 16)

    def grip():
        matches = []
        child = get(frame, 5)
        while child:
            if style(child, -20) & 0x280000 == 0x280000:
                matches.append(child)
            child = get(child, 2)
        check(len(matches) == 1, 'unexpected drag surface')
        drag = matches[0]
        l, t, r, b = bounds(drag)
        check(l < r and t < b, 'missing drag region')
        pt = pack((l+r)//2, (t+b)//2)
        hit = P()
        check(send(drag, 0x84, None, pt, 2, 1000, ct.byref(hit)) and hit.value == 2,
              f'original drag hit {hit.value}')
        return drag, pt

    def restore():
        if zoom(frame):
            check(post(frame, 0x112, 0xf120, 0), 'restore after snap')
            wait(lambda: not zoom(frame), 'restore failed')
            time.sleep(.25)
    restore()
    for maximized in (True, False):
        drag, pt = grip()
        check(post(drag, 0xa3, 2, pt), 'caption double click')
        wait(lambda: bool(zoom(frame)) == maximized, 'caption double click ignored')
        time.sleep(.25)
    print('double click maximize and restore passed', flush=True)
    from ctypes.wintypes import MSG
    callback = ct.WINFUNCTYPE(None, P, U, P, I, I, U, U)
    events = []
    @callback
    def receive(hook, event, hwnd, obj, child, thread, tick):
        if hwnd == frame:
            events.append(event)
    hook = api('SetWinEventHook', P, U, U, P, callback, U, U, U)(10, 11, None, receive, 0, tid, 0)
    check(hook, 'move observer')

    def pump(seconds):
        msg = MSG()
        peek = api('PeekMessageW', I, P, P, U, U, U)
        dispatch = api('DispatchMessageW', P, P)
        until = time.monotonic() + seconds
        while time.monotonic() < until:
            while peek(ct.byref(msg), None, 0, 0, 1):
                dispatch(ct.byref(msg))
            time.sleep(.01)

    drag, pt = grip()
    start = bounds(frame)
    point = POINT(ct.c_short(pt).value, ct.c_short(pt >> 16).value)
    check(api('ScreenToClient', I, P, P)(frame, ct.byref(point)), 'test point conversion')
    dest = pack(point.x + 32, point.y + 18)
    try:
        check(post(drag, 0xa1, 2, pt), 'caption press')
        try:
            pump(.08)
            check(post(frame, 0x200, 1, dest), 'mouse move')
            pump(.22)
            moving = info().moving == frame
        finally:
            post(frame, 0x202, 0, dest)
            post(drag, 0xa2, 2, pt)
        pump(.2)
        wait(lambda: not info().moving, 'move did not finish')
        end = bounds(frame)
        result = dict(start=start, end=end, systemMove=moving, moveEvents=events.copy(),
                      hit='HTCAPTION', doubleClickRestore=True)
        # Exercise the system Move command separately from the simulated press.
        # Send only window messages to this private instance, never global input.
        events.clear()
        check(post(frame, 0x112, 0xf010, 0), 'system move request')
        try:
            pump(.2)
            result['commandMove'] = info().moving == frame
            if result['commandMove']:
                check(post(frame, 0x200, 1, dest), 'move in system loop')
                pump(.15)
        finally:
            post(frame, 0x202, 0, dest)
            post(frame, 0x1f, 0, 0)
        pump(.25)
        wait(lambda: not info().moving, 'system move did not finish')
        result.update(commandEvents=events.copy(), commandEnd=bounds(frame))
        result['snapped'] = bool(zoom(frame))
        restore()
        print(stage, result, flush=True)
        (run / (stage+'.json')).write_text(json.dumps(result, indent=2), encoding='utf8')
        check(result['commandMove'] and result['commandEvents'] == [10, 11],
              'missing system move loop or start/end events')
        check(result['commandEnd'] != result['end'], 'system move produced no displacement')
        if stage == 'released':
            previous = json.loads((run / 'attached.json').read_text())
            for key in ('systemMove','commandMove','moveEvents','commandEvents'):
                check(result[key] == previous[key], 'different input route: ' + key)
            for key in ('end','commandEnd'):
                check((result[key] == result['start']) == (previous[key] == previous['start']),
                      'different movement: ' + key)
    finally:
        api('UnhookWinEvent', I, P)(hook)
