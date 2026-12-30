"""Open an in-memory OLE chart and check the installed editor on a private desktop."""
import ctypes as ct
from ctypes import wintypes as wt
import hashlib
import importlib
import os
from pathlib import Path
import subprocess
import sys
import time
import winreg

ui = importlib.import_module("check-certificate-pages")
api, check = ui.api, ui.check
P, I, U, W = api.P, api.I, api.U, api.W


def exercise(session, editor, toggle, mode):
    root = api.find(None, None, "MSGRMAIN", None)
    pid = U()
    check(root and ui.visible(root) and api.owner(root, ct.byref(pid)), "no chart editor")
    process = api.bind("OpenProcess", P, U, I, U, dll=api.kernel)(0x1000, False, pid.value)
    try:
        path = ct.create_unicode_buffer(1024)
        check(api.bind("QueryFullProcessImageNameW", I, P, U, W, P, dll=api.kernel)(
            process, 0, path, ct.byref(U(len(path)))) and Path(path.value) == editor, "unexpected editor")
    finally:
        api.bind("CloseHandle", I, P, dll=api.kernel)(process)

    def send(msg, w=0, l=0):
        api.validate(root, pid.value)
        result = P()
        check(api.send(root, msg, w, l, 2, 2500, ct.byref(result)), "message timeout")
        return result.value or 0

    def inspect(stage, restored=False):
        api.validate(root, pid.value)
        tree = api.document_tree(root, pid.value)
        bar = api.menu(root)
        ids = [ui.menu_id(bar, i) for i in range(api.count(bar))]
        timing = session.prop(root, "Macdows.WindowStyler.AttachTiming.v1")
        adapter = session.prop(root, "Macdows.WindowStyler.Adapter.v1")
        edge = wt.POINT()
        red = wt.RECT()
        check(ui.to_screen(root, ct.byref(edge)), "client origin")
        if bar:
            check(ui.menu_rect(root, bar, 0, ct.byref(red)), "first lamp")
        docks = [node for node in tree if node["role"] == "MsoCommandBar"]
        docs = [node for node in tree if node["parent"] is not None and
                tree[node["parent"]]["role"] == "MSGRDESK" and int(node["style"], 16) & 0xc00000 == 0xc00000]
        session.record(stage, hwnd=root, adapter=adapter, timing=timing, ids=ids, zoom=bool(api.zoomed(root)),
                       firstOffset=red.left - edge.x if bar else None, nodes=tree)
        check(len(docks) == 3 and len(docs) == 2 and all(
            int(n["style"], 16) & 0x18000000 == 0x10000000 for n in docks + docs), "command or document lost")
        caption = api.style(root, -16) & 0xc00000
        if restored:
            check(not adapter and not bar and caption == 0xc00000, "native title not returned")
        else:
            check(adapter == 301 and timing == 1 and caption == 0x800000 and
                  ids == list(range(0xefa0, 0xefa4)) and red.left == edge.x, "missing first-show lamps")
        return [(n["role"], n["parent"], n["id"]) for n in docks + docs]

    original = inspect("first")
    desk = api.find(root, None, "MSGRDESK", None)
    check(desk, "workspace")
    chart = api.find(desk, None, "GRAPH:", None)
    sheet = api.find(desk, None, "GRAPH;", None)

    class TitleInfo(ct.Structure):
        _fields_ = [("size", U), ("title", wt.RECT), ("state", U * 6), ("buttons", wt.RECT * 6)]

    def title_state(h):
        api.validate(h, pid.value)
        info = TitleInfo(ct.sizeof(TitleInfo))
        check(api.send(h, 0x33f, 0, ct.addressof(info), 2, 2500, ct.byref(P())), "native title")
        return list(info.state)

    states = [title_state(h) for h in (root, chart, sheet)]
    session.record("native-titles", editor=states[0], chart=states[1], sheet=states[2])
    check(all(states[0][i] & 0x8001 == 0x8001 for i in (2, 3, 5)), "stock frame buttons active")
    check(not states[1][5] & 0x8001 and states[2][5] & 0x8000, "child close roles")
    if toggle:
        bars = []
        group = None
        while group := api.find(root, group, None, None):
            h = None
            while h := api.find(group, h, "MsoCommandBar", None):
                api.validate(h, pid.value)
                bars.append(h)
        menu = api.menu(root)

        def select():
            send(0x11f, 0x8000efa0, menu)

        def release():
            send(0x11f, 0xffff0000)
            check(api.post(root, 0x212, 0, 0) and api.post(root, 0x111, 0xefa0, 0), "red")
            time.sleep(.35)

        if mode == "--zoom-sheet":
            subprocess.run([toggle, str(pid.value), "unchecked", *map(str, bars)], check=True, timeout=4)
            time.sleep(.25)
            original = inspect("sheet-normal")
            controls = title_state(sheet)
            check(not controls[3] & 0x8001, "inactive sheet")

            def sheet_rect():
                return next(n["rect"] for n in api.document_tree(root, pid.value) if n["role"] == "GRAPH;")

            normal = sheet_rect()
            send(0x211)
            select()
            for action, stage in ((0xf030, "sheet-max"), (0xf120, "sheet-restore")):
                check(api.post(sheet, 0x112, action, 0), "sheet command")
                time.sleep(.35)
                check(inspect(stage) == original and api.menu(root) == menu and
                      all(ui.visible(h) for h in bars + [chart, sheet]), "workspace changed")
                rect, current = sheet_rect(), title_state(sheet)
                session.record(stage + "-controls", zoom=bool(api.zoomed(sheet)), state=current, rect=rect)
                check(current == controls, "sheet controls changed")
                if action == 0xf030:
                    check(rect[2] - rect[0] > normal[2] - normal[0], "sheet did not expand")
                else:
                    check(rect == normal, "sheet did not restore")
        else:
            send(0x211)
            select()
            for stage, previous, active, other in (("sheet", "unchecked", sheet, chart),
                                                   ("chart", "checked", chart, sheet)):
                subprocess.run([toggle, str(pid.value), previous, *map(str, bars)], check=True, timeout=4)
                time.sleep(.25)
                inspect(stage)
                front, back = title_state(active), title_state(other)
                session.record(stage + "-controls", active=front, inactive=back)
                check(not front[5] & 0x8001 and back[5] & 0x8000 and bool(front[3] & 0x8001) == (active == chart)
                      and api.menu(root) == menu and all(ui.visible(h) for h in bars + [chart, sheet]),
                      "document controls did not transfer")
        select()
        release()
        session.record("old-red", visible=bool(ui.visible(root)))
        check(ui.visible(root) and inspect("kept") == original, "old close crossed document transition")
        send(0x211)
        select()
        release()
        session.record("fresh-red", visible=bool(ui.visible(root)))
        check(not ui.visible(root), "fresh red did not close editor")
        return

    send(0x31a)
    check(inspect("theme") == original, "theme changed editor")
    for stage, zoom in (("maximize", True), ("restore", False)):
        send(0x211)
        send(0x116, api.menu(root))
        send(0x11f, 0x8000efa2, api.menu(root))
        send(0x11f, 0xffff0000)
        check(api.post(root, 0x212, 0, 0) and api.post(root, 0x111, 0xefa2, 0), "green")
        time.sleep(.35)
        check(inspect(stage) == original and bool(api.zoomed(root)) == zoom, "green command")
    session.stop()
    check(inspect("returned", True) == original, "changed controls after handoff")
    returned = [title_state(h) for h in (root, chart, sheet)]
    session.record("returned-titles", editor=returned[0], chart=returned[1], sheet=returned[2])
    check(all(not returned[0][i] & 0x8001 for i in (2, 3, 5)), "stock title not re-enabled")
    check(all((a & 0x8001) == (b & 0x8001) for old, new in zip(states[1:], returned[1:])
              for a, b in zip(old, new)), "child controls changed")


def main(binary, dest, fixture, mode):
    name = ct.create_unicode_buffer(256)
    desk = api.bind("GetThreadDesktop", P, U)(api.bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(api.bind("GetUserObjectInformationW", I, P, I, W, U, P)(desk, 2, name, ct.sizeof(name), None)
          and name.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    editor = Path(os.environ["ProgramFiles"]) / "Microsoft Office/root/Office16/GRAPH.EXE"
    server = winreg.QueryValue(winreg.HKEY_CLASSES_ROOT, r"CLSID\{00020803-0000-0000-C000-000000000046}\LocalServer32")
    check(Path(server.strip('"')) == editor and hashlib.sha256(editor.read_bytes()).hexdigest() ==
          "0c78492045bed15721e4a78686000dd85b803010af93d7abd11f1b583b00a577", "OLE server changed")
    toggle = None
    if mode:
        csc = Path(os.environ["WINDIR"]) / "Microsoft.NET/Framework64/v4.0.30319/csc.exe"
        toggle = dest / "ToggleSheet.exe"
        subprocess.run([csc, "/nologo", "/reference:Accessibility.dll", "/out:" + str(toggle),
                        Path(__file__).with_name("ToggleSheet.cs")], check=True)
    session = ui.Startup(api, dest, binary)
    try:
        session.start()
        app = subprocess.Popen([fixture], cwd=dest, stdout=subprocess.PIPE, text=True)
        try:
            check(app.stdout.readline().strip() == "create=00000000" and
                  app.stdout.readline().strip() == "open=00000000", "OLE open")
            time.sleep(.45)
            exercise(session, editor, toggle, mode)
        finally:
            host = api.find(None, None, "Static", "Blank chart host")
            if host and api.validate(host, app.pid):
                api.post(host, 0x10, None, None)
            code = app.wait(timeout=6)
            session.record("exit", code=code, result=app.stdout.read().strip())
            check(code == 0, "close blank chart")
    finally:
        session.stop()


if __name__ == "__main__":
    check(len(sys.argv) == 4 or sys.argv[4:] in (["--switch-sheet"], ["--zoom-sheet"]), "unexpected arguments")
    main(*(Path(arg).resolve(strict=True) for arg in sys.argv[1:4]), mode=sys.argv[4] if len(sys.argv) == 5 else None)
