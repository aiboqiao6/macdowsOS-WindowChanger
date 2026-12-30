import QtQuick
import QtTest
import "../../ui/components"

Item {
    width: 440
    height: 320
    WCCombo {
        id: combo
        model: ["One", "Two", "Three"]
    }
    TestCase {
        name: "PopupMotion"
        when: windowShown
        function test_reverseDuringEntry() {
            const popup = combo.popup
            popup.open()
            tryVerify(() => popup.opacity > 0 && popup.opacity < 1, 500)
            const before = popup.opacity
            popup.close()
            verify(popup.opacity <= before)
            tryCompare(popup, "visible", false)
            popup.open()
            verify(popup.opacity < 1)
            tryCompare(popup, "opened", true)
            compare(popup.opacity, 1)
            popup.close()
            tryCompare(popup, "visible", false)
        }
        function test_reverseDuringExit() {
            const popup = combo.popup
            popup.open()
            tryCompare(popup, "opened", true)
            compare(popup.opacity, 1)
            popup.close()
            tryVerify(() => popup.opacity < 1, 500)
            const before = popup.opacity
            verify(before > 0 && popup.visible)
            popup.open()
            verify(popup.opacity >= before, "reopen dropped from " + before + " to " + popup.opacity)
            tryCompare(popup, "opened", true)
            compare(popup.opacity, 1)
            popup.close()
            tryCompare(popup, "visible", false)
            popup.open()
            verify(popup.opacity < 1, "fresh open should animate")
            tryCompare(popup, "opened", true)
            compare(popup.opacity, 1)
            popup.close()
            tryCompare(popup, "visible", false)
        }
    }
}
