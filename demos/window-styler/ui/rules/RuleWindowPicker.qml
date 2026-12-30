import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../components"
import "../components/Palette.js" as Colors

Popup {
    id: root
    objectName: "ruleWindowPicker"

    required property var windows
    signal ruleAdded(int kind, string pattern)

    anchors.centerIn: parent
    modal: true
    focus: true
    padding: 20
    width: Math.min(560, parent.width - 32)
    height: Math.min(510, parent.height - 32)
    closePolicy: Popup.CloseOnEscape

    property string selectedHandle: ""
    property string creationError: ""
    readonly property var selectedWindow: windows.find(window => window.handle === selectedHandle)
    readonly property var orderedWindows: [...windows].sort((a, b) =>
        Number(!!b.recentForeground) - Number(!!a.recentForeground) ||
        (a.title || a.className).localeCompare(b.title || b.className))

    onSelectedHandleChanged: creationError = ""

    onOpened: {
        creationError = ""
        manual.clear()
        targetKind.currentIndex = 0
        selectedHandle = orderedWindows.length ? orderedWindows[0].handle : ""
        windowsList.forceActiveFocus()
    }
    onOrderedWindowsChanged: {
        if (opened && !selectedWindow && orderedWindows.length)
            selectedHandle = orderedWindows[0].handle
    }

    background: Rectangle {
        color: Colors.surface
        border.color: Colors.border
        radius: 14
    }

    contentItem: ColumnLayout {
        spacing: 12
        RowLayout {
            Layout.fillWidth: true
            Text {
                Layout.fillWidth: true
                text: "添加规则"
                color: Colors.text
                font { pixelSize: 20; weight: Font.DemiBold }
            }
            WCButton {
                text: "刷新"
                onClicked: Backend.command("refresh")
            }
        }

        TextField {
            id: manual
            Layout.fillWidth: true
            implicitHeight: 36
            leftPadding: 12
            placeholderText: targetKind.currentIndex === 0 ? "输入窗口类名，或从下方选择窗口" : "输入进程文件名（如 notepad.exe），或从下方选择窗口"
            placeholderTextColor: Colors.muted
            Accessible.name: placeholderText
            maximumLength: 255
            color: Colors.text
            selectByMouse: true
            onTextChanged: root.creationError = ""
            background: Rectangle {
                color: Colors.background
                radius: 5
                border.color: manual.activeFocus ? Colors.accent : Colors.border
            }
        }
        ListView {
            id: windowsList
            Layout.fillWidth: true
            Layout.fillHeight: true
            clip: true
            reuseItems: true
            spacing: 3
            model: root.orderedWindows
            ScrollBar.vertical: ScrollBar {}

            delegate: ItemDelegate {
                id: entry
                required property var modelData
                width: windowsList.width
                implicitHeight: 57
                hoverEnabled: true
                Accessible.name: modelData.title || modelData.className
                Accessible.selected: modelData.handle === root.selectedHandle
                onClicked: { manual.clear(); root.selectedHandle = modelData.handle }

                background: Rectangle {
                    radius: 7
                    color: entry.modelData.handle === root.selectedHandle ? Colors.accentSoft
                        : entry.hovered ? Colors.hover : Colors.surface
                    border.color: entry.visualFocus ? Colors.focus : "transparent"
                }
                contentItem: Column {
                    spacing: 4
                    Text {
                        width: parent.width
                        text: entry.modelData.title || entry.modelData.className
                        color: Colors.text
                        elide: Text.ElideRight
                        font { pixelSize: 14; weight: Font.DemiBold }
                    }
                    Text {
                        width: parent.width
                        text: [entry.modelData.processName, entry.modelData.className].filter(Boolean).join(" · ")
                        color: Colors.muted
                        elide: Text.ElideRight
                        font.pixelSize: 12
                    }
                }
            }
        }

        Text {
            visible: !root.orderedWindows.length
            Layout.fillWidth: true
            text: "当前没有可选窗口"
            color: Colors.muted
            font.pixelSize: 13
        }

        Text {
            visible: !!root.creationError
            Layout.fillWidth: true
            text: root.creationError
            color: Colors.danger
            wrapMode: Text.Wrap
        }

        RowLayout {
            Layout.fillWidth: true
            WCCombo {
                id: targetKind
                model: ["匹配窗口类", "匹配进程"]
                onActivated: { manual.clear(); root.creationError = "" }
                Accessible.name: "规则匹配范围"
            }
            Item { Layout.fillWidth: true }
            WCButton {
                text: "取消"
                onClicked: root.close()
            }
            WCButton {
                objectName: "confirmRuleButton"
                readonly property string pattern: manual.text.trim() || (root.selectedWindow
                    ? (targetKind.currentIndex === 0 ? root.selectedWindow.className : (root.selectedWindow.processName || ""))
                    : "")
                text: "创建规则"
                accent: true
                enabled: !!pattern
                onClicked: {
                    const kind = targetKind.currentIndex === 0 ? 2 : 1
                    if (Backend.addRule(kind, pattern)) {
                        root.ruleAdded(kind, pattern)
                        root.close()
                    } else {
                        root.creationError = Backend.state.status
                    }
                }
            }
        }
    }
}
