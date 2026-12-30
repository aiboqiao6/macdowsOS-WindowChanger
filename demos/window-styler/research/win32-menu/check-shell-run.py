"""Cancel the real Shell Run and Browse dialogs on an isolated desktop. No command input."""
import ctypes as ct
from ctypes import wintypes as wt
import importlib
import os
from pathlib import Path
import subprocess
import sys
import time

sheet = importlib.import_module("check-certificate-pages")
api, check, visible = sheet.api, sheet.check, sheet.visible
P, I, U = api.P, api.I, api.U
enabled = api.bind("IsWindowEnabled", I, P)
owner = api.bind("GetWindow", P, P, U)
control = api.bind("GetDlgCtrlID", I, P)


def red_pixels(h, frame, red, scale, rtl):
    """Read only the fixture's leading caption cell, never the dialog contents."""
    outer = wt.RECT()
    check(api.bind("GetWindowRect", I, P, ct.POINTER(wt.RECT))(h, ct.byref(outer)), "outer bounds")
    # PrintWindow renders in the target application DPI. Only the top
    # nonclient strip fits in this DC. Mirrored GDI needs its full width.
    width = round((outer.right - outer.left) / scale)
    height = round((red.bottom - outer.top) / scale)
    if not (0 < width < 8192 and 0 < height < 512):
        return None
    gdi = ct.WinDLL("gdi32")
    dc = api.bind("GetDC", P, P)(None)
    mem = api.bind("CreateCompatibleDC", P, P, dll=gdi)(dc)
    bmp = api.bind("CreateCompatibleBitmap", P, P, I, I, dll=gdi)(dc, width, height)
    select = api.bind("SelectObject", P, P, P, dll=gdi)
    old = select(mem, bmp)
    try:
        layout = api.bind("SetLayout", U, P, U, dll=gdi)
        if rtl:
            layout(mem, 1)
        if not old or not api.bind("PrintWindow", I, P, P, U)(h, mem, 0):
            return None
        if rtl:
            layout(mem, 0)
        color = api.bind("GetPixel", U, P, I, I, dll=gdi)
        points = []
        for y in range(max(0,round((red.top-outer.top)/scale)), height):
            for x in range(max(0,round((red.left-outer.left)/scale)), min(width, round((red.right-outer.left)/scale))):
                rgb = color(mem, x, y)
                if rgb & 255 >= 240 and 62 <= (rgb >> 8 & 255) <= 130 and 54 <= (rgb >> 16 & 255) <= 120:
                    points.append(x)
        if len(points) >= 12:
            return dict(center=(min(points)+max(points)+1)*scale/2 + outer.left - frame.left,
                        count=len(points), width=(max(points)-min(points)+1)*scale)
    finally:
        select(mem, old)
        api.bind("DeleteObject", I, P, dll=gdi)(bmp)
        api.bind("DeleteDC", I, P, dll=gdi)(mem)
        api.bind("ReleaseDC", I, P, P)(None, dc)


class ExplicitSession(sheet.Startup):
    """Apply only to the two verified fixture windows. No desktop event subscription."""
    def start(self):
        check(not api.find(None, None, "Macdows.WindowStyler.Controller.v1", None), "busy desktop")
        self.process = subprocess.Popen([self.binary / "WindowStyler.exe", "--background",
            "--test-mode", "dialog-" + str(os.getpid()), "--paused"], cwd=self.binary)
        check(api.bind("WaitForInputIdle", U, P, U)(int(self.process._handle),6000)==0, "controller start")
        self.controller = api.find(None, None, "Macdows.WindowStyler.Controller.v1", None)
        api.validate(self.controller, self.process.pid)
        self.message = api.bind("RegisterWindowMessageW", U, api.W)("Macdows.WindowChanger.QtFrontend.v1")
        check(self.message, "frontend message")
        self.record("explicit", controller=self.process.pid)

    def apply(self, h, pid):
        api.validate(h, pid)
        check(not api.menu(h) and api.style(h,-16) & 0xc00000 == 0xc00000, "expected original caption")
        check(self.metric(6, h), "apply request")
        api.validate(h, pid)

    def stop(self):
        if self.process and self.process.poll() is None:
            api.validate(self.controller, self.process.pid)
            check(api.post(self.controller, 273, 123, None), "stop request")
            check(self.process.wait(timeout=8)==0, "controller exit")


def exercise(binary, dest, arch, mirror, explicit=False):
    check(arch in ("x64", "x86"), "invalid architecture")
    name = ct.create_unicode_buffer(256)
    desktop = api.bind("GetThreadDesktop", P, U)(api.bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(api.bind("GetUserObjectInformationW", I, P, I, api.W, U, P)(desktop, 2, name, ct.sizeof(name), None)
          and name.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    api.bind("SetProcessDpiAwarenessContext", I, P)(-4)
    source = dest / "Run.cs"
    source.write_text("""
using System;
using System.Runtime.InteropServices;
class Run {
    [DllImport("shell32.dll", EntryPoint="#61", CharSet=CharSet.Unicode, ExactSpelling=true)]
    static extern void RunFileDlg(IntPtr owner, IntPtr icon, string directory, string title, string prompt, uint flags);
    [STAThread] static void Main() {
        RunFileDlg(IntPtr.Zero, IntPtr.Zero, Environment.CurrentDirectory, "WindowChanger Run", null, 0);
    }
}
""", encoding="ascii")
    csc = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework/v4.0.30319/csc.exe"
    subprocess.run([csc, "/nologo", "/platform:" + arch, source], cwd=dest, check=True)
    session = (ExplicitSession if explicit else sheet.Startup)(api, dest, binary)

    def wait_for(condition):
        end = time.monotonic() + 6
        while not (result := condition()):
            check(child.poll() is None and time.monotonic() < end, "missing Shell transition")
            time.sleep(.05)
        return result

    def dialog(parent=None):
        h = None
        while h := api.find(None, h, "#32770", None):
            pid = U()
            if api.owner(h, ct.byref(pid)) and pid.value == child.pid and visible(h) and owner(h, 4) == parent:
                return h

    failures = []
    def inspect(h, stage):
        api.validate(h, child.pid)
        if explicit and stage in ("run","browse"):
            session.apply(h, child.pid)
        bar = api.menu(h)
        timing = session.prop(h, "Macdows.WindowStyler.AttachTiming.v1")
        adapter = session.prop(h, "Macdows.WindowStyler.Adapter.v1")
        item = None
        body = []
        while item := api.find(h, item, None, None):
            cls = ct.create_unicode_buffer(128)
            api.bind("GetClassNameW", I, P, api.W, I)(item, cls, len(cls))
            body.append([cls.value, control(item)])
        session.record(stage, timing=timing, adapter=adapter, style=hex(api.style(h,-16)),
                       ex=hex(api.style(h,-20)), body=body, menu=bar)
        rtl = bool(api.style(h,-20) & 0x400000)
        if stage in ("mirrored", "normal"):
            check(rtl == (stage == "mirrored"), "requested direction not applied")
        check(adapter == 301 and (explicit or timing == 1) and api.style(h,-16) & 0xc00000 == 0x800000 and
              bar and api.count(bar)==2 and [sheet.menu_id(bar,i) for i in range(2)] == ([0xefa3,0xefa0] if rtl else [0xefa0,0xefa3]),
              "Shell caption " + stage)
        edge, red = wt.POINT(), wt.RECT()
        if rtl:
            client = wt.RECT()
            check(api.bind("GetClientRect", I, P, ct.POINTER(wt.RECT))(h,ct.byref(client)), "client")
            edge.x = client.right
        check(sheet.to_screen(h, ct.byref(edge)) and sheet.menu_rect(h, bar, int(rtl), ct.byref(red))
              and abs(edge.x - red.left)<=2, "leading close")
        frame = wt.RECT()
        dpi = api.bind("GetDpiForWindow", U, P)(h)
        check(ct.WinDLL("dwmapi").DwmGetWindowAttribute(P(h), 9, ct.byref(frame), ct.sizeof(frame)) == 0, "DWM frame")
        # USER32 menu rectangles from this PMv2 probe and DWM bounds are
        # physical pixels even for DPI-unaware applications.
        monitor = api.bind("MonitorFromWindow", P, P, U)(h, 2)
        dx, dy = U(), U()
        check(ct.WinDLL("shcore").GetDpiForMonitor(P(monitor), 0, ct.byref(dx), ct.byref(dy)) == 0, "monitor DPI")
        border = U()
        ct.WinDLL("dwmapi").DwmGetWindowAttribute(P(h), 37, ct.byref(border), 4)
        center = red.right - frame.left - round(dpi * 20 / 96) * dx.value / dpi / 2
        session.record("geometry", role=stage, center=center, dpi=dpi, display=dx.value, rtl=rtl,
                       left=frame.left, start=red.left, end=red.right, border=border.value)
        if explicit:
            pixels = red_pixels(h, frame, red, dx.value / dpi, rtl)
            session.record("paint", role=stage, red=pixels)
            if not pixels or (abs(pixels["center"] - 18 * dx.value / 96) > 1 or
                           abs(pixels["width"] - 12 * dx.value / 96) > 1):
                failures.append((stage, "paint", pixels))
        if abs(center - 18 * dx.value / 96) > 1:
            failures.append((stage, center, dx.value))
        return bar

    def select(h, bar):
        api.validate(h, child.pid)
        check(api.menu(h) == bar and enabled(h), "red unavailable")
        for msg, w, l in [(0x211,0,0), (0x11f,0x8000efa0,bar)]:
            check(api.post(h,msg,w,l), "red command")

    def release(h, bar):
        # Re-highlight in the same menu loop before dispatching the pending command.
        for msg, w, l in [(0x11f,0x8000efa0,bar), (0x11f,0xffff0000,0),
                          (0x212,0,0), (0x111,0xefa0,0)]:
            check(api.post(h,msg,w,l), "release red")

    def close(h, bar):
        select(h, bar)
        release(h, bar)

    child = None
    try:
        session.start()
        child = subprocess.Popen([dest / "Run.exe"], cwd=dest)
        root = wait_for(dialog)
        bar = inspect(root, "run")
        combo = api.find(root, None, "ComboBox", None)
        button = api.bind("GetDlgItem", P, P, I)(root, 12288)
        check(combo and button and visible(button) and enabled(button) and
              api.bind("GetClassNameW", I, P, api.W, I)(button, name, len(name)) and name.value == "Button", "browse control")
        if arch == "x64":
            select(root, bar)
        check(api.post(button,0xf5,0,0), "open browser")
        picker = wait_for(lambda: dialog(root))
        sub = inspect(picker, "browse")
        check(not enabled(root) and enabled(picker) and sub != bar, "modal ownership")
        check(api.send(picker,0x31a,0,0,2,2000,ct.byref(P())), "refresh")
        if arch == "x86":
            session.stop()
            for h in (root, picker):
                api.validate(h,child.pid)
                check(not api.menu(h) and api.style(h,-16) & 0xc00000 == 0xc00000 and
                      not session.prop(h,"Macdows.WindowStyler.Owner.v1") and
                      not session.prop(h,"Macdows.WindowStyler.Adapter.v1") and
                      not session.prop(h,"Macdows.WindowStyler.OwnerLease.v1"), "release")
                session.record("restored", window=h, caption=True, menu=False, adapter=False, lease=False)
            check(not enabled(root) and api.post(picker,0x10,0,0), "cancel picker")
        else:
            close(picker, sub)
        wait_for(lambda: enabled(root) and not visible(picker))
        check(combo == api.find(root,None,"ComboBox",None) and enabled(combo) and enabled(button),
              "original input and browse")
        if arch == "x86":
            check(api.post(root,0x10,0,0), "cancel run")
        else:
            release(root, bar)
            time.sleep(.25)
            check(visible(root) and enabled(root), "stale close survived modal transition")
            session.record("stale-cancelled")
            check(api.send(root,0x31a,0,0,2,2000,ct.byref(P())) and inspect(root,"returned")==bar, "return")
            if mirror:
                original = api.style(root,-20)
                for stage, extended in [("mirrored",original | 0x400000), ("normal",original)]:
                    api.validate(root,child.pid)
                    api.bind("SetWindowLongW", I, P, I, U)(root,-20,extended)
                    check(api.bind("SetWindowPos", I, P, P, I, I, I, I, U)(
                        root,None,0,0,0,0,0x37), "frame change")
                    bar = inspect(root,stage)
                    check(combo == api.find(root,None,"ComboBox",None) and enabled(button), "body changed")
            close(root,bar)
        check(child.wait(timeout=5) == 0, "Shell exit")
        session.record("cancelled", detached=arch=="x86", controls=True)
        check(not failures, "DWM leading close "+str(failures))
    finally:
        if child and child.poll() is None:
            child.terminate()
            child.wait(timeout=4)
        session.stop()


if __name__ == "__main__":
    exercise(*(Path(arg).resolve(strict=True) for arg in sys.argv[1:3]), sys.argv[3], "--rtl" in sys.argv[4:], "--explicit" in sys.argv[4:])

