"""Isolated fixture for a dialog containing a real in-process Office color button."""
import ctypes as c
from ctypes import wintypes as w
from hashlib import sha256
from pathlib import Path
from uuid import UUID

P = c.c_void_p
MODULE = Path(r"C:\Program Files\Microsoft Office\root\Office16\GENKO.DLL")
CLASS = "{3D5356A9-4BDE-448E-9926-51F39409E48E}"
DIGEST = "97a04bb8c54734b659c85efc282fcfffec8d48762a5f122b5917df54e49fad8a"


def check(hr, stage):
    if hr < 0:
        raise RuntimeError(f"{stage} failed 0x{hr & 0xffffffff:08x}")


def method(ptr, index, result, *types):
    table = c.cast(ptr, c.POINTER(c.POINTER(P)))[0]
    return c.WINFUNCTYPE(result, P, *types)(table[index])


def release(ptr):
    if ptr.value:
        method(ptr, 2, w.ULONG)(ptr)
        ptr.value = None


class Host:
    def __init__(self, desktop, digest):
        if not desktop.startswith("WindowChanger-StartupTest-Capture-") or digest != DIGEST:
            raise ValueError("Expected isolated test and pinned template")
        path = MODULE
        if sha256(path.read_bytes()).hexdigest() != "4f3f372d54adf4053282141d0cd48f66bf133f36ded390a50e3b9760d89b8dbf":
            raise ValueError("Unexpected control build")
        self.ole = c.WinDLL("ole32.dll", winmode=0x800)
        check(self.ole.OleInitialize(None), "OLE")
        self.atl = c.WinDLL("atl.dll", winmode=0x800)
        self.module = c.WinDLL(str(path), winmode=0x900)
        self.factory = P()
        check(self.module.DllGetClassObject(UUID(CLASS).bytes_le,
            UUID("00000001-0000-0000-C000-000000000046").bytes_le, c.byref(self.factory)), "factory")
        self.control, self.container = P(), P()
        create = method(self.factory, 3, w.LONG, P, c.c_char_p, c.POINTER(P))
        check(create(self.factory, None, UUID("00000000-0000-0000-C000-000000000046").bytes_le,
                     c.byref(self.control)), "create")
        print("OLE control created", flush=True)

    def attach(self, children):
        self.window, = [h for h, cls, _ in children if cls.lower() == CLASS.lower()]
        check(self.atl.AtlAxAttachControl(self.control, P(self.window), c.byref(self.container)), "ATL site")
        self.verify()
        print("OLE attachment and identity verified", flush=True)

    def verify(self):
        current = P()
        check(self.atl.AtlAxGetControl(P(self.window), c.byref(current)), "read control")
        try:
            assert current.value and current.value == self.control.value
        finally:
            release(current)

    def close(self):
        for ptr in (self.container, self.control, self.factory):
            release(ptr)
        self.ole.OleUninitialize()

def extract(directory):
    """Read the verified dialog resource, without activating the control."""
    import json
    import runpy
    api = runpy.run_path(str(Path(__file__).resolve().parents[1] / "read-packaged-ui.py"))
    matches = {}

    def record(_, raw):
        if sha256(raw).hexdigest() == DIGEST:
            matches[DIGEST] = raw

    api["inspect_module"](MODULE, api["dialogs"]["resources"]["reader"](on_dialog=record))
    if DIGEST not in matches:
        raise ValueError("Pinned dialog resource unavailable")
    directory.mkdir(parents=True)
    (directory / "color.dlg").write_bytes(matches[DIGEST])
    (directory / "color.json").write_text(json.dumps({DIGEST: "color.dlg"}), encoding="utf8")


if __name__ == "__main__":
    import sys
    extract(Path(sys.argv[1]))
