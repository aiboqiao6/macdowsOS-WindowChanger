import QtQuick
Canvas {
    id: root
    property color strokeColor: "#6E6E73"
    implicitWidth: 20
    implicitHeight: 20
    onStrokeColorChanged: requestPaint()
    onPaint: {
        const c = getContext("2d")
        c.clearRect(0, 0, width, height)
        c.strokeStyle = strokeColor
        c.lineWidth = 1.5
        c.lineCap = "round"
        c.lineJoin = "round"
        c.beginPath()
        c.rect(3, 4, 14, 12)
        c.moveTo(3, 8); c.lineTo(17, 8)
        c.moveTo(5, 6); c.lineTo(6, 6)
        c.stroke()
    }
}
