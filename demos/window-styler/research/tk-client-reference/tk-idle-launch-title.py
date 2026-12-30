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
            from idlelib import help_about, textview
            root = editor.root
            root.report_callback_exception = lambda *e: traceback.print_exception(*e)
            print('loaded',list(editor.extensions),flush=True)
            titles = editor.extensions['WindowChangerTk'].captions
            main = titles.layouts[editor.top]
            bar = main.menubar
            assert bar.source is editor.menubar and bar.strip.winfo_ismapped()
            assert editor.top.pack_slaves()[:2] == [main.row, bar.bar]
            assert [b['text'] for b in bar.buttons] == [
                editor.menubar.entrycget(i, 'label') for i in range(1, editor.menubar.index('end') + 1)]
            assert all(b.winfo_ismapped() for b in main.lights.values())
            if os.environ.get('WC_SHELL_TEST') == '1':
                menus = [b['text'] for b in bar.buttons]
                assert 'Shell' in menus and 'Debug' in menus
                assert editor.text.winfo_ismapped()
                print('PASS default shell', menus, file=sys.__stdout__, flush=True)
                main.lights[1].invoke()
                root.update()
                assert titles.command is None
                Path(os.environ['USERPROFILE'], 'passed').touch()
                return
            # Invoke IDLE's original New File via its live File menu clone.
            file = bar.buttons[0].cget('menu')
            assert root.tk.call(file, 'entrycget', 0, '-label') == 'New File'
            root.tk.call(file, 'invoke', 0)
            root.update()
            other, = set(editor.flist.inversedict) - {editor}
            assert other.extensions['WindowChangerTk'].captions is titles
            second = titles.layouts[other.top]
            assert second.menubar.source is other.menubar and second.lights[1].winfo_ismapped()
            model = other.menubar
            second.lights[1].invoke()
            root.update()
            assert titles.command and list(titles.layouts) == [editor.top]
            assert not model.winfo_exists() or not root.tk.call('trace', 'info', 'execution', model)
            assert editor.text.winfo_ismapped()
            print('PASS IDLE editor menus',len(bar.buttons),'New File, secondary red close, trace cleanup',flush=True)
            seen = []

            def mapped(event):
                w = event.widget
                print('mapped', type(w).__name__, w in titles.layouts, flush=True)
                if isinstance(w, (help_about.AboutDialog, textview.ViewWindow)):
                    assert w in titles.layouts
                    seen.append(type(w).__name__)
                    lamp = titles.layouts[w].lights[1]
                    def paint(e):
                        lamp.unbind('<Expose>', token)
                        print('first paint', type(w).__name__,lamp.winfo_ismapped(),flush=True)
                        w.after_idle(check, w)
                    token = lamp.bind('<Expose>', paint, add='+')

            def check(w):
                row = titles.layouts[w]
                assert row.lights[1].winfo_ismapped()
                if isinstance(w, help_about.AboutDialog):
                    w.idle_credits.invoke()
                    assert list(titles.layouts) == [editor.top, w]
                    assert w.button_ok.winfo_ismapped()
                else:
                    assert w.master in titles.layouts and len(titles.layouts) == 3
                    assert w.viewframe.text.get('1.0', 'end-1c')
                row.lights[1].invoke()

            root.bind_class('Toplevel', '<Map>', mapped, add='+')
            root.after(3000, lambda: os._exit(3))
            help_menu = bar.buttons[-1].cget('menu')
            assert 'About' in root.tk.call(help_menu, 'entrycget', 0, '-label')
            root.tk.call(help_menu, 'invoke', 0)
            assert seen == ['AboutDialog', 'ViewWindow'] and list(titles.layouts) == [editor.top]
            print('PASS two editors share one session, editor menu, nested help views, two original closes', flush=True)
            main.lights[1].invoke()
            root.update()
            assert titles.command is None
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
        for f in ('idle_with_titles.pyw', 'tk_title.py'):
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
