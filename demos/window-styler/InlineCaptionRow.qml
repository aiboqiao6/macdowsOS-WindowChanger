// Opt-in replacement for a trailing Qt Quick Row whose host already binds
// its input exclusion to the Row. The title and all hit regions stay host-owned.
import QtQuick
import QtQuick.Window
import QtQuick.Templates as T

Row {
    id: bar
    required property Window ownerWindow
    // QWindow::flags has no NOTIFY signal in Qt 6.4. Bind both this input
    // and the window flags to the same observable host property.
    required property int frameFlags
    required property bool useLights
    required property Item closeButton
    property Item minimizeButton
    property Item maximizeRestoreButton
    // Supply the same capability bindings as the original commands. Reading
    // effective enabled from a child of a disabled parent would be circular.
    required property bool closeEnabled
    property bool minimizeEnabled: false
    property bool maximizeRestoreEnabled: false
    property alias tools: auxiliary.data
    property alias commands: originals.data
    signal closeRequested()
    signal minimizeRequested()
    signal maximizeRestoreRequested()

    function ownsCaption(flags) {
        return (flags & Qt.FramelessWindowHint) !== 0 &&
            !(flags & (Qt.WindowTransparentForInput | Qt.WindowDoesNotAcceptFocus))
    }
    readonly property bool mirrored: LayoutMirroring.enabled
    readonly property bool engaged: stateGuard.completed && useLights && ownerWindow &&
        Window.window === ownerWindow && ownerWindow.visibility !== Window.FullScreen &&
        ownsCaption(frameFlags) &&
        parent && parent.width > 0 && height >= red.implicitHeight &&
        closeButton && closeButton.parent === originals &&
        (!minimizeButton || (minimizeButton !== closeButton && minimizeButton.parent === originals)) &&
        (!maximizeRestoreButton || (maximizeRestoreButton !== closeButton &&
            maximizeRestoreButton !== minimizeButton && maximizeRestoreButton.parent === originals)) &&
        originals.children.length === 1 + Number(!!minimizeButton) + Number(!!maximizeRestoreButton)
    // The parent owns any logo or title text beside this Row. In a mirrored
    // header its logical right anchor already lies at the physical left edge.
    readonly property bool leading: engaged && !mirrored
    anchors.right: parent ? parent.right : undefined
    anchors.verticalCenter: parent ? parent.verticalCenter : undefined
    height: parent ? parent.height : 0
    layoutDirection: engaged && mirrored ? Qt.RightToLeft : Qt.LeftToRight
    states: State {
        when: bar.leading
        AnchorChanges { target: bar; anchors.left: bar.parent.left; anchors.right: undefined }
    }

    QtObject {
        id: stateGuard
        property bool completed: false
        property int revision: 0
        function invalidate() { ++revision }
    }
    Component.onCompleted: stateGuard.completed = true
    onEngagedChanged: stateGuard.invalidate()
    onMirroredChanged: stateGuard.invalidate()
    onWidthChanged: stateGuard.invalidate()
    onHeightChanged: stateGuard.invalidate()
    onOwnerWindowChanged: stateGuard.invalidate()
    onFrameFlagsChanged: stateGuard.invalidate()
    onParentChanged: stateGuard.invalidate()
    Connections {
        target: bar.ownerWindow
        function onVisibilityChanged() { stateGuard.invalidate() }
        function onActiveChanged() { stateGuard.invalidate() }
    }

    component Lamp: T.Button {
        id: lamp
        required property Item source
        required property bool permitted
        required property color tint
        required property int role
        hoverEnabled: true
        readonly property bool feedbackValid: pressedAt < 0 || pressedAt === stateGuard.revision
        property int pressedAt: -1
        implicitHeight: 20
        implicitWidth: 20
        height: bar.height
        visible: !!source
        enabled: permitted && !!source && bar.engaged
        Accessible.name: source ? source.Accessible.name : ""
        Accessible.description: source ? source.Accessible.description : ""
        Accessible.onPressAction: if (visible && enabled && !pressed && pressedAt < 0) clicked()
        background: Item {
            Rectangle {
                id: disk
                anchors.centerIn: parent
                implicitWidth: Math.min(12, parent.width, parent.height)
                implicitHeight: implicitWidth
                radius: width / 2
                readonly property bool live: lamp.enabled && lamp.visible && lamp.feedbackValid
                readonly property bool held: live && lamp.down
                readonly property bool marked: live && (lamp.pressed ? held : lamp.hovered)
                readonly property color baseTint: lamp.Window.active ? lamp.tint : "#b5b5b5"
                color: !lamp.enabled ? "#969696" : held ? Qt.darker(baseTint, 1.3) : baseTint
                Item {
                    anchors.centerIn: parent
                    visible: disk.marked
                    rotation: lamp.role === 0 ? 45 : 0
                    scale: disk.width / 12
                    Rectangle {
                        anchors.centerIn: parent
                        width: 7; height: 1.35; radius: 0.675
                        color: "#4c3f31"
                    }
                    Rectangle {
                        anchors.centerIn: parent
                        visible: lamp.role !== 1
                        width: 1.35; height: 7; radius: 0.675
                        color: "#4c3f31"
                    }
                }
            }
        }
        onPressed: pressedAt = stateGuard.revision
        onCanceled: pressedAt = -1
        onSourceChanged: stateGuard.invalidate()
        onPermittedChanged: stateGuard.invalidate()
        signal accepted()
        onClicked: {
            const stale = pressedAt >= 0 && pressedAt !== stateGuard.revision
            pressedAt = -1
            if (stale || !visible || !enabled || !bar.engaged || !bar.ownerWindow.visible ||
                !bar.ownsCaption(bar.ownerWindow.flags) || originals.visible || originals.enabled ||
                !source || source.parent !== originals)
                return
            accepted()
        }
    }
    Row {
        id: lights
        objectName: "macdowsTitleLights"
        leftPadding: 8
        LayoutMirroring.enabled: false
        LayoutMirroring.childrenInherit: true
        visible: bar.engaged
        enabled: bar.engaged
        height: bar.height
        Lamp {
            id: red
            source: bar.closeButton
            permitted: bar.closeEnabled
            role: 0
            tint: "#ff5f57"
            onAccepted: bar.closeRequested()
        }
        Lamp {
            source: bar.minimizeButton
            permitted: bar.minimizeEnabled
            role: 1
            tint: "#ffbd2e"
            onAccepted: bar.minimizeRequested()
        }
        Lamp {
            source: bar.maximizeRestoreButton
            permitted: bar.maximizeRestoreEnabled
            role: 2
            tint: "#28c840"
            onAccepted: bar.maximizeRestoreRequested()
        }
    }
    Row { id: auxiliary; height: bar.height }
    Row {
        id: originals
        height: bar.height
        visible: !bar.engaged
        enabled: !bar.engaged
    }
}
