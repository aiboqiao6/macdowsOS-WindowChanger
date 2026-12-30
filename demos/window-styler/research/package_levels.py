"""Validate the embedded Windows process manifests in release builds."""
import struct
import xml.etree.ElementTree as ET

from .pe_inspect import PE


def process_manifests(path):
    # Walk RT_MANIFEST / CREATEPROCESS_MANIFEST_RESOURCE_ID / language.
    # Read every language, without running the image or searching its strings.
    pe = PE(path)
    base, size = pe.directories[2]

    def resource(offset, length):
        if offset + length > size or base + offset + length > len(pe.image):
            raise ValueError(f"{path}: invalid resource range")
        return pe.image[base + offset:base + offset + length]

    def children(offset):
        named, ids = struct.unpack_from("<HH", resource(offset, 16), 12)
        return list(struct.iter_unpack("<II", resource(offset + 16, 8 * (named + ids))))

    directory = 0
    for key in (24, 1):
        matches = [v for k, v in children(directory) if k == key]
        if len(matches) != 1 or not matches[0] & 0x80000000:
            raise ValueError(f"{path}: missing or ambiguous process manifest")
        directory = matches[0] & 0x7fffffff
    languages = children(directory)
    if not languages:
        raise ValueError(f"{path}: missing manifest data")
    for language, entry in languages:
        address, length = struct.unpack_from("<II", resource(entry, 16))
        if not 0 < length <= 1048576 or address + length > len(pe.image):
            raise ValueError(f"{path}: invalid manifest length")
        yield language, bytes(pe.image[address:address + length])


def check_level(xml, expected, label):
    ns = {"a": "urn:schemas-microsoft-com:asm.v3", "b": "urn:schemas-microsoft-com:asm.v2"}
    root = ET.fromstring(xml)
    # The .NET Framework compiler uses v2 wrappers around v3 privileges.
    levels = [element for prefix in ("a", "b") for element in root.findall(
        f"{prefix}:trustInfo/{prefix}:security/a:requestedPrivileges/a:requestedExecutionLevel", ns)]
    if (root.tag != "{urn:schemas-microsoft-com:asm.v1}assembly"
            or len(levels) != 1 or levels[0].get("level") != expected
            or levels[0].get("uiAccess") != "false"):
        raise ValueError(f"{label}: expected {expected} with uiAccess=false")


def verify_levels(paths, programs):
    levels = {}
    for name in programs:
        # Worker processes inherit the controller token. Standalone UI and
        # application launchers must not elevate applications they start.
        elevated = name.split("/")[-1] in {"WindowStyler.exe", "WindowInjector.exe"}
        expected = "requireAdministrator" if elevated else "asInvoker"
        for lang, xml in process_manifests(paths[name]):
            check_level(xml, expected, f"{name} language {lang}")
        levels[name] = expected
    return levels
