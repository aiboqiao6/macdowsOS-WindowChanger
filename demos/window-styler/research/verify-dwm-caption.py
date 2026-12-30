"""Verify DWM border composition on a temporary, owned caption host (x64)."""
import argparse
import ctypes as c
from ctypes import wintypes as w
from pathlib import Path

user, dwm, gdi = (c.WinDLL(name, use_last_error=True) for name in ("user32", "dwmapi", "gdi32"))
HWND, DWORD, PTR = w.HWND, w.DWORD, c.c_void_p
BORDER, EXTENDED_BOUNDS, NO_ANIMATION, CAPTION_BOUNDS = 34, 9, 3, 5


def api(lib, name, result, *args):
    fn = getattr(lib, name)
    fn.restype, fn.argtypes = result, args
    return fn


create = api(user, "CreateWindowExW", HWND, DWORD, w.LPCWSTR, w.LPCWSTR, DWORD,
             c.c_int, c.c_int, c.c_int, c.c_int, HWND, PTR, PTR, PTR)
write = api(dwm, "DwmSetWindowAttribute", c.c_long, HWND, DWORD, PTR, DWORD)
read = api(dwm, "DwmGetWindowAttribute", c.c_long, HWND, DWORD, PTR, DWORD)
get_dc = api(user, "GetDC", w.HDC, HWND)
release_dc = api(user, "ReleaseDC", c.c_int, HWND, w.HDC)
pixel = api(gdi, "GetPixel", DWORD, w.HDC, c.c_int, c.c_int)


def sample(window, label):
    bounds = w.RECT()
    for _ in range(3):
        if dwm.DwmFlush() < 0:
            raise RuntimeError("DWM unavailable")
    if read(window, EXTENDED_BOUNDS, c.byref(bounds), c.sizeof(bounds)) < 0:
        raise RuntimeError("No compositor frame")
    x = bounds.left
    y = (bounds.top + bounds.bottom) // 2
    if api(user, "WindowFromPoint", HWND, w.POINT)(w.POINT(x, y)) != window:
        raise RuntimeError("Owned frame is obscured")
    dc = get_dc(None)
    try:
        colors = [pixel(dc, x + dx, y) for dx in range(4)]
    finally:
        release_dc(None, dc)
    print(label, " ".join(f"{value:08x}" for value in colors))
    return colors


def automatic(frame):
    # This process never loads the host toolkit or asks an adapter to attach.
    prop = api(user, "GetPropW", PTR, HWND, w.LPCWSTR)
    def state(key):
        return prop(frame, "Macdows.WindowStyler." + key)
    menu = api(user, "GetMenu", PTR, HWND)
    item = api(user, "GetMenuItemRect", w.BOOL, HWND, PTR, w.UINT, PTR)
    style = api(user, "GetWindowLongW", w.LONG, HWND, c.c_int)
    send = api(user, "SendMessageW", c.c_ssize_t, HWND, w.UINT, w.WPARAM, w.LPARAM)
    show = api(user, "ShowWindow", w.BOOL, HWND, c.c_int)
    write(frame, NO_ANIMATION, c.byref(DWORD(1)), 4)
    show(frame, 4)
    synchronous = bool(state("Startup.Synchronous.v1"))
    first_show = bool(menu(frame) and state("OwnerLease.v1"))
    api(user, "UpdateWindow", w.BOOL, HWND)(frame)
    import time
    deadline = time.monotonic() + 3
    msg = w.MSG()
    while not state("OwnerLease.v1") and time.monotonic() < deadline:
        while user.PeekMessageW(c.byref(msg), None, 0, 0, 1):
            user.TranslateMessage(c.byref(msg))
            user.DispatchMessageW(c.byref(msg))
        time.sleep(.01)
    held = bool(state("Caption.Border.v1"))
    print("first_show", first_show, "startup", synchronous, "adapter", state("Adapter.v1"),
          "border", held, "inline", state("Inline.v4"), "menu", bool(menu(frame)))
    if not (state("OwnerLease.v1") and state("Adapter.v1") == 301 and menu(frame)
            and held and (style(frame, -16) & 0xc00000) == 0x800000):
        raise RuntimeError("Native frame was not automatically replaced")
    slots = [w.RECT() for _ in range(4)]
    for index, rect in enumerate(slots):
        if not item(frame, menu(frame), index, c.byref(rect)):
            raise RuntimeError("No menu item for a caption slot")
        hit = send(frame, 0x84, 0, ((rect.left+rect.right)//2 & 65535) |
                   (((rect.top+rect.bottom)//2 & 65535) << 16))
        if hit != (5 if index < 3 else 2):
            raise RuntimeError(f"Wrong hit on item {index}: {hit}")
    if any(a.right > b.left or a.left >= a.right for a,b in zip(slots,slots[1:])):
        raise RuntimeError("Invalid leading slot order")
    print("menu slots", [(r.left, r.right) for r in slots])
    sample(frame, "automatic")
    for name, message in (("theme", 0x31A), ("accent", 0x320), ("activation", 0x06)):
        if write(frame, BORDER, c.byref(DWORD(0x3311ee)), 4) < 0:
            raise RuntimeError("Could not simulate host border update")
        send(frame, message, 0, 0)
        if 0x3311ee not in sample(frame, "automatic-" + name):
            raise RuntimeError(f"Host border missing after {name}")
    print("PASS automatic desktop binding, menu lights, caption drag and DWM refresh")


def main(library, compact=False):
    api(user, "SetThreadDpiAwarenessContext", PTR, PTR)(-4)
    class WindowClass(c.Structure):
        _fields_ = [("style", DWORD), ("proc", PTR), ("classExtra", c.c_int), ("windowExtra", c.c_int),
                    ("instance", PTR), ("icon", PTR), ("cursor", PTR), ("background", PTR),
                    ("menu", w.LPCWSTR), ("name", w.LPCWSTR)]
    instance = api(c.WinDLL("kernel32"), "GetModuleHandleW", PTR, w.LPCWSTR)(None)
    cursor = api(user, "LoadCursorW", PTR, PTR, PTR)(None, 32512)
    cls = WindowClass(style=3 if library is None and not compact else 0, cursor=cursor, proc=c.cast(user.DefWindowProcW, PTR), instance=instance,
                      background=6, name="WindowChangerCompositionTest")
    if not api(user, "RegisterClassW", w.WORD, PTR)(c.byref(cls)):
        raise c.WinError(c.get_last_error())
    frame = create(8, cls.name, "WindowChanger DWM check", 0x2cf0000 if compact else 0xcf0000,
                   80, 80, 460, 260, None, None, instance, None)
    if not frame:
        raise c.WinError(c.get_last_error())
    try:
        if compact and not create(0, "EDIT", "", 0x50200004, 0, 0, 400, 160, frame, None, instance, None):
            raise c.WinError(c.get_last_error())
        if library is None:
            return automatic(frame)
        host = c.WinDLL(str(library.resolve(strict=True)))
        mount = api(host, "CaptionMount", w.BOOL, HWND, HWND, HWND)
        detach = api(host, "CaptionReturn", None, HWND, HWND, HWND)
        routed = api(host, "CaptionSetWindowAttribute", c.c_long, HWND, DWORD, PTR, DWORD)
        child = create(0, "STATIC", "", 0x50000000, 0, 0, 430, 200, frame, None, None, None)
        row = create(0, "STATIC", "", 0x50000000, 0, 0, 430, 32, child, None, None, None)
        first, last = DWORD(0x3311ee), DWORD(0x33ee11)
        write(frame, NO_ANIMATION, c.byref(DWORD(1)), 4)
        if routed(frame, BORDER, c.byref(first), 4) < 0:
            raise RuntimeError("Cannot set baseline border")
        api(user, "ShowWindow", w.BOOL, HWND, c.c_int)(frame, 4)
        api(user, "UpdateWindow", w.BOOL, HWND)(frame)
        before = sample(frame, "before")
        if not mount(frame, child, row):
            raise RuntimeError("CaptionMount failed")
        mounted = sample(frame, "mounted")
        query = api(host, "CaptionGetWindowAttribute", c.c_long, HWND, DWORD, PTR, DWORD)
        def check_bounds(active):
            native, routed = w.RECT(), w.RECT(1, 2, 3, 4)
            size = c.sizeof(native)
            system = read(frame, CAPTION_BOUNDS, c.byref(native), size)
            result = query(frame, CAPTION_BOUNDS, c.byref(routed), size)
            if active:
                if result != 0 or any(bytes(routed)):
                    raise RuntimeError("Stale native caption bounds during ownership")
            elif result != system or (result >= 0 and bytes(routed) != bytes(native)):
                raise RuntimeError("Native bounds did not return on detach")
            print("caption-bounds", "owned" if active else "released",
                  routed.left, routed.top, routed.right, routed.bottom)
        check_bounds(True)
        requested = DWORD()
        if query(frame, BORDER, c.byref(requested), 4) < 0 or requested.value != first.value:
            raise RuntimeError("Lost the host border set before attachment")
        detach(frame, child, row)
        check_bounds(False)
        if first.value not in sample(frame, "initial-return"):
            raise RuntimeError("Pre-attachment color did not return")
        if not mount(frame, child, row) or sample(frame, "remounted") != mounted:
            raise RuntimeError("Caption remount changed the border")
        check_bounds(True)
        if routed(frame, BORDER, c.byref(last), 4) < 0:
            raise RuntimeError("Routing failed")
        during = sample(frame, "intercepted")
        # Simulate an unmodified toolkit which writes directly on theme changes.
        if write(frame, BORDER, c.byref(first), 4) < 0:
            raise RuntimeError("Cannot simulate direct host refresh")
        api(user, "SendMessageW", c.c_ssize_t, HWND, w.UINT, w.WPARAM, w.LPARAM)(frame, 0x31A, 0, 0)
        refreshed = sample(frame, "theme")
        if first.value not in refreshed:
            raise RuntimeError("Theme refresh lost the direct host color")
        detach(frame, child, row)
        after = sample(frame, "detached")
        check_bounds(False)
        if first.value not in before or first.value not in after:
            raise RuntimeError("Direct host color lost on detach")
        if first.value not in mounted or last.value not in during:
            raise RuntimeError("Host border hidden during ownership")
        print("PASS active desktop, composed border preserved, direct and routed writes visible")
    finally:
        api(user, "DestroyWindow", w.BOOL, HWND)(frame)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("library", type=Path, nargs="?", help="Omit for desktop automatic mode")
    parser.add_argument("--compact", action="store_true", help="Check a menu-less multiline editor")
    args = parser.parse_args()
    if args.compact and args.library:
        parser.error("--compact requires automatic mode")
    main(args.library, args.compact)
