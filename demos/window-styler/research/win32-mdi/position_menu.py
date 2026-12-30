"""Exercise a temporary positional menu on the isolated offline MDI sample."""
import ctypes as ct

from compare_menus import choose_light
from startup_menu import Startup


class Position(Startup):
    def after_merge(self, pid, frame, client, doc, items, merged):
        api = self.api
        thread = api.validate(frame, pid)
        bar = api.menu(frame)
        owner = self.prop(frame, "Macdows.WindowStyler.Owner.v1")
        p, u, i = api.P, api.U, api.I

        class MenuInfo(ct.Structure):
            _fields_ = [("size", u), ("mask", u), ("style", u), ("height", u),
                        ("background", p), ("help", u), ("data", ct.c_size_t)]

        get = api.bind("GetMenuInfo", i, p, ct.POINTER(MenuInfo))
        put = api.bind("SetMenuInfo", i, p, ct.POINTER(MenuInfo))
        draw = api.bind("DrawMenuBar", i, p)
        info = MenuInfo(ct.sizeof(MenuInfo), 0x10)
        notify = 0x08000000

        def guard():
            api.check(api.validate(doc, pid) == api.validate(client, pid) == api.validate(frame, pid) == thread
                      and api.menu(frame) == bar and self.prop(frame, "Macdows.WindowStyler.Owner.v1") == owner,
                      "changed MDI owner or menu")

        def mode():
            guard()
            api.check(get(bar, ct.byref(info)), "cannot inspect bar style")
            return info.style

        def change(style):
            guard()
            info.style = style
            api.check(put(bar, ct.byref(info)) and draw(frame) and mode() == style, "menu style change failed")

        original = mode()
        api.check(not (original & notify), "expected an ordinary command menu")
        try:
            change(original | notify)
            current = self.row(frame)
            self.record("position", style=mode(), menu=current)
            api.check(current[3:] == merged[3:] and [x[1] for x in current[:3]] == [0xefe0, 0xefe1, 0xefe2],
                      "positional bar lost lights or business menus")
            choose_light(api, frame, thread, 2, current[3][0], guard, self.record)
            guard()
            api.check(not api.zoomed(doc) and self.row(frame) == items, "green did not restore document menu")
            api.check(api.send(client, 0x225, doc, None, 2, 2000, ct.byref(p())) and api.zoomed(doc),
                      "second merge")
            current = self.row(frame)
            self.record("remerge", style=mode(), menu=current)
            api.check(mode() == (original | notify) and current[3:] == merged[3:] and
                      [x[1] for x in current[:3]] == [0xefe0, 0xefe1, 0xefe2], "positional remerge")
        finally:
            if mode() != original:
                change(original)
        super().after_merge(pid, frame, client, doc, items, merged)
