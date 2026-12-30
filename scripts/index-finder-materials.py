"""Join Finder visual-effect setter calls to adjacent ARM64 immediates and SDK enum names."""
import argparse
import csv
from pathlib import Path
import re
import sys

ARCHS = ("arm64e", "arm64e.x1")
SETTERS = {"setMaterial:": "NSVisualEffectMaterial", "setBlendingMode:": "NSVisualEffectBlendingMode"}
INSTRUCTION = re.compile(r"^([0-9a-f]{16})\s+(\S+)\s+(.*)$", re.I)
IMMEDIATE = re.compile(r"^[wx]2,\s*#(0x[0-9a-f]+|\d+)$", re.I)
ZERO = re.compile(r"^[wx]2,\s*[wx]zr$", re.I)


def read_rows(path):
    with path.open(encoding="utf-8", newline="") as stream:
        return list(csv.DictReader(stream, delimiter="\t"))


def enum_names(path):
    names = {}
    next_value = {}
    for line in path.read_text(encoding="utf-8").splitlines():
        match = re.fullmatch(r"\s+(NSVisualEffect(?:Material|BlendingMode)\w+)\b(.*),", line)
        if not match:
            continue
        name, declaration = match.groups()
        prefix = next(key for key in SETTERS.values() if name.startswith(key))
        explicit = re.search(r"=\s*(\d+)\s*$", declaration)
        value = int(explicit[1]) if explicit else next_value.get(prefix, 0)
        names[prefix, value] = name[len(prefix):]
        next_value[prefix] = value + 1
    return names


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("report_directory", type=Path)
    parser.add_argument("sdk_enums", type=Path)
    args = parser.parse_args()
    report = args.report_directory
    names = enum_names(args.sdk_enums)
    sites = {}
    for arch in ARCHS:
        table = report / "function-map"
        methods = {row["address"]: row["objc_methods"] for row in read_rows(table / f"{arch}.tsv")}
        calls = read_rows(table / f"{arch}-objc-stub-calls.tsv")
        functions = {row["preceding_function_start"] for row in calls if row["selector"] == "setMaterial:"}
        for call in calls:
            function = call["preceding_function_start"]
            if function in functions and call["selector"] in SETTERS:
                sites[int(call["otool_line"])] = (arch, call, methods.get(function, ""))

    writer = csv.writer(sys.stdout, delimiter="\t", lineterminator="\n")
    writer.writerow(("slice", "method", "function_start", "call_address", "otool_line", "selector", "value", "sdk_enum"))
    remaining = len(sites)
    previous = None
    with (report / "finder.txt").open(encoding="utf-8") as stream:
        for number, line in enumerate(stream, 1):
            if number in sites:
                arch, call, method = sites[number]
                current = INSTRUCTION.match(line.strip())
                address = int(call["call_address"], 16)
                if (not current or int(current[1], 16) != address or current[2] != "bl"
                        or current[3].split()[0].lower() != hex(int(call["stub_address"], 16))):
                    raise ValueError(f"call index does not match disassembly at line {number}")
                value = None
                if previous and int(previous[1], 16) == address - 4 and previous[2] == "mov":
                    operands = previous[3].split(";", 1)[0].strip()
                    if immediate := IMMEDIATE.fullmatch(operands):
                        value = int(immediate[1], 0)
                    elif ZERO.fullmatch(operands):
                        value = 0
                selector = call["selector"]
                writer.writerow((arch, method, call["preceding_function_start"], call["call_address"],
                                 number, selector, value, names.get((SETTERS[selector], value), "")))
                remaining -= 1
                if not remaining:
                    break
            previous = INSTRUCTION.match(line.strip())
    if remaining:
        raise ValueError(f"{remaining} indexed call sites were not found")


if __name__ == "__main__":
    main()
