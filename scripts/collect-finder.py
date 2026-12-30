"""Collect macOS Finder and AppKit static evidence over SSH or LANUSE."""

import argparse
import base64
import hashlib
import json
import os
import re
import subprocess
import sys
import urllib.parse
import urllib.request
import zlib
from pathlib import Path

SHELL_SECTION = r"""
set -u
export LC_ALL=C

section() {
    printf '\n===== %s =====\n' "$1"
    shift
    "$@" 2>&1
    result=$?
    printf '\n[exit=%s]\n' "$result"
    return "$result"
}
"""


COLLECTOR = SHELL_SECTION + r"""
dyld_symbols() {
    output=$(/usr/bin/xcrun dyld_info -arch arm64e "$1" "$2" 2>&1) || {
        printf '%s\n' "$output"
        return 1
    }
    printf '%s\n' "$output" | /usr/bin/grep -E "$3"
}

objc_dispatch_bindings() {
    output=$(/usr/bin/xcrun dyld_info -fixups "$1" 2>&1) || {
        printf '%s\n' "$output"
        return 1
    }
    printf '%s\n' "$output" | /usr/bin/grep -E '(Finder \[|_objc_msgSend([[:space:]]|$))'
}

if [ "$(/usr/bin/uname -s)" != Darwin ]; then
    printf '%s\n' 'The requested evidence must be collected on macOS.' >&2
    exit 2
fi

if [ "$2" = appkit-glass ]; then
    appkit=/System/Library/Frameworks/AppKit.framework/Versions/C/AppKit
    quartz=/System/Library/Frameworks/QuartzCore.framework/Versions/A/QuartzCore
    status=0
    section os /usr/bin/sw_vers || status=1
    section appkit-glass-exports dyld_symbols -exports "$appkit" 'NSGlass|NSVisualEffectView|OBJC_(META)?CLASS_\$_NSAlert' || status=1
    section appkit-backdrop-imports dyld_symbols -imports "$appkit" 'CABackdropLayer' || status=1
    section quartzcore-glass-exports dyld_symbols -exports "$quartz" 'CABackdropLayer|_kCAFilter(DisplacementMap|GaussianBlur|GlassBackground|GlassForeground|InputBackdropAware)$' || status=1
    section appkit-objc-index /usr/bin/xcrun dyld_info -arch arm64e -objc "$appkit" || status=1
    exit "$status"
fi

if [ "$2" = appkit-presentation ]; then
    appkit=/System/Library/Frameworks/AppKit.framework/Versions/C/AppKit
    quartz=/System/Library/Frameworks/QuartzCore.framework/Versions/A/QuartzCore
    status=0
    section os /usr/bin/sw_vers || status=1
    section appkit-panel-animation-exports dyld_symbols -exports "$appkit" 'NS(Open|Save)Panel|NSAlert|NSAnimationContext|NSWindowAnimationBehavior|NSWindow.*[Aa]nimat' || status=1
    section appkit-animation-imports dyld_symbols -imports "$appkit" 'CA(BasicAnimation|KeyframeAnimation|SpringAnimation|AnimationGroup|Transition|MediaTimingFunction)' || status=1
    section quartzcore-animation-exports dyld_symbols -exports "$quartz" 'kCAMediaTimingFunction|_OBJC_CLASS_\$_CA(SpringAnimation|Transition|MediaTimingFunction)' || status=1
    exit "$status"
fi

case "$2" in
    finder)
        bundle=/System/Library/CoreServices/Finder.app
        executable=$bundle/Contents/MacOS/Finder
        ;;
    open-save-panel)
        appkit=/System/Library/Frameworks/AppKit.framework/Versions/C
        name=com.apple.appkit.xpc.openAndSavePanelService
        bundle=$appkit/XPCServices/$name.xpc
        executable=$bundle/Contents/MacOS/$name
        ;;
    *) exit 2 ;;
esac

if [ ! -r "$executable" ]; then
    printf '%s\n' 'The Mac host does not expose the requested system executable.' >&2
    exit 2
fi

if [ "$1" = objc-stubs ]; then
    status=0
    section os /usr/bin/sw_vers || status=1
    section executable-hash /usr/bin/shasum -a 256 "$executable" || status=1
    section objc-stubs /usr/bin/xcrun otool -arch all -s __TEXT __objc_stubs "$executable" || status=1
    section objc-dispatch-bindings objc_dispatch_bindings "$executable" || status=1
    exit "$status"
fi

status=0
section os /usr/bin/sw_vers || status=1
section architecture /usr/bin/uname -m || status=1
section executable-hash /usr/bin/shasum -a 256 "$executable" || status=1
section executable-type /usr/bin/file "$executable" || status=1
section bundle-plist /usr/bin/plutil -p "$bundle/Contents/Info.plist" || status=1
section bundle-files /usr/bin/find "$bundle/Contents" -print || status=1
section signing /usr/bin/codesign -d --verbose=4 "$bundle" || status=1
section entitlements /usr/bin/codesign -d --entitlements - "$bundle" || status=1

if [ "$1" = inventory ]; then
    exit "$status"
fi

if [ "$1" = index ]; then
    section dyld-index /usr/bin/xcrun dyld_info -platform -segments -uuid -inits -exports -imports -function_starts "$executable" || status=1
    if [ "$2" = finder ]; then
        resources=$bundle/Contents/Resources
        section go-to-folder-localization /usr/bin/plutil -p "$resources/zh_CN.lproj/GotoWindow.strings" || status=1
        for item in GotoWindow FinderView ColumnView ColumnPreview GalleryCollectionView ProgressErrorView; do
            nib=$resources/Base.lproj/$item.nib
            section "nib-$item-hash" /usr/bin/shasum -a 256 "$nib" || status=1
            section "nib-$item-strings" /usr/bin/strings -a "$nib" || status=1
        done
    else
        resources=$appkit/Resources
        section appkit-panel-resource-hashes /usr/bin/shasum -a 256 \
            "$bundle/Contents/Resources/main.nib" \
            "$resources/Base.lproj/NSLocalSavePanel.nib" "$resources/Base.lproj/NSRemoteSavePanel.nib" \
            "$resources/NSLocalSavePanel.loctable" "$resources/NSRemoteSavePanel.loctable" "$resources/SavePanel.loctable" || status=1
        for item in NSLocalSavePanel NSRemoteSavePanel; do
            section "nib-$item-strings" /usr/bin/strings -a "$resources/Base.lproj/$item.nib" || status=1
        done
        section appkit-panel-localization /usr/bin/plutil -extract zh_CN json -o - "$resources/SavePanel.loctable" || status=1
    fi
    exit "$status"
fi

if ! /usr/bin/xcode-select -p >/dev/null 2>&1 ||
   ! /usr/bin/xcrun --find otool >/dev/null 2>&1 ||
   ! /usr/bin/xcrun --find nm >/dev/null 2>&1; then
    printf '%s\n' 'Select Xcode or the Command Line Tools for the Mach-O sections.' >&2
    exit 3
fi

section mach-header /usr/bin/xcrun otool -arch all -hv "$executable" || status=1
section load-commands /usr/bin/xcrun otool -arch all -l "$executable" || status=1
section direct-libraries /usr/bin/xcrun otool -arch all -L "$executable" || status=1
section symbols /usr/bin/xcrun nm -arch all -m "$executable" || status=1
section objc-metadata /usr/bin/xcrun otool -arch all -ov "$executable" || status=1
section disassembly /usr/bin/xcrun otool -arch all -tvV "$executable" || status=1
exit "$status"
"""


APPKIT_GLASS_CODE = SHELL_SECTION + r"""
if [ "$(/usr/bin/uname -s)" != Darwin ]; then
    printf '%s\n' 'The requested evidence must be collected on macOS.' >&2
    exit 2
fi

appkit_glass_disassembly() {
    # Keep only the named function bodies. The complete AppKit disassembly is large.
    /usr/bin/xcrun dyld_info -arch arm64e -disassemble "$1" |
        /usr/bin/awk '
            BEGIN {
                names["_$sSo17NSGlassEffectViewC6AppKitE16defaultAnimation6forKeyypSgSS_tFZ"] = 1
                names["_$sSo17NSGlassEffectViewC6AppKitE16makeBackingLayerSo7CALayerCyF"] = 1
                names["_$sSo17NSGlassEffectViewC6AppKitE15_contentLensingSo01_abc7ContentG0Vvs"] = 1
                names["_$sSo17NSGlassEffectViewC6AppKitE9tintColorSo7NSColorCSgvs"] = 1
            }
            /^0x[[:xdigit:]]+[[:space:]]/ {
                if (capturing) {
                    print
                    if (names[capturing] != 0) ++found
                    names[capturing] = 0
                }
                next
            }
            {
                if (found == 4) exit
                capturing = ""
                if ($0 ~ /:$/) {
                    label = substr($0, 1, length($0) - 1)
                    if (label in names) {
                        print ""
                        print
                        capturing = label
                    }
                }
            }
            END {
                for (name in names) {
                    if (names[name] != 0) {
                        print "Missing assembly: " name
                        missing = 1
                    }
                }
                exit missing
            }'
}

appkit=/System/Library/Frameworks/AppKit.framework/Versions/C/AppKit
status=0
section os /usr/bin/sw_vers || status=1
section appkit-uuid /usr/bin/xcrun dyld_info -arch arm64e -uuid "$appkit" || status=1
section appkit-glass-code appkit_glass_disassembly "$appkit" || status=1
exit "$status"
"""

FINDER_BULK_RENAME = SHELL_SECTION + r"""
if [ "$(/usr/bin/uname -s)" != Darwin ]; then exit 2; fi
resources=/System/Library/CoreServices/Finder.app/Contents/Resources
nib=$resources/Base.lproj/BulkRenameWindow.nib
status=0
section os /usr/bin/sw_vers || status=1
section bulk-rename-nib-hash /usr/bin/shasum -a 256 "$nib" || status=1
section bulk-rename-nib-base64 /usr/bin/base64 -i "$nib" || status=1
section bulk-rename-localization /usr/bin/plutil -convert json -o - -- "$resources/zh_CN.lproj/BulkRenameWindow.strings" || status=1
exit "$status"
"""

FINDER_FOLDER_ANIMATION = SHELL_SECTION + r"""
if [ "$(/usr/bin/uname -s)" != Darwin ]; then exit 2; fi

folder_animation_symbols() {
    /usr/bin/xcrun dyld_info -arch arm64e -exports -imports "$1" |
        /usr/bin/grep -E 'FolderAnimation|KeyframeAnimator|KeyframeTrack|KeyframeTimeline|SpringKeyframe|CubicKeyframe|LinearKeyframe|Animation.*(spring|timingCurve|smooth|duration)'
}

folder_animation_disassembly() {
    /usr/bin/xcrun dyld_info -arch arm64e -disassemble "$1" |
        /usr/bin/awk '
            /^0x[[:xdigit:]]+[[:space:]]/ {
                if (capturing) print
                next
            }
            {
                capturing = $0 ~ /FolderAnimation.*:$/
                if (capturing) {
                    ++found
                    print ""
                    print
                }
            }
            END {
                if (found == 0) exit 1
            }'
}

desktop_services_ui=/System/Library/PrivateFrameworks/DesktopServicesUI.framework/Versions/A/DesktopServicesUI
status=0
section os /usr/bin/sw_vers || status=1
section desktop-services-ui-uuid /usr/bin/xcrun dyld_info -arch arm64e -uuid "$desktop_services_ui" || status=1
section folder-animation-symbols folder_animation_symbols "$desktop_services_ui" || status=1
section folder-animation-code folder_animation_disassembly "$desktop_services_ui" || status=1
exit "$status"
"""


COLLECTORS = {
    "appkit-glass-code": APPKIT_GLASS_CODE,
    "finder-bulk-rename": FINDER_BULK_RENAME,
    "finder-folder-animation": FINDER_FOLDER_ANIMATION,
}


class NoRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, request, file, code, message, headers, new_url):
        return None


def collect_lanuse(endpoint, token, report, mode, target):
    url = urllib.parse.urlsplit(endpoint)
    if url.scheme not in {"http", "https"} or not url.hostname or url.username or url.password:
        raise ValueError("expected an HTTP(S) LANUSE origin")
    if url.path not in {"", "/"} or url.query or url.fragment:
        raise ValueError("LANUSE URL must contain only the scheme, host and port")
    opener = urllib.request.build_opener(urllib.request.ProxyHandler({}), NoRedirect())

    def execute(argv, timeout=30):
        request = urllib.request.Request(
            endpoint.rstrip("/") + "/v1/exec",
            data=json.dumps({"argv": argv, "timeout": timeout, "sudo": False}).encode("utf-8"),
            headers={"Authorization": "Bearer " + token, "Content-Type": "application/json"},
            method="POST",
        )
        with opener.open(request, timeout=timeout + 15) as response:
            result = json.load(response)
        if result["timed_out"] or result["stdout_truncated"] or result["stderr_truncated"]:
            raise OSError("Mac command timed out or its output was truncated")
        if result["exit_code"]:
            raise OSError(f"Mac command exited with {result['exit_code']}: {result['stderr'].strip()}")
        return result["stdout"]

    staging = r"""
set -eu
work=$(/usr/bin/mktemp -d /tmp/macdows-finder.XXXXXXXX)
trap '/bin/rm -f "$work/report" "$work/report.gz"; /bin/rmdir "$work"' EXIT
trap 'exit 1' HUP INT TERM
result=0
/bin/sh -c "$1" finder-collector "$2" "$3" > "$work/report" 2>&1 || result=$?
/usr/bin/gzip -c "$work/report" > "$work/report.gz"
/bin/rm -f "$work/report"
size=$(/usr/bin/stat -f %z "$work/report.gz")
digest=$(/usr/bin/shasum -a 256 "$work/report.gz" | /usr/bin/cut -d ' ' -f 1)
printf '%s\n%s\n%s\n%s\n' "$work" "$result" "$size" "$digest"
trap - EXIT HUP INT TERM
"""
    work, status, size, expected = execute(
        ["/bin/sh", "-c", staging, "finder-stage", COLLECTORS.get(target, COLLECTOR), mode, target], 300
    ).splitlines()
    if not re.fullmatch(r"/tmp/macdows-finder\.[A-Za-z0-9]{8}", work):
        raise OSError("Mac returned an unexpected staging path")

    archive = work + "/report.gz"
    try:
        digest = hashlib.sha256()
        decoder = zlib.decompressobj(16 + zlib.MAX_WBITS)
        block_size = 512 * 1024
        for index, offset in enumerate(range(0, int(size), block_size)):
            data = execute([
                "/bin/sh", "-c",
                '/bin/dd if="$1" bs=524288 skip="$2" count=1 2>/dev/null | /usr/bin/base64',
                "finder-transfer", archive, str(index),
            ])
            block = base64.b64decode("".join(data.split()), validate=True)
            if len(block) != min(block_size, int(size) - offset):
                raise OSError(f"incomplete report block {index}")
            digest.update(block)
            report.write(decoder.decompress(block))
        if not decoder.eof or decoder.unused_data or digest.hexdigest() != expected:
            raise OSError("compressed report failed validation")
    finally:
        execute(["/bin/rm", "-f", archive])
        execute(["/bin/rmdir", work])
    return int(status)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    connection = parser.add_mutually_exclusive_group(required=True)
    connection.add_argument("host", nargs="?", help="SSH config alias or user@IP/hostname")
    connection.add_argument("--lanuse-url", help="LANUSE HTTP(S) origin")
    parser.add_argument("--token-file", type=Path, help="LANUSE token file (or use LANUSE_TOKEN)")
    parser.add_argument("-o", "--output", required=True, type=Path, help="new local report file")
    parser.add_argument("--target", default="finder", choices=["finder", "open-save-panel", "appkit-glass", "appkit-presentation", *COLLECTORS],
                        help="collect a Mach-O bundle or a targeted symbol, disassembly or resource report")
    scope = parser.add_mutually_exclusive_group()
    scope.add_argument("--inventory-only", action="store_true", help="collect bundle metadata without Xcode tools")
    scope.add_argument("--index-only", action="store_true", help="collect dyld function starts and selected resource evidence")
    scope.add_argument("--objc-stubs-only", action="store_true", help="collect Finder Objective-C stub section words")
    args = parser.parse_args()
    if args.target.startswith("appkit-") and args.inventory_only:
        parser.error("--inventory-only requires a Finder or Open/Save panel bundle")

    # A configured SSH alias also supports IPv6 endpoints and non-default ports.
    if args.host and not re.fullmatch(r"(?:[\w.-]+@)?[\w][\w.-]*", args.host, re.ASCII):
        parser.error("use an SSH alias or user@hostname (configure IPv6 in SSH config)")

    if args.objc_stubs_only and args.target != "finder":
        parser.error("--objc-stubs-only requires the Finder target")
    mode = "index" if args.index_only else "inventory" if args.inventory_only else "macho"
    if args.objc_stubs_only:
        mode = "objc-stubs"
    command = [
        "ssh", "-T", "-o", "BatchMode=yes", "-o", "StrictHostKeyChecking=yes",
        "-o", "ConnectTimeout=10", "-o", "ServerAliveInterval=15",
        "-o", "ServerAliveCountMax=2", args.host,
        "/bin/sh", "-s", "--", mode, args.target,
    ]
    try:
        if args.lanuse_url:
            token = args.token_file.read_text(encoding="utf-8").strip() if args.token_file else os.environ.get("LANUSE_TOKEN", "")
            if not token:
                parser.error("LANUSE requires --token-file or LANUSE_TOKEN")
        with args.output.open("xb") as report:
            if args.lanuse_url:
                status = collect_lanuse(args.lanuse_url, token, report, mode, args.target)
            else:
                status = subprocess.run(command, input=COLLECTORS.get(args.target, COLLECTOR).encode("ascii"), stdout=report, check=False).returncode
    except (OSError, ValueError, zlib.error) as error:
        print(f"Collection failed for {args.output.resolve()}: {error}", file=sys.stderr)
        return 1

    if status:
        print(f"Connection or collection failed ({status}). Partial report: {args.output.resolve()}", file=sys.stderr)
        return status
    print(args.output.resolve())
    return 0


if __name__ == "__main__":
    sys.exit(main())
