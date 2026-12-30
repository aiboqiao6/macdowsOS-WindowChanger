import QtQuick
import QtQuick.Controls.Basic
import "Palette.js" as Colors

Switch {
    id: root

    implicitWidth: 42
    implicitHeight: 26
    padding: 0
    hoverEnabled: true

    indicator: Rectangle {
        implicitWidth: 40
        implicitHeight: 22
        x: (root.width - width) / 2
        y: (root.height - height) / 2
        radius: height / 2
        color: root.checked ? (root.hovered ? Colors.accentHover : Colors.accent)
            : root.hovered ? Colors.hover : "transparent"
        border.color: root.visualFocus ? Colors.focus : root.checked ? "transparent" : Colors.muted
        border.width: root.visualFocus ? 2 : 1

        Behavior on color {
            enabled: root.visible
            ColorAnimation { duration: 150 }
        }

        Rectangle {
            width: root.hovered ? 16 : 14
            height: width
            radius: 8
            x: root.checked ? parent.width - width - 4 : 4
            anchors.verticalCenter: parent.verticalCenter
            color: root.checked ? Colors.surface : Colors.muted

            Behavior on x {
                enabled: root.visible
                NumberAnimation { duration: 160; easing.type: Easing.OutCubic }
            }
        }
    }
    contentItem: Item {}
}
