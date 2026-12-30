import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Window
import "Palette.js" as Colors

Row {
    id: strip
    required property Window ownerWindow
    readonly property bool maximized: ownerWindow.visibility === Window.Maximized
    LayoutMirroring.enabled: false
    LayoutMirroring.childrenInherit: true
    spacing: 0

    // Keep delegates and their focus alive when the green command changes.
    Repeater {
        model: 3
        delegate: Button {
            id: key
            required property int index
            objectName: ["captionClose", "captionMinimize", "captionZoom"][index]
            readonly property string glyph: index === 0 ? "×" : index === 1 ? "−" : "+"
            width: 20
            height: 26
            padding: 0
            hoverEnabled: true
            Accessible.name: index === 0 ? "关闭" : index === 1 ? "最小化" : strip.maximized ? "恢复大小" : "最大化"
            onClicked: {
                if (index === 0) strip.ownerWindow.close()
                else if (index === 1) strip.ownerWindow.showMinimized()
                else if (strip.maximized) strip.ownerWindow.showNormal()
                else strip.ownerWindow.showMaximized()
            }
            background: Item {
                Rectangle {
                    anchors.centerIn: parent
                    width: 12
                    height: 12
                    radius: 6
                    readonly property color tint: strip.ownerWindow.active ? ["#ff5f57", "#ffbd2e", "#28c840"][key.index] : "#b5b5b5"
                    color: !key.enabled ? "#969696" : key.down ? Qt.darker(tint, 1.3) : tint
                    border.color: key.visualFocus ? Colors.accent : Qt.darker(color, 1.17)
                }
            }
            contentItem: Text {
                text: key.hovered || key.down || key.visualFocus ? key.glyph : ""
                color: "#29364A"
                font.pixelSize: 11
                horizontalAlignment: Text.AlignHCenter
                verticalAlignment: Text.AlignVCenter
            }
        }
    }
}
