"""Index Finder function entries against dyld metadata and otool disassembly."""

import argparse
from bisect import bisect_right
from collections import Counter, defaultdict
from contextlib import ExitStack
import csv
import json
from pathlib import Path
import re

DYLD_HEADER = re.compile(r"^/.+/Finder \[(arm64e|unknown)\]:$")
OTOOL_HEADER = re.compile(
    r"^/.+/Finder \(architecture (arm64e|cputype \(16777228\) cpusubtype \(-2147483636\))\):$"
)
START = re.compile(r"^ +0x([0-9a-fA-F]+) +([^\s+]+)")
METHOD = re.compile(r"^ +0x([0-9a-fA-F]+) +([-+]\[.+\])$")
INSTRUCTION = re.compile(r"^([0-9a-fA-F]{16})\s+\S")
CALL = re.compile(r"^[0-9a-fA-F]{16}\s+(bl|blr|blraa|blraaz|blrab|blrabz)\s+(\S+)")
ARCHITECTURES = ("arm64e", "arm64e.x1")


def read_dyld(path, section, pattern):
    entries = {arch: defaultdict(list) for arch in ARCHITECTURES}
    arch = None
    active = False
    seen = set()
    with path.open(encoding="utf-8-sig") as source:
        for number, line in enumerate(source, 1):
            line = line.rstrip()
            if header := DYLD_HEADER.fullmatch(line):
                arch = "arm64e.x1" if header[1] == "unknown" else header[1]
                active = False
            elif line == f"    -{section}:" and arch:
                if arch in seen:
                    raise ValueError(f"{path}:{number}: duplicate {section} section for {arch}")
                seen.add(arch)
                active = True
            elif line.startswith(("    -", "=====")):
                active = False
            elif active and (match := pattern.match(line)):
                entries[arch][int(match[1], 16)].append((match[2], number))
    if set(ARCHITECTURES) != seen or not all(entries.values()):
        raise ValueError(f"{path}: missing {section} entries for a Finder slice")
    return entries


def index_call(writer, counts, entries, starts, objc_stubs, address, number, line):
    match = CALL.match(line)
    if not match:
        return
    mnemonic, operand = match.groups()
    annotation = line.partition(";")[2].strip()
    target = None
    if mnemonic != "bl":
        kind = "register_indirect"
    else:
        try:
            target = int(operand, 16)
        except ValueError:
            pass
        if annotation.startswith(("Objc message:", "Objc selector stub:")):
            kind = "objc_dispatch"
        elif target is not None and target in objc_stubs:
            kind = "objc_stub"
        elif annotation.startswith("symbol stub for:"):
            kind = "symbol_stub"
        elif target in starts:
            kind = "function_entry"
        else:
            kind = "other_direct"
    index = bisect_right(entries, address) - 1
    entry = f"0x{entries[index]:016X}" if index >= 0 else ""
    counts[kind] += 1
    writer.writerow((f"0x{address:016X}", number, entry, mnemonic, kind,
                     f"0x{target:016X}" if target is not None else "", annotation))


def read_disassembly(path, addresses, text_starts, output, calls):
    entries = {arch: sorted(text_starts[arch]) for arch in ARCHITECTURES}
    counts = {arch: Counter() for arch in ARCHITECTURES}
    found = {arch: {} for arch in ARCHITECTURES}
    instructions = dict.fromkeys(ARCHITECTURES, 0)
    arch = None
    active = False
    objc_stubs = {}
    reading_objc_stubs = False
    with ExitStack() as stack:
        source = stack.enter_context(path.open(encoding="utf-8-sig"))
        writers = {}
        if calls:
            for arch in ARCHITECTURES:
                stream = stack.enter_context((output / f"{arch}-calls.tsv").open(
                    "w", encoding="utf-8", newline=""
                ))
                writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
                writer.writerow(("call_address", "otool_line", "preceding_function_start", "instruction",
                                 "kind", "encoded_target", "otool_annotation"))
                writers[arch] = writer
        for number, line in enumerate(source, 1):
            if line.startswith("/"):
                header = OTOOL_HEADER.fullmatch(line.rstrip())
                arch = ("arm64e" if header[1] == "arm64e" else "arm64e.x1") if header else None
                active = False
                reading_objc_stubs = False
            elif arch and line.strip() == "sectname __objc_stubs":
                reading_objc_stubs = True
                stub_address = None
            elif reading_objc_stubs and line.lstrip().startswith("addr "):
                stub_address = int(line.split()[1], 16)
            elif reading_objc_stubs and line.lstrip().startswith("size "):
                if stub_address is None:
                    raise ValueError(f"{path}:{number}: missing address for __objc_stubs")
                objc_stubs[arch] = range(stub_address, stub_address + int(line.split()[1], 16))
                reading_objc_stubs = False
            elif line.rstrip() == "(__TEXT,__text) section":
                active = arch is not None
                if active and calls and arch not in objc_stubs:
                    raise ValueError(f"{path}:{number}: missing __objc_stubs layout for {arch}")
            elif line.startswith(("(", "=====")):
                active = False
            elif active and (match := INSTRUCTION.match(line)):
                instructions[arch] += 1
                address = int(match[1], 16)
                if calls:
                    index_call(writers[arch], counts[arch], entries[arch], text_starts[arch],
                               objc_stubs[arch], address, number, line)
                if address in addresses[arch]:
                    if address in found[arch]:
                        raise ValueError(f"{path}:{number}: duplicate address in {arch}")
                    found[arch][address] = number
    if not all(instructions.values()):
        raise ValueError(f"{path}: missing __TEXT,__text instructions for a Finder slice")
    return found, instructions, counts


SELECTOR_SECTION = re.compile(r"^Contents of \([^,]+,__objc_selrefs\) section$")
SELECTOR_ROW = re.compile(r"^\s+0x([0-9a-f]+)\s+(\S+)\s*$")
BRANCH_REGISTER = {"br", "braa", "braaz", "brab", "brabz", "blr", "blraa", "blraaz", "blrab", "blrabz"}
BRANCH_CONDITIONAL = {"cbz", "cbnz", "tbz", "tbnz"}
DISPATCH_RUNTIME = {"_objc_msgSend", "_objc_msgSendSuper2"}
REGISTER = r"(?:[12][0-9]|3[01]|[0-9])"
PAGE_LOAD = re.compile(rf"x({REGISTER}),\s*(-?\d+)")
SLOT_LOAD = re.compile(rf"x({REGISTER}),\s*\[x({REGISTER})(?:,\s*#(0x[0-9a-f]+|\d+))?\]")
ADDRESS_ADD = re.compile(rf"x({REGISTER}),\s*x({REGISTER}),\s*#(0x[0-9a-f]+|\d+)(?:,\s*lsl #(\d+))?")
REGISTER_MOVE = re.compile(rf"x({REGISTER}),\s*x({REGISTER})")
REGISTER_USE = re.compile(rf"\b[xw]({REGISTER})\b")


def direct_branch(mnemonic):
    return (mnemonic in {"b", "bl"} or mnemonic in BRANCH_CONDITIONAL
            or mnemonic.startswith(("b.", "bc.")))


def in_text(path):
    arch = None
    active = False
    with path.open(encoding="utf-8-sig") as stream:
        for number, line in enumerate(stream, 1):
            if line.startswith("/"):
                header = OTOOL_HEADER.fullmatch(line.rstrip())
                arch = None if not header else "arm64e" if header[1] == "arm64e" else "arm64e.x1"
                active = False
            elif line.startswith(("(", "=====")):
                active = arch is not None and line.rstrip() == "(__TEXT,__text) section"
            elif active and (instruction := INSTRUCTION.match(line)):
                yield arch, number, int(instruction[1], 16), line[16:].strip()


def read_selector_metadata(path):
    """Convert otool's ordered pointer rows to __objc_selrefs virtual slots."""
    slots = {arch: [] for arch in ARCHITECTURES}
    sections = {arch: {} for arch in ARCHITECTURES}
    arch = section = stage = None
    reading_rows = False
    with path.open(encoding="utf-8-sig") as stream:
        for number, raw in enumerate(stream, 1):
            if raw.startswith("====="):
                stage = raw.strip()
                arch = section = None
                reading_rows = False
                if stage == "===== disassembly =====":
                    break
                continue
            if stage not in {"===== load-commands =====", "===== objc-metadata ====="}:
                continue
            if raw.startswith("/"):
                header = OTOOL_HEADER.fullmatch(raw.rstrip())
                arch = None if not header else "arm64e" if header[1] == "arm64e" else "arm64e.x1"
                section = None
                reading_rows = False
            elif arch and stage == "===== load-commands =====":
                line = raw.strip()
                if line.startswith("sectname "):
                    section = line.split()[1]
                    if section not in {"__objc_selrefs", "__objc_methname", "__objc_stubs"}:
                        section = None
                    elif section in sections[arch]:
                        raise ValueError(f"{path}:{number}: duplicate {arch} {section}")
                    else:
                        sections[arch][section] = {}
                elif section and line.startswith(("addr ", "size ")):
                    name, value = line.split()
                    sections[arch][section][name] = int(value, 16)
                    if name == "size":
                        section = None
            elif arch and stage == "===== objc-metadata =====":
                if raw.startswith("Contents of "):
                    reading_rows = SELECTOR_SECTION.fullmatch(raw.rstrip()) is not None
                elif reading_rows and raw.strip():
                    row = SELECTOR_ROW.fullmatch(raw)
                    if not row:
                        raise ValueError(f"{path}:{number}: unexpected selector reference row")
                    slots[arch].append((int(row[1], 16), row[2], number))

    tables = {}
    for arch in ARCHITECTURES:
        layout = sections[arch]
        try:
            refs = layout["__objc_selrefs"]
            names = layout["__objc_methname"]
            base, size = refs["addr"], refs["size"]
            string_addresses = range(names["addr"], names["addr"] + names["size"])
        except KeyError as error:
            raise ValueError(f"{path}: missing Mach-O section layout in {arch}: {error}") from error
        if not slots[arch] or len(slots[arch]) * 8 != size or base % 8:
            raise ValueError(f"{path}: {arch} selector rows do not cover the 64-bit reference section")
        if any(pointer not in string_addresses for pointer, _, _ in slots[arch]):
            raise ValueError(f"{path}: {arch} selector string pointer outside __objc_methname")
        tables[arch] = {base + i * 8: row for i, row in enumerate(slots[arch])}
    return tables, sections


def branch_entries(path, text_starts):
    entries = {arch: set(text_starts[arch]) for arch in ARCHITECTURES}
    for arch, _, _, instruction in in_text(path):
        mnemonic, _, operands = instruction.partition("\t")
        if direct_branch(mnemonic):
            destination = operands.partition(";")[0].rsplit(",", 1)[-1].strip()
            if re.fullmatch(r"0x[0-9a-f]+", destination):
                entries[arch].add(int(destination, 16))
    return entries


class SelectorTrace:
    def __init__(self, table, block_entries):
        self.table = table
        self.block_entries = block_entries
        self.last_address = -4
        # Register values carry an address, a selector-load flag, and evidence line numbers.
        self.registers = {}

    def instruction(self, address, number, instruction):
        if address != self.last_address + 4 or address in self.block_entries:
            self.registers.clear()
        self.last_address = address
        body, _, annotation = instruction.partition(";")
        mnemonic, _, operands = body.strip().partition("\t")
        operands = operands.strip()
        if (direct_branch(mnemonic) or mnemonic in BRANCH_REGISTER or mnemonic.startswith(("ret", "eret", "."))
                or mnemonic in {"svc", "hvc", "smc", "brk", "udf", "drps"}):
            value = self.registers.get("1")
            self.registers.clear()
            runtime = annotation.strip().removeprefix("Objc message: ")
            if mnemonic in {"b", "bl"} and runtime in DISPATCH_RUNTIME:
                return mnemonic, runtime, value if value and value[1] else None
        elif mnemonic == "adrp" and (load := PAGE_LOAD.fullmatch(operands)):
            self.registers[load[1]] = ((address & ~0xfff) + (int(load[2]) << 12), False, (number,))
        elif self.registers:
            if mnemonic == "ldr" and (load := SLOT_LOAD.fullmatch(operands)):
                base = self.registers.get(load[2])
                self.registers.pop(load[1], None)
                if base and not base[1]:
                    slot = base[0] + int(load[3] or "0", 0)
                    if slot in self.table:
                        self.registers[load[1]] = (slot, True, (*base[2], number))
            elif mnemonic == "add" and (addition := ADDRESS_ADD.fullmatch(operands)):
                base = self.registers.get(addition[2])
                self.registers.pop(addition[1], None)
                if base and not base[1]:
                    offset = int(addition[3], 0) << int(addition[4] or "0")
                    self.registers[addition[1]] = (base[0] + offset, False, (*base[2], number))
            elif mnemonic == "mov" and (move := REGISTER_MOVE.fullmatch(operands)):
                previous = self.registers.get(move[2])
                self.registers.pop(move[1], None)
                if previous:
                    self.registers[move[1]] = (previous[0], previous[1], (*previous[2], number))
            else:
                # Unmodeled instructions can write operand registers, wN aliases, or writeback bases.
                for register in REGISTER_USE.findall(operands):
                    self.registers.pop(register, None)
        return None


def index_objc_selectors(path, output, text_starts, tables):
    block_entries = branch_entries(path, text_starts)
    ordered_starts = {arch: sorted(text_starts[arch]) for arch in ARCHITECTURES}
    traces = {arch: SelectorTrace(tables[arch], block_entries[arch]) for arch in ARCHITECTURES}
    counts = {arch: Counter() for arch in ARCHITECTURES}
    with ExitStack() as stack:
        writers = {}
        for arch in ARCHITECTURES:
            with (output / f"{arch}-selector-references.tsv").open("w", encoding="utf-8", newline="") as stream:
                writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
                writer.writerow(("reference_address", "string_address", "selector", "otool_line"))
                writer.writerows((f"0x{slot:016X}", f"0x{pointer:016X}", name, line)
                                 for slot, (pointer, name, line) in tables[arch].items())
            stream = stack.enter_context((output / f"{arch}-objc-dispatch.tsv").open(
                "w", encoding="utf-8", newline=""
            ))
            writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
            writer.writerow(("address", "otool_line", "preceding_function_start", "instruction", "runtime",
                             "selector", "reference_address", "selector_row", "register_trace_lines"))
            writers[arch] = writer
        for arch, number, address, instruction in in_text(path):
            if not (dispatch := traces[arch].instruction(address, number, instruction)):
                continue
            mnemonic, runtime, value = dispatch
            counts[arch][f"{mnemonic}_sites"] += 1
            name = slot_text = row = evidence = ""
            if value:
                slot, _, lines = value
                _, name, row = tables[arch][slot]
                slot_text = f"0x{slot:016X}"
                evidence = ",".join(map(str, lines))
                counts[arch][f"{mnemonic}_resolved"] += 1
            previous = bisect_right(ordered_starts[arch], address) - 1
            preceding = f"0x{ordered_starts[arch][previous]:016X}" if previous >= 0 else ""
            writers[arch].writerow((f"0x{address:016X}", number, preceding, mnemonic, runtime,
                                    name, slot_text, row, evidence))
    return {arch: {"references": len(tables[arch]), **dict(sorted(counts[arch].items()))}
            for arch in ARCHITECTURES}


def finder_digest(path):
    with path.open(encoding="utf-8-sig") as report:
        for line in report:
            if line.strip() in {"===== finder-hash =====", "===== executable-hash ====="}:
                digest = next(report, "").split()
                if (len(digest) == 2 and re.fullmatch(r"[0-9a-f]{64}", digest[0])
                        and digest[1].endswith("/Finder") and next(report, "").strip() == ""
                        and next(report, "").strip() == "[exit=0]"):
                    return digest[0]
                break
    raise ValueError(f"{path}: missing successful Finder executable hash")


def read_stub_report(path, sections):
    words = {arch: [] for arch in ARCHITECTURES}
    bindings = {arch: {} for arch in ARCHITECTURES}
    dumps = set()
    successful = set()
    stage = arch = None
    with path.open(encoding="utf-8-sig") as report:
        for number, raw in enumerate(report, 1):
            line = raw.strip()
            if line.startswith("===== "):
                stage = line.removeprefix("===== ").removesuffix(" =====")
                arch = None
            elif line.startswith("[exit="):
                if line != "[exit=0]":
                    raise ValueError(f"{path}:{number}: {stage} collection failed")
                successful.add(stage)
                stage = arch = None
            elif line and stage == "objc-stubs":
                if header := OTOOL_HEADER.fullmatch(line):
                    arch = "arm64e" if header[1] == "arm64e" else "arm64e.x1"
                    if arch in dumps:
                        raise ValueError(f"{path}:{number}: duplicate {arch} stub dump")
                    dumps.add(arch)
                elif line == "Contents of (__TEXT,__objc_stubs) section" and arch:
                    continue
                else:
                    fields = line.split()
                    if not arch or len(fields) != 5 or not re.fullmatch(r"[0-9a-fA-F]{16}", fields[0]) \
                            or any(not re.fullmatch(r"[0-9a-fA-F]{8}", word) for word in fields[1:]):
                        raise ValueError(f"{path}:{number}: unexpected Objective-C stub row")
                    address = int(fields[0], 16)
                    if address != sections[arch]["__objc_stubs"]["addr"] + len(words[arch]) * 4:
                        raise ValueError(f"{path}:{number}: non-contiguous {arch} stub words")
                    words[arch].extend((int(word, 16), number) for word in fields[1:])
            elif line and stage == "objc-dispatch-bindings":
                if header := DYLD_HEADER.fullmatch(line):
                    arch = "arm64e" if header[1] == "arm64e" else "arm64e.x1"
                else:
                    binding = re.fullmatch(
                        r"__DATA_CONST\s+__auth_got\s+(0x[0-9a-fA-F]+)\s+auth-bind\s+"
                        r"libobjc/_objc_msgSend\s+\(div=0x0000 ad=1 key=IA\)", line
                    )
                    if not arch or not binding:
                        raise ValueError(f"{path}:{number}: unexpected Objective-C dispatch binding")
                    bindings[arch][int(binding[1], 16)] = number
    if not {"objc-stubs", "objc-dispatch-bindings"} <= successful:
        raise ValueError(f"{path}: missing completed stub and dispatch binding reports")
    for arch in ARCHITECTURES:
        if not bindings[arch] or not words[arch] or len(words[arch]) * 4 != sections[arch]["__objc_stubs"]["size"]:
            raise ValueError(f"{path}: incomplete {arch} stub or dispatch binding evidence")
    return words, bindings


def adrp_page(address, instruction):
    displacement = ((instruction >> 5) & 0x7FFFF) * 4 + ((instruction >> 29) & 3)
    if displacement & (1 << 20):
        displacement -= 1 << 21
    return (address & ~0xFFF) + displacement * 4096


def index_objc_stubs(finder, report, output, references, sections, call_counts):
    if finder_digest(finder) != finder_digest(report):
        raise ValueError(f"{report}: Finder executable hash differs from the disassembly")
    words, bindings = read_stub_report(report, sections)
    counts = {}
    for arch in ARCHITECTURES:
        stubs = {}
        start = sections[arch]["__objc_stubs"]["addr"]
        if len(words[arch]) % 8:
            raise ValueError(f"{report}: partial 32-byte Objective-C stub for {arch}")
        for offset in range(0, len(words[arch]), 8):
            address = start + offset * 4
            chunk = words[arch][offset:offset + 8]
            selector_page, selector_load, got_page, got_add, load, branch, pad1, pad2 = (word for word, _ in chunk)
            # Authenticated arm64e form from ld64. Match all operands except the relocated immediates.
            if (selector_page & 0x9F00001F != 0x90000001 or selector_load & 0xFFC003FF != 0xF9400021
                    or got_page & 0x9F00001F != 0x90000011 or got_add & 0xFFC003FF != 0x91000231
                    or (load, branch, pad1, pad2) != (0xF9400230, 0xD71F0A11, 0xD4200020, 0xD4200020)):
                raise ValueError(f"{report}:{chunk[0][1]}: unsupported {arch} Objective-C stub at {address:#x}")
            slot = adrp_page(address, selector_page) + ((selector_load >> 10) & 0xFFF) * 8
            dispatch_slot = adrp_page(address + 8, got_page) + ((got_add >> 10) & 0xFFF)
            if slot not in references[arch] or dispatch_slot not in bindings[arch]:
                raise ValueError(f"{report}:{chunk[0][1]}: unverified selector or dispatch slot for {arch} stub at {address:#x}")
            _, selector, reference_row = references[arch][slot]
            stubs[address] = (selector, f"0x{slot:016X}", reference_row, chunk[0][1],
                              f"0x{dispatch_slot:016X}", bindings[arch][dispatch_slot])
        with (output / f"{arch}-objc-stubs.tsv").open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
            writer.writerow(("stub_address", "selector", "reference_address", "selector_row",
                             "stub_report_line", "dispatch_slot", "binding_report_line"))
            for address, evidence in stubs.items():
                writer.writerow((f"0x{address:016X}", *evidence))

        used = set()
        sites = 0
        with ((output / f"{arch}-calls.tsv").open(encoding="utf-8", newline="") as calls,
              (output / f"{arch}-objc-stub-calls.tsv").open("w", encoding="utf-8", newline="") as stream):
            writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
            writer.writerow(("call_address", "otool_line", "preceding_function_start", "stub_address",
                             "selector", "reference_address"))
            for call in csv.DictReader(calls, delimiter="\t"):
                if call["kind"] != "objc_stub":
                    continue
                address = int(call["encoded_target"], 16)
                if address not in stubs:
                    raise ValueError(f"{arch}: {call['call_address']} targets a non-entry stub address")
                selector, reference_address, *_ = stubs[address]
                writer.writerow((call["call_address"], call["otool_line"], call["preceding_function_start"],
                                 call["encoded_target"], selector, reference_address))
                used.add(address)
                sites += 1
        if sites != call_counts[arch]["objc_stub"]:
            raise ValueError(f"{arch}: Objective-C call index and stub call table disagree")
        counts[arch] = {"stubs": len(stubs), "stubs_called_from_text": len(used), "call_sites_resolved": sites}
    return counts


def build_index(source, output, calls=False, objc_selectors=False, objc_stubs=False):
    calls = calls or objc_stubs
    objc_selectors = objc_selectors or objc_stubs
    starts = read_dyld(source / "finder-index.txt", "function_starts", START)
    methods = read_dyld(source / "finder-objc-dyld.txt", "objc", METHOD)
    addresses = {arch: starts[arch].keys() | methods[arch].keys() for arch in ARCHITECTURES}
    text_starts = {
        arch: {address for address, entries in starts[arch].items()
               if any(section == "__TEXT,__text" for section, _ in entries)}
        for arch in ARCHITECTURES
    }
    output.mkdir(parents=True, exist_ok=True)
    found, instructions, counts = read_disassembly(
        source / "finder.txt", addresses, text_starts, output, calls
    )
    summary = {}
    for arch in ARCHITECTURES:
        slice_starts, slice_methods, slice_found = starts[arch], methods[arch], found[arch]
        summary[arch] = {
            "function_starts": len(slice_starts),
            "text_function_starts": len(text_starts[arch]),
            "text_function_starts_with_instruction": len(text_starts[arch] & slice_found.keys()),
            "objc_method_entries": sum(map(len, slice_methods.values())),
            "objc_method_addresses": len(slice_methods),
            "objc_addresses_at_function_starts": len(slice_methods.keys() & slice_starts.keys()),
            "objc_addresses_with_instruction": len(slice_methods.keys() & slice_found.keys()),
            "text_instruction_lines": instructions[arch],
        }
        with (output / f"{arch}.tsv").open("w", encoding="utf-8", newline="") as stream:
            writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
            writer.writerow(("address", "dyld_section", "dyld_line", "objc_methods",
                             "objc_lines", "otool_instruction_line"))
            for address in sorted(addresses[arch]):
                start = slice_starts.get(address, [])
                names = slice_methods.get(address, [])
                writer.writerow((
                    f"0x{address:016X}",
                    "; ".join(section for section, _ in start),
                    ",".join(str(line) for _, line in start),
                    "; ".join(name for name, _ in names),
                    ",".join(str(line) for _, line in names),
                    slice_found.get(address, ""),
                ))
    if calls:
        for arch in ARCHITECTURES:
            summary[arch]["call_instruction_counts"] = dict(sorted(counts[arch].items()))
    if objc_selectors:
        tables, sections = read_selector_metadata(source / "finder.txt")
        selectors = index_objc_selectors(source / "finder.txt", output, text_starts, tables)
        for arch in ARCHITECTURES:
            summary[arch]["objc_selectors"] = selectors[arch]
    if objc_stubs:
        stubs = index_objc_stubs(source / "finder.txt", source / "finder-objc-stubs.txt",
                                output, tables, sections, counts)
        for arch in ARCHITECTURES:
            summary[arch]["objc_stubs"] = stubs[arch]
    (output / "coverage.json").write_text(json.dumps(summary, indent=2) + "\n", encoding="utf-8")
    return summary


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="directory containing Finder's three static reports")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--calls", action="store_true", help="also index AArch64 branch-with-link sites")
    parser.add_argument("--objc-selectors", action="store_true",
                        help="index selector references and trace direct Objective-C dispatch")
    parser.add_argument("--objc-stubs", action="store_true",
                        help="resolve authenticated Objective-C stubs and their direct calls")
    options = parser.parse_args()
    print(json.dumps(build_index(options.source, options.output, options.calls, options.objc_selectors,
                                 options.objc_stubs), indent=2))


if __name__ == "__main__":
    main()
