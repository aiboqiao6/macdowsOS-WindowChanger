"""Inspect TPF0 form structure as inert data. No control creation or application launch.

Value tags follow System.Classes.TValueType. Only enum values and component
kinds needed to describe the title are retained. The optional panel inventory
includes design widths, drag ownership, clicks and single-symbol command hints.
Event names, binary properties and caption text are not retained.
"""
import argparse
import hashlib
import json
import runpy
from collections import Counter
from pathlib import Path


class Form:
    FIXED = {0:0, 2:1, 3:2, 4:4, 5:10, 8:0, 9:0, 13:0, 15:4, 16:8, 17:8, 19:8, 21:8}

    def __init__(self, raw):
        if raw[:4] != b"TPF0":
            raise ValueError("signature")
        self.buf, self.pos, self.budget = memoryview(raw), 4, 300000
        self.hints = {}
        self.parts = Counter()
        self.layout = []

    def take(self, n):
        start = self.pos
        self.pos += n
        if self.pos > len(self.buf):
            raise ValueError("truncated")
        return self.buf[start:self.pos]

    def peek(self):
        if self.pos >= len(self.buf):
            raise ValueError("missing terminator")
        return self.buf[self.pos]

    def short(self):
        return bytes(self.take(self.take(1)[0])).decode("ascii", errors="replace")

    def check(self, depth):
        self.budget -= 1
        if self.budget < 0 or depth > 80:
            raise ValueError("resource limit")

    def value(self, depth, symbol=False, width=False):
        self.check(depth)
        kind = self.take(1)[0]
        if kind in self.FIXED:
            raw = self.take(self.FIXED[kind])
            if width and kind in (2, 3, 4):
                return int.from_bytes(raw, "little", signed=True)
            return kind == 9 if kind in (8, 9) else None
        if kind in (6, 7):
            data = self.short()
            if symbol:
                return {"X": "cross", "_": "underscore"}.get(data)
            return data if kind == 7 else None
        if kind in (10, 12, 18, 20):
            length = int.from_bytes(self.take(4), "little")
            self.take(length * (2 if kind == 18 else 1))
        elif kind == 11:
            values = []
            while self.peek():
                self.check(depth)
                values.append(self.short())
            self.take(1)
            return sorted(values)
        elif kind == 1:
            while self.peek():
                self.value(depth + 1)
            self.take(1)
        elif kind == 14:
            while self.peek():
                self.check(depth)
                if self.peek() in (2, 3, 4):
                    self.value(depth + 1)
                if self.take(1)[0] != 1:
                    raise ValueError("collection element")
                self.properties(depth + 1)
            self.take(1)
        else:
            raise ValueError(f"unknown value type {kind}")

    def properties(self, depth, root=False, item=None):
        while self.peek():
            name = self.short()
            drag_child = (item is not None and item["parent"] is not None and
                          self.layout[item["parent"]]["component"].lower().endswith("dragbar"))
            width = item is not None and name in {"Width", "ClientWidth", "BorderWidth", "BevelWidth"}
            value = self.value(depth, symbol=drag_child and name == "Caption", width=width)
            if width and type(value) is int:
                item[name] = value
            if drag_child and name == "Caption" and value:
                item["symbolHint"] = value
            if drag_child and name == "OnClick":
                item["clickDeclared"] = bool(value)
            if item is not None and name == "DraggedControl" and value == "Owner":
                item["dragsOwner"] = True
            if item is not None and name in {"Align", "Visible", "AutoSize", "Kind", "Style", "DragKind"}:
                if isinstance(value, (str, bool)):
                    item[name] = value
            if root and name in {"BorderStyle", "BorderIcons", "FormStyle", "CustomTitleBar.Enabled",
                                "CustomTitleBar.SystemButtons", "CustomTitleBar.ShowCaption",
                                "CustomTitleBar.ShowIcon", "GlassFrame.Enabled"}:
                self.hints[name] = value
        self.take(1)

    def component(self, depth=0, owner=None):
        self.check(depth)
        flags = 0
        if self.peek() & 0xf0 == 0xf0:
            flags = self.take(1)[0] & 0x0f
            if flags & 2:
                self.value(depth + 1)
        kind = self.short()
        self.short()  # component name
        if not kind:
            raise ValueError("empty component class")
        if not depth:
            self.hints["inherited"] = bool(flags & 1)
            self.hints["rootClass"] = kind
        if "titlebar" in kind.lower() or "captionbar" in kind.lower():
            self.parts[kind] += 1
        item = dict(component=kind, parent=owner)
        index = len(self.layout)
        self.layout.append(item)
        self.properties(depth + 1, root=not depth, item=item)
        while self.peek():
            self.component(depth + 1, index)
        self.take(1)

    def describe(self):
        self.component()
        if any(self.buf[self.pos:]):
            raise ValueError("trailing data")
        kind = self.hints.get("BorderStyle", "unspecified")
        if self.hints.get("CustomTitleBar.Enabled") or self.parts:
            kind = "custom-title"
        elif self.hints.get("FormStyle") == "fsMDIChild":
            kind = "mdi-child"
        return dict(kind=kind, properties=self.hints, titleComponents=dict(self.parts))


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", type=Path)
    parser.add_argument("--panels", action="store_true", help="Review borderless and tool form layouts only")
    args = parser.parse_args()
    folder = args.folder
    inventory = json.loads((folder / "title-resources.json").read_text(encoding="utf-8-sig"))
    groups, errors = {}, []
    paths = inventory["groups"]["streamed-form"]

    if args.panels:
        prior = json.loads((folder / "vcl-titles.json").read_text(encoding="utf-8"))
        pending = {key: value for key, value in prior["templates"].items()
                   if value["kind"] in {"bsNone", "bsToolWindow", "bsSizeToolWin"}}
        paths = sorted({path for value in pending.values() for path in value["sources"]})

    def consume(path, raw):
        digest = hashlib.sha256(raw).hexdigest()
        if args.panels and digest not in pending:
            return
        if digest not in groups:
            form = Form(raw)
            groups[digest] = dict(**form.describe(), sources=[], verified=False)
            if args.panels:
                groups[digest]["layout"] = form.layout
        groups[digest]["sources"].append(str(path))

    inspect = runpy.run_path(str(Path(__file__).with_name("read-title-resources.py")))["reader"](consume)
    for path in paths:
        status = inspect(Path(path))
        if "error" in status or status.get("warnings"):
            errors.append(dict(path=path, details=status))
    summary = dict(entries=len(paths), forms=sum(len(r["sources"]) for r in groups.values()),
                   distinct=len(groups), byKind=dict(Counter(r["kind"] for r in groups.values())),
                   entriesWithErrors=len(errors))
    report = dict(inventoryTime=inventory["inventoryTime"], summary=summary,
                  note="Static resource evidence only. Missing properties can be inherited, defaulted or supplied at runtime.",
                  templates=groups, errors=errors)
    if args.panels:
        report["missing"] = sorted(pending.keys() - groups.keys())
        summary["nodes"] = sum(len(item["layout"]) for item in groups.values())
    (folder / ("vcl-panels.json" if args.panels else "vcl-titles.json")).write_text(json.dumps(report, ensure_ascii=False, indent=2)+"\n", encoding="utf-8")
    print(json.dumps(summary))


if __name__ == "__main__":
    main()
