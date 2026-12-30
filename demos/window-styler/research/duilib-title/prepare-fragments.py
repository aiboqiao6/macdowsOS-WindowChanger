"""Stage two matching DuiLib XML titles, keeping the host slot and fragment separate."""
import argparse
import json
from pathlib import Path
import xml.etree.ElementTree as ET


def read_pair(file):
    window = ET.parse(file).getroot()
    slot = window.find("VerticalLayout/HorizontalLayout")
    if slot is None or len(slot) != 1 or not slot.get("height") or not window.get("caption"):
        raise ValueError("Expected a dedicated horizontal title slot")
    child = slot[0]
    if child.attrib or len(child) or not child.tag.isidentifier():
        raise ValueError("Expected a single fragment reference")
    fragment = ET.parse(file.with_name(child.tag + ".xml")).getroot()
    if fragment.tag != "Window" or len(fragment) != 1 or fragment[0].tag != "HorizontalLayout":
        raise ValueError("Expected an external horizontal layout")
    for element in fragment.iter():
        for key in list(element.attrib):
            if key.lower().endswith("image") or key.lower() in ("font", "textid", "tooltipid"):
                del element.attrib[key]
    child.tag = "ExternalTitle"
    host = ET.Element("Window", {key: window.attrib[key] for key in ("size", "caption")})
    root = ET.SubElement(host, "VerticalLayout")
    root.append(slot)
    ET.SubElement(root, "Edit", name="editor", text="preserve")
    return ET.tostring(host, encoding="unicode"), ET.tostring(fragment, encoding="unicode")


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("directory", type=Path)
    parser.add_argument("sources", type=Path, nargs=2)
    args = parser.parse_args()
    args.directory.mkdir(parents=True, exist_ok=True)
    pair = [read_pair(f) for f in args.sources]
    if ET.canonicalize(pair[0][0], strip_text=True) != ET.canonicalize(pair[1][0], strip_text=True):
        raise ValueError("The two skins must share the same host slot")
    for name, xml in zip(("slot", "navigation", "compact"), (pair[0][0], pair[0][1], pair[1][1])):
        (args.directory / (name + ".xml")).write_text(xml, encoding="utf-8")
    print(json.dumps({"sources": [str(f) for f in args.sources],
                      "fragments": [len(list(ET.fromstring(s).iter())) for _, s in pair]}))
