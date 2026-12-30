"""Check the installed x64 DuiLib split title or layered notice on a private desktop."""
import ctypes as ct
from ctypes import wintypes as wt
import hashlib
import importlib
import os
from pathlib import Path
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "win32-mdi"))
api = importlib.import_module("observe-document")
from startup_menu import Startup

P, U, I, W = api.P, api.U, api.I, api.W
bind, check = api.bind, api.check
visible = bind("IsWindowVisible", I, P)
register = bind("RegisterWindowMessageW", U, W)
client_point = bind("ScreenToClient", I, P, ct.POINTER(wt.POINT))


def main(binary, dest, existing=False, notice=False, mirror=False, colors=False, relocate=False, pages=False):
    desktop = ct.create_unicode_buffer(256)
    desk = bind("GetThreadDesktop", P, U)(bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(bind("GetUserObjectInformationW", I, P, I, W, U, P)(desk, 2, desktop, ct.sizeof(desktop), None)
          and desktop.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    bind("SetThreadDpiAwarenessContext", P, P)(-4)
    folder = Path(os.environ["ProgramFiles"]) / "Huawei/HMS Core"
    app = folder / ("HMSCoreNotice.exe" if notice else "HMSCoreSettings.exe")
    expected = ("9adc09eb1db26063318fca355ac20f5584b2d487c2dbc6b547a0f9ecad4e37f9" if notice else
                "323c22fc197a70900d528ffccf6a36e673126cc82a3b4da4dc8eca6cb67d97b8")
    check(hashlib.sha256(app.read_bytes()).hexdigest() == expected, "sample changed")
    test = Startup(api, dest, binary)
    try:
        if not existing:
            test.start()
        child = subprocess.Popen([app], cwd=app.parent, env=dict(os.environ, __COMPAT_LAYER="RunAsInvoker"))
        try:
            time.sleep(1.3)
            if notice:
                deadline = time.monotonic() + 15
                while True:
                    hwnd = api.find(None, None, "FrameworkView", None)
                    if (hwnd and api.style(hwnd, -20) & 0x80000) or child.poll() is not None or time.monotonic() >= deadline:
                        break
                    time.sleep(.15)
                api.validate(hwnd, child.pid)
                style = api.style(hwnd, -20)
                test.record("notice", hwnd=hwnd, exStyle=style, visible=bool(visible(hwnd)),
                            exitCode=child.poll(), attempts=test.metric(11))
                check(style & 0x80000, "layered notice expected")
                if not visible(hwnd):
                    # The notice host can wait for a service request. Show
                    # only our own window without activating it or sending IPC.
                    check(bind("ShowWindowAsync", I, P, I)(hwnd, 4), "show notice")
                    time.sleep(.5)
                    test.record("explicit-show", visible=bool(visible(hwnd)), attempts=test.metric(11))
            else:
                hwnd = api.find(None, None, "FrameworkView", None)
            api.validate(hwnd, child.pid)
            diag = register("Macdows.WindowStyler.Diagnostics.v1")

            def prop(key):
                return test.prop(hwnd, "Macdows.WindowStyler." + key + ".v1")

            def send(msg, w=0, l=0):
                api.validate(hwnd, child.pid)
                reply = P()
                check(api.send(hwnd, msg, w, l, 2, 2500, ct.byref(reply)), f"message {msg} timeout")
                return reply.value or 0

            notice_edge = None
            def point(stage):
                nonlocal notice_edge
                # Only sample the control's native result after layout. The
                # production adapter never receives a position from this test.
                info = {k: send(diag, i) for i, k in [(7, "left"), (9, "width"), (10, "height"),
                        (12, "oldVisible"), (13, "kind"), (15, "oldEnabled")]}
                x, y = send(diag, 16), send(diag, 17)
                hit = send(0x84, 0, ((y & 65535) << 16) | (x & 65535))
                frame = wt.RECT()
                check(bind("GetClientRect", I, P, ct.POINTER(wt.RECT))(hwnd, ct.byref(frame)), "client rect")
                bind("MapWindowPoints", I, P, P, ct.POINTER(wt.RECT), U)(hwnd, None, ct.byref(frame), 2)
                inset = ct.c_int(x).value - info["width"] // 2 - frame.left
                test.record(stage, **info, hit=hit, physicalInset=inset, clientWidth=frame.right-frame.left,
                            rtl=bool(api.style(hwnd, -20) & 0x400000), adapter=prop("Adapter"), timing=prop("AttachTiming"),
                            sync=prop("Startup.Synchronous"), lease=prop("OwnerLease"), visible=bool(visible(hwnd)))
                check(visible(hwnd) and prop("Adapter") == 299 and
                      (existing or (prop("AttachTiming") == 1 and prop("Startup.Synchronous"))) and
                      info["kind"] == 299 and (notice or abs(inset) <= 1) and
                      info["width"] > 0 and info["height"] > 0 and hit == 1 and
                      not info["oldVisible"] and not info["oldEnabled"], "live leading title")
                if notice and mirror:
                    if notice_edge is None:
                        notice_edge = inset
                    check(abs(inset - notice_edge) <= 1, "light left the original shadow edge")
                pt = wt.POINT(x, y)
                check(client_point(hwnd, ct.byref(pt)), "client point")
                return (pt.y << 16) | (pt.x & 65535)

            if existing:
                flags = U()
                layered = bind("GetLayeredWindowAttributes", I, P, P, P, ct.POINTER(U))
                test.record("existing", adapter=prop("Adapter"), exStyle=api.style(hwnd, -20),
                            perPixel=not layered(hwnd, None, None, ct.byref(flags)), visible=bool(visible(hwnd)))
                check(visible(hwnd) and not prop("Owner"), "expected an existing native title")
                test.start()
                time.sleep(1.2)
                test.record("late", owner=prop("Owner"), adapter=prop("Adapter"), attempts=test.metric(11))
            first = point("before-theme")
            lease = prop("OwnerLease")
            if notice:
                # Do not trigger a response, including dismissing the notice.
                if mirror:
                    # Switch the private notice while hidden, then return it to
                    # LTR while visible. The two shadows are symmetric in this skin.
                    set_style = bind("SetWindowLongW", I, P, I, I)
                    show = bind("ShowWindowAsync", I, P, I)
                    position = bind("SetWindowPos", I, P, P, I, I, I, I, U)
                    redraw = bind("RedrawWindow", I, P, P, P, U)
                    initial = api.style(hwnd, -20)
                    check(not initial & 0x400000 and lease, "expected original LTR notice")
                    def display(on):
                        api.validate(hwnd, child.pid)
                        check(show(hwnd, 4 if on else 0), "show state")
                        deadline = time.monotonic() + 3
                        while bool(visible(hwnd)) != on and time.monotonic() < deadline:
                            time.sleep(.04)
                        check(bool(visible(hwnd)) == on, "notice state timeout")
                    def direction(rtl):
                        api.validate(hwnd, child.pid)
                        ex = initial | (0x400000 if rtl else 0)
                        set_style(hwnd, -20, ex)
                        check(api.style(hwnd, -20) == ex and position(hwnd, None, 0, 0, 0, 0, 0x37),
                              "notice direction update")
                        send(0x31a)
                        check(prop("OwnerLease") == lease, "layout lease lost")
                    def check_edge(stage):
                        check(redraw(hwnd, None, None, 0x101), "refresh notice")
                        send(0)
                        current = point(stage)
                        check(prop("OwnerLease") == lease and visible(hwnd), "lost visible notice")
                        return current
                    display(False)
                    direction(True)
                    check(not visible(hwnd), "mirroring revealed hidden notice")
                    test.record("hidden-rtl", visible=False, lease=lease)
                    display(True)
                    check_edge("reshown-rtl")
                    # A transient change in the window width must not clip
                    # the close command or leave it in the middle of the row.
                    rect = wt.RECT()
                    get_rect = bind("GetWindowRect", I, P, ct.POINTER(wt.RECT))
                    check(get_rect(hwnd, ct.byref(rect)), "original notice bounds")
                    width, height = rect.right-rect.left, rect.bottom-rect.top
                    def change_width(span, stage):
                        api.validate(hwnd, child.pid)
                        check(position(hwnd, None, 0, 0, span, height, 0x16), "notice resize")
                        check(get_rect(hwnd, ct.byref(rect)) and rect.right-rect.left == span, "resize rejected")
                        check_edge(stage)
                    try:
                        change_width(width + width // 8, "wide-rtl")
                        change_width(width - width // 8, "narrow-rtl")
                    finally:
                        change_width(width, "original-rtl")
                    direction(False)
                    check(check_edge("visible-ltr") == first, "changed LTR placement")
                    test.stop()
                    api.validate(hwnd, child.pid)
                    check(visible(hwnd) and not prop("Owner") and not prop("Adapter") and
                          api.style(hwnd, -20) == initial, "notice detach")
                    test.record("notice-restored", visible=True, detached=True, originalStyle=True)
                    return
                send(0x31a)
                point("notice-theme")
                check(lease and prop("OwnerLease") == lease, "lost notice after theme")
                # Reuse the same layered window without invoking its response
                # buttons. Deliver a theme change while it has no visible surface.
                show = bind("ShowWindowAsync", I, P, I)
                for mode, expected in ((0, False), (4, True)):
                    api.validate(hwnd, child.pid)
                    check(show(hwnd, mode), "change notice visibility")
                    deadline = time.monotonic() + 3
                    while bool(visible(hwnd)) != expected and time.monotonic() < deadline:
                        time.sleep(.04)
                    api.validate(hwnd, child.pid)
                    check(bool(visible(hwnd)) == expected, "notice visibility timeout")
                    if not expected:
                        send(0x31a)
                        test.record("notice-hidden-theme", visible=bool(visible(hwnd)), lease=prop("OwnerLease"))
                        check(not visible(hwnd) and prop("OwnerLease") == lease, "theme revealed hidden notice")
                check(point("notice-reshown") == first and prop("OwnerLease") == lease, "changed notice on reshow")
                test.stop()
                api.validate(hwnd, child.pid)
                check(visible(hwnd) and not prop("Owner") and not prop("Adapter"), "notice detach")
                test.record("notice-restored", visible=True, detached=True)
                return
            if pages:
                # Test-only. The two adjacent navigation choices in this skin
                # have the same height. Read the selected background from the
                # rendered sidebar. Never click the settings or any links.
                from PIL import Image, ImageChops
                sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "win32-menu"))
                capture = importlib.import_module("check-xui-view").capture_view

                def snapshot(label):
                    api.validate(hwnd, child.pid)
                    path = dest / (label + ".png")
                    capture(hwnd, path)
                    with Image.open(path) as image:
                        edge = image.width // 6
                        pix = image.load()
                        rows = []
                        for y in range(image.height // 2):
                            r, g, b = pix[edge // 6, y]
                            if b > r + 10 and r > 150 and pix[edge * 4 // 5, y] == (r, g, b):
                                rows.append(y)
                        check(rows and rows[-1] - rows[0] + 1 == len(rows) and
                              image.height // 25 < len(rows) < image.height // 10,
                              "missing unique navigation highlight")
                        return (rows[0], len(rows), edge // 2), image.crop(
                            (image.width // 4, 0, image.width, image.height))

                def navigate(row, offset):
                    start, height, x = row
                    click = ((start + offset * height + height // 2) << 16) | x
                    for msg, flags in ((0x200, 0), (0x201, 1), (0x202, 0)):
                        send(msg, flags, click)
                    send(0x2a3)  # WM_MOUSELEAVE
                    time.sleep(.35)

                initial, general = snapshot("general")
                navigate(initial, 1)
                about, details = snapshot("about")
                check(about[0] == initial[0] + initial[1] and ImageChops.difference(general, details).getbbox(),
                      "second navigation option did not change the body")
                check(point("about-selected") == first and prop("OwnerLease") == lease, "lost red on page change")
                send(0x31a)
                navigate(about, -1)
                back, current = snapshot("return")
                check(back == initial and ImageChops.difference(details, current).getbbox() and
                      point("general-return") == first and prop("OwnerLease") == lease, "page return lost title")
                test.record("navigation", general=initial[0], about=about[0], returned=back[0],
                            bodyRestored=not ImageChops.difference(general, current).getbbox())
                send(0x201, 1, first)
                check(api.post(hwnd, 0x202, 0, first), "fresh red")
                check(child.wait(timeout=4) == 0 and not visible(hwnd), "close after navigation")
                test.record("closed", exitCode=child.returncode)
                return
            if relocate:
                # Move only our isolated sample. The input target comes from
                # the native layout, never from the displacement used here.
                rect = wt.RECT()
                get_rect = bind("GetWindowRect", I, P, ct.POINTER(wt.RECT))
                position = bind("SetWindowPos", I, P, P, I, I, I, I, U)
                check(get_rect(hwnd, ct.byref(rect)), "initial window bounds")
                origin = rect.left
                send(0x201, 1, first)
                for left in (origin + 32, origin):
                    api.validate(hwnd, child.pid)
                    check(position(hwnd, None, left, rect.top, 0, 0, 0x15), "move isolated sample")
                    check(get_rect(hwnd, ct.byref(rect)) and rect.left == left, "move rejected")
                check(api.post(hwnd, 0x202, None, first), "old release")
                time.sleep(.35)
                kept = child.poll() is None and visible(hwnd) and prop("OwnerLease") == lease
                test.record("relocated", retained=bool(kept), exitCode=child.poll())
                check(kept, "stale close after programmatic move")
                fresh = point("after-relocation")
                send(0x201, 1, fresh)
                check(api.post(hwnd, 0x202, None, fresh), "fresh release")
                result = child.wait(timeout=4)
                test.record("red-after-relocation", exitCode=result, windowGone=not visible(hwnd))
                check(result == 0 and not visible(hwnd), "normal close after move")
                return
            if colors:
                # Notify only this private HWND. Never change desktop settings.
                for stage, message, action in (("palette", 0x15, 0), ("contrast", 0x1a, 0x43), ("composition", 0x31e, 0)):
                    send(0x201, 1, first)
                    send(message, action)
                    check(api.post(hwnd, 0x202, None, first), "old release")
                    time.sleep(.25)
                    kept = child.poll() is None and visible(hwnd) and prop("OwnerLease") == lease
                    test.record(stage, retained=bool(kept), exitCode=child.poll())
                    check(kept, "stale close after " + stage)
                    first = point("after-" + stage)
                send(0x201, 1, first)
                check(api.post(hwnd, 0x202, None, first), "new release")
                result = child.wait(timeout=4)
                test.record("red-after-colors", exitCode=result, windowGone=not visible(hwnd))
                check(result == 0 and not visible(hwnd), "close after system colors")
                return
            if mirror:
                # Change only the private sample window. Never use these
                # measurements to place a lamp or select a business control.
                rect = wt.RECT()
                get_rect = bind("GetWindowRect", I, P, ct.POINTER(wt.RECT))
                set_style = bind("SetWindowLongW", I, P, I, I)
                position = bind("SetWindowPos", I, P, P, I, I, I, I, U)
                redraw = bind("RedrawWindow", I, P, P, P, U)
                check(get_rect(hwnd, ct.byref(rect)), "initial geometry")
                width, height = rect.right - rect.left, rect.bottom - rect.top
                original_ex = api.style(hwnd, -20)
                check(not original_ex & 0x400000, "expected LTR")
                def resize(stage, target, right_to_left):
                    api.validate(hwnd, child.pid)
                    style = original_ex | (0x400000 if right_to_left else 0)
                    if api.style(hwnd, -20) != style:
                        set_style(hwnd, -20, style)
                    check(api.style(hwnd, -20) == style, "layout direction")
                    check(position(hwnd, None, 0, 0, target, height, 0x36), "frame resize")
                    check(redraw(hwnd, None, None, 0x101), "repaint")
                    send(0)
                    check(get_rect(hwnd, ct.byref(rect)) and rect.right - rect.left == target, "resize rejected")
                    check(prop("OwnerLease") == lease, "lost binding")
                    return point(stage)
                send(0x201, 1, first)
                mirrored = resize("mirrored", width, True)
                send(0x202, 0, first)
                send(0x201, 1, mirrored)
                narrow = resize("narrow", width * 11 // 12, True)
                send(0x202, 0, mirrored)
                send(0x31a)
                check(point("narrow-theme") == narrow, "theme moved close")
                fresh = resize("unmirrored", width, False)
                send(0x201, 1, fresh)
                check(api.post(hwnd, 0x202, None, fresh), "new close")
                result = child.wait(timeout=4)
                test.record("red-after-resize", exitCode=result, windowGone=not visible(hwnd))
                check(result == 0 and not visible(hwnd), "original close after resize")
                return
            for stage, enter, leave, arg in [('menu', 0x211, 0x212, 1), ('move', 0x231, 0x232, 0)]:
                send(0x201, 1, first)
                send(enter, arg)
                send(leave, arg)
                send(0x202, 0, first)
                time.sleep(.15)
                kept = child.poll() is None and visible(hwnd) and prop("OwnerLease") == lease
                test.record(stage, retained=bool(kept))
                check(kept, "stale close after " + stage)
            send(0x201, 1, first)
            send(0x31a)
            send(0x202, 0, first)
            time.sleep(0.18)
            check(child.poll() is None and lease and prop("OwnerLease") == lease, "stale press after theme")
            fresh = point("after-theme")
            send(0x201, 1, fresh)
            check(api.post(hwnd, 0x202, None, fresh), "fresh release")
            result = child.wait(timeout=4)
            test.record("red", exitCode=result, windowGone=not visible(hwnd))
            check(result == 0 and not visible(hwnd), "normal close via original action")
        finally:
            if notice and child.poll() is None:
                try:
                    test.stop()
                finally:
                    child.terminate()
                    child.wait(timeout=4)
            elif child.poll() is None:
                frame = api.find(None, None, "FrameworkView", None)
                if frame:
                    api.validate(frame, child.pid)
                    api.post(frame, 0x10, None, None)
                child.wait(timeout=4)
    finally:
        test.stop()


if __name__ == "__main__":
    check(len(sys.argv) == 3 or sys.argv[3:] in (["--existing"], ["--notice"], ["--notice", "--mirror"], ["--mirror"], ["--colors"], ["--relocate"], ["--pages"]), "binary dest [--existing|--notice [--mirror]|--mirror|--colors|--relocate|--pages]")
    main(*(Path(s).resolve(strict=True) for s in sys.argv[1:3]),
         existing="--existing" in sys.argv[3:], notice="--notice" in sys.argv[3:], mirror="--mirror" in sys.argv[3:], colors="--colors" in sys.argv[3:],
         relocate="--relocate" in sys.argv[3:], pages="--pages" in sys.argv[3:])
