"""Exercise the installed IDLE query and an empty local editor on a private desktop."""
from pathlib import Path
import ctypes
import os
import sys
import subprocess
import tempfile
import traceback

from tkinter import ttk

user = ctypes.WinDLL('user32')
native_style = user.GetWindowLongW
native_style.argtypes = ctypes.c_void_p, ctypes.c_int
native_style.restype = ctypes.c_uint


class CheckTkTitle:
    """IDLE loads this test extension from its disposable user configuration."""

    def __init__(self, editor):
        from tk_title import TkCaptions
        from idlelib.config import idleConf
        assert Path(idleConf.userdir).resolve().is_relative_to(Path(os.environ['USERPROFILE']))
        self.captions = TkCaptions(editor.root, os.environ['CAPTION_HOST'])
        def ready(event):
            editor.text.unbind('<Map>', binding)
            editor.root.after_idle(self.check, editor)

        if editor.text.winfo_ismapped():
            editor.root.after_idle(self.check, editor)
        else:
            binding = editor.text.bind('<Map>', ready, add='+')

    def check(self, editor):
        try:
            inspect_editor(editor, self.captions)
            Path(os.environ['USERPROFILE'], 'passed').write_text('ok')
        except BaseException:
            traceback.print_exc()
        finally:
            editor.close()

    def close(self):
        self.captions.close()


def inspect_editor(editor, titles):
    from idlelib import query
    root, top = editor.root, editor.top
    errors = []
    root.report_callback_exception = lambda *exc: errors.append(''.join(traceback.format_exception(*exc)))
    parent = int(top.wm_frame(), 0)
    assert top not in titles.layouts and native_style(parent, -16) & 0xc00000 == 0xc00000
    print('Tk', root.tk.call('info', 'patchlevel'), 'source', query.__file__, 'native menu preserved', flush=True)
    stages = []

    def verify(dlg):
        try:
            layout = titles.layouts[dlg]
            assert layout.handles[0] == int(dlg.wm_frame(), 0)
            assert layout.row.pack_slaves() == [layout.lights[1], layout.label]
            body = dlg.frame
            light = layout.lights[1]
            print('initial paint', body.winfo_geometry(), layout.row.winfo_geometry(), light.winfo_geometry(),
                  light.winfo_ismapped(), light.winfo_rootx(), body.winfo_rootx(), flush=True)
            assert light.winfo_ismapped() and light.winfo_rootx() == body.winfo_rootx() + round(8 * dlg.winfo_fpixels('1i') / 96)
            assert layout.row.winfo_rooty() + layout.row.winfo_height() == body.winfo_rooty()
            assert body.winfo_height() == body.winfo_reqheight() and body.winfo_width() == body.winfo_reqwidth()
            buttons = [dlg.button_ok, dlg.button_cancel]
            print('dialog controls', [(b.winfo_class(), str(b.master), b.state(), b.instate(['!disabled'])) for b in buttons],
                  flush=True)
            assert all(b.master is body and b.winfo_ismapped() and 'disabled' not in b.state() for b in buttons)
            dlg.entry.insert(0, 'window_test')
            dlg.entry.selection_range(1, 5)
            theme = ttk.Style(root)
            theme.theme_use('clam' if theme.theme_use() != 'clam' else 'default')
            dlg.update_idletasks()
            assert dlg.entry.get() == 'window_test' and dlg.entry.selection_present()
            assert titles.layouts[dlg] is layout and layout.row.pack_slaves()[0] is light
            stages.append('theme-entry-actions')
            print('body', body.winfo_geometry(), 'row', layout.row.winfo_geometry(),
                  'first', light.winfo_geometry(), 'buttons', [b.cget('text') for b in buttons], flush=True)
            # Tk queues WM_DELETE_WINDOW for the normal interpreter loop.
            dlg.bind('<Destroy>', lambda e: stages.append('cancel') if e.widget is dlg else None, add='+')
            light.invoke()
        except BaseException:
            errors.append(traceback.format_exc())
            if dlg.winfo_exists():
                dlg.cancel()

    def mapped(event):
        dlg = event.widget
        if isinstance(dlg, query.ModuleName) and not stages:
            bits = native_style(int(dlg.wm_frame(), 0), -16)
            print('first map', hex(bits), dlg in titles.layouts, flush=True)
            if dlg in titles.layouts and bits & 0xc00000 == 0x800000:
                stages.append('map')
            if dlg not in titles.layouts:
                root.after_idle(dlg.cancel)
                return
            row = titles.layouts[dlg].row

            def exposed(event):
                row.unbind('<Expose>', binding)
                root.after_idle(verify, dlg)

            binding = row.bind('<Expose>', exposed, add='+')
    root.bind_class('Toplevel', '<Map>', mapped, add='+')
    editor.text.event_generate('<<open-module>>')
    assert not errors, errors
    assert stages == ['map', 'theme-entry-actions', 'cancel'], stages
    assert not titles.layouts and top.winfo_exists() and native_style(parent, -16) & 0xc00000 == 0xc00000
    print('PASS installed IDLE', stages, flush=True)


if __name__ == '__main__':
    with tempfile.TemporaryDirectory(dir=sys.argv[2]) as tmp:
        profile = Path(tmp).resolve()
        config = profile / '.idlerc'
        config.mkdir()
        (config / 'config-extensions.cfg').write_text(
            '[CheckTkTitle]\nenable=True\nenable_editor=True\nenable_shell=False\n')
        (profile / 'CheckTkTitle.py').write_bytes(Path(__file__).read_bytes())
        source = Path(sys.argv[3]).resolve() if len(sys.argv) > 3 else Path(__file__).resolve().parents[1]
        env = dict(os.environ, USERPROFILE=str(profile), HOME=str(profile),
                   PYTHONPATH=os.pathsep.join([str(profile), str(source)]),
                   CAPTION_HOST=str(Path(sys.argv[1]).resolve()))
        app = subprocess.run([sys.executable, '-B', '-m', 'idlelib', '-e'],
                             cwd=profile, env=env, check=True, timeout=9, capture_output=True)
        print((app.stdout + app.stderr).decode('utf-8', 'replace').strip().replace('\r\n', '\n'), flush=True)
        assert (profile / 'passed').is_file(), 'IDLE extension did not finish'
