import QtQuick
import QtQuick.Controls.Basic
import "Palette.js" as Colors

Button {
    id: root

    property bool accent: false
    property bool destructive: false

    implicitHeight: 34
    horizontalPadding: 15
    hoverEnabled: true
    font.pixelSize: 14
    font.weight: Font.Normal

    contentItem: Text {
        text: root.text
        color: !root.enabled ? Colors.inactive : root.accent ? "white" : root.destructive ? Colors.danger : Colors.text
        font: root.font
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }
    background: Rectangle {
        radius: 5
        color: !root.enabled ? Colors.hover
            : root.accent ? (root.down ? Colors.accentPressed : root.hovered ? Colors.accentHover : Colors.accent)
            : root.destructive && (root.down || root.hovered) ? Colors.dangerSoft
            : root.down ? Colors.pressed : root.hovered ? Colors.hover : Colors.surface
        border.color: root.visualFocus ? Colors.focus
            : root.accent && root.enabled ? "transparent" : Colors.border
        border.width: root.visualFocus ? 2 : 1

        Behavior on color {
            enabled: root.visible
            ColorAnimation { duration: root.down ? 75 : 120 }
        }
    }
}
