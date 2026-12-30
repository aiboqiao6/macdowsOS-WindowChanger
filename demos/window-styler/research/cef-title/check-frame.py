"""Start the Win32 controller before the isolated Views fixture."""
import ctypes as ct
import importlib
import os
from pathlib import Path
import subprocess
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "win32-mdi"))
api = importlib.import_module("observe-document")
from startup_menu import Startup


def main(binary, output, args):
    name = ct.create_unicode_buffer(256)
    desk = api.bind("GetThreadDesktop", api.P, api.U)(api.bind("GetCurrentThreadId", api.U, dll=api.kernel)())
    api.check(api.bind("GetUserObjectInformationW", api.I, api.P, api.I, api.W, api.U, api.P)(
        desk, 2, name, ct.sizeof(name), None) and name.value.startswith("WindowChanger-StartupTest-Capture-"),
        "private desktop required")
    session = Startup(api, Path(output), Path(binary))
    try:
        session.start()
        env = os.environ.copy()
        for key in ("USERPROFILE", "HOME", "TEMP", "TMP", "APPDATA", "LOCALAPPDATA"):
            env[key] = str(Path(output) / "profile")
        result = subprocess.run(args, timeout=12, env=env, stdout=sys.stdout, stderr=sys.stderr)
        session.record("child", code=result.returncode)
        return result.returncode
    finally:
        session.stop()


if __name__ == "__main__":
    sys.exit(main(sys.argv[1], sys.argv[2], sys.argv[3:]))
