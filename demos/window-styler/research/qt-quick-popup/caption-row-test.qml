import QtQuick
import QtQuick.Window
import QtTest

Item {
    Component { id: factory; Fixture {} }
    Component { id: extra; Item { width: 24; height: 24 } }
    Component {
        id: single
        Window {
            id: tool
            property int windowMode: Qt.FramelessWindowHint | Qt.Dialog
            flags: windowMode
            width: 420
            height: 180
            visible: true
            property bool requested: true
            property int calls: 0
            property alias actions: header.row
            Item {
                id: header
                width: parent.width
                height: 32
                property alias row: closeRow
                property alias command: nativeKey
                InlineCaptionRow {
                    id: closeRow
                    ownerWindow: tool
                    frameFlags: tool.windowMode
                    useLights: tool.requested
                    closeButton: header.command
                    closeEnabled: true
                    onCloseRequested: ++tool.calls
                    commands: Item {
                        id: nativeKey
                        width: 32
                        height: 32
                        Accessible.name: "Close tool"
                    }
                }
            }
        }
    }
    TestCase {
        name: "BoundCaptionRow"
        when: windowShown
        function createHost(args) {
            const win = createTemporaryObject(factory, null, args)
            verify(win)
            tryCompare(win.actions, "engaged", true)
            verify(waitForItemPolished(win.actions))
            return win
        }
        function press(item) { mouseClick(item, item.width / 2, item.height / 2) }
        function inspect(win, tag) {
            const row = win.actions, strip = findChild(row, "macdowsTitleLights")
            verify(row.engaged && strip.visible && strip.enabled)
            compare(strip.children.length, 3)
            const colors = ["#ff5f57", "#ffbd2e", "#28c840"]
            for (let i = 0; i < strip.children.length; ++i) {
                const key = strip.children[i]
                compare(key.background.children[0].color.toString(), key.enabled ? colors[i] : "#969696")
                compare(key.width, 20)
                compare(key.background.children[0].width, 12)
                compare(key.background.children[0].height, 12)
            }
            verify(!row.closeButton.visible && !row.closeButton.enabled)
            verify(!row.minimizeButton.visible && !row.minimizeButton.enabled)
            verify(!row.maximizeRestoreButton.visible && !row.maximizeRestoreButton.enabled)
            const red = strip.children[0]
            compare(red.mapToItem(win.contentItem, red.width / 2, 0).x, 18, tag)
            compare(win.captionButtonRect.x, 0)
            compare(win.captionButtonRect.width, row.width * win.dpi)
            compare(win.captionLogoRect.x, win.logo.x * win.dpi)
            compare(win.logo.width, 80)
            compare(win.captionLogoRect.width, 80 * win.dpi)
            verify(win.logo.x + win.logo.width <= win.width)
            for (const key of [red, strip.children[1], strip.children[2], win.brand, win.help, win.feedback]) {
                if (!key.visible) continue
                const point = key.mapToItem(win.contentItem, key.width / 2, key.height / 2)
                const exclusion = win.captionButtonRect
                verify(point.x * win.dpi >= exclusion.x && point.x * win.dpi < exclusion.x + exclusion.width)
            }
            compare(win.captionRect.width, win.width * win.dpi)
            verify(win.logo.x >= row.width, tag + " logo")
            verify(win.label.x >= row.width, tag + " label")
            verify(red.x < strip.children[1].x && strip.children[1].x < strip.children[2].x)
            console.log(tag, "left", red.mapToItem(win.contentItem, 0, 0).x,
                        "originals", row.closeButton.visible, row.closeButton.enabled,
                        "exclusions", win.captionButtonRect, win.captionLogoRect)
            return strip
        }
        function test_mixed() {
            const win = createHost({})
            const row = win.actions
            const strip = inspect(win, "first")
            for (let role = 0; role < 3; ++role) {
                const key = strip.children[role], disk = key.background.children[0]
                const glyph = disk.children[0]
                mouseMove(key, key.width / 2, key.height / 2)
                tryCompare(glyph, "visible", true)
                compare(glyph.rotation, role === 0 ? 45 : 0)
                compare(glyph.children[1].visible, role !== 1)
                const idle = disk.color.toString()
                mousePress(key, key.width / 2, key.height / 2)
                verify(disk.held && disk.color.toString() !== idle)
                mouseMove(key, key.width / 2, key.height + 10, -1, Qt.LeftButton)
                verify(!disk.held && !glyph.visible)
                mouseRelease(key, key.width / 2, key.height + 10)
                compare(disk.color.toString(), idle)
                compare(win.calls, "")
            }
            for (let i = 0; i < strip.children.length; ++i) press(strip.children[i])
            for (const command of [win.brand, win.help, win.feedback, win.logo]) press(command)
            compare(win.calls, "close,minimize,toggle,oemLogoUrl,helpUrl,feedbackUrl,logoUrl,")
            win.calls = ""
            const red = strip.children[0]
            for (const key of [row.closeButton, row.minimizeButton, row.maximizeRestoreButton])
                key.Accessible.pressAction()
            compare(win.calls, "")
            mousePress(red)
            red.Accessible.pressAction()
            compare(win.calls, "")
            win.feedbackUrl = ""
            waitForRendering(row)
            mouseRelease(red)
            compare(win.calls, "")
            win.feedbackUrl = "test"
            waitForRendering(row)
            red.Accessible.pressAction()
            compare(win.calls, "close,")
            win.calls = ""
            mousePress(red)
            win.mirror = true
            waitForRendering(row)
            mouseRelease(red)
            compare(win.calls, "")
            compare(inspect(win, "mirrored"), strip)
            win.editor.select(1, 5)
            win.feedbackUrl = ""
            win.dpi = 1.5
            win.iconCenter = true
            waitForRendering(row)
            compare(inspect(win, "centered mirrored"), strip)
            verify(!win.feedback.visible)
            win.mirror = false
            waitForRendering(row)
            compare(inspect(win, "centered"), strip)
            compare(win.editor.selectedText, "eep ")
            win.canClose = false
            verify(!red.enabled)
            compare(red.background.children[0].color.toString(), "#969696")
            red.clicked()
            compare(win.calls, "")
            win.canClose = true
            win.width = 480
            tryCompare(row, "engaged", false)
            verify(!red.visible && row.closeButton.visible && row.closeButton.enabled)
            red.clicked()
            compare(win.calls, "")
            win.width = 900
            win.iconCenter = false
            win.feedbackUrl = "test"
            waitForRendering(row)
            compare(inspect(win, "restored space"), strip)
            press(win.logo)
            press(win.help)
            compare(win.calls, "logoUrl,helpUrl,")
            win.calls = ""
            win.takeover = false
            waitForRendering(row)
            verify(!red.visible && !red.enabled && row.closeButton.visible && row.closeButton.enabled)
            compare(row.x + row.width, win.width)
            compare(win.logo.x, 0)
            compare(win.logo.width, 80)
            compare(win.captionButtonRect.x, row.x * win.dpi)
            compare(win.captionButtonRect.width, row.width * win.dpi)
            press(row.closeButton)
            compare(win.calls, "close,")
            row.maximizeRestoreButton.Accessible.pressAction()
            compare(win.calls, "close,toggle,")
        }
        function test_close_only_and_rebuild() {
            const host = createHost({})
            const tool = createTemporaryObject(single, null, {transientParent:host})
            verify(tool)
            const row = tool.actions
            verify(waitForItemPolished(row))
            const strip = findChild(row, "macdowsTitleLights")
            const red = strip.children[0]
            verify(row.engaged && red.visible && !strip.children[1].visible && !strip.children[2].visible)
            compare(red.Accessible.name, "Close tool")
            compare(red.mapToItem(tool.contentItem, red.width / 2, 0).x, 18)
            press(red)
            compare(tool.calls, 1)
            const nativeGroup = row.closeButton.parent
            const business = createTemporaryObject(extra, nativeGroup)
            verify(business && !row.engaged && business.visible && business.enabled)
            verify(row.closeButton.enabled && row.closeButton.visible)
            red.clicked()
            compare(tool.calls, 1)
            business.parent = null
            verify(row.engaged && !row.closeButton.visible && !row.closeButton.enabled)
            mousePress(red)
            tool.requested = false
            tool.requested = true
            mouseRelease(red)
            compare(tool.calls, 1)
            const prior = row.closeButton
            const replacement = createTemporaryObject(extra, nativeGroup)
            prior.parent = null
            verify(!row.engaged)
            row.closeButton = replacement
            verify(row.engaged && !replacement.visible && !replacement.enabled)
            press(red)
            compare(tool.calls, 2)
            compare(host.calls, "")
            tool.close()
            host.close()
        }
        function test_window_frame() {
            const win = createHost({})
            const row = win.actions
            const red = findChild(row, "macdowsTitleLights").children[0]
            const before = win.windowMode
            win.windowMode = Qt.Window
            tryCompare(row, "engaged", false)
            verify(!red.enabled && !red.visible && row.closeButton.enabled && row.closeButton.visible)
            red.clicked()
            compare(win.calls, "")
            verify(!(win.flags & Qt.FramelessWindowHint))
            win.windowMode = before
            tryCompare(row, "engaged", true)
            verify(waitForItemPolished(row))
            inspect(win, "frame returned")
            win.showFullScreen()
            tryCompare(row, "engaged", false)
            verify(!red.enabled && !red.visible && row.closeButton.enabled)
            win.showNormal()
            tryCompare(row, "engaged", true)
            verify(waitForItemPolished(row))
            inspect(win, "normal after fullscreen")
            // Even an out-of-contract direct write must not activate a
            // stale command while the native system owns the caption.
            win.flags = Qt.Window
            red.clicked()
            compare(win.calls, "")
            win.close()
        }
        function test_owned() {
            const main = createHost({})
            const child = createHost({transientParent:main, mirror:true})
            const strip = inspect(child, "owned")
            press(strip.children[0])
            compare(child.calls, "close,")
            compare(main.calls, "")
            child.actions.ownerWindow = main
            verify(!child.actions.engaged && child.actions.closeButton.enabled)
            strip.children[0].clicked()
            compare(child.calls, "close,")
            inspect(main, "main after owned release")
            child.close()
            main.close()
        }
    }
}
