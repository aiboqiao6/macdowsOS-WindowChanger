"""Isolated check of fixed and resizable VCL tool windows with a temporary editor configuration."""
import ctypes as ct
import hashlib
import importlib
from ctypes import wintypes as wt
import os
from pathlib import Path
import subprocess
import sys
import time

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "win32-mdi"))
api = importlib.import_module("observe-document")
from startup_menu import Startup

P, U, I, W = api.P, api.U, api.I, api.W
check = api.check
bind = api.bind
visible = bind("IsWindowVisible", I, P)
enabled = bind("IsWindowEnabled", I, P)
get_id = bind("GetMenuItemID", U, P, I)
submenu = bind("GetSubMenu", P, P, I)
menu_label = bind("GetMenuStringW", I, P, U, W, I, U)
classname = bind("GetClassNameW", I, P, W, I)
get_owner = bind("GetWindow", P, P, U)
text = ct.create_unicode_buffer(256)


def kind(hwnd):
    return text.value if classname(hwnd, text, len(text)) else ""


def visible_roots(pid):
    hwnd = None
    while True:
        hwnd = api.find(None, hwnd, None, None)
        if not hwnd:
            break
        found = U()
        if visible(hwnd) and api.owner(hwnd, ct.byref(found)) and found.value == pid:
            yield hwnd


def labels(menu):
    for pos in range(api.count(menu)):
        menu_label(menu, pos, text, len(text), 0x400)
        yield pos, get_id(menu, pos), text.value, submenu(menu, pos)


class Bar(ct.Structure):
    _fields_ = [("size", U), ("rect", wt.RECT), ("menu", P), ("sub", P), ("focus", U)]


bar_info = bind("GetMenuBarInfo", I, P, I, I, ct.POINTER(Bar))
rect_at = bind("GetMenuItemRect", I, P, P, U, ct.POINTER(wt.RECT))
menu_state = bind("GetMenuState", U, P, U, U)


def children(tool):
    result = []
    current = None
    while True:
        current = api.find(tool, current, None, None)
        if not current:
            return sorted(result)
        if visible(current):
            result.append((current, kind(current)))


class Tools(Startup):
    def row(self, frame):
        # A floating tool has a single caption row. Startup.row expects
        # a second, application-owned MDI business menu below the lights.
        bar = api.menu(frame)
        check(api.count(bar) == 4, "expected just the tool caption")
        items = []
        for i in range(4):
            item = api.Item(ct.sizeof(api.Item), 0x1a7)
            check(api.read(bar, i, True, ct.byref(item)) and not item.submenu, "tool item")
            items.append((item.submenu, item.id, item.type, item.state, item.bitmap))
        return items

    def snapshot(self, pid, stage):
        result = {}
        for hwnd in visible_roots(pid):
            bar = api.menu(hwnd)
            role = kind(hwnd)
            if not role.startswith("T") or role == "TApplication":
                continue
            result[role] = hwnd
            self.record(stage, hwnd=hwnd, role=role, owner=kind(get_owner(hwnd, 4)),
                        style=hex(api.style(hwnd, -16)), ex=hex(api.style(hwnd, -20)),
                        adapter=self.prop(hwnd, "Macdows.WindowStyler.Adapter.v1"),
                        timing=self.prop(hwnd, "Macdows.WindowStyler.AttachTiming.v1"),
                        lamps=[i for _, i, _, _ in labels(bar) if 0xefa0 <= i <= 0xefa3])
        return result

    def inspect_tools(self, pid):
        roots = self.snapshot(pid, "main")
        main = roots.get("TMainForm")
        check(main and enabled(main), "editor unavailable")
        # The original localized VCL items are owner-drawn. Use the verified
        # version's DFM action order only inside this fixture; never fixed IDs.
        popups = {name.replace("&", ""): popup for _, _, name, popup in labels(api.menu(main)) if popup}
        for group, size, ordinal, role in [("Search", 12, 11, "TGotoLineForm"), ("Tools", 8, 5, "TToolForm")]:
            popup = popups[group]
            choices = list(labels(popup))
            self.record("menu", group=group, ids=[x[1] for x in choices])
            check(len(choices) == size, "unexpected popup structure")
            _, command, _, child = choices[ordinal]
            check(not child and 0 < command < 0xefa0 and enabled(main), "action not available")
            api.validate(main, pid)
            check(api.post(main, 0x111, command, None), "editor command")
            time.sleep(0.6)
            tool = self.snapshot(pid, group).get(role)
            check(tool and api.validate(tool, pid) == api.validate(main, pid), "expected VCL tool")
            # A fixed tool can retain DWM's invisible margin. Check
            # the real resize permission instead of a temporary style bit.
            body, outer = wt.POINT(), wt.RECT()
            check(bind("ClientToScreen", I, P, ct.POINTER(wt.POINT))(tool, ct.byref(body)) and
                  bind("GetWindowRect", I, P, ct.POINTER(wt.RECT))(tool, ct.byref(outer)), "tool bounds")
            # WM_NCHITTEST takes screen coordinates, including the invisible
            # part of the left resize border. USER32 maps them on delivery.
            hits = []
            for x in range(outer.left, body.x):
                hit = P()
                pt = (x & 0xffff) | ((((body.y + outer.bottom) // 2) & 0xffff) << 16)
                check(api.send(tool, 0x84, None, pt, 2, 2000, ct.byref(hit)), "tool edge")
                hits.append(hit.value or 0)
            self.record("resize", role=role, hits=hits)
            check(api.style(tool, -20) & 0x80 and hits and (10 in hits) == (group == "Tools")
                  and not enabled(main), "wrong tool edge or modal owner")
            check(self.prop(tool, "Macdows.WindowStyler.Adapter.v1") == 301 and
                  self.prop(tool, "Macdows.WindowStyler.AttachTiming.v1") == 1, "tool not attached on show")
            before = children(tool)
            check(before and api.send(tool, 0x31a, None, None, 2, 2000, ct.byref(P())), "tool theme")
            time.sleep(0.15)
            attached = api.menu(tool)
            row = self.row(tool)
            check([entry[1] for entry in row] == [0xefa0, 0xefa1, 0xefa2, 0xefa3] and not (row[0][3] & 3) and
                  all(x[3] & 3 for x in row[1:3]) and
                  api.style(tool, -16) & 0xc00000 == 0x800000 and before == children(tool),
                  "theme changed tool or business controls")
            rect = wt.RECT()
            info = Bar(ct.sizeof(Bar))
            check(rect_at(tool, attached, 0, ct.byref(rect)) and bar_info(tool, -3, 0, ct.byref(info)) and
                  rect.left == info.rect.left and rect.right > rect.left, "red not leading")
            self.record("theme", role=role, left=True, controls=[name for _, name in before])
            if group == "Search":
                check(api.post(tool, 0x112, 0xf100, None), "keyboard menu")
                time.sleep(0.15)
                check(api.post(tool, 0x100, 0x24, 1), "first item")
                time.sleep(0.1)
                selected = [i for i in range(len(row)) if menu_state(attached, i, 0x400) & 0x80]
                self.record("keyboard", selected=selected)
                check(selected == [0] and enabled(tool) and api.menu(tool) == attached, "red not selected")
                check(api.post(tool, 0x100, 0x0d, 1), "choose red")
            else:
                self.stop()
                api.validate(tool, pid)
                for hwnd in (tool, main):
                    check(not self.prop(hwnd, "Macdows.WindowStyler.Owner.v1") and
                          api.style(hwnd, -16) & 0xc00000 == 0xc00000, "native caption did not return")
                returned = [popup for _, _, _, popup in labels(api.menu(main)) if popup]
                check(not api.menu(tool) and returned == list(popups.values()) and before == children(tool),
                      "menu or tool controls changed at detach")
                self.record("restored", nativeCaptions=2, businessMenus=len(returned), toolControls=len(before))
                check(api.post(tool, 0x10, None, None), "dismiss tool")
            time.sleep(0.3)
            check(not visible(tool) and enabled(main) and visible(main), "tool did not dismiss")
            self.record("dismissed", role=role, mainEnabled=True)


def main(binary, dest):
    bind("SetProcessDpiAwarenessContext", I, P)(-4)
    desk = bind("GetThreadDesktop", P, U)(bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(bind("GetUserObjectInformationW", I, P, I, W, U, P)(desk, 2, text, ct.sizeof(text), None) and
          text.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    app = Path(os.environ["ProgramFiles(x86)"]) / "Dev-Cpp" / "devcpp.exe"
    check(hashlib.sha256(app.read_bytes()).hexdigest() ==
          "5e490f306cace14810c9fdabf7e30a2c2e1941bedd5e00c54b24e208926527e1", "editor changed")
    config = dest / "config"
    config.mkdir()
    source = dest / "sample.cpp"
    source.write_text("// temporary document\nint main() { return 0; }\n", encoding="ascii")
    (config / "devcpp.ini").write_text("[Options]\nFirst=0\nShowTipsOnStart=0\nAutoOpen=0\nLanguage=English.lng\n"
        "[CompilerSets]\n0=TDM-GCC 4.9.2 64-bit Release\n[CompilerSets_0]\ngcc.exe=gcc.exe\ng++.exe=g++.exe\n",
        encoding="ascii")
    session = Tools(api, dest, binary)
    try:
        session.start()
        # The editor path has an elevation compatibility preference.
        # This isolated editor runs with the caller's ordinary token.
        env = dict(os.environ, APPDATA=str(dest), LOCALAPPDATA=str(dest), USERPROFILE=str(dest),
                   HOME=str(dest), TEMP=str(dest), TMP=str(dest), __COMPAT_LAYER="RunAsInvoker")
        child = subprocess.Popen([app, "-c", config, source], cwd=dest, env=env)
        try:
            time.sleep(2.5)
            session.inspect_tools(child.pid)
        finally:
            for hwnd in list(visible_roots(child.pid)):
                if kind(hwnd) in ("TGotoLineForm", "TToolForm", "TMainForm"):
                    api.validate(hwnd, child.pid)
                    api.post(hwnd, 0x10, None, None)
            check(child.wait(timeout=5) == 0, "editor exit")
    finally:
        session.stop()


if __name__ == "__main__":
    main(*(Path(s).resolve(strict=True) for s in sys.argv[1:]))
