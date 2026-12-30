"""Start IDLE with one TkCaptions instance per interpreter, without editing .idlerc."""
import sys
from idlelib.config import idleConf
from idlelib import pyshell

from tk_title import TkCaptions


class WindowChangerTk:
    """IDLE extension entry. Layout selection stays in the generic Tk adapter."""

    _sessions = {}

    def __init__(self, editor):
        root = editor.root
        if root not in self._sessions:
            self._sessions[root] = (TkCaptions(root), set())
        self.root = root
        self.window = editor.top
        self.captions, users = self._sessions[root]
        users.add(self)
        self.captions.attach_menubar(self.window)

    def close(self):
        root, self.root = self.root, None
        if root is None:
            return
        captions, users = self._sessions[root]
        users.remove(self)
        if not users:
            del self._sessions[root]
            captions.close()


if __name__ == '__main__':
    # Only the defaults in this process are extended. IDLE continues to use
    # its standard argument parser, editor menus and shell subprocess.
    name = WindowChangerTk.__name__
    defaults = idleConf.defaultCfg['extensions']
    if not defaults.has_section(name):
        defaults.add_section(name)
        for option in ('enable', 'enable_editor', 'enable_shell'):
            defaults.set(name, option, 'True')
    sys.modules[name] = sys.modules[__name__]
    pyshell.main()
