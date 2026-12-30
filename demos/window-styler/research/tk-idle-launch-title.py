"""Run IDLE's own editor and nested help commands with a disposable profile."""
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile
import traceback


class CheckIdleTitles:
    active = False

    def __init__(self, editor):
        if not type(self).active:
            type(self).active = True
            # The default shell also starts its interpreter subprocess.
            if os.environ.get('WC_SHELL_TEST') == '1':
                editor.root.after(550, self.inspect, editor)
                return
            def ready(event):
                editor.text.unbind('<Map>', token)
                editor.root.after_idle(self.inspect, editor)
            if editor.text.winfo_ismapped():
                editor.root.after_idle(self.inspect, editor)
            else:
                token = editor.text.bind('<Map>', ready, add='+')

    def inspect(self, editor):
        try:
            import ctypes as c
            from ctypes import wintypes as w
            u = c.WinDLL('user32')
            u.GetPropW.argtypes = w.HWND, w.LPCWSTR
            u.GetPropW.restype = w.HANDLE
            u.GetMenu.argtypes = w.HWND,
            u.GetMenu.restype = w.HMENU
            u.GetMenuItemID.argtypes = w.HMENU, c.c_int
            u.PostMessageW.argtypes = w.HWND, w.UINT, w.WPARAM, w.LPARAM
            root = editor.root
            titles = editor.extensions['WindowChangerTk'].captions

            def verify(window):
                top = window.top
                h = int(top.frame(), 0)
                assert top.winfo_ismapped() and window.text.winfo_ismapped()
                assert str(top.cget('menu')) == str(window.menubar)
                assert window.extensions['WindowChangerTk'].captions is titles
                assert u.GetPropW(h, 'Macdows.WindowStyler.Inline.v4') == 301, (h, top.bindtags())
                assert u.GetPropW(h, 'Macdows.WindowStyler.Owner.v1') == h
                assert u.GetPropW(h, 'WindowChanger.Caption.Retired.v1')
                assert not u.GetPropW(h, 'Macdows.WindowStyler.OwnerLease.v1')
                bar = u.GetMenu(h)
                assert [u.GetMenuItemID(bar, i) for i in range(3)] == [0xefa0, 0xefa1, 0xefa2]
                return h, bar

            def close(window):
                h, bar = verify(window)
                for message, wp, lp in ((0x211, 0, 0), (0x11f, 0xefa0, bar), (0x212, 0, 0), (0x111, 0xefa0, 0)):
                    assert u.PostMessageW(h, message, wp, lp)
                root.update()

            verify(editor)
            if os.environ.get('WC_SHELL_TEST') != '1':
                file = editor.menubar.entrycget(1, 'menu')
                assert root.tk.call(file, 'entrycget', 0, '-label') == 'New File'
                root.tk.call(file, 'invoke', 0)
                root.update()
                other, = set(editor.flist.inversedict) - {editor}
                close(other)
                assert list(editor.flist.inversedict) == [editor]
                print('PASS original menu, New File, secondary red command', file=sys.__stdout__, flush=True)
            close(editor)
            assert titles.root is None
            Path(os.environ['USERPROFILE'], 'passed').touch()
        except BaseException:
            traceback.print_exc(file=sys.__stderr__)
            os._exit(2)


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(dir=sys.argv[2]) as tmp:
        profile = Path(tmp).resolve()
        config = profile / '.idlerc'
        config.mkdir()
        settings = config / 'config-extensions.cfg'
        shell = '--shell' in sys.argv[4:]
        settings.write_text(f'[CheckIdleTitles]\nenable=True\nenable_editor=True\nenable_shell={shell}\n')
        shutil.copyfile(__file__, profile / 'CheckIdleTitles.py')
        host = profile / 'host'
        host.mkdir()
        for f in ('idle_with_titles.pyw', 'tk_title.py', 'tk_caption.tcl'):
            shutil.copyfile(Path(sys.argv[3]) / f, host / f)
        for dll in Path(sys.argv[1]).glob('WindowCaptionHost*.dll'):
            shutil.copyfile(dll, host / dll.name)
        env = dict(os.environ, USERPROFILE=str(profile), HOME=str(profile), PYTHONPATH=str(profile))
        env['WC_SHELL_TEST'] = '1' if shell else '0'
        args = [sys.executable, '-B', str(host / 'idle_with_titles.pyw')]
        if not shell:
            args.append('-e')
        result = subprocess.run(args, env=env, cwd=profile, timeout=10)
        result.check_returncode()
        assert (profile / 'passed').is_file()
        assert 'WindowChangerTk' not in settings.read_text()
        print('PASS last window detaches, configuration clean')
