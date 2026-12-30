"""Drive the title of an owned blank document on the inactive test desktop."""
import ctypes as c
from ctypes import wintypes as w
import json
from pathlib import Path
import runpy
import subprocess
import sys
import time

read_tree = runpy.run_path(str(Path(__file__).resolve().parents[1] / 'office-tree.py'))['inspect']
user = c.WinDLL('user32', use_last_error=True)
H, P, U, I = w.HWND, c.c_void_p, w.UINT, c.c_ssize_t


def bind(name, result, *args):
    fn = getattr(user, name)
    fn.restype, fn.argtypes = result, args
    return fn


def check(value, error):
    if not value:
        raise RuntimeError(error)


def note(tag, **details):
    line = json.dumps(dict(event=tag, **details))
    with (root / 'session.jsonl').open('a', encoding='utf8') as out:
        print(line, file=out)
    print(line, flush=True)


to_screen = bind('ClientToScreen', w.BOOL, H, P)
to_client = bind('ScreenToClient', w.BOOL, H, P)
send_timeout = bind('SendMessageTimeoutW', I, H, U, I, I, U, U, P)
post = bind('PostMessageW', w.BOOL, H, U, I, I)
prop = bind('GetPropW', H, H, w.LPCWSTR)
owner_pid = bind('GetWindowThreadProcessId', U, H, P)
maximized = bind('IsZoomed', w.BOOL, H)
iconic = bind('IsIconic', w.BOOL, H)
visible = bind('IsWindowVisible', w.BOOL, H)
set_dpi = bind('SetProcessDpiAwarenessContext', w.BOOL, H)
find = bind('FindWindowW', H, w.LPCWSTR, w.LPCWSTR)
idle = bind('WaitForInputIdle', U, P, U)
test = bind('RegisterWindowMessageW', U, w.LPCWSTR)('Macdows.WindowChanger.Test.v3')
set_dpi(-4)


def send(h, message, wp=0, lp=0):
    result = I()
    check(send_timeout(h, message, wp, lp, 2, 4000, c.byref(result)), f'message {message:#x} timed out')
    return result.value


def pid(h):
    result = U()
    owner_pid(h, c.byref(result))
    return result.value


def packed(point):
    return (point.x & 65535) | ((point.y & 65535) << 16)


def owner():
    return prop(frame, 'Macdows.WindowStyler.Owner.v1')


def owned():
    target = owner()
    # The universal controller can route a lease through its bitness host.
    return bool(target and (target == controller or
                (automatic and prop(target, 'Macdows.WindowStyler.Host.Parent.v2') == controller)))


def sample(stage):
    check(pid(frame) == original['pid'], 'document replaced')
    current = read_tree(frame, 4000)
    (root / (stage + '.json')).write_text(json.dumps(current, indent=2), encoding='utf8')
    check(current['complete'], current['errors'])
    nodes = {n['address']: n for n in current['nodes']}
    fresh = [n for key, n in nodes.items() if key not in stock and n['class'] == 'AppFrameHelper']
    note(stage, owner=owner(), zoomed=bool(maximized(frame)), iconic=bool(iconic(frame)),
         helpers=[n['localLayoutCandidate'] for n in fresh],
         business={key: value in nodes for key, value in business.items()})
    check(all(n in nodes for n in business.values()), 'business control lost')
    if stage == 'restored':
        check(not owner(), 'controller still owns document')
        check(not fresh and all(k in nodes for k in old_buttons), 'restored button identity')
        check(all(nodes[k]['children'] == stock[k]['children'] for k in old_buttons), 'button glyph changed')
        return
    check(owned(), 'controller lost document')
    check(len(fresh) == 5, 'missing title inset or lamps')
    first = fresh[0]
    check(len({n['parent'] for n in fresh}) == 1 and
          nodes[first['parent']]['children'][:5] == [n['address'] for n in fresh] and
          first['localLayoutCandidate'][0] == 0, 'native lamps are not first')
    check(nodes[first['parent']]['children'][5:] == stock[first['parent']]['children'], 'toolbar siblings changed')
    pane = int(first['rootHwnd'], 16)
    check(visible(pane) and pid(pane) == original['pid'], 'title pane unavailable')
    return native_hits(frame, pane, fresh)


def native_hits(frame, pane, fresh):
    positions = []
    check(len(fresh) == 5, 'expected native title inset and three lamps')
    dpi = bind('GetDpiForWindow', w.UINT, w.HWND)(frame)
    bounds = w.RECT()
    window = w.RECT()
    check(c.WinDLL('dwmapi').DwmGetWindowAttribute(w.HWND(frame), 9, c.byref(bounds), c.sizeof(bounds)) == 0 and
          bind('GetWindowRect', w.BOOL, H, P)(pane, c.byref(window)), 'missing visible title bounds')
    gap = window.left - bounds.left
    widths = []
    for node in fresh[:2]:
        x, y, width, height = node['localLayoutCandidate']
        widths.append(width)
        grip = w.POINT(x + width // 2, y + height // 2)
        check(width > 0 and height > 0 and to_screen(pane, c.byref(grip)) and
              send(pane, 0x84, 0, packed(grip)) == 2, 'title inset not draggable')
    for button, role in zip(fresh[2:], (20, 8, 9), strict=True):
        # Observe the arranged cell solely to synthesize a test gesture.
        x, y, width, height = button['localLayoutCandidate']
        point = w.POINT(x + width // 2, y + height // 2)
        check(width > 0 and height > 0 and to_screen(pane, c.byref(point)), 'empty lamp')
        inner = send(pane, 0x84, 0, packed(point))
        outer = send(frame, 0x84, 0, packed(point))
        check(inner == role and outer == 1, f'wrong hit {role} -> {inner}, {outer}')
        positions.append(point)
    centers = [p.x - bounds.left for p in positions]
    goal = [round(x * dpi / 96) for x in (18, 38, 58)]
    tolerance = 0 if dpi == 144 and gap in (0, 2) else max(1, (dpi + 95) // 96)
    check(all(abs(x - expected) <= tolerance for x, expected in zip(centers, goal, strict=True)),
          f'wrong visible title edge {centers} vs {goal}, gap={gap}, grips={widths}')
    return pane, positions


def title_layout(nodes, pane, file):
    title, = [n for n in nodes.values() if n['class'] == 'OfficeCaption' and int(n['rootHwnd'], 16) == pane]
    row = title
    for _ in range(2 if file else 4):
        row = nodes[row['parent']]
    group = row
    for _ in range(2 if file else 3):
        group = nodes[group['children'][-1]]
    return row, group


def set_mirror(pane, process_id, mirrored):
    check(pid(pane) == process_id, 'unexpected pane owner')
    style = bind('GetWindowLongW', w.LONG, H, c.c_int)
    set_style = bind('SetWindowLongW', w.LONG, H, c.c_int, w.LONG)
    rtl = 0x400000
    current = style(pane, -20)
    check(bool(current & rtl) != mirrored, 'expected direction change')
    set_style(pane, -20, current ^ rtl)
    check(style(pane, -20) == current ^ rtl, 'direction change rejected')


def mirror_hits(frame, pane, data, current, lamps):
    get_rect = bind('GetWindowRect', w.BOOL, H, c.POINTER(w.RECT))
    # Test input only. Refer the three cells at the end of the
    # nested command group to the physical edge of the native pane.
    rect = w.RECT()
    check(get_rect(pane, c.byref(rect)), 'no pane bounds')
    extent = current['localLayoutCandidate'][2]
    check(rect.right - rect.left == extent, 'title did not span the pane')
    cells = [data[k]['localLayoutCandidate'] for k in lamps]
    edge = cells[0][0] + cells[0][2]
    targets = [dict(localLayoutCandidate=[extent-edge+x, y, width, height])
               for x, y, width, height in cells]
    result = native_hits(frame, pane, targets)
    red, yellow, green = result[1]
    check(red.x < yellow.x < green.x and abs(red.x - rect.left - cells[0][2] - cells[1][2] - cells[2][2]//2) <= 1,
          'wrong physical edge or order')
    return result


def reading_surface(frame, nodes, caption):
    pane = int(caption['rootHwnd'], 16)
    row = nodes[nodes[caption['parent']]['parent']]
    nav, _, trailing = row['children'][-3:]
    group = nodes[trailing]['children'][-1]
    actions = nodes[group]['children']
    navigation = nodes[nav]['children']
    check([nodes[k]['class'] for k in navigation] == ['Anchor', 'SimpleButton', 'SimpleButton'] and
          len(actions) == 4 and nodes[actions[0]]['class'] == 'StickyButton', 'reading actions lost')

    def surface(snapshot, mounted=True):
        children = snapshot[row['address']]['children']
        check(children[-3:] == row['children'][-3:] and snapshot[group]['children'] == actions and
              snapshot[nav]['children'] == navigation, 'reading controls replaced')
        check(len(children) == (8 if mounted else 3), 'unexpected reading title order')
        if mounted:
            lamps = [snapshot[k] for k in children[:5]]
            check(lamps[0]['localLayoutCandidate'][0] == 0, 'reading title lost first slot')
            return native_hits(frame, pane, lamps)

    return pane, row, nav, group, actions, navigation, surface


def reading_reset():
    reset = bind('RegisterWindowMessageW', U, w.LPCWSTR)('WindowChanger.NetUI.SkinTest')

    def snapshot():
        data = read_tree(frame, 4000)
        check(data['complete'] and data['pid'] == original['pid'] and owned(), 'lost reading document')
        return {n['address']: n for n in data['nodes']}

    with subprocess.Popen(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                           '-File', Path(__file__).with_name('new-view.ps1'), str(frame), str(original['pid']),
                           '-ReadingView'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as script:
        try:
            check(script.stdout.readline().strip() == 'entered', 'reading view unavailable')
            nodes = snapshot()
            caption, = [n for n in nodes.values() if n['class'] == 'OfficeCaption' and visible(int(n['rootHwnd'], 16))]
            pane, row, nav, group, actions, navigation, surface = reading_surface(frame, nodes, caption)
            lamps = row['children'][:5]
            before = bool(maximized(frame))
            state = surface(nodes)
            for mirrored, action in ((False, 2), (False, 4), (True, 3), (True, 4), (True, 5)):
                if mirrored:
                    set_mirror(pane, original['pid'], True)
                try:
                    if mirrored:
                        state = mirror_hits(frame, pane, snapshot(), row, lamps)
                    pointer(frame, state[1][2], True)
                    check(send(pane, reset, action) == 1, 'reading repair failed')
                    pointer(pane, state[1][2], False)
                    check(bool(maximized(frame)) == before, 'stale reading zoom')
                    current = snapshot()
                    if mirrored:
                        line = current[row['address']]
                        check(line['children'] == row['children'][-3:] and current[nav]['children'] == navigation
                              and current[group]['children'] == actions + lamps[::-1], 'mirrored reading order')
                        state = mirror_hits(frame, pane, current, line, lamps)
                    else:
                        check(current[row['address']]['children'][:5] == lamps, 'lamps replaced')
                        state = surface(current)
                    note('reading-repair', mirrored=mirrored, change={2: 'middle', 3: 'all', 4: 'append', 5: 'prepend'}[action],
                         oldPress=False, navigation=len(navigation), sticky=True)
                finally:
                    if mirrored:
                        set_mirror(pane, original['pid'], False)
            click(surface(snapshot()), 2)
            check(bool(maximized(frame)) != before, 'fresh reading zoom failed')
            click(surface(snapshot()), 2)
            check(bool(maximized(frame)) == before, 'reading restore failed')
        finally:
            script.stdin.close()
            check(script.wait(timeout=8) == 0, 'reading view return failed')


def pointer(hwnd, point, down):
    check(pid(hwnd) == original['pid'] and owned(), 'lost owned click target')
    local = w.POINT(point.x, point.y)
    check(to_client(hwnd, c.byref(local)), 'missing click target')
    send(hwnd, 0x201 if down else 0x202, int(down), packed(local))


def click(state, index, cancel=False):
    pane, positions = state
    point = positions[index]
    pointer(frame, point, True)
    if cancel:
        send(frame, 0x1f)
    pointer(pane, point, False)


def open_file(frame, process_id, root):
    subprocess.run(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                    '-File', Path(__file__).with_name('file-page.ps1'), str(frame), str(process_id),
                    root / 'file-roles.json'], check=True, timeout=10)


def retire_file(frame, process_id, pane):
    leave_file(frame, process_id)
    # The page can still be unlinking its children when Escape
    # returns. Snapshot only once this particular tree is gone.
    deadline = time.monotonic() + 3
    while pid(pane) == process_id and time.monotonic() < deadline:
        time.sleep(.02)
    check(pid(pane) != process_id, 'file pane did not retire')
    send(frame, 0)


def file_lights(frame, nodes):
    pane, = [int(n['rootHwnd'], 16) for n in nodes.values() if n['class'] == 'FullpageUIWindow'
             and visible(int(n['rootHwnd'], 16))]
    caption, = [n for n in nodes.values() if n['class'] == 'OfficeCaption' and int(n['rootHwnd'], 16) == pane]
    branch = nodes[caption['parent']]
    line = nodes[branch['parent']]
    check(len(line['children']) == 7 and line['children'][5] == branch['address'], 'file row not expanded')
    group, = nodes[line['children'][6]]['children']
    check(len(nodes[group]['children']) == 5, 'original extra action lost')
    helpers = [nodes[k] for k in line['children'][:5]]
    check(helpers[0]['localLayoutCandidate'][0] == 0, 'file title inset misplaced')
    return native_hits(frame, pane, helpers)


def focused_window(frame, process_id):
    # Route Escape to the focused child of the test process only.
    class Focus(c.Structure):
        _fields_ = [('cbSize', U), ('flags', U), ('active', H), ('focus', H),
                    ('other', H * 4), ('caret', w.RECT)]
    focus = Focus(c.sizeof(Focus))
    check(bind('GetGUIThreadInfo', w.BOOL, U, P)(owner_pid(frame, None), c.byref(focus)) and
          focus.active == frame and focus.focus and pid(focus.focus) == process_id, 'outside test document')
    return focus.focus


def leave_file(frame, process_id):
    target = focused_window(frame, process_id)
    post(target, 0x100, 27, 1)
    post(target, 0x101, 27, 0xc0000001)
    time.sleep(0.35)


def start():
    global controller, host
    controller = None
    if automatic:
        with (root / 'controller.log').open('a') as output:
            host = subprocess.Popen([binary, '--background', '--scope-pid', str(original['pid']),
                                     '--test-mode', f'netui-{original["pid"]}'],
                                    cwd=Path(binary).parent, stdout=output, stderr=subprocess.STDOUT)
        check(idle(int(host._handle), 4000) == 0, 'controller startup failed')
        controller = find('Macdows.WindowStyler.Controller.v1', None)
        check(controller and pid(controller) == host.pid, 'unknown controller')
        check(send(controller, test, 14) == original['pid'], 'wrong controller scope')
        deadline = time.monotonic() + 4
        while not owner() and time.monotonic() < deadline:
            time.sleep(0.05)
        adapter = prop(frame, 'Macdows.WindowStyler.Adapter.v1')
        note('automatic', host=host.pid, controller=controller, owner=owner(), attempts=send(controller, test, 11),
             accepted=send(controller, test, 13), active=send(controller, test, 8), adapter=adapter)
        check(adapter == 297 and owned(), 'automatic document detection failed')
        return
    host = subprocess.Popen([binary, str(frame)], stdout=subprocess.PIPE, text=True)
    line = host.stdout.readline().strip().split()
    check(len(line) == 2 and line[0] == 'ready', 'title session not accepted: ' + str(line))
    controller = int(line[1])
    check(pid(controller) == host.pid and owner() == controller, 'session ownership mismatch')
    note('attached', host=host.pid, controller=controller)


def stop():
    if host and host.poll() is None and controller and pid(controller) == host.pid:
        if automatic:
            check(send(controller, test, 9) == 1, 'controller exit rejected')
        else:
            check(post(controller, 0x10, 0, 0), 'failed to request controller shutdown')
        check(host.wait(timeout=6) == 0, 'controller restoration failed')
        note('detached', result=host.returncode if automatic else host.stdout.read().strip())


def attach_mirrored(page, before):
    doc, = [int(n['rootHwnd'], 16) for n in stock.values() if n['class'] == 'OfficeCaption']
    initial = {n['address']: n for n in before['nodes']}
    surfaces = [(doc, False), (page, True)]
    switched = []
    try:
        for pane, file in surfaces:
            set_mirror(pane, original['pid'], True)
            switched.append(pane)
        start()

        def mounted(stage, pane, file):
            data = read_tree(frame, 4000)
            (root / (stage + '.json')).write_text(json.dumps(data, indent=2), encoding='utf8')
            check(data['complete'] and owned(), 'lost page or session')
            nodes = {n['address']: n for n in data['nodes']}
            row, group = title_layout(nodes, pane, file)
            _, old = title_layout(initial, pane, file)
            keys = group['children']
            check(keys[:-5] == old['children'] and all(k not in initial for k in keys[-5:]),
                  'initial mirror changed existing commands')
            if not file:
                check(all(k in nodes for k in business.values()), 'document action lost')
            state = mirror_hits(frame, pane, nodes, row, keys[-5:][::-1])
            note(stage, retained=len(old['children']), physicalLeft=True, hits=[20, 8, 9])
            return state

        zoomed = maximized(frame)
        click(mounted('mirror-file', page, True), 2)
        check(maximized(frame) != zoomed, 'File zoom failed')
        leave_file(frame, original['pid'])
        click(mounted('mirror-document', doc, False), 2)
        check(maximized(frame) == zoomed, 'document zoom not refreshed')
        stop()
        sample('restored')
        check(not owner(), 'still bound on mirrored exit')
    finally:
        stop()
        for pane in reversed(switched):
            if pid(pane) == original['pid']:
                set_mirror(pane, original['pid'], False)


if __name__ == '__main__':
    binary, frame, root = sys.argv[1], int(sys.argv[2]), Path(sys.argv[3])
    mirror = sys.argv[4:] == ['open-mirror']
    open_first = mirror or sys.argv[4:] == ['open-file']
    automatic = open_first or sys.argv[4:] == ['controller']
    original = json.loads((root / 'office-tree.json').read_text(encoding='utf-8-sig'))
    public = json.loads((root / 'accessibility.json').read_text(encoding='utf-8-sig'))
    stock = {n['address']: n for n in original['nodes']}
    check(original['complete'] and pid(frame) == original['pid'], 'invalid blank document')
    caption, = [r for r in public if r['class'] == 'NetUIOfficeCaption' and not r['offscreen']]
    business, old_buttons = {}, []
    for item in public:
        key = item['runtime']
        if item['parent'] != caption['parent'] or len(key) != 5 or item['offscreen']:
            continue
        ref = hex((key[3] & 0xffffffff) | ((key[4] & 0xffffffff) << 32))
        if item['class'] == 'NetUIAppFrameHelper' and item['role'] == 'Button':
            old_buttons.append(ref)
        if item['role'] == 'ToolBar' or item['class'] in ('NetUIOfficeCaption', 'NetUISearchBoxAnchor') or \
                item['automation'] == 'MeControlWidget':
            business[item['class']] = ref
    check(len(old_buttons) == 3 and len(business) == 4, 'missing stock UIA roles')
    host, controller = None, None
    try:
        if open_first:
            open_file(frame, original['pid'], root)
            before = read_tree(frame, 4000)
            (root / 'open.json').write_text(json.dumps(before, indent=2), encoding='utf8')
            check(before['complete'] and not owner(), 'unexpected initial ownership')
            initial, = [n for n in before['nodes'] if n['class'] == 'FullpageUIWindow' and
                        visible(int(n['rootHwnd'], 16))]
            note('open', page=initial['address'], owner=owner(), nodes=len(before['nodes']))
            if mirror:
                attach_mirrored(int(initial['rootHwnd'], 16), before)
                note('passed', passed=True)
                sys.exit(0)
            start()
            current = read_tree(frame, 4000)
            (root / 'bound.json').write_text(json.dumps(current, indent=2), encoding='utf8')
            nodes = {n['address']: n for n in current['nodes']}
            check(current['complete'] and initial['address'] in nodes, 'file page replaced')
            state = file_lights(frame, nodes)
            check(state[0] == int(initial['rootHwnd'], 16), 'wrong file window')
            click(state, 2)
            check(maximized(frame) and owned(), 'File did not maximize')
            note('open-bound', nodes=len(nodes), leading=True, maximized=True)
            retire_file(frame, original['pid'], state[0])
            state = sample('returned')
            check(maximized(frame), 'lost maximized state on return')
            click(state, 2)
            check(not maximized(frame) and owned(), 'document did not restore after File')
            note('crossPageRestore', restored=True)
            stop()
            sample('restored')
            note('passed', passed=True)
            sys.exit(0)
        start()
        state = sample('mounted')
        if sys.argv[4:] == ['reading-reset']:
            reading_reset()
            sample('returned')
            stop()
            sample('restored')
            note('passed', passed=True)
            sys.exit(0)
        if sys.argv[4:] == ['skin-reset']:
            reset = bind('RegisterWindowMessageW', U, w.LPCWSTR)('WindowChanger.NetUI.SkinTest')
            before = bool(maximized(frame))
            for action, stage in ((1, 'properties'), (2, 'middle'), (3, 'children'),
                                  (6, 'swapped-glyphs'), (6, 'original-glyphs')):
                pane, positions = state
                pointer(frame, positions[2], True)
                check(send(pane, reset, action, 0) == 1, 'failed to recover ' + stage)
                pointer(pane, positions[2], False)
                check(bool(maximized(frame)) == before, 'stale zoom after ' + stage)
                state = sample(stage)
                if action == 6:
                    nodes = {n['address']: n for n in json.loads((root / (stage + '.json')).read_text(encoding='utf8'))['nodes']}
                    changed = sum(nodes[k]['children'] != stock[k]['children'] for k in old_buttons)
                    check(changed == (2 if stage == 'swapped-glyphs' else 0), 'original glyph exchange failed')
            click(state, 2)
            check(bool(maximized(frame)) != before, 'fresh zoom not delivered')
            click(sample('zoomed'), 2)
            check(bool(maximized(frame)) == before, 'fresh restore not delivered')
            stop()
            sample('restored')
            note('passed', passed=True)
            sys.exit(0)
        if sys.argv[4:] == ['release-container']:
            before = bool(maximized(frame))
            click(state, 2)
            changed = bool(maximized(frame)) != before
            trace = (root / 'transitions.log').read_text()
            check('release-disabled 1 enabled 1' in trace, 'no container change during release')
            note('release', changed=changed, retained=owned())
            check(not changed and owned(), 'stale green after container release')
            click(sample('next'), 2)
            check(bool(maximized(frame)) != before, 'fresh zoom not delivered')
            click(sample('zoomed'), 2)
            check(bool(maximized(frame)) == before, 'fresh restore not delivered')
            stop()
            sample('restored')
            note('passed', passed=True)
            sys.exit(0)
        if sys.argv[4:] == ['file-session']:
            open_file(frame, original['pid'], root)
            current = read_tree(frame, 4000)
            (root / 'file.json').write_text(json.dumps(current, indent=2), encoding='utf8')
            check(current['complete'] and owned(), 'lost document page')
            state = file_lights(frame, {n['address']: n for n in current['nodes']})
            note('file', nodes=len(current['nodes']), owner=owner(), leading=True, hits=[20, 8, 9])
            reset = bind('RegisterWindowMessageW', U, w.LPCWSTR)('WindowChanger.NetUI.SkinTest')
            for action, stage in [(2, 'fileMiddle'), (3, 'fileGroup')]:
                pane, points = state
                pointer(frame, points[2], True)
                check(send(pane, reset, action, 0) == 1, 'failed to recover ' + stage)
                pointer(pane, points[2], False)
                check(not maximized(frame) and owned(), 'stale file zoom after ' + stage)
                repaired = read_tree(frame, 4000)
                check(repaired['complete'], 'incomplete repaired file tree')
                state = file_lights(frame, {n['address']: n for n in repaired['nodes']})
                note(stage, sameLights=True, leading=True, staleZoom=False)
            click(state, 0, cancel=True)
            click(state, 2)
            check(maximized(frame), 'file green did not maximize')
            zoom = read_tree(frame, 4000)
            state = file_lights(frame, {n['address']: n for n in zoom['nodes']})
            click(state, 2)
            check(not maximized(frame) and owned(), 'file green did not restore')
            note('fileCommands', cancelled=True, maximized=True, restored=True)
            leave_file(frame, original['pid'])
            sample('returned')
            stop()
            sample('restored')
            note('passed', passed=True)
            sys.exit(0)
        if automatic:
            pointer(frame, state[1][0], True)
            send(frame, 0x031A)  # WM_THEMECHANGED during a pending close
            pointer(state[0], state[1][0], False)
            state = sample('theme')
        else:
            click(state, 0, cancel=True)
        check(visible(frame) and not iconic(frame), 'stale release closed document')
        click(state, 2)
        check(maximized(frame), 'green did not maximize')
        state = sample('maximized')
        click(state, 2)
        check(not maximized(frame), 'green did not restore')
        state = sample('normal')
        click(state, 1)
        check(iconic(frame), 'yellow did not minimize')
        send(frame, 0x112, 0xf120)
        check(not iconic(frame), 'restore after minimize failed')
        sample('returned')
        stop()
        sample('restored')
        start()
        state = sample('reattached')
        click(state, 0)
        deadline = time.monotonic() + 4
        while pid(frame) == original['pid'] and time.monotonic() < deadline:
            time.sleep(0.05)
        check(pid(frame) != original['pid'], 'red did not close the blank document')
        note('closed', closed=True)
        stop()
        note('passed', passed=True)
    finally:
        stop()
