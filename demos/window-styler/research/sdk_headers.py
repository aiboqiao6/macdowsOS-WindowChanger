"""Check local includes, including optional host features, before publication."""
from pathlib import Path
import re


def verify_headers(host: Path):
    host = host.resolve()
    for header in host.rglob('*.h'):
        text = header.read_text(encoding='utf-8-sig')
        for name in re.findall(r'^\s*#\s*include\s*"([^"]+)"', text, re.MULTILINE):
            # The integrating application supplies the versioned CEF C API.
            if re.fullmatch(r'include/capi/views/cef_\w+_capi\.h', name):
                continue
            dependency = (header.parent / name).resolve()
            if not dependency.is_relative_to(host) or not dependency.is_file():
                raise ValueError(f'{header.relative_to(host)} requires missing SDK header {name}')
