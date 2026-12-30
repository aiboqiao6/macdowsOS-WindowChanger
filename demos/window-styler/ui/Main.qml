import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls as Controls
import QtQuick.Layouts
import QtQuick.Window
import "components"
import "rules"
import "components/Palette.js" as Colors

Window {
    id: app
    objectName: "windowChanger"
    title: "macdowsOS WindowChanger"
    width: 1000
    height: 700
    minimumWidth: 860
    minimumHeight: 620
    flags: Qt.Window | Qt.FramelessWindowHint | Qt.WindowSystemMenuHint | Qt.WindowMinMaxButtonsHint
    color: Colors.background
    visible: true

    property int page: 0
    property int currentRule: 0
    property string selectedHandle: ""
    property int pendingRuleKind: 0
    property string pendingRulePattern: ""

    function selectAddedRule() {
        if (!pendingRuleKind)
            return
        const index = rules.findIndex(rule => rule.kind === pendingRuleKind && rule.pattern === pendingRulePattern)
        if (index !== -1) {
            page = 0
            currentRule = index
            pendingRuleKind = 0
            pendingRulePattern = ""
        }
    }
    readonly property var state: Backend.state
    readonly property var rules: state.rules || []
    readonly property var windows: state.windows || []
    readonly property var current: rules[Math.min(currentRule, rules.length - 1)] || {kind: 0, pattern: "", inject: true, theme: 0, backdrop: 0, corner: 0}
    readonly property var selectedWindow: selectedHandle ? filteredWindows.find(window => window.handle === selectedHandle) : undefined
    readonly property var titles: [current.kind ? current.pattern : "全局规则", "窗口管理", "应用设置", "框架适配器"]
    readonly property var adapterNames: ({
        256: "Qt 6 Widgets", 257: "Qt Quick", 258: "WPF", 266: "WinUI 3",
        280: "FluentAvalonia", 282: "Visual Studio · PlatformUI", 283: "Windows Forms",
        284: "Qt 5 Widgets", 295: "Win32 / MFC 多文档窗口", 296: "XAML Islands",
        297: "Office · NetUI", 298: "MFC 功能区", 299: "DuiLib",
        300: "TXGui · GF", 301: "Win32 系统标题栏"
    })
    readonly property var adapters: state.adapters || []
    readonly property var filteredWindows: windows.filter(w => {
        const query = search.text.trim().toLowerCase()
        const mode = windowMode.currentIndex
        return (!query || [w.title, w.className, w.processName, w.framework].join(" ").toLowerCase().includes(query))
            && (mode === 0 || (mode === 1 && w.owned) || (mode === 2 && w.supported && !w.owned)
                || (mode === 3 && !w.owned && !w.supported))
    })

    onPageChanged: {
        if (page === 1)
            Backend.command("refresh")
        if (visible && pageEntrance && !pageEntrance.running)
            pageEntrance.start()
    }

    RuleWindowPicker {
        id: picker
        parent: windowContent
        windows: app.windows
        onRuleAdded: (kind, pattern) => {
            app.pendingRuleKind = kind
            app.pendingRulePattern = pattern
            app.selectAddedRule()
        }
    }

    Loader {
        id: operationAlert
        objectName: "operationAlertLoader"
        source: SharedFilesAlertAvailable ? "qrc:/files-alert/OperationAlert.qml" : ""
        readonly property Item popupOverlay: Controls.Overlay.overlay
        onLoaded: {
            item.objectName = "sharedOperationAlert"
            item.parent = popupOverlay
            item.backdropSource = windowContent
            item.presentationMotion = SharedFilesAlertMotion
            item.title = "macdowsOS WindowChanger"
        }
    }
    Connections {
        target: Backend
        function onOperationFailed(text) {
            const alert = operationAlert.item
            if (!alert)
                return
            alert.message = text
            alert.open()
        }
        function onStateChanged() {
            app.selectAddedRule()
            if (app.currentRule >= app.rules.length)
                app.currentRule = Math.max(0, app.rules.length - 1)
            if (app.selectedHandle && !app.selectedWindow)
                app.selectedHandle = ""
        }
    }

    component SectionTitle: Text {
        color: Colors.text
        font { pixelSize: 14; weight: Font.DemiBold }
    }
    component Card: Rectangle {
        Layout.fillWidth: true
        radius: 7
        color: Colors.surface
        border.color: Colors.border
    }

    component NavigationItem: ItemDelegate {
        id: item
        required property string glyph
        required property int destination
        Layout.fillWidth: true
        implicitHeight: 40
        leftPadding: 13
        hoverEnabled: true
        Accessible.selected: app.page === destination
        onClicked: app.page = destination
        background: Rectangle {
            radius: 5
            color: item.Accessible.selected ? Colors.accentSoft : item.hovered ? Colors.pressed : "transparent"
            border.color: item.visualFocus ? Colors.focus : "transparent"
            Rectangle {
                anchors.verticalCenter: parent.verticalCenter
                width: 3
                height: 18
                radius: 2
                color: Colors.accent
                visible: item.Accessible.selected
            }
        }
        contentItem: RowLayout {
            spacing: 14
            Text {
                text: item.glyph
                font { family: "Segoe Fluent Icons"; pixelSize: 17 }
                color: Colors.text
            }
            Text {
                Layout.fillWidth: true
                text: item.text
                font.pixelSize: 14
                color: Colors.text
            }
        }
    }

    RowLayout {
        id: windowContent
        anchors.fill: parent
        spacing: 0

        Rectangle {
            id: sidebar

            Layout.preferredWidth: 238
            Layout.fillHeight: true
            color: Colors.sidebar

            Rectangle {
                anchors.right: parent.right
                height: parent.height
                width: 1
                color: Colors.border
            }

            ColumnLayout {
                anchors.fill: parent
                anchors.margins: 12
                anchors.topMargin: 8
                spacing: 5

                Item {
                    Layout.fillWidth: true
                    Layout.preferredHeight: 37

                    MouseArea {
                        anchors.fill: parent
                        onPressed: app.startSystemMove()
                        onDoubleClicked: app.visibility === Window.Maximized ? app.showNormal() : app.showMaximized()
                    }

                    WindowLights {
                        ownerWindow: app
                        anchors.left: parent.left
                        anchors.leftMargin: 3
                        anchors.verticalCenter: parent.verticalCenter
                    }
                }

                RowLayout {
                    Layout.fillWidth: true
                    Layout.leftMargin: 4
                    Layout.topMargin: 13
                    Layout.bottomMargin: 23
                    spacing: 9

                    Rectangle {
                        implicitWidth: 33
                        implicitHeight: 33
                        radius: 9
                        color: Colors.accent

                        NavIcon {
                            anchors.centerIn: parent
                            width: 20
                            height: 20
                            strokeColor: Colors.surface
                        }
                    }
                    ColumnLayout {
                        spacing: 3

                        Text {
                            text: "WindowChanger"
                            color: Colors.text
                            font { pixelSize: 16; weight: Font.DemiBold }
                        }
                        Text {
                            text: app.state.automatic ? "自动接管中  ·  " + (app.state.count || 0) + " 个窗口" : "自动接管已暂停"
                            color: Colors.muted
                            font.pixelSize: 11
                        }
                    }
                }

                SectionTitle {
                    Layout.leftMargin: 13
                    Layout.bottomMargin: 5
                    text: "规则"
                }
                RuleList {
                    Layout.fillWidth: true
                    Layout.fillHeight: true
                    active: app.page === 0
                    rules: app.rules
                    selectedIndex: app.currentRule
                    onSelected: index => {
                        app.currentRule = index
                        app.page = 0
                    }
                    onAddRequested: {
                        Backend.command("refresh")
                        picker.open()
                    }
                }

                Rectangle {
                    Layout.fillWidth: true
                    Layout.topMargin: 8
                    Layout.bottomMargin: 5
                    implicitHeight: 1
                    color: Colors.border
                }
                NavigationItem { text: "窗口管理"; glyph: "\uE7F4"; destination: 1 }
                NavigationItem { text: "框架适配器"; glyph: "\uE950"; destination: 3 }
                NavigationItem { text: "应用设置"; glyph: "\uE713"; destination: 2 }
            }
        }

        ColumnLayout {
            Layout.fillWidth: true
            Layout.fillHeight: true
            Layout.leftMargin: 32
            Layout.rightMargin: 32
            Layout.topMargin: 24
            Layout.bottomMargin: 14
            spacing: 14

            Item {
                Layout.fillWidth: true
                implicitHeight: 65

                MouseArea {
                    anchors.fill: parent
                    onPressed: app.startSystemMove()
                    onDoubleClicked: app.visibility === Window.Maximized ? app.showNormal() : app.showMaximized()
                }
                ColumnLayout {
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.verticalCenter: parent.verticalCenter
                    spacing: 6

                    Text {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: app.titles[app.page]
                        color: Colors.text
                        font { pixelSize: 29; weight: Font.DemiBold }
                    }
                }
            }

            StackLayout {
                id: pages
                Layout.fillWidth: true
                Layout.fillHeight: true
                currentIndex: app.page

                transform: Translate { id: pageOffset }

                ParallelAnimation {
                    id: pageEntrance
                    NumberAnimation {
                        target: pages
                        property: "opacity"
                        from: 0.65
                        to: 1
                        duration: 170
                        easing.type: Easing.OutCubic
                    }
                    NumberAnimation {
                        target: pageOffset
                        property: "y"
                        from: 8
                        to: 0
                        duration: 170
                        easing.type: Easing.OutCubic
                    }
                }

                ColumnLayout {
                    spacing: 12

                    SectionTitle {
                        Layout.fillWidth: true
                        elide: Text.ElideRight
                        text: "标题栏与窗口外观"
                    }
                    Text {
                        Layout.fillWidth: true
                        text: app.current.kind === 0 ? "应用于支持的窗口。进程和窗口类规则可以覆盖以下设置。"
                            : app.current.kind === 1 ? "按进程文件名匹配" : "按窗口类匹配，优先于进程规则"
                        color: Colors.muted
                        font.pixelSize: 12
                    }
                    AppearanceEditor {
                        Layout.fillWidth: true
                        rule: app.current
                        ruleIndex: app.currentRule
                    }
                    RowLayout {
                        Layout.fillWidth: true
                        Layout.topMargin: 4
                        Text {
                            Layout.fillWidth: true
                            text: app.state.automatic ? "更改会自动保存并应用。" : "自动接管已暂停。可在应用设置中开启。"
                            color: Colors.muted
                            font.pixelSize: 12
                        }
                        WCButton {
                            visible: !app.state.automatic
                            text: "应用设置"
                            onClicked: app.page = 2
                        }
                        WCButton {
                            objectName: "removeRuleButton"
                            text: "删除规则"
                            destructive: true
                            visible: app.currentRule > 0
                            enabled: visible && app.currentRule < app.rules.length
                            onClicked: {
                                const previous = app.currentRule - 1
                                if (Backend.removeRule(app.currentRule))
                                    app.currentRule = previous
                            }
                        }
                    }
                    Item { Layout.fillHeight: true }
                }

                ColumnLayout {
                    spacing: 10

                    RowLayout {
                        Layout.fillWidth: true

                        TextField {
                            id: search
                            Layout.fillWidth: true
                            implicitHeight: 34
                            placeholderText: "搜索标题、进程、窗口类或框架"
                            placeholderTextColor: Colors.muted
                            Accessible.name: placeholderText
                            selectByMouse: true
                            leftPadding: 12
                            color: Colors.text
                            background: Rectangle {
                                color: Colors.surface
                                radius: 5
                                border.color: search.activeFocus ? Colors.accent : Colors.border
                            }
                        }
                        WCCombo {
                            id: windowMode
                            implicitWidth: 130
                            model: ["全部窗口", "已接管", "可接管", "不支持"]
                            Accessible.name: "窗口状态"
                        }
                        WCButton {
                            text: "刷新"
                            onClicked: Backend.command("refresh")
                        }
                    }
                    Card {
                        Layout.fillHeight: true

                        ListView {
                            id: windowList
                            anchors.fill: parent
                            anchors.margins: 7
                            clip: true
                            reuseItems: true
                            spacing: 2
                            model: app.filteredWindows
                            ScrollBar.vertical: ScrollBar {}

                            delegate: ItemDelegate {
                                id: entry
                                required property var modelData
                                readonly property bool selected: app.selectedHandle === modelData.handle
                                readonly property string statusText: modelData.outerFrame ? "外围标题框" : modelData.pendingTitle ? "保留原标题" : modelData.owned ? "已接管" : modelData.supported ? "可接管" : "不可接管"

                                width: windowList.width
                                implicitHeight: 56
                                horizontalPadding: 10
                                hoverEnabled: true
                                Accessible.name: (modelData.title || modelData.className) + "，" + statusText
                                Accessible.selected: selected
                                onClicked: app.selectedHandle = modelData.handle

                                background: Rectangle {
                                    radius: 8
                                    color: entry.selected ? Colors.accentSoft : entry.hovered ? Colors.hover : Colors.surface
                                    Behavior on color {
                                        enabled: entry.visible && !windowList.moving
                                        ColorAnimation { duration: 115 }
                                    }
                                    border.color: entry.visualFocus ? Colors.focus : "transparent"
                                    border.width: entry.visualFocus ? 2 : 1
                                }
                                contentItem: RowLayout {
                                    spacing: 11

                                    Rectangle {
                                        implicitWidth: 32
                                        implicitHeight: 32
                                        radius: 8
                                        color: entry.selected ? Colors.surface : Colors.hover

                                        NavIcon {
                                            anchors.centerIn: parent
                                            width: 20
                                            height: 20
                                            strokeColor: entry.selected ? Colors.accent : Colors.muted
                                        }
                                    }
                                    ColumnLayout {
                                        Layout.fillWidth: true
                                        spacing: 4

                                        Text {
                                            Layout.fillWidth: true
                                            text: entry.modelData.title || entry.modelData.className
                                            color: Colors.text
                                            elide: Text.ElideRight
                                            font { pixelSize: 14; weight: Font.DemiBold }
                                        }
                                        Text {
                                            Layout.fillWidth: true
                                            text: entry.modelData.outerFrame ? "保留原窗口控件，可单独撤销外框" : entry.modelData.pendingTitle ? entry.modelData.reason
                                                : entry.modelData.supported
                                                ? [entry.modelData.processName, entry.modelData.framework, entry.modelData.className].filter(Boolean).join("  ·  ")
                                                : entry.modelData.reason || entry.modelData.className
                                            color: Colors.muted
                                            elide: Text.ElideRight
                                            font.pixelSize: 12
                                        }
                                    }
                                    Rectangle {
                                        implicitWidth: 68
                                        implicitHeight: 25
                                        radius: 7
                                        color: entry.modelData.pendingTitle ? "#FFF3D6" : entry.modelData.owned ? Colors.successSoft
                                            : entry.modelData.supported ? "#EEF3FF" : Colors.hover

                                        Text {
                                            anchors.centerIn: parent
                                            text: entry.statusText
                                            color: entry.modelData.pendingTitle ? "#8A5B00" : entry.modelData.owned ? Colors.success
                                                : entry.modelData.supported ? Colors.accent : Colors.muted
                                            font { pixelSize: 11; weight: Font.DemiBold }
                                        }
                                    }
                                }
                            }
                        }

                        Column {
                            visible: windowList.count === 0
                            anchors.centerIn: parent
                            spacing: 9

                            NavIcon {
                                anchors.horizontalCenter: parent.horizontalCenter
                                width: 20
                                height: 20
                                strokeColor: Colors.muted
                            }
                            Text {
                                text: "没有匹配的窗口"
                                color: Colors.text
                                font { pixelSize: 15; weight: Font.DemiBold }
                            }
                        }
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        spacing: 8

                        Text {
                            Layout.fillWidth: true
                            color: Colors.muted
                            text: windowList.count + " 个窗口"
                        }
                        WCButton {
                            text: "还原选中"
                            enabled: !!app.selectedWindow?.owned
                            onClicked: Backend.command("restore", app.selectedHandle)
                        }
                        WCButton {
                            text: "接管选中"
                            accent: true
                            enabled: !!app.selectedWindow?.supported && !app.selectedWindow.owned
                            onClicked: Backend.command("apply", app.selectedHandle)
                        }
                    }
                }

                ColumnLayout {
                    spacing: 10

                    SectionTitle {
                        Layout.leftMargin: 2
                        text: "后台运行"
                    }
                    Card {
                        implicitHeight: preferences.implicitHeight + 12

                        Column {
                            id: preferences
                            anchors { left: parent.left; right: parent.right; top: parent.top; leftMargin: 16; rightMargin: 16; topMargin: 6 }

                            Repeater {
                                model: [
                                    { title: "自动接管", detail: "按规则直接接管当前及新打开的支持窗口", field: "automatic" },
                                    { title: "登录时启动", detail: "登录 Windows 后在托盘运行", field: "startup" }
                                ]
                                delegate: Item {
                                    id: preference
                                    required property var modelData
                                    required property int index

                                    width: preferences.width
                                    height: 58

                                    Rectangle {
                                        visible: preference.index > 0
                                        width: parent.width
                                        height: 1
                                        color: Colors.divider
                                    }
                                    RowLayout {
                                        anchors.fill: parent
                                        spacing: 14

                                        Text {
                                            text: preference.modelData.field === "automatic" ? "\uE945" : "\uE7E8"
                                            font { family: "Segoe Fluent Icons"; pixelSize: 20 }
                                            color: Colors.text
                                        }
                                        ColumnLayout {
                                            Layout.fillWidth: true
                                            spacing: 4

                                            SectionTitle {
                                                Layout.fillWidth: true
                                                text: preference.modelData.title
                                            }
                                            Text {
                                                Layout.fillWidth: true
                                                text: preference.modelData.field === "automatic" && app.state.startupWatchError
                                                    ? "系统首显监听受限（错误 " + app.state.startupWatchError + "）"
                                                    : preference.modelData.detail
                                                color: Colors.muted
                                                font.pixelSize: 12
                                            }
                                        }
                                        WCSwitch {
                                            Layout.fillWidth: false
                                            checked: app.state[preference.modelData.field] || false
                                            onToggled: Backend.command(preference.modelData.field)
                                            Accessible.name: preference.modelData.title
                                        }
                                    }
                                }
                            }
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        Layout.leftMargin: 2
                        text: "关闭此界面后，WindowChanger 会继续在系统托盘中运行。"
                        color: Colors.muted
                        font.pixelSize: 12
                        wrapMode: Text.Wrap
                    }

                    SectionTitle {
                        Layout.leftMargin: 2
                        Layout.topMargin: 10
                        text: "还原与退出"
                    }
                    Card {
                        implicitHeight: 76

                        RowLayout {
                            anchors.fill: parent
                            anchors.leftMargin: 16
                            anchors.rightMargin: 16
                            spacing: 8

                            Text {
                                Layout.fillWidth: true
                                text: "已接管 " + (app.state.count || 0) + " 个窗口"
                                font.pixelSize: 14
                                color: Colors.text
                            }
                            WCButton {
                                text: "暂停并全部还原"
                                onClicked: Backend.command("restoreAll")
                            }
                            WCButton {
                                text: "还原并退出"
                                destructive: true
                                onClicked: Backend.command("exit")
                            }
                        }
                    }
                    Item { Layout.fillHeight: true }
                }
                ColumnLayout {
                    spacing: 12
                    RowLayout {
                        Layout.fillWidth: true
                        SectionTitle {
                            Layout.fillWidth: true
                            text: "已注册 " + app.adapters.length + " 个适配器"
                        }
                        WCCombo {
                            id: arch
                            implicitWidth: 130
                            model: ["全部架构", "x64", "x86"]
                            Accessible.name: "适配器架构"
                        }
                    }
                    Text {
                        Layout.fillWidth: true
                        color: Colors.muted
                        text: "按目标架构与框架自动选择。窗口类规则优先于进程规则，最后使用全局规则。"
                        wrapMode: Text.Wrap
                        font.pixelSize: 12
                    }
                    ListView {
                        id: adapterList
                        objectName: "adapterList"
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        clip: true
                        spacing: 5
                        model: app.adapters.filter(a => arch.currentIndex === 0 || a.arch === arch.currentText)
                        ScrollBar.vertical: ScrollBar {}
                        delegate: Rectangle {
                            required property var modelData
                            width: adapterList.width - 10
                            height: 66
                            radius: 6
                            color: Colors.surface
                            border.color: Colors.border
                            RowLayout {
                                anchors.fill: parent
                                anchors.leftMargin: 18
                                anchors.rightMargin: 18
                                spacing: 16
                                NavIcon { strokeColor: Colors.accent }
                                ColumnLayout {
                                    Layout.fillWidth: true
                                    spacing: 3
                                    SectionTitle {
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
                                        text: app.adapterNames[modelData.id] || modelData.framework
                                    }
                                    Text {
                                        Layout.fillWidth: true
                                        elide: Text.ElideRight
                                        color: Colors.muted
                                        text: modelData.name
                                        font.pixelSize: 12
                                    }
                                }
                                Text {
                                    text: modelData.arch
                                    color: Colors.muted
                                }
                            }
                        }
                        Text {
                            anchors.centerIn: parent
                            visible: adapterList.count === 0
                            text: "此架构没有已注册的适配器"
                            color: Colors.muted
                        }
                    }
                }
            }

            ColumnLayout {
                Layout.fillWidth: true
                spacing: 8
                visible: !!app.state.status

                Rectangle {
                    Layout.fillWidth: true
                    implicitHeight: 1
                    color: Colors.border
                }
                Text {
                    Layout.fillWidth: true
                    text: app.state.status || ""
                    color: Colors.muted
                    font.pixelSize: 12
                    elide: Text.ElideRight
                }
            }
        }
    }

    Repeater {
        model: [Qt.LeftEdge, Qt.RightEdge, Qt.TopEdge, Qt.BottomEdge,
                Qt.LeftEdge | Qt.TopEdge, Qt.RightEdge | Qt.TopEdge,
                Qt.LeftEdge | Qt.BottomEdge, Qt.RightEdge | Qt.BottomEdge]
        delegate: MouseArea {
            required property int modelData
            enabled: app.visibility !== Window.Maximized
            width: (modelData === Qt.TopEdge || modelData === Qt.BottomEdge) ? app.width - 16 : 5
            height: (modelData === Qt.LeftEdge || modelData === Qt.RightEdge) ? app.height - 16 : 5
            x: (modelData & Qt.RightEdge) ? app.width - width : modelData === Qt.TopEdge || modelData === Qt.BottomEdge ? 8 : 0
            y: (modelData & Qt.BottomEdge) ? app.height - height : modelData === Qt.LeftEdge || modelData === Qt.RightEdge ? 8 : 0
            cursorShape: modelData === Qt.LeftEdge || modelData === Qt.RightEdge ? Qt.SizeHorCursor :
                         modelData === Qt.TopEdge || modelData === Qt.BottomEdge ? Qt.SizeVerCursor :
                         modelData === (Qt.LeftEdge | Qt.TopEdge) || modelData === (Qt.RightEdge | Qt.BottomEdge) ? Qt.SizeFDiagCursor : Qt.SizeBDiagCursor
            onPressed: app.startSystemResize(modelData)
        }
    }
}
