"""Stage a local direct title Column with inert window commands, without opening any URLs."""
import argparse
import json
import re
from pathlib import Path
from embedded import scan

parser = argparse.ArgumentParser()
parser.add_argument("report", type=Path)
parser.add_argument("output", type=Path)
args = parser.parse_args()
# A digest restricts this research fixture to the reviewed, locally installed QML.
# The production adapter only inspects live title structure and command roles.
digest = "b1f080ad918020c2332f55eeb4cc0a24224dcd46b6b44c6830e183654c486f55"
sample = json.loads(args.report.read_text(encoding="utf8"))["qml"]["candidates"][digest]["sources"][0]
titles = []
scan(Path(sample["file"]), dict(images=[], hashes=set(), candidates={}),
     lambda key, body: titles.append(body) if key == digest else None)
source = titles[0]
title = source[source.index("Column {"):]
title, replaced = re.subn(r'Qt\.openUrlExternally\("[^"]+"\)', 'linkwindow.help()', title)
if replaced != 1 or "openUrl" in title or title.count("IconButton {") != 5:
    raise ValueError("Unreviewed external action or title")
out = args.output
out.mkdir(parents=True, exist_ok=False)


def write(name, text):
    (out / name).write_bytes(text.encode("utf-8"))


write("qmldir", "singleton Style 1.0 Style.qml\n")
write("Style.qml", """pragma Singleton
import QtQuick
QtObject { property int titleBarHeight: 40; property color black48: "black" }
""")
# Keep a host-owned snapshot like the installed native caption cache. The
# fixture can detect an outdated region without performing any native writes.
write("NonClientAreaItem.qml", """import QtQuick
Item {
    property int rectId
    property rect published
    property int publications: 0
    function updateCaptionRect() {
        published = Qt.rect(x, y, width, height)
        ++publications
    }
}
""")
write("IconButton.qml", """import QtQuick
import QtQuick.Templates as T
T.AbstractButton {
    property string accessibleName
    property string tooltip
    text: accessibleName + "_button"
    property string spokenName: text
    property string spokenDescription: ""
    Accessible.name: spokenName
    Accessible.description: spokenDescription
    Accessible.role: Accessible.Button
    Accessible.ignored: !visible || opacity === 0
    Accessible.onPressAction: clicked()
    signal keyLeftPressed()
    signal keyRightPressed()
    signal keyDownPressed()
    Keys.onLeftPressed: keyLeftPressed()
    Keys.onRightPressed: keyRightPressed()
    Keys.onDownPressed: keyDownPressed()
    Keys.onReturnPressed: clicked()
    Keys.onEnterPressed: clicked()
}
""")
write("Title.qml", 'import QtQuick\nimport QtQuick.Window\nimport "."\n' + title)
write("Fixture.qml", """import QtQuick
import QtQuick.Window
Item {
    id: linkwindow
    anchors.fill: parent
    property bool mirror: false
    property bool hideTopBar: false
    property bool partial: false
    property int visibility: Window.Windowed
    property string calls: ""
    LayoutMirroring.enabled: mirror
    LayoutMirroring.childrenInherit: true
    function help() { calls += "H" }
    function notifyAppMinimized() { calls += "M" }
    function notifyAppClose() { calls += "C" }
    function topbarDownPressed() { calls += "D" }
    function setWindowFullScreen(flag) { visibility = Window.FullScreen; calls += "F" }
    function setWindowMaximized(flag) { visibility = Window.Maximized; calls += "X" }
    function setWindowNormal(flag) { visibility = Window.Windowed; calls += "R" }
    function showNormal() { visibility = Window.Windowed }
    Item {
        anchors.fill: parent
        Item { anchors.top: topMenubar.bottom; anchors.bottom: parent.bottom; width: parent.width }
        Item {
            id: topMenubar
            visible: !linkwindow.hideTopBar
            width: linkwindow.partial ? parent.width / 2 : parent.width
            height: visible ? topBar.height : 0
            Item {
                id: topBg
                width: parent.width
                height: topBar.height
                Rectangle { anchors.fill: parent }
                Item { anchors.fill: parent; MouseArea { anchors.fill: parent } }
            }
            Title { id: topBar; objectName: "directColumn"; width: parent.width }
            Rectangle { width: parent.width; height: 1; anchors.bottom: topBg.bottom }
        }
    }
}
""")
print(digest, "reviewed direct title, URL replaced by local counter")
