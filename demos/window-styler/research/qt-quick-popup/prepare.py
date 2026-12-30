"""Stage three unmodified local Qt Quick components with test-only dependencies."""
from pathlib import Path
import argparse
import shutil

parser = argparse.ArgumentParser()
parser.add_argument("controls", type=Path, help="Installed StudioControls QML directory")
parser.add_argument("output", type=Path, help="New private test directory outside the install")
args = parser.parse_args()
out = args.output
out.mkdir(parents=True, exist_ok=False)
for filename in ("PopupDialog.qml", "IconIndicator.qml", "ToolTipArea.qml"):
    shutil.copyfile(args.controls / filename, out / filename)


def write(name, content):
    path = out / name
    path.parent.mkdir(exist_ok=True)
    path.write_text(content.strip() + "\n", encoding="utf-8")


write("StudioTheme/qmldir", """
module StudioTheme
singleton Values 1.0 Values.qml
singleton Constants 1.0 Constants.qml
ControlStyle 1.0 ControlStyle.qml
""")
write("StudioTheme/ControlStyle.qml", "import QtQuick\nQtObject {}")
write("StudioTheme/Constants.qml", """
pragma Singleton
import QtQuick
QtObject {
    readonly property string colorPopupClose: "×"
    readonly property font iconFont: Qt.font({family: "Segoe UI"})
}
""")
write("StudioTheme/Values.qml", """
pragma Singleton
import QtQuick
QtObject {
    property ControlStyle controlStyle: ControlStyle {}
    property int titleBarHeight: 32
    property int border: 1
    property int popupMargin: 8
    property int myIconFontSize: 14
    property int linkControlWidth: 22
    property int linkControlHeight: 22
    property color themePopoutBackground: "white"
    property color themeTextColor: "black"
    property color themeLinkIndicatorColor: "gray"
    property color themeLinkIndicatorColorHover: "red"
    property color themeLinkIndicatorColorDisabled: "silver"
}
""")
write("StudioWindowManager/qmldir", """
module StudioWindowManager
singleton WindowManager 1.0 WindowManager.qml
""")
write("StudioWindowManager/WindowManager.qml", """
pragma Singleton
import QtQuick
QtObject {
    signal focusWindowChanged(var focusWindow)
    signal aboutToQuit()
    signal mainWindowVisibleChanged(bool value)
    function getScreenGeometry(point) { return Qt.rect(0, 0, Screen.width, Screen.height) }
}
""")
write("ScrollBar.qml", "import QtQuick.Controls.Basic as Basic\nBasic.ScrollBar {}")
write("TransientScrollBar.qml", """
import QtQuick.Controls.Basic
ScrollBar {
    property var style
    property bool show
    property bool isNeeded: size < 1
}
""")
write("ToolTipExt.qml", """
import QtQuick
QtObject {
    function hideText() {}
    function showText(owner, point, text) {}
}
""")
write("Fixture.qml", """
import QtQuick
import QtQuick.Controls.Basic
PopupDialog {
    id: fixture
    property int attempts: 0
    onClosing: function(event) { ++attempts; event.accepted = false }
    titleBar: TextField { objectName: "titleInput"; text: "keep" }
    Item { width: 160; height: 80 }
}
""")
