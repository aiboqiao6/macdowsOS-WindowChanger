import QtQuick
import QtQuick.Window
import QtTest
import "../../ui/components"

Item {
    Window {
        id: surface
        flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowSystemMenuHint | Qt.WindowMinMaxButtonsHint
        width: 520
        height: 320
        visible: true
        property int requests: 0
        onClosing: event => { ++requests; event.accepted = false }
        WindowLights { id: strip; ownerWindow: surface }
    }
    TestCase {
        name: "WindowLights"
        when: windowShown
        function test_layout() {
            const colors = ["#ff5f57","#ffbd2e","#28c840"]
            const roles = ["captionClose","captionMinimize","captionZoom"]
            compare(strip.width,60)
            for (let i=0;i<3;++i) {
                const key = findChild(strip,roles[i])
                verify(key !== null)
                compare(key.x,20*i)
                compare(key.width,20)
                const dot = key.background.children[0]
                compare(dot.width,12)
                compare(dot.height,12)
                compare(dot.radius,6)
                compare(dot.color.toString(),colors[i])
                key.enabled=false
                compare(dot.color.toString(),"#969696")
                key.enabled=true
                compare(dot.color.toString(),colors[i])
            }
        }
        function test_actions() {
            const green = findChild(strip,"captionZoom")
            green.forceActiveFocus(Qt.TabFocusReason)
            verify(green.focus)
            green.clicked()
            tryCompare(surface,"visibility",Window.Maximized)
            compare(findChild(strip,"captionZoom"),green)
            compare(green.Accessible.name,"恢复大小")
            verify(green.focus)
            green.clicked()
            tryCompare(surface,"visibility",Window.Windowed)
            compare(findChild(strip,"captionZoom"),green)
            compare(green.Accessible.name,"最大化")
            verify(green.focus)
            findChild(strip,"captionMinimize").clicked()
            tryCompare(surface,"visibility",Window.Minimized)
            surface.showNormal()
            tryCompare(surface,"visibility",Window.Windowed)
            findChild(strip,"captionClose").clicked()
            tryCompare(surface,"requests",1)
            verify(surface.visible)
        }
    }
}
