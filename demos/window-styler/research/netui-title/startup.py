"""Check pre-show registration using a new, blank document on the startup test desktop."""
import json
import os
from pathlib import Path
import subprocess
import sys
import time
import ctypes as c
from ctypes import wintypes as w
from session import (reading_surface, focused_window, retire_file, open_file, leave_file, file_lights, packed, check, find, idle, pid, post, prop,
                     read_tree, send, test, visible, maximized, native_hits, to_client, bind, title_layout, mirror_hits, set_mirror)


def record(event, **fields):
    line = json.dumps(dict(event=event, **fields))
    with (root / 'session.jsonl').open('a', encoding='utf8') as output:
        print(line, file=output)
    print(line, flush=True)


def tree(stage, target=None):
    target = target or frame
    check(pid(target) == document.pid, 'blank document was replaced')
    data = read_tree(target, 4000)
    (root / (stage + '.json')).write_text(json.dumps(data, indent=2), encoding='utf8')
    check(data['complete'], data['errors'])
    return {n['address']: n for n in data['nodes']}


def view_lights(target, snapshot):
    title, = [n for n in snapshot.values() if n['class'] == 'OfficeCaption' and visible(int(n['rootHwnd'], 16))]
    pane = int(title['rootHwnd'], 16)
    branch = title
    for _ in range(4):
        branch = snapshot[branch['parent']]
    left = snapshot[branch['children'][0]]
    row = snapshot[left['children'][0]]
    lamps = [snapshot[key] for key in row['children'][:5]]
    check(len(row['children']) == 7 and lamps[0]['localLayoutCandidate'][0] == 0, 'title lost its first slot')
    return native_hits(target, pane, lamps)


def view_press(target, state, index, down):
    pane, positions = state
    point = positions[index]
    h = target if down else pane
    local = w.POINT(point.x, point.y)
    check(pid(h) == document.pid and prop(target, 'Macdows.WindowStyler.Owner.v1') == owner and
          to_client(h, c.byref(local)), 'wrong view input target')
    send(h, 0x201 if down else 0x202, int(down), packed(local))


def view_click(target, state, index):
    view_press(target, state, index, True)
    view_press(target, state, index, False)


def restart_reading():
    global host, controller, owner
    with (root / 'late-controller.log').open('w') as log:
        host = subprocess.Popen([program, '--background', '--scope-pid', str(document.pid),
                                 '--test-mode', f'reading-{document.pid}'], cwd=program.parent,
                                stdout=log, stderr=subprocess.STDOUT)
    check(idle(int(host._handle), 4000) == 0, 'controller startup failed')
    controller = find('Macdows.WindowStyler.Controller.v1', None)
    check(controller and pid(controller) == host.pid and send(controller, test, 14) == document.pid,
          'wrong controller scope')
    deadline = time.monotonic() + 4
    while not get('Owner') and time.monotonic() < deadline:
        time.sleep(.05)
    owner = get('Owner')
    rebound = tree('reading-rebound')
    record('reading-rebound', owner=owner, adapter=get('Adapter'), attempts=send(controller, test, 11))
    check(owner and get('Adapter') == 297, 'reading title not rebound')
    return rebound


def check_reading_surface(nodes, caption):
    pane, row, nav, group, actions, navigation, surface = reading_surface(frame, nodes, caption)
    state = surface(nodes)
    before = maximized(frame)
    if sys.argv[4:] == ['reading-mirror']:
        view_press(frame, state, 2, True)
        set_mirror(pane, document.pid, True)
        try:
            flipped = tree('reading-mirror')
            line = flipped[row['address']]
            keys = flipped[group]['children']
            check(line['children'] == row['children'][-3:] and flipped[nav]['children'] == navigation
                  and keys[:-5] == actions, 'reading controls lost on mirror')
            mirrored = mirror_hits(frame, pane, flipped, line, keys[-5:][::-1])
            view_press(frame, state, 2, False)
            check(maximized(frame) == before, 'reading mirror kept old press')
            view_click(frame, mirrored, 2)
            check(maximized(frame) != before, 'mirrored reading zoom failed')
        finally:
            set_mirror(pane, document.pid, False)
        view_click(frame, surface(tree('reading-unmirror')), 2)
        check(maximized(frame) == before, 'reading restore after mirror failed')
        record('reading-mirror', physicalLeft=True, oldPress=False, zoom=True, restored=True)
        return
    if sys.argv[4:] == ['reading-file']:
        view_press(frame, state, 2, True)
        open_file(frame, document.pid, root)
        page = tree('reading-file')
        active = file_lights(frame, page)
        record('reading-file', captions=sum(n['class'] == 'OfficeCaption' for n in page.values()),
               readingVisible=bool(visible(pane)), adapter=get('Adapter'))
        if pid(pane) == document.pid:
            view_press(frame, state, 2, False)
            check(maximized(frame) == before, 'stale reading press')
        stop()
        surface(tree('reading-file-released'), False)
        active = file_lights(frame, restart_reading())
        view_click(frame, active, 2)
        check(maximized(frame) != before, 'file zoom failed')
        retire_file(frame, document.pid, active[0])
        view_click(frame, surface(tree('reading-return')), 2)
        check(maximized(frame) == before, 'reading restore failed')
        record('reading-return', restored=True, sticky=True, navigation=len(navigation))
        return
    view_click(frame, state, 2)
    check(maximized(frame) != before, 'reading green inactive')
    view_click(frame, surface(tree('reading-zoom')), 2)
    check(maximized(frame) == before, 'reading restore failed')
    state = surface(tree('reading-back'))
    record('reading-commands', roundTrip=True, navigation=len(navigation), sticky=True)
    stop()
    surface(tree('reading-released'), False)
    check(not get('Owner') and all(send(pane, 0x84, 0, packed(point)) not in (8, 9, 20)
                                   for point in state[1]), 'reading lamp hits survived detach')
    rebound = restart_reading()
    view_press(frame, surface(rebound), 2, True)


def check_empty_frame(live, workbook=False):
    original = view_lights(frame, live)
    row, group = title_layout(live, original[0], False)
    before = maximized(frame)
    def inspect(stage):
        snapshot = tree(stage)
        record(stage, owner=get('Owner'), adapter=get('Adapter'), nodes=len(snapshot),
               titles=[n['rootHwnd'] for n in snapshot.values() if n['class'] == 'OfficeCaption'],
               sameRow=row['address'] in snapshot, sameGroup=group['address'] in snapshot)
        current = view_lights(frame, snapshot)
        check(get('Owner') == owner and get('Adapter') == 297, 'lost document binding')
        view_press(frame, current, 2, False)
        check(maximized(frame) == before, 'stale command crossed documents')
        view_click(frame, current, 2)
        check(maximized(frame) != before, 'zoom unavailable')
        view_click(frame, view_lights(frame, tree(stage + '-zoom')), 2)
        check(maximized(frame) == before, 'restore unavailable')
        return view_lights(frame, tree(stage + '-normal'))
    view_press(frame, original, 2, True)
    with subprocess.Popen(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                           '-File', Path(__file__).with_name('new-view.ps1'), str(frame), str(document.pid),
                           '-WorkbookEmpty' if workbook else '-EmptyFrame'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as script:
        try:
            check(script.stdout.readline().strip() == 'empty', 'expected empty frame')
            idle(int(document._handle), 3000)
            empty = inspect('empty-frame')
            view_press(frame, empty, 2, True)
            script.stdin.write('new' + chr(10))
            script.stdin.flush()
            check(script.stdout.readline().strip() == str(frame), 'document opened in a different frame')
        finally:
            script.stdin.close()
            check(script.wait(timeout=8) == 0, 'empty frame failed')
    idle(int(document._handle), 3000)
    inspect('new-document')
    record('document-return', zoom=True, staleZoom=False)
    return tree('new-document-final')


def check_ribbon_cycle(live):
    original = view_lights(frame, live)
    pane = original[0]
    row, group = title_layout(live, pane, False)
    before = maximized(frame)
    def inspect(stage):
        snapshot = tree(stage)
        current = view_lights(frame, snapshot)
        current_row, current_group = title_layout(snapshot, current[0], False)
        record(stage, samePane=current[0] == pane, sameRow=current_row['address'] == row['address'],
               sameGroup=current_group['address'] == group['address'], nodes=len(snapshot))
        check(get('Owner') == owner and get('Adapter') == 297, 'lost binding on ribbon change')
        if current_group['address'] == group['address']:
            check(current_group['children'] == group['children'], 'original commands changed')
        return current
    view_press(frame, original, 2, True)
    with subprocess.Popen(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                           '-File', Path(__file__).with_name('new-view.ps1'), str(frame), str(document.pid),
                           '-RibbonCycle'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as script:
        try:
            check(script.stdout.readline().startswith('changed '), 'ribbon unavailable')
            idle(int(document._handle), 3000)
            current = inspect('ribbon-changed')
            view_press(frame, current, 2, False)
            check(maximized(frame) == before, 'changed ribbon kept old press')
            view_press(frame, current, 2, True)
        finally:
            script.stdin.close()
            check(script.wait(timeout=8) == 0, 'ribbon restore failed')
    idle(int(document._handle), 3000)
    restored = inspect('ribbon-restored')
    view_press(frame, restored, 2, False)
    check(maximized(frame) == before, 'restored ribbon kept old press')
    view_click(frame, restored, 2)
    check(maximized(frame) != before, 'restored zoom failed')
    view_click(frame, view_lights(frame, tree('ribbon-zoom')), 2)
    check(maximized(frame) == before, 'restored green failed')
    record('ribbon-commands', roundTrip=True, staleZoom=False)


def check_reading_cycle(live):
    initial = view_lights(frame, live)
    doc_pane = initial[0]
    before = maximized(frame)
    original_row, original_group = title_layout(live, doc_pane, False)
    leading = live[live[original_row['children'][0]]['children'][0]]
    lamps = leading['children'][:5]
    previous = None
    for cycle in range(2):
        view_press(frame, initial, 2, True)
        with subprocess.Popen(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                               '-File', Path(__file__).with_name('new-view.ps1'), str(frame), str(document.pid),
                               '-ReadingView'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as script:
            try:
                check(script.stdout.readline().strip() == 'entered', 'reading unavailable')
                idle(int(document._handle), 3000)
                data = tree('reading-cycle-' + str(cycle))
                caption, = [n for n in data.values() if n['class'] == 'OfficeCaption' and
                            visible(int(n['rootHwnd'], 16))]
                pane = int(caption['rootHwnd'], 16)
                row = data[data[caption['parent']]['parent']]
                nav, _, trailing = row['children'][-3:]
                group = data[trailing]['children'][-1]
                identity = (pane, row['address'], group)
                record('reading-cycle', cycle=cycle, identity=identity, previous=previous,
                       cells=len(row['children']), documentVisible=bool(visible(doc_pane)))
                check(not visible(doc_pane) and len(row['children']) == 8 and
                      [data[n]['class'] for n in data[nav]['children']] == ['Anchor','SimpleButton','SimpleButton']
                      and len(data[group]['children']) == 4 and
                      data[data[group]['children'][0]]['class'] == 'StickyButton', 'missing reading actions')
                reading_lamps = [data[n] for n in row['children'][:5]]
                check(reading_lamps[0]['localLayoutCandidate'][0] == 0, 'reading title lost first slot')
                state = native_hits(frame, pane, reading_lamps)
                view_press(frame, initial, 2, False)
                check(maximized(frame) == before, 'stale document zoom')
                if previous:
                    view_press(frame, state, 2, False)
                    check(maximized(frame) == before, 'old reading press reached replacement')
                previous = identity
                view_click(frame, state, 2)
                check(maximized(frame) != before, 'reading zoom failed')
                zoomed = tree('reading-cycle-zoom-' + str(cycle))
                view_click(frame, native_hits(frame, pane, [zoomed[n] for n in row['children'][:5]]), 2)
                check(maximized(frame) == before, 'reading restore failed')
                view_press(frame, state, 2, True)
                if cycle:
                    set_mirror(doc_pane, document.pid, True)
            finally:
                script.stdin.close()
                check(script.wait(timeout=8) == 0, 'cannot return to document')
        idle(int(document._handle), 3000)
        try:
            returned = tree('editing-cycle-' + str(cycle))
            row, group = title_layout(returned, doc_pane, False)
            check(row['address'] == original_row['address'] and get('Owner') == owner, 'lost editing title')
            if cycle:
                check(group['children'] == original_group['children'] + lamps[::-1] and
                      returned[leading['address']]['children'] == leading['children'][5:], 'hidden mirror missed')
                current = mirror_hits(frame, doc_pane, returned, row, lamps)
            else:
                current = view_lights(frame, returned)
            view_press(frame, current, 2, False)
            check(maximized(frame) == before, 'stale reading zoom')
            record('editing-cycle', cycle=cycle, oldPaneVisible=bool(visible(pane)),
                   oldRowRetained=previous[1] in returned, oldGroupRetained=previous[2] in returned)
        finally:
            if cycle:
                set_mirror(doc_pane, document.pid, False)
        initial = view_lights(frame, tree('editing-forward-' + str(cycle)))
    view_click(frame, initial, 2)
    check(maximized(frame) != before, 'editing zoom failed')
    view_click(frame, view_lights(frame, tree('editing-zoom')), 2)
    check(maximized(frame) == before, 'editing restore failed')


def check_view_change(live, reading, workbook=False):
    mode = 'workbook-full' if workbook else 'reading-view' if reading else 'full-screen'
    old = view_lights(frame, live)
    before = maximized(frame)
    view_press(frame, old, 2, True)
    with subprocess.Popen(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                           '-File', Path(__file__).with_name('new-view.ps1'), str(frame), str(document.pid),
                           '-WorkbookFull' if workbook else '-ReadingView' if reading else '-FullScreen'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True) as script:
        try:
            check(script.stdout.readline().strip() == 'entered', mode + ' unavailable')
            idle(int(document._handle), 3000)
            full = tree(mode)
            captions = [n for n in full.values() if n['class'] == 'OfficeCaption' and visible(int(n['rootHwnd'], 16))]
            record(mode, visibleCaptions=len(captions), originalVisible=bool(visible(old[0])),
                   owner=get('Owner'), adapter=get('Adapter'),
                   sameCaption=bool(captions and captions[0]['address'] in live))
            if reading:
                caption, = captions
                current = int(caption['rootHwnd'], 16)
                parent_of = bind('GetParent', w.HWND, w.HWND)
                name_of = bind('GetClassNameW', c.c_int, w.HWND, w.LPWSTR, c.c_int)
                chain = []
                while current != frame:
                    check(current and pid(current) == document.pid, 'unrelated reading title')
                    name = c.create_unicode_buffer(128)
                    name_of(current, name, len(name))
                    chain.append([name.value, hex(current)])
                    current = parent_of(current)
                row = full[full[caption['parent']]['parent']]
                record('reading-title', chain=chain, children=len(row['children']))
                check(not visible(old[0]) and caption['address'] not in live, 'expected alternate title')
                check_reading_surface(full, caption)
            elif workbook and captions:
                # Excel can keep an editable title above a collapsed Ribbon.
                pane, lamps = view_lights(frame, full)
                check(get('Owner') == owner and get('Adapter') == 297, 'full screen lost its title')
                record('workbook-title', samePane=pane == old[0], lamps=len(lamps), leading=True)
            else:
                check(not captions and not visible(old[0]), 'unexpected visible title')
        finally:
            script.stdin.close()
            check(script.wait(timeout=8) == 0, mode + ' return failed')
    idle(int(document._handle), 3000)
    restored = tree('normal-view')
    current = view_lights(frame, restored)
    check(maximized(frame) == before and get('Owner') == owner, 'window state lost')
    if current[0] == old[0]:
        view_press(frame, old, 2, False)
        check(maximized(frame) == before, mode + ' kept stale press')
    view_click(frame, current, 2)
    check(maximized(frame) != before, 'green lamp failed')
    view_click(frame, view_lights(frame, tree('normal-zoom')), 2)
    check(maximized(frame) == before, 'restore failed')
    record('normal-view', samePane=current[0] == old[0], zoom=True)
    return tree('normal-return')


def check_pane_state(live):
    state = view_lights(frame, live)
    pane = state[0]
    enabled = bind('IsWindowEnabled', w.BOOL, w.HWND)
    enable = bind('EnableWindow', w.BOOL, w.HWND, w.BOOL)
    position = bind('SetWindowPos', w.BOOL, w.HWND, w.HWND, c.c_int, c.c_int, c.c_int, c.c_int, w.UINT)
    check(pid(pane) == document.pid and pane != frame and enabled(pane), 'expected enabled title child')
    before = maximized(frame)
    view_press(frame, state, 2, True)
    focus = focused_window(frame, document.pid)
    send(focus, 0x100, 27, 1)
    send(focus, 0x101, 27, 0xc0000001)
    view_press(frame, state, 2, False)
    record('escape-press', focus=focus, pane=pane, frame=frame, staleZoom=maximized(frame) != before)
    check(maximized(frame) == before, 'Escape did not cancel held green lamp')
    # Hide and show the caption child without moving, activating or resizing it.
    view_press(frame, state, 2, True)
    flags = 1 | 2 | 4 | 16
    try:
        check(position(pane, None, 0, 0, 0, 0, flags | 128) and not visible(pane), 'hide pane')
    finally:
        check(position(pane, None, 0, 0, 0, 0, flags | 64) and visible(pane), 'restore pane')
    view_press(frame, state, 2, False)
    stale = maximized(frame) != before
    state = view_lights(frame, tree('pane-returned'))
    check(state[0] == pane, 'host recreated title child')
    prior = maximized(frame)
    try:
        enable(pane, False)
        check(not enabled(pane) and enabled(frame), 'title must be disabled independently')
        view_click(frame, state, 2)
        disabled = maximized(frame) != prior
    finally:
        enable(pane, True)
    record('pane-state', staleZoom=stale, disabledZoom=disabled, enabled=bool(enabled(pane)))
    check(not stale and not disabled, 'inactive child allowed zoom')
    for phase in ('zoom', 'restore'):
        view_click(frame, view_lights(frame, tree('pane-' + phase)), 2)
        check(maximized(frame) == (not before if phase == 'zoom' else before), 'fresh zoom rejected')
    record('pane-resumed', roundTrip=True, samePane=view_lights(frame, tree('pane-after'))[0] == pane)


def check_document_container(live, theme=False):
    parent = bind('GetParent', w.HWND, w.HWND)
    enabled = bind('IsWindowEnabled', w.BOOL, w.HWND)
    enable = bind('EnableWindow', w.BOOL, w.HWND, w.BOOL)
    name = bind('GetClassNameW', c.c_int, w.HWND, w.LPWSTR, c.c_int)
    position = bind('SetWindowPos', w.BOOL, w.HWND, w.HWND, c.c_int, c.c_int, c.c_int, c.c_int, w.UINT)
    state = view_lights(frame, live)
    pane = state[0]
    hosts = []
    h = parent(pane)
    while h != frame:
        check(h and pid(h) == document.pid and enabled(h) and visible(h), 'invalid document container')
        label = c.create_unicode_buffer(128)
        name(h, label, len(label))
        hosts.append((h, label.value))
        h = parent(h)
    check(hosts, 'no intermediate document container')
    record('document-chain', containers=[label for _, label in hosts])
    host = hosts[0][0]
    before = maximized(frame)
    if theme:
        # Only a title ancestor receives the notification. The frame and
        # pane see it only if the application forwards it.
        for event, msg, param, (recipient, role) in [
                ('theme', 0x31a, 0, hosts[0]), ('colors', 0x15, 0, hosts[0]),
                ('outer-theme', 0x31a, 0, hosts[-1]), ('outer-colors', 0x15, 0, hosts[-1]),
                ('composition', 0x31e, 0, hosts[0]), ('outer-composition', 0x31e, 0, hosts[-1]),
                ('contrast', 0x1a, 0x43, hosts[-1]), ('metrics', 0x1a, 0x2a, hosts[0])]:
            view_press(frame, state, 2, True)
            send(recipient, msg, param)
            view_press(frame, state, 2, False)
            stale = maximized(frame) != before
            record('container-appearance', host=role, reason=event, staleZoom=stale)
            check(not stale, 'owner appearance kept a stale zoom after ' + event)
            state = view_lights(frame, tree('after-' + event))
            check(state[0] == pane and get('Owner') == owner, 'caption ownership changed')
        for phase in ('zoom', 'restore'):
            view_click(frame, view_lights(frame, tree('appearance-' + phase)), 2)
            check(maximized(frame) == (not before if phase == 'zoom' else before), 'fresh zoom rejected')
        record('appearance-return', samePane=True, freshZoom=True)
        return
    # Move only an intermediate child, leaving both the outer window and
    # the caption pane's local layout unchanged. A stale release hits Green.
    bounds = bind('GetWindowRect', w.BOOL, w.HWND, c.POINTER(w.RECT))
    def origin(target):
        rect = w.RECT()
        check(pid(target) == document.pid and bounds(target, c.byref(rect)), 'missing host bounds')
        return w.POINT(rect.left, rect.top)
    start = origin(host)
    check(to_client(parent(host), c.byref(start)), 'missing host parent')
    initial = origin(pane)
    view_press(frame, state, 2, True)
    try:
        check(position(host, None, start.x + 32, start.y, 0, 0, 1 | 4 | 16), 'move ancestor')
        moved = origin(pane)
        check(moved.x != initial.x, 'pane did not follow its ancestor')
    finally:
        check(position(host, None, start.x, start.y, 0, 0, 1 | 4 | 16), 'restore ancestor')
    returned = origin(pane)
    check((returned.x, returned.y) == (initial.x, initial.y), 'pane did not return')
    view_press(frame, state, 2, False)
    moved_zoom = maximized(frame) != before
    record('ancestor-move', host=hosts[0][1], staleZoom=moved_zoom)
    check(not moved_zoom, 'ancestor movement kept a stale zoom')
    def extent():
        rect = w.RECT()
        check(pid(host) == document.pid and bounds(host, c.byref(rect)), 'missing host size')
        return rect.right - rect.left, rect.bottom - rect.top
    width, height = extent()
    check(width > 64, 'short title host')
    view_press(frame, state, 2, True)
    try:
        check(position(host, None, 0, 0, width - 32, height, 2 | 4 | 16) and
              extent() == (width - 32, height), 'resize ancestor')
    finally:
        check(position(host, None, 0, 0, width, height, 2 | 4 | 16) and
              extent() == (width, height), 'restore ancestor size')
    view_press(frame, state, 2, False)
    resized_zoom = maximized(frame) != before
    record('ancestor-resize', host=hosts[0][1], staleZoom=resized_zoom)
    check(not resized_zoom, 'ancestor resize kept a stale zoom')
    try:
        enable(host, False)
        check(not enabled(host) and enabled(pane) and enabled(frame), 'expected only host disabled')
        view_click(frame, state, 2)
        disabled = maximized(frame) != before
    finally:
        enable(host, True)
    if disabled:
        state = view_lights(frame, tree('after-disabled'))
    before = maximized(frame)
    view_press(frame, state, 2, True)
    try:
        enable(host, False)
        check(not enabled(host), 'disable during press')
    finally:
        enable(host, True)
    view_press(frame, state, 2, False)
    stale = maximized(frame) != before
    if stale:
        state = view_lights(frame, tree('after-stale'))
    before = maximized(frame)
    host = hosts[-1][0]
    view_press(frame, state, 2, True)
    flags = 1 | 2 | 4 | 16
    try:
        check(position(host, None, 0, 0, 0, 0, flags | 128) and not visible(pane), 'hide container')
    finally:
        check(position(host, None, 0, 0, 0, 0, flags | 64) and visible(pane), 'show container')
    view_press(frame, state, 2, False)
    hidden = maximized(frame) != before
    record('document-container', disabledZoom=disabled, staleZoom=stale, hiddenZoom=hidden)
    check(not (disabled or stale or hidden), 'inactive container allowed zoom')
    for phase in ('zoom', 'restore'):
        view_click(frame, view_lights(frame, tree('document-' + phase)), 2)
        check(maximized(frame) == (not before if phase == 'zoom' else before), 'fresh zoom rejected')
    record('document-resumed', roundTrip=True, samePane=view_lights(frame, tree('document-after'))[0] == pane)


def check_file_container(live):
    parent = bind('GetParent', w.HWND, w.HWND)
    enabled = bind('IsWindowEnabled', w.BOOL, w.HWND)
    enable = bind('EnableWindow', w.BOOL, w.HWND, w.BOOL)
    document_pane = view_lights(frame, live)[0]
    open_file(frame, document.pid, root)
    try:
        state = file_lights(frame, tree('file'))
        pane = state[0]
        host = parent(pane)
        check(host and parent(host) == frame and pid(host) == document.pid and enabled(host),
              'expected enabled file container')
        before = maximized(frame)
        try:
            enable(host, False)
            check(not enabled(host) and enabled(pane) and enabled(frame), 'expected only host disabled')
            view_click(frame, state, 2)
            changed = maximized(frame) != before
        finally:
            enable(host, True)
        record('file-container', host=hex(host), pane=hex(pane), disabledZoom=changed)
        check(not changed, 'disabled file container allowed zoom')
        for phase in ('zoom', 'restore'):
            view_click(frame, file_lights(frame, tree('file-' + phase)), 2)
            check(maximized(frame) == (not before if phase == 'zoom' else before), 'file zoom rejected')
    finally:
        leave_file(frame, document.pid)
    check(view_lights(frame, tree('back'))[0] == document_pane, 'document title lost')
    record('file-resumed', roundTrip=True, documentRetained=True)


def check_mirror(live):
    def check_surface(original, state, file=False):
        pane, _ = state
        label = 'file' if file else 'document'
        row, group = title_layout(original, pane, file)
        leading = row if file else original[original[row['children'][0]]['children'][0]]
        lamps = leading['children'][:5]
        after = leading['children'][5:]

        def mirrored(stage):
            data = tree(label + '-' + stage)
            current, current_group = title_layout(data, pane, file)
            keys = current_group['children']
            record(stage, surface=label, owner=get('Owner'), group=len(keys),
                   cells=[data[k].get('localLayoutCandidate') for k in keys[-5:]])
            check(get('Owner') == owner and data[leading['address']]['children'] == after and
                  keys == group['children'] + lamps[::-1], 'direction lost original siblings or lamps')
            return mirror_hits(frame, pane, data, current, lamps)

        before = maximized(frame)
        view_press(frame, state, 2, True)
        try:
            set_mirror(pane, document.pid, True)
            reverse = mirrored('mirrored')
            view_press(frame, reverse, 2, False)
            check(maximized(frame) == before, 'stale press after mirror')
            view_click(frame, reverse, 2)
            check(maximized(frame) != before, 'mirrored green inactive')
            view_click(frame, mirrored('resized'), 2)
            check(maximized(frame) == before, 'mirrored green did not restore')
        finally:
            set_mirror(pane, document.pid, False)
        restored = tree(label + '-ltr')
        check(restored[leading['address']]['children'] == leading['children'] and
              restored[group['address']]['children'] == group['children'], 'business controls changed')
        (file_lights if file else view_lights)(frame, restored)
        record('direction-restored', surface=label, retained=True, oldPressCancelled=True, zoom=True)

    check_surface(live, view_lights(frame, live))
    open_file(frame, document.pid, root)
    try:
        page = tree('file')
        check_surface(page, file_lights(frame, page), True)
    finally:
        leave_file(frame, document.pid)
    view_lights(frame, tree('back'))


def pane_point(h):
    diag = bind('RegisterWindowMessageW', w.UINT, w.LPCWSTR)('Macdows.WindowStyler.Diagnostics.v1')
    check(pid(h) == document.pid and not bind('GetMenu', w.HMENU, w.HWND)(h), 'extra menu row')
    redraw = bind('RedrawWindow', w.BOOL, w.HWND, c.c_void_p, w.HANDLE, w.UINT)
    check(redraw(h, None, None, 0x241), 'header repaint failed')
    outer = w.RECT()
    check(bind('GetWindowRect', w.BOOL, w.HWND, c.POINTER(w.RECT))(h, c.byref(outer)), 'missing pane')
    dpi = bind('GetDpiForWindow', w.UINT, w.HWND)(h)
    # The COM call can return before the new floating HWND paints.
    # Wait only in this isolated test for the first committed glyph.
    deadline = time.monotonic() + 1
    while True:
        point = w.POINT(send(h, diag, 16), send(h, diag, 17))
        if (point.x and point.y) or time.monotonic() >= deadline:
            break
        time.sleep(.015)
    if not point.x or not point.y:
        record('lost-header', geometry=[send(h, diag, i) for i in (6,9,10,12,15,16,17)],
               adapter=prop(h, 'Macdows.WindowStyler.Adapter.v1'))
    check(abs(point.x - outer.left - round(18 * dpi / 96)) <= 1 and
          0 < point.y - outer.top < round(48 * dpi / 96) and
          send(h, diag, 6) == 297 and not send(h, diag, 12) and not send(h, diag, 15) and
          send(h, 0x84, 0, packed(point)) == 1 and to_client(h, c.byref(point)), 'missing client lamp')
    return point


def check_pane_pair():
    proc = subprocess.Popen(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                             '-File', Path(__file__).with_name('new-view.ps1'), str(frame), str(document.pid),
                             '-PanePair'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    try:
        check(proc.stdout.readline().strip() == 'shown', 'two panes unavailable')
        def state(command):
            proc.stdin.write(command + chr(10))
            proc.stdin.flush()
            line = proc.stdout.readline().strip()
            record('pane-pair', command=command, bars=line)
            one, two = line.split()
            return [list(map(int, data.split(','))) if data != 'hidden' else [] for data in (one, two)]
        get_menu = bind('GetMenu', w.HMENU, w.HWND)
        get_owner = bind('GetWindow', w.HWND, w.HWND, w.UINT)
        bounds = bind('GetWindowRect', w.BOOL, w.HWND, c.POINTER(w.RECT))
        def inspect(bar):
            h, policy, position, controls, body = bar
            check(pid(h) == document.pid and get_owner(h, 4) == frame and visible(h) and
                  prop(h, 'Macdows.WindowStyler.Adapter.v1') == 297 and
                  (policy, position, controls, body) == (73, 4, 1, 5746), 'unexpected work pane')
            point = pane_point(h)
            return h, packed(point), packed(point)

        first, second = state('status')
        bar_id, down, up = inspect(first)
        other = inspect(second)[0]
        check(first[0] != second[0] and bar_id != other, 'panes share a command')
        if scenario == 'pane-view':
            h = first[0]
            send(h, 0x201, 1, down)
            proc.stdin.write('new-view\n')
            proc.stdin.flush()
            peer = int(proc.stdout.readline().strip())
            check(peer != frame and pid(peer) == document.pid and visible(peer), 'second view not active')
            view_lights(peer, tree('pane-peer', peer))
            record('peer-open', peer=peer, originalVisible=bool(visible(h)), originalOwner=get_owner(h, 4),
                   originalMenu=get_menu(h), ownSession=prop(peer, 'Macdows.WindowStyler.Owner.v1') == owner)
            check(not visible(h) and not get_menu(h) and not get_menu(second[0]),
                  'original view retained hidden title input')
            state('return-view')
            def visible_bars():
                find_next = bind('FindWindowExW', w.HWND, w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR)
                bar = None
                bars = []
                while bar := find_next(None, bar, 'MsoCommandBar', None):
                    if pid(bar) == document.pid and visible(bar):
                        bars.append([bar, get_owner(bar,4), get_menu(bar)])
                return bars
            record('active-bars', windows=visible_bars())
            if not visible_bars():
                # Background test desktops do not get foreground activation.
                send(frame, 0x1c, 1)
                send(frame, 6, 1, peer)
                record('activated-bars', windows=visible_bars())
            resumed = state('status')
            check(resumed == [first, second], 'original panes not restored on activation')
            active, pointer, release = inspect(resumed[0])
            sibling = inspect(resumed[1])[0]
            # Both command bars must stay in their original client rows.
            # Deliver the old pointer release after the view transition.
            send(h, 0x202, 0, up)
            check(state('status') == resumed, 'stale release crossed document switch')
            record('pane-view-release', sameWindows=True, sameBars=active == bar_id and sibling == other,
                   retained=True)
            state('close-view')
            record('after-close', windows=visible_bars())
            returned = state('status')
            for bar in returned:
                if bar:
                    target = bar[0]
                    record('resumed', window=target, visible=bool(visible(target)), parent=get_owner(target,4),
                           adapter=prop(target,'Macdows.WindowStyler.Adapter.v1'), menu=get_menu(target),
                           sync=prop(target,'Macdows.WindowStyler.Startup.Synchronous.v1'))
            check(returned == resumed and inspect(returned[1])[0] == sibling, 'sibling lost after peer exit')
            active, pointer, release = inspect(returned[0])
            send(returned[0][0], 0x201, 1, pointer)
            send(returned[0][0], 0x202, 0, release)
            time.sleep(.15)
            check(state('status') == [[], returned[1]] and inspect(returned[1])[0] == sibling,
                  'fresh close did not isolate first pane')
            view_lights(frame, tree('surviving-document'))
            stop()
            check(state('status') == [[], [returned[1][0],65,4,1,5746]] and not get_menu(returned[1][0]),
                  'sibling not restored')
            record('pane-view-close', freshClose=True, siblingRestored=True)
            return
        if sys.argv[4:] == ['pane-cancel']:
            h = first[0]
            for target, message, stage in ((h, 0x100, 'pane-escape'), (frame, 0x100, 'document-escape'),
                                           (frame, 0x104, 'system-escape'), (frame, 0x1f, 'pointer'),
                                           (frame, 0x211, 'owner-menu')):
                send(h, 0x201, 1, down)
                send(target, message, 0x1b if message in (0x100, 0x104) else 0, 1)
                if message == 0x211:
                    send(target, 0x212)
                send(h, 0x202, 0, up)
                kept = state('status') == [first, second]
                record('owner-cancel', stage=stage, retained=kept)
                check(kept and inspect(first)[0] == bar_id and inspect(second)[0] == other,
                      'stale pane close after owner cancellation')
            send(h, 0x201, 1, down)
            send(h, 0x202, 0, up)
            time.sleep(.15)
            check(state('status') == [[], second] and inspect(second)[0] == other,
                  'fresh close did not isolate first pane')
            view_lights(frame, tree('surviving-document'))
            stop()
            check(state('status') == [[], [second[0],65,4,1,5746]] and not get_menu(second[0]),
                  'sibling not restored')
            record('owner-cancel-return', freshClose=True, siblingRestored=True)
            return
        if sys.argv[4:] == ['pane-refresh']:
            draw = bind('RedrawWindow', w.BOOL, w.HWND, c.c_void_p, w.HANDLE, w.UINT)
            client = bind('GetClientRect', w.BOOL, w.HWND, c.POINTER(w.RECT))
            h = first[0]
            def size():
                box = w.RECT()
                check(client(h, c.byref(box)), 'no client area')
                return box.right, box.bottom
            try:
                for rtl in (False, True):
                    if rtl:
                        set_mirror(h, document.pid, True)
                    current, down, up = inspect(first)
                    check(current == bar_id, 'pane replaced before refresh')
                    before = size()
                    send(h, 0x201, 1, down)
                    send(h, 0x31a)
                    check(not get_menu(h) and draw(h, None, None, 0x241), 'native header redraw failed')
                    send(h, 0x202, 0, up)
                    kept = state('status') == [first, second]
                    record('pane-refresh', rtl=rtl, menu=get_menu(h), retained=kept,
                           bodyBefore=before, bodyAfter=size())
                    check(kept and inspect(first)[0] == bar_id and inspect(second)[0] == other and
                          size() == before, 'lamp or original body lost during redraw')
            finally:
                if (pid(h) == document.pid and visible(h) and
                        bind('GetWindowLongW', w.LONG, w.HWND, c.c_int)(h, -20) & 0x400000):
                    set_mirror(h, document.pid, False)
            _, down, up = inspect(first)
            send(h, 0x201, 1, down)
            send(h, 0x202, 0, up)
            time.sleep(.15)
            check(state('status') == [[], second] and inspect(second)[0] == other,
                  'recreated red did not isolate its pane')
            view_lights(frame, tree('surviving-document'))
            stop()
            check(state('status') == [[], [second[0],65,4,1,5746]] and not get_menu(second[0]),
                  'sibling not restored')
            record('pane-refresh-return', freshClose=True, siblingRestored=True)
            return
        if sys.argv[4:] == ['pane-move']:
            move = bind('SetWindowPos', w.BOOL, w.HWND, w.HWND, c.c_int, c.c_int, c.c_int, c.c_int, w.UINT)
            def round_trip(target):
                origin = w.RECT()
                check(bounds(target, c.byref(origin)), 'missing original bounds')
                def relocate(x):
                    actual = w.RECT()
                    check(pid(target) == document.pid and
                          move(target, None, x, origin.top, 0, 0, 1 | 4 | 16) and
                          bounds(target, c.byref(actual)) and actual.left == x and
                          actual.right - actual.left == origin.right - origin.left and
                          (actual.top, actual.bottom) == (origin.top, origin.bottom), 'window did not move intact')
                try:
                    relocate(origin.left + 32)
                finally:
                    relocate(origin.left)
            send(first[0], 0x201, 1, down)
            round_trip(first[0])
            send(first[0], 0x202, 0, up)
            kept = state('status') == [first, second]
            record('pane-move', roundTrip=True, retained=kept)
            check(kept and inspect(first)[0] == bar_id and inspect(second)[0] == other,
                  'old release closed a moved pane')
            # The next deliberate click must still work on the moved pane.
            send(first[0], 0x201, 1, down)
            send(first[0], 0x202, 0, up)
            time.sleep(.15)
            check(state('status') == [[], second] and inspect(second)[0] == other,
                  'fresh close did not isolate moved pane')
            lights = view_lights(frame, tree('surviving-document'))
            was_zoomed = maximized(frame)
            if was_zoomed:
                view_click(frame, lights, 2)
                lights = view_lights(frame, tree('before-move'))
            check(not maximized(frame), 'need normal document for move')
            view_press(frame, lights, 2, True)
            round_trip(frame)
            view_press(frame, lights, 2, False)
            check(not maximized(frame), 'old release zoomed moved document')
            view_click(frame, view_lights(frame, tree('after-move')), 2)
            check(maximized(frame), 'fresh green did not zoom')
            if not was_zoomed:
                view_click(frame, view_lights(frame, tree('zoomed')), 2)
            check(maximized(frame) == was_zoomed, 'document state not restored')
            record('document-move', staleZoom=False, freshZoom=True, restored=True)
            stop()
            check(state('status') == [[], [second[0],65,4,1,5746]] and not get_menu(second[0]),
                  'sibling not restored')
            record('pane-move-return', freshClose=True, siblingRestored=True)
            return
        send(first[0], 0x201, 1, down)
        send(frame, 0x31a)
        send(first[0], 0x202, 0, up)
        check(state('status') == [first, second], 'old press survived theme')
        # Simulate an Office style reload that writes back the original
        # mask before changing layout direction, without WM_THEMECHANGED.
        kept, reset = state('reset-second')
        # A client repaint may already have reclaimed the protection bit.
        check(kept == first and reset in ([second[0],65,4,1,5746], second), 'wrong pane reset')
        try:
            set_mirror(second[0], document.pid, True)
            kept, refreshed = state('status')
            check(kept == first and refreshed == second, 'style change left original close enabled')
            check(inspect(refreshed)[0] == other and inspect(kept)[0] == bar_id, 'style replaced a pane')
        finally:
            set_mirror(second[0], document.pid, False)
        old = second[0]
        kept, docked = state('dock')
        check(kept == first and inspect(kept)[0] == bar_id and docked[1:] == [65,2,1,5746]
              and not get_menu(old) and not visible(old), 'dock affected sibling or left controls')
        kept, new = state('float')
        new_bar, down, up = inspect(new)
        check(kept == first and inspect(kept)[0] == bar_id and new_bar != bar_id, 'lost sibling')
        send(new[0], 0x201, 1, down)
        send(new[0], 0x202, 0, up)
        time.sleep(.15)
        check(state('status') == [first, []] and not get_menu(new[0]) and
              inspect(first)[0] == bar_id, 'close affected another pane')
        view_lights(frame, tree('surviving-document'))
        kept, reopened = state('reopen')
        check(kept == first and inspect(reopened)[0] != bar_id, 'reopen lost sibling')
        stop()
        native = state('status')
        for before, after in zip((first, reopened), native):
            check(after == [before[0],65,4,1,5746] and not get_menu(after[0]) and
                  not prop(after[0], 'Macdows.WindowStyler.Adapter.v1'), 'incomplete handback')
        # The two work panes have the same control ID. Close the original
        # HWND after handback and check that only its own bar disappears.
        send(first[0], 0x10)
        check(not visible(first[0]) and state('status') == [[], native[1]],
              'native close did not isolate the first pane')
        record('pair-returned', distinctPanes=True, addedMenus=0, siblingRetained=True, originalControls=True)
    finally:
        proc.communicate('hide' + chr(10), timeout=6)
    check(proc.returncode == 0, 'failed to restore panes')


def check_task_pane(live):
    if sys.argv[4:] == ['task-pane']:
        lights = view_lights(frame, live)
        previous = maximized(frame)
        view_press(frame, lights, 2, True)
        send(frame, 0x15)
        view_press(frame, lights, 2, False)
        check(maximized(frame) == previous, 'stale zoom after system color change')
        record('document-color', staleZoom=False)
    name_of = bind('GetClassNameW', c.c_int, w.HWND, w.LPWSTR, c.c_int)
    get_owner = bind('GetWindow', w.HWND, w.HWND, w.UINT)
    find_next = bind('FindWindowExW', w.HWND, w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR)
    flags = bind('GetWindowLongW', c.c_long, w.HWND, c.c_int)
    def top_windows():
        h = None
        result = set()
        while (h := find_next(None, h, None, None)):
            if pid(h) == document.pid and visible(h):
                result.add(h)
        return result
    previous = top_windows()
    proc = subprocess.Popen(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                             '-File', Path(__file__).with_name('new-view.ps1'), str(frame), str(document.pid),
                             '-TaskPane'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
    try:
        check(proc.stdout.readline().strip() == 'shown', 'task pane unavailable')
        new = top_windows() - previous
        current = tree('with-pane')
        view_lights(frame, current)
        record('pane-shown', newWindows=len(new), extraNodes=len(current.keys()-live.keys()))
        def is_tool(h):
            name = c.create_unicode_buffer(128)
            name_of(h, name, len(name))
            return name.value == 'MsoCommandBar' and get_owner(h, 4) == frame and pid(h) == document.pid
        tools = list(filter(is_tool, new))
        check(len(tools) == 1, 'expected one floating command bar')
        h = tools[0]
        for kind in ('window-tree', 'layout-buttons', 'caption-commands', 'original-raster'):
            subprocess.run([program.parent / 'TitleCapabilityProbe.exe', str(h), str(document.pid),
                            root / (kind + '.json'), '--' + kind], timeout=6, check=True)
        data = read_tree(h, 3000)
        (root / ('pane-' + str(h) + '.json')).write_text(json.dumps(data, indent=2), encoding='utf8')
        record('tool', role='MsoCommandBar', window=h, owner=get_owner(h, 4), style=hex(flags(h,-16)&0xffffffff),
               extended=hex(flags(h,-20)&0xffffffff), adapter=prop(h,'Macdows.WindowStyler.Adapter.v1'),
               nodes=len(data['nodes']), complete=data['complete'])
        def request(line):
            proc.stdin.write(line + chr(10))
            proc.stdin.flush()
            return proc.stdout.readline().strip()
        get_menu = bind('GetMenu', w.HMENU, w.HWND)
        def inspect_bar(stage):
            state = request('status').split()
            check(state[:5] == [str(h),'73','True','1','5746'], 'missing protection or lost host control')
            point = pane_point(h)
            client = w.RECT()
            check(bind('GetClientRect', w.BOOL, w.HWND, c.POINTER(w.RECT))(h, c.byref(client)) and
                  client.bottom == int(state[5]), 'non-client row added or body clipped')
            record(stage, state=state, height=client.bottom, menu=get_menu(h), center=[point.x, point.y])
            return h

        def content_layout(path, target):
            nodes = json.loads(path.read_text(encoding='utf8'))['elements']
            top = nodes[0]['rect']
            check(nodes[0]['nativeHwnd']==target, 'unexpected command bar root')
            controls = [n for n in nodes if n['controlType']==50000 and not n['offscreen']]
            check(len(controls)==3 and all(n['rect'][3] <= top[3] for n in controls),
                  'tool lost original body actions')
            dropdown = [n for n in nodes if n['controlType']==50011 and n['parent']==nodes[0]['id']]
            check(dropdown, 'missing native dropdown')
            return [(n['rect'][0]-top[0],top[3]-n['rect'][3]) for n in controls]
        mounted_body = content_layout(root / 'window-tree.json', h)
        pane_id = inspect_bar('mounted-tool')
        if sys.argv[4:] == ['task-pane-dock']:
            # The original dropdown must remain at the trailing edge.
            nodes = json.loads((root / 'window-tree.json').read_text(encoding='utf8'))['elements']
            dropdown, = [n for n in nodes if n['controlType']==50011 and n['parent']==nodes[0]['id']]
            left,top,right,bottom = dropdown['rect']
            point = w.POINT((left+right)//2, (top+bottom)//2)
            check(to_client(h,c.byref(point)), 'host dropdown unavailable')
            before = top_windows()
            check(post(h,0x201,1,packed(point)) and post(h,0x202,0,packed(point)), 'host menu input refused')
            time.sleep(.18)
            popup = top_windows()-before
            classes = []
            for window in popup:
                name = c.create_unicode_buffer(128)
                name_of(window,name,len(name))
                classes.append(name.value)
            record('dropdown', classes=classes)
            post(h,0x100,0x1b,0)
            time.sleep(.12)
            check(not (popup & top_windows()), 'dropdown did not dismiss')
            old=h
            check('MsoCommandBarPopup' in classes, 'native dropdown did not open')
            request('dock')
            view_lights(frame,tree('docked'))
            state=request('status').split()
            docked=int(state[0])
            parent=bind('GetAncestor', w.HWND, w.HWND, w.UINT)(docked,2)
            record('docked', state=state, parent=parent, frame=frame, oldVisible=bool(visible(old)), oldMenu=get_menu(old),
                   oldAdapter=prop(old,'Macdows.WindowStyler.Adapter.v1'))
            check(state[1:5]==['65','True','1','5746'] and state[-1]=='2' and parent==frame,
                  'expected native right dock')
            check(not visible(old) and not get_menu(old) and not prop(old,'Macdows.WindowStyler.Adapter.v1'),
                  'old floating controls still active')
            state=request('float').split()
            h=int(state[0])
            record('floating-again', state=state, window=h, menu=get_menu(h))
            check(state[-1]=='4' and is_tool(h), 'floating tool not restored')
            pane_id=inspect_bar('after-dock')
        def press_red():
            point = pane_point(h)
            send(h, 0x201, 1, packed(point))
            return point
        if sys.argv[4:] == ['task-pane']:
            for target, role in ((h, 'pane'), (frame, 'document')):
                for message, action in ((0x15, 0), (0x1a, 0x43), (0x1a, 0x2a), (0x31e, 0)):
                    point = press_red()
                    send(target, message, action)
                    send(h, 0x202, 0, packed(point))
                    kept = bool(visible(h) and is_tool(h) and not get_menu(h))
                    record('pane-settings', role=role, message=message, action=action, retained=kept)
                    check(kept, 'old press closed pane after ' + role + ' settings')

            # A command bar may reflow in place without a sizing loop.
            bounds = bind('GetWindowRect', w.BOOL, w.HWND, c.POINTER(w.RECT))
            position = bind('SetWindowPos', w.BOOL, w.HWND, w.HWND, c.c_int, c.c_int, c.c_int, c.c_int, w.UINT)
            outer = w.RECT()
            check(bounds(h, c.byref(outer)), 'missing original tool bounds')
            width, height = outer.right - outer.left, outer.bottom - outer.top
            def resize(width):
                new = w.RECT()
                check(is_tool(h) and position(h, None, 0, 0, width, height, 2 | 4 | 16)
                      and bounds(h, c.byref(new)) and new.right - new.left == width, 'pane resize failed')
            point = press_red()
            try:
                resize(width + 64)
            finally:
                resize(width)
            send(h, 0x202, 0, packed(point))
            retained = bool(visible(h) and is_tool(h) and not get_menu(h))
            record('pane-reflow', retained=retained)
            check(retained, 'old press closed resized pane')

            # A client-only repaint may also restore the original close command.
            point = press_red()
            reset = request('reset-close').split()
            record('host-reset', state=reset)
            check(reset[0] == str(h) and reset[1] in ('65', '73') and reset[2] == 'True',
                  'wrong bar after reset')
            redraw = bind('RedrawWindow', w.BOOL, w.HWND, c.c_void_p, w.HANDLE, w.UINT)
            check(redraw(h, None, None, 0x241), 'client redraw failed')
            check(inspect_bar('repainted-tool') == pane_id, 'repaint replaced pane')
            send(h, 0x202, 0, packed(point))
            check(is_tool(h) and visible(h), 'old press closed repainted tool')
        point = press_red()
        send(h, 0x31a)
        send(h, 0x202, 0, packed(point))
        check(visible(h) and is_tool(h), 'theme ran an old close')
        inspect_bar('theme-tool')
        if sys.argv[4:] == ['task-pane-mirror']:
            point = press_red()
            try:
                set_mirror(h, document.pid, True)
                inspect_bar('mirrored-tool')
                subprocess.run([program.parent / 'TitleCapabilityProbe.exe', str(h), str(document.pid),
                                root / 'mirrored.json', '--original-raster'], timeout=6, check=True)
                send(h, 0x202, 0, packed(point))
                check(visible(h) and is_tool(h), 'mirror ran a stale close')
            finally:
                set_mirror(h, document.pid, False)
        for target, stage, enter, leave, arg in (
                (h, 'tool-menu', 0x211, 0x212, 1), (h, 'tool-move', 0x231, 0x232, 0),
                (frame, 'document-menu', 0x211, 0x212, 1), (frame, 'document-move', 0x231, 0x232, 0)):
            point = press_red()
            send(target, enter, arg)
            send(target, leave, arg)
            send(h, 0x202, 0, packed(point))
            check(visible(h) and is_tool(h), stage + ' resumed old close')
            record('tool-interruption', reason=stage, preserved=True)
        change = bind('EnableWindow', w.BOOL, w.HWND, w.BOOL)
        for target in (frame, h):
            point = press_red()
            try:
                change(target, False)
                send(h, 0x202, 0, packed(point))
            finally:
                change(target, True)
            check(visible(h) and is_tool(h), 'disabled release closed pane')
        point = press_red()
        send(h, 0x202, 0, packed(point))
        time.sleep(.25)
        state = request('status').split()
        record('tool-close', hidden=not visible(h), state=state, menu=get_menu(h))
        check(not visible(h) and not get_menu(h) and state[1:3]==['65','False'], 'close or release failed')
        check(get('Owner')==owner and get('Adapter')==297, 'parent lost after floating close')
        view_lights(frame, tree('after-tool-close'))
        state=request('reopen').split()
        h=int(state[0])
        check(is_tool(h) and visible(h), 'reopened wrong window')
        pane_id=inspect_bar('reopened-tool')
        stop()
        state=request('status').split()
        record('returned-tool', state=state, menu=get_menu(h))
        check(state[1:5]==['65','True','1','5746'] and not get_menu(h), 'tool was not restored')
        subprocess.run([program.parent / 'TitleCapabilityProbe.exe', str(h), str(document.pid),
                        root / 'returned.json', '--original-raster'], timeout=6, check=True)
        subprocess.run([program.parent / 'TitleCapabilityProbe.exe', str(h), str(document.pid),
                        root / 'returned-tree.json', '--window-tree'], timeout=6, check=True)
        before = json.loads((root / 'original-raster.json').read_text(encoding='utf8'))['outer']
        after = json.loads((root / 'returned.json').read_text(encoding='utf8'))['outer']
        check(before[2]-before[0] == after[2]-after[0] and before[3]-before[1] == after[3]-after[1],
              'floating title changed window dimensions')
        check(content_layout(root / 'returned-tree.json', h)==mounted_body, 'body positions changed')
        record('tool-body', nativeDropdown=True, retainedActions=3)
        send(h,0x10)
    finally:
        proc.communicate('hide' + chr(10), timeout=6)
    check(proc.returncode == 0 and not visible(h), 'tool was not hidden')
    check(not get('Owner'), 'document still mounted after controller exit')


def check_picker_caption(dialog, zoom):
    menu = bind('GetMenu', w.HMENU, w.HWND)(dialog)
    count = bind('GetMenuItemCount', c.c_int, w.HMENU)(menu)
    item = bind('GetMenuItemID', w.UINT, w.HMENU, c.c_int)
    ids = [item(menu, i) for i in range(count)]
    style = bind('GetWindowLongW', w.LONG, w.HWND, c.c_int)
    expected = [0xefa0, 0xefa2, 0xefa3] if zoom else [0xefa0, 0xefa3, 0xefa4]
    check(ids == expected and style(dialog, -16) & 0xc00000 == 0x800000 and
          prop(dialog, 'Macdows.WindowStyler.Adapter.v1') == 301 and
          prop(dialog, 'Macdows.WindowStyler.Startup.Synchronous.v1') == owner, 'missing picker caption')
    rect = bind('GetMenuItemRect', w.BOOL, w.HWND, w.HMENU, w.UINT, c.POINTER(w.RECT))
    edge = w.POINT()
    check(bind('ClientToScreen', w.BOOL, w.HWND, c.c_void_p)(dialog, c.byref(edge)), 'missing client')
    hits = []
    for i in range(count):
        r = w.RECT()
        check(rect(dialog, menu, i, c.byref(r)) and r.right > r.left, 'picker item missing')
        if not i:
            check(abs(r.left - edge.x) <= 2, 'red not leading')
        hits.append(send(dialog, 0x84, 0, packed(w.POINT((r.left+r.right)//2, (r.top+r.bottom)//2))))
    check(hits == ([5, 5, 2] if zoom else [5, 2, 5]), 'caption or help hit changed')
    return menu, hits


def check_reference_picker(dialog, host):
    import importlib
    from PIL import Image
    sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'win32-menu'))
    capture = importlib.import_module('check-xui-view').capture_view
    get_rect = bind('GetWindowRect', w.BOOL, w.HWND, c.POINTER(w.RECT))
    find_next = bind('FindWindowExW', w.HWND, w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR)
    get_owner = bind('GetWindow', w.HWND, w.HWND, w.UINT)
    menu = check_picker_caption(dialog, True)[0]

    def inspect(stage, count):
        check(pid(dialog) == document.pid and visible(dialog) and get_owner(dialog, 4) == host,
              'range dialog replaced')
        active, hits = check_picker_caption(dialog, True)
        check(active == menu, 'unexpected menu replacement')
        editors = []
        e = None
        while e := find_next(dialog, e, 'EDTBX', None):
            if not visible(e):
                continue
            r = w.RECT()
            check(get_rect(e, c.byref(r)), 'missing editor')
            edge = w.POINT(r.right, r.top)
            check(to_client(dialog, c.byref(edge)), 'editor outside popup')
            editors.append((edge.y, edge.x, r.bottom-r.top))
        capture(dialog, root / (stage + '.png'))
        record('reference', stage=stage, window=dialog, menu=active, hits=hits, editors=len(editors))
        check(len(editors) == count, 'reference editor count')
        return sorted(editors)

    def toggle(stage, editors):
        # Only the original in-body arrow is sampled for test input.
        # No measurements from this driver reach the caption layout.
        top, right, height = editors[-1]
        with Image.open(root / (stage + '.png')) as im:
            ink = [(x, y) for y in range(max(0, top), min(im.height, top+height))
                   for x in range(right, im.width) if min(im.getpixel((x, y))) < 120]
        check(ink and pid(dialog) == document.pid and get_owner(dialog, 4) == host, 'no reference arrow')
        point = packed(w.POINT(sum(x for x, y in ink)//len(ink), sum(y for x, y in ink)//len(ink)))
        check(post(dialog, 0x201, 1, point) and post(dialog, 0x202, 0, point), 'reference click')
        time.sleep(.3)

    before = inspect('expanded', 3)
    toggle('expanded', before)
    send(dialog, 0x31a)
    small = inspect('compact', 1)
    toggle('compact', small)
    after = inspect('returned-reference', 3)
    # SDM can give the multiline comment a few more pixels after expansion.
    # Preserve usable fields and report the reflow without forcing a size.
    check(all(right > 0 and height > 0 for _, right, height in after) and
          all(row[0]+row[2] <= next_row[0] for row, next_row in zip(after, after[1:])),
          'reference fields overlap')
    record('reference-return', heightChanges=[new[2]-old[2] for old, new in zip(before, after)],
           sameMenu=True, editorsVisible=True)


def check_range_picker():
    find_next = bind('FindWindowExW', w.HWND, w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR)
    get_owner = bind('GetWindow', w.HWND, w.HWND, w.UINT)
    enabled = bind('IsWindowEnabled', w.BOOL, w.HWND)
    def picker():
        h = None
        while h := find_next(None, h, None, 'WindowChanger Range'):
            if pid(h) == document.pid and visible(h) and pid(get_owner(h, 4)) == document.pid:
                return h
        return None

    proc = subprocess.Popen(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                             '-File', Path(__file__).with_name('new-view.ps1'), str(frame), str(document.pid),
                             '-RangePicker'], stdout=subprocess.PIPE, text=True)
    dialog = None
    try:
        deadline = time.monotonic() + 9
        while time.monotonic() < deadline and proc.poll() is None and not (dialog := picker()):
            time.sleep(.08)
        check(dialog and enabled(frame) and enabled(dialog), 'missing reference input')
        edit = find_next(dialog, None, 'EDTBX', None)
        check(edit and visible(edit) and enabled(edit), 'range editor unavailable')
        menu, hits = check_picker_caption(dialog, False)
        send(dialog, 0x31a)
        check(check_picker_caption(dialog, False)[0] == menu and visible(edit), 'lost caption on refresh')
        record('range-picker', window=dialog, hits=hits, workbookEnabled=True, synchronous=True)
        check(post(dialog, 0x112, 0xf100, 0) and post(dialog, 0x100, 0x24, 0) and
              post(dialog, 0x100, 0x0d, 0), 'could not invoke range close')
        check(proc.wait(timeout=5) == 0 and proc.stdout.read().strip() == 'cancelled' and
              not visible(dialog) and enabled(frame), 'range close did not cancel')
        record('range-cancel', workbookUnchanged=True, frameEnabled=True)
        view_lights(frame, tree('after-picker'))
    finally:
        if dialog and dialog == picker():
            post(dialog, 0x10, 0, 0)
        proc.wait(timeout=5)


def check_replace_dialog(live, workbook=False):
    enabled = bind('IsWindowEnabled', w.BOOL, w.HWND)
    get_owner = bind('GetWindow', w.HWND, w.HWND, w.UINT)
    next_window = bind('FindWindowExW', w.HWND, w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR)
    class_name = bind('GetClassNameW', c.c_int, w.HWND, w.LPWSTR, c.c_int)
    style = bind('GetWindowLongW', w.LONG, w.HWND, c.c_int)
    def windows():
        h = None
        result = set()
        while (h := next_window(None, h, None, None)):
            if pid(h) == document.pid and visible(h) and h != frame:
                result.add(h)
        return result

    initial = windows()
    def open_replace():
        subprocess.run(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                        '-File', Path(__file__).with_name('new-view.ps1'), str(frame), str(document.pid),
                        '-WorkbookReplace' if workbook else '-ReplaceDialog'], timeout=10, check=True)
        deadline = time.monotonic() + 2
        while not windows() - initial and time.monotonic() < deadline:
            time.sleep(.05)
        dialog, = windows() - initial
        return dialog

    dialog = open_replace()
    name = c.create_unicode_buffer(256)
    class_name(dialog, name, len(name))
    host = get_owner(dialog, 4)
    record('modeless-role', role=name.value, direct=host == frame, adapter=prop(dialog, 'Macdows.WindowStyler.Adapter.v1'),
           style=hex(style(dialog, -16) & 0xffffffff), extended=hex(style(dialog, -20) & 0xffffffff))
    check(name.value.startswith('bosa_sdm_') and host and pid(host) == document.pid,
          'unexpected modeless dialog or owner')
    host_name = c.create_unicode_buffer(256)
    class_name(host, host_name, len(host_name))
    record('modeless-owner', role=host_name.value, visible=bool(visible(host)), direct=host == frame)
    try:
        menu = bind('GetMenu', w.HMENU, w.HWND)(dialog)
        count = bind('GetMenuItemCount', c.c_int, w.HMENU)(menu)
        item = bind('GetMenuItemID', w.UINT, w.HMENU, c.c_int)
        ids = [item(menu, i) for i in range(count)]
        record('modeless', role=name.value, window=dialog, style=hex(style(dialog, -16) & 0xffffffff),
               extended=hex(style(dialog, -20) & 0xffffffff), menu=ids, ownerEnabled=bool(enabled(frame)),
               adapter=prop(dialog, 'Macdows.WindowStyler.Adapter.v1'),
               sync=prop(dialog, 'Macdows.WindowStyler.Startup.Synchronous.v1'))
        check(enabled(frame) and get('Owner') == owner and enabled(dialog), 'expected modeless child')
        check(prop(dialog, 'Macdows.WindowStyler.Adapter.v1') == 301 and
              prop(dialog, 'Macdows.WindowStyler.Startup.Synchronous.v1') == owner and
              ids == ([0xefa0, 0xefa2, 0xefa3] if workbook else [0xefa0, 0xefa3, 0xefa4]) and style(dialog, -16) & 0xc00000 == 0x800000,
              'missing modeless child caption or help')
        _, hits = check_picker_caption(dialog, workbook)
        record('modeless-caption', hits=hits)
        view_lights(frame, live)

        def body(phase):
            output = root / (phase + '.json')
            subprocess.run([program.parent / 'TitleCapabilityProbe.exe', str(dialog), str(document.pid),
                            output, '--layout-buttons'], timeout=6, check=True)
            nodes = json.loads(output.read_text(encoding='utf-8-sig'))['elements']
            title = {n['id'] for n in nodes if n['controlType'] in (50010, 50037)}
            for node in nodes:
                if node['parent'] in title:
                    title.add(node['id'])
            return [(n['controlType'], n['class'], n.get('enabled')) for n in nodes
                    if n['id'] not in title and n['controlType'] in (50000, 50004, 50018, 50019)]

        def editors(all_fields=False):
            items = []
            edit = None
            while edit := next_window(dialog, edit, 'EDTBX' if workbook else 'RichEdit20W', None):
                if all_fields or visible(edit):
                    items.append(edit)
            return items

        def select_red(tab=None):
            send(dialog, 0x211)
            send(dialog, 0x116, menu)
            send(dialog, 0x11f, 0x8000efa0, menu)
            try:
                if tab is not None:
                    subprocess.run(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                                    '-File', Path(__file__).with_name('open-tabs.ps1'), str(dialog), str(document.pid),
                                    '-Page', str(tab), *(['-WorkbookReplace'] if workbook else [])], timeout=8, check=True)
                    time.sleep(.16)
                    record('editor-change', tab=tab, fields=editors(True), visible=editors())
                    check(len(editors()) == tab + 1 and check_picker_caption(dialog, workbook)[0] == menu,
                          'modeless tab or title lost')
                    send(dialog, 0x11f, 0x8000efa0, menu)
            finally:
                send(dialog, 0x11f, 0xffff0000)
                check(post(dialog, 0x212, 0, 0), 'menu exit failed')
            check(post(dialog, 0x111, 0xefa0, 0), 'could not deliver close')
            time.sleep(.25)
            record('modeless-page', tab=tab, visible=bool(visible(dialog)), editors=editors() if visible(dialog) else [],
                   documentEnabled=bool(enabled(frame)))
            check(enabled(frame) and bool(visible(dialog)) == (tab is not None),
                  'old close survived page switch' if tab is not None else 'fresh close failed')

        record('editor-count', visible=len(editors()), total=len(editors(True)))
        check(len(editors()) == 2, 'missing replace editors')
        select_red()
        dialog = open_replace()
        check(get_owner(dialog, 4) == host and len(editors()) == 2, 'modeless dialog did not reopen')
        menu = check_picker_caption(dialog, workbook)[0]
        record('editor-change', tab='initial', fields=editors(True), visible=editors())
        select_red(0)
        select_red(1)
        mounted = body('mounted-child')
        stop()
        check(dialog in windows() and get_owner(dialog, 4) == host and not get('Owner') and
              not prop(dialog, 'Macdows.WindowStyler.Owner.v1') and not prop(dialog, 'Macdows.WindowStyler.Adapter.v1') and
              not bind('GetMenu', w.HMENU, w.HWND)(dialog) and style(dialog, -16) & 0xc00000 == 0xc00000,
              'modeless dialog did not return its native frame')
        released = body('released-child')
        record('modeless-return', sameBody=mounted == released, controls=len(released),
               originalCaption=True, documentEnabled=bool(enabled(frame)))
        check(mounted == released and any(k == 50004 for k, _, _ in released) and
              any(k == 50000 for k, _, _ in released), 'dialog body changed on detach')
    finally:
        if dialog in windows() and get_owner(dialog, 4) == host:
            send(dialog, 0x10)
    check(not visible(dialog) and enabled(frame), 'modeless dialog remained open')


def check_owned_dialog(live, options=False, switch_tabs=False, nested=False, cells=False, names=False, settings=False, insert_object=False, picker=False, hyperlink=False):
    symbol = scenario == 'symbol-dialog'
    zoomable = names or symbol
    enabled = bind('IsWindowEnabled', w.BOOL, w.HWND)
    get_owner = bind('GetWindow', w.HWND, w.HWND, w.UINT)
    next_window = bind('FindWindowExW', w.HWND, w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR)
    class_name = bind('GetClassNameW', c.c_int, w.HWND, w.LPWSTR, c.c_int)
    style = bind('GetWindowLongW', w.LONG, w.HWND, c.c_int)
    title = view_lights(frame, live)
    before = maximized(frame)
    view_press(frame, title, 2, True)
    def open_modal():
        command = ('-GoToSpecial' if scenario == 'workbook-goto' else '-ShowSettings' if settings else '-FilePicker' if picker else
                   '-HyperlinkDialog' if hyperlink else '-ObjectDialog' if insert_object else '-NameManager' if names else
                   ('-FormatPages' if scenario in ('workbook-pages', 'workbook-fill') else '-FormatCells') if cells else '-ContentsDialog' if nested else
                   '-OptionsDialog' if options else '-ParagraphDialog' if switch_tabs else '-SymbolDialog' if symbol else '-FontDialog')
        proc = subprocess.Popen(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                                 '-File', Path(__file__).with_name('new-view.ps1'), str(frame), str(document.pid),
                                 command], stdin=subprocess.PIPE if names or settings else None,
                                stdout=subprocess.PIPE, text=True)
        deadline = time.monotonic() + 8
        while proc.poll() is None and time.monotonic() < deadline:
            h = None
            while (h := next_window(None, h, None, None)):
                if pid(h) != document.pid or not visible(h) or not enabled(h) or enabled(frame):
                    continue
                parent = get_owner(h, 4)
                if (names or settings) and parent and pid(parent) == document.pid:
                    buf = c.create_unicode_buffer(256)
                    class_name(h, buf, len(buf))
                    if names and not buf.value.startswith('bosa_sdm_'):
                        continue
                    if settings and (buf.value != 'NUIDialog' or parent != frame):
                        continue
                    class_name(parent, buf, len(buf))
                    record('dialog-owner', role=buf.value, direct=parent == frame,
                           frameOwner=get_owner(parent, 4) == frame)
                    return proc, h
                if not (names or settings) and parent == frame and style(h, -16) & 0x80000:
                    return proc, h
            time.sleep(.05)
        if names or settings:
            proc.stdin.close()
        raise RuntimeError('no owned modal window')

    proc, dialog = open_modal()
    try:
        if options or hyperlink or symbol:
            # Compare Display() against the window's own close command. The
            # numeric result depends on the host dialog.
            check(post(dialog, 0x112, 0xf060, 0), 'cannot request original close')
            baseline = proc.communicate(timeout=6)[0].strip()
            check(proc.returncode == 0 and baseline and not visible(dialog) and enabled(frame),
                  'native close did not return to document')
            record('native-close', result=baseline)
            proc, dialog = open_modal()
            send(dialog, 0x31a)
        check(get('Owner') == owner, 'document owner changed')
        name = c.create_unicode_buffer(256)
        class_name(dialog, name, len(name))
        out = root / 'dialog-commands.json'
        subprocess.run([program.parent / 'TitleCapabilityProbe.exe', str(dialog), str(document.pid),
                        out, '--caption-commands'], timeout=7, check=True)
        if picker:
            # Only inspect control identities, never paths or file names.
            def controls():
                return [next_window(dialog, None, kind, None) for kind in
                        ('DUIViewWndClassName', 'ComboBoxEx32', 'ComboBox', 'ToolbarWindow32', 'Button')]
            original = controls()
            check(name.value == '#32770' and all(original) and not enabled(frame), 'unexpected picker body')
            check(json.loads(out.read_text(encoding='utf8'))['buttonCenters'] == [], 'native picker buttons remain')
            send(dialog, 0x31a)
            check(controls() == original and all(pid(h) == document.pid for h in original), 'picker controls lost')
            details = dict(controlsPreserved=True)
        elif hyperlink:
            # Do not record links, history, browsing locations or file names.
            details = dict(hyperlink=True)
        else:
            data = read_tree(dialog, 3000)
            (root / 'dialog-tree.json').write_text(json.dumps(data, indent=2), encoding='utf8')
            details = dict(nodes=len(data['nodes']), roots=len(data['roots']),
                           captions=sum(n['class'] == 'OfficeCaption' for n in data['nodes']))
        menu = bind('GetMenu', w.HMENU, w.HWND)(dialog)
        count = bind('GetMenuItemCount', c.c_int, w.HMENU)(menu)
        item = bind('GetMenuItemID', w.UINT, w.HMENU, c.c_int)
        ids = [item(menu, i) for i in range(count)]
        record('modal', role=name.value, window=dialog, style=hex(style(dialog, -16) & 0xffffffff),
               extended=hex(style(dialog, -20) & 0xffffffff), menu=ids,
               ownerDisabled=not enabled(frame), adapter=prop(dialog, 'Macdows.WindowStyler.Adapter.v1'),
               **details)
        if cells or settings or insert_object or hyperlink or symbol:
            check(prop(dialog, 'Macdows.WindowStyler.Startup.Synchronous.v1') == owner,
                  'document dialog missed synchronous handoff')
            send(dialog, 0x31a)
        if options:
            check(name.value == 'NUIDialog' and prop(dialog, 'Macdows.WindowStyler.Startup.Synchronous.v1') == owner,
                  'Options dialog missed synchronous handoff')
        full_help = name.value == 'NUIDialog' and not picker and not zoomable
        expected = [0xefa0, 0xefa2, 0xefa3] if zoomable else [0xefa0, 0xefa3] if picker else [0xefa0, 0xefa3, 0xefa4]
        if full_help:
            expected = list(range(0xefa0, 0xefa5))
            state = bind('GetMenuState', w.UINT, w.HMENU, w.UINT, w.UINT)
            check(all(state(menu, cmd, 0) & 3 for cmd in expected[1:3]) and not state(menu, expected[-1], 0) & 3,
                  'NetUI zoom placeholders or help changed permission')
        check(prop(dialog, 'Macdows.WindowStyler.Adapter.v1') == 301 and ids == expected,
              'unexpected dialog title commands')
        check(style(dialog, -16) & 0xc00000 == 0x800000 and bool(style(dialog, -20) & 0x400) == (not picker),
              'native caption handoff changed help')
        if picker:
            check(prop(dialog, 'Macdows.WindowStyler.Startup.Synchronous.v1') == owner, 'late picker handoff')
        item_rect = bind('GetMenuItemRect', w.BOOL, w.HWND, w.HMENU, w.UINT, c.POINTER(w.RECT))
        rects = [w.RECT() for _ in ids]
        check(all(item_rect(dialog, menu, i, c.byref(r)) for i, r in enumerate(rects)), 'missing menu bounds')
        red = rects[0]
        edge = w.POINT()
        check(bind('ClientToScreen', w.BOOL, w.HWND, c.c_void_p)(dialog, c.byref(edge)) and
              abs(red.left - edge.x) <= 2 and all(a.right <= b.left and a.top == b.top
                  for a, b in zip(rects, rects[1:])), 'dialog menu did not occupy one leading row')
        hits = [send(dialog, 0x84, 0, packed(w.POINT((r.left+r.right)//2, (r.top+r.bottom)//2))) for r in rects]
        record('picker-row' if picker else 'options-row' if options or settings else 'sdm-row', hits=hits, leading=red.left-edge.x,
               timing=prop(dialog, 'Macdows.WindowStyler.AttachTiming.v1'),
               sync=prop(dialog, 'Macdows.WindowStyler.Startup.Synchronous.v1'))
        check(hits == ([5, 5, 2] if zoomable else [5, 2] if picker else [5, 5, 5, 2, 5] if full_help else [5, 2, 5]), 'dialog command or drag did not hit')
        if zoomable:
            for zoom in (True, False):
                check(post(dialog, 0x112, 0xf100, 0) and post(dialog, 0x100, 0x24, 0) and
                      post(dialog, 0x100, 0x27, 0) and post(dialog, 0x100, 0x0d, 0), 'green menu failed')
                deadline = time.monotonic() + 2
                while bool(maximized(dialog)) != zoom and time.monotonic() < deadline:
                    time.sleep(.05)
                check(bool(maximized(dialog)) == zoom and not enabled(frame), 'SDM zoom failed')
                record('sdm-zoom', maximized=zoom)
        if scenario == 'workbook-fill':
            tab_driver = ['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                          '-File', Path(__file__).with_name('open-tabs.ps1'), str(dialog), str(document.pid)]
            subprocess.run(tab_driver + ['-Page', '4', '-FormatPages'], timeout=8, check=True)
            for action in ('Effects', 'Colors'):
                check(check_picker_caption(dialog, False)[0] == menu and enabled(dialog), 'format title lost')
                helper = subprocess.Popen(tab_driver + ['-Fill', action])
                child = None
                try:
                    deadline = time.monotonic() + 5
                    while not child and time.monotonic() < deadline:
                        h = None
                        while h := next_window(None, h, None, None):
                            if pid(h) == document.pid and visible(h) and enabled(h) and get_owner(h, 4) == dialog:
                                child = h
                                break
                        if not child:
                            time.sleep(.05)
                    check(child and not enabled(frame) and not enabled(dialog), 'missing nested fill dialog')
                    kind = c.create_unicode_buffer(128)
                    class_name(child, kind, len(kind))
                    child_menu = bind('GetMenu', w.HMENU, w.HWND)(child)
                    record('fill-open', action=action, role=kind.value, style=hex(style(child, -16) & 0xffffffff),
                           ex=hex(style(child, -20) & 0xffffffff), adapter=prop(child, 'Macdows.WindowStyler.Adapter.v1'),
                           ids=[item(child_menu, i) for i in range(bind('GetMenuItemCount', c.c_int, w.HMENU)(child_menu))])
                    send(child, 0x31a)
                    zoomable = action == 'Colors'
                    checked, child_hits = check_picker_caption(child, zoomable)
                    if zoomable:
                        for page in (1, 0):
                            send(child, 0x211)
                            send(child, 0x116, child_menu)
                            send(child, 0x11f, 0x8000efa2, child_menu)
                            try:
                                subprocess.run(tab_driver[:-2] + [str(child), str(document.pid), '-ColorPages',
                                                                 '-Page', str(page)], timeout=7, check=True)
                                send(child, 0x11f, 0x8000efa2, child_menu)
                            finally:
                                send(child, 0x11f, 0xffff0000)
                                check(post(child, 0x212, 0, 0), 'exit color menu')
                            check(post(child, 0x111, 0xefa2, 0), 'release stale green')
                            time.sleep(.3)
                            record('color-page', page=page, maximized=bool(maximized(child)))
                            check(not maximized(child) and visible(child), 'old green crossed color pages')
                        for zoom in (True, False):
                            check(post(child, 0x112, 0xf100, 0) and post(child, 0x100, 0x24, 0) and
                                  post(child, 0x100, 0x27, 0) and post(child, 0x100, 0x0d, 0), 'color green failed')
                            deadline = time.monotonic() + 2
                            while bool(maximized(child)) != zoom and time.monotonic() < deadline:
                                time.sleep(.05)
                            check(bool(maximized(child)) == zoom and not enabled(dialog) and not enabled(frame) and
                                  check_picker_caption(child, True)[0] == child_menu, 'color zoom lost title or owner')
                            record('fill-zoom', maximized=zoom, sameMenu=True)
                    check(checked == child_menu, 'fill title replaced on theme')
                    check(post(child, 0x112, 0xf100, 0) and post(child, 0x100, 0x24, 0) and
                          post(child, 0x100, 0x0d, 0), 'could not invoke nested red')
                    deadline = time.monotonic() + 3
                    while (visible(child) or not enabled(dialog)) and time.monotonic() < deadline:
                        time.sleep(.05)
                    check(not visible(child) and enabled(dialog) and not enabled(frame) and
                          check_picker_caption(dialog, False)[0] == menu, 'nested red did not return to format')
                    record('fill-return', action=action, hits=child_hits, sameMenu=True, documentDisabled=True)
                finally:
                    if child and pid(child) == document.pid and get_owner(child, 4) == dialog and visible(child):
                        post(child, 0x10, 0, 0)
                    check(helper.wait(timeout=5) == 0, 'fill action failed')
        if scenario == 'workbook-pages':
            def controls(stage):
                child = None
                fields = []
                while child := next_window(dialog, child, None, None):
                    field = c.create_unicode_buffer(128)
                    class_name(child, field, len(field))
                    fields.append((field.value, child, bool(visible(child))))
                record('sdm-controls', stage=stage, total=len(fields), shown=[(t, h) for t, h, on in fields if on])

            controls('initial')
            for page in (1, 2, 3, 5, 4, 0):
                send(dialog, 0x211)
                send(dialog, 0x116, menu)
                send(dialog, 0x11f, 0x8000efa0, menu)
                try:
                    subprocess.run(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                                    '-File', Path(__file__).with_name('open-tabs.ps1'), str(dialog), str(document.pid),
                                    '-Page', str(page), '-FormatPages'], timeout=8, check=True)
                    controls(page)
                    check(check_picker_caption(dialog, False)[0] == menu and not enabled(frame), 'modal title changed')
                    send(dialog, 0x11f, 0x8000efa0, menu)
                finally:
                    send(dialog, 0x11f, 0xffff0000)
                    check(post(dialog, 0x212, 0, 0), 'exit SDM loop')
                check(post(dialog, 0x111, 0xefa0, 0), 'release old close')
                time.sleep(.3)
                record('sdm-page', page=page, visible=bool(visible(dialog)), documentEnabled=bool(enabled(frame)))
                check(visible(dialog) and not enabled(frame), 'old close survived modal page change')
        if switch_tabs or nested or names:
            check(name.value.startswith('bosa_sdm_') and
                  prop(dialog, 'Macdows.WindowStyler.Startup.Synchronous.v1') == owner,
                  'first SDM was not ready at show')
            modal_host = get_owner(dialog, 4)
            prior_dialog, prior_menu, prior_class = dialog, menu, name.value
            def returned_manager():
                # This SDM may be rebuilt under a secondary frame. Never assume
                # the first window of that class belongs to this dialog chain.
                h = None
                while (h := next_window(None, h, prior_class, None)):
                    if (h != switched and pid(h) == document.pid and visible(h) and
                            enabled(h) and get_owner(h, 4) == modal_host):
                        return h
                return None

            action = ['-Special'] if scenario == 'workbook-goto' else ['-NewName'] if names else ['-ScreenTip'] if hyperlink else ['-ContentsOptions'] if nested else []
            helper = subprocess.Popen(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy',
                                       'Bypass', '-File', Path(__file__).with_name('open-tabs.ps1'),
                                       str(dialog), str(document.pid)] + action)
            try:
                deadline = time.monotonic() + 6
                switched = None
                while time.monotonic() < deadline and not switched:
                    check(helper.poll() in (None, 0), 'could not invoke modal action')
                    h = None
                    while (h := next_window(None, h, None, None)):
                        if h == prior_dialog or pid(h) != document.pid or not visible(h) or not enabled(h):
                            continue
                        class_name(h, name, len(name))
                        if name.value.startswith('bosa_sdm_') and get_owner(h, 4) in (modal_host, prior_dialog, frame):
                            switched = h
                            break
                    if not switched:
                        time.sleep(.05)
                record('name-owner' if names else 'nested-owner' if nested else 'tabs-owner', previous=prior_dialog, previousVisible=bool(visible(prior_dialog)),
                       current=switched, owner=get_owner(switched, 4) if switched else None,
                       documentEnabled=bool(enabled(frame)))
                check(switched and not enabled(frame), 'missing replacement SDM')
                dialog = switched
                if names:
                    check(get_owner(dialog, 4) == modal_host and not visible(prior_dialog), 'expected hidden manager')
                elif nested:
                    check(get_owner(dialog, 4) == prior_dialog and visible(prior_dialog) and
                          not enabled(prior_dialog), 'expected nested modal ownership')
                else:
                    check(get_owner(dialog, 4) == frame and not visible(prior_dialog), 'not a sibling transition')
                get_menu = bind('GetMenu', w.HMENU, w.HWND)
                active_menu = get_menu(dialog)
                commands = [item(active_menu, i) for i in range(bind('GetMenuItemCount', c.c_int, w.HMENU)(active_menu))]
                sync = prop(dialog, 'Macdows.WindowStyler.Startup.Synchronous.v1')
                record('child-commands', ids=commands, role=name.value, style=hex(style(dialog,-16) & 0xffffffff),
                       extended=hex(style(dialog,-20) & 0xffffffff), sync=sync==owner)
                check(commands == ids and sync == owner and prop(dialog, 'Macdows.WindowStyler.Adapter.v1') == 301,
                      'replacement SDM title not handed off')
                send(dialog, 0x31a)
                check(get_menu(dialog) == active_menu and style(dialog, -16) & 0xc00000 == 0x800000,
                      'replacement title lost on refresh')
                edge, lamp = w.POINT(), w.RECT()
                check(item_rect(dialog, active_menu, 0, c.byref(lamp)) and
                      bind('ClientToScreen', w.BOOL, w.HWND, c.c_void_p)(dialog, c.byref(edge)) and
                      abs(lamp.left - edge.x) <= 2, 'replacement red is not leading')
                record('name-title' if names else 'nested-title' if nested else 'tabs-title', commands=commands, leading=lamp.left-edge.x, synchronous=sync==owner)
                if names:
                    check_reference_picker(dialog, modal_host)
                if nested or names:
                    check(post(dialog, 0x112, 0xf100, 0) and post(dialog, 0x100, 0x24, 0) and
                          post(dialog, 0x100, 0x0d, 0), 'could not invoke nested red')
                    check(helper.wait(timeout=5) == 0, 'nested action failed')
                    deadline = time.monotonic() + 2
                    if names:
                        current = None
                        while time.monotonic() < deadline and not (current := returned_manager()):
                            time.sleep(.05)
                        check(current, 'missing manager after cancellation')
                        prior_dialog = current
                        menu = get_menu(current)
                        restored = [item(menu, i) for i in range(bind('GetMenuItemCount', c.c_int, w.HMENU)(menu))]
                        synchronous = prop(current, 'Macdows.WindowStyler.Startup.Synchronous.v1') == owner
                        check(item_rect(current, menu, 0, c.byref(lamp)), 'missing returned red')
                        edge = w.POINT()
                        check(bind('ClientToScreen', w.BOOL, w.HWND, c.c_void_p)(current, c.byref(edge)), 'dialog edge')
                        record('manager-return', window=current, synchronous=synchronous, commands=restored,
                               leading=lamp.left-edge.x)
                        check(restored == ids and synchronous and abs(lamp.left-edge.x) <= 2 and
                              style(current, -16) & 0xc00000 == 0x800000, 'manager commands not restored')
                    while time.monotonic() < deadline and (visible(dialog) or not enabled(prior_dialog)):
                        time.sleep(.05)
                    check(not visible(dialog) and enabled(prior_dialog) and visible(prior_dialog) and
                          not enabled(frame) and get_menu(prior_dialog) == menu and
                          prop(prior_dialog, 'Macdows.WindowStyler.Adapter.v1') == 301,
                          'nested red did not return control to the parent dialog')
                    dialog = prior_dialog
                    record('name-return' if names else 'nested-return', originalMenu=menu == prior_menu, parentEnabled=True, documentEnabled=False)
            except Exception:
                if switched and pid(switched) == document.pid:
                    post(switched, 0x10, 0, 0)
                dialog = prior_dialog
                helper.wait(timeout=5)
                if names:
                    deadline = time.monotonic() + 2
                    while time.monotonic() < deadline:
                        current = returned_manager()
                        if current:
                            dialog = current
                            break
                        time.sleep(.05)
                raise
        # Only the original menu's red command may cancel this disposable dialog.
        check(post(dialog, 0x112, 0xf100, 0) and post(dialog, 0x100, 0x24, 0) and
              post(dialog, 0x100, 0x0d, 0), 'could not invoke dialog close')
        if names or settings:
            deadline = time.monotonic() + 4
            while (visible(dialog) or not enabled(frame)) and time.monotonic() < deadline:
                time.sleep(.05)
            check(not visible(dialog) and enabled(frame), 'Office dialog still open')
            proc.stdin.write('closed\n')
            proc.stdin.close()
        check(proc.wait(timeout=4) == 0 and not visible(dialog), 'red did not cancel')
        if switch_tabs:
            check(helper.wait(timeout=5) == 0, 'Tabs helper failed')
            if scenario == 'workbook-goto':
                check(proc.stdout.read().strip() == 'cancelled', 'selection changed')
                record('special-close', unchanged=True)
            else:
                record('tabs-close', cancelled=True)
        elif settings:
            check(proc.stdout.read().strip() == 'returned', 'presentation did not recover')
            record('settings-close', returned=True)
        elif names:
            check(proc.stdout.read().strip() == 'unchanged', 'names changed')
            record('names-close', unchanged=True)
        elif cells:
            check(proc.stdout.read().strip() == 'cancelled', 'workbook format not cancelled')
            record('format-close', cancelled=True, unchanged=True)
        elif options or hyperlink or symbol:
            result = proc.stdout.read().strip()
            record('symbol-close' if symbol else 'hyperlink-close' if hyperlink else 'options-close', result=result, sameAsNative=result == baseline)
            check(result == baseline, 'red changed native close result')
        else:
            record('picker-close' if picker else 'sdm-close', cancelled=True)
    finally:
        if dialog and pid(dialog) == document.pid and (names or settings or get_owner(dialog, 4) == frame):
            post(dialog, 0x10, 0, 0)
        if (names or settings) and not proc.stdin.closed:
            proc.stdin.close()
        check(proc.wait(timeout=6) == 0, 'dialog helper failed')
    check(enabled(frame) and visible(frame) and get('Owner') == owner, 'owner not restored')
    view_press(frame, title, 2, False)
    check(maximized(frame) == before, 'stale press crossed modal boundary')
    view_click(frame, view_lights(frame, tree('returned')), 2)
    check(maximized(frame) != before, 'fresh press did not zoom')
    view_click(frame, view_lights(frame, tree('zoomed')), 2)
    check(maximized(frame) == before, 'could not restore after dialog')
    record('modal-return', staleCancelled=True, freshZoom=True, ownerEnabled=True)


def check_slide_reading(live):
    next_window = bind('FindWindowExW', w.HWND, w.HWND, w.HWND, w.LPCWSTR, w.LPCWSTR)
    def windows():
        h = None
        while (h := next_window(None, h, None, None)):
            if pid(h) == document.pid and visible(h):
                yield h
    before = set(windows())
    original = view_lights(frame, live)
    retired_key = 'WindowChanger.Caption.Retired.v1'
    editing_style = flags(frame, -16) & 0xc00000
    check(editing_style == 0x800000 and prop(frame, retired_key), 'editing caption was not retired')
    def enter():
        subprocess.run(['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
                        '-File', Path(__file__).with_name('new-view.ps1'), str(frame), str(document.pid),
                        '-SlidesReading'], timeout=10, check=True)
        time.sleep(1)
    enter()
    new = set(windows()) - before
    for h in new | {frame}:
        name = c.create_unicode_buffer(128)
        name_of(h, name, len(name))
        record('reading-window', hwnd=h, kind=name.value, style=hex(flags(h, -16) & 0xffffffff),
               extended=hex(flags(h, -20) & 0xffffffff), visible=bool(visible(h)),
               adapter=prop(h, 'Macdows.WindowStyler.Adapter.v1'),
               timing=prop(h, 'Macdows.WindowStyler.AttachTiming.v1'))
    check(not new, 'unexpected additional window')
    reading = tree('slide-reading')
    focus = focused_window(frame, document.pid)
    name = c.create_unicode_buffer(128)
    name_of(focus, name, len(name))
    record('reading-layout', focus=name.value, nodes=len(reading), originalPane=bool(visible(original[0])),
           captions=[n['rootHwnd'] for n in reading.values() if n['class'] == 'OfficeCaption'
                     and visible(int(n['rootHwnd'], 16))])
    class TitleInfo(c.Structure):
        _fields_ = [('size', w.UINT), ('title', w.RECT), ('state', w.UINT * 6), ('buttons', w.RECT * 6)]
    info = TitleInfo(c.sizeof(TitleInfo))
    send(frame, 0x33f, 0, c.addressof(info))
    wr, client = w.RECT(), w.POINT()
    check(bind('GetWindowRect', w.BOOL, w.HWND, c.c_void_p)(frame, c.byref(wr)) and
          bind('ClientToScreen', w.BOOL, w.HWND, c.c_void_p)(frame, c.byref(client)), 'frame geometry')
    record('reading-native', states=list(info.state), topInset=client.y - wr.top,
           sideInset=client.x - wr.left, titleHeight=info.title.bottom-info.title.top,
           menu=bind('GetMenu', w.HMENU, w.HWND)(frame))
    menu_of = bind('GetMenu', w.HMENU, w.HWND)
    item = bind('GetMenuItemID', w.UINT, w.HMENU, c.c_int)
    rect = bind('GetMenuItemRect', w.BOOL, w.HWND, w.HMENU, w.UINT, c.c_void_p)
    def native(stage):
        bar = menu_of(frame)
        check(bar and not visible(original[0]) and get('Owner') == owner and get('Adapter') == 297,
              'missing system row in reading mode')
        keys = [item(bar, i) for i in range(4)]
        cell, start = w.RECT(), w.POINT()
        check(rect(frame, bar, 0, c.byref(cell)) and
              bind('ClientToScreen', w.BOOL, w.HWND, c.c_void_p)(frame, c.byref(start)), 'missing native red')
        send(frame, 0x33f, 0, c.addressof(info))
        record(stage, ids=keys, left=cell.left-start.x, states=list(info.state), zoom=bool(maximized(frame)))
        check(keys == list(range(0xefa0, 0xefa4)) and cell.left == start.x and
              all(info.state[i] & 0x8001 == 0x8001 for i in (2, 3, 5)), 'native handoff')
        return bar
    previous = maximized(frame)
    for phase in ('theme', 'zoom', 'restore'):
        bar = native('before-' + phase)
        send(frame, 0x211)
        send(frame, 0x11f, 0x8000efa2, bar)
        if phase == 'theme':
            send(frame, 0x31a)
        send(frame, 0x11f, 0xffff0000)
        check(post(frame, 0x212, 0, 0) and post(frame, 0x111, 0xefa2, 0), 'green command')
        time.sleep(.4)
        check(maximized(frame) == (not previous if phase == 'zoom' else previous), 'unexpected zoom ' + phase)
    native('after-restore')
    def leave():
        focus = focused_window(frame, document.pid)
        check(post(focus, 0x100, 27, 0x10001) and post(focus, 0x101, 27, 0xc0010001), 'Escape')
        # The document owns the visible caption again. A full WS_CAPTION
        # belongs only to the detached frame, never to the mounted editor.
        start = time.monotonic()
        while time.monotonic() - start < 3:
            if (visible(frame) and get('Owner') == owner and not menu_of(frame) and visible(original[0])
                    and flags(frame, -16) & 0xc00000 == editing_style and prop(frame, retired_key)):
                record('exit-reading', elapsed=round(time.monotonic() - start, 3),
                       caption=hex(editing_style), retired=True)
                return
            time.sleep(.04)
        check(False, 'reading window did not return to the original editing caption')
    leave()
    check(view_lights(frame, tree('after-reading'))[0] == original[0], 'document title replaced')
    check(not prop(frame, 'Macdows.WindowStyler.Inline.v4') and not get('OriginalTitle'), 'stale system session')
    record('editing', samePane=True, nativeRowRemoved=True)
    enter()
    native('reading-again')
    stop()
    send(frame, 0x33f, 0, c.addressof(info))
    record('reading-detached', states=list(info.state), menu=menu_of(frame), owner=get('Owner'))
    check(not menu_of(frame) and not get('Owner') and not get('Adapter') and
          not prop(frame, 'Macdows.WindowStyler.Inline.v4') and
          all(not (info.state[i] & 0x8001) for i in (2, 3, 5)), 'stock frame not restored')
    restart_reading()
    native('reading-rebound-system')
    leave()
    check(get('Owner') == owner and not menu_of(frame) and
          not prop(frame, 'Macdows.WindowStyler.Inline.v4') and not get('OriginalTitle') and
          view_lights(frame, tree('editing-rebound'))[0] == original[0], 'late editing handoff')
    record('editing-rebound', samePane=True, nativeRowRemoved=True)
    stop()
    check(visible(original[0]) and not prop(frame, retired_key) and
          flags(frame, -16) & 0xc00000 == 0xc00000, 'editing title not restored')


def check_second_view(live, workbook=False, slides=False):
    view = ['powershell.exe', '-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass',
            '-File', Path(__file__).with_name('new-view.ps1'), str(frame), str(document.pid)]
    if workbook:
        view.append('-WorkbookSecond')
    elif slides:
        view.append('-SlidesSecond')
    child = int(subprocess.check_output(view, timeout=9, text=True).strip())
    check(child != frame and pid(child) == document.pid, 'missing second view')
    try:
        value = lambda key: prop(child, f'Macdows.WindowStyler.{key}.v1')
        initial = value('AttachTiming')
        record('second', frame=child, pid=pid(child), owner=value('Owner'), adapter=value('Adapter'),
               timing=initial, sync=value('Startup.Synchronous'), active=send(controller, test, 8),
               attempts=send(controller, test, 11), hiddenAttempts=send(controller, test, 23),
               hiddenAccepted=send(controller, test, 24))
        other = tree('second', child)
        check(value('Adapter') == 297 and value('Owner') == owner, 'second view not bound')
        check(initial == 1 and value('Startup.Synchronous') == owner, 'second view missed pre-show')
        first_pane, _ = view_lights(frame, live)
        state = view_lights(child, other)
        check(first_pane != state[0], 'views share title')
        normal = maximized(frame)
        before = maximized(child)
        view_click(child, state, 2)
        record('zoom', firstBefore=bool(normal), firstAfter=bool(maximized(frame)),
               secondBefore=bool(before), secondAfter=bool(maximized(child)), secondOwner=value('Owner'))
        check(maximized(child) != before and maximized(frame) == normal, 'cross-window zoom')
        state = view_lights(child, tree('second-changed', child))
        view_click(child, state, 0)
        deadline = time.monotonic() + 4
        while pid(child) == document.pid and visible(child) and time.monotonic() < deadline:
            time.sleep(.05)
        # A closed view can leave a hidden frame for the host to reuse.
        # Check the surviving document or the presentation's visible frames.
        check(not visible(child) and visible(frame) and get('Owner') == owner, 'wrong view closed')
        count = int(subprocess.check_output(view + ['-CheckSingle'], timeout=9, text=True).strip())
        record('after-close', views=count, firstOwner=get('Owner'), firstVisible=bool(visible(frame)),
               secondPid=pid(child), secondVisible=bool(visible(child)), secondOwner=value('Owner'),
               active=send(controller, test, 8))
        check(count == 1, 'document retained a second view')
        after = tree('survivor')
        survivor = view_lights(frame, after)
        check(survivor[0] == first_pane, 'first view title replaced after close')
        previous = maximized(frame)
        view_click(frame, survivor, 2)
        check(maximized(frame) != previous, 'first view stopped responding')
        view_click(frame, view_lights(frame, tree('survivor-changed')), 2)
        check(maximized(frame) == previous, 'first view could not restore')
        record('survivor', ownZoom=True, closedOnlySecond=True, firstPaneRetained=True, firstZoom=True)
        if pid(child) == document.pid:
            cached = child
            child = int(subprocess.check_output(view, timeout=9, text=True).strip())
            check(child != frame and pid(child) == document.pid and visible(child), 'missing reopened view')
            record('reopen', cached=child == cached, frame=child, adapter=value('Adapter'),
                   timing=value('AttachTiming'), owner=value('Owner'), active=send(controller, test, 8))
            check(value('Adapter') == 297 and value('Owner') == owner, 'reopened view lost title')
            again = view_lights(child, tree('reopened-view', child))
            initial = maximized(child)
            view_click(child, again, 2)
            check(maximized(child) != initial and maximized(frame) == previous, 'reopened view zoom failed')
            # Exercise the retained File button on the reused view only.
            open_file(child, document.pid, root)
            file_lights(child, tree('reopened-file', child))
            leave_file(child, document.pid)
            changed = view_lights(child, tree('reopened-changed', child))
            check(changed[0] == again[0] and maximized(frame) == previous and maximized(child) != initial,
                  'File affected the other view or its own zoom')
            record('reopened-file', fileButton=True, returned=True, independentZoom=True)
            view_click(child, changed, 0)
            deadline = time.monotonic() + 4
            while pid(child) == document.pid and visible(child) and time.monotonic() < deadline:
                time.sleep(.05)
            check(not visible(child) and visible(frame) and get('Owner') == owner, 'reopened view did not close')
            record('reopened-actions', samePane=again[0] == state[0], zoom=True, close=True)
        stop()
        # Owner destruction posts a release to the GUI thread. It can still
        # be unwinding the close command when the controller process exits.
        started = time.monotonic()
        while pid(child) == document.pid and value('Owner') and time.monotonic() - started < 2:
            time.sleep(.02)
        cached = pid(child) == document.pid
        detached = not cached or not (value('Owner') or value('Adapter') or value('AttachTiming'))
        record('released', cachedFrame=cached, detached=detached, owner=value('Owner'),
               adapter=value('Adapter'), timing=value('AttachTiming'), waitMs=round((time.monotonic()-started)*1000))
        check(detached, 'stale session on cached frame')
    finally:
        if pid(child) == document.pid and visible(child):
            post(child, 0x10, 0, 0)


def stop():
    if host.poll() is None and controller and pid(controller) == host.pid:
        check(send(controller, test, 9) == 1 and host.wait(timeout=7) == 0, 'controller shutdown failed')


if __name__ == '__main__':
    program, office, root = map(Path, sys.argv[1:4])
    scenario = sys.argv[4] if len(sys.argv) > 4 else ''
    file_page = scenario in ('file-page', 'workbook-file', 'slides-file')
    # Test controller rejects --desktop-startup outside its dedicated test desktop.
    with (root / 'controller.log').open('w') as log:
        host = subprocess.Popen([program, '--background', '--desktop-startup', '--test-mode',
                                 f'netui-start-{os.getpid()}'], cwd=program.parent, stdout=log, stderr=subprocess.STDOUT)
    controller = document = frame = None
    try:
        check(idle(int(host._handle), 6000) == 0, 'controller startup failed')
        controller = find('Macdows.WindowStyler.Controller.v1', None)
        check(controller and pid(controller) == host.pid, 'wrong test controller')
        ready, error = send(controller, test, 22), send(controller, test, 25)
        record('ready', ready=ready, error=error)
        check(ready == 1 and not error, 'startup listener unavailable')
        # Only the fixture identifies the installed blank-document launcher.
        # The production adapter identifies the native layout in each frame.
        kind, args = {
            'workbook': ('XLMAIN', ['/safe']),
            'slides': ('PPTFrameClass', ['/B']),
        }.get(scenario.partition('-')[0], ('OpusApp', ['/a', '/q', '/w']))
        document = subprocess.Popen([office, *args])
        deadline = time.monotonic() + 13
        while document.poll() is None and time.monotonic() < deadline:
            frame = find(kind, None)
            if frame and pid(frame) == document.pid and visible(frame):
                break
            time.sleep(0.05)
        check(frame and pid(frame) == document.pid and visible(frame), 'missing blank document')
        idle(int(document._handle), 3000)
        get = lambda key: prop(frame, f'Macdows.WindowStyler.{key}.v1')
        timing, owner = get('AttachTiming'), get('Owner')
        record('document', pid=document.pid, frame=frame, owner=owner, adapter=get('Adapter'), timing=timing,
               sync=get('Startup.Synchronous'), active=send(controller, test, 8), attempts=send(controller, test, 11),
               hiddenAttempts=send(controller, test, 23), hiddenAccepted=send(controller, test, 24))
        if kind != 'OpusApp':
            parent_of = bind('GetParent', w.HWND, w.HWND)
            name_of = bind('GetClassNameW', c.c_int, w.HWND, w.LPWSTR, c.c_int)
            flags = bind('GetWindowLongW', c.c_long, w.HWND, c.c_int)
            snapshot = tree('unmatched' if not owner else 'mounted')
            for caption in (node for node in snapshot.values() if node['class'] == 'OfficeCaption'):
                current = int(caption['rootHwnd'], 16)
                chain = []
                while current and pid(current) == document.pid and len(chain) < 12:
                    name = c.create_unicode_buffer(128)
                    name_of(current, name, len(name))
                    chain.append([name.value, hex(flags(current, -16) & 0xffffffff),
                                  hex(flags(current, -20) & 0xffffffff), bool(visible(current))])
                    if current == frame:
                        break
                    current = parent_of(current)
                record('caption-path', chain=chain, attempts=send(controller, test, 11),
                       owner=get('Owner'), adapter=get('Adapter'))
        check(owner and get('Adapter') == 297 and
              (owner == controller or prop(owner, 'Macdows.WindowStyler.Host.Parent.v2') == controller),
              'missing title session')
        live = tree('mounted') if kind == 'OpusApp' else snapshot
        if scenario in ('workbook-second', 'slides-second'):
            check(get('Startup.Synchronous') == owner, 'late document title')
            check_second_view(live, workbook=kind == 'XLMAIN', slides=kind == 'PPTFrameClass')
        elif scenario in ('workbook-full', 'workbook-empty'):
            check(get('Startup.Synchronous') == owner, 'late workbook title')
            live = (check_empty_frame(live, workbook=True) if scenario == 'workbook-empty'
                    else check_view_change(live, False, workbook=True))
        elif scenario == 'workbook-goto':
            check_owned_dialog(live, cells=True, switch_tabs=True)
        elif scenario == 'workbook-replace':
            check(timing == 1 and get('Startup.Synchronous') == owner, 'late document caption')
            check_replace_dialog(live, workbook=True)
        elif scenario == 'workbook-range':
            check_range_picker()
        elif scenario in ('workbook-format', 'workbook-pages', 'workbook-fill', 'workbook-names'):
            check_owned_dialog(live, cells=True, names=scenario == 'workbook-names')
        elif scenario == 'slides-reading':
            check_slide_reading(live)
        elif scenario == 'slides-settings':
            check_owned_dialog(live, settings=True)
        elif kind != 'OpusApp' and not file_page:
            pane, positions = view_lights(frame, live)
            record('native-hits', pane=pane, lamps=len(positions), frameClass=kind)
            check(get('Startup.Synchronous') == owner, 'not synchronous')
            previous = maximized(frame)
            for stage, enter, leave, arg in [('menu', 0x211, 0x212, 1), ('move', 0x231, 0x232, 0),
                                               ('app', 0x1c, 0x1c, 0)]:
                view_press(frame, (pane, positions), 2, True)
                send(frame, enter, arg)
                send(frame, leave, 1 if stage == 'app' else arg)
                view_press(frame, (pane, positions), 2, False)
                record('interrupted', reason=stage, preserved=maximized(frame) == previous)
                check(maximized(frame) == previous, 'stale zoom after ' + stage)
            view_press(frame, (pane, positions), 2, True)
            send(frame, 0x31a)
            view_press(frame, (pane, positions), 2, False)
            check(maximized(frame) == previous, 'theme change kept a stale press')
            for phase in ('changed', 'returned'):
                view_click(frame, view_lights(frame, tree(phase + '-before')), 2)
                check(maximized(frame) == (not previous if phase == 'changed' else previous),
                      'window command did not follow state')
                check(get('Owner') == owner and get('Adapter') == 297, 'lost session on resize')
            check(view_lights(frame, tree('after-zoom'))[0] == pane, 'title pane was replaced')
            record('zoom', roundTrip=True, cancelledOnTheme=True, samePane=True)
        if sys.argv[4:] == ['container-theme']:
            check_document_container(live, theme=True)
        if sys.argv[4:] == ['document-container']:
            check_document_container(live)
        if sys.argv[4:] == ['file-container']:
            check_file_container(live)
        if sys.argv[4:] in (['full-screen'], ['reading-view'], ['reading-file'], ['reading-mirror']):
            live = check_view_change(live, sys.argv[4] != 'full-screen')
        if sys.argv[4:] == ['empty-frame']:
            live = check_empty_frame(live)
        if sys.argv[4:] == ['ribbon-cycle']:
            check_ribbon_cycle(live)
        if sys.argv[4:] == ['reading-cycle']:
            check_reading_cycle(live)
        if sys.argv[4:] == ['pane-state']:
            check_pane_state(live)
        if sys.argv[4:] == ['second-view']:
            check_second_view(live)
        if sys.argv[4:] == ['mirror']:
            check_mirror(live)
        if sys.argv[4:] in (['pane-pair'], ['pane-move'], ['pane-refresh'], ['pane-cancel'], ['pane-view']):
            check_pane_pair()
        if sys.argv[4:] in (['task-pane'], ['task-pane-dock'], ['task-pane-mirror']):
            check_task_pane(live)
        if sys.argv[4:] == ['replace-dialog']:
            check_replace_dialog(live)
        if sys.argv[4:] == ['options-dialog']:
            check_owned_dialog(live, options=True)
        if sys.argv[4:] == ['hyperlink-dialog']:
            check_owned_dialog(live, nested=True, hyperlink=True)
        if sys.argv[4:] == ['nested-dialog']:
            check_owned_dialog(live, nested=True)
        if sys.argv[4:] == ['switch-dialog']:
            check_owned_dialog(live, switch_tabs=True)
        if sys.argv[4:] == ['file-picker']:
            check_owned_dialog(live, picker=True)
        if sys.argv[4:] == ['object-dialog']:
            check_owned_dialog(live, insert_object=True)
        if sys.argv[4:] in (['owned-dialog'], ['symbol-dialog']):
            check_owned_dialog(live)
        if file_page:
            open_file(frame, document.pid, root)
            page = tree('file')
            page_roots = [n for n in page.values() if n['class'] == 'FullpageUIWindow' and
                          visible(int(n['rootHwnd'], 16))]
            check(len(page_roots) == 1, 'File did not expose an independent page')
            file_lights(frame, page)
            record('file', nodes=len(page), owner=get('Owner'), adapter=get('Adapter'), leading=True, hits=[20, 8, 9],
                   pageHwnd=page_roots[0]['rootHwnd'])
            check(get('Owner') == owner and get('Adapter') == 297, 'document lease lost on File')
            leave_file(frame, document.pid)
            returned = tree('returned')
            check(not any(n['class'] == 'FullpageUIWindow' and visible(int(n['rootHwnd'], 16))
                          for n in returned.values()), 'Backstage still visible')
            record('returned', nodes=len(returned), owner=get('Owner'), adapter=get('Adapter'),
                   sameNodes=live == returned)
            check(get('Owner') == owner and get('Adapter') == 297, 'document lease lost after File')
            # Recreate the page in the same session and detach while its
            # original columns and both title trees are still alive.
            open_file(frame, document.pid, root)
            other = tree('reopened')
            pane, positions = file_lights(frame, other)
            second = [n for n in other.values() if int(n['rootHwnd'], 16) == pane]
            caption, = [n for n in second if n['class'] == 'OfficeCaption']
            row = other[other[caption['parent']]['parent']]
            old_action_group, = other[row['children'][6]]['children']
            actions = other[old_action_group]['children']
            stop()
            released = tree('released-page')
            check(not get('Owner') and not get('Adapter') and
                  released[row['address']]['children'] == row['children'][5:] and
                  released[old_action_group]['children'] == actions, 'file buttons were not restored')
            check(all(send(pane, 0x84, 0, packed(point)) not in (8, 9, 20) for point in positions),
                  'File still intercepts lamp hits')
            record('reopened', restored=True, originalGroup=True, retiredHits=True)
            leave_file(frame, document.pid)
        else:
            stop()
        stock = tree('restored')
        check(not get('Owner') and not get('Adapter'), 'stale session')
        lamps = [k for k in live if k not in stock and live[k]['class'] == 'AppFrameHelper']
        check(len(lamps) == 5, 'missing title inset or lamps')
        parent = live[lamps[0]]['parent']
        check(live[parent]['children'] == lamps + stock[parent]['children'] and
              live[lamps[0]]['localLayoutCandidate'][0] == 0, 'lamps not at physical start')
        if file_page:
            check(all(live[k] == returned.get(k) for k in [parent, *lamps]) and
                  visible(int(returned[lamps[0]]['rootHwnd'], 16)), 'document title changed after File')
        record('restored', native=len(stock), mounted=len(live), leading=True)
        check(timing == 1, 'document only attached after show')
        record('passed', passed=True)
    finally:
        stop()
        if document and frame and pid(frame) == document.pid:
            post(frame, 0x10, 0, 0)
            document.wait(timeout=8)
        print('exited=' + str(bool(document and document.poll() is not None)))
