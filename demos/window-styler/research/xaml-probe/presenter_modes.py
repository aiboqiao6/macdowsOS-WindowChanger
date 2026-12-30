"""Use only the private portable sample's local mode shortcuts on the runner desktop."""
import ctypes as ct
from ctypes import wintypes as wt
import json
import time


def exercise(frame, tid, api, check, external, run, start, allow_discovery=False):
    P, I, U, W = ct.c_void_p, ct.c_int, ct.c_uint, ct.c_wchar_p
    find = api("FindWindowExW", P, P, P, W, W)
    owner = api("GetWindowThreadProcessId", U, P, ct.POINTER(U))
    post = api("PostMessageW", I, P, U, P, P)
    rect = api("GetWindowRect", I, P, P)
    style = api("GetWindowLongW", I, P, I)
    prop = api("GetPropW", P, P, W)
    bridge = find(frame, None, "Windows.UI.Composition.DesktopWindowContentBridge", None)
    check(bridge, "missing content bridge")
    lease = prop(frame, "Macdows.WindowStyler.Owner.v1")

    def snapshot(phase):
        bounds = wt.RECT()
        check(owner(frame, None) == tid and rect(frame, ct.byref(bounds)), "lost test frame")
        state = dict(phase=phase, style=hex(style(frame, -16) & 0xffffffff),
                     size=[bounds.right-bounds.left, bounds.bottom-bounds.top],
                     adapter=prop(frame, "Macdows.WindowStyler.Adapter.v1"),
                     sameOwner=prop(frame, "Macdows.WindowStyler.Owner.v1") == lease)
        print(state, flush=True)
        with (run / "modes.jsonl").open("a", encoding="utf8") as log:
            print(json.dumps(state), file=log)
        return state

    def toggle(key):
        target = find(bridge, None, "Windows.UI.Input.InputSite.WindowClass", None)
        check(target and owner(target, None) == tid and owner(frame, None) == tid and
              find(frame, None, "Windows.UI.Composition.DesktopWindowContentBridge", None) == bridge,
              "input site changed")
        scan = api("MapVirtualKeyW", U, U, U)(key, 0)
        check(scan and post(target, 0x100, key, (scan << 16) | 1) and
              post(target, 0x101, key, (scan << 16) | 0xc0000001), "local shortcut dispatch")
        time.sleep(.48)

    check(lease or allow_discovery, "missing owner")
    if start != "cycle":
        check(snapshot(start + "-launch")["adapter"] == 296 or allow_discovery, "missing initial session")
        external("HiddenTitle")
        toggle({"fullscreen": 0x7a, "focus": 0x78}[start])
        returned = snapshot(start + "-first-title")
        external("ReturnedTitle")
        check(returned["adapter"] == 296 and (returned["sameOwner"] if lease else not returned["sameOwner"]),
              "missing or replaced session on first title")
        return

    initial = snapshot("windowed")
    external("ReturnedTitle")
    for mode, key in (("fullscreen", 0x7a), ("focus", 0x78)):
        toggle(key)
        during = snapshot(mode)
        external("HiddenTitle")
        toggle(key)
        returned = snapshot(mode + "-return")
        external("ReturnedTitle")
        check(during["sameOwner"] and returned["sameOwner"] and returned["adapter"] == 296,
              "mode switch lost the session")
        if mode == "fullscreen":
            check(during["size"] != initial["size"] and returned["size"] == initial["size"],
                  "fullscreen did not restore window dimensions")
