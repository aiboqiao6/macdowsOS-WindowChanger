"""Collect extra GUI entry candidates in explicit local software directories, without executing them."""
import argparse
import ctypes
import datetime
import hashlib
import json
import os
from pathlib import Path
import runpy
import stat
import struct
from collections import Counter


def image_header(stream):
    # A localized resource DLL can have an .exe suffix and WindowsGui
    # subsystem. The COFF file characteristics identify the library.
    dos = stream.read(64)
    if len(dos) < 64 or dos[:2] != b'MZ':
        return None
    offset, = struct.unpack_from('<I', dos, 60)
    stream.seek(offset)
    header = stream.read(94)
    if (len(header) != 94 or header[:4] != b'PE\0\0' or
            int.from_bytes(header[20:22], 'little') < 70 or header[24:26] not in (b'\x0b\x01', b'\x0b\x02')):
        return None
    flags, = struct.unpack_from('<H', header, 22)
    return dict(subsystem=int.from_bytes(header[92:94], 'little'),
                entryPoint=int.from_bytes(header[40:44], 'little'),
                codeBytes=int.from_bytes(header[28:32], 'little'),
                dll=bool(flags & 0x2000), executable=bool(flags & 2))


def gui_image(stream):
    image = image_header(stream)
    return bool(image and image['subsystem'] == 2 and image['executable'] and not image['dll'])


def excluded(info, path=None):
    flags = info.st_file_attributes
    if flags & (stat.FILE_ATTRIBUTE_REPARSE_POINT | stat.FILE_ATTRIBUTE_OFFLINE | 0x400000):
        return True
    if not flags & 0x40000:
        return False
    # NTFS extended attributes and recall-on-open share the same flag
    # in directory listings. Recheck the individual path before reading it.
    if path is None:
        return True
    attributes = ctypes.windll.kernel32.GetFileAttributesW
    return bool(attributes(str(path)) & 0x441400)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("folder", type=Path)
    parser.add_argument("--root", action="append", nargs=2, required=True, metavar=("PATH", "LEVELS"))
    args = parser.parse_args()
    api = runpy.run_path(str(Path(__file__).with_name("group-framework-inventory.py")))
    base = api["read"](args.folder / "extension-title-evidence.json")
    prior = {Path(r["path"]) for r in base["records"]}
    roots, found, markers = {}, {}, {}
    errors, counts = [], Counter()
    for folder, levels in args.root:
        root = Path(folder)
        if (not root.is_absolute() or root.drive.startswith("\\\\") or ".." in root.parts or
                ctypes.windll.kernel32.GetDriveTypeW(root.anchor) != 3 or
                not 0 <= int(levels) <= 16 or not root.is_dir() or
                any(excluded(p.lstat(), p) for p in (*reversed(root.parents), root))):
            parser.error(f"Expected an existing fixed local directory and depth 0..16: {root}")
        roots[root] = int(levels)

    def walk(folder, depth):
        try:
            entries = sorted(folder.iterdir())
        except OSError as exc:
            errors.append([str(folder), type(exc).__name__])
            return
        for path in entries:
            try:
                info = path.lstat()
                if excluded(info, path):
                    counts["linkedOrOffline"] += 1
                    continue
                if stat.S_ISDIR(info.st_mode):
                    if path.name.casefold() in ("windowsapps", "modifiablewindowsapps"):
                        counts["packagedDirectory"] += 1
                    elif depth:
                        walk(path, depth - 1)
                    else:
                        counts["deeperDirectories"] += 1
                    continue
                if path.suffix.lower() != ".exe" or not stat.S_ISREG(info.st_mode):
                    continue
                if path in prior or path in found:
                    counts["known"] += 1
                    continue
                with path.open("rb") as stream:
                    if not gui_image(stream):
                        counts["otherImage"] += 1
                        continue
                    stream.seek(0)
                    digest = hashlib.file_digest(stream, "sha256").hexdigest()
                if digest not in markers:
                    markers[digest] = api["embedded_ui_markers"](path)
                # Sidecar frameworks can differ even for byte-identical launchers.
                found[path] = dict(path=str(path), sources=[["software-directory", str(folder)]],
                                   windows=[], exists=True, sha256=digest, runtimeHints=api["hints"](folder),
                                   embeddedMarkers=markers[digest], packageEntries=[], layoutVerified=False)
            except (OSError, struct.error) as exc:
                errors.append([str(path), type(exc).__name__])

    for root, depth in roots.items():
        walk(root, depth)
    summary = dict(counts, guiPaths=len(found), distinctImages=len(markers), errors=len(errors))
    result = dict(capturedAt=base["capturedAt"], checkedAt=datetime.datetime.now().astimezone().isoformat(),
                  originalPaths=len(prior), combinedPaths=len(prior) + len(found),
                  roots={str(k): v for k, v in roots.items()}, summary=summary, errors=errors,
                  note="Bounded software directories only. Includes helpers, installers and portable copies. "
                       "A GUI image is not evidence of a top-level window or an installed application.",
                  executables=list(found.values()))
    dest = args.folder / "directory-supplement"
    dest.mkdir(exist_ok=True)
    with (dest / "frameworks.json").open("x", encoding="utf8") as file:
        json.dump(result, file, ensure_ascii=False, indent=2)
        file.write("\n")
    print(summary)


if __name__ == "__main__":
    main()
