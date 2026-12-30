"""Read Win32 dialog and streamed form evidence from local GUI entries as data."""
import argparse
import ctypes as ct
import json
import struct
from collections import Counter, defaultdict
from pathlib import Path


DIALOG, RCDATA = 5, 10
CHILD, CAPTION, SYSTEM_MENU = 0x40000000, 0x00C00000, 0x00080000
MIN_BOX, MAX_BOX, DS_CONTROL = 0x00020000, 0x00010000, 0x0400


def dialog_header(raw, length):
    # A directory entry alone is not evidence of a readable DLGTEMPLATE.
    # Only the fixed header is needed to reject impossible item counts.
    extended = raw.startswith(b"\x01\x00\xff\xff")
    offset = 26 if extended else 18
    if min(len(raw), length) < offset:
        raise ValueError("truncated dialog header")
    if extended:
        ex, style, count = struct.unpack_from("<IIH", raw, 8)
    else:
        style, ex, count = struct.unpack_from("<IIH", raw)
    minimum = offset + 6 + count * (30 if extended else 24)
    if minimum > length:
        raise ValueError(f"dialog declares {count} items requiring at least {minimum} bytes, got {length}")
    return extended, style, ex, count, offset


def dialog_kind(raw, length=None):
    # Both header forms put styles before the control array. No dialog title,
    # text, positions or dimensions are collected.
    _, style, _, _, _ = dialog_header(raw, len(raw) if length is None else length)
    if style & (CHILD | DS_CONTROL):
        return "embedded-page"
    if style & CAPTION != CAPTION:
        return "no-caption"
    if not style & SYSTEM_MENU:
        return "caption-without-system-menu"
    flags = ["system-caption"]
    if style & MIN_BOX:
        flags.append("min")
    if style & MAX_BOX:
        flags.append("max")
    return "+".join(flags)


def reader(on_form=None, on_dialog=None):
    # Load only image resources as data. Do not run initialization code.
    api = ct.WinDLL("kernel32", use_last_error=True)
    ptr, number = ct.c_void_p, ct.c_uint32
    visitor = ct.WINFUNCTYPE(ct.c_int, ptr, ptr, ptr, ct.c_ssize_t)

    def bind(name, result, *types):
        fn = getattr(api, name)
        fn.argtypes = types
        fn.restype = result
        return fn

    load = bind("LoadLibraryExW", ptr, ct.c_wchar_p, ptr, number)
    free = bind("FreeLibrary", ct.c_int, ptr)
    names = bind("EnumResourceNamesW", ct.c_int, ptr, ptr, visitor, ct.c_ssize_t)
    find = bind("FindResourceW", ptr, ptr, ptr, ptr)
    size = bind("SizeofResource", number, ptr, ptr)
    read = bind("LoadResource", ptr, ptr, ptr)
    lock = bind("LockResource", ptr, ptr)

    def inspect(path):
        if not path.is_absolute() or path.drive.startswith("\\\\") or not path.is_file():
            return {"error": "missing-or-nonlocal"}
        module = load(str(path), None, 0x02 | 0x20)
        if not module:
            return {"error": ct.get_last_error()}
        counts = Counter()
        errors = []
        skipped = Counter()

        @visitor
        def visit(handle, kind, name, _):
            resource = find(handle, name, kind)
            length = size(handle, resource) if resource else 0
            data = read(handle, resource) if length else None
            base = lock(data) if data else None
            if not base:
                errors.append("unreadable-resource")
                return 1
            raw = ct.string_at(base, min(length, 26))
            if kind == DIALOG:
                # Some images retain zero-filled directory entries. A style
                # of zero is legal, so check the entire payload, in chunks.
                if not any(raw) and all(not ct.string_at(base + pos, min(65536, length - pos)).strip(b"\0")
                                        for pos in range(len(raw), length, 65536)):
                    skipped["zeroFilledDialogs"] += 1
                    return 1
                try:
                    frame = dialog_kind(raw, length)
                except ValueError as exc:
                    errors.append(str(exc))
                    return 1
                if on_dialog is not None:
                    if length > 16 * 1024 * 1024:
                        errors.append("dialog-size-limit")
                        return 1
                    else:
                        try:
                            on_dialog(path, ct.string_at(base, length))
                        except (ValueError, struct.error) as exc:
                            errors.append(str(exc))
                            return 1
                counts[frame] += 1
            elif raw.startswith(b"TPF0"):
                counts["streamed-form"] += 1
                if on_form is not None:
                    if length > 16 * 1024 * 1024:
                        errors.append("form-size-limit")
                    else:
                        try:
                            on_form(path, ct.string_at(base, length))
                        except (ValueError, struct.error, RecursionError) as exc:
                            errors.append(str(exc))
            return 1

        try:
            for kind in (DIALOG, RCDATA):
                ct.set_last_error(0)
                if not names(module, kind, visit, 0):
                    code = ct.get_last_error()
                    if code not in (0, 1812, 1813, 1814, 1815):
                        errors.append(code)
        finally:
            free(module)
        return {"templates": dict(sorted(counts.items())), "warnings": errors, **skipped}
    return inspect


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("folder", type=Path)
    args = parser.parse_args()
    inventory = json.loads((args.folder / "review-groups.json").read_text(encoding="utf-8-sig"))
    inspect = reader()
    groups = defaultdict(list)
    rows, unknown = [], []
    for entry in inventory["records"]:
        if entry["subsystem"] != "WindowsGui":
            continue
        path = entry["path"]
        item = inspect(Path(path))
        kinds = item.get("templates", {})
        for kind in kinds:
            groups[kind].append(path)
        status = "no-dialog-evidence"
        if "error" in item or (item.get("warnings") and not kinds):
            status = "unreadable"
        elif any(k.startswith("system-caption") for k in kinds):
            status = "native-caption-template"
        elif "streamed-form" in kinds:
            status = "streamed-form"
        elif kinds:
            status = "page-or-other-dialog"
        if entry["evidence"] == "unclassified":
            unknown.append(status)
        rows.append(dict(path=path, source=entry["evidence"], status=status, verified=False, **item))
    summary = dict(gui=len(rows), previouslyUnknown=dict(Counter(unknown)),
                   byTemplate={k:len(v) for k,v in sorted(groups.items())})
    report = dict(inventoryTime=inventory["capturedAt"], summary=summary,
                  note="Template styles only. A program may alter these before showing, load other components or never use them. No runtime coverage inferred.",
                  groups=groups, records=rows)
    (args.folder / "title-resources.json").write_text(
        json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(summary))


if __name__ == "__main__":
    main()
