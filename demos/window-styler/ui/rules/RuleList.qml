import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../components"
import "../components/Palette.js" as Colors

ColumnLayout {
    id: root

    required property var rules
    required property int selectedIndex

    signal selected(int index)
    signal addRequested()
    required property bool active

    spacing: 8

    ListView {
        id: list
        objectName: "ruleList"
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.topMargin: 0
        clip: true
        spacing: 4
        model: root.rules
        currentIndex: root.selectedIndex
        ScrollBar.vertical: ScrollBar {}

        delegate: ItemDelegate {
            id: entry
            required property var modelData
            required property int index
            readonly property string scope: modelData.kind === 1 ? "进程" : "窗口类"

            width: list.width
            implicitHeight: index === 0 ? 42 : 55
            leftPadding: 44
            rightPadding: 10
            hoverEnabled: true
            Accessible.name: index === 0 ? "全局规则" : scope + " " + modelData.pattern
            Accessible.selected: root.active && root.selectedIndex === index
            onClicked: root.selected(index)

            background: Rectangle {
                Text {
                    anchors.left: parent.left
                    anchors.leftMargin: 13
                    anchors.verticalCenter: parent.verticalCenter
                    text: entry.index === 0 ? "\uE774" : entry.modelData.kind === 1 ? "\uE71D" : "\uE737"
                    color: Colors.text
                    font { family: "Segoe Fluent Icons"; pixelSize: 17 }
                }
                Rectangle {
                    visible: entry.Accessible.selected
                    width: 3
                    height: 18
                    radius: 2
                    anchors.verticalCenter: parent.verticalCenter
                    color: Colors.accent
                }
                radius: 5
                color: root.active && entry.index === root.selectedIndex ? Colors.accentSoft
                    : entry.hovered ? Colors.hover : "transparent"
                border.color: entry.visualFocus ? Colors.focus : "transparent"
            }

            contentItem: Column {
                spacing: 3
                Text {
                    width: parent.width
                    text: entry.index === 0 ? "全局规则" : entry.modelData.pattern
                    elide: Text.ElideRight
                    color: Colors.text
                    font.pixelSize: 14
                    font.weight: Font.Normal
                }
                Text {
                    visible: entry.index !== 0
                    text: entry.scope + (entry.modelData.inject ? "" : " · 已停用")
                    color: Colors.muted
                    font.pixelSize: 11
                }
            }
        }
    }

    WCButton {
        objectName: "addRuleButton"
        Layout.fillWidth: true
        text: "＋  添加规则"
        onClicked: root.addRequested()
    }
}
