"""Read only the Tk frames created by an isolated, empty installed IDLE editor."""
from ctypes import WINFUNCTYPE, WinDLL, byref, create_unicode_buffer, POINTER
from ctypes.wintypes import BOOL, DWORD, HWND, INT, LPARAM, LPWSTR, UINT, WPARAM, HANDLE
from pathlib import Path
import json
import os
import sys
import traceback


def api(lib, name, result, *args):
    fn = getattr(lib, name)
    fn.argtypes, fn.restype = args, result
    return fn


user = WinDLL('user32')
kernel = WinDLL('kernel32')
root_of = api(user, 'GetAncestor', HWND, HWND, UINT)
window = api(user, 'GetWindow', HWND, HWND, UINT)
pid_of = api(user, 'GetWindowThreadProcessId', DWORD, HWND, POINTER(DWORD))
get_class = api(user, 'GetClassNameW', INT, HWND, LPWSTR, INT)
style = api(user, 'GetWindowLongW', DWORD, HWND, INT)
visible = api(user, 'IsWindowVisible', BOOL, HWND)
get_menu = api(user, 'GetMenu', HANDLE, HWND)
post = api(user, 'PostMessageW', BOOL, HWND, UINT, WPARAM, LPARAM)
enum_proc = WINFUNCTYPE(BOOL, HWND, LPARAM)
enum = api(user, 'EnumWindows', BOOL, enum_proc, LPARAM)


def pid(hwnd):
    value = DWORD()
    if not pid_of(hwnd, byref(value)):
        raise RuntimeError('Could not verify window owner')
    return value.value


def class_of(hwnd):
    buf = create_unicode_buffer(128)
    assert get_class(hwnd, buf, len(buf))
    return buf.value


def launcher():
    parent = os.getppid()
    handle = api(kernel, 'OpenProcess', HANDLE, DWORD, BOOL, DWORD)(0x1000, False, parent)
    assert handle
    try:
        path = create_unicode_buffer(32768)
        length = DWORD(len(path))
        assert api(kernel, 'QueryFullProcessImageNameW', BOOL, HANDLE, DWORD, LPWSTR, POINTER(DWORD))(
            handle, 0, path, byref(length))
        assert Path(path.value).name.lower() == 'pyw.exe'
        return path.value
    finally:
        api(kernel, 'CloseHandle', BOOL, HANDLE)(handle)


def observe(report, widget, stage, editor=None):
    client = widget.winfo_id()
    frame = root_of(client, 2)
    assert frame and pid(frame) == os.getpid() and visible(frame)
    bits = style(frame, -16)
    launcher_frames = []

    @enum_proc
    def visit(h, _):
        if visible(h) and pid(h) == os.getppid():
            launcher_frames.append(class_of(h))
        return True

    assert enum(visit, 0)

    def children(w):
        return [{'type': item.winfo_class(), 'layout': item.winfo_manager(), 'children': children(item)}
                for item in w.winfo_children() if item.winfo_toplevel() == widget]

    report['snapshots'].append(dict(
        stage=stage, tkClass=widget.winfo_class(), outer=class_of(frame), content=class_of(client),
        wmFrameMatches=int(str(widget.wm_frame()), 0) == frame, separateFrame=client != frame,
        caption=bits & 0xc00000 == 0xc00000, systemMenu=bool(bits & 0x80000),
        minimize=bool(bits & 0x20000), maximize=bool(bits & 0x10000), menu=bool(get_menu(frame)),
        ownedByEditor=bool(editor and window(frame, 4) == editor), overrideRedirect=bool(widget.overrideredirect()),
        launcherVisible=launcher_frames, clientWidgets=children(widget)))
    return frame


def run(report, profile):
    # Only this Python process uses the disposable profile.
    profile.mkdir()
    os.environ.update(USERPROFILE=str(profile), HOME=str(profile))
    import tkinter as tk
    from tkinter import ttk
    from idlelib import filelist, query
    from idlelib.config import idleConf

    assert Path(idleConf.userdir).resolve().is_relative_to(profile)
    report.update(launcher=launcher(), interpreter=sys.executable, editorSource=filelist.__file__)
    root = tk.Tk()
    root.withdraw()
    report['tkVersion'] = root.tk.call('info', 'patchlevel')
    files = filelist.FileList(root)
    editor = files.new()
    top = editor.top
    root.update()
    outer = observe(report, top, 'editor')
    state = []

    def inspect_dialog(dialog):
        try:
            frame = observe(report, dialog, 'open-module', outer)
            dialog.entry.insert(0, 'sample')
            report['entryWorks'] = dialog.entry.get() == 'sample'
            assert frame != outer and pid(frame) == os.getpid()
            assert post(frame, 0x0010, 0, 0)  # WM_CLOSE to our own disposable query only.
        except BaseException:
            state.append(traceback.format_exc())
            dialog.cancel()

    def mapped(event):
        if isinstance(event.widget, query.ModuleName):
            root.after_idle(inspect_dialog, event.widget)

    root.bind_class('Toplevel', '<Map>', mapped, add='+')
    result = editor.open_module()
    assert not state, state
    assert len(report['snapshots']) == 2
    report['cancelled'] = result is None and bool(top.winfo_exists())
    style_set = ttk.Style(root)
    before = style_set.theme_use()
    style_set.theme_use('clam' if before != 'clam' else 'default')
    root.update()
    report['theme'] = [before, style_set.theme_use()]
    observe(report, top, 'editor-theme')
    top.resizable(False, False)
    root.update()
    observe(report, top, 'editor-fixed')
    editor.close()
    report['editorClosed'] = not bool(files.inversedict)
    root.destroy()


if __name__ == '__main__':
    path = Path(sys.argv[1]).resolve()
    item = {'scope': 'Own empty IDLE editor and Open Module dialog only. No automatic layout changes.',
            'snapshots': [], 'completed': False}
    try:
        run(item, path.parent / 'profile')
        item['completed'] = True
    except BaseException:
        item['error'] = traceback.format_exc()
        raise
    finally:
        path.write_text(json.dumps(item, ensure_ascii=False, indent=2) + '\n', encoding='utf-8')
