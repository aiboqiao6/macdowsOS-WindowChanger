"""Extract DuiLib dialog title structure and command names, without application resources."""
import argparse
from pathlib import Path
import xml.etree.ElementTree as ET


def layout(element):
    keep = {"name", "width", "height", "minwidth", "minheight", "maxwidth", "maxheight",
            "padding", "inset", "pos", "textpadding", "childalign", "childpadding", "align", "valign", "float",
            "visible", "enabled", "mouse", "keyboard", "autocalcwidth", "autocalcheight", "toupper"}
    attrs = {k: v for k, v in element.attrib.items() if k.lower() in keep}
    empty_placeholder = (element.tag == "Label" and element.get("visible") == "false" and
                         not element.get("text") and not element.get("textid"))
    if element.tag in ("Text", "Label") and not empty_placeholder:
        attrs["text"] = "Title"
    return attrs


def add(parent, item):
    if item.tag not in ("HorizontalLayout", "VerticalLayout", "Control", "Text", "Label", "Button"):
        raise ValueError("Unexpected element in dialog title")
    target = ET.SubElement(parent, item.tag, layout(item))
    for child in item:
        add(target, child)


def extract(source):
    root = ET.parse(source).getroot()
    horizontal = root.find("HorizontalLayout")
    # Some hosts declare title ownership in code. Keep the missing caption
    # and size declarations intact, including when only a view is supplied.
    if not root.get("caption", "").strip("0, "):
        from scan import alternate_headers, undeclared_title
        hint = undeclared_title(root)
        if not hint:
            raise ValueError("Expected one full column and a horizontal row with a trailing button")
        skin, row = hint
        window = ET.Element("Window", {k: root.attrib[k] for k in ("size", "caption") if k in root.attrib})
        outer = ET.SubElement(window, skin.tag, layout(skin))
        page = ET.SubElement(outer, skin[0].tag, layout(skin[0]))
        if skin[0][0] is not row:
            headers = dict(alternate_headers(skin[0], row))
            for parent, original in ((outer, skin), (page, skin[0])):
                for sibling in original[1:]:
                    state = ET.SubElement(parent, sibling.tag, layout(sibling))
                    if sibling in headers:
                        add(state, headers[sibling])
                        ET.SubElement(state, "Edit", text="alternate")
            column = ET.Element(skin[0][0].tag, layout(skin[0][0]))
            page.insert(0, column)
            page = column
        add(page, row)
        ET.SubElement(page, "Edit", name="editor", text="preserve")
        return window
    if horizontal is not None and len(horizontal) == 2 and all(p.tag == "VerticalLayout" for p in horizontal):
        window = ET.Element("Window", {key: root.attrib[key] for key in ("size", "caption")})
        pages = ET.SubElement(window, horizontal.tag, layout(horizontal))
        for i, page in enumerate(horizontal):
            if len(page) < 2:
                raise ValueError("Expected two complete pages")
            column = ET.SubElement(pages, page.tag, layout(page))
            header = page[0]
            target = column
            if header.tag == "VerticalLayout" and len(header) > 1:
                target = ET.SubElement(column, header.tag, layout(header))
                header = header[0]
            if header.tag != "HorizontalLayout" or len(header) != 2:
                raise ValueError("Expected a caption and an action group")
            add(target, header)
            if target is not column:
                ET.SubElement(target, "Control")
            ET.SubElement(column, "Edit", name=f"editor{i}", text=f"page{i}")
        return window
    outer = root.find("VerticalLayout")
    if outer is not None and len(outer) >= 2 and outer[0].tag == "TabLayout" and outer[1].tag == "HorizontalLayout":
        window = ET.Element("Window", {key: root.attrib[key] for key in ("size", "caption")})
        body = ET.SubElement(window, outer.tag, layout(outer))
        tabs = ET.SubElement(body, outer[0].tag, layout(outer[0]))
        for i, page in enumerate(outer[0]):
            if page.tag != "VerticalLayout" or len(page) < 2 or page[0].tag != "HorizontalLayout":
                raise ValueError("Expected a notification page with a header")
            attrs = layout(page)
            if "bordersize" in page.attrib:
                attrs["bordersize"] = page.attrib["bordersize"]
            column = ET.SubElement(tabs, page.tag, attrs)
            add(column, page[0])
            ET.SubElement(column, "Edit", name=f"editor{i}", text=f"page{i}")
        footer = ET.SubElement(body, outer[1].tag, layout(outer[1]))
        for item in outer[1]:
            if item.tag not in ("Option", "HorizontalLayout") or len(item):
                raise ValueError("Unexpected footer action")
            ET.SubElement(footer, item.tag, layout(item))
        for tip in list(outer)[2:]:
            if tip.tag != "Button" or tip.get("float") != "true":
                raise ValueError("Unexpected floating action")
            add(body, tip)
        return window
    if outer is not None and len(outer) > 1 and all(page.tag == "VerticalLayout" for page in outer):
        # Keep duplicate command names and the declared page visibility.
        window = ET.Element("Window", {key: root.attrib[key] for key in ("size", "caption")})
        body = ET.SubElement(window, outer.tag, layout(outer))
        for i, page in enumerate(outer):
            if len(page) < 2 or page[0].tag != "HorizontalLayout":
                raise ValueError("Unexpected page header")
            target = ET.SubElement(body, page.tag, layout(page))
            header = page[0]
            if (len(header) == 1 and header[0].tag == "VerticalLayout" and len(header[0]) > 1 and
                    header[0][0].tag == "HorizontalLayout"):
                # Keep the real header wrapper, omitting non-title text and images.
                wrapper = ET.SubElement(target, header.tag, layout(header))
                column = ET.SubElement(wrapper, header[0].tag, layout(header[0]))
                add(column, header[0][0])
                ET.SubElement(column, "Control")
            else:
                add(target, header)
            ET.SubElement(target, "Edit", name=f"editor{i}", text=f"page{i}")
        return window
    if outer is not None and len(outer) >= 2 and outer[0].tag == "HorizontalLayout":
        window = ET.Element("Window", {key: root.attrib[key] for key in ("size", "caption")})
        body = ET.SubElement(window, outer.tag, layout(outer))

        add(body, outer[0])
        ET.SubElement(body, "Edit", name="editor", text="preserve")
        return window
    floating_hint = (outer is not None and len(outer) == 2 and outer[1].tag == "Label" and
                     outer[1].get("float") == "true")
    if outer is None or (len(outer) != 1 and not floating_hint) or outer[0].tag != "VerticalLayout" or len(outer[0]) < 2:
        raise ValueError("Expected one dialog content column with a body")
    page = outer[0]
    row = page[0]
    items = tuple(child.tag for child in row)
    if (row.tag, items) not in {
        ("VerticalLayout", ("Button",)),
        ("HorizontalLayout", ("Control", "Button")),
        ("HorizontalLayout", ("Label", "Button")),
        ("HorizontalLayout", ("Text", "Button")),
        ("HorizontalLayout", ("Label", "Control", "Button")),
        ("HorizontalLayout", ("Text", "Control", "Button")),
    } or not row[-1].get("name"):
        raise ValueError("Unsupported original title")
    window = ET.Element("Window", {key: root.attrib[key] for key in ("size", "caption")})
    skin = ET.SubElement(window, outer.tag, layout(outer))
    body = ET.SubElement(skin, page.tag, layout(page))
    if floating_hint:
        ET.SubElement(skin, outer[1].tag, layout(outer[1]))
    title = ET.SubElement(body, row.tag, layout(row))
    for element in row:
        ET.SubElement(title, element.tag, layout(element))
    ET.SubElement(body, "Edit", name="editor", text="preserve")
    return window


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    args.output.write_text(ET.tostring(extract(args.source), encoding="unicode"), encoding="utf-8")
