"""Exercise live frame refresh with an offline document already maximized."""
import ctypes as ct
from ctypes import wintypes as wt

from compare_menus import choose_light
from startup_menu import Startup


class Refresh(Startup):
    def after_merge(self, pid, frame, client, doc, items, merged):
        api = self.api
        thread = api.validate(frame, pid)
        bar = api.menu(frame)
        lease_key = "Macdows.WindowStyler.OwnerLease.v1"
        lease = self.prop(frame, lease_key)
        first = bool(api.zoomed(frame))
        bounds = api.bind("GetMenuItemRect", api.I, api.P, api.P, api.U, ct.POINTER(wt.RECT))

        def guard():
            api.check(api.validate(doc, pid) == api.validate(client, pid) == api.validate(frame, pid) == thread
                      and api.menu(frame) == bar and lease and self.prop(frame, lease_key) == lease,
                      "changed MDI session")

        def inspect(stage, expected):
            guard()
            row = self.row(frame)
            rect = wt.RECT()
            api.check(bounds(frame, bar, 0, ct.byref(rect)) and rect.right > rect.left, "native red bounds")
            self.record(stage, frameMaximized=bool(api.zoomed(frame)), childMaximized=bool(api.zoomed(doc)),
                        sameLights=row[:3] == merged[:3], samePopups=row[3:] == merged[3:],
                        redLeft=rect.left, lease=lease)
            api.check(bool(api.zoomed(frame)) == expected and api.zoomed(doc) and row == merged,
                      "refresh changed document, lights or application popups")

        def message(hwnd, msg, w=0):
            guard()
            api.check(api.send(hwnd, msg, w, None, 2, 3000, ct.byref(api.P())), "window request timed out")

        # Apply a transient restriction to the test frame only. The merged
        # document controls and business popups must keep their own state.
        state_at = api.bind("GetMenuState", api.U, api.P, api.U, api.U)
        enable = api.bind("EnableMenuItem", api.I, api.P, api.U, api.U)
        draw = api.bind("DrawMenuBar", api.I, api.P)
        guard()
        api.check(self.row(frame) == merged and not state_at(bar, 0, 0x400) & 3, "frame close unavailable")
        api.check(enable(bar, 0, 0x401) != -1, "cannot disable the frame command")
        try:
            message(frame, 0x031a)  # WM_THEMECHANGED, no desktop preference change
            inspect("theme", first)
            state = state_at(bar, 0, 0x400)
            self.record("frame-restriction", frameRed=state, documentRed=merged[0][3])
            api.check(state != 0xffffffff and state & 3 and not merged[0][3] & 3,
                      "frame restriction lost or leaked to document")
        finally:
            guard()
            api.check(self.row(frame) == merged and enable(bar, 0, 0x400) != -1 and draw(frame),
                      "failed to return the original frame permission")
        api.check(not state_at(bar, 0, 0x400) & 3, "frame restriction persisted after release")
        try:
            message(frame, 0x0112, 0xf120 if first else 0xf030)
            inspect("frame-resize", not first)
        finally:
            if bool(api.zoomed(frame)) != first:
                message(frame, 0x0112, 0xf030 if first else 0xf120)
        inspect("frame-return", first)
        choose_light(api, frame, thread, 2, merged[3][0], guard, self.record)
        guard()
        api.check(not api.zoomed(doc) and self.row(frame) == items, "green did not return the native business bar")
        for expected in (not first, first):
            choose_light(api, frame, thread, 2, None, guard, self.record)
            guard()
            api.check(bool(api.zoomed(frame)) == expected and not api.zoomed(doc) and self.row(frame) == items,
                      "frame green changed the document or business popups")
            state = api.bind("GetMenuState", api.U, api.P, api.U, api.U)(bar, 2, 0x400)
            self.record("frame-green", frameMaximized=expected, documentMaximized=False, popups=len(items),
                        greenState=state)
            api.check(not state & 3, "green kept an obsolete disabled state")
        message(client, 0x0225, doc)
        inspect("document-remerge", first)
        super().after_merge(pid, frame, client, doc, items, merged)
