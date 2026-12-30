"""Nested system property sheets on an inactive desktop. Never apply or change a setting."""
import ctypes as ct
import importlib
import os
from pathlib import Path
import subprocess
import sys
import time

sheet = importlib.import_module("check-certificate-pages")
api, check, visible = sheet.api, sheet.check, sheet.visible
P, I, U = api.P, api.I, api.U
item = api.bind("GetDlgItem", P, P, I)
owner = api.bind("GetWindow", P, P, U)
enabled = api.bind("IsWindowEnabled", I, P)


def exercise(session, process, colors=False, environment=False, sound=False, dropdown=False):
    # A device property sheet can run in a second RunDLL process. Only
    # accept its HWNDs after verifying that specific new dialog.
    pid = process.pid
    def send(hwnd, msg, w=0, l=0):
        api.validate(hwnd, pid)
        result = P()
        check(api.send(hwnd, msg, w, l, 2, 2200, ct.byref(result)), "message timeout")
        return result.value or 0

    def find(parent, cls, owned=None):
        hwnd = None
        while hwnd := api.find(parent, hwnd, cls, None):
            actual = U()
            if api.owner(hwnd, ct.byref(actual)) and actual.value == pid and visible(hwnd):
                if parent or not owned or owner(hwnd, 4) == owned:
                    return hwnd
        raise RuntimeError("missing " + cls)

    def buttons(page):
        child = None
        while child := api.find(page, child, "Button", None):
            if visible(child) and enabled(child) and api.style(child, -16) & 15 in (0, 1):
                label = ct.create_unicode_buffer(128)
                send(child, 0xd, len(label), ct.addressof(label))
                yield child, label.value

    def title(stage, hwnd, index=None, active=True):
        api.validate(hwnd, pid)
        tabs = page = None
        if index is not None:
            tabs = find(hwnd, "SysTabControl32")
            page = send(hwnd, 0x476)  # PSM_GETCURRENTPAGEHWND
            check(page and visible(page) and send(tabs, 0x130b) == index, "wrong visible page")
        bar = api.menu(hwnd)
        adapter = session.prop(hwnd, "Macdows.WindowStyler.Adapter.v1")
        timing = session.prop(hwnd, "Macdows.WindowStyler.AttachTiming.v1")
        ids = [sheet.menu_id(bar, i) for i in range(api.count(bar))]
        style = api.style(hwnd, -16)
        delta = None
        if bar:
            edge, cell = sheet.wt.POINT(), sheet.wt.RECT()
            check(sheet.to_screen(hwnd, ct.byref(edge)) and sheet.menu_rect(hwnd, bar, 0, ct.byref(cell))
                  and cell.right > cell.left, "missing lamp bounds")
            delta = cell.left - edge.x
        session.record(stage, hwnd=hwnd, page=page, selected=index, count=send(tabs, 0x1304) if tabs else None,
                       enabled=enabled(hwnd), adapter=adapter, timing=timing, bar=bar, ids=ids,
                       style=hex(style), leftOffset=delta)
        if active:
            expected = [0xefa0, 0xefa3]
            if colors and hwnd == main:
                expected.append(0xefa4)
            check(adapter == 301 and timing == 1 and ids == expected and delta == 0
                  and style & 0xc00000 == 0x800000, "missing leftmost close or original caption")
        else:
            check(not adapter and not bar and style & 0xc00000 == 0xc00000, "caption not restored")
        return page, bar

    def red_close(popup):
        bar = api.menu(popup)
        for msg, w, l in [(0x211, 0, 0), (0x11f, 0x8000efa0, bar),
                          (0x11f, 0xffff0000, 0), (0x212, 0, 0), (0x111, 0xefa0, 0)]:
            check(api.post(popup, msg, w, l), "queue red lamp selection")
        time.sleep(.45)

    def cancel(hwnd):
        key = item(hwnd, 2)
        api.validate(key, pid)
        check(visible(key) and enabled(key) and api.post(key, 0xf5, None, None), "cancel")
        time.sleep(.32)

    check(api.bind("WaitForInputIdle", U, P, U)(int(process._handle), 5000) == 0, "startup")
    time.sleep(.65)
    main = find(None, "#32770")
    if sound:
        def properties(page):
            key, = [h for h, name in buttons(page) if name in ("属性(&P)", "&Properties", "Properties")]
            check(api.post(key, 0xf5, 0, 0), "open properties")
            time.sleep(.75)

        def dialogs():
            h, result = None, set()
            while h := api.find(None, h, "#32770", None):
                if visible(h):
                    result.add(h)
            return result

        first, main_bar = title("playback", main, 0)
        devices = find(first, "SysListView32")
        count = send(devices, 0x1004)
        check(count > 0, "no playback endpoints")
        # Select the top entry. Never retrieve its name or change the default.
        send(devices, 0x100, 0x24, 1)
        send(devices, 0x101, 0x24, 0xc0000001)
        check(send(devices, 0x1032) == 1 and send(devices, 0x100c, -1, 2) == 0, "select endpoint")
        properties(first)
        endpoint = find(None, "#32770", main)
        second = title("endpoint", endpoint, 0)
        check(enabled(endpoint) and not enabled(main), "expected modal endpoint")
        old = dialogs()
        properties(second[0])
        hardware, = dialogs() - old
        peer = U()
        check(api.owner(hardware, ct.byref(peer)) and peer.value != process.pid, "expected independent host")
        pid = peer.value
        handle = api.bind("OpenProcess", P, U, I, U, dll=api.kernel)(0x1000, False, pid)
        check(handle, "read peer image name")
        try:
            name = ct.create_unicode_buffer(1024)
            query = api.bind("QueryFullProcessImageNameW", I, P, U, api.W, P, dll=api.kernel)
            check(query(handle, 0, name, ct.byref(U(len(name)))) and
                  Path(name.value).samefile(process.args[0]), "unexpected hardware host")
        finally:
            api.bind("CloseHandle", I, P, dll=api.kernel)(handle)
        api.validate(owner(hardware, 4), pid)
        tabs = find(hardware, "SysTabControl32")
        check(send(tabs, 0x1304) >= 2 and not enabled(main) and enabled(endpoint) and enabled(hardware),
              "independent window changed modality")
        original, bar = title("hardware", hardware, 0)
        session.record("peers", sound=process.pid, hardware=pid, endpoints=count, mainEnabled=enabled(main),
                       endpointEnabled=enabled(endpoint), hardwareEnabled=enabled(hardware))
        send(hardware, 0x211)
        send(hardware, 0x11f, 0x8000efa0, bar)
        send(tabs, 0x1330, 1)
        current, new_bar = title("next-page", hardware, 1)
        check(current != original and new_bar == bar, "hardware page or title")
        send(hardware, 0x11f, 0x8000efa0, bar)
        for msg, w in ((0x11f, 0xffff0000), (0x212, 0), (0x111, 0xefa0)):
            check(api.post(hardware, msg, w, 0), "dispatch previous selection")
        time.sleep(.32)
        check(visible(hardware) and enabled(hardware), "previous red closed hardware properties")
        send(hardware, 0x31a)
        check(title("hardware-theme", hardware, 1) == (current, bar), "hardware title changed")
        red_close(hardware)
        pid = process.pid
        check(not visible(hardware) and enabled(endpoint) and not enabled(main), "peer close affected parent")
        for h in (main, endpoint):
            send(h, 0x31a)
        check(title("endpoint-theme", endpoint, 0) == second and
              title("owner-theme", main, 0) == (first, main_bar), "lost endpoint or playback")
        red_close(endpoint)
        check(not visible(endpoint) and enabled(main) and find(first, "SysListView32") == devices and
              send(devices, 0x1004) == count and send(devices, 0x100c, -1, 2) == 0, "playback list changed")
        session.stop()
        check(title("playback-restored", main, 0, False)[0] == first and
              find(first, "SysListView32") == devices and send(devices, 0x100c, -1, 2) == 0,
              "lost playback selection on detach")
    elif environment:
        # Only use the user list. Never retrieve rows, edit values or accept a dialog.
        lists = [item(main, k) for k in (402, 400)]
        launch = item(main, 412)
        check(all(h and visible(h) for h in lists) and launch and enabled(launch)
              and launch in [h for h, text in buttons(main) if text in
                             ("新建(&N)...", "&New...", "Ne&w...", "&New…")], "user New unavailable")
        initial = title("two-lists", main)
        if environment == "path-list":
            # Use the list's incremental search without retrieving cell contents.
            for key in "path":
                send(lists[0], 0x102, ord(key), 1)
            change = item(main, 413)
            check(change and enabled(change) and change in [h for h, text in buttons(main)
                  if text in ("编辑(&E)...", "&Edit...", "&Edit…")], "missing edit command")
            check(api.post(change, 0xf5, 0, 0), "open list editor")
            time.sleep(.45)
            popup = find(None, "#32770", main)
            view = item(popup, 110)
            actions = [item(popup, k) for k in range(111, 118)]
            check(view and visible(view) and enabled(view) and all(actions)
                  and not enabled(main) and enabled(popup), "expected single-list editor")
            editor = title("one-list", popup)
            states = [enabled(h) for h in actions]
            send(popup, 0x31a)
            check(title("list-theme", popup) == editor and item(popup, 110) == view
                  and [item(popup, k) for k in range(111, 118)] == actions
                  and [enabled(h) for h in actions] == states, "editor actions changed")
            session.record("list-actions", enabled=states)
            red_close(popup)
            check(not visible(popup) and enabled(main) and title("list-return", main) == initial
                  and enabled(change), "edit return")
            session.stop()
            title("owner-restored", main, active=False)
        else:
            for cycle in range(2):
                check(api.post(launch, 0xf5, 0, 0), "open blank editor")
                time.sleep(.45)
                popup = find(None, "#32770", main)
                fields = [item(popup, k) for k in (101, 103)]
                check(all(h and visible(h) and enabled(h) for h in fields)
                      and not enabled(main) and enabled(popup), "modal text fields")
                editor = title("reopen" if cycle else "blank-editor", popup)
                if not cycle:
                    for h in (main, popup):
                        send(h, 0x31a)
                    check(title("owner-theme", main) == initial and title("editor-theme", popup) == editor
                          and fields == [item(popup, k) for k in (101, 103)], "theme changed layout")
                    red_close(popup)
                    check(not visible(popup) and enabled(main) and title("return", main) == initial, "red return")
                else:
                    session.stop()
                    title("editor-restored", popup, active=False)
                    title("owner-restored", main, active=False)
                    check(not enabled(main) and enabled(popup), "modal state on detach")
                    cancel(popup)
                check(enabled(main) and enabled(launch) and lists == [item(main, k) for k in (402, 400)],
                      "owner lists changed")
    elif colors:
        tabs = find(main, "SysTabControl32")
        original = send(tabs, 0x130b)
        first = title("initial", main, original)
        selected = 0
        if original != selected:
            send(tabs, 0x1330, selected)
        initial = title("general", main, selected)
        launch = item(initial[0], 1483)
        check(launch and launch in [h for h, name in buttons(initial[0])
              if name in ("颜色(&O)", "C&olors", "C&olors...")], "missing colors button")
        check(api.post(launch, 0xf5, 0, 0), "open colors")
        time.sleep(.4)
        palette = find(None, "#32770", main)
        before = title("palette", palette)
        swatches = [item(palette, k) for k in range(108, 113)]
        check(all(h and visible(h) and api.style(h, -16) & 15 == 11 for h in swatches),
              "missing owner-drawn swatches")
        states = [enabled(h) for h in swatches]
        session.record("modal", main=enabled(main), page=enabled(initial[0]), palette=enabled(palette), states=states)
        check(not enabled(main) and enabled(palette), "modal colors")
        # Only toggle the draft in this modal. Restore it before cancelling.
        defaults = item(palette, 107)
        if not any(states):
            check(send(defaults, 0xf0) == 1, "expected Windows colors")
            send(defaults, 0xf5)
        draft = [enabled(h) for h in swatches]
        session.record("draft", enabled=draft)
        check(any(draft), "no enabled swatch")
        check(api.post(swatches[draft.index(1)], 0xf5, 0, 0), "open color chooser")
        time.sleep(.45)
        chooser = find(None, "#32770", palette)
        current = title("chooser", chooser)
        check(not enabled(main) and not enabled(palette) and enabled(chooser), "modal chain")
        for hwnd in (main, palette, chooser):
            send(hwnd, 0x31a)
        check(title("general-theme", main, selected) == initial and title("palette-theme", palette) == before
              and title("chooser-theme", chooser) == current, "theme changed a title")
        red_close(chooser)
        check(not visible(chooser) and enabled(palette) and not enabled(main)
              and title("palette-return", palette) == before, "chooser return")
        check(draft == [enabled(h) for h in swatches], "draft changed")
        if not any(states):
            send(defaults, 0xf5)
            check(send(defaults, 0xf0) == 1, "restore Windows colors")
        check(swatches == [item(palette, k) for k in range(108, 113)]
              and states == [enabled(h) for h in swatches], "swatches changed")
        session.record("swatches", enabled=states)
        red_close(palette)
        check(not visible(palette) and enabled(main) and title("general-return", main, selected) == initial
              and enabled(launch), "palette return")
        if original != selected:
            send(tabs, 0x1330, original)
        check(title("back", main, original) == first, "original page unavailable")
        session.stop()
        check(title("restored", main, original, False)[0] == first[0], "lost original page")
    else:
        initial = title("formats", main, 0)
        for cycle in range(1 if dropdown else 2):
            key, = [h for h, label in buttons(initial[0])
                    if label in ("其他设置(&D)...", "&Additional settings...", "A&dditional settings...")]
            check(api.post(key, 0xf5, None, None), "open nested sheet")
            time.sleep(.5)
            popup = find(None, "#32770", main)
            check(not enabled(main) and enabled(popup), "modal relationship")
            tabs = find(popup, "SysTabControl32")
            count = send(tabs, 0x1304)
            check(4 <= count <= 6, "unexpected format pages")
            first, bar = title("reopen" if cycle else "nested", popup, 0)
            if dropdown:
                # TCM_SETCURSEL changes the tab index without notifying the
                # sheet. Restore the index before dispatching the old close.
                send(popup, 0x211)
                send(popup, 0x11f, 0x8000efa0, bar)
                check(send(tabs, 0x130c, 1) == 0 and send(tabs, 0x130b) == 1 and
                      send(tabs, 0x130c, 0) == 1, "direct tab selection round trip")
                send(popup, 0x11f, 0x8000efa0, bar)
                send(popup, 0x11f, 0xffff0000)
                check(api.post(popup, 0x212, 0, 0) and api.post(popup, 0x111, 0xefa0, 0), "old tab close")
                time.sleep(.32)
                check(visible(popup) and enabled(popup) and not enabled(main) and
                      title("direct-tab-return", popup, 0) == (first, bar), "old close crossed tab selection")
                combo = find(first, "ComboBox")
                check(enabled(combo) and send(combo, 0x146) > 0 and not send(combo, 0x157), "combo state")
                selection = send(combo, 0x147)
                for queued in (False, True):
                    send(popup, 0x211)
                    send(popup, 0x11f, 0x8000efa0, bar)
                    if queued:
                        send(popup, 0x11f, 0xffff0000)
                        send(popup, 0x212)
                    send(combo, 0x14f, 1)  # CB_SHOWDROPDOWN
                    check(send(combo, 0x157), "list did not open")
                    send(combo, 0x14f, 0)
                    check(not send(combo, 0x157) and send(combo, 0x147) == selection, "selection changed")
                    if not queued:
                        send(popup, 0x11f, 0x8000efa0, bar)
                        send(popup, 0x11f, 0xffff0000)
                        check(api.post(popup, 0x212, 0, 0), "menu exit")
                    check(api.post(popup, 0x111, 0xefa0, 0), "old close")
                    time.sleep(.32)
                    session.record("old-close", queued=queued, expanded=True, selectionKept=True,
                                   visible=visible(popup), ownerEnabled=enabled(main))
                    check(visible(popup) and enabled(popup) and not enabled(main), "old close crossed dropdown")
                send(popup, 0x31a)
                check(title("page-theme", popup, 0) == (first, bar) and find(first, "ComboBox") == combo and
                      send(combo, 0x147) == selection, "page or selection changed")
                red_close(popup)
                check(not visible(popup) and enabled(main) and title("fresh-close", main, 0) == initial,
                      "new close failed")
                session.stop()
                check(title("owner-restored", main, 0, False)[0] == initial[0], "owner page lost")
            elif not cycle:
                send(tabs, 0x1330, count - 1)  # TCM_SETCURFOCUS
                send(popup, 0x31a)  # WM_THEMECHANGED
                current, after = title("nested-theme", popup, count - 1)
                check(current != first and after == bar, "title replaced or page did not switch")
                red_close(popup)
                check(not visible(popup) and enabled(main) and title("return", main, 0) == initial,
                      "red lamp did not return to the original page")
            else:
                session.stop()
                check(title("nested-restored", popup, 0, False)[0] == first and not enabled(main),
                      "modal state lost on detach")
                cancel(popup)
                check(enabled(main) and title("owner-restored", main, 0, False)[0] == initial[0],
                      "original page not restored")
    cancel(main)
    result = process.wait(timeout=5)
    session.record("exit", result=result)
    check(result == 0, "host exit")


def main(binary, dest, colors=False, environment=False, sound=False, dropdown=False):
    name = ct.create_unicode_buffer(256)
    desktop = api.bind("GetThreadDesktop", P, U)(api.bind("GetCurrentThreadId", U, dll=api.kernel)())
    check(api.bind("GetUserObjectInformationW", I, P, I, api.W, U, P)(desktop, 2, name, ct.sizeof(name), None)
          and name.value.startswith("WindowChanger-StartupTest-Capture-"), "isolated desktop required")
    api.bind("SetProcessDpiAwarenessContext", I, P)(-4)
    session = sheet.Startup(api, dest, binary)
    wow = dropdown and ct.sizeof(P) == 8 and "StyleHook=MacdowsStyleHook32-" in (
        binary / "adapters.ini").read_text(encoding="utf-8-sig")
    app = Path(os.environ["WINDIR"]) / ("SysWOW64" if wow else "System32") / "rundll32.exe"
    if dropdown:
        session.record("host", path=str(app))
    try:
        session.start()
        args = ["sysdm.cpl,EditEnvironmentVariables"] if environment else [
            "shell32.dll,Control_RunDLL", "mmsys.cpl" if sound else "inetcpl.cpl" if colors else "intl.cpl"]
        child = subprocess.Popen([app, *args], cwd=app.parent)
        try:
            exercise(session, child, colors, environment, sound, dropdown)
        finally:
            if child.poll() is None:
                child.terminate()
                child.wait(timeout=5)
    finally:
        session.stop()


if __name__ == "__main__":
    main(*(Path(arg).resolve(strict=True) for arg in sys.argv[1:3]), colors=sys.argv[3:] == ["--colors"],
         sound=sys.argv[3:] == ["--sound"], dropdown=sys.argv[3:] == ["--page-dropdown"],
         environment="path-list" if sys.argv[3:] == ["--path-list"] else sys.argv[3:] == ["--environment"])
