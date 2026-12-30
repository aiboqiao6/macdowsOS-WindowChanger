"""Inspect selected XBF 2.1 title candidates with the installed Windows SDK.

Uses the SDK's in-memory Dump API as in Microsoft's DumpXbf/XBFReader2.cs.
Never instantiate app XAML, load app assemblies, or modify resource files.
"""
from ctypes import (WinDLL, c_int, c_long, c_uint, c_ulonglong, c_void_p, POINTER,
                    byref, create_string_buffer, sizeof)
from pathlib import Path
import codecs
import hashlib
import json
import os
import re
import runpy

tables = runpy.run_path(str(Path(__file__).with_name("read-xaml-titles.py")))
sdk = (Path(os.environ["ProgramFiles(x86)"]) / "Windows Kits/10/bin/10.0.26100.0"
       / "XamlCompiler/x64/genxbf.dll")


def function(library, name, result, *arguments):
    fn = getattr(library, name)
    fn.argtypes = arguments
    fn.restype = result
    return fn


def check(hr):
    if hr < 0:
        raise OSError(f"SDK stream error 0x{hr & 0xffffffff:08x}")


def decoded_lines(read, output, remaining):
    # The compiler materializes its own stream. Avoid a second copy of a large
    # dictionary and avoid splitting UTF-16 surrogate pairs across reads.
    buffer = create_string_buffer(64 * 1024)
    decoder = codecs.getincrementaldecoder("utf-16-le")()
    pending = ""
    while remaining:
        count = min(remaining, len(buffer))
        check(read(output, buffer, count))
        remaining -= count
        chunk = decoder.decode(buffer.raw[:count], final=not remaining)
        lines = (pending + chunk).split("\n")
        pending = lines.pop()
        if len(pending) > 1 << 20:
            raise ValueError("oversized SDK line")
        for line in lines:
            yield line.rstrip("\r")
    if pending:
        yield pending.rstrip("\r")


def dump(payload, compiler=sdk, *, large=False):
    if sizeof(c_void_p) != 8:
        raise RuntimeError("Run with 64-bit Python")
    shell = WinDLL("shlwapi.dll", winmode=0x800)
    generate = function(WinDLL(str(compiler)), "Dump", c_long, c_void_p, c_void_p, c_int, POINTER(c_int))
    stream = function(shell, "SHCreateMemStream", c_void_p, c_void_p, c_uint)
    release = function(shell, "IUnknown_AtomicRelease", None, POINTER(c_void_p))
    size = function(shell, "IStream_Size", c_long, c_void_p, POINTER(c_ulonglong))
    reset = function(shell, "IStream_Reset", c_long, c_void_p)
    read = function(shell, "IStream_Read", c_long, c_void_p, c_void_p, c_uint)
    source, output = stream(payload, len(payload)), stream(None, 0)
    try:
        if not source or not output:
            raise MemoryError()
        code = c_int()
        check(generate(source, output, 0, byref(code)))
        length = c_ulonglong()
        check(size(output, byref(length)))
        limit = (48 if large else 12) << 20
        if code.value or not 0 < length.value <= limit:
            raise ValueError(f"unavailable SDK layout, status {code.value}, bytes {length.value}")
        check(reset(output))
        if large:
            return layout(decoded_lines(read, output, length.value))
        buffer = create_string_buffer(length.value)
        check(read(output, buffer, length.value))
        return buffer.raw
    finally:
        if output:
            release(byref(c_void_p(output)))
        if source:
            release(byref(c_void_p(source)))


def candidate(entry, digest):
    for source in entry["sources"]:
        path = Path(source["file"])
        if (not path.is_absolute() or path.drive.startswith("\\\\") or
                path.suffix.lower() not in {".xbf", ".pri"} or
                not 0 < path.stat().st_size <= tables["MAX_FILE"]):
            continue
        data = path.read_bytes()
        for marker in re.finditer(b"XBF\0", data):
            pos = marker.start()
            if tables["read_table"](data, pos)[1] == digest:
                metadata, nodes = tables["HEADER"].unpack_from(data, pos + 4)[:2]
                return data[pos:pos + 12 + metadata + nodes]
    raise ValueError(f"inventory resource changed: {digest}")

def layout(data, *, qualified=False):
    # Keep only type, name and layout properties. Each substream is an
    # independent scope, not a child of the previous template.
    creation = re.compile(r"(?:PushScope)?CreateTypeBeginInit \(type=([.\w]+)\)$")
    name = re.compile(r"SetName \(x:Name=([\w.]+)\)$")
    prop = re.compile(r"SetValueConstant \(property=.*\.(Row|Column|ColumnSpan|RowSpan|"
                      r"Width|Height|Margin|Padding|Orientation|HorizontalAlignment|VerticalAlignment)"
                      r", type=\w+, value=([\w.= ,\[\]-]+)\)$")
    records, stack = [], []
    stream = None
    lines = data.decode("utf-16-le").splitlines() if isinstance(data, bytes) else data
    for line in lines:
        if line.startswith("[Stream:"):
            stack.clear()
            stream = line.split("]")[0][8:]
            continue
        if not line.startswith("[Line="):
            continue
        text = line.partition("]")[2].lstrip()
        if text.startswith("PushScope"):
            stack.append(None)
        node = creation.fullmatch(text)
        if node:
            if not stack or stack[-1] is not None:
                raise ValueError("unrecognized creation scope")
            parent = next((v for v in reversed(stack) if v is not None), None)
            stack[-1] = len(records)
            records.append(dict(stream=stream, parent=parent, type=node[1] if qualified else node[1].split(".")[-1]))
        elif text.endswith("PopScope"):
            if not stack:
                raise ValueError("unrecognized end of scope")
            stack.pop()
        elif stack and stack[-1] is not None:
            target = records[stack[-1]]
            key, value = name.fullmatch(text), prop.fullmatch(text)
            if key:
                target["name"] = key[1]
            elif value:
                target[value[1]] = value[2]
    if not records:
        raise ValueError("no recognized controls")
    return records


def named_scopes(controls, identifiers):
    """Retain each relevant scope without mixing sibling templates in the dictionary."""
    names = set(identifiers)
    streams = {}
    for index, node in enumerate(controls):
        streams.setdefault(node["stream"], []).append(index)
    matches = []
    for stream, members in streams.items():
        selected = [i for i in members if controls[i].get("name") in names]
        if not selected:
            continue
        paths = []
        for index in selected:
            path = []
            while index is not None:
                node = controls[index]
                if node["stream"] != stream:
                    raise ValueError("name crosses a creation scope")
                path.append(node["type"] + ("." + node["name"] if "name" in node else ""))
                index = node["parent"]
            paths.append("/".join(reversed(path)))
        buttons = [controls[i].get("name") for i in members if controls[i]["type"] == "Button"]
        matches.append(dict(stream=stream, paths=paths, buttons=buttons))
    return dict(rootType=controls[0]["type"], nodes=len(controls), scopes=matches)


def main():
    import argparse
    import subprocess
    import sys
    cli = argparse.ArgumentParser()
    cli.add_argument("inventory", type=Path)
    cli.add_argument("--read", metavar="SHA256", help=argparse.SUPPRESS)
    cli.add_argument("--qualified", action="store_true", help=argparse.SUPPRESS)
    stages = cli.add_mutually_exclusive_group()
    stages.add_argument("--supplement", action="store_true",
                        help="Inspect the remaining identifiers once, omitting previous SDK attempts")
    stages.add_argument("--winui", action="store_true",
                        help="Use the pinned WinUI compiler for resources unsupported by the system SDK")
    stages.add_argument("--large", action="store_true",
                        help="Stream broad dictionaries omitted by the previous WinUI pass")
    args = cli.parse_args()
    source = json.loads((args.inventory / "xaml-titles.json").read_text(encoding="utf-8-sig"))
    compiler = sdk
    if args.winui or args.large:
        # Microsoft.WindowsAppSDK.WinUI 2.7.0 from NuGet, tools/x64/GenXbf.dll.
        compiler = Path(__file__).resolve().parents[1] / "out/winui3-sdk/xbf-tools/GenXbf.dll"
        if hashlib.sha256(compiler.read_bytes()).hexdigest() != (
                "961b7a63fede095cf716bbc4d544c45d42ed7ec736cd92e24d039fa19b61cf03"):
            raise ValueError("Unexpected WinUI compiler build")
    if args.read:
        payload = candidate(source["templates"][args.read], args.read)
        if args.large:
            print(json.dumps(named_scopes(dump(payload, compiler, large=True),
                                          source["templates"][args.read]["identifiers"])))
        else:
            print(json.dumps(layout(dump(payload, compiler), qualified=args.qualified)))
        return
    records, skipped = [], []
    primary = args.inventory / "xaml-structure.json"
    extra = args.inventory / "xaml-other-scopes.json"
    output = args.inventory / "xaml-winui-scopes.json" if args.winui else extra if args.supplement else primary
    def read_report(path, expected):
        prior = json.loads(path.read_text(encoding="utf-8-sig"))
        if prior["inventoryTime"] != source["inventoryTime"] or prior["sdk"] != str(expected):
            raise ValueError("source inventory or SDK does not match existing scopes")
        return prior

    pending = set(source["templates"])
    if args.winui:
        pending = {digest for report in (primary, extra) for digest in read_report(report, sdk)["skipped"]}
    if args.large:
        pending = set(read_report(args.inventory / "xaml-winui-scopes.json", compiler)["skipped"])
        output = args.inventory / "xaml-large-scopes.json"
    if args.supplement or args.winui or args.large:
        if args.supplement:
            first = read_report(primary, sdk)
            pending.difference_update(first["skipped"])
            pending.difference_update(r["sha256"] for r in first["records"])
        if output.is_file():
            prior = read_report(output, compiler)
            records, skipped = prior["records"], prior["skipped"]
            pending.difference_update(skipped)
            pending.difference_update(r["sha256"] for r in records)
    for digest, entry in source["templates"].items():
        if args.supplement or args.winui or args.large:
            if digest not in pending:
                continue
        elif not set(entry["hints"]).intersection({"title-grid", "named-title", "title-template-selector",
                                                   "custom-caption-group", "extended-grid-candidate"}):
            continue
        # The SDK can terminate its caller without an error code if a
        # dictionary uses unsupported markup. Treat empty output as unknown.
        worker = [sys.executable, __file__, str(args.inventory), "--read", digest]
        if args.winui:
            worker.append("--winui")
        if args.large:
            worker.append("--large")
        try:
            run = subprocess.run(worker, capture_output=True, timeout=12)
            controls = json.loads(run.stdout) if not run.returncode and run.stdout else None
        except (ValueError, subprocess.TimeoutExpired):
            controls = None
        if not controls:
            skipped.append(digest)
            continue
        if args.large:
            records.append(dict(sha256=digest, **controls))
        else:
            records.append(dict(sha256=digest, hints=entry["hints"], controls=controls))
    result = dict(inventoryTime=source["inventoryTime"], sdk=str(compiler),
                  note="Static SDK creation scopes only. Indices refer to controls in the same record. "
                       "No runtime role, rendered layout, window commands or actual caption ownership inferred.",
                  records=records, skipped=skipped)
    if args.large:
        result["note"] = ("Named paths and button peers within the same XBF creation stream only. "
                          "A dictionary identifier does not establish a window command.")
        result["summary"] = dict(resources=len(records), nodes=sum(r["nodes"] for r in records),
                                 scopes=sum(len(r["scopes"]) for r in records))
    output.write_text(json.dumps(result, indent=2) + "\n", encoding="utf8")
    print(f"Creation scopes read for {len(records)} resources, {len(skipped)} unavailable")


if __name__ == "__main__":
    main()
