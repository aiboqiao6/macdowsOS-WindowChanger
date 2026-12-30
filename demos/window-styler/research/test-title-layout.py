"""Offline Win32 fixtures. No enumeration, messaging, screenshots or input."""
from pathlib import Path
import runpy
import unittest
from unittest.mock import Mock, patch

measure = runpy.run_path(str(Path(__file__).with_name("read-title-layout.py")))["measure"]
env = measure.__globals__
real_point = env["point"]
real_line = env["menu_line"]


class Layout(unittest.TestCase):
    def setUp(self):
        self.owner = dict(pid=41, kind="WTWindow")
        self.state = (self.owner, (1, 1, False, 1), 301, False, (-1600, -400, -800, 350))
        self.dpi = 144
        self.points = [(27, 25), (57, 25), (87, 25)]
        self.roles = [dict(role=k, state="0x8001", size=[0, 0]) for k in ("min", "max", "close")]

        def dpi(monitor, mode, x, y):
            x._obj.value = y._obj.value = self.dpi
            return 0

        def point(h, i, keys=(16, 17)):
            if keys == (23, 24):
                return None
            p = self.points[i]
            return (p[0] - 1600, p[1] - 400) if p else None

        self.base = dict(style=lambda h, k: 0,
                         read_roles=lambda h, row: row.update(nativeRoles=self.roles))
        def line(h, s, delegated):
            edges = [-1600 + round((8 + 20*i) * self.dpi / 96) for i in range(len(s[1]) + 1)]
            return tuple((-375, l, r) for l, r in zip(edges, edges[1:])) + ((-375, None, None),)

        scope = patch.dict(env, frame_state=lambda h: self.state, point=point,
                           menu_line=line,
                           effective=dpi, menu_for=lambda h: 9, menu_count=lambda m: 4,
                           menu_id=lambda m, i: 0xefa0 + i, menu_state=lambda *a: 0, monitor=lambda h, mode: 1, base=self.base)
        scope.start()
        self.addCleanup(scope.stop)

    def test_convert_in_owner_context_and_restore(self):
        def convert(h, p):
            self.assertEqual(calls, [17])
            self.assertEqual((p._obj.x, p._obj.y), (897, 532))
            p._obj.x, p._obj.y = 1346, 798
            return True

        calls = []
        with patch.dict(env, window_dpi=lambda h: 17, thread_dpi=lambda ctx: calls.append(ctx) or 34,
                        metric=lambda h, k, i: {16: 897, 17: 532}[k], physical=convert):
            self.assertEqual(real_point(1, 0), (1346, 798))
            self.assertEqual(calls, [17, 34])
            calls.clear()
            with patch.dict(env, physical=lambda *args: False), self.assertRaisesRegex(RuntimeError, "conversion"):
                real_point(1, 0)
            self.assertEqual(calls, [17, 34])
            calls.clear()
            with patch.dict(env, window_dpi=lambda h: None), self.assertRaisesRegex(RuntimeError, "unavailable"):
                real_point(1, 0)
            self.assertEqual(calls, [])

    def test_physical_left_on_negative_monitor(self):
        for self.dpi, xs in [(96, (18, 38, 58)), (120, (23, 48, 73)), (144, (27, 57, 87)),
                             (168, (32, 67, 102)), (192, (36, 76, 116))]:
            with self.subTest(dpi=self.dpi):
                self.points = [(x, 25) for x in xs]
                self.assertEqual(measure(1)["status"], "aligned")

    def test_centered_staggered_and_missing(self):
        for p, expected in [((400, 25), "review"), ((27, 28), "review"),
                            ((-1, 25), "incomplete"), (None, "incomplete")]:
            self.points[0] = p
            self.assertEqual(measure(1)["status"], expected)

    def test_menu_shifted_into_client(self):
        for y, status in [(24, "aligned"), (26, "aligned"), (27, "review"), (200, "review")]:
            self.points = [(x, y) for x in (27, 57, 87)]
            row = measure(1)
            self.assertEqual(row["status"], status)
            self.assertEqual(row["rowOffsets"], [y - 25] * 3)
        self.points = [(x, 25) for x in (27, 57, 87)]
        good = env["menu_line"](1, (9, range(3)), False)
        with patch.dict(env, menu_line=lambda *a: good[:-1] + ((-343, None, None),)):
            self.assertEqual(measure(1)["status"], "review")
        with patch.dict(env, menu_line=Mock(side_effect=[good, good[:-1] + ((-374, None, None),)])):
            with self.assertRaisesRegex(RuntimeError, "changed"):
                measure(1)

    def test_command_cell_dpi_conversion(self):
        calls = []
        def box(h, menu, i, ptr):
            r = ptr._obj
            r.left, r.right, r.top, r.bottom = 880 + 20*i, 900 + 20*i, -261, -240
            return True
        def convert(h, ptr):
            self.assertIn(ptr._obj.y, (-250, -261))
            ptr._obj.x = (ptr._obj.x - 880) * 3 // 2 - 1588
            ptr._obj.y = -375
            return True
        with patch.dict(env, menu_line=real_line, menu_box=box, physical=convert,
                        window_dpi=lambda h: 17, thread_dpi=lambda ctx: calls.append(ctx) or 34):
            result = measure(1)
            self.assertEqual(result["menuCenterY"], [25] * 4)
            self.assertEqual(result["menuCellX"], [[12, 42], [42, 72], [72, 102]])
            self.assertEqual(result["status"], "aligned")
            self.assertEqual(calls, [17, 34, 17, 34])
            for fn, err in [("menu_box", "cell"), ("physical", "conversion")]:
                with patch.dict(env, {fn: lambda *a: False}), self.assertRaisesRegex(RuntimeError, err):
                    measure(1)
                self.assertEqual(calls[-2:], [17, 34])

    def test_menu_horizontal_cell_membership(self):
        cells = [(0, 42), (42, 72), (72, 102), (102, 600)]
        def box(h, menu, i, ptr):
            r = ptr._obj
            l, end = cells[i]
            r.left, r.right, r.top, r.bottom = l - 1600, end - 1600, -390, -360
            return True
        with patch.dict(env, menu_line=real_line, menu_box=box, physical=lambda *a: True,
                        window_dpi=lambda h: 17, thread_dpi=lambda ctx: 34):
            for cells[1], expected in [((57, 72), True), ((42, 57), False), ((58, 72), False),
                                       ((41, 72), False), ((42, 73), False)]:
                with self.subTest(cell=cells[1]):
                    row = measure(1)
                    self.assertIs(row["menuCellsMatch"], expected)
                    self.assertEqual(row["status"], "aligned" if expected else "review")
            cells[1] = (42, 72)
            with patch.dict(env, physical=lambda h, p: p._obj.x != -1558):
                with self.assertRaisesRegex(RuntimeError, "boundary"):
                    measure(1)
            mock = Mock()
            with patch.dict(env, menu_box=mock):
                def moved(h, menu, i, ptr):
                    box(h, menu, i, ptr)
                    if mock.call_count > 4 and i == 0:
                        ptr._obj.left += 3
                    return True
                mock.side_effect = moved
                with self.assertRaisesRegex(RuntimeError, "changed"):
                    measure(1)

    def test_all_three_distinct_retired_roles_required(self):
        original = self.roles
        for self.roles in [[], original[:2], original[:2] + original[:1],
                           original[:2] + [dict(original[2], state="0x8000")],
                           original[:2] + [dict(original[2], size=[1, 1])]]:
            self.assertEqual(measure(1)["status"], "review")

    def test_short_menu_rows(self):
        ids = [0xefa0, 0xefa2, 0xefa3]
        with patch.dict(env, menu_for=lambda h: 9, menu_count=lambda m: len(ids),
                        menu_id=lambda m, i: ids[i], menu_state=lambda m, i, f: 3 if i == 1 else 0):
            self.points = [(27, 25), None, (57, 25)]
            row = measure(1)
            self.assertEqual(row["status"], "aligned")
            self.assertEqual(row["lampRoles"], ["close", "maximize"])
            self.assertEqual(row["lampEnabled"], [True, False])
            self.points[2] = None
            self.assertEqual(measure(1)["status"], "incomplete")
            ids.pop(1)
            self.assertEqual(measure(1)["status"], "aligned")
            self.points[1] = (57, 25)
            self.assertEqual(measure(1)["status"], "review")
            ids.insert(1, 0xefa1)
            self.assertEqual(measure(1)["status"], "aligned")
            ids.append(0xefa1)
            self.assertEqual(measure(1)["status"], "incomplete")

    def test_measured_buttons(self):
        self.owner["thread"] = 78
        self.state = (self.owner, (1, 0, False, 303), 303, False, self.state[-1])
        ids = {11: 1, 12: 2, 13: 3}
        visible = {9, 11, 12, 13}

        def rect(h, out):
            r = out._obj
            cx = -1600 + 27 + (h - 11) * 30
            r.left, r.right, r.top, r.bottom = cx - 15, cx + 15, -390, -360
            return True

        self.base.update(child=lambda h, prev, kind, name: {None: 13, 13: 12, 12: 11}.get(prev),
                         identity=lambda h: dict(pid=41, thread=78, kind="Static" if h == 9 else "Button"),
                         enabled=lambda h: h == 11, visible=visible.__contains__,
                         style=lambda h, i: 11, window_rect=rect)
        with patch.dict(env, get_prop=lambda *a: 9, get_window=lambda h, flag: 1, get_id=ids.get,
                        original_hits=lambda *a: {"close": 2}):
            row = measure(1)
            self.assertEqual(row["lampEnabled"], [True, False, False])
            self.assertEqual(row["status"], "aligned")
            self.points[1] = (29, 25)
            self.assertEqual(measure(1)["status"], "review")
            visible.remove(13)
            self.assertEqual(measure(1)["status"], "review")
            self.points[1:] = [(57, 25), None]
            self.assertEqual(measure(1)["lampRoles"], ["close", "minimize"])
            visible.remove(12)
            self.points[1] = None
            self.assertEqual(measure(1)["status"], "aligned")
            visible.add(13)
            with self.assertRaisesRegex(RuntimeError, "non-contiguous"):
                measure(1)
            visible.add(12)
            ids[13] = 1
            with self.assertRaisesRegex(RuntimeError, "unexpected"):
                measure(1)

    def test_enabled_commands_require_each_old_hit(self):
        self.state = (self.owner, (1, 0, False, 303), 303, False, self.state[-1])
        peers = tuple((11+i, True, (-1588+30*i, -390, -1558+30*i, -360)) for i in range(3))
        slot = (9, ((0, True), (1, True), (2, True)), peers)
        hits = {"close": 2}
        with patch.dict(env, measured_slots=lambda *a: slot, original_hits=lambda *a: hits):
            for role in ("minimize", "maximize"):
                row = measure(1)
                self.assertEqual(row["status"], "review")
                self.assertIn(role, row["missingOriginalHits"])
                hits[role] = 2
            self.assertEqual(measure(1)["status"], "aligned")
            hits["minimize"] = 8
            self.assertEqual(measure(1)["originalHitStatus"], "button")

    def test_overlapping_command_peers(self):
        self.state = (self.owner, (1, 0, False, 303), 303, False, self.state[-1])
        peers = tuple((11+i, True, (-1588+30*i, -390, -1557+30*i, -360)) for i in range(3))
        slot = (9, ((0, True), (1, True), (2, True)), peers)
        hits = dict(close=2, minimize=2, maximize=2)
        with patch.dict(env, measured_slots=lambda *a: slot, original_hits=lambda *a: hits):
            self.assertEqual(measure(1)["status"], "review")

    def test_coordinates_without_controls(self):
        for adapter in (301, 303):
            self.state = (self.owner, (1, 0, False, adapter), adapter, False, self.state[-1])
            with patch.dict(env, menu_for=lambda h: None, measured_slots=lambda *a: None):
                self.assertEqual(measure(1)["status"], "incomplete")

    def test_duplicate_menu_with_three_centers(self):
        with patch.dict(env, menu_count=lambda m: 5, menu_id=lambda m, i: 0xefa0 + i % 4):
            self.assertEqual(measure(1)["status"], "incomplete")

    def test_measured_state_change(self):
        self.state = (self.owner, (1, 0, False, 303), 303, False, self.state[-1])
        with patch.dict(env, measured_slots=Mock(side_effect=[(9, (), ()), None])):
            with self.assertRaisesRegex(RuntimeError, "changed"):
                measure(1)

    def test_old_hits_on_negative_monitor(self):
        def send(h, msg, w, packed, flags, limit, output):
            self.assertEqual((msg, packed, limit), (0x84, (0xfe89 << 16) | 0xfc18, 350))
            output._obj.value = 2
            return 1

        self.base.update(send=send)
        with patch.dict(env, point=Mock(side_effect=[(-1000, -375), None, None])):
            self.assertEqual(env["original_hits"](1, self.state[-1]), {"close": 2})
        for x in (-40000, 40000):
            with patch.dict(env, point=lambda *a: (x, -375)):
                with self.assertRaisesRegex(RuntimeError, "outside"):
                    env["original_hits"](1, (-60000, -400, 60000, 0))

    def test_original_buttons_cannot_pass(self):
        self.state = (self.owner, (1, 0, False, 303), 303, False, self.state[-1])
        self.points[1:] = [None, None]
        slot = (9, ((0, True),), ((11, True, (-1588, -390, -1558, -360)),))
        for hit, expected in [(20, "button"), (8, "button"), (9, "button"),
                              (1, "review"), (-1, "review"), (2, "caption")]:
            with patch.dict(env, measured_slots=lambda *a: slot, original_hits=lambda *a: {"close": hit}):
                row = measure(1)
                self.assertEqual(row["originalHitStatus"], expected)
                self.assertEqual(row["status"], "aligned" if expected == "caption" else "review")
        for hits in ({}, {"minimize": 2}):
            with patch.dict(env, measured_slots=lambda *a: slot, original_hits=lambda *a: hits):
                self.assertEqual(measure(1)["status"], "review")

    def test_framework_original_controls(self):
        for adapter, kind in [(256, 1), (284, 1), (257, 2), (258, 3), (282, 3), (266, 4),
                              (280, 21), (283, 22), (295, 295), (296, 296), (299, 299)]:
            self.state = (self.owner, (1, 0, False, adapter), adapter, False, self.state[-1])
            values = {13: kind, 9: 96, 10: 35}
            with self.subTest(adapter=adapter), patch.dict(env, metric=lambda h, k: values[k]):
                for visible, enabled in [(0, 0), (1, 0), (0, 2), (3, 3)]:
                    values.update({12: visible, 15: enabled})
                    row = measure(1)
                    self.assertEqual(row["status"], "review" if visible or enabled else "aligned")
                    self.assertEqual(row["frameworkControls"]["enabled"], enabled)

    def test_missing_or_inconsistent_framework(self):
        self.state = (self.owner, (1, 0, False, 283), 283, False, self.state[-1])
        for key, invalid in [(13, 0), (13, 3), (13, 21), (9, 0), (10, 0), (12, -1), (15, -1)]:
            values = {13: 22, 9: 90, 10: 34, 12: 0, 15: 0}
            values[key] = invalid
            with patch.dict(env, metric=lambda h, k: values[k]), self.assertRaises(RuntimeError):
                measure(1)
        with patch.dict(env, metric=Mock(side_effect=[22, 90, 34, 0, 0, 22, 90, 34, 0, 1])):
            with self.assertRaisesRegex(RuntimeError, "changed"):
                measure(1)

    def test_delegated_menu_requires_commands(self):
        self.state = (self.owner, (1, 0, False, 258), 258, False, self.state[-1])
        values = {13: 23, 9: 90, 10: 34, 12: 0, 15: 0}
        with patch.dict(env, metric=lambda h, k: values[k], menu_for=lambda h: None):
            with self.assertRaisesRegex(RuntimeError, "delegated"):
                measure(1)
            self.points[1:] = [None, None]
            with patch.dict(env, delegated_slots=lambda h: (4, ((0, True),))):
                self.assertEqual(measure(1)["status"], "aligned")

    def test_delegated_forms_needs_verified_commands(self):
        self.state = (self.owner, (1, 0, False, 283), 283, False, self.state[-1])
        values = {13: 23, 9: 67, 10: 19, 12: 0, 15: 0}
        with patch.dict(env, metric=lambda h, k: values[k], menu_for=lambda h: None):
            with self.assertRaisesRegex(RuntimeError, "delegated"):
                measure(1)
            with patch.dict(env, delegated_slots=lambda h: (4, ((0, True), (1, True), (2, True)))):
                self.assertEqual(measure(1)["status"], "aligned")
                values[15] = 1
                self.assertNotEqual(measure(1)["status"], "aligned")

    def test_delegated_drawn_row(self):
        self.state = (self.owner, (1, 0, False, 283), 283, False, self.state[-1])
        values = {13: 23, 9: 100, 10: 29, 12: 0, 15: 0}
        cells = [[0xefa0 + i, 0x100, 123 if i < 3 else 0, 0, 1 if i == 2 else 0,
                  (-1600 + i * 30, -390, -1570 + i * 30, -361)] for i in range(4)]
        # A separate business row has its own commands and may repeat an ID.
        cells.append([0xefa0, 0x40, 0, 45, 0, (-1600, -361, -1300, -330)])
        calls = []

        def info(menu, i, by_position, p):
            item = p._obj
            self.assertEqual(item.mask, 0x187)
            item.id, item.kind, item.bitmap, item.submenu, item.state = cells[i][:5]
            return True

        def box(h, menu, i, p):
            r = p._obj
            r.left, r.top, r.right, r.bottom = cells[i][-1]
            return True

        def dpi(ctx):
            calls.append(ctx)
            return 11 if ctx == 12 else 12

        self.base["style"] = lambda h, k: 0x800000 if k == -16 else 0
        with patch.dict(env, metric=lambda h, k: values[k], menu_info=info, menu_box=box,
                        menu_count=lambda m: len(cells), window_dpi=lambda h: 12, thread_dpi=dpi):
            self.assertEqual(measure(1)["lampEnabled"], [True, True, False])
            self.assertEqual(calls, [12, 11, 12, 11])
            for i, j, v in [(0, 0, 42), (1, 0, 0xefa0), (2, 1, 0), (0, 2, 0), (2, 3, 33),
                            (1, 5, (-1571, -390, -1540, -361)), (1, 5, (-1570, -389, -1540, -361)),
                            (4, 5, (-1600, -362, -1300, -330)), (4, 1, 0)]:
                prior = cells[i][j]
                cells[i][j] = v
                calls.clear()
                with self.subTest(i=i, j=j, v=v), self.assertRaisesRegex(RuntimeError, "delegated"):
                    measure(1)
                self.assertEqual(calls, [12, 11])
                cells[i][j] = prior
            cells[:4] = reversed(cells[:4])
            self.base["style"] = lambda h, k: 0x800000 if k == -16 else 0x400000
            with patch.dict(env, menu_line=real_line, physical=lambda *args: True):
                self.assertEqual(measure(1)["status"], "aligned")
                self.points = [(x, 120) for x in (27, 57, 87)]
                self.assertEqual(measure(1)["status"], "review")
                self.points = [(x, 25) for x in (27, 57, 87)]
            with patch.dict(env, menu_box=lambda *args: False):
                calls.clear()
                with self.assertRaisesRegex(RuntimeError, "delegated"):
                    measure(1)
                self.assertEqual(calls, [12, 11])
            with patch.dict(env, thread_dpi=Mock(side_effect=[11, None])):
                with self.assertRaisesRegex(RuntimeError, "restore"):
                    measure(1)

    def test_local_menu_owner_and_command_policy(self):
        self.state = (self.owner, (0, 1, False, 301), 0, False, self.state[-1])
        values = {6: 301, 13: 23, 9: 96, 10: 35, 12: 0, 15: 0}
        slots = (4, ((0, True), (1, False), (2, False)))
        owner = lambda h, key: h if key.endswith("Owner.v1") else None
        with patch.dict(env, get_prop=owner, metric=lambda h, k: values[k], delegated_slots=lambda h: slots):
            row = measure(1)
            self.assertEqual((row["status"], row["local"], row["lease"], row["adapter"]),
                             ("aligned", True, False, 301))
            self.assertEqual(row["lampEnabled"], [True, False, False])
            values[15] = 1
            self.assertEqual(measure(1)["status"], "review")
            values[15] = 0
            for key in (6, 13, 9, 10):
                with patch.dict(values, {key: 0}), self.assertRaises(RuntimeError):
                    measure(1)
            with patch.dict(env, delegated_slots=lambda h: None), self.assertRaisesRegex(RuntimeError, "delegated"):
                measure(1)
            with patch.dict(env, get_prop=Mock(side_effect=[1, None, 77])), self.assertRaisesRegex(RuntimeError, "changed"):
                measure(1)

    def test_widgets_local_native_menu_keeps_framework_id(self):
        self.state = (self.owner, (0, 1, False, 301), 256, False, self.state[-1])
        values = {6: 256, 13: 23, 9: 100, 10: 29, 12: 0, 15: 0}
        slots = (4, ((0, True), (1, True), (2, True)))
        owner = lambda h, key: h if key.endswith("Owner.v1") else None
        with patch.dict(env, get_prop=owner, metric=lambda h, k: values[k], delegated_slots=lambda h: slots):
            row = measure(1)
            self.assertEqual((row["adapter"], row["lease"], row["local"], row["status"]),
                             (256, False, True, "aligned"))
            self.assertTrue(row["menuCellsMatch"])
            self.assertEqual(row["frameworkControls"]["kind"], 23)
            for key, bad in [(6, 301), (6, 0), (13, 1), (13, 0), (9, 0), (10, -1)]:
                with patch.dict(values, {key: bad}), self.assertRaises(RuntimeError):
                    measure(1)
            for key in (12, 15):
                with patch.dict(values, {key: 1}):
                    self.assertEqual(measure(1)["status"], "review")
            with patch.dict(env, delegated_slots=lambda h: None), self.assertRaisesRegex(RuntimeError, "delegated"):
                measure(1)
            with patch.dict(env, get_prop=Mock(side_effect=[1, None, 1, 1])), self.assertRaisesRegex(RuntimeError, "changed"):
                measure(1)

    def test_widgets_local_native_menu_rejects_foreign_or_pending(self):
        no_read = Mock(side_effect=AssertionError)
        for retired, inline, adapter, owner, request in [(0, 301, 256, 1, 0), (1, 1, 256, 1, 0),
                (1, 301, 284, 1, 0), (1, 301, 256, 2, 0), (1, 301, 256, 1, 1)]:
            self.state = (self.owner, (0, retired, False, inline), adapter, False, self.state[-1])
            with patch.dict(env, get_prop=lambda h, k: owner if k.endswith("Owner.v1") else request, metric=no_read):
                row = measure(1)
                self.assertNotIn("local", row)
                self.assertEqual((row["adapter"],row["status"]), (adapter, "unconfirmed"))
        with patch.dict(env, get_prop=lambda h, k: int(k.endswith("Owner.v1")), metric=no_read):
            self.state = (self.owner, (0, 1, False, 301), 256, True, None)
            self.assertEqual(measure(1)["status"], "pending")
            self.state = (self.owner, (0, 1, True, 301), 256, False, None)
            self.assertEqual(measure(1)["status"], "minimized")

    def test_local_menu_must_not_impersonate_controller(self):
        no_read = Mock(side_effect=AssertionError)
        self.base["style"] = lambda h, k: 0xc80000
        self.owner["kind"] = "WindowsForms10.Window.8.app"
        for retired, inline, owner, request in [(0, 301, 1, 0), (1, 301, 2, 0), (1, 301, 1, 1), (1, 283, 1, 0)]:
            self.state = (self.owner, (0, retired, False, inline), 0, False, self.state[-1])
            with patch.dict(env, get_prop=lambda h, k: owner if k.endswith("Owner.v1") else request, metric=no_read):
                row = measure(1)
                self.assertNotIn("local", row)
                self.assertEqual((row["status"], row["adapter"], row["lease"]), ("unconfirmed", 0, False))
        self.state = (self.owner, (0, 1, True, 301), 0, False, None)
        with patch.dict(env, get_prop=lambda h, k: int(k.endswith("Owner.v1")), metric=no_read):
            self.assertEqual(measure(1)["status"], "minimized")

    def test_no_framework_metrics_for_pending_or_minimized(self):
        with patch.dict(env, metric=Mock(side_effect=AssertionError)):
            for pending in (False, True):
                self.state = (self.owner, (1, 1, not pending, 296), 296, pending, None)
                self.assertEqual(measure(1)["status"], "pending" if pending else "minimized")

    def test_denied_or_changed(self):
        with patch.dict(self.base, read_roles=lambda h, row: row.update(titleQueryError=5)):
            self.assertEqual(measure(1)["status"], "access-denied")
        with patch.dict(env, frame_state=Mock(side_effect=[self.state, None])):
            with self.assertRaisesRegex(RuntimeError, "window changed"):
                measure(1)

    def test_no_query_for_minimized_or_pending(self):
        with patch.dict(self.base, read_roles=Mock(side_effect=AssertionError)):
            self.state = (self.owner, (1, 1, True, 1), 301, False, None)
            self.assertEqual(measure(1)["status"], "minimized")
            self.state = (self.owner, (1, 1, False, 1), 301, True, None)
            self.assertEqual(measure(1)["status"], "pending")

    def test_field_shapes(self):
        self.owner["thread"] = 3
        self.state = (self.owner, (0, 0, False, 0), 0, False, None)
        for kind, role, thread, ex, menu, expected in [
            ("Edit", 0, 3, 0, 0, True), ("ListBox", 1, 3, 0, 0, True),
            ("Button", 1, 3, 0, 0, True), ("Button", 3, 3, 0, 0, False),
            ("ComboBox", 11, 3, 0, 0, False), ("Edit", 0, 4, 0, 0, False),
            ("Edit", 0, 3, 0x80000, 0, False), ("Edit", 0, 3, 0, 1, False),
            ("_EL_PicBox", 1, 3, 0, 0, False), ("CPageControl", 0, 3, 0, 0, False)]:
            with self.subTest(kind=kind, role=role, thread=thread, ex=ex, menu=menu):
                self.base.update(child=lambda h, last, *args: {None: 2, 2: 3, 3: 4}.get(last),
                                 identity=lambda h: dict(kind={2:"Button", 3:kind, 4:"Button"}[h], thread=thread),
                                 style=lambda h,k: ex if k == -20 else {1:0xc80000, 2:role, 3:3, 4:7}[h])
                with patch.dict(env, menu_for=lambda h: 10, menu_count=lambda m: menu):
                    row = measure(1)
                self.assertEqual(row["status"], "unconfirmed")
                self.assertEqual(row.get("possibleFramework"), "09" if expected else None)

    def test_custom_page_requires_nested_label(self):
        self.state = (self.owner, (0, 0, False, 0), 0, False, None)
        classes = {2: "CPageControl", 3: "_EL_PicBox", 4: "_EL_ShapeBox"}

        def child(h, after, kind, text):
            self.assertIsNone(text)
            if h == 1:
                return {None: 2, 2: 3, 3: 4}.get(after)
            return 5 if nested and h == 2 and kind == "_EL_Label" else None

        self.base.update(child=child, identity=lambda h: dict(kind=classes[h]))
        nested = False
        self.assertIsNone(measure(1))
        nested = True
        row = measure(1)
        self.assertEqual((row["possibleFramework"], row["status"]), ("09", "unconfirmed"))


if __name__ == "__main__":
    unittest.main()
