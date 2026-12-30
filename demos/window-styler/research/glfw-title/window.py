"""GLFW 3 on the isolated Windows desktop, with the real controller active."""
import ctypes as c
from ctypes.wintypes import RECT
from pathlib import Path
import sys
import traceback

import glfw

u = c.WinDLL('user32', use_last_error=True)
P, U, I, S = c.c_void_p, c.c_uint, c.c_int, c.c_wchar_p


def api(name, result, *args):
    proc = getattr(u, name)
    proc.argtypes, proc.restype = args, result
    return proc


style = api('GetWindowLongW', U, P, I)
set_style = api('SetWindowLongW', I, P, I, U)
set_owner = api('SetWindowLongPtrW', P, P, I, P)
menu = api('GetMenu', P, P)
count = api('GetMenuItemCount', I, P)
item = api('GetMenuItemID', U, P, I)
rect = api('GetMenuItemRect', I, P, P, U, c.POINTER(RECT))
prop = api('GetPropW', P, P, S)
send = api('SendMessageW', c.c_ssize_t, P, U, c.c_size_t, c.c_ssize_t)
red, yellow, green, title = range(0xefa0, 0xefa4)
caption = 0xc00000
mirror = 0x400000
inline = 'Macdows.WindowStyler.Inline.v4'
checks = 0


def check(ok, label):
    global checks
    if not ok:
        raise AssertionError(label)
    checks += 1
    print('ok', label, flush=True)


def row(h, colors):
    # Only the test reads the final positions chosen by the native menu.
    bar = menu(h)
    if not bar or count(bar) != len(colors) + 1:
        return False
    cells = []
    for pos in range(count(bar)):
        r = RECT()
        if not rect(h, bar, pos, c.byref(r)) or r.right <= r.left:
            return False
        cells.append((r.left, r.right, item(bar, pos)))
    cells.sort()
    return ([key for _, _, key in cells] == [*colors, title] and
            all(a[1] <= b[0] for a, b in zip(cells, cells[1:])) and
            style(h, -16) & caption == 0x800000 and prop(h, inline) == 301)


def fixed_row(h):
    get_state = api('GetMenuState', U, P, U, U)
    value = get_state(menu(h), green, 0)
    return row(h, [red, yellow, green]) and value != 0xffffffff and bool(value & 3)


def activate(h, command):
    send(h, 0x211, 0, 0)
    send(h, 0x11f, command | 0x80000000, menu(h))
    send(h, 0x11f, 0xffff0000, 0)
    send(h, 0x212, 0, 0)
    send(h, 0x111, command, 0)
    glfw.poll_events()


def create(label, resizable=True, decorated=True, owner=None):
    glfw.window_hint(glfw.DECORATED, decorated)
    glfw.window_hint(glfw.RESIZABLE, resizable)
    window = glfw.create_window(610, 360, label, None, None)
    if not window:
        raise RuntimeError(glfw.get_error())
    h = glfw.get_win32_window(window)
    if owner:
        set_owner(h, -8, owner)
    before = style(h, -16)
    glfw.show_window(window)
    print(label, 'before', hex(before), 'after', hex(style(h, -16)),
          'ex', hex(style(h, -20)), 'items', count(menu(h)), 'adapter', prop(h, inline), flush=True)
    return window, h


def run():
    print(glfw.get_version_string(), flush=True)
    if not glfw.init():
        raise RuntimeError(glfw.get_error())
    glfw.window_hint(glfw.CLIENT_API, glfw.NO_API)
    glfw.window_hint(glfw.VISIBLE, False)
    late = '--late-decoration' in sys.argv
    main, h = create('Preview', decorated=not late)
    if late:
        check(not menu(h) and not prop(h, inline) and not style(h, -16) & caption,
              'initial canvas retained')
        send(h, 0x31a, 0, 0)
        check(not menu(h) and not prop(h, inline), 'theme does not decorate canvas')
        glfw.set_window_attrib(main, glfw.DECORATED, True)
        print('enabled decorations', hex(style(h, -16)), 'adapter', prop(h, inline), flush=True)
    colors = [red, yellow, green]
    check(row(h, colors), 'first decoration' if late else 'decorated first show')
    events = []
    accepting_close = False

    def veto(window):
        if accepting_close:
            return
        events.append(glfw.get_win32_window(window))
        glfw.set_window_should_close(window, False)

    glfw.set_window_close_callback(main, veto)
    keys = []
    glfw.set_key_callback(main, lambda window, key, sc, action, mods: keys.append((key, action)))
    send(h, 0x100, 0x41, 0x001e0001)
    send(h, 0x101, 0x41, 0xc01e0001)
    check(keys == [(glfw.KEY_A, glfw.PRESS), (glfw.KEY_A, glfw.RELEASE)], 'application key callback')
    glfw.set_window_title(main, 'Updated preview')
    send(h, 0x31a, 0, 0)
    old_ex = style(h, -20)
    set_style(h, -20, old_ex | mirror)
    check(row(h, colors), 'theme and mirrored physical left')
    set_style(h, -20, old_ex)
    activate(h, green)
    check(glfw.get_window_attrib(main, glfw.MAXIMIZED), 'maximize')
    activate(h, green)
    check(not glfw.get_window_attrib(main, glfw.MAXIMIZED) and row(h, colors), 'restore')
    glfw.set_window_attrib(main, glfw.RESIZABLE, False)
    check(fixed_row(h), 'remove maximize permission')
    glfw.set_window_attrib(main, glfw.DECORATED, False)
    check(not menu(h) and not prop(h, inline) and not style(h, -16) & caption, 'release for borderless')
    glfw.set_window_attrib(main, glfw.DECORATED, True)
    check(fixed_row(h), 'restore system decoration')
    glfw.set_window_attrib(main, glfw.RESIZABLE, True)
    check(row(h, colors), 'restore maximize permission')
    child, ch = create('Tool', resizable=False, decorated=not late, owner=h)
    if late:
        check(not menu(ch) and not prop(ch, inline) and row(h, colors), 'owner survives canvas creation')
        glfw.set_window_attrib(child, glfw.DECORATED, True)
    check(fixed_row(ch), 'owned fixed frame')
    glfw.set_window_close_callback(child, veto)
    if late:
        # Keep a pending native menu command across a decoration round trip.
        send(ch, 0x211, 0, 0)
        send(ch, 0x11f, red | 0x80000000, menu(ch))
        send(ch, 0x11f, 0xffff0000, 0)
        send(ch, 0x212, 0, 0)
        glfw.set_window_attrib(child, glfw.DECORATED, False)
        check(not menu(ch) and not prop(ch, inline) and row(h, colors), 'child releases system row alone')
        glfw.set_window_attrib(child, glfw.DECORATED, True)
        send(ch, 0x111, red, 0)
        check(not events and fixed_row(ch), 'discard pending close on redecoration')
    activate(ch, red)
    check(events == [ch] and not glfw.window_should_close(child) and row(h, colors), 'owned close veto')
    # The controller's positive-only probe expects every visible window to
    # have a caption. Use the optional case to inspect an excluded surface.
    if '--canvas' in sys.argv:
        surface, borderless = create('Canvas', decorated=False)
        check(not menu(borderless) and not prop(borderless, inline), 'initially borderless left unchanged')
        glfw.destroy_window(surface)
    activate(h, red)
    check(events == [ch, h] and not glfw.window_should_close(main), 'main close veto')
    accepting_close = True
    # The controller restores both frames and closes the owned window first.
    while not glfw.window_should_close(child):
        glfw.wait_events()
    check(not prop(ch, inline) and not menu(ch) and style(ch, -16) & caption == caption, 'owned handback')
    glfw.destroy_window(child)
    while not glfw.window_should_close(main):
        glfw.wait_events()
    check(not prop(h, inline) and not menu(h) and style(h, -16) & caption == caption, 'controller handback')
    glfw.destroy_window(main)
    print('checks', checks, 'failures 0', flush=True)


if __name__ == '__main__':
    with Path(sys.argv[1]).open('x', encoding='utf-8') as report:
        sys.stdout = sys.stderr = report
        try:
            run()
        except Exception:
            traceback.print_exc()
            sys.exit(1)
        finally:
            glfw.terminate()
