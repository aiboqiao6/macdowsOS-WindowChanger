"""Local Windows caption integration for Tcl/Tk 8.6. No client widget is added."""

from pathlib import Path


class TkCaptions:
    """Use on the Tk thread and call close() before destroying the interpreter."""

    def __init__(self, root, directory=None):
        self.root = root
        folder = Path(__file__).resolve().parent
        root.tk.call('source', '-encoding', 'utf-8', str(folder / 'tk_caption.tcl'))
        root.tk.call('::wcTk::start', str(Path(directory or folder).resolve()))

    def attach(self, window, *, replaceable=False):
        if self.root is None or window.tk is not self.root.tk:
            return False
        return bool(self.root.tk.call('::wcTk::observe', str(window)))

    attach_menubar = attach

    def refresh(self, window, *, committed=False):
        return self.attach(window)

    def commit(self, window, render, *args, **kwargs):
        # Tk retains all layout and rendering transactions.
        return render(*args, **kwargs)

    def detach(self, window):
        if self.root is not None and window.tk is self.root.tk:
            self.root.tk.call('::wcTk::detach', str(window))

    def close(self):
        if self.root is not None:
            root, self.root = self.root, None
            root.tk.call('::wcTk::stop')


TkNativeCaptions = TkCaptions
