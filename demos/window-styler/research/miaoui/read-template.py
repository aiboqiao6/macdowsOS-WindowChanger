"""Extract only an ASCII MiaoUI title XML literal for the isolated probe."""
import re
import sys
from pathlib import Path
from xml.etree import ElementTree as ET

rows = []
for m in re.finditer(rb"(?:[ -~]\x00){32,}", Path(sys.argv[1]).read_bytes()):
    text = m[0].decode("utf-16le")
    if not text.startswith("<UIControl ") or 'align="LinearHL"' not in text:
        continue
    try:
        root = ET.fromstring(text)
    except ET.ParseError:
        continue
    if root.get("align") != "Absolute" or len(root) < 2 or root[-1].tag != "UILabel":
        continue
    if root[-2].get("align") == "LinearHL" and len(root[-2].findall("UIButton")) == 3:
        rows.append(text)
assert len(rows) == 1
Path(sys.argv[2]).write_bytes(rows[0].encode("ascii"))

# This test owns no icon pack. Keep all original nodes, position, size, name,
# enabled state and theme groups. Use the library's default button visuals.
if len(sys.argv) > 3:
    markup, count = re.subn(r' style="[^"]+"', "", rows[0])
    assert count == 3
    Path(sys.argv[3]).write_bytes(markup.encode("ascii"))
