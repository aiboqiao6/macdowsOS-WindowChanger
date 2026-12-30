import QtQuick
import QtQuick.Controls

ApplicationWindow {
    id: host
    objectName: "QuickFrameFixture"
    width: 640
    height: 420
    visible: true
    title: "Quick frame"
    property int actions: 0
    property int closes: 0
    Button {
        objectName: "openPanel"
        text: "Open"
        onClicked: {
            host.actions++
            panel.show()
        }
    }
    Window {
        id: panel
        objectName: "ownedPanel"
        transientParent: host
        width: 380
        height: 240
        title: "Panel"
        onClosing: host.closes++
    }
}
