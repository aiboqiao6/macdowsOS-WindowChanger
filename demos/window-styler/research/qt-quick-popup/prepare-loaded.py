"""Stage the inspected local title Item unmodified, with inert test services."""
import argparse
import json
from pathlib import Path
import re
from embedded import scan

parser = argparse.ArgumentParser()
parser.add_argument("report", type=Path)
parser.add_argument("output", type=Path)
parser.add_argument("--async-title", action="store_true")
parser.add_argument("--switch-title", action="store_true")
args = parser.parse_args()
# Only the reviewed component can be run with this set of test doubles.
digest = "505b1031370df1d04eb07d3c2260336203b5d1c0e88c39b511944c7cf9caeeee"
samples = json.loads(args.report.read_text(encoding="utf-8"))["candidates"][digest]["sources"]
simple_digest = "bee05cc9d8fefa251f90d62b9657d20c3c6049377042910277aedadfa52e9cb7"
source = {}
reviewed = {digest, simple_digest} if args.switch_title else {digest}
scan(Path(samples[0]["file"]), dict(images=[], hashes=set(), candidates={}),
     lambda key, text: source.update({key: text}) if key in reviewed else None)
item = re.search(r"(?ms)^    Item \{\s+id: windowTitleBar\b.*?^    \}\r?$", source[digest])
if not item or "id: closeButton" not in item[0]:
    raise ValueError("Missing original title")
out = args.output
out.mkdir(parents=True, exist_ok=False)


def write(name, text):
    (out / name).write_bytes(text.encode("utf-8"))


types = {
    "RsxStyle": 'property int titleBarHeight: 40; property color black48: "black"',
    "UIModes": "enum Mode { UIMode_Window }",
    "AthenaID": "enum Kind { Actions }",
    "AthenaFeatureIds": "enum Kind { AFID_ACTION_ACTION }",
}
write("qmldir", "".join(f"singleton {name} 1.0 {name}.qml\n" for name in types))
for name, props in types.items():
    write(name + ".qml", "pragma Singleton\nimport QtQuick\nQtObject { " + props + " }\n")
write("NonClientAreaItem.qml", "import QtQuick\nItem { property int rectId }\n")
write("IconButton.qml", """import QtQuick
import QtQuick.Templates as T
T.AbstractButton {
    property string automationName
    property string tooltip
    // Mirror the IconButton label and inherited BaseButton Press handler.
    Accessible.name: tooltip
    Accessible.role: Accessible.Button
    Accessible.ignored: !visible || opacity === 0
    Accessible.onPressAction: clicked()
}
""")
template = """import QtQuick
import "."
Column {
    id: column
    width: parent.width
    property int calls: 0
    property bool wizard: false
    signal closeButtonClicked()
    onCloseButtonClicked: calls++
    property QtObject shellx: QtObject {
        property bool isSidebar: false
        property bool isWizard: column.wizard
        property int uiMode: UIModes.UIMode_Window
        property string helpUrl: "help"
    }
    property QtObject systeminfo: QtObject {
        property bool isbugtoolinstalled: true
        function launchBugtoolApp() { column.calls += 10000 }
    }
    property QtObject athena: QtObject { function updateAnalyticsData(a,b,c,d) {} }
    property QtObject browser: QtObject { function openUrl(url) { column.calls += 1000 } }
    property QtObject rsxwindow: QtObject {
        function notifyLifecycleMinimized() { column.calls += 10 }
        function notifyLifecycleClose() { column.calls += 2 }
    }
    property QtObject launcherWindow: QtObject {
        property bool isWindowMaximzied: false
        function showMaximized() { isWindowMaximzied = true; column.calls += 100 }
        function showNormal() { isWindowMaximzied = false; column.calls += 200 }
    }
"""
write("Title.qml", template + item[0] + "\n}\n")
if args.switch_title:
    simple = re.search(r"(?ms)^    Item\s*\{\s+id: wndTitleBarSimple\b.*?^    \} +//Item: wndTitleBarSimple", source[simple_digest])
    if not simple or "rsxwindow.notifyLifecycleClose()" not in simple[0]:
        raise ValueError("Missing simple title")
    write("Simple.qml", template + simple[0] + "\n}\n")
    print(simple_digest, len(simple[0]), "simple title characters")
write("Fixture.qml", """import QtQuick
Item {
    anchors.fill: parent
    Item {
        anchors.fill: parent
        Loader {
            id: topBar
            asynchronous: ASYNC_TITLE
            objectName: "loader"
            width: parent.width
            source: "Title.qml"
        }
    }
}
""".replace("ASYNC_TITLE", "true" if args.async_title else "false"))
print(digest, len(item[0]), "title characters")
