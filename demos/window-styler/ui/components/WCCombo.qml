import QtQuick
import QtQuick.Controls.Basic
import "Palette.js" as Colors

ComboBox {
    id: root

    implicitHeight: 34
    implicitWidth: 164
    hoverEnabled: true
    font.pixelSize: 14
    leftPadding: 12
    rightPadding: 32

    contentItem: Text {
        text: root.displayText
        font: root.font
        color: root.enabled ? Colors.text : Colors.inactive
        verticalAlignment: Text.AlignVCenter
        elide: Text.ElideRight
    }

    background: Rectangle {
        color: root.down ? Colors.pressed : root.hovered ? Colors.hover : Colors.surface
        border.color: root.visualFocus || root.popup.visible ? Colors.focus : Colors.border
        border.width: root.visualFocus || root.popup.visible ? 2 : 1
        radius: 5

        Behavior on color {
            enabled: root.visible
            ColorAnimation { duration: 115 }
        }
    }

    indicator: Item {
        x: root.width - 22
        anchors.verticalCenter: parent.verticalCenter
        width: 10
        height: 10
        rotation: root.popup.visible ? 180 : 0

        Behavior on rotation {
            enabled: root.visible
            NumberAnimation { duration: 140; easing.type: Easing.OutCubic }
        }

        Rectangle {
            x: 1
            y: 4
            width: 5
            height: 1.5
            radius: 1
            rotation: 45
            color: Colors.muted
        }
        Rectangle {
            x: 4
            y: 4
            width: 5
            height: 1.5
            radius: 1
            rotation: -45
            color: Colors.muted
        }
    }

    delegate: ItemDelegate {
        id: option
        required property int index
        required property string modelData

        width: ListView.view.width
        implicitHeight: 34
        highlighted: root.highlightedIndex === index
        hoverEnabled: true
        horizontalPadding: 9
        contentItem: Text {
            text: option.modelData
            color: option.index === root.currentIndex ? Colors.accent : Colors.text
            font: root.font
            verticalAlignment: Text.AlignVCenter
            elide: Text.ElideRight
        }
        background: Rectangle {
            color: option.highlighted || option.hovered ? Colors.accentSoft : "transparent"
            radius: 5
        }
    }

    popup: Popup {
        y: root.height + 4
        width: root.width
        height: Math.min(implicitHeight, root.Window.height - topMargin - bottomMargin)
        padding: 5
        topMargin: 6
        bottomMargin: 6

        // A reversed exit keeps its current opacity until the popup fully closes.
        property bool exiting: false
        onAboutToHide: exiting = true
        onClosed: exiting = false
        onAboutToShow: {
            if (!exiting)
                opacity = 0
            exiting = false
        }

        enter: Transition {
            NumberAnimation { property: "opacity"; to: 1; duration: 135; easing.type: Easing.OutCubic }
        }
        exit: Transition {
            NumberAnimation { property: "opacity"; to: 0; duration: 90; easing.type: Easing.InQuad }
        }

        contentItem: ListView {
            clip: true
            implicitHeight: contentHeight
            model: root.delegateModel
            currentIndex: root.highlightedIndex
            highlightMoveDuration: 0
            ScrollIndicator.vertical: ScrollIndicator {}
        }
        background: Rectangle {
            radius: 9
            color: Colors.surface
            border.color: Colors.border
        }
    }
}
