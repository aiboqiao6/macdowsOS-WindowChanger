"""Stage only the reviewed title Item. Do not execute the installed program."""
from pathlib import Path
import argparse
import hashlib
import json
import re
import shutil
from embedded import scan

here = Path(__file__).resolve().parent
parser = argparse.ArgumentParser()
parser.add_argument("inventory", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument("--automatic", action="store_true", help="Keep the original Row and logo anchors for adapter 257")
parser.add_argument("--scaled", action="store_true", help="Include the installed DPI root and clipped visual container")
parser.add_argument("--input-controls", action="store_true", help="Replay original FocusScope and icon button input")
args = parser.parse_args()
if args.input_controls and not args.automatic:
    parser.error("--input-controls requires --automatic")
if args.scaled and not args.automatic:
    parser.error("--scaled requires --automatic")
digest = "1b9a7c6b7f02648b742346528816a17eeab4909ef0082811ec71ee12b9515517"
inventory = json.loads(args.inventory.read_text(encoding="utf-8-sig"))
sample = inventory["candidates"][digest]["sources"][0]
dpi_key = "6bac2fe3650457f89686fa8f94443f116f8b0a00d0f9885914b5b7d381639848"
panel_key = "28c5292e5cae683b74b62d8ad402b63be3099096dd0d056bcfc9ee96256334b7"
wanted = {digest, dpi_key, panel_key} if args.scaled else {digest}
base_key = "47bcf1438b45f47525154e2c1e73b2f2d5e05e940f9c0eac39863bc028d2c411"
icon_key = "bdff48ee574430537b4e6849daaeb95bb20ee55f1c2dde0efb5ef4da3598f086"
if args.input_controls:
    wanted.update((base_key, icon_key))
bodies = {}
scan(Path(sample["file"]), dict(images=[], hashes=set(), candidates={}),
     lambda key, body: bodies.update({key: body.replace("\r\n", "\n")}) if key in wanted else None)
if bodies.keys() != wanted:
    raise ValueError("Missing reviewed QML resources")
source = bodies[digest]
title = source[source.index("        Item {\n            id: titleBar"):source.index("}// title bar") + 1]
# The original full-width header, drag binding and both native exclusions
# stay intact. Replace external services with local command counters only.
title, n = re.subn(r"Qt\.openUrlExternally\(shell\.(\w+)\)", r'launcherWindow.record("\1")', title)
if n != 4 or "openUrl" in title:
    raise ValueError("Unexpected external action")
title = title.replace('shell.updateAnalyticsData(CNApplicationItem.Actions, "", "action", "HelpCenterIcon")', "")
title = title.replace("CNText {", "Text {")
title = re.sub(r"(?ms)^            Glow \{.*?^            \}", "", title)
if args.automatic:
    # Keep all six command nodes and the original parent bindings. The
    # native adapter must locate them without injected aliases or names.
    host = (here / "caption-row-host.qml.in").read_text(encoding="utf8").replace("// TITLE", title)
    args.output.mkdir(parents=True, exist_ok=False)
    if args.scaled:
        # Only the layout runs. The original masked/shadow effects are inactive
        # on this page. Omit their dependencies and keep the visual.data alias.
        dpi = "import QtQuick\n" + bodies[dpi_key].split('import "Animation"')[1]
        panel = bodies[panel_key]
        panel = ("import QtQuick\n" + panel[panel.index("Item {"):panel.index("    property alias hasShadow")] +
                 panel[panel.index("    property alias contentClip"):panel.index("    property alias shadowImage")] +
                 panel[panel.index("    Item {\n        id: visual"):panel.index("    BorderImage {")] + "}\n")
        (args.output / "DPIScale.qml").write_text(dpi, encoding="utf8")
        (args.output / "RoundedPanel.qml").write_text(panel, encoding="utf8")
        frame = source[source.index("        property int shadowMargin:"):source.index("        Rectangle {")]
        host = (host[:host.index("    Item {\n        id: dpiRoot")] + """    DPIScale {
        id: dpiRoot
        window: launcherWindow
        dpi: launcherWindow.dpi
        LayoutMirroring.enabled: launcherWindow.mirror
        LayoutMirroring.childrenInherit: true
        RoundedPanel {
            id: roundedPanel
            rounded: false
""" + frame + host[host.index("        Item {\n            id: titleBar"):])
    if args.input_controls:
        # Preserve keyboard, focus, mouse, touch, checked state and tooltips.
        # No installed plugins, analytics, image providers or effects are loaded.
        base = bodies[base_key].replace("import CNQml 1.0", "")
        base = base.replace("property ExclusiveGroup exclusiveGroup", "property QtObject exclusiveGroup")
        base = base.replace("BasicButtonEventListener.listenTo(rootItem);", "")
        icon = bodies[icon_key].replace("import Qt5Compat.GraphicalEffects", "")
        icon = icon.replace("source: icon\n", 'source: ""\n')
        stubs = {
            "BasicButton.qml": base, "SmallIconButton.qml": icon,
            "CNStyles.qml": """import QtQuick
QtObject {
    property var style: ({lightColor:"black", btnBGHoverColor:"gray", iconGlowColor:"transparent",
                          mousePressGlow:"white", whiteColor:"white", quickAnimationDuration:0})
}""",
            "Glow.qml": """import QtQuick
Item {
    property Item source
    property real radius
    property real spread
    property int samples
    property color color
    property bool transparentBorder
}""",
            "ColorOverlay.qml": "import QtQuick\nItem { property Item source; property string color }",
        }
        for name, body in stubs.items():
            (args.output / name).write_text(body, encoding="utf8", newline="\n")
        host = host[:host.index("    component SmallIconButton:")] + """    property bool keyboardUsed: false
    function showTooltip(text) {}
    function hideTooltip() {}
""" + host[host.index("    QtObject {"):]
        host = host.replace("id: shell", """id: shell
        function updateAnalyticsData() {}
        function updateAnalyticsSupportedState() {}""")
    (args.output / "Fixture.qml").write_text(host, encoding="utf8", newline="\n")
    (args.output / "input.json").write_text(json.dumps({
        "source": sample["name"], "sourceSha256": digest,
        "wrapperDigests": [dpi_key, panel_key] if args.scaled else [],
        "inputDigests": [base_key, icon_key] if args.input_controls else [],
        "scope": "Original anchors, mixed Row and hit bindings. Services and effects substituted. " +
                 ("Original input handlers without native listener." if args.input_controls else "Icon controls substituted.")
    }, indent=2) + "\n", encoding="utf8")
    raise SystemExit(0)

start = title.index("            Row {\n                id: captionButtonRow")
items = re.findall(r"(?ms)^                SmallIconButton \{.*?^                \}", title[start:])
if len(items) != 6:
    raise ValueError("Expected the mixed six-command row")
# In the opt-in host the old accessibility handler is owned by the
# application. A cached peer can still send Press to a disabled Item.
for i in range(3, 6):
    items[i] = items[i].replace("Accessible.onPressAction: {",
                                "Accessible.onPressAction: {\n                        if (!visible || !enabled) return")
header = title[:start].replace("id: titleBar", """id: titleBar
            property alias redSource: closeButton
            property alias yellowSource: minButton
            property alias greenSource: maxButton""")
# Swap centre/edge anchors as a single state. Setting one before clearing
# the other can permanently stretch the logo and its native exclusion.
header = header.replace("iconCenter ? undefined : parent.left",
                        "captionButtonRow.leading ? captionButtonRow.right : parent.left")
header = header.replace("anchors.horizontalCenter: iconCenter ? parent.horizontalCenter : undefined",
                        """states: State {
                    when: iconCenter
                    AnchorChanges {
                        target: logoButton
                        anchors.left: undefined
                        anchors.horizontalCenter: titleBar.horizontalCenter
                    }
                }""")
header = header.replace("iconCenter ? parent.left : logoButton.right",
                        "iconCenter ? (captionButtonRow.leading ? captionButtonRow.right : parent.left) : logoButton.right")
# When mirrored, the original logo is already on the right. Constrain the
# non-centred text between that logo and the physical-left row.
header = header.replace("iconCenter ? logoButton.left : undefined",
                        "iconCenter ? logoButton.left : captionButtonRow.engaged && captionButtonRow.mirrored ? captionButtonRow.left : undefined")
header += """
            InlineCaptionRow {
                id: captionButtonRow
                ownerWindow: launcherWindow
                frameFlags: launcherWindow.windowMode
                useLights: launcherWindow.takeover && launcherWindow.width >= launcherWindow.room
                closeButton: titleBar.redSource
                minimizeButton: titleBar.yellowSource
                maximizeRestoreButton: titleBar.greenSource
                closeEnabled: launcherWindow.canClose
                minimizeEnabled: true
                maximizeRestoreEnabled: true
                onCloseRequested: titleBar.redSource.buttonClicked()
                onMinimizeRequested: titleBar.yellowSource.buttonClicked()
                onMaximizeRestoreRequested: titleBar.greenSource.buttonClicked()
                tools: [
""" + ",\n".join(items[:3]) + """
                ]
                commands: [
""" + ",\n".join(items[3:]).replace("id: closeButton", "id: closeButton\n                    enabled: launcherWindow.canClose") + """
                ]
            }
        }
"""
host = (here / "caption-row-host.qml.in").read_text(encoding="utf8").replace("// TITLE", header)
out = args.output
out.mkdir(parents=True, exist_ok=False)
(out / "Fixture.qml").write_text(host, encoding="utf8", newline="\n")
shutil.copyfile(here / "caption-row-test.qml", out / "tst_caption.qml")
module = here.parents[1] / "InlineCaptionRow.qml"
shutil.copyfile(module, out / module.name)
(out / "input.json").write_text(json.dumps({
    "source": sample["name"], "sourceSha256": digest,
    "moduleSha256": hashlib.sha256(module.read_bytes()).hexdigest(),
    "scope": "Local title Item with three original rect bindings. Button controls, native window, effects and services are test substitutes."
}, indent=2) + "\n", encoding="utf8")
