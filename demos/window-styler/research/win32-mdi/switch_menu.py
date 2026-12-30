"""Installed MDI document switching on an inactive test desktop."""
import ctypes as ct
import time

from compare_menus import choose_light, menu_entries
from startup_menu import Startup


class Switch(Startup):
    def after_merge(self, pid, frame, client, doc, items, merged):
        api = self.api
        thread = api.validate(frame, pid)
        lease = self.prop(frame, "Macdows.WindowStyler.Owner.v1")
        data = self.root / "data"
        peer_path = data / "peer.dqy"
        peer_path.write_text((data / "sample.dqy").read_text(encoding="ascii").replace(
            "SELECT Item, Units", "SELECT Units, Item"), encoding="ascii")
        p, u, i, w = api.P, api.U, api.I, api.W
        menu_text = api.bind("GetMenuStringW", i, p, u, w, i, u)
        title = api.bind("GetWindowTextW", i, p, w, i)
        exists = api.bind("IsWindow", i, p)
        get_id = api.bind("GetDlgCtrlID", i, p)
        text = ct.create_unicode_buffer(256)

        def caption(hwnd):
            api.validate(hwnd, pid)
            api.check(title(hwnd, text, len(text)), "empty caption")
            return text.value

        file = items[0][0]
        choices = []
        for pos in range(api.count(file)):
            info = api.Item(ct.sizeof(api.Item), 0x107)
            api.check(api.read(file, pos, True, ct.byref(info)), "file item")
            menu_text(file, pos, text, len(text), 0x400)
            label = text.value.split("\t")[0].replace("&", "").casefold()
            if label.startswith(("打开", "open")) and not info.submenu and not (info.state & 3):
                choices.append((info.id, label))
        self.record("open", choices=choices, first=caption(doc), frame=caption(frame))
        api.check(len(choices) == 1 and choices[0][0], "need a unique enabled File/Open")
        api.check(api.post(frame, 0x111, choices[0][0], None), "file open")
        time.sleep(0.8)
        dialog = api.find(None, None, "#32770", None)
        api.check(api.validate(dialog, pid) == thread, "open dialog")
        try:
            api.check(caption(dialog) in ("打开查询", "Open Query"), "unexpected modal dialog")
            combo = api.find(dialog, None, "ComboBoxEx32", None)
            inner = api.find(combo, None, "ComboBox", None) if combo else None
            entry = api.find(inner, None, "Edit", None) if inner else None
            accept = api.bind("GetDlgItem", p, p, i)(dialog, 1)
            api.check(api.validate(entry, pid) == api.validate(accept, pid) == thread and
                      get_id(entry) == 1148 and caption(accept).startswith(("打开", "Open")), "filename controls")
            path = ct.create_unicode_buffer(str(peer_path))
            ok = p()
            api.check(api.send(entry, 0xc, None, path, 2, 1500, ct.byref(ok)) and ok.value, "local filename")
            api.check(api.post(accept, 0xf5, None, None), "submit query")
            time.sleep(1.5)
            api.check(not exists(dialog), "query dialog did not close")
        finally:
            if exists(dialog):
                api.validate(dialog, pid)
                api.post(dialog, 0x10, None, None)

        def request(message, target=None):
            api.check(api.validate(client, pid) == api.validate(frame, pid) == thread, "changed frame")
            result = p()
            api.check(api.send(client, message, target, None, 2, 2000, ct.byref(result)), "MDI request")
            return result.value

        def verify(stage, target, filename):
            active = request(0x229)
            line = self.row(frame)
            raw = menu_entries(api, api.menu(frame))[4:]
            owner = self.prop(frame, "Macdows.WindowStyler.Owner.v1")
            self.record(stage, document=target, active=active, title=caption(frame), name=caption(target),
                        zoom=bool(api.zoomed(target)), owner=owner, menu=line, icon=raw[3].data if len(raw) > 3 else None)
            api.check(active == target and api.zoomed(target) and filename == caption(target) and
                      filename in caption(frame), "wrong active document or title")
            api.check(line[4:] == items and [x[1] for x in line[:3]] == [0xefe0, 0xefe1, 0xefe2] and
                      line[3][4] == 1 and raw[3].data == target and owner == lease, "menu did not follow document")
            return line

        peer = request(0x229)
        api.check(peer != doc and api.validate(peer, pid) == thread and caption(peer) == peer_path.name,
                  "second document not opened")
        self.record("opened", peer=peer, zoom=bool(api.zoomed(peer)), first=doc, frame=caption(frame))
        if not api.zoomed(peer):
            request(0x225, peer)
        second = verify("second", peer, peer_path.name)
        request(0x222, doc)
        first = verify("first-again", doc, "sample.dqy")
        request(0x222, peer)
        current = verify("second-again", peer, peer_path.name)
        api.check(first[3] == merged[3] and second[3] == current[3] and first[3] != second[3],
                  "lost document menu identity")

        if isinstance(self, Grid):
            return self.check_grid(pid, frame, doc, peer, request, items)

        def guard():
            api.check(api.validate(peer, pid) == thread and api.zoomed(peer) and request(0x229) == peer and
                      caption(peer) == peer_path.name, "menu moved to another document")

        choose_light(api, frame, thread, 0, current[3][0], guard, self.record)
        api.check(not exists(peer) and api.validate(doc, pid) == thread, "red did not close just the peer")
        last = verify("after-red", doc, "sample.dqy")
        super().after_merge(pid, frame, client, doc, items, last)


class Grid(Switch):
    def check_grid(self, pid, frame, doc, peer, request, items):
        api = self.api

        def inspect(target, stage):
            api.validate(target, pid)
            tree = api.document_tree(target, pid)
            direct = [node for node in tree if node['parent']==0]
            bars = [n for n in direct if n['role']=='ToolbarWindow32']
            bodies = [n for n in direct if n['id']==0 and int(n['style'],16)&0x10000000]
            self.record(stage, doc=target, style=tree[0]['style'], children=direct)
            api.check(len(bars)==len(bodies)==1 and len(direct)==4 and
                      sum(n['id']==0 for n in direct)==3 and
                      api.style(target,-16)&0xc00000==0x800000, 'ordinary title or original view missing')
            bar = api.find(target,None,'ToolbarWindow32',None)
            count = api.P()
            b, v = bars[0]['rect'], bodies[0]['rect']
            api.check(api.send(bar,0x418,None,None,2,1500,ct.byref(count)) and count.value==4 and
                      b[0]==v[0] and b[2]==v[2] and b[1]<b[3]==v[1]<v[3], 'toolbar and grid overlap')
            return bar

        request(0x223,peer)
        bar = inspect(peer,'ordinary-peer')
        original = inspect(doc,'ordinary-first')
        api.check(api.send(peer,0x31a,None,None,2,1500,ct.byref(api.P())) and
                  inspect(peer,'theme')==bar,'toolbar changed')
        # Only the test synthesizes pointer input. Read the toolbar's own
        # uniform button extent and verify which command actually took it.
        def message(target, msg, w=0, l=0):
            value = api.P()
            api.check(api.send(target, msg, w, l, 2, 1500, ct.byref(value)), 'toolbar input')
            return value.value or 0

        size = message(bar, 0x43a)  # TB_GETBUTTONSIZE
        width, height = size & 0xffff, size >> 16
        api.check(width and height, 'empty toolbar button')
        point = (height // 2 << 16) | (2 * width + width // 2)
        message(bar, 0x201, 1, point)
        api.check(message(bar, 0x40b, 0xefa2), 'green was not pressed')
        message(frame, 0x211, 1)
        api.check(not message(bar, 0x40b, 0xefa2), 'menu did not release green')
        message(frame, 0x212, 1)
        message(bar, 0x202, 0, point)
        time.sleep(.2)
        api.check(not api.zoomed(peer) and inspect(peer, 'after-menu') == bar, 'stale green')
        api.check(api.post(peer,0x111,0xefa2,bar),'green')
        time.sleep(.3)
        api.check(api.zoomed(peer) and request(0x229)==peer and self.row(frame)[4:]==items,'green target')
        request(0x223,peer)
        api.check(inspect(peer,'after-green')==bar and api.post(peer,0x111,0xefa0,bar),'red')
        time.sleep(.5)
        api.check(not api.bind('IsWindow',api.I,api.P)(peer) and inspect(doc,'survivor')==original,'red target')
        self.stop()
        tree=api.document_tree(doc,pid)
        self.record('handback',children=[n for n in tree if n['parent']==0])
        api.check(api.style(doc,-16)&0xc00000==0xc00000 and not api.find(doc,None,'ToolbarWindow32',None)
                  and self.row(frame)==items,'ordinary handback')
        self.record('finish',grid=True,businessMenusPreserved=len(items))


class Workspace(Startup):
    """Toggle the offline query's own View commands, preserving the split."""
    def dialogs(self, pid, frame, doc, items, view):
        api = self.api
        owner = api.bind("GetWindow", api.P, api.P, api.U)
        enabled = api.bind("IsWindowEnabled", api.I, api.P)
        active = api.bind("GetLastActivePopup", api.P, api.P)
        visible = api.bind("IsWindowVisible", api.I, api.P)
        thread = api.validate(frame, pid)
        for role, command in [('properties', 45), ('sql', 41)]:
            entry, = [i for i in menu_entries(api, view) if i.id == command and not i.submenu]
            api.check(not (entry.state & 3) and api.post(frame, 0x111, command, 0), 'View dialog command')
            time.sleep(.4)
            dialog = active(frame)
            api.check(dialog != frame and api.validate(dialog, pid) == thread and
                      owner(dialog, 4) == frame and visible(dialog) and not enabled(frame), 'unexpected modal window')
            try:
                tree = api.document_tree(dialog, pid)
                ids = [i.id for i in menu_entries(api, api.menu(dialog))] if api.menu(dialog) else []
                adapter = self.prop(dialog, "Macdows.WindowStyler.Adapter.v1")
                self.record(role, adapter=adapter, ids=ids, tree=tree)
                api.check(adapter == 301 and ids == [0xefa0, 0xefa3] and
                          api.style(dialog, -16) & 0xc00000 == 0x800000, 'modal title')
                body = {(n['role'], n['id']) for n in tree if n['parent'] == 0 and
                        int(n['style'], 16) & 0x18000000 == 0x10000000}
                controls = {('Button', 3000), ('Button', 3001)} if role == 'properties' else {('Edit', 1990)}
                api.check(controls | {('Button', 1), ('Button', 2)} <= body, 'missing dialog controls')
                def guard():
                    api.check(api.validate(dialog, pid) == thread and owner(dialog, 4) == frame and
                              not enabled(frame) and active(frame) == dialog, 'modal owner changed')
                choose_light(api, dialog, thread, 0, None, guard, self.record)
                api.check(not visible(dialog), 'dialog red did not close')
            finally:
                if visible(dialog) and api.validate(dialog, pid) == thread and owner(dialog, 4) == frame:
                    api.check(api.post(dialog, 0x10, 0, 0), 'dismiss test dialog')
                    time.sleep(.25)
            api.check(not visible(dialog) and enabled(frame) and self.row(frame) == items and
                      api.find(doc, None, 'ToolbarWindow32', None) == self.bar, 'modal handback')

    def hide_results(self, pid, frame, doc, items, stage, panes):
        # This version has no View command for the result pane. Exercise
        # the actual show/hide messages only on our isolated scratch query.
        api = self.api
        def bounds():
            return [(n['role'], n['rect']) for n in api.document_tree(doc, pid)
                    if n['role'] in ('ToolbarWindow32', 'QDsk', 'QGrid', 'QEcl', 'ListBox') and
                    int(n['style'], 16) & 0x10000000]
        original = bounds()
        result = api.find(doc, None, 'QDGrid', None)
        api.validate(result, pid)
        show = api.bind('ShowWindowAsync', api.I, api.P, api.I)
        api.check(show(result, 0), 'hide scratch result pane')
        try:
            time.sleep(.15)
            api.check(not (api.style(result, -16) & 0x10000000), 'results still visible')
            api.check(self.sample(pid, doc, stage, panes, results=False) == self.bar and
                      bounds() == original, 'pane or title moved while hiding results')
        finally:
            api.check(show(result, 8), 'restore result pane')
            time.sleep(.15)
        api.check(api.style(result, -16) & 0x10000000 and bounds() == original and
                  self.row(frame) == items, 'result pane or business menus changed')

    def sample(self, pid, doc, stage, panes, results=True, empty=False):
        api = self.api
        tree = api.document_tree(doc, pid)
        visible = [n for n in tree if n['parent'] == 0 and int(n['style'], 16) & 0x10000000]
        visible.sort(key=lambda n: n['rect'][1])
        self.record(stage, style=tree[0]['style'], views=visible, tree=tree)
        bar = api.find(doc, None, 'ToolbarWindow32', None)
        count = api.P()
        api.check(bar and api.send(bar, 0x418, 0, 0, 2, 1500, ct.byref(count)) and count.value == 4
                  and api.style(doc, -16) & 0xc00000 == 0x800000, 'missing document title')
        expected = ['ToolbarWindow32', *panes] + (['QDGrid'] if results else [])
        api.check([n['role'] for n in visible] == expected
                  and visible[0]['id'] == 0xe818 and all(not n['id'] for n in visible[1:]), 'pane identity')
        boxes = [n['rect'] for n in visible]
        api.check(all(r[1] < r[3] for r in boxes) and all(a[3] <= b[1] for a,b in zip(boxes, boxes[1:])),
                  'overlapping workspace')
        if empty:
            api.check(not any(n['parent'] is not None and tree[n['parent']]['role'] == 'QDsk'
                              for n in tree), 'unexpected design child')
        else:
            api.check(any(n['role'] == 'ListBox' and tree[n['parent']]['role'] == 'QEcl' for n in tree),
                      'missing field list')
        return bar

    def inspect(self, pid, frame, client, doc):
        if self.prop(frame, 'Macdows.WindowStyler.Owner.v1'):
            self.bar = self.sample(pid, doc, 'initial', ['QDsk'])
        super().inspect(pid, frame, client, doc)

    def after_merge(self, pid, frame, client, doc, items, merged):
        api = self.api
        text = ct.create_unicode_buffer(128)
        read = api.bind('GetMenuStringW', api.I, api.P, api.U, api.W, api.I, api.U)

        def message(target, msg, w=0, l=0):
            api.validate(target, pid)
            api.check(api.send(target, msg, w, l, 2, 1800, ct.byref(api.P())), 'workspace request')

        def label(menu, pos):
            read(menu, pos, text, len(text), 0x400)
            return text.value.split('\t')[0].split('(')[0].replace('&', '').strip().lower()

        message(client, 0x223, doc)
        view, = [sub for i, (sub, *_) in enumerate(items)
                 if label(api.menu(frame), i + 4) in ('视图', 'view')]
        commands = {label(view, i): entry.id for i, entry in enumerate(menu_entries(api, view))
                    if not entry.submenu and entry.id}
        tables, = [v for k, v in commands.items() if k in ('表', 'tables')]
        criteria, = [v for k, v in commands.items() if k in ('条件', 'criteria')]

        message(doc, 0x31a)
        api.check(self.sample(pid, doc, 'theme', ['QDsk']) == self.bar, 'replacement bar')
        message(frame, 0x117, view, 4 + next(i for i, row in enumerate(items) if row[0] == view))
        try:
            self.dialogs(pid, frame, doc, items, view)
            self.hide_results(pid, frame, doc, items, 'design-no-results', ['QDsk'])
            for stage, cmd, panes in [('results', tables, []), ('criteria-results', criteria, ['QGrid']),
                                      ('all', tables, ['QDsk', 'QGrid']), ('tables-results', criteria, ['QDsk'])]:
                api.check(api.post(frame, 0x111, cmd, 0), 'View command')
                time.sleep(.25)
                api.check(self.sample(pid, doc, stage, panes) == self.bar and
                          self.row(frame) == items, 'title or menu replaced')
                if stage == 'all':
                    self.hide_results(pid, frame, doc, items, 'all-no-results', panes)
            self.stop()
            api.check(api.style(doc, -16) & 0xc00000 == 0xc00000 and
                      not api.find(doc, None, 'ToolbarWindow32', None) and self.row(frame) == items,
                      'workspace handback')
        finally:
            # Toggling views marks this isolated scratch query as modified.
            api.check(api.post(doc, 0x10, 0, 0), 'close temporary query')
            time.sleep(.4)
            prompt = api.find(None, None, '#32770', None)
            if prompt:
                api.validate(prompt, pid)
                no = api.bind('GetDlgItem', api.P, api.P, api.I)(prompt, 7)
                api.validate(no, pid)
                api.check(api.post(no, 0xf5, 0, 0), 'discard temporary query changes')
                time.sleep(.3)
        self.record('finish', layouts=6, modalRedCloses=2, businessMenusPreserved=len(items), handback=True)


class EmptyWorkspace(Workspace):
    def inspect(self, pid, frame, client, doc):
        # The read-only text driver leaves a sized, card-free design surface.
        # Its View commands are disabled, so toggle only these scratch peers.
        api = self.api
        items = self.row(frame)
        api.check(len(items) == 9 and self.prop(frame, 'Macdows.WindowStyler.Adapter.v1') == 295,
                  'missing MDI binding')
        bar = self.sample(pid, doc, 'text', [], empty=True)
        design = api.find(doc, None, 'QDsk', None)
        result = api.find(doc, None, 'QDGrid', None)
        show = api.bind('ShowWindowAsync', api.I, api.P, api.I)
        def toggle(h, cmd):
            api.validate(h, pid)
            api.check(show(h, cmd), 'scratch visibility')
        toggle(result, 0)
        try:
            toggle(design, 8)
            time.sleep(.2)
            api.check(api.send(doc, 0x31a, 0, 0, 2, 1500, ct.byref(api.P())), 'theme')
            api.check(self.sample(pid, doc, 'empty', ['QDsk'], results=False, empty=True) == bar and
                      self.row(frame) == items, 'empty designer lost title or menu')
        finally:
            toggle(design, 0)
            toggle(result, 8)
            time.sleep(.2)
        api.check(self.sample(pid, doc, 'restored', [], empty=True) == bar, 'replacement title')
        self.stop()
        api.check(api.style(doc, -16) & 0xc00000 == 0xc00000 and
                  not api.find(doc, None, 'ToolbarWindow32', None) and self.row(frame) == items,
                  'empty workspace handback')
        self.record('finish', empty=True, businessMenusPreserved=len(items), handback=True)


class BusinessPopups(Startup):
    def after_merge(self, pid, frame, client, doc, items, merged):
        from compare_menus import popup_reader
        api = self.api
        thread, bar = api.validate(frame, pid), api.menu(frame)
        popups = [item[0] for item in items]
        read = api.bind('GetMenuStringW', api.I, api.P, api.U, api.W, api.I, api.U)
        def capture(stage, maximized, start):
            def guard():
                api.check(api.validate(frame, pid) == api.validate(client, pid) ==
                          api.validate(doc, pid) == thread and api.menu(frame) == bar and
                          bool(api.zoomed(doc)) == maximized, 'workspace changed')
            guard()
            keys = []
            for pos, popup in enumerate(popups, start):
                text = ct.create_unicode_buffer(128)
                api.check(menu_entries(api, bar)[pos].submenu == popup and
                          read(bar, pos, text, len(text), 0x400), 'wrong popup')
                keys.append(text.value.upper().partition('&')[2][:1])
            api.check(keys == list('FEVTBCRWH'), 'unexpected accelerators')
            inspect = popup_reader(api, pid, frame, popups, keys, guard, self.record)
            return [inspect(stage, i, start - 1) for i in range(1, len(items) + 1)]

        def restore():
            api.validate(client, pid)
            api.check(api.send(client, 0x223, doc, None, 2, 2000, ct.byref(api.P())) and
                      not api.zoomed(doc), 'restore failed')

        combined = capture('merged-active', True, 8)
        restore()
        ordinary = capture('ordinary-active', False, 4)
        self.stop()
        api.check(self.row(frame) == items, 'menu handback')
        native = capture('ordinary-native', False, 0)
        api.check(api.send(client, 0x225, doc, None, 2, 2000, ct.byref(api.P())), 'maximize failed')
        stock = capture('merged-native', True, 1)
        api.check(ordinary == native and combined == stock, 'popup command or state changed')
        restore()
        self.record('finish', ordinary=sum(map(len, native)), merged=sum(map(len, stock)),
                    businessMenusPreserved=len(items), handback=True)
