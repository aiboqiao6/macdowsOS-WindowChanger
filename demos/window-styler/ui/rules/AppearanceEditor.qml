import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts
import "../components"
import "../components/Palette.js" as Colors

Column {
    id: root

    required property var rule
    required property int ruleIndex
    readonly property string defaultLabel: rule.kind ? "继承上级规则" : "保持原有设置"

    spacing: 5

    component OptionCard: Rectangle {
        width: root.width
        height: 68
        color: Colors.surface
        radius: 6
        border.color: Colors.border
    }

    component Symbol: Text {
        Layout.preferredWidth: 28
        font.family: "Segoe Fluent Icons"
        font.pixelSize: 20
        color: Colors.text
    }

    function change(field, value) {
        const r = root.rule
        Backend.updateRule(root.ruleIndex, field === "inject" ? value : r.inject,
                           field === "theme" ? value : r.theme,
                           field === "backdrop" ? value : r.backdrop,
                           field === "corner" ? value : r.corner)
    }

    OptionCard {
        RowLayout {
            anchors.fill: parent
            anchors.leftMargin: 18
            anchors.rightMargin: 18
            spacing: 10

            Symbol { text: "\uE737" }
            ColumnLayout {
                Layout.fillWidth: true
                spacing: 4

                Text {
                    Layout.fillWidth: true
                    text: "接管标题栏"
                    color: Colors.text
                    font.pixelSize: 14
                }
                Text {
                    Layout.fillWidth: true
                    text: "在支持的标题栏左侧显示关闭、最小化和最大化按钮"
                    color: Colors.muted
                    font.pixelSize: 12
                }
            }
            WCSwitch {
                Layout.fillWidth: false
                objectName: "injectionSwitch"
                checked: root.rule.inject
                onToggled: root.change("inject", checked)
                Accessible.name: "接管标题栏"
            }
        }
    }

    Repeater {
        model: root.rule ? [
            { title: "标题栏主题", field: "theme", items: [root.defaultLabel, "跟随系统", "浅色", "深色"] },
            { title: "背景材质", field: "backdrop", items: [root.defaultLabel, "无", "Mica", "Acrylic", "Tabbed"] },
            { title: "窗口圆角", field: "corner", items: [root.defaultLabel, "直角", "圆角", "小圆角"] }
        ] : []
        delegate: OptionCard {
            id: setting
            required property var modelData

            RowLayout {
                anchors.fill: parent
                anchors.leftMargin: 18
                anchors.rightMargin: 18
                spacing: 10

                Symbol {
                    text: setting.modelData.field === "theme" ? "\uE790"
                        : setting.modelData.field === "backdrop" ? "\uE91B" : "\uE739"
                }
                Text {
                    Layout.fillWidth: true
                    text: setting.modelData.title
                    opacity: root.rule.inject ? 1 : 0.55
                    color: Colors.text
                    font.pixelSize: 14
                }
                WCCombo {
                    Layout.fillWidth: false
                    objectName: setting.modelData.field + "RuleCombo"
                    enabled: root.rule.inject
                    model: setting.modelData.items
                    currentIndex: root.rule[setting.modelData.field]
                    onActivated: index => root.change(setting.modelData.field, index)
                    Accessible.name: setting.modelData.title
                }
            }
        }
    }
}
