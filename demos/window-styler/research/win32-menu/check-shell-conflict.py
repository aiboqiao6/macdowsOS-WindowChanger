"""Exercise Shell copy questions on an inactive desktop, only with fresh test files."""
import ctypes as ct
import importlib
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time

sheet = importlib.import_module("check-certificate-pages")
api, check, visible = sheet.api, sheet.check, sheet.visible
P, I, U, W = api.P, api.I, api.U, api.W
cls = api.bind("GetClassNameW", I, P, W, I)
control = api.bind("GetDlgCtrlID", I, P)


def copy(root, transfer, skip_busy=False):
    class Operation(ct.Structure):
        _pack_ = 1 if ct.sizeof(P) == 4 else 8
        _fields_ = [("owner", P), ("function", U), ("source", W), ("target", W),
                    ("flags", ct.c_ushort), ("aborted", I), ("mapping", P), ("title", W)]
    source, target = (root / d / "collision.txt" for d in ("src", "dst"))
    sources = [source]
    if transfer:
        sources += [source.with_name("middle.txt"), source.with_name("waiting.txt")]
    op = Operation(None, 2, "\0".join(map(str, sources)) + "\0", str(target.parent) + "\0", 0)
    perform = ct.windll.shell32.SHFileOperationW
    perform.argtypes = [ct.POINTER(Operation)]
    status = perform(ct.byref(op))
    print("copy", status, "cancelled", op.aborted, flush=True)
    if skip_busy:
        # SHFileOperation reports a skipped busy source as a partial operation.
        # The parent checks exactly which files were transferred.
        check(status == 0 and op.aborted, "expected partial copy after skip")
    elif transfer:
        check(not op.aborted and status == 0, "copy did not finish")
    else:
        check(op.aborted, "copy not cancelled")


def win32_child(root):
    # Exercise the actual 32-bit Shell even when Python is installed only for x64.
    source = root / "Conflict.cs"
    source.write_text("""
using System;
using System.Runtime.InteropServices;
class Conflict {
    [StructLayout(LayoutKind.Sequential, CharSet=CharSet.Unicode, Pack=1)]
    struct Operation {
        public IntPtr owner;
        public uint function;
        public IntPtr source, target;
        public ushort flags;
        public int aborted;
        public IntPtr mapping, title;
    }
    [DllImport("shell32.dll", ExactSpelling=true)]
    static extern int SHFileOperationW(ref Operation op);
    [STAThread] static int Main() {
        var op = new Operation { function=2,
            source=Marshal.StringToHGlobalUni(System.IO.Path.GetFullPath(@"src/collision.txt") + (char)0),
            target=Marshal.StringToHGlobalUni(System.IO.Path.GetFullPath("dst") + (char)0) };
        try {
            Console.WriteLine("x86 copy {0} cancelled {1}", SHFileOperationW(ref op), op.aborted);
            return op.aborted != 0 ? 0 : 1;
        } finally {
            Marshal.FreeHGlobal(op.source);
            Marshal.FreeHGlobal(op.target);
        }
    }
}
""", encoding="ascii")
    csc = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework/v4.0.30319/csc.exe"
    subprocess.run([csc, "/nologo", "/platform:x86", source], cwd=root, check=True)
    return subprocess.Popen([root / "Conflict.exe"], cwd=root)


def windows(parent):
    h = None
    while h := api.find(parent, h, None, None):
        yield h


def describe(h):
    name = ct.create_unicode_buffer(128)
    cls(h, name, len(name))
    return [name.value, control(h), hex(api.style(h, -16)), [describe(c) for c in windows(h)]]


def shell_choice(popup, pid, command):
    script = r"""
[Console]::OutputEncoding = [Text.Encoding]::UTF8
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
$root = [Windows.Automation.AutomationElement]::FromHandle([IntPtr]__WINDOW__)
if ($root.Current.ProcessId -ne __PID__) { throw "owner" }
$condition = [Windows.Automation.PropertyCondition]::new(
    [Windows.Automation.AutomationElement]::AutomationIdProperty, '__COMMAND__')
$clock = [Diagnostics.Stopwatch]::StartNew()
do {
    $choice = $root.FindFirst([Windows.Automation.TreeScope]::Descendants, $condition)
    if ($choice -and $choice.Current.IsEnabled -and !$choice.Current.IsOffscreen) { break }
    Start-Sleep -Milliseconds 75
} while ($clock.ElapsedMilliseconds -lt 3000)
if (!$choice -or !$choice.Current.IsEnabled -or $choice.Current.IsOffscreen) { throw 'Shell choice unavailable' }
Write-Output ($choice.Current.AutomationId + ' ' + $choice.Current.Name)
$choice.GetCurrentPattern([Windows.Automation.InvokePattern]::Pattern).Invoke()
"""
    shell = Path(os.environ["WINDIR"]) / "System32/WindowsPowerShell/v1.0/powershell.exe"
    subprocess.run([shell, "-NoProfile", "-NonInteractive", "-Command",
                    script.replace("__WINDOW__", str(popup)).replace("__PID__", str(pid)).replace("__COMMAND__", command)], check=True, timeout=6)


def exercise(binary, dest, win32, detach, compare, transfer, create_folder):
    root = Path(tempfile.mkdtemp(dir=dest))
    source, target = (root / d / "collision.txt" for d in ("src", "dst"))
    source.parent.mkdir()
    source.write_bytes(b"new content")
    if not create_folder:
        target.parent.mkdir()
        target.write_bytes(b"keep")
    locks = []
    def unlock():
        while locks:
            api.bind("CloseHandle", I, P, dll=api.kernel)(locks.pop())

    if transfer:
        check(not (win32 or detach or compare), "transfer is a separate x64 case")
        source.with_name("middle.txt").write_bytes(b"copied first")
        waiting = source.with_name("waiting.txt")
        waiting.write_bytes(b"retry this file")
    api.bind("SetProcessDpiAwarenessContext", I, P)(-4)
    session = sheet.Startup(api, dest, binary)
    try:
        if transfer:
            files = [waiting]
            if create_folder:
                files.append(source.with_name("middle.txt"))
            for path in files:
                handle = api.bind("CreateFileW", P, W, U, U, P, U, U, P, dll=api.kernel)(
                    str(path), 0x80000000, 0, None, 3, 0, None)
                check(handle and handle != P(-1).value, "exclusive test file")
                locks.append(handle)
        session.start()
        mode = ["--create-folder"] if create_folder else ["--transfer"] if transfer else []
        child = win32_child(root) if win32 else subprocess.Popen([sys.executable, "-B", __file__, "--child", root, *mode])
        try:
            time.sleep(2)
            popup = api.find(None, None, "OperationStatusWindow", None)
            api.validate(popup, child.pid)
            body = api.find(popup, None, "DirectUIHWND", None)
            api.validate(body, child.pid)
            iconic = api.bind("IsIconic", I, P)
            bar = api.menu(popup)

            def inspect(stage, popup=popup, bar=bar, body=body, expected=(0xefa0, 0xefa1, 0xefa3)):
                api.validate(popup, child.pid)
                ids = [sheet.menu_id(bar, i) for i in range(api.count(bar))]
                adapter = session.prop(popup, "Macdows.WindowStyler.Adapter.v1")
                timing = session.prop(popup, "Macdows.WindowStyler.AttachTiming.v1")
                cell, edge = sheet.wt.RECT(), sheet.wt.POINT()
                offset = None
                if bar and sheet.to_screen(popup, ct.byref(edge)) and sheet.menu_rect(popup, bar, 0, ct.byref(cell)):
                    offset = cell.left - edge.x
                session.record(stage, hwnd=popup, bar=bar, body=body, tree=describe(popup),
                               adapter=adapter, timing=timing, ids=ids, offset=offset,
                               ex=hex(api.style(popup, -20)))
                check(visible(popup) and not iconic(popup) and body == api.find(popup, None, "DirectUIHWND", None)
                      and visible(body) and bar == api.menu(popup), "changed client")
                check(adapter == 301 and timing == 1 and ids == list(expected)
                      and api.style(popup, -16) & 0xc00000 == 0x800000
                      and offset == 0 and cell.right > cell.left, "wrong caption")

            def select(command, popup=popup, bar=bar):
                api.validate(popup, child.pid)
                for msg, w, l in [(0x211, 0, 0), (0x11f, 0x80000000 | command, bar),
                                  (0x11f, 0xffff0000, 0), (0x212, 0, 0), (0x111, command, 0)]:
                    check(api.post(popup, msg, w, l), "queue lamp")

            def choose_during_close(command, stage, delay):
                api.validate(popup, child.pid)
                for msg, w, l in [(0x211, 0, 0), (0x11f, 0x8000efa0, bar)]:
                    check(api.post(popup, msg, w, l), "begin close on previous page")
                shell_choice(popup, child.pid, command)
                time.sleep(delay)
                inspect(stage)
                for msg, w, l in [(0x11f, 0x8000efa0, bar), (0x11f, 0xffff0000, 0),
                                  (0x212, 0, 0), (0x111, 0xefa0, 0)]:
                    check(api.post(popup, msg, w, l), "release old close on new page")
                time.sleep(.35)
                check(child.poll() is None and visible(popup), "old close cancelled the new page")
                inspect(stage + "-after-release")

            if create_folder:
                # A single source would treat the missing destination as a
                # filename. Hold two sources to exercise two successive prompts
                # with the same layout as well as the switch from confirmation.
                inspect("create-folder")
                check(not target.parent.exists(), "unexpected existing directory")
                choose_during_close("eltInterruptYesBtn", "first-busy", 1.2)
                check(target.read_bytes() == source.read_bytes() and len(list(target.parent.iterdir())) == 1,
                      "expected one available file after folder confirmation")
                choose_during_close("eltInterruptSkipBtn", "second-busy", 1.0)
                check(api.post(popup, 0x31a, 0, 0), "theme refresh")
                time.sleep(.25)
                inspect("second-busy-after-theme")
                unlock()
                shell_choice(popup, child.pid, "eltInterruptRetryBtn")
                check(child.wait(timeout=6) == 0, "finish partial transfer")
                copied = list(target.parent.iterdir())
                check(len(copied) == 2 and target in copied and
                      all(path.read_bytes() == source.with_name(path.name).read_bytes() for path in copied) and
                      len(list(source.parent.iterdir())) == 3, "expected one skipped source")
                session.record("folder-created", copied=2, skipped=1, matched=True)
                return
            inspect("busy" if transfer else "collision")
            if transfer:
                # Shell defers name collisions until the other files have been processed.
                check(target.with_name("middle.txt").read_bytes() == b"copied first"
                      and not target.with_name("waiting.txt").exists(), "unexpected transfer stage")
                session.record("in-progress", copied=1, waiting=1, collision=1)
                check(api.post(popup, 0x31a, 0, 0), "theme refresh")
                time.sleep(.25)
                inspect("busy-refreshed")
                unlock()
                choose_during_close("eltInterruptRetryBtn", "collision-after-retry", 1.8)
                check(target.with_name("waiting.txt").read_bytes() == b"retry this file", "retry did not copy")
                shell_choice(popup, child.pid, "IdTileKeepDest")
                check(child.wait(timeout=6) == 0, "finish transfer")
                check(target.read_bytes() == b"keep" and source.read_bytes() == b"new content", "skip collision")
                for name in ("middle.txt", "waiting.txt"):
                    check(target.with_name(name).read_bytes() == source.with_name(name).read_bytes(), name)
                session.record("retried", skipped=True, copied=2)
                return
            if compare:
                shell_choice(popup, child.pid, "IdTileDecideForEach")
                time.sleep(.6)
                dialog = api.find(None, None, "#32770", None)
                api.validate(dialog, child.pid)
                client = api.find(dialog, None, "DirectUIHWND", None)
                api.validate(client, child.pid)
                menu = api.menu(dialog)
                owner = api.bind("GetWindow", P, P, U)(dialog, 4)
                enabled = api.bind("IsWindowEnabled", I, P)
                session.record("modal", owner=owner, popup=popup, disabled=not enabled(popup),
                               pending=session.prop(dialog, "Macdows.WindowStyler.PendingShow.v1"))
                check(owner == popup and not enabled(popup), "modal owner")
                inspect("comparison", dialog, menu, client, (0xefa0, 0xefa3))
                inspect("parent-disabled")
                check(api.post(dialog, 0x31a, 0, 0), "refresh comparison")
                time.sleep(.3)
                inspect("comparison-refreshed", dialog, menu, client, (0xefa0, 0xefa3))
                if detach:
                    session.stop()
                    api.validate(dialog, child.pid)
                    check(not api.menu(dialog) and api.style(dialog, -16) & 0xcf0000 == 0xc80000
                          and visible(client) and client == api.find(dialog, None, "DirectUIHWND", None)
                          and not session.prop(dialog, "Macdows.WindowStyler.Owner.v1")
                          and not enabled(popup) and not api.menu(popup), "restore modal pair")
                    session.record("modal-detached", style=hex(api.style(dialog, -16)), body=client,
                                   parentStyle=hex(api.style(popup, -16)))
                    check(api.post(dialog, 0x10, 0, 0), "native comparison close")
                else:
                    select(0xefa0, dialog, menu)
                time.sleep(.65)
                check(not visible(dialog) and visible(popup) and enabled(popup), "return to conflict")
                if not detach:
                    inspect("returned")
            else:
                select(0xefa1)
                deadline = time.monotonic() + 2
                while not iconic(popup) and time.monotonic() < deadline:
                    time.sleep(.05)
                check(iconic(popup), "minimize")
                session.record("minimized", hwnd=popup)
                check(api.post(popup, 0x112, 0xf120, 0), "restore")
                time.sleep(.45)
                check(api.post(popup, 0x31a, 0, 0), "theme refresh")
                time.sleep(.32)
                inspect("refreshed")
            if detach:
                if not compare:
                    session.stop()
                api.validate(popup, child.pid)
                style = api.style(popup, -16)
                check(not api.menu(popup) and style & 0xcf0000 == 0xce0000 and visible(body)
                      and body == api.find(popup, None, "DirectUIHWND", None)
                      and not session.prop(popup, "Macdows.WindowStyler.Owner.v1"), "restore original frame")
                session.record("detached", style=hex(style), body=body)
                check(api.post(popup, 0x10, 0, 0), "native close")
            else:
                select(0xefa0)
            check(child.wait(timeout=5) == 0, "Shell copy")
            check(target.read_bytes() == b"keep" and source.read_bytes() == b"new content", "changed files")
            session.record("native-cancel" if detach else "red-cancel", unchanged=True)
        finally:
            if child.poll() is None:
                child.terminate()
                child.wait(timeout=4)
    finally:
        unlock()
        session.stop()


if __name__ == "__main__":
    name = ct.create_unicode_buffer(256)
    desktop = api.bind("GetThreadDesktop", P, U)(api.bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(api.bind("GetUserObjectInformationW", I, P, I, api.W, U, P)(desktop, 2, name, ct.sizeof(name), None)
          and name.value.startswith("WindowChanger-StartupTest-Capture-"), "isolated desktop required")
    create_folder = "--create-folder" in sys.argv[3:]
    transfer = create_folder or "--transfer" in sys.argv[3:]
    if sys.argv[1] == "--child":
        copy(Path(sys.argv[2]), transfer, create_folder)
    else:
        exercise(*(Path(arg).resolve(strict=True) for arg in sys.argv[1:3]),
                 win32="--win32" in sys.argv[3:], detach="--detach" in sys.argv[3:], compare="--compare" in sys.argv[3:],
                 transfer=transfer, create_folder=create_folder)
