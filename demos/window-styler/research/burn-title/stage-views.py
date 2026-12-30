"""Stage only the four reviewed UI dependencies from the registered SDK UX cabinet."""
import hashlib
import json
from pathlib import Path
import runpy

root = Path(__file__).resolve().parents[2]
report = root / "out/framework-inventory-20261212/burn-managed-layout.json"
target = root / "out/burn-views1"
expected = {
    "BootstrapperCore.dll": "D2E9E09B96EE9A23DBFD993EC7A1F1FC3936171EDE97650993E626C08DB1DC8D",
    "Microsoft.Bootstrapper.dll": "DE9C2101BD971D850246F0907D43D6C3B13D01F9D62443BEA8A8374DF078978A",
    "Microsoft.Bootstrapper.Presentation.dll": "5E720FF2B84E5DD54BB36D594B65740DC2A3C65CF7AD6DF146570156CE692DF2",
    "Microsoft.Diagnostics.Tracing.EventSource.dll": "F9836C19B55583433141CBC1AE4542E65919ABB0753E806B29740A732526B685",
}
files = {}


def collect(raw, theme, ux, read):
    for entry in ux:
        name = entry.get("FilePath")
        if name in expected:
            data = read(entry)
            if hashlib.sha256(data).hexdigest().upper() != expected[name]:
                raise ValueError("Unexpected SDK version: " + name)
            files[name] = data


inspect = runpy.run_path(str(root / "research/read-burn-titles.py"))["inspect"]
bundle = Path(json.loads(report.read_bytes())["records"][0]["path"])
inspect(bundle, "C:/Program Files/7-Zip/7z.exe", on_theme=collect)
if files.keys() != expected.keys():
    raise ValueError("Incomplete view dependencies")
target.mkdir(exist_ok=True)
for name, data in files.items():
    dest = target / name
    if not dest.exists() or dest.read_bytes() != data:
        dest.write_bytes(data)
