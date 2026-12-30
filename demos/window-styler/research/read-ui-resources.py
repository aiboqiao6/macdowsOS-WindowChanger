"""Classify named Windows UI resources as data. No control text or pixel coordinates collected."""
import argparse
import ctypes as ct
import hashlib
import json
import re
import xml.etree.ElementTree as ET
from collections import Counter
from pathlib import Path

KINDS = {"UIFILE", "XUI", "STYLE_XML", "XML", "RIBBON", "RT_RIBBON_XML",
         "BCGP_RIBBON_XML", "RIBBON_XML", "AFX_DIALOG_LAYOUT"}
COMMANDS = re.compile(r"(?i)\b(?:titlebar|windowcontrols|captionbuttons?|minimizebutton|maximizebutton|"
                      r"restorebutton|closebutton|sysmenu|windowcaption|captionbar|closebtn|minbtn|maxbtn)\b")


def xui_structure(text):
    """Keep ancestry, component IDs and alignment only. Skip labels and geometry."""
    items, stack = [], []
    complete = True
    for line in text.splitlines():
        line = line.partition("#")[0].strip()
        if not line:
            continue
        if match := re.fullmatch(r"(\w+|\+)\s*:\s*(\w+)\s*\{", line):
            items.append(dict(parent=stack[-1] if stack else None, id=match[1], type=match[2]))
            stack.append(len(items) - 1)
        elif line == "}" and stack:
            stack.pop()
        elif stack and (match := re.fullmatch(r"Align\s*=\s*(TAL_\w+)", line)):
            items[stack[-1]]["align"] = match[1]
        elif not stack or not re.match(r"\w+\s*=", line):
            complete = False
    classes = sorted({item["type"] for item in items})
    complete = complete and not stack and sum(x["parent"] is None for x in items) == 1
    return dict(format="XUI", root=items[0]["type"] if items else None, classes=classes,
                markers=sorted(set(COMMANDS.findall(text))), complete=complete, controls=items)


# Read only short identifier fragments, never attempt to bind or execute
# binary resources. Neither token order nor co-occurrence implies ancestry.
BINARY_HINT = re.compile(r"(?i)title|caption|sysmenu|dragbar|(?:minimi[sz]e|maximi[sz]e|close|restore)|"
                         r"windowcontrols?|(?:min|max)btn|nonclient|systemmenu|windowbuttons?")
CONTEXT = re.compile(r"(?i)^(?:ribbon|offic[e]center(?:view)?|trustcenter|outspace|datagrid|"
                     r"wdctab|wdclistview|cmdqat|cmdtabhome|cmdgroupabout|cmdgroupaccounts|"
                     r"cmdcontextshape|cmdcontextselection|cmdqatredocommand|cmdqatundocommand|"
                     r"majoritems|standarditems|workbook|enablesinglelineribbon)$")


def binary_hints(raw, name):
    words = set()
    for pattern in (rb"[a-zA-Z_][a-zA-Z0-9_]{3,95}", rb"(?:[a-zA-Z_]\x00)(?:[a-zA-Z0-9_]\x00){3,95}"):
        for match in re.finditer(pattern, raw):
            token = match[0].replace(b"\0", b"").decode("ascii")
            if BINARY_HINT.search(token) or CONTEXT.fullmatch(token):
                words.add(token)
    return dict(format=name, identifiers=sorted(t for t in words if BINARY_HINT.search(t)),
                context=sorted(t for t in words if CONTEXT.fullmatch(t)))


def describe(kind, raw):
    if kind == "AFX_DIALOG_LAYOUT":
        return {"format": "AFX dialog layout"}
    if not raw.strip(b"\0"):
        return {"format": "empty or zero filled"}
    for signature, name in [(b"duib", "duib"), (b"\x02\x10NUB", "NUB")]:
        if raw.startswith(signature):
            return binary_hints(raw, name)
    if raw[9:14] == b"SCBin":
        return binary_hints(raw, "SCBin")
    try:
        encoding = "utf-16" if raw[:2] in (b"\xff\xfe", b"\xfe\xff") else "utf-8-sig"
        text = raw.decode(encoding).strip("\0 \r\n\t")
    except UnicodeError:
        return {"format": "other binary"}
    if kind == "XUI":
        return xui_structure(text)
    if not text.startswith("<") or "<!doctype" in text.lower() or "<!entity" in text.lower():
        return {"format": "other data"}
    try:
        root = ET.fromstring(text)
    except ET.ParseError:
        return {"format": "unparsed markup", "markers": sorted(set(COMMANDS.findall(text)))}
    hits = []
    stack = [(root, [])]
    while stack:
        element, parents = stack.pop()
        attrs = {key.lower(): value for key, value in element.attrib.items()}
        pos = attrs.get("layoutpos", "").lower()
        step = element.tag + ("/" + pos if pos in ("top", "bottom", "left", "right", "client") else "")
        chain = parents + [step]
        for source in (element.tag, attrs.get("name", ""), attrs.get("id", "")):
            for match in COMMANDS.finditer(source):
                hits.append({"marker": match.group(0), "ancestors": chain})
        if len(chain) < 80:
            stack.extend((child, chain) for child in element)
    return {"format": "markup", "root": root.tag, "hasCaptionAttribute": "caption" in root.attrib,
            "children": sorted({e.tag for e in root}), "matches": hits}


def resource_reader(kinds=KINDS):
    api = ct.WinDLL("kernel32", use_last_error=True)
    ptr, number = ct.c_void_p, ct.c_uint32
    visit_type = ct.WINFUNCTYPE(ct.c_int, ptr, ptr, ct.c_ssize_t)
    visit_name = ct.WINFUNCTYPE(ct.c_int, ptr, ptr, ptr, ct.c_ssize_t)

    def bind(name, result, *args):
        fn = getattr(api, name)
        fn.argtypes, fn.restype = args, result
        return fn

    load = bind("LoadLibraryExW", ptr, ct.c_wchar_p, ptr, number)
    free = bind("FreeLibrary", ct.c_int, ptr)
    list_types = bind("EnumResourceTypesW", ct.c_int, ptr, visit_type, ct.c_ssize_t)
    list_names = bind("EnumResourceNamesW", ct.c_int, ptr, ptr, visit_name, ct.c_ssize_t)
    find = bind("FindResourceW", ptr, ptr, ptr, ptr)
    size = bind("SizeofResource", number, ptr, ptr)
    read = bind("LoadResource", ptr, ptr, ptr)
    lock = bind("LockResource", ptr, ptr)

    def inspect(path, entries, errors):
        if not path.is_absolute() or path.drive.startswith("\\\\") or not path.is_file():
            errors.append([str(path), "missing or nonlocal"])
            return False
        # LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE
        module = load(str(path), None, 0x22)
        if not module:
            errors.append([str(path), ct.get_last_error()])
            return False

        @visit_name
        def visit(handle, category, name, _):
            try:
                kind = ct.wstring_at(category).upper()
                key = ct.wstring_at(name) if name and name > 65535 else str(name or 0)
                resource = find(handle, name, category)
                length = size(handle, resource) if resource else 0
                address = lock(read(handle, resource)) if 0 < length <= 16 * 1024 * 1024 else None
                if not address:
                    errors.append([str(path), kind, key, "unreadable or outside size limit", length])
                    return 1
                raw = ct.string_at(address, length)
                digest = hashlib.sha256(raw).hexdigest()
                identity = kind + "/" + digest
                if identity not in entries:
                    entries[identity] = dict(kind=kind, sha256=digest, length=length, sources=[],
                                             **describe(kind, raw))
                entries[identity]["sources"].append({"file": str(path), "resource": key})
            except Exception as error:
                errors.append([str(path), str(error)])
            return 1

        @visit_type
        def select(handle, kind, _):
            if kind and kind > 65535 and ct.wstring_at(kind).upper() in kinds:
                if not list_names(handle, kind, visit, 0):
                    errors.append([str(path), "names", ct.get_last_error()])
            return 1

        try:
            ct.set_last_error(0)
            if not list_types(module, select, 0) and ct.get_last_error() not in (0, 1812, 1813, 1814, 1815):
                errors.append([str(path), "types", ct.get_last_error()])
                return False
            return True
        finally:
            free(module)
    return inspect


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("inventory", type=Path)
    parser.add_argument("output", type=Path)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--binary-ui", action="store_true",
                      help="Follow only existing NUB, SCBin and duib sources in a named resource inventory")
    parser.add_argument("--library", action="append", type=Path, default=[],
                        help="Include a specific local UI library when following binary or XUI resources")
    mode.add_argument("--component-images", action="store_true",
                      help="Inspect the deduplicated GUI and companion image batch")
    mode.add_argument("--xui", action="store_true",
                        help="Inspect only XUI sources from an existing named resource inventory")
    args = parser.parse_args()
    data = json.loads(args.inventory.read_text(encoding="utf-8-sig"))
    if args.library and not (args.binary_ui or args.xui):
        parser.error("--library requires --binary-ui or --xui")
    if args.binary_ui:
        selected = {g["sha256"] for g in data["groups"] if g["format"] in {"NUB", "SCBin", "duib"}}
        paths = {Path(src["file"]) for g in data["groups"] if g["sha256"] in selected for src in g["sources"]}
        paths.update(args.library)
        kinds = {"UIFILE"}
    elif args.component_images:
        paths = {Path(r["path"]) for r in data["records"]}
        kinds = KINDS
    elif args.xui:
        paths = {Path(src["file"]) for g in data["groups"] if g["kind"] == "XUI" for src in g["sources"]}
        paths.update(args.library)
        kinds = {"XUI"}
    else:
        paths = {Path(r["path"]) for r in data["records"] if r["subsystem"] == "WindowsGui"}
        kinds = KINDS
    entries, errors = {}, []
    inspect = resource_reader(kinds)
    scanned = sum(inspect(p, entries, errors) for p in sorted(paths))
    groups = list(entries.values())
    sources = [src for group in groups for src in group["sources"]]
    summary = dict(paths=len(paths), scanned=scanned, matchedFiles=len({s["file"] for s in sources}),
                   resources=len(sources), groups=len(groups), formats=Counter(r["format"] for r in groups))
    if args.xui:
        previous = {g["sha256"] for g in data["groups"] if g["kind"] == "XUI"}
        summary["additionalRoots"] = Counter(g.get("root", "unknown") for g in groups
                                             if g["sha256"] not in previous)
        summary["complete"] = sum(1 for g in groups if g.get("complete"))
        summary["nodes"] = sum(len(g.get("controls", [])) for g in groups)
        summary["roots"] = Counter(g.get("root", "unknown") for g in groups)
    if args.binary_ui:
        summary["prior"] = len(selected)
        summary["missing"] = sorted(selected - {g["sha256"] for g in groups})
        summary["withHints"] = sum(bool(g.get("identifiers")) for g in groups)
        summary["extraLibraries"] = len(set(args.library))
    result = dict(inventoryTime=data["inventoryTime" if args.xui or args.binary_ui else "capturedAt"],
                  summary=summary, selectedTypes=sorted(kinds),
                  scope="Named image resources, default language. Binary signatures do not prove layouts. "
                        "No included files, runtime trees or window commands verified.",
                  errors=errors, groups=groups)
    if args.binary_ui or (args.xui and args.library):
        result["libraries"] = sorted(map(str, set(args.library)))
    if args.binary_ui:
        result["scope"] += " ASCII and UTF-16LE hints are not a decoded command table or a parent tree."
    args.output.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(summary, "errors", len(errors))


if __name__ == "__main__":
    main()
