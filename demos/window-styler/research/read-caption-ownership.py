"""One-shot comparison of native caption geometry and framework ownership.

Pass top-level HWNDs in decimal or hexadecimal. No text, pixels or input
are collected. A DWM rectangle alone does not identify an editable host.
"""
import argparse
import ctypes as c
from ctypes import wintypes as w
import json

user = c.WinDLL("user32", use_last_error=True)
dwm = c.WinDLL("dwmapi", use_last_error=True)
DWMWA_CAPTION_BUTTON_BOUNDS = 5
WM_GETTITLEBARINFOEX = 0x33F


class TitleInfo(c.Structure):
    _fields_ = [('size', w.DWORD), ('bar', w.RECT), ('state', w.DWORD * 6), ('rect', w.RECT * 6)]


def api(lib, name, result, *args):
    fn = getattr(lib, name)
    fn.restype, fn.argtypes = result, args
    return fn


get_attr = api(dwm, 'DwmGetWindowAttribute', c.c_long, w.HWND, w.DWORD, c.c_void_p, w.DWORD)
get_class = api(user, 'GetClassNameW', c.c_int, w.HWND, w.LPWSTR, c.c_int)
get_thread = api(user, 'GetWindowThreadProcessId', w.DWORD, w.HWND, c.POINTER(w.DWORD))
get_prop = api(user, 'GetPropW', w.HANDLE, w.HWND, w.LPCWSTR)
child = api(user, 'FindWindowExW', w.HWND, w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR)
send = api(user, 'SendMessageTimeoutW', c.c_ssize_t, w.HWND, w.UINT, w.WPARAM, c.c_void_p,
           w.UINT, w.UINT, c.POINTER(c.c_size_t))
iconic = api(user, 'IsIconic', w.BOOL, w.HWND)
visible = api(user, 'IsWindowVisible', w.BOOL, w.HWND)
enabled = api(user, 'IsWindowEnabled', w.BOOL, w.HWND)
window_rect = api(user, 'GetWindowRect', w.BOOL, w.HWND, c.POINTER(w.RECT))
style = api(user, 'GetWindowLongW', w.DWORD, w.HWND, c.c_int)


def identity(h):
    name, pid = c.create_unicode_buffer(256), w.DWORD()
    thread = get_thread(h, c.byref(pid))
    if not thread or not get_class(h, name, len(name)):
        raise RuntimeError(f"Window {h} unavailable")
    return dict(hwnd=h, kind=name.value, pid=pid.value, thread=thread)


def dimensions(rect):
    return [rect.right - rect.left, rect.bottom - rect.top]


def read_roles(h, record):
    t = TitleInfo()
    t.size = c.sizeof(t)
    out = c.c_size_t()
    if send(h, WM_GETTITLEBARINFOEX, 0, c.byref(t), 0x23, 500, c.byref(out)):
        record['nativeRoles'] = [{'role': role, 'size': dimensions(t.rect[i]), 'state': hex(t.state[i])}
                                 for i, role in ((2, 'min'), (3, 'max'), (5, 'close'))]
    else:
        record['titleQueryError'] = c.get_last_error()


def describe(h, owner):
    item = identity(h)
    rect = w.RECT()
    item.update(visible=bool(visible(h)), enabled=bool(enabled(h)),
                sameProcess=item['pid'] == owner['pid'], sameThread=item['thread'] == owner['thread'])
    if window_rect(h, c.byref(rect)):
        item['size'] = dimensions(rect)
    if item['kind'] == 'ApplicationFrameTitleBarWindow':
        # The same frame may switch input children on maximize. A hidden
        # input HWND does not establish that its composition surface is gone.
        read_roles(h, item)
        if identity(h) != {key: item[key] for key in ('hwnd', 'kind', 'pid', 'thread')}:
            raise RuntimeError("Title child changed during inspection")
    return item


def native_retirement(record):
    # A toolkit may draw its own controls while USER32 reports no buttons.
    # This verdict is about the native frame only, never the toolkit layout.
    # Legacy captures called this lease 'bound'. A lease alone does not
    # prove that a replacement was arranged or accepted pointer input.
    if not record.get('hasOwnerLease', record.get('bound')) or not record['retired']:
        return 'unclaimed'
    return native_geometry(record)


def native_geometry(record):
    # This separate observation also applies to in-process plugin layouts
    # without a controller lease. Never infer success from a property alone.
    if not record.get('retired'):
        return 'unclaimed'
    if any(item['kind'] == 'ApplicationFrameTitleBarWindow' for item in record.get('children', ())):
        return 'separate-caption'
    if record.get('moreChildren') or record['minimized'] or 'nativeRoles' not in record or 'dwmSize' not in record:
        return 'unknown'
    if any(size < 0 for size in record['dwmSize']):
        return 'unknown'
    if record['dwmSize'][0] > 0 and record['dwmSize'][1] > 0:
        return 'bounds-present'
    if [r['role'] for r in record['nativeRoles']] != ['min', 'max', 'close']:
        return 'unknown'
    if any(r['size'] != [0, 0] or int(r['state'], 16) & 0x8001 != 0x8001 for r in record['nativeRoles']):
        return 'roles-present'
    return 'retired'


def caption_state(h):
    return (get_prop(h, 'Macdows.WindowStyler.OwnerLease.v1'),
            get_prop(h, 'WindowChanger.Caption.Retired.v1'), bool(iconic(h)),
            get_prop(h, 'Macdows.WindowStyler.Inline.v4'))


def inspect(h):
    record = identity(h)
    initial = record.copy()
    state = caption_state(h)
    record.update(minimized=state[2], style=hex(style(h, -16)),
                  hasOwnerLease=bool(state[0]), retired=bool(state[1]), inlineAdapter=state[3] or 0)
    r = w.RECT()
    status = get_attr(h, DWMWA_CAPTION_BUTTON_BOUNDS, c.byref(r), c.sizeof(r))
    record['boundsStatus'] = status
    if status >= 0 and not record['minimized']:
        record['dwmSize'] = dimensions(r)
    read_roles(h, record)
    record['children'] = []
    previous = None
    seen = set()
    for _ in range(32):
        previous = child(h, previous, None, None)
        if not previous:
            break
        if previous in seen:
            raise RuntimeError("Child order changed during inspection")
        seen.add(previous)
        record['children'].append(describe(previous, record))
    else:
        record['moreChildren'] = bool(child(h, previous, None, None))
    record['nativeGeometry'] = native_geometry(record)
    record['nativeRetirement'] = native_retirement(record)
    if identity(h) != initial or caption_state(h) != state:
        raise RuntimeError("Window changed during inspection")
    return record


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('windows', nargs='+', type=lambda value: int(value, 0))
    handles = parser.parse_args().windows
    api(user, 'SetProcessDpiAwarenessContext', w.BOOL, c.c_void_p)(-4)
    print(json.dumps([inspect(h) for h in handles], indent=2))
