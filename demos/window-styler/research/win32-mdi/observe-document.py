"""Read stock MDI menu roles or explicitly compare an isolated merged title session."""
import ctypes as ct
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys
import time

user = ct.WinDLL("user32", use_last_error=True)
kernel = ct.WinDLL("kernel32", use_last_error=True)
P, U, I, W = ct.c_void_p, ct.c_uint, ct.c_int, ct.c_wchar_p


def bind(name, result, *args, dll=user):
    f = getattr(dll, name)
    f.restype, f.argtypes = result, args
    return f


class Item(ct.Structure):
    _fields_ = [(key, U) for key in ("size", "mask", "type", "state", "id")] + [
        ("submenu", P), ("checked", P), ("unchecked", P), ("data", P),
        ("label", P), ("length", U), ("bitmap", P)]


find = bind("FindWindowExW", P, P, P, W, W)
owner = bind("GetWindowThreadProcessId", U, P, ct.POINTER(U))
style = bind("GetWindowLongW", U, P, I)
menu = bind("GetMenu", P, P)
count = bind("GetMenuItemCount", I, P)
read = bind("GetMenuItemInfoW", I, P, U, I, ct.POINTER(Item))
send = bind("SendMessageTimeoutW", P, P, U, P, P, U, U, ct.POINTER(P))
zoomed = bind("IsZoomed", I, P)
post = bind("PostMessageW", I, P, U, P, P)


def check(valid, message):
    if not valid:
        raise RuntimeError(message)


def validate(hwnd, pid):
    current = U()
    thread = owner(hwnd, ct.byref(current))
    check(hwnd and thread and current.value == pid, "unexpected window owner")
    return thread


def document_tree(doc, pid):
    # Record only control structure, never query text or row contents.
    class_name = bind("GetClassNameW", I, P, W, I)
    control_id = bind("GetDlgCtrlID", I, P)
    get_rect = bind("GetWindowRect", I, P, ct.POINTER(I))
    nodes = []

    def visit(hwnd, parent):
        validate(hwnd, pid)
        name, rect = ct.create_unicode_buffer(256), (I * 4)()
        check(class_name(hwnd, name, len(name)) and get_rect(hwnd, rect), "control unavailable")
        idx = len(nodes)
        check(idx < 512, "unexpected document complexity")
        nodes.append(dict(parent=parent, role=name.value, id=control_id(hwnd),
                          style=hex(style(hwnd, -16)), exStyle=hex(style(hwnd, -20)), rect=list(rect)))
        child = None
        while child := find(hwnd, child, None, None):
            visit(child, idx)

    visit(doc, None)
    return nodes


def inspect(root, comparison=None, actions=False):
    desktop = ct.create_unicode_buffer(256)
    tid = bind("GetCurrentThreadId", U, dll=kernel)()
    desk = bind("GetThreadDesktop", P, U)(tid)
    check(bind("GetUserObjectInformationW", I, P, I, W, U, P)(
        desk, 2, desktop, ct.sizeof(desktop), None) and
        desktop.value.startswith("WindowChanger-StartupTest-Capture-"), "private desktop required")
    if actions == "initial":
        from startup_menu import Startup
        startup = Startup(sys.modules[__name__], root, comparison)
        try:
            startup.start()
            subprocess.run([comparison / "Win32MdiRuntimeTests.exe", "--initial-merge", root / "initial.log"],
                           cwd=comparison, check=True, timeout=15)
            startup.record("initial-merge", passed=True)
        finally:
            startup.stop()
        return
    image = Path(os.environ["ProgramFiles"]) / "Microsoft Office/root/Office16/MSQRY32.EXE"
    digest = hashlib.sha256(image.read_bytes()).hexdigest()
    check(digest == "bf30379fe629478380415664be73ea75a6d5a42a1ab3724e6cd14f745a805a7d", "image changed")
    data = root / "data"
    check(len(str(data)) < 75, "use a short output path for the legacy query reader")
    data.mkdir()
    (data / "sample.txt").write_text("Item,Units\nBlue,3\nGreen,8\n", encoding="ascii")
    (data / "schema.ini").write_text("[sample.txt]\nFormat=CSVDelimited\nColNameHeader=True\n"
        "Col1=Item Text Width 12\nCol2=Units Long\n", encoding="ascii")
    connection = ("DRIVER={Microsoft Access Text Driver (*.txt, *.csv)};"
                  f"DBQ={data};DefaultDir={data};Extensions=txt;ReadOnly=1;")
    query = data / "sample.dqy"
    sql = "SELECT Item, Units FROM [sample.txt]"
    if actions == "workspace":
        database = data / "local.accdb"
        subprocess.run(["powershell.exe", "-NoProfile", "-NonInteractive", "-Command", """
            $ErrorActionPreference='Stop'
            $catalog=New-Object -ComObject ADOX.Catalog
            [void]$catalog.Create("Provider=Microsoft.ACE.OLEDB.12.0;Data Source=$env:WC_TEST_DB")
            $db=$catalog.ActiveConnection
            [void]$db.Execute('CREATE TABLE Sample (Item TEXT(12), Units INTEGER)')
            [void]$db.Execute("INSERT INTO Sample VALUES ('Blue',3)")
            $db.Close()
        """], check=True, timeout=10, env=dict(os.environ, WC_TEST_DB=str(database)))
        connection = f"DRIVER={{Microsoft Access Driver (*.mdb, *.accdb)}};DBQ={database};ReadOnly=1;"
        sql = "SELECT Sample.Item, Sample.Units FROM Sample"
    query.write_text(f"XLODBC\n1\n{connection}\n{sql}\n", encoding="ascii")
    env = os.environ.copy()
    for key, relative in (("USERPROFILE", ""), ("LOCALAPPDATA", "AppData/Local"),
                          ("APPDATA", "AppData/Roaming"), ("TEMP", "AppData/Local/Temp")):
        path = root / "profile" / relative
        path.mkdir(exist_ok=True, parents=True)
        env[key] = str(path)
    env["TMP"] = env["TEMP"]
    if comparison is not None and actions not in ("runtime", "startup", "switch", "position", "refresh"):
        env["WC_MDI_OBSERVE_DESKTOP"] = desktop.value
        if actions == "trace":
            env["WC_MDI_TRACE"] = "1"
        else:
            env.pop("WC_MDI_TRACE", None)
    startup = None
    if actions == "refresh":
        from refresh_menu import Refresh
        startup = Refresh(sys.modules[__name__], root, comparison)
    elif actions == "position":
        from position_menu import Position
        startup = Position(sys.modules[__name__], root, comparison)
    elif actions == "popups":
        from switch_menu import BusinessPopups
        startup = BusinessPopups(sys.modules[__name__], root, comparison)
    elif actions == "empty":
        from switch_menu import EmptyWorkspace
        startup = EmptyWorkspace(sys.modules[__name__], root, comparison)
    elif actions == "workspace":
        from switch_menu import Workspace
        startup = Workspace(sys.modules[__name__], root, comparison)
    elif actions == "grid":
        from switch_menu import Grid
        startup = Grid(sys.modules[__name__], root, comparison)
    elif actions == "switch":
        from switch_menu import Switch
        startup = Switch(sys.modules[__name__], root, comparison)
    elif actions == "startup":
        from startup_menu import Startup
        startup = Startup(sys.modules[__name__], root, comparison)
    try:
        if startup:
            startup.start()
        child = subprocess.Popen([image, query], cwd=data, env=env)
    except BaseException:
        if startup:
            startup.stop()
        raise
    frame = None
    with (root / "stages.jsonl").open("x", encoding="utf8") as log:
        try:
            # Fixed settling interval for the offline query document.
            time.sleep(3)
            frame = find(None, None, "QMain", None)
            thread = validate(frame, child.pid)
            client = find(frame, None, "MDIClient", None)
            doc = find(client, None, "QQry", None)
            check(validate(client, child.pid) == validate(doc, child.pid) == thread, "mixed UI threads")
            check(style(doc, -20) & 0x40 and not zoomed(doc), "need a normal MDI document")

            if actions == "startup":
                (root / "document-tree.json").write_text(
                    json.dumps(document_tree(doc, child.pid), indent=2), encoding="utf8")

            def sample(stage, maximized):
                check(bool(zoomed(doc)) == maximized, "unexpected zoom state")
                bar = menu(frame)
                n = count(bar)
                check(1 <= n <= 64, "invalid menu")
                items = []
                for i in range(n):
                    info = Item(ct.sizeof(Item), 0x1a7)
                    check(read(bar, i, True, ct.byref(info)), "menu unavailable")
                    items.append(dict(type=info.type, state=info.state, id=info.id,
                                      bitmap=info.bitmap or 0, submenu=bool(info.submenu),
                                      data="document" if info.data == doc else "other" if info.data else "empty"))
                print(json.dumps(dict(stage=stage, sha256=digest, pid=child.pid, style=hex(style(doc, -16)),
                                      exStyle=hex(style(doc, -20)), zoom=maximized, items=items)), file=log, flush=True)

            sample("normal", False)
            if startup:
                startup.inspect(child.pid, frame, client, doc)
                return
            for msg, stage in ((0x225, "maximize"), (0x223, "restore")):
                check(validate(client, child.pid) == validate(doc, child.pid) == thread, "owner changed")
                check(send(client, msg, doc, None, 2, 1500, ct.byref(P())), "MDI request timed out")
                sample(stage, stage == "maximize")
                if (comparison is not None or actions) and stage == "maximize":
                    from compare_menus import compare
                    compare(sys.modules[__name__], root, comparison, child.pid, frame, client, doc, actions)
                    if actions:
                        break
        finally:
            if frame and child.poll() is None:
                validate(frame, child.pid)
                post(frame, 0x10, None, None)
            try:
                check(child.wait(timeout=5) == 0, "application exit")
            finally:
                if startup:
                    startup.stop()


if __name__ == "__main__":
    import argparse
    parser = argparse.ArgumentParser()
    parser.add_argument("root", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--compare-menus", type=Path)
    mode.add_argument("--document-actions", type=Path)
    mode.add_argument("--stock-actions", action="store_true")
    mode.add_argument("--trace-close", type=Path)
    mode.add_argument("--runtime-actions", type=Path)
    mode.add_argument("--startup-menu", type=Path)
    mode.add_argument("--switch-menu", type=Path)
    mode.add_argument('--popup-menu', type=Path)
    mode.add_argument('--empty-menu', type=Path)
    mode.add_argument('--workspace-menu', type=Path)
    mode.add_argument('--grid-menu', type=Path)
    mode.add_argument("--position-menu", type=Path)
    mode.add_argument("--refresh-menu", type=Path)
    mode.add_argument("--initial-merge", type=Path)
    args = parser.parse_args()
    if args.initial_merge:
        inspect(args.root.resolve(strict=True), args.initial_merge.resolve(strict=True), "initial")
        sys.exit(0)
    binary = args.compare_menus or args.document_actions
    actions = bool(args.document_actions or args.stock_actions)
    for path, mode in ((args.trace_close, "trace"), (args.runtime_actions, "runtime"),
                       (args.startup_menu, "startup"), (args.switch_menu, "switch"), (args.grid_menu, "grid"), (args.workspace_menu, "workspace"), (args.empty_menu, "empty"), (args.popup_menu, "popups"), (args.position_menu, "position"),
                       (args.refresh_menu, "refresh")):
        if path:
            binary, actions = path, mode
            break
    inspect(args.root.resolve(strict=True), binary.resolve(strict=True) if binary else None, actions)
