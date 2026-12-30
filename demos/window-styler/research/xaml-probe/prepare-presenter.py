"""Keep the installed version's public grid layout and remove app-only styles.

Use the two XAML sources from the matching release. Only the independent test
host loads the result. Never change an application or its resource index.
"""
import argparse
from hashlib import sha1
from pathlib import Path
import xml.etree.ElementTree as ET

ns = "http://schemas.microsoft.com/winfx/2006/xaml/presentation"
x = "{http://schemas.microsoft.com/winfx/2006/xaml}"
ET.register_namespace("", ns)
ET.register_namespace("x", x[1:-1])
parser = argparse.ArgumentParser()
parser.add_argument("source", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()


def read(name):
    data = (args.source / name).read_bytes()
    print(name, sha1(f"blob {len(data)}\0".encode() + data).hexdigest())
    return ET.fromstring(data)


row = read("TitlebarControl.xaml")
panel = read("MinMaxCloseControl.xaml")
if [child.tag.split("}")[-1] for child in row] != [
    "Grid.ColumnDefinitions", "ContentPresenter", "Border", "MinMaxCloseControl", "Border"
] or panel.tag != f"{{{ns}}}StackPanel":
    raise ValueError("Unexpected layout")
height = next(e.text for e in panel.iter() if e.get(x + "Key") == "CaptionButtonHeightWindowed")
for element in (row, panel):
    for key in list(element.attrib):
        if key != x + "Name" and (key.startswith("{") or key == "SizeChanged"):
            del element.attrib[key]
panel.attrib.update(row[3].attrib)
row[3] = panel
row[2].attrib.pop("DoubleTapped")
row[4].attrib.pop("Background")
buttons = [child for child in panel if child.tag == f"{{{ns}}}Button"]
if len(buttons) != 3 or any("Click" not in b.attrib for b in buttons):
    raise ValueError("Expected three click-driven caption buttons")
panel[:] = buttons
for button in buttons:
    button[:] = []
    button.set("Height", height)
    button.set("AutomationProperties.Name", button.get(x + "Name"))
    for key in ("Style", "Click", x + "Uid", "AutomationProperties.AccessibilityView"):
        button.attrib.pop(key, None)
ET.indent(row)
args.output.write_bytes(ET.tostring(row, encoding="utf-8"))

