"""Give only IDLE a disposable profile. Leave the test controller's paths intact."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

with tempfile.TemporaryDirectory(dir=Path.cwd()) as temporary:
    root = Path(temporary).resolve()
    env = dict(os.environ, HOME=str(root), USERPROFILE=str(root))
    raise SystemExit(subprocess.call(
        [sys.executable, "-B", "-m", "idlelib", "-e"], env=env, cwd=root))
