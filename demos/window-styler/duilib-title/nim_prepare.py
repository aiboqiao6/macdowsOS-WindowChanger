"""Mark existing NIM Duilib caption classes in a private UTF-8 skin copy."""
import argparse
from pathlib import Path
from xml.etree import ElementTree as ET
from xml.parsers import expat


def _roles(window):
    if window.tag != "Window" or len(window) != 1:
        raise ValueError("Expected one root control")
    column = window.find("VBox")
    shared = column is None
    if shared:
        root = window[0]
        if (root.tag != "Box" or len(root) != 2 or root[0].tag != "Box" or
                not len(root[0]) or root[0][0].tag != "VBox" or
                root[1].tag != "VBox" or root[1].get("mouse") != "false"):
            raise ValueError("Unknown title container")
        column = root[0][0]
    if len(column) < 2 or column[0].tag != "HBox":
        raise ValueError("Missing first horizontal row")
    row = column[0]
    height = row.get("height", "")
    if (not height.isdecimal() or int(height) <= 0 or row.get("width", "stretch") != "stretch" or
            window.get("caption") != "0,0,0," + height):
        raise ValueError("Row does not match the declared caption")
    roles = {row: "CaptionHBox"}
    if shared:
        if ([c.tag for c in row] != ["Label", "Label", "Control", "HBox", "Button", "Box", "Button"]
                or [c.tag for c in row[5]] != ["Button", "Button"]):
            raise ValueError("Unknown shared zoom row")
        roles[row[5]] = "CaptionZoomSlot"
        commands = [row[6], row[4], row[5][0], row[5][1]]
    else:
        if [c.tag for c in row] != ["Control", "Button"]:
            raise ValueError("Unknown single close row")
        commands = [row[1]]
    names = ("closebtn", "minbtn", "maxbtn", "restorebtn")
    for button, name in zip(commands, names):
        if (button.get("name") != name or len(button) or
                sum(c.get("name") == name for c in window.iter()) != 1):
            raise ValueError("Missing or ambiguous window command: " + name)
        roles[button] = "CaptionCommand"
    return roles


def parse_skin(source):
    # Keep byte offsets from the parser. Do not serialize the tree back out:
    # comments, CDATA, whitespace and host-specific attributes must survive.
    if b"\0" in source:
        raise ValueError("Expected a UTF-8 skin")
    source.decode("utf-8-sig")
    parser = expat.ParserCreate("UTF-8")
    tree = ET.TreeBuilder()
    positions, ends = {}, {}

    def start(tag, attrs):
        positions[tree.start(tag, attrs)] = [parser.CurrentByteIndex + 1]

    def end(tag):
        node = tree.end(tag)
        offset = parser.CurrentByteIndex
        # An empty element's end callback points past its own "/>".
        if source.startswith(b"</" + tag.encode(), offset):
            positions[node].append(offset + 2)
            offset = source.index(b">", offset) + 1
        ends[node] = offset

    def reject(*_):
        raise ValueError("Unsupported XML declaration or document type")

    def declaration(version, encoding, standalone):
        if encoding and encoding.lower() != "utf-8":
            reject()

    parser.StartDoctypeDeclHandler = reject
    parser.XmlDeclHandler = declaration
    parser.StartElementHandler = start
    parser.EndElementHandler = end
    parser.Parse(source, True)
    return _roles(tree.close()), positions, ends


def prepare(source):
    roles, positions, _ = parse_skin(source)
    edits = [(index, node.tag.encode(), new.encode()) for node, new in roles.items()
             for index in positions[node]]
    result = bytearray(source)
    for index, old, new in sorted(edits, reverse=True):
        result[index:index + len(old)] = new
    ET.fromstring(result)
    return bytes(result)


def main():
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument("source", type=Path)
    cli.add_argument("output", type=Path)
    args = cli.parse_args()
    try:
        data = prepare(args.source.read_bytes())
        with args.output.open("xb") as stream:
            stream.write(data)
    except (ValueError, OSError, ET.ParseError, expat.ExpatError) as error:
        cli.error(str(error))


if __name__ == "__main__":
    main()
